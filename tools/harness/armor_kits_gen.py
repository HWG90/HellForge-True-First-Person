#!/usr/bin/env python3
"""Makes tools/harness/armor_kits.json: build 25480438's armour, helmet and cape kits by name (kit id, its loadout
package, its kind: 0 armour, 1 helmet, 2 cape), for `levers.py armor NAME`. The source is the HD2 Transmog Foundation
catalogue HellForge's Transmog runs with (CatalogData: 411 kits read from the game's data of build 25480438;
CatalogLabels: their en-US names from the game's own strings):

    python3 armor_kits_gen.py [CATALOGUE.lua]

(default: the staged HellForge 0.5 copy, Backports/armory-compat/25480438/staged-hf05/.../d42a76efa2beb2e3.lua). The
kernel checks every id against the game's own kit list before it is used; this table only names them.
"""
import json
import os
import re
import sys

CATALOGUE = os.path.expanduser("~/Projects/HellForge/Backports/armory-compat/25480438/staged-hf05/HD2 Transmog Foundation/"
                               "Addon/d42a76efa2beb2e3.lua")
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "armor_kits.json")
KIT = re.compile(r'\[(\d+)\]=\{\["id"\]="(armor|helmet|cape):([0-9a-f]{8})",\["item_id"\]=(\d+),(.*?)\["package"\]="([0-9a-f]{16})",'
                 r'\["category"\]=(\d)')


def parse(text):
    start, end = text.find("local CatalogLabels"), text.find("local Localization")
    labels = {int(a): b for a, b in re.findall(r'\[(\d+)\]="([^"]*)"', text[start:end])}
    kits = {}
    for m in KIT.finditer(text):
        key, kind, hexid, item, middle, package, category = m.groups()
        if int(key) != int(item) or int(hexid, 16) != int(item) or '["id"]=' in middle:
            raise SystemExit("a catalogue row did not parse cleanly: %s" % key)
        name = re.search(r'\["name_cased"\]=(\d+)', middle)
        name = labels.get(int(name.group(1))) if name else None
        kits["%08x" % int(item)] = {"name": name, "kind": int(category), "package": package}
    return kits


def main():
    text = open(sys.argv[1] if len(sys.argv) > 1 else CATALOGUE, encoding="utf-8", errors="replace").read()
    kits = parse(text)
    counts = [sum(1 for k in kits.values() if k["kind"] == c) for c in (0, 1, 2)]
    json.dump({"build": "25480438", "source": "HD2 Transmog Foundation CatalogData (HellForge 0.5 staging)", "kinds": ["armour", "helmet", "cape"],
               "kits": kits}, open(OUT, "w"), indent=1, sort_keys=True)
    print("%d kits: %d armour, %d helmets, %d capes" % (len(kits), *counts))


if __name__ == "__main__":
    main()
