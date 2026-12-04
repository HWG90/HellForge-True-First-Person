#!/usr/bin/env python3
"""Measure submitted palm return on a fitted grip in an interrupted-reload capture.

Run with one or more capture directories containing palette.tsv, switch.json and
receipt.json. Distances are from the pre-reload palm position in grip space.
"""
import argparse
import json
import math
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from statistics import median


@dataclass
class Draw:
    frame: int
    time: float
    reloading: bool
    palm: tuple


def read_draws(path):
    samples = defaultdict(list)
    pose = None
    with path.open() as stream:
        for line in stream:
            fields = line.split()
            if not fields:
                continue
            if fields[0] == "pose":
                pose = (int(fields[2]), float(fields[1]), int(fields[3]))
            elif fields[0] == "contact":
                frame, time = int(fields[2]), float(fields[1])
                if pose is None or pose[:2] != (frame, time):
                    raise ValueError(f"unpaired palm sample at frame {frame}")
                palm = tuple(map(float, fields[4:7]))
                if len(palm) != 3 or not all(map(math.isfinite, palm)):
                    raise ValueError(f"invalid palm sample at frame {frame}")
                samples[frame].append((time, pose[2], *palm))
    draws = []
    for frame, readings in sorted(samples.items()):
        time, reload_flag, *palm = map(median, zip(*readings))
        draws.append(Draw(frame, time, reload_flag >= 0.5, tuple(palm)))
    return draws


def measure(draws, start, equip, resume):
    first = next((d for d in draws if start <= d.time < equip and d.reloading), None)
    resumed = [d for d in draws if d.time >= resume and d.reloading]
    if first is None or not resumed:
        raise ValueError("missing interrupted or resumed reload draws")
    idle = [d.palm for d in draws if first.frame - 7 <= d.frame < first.frame and not d.reloading]
    if len(idle) < 4:
        raise ValueError("too few pre-reload carry draws")
    origin = tuple(map(median, zip(*idle)))
    end = resumed[-1]
    post = [d for d in draws if d.frame > end.frame and d.time < end.time + 0.6]
    if len(post) < 3 or post[-1].time < end.time + 0.5:
        raise ValueError("capture ended before the return could be verified")
    gaps = [1000 * math.dist(origin, d.palm) for d in post]
    # A missing draw could contain either an earlier contact or a brief release.
    if any(d.frame != end.frame + offset for offset, d in enumerate(post, 1)):
        raise ValueError("missing submitted draw in the post-reload window")
    settled = next((d for i, d in enumerate(post[:-2]) if max(gaps[i:]) < 0.5), None)
    previous = end
    for draw in post:
        if not draw.time > previous.time:
            raise ValueError("submitted draw timestamps must increase")
        previous = draw
    seat_step_mm = seat_speed_mps = None
    if settled:
        previous = end if settled == post[0] else post[post.index(settled) - 1]
        travel = math.dist(settled.palm, previous.palm)
        seat_step_mm = round(travel * 1000, 3)
        seat_speed_mps = round(travel / (settled.time - previous.time), 3)
    return {
        "seat_step_mm": seat_step_mm,
        "seat_speed_mps": seat_speed_mps,
        "last_reload_frame": end.frame,
        "post_reload_draws": len(post),
        "first_gap_mm": round(gaps[0], 3),
        "last_gap_mm": round(gaps[-1], 3),
        "draws_to_contact": settled.frame - end.frame if settled else None,
        "ms_to_contact": round(1000 * (settled.time - end.time)) if settled else None,
    }


def capture_result(folder):
    switch = json.loads((folder / "switch.json").read_text())
    receipt = json.loads((folder / "receipt.json").read_text())
    primary = switch["primary"]
    fit = receipt["fit"]
    if primary["unit"] != fit["weapon"]["unit"] or primary["resource"] != fit["weapon"]["resource"]:
        raise ValueError("capture and fitted weapon disagree")
    if not any(part["on_gun"] and part["grip_nodes"] for part in fit["mounted"]):
        raise ValueError("missing mounted grip")
    start, equip, resume = (step[0] for step in switch["steps"])
    if not start < equip < resume or switch["sidearm"]["unit"] == primary["unit"]:
        raise ValueError("missing sidearm interruption")
    result = measure(read_draws(folder / "palette.tsv"), start, equip, resume)
    return dict(capture=str(folder), run=receipt["run"], build=receipt["build"],
                weapon=primary["resource"], ammo_before=receipt["before"],
                ammo_on_reselect=switch["resumed"], ammo_after=receipt["after"], **result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path, nargs="+")
    args = parser.parse_args()
    for capture in args.captures:
        try:
            result = capture_result(capture)
        except (KeyError, OSError, ValueError) as err:
            parser.exit(1, f"{capture}: {err}\n")
        print(json.dumps(result))


if __name__ == "__main__":
    main()
