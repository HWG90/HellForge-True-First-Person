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
  /* full aim: none at all, exactly (retail has no motion in full aim), the camera none */
  Rig aim;
  rig(&aim, 1, 0, 0);
  aim.s.ads_kind = TFP_MOTION_ADS_TRUE;
  double aimed = 0, aimed_camera = 0;
  for (int i = 0; i < FRAMES / 4; i++) {
    o = go(&aim, 0, 0, 0, 0);
    aimed = largest(aimed, largest(largest(o.dx, o.dy), largest(o.dz, o.pitch)));
    aimed_camera = largest(aimed_camera, largest(o.camera_dz, o.camera_pitch));
  }
  CHECK(aimed == 0 && aimed_camera == 0);
  /* normal aim (the shoulder aim): half of the hip's */
  Rig shoulder;
  rig(&shoulder, 1, 0, 0);
  shoulder.s.shoulder_aim = true;
  double half = 0;
  for (int i = 0; i < FRAMES / 4; i++) { o = go(&shoulder, 0, 0, 0, 0); if (i > 240) half = largest(half, largest(o.dx, o.dz)); }
  double hip = 0;
  for (int i = 241; i < FRAMES / 4; i++) hip = largest(hip, largest(x[i], z[i]));
  printf("idle sway in normal aim: %.3f of the hip's\n", half / hip);
  CHECK(fabs(half / hip - .5) < .05);
  /* the strength eased: from 2 to 0 at once, no frame moves the weapon by more than a fraction of a millimetre */
  Rig eased;
  rig(&eased, 2, 0, 0);
  TfpMotionOutput before = {0};
  for (int i = 0; i < 600; i++) before = go(&eased, 0, 0, 0, 0);
  TfpMotionOptions zero_idle;
  memset(&zero_idle, 0, sizeof zero_idle);
  zero_idle.feel[TFP_MOTION_IDLE_SWAY] = (TfpMotionNumber){TFP_MOTION_NUMBER, 0};
  CHECK(tfp_motion_math_configure(&eased.m, &zero_idle, NULL, NULL));
  double idle_jump = 0;
  for (int i = 0; i < 120; i++) { o = go(&eased, 0, 0, 0, 0); idle_jump = largest(idle_jump, largest(o.dx - before.dx, o.dz - before.dz)); before = o; }
  CHECK(idle_jump < .0003 && o.dx == 0 && o.dz == 0);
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
  /* the strength eased: the slider from 200 % to 0 at once while strafing hard, no frame rolls by more than half what
   * the motion runtime's turn guard lets through (360 deg/s, never under 1 deg), at 60 and 240 fps */
  for (int fps = 60; fps <= 240; fps += 180) {
    Rig hard;
    rig(&hard, 0, 2, 0);
    hard.dt = 1.0 / fps;
    TfpMotionOutput was = {0};
    for (int i = 0; i < fps * 2; i++) was = go(&hard, 6, 0, 0, 0);
    TfpMotionOptions none;
    memset(&none, 0, sizeof none);
    none.feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NUMBER, 0};
    CHECK(tfp_motion_math_configure(&hard.m, &none, NULL, NULL));
    double rolled_most = 0, limit = fmax(1, 360.0 / fps) * .5;
    TfpMotionOutput now = was;
    for (int i = 0; i < fps * 2; i++) { now = go(&hard, 6, 0, 0, 0); rolled_most = largest(rolled_most, (now.roll - was.roll) * DEG); was = now; }
    printf("cant: slider 200 %% to 0 at %d fps, largest roll step %.3f deg (half the guard %.2f)\n", fps, rolled_most, limit);
    CHECK(rolled_most < limit && now.roll == 0);
  }
  /* the sprint's own roll is kept: sprinting straight on with the cant on is the sprint pose with no cant */
  double sprint_on = settled_roll(0, 0, false, true, 1), sprint_off = settled_roll(0, 0, false, true, 0);
  printf("cant: sprint roll %.4f deg with the cant, %.4f without\n", sprint_on, sprint_off);
  CHECK(sprint_off < -5 && fabs(sprint_on - sprint_off) < 1e-9);
}

/* ---- 3. landing dip ---- */
/* The guard on the weapon's modifier (src/motion_runtime.c soften: GUARD_SPEED 1 m/s, never under 2 mm a frame): the
 * dip must stay well under it, its fastest at most half of it. */
static const double GUARD_SPEED = 1, G = 9.81;
typedef struct Scene {
  int fps;
  double strength, height;     /* a free fall from rest of `height` m (gravity G) after 0.5 s standing */
  double noise;                /* the vertical samples during the fall alternate by +-noise m/s */
  double constant, air;        /* instead: `constant` m/s down for `air` s (stairs, a slope, a hop, a vault's end) */
  double second, gap;          /* a second free fall of `second` m, `gap` s after the first landing */
  bool ads, shoulder;
  double slider_at;            /* > 0: `slider_at` s after the landing the strength is set to 0 (configure) */
} Scene;
typedef struct Dip {
  int landings; double deepest, camera_deepest, settled_at, step_change, camera_step_change, fastest, first_speed, slider_step;
} Dip;
static Dip play(Scene sc) {
  Rig r;
  rig(&r, 0, 0, sc.strength);
  r.dt = 1.0 / sc.fps;
  r.s.ads_kind = sc.ads ? TFP_MOTION_ADS_TRUE : TFP_MOTION_ADS_OTHER;
  r.s.shoulder_aim = sc.shoulder;
  Dip d = {0};
  d.settled_at = -1;
  const double ground = r.s.z;
  double top = ground + sc.height;   /* the body stands on a ledge, and falls off it at 0.5 s */
  if (sc.constant <= 0) r.s.z = top;
  enum { WAIT, FALL, REST } phase = WAIT;
  double t = 0, fall_t0 = 0, landed_at = -1, previous = 0, previous_step = 0, camera_previous = 0, camera_previous_step = 0;
  bool lifted = false, slid = false; int flip = 0, after_landing = 0, after_slider = 0;
  const int frames = (int)(sc.fps * (.5 + sqrt(2 * sc.height / G) + sc.air + (sc.second > 0 ? sc.gap + sqrt(2 * sc.second / G) : 0) + 2.5));
  for (int i = 0; i < frames; i++) {
    t += r.dt;
    double sign = (flip++ & 1) ? 1 : -1;
    if (sc.constant > 0) {
      if (t > .5 && t <= .5 + sc.air + 1e-9) r.s.z -= (sc.constant + sign * sc.noise / 2) * r.dt;
    } else {
      if (phase == WAIT && t > .5) { phase = FALL; fall_t0 = t - r.dt; }
      if (phase == REST && sc.second > 0 && landed_at >= 0 && !lifted && t >= landed_at + sc.gap - .1) {
        lifted = true; top = ground + sc.second; r.s.z = top;   /* up on the next ledge: a rebased frame, no motion */
      } else if (phase == REST && lifted && t >= landed_at + sc.gap && fall_t0 < landed_at) { phase = FALL; fall_t0 = t - r.dt; }
      if (phase == FALL) {
        double s = t - fall_t0, truth = top - .5 * G * s * s;
        r.s.z = truth + sign * sc.noise * r.dt / 4;   /* the samples' speeds alternate by +-noise/2 */
        if (truth <= ground) { r.s.z = ground; phase = REST; }
      }
    }
    TfpMotionOutput o = tfp_motion_math_update(&r.m, &r.s, r.dt);
    double step = o.dz - previous, camera_step = o.camera_dz - camera_previous, speed = fabs(step) / r.dt;
    if (o.landed) { d.landings++; if (d.landings == 1) { landed_at = t; after_landing = 1; } }
    if (after_landing > 0) { after_landing--; if (speed > d.first_speed) d.first_speed = speed; }   /* the dip's first frame */
    if (o.dz < d.deepest) d.deepest = o.dz;
    if (o.camera_dz < d.camera_deepest) d.camera_deepest = o.camera_dz;
    if (speed > d.fastest) d.fastest = speed;
    if (fabs(step - previous_step) > d.step_change) d.step_change = fabs(step - previous_step);
    if (fabs(camera_step - camera_previous_step) > d.camera_step_change) d.camera_step_change = fabs(camera_step - camera_previous_step);
    if (landed_at >= 0 && fabs(o.dz) > .001) d.settled_at = t - landed_at;
    if (after_slider > 0) { after_slider--; if (fabs(step) > d.slider_step) d.slider_step = fabs(step); }
    if (sc.slider_at > 0 && landed_at >= 0 && !slid && t - landed_at >= sc.slider_at - 1e-9) {
      slid = true;
      TfpMotionOptions off;   /* the menu's slider to 0, handed to the model as the runtime hands it (configure) */
      memset(&off, 0, sizeof off);
      off.feel[TFP_MOTION_LANDING_DIP] = (TfpMotionNumber){TFP_MOTION_NUMBER, 0};
      CHECK(tfp_motion_math_configure(&r.m, &off, NULL, NULL));
      after_slider = 3;
    }
    previous = o.dz; previous_step = step; camera_previous = o.camera_dz; camera_previous_step = camera_step;
  }
  return d;
}
static Dip fall(double height, double strength) { return play((Scene){.fps = 60, .strength = strength, .height = height}); }
static void landing_dip(void) {
  /* the 1 m and 2 m falls dip, a harder landing deeper, the camera's share smaller */
  Dip one = fall(1, 1), two = fall(2, 1), five = fall(5, 1);
  printf("landing dip: 1 m %.2f cm, 2 m %.2f cm (camera %.2f), 5 m %.2f cm, back within %.2f s\n", -one.deepest * 100,
         -two.deepest * 100, -two.camera_deepest * 100, -five.deepest * 100, two.settled_at);
  CHECK(one.landings == 1 && two.landings == 1 && five.landings == 1);
  CHECK(one.deepest < -.005 && two.deepest < one.deepest && five.deepest < two.deepest);
  CHECK(five.deepest >= -TFP_LANDING_DIP_CAP_M - 1e-12);
  CHECK(two.camera_deepest < 0 && two.camera_deepest > .5 * two.deepest);
  CHECK(two.settled_at > .1 && two.settled_at < .8);                             /* a short curve */
  /* it starts from rest and is never fast: well under the weapon's jump guard, any height, at 100 and 200 %, at 30,
   * 60, 144 and 240 fps */
  double fastest = 0, first = 0;
  const int rates[4] = {30, 60, 144, 240};
  for (int k = 0; k < 4; k++)
    for (double strength = 1; strength <= 2; strength += 1)
      for (double h = .8; h < 40; h *= 1.6) {
        Dip x = play((Scene){.fps = rates[k], .strength = strength, .height = h});
        CHECK(x.landings == 1);
        if (x.fastest > fastest) fastest = x.fastest;
        if (x.first_speed > first) first = x.first_speed;
        CHECK(x.deepest >= -TFP_LANDING_DIP_CAP_M - 1e-12);
      }
  printf("landing dip: fastest %.3f m/s (guard %.1f m/s), first frame %.3f m/s\n", fastest, GUARD_SPEED, first);
  CHECK(fastest < .5 * GUARD_SPEED);
  CHECK(first < .3 * GUARD_SPEED);
  /* close landings add up, to the cap: a second fall 0.4 s after the first */
  Dip twice = play((Scene){.fps = 60, .strength = 1, .height = 2, .second = 2, .gap = .4});
  CHECK(twice.landings == 2 && twice.deepest < two.deepest);
  Dip hardest = play((Scene){.fps = 60, .strength = 2, .height = 30, .second = 30, .gap = .4});
  CHECK(hardest.landings == 2 && hardest.deepest >= -TFP_LANDING_DIP_CAP_M - 1e-12 && hardest.fastest < .5 * GUARD_SPEED);
  CHECK(hardest.camera_deepest >= -TFP_LANDING_DIP_CAP_M * TFP_LANDING_DIP_CAMERA - 1e-12);
  /* no landing: walking down stairs, a one-frame drop (the game's vault end), a short hop at a steady speed */
  CHECK(play((Scene){.fps = 60, .strength = 1, .constant = 1.2, .air = 2}).landings == 0);
  CHECK(play((Scene){.fps = 60, .strength = 1, .constant = 16, .air = 1 / 60.0}).landings == 0);
  CHECK(play((Scene){.fps = 60, .strength = 1, .constant = 2, .air = .3}).landings == 0);
  /* running downhill at 3 m/s down, then flat ground: no free fall, no landing, at any rate */
  for (int k = 0; k < 4; k++) {
    Dip slope = play((Scene){.fps = rates[k], .strength = 1, .constant = 3, .air = 1.5});
    printf("landing dip: downhill at 3 m/s for 1.5 s at %d fps: %d landings\n", rates[k], slope.landings);
    CHECK(slope.landings == 0 && slope.deepest == 0);
  }
  /* noisy samples: the vertical speed alternating by 4 m/s from frame to frame (-6 and -2 about -4) for 1.5 s: at
   * most one landing; a real 3 m fall with that noise on it is one landing */
  for (int k = 0; k < 4; k++) {
    Dip steady = play((Scene){.fps = rates[k], .strength = 1, .constant = 4, .air = 1.5, .noise = 4});
    Dip noisy = play((Scene){.fps = rates[k], .strength = 1, .height = 3, .noise = 4});
    printf("landing dip: alternating samples at %d fps: %d landings steady, %d in a 3 m fall\n", rates[k], steady.landings, noisy.landings);
    CHECK(steady.landings <= 1 && noisy.landings == 1);
  }
  /* strength 0: the landing is seen and nothing moves; strength 2 twice the depth below the cap */
  Dip none = fall(3, 0), deeper = fall(.8, 2), base = fall(.8, 1);
  CHECK(none.landings == 1 && none.deepest == 0 && none.camera_deepest == 0);
  CHECK(fabs(deeper.deepest / base.deepest - 2) < .02);
  /* full aim: none, exactly, weapon and camera; normal aim: half */
  Dip aimed = play((Scene){.fps = 60, .strength = 1, .height = 3, .ads = true});
  Dip shouldered = play((Scene){.fps = 60, .strength = 1, .height = 3, .shoulder = true}), hip = fall(3, 1);
  CHECK(aimed.landings == 1 && aimed.deepest == 0 && aimed.camera_deepest == 0);
  CHECK(fabs(shouldered.deepest / hip.deepest - .5) < .05);
  /* the slider to 0 in the middle of a dip (on its way down, deepest, on its way back): the dip goes on as it was,
   * no frame steps by more than the dip's own speed allows (well under the guard) */
  const double moments[3] = {.05, .17, .35};
  for (int k = 0; k < 4; k++)
    for (int j = 0; j < 3; j++) {
      Dip moved = play((Scene){.fps = rates[k], .strength = 2, .height = 30, .slider_at = moments[j]});
      if (!(moved.slider_step > 0 && moved.slider_step < .5 * GUARD_SPEED / rates[k])) printf("slider at %.2f s, %d fps: step %.5f m\n", moments[j], rates[k], moved.slider_step);
      CHECK(moved.slider_step > 0 && moved.slider_step < .5 * GUARD_SPEED / rates[k]);
      CHECK(moved.fastest < .5 * GUARD_SPEED);
    }
  /* the camera's share against the presented eye's jump judge: its step changes by under half the continuity's
   * measure in any frame, the hardest capped landings */
  const TfpContinuityTuning t = TFP_CONTINUITY_DEFAULT;
  CHECK(hardest.camera_step_change < t.pop_m * .5);
  printf("landing dip: hardest camera step change %.4f m at 60 fps (continuity measure %.2f)\n", hardest.camera_step_change, t.pop_m);
}

/* The camera's dip through tfp_continuity_step, jumps looked for in every frame (`detect`): the eye standing, the
 * dip added to it as the helper would add wanted motion. Nothing is carried in any frame. */
static void camera_dip_is_no_jump(void) {
  const TfpContinuityTuning t = TFP_CONTINUITY_DEFAULT;
  for (int fps = 30; fps <= 240; fps = fps == 30 ? 60 : fps == 60 ? 144 : fps == 144 ? 240 : 1000) {
    Rig r;
    rig(&r, 0, 0, 2);
    r.dt = 1.0 / fps;
    TfpContinuity c;
    memset(&c, 0, sizeof c);
    double tick = 0; float carried = 0; int landed = 0;
    const double floor_z = r.s.z;
    for (int i = 0; i < fps * 5; i++) {
      double s = i / (double)fps;  /* a 12 m fall from 0.5 s (down at 2.06 s), then a second from 2.6 s */
      double from = s >= 2.6 ? 2.6 : s >= .5 ? .5 : -1;
      if (from > 0) { double z = floor_z + 12 - .5 * G * (s - from) * (s - from); r.s.z = z > floor_z ? z : floor_z; }
      TfpMotionOutput o = tfp_motion_math_update(&r.m, &r.s, r.dt);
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

/* ---- 4. round 66: what the log is told (src/wire_motion.c, the Feel line's sway= and the landing event's depth=) ---- */
static void telemetry(void) {
  /* idle_offset: the length of the idle sway's (x, y, z) added to the weapon, never more than its three amplitudes */
  Rig r, off;
  rig(&r, 1, 0, 0); rig(&off, 0, 1, 1);
  double most = 0, off_most = 0, bound = sqrt(TFP_IDLE_SWAY_X_M * TFP_IDLE_SWAY_X_M + TFP_IDLE_SWAY_Y_M * TFP_IDLE_SWAY_Y_M +
                                               TFP_IDLE_SWAY_Z_M * TFP_IDLE_SWAY_Z_M);
  for (int i = 0; i < 60 * 30; i++) {
    TfpMotionOutput o = go(&r, 0, 0, 0, 0), q = go(&off, 0, 0, 0, 0);
    if (o.idle_offset > most) most = o.idle_offset;
    if (q.idle_offset > off_most) off_most = q.idle_offset;
  }
  printf("telemetry: idle sway offset at most %.3f mm (bound %.3f mm)\n", most * 1000, bound * 1000);
  CHECK(most > .5 * bound && most <= bound + 1e-12 && off_most == 0);
  /* cant: the signed roll it added (rad), the top to the right when strafing right */
  Rig c;
  rig(&c, 0, 1, 0);
  TfpMotionOutput o;
  for (int i = 0; i < 120; i++) o = go(&c, 2, 0, 0, 0);
  CHECK(o.cant > 0);
  for (int i = 0; i < 120; i++) o = go(&c, -2, 0, 0, 0);
  CHECK(o.cant < 0);
  /* landing_depth: the kick's depth (m) on the landing's frame only, the dip formula at that strength */
  Rig d;
  rig(&d, 0, 0, 1);
  int landings = 0;
  double depth = 0, speed = 0, other = 0, z0 = d.s.z, t = 0;
  for (int i = 0; i < 60 * 4; i++) {
    t += d.dt;
    double s = t - .5, fall_t = sqrt(2 * 2 / G);
    double z = s <= 0 ? z0 : s >= fall_t ? z0 - 2 : z0 - .5 * G * s * s;
    TfpMotionOutput x = go(&d, 0, 0, (z - d.s.z) / d.dt, 0);
    if (x.landed) { landings++; depth = x.landing_depth; speed = x.landing_speed; }
    else if (x.landing_depth != 0) other = x.landing_depth;
  }
  double want = fmin(fmax((speed - TFP_LANDING_DIP_FROM_MS) * TFP_LANDING_DIP_M_PER_MS, 0), TFP_LANDING_DIP_CAP_M);
  printf("telemetry: 2 m fall landed at %.2f m/s, depth %.2f cm\n", speed, depth * 100);
  CHECK(landings == 1 && depth > .005 && fabs(depth - want) < 1e-12 && other == 0);
}

int main(void) {
  configuration();
  idle_sway();
  cant();
  landing_dip();
  camera_dip_is_no_jump();
  telemetry();
  if (failed) { printf("motion feel: %d of %d checks failed\n", failed, checks); return 1; }
  printf("motion feel: %d checks passed (idle sway, cant, landing dip, the camera's dip no jump)\n", checks);
  return 0;
}
