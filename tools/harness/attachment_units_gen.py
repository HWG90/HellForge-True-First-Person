#!/usr/bin/env python3
"""Makes tools/harness/attachment_units.json: every weapon attachment unit of build 25480438 (the game data in
HellForge's game folder) and every unit with no name in filediver's listing that carries IK_left, each with its node
count, its left-hand grip node (IK_left, name 67C94E4B) if it has one, the packages that hold it, and which of those
HellForge's load_package takes (mappings/references.json). levers.py loadout reads it to load a fitted attachment's
unit before the spawn (round 64: without it the game fits a one-node stand-in with no IK_left: docs/design/HARNESS.md
"Customization pieces").

    python3 attachment_units_gen.py UNITS NODES REFERENCES

UNITS: filediver's unit listing of the game folder (lines "content/....unit, 0x<hash>.0x<type> <- pkg, pkg");
NODES: the bind-pose dumper's output for every unit of the listing ("== 0x<hash> bones=N ..." then
"  i <name> parent=..." rows; the dumper of round 36, ~/.cache/tfp-round36/diag-node/dump/main.go, run as
dump <data dir> 0x<hash> ...);
REFERENCES: HellForge's mappings/references.json (its "packages": the ones load_package takes by id).
"""
import json
import os
import re
import sys

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "attachment_units.json")
IK_LEFT = "67C94E4B"


def units(path):
    out = {}
    for line in open(path, errors="replace"):
        m = re.match(r"(\S*)\.unit, 0x([0-9a-f]{16})\.\S+ <- (.*)", line.strip())
        if m:
            path = m.group(1).split("/attachment/", 1)[1] if "/attachment/" in m.group(1) else m.group(1) or None
            out[m.group(2)] = {"path": path, "attachment": "/attachment/" in m.group(1),
                               "packages": [p.strip() for p in m.group(3).split(",") if p.strip()]}
    return out


def nodes(path):
    out, cur = {}, None
    for line in open(path, errors="replace"):
        m = re.match(r"== 0x([0-9a-f]{16}) bones=(\d+)", line)
        if m:
            cur = m.group(1)
            out[cur] = {"nodes": int(m.group(2)), "ik_left": []}
            continue
        m = re.match(r"\s*(\d+) ([0-9A-F]{8}) parent=", line)
        if m and cur and m.group(2) == IK_LEFT:
            out[cur]["ik_left"].append(int(m.group(1)))
    return out


def main(argv):
    if len(argv) != 4:
        print(__doc__); return 2
    table, dumped = units(argv[1]), nodes(argv[2])
    known = {k[2:].lower() for k in json.load(open(argv[3]))["packages"]}
    rows = {}
    # the attachments by path, and the units with no path in the listing that carry IK_left (the grips and fore-ends
    # filediver has no name for); guns, melee weapons and objectives carry it too but have a path elsewhere
    keep = [u for u in table if table[u]["attachment"] or (table[u]["path"] is None and dumped.get(u, {}).get("ik_left"))]
    for unit in sorted(keep, key=lambda u: (table[u]["path"] is None, table[u]["path"] or "", u)):
        row = {k: v for k, v in table[unit].items() if k != "attachment"}
        node = dumped.get(unit)
        row["nodes"] = node["nodes"] if node else None
        row["ik_left"] = node["ik_left"] if node else None
        row["loadable"] = [p for p in row["packages"] if p in known]
        rows[unit] = row
    doc = {"build": 25480438, "source": "filediver over HellForge's game folder; HellForge mappings/references.json",
           "ik_left": "0x" + IK_LEFT, "units": rows}
    with open(OUT, "w") as f:
        json.dump(doc, f, indent=1, sort_keys=False)
        f.write("\n")
    print("%d attachment units, %d with IK_left, %d with a package HellForge loads" % (
        len(rows), sum(1 for r in rows.values() if r["ik_left"]), sum(1 for r in rows.values() if r["loadable"])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
