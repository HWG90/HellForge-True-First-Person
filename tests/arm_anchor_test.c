/* Round 85: the copy of the body's arms hung from shoulders fixed in the camera's frame (src/arm_anchor.h) and its write point
 * (src/write_point.h tfp_write_point_want_animated). */
#include "arm_anchor.h"
#include "write_point.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static TfpGraftMatrix turn_z(double degrees, double x, double y, double z) {
  const double a = degrees * TFP_OG_PI / 180, c = cos(a), s = sin(a);
  TfpGraftMatrix m = {.values = {(float)c, (float)s, 0, 0, (float)-s, (float)c, 0, 0, 0, 0, 1, 0, (float)x, (float)y, (float)z, 1}};
  return m;
}
static TfpGraftMatrix turn_x(double degrees, double x, double y, double z) {
  const double a = degrees * TFP_OG_PI / 180, c = cos(a), s = sin(a);
  TfpGraftMatrix m = {.values = {1, 0, 0, 0, 0, (float)c, (float)s, 0, 0, (float)-s, (float)c, 0, (float)x, (float)y, (float)z, 1}};
  return m;
}
static double dist3(const float *a, const double *b) {
  double s = 0;
  for (unsigned i = 0; i < 3; ++i) s += (a[i] - b[i]) * (a[i] - b[i]);
  return sqrt(s);
}
static double gap(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  double s = 0;
  for (unsigned i = 0; i < 16; ++i) s = fmax(s, fabs((double)a->values[i] - b->values[i]));
  return s;
}
/* world of upper, fore, hand (node 7's frame) */
static void worlds(const TfpGraftMatrix *u, const TfpGraftMatrix *f, const TfpGraftMatrix *h, TfpGraftMatrix *wf, TfpGraftMatrix *wh) {
  *wf = tfp_graft_product(f, u), *wh = tfp_graft_product(h, wf);
}

static void test_solve(void) {
  /* an arm hanging from (0.3, 0, 0.1) in node 7's frame: upper 0.28 m, forearm 0.26 m, bent; the hand somewhere in front */
  TfpGraftMatrix upper = turn_z(20, .3, 0, .1), fore = turn_x(-50, 0, .28, 0), hand = turn_z(10, 0, .26, 0);
  TfpGraftMatrix wf0, wh0;
  worlds(&upper, &fore, &hand, &wf0, &wh0);
  const double S[3] = {.25, .05, -.15}, pole[3] = {-.35, -.15, -.92};
  TfpArmAnchorResult r;
  TfpGraftMatrix u = upper, f = fore, h = hand;
  CHECK(tfp_arm_anchor_solve(&u, &f, &h, S, pole, &r));
  TfpGraftMatrix wf, wh;
  worlds(&u, &f, &h, &wf, &wh);
  CHECK(tfp_graft_rigid(&u) && tfp_graft_rigid(&f) && tfp_graft_rigid(&h));
  /* the hand where the copy has it, turned as the copy has it */
  CHECK(gap(&wh, &wh0) < 2e-4);
  CHECK(r.hand_m < 1e-4);
  /* the shoulder at the anchor; the bones keep their lengths; the forearm's and hand's positions are the copy's */
  CHECK(dist3(u.values + 12, S) < 1e-5);
  for (unsigned i = 12; i < 15; ++i) CHECK(fabs(f.values[i] - fore.values[i]) < 1e-6 && fabs(h.values[i] - hand.values[i]) < 1e-6);
  /* the elbow on the pole's side of the line from the shoulder to the hand */
  double sh[3], se[3], n = 0, side = 0;
  for (unsigned i = 0; i < 3; ++i) sh[i] = wh.values[12 + i] - S[i], se[i] = wf.values[12 + i] - S[i], n += sh[i] * sh[i];
  n = sqrt(n);
  double along = 0;
  for (unsigned i = 0; i < 3; ++i) along += se[i] * sh[i] / n;
  for (unsigned i = 0; i < 3; ++i) side += (se[i] - along * sh[i] / n) * pole[i];
  CHECK(side > 0);
  CHECK(r.shoulder_m > .2 && r.elbow_m > .01);
}
static void test_out_of_reach(void) {
  /* the copy's hand 1 m from the anchor: the shoulder comes towards it by up to SHOULDER of the arm, the hand short on its line */
  TfpGraftMatrix upper = turn_z(0, 0, 0, 0), fore = turn_z(0, 0, .28, 0), hand = turn_z(0, 0, .26, 0);
  const double S[3] = {0, -.46, 0}, pole[3] = {0, 0, -1};
  TfpArmAnchorResult r;
  CHECK(tfp_arm_anchor_solve(&upper, &fore, &hand, S, pole, &r));
  TfpGraftMatrix wf, wh;
  worlds(&upper, &fore, &hand, &wf, &wh);
  const double most = .54 * TFP_OG_SHOULDER;
  CHECK(fabs(upper.values[13] - (S[1] + most)) < 1e-4);
  CHECK(fabs(wh.values[13] - (S[1] + most + .54 * TFP_OG_STRETCH)) < 1e-4);
  CHECK(r.hand_m > .1);
}
static void test_refusals(void) {
  TfpGraftMatrix upper = turn_z(0, 0, 0, 0), fore = turn_z(0, 0, .28, 0), hand = turn_z(0, 0, .26, 0);
  const TfpGraftMatrix keep[3] = {upper, fore, hand};
  const double pole[3] = {0, 0, -1}, on_hand[3] = {0, .54, 0}, zero[3] = {0, 0, 0};
  CHECK(!tfp_arm_anchor_solve(&upper, &fore, &hand, on_hand, pole, NULL)); /* the hand on the shoulder */
  CHECK(!tfp_arm_anchor_solve(&upper, &fore, &hand, (double[3]){0, -.1, 0}, zero, NULL)); /* no pole */
  TfpGraftMatrix bad = fore;
  bad.values[0] = NAN;
  CHECK(!tfp_arm_anchor_solve(&upper, &bad, &hand, (double[3]){0, -.1, 0}, pole, NULL));
  CHECK(!gap(&upper, &keep[0]) && !gap(&fore, &keep[1]) && !gap(&hand, &keep[2]));
  /* a pole along the reach still bends the arm somewhere across it, the hand kept */
  TfpGraftMatrix wf0, wh0, wf, wh;
  worlds(&upper, &fore, &hand, &wf0, &wh0);
  CHECK(tfp_arm_anchor_solve(&upper, &fore, &hand, (double[3]){0, .2, 0}, (double[3]){0, 1, 0}, NULL));
  worlds(&upper, &fore, &hand, &wf, &wh);
  CHECK(gap(&wh, &wh0) < 2e-4);
}
static void test_camera_frame(void) {
  /* the camera turned 90 degrees about up and moved: the anchor right/forward/up of it */
  const TfpGraftMatrix cam = turn_z(90, 1, 2, 3);
  double p[3], d[3];
  tfp_arm_anchor_point(&cam, (double[3]){.15, -.02, -.32}, p);
  tfp_arm_anchor_direction(&cam, (double[3]){1, 0, 0}, d);
  /* right is the camera's row 0 = (0, 1, 0); forward row 1 = (-1, 0, 0) */
  CHECK(fabs(p[0] - (1 + .02)) < 1e-6 && fabs(p[1] - (2 + .15)) < 1e-6 && fabs(p[2] - (3 - .32)) < 1e-6);
  CHECK(fabs(d[0]) < 1e-6 && fabs(d[1] - 1) < 1e-6 && fabs(d[2]) < 1e-6);
}
static void test_rebase(void) {
  /* the copy's socket carried onto the game's: every joint hanging from node 7 moved with it, rigidly */
  const TfpGraftMatrix drive = turn_z(30, .2, .4, -.1), game = turn_x(10, .12, .3, -.2), shoulder = turn_z(-5, .25, .1, -.15);
  TfpGraftMatrix c;
  CHECK(tfp_arm_anchor_rebase(&drive, &game, &c));
  const TfpGraftMatrix moved = tfp_graft_product(&drive, &c);
  CHECK(gap(&moved, &game) < 1e-5);
  /* the shoulder relative to the socket is the copy's */
  const TfpGraftMatrix s2 = tfp_graft_product(&shoulder, &c);
  const TfpGraftMatrix before = tfp_graft_relative(&shoulder, &drive), after = tfp_graft_relative(&s2, &game);
  CHECK(gap(&before, &after) < 1e-5);
  TfpGraftMatrix bad = drive;
  bad.values[5] = INFINITY;
  CHECK(!tfp_arm_anchor_rebase(&bad, &game, &c));
}
static void test_want(void) {
  /* round 85: Animated arms on before the preparation when asked, with the hook, the early refill and the anchor; main's frame
   * otherwise; Animated arms off unchanged; arms_draw.txt and the lever as before */
  const TfpWritePointWant on = tfp_write_point_want_animated(true, false, true, false, true);
  CHECK(on.point == TFP_WRITE_POINT_PREPARE && on.slots == 1u << (TFP_WRITE_POINT_PREPARE - 1) && on.skin && on.early && on.anchor && !on.rig);
  const TfpWritePointWant on_no_reach = tfp_write_point_want_animated(true, false, false, false, true); /* visible_hand_off.txt: no matter */
  CHECK(on_no_reach.point == TFP_WRITE_POINT_PREPARE && on_no_reach.early && on_no_reach.anchor);
  const TfpWritePointWant main_frame = tfp_write_point_want_animated(true, false, true, false, false);
  CHECK(main_frame.point == TFP_WRITE_POINT_DRAW && !main_frame.slots && !main_frame.skin && !main_frame.early && !main_frame.anchor);
  const TfpWritePointWant off = tfp_write_point_want_animated(false, false, true, false, true), off0 = tfp_write_point_want(false, false, true, false);
  CHECK(off.point == off0.point && off.slots == off0.slots && off.skin == off0.skin && off.early == off0.early && !off.anchor);
  const TfpWritePointWant draw = tfp_write_point_want_animated(true, true, true, false, true);
  CHECK(draw.point == TFP_WRITE_POINT_DRAW && !draw.anchor && !draw.early);
  const TfpWritePointWant lever = tfp_write_point_want_animated(true, false, true, true, true);
  CHECK(lever.point == TFP_WRITE_POINTS && !lever.anchor);
  CHECK(tfp_write_point_animated_asked(true, false) && !tfp_write_point_animated_asked(false, true));
  CHECK(tfp_write_point_animated_asked(false, false) == TFP_ANIMATED_PREPARE_BY_DEFAULT);
  /* a live switch on: the slot and the hook go in; the point waits for the slot */
  const TfpWritePointSync s = tfp_write_point_sync(0, false, on);
  CHECK(s.slots_in == on.slots && s.skin_in && !s.slots_out);
  const TfpWritePointLive wait = tfp_write_point_live(0, false, on), run = tfp_write_point_live(on.slots, true, on);
  CHECK(wait.point == TFP_WRITE_POINT_DRAW && !wait.early && run.point == TFP_WRITE_POINT_PREPARE && run.early);
  /* switched back to main's frame: the slot comes out, the hook stays (it never comes out) */
  const TfpWritePointSync back = tfp_write_point_sync(on.slots, true, main_frame);
  CHECK(back.slots_out == on.slots && !back.skin_in);
}
static void test_guard(void) {
  /* the hand on the grip at the hip (0.40 forward, 0.38 down: 43 degrees below) keeps all of the copy; a hand braced on a wall in
   * front of the face (0.45 forward, 0.05 down) none; between, a smooth share; nearer than 10 cm counts as 10 cm */
  CHECK(tfp_arm_anchor_guard_share(.398, -.378) == 1);
  CHECK(tfp_arm_anchor_guard_share(.45, -.05) == 0);
  CHECK(tfp_arm_anchor_guard_share(.3, .2) == 0);
  const double mid = tfp_arm_anchor_guard_share(1, -tan(23 * TFP_OG_PI / 180));
  CHECK(mid > .45 && mid < .55);
  CHECK(tfp_arm_anchor_guard_share(.02, -.05) == tfp_arm_anchor_guard_share(.1, -.05));
  CHECK(tfp_arm_anchor_guard_share(NAN, -.3) == 0);
  double prev = 0;
  for (double up = .2; up > -.6; up -= .01) { /* never less as the hand goes lower */
    const double v = tfp_arm_anchor_guard_share(.4, up);
    CHECK(v >= prev);
    prev = v;
  }
  /* the ease: 0.15 s from all to none, at most a frame's share a frame; a hitch or no clock goes down at once, never up */
  CHECK(fabs(tfp_arm_anchor_guard_ease(1, 0, 1.0 / 30) - (1 - 1.0 / 30 / TFP_ARM_GUARD_EASE_S)) < 1e-12);
  CHECK(tfp_arm_anchor_guard_ease(0, 1, 1.0 / 30) < .23);
  CHECK(tfp_arm_anchor_guard_ease(1, 0, 0) == 0 && tfp_arm_anchor_guard_ease(1, 0, 1) == 0);
  CHECK(tfp_arm_anchor_guard_ease(0, 1, 0) == 0 && tfp_arm_anchor_guard_ease(.3, 1, .5) == .3);
  double g = 1;
  unsigned frames = 0;
  while (g > 0 && frames < 100) g = tfp_arm_anchor_guard_ease(g, 0, 1.0 / 30), frames++;
  CHECK(frames == 5);
}
int main(void) {
  test_guard();
  test_solve();
  test_out_of_reach();
  test_refusals();
  test_camera_frame();
  test_rebase();
  test_want();
  printf("arm anchor: %u checks passed\n", checks);
  return 0;
}
