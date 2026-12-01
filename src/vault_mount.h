#ifndef TFP_VAULT_MOUNT_H
#define TFP_VAULT_MOUNT_H
#include <math.h>
#include "camera_helper.h"

/* A vault can reset the rig before the camera receives a fresh target.
 * Use the rig eye to detect that first draw, then follow the camera's
 * correction while the native target catches up. */
typedef struct TfpVaultMount {
  uint64_t sequence;
  double tick, released, began;
  uint32_t mask;
  float shown_from_rig[3], receiver_from_rig[3], target_from_rig[3], target_baseline[3];
} TfpVaultMount;

static inline bool tfp_vault_mount_step(TfpVaultMount *state, const TfpCameraDrawSample *camera,
                                       const float eye[3], const float receiver[3], float offset[3]) {
  if (camera->age_ms > 20 || !isfinite(camera->tick_ms) || camera->tick_ms <= 0) {
    *state = (TfpVaultMount){0};
    return false;
  }
  if (camera->sequence <= state->sequence || camera->tick_ms <= state->tick || camera->tick_ms - state->tick > 80)
    *state = (TfpVaultMount){0};
  float shown[3], native[3], target[3], edge = 0, travel = 0;
  for (unsigned i = 0; i < 3; ++i) {
    shown[i] = camera->shown[i] - eye[i];
    target[i] = camera->wanted[i] - eye[i];
    native[i] = receiver[i] - eye[i];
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
    for (unsigned i = 0; i < 3; ++i) state->target_baseline[i] = state->target_from_rig[i];
  }
  state->sequence = camera->sequence;
  state->tick = tick;
  state->mask = camera->mask;
  for (unsigned i = 0; i < 3; ++i) {
    state->shown_from_rig[i] = shown[i];
    state->receiver_from_rig[i] = native[i];
    state->target_from_rig[i] = target[i];
  }
  if (!state->began) return false;
  const float t = fminf(1, (float)((tick - state->began) / 90));
  const float left = 1 - t*t*(3 - 2*t);
  float size = 0;
  for (unsigned i = 0; i < 3; ++i) {
    offset[i] = (camera->shown[i] - camera->wanted[i]) + left * (target[i] - state->target_baseline[i]);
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
