import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "harness"))
from visible_palm_return import visible_runs


class VisiblePalmReturnTest(unittest.TestCase):
    def test_retreat_requires_consecutive_visible_draws(self):
        frames = [1, 2, 3, 4, 5, 7, 8]
        states = ["inside", "outside", "mixed", "inside", "inside", "inside", "inside"]
        distances = [30, 80, 15, 9, 11, 50, 45]
        rows = [dict(frame=f, palm_frame_state=s, observations=3,
                     palm_observations_in_frame={"inside": 3, "mixed": 1, "outside": 0}[s])
                for f, s in zip(frames, states)]
        points = {f: [0, 100 + d, 40, 100, 40] for f, d in zip(frames, distances)}
        runs = visible_runs(rows, points)
        self.assertEqual([(r["first"], r["last"], r["retreat_px"]) for r in runs],
                         [(1, 1, None), (4, 5, 2), (7, 8, 0)])


if __name__ == "__main__":
    unittest.main()
