/* Head-camera eye damping (src/camera_damp.h): the eye follows the head through a low-pass, with a limited lag. */
#include "camera_damp.h"
#include "camera_continuity.h"
#include <stdio.h>
#include <string.h>
#include "reference/soak-60-standup.h"
#include "reference/soak-67-68-follow.h"
#include "reference/soak-74-dive-back.h"
#include "action_select.h"
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
static float apart(const float *a, const float *b) {
  return sqrtf((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2]));
}
static bool same(const float *a, const float *b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; }
/* The head's eye `ms` after the start of a script: 0 still, 1 a step of `size` at 100 ms, 2 `size` there and back
 * within 100 ms (a half sine from 100 to 200 ms). */
static void script(int which, float size, double ms, float *eye) {
  float moved = 0;
  if (which == 1) moved = ms >= 100 ? size : 0;
  if (which == 2) moved = ms > 100 && ms < 200 ? size*sinf((float)(ms-100)/100*TFP_PI) : 0;
  eye[0] = .03f; eye[1] = .24f+moved*.6f; eye[2] = 1.54f-moved*.8f;
}
/* Plays a script at `fps` for `until` ms. Returns the farthest the presented eye was from its start; `last`, when
 * given, takes the presented eye of the last frame, `lag` the largest distance from the true eye. */
static float play(int which, float size, float damp_ms, double fps, double until, float *last, float *lag) {
  TfpEyeDamp d; tfp_eye_damp_reset(&d);
  float start[3], eye[3], out[3] = {0}, peak = 0; script(which, size, 0, start);
  if (lag) *lag = 0;
  for (int i = 0; i*1000.0/fps <= until; ++i) {
    const double ms = i*1000.0/fps;
    script(which, size, ms, eye);
    const float behind = tfp_eye_damp_step(&d, eye, 5000+ms, 250, damp_ms, out);
    CHECK(fabsf(behind-apart(out, eye)) < 1e-5f);
    if (lag && behind > *lag) *lag = behind;
    if (apart(out, start) > peak) peak = apart(out, start);
  }
  if (last) memcpy(last, out, 12);
  return peak;
}
/* Round 49, the damping's frame. A root's axes (rows: right, forward, up) at heading `degrees`, level. */
static void level_axes(float degrees, float *axes) {
  const float c = cosf(degrees*TFP_PI/180), s = sinf(degrees*TFP_PI/180);
  const float made[9] = {s, -c, 0, c, s, 0, 0, 0, 1}; memcpy(axes, made, sizeof made);
}
static void level_view(float degrees, float pitch, float *view) {
  const float c = cosf(pitch*TFP_PI/180);
  view[0] = cosf(degrees*TFP_PI/180)*c; view[1] = sinf(degrees*TFP_PI/180)*c; view[2] = sinf(pitch*TFP_PI/180);
}
/* The heading of a frame's forward row, in degrees. */
static float heading(const float *frame) { return atan2f(frame[4], frame[3])*180/TFP_PI; }
static float turned(float from, float to) { float d = to-from; while (d > 180) d -= 360; while (d < -180) d += 360; return d; }
static bool level_frame(const float *f) { /* level, of unit axes, right-handed as the root's are */
  return f[2] == 0 && f[5] == 0 && f[6] == 0 && f[7] == 0 && f[8] == 1 && fabsf(f[3]*f[3]+f[4]*f[4]-1) < 1e-5f && fabsf(f[0]-f[4]) < 1e-6f && fabsf(f[1]+f[3]) < 1e-6f;
}
/* The logged stand-up (tests/reference/soak-60-standup.h) through the eye damping and the continuity as the helper
 * runs them (lock_damp_eye, then smooth_present): `level` false the damping in the root's own axes (as built before
 * round 49), true in the frame of tfp_damp_frame_step. `change` takes, for every row from the third, how much the
 * step of the eye shown changed, as a vector (the judge's measure, tools/harness/matrix.py; the root stands still). */
static void standup(bool level, float *change) {
  static const TfpContinuityTuning tuning = TFP_CONTINUITY_DEFAULT;
  const TfpCameraStyle stable = tfp_camera_style(false, 0);
  const int count = (int)(sizeof standup_rows/sizeof standup_rows[0]);
  TfpContinuity c; memset(&c, 0, sizeof c); TfpEyeDamp d; tfp_eye_damp_reset(&d); TfpDampFrame frame; tfp_damp_frame_reset(&frame);
  float shown[3][3] = {{0}};
  for (int i = 0; i < count; ++i) {
    const StandupFrame *f = &standup_rows[i]; const double tick = 1000.0+(double)f->ms;
    const float flat = sqrtf(f->view[0]*f->view[0]+f->view[1]*f->view[1]);
    const float node[3] = {f->wanted[0]-f->damp[0]-f->view[0]/flat*.18f, f->wanted[1]-f->damp[1]-f->view[1]/flat*.18f, f->wanted[2]-f->damp[2]-.04f};
    float axes[9], relative[3] = {0}, damped[3], eye[3], wanted[3] = {0}, head[3] = {0}, out[3];
    memcpy(axes, f->axes, sizeof axes);
    if (level) tfp_damp_frame_step(&frame, f->axes, f->view, tick, 250, axes);
    for (int a = 0; a < 3; ++a) for (int k = 0; k < 3; ++k) relative[a] += (node[k]-f->root[k])*axes[a*3+k];
    const float lag = tfp_eye_damp_follow(&d, relative, tick, 250, stable.eye_damp_ms, stable.eye_lag_m, damped);
    for (int k = 0; k < 3; ++k) { eye[k] = f->wanted[k]-f->damp[k]; if (lag > 0) for (int a = 0; a < 3; ++a) eye[k] += (damped[a]-relative[a])*axes[a*3+k]; }
    for (int a = 0; a < 3; ++a) for (int k = 0; k < 3; ++k) { wanted[a] += (eye[k]-f->root[k])*f->axes[a*3+k]; head[a] += (node[k]-f->root[k])*f->axes[a*3+k]; }
    const float carried = tfp_continuity_step_cut(&c, wanted, eye, f->axes, head, (uint32_t)f->source, f->looked != 0, false, tick, 250, &tuning, out);
    memcpy(shown[0], shown[1], 12); memcpy(shown[1], shown[2], 12); memcpy(shown[2], eye, 12);
    if (carried > 1e-6f) for (int k = 0; k < 3; ++k) { shown[2][k] = f->root[k]; for (int a = 0; a < 3; ++a) shown[2][k] += out[a]*f->axes[a*3+k]; }
    change[i] = 0;
    if (i >= 2) { float square = 0; for (int k = 0; k < 3; ++k) { const float v = shown[2][k]-2*shown[1][k]+shown[0][k]; square += v*v; } change[i] = sqrtf(square); }
  }
}
/* Round 55: a logged scene (tests/reference/soak-67-68-follow.h) through the eye damping, THE CATCH and the continuity as
 * the helper runs them (lock_damp_eye; smooth_present: whether THE CUT takes the frame, the catch, the continuity).
 * `catching` false: as built at d19fd57. `stable`: the style; `dive_from`, `dive_to`: the rows told a dive (the catch
 * held on in the Stable style); -1: none. `told` (round 62): the catch is told those rows are a dive
 * (tfp_eye_catch_step_dived: THE FULL DAMPING does not keep it off there); false: as before round 62. `change` takes, for every row from the third, how much the step of the eye
 * shown changed (as a vector), less the root's own change when `beyond`; returns the largest. `held` takes the largest
 * least distance of the shown eye from the head camera's own eye (the undamped one) over 300 ms (trace.py's float). */
static float scene(const StandupFrame *rows, int count, bool catching, bool stable, bool beyond, int dive_from, int dive_to, bool told, float *held) {
  static const TfpContinuityTuning tuning = TFP_CONTINUITY_DEFAULT;
  const TfpCameraStyle style = tfp_camera_style(!stable, tfp_camera_damping_ms(60));
  TfpContinuity c; memset(&c, 0, sizeof c); TfpEyeDamp d; tfp_eye_damp_reset(&d); TfpEyeCatch k; tfp_eye_catch_reset(&k);
  float shown[3][3] = {{0}}, roots[3][3] = {{0}}, most = 0, off[64] = {0}; double at[64] = {0}; bool diverged = false;
  if (held) *held = 0;
  for (int i = 0; i < count && i < 64; ++i) {
    const StandupFrame *r = &rows[i]; const double tick = 1000.0+(double)r->ms;
    const float flat = sqrtf(r->view[0]*r->view[0]+r->view[1]*r->view[1]);
    const float node[3] = {r->wanted[0]-r->damp[0]-r->view[0]/flat*.18f, r->wanted[1]-r->damp[1]-r->view[1]/flat*.18f, r->wanted[2]-r->damp[2]-.04f};
    float relative[3] = {0}, damped[3], eye[3], wanted[3] = {0}, head[3] = {0}, out[3], lagged[3] = {0};
    for (int a = 0; a < 3; ++a) for (int k2 = 0; k2 < 3; ++k2) relative[a] += (node[k2]-r->root[k2])*r->axes[a*3+k2];
    /* Round 55e: the damping as logged until the catch takes the eye (tools/harness/replay_filter.c does the same): the
     * node rebuilt from the eye has the swap hold's release in it (0.02 to 0.05 m a frame before the Bodycam get-up),
     * which the helper's damping never sees (lock_damp_eye is given the head before the hold), and run on it the
     * damping sat at its limit and the get-up came as THE FULL DAMPING's. */
    float lag;
    if (!diverged) {
      float logged[3] = {0}, size = 0;
      for (int a = 0; a < 3; ++a) { for (int k2 = 0; k2 < 3; ++k2) logged[a] += r->damp[k2]*r->axes[a*3+k2]; size += logged[a]*logged[a]; }
      d.known = true; d.releasing = false; d.caught = false; d.tick = tick; d.limit = style.eye_lag_m; d.ms = style.eye_damp_ms;
      for (int a = 0; a < 3; ++a) { d.eye[a] = damped[a] = relative[a]+logged[a]; d.behind[a] = logged[a]; }
      lag = sqrtf(size);
    } else lag = tfp_eye_damp_follow(&d, relative, tick, 250, style.eye_damp_ms, style.eye_lag_m, damped);
    for (int k2 = 0; k2 < 3; ++k2) { if (lag > 0) for (int a = 0; a < 3; ++a) lagged[k2] += (damped[a]-relative[a])*r->axes[a*3+k2];
      eye[k2] = r->wanted[k2]-r->damp[k2]+lagged[k2]; }
    for (int a = 0; a < 3; ++a) for (int k2 = 0; k2 < 3; ++k2) { wanted[a] += (eye[k2]-r->root[k2])*r->axes[a*3+k2]; head[a] += (node[k2]-r->root[k2])*r->axes[a*3+k2]; }
    if (catching) {
      const bool cut = tfp_continuity_cuts(&c, wanted, eye, r->axes, head, (uint32_t)r->source, r->looked != 0, false, tick, 250);
      float h[3], dm[3];
      for (int k2 = 0; k2 < 3; ++k2) { h[k2] = node[k2]-r->root[k2]; dm[k2] = h[k2]+lagged[k2]; }
      const bool in_dive = i >= dive_from && i <= dive_to;
      const int took = told ? tfp_eye_catch_step_dived(&k, h, dm, NULL, tick, 250, d.ms, d.limit, r->root, r->looked == 0, cut, stable && in_dive, in_dive, out)
                            : tfp_eye_catch_step(&k, h, dm, tick, 250, d.ms, d.limit, r->root, r->looked == 0, cut, stable && in_dive, out);
      if (took != TFP_EYE_CATCH_DAMPING) {
        float held_at[3] = {0}, node_at[3] = {0}; diverged = true;
        for (int a = 0; a < 3; ++a) for (int k2 = 0; k2 < 3; ++k2) { held_at[a] += out[k2]*r->axes[a*3+k2]; node_at[a] += h[k2]*r->axes[a*3+k2]; }
        for (int a = 0; a < 3; ++a) { d.eye[a] = held_at[a]; d.behind[a] = held_at[a]-node_at[a]; }
        d.releasing = false; d.caught = took == TFP_EYE_CATCH_ON;
        for (int k2 = 0; k2 < 3; ++k2) eye[k2] += (out[k2]-h[k2])-lagged[k2];
        memset(wanted, 0, sizeof wanted);
        for (int a = 0; a < 3; ++a) for (int k2 = 0; k2 < 3; ++k2) wanted[a] += (eye[k2]-r->root[k2])*r->axes[a*3+k2];
      }
    }
    const float carried = tfp_continuity_step_cut(&c, wanted, eye, r->axes, head, (uint32_t)r->source, r->looked != 0, false, tick, 250, &tuning, out);
    memcpy(shown[0], shown[1], 12); memcpy(shown[1], shown[2], 12); memcpy(shown[2], eye, 12);
    memcpy(roots[0], roots[1], 12); memcpy(roots[1], roots[2], 12); memcpy(roots[2], r->root, 12);
    if (carried > 1e-6f) for (int k2 = 0; k2 < 3; ++k2) { shown[2][k2] = r->root[k2]; for (int a = 0; a < 3; ++a) shown[2][k2] += out[a]*r->axes[a*3+k2]; }
    const float raw[3] = {r->wanted[0]-r->damp[0], r->wanted[1]-r->damp[1], r->wanted[2]-r->damp[2]};
    off[i] = apart(shown[2], raw); at[i] = r->ms;
    if (i >= 2 && r->ms-rows[i-1].ms <= 80 && rows[i-1].ms-rows[i-2].ms <= 80) { /* a pause between two trace windows starts the measure again */
      float square = 0, root_square = 0;
      for (int k2 = 0; k2 < 3; ++k2) { const float v = shown[2][k2]-2*shown[1][k2]+shown[0][k2], w = roots[2][k2]-2*roots[1][k2]+roots[0][k2]; square += v*v; root_square += w*w; }
      const float change = sqrtf(square)-(beyond ? sqrtf(root_square) : 0);
      if (change > most) most = change;
    }
    if (held) { /* the least offset over the 300 ms that end here */
      int first = i; while (first > 0 && at[i]-at[first-1] <= 300 && at[first]-at[first-1] <= 80) --first;
      if (at[i]-at[first] >= 300-40) { float least = off[i]; for (int j = first; j <= i; ++j) least = fminf(least, off[j]); if (least > *held) *held = least; }
    }
  }
  return most;
}
/* Round 62: a dive's landing made up, against a still root, through the Bodycam damping (180 ms, 0.10 m) and THE CATCH:
 * the head runs 2 m/s against the root for 400 ms (the damping's lag at its limit, as through a dive backwards), drops
 * 0.5 m at 7.5 m/s and stops dead, `fps` frames a second, to 1200 ms. `dive`: the catch is told a dive
 * (tfp_eye_catch_step_dived); false: tfp_eye_catch_step as before round 62. Returns the largest change of the step
 * shown (m); `lag` the farthest the eye shown is from the head, `left` how far it is at the end, `held` the float (the
 * largest least distance from the head over 300 ms, trace.py's); `same_bits`: every frame the same as without the dive
 * told, to the bit. */
static float dive_landing(double fps, bool dive, float *lag, float *left, float *held, bool *same_bits) {
  TfpEyeCatch k, plain; tfp_eye_catch_reset(&k); tfp_eye_catch_reset(&plain); TfpEyeDamp d, dp; tfp_eye_damp_reset(&d); tfp_eye_damp_reset(&dp);
  float p[3][3] = {{0}}, most = 0, off[256] = {0}; double at[256] = {0}; int n = 0; *lag = 0; *left = 0; *held = 0; *same_bits = true;
  for (double ms = 0; ms <= 1200+1e-9 && n < 256; ms += 1000/fps, ++n) {
    float head[3] = {0, 0, 0}, damped[3], out[3], damped_p[3], out_p[3];
    const double fall = ms < 400 ? 0 : ms < 400+500/7.5 ? (ms-400)*7.5/1000 : .5;
    head[0] = (float)(fmin(ms, 400+500/7.5)*2/1000); head[2] = (float)-fall;
    tfp_eye_damp_follow(&d, head, 5000+ms, 250, 180, TFP_EYE_DAMP_LAG_M, damped);
    tfp_eye_damp_follow(&dp, head, 5000+ms, 250, 180, TFP_EYE_DAMP_LAG_M, damped_p);
    const int took = tfp_eye_catch_step_dived(&k, head, damped, NULL, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, dive, out);
    const int took_p = tfp_eye_catch_step(&plain, head, damped_p, 5000+ms, 250, dp.ms, dp.limit, NULL, true, false, false, out_p);
    if (took != TFP_EYE_CATCH_DAMPING) { for (int i = 0; i < 3; ++i) { d.eye[i] = out[i]; d.behind[i] = out[i]-head[i]; } d.caught = took == TFP_EYE_CATCH_ON; }
    if (took_p != TFP_EYE_CATCH_DAMPING) { for (int i = 0; i < 3; ++i) { dp.eye[i] = out_p[i]; dp.behind[i] = out_p[i]-head[i]; } dp.caught = took_p == TFP_EYE_CATCH_ON; }
    *same_bits = *same_bits && took == took_p && same(out, out_p);
    memcpy(p[0], p[1], 12); memcpy(p[1], p[2], 12); memcpy(p[2], out, 12);
    if (n >= 2) { float sq = 0; for (int i = 0; i < 3; ++i) { const float v = p[2][i]-2*p[1][i]+p[0][i]; sq += v*v; } if (sqrtf(sq) > most) most = sqrtf(sq); }
    if (apart(out, head) > *lag) *lag = apart(out, head);
    *left = apart(out, head);
    off[n] = *left; at[n] = ms;
    int first = n; while (first > 0 && at[n]-at[first-1] <= 300) --first;
    if (at[n]-at[first] >= 300-1000/fps) { float least = off[n]; for (int j = first; j <= n; ++j) least = fminf(least, off[j]); if (least > *held) *held = least; }
  }
  return most;
}
/* Round 62 check: THE CATCH in a dive never carries the eye past the head. A scene over 1500 ms: `kind` 0, a landing
 * (the head 2 m/s against a still root until it stops, dropping 0.5 m at `v` m/s from 400 ms and stopping dead, the
 * dive_landing scene's); 1, the same with the head's run ending where the drop starts; 2, a root that snaps alone in a
 * dive (72-C's kind: the root 1.0 m on and 0.5 m down in one frame at 400 ms, the head going with it over 70 ms, the
 * root running 2 m/s), each through the root alone (tfp_root_alone_step), the Bodycam damping (180 ms, 0.10 m), its
 * shadow and THE CATCH as lock_catch_eye runs them, `fps` frames a second (`jitter`: each frame's time 0.6 to 1.4 of
 * that, a fixed draw). `told`: the catch is told every frame is a dive (tfp_eye_catch_step_dived); false: main's
 * tfp_eye_catch_step_guarded. Returns the largest change of the step shown (world); `lag` the farthest the eye is from
 * the head, `past` the farthest it goes beyond the stopped head along the head's move (kinds 0 and 1: below it, after
 * the stop; kind 2: past it along the snap's direction), `past_frames` for how many frames it is more than 1.5 cm past,
 * `left` how far it is from the head at the end. */
static void past_scene(int kind, double v, double ms, float *root, float *node) {
  root[0] = root[1] = root[2] = 0; node[1] = 0;
  if (kind == 2) {
    const double t = ms/1000, follow = t >= .4 ? fmin((t-.4)/.07, 1) : 0;
    root[0] = (float)(2*t+(t >= .4 ? 1.0 : 0)); root[2] = (float)(t >= .4 ? -.5 : 0);
    node[0] = (float)(2*t+.15+follow*1.0); node[2] = (float)(1.5-follow*.5);
    return;
  }
  const double d = 500/v, fall = ms < 400 ? 0 : ms < 400+d ? (ms-400)*v/1000 : .5;
  node[0] = (float)(fmin(ms, kind == 0 ? 400+d : 400)*2/1000); node[2] = (float)(1.5-fall);
}
static float past_run(int kind, double v, double fps, bool jitter, bool told, float *lag, float *past, int *past_frames, float *left) {
  TfpEyeDamp d, sh; tfp_eye_damp_reset(&d); tfp_eye_damp_reset(&sh); TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpRootAlone ra; tfp_root_alone_reset(&ra);
  float p[3][3] = {{0}}, most = 0; unsigned draw = 7; int n = 0; *lag = *past = *left = 0; *past_frames = 0;
  const double stop = kind == 2 ? 470 : 400+500/v;
  for (double ms = 0; ms <= 1500; ++n) {
    float root[3], node[3], head[3], damped[3], alone[3], out[3], shift[3], w[3];
    past_scene(kind, v, ms, root, node);
    for (int i = 0; i < 3; ++i) head[i] = node[i]-root[i];
    if (!d.known) tfp_root_alone_reset(&ra);
    if (tfp_root_alone_step(&ra, root, node, 5000+ms, 250, shift)) { tfp_eye_damp_reseat(&d, shift); if (k.on) tfp_eye_damp_reseat(&sh, shift); }
    if (!k.on) sh = d;
    tfp_eye_damp_follow(&d, head, 5000+ms, 250, 180, TFP_EYE_DAMP_LAG_M, damped);
    tfp_eye_damp_follow(&sh, head, 5000+ms, 250, 180, TFP_EYE_DAMP_LAG_M, alone);
    const int took = told ? tfp_eye_catch_step_dived(&k, head, damped, alone, 5000+ms, 250, d.ms, d.limit, root, true, false, false, true, out)
                          : tfp_eye_catch_step_guarded(&k, head, damped, alone, 5000+ms, 250, d.ms, d.limit, root, true, false, false, out);
    if (took != TFP_EYE_CATCH_DAMPING) { for (int i = 0; i < 3; ++i) { d.eye[i] = out[i]; d.behind[i] = out[i]-head[i]; } d.caught = took == TFP_EYE_CATCH_ON; }
    for (int i = 0; i < 3; ++i) w[i] = out[i]+root[i];
    memcpy(p[0], p[1], 12); memcpy(p[1], p[2], 12); memcpy(p[2], w, 12);
    if (n >= 2) { float sq = 0; for (int i = 0; i < 3; ++i) { const float c = p[2][i]-2*p[1][i]+p[0][i]; sq += c*c; } if (sqrtf(sq) > most) most = sqrtf(sq); }
    *left = apart(out, head); if (*left > *lag) *lag = *left;
    if (ms >= stop) { /* beyond the head along its move: down (kinds 0, 1); kind 2: +x against the root, the way the head came */
      const float beyond = kind == 2 ? out[0]-head[0] : head[2]-out[2];
      if (beyond > *past) *past = beyond;
      if (beyond > .015f) ++*past_frames;
    }
    double dt = 1000/fps;
    if (jitter) { draw = draw*1103515245u+12345u; dt *= 1+.4*(((draw>>8)&0xffff)/65535.0*2-1); }
    ms += dt;
  }
  return most;
}
/* THE CATCH alone over a scripted head (`at(ms)`, against a still root), `fps` frames a second, from 0 to `until` ms;
 * the damping's point is the head's itself (none) unless `damp_ms` > 0. Returns the largest change of the presented
 * step (m); `lag` the largest gap from the head, `last` what is left at the end. */
static float catch_run(void (*at)(double, float *), double fps, double until, float damp_ms, float limit, float *lag, float *last) {
  TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d);
  float p[3][3] = {{0}}, most = 0; int n = 0; *lag = 0;
  for (double ms = 0; ms <= until+1e-9; ms += 1000/fps, ++n) {
    float head[3], damped[3], out[3];
    at(ms, head);
    if (damp_ms > 0) tfp_eye_damp_follow(&d, head, 5000+ms, 250, damp_ms, limit, damped); else memcpy(damped, head, 12);
    const int took = tfp_eye_catch_step(&k, head, damped, 5000+ms, 250, damp_ms, limit, NULL, true, false, false, out);
    if (took != TFP_EYE_CATCH_DAMPING && damp_ms > 0) { for (int i = 0; i < 3; ++i) { d.eye[i] = out[i]; d.behind[i] = out[i]-head[i]; } d.caught = took == TFP_EYE_CATCH_ON; }
    memcpy(p[0], p[1], 12); memcpy(p[1], p[2], 12); memcpy(p[2], out, 12);
    if (n >= 2) { float sq = 0; for (int i = 0; i < 3; ++i) { const float v = p[2][i]-2*p[1][i]+p[0][i]; sq += v*v; } if (sqrtf(sq) > most) most = sqrtf(sq); }
    if (apart(out, head) > *lag) *lag = apart(out, head);
    *last = apart(out, head);
  }
  return most;
}
static void step_up(double ms, float *h) { h[0] = 0; h[1] = 0; h[2] = ms >= 100 ? -.4f : 0; }       /* 0.4 m in one frame */
static void ramp_up(double ms, float *h) { h[0] = 0; h[1] = 0; h[2] = ms < 100 ? 0 : ms < 250 ? (float)(ms-100)/1000*4 : .6f; } /* 4 m/s for 0.15 s from rest (round 55e: was 3 m/s, under the trigger of 0.10 m at 30 frames a second) */
static void rigid(double ms, float *h) { /* the get-up's frame 0: the head carried 0.24 m by a snap of the root's axes, then on */
  h[0] = ms >= 100 ? .24f : 0; h[1] = 0; h[2] = ms >= 133 ? (float)fmin(.8, (ms-133)/1000*5) : 0;
}
/* Round 61, THE ROOT ALONE in the damping: a dive down a slope, 33.4 ms a frame, the root and the head going on together
 * at (-1.8, 4.6, -3.9) m/s, the head 0.35 m above the root and on; in frame 10 the root is `jump` further on in one
 * frame (Bodycam soak 72-C, 23:41:33.554: 0.86 m down, by itself) and goes on from there; `head_too`: the head as well
 * (the game moving the whole body: 23:41:34.555). Bodycam's damping (300 ms, 0.10 m), the axes level. Returns the most
 * the presented eye's step in the world changed (a vector) from frame to frame, less the head's own change; `lag`
 * takes the largest lag. `rule`: the root's move alone taken off the damping (tfp_eye_damp_reseat). */
static float root_snap(bool rule, bool head_too, const float *jump, float *lag) {
  TfpEyeDamp d; tfp_eye_damp_reset(&d);
#ifdef TFP_EYE_DAMP_ROOT_ALONE
  TfpRootAlone r; tfp_root_alone_reset(&r);
#else
  (void)rule;
#endif
  const float v[3] = {-1.8f, 4.6f, -3.9f}, dt = .0334f;
  float shown[3][3] = {{0}}, heads[3][3] = {{0}}, most = 0; *lag = 0;
  for (int i = 0; i < 30; ++i) {
    float root[3], head[3], rel[3], out[3];
    for (int k = 0; k < 3; ++k) { root[k] = v[k]*dt*(float)i+(i >= 10 ? jump[k] : 0); head[k] = v[k]*dt*(float)i+(k == 2 ? .35f : .1f)+(head_too && i >= 10 ? jump[k] : 0); }
#ifdef TFP_EYE_DAMP_ROOT_ALONE
    float shift[3];
    if (tfp_root_alone_step(&r, root, head, 1000.0+i*33.4, 250, shift) && rule) tfp_eye_damp_reseat(&d, shift);
#endif
    for (int k = 0; k < 3; ++k) rel[k] = head[k]-root[k];
    const float l = tfp_eye_damp_follow(&d, rel, 1000.0+i*33.4, 250, 300, TFP_EYE_DAMP_LAG_M, out);
    if (i >= 12 && l > *lag) *lag = l;
    for (int n = 0; n < 2; ++n) for (int k = 0; k < 3; ++k) { shown[n][k] = shown[n+1][k]; heads[n][k] = heads[n+1][k]; }
    for (int k = 0; k < 3; ++k) { shown[2][k] = root[k]+out[k]; heads[2][k] = head[k]; }
    if (i < 2) continue;
    float e = 0, h = 0;
    for (int k = 0; k < 3; ++k) { const float de = shown[2][k]-2*shown[1][k]+shown[0][k], dh = heads[2][k]-2*heads[1][k]+heads[0][k]; e += de*de; h += dh*dh; }
    if (sqrtf(e)-sqrtf(h) > most) most = sqrtf(e)-sqrtf(h);
  }
  return most;
}
/* Round 61 review: a root that really stops. Running at `v` m/s along y, `ms` a frame; in frame 30 the root stops dead
 * and the head eases to a stop over 4 frames; the body stands 3 s, then walks sideways at 1.5 m/s for 1 s. The camera
 * damping `damp_ms`, `limit`. Returns how far the eye shown is off the head at most after the stop (from frame 40);
 * `fired` takes how often the root was taken to move alone. `rule`: what the rule finds is taken off the damping. */
static float root_stop(bool rule, float ms, float v, float damp_ms, float limit, int *fired) {
  TfpEyeDamp d; tfp_eye_damp_reset(&d); *fired = 0;
#ifdef TFP_EYE_DAMP_ROOT_ALONE
  TfpRootAlone r; tfp_root_alone_reset(&r);
#else
  (void)rule;
#endif
  const int stand = (int)(3000/ms), walk = (int)(1000/ms);
  float ry = 0, rx = 0, hy = 0, hx = 0, hv = v, most = 0; double t = 1000;
  for (int i = 0; i < 30+stand+walk; ++i) {
    t += ms;
    if (i > 0 && i < 30) { ry += v*ms/1000; hy += v*ms/1000; }
    else if (i >= 30 && i < 30+stand) { hv = fmaxf(0, hv-v/4); hy += hv*ms/1000; }
    else if (i >= 30+stand) { rx += 1.5f*ms/1000; hx += 1.5f*ms/1000; }
    const float root[3] = {rx, ry, 0}, head[3] = {hx, hy, 1.5f}; float rel[3], out[3];
#ifdef TFP_EYE_DAMP_ROOT_ALONE
    float shift[3];
    if (tfp_root_alone_step(&r, root, head, t, 250, shift)) { ++*fired; if (rule) tfp_eye_damp_reseat(&d, shift); }
#endif
    for (int k = 0; k < 3; ++k) rel[k] = head[k]-root[k];
    tfp_eye_damp_follow(&d, rel, t, 250, damp_ms, limit, out);
    float o = 0; for (int k = 0; k < 3; ++k) o += (out[k]-rel[k])*(out[k]-rel[k]);
    if (i >= 40 && sqrtf(o) > most) most = sqrtf(o);
  }
  return most;
}
/* Round 61 check: a hard start. The body stands, then in frame 10 the root goes from standing to `v` m/s along y in
 * one frame while the head eases in over 4 frames; it runs on for 1 s. The camera damping `damp_ms`, `limit`, `ms` a
 * frame. Returns the most the presented eye's step in the world changed from frame to frame (as root_snap measures it,
 * the head's own change not taken off); `fired` takes how often the root was taken to move alone. `rule`: what the rule
 * finds is taken off the damping. */
static float hard_start(bool rule, float ms, float v, float damp_ms, float limit, int *fired) {
  TfpEyeDamp d; tfp_eye_damp_reset(&d); *fired = 0;
#ifdef TFP_EYE_DAMP_ROOT_ALONE
  TfpRootAlone r; tfp_root_alone_reset(&r);
#else
  (void)rule;
#endif
  const int run = (int)(1000/ms);
  float ry = 0, hy = 0, hv = 0, shown[3] = {0}, most = 0; double t = 1000;
  for (int i = 0; i < 10+run; ++i) {
    t += ms;
    if (i >= 10) { ry += v*ms/1000; hv = fminf(v, hv+v/4); hy += hv*ms/1000; }
    const float root[3] = {0, ry, 0}, head[3] = {0, hy, 1.5f}; float rel[3], out[3];
#ifdef TFP_EYE_DAMP_ROOT_ALONE
    float shift[3];
    if (tfp_root_alone_step(&r, root, head, t, 250, shift)) { ++*fired; if (rule) tfp_eye_damp_reseat(&d, shift); }
#endif
    for (int k = 0; k < 3; ++k) rel[k] = head[k]-root[k];
    tfp_eye_damp_follow(&d, rel, t, 250, damp_ms, limit, out);
    shown[0] = shown[1]; shown[1] = shown[2]; shown[2] = ry+out[1];
    if (i >= 2) { const float c = fabsf(shown[2]-2*shown[1]+shown[0]); if (c > most) most = c; }
  }
  return most;
}
int main(void) {
  /* The option's percentage as a time constant: 0 none, 100 % 300 ms, linear; anything else is kept inside that. */
  CHECK(tfp_camera_damping_ms(0) == 0 && tfp_camera_damping_ms(60) == 180 && tfp_camera_damping_ms(100) == 300);
  CHECK(tfp_camera_damping_ms(150) == 300 && tfp_camera_damping_ms(-5) == 0 && tfp_camera_damping_ms(NAN) == 0);
  /* Without damping the eye is the true one in every frame, exactly. */
  {
    TfpEyeDamp d; tfp_eye_damp_reset(&d);
    for (int i = 0; i < 40; ++i) {
      float eye[3], out[3] = {9, 9, 9}; script(2, .05f, i*8.0, eye);
      CHECK(tfp_eye_damp_step(&d, eye, 5000+i*8.0, 250, 0, out) == 0 && same(out, eye) && !d.known);
    }
  }
  /* The first frame is the true eye; a still head stays exactly where it is. */
  {
    TfpEyeDamp d; tfp_eye_damp_reset(&d);
    float eye[3], out[3]; script(0, 0, 0, eye);
    CHECK(tfp_eye_damp_step(&d, eye, 5000, 250, 180, out) == 0 && same(out, eye) && d.known);
    for (int i = 1; i < 30; ++i) CHECK(tfp_eye_damp_step(&d, eye, 5000+i*16.0, 250, 180, out) == 0 && same(out, eye));
  }
  /* A step of the head: the eye goes there on the time constant, the same at any frame rate, and arrives. */
  {
    static const double rates[] = {30, 60, 144};
    float at[3][3], end[3], truth[3], start[3]; script(1, .05f, 0, start); script(1, .05f, 2000, truth);
    for (int r = 0; r < 3; ++r) {
      float lag = 0;
      play(1, .05f, 180, rates[r], 100+180+500/rates[r], at[r], &lag); /* one time constant after the step, to within a frame */
      CHECK(lag <= .05f+1e-5f);
      play(1, .05f, 180, rates[r], 2000, end, NULL);
      CHECK(apart(end, truth) < .0005f);
    }
    CHECK(fabsf(apart(at[1], start)-.05f*(1-expf(-1))) < .006f);
    CHECK(apart(at[0], at[1]) < .006f && apart(at[2], at[1]) < .004f);
    /* Nothing moves more in one frame than the time constant allows. */
    TfpEyeDamp d; tfp_eye_damp_reset(&d);
    float before[3], eye[3], out[3], most = 0; script(1, .05f, 0, before);
    for (int i = 0; i < 60; ++i) { script(1, .05f, i*1000.0/60, eye); tfp_eye_damp_step(&d, eye, 5000+i*1000.0/60, 250, 180, out);
      if (apart(out, before) > most) most = apart(out, before);
      memcpy(before, out, 12); }
    CHECK(most > .001f && most < .05f*(1000.0f/60/180)*1.01f);
  }
  /* A head that jerks 0.05 m there and back within 100 ms moves the eye clearly less than it moved itself. */
  {
    static const double rates[] = {30, 60, 144};
    for (int r = 0; r < 3; ++r) {
      const float raw = play(2, .05f, 0, rates[r], 600, NULL, NULL), damped = play(2, .05f, 180, rates[r], 600, NULL, NULL);
      CHECK(raw > .04f && damped > .002f && damped < raw*.5f);
    }
  }
  /* The lag is limited: however far the head goes in one frame, the eye is never more than 0.10 m behind it. */
  {
    TfpEyeDamp d; tfp_eye_damp_reset(&d);
    float eye[3] = {0, .2f, 1.5f}, out[3];
    tfp_eye_damp_step(&d, eye, 5000, 250, 300, out);
    eye[0] = .3f; eye[1] = -.2f; eye[2] = 1.5f; /* 0.5 m in one frame */
    const float behind = tfp_eye_damp_step(&d, eye, 5016, 250, 300, out);
    CHECK(fabsf(behind-TFP_EYE_DAMP_LAG_M) < 1e-5f && fabsf(apart(out, eye)-TFP_EYE_DAMP_LAG_M) < 1e-5f);
    for (int i = 2; i < 200; ++i) { eye[0] += .02f; CHECK(tfp_eye_damp_step(&d, eye, 5000+i*16.0, 250, 300, out) <= TFP_EYE_DAMP_LAG_M+1e-5f); }
  }
  /* It starts again from the true eye: after a pause longer than the gap, a tick that goes back, a reset, an input
   * that is not a number, and a frame without damping. */
  {
    TfpEyeDamp d; tfp_eye_damp_reset(&d);
    float a[3] = {0, .2f, 1.5f}, b[3] = {0, .25f, 1.5f}, out[3];
    tfp_eye_damp_step(&d, a, 5000, 250, 180, out);
    CHECK(tfp_eye_damp_step(&d, b, 5016, 250, 180, out) > .04f);             /* behind */
    CHECK(tfp_eye_damp_step(&d, a, 5016+251, 250, 180, out) == 0 && same(out, a)); /* a pause */
    CHECK(tfp_eye_damp_step(&d, b, 5300, 250, 180, out) > .04f);
    CHECK(tfp_eye_damp_step(&d, a, 5200, 250, 180, out) == 0 && same(out, a)); /* the clock went back */
    CHECK(tfp_eye_damp_step(&d, b, 5216, 250, 180, out) > .04f);
    tfp_eye_damp_reset(&d);
    CHECK(tfp_eye_damp_step(&d, a, 5232, 250, 180, out) == 0 && same(out, a));
    CHECK(tfp_eye_damp_step(&d, b, 5248, 250, 180, out) > .04f);
    float bad[3] = {0, NAN, 1.5f};
    CHECK(tfp_eye_damp_step(&d, bad, 5264, 250, 180, out) == 0 && out[0] == 0 && out[1] != out[1] && !d.known);
    CHECK(tfp_eye_damp_step(&d, a, 5280, 250, 180, out) == 0 && same(out, a));
    CHECK(tfp_eye_damp_step(&d, b, 5296, 250, 180, out) > .04f);
    CHECK(tfp_eye_damp_step(&d, b, (double)NAN, 250, 180, out) == 0 && same(out, b) && !d.known);
    CHECK(tfp_eye_damp_step(&d, a, 5312, 250, 180, out) == 0 && same(out, a));
    CHECK(tfp_eye_damp_step(&d, b, 5328, 250, 180, out) > .04f);
    CHECK(tfp_eye_damp_step(&d, b, 5344, 250, 0, out) == 0 && same(out, b) && !d.known); /* the option at 0 */
    CHECK(tfp_eye_damp_step(&d, a, 5360, 250, 180, out) == 0 && same(out, a));
    /* The same instant again: the same answer. */
    float first[3], again[3];
    tfp_eye_damp_step(&d, b, 5376, 250, 180, first); tfp_eye_damp_step(&d, b, 5376, 250, 180, again);
    CHECK(same(first, again) && !same(first, b));
    CHECK(tfp_eye_damp_step(&d, b, 5392, 250, (float)NAN, out) == 0 && same(out, b) && !d.known); /* a time constant that is not a number: none */
  }
  /* Letting go (the body leaves 'on foot', full aim begins): the lag that is carried is eased out on 40 ms, whatever
   * the head does meanwhile, and the state is forgotten once it is gone. */
  {
    static const double rates[] = {30, 60, 144};
    for (int r = 0; r < 3; ++r) {
      TfpEyeDamp d; tfp_eye_damp_reset(&d);
      float a[3] = {0, .2f, 1.5f}, b[3] = {.3f, -.2f, 1.5f}, out[3], behind[3] = {9, 9, 9};
      CHECK(tfp_eye_damp_release(&d, 4990, 250, behind) == 0 && behind[0] == 0 && behind[1] == 0 && behind[2] == 0); /* nothing carried */
      tfp_eye_damp_step(&d, a, 5000, 250, 300, out);
      CHECK(tfp_eye_damp_release(&d, 5001, 250, behind) == 0 && !d.known); /* a still head: nothing carried either */
      tfp_eye_damp_step(&d, a, 5000, 250, 300, out);
      CHECK(fabsf(tfp_eye_damp_step(&d, b, 5010, 250, 300, out)-TFP_EYE_DAMP_LAG_M) < 1e-5f); /* 0.10 m behind */
      const float first[3] = {out[0]-b[0], out[1]-b[1], out[2]-b[2]};
      float last = TFP_EYE_DAMP_LAG_M, at150 = 9; bool gone = false;
      CHECK(tfp_eye_damp_release(&d, 5010, 250, behind) == last && same(behind, first)); /* the same instant: not dropped */
      for (int i = 1; i*1000.0/rates[r] <= 400; ++i) {
        const double ms = i*1000.0/rates[r];
        const float lag = tfp_eye_damp_release(&d, 5010+ms, 250, behind);
        CHECK(lag <= last && fabsf(lag-sqrtf(behind[0]*behind[0]+behind[1]*behind[1]+behind[2]*behind[2])) < 1e-6f);
        if (!gone && lag > 0) CHECK(fabsf(lag-TFP_EYE_DAMP_LAG_M*expf(-(float)ms/TFP_EYE_DAMP_RELEASE_MS)) < 1e-4f
            && fabsf(behind[0]*first[1]-behind[1]*first[0]) < 1e-6f); /* on the time constant, along the same line */
        if (lag == 0) { gone = true; CHECK(!d.known); }
        if (ms <= 150) at150 = lag;
        last = lag;
      }
      CHECK(gone && at150 < .01f);
    }
    /* Damping that begins again while the lag is let go starts from where the eye was shown. */
    TfpEyeDamp d; tfp_eye_damp_reset(&d);
    float a[3] = {0, .2f, 1.5f}, b[3] = {0, .28f, 1.5f}, c[3] = {.5f, .28f, 1.2f}, out[3], behind[3];
    tfp_eye_damp_step(&d, a, 5000, 250, 300, out); tfp_eye_damp_step(&d, b, 5010, 250, 300, out);
    const float lag = tfp_eye_damp_release(&d, 5020, 250, behind);
    CHECK(lag > .05f && lag < .08f);
    CHECK(fabsf(tfp_eye_damp_step(&d, c, 5020, 250, 300, out)-lag) < 1e-6f && fabsf(out[0]-(c[0]+behind[0])) < 1e-6f
        && fabsf(out[1]-(c[1]+behind[1])) < 1e-6f && fabsf(out[2]-(c[2]+behind[2])) < 1e-6f);
    /* A pause, or a clock that went back, while letting go: forgotten at once. */
    tfp_eye_damp_step(&d, a, 6000, 250, 300, out); tfp_eye_damp_step(&d, b, 6010, 250, 300, out);
    CHECK(tfp_eye_damp_release(&d, 6010+251, 250, behind) == 0 && behind[1] == 0 && !d.known);
    tfp_eye_damp_step(&d, a, 7000, 250, 300, out); tfp_eye_damp_step(&d, b, 7010, 250, 300, out);
    CHECK(tfp_eye_damp_release(&d, 7000, 250, behind) == 0 && behind[1] == 0 && !d.known);
    tfp_eye_damp_step(&d, a, 8000, 250, 300, out); tfp_eye_damp_step(&d, b, 8010, 250, 300, out);
    CHECK(tfp_eye_damp_release(&d, (double)NAN, 250, behind) == 0 && behind[1] == 0 && !d.known);
  }
  /* The camera style (the Bodycam option). Bodycam is the camera damping option as it is, with the 0.10 m limit;
   * Stable follows the head on 350 ms with up to 0.25 m of lag, whatever the option says. */
  {
    const TfpCameraStyle bodycam = tfp_camera_style(true, 180), stable = tfp_camera_style(false, 180), stable_raw = tfp_camera_style(false, 0);
    CHECK(bodycam.eye_damp_ms == 180 && bodycam.eye_lag_m == TFP_EYE_DAMP_LAG_M && bodycam.kick_damp_ms == 180 && bodycam.foot_kick == 1 && bodycam.thrown_kick == 1);
    CHECK(tfp_camera_style(true, 0).eye_damp_ms == 0 && tfp_camera_style(true, 0).kick_damp_ms == 0);
    CHECK(stable.eye_damp_ms == 350 && stable.eye_lag_m == .25f && stable.kick_damp_ms == 250 && stable.foot_kick == 0 && stable.thrown_kick == .5f);
    CHECK(stable_raw.eye_damp_ms == 350 && stable_raw.eye_lag_m == .25f && stable_raw.kick_damp_ms == 250);
    /* The limit given is the limit used: tfp_eye_damp_step is tfp_eye_damp_follow at 0.10 m, bit for bit. */
    TfpEyeDamp a, b; tfp_eye_damp_reset(&a); tfp_eye_damp_reset(&b);
    for (int i = 0; i < 200; ++i) {
      float eye[3], one[3], two[3]; script(i < 100 ? 1 : 2, i < 100 ? .5f : .05f, i*7.0, eye);
      const float first = tfp_eye_damp_step(&a, eye, 5000+i*7.0, 250, 180, one), second = tfp_eye_damp_follow(&b, eye, 5000+i*7.0, 250, 180, TFP_EYE_DAMP_LAG_M, two);
      CHECK(first == second && same(one, two));
    }
    static const double rates[] = {30, 60, 144};
    for (int r = 0; r < 3; ++r) {
      /* A head that jerks 0.05 m there and back within 100 ms: the eye moves a fifth of that at most (0.008 m; the
       * same jerk moves it 0.014 m at Bodycam's default 180 ms and 0.05 m undamped), and is back within a second. */
      TfpEyeDamp d; tfp_eye_damp_reset(&d);
      float start[3], eye[3], out[3] = {0}, peak = 0, lag = 0; script(2, .05f, 0, start);
      for (int i = 0; i*1000.0/rates[r] <= 1400; ++i) {
        const double ms = i*1000.0/rates[r];
        script(2, .05f, ms, eye);
        const float behind = tfp_eye_damp_follow(&d, eye, 5000+ms, 250, stable.eye_damp_ms, stable.eye_lag_m, out);
        CHECK(fabsf(behind-apart(out, eye)) < 1e-5f);
        if (behind > lag) lag = behind;
        if (apart(out, start) > peak) peak = apart(out, start);
      }
      const float body = play(2, .05f, 180, rates[r], 1400, NULL, NULL);
      printf("Stable eye, %g frames a second: a 0.05 m jerk of the head moves it %.4f m (Bodycam at 60 %%: %.4f m), %.4f m left after 1.2 s\n",
             rates[r], peak, body, apart(out, start));
      CHECK(peak > .001f && peak < .010f && peak < body*.6f && lag <= .05f+1e-5f && apart(out, start) < .0005f);
      /* A head that drops 0.5 m and stays (a crouch, going prone): followed to within 0.05 m inside 1.2 s, never
       * more than 0.25 m behind, and never past it. */
      tfp_eye_damp_reset(&d);
      float truth[3], worst = 0, within = -1, at1200 = 9, before_left = 9; script(1, .5f, 5000, truth);
      for (int i = 0; i*1000.0/rates[r] <= 2500; ++i) {
        const double ms = i*1000.0/rates[r];
        script(1, .5f, ms, eye);
        const float behind = tfp_eye_damp_follow(&d, eye, 5000+ms, 250, stable.eye_damp_ms, stable.eye_lag_m, out);
        if (behind > worst) worst = behind;
        if (ms >= 100) {
          const float left = apart(out, truth);
          CHECK(left <= before_left+1e-6f); /* only ever nearer */
          before_left = left;
          if (within < 0 && left < .05f) within = (float)ms-100;
          if (ms-100 <= 1200) at1200 = left;
        }
      }
      printf("Stable eye, %g frames a second: a 0.5 m drop of the head is at most %.3f m ahead of the eye, within 0.05 m after %.0f ms, %.4f m left at 1.2 s\n",
             rates[r], worst, within, at1200);
      CHECK(fabsf(worst-.25f) < 1e-5f && within > 0 && within < 1200 && at1200 < .05f && apart(out, truth) < .001f);
    }
  }
  /* A change of camera style while a lag is carried never moves the eye by itself. The limit in force goes down to
   * the new style's at TFP_EYE_DAMP_LIMIT_M_S, and the time constant is not shortened before it is there; a limit
   * that goes up, and a longer time constant, hold nothing back and are in force at once. */
  {
    const TfpCameraStyle bodycam = tfp_camera_style(true, 180), stable = tfp_camera_style(false, 180);
    static const double rates[] = {30, 60, 144};
    for (int r = 0; r < 3; ++r) {
      const double dt = 1000.0/rates[r];
      /* Stable, and the head drops 0.5 m in one frame: 0.25 m carried. Then Bodycam, [0] with the head staying
       * there, [1] with the head going on down at 1 m a second, so the eye is pulled along at the limit. `stay` is
       * the same camera left in Stable. Counted: the most the eye moves in one frame against the true eye (with a
       * still head, the most it moves at all), and the same for `stay`. */
      for (int going = 0; going < 2; ++going) {
        TfpEyeDamp d, stay; tfp_eye_damp_reset(&d);
        float eye[3] = {.03f, .24f, 1.54f}, out[3], kept[3];
        tfp_eye_damp_follow(&d, eye, 5000, 250, stable.eye_damp_ms, stable.eye_lag_m, out);
        eye[2] -= .5f;
        float lag = tfp_eye_damp_follow(&d, eye, 5000+dt, 250, stable.eye_damp_ms, stable.eye_lag_m, out);
        CHECK(fabsf(lag-.25f) < 1e-5f);
        stay = d;
        float most = 0, own = 0, first = 0, at300 = 9, behind[3], stay_behind[3];
        for (int i = 0; i < 3; ++i) behind[i] = stay_behind[i] = out[i]-eye[i];
        for (int i = 1; i*1000.0/rates[r] <= 1000; ++i) {
          const double ms = i*1000.0/rates[r];
          if (going) eye[2] -= (float)(dt/1000);
          lag = tfp_eye_damp_follow(&d, eye, 5000+dt+ms, 250, bodycam.eye_damp_ms, bodycam.eye_lag_m, out);
          tfp_eye_damp_follow(&stay, eye, 5000+dt+ms, 250, stable.eye_damp_ms, stable.eye_lag_m, kept);
          CHECK(fabsf(lag-apart(out, eye)) < 1e-5f);
          const float now[3] = {out[0]-eye[0], out[1]-eye[1], out[2]-eye[2]}, stay_now[3] = {kept[0]-eye[0], kept[1]-eye[1], kept[2]-eye[2]};
          const float moved = apart(now, behind), stay_moved = apart(stay_now, stay_behind);
          if (i == 1) first = moved;
          if (moved > most) most = moved;
          if (stay_moved > own) own = stay_moved;
          if (ms >= 300 && at300 == 9) at300 = lag;
          memcpy(behind, now, 12); memcpy(stay_behind, stay_now, 12);
        }
        printf("Stable to Bodycam with 0.25 m carried, %g frames a second, the head %s: %.4f m in the first frame, at most %.4f m in one frame "
               "(Stable itself: %.4f m), %.4f m behind after 300 ms\n", rates[r], going ? "going on down" : "still", first, most, own, at300);
        /* Stable's own follow from 0.25 m is 0.0227 m in a frame at 30 frames a second: the change adds nothing to it. */
        CHECK(most <= (own > .02f ? own : .02f)+1e-6f);
        CHECK(at300 <= bodycam.eye_lag_m+1e-5f && lag <= bodycam.eye_lag_m+1e-5f);
        if (going) CHECK(fabsf(lag-bodycam.eye_lag_m) < 1e-5f); else CHECK(lag < .01f);
      }
      /* The other way: Bodycam with 0.10 m carried, then Stable. The eye moves no more in any frame than Bodycam
       * itself would have moved it, and Stable's 0.25 m is the limit at once: a further drop is taken up to it. */
      {
        TfpEyeDamp d, stay; tfp_eye_damp_reset(&d);
        float eye[3] = {.03f, .24f, 1.54f}, out[3], kept[3], before[3], stay_before[3];
        tfp_eye_damp_follow(&d, eye, 5000, 250, bodycam.eye_damp_ms, bodycam.eye_lag_m, out);
        eye[2] -= .5f;
        float lag = tfp_eye_damp_follow(&d, eye, 5000+dt, 250, bodycam.eye_damp_ms, bodycam.eye_lag_m, out);
        CHECK(fabsf(lag-.10f) < 1e-5f);
        stay = d; memcpy(before, out, 12); memcpy(stay_before, out, 12);
        bool more = false;
        for (int i = 1; i <= 6; ++i) {
          lag = tfp_eye_damp_follow(&d, eye, 5000+dt+i*dt, 250, stable.eye_damp_ms, stable.eye_lag_m, out);
          tfp_eye_damp_follow(&stay, eye, 5000+dt+i*dt, 250, bodycam.eye_damp_ms, bodycam.eye_lag_m, kept);
          if (apart(out, before) > apart(kept, stay_before)+1e-6f) more = true;
          memcpy(before, out, 12); memcpy(stay_before, kept, 12);
        }
        CHECK(!more && lag > .03f);
        eye[2] -= .5f;
        CHECK(fabsf(tfp_eye_damp_follow(&d, eye, 5000+dt+7*dt, 250, stable.eye_damp_ms, stable.eye_lag_m, out)-.25f) < 1e-5f);
      }
      /* Bodycam with camera damping 0 while Stable carries 0.25 m: no damping is left, and the lag is let go, by
       * what the 40 ms of tfp_eye_damp_release takes or by 0.55 m a second, whichever is less in that frame: never
       * dropped in one frame, gone within 600 ms, and `release` itself is not changed by a bit. */
      {
        TfpEyeDamp d, plain; tfp_eye_damp_reset(&d);
        float eye[3] = {.03f, .24f, 1.54f}, out[3], behind[3], other[3];
        tfp_eye_damp_follow(&d, eye, 5000, 250, stable.eye_damp_ms, stable.eye_lag_m, out);
        eye[2] -= .5f;
        float lag = tfp_eye_damp_follow(&d, eye, 5000+dt, 250, stable.eye_damp_ms, stable.eye_lag_m, out), most = 0, first = 0; double gone = -1;
        plain = d;
        const float fast = tfp_eye_damp_release(&plain, 5000+2*dt, 250, other);
        CHECK(fabsf(fast-.25f*expf(-(float)dt/TFP_EYE_DAMP_RELEASE_MS)) < 1e-6f); /* as it was */
        for (int i = 1; i*1000.0/rates[r] <= 1000 && gone < 0; ++i) {
          const float now = tfp_eye_damp_release_slowly(&d, 5000+dt+i*1000.0/rates[r], 250, behind);
          CHECK(now <= lag && now >= fast*(i == 1)-1e-6f && fabsf(behind[0]) < 1e-6f && fabsf(behind[1]) < 1e-6f && behind[2] >= 0);
          if (i == 1) first = lag-now;
          if (lag-now > most && now > 0) most = lag-now;
          if (!(now > 0)) gone = i*1000.0/rates[r];
          lag = now;
        }
        printf("Stable to Bodycam at damping 0 with 0.25 m carried, %g frames a second: let go by %.4f m in the first frame (40 ms alone: %.4f m), "
               "at most %.4f m in one frame, gone after %.0f ms\n", rates[r], first, .25f-fast, most, gone);
        CHECK(most <= .02f && most <= TFP_EYE_DAMP_LIMIT_M_S*(float)dt/1000+1e-6f && gone > 300 && gone <= 600 && !d.known);
        /* A lag small enough for the 40 ms to be the slower of the two: the same bits as `release`. */
        TfpEyeDamp a, b; tfp_eye_damp_reset(&a);
        float small[3] = {.03f, .24f, 1.54f};
        tfp_eye_damp_follow(&a, small, 5000, 250, 180, .10f, out);
        small[2] -= .01f;
        tfp_eye_damp_follow(&a, small, 5000+dt, 250, 180, .10f, out);
        b = a;
        CHECK(tfp_eye_damp_release_slowly(&a, 5000+2*dt, 250, behind) == tfp_eye_damp_release(&b, 5000+2*dt, 250, other) && same(behind, other) && behind[2] > 0);
      }
    }
  }
  /* Round 49, the frame the eye is damped in (tfp_damp_frame_step): level, and it turns with the root's heading only as
   * far as the view's heading turns the same way in that frame. */
  {
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], frame[9];
    /* The first frame is the root's own, to the bit; a level root that turns with the view stays the frame, to the bit
     * (what the damping worked in before round 49), whether the view turns as far or further. */
    for (int i = 0; i < 60; ++i) {
      level_axes(20+3.0f*i, axes); level_view(-70+(i < 30 ? 3.0f : 5.0f)*i-(i < 30 ? 0 : 60), -10, view);
      CHECK(tfp_damp_frame_step(&f, axes, view, 5000+i*16.0, 250, frame) && !memcmp(frame, axes, sizeof axes));
    }
    /* The other way round too, and at a turn of nothing. */
    tfp_damp_frame_reset(&f);
    for (int i = 0; i < 20; ++i) {
      level_axes(200-4.0f*(i < 10 ? i : 10), axes); level_view(100-6.0f*(i < 10 ? i : 10), 25, view);
      CHECK(tfp_damp_frame_step(&f, axes, view, 5960+i*16.0, 250, frame) && !memcmp(frame, axes, sizeof axes));
    }
  }
  { /* The root spins under a still view (the get-up of soak 60, round 30's whip): the frame stands still. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], first[9], frame[9]; level_view(164, 14, view);
    level_axes(-110.7f, axes);
    CHECK(tfp_damp_frame_step(&f, axes, view, 5000, 250, first) && !memcmp(first, axes, sizeof axes));
    for (int i = 1; i <= 8; ++i) {
      level_axes(-110.7f+16.5f*i, axes);
      CHECK(!tfp_damp_frame_step(&f, axes, view, 5000+i*33.0, 250, frame) && level_frame(frame) && fabsf(turned(heading(first), heading(frame))) < 1e-3f);
    }
    /* From there the root turns with the view again: the frame turns as far as they do, from where it stood. */
    float before = heading(frame);
    for (int i = 1; i <= 6; ++i) {
      level_axes(-110.7f+16.5f*8+5.0f*i, axes); level_view(164+5.0f*i, 14, view);
      CHECK(!tfp_damp_frame_step(&f, axes, view, 5264+i*33.0, 250, frame) && level_frame(frame) && fabsf(turned(before, heading(frame))-5) < 1e-3f);
      before = heading(frame);
    }
  }
  { /* Only the view turns (a flick of the mouse over a still body): the frame is the root's, still. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], frame[9]; level_axes(40, axes);
    for (int i = 0; i < 12; ++i) {
      level_view(40+25.0f*i, 0, view);
      CHECK(tfp_damp_frame_step(&f, axes, view, 5000+i*16.0, 250, frame) && !memcmp(frame, axes, sizeof axes));
    }
  }
  { /* Opposite senses: not at all. The same sense, the view less far: as far as the view. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], first[9], frame[9];
    level_axes(10, axes); level_view(10, 0, view); tfp_damp_frame_step(&f, axes, view, 5000, 250, first);
    for (int i = 1; i <= 5; ++i) {
      level_axes(10+8.0f*i, axes); level_view(10-6.0f*i, 0, view);
      CHECK(!tfp_damp_frame_step(&f, axes, view, 5000+i*16.0, 250, frame) && level_frame(frame) && fabsf(turned(heading(first), heading(frame))) < 1e-3f);
    }
    for (int i = 1; i <= 5; ++i) {
      level_axes(50-9.0f*i, axes); level_view(-20-2.0f*i, 0, view);
      CHECK(!tfp_damp_frame_step(&f, axes, view, 5080+i*16.0, 250, frame) && level_frame(frame) && fabsf(turned(heading(first), heading(frame))+2.0f*i) < 1e-3f);
    }
  }
  { /* Across +-180 degrees a turn is the short way round, for the root and for the view. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], frame[9];
    level_axes(175, axes); level_view(-178, 0, view); tfp_damp_frame_step(&f, axes, view, 5000, 250, frame);
    level_axes(-175, axes); level_view(172, 0, view); /* the root +10, the view -10: opposite */
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5016, 250, frame) && fabsf(turned(175, heading(frame))) < 1e-3f);
    level_axes(-179, axes); level_view(-170, 0, view); /* the root -4 (the short way), the view +18 across the seam: opposite */
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5032, 250, frame) && fabsf(turned(175, heading(frame))) < 1e-3f);
    level_axes(171, axes); level_view(175, 0, view);   /* the root -10 across the seam, the view -15 across it: the root's 10 */
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5048, 250, frame) && fabsf(turned(175, heading(frame))+10) < 1e-3f);
  }
  { /* It starts again at the root's heading after a pause, a clock that went back, and what is not a number. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], frame[9]; level_view(0, 0, view);
    for (int i = 0; i <= 4; ++i) { level_axes(30.0f*i, axes); tfp_damp_frame_step(&f, axes, view, 5000+i*16.0, 250, frame); }
    CHECK(fabsf(turned(0, heading(frame))) < 1e-3f);
    level_axes(150, axes);
    CHECK(tfp_damp_frame_step(&f, axes, view, 5064+251, 250, frame) && !memcmp(frame, axes, sizeof axes));
    level_axes(180, axes);
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5064+251+16, 250, frame) && fabsf(turned(150, heading(frame))) < 1e-3f);
    CHECK(tfp_damp_frame_step(&f, axes, view, 5064, 250, frame) && !memcmp(frame, axes, sizeof axes));
    float broken[9]; memcpy(broken, axes, sizeof axes); broken[3] = NAN;
    CHECK(tfp_damp_frame_step(&f, broken, view, 5080, 250, frame) && !f.known);
    level_axes(-90, axes);
    CHECK(tfp_damp_frame_step(&f, axes, view, 5096, 250, frame) && !memcmp(frame, axes, sizeof axes));
    tfp_damp_frame_reset(&f);
    CHECK(!f.known);
  }
  { /* Without a view to compare with (none given, straight up or down, not a number) the frame turns with the root. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], frame[9]; const float up[3] = {0, 0, 1}, nan[3] = {NAN, 0, 0};
    for (int i = 0; i < 12; ++i) {
      level_axes(12.0f*i, axes);
      CHECK(tfp_damp_frame_step(&f, axes, i < 4 ? NULL : i < 8 ? up : nan, 5000+i*16.0, 250, frame) && !memcmp(frame, axes, sizeof axes));
    }
  }
  { /* A root that is not level (lying, on a slope): the frame is level, at the heading of the root's forward axis. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    const float tilted[9] = {-0.269517f, -0.924934f, 0.268060f, 0.901390f, -0.340268f, -0.267794f, 0.338904f, 0.169452f, 0.925435f};
    float view[3], frame[9]; level_view(164, 14, view);
    CHECK(!tfp_damp_frame_step(&f, tilted, view, 5000, 250, frame) && level_frame(frame) && fabsf(turned(heading(tilted), heading(frame))) < 1e-3f);
    /* The tilt going in one frame, the heading with it, the view still: the frame stays. */
    float axes[9]; level_axes(heading(tilted)+21, axes);
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5033, 250, frame) && level_frame(frame) && fabsf(turned(heading(tilted), heading(frame))) < 1e-3f);
  }
  { /* A turn of the root of more than a quarter circle in one frame is no turn: the game has set the root's axes anew
     * (out of an emote into a dive backwards the heading flips 157 to 180 degrees in a frame, soaks 28 and 29), which
     * the continuity reads as a cut of the pose in the root's own axes (THE CUT). The frame goes with it, as before. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    float axes[9], view[3], frame[9]; level_view(5, 0, view);
    level_axes(-17.6f, axes); tfp_damp_frame_step(&f, axes, view, 5000, 250, frame);
    level_axes(-174.5f, axes);
    CHECK(tfp_damp_frame_step(&f, axes, view, 5033, 250, frame) && !memcmp(frame, axes, sizeof axes));
    level_axes(-174.5f+89, axes); /* under it: a turn, and the view did not make it */
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5066, 250, frame) && fabsf(turned(-174.5f, heading(frame))) < 1e-3f);
    level_axes(-174.5f+89-91, axes); /* over it, from a frame that already stands off the root: it keeps standing off as far */
    CHECK(!tfp_damp_frame_step(&f, axes, view, 5099, 250, frame) && fabsf(turned(-174.5f-91, heading(frame))) < 1e-3f);
  }
  { /* A forward axis straight up (a body thrown, while a lag is let go): the frame of the frame before stands. */
    TfpDampFrame f; tfp_damp_frame_reset(&f);
    const float upright[9] = {1, 0, 0, 0, 0, 1, 0, -1, 0};
    float axes[9], view[3], frame[9], kept[9]; level_view(30, 0, view);
    CHECK(tfp_damp_frame_step(&f, upright, view, 5000, 250, frame) && !memcmp(frame, upright, sizeof upright) && !f.known); /* nothing before it: the axes */
    level_axes(30, axes); tfp_damp_frame_step(&f, axes, view, 5016, 250, frame);
    level_axes(50, axes); CHECK(!tfp_damp_frame_step(&f, axes, view, 5032, 250, kept) && fabsf(turned(30, heading(kept))) < 1e-3f);
    CHECK(!tfp_damp_frame_step(&f, upright, view, 5048, 250, frame) && level_frame(frame) && fabsf(turned(30, heading(frame))) < 1e-3f);
    level_axes(50, axes); CHECK(!tfp_damp_frame_step(&f, axes, view, 5064, 250, frame) && fabsf(turned(30, heading(frame))) < 1e-3f);
  }
  /* The get-up of soak 60 (tests/reference/soak-60-standup.h). In the root's axes, as built before round 49, the eye's
   * step changes by 0.31 m in a frame; in the frame of tfp_damp_frame_step the first frame is 0.06 m at most and no
   * frame over 0.10 m. */
  {
    enum { ROWS = sizeof standup_rows/sizeof standup_rows[0] };
    float old[ROWS], now[ROWS], old_most = 0, now_most = 0; int first = -1;
    standup(false, old); standup(true, now);
    for (int i = 0; i < ROWS; ++i) {
      if (first < 0 && old[i] >= .06f) first = i;
      if (old[i] > old_most) old_most = old[i];
      if (now[i] > now_most) now_most = now[i];
    }
    printf("stand-up from lying on the back (soak 60, Stable), the change of the shown eye's step, row by row from row %d:\n  root's axes:", first);
    for (int i = first; i >= 0 && i < ROWS; ++i) printf(" %.3f", old[i]);
    printf("\n  round 49:   ");
    for (int i = first; i >= 0 && i < ROWS; ++i) printf(" %.3f", now[i]);
    printf("\n");
    CHECK(first == 6 && fabsf(old[6]-.291f) < .01f && fabsf(old_most-.312f) < .01f && fabsf(old[8]-old_most) < 1e-6f);
    CHECK(first >= 0 && now[first] <= .06f);
    CHECK(now_most <= .10f);
  }
  /* ---- Round 55, THE CATCH (tfp_eye_catch_step). ---- */
  {
    /* Where the damping's step does not change by TFP_EYE_CATCH_TRIGGER_M, it is the damping's to the bit, and the
     * catch never has the eye: a calm head through the Bodycam damping at 30, 60 and 144 frames a second. */
    static const double rates[] = {30, 60, 144};
    for (int r = 0; r < 3; ++r) {
      TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d); bool bit = true;
      for (int i = 0; i < (int)rates[r]*2; ++i) {
        float head[3], damped[3], out[3]; script(2, .05f, i*1000/rates[r], head);
        tfp_eye_damp_follow(&d, head, 5000+i*1000/rates[r], 250, 180, TFP_EYE_DAMP_LAG_M, damped);
        bit = bit && tfp_eye_catch_step(&k, head, damped, 5000+i*1000/rates[r], 250, 180, TFP_EYE_DAMP_LAG_M, NULL, true, false, false, out) == TFP_EYE_CATCH_DAMPING
              && same(out, damped);
      }
      CHECK(bit && !k.on);
    }
    /* A step of 0.4 m in one frame, a ramp of 4 m/s from rest, and a rigid snap of 0.24 m followed by 5 m/s: the step
     * changes by no more than the catch's bound in any frame (TFP_EYE_CATCH_ACCEL dt^2, stiffened in proportion past
     * 0.30 m, and never over TFP_EYE_CATCH_STEP_M: round 55e), the gap stays under 0.8 m, and the eye is on the head at
     * the end. */
    void (*heads[])(double, float *) = {step_up, ramp_up, rigid};
    static const char *names[] = {"a step of 0.4 m", "4 m/s from rest", "the get-up's rigid snap and rise"};
    for (int h = 0; h < 3; ++h) for (int r = 0; r < 3; ++r) {
      float lag, last; const double dt = 1000/rates[r];
      const float most = catch_run(heads[h], rates[r], 1500, 0, 0, &lag, &last);
      const float bound = fminf(TFP_EYE_CATCH_ACCEL*(float)(dt*dt)/1e6f*fmaxf(1, lag/TFP_EYE_CATCH_KNEE_M), TFP_EYE_CATCH_STEP_M);
      printf("THE CATCH, %s, %g frames a second: the step changes by %.4f m at most, %.3f m behind at most, %.5f m at the end\n", names[h], rates[r], most, lag, last);
      /* a head whose own step changes by under TFP_EYE_CATCH_TRIGGER_M is not caught (4 m/s at 60 and 144 frames a second) */
      CHECK((lag > 0 ? most <= bound+1e-4f : most < TFP_EYE_CATCH_TRIGGER_M) && lag <= .8f && last < 1e-3f);
      if (r == 0) CHECK(most < .06f);
    }
    /* The hand-back, from rest to rest: the same step through the Stable damping (350 ms, 0.25 m). The catch takes the
     * snap and hands the eye back once the damping's own step from where the eye is would be within
     * TFP_EYE_CATCH_BACK_M of the catch's; from there every frame is the damping's, to the bit. */
    {
      TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d); TfpEyeDamp alone; tfp_eye_damp_reset(&alone);
      int on = 0, back = -1, again = 0; bool bit_after = true; float p[3][3] = {{0}}, most = 0;
      for (int i = 0; i < 90; ++i) {
        float head[3], damped[3], out[3], ref[3]; const double ms = i*1000.0/30;
        step_up(ms, head);
        tfp_eye_damp_follow(&d, head, 5000+ms, 250, 350, .25f, damped);
        const int took = tfp_eye_catch_step(&k, head, damped, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, out);
        if (took != TFP_EYE_CATCH_DAMPING) { for (int a = 0; a < 3; ++a) { d.eye[a] = out[a]; d.behind[a] = out[a]-head[a]; } d.caught = took == TFP_EYE_CATCH_ON; }
        if (took == TFP_EYE_CATCH_ON) ++on;
        if (took == TFP_EYE_CATCH_BACK) { back = i; memcpy(&alone, &d, sizeof d); }
        if (back >= 0 && i > back) { tfp_eye_damp_follow(&alone, head, 5000+ms, 250, 350, .25f, ref); bit_after = bit_after && same(ref, out) && took == TFP_EYE_CATCH_DAMPING; ++again; }
        memcpy(p[0], p[1], 12); memcpy(p[1], p[2], 12); memcpy(p[2], out, 12);
        if (i >= 2) { float sq = 0; for (int a = 0; a < 3; ++a) { const float v = p[2][a]-2*p[1][a]+p[0][a]; sq += v*v; } most = fmaxf(most, sqrtf(sq)); }
      }
      printf("THE CATCH in the Stable damping, a step of 0.4 m: caught for %d frames, handed back at %.0f ms, the step changes by %.4f m at most\n", on, back*1000.0/30-100, most);
      CHECK(on > 3 && back > 0 && again > 30 && bit_after && most < .06f);
    }
    /* Held on (a dive in the Stable style): it never hands back while held, and when the hold ends it hands back from
     * rest to rest, as above, with no frame over the bound. */
    {
      TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d);
      int back = -1; bool held_on = true; float p[3][3] = {{0}}, most = 0;
      for (int i = 0; i < 90; ++i) {
        float head[3], damped[3], out[3]; const double ms = i*1000.0/30; const bool dive = ms >= 100 && ms < 600;
        ramp_up(ms, head);
        tfp_eye_damp_follow(&d, head, 5000+ms, 250, 350, .25f, damped);
        const int took = tfp_eye_catch_step(&k, head, damped, 5000+ms, 250, d.ms, d.limit, NULL, true, false, dive, out);
        if (took != TFP_EYE_CATCH_DAMPING) { for (int a = 0; a < 3; ++a) { d.eye[a] = out[a]; d.behind[a] = out[a]-head[a]; } d.caught = took == TFP_EYE_CATCH_ON; }
        if (dive && i > 3) held_on = held_on && took == TFP_EYE_CATCH_ON;
        if (took == TFP_EYE_CATCH_BACK && back < 0) back = i;
        memcpy(p[0], p[1], 12); memcpy(p[1], p[2], 12); memcpy(p[2], out, 12);
        if (i >= 2) { float sq = 0; for (int a = 0; a < 3; ++a) { const float v = p[2][a]-2*p[1][a]+p[0][a]; sq += v*v; } most = fmaxf(most, sqrtf(sq)); }
      }
      printf("THE CATCH held on through a dive: handed back %.0f ms after the dive, the step changes by %.4f m at most\n", back*1000.0/30-600, most);
      CHECK(held_on && back*1000.0/30 >= 600 && most < .06f);
    }
    /* THE CUT takes the frame: the catch lets the eye go to the damping's (the cut takes the step up whole) and does
     * not take the next frame as a snap of its own. Jumps looked for: it does not take the snap. The root alone (0.5 m
     * in one frame, the head still in the world): not taken; and where the catch has the eye, the eye stays where it
     * was in the world. */
    {
      TfpEyeCatch k; tfp_eye_catch_reset(&k); float out[3]; const float zero[3] = {0, 0, 0}, root0[3] = {0, 0, 0};
      for (int i = 0; i < 3; ++i) tfp_eye_catch_step(&k, zero, zero, 5000+i*33.3, 250, 350, .25f, root0, true, false, false, out);
      const float down[3] = {0, 0, -.4f};
      CHECK(tfp_eye_catch_step(&k, down, down, 5100, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_ON && !same(out, down));
      CHECK(tfp_eye_catch_step(&k, down, down, 5133.3, 250, 350, .25f, root0, true, true, false, out) == TFP_EYE_CATCH_DAMPING && same(out, down) && !k.on);
      CHECK(tfp_eye_catch_step(&k, down, down, 5166.6, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_DAMPING && same(out, down));
      tfp_eye_catch_reset(&k);
      for (int i = 0; i < 3; ++i) tfp_eye_catch_step(&k, zero, zero, 5000+i*33.3, 250, 350, .25f, root0, true, false, false, out);
      CHECK(tfp_eye_catch_step(&k, down, down, 5100, 250, 350, .25f, root0, false, false, false, out) == TFP_EYE_CATCH_DAMPING && same(out, down));
      /* the root alone */
      tfp_eye_catch_reset(&k);
      const float head0[3] = {0, 0, 1.5f}, moved_root[3] = {.5f, 0, 0}, head_against[3] = {-.5f, 0, 1.5f};
      for (int i = 0; i < 3; ++i) tfp_eye_catch_step(&k, head0, head0, 5000+i*33.3, 250, 350, .25f, root0, true, false, false, out);
      CHECK(tfp_eye_catch_step(&k, head_against, head_against, 5100, 250, 350, .25f, moved_root, true, false, false, out) == TFP_EYE_CATCH_DAMPING
            && same(out, head_against));
      tfp_eye_catch_reset(&k);
      const float lower[3] = {0, 0, 1.1f}, lower_against[3] = {-.5f, 0, 1.1f};
      for (int i = 0; i < 3; ++i) tfp_eye_catch_step(&k, head0, head0, 5000+i*33.3, 250, 350, .25f, root0, true, false, false, out);
      CHECK(tfp_eye_catch_step(&k, lower, lower, 5100, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_ON);
      float before[3]; memcpy(before, out, 12);
      CHECK(tfp_eye_catch_step(&k, lower_against, lower_against, 5133.3, 250, 350, .25f, moved_root, true, false, false, out) == TFP_EYE_CATCH_ON);
      const float world_before[3] = {before[0], before[1], before[2]}, world_now[3] = {out[0]+.5f, out[1], out[2]};
      CHECK(apart(world_before, world_now) < .15f); /* the catch's own step (0.10 m at its speed), not the root's 0.5 m on top */
      /* not a number, a pause, a clock that went back: the damping's, and the catch starts again */
      const float bad[3] = {NAN, 0, 0};
      CHECK(tfp_eye_catch_step(&k, bad, down, 5166, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_DAMPING && same(out, down) && !k.known);
      CHECK(tfp_eye_catch_step(&k, zero, zero, 5200, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_DAMPING && k.known);
      CHECK(tfp_eye_catch_step(&k, down, down, 5200+251, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_DAMPING && same(out, down));
      CHECK(tfp_eye_catch_step(&k, zero, zero, 5300, 250, 350, .25f, root0, true, false, false, out) == TFP_EYE_CATCH_DAMPING && same(out, zero));
    }
    /* ---- Round 55e. ---- */
    /* The trigger: a step that changes by 0.08 m (over round 55d's 0.06, under 0.10) is the damping's, to the bit; one
     * of 0.12 m is taken. */
    {
      float out[3]; const float zero[3] = {0, 0, 0};
      for (int t = 0; t < 2; ++t) {
        TfpEyeCatch k; tfp_eye_catch_reset(&k);
        for (int i = 0; i < 3; ++i) tfp_eye_catch_step(&k, zero, zero, 5000+i*33.3, 250, 350, .25f, zero, true, false, false, out);
        const float down[3] = {0, 0, t ? -.12f : -.08f};
        const int took = tfp_eye_catch_step(&k, down, down, 5100, 250, 350, .25f, zero, true, false, false, out);
        CHECK(t ? took == TFP_EYE_CATCH_ON : took == TFP_EYE_CATCH_DAMPING && same(out, down));
      }
    }
    /* THE FULL DAMPING: the same snap of the damping's step (the head going on from 2 to 7 m/s) through the Bodycam
     * damping (180 ms, 0.10 m), once with the damping's lag at its limit the frame before (the head already running at
     * 2 m/s for 300 ms) and once from a lag under it (the head still until then, 7 m/s at once): the first is the
     * damping's to the bit, the second is taken. */
    {
      for (int run = 0; run < 2; ++run) {
        TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d); bool bit = true, taken = false; float z = 0;
        for (int i = 0; i < 20; ++i) {
          const double ms = i*1000.0/30; float head[3] = {0, 0, 0}, damped[3], out[3];
          z += (float)(i < 10 ? (run ? 0 : 2) : 7)/30; head[2] = z;
          tfp_eye_damp_follow(&d, head, 5000+ms, 250, 180, TFP_EYE_DAMP_LAG_M, damped);
          const int took = tfp_eye_catch_step(&k, head, damped, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, out);
          if (took != TFP_EYE_CATCH_DAMPING) { taken = true; for (int a = 0; a < 3; ++a) { d.eye[a] = out[a]; d.behind[a] = out[a]-head[a]; } d.caught = took == TFP_EYE_CATCH_ON; }
          else bit = bit && same(out, damped);
        }
        CHECK(run ? taken : bit && !taken);
      }
    }
    /* The hand-back is never where the damping's step from the catch's place would be pulled along at its limit: at
     * every frame handed back the eye is within the limit of the head (the step of 0.4 m and the get-up's rigid snap,
     * Bodycam and Stable). */
    {
      bool within = true; int backs = 0;
      void (*hs[])(double, float *) = {step_up, rigid};
      for (int h = 0; h < 2; ++h) for (int st = 0; st < 2; ++st) {
        const float ms_c = st ? 350 : 180, lim = st ? .25f : TFP_EYE_DAMP_LAG_M;
        TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d);
        for (int i = 0; i < 60; ++i) {
          float head[3], damped[3], out[3]; const double ms = i*1000.0/30; hs[h](ms, head);
          tfp_eye_damp_follow(&d, head, 5000+ms, 250, ms_c, lim, damped);
          const int took = tfp_eye_catch_step(&k, head, damped, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, out);
          if (took != TFP_EYE_CATCH_DAMPING) { for (int a = 0; a < 3; ++a) { d.eye[a] = out[a]; d.behind[a] = out[a]-head[a]; } d.caught = took == TFP_EYE_CATCH_ON; }
          if (took == TFP_EYE_CATCH_BACK) { ++backs; within = within && apart(out, head) <= lim+1e-5f; }
        }
      }
      printf("THE CATCH handed back %d times, within the limit each time: %s\n", backs, within ? "yes" : "no");
      CHECK(within && backs >= 2);
    }
    /* The bound is on the eye's step in the world: a root that goes from rest to 1.5 m/s over three frames while the
     * head snaps 0.4 m against it (30 frames a second): the eye (root + the catch's point) changes its step by no more
     * than TFP_EYE_CATCH_STEP_M, or the root's own change where that is more; a root that starts at 6 m/s from one frame
     * to the next passes (the eye is not held back from the body's own launch), and nothing more than the bound comes
     * on top of it. Frames of 33, 90 and 45 ms: the same. (Every frame the catch has the eye; the damping's point here
     * is the head itself.) */
    {
      for (int run = 0; run < 3; ++run) {
        TfpEyeCatch k; tfp_eye_catch_reset(&k); float world[3][3] = {{0}}, roots[3][3] = {{0}}, most_beyond = 0; double ms = 0; bool taken = false;
        float rx = 0, rv = 0;
        for (int i = 0; i < 40; ++i) {
          const double dt = run == 2 ? (i % 3 == 0 ? 33.3 : i % 3 == 1 ? 90 : 45) : 1000.0/30; ms += dt;
          if (run == 1) rv = i >= 5 ? 6 : 0; else rv = i >= 5 ? fminf(1.5f, (float)(i-4)*.5f) : 0;
          rx += rv*(float)dt/1000;
          const float root[3] = {rx, 0, 0}, head[3] = {0, 0, i >= 5 ? 1.1f : 1.5f};
          float out[3];
          const int took = tfp_eye_catch_step(&k, head, head, 5000+ms, 250, 350, .25f, root, true, false, false, out);
          if (took != TFP_EYE_CATCH_DAMPING) taken = true;
          memcpy(world[0], world[1], 12); memcpy(world[1], world[2], 12); memcpy(roots[0], roots[1], 12); memcpy(roots[1], roots[2], 12);
          for (int a = 0; a < 3; ++a) { world[2][a] = root[a]+out[a]; roots[2][a] = root[a]; }
          if (i >= 6 && took == TFP_EYE_CATCH_ON) {
            float sq = 0, rq = 0; for (int a = 0; a < 3; ++a) { const float v = world[2][a]-2*world[1][a]+world[0][a], w = roots[2][a]-2*roots[1][a]+roots[0][a]; sq += v*v; rq += w*w; }
            most_beyond = fmaxf(most_beyond, sqrtf(sq)-fmaxf(TFP_EYE_CATCH_STEP_M, sqrtf(rq)));
          }
        }
        printf("THE CATCH over a root %s: the eye's step in the world changes by %.4f m more than the bound (or the root's own) at most\n",
               run == 0 ? "going to 1.5 m/s" : run == 1 ? "launched at 6 m/s" : "going to 1.5 m/s, frames of 33, 90 and 45 ms", most_beyond);
        CHECK(taken && most_beyond < 1e-4f);
      }
    }
    /* THE FLOAT GUARD (tfp_eye_catch_step_guarded): the head runs on in jerks for half a second (from rest to 12 m/s,
     * then still and 12 m/s by turns, 30 frames a second) through the Bodycam damping (180 ms, 0.10 m), with the damping
     * alone given as a point that keeps to the head (the guard's measure at its nearest). The guarded catch is the
     * unguarded one's, to the bit, until its least offset over 300 ms is TFP_EYE_CATCH_GUARD_M over that point's; then
     * its step may change by as much as that point's does in the frame, less 4 mm, never more (and otherwise never more
     * than TFP_EYE_CATCH_STEP_M), and its float is less than unguarded. Without the point given, it is
     * tfp_eye_catch_step to the bit. */
    {
      float floats[2] = {0, 0}; bool bounded = true, bit = true; int first_apart = -1, engaged = -1;
      float outs[2][40][3];
      for (int guarded = 0; guarded < 2; ++guarded) {
        TfpEyeCatch k; tfp_eye_catch_reset(&k); TfpEyeDamp d; tfp_eye_damp_reset(&d);
        float z = 0, shown[3][3] = {{0}}, heads[3][3] = {{0}}, offs[40] = {0};
        for (int i = 0; i < 40; ++i) {
          const double ms = i*1000.0/30; const float speed = i < 5 || i >= 20 ? 0 : i % 2 ? 12 : 0;
          z -= speed/30; const float head[3] = {0, 0, z};
          float damped[3], out[3], out_plain[3];
          tfp_eye_damp_follow(&d, head, 5000+ms, 250, 180, TFP_EYE_DAMP_LAG_M, damped);
          TfpEyeCatch before = k;
          const int took = guarded ? tfp_eye_catch_step_guarded(&k, head, damped, head, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, out)
                                   : tfp_eye_catch_step(&k, head, damped, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, out);
          if (!guarded) { (void)tfp_eye_catch_step_guarded(&before, head, damped, NULL, 5000+ms, 250, d.ms, d.limit, NULL, true, false, false, out_plain);
            bit = bit && same(out_plain, out) && before.on == k.on; if (took != TFP_EYE_CATCH_DAMPING && engaged < 0) engaged = i; }
          if (took != TFP_EYE_CATCH_DAMPING) { for (int a = 0; a < 3; ++a) { d.eye[a] = out[a]; d.behind[a] = out[a]-head[a]; } d.caught = took == TFP_EYE_CATCH_ON; }
          memcpy(outs[guarded][i], out, 12);
          if (guarded && first_apart < 0 && !same(outs[0][i], out)) first_apart = i;
          memcpy(shown[0], shown[1], 12); memcpy(shown[1], shown[2], 12); memcpy(shown[2], out, 12);
          memcpy(heads[0], heads[1], 12); memcpy(heads[1], heads[2], 12); memcpy(heads[2], head, 12);
          offs[i] = apart(out, head);
          if (i >= 2 && took != TFP_EYE_CATCH_DAMPING) {
            float sq = 0, hq = 0; for (int a = 0; a < 3; ++a) { const float v = shown[2][a]-2*shown[1][a]+shown[0][a], w = heads[2][a]-2*heads[1][a]+heads[0][a]; sq += v*v; hq += w*w; }
            /* 4 mm under, written out: TFP_EYE_CATCH_GUARD_UNDER_M at 0 kept every check (round 55e's review) */
            if (sqrtf(sq) > fmaxf(TFP_EYE_CATCH_STEP_M, guarded ? sqrtf(hq)-.004f : 0)+1e-4f) bounded = false;
          }
          if (i >= 9) { float least = 1e9f; for (int j = i-9; j <= i; ++j) least = fminf(least, offs[j]); floats[guarded] = fmaxf(floats[guarded], least); }
        }
      }
      printf("THE FLOAT GUARD, a head running on in jerks: taken at frame %d, the guard first moves the eye at frame %d; held off the head %.3f m unguarded, %.3f m guarded\n",
             engaged, first_apart, floats[0], floats[1]);
      CHECK(bit && bounded && engaged > 0 && first_apart > engaged && floats[1] < floats[0]);
    }
    /* THE KNEE: a gap over TFP_EYE_CATCH_KNEE_M lets the catch's speed change faster, in proportion, so a long snap
     * does not float the eye: a step of 1.2 m in one frame at 144 frames a second (the damping's point the head itself)
     * is within 5 cm of the head 257 ms after it (without the knee: 299 ms), and 0.8 m in 208 ms (236). */
    {
      static const float sizes[] = {.8f, 1.2f}; static const double by[] = {215, 265};
      for (int s = 0; s < 2; ++s) {
        TfpEyeCatch k; tfp_eye_catch_reset(&k); float out[3]; double ms = 5000, within = -1;
        for (int i = 0; i < 400 && within < 0; ++i) {
          const float head[3] = {0, 0, i >= 5 ? -sizes[s] : 0}; ms += 1000.0/144;
          tfp_eye_catch_step(&k, head, head, ms, 250, 0, 0, NULL, true, false, false, out);
          if (i > 5 && fabsf(out[2]-head[2]) < .05f) within = (i-5)*1000.0/144;
        }
        printf("THE KNEE: a step of %.1f m at 144 frames a second, within 5 cm of the head after %.0f ms\n", sizes[s], within);
        CHECK(within > 0 && within <= by[s]);
      }
    }
    /* A lag the catch carried over the damping's limit, let go (full aim, off foot): no faster than a lag at the limit
     * on 40 ms; a lag at or under the limit is let go exactly as before. */
    {
      TfpEyeDamp d; tfp_eye_damp_reset(&d); float behind[3];
      d.known = true; d.tick = 5000; d.limit = .10f; d.ms = 180; d.behind[2] = .40f; d.caught = true;
      float last = .40f; bool paced = true;
      for (int i = 1; i < 60 && last > 0; ++i) {
        const float lag = tfp_eye_damp_release(&d, 5000+i*1000.0/30, 250, behind);
        const float most = fmaxf(.10f*(1-expf(-(1000.0f/30)/TFP_EYE_DAMP_RELEASE_MS)), TFP_EYE_DAMP_LIMIT_M_S/30);
        if (last > .10f && last-lag > most+1e-5f) paced = false;
        last = lag;
      }
      CHECK(paced && last == 0);
      TfpEyeDamp a, b; tfp_eye_damp_reset(&a); a.known = true; a.tick = 5000; a.limit = .25f; a.behind[2] = .25f; a.caught = true; b = a; b.caught = false;
      float ba[3], bb[3];
      CHECK(tfp_eye_damp_release(&a, 5033, 250, ba) == tfp_eye_damp_release(&b, 5033, 250, bb) && same(ba, bb));
      /* Damping again inside that let-go (back on foot), the head still: the lag over the limit is the limit in force,
       * which comes down at TFP_EYE_DAMP_LIMIT_M_S, so the eye goes no faster than that or the damping's own pull
       * (round 55e as first built: the clamp took 0.23 m to 0.10 m in one frame). */
      TfpEyeDamp c; tfp_eye_damp_reset(&c); c.known = true; c.tick = 5000; c.limit = .10f; c.ms = 180; c.behind[2] = .40f; c.caught = true;
      for (int i = 1; i <= 3; ++i) (void)tfp_eye_damp_release(&c, 5000+i*1000.0/30, 250, behind);
      float was = sqrtf(c.behind[0]*c.behind[0]+c.behind[1]*c.behind[1]+c.behind[2]*c.behind[2]), out[3]; bool slow = was > .2f; int frames = 0;
      const float zero[3] = {0, 0, 0};
      for (int i = 4; i < 60 && was > .10f+1e-5f; ++i, ++frames) {
        const float lag = tfp_eye_damp_follow(&c, zero, 5000+i*1000.0/30, 250, 180, .10f, out);
        if (was-lag > fmaxf(TFP_EYE_DAMP_LIMIT_M_S/30, was*(1-expf(-(1000.0f/30)/180)))+1e-5f) slow = false;
        was = lag;
      }
      printf("damping again inside the let-go of a caught lag: down to the limit over %d frames at 30 a second\n", frames);
      CHECK(slow && frames >= 3 && was <= .10f+1e-5f);
    }
    /* The logged get-ups and the dive backwards (soak-67-68-follow.h) through the damping, the catch and the
     * continuity (the damping as logged until the catch has the eye): the log's 0.240 m (Stable) and 0.309 m (Bodycam) of step change come under 0.06 m, the dive's 0.199 m
     * (0.156 m beyond the root's own) under 0.06 m beyond the root's, and the eye's float (held over 300 ms) is no
     * larger than the damping's alone. */
    {
      const int n_stable = (int)(sizeof standup_stable_rows/sizeof *standup_stable_rows), n_bodycam = (int)(sizeof standup_bodycam_rows/sizeof *standup_bodycam_rows);
      const int n_dive = (int)(sizeof dive_back_stable_rows/sizeof *dive_back_stable_rows);
      float held_old, held_new;
      const float stable_old = scene(standup_stable_rows, n_stable, false, true, false, -1, -1, false, &held_old);
      const float stable_new = scene(standup_stable_rows, n_stable, true, true, false, -1, -1, false, &held_new);
      printf("the logged get-up (Stable): the step changes by %.3f m, with THE CATCH %.3f m; held off the head's eye %.3f -> %.3f m\n", stable_old, stable_new, held_old, held_new);
      CHECK(stable_old > .15f && stable_new < .06f && held_new <= held_old+1e-3f);
      const float bodycam_old = scene(standup_bodycam_rows, n_bodycam, false, false, false, -1, -1, false, &held_old);
      const float bodycam_new = scene(standup_bodycam_rows, n_bodycam, true, false, false, -1, -1, false, &held_new);
      printf("the logged get-up (Bodycam): the step changes by %.3f m, with THE CATCH %.3f m; held off the head's eye %.3f -> %.3f m\n", bodycam_old, bodycam_new, held_old, held_new);
      CHECK(bodycam_old > .25f && bodycam_new < .06f && held_new <= held_old+.03f);
      const float dive_old = scene(dive_back_stable_rows, n_dive, false, true, true, -1, -1, false, &held_old);
      const float dive_new = scene(dive_back_stable_rows, n_dive, true, true, true, -1, -1, false, &held_new);
      printf("the logged dive backwards (Stable): beyond the root's own the step changes by %.3f m, with THE CATCH %.3f m; held %.3f -> %.3f m\n", dive_old, dive_new, held_old, held_new);
      CHECK(dive_old > .12f && dive_new < .06f && held_new <= held_old+.03f);
    }
    /* Round 62, THE FULL DAMPING in a dive: the Bodycam soak's dive backwards (soak-74-dive-back.h, rows 2 to 24 told a
     * dive, as the log's "Held:" lines say) through the damping, the catch and the continuity. Without the dive told the
     * landing is the damping's at its limit (the log's 0.228 m of step change); told, THE CATCH takes it (under 0.10 m)
     * and the eye's float stays near the damping's (within 0.03 m). */
    {
      const int n = (int)(sizeof dive_back_bodycam_rows/sizeof *dive_back_bodycam_rows);
      float held_old, held_new;
      const float old = scene(dive_back_bodycam_rows, n, true, false, false, 2, n-1, false, &held_old);
      const float told = scene(dive_back_bodycam_rows, n, true, false, false, 2, n-1, true, &held_new);
      printf("the logged dive backwards (Bodycam): the step changes by %.3f m, with the dive told %.3f m; held %.3f -> %.3f m\n", old, told, held_old, held_new);
      CHECK(old > .20f && told < .10f && held_new <= held_old+.03f);
    }
    /* ... and made up, at 20, 30, 60 and 144 frames a second: told a dive, the landing's step change comes down where it
     * is over the trigger (and never grows); the eye's float (300 ms) is no more than 0.03 m over the damping's, it is
     * never more than 0.35 m from the head (the catch's step bound in the 0.5 m drop: 0.33 to 0.34 m for a frame or two
     * at 20 to 60 frames a second, where the damping holds 0.10 m) and is back on it (within 5 mm) by the end; at 144
     * frames a second nothing is over the trigger and every frame is as before, to the bit. Not told, every frame is
     * tfp_eye_catch_step's, to the bit. */
    {
      static const double rates[] = {20, 30, 60, 144};
      for (unsigned r = 0; r < 4; ++r) {
        float lag_old, left_old, lag_new, left_new, held_old, held_new; bool bits_old, bits_new;
        const float old = dive_landing(rates[r], false, &lag_old, &left_old, &held_old, &bits_old);
        const float told = dive_landing(rates[r], true, &lag_new, &left_new, &held_new, &bits_new);
        printf("  a made-up dive landing, %g frames a second: the step changes by %.4f m, told a dive %.4f m; farthest from the head %.3f -> %.3f m, "
               "float %.3f -> %.3f m, at the end %.4f m\n", rates[r], (double)old, (double)told, (double)lag_old, (double)lag_new, (double)held_old,
               (double)held_new, (double)left_new);
        CHECK(bits_old);
        CHECK(told <= old+1e-5f);
        if (old > TFP_EYE_CATCH_TRIGGER_M) CHECK(told < old-.03f);
        CHECK(held_new <= held_old+.03f);
        CHECK(lag_new <= .35f && left_new < .005f);
        if (rates[r] > 100) CHECK(bits_new);
      }
    }
    /* Round 62 check: THE CATCH in a dive never carries the eye past the stopped head (it took the damping's speed over
     * and its 60 m/s^2 bound kept the eye going: 0.32 m below the head for 7 frames at 60 frames a second, 0.54 m at
     * 10 m/s), and a root that snaps alone in a dive does not run the eye away (20 frames a second: 3.4 m). At 20, 30, 60
     * and 144 frames a second, steady and jittered, landings at 7.5 and 10 m/s and the snap: told a dive, the eye is
     * never more than 1.5 cm more past the head than main's (which is never past it) in any frame, and in no more frames;
     * in a landing it is never 0.5 m from the head (behind it, above, while the head drops: 0.45 m where 10 m/s at 20
     * frames a second drops 0.5 m in a frame); in the snap never further than main's farthest or 0.5 m (main itself runs
     * away by 2.1 m at 30 frames a second, a catch no dive let in: not changed); and it is back on the head at the end. */
    {
      static const double rates[] = {20, 30, 60, 144}, speeds[] = {7.5, 10};
      for (int kind = 0; kind < 3; ++kind) for (unsigned s = 0; s < (kind == 2 ? 1u : 2u); ++s) for (unsigned r = 0; r < 4; ++r) for (int j = 0; j < 2; ++j) {
        float lag_m, past_m, left_m, lag_t, past_t, left_t; int frames_m, frames_t;
        const float step_m = past_run(kind, speeds[s], rates[r], j, false, &lag_m, &past_m, &frames_m, &left_m);
        const float step_t = past_run(kind, speeds[s], rates[r], j, true, &lag_t, &past_t, &frames_t, &left_t);
        printf("  past the head, %s%s %g frames a second%s: step change %.3f -> %.3f m, farthest %.3f -> %.3f m, past %.3f -> %.3f m (%d -> %d frames), end %.4f m\n",
               kind == 2 ? "a snap alone" : kind == 1 ? "a drop at " : "a landing at ", kind == 2 ? "" : (speeds[s] > 8 ? "10 m/s," : "7.5 m/s,"), rates[r],
               j ? " jittered" : "", (double)step_m, (double)step_t, (double)lag_m, (double)lag_t, (double)past_m, (double)past_t, frames_m, frames_t, (double)left_t);
        CHECK(past_t <= past_m+.015f);
        CHECK(frames_t <= frames_m);
        if (kind == 2) CHECK(lag_t <= fmaxf(lag_m+.01f, .5f)); else CHECK(lag_t < .5f);
        CHECK(left_t < .01f);
      }
    }
    /* The dive told from the avatar's flags (src/action_select.h): posture 0x40 (byte 10, bits 5-6) with byte 13's bit 5. */
    {
      uint8_t f[24] = {0};
      CHECK(!tfp_action_flags_dive(f, 24));
      f[9] = 0x40; CHECK(!tfp_action_flags_dive(f, 24));
      f[12] = 0x20; CHECK(tfp_action_flags_dive(f, 24) && !tfp_action_flags_dive(f, 23) && !tfp_action_flags_dive(NULL, 24));
      f[9] = 0x20; CHECK(!tfp_action_flags_dive(f, 24));
    }
  }
  /* Round 61, THE ROOT ALONE: the damping low-passes the head against the root, so a root that jumps by itself under a
   * head that goes on (0.86 m down in one frame, soak 72-C 23:41:33.554) was the head jumping 0.86 m up against it: the
   * lag went from nothing to the 0.10 m limit in that frame, and the eye shown moved 0.10 m with the root, 0.13 m of
   * step change where the head had 0.07. Taken off the damping (its point moved with the root's jump), the eye goes on
   * with the head; a body moved whole (the head with the root) is the damping's as it was, to the bit. */
  {
    const float snap[3] = {-.0185f, .0696f, -.8618f}; float lag = 0, lag_before = 0, lag_whole = 0, lag_whole_before = 0;
    const float after = root_snap(true, false, snap, &lag), before = root_snap(false, false, snap, &lag_before);
    const float whole = root_snap(true, true, snap, &lag_whole), whole_before = root_snap(false, true, snap, &lag_whole_before);
    printf("  a root snapped 0.86 m alone under a dive: the eye's step change beyond the head's %.4f m (without the rule %.4f), lag %.4f m (%.4f); the body "
           "moved whole: %.4f (%.4f)\n", (double)after, (double)before, (double)lag, (double)lag_before, (double)whole, (double)whole_before);
    CHECK(before > .05f);                 /* the damping's snap, as the log shows it */
    CHECK(after < .005f);
    CHECK(lag < .005f);                   /* nothing held: the head never moved against where the root was going */
    CHECK(whole == whole_before && lag_whole == lag_whole_before);
  }
  /* Round 61 review: a stop is no root alone. A root that stops dead a frame before the head (which eases to a stop
   * over 4 frames) is off its course by its whole step and the head by less than half: taken for the root alone with
   * the old course kept, every later frame of the root standing was taken too, and the eye was held 0.10 m (Bodycam)
   * and 0.25 m (Stable) off the head for 3.6 s, where main keeps it within 0.037 m (30 fps, 6.5 m/s). A stop is off the course by at most
   * one of the course's steps; the root alone needs more than two (TFP_EYE_DAMP_ROOT_ALONE_COURSES). At 6.5 and 9 m/s,
   * 16.7, 33.3 and 50 ms a frame, both styles: never taken, the eye as main has it, to the bit. */
  {
    static const float times[] = {16.7f, 33.3f, 50}, speeds[] = {6.5f, 9};
    static const struct { float damp_ms, limit; const char *name; } styles[] = {{300, TFP_EYE_DAMP_LAG_M, "Bodycam"}, {150, .25f, "Stable"}};
    for (unsigned a = 0; a < 3; ++a) for (unsigned b = 0; b < 2; ++b) for (unsigned n = 0; n < 2; ++n) {
      int fired = 0, fired_main = 0;
      const float with = root_stop(true, times[a], speeds[b], styles[n].damp_ms, styles[n].limit, &fired);
      const float main_eye = root_stop(false, times[a], speeds[b], styles[n].damp_ms, styles[n].limit, &fired_main);
      printf("  the root stops dead under a head that eases to a stop, %g m/s, %g ms a frame, %s: the eye off the head at most %.4f m (main %.4f), "
             "taken for the root alone %d times\n", (double)speeds[b], (double)times[a], styles[n].name, (double)with, (double)main_eye, fired);
      CHECK(fired == 0);
      CHECK(with == main_eye);
    }
  }
  /* Round 61 check: a hard start is no root alone. A standing root has a course of 0, so a root that goes from
   * standing to a run in one frame while the head eases in is off its course by its whole step, more than two of the
   * course's steps (none) and the head under half as far: taken for the root alone, the damping's point was moved by
   * the step and the eye's worst step change, the frame after, grew (30 fps 9 m/s: 0.175 -> 0.283 m; 20 fps 9 m/s:
   * 0.10 -> 0.29). A body's own start changes its speed by no more than it runs; a snap goes faster than anything
   * runs (72-C: 0.865 m in 33.4 ms, 26 m/s): the root alone also needs its move off the course to be faster than
   * TFP_EYE_DAMP_ROOT_ALONE_SPEED. At 20, 30, 60 and 144 frames a second, 6.5 and 9 m/s, both styles: never taken,
   * the eye as main has it, to the bit. */
  {
    static const float times[] = {50, 33.3f, 16.7f, 6.94f}, speeds[] = {6.5f, 9};
    static const struct { float damp_ms, limit; const char *name; } styles[] = {{300, TFP_EYE_DAMP_LAG_M, "Bodycam"}, {150, .25f, "Stable"}};
    for (unsigned a = 0; a < 4; ++a) for (unsigned b = 0; b < 2; ++b) for (unsigned n = 0; n < 2; ++n) {
      int fired = 0, fired_main = 0;
      const float with = hard_start(true, times[a], speeds[b], styles[n].damp_ms, styles[n].limit, &fired);
      const float main_eye = hard_start(false, times[a], speeds[b], styles[n].damp_ms, styles[n].limit, &fired_main);
      printf("  a hard start, %g m/s, %g ms a frame, %s: the eye's step changed by at most %.4f m (main %.4f), "
             "taken for the root alone %d times\n", (double)speeds[b], (double)times[a], styles[n].name, (double)with, (double)main_eye, fired);
      CHECK(fired == 0);
      CHECK(with == main_eye);
    }
  }
#ifdef TFP_EYE_DAMP_ROOT_ALONE
  /* ... and after the root alone its course is measured again: a root snapped 0.86 m alone (as above) that then stops
   * dead two frames later is no second root alone, and nothing is asked in the frame after the snap. */
  {
    TfpRootAlone r; tfp_root_alone_reset(&r);
    const float v[3] = {-1.8f, 4.6f, -3.9f}, snap[3] = {-.0185f, .0696f, -.8618f}, dt = .0334f; int fired = 0, fired_at = -1;
    for (int i = 0; i < 30; ++i) {
      const int on = i < 12 ? i : 12; float root[3], head[3], shift[3];
      for (int k = 0; k < 3; ++k) { root[k] = v[k]*dt*(float)on+(i >= 10 ? snap[k] : 0); head[k] = v[k]*dt*(float)(i < 13 ? i : 13)+(k == 2 ? .35f : .1f); }
      if (tfp_root_alone_step(&r, root, head, 1000.0+i*33.4, 250, shift)) { ++fired; fired_at = i; }
      if (i == 10) CHECK(!r.coursed);  /* the snap's frame: its move is no course */
      if (i == 11) CHECK(r.coursed);   /* measured again over the frame after it */
    }
    CHECK(fired == 1 && fired_at == 10);
  }
#endif
  printf("camera damp: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
