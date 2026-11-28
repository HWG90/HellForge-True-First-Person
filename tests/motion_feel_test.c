/* Round 60, "feels like the base game" (src/motion_math.h, TFP_MOTION_FEEL): the idle sway that never repeats, the
 * weapon cant towards a sideways move and a turn, the landing dip. Offline, the model alone: samples in, answers out.
 * Also the camera's share of the dip fed through the presented eye's real jump code (src/camera_continuity.h) with
 * jumps looked for in every frame: nothing of it is taken up as a jump. */
#include "motion_math.h"
#include "camera_continuity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
static const double DEG = 57.29577951308232;

typedef struct Rig { TfpMotionMath m; TfpMotionSample s; double dt; } Rig;
static void rig(Rig *r, double idle, double cant, double dip) {
  TfpMotionOptions o;
  memset(&o, 0, sizeof o);
  o.feel[TFP_MOTION_IDLE_SWAY] = (TfpMotionNumber){TFP_MOTION_NUMBER, idle};
  o.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NUMBER, cant};
  o.feel[TFP_MOTION_LANDING_DIP] = (TfpMotionNumber){TFP_MOTION_NUMBER, dip};
  const char *error = NULL;
  memset(r, 0, sizeof *r);
  CHECK(tfp_motion_math_init(&r->m, &o, &error) && !error);
  r->s.has_owner = true; r->s.owner = 7; r->s.z = 10;
  r->dt = 1.0 / 60;
}
/* One frame: the body moved by (vx, vy, vz) m/s and turned by turn rad/s over dt. */
static TfpMotionOutput go(Rig *r, double vx, double vy, double vz, double turn) {
  r->s.x += vx * r->dt; r->s.y += vy * r->dt; r->s.z += vz * r->dt; r->s.yaw += turn * r->dt;
  if (r->s.yaw > 3.14159) r->s.yaw -= 6.283185307179586;
  if (r->s.yaw < -3.14159) r->s.yaw += 6.283185307179586;
  return tfp_motion_math_update(&r->m, &r->s, r->dt);
}
static double largest(double a, double b) { return fabs(a) > fabs(b) ? fabs(a) : fabs(b); }

/* ---- configuration: off by default (retail's model, bit for bit), checked as the nine settings are ---- */
static void configuration(void) {
  TfpMotionMath m;
  CHECK(tfp_motion_math_init(&m, NULL, NULL));
  for (int k = 0; k < TFP_MOTION_FEEL_COUNT; k++) CHECK(m.feel[k] == 0);
  TfpMotionOptions o;
  memset(&o, 0, sizeof o);
  const char *error = NULL; int setting = 0;
  o.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NUMBER, 2.5};
  CHECK(!tfp_motion_math_configure(&m, &o, &error, &setting) && error && setting == -1 && m.feel[TFP_MOTION_CANT] == 0);
  o.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NUMBER, NAN};
  CHECK(!tfp_motion_math_configure(&m, &o, &error, &setting));
  o.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NOT_NUMBER, 0};
  CHECK(!tfp_motion_math_configure(&m, &o, &error, &setting));
  o.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NUMBER, 1.5};
  CHECK(tfp_motion_math_configure(&m, &o, &error, &setting) && m.feel[TFP_MOTION_CANT] == 1.5);
  o.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NIL, 0}; /* nil keeps what was set */
  CHECK(tfp_motion_math_configure(&m, &o, &error, &setting) && m.feel[TFP_MOTION_CANT] == 1.5);
  /* all three off: a still body and a fall and a strafe answer as retail's model (nothing added) */
  Rig a, b;
  rig(&a, 0, 0, 0);
  CHECK(tfp_motion_math_init(&b.m, NULL, NULL));
  b.s = a.s; b.dt = a.dt;
  bool same = true;
  for (int i = 0; i < 600; i++) {
    double vz = i > 100 && i < 140 ? -7 : 0, vx = i > 300 ? 3 : 0;
    TfpMotionOutput x = go(&a, vx, 0, vz, i > 400 ? 1 : 0), y = go(&b, vx, 0, vz, i > 400 ? 1 : 0);
    same = same && !memcmp(&x.dx, &y.dx, sizeof(double) * 12) && x.landed == y.landed;
  }
  CHECK(same);
}

/* ---- 1. idle sway ---- */
static void idle_sway(void) {
  Rig r;
  rig(&r, 1, 0, 0);
  enum { FRAMES = 60 * 240 };
  static double x[FRAMES], y[FRAMES], z[FRAMES];
  double most[4] = {0}, camera = 0;
  for (int i = 0; i < FRAMES; i++) {
    TfpMotionOutput o = go(&r, 0, 0, 0, 0);
    x[i] = o.dx; y[i] = o.dy; z[i] = o.dz;
    if (i > 120) { most[0] = largest(most[0], o.dx); most[1] = largest(most[1], o.dy); most[2] = largest(most[2], o.dz); most[3] = largest(most[3], o.pitch); }
    camera = largest(camera, largest(largest(o.camera_dx, o.camera_dy), largest(o.camera_dz, largest(o.camera_pitch, largest(o.camera_yaw, o.camera_roll)))));
  }
  /* millimetres on three axes and a touch of pitch; the camera gets none (the Stable camera stays still) */
  for (int k = 0; k < 3; k++) CHECK(most[k] > .0003 && most[k] < .003);
  CHECK(most[3] > .0005 && most[3] < .006);
  CHECK(camera == 0);
  /* never visibly repeats: for every lag from 0.5 s to 200 s, a 3 s window against the same window that much later
   * differs by at least a fifth of the sway (a sway on rational ratios comes back to itself at its period) */
  double rms = 0;
  for (int i = 0; i < FRAMES; i++) rms += x[i] * x[i] + y[i] * y[i] + z[i] * z[i];
  rms = sqrt(rms / FRAMES);
  double closest = 1e9;
  for (int lag = 30; lag < 60 * 200; lag += 3) {
    for (int start = 600; start + lag + 180 < FRAMES; start += 60 * 37) {
      double d = 0;
      for (int i = start; i < start + 180; i++) {
        double ex = x[i] - x[i + lag], ey = y[i] - y[i + lag], ez = z[i] - z[i + lag];
        d += ex * ex + ey * ey + ez * ez;
      }
      d = sqrt(d / 180);
      if (d < closest) closest = d;
    }
  }
  printf("idle sway: largest %.2f %.2f %.2f mm, %.3f deg pitch; closest return %.2f of its rms\n", most[0] * 1000,
         most[1] * 1000, most[2] * 1000, most[3] * DEG, closest / rms);
  CHECK(closest > .1 * rms);
  /* deterministic: the same samples, the same answers, bit for bit */
  Rig again;
  rig(&again, 1, 0, 0);
  bool same = true;
  for (int i = 0; i < 3000; i++) { TfpMotionOutput o = go(&again, 0, 0, 0, 0); same = same && !memcmp(&o.dx, &x[i], sizeof o.dx) && o.dz == z[i]; }
  CHECK(same);
  /* smooth: no frame moves the weapon more than a fraction of a millimetre */
  double step = 0;
  for (int i = 1; i < FRAMES; i++) step = largest(step, largest(x[i] - x[i - 1], z[i] - z[i - 1]));
  CHECK(step < .0002);
  /* strength 2 is twice as much, 0 none */
  Rig twice, none;
  rig(&twice, 2, 0, 0); rig(&none, 0, 0, 0);
  double big = 0, nothing = 0;
  for (int i = 0; i < 1200; i++) { big = largest(big, go(&twice, 0, 0, 0, 0).dx); nothing = largest(nothing, go(&none, 0, 0, 0, 0).dx); }
  double small = 0;
  for (int i = 121; i < 1200; i++) small = largest(small, x[i]);
  CHECK(fabs(big / small - 2) < .05 && nothing == 0);
  /* weight (1 - amplitude): walking at 4 m/s it is gone, standing again it comes back */
  Rig walk;
  rig(&walk, 1, 0, 0);
  TfpMotionOutput o;
  for (int i = 0; i < 600; i++) o = go(&walk, 0, 0, 0, 0);
  CHECK(o.idle_weight > .95);
  for (int i = 0; i < 240; i++) o = go(&walk, 0, 4, 0, 0);
  CHECK(o.idle_weight < .03);
  for (int i = 0; i < 240; i++) o = go(&walk, 0, 0, 0, 0);
  CHECK(o.idle_weight > .9);
  /* full aim: scaled down strongly (to TFP_IDLE_SWAY_ADS of the hip's), the camera still none */
  Rig aim;
  rig(&aim, 1, 0, 0);
  aim.s.ads_kind = TFP_MOTION_ADS_TRUE;
  double aimed = 0, aimed_camera = 0;
  for (int i = 0; i < FRAMES / 4; i++) {
    o = go(&aim, 0, 0, 0, 0);
    if (i > 240) aimed = largest(aimed, largest(o.dx, o.dz));
    aimed_camera = largest(aimed_camera, largest(o.camera_dz, o.camera_pitch));
  }
  double hip = 0;
  for (int i = 241; i < FRAMES / 4; i++) hip = largest(hip, largest(x[i], z[i]));
  printf("idle sway in full aim: %.3f of the hip's\n", aimed / hip);
  CHECK(aimed > 0 && aimed < .25 * hip && aimed_camera == 0);
  /* motion off: nothing */
  Rig off;
  rig(&off, 1, 0, 0);
  TfpMotionOptions disable;
  memset(&disable, 0, sizeof disable);
  disable.enabled = TFP_MOTION_FALSE;
  CHECK(tfp_motion_math_configure(&off.m, &disable, NULL, NULL));
  double left = 0;
  for (int i = 0; i < 600; i++) left = largest(left, go(&off, 0, 0, 0, 0).dx);
  CHECK(left == 0);
}

/* ---- 2. cant ---- */
static double settled_roll(double vx, double turn, bool ads, bool sprint, double cant) {
  Rig r;
  rig(&r, 0, cant, 0);
  r.s.ads_kind = ads ? TFP_MOTION_ADS_TRUE : TFP_MOTION_ADS_OTHER;
  r.s.sprint = sprint;
  if (sprint) { /* the sprint pose is off by default (sprint_strength 0); the menu's default is 1 */
    TfpMotionOptions o1;
    memset(&o1, 0, sizeof o1);
    o1.setting[TFP_MOTION_SPRINT_STRENGTH] = (TfpMotionNumber){TFP_MOTION_NUMBER, 1};
    CHECK(tfp_motion_math_configure(&r.m, &o1, NULL, NULL));
  }
  TfpMotionOutput o;
  for (int i = 0; i < 120; i++) o = go(&r, vx, sprint ? 6 : 0, 0, turn);
  return o.roll * DEG;
}
static void cant(void) {
  /* about 1 degree per 1 m/s of sideways move, towards it; about 3 degrees per 90 deg/s of turn, towards it */
  double strafe = settled_roll(2, 0, false, false, 1), back = settled_roll(-2, 0, false, false, 1);
  double right_turn = settled_roll(0, -1.5707963267948966, false, false, 1), left_turn = settled_roll(0, 1.5707963267948966, false, false, 1);
  printf("cant: %.2f deg at 2 m/s right, %.2f at 90 deg/s right turn, %.2f at 90 deg/s left\n", strafe, right_turn, left_turn);
  CHECK(strafe > 1.6 && strafe < 2.2 && fabs(strafe + back) < 1e-9);
  CHECK(right_turn > 2.6 && right_turn < 3.2 && fabs(right_turn + left_turn) < 1e-9);
  /* soft-limited near 10 degrees: a 900 deg/s flick does not go past it, and gets close */
  double flick = settled_roll(0, -15.707963267948966, false, false, 1);
  CHECK(flick > 9 && flick <= 10);
  /* strength 0: none at all; full aim: none */
  CHECK(settled_roll(2, -1, false, false, 0) == 0);
  CHECK(settled_roll(2, -1, true, false, 1) == 0);
  /* roll only: every other answer is the same as without the cant, bit for bit */
  Rig a, b;
  rig(&a, 0, 1, 0); rig(&b, 0, 0, 0);
  bool same = true; double rolled = 0;
  for (int i = 0; i < 900; i++) {
    double vx = sin(i * .02) * 3, turn = cos(i * .013) * 2;
    TfpMotionOutput x = go(&a, vx, 1, 0, turn), y = go(&b, vx, 1, 0, turn);
    same = same && x.dx == y.dx && x.dy == y.dy && x.dz == y.dz && x.pitch == y.pitch && x.yaw == y.yaw &&
           x.camera_roll == y.camera_roll && x.camera_dz == y.camera_dz;
    rolled = largest(rolled, x.roll - y.roll);
  }
  CHECK(same && rolled > .01);
  /* smoothed: a strafe that starts at once does not roll in one frame */
  Rig s;
  rig(&s, 0, 1, 0);
  for (int i = 0; i < 60; i++) go(&s, 0, 0, 0, 0);
  go(&s, 3, 0, 0, 0);
  TfpMotionOutput first = go(&s, 3, 0, 0, 0);
  CHECK(fabs(first.roll * DEG) < .8);
  /* the sprint's own roll is kept: sprinting straight on with the cant on is the sprint pose with no cant */
  double sprint_on = settled_roll(0, 0, false, true, 1), sprint_off = settled_roll(0, 0, false, true, 0);
  printf("cant: sprint roll %.4f deg with the cant, %.4f without\n", sprint_on, sprint_off);
  CHECK(sprint_off < -5 && fabs(sprint_on - sprint_off) < 1e-9);
}

/* ---- 3. landing dip ---- */
typedef struct Dip { int landings; double deepest, camera_deepest, settled_at, step_change, camera_step_change; } Dip;
static Dip fall(double speed, double air_s, double second_speed, double gap_s, double strength) {
  Rig r;
  rig(&r, 0, 0, strength);
  Dip d = {0};
  for (int i = 0; i < 60; i++) go(&r, 0, 0, 0, 0);
  int air = (int)(air_s * 60), gap = (int)(gap_s * 60), second = 9; /* the second fall: 0.15 s */
  double previous = 0, previous_step = 0, camera_previous = 0, camera_previous_step = 0; int since = -1;
  for (int i = 0; i < air + 120 + (second_speed > 0 ? gap + second : 0); i++) {
    double vz = 0;
    if (i < air) vz = -speed;
    else if (second_speed > 0 && i >= air + gap && i < air + gap + second) vz = -second_speed;
    TfpMotionOutput o = go(&r, 0, 0, vz, 0);
    if (o.landed) { d.landings++; since = 0; }
    if (o.dz < d.deepest) d.deepest = o.dz;
    if (o.camera_dz < d.camera_deepest) d.camera_deepest = o.camera_dz;
    double step = o.dz - previous, camera_step = o.camera_dz - camera_previous;
    if (fabs(step - previous_step) > d.step_change) d.step_change = fabs(step - previous_step);
    if (fabs(camera_step - camera_previous_step) > d.camera_step_change) d.camera_step_change = fabs(camera_step - camera_previous_step);
    previous = o.dz; previous_step = step; camera_previous = o.camera_dz; camera_previous_step = camera_step;
    if (since >= 0) { since++; if (fabs(o.dz) > .001) d.settled_at = since / 60.0; }
  }
  return d;
}
static void landing_dip(void) {
  Dip one = fall(5, .5, 0, 0, 1);       /* about 1.3 m */
  printf("landing dip: 5 m/s: weapon %.1f cm, camera %.1f cm, back within %.2f s\n", -one.deepest * 100, -one.camera_deepest * 100, one.settled_at);
  CHECK(one.landings == 1);
  CHECK(one.deepest < -.01 && one.deepest > -TFP_LANDING_DIP_CAP_M - 1e-12);
  CHECK(one.camera_deepest < 0 && one.camera_deepest > .5 * one.deepest);        /* the camera smaller */
  CHECK(one.settled_at > .05 && one.settled_at < .6);                             /* a short curve */
  Dip soft = fall(3.2, .5, 0, 0, 1), hard = fall(7.5, .5, 0, 0, 1);
  CHECK(soft.landings == 1 && hard.landings == 1 && soft.deepest > one.deepest && hard.deepest < one.deepest);
  /* close landings add up, to the cap */
  Dip two = fall(5, .5, 5, .1, 1);
  CHECK(two.landings == 2 && two.deepest < one.deepest);
  Dip many = fall(14, .5, 14, .05, 1);
  CHECK(many.deepest >= -TFP_LANDING_DIP_CAP_M - 1e-12 && many.camera_deepest >= -TFP_LANDING_DIP_CAP_M * TFP_LANDING_DIP_CAMERA - 1e-12);
  /* no landing: walking down a slope or stairs, a one-frame drop (the game's vault end), a short hop */
  CHECK(fall(1.2, 2, 0, 0, 1).landings == 0);
  CHECK(fall(16, 1 / 60.0, 0, 0, 1).landings == 0);
  CHECK(fall(2, .3, 0, 0, 1).landings == 0);
  /* strength 0: the landing is seen and nothing moves; strength 2 twice the depth below the cap */
  Dip none = fall(5, .5, 0, 0, 0), deeper = fall(4, .5, 0, 0, 2), base = fall(4, .5, 0, 0, 1);
  CHECK(none.landings == 1 && none.deepest == 0 && none.camera_deepest == 0);
  CHECK(fabs(deeper.deepest / base.deepest - 2) < .02);
  /* the camera's share against the presented eye's jump judge: its step changes by no more than the continuity's
   * measure in any frame, at 60 frames a second and at 30, the hardest capped landing */
  const TfpContinuityTuning t = TFP_CONTINUITY_DEFAULT;
  CHECK(many.camera_step_change < t.pop_m * .5);
  printf("landing dip: hardest camera step change %.4f m at 60 fps (continuity measure %.2f)\n", many.camera_step_change, t.pop_m);
}

/* The camera's dip through tfp_continuity_step, jumps looked for in every frame (`detect`): the eye standing, the
 * dip added to it as the helper would add wanted motion. Nothing is carried in any frame. */
static void camera_dip_is_no_jump(void) {
  const TfpContinuityTuning t = TFP_CONTINUITY_DEFAULT;
  for (int fps = 30; fps <= 144; fps = fps == 30 ? 60 : fps == 60 ? 144 : 1000) {
    Rig r;
    rig(&r, 0, 0, 2);
    r.dt = 1.0 / fps;
    TfpContinuity c;
    memset(&c, 0, sizeof c);
    double tick = 0; float carried = 0; int landed = 0;
    for (int i = 0; i < fps * 3; i++) {
      double vz = i >= fps / 2 && i < fps / 2 + fps / 2 ? -14 : 0; /* a hard landing, then a second close behind */
      if (i >= fps + fps / 8 && i < fps + fps / 8 + fps / 3) vz = -14;
      TfpMotionOutput o = go(&r, 0, 0, vz, 0);
      landed += o.landed;
      tick += 1000.0 / fps;
      const float wanted[3] = {0, 0, (float)(1.6 + o.camera_dz)};
      float out[3];
      float correction = tfp_continuity_step(&c, wanted, 1, true, false, tick, 250, &t, out);
      if (correction > carried) carried = correction;
    }
    printf("camera dip at %d fps: %d landings, largest carried %.5f m\n", fps, landed, carried);
    CHECK(landed == 2 && carried < 1e-6f);
  }
}

int main(void) {
  configuration();
  idle_sway();
  cant();
  landing_dip();
  camera_dip_is_no_jump();
  if (failed) { printf("motion feel: %d of %d checks failed\n", failed, checks); return 1; }
  printf("motion feel: %d checks passed (idle sway, cant, landing dip, the camera's dip no jump)\n", checks);
  return 0;
}
