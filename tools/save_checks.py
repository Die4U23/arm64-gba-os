"""Exercise persistent saves through QMP, the guest block driver and real restarts."""
from contextlib import redirect_stdout
from pathlib import Path
import re
import struct
import subprocess
import sys
import time

from game_checks import capture, paddle_x
from verify_audio import verify_bgm

CHECKPOINTS = (48, 56, 64, 80)


def make_disk(path, *options):
    subprocess.run([sys.executable, "tools/mkdisk.py", path, "--game", *options], check=True)
    return path


def read_slot(image):
    magic, _, start, count = struct.unpack_from("<8sIII", image)
    if magic != b"KBOYPK01" or not start or not count or len(image) != 512*(start+count):
        raise ValueError("invalid packfs save extent")
    return image[512*start:]


def require_line(phase, expected):
    lines = (phase / "serial.log").read_text().splitlines()
    if expected not in lines:
        raise ValueError(f"{phase.name} missing serial feedback {expected!r}")
    return lines


def check_notice(pixels, label, text):
    # The 2x HUD uses a dark strip and one 8px column per character. Pair
    # the serial text with visible glyphs, including the filename extension.
    width = 8 + 8*len(text)
    if pixels[:3*width] != bytes((16, 24, 32))*width:
        raise ValueError(f"{label} missing on-screen notice bar: {text}")
    for col, char in enumerate(text):
        lit = any(pixels[3*(480*y+x):3*(480*y+x+1)] == b"\xff"*3
                  for y in range(4, 14) for x in range(4+8*col, 10+8*col))
        if lit != (char != " "):
            raise ValueError(f"{label}: expected visible notice {text!r}, column {col}")


def notice(guest, phase, name, text):
    pixels = capture(guest.qmp, phase, name)
    check_notice(pixels, phase.name, text)
    return pixels


def advance(guest, count):
    batches, singles = divmod(count, 8)
    for _ in range(batches):
        guest.step(b"f")
    for _ in range(singles):
        guest.step(b"s")


def move(guest, direction, count=8):
    guest.qmp.key(direction, True)
    try:
        advance(guest, count)
    finally:
        guest.qmp.key(direction, False)


def replay(guest, phase, prefix):
    """Use identical inputs relative to the hotkey tap on every boot."""
    images = []
    advance(guest, 48)  # Capture the complete screen after the 45-frame HUD expires.
    images.append(capture(guest.qmp, phase, f"{prefix}-48"))
    move(guest, "left")
    images.append(capture(guest.qmp, phase, f"{prefix}-56"))
    move(guest, "right")
    images.append(capture(guest.qmp, phase, f"{prefix}-64"))
    advance(guest, 16)
    images.append(capture(guest.qmp, phase, f"{prefix}-80"))
    positions = [paddle_x(image) for image in images]
    if positions[1] > positions[0]-4 or positions[2] < positions[1]+4:
        raise ValueError(f"{phase.name} paddle did not move left and right: {positions}")
    field = slice(2*16*480*3, 2*143*480*3)
    if all(image[field] == images[0][field] for image in images[1:]):
        raise ValueError(f"{phase.name} ball and playfield did not advance")
    return images


def compare_frames(reference, observed, label):
    for frame, expected, actual in zip(CHECKPOINTS, reference, observed, strict=True):
        if actual != expected:
            offset = next(i for i in range(len(expected)) if expected[i] != actual[i])
            raise ValueError(f"{label}: RGB mismatch at frame +{frame}, byte {offset}")


def seed(case, folder, disk, boot):
    phase = folder / "seed"
    saved = []
    def save(guest):
        guest.launch()
        move(guest, "right")
        advance(guest, 8)
        guest.tap("f5")
        notice(guest, phase, "saved-feedback", "Saved")
        saved.extend(replay(guest, phase, "reference"))
    before = disk.read_bytes()
    boot(case, phase, disk, save)
    require_line(phase, "Saved")
    after = disk.read_bytes()
    slot = read_slot(after)
    if len(before) != len(after) or after[:-len(slot)] != before[:-len(slot)]:
        raise ValueError("F5 modified the packfs directory or a read-only resource")
    if slot == read_slot(before) or not any(slot):
        raise ValueError("guest F5 left the old slot unchanged")
    magic, version, header_size, _, rom_size, state_size, _ = struct.unpack_from("<8s6I", slot)
    if (magic != b"KBOYSV01" or version != 1 or header_size != 32 or
            rom_size != Path("assets/roms/Javreak-Out.gba").stat().st_size or
            not 0 < state_size <= len(slot)-header_size):
        raise ValueError("invalid header in the guest's saved slot")
    (phase / "slot.bin").write_bytes(slot)
    return saved, slot


def cross_boot(case, folder, disk, boot):
    reference, _ = seed(case, folder, disk, boot)
    phase = folder / "restore"
    before = disk.read_bytes()
    def restore(guest):
        guest.launch()
        move(guest, "left", 16)
        guest.step(b"a")  # Independent sound thread continues in stepped mode.
        time.sleep(2.1)
        guest.tap("f9")
        notice(guest, phase, "loaded-feedback", "Loaded")
        compare_frames(reference, replay(guest, phase, "restored"), "cross-boot F9")
        time.sleep(2.1)
    boot(case, phase, disk, restore)
    require_line(phase, "Loaded")
    if disk.read_bytes() != before:
        raise ValueError("read-only restore changed the image")
    with (phase / "audio-check.txt").open("w") as output, redirect_stdout(output):
        verify_bgm(phase / "out.wav", Path("assets/music/bgm1.wav"), minimum_seconds=3.0)
    print("T10 same disk, two QEMU processes; 4/4 complete 480x320 frames equal")
    print((phase / "audio-check.txt").read_text().strip())


def failed_load(case, phase, disk, boot, reason):
    before = disk.read_bytes()
    def probe(guest):
        guest.launch()
        guest.step(b"b")  # Frame-matched control branch, independent of the disk slot.
        advance(guest, 2)
        normal = capture(guest.qmp, phase, "no-error")
        reference = replay(guest, phase, "control")
        guest.step(b"l")
        guest.tap("f9")
        feedback = notice(guest, phase, "failure-feedback", reason)
        if feedback == normal:
            raise ValueError(f"{reason} produced no visible feedback")
        compare_frames(reference, replay(guest, phase, "after-error"), reason)
    boot(case, phase, disk, probe)
    require_line(phase, reason)
    if disk.read_bytes() != before:
        raise ValueError(f"{reason} modified the test disk")


def empty_and_corrupt(case, folder, disk, boot):
    if any(read_slot(disk.read_bytes())):
        raise ValueError("empty-slot fixture contains saved data")
    failed_load(case, folder / "empty", disk, boot, "Save slot empty")
    _, slot = seed(case, folder, disk, boot)
    corrupt = make_disk(folder / "corrupt.img", "--slot-file", folder / "seed/slot.bin",
                        "--corrupt-slot")
    damaged = read_slot(corrupt.read_bytes())
    if (len(slot) != len(damaged) or damaged[:32] != slot[:32] or
            sum(a != b for a, b in zip(slot, damaged)) != 1):
        raise ValueError("damaged fixture must differ from the real save by exactly one byte")
    failed_load(case, folder / "corrupt", corrupt, boot, "Save checksum mismatch")
    print("T11 empty and corrupt slots: distinct serial and visible errors, "
          "4/4 full frames equal the undisturbed game in each case")


def no_space(case, folder, disk, boot):
    reference, slot = seed(case, folder, disk, boot)
    before = disk.read_bytes()
    phase = folder / "budget"
    def limited(guest):
        guest.launch()
        guest.tap("f9")
        compare_frames(reference, replay(guest, phase, "old"), "initial old save")
        guest.step(b"w")
        guest.tap("f5")
        notice(guest, phase, "insufficient-space", "Save slot too small")
        guest.step(b"u")
    boot(case, phase, disk, limited)
    require_line(phase, "Loaded")
    lines = require_line(phase, "Save slot too small")
    counts = [int(match.group(1)) for line in lines
              if (match := re.fullmatch(r"slot_writes=(\d+)", line))]
    if len(counts) < 3 or len(set(counts[-3:])) != 1:
        raise ValueError(f"failed F5 changed the block-write count or evidence is missing: {counts}")
    budgets = [int(match.group(1)) for line in lines
               if (match := re.fullmatch(r"slot_budget=(\d+)", line))]
    _, _, header_size, _, _, state_size, _ = struct.unpack_from("<8s6I", slot)
    if budgets != [header_size + state_size - 1, len(slot)]:
        raise ValueError(f"incorrect limited/restored save budgets: {budgets}")
    after = disk.read_bytes()
    if read_slot(after) != slot or after != before:
        raise ValueError("failed F5 modified the old save or another disk sector")
    phase = folder / "restart"
    def restore(guest):
        guest.launch()
        guest.tap("f9")
        compare_frames(reference, replay(guest, phase, "unchanged"), "post-failure restart")
    boot(case, phase, disk, restore)
    require_line(phase, "Loaded")
    if disk.read_bytes() != before:
        raise ValueError("restart changed the original disk")
    print(f"T12 failed F5 block-write delta=0, all {len(slot)} slot bytes identical; "
          "same disk reopened, 4/4 frames match old save")


def missing_resources(case, folder, boot):
    for filename in ("Javreak-Out.gba", "bgm1.wav", "bgm2.wav"):
        phase = folder / ("missing-" + filename)
        disk = make_disk(folder / (filename + ".img"), "--omit", filename)
        missing_rom = filename.endswith(".gba")
        def attempt(guest):
            if not missing_rom:
                guest.launch()
                guest.step(b"a")
                if filename == "bgm2.wav":
                    guest.tap("n")
            notice(guest, phase, "resource-feedback", "Missing " + filename)
        boot(case, phase, disk, attempt, missing=missing_rom)
        lines = (phase / "serial.log").read_text().splitlines()
        if not any(filename in line and "missing" in line.lower() for line in lines):
            raise ValueError(f"missing resource did not identify {filename} in serial feedback")
    print("T12 guest identifies missing Javreak-Out.gba, bgm1.wav and bgm2.wav")


def run_save_case(case, folder, boot):
    disk = make_disk(folder / "disk.img")
    if case == "T10":
        cross_boot(case, folder, disk, boot)
    elif case == "T11":
        empty_and_corrupt(case, folder, disk, boot)
    elif case == "T12":
        no_space(case, folder, disk, boot)
        missing_resources(case, folder, boot)
    else:
        raise ValueError(f"unexpected save case {case}")
