"""T13 compares two scheduler workloads during one uninterrupted QEMU session."""
from collections import Counter, defaultdict
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import re
import time

from verify_audio import verify_bgm


class StressPhases:
    def __init__(self, qmp, expect):
        self.qmp, self.expect = qmp, expect
        self.phase = "baseline"
        self.started = time.monotonic()
        self.restored_directions = set()

    def advance(self, elapsed):
        age = time.monotonic() - self.started
        if ((self.phase == "baseline" and elapsed >= 30.5) or
                (self.phase == "stress" and age >= 120.8)):
            enable = self.phase == "baseline"
            self.qmp.key("f2", True)
            try:
                self.expect("Stress ON" if enable else "Stress OFF")
            finally:
                self.qmp.key("f2", False)
            self.phase = "stress" if enable else "recovery"
            self.started = time.monotonic()
        elif self.phase == "recovery" and age >= 3.25:
            if self.restored_directions == {"left", "right"} or age > 12:
                return None
        return self.phase

    def response(self, direction):
        if self.phase == "recovery":
            self.restored_directions.add(direction)


def snapshots(path):
    """Group each atomic snapshot with its per-thread context switch/tick counts."""
    groups = []
    for line in path.read_text().splitlines():
        if not line.startswith(("E2STAT ", "E2THREAD ")):
            continue
        kind, *items = line.split()
        fields = dict(item.split("=", 1) for item in items)
        for k in fields.keys() - {"name", "mode", "reason", "state"}:
            fields[k] = float(fields[k]) if k == "min_audio_ms" else int(fields[k])
        if kind == "E2STAT":
            if fields["reason"] == "start":
                groups.append([])
            if not groups:
                raise ValueError("E2STAT appeared before the initial measurement window")
            fields["threads"] = {}
            groups[-1].append(fields)
        else:
            row = groups[-1][-1]
            if (fields["mode"], fields["reason"]) != (row["mode"], row["reason"]):
                raise ValueError("E2THREAD does not match its E2STAT snapshot")
            name = fields["name"]
            if name in row["threads"]:
                raise ValueError(f"duplicate thread {name} in E2STAT")
            row["threads"][name] = fields
    if len(groups) != 3:
        raise ValueError(f"expected baseline, stress and recovery; got {len(groups)} windows")
    return groups


def check_window(rows, label, duration, end_reason):
    mode = "stress" if label == "stress" else "normal"
    if not rows or rows[0]["elapsed_ms"] != 0 or rows[-1]["reason"] != end_reason:
        raise ValueError(f"{label}: missing true start or terminal snapshot")
    first, last = rows[0], rows[-1]
    if last["elapsed_ms"] < duration:
        raise ValueError(f"{label}: measured {last['elapsed_ms']} ms; required {duration} ms")
    counters = ("frames", "switches", "iterations", "underruns")
    prev = first
    for row in rows:
        ms = row["elapsed_ms"]
        if row["mode"] != mode or row["underruns"] or row["total_underruns"]:
            raise ValueError(f"{label}: mode or audio underruns at {ms} ms")
        if (row["state"] != mode.upper() or row["stress_iters"] != row["total_iterations"] or
                abs(row["min_audio_ms"] - row["min_audio_frames"]/48) > 0.001):
            raise ValueError(f"{label}: state, audio time or iteration fields disagree at {ms} ms")
        if any(row["total_"+k] - first["total_"+k] != row[k] for k in counters):
            raise ValueError(f"{label}: window and cumulative counters disagree at {ms} ms")
        threads = row["threads"]
        if not {"gba", "bgm", "stress"} <= threads.keys():
            raise ValueError(f"{label}: missing game, BGM or enabled stress thread")
        if sum(t["switches"] for t in threads.values()) != row["switches"]:
            raise ValueError(f"{label}: thread switches do not sum to scheduler total")
        if mode == "normal" and (
                threads["stress"]["switches"] or threads["stress"]["ticks"] or row["iterations"]):
            raise ValueError(f"{label}: disabled stress thread ran at {ms} ms")
        if row is not first:
            dt = ms - prev["elapsed_ms"]
            if dt < 0 or dt > 6500 or (dt == 0 and row["reason"] == "periodic"):
                raise ValueError(f"{label}: invalid sample interval {dt} ms")
            if any(row[k] < prev[k] for k in counters):
                raise ValueError(f"{label}: counters went backwards")
            if not 0 < row["min_audio_frames"] <= 6*480:
                raise ValueError(f"{label}: invalid ring minimum {row['min_audio_frames']}")
            if dt >= 1000:
                required = ["gba", "bgm"] + (["stress"] if mode == "stress" else [])
                if (row["frames"] == prev["frames"] or
                        any(threads[n]["switches"] <= prev["threads"][n]["switches"] for n in required) or
                        (mode == "stress" and row["iterations"] <= prev["iterations"])):
                    raise ValueError(f"{label}: game, BGM or load stopped progressing at {ms} ms")
        prev = row
    return last


def screen_evidence(folder):
    evidence = defaultdict(list)
    pictures = Counter()
    for line in (folder / "live-input.txt").read_text().splitlines():
        if line.startswith("# screenshot "):
            _, _, phase, _, filename = line.split()
            if (folder / filename).stat().st_size < 480*320*3:
                raise ValueError(f"{phase}: missing full-resolution QMP screenshot")
            pictures[phase] += 1
        elif re.match(r"^\d", line):
            stamp, paddle, bx, by, key, catches, _, phase = line.split()
            evidence[phase].append((float(stamp), paddle, bx, by, key, int(catches)))
    lines = []
    for phase in ("baseline", "stress", "recovery"):
        rows = evidence[phase]
        if len(rows) < 2 or not pictures[phase]:
            raise ValueError(f"{phase}: missing visual samples")
        directions, chunks, balls = Counter(), set(), set()
        for prev, row in zip(rows, rows[1:]):
            sec, x, bx, by, _, _ = row
            key = prev[4]
            if bx != "None":
                balls.add((bx, by))
            if key in ("left", "right") and "None" not in (x, prev[1]):
                if (int(x)-int(prev[1])) * (-1 if key == "left" else 1) >= 2:
                    directions[key] += 1
                    chunks.add(min(2, int((sec-rows[0][0])//40)))
        catches = rows[-1][-1] - rows[0][-1]
        if (not directions["left"] or not directions["right"] or len(balls) < 2 or
                (phase == "stress" and (chunks != {0, 1, 2} or not catches))):
            raise ValueError(f"{phase}: insufficient playfield or input progress: {directions}, {catches=}")
        lines.append(f"{phase} screenshots={pictures[phase]} left_responses={directions['left']} "
                     f"right_responses={directions['right']} catches={catches}")
    return lines


def check_stress_results(folder):
    baseline, stress, restored = snapshots(folder / "serial.log")
    phases = [("baseline", check_window(baseline, "baseline", 30000, "toggle")),
              ("stress", check_window(stress, "stress", 120000, "toggle")),
              ("recovery", check_window(restored, "recovery", 3000, "final"))]
    if stress[-1]["total_iterations"] != restored[-1]["total_iterations"]:
        raise ValueError("stress iterations continued after F2 OFF")
    lines = ["phase seconds frames FPS switches switches/s minimum_frames minimum_ms underruns iterations"]
    for label, end in phases:
        seconds = end["elapsed_ms"] / 1000
        switches, frames, water = end["switches"], end["frames"], end["min_audio_frames"]
        lines.append(f"{label} {seconds:.3f} {frames} {frames/seconds:.2f} {switches} "
                     f"{switches/seconds:.2f} {water} {water/48:.2f} {end['underruns']} {end['iterations']}")
    lines.append("phase thread switches switch_share_pct ticks tick_share_pct")
    for label, end in phases:
        ticks = sum(t["ticks"] for t in end["threads"].values())
        for name, t in end["threads"].items():
            lines.append(f"{label} {name} {t['switches']} {100*t['switches']/end['switches']:.2f} "
                         f"{t['ticks']} {100*t['ticks']/ticks:.2f}")
    lines.extend(screen_evidence(folder))
    duration = sum(end["elapsed_ms"] for _, end in phases)/1000
    # The last score rest and WAV device shutdown can trim the audible endpoint.
    result = StringIO()
    with redirect_stdout(result):
        verify_bgm(folder / "out.wav", Path(__file__).resolve().parents[1]/"assets/music/bgm1.wav",
                   minimum_seconds=duration-0.25)
    audio = result.getvalue().strip()
    (folder / "audio-check.txt").write_text(audio+"\n")
    lines.append(audio)
    (folder / "comparison.txt").write_text("\n".join(lines)+"\n")
    print("\n".join(lines), flush=True)
