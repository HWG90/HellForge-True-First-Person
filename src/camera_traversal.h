/* Round 24 (beyond retail; the camera helper uses it only while the camera lock holds a frame): what the continuity
 * and the eye damping are told during a clamber or a vault. The arithmetic only: no engine reads here, so
 * tools/harness/replay_filter.c can make the same decisions over a log.
 *
 * A clamber or a vault runs under an action mask with bit 0x20: 0x20 a low vault (the native view is held through
 * it), 0x22 a high clamber with the gun stowed (the head camera shows it; src/wire_action.h). Seen in the user's log
 * of 2026-11-24 on 0.6.0-feel.51 (three high clambers, 20:27:42, 20:27:50, 20:28:13, all in Stable):
 *  - the window in which jumps are looked for (camera_helper.c smooth_detect, SMOOTH_EVENT_MS) was opened again by
 *    every change of mask (0 -> 0x22 -> 0x20), and it looks at head-camera frames too. The head's own crouch against
 *    a root that rises 1.8 m in 0.3 s is a step change of 0.1 m a frame against the root: four frames were taken
 *    up as jumps, the run's speed (the head going up with the root) was handed to the ease-out, and the eye went on
 *    rising 0.5 to 0.6 m past where the head stopped (0.646 m carried), then sank back over 0.3 s;
 *  - the Stable eye damping (350 ms, 0.25 m) lagged the same way and held the eye at its limit above the head.
 * So under such a mask:
 *  - a head-camera frame with the body root moving is not looked at for jumps: the head is the body's own motion
 *    there (no held eye, no re-seated rig; the swap's held eye that made the head camera be looked at is mask 2);
 *  - a change of mask into, out of or within the traversal masks does not open the window again (a change of
 *    weapon, of the request, of the camera, and the binder's events still do; the native view held through a low
 *    vault keeps its window from the hold's own event, and the rig's re-seats there are still taken up);
 *  - a run of jumps that ends in such a head-camera frame hands no speed to the curve (camera_continuity.h, THE
 *    CLIMB; not in the native view held through a vault, where that made the shown eye stop short);
 *  - the head camera's eye is not damped: a lag carried is let go on 40 ms (as at full aim), nothing new is damped;
 *    and not for TFP_TRAVERSAL_AFTER_MS after the mask has left the bit either: the clamber at 20:28:13 ends with
 *    the body standing up on mask 2 (the gun being drawn), the head 0.4 m up against the root in 450 ms, and Stable's
 *    damping held the eye 0.25 m below it, still 0.22 m once the root had stopped. */
#ifndef TFP_CAMERA_TRAVERSAL_H
#define TFP_CAMERA_TRAVERSAL_H
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <string.h>

#define TFP_TRAVERSAL_BIT 0x20u          /* the action mask's bit for a clamber or a vault */
#define TFP_TRAVERSAL_ROOT_M_S .5f       /* the body root moving at this or more (m/s, in the world) */
#define TFP_TRAVERSAL_ROOT_LINGER_MS 300.0 /* ... counts as moving for this long after (a stand-up after the climb) */
#define TFP_TRAVERSAL_AFTER_MS 600.0     /* the eye damping stays off this long after the mask left the bit (the stand-up) */

static inline bool tfp_traversal(uint32_t mask) { return (mask & TFP_TRAVERSAL_BIT) != 0; }

/* Does a change of the control mask from `was` to `now` open the window in which jumps are looked for? */
static inline bool tfp_traversal_mask_rearms(uint32_t was, uint32_t now) { return was != now && !tfp_traversal(was) && !tfp_traversal(now); }

/* The body root's motion: moving while it goes TFP_TRAVERSAL_ROOT_M_S or more, and for TFP_TRAVERSAL_ROOT_LINGER_MS
 * after. A pause longer than `max_gap_ms` starts it again (not moving). */
typedef struct TfpRootMotion { bool known; float root[3]; double tick, until; } TfpRootMotion;
static inline bool tfp_root_motion_step(TfpRootMotion *m, const float *root, double tick, uint32_t max_gap_ms) {
  if (!isfinite(root[0]) || !isfinite(root[1]) || !isfinite(root[2]) || !isfinite(tick)) { m->known = false; return false; }
  if (m->known && tick > m->tick && tick-m->tick <= max_gap_ms) {
    const float d[3] = {root[0]-m->root[0], root[1]-m->root[1], root[2]-m->root[2]};
    const float speed = sqrtf(d[0]*d[0]+d[1]*d[1]+d[2]*d[2])*1000/(float)(tick-m->tick);
    if (speed >= TFP_TRAVERSAL_ROOT_M_S) m->until = tick+TFP_TRAVERSAL_ROOT_LINGER_MS;
  } else if (!m->known || tick < m->tick || tick-m->tick > max_gap_ms) m->until = 0;
  m->known = true; m->tick = tick;
  for (unsigned i = 0; i < 3; ++i) m->root[i] = root[i];
  return tick < m->until;
}

/* Jumps looked for in this frame: `detect` as the window says, less a head-camera frame under a traversal mask while
 * the body root moves. */
static inline bool tfp_traversal_detect(bool detect, bool head_source, uint32_t mask, bool root_moving) {
  return detect && !(head_source && tfp_traversal(mask) && root_moving);
}

/* A traversal now or within TFP_TRAVERSAL_AFTER_MS: true while it is. A pause longer than `max_gap_ms` forgets it. */
typedef struct TfpTraversalWatch { bool known; double tick, until; } TfpTraversalWatch;
static inline bool tfp_traversal_recent(TfpTraversalWatch *w, uint32_t mask, double tick, uint32_t max_gap_ms) {
  if (!isfinite(tick)) { w->known = false; return tfp_traversal(mask); }
  if (!w->known || tick < w->tick || tick-w->tick > max_gap_ms) w->until = 0;
  if (tfp_traversal(mask)) w->until = tick+TFP_TRAVERSAL_AFTER_MS;
  w->known = true; w->tick = tick;
  return tick < w->until;
}
/* The head camera's eye damping runs in this frame: on foot as the helper says, and no traversal now or of late
 * (`climbing`: tfp_traversal_recent). */
static inline bool tfp_traversal_damps(bool on_foot, bool climbing) { return on_foot && !climbing; }

#define TFP_VAULT_RECOVERY_MS 340.0
#define TFP_VAULT_MIN_DURATION_MS 120.0
#define TFP_VAULT_MIN_RISE_M .20f
#define TFP_VAULT_HORIZONTAL_ERROR_M_S .30f
#define TFP_VAULT_EYE_ACCEL_M_S2 55.0f
#define TFP_VAULT_EYE_SPEED_M_S 6.0f
#define TFP_VAULT_ROOT_DESCENT_M_S 4.0f
#define TFP_VAULT_LANDING_DROP_M .15f
#define TFP_VAULT_LANDING_DROP_M_S 4.5f
#define TFP_VAULT_LANDING_AFTER_MS 200.0
#define TFP_VAULT_LANDING_ALIGN_MS 60.0
#define TFP_VAULT_LANDING_OFFSET_MS 220.0
#define TFP_VAULT_LANDING_OFFSET_M .034f

typedef struct TfpVaultRecovery {
  bool known, stepped, rising_vault, had_vault, landing_recovery;
  uint32_t mask;
  double tick, began, last_vault, aligned_since, landed;
  float low_z, root[3], eye[3], root_step[2], eye_vertical_speed;
  float landing_offset[2];
} TfpVaultRecovery;

/* A hard landing changes the root's horizontal course one frame before the rig eye follows it. After sustained
 * agreement, blend a small amount of that next step into the shown eye. Once the initial impact passes, gentle
 * recovery steps can use the same reduced jump correction as a stand-up from a low vault. */
static inline void tfp_vault_landing_step(TfpVaultRecovery *v, bool vault, const float *root, const float *eye,
                                         double tick, float dt, float vertical_speed) {
  const float dx = eye[0]-v->eye[0], dy = eye[1]-v->eye[1];
  const float err_x = dx-v->root_step[0], err_y = dy-v->root_step[1];
  const float tolerance = TFP_VAULT_HORIZONTAL_ERROR_M_S*dt;
  const bool aligned = v->stepped && err_x*err_x+err_y*err_y <= tolerance*tolerance;
  if (!aligned) v->aligned_since = 0;
  else if (!v->aligned_since) v->aligned_since = tick;

  const float descent = v->root[2]-root[2];
  const float impact = fmaxf(TFP_VAULT_LANDING_DROP_M, TFP_VAULT_LANDING_DROP_M_S*dt);
  if (!vault && v->had_vault && !v->landed && tick-v->last_vault <= TFP_VAULT_LANDING_AFTER_MS &&
      aligned && tick-v->aligned_since >= TFP_VAULT_LANDING_ALIGN_MS && descent >= impact) v->landed = tick;
  if (v->landed && (!aligned || descent <= -impact)) {
    v->landed = 0;
    v->had_vault = false;
  }

  const double age = tick-v->landed;
  v->landing_recovery = !vault && v->landed && age >= 45.0 && age <= TFP_VAULT_RECOVERY_MS &&
      descent <= 2.0f*dt && fabsf(vertical_speed) <= 2.2f &&
      fabsf(vertical_speed-v->eye_vertical_speed) <= TFP_VAULT_EYE_ACCEL_M_S2*dt;

  if (!vault && v->landed && age < TFP_VAULT_LANDING_OFFSET_MS) {
    const float rise = (float)fmin(1.0, fmax(0.0, (age-55.0)/55.0));
    const float blend = .20f+.24f*rise;
    const float taper = (float)fmin(1.0, (TFP_VAULT_LANDING_OFFSET_MS-age)/70.0);
    const float x = blend*(root[0]-v->root[0]-dx), y = blend*(root[1]-v->root[1]-dy);
    const float share = taper*fminf(1.0f, TFP_VAULT_LANDING_OFFSET_M/fmaxf(.001f, sqrtf(x*x+y*y)));
    v->landing_offset[0] = x*share;
    v->landing_offset[1] = y*share;
  } else {
    const float x = v->landing_offset[0], y = v->landing_offset[1];
    const float share = fmaxf(0.0f, 1.0f-.60f*dt/fmaxf(.001f, sqrtf(x*x+y*y)));
    v->landing_offset[0] *= share;
    v->landing_offset[1] *= share;
  }
}

/* Add the landing's bounded horizontal adjustment in world space after the continuity filter. Return the total
 * correction so a frame that moved only here is forwarded and logged too. */
static inline float tfp_vault_landing_present(const TfpVaultRecovery *v, const float *wanted, float *shown, float carried) {
  if (v->landing_offset[0] == 0 && v->landing_offset[1] == 0) return carried;
  shown[0] += v->landing_offset[0];
  shown[1] += v->landing_offset[1];
  const float x = shown[0]-wanted[0], y = shown[1]-wanted[1], z = shown[2]-wanted[2];
  return sqrtf(x*x+y*y+z*z);
}

/* In a native low vault, the rig's horizontal step closely follows the body's preceding step. A mild vertical
 * stand-up already on that course needs less correction. End this classification for the rest of the vault on a
 * break in that relationship, a hard vertical change, or a fall. The caller leaves the ordinary jump detector on. */
static inline bool tfp_vault_recovery_step(TfpVaultRecovery *v, bool native_hip, uint32_t mask,
                                         const float *root, const float *eye, double tick, uint32_t max_gap_ms) {
  if (!native_hip || (mask != 0 && mask != TFP_TRAVERSAL_BIT) || !isfinite(tick) ||
      !isfinite(root[0]) || !isfinite(root[1]) || !isfinite(root[2]) ||
      !isfinite(eye[0]) || !isfinite(eye[1]) || !isfinite(eye[2])) {
    memset(v, 0, sizeof *v);
    return false;
  }

  const double elapsed = tick-v->tick;
  const bool adjacent = v->known && elapsed >= 4.0 && elapsed <= 90.0 && elapsed <= max_gap_ms;
  const float dt = (float)(elapsed/1000.0);
  const bool vault = mask == TFP_TRAVERSAL_BIT;
  if (!adjacent) {
    memset(v, 0, sizeof *v);
  }
  if (vault) {
    if (!adjacent || v->mask != TFP_TRAVERSAL_BIT) {
      v->began = adjacent ? v->tick : tick;
      v->low_z = adjacent ? fminf(root[2], v->root[2]) : root[2];
    }
    v->had_vault = true;
    v->landed = 0;
    v->last_vault = tick;
    v->low_z = fminf(v->low_z, root[2]);
    v->rising_vault = tick-v->began >= TFP_VAULT_MIN_DURATION_MS && root[2]-v->low_z >= TFP_VAULT_MIN_RISE_M;
  }

  if (adjacent) {
    const float vertical_speed = (eye[2]-v->eye[2])/dt;
    if (v->had_vault || v->landing_offset[0] || v->landing_offset[1]) {
      tfp_vault_landing_step(v, vault, root, eye, tick, dt, vertical_speed);
      if (!vault && tick-v->last_vault > TFP_VAULT_LANDING_AFTER_MS &&
          (!v->landed || tick-v->landed > TFP_VAULT_RECOVERY_MS)) v->had_vault = false;
    }
    if (!vault && v->rising_vault) {
      const float dx = eye[0]-v->eye[0], dy = eye[1]-v->eye[1];
      const float err_x = dx-v->root_step[0], err_y = dy-v->root_step[1];
      const float tolerance = TFP_VAULT_HORIZONTAL_ERROR_M_S*dt;
      const float travel = TFP_VAULT_EYE_SPEED_M_S*dt, dz = eye[2]-v->eye[2];
      v->rising_vault = v->stepped && tick-v->last_vault <= TFP_VAULT_RECOVERY_MS &&
          root[2]-v->root[2] >= -TFP_VAULT_ROOT_DESCENT_M_S*dt &&
          err_x*err_x+err_y*err_y <= tolerance*tolerance && dx*dx+dy*dy+dz*dz <= travel*travel &&
          fabsf(vertical_speed-v->eye_vertical_speed) <= TFP_VAULT_EYE_ACCEL_M_S2*dt;
    }
    v->root_step[0] = root[0]-v->root[0];
    v->root_step[1] = root[1]-v->root[1];
    v->eye_vertical_speed = vertical_speed;
    v->stepped = true;
  }
  v->known = true;
  v->tick = tick;
  v->mask = mask;
  for (unsigned i = 0; i < 3; ++i) { v->root[i] = root[i]; v->eye[i] = eye[i]; }
  return !vault && (v->rising_vault || v->landing_recovery);
}
#endif
