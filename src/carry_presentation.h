#ifndef TFP_CARRY_PRESENTATION_H
#define TFP_CARRY_PRESENTATION_H

#include "camera_math.h"
#include "skin_patch.h"

enum { TFP_CARRY_RELEASE_MS = 167, TFP_CARRY_FRAME_GAP_MS = 80 };
typedef struct TfpCarryBinding {
  uint64_t scene, rig, weapon;
} TfpCarryBinding;

typedef enum TfpCarryMode {
  TFP_CARRY_NATIVE,
  TFP_CARRY_STANDING,
  TFP_CARRY_RELOAD
} TfpCarryMode;

typedef struct TfpCarryPresentation {
  TfpCarryBinding binding;
  TfpHandoffRotation ease;
  TfpQ shown;
  double at;
  TfpCarryMode mode;
} TfpCarryPresentation;

/* Corrections are relative to the view. Reload starts with the last shown
 * correction and times only its release. The current frame's native weapon
 * and arm animation still supplies every pose in the palette. */
static inline bool tfp_carry_presentation_step(TfpCarryPresentation *p, TfpCarryBinding binding, double now,
                                               TfpCarryMode mode, TfpQ correction, TfpQ *shown) {
  const TfpQ identity = tfp_q_identity();
  *shown = identity;
  if ((mode != TFP_CARRY_STANDING && mode != TFP_CARRY_RELOAD) ||
      !binding.scene || !binding.rig || !binding.weapon || !isfinite(now) || now < 0 ||
      (mode == TFP_CARRY_STANDING &&
       (!tfp_q_valid(correction) || tfp_degrees_between(identity, tfp_q_normalised(correction)) > 2.51f))) {
    *p = (TfpCarryPresentation){0};
    return false;
  }
  if (p->mode == TFP_CARRY_NATIVE || p->binding.scene != binding.scene || p->binding.rig != binding.rig ||
      p->binding.weapon != binding.weapon || now < p->at || now - p->at > TFP_CARRY_FRAME_GAP_MS) {
    *p = (TfpCarryPresentation){.binding = binding, .shown = identity};
  }
  if (p->mode != mode) tfp_handoff_rotation_begin(&p->ease, p->shown, now, TFP_CARRY_RELEASE_MS);
  const TfpQ target = mode == TFP_CARRY_STANDING ? tfp_q_normalised(correction) : identity;
  tfp_handoff_rotation_apply(&p->ease, target, now, TFP_CARRY_FRAME_GAP_MS, shown, 6);
  p->shown = *shown;
  p->at = now;
  p->mode = mode;
  return fabsf(shown->x) + fabsf(shown->y) + fabsf(shown->z) > 1e-7f;
}

/* Turn the assembly around its current placement origin, using the view's axes. */
static inline bool tfp_carry_presentation_transform(TfpQ correction, const TfpGraftMatrix *view,
                                                    const TfpGraftMatrix *placement, TfpGraftMatrix *out) {
  TfpQ orientation;
  if (!tfp_q_valid(correction) || !tfp_graft_rigid(view) || !tfp_graft_rigid(placement) ||
      !tfp_matrix_q(view->values, &orientation)) return false;
  const TfpQ world = tfp_q_mul(tfp_q_mul(orientation, tfp_q_normalised(correction)), tfp_q_inv(orientation));
  const float q[4] = {world.x, world.y, world.z, world.w};
  tfp_graft_axes(q, out);
  for (unsigned j = 0; j < 3; ++j) {
    double offset = placement->values[12 + j];
    for (unsigned k = 0; k < 3; ++k) offset -= (double)out->values[4*k + j] * placement->values[12 + k];
    out->values[12 + j] = (float)offset;
  }
  return tfp_graft_rigid(out);
}

typedef struct TfpCarryPalette {
  const uint8_t *source;
  const uint8_t *moves; /* NULL where the whole palette belongs to the assembly. */
  uint32_t graph, nodes;
} TfpCarryPalette;

/* The caller supplies the complete list of owned render graphs and fresh
 * draw copies. Dirty-node skin messages cannot stand in for full palettes.
 * The copies are private scratch until this function returns successfully. */
static inline size_t tfp_carry_copy_palettes(const TfpCarryPalette *palettes, const uint32_t *graphs, unsigned count,
                                            const TfpGraftMatrix *transform, uint8_t *scratch, size_t capacity) {
  if (!palettes || !graphs || !count || !scratch || !tfp_graft_rigid(transform)) return 0;
  size_t bytes = 0;
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryPalette *p = &palettes[i];
    if (!p->source || p->graph != graphs[i] || !p->nodes || p->nodes > TFP_SKIN_MAX_NODES) return 0;
    for (unsigned j = 0; j < i; ++j) if (graphs[i] == graphs[j]) return 0;
    const size_t size = (size_t)p->nodes * TFP_SKIN_MATRIX;
    if (size > capacity - bytes) return 0;
    bytes += size;
  }
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryPalette *p = &palettes[i];
    const uintptr_t src = (uintptr_t)p->source, dst = (uintptr_t)scratch;
    const size_t size = (size_t)p->nodes * TFP_SKIN_MATRIX;
    if (src <= dst ? dst - src < size : src - dst < bytes) return 0;
    if (p->moves) {
      const uintptr_t mask = (uintptr_t)p->moves;
      if (mask <= dst ? dst - mask < p->nodes : mask - dst < bytes) return 0;
    }
  }
  uint8_t *out = scratch;
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryPalette *p = &palettes[i];
    for (uint32_t n = 0; n < p->nodes; ++n, out += TFP_SKIN_MATRIX) {
      const uint8_t *packed = p->source + (size_t)n * TFP_SKIN_MATRIX;
      if (p->moves && !p->moves[n]) {
        memcpy(out, packed, TFP_SKIN_MATRIX);
        continue;
      }
      TfpGraftMatrix native = {.values = {[15] = 1}};
      for (unsigned r = 0; r < 3; ++r)
        for (unsigned c = 0; c < 4; ++c) memcpy(&native.values[4*c+r], packed + 4*(4*r+c), 4);
      const TfpGraftMatrix posed = tfp_graft_product(&native, transform);
      for (unsigned r = 0; r < 3; ++r)
        for (unsigned c = 0; c < 4; ++c) {
          const float value = posed.values[4*c+r];
          if (!isfinite(value)) return 0;
          memcpy(out + 4*(4*r+c), &value, 4);
        }
    }
  }
  return bytes;
}

#endif
