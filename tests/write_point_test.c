/* The arm drive's write point (src/write_point.h): which call of the frame runs the drive, and that the game's values always
 * go back. A recorder stands in for the drive (tfp_arm_drive_render / _after_draw / _after_render).
 *
 *   write_point_test */
#include "write_point.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* What the drive was asked, in order: R render (with its world), D after the draw, A after render (the put-back). */
static char seq[64];
static uint64_t worlds[16];
static unsigned renders;
static bool answer = true;      /* what render answers: true, values were written and must go back */
static bool owned;              /* the drive holds written values (render true sets it, after_render clears it) */
static bool rec_render(void *user, uint64_t world) {
  (void)user;
  strcat(seq, "R");
  worlds[renders++ % 16] = world;
  if (answer) owned = true;
  return answer;
}
static void rec_after_draw(void *user) { (void)user; strcat(seq, "D"); }
static void rec_after_render(void *user) { (void)user; strcat(seq, "A"), owned = false; }
static const TfpWritePointOps ops = {rec_render, rec_after_draw, rec_after_render, NULL, NULL};
static bool keeping;            /* what keep answers (round 71) */
static bool rec_keep(void *user) { (void)user; return keeping; }
static const TfpWritePointOps keep_ops = {rec_render, rec_after_draw, rec_after_render, NULL, rec_keep};
static void clear(void) { seq[0] = 0, renders = 0, answer = true, owned = false; }

/* One frame as the game calls it: the three earlier points (update_animations, update_scene, the render preparation), then
 * the primary draw (forwarded between begin and end). */
static void frame(TfpWritePoint *w, uint64_t world, bool draw) {
  tfp_write_point_early(w, TFP_WRITE_POINT_ANIM, world, &ops);
  tfp_write_point_early(w, TFP_WRITE_POINT_SCENE, world, &ops);
  tfp_write_point_early(w, TFP_WRITE_POINT_PREPARE, world, &ops);
  if (!draw) return;
  TfpWritePointDraw d = tfp_write_point_draw_begin(w, world, &ops);
  strcat(seq, "|"); /* the original draw */
  tfp_write_point_draw_end(w, &d, &ops);
}

static void test_draw_point(void) {
  TfpWritePoint w;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_DRAW);
  clear();
  frame(&w, 7, true);
  CHECK(!strcmp(seq, "R|DA") && worlds[0] == 7 && !owned); /* as up to round 68: written at the draw, put back after it */
  clear(), answer = false;
  frame(&w, 7, true);
  CHECK(!strcmp(seq, "R|D")); /* nothing written: the probe still reads, nothing to put back */
}

static void test_prepare_point(void) {
  TfpWritePoint w;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  clear();
  frame(&w, 9, true);
  CHECK(!strcmp(seq, "R|DA") && renders == 1 && worlds[0] == 9 && !owned); /* written before the preparation, put back after the draw */
  for (int i = 0; i < 5; i++) frame(&w, 9, true);
  CHECK(!strcmp(seq, "R|DAR|DAR|DAR|DAR|DAR|DA") && renders == 6 && !owned);
  /* Only the chosen point writes. */
  tfp_write_point_reset(&w, TFP_WRITE_POINT_SCENE);
  clear();
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &ops);
  tfp_write_point_early(&w, TFP_WRITE_POINT_ANIM, 9, &ops);
  CHECK(!seq[0]);
  tfp_write_point_early(&w, TFP_WRITE_POINT_SCENE, 9, &ops);
  CHECK(!strcmp(seq, "R"));
}

/* A frame with a write and no primary draw after it (a loading screen, the alternate render branch): the values go back
 * before the next write, never left in the rig. */
static void test_no_draw(void) {
  TfpWritePoint w;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  clear();
  frame(&w, 9, false);
  CHECK(!strcmp(seq, "R") && owned);
  frame(&w, 9, false);
  CHECK(!strcmp(seq, "RAR") && owned);
  frame(&w, 9, true);
  CHECK(!strcmp(seq, "RARAR|DA") && !owned);
  /* A written frame and then a release from the tick (the hook comes out): tfp_write_point_release puts back. */
  clear();
  frame(&w, 9, false);
  CHECK(tfp_write_point_release(&w, &ops) && !strcmp(seq, "RA") && !owned);
  CHECK(!tfp_write_point_release(&w, &ops) && !strcmp(seq, "RA")); /* nothing pending: nothing to do */
}

/* The point changes between frames, with a write pending: put back first, then the new point writes. */
static void test_switch(void) {
  TfpWritePoint w;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  clear();
  frame(&w, 9, false);
  tfp_write_point_set(&w, TFP_WRITE_POINT_DRAW);
  frame(&w, 9, true);
  CHECK(!strcmp(seq, "RAR|DA") && !owned);
  /* draw -> prepare: the next frame writes at the preparation only */
  tfp_write_point_set(&w, TFP_WRITE_POINT_PREPARE);
  clear();
  frame(&w, 9, true);
  CHECK(!strcmp(seq, "R|DA") && renders == 1);
  /* A point outside the range is the draw's. */
  tfp_write_point_set(&w, 99);
  CHECK(w.point == TFP_WRITE_POINT_DRAW);
  CHECK(!strcmp(tfp_write_point_name(TFP_WRITE_POINT_PREPARE), "before the render preparation"));
  CHECK(!strcmp(tfp_write_point_name(TFP_WRITE_POINT_DRAW), "at the primary draw"));
}

/* An earlier point chosen and nothing written this frame (the drive refused or is off): the draw neither writes nor reads. */
static void test_point_without_write(void) {
  TfpWritePoint w;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  clear();
  TfpWritePointDraw d = tfp_write_point_draw_begin(&w, 9, &ops);
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(!seq[0] && !d.acted);
  CHECK(d.missed); /* round 71: a draw the chosen earlier point did not run before: the game's own pose is drawn, counted */
  /* reset drops a stale pending write without calling anything (the tick's release has already put the rig back) */
  frame(&w, 9, false);
  clear();
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  CHECK(!w.acted && !w.after);
  frame(&w, 9, true);
  CHECK(!strcmp(seq, "R|DA"));
}

/* Round 70: the default. With Animated arms off the left hand's reach runs and writes before the render preparation, the point
 * the screen shows; arms_draw.txt puts it back at the draw (round 69's default, where nothing written is seen) and stops the
 * reach unless visible_hand_on.txt asks for it. Animated arms on stays at the draw (round 70's verdict: its copy of the body's
 * arms is not shown). The experiment's lever (arm_points.txt with arm_write_point.txt) overrules them all. */
static void test_default_choice(void) {
  /* round 81: the reach is on by default again, with the early refill: the skin messages' hook goes in with the preparation's
   * slot whenever the reach runs there (the workers' messages are refilled as they are copied, src/skin_patch.h), never the
   * render side's apply probe; visible_hand_off.txt switches the reach off (round 63's Animated arms off), visible_hand_on.txt
   * is no longer needed and still asks for it */
  CHECK(TFP_REACH_ON_BY_DEFAULT);
  CHECK(tfp_write_point_reach_asked(false, false) && tfp_write_point_reach_asked(true, false) && !tfp_write_point_reach_asked(false, true));
  CHECK(tfp_write_point_reach_asked(true, true)); /* both files: the one that asks wins */
  {
    const TfpWritePointWant def = tfp_write_point_want(false, false, tfp_write_point_reach_asked(false, false), false);
    CHECK(def.point == TFP_WRITE_POINT_PREPARE && def.reach && def.slots == 1u << (TFP_WRITE_POINT_PREPARE - 1) && def.skin && def.early && !def.rig);
    /* round 81's check: with Animated arms on (the user's configuration) nothing of round 81 goes in: no skin hook, no early
     * refill, no quiet put-back, no preparation slot (main's default); a live switch to off brings them in (tfp_write_point_sync) */
    const TfpWritePointWant animated = tfp_write_point_want(true, false, true, false);
    CHECK(animated.point == TFP_WRITE_POINT_DRAW && !animated.skin && !animated.early && animated.slots == 0 && !animated.rig);
    const TfpWritePointWant animated_default = tfp_write_point_want(true, false, tfp_write_point_reach_asked(false, false), false);
    CHECK(animated_default.point == TFP_WRITE_POINT_DRAW && !animated_default.skin && !animated_default.early && !animated_default.slots);
    /* the lever reach_try.txt skin_hook=out keeps the hook (and so the early refill) out, the reach as it was */
    const TfpWritePointWant held = tfp_write_point_hold_skin(def);
    CHECK(held.point == TFP_WRITE_POINT_PREPARE && held.reach && held.slots == def.slots && !held.skin && !held.early);
    const TfpWritePointWant off_file = tfp_write_point_want(false, false, tfp_write_point_reach_asked(false, true), false);
    CHECK(off_file.point == TFP_WRITE_POINT_DRAW && !off_file.reach && !off_file.skin && !off_file.early && !off_file.slots);
    const TfpWritePointWant at_draw = tfp_write_point_want(false, true, true, false); /* arms_draw.txt: at the draw, nothing shown, no refill */
    CHECK(!at_draw.skin && !at_draw.early);
    const TfpWritePointWant levers = tfp_write_point_want(false, false, true, true);
    CHECK(levers.skin && !levers.early); /* the lever: reach_try.txt chooses */
  }
  /* round 73: the reach not asked for (round 73's default; round 81: visible_hand_off.txt): Animated arms off is round 63's,
   * the game's IK target alone at the draw, no extra slot */
  const TfpWritePointWant off = tfp_write_point_want(false, false, false, false);
  CHECK(off.point == TFP_WRITE_POINT_DRAW && !off.reach && off.slots == 0);
  const TfpWritePointWant on = tfp_write_point_want(true, false, false, false);
  CHECK(on.point == TFP_WRITE_POINT_DRAW && !on.reach && on.slots == 0);
  /* visible_hand_on.txt: round 70's reach, written before the render preparation with Animated arms off */
  const TfpWritePointWant reach = tfp_write_point_want(false, false, true, false);
  CHECK(reach.point == TFP_WRITE_POINT_PREPARE && reach.reach && reach.slots == 1u << (TFP_WRITE_POINT_PREPARE - 1));
  const TfpWritePointWant reach_on = tfp_write_point_want(true, false, true, false);
  CHECK(reach_on.point == TFP_WRITE_POINT_DRAW && reach_on.slots == 0); /* round 81's check: no slot with Animated arms on; the tick's sync puts it in on a switch */
  CHECK(tfp_write_point_want(false, false, true, false).point == TFP_WRITE_POINT_PREPARE); /* the option is live */
  const TfpWritePointWant draw = tfp_write_point_want(false, true, false, false);
  CHECK(draw.point == TFP_WRITE_POINT_DRAW && !draw.reach && draw.slots == 0);
  CHECK(tfp_write_point_want(true, true, false, false).point == TFP_WRITE_POINT_DRAW);
  const TfpWritePointWant asked = tfp_write_point_want(false, true, true, false); /* arms_draw.txt with visible_hand_on.txt */
  CHECK(asked.point == TFP_WRITE_POINT_DRAW && asked.reach && asked.slots == 0);
  /* the lever (arm_points.txt): every earlier slot in (round 73: the end of the main update too), the reach on, the file chooses */
  const TfpWritePointWant lever = tfp_write_point_want(false, false, false, true);
  CHECK(lever.slots == 15u && lever.reach && lever.point == TFP_WRITE_POINTS);
  CHECK(lever.rig && !off.rig && !reach.rig && !draw.rig); /* round 74: the rig hook only with the lever */
  CHECK(lever.skin && !off.skin && reach.skin && !reach_on.skin && !draw.skin); /* round 74: only with the lever; round 81: with the reach before the preparation, Animated arms off */
  CHECK(!strcmp(tfp_write_point_name(TFP_WRITE_POINT_RIG), "after the first-person rig's update"));
  CHECK(tfp_write_point_want(true, true, false, true).slots == 15u && !tfp_write_point_want(true, true, false, true).reach);
  CHECK(!strcmp(tfp_write_point_name(TFP_WRITE_POINT_END), "after the main update's end"));
  CHECK(!strcmp(tfp_write_point_name(TFP_WRITE_POINT_END_BEFORE), "before the main update's end"));
  /* round 73: END_BEFORE runs the drive at its own call like any earlier point (render_slot.c gives it END's slot) */
  TfpWritePoint w;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_END_BEFORE);
  clear();
  tfp_write_point_early(&w, TFP_WRITE_POINT_END, 9, &ops);
  CHECK(!seq[0]);
  tfp_write_point_early(&w, TFP_WRITE_POINT_END_BEFORE, 9, &ops);
  TfpWritePointDraw d = tfp_write_point_draw_begin(&w, 9, &ops);
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(d.acted && !d.missed && seq[0]);
  /* round 74: RIG runs the drive at the rig hook's return like any earlier point, and only there */
  tfp_write_point_reset(&w, TFP_WRITE_POINT_RIG);
  clear();
  frame(&w, 5, false);
  CHECK(!seq[0]);
  tfp_write_point_early(&w, TFP_WRITE_POINT_RIG, 5, &ops);
  d = tfp_write_point_draw_begin(&w, 5, &ops);
  strcat(seq, "|");
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(d.acted && !d.missed && !strcmp(seq, "R|DA") && worlds[0] == 5 && !owned);
  clear();
  d = tfp_write_point_draw_begin(&w, 5, &ops); /* a frame the rig hook did not act in: missed, the game's own pose shows */
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(d.missed && !seq[0]);
}

/* Round 71: which draws show this mod's writes. A draw is missed when an earlier point is chosen and it did not run in this
 * frame (the game did not call it, or the hook refused it there: not the game thread, inside another call, the slot not
 * ours): that frame shows the game's own pose. A draw after the point ran, or at the draw point itself, is not missed;
 * nor is a draw at an earlier point whose drive chose not to write (the drive ran: its own counts say why). */
static void test_missed(void) {
  TfpWritePoint w;
  TfpWritePointDraw d;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  clear();
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &ops);
  d = tfp_write_point_draw_begin(&w, 9, &ops);
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(!d.missed && d.acted);
  clear(), answer = false; /* the drive ran and wrote nothing */
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &ops);
  d = tfp_write_point_draw_begin(&w, 9, &ops);
  CHECK(!d.missed);
  tfp_write_point_draw_end(&w, &d, &ops);
  clear(); /* the preparation's call did not come (or was refused) before this draw */
  tfp_write_point_early(&w, TFP_WRITE_POINT_SCENE, 9, &ops);
  d = tfp_write_point_draw_begin(&w, 9, &ops);
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(d.missed && !d.acted && !seq[0]);
  /* the next frame is whole again */
  frame(&w, 9, true);
  CHECK(!strcmp(seq, "R|DA"));
  tfp_write_point_reset(&w, TFP_WRITE_POINT_DRAW);
  clear();
  d = tfp_write_point_draw_begin(&w, 9, &ops);
  tfp_write_point_draw_end(&w, &d, &ops);
  CHECK(!d.missed && d.acted);
}

/* Round 71: the drive may keep what it wrote past the draw (keep answers true: the reach's left arm, which the game's own
 * update does not read): the put-back then comes before the next write, at the next earlier point or the next draw, or
 * from tfp_write_point_release, never left behind. keep answering false is the rule as before. */
static void test_keep(void) {
  TfpWritePoint w;
  TfpWritePointDraw d;
  tfp_write_point_reset(&w, TFP_WRITE_POINT_PREPARE);
  clear(), keeping = true;
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &keep_ops);
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  strcat(seq, "|");
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  CHECK(!strcmp(seq, "R|D") && owned && w.after); /* still written after the draw: pending */
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &keep_ops);
  CHECK(!strcmp(seq, "R|DAR") && owned); /* put back first, then written again */
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  strcat(seq, "|");
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  CHECK(!strcmp(seq, "R|DAR|D") && owned);
  /* the next draw without the point's write before it puts back (and is missed) */
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  CHECK(!strcmp(seq, "R|DAR|DA") && !owned && d.missed && !d.acted);
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  /* the hook coming out puts a kept write back */
  clear();
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &keep_ops);
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  CHECK(owned && tfp_write_point_release(&w, &keep_ops) && !owned && !strcmp(seq, "RDA"));
  /* keep false: put back after the draw, as before */
  clear(), keeping = false;
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &keep_ops);
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  CHECK(!strcmp(seq, "RDA") && !owned && !w.after);
  /* nothing written (render false): nothing kept, whatever keep says */
  clear(), keeping = true, answer = false;
  tfp_write_point_early(&w, TFP_WRITE_POINT_PREPARE, 9, &keep_ops);
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  CHECK(!strcmp(seq, "RD") && !w.after);
  /* the draw point itself never keeps (Animated arms on: the drive's socket must be the game's at every update) */
  tfp_write_point_reset(&w, TFP_WRITE_POINT_DRAW);
  clear(), keeping = true;
  d = tfp_write_point_draw_begin(&w, 9, &keep_ops);
  tfp_write_point_draw_end(&w, &d, &keep_ops);
  CHECK(!strcmp(seq, "RDA") && !owned && !w.after);
}

/* Round 81's check: the tick keeps the extra slots and the skin hook to the live want (Animated arms is a live option). What
 * goes in or out (tfp_write_point_sync), and what runs with what is in (tfp_write_point_live): an earlier point whose slot is
 * not in yet writes nothing there (the draw, the reach not run: round 63's Animated arms off), the early refill only with the
 * hook in. */
static void test_live_sync(void) {
  const unsigned prep = 1u << (TFP_WRITE_POINT_PREPARE - 1);
  const TfpWritePointWant off = tfp_write_point_want(false, false, true, false), on = tfp_write_point_want(true, false, true, false);
  /* the user starts with Animated arms on: nothing in, nothing wanted, nothing to do */
  TfpWritePointSync s = tfp_write_point_sync(0, false, on);
  CHECK(!s.slots_in && !s.slots_out && !s.skin_in);
  TfpWritePointLive l = tfp_write_point_live(0, false, on);
  CHECK(l.point == TFP_WRITE_POINT_DRAW && !l.early);
  /* switched off live: the slot and the hook go in; until they are, the draw and no reach */
  s = tfp_write_point_sync(0, false, off);
  CHECK(s.slots_in == prep && !s.slots_out && s.skin_in);
  l = tfp_write_point_live(0, false, off);
  CHECK(l.point == TFP_WRITE_POINT_DRAW && !l.reach && !l.early);
  l = tfp_write_point_live(prep, false, off); /* the slot in, the hook refused: the reach without the early refill */
  CHECK(l.point == TFP_WRITE_POINT_PREPARE && l.reach && !l.early);
  l = tfp_write_point_live(prep, true, off);
  CHECK(l.point == TFP_WRITE_POINT_PREPARE && l.reach && l.early);
  CHECK(!tfp_write_point_sync(prep, true, off).slots_in && !tfp_write_point_sync(prep, true, off).skin_in);
  /* switched on again: the slot comes out (main's Animated arms on), the hook stays for the session but nothing of it runs */
  s = tfp_write_point_sync(prep, true, on);
  CHECK(!s.slots_in && s.slots_out == prep && !s.skin_in);
  l = tfp_write_point_live(prep, true, on);
  CHECK(l.point == TFP_WRITE_POINT_DRAW && !l.early);
  l = tfp_write_point_live(0, true, on);
  CHECK(l.point == TFP_WRITE_POINT_DRAW && !l.early);
  /* the lever skin_hook=out: the slot only */
  s = tfp_write_point_sync(0, false, tfp_write_point_hold_skin(off));
  CHECK(s.slots_in == prep && !s.skin_in);
  l = tfp_write_point_live(prep, false, tfp_write_point_hold_skin(off));
  CHECK(l.point == TFP_WRITE_POINT_PREPARE && l.reach && !l.early);
  /* visible_hand_off.txt and arms_draw.txt: nothing wanted, a slot left in comes out */
  const TfpWritePointWant none = tfp_write_point_want(false, false, false, false), at_draw = tfp_write_point_want(false, true, true, false);
  CHECK(tfp_write_point_sync(prep, false, none).slots_out == prep && !tfp_write_point_sync(0, false, none).skin_in);
  l = tfp_write_point_live(0, false, at_draw);
  CHECK(l.point == TFP_WRITE_POINT_DRAW && l.reach && !l.early); /* arms_draw.txt with visible_hand_on.txt: at the draw, as before */
}

int main(void) {
  test_draw_point();
  test_prepare_point();
  test_no_draw();
  test_switch();
  test_point_without_write();
  test_default_choice();
  test_missed();
  test_keep();
  test_live_sync();
  printf("write point: %u checks passed\n", checks);
  return 0;
}
