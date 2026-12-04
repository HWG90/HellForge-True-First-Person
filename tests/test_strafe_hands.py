from math import cos, radians, sin
from pathlib import Path
from types import SimpleNamespace
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/harness"))
from strafe_hands import wrist_rotation


def yaw(angle):
    c, s = cos(radians(angle)), sin(radians(angle))
    return (c, s, 0, -s, c, 0, 0, 0, 1)


class WristRotationTest(unittest.TestCase):
    def setUp(self):
        self.draws = [SimpleNamespace(frame=i) for i in (29, 30, 31)]

    def test_uses_observed_pose_and_reports_largest_step(self):
        poses = {29: [yaw(179)], 30: [yaw(-179), yaw(91), yaw(-179)], 31: [yaw(-179.9)]}
        result = wrist_rotation(poses, self.draws)
        self.assertEqual(result, dict(peak_step_deg=2, peak_draw=30, net_deg=1.1))

    def test_missing_and_reflected_orientation_are_rejected(self):
        poses = {d.frame: [yaw(0)] for d in self.draws}
        poses[30] = [(1, 0, 0, 0, 1, 0, 0, 0, -1)]
        with self.assertRaisesRegex(ValueError, "invalid wrist orientation on draw 30"):
            wrist_rotation(poses, self.draws)
        del poses[30]
        with self.assertRaisesRegex(ValueError, "missing wrist orientation on draw 30"):
            wrist_rotation(poses, self.draws)


if __name__ == "__main__":
    unittest.main()
