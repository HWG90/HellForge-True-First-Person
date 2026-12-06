from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/harness"))
from casing_port import compare, first_motion, settled_samples


class CasingPort(unittest.TestCase):
    shot = {"emit_at": 1., "event_to_draw_ms": 3., "event_frame": 80, "birth": [.067, 0, 0]}

    def samples(self):
        return list(settled_samples([
            "phase .990 80 1 2 0 0 0 0 0 0",
            "phase 1.002 81 1 2 .067 0 0 0 0 0",       # Pending palette
            "phase 1.003 81 1 3 .202 0 0 .202 0 0",    # Other receiver
            "phase 1.003 81 1 2 .067 0 0 .067 0 0",
            "phase 1.018 81 1 2 .134 0 0 .134 0 0",    # Following pose, same counter
        ], 1, 2))

    def test_first_draw_uses_time_and_counter(self):
        metric = compare(self.samples(), self.shot)
        self.assertEqual((metric["current_port_mm"], metric["prior_port_mm"]), (0., 67.))

    def test_missing_birth_sample(self):
        with self.assertRaisesRegex(ValueError, "Missing"):
            compare([s for s in self.samples() if s.time != 1.003], self.shot)

    def test_short_interval_keeps_verified_current_port(self):
        prior, *draws = self.samples()
        metric = compare([prior._replace(time=.9965), *draws], self.shot)
        self.assertEqual(metric["current_port_mm"], 0.)
        self.assertIsNone(metric["prior_port_mm"])

    def test_ambiguous_birth_sample(self):
        samples = self.samples()
        with self.assertRaisesRegex(ValueError, "Conflicting"):
            compare(samples + [samples[-1]._replace(time=1.004)], self.shot)


    def test_reallocated_particle_storage_ends_same_count_track(self):
        def row(ns, allocation, x, submitted):
            data = struct.pack("<4f", x, 0, 0, 1).hex()
            return [ns, [], [[1, 0, allocation, data]], [0, data] if submitted else None]

        rows = [
            row(1_003_000_000, "old", .067, True),
            row(1_020_000_000, "new", .180, False),
            row(1_030_000_000, "new", .200, True),
        ]
        result = first_motion(rows, dict(self.shot, slot=0))
        self.assertIsNone(result["first_outside_1mm_ms"])
        self.assertEqual(result["last_within_1mm_ms"], 0.)

    def test_travel_brackets_observer_gap(self):
        def row(ms, x, count=1):
            return [1_003_000_000 + ms * 1_000_000, [], [[count]],
                    [0, struct.pack("<4f", x, 0, 0, 1).hex()] if x is not None else None]
        shot = dict(self.shot, slot=0)
        rows = [row(0, .067), row(7, .0672), row(18, None), row(42, .089)]
        result = first_motion(rows, shot)
        self.assertEqual((result["last_within_1mm_ms"], result["first_outside_1mm_ms"]), (7, 42))
        rows.insert(3, row(20, None, 0))
        self.assertIsNone(first_motion(rows, shot)["first_outside_1mm_ms"])


if __name__ == "__main__":
    unittest.main()
