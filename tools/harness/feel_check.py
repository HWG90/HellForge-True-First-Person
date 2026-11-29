#!/usr/bin/env python3
"""Round 66: check the round-60 motion feel (idle sway, weapon cant, landing dip) in a session's mod log.

  feel_check.py [LOG] [--right FROM-TO]... [--left FROM-TO]... [--idle FROM-TO]...

FROM and TO are log stamps (HH:MM:SS or HH:MM:SS.mmm) of the Feel / Motion lines, e.g. the first and last Feel line
written while strafing right. LOG defaults to the newest session's mod log (trace.newest()).

Reads the Feel line's round-66 fields (trace.feel_rows) and the "Motion: landing" event lines (trace.landing_events)
and reports:
  - the cant in each strafe window: the largest-magnitude cant= of the Feel lines stamped inside it, and its sign.
    The design (docs/design/specs/2026-11-28-motion-feel.md, "Cant"): the gun leans into the move like banking, so
    strafing right gives + (the weapon's top to the right of the screen) and strafing left -;
  - the largest idle sway (sway=, mm) on Feel lines whose motion is idle and still (action=idle, speed under
    IDLE_SPEED_MS), or on every Feel line inside the --idle windows when any are given;
  - every landing with its fall speed (m/s) and dip depth (cm), and the landings= counts of the Feel lines.
Exit 0 when every strafe window given has a cant (at least CANT_SEEN_DEG) of the designed sign, 1 otherwise.
A Feel line sums the second BEFORE its stamp: give windows that start about a second after the strafe starts.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import trace  # noqa: E402

IDLE_SPEED_MS = 0.25   # the motion fragment's speed= under this is standing still
CANT_SEEN_DEG = 0.1    # a cant smaller than this is no cant (its sign is "0")
DESIGNED = {"right": "+", "left": "-"}


def _inside(at, spans):
    return any(a <= at <= b for a, b in spans)


def _window(rows, spans, side):
    inside = [r for r in rows if _inside(r["at"], spans)]
    if not inside:
        return {"rows": 0, "cant_deg": None, "sign": None, "as_designed": False, "designed": DESIGNED[side]}
    most = max(inside, key=lambda r: abs(r["cant"]))["cant"]
    sign = "0" if abs(most) < CANT_SEEN_DEG else "+" if most > 0 else "-"
    return {"rows": len(inside), "cant_deg": most, "sign": sign, "as_designed": sign == DESIGNED[side], "designed": DESIGNED[side],
            "cants": [r["cant"] for r in inside]}


def check(lines, right=(), left=(), idle=()):
    """The report of `lines` (a list of log lines) over the strafe windows `right` / `left` and the idle windows `idle`
    (each a list of (from, to) seconds of the day)."""
    rows = trace.feel_rows(lines)
    report = {"feel_rows": len(rows)}
    for side, spans in (("right", right), ("left", left)):
        if spans:
            report[side] = _window(rows, spans, side)
    still = [r for r in rows if _inside(r["at"], idle)] if idle else \
        [r for r in rows if r["action"] == "idle" and r["speed"] is not None and r["speed"] < IDLE_SPEED_MS]
    report["idle_rows"] = len(still)
    report["idle_sway_mm"] = max((r["sway"] for r in still), default=None)
    report["landings"] = [{"at": e["stamp"], "fall": e["fall"], "depth": e["depth"]} for e in trace.landing_events(lines)]
    report["feel_landings"] = sum(r["landings"] for r in rows)
    report["ok"] = bool(right or left) and all(report[side]["as_designed"] for side in ("right", "left") if side in report)
    return report


def _spans(values):
    spans = []
    for value in values:
        a, b = value.split("-", 1)
        spans.append((trace.stamp_s(a), trace.stamp_s(b)))
    return spans


def main(argv):
    args, log, wanted = argv[1:], None, {"--right": [], "--left": [], "--idle": []}
    i = 0
    while i < len(args):
        if args[i] in wanted and i + 1 < len(args):
            wanted[args[i]].append(args[i + 1]); i += 2
        elif args[i].startswith("--"):
            print(__doc__); return 2
        else:
            log = Path(args[i]); i += 1
    log = log or trace.newest()
    report = check(log.read_text(errors="replace").splitlines(), _spans(wanted["--right"]), _spans(wanted["--left"]),
                   _spans(wanted["--idle"]))
    print(f"{log}: {report['feel_rows']} Feel lines with the feel fields")
    for side in ("right", "left"):
        if side in report:
            w = report[side]
            if not w["rows"]:
                print(f"strafe {side}: NO Feel line with the feel fields in the window (designed: {w['designed']})")
            else:
                print(f"strafe {side}: cant {w['cant_deg']:+.2f} deg ({w['sign']}, as designed: {w['designed']})"
                      f"{'' if w['as_designed'] else '  WRONG'}  over {w['rows']} Feel lines: "
                      + " ".join(f"{c:+.2f}" for c in w["cants"]))
    if report["idle_sway_mm"] is None:
        print("idle sway: no idle Feel line")
    else:
        print(f"idle sway: largest {report['idle_sway_mm']:.2f} mm over {report['idle_rows']} idle Feel lines")
    for e in report["landings"]:
        print(f"landing {e['at']} fall {e['fall']:.2f} m/s depth {e['depth']:.2f} cm")
    print(f"landings: {len(report['landings'])} event lines, {report['feel_landings']} on the Feel lines")
    print("ok" if report["ok"] else "NOT ok: a strafe window has no cant of the designed sign (or none was given)")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
