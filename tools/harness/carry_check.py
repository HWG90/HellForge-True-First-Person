#!/usr/bin/env python3
"""Check a settled carry window in a hand_trace.txt capture.

Run with a log and two HH:MM:SS.mmm stamps. Start after the hands have
settled and end before any deliberate animation. The wrists and elbows
are relative to the weapon receiver, which is relative to the camera.
The receiver limit catches large weapon drops. Camera continuity has
its own check in matrix.py.
"""

import argparse
from itertools import pairwise
import json
from math import acos, cos, degrees, dist, hypot, isfinite, radians, sin
from pathlib import Path

from trace import stamp_s


JOINTS = ("left_wrist", "right_wrist", "left_elbow", "right_elbow")
GRIP_DRIFT_MM = 0.2
GRIP_TURN_DEG = 0.05
RECEIVER_DROP_MM = 100


def pose(value):
    position, rotation = (tuple(map(float, part.split(","))) for part in value.split("/"))
    if not all(isfinite(component) for component in (*position, *rotation)):
        raise ValueError(f"non-finite trace pose {value}")
    angle = hypot(*rotation)
    half = radians(angle) / 2
    scale = sin(half) / angle if angle else 0
    return position, (*[axis * scale for axis in rotation], cos(half))


def turn(a, b):
    dot = sum(x * y for x, y in zip(a, b))
    return degrees(2 * acos(min(1, abs(dot))))


def check(lines, start, end, min_frames=2):
    """Check every written sample, including frames where either arm yields."""
    start_s, end_s = stamp_s(start), stamp_s(end)
    rows, exits = [], []
    for line in lines:
        stamp, _, message = line.partition(" ")
        if not message.startswith(("Hands: ", "State: left the native view")):
            continue
        if not start_s <= stamp_s(stamp) <= end_s:
            continue
        if message.startswith("State: "):
            exits.append(line.rstrip())
        elif " point=written " in message:
            fields = dict(part.split("=", 1) for part in message.split()[1:])
            rows.append((stamp, int(fields["frame"]), fields))

    released = [(stamp, frame) for stamp, frame, row in rows
                if row["plant"] != "1" or row["share"] != "1.00,1.00"]
    weapons = sorted({row["weapon"] for _, _, row in rows})
    gaps = [(b[0], a[1], b[1]) for a, b in pairwise(rows) if b[1] != a[1] + 1]
    drift = {}
    for joint in JOINTS:
        samples = [pose(row[joint]) for _, _, row in rows]
        if samples:
            base_pos, base_rot = samples[0]
            drift[joint] = {
                "mm": round(max(1000 * dist(base_pos, pos) for pos, _ in samples), 3),
                "deg": round(max(turn(base_rot, rot) for _, rot in samples), 3),
                "peak_step_mm": round(max((1000 * dist(a[0], b[0]) for a, b in pairwise(samples)), default=0), 3),
                "peak_step_deg": round(max((turn(a[1], b[1]) for a, b in pairwise(samples)), default=0), 3),
            }
    receiver_steps = (
        (1000 * dist(pose(a[2]["receiver"])[0], pose(b[2]["receiver"])[0]), b[0])
        for a, b in pairwise(rows)
    )
    step, at = max(receiver_steps, default=(0, None))
    planted = all(max(v["mm"], v["peak_step_mm"]) <= GRIP_DRIFT_MM and
                  max(v["deg"], v["peak_step_deg"]) <= GRIP_TURN_DEG for v in drift.values())
    return {
        "ok": (len(rows) >= min_frames and len(weapons) == 1 and planted and
               not (released or gaps or exits) and step <= RECEIVER_DROP_MM),
        "frames": len(rows),
        "palette_frames": sum(row["skin"] == "1" for _, _, row in rows),
        "weapon_refs": weapons,
        "released_frames": len(released),
        "first_release": released[0] if released else None,
        "frame_gaps": gaps,
        "native_view_exits": exits,
        "joint_drift": drift,
        "peak_receiver_step_mm": round(step, 3),
        "receiver_step_at": at,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("start")
    parser.add_argument("end")
    parser.add_argument("--min-frames", type=int, default=2)
    args = parser.parse_args()
    if stamp_s(args.end) <= stamp_s(args.start) or args.min_frames < 2:
        parser.error("use increasing log stamps and a minimum of two frames")
    with args.log.open() as log:
        report = check(log, args.start, args.end, args.min_frames)
    print(json.dumps(report, indent=2))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
