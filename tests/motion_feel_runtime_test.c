/* Round 60 review: the landing dip through the real motion runtime (src/motion_runtime.c), so through its weapon jump
 * guard (soften: GUARD_SPEED 1 m/s, GUARD_SECONDS .12, never under 2 mm a frame). The independent check found the
 * dip's first frames over the guard at 60 fps and above (blended away and counted in `softened`). Here, at 30, 60, 144
 * and 240 fps, at 100 and 200 %, falls of 1 to 30 m:
 *   - a dip is never softened, and does reach the weapon (it is not blended away);
 *   - a real jump of the weapon as large as the hardest dip (4 cm in one frame, no dip) still is;
 *   - the landing dip slider moved to 0 in the middle of a dip (on its way down, at its deepest, on its way back) is
 *     no jump either.
 * The host is the least the runtime needs: no action placements, an identity basis, the body falling straight down. */
#include "motion_runtime.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static const double G = 9.81, GROUND = 10;
static TfpMotionRuntimeLease lease = {false, false, false, true, true, true, 1, 2};
static double clock_now, body_z, dip_strength, jump_dz;
static double lowest_dz;
static TfpMotionRuntimeModifier drawn;

static bool h_clock(void *u, double *s) { (void)u; *s = clock_now; return true; }
static TfpMotionRuntimeGot h_result(void *u, TfpMotionRuntimeControllerResult *out) { (void)u; out->pose_offset = out->running = true; return TFP_MOTION_GOT_VALUE; }
static TfpMotionRuntimeGot h_enabled(void *u) { (void)u; return TFP_MOTION_GOT_VALUE; }
static TfpMotionRuntimeGot h_get(void *u, TfpActionPlacement *out) { (void)u; memset(out, 0, sizeof *out); return TFP_MOTION_GOT_NIL; }
static bool h_set(void *u, const TfpActionPlacement *v, const char **why) { (void)u; (void)v; (void)why; return true; }
static bool h_pose(void *u, const TfpMotionRuntimeLease *l, const TfpMotionRuntimeModifier *v, const char **why) {
  (void)u; (void)l; (void)why;
  drawn = *v;
  if (v->axis[TFP_MOTION_DZ] < lowest_dz) lowest_dz = v->axis[TFP_MOTION_DZ];
  return true;
}
static bool h_ads(void *u, const TfpMotionRuntimeLease *l, const TfpActionPlacement *a, const char **why) { (void)u; (void)l; (void)a; (void)why; return true; }
static bool h_snapshot(void *u, bool *active, bool *shoulder) { (void)u; *active = false; *shoulder = false; return true; }
static bool h_options(void *u, TfpMotionOptions *out) {
  (void)u;
  memset(out, 0, sizeof *out);
  out->enabled = TFP_MOTION_TRUE;
  out->scale = (TfpMotionNumber){TFP_MOTION_NUMBER, 1};
  out->feel[TFP_MOTION_IDLE_SWAY] = (TfpMotionNumber){TFP_MOTION_NUMBER, 1};
  out->feel[TFP_MOTION_CANT] = (TfpMotionNumber){TFP_MOTION_NUMBER, 1};
  out->feel[TFP_MOTION_LANDING_DIP] = (TfpMotionNumber){TFP_MOTION_NUMBER, dip_strength};
  return true;
}
static bool h_sample(void *u, const TfpMotionRuntimeLease *l, TfpLocomotionSample *out, const char **why) {
  (void)u; (void)l; (void)why;
  memset(out, 0, sizeof *out);
  out->player.body = 1;
  out->x = 3; out->y = 4; out->z = body_z;
  for (int i = 0; i < 16; i++) out->camera_basis[i] = out->parent_basis[i] = i % 5 == 0;
  return true;
}
/* The mod's own conversion; `jump_dz` on top of it is a real jump of the weapon that is no dip. */
static bool h_to_parent(void *u, const TfpLocomotionValue *value, const double camera[16], const double parent[16], TfpLocomotionParent *out,
                        const char **error) {
  (void)u;
  if (!tfp_locomotion_to_parent(value, camera, parent, out, error)) return false;
  out->dz = out->dz + jump_dz;
  return true;
}

static TfpMotionRuntimeHost host;

typedef struct Run { unsigned long long softened; double lowest; int frames; unsigned long long landings; double fall, depth, deepest_dip; } Run;
/* At `fps`: standing 0.5 s on a ledge `height` m up, a free fall, 3 s on the ground. jump_at >= 0: at that many s after
 * touching down the weapon jumps by 4 cm in one frame and stays there (no dip). slider_at > 0: that many s after
 * touching down the landing dip slider goes to 0. */
static Run run(int fps, double strength, double height, double jump_at, double slider_at) {
  TfpMotionRuntime rt;
  const char *error = NULL;
  dip_strength = strength; jump_dz = 0; lowest_dz = 0; clock_now = 100; body_z = GROUND + height;
  CHECK(tfp_motion_runtime_init(&rt, &host, NULL, &error));
  const double dt = 1.0 / fps, fall_time = sqrt(2 * height / G);
  int frames = (int)(fps * (.5 + fall_time + 3));
  double deepest_dip = 0;
  for (int i = 0; i < frames; i++) {
    clock_now += dt;
    double t = (i + 1) * dt, s = t - .5;
    body_z = s <= 0 ? GROUND + height : s >= fall_time ? GROUND : GROUND + height - .5 * G * s * s;
    double after = s - fall_time;
    if (jump_at >= 0 && after >= jump_at) jump_dz = -.04;
    if (slider_at > 0 && after >= slider_at) dip_strength = 0;
    const char *reason = NULL;
    CHECK(tfp_motion_runtime_update(&rt, &reason) == TFP_MOTION_RUNTIME_TRUE);
    if (rt.state.has_feel && rt.state.feel_dip < deepest_dip) deepest_dip = rt.state.feel_dip; /* round 66: the log's dip= */
  }
  TfpMotionRuntimeState st;
  tfp_motion_runtime_result(&rt, &st);
  CHECK(st.phase == TFP_MOTION_PHASE_ACTIVE);
  return (Run){(unsigned long long)st.softened, lowest_dz, frames, (unsigned long long)st.landings, st.landing_speed, st.landing_depth, deepest_dip};
}

int main(void) {
  host = (TfpMotionRuntimeHost){
    .user = NULL, .clock = h_clock, .controller_lease = &lease, .alignment_lease = &lease, .placement_weapon_key = NULL,
    .controller_result = h_result, .controller_is_enabled = h_enabled, .controller_get_placement = h_get, .controller_set_placement = h_set,
    .set_pose_motion = h_pose, .set_ads_placement = h_ads, .player_snapshot = h_snapshot, .options = h_options, .sample = h_sample,
    .to_parent = h_to_parent};
  const int rates[4] = {30, 60, 144, 240};
  const double heights[5] = {1, 2, 4, 10, 30};
  for (int k = 0; k < 4; k++) {
    unsigned long long softened = 0; double shallowest = 0, deepest = 0;
    for (double strength = 1; strength <= 2; strength += 1)
      for (int h = 0; h < 5; h++) {
        Run r = run(rates[k], strength, heights[h], -1, -1);
        softened += r.softened;
        if (r.lowest > shallowest || (strength == 1 && h == 0)) shallowest = r.lowest;
        if (r.lowest < deepest) deepest = r.lowest;
        CHECK(r.softened == 0);
        CHECK(r.lowest < -.005);   /* the dip reached the weapon: it was not blended away */
        /* round 66: the state the log reads: one landing, its fall speed and kick depth, the dip as it was applied */
        CHECK(r.landings == 1 && r.fall > TFP_LANDING_MIN_SPEED && r.depth > 0 && r.depth <= TFP_LANDING_DIP_CAP_M + 1e-12);
        CHECK(r.deepest_dip < -.005 && r.deepest_dip >= -TFP_LANDING_DIP_CAP_M - 1e-12);
      }
    /* the same fall without a dip, and the weapon jumping by the hardest dip's depth in one frame: softened */
    Run jump = run(rates[k], 0, 2, .2, -1);
    /* the slider to 0 in the middle of the hardest dip: on its way down, at its deepest, on its way back */
    unsigned long long slid = 0;
    const double moments[3] = {.06, .18, .35};
    for (int j = 0; j < 3; j++) slid += run(rates[k], 2, 30, -1, moments[j]).softened;
    printf("weapon dip at %d fps: softened %llu in 10 landings (%.1f to %.1f cm), %llu with the slider moved; a 4 cm jump softened %llu\n",
           rates[k], softened, -shallowest * 100, -deepest * 100, slid, jump.softened);
    CHECK(jump.softened >= 1);
    CHECK(slid == 0);
  }
  if (failed) { printf("motion feel runtime: %d of %d checks failed\n", failed, checks); return 1; }
  printf("motion feel runtime: %d checks passed (the weapon's dip through soften(), a real jump still softened)\n", checks);
  return 0;
}
