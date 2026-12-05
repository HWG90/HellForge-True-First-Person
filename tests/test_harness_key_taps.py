"""Round 50: `key NAME` holds the keys the mod polls for 250 ms (two game updates and more), the game's own keys for
80 ms as before; `tap NAME MS` is the short press itself."""
import sys
import unittest
from pathlib import Path
from subprocess import CompletedProcess
from unittest.mock import patch

HARNESS = Path(__file__).resolve().parents[1] / "tools" / "harness"
sys.path.insert(0, str(HARNESS))
import drive


def held_ms(script):
    """{key code: [ms held, ...]} of a script's presses."""
    lines, _ = drive.events(script)
    down, held = {}, {}
    for line in lines:
        at, kind, code = line.split()
        if kind == "d":
            down[code] = int(at)
        elif kind == "u":
            held.setdefault(code, []).append(int(at) - down.pop(code))
    return held


class KeyHold(unittest.TestCase):
    def test_the_mods_polled_keys_are_held_for_two_updates_and_more(self):
        for name in (drive.TOGGLE, "f10", "f11", "f9", "pageup", "U"):
            with self.subTest(name=name):
                self.assertEqual(held_ms(f"key {name}"), {drive._code(name): [250]})
        # two updates even at 10 a second, the slowest the sessions showed
        self.assertGreaterEqual(drive.POLLED_HOLD_S, 2 * 0.1)

    def test_escape_and_esc_use_the_same_key_and_release(self):
        self.assertEqual(drive.events("key escape"), drive.events("key esc"))
        self.assertEqual(held_ms("key Escape"), {"27": [80]})
        held = drive.held_after("down escape; keep esc")
        self.assertEqual(held, {"esc"})
        self.assertEqual(drive.held_after("up Escape", held), set())

    def test_the_games_keys_keep_80_ms(self):
        for name in ("r", "g", "c", "z", "1", "2", "ctrl", "space", "e", "pagedown", "arrowup"):
            with self.subTest(name=name):
                self.assertEqual(held_ms(f"key {name}"), {drive._code(name): [80]})

    def test_an_explicit_time_wins_and_hold_and_click_are_as_before(self):
        self.assertEqual(held_ms("key u 0.5"), {"85": [500]})
        self.assertEqual(held_ms("key r 0.2"), {"82": [200]})
        self.assertEqual(held_ms("hold w 0.7"), {"87": [700]})
        self.assertEqual(held_ms("hold u"), {"85": [80]})
        self.assertEqual(held_ms("click left"), {"L": [80]})
        self.assertEqual(held_ms("click left 0.6"), {"L": [600]})

    def test_the_script_time_counts_the_longer_hold(self):
        lines, total = drive.events("key f10; key r")
        self.assertEqual(lines, ["0 d 121", "250 u 121", "280 d 82", "360 u 82"])
        self.assertAlmostEqual(total, 0.39)


class Tap(unittest.TestCase):
    def test_tap_is_down_for_the_milliseconds_given(self):
        lines, total = drive.events("wait 1; tap u 20; wait 0.5; tap f10 5")
        self.assertEqual(lines, ["1000 d 85", "1020 u 85", "1550 d 121", "1555 u 121"])
        self.assertAlmostEqual(total, 1.585)

    def test_tap_refuses_what_is_not_a_key_and_a_time(self):
        for script in ("tap u", "tap u 0", "tap u 0.02", "tap u 1001", "tap u 20 3", "tap nokey 20", "tap u -5"):
            with self.subTest(script=script):
                with self.assertRaises(drive.DriveError):
                    drive.events(script)

    def test_a_tapped_key_is_not_left_held(self):
        self.assertEqual(drive.held_after("down right; keep right; tap u 20"), {"right"})
        self.assertEqual(drive.held_after("tap right 20", {"right"}), set())


class MouseLook(unittest.TestCase):
    def test_look_preserves_small_and_uneven_signed_counts(self):
        for dx, dy in ((4, -7), (101, -199), (-1, 1), (0, 0)):
            with self.subTest(dx=dx, dy=dy):
                lines, total = drive.events(f"look {dx} {dy}")
                moves = [tuple(int(delta) for delta in line.split()[2:]) for line in lines]
                mirror, _ = drive.events(f"look {-dx} {-dy}")
                self.assertEqual(tuple(map(sum, zip(*moves))), (dx, dy))
                self.assertEqual([line.split()[2:] for line in mirror], [[str(-x), str(-y)] for x, y in moves])
                self.assertEqual(len(moves), 10)
                self.assertAlmostEqual(total, .20)

class InputFocus(unittest.TestCase):
    def setUp(self):
        self.enterContext(patch.object(drive, "_helper", return_value=Path("/tmp/win-input.exe")))
        self.enterContext(patch.object(drive, "_wine_session", return_value=({}, Path("/tmp/wineserver"))))
        self.enterContext(patch.object(drive, "has_focus", return_value=True))
        self.enterContext(patch.object(drive.time, "sleep"))
        self.focus = self.enterContext(patch.object(drive, "focus", return_value=True))
        self.run_helper = self.enterContext(patch.object(drive.subprocess, "run"))

    def test_reacquires_focus_if_the_helper_rejected_all_events(self):
        self.run_helper.side_effect = [CompletedProcess([], 5), CompletedProcess([], 0)]

        device = drive.Input()
        device.run("down right; keep right")

        self.focus.assert_called_once_with()
        self.assertEqual(self.run_helper.call_count, 2)
        self.assertEqual(device.held, {"right"})

    def test_does_not_repeat_after_the_helper_may_have_sent_events(self):
        self.run_helper.return_value = CompletedProcess([], 4, stderr="")

        with self.assertRaisesRegex(drive.DriveError, r"failed \(4\)"):
            drive.Input().run("tap u 20")

        self.focus.assert_not_called()
        self.assertEqual(self.run_helper.call_count, 1)


if __name__ == "__main__":
    unittest.main()
