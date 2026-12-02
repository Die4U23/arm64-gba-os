"""Run the frozen AArch64 guest with read-only PCM and QEMU WAV observations."""
import os
from pathlib import Path
import re
import subprocess


def locations(kernel_elf, temporary):
    # Use the baseline cross compiler and binutils. No debugger attaches to
    # QEMU. nm's DWARF line associations disambiguate private guest symbols.
    def symbols(obj):
        output = subprocess.check_output(
            ["aarch64-linux-gnu-nm", "-Sl", "--defined-only", obj], text=True)
        return re.findall(r"^([0-9a-f]+) ([0-9a-f]+) \w (\w+)(?:\t([^\n]+))?$", output, re.M)

    spec = [("sound_start", "virtio_snd.c"), ("stats_start_audio_window", "stats.c"),
            ("psci_system_off", "psci.c"), ("submitted_frames", "bgm_player.c"),
            ("queues", "virtio_snd.c"), ("active", "cpu_stress.c")]
    addresses = {}
    for address, size, name, line in symbols(kernel_elf):
        if (name, Path(line.split(":")[0]).name) in spec:
            addresses[name] = (int(address, 16), int(size, 16))
    if len(addresses) != len(spec):
        raise ValueError("missing frozen ELF PCM symbols or their DWARF source locations")
    # Derive queue offsets using the target ABI. The size of the driver's
    # four-queue array must agree with the actual linked guest object.
    layout = temporary / "pcm-layout.o"
    header = Path(__file__).resolve().parents[1] / "kernel/drivers/virtio"
    subprocess.run(["aarch64-linux-gnu-gcc", "-ffreestanding", "-I", header, "-x", "c",
                    "-c", "-", "-o", layout], check=True, text=True, input="""
#include <stddef.h>
#include "virtio.h"
char stride[sizeof(struct vqueue)];
char avail[offsetof(struct vqueue, avail.idx)];
char used[offsetof(struct vqueue, used.idx)];
""")
    offsets = {name: int(size, 16) for _, size, name, _ in symbols(layout)}
    base, total = addresses["queues"]
    if total != 4*offsets["stride"]:
        raise ValueError("PCM queue array disagrees with the target ABI")
    tx = base + 2*offsets["stride"]
    return [addresses[name][0] for name, _ in spec[:4]] + [
        tx+offsets["avail"], tx+offsets["used"], addresses["active"][0]]


def qemu_command(args, folder, kernel_elf):
    folder = Path(folder).resolve()
    qmp_dir = Path(args[args.index("-qmp")+1].split(",")[0].removeprefix("unix:")).parent
    ram = qmp_dir / "pcm-ram"
    with ram.open("wb") as file:
        file.truncate(256 << 20)
    observer = qmp_dir / "pcm-observer.so"
    source = Path(__file__).with_name("pcm_observer.c")
    subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-shared", "-fPIC", source, "-ldl", "-o", observer], check=True)
    values = locations(kernel_elf, qmp_dir)
    trace = folder / "pcm-boundaries.tsv"
    case = re.search(r"\bcase=(T09|T13)\b", args[args.index("-append")+1])
    if not case:
        raise ValueError("PCM observer expects a T09 or T13 guest")
    trace.write_text(f"case {case[1]}\nevent sink_frames submitted_frames avail_idx used_idx stress\n")
    args = list(args)
    board = args.index("-M")+1
    args[board] += ",memory-backend=pcmram"
    args += ["-object", f"memory-backend-file,id=pcmram,size=256M,mem-path={ram},share=on",
             "-plugin", str(observer)]
    env = os.environ.copy()
    env.update(KERNBOY_PCM_ADDRS=" ".join(map(hex, values)), KERNBOY_PCM_RAM=str(ram),
               KERNBOY_PCM_LOG=str(trace), KERNBOY_PCM_WAV=str(folder/"out.wav"),
               LD_PRELOAD=str(observer) + (" " + env["LD_PRELOAD"] if env.get("LD_PRELOAD") else ""))
    return args, env
