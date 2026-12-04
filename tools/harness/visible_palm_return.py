#!/usr/bin/env python3
"""Measure projected palm retreat separately for each continuous in-frame part of a rifle raise."""
import argparse
import json
import math
from pathlib import Path


def visible_runs(rows, points):
    """Use original video pixels. Mixed or missing draws break the trajectory."""
    runs = []
    seen = set()
    segment = []
    previous = None
    for row in rows:
        frame = row["frame"]
        if previous is not None and frame <= previous:
            raise ValueError("Draw numbers must increase")
        if previous is None or frame != previous + 1:
            segment = []
        previous = frame
        if frame not in points:
            segment = []
            continue
        seen.add(frame)
        if row["palm_frame_state"] != "inside":
            segment = []
            continue
        if row["observations"] < 1 or row["palm_observations_in_frame"] != row["observations"]:
            raise ValueError(f"Inconsistent palm visibility on draw {frame}")
        _, x, y, seat_x, seat_y = points[frame]
        distance = math.hypot(x - seat_x, y - seat_y)
        if not math.isfinite(distance):
            raise ValueError(f"Invalid palm projection on draw {frame}")
        if not segment:
            runs.append(segment)
        segment.append((frame, distance))
    if seen != points.keys():
        raise ValueError("Projected palm draws are missing from the visibility recording")
    results = []
    for run in runs:
        nearest = run[0][1]
        retreat = 0
        for _, distance in run:
            nearest = min(nearest, distance)
            retreat = max(retreat, distance - nearest)
        results.append(dict(first=run[0][0], last=run[-1][0], draws=len(run),
                            retreat_px=round(retreat, 2) if len(run) > 1 else None))
    return results


def capture(folder):
    rows = json.loads((folder / "raise-screen-frames.json").read_text())
    points = json.loads((folder / "visible-palm-pixels.json").read_text())
    return dict(case=folder.name, segments=visible_runs(rows, {int(k): v for k, v in points.items()}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, nargs="+")
    for folder in parser.parse_args().capture:
        print(json.dumps(capture(folder)))
