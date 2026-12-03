#ifndef TFP_CARRY_PRESENTATION_H
#define TFP_CARRY_PRESENTATION_H

#include <stddef.h>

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

typedef struct TfpCarryAnchor {
  TfpCarryPresentation presentation;
  TfpQ rest;
  bool has_rest, corrected;
} TfpCarryAnchor;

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

/* Anchor the placement orientation in camera space. During native actions
 * release only that correction. A final identity update clears the carried
 * pose even on attachments the engine did not refresh this frame. */
static inline bool tfp_carry_anchor_update(TfpCarryAnchor *anchor, TfpCarryBinding binding, double now,
                                           TfpCarryMode mode, const TfpGraftMatrix *view,
                                           const TfpGraftMatrix *placement, TfpGraftMatrix *transform) {
  const TfpCarryPresentation *last = &anchor->presentation;
  TfpQ view_q, placement_q;
  if (!tfp_graft_rigid(view) || !tfp_graft_rigid(placement) || !tfp_matrix_q(view->values, &view_q) ||
      !tfp_matrix_q(placement->values, &placement_q)) return false;
  const bool same_binding = last->binding.scene == binding.scene && last->binding.rig == binding.rig &&
                            last->binding.weapon == binding.weapon;
  const bool was_corrected = same_binding && anchor->corrected;
  if (!same_binding || now < last->at || now - last->at > TFP_CARRY_FRAME_GAP_MS)
    *anchor = (TfpCarryAnchor){0};
  const TfpQ native = tfp_q_mul(tfp_q_inv(view_q), placement_q);
  const TfpQ identity = tfp_q_identity();
  TfpQ desired = identity, shown;
  if (mode == TFP_CARRY_STANDING) {
    if (!anchor->has_rest) anchor->rest = native, anchor->has_rest = true;
    desired = tfp_q_mul(anchor->rest, tfp_q_inv(native));
    const float degrees = tfp_degrees_between(identity, desired);
    if (degrees > 2.5f) desired = tfp_slerp(identity, desired, 2.5f / degrees);
  }
  anchor->corrected = tfp_carry_presentation_step(&anchor->presentation, binding, now, mode, desired, &shown);
  return (was_corrected || anchor->corrected) && tfp_carry_presentation_transform(shown, view, placement, transform);
}

/* Follow the placement branch to the arms and weapon socket. The eye
 * and view are outside that branch, as are the other camera helpers. */
static inline bool tfp_carry_rig_mask(const uint32_t *links, uint8_t *moves) {
  unsigned view;
  if (!links || !moves || !tfp_graft_view_node(links, &view)) return false;
  const unsigned placement = links[TFP_GRAFT_RIG_ROOT] >> 16;
  uint8_t branch[TFP_GRAFT_RIG_NODES] = {0};
  for (unsigned i = 0; i < TFP_GRAFT_RIG_NODES; ++i) {
    const unsigned kind = links[i] & 65535, parent = links[i] >> 16;
    if (!kind) continue;
    if (kind != 1 || parent >= i) return false;
    branch[i] = i == placement || branch[parent];
  }
  if (!branch[TFP_GRAFT_RIG_SOCKET] || !branch[13] || !branch[34] ||
      branch[view] || branch[TFP_GRAFT_RIG_EYE]) return false;
  memcpy(moves, branch, sizeof branch);
  return true;
}

typedef struct TfpCarryPalette {
  const uint8_t *source;
  const uint8_t *moves; /* NULL where the whole palette belongs to the assembly. */
  uint32_t graph, nodes;
} TfpCarryPalette;

static inline size_t tfp_carry_palette_bytes(const TfpCarryPalette *palettes, const uint32_t *graphs, unsigned count,
                                             size_t capacity) {
  if (!palettes || !graphs || !count) return 0;
  size_t bytes = 0;
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryPalette *p = &palettes[i];
    if (!p->source || p->graph != graphs[i] || !p->nodes || p->nodes > TFP_SKIN_MAX_NODES) return 0;
    for (unsigned j = 0; j < i; ++j) if (graphs[i] == graphs[j]) return 0;
    const size_t size = (size_t)p->nodes * TFP_SKIN_MATRIX;
    if (size > capacity - bytes) return 0;
    bytes += size;
  }
  return bytes;
}

static inline bool tfp_carry_disjoint(const void *source, size_t size, const void *scratch, size_t bytes) {
  const uintptr_t src = (uintptr_t)source, dst = (uintptr_t)scratch;
  return src <= dst ? dst - src >= size : src - dst >= bytes;
}

static inline bool tfp_carry_palette_disjoint(const TfpCarryPalette *palettes, unsigned count,
                                              const uint8_t *scratch, size_t bytes) {
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryPalette *p = &palettes[i];
    const size_t size = (size_t)p->nodes * TFP_SKIN_MATRIX;
    if (!tfp_carry_disjoint(p->source, size, scratch, bytes) ||
        (p->moves && !tfp_carry_disjoint(p->moves, p->nodes, scratch, bytes))) return false;
  }
  return true;
}

static inline bool tfp_carry_write_palettes(const TfpCarryPalette *palettes, unsigned count,
                                            const TfpGraftMatrix *transform, uint8_t *scratch) {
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
          if (!isfinite(value)) return false;
          memcpy(out + 4*(4*r+c), &value, 4);
        }
    }
  }
  return true;
}

/* The caller supplies the complete list of owned render graphs and fresh
 * draw copies. Dirty-node skin messages cannot stand in for full palettes.
 * The copies are private scratch until this function returns successfully. */
static inline size_t tfp_carry_copy_palettes(const TfpCarryPalette *palettes, const uint32_t *graphs, unsigned count,
                                            const TfpGraftMatrix *transform, uint8_t *scratch, size_t capacity) {
  const size_t bytes = tfp_carry_palette_bytes(palettes, graphs, count, capacity);
  if (!bytes || !scratch || !tfp_graft_rigid(transform) ||
      !tfp_carry_palette_disjoint(palettes, count, scratch, bytes)) return 0;
  return tfp_carry_write_palettes(palettes, count, transform, scratch) ? bytes : 0;
}

/* Skinning consumes current and previous poses together. The previous copy
 * uses the correction from its own draw. The return value is the size of
 * each half. Zero leaves both private copies unpublished. */
static inline size_t tfp_carry_copy_palette_pair(const TfpCarryPalette *current, const TfpCarryPalette *previous,
                                                const uint32_t *graphs, unsigned count, const TfpGraftMatrix *current_pose,
                                                const TfpGraftMatrix *previous_pose, uint8_t *scratch, size_t capacity) {
  const size_t bytes = tfp_carry_palette_bytes(current, graphs, count, capacity / 2);
  if (!bytes || tfp_carry_palette_bytes(previous, graphs, count, capacity / 2) != bytes ||
      !scratch || !tfp_graft_rigid(current_pose) || !tfp_graft_rigid(previous_pose) ||
      !tfp_carry_palette_disjoint(current, count, scratch, 2 * bytes) ||
      !tfp_carry_palette_disjoint(previous, count, scratch, 2 * bytes)) return 0;
  for (unsigned i = 0; i < count; ++i) {
    if (current[i].nodes != previous[i].nodes) return 0;
    const uint8_t *mask = current[i].moves, *prior_mask = previous[i].moves;
    if (mask != prior_mask && (!mask || !prior_mask || memcmp(mask, prior_mask, current[i].nodes))) return 0;
  }
  if (!tfp_carry_write_palettes(current, count, current_pose, scratch) ||
      !tfp_carry_write_palettes(previous, count, previous_pose, scratch + bytes)) return 0;
  return bytes;
}

/* Fields read by the build 25480438 instance notifier and skinning leaf.
 * Only those two consumers may receive this private view. */
typedef struct TfpCarryGraphView {
  uint8_t reserved_00[0x10];
  uint32_t current_nodes;
  uint8_t reserved_14[4];
  const uint8_t *current;
  uint8_t reserved_20[8];
  uint32_t previous_nodes;
  uint8_t reserved_2c[4];
  const uint8_t *previous;
  uint8_t reserved_38[0x18];
  const uint32_t *dirty;
  uint32_t dirty_capacity;
} TfpCarryGraphView;

_Static_assert(offsetof(TfpCarryGraphView, current_nodes) == 0x10 &&
               offsetof(TfpCarryGraphView, current) == 0x18, "current palette layout");
_Static_assert(offsetof(TfpCarryGraphView, previous_nodes) == 0x28 &&
               offsetof(TfpCarryGraphView, previous) == 0x30, "previous palette layout");
_Static_assert(offsetof(TfpCarryGraphView, dirty) == 0x50, "dirty vector offset");
_Static_assert(offsetof(TfpCarryGraphView, dirty_capacity) == 0x58, "dirty bit capacity offset");

enum { TFP_CARRY_DIRTY_WORDS = (TFP_SKIN_MAX_NODES + 32) / 32 };
typedef struct TfpCarryDrawGraph {
  TfpCarryGraphView view;
  const uint8_t *native_current, *native_previous;
  uint32_t graph;
  uint32_t dirty[TFP_CARRY_DIRTY_WORDS];
} TfpCarryDrawGraph;

typedef struct TfpCarryDraw {
  TfpCarryBinding binding;
  uint64_t frame;
  const TfpCarryDrawGraph *graphs;
  unsigned count;
} TfpCarryDraw;

/* Build the complete assembly from palettes held stable by the caller for
 * the whole copy. The native scene counter and graph addresses can stay the
 * same across a palette write. Keep both output buffers private until this
 * returns a draw, then keep their addresses stable for both consumers.
 *
 * Notify every selected rigid node even if that node had no native update.
 * This includes the frame that returns the correction to identity. */
static inline TfpCarryDraw tfp_carry_prepare_draw(TfpCarryBinding binding, uint64_t frame,
                                                 const TfpCarryPalette *current, const TfpCarryPalette *previous,
                                                 const uint32_t *graphs, unsigned count, const TfpGraftMatrix *pose,
                                                 const TfpGraftMatrix *previous_pose, uint8_t *scratch, size_t capacity,
                                                 TfpCarryDrawGraph *draw_graphs, unsigned graph_capacity) {
  if (!binding.scene || !binding.rig || !binding.weapon || !frame || !draw_graphs || count > graph_capacity)
    return (TfpCarryDraw){0};
  const size_t bytes = tfp_carry_copy_palette_pair(current, previous, graphs, count, pose, previous_pose,
                                                  scratch, capacity);
  if (!bytes) return (TfpCarryDraw){0};
  size_t offset = 0;
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryPalette *p = &current[i];
    TfpCarryDrawGraph *g = &draw_graphs[i];
    *g = (TfpCarryDrawGraph){
      .view = {.current_nodes = p->nodes, .current = scratch + offset,
               .previous_nodes = previous[i].nodes, .previous = scratch + bytes + offset,
               .dirty = g->dirty, .dirty_capacity = (p->nodes + 32u) & ~31u},
      .native_current = p->source, .native_previous = previous[i].source, .graph = p->graph,
    };
    for (uint32_t node = 0; node < p->nodes; ++node) {
      if (p->moves && !p->moves[node]) continue;
      const uint32_t bit = node + 1;
      g->dirty[bit / 32] |= UINT32_C(1) << (bit % 32);
      g->dirty[0] |= 1;
    }
    offset += (size_t)p->nodes * TFP_SKIN_MATRIX;
  }
  return (TfpCarryDraw){.binding = binding, .frame = frame, .graphs = draw_graphs, .count = count};
}

static inline const TfpCarryGraphView *tfp_carry_draw_view(const TfpCarryDraw *draw, TfpCarryBinding binding,
                                                          uint64_t frame, uint32_t graph, uint32_t nodes,
                                                          uint32_t previous_nodes,
                                                          const uint8_t *native_current,
                                                          const uint8_t *native_previous) {
  if (!draw->graphs || draw->frame != frame || draw->binding.scene != binding.scene ||
      draw->binding.rig != binding.rig || draw->binding.weapon != binding.weapon) return NULL;
  for (unsigned i = 0; i < draw->count; ++i) {
    const TfpCarryDrawGraph *g = &draw->graphs[i];
    if (g->graph != graph) continue;
    if (g->view.current_nodes == nodes && g->view.previous_nodes == previous_nodes &&
        g->native_current == native_current && g->native_previous == native_previous)
      return &g->view;
    return NULL;
  }
  return NULL;
}

/* Build 25480438's full graph message producer reads these fields from
 * a game graph. The renderer has a different layout (TfpCarryGraphView). */
typedef struct TfpCarryCopyGraph {
  uint8_t reserved_00[4];
  uint32_t id;
  uint8_t reserved_08[8];
  uint32_t nodes;
  uint8_t reserved_14[0x14];
  const TfpGraftMatrix *worlds;
  uint8_t reserved_30[0x18];
  const void *update_data;
} TfpCarryCopyGraph;

_Static_assert(offsetof(TfpCarryCopyGraph, id) == 4 &&
               offsetof(TfpCarryCopyGraph, nodes) == 0x10, "producer graph identity");
_Static_assert(offsetof(TfpCarryCopyGraph, worlds) == TFP_SKIN_GRAPH_WORLDS &&
               offsetof(TfpCarryCopyGraph, update_data) == 0x48, "producer graph pose");

/* Build all graph views before sending any type-2 message. The caller owns
 * the source snapshot, masks, private output storage and producer queue
 * lifetime. The full producer includes nodes omitted by native dirty lists,
 * so standing and releasing carry can both refresh rigid attachments. */
static inline bool tfp_carry_prepare_graph_copies(const TfpCarryCopyGraph *native, const uint32_t *ids,
                                                  const uint8_t *const *moves, unsigned count,
                                                  const TfpGraftMatrix *transform, TfpGraftMatrix *scratch,
                                                  size_t capacity, TfpCarryCopyGraph *copies) {
  if (!native || !ids || !moves || !count || !scratch || !copies || !tfp_graft_rigid(transform)) return false;
  size_t total = 0;
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryCopyGraph *g = &native[i];
    if (g->id != ids[i] || !g->nodes || g->nodes > TFP_SKIN_MAX_NODES || !g->worlds ||
        g->nodes > capacity - total) return false;
    for (unsigned j = 0; j < i; ++j) if (ids[j] == ids[i]) return false;
    total += g->nodes;
  }
  const size_t bytes = total * sizeof *scratch, graph_bytes = (size_t)count * sizeof *copies;
  if (!tfp_carry_disjoint(native, graph_bytes, copies, graph_bytes) ||
      !tfp_carry_disjoint(native, graph_bytes, scratch, bytes) ||
      !tfp_carry_disjoint(copies, graph_bytes, scratch, bytes)) return false;
  for (unsigned i = 0; i < count; ++i) {
    const size_t size = (size_t)native[i].nodes * sizeof *scratch;
    if (!tfp_carry_disjoint(native[i].worlds, size, scratch, bytes) ||
        !tfp_carry_disjoint(native[i].worlds, size, copies, graph_bytes) ||
        (moves[i] && !tfp_carry_disjoint(moves[i], native[i].nodes, scratch, bytes))) return false;
  }
  size_t offset = 0;
  for (unsigned i = 0; i < count; ++i) {
    for (uint32_t n = 0; n < native[i].nodes; ++n) {
      const TfpGraftMatrix *world = &native[i].worlds[n];
      const TfpGraftMatrix posed = moves[i] && !moves[i][n] ? *world : tfp_graft_product(world, transform);
      for (unsigned j = 0; j < 16; ++j) if (!isfinite(posed.values[j])) return false;
      scratch[offset++] = posed;
    }
  }
  offset = 0;
  for (unsigned i = 0; i < count; ++i) {
    copies[i] = (TfpCarryCopyGraph){.id = native[i].id, .nodes = native[i].nodes,
                                   .worlds = scratch + offset, .update_data = native[i].update_data};
    offset += native[i].nodes;
  }
  return true;
}

typedef struct TfpCarryQueueMessage {
  TfpSkinMessage skin;
  uintptr_t queue;
} TfpCarryQueueMessage;

typedef struct TfpCarryQueueEdit {
  TfpSkinMessage skin;
  const TfpGraftMatrix *worlds;
  const uint8_t *moves;
} TfpCarryQueueEdit;

typedef struct TfpCarryMissingNodes {
  uintptr_t queue;
  uint32_t count;
  int32_t indices[TFP_SKIN_MAX_NODES];
} TfpCarryMissingNodes;

static inline unsigned tfp_carry_queue_graph(const TfpCarryCopyGraph *graphs, unsigned count, uint32_t id) {
  for (unsigned g = 0; g < count; ++g) if (graphs[g].id == id) return g;
  return count;
}

/* Plan the type-2 messages from the entire held pool before touching
 * any queued matrix. Every copy of a node uses the same graph snapshot,
 * even if the native renderer consumes the queues on different workers. */
static inline bool tfp_carry_plan_pool(const TfpCarryQueueMessage *messages, unsigned count,
                                       const TfpCarryCopyGraph *graphs, const uint8_t *const *moves, unsigned graph_count,
                                       TfpCarryQueueEdit *edits, TfpCarryMissingNodes *missing) {
  if (!messages || !count || !graphs || !moves || !graph_count || !edits || !missing) return false;
  for (unsigned g = 0; g < graph_count; ++g) {
    if (!graphs[g].worlds || !graphs[g].nodes || graphs[g].nodes > TFP_SKIN_MAX_NODES ||
        tfp_carry_queue_graph(graphs, g, graphs[g].id) != g) return false;
  }
  bool found = false;
  for (unsigned i = 0; i < count; ++i) {
    const TfpSkinMessage *skin = &messages[i].skin;
    const unsigned g = tfp_carry_queue_graph(graphs, graph_count, skin->id);
    if (g == graph_count) continue;
    if (!messages[i].queue || !skin->indices || !skin->matrices ||
        !skin->count || skin->count > TFP_SKIN_MAX_NODES) return false;
    for (uint32_t n = 0; n < skin->count; ++n)
      if (skin->indices[n] >= graphs[g].nodes) return false;
    found = true;
  }
  if (!found) return false;

  for (unsigned g = 0; g < graph_count; ++g) {
    missing[g].queue = 0;
    missing[g].count = 0;
    for (uint32_t n = 0; n < graphs[g].nodes; ++n)
      missing[g].indices[n] = !moves[g] || moves[g][n] ? (int32_t)n : -1;
  }
  for (unsigned i = 0; i < count; ++i) {
    const TfpSkinMessage *skin = &messages[i].skin;
    const unsigned g = tfp_carry_queue_graph(graphs, graph_count, skin->id);
    edits[i] = (TfpCarryQueueEdit){0};
    if (g == graph_count) continue;
    edits[i] = (TfpCarryQueueEdit){.skin = *skin, .worlds = graphs[g].worlds, .moves = moves[g]};
    if (!missing[g].queue) missing[g].queue = messages[i].queue;
    for (uint32_t n = 0; n < skin->count; ++n) missing[g].indices[skin->indices[n]] = -1;
  }
  for (unsigned g = 0; g < graph_count; ++g) {
    TfpCarryMissingNodes *pending = &missing[g];
    for (uint32_t n = 0; n < graphs[g].nodes; ++n)
      if (pending->indices[n] >= 0) pending->indices[pending->count++] = pending->indices[n];
  }
  return true;
}

static inline void tfp_carry_apply_queue(const TfpCarryQueueEdit *edits, unsigned count) {
  for (unsigned i = 0; i < count; ++i) {
    const TfpCarryQueueEdit *edit = &edits[i];
    if (!edit->worlds) continue;
    for (uint32_t n = 0; n < edit->skin.count; ++n) {
      const uint32_t node = edit->skin.indices[n];
      if (edit->moves && !edit->moves[node]) continue;
      tfp_skin_pack_world(edit->skin.matrices + (size_t)n * TFP_SKIN_MATRIX,
                          (const uint8_t *)&edit->worlds[node]);
    }
  }
}

#endif
