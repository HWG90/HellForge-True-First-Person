"""Round 76: the soak's summary of the Head: lines (tools/harness/trace.py head_summary); never a game."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/harness"))
import trace  # noqa: E402

HEAD = ("{t} Head: kind=4 {phase}: owns head 5, torso 11, shoulders 12, hidden_backpack 0 (29 rows; was head 5, torso 11, "
        "shoulders 12, hidden_backpack 0); found drawn 0 new, {again} again (5 of the head), 0 still; switched off {again}, "
        "left drawn {left}, gave back 0; so far drawn again on {ticks} ticks ({meshes} meshes), view on without hiding on "
        "{off} ticks; veil: {leaves} leaves, {frames} frames, eye moved clear on 3, left behind the head on {behind}, largest "
        "move 0.139 m, opens at the first head-camera frame{tail}")


def line(t, phase="active", again=26, left=0, ticks=1, meshes=26, off=0, leaves=1, frames=2, behind=0, tail=""):
    return HEAD.format(t=t, phase=phase, again=again, left=left, ticks=ticks, meshes=meshes, off=off, leaves=leaves,
                       frames=frames, behind=behind, tail=tail)


class HeadSummary(unittest.TestCase):
    def test_a_clean_log(self):
        lines = [line("00:07:30.100"), "00:07:30.200 State: left the native view: x",
                 line("00:07:33.100", ticks=2, meshes=52, leaves=2, frames=4)]
        s = trace.head_summary(lines)
        self.assertEqual(s["lines"], 2)
        self.assertEqual((s["again_ticks"], s["off_ticks"], s["left_on"], s["let_go"], s["held_ticks"], s["behind"]), (2, 0, 0, [], 0, 0))
        self.assertFalse(s["bad"])
        self.assertIn("head hidden again within a tick at 2 re-shows", trace.head_text(s))

    def test_hiding_let_go_and_left_drawn_and_kept_by_the_held_eye(self):
        lines = [line("00:07:30.100"),
                 line("00:07:31.000", phase="idle", again=0, off=22),
                 line("00:07:31.400", ticks=2, meshes=52, off=22, tail="; hiding was let go for 367 ms with the view on"),
                 line("00:07:32.000", ticks=2, meshes=52, off=22, left=3),
                 line("00:07:33.000", ticks=3, meshes=78, off=22, behind=2,
                      tail="; kept through the held eye on 25 ticks (1 stretches)")]
        s = trace.head_summary(lines)
        self.assertEqual(s["off_ticks"], 22)
        self.assertEqual(s["let_go"], [367.0])
        self.assertEqual(s["left_on"], 3)
        self.assertEqual((s["held_ticks"], s["held_stretches"]), (25, 1))
        self.assertEqual(s["behind"], 2)
        self.assertTrue(s["bad"])
        text = trace.head_text(s)
        self.assertIn("view on without hiding on 22 ticks", text)
        self.assertIn("let go 1 times (longest 367 ms)", text)
        self.assertIn("kept through the held eye on 25 ticks (1 stretches)", text)

    def test_a_log_without_head_lines(self):
        s = trace.head_summary(["00:00:01.000 State: something"])
        self.assertEqual(s["lines"], 0)
        self.assertEqual(trace.head_text(s), "Head: no Head: lines (head visibility not bound, or a build before round 13)")


if __name__ == "__main__":
    unittest.main()
