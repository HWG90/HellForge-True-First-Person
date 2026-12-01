#ifndef TFP_PLANT_SKIN_H
#define TFP_PLANT_SKIN_H

#include "skin_patch.h"

enum { TFP_ARM_SKIN_MESHES = 7 };
typedef struct TfpArmSkinMesh {
  uint64_t worlds;
  TfpSkinEarly pose;
} TfpArmSkinMesh;
typedef struct TfpArmSkinFrame {
  uint64_t rig_worlds, binding;
  TfpArmSkinMesh mesh[TFP_ARM_SKIN_MESHES];
} TfpArmSkinFrame;

static inline uint64_t tfp_plant_skin_binding(uint32_t rig, uint32_t weapon) {
  return rig && weapon ? (uint64_t)rig << 32 | weapon : 0;
}

/* The current socket can precede the local records by an evaluation. Carry
 * the solved arms in the socket's current frame, using the root that would
 * put the socket there. The native eye, root and socket remain available to
 * the renderer and to the game. */
static inline bool tfp_plant_skin_parent(const TfpGraftLocal *socket, const TfpGraftMatrix *evaluated,
                                         TfpGraftMatrix *parent) {
  const TfpGraftMatrix socket_local = tfp_graft_local_matrix(socket);
  if (!tfp_graft_rigid(&socket_local) || !tfp_graft_rigid(evaluated)) return false;
  const TfpGraftMatrix identity = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  const TfpGraftMatrix inverse = tfp_graft_relative(&identity, &socket_local);
  *parent = tfp_graft_product(&inverse, evaluated);
  return true;
}

static inline bool tfp_plant_skin_rig(const TfpGraft *map, const TfpGraftLocal *target,
                                      const TfpGraftMatrix *native, TfpGraftMatrix *drawn,
                                      uint64_t *moved) {
  TfpGraftMatrix draw_parent;
  if (!tfp_plant_skin_parent(&target[TFP_GRAFT_JOINTS - 1], &native[TFP_GRAFT_RIG_SOCKET], &draw_parent)) return false;
  memcpy(drawn, native, TFP_GRAFT_RIG_NODES * sizeof *native);
  uint64_t set = 0;
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS - 1; i++) {
    const unsigned node = map->fp[i], parent = map->parent[i];
    if (!((node >= 10 && node < 50) || node == 58) ||
        (parent != TFP_GRAFT_RIG_ROOT && (parent >= node || !(set & (UINT64_C(1) << parent)))))
      return false;
    const TfpGraftMatrix local = tfp_graft_local_matrix(&target[i]);
    if (!tfp_graft_rigid(&local) || !tfp_graft_rigid(&native[node])) return false;
    drawn[node] = tfp_graft_product(&local, parent == TFP_GRAFT_RIG_ROOT ? &draw_parent : &drawn[parent]);
    set |= UINT64_C(1) << node;
  }
  *moved = set;
  return true;
}

/* A sleeve or glove can link any of its bones to the rig. Keep each
 * appearance bone's native transform relative to its linked rig ancestor.
 * Internal descendants inherit the same correction and retain their scale. */
static inline bool tfp_plant_skin_mesh(const uint32_t *links, unsigned count, const TfpGraftMatrix *native_rig,
                                       const TfpGraftMatrix *drawn_rig, uint64_t moved,
                                       const TfpGraftMatrix *native, TfpGraftMatrix *drawn) {
  if (!count || count > TFP_SKIN_EARLY_NODES) return false;
  uint8_t anchors[TFP_SKIN_EARLY_NODES];
  for (unsigned i = 0; i < count; i++) {
    const unsigned kind = links[i] & 65535, parent = links[i] >> 16;
    unsigned anchor = TFP_GRAFT_RIG_NODES;
    if (kind == 1 && parent < i) anchor = anchors[parent];
    else if (kind == 2 && parent < TFP_GRAFT_RIG_NODES) anchor = parent;
    else if (kind != 0) return false;
    anchors[i] = (uint8_t)anchor;
    drawn[i] = native[i];
    if (anchor == TFP_GRAFT_RIG_NODES || !(moved & (UINT64_C(1) << anchor))) continue;
    const TfpGraftMatrix local = tfp_graft_relative(&native[i], &native_rig[anchor]);
    drawn[i] = tfp_graft_product(&local, &drawn_rig[anchor]);
  }
  return true;
}

#endif
