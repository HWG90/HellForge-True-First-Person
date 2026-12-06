/* The glide of the head camera's eye to the incoming weapon's eye. The helper holds the eye of the native view
 * through a weapon swap as a difference from the head camera's own eye (eye_delta, in the body root's frame); when
 * the weapon identity changes and the incoming weapon's eye is remembered, that difference is moved to the incoming
 * one's while the swap has the view in the head camera, so the native view returns to a camera that is already
 * there. The arithmetic only: no engine reads here. */
#ifndef TFP_CAMERA_GLIDE_H
#define TFP_CAMERA_GLIDE_H
#include "camera_math.h"

/* Retail's glide, one frame: `value` goes to `target` on a time constant of 70 ms; `dt` in seconds. True: it moved
 * (by more than 0.000001 m along an axis). 1-exp(-t/70 ms) of the way after t whatever the frames, so it never ends
 * (1.4 % is left after 300 ms), and it starts at full speed: the first frame is its largest, 38 % of the way at 33 ms
 * a frame. */
static inline bool tfp_eye_glide_retail(float *value, const float *target, float dt) {
  const float step = dt > 0 ? 1-expf(-dt/.07f) : 0; bool moved = false;
  for (unsigned axis = 0; axis < 3; ++axis) {
    const float change = (target[axis]-value[axis])*step;
    if (fabsf(change) > 1e-6f) moved = true;
    value[axis] += change;
  }
  return moved;
}

/* The glide under the camera lock (beyond retail). Retail's begins with its largest step, and in a frame held by the
 * lock the continuity filter (src/camera_continuity.h) takes that up as the eye re-seated and carries it: seen in the
 * soak of 2026-11-23 on 0.6.0-feel.44 (tests/reference/soak-19-glide.h), where in 45 of 69 swaps the head camera's eye
 * changed its step by 0.06 m or more in the glide's first frame (0.344 m at most) and the presented eye then stood
 * 0.25 to 0.47 m from the wanted one, the catch-up started again and again, for over a second.
 * The gentle glide begins from rest and ends at rest, at the target itself: the eye gathers way at an even rate for
 * the first TFP_EYE_GLIDE_SHARE of its time and loses it at an even rate for what is left, so its velocity has no jump
 * anywhere and its step changes from frame to frame by that rate times the frame's time squared and no more.
 *  - The time follows from the distance, so that the eye gathers way at TFP_EYE_GLIDE_ACCEL:
 *    sqrt(2 d / (share * accel)), between TFP_EYE_GLIDE_MIN_MS and TFP_EYE_GLIDE_MAX_MS. 14 m/s^2 is what the filter
 *    follows at 30 frames a second without taking anything up (a step is a jump there from 0.04 m off the eye's speed
 *    averaged over 50 ms: 17 m/s^2 kept up; any slowing down is followed), and slowing down is then 21 m/s^2, 0.023 m
 *    of step change a frame. The 150 ms at least are for the short swaps: in that soak the head camera had the view
 *    for nine frames after the weapon identity changed in 45 swaps (300 to 302 ms) and for five (167 ms) in 15 more,
 *    whose glides were 0.07 m or less. (Retail's was 88 % there after 150 ms, 97 % after 250 and 98.6 % after 300.)
 *  - GATE. 250 ms at most, and a way that cannot be gone in that at 14 m/s^2 (more than TFP_EYE_GLIDE_FAR_M, 0.2625 m)
 *    is glided on retail's 70 ms under the lock as well (tfp_eye_glide_lock_step), the filter hiding it as before.
 *    Tried through the filter (tools/harness/glide_filter.c) and not kept for those:
 *      - 300 ms, the whole of what a swap leaves, for every way: 0.47 m is then gone at 17.4 m/s^2 with nothing taken
 *        up (0.027 m carried for retail's 0.317 m at 33 ms a frame), but the glide ends in the head camera's last
 *        frame and the speed the filter still keeps for it is lent to the native view (THE LENT SPEED there): at
 *        50 ms a frame in a sprint the presented eye's step changed by 0.101 to 0.104 m in the frame after, where it
 *        had been 0.086 m. And a way of 0.63 m (the logged swap) needs 23 m/s^2, is taken up in part, and a frame
 *        of that swap showed 0.081 m of step change where retail's glide gave 0.054 m.
 *      - 300 ms for ways up to the 0.378 m that 14 m/s^2 allows in it: the same at 50 ms a frame in a sprint for a
 *        way of 0.37 m, 0.086 to 0.089 m for 0.071 m.
 *    With 250 ms a frame at 20 frames a second is left between the glide's end and the swap's, and over 96 made-up
 *    swaps (0.07 to 0.47 m, a walk and a sprint, 8 to 50 ms a frame, both camera styles) the presented eye's step
 *    changes by more in none. What is left as it was: in that soak 50 of the 69 glides were longer than 0.2625 m (34
 *    of them 0.37 to 0.47 m); of the 10 between that and the 0.105 m from which retail's first frame is a jump at 30
 *    frames a second, five were taken up (0.058 to 0.118 m carried), and those are what the gentle glide is for.
 *  - The glide is a place for every time, not a step for every frame: the same place at the same time whatever the
 *    frames, a long frame included.
 *  - A target that changes while the eye is under way (a second swap inside the first) begins a glide from where the
 *    eye is with the speed it has, to the new target. Its time is that of its distance, and no less than the eye
 *    needs to turn round at the slowing-down rate (speed * (1 - share^2) / (share^2 * accel)), within the same 250 ms.
 *    The eye may pass a target that has come too near to stop at, and comes back to it.
 *  - The caller's value is the state: an eye that is not where the last frame left it (the helper set it anew from
 *    the native view, or let it go) begins a glide from rest, and so does the first frame after tfp_eye_glide_reset.
 *  - With no target any more while the eye is under way, tfp_eye_glide_rest brings it to rest at the slowing-down
 *    rate, where retail's stops in the frame (it is slow by then; this one is fastest in the middle). */
#define TFP_EYE_GLIDE_ACCEL 14.0f    /* m/s^2 the eye gathers way at, where the longest time allows */
#define TFP_EYE_GLIDE_CROUCH_ACCEL 9.0f
#define TFP_EYE_GLIDE_SHARE .6f      /* of a glide's time is gathering way; the rest is slowing down, 1.5 times as hard */
#define TFP_EYE_GLIDE_MIN_MS 150.0f
#ifndef TFP_EYE_GLIDE_MAX_MS         /* (tools/harness/glide_filter.c can be built with another, to see what was tried) */
#define TFP_EYE_GLIDE_MAX_MS 250.0f
#endif
/* the longest way that is gone at TFP_EYE_GLIDE_ACCEL within TFP_EYE_GLIDE_MAX_MS: 0.2625 m */
#define TFP_EYE_GLIDE_FAR_M (TFP_EYE_GLIDE_SHARE*TFP_EYE_GLIDE_ACCEL*(TFP_EYE_GLIDE_MAX_MS/1000)*(TFP_EYE_GLIDE_MAX_MS/1000)/2)
#define TFP_EYE_GLIDE_LOW_SWAP_MS 320.0f

/* from, speed: where the glide began and with what speed (m/s); top: its speed when the gathering of way ends;
 * target: where it ends; at: the eye as the last frame left it; elapsed, rise, duration: ms since it began, the
 * time it gathers way for, its whole time. */
/* slow: the hardest rate (m/s^2) the glide changes its speed at; goal: a release's own target, where `target` is where
 * its first stage ends (THE TAKE-OVER). */
typedef enum TfpEyeSwapPace { TFP_EYE_SWAP_STANDARD, TFP_EYE_SWAP_PRONE, TFP_EYE_SWAP_CROUCHED } TfpEyeSwapPace;
typedef struct TfpEyeGlide { bool active, retail, release; TfpEyeSwapPace pace; float from[3], speed[3], top[3], target[3], at[3], elapsed, rise, duration,
  slow, goal[3], swap_goal[3]; } TfpEyeGlide;
static inline void tfp_eye_glide_reset(TfpEyeGlide *g) { memset(g, 0, sizeof *g); }
/* The glide's place and speed `ms` after it began. */
static inline void tfp_eye_glide_at(const TfpEyeGlide *g, float ms, float *value, float *speed) {
  if (!(ms < g->duration)) { for (unsigned i = 0; i < 3; ++i) { value[i] = g->target[i]; speed[i] = 0; } return; }
  const float rise = g->rise/1000, fall = (g->duration-g->rise)/1000, t = ms/1000;
  for (unsigned i = 0; i < 3; ++i) {
    if (ms < g->rise) {
      const float rate = (g->top[i]-g->speed[i])/rise;
      value[i] = g->from[i]+g->speed[i]*t+rate*t*t/2; speed[i] = g->speed[i]+rate*t;
    } else {
      const float later = t-rise, rate = g->top[i]/fall;
      value[i] = g->from[i]+(g->speed[i]+g->top[i])*rise/2+g->top[i]*later-rate*later*later/2; speed[i] = g->top[i]-rate*later;
    }
  }
}
/* A glide from `from` with `speed` to `target` that gathers way at `accel` where its time allows, in min_ms to max_ms. */
static inline void tfp_eye_glide_plan(TfpEyeGlide *g, const float *from, const float *speed, const float *target, float accel, float min_ms, float max_ms) {
  float square = 0, fast = 0;
  for (unsigned i = 0; i < 3; ++i) { g->from[i] = g->at[i] = from[i]; g->speed[i] = speed[i]; g->target[i] = target[i];
    square += (target[i]-from[i])*(target[i]-from[i]); fast += speed[i]*speed[i]; }
  const float share = TFP_EYE_GLIDE_SHARE;
  float ms = 1000*fmaxf(sqrtf(2*sqrtf(square)/(share*accel)), sqrtf(fast)*(1-share*share)/(share*share*accel));
  ms = fminf(fmaxf(ms, min_ms), max_ms);
  g->duration = ms; g->rise = ms*share; g->elapsed = 0; g->active = true;
  /* the way is half the first speed over the rise and half the top speed over the whole time */
  for (unsigned i = 0; i < 3; ++i) g->top[i] = (2*(target[i]-from[i])-speed[i]*g->rise/1000)/(ms/1000);
  /* the hardest rate: gathering way (from `speed` to `top` over the rise) or losing it (from `top` to rest) */
  float up = 0, down = 0;
  for (unsigned i = 0; i < 3; ++i) { up += (g->top[i]-speed[i])*(g->top[i]-speed[i]); down += g->top[i]*g->top[i]; }
  g->slow = fmaxf(sqrtf(up)/(g->rise/1000), sqrtf(down)/((ms-g->rise)/1000));
}
/* One frame: `value` (the eye as the last frame left it) goes towards `target`; `dt` in seconds. True: it moved (by
 * more than 0.000001 m along an axis, as tfp_eye_glide_retail says it). A `dt` that is not above 0 moves nothing; a
 * value or a target that is not a number moves nothing and forgets the glide. */
static inline bool tfp_eye_glide_step_with_limit(TfpEyeGlide *g, float *value, const float *target, float dt, float accel,
                                                float max_ms) {
  if (!tfp_finite3(value) || !tfp_finite3(target)) { tfp_eye_glide_reset(g); return false; }
  const float rest[3] = {0, 0, 0};
  if (!g->active || value[0] != g->at[0] || value[1] != g->at[1] || value[2] != g->at[2])
    tfp_eye_glide_plan(g, value, rest, target, accel, TFP_EYE_GLIDE_MIN_MS, max_ms);
  else if (target[0] != g->target[0] || target[1] != g->target[1] || target[2] != g->target[2]) {
    float place[3], speed[3];
    tfp_eye_glide_at(g, g->elapsed, place, speed);
    tfp_eye_glide_plan(g, value, speed, target, accel, TFP_EYE_GLIDE_MIN_MS, max_ms);
  }
  if (!(dt > 0) || !isfinite(dt)) return false;
  g->elapsed += dt*1000;
  float speed[3]; bool moved = false;
  tfp_eye_glide_at(g, g->elapsed, g->at, speed);
  for (unsigned i = 0; i < 3; ++i) { if (fabsf(g->at[i]-value[i]) > 1e-6f) moved = true; value[i] = g->at[i]; }
  return moved;
}

static inline bool tfp_eye_glide_step(TfpEyeGlide *g, float *value, const float *target, float dt) {
  return tfp_eye_glide_step_with_limit(g, value, target, dt, TFP_EYE_GLIDE_ACCEL, TFP_EYE_GLIDE_MAX_MS);
}
/* One frame without a target: an eye that is under way comes to rest at the slowing-down rate, from where it is and
 * the way it was going. True: it moved. Nothing under way (no glide, a glide that is over, an eye that is not where
 * the last frame left it): nothing moves, and the glide is forgotten. */
static inline bool tfp_eye_glide_rest(TfpEyeGlide *g, float *value, float dt) {
  if (!g->active || !tfp_finite3(value) || value[0] != g->at[0] || value[1] != g->at[1] || value[2] != g->at[2]) { tfp_eye_glide_reset(g); return false; }
  if (g->rise > 0) { /* not yet coming to rest: from the speed it has, with no gathering of way */
    float place[3], speed[3], fast = 0;
    tfp_eye_glide_at(g, g->elapsed, place, speed);
    for (unsigned i = 0; i < 3; ++i) fast += speed[i]*speed[i];
    fast = sqrtf(fast);
    if (!(fast > 0) || !isfinite(fast)) { tfp_eye_glide_reset(g); return false; }
    const float seconds = fast*(1-TFP_EYE_GLIDE_SHARE)/(TFP_EYE_GLIDE_SHARE*TFP_EYE_GLIDE_ACCEL);
    for (unsigned i = 0; i < 3; ++i) { g->from[i] = value[i]; g->speed[i] = g->top[i] = speed[i]; g->target[i] = value[i]+speed[i]*seconds/2; }
    g->duration = seconds*1000; g->rise = 0; g->elapsed = 0;
  }
  if (!(dt > 0) || !isfinite(dt)) return false;
  g->elapsed += dt*1000;
  float speed[3]; bool moved = false;
  tfp_eye_glide_at(g, g->elapsed, g->at, speed);
  for (unsigned i = 0; i < 3; ++i) { if (fabsf(g->at[i]-value[i]) > 1e-6f) moved = true; value[i] = g->at[i]; }
  if (!(g->elapsed < g->duration)) tfp_eye_glide_reset(g);
  return moved;
}
/* One frame of the glide in a frame the camera lock holds: the gentle glide where the way is no more than
 * TFP_EYE_GLIDE_FAR_M when it begins, retail's where it is longer (GATE). Which of the two is settled when a glide
 * begins (from rest: the first frame, an eye that is not where the last frame left it, a new target after a gentle
 * glide that is over) and holds until it is over: a gentle glide whose target moves away while the eye is under way
 * stays gentle within its 250 ms, a retail one goes on as retail's until it moves no more.
 * A prone swap takes only as much of the path as fits at normal acceleration.
 * A crouched short swap starts more slowly within the normal time limit.
 * Native camera continuity handles any difference when the rig attaches. */
static inline bool tfp_eye_glide_lock_step_for_swap(TfpEyeGlide *g, float *value, const float *target, float dt,
                                                   TfpEyeSwapPace pace) {
  if (!tfp_finite3(value) || !tfp_finite3(target)) { tfp_eye_glide_reset(g); return false; }
  const float *goal = g->pace == TFP_EYE_SWAP_PRONE ? g->swap_goal : g->target;
  const bool changed = target[0] != goal[0] || target[1] != goal[1] || target[2] != goal[2];
  const bool over = g->active && !(g->elapsed < g->duration) && changed;
  const bool restart = !(g->active || g->retail) || over || value[0] != g->at[0] || value[1] != g->at[1] || value[2] != g->at[2];
  if (restart) {
    tfp_eye_glide_reset(g);
    g->pace = pace;
    if (pace != TFP_EYE_SWAP_PRONE) {
      float square = 0;
      for (unsigned i = 0; i < 3; ++i) square += (target[i]-value[i])*(target[i]-value[i]);
      g->retail = sqrtf(square) > TFP_EYE_GLIDE_FAR_M;
    }
  }
  g->release = false;
  if (g->pace == TFP_EYE_SWAP_PRONE) {
    const float max_ms = fmaxf(TFP_EYE_GLIDE_MAX_MS, TFP_EYE_GLIDE_LOW_SWAP_MS);
    float endpoint[3];
    memcpy(endpoint, g->target, sizeof endpoint);
    if (restart || changed || g->rise == 0) {
      const float seconds = max_ms/1000;
      const float limit = TFP_EYE_GLIDE_SHARE*TFP_EYE_GLIDE_ACCEL*seconds*seconds/2;
      float delta[3];
      for (unsigned i = 0; i < 3; ++i) delta[i] = target[i]-value[i];
      const float distance = hypotf(hypotf(delta[0], delta[1]), delta[2]);
      memcpy(endpoint, target, sizeof endpoint);
      if (distance > limit)
        for (unsigned i = 0; i < 3; ++i) endpoint[i] = value[i]+delta[i]*(limit/distance);
      memcpy(g->swap_goal, target, sizeof g->swap_goal);
    }
    return tfp_eye_glide_step_with_limit(g, value, endpoint, dt, TFP_EYE_GLIDE_ACCEL, max_ms);
  }
  if (!g->retail) {
    const float accel = g->pace == TFP_EYE_SWAP_CROUCHED ? TFP_EYE_GLIDE_CROUCH_ACCEL : TFP_EYE_GLIDE_ACCEL;
    return tfp_eye_glide_step_with_limit(g, value, target, dt, accel, TFP_EYE_GLIDE_MAX_MS);
  }
  const bool moved = tfp_eye_glide_retail(value, target, dt);
  for (unsigned i = 0; i < 3; ++i) { g->at[i] = value[i]; g->target[i] = target[i]; } /* (a lapse lets it run on to it) */
  if (!moved && dt > 0) g->retail = false;
  return moved;
}

static inline bool tfp_eye_glide_lock_step(TfpEyeGlide *g, float *value, const float *target, float dt) {
  return tfp_eye_glide_lock_step_for_swap(g, value, target, dt, TFP_EYE_SWAP_STANDARD);
}

/* THE RELEASE (beyond retail, round 19). The helper holds the native view's eye while the hands are empty (an emote, the
 * stratagem menu, a grenade held, a stim, a swap) and lets it go when the hold lapses: TFP_ACTION_EYE_IDLE_MS (900) of
 * empty hands, or 2500 ms of hold. Retail let it go on an 80 ms fade, whose first frame is its largest: 0.44 m (the
 * LAS-5 Scythe's eye, behind the head) began with 0.15 m at 33 ms a frame, then 0.10, 0.067, 0.043, and the view
 * stepped back to the head in every emote (soak 27: all three emotes at 901-902 ms; matrix of feel.51: grenade-held
 * 0.156, stratagem-menu 0.157). In a frame the lock holds the release is a glide from rest to rest to `target` (the
 * head camera's own eye: zero; or the eye of a hold that comes while letting go), on the swap glide's shape:
 *  - Its time follows from the distance at TFP_EYE_RELEASE_ACCEL, 300 to 450 ms: 0.44 m is 404 ms, gathering way at
 *    9 m/s^2 and losing it at 13.5. A frame's step changes by no more than 13.5 m/s^2 times its time squared: 0.015 m
 *    at 33 ms, 0.034 m at 50, against the judge's 0.06 m at 30 frames a second. Short ways take 300 ms all the same:
 *    nothing is gained by letting a held eye go faster.
 *  - A release under way whose target changes (a new hold: a weapon drawn while letting go) goes on from the speed the
 *    eye has, as far as it can lose it before the new target (THE TAKE-OVER). Anything else begins from rest: an eye that is not where the last frame left it, a swap's glide (the
 *    helper lets one that is under way when the hold lapses run to its end first: tfp_eye_glide_lapse), or none.
 *  - A glide that has begun as a release and is under way stays one when its target changes (a weapon drawn while
 *    letting go): its rates, not the swap's 250 ms, so the take-over is no harder than the release itself.
 * A `dt` that is not above 0 moves nothing; a value or a target that is not a number moves nothing and forgets it. */
#define TFP_EYE_RELEASE_ACCEL 9.0f
#define TFP_EYE_RELEASE_MIN_MS 300.0f
#define TFP_EYE_RELEASE_MAX_MS 450.0f
/* the release's slowing-down rate where its time follows from the distance: 13.5 m/s^2 */
#define TFP_EYE_RELEASE_SLOW (TFP_EYE_RELEASE_ACCEL*TFP_EYE_GLIDE_SHARE/(1-TFP_EYE_GLIDE_SHARE))
/* THE TAKE-OVER (round 19 review, BLOCKING 1). A release under way whose target changes (a weapon drawn while letting
 * go) goes on from where the eye is with the speed it has, but carries that speed only as far as it can lose it before
 * the new target: carrying all of it onto any target, the eye of an emote with the rifle up (0.44 or 0.70 m behind),
 * going 2 m/s toward the head camera's eye when the sidearm (0.07 m from it) was drawn, shot past the head camera's eye
 * by up to 0.069 m and came back, out of the span of the held eye, the incoming eye and the head camera's own.
 * The release's way is a straight line, so the eye's speed points at where it was going (`toward`). `slow` is the rate
 * the eye can lose that speed at: the running glide's own hardest one, and no less than TFP_EYE_RELEASE_SLOW. A release
 * from rest never goes faster than that brings to rest at its own target (v^2 <= 2 slow way), so the eye can always
 * come to rest on its line short of `toward`.
 *  - All of it is carried when it can be lost before the new target, and the new target is no further on than
 *    `toward`: v^2 <= 2 slow d and d <= ahead, d the way to the new target along the motion and ahead the way to
 *    `toward`, and a glide no shorter than the release from rest of the whole way would be. One glide of the release's
 *    to the new target, shortened where it must be so that along the motion it loses the speed and comes to rest at
 *    the new target itself, never beyond it. (Carried onto a new target beyond `toward`, a sidearm's eye 2 cm ahead of
 *    the head camera's and 3 cm aside, the path bulged out of the span by 0.015 m: round 19, second review.)
 *  - Otherwise (the new target too near ahead, beyond `toward`, behind, too far aside for the carried glide's time, or
 *    the motion pointing away from it) none of it is carried on:
 *    it is eased away, the eye coming to rest on its line at that rate, v^2 / (2 slow) further on and never past
 *    `toward`, and the release goes from rest from there, straight to the new target. Both stages are straight lines
 *    inside the span.
 * So the eye stays inside the span of where the take-over began, `toward` and the new target (the held eye, the head
 * camera's and the incoming one, in a release; as tested, to 0.05 mm), and along the motion never further on than the
 * further of `toward` and the new target.
 * Its speed is continuous, and no frame's step changes by more than `slow` (or the release's own rates) times the
 * frame's time squared. */
static inline void tfp_eye_glide_take_over(TfpEyeGlide *g, const float *from, const float *speed, const float *target, const float *toward, float slow) {
  const float share = TFP_EYE_GLIDE_SHARE, rate = fmaxf(TFP_EYE_RELEASE_SLOW, isfinite(slow) ? slow : 0), none[3] = {0, 0, 0};
  float fast = 0, d = 0, ahead = 0, whole = 0, dir[3], first[3];
  for (unsigned i = 0; i < 3; ++i) { fast += speed[i]*speed[i]; whole += (target[i]-from[i])*(target[i]-from[i]); }
  fast = sqrtf(fast); whole = sqrtf(whole);
  if (!(fast > 1e-6f) || !isfinite(fast)) {
    tfp_eye_glide_plan(g, from, none, target, TFP_EYE_RELEASE_ACCEL, TFP_EYE_RELEASE_MIN_MS, TFP_EYE_RELEASE_MAX_MS);
    memcpy(g->goal, target, sizeof g->goal); return;
  }
  for (unsigned i = 0; i < 3; ++i) { dir[i] = speed[i]/fast; d += (target[i]-from[i])*dir[i]; ahead += (toward[i]-from[i])*dir[i]; }
  const float shortest = sqrtf(2*whole/(share*TFP_EYE_RELEASE_ACCEL)); /* s: the release from rest of the whole way */
  float stop = fast*fast/(2*rate);                                     /* m: the way it comes to rest in */
  if (d > 0 && d <= ahead && stop <= d && fast*share*shortest <= 2*d) {
    tfp_eye_glide_plan(g, from, speed, target, TFP_EYE_RELEASE_ACCEL, TFP_EYE_RELEASE_MIN_MS, TFP_EYE_RELEASE_MAX_MS);
    const float ms = 2000*d/(share*fast); /* the longest that does not take it past the target along the motion */
    if (g->duration > ms) tfp_eye_glide_plan(g, from, speed, target, TFP_EYE_RELEASE_ACCEL, ms, ms);
    memcpy(g->goal, target, sizeof g->goal); return;
  }
  if (ahead > 0 && stop > ahead) stop = ahead; /* (never past where it was going: harder, in a glide that was not a release from rest) */
  for (unsigned i = 0; i < 3; ++i) first[i] = from[i]+dir[i]*stop;
  const float ms = 2000*stop/(share*fast);    /* losing it at an even rate over the gathering part, then over */
  tfp_eye_glide_plan(g, from, speed, first, TFP_EYE_RELEASE_ACCEL, ms, ms);
  g->duration = g->rise;
  memcpy(g->goal, target, sizeof g->goal);
}
static inline bool tfp_eye_glide_release(TfpEyeGlide *g, float *value, const float *target, float dt) {
  if (!tfp_finite3(value) || !tfp_finite3(target)) { tfp_eye_glide_reset(g); return false; }
  const bool here = g->active && g->release && value[0] == g->at[0] && value[1] == g->at[1] && value[2] == g->at[2];
  if (!here || target[0] != g->goal[0] || target[1] != g->goal[1] || target[2] != g->goal[2]) {
    float place[3], speed[3] = {0, 0, 0}, toward[3], slow = 0;
    memcpy(toward, target, sizeof toward);
    if (here) { tfp_eye_glide_at(g, g->elapsed, place, speed); slow = g->slow; memcpy(toward, g->target, sizeof toward); }
    tfp_eye_glide_reset(g);
    tfp_eye_glide_take_over(g, value, speed, target, toward, slow);
    g->release = true;
  }
  else if (!(g->elapsed < g->duration) && (g->target[0] != g->goal[0] || g->target[1] != g->goal[1] || g->target[2] != g->goal[2])) {
    /* the take-over came to rest on its line: from rest from there, straight to the goal */
    const float none[3] = {0, 0, 0}, goal[3] = {g->goal[0], g->goal[1], g->goal[2]};
    tfp_eye_glide_reset(g);
    tfp_eye_glide_take_over(g, value, none, goal, goal, 0);
    g->release = true;
  }
  if (!(dt > 0) || !isfinite(dt)) return false;
  g->elapsed += dt*1000;
  float speed[3]; bool moved = false;
  tfp_eye_glide_at(g, g->elapsed, g->at, speed);
  for (unsigned i = 0; i < 3; ++i) { if (fabsf(g->at[i]-value[i]) > 1e-6f) moved = true; value[i] = g->at[i]; }
  return moved;
}
/* Whether `g` is a release that has not ended. */
static inline bool tfp_eye_glide_releasing(const TfpEyeGlide *g) {
  return g->active && g->release && (g->elapsed < g->duration || g->target[0] != g->goal[0] || g->target[1] != g->goal[1] || g->target[2] != g->goal[2]);
}
/* THE LAPSE (round 19 review: BLOCKING 1, IMPORTANT 2, MINOR 4). One frame, the lock holding, of a hold that has
 * lapsed: a swap's glide that is under way (retail's, GATE, or the gentle one, or an eye coming to rest) runs on to its
 * end first, and the release to `target` (the head camera's own eye) begins from rest after it. The release does not
 * take the swap's glide over in the frame of the lapse:
 *  - from rest, it stopped retail's glide dead in one frame (0.08 m of step change at 33 ms a frame for 0.81 m);
 *  - with retail's speed, (target - eye) / 70 ms, 4 to 13 m/s, which a release of at most 450 ms cannot stop, the eye
 *    shot past every target and came back (up to 0.29 m behind the incoming eye, 0.45 m outside the span of the eye,
 *    the swap's target and the head camera's eye);
 *  - with a gentle glide's speed, toward a head camera's eye at the swap's target or near it, it went 0.05 to 0.085 m
 *    past it.
 * The swap's glide is short: the gentle one ends at rest within its 250 ms, retail's is taken as over within
 * TFP_EYE_GLIDE_SETTLED_M of its target (70 ms * ln(way / 1 mm): 470 ms for 0.81 m, though it is 98 % there after
 * 280), where stopping it changes a frame's step by less than half of that. The eye stays on the swap's way and then on
 * the release's, which are straight lines: inside the span of the eye, the swap's target and `target`, whatever the
 * frames. True while the eye is still on its way (the swap's glide or the release); false when the release is over (the
 * eye is at `target`) or when a value or a target is not a number (nothing moves, the glide is forgotten). */
#define TFP_EYE_GLIDE_SETTLED_M .001f
static inline bool tfp_eye_glide_lapse(TfpEyeGlide *g, float *value, const float *target, float dt) {
  if (!tfp_finite3(value) || !tfp_finite3(target)) { tfp_eye_glide_reset(g); return false; }
  const bool here = value[0] == g->at[0] && value[1] == g->at[1] && value[2] == g->at[2];
  if (here && !g->release && g->retail) {
    float left = 0;
    for (unsigned i = 0; i < 3; ++i) left += (g->target[i]-value[i])*(g->target[i]-value[i]);
    if (sqrtf(left) > TFP_EYE_GLIDE_SETTLED_M) {
      tfp_eye_glide_retail(value, g->target, dt);
      for (unsigned i = 0; i < 3; ++i) g->at[i] = value[i];
      return true;
    }
  }
  else if (here && !g->release && g->active && g->elapsed < g->duration) {
    float to[3]; memcpy(to, g->target, sizeof to);
    if (g->rise > 0) tfp_eye_glide_step(g, value, to, dt); /* the swap's glide, to its own target */
    else tfp_eye_glide_rest(g, value, dt);                /* an eye coming to rest */
    return true;
  }
  if (!g->release) tfp_eye_glide_reset(g); /* a swap's glide that is over, or none: the release from rest */
  tfp_eye_glide_release(g, value, target, dt);
  return tfp_eye_glide_releasing(g);
}
#endif
