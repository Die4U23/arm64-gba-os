"""T13 compares two scheduler workloads during one uninterrupted QEMU session."""
from collections import Counter, defaultdict
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import re
import time

from verify_audio import verify_bgm

COUNTERS = ("frames", "switches", "iterations", "underruns")
THREADS = {"boot", "idle", "gba", "bgm", "stress"}
STAT_FIELDS = {"mode", "reason", "state", "elapsed_ms", "fps_milli", "min_audio_frames",
               "min_audio_ms", "stress_iters", *COUNTERS, *("total_"+k for k in COUNTERS)}
THREAD_FIELDS = {"mode", "reason", "name", "switches", "ticks", "total_switches", "total_ticks"}


class StressPhases:
    def __init__(self, qmp, expect):
        self.qmp, self.expect = qmp, expect
        self.phase = "baseline"
        self.started = time.monotonic()
        self.restored_directions = set()
        self.have_recovery_sample = False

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
        elif self.phase == "recovery":
            # A game-over/title transition spans several seconds. Let the
            # ordinary gameplay deadline bound this phase and require actual
            # input in both directions after the mode change.
            if age >= 3.25 and self.restored_directions == {"left", "right"}:
                return None
            self.have_recovery_sample = True
        return self.phase

    def response(self, direction):
        if self.phase == "recovery" and self.have_recovery_sample:
            self.restored_directions.add(direction)


def snapshots(path):
    """Group each atomic snapshot with its per-thread context switch/tick counts."""
    groups = []
    for number, line in enumerate(path.read_text().splitlines(), 1):
        if not line.startswith(("E2STAT ", "E2THREAD ")):
            continue
        kind, *items = line.split()
        fields = dict(item.split("=", 1) for item in items)
        required = STAT_FIELDS if kind == "E2STAT" else THREAD_FIELDS
        if len(items) != len(fields) or fields.keys() != required:
            raise ValueError(f"{path}:{number}: duplicate or unexpected fields in {kind}, "
                             f"missing={sorted(required-fields.keys())}, extra={sorted(fields.keys()-required)}")
        for k in required - {"name", "mode", "reason", "state"}:
            if not re.fullmatch(r"\d+\.\d{3}" if k == "min_audio_ms" else r"\d+", fields[k]):
                raise ValueError(f"{path}:{number}: invalid {k}={fields[k]}")
            fields[k] = float(fields[k]) if k == "min_audio_ms" else int(fields[k])
        if kind == "E2STAT":
            if fields["reason"] == "start":
                groups.append([])
            if not groups:
                raise ValueError("E2STAT appeared before the initial measurement window")
            fields["threads"] = {}
            groups[-1].append(fields)
        else:
            if not groups:
                raise ValueError(f"{path}:{number}: E2THREAD appeared before an E2STAT snapshot")
            row = groups[-1][-1]
            if (fields["mode"], fields["reason"]) != (row["mode"], row["reason"]):
                raise ValueError("E2THREAD does not match its E2STAT snapshot")
            name = fields["name"]
            if name in row["threads"]:
                raise ValueError(f"duplicate thread {name} in E2STAT")
            row["threads"][name] = fields
    if len(groups) != 3:
        raise ValueError(f"expected baseline, stress and recovery; got {len(groups)} windows")
    for previous, current in zip(groups, groups[1:]):
        end, start = previous[-1], current[0]
        if (any(end["total_"+k] != start["total_"+k] for k in COUNTERS) or
                end["threads"].keys() != start["threads"].keys() or
                any(end["threads"][n][k] != start["threads"][n][k] for n in end["threads"]
                    for k in ("total_switches", "total_ticks"))):
            raise ValueError(f"lifetime counters changed across atomic F2 boundary {start['mode']}")
    return groups


def check_window(rows, label, duration, end_reason):
    mode = "stress" if label == "stress" else "normal"
    if not rows or rows[0]["elapsed_ms"] != 0 or rows[-1]["reason"] != end_reason:
        raise ValueError(f"{label}: missing true start or terminal snapshot")
    first, last = rows[0], rows[-1]
    if last["elapsed_ms"] < duration:
        raise ValueError(f"{label}: measured {last['elapsed_ms']} ms; required {duration} ms")
    prev = first
    for row in rows:
        ms = row["elapsed_ms"]
        if row is not first and row is not last and row["reason"] not in ("periodic", "query"):
            raise ValueError(f"{label}: unexpected sample reason {row['reason']} at {ms} ms")
        if row["mode"] != mode or row["underruns"] or row["total_underruns"]:
            raise ValueError(f"{label}: mode or audio underruns at {ms} ms")
        # elapsed_ms is truncated from microseconds; the guest rounds milli-FPS.
        fps = row["fps_milli"]
        if ((not ms and (fps or row["frames"])) or
                (ms and not row["frames"]*1e6/(ms+1)-0.5 <= fps <= row["frames"]*1e6/ms+0.5)):
            raise ValueError(f"{label}: FPS {fps}/1000 disagrees with {row['frames']} frames in {ms} ms")
        if (row["state"] != mode.upper() or row["stress_iters"] != row["total_iterations"] or
                abs(row["min_audio_ms"] - row["min_audio_frames"]/48) > 0.001):
            raise ValueError(f"{label}: state, audio time or iteration fields disagree at {ms} ms")
        if any(row["total_"+k] - first["total_"+k] != row[k] for k in COUNTERS):
            raise ValueError(f"{label}: window and cumulative counters disagree at {ms} ms")
        threads = row["threads"]
        if threads.keys() != THREADS:
            raise ValueError(f"{label}: unexpected live thread set at {ms} ms: {sorted(threads)}")
        for name, t in threads.items():
            for k in ("switches", "ticks"):
                if (t["total_"+k]-first["threads"][name]["total_"+k] != t[k] or
                        t[k] < prev["threads"][name][k]):
                    raise ValueError(f"{label}: inconsistent {name}.{k} at {ms} ms")
        if any(sum(t[k] for t in threads.values()) != row[k] for k in ("switches", "total_switches")):
            raise ValueError(f"{label}: thread switches do not sum to scheduler total")
        if threads["boot"]["switches"] or threads["boot"]["ticks"]:
            raise ValueError(f"{label}: bootstrap thread unexpectedly ran at {ms} ms")
        if mode == "stress" and (threads["idle"]["switches"] or threads["idle"]["ticks"]):
            raise ValueError(f"{label}: idle ran while normal-priority stress was runnable")
        if mode == "normal" and (
                threads["stress"]["switches"] or threads["stress"]["ticks"] or row["iterations"]):
            raise ValueError(f"{label}: disabled stress thread ran at {ms} ms")
        if not 0 < row["min_audio_frames"] <= 6*480 or row["min_audio_frames"] > prev["min_audio_frames"]:
            raise ValueError(f"{label}: invalid window minimum {row['min_audio_frames']}")
        if row is not first:
            dt = ms - prev["elapsed_ms"]
            if dt < 0 or dt > 6500 or (dt == 0 and row["reason"] == "periodic"):
                raise ValueError(f"{label}: invalid sample interval {dt} ms")
            if any(row[k] < prev[k] for k in COUNTERS):
                raise ValueError(f"{label}: counters went backwards")
            if dt >= 1000:
                required = ["gba", "bgm"] + (["stress"] if mode == "stress" else [])
                # A short, high-priority BGM refill may finish between ticks.
                # Its context-switch count and the independently recorded PCM
                # demonstrate execution. Long-running GBA and load must also accrue ticks.
                cpu_bound = ["gba", "stress"] if mode == "stress" else ["gba"]
                if (row["frames"] == prev["frames"] or
                        any(threads[n]["switches"] <= prev["threads"][n]["switches"] for n in required) or
                        any(threads[n]["ticks"] <= prev["threads"][n]["ticks"] for n in cpu_bound) or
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
    lines.append("phase thread switches_begin switches_end switches switch_share_pct "
                 "ticks_begin ticks_end ticks tick_share_pct")
    for (label, end), rows in zip(phases, (baseline, stress, restored), strict=True):
        ticks = sum(t["ticks"] for t in end["threads"].values())
        if not ticks or not end["switches"]:
            raise ValueError(f"{label}: cannot calculate shares without ticks and switches")
        for name, t in end["threads"].items():
            first = rows[0]["threads"][name]
            lines.append(f"{label} {name} {first['total_switches']} {t['total_switches']} "
                         f"{t['switches']} {100*t['switches']/end['switches']:.2f} "
                         f"{first['total_ticks']} {t['total_ticks']} {t['ticks']} {100*t['ticks']/ticks:.2f}")
    lines.extend(screen_evidence(folder))
    result = StringIO()
    with redirect_stdout(result):
        verify_bgm(folder / "out.wav", Path(__file__).resolve().parents[1]/"assets/music/bgm1.wav",
                   minimum_seconds=120, trace=folder/"pcm-boundaries.tsv")
    audio = result.getvalue().strip()
    (folder / "audio-check.txt").write_text(audio+"\n")
    lines.append(audio)
    (folder / "comparison.txt").write_text("\n".join(lines)+"\n")
    print("\n".join(lines), flush=True)
