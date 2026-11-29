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
static const TfpWritePointOps ops = {rec_render, rec_after_draw, rec_after_render, NULL};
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
  tfp_write_point_draw_end(&d, &ops);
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
  tfp_write_point_draw_end(&d, &ops);
  CHECK(!seq[0] && !d.acted);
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
  const TfpWritePointWant off = tfp_write_point_want(false, false, false, false);
  CHECK(off.point == TFP_WRITE_POINT_PREPARE && off.reach && off.slots == 1u << (TFP_WRITE_POINT_PREPARE - 1));
  const TfpWritePointWant on = tfp_write_point_want(true, false, false, false);
  CHECK(on.point == TFP_WRITE_POINT_DRAW && on.slots == 1u << (TFP_WRITE_POINT_PREPARE - 1)); /* the slot stays in for a live switch */
  /* the option is live: off again goes back to the preparation */
  CHECK(tfp_write_point_want(false, false, false, false).point == TFP_WRITE_POINT_PREPARE);
  const TfpWritePointWant draw = tfp_write_point_want(false, true, false, false);
  CHECK(draw.point == TFP_WRITE_POINT_DRAW && !draw.reach && draw.slots == 0);
  CHECK(tfp_write_point_want(true, true, false, false).point == TFP_WRITE_POINT_DRAW);
  const TfpWritePointWant asked = tfp_write_point_want(false, true, true, false); /* arms_draw.txt with visible_hand_on.txt */
  CHECK(asked.point == TFP_WRITE_POINT_DRAW && asked.reach && asked.slots == 0);
  const TfpWritePointWant lever = tfp_write_point_want(false, false, false, true);
  CHECK(lever.slots == 7u && lever.reach && lever.point == TFP_WRITE_POINTS); /* TFP_WRITE_POINTS: the lever's file chooses */
  CHECK(tfp_write_point_want(true, true, false, true).slots == 7u);
}

int main(void) {
  test_draw_point();
  test_prepare_point();
  test_no_draw();
  test_switch();
  test_point_without_write();
  test_default_choice();
  printf("write point: %u checks passed\n", checks);
  return 0;
}
