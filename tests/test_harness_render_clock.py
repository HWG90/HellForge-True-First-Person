"""Check that the renderer interval belongs to the poses being compared."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/harness"))
from render_clock import primary_stamps, submitted_interval


class SubmittedClockTest(unittest.TestCase):
    def test_consecutive_palettes_use_the_draws_that_submitted_them(self):
        stamps = primary_stamps([
            "render-clock 100.000 40 1000",
            "render-clock 100.009 41 1009",
            "render-clock 100.016 42 1016",
            "render-clock 100.026 43 1026",
            "contact 100.027 43 0",
        ])
        self.assertAlmostEqual(submitted_interval(stamps, 42, 43, 1000), .007)
        self.assertIsNone(submitted_interval(stamps, 42, 44, 1000))

    def test_ambiguous_or_repeated_stamps_do_not_produce_an_interval(self):
        stamps = primary_stamps([
            "render-clock 100.000 40 1000",
            "render-clock 100.009 41 1009",
            "render-clock 100.010 41 1010",
            "render-clock 100.016 42 1016",
            "render-clock 100.017 42 1016",
            "render-clock 100.026 42 1026",
            "render-clock 100.027 43 1016",
        ])
        self.assertEqual(stamps, {40: 1000, 42: 1016, 43: 1016})
        self.assertIsNone(submitted_interval(stamps, 42, 43, 1000))
        self.assertIsNone(submitted_interval(stamps, 43, 44, 1000))
