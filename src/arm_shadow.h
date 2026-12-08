/* Arm shadows (2026-12-07; docs/design/specs/2026-12-07-arm-shadows.md). Pure; the game half is src/arm_drive.c
 * (tfp_arm_drive_shadow_scene, tfp_arm_drive_shadow_copy: memory reads) and src/mod_view.c (arm_shadow_tick: spawn, link,
 * show, destroy through the engine's Lua).
 *
 * In the first-person view the game hangs the avatar's arm pieces (appearance slots 6 and 7 of each layer: sleeves, gloves,
 * gauntlets) on the first-person rig at the camera, node to node, and head visibility switches their shadow pass off (retail's
 * model shadow rows: the rig's arms would cast at the camera). The third-person body keeps its own shadow (head visibility
 * forces it on) but has no arms in it. So the player's shadow has none.
 *
 * The copy: a unit of the piece's own resource (named by Unit.debug_name; +0x358 is 0 for armour pieces), spawned in the main world, its camera pass ("default") off on
 * every mesh and its shadow pass on, hung on the body where the game hangs the piece in third person: each node the game has
 * linked to the piece's mount (mode 2 in the low half of its link word, the mount's node in the high half) is linked to the
 * body's node of the same name (the mount's root, when the body has no such name, to the body's root), its local pose the
 * identity. So the body's own animation poses it: the shadow's arms are where the body's are, whatever the view shows. Shown
 * (only each mesh's shadow pass is switched; the camera pass is checked every tick and kept off) only where the piece has no shadow of its own at the body; never in the camera's pass. */
#ifndef TFP_ARM_SHADOW_H
#define TFP_ARM_SHADOW_H
#include "arm_graft.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#define TFP_ARM_SHADOW_MAX_NODES 128u
#define TFP_ARM_SHADOW_PIECES 6u /* three layers, two arms (src/arm_drive.c arm_rows) */

/* Which body node each of the copy's nodes follows (body[i], -1: none). links: the piece's link words on its mount now;
 * mount_names / body_names: the node name hashes of the mount (the rig) and of the body. Of two body nodes with one name the
 * later is taken (as src/arm_pieces.c `named`). linked: nodes mapped; missing: mounted nodes with no body node. */
typedef struct TfpArmShadowMap { unsigned linked, missing; } TfpArmShadowMap;
static inline TfpArmShadowMap tfp_arm_shadow_map(const uint32_t *links, unsigned n, const uint32_t *mount_names, unsigned mount_n,
                                                 const uint32_t *body_names, unsigned body_n, int16_t *body) {
  TfpArmShadowMap map = {0, 0};
  if (!n || n > TFP_ARM_SHADOW_MAX_NODES) return map;
  for (unsigned i = 0; i < n; ++i) {
    body[i] = -1;
    if ((links[i] & 0xffff) != 2) continue;
    const unsigned mount = links[i] >> 16;
    if (mount >= mount_n) { map.missing++; continue; }
    for (unsigned b = body_n; b-- > 0;)
      if (body_names[b] == mount_names[mount]) { body[i] = (int16_t)b; break; }
    if (body[i] < 0 && mount == 0 && body_n) body[i] = 0;
    if (body[i] < 0) map.missing++;
    else map.linked++;
  }
  return map;
}
/* A unit casts a shadow when any of its meshes has the shadow pass (bit 2 of the pass mask, mesh +0xDC). */
static inline bool tfp_arm_shadow_casts(const uint8_t *masks, unsigned n) {
  for (unsigned i = 0; i < n; ++i) if (masks[i] & 2u) return true;
  return false;
}
/* view: the first-person view is on; body_casts: the body has its shadow (not a seat, which takes it); source: the piece is
 * alive, hung on the body, casts; copy: alive, hung on this body (its parent the body, its external worlds the body's). */
typedef struct TfpArmShadowFacts {
  bool view, body_casts, source_alive, source_on_body, source_casts, copy_alive, copy_on_body;
} TfpArmShadowFacts;
static inline bool tfp_arm_shadow_shown(const TfpArmShadowFacts *f) {
  return f->view && f->body_casts && f->source_alive && !f->source_on_body && !f->source_casts && f->copy_alive && f->copy_on_body;
}
/* One slot's step. view: the first-person view is on; source: a piece is in the slot (resolved); needed: it is off the body
 * (a copy would be shown); have / alive: a copy was spawned / still is; same: the copy is of this piece and this body. */
enum { TFP_ARM_SHADOW_KEEP = 0, TFP_ARM_SHADOW_SPAWN, TFP_ARM_SHADOW_DESTROY, TFP_ARM_SHADOW_FORGET };
static inline unsigned tfp_arm_shadow_step(bool view, bool source, bool needed, bool have, bool alive, bool same) {
  if (have && !alive) return TFP_ARM_SHADOW_FORGET;
  if (!view || !source || (have && !same)) return have ? TFP_ARM_SHADOW_DESTROY : TFP_ARM_SHADOW_KEEP;
  if (have) return TFP_ARM_SHADOW_KEEP;
  return needed ? TFP_ARM_SHADOW_SPAWN : TFP_ARM_SHADOW_KEEP;
}
/* The readback: the largest distance (metres) between a copy node's world matrix and its body node's, over the linked nodes;
 * -1 for a map that names a body node beyond body_n. */
static inline float tfp_arm_shadow_gap(const TfpGraftMatrix *copy, const TfpGraftMatrix *body, const int16_t *map, unsigned n, unsigned body_n) {
  float most = 0;
  for (unsigned i = 0; i < n; ++i) {
    if (map[i] < 0) continue;
    if ((unsigned)map[i] >= body_n) return -1;
    float d = 0;
    for (unsigned k = 0; k < 3; ++k) {
      const float e = copy[i].values[12 + k] - body[map[i]].values[12 + k];
      d += e * e;
    }
    if (sqrtf(d) > most) most = sqrtf(d);
  }
  return most;
}
#endif
