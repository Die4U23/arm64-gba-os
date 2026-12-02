#!/usr/bin/env python3
"""Render two original looping scores as 48 kHz stereophonic S16 WAV files."""
from array import array
import argparse
import math
from pathlib import Path
import sys
import wave

RATE = 48000
# MIDI note numbers; each group of four steps has its own bass note.
SCORES = (
    ("bgm1.wav", 0.24, (62, 69, 65, 72, 70, 67, 64, 67,
                        60, 67, 64, 71, 69, 65, 64, 62), (50, 46, 48, 45)),
    ("bgm2.wav", 0.20, (75, 78, 82, 85, 80, 78, 75, 71,
                        73, 77, 80, 83, 82, 78, 77, 73), (39, 47, 49, 46)),
)


def frequency(note):
    return 440.0 * 2.0 ** ((note - 69) / 12)


def render(path, step, notes, bass):
    frames = round(step * RATE)
    with wave.open(str(path), "wb") as wav:
        wav.setparams((2, 2, RATE, 0, "NONE", "not compressed"))
        for index, note in enumerate(notes):
            melody_hz = frequency(note)
            bass_hz = frequency(bass[index // 4])
            # Alternating sustained and detached notes; a short rest closes each phrase.
            gate = step * (0.68 if index % 4 == 3 else 0.94)
            pcm = array("h")
            for i in range(frames):
                t = i / RATE
                envelope = max(0.0, min(1.0, t / 0.006, (gate - t) / 0.016))
                lead_phase = math.tau * melody_hz * t
                lead = (math.sin(lead_phase) + 0.18 * math.sin(2 * lead_phase)) * 8800
                low = math.sin(math.tau * bass_hz * t) * 6200
                pcm.extend((round(envelope * (lead + low / 4)),
                            round(envelope * (low + lead / 3))))
            if sys.byteorder != "little":
                pcm.byteswap()
            wav.writeframesraw(pcm.tobytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("assets/music"))
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for name, step, melody, bass_line in SCORES:
        target = args.out / name
        render(target, step, melody, bass_line)
        print(f"{target}: {len(melody) * step:.2f}s, stereo S16 at {RATE} Hz")
