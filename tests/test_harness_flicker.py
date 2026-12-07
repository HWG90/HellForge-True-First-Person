"""Round 72: tools/harness/flicker.py, the grip flicker's counter; never a game (synthetic boxes, fake capture)."""
import io
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import flicker  # noqa: E402

RNG = np.random.default_rng(72)
HELD = RNG.random((40, 30))          # the reach drawn: one picture in the box
GAME = RNG.random((40, 30))          # the game's own arm: another


def seen(base, light=1.0, shift=0.0, noise=0.05):
    return flicker.normalised(base * light + shift + RNG.normal(0, noise, base.shape))


class Classify(unittest.TestCase):
    def test_counts_the_game_arm_under_a_change_of_light(self):
        truth = [i % 7 == 3 for i in range(250)]
        rows = [seen(GAME if t else HELD, light=0.5 + i / 250, shift=i / 500) for i, t in enumerate(truth)]
        labels, margins = flicker.classify(rows, seen(HELD), seen(GAME))
        self.assertEqual(list(labels), [int(t) for t in truth])
        self.assertTrue(all((m > 0) == t for m, t in zip(margins, truth)))

    def test_a_window_without_the_game_arm_counts_none(self):
        labels, _ = flicker.classify([seen(HELD) for _ in range(100)], seen(HELD), seen(GAME))
        self.assertEqual(labels.sum(), 0)

    def test_templates_need_not_come_from_the_same_scene(self):
        rows = [seen(GAME if i < 30 else HELD) for i in range(100)]
        labels, _ = flicker.classify(rows, seen(HELD * 0.6 + RNG.random((40, 30)) * 0.4), seen(GAME * 0.6 + RNG.random((40, 30)) * 0.4))
        self.assertEqual(labels.sum(), 30)


class Burst(unittest.TestCase):
    def run_burst(self, focus, sizes, n):
        sleeps, made = [], []
        with tempfile.TemporaryDirectory() as tmp:
            def shot(path):
                Path(path).write_bytes(b"x" * 2000); made.append(Path(path)); return Path(path)
            size = iter(sizes)
            with redirect_stdout(io.StringIO()) as out:
                kept = flicker.burst(tmp, n, has_focus=lambda: next(focus), shot=shot, size_of=lambda p: next(size),
                                     sleep=sleeps.append, wait_s=3)
            left = sorted(p.name for p in Path(tmp).glob("f*.png"))
            stamps = (Path(tmp) / "stamps.txt").read_text()
        return kept, left, stamps, sleeps, out.getvalue()

    def test_a_refused_capture_is_skipped(self):
        with tempfile.TemporaryDirectory() as tmp:
            calls = []

            def shot(path):
                calls.append(path)
                if len(calls) == 2:
                    raise RuntimeError("the active window is 'com.anthropic.Claude', not the game")
                Path(path).write_bytes(b"x"); return Path(path)
            with redirect_stdout(io.StringIO()) as out:
                kept = flicker.burst(tmp, 3, has_focus=lambda: True, shot=shot, size_of=lambda p: flicker.GAME_SIZE,
                                     sleep=lambda s: None, wait_s=3)
            left = sorted(p.name for p in Path(tmp).glob("f*.png"))
        self.assertEqual((kept, left), (2, ["f0000.png", "f0002.png"]))
        self.assertIn("capture 1 refused", out.getvalue())

    def test_another_window_is_deleted_unread(self):
        kept, left, stamps, _, out = self.run_burst(iter([True] * 3), [flicker.GAME_SIZE, (2560, 1394), flicker.GAME_SIZE], 3)
        self.assertEqual((kept, left), (2, ["f0000.png", "f0002.png"]))
        self.assertEqual([line.split()[0] for line in stamps.splitlines()], ["0", "2"])
        self.assertIn("not the game window", out)

    def test_waits_for_the_focus_and_never_captures_without_it(self):
        kept, left, _, sleeps, _ = self.run_burst(iter([True, False, False, True]), [flicker.GAME_SIZE] * 2, 2)
        self.assertEqual((kept, len(sleeps)), (2, 2))

    def test_stops_when_the_focus_does_not_come_back(self):
        kept, left, _, sleeps, out = self.run_burst(iter([True] + [False] * 10), [flicker.GAME_SIZE] * 5, 5)
        self.assertEqual((kept, left), (1, ["f0000.png"]))
        self.assertIn("stopped at 1", out)
        self.assertEqual(len(sleeps), 3)


if __name__ == "__main__":
    unittest.main()
