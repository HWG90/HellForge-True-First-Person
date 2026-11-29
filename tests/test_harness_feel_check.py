"""Round 66: the feel model's numbers in the mod log (the Feel line's cant= sway= dip= landings= and the
"Motion: landing" event line) read by tools/harness/trace.py and judged by tools/harness/feel_check.py; never a game."""
import io
import subprocess
import sys
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import feel_check  # noqa: E402
import trace  # noqa: E402

# A real Feel line of 0.6.0-feel (session 5118ebc8, 08:10:20.229) with the round-66 fields appended at its end.
OLD = ("08:10:20.229 Feel: t=614524.2 pose=armed blend=1.00 wjump=0.0000m/0.00deg placements=1 motion=30 err=0 writes=59 "
       "look=on motion=on action=idle phase=active move=0.0011m turn=0.13deg bob_weight=0.00 speed=0.00 scale=1.00 applied=30 "
       "softened=0 refused=0 head=active:54 sleeves=refused grip=refused corr=0 max=0.000m/0.0deg dof=owned vignette=owned:9 "
       "markers=shown move=idle aimopt=off")


def feel(stamp, cant, sway=0.0, dip=0.0, landings=0, action="idle", speed=0.0):
    line = OLD.replace("08:10:20.229", stamp).replace("action=idle", f"action={action}").replace("speed=0.00", f"speed={speed:.2f}")
    return f"{line} cant={cant:+.2f} sway={sway:.2f} dip={dip:.2f} landings={landings}"


class Reader(unittest.TestCase):
    def test_the_new_fields_are_read(self):
        (row,) = trace.feel_rows([feel("08:10:20.229", -2.5, 0.85, 1.7, 1, "walk", 3.1)])
        self.assertAlmostEqual(row["at"], 8 * 3600 + 10 * 60 + 20.229)
        self.assertEqual((row["cant"], row["sway"], row["dip"], row["landings"]), (-2.5, 0.85, 1.7, 1))
        self.assertEqual((row["action"], row["speed"]), ("walk", 3.1))
        self.assertAlmostEqual(row["t"], 614524.2)

    def test_a_line_of_an_older_build_is_not_a_row(self):
        self.assertEqual(trace.feel_rows([OLD]), [])

    def test_the_landing_event(self):
        lines = ["08:10:21.004 Motion: action=idle placement=x", "08:10:21.500 Motion: landing fall=6.25 depth=3.40"]
        (event,) = trace.landing_events(lines)
        self.assertEqual((event["fall"], event["depth"]), (6.25, 3.4))
        self.assertAlmostEqual(event["at"], 8 * 3600 + 10 * 60 + 21.5)


def session():
    """Idle 2 s, strafe right 2 s (the gun's top to the right: +), strafe left 2 s, one landing."""
    lines = [feel("12:00:01.000", 0.0, 0.9), feel("12:00:02.000", 0.01, 1.4),
             feel("12:00:03.000", 1.9, 0.1, action="walk", speed=2.0), feel("12:00:04.000", 2.1, 0.0, action="walk", speed=2.0),
             feel("12:00:05.000", -1.8, 0.0, action="walk", speed=2.0), feel("12:00:06.000", -2.2, 0.0, action="walk", speed=2.0),
             "12:00:06.400 Motion: landing fall=5.96 depth=3.17",
             feel("12:00:07.000", 0.0, 0.2, 2.9, 1, action="idle", speed=0.4)]
    return lines


class Check(unittest.TestCase):
    def test_signs_sway_and_landings(self):
        report = feel_check.check(session(), right=[(trace.stamp_s("12:00:02.500"), trace.stamp_s("12:00:04.500"))],
                                  left=[(trace.stamp_s("12:00:04.500"), trace.stamp_s("12:00:06.200"))])
        self.assertEqual(report["right"]["sign"], "+")
        self.assertEqual(report["left"]["sign"], "-")
        self.assertAlmostEqual(report["right"]["cant_deg"], 2.1)
        self.assertAlmostEqual(report["left"]["cant_deg"], -2.2)
        self.assertTrue(report["right"]["as_designed"] and report["left"]["as_designed"])
        self.assertAlmostEqual(report["idle_sway_mm"], 1.4)   # idle and still only: the 0.2 at 0.40 m/s is not
        self.assertEqual(report["landings"], [{"at": "12:00:06.400", "fall": 5.96, "depth": 3.17}])
        self.assertEqual(report["feel_landings"], 1)
        self.assertTrue(report["ok"])

    def test_a_cant_the_wrong_way_fails(self):
        lines = [l.replace("cant=+2.10", "cant=-2.10").replace("cant=+1.90", "cant=-1.90") for l in session()]
        report = feel_check.check(lines, right=[(trace.stamp_s("12:00:02.500"), trace.stamp_s("12:00:04.500"))])
        self.assertEqual(report["right"]["sign"], "-")
        self.assertFalse(report["right"]["as_designed"])
        self.assertFalse(report["ok"])

    def test_a_window_with_no_feel_line_says_so(self):
        report = feel_check.check(session(), right=[(trace.stamp_s("13:00:00"), trace.stamp_s("13:00:05"))])
        self.assertEqual(report["right"]["rows"], 0)
        self.assertIsNone(report["right"]["sign"])
        self.assertFalse(report["ok"])

    def test_the_command_line(self):
        log = Path(self.id().replace(".", "_") + ".log")
        tmp = ROOT / "work" / "tests" / log
        tmp.parent.mkdir(parents=True, exist_ok=True)
        tmp.write_text("\n".join(session()) + "\n")
        out = io.StringIO()
        with redirect_stdout(out):
            code = feel_check.main(["feel_check.py", str(tmp), "--right", "12:00:02.500-12:00:04.500",
                                    "--left", "12:00:04.500-12:00:06.200"])
        text = out.getvalue()
        self.assertEqual(code, 0, text)
        self.assertIn("strafe right: cant +2.10 deg (+, as designed: +)", text)
        self.assertIn("strafe left: cant -2.20 deg (-, as designed: -)", text)
        self.assertIn("idle sway: largest 1.40 mm", text)
        self.assertIn("landing 12:00:06.400 fall 5.96 m/s depth 3.17 cm", text)
        bad = subprocess.run([sys.executable, str(ROOT / "tools/harness/feel_check.py"), str(tmp), "--right", "12:00:04.500-12:00:06.200"],
                             capture_output=True, text=True)
        self.assertEqual(bad.returncode, 1, bad.stdout + bad.stderr)


if __name__ == "__main__":
    unittest.main()
