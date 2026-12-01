"""Merge of round 81 (the early refill of the workers' skin messages, the reach at the preparation by default with Animated arms
off) and round 82 (the private arms behind private_arms.txt, off by default): the wiring the pure test cannot see
(src/private_arms.h tfp_private_arms_skin_plan is tested in C, tests/private_arms_test.c). The feel build's skin block takes its
meshes, the early refill and the late patch from the plan; round 81's default block is untouched; the render hook poses the
private arms after the drive and before the palette publish. The planted skin carry can publish without writing rig
joints. Neither refill at the write runs on count-only meshes."""
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / "src"


class MergeWiring(unittest.TestCase):
    def test_feel_skin_block_follows_the_plan(self):
        view = (SRC / "mod_view.c").read_text()
        block = view[view.index("{ /* round 74 (feel build, a test): the reach's meshes for the skin messages"):]
        block = block[:block.index("static uint64_t next_skin;")]
        self.assertIn("tfp_private_arms_skin_plan(skin_try || skin_default, early_now, pa.spawned, pa.shown, private_worlds != 0)", block)
        self.assertIn("const bool early_now = early_lever >= 0 ? early_lever == 1 : skin_default;", block)
        self.assertIn("tfp_render_slot_set_skin_patch(plan.patch)", block)
        self.assertIn("tfp_render_slot_set_skin_early(plan.early)", block)
        self.assertLess(block.index("tfp_render_slot_set_skin_early(plan.early)"), block.index("tfp_render_slot_set_skin_meshes(worlds, n)"))
        # round 81's default block (every build) is as the branch had it
        self.assertIn("skin_default && tfp_render_slot_skin_hooked() ? tfp_arm_drive_skin_worlds(worlds, 8) : 0", view)
        # the private arms stay behind private_arms.txt, feel build only
        tick = view[view.index("static void private_arms_tick("):]
        self.assertIn('"private_arms.txt"', tick[:tick.index("\n}\n")])
        self.assertLess(view.rindex("#ifdef TFP_FEEL", 0, view.index("static void private_arms_tick(")), view.index("static void private_arms_tick("))

    def test_render_hook_order(self):
        slot = (SRC / "render_slot.c").read_text()
        render = slot[slot.index("static bool ops_render("):]
        render = render[:render.index("\n}\n")]
        drive = render.index("tfp_arm_drive_render(world, true)")
        carry = render.index("tfp_arm_drive_skin_pose()")
        private = render.index("tfp_arm_drive_private_frame(world)")
        publish = render.index("if (after || carry) early_publish(carry)")
        self.assertLess(render.index("early_take_game()"), drive)
        self.assertLess(drive, carry)
        self.assertLess(carry, private)
        self.assertLess(private, publish)
        self.assertLess(publish, render.index("return after || carry"))

    def test_count_only_meshes_never_refilled(self):
        slot = (SRC / "render_slot.c").read_text()
        patch = slot[slot.index("static void skin_patch_frame(void) {"):]
        patch = patch[:patch.index("\n}\n")]
        self.assertIn("!skin_late", patch)
        self.assertIn("skin_patch_on", patch)
        keep = slot[slot.index("static void skin_keep_frame(void) {"):]
        keep = keep[:keep.index("\n}\n")]
        self.assertIn("skin_patch_on", keep)
        self.assertLess(keep.index("skin_kept[i].worlds = 0"), keep.index("skin_patch_on"))


if __name__ == "__main__":
    unittest.main()
