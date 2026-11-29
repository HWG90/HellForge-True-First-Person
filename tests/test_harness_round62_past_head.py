"""Round 62 check: the judge of the eye shown past the head (tools/harness/trace.py past_head, matrix.judge); never a game.

Round 62 let THE CATCH run in a Bodycam dive where the damping was at its limit. Where the head then stopped dead (a
dive's landing) the catch took the damping's speed over and its step bound kept the eye going: 0.32 m below the
stopped head for 7 frames at 60 frames a second (a prone head is 0.3 to 0.4 m off the ground: the floor). No judge saw
it: each frame's step changed by under the soak's 0.06 m, and the float (300 ms) missed a 120 ms excursion. The
scene is the check's own (tests/reference/round62-past-head.json, written from its fz4.c through the damping and THE
CATCH of main, of the branch at 7fb755c and of the fix): the head 2 m/s against a still root for 400 ms, then 0.5 m
down at 7.5 m/s and a dead stop, 60 frames a second.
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


def rows(kind, carried=0.0):
    """Rows as trace.frames() gives them: the recorded scene (`kind` "main", "7fb755c", "fixed") or aside()."""
    out = []
    for ms, root, head, eye in (aside() if kind == "aside" else SCENE[kind]):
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
        self.assertLess(below("fixed"), 0.005)       # round 62's fix (NOT PAST THE HEAD)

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
