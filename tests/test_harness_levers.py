"""Round 51: the harness levers (tools/harness/levers.py, levers.lua, levers_sites.json, phases_levers.py). Offline:
the sites table against the saved image of game.dll (build 25480438) where it is on this machine, the pure parts
(patterns, names, the physics body's shape, the kernel's source), and the levers' order of work against a fake game.
Only the game can say that a lever does what it says (docs/design/HARNESS.md "Levers")."""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import levers  # noqa: E402
import phases_levers  # noqa: E402

IMAGE = Path(os.environ.get("TFP_GAME_IMAGE", Path.home() / "Documents/ChatGPT/Linux HD2/native-work/evidence/game-pre1020.dll"))
# what HellForge's SDK headers and the game's own code say these are on build 25480438
KNOWN = {"SPAWN": 0xFD9710, "ENTITY_OF_NETWORK": 0xFD9BA0, "ENTITY_DESCRIPTOR": 0xFD9D40, "PLAYER": 0x3326468,
         "INVENTORY": 0x3326738, "WORLD": 0x346BF98, "MOTION": 0x3326558, "AVATARS": 0x3326D20, "VEHICLES": 0x3326668,
         "WIELDER": 0x3326420, "UNITS": 0x3326508, "LOADOUTS": 0x347CE50, "NET": 0x347CEF0, "PACKAGES": 0x347CEB0,
         "GAME_STATE": 0x3326340, "GAME_MODE": 0x33266A0, "EVENTS": 0x3326D68, "WORLD_RECORDS": 0xF32F18,
         "STATE_VALUE": 0xAC21C, "LOADOUT_COUNT": 0x2D200, "EQUIP": 0x9AE030, "SELECT": 0x9AAA50, "PLAYER_SELECT": 0xA93E90,
         "REMOVE": 0xFDC310, "ZONE_SET": 0x978610, "DEFAULTS": 0x74B1B0, "PACKAGE_OF": 0x4F5680,
         "SET_ARMOR_KIT": 0x8760B0, "CUSTOMIZATIONS": 0x33264F8}
HEADER = """
#define HF_ITEM_AR23_LIBERATOR 0xAA035309u               /* AR-23 Liberator */
#define HF_ITEM_MG206_HEAVY_MACHINE_GUN 0x1FC9CA61u      /* MG-206 Heavy Machine Gun */
#define HF_STRATAGEM_EXO45_PATRIOT 27u                   /* EXO-45 Patriot Exosuit - a Pelican drop (delivery kind 3) */
#define HF_STRATAGEM_MG206_HEAVY_MACHINE_GUN 32u         /* MG-206 Heavy Machine Gun - Heavy_Mg, stable id 1fc9ca61 */
#define HF_ENTITY_AR23_LIBERATOR 0x968211C0033DCE64ull   /* AR-23 Liberator */
#define HF_ENTITY_AR23P_LIBERATOR_PENETRATOR 0x43CB1033961A2276ull /* AR-23P Liberator Penetrator */
#define HF_ENTITY_MG206_HEAVY_MACHINE_GUN 0x2152D5147B0AC418ull /* MG-206 Heavy Machine Gun - content/fac_helldivers/equipment/support_weapons/heavy_mg */
#define HF_ENTITY_EXO45_PATRIOT_EXOSUIT 0x79E4B3D2DA5E45E3ull /* EXO-45 Patriot Exosuit */
#define HF_ENTITY_EXO49_EMANCIPATOR_EXOSUIT 0xC2D449ECF7FACAB1ull /* EXO-49 Emancipator Exosuit */
"""


class Sites(unittest.TestCase):
    def setUp(self):
        self.sites = levers.load_sites()

    def test_table_shape(self):
        for name, site in self.sites.items():
            self.assertEqual(site["module"], "game.dll", name)
            self.assertIn(site["kind"], ("start", "rip", "u32"), name)
            self.assertRegex(site["pattern"], r"^([0-9a-f]{2}|\?\?)+$", name)
            self.assertGreaterEqual(len(site["pattern"]) // 2 - site["pattern"].count("??"), 8, name)    # enough fixed bytes
        self.assertLessEqual(set(KNOWN), set(self.sites))

    def test_pattern_and_value_on_a_made_image(self):
        site = {"rva": 4, "kind": "rip", "pattern": "488b05????????90", "at": 3, "size": 7}
        image = b"\0" * 4 + bytes.fromhex("488b05") + struct.pack("<i", 0x100) + b"\x90" + b"\0" * 8
        self.assertEqual(levers.site_value(image, site), 4 + 7 + 0x100)
        self.assertEqual(levers.site_value(image, dict(site, kind="u32", minus=8)), 0x100 - 8)
        self.assertEqual(levers.site_value(image, {"rva": 4, "kind": "start", "pattern": "488b05"}), 4)
        with self.assertRaises(levers.LeverError):                      # one byte off: refused, never guessed
            levers.site_value(image.replace(b"\x90", b"\x91"), site)

    @unittest.skipUnless(IMAGE.exists(), "the saved image of game.dll is not on this machine")
    def test_sites_in_the_saved_image(self):
        image = IMAGE.read_bytes()
        for name, site in self.sites.items():
            hits = [m.start() for m in levers.pattern_regex(site["pattern"]).finditer(image)]
            self.assertEqual(hits, [site["rva"]], name)                 # found once, where the table says
        for name, value in KNOWN.items():
            self.assertEqual(levers.site_value(image, self.sites[name]), value, name)

    def test_lua_table_and_kernel(self):
        text = levers.sites_lua(self.sites)
        self.assertIn('SPAWN={module="game.dll",rva=0xFD9710,kind="start"', text)
        source = levers.kernel_source()
        self.assertTrue(source.startswith('local VERSION="'))
        self.assertNotEqual(source.split("\n")[0], levers.kernel_source({"X": dict(self.sites["SPAWN"])}).split("\n")[0])   # a changed table is a new kernel
        luajit = shutil.which("luajit")
        if luajit:
            with tempfile.NamedTemporaryFile("w", suffix=".lua") as handle:
                handle.write(source); handle.flush()
                self.assertEqual(subprocess.run([luajit, "-bl", handle.name], capture_output=True).returncode, 0)

    def test_kernel_writes_and_calls_are_guarded(self):
        kernel = levers.KERNEL_FILE.read_text()
        self.assertIn("r.state ~= 0x1000 or r.protection ~= 0x04 or r.type == 0x1000000", kernel)     # data pages only
        self.assertIn("K.journal[#K.journal + 1]", kernel)
        self.assertNotIn("ffi.cast('uint8_t *', address)", kernel)       # no raw dereference of a game address
        casts = [line.strip() for line in kernel.splitlines() if "ffi.cast(native_type(ctype)" in line]
        self.assertEqual(len(casts), 2)       # a game function from its checked site, a loader export by its name: no other
        self.assertIn("f = { at = at, call = ffi.cast(native_type(ctype), at) }", casts[0])
        self.assertIn("K.fn[key] = { call = ffi.cast(native_type(ctype), p) }", casts[1])

    def test_cleanup_signature_survives_full_luajit_type_table(self):
        luajit = shutil.which("luajit")
        if not luajit:
            self.skipTest("LuaJIT is not available")
        site = {"module": "game.dll", "rva": 0x100, "kind": "start", "pattern": "40534883ec20488b"}
        with tempfile.NamedTemporaryFile("w", suffix=".lua") as handle:
            handle.write(levers.kernel_source({"REMOVE": site}))
            handle.flush()
            probe = subprocess.run([luajit, ROOT / "tests/harness-lever-types.lua", handle.name],
                                   capture_output=True, text=True, timeout=10)
        self.assertEqual(probe.returncode, 0, probe.stderr)


class Names(unittest.TestCase):
    def setUp(self):
        self.names = levers.parse_content(HEADER)

    def test_parse(self):
        self.assertEqual(self.names["item"]["AR-23 Liberator"], 0xAA035309)
        self.assertEqual(self.names["entity"]["EXO-45 Patriot Exosuit"], "79e4b3d2da5e45e3")
        self.assertEqual(self.names["stratagem"], {"EXO-45 Patriot Exosuit": 27, "MG-206 Heavy Machine Gun": 32})

    def test_pick(self):
        self.assertEqual(levers.pick(self.names["entity"], "ar-23 liberator")[0], "AR-23 Liberator")       # the exact name
        self.assertEqual(levers.pick(self.names["entity"], "liberator")[0], "AR-23 Liberator")             # the shortest
        self.assertEqual(levers.pick(self.names["entity"], "heavy machine")[1], "2152d5147b0ac418")
        with self.assertRaises(levers.LeverError):
            levers.pick(self.names["entity"], "railgun")
        with self.assertRaises(levers.LeverError) as raised:                                                # two as short
            levers.pick({"EXO-45 X": 1, "EXO-49 X": 2}, "exo")
        self.assertIn("several", str(raised.exception))


class Body(unittest.TestCase):
    def record(self, x, y, z, limits=(200.0, 100.0)):
        raw = bytearray(0x80)
        struct.pack_into("<fff", raw, 0, x, y, z); struct.pack_into("<ffff", raw, 0x10, 0, 0, 0, 1)
        struct.pack_into("<f", raw, 0x4C, limits[0]); struct.pack_into("<f", raw, 0x5C, limits[1])
        return bytes(raw)

    def test_candidates(self):
        feet = (8.63, 0.15, 12.08)
        data = self.record(1, 2, 3) + self.record(8.63, 0.15, 13.055) + self.record(8.63, 0.15, 13.0, (3.4e38, 3.4e38)) \
            + self.record(8.63, 0.15, 12.08) + self.record(8.635, 0.151, 13.0)
        self.assertEqual(levers.body_candidates(data, 0x1000, feet), [0x1000 + 0x80, 0x1000 + 0x200])   # the capsules only
        self.assertEqual(levers.body_candidates(data[:0x90], 0x1000, feet), [])                         # cut short: no read past


class FakeGame:
    """Stands in for levers.Game: answers the kernel calls the levers make and keeps their order."""

    def __init__(self, bodies_ok=True, refused=(), on_set=None):
        self.calls, self.hand, self.entity, self.slots, self.bodies_ok = [], 474, 500, [124, 33], bodies_ok
        self.pos = [1.0, 2.0, 3.0]
        self.refused = set(refused)                    # packages K.load refuses
        self.armor, self.first, self.on_set = 0x61B31723, None, on_set

    def lua(self, body, timeout=40):
        self.calls.append(body)
        if body.startswith("return K.where()"):
            return {"x": self.pos[0], "y": self.pos[1], "z": self.pos[2], "facing_x": 0.0, "facing_y": 1.0, "raw": "00" * 12,
                    "in_hand": self.hand, "primary": 474, "secondary": 476, "support": 0, "active": 1}
        if "K.ready(" in body:
            return ["resident", "aaaaaaaaaaaaaaaa"]
        if "K.customization(" in body:
            named = "Vertical Grip" in body
            return {"mods": ["a4fa3ef43a8cecaf", "f9df21c8e52cac95" if named else "9549ff64ba3fd5a1"],
                    "attachments": ["Vertical Grip (slot 1, f9df21c8e52cac95, in place of the default)"] if named else {},
                    "ids": ["f9df21c8e52cac95"] if named else {}}            # an empty Lua table comes back as {}
        if "K.equip(" in body:
            self.entity += 1
            return {"entity": self.entity, "old": 474}
        if body.startswith("K.take("):
            self.hand = self.entity; return True
        if body.startswith("return K.remove("):
            return True
        if body.startswith("return K.teleport("):
            if not self.bodies_ok and "{4096}" in body:
                raise levers.LeverError("refused: no physics body proven to be the Helldiver's among 1 candidates")
            x, y, z = (float(v) for v in body.split("}, ")[1].rstrip(")").split(", "))
            self.pos = [x, y, z]; return {"from": [1, 2, 3], "to": [x, y, z], "body": "0x2000"}
        if body.startswith("return K.stratagem_row("):
            return {"package": "bbbbbbbbbbbbbbbb", "item": 0x1FC9CA61 if "(32)" in body else 0, "traits": 0}
        if body.startswith("return K.load("):
            if body.split('"')[1] in self.refused:
                raise levers.LeverError("refused: HellForge would not load package %s and the game does not hold it" % body.split('"')[1])
            return "resident"
        if body.startswith("return K.add_stratagem("):
            self.slots.append(int(body.split("(")[1].rstrip(")"))); return len(self.slots)
        if body.startswith("return K.armor_state()"):
            return {"entity": 77, "index": 0, "pending": {"armor": self.armor}, "applied": {"armor": self.armor}, "first": self.first}
        if body.startswith("return K.armor("):
            kit = int(body.split("(")[1].rstrip(")"))
            self.first = self.first or self.armor
            old, self.armor = self.armor, kit
            if self.on_set: self.on_set()
            return {"entity": 77, "from": old, "to": kit, "applied": old, "first": self.first}
        if body.startswith("return K.stratagems()"):
            return [{"slot": i + 1, "type": t, "uses": 0xFFFFFFFF} for i, t in enumerate(self.slots)]
        raise AssertionError("unexpected kernel call: " + body)


class Work(unittest.TestCase):
    def tool(self, game, **more):
        return levers.Levers(game=game, names=levers.parse_content(HEADER), sleep=lambda s: None, **more)

    def test_loadout_order(self):
        game = FakeGame()
        result = self.tool(game).loadout("primary", "liberator", ["Vertical Grip"])
        kinds = [c.split("(")[0].split()[-1] for c in game.calls]
        self.assertLess(game.calls.index(next(c for c in game.calls if "K.ready(" in c)), game.calls.index(next(c for c in game.calls if "K.spawn(" in c)))
        spawn = next(c for c in game.calls if "K.spawn(" in c)
        chosen = next(c for c in game.calls if "K.customization(" in c)
        self.assertIn('K.customization("968211c0033dce64",{"Vertical Grip"})', chosen)        # defaults, the grip in its slot
        self.assertIn('{"a4fa3ef43a8cecaf","f9df21c8e52cac95"}', spawn)                       # spawned with that list
        self.assertIn("K.equip(e,1)", spawn)
        # round 64: the grip's unit (standard_verticalgrip) made resident before the spawn, by a package HellForge loads
        grip = game.calls.index('return K.load("ca8d89f4fb0ce5ef")')
        self.assertLess(game.calls.index(chosen), grip); self.assertLess(grip, game.calls.index(spawn))
        self.assertEqual(result["units"], [{"id": "f9df21c8e52cac95", "unit": "underbarrel/standard_verticalgrip", "nodes": 13,
                                            "grip_node": 8, "package": "ca8d89f4fb0ce5ef", "tried": []}])
        self.assertEqual(result["attachments"], ["Vertical Grip (slot 1, f9df21c8e52cac95, in place of the default)"])
        self.assertLess(game.calls.index(spawn), game.calls.index("K.take(1) return true"))
        self.assertEqual(game.calls[-2], "return K.remove(474)")                              # the displaced one, last
        self.assertTrue(result["in_hand"]); self.assertEqual(result["entity"], 501); self.assertIn("K.where", kinds[-1])
        with self.assertRaises(levers.LeverError):
            self.tool(FakeGame()).loadout("grenade", "liberator")

    def test_loadout_attachment_unit_first(self):
        """Round 64: without its unit resident the game fits a one-node stand-in with no grip node, so the lever
        refuses unless told to go on; each package holding the unit is tried, HellForge's first."""
        game = FakeGame(refused={"ca8d89f4fb0ce5ef", "64f56a84b883af7d", "fc5b6bff0db90aab"})
        with self.assertRaises(levers.LeverError) as said:
            self.tool(game).loadout("primary", "liberator", ["Vertical Grip"])
        self.assertIn("one-node stand-in", str(said.exception))
        self.assertFalse(any("K.spawn(" in c for c in game.calls))                           # nothing spawned
        loads = [c for c in game.calls if c.startswith("return K.load(")]
        self.assertEqual(loads, ['return K.load("ca8d89f4fb0ce5ef")', 'return K.load("64f56a84b883af7d")', 'return K.load("fc5b6bff0db90aab")'])
        game = FakeGame(refused={"ca8d89f4fb0ce5ef", "64f56a84b883af7d", "fc5b6bff0db90aab"})
        result = self.tool(game).loadout("primary", "liberator", ["Vertical Grip"], stand_in=True)
        self.assertIn("could be loaded", result["units"][0]["stand_in"]); self.assertIsNone(result["units"][0]["package"])
        self.assertTrue(any("K.spawn(" in c for c in game.calls))
        game = FakeGame(refused={"ca8d89f4fb0ce5ef"})                                       # the game holds another one
        self.assertEqual(self.tool(game).loadout("primary", "liberator", ["Vertical Grip"])["units"][0]["package"], "64f56a84b883af7d")
        game = FakeGame()                                                                    # no attachment named: no load
        result = self.tool(game).loadout("primary", "liberator")
        self.assertEqual((result["units"], result["attachments"]), ([], []))
        self.assertIn('{"a4fa3ef43a8cecaf","9549ff64ba3fd5a1"}', next(c for c in game.calls if "K.spawn(" in c))
        self.assertFalse(any(c.startswith("return K.load(") for c in game.calls))
        unknown = self.tool(FakeGame(), units={})                                            # a unit the table lacks
        with self.assertRaises(levers.LeverError):
            unknown.loadout("primary", "liberator", ["Vertical Grip"])
        self.assertIn("not an attachment unit", self.tool(FakeGame(), units={}).loadout("primary", "liberator", ["Vertical Grip"], stand_in=True)["units"][0]["stand_in"])

    def test_attachment_units_table(self):
        """The grip nodes of build 25480438's attachment units (filediver over HellForge's game folder): only the
        vertical grips and a few unnamed grip or fore-end units carry IK_left; no magazine, muzzle or optic does."""
        units = json.loads(levers.UNITS_FILE.read_text())["units"]
        grips = {u["path"]: (u["nodes"], u["ik_left"]) for u in units.values() if u["path"] and u["ik_left"]}
        self.assertEqual(grips, {"underbarrel/standard_verticalgrip": (13, [8]), "underbarrel/flashlight_verticalgrip": (14, [8]),
                                 "underbarrel/advanced_verticalgrip": (17, [11]), "underbarrel/45degree_verticalgrip": (16, [10])})
        for u in units.values():
            if u["path"] and u["path"].split("/")[0] in ("magazine", "muzzle", "optics"):
                self.assertEqual(u["ik_left"], [], u["path"])
            self.assertTrue(set(u["loadable"]) <= set(u["packages"]))
        self.assertEqual(units["f9df21c8e52cac95"]["loadable"], ["ca8d89f4fb0ce5ef"])        # the SG-8P's loadout package
        self.assertEqual(units["9549ff64ba3fd5a1"]["packages"], ["c5de422eed100414"])        # not one HellForge loads

    def test_teleport_remembers_and_finds_again(self):
        with tempfile.TemporaryDirectory() as folder:
            memory = Path(folder) / "bodies.json"
            scans = []
            tool = self.tool(FakeGame(), bodies=lambda raw: scans.append(raw) or [0x2000], memory=memory)
            self.assertTrue(tool.teleport(5, 6)["moved"])
            self.assertTrue(tool.ahead(3)["moved"])
            self.assertEqual(len(scans), 1)                                                   # the second went by memory
            self.assertEqual(json.loads(memory.read_text()), {"bodies": [0x2000]})
            memory.write_text(json.dumps({"bodies": [4096]}))                                 # a stale address
            stale = self.tool(FakeGame(bodies_ok=False), bodies=lambda raw: scans.append(raw) or [0x2000], memory=memory)
            self.assertTrue(stale.teleport(5, 6)["moved"])
            self.assertEqual(len(scans), 2)
            with self.assertRaises(levers.LeverError):
                self.tool(FakeGame(), bodies=lambda raw: []).teleport(1, 1)

    def test_stratagems_add_and_load_first(self):
        game = FakeGame()
        rows = self.tool(game).stratagems(["patriot", "MG-206"])
        self.assertEqual([r["type"] for r in rows], [124, 33, 27, 32])                        # added after, nothing replaced
        self.assertEqual(rows[2]["name"], "EXO-45 Patriot Exosuit")
        add = game.calls.index("return K.add_stratagem(32)")
        self.assertTrue(any("K.ready(\"2152d5147b0ac418\")" in c for c in game.calls[:add]))  # the weapon's own package first
        self.assertTrue(any(c.startswith("return K.load(") for c in game.calls[:game.calls.index("return K.add_stratagem(27)")]))

    def test_not_built_levers_say_why(self):
        for word in ("grenade", "beacon", "enter"):
            self.assertGreater(len(levers.NOT_BUILT[word]), 40)
        self.assertNotIn("armor", levers.NOT_BUILT)                                           # round 80b: built
        self.assertEqual(levers.main(["levers.py", "spawn", "beacon", "x"]), 1)

    def account(self, folder):
        hf = Path(folder)
        save = hf / "userdata/profiles/devnew/cloud/testament_new.sav"
        save.parent.mkdir(parents=True)
        save.write_bytes(b"\0" * 81 + bytes.fromhex("524a1c26b9d55bb72317b361") + b"\0" * 40)   # helmet, cape, B-01 armour
        backend = hf / "profiles/devnew/profile.json"
        backend.parent.mkdir(parents=True)
        backend.write_text('{"customization": {}}')
        old = time.time() - 60
        for f in (save, backend): os.utime(f, (old, old))
        return levers.account_files(hf)

    def test_armor_sets_waits_and_proves_the_account(self):
        """Round 80b: the armour of the running mission only. The kit's package first, the game's SetArmorKit, the
        game's own frame applies it; the account's files (testament save, backend profile) unchanged around it."""
        with tempfile.TemporaryDirectory() as folder:
            files = self.account(folder)
            game = FakeGame()
            result = self.tool(game).armor("roadblock", files=files)
            self.assertEqual((result["kit"], result["name"], result["package"]), ("d63ffdd3", "SR-18 Roadblock", "1a204afc2362648b"))
            load = game.calls.index('return K.load("1a204afc2362648b")')
            self.assertLess(load, game.calls.index("return K.armor(%d)" % 0xD63FFDD3))
            self.assertTrue(result["applied"]); self.assertTrue(result["account_unchanged"])
            self.assertEqual(result["account_before"][0]["kits"], ["261c4a52", "61b31723", "b75bd5b9"])
            restored = self.tool(game).armor("restore", files=files)
            self.assertEqual(restored["kit"], "61b31723"); self.assertTrue(restored["applied"])
            self.assertEqual(game.armor, 0x61B31723)
            # a save written while the armour changed: a loud refusal, never "nothing saved"
            game = FakeGame(on_set=lambda: files[0].write_bytes(files[0].read_bytes() + b"x"))
            with self.assertRaises(levers.LeverError) as said:
                self.tool(game).armor("roadblock", files=files)
            self.assertIn("SAVED", str(said.exception))
            # the game's own mission-start save a moment ago: refused before anything is called (session 3)
            game = FakeGame()
            with self.assertRaises(levers.LeverError) as said:
                self.tool(game).armor("roadblock", files=files)
            self.assertIn("mission-start save", str(said.exception))
            self.assertFalse(any(c.startswith("return K.armor(") for c in game.calls))

    def test_armor_refuses_without_the_account_or_a_clear_kit(self):
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaises(levers.LeverError):
                levers.account_files(Path(folder))                                          # nothing to prove against
        kits = levers.armor_kits()
        self.assertEqual(levers.kit_of("SR-18 Roadblock", kits), (0xD63FFDD3, "SR-18 Roadblock", "1a204afc2362648b"))
        self.assertEqual(levers.kit_of("d63ffdd3", kits)[0], 0xD63FFDD3)
        with self.assertRaises(levers.LeverError):
            levers.kit_of("dc7304b9", kits)                                                   # the Roadblock helmet
        with self.assertRaises(levers.LeverError) as said:
            levers.kit_of("B-01 Tactical", kits)                                              # several kits share it
        self.assertIn("61b31723", str(said.exception))
        counts = [sum(1 for k in kits.values() if k["kind"] == c) for c in (0, 1, 2)]
        self.assertEqual(counts, [135, 158, 118])

    def test_armor_kernel(self):
        kernel = levers.KERNEL_FILE.read_text()
        self.assertIn("K.native('SET_ARMOR_KIT', 'void (*)(void *, uint32_t, uint32_t)')", kernel)
        self.assertIn("if row.kind ~= 0 then refuse(", kernel)
        body = kernel[kernel.index("function K.armor(kit)"):]
        self.assertLess(body.index("K.need_solo()"), body.index("SET_ARMOR_KIT"))
        self.assertNotIn("K.write(", body[:body.index("\nend\n")])                          # the game's call only
        site = levers.load_sites()["SET_ARMOR_KIT"]
        self.assertEqual(len(site["pattern"]) // 2, 0x140)                                    # pinned to its ret
        self.assertTrue(site["pattern"].endswith("5fc3"))


class Phases(unittest.TestCase):
    def test_shapes(self):
        self.assertEqual(set(phases_levers.PHASES), {"foregrip-liberator", "foregrip-adjudicator", "support-weapon",
                                                     "stratagem-throw", "exosuit-seat", "prone-melee"})
        import drive
        for name, (script, settle) in phases_levers.PHASES.items():
            self.assertTrue(drive.events(script), name)                 # every word is one the helper knows
        self.assertTrue(drive.events(phases_levers.CALL_EXOSUIT))
        self.assertEqual(phases_levers.front_of({"x": 1, "y": 2, "z": 3, "facing_x": 0, "facing_y": -1}, 2), (1, 0, 3.1))

    def test_reading(self):
        lines = ["10:00:01.000 Seat: in a vehicle's seat (an exosuit's, an FRV's): first person kept",
                 "10:00:02.000 Seat: +30 frames from the seat (+0 refused, +4 gliding), eye (0.00 0.10 0.60) m",
                 "10:00:02.100 Seat: cockpit: seen through: the suit 0x23e, found by its seat",
                 "10:00:09.000 Seat: left the seat: the diver and the vehicle as the game draws them",
                 "10:00:09.100 Weapon: key=aa name=\"AR-23 Liberator\"", "10:00:09.200 Grip: on the grip"]
        facts = phases_levers.seat_facts(lines)
        self.assertEqual((facts["entered"], facts["left"], facts["seat_frames"], facts["gliding_frames"], facts["seen_through"]), (True, True, 30, 4, True))
        self.assertFalse(phases_levers.seat_facts(lines[4:])["entered"])
        self.assertEqual(phases_levers.kept("foregrip-liberator", lines)["Grip:"]["count"], 1)
        self.assertIn("refused: x", phases_levers.summary({"refused": "refused: x"}))
        self.assertIn("with Vertical Grip", phases_levers.summary({"name": "AR-23 Liberator", "entity": 5, "in_hand": True, "attachments": ["Vertical Grip"]}))
        self.assertIn("; underbarrel/standard_verticalgrip from package ca8d89f4fb0ce5ef, grip node 8", phases_levers.summary(
            {"name": "AR-23 Liberator", "entity": 5, "in_hand": True, "attachments": ["Vertical Grip"], "units": [
                {"id": "f9df21c8e52cac95", "unit": "underbarrel/standard_verticalgrip", "grip_node": 8, "package": "ca8d89f4fb0ce5ef"}]}))

    def test_setup_uses_the_levers(self):
        game = FakeGame()
        tool = levers.Levers(game=game, names=levers.parse_content(HEADER), sleep=lambda s: None)
        report = phases_levers.setup("foregrip-liberator", tool)
        self.assertEqual(report["name"], "AR-23 Liberator")
        self.assertEqual(phases_levers.setup("prone-melee", tool), {})
        self.assertIn("refused", phases_levers.setup("foregrip-adjudicator", tool))          # not in this header: said, not raised


if __name__ == "__main__":
    unittest.main()
