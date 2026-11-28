"""Round 57: the start-up made safe after a field crash (docs/design/START-TRACE.md). Offline, never the game:

- start-up breadcrumbs: a start that really faults (tests/start_trace_crash.c, an access violation in a child process)
  inside each step in turn leaves that step's marker on disk, and the next start skips exactly that step;
- the markers stand before their steps in the mod's own sources (mod_view.c, mod_editor.c, mod_panel.c, wire_engine.c);
- the quit guard: its 93-byte pin is build 25480438's release routine and occurs once in game.dll (the 20-byte prologue
  checked until round 56 occurs 1823 times); a changed body is refused by the runtime check (tests/quit_guard_test.c);
  the assembled detour keeps RCX, RDX, R8, R9 and XMM0-XMM3 (tools/check_quit_thunk.py), and a thunk that writes RDX
  before its jump is caught both by the checker and by running it."""
import os
import re
import shutil
import signal
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
WORK = ROOT / "work" / "tests" / "round57"
HF = Path(os.environ.get("HF", Path.home() / ".local/share/hellforge-prefix/pfx/drive_c/users/steamuser/Documents/HellForge"))
ZIG = Path(os.environ.get("ZIG", HF / "tools/zig-linux/zig"))
IMAGES = [Path(os.environ.get("TFP_GAME_IMAGE", Path.home() / "Documents/ChatGPT/Linux HD2/native-work/evidence/game-pre1020.dll")),
          Path.home() / ".cache/tfp-verify47-ukey/game-moved.dll"]
STEPS = ["lua51-hooks", "first-tick", "image", "pins", "lua51-check", "settings", "engine-head", "engine-arms", "engine-grip", "maths",
         "editor-panel", "quit-guard", "menu", "settings-panel"]


def cc(output, *sources, flags=()):
    WORK.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-g", "-I", str(SRC), *flags, *map(str, sources), "-o", str(output)],
                   check=True)
    return output


class StartTraceCrash(unittest.TestCase):
    """Fault injection at each step: the marker is on disk before the step, and the next start skips exactly it."""

    @classmethod
    def setUpClass(cls):
        cls.exe = cc(WORK / "start_trace_crash", SRC / "start_trace.c", ROOT / "tests/start_trace_crash.c")

    def start(self, folder, crash="-"):
        return subprocess.run([str(self.exe), str(folder), crash], capture_output=True, text=True, timeout=30)

    def test_steps_are_the_header_s(self):
        header = (SRC / "start_trace.h").read_text()
        source = (SRC / "start_trace.c").read_text()
        names = re.findall(r'\[TFP_START_\w+\] = \{"([\w-]+)"', source)
        self.assertEqual(names, STEPS)
        self.assertEqual(len(re.findall(r"^\s+TFP_START_\w+,", header, re.M)), len(STEPS))

    def test_a_crash_in_each_step(self):
        for step in STEPS:
            with self.subTest(step=step), tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as folder:
                run = self.start(folder, step)
                self.assertEqual(run.returncode, -signal.SIGSEGV, run.stdout + run.stderr)  # a real access violation
                lines = (Path(folder) / "start-progress.txt").read_text().splitlines()
                self.assertEqual(lines[0], "tfp-start 1 crash-test")
                self.assertEqual(lines[-1], "begin " + step)  # the marker was on disk before the step
                before = STEPS[:STEPS.index(step)]
                self.assertEqual(lines[1:-1], [f"{kind} {s}" for s in before for kind in ("begin", "done")])  # in step order
                self.assertIn("log: Start: " + step, run.stdout)
                # the next start: exactly that step skipped, the start completes
                again = self.start(folder)
                self.assertEqual(again.returncode, 0, again.stdout)
                skipped = re.findall(r"^skipped (\S+)$", again.stdout, re.M)
                self.assertEqual(skipped, [step])
                self.assertIn(f"Start: the last start stopped at {step}", again.stdout)
                self.assertIn("ended", again.stdout)
                # kept for one more try; the try after it runs it and removes the file
                self.assertIn(f"record {step} 1", (Path(folder) / "start-progress.txt").read_text())
                third = self.start(folder)
                self.assertEqual(re.findall(r"^skipped (\S+)$", third.stdout, re.M), [])
                self.assertFalse((Path(folder) / "start-progress.txt").exists())

    def test_two_stops_hold_the_step(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as folder:
            self.start(folder, "quit-guard")
            self.start(folder)                     # skipped, completes
            self.start(folder, "quit-guard")      # tried again, stops again
            for _ in range(2):
                run = self.start(folder)
                self.assertEqual(re.findall(r"^skipped (\S+)$", run.stdout, re.M), ["quit-guard"])
                self.assertIn("quit-guard is held", run.stdout)

    def test_a_clean_start_leaves_nothing(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as folder:
            run = self.start(folder)
            self.assertEqual(run.returncode, 0)
            self.assertFalse((Path(folder) / "start-progress.txt").exists())
            self.assertEqual(re.findall(r"^log: Start: ([\w-]+)$", run.stdout, re.M), STEPS)


class MarkersInTheSources(unittest.TestCase):
    """Each step's begin stands before the call it guards, in the mod's own code."""

    def before(self, path, marker, call):
        text = (SRC / path).read_text()
        m, c = text.find(marker), text.find(call)
        self.assertGreaterEqual(m, 0, f"{marker} not in {path}")
        self.assertGreaterEqual(c, 0, f"{call} not in {path}")
        self.assertLess(m, c, f"{path}: {marker} must come before {call}")
        return text

    def test_mod_view(self):
        self.before("mod_view.c", "start_step(TFP_START_LUA_HOOKS)", "tfp_win_engine_init(api, mod)")
        self.before("mod_view.c", "start_step(TFP_START_IMAGE)", "tfp_win_setup(hf, owner)")
        self.before("mod_view.c", "start_step(TFP_START_PINS)", "check_pins(true)")
        self.before("mod_view.c", "start_step(TFP_START_LUA_CHECK)", "eng_arm(")
        self.before("mod_view.c", "start_step(TFP_START_SETTINGS)", "    start();")
        self.before("mod_view.c", "start_step(TFP_START_QUIT_GUARD)", "(void *)tfp_quit_release_thunk")
        text = (SRC / "mod_view.c").read_text()
        # the trace is opened at init before the first marker, and ended only once the start-up is complete
        self.assertLess(text.find("tfp_start_trace_open("), text.find("start_step(TFP_START_LUA_HOOKS)"))
        self.assertIn("tfp_start_trace_end(&start_trace, true)", text)

    def test_modules(self):
        self.before("mod_editor.c", "tfp_start_begin(TFP_START_EDITOR_PANEL)", "ov->register_panel(&def)")
        self.before("mod_panel.c", "tfp_start_begin(TFP_START_MENU)", "tfp_mod_menu_try(hf_api, hf_mod, w, unavailable, edit);\n    tfp_start_done")
        self.before("mod_panel.c", "tfp_start_begin(TFP_START_SETTINGS_PANEL)", "return api;")
        text = self.before("wire_engine.c", "start_begin(st, m)", "st->api.cfunction(st->api.user, f->path)")
        self.assertLess(text.find("start_begin(st, TFP_WE_MODULES)"), text.find("tfp_wire_engine_check_maths(st->w)"))


def parse_pin():
    text = (SRC / "quit_guard.h").read_text()
    m = re.search(r'\{"quit_release",\s*UINT32_C\((0x[0-9a-f]+)\),\s*"([0-9a-f]+)"\}', text)
    return int(m.group(1), 16), bytes.fromhex(m.group(2))


class QuitGuardPin(unittest.TestCase):
    def test_pin_shape(self):
        rva, pin = parse_pin()
        self.assertEqual(rva, 0x873a70)
        self.assertGreaterEqual(len(pin), 64)
        self.assertEqual(pin[:20].hex(), "48895c240848896c24104889742418574883ec20")  # starts with the round-56 prologue

    def test_pin_against_the_game_images(self):
        rva, pin = parse_pin()
        found = [image for image in IMAGES if image.exists()]
        if not found:
            self.skipTest("no saved game.dll image of build 25480438 on this machine")
        for image in found:
            data = image.read_bytes()
            with self.subTest(image=image.name):
                self.assertEqual(data[rva:rva + len(pin)], pin)
                self.assertEqual(data.count(pin), 1)          # unique in game.dll
                self.assertGreater(data.count(pin[:20]), 100)  # the old 20-byte check was not
                out = subprocess.run(["python3", str(ROOT / "tools/verify_profile.py"), "--image", str(image), "--header", str(SRC / "quit_guard.h")],
                                     capture_output=True, text=True)
                self.assertEqual(out.returncode, 0, out.stdout)
                self.assertIn("ok quit_release 0x873a70", out.stdout)
                changed = bytearray(data[:rva + len(pin) + 16])
                changed[rva + 40] ^= 0xff
                with tempfile.NamedTemporaryFile(dir=os.environ.get("TMPDIR")) as copy:
                    copy.write(changed)
                    copy.flush()
                    out = subprocess.run(["python3", str(ROOT / "tools/verify_profile.py"), "--image", copy.name, "--header", str(SRC / "quit_guard.h")],
                                         capture_output=True, text=True)
                    self.assertEqual(out.returncode, 1)
                    self.assertIn("MISMATCH quit_release 0x873a70 at byte 40", out.stdout)


class QuitGuardThunk(unittest.TestCase):
    def mutated(self, folder):
        text = (SRC / "quit_guard_thunk.S").read_text()
        bad = text.replace(" popq %rcx\n jmpq", " popq %rcx\n xorl %edx,%edx\n jmpq")
        self.assertNotEqual(bad, text)
        path = Path(folder) / "quit_guard_thunk.S"
        path.write_text(bad)
        return path

    def test_running_it(self):
        good = cc(WORK / "quit_guard_thunk", SRC / "quit_guard_thunk.S", ROOT / "tests/quit_guard_thunk_test.c")
        self.assertEqual(subprocess.run([str(good)], capture_output=True).returncode, 0)
        with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as folder:
            bad = cc(Path(folder) / "bad", self.mutated(folder), ROOT / "tests/quit_guard_thunk_test.c")
            run = subprocess.run([str(bad)], capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn("got[0] == a && got[1] == b", run.stdout)

    def test_disassembly_check(self):
        if not ZIG.exists():
            self.skipTest("HellForge's zig is not on this machine")
        env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(ROOT / "work/zig-global"))
        with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as folder:
            for source, want in ((SRC / "quit_guard_thunk.S", 0), (self.mutated(folder), 1)):
                obj = Path(folder) / (source.stem + str(want) + ".obj")
                subprocess.run([str(ZIG), "cc", "-target", "x86_64-windows-gnu", "-c", str(source), "-o", str(obj)], check=True, env=env)
                run = subprocess.run(["python3", str(ROOT / "tools/check_quit_thunk.py"), str(obj)], capture_output=True, text=True)
                self.assertEqual(run.returncode, want, run.stdout)
                if want:
                    self.assertIn("RDX at the jump holds", run.stdout)


if __name__ == "__main__":
    unittest.main()
