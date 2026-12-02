"""Run the implemented kernboy acceptance cases in fresh QEMU guests."""
import argparse
from pathlib import Path
from queue import Empty, Queue
import shutil
import struct
import subprocess
import sys
import tempfile
from threading import Thread
import time
import wave

from qmp_client import QMP
from game_checks import exercise_game, check_game_stats, launch_game

CASES = tuple(f"T{i:02d}" for i in range(1, 15)) + ("KBD",)
ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
ROM = ROOT / "assets/roms/Javreak-Out.gba"
GAME_CASES = ("T08", "T09", "T13")
HOTKEY_CASES = ("T10", "T11", "T12", "T14")


def check_screenshot(path, second):
    with path.open("rb") as stream:
        if stream.readline().strip() != b"P6":
            raise ValueError("screendump is not binary PPM")
        dims = stream.readline()
        while dims.startswith(b"#"):
            dims = stream.readline()
        if dims.split() != [b"480", b"320"] or stream.readline().strip() != b"255":
            raise ValueError("unexpected PPM dimensions or depth")
        pixels = stream.read()
    if len(pixels) != 480 * 320 * 3:
        raise ValueError("incomplete screenshot")
    background = bytes((16, 24, 32)) * 480
    blocks = bytearray(background)
    middle = (255, 255, 0) if second else (0, 255, 0)
    for x, color in [(32, (255, 0, 0)), (184, middle), (336, (0, 0, 255))]:
        blocks[3*x:3*(x+112)] = bytes(color) * 112
    for y in range(320):
        expected = blocks if 48 <= y < 144 else background
        row = pixels[y*1440:(y+1)*1440]
        if row != expected:
            x = next(i for i, (a, b) in enumerate(zip(row, expected)) if a != b) // 3
            raise ValueError(f"{path.name} pixel ({x},{y}): expected "
                             f"{tuple(expected[x*3:x*3+3])}, got {tuple(row[x*3:x*3+3])}")
    return pixels


def collect_serial(proc, log, messages):
    with log.open("wb") as stream:
        for line in proc.stdout:
            stream.write(line)
            stream.flush()
            messages.put(line.decode(errors="replace").strip())
    messages.put(None)


def check_serial_terminal(path, case):
    lines = path.read_text(errors="replace").splitlines()
    markers = []
    for line in lines:
        if line.startswith(("[FAIL]", "PANIC ", "ERROR ", "FATAL ")):
            raise ValueError(f"{case}: guest serial failure: {line}")
        if line.startswith("[PASS]"):
            markers.append(line)
    if markers != [f"[PASS] {case}"] or lines[-1:] != markers:
        raise ValueError(f"{case}: expected a single final PASS, saw {markers}, tail={lines[-1:]}")


def quit_after_guest_shutdown(qmp, deadline):
    # T09 keeps QMP open for the final screendump. Only quit after PSCI has
    # actually stopped the VM, so a PASS printed by a hung guest cannot pass.
    while time.monotonic() < deadline:
        if qmp.command("query-status")["status"] == "shutdown":
            qmp.command("quit")
            return
        time.sleep(0.01)
    raise TimeoutError("T09 guest did not shut down after its terminal marker")


def until(messages, target, deadline):
    while time.monotonic() < deadline:
        try:
            line = messages.get(timeout=max(0.01, deadline - time.monotonic()))
        except Empty:
            break
        if line is None or line.startswith("[FAIL]"):
            raise RuntimeError(f"waiting for {target}: {line or 'guest exited'}")
        if line == target:
            return
    raise TimeoutError(f"waiting for {target}")


class ControlledGuest:
    def __init__(self, proc, messages, qmp, deadline):
        self.proc, self.messages, self.qmp = proc, messages, qmp
        self.deadline = deadline
        self.pending = []

    def send(self, command):
        self.proc.stdin.write(command)
        self.proc.stdin.flush()

    def expect(self, target, timeout=10):
        if target in self.pending:
            self.pending.remove(target)
            return
        limit = min(self.deadline, time.monotonic() + timeout)
        while time.monotonic() < limit:
            try:
                line = self.messages.get(timeout=max(0.01, limit - time.monotonic()))
            except Empty:
                break
            if line == target:
                return
            if line is None or line.startswith("[FAIL]"):
                raise RuntimeError(f"waiting for {target}: {line or 'guest exited'}")
            self.pending.append(line)
        raise TimeoutError(f"waiting for {target}, last lines: {self.pending[-5:]}")

    def step(self, command):
        self.send(command)
        self.expect("[READY] STEP", timeout=70 if command in (b"i", b"t") else 20)

    def launch(self):
        launch_game(self.qmp, self.step)

    def tap(self, key):
        self.qmp.key(key, True)
        self.step(b"s")
        self.qmp.key(key, False)
        self.step(b"s")


def boot_phase(case, folder, disk, callback, *, missing=False):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="kernboy-qmp-") as temp:
        run_guest(case, folder, Path(temp), disk=Path(disk), callback=callback, missing=missing)


def run_guest(case, folder, socket_dir, *, disk=None, callback=None, missing=False):
    if disk is not None:
        assert callback is not None
    elif case in GAME_CASES:
        disk = BUILD / "disk.img"
    else:
        fixture = folder / "fixture.bin"
        fixture.write_bytes(bytes((i * 17 + 3) % 256 for i in range(700)))
        disk = folder / "disk.img"
        subprocess.run([sys.executable, "tools/mkdisk.py", disk, "--file", f"fixture.bin={fixture}"],
                       check=True)
        if case == "T06":
            neighbor = bytes((i*7+13) % 256 for i in range(512))
            with disk.open("r+b") as stream:
                stream.seek(-1024, 2)
                stream.write(neighbor)
    wav = folder / ("out.wav" if case in ("T09", "T13") or callback else "output.wav")
    audio = (f"wav,id=snd0,path={wav},out.frequency=48000,out.channels=2,out.format=s16"
             if case in ("T07", "T09", "T13") or callback else "none,id=snd0")
    qmp_path = socket_dir / "qmp"
    args = ["qemu-system-aarch64", "-M", "virt,gic-version=2", "-cpu", "cortex-a57",
            "-smp", "1", "-m", "256M", "-global", "virtio-mmio.force-legacy=false",
            "-kernel", "build/kernel.elf", "-append", f"mode=test case={case}" + (" expect=missing" if missing else ""),
            "-display", "none", "-monitor", "none", "-serial", "stdio",
            "-qmp", f"unix:{qmp_path},server=on,wait=off",
            "-drive", f"if=none,file={disk},format=raw,id=hd0",
            "-device", "virtio-blk-device,drive=hd0",
            "-device", "virtio-gpu-device,xres=480,yres=320", "-device", "virtio-keyboard-device",
            "-audiodev", audio, "-device", "virtio-sound-device,audiodev=snd0"]
    if case in GAME_CASES:
        args.append("-snapshot")
    if case == "T09":
        args.append("-no-shutdown")
    env = None
    if case in ("T09", "T13"):
        from pcm_trace import qemu_command
        args, env = qemu_command(args, folder, BUILD / "kernel.elf")
    deadline = time.monotonic() + (300 if case in ("T09", "T13") else 120 if case == "T08" or callback else 25)
    with (folder / "qemu.stderr").open("wb") as stderr:
        proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=stderr, env=env)
        messages = Queue()
        reader = Thread(target=collect_serial, args=(proc, folder/"serial.log", messages))
        reader.start()
        qmp = None
        try:
            if case in ("T05", "KBD") + GAME_CASES or callback:
                qmp = QMP(qmp_path)
            if callback:
                guest = ControlledGuest(proc, messages, qmp, deadline)
                guest.expect("[READY] RESOURCE ERROR" if missing else "[READY] CONTROL")
                callback(guest)
                guest.send(b"q")
            elif case == "T05":
                captures = []
                for i in (1, 2):
                    until(messages, f"[READY] FRAME{i}", deadline)
                    path = folder / f"frame{i}.ppm"
                    qmp.screendump(path)
                    captures.append(check_screenshot(path, i == 2))
                    proc.stdin.write(b"n")
                    proc.stdin.flush()
                if captures[0] == captures[1]:
                    raise ValueError("second frame unchanged")
                print("T05: verified 480x320 RGB blocks, green -> yellow on second scanout")
            elif case == "KBD":
                until(messages, "[READY] KEYBOARD", deadline)
                for down, edge in [(True, "down"), (False, "up")]:
                    qmp.key("left", down)
                    until(messages, f"key=105 {edge}", deadline)
            elif case in GAME_CASES:
                exercise_game(case, folder, proc, messages, qmp, until, deadline)
            until(messages, f"[PASS] {case}", deadline)
            if case == "T09":
                quit_after_guest_shutdown(qmp, deadline)
            rc = proc.wait(timeout=max(0.01, deadline-time.monotonic()))
            if rc != 0:
                raise RuntimeError(f"QEMU exit {rc}")
        finally:
            if qmp:
                qmp.close()
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            reader.join()
            proc.stdout.close()
            proc.stdin.close()
    check_serial_terminal(folder / "serial.log", case)
    if case == "T13":
        from stress_checks import check_stress_results
        check_stress_results(folder)
    if case in ("T07", "T09"):
        cmd = [sys.executable, "tools/verify_audio.py", wav]
        if case == "T09":
            check_game_stats(folder)
            cmd.extend(["--bgm", "assets/music/bgm1.wav", "--pcm-trace", folder/"pcm-boundaries.tsv"])
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=90)
        (folder/"audio-check.txt").write_text(result.stdout + result.stderr)
        print((result.stdout + result.stderr).strip(), flush=True)
        result.check_returncode()
    if case == "T06":
        with disk.open("rb") as stream:
            stream.seek(-1024, 2)
            if stream.read(512) != neighbor or stream.read(512) != bytes(i ^ 0xa5 for i in range(256)) * 2:
                raise ValueError("host disk verification failed for last sector or its neighbor")
            stream.seek(512)
            if stream.read(700) != fixture.read_bytes():
                raise ValueError("resource changed on disk")
        print("T06: host verified resource, final sector and its neighbor")


def main():
    parser = argparse.ArgumentParser()
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--case", choices=CASES)
    action.add_argument("--all", action="store_true")
    args = parser.parse_args()
    cases = CASES if args.all else (args.case,)
    # Even a failed build or parser must not leave a previous PASS pointing
    # at this run's evidence. Only the selected case directories are replaced.
    (BUILD / "test_summary.log").unlink(missing_ok=True)
    for case in cases:
        folder = BUILD / "tests" / case
        if folder.exists():
            shutil.rmtree(folder)
    subprocess.run(["make", "--no-print-directory", "build/kernel.elf"], check=True)
    rows, passed, blocked = ["CASE  STATUS   ELAPSED"], 0, 0
    game_setup = None
    for case in cases:
        start = time.monotonic()
        folder = BUILD / "tests" / case
        folder.mkdir(parents=True, exist_ok=True)
        status = "PASS"
        try:
            if case in GAME_CASES + HOTKEY_CASES:
                if not ROM.is_file():
                    raise MissingROM(f"missing {ROM.relative_to(ROOT)}")
                if game_setup is None:
                    try:
                        subprocess.run(["make", "-f", "tools/mgba.mk", "build/host_mgba_probe"], check=True)
                        with (BUILD / "host_probe.log").open("w") as log:
                            subprocess.run(["build/host_mgba_probe", ROM], stdout=log, stderr=subprocess.STDOUT,
                                           check=True, timeout=120)
                        subprocess.run(["make", "build/disk.img"], check=True)
                        game_setup = ""
                    except (OSError, subprocess.SubprocessError) as error:
                        game_setup = f"game setup failed: {error} (see build/host_probe.log)"
                if game_setup:
                    raise RuntimeError(game_setup)
            if case in ("T10", "T11", "T12"):
                from save_checks import run_save_case
                run_save_case(case, folder, boot_phase)
            elif case == "T14":
                from music_checks import run_music_case
                run_music_case(case, folder, boot_phase)
            else:
                with tempfile.TemporaryDirectory(prefix="kernboy-qmp-") as temp:
                    run_guest(case, folder, Path(temp))
            passed += 1
        except MissingROM as err:
            status = "BLOCKED"
            blocked += 1
            print(f"{case}: {err}", flush=True)
        except (OSError, ValueError, RuntimeError, EOFError, struct.error,
                wave.Error, subprocess.SubprocessError) as err:
            status = "FAIL"
            print(f"{case}: {err}; evidence: {folder}", file=sys.stderr, flush=True)
        rows.append(f"{case:4}  {status:7}  {time.monotonic()-start:.2f}s")
    rows.append(f"{passed}/{len(cases)} PASS, {len(cases)-passed-blocked} FAIL, {blocked} BLOCKED")
    summary = "\n".join(rows) + "\n"
    path = BUILD / ("test_summary.log" if args.all else f"tests/{args.case}/summary.log")
    path.write_text(summary)
    print(summary, end="", flush=True)
    return 1 if passed + blocked != len(cases) else 2 if blocked else 0


class MissingROM(Exception):
    pass


if __name__ == "__main__":
    import fcntl
    BUILD.mkdir(exist_ok=True)
    with (BUILD / ".test.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        sys.exit(main())
