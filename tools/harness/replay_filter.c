/* The continuity filter alone (src/camera_continuity.h) over frames read from "Trace:" lines: tools/harness/replay.py
 * builds and runs this, once against the header of the build that wrote the log and once against the present one.
 *
 *   replay_filter fit|run < rows
 *
 * A row: tick(ms) source detect quiet fresh  wanted x y z  root x y z  logged eye x y z  root axes (9, rows; "run" only)
 *        given  head x y z
 *        mask kind damped off_foot  damp x y z  stable rearm_only settle_arm   (round 24; -1: not known)
 *        view x y z   (round 49: the logged view direction; 0 0 0: the line does not say)
 *        quiet: full aim (the filter takes nothing up); fresh: 1 the filter starts from nothing in this row (the helper
 *        forgot it), 2 the log carries no correction in this row and the filter's was not known: it is let go before
 *        the row, and the rest of the state (the eye's speed, the root's course) is kept
 *        given: 1 the helper gives the filter the head in this row (round 19, THE CUT in src/camera_continuity.h):
 *        `head`, the point the head camera's eye is built on, in the world, before the eye damping (replay.py
 *        head_node). Read only against a header that has THE CUT (TFP_CONTINUITY_CUT_M); the filter of an older build
 *        is run as it was.
 * Out:   presented eye x y z  correction  taken(bits: 1 jump, 2 edge, 4 root, 8 restart, 16 cut, 32 settle)  root axes (9)  misfit(m)
 *        wanted eye x y z (the one the filter was given)
 *
 * Round 24: built against a tree that has src/camera_traversal.h (the present one) the helper's own decisions around
 * the filter are made again, as camera_helper.c makes them: jumps are not looked for in a head-camera frame of a
 * clamber while the root moves, nor where only a change into or out of a traversal mask opened the window
 * (rearm_only, which replay.py finds from the log); with a second argument "settle" (the helper's settle_on.txt; off
 * by default, as in the helper) the filter is told, in a native frame on mask 0, that THE SETTLE may hold the eye;
 * and the head camera's eye damping is run again where its rule
 * changed (not in a traversal), from the logged damping's own state up to the first frame that differs. A logged
 * build's header has none of it, and is run as it was.
 *
 * Round 49: the damping's frame (src/camera_damp.h tfp_damp_frame_step: level, turning with the root only as far as
 * the view turns the same way) is a test switch in the helper, off by default (damp_frame_on.txt), and so it is
 * here: without a further argument nothing of it is run. Built against a camera_damp.h that has it, further
 * arguments, any of:
 *   "dampframe"  the eye damping is run again in that frame. A run of damped rows is as logged while the frame is the
 *                root's own axes (a level root whose turns the view made with it); from the first row where it is not,
 *                the damping is run on from the state the log gives for the row before (for a run that begins with
 *                such a row: from that row's own logged lag, read in the new frame). What is low-passed is the head
 *                node the row gives (replay.py head_node: the wanted eye less the damping and the eye's place in front
 *                of the head). Where a swap holds or glides the eye the helper damped another point than that, the
 *                log does not say which, and the run is off the log by up to 0.1 m in either frame.
 *   "rootframe"  the damping is run again in exactly those rows, but in the root's own axes, as before round 49: what
 *                "dampframe" is compared with, row for row, run the same way
 *   "floor"      round 44's FLOOR (src/camera_clear.h tfp_clear_floor) is applied to the eye presented, as the helper
 *                does after the filter: in a head-camera row of a body on foot the eye is at least TFP_CAMERA_CLEAR_M
 *                in front of the head node along the level view. The helper also needs head visibility active and
 *                leaves out a kept leave's frames and a run that began far behind the head; the log says none of that,
 *                and here the floor is on in every such row. The presented eye in the output is the floored one.
 *
 * Round 55: a row ends with "dive" (1: the log's "Held:" line says dive=1 for the row's tick, or replay.py --dive
 * marks it; 0 not), and built against a camera_damp.h that has THE CATCH (TFP_EYE_CATCH) there is a further argument:
 *   "event"      THE CATCH (src/camera_damp.h tfp_eye_catch_step) as the helper runs it (src/camera_helper.c
 *                lock_catch_eye, from smooth_present): on what the damping presents in a row it ran in (the log's, or this
 *                run's from where the two part), on the head node the row gives against the root in the world's axes,
 *                not taken where jumps are looked for, handed back where THE CUT takes the frame (tfp_continuity_cuts),
 *                held on in a Stable row in a dive (where round 49 let the damping go); where it takes the eye, the
 *                damping is given its place and run on from there. stderr says how many rows it took.
 *
 * Round 62: built against a camera_damp.h that has TFP_EYE_CATCH_DIVE, "event" tells THE CATCH the rows in a dive (dive
 * 1, in either style; tfp_eye_catch_step_dived), as lock_catch_eye does: THE FULL DAMPING does not keep it off there.
 *
 * Round 61: built against a camera_damp.h that has THE ROOT ALONE (TFP_EYE_DAMP_ROOT_ALONE), the damping's rule is made
 * again as lock_damp_eye makes it: in a row the damping runs in where the root moved alone (tfp_root_alone_step, on the
 * point damped and the root in the world, with all its conditions: the 0.15 m, the courses and, since the round 61
 * check, the speed TFP_EYE_DAMP_ROOT_ALONE_SPEED), the damping's point is moved with it and the run parts from the log
 * there. With "event", stderr names each such row ("root alone tick T D m") and how many there were.
 *
 * The Trace lines of 0.6.0-feel.39 and before do not say how the root's axes stood. "fit" looks for them: in each
 * frame the turn of the axes from the frame before (any axis) with which this filter presents the eye the log
 * shows, the smallest such turn, or the turn of the frame before again (a root that goes on turning). Where nothing
 * is carried and nothing taken up every turn fits, and none is found: the axes stay as they were. "run" takes the
 * axes as given. A pause of more than 250 ms (the helper's frame gap) starts the filter again, as in the game. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camera_continuity.h"
#if defined(__has_include)
#if __has_include("camera_traversal.h") && __has_include("camera_damp.h")
#define RULES 1
#include "camera_damp.h"
#include "camera_traversal.h"
#endif
#if __has_include("camera_clear.h")
#define FLOOR 1
#include "camera_clear.h"
#endif
#endif

typedef struct Row { double tick; unsigned source; int detect, quiet, fresh, given; float wanted[3], root[3], logged[3], head[3];
                     int mask, kind, damped, off_foot, stable, rearm_only, settle_arm, dive; float damp[3], view[3]; } Row;
static const TfpContinuityTuning tuning = TFP_CONTINUITY_DEFAULT;

static float present(TfpContinuity *c, const Row *row, const float *basis, float *shown) {
  float relative[3] = {0}, out[3];
  for (int a = 0; a < 3; ++a) for (int k = 0; k < 3; ++k) relative[a] += (row->wanted[k]-row->root[k])*basis[a*3+k];
#ifdef TFP_CONTINUITY_CUT_M
  float head[3] = {0};
  for (int a = 0; a < 3; ++a) for (int k = 0; k < 3; ++k) head[a] += (row->head[k]-row->root[k])*basis[a*3+k];
  const float carried = tfp_continuity_step_cut(c, relative, row->wanted, basis, row->given ? head : NULL, row->source, row->detect != 0, row->quiet != 0,
                                                row->tick, 250, &tuning, out);
#else
  const float carried = tfp_continuity_step_in(c, relative, row->wanted, basis, row->source, row->detect != 0, row->quiet != 0, row->tick, 250, &tuning, out);
#endif
  for (int k = 0; k < 3; ++k) { shown[k] = row->root[k]; for (int a = 0; a < 3; ++a) shown[k] += out[a]*basis[a*3+k]; }
  return carried;
}
static void turned(const float *angle, const float *from, float *basis) {
  float turn[9];
  tfp_continuity_turned(angle, turn);
  for (int i = 0; i < 9; ++i) basis[i] = 0;
  for (int a = 0; a < 3; ++a) for (int b = 0; b < 3; ++b) for (int k = 0; k < 3; ++k) basis[a*3+k] += turn[a*3+b]*from[b*3+k];
}
/* How far the eye presented with the axes turned by `angle` is from the logged one; a little is added for the turn's
 * distance from `prior`, so that of the turns that fit equally the nearest is kept. */
static float misfit(const TfpContinuity *c, const Row *row, const float *from, const float *angle, const float *prior, float *apart) {
  TfpContinuity copy = *c; float basis[9], shown[3], d = 0, far = 0;
  turned(angle, from, basis);
  present(&copy, row, basis, shown);
  for (int k = 0; k < 3; ++k) { d += (shown[k]-row->logged[k])*(shown[k]-row->logged[k]); far += (angle[k]-prior[k])*(angle[k]-prior[k]); }
  if (apart) *apart = sqrtf(d);
  return sqrtf(d)+.002f*sqrtf(far);
}
static float search(const TfpContinuity *c, const Row *row, const float *from, const float *prior, float *angle) {
  float best = misfit(c, row, from, angle, prior, NULL);
  for (float size = .32f; size > .0004f; size /= 2) {
    bool better = true;
    for (int round = 0; better && round < 40; ++round) { better = false;
      for (int axis = 0; axis < 3; ++axis) for (int way = -1; way <= 1; way += 2) {
        float next[3] = {angle[0], angle[1], angle[2]}; next[axis] += way*size;
        const float value = misfit(c, row, from, next, prior, NULL);
        if (value < best-1e-6f) { best = value; memcpy(angle, next, sizeof next); better = true; }
      }
    }
  }
  return best;
}

/* The fit of one stretch of frames without a pause: a few courses of the axes are followed side by side (each frame
 * can fit more than one turn, and which was the right one shows frames later); the one that is nearest the log over
 * the whole stretch is kept. */
enum { BEAM = 6, STARTS = 27, CHILDREN = 3 };
typedef struct Course { TfpContinuity c; float basis[9], last[3], cost; float *axes; } Course;
typedef struct Child { float angle[3], value, apart; int parent; } Child;
static void fit_stretch(const TfpContinuity *begin, const Row *rows, int count, float *axes) {
  Course *beam = calloc(BEAM, sizeof *beam), *next = calloc(BEAM, sizeof *next); int alive = 1;
  for (int i = 0; i < BEAM; ++i) { beam[i].axes = calloc((size_t)count*9, sizeof(float)); next[i].axes = calloc((size_t)count*9, sizeof(float)); }
  beam[0].c = *begin; for (int i = 0; i < 9; ++i) beam[0].basis[i] = i%4 ? 0.0f : 1.0f;
  for (int n = 0; n < count; ++n) {
    Child children[BEAM*CHILDREN]; int made = 0;
    for (int e = 0; e < alive; ++e) {
      Child found[STARTS]; int have = 0; const float none[3] = {0, 0, 0};
      for (int s = 0; s < STARTS; ++s) {
        float angle[3] = {0, 0, 0}; const float *prior = none;
        if (s == 1) { memcpy(angle, beam[e].last, sizeof angle); prior = beam[e].last; }
        if (s >= 2) angle[2] = (s-14)*.05f;
        Child child; child.parent = e;
        search(&beam[e].c, &rows[n], beam[e].basis, prior, angle);
        memcpy(child.angle, angle, sizeof angle);
        child.value = beam[e].cost+misfit(&beam[e].c, &rows[n], beam[e].basis, angle, s == 1 ? beam[e].last : none, &child.apart);
        bool same = false;
        for (int k = 0; k < have && !same; ++k) { float d = 0; for (int i = 0; i < 3; ++i) d += (found[k].angle[i]-angle[i])*(found[k].angle[i]-angle[i]);
          if (d < .03f*.03f) { same = true; if (child.value < found[k].value) found[k] = child; } }
        if (!same) found[have++] = child;
      }
      for (int pick = 0; pick < CHILDREN && have > 0; ++pick) { int best = 0;
        for (int k = 1; k < have; ++k) if (found[k].value < found[best].value) best = k;
        children[made++] = found[best]; found[best] = found[--have]; }
    }
    int kept = 0;
    for (; kept < BEAM && made > 0; ++kept) { int best = 0;
      for (int k = 1; k < made; ++k) if (children[k].value < children[best].value) best = k;
      const Child child = children[best]; children[best] = children[--made];
      const Course *from = &beam[child.parent]; Course *to = &next[kept]; float shown[3], *const keep = to->axes;
      *to = *from; to->axes = keep; memcpy(to->axes, from->axes, (size_t)n*9*sizeof(float));
      turned(child.angle, from->basis, to->basis); memcpy(to->last, child.angle, sizeof to->last); to->cost = child.value;
      present(&to->c, &rows[n], to->basis, shown);
      memcpy(to->axes+(size_t)n*9, to->basis, sizeof to->basis);
    }
    Course *swap = beam; beam = next; next = swap; alive = kept;
  }
  memcpy(axes, beam[0].axes, (size_t)count*9*sizeof(float));
  for (int i = 0; i < BEAM; ++i) { free(beam[i].axes); free(next[i].axes); }
  free(beam); free(next);
}

static bool settle_on; /* an argument "settle": the helper's settle_on.txt */
static bool damp_frame, root_frame, floor_on; /* round 49, the arguments "dampframe", "rootframe" and "floor" */
static unsigned long alone_rows; /* round 61: how many rows THE ROOT ALONE took (stderr, with "event") */
static bool event; static unsigned long catches; /* round 55, the argument "event"; how many rows THE CATCH took (stderr) */
/* The level view direction of a row, of unit length; false: the line does not say, or it is straight up or down. */
static bool level_view(const Row *row, float *h) {
  const float length = sqrtf(row->view[0]*row->view[0]+row->view[1]*row->view[1]);
  if (!(length >= 1e-4f)) return false;
  h[0] = row->view[0]/length; h[1] = row->view[1]/length;
  return true;
}
#ifdef RULES
/* The helper's decisions around the filter (camera_helper.c smooth_detect, lock_damp_eye, smooth_present), made again. */
typedef struct Rules { TfpRootMotion root; TfpTraversalWatch climb; TfpEyeDamp damp; bool diverged, synced; float bodycam_ms; int settled_arm;
#ifdef TFP_DAMP_FRAME
  TfpDampFrame frame;
#endif
#ifdef TFP_EYE_CATCH
  TfpEyeCatch catch; TfpEyeDamp alone; /* round 55e: the damping had the catch never had the eye (the float guard) */
#endif
#ifdef TFP_EYE_DAMP_ROOT_ALONE
  TfpRootAlone root_alone; /* round 61: THE ROOT ALONE in the damping (lock_damp_eye) */
#endif
} Rules;
static void frame_reset(Rules *r) {
#ifdef TFP_DAMP_FRAME
  tfp_damp_frame_reset(&r->frame);
#else
  (void)r;
#endif
}
static void follow_reset(Rules *r) {
#ifdef TFP_EYE_CATCH
  tfp_eye_catch_reset(&r->catch); tfp_eye_damp_reset(&r->alone);
#else
  (void)r;
#endif
}
static void rules_stretch(Rules *r) { memset(&r->root, 0, sizeof r->root); memset(&r->climb, 0, sizeof r->climb); tfp_eye_damp_reset(&r->damp); frame_reset(r); follow_reset(r); r->diverged = r->synced = false;
#ifdef TFP_EYE_DAMP_ROOT_ALONE
  tfp_root_alone_reset(&r->root_alone);
#endif
}
static void to_root(const float *v, const float *basis, float *out) { for (int a = 0; a < 3; ++a) { out[a] = 0; for (int k = 0; k < 3; ++k) out[a] += v[k]*basis[a*3+k]; } }
static void to_world(const float *v, const float *basis, float *out) { for (int k = 0; k < 3; ++k) { out[k] = 0; for (int a = 0; a < 3; ++a) out[k] += v[a]*basis[a*3+k]; } }
static void rules_apply(Rules *r, TfpContinuity *c, Row *row, const float *basis) {
#ifdef TFP_EYE_CATCH
  bool catching = false, c_forced = false; float c_ms = 0, c_lag = 0, c_raw[3], c_offset[3], c_frame[9], c_rel[3];
#endif
  const bool known = row->mask >= 0; const uint32_t mask = known ? (uint32_t)row->mask : 0u;
  /* the eye damping: in a head-camera frame other than the native view's (the helper's head-camera branch) */
  const bool climbing = known && tfp_traversal_recent(&r->climb, mask, row->tick, 250);
  if (row->damped >= 0 && row->source == 1 && row->kind != 6) {
    float raw[3], raw_rel[3], behind[3], offset[3], frame[9];
    for (int k = 0; k < 3; ++k) { raw[k] = row->wanted[k]-row->damp[k]; offset[k] = raw[k]-row->root[k]; }
    /* Round 49: the frame the damping works in (lock_damp_eye); `own`: it is the root's axes, as the log's was. */
    bool own = true; memcpy(frame, basis, sizeof frame);
#ifdef TFP_DAMP_FRAME
    if (damp_frame || root_frame) {
      if (!r->damp.known) tfp_damp_frame_reset(&r->frame);
      own = tfp_damp_frame_step(&r->frame, basis, row->view, row->tick, 250, frame);
      if (root_frame) memcpy(frame, basis, sizeof frame);
    }
#endif
    /* What is low-passed is the head node against the root, not the eye built on it (0.18 m along the level view and
     * 0.04 m up, which the helper does not filter): in axes that turn or tilt under a still view the two differ, by
     * 0.075 m in the frame the root's tilt went in soak 60. The eye stands in only where the row has no head. */
    if (row->given && (damp_frame || root_frame || event)) for (int k = 0; k < 3; ++k) offset[k] = row->head[k]-row->root[k];
    to_root(offset, frame, raw_rel); to_root(row->damp, frame, behind);
    const bool on_foot = row->kind == 4 && !row->off_foot && !row->quiet, ruled = tfp_traversal_damps(on_foot, climbing);
    const float ms = row->stable == 1 ? TFP_STABLE_EYE_DAMP_MS : r->bodycam_ms, lag = row->stable == 1 ? TFP_STABLE_EYE_LAG_M : TFP_EYE_DAMP_LAG_M;
    /* Round 55, "event": a Stable row in a dive (the log's dive=1, or replay.py --dive) is damped and the catch runs
     * there, held (round 49 let the damping go, on 40 ms: the log's rows are that, so the run parts from the log). */
    const bool forced = event && on_foot && ruled && row->stable == 1 && row->dive == 1;
    if (forced) r->diverged = true;
    /* Round 61, THE ROOT ALONE (src/camera_damp.h tfp_root_alone_step), as lock_damp_eye asks it: on the point damped, in
     * the world, against the root; where the root moved alone in a row the damping runs in, the damping's point is moved
     * with it and the run parts from the log there. */
    bool root_alone = false; float alone_shift[3] = {0, 0, 0};
#ifdef TFP_EYE_DAMP_ROOT_ALONE
    {
      float node[3];
      for (int k = 0; k < 3; ++k) node[k] = row->root[k]+offset[k];
      if (!r->damp.known) tfp_root_alone_reset(&r->root_alone);
      float shift[3];
      if (tfp_root_alone_step(&r->root_alone, row->root, node, row->tick, 250, shift) && ruled && ms > 0 && r->damp.known && !r->damp.releasing) {
        root_alone = true; to_root(shift, frame, alone_shift); r->diverged = true; ++alone_rows;
        if (event) fprintf(stderr, "root alone tick %.3f %.4f m\n", row->tick, (double)sqrtf(shift[0]*shift[0]+shift[1]*shift[1]+shift[2]*shift[2]));
      }
    }
#endif
    /* as logged: the state is the logged one. A run's first row is, whatever its frame: nothing came before it. */
    if (!r->diverged && ruled == on_foot && (own || !r->synced)) {
      if (row->damped == 1) {
        if (r->synced && r->damp.known && !r->damp.releasing && row->stable == 0 && row->tick > r->damp.tick) { /* Bodycam: the time constant from the log */
          float move = 0, way = 0;
          for (int a = 0; a < 3; ++a) { const float there = raw_rel[a]+behind[a]-r->damp.eye[a], to = raw_rel[a]-r->damp.eye[a]; move += there*to; way += to*to; }
          const float k = way > 1e-6f ? move/way : -1, size = sqrtf(behind[0]*behind[0]+behind[1]*behind[1]+behind[2]*behind[2]);
          if (k > .01f && k < .99f && size < lag-1e-4f) r->bodycam_ms = (float)(-(row->tick-r->damp.tick)/log(1-k));
        }
        r->damp.known = true; r->damp.releasing = false; r->damp.tick = row->tick; r->damp.limit = lag; r->damp.ms = ms;
        for (int a = 0; a < 3; ++a) { r->damp.eye[a] = raw_rel[a]+behind[a]; r->damp.behind[a] = behind[a]; }
      } else if (behind[0] != 0 || behind[1] != 0 || behind[2] != 0) {
        r->damp.known = true; r->damp.releasing = true; r->damp.tick = row->tick;
        for (int a = 0; a < 3; ++a) r->damp.behind[a] = behind[a];
      } else tfp_eye_damp_reset(&r->damp);
      r->synced = true;
      if (!own) r->diverged = true; /* from here the log's lag is in other axes than this run's */
    } else {
      r->diverged = true;
      float lagged[3] = {0, 0, 0}, out[3];
      if (ruled && ms > 0) {
#ifdef TFP_EYE_DAMP_ROOT_ALONE
        if (root_alone) tfp_eye_damp_reseat(&r->damp, alone_shift);
#endif
        tfp_eye_damp_follow(&r->damp, raw_rel, row->tick, 250, ms, lag, out); for (int a = 0; a < 3; ++a) lagged[a] = out[a]-raw_rel[a]; }
      else tfp_eye_damp_let_go(&r->damp, row->tick, 250, ruled, lagged);
      float added[3]; to_world(lagged, frame, added);
      for (int k = 0; k < 3; ++k) row->wanted[k] = raw[k]+added[k];
    }
#ifdef TFP_EYE_CATCH
    if (event && ruled && ms > 0 && (row->damped == 1 || r->diverged || forced)) {
      catching = true; c_forced = forced; c_ms = ms; c_lag = lag;
      memcpy(c_raw, raw, sizeof c_raw); memcpy(c_rel, raw_rel, sizeof c_rel); memcpy(c_offset, offset, sizeof c_offset); memcpy(c_frame, frame, sizeof c_frame);
    } else tfp_eye_catch_reset(&r->catch);
#endif
  } else { tfp_eye_damp_reset(&r->damp); frame_reset(r); r->diverged = r->synced = false;
#ifdef TFP_EYE_CATCH
    tfp_eye_catch_reset(&r->catch);
#endif
  }
  /* jumps looked for */
  const bool moving = tfp_root_motion_step(&r->root, row->root, row->tick, 250);
  bool detect = row->detect != 0;
  const bool in_run = c->run && row->tick >= c->run_started && row->tick-c->run_started <= TFP_CONTINUITY_RUN_MS;
  if (detect && row->rearm_only == 1 && !in_run) detect = false;
  if (known) detect = tfp_traversal_detect(detect, row->source == 1, mask, moving);
  row->detect = detect;
#ifdef TFP_EYE_CATCH
  /* Round 55, "event": THE CATCH (src/camera_damp.h tfp_eye_catch_step) on what the damping presents in this row (the
   * log's, or the run's from where they part), as the helper runs it (smooth_present, after it knows whether jumps are
   * looked for): in a row the damping ran in, on the head node against the root in the world's axes, not taken where
   * jumps are looked for (the continuity takes those up). Where it takes the eye, the damping is given its place and
   * run on from there (from here the run is no longer the log's). */
  if (catching) {
    float head[3], damped[3], out[3];
    for (int k = 0; k < 3; ++k) { head[k] = c_offset[k]; damped[k] = c_offset[k]+(row->wanted[k]-c_raw[k]); }
    /* THE CUT, asked as present() will ask it */
    float wanted_rel[3] = {0}, head_rel[3] = {0};
    for (int a = 0; a < 3; ++a) for (int k = 0; k < 3; ++k) { wanted_rel[a] += (row->wanted[k]-row->root[k])*basis[a*3+k]; head_rel[a] += (row->head[k]-row->root[k])*basis[a*3+k]; }
    const bool cut = row->given && tfp_continuity_cuts(c, wanted_rel, row->wanted, basis, head_rel, row->source, detect, row->quiet != 0, row->tick, 250);
    /* round 55e: the damping had the catch never had the eye (the helper's lock_eye_alone), for THE FLOAT GUARD */
    float alone[3];
#ifdef TFP_EYE_CATCH_GUARD_M
    if (!r->catch.on) { r->alone = r->damp; memcpy(alone, damped, sizeof alone); }
    else {
      float run[3], lagged[3], added[3];
      tfp_eye_damp_follow(&r->alone, c_rel, row->tick, 250, c_ms, c_lag, run);
      for (int a = 0; a < 3; ++a) lagged[a] = run[a]-c_rel[a];
      to_world(lagged, c_frame, added);
      for (int k = 0; k < 3; ++k) alone[k] = head[k]+added[k];
    }
#ifdef TFP_EYE_CATCH_DIVE /* round 62: a dive (the row's dive=1) in either style: THE FULL DAMPING does not keep the catch off its landing */
    const int took = tfp_eye_catch_step_dived(&r->catch, head, damped, alone, row->tick, 250, r->damp.known ? r->damp.ms : c_ms,
                                              r->damp.known ? r->damp.limit : c_lag, row->root, !detect && !c->active, cut, c_forced, row->dive == 1, out);
#else
    const int took = tfp_eye_catch_step_guarded(&r->catch, head, damped, alone, row->tick, 250, r->damp.known ? r->damp.ms : c_ms,
                                                r->damp.known ? r->damp.limit : c_lag, row->root, !detect && !c->active, cut, c_forced, out);
#endif
#else
    memcpy(alone, damped, sizeof alone);
    const int took = tfp_eye_catch_step(&r->catch, head, damped, row->tick, 250, r->damp.known ? r->damp.ms : c_ms, r->damp.known ? r->damp.limit : c_lag,
                                        row->root, !detect && !c->active, cut, c_forced, out);
#endif
    (void)alone; /* round 55e: not while the continuity carries a correction (`may`) */
    if (took != TFP_EYE_CATCH_DAMPING) {
      float held[3], node[3];
      for (int k = 0; k < 3; ++k) row->wanted[k] = c_raw[k]+(out[k]-head[k]);
      to_root(out, c_frame, held); to_root(head, c_frame, node);
      r->damp.known = true; r->damp.releasing = false; r->damp.tick = row->tick; r->damp.ms = c_ms; r->damp.caught = took == TFP_EYE_CATCH_ON;
      if (!(r->damp.limit > 0)) r->damp.limit = c_lag;
      for (int a = 0; a < 3; ++a) { r->damp.eye[a] = held[a]; r->damp.behind[a] = held[a]-node[a]; }
      r->diverged = true; ++catches;
    }
  }
#endif
#ifdef TFP_CONTINUITY_SETTLE_MS
  c->settle_ok = settle_on && known && mask == 0 && row->source == 2 && !row->quiet && ((row->settle_arm >= 0 && row->settle_arm != r->settled_arm) || c->settling);
#endif
}
#endif

int main(int argc, char **argv) {
  const bool fit = argc > 1 && !strcmp(argv[1], "fit");
  for (int i = 2; i < argc; ++i) {
    if (!strcmp(argv[i], "settle")) settle_on = true;
    if (!strcmp(argv[i], "dampframe")) damp_frame = true;
    if (!strcmp(argv[i], "rootframe")) root_frame = true;
    if (!strcmp(argv[i], "floor")) floor_on = true;
    if (!strcmp(argv[i], "event")) event = true;
  }
  int count = 0, room = 1024; Row *rows = malloc((size_t)room*sizeof *rows); float *axes = malloc((size_t)room*9*sizeof *axes);
  for (;;) {
    Row row;
    if (scanf("%lf %u %d %d %d %f %f %f %f %f %f %f %f %f", &row.tick, &row.source, &row.detect, &row.quiet, &row.fresh, row.wanted, row.wanted+1,
              row.wanted+2, row.root, row.root+1, row.root+2, row.logged, row.logged+1, row.logged+2) != 14) break;
    if (count == room) { room *= 2; rows = realloc(rows, (size_t)room*sizeof *rows); axes = realloc(axes, (size_t)room*9*sizeof *axes); }
    for (int i = 0; i < 9; ++i) if (scanf("%f", &axes[count*9+i]) != 1) return 1;
    if (scanf("%d %f %f %f", &row.given, row.head, row.head+1, row.head+2) != 4) return 1;
    if (scanf("%d %d %d %d %f %f %f %d %d %d", &row.mask, &row.kind, &row.damped, &row.off_foot, row.damp, row.damp+1, row.damp+2, &row.stable,
              &row.rearm_only, &row.settle_arm) != 10) return 1;
    if (scanf("%f %f %f %d", row.view, row.view+1, row.view+2, &row.dive) != 4) return 1;
    rows[count++] = row;
  }
  TfpContinuity c; memset(&c, 0, sizeof c);
#ifdef RULES
  Rules rules; memset(&rules, 0, sizeof rules); rules.bodycam_ms = 150; rules.settled_arm = -1;
#endif
  for (int from = 0; from < count;) {
    int to = from+1;
    while (to < count && rows[to].tick-rows[to-1].tick <= 250 && rows[to].fresh != 1) ++to;
    if (rows[from].fresh == 1) memset(&c, 0, sizeof c);
#ifdef RULES
    rules_stretch(&rules);
#endif
    if (fit) fit_stretch(&c, rows+from, to-from, axes+from*9);
    for (int n = from; n < to; ++n) {
      const uint64_t jumps = c.jumps, edges = c.edges, reseats = c.reseats, restarts = c.restarts; float shown[3], apart = 0;
#ifdef TFP_CONTINUITY_CUT_M
      const uint64_t cuts = c.cuts;
#else
      const uint64_t cuts = 0;
#endif
#ifdef TFP_CONTINUITY_SETTLE_MS
      const uint64_t settles = c.settles;
#endif
      if (rows[n].fresh == 2) { c.active = false; c.run = 0; }
      Row given = rows[n];
#ifdef RULES
      if (!fit) rules_apply(&rules, &c, &given, axes+n*9);
#endif
      const float carried = present(&c, &given, axes+n*9, shown);
#ifdef FLOOR
      float level[2]; /* round 44's FLOOR, after the filter as in the helper: the filter's own state is not touched */
      if (floor_on && !fit && given.source == 1 && given.kind == 4 && given.given && !given.off_foot && !given.quiet && level_view(&given, level))
        (void)tfp_clear_floor(shown, given.head, level, TFP_CAMERA_CLEAR_M);
#endif
#if defined(RULES) && defined(TFP_CONTINUITY_SETTLE_MS)
      if (c.settles != settles) rules.settled_arm = rows[n].settle_arm; /* one settle for one arm, as the helper */
#endif
      for (int k = 0; k < 3; ++k) apart += (shown[k]-rows[n].logged[k])*(shown[k]-rows[n].logged[k]);
      printf("%.4f %.4f %.4f %.4f %u", (double)shown[0], (double)shown[1], (double)shown[2], (double)carried,
             (c.jumps != jumps ? 1u : 0u) | (c.edges != edges ? 2u : 0u) | (c.reseats != reseats ? 4u : 0u) | (c.restarts != restarts ? 8u : 0u)
#ifdef TFP_CONTINUITY_CUT_M
             | (c.cuts != cuts ? 16u : 0u)
#endif
#ifdef TFP_CONTINUITY_SETTLE_MS
             | (c.settles != settles || c.settling ? 32u : 0u)
#endif
             );
      (void)cuts;
      for (int i = 0; i < 9; ++i) printf(" %.6f", (double)axes[n*9+i]);
      printf(" %.4f %.5f %.5f %.5f\n", (double)sqrtf(apart), (double)given.wanted[0], (double)given.wanted[1], (double)given.wanted[2]);
    }
    from = to;
  }
  free(rows); free(axes);
  if (event) fprintf(stderr, "catch rows %lu\nroot alone rows %lu\n", catches, alone_rows);
  return 0;
}
