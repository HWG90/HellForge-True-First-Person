"""Verify that the avatar and the submitted camera continued strafing through a fitted reload return."""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
from statistics import median

from reload_contact import capture_result, read_draws


def movement(points, released, start, finish, camera):
    """Camera positions cover every submitted draw from the last reload draw through contact."""
    if len(points) < 2 or len(camera) < 2 or finish <= start:
        raise ValueError("insufficient movement samples")
    intervals = list(zip(points, points[1:]))
    if any(b[0] <= a[0] for a, b in intervals):
        raise ValueError("character sample times must increase")
    delta = tuple(points[-1][1][i] - points[0][1][i] for i in (0, 1))
    distance = math.hypot(*delta)
    covered = points[0][0] <= start < finish <= min(points[-1][0], released)
    if distance <= 1:
        return {"moving_through_return": False, "total_m": round(distance, 3)}

    def advance(a, b):
        return sum((b[i] - a[i]) * delta[i] / distance for i in (0, 1))

    progress = [advance(a[1], b[1]) for a, b in intervals if a[0] < finish and b[0] > start]
    steps = [advance(a, b) for a, b in zip(camera, camera[1:])]
    return {
        "moving_through_return": covered and bool(progress) and min(progress) > .05 and min(steps) > .001,
        "min_camera_step_mm": round(1000 * min(steps), 2),
        "total_m": round(distance, 3),
    }


def score(folder):
    result = capture_result(folder)
    trace = folder / "palette.tsv"
    stage = json.loads((folder / "stages.json").read_text())
    times = {d.frame: d.time for d in read_draws(trace)}
    end = result["last_reload_frame"]
    settled = result["draws_to_contact"]
    # When contact was never established, examine the full observed post-reload interval.
    last = end + (settled if settled is not None else result["post_reload_draws"])
    camera = defaultdict(list)
    with trace.open() as stream:
        for line in stream:
            fields = line.split()
            if fields and fields[0] == "camera" and end <= int(fields[2]) <= last:
                camera[int(fields[2])].append((float(fields[3]), float(fields[4])))
    if any(frame not in camera for frame in range(end, last + 1)):
        raise ValueError("missing camera sample within the hand return")
    positions = [tuple(map(median, zip(*camera[f]))) for f in range(end, last + 1)]
    return dict(case=folder.name, contact_ms=result["ms_to_contact"], last_gap_mm=result["last_gap_mm"],
                **movement(stage["strafe_samples"], stage["strafe_release"], times[end], times[last], positions))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    for capture in parser.parse_args().captures:
        print(json.dumps(score(capture)))
