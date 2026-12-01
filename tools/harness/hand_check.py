#!/usr/bin/env python3
"""Round 67b: read the "Grip: visible hand:" probe (src/arm_drive.c tfp_arm_drive_visible_line) in a session's mod log.

  hand_check.py [LOG] [--window FROM-TO]...

FROM and TO are log stamps (HH:MM:SS or HH:MM:SS.mmm); with windows only the probe lines stamped inside them are read
(e.g. the 5 s standing still at the hip). LOG defaults to the newest session's mod log (trace.newest()).

The probe says, once a second with a fitted grip node, where the first-person rig's left hand (node 13) is against the
fitted grip's node at the hook's entry (the game's pose), as written and once the draw returned, its turn from the
node at the same points, and with Animated arms off whether the mod's reach (visible_hand_on.txt) was in force or let
go. For each mode seen (Animated arms on / off with the reach off / off with the reach on) this prints the seconds, the
drawn hand's distance and turn (the last of each second: median and most), the entry's, the readings counted, the
seconds the reach let go, and from the second line the glove's drawn distance, the gun's IK_left rewritten by the game
and the camera's view of the offset. Exit 0 when at least one probe line with a grip was read, 1 otherwise.

Skin carry leaves the rig's matrices native. The report counts the frames omitted from post-entry measurements.
"""
import re
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import trace  # noqa: E402

STAMP = re.compile(r"^(\d+:\d+:\d+(?:\.\d+)?) Grip: visible hand(, glove and gun)?: (.*)$")
_M = r"(?:([\d.]+) m \(([\d.]+) to ([\d.]+)\)|not measured)"
_D = r"(?:([\d.]+) deg \(([\d.]+) to ([\d.]+)\)|not measured)"
POINTS = re.compile(r"from the fitted grip's node: at the entry \(the game's pose\) " + _M + ", written " + _M + ", drawn " + _M)
TURN = re.compile(r"turned from it: at the entry " + _D + ", written " + _D + ", drawn " + _D)
REACH = re.compile(r"reach in force (\d+) of (\d+) frames, (\d+) all the way, let go on (\d+)")
DRIVE = re.compile(r"^Animated arms on .*? (\d+) of (\d+) frames")
READING = re.compile(r"; reading: (.*)$")
SKIN_SKIP = re.compile(r"; skipped post-entry on (\d+) skin frames")
GLOVE = re.compile(r"^the glove's bone on the rig's hand from the fitted grip's node: at the entry \(the game's pose\) " + _M + ", written " + _M +
                   ", drawn " + _M + r", ([\d.]+) m from the rig's hand at most")
IK = re.compile(r"(\d+) frames still this mod's record, (\d+) rewritten by the game")
CAMERA = re.compile(r"once drawn the hand is ([-+\d.]+) m right, ([-+\d.]+) m up, ([-+\d.]+) m forward of the grip")
NONE = "no fitted grip node on the gun in the hands"
HELD_M = 0.02   # the probe's own "on the grip in the rig's matrices" (round 68: not what the screen shows)


def _point(groups, k):
    """(last, least, most) of point k (0 entry, 1 written, 2 drawn) from a POINTS/TURN/GLOVE match, None: not measured."""
    last = groups[3 * k]
    return None if last is None else (float(last), float(groups[3 * k + 1]), float(groups[3 * k + 2]))


def rows(lines, windows=()):
    """Every probe line of `lines` (inside `windows`, a list of (from, to) seconds of the day, when given) as a dict:
    at, stamp, part (0 or 1) and what that part says."""
    out = []
    for line in lines:
        m = STAMP.match(line)
        if not m:
            continue
        at = trace.stamp_s(m.group(1))
        if windows and not any(a <= at <= b for a, b in windows):
            continue
        text = m.group(3)
        row = {"at": at, "stamp": m.group(1), "part": 1 if m.group(2) else 0}
        if row["part"] == 0:
            row["none"] = NONE in text
            if text.startswith("Animated arms on"):
                row["mode"] = "on"
            elif "left-arm reach switched off" in text:
                row["mode"] = "off"
            else:
                row["mode"] = "off+reach"
            r = REACH.search(text)
            if r:
                row["reach"], row["frames"], row["held"], row["let_go"] = (int(x) for x in r.groups())
            d = DRIVE.search(text)
            if d:
                row["frames"] = int(d.group(2))
            p = POINTS.search(text)
            if p:
                row["entry"], row["written"], row["drawn"] = (_point(p.groups(), k) for k in range(3))
            t = TURN.search(text)
            if t:
                row["turn_entry"], row["turn_written"], row["turn_drawn"] = (_point(t.groups(), k) for k in range(3))
            g = READING.search(text)
            row["reading"] = g.group(1) if g else None
            s = SKIN_SKIP.search(text)
            row["skin_skipped"] = int(s.group(1)) if s else 0
        else:
            g = GLOVE.search(text)
            if g:
                row["glove_drawn"] = _point(g.groups(), 2)
                row["glove_off"] = float(g.group(10))
            k = IK.search(text)
            if k:
                row["ik_kept"], row["ik_rewritten"] = int(k.group(1)), int(k.group(2))
            c = CAMERA.search(text)
            if c:
                row["camera"] = tuple(float(x) for x in c.groups())
        out.append(row)
    return out


def _spread(values):
    values = [v for v in values if v is not None]
    if not values:
        return None
    return {"median": statistics.median(values), "most": max(values), "least": min(values)}


def check(lines, windows=()):
    """The report of `lines`: per mode, what the probe measured."""
    seen = rows(lines, windows)
    report = {"lines": len(seen), "modes": {}}
    last_mode = None
    for row in seen:
        if row["part"] == 0:
            last_mode = row["mode"]
        mode = report["modes"].setdefault(last_mode or "?", {"seconds": 0, "none": 0, "readings": {}, "drawn": [], "entry": [], "turn": [],
                                                             "turn_entry": [], "let_go_seconds": 0, "glove": [], "glove_off": [],
                                                             "ik_rewritten": 0, "ik_kept": 0, "camera": [], "skin_skipped": 0})
        if row["part"] == 0:
            if row["none"]:
                mode["none"] += 1
                continue
            mode["seconds"] += 1
            mode["skin_skipped"] += row["skin_skipped"]
            if row.get("reading"):
                mode["readings"][row["reading"]] = mode["readings"].get(row["reading"], 0) + 1
            mode["drawn"].append(row["drawn"][0] if row.get("drawn") else None)
            mode["entry"].append(row["entry"][0] if row.get("entry") else None)
            mode["turn"].append(row["turn_drawn"][0] if row.get("turn_drawn") else None)
            mode["turn_entry"].append(row["turn_entry"][0] if row.get("turn_entry") else None)
            mode["let_go_seconds"] += bool(row.get("let_go"))
        else:
            mode["glove"].append(row["glove_drawn"][0] if row.get("glove_drawn") else None)
            mode["glove_off"].append(row.get("glove_off"))
            mode["ik_rewritten"] += row.get("ik_rewritten", 0)
            mode["ik_kept"] += row.get("ik_kept", 0)
            if row.get("camera"):
                mode["camera"].append(row["camera"])
    for mode in report["modes"].values():
        drawn = [v for v in mode["drawn"] if v is not None]
        mode["held_seconds"] = sum(v <= HELD_M for v in drawn)
        for key in ("drawn", "entry", "turn", "turn_entry", "glove", "glove_off"):
            mode[key] = _spread(mode[key])
        mode["camera"] = mode["camera"][-1] if mode["camera"] else None
    report["ok"] = any(m["seconds"] for m in report["modes"].values())
    return report


NAMES = {"on": "Animated arms on", "off": "Animated arms off, the reach off (round 63)", "off+reach": "Animated arms off + visible_hand_on.txt"}


def _f(spread, unit, digits):
    if not spread:
        return "not measured"
    return f"median {spread['median']:.{digits}f} {unit}, most {spread['most']:.{digits}f} {unit}"


def main(argv):
    args, log, spans = argv[1:], None, []
    i = 0
    while i < len(args):
        if args[i] == "--window" and i + 1 < len(args):
            a, b = args[i + 1].split("-", 1)
            spans.append((trace.stamp_s(a), trace.stamp_s(b))); i += 2
        elif args[i].startswith("--"):
            print(__doc__); return 2
        else:
            log = Path(args[i]); i += 1
    log = log or trace.newest()
    report = check(log.read_text(errors="replace").splitlines(), spans)
    print(f"{log}: {report['lines']} visible hand lines")
    for key, mode in report["modes"].items():
        print(f"{NAMES.get(key, key)}: {mode['seconds']} seconds with a fitted grip ({mode['none']} lines with none)")
        if not mode["seconds"]:
            continue
        if mode["skin_skipped"]:
            print(f"  {mode['skin_skipped']} skin carry frames omitted from post-entry rig measurements")
        if mode["drawn"]:
            print(f"  drawn hand from the grip: {_f(mode['drawn'], 'm', 3)}; on it (<= {HELD_M} m) {mode['held_seconds']} seconds")
        else:
            print("  drawn hand from the grip: not measured")
        print(f"  game's hand at the entry: {_f(mode['entry'], 'm', 3)}; turn drawn {_f(mode['turn'], 'deg', 1)}, at the entry {_f(mode['turn_entry'], 'deg', 1)}")
        if key == "off+reach":
            print(f"  the reach let go in {mode['let_go_seconds']} seconds (the game's hand away: an action)")
        print(f"  glove drawn from the grip: {_f(mode['glove'], 'm', 3)}; glove from the rig's hand {_f(mode['glove_off'], 'm', 3)}")
        print(f"  gun's IK_left at the entry: {mode['ik_kept']} frames this mod's record, {mode['ik_rewritten']} rewritten by the game")
        if mode["camera"]:
            x, y, z = mode["camera"]
            print(f"  last drawn offset as the camera sees it: {x:+.3f} m right, {y:+.3f} m up, {z:+.3f} m forward")
        for reading, n in sorted(mode["readings"].items(), key=lambda kv: -kv[1]):
            print(f"  {n:4d} x reading: {reading}")
    print("ok" if report["ok"] else "NOT ok: no visible hand line with a fitted grip")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
