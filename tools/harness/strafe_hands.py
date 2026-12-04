"""Measure hand motion in the two strafes of an ordinary fitted-rifle swap capture."""
import argparse
from collections import defaultdict
import json
from math import atan2, degrees, dist, hypot, isfinite
from pathlib import Path
import re
from statistics import median

from reload_contact import read_draws


def summarize(positions, resting):
    center = tuple(map(median, zip(*resting)))
    return {
        "max_from_idle_mm": round(1000 * max(dist(center, p) for p in positions), 3),
        "max_between_draws_mm": round(1000 * max(dist(a, b) for a, b in zip(positions, positions[1:])), 3),
    }


def wrist_rotation(samples, moving):
    """Measure wrist angle changes using observed orthonormal bases in mount space."""
    bases = []
    for draw in moving:
        observations = samples.get(draw.frame)
        if not observations:
            raise ValueError(f"missing wrist orientation on draw {draw.frame}")
        center = tuple(map(median, zip(*observations)))
        basis = min(observations, key=lambda row: dist(row, center))
        axes = [basis[i:i+3] for i in (0, 3, 6)]
        x, y, z = axes
        cross = (x[1]*y[2]-x[2]*y[1], x[2]*y[0]-x[0]*y[2], x[0]*y[1]-x[1]*y[0])
        if not all(isfinite(v) for v in basis) or any(abs(hypot(*axis)-1) > .001 for axis in axes) or dist(cross, z) > .002:
            raise ValueError(f"invalid wrist orientation on draw {draw.frame}")
        bases.append(axes)

    def angle(a, b):
        relative = [[sum(x*y for x, y in zip(left, right)) for right in b] for left in a]
        sine = hypot(relative[1][2]-relative[2][1], relative[2][0]-relative[0][2], relative[0][1]-relative[1][0])
        cosine = sum(relative[i][i] for i in range(3))-1
        return degrees(atan2(sine, cosine))

    steps = [angle(a, b) for a, b in zip(bases, bases[1:])]
    index = max(range(len(steps)), key=steps.__getitem__)
    return dict(peak_step_deg=round(steps[index], 3), peak_draw=moving[index+1].frame,
                net_deg=round(angle(bases[0], bases[-1]), 3))


def measure(folder):
    switch = json.loads((folder / "switch.json").read_text())
    receipt = json.loads((folder / "receipt.json").read_text())
    if receipt["before"] != receipt["after"] or switch["primary"]["unit"] != receipt["fit"]["weapon"]["unit"]:
        raise ValueError("expected the same fitted rifle and ammunition after the swap")
    if not any(part["on_gun"] and part["grip_nodes"] for part in receipt["fit"]["mounted"]):
        raise ValueError("missing fitted grip")
    primary = switch["primary"]
    bound = re.search(r"^Bound rig \d+, rifle unit (\d+), entity (\d+),", (folder / "palette-status.log").read_text(), re.M)
    if not bound or tuple(map(int, bound.groups())) != (primary["unit"], primary["entity"]):
        raise ValueError("submitted palette belongs to a different weapon")
    start, _, resume = switch["steps"]
    directions = {"down a": "left", "down d": "right"}
    sides = [directions.get(step[1].split(";")[0]) for step in (start, resume)]
    if set(sides) != {"left", "right"} or any("tap r" in step[1] for step in (start, resume)):
        raise ValueError("expected opposite strafes without a reload")
    trace = folder / "palette.tsv"
    draws = read_draws(trace)
    pose_samples = defaultdict(list)
    bases = {"contact": defaultdict(list), "trigger-basis": defaultdict(list)}
    with trace.open() as stream:
        for line in stream:
            fields = line.split()
            if fields and fields[0] == "pose":
                xyz = tuple(map(float, fields[11:17]))
                if len(xyz) != 6 or not all(map(isfinite, xyz)):
                    raise ValueError("invalid submitted wrist or port")
                pose_samples[int(fields[2])].append(xyz)
            elif fields and fields[0] in bases:
                # Older contact records lack the final three wrist basis vectors.
                start_at = 13 if fields[0] == "contact" else 3
                if len(fields) == start_at + 9:
                    bases[fields[0]][int(fields[2])].append(tuple(map(float, fields[start_at:])))
                elif fields[0] == "trigger-basis" or len(fields) > start_at:
                    raise ValueError("partial wrist orientation")

    cameras = {}
    weapon = None
    with (folder / "reversal.log").open() as stream:
        for line in stream:
            if "point=entry " not in line:
                continue
            if " Hands:" in line:
                fields = dict(re.findall(r"(\w+)=([^ ]+)", line))
                weapon = int(fields["weapon"]), int(fields["frame"])
            elif " HandMount:" in line:
                fields = dict(re.findall(r"(\w+)=([^ ]+)", line))
                frame = int(fields["frame"])
                if weapon == (switch["primary"]["unit"], frame):
                    cameras[frame] = tuple(map(float, fields["camera"].split("/")[0].split(",")))

    def positions(rows, coordinates):
        return [tuple(map(median, zip(*pose_samples[d.frame])))[coordinates] for d in rows]

    idle = [d for d in draws if start[0]-.36 <= d.time < start[0]-.04]
    if len(idle) < 5 or any(d.reloading for d in idle):
        raise ValueError("missing pre-movement reference")
    results = {}
    for side, (stamp, _) in zip(sides, (start, resume)):
        moving = [d for d in draws if stamp+.10 <= d.time < stamp+.75]
        if len(moving) < 12 or any(d.reloading or d.frame != moving[0].frame+i for i, d in enumerate(moving)):
            raise ValueError("missing uninterrupted strafe draws")
        camera = [cameras[d.frame-1] for d in moving]
        travel = dist(camera[0], camera[-1])
        if travel < .2:
            raise ValueError("camera failed to travel during the requested strafe")
        results[side] = dict(after_swap=side == sides[1], draws=len(moving), camera_travel_m=round(travel, 3),
                             support_palm_in_grip=summarize([d.palm for d in moving], [d.palm for d in idle]),
                             trigger_wrist_in_socket=summarize(positions(moving, slice(3)), positions(idle, slice(3))),
                             port_in_view=summarize(positions(moving, slice(3, 6)), positions(idle, slice(3, 6))))
        for tag, key in (("contact", "support_wrist_rotation"), ("trigger-basis", "trigger_wrist_rotation")):
            if bases[tag]:
                results[side][key] = wrist_rotation(bases[tag], moving)
    return dict(run=receipt["run"], case=folder.name, strafes=results)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, nargs="+")
    for capture in parser.parse_args().capture:
        print(json.dumps(measure(capture)))
