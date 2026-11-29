"""Round 62 check: the judge of the eye shown past the head (tools/harness/trace.py past_head, matrix.judge); never a game.

Round 62 let THE CATCH run in a Bodycam dive where the damping was at its limit. Where the head then stopped dead (a
dive's landing) the catch took the damping's speed over and its step bound kept the eye going: 0.32 m below the
stopped head for 7 frames at 60 frames a second (a prone head is 0.3 to 0.4 m off the ground: the floor). No judge saw
it: each frame's step changed by under the soak's 0.06 m, and the float (300 ms) missed a 120 ms excursion. The
scene is the check's own (tests/reference/round62-past-head.json, written from its fz4.c through the damping and THE
CATCH of main, of the branch at 7fb755c and of the fix): the head 2 m/s against a still root for 400 ms, then 0.5 m
down at 7.5 m/s and a dead stop, 60 frames a second. The second check found what the first judge could not see: the eye
0.095 m to the side past the stopped head (a small part of the head's whole way, down and aside) and an overshoot at
20 to 30 frames a second (three frames, where that judge asked for more than three inside its 150 ms). The made-up
scenes below are those two, and the two kinds of the logged eye that a judge on every axis must not take for one (a
head still moving, 67-A 11:24:06.662; a head drifting back after its stop, Stable 50-A 23:12:38.921).
"""
import json
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import matrix  # noqa: E402
import trace  # noqa: E402

SCENE = json.loads((ROOT / "tests/reference/round62-past-head.json").read_text())["rows"]
ROOT_AT = (10.0, 20.0, 3.0)


def aside():
    """A lag left from a head that went up and forward 0.1 m in 100 ms and then turned aside at 1.2 m/s, through a
    first-order damping (180 ms, held to 0.10 m): ahead of the head the way it has gone over the span, but no further
    along than the head went (the damping, Stable soak 50-A 23:06:04.334)."""
    out, eye = [], None
    for i in range(40):
        ms = i * 1000 / 30
        u, side = min(ms / 100, 1.0), max(0.0, (ms - 100) / 1000 * 1.2)
        head = [0.1 * u - 0.03 * min(side / 0.2, 1), -side, 1.5 + 0.1 * u - 0.03 * min(side / 0.2, 1)]
        if eye is None:
            eye = list(head)
        keep = math.exp(-(1000 / 30) / 180)
        eye = [h + (e - h) * keep for e, h in zip(eye, head)]
        far = math.dist(eye, head)
        if far > 0.10:
            eye = [h + (e - h) * 0.10 / far for e, h in zip(eye, head)]
        out.append([ms, [0.0, 0.0, 0.0], head, list(eye)])
    return out


def made(fps, drop_ms, head_at, eye_at, ms_long=900):
    """A made-up scene at `fps`: head_at(ms) and eye_at(ms, head) against a still root, [ms, root, head, eye]."""
    out = []
    for i in range(int(ms_long * fps / 1000)):
        ms = i * 1000 / fps
        head = head_at(ms)
        out.append([ms, [0.0, 0.0, 0.0], head, eye_at(ms, head)])
    return out


def ease(ms, start, long):
    return min(max((ms - start) / long, 0.0), 1.0)


def sideways():
    """The head still, then 0.5 m down and 0.15 m aside in 67 ms (7.5 m/s down) and a dead stop, 60 frames a second;
    the eye a frame behind all the way down, and after the stop on the head's height but 0.095 m further aside than the
    head for 100 ms (the second check's figure), then back. Along the head's whole way that is 0.027 m."""
    drop, long = 400.0, 500 / 7.5
    def head(ms):
        u = ease(ms, drop, long)
        return [0.0, 0.15 * u, 1.5 - 0.5 * u]
    def eye(ms, at):
        if ms < drop + long:
            return head(ms - 1000 / 60)
        over = 0.095 * (1.0 - ease(ms, drop + long + 100, 100))
        return [at[0], at[1] + over, at[2]]
    return made(60, drop, head, eye)


def slow_landing():
    """At 20 frames a second: the head 2 m/s forward for 400 ms, then 0.5 m down at 7.5 m/s and a dead stop (at the
    bottom at 500 ms); the eye a frame behind, then, from the first frame the head is still (as THE CATCH's trigger
    fires the frame after the stop), 0.20 m below it for three frames (150 ms), 0.10 m for one and back."""
    drop, long = 400.0, 500 / 7.5
    def head(ms):
        return [2.0 * min(ms, drop) / 1000, 0.0, 1.5 - 0.5 * ease(ms, drop, long)]
    def eye(ms, at):
        stop = drop + 150   # the first frame at 20 frames a second with the head still at the bottom
        if ms < stop:
            return head(ms - 50)
        n = round((ms - stop) / 50)
        below = 0.20 if n < 3 else 0.10 if n == 3 else 0.0
        return [at[0], at[1], at[2] - below]
    return made(20, drop, head, eye)


def still_moving():
    """67-A 11:24:06.662's kind (the logged eye): the head's rig jumps 0.25 m aside and goes on at 1.5 m/s, the eye 0.2 m
    on the far side of it for 300 ms: a head never stopped is not read."""
    def head(ms):
        return [0.0, 0.25 * ease(ms, 300, 34) + 1.5 * max(ms - 334, 0) / 1000, 1.5]
    def eye(ms, at):
        return [at[0], at[1] + (0.2 if 334 <= ms < 634 else 0.0), at[2]]
    return made(30, 300, head, eye)


def drifting_back():
    """Stable 50-A 23:12:38.921's kind (the logged eye): the head 0.2 m aside in 100 ms and a stop, the eye 0.1 m behind
    it; then the head drifts back at 0.5 m/s and the eye, still easing on, ends 0.06 m past it, but never past the stop."""
    def head(ms):
        return [0.0, 0.2 * ease(ms, 200, 100) - 0.5 * max(ms - 300, 0) / 1000, 1.5]
    def eye(ms, at):
        if ms < 300:
            return [at[0], at[1] - 0.1 * ease(ms, 200, 100), at[2]]
        stop_y = 0.2
        return [at[0], min(stop_y - 0.005, at[1] + 0.06 * ease(ms, 300, 200)), at[2]]
    return made(30, 200, head, eye)


MADE = {"aside": aside, "sideways": sideways, "slow_landing": slow_landing, "still_moving": still_moving, "drifting_back": drifting_back}


def rows(kind, carried=0.0):
    """Rows as trace.frames() gives them: the recorded scene (`kind` "main", "7fb755c", "fixed") or a made-up one."""
    out = []
    for ms, root, head, eye in (MADE[kind]() if kind in MADE else SCENE[kind]):
        at_root = [r + a for r, a in zip(root, ROOT_AT)]
        world_eye = [e + r for e, r in zip(eye, at_root)]
        world_head = [h + r for h, r in zip(head, at_root)]
        out.append({"tick": 1000.0 + ms, "at": f"12:00:{1 + ms / 1000:06.3f}", "kind": 4, "eye": world_eye, "wanted": world_eye,
                    "damp": [e - h for e, h in zip(world_eye, world_head)], "root": at_root, "carried": carried})
    return out


def lines(kind):
    """The same as the mod's Trace lines (0.6.0-feel.65's fields that the judge reads)."""
    out = []
    for i, r in enumerate(rows(kind)):
        def v(x):
            return " ".join(f"{c:.5f}" for c in x)
        stamp = r["tick"]
        out.append(f"12:00:{int(stamp // 1000):02d}.{int(stamp % 1000):03d} Trace: t={r['tick'] - 1000:.1f} kind=4 eye_world=({v(r['eye'])}) step=0.0000 "
                   f"wanted=({v(r['wanted'])}) correction=0.0000 source=head root=({v(r['root'])}) looked=0 taken=- quiet=0 tick={r['tick']:.3f} "
                   f"off_foot=0 damped=1 damp=({v(r['damp'])}) view=(0.00000 1.00000 0.00000)")
    return out


class PastHead(unittest.TestCase):
    def test_the_recorded_scene_is_what_it_says(self):
        stop = 400 + 500 / 7.5
        def below(kind):
            return max(h[2] - e[2] for ms, _, h, e in SCENE[kind] if ms >= stop)
        self.assertGreater(below("7fb755c"), 0.30)   # the check's figure: 0.32 m below the stopped head
        self.assertLessEqual(below("main"), 0.0)     # main's damping never goes below it
        self.assertLess(below("fixed"), 0.005)       # f9357d5's fix (NOT PAST THE HEAD; dropped), as recorded

    def test_the_eye_carried_past_a_stopped_head_is_flagged(self):
        found = trace.past_head(rows("7fb755c"))
        self.assertEqual(len(found), 1, found)
        self.assertGreater(found[0]["frames"], trace.PAST_FRAMES)
        self.assertGreater(found[0]["most"], 0.25)

    def test_main_and_the_fix_are_not(self):
        self.assertEqual(trace.past_head(rows("main")), [])
        self.assertEqual(trace.past_head(rows("fixed")), [])

    def test_a_lag_left_from_a_head_that_turned_aside_is_not(self):
        found = rows("aside")
        self.assertTrue(any(sum((e - t) * (e - t) for e, t in zip(r["eye"], trace.raw_target(r))) ** 0.5 > trace.PAST_M for r in found))
        self.assertEqual(trace.past_head(found), [])

    def test_a_pass_to_the_side_of_the_stopped_head_is_flagged(self):
        found = trace.past_head(rows("sideways"))
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["axis"], "y")
        self.assertAlmostEqual(found[0]["most"], 0.095, places=3)
        # along the head's whole way it is a small part of that: what the first judge measured
        self.assertLess(0.095 * 0.15 / math.hypot(0.15, 0.5), trace.PAST_M)

    def test_an_overshoot_at_20_frames_a_second_is_flagged(self):
        found = trace.past_head(rows("slow_landing"))
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["frames"], 4)              # 0.20 m for three, 0.10 m for one
        self.assertGreater(found[0]["most"], 0.19)
        self.assertGreaterEqual(found[0]["ms"], trace.PAST_RUN_MS)
        # one 20 frames a second frame alone is no fault (it is 50 ms, but one frame)
        one = [r for r in rows("slow_landing") if r["tick"] - 1000 < 600 or r["tick"] - 1000 > 730]
        self.assertTrue(trace.past_runs(one))
        self.assertEqual(trace.past_head(one), [])

    def test_a_head_still_moving_is_not_read(self):
        found = rows("still_moving")
        self.assertTrue(any(r["eye"][1] - trace.raw_target(r)[1] > 0.15 for r in found))
        self.assertEqual(trace.past_runs(found), [])

    def test_a_head_drifting_back_after_its_stop_is_not_read_past_the_stop(self):
        found = rows("drifting_back")
        self.assertTrue(any(r["eye"][1] - trace.raw_target(r)[1] > trace.PAST_M for r in found))
        self.assertEqual(trace.past_runs(found), [])

    def test_a_carried_correction_is_not_read(self):
        self.assertEqual(trace.past_head(rows("7fb755c", carried=0.2)), [])

    def test_a_few_frames_are_not_a_fault(self):
        found = rows("7fb755c")
        first = trace.past_head(found)[0]
        cut = [r for r in found if not (first["at"] < r["at"] <= first["until"])]   # the run's first frame alone is left of it
        self.assertEqual(trace.past_head(cut), [])

    def test_replay_rows_are_read_by_their_own_names(self):
        replayed = [{"tick": r["tick"], "at": r["at"], "new_eye": r["eye"], "new_carried": 0.0, "wanted": r["wanted"], "damp": r["damp"],
                     "root": r["root"]} for r in rows("7fb755c")]
        self.assertEqual(len(trace.past_head(replayed, eye="new_eye")), 1)

    def test_matrix_fails_the_phase_and_says_why(self):
        bad, good = matrix.judge(lines("7fb755c")), matrix.judge(lines("main"))
        self.assertEqual(good["past_head"], [])
        self.assertEqual(len(bad["past_head"]), 1)
        self.assertGreater(bad["past_head_m"], 0.25)
        self.assertFalse(bad["pass"])
        self.assertTrue(any("past the head" in note for note in bad["notes"]), bad["notes"])
        # what tells the two apart is this judge alone: the step judge and the float pass both
        self.assertLess(bad["largest_jump_m"], matrix.POP_M + 0.01)
        self.assertLessEqual(bad["largest_float_m"], trace.FLOAT_M)
        self.assertFalse(any("past the head" in note for note in good["notes"]))
        # with this judge left out the two phases get the same verdict: it is what fails the branch's
        held = trace.past_head
        try:
            trace.past_head = lambda rows, **_: []
            self.assertEqual(matrix.judge(lines("7fb755c"))["pass"], good["pass"])
        finally:
            trace.past_head = held

    def test_a_toggle_phase_notes_it_without_failing_on_it(self):
        j = matrix.judge(lines("7fb755c"), toggles=True)
        self.assertTrue(any("not counted" in note for note in j["notes"] if "past the head" in note))


if __name__ == "__main__":
    unittest.main()
