"""Round 67b: the "Grip: visible hand:" probe lines (src/arm_drive.c tfp_arm_drive_visible_line) read by
tools/harness/hand_check.py; never a game. The lines are the ones tests/arm_drive_test.c prints from the fake engine."""
import io
import sys
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import hand_check  # noqa: E402
import trace  # noqa: E402

OFF = "Animated arms off (the game's own arm pose; the mod's left-arm reach switched off); the rig's left hand (node 13) from the fitted grip's node: at the entry (the game's pose) 0.126 m (0.126 to 0.126), written 0.126 m (0.126 to 0.126), drawn 0.126 m (0.126 to 0.126) (moved after the writes on 0 frames); turned from it: at the entry 51.9 deg (51.9 to 51.9), written 51.9 deg (51.9 to 51.9), drawn 51.9 deg (51.9 to 51.9); reading: off the grip, nothing of this mod moved the arm: the game's pose does not follow the moved IK_left"
OFF_MORE = "the glove's bone on the rig's hand from the fitted grip's node: at the entry (the game's pose) 0.126 m (0.126 to 0.126), written 0.126 m (0.126 to 0.126), drawn 0.126 m (0.126 to 0.126), 0.000 m from the rig's hand at most; at the entry the rig's hand is 0.000 m (0.000 to 0.000) from the gun's own IK_left where the game keeps it; the gun's IK_left at the entry: 38 frames still this mod's record, 0 rewritten by the game; once drawn the hand is +0.042 m right, +0.040 m up, -0.112 m forward of the grip as the camera sees it"
REACH = "Animated arms off (the game's own arm pose; the mod's left-arm reach in force 20 of 20 frames, 20 all the way, let go on 0 (the game's hand over 0.25 m from grip and IK_left)); the rig's left hand (node 13) from the fitted grip's node: at the entry (the game's pose) 0.126 m (0.126 to 0.126), written 0.000 m (0.000 to 0.000), drawn 0.000 m (0.000 to 0.000) (moved after the writes on 0 frames); turned from it: at the entry 51.9 deg (51.9 to 51.9), written 0.0 deg (0.0 to 0.0), drawn 0.0 deg (0.0 to 0.0); reading: on the grip in the rig's matrices once the draw returned (not what the screen shows: round 68)"
REACH_MORE = "the glove's bone on the rig's hand from the fitted grip's node: at the entry (the game's pose) 0.126 m (0.126 to 0.126), written 0.000 m (0.000 to 0.000), drawn 0.000 m (0.000 to 0.000), 0.000 m from the rig's hand at most; at the entry the rig's hand is 0.000 m (0.000 to 0.000) from the gun's own IK_left where the game keeps it; the gun's IK_left at the entry: 20 frames still this mod's record, 0 rewritten by the game; once drawn the hand is -0.000 m right, +0.000 m up, -0.000 m forward of the grip as the camera sees it"
LET_GO = "Animated arms off (the game's own arm pose; the mod's left-arm reach in force 15 of 40 frames, 0 all the way, let go on 40 (the game's hand over 0.25 m from grip and IK_left)); the rig's left hand (node 13) from the fitted grip's node: at the entry (the game's pose) 0.598 m (0.598 to 0.598), written 0.598 m (0.021 to 0.598), drawn 0.598 m (0.021 to 0.598) (moved after the writes on 0 frames); turned from it: at the entry 90.0 deg (90.0 to 90.0), written 90.0 deg (2.8 to 90.0), drawn 90.0 deg (2.8 to 90.0); reading: off the grip: the game has the hand away from it (an action it does not flag), so the reach let go"
NONE = ("Animated arms off (the game's own arm pose; the mod's left-arm reach switched off); the first-person rig's arms are drawn "
        "(the camera on its eye); no fitted grip node on the gun in the hands: nothing to measure")


def at(stamp, text, more=False):
    return f"{stamp} Grip: visible hand{', glove and gun' if more else ''}: {text}"


class Reader(unittest.TestCase):
    def test_the_round_63_line(self):
        first, second = hand_check.rows([at("10:00:01.000", OFF), at("10:00:01.000", OFF_MORE, True)])
        self.assertEqual((first["mode"], first["none"], first["part"]), ("off", False, 0))
        self.assertEqual(first["entry"], (0.126, 0.126, 0.126))
        self.assertEqual(first["drawn"], (0.126, 0.126, 0.126))
        self.assertEqual(first["turn_drawn"], (51.9, 51.9, 51.9))
        self.assertTrue(first["reading"].startswith("off the grip, nothing of this mod moved the arm"))
        self.assertEqual((second["ik_kept"], second["ik_rewritten"]), (38, 0))
        self.assertEqual(second["glove_drawn"], (0.126, 0.126, 0.126))
        self.assertEqual(second["glove_off"], 0.0)
        self.assertEqual(second["camera"], (0.042, 0.040, -0.112))

    def test_the_reach_line(self):
        (row,) = hand_check.rows([at("10:00:02.000", REACH)])
        self.assertEqual(row["mode"], "off+reach")
        self.assertEqual((row["reach"], row["frames"], row["held"], row["let_go"]), (20, 20, 20, 0))
        self.assertEqual(row["drawn"], (0.0, 0.0, 0.0))
        self.assertEqual(row["turn_drawn"], (0.0, 0.0, 0.0))

    def test_no_grip_and_windows(self):
        lines = [at("10:00:01.000", NONE), at("10:00:05.000", OFF)]
        self.assertTrue(hand_check.rows(lines)[0]["none"])
        (row,) = hand_check.rows(lines, [(trace.stamp_s("10:00:04"), trace.stamp_s("10:00:06"))])
        self.assertEqual(row["stamp"], "10:00:05.000")


class Check(unittest.TestCase):
    def test_skin_carry_is_reported_without_drawn_distance(self):
        skin = (
            "Animated arms on (the mod's copy of the body's arms, its reach on the grip) 60 of 60 frames; "
            "the rig's left hand (node 13) from the fitted grip's node: at the entry (the game's pose) "
            "0.140 m (0.139 to 0.141), written not measured, drawn not measured (moved after the writes on 0 frames); "
            "skipped post-entry on 60 skin frames; turned from it: at the entry 55.6 deg (55.4 to 55.7), "
            "written not measured, drawn not measured; reading: post-entry pose uses the skin palette"
        )
        report = hand_check.check([at("10:00:01.000", skin), at("10:00:02.000", skin)])
        mode = report["modes"]["on"]
        self.assertEqual(mode["skin_skipped"], 120)
        self.assertEqual(mode["entry"]["most"], 0.140)
        self.assertIsNone(mode["drawn"])

    def test_three_modes(self):
        lines = [at("10:00:01.000", OFF), at("10:00:01.000", OFF_MORE, True), at("10:00:02.000", NONE),
                 at("10:00:03.000", REACH), at("10:00:03.000", REACH_MORE, True), at("10:00:04.000", REACH),
                 at("10:00:05.000", LET_GO)]
        report = hand_check.check(lines)
        self.assertTrue(report["ok"])
        off, reach = report["modes"]["off"], report["modes"]["off+reach"]
        self.assertEqual((off["seconds"], off["none"], off["held_seconds"]), (1, 1, 0))
        self.assertEqual((reach["seconds"], reach["held_seconds"], reach["let_go_seconds"]), (3, 2, 1))
        self.assertAlmostEqual(reach["drawn"]["most"], 0.598)
        self.assertEqual(reach["readings"]["on the grip in the rig's matrices once the draw returned (not what the screen shows: round 68)"], 2)
        self.assertEqual(reach["ik_kept"], 20)

    def test_main_prints_and_exits(self):
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / "mod.log"
            log.write_text("\n".join([at("10:00:03.000", REACH), at("10:00:03.000", REACH_MORE, True)]) + "\n")
            out = io.StringIO()
            with redirect_stdout(out):
                self.assertEqual(hand_check.main(["hand_check.py", str(log)]), 0)
            self.assertIn("Animated arms off + visible_hand_on.txt: 1 seconds with a fitted grip", out.getvalue())
            log.write_text(at("10:00:02.000", NONE) + "\n")
            with redirect_stdout(io.StringIO()):
                self.assertEqual(hand_check.main(["hand_check.py", str(log)]), 1)


if __name__ == "__main__":
    unittest.main()
