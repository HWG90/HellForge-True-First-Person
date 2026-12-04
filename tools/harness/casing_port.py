"""Compare each observed casing birth to the receiver pose at its first draw.

Usage: python casing_port.py CAPTURE_DIR SCORE_JSON > port-at-birth.json
The capture directory contains session.json and the per-mode native.log and
scope.json files. The score supplies the first drawn position and timestamp.
"""
import argparse
import json
from math import dist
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
    prior = stable_nearest([s for s in samples if s.frame == frame and
                            .005 < emitted - s.time < .030], emitted)
    return {
        "sample_minus_draw_ms": round(1000 * (current.time - drawn), 3),
        "current_port_mm": round(1000 * dist(shot["birth"], current.position), 3),
        "prior_port_mm": round(1000 * dist(shot["birth"], prior.position), 3),
    }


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
        for route, shot in shots.items():
            results.append({"mode": mode, "route": route, **compare(samples, shot)})
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
