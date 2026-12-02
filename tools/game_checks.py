"""QMP gameplay observations for the course's pinned Javreak-Out ROM."""
import re
import time
from queue import Empty
from qmp_client import GuestNotRunning


class LiveEnd:
    """Observe T09's final 120s GAMESTAT and E2 snapshot; leave PASS for the runner."""
    def __init__(self, messages):
        self.messages = messages
        self.duration_ms = None
        self.finished = False

    def poll(self, wait=0):
        limit = time.monotonic() + wait
        while not self.finished:
            try:
                line = self.messages.get(timeout=max(0, limit-time.monotonic()))
            except Empty:
                return False
            if line is None or line.startswith(("[PASS]", "[FAIL]")):
                raise ValueError(f"T09 terminal markers missing before {line or 'serial EOF'}")
            stat = re.match(r"^GAMESTAT ms=(\d+) ", line)
            if stat and int(stat[1]) >= 120_000:
                self.duration_ms = int(stat[1])
            if line.startswith("E2STAT mode=normal reason=final "):
                if self.duration_ms is None:
                    raise ValueError("T09 stopped before its 120-second GAMESTAT")
                self.finished = True
        return True


def capture(qmp, folder, name):
    path = folder / f"{name}.ppm"
    qmp.screendump(path)
    with path.open("rb") as stream:
        magic = stream.readline().strip()
        dims = stream.readline()
        while dims.startswith(b"#"):
            dims = stream.readline()
        if magic != b"P6" or dims.split() != [b"480", b"320"] or stream.readline().strip() != b"255":
            raise ValueError(f"{path.name}: expected 480x320 RGB PPM")
        pixels = stream.read()
    if len(pixels) != 480 * 320 * 3:
        raise ValueError(f"{path.name}: incomplete screenshot")
    return pixels


def paddle_x(pixels):
    # The pinned platform_s.bmp and platform_l.bmp each have a single cyan
    # band on native scanline 146. Its width is 18 or 34 pixels respectively,
    # with a contrasting inset immediately below. Inspect the actual 2x display.
    def cyan(x, y):
        i = (y * 2 * 480 + x * 2) * 3
        r, g, b = pixels[i:i+3]
        return g > 140 and b > 140 and r < min(g, b) // 3 and abs(g - b) < 20
    centers = []
    first = None
    for x in range(241):
        if x < 240 and cyan(x, 146):
            if first is None:
                first = x
        elif first is not None:
            width = x - first
            center = (first + x) // 2
            # At the left/right travel limits the outermost cyan pixel can
            # be clipped. Recover the midpoint from the opposite, intact edge.
            if width in (17, 33) and first == 0:
                center = x - (width + 1) // 2
                width += 1
            elif width in (17, 33) and x == 240:
                center = first + (width + 1) // 2
                width += 1
            if width in (18, 34) and cyan(center, 145) and not cyan(center, 147):
                centers.append(center)
            first = None
    if len(centers) != 1:
        raise ValueError(f"could not identify a unique paddle (candidates {centers})")
    return centers[0]


def inspect_steps(qmp, folder, step):
    step(b"b")
    initial = capture(qmp, folder, "initial")
    start_x = paddle_x(initial)
    for key, sign in (("left", -1), ("right", 1)):
        step(b"l")
        qmp.key(key, True)
        try:
            step(b"f")
            held = paddle_x(capture(qmp, folder, key + "-held"))
        finally:
            qmp.key(key, False)
        step(b"s")
        edge = paddle_x(capture(qmp, folder, key + "-release-edge"))
        step(b"f")
        released = paddle_x(capture(qmp, folder, key + "-released"))
        step(b"f")
        stopped = paddle_x(capture(qmp, folder, key + "-stopped"))
        # The displayed image can lag the key latch by one native frame (2 px).
        # Require an additional eight unpressed frames with identical paddle x.
        if ((held - start_x) * sign < 4 or abs(edge-held) > 2 or
                abs(released-held) > 2 or stopped != released):
            raise ValueError(f"{key}: baseline={start_x}, held={held}, edge={edge}, released={released}, stopped={stopped}")
        print(f"T08 {key}: x={start_x} -> {held}; release edge={edge}, released={released}, stopped={stopped}")
    step(b"l")
    step(b"f")
    later = capture(qmp, folder, "gameplay-after")
    # Watch the playfield above the paddle, independently of directional motion.
    region = slice(2 * 48 * 480 * 3, 2 * 137 * 480 * 3)
    if initial[region] == later[region]:
        raise ValueError("no playfield progression across eight unpressed frames")


def ball_center(pixels):
    # Javreak-Out's white ball has two central rows KWWWWWWK. Distinguish
    # it from white HUD/background details using the adjacent KWWWWK row.
    black, white = b"\x00" * 6, b"\xff" * 6  # each native pixel is 2x wide
    band = black + white * 6 + black
    narrow = black + white * 4 + black
    pitch = 480 * 3
    index = 2 * 8 * pitch
    while True:
        index = pixels.find(band, index, 2 * 149 * pitch)
        if index < 0:
            return None
        y, offset = divmod(index, pitch)
        x, phase = divmod(offset, 6)
        if (not phase and not y % 2 and
                pixels.startswith(band, index + 2 * pitch) and
                pixels.startswith(narrow, index - 2 * pitch + 6)):
            return x + 4, y // 2 + 1
        index += 1


def opening_bricks(pixels):
    colors = ((123, 0, 0), (0, 99, 123), (0, 123, 0), (123, 123, 0), (41, 0, 74))
    visible = set()
    for row, rgb in enumerate(colors):
        for col in range(6):
            offset = 6 * ((22 + row * 12) * 480 + 40 + col * 32)
            if any(pixels[offset+d:offset+d+3] == bytes(rgb) for d in (-30, 0, 30)):
                visible.add((row, col))
    return visible


def reflected_x(x):
    # Fold a projected trajectory at the two walls, allowing for the ball radius.
    left, right = 4, 235
    return right - abs((x-left) % (2 * (right-left)) - (right-left))


def game_over_screen(pixels):
    # On the pinned ROM the G of GAME and O of OVER appear on the same
    # column. Sample their white strokes and black shadow, ignoring the
    # transparent parts through which different levels are visible.
    rows = ((52, "..WWWWB"), (60, ".WWB.BBB"), (64, ".WWBWWWB"),
            (84, "..WWWWB"), (96, ".WWB.WWB"), (108, ".BWWWWBB"))
    colors = {"W": b"\xff\xff\xff", "B": b"\0\0\0"}
    for y, pattern in rows:
        for column, kind in enumerate(pattern):
            if kind in colors:
                offset = 6 * (y * 480 + 56 + 4*column)
                if pixels[offset:offset+3] != colors[kind]:
                    return False
    return True


def exercise_live(qmp, folder, proc, deadline, title, phases=None, terminal=None):
    from pathlib import Path
    from tempfile import TemporaryDirectory

    start = time.monotonic()
    case = "T13" if phases else "T09"
    # The upper logo stays in place over an animated background. Learn its
    # white lettering from this guest's actual title before starting the game.
    title_ink = [6*(y*480+x) for y in range(25, 45, 2) for x in range(30, 210, 2)
                 if title[6*(y*480+x):6*(y*480+x)+3] == b"\xff"*3]
    if len(title_ink) < 40:
        raise ValueError("title logo not visible before initial Start")
    next_check = next_action = start
    last_field = None
    last_change = start
    catches = failures = 0
    directions = {"left": 0, "right": 0}
    thirds = set()
    held = None
    prev_ball = prev_paddle = last_dy = None
    last_button = 0.0
    first_bricks = prior_missing = None
    removed = set()
    board_was_missing = False
    probe = 0
    last_capture = start
    pixels = None
    with TemporaryDirectory(prefix="kernboy-live-") as temp, (folder / "live-input.txt").open("w") as log:
        temp = Path(temp)
        last_phase = None
        log.write("seconds paddle ball_x ball_y key catches missing_bricks" + (" phase" if phases else "") + "\n")
        try:
            while not terminal or not terminal.poll():
                now = time.monotonic()
                if now >= deadline:
                    raise TimeoutError(f"{case} timed out during live gameplay")
                if proc.poll() is not None:
                    raise EOFError(f"{case} guest exited during live gameplay")
                if now < next_action:
                    time.sleep(next_action - now)
                now = time.monotonic()
                elapsed = now-start
                phase = phases.advance(elapsed) if phases else "play"
                if phase is None:
                    break
                if phase != last_phase:
                    next_check = now
                    last_phase = phase
                next_action = now + 0.075
                pixels = capture(qmp, temp, "current")
                captured = time.monotonic()
                if terminal and captured-last_capture > 1:
                    raise ValueError(f"T09 missing QMP samples for {captured-last_capture:.3f}s")
                last_capture = captured
                # Check every capture. Five-second evidence images alone can
                # all land while the moving ball is above/below a cropped area.
                field = pixels[2*16*480*3:2*143*480*3]
                if field != last_field:
                    last_change = now
                    last_field = field
                elif now-last_change >= 10:
                    raise ValueError(f"{case} playfield stayed unchanged for 10s at {elapsed:.1f}s")
                ball = ball_center(pixels)
                try:
                    paddle = paddle_x(pixels)
                except ValueError:
                    paddle = None
                if paddle is not None and prev_paddle is not None and held is not None:
                    delta = paddle - prev_paddle
                    if delta * (-1 if held == "left" else 1) >= 2:
                        directions[held] += 1
                        thirds.add(min(2, int(elapsed // 40)))
                        if phases:
                            phases.response(held)

                if paddle is not None:
                    bricks = opening_bricks(pixels)
                    if first_bricks is None:
                        if len(bricks) != 30:
                            raise ValueError("live session did not start with the opening brick layout")
                        first_bricks = bricks
                    missing = first_bricks - bricks
                    if prior_missing is not None and not board_was_missing:
                        # A ball covering one pixel for one sample cannot prove a brick broke.
                        newly_removed = missing.intersection(prior_missing) - removed
                        if newly_removed:
                            removed.update(newly_removed)
                            if len(removed) == len(newly_removed):
                                (folder / "first-brick.ppm").write_bytes((temp/"current.ppm").read_bytes())
                    prior_missing = missing
                board_was_missing = paddle is None

                if now >= next_check:
                    path = folder / f"live-{probe:02d}-before.ppm"
                    path.write_bytes((temp/"current.ppm").read_bytes())
                    if phases:
                        log.write(f"# screenshot {phase} {elapsed:.3f} {path.name}\n")
                    next_check += 5
                    probe += 1
                    log.flush()

                key = None
                if ball is not None and paddle is not None:
                    bx, by = ball
                    dx = bx-prev_ball[0] if prev_ball else 0
                    dy = by-prev_ball[1] if prev_ball else 0
                    if (prev_ball and last_dy is not None and last_dy > 0 and dy < 0
                            and prev_paddle is not None and prev_ball[1] >= 127 and abs(prev_ball[0]-prev_paddle) <= 22):
                        catches += 1
                        if catches == 1:
                            (folder/"first-catch.ppm").write_bytes((temp/"current.ppm").read_bytes())
                    if dy:
                        last_dy = dy
                    # Aim ahead while descending. Offset the impact point to
                    # change the rebound angle and reach new columns of bricks.
                    target = reflected_x(bx + dx * (139-by) / dy) if dy > 0 else bx
                    offset = (4 if catches % 2 == 0 else -4) if by > 106 else (9 if int(elapsed*2)%2 else -9)
                    target = min(226, max(14, target + offset))
                    if abs(target-paddle) >= 3:
                        key = "left" if target < paddle else "right"
                if key != held:
                    if held: qmp.key(held, False)
                    if key: qmp.key(key, True)
                    held = key
                # A is the normal serve action after the ball attaches to the
                # paddle. It also makes level/life transitions recoverable.
                if now - last_button >= 0.8:
                    button = "z" if paddle is not None else None
                    if paddle is None:
                        if game_over_screen(pixels):
                            button = "z"
                            log.write(f"# {elapsed:.3f} A pressed on GAME OVER\n")
                        elif sum(pixels[i:i+3] == b"\xff"*3 for i in title_ink) > 0.9*len(title_ink):
                            button = "ret"
                    if button:
                        qmp.key(button, True)
                        time.sleep(0.045)
                        qmp.key(button, False)
                        if button == "ret":
                            log.write(f"# {elapsed:.3f} Start pressed on the title after a game over\n")
                    last_button = now
                if paddle is None and prev_paddle is not None:
                    failures += 1
                log.write(f"{elapsed:.3f} {paddle} {ball[0] if ball else None} "
                          f"{ball[1] if ball else None} {held or '-'} {catches} {len(removed)}"
                          + (f" {phase}" if phases else "") + "\n")
                prev_ball, prev_paddle = ball, paddle
        except GuestNotRunning:
            # PSCI can stop the CPU between the last screenshot and key-up.
            # Require both real shutdown and the guest's 120s terminal serial.
            if (not terminal or qmp.command("query-status")["status"] != "shutdown" or
                    not terminal.poll(wait=1)):
                raise
        finally:
            if held and phases and proc.poll() is None:
                qmp.key(held, False)
        if terminal:
            end = time.monotonic()
            if not terminal.finished or pixels is None or end-last_capture > 1:
                raise ValueError("T09 has no recent QMP capture at the guest's final snapshot")
            # T09 keeps QMP alive after SYSTEM_OFF so this reads the actual
            # terminal scanout, even when it equals the last sampled frame.
            capture(qmp, folder, "live-final")
            final_capture = time.monotonic()
            log.write(f"# final guest_ms={terminal.duration_ms} last_capture_s={last_capture-start:.3f} "
                      f"terminal_s={end-start:.3f} final_capture_s={final_capture-start:.3f} "
                      "screenshot=live-final.ppm\n")
    if not catches or not removed:
        raise ValueError(f"no verified paddle catch or destroyed brick: {catches=}, {removed=}")
    if min(directions.values()) < 2 or thirds != {0, 1, 2}:
        raise ValueError(f"insufficient observed paddle responses {directions}, thirds={sorted(thirds)}")
    print(f"{case} observed paddle responses: {directions}; catches={catches}, "
          f"opening bricks removed={len(removed)}, board transitions={failures}")


def launch_game(qmp, step, title_folder=None):
    step(b"i")  # 540 unpressed frames: finish intro and fade into title.
    title = capture(qmp, title_folder, "title") if title_folder else None
    qmp.key("ret", True)
    step(b"s")
    step(b"s")
    qmp.key("ret", False)
    # Level 1 constructs its bricks incrementally before enabling gameplay.
    step(b"t")  # Same 420 neutral frames as the native mGBA probe.
    qmp.key("z", True)
    step(b"s")  # GBA A launches the ball from the ready screen.
    qmp.key("z", False)
    step(b"s")
    return title


def exercise_game(case, folder, proc, messages, qmp, until, deadline):
    def send(command):
        proc.stdin.write(command)
        proc.stdin.flush()

    def step(command):
        send(command)
        until(messages, "[READY] STEP", deadline)

    until(messages, "[READY] CONTROL", deadline)
    title = launch_game(qmp, step, folder if case in ("T09", "T13") else None)
    if case == "T08":
        inspect_steps(qmp, folder, step)
        send(b"q")
    elif case in ("T09", "T13"):
        send(b"r")
        until(messages, "[READY] LIVE", deadline)
        if case == "T13":
            from stress_checks import StressPhases
            phases = StressPhases(qmp, lambda target: until(messages, target, min(time.monotonic()+8, deadline)))
            exercise_live(qmp, folder, proc, deadline, title, phases)
            send(b"q")
        else:
            exercise_live(qmp, folder, proc, deadline, title, terminal=LiveEnd(messages))
    else:
        raise ValueError(f"unexpected gameplay case {case}")


def check_game_stats(folder):
    pattern = re.compile(r"GAMESTAT ms=(\d+) frames=(\d+) switches=(\d+) "
                         r"min_audio_frames=(\d+) underruns=(\d+)")
    rows = [tuple(map(int, m.groups())) for m in pattern.finditer((folder / "serial.log").read_text())]
    if len(rows) < 2 or rows[0][0] != 0 or rows[-1][0] < 120_000:
        raise ValueError("GAMESTAT does not span the required 120 seconds")
    if any(row[4] != 0 or not 0 < row[3] <= 6*480 for row in rows):
        raise ValueError("T09 requires a valid nonzero audio watermark and zero underruns at every sample")
    rates = []
    for prev, curr in zip(rows, rows[1:]):
        ms, frames, switches, water, underruns = curr
        dt = ms - prev[0]
        # A final partial interval can follow a regular sample. No 5 s sample
        # may be missing, and the counts must advance across every full interval.
        if dt <= 0 or dt > 6500 or frames < prev[1] or switches < prev[2]:
            raise ValueError(f"invalid GAMESTAT progress at {ms} ms")
        if dt >= 1000 and (frames == prev[1] or switches == prev[2]):
            raise ValueError(f"game or scheduler stalled at {ms} ms")
        if water > prev[3]:
            raise ValueError(f"cumulative audio minimum increased at {ms} ms: {water}")
        rates.append((ms, (frames-prev[1])*1000/dt, switches-prev[2], water, underruns))
    table = ["elapsed_ms fps switches_delta min_audio_frames underruns"]
    table.extend(f"{ms} {fps:.2f} {switches} {water} {count}" for ms,fps,switches,water,count in rates)
    (folder / "runtime-stats.txt").write_text("\n".join(table) + "\n")
    avg = (rows[-1][1] - rows[0][1]) * 1000 / rows[-1][0]
    print(f"T09 {rows[-1][0]/1000:.3f}s, mean {avg:.2f} FPS, "
          f"switches={rows[-1][2]-rows[0][2]}, min_audio_frames={min(r[3] for r in rows[1:])}, "
          "underrun delta=0")
