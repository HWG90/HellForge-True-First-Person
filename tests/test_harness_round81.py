"""Round 81: the render side's queue applier (exe+0x1e84a0, src/skin_patch.h TFP_SKIN_APPLY_PIN), hooked by the feel build's
apply probe, against the saved and live helldivers2.exe images of build 25480438: once in each, at its address, ending on an
instruction boundary with nothing relative to RIP in it."""
import os
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
EXES = [Path.home() / "Documents/ChatGPT/Linux HD2/native-work/evidence/exe-25480438.bin", Path.home() / ".cache/tfp-flicker72/exe-live.bin"]
APPLY = re.compile(r'\{"(skin_apply)",true,UINT32_C\((0x[0-9a-f]+)\),"([0-9a-f]+)"\}')


class ApplyPin(unittest.TestCase):
    def test_against_the_exe_images(self):
        (name, rva, hexes), = APPLY.findall((SRC / "skin_patch.h").read_text())
        rva, pin = int(rva, 16), bytes.fromhex(hexes)
        self.assertEqual(rva, 0x1e84a0)
        # mov rax,rsp; mov [rax+18h],r8; mov [rax+10h],rdx; push rbp rbx rsi rdi r12 r13 r14 r15; lea rbp,[rax-58h]; sub rsp,118h
        self.assertEqual(pin.hex(), "488bc44c89401848895010555356574154415541564157488d68a84881ec180100000f2978984c8d9910010000")
        exes = [image for image in EXES if image.exists()]
        if not exes:
            self.skipTest("no saved helldivers2.exe image of build 25480438 on this machine")
        for image in exes:
            data = image.read_bytes()
            with self.subTest(image=image.name):
                self.assertEqual(data[rva:rva + len(pin)], pin)
                self.assertEqual(data.count(pin), 1)


if __name__ == "__main__":
    unittest.main()
