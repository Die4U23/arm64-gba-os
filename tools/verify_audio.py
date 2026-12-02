#!/usr/bin/env python3
"""Verify T07 test tones or T09 music against QEMU's recorded WAV output."""
from array import array
import argparse
from pathlib import Path
import math
import re
import sys
import wave


def tone_ranges(samples, rate):
    # Count 10 ms windows. A quiet individual channel still belongs to the
    # active range, so the per-channel checks below catch one-sided output.
    window = rate // 100
    spans = []
    for offset in range(0, len(samples), 2 * window):
        block = samples[offset:offset + 2 * window]
        if max(map(abs, block)) < 500:
            continue
        first = offset // 2
        last = first + len(block) // 2
        if spans and spans[-1][1] == first:
            spans[-1] = (spans[-1][0], last)
        else:
            spans.append((first, last))
    return spans


def check_channel(data, rate, target):
    crossings = [i for i in range(1, len(data)) if data[i - 1] <= 0 < data[i]]
    if len(crossings) < 2:
        raise ValueError("channel is silent or lacks periodic samples")
    hz = rate * (len(crossings) - 1) / (crossings[-1] - crossings[0])
    if abs(hz - target) > target * 0.02:
        raise ValueError(f"expected {target} Hz, measured {hz:.2f} Hz")
    # 50 ms gives an integral number of cycles at both 440 and 880 Hz.
    n = rate // 20
    omega = 2 * math.pi * target / rate
    sin = [math.sin(i * omega) for i in range(n)]
    cos = [math.cos(i * omega) for i in range(n)]
    total_energy = fundamental = sample_count = 0
    for i in range(0, len(data) - n + 1, n):
        block = data[i:i + n]
        energy = sum(x * x for x in block)
        a = sum(x * c for x, c in zip(block, cos))
        b = sum(x * s for x, s in zip(block, sin))
        fundamental += 2 * (a * a + b * b) / n
        total_energy += energy
        sample_count += len(block)
    rms = math.sqrt(total_energy / sample_count) if sample_count else 0
    if rms < 500:
        raise ValueError(f"quiet {target} Hz channel: RMS {rms:.1f} in S16 units")
    ratio = fundamental / total_energy if total_energy else 0
    if ratio < 0.85:
        raise ValueError(f"weak {target} Hz sine component ({ratio:.1%} of energy)")
    return hz, ratio, rms


def read_stereo(path):
    with wave.open(str(path), "rb") as wav:
        rate = wav.getframerate()
        if (rate, wav.getnchannels(), wav.getsampwidth(), wav.getcomptype()) != (
                48000, 2, 2, "NONE"):
            raise ValueError("expected a 48 kHz, two-channel, signed 16-bit PCM WAV")
        samples = array("h")
        frames = wav.getnframes()
        samples.frombytes(wav.readframes(frames))
    if len(samples) != 2 * frames:
        raise ValueError("truncated stereo WAV data")
    if sys.byteorder != "little":
        samples.byteswap()
    return rate, samples


def verify(path):
    rate, samples = read_stereo(path)
    frames = len(samples) // 2
    spans = tone_ranges(samples, rate)
    if len(spans) != 2:
        raise ValueError(f"expected two continuous tone segments, found {len(spans)}")
    gap = (spans[1][0] - spans[0][1]) / rate
    if gap < 0.09:
        raise ValueError(f"inter-segment silence too short ({gap:.3f} s)")
    print(f"WAV S16 stereo {rate} Hz, total={frames / rate:.3f}s gap={gap:.3f}s")
    for number, (start, end) in enumerate(spans, 1):
        duration = (end - start) / rate
        if not 0.90 <= duration <= 1.10:
            raise ValueError(f"segment {number}: expected 1 s of tone, got {duration:.3f} s")
        # Discard window boundary and audio-backend startup/stop transients.
        margin = rate // 50
        inner = samples[2 * (start + margin):2 * (end - margin)]
        left, lratio, lrms = check_channel(inner[0::2], rate, 440)
        right, rratio, rrms = check_channel(inner[1::2], rate, 880)
        print(f"segment {number}: {duration:.3f}s, L={left:.2f} Hz ({lratio:.1%}, RMS={lrms:.0f}), "
              f"R={right:.2f} Hz ({rratio:.1%}, RMS={rrms:.0f})")


def active_edge(pcm, reverse=False):
    frames = len(pcm) // 2
    positions = range(frames - 1, -1, -1) if reverse else range(frames)
    for i in positions:
        if max(abs(pcm[2*i]), abs(pcm[2*i+1])) > 256:
            return i
    raise ValueError("silent PCM stream")


def align_start(actual, reference):
    # The backend can prepend silence. Refine the threshold crossing against
    # both channels, then keep this single sample clock through the entire capture.
    near = active_edge(actual) - active_edge(reference)
    left = max(128, -near + 128)
    stop = min(left + 4800, len(reference) // 2, len(actual) // 2 - near - 96)
    if stop <= left:
        raise ValueError("insufficient audio for melody alignment")
    def score(origin):
        xy = yy = 0
        for i in range(left, stop, 12):
            for ch in (0, 1):
                x = reference[2*i + ch]
                y = actual[2*(origin+i) + ch]
                xy += x*y
                yy += y*y
        return xy / math.sqrt(yy) if yy else 0
    return max(range(near - 96, near + 97), key=score)


def verify_bgm(path, reference_path, minimum_seconds=118):
    rate, actual = read_stereo(path)
    _, reference = read_stereo(reference_path)
    cycle = len(reference) // 2
    origin = align_start(actual, reference)
    begin = max(0, origin)
    end = active_edge(actual, reverse=True) + 1
    duration = (end - begin) / rate
    if duration < minimum_seconds:
        raise ValueError(f"only {duration:.3f}s of music; need at least {minimum_seconds}s")
    # Check every full 20 ms window on both channels. The reference includes
    # the score's rests and harmonics: wrong notes, skipped material and short
    # repeats diverge while a correctly rendered loop remains phase aligned.
    window = rate // 50
    minimum = 1.0
    for start in range(begin, end - window + 1, window):
        for ch in (0, 1):
            xx = yy = xy = 0
            for i in range(start, start + window, 12):
                x = reference[2*((i - origin) % cycle) + ch]
                y = actual[2*i + ch]
                xx += x*x
                yy += y*y
                xy += x*y
            count = (window + 11) // 12
            if xx < count * 60**2:
                match = yy < count * 250**2
            else:
                correlation = xy / math.sqrt(xx * yy) if yy else 0
                minimum = min(minimum, correlation)
                gain = math.sqrt(yy / xx)
                match = correlation >= 0.93 and 0.6 <= gain <= 1.5
            if not match:
                raise ValueError(f"melody or rest mismatch at {(start-begin)/rate:.3f}s, "
                                 f"channel {ch+1}")
    print(f"BGM S16 stereo {rate} Hz, verified {duration:.3f}s, "
          f"reference loop={cycle/rate:.3f}s, minimum correlation={minimum:.3f}")


def compare_segment(samples, reference, first, last, cursor, volume, paused):
    """Compare both channels through each real control boundary, including rests."""
    cycle = len(reference) // 2
    energy = 0
    for start in range(first, last, 4096):
        count = min(last - start, 4096)
        if paused or volume == 0:
            expected = array("h", [0]) * (2 * count)
        else:
            # Also handle a short loop or a block crossing the file boundary.
            expected = array("h", (reference[(2 * cursor + j) % (2 * cycle)]
                                   for j in range(2 * count)))
            if volume != 100:
                expected = array("h", (int(x * volume / 100) for x in expected))
        observed = samples[2 * start:2 * (start + count)]
        if expected != observed:
            diff = next(i for i, pair in enumerate(zip(expected, observed)) if pair[0] != pair[1])
            raise ValueError(f"T14 PCM mismatch at frame {start+diff//2}, channel {1+diff%2}: "
                             f"expected {expected[diff]}, got {observed[diff]}")
        energy += sum(x*x for x in observed)
        if not paused:
            cursor = (cursor + count) % cycle
    rms = math.sqrt(energy / (2 * (last-first))) if last > first else 0
    return cursor, rms


def verify_controls(wav, commands):
    folder = Path(wav).parent
    keys = Path(commands).read_text().split()
    evdev = {"p": 25, "n": 49, "minus": 12, "equal": 13}
    if any(key not in evdev for key in keys):
        raise ValueError("unknown QMP music key in control sequence")
    serial = (folder / "serial.log").read_text()
    events = [(int(key), int(frame)) for key, frame in
              re.findall(r"^MUSIC key=(\d+) frame=(\d+)$", serial, re.M)]
    if [key for key, _ in events] != [evdev[key] for key in keys]:
        raise ValueError("T14 guest music key-downs differ from the QMP sequence")
    states = re.findall(r"^(bgm[12]\.wav (?:PLAYING|PAUSED) \d+%)$", serial, re.M)
    heap = [int(n) for n in re.findall(r"^HEAP bytes=(\d+)$", serial, re.M)]
    stats = re.findall(r"^AUDIO min_audio_frames=(\d+) underruns=(\d+)$", serial, re.M)
    if len(heap) != 2 or heap[0] <= 0 or heap[0] != heap[1]:
        raise ValueError(f"T14 heap changed after both tracks were resident: {heap}")
    if len(stats) != 2 or any(int(minimum) <= 0 or int(count) for minimum, count in stats):
        raise ValueError(f"T14 audio queue statistics invalid: {stats}")
    rate, samples = read_stereo(wav)
    music = Path(__file__).resolve().parents[1] / "assets" / "music"
    refs = [read_stereo(music / f"bgm{i}.wav")[1] for i in (1, 2)]
    origin = align_start(samples, refs[0])
    if origin < 0:
        raise ValueError("T14 capture is missing the start of the first track")
    length = len(samples) // 2 - origin
    cuts = [frame for _, frame in events]
    if (not cuts or cuts != sorted(cuts) or cuts[0] < rate//5 or
            length - cuts[-1] < rate//4 or any(n % 480 for n in cuts)):
        raise ValueError(f"T14 recording does not span all control boundaries: {cuts}, {length=}")

    track, volume, paused, cursor, first = 0, 100, False, 0, 0
    expected_states, report = [], ["frame_start frame_end track paused volume cursor_start stereo_RMS"]
    for index, last in enumerate(cuts + [length]):
        previous = cursor
        cursor, rms = compare_segment(samples, refs[track], origin+first, origin+last,
                                      cursor, volume, paused)
        report.append(f"{first} {last} bgm{track+1}.wav {int(paused)} {volume} {previous} {rms:.1f}")
        first = last
        if index == len(keys):
            break
        key = keys[index]
        if key == "p":
            paused = not paused
        elif key == "n":
            track, paused, cursor = 1-track, False, 0
        elif key == "minus":
            volume = max(0, volume-10)
        else:
            volume = min(100, volume+10)
        expected_states.append(f"bgm{track+1}.wav {'PAUSED' if paused else 'PLAYING'} {volume}%")
    if expected_states != states:
        raise ValueError(f"T14 playback status differs from QMP controls: {states}")
    report.append(f"heap_bytes={heap[0]} -> {heap[1]} min_audio_frames={stats[-1][0]} underruns=0")
    (folder / "audio-check.txt").write_text("\n".join(report) + "\n")
    return f"{length/rate:.3f}s stereo PCM, {len(events)} controls, {report[-1]}"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--controls", metavar="QMP_KEYS", help="check T14 music commands against actual PCM")
    mode.add_argument("--bgm", metavar="REFERENCE", help="check 118+s against this music loop")
    args = parser.parse_args()
    try:
        if args.controls:
            print(verify_controls(args.wav, args.controls))
        elif args.bgm:
            verify_bgm(args.wav, args.bgm)
        else:
            verify(args.wav)
    except (OSError, EOFError, ValueError, wave.Error) as error:
        parser.exit(1, f"audio verification failed: {error}\n")
