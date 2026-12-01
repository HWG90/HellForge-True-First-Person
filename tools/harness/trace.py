#!/usr/bin/env python3
"""Read the mod's per-frame "Trace:" lines (written for 0.5 s after each State edge) and judge continuity.

  trace.py [LOG]        default: the newest session's mod log

For each edge window: frames, the largest step of the forwarded eye between two frames (m), the largest change of
that step from one frame to the next (a pop shows here; an ease does not), and the largest correction applied.
A window is called a pop when the step changes by more than POP_M between two frames.

The game can set the camera twice in one frame (seen on the frame the view leaves the native view: kind 6, then
kind 4, 0.7 ms apart). Those are two setter samples of one frame; the reader keeps the later call.
Read as two frames, the second "stands still" and the body's own travel on the next frame reads as a pop.
A row is the same frame again only when it comes under SAME_FRAME_MS after that frame's FIRST row and either its
kind differs or its eye is where the kept row's is. The time alone does not say it: above 200 frames a second every
frame is under 5 ms after the one before, and measured against the row just kept a whole window became one row.
With hand tracing enabled, DrawView rows give the evaluated camera and lens at the primary draw. Use them to
check whether the draw received the forwarded eye. The head setter's recorded eye plus its `veil` displacement
gives the head-camera position after helmet clearance.
"""
import re
import sys
from bisect import bisect_right
from math import degrees, dist, hypot
from pathlib import Path

HF = Path.home() / ".local/share/hellforge-prefix/pfx/drive_c/users/steamuser/Documents/HellForge"
POP_M = 0.03
SAME_FRAME_MS = 5.0   # a row this soon after a frame's first row can be that frame set again
SAME_EYE_M = 0.002    # "the same eye": the rows of one frame differed by 0.0001 m in the game
TRACE = re.compile(r"Trace: t=(-?[\d.]+) kind=(\d+) eye_world=\(([-\d. ]+)\) step=([-\d.]+)(?:.*?correction=([-\d.]+))?")
# The same line with what 0.6.0-feel.23 and later builds add to it, each part only where the line has it.
WHOLE = re.compile(r"^(\d+):(\d+):(\d+)\.(\d+) Trace: t=(-?[\d.]+) kind=(\d+) eye_world=\(([-\d. ]+)\) step=[-\d.]+(?: wanted=\(([-\d. ]+)\))?"
                   r"(?:.*? correction=([-\d.]+))?(?:.*? root=\(([-\d. ]+)\))?(?:.*? looked=(\d))?(?:.*? taken=(\S+))?(?:.*? tick=([\d.]+))?")
GAP_MS = 80.0   # two traced frames further apart than this are not consecutive (30 frames a second in the harness)
DRAW_VIEW = re.compile(
    r"^(\d+:\d+:\d+\.\d+) DrawView: frame=(\d+) tick=([\d.]+) world=([0-9a-f]+)"
    r" camera=[0-9a-f]+ eye=\(([-\d.]+) ([-\d.]+) ([-\d.]+)\) fov=([\d.]+)$")
# What later builds put after "tick=", read apart so that the line may grow: which way the view pointed (0.6.0-feel.49),
# and what the arm drive drew in the frame and whether the eye opened the window itself (round 13: sock, arms, eye_edge).
VIEW = re.compile(r" view=\(([-\d. ]+)\)")
DRAWN = re.compile(r" sock=(-?[\d.]+) arms=(\d+)(?: eye_edge=(\d))?")
# Round 19: the helmet veil's move of the eye handed to the game, after eye_edge=: "veil=0" or "veil=(x y z)".
VEIL = re.compile(r" veil=(?:\(([-\d. ]+)\)|0\b)")
# What the head camera's eye damping added to the wanted eye (0.6.0-feel.48 on): the raw target is wanted less it.
DAMP = re.compile(r" damp=\(([-\d. ]+)\)")
TURN = re.compile(r" turn=\(([-\d. ]+)\)")   # round 24: the direction the frame was shown with (unit vector; zeros: not known)
# Round 60: the landing dip's move of the eye (src/motion_math.h TFP_MOTION_LANDING_DIP): wanted motion, already in
# eye_world, vertical and downward. frames() takes it off the eye before any judge reads it, and no more of it than the
# model can make (its cap times the camera's share, read from src/motion_math.h): a larger "dip" is a snap.
DIP = re.compile(r" dip=(-?[\d.]+)")


def _dip_most():
    import pathlib
    header = (pathlib.Path(__file__).resolve().parents[2] / "src/motion_math.h").read_text()
    def value(name):
        return float(re.search(rf"#define {name} ([-\d.]+)", header)[1])
    return value("TFP_LANDING_DIP_CAP_M") * value("TFP_LANDING_DIP_CAMERA")


DIP_MOST_M = _dip_most()
# Round 24: a float. The presented eye's offset from the raw target (the wanted eye less the damping: the head camera's
# own eye, or the rig eye), the least it is over FLOAT_MS: a step judge (POP_M between two frames) does not see an eye
# that drifts 0.6 m off and back at 0.04 m a frame, which is how the clambers of the user's log of 2026-11-24 floated
# (feel.51; the matrix's vault passed). FLOAT_M: Stable's damping holds the eye up to 0.25 m behind the head by design.
FLOAT_MS = 300.0
FLOAT_M = 0.26


def newest():
    sessions = sorted((HF / "logs/sessions").iterdir(), key=lambda p: p.stat().st_mtime)
    return sessions[-1] / "mod-goose.true-first-person.log"


def windows(lines):
    edge, rows, first = None, [], None   # first: the time of the first row of the frame rows[-1] belongs to
    for line in lines:
        if " State: " in line:
            if rows:
                yield edge, rows
            edge, rows, first = line.split(" State: ", 1)[1].strip()[:70], [], None
            continue
        m = TRACE.search(line)
        if m and edge is not None:
            eye = [float(x) for x in m[3].split()]
            row = (float(m[1]), int(m[2]), eye, float(m[4]), float(m[5] or 0))
            again = bool(rows) and 0 <= row[0] - first < SAME_FRAME_MS and (
                row[1] != rows[-1][1] or sum((x - y) ** 2 for x, y in zip(row[2], rows[-1][2])) ** 0.5 < SAME_EYE_M)
            if again:
                rows[-1] = row
            else:
                rows.append(row); first = row[0]
    if rows:
        yield edge, rows


def _clock(ms):
    ms = int(round(ms)) % 86400000
    return "%02d:%02d:%02d.%03d" % (ms // 3600000, ms // 60000 % 60, ms // 1000 % 60, ms % 1000)


def frames(lines):
    """Every traced frame of `lines` in order of time, as dicts, whatever falls between them: at (the frame's own
    time), written (the stamp of its line), tick (ms), kind, eye, wanted, carried, root (None where the line has none), looked (None likewise), taken,
    view (the unit vector the view pointed along; None where the line has none), sock (m: the weapon socket as the arm
    drive drew it less the game's own, along the view), arms (0 not driven or not known, 1 driven and the game's joint
    values put back, 2 driven and the written values left, 3 driven in a hold) and eye_edge (1: the eye opened the
    window itself); those three are None on a line from before round 13. veil: how far the helmet veil moved the eye
    handed to the game in that frame (round 19), a vector, or None where it moved nothing or the line does not say
    (before round 19). "eye" is the eye before the veil; the eye shown is eye + veil. Round 60: "eye" is also without
    the landing dip (dip=, see DIP; row["dip"] is what was taken off, 0.0 for none): wanted motion is no jump.
    windows() ends a window at every State line, and frames on either side of one were never measured against each
    other (the Stable soak of 2026-11-24: 0.120 m at a landing, 08:18:55.525, with "State: left the native view"
    between its frames); nor were the frames a stretch of the log begins with before its first State line. Here a
    State line only says that "t=" counts from a new edge. The time is "tick=" (the helper's clock, 0.6.0-feel.41 on);
    without it the edge is placed by the line's own stamp, as tools/harness/replay.py does, to a millisecond or two.
    Two rows of one frame are one, the later, as in windows().
    The stamp of a line is when it was written, not when its frame was: the frames from before an edge are written
    with the edge, six or so under one stamp (08:10:44.575 in that soak is four frames over 130 ms). So "at" is the
    edge's time and "t=" where that is more than SAME_FRAME_MS before the stamp, and the stamp otherwise (a frame
    after the edge is written as it happens; the two differ by a millisecond or two and the stamp is what the log
    can be searched for). What tells two frames apart is the tick."""
    groups, group = [], []
    for line in lines:
        if " State: " in line:
            if group:
                groups.append(group)
            group = []
            continue
        m = WHOLE.match(line)
        if not m:
            continue
        def numbers(text):
            return [float(x) for x in text.split()] if text else None
        row = {"written": line[:12], "stamp": ((int(m[1]) * 60 + int(m[2])) * 60 + int(m[3])) * 1000 + int(m[4]), "t": float(m[5]), "kind": int(m[6]),
               "eye": numbers(m[7]), "wanted": numbers(m[8]), "carried": float(m[9] or 0), "root": numbers(m[10]),
               "looked": int(m[11]) if m[11] else None, "taken": m[12] or "-", "clock": float(m[13]) if m[13] else None}
        view, drawn = VIEW.search(line), DRAWN.search(line)
        row["view"] = numbers(view[1]) if view else None
        row["sock"], row["arms"] = (float(drawn[1]), int(drawn[2])) if drawn else (None, None)
        row["eye_edge"] = int(drawn[3]) if drawn and drawn[3] else None
        veil = VEIL.search(line)
        row["veil"] = numbers(veil[1]) if veil and veil[1] else None
        damp = DAMP.search(line)
        row["damp"] = numbers(damp[1]) if damp else None
        dip = DIP.search(line)   # round 60: only downward, at most DIP_MOST_M; 0.0 where the line has none
        row["dip"] = max(-DIP_MOST_M, min(0.0, float(dip[1]))) if dip else 0.0
        if row["dip"] and row["eye"]:
            row["eye"] = [row["eye"][0], row["eye"][1], row["eye"][2] - row["dip"]]
        turn = TURN.search(line)
        row["turn"] = numbers(turn[1]) if turn and any(float(x) for x in turn[1].split()) else None
        if group and row["t"] < group[-1]["t"] - 1:   # an edge without a State line: t starts again
            groups.append(group)
            group = []
        group.append(row)
    if group:
        groups.append(group)
    rows = []
    for group in groups:
        edge = min(row["stamp"] - row["t"] for row in group)   # a line is written at or after its frame
        for row in group:
            row["tick"] = row["clock"] if row["clock"] is not None else edge + row["t"]
            own = edge + row["t"]
            row["at"] = row["written"] if own >= row["stamp"] - SAME_FRAME_MS else _clock(own)
        rows.extend(group)
    rows.sort(key=lambda row: row["tick"])
    out, first = [], None
    for row in rows:
        again = bool(out) and 0 <= row["tick"] - first < SAME_FRAME_MS and (
            row["kind"] != out[-1]["kind"] or sum((x - y) ** 2 for x, y in zip(row["eye"], out[-1]["eye"])) ** 0.5 < SAME_EYE_M)
        if again:
            out[-1] = row
        else:
            out.append(row)
            first = row["tick"]
    return out


def raw_target(row, wanted="wanted"):
    """The eye the frame's camera gives before the mod keeps it (the continuity) or damps it: the wanted eye less what the
    damping added (round 24). None where the row has no wanted eye."""
    if not row.get(wanted):
        return None
    damp = row.get("damp")
    return [w - d for w, d in zip(row[wanted], damp)] if damp else list(row[wanted])


def held_offsets(rows, eye="eye", ms=FLOAT_MS, gap_ms=GAP_MS):
    """For every frame (rows: frames(), or replay.py's), the least offset of rows[i][eye] from raw_target() over the
    `ms` that end at it, where the frames there are no more than `gap_ms` apart and span at least `ms`: [(row, held)].
    A float is a frame whose held offset is over FLOAT_M."""
    out, start = [], 0
    offsets = []
    for row in rows:
        target = raw_target(row)
        offsets.append(None if target is None or not row.get(eye) else sum((a - b) ** 2 for a, b in zip(row[eye], target)) ** 0.5)
    for i, row in enumerate(rows):
        if offsets[i] is None or (i and row["tick"] - rows[i - 1]["tick"] > gap_ms) or (i and offsets[i - 1] is None):
            start = i
        if offsets[i] is None or row["tick"] - rows[start]["tick"] < ms:
            continue
        first = i
        while first > start and row["tick"] - rows[first - 1]["tick"] <= ms:
            first -= 1
        if first > start:  # the frame just before the span, so the span covers the whole time
            first -= 1
        out.append((row, min(offsets[first:i + 1])))
    return out


def largest_float(rows, eye="eye"):
    """(the largest held offset, its row) or (0.0, None)."""
    found = held_offsets(rows, eye)
    if not found:
        return 0.0, None
    row, held = max(found, key=lambda f: f[1])
    return held, row


# Round 62 check: the eye shown past the head. THE CATCH in a dive took the damping's speed over and, its step bound
# keeping it going, carried the eye on past a head that had stopped dead: 0.32 m below the head for 7 frames at 60
# frames a second (a prone head is 0.3 to 0.4 m off the ground: the floor); the second check found it 0.095 m to the
# side past the stopped head. The step judge (POP_M, the soak's 0.06 m) did not see it, each frame's step changing by
# under 0.058 m, nor the float (FLOAT_MS: 300 ms of offset where it lasted 120 to 150 ms).
# Here the head is the raw target (raw_target: the head camera's own eye) against the body root, as the damping and
# the catch work (a damping's lag behind a head rising on a falling body is below the head and ahead of it in the
# world). A stop: a frame in which the head moves slower than PAST_STILL_MPS after one in which it moved faster,
# having gone PAST_WAY_M or more over the PAST_WAY_MS before (its way: from where it was then to where it stopped).
# From the stop, while the head stays still (a frame at PAST_STILL_MPS or more ends it: the head moves on, or again)
# and for PAST_HOLD_MS, every frame is read (the time since the stop, not a number of frames: at 20 frames a second
# 150 ms is three). "Ahead": how far the eye is past the head the way it went, along its whole way and along each axis
# of that move (against the root, the world's axes) on which the head went PAST_AXIS_M or more: a pass to the side of
# a head that went down and aside is a small part of the whole way. A lag is behind the head (negative); only a
# carried speed puts the eye past it. And the eye must have gone further that way than the head since the move began,
# by as much (an eye that was ahead before the move is no carried speed). Past where the head stopped, too: a head
# drifting back after its stop (under PAST_STILL_MPS) leaves a lag between it and the stop, past the head but not past
# the stop (Stable 50-A 23:12:38.921). A head still moving is not read: a lag on a curve or after a turn is ahead of
# the head along some axis by its offset alone (Stable soak 50-A 23:06:04.334, the head up and forward 0.1 m and then
# aside; 67-A 11:24:06.662, the head on at 1.5 m/s after a jump of its rig). Only frames where the continuity carries
# no more than PAST_CARRIED_M are read: a carried correction keeps the eye where the camera was, anywhere against a
# target that jumped, and is the step judge's and the carry's own to judge. (Keeping a stop through a bounce of the
# head, a frame or two at speed within 0.10 m of it, reads one run of the logged eye, Bodycam 72-C 23:41:34.689: 0.148
# m below the head for 9 frames after a root that snapped 0.77 m up at .555, the head bouncing 1.95 m/s at .757; not
# kept, so that the logged eye of every soak is clean.) A fault: consecutive frames each over PAST_M past, at least
# PAST_FRAMES of them, shown for PAST_RUN_MS or more (from the frame before the run to its last: three frames at 60
# frames a second, two at 20 or 30, eight at 144).
PAST_M = 0.05
PAST_FRAMES = 2
PAST_RUN_MS = 48.0       # 50 ms, less a frame time's rounding (16.6 ms frames)
PAST_WAY_MS = 150.0
PAST_WAY_M = 0.10
PAST_AXIS_M = 0.05
PAST_STILL_MPS = 1.0
PAST_HOLD_MS = 300.0
PAST_CARRIED_M = 0.01


def past_runs(rows, eye="eye", gap_ms=GAP_MS):
    """Every run of consecutive frames more than PAST_M past a stopped head (see above), however short: [{"at", "until",
    "frames", "ms", "most", "axis"}] (the first frame's and the last frame's time, how many, how long they were shown,
    the most past in m, and where: "way" along the head's whole way, or "x", "y", "z" along that axis). past_head()
    keeps the faults; this is for the near misses."""
    runs, run, start = [], None, 0
    carried_key = "new_carried" if eye == "new_eye" else "carried"
    targets = [raw_target(row) if row.get(eye) and row.get("root") and abs(row.get(carried_key) or 0.0) <= PAST_CARRIED_M else None for row in rows]
    against = [[t - r for t, r in zip(target, row["root"])] if target else None for target, row in zip(targets, rows)]
    def close():
        if run:
            runs.append(run)
    stop, moving = None, False      # stop: (the stop's frame, the way's first frame, the stop's time)
    for i, row in enumerate(rows):
        broken = targets[i] is None or (i and (row["tick"] - rows[i - 1]["tick"] > gap_ms or targets[i - 1] is None))
        if broken:
            close(); run = None; start = i; stop = None; moving = False
            continue
        dt = (row["tick"] - rows[i - 1]["tick"]) / 1000.0
        speed = sum((a - b) ** 2 for a, b in zip(against[i], against[i - 1])) ** 0.5 / dt if dt > 0 else float("inf")
        if speed >= PAST_STILL_MPS:
            stop, moving = None, True     # the head moves (on, or again): no stop to be past
        else:
            if moving and stop is None:
                first = i
                while first > start and row["tick"] - rows[first - 1]["tick"] <= PAST_WAY_MS:
                    first -= 1
                if sum((a - b) ** 2 for a, b in zip(against[i], against[first])) ** 0.5 >= PAST_WAY_M:
                    stop = (i, first, row["tick"])
            moving = False
        if stop is not None and row["tick"] - stop[2] > PAST_HOLD_MS:
            stop = None
        ahead, where = 0.0, None
        if stop is not None:
            at, first = stop[0], stop[1]
            way = [a - b for a, b in zip(against[at], against[first])]
            went = sum(x * x for x in way) ** 0.5
            off = [e - t for e, t in zip(row[eye], targets[i])]
            travel = [(e - r) - (f - q) for e, r, f, q in zip(row[eye], row["root"], rows[first][eye], rows[first]["root"])]
            gone = [a - b for a, b in zip(against[i], against[first])]
            stopped = [(e - r) - h for e, r, h in zip(row[eye], row["root"], against[at])]
            # past the head that way and past where it stopped, and having gone further that way than the head did
            # since its move began
            ahead, where = min(sum(o * w for o, w in zip(off, way)) / went, sum(o * w for o, w in zip(stopped, way)) / went,
                               sum((x - g) * w for x, g, w in zip(travel, gone, way)) / went), "way"
            for k, name in enumerate("xyz"):
                if abs(way[k]) >= PAST_AXIS_M:
                    sign = 1.0 if way[k] > 0 else -1.0
                    along = min(off[k] * sign, stopped[k] * sign, (travel[k] - gone[k]) * sign)
                    if along > ahead:
                        ahead, where = along, name
        if ahead > PAST_M:
            if run is None:
                run = {"at": row.get("at"), "until": row.get("at"), "frames": 0, "ms": 0.0, "most": 0.0, "axis": where}
            run["frames"] += 1; run["until"] = row.get("at"); run["ms"] += row["tick"] - rows[i - 1]["tick"]
            if ahead > run["most"]:
                run["most"], run["axis"] = ahead, where
        else:
            close(); run = None
    close()
    return runs


def past_head(rows, eye="eye", gap_ms=GAP_MS):
    """The faults of past_runs(rows) (rows: frames(), or replay.py's): runs of at least PAST_FRAMES frames shown for
    PAST_RUN_MS or more in which rows[i][eye] is more than PAST_M ahead of raw_target() the way the target went (along
    its whole way or one of its axes), the way kept for PAST_HOLD_MS after the target stopped. A pause over `gap_ms`,
    a frame without a target, an eye or a root, or one carrying more than PAST_CARRIED_M ("carried"; "new_carried" for
    replay.py's "new_eye") starts the measure again."""
    return [run for run in past_runs(rows, eye=eye, gap_ms=gap_ms) if run["frames"] >= PAST_FRAMES and run["ms"] >= PAST_RUN_MS]


# Round 66: the feel model's numbers (src/wire_motion.h tfp_wire_motion_feel_second), at the very end of the once-a-second
# Feel line: cant= (deg, signed: + is the weapon's top to the right of the screen), sway= (mm), dip= (cm, a depth),
# landings=; and the event line of each landing (src/wire_motion.c): "Motion: landing fall=<m/s> depth=<cm>".
FEEL = re.compile(r"^(\d+:\d+:\d+(?:\.\d+)?) Feel: t=(-?[\d.]+) .*? cant=([-+]?[\d.]+) sway=([\d.]+) dip=([\d.]+) landings=(\d+)(?:\s|$)")
FEEL_MOTION = re.compile(r" motion=(?:on|off) action=([\w-]+) .*? speed=([-\d.]+)")
LANDING = re.compile(r"^(\d+:\d+:\d+(?:\.\d+)?) Motion: landing fall=([-\d.]+) depth=([-\d.]+)")


def stamp_s(stamp):
    """Seconds of the day of a log stamp "HH:MM:SS" or "HH:MM:SS.mmm"."""
    h, m, s = stamp.split(":")
    return int(h) * 3600 + int(m) * 60 + float(s)


def feel_rows(lines):
    """Every Feel line of `lines` that has the round-66 fields, as {at (s of the day), stamp, t, cant, sway, dip,
    landings, action, speed}; action and speed (the motion fragment's) are None where the line has no motion part.
    Lines of older builds (no cant=) are left out."""
    rows = []
    for line in lines:
        m = FEEL.match(line)
        if not m:
            continue
        motion = FEEL_MOTION.search(line)
        rows.append({"at": stamp_s(m[1]), "stamp": m[1], "t": float(m[2]), "cant": float(m[3]), "sway": float(m[4]),
                     "dip": float(m[5]), "landings": int(m[6]), "action": motion[1] if motion else None,
                     "speed": float(motion[2]) if motion else None})
    return rows


def landing_events(lines):
    """Every "Motion: landing" line of `lines` as {at, stamp, fall (m/s), depth (cm)}."""
    return [{"at": stamp_s(m[1]), "stamp": m[1], "fall": float(m[2]), "depth": float(m[3])}
            for m in (LANDING.match(line) for line in lines) if m]


# Round 76: the "Head:" lines (src/head_log.h). The counters are running totals, so the last line holds them; the
# per-line parts are what was left drawn and how long hiding was let go. A soak is bad for the head when hiding was let
# go with the view on, meshes were left drawn, or a frame was left behind the head (docs/design/specs/
# 2026-11-24-helmet-in-view.md "Round 76"). "kept through the held eye" is the round 76 rule at work: not bad, but
# where it shows, retail's gates would have drawn the body round the eye.
HEAD_LINE = re.compile(r"^(\d+:\d+:\d+(?:\.\d+)?) Head: kind=(\d+) (\w+):")
HEAD_FIELDS = {
    "again_ticks": re.compile(r"so far drawn again on (\d+) ticks"),
    "off_ticks": re.compile(r"view on without hiding on (\d+) ticks"),
    "leaves": re.compile(r"veil: (\d+) leaves"),
    "behind": re.compile(r"left behind the head on (\d+)"),
}
HEAD_LEFT = re.compile(r"left drawn (\d+)")
HEAD_LET_GO = re.compile(r"hiding was let go for (\d+) ms")
HEAD_HELD = re.compile(r"kept through the held eye on (\d+) ticks \((\d+) stretches\)")


def head_summary(lines):
    """The Head: lines of `lines`: {lines, again_ticks, off_ticks, leaves, behind (the last line's totals), left_on (the
    most meshes one line left drawn), let_go (each let-go's ms), held_ticks, held_stretches, bad}."""
    s = {"lines": 0, "again_ticks": 0, "off_ticks": 0, "leaves": 0, "behind": 0, "left_on": 0, "let_go": [],
         "held_ticks": 0, "held_stretches": 0}
    for line in lines:
        if not HEAD_LINE.match(line):
            continue
        s["lines"] += 1
        for key, pattern in HEAD_FIELDS.items():
            m = pattern.search(line)
            if m:
                s[key] = int(m[1])
        m = HEAD_LEFT.search(line)
        if m:
            s["left_on"] = max(s["left_on"], int(m[1]))
        m = HEAD_LET_GO.search(line)
        if m:
            s["let_go"].append(float(m[1]))
        m = HEAD_HELD.search(line)
        if m:
            s["held_ticks"], s["held_stretches"] = int(m[1]), int(m[2])
    s["bad"] = bool(s["off_ticks"] or s["left_on"] or s["behind"] or s["let_go"])
    return s


def head_text(s):
    if not s["lines"]:
        return "Head: no Head: lines (head visibility not bound, or a build before round 13)"
    text = (f"Head: {'BAD ' if s['bad'] else 'ok '}{s['lines']} lines; head hidden again within a tick at {s['again_ticks']} "
            f"re-shows ({s['leaves']} leaves of the native view); view on without hiding on {s['off_ticks']} ticks; "
            f"left drawn at most {s['left_on']}; left behind the head on {s['behind']} frames")
    if s["let_go"]:
        text += f"; let go {len(s['let_go'])} times (longest {max(s['let_go']):.0f} ms)"
    if s["held_ticks"]:
        text += f"; kept through the held eye on {s['held_ticks']} ticks ({s['held_stretches']} stretches)"
    return text


def draw_view_summary(lines):
    """Continuity of the camera at the primary draw, on runs with hand tracing."""
    frames = pairs = gaps = 0
    peak_step = peak_jump = peak_fov = 0.0
    step_at = jump_at = fov_at = None
    previous = previous_step = None
    for line in lines:
        row = DRAW_VIEW.match(line.rstrip())
        if not row:
            continue
        stamp, frame, tick, world = row[1], int(row[2]), float(row[3]), row[4]
        eye, fov = (float(row[5]), float(row[6]), float(row[7])), float(row[8])
        frames += 1
        if previous and world == previous[3] and frame == previous[1] + 1 and 0 < tick - previous[2] <= GAP_MS:
            pairs += 1
            step = tuple(current - prior for current, prior in zip(eye, previous[4]))
            size, lens = hypot(*step), degrees(abs(fov - previous[5]))
            if size > peak_step:
                peak_step, step_at = size, stamp
            if lens > peak_fov:
                peak_fov, fov_at = lens, stamp
            if previous_step is not None:
                jump = dist(step, previous_step)
                if jump > peak_jump:
                    peak_jump, jump_at = jump, stamp
            previous_step = step
        else:
            gaps += previous is not None
            previous_step = None
        previous = (stamp, frame, tick, world, eye, fov)
    return {"frames": frames, "pairs": pairs, "gaps": gaps, "eye_step_m": peak_step, "eye_step_at": step_at,
            "eye_jump_m": peak_jump, "eye_jump_at": jump_at, "fov_step_deg": peak_fov, "fov_step_at": fov_at}


def draw_head_alignment(lines):
    """Compare the draw to the latest head setter on the same clock, before and after its logged clearance."""
    setters = []
    draws = []
    for line in lines:
        if (row := DRAW_VIEW.match(line.rstrip())):
            draws.append((float(row[3]), tuple(float(row[i]) for i in (5, 6, 7))))
        elif (row := WHOLE.match(line)) and row[13]:
            veil = VEIL.search(line)
            offset = tuple(map(float, veil[1].split())) if veil and veil[1] else (0.0, 0.0, 0.0)
            setters.append((float(row[13]), int(row[6]), tuple(map(float, row[7].split())), offset, bool(veil)))
    setters.sort(key=lambda row: row[0])
    ticks = [row[0] for row in setters]
    count = 0
    before = after = clearance = 0.0
    for tick, eye in draws:
        i = bisect_right(ticks, tick) - 1
        if i < 0:
            continue
        setter_tick, kind, base, offset, recorded = setters[i]
        if kind != 4 or not recorded or tick - setter_tick > 50:
            continue
        count += 1
        before = max(before, dist(eye, base))
        after = max(after, dist(eye, tuple(p + shift for p, shift in zip(base, offset))))
        clearance = max(clearance, hypot(*offset))
    return {"matched": count, "before_clearance_m": before, "after_clearance_m": after, "clearance_m": clearance}


def main(argv):
    log = Path(argv[1]) if len(argv) > 1 else newest()
    lines = log.read_text(errors="replace").splitlines()
    pops = total = 0
    for edge, rows in windows(lines):
        steps = []
        for a, b in zip(rows, rows[1:]):
            steps.append(sum((x - y) ** 2 for x, y in zip(a[2], b[2])) ** 0.5)
        change = max((abs(q - p) for p, q in zip(steps, steps[1:])), default=0.0)
        kinds = "".join(str(k) if k < 10 else "x" for _, k, *_ in rows)
        pop = change > POP_M
        pops += pop; total += 1
        print(f"{'POP ' if pop else 'ok  '} {edge:70} frames {len(rows):3} max step {max(steps, default=0):.3f} m  step change {change:.3f} m  "
              f"correction {max((abs(r[4]) for r in rows), default=0):.3f} m  kinds {kinds[:40]}")
    print(f"{total - pops} of {total} edge windows without a pop (limit {POP_M} m between two frames' steps)")
    view = draw_view_summary(lines)
    if view["frames"]:
        print(f"Primary draw: {view['frames']} samples, {view['pairs']} consecutive pairs, {view['gaps']} gaps, "
              f"eye step {view['eye_step_m']:.4f} m, eye jump {view['eye_jump_m']:.4f} m, "
              f"field-of-view step {view['fov_step_deg']:.3f} degrees")
        head = draw_head_alignment(lines)
        if head["matched"]:
            print(f"Head camera: {head['matched']} draws with a recent setter, largest eye difference "
                  f"{head['before_clearance_m']:.5f} m before clearance, {head['after_clearance_m']:.5f} m after")
    return 1 if pops else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
