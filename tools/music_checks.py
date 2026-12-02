"""T14 controls observed through QMP, the serial console and the real WAV backend."""
from pathlib import Path
import shutil
import time

from game_checks import capture, paddle_x
from hud_checks import check_notice
from verify_audio import verify_controls


ROOT = Path(__file__).resolve().parents[1]


def check_paddle(guest, folder, label, key, status):
    screen = capture(guest.qmp, folder, f"{label}-before")
    check_notice(screen, label, status)
    start = paddle_x(screen)
    guest.qmp.key(key, True)
    try:
        guest.step(b"f")
        end = paddle_x(capture(guest.qmp, folder, f"{label}-held"))
    finally:
        guest.qmp.key(key, False)
    guest.step(b"s")
    if (end - start) * (-1 if key == "left" else 1) < 4:
        raise ValueError(f"{label}: {key} moved paddle {start} -> {end}")
    return f"{label}: HUD {status}, {key} moved paddle {start} -> {end}"


def run_music_case(case, folder, boot):
    phase = folder / "controls"
    disk = folder / "disk.img"
    shutil.copyfile(ROOT / "build" / "disk.img", disk)
    keys, movement = [], []

    def exercise(guest):
        def tap(key, hold=0):
            guest.tap(key)
            keys.append(key)
            if hold:
                time.sleep(hold)

        guest.launch()
        guest.step(b"a")
        time.sleep(0.45)
        tap("p", 0.30)
        movement.append(check_paddle(guest, phase, "paused", "left", "bgm1.wav PAUSED 100%"))
        tap("p", 0.40)
        tap("p", 0.18)
        tap("n", 0.40)  # Switching while paused starts song two at sample zero.
        guest.step(b"h")
        for _ in range(11):
            tap("minus", 0.22)
        movement.append(check_paddle(guest, phase, "muted", "right", "bgm2.wav PLAYING 0%"))
        for _ in range(11):
            tap("equal", 0.22)
        for key in ("p", "minus", "n", "n", "equal", "p", "p", "n", "n", "minus", "n", "n", "equal", "p", "p"):
            tap(key)
        movement.append(check_paddle(guest, phase, "after-switches", "left", "bgm2.wav PLAYING 100%"))
        time.sleep(0.50)
        guest.step(b"h")

    boot(case, phase, disk, exercise)
    commands = phase / "qmp-keys.txt"
    commands.write_text("\n".join(keys) + "\n")
    summary = verify_controls(phase / "out.wav", commands)
    (phase / "input-check.txt").write_text("\n".join(movement) + "\n")
    print(f"T14 {summary}; " + "; ".join(movement), flush=True)
