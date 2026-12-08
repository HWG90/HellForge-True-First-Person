/* Arm shadows (src/arm_shadow.h, 2026-12-07): in the first-person view the game hangs the avatar's arm pieces (appearance
 * slots 6 and 7 of every layer) on the first-person rig at the camera, and head visibility switches their shadow pass off,
 * so the player's shadow on the ground has no arms. A shadow-only copy of each such piece is hung on the third-person body,
 * node to node, where the game hangs the piece in third person. These are the pure rules: which copy node follows which
 * body node, when a copy casts, when the tick spawns, keeps or destroys one, and the readback's gap.
 *
 *   arm_shadow_test */
#include "arm_shadow.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

#define LINK(parent, mode) (((uint32_t)(parent) << 16) | (mode))

/* The piece's nodes that the game links to its mount (mode 2) follow the body's node of the same name; its own children
 * (mode 1) and roots (mode 0) are left to its own graph. */
static void maps_by_the_mounts_names(void) {
  /* the rig (mount): 0 root, 1 "chest", 2 "l_upperarm", 3 "l_forearm" */
  const uint32_t rig_names[] = {0xA0, 0xC1, 0xC2, 0xC3};
  /* the body: another order and more nodes; "chest" twice (the later wins, as the game's name lookups) */
  const uint32_t body_names[] = {0xB0, 0xC3, 0xC1, 0xD9, 0xC2, 0xC1};
  /* the piece: 0 root linked to the rig's root, 1 to chest, 2 child of 1, 3 to l_upperarm, 4 to l_forearm, 5 a root */
  const uint32_t links[] = {LINK(0, 2), LINK(1, 2), LINK(1, 1), LINK(2, 2), LINK(3, 2), LINK(0, 0)};
  int16_t body[6];
  TfpArmShadowMap map = tfp_arm_shadow_map(links, 6, rig_names, 4, body_names, 6, body);
  CHECK(map.linked == 4 && map.missing == 0);
  CHECK(body[0] == 0);  /* the mount's root, unnamed in the body: the body's root */
  CHECK(body[1] == 5);  /* chest: the body's later "chest" */
  CHECK(body[2] == -1); /* its own child */
  CHECK(body[3] == 4);  /* l_upperarm */
  CHECK(body[4] == 1);  /* l_forearm */
  CHECK(body[5] == -1); /* a root of its own */
}
/* A mounted node whose name the body does not have is not linked and counted missing; a parent index beyond the mount's
 * nodes is missing too; nothing linked at all is no map. */
static void counts_what_it_cannot_map(void) {
  const uint32_t rig_names[] = {0xA0, 0xC1, 0xEE};
  const uint32_t body_names[] = {0xB0, 0xC1};
  const uint32_t links[] = {LINK(0, 2), LINK(2, 2), LINK(7, 2), LINK(1, 2)};
  int16_t body[4];
  TfpArmShadowMap map = tfp_arm_shadow_map(links, 4, rig_names, 3, body_names, 2, body);
  CHECK(map.linked == 2 && map.missing == 2);
  CHECK(body[0] == 0 && body[1] == -1 && body[2] == -1 && body[3] == 1);
  const uint32_t loose[] = {LINK(0, 0), LINK(0, 1)};
  map = tfp_arm_shadow_map(loose, 2, rig_names, 3, body_names, 2, body);
  CHECK(map.linked == 0 && body[0] == -1 && body[1] == -1);
  CHECK(tfp_arm_shadow_map(links, 0, rig_names, 3, body_names, 2, body).linked == 0);
  CHECK(tfp_arm_shadow_map(links, TFP_ARM_SHADOW_MAX_NODES + 1, rig_names, 3, body_names, 2, body).linked == 0);
}
/* Any mesh with the shadow pass (bit 2) casts. */
static void reads_the_shadow_bit(void) {
  const uint8_t on[] = {253, 255, 253}, off[] = {253, 253, 252}, none[] = {0};
  CHECK(tfp_arm_shadow_casts(on, 3));
  CHECK(!tfp_arm_shadow_casts(off, 3));
  CHECK(!tfp_arm_shadow_casts(none, 0));
  CHECK(tfp_arm_shadow_casts((const uint8_t[]){2}, 1));
}
/* A copy casts only where the piece itself has no shadow of its own at the body: the view is on, the body casts (not a
 * seat: the seat takes the body's shadow), the piece is not on the body and casts nothing (head visibility switched its
 * shadow off on the rig), and the copy is alive and hung on this body. Anything else: hidden, so no shadow is doubled. */
static void casts_only_in_place_of_the_piece(void) {
  TfpArmShadowFacts f = {.view = true, .body_casts = true, .source_alive = true, .source_on_body = false, .source_casts = false,
                         .copy_alive = true, .copy_on_body = true};
  CHECK(tfp_arm_shadow_shown(&f));
  TfpArmShadowFacts g = f; g.view = false; CHECK(!tfp_arm_shadow_shown(&g));
  g = f; g.body_casts = false; CHECK(!tfp_arm_shadow_shown(&g));          /* a seat */
  g = f; g.source_alive = false; CHECK(!tfp_arm_shadow_shown(&g));
  g = f; g.source_on_body = true; CHECK(!tfp_arm_shadow_shown(&g));       /* third person: its own shadow is right */
  g = f; g.source_casts = true; CHECK(!tfp_arm_shadow_shown(&g));         /* the head camera's stretch: the rig's arms cast */
  g = f; g.copy_alive = false; CHECK(!tfp_arm_shadow_shown(&g));
  g = f; g.copy_on_body = false; CHECK(!tfp_arm_shadow_shown(&g));
}
/* The tick's step for one slot: a copy is made when one is needed (its piece is off the body), kept while the view is on and
 * its piece is the same unit, and destroyed (or forgotten, gone with its world) otherwise. */
static void steps(void) {
  /* view, source, needed, have, alive, same */
  CHECK(tfp_arm_shadow_step(false, true, true, false, false, false) == TFP_ARM_SHADOW_KEEP);
  CHECK(tfp_arm_shadow_step(false, true, true, true, true, true) == TFP_ARM_SHADOW_DESTROY);
  CHECK(tfp_arm_shadow_step(false, true, true, true, false, true) == TFP_ARM_SHADOW_FORGET);
  CHECK(tfp_arm_shadow_step(true, false, false, true, true, true) == TFP_ARM_SHADOW_DESTROY);   /* the piece went */
  CHECK(tfp_arm_shadow_step(true, true, true, false, false, false) == TFP_ARM_SHADOW_SPAWN);
  CHECK(tfp_arm_shadow_step(true, true, false, false, false, false) == TFP_ARM_SHADOW_KEEP);    /* on the body: no copy yet */
  CHECK(tfp_arm_shadow_step(true, true, false, true, true, true) == TFP_ARM_SHADOW_KEEP);       /* back on the body: kept, hidden */
  CHECK(tfp_arm_shadow_step(true, true, true, true, true, false) == TFP_ARM_SHADOW_DESTROY);    /* another piece (re-dressed) */
  CHECK(tfp_arm_shadow_step(true, true, true, true, false, true) == TFP_ARM_SHADOW_FORGET);     /* a new world */
  CHECK(tfp_arm_shadow_step(true, true, true, true, false, false) == TFP_ARM_SHADOW_FORGET);
}
/* The readback: the largest distance between a copy's linked nodes and their body nodes. */
static void readback_gap(void) {
  TfpGraftMatrix copy[3], body[2];
  memset(copy, 0, sizeof copy), memset(body, 0, sizeof body);
  for (unsigned i = 0; i < 3; ++i) copy[i].values[0] = copy[i].values[5] = copy[i].values[10] = copy[i].values[15] = 1;
  for (unsigned i = 0; i < 2; ++i) body[i] = copy[i];
  copy[0].values[12] = 1, body[1].values[12] = 1, copy[1].values[12] = 1.003f;
  copy[2].values[12] = 50; /* not linked: not compared */
  const int16_t map[3] = {1, 1, -1};
  CHECK(fabsf(tfp_arm_shadow_gap(copy, body, map, 3, 2) - 0.003f) < 1e-5f);
  const int16_t beyond[3] = {1, 2, -1};
  CHECK(tfp_arm_shadow_gap(copy, body, beyond, 3, 2) < 0);
}

int main(void) {
  maps_by_the_mounts_names();
  counts_what_it_cannot_map();
  reads_the_shadow_bit();
  casts_only_in_place_of_the_piece();
  steps();
  readback_gap();
  printf("arm_shadow_test: %u checks passed\n", checks);
  return 0;
}
