"""Round 81's check: the wiring the pure tests cannot see (src/write_point.h and src/hook_cost.h are tested in C). The tick
keeps the slots and the skin hook to the live want of Animated arms (tfp_write_point_sync / _live), the skin hook's detour
times itself on every call, and the Cost line carries the hook's cost and the frame times."""
import re
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / "src"


class Wiring(unittest.TestCase):
    def test_tick_follows_animated_arms(self):
        view = (SRC / "mod_view.c").read_text()
        tick = view[view.index("static void arms_tick(void) {"):]
        block = tick[tick.index("if (!arm_points) {"):]
        block = block[:block.index("} else reach_now = visible_hand_on;")]
        self.assertIn("tfp_write_point_want_animated(animated, arms_draw, visible_hand_on, false, prepare_animated)", block)
        self.assertIn("tfp_write_point_sync(", block)
        self.assertIn("tfp_render_slot_sync(want.slots, want.skin)", block)
        self.assertIn("tfp_write_point_live(", block)
        self.assertIn("tfp_render_slot_set_skin_early(early_lever >= 0 ? early_lever == 1 : live.early)", block)
        self.assertIn("tfp_arm_drive_set_reach_quiet(quiet_lever >= 0 ? quiet_lever == 1 : live.early)", block)
        self.assertIn("tfp_arm_drive_set_visible_hand(reach_now)", view)
        # The startup path supplies meshes when the selected mode enables the early refill.
        self.assertIn("skin_default && tfp_render_slot_skin_hooked() ? tfp_arm_drive_skin_worlds(worlds, 8) : 0", view)

    def test_detour_times_every_call(self):
        slot = (SRC / "render_slot.c").read_text()
        detour = slot[slot.index("static void skin_detour("):]
        detour = detour[:detour.index("\n}\n")]
        self.assertEqual(len(re.findall(r"__rdtsc\(\)", detour)), 3)
        self.assertIn("tfp_hook_cost_add(slot, t1 - t0, t2 - t1)", detour)
        self.assertLess(detour.index("skin_original"), detour.index("skin_after_copy(queue"))

    def test_cost_line(self):
        view = (SRC / "mod_view.c").read_text()
        cost = view[view.index('say("Cost: tick'):]
        cost = cost[:cost.index(");\n")]
        self.assertIn("the reach kept past %llu; %s; %s", cost)
        self.assertIn("hook_line, frame_line", cost)


if __name__ == "__main__":
    unittest.main()
