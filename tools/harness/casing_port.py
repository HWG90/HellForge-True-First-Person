"""Compare each observed casing birth to the receiver pose at its first draw.

Usage: python casing_port.py CAPTURE_DIR SCORE_JSON > port-at-birth.json
The capture directory contains session.json and the per-mode native.log and
scope.json files. The score supplies the first drawn position and timestamp.
The previous port distance is null when its earlier sampling window is empty.
"""
import argparse
import json
from math import dist, isfinite
import struct
from pathlib import Path
from typing import NamedTuple


class Sample(NamedTuple):
    time: float
    frame: int
    position: tuple[float, ...]


def settled_samples(lines, entity, unit):
    for line in lines:
        if not line.startswith("phase "):
            continue
        _, stamp, frame, owner, receiver, *coordinates = line.split()
        if (int(owner), int(receiver)) != (entity, unit):
            continue
        x, y, z, px, py, pz = map(float, coordinates)
        palette = (px, py, pz)
        if dist((x, y, z), palette) < .002:
            yield Sample(float(stamp), int(frame), palette)


def stable_nearest(candidates, when):
    if not candidates:
        raise ValueError("Missing settled port sample in the measurement interval")
    nearest = min(candidates, key=lambda s: abs(s.time - when))
    if any(dist(s.position, nearest.position) >= .002 for s in candidates):
        raise ValueError("Conflicting port poses in the measurement interval")
    return nearest


def compare(samples, shot):
    emitted = shot["emit_at"]
    drawn = emitted + shot["event_to_draw_ms"] / 1000
    frame = shot["event_frame"]
    # The palette can advance again before the draw counter increments.
    current = stable_nearest([s for s in samples if s.frame == frame + 1 and
                              s.time > emitted and abs(s.time - drawn) < .002], drawn)
    # A short draw interval can leave no settled sample this far before
    # emission. The current port still has its own frame and time checks.
    earlier = [s for s in samples if s.frame == frame and .005 < emitted - s.time < .030]
    prior = stable_nearest(earlier, emitted) if earlier else None
    return {
        "sample_minus_draw_ms": round(1000 * (current.time - drawn), 3),
        "current_port_mm": round(1000 * dist(shot["birth"], current.position), 3),
        "prior_port_mm": round(1000 * dist(shot["birth"], prior.position), 3) if prior is not None else None,
    }


def first_motion(rows, shot):
    """Bracket the first observed millimetre of travel in the submitted particle buffer."""
    drawn_ns = round((shot["emit_at"] + shot["event_to_draw_ms"] / 1000) * 1e9)
    births = [i for i, row in enumerate(rows) if row[3] and abs(row[0] - drawn_ns) < 2000]
    if len(births) != 1:
        raise ValueError("Missing or ambiguous first drawn casing")
    index = births[0]
    birth = rows[index]
    slot = shot["slot"]
    initial_lanes = birth[2][0]
    count = initial_lanes[0]
    if not 0 <= slot < count:
        raise ValueError("Casing slot outside submitted particle lanes")

    def position(row):
        xyz = struct.unpack_from("<3f", bytes.fromhex(row[3][1]), 16 * slot)
        if not all(map(isfinite, xyz)):
            raise ValueError("Invalid casing coordinates")
        return xyz

    origin = position(birth)
    if dist(origin, shot["birth"]) > .0001:
        raise ValueError("First drawn casing differs from the scored birth")
    last_stationary = birth[0]
    for row in rows[index + 1:]:
        lanes = row[2][0]
        # Older captures only recorded the count. Where available, a change
        # of simulation buffer also invalidates the casing's slot identity.
        if lanes[0] != count or lanes[2:3] != initial_lanes[2:3]:
            break
        if row[0] - birth[0] > 180_000_000:
            break
        if row[3] is None:
            continue
        travelled = 1000 * dist(position(row), origin)
        if travelled >= 1:
            return {"last_within_1mm_ms": round((last_stationary - birth[0]) / 1e6, 3),
                    "first_outside_1mm_ms": round((row[0] - birth[0]) / 1e6, 3),
                    "first_travel_mm": round(travelled, 3)}
        last_stationary = row[0]
    return {"last_within_1mm_ms": round((last_stationary - birth[0]) / 1e6, 3),
            "first_outside_1mm_ms": None, "first_travel_mm": None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture_dir", type=Path)
    parser.add_argument("score_json", type=Path)
    args = parser.parse_args()
    session = json.loads((args.capture_dir / "session.json").read_text())
    results = []
    for mode, shots in json.loads(args.score_json.read_text())["candidate"].items():
        directory = args.capture_dir / mode
        scope = json.loads((directory / "scope.json").read_text())
        if (scope["run"], scope["pid"], scope["entity"], scope["unit"]) != (
                session["run"], session["pid"], session["test_weapon"]["entity"], session["test_weapon"]["unit"]):
            raise ValueError(f"{mode} does not match the recorded game and receiver")
        with (directory / "native.log").open() as stream:
            samples = list(settled_samples(stream, scope["entity"], scope["unit"]))
        draw_path = directory / "draw.log"
        draws = None
        if draw_path.exists():
            with draw_path.open() as stream:
                if not json.loads(next(stream)).get("ready"):
                    raise ValueError("Casing draw observer was not ready")
                draws = [json.loads(line) for line in stream]
        for route, shot in shots.items():
            measurement = compare(samples, shot)
            if draws is not None:
                measurement.update(first_motion(draws, shot))
            results.append({"mode": mode, "route": route, **measurement})
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
