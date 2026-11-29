"""Round 74: the rig hook's pins (src/rig_hook.h) against the saved game.dll images of build 25480438 and the live image
HellForge 0.5 rewrote, and the skin matrix copy's pin (src/skin_patch.h) against the saved and live helldivers2.exe images
(tools/verify_profile.py reads the rows), each once in its image."""
import os
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
IMAGES = [Path(os.environ.get("TFP_GAME_IMAGE", Path.home() / "Documents/ChatGPT/Linux HD2/native-work/evidence/game-pre1020.dll")),
          Path.home() / ".cache/tfp-verify47-ukey/game-moved.dll", Path.home() / ".cache/tfp-flicker72/game-live.bin"]
EXES = [Path.home() / "Documents/ChatGPT/Linux HD2/native-work/evidence/exe-25480438.bin", Path.home() / ".cache/tfp-flicker72/exe-live.bin"]
SKIN = re.compile(r'\{"(skin_copy)",true,UINT32_C\((0x[0-9a-f]+)\),"([0-9a-f]+)"\}')
ROW = re.compile(r'\{"(\w+)",UINT32_C\((0x[0-9a-f]+)\),"([0-9a-f]+)"\}')


def pins():
    return {name: (int(rva, 16), bytes.fromhex(hexes)) for name, rva, hexes in ROW.findall((SRC / "rig_hook.h").read_text())}


class RigHookPins(unittest.TestCase):
    def test_rows(self):
        p = pins()
        self.assertEqual(sorted(p), ["rig_update", "rig_update_call"])
        self.assertEqual(p["rig_update"][0], 0x127a420)
        self.assertEqual(p["rig_update_call"][0], 0xab6f07)
        call = p["rig_update_call"][1]
        self.assertEqual(call[10], 0xE8)
        self.assertEqual(0xab6f07 + 15 + int.from_bytes(call[11:15], "little", signed=True), 0x127a420)

    def test_against_the_images(self):
        found = [image for image in IMAGES if image.exists()]
        if not found:
            self.skipTest("no saved game.dll image of build 25480438 on this machine")
        for image in found:
            data = image.read_bytes()
            with self.subTest(image=image.name):
                for name, (rva, pin) in pins().items():
                    self.assertEqual(data[rva:rva + len(pin)], pin, name)
                    self.assertEqual(data.count(pin), 1, name)
                out = subprocess.run(["python3", str(ROOT / "tools/verify_profile.py"), "--image", str(image), "--header", str(SRC / "rig_hook.h")],
                                     capture_output=True, text=True)
                self.assertEqual(out.returncode, 0, out.stdout)
                self.assertIn("ok rig_update 0x127a420", out.stdout)
                self.assertIn("ok rig_update_call 0xab6f07", out.stdout)


class SkinCopyPin(unittest.TestCase):
    def test_against_the_exe_images(self):
        (name, rva, hexes), = SKIN.findall((SRC / "skin_patch.h").read_text())
        rva, pin = int(rva, 16), bytes.fromhex(hexes)
        self.assertEqual(rva, 0x4f20b0)
        self.assertEqual(pin[-5], 0xE8)  # the call of the message allocator exe+0x4f1ea0 closes the pin
        self.assertEqual(rva + len(pin) + int.from_bytes(pin[-4:], "little", signed=True), 0x4f1ea0)
        found = [image for image in EXES + IMAGES[:1] if image.exists()]
        exes = [image for image in EXES if image.exists()]
        if not exes:
            self.skipTest("no saved helldivers2.exe image of build 25480438 on this machine")
        for image in exes:
            data = image.read_bytes()
            with self.subTest(image=image.name):
                self.assertEqual(data[rva:rva + len(pin)], pin)
                self.assertEqual(data.count(pin), 1)
                game = next((g for g in IMAGES if g.exists()), None)
                if game is None:
                    continue
                out = subprocess.run(["python3", str(ROOT / "tools/verify_profile.py"), "--image", str(game), "--exe-image", str(image),
                                      "--header", str(SRC / "skin_patch.h")], capture_output=True, text=True)
                self.assertEqual(out.returncode, 0, out.stdout)
                self.assertIn("ok skin_copy 0x4f20b0", out.stdout)
        self.assertTrue(found)


if __name__ == "__main__":
    unittest.main()
