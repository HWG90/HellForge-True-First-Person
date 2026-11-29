#!/usr/bin/env python3
"""Read the mod's per-frame "Trace:" lines (written for 0.5 s after each State edge) and judge continuity.

  trace.py [LOG]        default: the newest session's mod log

For each edge window: frames, the largest step of the rendered eye between two frames (m), the largest change of
that step from one frame to the next (a pop shows here; an ease does not), and the largest correction applied.
A window is called a pop when the step changes by more than POP_M between two frames.

The game can set the camera twice in one frame (seen on the frame the view leaves the native view: kind 6, then
kind 4, 0.7 ms apart). Those are two Trace rows of one frame; the later one is what is drawn and is the one kept.
Read as two frames, the second "stands still" and the body's own travel on the next frame reads as a pop.
A row is the same frame again only when it comes under SAME_FRAME_MS after that frame's FIRST row and either its
kind differs or its eye is where the kept row's is. The time alone does not say it: above 200 frames a second every
frame is under 5 ms after the one before, and measured against the row just kept a whole window became one row.
"""
import re
import sys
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
# frames a second (a prone head is 0.3 to 0.4 m off the ground: the floor). The step judge (POP_M, the soak's 0.06 m)
# did not see it, each frame's step changing by under 0.058 m, nor the float (FLOAT_MS: 300 ms of offset where it
# lasted 120 to 150 ms). Here: "ahead", how far the eye is from the raw target (raw_target: the head camera's own eye)
# the way that target has gone against the body root over the last PAST_WAY_MS (where it went at least PAST_WAY_M: a
# head still on its body has no way; against the root, as the damping and the catch work: a damping's lag behind a head
# rising on a falling body is below the head and ahead of it in the world); a lag is behind it (negative), only a
# carried speed puts the eye ahead. And the eye must have gone further that way than the head over the span, by as much:
# a lag left from a move the head has turned back from is on the side the head now goes towards, ahead of it by the
# offset alone (the damping, Stable soak 50-A 23:06:04.334: the head up and forward 0.1 m, then aside). Only frames where the continuity
# carries no more than PAST_CARRIED_M are read: a carried correction keeps the eye where the camera was, anywhere
# against a target that jumped, and is the step judge's and the carry's own to judge. A run of more than PAST_FRAMES
# consecutive frames each over PAST_M ahead is a fault (a landing: the eye below the head).
PAST_M = 0.05
PAST_FRAMES = 3
PAST_WAY_MS = 150.0
PAST_WAY_M = 0.10
PAST_CARRIED_M = 0.01


def past_head(rows, eye="eye", gap_ms=GAP_MS):
    """The runs of frames (rows: frames(), or replay.py's) in which rows[i][eye] is more than PAST_M ahead of
    raw_target() the way the target has gone over the last PAST_WAY_MS, longer than PAST_FRAMES: [{"at", "until",
    "frames", "most"}] (the first frame's and the last frame's time, how many, the most ahead, m). A pause over `gap_ms`,
    a frame without a target, an eye or a root, or one carrying more than PAST_CARRIED_M ("carried"; "new_carried" for
    replay.py's "new_eye") starts the measure again."""
    runs, run, start = [], None, 0
    carried_key = "new_carried" if eye == "new_eye" else "carried"
    targets = [raw_target(row) if row.get(eye) and row.get("root") and abs(row.get(carried_key) or 0.0) <= PAST_CARRIED_M else None for row in rows]
    against = [[t - r for t, r in zip(target, row["root"])] if target else None for target, row in zip(targets, rows)]
    def close():
        if run and run["frames"] > PAST_FRAMES:
            runs.append(run)
    for i, row in enumerate(rows):
        broken = targets[i] is None or (i and (row["tick"] - rows[i - 1]["tick"] > gap_ms or targets[i - 1] is None))
        if broken:
            close(); run = None; start = i
            if targets[i] is None:
                continue
        first = i
        while first > start and row["tick"] - rows[first - 1]["tick"] <= PAST_WAY_MS:
            first -= 1
        way = [a - b for a, b in zip(against[i], against[first])]
        went = sum(x * x for x in way) ** 0.5
        ahead = 0.0
        if went >= PAST_WAY_M:
            off = [e - t for e, t in zip(row[eye], targets[i])]
            travel = [(e - r) - (f - q) for e, r, f, q in zip(row[eye], row["root"], rows[first][eye], rows[first]["root"])]
            # ahead of the head that way, and having gone further that way than the head did over the span
            ahead = min(sum(o * w for o, w in zip(off, way)) / went, sum(x * w for x, w in zip(travel, way)) / went - went)
        if ahead > PAST_M:
            if run is None:
                run = {"at": row.get("at"), "until": row.get("at"), "frames": 0, "most": 0.0}
            run["frames"] += 1; run["until"] = row.get("at"); run["most"] = max(run["most"], ahead)
        else:
            close(); run = None
    close()
    return runs


def main(argv):
    log = Path(argv[1]) if len(argv) > 1 else newest()
    pops = total = 0
    for edge, rows in windows(log.read_text(errors="replace").splitlines()):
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
    return 1 if pops else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
