import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "harness"))
from reload_contact import Draw, measure


def capture(gaps):
    def draw(i, reloading=False, gap=0):
        return Draw(i, i / 30, reloading, (gap / 1000, 0, 0))
    return ([draw(i) for i in range(7)] + [draw(7, True), draw(20, True)]
            + [draw(21+i, gap=gap) for i, gap in enumerate(gaps)])


class SubmittedContact(unittest.TestCase):
    def score(self, draws):
        return measure(draws, 0.2, 0.3, 0.6)

    def test_brief_release_after_touch(self):
        result = self.score(capture([3, .2, .1, 1] + [.1]*13))
        self.assertEqual((result["draws_to_contact"], result["ms_to_contact"]), (5, 167))

    def test_reject_missing_render_draw(self):
        draws = capture([1]*3 + [.1]*14)
        with self.assertRaisesRegex(ValueError, "missing submitted draw"):
            self.score([d for d in draws if d.frame != 25])

    def test_two_final_draws_do_not_prove_contact(self):
        result = self.score(capture([5]*15 + [.1]*2))
        self.assertIsNone(result["draws_to_contact"])

    def test_seating_step_uses_draw_interval_and_three_dimensional_travel(self):
        draws = capture([5] + [0]*16)
        draws[9] = Draw(21, .705, False, (.003, -.004, 0))
        draws[10] = Draw(22, .725, False, (0, 0, 0))
        result = self.score(draws)
        self.assertEqual((result["seat_step_mm"], result["seat_speed_mps"]), (5, .25))

    def test_repeated_submission_timestamp(self):
        draws = capture([0]*17)
        draws[9] = Draw(21, draws[8].time, False, (0, 0, 0))
        with self.assertRaisesRegex(ValueError, "timestamps must increase"):
            self.score(draws)

    def test_short_capture(self):
        with self.assertRaisesRegex(ValueError, "ended before"):
            self.score(capture([.1]*6))


class MovingReturn(unittest.TestCase):
    def check(self, coordinates, camera, released=3):
        from moving_reload_contact import movement
        return movement(list(enumerate(coordinates)), released, 1, 2, camera)["moving_through_return"]

    def test_strafe_through_contact(self):
        self.assertTrue(self.check([(0,0),(0,-1),(0,-2),(0,-3)], [(0,-1),(0,-1.4),(0,-2)]))

    def test_actor_reverses_during_contact(self):
        self.assertFalse(self.check([(0,0),(2,0),(1,0),(4,0)], [(1,0),(1.2,0)]))

    def test_camera_stops_or_input_ends_before_contact(self):
        poses = [(0,0),(1,0),(2,0),(3,0)]
        self.assertFalse(self.check(poses, [(1,0),(1,0),(2,0)]))
        self.assertFalse(self.check(poses, [(1,0),(2,0)], released=1.5))
