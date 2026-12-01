#ifndef TFP_VAULT_MOUNT_H
#define TFP_VAULT_MOUNT_H
#include <math.h>
#include "arm_graft.h"
#include "camera_helper.h"

/* The game can evaluate the camera unit again after the setter. Use
 * the camera in the render graph to detect when it separates from
 * the native rig, then follow its correction while the target settles. */
typedef struct TfpVaultMount {
  uint64_t sequence;
  double tick, released, began;
  uint32_t mask;
  float shown_from_rig[3], receiver_from_rig[3], target_baseline[3];
} TfpVaultMount;

typedef struct TfpVaultTurn {
  uint64_t tick, released, began;
  uint32_t mask;
  TfpGraftMatrix previous, correction;
} TfpVaultTurn;

static inline bool tfp_vault_turn_interested(TfpVaultTurn *state, uint64_t tick, uint32_t mask) {
  if (state->tick && (!tick || tick < state->tick || tick - state->tick > 80 || (mask != 0 && mask != 0x20)))
    *state = (TfpVaultTurn){0};
  if (!tick) return false;
  if (mask == 0x20 || (mask == 0 && (state->mask == 0x20 ||
      (state->began ? tick - state->began < 120 : state->released && tick - state->released <= 70))))
    return true;
  if (state->tick) *state = (TfpVaultTurn){0};
  return false;
}

/* The sprint pose can be released during render preparation, before the
 * forwarded camera sample sees the action end. Use the current controller
 * mask and the evaluated root relative to the rig eye. Decay the local
 * rotation about the root's own pivot so the game's translation still runs. */
static inline bool tfp_vault_turn_step(TfpVaultTurn *state, uint64_t tick, uint32_t mask,
                                       const TfpGraftMatrix *root, const TfpGraftMatrix *eye, TfpGraftMatrix *out) {
  if (!tfp_vault_turn_interested(state, tick, mask)) return false;

  TfpGraftMatrix pose = tfp_graft_relative(root, eye);
  pose.values[12] = pose.values[13] = pose.values[14] = 0;
  if (mask == 0x20) state->released = state->began = 0;
  else if (state->mask == 0x20) state->released = tick;
  if (!state->began && state->released && tick - state->released <= 70) {
    TfpGraftMatrix correction = tfp_graft_relative(&state->previous, &pose);
    const float cosine = (correction.values[0] + correction.values[5] + correction.values[10] - 1) / 2;
    if (cosine <= .9781476f && cosine >= .7071068f) { /* a sudden turn between 12 and 45 degrees */
      state->began = tick;
      state->correction = correction;
    }
  }
  state->tick = tick, state->mask = mask, state->previous = pose;
  if (!state->began || tick - state->began >= 120) return false;

  const TfpGraftLocal identity = {.basis = {1, 0, 0, 0, 1, 0, 0, 0, 1}};
  const float t = (float)(tick - state->began) / 120;
  TfpGraftLocal rotation;
  if (!tfp_graft_mix(&identity, &state->correction, 1 - t*t*(3 - 2*t), &rotation)) return false;
  *out = tfp_graft_local_matrix(&rotation);
  return true;
}

static inline bool tfp_vault_mount_step(TfpVaultMount *state, const TfpCameraDrawSample *camera,
                                       const float drawn_eye[3], const float rig_eye[3], const float receiver[3], float offset[3]) {
  if (camera->age_ms > 20 || !isfinite(camera->tick_ms) || camera->tick_ms <= 0) {
    *state = (TfpVaultMount){0};
    return false;
  }
  if (camera->sequence <= state->sequence || camera->tick_ms <= state->tick || camera->tick_ms - state->tick > 80)
    *state = (TfpVaultMount){0};
  float shown[3], native[3], target[3], edge = 0, travel = 0;
  for (unsigned i = 0; i < 3; ++i) {
    shown[i] = drawn_eye[i] - rig_eye[i];
    target[i] = camera->wanted[i] - rig_eye[i];
    native[i] = receiver[i] - rig_eye[i];
    if (!isfinite(shown[i]) || !isfinite(target[i]) || !isfinite(native[i])) {
      *state = (TfpVaultMount){0};
      return false;
    }
    const float jump = shown[i] - state->shown_from_rig[i], moved = native[i] - state->receiver_from_rig[i];
    edge += jump * jump;
    travel += moved * moved;
  }
  const double tick = camera->tick_ms;
  if (camera->mask != 0) state->released = 0;
  else if (state->mask == 0x20) state->released = tick;
  if (!state->began && state->released && tick - state->released <= 70 && edge >= .060f*.060f && travel <= .035f*.035f) {
    state->began = tick;
    for (unsigned i = 0; i < 3; ++i) state->target_baseline[i] = state->shown_from_rig[i];
  }
  state->sequence = camera->sequence;
  state->tick = tick;
  state->mask = camera->mask;
  for (unsigned i = 0; i < 3; ++i) {
    state->shown_from_rig[i] = shown[i];
    state->receiver_from_rig[i] = native[i];
  }
  if (!state->began) return false;
  const float t = fminf(1, (float)((tick - state->began) / 90));
  const float left = 1 - t*t*(3 - 2*t);
  float size = 0;
  for (unsigned i = 0; i < 3; ++i) {
    offset[i] = (drawn_eye[i] - camera->wanted[i]) + left * (target[i] - state->target_baseline[i]);
    size += offset[i] * offset[i];
  }
  if (!isfinite(size) || size > .25f*.25f || tick - state->began > 800) {
    state->began = state->released = 0;
    return false;
  }
  if (size < .0002f*.0002f && t == 1) state->began = state->released = 0;
  return size >= .0002f*.0002f;
}
#endif
