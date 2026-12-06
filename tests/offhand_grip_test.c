/* The support hand's reach (src/offhand_grip.h) on a model left arm with known bone lengths, in the frame of the rig's
 * presentation root (X right, Y forward, Z up): reach, stretch, the elbow's side, the step limit over random target
 * paths at four frame times, a target going round behind the shoulder, release, and the refusals. */
#include "offhand_grip.h"
#include "grip_pose.h"
#include "grip_fingers.h"
#include "grip_hold.h"
#include "fp_hand_bind.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static const double UPPER = .3027, LOWER = .2872;   /* the rig's own left arm, measured on the recorded frames */
static const double SHOULDER[3] = {-.187, -.117, -.124};
static uint64_t seed = 0x9e3779b97f4a7c15u;
static double rnd(void) { seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17; return (double)(seed >> 11) / 9007199254740992.0; }

static TfpGraftMatrix matrix(const double r[3][3], const double p[3]) {
  TfpGraftMatrix m = {{0}};
  for (unsigned i = 0; i < 3; i++) {
    for (unsigned j = 0; j < 3; j++) m.values[4 * i + j] = (float)r[i][j];
    m.values[12 + i] = (float)p[i];
  }
  m.values[15] = 1;
  return m;
}
static void rotation(const double axis_in[3], double angle, double r[3][3]) {
  double axis[3] = {axis_in[0], axis_in[1], axis_in[2]};
  const double n = tfp_og_len(axis);
  for (unsigned i = 0; i < 3; i++) axis[i] /= n;
  double id[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  tfp_og_turn_rows(id, axis, angle);
  memcpy(r, id, sizeof id);
}
static void random_rotation(double r[3][3]) {
  const double axis[3] = {rnd() - .5, rnd() - .5, rnd() - .5 + 1e-3};
  rotation(axis, rnd() * 6.28, r);
}
/* The model arm: the upper arm hangs from the shoulder turned by `turn`; each bone lies along its local X. */
typedef struct { TfpGraftMatrix upper, fore, hand; } Arm;
static Arm model(void) {
  Arm arm;
  double r[3][3];
  const double axis[3] = {.2, .3, 1};
  rotation(axis, 1.2, r);
  arm.upper = matrix(r, SHOULDER);
  const double bend[3] = {0, 0, 1}, fp[3] = {UPPER, 0, 0}, hp[3] = {LOWER, 0, 0};
  rotation(bend, -.9, r);
  arm.fore = matrix(r, fp);
  const double twist[3] = {1, .2, 0};
  rotation(twist, .4, r);
  arm.hand = matrix(r, hp);
  return arm;
}
typedef struct { TfpOgFrame u, f, h; } World;
static World world(const Arm *a) {
  World w;
  const TfpOgFrame u = tfp_og_frame(&a->upper), f = tfp_og_frame(&a->fore), h = tfp_og_frame(&a->hand);
  w.u = u, w.f = tfp_og_then(&f, &u), w.h = tfp_og_then(&h, &w.f);
  return w;
}
static double gap(const double a[3], const double b[3]) { double d[3]; tfp_og_sub(a, b, d); return tfp_og_len(d); }
static double degrees(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  const TfpOgFrame x = tfp_og_frame(a), y = tfp_og_frame(b);
  return tfp_og_angle(x.r, y.r) * 180 / TFP_OG_PI;
}
static TfpGraftMatrix target_at(const double p[3], const double r[3][3]) { return matrix(r, p); }
/* A point `distance` from the shoulder in direction (yaw, pitch) of the root's frame. */
static void around(double distance, double yaw, double pitch, double out[3]) {
  out[0] = SHOULDER[0] + distance * cos(pitch) * sin(yaw);
  out[1] = SHOULDER[1] + distance * cos(pitch) * cos(yaw);
  out[2] = SHOULDER[2] + distance * sin(pitch);
}
static TfpOffhandResult run(TfpOffhand *s, Arm *out, const TfpGraftMatrix *target, bool wanted, double seconds, int frames) {
  const Arm base = model();
  TfpOffhandResult r = {0};
  for (int i = 0; i < frames; i++) {
    *out = base;
    r = tfp_offhand_step(s, &out->upper, &out->fore, &out->hand, target, wanted, seconds);
  }
  return r;
}

static void test_planted_hand_follows_turn(void) {
  const double rotation[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  const double length = UPPER + LOWER;
  TfpOffhand s;
  tfp_offhand_reset(&s);
  s.track_target = s.pinned = s.has_anchor = true;
  memcpy(s.anchor, SHOULDER, sizeof s.anchor);
  double p[3];
  around(.45, .15, 0, p);
  TfpGraftMatrix target = target_at(p, rotation);
  Arm arm;
  CHECK(run(&s, &arm, &target, true, 1 / 60.0, 1).reason == TFP_OG_EASING);
  CHECK(run(&s, &arm, &target, true, 1 / 60.0, 60).reason == TFP_OG_HELD);

  around(length * 1.29, -.8, .18, p);
  target = target_at(p, rotation);
  TfpOffhandResult planted = run(&s, &arm, &target, true, 1 / 60.0, 1);
  World pose = world(&arm);
  CHECK(planted.reason == TFP_OG_HELD && !planted.cut && gap(pose.h.p, p) < 3e-5);
  CHECK(fabs(gap(pose.f.p, pose.u.p) - UPPER) < 3e-5 && fabs(gap(pose.h.p, pose.f.p) - LOWER) < 3e-5);

  /* A second draw at the same game time can already have a new mount. */
  around(.46, -.43, .14, p);
  double turned[3][3];
  random_rotation(turned);
  target = target_at(p, turned);
  planted = run(&s, &arm, &target, true, 0, 1);
  pose = world(&arm);
  CHECK(planted.reason == TFP_OG_HELD && gap(pose.h.p, p) < 3e-5);
  CHECK(tfp_og_angle(pose.h.r, turned) * 180 / TFP_OG_PI < .02);

  const TfpOffhandResult release = run(&s, &arm, NULL, false, 1 / 60.0, 1);
  CHECK(release.weight > 0 && release.weight < 1 && release.limit_degrees < 30);
  CHECK(run(&s, &arm, NULL, false, 1 / 60.0, 60).reason == TFP_OG_IDLE);

  around(.45, .15, 0, p);
  target = target_at(p, rotation);
  CHECK(run(&s, &arm, &target, true, 1 / 60.0, 60).reason == TFP_OG_HELD);
  around(length * 1.5, .15, 0, p);
  target = target_at(p, rotation);
  CHECK(run(&s, &arm, &target, true, 1 / 60.0, 1).reason == TFP_OG_OUT_OF_REACH);
}

/* Targets in reach: the hand ends exactly on them, turned as they are; shoulder and bone lengths stay. */
static void test_reach(void) {
  const Arm base = model();
  const World b = world(&base);
  CHECK(fabs(gap(b.f.p, b.u.p) - UPPER) < 1e-6 && fabs(gap(b.h.p, b.f.p) - LOWER) < 1e-6);
  for (int n = 0; n < 400; n++) {
    TfpOffhand s;
    tfp_offhand_reset(&s);
    double p[3], r[3][3];
    around(.12 + rnd() * (.95 * (UPPER + LOWER) - .12), rnd() * 2.6 - 1.3, rnd() * 1.6 - .8, p);
    if (gap(p, b.h.p) > TFP_OG_SHIFT_M - .02) { n--; continue; }
    random_rotation(r);
    const TfpGraftMatrix t = target_at(p, r);
    Arm a;
    const TfpOffhandResult res = run(&s, &a, &t, true, 1 / 60.0, 60);
    const World w = world(&a);
    CHECK(res.reason == TFP_OG_HELD && res.weight == 1);
    CHECK(gap(w.h.p, p) < 2e-5 && res.to_target_m < 2e-5);
    double tr[3][3];
    for (unsigned i = 0; i < 3; i++) for (unsigned j = 0; j < 3; j++) tr[i][j] = t.values[4 * i + j];
    CHECK(tfp_og_angle(w.h.r, tr) * 180 / TFP_OG_PI < .01);
    CHECK(gap(w.u.p, b.u.p) < 1e-6 && fabs(gap(w.f.p, w.u.p) - UPPER) < 1e-5 && fabs(gap(w.h.p, w.f.p) - LOWER) < 1e-5);
    /* the positions written are the drive's, untouched */
    for (unsigned i = 12; i < 15; i++) CHECK(a.upper.values[i] == base.upper.values[i] && a.fore.values[i] == base.fore.values[i] && a.hand.values[i] == base.hand.values[i]);
    CHECK(tfp_graft_rigid(&a.upper) && tfp_graft_rigid(&a.fore) && tfp_graft_rigid(&a.hand));
  }
}
/* A target past the arm's reach (but within REACH): the arm straightens to STRETCH of its length and the shoulder
 * comes forward along the line to the target by the rest, so the hand is on it; the elbow bent on the pole's side
 * (down and a little out). */
static void test_stretch(void) {
  for (int n = 0; n < 100; n++) {
    TfpOffhand s;
    tfp_offhand_reset(&s);
    double p[3], r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const double distance = (UPPER + LOWER) * (1.0 + rnd() * (TFP_OG_REACH - 1.01));
    around(distance, rnd() * 1.2 - .6, rnd() * .6 - .3, p);
    const World b = world(&(Arm){model().upper, model().fore, model().hand});
    if (gap(p, b.h.p) > TFP_OG_SHIFT_M - .01) { n--; continue; }
    const TfpGraftMatrix t = target_at(p, r);
    Arm a;
    const TfpOffhandResult res = run(&s, &a, &t, true, 1 / 60.0, 60);
    const World w = world(&a);
    double dir[3], moved[3];
    tfp_og_sub(p, SHOULDER, dir);
    const double lack = distance - (UPPER + LOWER) * TFP_OG_STRETCH;
    for (unsigned i = 0; i < 3; i++) dir[i] /= distance, moved[i] = SHOULDER[i] + dir[i] * lack;
    CHECK(res.reason == TFP_OG_HELD && gap(w.h.p, p) < 3e-5 && res.to_target_m < 3e-5);
    CHECK(gap(w.u.p, moved) < 3e-5 && fabs(res.shoulder_m - lack) < 3e-5);
    CHECK(fabs(gap(w.h.p, w.u.p) - (UPPER + LOWER) * TFP_OG_STRETCH) < 3e-5);
    /* the elbow is off the line, below it */
    double es[3], along = 0, off[3];
    tfp_og_sub(w.f.p, w.u.p, es);
    along = tfp_og_dot(es, dir);
    for (unsigned i = 0; i < 3; i++) off[i] = es[i] - dir[i] * along;
    CHECK(tfp_og_len(off) > .03 && off[2] < 0);
  }
}
/* Too far from the shoulder, or from the drawn hand: not taken; the arm goes back to the drive's pose, bit for bit. */
static void test_refused(void) {
  const Arm base = model();
  const World b = world(&base);
  double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, p[3];
  TfpOffhand s;
  /* first held on a good target, then the target goes beyond reach */
  tfp_offhand_reset(&s);
  around(.4, .3, 0, p);
  TfpGraftMatrix t = target_at(p, r);
  Arm a;
  CHECK(run(&s, &a, &t, true, 1 / 60.0, 30).reason == TFP_OG_HELD && s.active);
  around((UPPER + LOWER) * (TFP_OG_REACH_KEEP + .02), .3, 0, p);
  t = target_at(p, r);
  CHECK(gap(p, b.h.p) < TFP_OG_SHIFT_M);
  TfpOffhandResult res = run(&s, &a, &t, true, 1 / 60.0, 1);
  CHECK(res.reason == TFP_OG_OUT_OF_REACH && s.active);
  res = run(&s, &a, &t, true, 1 / 60.0, 60);
  CHECK(res.reason == TFP_OG_OUT_OF_REACH && !s.active && !memcmp(&a, &base, sizeof a));
  /* not held before: out of reach already beyond REACH */
  tfp_offhand_reset(&s);
  around((UPPER + LOWER) * (TFP_OG_REACH + .01), .3, 0, p);
  t = target_at(p, r);
  res = run(&s, &a, &t, true, 1 / 60.0, 5);
  CHECK(res.reason == TFP_OG_OUT_OF_REACH && !s.active && !memcmp(&a, &base, sizeof a));
  /* too far from the drawn hand */
  tfp_offhand_reset(&s);
  for (unsigned i = 0; i < 3; i++) p[i] = b.h.p[i] + (i == 0 ? -(TFP_OG_SHIFT_M + .01) : 0);
  t = target_at(p, r);
  res = run(&s, &a, &t, true, 1 / 60.0, 5);
  CHECK(res.reason == TFP_OG_TOO_FAR && !s.active && !memcmp(&a, &base, sizeof a));
  /* no target while wanted */
  res = run(&s, &a, NULL, true, 1 / 60.0, 5);
  CHECK(res.reason == TFP_OG_NO_TARGET && !memcmp(&a, &base, sizeof a));
  /* not wanted, nothing held: idle, untouched */
  res = run(&s, &a, &t, false, 1 / 60.0, 5);
  CHECK(res.reason == TFP_OG_IDLE && !memcmp(&a, &base, sizeof a));
  /* a pose that is not rigid: this frame is left as it is, the corrections are kept */
  tfp_offhand_reset(&s);
  around(.4, .3, 0, p);
  t = target_at(p, r);
  run(&s, &a, &t, true, 1 / 60.0, 30);
  double kept[3][3][3];
  memcpy(kept, s.c, sizeof kept);
  Arm bad = base;
  bad.fore.values[0] = 3;
  const Arm before = bad;
  res = tfp_offhand_step(&s, &bad.upper, &bad.fore, &bad.hand, &t, true, 1 / 60.0);
  CHECK(res.reason == TFP_OG_NOT_RIGID && !memcmp(&bad, &before, sizeof bad) && !memcmp(kept, s.c, sizeof kept));
  /* no time: nothing moves (a second draw in the same tick shows the same arm) */
  a = base;
  const TfpOffhandResult same = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 0);
  CHECK(same.step_degrees == 0 && !memcmp(kept, s.c, sizeof kept));
  /* a zero-length bone */
  bad = base;
  bad.fore.values[12] = 0;
  tfp_offhand_reset(&s);
  CHECK(tfp_offhand_step(&s, &bad.upper, &bad.fore, &bad.hand, &t, true, 1 / 60.0).reason == TFP_OG_NOT_RIGID);
}
/* Round 36b (walking with the BR-14 Adjudicator: 321 "too far" frames in 13 s, held in 43 % of the frames): the drawn hand
 * swings away from a grip the body's hand stays pinned on. Once held, "too far" has a keep threshold (SHIFT_KEEP_M), as
 * the reach has; while the caller says the body's hand is pinned on the target it is not asked at all. A first take is
 * refused as before. */
static TfpGraftMatrix away_from_hand(double from_hand, double *from_shoulder) {
  const Arm base = model();
  const World b = world(&base);
  double d[3], p[3], r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  tfp_og_sub(b.u.p, b.h.p, d); /* from the hand through the shoulder, on: the furthest from the hand for a reach */
  const double h = tfp_og_len(d), reach = from_hand - h;
  for (unsigned i = 0; i < 3; i++) p[i] = b.u.p[i] + d[i] / h * reach;
  *from_shoulder = reach / (UPPER + LOWER);
  CHECK(fabs(gap(p, b.h.p) - from_hand) < 1e-9);
  return target_at(p, r);
}
static void test_too_far_keep(void) {
  TfpOffhand s;
  Arm a;
  const Arm base = model();
  double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, p[3], share;
  around(.4, .3, 0, p);
  const TfpGraftMatrix near = target_at(p, r), swung = away_from_hand(.65, &share), gone = away_from_hand(.80, &share);
  CHECK(share < TFP_OG_REACH_KEEP && TFP_OG_SHIFT_M < .65 && .65 < TFP_OG_SHIFT_KEEP_M && TFP_OG_SHIFT_KEEP_M < .80);
  /* a first take at 0.65 m from the drawn hand: refused, whether or not the body's hand is pinned on it */
  for (int pinned = 0; pinned < 2; pinned++) {
    tfp_offhand_reset(&s);
    s.pinned = pinned;
    const TfpOffhandResult res = run(&s, &a, &swung, true, 1 / 60.0, 5);
    CHECK(res.reason == TFP_OG_TOO_FAR && !s.active && !memcmp(&a, &base, sizeof a));
  }
  /* held, then the drawn hand 0.65 m from the grip: kept, and the hand gets there */
  tfp_offhand_reset(&s);
  CHECK(run(&s, &a, &near, true, 1 / 60.0, 30).reason == TFP_OG_HELD);
  TfpOffhandResult res = {0};
  for (int i = 0; i < 60; i++) {
    res = run(&s, &a, &swung, true, 1 / 60.0, 1);
    CHECK(res.reason != TFP_OG_TOO_FAR);
  }
  CHECK(res.reason == TFP_OG_HELD && res.to_target_m < 1e-4);
  /* 0.80 m: beyond the keep threshold, let go, unless the body's hand is pinned on it */
  CHECK(run(&s, &a, &gone, true, 1 / 60.0, 1).reason == TFP_OG_TOO_FAR);
  tfp_offhand_reset(&s);
  s.pinned = true;
  CHECK(run(&s, &a, &near, true, 1 / 60.0, 30).reason == TFP_OG_HELD);
  for (int i = 0; i < 90; i++) {
    res = run(&s, &a, &gone, true, 1 / 60.0, 1);
    CHECK(res.reason != TFP_OG_TOO_FAR);
  }
  CHECK(res.reason == TFP_OG_HELD && res.to_target_m < 1e-4);
  /* the reach's keep threshold is unchanged: pinned or not, a grip beyond REACH_KEEP is let go */
  double far[3];
  around((UPPER + LOWER) * (TFP_OG_REACH_KEEP + .02), .3, 0, far);
  const TfpGraftMatrix out = target_at(far, r);
  CHECK(run(&s, &a, &out, true, 1 / 60.0, 1).reason == TFP_OG_OUT_OF_REACH);
  printf("offhand grip: held while the drawn hand swings 0.65 m and, pinned, 0.80 m from the grip; a first take at 0.65 m refused\n");
}
/* Released: back to the drive's pose at the step limit, ending bit for bit on it. */
static void test_release(void) {
  const Arm base = model();
  TfpOffhand s;
  tfp_offhand_reset(&s);
  double p[3], r[3][3];
  around(.45, .4, .2, p);
  random_rotation(r);
  const TfpGraftMatrix t = target_at(p, r);
  Arm a, prev;
  run(&s, &a, &t, true, 1 / 60.0, 40);
  prev = a;
  int frames = 0;
  TfpOffhandResult res;
  do {
    a = base;
    res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, false, 1 / 60.0);
    CHECK(degrees(&a.upper, &prev.upper) <= res.limit_degrees + 1e-3 && degrees(&a.fore, &prev.fore) <= res.limit_degrees + 1e-3 &&
          degrees(&a.hand, &prev.hand) <= res.limit_degrees + 1e-3);
    prev = a;
  } while (s.active && ++frames < 200);
  CHECK(!s.active && frames > 1 && frames < 60 && !memcmp(&a, &base, sizeof a) && res.reason == TFP_OG_IDLE);
}
/* Once the grip correction has decayed, a rapid native magazine reach
 * must not acquire a new correction just because the last draw was still. */
static void test_magazine_reach_release(void) {
  const Arm base = model();
  Arm moving = base;
  const double axis[3] = {0, 0, 1};
  double turned[3][3];
  rotation(axis, -1.5, turned);
  moving.upper = matrix(turned, SHOULDER);
  TfpOffhand state;
  tfp_offhand_reset(&state);
  state.active = state.release_with_animation = true;
  const TfpOgFrame previous = tfp_og_frame(&base.upper);
  memcpy(state.o[0], previous.r, sizeof previous.r);
  const Arm native = moving;
  tfp_offhand_step(&state, &moving.upper, &moving.fore, &moving.hand, NULL, false, 1. / 30.);
  CHECK(!state.active && !memcmp(&moving, &native, sizeof moving));
}

/* A native shoulder turn during magazine work should carry the unwinding
 * grip correction with it. Its presence must not change the fade itself. */
static void test_fitted_release_follows_native_turn(void) {
  const Arm base = model();
  const TfpOgFrame upper = tfp_og_frame(&base.upper);
  double p[3];
  around(.45, .4, .2, p);
  const TfpGraftMatrix target = target_at(p, upper.r);
  TfpOffhand still;
  tfp_offhand_reset(&still);
  Arm a;
  CHECK(run(&still, &a, &target, true, 1 / 60., 90).reason == TFP_OG_HELD);
  still.release_with_animation = true;
  TfpOffhand moving = still;
  for (int i = 0; i < 30; ++i) {
    Arm fixed = base, rotated = base;
    const double axis[3] = {0, 0, 1};
    double turn[3][3], r[3][3];
    rotation(axis, i * .045, turn);
    tfp_og_rmul(upper.r, turn, r);
    rotated.upper = matrix(r, upper.p);
    tfp_offhand_step(&still, &fixed.upper, &fixed.fore, &fixed.hand, NULL, false, 1 / 60.);
    tfp_offhand_step(&moving, &rotated.upper, &rotated.fore, &rotated.hand, NULL, false, 1 / 60.);
    const TfpOgFrame fading = tfp_og_frame(&fixed.upper);
    tfp_og_rmul(fading.r, turn, r);
    fixed.upper = matrix(r, upper.p);
    const World expected = world(&fixed), drawn = world(&rotated);
    CHECK(gap(expected.h.p, drawn.h.p) < .0001);
  }
  CHECK(!moving.active && !still.active);
}

/* Random target paths, held, with jumps and with the target dropping out: no written joint ever turns more than the
 * frame's limit, at 8, 16.7, 33.3 and 50 ms a frame. */
static void test_step_limit(void) {
  static const double frame_ms[4] = {8, 16.7, 33.3, 50};
  for (unsigned k = 0; k < 4; k++) {
    const double dt = frame_ms[k] / 1000;
    double most = 0;
    for (int path = 0; path < 40; path++) {
      TfpOffhand s;
      tfp_offhand_reset(&s);
      const Arm base = model();
      Arm a = base, prev = base;
      double yaw = rnd() * 2 - 1, pitch = rnd() - .5, distance = .3 + rnd() * .3, r[3][3];
      random_rotation(r);
      for (int i = 0; i < 400; i++) {
        yaw += (rnd() - .5) * .3, pitch += (rnd() - .5) * .2, distance += (rnd() - .5) * .06;
        if (rnd() < .03) yaw = rnd() * 6.28 - 3.14, pitch = rnd() * 2 - 1, distance = .1 + rnd() * .6, random_rotation(r); /* a jump */
        if (distance < .05) distance = .05;
        if (distance > .7) distance = .7;
        double p[3];
        around(distance, yaw, pitch, p);
        const TfpGraftMatrix t = target_at(p, r);
        const bool gone = rnd() < .05, wanted = rnd() > .03;
        a = base;
        const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, gone ? NULL : &t, wanted, dt);
        const double limit = fmin(TFP_OG_TURN_DPS * dt, TFP_OG_TURN_CAP);
        CHECK(fabs(res.limit_degrees - limit) < 1e-3);
        const double step = fmax(degrees(&a.upper, &prev.upper), fmax(degrees(&a.fore, &prev.fore), degrees(&a.hand, &prev.hand)));
        CHECK(step <= limit + 2e-3);
        CHECK(res.step_degrees <= limit + 1e-6);
        CHECK(tfp_graft_rigid(&a.upper) && tfp_graft_rigid(&a.fore) && tfp_graft_rigid(&a.hand));
        if (step > most) most = step;
        prev = a;
      }
    }
    printf("offhand grip: %4.1f ms frames: largest joint step %.2f degrees (limit %.2f)\n", frame_ms[k], most, fmin(TFP_OG_TURN_DPS * dt, TFP_OG_TURN_CAP));
  }
}
/* The target goes round the shoulder, through the side and behind it, slowly enough to be held all the way: the elbow
 * stays on one side (no flip), and every frame is within the step limit. */
static void test_behind(void) {
  const double dt = 1 / 60.0;
  for (int lap = 0; lap < 3; lap++) {
    TfpOffhand s;
    tfp_offhand_reset(&s);
    const Arm base = model();
    Arm a, prev = base;
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, last_side[3] = {0, 0, 0};
    bool has_last = false;
    double worst_turn = 0;
    for (int i = 0; i <= 720; i++) {
      double p[3];
      const double yaw = (double)i / 720 * 2 * TFP_OG_PI, pitch = lap == 0 ? 0 : lap == 1 ? .5 : -.4;
      around(.42, yaw, pitch, p);
      const TfpGraftMatrix t = target_at(p, r);
      a = base;
      const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, dt);
      (void)res;
      CHECK(fmax(degrees(&a.upper, &prev.upper), fmax(degrees(&a.fore, &prev.fore), degrees(&a.hand, &prev.hand))) <= fmin(TFP_OG_TURN_DPS * dt, TFP_OG_TURN_CAP) + 2e-3);
      if (has_last) {
        const double c = tfp_og_dot(s.side, last_side);
        const double turn = acos(c > 1 ? 1 : c < -1 ? -1 : c) * 180 / TFP_OG_PI;
        if (turn > worst_turn) worst_turn = turn;
        CHECK(turn < 20); /* the elbow's side moves on, it never turns over */
      }
      memcpy(last_side, s.side, sizeof last_side), has_last = s.has_side;
      prev = a;
    }
    printf("offhand grip: target round the shoulder at pitch %s: the elbow's side turned at most %.1f degrees in a frame\n",
           lap == 0 ? "0" : lap == 1 ? "+0.5" : "-0.4", worst_turn);
  }
}
/* The shorter way round: the share of a turn near 180 degrees, and of its negated quaternion, is the same rotation. */
static void test_short_way(void) {
  for (int n = 0; n < 2000; n++) {
    double r[3][3], half[3][3], q[4], back[3][3];
    const double axis[3] = {rnd() - .5, rnd() - .5, rnd() - .5 + 1e-3};
    const double angle = rnd() * 3.14;
    rotation(axis, angle, r);
    tfp_og_q_of(r, q);
    tfp_og_of_q(q, back);
    CHECK(tfp_og_angle(r, back) < 1e-6);
    for (unsigned i = 0; i < 4; i++) q[i] = -q[i];
    tfp_og_of_q(q, back);
    CHECK(tfp_og_angle(r, back) < 1e-6);
    tfp_og_part(r, .5, half);
    const double id[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    CHECK(fabs(tfp_og_angle(half, id) - angle / 2) < 1e-5);
    double twice[3][3];
    tfp_og_rmul(half, half, twice);
    CHECK(tfp_og_angle(twice, r) < 1e-5);
  }
}

/* ---- round 26: scenes from the feel.52 Grip: lines (soaks 33 and 34) ----
 * A target `share` of the arm's length from the shoulder, in direction (yaw, pitch), turned `turn` radians about Z,
 * and its distance from the drawn hand. */
static TfpGraftMatrix logged_target(double share, double yaw, double pitch, double turn, double *from_hand) {
  double p[3], r[3][3];
  const double z[3] = {0, 0, 1};
  around((UPPER + LOWER) * share, yaw, pitch, p);
  rotation(z, turn, r);
  const World b = world(&(Arm){model().upper, model().fore, model().hand});
  if (from_hand) *from_hand = gap(p, b.h.p);
  return target_at(p, r);
}
/* Held at 1.05 and 1.149 of the arm's length (the logged 0.043 m median and 0.106 m most while held are
 * (share - 0.97) x 0.5899 m: the 97 % straightening limit, nothing else): the hand is on the grip, the shoulder
 * having come forward along the line to it by what the arm lacks, the bone lengths kept. */
static void test_logged_reach(void) {
  static const double shares[2] = {1.05, 1.149};
  for (unsigned k = 0; k < 2; k++) {
    double from_hand;
    const TfpGraftMatrix t = logged_target(shares[k], .25, -.15, .3, &from_hand);
    CHECK(from_hand < TFP_OG_SHIFT_M);
    TfpOffhand s;
    tfp_offhand_reset(&s);
    Arm a;
    const TfpOffhandResult res = run(&s, &a, &t, true, 1 / 30.0, 60);
    const World w = world(&a);
    const double p[3] = {t.values[12], t.values[13], t.values[14]};
    printf("offhand grip: a grip %.3f of the arm's length from the shoulder: the hand %.4f m from it, the shoulder %.3f m forward\n", shares[k],
           res.to_target_m, gap(w.u.p, SHOULDER));
    CHECK(res.reason == TFP_OG_HELD && res.to_target_m < 1e-4 && gap(w.h.p, p) < 1e-4);
    /* the shoulder moved along the line to the grip, by the arm's lack only */
    const double lack = (UPPER + LOWER) * (shares[k] - TFP_OG_STRETCH);
    CHECK(fabs(gap(w.u.p, SHOULDER) - lack) < 1e-4 && fabs(res.shoulder_m - lack) < 1e-4);
    CHECK(fabs(gap(p, w.u.p) + gap(w.u.p, SHOULDER) - gap(p, SHOULDER)) < 1e-5);
    CHECK(fabs(gap(w.f.p, w.u.p) - UPPER) < 1e-5 && fabs(gap(w.h.p, w.f.p) - LOWER) < 1e-5);
    CHECK(fabs(res.reach_share - shares[k]) < 1e-4);
  }
}
/* The grip swaying across the reach limit (1.14 to 1.16 of the arm's length, the logged out-of-reach flicker): once
 * held it stays held, on the grip. */
static void test_logged_reach_edge(void) {
  TfpOffhand s;
  tfp_offhand_reset(&s);
  const Arm base = model();
  Arm a;
  const TfpGraftMatrix start = logged_target(1.149, .25, -.15, .3, NULL);
  CHECK(run(&s, &a, &start, true, 1 / 30.0, 30).reason == TFP_OG_HELD);
  for (int i = 0; i < 120; i++) {
    const TfpGraftMatrix t = logged_target(1.15 + .01 * sin(i * .7), .25, -.15, .3, NULL);
    a = base;
    const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 30.0);
    CHECK(res.reason == TFP_OG_HELD && res.to_target_m < .01);
  }
}
/* Easing in from the body's pose 0.39 m and 17 degrees off the grip (the feel.51/52 measurement), out again when not
 * wanted, and out when the target goes (a reload) at 30 frames a second: no joint step reaches the allowance. */
static void test_logged_ease(void) {
  double from_hand = 0, yaw = 0;
  for (double y = -1.5; y < 1.5; y += .01) { /* the direction (at a level pitch) that puts the grip 0.39 m from the drawn hand */
    double m;
    logged_target(.80, y, -.15, .3, &m);
    if (fabs(m - .39) < fabs(from_hand - .39)) from_hand = m, yaw = y;
  }
  const TfpGraftMatrix t = logged_target(.80, yaw, -.15, .3, &from_hand);
  printf("offhand grip: the eased-in grip is %.3f m from the drawn hand\n", from_hand);
  CHECK(from_hand > .3 && from_hand < TFP_OG_SHIFT_M);
  for (int way = 0; way < 2; way++) {
    TfpOffhand s;
    tfp_offhand_reset(&s);
    const Arm base = model();
    Arm a, prev = base;
    double most = 0;
    int frames = 0;
    for (int i = 0; i < 90; i++) {
      const bool in = i < 45;
      a = base;
      const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, in || way == 0 ? &t : NULL, in, 1 / 30.0);
      const double step = fmax(degrees(&a.upper, &prev.upper), fmax(degrees(&a.fore, &prev.fore), degrees(&a.hand, &prev.hand)));
      CHECK(step <= .5 * res.limit_degrees + 1e-3 && res.step_degrees <= .5 * res.limit_degrees + 1e-3); /* half the allowance: 12 degrees */
      if (step > most) most = step;
      if (in && res.reason == TFP_OG_HELD && !frames) frames = i + 1;
      prev = a;
    }
    CHECK(frames > 4 && frames < 30 && !s.active && !memcmp(&a, &base, sizeof a));
    CHECK(most > 11.9 && most < 12.1); /* the measured 12.0: the ease is held back by the budget, not under it by chance */
    printf("offhand grip: eased %s at 33.3 ms frames: on the grip after %d frames, largest joint step %.1f degrees (allowed %.1f)\n",
           way ? "in, then out as the target goes" : "in and out", frames, most, TFP_OG_TURN_DPS / 30);
  }
}
/* The shoulder's top speed: held at 0.9 of the arm (no shoulder move), the grip jumps to 1.149 (a vertical grip, the
 * logged most): the shoulder comes forward by at most 0.6 m/s (0.02 m a 33.3 ms frame) and gets there, the 0.106 m
 * in six frames; then the hand is on the grip. The grip jumping back, the shoulder goes back as fast and no faster. */
/* The grip can seat before the camera reaches its carry position. Keep the
 * wrist seated while the shoulder completes the rest of that motion. */
static void test_fitted_raise_anchor_after_contact(unsigned fps, bool moving_native_shoulder) {
  const double dt = 1.0 / fps;
  double basis[3][3], grip[3];
  tfp_og_identity(basis);
  around(.45, .15, 0, grip);
  TfpGraftMatrix target = target_at(grip, basis);
  TfpOffhand s;
  tfp_offhand_reset(&s);
  s.track_target = s.pinned = s.has_anchor = s.limit_raise_anchor = true;
  s.pace_shoulder = moving_native_shoulder;
  memcpy(s.anchor, SHOULDER, sizeof s.anchor);
  Arm arm;
  CHECK(run(&s, &arm, &target, true, dt, fps).reason == TFP_OG_HELD);
  World previous = world(&arm);
  s.anchor[0] += .12;
  bool limited = false;
  for (unsigned i = 0; i < fps; ++i) {
    arm = model();
    if (moving_native_shoulder) arm.upper.values[13] += (float)(1.4 * fmin((i + 1) * dt, .08));
    TfpOffhandResult result = tfp_offhand_step(&s, &arm.upper, &arm.fore, &arm.hand, &target, true, dt);
    World current = world(&arm);
    limited |= result.raise_anchor_limited;
    CHECK(gap(current.u.p, previous.u.p) <= TFP_OG_SHOULDER_MPS * dt + 1e-5);
    CHECK(gap(current.h.p, grip) < .0005);
    previous = current;
  }
  CHECK(limited && gap(previous.u.p, s.anchor) < .0005);
}

static void test_fitted_raise_into_reach(unsigned fps) {
  const double dt = 1.0 / fps, length = UPPER + LOWER;
  const Arm base = model();
  const World native = world(&base);
  double basis[3][3], grip[3];
  tfp_og_identity(basis);
  around(length * 1.28, 0, 0, grip);
  TfpGraftMatrix target = target_at(grip, basis);
  TfpOffhand s;
  tfp_offhand_reset(&s);
  s.track_target = s.pinned = s.has_anchor = s.limit_raise_anchor = true;
  memcpy(s.anchor, SHOULDER, sizeof s.anchor);
  s.anchor[1] += .16;
  Arm arm;
  Arm previous_arm = base;
  World previous = native;
  unsigned settled_at = 0;
  for (unsigned i = 0; i < fps; ++i) {
    TfpOffhandResult result = run(&s, &arm, &target, true, dt, 1);
    const World current = world(&arm);
    CHECK(gap(current.u.p, previous.u.p) <= TFP_OG_SHOULDER_MPS * dt + 1e-5);
    if (!settled_at) {
      const double limit = TFP_OG_TURN_DPS * dt + .01;
      CHECK(degrees(&arm.upper, &previous_arm.upper) <= limit && degrees(&arm.fore, &previous_arm.fore) <= limit &&
            degrees(&arm.hand, &previous_arm.hand) <= limit);
      if (result.reason == TFP_OG_HELD) settled_at = i + 1;
    }
    previous_arm = arm;
    previous = current;
  }
  CHECK(settled_at > 0 && gap(previous.h.p, grip) < .0005);
  printf("offhand grip: a fitted raise acquired from outside reach in %.0f ms at %u FPS\n", 1000.0*settled_at/fps, fps);

  tfp_offhand_reset(&s);
  s.track_target = s.pinned = s.has_anchor = s.limit_raise_anchor = true;
  const double native_reach = gap(native.h.p, SHOULDER);
  for (unsigned i = 0; i < 3; ++i) {
    const double direction = (native.h.p[i] - SHOULDER[i]) / native_reach;
    s.anchor[i] = SHOULDER[i] + .16 * direction;
    grip[i] = SHOULDER[i] + length * 1.45 * direction;
  }
  target = target_at(grip, basis);
  CHECK(run(&s, &arm, &target, true, dt, fps).reason == TFP_OG_OUT_OF_REACH);
  CHECK(!memcmp(&arm, &base, sizeof arm));
}

static void test_shared_fitted_reach_step(void) {
  const double dt = 1.0 / 120;
  double basis[3][3], grip[3];
  tfp_og_identity(basis);
  around(.45, .15, 0, grip);
  TfpGraftMatrix target = target_at(grip, basis);
  TfpOffhand s;
  tfp_offhand_reset(&s);
  s.pinned = s.has_anchor = true;
  memcpy(s.anchor, SHOULDER, sizeof s.anchor);
  Arm arm;
  CHECK(run(&s, &arm, &target, true, dt, 120).reason == TFP_OG_HELD);

  /* The bolt action turns the grip while its support elbow is still
   * catching up. Both joints should advance by the same share. */
  double previous[3][3][3];
  memcpy(previous, s.o, sizeof previous);
  around(.46, .47, .04, grip);
  rotation((double[]){1, 0, 0}, .4, basis);
  target = target_at(grip, basis);
  s.share_reach_progress = true;
  CHECK(run(&s, &arm, &target, true, dt, 1).reason == TFP_OG_EASING);
  double needed[3], largest = 0;
  for (unsigned j = 0; j < 3; ++j) {
    needed[j] = tfp_og_angle(previous[j], s.full[j]);
    largest = fmax(largest, needed[j]);
  }
  const double limit = TFP_OG_TURN_DPS * dt * TFP_OG_PI / 180;
  CHECK(largest > 1.25 * limit && fmin(needed[0], needed[1]) < .85 * largest);
  for (unsigned j = 0; j < 3; ++j)
    CHECK(fabs(tfp_og_angle(previous[j], s.o[j]) - needed[j] * limit / largest) < 1e-6);

  CHECK(run(&s, &arm, &target, true, dt, 120).reason == TFP_OG_HELD);
  const World placed = world(&arm);
  CHECK(gap(placed.h.p, grip) < .0005);
}

static void test_shoulder_speed(void) {
  TfpOffhand s;
  tfp_offhand_reset(&s);
  Arm a;
  const TfpGraftMatrix near = logged_target(.90, .25, -.15, .3, NULL), far = logged_target(1.149, .25, -.15, .3, NULL);
  CHECK(run(&s, &a, &near, true, 1 / 30.0, 30).reason == TFP_OG_HELD && s.shift[0] == 0 && s.shift[1] == 0 && s.shift[2] == 0);
  const double lack = (UPPER + LOWER) * (1.149 - TFP_OG_STRETCH);
  for (int way = 0; way < 2; way++) {
    double last = way ? lack : 0, most = 0;
    int there = 0;
    for (int i = 0; i < 30; i++) {
      const TfpOffhandResult res = run(&s, &a, way ? &near : &far, true, 1 / 30.0, 1);
      const double moved = fabs(res.shoulder_m - last);
      CHECK(moved <= .02 + 1e-6);
      if (res.shoulder_limited) CHECK(res.cut && fabs(moved - .02) < 1e-6);
      if (fabs(moved - .02) < 1e-6) CHECK(res.shoulder_limited);
      CHECK(!res.endpoint_limited);
      if (moved > most) most = moved;
      last = res.shoulder_m;
      if (!there && fabs(res.shoulder_m - (way ? 0 : lack)) < 1e-5) there = i + 1;
    }
    CHECK(there >= 6 && there <= 8 && most > .0199);
    CHECK(run(&s, &a, way ? &near : &far, true, 1 / 30.0, 1).reason == TFP_OG_HELD);
    printf("offhand grip: the grip jumping %s: the shoulder moves at most %.4f m a 33.3 ms frame, %s after %d frames\n",
           way ? "back to 0.9 of the arm" : "from 0.9 to 1.149 of the arm", most, way ? "back" : "0.106 m forward", there);
  }
}
static void test_reload_wrist_turn_in_grip_space(void) {
  const double id[3][3] = {{1,0,0},{0,1,0},{0,0,1}}, zero[3] = {0}, axis[3] = {0,1,0};
  const Arm base = model();
  TfpGraftMatrix arm[] = {base.upper, base.fore, base.hand};
  TfpGraftMatrix grip = matrix(id, zero);
  TfpOffhand s = {0};
  const double dt = 1. / 30, step = 200 * dt;
  CHECK(!tfp_og_present_carry_wrist(&s, arm, &grip, dt, .040));
  /* Turn the entire mount together. Even a zero-time draw should follow it. */
  double r[3][3];
  rotation(axis, .43, r);
  grip = matrix(r, zero);
  arm[0] = tfp_graft_product(&base.upper, &grip);
  CHECK(!tfp_og_present_carry_wrist(&s, arm, &grip, dt, .040));
  CHECK(!memcmp(&arm[2], &base.hand, sizeof base.hand));
  /* An independent turn at the wrist is paced and leaves both bones in place. */
  const TfpGraftMatrix turn = matrix(r, zero);
  const TfpGraftMatrix target = tfp_graft_product(&turn, &base.hand);
  arm[2] = target;
  const TfpGraftMatrix upper = arm[0];
  CHECK(tfp_og_present_carry_wrist(&s, arm, &grip, dt, .040));
  CHECK(fabs(degrees(&base.hand, &arm[2]) - step) < .002);
  CHECK(!memcmp(&arm[2].values[12], &target.values[12], 4*sizeof(float)));
  CHECK(!memcmp(arm, &upper, sizeof upper) && !memcmp(&arm[1], &base.fore, sizeof base.fore));
  TfpOffhand close = s;
  TfpGraftMatrix landing[] = {arm[0], arm[1], target};
  CHECK(tfp_og_present_carry_wrist(&close, landing, &grip, dt, .015));
  CHECK(degrees(&base.hand, &landing[2]) > 2 * step);
  landing[2] = target;
  CHECK(!tfp_og_present_carry_wrist(&close, landing, &grip, dt, 0));
  CHECK(!memcmp(&landing[2], &target, sizeof target));
  const TfpGraftMatrix previous = arm[2];
  arm[2] = target;
  CHECK(tfp_og_present_carry_wrist(&s, arm, &grip, 0, .040));
  CHECK(degrees(&previous, &arm[2]) < .04);
  for (unsigned i = 0; i < 4; ++i) {
    arm[2] = target;
    tfp_og_present_carry_wrist(&s, arm, &grip, dt, .040);
  }
  CHECK(!memcmp(&arm[2], &target, sizeof target));
}
static void test_shoulder_reload_landing(void) {
  TfpOffhand s;
  tfp_offhand_reset(&s);
  Arm a;
  const double seconds = 1.0 / 30;
  const TfpGraftMatrix near = logged_target(.90, .25, -.15, .3, NULL);
  const TfpGraftMatrix far = logged_target(1.149, .25, -.15, .3, NULL);
  CHECK(run(&s, &a, &near, true, seconds, 30).reason == TFP_OG_HELD);
  /* Returning from the magazine can still be blending even after the
   * native wrist has reached carry. Compare that stretch of the reach
   * against an ordinary acquisition from the same partially released arm. */
  TfpOffhand ordinary = s;
  run(&ordinary, &a, NULL, false, seconds, 2);
  TfpOffhand landing = ordinary;
  landing.native_carry_return = true;
  bool limited_during_blend = false, shoulder_advanced = false;
  for (unsigned frame = 0; frame < 20; ++frame) {
    Arm plain;
    const TfpOffhandResult control = run(&ordinary, &plain, &far, true, seconds, 1);
    const TfpOffhandResult observed = run(&landing, &a, &far, true, seconds, 1);
    if (control.weight >= 1) break;
    CHECK(observed.weight == control.weight);
    if (control.weight <= .5f) CHECK(!memcmp(&a, &plain, sizeof a));
    if (control.weight > .5f && observed.shoulder_m > control.shoulder_m + 1e-5)
      shoulder_advanced = true;
    limited_during_blend |= control.shoulder_limited;
  }
  CHECK(limited_during_blend && shoulder_advanced);
  s.native_carry_return = true;
  TfpOffhandResult reached = run(&s, &a, &far, true, seconds, 1);
  CHECK(reached.shoulder_limited && reached.shoulder_m > TFP_OG_SHOULDER_MPS * seconds);
  CHECK(reached.shoulder_m < .5 * (TFP_OG_SHOULDER_MPS + TFP_OG_RELEASE_MPS) * seconds);
  const double first_step = reached.shoulder_m;
  reached = run(&s, &a, &far, true, seconds, 1);
  CHECK(reached.shoulder_m - first_step > first_step);
  CHECK(reached.shoulder_m - first_step < TFP_OG_RELEASE_MPS * seconds);
  s.native_carry_return = false;
  TfpOffhandResult next = run(&s, &a, &far, true, seconds, 1);
  CHECK(next.shoulder_limited && fabs(next.shoulder_m - reached.shoulder_m - TFP_OG_SHOULDER_MPS * seconds) < 1e-6);
}
/* The harness records at 30 FPS. Faster rendering should preserve elapsed
 * time to the fitted shoulder position and the same per-second speed limit. */
static void test_reload_landing_frame_rates(void) {
  const TfpGraftMatrix near = logged_target(.90, .25, -.15, .3, NULL);
  const TfpGraftMatrix far = logged_target(1.149, .25, -.15, .3, NULL);
  const double target_shift = (UPPER + LOWER) * (1.149 - TFP_OG_STRETCH);
  double earliest = 1, latest = 0;
  for (int fps = 30; fps <= 120; fps *= 2) {
    TfpOffhand s;
    Arm a;
    tfp_offhand_reset(&s);
    const double dt = 1.0 / fps;
    CHECK(run(&s, &a, &near, true, dt, fps).reason == TFP_OG_HELD);
    s.native_carry_return = true;
    double last = 0;
    int frame = 0;
    while (frame < fps && last < target_shift - 1e-5) {
      const double next = run(&s, &a, &far, true, dt, 1).shoulder_m;
      CHECK(next >= last - 1e-6 && next <= target_shift + 1e-5);
      CHECK(next - last <= .5 * (TFP_OG_SHOULDER_MPS + TFP_OG_RELEASE_MPS) * dt + 1e-6);
      last = next;
      ++frame;
    }
    CHECK(fabs(last - target_shift) < 1e-5);
    earliest = fmin(earliest, frame * dt);
    latest = fmax(latest, frame * dt);
  }
  CHECK(latest - earliest <= 1.0 / 30 + 1e-6);
}
/* Held while the body's arm jitters 20 degrees a frame, between 10 and 30 degrees from its pose, at 8.3 ms frames (a
 * body whose left arm follows the grip as the view turns): the drawn hand stays on the grip, the bones point where the
 * reach puts them, and the twist about
 * each follows the body's at 90 degrees a second at most, so a written joint turns by under a degree a frame (the
 * allowance is 6). When the body's arm is still again, the arm comes back to the reach of a hold that never saw the
 * jitter: the twist is the body's, nothing of the jitter is kept. */
static void test_held_body_moves(void) {
  TfpOffhand s, calm;
  tfp_offhand_reset(&s), tfp_offhand_reset(&calm);
  const TfpGraftMatrix t = logged_target(.80, .25, -.15, .3, NULL);
  const double p[3] = {t.values[12], t.values[13], t.values[14]};
  Arm a, prev, still;
  run(&s, &a, &t, true, 1 / 120.0, 120);
  run(&calm, &still, &t, true, 1 / 120.0, 240);
  prev = a;
  double most = 0, body = 0;
  for (int i = 0; i < 60; i++) {
    Arm moved = model();
    double r[3][3], u[3][3], turned[3][3];
    const double axis[3] = {.3, -.2, 1};
    rotation(axis, (i % 2 ? 30 : 10) * TFP_OG_PI / 180, r);
    const TfpOgFrame f = tfp_og_frame(&moved.upper);
    memcpy(u, f.r, sizeof u);
    tfp_og_rmul(u, r, turned);
    moved.upper = matrix(turned, f.p);
    a = moved;
    const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 120.0);
    const World w = world(&a);
    CHECK(res.reason == TFP_OG_HELD && gap(w.h.p, p) < 1e-4);
    const double step = fmax(degrees(&a.upper, &prev.upper), fmax(degrees(&a.fore, &prev.fore), degrees(&a.hand, &prev.hand)));
    CHECK(step < 1.0 && fabs(res.step_degrees - step) < 1e-3);
    if (i) CHECK(res.body_degrees > 19.9 && res.body_degrees < 20.1);
    if (step > most) most = step;
    if (res.body_degrees > body) body = res.body_degrees;
    prev = a;
  }
  /* still again: back on the calm hold's arm within a quarter of a second (each joint's twist under 20 degrees away) */
  int back = 0;
  for (int i = 0; i < 120; i++) {
    a = model();
    const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 120.0);
    CHECK(res.reason == TFP_OG_HELD && res.to_target_m < 1e-4);
    const double off = fmax(degrees(&a.upper, &still.upper), fmax(degrees(&a.fore, &still.fore), degrees(&a.hand, &still.hand)));
    if (off < 1e-3 && !back) back = i + 1;
  }
  CHECK(back > 0 && back <= 30);
  printf("offhand grip: held while the body's arm swings %.1f degrees a frame: largest written joint step %.2f degrees (allowed %.1f); "
         "still again, on the calm hold's arm after %d frames\n", body, most, TFP_OG_TURN_DPS / 120, back);
}
/* A long hold (review of round 26): the grip circles a small loop against the shoulder, once a second at 30 frames a
 * second (walking sway, breathing, the view turning), for thousands of loops while held. Each written joint's turn
 * against the body's own rotation for it stays where it was after the first loop: the twist about each bone is
 * anchored to the body's, not carried over from frame to frame (where every loop leaves a little twist behind, the
 * elbow and wrist wind up while the hand stays on the grip). Loops of 1 and 3 cm, at 0.8 and 1.05 of the arm. */
static void test_long_hold(void) {
  static const double loops[2] = {.01, .03}, shares[2] = {.80, 1.05};
  const int per = 30, cycles = 3000;
  for (unsigned k = 0; k < 4; k++) {
    const double amp = loops[k & 1], share = shares[k >> 1];
    double c[3], r[3][3];
    const double z[3] = {0, 0, 1};
    around((UPPER + LOWER) * share, .25, -.15, c);
    rotation(z, .3, r);
    TfpOffhand s;
    tfp_offhand_reset(&s);
    const Arm base = model();
    Arm a = base;
    double first[3] = {0, 0, 0}, drift = 0, off = 0;
    for (int cyc = 0; cyc <= cycles; cyc++) {
      for (int i = 0; i < per; i++) {
        const double ph = 2 * TFP_OG_PI * i / per, p[3] = {c[0] + amp * cos(ph), c[1], c[2] + amp * sin(ph)};
        const TfpGraftMatrix t = target_at(p, r);
        a = base;
        const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 30.0);
        if (cyc >= 1) {
          CHECK(res.reason == TFP_OG_HELD);
          if (res.to_target_m > off) off = res.to_target_m;
        }
      }
      const double now[3] = {degrees(&a.upper, &base.upper), degrees(&a.fore, &base.fore), degrees(&a.hand, &base.hand)};
      if (cyc == 1) memcpy(first, now, sizeof first);
      else if (cyc > 1)
        for (unsigned j = 0; j < 3; j++) drift = fmax(drift, fabs(now[j] - first[j]));
    }
    printf("offhand grip: held %d loops of %.0f cm at %.2f of the arm: the joints against the body's %.2f / %.2f / %.2f degrees after the first, "
           "drifted at most %.3f degrees; the hand at most %.5f m from the grip\n",
           cycles, amp * 100, share, first[0], first[1], first[2], drift, off);
    CHECK(drift < .5 && off < 1e-4);
  }
}

/* ---- the hand closed on an attachment's grip (src/grip_fingers.h; round 36b, B of the Adjudicator diagnosis) ----
 * A map like the drive's (joint i is rig node 10 + i), the rig's finger names and parents as fp_cha_avatar has them, and
 * finger locals that are nearly flat: each turned a little about its own +Y, with some splay about Z. */
static const uint32_t FINGER_NAMES[15] = {0x7a19e054, 0xd5371e86, 0x30545cb9, 0x7881f640, 0x2db8f964, 0xa2917eea, 0xe4767875, 0xda6cc994,
                                          0x83e16077, 0xc7d1ff28, 0xb15bab98, 0x6cd7940d, 0xb7d89ff0, 0xc2235d63, 0xdf1f5d92};
static void finger_map(TfpGraft *g, uint32_t fn[TFP_GRAFT_RIG_NODES]) {
  memset(g, 0, sizeof *g), memset(fn, 0, TFP_GRAFT_RIG_NODES * 4);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) g->fp[i] = i < 40 ? 10 + i : i == 40 ? 58 : 8, g->parent[i] = 7;
  g->parent[2] = 10, g->parent[3] = 12; /* l_elbow, l_hand */
  for (unsigned f = 0; f < 5; f++)
    for (unsigned k = 0; k < 3; k++) {
      const unsigned node = 14 + 3 * f + k;
      fn[node] = FINGER_NAMES[3 * f + k], g->parent[node - 10] = k ? node - 1 : 13;
    }
}
static TfpGraftLocal finger_local(double curl_degrees, double splay_degrees, unsigned n) {
  double r[3][3];
  const double z[3] = {0, 0, 1};
  rotation(z, splay_degrees * TFP_OG_PI / 180, r);
  tfp_og_turn_rows(r, r[1], curl_degrees * TFP_OG_PI / 180);
  const double p[3] = {.03 + .001 * n, .002 * n, -.001 * n};
  TfpGraftLocal l = {.preserved = {1, 1, 1, (float)n}};
  const TfpGraftMatrix m = matrix(r, p);
  tfp_graft_set_local(&l, &m);
  return l;
}
static double local_curl(const TfpGraftLocal *l) { return tfp_gf_curl(l) * 180 / TFP_OG_PI; }
static void test_fingers(void) {
  TfpGraft g;
  uint32_t fn[TFP_GRAFT_RIG_NODES];
  TfpGripFingers fingers;
  finger_map(&g, fn);
  CHECK(tfp_grip_fingers_find(&g, fn, &fingers));
  for (unsigned f = 0; f < TFP_GF_FINGERS; f++)
    for (unsigned k = 0; k < 3; k++) CHECK(g.fp[fingers.joint[f][k]] == 14 + 3 * f + k);
  CHECK(g.fp[fingers.joint[TFP_GF_MIDDLE][0]] == 20 && g.fp[fingers.joint[TFP_GF_INDEX][1]] == 24 && g.fp[fingers.joint[TFP_GF_THUMB][0]] == 26);
  /* a name missing or a finger hung on another bone: no fingers (nothing is closed) */
  fn[21] ^= 1;
  CHECK(!tfp_grip_fingers_find(&g, fn, &fingers) && !fingers.ok);
  fn[21] ^= 1, g.parent[23 - 10] = 12;
  CHECK(!tfp_grip_fingers_find(&g, fn, &fingers));
  g.parent[23 - 10] = 13;
  CHECK(tfp_grip_fingers_find(&g, fn, &fingers));
  TfpGraftLocal open[TFP_GRAFT_JOINTS], l[TFP_GRAFT_JOINTS];
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) open[i] = finger_local(i == 18 - 10 ? 85 : 10, i % 3 ? 0 : 12, i);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) CHECK(fabs(local_curl(&open[i]) - (i == 18 - 10 ? 85 : 10)) < 1e-3);
  /* weight 0: nothing; weight 1: each finger joint at its finger's grip curl, also one the body curls further (ring
   * joint 2, at 85: it would go into the handle); thumb joint 1 the body's, joints 2 and 3 the body's plus the turn; only
   * rotations about each bone's own +Y; positions and the rest of each record kept */
  memcpy(l, open, sizeof l);
  tfp_grip_fingers_close(&fingers, l, 0, TFP_GF_THUMB_WRAPPED);
  CHECK(!memcmp(l, open, sizeof l));
  for (unsigned half = 0; half < 2; half++) {
    const double w = half ? .5 : 1;
    memcpy(l, open, sizeof l);
    tfp_grip_fingers_close(&fingers, l, w, TFP_GF_THUMB_WRAPPED);
    for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) {
      const unsigned node = g.fp[i];
      const bool finger = node >= 14 && node <= 25, thumb = node >= 27 && node <= 28;
      CHECK(!memcmp(l[i].position, open[i].position, 12) && !memcmp(l[i].preserved, open[i].preserved, 16));
      if (!finger && !thumb) { CHECK(!memcmp(&l[i], &open[i], 64)); continue; } /* thumb joint 1 too */
      const double was = local_curl(&open[i]);
      const double want = finger ? was + (tfp_gf_curl_degrees[(node - 14) / 3] - was) * w : was + TFP_GF_THUMB_TURN_DEGREES * w;
      CHECK(fabs(local_curl(&l[i]) - want) < 1e-3);
      const TfpGraftMatrix a = tfp_graft_local_matrix(&l[i]), b = tfp_graft_local_matrix(&open[i]);
      for (unsigned j = 0; j < 3; j++) CHECK(fabsf(a.values[4 + j] - b.values[4 + j]) < 1e-6f); /* the bone's +Y: the axis it turned about */
      CHECK(tfp_graft_rigid(&a));
    }
  }
  CHECK(local_curl(&l[18 - 10]) < 85); /* opened towards the grip's */
  /* no fingers found: nothing */
  TfpGripFingers none = {0};
  memcpy(l, open, sizeof l);
  tfp_grip_fingers_close(&none, l, 1, TFP_GF_THUMB_WRAPPED);
  CHECK(!memcmp(l, open, sizeof l));
  /* the drawn curl: the angle between the X axes of two world matrices */
  double r[3][3];
  const double y[3] = {0, 1, 0}, at[3] = {0, 0, 0};
  rotation(y, 65 * TFP_OG_PI / 180, r);
  const TfpGraftMatrix id = matrix((double[3][3]){{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, at), turned = matrix(r, at);
  CHECK(fabs(tfp_gf_x_degrees(&id, &turned) - 65) < 1e-3);
  printf("fingers: pinky, ring, middle, index at %.0f, %.0f, %.0f, %.0f degrees a joint about each bone's own +Y (thumb joints 2 and 3 "
         "+%.0f, joint 1 the body's); half way at weight 0.5; positions kept\n",
         tfp_gf_curl_degrees[0], tfp_gf_curl_degrees[1], tfp_gf_curl_degrees[2], tfp_gf_curl_degrees[3], TFP_GF_THUMB_TURN_DEGREES);
}

/* Round 36b (the independent check of the grip): the fingers on fp_cha_avatar's own bind pose, the hand on the standard
 * vertical grip's node (the reach gives the wrist the node's place and turn), in the hand's frame. The handle is a cylinder
 * 4.6 cm across along the node's Y; a fingertip is the third joint plus 2.5 cm along its X (the checker's measure). */
static void bind_locals(TfpGraft *g, uint32_t fn[TFP_GRAFT_RIG_NODES], TfpGraftLocal locals[TFP_GRAFT_JOINTS]) {
  memset(g, 0, sizeof *g), memset(fn, 0, TFP_GRAFT_RIG_NODES * 4), memset(locals, 0, TFP_GRAFT_JOINTS * sizeof *locals);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) g->fp[i] = i < 40 ? 10 + i : i == 40 ? 58 : 8, g->parent[i] = 7;
  g->parent[2] = 10, g->parent[3] = 12;
  for (unsigned n = FP_HAND_FIRST; n <= FP_HAND_LAST; n++) {
    fn[n] = fp_hand_name[n - FP_HAND_FIRST], g->parent[n - 10] = fp_hand_parent[n - FP_HAND_FIRST];
    if (n == FP_HAND_FIRST) continue;
    TfpGraftMatrix w, p;
    memcpy(w.values, fp_hand_world[n - FP_HAND_FIRST], 64);
    memcpy(p.values, fp_hand_world[fp_hand_parent[n - FP_HAND_FIRST] - FP_HAND_FIRST], 64);
    const TfpGraftMatrix l = tfp_graft_relative(&w, &p);
    tfp_graft_set_local(&locals[n - 10], &l);
  }
}
/* nodes 13 to 28 in the hand's frame (the hand the identity) */
static void bind_hand_frame(const TfpGraftLocal locals[TFP_GRAFT_JOINTS], TfpGraftMatrix w[FP_HAND_LAST + 1]) {
  w[FP_HAND_FIRST] = (TfpGraftMatrix){.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  for (unsigned n = FP_HAND_FIRST + 1; n <= FP_HAND_LAST; n++) {
    const TfpGraftMatrix l = tfp_graft_local_matrix(&locals[n - 10]);
    w[n] = tfp_graft_product(&l, &w[fp_hand_parent[n - FP_HAND_FIRST]]);
  }
}
static void bind_tip(const TfpGraftMatrix *third, double out[3]) {
  for (unsigned j = 0; j < 3; j++) out[j] = third->values[12 + j] + .025 * third->values[j];
}
/* the handle's axis in the hand's frame: a point (the box's centre) and its direction; half its length */
static void vgrip_axis(double at[3], double dir[3], double *half) {
  double ax[3][3], c[3];
  for (unsigned i = 0; i < 3; i++) {
    const double n = tfp_og_len(vgrip_node_axes[i]);
    for (unsigned j = 0; j < 3; j++) ax[i][j] = vgrip_node_axes[i][j] / n;
  }
  for (unsigned j = 0; j < 3; j++) c[j] = (vgrip_handle_min[j] + vgrip_handle_max[j]) / 2 - vgrip_node_origin[j];
  for (unsigned i = 0; i < 3; i++) at[i] = tfp_og_dot(c, ax[i]), dir[i] = ax[i][2]; /* the gun's Z in the node's axes */
  const double n = tfp_og_len(dir);
  for (unsigned i = 0; i < 3; i++) dir[i] /= n;
  *half = (vgrip_handle_max[2] - vgrip_handle_min[2]) / 2;
}
static double vgrip_dist(const double p[3], double *along) {
  double at[3], dir[3], half, q[3];
  vgrip_axis(at, dir, &half);
  for (unsigned j = 0; j < 3; j++) q[j] = p[j] - at[j];
  const double t = tfp_og_dot(q, dir);
  if (along) *along = t;
  for (unsigned j = 0; j < 3; j++) q[j] -= t * dir[j];
  return tfp_og_len(q);
}
static void test_fitted_liberator_thumb(void) {
  TfpGraft g;
  uint32_t names[TFP_GRAFT_RIG_NODES];
  TfpGraftLocal bind[TFP_GRAFT_JOINTS], stock[TFP_GRAFT_JOINTS], fitted[TFP_GRAFT_JOINTS];
  TfpGripFingers fingers;
  bind_locals(&g, names, bind);
  CHECK(tfp_grip_fingers_find(&g, names, &fingers));
  const unsigned base = fingers.joint[TFP_GF_THUMB][0];
  for (unsigned style = TFP_GF_THUMB_WRAPPED; style <= TFP_GF_THUMB_STRAIGHT; ++style) {
    for (unsigned step = 0; step <= 4; ++step) {
      const double weight = step * .25;
      memcpy(stock, bind, sizeof stock);
      memcpy(fitted, bind, sizeof fitted);
      fingers.wrapped_liberator_grip = false;
      tfp_grip_fingers_close(&fingers, stock, weight, style);
      fingers.wrapped_liberator_grip = true;
      tfp_grip_fingers_close(&fingers, fitted, weight, style);
      for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i) {
        if (i != base || style == TFP_GF_THUMB_STRAIGHT || !step) {
          CHECK(!memcmp(&stock[i], &fitted[i], sizeof stock[i]));
          continue;
        }
        const TfpGraftMatrix a = tfp_graft_local_matrix(&stock[i]), b = tfp_graft_local_matrix(&fitted[i]);
        /* At quarter weights the release curve visits 7/27, 20/27, then its full hold. */
        const double expected[] = {0, 7.0 / 27, 20.0 / 27, 1, 1};
        const double angle = 24 * TFP_OG_PI / 180 * expected[step];
        for (unsigned axis = 0; axis < 3; ++axis) {
          const float *old = &a.values[4 * axis], *now = &b.values[4 * axis];
          /* Resolve the original and swung bases into the swing plane
           * (X and Y+Z) and the preserved hinge axis (Y-Z). */
          const double k = sqrt(.5), across = k * (old[1] + old[2]);
          CHECK(fabs(now[0] - (cos(angle) * old[0] + sin(angle) * across)) < 1e-5);
          CHECK(fabs(k * (now[1] + now[2]) - (cos(angle) * across - sin(angle) * old[0])) < 1e-5);
          CHECK(fabs((now[1] - now[2]) - (old[1] - old[2])) < 1e-5);
        }
        CHECK(!memcmp(a.values + 12, b.values + 12, 3 * sizeof(float)));
      }
    }
  }
}
static void test_standard_vertical_grasp(void) {
  TfpGraft map;
  uint32_t names[TFP_GRAFT_RIG_NODES];
  TfpGraftLocal bind[TFP_GRAFT_JOINTS], pose[TFP_GRAFT_JOINTS];
  TfpGripFingers fingers;
  bind_locals(&map, names, bind);
  CHECK(tfp_grip_fingers_find(&map, names, &fingers));
  fingers.fitted_grasp = true;
  for (unsigned step = 0; step <= 4; ++step) {
    memcpy(pose, bind, sizeof pose);
    tfp_grip_fingers_close(&fingers, pose, step * .25, TFP_GF_THUMB_WRAPPED);
    if (!step) CHECK(!memcmp(pose, bind, sizeof pose));
    for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
      for (unsigned joint = 0; joint < 3; ++joint) {
        const unsigned i = fingers.joint[digit][joint];
        CHECK(!memcmp(pose[i].position, bind[i].position, sizeof bind[i].position));
        CHECK(!memcmp(pose[i].preserved, bind[i].preserved, sizeof bind[i].preserved));
        const TfpGraftMatrix m = tfp_graft_local_matrix(&pose[i]);
        CHECK(tfp_graft_rigid(&m));
        if (step == 4) CHECK(!memcmp(pose[i].basis, tfp_vertical_grip_digit[3 * digit + joint], sizeof pose[i].basis));
      }
  }
}

static void test_fingers_on_bind(void) {
  TfpGraft g;
  uint32_t fn[TFP_GRAFT_RIG_NODES];
  TfpGraftLocal bind[TFP_GRAFT_JOINTS];
  TfpGripFingers fingers;
  bind_locals(&g, fn, bind);
  CHECK(tfp_grip_fingers_find(&g, fn, &fingers));
  double at[3], dir[3], half;
  vgrip_axis(at, dir, &half);
  CHECK(fabs(dir[1]) > .99 && fabs(vgrip_handle_max[0] - vgrip_handle_min[0] - .046) < 1e-9); /* along the hand's Y; 4.6 cm */
  const unsigned thumb[3] = {26, 27, 28};
  double tip_least = 1, tip_most = 0, bone_least = 1, thumb_y[3];
  static const double weights[3] = {0, .5, 1};
  for (unsigned wi = 0; wi < 3; wi++) {
    TfpGraftLocal l[TFP_GRAFT_JOINTS];
    TfpGraftMatrix w[FP_HAND_LAST + 1];
    memcpy(l, bind, sizeof l);
    tfp_grip_fingers_close(&fingers, l, weights[wi], TFP_GF_THUMB_WRAPPED);
    bind_hand_frame(l, w);
    /* the thumb: joint 1 the body's; its tip on the thumb's side of the palm (beyond the index knuckle, away from the
     * pinky), never inside the handle, and not swept across the hand (bind: tip at y -0.086, index knuckle -0.033) */
    CHECK(!memcmp(&l[thumb[0] - 10], &bind[thumb[0] - 10], sizeof l[0]));
    double t[3];
    bind_tip(&w[thumb[2]], t);
    thumb_y[wi] = t[1];
    CHECK(t[1] < w[23].values[13] - .01);
    CHECK(vgrip_dist(t, NULL) >= .020);
    for (unsigned k = 1; k < 3; k++) /* joints 2 and 3: the body's own curl and a share of the turn */
      CHECK(fabs((tfp_gf_curl(&l[thumb[k] - 10]) - tfp_gf_curl(&bind[thumb[k] - 10])) * 180 / TFP_OG_PI - TFP_GF_THUMB_TURN_DEGREES * weights[wi]) < 1e-3);
    /* the four fingers: closed, the tips round the handle's surface, no bone through it */
    for (unsigned f = TFP_GF_PINKY; f <= TFP_GF_INDEX; f++) {
      const unsigned n1 = 14 + 3 * f;
      double p[4][3], along;
      for (unsigned k = 0; k < 3; k++)
        for (unsigned j = 0; j < 3; j++) p[k][j] = w[n1 + k].values[12 + j];
      bind_tip(&w[n1 + 2], p[3]);
      for (unsigned s = 0; s < 3; s++)
        for (unsigned u = 0; u <= 10; u++) {
          double q[3];
          for (unsigned j = 0; j < 3; j++) q[j] = p[s][j] + (p[s + 1][j] - p[s][j]) * u / 10;
          const double d = vgrip_dist(q, NULL);
          CHECK(d >= .020);
          if (weights[wi] == 1) bone_least = fmin(bone_least, d);
        }
      const double tip = vgrip_dist(p[3], &along);
      if (weights[wi] == 1) {
        CHECK(tip >= .020 && tip <= .035 && fabs(along) < half);
        tip_least = fmin(tip_least, tip), tip_most = fmax(tip_most, tip);
      }
    }
  }
  CHECK(fabs(thumb_y[0] + .086) < .001); /* the checker's bind thumb tip */
  printf("fingers on fp_cha_avatar's bind pose, on the vertical grip's node: tips %.1f to %.1f cm from the handle's axis "
         "(radius 2.3), no bone nearer than %.1f cm; thumb tip y %.3f / %.3f / %.3f m at weight 0 / 0.5 / 1 (joint 1 the body's)\n",
         tip_least * 100, tip_most * 100, bone_least * 100, thumb_y[0], thumb_y[1], thumb_y[2]);
}

/* Round 68: the hand's pose from the grip's axis and the gun's (src/grip_pose.h), on the standard vertical grip's node as
 * filediver and the game have it in the gun's frame. */
static TfpGraftMatrix gp_matrix(const double rows[3][3], const double at[3]) {
  TfpGraftMatrix m = {0};
  for (unsigned i = 0; i < 3; i++) {
    const double n = tfp_og_len(rows[i]);
    for (unsigned j = 0; j < 3; j++) m.values[4 * i + j] = (float)(rows[i][j] / n);
    m.values[12 + i] = (float)at[i];
  }
  m.values[15] = 1;
  return m;
}
static double gp_degrees(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  double trace = 0;
  for (unsigned i = 0; i < 3; i++)
    for (unsigned j = 0; j < 3; j++) trace += (double)a->values[4 * i + j] * b->values[4 * i + j];
  const double c = (trace - 1) / 2;
  return acos(c > 1 ? 1 : c < -1 ? -1 : c) * 180 / TFP_OG_PI;
}
static void test_grip_pose(void) {
  /* the vertical grip's node, made rigid (Gram-Schmidt on the dump's rounded rows) */
  double rows[3][3], g[3][3];
  memcpy(rows, vgrip_node_axes, sizeof rows);
  for (unsigned j = 0; j < 3; j++) rows[0][j] /= tfp_og_len(vgrip_node_axes[0]);
  {
    const double along = tfp_og_dot(rows[1], rows[0]);
    for (unsigned j = 0; j < 3; j++) rows[1][j] -= along * rows[0][j];
    const double n = tfp_og_len(rows[1]);
    for (unsigned j = 0; j < 3; j++) rows[1][j] /= n;
    tfp_og_cross(rows[0], rows[1], rows[2]);
  }
  const TfpGraftMatrix node = gp_matrix(rows, vgrip_node_origin);
  CHECK(tfp_graft_rigid(&node));
  /* G: R, F, U within 6 degrees of the gun's X, Y, Z (the handle stands 5.4 degrees off square under the gun) */
  CHECK(tfp_grip_frame(&node, g));
  CHECK(g[0][0] > cos(6 * TFP_OG_PI / 180) && g[1][1] > cos(6 * TFP_OG_PI / 180) && g[2][2] > cos(6 * TFP_OG_PI / 180));
  for (unsigned i = 0; i < 3; i++) CHECK(fabs(tfp_og_len(g[i]) - 1) < 1e-9);
  CHECK(fabs(tfp_og_dot(g[1], g[2])) < 1e-9 && fabs(tfp_og_dot(g[0], g[2])) < 1e-9);
  /* TFP_GRIP_POSE_NODE gives the node's own frame back: K the identity within 0.1 degree and 1 mm */
  const TfpGripPose same = TFP_GRIP_POSE_NODE;
  TfpGraftMatrix k, hand;
  const TfpGraftMatrix identity = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  CHECK(tfp_grip_pose_k(&same, &node, &k) && gp_degrees(&k, &identity) < .1);
  CHECK(fabsf(k.values[12]) < 1e-3f && fabsf(k.values[13]) < 1e-3f && fabsf(k.values[14]) < 1e-3f);
  /* a pose: fingers up the handle, the back of the hand to the gun's left, the wrist 2 cm left and 1 cm up of the node */
  const TfpGripPose up = {{0, 0, 1}, {-1, 0, .3}, {-.02, 0, .01}, {50, 60, 62, 58}, 25};
  CHECK(tfp_grip_pose_hand(&up, &node, &hand) && tfp_graft_rigid(&hand));
  for (unsigned j = 0; j < 3; j++) {
    CHECK(fabs(hand.values[j] - g[2][j]) < 1e-5); /* X = U */
    CHECK(fabs(hand.values[12 + j] - (node.values[12 + j] - .02 * g[0][j] + .01 * g[2][j])) < 1e-5);
  }
  CHECK(fabs(hand.values[8] * g[0][0] + hand.values[9] * g[0][1] + hand.values[10] * g[0][2] + 1) < 1e-5); /* Z made square to X: -R */
  /* K carries the node to the hand in any frame: the node in another frame (turned and moved), K * it = the hand there */
  CHECK(tfp_grip_pose_k(&up, &node, &k));
  {
    const double turn[3][3] = {{.6, .8, 0}, {-.8, .6, 0}, {0, 0, 1}}, at[3] = {1, 2, 3};
    const TfpGraftMatrix other = gp_matrix(turn, at), node_there = tfp_graft_product(&node, &other), hand_there = tfp_graft_product(&hand, &other),
                         made = tfp_graft_product(&k, &node_there);
    CHECK(gp_degrees(&made, &hand_there) < .01);
    for (unsigned j = 0; j < 3; j++) CHECK(fabsf(made.values[12 + j] - hand_there.values[12 + j]) < 1e-4f);
  }
  /* a point of the node's frame (the handle) in the hand's: the same place in the gun's frame */
  {
    double in_hand[3], back[3];
    tfp_grip_pose_in_hand(&k, tfp_gf_handle_at, 1, in_hand);
    for (unsigned j = 0; j < 3; j++) {
      double a = node.values[12 + j], b = hand.values[12 + j];
      for (unsigned i = 0; i < 3; i++) a += tfp_gf_handle_at[i] * node.values[4 * i + j], b += in_hand[i] * hand.values[4 * i + j];
      back[j] = a - b;
    }
    CHECK(tfp_og_len(back) < 1e-5);
    double dir[3];
    tfp_grip_pose_in_hand(&k, tfp_gf_handle_up, 0, dir);
    CHECK(fabs(tfp_og_len(dir) - 1) < 1e-4 && dir[0] > .99); /* up the handle is the hand's X now */
  }
  /* an angled grip: the handle leans 30 degrees forward; the hand leans with it */
  {
    const double c = cos(30 * TFP_OG_PI / 180), s = sin(30 * TFP_OG_PI / 180), lean[3][3] = {{1, 0, 0}, {0, c, s}, {0, -s, c}};
    const TfpGraftMatrix turn = gp_matrix(lean, (double[3]){0, 0, 0}), angled = tfp_graft_product(&node, &turn);
    TfpGraftMatrix hand_angled;
    CHECK(tfp_grip_pose_hand(&up, &angled, &hand_angled));
    const double x[3] = {hand.values[0], hand.values[1], hand.values[2]}, y[3] = {hand_angled.values[0], hand_angled.values[1], hand_angled.values[2]};
    CHECK(fabs(acos(tfp_og_dot(x, y)) * 180 / TFP_OG_PI - 30) < .5);
  }
  /* a handle along the gun is not a foregrip's: no pose */
  {
    const double along[3][3] = {{1, 0, 0}, {0, -1, 0}, {0, 0, -1}};
    const TfpGraftMatrix flat = gp_matrix(along, vgrip_node_origin);
    CHECK(!tfp_grip_frame(&flat, g) && !tfp_grip_pose_k(&up, &flat, &k));
  }
  /* the fingers' targets start at the constants (tfp_grip_fingers_find) */
  {
    TfpGraft gr;
    uint32_t fn[TFP_GRAFT_RIG_NODES];
    TfpGraftLocal bind[TFP_GRAFT_JOINTS];
    TfpGripFingers fingers;
    bind_locals(&gr, fn, bind);
    CHECK(tfp_grip_fingers_find(&gr, fn, &fingers));
    for (unsigned f = 0; f < TFP_GF_THUMB; f++) CHECK(fingers.curl[f] == tfp_gf_curl_degrees[f]);
    CHECK(fingers.thumb_turn == TFP_GF_THUMB_TURN_DEGREES && !memcmp(fingers.handle_at, tfp_gf_handle_at, sizeof fingers.handle_at) &&
          !memcmp(fingers.handle_up, tfp_gf_handle_up, sizeof fingers.handle_up));
  }
  printf("grip pose: G within 6 degrees of the gun's axes on the vertical grip; the node's own pose K = identity; a pose's hand, K in "
         "another frame, the handle carried into the hand's frame, an angled grip's 30-degree lean, a flat handle refused\n");
}

/* Round 42b: the straight thumb (the option "Foregrip thumb: Straight") on the same bind pose and handle. */
static double degrees_between(const double a[3], const double b[3]) {
  double c[3];
  tfp_og_cross(a, b, c);
  return atan2(tfp_og_len(c), tfp_og_dot(a, b)) * 180 / TFP_OG_PI;
}
typedef struct { double tip[3], tip_m, tip_along, chord, last, least_m; bool outside; } Thumb;
/* the thumb of locals `l` against the handle: its tip, the angle of joint 1 to the tip and of the last bone from the
 * handle's axis (up, towards the gun), and whether every point of its bones is outside the handle (4.6 cm across) */
static Thumb thumb_of(const TfpGraftLocal l[TFP_GRAFT_JOINTS]) {
  TfpGraftMatrix w[FP_HAND_LAST + 1];
  double at[3], up[3], half, p[4][3], chord[3];
  Thumb t = {.least_m = 1, .outside = true};
  bind_hand_frame(l, w);
  vgrip_axis(at, up, &half);
  for (unsigned k = 0; k < 3; k++)
    for (unsigned j = 0; j < 3; j++) p[k][j] = w[26 + k].values[12 + j];
  bind_tip(&w[28], p[3]);
  memcpy(t.tip, p[3], sizeof t.tip);
  t.tip_m = vgrip_dist(p[3], &t.tip_along);
  for (unsigned s = 0; s < 3; s++)
    for (unsigned u = 0; u <= 10; u++) {
      double q[3], along;
      for (unsigned j = 0; j < 3; j++) q[j] = p[s][j] + (p[s + 1][j] - p[s][j]) * u / 10;
      const double d = vgrip_dist(q, &along);
      if (fabs(along) <= half) t.least_m = fmin(t.least_m, d), t.outside = t.outside && d >= .023; /* beside the handle, not above its top */
    }
  tfp_og_sub(p[3], p[0], chord);
  const double x[3] = {w[28].values[0], w[28].values[1], w[28].values[2]};
  t.chord = degrees_between(chord, up), t.last = degrees_between(x, up);
  return t;
}
static void test_thumb_straight_on_bind(void) {
  TfpGraft g;
  uint32_t fn[TFP_GRAFT_RIG_NODES];
  TfpGraftLocal bind[TFP_GRAFT_JOINTS], l[TFP_GRAFT_JOINTS], wrapped[TFP_GRAFT_JOINTS];
  TfpGraftMatrix w[FP_HAND_LAST + 1];
  TfpGripFingers fingers;
  bind_locals(&g, fn, bind);
  CHECK(tfp_grip_fingers_find(&g, fn, &fingers));
  { /* the constants are the measured handle: its axis in the hand's frame, up towards the gun */
    double at[3], up[3], half, off[3];
    vgrip_axis(at, up, &half);
    tfp_og_sub(tfp_gf_handle_at, at, off);
    const double along = tfp_og_dot(off, up);
    for (unsigned j = 0; j < 3; j++) off[j] -= along * up[j];
    CHECK(tfp_og_len(off) < .002 && degrees_between(tfp_gf_handle_up, up) < .5 && fabs(tfp_og_len(tfp_gf_handle_up) - 1) < 1e-4);
  }
  bind_hand_frame(bind, w);
  const double knuckle_y = w[23].values[13], axis_x = tfp_gf_handle_at[0];
  const Thumb body = thumb_of(bind);
  CHECK(body.chord > 45 && body.chord < 52 && body.tip_m < .026); /* the body's own: across the handle's top */
  /* weight 0: nothing at all */
  memcpy(l, bind, sizeof l);
  tfp_grip_fingers_close(&fingers, l, 0, TFP_GF_THUMB_STRAIGHT);
  CHECK(!memcmp(l, bind, sizeof l));
  double last_chord = body.chord;
  Thumb full = body;
  for (unsigned step = 1; step <= 4; step++) {
    const double weight = step / 4.;
    memcpy(l, bind, sizeof l), memcpy(wrapped, bind, sizeof wrapped);
    tfp_grip_fingers_close(&fingers, l, weight, TFP_GF_THUMB_STRAIGHT);
    tfp_grip_fingers_close(&fingers, wrapped, weight, TFP_GF_THUMB_WRAPPED);
    /* joints 2 and 3 the body's own, bit for bit; joint 1 turned only (its place and the record's other words kept);
     * the four fingers as with the wrapped thumb */
    CHECK(!memcmp(&l[27 - 10], &bind[27 - 10], 64) && !memcmp(&l[28 - 10], &bind[28 - 10], 64));
    CHECK(memcmp(l[26 - 10].basis, bind[26 - 10].basis, 36) && !memcmp(l[26 - 10].position, bind[26 - 10].position, 12) &&
          !memcmp(l[26 - 10].preserved, bind[26 - 10].preserved, 16));
    const TfpGraftMatrix one = tfp_graft_local_matrix(&l[26 - 10]);
    CHECK(tfp_graft_rigid(&one));
    for (unsigned n = 14; n <= 25; n++) CHECK(!memcmp(&l[n - 10], &wrapped[n - 10], 64));
    for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) if (g.fp[i] < 14 || g.fp[i] > 28) CHECK(!memcmp(&l[i], &bind[i], 64));
    /* on its way: never through the handle, the tip on the thumb's side of the hand (beyond the index knuckle, away from
     * the pinky) and on the near side of the handle's axis; it rises steadily */
    const Thumb t = thumb_of(l);
    CHECK(t.outside && t.tip[1] < knuckle_y - .01 && t.tip[0] < axis_x && t.chord < last_chord);
    last_chord = t.chord, full = t;
  }
  /* there: joint 1 to the tip up along the handle's axis with its lean, the last bone within 25 degrees of it too, the
   * tip well outside the handle (4.6 cm across: 2.3 cm from the axis) and above the hand */
  CHECK(fabs(full.chord - TFP_GF_THUMB_LEAN_DEGREES) < .5 && full.last <= 25);
  CHECK(full.tip_m >= .035 && full.tip_m <= .055 && full.tip_along > body.tip_along && full.tip[1] < knuckle_y - .05);
  /* a body that holds the thumb otherwise (joint 2 curled 30 degrees further, joint 1 swung 25 degrees about the hand's
   * Z): the same end, joints 2 and 3 still its own */
  TfpGraftLocal other[TFP_GRAFT_JOINTS];
  memcpy(other, bind, sizeof other);
  {
    TfpGraftMatrix m = tfp_graft_local_matrix(&other[27 - 10]);
    TfpOgFrame fr = tfp_og_frame(&m);
    double axis[3];
    memcpy(axis, fr.r[1], sizeof axis);
    tfp_og_turn_rows(fr.r, axis, 30 * TFP_OG_PI / 180);
    for (unsigned i = 0; i < 3; i++) for (unsigned j = 0; j < 3; j++) other[27 - 10].basis[3 * i + j] = (float)fr.r[i][j];
    m = tfp_graft_local_matrix(&other[26 - 10]), fr = tfp_og_frame(&m);
    const double z[3] = {0, 0, 1};
    tfp_og_turn_rows(fr.r, z, 25 * TFP_OG_PI / 180);
    for (unsigned i = 0; i < 3; i++) for (unsigned j = 0; j < 3; j++) other[26 - 10].basis[3 * i + j] = (float)fr.r[i][j];
  }
  memcpy(l, other, sizeof l);
  tfp_grip_fingers_close(&fingers, l, 1, TFP_GF_THUMB_STRAIGHT);
  const Thumb o = thumb_of(l);
  CHECK(!memcmp(&l[27 - 10], &other[27 - 10], 64) && !memcmp(&l[28 - 10], &other[28 - 10], 64));
  CHECK(fabs(o.chord - TFP_GF_THUMB_LEAN_DEGREES) < .5 && o.outside && o.tip_m >= .035 && o.tip[1] < knuckle_y - .05 && o.tip[0] < axis_x);
  /* again on the result: already there, nothing more than rounding */
  memcpy(wrapped, l, sizeof l);
  tfp_grip_fingers_close(&fingers, l, 1, TFP_GF_THUMB_STRAIGHT);
  for (unsigned j = 0; j < 9; j++) CHECK(fabsf(l[26 - 10].basis[j] - wrapped[26 - 10].basis[j]) < 1e-5f);
  printf("straight thumb on fp_cha_avatar's bind pose, on the vertical grip's node: joint 1 to the tip %.1f degrees from the handle's axis "
         "(the body's %.1f), the last bone %.1f; the tip %.1f cm from the axis (radius 2.3; the body's %.1f), y %.3f m; joints 2 and 3 the body's\n",
         full.chord, body.chord, full.last, full.tip_m * 100, body.tip_m * 100, full.tip[1]);
}

/* Round 70: the arm hung from an anchor (a shoulder fixed in the camera's frame): the hand ends on the target, the shoulder
 * written at the anchor (plus the stretch's forward move), the reach measured from the anchor; an explicit pole bends the
 * elbow to its side; pose_pole bends it to the side of the pose's own elbow; tfp_og_elbow_at is the elbow the full reach
 * makes. */
static void test_anchor_and_poles(void) {
  const double anchor[3] = {-.15, -.02, -.32};
  for (int n = 0; n < 200; n++) {
    TfpOffhand s;
    tfp_offhand_reset(&s);
    s.has_anchor = true, memcpy(s.anchor, anchor, sizeof anchor);
    s.has_pole = true;
    const double pole[3] = {-.35, -.15, -.92};
    memcpy(s.pole, pole, sizeof pole);
    double p[3], r[3][3];
    const double distance = .2 + rnd() * .4;
    const double yaw = rnd() * 1.2 - .5, pitch = rnd() * 1.0 - .4;
    p[0] = anchor[0] + distance * cos(pitch) * sin(yaw), p[1] = anchor[1] + distance * cos(pitch) * cos(yaw), p[2] = anchor[2] + distance * sin(pitch);
    const World b = world(&(Arm){model().upper, model().fore, model().hand});
    if (gap(p, b.h.p) > TFP_OG_SHIFT_M - .02) { n--; continue; }
    random_rotation(r);
    const TfpGraftMatrix t = target_at(p, r);
    Arm a;
    TfpOffhandResult res = {0};
    const Arm base = model();
    for (int i = 0; i < 120; i++) { /* the shoulder moves SHOULDER_MPS at most: give it the time */
      a = base;
      s.has_anchor = true, s.has_pole = true;
      res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 60.0);
    }
    const World w = world(&a);
    CHECK(res.reason == TFP_OG_HELD && gap(w.h.p, p) < 3e-5);
    double dir[3];
    tfp_og_sub(p, anchor, dir);
    const double dist = tfp_og_len(dir), lack = fmax(0, dist - (UPPER + LOWER) * TFP_OG_STRETCH);
    for (unsigned i = 0; i < 3; i++) dir[i] /= dist;
    double moved[3];
    for (unsigned i = 0; i < 3; i++) moved[i] = anchor[i] + dir[i] * lack;
    CHECK(gap(w.u.p, moved) < 3e-5 && fabs(gap(w.f.p, w.u.p) - UPPER) < 1e-5 && fabs(gap(w.h.p, w.f.p) - LOWER) < 1e-5);
    CHECK(fabs(res.reach_share - dist / (UPPER + LOWER)) < 1e-4);
    /* the elbow on the pole's side of the line, and where tfp_og_elbow_at says */
    double es[3], off[3], e[3];
    tfp_og_sub(w.f.p, w.u.p, es);
    const double along = tfp_og_dot(es, dir);
    for (unsigned i = 0; i < 3; i++) off[i] = es[i] - dir[i] * along;
    CHECK(tfp_og_dot(off, pole) > 0);
    CHECK(tfp_og_elbow_at(anchor, p, UPPER, LOWER, pole, e) && gap(e, w.f.p) < 1e-4);
  }
  { /* far beyond the anchor's reach: refused as out of reach, though the pose's own shoulder is near */
    TfpOffhand s;
    tfp_offhand_reset(&s);
    const double far_anchor[3] = {-2, -2, -2};
    s.has_anchor = true, memcpy(s.anchor, far_anchor, sizeof far_anchor);
    const World b = world(&(Arm){model().upper, model().fore, model().hand});
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const TfpGraftMatrix t = target_at(b.h.p, r);
    Arm a = model();
    const TfpOffhandResult res = tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 60.0);
    CHECK(res.reason == TFP_OG_OUT_OF_REACH);
  }
  { /* pose_pole: the elbow on the pose's own side; the explicit pole goes before it */
    const Arm base = model();
    const World b = world(&base);
    double pose_side[3], dir[3], p[3];
    for (unsigned i = 0; i < 3; i++) p[i] = b.h.p[i] + (i == 0 ? .03 : i == 1 ? .05 : 0); /* near the pose's hand: its elbow well off the line */
    tfp_og_sub(p, b.u.p, dir);
    const double dl = tfp_og_len(dir);
    for (unsigned i = 0; i < 3; i++) dir[i] /= dl;
    tfp_og_sub(b.f.p, b.u.p, pose_side);
    const double pa = tfp_og_dot(pose_side, dir);
    for (unsigned i = 0; i < 3; i++) pose_side[i] -= dir[i] * pa;
    CHECK(tfp_og_len(pose_side) > .2 * gap(b.f.p, b.u.p));
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const TfpGraftMatrix t = target_at(p, r);
    for (int mode = 0; mode < 2; mode++) {
      TfpOffhand s;
      tfp_offhand_reset(&s);
      const double up[3] = {0, 0, 1};
      Arm a;
      for (int i = 0; i < 60; i++) {
        a = base;
        s.pose_pole = true;
        s.has_pole = mode == 1;
        memcpy(s.pole, up, sizeof up);
        tfp_offhand_step(&s, &a.upper, &a.fore, &a.hand, &t, true, 1 / 60.0);
      }
      const World w = world(&a);
      double es[3], off[3];
      tfp_og_sub(w.f.p, w.u.p, es);
      const double along = tfp_og_dot(es, dir);
      for (unsigned i = 0; i < 3; i++) off[i] = es[i] - dir[i] * along;
      if (mode == 0) CHECK(tfp_og_dot(off, pose_side) / (tfp_og_len(off) * tfp_og_len(pose_side)) > .99);
      else CHECK(off[2] > 0);
    }
  }
  printf("offhand grip: the arm hung from an anchor reaches its targets from there; the explicit pole and the pose's own side bend the elbow\n");
}
/* Round 70: the natural hold (src/grip_hold.h): the handle stays where it was in the palm, -X turns towards the elbow about
 * the handle and then across the palm, each by its limit at most; nothing to turn for an elbow straight behind the wrist. */
static void test_natural_hold(void) {
  TfpGraftMatrix node = {{0}};
  for (unsigned i = 0; i < 3; i++) {
    for (unsigned j = 0; j < 3; j++) node.values[4 * i + j] = (float)vgrip_node_axes[i][j];
    node.values[12 + i] = (float)vgrip_node_origin[i];
  }
  node.values[15] = 1;
  { /* make the dumped axes exactly square (the dump is rounded to 3 places) */
    TfpOgFrame f = tfp_og_frame(&node);
    double x[3], y[3], z[3];
    memcpy(x, f.r[0], sizeof x), memcpy(y, f.r[1], sizeof y);
    const double xn = tfp_og_len(x);
    for (unsigned j = 0; j < 3; j++) x[j] /= xn;
    const double xy = tfp_og_dot(x, y);
    for (unsigned j = 0; j < 3; j++) y[j] -= xy * x[j];
    const double yn = tfp_og_len(y);
    for (unsigned j = 0; j < 3; j++) y[j] /= yn;
    tfp_og_cross(x, y, z);
    for (unsigned j = 0; j < 3; j++) node.values[j] = (float)x[j], node.values[4 + j] = (float)y[j], node.values[8 + j] = (float)z[j];
  }
  CHECK(tfp_graft_rigid(&node));
  const TfpOgFrame f0 = tfp_og_frame(&node);
  double c[3];
  for (unsigned j = 0; j < 3; j++) c[j] = f0.p[j] + tfp_gf_handle_at[0] * f0.r[0][j] + tfp_gf_handle_at[1] * f0.r[1][j] + tfp_gf_handle_at[2] * f0.r[2][j];
  const double turn_most = TFP_GRIP_HOLD_TURN_DEGREES * TFP_OG_PI / 180, tilt_most = TFP_GRIP_HOLD_TILT_DEGREES * TFP_OG_PI / 180;
  unsigned free_runs = 0;
  for (int n = 0; n < 500; n++) {
    double elbow[3];
    for (unsigned j = 0; j < 3; j++) elbow[j] = c[j] + (rnd() - .5) * .8;
    if (gap(elbow, c) < .1) { n--; continue; }
    TfpGraftMatrix out;
    double turn, tilt;
    CHECK(tfp_grip_hold_natural(&node, tfp_gf_handle_at, tfp_gf_handle_up, elbow, turn_most, tilt_most, &out, &turn, &tilt));
    CHECK(fabs(turn) <= turn_most + 1e-9 && fabs(tilt) <= tilt_most + 1e-9);
    const TfpOgFrame f = tfp_og_frame(&out);
    double c2[3], to[3], back[3];
    for (unsigned j = 0; j < 3; j++) c2[j] = f.p[j] + tfp_gf_handle_at[0] * f.r[0][j] + tfp_gf_handle_at[1] * f.r[1][j] + tfp_gf_handle_at[2] * f.r[2][j];
    CHECK(gap(c2, c) < 1e-5); /* the handle's point in the palm is where it was */
    tfp_og_sub(elbow, c, to);
    for (unsigned j = 0; j < 3; j++) back[j] = -f.r[0][j];
    const double before = degrees_between((double[3]){-f0.r[0][0], -f0.r[0][1], -f0.r[0][2]}, to), after = degrees_between(back, to);
    CHECK(after <= before + 1e-6);
    if (fabs(tilt) < tilt_most - 1e-6) { /* the slant within its limit: -X on the elbow as seen across the palm (it lies in the palm's plane) */
      const double out_of_palm = asin(fmin(1, fabs(tfp_og_dot(to, f.r[2])) / tfp_og_len(to))) * 180 / TFP_OG_PI;
      CHECK(fabs(after - out_of_palm) < .01);
      if (fabs(turn) < turn_most - 1e-6) { CHECK(after < 6); free_runs++; } /* both free: within the handle's lean off the palm (5.4 degrees) */
    }
    /* K carries the handle into the new hand's frame where the hand now holds it */
    const TfpGraftMatrix k = tfp_graft_relative(&out, &node);
    double at[3];
    tfp_grip_pose_in_hand(&k, tfp_gf_handle_at, 1, at);
    CHECK(gap(at, tfp_gf_handle_at) < 1e-5);
  }
  CHECK(free_runs > 20);
  { /* an elbow straight back along -X: nothing to turn */
    double elbow[3];
    for (unsigned j = 0; j < 3; j++) elbow[j] = c[j] - .3 * f0.r[0][j];
    TfpGraftMatrix out;
    double turn, tilt;
    CHECK(tfp_grip_hold_natural(&node, tfp_gf_handle_at, tfp_gf_handle_up, elbow, turn_most, tilt_most, &out, &turn, &tilt));
    CHECK(fabs(turn) < 1e-6 && fabs(tilt) < 1e-6 && degrees(&out, &node) < .01);
  }
  { /* refusals: the elbow on the handle, a NaN */
    TfpGraftMatrix out;
    double nan_elbow[3] = {NAN, 0, 0};
    CHECK(!tfp_grip_hold_natural(&node, tfp_gf_handle_at, tfp_gf_handle_up, c, turn_most, tilt_most, &out, NULL, NULL) && !memcmp(&out, &node, sizeof out));
    CHECK(!tfp_grip_hold_natural(&node, tfp_gf_handle_at, tfp_gf_handle_up, nan_elbow, turn_most, tilt_most, &out, NULL, NULL));
  }
  printf("natural hold: the handle kept in the palm, the forearm's way turned onto the elbow within %.0f and %.0f degrees (%u of 500 within both)\n",
         TFP_GRIP_HOLD_TURN_DEGREES, TFP_GRIP_HOLD_TILT_DEGREES, free_runs);
}
/* Round 70: the straight thumb laid forward beside the handle (thumb_along the gun's forward, square to the handle): joint 1 to
 * the tip within the lean of that way, outside the handle, and no higher up the handle than the body's own thumb tip. */
static void test_thumb_forward_on_bind(void) {
  TfpGraft g;
  uint32_t fn[TFP_GRAFT_RIG_NODES];
  TfpGraftLocal bind[TFP_GRAFT_JOINTS], l[TFP_GRAFT_JOINTS];
  TfpGripFingers fingers;
  bind_locals(&g, fn, bind);
  CHECK(tfp_grip_fingers_find(&g, fn, &fingers));
  CHECK(!memcmp(fingers.thumb_along, tfp_gf_handle_up, sizeof fingers.thumb_along)); /* the default: up the handle, as before */
  /* the gun's forward in the node's (the hand's) frame, square to the handle */
  double fwd[3] = {vgrip_node_axes[0][1], vgrip_node_axes[1][1], vgrip_node_axes[2][1]};
  const double rise = tfp_og_dot(fwd, tfp_gf_handle_up);
  for (unsigned j = 0; j < 3; j++) fwd[j] -= rise * tfp_gf_handle_up[j];
  const double n = tfp_og_len(fwd);
  for (unsigned j = 0; j < 3; j++) fwd[j] /= n, fingers.thumb_along[j] = fwd[j];
  const Thumb body = thumb_of(bind);
  memcpy(l, bind, sizeof l);
  tfp_grip_fingers_close(&fingers, l, 1, TFP_GF_THUMB_STRAIGHT);
  TfpGraftMatrix w[FP_HAND_LAST + 1];
  bind_hand_frame(l, w);
  double tip[3], chord[3];
  bind_tip(&w[28], tip);
  for (unsigned j = 0; j < 3; j++) chord[j] = tip[j] - w[26].values[12 + j];
  const Thumb t = thumb_of(l);
  CHECK(fabs(degrees_between(chord, fwd) - TFP_GF_THUMB_LEAN_DEGREES) < .5);
  CHECK(t.outside && t.tip_along <= body.tip_along + .005);
  printf("straight thumb forward: joint 1 to the tip %.1f degrees from the gun's forward, %.1f from up the handle (its lean %.1f); "
         "the tip %.1f cm from the axis, %.1f cm up it (the body's %.1f)\n",
         degrees_between(chord, fwd), t.chord, TFP_GF_THUMB_LEAN_DEGREES, t.tip_m * 100, t.tip_along * 100, body.tip_along * 100);
}

static void test_fitted_reload_return(void) {
  TfpReloadGrip reload = {0};
  CHECK(!tfp_reload_grip_return(&reload, true, 100, .10f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 120, .08f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 140, .34f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 160, .35f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 180, .10f, TFP_RELOAD_GRIP_APPROACH_M, false));

  /* The reload has to take the hand away before the fitted reach can resume. */
  for (uint64_t tick = 200; tick <= 360; tick += 20)
    CHECK(!tfp_reload_grip_return(&reload, true, tick, .45f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 380, .14f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(tfp_reload_grip_return(&reload, true, 400, .104f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(tfp_reload_grip_return(&reload, true, 420, .069f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(tfp_reload_grip_return(&reload, true, 440, .137f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 460, .18f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 480, .10f, TFP_RELOAD_GRIP_APPROACH_M, false));

  for (uint64_t tick = 500; tick <= 660; tick += 20)
    CHECK(!tfp_reload_grip_return(&reload, true, tick, .45f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 780, .10f, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 800, NAN, TFP_RELOAD_GRIP_APPROACH_M, false));
  CHECK(!tfp_reload_grip_return(&reload, false, 820, .07f, TFP_RELOAD_GRIP_APPROACH_M, false));
}

static void test_reload_return_repeated_tick(void) {
  const float approach = TFP_RELOAD_GRIP_APPROACH_M;
  TfpReloadGrip reload = {0};
  for (uint64_t tick = 100; tick <= 200; tick += 20)
    CHECK(!tfp_reload_grip_return(&reload, true, tick, .42f, approach, false));

  CHECK(!tfp_reload_grip_return(&reload, true, 220, .14f, approach, false));
  /* A second draw can read the closer pose before the update clock
   * advances. The next update still needs to see that approach. */
  CHECK(!tfp_reload_grip_return(&reload, true, 220, .098f, approach, false));
  CHECK(tfp_reload_grip_return(&reload, true, 240, .098f, approach, false));

  /* A departure still releases the hold immediately, even on a repeat. */
  CHECK(!tfp_reload_grip_return(&reload, true, 240, .29f, approach, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 240, .095f, approach, false));
  for (uint64_t tick = 260; tick <= 340; tick += 20) {
    CHECK(!tfp_reload_grip_return(&reload, true, tick, .39f, approach, false));
    CHECK(!tfp_reload_grip_return(&reload, true, tick, .16f, approach, false));
  }
  CHECK(tfp_reload_grip_return(&reload, true, 360, .092f, approach, false));
}

static void test_fitted_reload_capture(void) {
  TfpReloadCapture capture = {0};
  CHECK(!tfp_reload_capture(&capture, false, true, false, 100));
  CHECK(tfp_reload_capture(&capture, true, true, false, 110));
  CHECK(tfp_reload_capture(&capture, false, true, false, 240));
  CHECK(!tfp_reload_capture(&capture, false, true, true, 255));
  CHECK(!tfp_reload_capture(&capture, false, true, false, 272));

  CHECK(tfp_reload_capture(&capture, true, true, false, 500));
  CHECK(!tfp_reload_capture(&capture, true, false, false, 550));
  CHECK(!tfp_reload_capture(&capture, true, true, false, 565));
  CHECK(!tfp_reload_capture(&capture, false, true, false, 580));
  CHECK(tfp_reload_capture(&capture, true, true, false, 700));
  CHECK(tfp_reload_capture(&capture, true, true, false, 1049));
  CHECK(!tfp_reload_capture(&capture, true, true, false, 1050));
  CHECK(!tfp_reload_capture(&capture, true, true, false, 1070));

  capture = (TfpReloadCapture){0}; /* different rig, rifle or attachment */
  CHECK(!tfp_reload_capture(&capture, false, true, false, 1080));
  CHECK(tfp_reload_capture(&capture, true, true, false, 1200));
  CHECK(!tfp_reload_capture(&capture, true, true, false, 10));
}

static void test_adaptive_reload_return(void) {
  TfpReloadGrip reload = {0};
  for (uint64_t tick = 100; tick <= 240; tick += 20)
    CHECK(!tfp_reload_grip_return(&reload, true, tick, .46f, tfp_reload_grip_approach(.153f, .32f), false));

  /* A closer pass during magazine work is still far below the stock grip. */
  CHECK(!tfp_reload_grip_return(&reload, true, 260, .18f, tfp_reload_grip_approach(.153f, .12f), false));
  CHECK(!tfp_reload_grip_return(&reload, true, 280, .13f, tfp_reload_grip_approach(.153f, .12f), false));
  CHECK(!tfp_reload_grip_return(&reload, true, 300, .25f, tfp_reload_grip_approach(.153f, .12f), false));
  CHECK(!tfp_reload_grip_return(&reload, true, 320, .147f, tfp_reload_grip_approach(.153f, .08f), false));
  CHECK(tfp_reload_grip_return(&reload, true, 340, .139f, tfp_reload_grip_approach(.153f, .06f), false));
  CHECK(tfp_reload_grip_return(&reload, true, 360, .152f, tfp_reload_grip_approach(.153f, .00f), false));
  /* Fitted Liberator, moving tactical reload. The preceding hold places the
   * target 174.52 mm from a wrist that is already 0.084 mm from carry. */
  CHECK(tfp_reload_grip_return(&reload, true, 393, .17452f, .13251f, true));
  CHECK(!tfp_reload_grip_return(&reload, true, 426, .17452f, .105f, false));
  CHECK(!tfp_reload_grip_return(&reload, true, 459, .17452f, .13251f, true));
  /* The Adjudicator has the same native node in both modes. Before the
   * correction is reapplied the wrist is 156.6 mm from that node. */
  const float on = tfp_reload_grip_approach(.164338f, .054749f);
  const float off = tfp_reload_grip_approach(.167555f, .054782f);
  CHECK(on < .15659f && off >= .15654f);
  for (unsigned mode = 0; mode < 2; ++mode) {
    TfpReloadGrip approach_state = {.away = 100, .tick = 100, .gap = .2057f};
    const float raw = tfp_reload_node_approach(mode ? on : off, .15584f, .05478f);
    CHECK(tfp_reload_grip_return(&approach_state, true, 133, .15659f, raw, false));
  }
  CHECK(tfp_reload_node_approach(on, .15584f, .0954f) == on);
  CHECK(tfp_reload_node_approach(on, INFINITY, .05f) == on);
  CHECK(tfp_reload_node_approach(on, .24f, .05f) == .16f);
  CHECK(tfp_reload_grip_approach(0, .06f) == TFP_RELOAD_GRIP_APPROACH_M);
  CHECK(tfp_reload_grip_approach(.153f, INFINITY) == TFP_RELOAD_GRIP_APPROACH_M);
  CHECK(tfp_reload_grip_approach(.23f, .06f) == .16f);
}

static void test_reload_retains_settled_grip(void) {
  TfpReloadGripRetention retention = TFP_RELOAD_GRIP_IDLE;
  for (unsigned frame = 0; frame < 300; ++frame) {
    const float gap = frame % 2 ? .0315f : .0426f;
    CHECK(tfp_reload_retain_grip(&retention, true, true, gap));
  }
  CHECK(tfp_reload_retain_grip(&retention, true, true, .071f));
  CHECK(!tfp_reload_retain_grip(&retention, true, true, .077f));
  CHECK(!tfp_reload_retain_grip(&retention, true, true, .039f));
  CHECK(!tfp_reload_retain_grip(&retention, false, true, .039f));
  CHECK(tfp_reload_retain_grip(&retention, true, true, .039f));
  CHECK(!tfp_reload_retain_grip(&retention, true, false, .039f));
  CHECK(!tfp_reload_retain_grip(&retention, true, true, .039f));

  /* Fitted Eruptor, empty reload. Its native support wrist moves from
   * settled carry toward the fitted grip while the right hand works. */
  CHECK(!tfp_reload_retain_grip(&retention, false, true, 0));
  CHECK(tfp_reload_retain_grip(&retention, true, true, tfp_reload_support_path_gap(.26475f, 0, .26475f)));
  CHECK(tfp_reload_retain_grip(&retention, true, true, tfp_reload_support_path_gap(.26475f, .13926f, .13114f)));
  CHECK(!tfp_reload_retain_grip(&retention, true, true, tfp_reload_support_path_gap(.26475f, .15f, .31f)));
  CHECK(!tfp_reload_retain_grip(&retention, true, true, 0));
  CHECK(tfp_reload_support_path_gap(.26f, .10f, .36f) > .099f);
  CHECK(tfp_reload_support_path_gap(.26f, .36f, .10f) > .099f);
  CHECK(isinf(tfp_reload_support_path_gap(0, 0, 0)));
  CHECK(isinf(tfp_reload_support_path_gap(.26f, INFINITY, .26f)));

  const float departing[] = {.137f, .153f, .065f, INFINITY, NAN};
  for (unsigned i = 0; i < sizeof departing / sizeof *departing; ++i) {
    CHECK(!tfp_reload_retain_grip(&retention, false, true, .039f));
    CHECK(!tfp_reload_retain_grip(&retention, true, true, departing[i]));
    CHECK(!tfp_reload_retain_grip(&retention, true, true, .039f));
  }
}

static void test_fitted_reload_chain(double travel) {
  const Arm ready = model();
  const World initial = world(&ready);
  double contact[3];
  memcpy(contact, initial.h.p, sizeof contact);
  contact[2] += travel;
  const TfpGraftMatrix target = target_at(contact, initial.h.r);
  for (unsigned fps = 30; fps <= 120; fps *= 2) {
    const double seconds = 1.0 / fps;
    TfpOffhand s;
    tfp_offhand_reset(&s);
    s.has_anchor = s.pinned = s.freeze_return = true;
    memcpy(s.anchor, SHOULDER, sizeof s.anchor);
    double last_gap = travel;
    Arm previous = ready;
    TfpOffhandResult res = {0};
    for (unsigned frame = 0; frame < fps / 3; ++frame) {
      Arm arm = ready;
      /* The stock animation moves both shoulder and elbow as the flag clears. */
      double turn[3][3];
      const double along[3] = {0, 0, 1}, bone[3] = {UPPER, 0, 0};
      rotation(along, -.9 + .7 * fmin(1, frame * seconds / .15), turn);
      arm.fore = matrix(turn, bone);
      arm.upper.values[14] -= .10f * (float)fmin(1, frame * seconds / .15);
      const Arm native = arm;
      res = tfp_offhand_step(&s, &arm.upper, &arm.fore, &arm.hand, &target, true, seconds);
      if (!frame) CHECK(res.weight == 0 && !memcmp(&arm, &native, sizeof arm));
      const World pose = world(&arm);
      const double error = gap(pose.h.p, contact);
      CHECK(error <= last_gap + 1e-5);
      const World prior = world(&previous);
      CHECK(gap(pose.h.p, prior.h.p) <= TFP_OG_RELEASE_MPS * seconds + 1e-6);
      CHECK(gap(pose.f.p, prior.f.p) <= TFP_OG_RELEASE_MPS * seconds + 1e-6);
      CHECK(degrees(&previous.upper, &arm.upper) <= res.limit_degrees + 1e-4);
      CHECK(degrees(&previous.fore, &arm.fore) <= res.limit_degrees + 1e-4);
      CHECK(degrees(&previous.hand, &arm.hand) <= res.limit_degrees + 1e-4);
      CHECK(fabs(gap(pose.f.p, pose.u.p) - UPPER) < 3e-5 && fabs(gap(pose.h.p, pose.f.p) - LOWER) < 3e-5);
      last_gap = error;
      previous = arm;
    }
    CHECK(res.reason == TFP_OG_HELD && last_gap < 3e-5);
    s.freeze_return = false;
    Arm live = ready;
    live.upper.values[14] -= .10f;
    double turn[3][3];
    const double axis[3] = {0, 0, 1}, bone[3] = {UPPER, 0, 0};
    rotation(axis, -.18, turn);
    live.fore = matrix(turn, bone);
    Arm arm = live;
    TfpOffhand interrupted = s;
    res = tfp_offhand_step(&interrupted, &arm.upper, &arm.fore, &arm.hand, NULL, false, 0);
    CHECK(gap(world(&arm).h.p, world(&previous).h.p) < 3e-5);
    arm = live;
    res = tfp_offhand_step(&interrupted, &arm.upper, &arm.fore, &arm.hand, NULL, false, seconds);
    CHECK(degrees(&previous.fore, &arm.fore) <= res.limit_degrees + 1e-4);
    CHECK(gap(world(&arm).u.p, world(&previous).u.p) <= TFP_OG_SHOULDER_MPS * seconds + 1e-6);
    for (unsigned frame = 0; frame < fps; ++frame) {
      CHECK(gap(world(&arm).h.p, world(&previous).h.p) <= TFP_OG_RELEASE_MPS * seconds + 1e-6);
      CHECK(gap(world(&arm).f.p, world(&previous).f.p) <= TFP_OG_RELEASE_MPS * seconds + 1e-6);
      previous = arm;
      arm = live;
      res = tfp_offhand_step(&interrupted, &arm.upper, &arm.fore, &arm.hand, NULL, false, seconds);
    }
    CHECK(res.reason == TFP_OG_IDLE && !memcmp(&arm, &live, sizeof arm));

    arm = live;
    s.track_target = true;
    res = tfp_offhand_step(&s, &arm.upper, &arm.fore, &arm.hand, &target, true, seconds);
    CHECK(res.reason == TFP_OG_HELD && gap(world(&arm).h.p, contact) < 3e-5);
  }
}

static void test_straightening_return_guide(void) {
  const double current[2][3] = {{-.252370396, -.300080153, -.005756419},
                                {-.185518575, -.023620705, -.09071471}};
  const double target[2][3] = {{-.255377814, -.306887544, -.003420856},
                               {-.185524018, -.026474722, -.087400171}};
  const double wrist[] = {-.07996047, .23518851, -.03351285};
  const double upper = .30274, fore = .28718, limit = .010;
  double next[2][3], before[3], after[3], pole[3];
  memcpy(next, target, sizeof next);
  tfp_og_sub(current[1], current[0], pole);
  CHECK(tfp_og_elbow_at(current[0], wrist, upper, fore, pole, before));
  tfp_og_sub(next[1], next[0], pole);
  CHECK(tfp_og_elbow_at(next[0], wrist, upper, fore, pole, after));
  CHECK(gap(before, after) > .014);

  CHECK(tfp_og_limit_return_guide(current, next, wrist, upper, fore, limit));
  tfp_og_sub(next[1], next[0], pole);
  CHECK(tfp_og_elbow_at(next[0], wrist, upper, fore, pole, after));
  CHECK(gap(before, after) <= limit && gap(before, after) > .009);

  double finish[2][3];
  memcpy(finish, target, sizeof finish);
  CHECK(!tfp_og_limit_return_guide(next, finish, wrist, upper, fore, limit));
  CHECK(!memcmp(finish, target, sizeof finish));

  /* The wrist shifts along the same direction as the elbow's return. */
  const double moved_wrist[] = {wrist[0], wrist[1] + .001, wrist[2]};
  memcpy(next, target, sizeof next);
  CHECK(tfp_og_limit_return_guide(current, next, moved_wrist, upper, fore, limit));
  tfp_og_sub(next[1], next[0], pole);
  CHECK(tfp_og_elbow_at(next[0], moved_wrist, upper, fore, pole, after));
  CHECK(gap(before, after) > limit);

  memcpy(next, target, sizeof next);
  CHECK(tfp_og_limit_return_guide_from(current, next, moved_wrist, wrist, upper, fore, limit));
  tfp_og_sub(next[1], next[0], pole);
  CHECK(tfp_og_elbow_at(next[0], moved_wrist, upper, fore, pole, after));
  CHECK(gap(before, after) <= limit && gap(before, after) > .009);
}

int main(void) {
  test_fitted_reload_return();
  test_reload_return_repeated_tick();
  test_fitted_reload_capture();
  test_adaptive_reload_return();
  test_reload_retains_settled_grip();
  test_fitted_reload_chain(.10);
  test_fitted_reload_chain(.22);
  test_fingers();
  test_fingers_on_bind();
  test_fitted_liberator_thumb();
  test_standard_vertical_grasp();
  test_thumb_straight_on_bind();
  test_anchor_and_poles();
  test_natural_hold();
  test_thumb_forward_on_bind();
  test_grip_pose();
  test_long_hold();
  test_logged_reach();
  test_logged_reach_edge();
  test_logged_ease();
  test_held_body_moves();
  test_planted_hand_follows_turn();
  test_straightening_return_guide();
  for (unsigned fps = 30; fps <= 120; fps *= 2) {
    test_fitted_raise_anchor_after_contact(fps, false);
    test_fitted_raise_anchor_after_contact(fps, true);
  }
  test_fitted_raise_into_reach(30);
  test_fitted_raise_into_reach(60);
  test_fitted_raise_into_reach(120);
  test_shared_fitted_reach_step();
  test_shoulder_speed();
  test_reload_wrist_turn_in_grip_space();
  test_shoulder_reload_landing();
  test_reload_landing_frame_rates();
  test_reach();
  test_stretch();
  test_refused();
  test_too_far_keep();
  test_release();
  test_magazine_reach_release();
  test_fitted_release_follows_native_turn();
  test_step_limit();
  test_behind();
  test_short_way();
  printf("offhand grip: %u checks passed\n", checks);
  return 0;
}
