/* Camera damping (beyond retail): how much the view is steadied against the body's own movement. One option, a
 * percentage, gives one time constant; the kick of the view's rotation is low-passed with it (src/camera_lock.h),
 * and so is the eye of the head camera, here: what is low-passed is the head's place against the body root, and
 * the lag of that is what the eye is moved by. No engine reads here. */
#ifndef TFP_CAMERA_DAMP_H
#define TFP_CAMERA_DAMP_H
#include "camera_math.h"

#define TFP_CAMERA_DAMPING_MS 300.0f /* the time constant at 100 % */
#define TFP_EYE_DAMP_LAG_M .10f      /* the most the presented eye is ever behind the true one, under the camera damping option */
#define TFP_EYE_DAMP_RELEASE_MS 40.0f /* the time constant a carried lag is let go on when damping stops */
#define TFP_EYE_DAMP_GONE_M .001f    /* a lag let go this far is gone */
#define TFP_EYE_DAMP_LIMIT_M_S .55f  /* metres a second the limit in force goes down by when a change of camera style lowers it */

/* The option's percentage as a time constant in milliseconds: 0 none, 100 the longest, linear between. */
static inline float tfp_camera_damping_ms(double percent) {
  if (!(percent > 0)) return 0;
  return (float)(percent < 100 ? percent : 100)*TFP_CAMERA_DAMPING_MS/100;
}

/* The camera style (the Bodycam option of the Locked view tab): which of two cameras the lock gives.
 *   Bodycam: the view moves with the head, like a body camera. The kick sliders and the camera damping option
 *            apply as they are; this is what the mod did before the option existed.
 *   Stable (the option off, the default): a steady, traditional first-person camera. The sliders for the kick on
 *            foot and the camera damping are not used; the numbers below are, and they are all of them. */
#define TFP_STABLE_FOOT_KICK 0.0f       /* share of the kick strength on foot: none. Walking, strafing, crouching, a reload, a grenade or a stim do not turn the view */
#define TFP_STABLE_THROWN_KICK .5f      /* share of the "when thrown" strength a thrown or ragdolled body still gives (its limit is not changed) */
#define TFP_STABLE_KICK_DAMP_MS 250.0f  /* the time constant that kick is low-passed with, so being thrown reads as a sway, not a jolt */
#define TFP_STABLE_EYE_DAMP_MS 350.0f   /* the time constant the head camera's eye follows the head with: the head's bobbing and jerks in an action mostly do not reach the view */
#define TFP_STABLE_EYE_LAG_M .25f       /* the most that eye is behind the head: a crouch or going prone (0.5 m, and staying there) is followed within about a second */
/* foot_kick, thrown_kick: what the two kick strengths are multiplied by; kick_damp_ms: the kick's low-pass (0: none);
 * eye_damp_ms, eye_lag_m: the head camera eye's low-pass (0: none) and the most it is behind. */
typedef struct TfpCameraStyle { float foot_kick, thrown_kick, kick_damp_ms, eye_damp_ms, eye_lag_m; } TfpCameraStyle;
/* `damping_ms`: the camera damping option as a time constant (tfp_camera_damping_ms), which only Bodycam uses. */
static inline TfpCameraStyle tfp_camera_style(bool bodycam, float damping_ms) {
  if (bodycam) return (TfpCameraStyle){1.0f, 1.0f, damping_ms, damping_ms, TFP_EYE_DAMP_LAG_M};
  return (TfpCameraStyle){TFP_STABLE_FOOT_KICK, TFP_STABLE_THROWN_KICK, TFP_STABLE_KICK_DAMP_MS, TFP_STABLE_EYE_DAMP_MS, TFP_STABLE_EYE_LAG_M};
}

/* eye: the point last presented, relative to the body root in the root's frame; behind: that point minus the true
 * one; tick: when, in milliseconds; releasing: the lag is being let go (tfp_eye_damp_release), `eye` is not kept;
 * limit, ms: the lag limit and the time constant in force, which are the ones given except after a change of camera
 * style that lowered the limit (tfp_eye_damp_follow); caught: round 55, the place is the catch's (tfp_eye_catch_step),
 * whose lag can be over the limit: a let-go takes no more of it in a frame than it would take of a lag at the limit */
typedef struct TfpEyeDamp { float eye[3], behind[3], limit, ms; double tick; bool known, releasing, caught; } TfpEyeDamp;
static inline void tfp_eye_damp_reset(TfpEyeDamp *d) {
  for (unsigned i = 0; i < 3; ++i) d->eye[i] = d->behind[i] = 0;
  d->limit = d->ms = 0; d->tick = 0; d->known = false; d->releasing = false; d->caught = false;
}
/* One head-camera frame. `wanted` is the true eye relative to the body root, `damp_ms` the time constant (0: no
 * damping), `lag_m` the most the presented eye is ever behind the true one (a camera style's eye_lag_m; not above
 * 0: no damping), `out` the eye to present. Returns how far `out` is behind `wanted`; 0: it is `wanted` itself.
 * It starts again from the true eye after a pause longer than `max_gap_ms`, after an input that is not a number and
 * after a frame without damping. The caller resets it in every frame that is not a head-camera frame, so the change
 * to the head camera itself is not damped here (src/camera_continuity.h takes that).
 * A `lag_m` below the one of the frame before (the camera style went from Stable to Bodycam while a lag was carried)
 * is not in force at once: the clamp would pull the eye by the difference, up to 0.15 m, in that frame. The limit
 * in force goes down to it at TFP_EYE_DAMP_LIMIT_M_S, and until it is there the time constant is not shortened
 * either, so the eye is never moved faster than the camera it comes from moved it. A constant rate and not the
 * 40 ms of tfp_eye_damp_release: that takes more than half of the difference in the first frame at 30 frames a
 * second, this takes 0.018 m, the same way in every frame, and is there within 300 ms. A limit that goes up and a
 * longer time constant pull nothing and are in force at once. With the same `damp_ms` and `lag_m` in every frame
 * the two in force are those, and nothing here differs by a bit. */
static inline float tfp_eye_damp_follow(TfpEyeDamp *d, const float *wanted, double tick, uint32_t max_gap_ms, float damp_ms, float lag_m, float *out) {
  for (unsigned i = 0; i < 3; ++i) out[i] = wanted[i];
  if (!isfinite(wanted[0]) || !isfinite(wanted[1]) || !isfinite(wanted[2]) || !isfinite(tick) || !(damp_ms > 0) || !isfinite(damp_ms) || !(lag_m > 0)) {
    tfp_eye_damp_reset(d); return 0;
  }
  if (!d->known || tick < d->tick || tick-d->tick > max_gap_ms) {
    for (unsigned i = 0; i < 3; ++i) { d->eye[i] = wanted[i]; d->behind[i] = 0; }
    d->limit = lag_m; d->ms = damp_ms; d->tick = tick; d->known = true; d->releasing = false; return 0;
  }
  /* Round 55e: damping again while a lag the catch carried over the limit is being let go (back on foot inside the
   * let-go): the clamp below pulled it to the limit in one frame (0.21 m: tests/camera_catch_helper_test.cpp 9). That
   * lag is the limit in force, and it comes down to the one given at TFP_EYE_DAMP_LIMIT_M_S, as after a change of style. */
  if (d->releasing && d->caught) {
    const float carried = sqrtf(d->behind[0]*d->behind[0]+d->behind[1]*d->behind[1]+d->behind[2]*d->behind[2]);
    if (isfinite(carried) && carried > d->limit) d->limit = carried;
  }
  if (!(lag_m < d->limit)) { d->limit = lag_m; d->ms = damp_ms; }
  else { /* on the way down to a lower limit */
    d->limit -= TFP_EYE_DAMP_LIMIT_M_S*(float)(tick-d->tick)/1000;
    if (d->limit < lag_m) d->limit = lag_m;
    if (damp_ms > d->ms) d->ms = damp_ms;
  }
  if (d->releasing) { /* damping again before the lag was gone: from where the point was shown */
    for (unsigned i = 0; i < 3; ++i) d->eye[i] = wanted[i]+d->behind[i];
    d->releasing = false;
  }
  d->caught = false;
  const float k = 1-expf(-(float)(tick-d->tick)/d->ms); /* the same instant again: 0, and the same answer */
  float behind[3], square = 0;
  for (unsigned i = 0; i < 3; ++i) { d->eye[i] += (wanted[i]-d->eye[i])*k; behind[i] = wanted[i]-d->eye[i]; square += behind[i]*behind[i]; }
  float lag = sqrtf(square);
  if (!isfinite(lag)) { tfp_eye_damp_reset(d); return 0; }
  if (lag > d->limit) { /* pulled along at the limit */
    for (unsigned i = 0; i < 3; ++i) d->eye[i] = wanted[i]-behind[i]*(d->limit/lag);
    lag = d->limit;
  }
  d->tick = tick;
  for (unsigned i = 0; i < 3; ++i) d->behind[i] = d->eye[i]-wanted[i];
  if (!(lag > 0)) return 0;
  for (unsigned i = 0; i < 3; ++i) out[i] = d->eye[i];
  return lag;
}
/* Round 61, THE ROOT ALONE in the damping. What is low-passed is the head against the body root, so a root that the game
 * moves by itself under a head that goes on is, to the damping, the head jumping against it by as much: the lag goes to
 * its limit in that frame and the eye shown goes with the root by that much. Seen in the Bodycam soak of 2026-11-28
 * (72-C, 23:41:33.554; tests/reference/soak-72-root-snap.h): in a dive down a slope the root dropped 1.0 m in one
 * frame and stayed there, the head went on as it went, and the damping's lag went from nothing to its 0.10 m, down: the
 * eye's step changed by 0.19 m where the head's changed by 0.07.
 * So the root's course is kept (its speed in the world over its last frame, and the head's), and a frame in which the
 * root is off its course by TFP_EYE_DAMP_ROOT_ALONE_M or more while the head is off its own by less than half as much
 * is the root alone (and more than two of the course's own steps: see tfp_root_alone_step): `shift` takes how far the
 * root is off its course (in the world), the caller moves the damping's point by as much (tfp_eye_damp_reseat, in the
 * axes it damps in), and the root's course is measured again over the next frame. A body moved whole (the head with
 * the root: 72-C 23:41:34.555, both 0.76 m up) is no root alone and is damped as it always was, as is everything else, to the bit. It starts again after
 * a pause longer than `max_gap_ms`, a clock that went back or an input that is not a number. */
#define TFP_EYE_DAMP_ROOT_ALONE 1        /* tools/harness/replay_filter.c asks: an older header has none of this */
#define TFP_EYE_DAMP_ROOT_ALONE_M .15f   /* the root off its course by this much in a frame, the head by under half as much: the root alone */
#define TFP_EYE_DAMP_ROOT_ALONE_COURSES 2.0f /* ... and by more than this many of its course's own steps (a stop, a turn: at most two) */
#define TFP_EYE_DAMP_ROOT_ALONE_SPEED 15.0f /* ... and off it faster than this, m/s (a hard start from standing: under 10; 72-C's snap 26; not a bound on a body's own change: see below) */
typedef struct TfpRootAlone { float root[3], head[3], root_speed[3], head_speed[3]; double tick; bool known, coursed; } TfpRootAlone;
static inline void tfp_root_alone_reset(TfpRootAlone *r) { memset(r, 0, sizeof *r); }
/* One frame: `root` and `head` in the world. True: the root moved alone; `shift` takes how far (the world's axes).
 * Round 61 review: a root that stops dead under a head that eases to a stop is off its course by its whole step and
 * the head by less than half of that (6.5 m/s at 30 fps: 0.22 m and 0.05 m); taken for the root alone, with the old
 * course kept, every later frame of the root standing was off that course and taken too, and the eye was held 0.10 m
 * (Bodycam) or 0.25 m (Stable) off the head for seconds. A root that does not go faster than its course (it stops,
 * turns or goes back) is off it by at most twice the course's step; a snap is a move well beyond that: 72-C's root
 * was off its course by 0.865 m in a frame in which the course went 0.219 m (3.9 steps). So the root alone needs both
 * TFP_EYE_DAMP_ROOT_ALONE_M and more than TFP_EYE_DAMP_ROOT_ALONE_COURSES steps of its course; and after one, the
 * root's course is measured again before anything is asked (a frame later).
 * Round 61 check: a standing root has a course of 0, so a hard start (the root from standing to a run in one frame,
 * the head easing in over 4) is off its course by its whole step, more than two of none: taken for the root alone at
 * 30 fps and below (20 fps 9 m/s: 0.45 m), it moved the damping's point by the step and the eye's worst step change,
 * a frame later, grew (30 fps 9 m/s: 0.175 -> 0.283 m). How far the root is off its course in a frame, over the frame's
 * time, is how much its speed changed: a start from standing changes it by no more than the body runs (a sprint, under
 * 10 m/s), a snap by far more (72-C: 0.865 m in 33.4 ms, 26 m/s). So the root alone also needs that over
 * TFP_EYE_DAMP_ROOT_ALONE_SPEED. That is no bound on what a body's own move can do (round 62): in soak 34 the root's speed
 * changes by 18.4 m/s in one head-camera frame on foot (02:17:55.002, 15.1 -> 5.0 m/s and turning, the head 0.29 m off
 * its own course) and by 14.5 and 18.6 m/s in frames of a body thrown (02:23:10.327, 0.5 -> 15.0 m/s; 02:22:00.651,
 * 0.6 -> 19.2 m/s; off foot, where nothing is damped). What keeps a body's own change out is the rest of the rule:
 * the head off its own course by half as much or more (it moves with the root), or the root no more than two of its
 * course's steps off it. And the courses hold a stop, or a turn back at the speed it came (2 v dt), not a turn back
 * that comes out faster than it went in: from v to -w the root is (v+w) dt off, more than two steps when w > v; that
 * one is kept out only by the head going with it, or by the speed when v+w is under 15 m/s. */
static inline bool tfp_root_alone_step(TfpRootAlone *r, const float *root, const float *head, double tick, uint32_t max_gap_ms, float *shift) {
  shift[0] = shift[1] = shift[2] = 0;
  if (!tfp_finite3(root) || !tfp_finite3(head) || !isfinite(tick)) { tfp_root_alone_reset(r); return false; }
  const bool again = !r->known || tick < r->tick || tick-r->tick > max_gap_ms;
  const float dt = again ? 0 : (float)(tick-r->tick)/1000;
  if (again || !(dt > 0)) {
    if (again) { r->coursed = false; memcpy(r->root, root, sizeof r->root); memcpy(r->head, head, sizeof r->head); r->tick = tick; r->known = true; }
    return false;
  }
  bool alone = false;
  if (r->coursed) {
    float root_off[3], head_off[3];
    for (unsigned i = 0; i < 3; ++i) { root_off[i] = root[i]-r->root[i]-r->root_speed[i]*dt; head_off[i] = head[i]-r->head[i]-r->head_speed[i]*dt; }
    const float root_far = sqrtf(root_off[0]*root_off[0]+root_off[1]*root_off[1]+root_off[2]*root_off[2]);
    const float head_far = sqrtf(head_off[0]*head_off[0]+head_off[1]*head_off[1]+head_off[2]*head_off[2]);
    const float course = sqrtf(r->root_speed[0]*r->root_speed[0]+r->root_speed[1]*r->root_speed[1]+r->root_speed[2]*r->root_speed[2])*dt;
    alone = root_far >= TFP_EYE_DAMP_ROOT_ALONE_M && root_far > TFP_EYE_DAMP_ROOT_ALONE_COURSES*course &&
            root_far > TFP_EYE_DAMP_ROOT_ALONE_SPEED*dt && head_far < root_far/2;
    if (alone) memcpy(shift, root_off, sizeof root_off);
  }
  for (unsigned i = 0; i < 3; ++i) { r->root_speed[i] = (root[i]-r->root[i])/dt; r->head_speed[i] = (head[i]-r->head[i])/dt; }
  /* After the root alone its course is not known (this frame's move is the snap): it is measured again over the next
   * frame, and nothing is asked in that one. */
  r->coursed = !alone && tfp_finite3(r->root_speed) && tfp_finite3(r->head_speed);
  memcpy(r->root, root, sizeof r->root); memcpy(r->head, head, sizeof r->head); r->tick = tick;
  return alone;
}
/* The damping's point moved with a root that moved alone by `shift` (in the axes the damping works in): the lag is what
 * it was, and the head's place against the root, which jumped by as much the other way, is followed from there. */
static inline void tfp_eye_damp_reseat(TfpEyeDamp *d, const float *shift) {
  if (!d->known || d->releasing || !tfp_finite3(shift)) return;
  for (unsigned i = 0; i < 3; ++i) d->eye[i] -= shift[i];
}
/* The same with the camera damping option's own limit, TFP_EYE_DAMP_LAG_M. */
static inline float tfp_eye_damp_step(TfpEyeDamp *d, const float *wanted, double tick, uint32_t max_gap_ms, float damp_ms, float *out) {
  return tfp_eye_damp_follow(d, wanted, tick, max_gap_ms, damp_ms, TFP_EYE_DAMP_LAG_M, out);
}
/* One frame in which damping has stopped (the body left 'on foot', full aim began) while a lag is carried: the lag
 * is let go on TFP_EYE_DAMP_RELEASE_MS, not dropped in one frame, and nothing new is damped: `behind` takes what to
 * add to the true point this frame, whatever that point does. Returns its length; 0: nothing is carried (any more)
 * and the state is forgotten. `slowly`: and by no more than TFP_EYE_DAMP_LIMIT_M_S (tfp_eye_damp_release_slowly). */
static inline float tfp_eye_damp_let_go(TfpEyeDamp *d, double tick, uint32_t max_gap_ms, bool slowly, float *behind) {
  behind[0] = behind[1] = behind[2] = 0;
  if (!d->known || !isfinite(tick) || tick < d->tick || tick-d->tick > max_gap_ms) { tfp_eye_damp_reset(d); return 0; }
  float keep = expf(-(float)(tick-d->tick)/TFP_EYE_DAMP_RELEASE_MS);
  if (slowly) {
    const float carried = sqrtf(d->behind[0]*d->behind[0]+d->behind[1]*d->behind[1]+d->behind[2]*d->behind[2]);
    const float most = TFP_EYE_DAMP_LIMIT_M_S*(float)(tick-d->tick)/1000;
    if (carried*(1-keep) > most) keep = (carried-most)/carried;
  } else if (d->caught) { /* round 55: the catch's lag over the limit is let go no faster than a lag at the limit */
    const float carried = sqrtf(d->behind[0]*d->behind[0]+d->behind[1]*d->behind[1]+d->behind[2]*d->behind[2]);
    const float most = fmaxf(d->limit*(1-keep), TFP_EYE_DAMP_LIMIT_M_S*(float)(tick-d->tick)/1000);
    if (carried > d->limit && carried*(1-keep) > most) keep = (carried-most)/carried;
  }
  float square = 0;
  for (unsigned i = 0; i < 3; ++i) { d->behind[i] *= keep; square += d->behind[i]*d->behind[i]; }
  const float lag = sqrtf(square);
  if (!isfinite(lag) || lag < TFP_EYE_DAMP_GONE_M) { tfp_eye_damp_reset(d); return 0; }
  for (unsigned i = 0; i < 3; ++i) behind[i] = d->behind[i];
  d->tick = tick; d->releasing = true;
  return lag;
}
static inline float tfp_eye_damp_release(TfpEyeDamp *d, double tick, uint32_t max_gap_ms, float *behind) {
  return tfp_eye_damp_let_go(d, tick, max_gap_ms, false, behind);
}
/* The same where the damping stopped by an option and nothing needs the true eye at once (the camera style went to
 * Bodycam with the camera damping option at 0, or that option was set to 0, while a lag was carried): the 40 ms
 * alone would take 0.14 m of a carried 0.25 m in one frame at 30 frames a second, so the lag is let go by no more
 * than TFP_EYE_DAMP_LIMIT_M_S as well, the rate a lowered limit goes down at. */
static inline float tfp_eye_damp_release_slowly(TfpEyeDamp *d, double tick, uint32_t max_gap_ms, float *behind) {
  return tfp_eye_damp_let_go(d, tick, max_gap_ms, true, behind);
}
/* Round 49: the frame the head camera's eye is damped in (lock_damp_eye in src/camera_helper.c, and
 * tools/harness/replay_filter.c). Until now that was the body root's own axes: the head's place against the root was
 * low-passed as the root sees it. A root that turns under a view that does not (the Stable soak of 2026-11-27, a
 * get-up from lying on the back in the head camera: the view fixed, the root's tilt of 15.5 degrees gone in one frame
 * and its heading turning 16.5 degrees a frame for eight; round 30's whip is the same) then moves the head 0.23 to
 * 0.33 m a frame in those axes where it moves 0.14 to 0.23 m in the world, the 0.25 m limit is reached in one frame,
 * sideways, and the lag swings round with the root: the eye's step changed by 0.29, 0.20, 0.31 and 0.13 m in four
 * frames (tests/reference/soak-60-standup.h). And the tilt going in one frame carried the head 0.30 m in the world
 * without moving it in the root's axes, so nothing of that was damped at all.
 * So the frame is level (its up is the world's), and it turns with the root's heading only as far as the view's
 * heading turns the same way in the same frame:
 *   the body turns with the view (the mouse turns both): the frame is the root's, as before; for a level root to
 *     the bit, the axes themselves are handed back;
 *   the root turns under a still view, or against it: the frame stands still, and what the head does in the world
 *     against the root's place is what is damped;
 *   only the view turns: the root did not, nor does the frame;
 *   the root's heading jumps by more than TFP_DAMP_FRAME_RESEAT in one frame (157 to 180 degrees out of an emote into
 *     a dive backwards): that is no turn, the game has set the axes anew, and the frame goes with them as it always
 *     did. The continuity reads such a frame in the root's axes (THE CUT, src/camera_continuity.h); with the frame
 *     left standing it took the cut up round the wrong way, 0.09 m of step change became 0.26 (soak 29, 16:16:30.8).
 * It starts at the root's heading in the first frame, and again after a pause longer than `max_gap_ms`, a clock that
 * went back or an input that is not a number. Where there is no view to compare with (none given, or straight up or
 * down) the frame turns with the root, as it always did. The lag that is let go when damping stops
 * (tfp_eye_damp_release) is carried in the same frame, so a root that flips under the view (a dive backwards) does
 * not swing it round either.
 * off: how far the root's heading has turned on from the frame's (radians); root_yaw, view_yaw: the headings of the
 * frame before; view_known: that frame had one for the view. */
#define TFP_DAMP_FRAME 1 /* tools/harness/replay_filter.c asks: an older header has none of this */
#define TFP_DAMP_FRAME_RESEAT (TFP_PI/2) /* radians in one frame: more is the game setting the root's axes anew, not a turn */
#define TFP_DAMP_FRAME_SAME 1e-5f /* radians (0.0006 degrees): two turns nearer than this are the same turn */
#define TFP_DAMP_FRAME_LEVEL_MIN 1e-4f /* a forward axis or a view with less than this of level length has no heading */
typedef struct TfpDampFrame { float off, root_yaw, view_yaw; double tick; bool known, view_known; } TfpDampFrame;
static inline void tfp_damp_frame_reset(TfpDampFrame *f) { f->off = f->root_yaw = f->view_yaw = 0; f->tick = 0; f->known = f->view_known = false; }
static inline float tfp_damp_frame_wrap(float angle) { /* into -pi..pi; the angles here are differences of two atan2f */
  if (angle > TFP_PI) angle -= 2*TFP_PI; else if (angle < -TFP_PI) angle += 2*TFP_PI;
  return angle;
}
/* One frame. `root_basis`: the root's axes (rows: right, forward, up); `view`: the view's forward direction in the
 * world, or NULL; `frame` takes the axes to damp in (rows as the root's). True: `frame` is `root_basis` itself, bit
 * for bit (a level root whose every turn so far the view made with it, a first frame, or nothing to work from). */
static inline bool tfp_damp_frame_step(TfpDampFrame *f, const float *root_basis, const float *view, double tick, uint32_t max_gap_ms, float *frame) {
  for (unsigned i = 0; i < 9; ++i) frame[i] = root_basis[i];
  bool finite = isfinite(tick);
  for (unsigned i = 0; i < 9; ++i) finite = finite && isfinite(root_basis[i]);
  if (!finite) { tfp_damp_frame_reset(f); return true; }
  const bool again = !f->known || tick < f->tick || tick-f->tick > max_gap_ms;
  /* a forward axis straight up or down has no heading: the one of the frame before stands (a first frame: the axes) */
  const bool headed = sqrtf(root_basis[3]*root_basis[3]+root_basis[4]*root_basis[4]) >= TFP_DAMP_FRAME_LEVEL_MIN;
  if (!headed && again) { tfp_damp_frame_reset(f); return true; }
  const float root_yaw = headed ? atan2f(root_basis[4], root_basis[3]) : f->root_yaw;
  const bool viewed = view && isfinite(view[0]) && isfinite(view[1]) && sqrtf(view[0]*view[0]+view[1]*view[1]) >= TFP_DAMP_FRAME_LEVEL_MIN;
  const float view_yaw = viewed ? atan2f(view[1], view[0]) : 0;
  if (again) f->off = 0;
  else {
    const float root_turn = tfp_damp_frame_wrap(root_yaw-f->root_yaw);
    const float view_turn = viewed && f->view_known ? tfp_damp_frame_wrap(view_yaw-f->view_yaw) : root_turn;
    float with = 0; /* how far the frame turns: the smaller of the two turns where they are the same way */
    if (fabsf(root_turn) > TFP_DAMP_FRAME_RESEAT) with = root_turn; /* the axes set anew: the frame goes with them */
    else if (root_turn > 0 && view_turn > 0) with = view_turn < root_turn ? view_turn : root_turn;
    else if (root_turn < 0 && view_turn < 0) with = view_turn > root_turn ? view_turn : root_turn;
    /* the view as far or further: off as it was, to the bit (two headings read back through atan2f differ in the last
     * digits where the turns were the same) */
    if (fabsf(root_turn-with) > TFP_DAMP_FRAME_SAME) f->off = tfp_damp_frame_wrap(f->off+(root_turn-with));
  }
  f->root_yaw = root_yaw; f->view_yaw = view_yaw; f->view_known = viewed; f->tick = tick; f->known = true;
  if (f->off == 0 && root_basis[6] == 0 && root_basis[7] == 0 && root_basis[8] == 1) return true; /* the level root's own */
  const float c = cosf(root_yaw-f->off), s = sinf(root_yaw-f->off);
  frame[0] = s; frame[1] = -c; frame[2] = 0;
  frame[3] = c; frame[4] = s; frame[5] = 0;
  frame[6] = 0; frame[7] = 0; frame[8] = 1;
  return false;
}
/* Round 55, THE CATCH: the head camera's eye in the events that snap, and nowhere else (lock_catch_eye in
 * src/camera_helper.c, tools/harness/replay_filter.c "event"). The damping above runs as it always did; this looks at
 * what it would present (the damped head, against the body root, in the world's axes) and lets it through unless its
 * step would change by more than TFP_EYE_CATCH_TRIGGER_M in the frame (what the soak counts as a big step). That is a
 * snap of the damping's own output: a get-up from lying on the back (the root's tilt and heading snapping in one frame
 * with the head riding them rigidly, 0.23 m in the world from rest, then the head rising 0.8 m at 4 to 7 m/s: 0.17 to
 * 0.31 m of step change, every time, in both styles: the soaks of 2026-11-28, Stable #126 and #208, Bodycam #45, #95,
 * #114, #212 and #231), or a dive in the head camera (0.15 to 0.28 m). Round 55's first follower, a second-order filter
 * in every head-camera frame, took those out but doubled the floats (0.40 to 0.56 m of lag) and moved the eye where the
 * damping had been smooth.
 * In such a frame the catch takes over: the eye follows the head itself (not the damped head, so none of the damping's
 * lag is added to its own), its step in the world changing from frame to frame by at most TFP_EYE_CATCH_ACCEL dt^2,
 * more in proportion to a gap over TFP_EYE_CATCH_KNEE_M (so a long snap does not float the eye), never by more than
 * TFP_EYE_CATCH_STEP_M (round 55e: under the soak's big step, whatever the frame's time), and never held back from the
 * root's own change of step (the body's launch or landing), pulled to the head on TFP_EYE_CATCH_PULL_MS and braked so
 * that it arrives at rest on it (at a gap e its speed is the head's own plus at most
 * sqrt(2 TFP_EYE_CATCH_BRAKE TFP_EYE_CATCH_ACCEL e)). (Round 55d bounded the change of its speed against the root and
 * held it within 0.60 m of the head; the root's change came on top of the first, and the second was a pull of its own.)
 * It hands back to the damping from rest to rest: in a frame where the damping, started from where the eye was shown the
 * frame before (a first-order step of the time constant in force and its limit, exactly as tfp_eye_damp_follow makes
 * it), would present the eye within TFP_EYE_CATCH_BACK_M of the catch's place; the damping is then given that place and
 * runs on from it, and every frame is its own again. While the head moves against the root the damping's step lags the
 * head's and the catch's does not, so that is when the head has come to rest.
 * It does not take a snap where jumps are looked for or the continuity carries a correction (`may` false: the
 * continuity takes those up; round 55e the second), nor the root moving by itself (THE ROOT ALONE below), nor one of a
 * damping already at its limit (THE FULL DAMPING below, round 55e), and it never hands back to a damping pulled along at
 * its limit (round 55e). THE FLOAT GUARD (tfp_eye_catch_step_guarded, round 55e) keeps its float near the damping's. A frame THE CUT takes up (`cut`, src/camera_continuity.h tfp_continuity_cuts) is the
 * damping's whatever the catch had: the cut takes the eye's whole step up as a change of camera. `force`: the catch has
 * the eye and does not hand back (a dive in the Stable style, src/camera_helper.c: round 49 let the damping go there on
 * 40 ms, itself a snap of up to 0.14 m). A lag the catch carried over the damping's limit, let go when the damping stops
 * (full aim, off foot, a traversal), goes no faster than a lag at the limit would (tfp_eye_damp_let_go, `caught`).
 * Where nothing snaps the damping's output is presented to the bit.
 * place: the point presented the frame before, against the root (world axes); speed: its speed (m/s; known from the
 * second frame); head: the head against the root the frame before; root: the root in the world the frame before; on:
 * the catch has the eye. */
#define TFP_EYE_CATCH 1                 /* tools/harness/replay_filter.c asks: an older header has none of this */
#define TFP_EYE_CATCH_DIVE 1            /* round 62: tfp_eye_catch_step_dived; tools/harness/replay_filter.c asks */
#define TFP_EYE_CATCH_TRIGGER_M .10f    /* the damping's step changing by more than this in a frame: a snap (round 55e: was 0.06, the soak's big step;
                                         * the 0.06 to 0.09 m engages, 25 10:14:28.671, 27 12:52:57.938, 60-A 19:34:00.991 and 30 16:38:02.152, took
                                         * nothing out and left floats and steps worse than the damping's after them) */
#define TFP_EYE_CATCH_ACCEL 60.0f       /* m/s^2: the most the catch's speed changes by (round 55e: was 33; TFP_EYE_CATCH_STEP_M bounds a frame now) */
#define TFP_EYE_CATCH_PULL_MS 60.0f     /* the time constant the catch closes a small gap on */
#define TFP_EYE_CATCH_BRAKE .5f         /* share of TFP_EYE_CATCH_ACCEL it plans to brake with */
#define TFP_EYE_CATCH_BACK_M .003f      /* the damping takes the eye back within this of the catch's place */
#define TFP_EYE_CATCH_KNEE_M .30f       /* a gap over this lets the speed change faster, in proportion */
#define TFP_EYE_CATCH_STEP_M .058f      /* round 55e: the most the eye's step in the world changes by in a frame the catch has it (under the soak's 0.06 m) */
#define TFP_EYE_CATCH_ROOT_ALONE_M .15f /* the root moved this far in a frame, the head under half as far in the world: the root alone */
#define TFP_EYE_CATCH_FULL .95f         /* round 55e: the damping's lag this share of its limit or more: it already follows the head at the limit */
#define TFP_EYE_CATCH_GUARD_M .025f      /* round 55e, THE FLOAT GUARD: the eye's least offset over the time below this much over the damping's alone ... */
#define TFP_EYE_CATCH_GUARD_MS 300.0     /* ... over this long (tools/harness/trace.py FLOAT_MS, the soak's float) ... */
#define TFP_EYE_CATCH_GUARD_UNDER_M .004f /* ... lets the step change by as much as the damping's alone would, less this */
#define TFP_EYE_CATCH_SEEN 96u            /* frames remembered for it (300 ms at 320 frames a second) */
/* THE FLOAT GUARD's memory: when, how far the eye shown and the damping alone were from the head, a ring; the
 * damping alone in the world the two frames before (shadows: how many of them are known); last: the last frame's time */
typedef struct TfpEyeCatchGuard { double tick[TFP_EYE_CATCH_SEEN], last; float eye[TFP_EYE_CATCH_SEEN], alone[TFP_EYE_CATCH_SEEN], shadow1[3], shadow2[3]; unsigned count, next, shadows; } TfpEyeCatchGuard;
#define TFP_EYE_CATCH_WENT_MS 100.0f    /* round 62 check: how long the head's move is remembered for NOT PAST THE HEAD ... */
#define TFP_EYE_CATCH_WENT_M .05f       /* ... and how far it must have gone lately for there to be a way it is going */
#define TFP_EYE_CATCH_DIVE_ALONE_MS 200.0 /* round 62 check: so long after THE ROOT ALONE a dive does not let the catch past THE FULL DAMPING */
/* root_speed: the root's speed over the frame before (m/s), when root_speed_known; last_dt: that frame's time (s);
 * dived (round 62 check): the catch has the eye because a dive let it past THE FULL DAMPING (it never carries the eye
 * past the head: NOT PAST THE HEAD, below); went: the head's move against the root lately (TFP_EYE_CATCH_WENT_MS) */
/* alone_tick: the last frame read as THE ROOT ALONE, when alone_seen */
typedef struct TfpEyeCatch { float place[3], speed[3], head[3], root[3], root_speed[3], went[3], last_dt; double tick, alone_tick; bool known, speed_known, on, root_known, root_speed_known, dived, alone_seen; TfpEyeCatchGuard guard; } TfpEyeCatch;
static inline void tfp_eye_catch_reset(TfpEyeCatch *c) {
  for (unsigned i = 0; i < 3; ++i) c->place[i] = c->speed[i] = c->head[i] = c->root[i] = c->root_speed[i] = c->went[i] = 0;
  c->last_dt = 0; c->tick = c->alone_tick = 0; c->known = c->speed_known = c->on = c->root_known = c->root_speed_known = c->dived = c->alone_seen = false;
  memset(&c->guard, 0, sizeof c->guard);
}
enum { TFP_EYE_CATCH_DAMPING = 0, TFP_EYE_CATCH_ON = 1, TFP_EYE_CATCH_BACK = 2 };
/* One head-camera frame the damping ran in. `head`: the head against the root (world axes); `damped`: the damping's
 * point for this frame, the same way; `damp_ms`, `limit`: the damping's time constant and lag limit in force (the
 * hand-back's step). `out` takes the point to present. Returns TFP_EYE_CATCH_DAMPING (`out` is `damped`, to the
 * bit), TFP_EYE_CATCH_ON (the catch's point: the caller gives the damping that place, so a lag it lets go is this
 * one) or TFP_EYE_CATCH_BACK (handed back in this frame: `out` is the damping's step from the catch's last place,
 * and the caller gives the damping that place). It starts again (the damping's point) after a pause longer than
 * `max_gap_ms`, a clock that went back and an input that is not a number. */
static inline int tfp_eye_catch_core(TfpEyeCatch *c, const float *head, const float *damped, double tick, uint32_t max_gap_ms, float damp_ms, float limit,
                                     const float *root, bool may, bool cut, bool force, bool dive, float allowed, float *out) {
  for (unsigned i = 0; i < 3; ++i) out[i] = damped[i];
  if (!tfp_finite3(head) || !tfp_finite3(damped) || !isfinite(tick)) { tfp_eye_catch_reset(c); return TFP_EYE_CATCH_DAMPING; }
  if (!c->known || tick < c->tick || tick-c->tick > max_gap_ms) {
    tfp_eye_catch_reset(c);
    for (unsigned i = 0; i < 3; ++i) { c->place[i] = damped[i]; c->head[i] = head[i]; }
    c->tick = tick; c->known = true;
    c->root_known = root && tfp_finite3(root);
    if (c->root_known) for (unsigned i = 0; i < 3; ++i) c->root[i] = root[i];
    return TFP_EYE_CATCH_DAMPING;
  }
  const float dt = (float)(tick-c->tick)/1000;
  if (!(dt > 0)) { /* the same instant again: the same answer */
    if (!c->on) return TFP_EYE_CATCH_DAMPING;
    for (unsigned i = 0; i < 3; ++i) out[i] = c->place[i];
    return TFP_EYE_CATCH_ON;
  }
  /* THE ROOT ALONE: the game re-seating the body root by itself (the head still in the world, the root on by 0.3 to 0.6 m
   * in one frame). Against the root that is the head jumping back; it is the continuity's to read (its re-seat), and
   * no snap: the catch does not take it, and where it has the eye it keeps it where it was in the world. */
  bool alone = false;
  /* round 55e: the root's step this frame and its speed the frame before, for the bound on the eye's step in the world */
  float root_step[3] = {0, 0, 0}, root_before[3] = {0, 0, 0}; const float last_dt = c->last_dt;
  const bool root_steps = root && tfp_finite3(root) && c->root_known && c->root_speed_known && last_dt > 0;
  if (root_steps) for (unsigned i = 0; i < 3; ++i) { root_step[i] = root[i]-c->root[i]; root_before[i] = c->root_speed[i]*last_dt; }
  c->root_speed_known = root && tfp_finite3(root) && c->root_known;
  for (unsigned i = 0; i < 3; ++i) c->root_speed[i] = c->root_speed_known ? (root[i]-c->root[i])/dt : 0;
  c->last_dt = dt;
  if (root && tfp_finite3(root) && c->root_known) {
    float root_moved[3], went = 0;
    for (unsigned i = 0; i < 3; ++i) { root_moved[i] = root[i]-c->root[i]; went += (head[i]+root_moved[i]-c->head[i])*(head[i]+root_moved[i]-c->head[i]); }
    const float far_root = sqrtf(root_moved[0]*root_moved[0]+root_moved[1]*root_moved[1]+root_moved[2]*root_moved[2]);
    if (far_root >= TFP_EYE_CATCH_ROOT_ALONE_M && sqrtf(went) < far_root/2) {
      alone = true; c->alone_seen = true; c->alone_tick = tick;
      if (c->on) for (unsigned i = 0; i < 3; ++i) { c->place[i] -= root_moved[i]; c->head[i] -= root_moved[i]; }
    }
  }
  c->root_known = root && tfp_finite3(root);
  if (c->root_known) for (unsigned i = 0; i < 3; ++i) c->root[i] = root[i];
  { /* round 62 check: the head's move lately, for NOT PAST THE HEAD (read only there); not over the root alone's frame */
    const float keep = expf(-dt*1000/TFP_EYE_CATCH_WENT_MS);
    for (unsigned i = 0; i < 3; ++i) c->went[i] = c->went[i]*keep+(alone ? 0 : head[i]-c->head[i]);
  }
  if (cut) { /* the continuity takes this step up whole, as a change of camera: the damping's, and its speed is not known */
    for (unsigned i = 0; i < 3; ++i) { c->place[i] = damped[i]; c->speed[i] = 0; c->head[i] = head[i]; }
    c->tick = tick; c->on = false; c->speed_known = false; c->dived = false;
    return TFP_EYE_CATCH_DAMPING;
  }
  if (!c->on && !force) {
    float speed[3], change = 0;
    for (unsigned i = 0; i < 3; ++i) { speed[i] = (damped[i]-c->place[i])/dt; change += (speed[i]-c->speed[i])*(speed[i]-c->speed[i]); }
    /* Round 55e, THE FULL DAMPING: a damping whose lag was at its limit the frame before already moves the eye with the
     * head; the head running on is its snap (Bodycam 27 13:08:22.449 and 29 16:20:09.050: taken, the eye went 0.45 m
     * behind for 300 ms where the damping held 0.10 m, and a native entry came after), not one the catch can take out
     * without floating the eye beyond the limit.
     * Round 62: not in a dive (`dive`, the binder's word, src/mod_view.c): there the head's own landing comes under a
     * damping at its limit (the Bodycam soak of 2026-11-28, 74-C 03:10:28.768, a dive backwards: the head dropping 0.26
     * and 0.24 m in two frames and stopping dead under the 0.10 m limit, 0.228 and 0.219 m of step change), and taken
     * the eye comes down 0.075 and 0.047 m (tests/reference/soak-74-dive-back.h). Every Bodycam soak with the dive told
     * (68-C, 70-C, 72-C, 74-C) replayed: that landing is the only place that changes. The full damping's own cases (an
     * emote and a melee, Bodycam 27 and 29) are no dive and are kept off as before. Such a catch (`dived`) never takes
     * the eye past the head (NOT PAST THE HEAD, below). And not within TFP_EYE_CATCH_DIVE_ALONE_MS of THE ROOT ALONE
     * (the round 62 check): a root snapping alone in a dive with the head going with it over 70 ms left the damping at
     * its limit, the dive let the catch in on the head's catching up, and it ran the eye 3.4 m away at 20 frames a
     * second (1.3 to 3.0 m at 30 jittered); THE FULL DAMPING had kept it off there, and keeps it off again. */
    float held = 0;
    for (unsigned i = 0; i < 3; ++i) held += (c->place[i]-c->head[i])*(c->place[i]-c->head[i]);
    const bool dived = dive && !(c->alone_seen && tick-c->alone_tick <= TFP_EYE_CATCH_DIVE_ALONE_MS);
    const bool at_limit = limit > 0 && sqrtf(held) >= TFP_EYE_CATCH_FULL*limit, full = !dived && at_limit;
    if (!may || alone || full || !c->speed_known || !(sqrtf(change)*dt > TFP_EYE_CATCH_TRIGGER_M)) { /* the damping's, to the bit */
      for (unsigned i = 0; i < 3; ++i) { c->place[i] = damped[i]; c->speed[i] = speed[i]; c->head[i] = head[i]; }
      c->tick = tick; c->speed_known = !alone; /* the root alone: no speed of the eye's against it */
      return TFP_EYE_CATCH_DAMPING;
    }
    c->dived = at_limit; /* taken where only the dive let it */
  }
  c->on = true;
  float gap[3], size = 0, wanted[3], change[3], change_size = 0, next[3];
  for (unsigned i = 0; i < 3; ++i) { gap[i] = c->head[i]-c->place[i]; size += gap[i]*gap[i]; }
  size = sqrtf(size);
  const float pull = size > 0 ? fminf(1000/TFP_EYE_CATCH_PULL_MS, sqrtf(2*TFP_EYE_CATCH_BRAKE*TFP_EYE_CATCH_ACCEL/size)) : 0;
  /* Round 55e: the bound is on the eye's step in the world, from frame to frame, the measure the soak counts (round 55d
   * bounded the change of its speed against the root: the root's own change came on top, 0.06 to 0.13 m of step change
   * at a dive's launch where the damping had 0.04, and frames of 50 to 90 ms let 0.27 m through). The step the frame
   * before (the eye's against the root, and the root's own) and the one wanted now (the head's step, closing the gap)
   * differ by at most TFP_EYE_CATCH_ACCEL dt^2 (more in proportion to a gap over the knee) and never by more than
   * TFP_EYE_CATCH_STEP_M. Where the root's steps are not known (a first frame, the root alone) its own is left out. */
  const bool rooted = root_steps && !alone;
  float before[3], step[3];
  for (unsigned i = 0; i < 3; ++i) {
    wanted[i] = (head[i]-c->head[i])/dt+gap[i]*pull;
    before[i] = c->speed[i]*(last_dt > 0 ? last_dt : dt)+(rooted ? root_before[i] : 0);
    change[i] = wanted[i]*dt+(rooted ? root_step[i] : 0)-before[i]; change_size += change[i]*change[i];
  }
  change_size = sqrtf(change_size);
  /* The root's own change of step is the body's (a dive's launch and landing): the eye is never held back from it, so
   * the bound is at least that (a launch of 6 m/s from one frame to the next at 60 frames a second held the eye 0.3 m
   * behind the head under the bound alone). */
  float root_change = 0;
  if (rooted) for (unsigned i = 0; i < 3; ++i) root_change += (root_step[i]-root_before[i])*(root_step[i]-root_before[i]);
  const float most = fmaxf(fmaxf(fminf(TFP_EYE_CATCH_ACCEL*dt*dt*fmaxf(1, size/TFP_EYE_CATCH_KNEE_M), TFP_EYE_CATCH_STEP_M), allowed), sqrtf(root_change));
  /* Round 62 check, NOT PAST THE HEAD (a catch a dive let in; below): `way`, the way the head has been going lately
   * (against the root, over TFP_EYE_CATCH_WENT_MS), where it has gone more than TFP_EYE_CATCH_WENT_M that way. */
  float way[3] = {0, 0, 0};
  bool wayed = false;
  if (c->dived) {
    const float went = sqrtf(c->went[0]*c->went[0]+c->went[1]*c->went[1]+c->went[2]*c->went[2]);
    if (went > TFP_EYE_CATCH_WENT_M) { wayed = true; for (unsigned i = 0; i < 3; ++i) way[i] = c->went[i]/went; }
  }
  const float scale = change_size > most ? most/change_size : 1;
  for (unsigned i = 0; i < 3; ++i) { step[i] = before[i]+change[i]*scale-(rooted ? root_step[i] : 0); next[i] = c->place[i]+step[i]; }
  int result = TFP_EYE_CATCH_ON;
  if (!force && damp_ms > 0 && isfinite(damp_ms) && limit > 0) { /* the damping's step from the catch's last place */
    const float k = 1-expf(-(float)(tick-c->tick)/damp_ms);
    float back[3], lag = 0, apart = 0;
    for (unsigned i = 0; i < 3; ++i) { back[i] = c->place[i]+(head[i]-c->place[i])*k; lag += (back[i]-head[i])*(back[i]-head[i]); }
    lag = sqrtf(lag);
    for (unsigned i = 0; i < 3; ++i) apart += (back[i]-next[i])*(back[i]-next[i]);
    /* round 55e: not where that step is pulled along at the limit: that is no rest (60-A 19:40:26.775: handed back in the
     * frame it was taken, the damping then snapped 0.18 and 0.24 m at its limit) */
    if (lag <= limit && sqrtf(apart) <= TFP_EYE_CATCH_BACK_M) { memcpy(next, back, sizeof next); result = TFP_EYE_CATCH_BACK; c->on = false; }
  }
  /* Round 62 check, NOT PAST THE HEAD. A catch a dive let past THE FULL DAMPING takes the damping's speed over at its
   * limit (the eye going with the head at 7 to 10 m/s). Where the head then stops dead (a dive's landing) or a root
   * snapping alone has the eye run on to it, the catch's bound (60 m/s^2, 0.058 m a frame) kept the eye going on past
   * the head: 0.32 m below a stopped head for 7 frames at 60 frames a second, 0.54 m at 10 m/s (a prone head is 0.3 to
   * 0.4 m off the ground: the floor), and a root snapping alone in a dive ran it away by 3.4 m at 20 frames a second.
   * The damping never goes past the head. So, that way (`way`, the head's way lately):
   *   THE APPROACH: an eye behind the head by `gap` comes no nearer in a frame than it could still stop from in what is
   *     left, braking TFP_EYE_CATCH_STEP_M a frame: c with c (c/m+1)/2 = gap-c, c = (-3m+sqrt(9m^2+8m gap))/2. So it
   *     slows as it comes up to the head, instead of meeting it at speed;
   *   THE STOP: it never goes further ahead of the head than it was (and never from behind it to ahead); where the step
   *     would, it stops there, and its speed that way is the head's (what it carried is dropped).
   * A catch a dive did not let in is as before, to the bit. */
  if (wayed && result == TFP_EYE_CATCH_ON) {
    float ahead = 0, was = 0;
    for (unsigned i = 0; i < 3; ++i) { ahead += (next[i]-head[i])*way[i]; was += (c->place[i]-head[i])*way[i]; }
    if (was < 0) { /* THE APPROACH */
      const float m = TFP_EYE_CATCH_STEP_M, gap = -was, closest = (-3*m+sqrtf(9*m*m+8*m*gap))/2, closer = gap+ahead;
      if (closer > closest) { for (unsigned i = 0; i < 3; ++i) next[i] -= (closer-closest)*way[i]; ahead -= closer-closest; }
    }
    const float may_be = fmaxf(was, 0);
    if (ahead > may_be) { /* THE STOP */
      float over = ahead-may_be, going = 0;
      for (unsigned i = 0; i < 3; ++i) next[i] -= over*way[i];
      for (unsigned i = 0; i < 3; ++i) going += ((next[i]-c->place[i])-(head[i]-c->head[i]))/dt*way[i];
      for (unsigned i = 0; i < 3; ++i) { c->speed[i] = (next[i]-c->place[i])/dt-(going > 0 ? going*way[i] : 0); c->place[i] = next[i]; c->head[i] = head[i]; out[i] = next[i]; }
      c->tick = tick; c->speed_known = true;
      return result;
    }
  }
  if (!c->on) c->dived = false;
  for (unsigned i = 0; i < 3; ++i) { c->speed[i] = (next[i]-c->place[i])/dt; c->place[i] = next[i]; c->head[i] = head[i]; out[i] = next[i]; }
  c->tick = tick; c->speed_known = true;
  return result;
}
/* tfp_eye_catch_step with THE FLOAT GUARD (round 55e). `shadow`: the damping's point for this frame had the catch never
 * had the eye (the same time constant and limit run on from where it was when the catch took the eye; while the catch
 * does not have it, `damped` itself), against the root in the world's axes; NULL: no guard.
 * The soak's float is the eye's least offset from the head over 300 ms. The catch, holding the step's change under
 * TFP_EYE_CATCH_STEP_M, can be behind the head for longer than the damping would be where the head runs on (Bodycam
 * dives and their swaps, 52-C 23:36:21.8, 38 10:27:43.8, 36 07:03:27.2: the damping snapping 0.11 to 0.25 m a frame at
 * its 0.10 m limit, the catch 0.06 to 0.07 m off the head for 300 ms where the damping had come within 0.01 to 0.03 m
 * of it between its snaps). Where the eye's least offset over the last TFP_EYE_CATCH_GUARD_MS is more than
 * TFP_EYE_CATCH_GUARD_M over the damping's alone, the step may change by as much as the damping's alone does in this
 * frame (less TFP_EYE_CATCH_GUARD_UNDER_M): never more abruptly than the eye would have moved without the catch, and
 * nearer the head by that. Nothing else is different, and where it does not apply every frame is tfp_eye_catch_step's.
 * `dive` (round 62, tfp_eye_catch_step_dived): the frame is in a dive, where THE FULL DAMPING does not keep the catch
 * off; false is tfp_eye_catch_step_guarded, to the bit. */
static inline int tfp_eye_catch_step_dived(TfpEyeCatch *c, const float *head, const float *damped, const float *shadow, double tick, uint32_t max_gap_ms,
                                           float damp_ms, float limit, const float *root, bool may, bool cut, bool force, bool dive, float *out) {
  TfpEyeCatchGuard *g = &c->guard;
  const bool given = shadow && tfp_finite3(shadow) && tfp_finite3(head) && isfinite(tick);
  if (!given || !c->known || !(tick >= g->last) || tick-g->last > max_gap_ms) { g->count = g->next = g->shadows = 0; }
  float world[3] = {0, 0, 0}, allowed = 0;
  const bool rooted = root && tfp_finite3(root);
  if (given) for (unsigned i = 0; i < 3; ++i) world[i] = (rooted ? root[i] : 0)+shadow[i];
  if (given && tick > g->last && g->shadows >= 2 && g->count > 0) {
    float alone_change = 0, eye_least = INFINITY, alone_least = 0;
    for (unsigned i = 0; i < 3; ++i) {
      const float d = world[i]-2*g->shadow1[i]+g->shadow2[i]; alone_change += d*d;
      alone_least += (shadow[i]-head[i])*(shadow[i]-head[i]);
    }
    alone_change = sqrtf(alone_change); alone_least = sqrtf(alone_least);
    for (unsigned k = 0; k < g->count; ++k) {
      const unsigned j = (g->next+TFP_EYE_CATCH_SEEN-1-k)%TFP_EYE_CATCH_SEEN;
      if (tick-g->tick[j] > TFP_EYE_CATCH_GUARD_MS) break;
      if (g->eye[j] < eye_least) eye_least = g->eye[j];
      if (g->alone[j] < alone_least) alone_least = g->alone[j];
    }
    if (eye_least > alone_least+TFP_EYE_CATCH_GUARD_M) allowed = alone_change-TFP_EYE_CATCH_GUARD_UNDER_M;
  }
  const bool again = given && !(tick > g->last) && g->count > 0; /* the same instant again: remembered once */
  const int result = tfp_eye_catch_core(c, head, damped, tick, max_gap_ms, damp_ms, limit, root, may, cut, force, dive, allowed, out);
  if (given && c->known && !again) {
    float shown_off = 0, alone_off = 0;
    for (unsigned i = 0; i < 3; ++i) { shown_off += (out[i]-head[i])*(out[i]-head[i]); alone_off += (shadow[i]-head[i])*(shadow[i]-head[i]); }
    g->tick[g->next] = tick; g->eye[g->next] = sqrtf(shown_off); g->alone[g->next] = sqrtf(alone_off);
    g->next = (g->next+1)%TFP_EYE_CATCH_SEEN; if (g->count < TFP_EYE_CATCH_SEEN) ++g->count;
    for (unsigned i = 0; i < 3; ++i) { g->shadow2[i] = g->shadow1[i]; g->shadow1[i] = world[i]; }
    if (g->shadows < 2) ++g->shadows;
    g->last = tick;
  }
  return result;
}
static inline int tfp_eye_catch_step_guarded(TfpEyeCatch *c, const float *head, const float *damped, const float *shadow, double tick, uint32_t max_gap_ms,
                                             float damp_ms, float limit, const float *root, bool may, bool cut, bool force, float *out) {
  return tfp_eye_catch_step_dived(c, head, damped, shadow, tick, max_gap_ms, damp_ms, limit, root, may, cut, force, false, out);
}
static inline int tfp_eye_catch_step(TfpEyeCatch *c, const float *head, const float *damped, double tick, uint32_t max_gap_ms, float damp_ms, float limit,
                                     const float *root, bool may, bool cut, bool force, float *out) {
  return tfp_eye_catch_step_guarded(c, head, damped, NULL, tick, max_gap_ms, damp_ms, limit, root, may, cut, force, out);
}
#endif
