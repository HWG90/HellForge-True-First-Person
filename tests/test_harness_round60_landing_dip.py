"""Round 60, the landing dip (src/motion_math.h TFP_MOTION_LANDING_DIP) and the camera jump judges.

The dip is wanted motion: after a landing the weapon, and a smaller share of it the camera, dips a few centimetres on a
short smooth curve (it starts from rest) and comes back. Where the camera's share reaches the presented eye, the Trace line says
how much with dip=<m> (signed, vertical, already in eye_world), and tools/harness/trace.py takes it off the eye before
any judge reads it, no more of it than the model can make (trace.DIP_MOST_M, read from src/motion_math.h). So:
  1. the only fall landing of the soak logs (67-A #216, tests/reference/round55c) with the hardest capped camera dip
     added and labelled is judged exactly as without it;
  2. the same eye with the dip and no label is judged differently (the label is what excludes it);
  3. a snap labelled as a dip is excused only up to what a dip can be, and still fails as the filter's.
The model's own side (the camera's dip changes its step by under half the continuity's measure, and nothing of it is
taken up by tfp_continuity_step looking for jumps in every frame) is tests/motion_feel_test.c."""
import math
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import matrix  # noqa: E402
import trace  # noqa: E402

LOG = ROOT / "tests/reference/round55c/feel63-A216-fall-landing.log"
HEADER = (ROOT / "src/motion_math.h").read_text()
LANDED = "11:24:25.224"   # the first frame after the root's 1.109 m drop at 11:24:25.191


def constant(name):
    return float(re.search(rf"#define {name} ([-\d.]+)", HEADER)[1])


CAP = constant("TFP_LANDING_DIP_CAP_M")
SHARE = constant("TFP_LANDING_DIP_CAMERA")
OMEGA = constant("TFP_LANDING_DIP_OMEGA")


def camera_dip(seconds, depth=CAP * SHARE):
    """The camera's dip `seconds` after a landing, the model's curve (three equal lags, from rest): deepest (depth)
    after 2/omega."""
    if seconds < 0:
        return 0.0
    u = OMEGA * seconds
    return -depth * (math.e ** 2 / 4) * u * u * math.exp(-u)


def ms(stamp):
    h, m, s = stamp.split(":")
    return (int(h) * 60 + int(m)) * 60000 + float(s) * 1000


def with_dip(lines, labelled=True, curve=camera_dip, claim=None):
    """The Trace lines from LANDED on with curve(t) added to the eye shown's height, and dip= written where labelled
    (claim: what the label says instead of the curve's own value)."""
    out, start = [], ms(LANDED)
    for line in lines:
        if " Trace: " in line and line[:12] >= LANDED:
            dz = curve((ms(line[:12]) - start) / 1000)
            m = re.search(r"eye_world=\((\S+) (\S+) (\S+)\)", line)
            line = line.replace(m[0], f"eye_world=({m[1]} {m[2]} {float(m[3]) + dz:.5f})")
            if labelled:
                said = dz if claim is None else claim
                line = f"{line} dip={said:.5f}"
        out.append(line)
    return out


def summary(j):
    return (j["pass"], round(j["largest_jump_m"], 6),
            [(p["at"], p["whose"], round(p["beyond"], 6)) for p in j["pops"]])


class Constants(unittest.TestCase):
    def test_the_trace_reader_takes_off_no_more_than_the_model_can_make(self):
        self.assertAlmostEqual(trace.DIP_MOST_M, CAP * SHARE, places=9)
        self.assertLess(trace.DIP_MOST_M, matrix.POP_M)

    def test_the_curve_is_the_models(self):
        # deepest after 2/omega at the depth, back under a millimetre within 0.7 s
        self.assertAlmostEqual(camera_dip(2 / OMEGA), -CAP * SHARE, places=9)
        self.assertLess(abs(camera_dip(0.7)), 0.001)


class Labelled(unittest.TestCase):
    def setUp(self):
        self.lines = LOG.read_text().splitlines()

    def test_the_dip_is_read_and_taken_off_the_eye(self):
        rows = trace.frames(with_dip(self.lines))
        plain = {r["tick"]: r for r in trace.frames(self.lines)}
        dipped = [r for r in rows if r["dip"]]
        self.assertGreaterEqual(len(dipped), 4)
        for r in dipped:
            self.assertAlmostEqual(r["eye"][2], plain[r["tick"]]["eye"][2], places=4)

    def test_the_fall_landing_is_judged_as_without_it(self):
        base = matrix.judge(self.lines)
        dipped = matrix.judge(with_dip(self.lines))
        self.assertEqual(summary(dipped), summary(base))
        self.assertTrue(dipped["pass"])
        p = [p for p in dipped["pops"] if p["at"] == "11:24:25.257"][0]
        self.assertEqual(p["whose"], "body")
        self.assertAlmostEqual(p["fall"], -1.109, places=3)

    def test_unlabelled_it_is_seen(self):
        base = matrix.judge(self.lines)
        self.assertNotEqual(summary(matrix.judge(with_dip(self.lines, labelled=False))), summary(base))

    def test_a_snap_labelled_as_a_dip_still_fails(self):
        def snap(seconds):
            return -0.20 if seconds >= 0 else 0.0
        j = matrix.judge(with_dip(self.lines, curve=snap, claim=-0.20))
        self.assertFalse(j["pass"])
        self.assertGreater(j["largest_jump_m"], matrix.POP_M)
        rows = [r for r in trace.frames(with_dip(self.lines, curve=snap, claim=-0.20)) if r["dip"]]
        self.assertTrue(rows and all(abs(r["dip"]) <= trace.DIP_MOST_M + 1e-12 for r in rows))

    def test_a_dip_upwards_is_no_dip(self):
        rows = [r for r in trace.frames(with_dip(self.lines, curve=lambda t: 0.01 if t >= 0 else 0.0)) if r["dip"]]
        self.assertEqual(rows, [])


if __name__ == "__main__":
    unittest.main()
