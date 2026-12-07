/* The arm drive (src/arm_drive.c) with no game: a fake player in the native first-person view
 * (tests/fake_native.h, the same fake the snapshot tests use), a body and a first-person rig holding a
 * frame recorded in the game (tests/reference/arm-graft/paired-poses.bin), sleeves, gloves, a gun with an
 * optic, and the engine's two functions replaced by recorders that write the fake's memory.
 *
 *   arm_drive_test FIXTURE */
#include "fake_native.h"
#include "arm_drive.h"
#include "piece_drop.h"
#include "arm_weight.h"
#include "offhand_grip.h"
#include "grip_fingers.h"
#include "grip_pose.h"
#include "game_ik.h"
#include "support_hand_pose.h"
#include "snapshot.h"
#include "private_arms.h"
#include "vault_mount.h"
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* ---- the fake's addresses ---- */
static const uintptr_t CTX = 0x300000000ULL, WORLD = 0x400000000ULL, AVATAR = 0x700000000ULL;
static const uintptr_t REGISTRY = 0xb00000000ULL, VTABLE = 0xb10000000ULL;
enum { BODY = 401, GUN = 501, OPTIC = 601, CAMERA = 701, RIG = 801, SLEEVE = 901, GLOVE = 902, BODY_SLEEVE = 903, LOOSE_SLEEVE = 904, NEW_RIG = 811, PRIVATE_ARMS = 821 };
static uintptr_t object_of(uint32_t ref) { return 0x1000000000ULL + (uintptr_t)ref * 0x100000; }
static uintptr_t locals_of(uint32_t ref) { return object_of(ref) + 0x10000; }
static uintptr_t worlds_of(uint32_t ref) { return object_of(ref) + 0x20000; }
static uintptr_t links_of(uint32_t ref) { return object_of(ref) + 0x30000; }
static uintptr_t names_of(uint32_t ref) { return object_of(ref) + 0x40000; }
static FpMemory memory;
static uint64_t SET, UPDATE, FOREIGN_SET, FOREIGN_UPDATE, not_executable;

static const TfpGraftMatrix ID = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
static const TfpGraftLocal REST = {.basis = {1, 0, 0, 0, 1, 0, 0, 0, 1}, .preserved = {1, 1, 1, 0}};

/* ---- the recorded frame ---- */
static uint32_t bn[TFP_GRAFT_BODY_NODES], bl[TFP_GRAFT_BODY_NODES], fn[TFP_GRAFT_RIG_NODES], fl[TFP_GRAFT_RIG_NODES];
static TfpGraftMatrix body_now[TFP_GRAFT_BODY_NODES], body_later[TFP_GRAFT_BODY_NODES], rig_world[TFP_GRAFT_RIG_NODES];
/* The drive sees the body in the view's frame (tfp_graft_view with the rig's view node). What these tests expect is worked
 * out from the same bodies seen the same way: every graft call below that takes a body goes through seen(). */
static const TfpGraftMatrix *seen(const TfpGraftMatrix *body) {
  static TfpGraftMatrix copies[8][TFP_GRAFT_BODY_NODES]; static unsigned next;
  TfpGraftMatrix *copy = copies[next++ % 8];
  memcpy(copy, body, sizeof copies[0]);
  unsigned view;
  CHECK(tfp_graft_view_node(fl, &view) && view == 4);
  if (!tfp_graft_view(copy, &rig_world[view])) memcpy(copy, body, sizeof copies[0]); /* not rigid: as given, and refused as before */
  return copy;
}
#define tfp_graft_bind(out, bn, bl, fn, fl, body, fp) tfp_graft_bind(out, bn, bl, fn, fl, seen(body), fp)
#define tfp_graft_align(map, body, own) tfp_graft_align(map, seen(body), own)
#define tfp_graft_pose(map, body, pose) tfp_graft_pose(map, seen(body), pose)
#define tfp_graft_anchor(map, body) tfp_graft_anchor(map, seen(body))
static TfpGraftLocal game_locals[TFP_GRAFT_RIG_NODES]; /* what the game holds for the rig */
static void load(const char *path) {
  FILE *in = fopen(path, "rb");
  char magic[16];
  uint32_t head[4];
  if (!in) { fprintf(stderr, "%s: cannot be opened\n", path); exit(1); }
  CHECK(fread(magic, 1, 16, in) == 16 && !memcmp(magic, "TFP-ARM-GRAFT-1\n", 16) && fread(head, 4, 4, in) == 4 && head[0] >= 2);
  CHECK(fread(bn, 4, TFP_GRAFT_BODY_NODES, in) == TFP_GRAFT_BODY_NODES && fread(bl, 4, TFP_GRAFT_BODY_NODES, in) == TFP_GRAFT_BODY_NODES);
  CHECK(fread(fn, 4, TFP_GRAFT_RIG_NODES, in) == TFP_GRAFT_RIG_NODES && fread(fl, 4, TFP_GRAFT_RIG_NODES, in) == TFP_GRAFT_RIG_NODES);
  CHECK(!fseek(in, (3 * TFP_GRAFT_JOINTS + 4) * 4 + 128, SEEK_CUR));
  CHECK(fread(body_now, 64, TFP_GRAFT_BODY_NODES, in) == TFP_GRAFT_BODY_NODES && fread(rig_world, 64, TFP_GRAFT_RIG_NODES, in) == TFP_GRAFT_RIG_NODES);
  /* the next frame's body, for a body that moves: skip the rest of frame 0 */
  CHECK(!fseek(in, 16 + TFP_GRAFT_JOINTS * 64 + TFP_GRAFT_JOINTS * 64 + 3 * (16 + TFP_GRAFT_JOINTS * 64) + 16 + 64 + TFP_GRAFT_JOINTS * 64 + TFP_GRAFT_JOINTS * 64, SEEK_CUR));
  CHECK(fread(body_later, 64, TFP_GRAFT_BODY_NODES, in) == TFP_GRAFT_BODY_NODES);
  fclose(in);
  CHECK(memcmp(body_now, body_later, sizeof body_now));
  for (unsigned n = 0; n < TFP_GRAFT_RIG_NODES; n++) {
    game_locals[n] = REST;
    game_locals[n].preserved[3] = (float)n;
    if ((fl[n] & 65535) == 1) {
      TfpGraftMatrix local = tfp_graft_relative(&rig_world[n], &rig_world[fl[n] >> 16]);
      if (tfp_graft_rigid(&local)) tfp_graft_set_local(&game_locals[n], &local);
    }
  }
}

/* ---- units ---- */
static void block(uintptr_t at, size_t size) { static const uint8_t zero[8192]; put(at, zero, size); }
static void make_unit(uint32_t ref, uint32_t nodes, uintptr_t parent, uint32_t link0) {
  const uintptr_t object = object_of(ref);
  block(object, 0x400);
  p64(REGISTRY + 0x2000 + (uintptr_t)ref * 8, object);
  p64(object, VTABLE), n32(object + 8, ref), p64(object + 0x18, WORLD), n32(object + 0x70, nodes);
  p64(object + 0x80, locals_of(ref)), p64(object + 0x88, worlds_of(ref)), p64(object + 0x98, links_of(ref)), p64(object + 0xa0, names_of(ref));
  p64(object + 0x1d0, parent);
  if (parent) p64(object + 0x78, parent + 0x20000); /* the external array: the parent's world matrices */
  block(locals_of(ref), nodes * 64), block(worlds_of(ref), nodes * 64), block(links_of(ref), nodes * 4), block(names_of(ref), nodes * 4);
  for (uint32_t i = 0; i < nodes; i++) put(locals_of(ref) + i * 64, &REST, 64), put(worlds_of(ref) + i * 64, &ID, 64);
  n32(links_of(ref), link0);
}
static void request(uint32_t kind) {
  const uint32_t r[5] = {kind, 101, 201, 401, 0};
  put(CTX + 0x200, r, 20);
}
static void slots(uint32_t sleeve, uint32_t glove) {
  uint32_t s[30] = {0};
  s[6] = sleeve, s[7] = UINT32_MAX, s[16] = BODY_SLEEVE, s[17] = glove, s[26] = sleeve, s[27] = LOOSE_SLEEVE;
  put(AVATAR + 0x546a70 + 0xdc, s, sizeof s);
}
static void world_setup(void) {
  memory = setup();
  { const uint8_t amd64[2] = {0x64, 0x86}; put(memory.game + 68, amd64, 2); } /* the donor's fake header has no machine field */
  request(6);
  /* the unit registry and one vtable for every unit (src/backend.c fp_unit_object) */
  block(REGISTRY, 0x100), block(REGISTRY + 0x1000, 1024), block(REGISTRY + 0x2000, 8192), block(VTABLE, 0x100);
  p64(memory.exe + FP_REGISTRY, REGISTRY), n32(REGISTRY + 0x98, 1024), p64(REGISTRY + 0xa0, REGISTRY + 0x1000), p64(REGISTRY + 0x88, REGISTRY + 0x2000);
  p64(VTABLE + 0xf8, memory.exe + 0x2bd890), p64(VTABLE + 0xc8, memory.exe + 0x2c3990);
  /* the engine tables and the two pinned functions */
  SET = memory.exe + 0x1fcad0, UPDATE = memory.exe + 0x336530;
  const uintptr_t root = memory.exe + 0x27c8d80;
  block(root, 0x40);
  p64(memory.game + FP_API_ROOT, root), p64(root + 8, memory.exe + 0x27cab40), p64(root + 0x18, memory.exe + 0x27c8f10);
  p64(memory.exe + 0x27c8f10 + 0x60, SET), p64(memory.exe + 0x27cab40 + 0x100, UPDATE);
  static const uint8_t set_code[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x49, 0x8b, 0xd8, 0x48, 0x63, 0xfa};
  static const uint8_t update_code[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x8b, 0xca, 0xe8, 0x80, 0x73, 0xd6, 0xff,
                                        0x48, 0x8b, 0xd0, 0x48, 0x8b, 0xcb, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xe9, 0x70, 0xc8, 0xe7, 0xff};
  put(SET, set_code, sizeof set_code), put(UPDATE, update_code, sizeof update_code);
  FOREIGN_SET = memory.exe + 0x1fd000; /* another function that begins with the same bytes */
  put(FOREIGN_SET, set_code, sizeof set_code);
  FOREIGN_UPDATE = memory.exe + 0x337000;
  put(FOREIGN_UPDATE, update_code, sizeof update_code);
  /* the avatar's rows */
  { const uint8_t physics = 0; put(AVATAR + 0x547844, &physics, 1); }
  slots(SLEEVE, GLOVE);
  /* body, rig, gun on the rig's socket with an optic, the camera on the rig's eye, sleeves and gloves on the rig */
  make_unit(BODY, TFP_GRAFT_BODY_NODES, 0, 0);
  put(names_of(BODY), bn, sizeof bn), put(links_of(BODY), bl, sizeof bl), put(worlds_of(BODY), body_now, sizeof body_now);
  make_unit(RIG, TFP_GRAFT_RIG_NODES, 0, 0);
  put(names_of(RIG), fn, sizeof fn), put(links_of(RIG), fl, sizeof fl), put(worlds_of(RIG), rig_world, sizeof rig_world);
  put(locals_of(RIG), game_locals, sizeof game_locals);
  { const uint64_t resource = UINT64_C(0xd0cf4d493ca08bed); put(object_of(RIG) + 0x358, &resource, 8); }
  make_unit(GUN, 4, object_of(RIG), (8u << 16) | 2);
  make_unit(OPTIC, 2, object_of(GUN), (1u << 16) | 2);
  { const float off = .5f; put(worlds_of(OPTIC) + 48, &off, 4); } /* stale: not where the gun's node 1 puts it */
  p64(object_of(GUN) + 0x1d8, object_of(OPTIC)); /* first child; the optic has no sibling */
  make_unit(CAMERA, 1, object_of(RIG), (50u << 16) | 2);
  make_unit(SLEEVE, 8, object_of(RIG), (11u << 16) | 2);
  make_unit(GLOVE, 8, object_of(RIG), (13u << 16) | 2);
  make_unit(BODY_SLEEVE, 8, object_of(BODY), (20u << 16) | 2);
  make_unit(LOOSE_SLEEVE, 8, object_of(RIG), (31u << 16) | 2); /* a child of the rig whose external array is not the rig's */
  p64(object_of(LOOSE_SLEEVE) + 0x78, worlds_of(BODY));
}

/* ---- the engine's two functions ---- */
enum { CALLS = 1 << 17 };
static struct { uint32_t unit, node; bool update; } calls[CALLS];
static unsigned call_count, sets, updates, fault_set_at;
static uint32_t evaluates; /* the unit whose World.update_unit evaluates its nodes (0: none; the fake engine otherwise leaves the worlds as the test put them) */
static bool evaluates_rig, evaluates_glove; /* round 67: World.update_unit evaluates the rig (its own links) and the glove (on the rig's worlds) */
/* round 73: World.update_unit evaluates the gun's units (each on its parent's worlds); cascades_rig: an update of the rig also
 * evaluates the gun hanging on it, but not the gun's own attachments (the float's mechanism, as the fake models it) */
static bool evaluates_tree, cascades_rig, evaluates_body;
static TfpCameraDrawSample vault_camera;
static bool vault_fixture;
enum { LOOSE_GRIP = 602 };
static bool camera_sample(uint32_t camera, TfpCameraDrawSample *out) {
  if (!vault_fixture || camera != CAMERA) return false;
  *out = vault_camera;
  return true;
}
/* world = local x parent's world for each node linked inside the unit (kind 1, an earlier node) or to its external array (kind 2) */
static void evaluate_all(uint32_t unit) {
  uint32_t nodes, links[TFP_GRAFT_BODY_NODES];
  uint64_t external = 0;
  CHECK(read_fake(&f, object_of(unit) + 0x70, &nodes, 4) && nodes <= TFP_GRAFT_BODY_NODES && read_fake(&f, links_of(unit), links, nodes * 4));
  CHECK(read_fake(&f, object_of(unit) + 0x78, &external, 8));
  for (uint32_t i = 0; i < nodes; i++) {
    const uint32_t kind = links[i] & 65535, parent = links[i] >> 16;
    if (!(kind == 1 && parent < i) && !(kind == 2 && external)) continue;
    TfpGraftLocal local;
    TfpGraftMatrix p;
    CHECK(read_fake(&f, locals_of(unit) + i * 64, &local, 64) && read_fake(&f, (kind == 1 ? worlds_of(unit) : external) + parent * 64, &p, 64));
    const TfpGraftMatrix l = tfp_graft_local_matrix(&local), w = tfp_graft_product(&l, &p);
    put(worlds_of(unit) + i * 64, &w, 64);
  }
}
static bool is_executable(void *user, uint64_t at) {
  (void)user;
  return at != not_executable && (at == SET || at == UPDATE || at == FOREIGN_SET || at == FOREIGN_UPDATE);
}
static bool set_local(void *user, uint64_t function, uint32_t unit, uint32_t node, const TfpGraftLocal *local) {
  (void)user;
  CHECK(function == SET && node < TFP_GRAFT_RIG_NODES &&
        (unit == PRIVATE_ARMS || (node != TFP_GRAFT_RIG_EYE && (node != TFP_GRAFT_RIG_ROOT || vault_fixture))) && call_count < CALLS);
  if (fault_set_at && sets + 1 == fault_set_at) return false;
  calls[call_count].unit = unit, calls[call_count].node = node, calls[call_count++].update = false;
  sets++;
  put(locals_of(unit) + node * 64, local, 64); /* the engine writes the whole record */
  return true;
}
static bool update_unit(void *user, uint64_t function, uint64_t world, uint32_t unit) {
  (void)user;
  CHECK(function == UPDATE && world == WORLD && call_count < CALLS);
  calls[call_count].unit = unit, calls[call_count].node = 0, calls[call_count++].update = true;
  updates++;
  if ((evaluates_rig && unit == RIG) || (evaluates_glove && unit == GLOVE)) evaluate_all(unit);
  if (evaluates_body && unit == BODY) evaluate_all(unit);
  if (evaluates_tree && (unit == GUN || unit == 603 /* FOREGRIP */ || unit == OPTIC || unit == LOOSE_GRIP)) evaluate_all(unit);
  if (cascades_rig && unit == RIG) evaluate_all(GUN);
  if (unit == PRIVATE_ARMS) { /* round 82: the private arms are linked to nothing: each root's world is its local, then the rest */
    TfpGraftLocal local;
    CHECK(read_fake(&f, locals_of(unit), &local, 64));
    const TfpGraftMatrix l = tfp_graft_local_matrix(&local);
    put(worlds_of(unit), &l, 64);
    evaluate_all(unit);
  }
  if (evaluates == unit) { /* the engine's evaluation, for that unit's nodes with a parent in it: world = local x parent's world */
    uint32_t nodes, links[16];
    CHECK(read_fake(&f, object_of(unit) + 0x70, &nodes, 4) && nodes <= 16 && read_fake(&f, links_of(unit), links, nodes * 4));
    for (uint32_t i = 1; i < nodes; i++) {
      if ((links[i] & 65535) != 1 || links[i] >> 16 >= i) continue;
      TfpGraftLocal local;
      TfpGraftMatrix parent;
      CHECK(read_fake(&f, locals_of(unit) + i * 64, &local, 64) && read_fake(&f, worlds_of(unit) + (links[i] >> 16) * 64, &parent, 64));
      const TfpGraftMatrix l = tfp_graft_local_matrix(&local), w = tfp_graft_product(&l, &parent);
      put(worlds_of(unit) + i * 64, &w, 64);
    }
  }
  return true;
}
static void forget_calls(void) { call_count = sets = updates = 0; }
static TfpArmDriveStats stats(void) { TfpArmDriveStats s; tfp_arm_drive_stats(&s); return s; }
static void rig_locals(TfpGraftLocal out[TFP_GRAFT_RIG_NODES]) { CHECK(read_fake(&f, locals_of(RIG), out, TFP_GRAFT_RIG_NODES * 64)); }
static void fresh(void) {
  world_setup();
  tfp_arm_drive_reset_for_tests();
  const TfpArmDriveHost host = {
    .memory = memory, .executable = is_executable, .set_local = set_local,
    .update_unit = update_unit, .camera_sample = camera_sample,
  };
  tfp_arm_drive_set_host(&host);
  forget_calls();
  fault_set_at = 0, not_executable = 0, evaluates = 0, evaluates_rig = evaluates_glove = evaluates_tree = cascades_rig = false;
  evaluates_body = false;
  vault_fixture = false;
}

static TfpGraftMatrix vault_world(uint32_t unit, uint32_t node) {
  TfpGraftMatrix matrix;
  CHECK(read_fake(&f, worlds_of(unit) + node * 64, &matrix, sizeof matrix));
  return matrix;
}

static void vault_setup(bool animated) {
  fresh();
  vault_fixture = true;
  evaluates_rig = evaluates_tree = evaluates_glove = true;
  n32(links_of(GUN) + 4, 1); /* the optic's mount follows the receiver */
  evaluate_all(RIG);
  evaluate_all(GUN);
  evaluate_all(OPTIC);
  evaluate_all(GLOVE);
  tfp_arm_drive_set(animated, true, 0);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik_alone(!animated);
  tfp_arm_drive_set_early_point(true);
  tfp_arm_drive_set_vault_mount(true, true);
  const TfpGraftMatrix eye = vault_world(RIG, TFP_GRAFT_RIG_EYE);
  put(worlds_of(CAMERA), &eye, sizeof eye);
  vault_camera = (TfpCameraDrawSample){.sequence = 1, .tick_ms = 1000, .camera_unit = CAMERA, .mask = 0x20};
  memcpy(vault_camera.shown, eye.values + 12, 12);
  memcpy(vault_camera.wanted, vault_camera.shown, 12);
}

static void test_vault_mount(bool animated) {
  vault_setup(animated);
  tfp_arm_drive_set_vault_mount(false, true);
  const TfpGraftMatrix eye = vault_world(RIG, TFP_GRAFT_RIG_EYE);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  vault_camera.mask = 0;
  vault_camera.tick_ms += 8, ++vault_camera.sequence;
  CHECK(!tfp_arm_drive_render(WORLD, true));

  /* The game re-seats both units after forwarding the previous eye. */
  TfpGraftMatrix origin = vault_world(RIG, 0);
  origin.values[14] -= .1f;
  put(worlds_of(RIG), &origin, sizeof origin);
  evaluate_all(RIG);
  evaluate_all(GUN);
  evaluate_all(OPTIC);
  evaluate_all(GLOVE);
  const TfpGraftMatrix raw_eye = vault_world(RIG, TFP_GRAFT_RIG_EYE), rifle = vault_world(GUN, 0);
  const TfpGraftMatrix sight = vault_world(OPTIC, 0), glove = vault_world(GLOVE, 0);
  const TfpGraftMatrix left = vault_world(RIG, 13), right = vault_world(RIG, 34);
  put(worlds_of(CAMERA), &raw_eye, sizeof raw_eye);
  vault_camera.tick_ms += 8, ++vault_camera.sequence;
  CHECK(!tfp_arm_drive_render(WORLD, true) && !stats().owned);

  /* The next camera draw actually keeps the lifted eye. Move the visible branch now. */
  put(worlds_of(CAMERA), &eye, sizeof eye);
  memcpy(vault_camera.wanted, raw_eye.values + 12, 12);
  vault_camera.tick_ms += 8, ++vault_camera.sequence;
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().owned == 1 && !tfp_arm_drive_keep_written());
  CHECK(fabsf(vault_world(GUN, 0).values[14] - rifle.values[14] - .1f) < .0001f);
  CHECK(fabsf(vault_world(OPTIC, 0).values[14] - sight.values[14] - .1f) < .0001f);
  CHECK(fabsf(vault_world(GLOVE, 0).values[14] - glove.values[14] - .1f) < .0001f);
  CHECK(fabsf(vault_world(RIG, 13).values[14] - left.values[14] - .1f) < .0001f);
  CHECK(fabsf(vault_world(RIG, 34).values[14] - right.values[14] - .1f) < .0001f);
  CHECK(vault_world(RIG, TFP_GRAFT_RIG_EYE).values[14] == raw_eye.values[14]);
  CHECK(vault_world(CAMERA, 0).values[14] == eye.values[14]);
  tfp_arm_drive_after_render();
  CHECK(!tfp_arm_drive_held() && stats().owned == 0);
  CHECK(vault_world(GUN, 0).values[14] == rifle.values[14] && vault_world(OPTIC, 0).values[14] == sight.values[14]);
  CHECK(vault_world(GLOVE, 0).values[14] == glove.values[14]);
  CHECK(vault_world(RIG, 13).values[14] == left.values[14] && vault_world(RIG, 34).values[14] == right.values[14]);
}

static void test_vault_turn(bool animated, unsigned frame_ms) {
  vault_setup(animated);
  tfp_arm_drive_set_vault_mount(true, false);
  make_unit(LOOSE_GRIP, 2, object_of(RIG), (1u << 16) | 2);
  p64(object_of(LOOSE_GRIP) + 0x78, worlds_of(GUN));
  p64(object_of(RIG) + 0x1d8, object_of(LOOSE_GRIP));
  evaluate_all(LOOSE_GRIP);
  uintptr_t controls;
  CHECK(read_fake(&f, memory.game + FP_CONTROLLER, &controls, sizeof controls));
  const unsigned root = TFP_GRAFT_RIG_ROOT;
  const TfpGraftMatrix prior_root = vault_world(RIG, root);
  const TfpGraftMatrix prior_rifle = vault_world(GUN, 0);
  const TfpGraftMatrix prior_optic = vault_world(OPTIC, 0);
  const TfpGraftMatrix prior_grip = vault_world(LOOSE_GRIP, 0);
  const TfpGraftMatrix prior_glove = vault_world(GLOVE, 0);
  const TfpGraftMatrix prior_left = vault_world(RIG, 13), prior_right = vault_world(RIG, 34);
  const TfpGraftMatrix prior_eye = vault_world(RIG, TFP_GRAFT_RIG_EYE), camera = vault_world(CAMERA, 0);
  tfp_arm_drive_set_rest(1000, TFP_ARM_REST_NONE, 0);
  n32(controls, 0x20);
  CHECK(!tfp_arm_drive_render(WORLD, true));

  /* The raw presentation root snaps around its own origin as the vault ends.
   * The forwarded sample still has the previous frame's vault mask. */
  TfpGraftLocal original;
  CHECK(read_fake(&f, locals_of(RIG) + root * 64, &original, sizeof original));
  const TfpGraftLocal game = tfp_graft_bend_z(original, 24.2f);
  put(locals_of(RIG) + root * 64, &game, sizeof game);
  evaluate_all(RIG);
  evaluate_all(GUN);
  evaluate_all(OPTIC);
  evaluate_all(GLOVE);
  evaluate_all(LOOSE_GRIP);
  const TfpGraftMatrix game_root = vault_world(RIG, root), game_rifle = vault_world(GUN, 0);
  const TfpGraftMatrix game_grip = vault_world(LOOSE_GRIP, 0);
  CHECK(memcmp(&prior_grip, &game_grip, sizeof game_grip) != 0);
  n32(controls, 0);
  tfp_arm_drive_set_rest(1000 + frame_ms, TFP_ARM_REST_NONE, 0);
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().owned == 1);
  const TfpGraftMatrix prior[] = {prior_root, prior_rifle, prior_optic, prior_glove, prior_grip, prior_left, prior_right, prior_eye, camera};
  const TfpGraftMatrix shown[] = {vault_world(RIG, root), vault_world(GUN, 0), vault_world(OPTIC, 0), vault_world(GLOVE, 0), vault_world(LOOSE_GRIP, 0),
                                  vault_world(RIG, 13), vault_world(RIG, 34), vault_world(RIG, TFP_GRAFT_RIG_EYE), vault_world(CAMERA, 0)};
  for (unsigned n = 0; n < sizeof prior / sizeof prior[0]; ++n)
    for (unsigned i = 0; i < 16; ++i) CHECK(fabsf(prior[n].values[i] - shown[n].values[i]) < .0001f);
  tfp_arm_drive_after_render();
  const TfpGraftMatrix restored = vault_world(GUN, 0);
  CHECK(!memcmp(&restored, &game_rifle, sizeof restored));
  const TfpGraftMatrix restored_grip = vault_world(LOOSE_GRIP, 0);
  CHECK(!memcmp(&restored_grip, &game_grip, sizeof restored_grip));

  float last = 0;
  for (unsigned ms = frame_ms; ms < 120; ms += frame_ms) {
    tfp_arm_drive_set_rest(1000 + frame_ms + ms, TFP_ARM_REST_NONE, 0);
    CHECK(tfp_arm_drive_render(WORLD, true) && stats().owned == 1);
    const TfpGraftMatrix root_now = vault_world(RIG, root);
    const TfpGraftMatrix moved = tfp_graft_relative(&root_now, &prior_root);
    const float fraction = fabsf(moved.values[1]);
    CHECK(fraction > last && fraction < sinf(24.2f * .017453293f));
    last = fraction;
    tfp_arm_drive_after_render();
  }
  tfp_arm_drive_set_rest(1000 + frame_ms + 120, TFP_ARM_REST_NONE, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true) && !stats().owned);
  const TfpGraftMatrix finished = vault_world(RIG, root);
  CHECK(!memcmp(&finished, &game_root, sizeof finished));
}

static void test_vault_turn_gates(void) {
  const TfpGraftMatrix turn = tfp_graft_local_matrix(&(TfpGraftLocal){
    .basis = {.91355f, .40674f, 0, -.40674f, .91355f, 0, 0, 0, 1}
  });
  TfpVaultTurn state = {0};
  TfpGraftMatrix out;
  CHECK(!tfp_vault_turn_step(&state, 1000, 0, &ID, &ID, &out));
  CHECK(!tfp_vault_turn_step(&state, 1008, 0, &turn, &ID, &out));
  CHECK(!tfp_vault_turn_step(&state, 1016, 0x20, &ID, &ID, &out));
  CHECK(!tfp_vault_turn_step(&state, 1024, 0, &turn, &turn, &out)); /* deliberate eye turn */
  CHECK(!tfp_vault_turn_step(&state, 1032, 0x20, &ID, &ID, &out));
  CHECK(!tfp_vault_turn_step(&state, 1040, 2, &ID, &ID, &out)); /* weapon swap */
  CHECK(!tfp_vault_turn_step(&state, 1048, 0, &turn, &ID, &out));
  CHECK(!tfp_vault_turn_step(&state, 1056, 0x20, &ID, &ID, &out));
  CHECK(!tfp_vault_turn_step(&state, 1156, 0, &turn, &ID, &out)); /* missed draws */
}

/* What the retired maths asks for: bound on the frame, the body's socket aligned to the rig's own socket
 * local on the first driven frame, then the pose of `body`, each joint blended from `base`. */
static TfpGraft bound_map(void) {
  TfpGraft map;
  CHECK(tfp_graft_bind(&map, bn, bl, fn, fl, body_now, rig_world));
  CHECK(tfp_graft_align(&map, body_now, &game_locals[TFP_GRAFT_RIG_SOCKET]));
  return map;
}
static void wanted(const TfpGraft *map, const TfpGraftMatrix *body, const TfpGraftLocal *base, float weight, TfpGraftLocal out[TFP_GRAFT_RIG_NODES]) {
  TfpGraftMatrix pose[TFP_GRAFT_JOINTS];
  CHECK(tfp_graft_pose(map, body, pose));
  memcpy(out, base, TFP_GRAFT_RIG_NODES * 64);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) CHECK(tfp_graft_mix(&base[map->fp[i]], &pose[i], weight, &out[map->fp[i]]));
}
static unsigned differing(const TfpGraftLocal *a, const TfpGraftLocal *b) {
  unsigned n = 0;
  for (unsigned i = 0; i < TFP_GRAFT_RIG_NODES; i++) n += memcmp(&a[i], &b[i], 48) != 0;
  return n;
}

static void test_off_and_idle(void) {
  fresh();
  const unsigned reads = f.reads;
  CHECK(!tfp_arm_drive_render(WORLD, true) && f.reads == reads && !call_count); /* switched off: not one read */
  tfp_arm_drive_set(true, false, 1);
  request(4); /* the head camera, not the native view */
  CHECK(!tfp_arm_drive_render(WORLD, true) && !call_count);
  TfpArmDriveStats s = stats();
  CHECK(s.idle == 1 && !s.frames && !s.refused && !s.binds && !s.owned);
  CHECK(!tfp_arm_drive_held() && tfp_arm_drive_release());
}

/* Leaving the native view (the camera request is no longer kind 6) with joints written: the game's values go
 * back on that primary render, everything is refreshed, nothing is held, and it is not a refusal. Back in the
 * native view the map is bound again from nothing. */
static void test_leave_native_view(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 1 && stats().owned > 30);
  forget_calls();
  request(4);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  TfpArmDriveStats s = stats();
  CHECK(!memcmp(now, game_locals, sizeof now) && s.owned == 0 && s.restores == 1 && s.idle == 1 && !s.refused && s.frames == 1 && !tfp_arm_drive_held());
  CHECK(sets > 30 && updates == 5 && calls[sets].unit == RIG && calls[sets + 1].unit == SLEEVE && calls[sets + 2].unit == GLOVE &&
        calls[sets + 3].unit == GUN && calls[sets + 4].unit == OPTIC);
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true) && !call_count && stats().idle == 2 && stats().restores == 1); /* still away: nothing more */
  request(6);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  s = stats();
  CHECK(s.frames == 2 && s.binds == 2 && s.owned > 30 && !s.refused);
}

/* Putting back keeps what the game wrote after this mod's write: one joint's X position and another joint's
 * whole basis, written by the game's animation between the driven frame and the put-back, stay; every other
 * value is the one saved before the write. The three ways out: switched off, release, after the draw. */
static void test_put_back_keeps_game_writes(void) {
  for (int way = 0; way < 3; way++) {
    TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES], expected[TFP_GRAFT_RIG_NODES];
    fresh();
    tfp_arm_drive_set(true, way == 2, 1);
    const TfpGraft map = bound_map();
    wanted(&map, body_now, game_locals, 1, want);
    CHECK(want[20].position[0] != game_locals[20].position[0] && memcmp(want[30].basis, game_locals[30].basis, 36));
    CHECK(tfp_arm_drive_render(WORLD, true) == (way == 2));
    rig_locals(now);
    CHECK(!memcmp(now, want, sizeof now));
    /* the game writes */
    const float x = game_locals[20].position[0] + .25f;
    const TfpGraftLocal turned = tfp_graft_bend_z(game_locals[30], 15);
    CHECK(x != want[20].position[0] && memcmp(turned.basis, want[30].basis, 36) && memcmp(turned.basis, game_locals[30].basis, 36));
    put(locals_of(RIG) + 20 * 64 + 36, &x, 4);
    put(locals_of(RIG) + 30 * 64, turned.basis, 36);
    memcpy(expected, game_locals, sizeof expected);
    expected[20].position[0] = x;
    memcpy(expected[30].basis, turned.basis, 36);
    forget_calls();
    if (way == 0) {
      tfp_arm_drive_set(false, false, 1);
      CHECK(!tfp_arm_drive_render(WORLD, true));
    } else if (way == 1) {
      CHECK(tfp_arm_drive_release());
    } else {
      tfp_arm_drive_after_render();
    }
    rig_locals(now);
    CHECK(!memcmp(now, expected, sizeof now) && stats().owned == 0 && stats().restores == 1 && sets > 30 && updates == 5);
  }
}

static void test_drive(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, false, 1);
  const TfpGraft map = bound_map();
  wanted(&map, body_now, game_locals, 1, want);
  const unsigned changed = differing(want, game_locals);
  CHECK(changed > 30); /* the recorded body is not in the rig's pose */

  /* frame 1: every joint that differs is written with the retired maths' value, bit for bit; then the rig, the
   * sleeve and glove on this rig, the gun and its stale optic are refreshed, in that order */
  CHECK(!tfp_arm_drive_render(WORLD, true)); /* accepted behaviour: nothing to do after the draw */
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now));
  TfpArmDriveStats s = stats();
  CHECK(s.frames == 1 && s.binds == 1 && s.joints == changed && sets == changed && s.owned == changed && !s.refused && !s.restores);
  CHECK(updates == 5 && s.pieces == 4);
  for (unsigned i = 0; i < changed; i++) CHECK(!calls[i].update && calls[i].unit == RIG && (i == 0 || calls[i].node > calls[i - 1].node || calls[i].node == 8));
  CHECK(calls[changed].update && calls[changed].unit == RIG && calls[changed + 1].unit == SLEEVE && calls[changed + 2].unit == GLOVE &&
        calls[changed + 3].unit == GUN && calls[changed + 4].unit == OPTIC);
  CHECK(tfp_arm_drive_held() != NULL);

  /* frame 2, nothing moved: nothing is written and nothing refreshed */
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true) && !call_count);
  s = stats();
  CHECK(s.frames == 2 && s.binds == 1 && s.joints == changed && s.pieces == 4);

  /* frame 3: the body moved, and the game's animation rewrote one joint (the rig's own recoil, say) */
  put(worlds_of(BODY), body_later, sizeof body_later);
  TfpGraftLocal game = game_locals[20];
  game.position[0] += .01f, game.basis[0] = game_locals[20].basis[0];
  TfpGraftLocal rewritten[TFP_GRAFT_RIG_NODES];
  memcpy(rewritten, game_locals, sizeof rewritten);
  rewritten[20].position[0] = game.position[0];
  put(locals_of(RIG) + 20 * 64 + 36, &game.position[0], 4); /* the game wrote X only */
  wanted(&map, body_later, rewritten, 1, want);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && sets > 0 && stats().binds == 1);

  /* weight 0: the game's own locals come back, all of them, the rewritten X included; the tail never changed */
  forget_calls();
  tfp_arm_drive_set(true, false, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, rewritten, sizeof now) && sets > 30);
  /* half way: the blend of the game's local and the pose */
  tfp_arm_drive_set(true, false, .5f);
  wanted(&map, body_later, rewritten, .5f, want);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && differing(now, rewritten) > 30);

  /* switched off: the next primary render puts the game's values back, refreshes, and holds nothing */
  forget_calls();
  tfp_arm_drive_set(false, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  s = stats();
  CHECK(!memcmp(now, rewritten, sizeof now) && s.owned == 0 && s.restores == 1 && !tfp_arm_drive_held());
  CHECK(sets > 30 && updates == 5 && calls[sets].unit == RIG && calls[sets + 3].unit == GUN);
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true) && !call_count && tfp_arm_drive_release());
}

/* An optic the renderer has already put where the gun's node is: not refreshed again. */
static void test_current_optic(void) {
  fresh();
  { const float on = 0; put(worlds_of(OPTIC) + 48, &on, 4); }
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true) && updates == 4 && stats().pieces == 3 && calls[sets + 3].unit == GUN);
}

static void test_weight_zero_from_rest(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, false, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true) && !call_count);
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now) && stats().frames == 1 && stats().owned == 0);
}

/* Putting back writes only the joints that do not hold the game's value already; the rig is refreshed all the same. */
static void test_release_writes_differences(void) {
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  tfp_arm_drive_set(true, false, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().owned > 30); /* every joint again holds the game's value, written by this mod */
  forget_calls();
  tfp_arm_drive_set(false, false, 1);
  CHECK(tfp_arm_drive_release() && sets == 0 && updates == 5 && stats().owned == 0 && stats().restores == 1);
}

static void test_restore_after_draw(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, true, 1);
  const TfpGraft map = bound_map();
  wanted(&map, body_now, game_locals, 1, want);
  for (int frame = 0; frame < 3; frame++) {
    forget_calls();
    CHECK(tfp_arm_drive_render(WORLD, true)); /* the caller forwards the draw, then: */
    rig_locals(now);
    CHECK(!memcmp(now, want, sizeof now) && stats().owned > 30);
    const unsigned written = sets;
    tfp_arm_drive_after_render();
    rig_locals(now);
    CHECK(!memcmp(now, game_locals, sizeof now) && stats().owned == 0 && sets == 2 * written && updates == 10);
  }
  CHECK(stats().frames == 3 && stats().restores == 3 && stats().binds == 1 && !tfp_arm_drive_held());
  tfp_arm_drive_after_render(); /* with nothing to put back: nothing */
  CHECK(stats().restores == 3);
}

static void test_bend(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  fresh();
  n32(names_of(BODY) + 50 * 4, 0x12345678); /* the body is ignored: a body the map cannot bind does not matter */
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_bend(true);
  memcpy(want, game_locals, sizeof want);
  want[10] = tfp_graft_bend_z(game_locals[10], 70);
  CHECK(fn[10] == TFP_GRAFT_NAME_L_SHOULDER);
  for (int frame = 0; frame < 3; frame++) { /* 70 degrees from the game's own value every frame, not 70 more each frame */
    CHECK(!tfp_arm_drive_render(WORLD, true));
    rig_locals(now);
    CHECK(!memcmp(now, want, sizeof now));
  }
  TfpArmDriveStats s = stats();
  CHECK(s.frames == 3 && s.joints == 1 && sets == 1 && calls[0].node == 10 && s.owned == 1 && s.pieces == 4 && updates == 5);
  tfp_arm_drive_set(false, false, 1);
  CHECK(tfp_arm_drive_release());
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now));
}

/* One refusal: `break_it` makes a proof fail on a driven rig. The frame is not driven, the reason is named, the
 * game's values are back (or, for a fault in the engine's own function, still held and named as held), and when
 * `mend_it` has undone the damage the next frame binds again from nothing. */
static void refusal(const char *name, uint32_t reason, void (*break_it)(void), void (*mend_it)(void), bool can_restore) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 1 && stats().owned > 30);
  break_it();
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  TfpArmDriveStats s = stats();
  if (s.frames != 1 || s.refused != 1 || s.reason != reason)
    fprintf(stderr, "%s: frames %llu refused %llu reason %s\n", name, (unsigned long long)s.frames, (unsigned long long)s.refused, tfp_arm_drive_reason_name(s.reason));
  CHECK(s.frames == 1 && s.refused == 1 && s.reason == reason && strcmp(tfp_arm_drive_reason_name(reason), "?"));
  rig_locals(now);
  if (can_restore) CHECK(!memcmp(now, game_locals, sizeof now) && s.owned == 0 && !tfp_arm_drive_held());
  else CHECK(s.owned > 30 && tfp_arm_drive_held());
  if (!mend_it) return;
  mend_it();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  s = stats();
  CHECK(s.frames == 2 && s.binds == 2 && s.owned > 30);
}
static void break_snapshot(void) { n32(CTX + 0x200 + 8, 202); }  /* the request names another weapon */
static void mend_snapshot(void) { n32(CTX + 0x200 + 8, 201); }
static void break_ragdoll(void) { const uint8_t v = 0x10; put(AVATAR + 0x547844, &v, 1); }
static void mend_ragdoll(void) { const uint8_t v = 0; put(AVATAR + 0x547844, &v, 1); }
static void break_resource(void) { n32(object_of(RIG) + 0x358, 1); }
static void mend_resource(void) { n32(object_of(RIG) + 0x358, 0x3ca08bed); }
static void break_world(void) { p64(object_of(BODY) + 0x18, WORLD + 0x1000); }
static void mend_world(void) { p64(object_of(BODY) + 0x18, WORLD); }
static void break_weapon(void) { n32(links_of(GUN), (9u << 16) | 2); }
static void mend_weapon(void) { n32(links_of(GUN), (8u << 16) | 2); }
static void break_camera(void) { p64(object_of(CAMERA) + 0x1d0, object_of(BODY)); } /* the camera hangs on the body: another camera kind's link */
static void mend_camera(void) { p64(object_of(CAMERA) + 0x1d0, object_of(RIG)); }
static void break_names(void) { n32(names_of(BODY) + 4, fn[20]); } /* an arm joint's name twice on the body: seen only when binding again */
static void break_body_pose(void) { const float scale = 3; put(worlds_of(BODY), &scale, 4); }
static void mend_body_pose(void) { put(worlds_of(BODY), body_now, 4); }
static void move_body(void) { put(worlds_of(BODY), body_later, sizeof body_later); }
static void break_tree(void) { move_body(); p64(object_of(OPTIC) + 0x1e0, object_of(OPTIC)); } /* the gun's child list loops; seen when a joint is to be written */
static void mend_tree(void) { p64(object_of(OPTIC) + 0x1e0, 0); }
static void break_api(void) { p64(memory.exe + 0x27c8f10 + 0x60, FOREIGN_SET); }  /* another mod holds UnitAPI+0x60 */
static void mend_api(void) { p64(memory.exe + 0x27c8f10 + 0x60, SET); }
static void break_setter_fault(void) { move_body(); fault_set_at = 3; }
/* one condition of each proof at a time */
static void break_camera_link(void) { n32(links_of(CAMERA), (49u << 16) | 2); } /* on the rig, but not on its eye */
static void mend_camera_link(void) { n32(links_of(CAMERA), (50u << 16) | 2); }
static void break_gun_parent(void) { p64(object_of(GUN) + 0x1d0, object_of(BODY)); } /* the link and the external array as before */
static void mend_gun_parent(void) { p64(object_of(GUN) + 0x1d0, object_of(RIG)); }
static void break_gun_external(void) { p64(object_of(GUN) + 0x78, worlds_of(BODY)); }
static void mend_gun_external(void) { p64(object_of(GUN) + 0x78, worlds_of(RIG)); }
static void break_rig_world(void) { p64(object_of(RIG) + 0x18, WORLD + 0x1000); }
static void mend_rig_world(void) { p64(object_of(RIG) + 0x18, WORLD); }
static void break_gun_world(void) { p64(object_of(GUN) + 0x18, WORLD + 0x1000); }
static void mend_gun_world(void) { p64(object_of(GUN) + 0x18, WORLD); }
static void break_rig_count(void) { n32(object_of(RIG) + 0x70, 62); }
static void mend_rig_count(void) { n32(object_of(RIG) + 0x70, TFP_GRAFT_RIG_NODES); }
static void break_socket_name(void) { n32(names_of(RIG) + 8 * 4, fn[8] ^ 1); }
static void mend_socket_name(void) { n32(names_of(RIG) + 8 * 4, fn[8]); }
static void break_eye_name(void) { n32(names_of(RIG) + 50 * 4, fn[50] ^ 1); }
static void mend_eye_name(void) { n32(names_of(RIG) + 50 * 4, fn[50]); }
static void break_set_code(void) { const uint8_t b = 0x49; put(SET + 20, &b, 1); }   /* the last pinned byte */
static void mend_set_code(void) { const uint8_t b = 0xfa; put(SET + 20, &b, 1); }
static void break_update_code(void) { const uint8_t b = 0xfe; put(UPDATE + 31, &b, 1); }
static void mend_update_code(void) { const uint8_t b = 0xff; put(UPDATE + 31, &b, 1); }
static void break_set_executable(void) { not_executable = SET; }
static void break_update_executable(void) { not_executable = UPDATE; }
static void mend_executable(void) { not_executable = 0; }
static void break_world_api(void) { p64(memory.exe + 0x27cab40 + 0x100, FOREIGN_UPDATE); } /* another mod holds WorldAPI+0x100 */
static void mend_world_api(void) { p64(memory.exe + 0x27cab40 + 0x100, UPDATE); }

static void test_refusals(void) {
  refusal("snapshot", TFP_ARM_SNAPSHOT, break_snapshot, mend_snapshot, true);
  refusal("ragdoll", TFP_ARM_RAGDOLL, break_ragdoll, mend_ragdoll, true);
  refusal("rig resource", TFP_ARM_UNITS, break_resource, mend_resource, true);
  refusal("world", TFP_ARM_WORLD, break_world, mend_world, true);
  refusal("weapon", TFP_ARM_WEAPON, break_weapon, mend_weapon, true);
  refusal("camera", TFP_ARM_CAMERA, break_camera, mend_camera, true);
  refusal("body pose", TFP_ARM_POSE, break_body_pose, mend_body_pose, true);
  refusal("weapon tree", TFP_ARM_TREE, break_tree, mend_tree, true);
  refusal("api", TFP_ARM_API, break_api, mend_api, false); /* without the proven setter nothing can be written back yet */
  refusal("fault", TFP_ARM_FAULT, break_setter_fault, NULL, false);
  refusal("camera link", TFP_ARM_CAMERA, break_camera_link, mend_camera_link, true);
  refusal("gun parent", TFP_ARM_WEAPON, break_gun_parent, mend_gun_parent, true);
  refusal("gun external array", TFP_ARM_WEAPON, break_gun_external, mend_gun_external, true);
  refusal("rig world", TFP_ARM_WORLD, break_rig_world, mend_rig_world, false); /* a rig in another world is not written, not even back */
  refusal("gun world", TFP_ARM_WORLD, break_gun_world, mend_gun_world, true);
  refusal("rig node count", TFP_ARM_UNITS, break_rig_count, mend_rig_count, true);
  refusal("socket name", TFP_ARM_UNITS, break_socket_name, mend_socket_name, true);
  refusal("eye name", TFP_ARM_UNITS, break_eye_name, mend_eye_name, true);
  refusal("setter bytes", TFP_ARM_API, break_set_code, mend_set_code, false);
  refusal("update bytes", TFP_ARM_API, break_update_code, mend_update_code, false);
  refusal("setter not executable", TFP_ARM_API, break_set_executable, mend_executable, false);
  refusal("update not executable", TFP_ARM_API, break_update_executable, mend_executable, false);
  refusal("world api", TFP_ARM_API, break_world_api, mend_world_api, false);

  /* not the game thread: nothing is read, nothing written, nothing released */
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  const unsigned reads = f.reads;
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, false) && f.reads == reads && !call_count);
  CHECK(stats().refused == 1 && stats().reason == TFP_ARM_THREAD && stats().owned > 30);

  /* a held value is put back once the proof returns (the API slot again holds the pinned setter) */
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  break_api();
  CHECK(!tfp_arm_drive_render(WORLD, true) && tfp_arm_drive_held() && !tfp_arm_drive_release());
  mend_api();
  tfp_arm_drive_set(false, false, 1);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held() && stats().owned == 0);
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now));

  /* names are read when binding only: a changed name on a bound body changes nothing until the units change */
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  break_names();
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 2);
  break_camera(); /* a failed proof drops the binding */
  CHECK(!tfp_arm_drive_render(WORLD, true));
  mend_camera();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(stats().frames == 2 && stats().refused == 2 && stats().reason == TFP_ARM_BIND && stats().binds == 1 && stats().owned == 0);
}

/* The rig unit is replaced (a weapon change makes a new one): the old pointers are never used again. */
static void test_rebind_on_new_units(void) {
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().binds == 1 && stats().owned > 30);
  /* the old rig's generation moves on; the avatar row names a new rig holding the same recorded pose */
  { const uint8_t generation = 1; put(REGISTRY + 0x1000 + RIG, &generation, 1); }
  make_unit(NEW_RIG, TFP_GRAFT_RIG_NODES, 0, 0);
  put(names_of(NEW_RIG), fn, sizeof fn), put(links_of(NEW_RIG), fl, sizeof fl), put(worlds_of(NEW_RIG), rig_world, sizeof rig_world);
  put(locals_of(NEW_RIG), game_locals, sizeof game_locals);
  { const uint64_t resource = UINT64_C(0xd0cf4d493ca08bed); put(object_of(NEW_RIG) + 0x358, &resource, 8); }
  n32(AVATAR + FP_AVATAR_RIG, NEW_RIG);
  p64(object_of(GUN) + 0x1d0, object_of(NEW_RIG)), p64(object_of(GUN) + 0x78, worlds_of(NEW_RIG));
  p64(object_of(CAMERA) + 0x1d0, object_of(NEW_RIG));
  p64(object_of(SLEEVE) + 0x1d0, object_of(NEW_RIG)), p64(object_of(SLEEVE) + 0x78, worlds_of(NEW_RIG));
  TfpGraftLocal old[TFP_GRAFT_RIG_NODES], now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  rig_locals(old);
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  TfpArmDriveStats s = stats();
  CHECK(s.frames == 2 && s.binds == 2 && !s.refused);
  for (unsigned i = 0; i < call_count; i++) CHECK(calls[i].unit != RIG && calls[i].unit != GLOVE); /* the glove still hangs on the retired rig */
  rig_locals(now);
  CHECK(!memcmp(now, old, sizeof now)); /* the retired unit's memory is not touched */
  const TfpGraft map = bound_map();
  wanted(&map, body_now, game_locals, 1, want);
  CHECK(read_fake(&f, locals_of(NEW_RIG), now, sizeof now) && !memcmp(now, want, sizeof now));
  CHECK(updates == 4 && calls[sets].unit == NEW_RIG && calls[sets + 1].unit == SLEEVE && calls[sets + 2].unit == GUN);
}

/* The action hold (tfp_arm_drive_set_hold): the gun may leave the rig or be gone; the binding and its entry
 * alignment stay; the gun's units are not refreshed while it is away; the game's values go back after every draw. */
static void gun_dead(void) { const uint8_t generation = 1; put(REGISTRY + 0x1000 + GUN, &generation, 1); }
static void gun_alive(void) { const uint8_t generation = 0; put(REGISTRY + 0x1000 + GUN, &generation, 1); }
static void test_hold(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  TfpArmDriveProbe probe;
  fresh();
  tfp_arm_drive_set(true, false, 1); /* the accepted path: values stay written */
  const TfpGraft map = bound_map();  /* the entry alignment: the socket as it was on the first driven frame */
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 1 && stats().binds == 1 && stats().owned > 30);
  tfp_arm_drive_probe(GUN, &probe);
  CHECK(probe.proven && !strcmp(probe.gun_parent, "rig") && probe.has_camera && probe.camera_parent_is_rig_eye && probe.has_eye && probe.has_rig_eye);
  CHECK(probe.rig_eye[0] == rig_world[50].values[12] && probe.rig_eye[2] == rig_world[50].values[14] && probe.eye[0] == 0);

  /* the hold begins with the gun still on the rig: driven as before, but the game's values go back after the draw */
  tfp_arm_drive_set_hold(true);
  move_body();
  wanted(&map, body_later, game_locals, 1, want);
  forget_calls();
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && stats().frames == 2 && stats().binds == 1);
  tfp_arm_drive_after_render();
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now) && stats().owned == 0 && !tfp_arm_drive_held());

  /* the gun goes to the body (a stow): not a refusal, the same binding, the gun's units are left alone */
  break_gun_parent();
  forget_calls();
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  TfpArmDriveStats s = stats();
  CHECK(!memcmp(now, want, sizeof now) && s.frames == 3 && s.binds == 1 && !s.refused);
  CHECK(updates == 3 && calls[sets].unit == RIG && calls[sets + 1].unit == SLEEVE && calls[sets + 2].unit == GLOVE);
  tfp_arm_drive_probe(GUN, &probe);
  CHECK(!strcmp(probe.gun_parent, "body"));
  forget_calls();
  tfp_arm_drive_after_render();
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now) && updates == 3 && stats().owned == 0);
  for (unsigned i = 0; i < call_count; i++) CHECK(calls[i].unit != GUN && calls[i].unit != OPTIC);

  /* the full snapshot fails (the request names another weapon than the hands hold): the player's serves */
  break_snapshot();
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().frames == 4 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  mend_snapshot();
  /* the gun's unit is gone altogether */
  gun_dead();
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().frames == 5 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  tfp_arm_drive_probe(GUN, &probe);
  CHECK(!strcmp(probe.gun_parent, "none"));
  gun_alive();
  /* its links say another socket: away as well */
  mend_gun_parent();
  break_weapon();
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().frames == 6 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  mend_weapon();

  /* the gun is back on the rig: its units are refreshed again; the alignment is still the entry's */
  forget_calls();
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && stats().frames == 7 && stats().binds == 1 && updates == 5 && calls[sets + 3].unit == GUN);
  tfp_arm_drive_after_render();
  /* the hold ends: the accepted path again, on the same binding */
  tfp_arm_drive_set_hold(false);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 8 && stats().binds == 1 && stats().owned > 30 && !stats().refused);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now));
  /* and without the hold a gun off the rig is the refusal it always was */
  break_gun_parent();
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().refused == 1 && stats().reason == TFP_ARM_WEAPON && stats().owned == 0);
  mend_gun_parent();

  /* what a hold does not excuse: a ragdoll, a camera that is not on the rig's eye, a rig in another world */
  static const struct { void (*break_it)(void), (*mend_it)(void); uint32_t reason; } still[] = {
    {break_ragdoll, mend_ragdoll, TFP_ARM_RAGDOLL}, {break_camera, mend_camera, TFP_ARM_CAMERA}, {break_world, mend_world, TFP_ARM_WORLD}};
  for (unsigned i = 0; i < sizeof still / sizeof *still; i++) {
    fresh();
    tfp_arm_drive_set(true, false, 1);
    tfp_arm_drive_set_hold(true);
    break_gun_parent();
    CHECK(tfp_arm_drive_render(WORLD, true) && stats().frames == 1 && stats().binds == 1); /* bound without the gun */
    tfp_arm_drive_after_render();
    still[i].break_it();
    CHECK(!tfp_arm_drive_render(WORLD, true) && stats().refused == 1 && stats().reason == still[i].reason && stats().owned == 0);
    still[i].mend_it();
  }
  /* empty hands from the start of a binding: the player's snapshot, no gun at all */
  fresh();
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_hold(true);
  break_snapshot();
  gun_dead();
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().frames == 1 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now) && !tfp_arm_drive_held());
  /* switched off entirely, the probe reads nothing it should not: no player, no answer */
  request(4);
  n32(CTX + 0x200 + 4, 999); /* the camera is not the local avatar's */
  tfp_arm_drive_probe(GUN, &probe);
  CHECK(!probe.proven && !probe.gun_parent && !probe.has_camera && !probe.has_eye);
}

/* The edge of an action. The tick runs before the game's update, so the first frame of an action is drawn before
 * the tick that sees it: the controller is not holding yet. "Ready" (a lease runs and the switch is on) is what the
 * arm drive has then; the gun leaving the rig in that frame must not cost the binding or its entry alignment. */
static void test_hold_edge(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, false, 1);
  const TfpGraft map = bound_map();
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 1 && stats().binds == 1);
  /* ready, the gun on the rig: nothing differs, the values stay written */
  tfp_arm_drive_set_hold_ready(true);
  move_body();
  wanted(&map, body_later, game_locals, 1, want);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 2 && stats().binds == 1 && stats().owned > 30);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now));
  /* the gun leaves, the controller has not seen it: driven on the same binding, and the values go back after this draw */
  break_gun_parent();
  forget_calls();
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && stats().frames == 3 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  rig_locals(now);
  CHECK(!memcmp(now, game_locals, sizeof now) && stats().owned == 0);
  for (unsigned i = 0; i < call_count; i++) CHECK(calls[i].unit != GUN && calls[i].unit != OPTIC);
  /* the next tick holds: the same binding, the entry's alignment */
  tfp_arm_drive_set_hold(true);
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && stats().frames == 4 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  /* the full snapshot failing on the edge frame is served by the player's as well */
  tfp_arm_drive_set_hold(false);
  break_snapshot();
  CHECK(tfp_arm_drive_render(WORLD, true) && stats().frames == 5 && stats().binds == 1 && !stats().refused);
  tfp_arm_drive_after_render();
  mend_snapshot();
  /* the gun is back and the controller resumed: the accepted path, the same binding */
  mend_gun_parent();
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 6 && stats().binds == 1 && stats().owned > 30 && !stats().refused);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now));
  /* no lease any more: a gun off the rig is the refusal it always was */
  tfp_arm_drive_set_hold_ready(false);
  break_gun_parent();
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().refused == 1 && stats().reason == TFP_ARM_WEAPON && stats().owned == 0);
  mend_gun_parent();
}

/* ---- the resting weapon pose (tfp_arm_drive_set_rest) ---- */
enum { GUN2 = 502, GUN3 = 503 };
static TfpGraftMatrix body_draw[TFP_GRAFT_BODY_NODES], body_crouch[TFP_GRAFT_BODY_NODES], body_sway[TFP_GRAFT_BODY_NODES];
/* The recorded body with its arms somewhere else in the frame they are seen in (the view's axes at the head): the
 * head moved, and everything turned about the view's own Z through the head, by the opposite angle (which is the
 * frame turned by `degrees`). Every joint keeps its relation to its parent. */
static void turned_about(const float *axis, const float *centre, float degrees, float *vector, bool point) {
  const float c = cosf(degrees * .01745329252f), s = sinf(degrees * .01745329252f);
  float v[3], cross[3], dot = 0;
  for (unsigned k = 0; k < 3; k++) v[k] = vector[k] - (point ? centre[k] : 0), dot += axis[k] * v[k];
  cross[0] = axis[1] * v[2] - axis[2] * v[1], cross[1] = axis[2] * v[0] - axis[0] * v[2], cross[2] = axis[0] * v[1] - axis[1] * v[0];
  for (unsigned k = 0; k < 3; k++) vector[k] = v[k] * c + cross[k] * s + axis[k] * dot * (1 - c) + (point ? centre[k] : 0);
}
static void displaced(float degrees, float x, float y, float z, TfpGraftMatrix *out) {
  unsigned head = 0;
  memcpy(out, body_now, sizeof body_now);
  for (unsigned i = 0; i < TFP_GRAFT_BODY_NODES; i++)
    if (bn[i] == TFP_GRAFT_NAME_HEAD) head = i;
  CHECK(head);
  out[head].values[12] += x, out[head].values[13] += y, out[head].values[14] += z;
  const float *axis = rig_world[TFP_GRAFT_RIG_ROOT].values + 8;
  float centre[3];
  memcpy(centre, out[head].values + 12, sizeof centre);
  for (unsigned i = 1; i < TFP_GRAFT_BODY_NODES; i++) {
    for (unsigned row = 0; row < 3; row++) turned_about(axis, centre, -degrees, out[i].values + 4 * row, false);
    turned_about(axis, centre, -degrees, out[i].values + 12, true);
  }
}
static void body_is(const TfpGraftMatrix *body) { put(worlds_of(BODY), body, sizeof body_now); }
static float apart_m(const TfpGraftLocal *a, const TfpGraftLocal *b) {
  float d = 0;
  for (unsigned i = 0; i < 3; i++) d += (a->position[i] - b->position[i]) * (a->position[i] - b->position[i]);
  return sqrtf(d);
}
static float apart_degrees(const TfpGraftLocal *a, const TfpGraftLocal *b) {
  float trace = 0;
  for (unsigned i = 0; i < 9; i++) trace += a->basis[i] * b->basis[i];
  const float c = (trace - 1) / 2;
  return acosf(c > 1 ? 1 : c < -1 ? -1 : c) * 57.29578f;
}
static uint64_t clock_ms;
static unsigned stance;
static uint32_t pose_key;
/* One tick and one primary render, 33 ms after the one before. */
static bool frame(void) {
  clock_ms += 33;
  tfp_arm_drive_set_rest(clock_ms, stance, pose_key);
  return tfp_arm_drive_render(WORLD, true);
}
static TfpGraftLocal socket_shown(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  rig_locals(now);
  return now[TFP_GRAFT_RIG_SOCKET];
}
/* The alignment a rest gives: the grip from the rig's own locals, the body's socket on the rig's own socket local. */
static TfpGraft rest_map(const TfpGraftMatrix *body) {
  TfpGraft map;
  TfpGraftLocal base[TFP_GRAFT_JOINTS];
  CHECK(tfp_graft_bind(&map, bn, bl, fn, fl, body_now, rig_world));
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) base[i] = game_locals[map.fp[i]];
  CHECK(tfp_graft_grip(&map, body, base, &map.grip));
  CHECK(tfp_graft_align(&map, body, &game_locals[TFP_GRAFT_RIG_SOCKET]));
  return map;
}
static void rest_start(void) {
  fresh();
  clock_ms = 100000, stance = TFP_ARM_REST_STAND, pose_key = 0;
  displaced(25, .20f, .10f, -.15f, body_draw);
  displaced(-12, -.05f, .08f, .12f, body_crouch);
  displaced(0, .02f, 0, 0, body_sway); /* 20 mm: out of one stretch of stillness (15 mm), inside the sway of a rest (30 mm) */
  tfp_arm_drive_set(true, false, 1);
}
/* Still frames until the alignment count moves; the frame it moves on shows what the frame before showed. */
static unsigned settle(unsigned limit) {
  const uint64_t count = stats().align.count;
  TfpGraftLocal before[TFP_GRAFT_RIG_NODES], now[TFP_GRAFT_RIG_NODES];
  for (unsigned n = 1; n <= limit; n++) {
    rig_locals(before);
    CHECK(!frame());
    if (stats().align.count == count) continue;
    rig_locals(now);
    CHECK(!memcmp(before, now, sizeof now)); /* taken, not yet shown: no step */
    return n;
  }
  return 0;
}
/* The 150 ms that follow: every frame nearer, none by more than half the way. */
static void eases(float from_m) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  float last = from_m;
  for (unsigned n = 0; n < 5; n++) {
    CHECK(!frame());
    const TfpGraftLocal s = socket_shown();
    const float left = apart_m(&s, rest);
    CHECK((left < last || left < .0001f) && last - left < from_m * .5f); /* (already there: an ease begun a frame earlier) */
    last = left;
  }
  CHECK(last < .0001f);
}
/* From the first frame of a stretch of stillness, with nothing kept for the weapon and stance: measured once after
 * 350 ms and shown; kept when the same stretch has lasted 2000 ms, and nothing moves then. */
static void kept_by_stillness(void) {
  const uint64_t count = stats().align.count;
  CHECK(settle(30) == 11 && stats().align.how == TFP_ARM_ALIGN_TENTATIVE && stats().align.count == count + 1);
  const TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, &game_locals[TFP_GRAFT_RIG_SOCKET]);
  if (off > .001f) eases(off);
  else for (unsigned n = 0; n < 5; n++) CHECK(!frame());
  CHECK(settle(90) == 45);
  const TfpArmDriveStats s = stats();
  CHECK(s.align.count == count + 2 && s.align.how == TFP_ARM_ALIGN_REST && s.align.rest_ms >= 2000 && s.align.rest_ms < 2050 && !s.align.eased &&
        s.align.moved_m < .0001f && s.align.moved_degrees < .2f);
}

/* The grip from the rig's own locals is the grip the bind takes from the rig's world matrices, where the rig is at rest. */
static void test_rest_grip(void) {
  TfpGraft map;
  TfpGraftLocal base[TFP_GRAFT_JOINTS];
  TfpGraftMatrix grip;
  CHECK(tfp_graft_bind(&map, bn, bl, fn, fl, body_now, rig_world));
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; i++) base[i] = game_locals[map.fp[i]];
  CHECK(tfp_graft_grip(&map, body_now, base, &grip));
  for (unsigned i = 0; i < 16; i++) CHECK(fabsf(grip.values[i] - map.grip.values[i]) < .0002f);
  base[24].basis[0] = 3; /* r_hand's record is not a rotation */
  const TfpGraftMatrix kept = grip;
  CHECK(!tfp_graft_grip(&map, body_now, base, &grip) && !memcmp(&kept, &grip, sizeof grip));
}

/* The defect of 0.6.0-feel.25 and its repair. A binding begins in the middle of a draw: the body's hand is not where it
 * rests. The first driven frame's alignment puts the socket on the rig's own for that frame; once the body is at
 * rest the gun is off by the rest of the draw. After 350 ms of rest the alignment is measured again and eased in; once
 * that measurement is confirmed it is kept, and the next binding of this weapon, again begun in the middle of a draw,
 * ends on the rig's own socket by itself. */
/* Looking down or up: the view (the whole rig) and the body's arms and head pitch together, the body's root does not.
 * The arms stay where they are in the view. With the root's axes as the frame the arms' pitch was counted twice, and
 * 40 degrees down put the socket 40 degrees and a hand's length from its place (seen in the game 2026-11-22). */
static void test_view_pitch(void) {
  for (int degrees = -40; degrees <= 40; degrees += 80) {
    TfpGraftLocal level[TFP_GRAFT_RIG_NODES], pitched[TFP_GRAFT_RIG_NODES];
    static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES], rig[TFP_GRAFT_RIG_NODES];
    unsigned head = 0;
    rest_start();
    CHECK(!frame());
    rig_locals(level);
    for (unsigned i = 0; i < TFP_GRAFT_BODY_NODES; i++)
      if (bn[i] == TFP_GRAFT_NAME_HEAD) head = i;
    const float *axis = rig_world[TFP_GRAFT_RIG_ROOT].values, *centre = body_now[head].values + 12;
    memcpy(body, body_now, sizeof body), memcpy(rig, rig_world, sizeof rig);
    for (unsigned i = 1; i < TFP_GRAFT_BODY_NODES; i++) {
      for (unsigned row = 0; row < 3; row++) turned_about(axis, centre, (float)degrees, body[i].values + 4 * row, false);
      turned_about(axis, centre, (float)degrees, body[i].values + 12, true);
    }
    for (unsigned i = 0; i < TFP_GRAFT_RIG_NODES; i++) {
      for (unsigned row = 0; row < 3; row++) turned_about(axis, centre, (float)degrees, rig[i].values + 4 * row, false);
      turned_about(axis, centre, (float)degrees, rig[i].values + 12, true);
    }
    put(worlds_of(RIG), rig, sizeof rig), body_is(body);
    CHECK(!frame());
    rig_locals(pitched);
    float worst_m = 0, worst_degrees = 0;
    for (unsigned n = 0; n < TFP_GRAFT_RIG_NODES; n++) {
      const float m = apart_m(&pitched[n], &level[n]), turned = apart_degrees(&pitched[n], &level[n]);
      if (m > worst_m) worst_m = m;
      if (turned > worst_degrees) worst_degrees = turned;
    }
    CHECK(worst_m < .001f && worst_degrees < .2f);
    CHECK(stats().binds == 1 && !stats().refused);
    put(worlds_of(RIG), rig_world, sizeof rig_world), body_is(body_now);
  }
}
/* The mod's own placement and motion rotation (and the game's own animation) go on rig node 5, the parent of the rig's
 * root: node 5 and everything under it turn, node 5's parent, which the view carries, does not. The driven arms and gun
 * turn with it, rigidly: the socket ends where the rotation takes it. With the rig's root as the frame (0.6.0-feel.35)
 * the rotation was cancelled and the arms and gun stayed where they were. */
static void test_rig_rotation(void) {
  static TfpGraftMatrix rig[TFP_GRAFT_RIG_NODES];
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  CHECK(fl[TFP_GRAFT_RIG_ROOT] == ((5u << 16) | 1u) && fl[5] == ((4u << 16) | 1u));
  rest_start();
  CHECK(!frame());
  rig_locals(now);
  const TfpGraftMatrix local = tfp_graft_local_matrix(&now[TFP_GRAFT_RIG_SOCKET]);
  TfpGraftMatrix want = tfp_graft_product(&local, &rig_world[TFP_GRAFT_RIG_ROOT]);
  /* 15 degrees about node 5's own X through node 5: a placement pitch */
  const float *axis = rig_world[5].values, *centre = rig_world[5].values + 12;
  memcpy(rig, rig_world, sizeof rig);
  for (unsigned n = 5; n < TFP_GRAFT_RIG_NODES; n++) {
    unsigned up = n;
    while (up > 5 && (fl[up] & 65535) == 1) up = fl[up] >> 16;
    if (up != 5) continue;
    for (unsigned row = 0; row < 3; row++) turned_about(axis, centre, 15, rig[n].values + 4 * row, false);
    turned_about(axis, centre, 15, rig[n].values + 12, true);
  }
  CHECK(!memcmp(&rig[4], &rig_world[4], 64) && !memcmp(&rig[TFP_GRAFT_RIG_EYE], &rig_world[TFP_GRAFT_RIG_EYE], 64) &&
        memcmp(&rig[TFP_GRAFT_RIG_ROOT], &rig_world[TFP_GRAFT_RIG_ROOT], 64) && memcmp(&rig[TFP_GRAFT_RIG_SOCKET], &rig_world[TFP_GRAFT_RIG_SOCKET], 64));
  for (unsigned row = 0; row < 3; row++) turned_about(axis, centre, 15, want.values + 4 * row, false);
  turned_about(axis, centre, 15, want.values + 12, true);
  put(worlds_of(RIG), rig, sizeof rig);
  CHECK(!frame());
  rig_locals(now);
  const TfpGraftMatrix after = tfp_graft_local_matrix(&now[TFP_GRAFT_RIG_SOCKET]);
  const TfpGraftMatrix got = tfp_graft_product(&after, &rig[TFP_GRAFT_RIG_ROOT]);
  float m = 0, trace = 0;
  for (unsigned k = 0; k < 3; k++) m += (got.values[12 + k] - want.values[12 + k]) * (got.values[12 + k] - want.values[12 + k]);
  for (unsigned row = 0; row < 3; row++)
    for (unsigned k = 0; k < 3; k++) trace += got.values[4 * row + k] * want.values[4 * row + k];
  CHECK(sqrtf(m) < .001f && trace > 2.99998f); /* 1 mm; a third of a degree */
  CHECK(stats().binds == 1 && !stats().refused);
  put(worlds_of(RIG), rig_world, sizeof rig_world);
  /* another chain above the rig's root: no view node, and nothing is bound */
  uint32_t links[TFP_GRAFT_RIG_NODES];
  unsigned view = 99;
  memcpy(links, fl, sizeof links);
  links[5] = (4u << 16) | 2u;
  CHECK(!tfp_graft_view_node(links, &view) && view == 99);
  links[5] = (3u << 16) | 1u; /* no longer the eye's parent */
  CHECK(!tfp_graft_view_node(links, &view) && view == 99);
  rest_start();
  put(links_of(RIG), links, sizeof links);
  CHECK(!frame() && stats().refused == 1 && stats().reason == TFP_ARM_BIND && !stats().binds && !sets);
}
static void test_rest_after_a_draw(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  pose_key = tfp_arm_drive_rest_of(&(TfpArmRestSample){.stance = TFP_ARM_REST_STAND, .has_speed = true, .has_pitch = true, .has_layers = true,
                                                       .l1 = 75, .l3 = 68, .l14 = 36}, &pose_key, NULL) ? pose_key : 0;
  CHECK(pose_key);
  body_is(body_draw);
  CHECK(!frame());
  TfpArmDriveStats s = stats();
  TfpGraftLocal shown = socket_shown();
  CHECK(s.binds == 1 && s.align.count == 1 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.weapon == GUN && !s.align.eased);
  CHECK(apart_m(&shown, rest) < .0001f && apart_degrees(&shown, rest) < .2f);
  /* the draw ends: the body is at rest, and the gun is not where the game's placement has it */
  body_is(body_now);
  CHECK(!frame());
  shown = socket_shown();
  const float off = apart_m(&shown, rest), turned = apart_degrees(&shown, rest);
  CHECK(off > .05f && turned > 5);
  /* 350 ms of rest, then measured and shown; nothing moves on that frame */
  const unsigned frames = settle(30);
  s = stats();
  CHECK(frames == 11 && s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_TENTATIVE && s.align.weapon == GUN && s.align.stance == TFP_ARM_REST_STAND &&
        s.align.key == pose_key);
  {
    char want_line[240];
    snprintf(want_line, sizeof want_line, "aligned (weapon %u, at rest for 363 ms, layers 75:68:36, measured once: shown, not kept yet, moved %.3f m / "
             "%.1f degrees from the one in use, eased); standing", (unsigned)GUN, (double)s.align.moved_m, (double)s.align.moved_degrees);
    CHECK(!strcmp(tfp_arm_drive_align_line(&s.align), want_line));
  }
  CHECK(s.align.rest_ms >= 350 && s.align.rest_ms < 400 && s.align.eased && fabsf(s.align.moved_m - off) < .001f && fabsf(s.align.moved_degrees - turned) < .1f);
  eases(off);
  /* at rest: the rig's own socket, and the whole pose is the rest alignment's, bit for bit */
  const TfpGraft map = rest_map(body_now);
  wanted(&map, body_now, game_locals, 1, want);
  rig_locals(now);
  shown = now[TFP_GRAFT_RIG_SOCKET];
  CHECK(!memcmp(now, want, sizeof now) && apart_m(&shown, rest) < .0001f && apart_degrees(&shown, rest) < .2f);
  /* the same stillness for two seconds: kept, and nothing is written for it */
  forget_calls();
  CHECK(settle(90) == 45);
  s = stats();
  CHECK(s.align.count == 3 && s.align.how == TFP_ARM_ALIGN_REST && s.align.rest_ms >= 2000 && !s.align.eased && s.align.moved_m < .0001f && !call_count);
  {
    char want_line[240];
    snprintf(want_line, sizeof want_line, "aligned (weapon %u, at rest for %u ms, layers 75:68:36, confirmed: kept, moved 0.000 m / %.1f degrees "
             "from the one in use); standing", (unsigned)GUN, (unsigned)s.align.rest_ms, (double)s.align.moved_degrees);
    CHECK(!strcmp(tfp_arm_drive_align_line(&s.align), want_line));
  }
  /* resting on: nothing is taken again and nothing written */
  for (unsigned n = 0; n < 120; n++) CHECK(!frame());
  CHECK(stats().align.count == 3 && !call_count && stats().binds == 1);
  /* the body moves away and comes back (an action): around the same place, and back on it */
  body_is(body_draw);
  stance = TFP_ARM_REST_NONE;
  for (unsigned n = 0; n < 20; n++) CHECK(!frame());
  wanted(&map, body_draw, game_locals, 1, want);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now) && stats().align.count == 3);
  body_is(body_now);
  stance = TFP_ARM_REST_STAND;
  for (unsigned n = 0; n < 30; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f && stats().align.count == 3);

  /* a swap and back: frames in another camera, then a new binding in the middle of the draw */
  request(4);
  for (unsigned n = 0; n < 12; n++) CHECK(!frame());
  request(6);
  body_is(body_draw);
  CHECK(!frame());
  s = stats();
  CHECK(s.binds == 2 && s.align.count == 4 && s.align.how == TFP_ARM_ALIGN_KEPT && s.align.weapon == GUN && !s.align.eased);
  wanted(&map, body_draw, game_locals, 1, want);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now));
  body_is(body_now); /* the draw ends on the resting place, with no later correction */
  CHECK(!frame());
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f && apart_degrees(&shown, rest) < .2f);
  for (unsigned n = 0; n < 90; n++) CHECK(!frame());
  CHECK(stats().align.count == 4 && stats().binds == 2);
}

/* The body's weapon socket in body_now, stretched by one part in a hundred: not rigid. */
static void bend_socket(void) {
  TfpGraft map;
  CHECK(tfp_graft_bind(&map, bn, bl, fn, fl, body_now, rig_world));
  const unsigned socket = map.body[TFP_GRAFT_JOINTS - 1];
  TfpGraftMatrix bent = body_now[socket];
  for (unsigned i = 0; i < 3; i++) bent.values[i] *= 1.01f;
  put(worlds_of(BODY) + 64 * socket, &bent, sizeof bent);
}
/* A binding that begins while the player aims (the copy is hidden: weight 0, src/arm_weight.h) with nothing kept for
 * the weapon. Its provisional alignment is of the aim pose, where body and rig differ most; it shows nothing until
 * the aim is released. On the first driven frame the copy is fully shown again the provisional alignment is taken
 * again, from that frame, and eased in: a player who keeps moving (never a rest) does not keep the rifle displaced.
 * Not when something better replaced the provisional one meanwhile (kept, or measured at a rest). */
static void test_binding_while_aiming(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  rest_start();
  stance = TFP_ARM_REST_NONE; /* aiming, then moving: never a rest */
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw); /* the body's aim pose: not where it rests */
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  TfpArmDriveStats s = stats();
  rig_locals(now);
  CHECK(s.binds == 1 && s.align.count == 1 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && !memcmp(now, game_locals, sizeof now)); /* hidden */
  /* released: the body goes to its carry pose, the copy fades in over a few frames */
  body_is(body_now);
  tfp_arm_drive_set(true, false, .4f); CHECK(!frame());
  tfp_arm_drive_set(true, false, .8f); CHECK(!frame());
  CHECK(stats().align.count == 1); /* not while it is still fading */
  TfpGraftLocal before = socket_shown();
  tfp_arm_drive_set(true, false, 1);
  rig_locals(now);
  CHECK(!frame());
  s = stats();
  TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.eased && s.binds == 1);
  CHECK(s.align.moved_m > .05f && strstr(tfp_arm_drive_align_line(&s.align), "taken again now that the arms show"));
  CHECK(off > .05f && apart_m(&shown, &before) < off); /* this frame shows the aim alignment still (now at full weight): no step from the retake */
  eases(off);
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f && apart_degrees(&shown, rest) < .2f);
  /* once: moving on changes nothing more */
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  CHECK(stats().align.count == 2 && stats().binds == 1);

  /* a rest measurement arrives while the copy is still partly faded (the weight held under 1): it is the better one,
   * and reaching full weight takes nothing again */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw);
  CHECK(!frame());
  body_is(body_now);
  stance = TFP_ARM_REST_STAND;
  tfp_arm_drive_set(true, false, .5f);
  CHECK(settle(30) == 12 && stats().align.how == TFP_ARM_ALIGN_TENTATIVE && stats().align.count == 2);
  tfp_arm_drive_set(true, false, 1);
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  CHECK(stats().align.count == 2);
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f);

  /* a weapon with a kept alignment, bound while aiming: the kept one from the start, nothing taken again */
  rest_start();
  CHECK(!frame());
  kept_by_stillness();
  const uint64_t count = stats().align.count;
  request(4);
  for (unsigned n = 0; n < 12; n++) CHECK(!frame());
  request(6);
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw);
  CHECK(!frame());
  CHECK(stats().align.count == count + 1 && stats().align.how == TFP_ARM_ALIGN_KEPT && stats().binds == 2);
  body_is(body_now);
  tfp_arm_drive_set(true, false, 1);
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == count + 1 && apart_m(&shown, rest) < .0001f);

  /* aim, an action while still aiming (a grenade, a stim), release: the controller holds, the tick answers "not
   * aiming" and the weight reaches 1 inside the action. That frame is no better than the aim pose: nothing is taken
   * there, and the one retake waits for the first fully shown frame after the hold. */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw);
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  CHECK(stats().align.count == 1 && stats().binds == 1);
  tfp_arm_drive_set_hold(true);
  body_is(body_crouch); /* the action's pose */
  tfp_arm_drive_set(true, false, .5f);
  CHECK(frame()); tfp_arm_drive_after_render();
  tfp_arm_drive_set(true, false, 1);
  for (unsigned n = 0; n < 10; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  CHECK(stats().align.count == 1); /* not in the hold */
  tfp_arm_drive_set_hold(false);
  body_is(body_now);
  CHECK(!frame());
  s = stats();
  CHECK(s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.binds == 1);
  CHECK(strstr(tfp_arm_drive_align_line(&s.align), "taken again now that the arms show"));
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 2 && stats().binds == 1 && apart_m(&shown, rest) < .0001f);

  /* the same with the gun away at full weight (a hold that is ready, the gun on the body): not taken there either */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set_hold_ready(true);
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw);
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  break_gun_parent();
  body_is(body_crouch);
  tfp_arm_drive_set(true, false, 1);
  for (unsigned n = 0; n < 10; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  CHECK(stats().align.count == 1 && stats().binds == 1);
  mend_gun_parent();
  body_is(body_now);
  CHECK(!frame());
  CHECK(stats().align.count == 2 && stats().binds == 1);
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 2 && apart_m(&shown, rest) < .0001f);
  tfp_arm_drive_set_hold_ready(false);

  /* a binding that begins while the copy is fading (weight between 0 and 1): the body is still near the aim pose, and
   * its alignment is taken again at full weight like one taken hidden */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set(true, false, .5f);
  body_is(body_draw);
  CHECK(!frame());
  CHECK(stats().align.count == 1 && stats().align.how == TFP_ARM_ALIGN_PROVISIONAL && stats().binds == 1);
  body_is(body_now);
  tfp_arm_drive_set(true, false, .8f); CHECK(!frame());
  CHECK(stats().align.count == 1);
  tfp_arm_drive_set(true, false, 1);
  CHECK(!frame());
  s = stats();
  CHECK(s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.eased && s.align.moved_m > .05f && s.binds == 1);
  CHECK(strstr(tfp_arm_drive_align_line(&s.align), "taken again now that the arms show"));
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 2 && stats().binds == 1 && apart_m(&shown, rest) < .0001f);

  /* the first fully shown frame cannot give an alignment (the body's socket is not rigid there): nothing is taken
   * from it. No pose can be made of that frame either, so it is refused and the binding ends; the next frame's new
   * binding takes its alignment fully shown, and nothing more is owed. */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw);
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  CHECK(stats().align.count == 1 && stats().binds == 1);
  body_is(body_now);
  bend_socket();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!frame());
  CHECK(stats().align.count == 1 && stats().binds == 1 && stats().refused == 1 && stats().reason == TFP_ARM_POSE);
  body_is(body_now);
  CHECK(!frame());
  s = stats();
  shown = socket_shown();
  CHECK(s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && !s.align.eased && s.binds == 2 && apart_m(&shown, rest) < .0001f);
  CHECK(!strstr(tfp_arm_drive_align_line(&s.align), "taken again"));
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 2 && stats().binds == 2 && apart_m(&shown, rest) < .0001f);

  /* aim, then an action while still aiming, and one frame of the hold is not driven (the game replaces a unit, a
   * proof fails): the binding begins again inside the hold at full weight. Its alignment is of a mid-action frame,
   * no better than the aim pose: it is taken again on the first fully shown frame after the hold. */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set(true, false, 0);
  body_is(body_draw);
  for (unsigned n = 0; n < 10; n++) CHECK(!frame());
  tfp_arm_drive_set_hold(true);
  body_is(body_crouch);
  tfp_arm_drive_set(true, false, 1);
  for (unsigned n = 0; n < 5; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  request(4); /* one frame in another camera: the binding is gone */
  CHECK(!frame());
  request(6);
  for (unsigned n = 0; n < 5; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  s = stats();
  CHECK(s.binds == 2 && s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && !s.align.eased);
  CHECK(!strstr(tfp_arm_drive_align_line(&s.align), "taken again"));
  tfp_arm_drive_set_hold(false);
  body_is(body_now);
  CHECK(!frame());
  s = stats();
  CHECK(s.align.count == 3 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.eased && s.align.moved_m > .05f && s.binds == 2);
  CHECK(strstr(tfp_arm_drive_align_line(&s.align), "taken in the middle of an action is taken again now that the action is over"));
  CHECK(!strstr(tfp_arm_drive_align_line(&s.align), "while aiming"));
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 3 && stats().binds == 2 && apart_m(&shown, rest) < .0001f);

  /* no aim at all: a binding that begins with the gun away at full weight (a hold that is ready, the gun on the body)
   * is of a mid-action frame too. The gun comes back to the same binding: taken again there, and the log's one line
   * for that frame is the retake with what it moved, not the returning gun's "provisional". */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set_hold_ready(true);
  break_gun_parent();
  body_is(body_crouch);
  for (unsigned n = 0; n < 10; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  s = stats();
  CHECK(s.binds == 1 && s.align.count == 1 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && !s.align.weapon);
  mend_gun_parent();
  body_is(body_now);
  CHECK(!frame());
  s = stats();
  CHECK(s.binds == 1 && s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.weapon == GUN && s.align.eased && s.align.moved_m > .05f);
  CHECK(strstr(tfp_arm_drive_align_line(&s.align), "taken in the middle of an action is taken again now that the action is over"));
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 2 && stats().binds == 1 && apart_m(&shown, rest) < .0001f);
  tfp_arm_drive_set_hold_ready(false);

  /* the same, and the gun that comes back has a kept rest alignment: the kept one replaces the provisional one on that
   * frame. Nothing is taken again first: one record, and what it moved is measured from the alignment that was shown. */
  rest_start();
  CHECK(!frame());
  kept_by_stillness();
  const uint64_t kept_count = stats().align.count;
  request(4);
  for (unsigned n = 0; n < 12; n++) CHECK(!frame());
  request(6);
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set_hold_ready(true);
  break_gun_parent();
  body_is(body_crouch);
  for (unsigned n = 0; n < 10; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  s = stats();
  CHECK(s.binds == 2 && s.align.count == kept_count + 1 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && !s.align.weapon);
  mend_gun_parent();
  body_is(body_now);
  CHECK(!frame());
  s = stats();
  shown = socket_shown(); /* this frame shows the mid-action alignment still: the ease begins from it */
  const float kept_off = apart_m(&shown, rest), kept_turned = apart_degrees(&shown, rest);
  CHECK(kept_off > .05f && kept_turned > 5);
  CHECK(s.binds == 2 && s.align.count == kept_count + 2 && s.align.how == TFP_ARM_ALIGN_KEPT && s.align.weapon == GUN && s.align.eased && !s.align.retake);
  CHECK(fabsf(s.align.moved_m - kept_off) < .001f && fabsf(s.align.moved_degrees - kept_turned) < .1f);
  CHECK(!strstr(tfp_arm_drive_align_line(&s.align), "taken again"));
  eases(kept_off);
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == kept_count + 2 && stats().binds == 2 && apart_m(&shown, rest) < .0001f);
  tfp_arm_drive_set_hold_ready(false);
}

/* What is not a rest: an action (the tick says so), a hold, a gun that is away, a body that keeps moving, layer states
 * that keep changing, less than 350 ms. */
static void test_rest_gates(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  tfp_arm_drive_set_hold_ready(true);
  body_is(body_draw);
  CHECK(!frame());
  body_is(body_now);
  stance = TFP_ARM_REST_NONE; /* a reload, an aim, a sprint: still for a second, never measured */
  for (unsigned n = 0; n < 30; n++) CHECK(!frame());
  CHECK(stats().align.count == 1);
  stance = TFP_ARM_REST_STAND;
  for (unsigned n = 0; n < 9; n++) CHECK(!frame()); /* 300 ms of rest */
  CHECK(stats().align.count == 1);
  tfp_arm_drive_set_hold(true); /* the controller holds through an action */
  for (unsigned n = 0; n < 30; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  CHECK(stats().align.count == 1);
  tfp_arm_drive_set_hold(false);
  break_gun_parent(); /* the gun is on the body */
  for (unsigned n = 0; n < 30; n++) { CHECK(frame()); tfp_arm_drive_after_render(); }
  CHECK(stats().align.count == 1 && stats().binds == 1);
  mend_gun_parent();
  for (unsigned n = 0; n < 30; n++) { /* the body never stays */
    body_is(n & 1 ? body_now : body_crouch);
    CHECK(!frame());
  }
  CHECK(stats().align.count == 1);
  { /* the gun hand waits while the left hand works (a reload: "idle" to the tick) */
    const TfpGraft map = bound_map();
    const unsigned l_hand = map.body[13 - 10];
    CHECK(fn[13] == TFP_GRAFT_NAME_L_HAND);
    for (unsigned n = 0; n < 30; n++) {
      TfpGraftMatrix hand = body_now[l_hand];
      hand.values[14] += n & 1 ? .05f : 0;
      body_is(body_now);
      put(worlds_of(BODY) + l_hand * 64, &hand, 64);
      CHECK(!frame());
    }
    CHECK(stats().align.count == 1);
    body_is(body_now);
    CHECK(!frame()); /* the left hand is back: the first of the 350 ms */
  }
  for (unsigned n = 0; n < 36; n++) { /* the body is still, its animation goes from state to state every 300 ms */
    pose_key = (n / 9) & 1 ? 7 : 5;
    CHECK(!frame());
  }
  CHECK(stats().align.count == 1);
  TfpGraftLocal shown = socket_shown();
  CHECK(settle(30) == 3 && stats().align.how == TFP_ARM_ALIGN_TENTATIVE && stats().align.key == 7); /* the 350 ms count from when it all holds */
  CHECK(!frame());
  shown = socket_shown();
  eases(apart_m(&shown, rest) + .0001f);
  CHECK(stats().binds == 1 && !stats().refused);
  /* the clock never told (no tick-side caller): the first driven frame's alignment for good, as before */
  fresh();
  tfp_arm_drive_set(true, false, 1);
  for (unsigned n = 0; n < 40; n++) CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(stats().align.count == 1 && stats().align.how == TFP_ARM_ALIGN_PROVISIONAL);
}

/* One measurement is not a weapon's resting place (the tick's "at rest" is also a pause in a draw, a reload, an ammo
 * check): it is shown, and a new binding does not start from it. The pose the body comes back to is kept. */
static void test_rest_first(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  body_is(body_draw); /* bound in a pause of the draw, and it lasts 400 ms */
  CHECK(!frame() && settle(30) == 11);
  TfpArmDriveStats s = stats();
  CHECK(s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_TENTATIVE && s.align.moved_m < .0001f);
  /* the rest: far from what was measured in the draw, so shown in its place */
  body_is(body_now);
  CHECK(!frame());
  TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(off > .05f && settle(30) == 11);
  s = stats();
  CHECK(s.align.count == 3 && s.align.how == TFP_ARM_ALIGN_TENTATIVE && s.align.eased && fabsf(s.align.moved_m - off) < .001f);
  eases(off);
  /* the body sways 20 mm and stays there: a measurement, not far from the one shown and not the same place: nothing changes */
  body_is(body_sway);
  for (unsigned n = 0; n < 20; n++) CHECK(!frame());
  CHECK(stats().align.count == 3);
  /* a swap and back before anything was confirmed: nothing was kept */
  request(4);
  for (unsigned n = 0; n < 3; n++) CHECK(!frame());
  request(6);
  body_is(body_draw);
  CHECK(!frame());
  s = stats();
  CHECK(s.binds == 2 && s.align.count == 4 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.weapon == GUN);
  body_is(body_now);
  CHECK(settle(30) == 12 && stats().align.count == 5 && stats().align.how == TFP_ARM_ALIGN_TENTATIVE);
  for (unsigned n = 0; n < 8; n++) CHECK(!frame());
  body_is(body_sway); /* the sway takes the body out of that stretch of stillness, and back */
  for (unsigned n = 0; n < 3; n++) CHECK(!frame());
  body_is(body_now);
  CHECK(settle(30) == 12);
  s = stats();
  CHECK(s.align.count == 6 && s.align.how == TFP_ARM_ALIGN_REST && s.align.rest_ms >= 350 && s.align.rest_ms < 400 && s.align.moved_m < .0001f);
  request(4);
  for (unsigned n = 0; n < 3; n++) CHECK(!frame());
  request(6);
  body_is(body_draw);
  CHECK(!frame());
  s = stats();
  CHECK(s.binds == 3 && s.align.count == 7 && s.align.how == TFP_ARM_ALIGN_KEPT);
  body_is(body_now);
  CHECK(!frame());
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f);
}

/* A kept alignment is not given up for a held pose, however long it is held (an ammo check, the weapon wheel, a paused
 * game: "idle" to the tick, and still), nor for the sway of the rest. It is given up for a pose the body comes back
 * to: two measurements in a row, from two stretches of stillness, that agree and are far from the kept one. */
static void test_rest_kept_stays(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  CHECK(!frame());
  kept_by_stillness();
  CHECK(stats().align.count == 3);
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  body_is(body_crouch);
  for (unsigned n = 0; n < 150; n++) CHECK(!frame()); /* 5 s */
  TfpGraftLocal shown = socket_shown();
  CHECK(stats().align.count == 3 && apart_m(&shown, rest) > .03f);
  body_is(body_now);
  for (unsigned n = 0; n < 90; n++) CHECK(!frame()); /* back: on the resting place, nothing taken */
  shown = socket_shown();
  CHECK(stats().align.count == 3 && apart_m(&shown, rest) < .0001f);
  for (unsigned n = 0; n < 240; n++) { /* the rest sways: 400 ms here, 400 ms 20 mm away, measured each time */
    body_is((n / 12) & 1 ? body_sway : body_now);
    CHECK(!frame());
  }
  CHECK(stats().align.count == 3);
  body_is(body_now);
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  TfpArmDriveRest seen;
  tfp_arm_drive_rest_take(&seen);
  /* the other pose once (400 ms) */
  body_is(body_crouch);
  for (unsigned n = 0; n < 13; n++) CHECK(!frame());
  shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(stats().align.count == 3 && off > .03f);
  { /* held on, and its own sway (20 mm for two frames) cuts it into stretches that each give a measurement in the same place: one visit */
    static TfpGraftMatrix held_sway[TFP_GRAFT_BODY_NODES];
    unsigned head = 0;
    for (unsigned i = 0; i < TFP_GRAFT_BODY_NODES; i++)
      if (bn[i] == TFP_GRAFT_NAME_HEAD) head = i;
    memcpy(held_sway, body_crouch, sizeof held_sway);
    held_sway[head].values[12] += .02f;
    for (unsigned n = 0; n < 75; n++) {
      body_is(n % 15 < 2 ? held_sway : body_crouch);
      CHECK(!frame());
    }
    CHECK(stats().align.count == 3);
  }
  /* away, and the other pose again */
  body_is(body_draw);
  for (unsigned n = 0; n < 2; n++) CHECK(!frame());
  body_is(body_crouch);
  CHECK(settle(30) == 12);
  const TfpArmDriveStats s = stats();
  CHECK(s.align.count == 4 && s.align.how == TFP_ARM_ALIGN_REST && s.align.rest_ms >= 350 && s.align.rest_ms < 400 && s.align.eased &&
        fabsf(s.align.moved_m - off) < .001f);
  eases(off);
  for (unsigned n = 0; n < 90; n++) CHECK(!frame());
  CHECK(stats().align.count == 4 && stats().binds == 1);
  /* what the log's line is made of: 13 + 75 + 2 + 12 + 5 + 90 frames; one measurement, five in the held pose, the confirming one */
  tfp_arm_drive_rest_take(&seen);
  CHECK(seen.frames == 197 && seen.rest_frames == 197 && seen.measured == 7 && seen.weapon == GUN && seen.rest == TFP_ARM_REST_STAND &&
        seen.how == TFP_ARM_ALIGN_KEPT && seen.off_m < .0001f && seen.least_off_m < .0001f && seen.most_off_m > off /* the two frames away */ &&
        seen.most_off_degrees > 5 && seen.still_ms > 2900 && seen.longest_still_ms == seen.still_ms);
  CHECK(strstr(tfp_arm_drive_rest_line(&seen), "197 frames, 197 at rest (standing), layers not known, socket 0.000 to ") &&
        strstr(tfp_arm_drive_rest_line(&seen), "7 measured, alignment kept"));
  tfp_arm_drive_rest_take(&seen);
  CHECK(!seen.frames && !seen.measured && !seen.longest_still_ms);
}

/* Each stance has its own rest: crouched, the body holds the gun elsewhere; the alignment is measured there as well,
 * and standing up again changes back to the standing one at once, eased, instead of waiting for a new rest. */
static void test_rest_stances(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  CHECK(!frame()); /* bound at rest: the first driven frame's alignment is already right */
  kept_by_stillness();
  TfpArmDriveStats s = stats();
  CHECK(s.align.count == 3);
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  const TfpGraft standing = rest_map(body_now), crouched = rest_map(body_crouch);
  stance = TFP_ARM_REST_CROUCH;
  body_is(body_crouch);
  CHECK(!frame());
  TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(off > .03f && stats().align.count == 3);
  CHECK(settle(30) == 11); /* this frame was the first of the 350 ms */
  s = stats();
  CHECK(s.align.count == 4 && s.align.how == TFP_ARM_ALIGN_TENTATIVE && s.align.stance == TFP_ARM_REST_CROUCH && s.align.eased);
  eases(off);
  CHECK(settle(90) == 45 && stats().align.count == 5 && stats().align.how == TFP_ARM_ALIGN_REST && stats().align.stance == TFP_ARM_REST_CROUCH);
  /* up again: the standing alignment, from what is shown */
  stance = TFP_ARM_REST_STAND;
  body_is(body_now);
  CHECK(!frame());
  s = stats();
  CHECK(s.align.count == 6 && s.align.how == TFP_ARM_ALIGN_KEPT && s.align.stance == TFP_ARM_REST_STAND && s.align.eased && s.align.moved_m > .03f);
  wanted(&crouched, body_now, game_locals, 1, want);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now)); /* the frame of the change still shows the alignment that was in use */
  shown = socket_shown();
  eases(apart_m(&shown, rest));
  wanted(&standing, body_now, game_locals, 1, want);
  rig_locals(now);
  CHECK(!memcmp(now, want, sizeof now));
  /* an action between two stances (not at rest) keeps what is in use; crouching again changes to the crouched one */
  stance = TFP_ARM_REST_NONE;
  for (unsigned n = 0; n < 20; n++) CHECK(!frame());
  CHECK(stats().align.count == 6);
  stance = TFP_ARM_REST_CROUCH;
  body_is(body_crouch);
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 7 && stats().align.how == TFP_ARM_ALIGN_KEPT && apart_m(&shown, rest) < .0001f);
  for (unsigned n = 0; n < 90; n++) CHECK(!frame());
  CHECK(stats().align.count == 7 && stats().binds == 1);
}

/* The wielded weapon's unit: its entity row and its weapon component (tests/fake_native.h). */
static void gun_is(uint32_t ref) { n32(WORLD + FP_ENTITY_ROWS + 24 + 0xc, ref), n32(0xa00000000ULL + 0x400 + 0xc, ref); }
/* Another gun on a binding that a lease keeps: the alignment is the weapon's, not the binding's. */
static void test_rest_other_gun(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  tfp_arm_drive_set_hold_ready(true);
  CHECK(!frame());
  kept_by_stillness();
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  body_is(body_draw); /* the sidearm's hold, as far as this test goes */
  CHECK(!frame());
  TfpArmDriveStats s = stats();
  CHECK(s.binds == 1 && s.align.count == 4 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.weapon == GUN2 && !s.refused);
  TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(off > .05f && settle(30) == 11);
  s = stats();
  CHECK(s.align.count == 5 && s.align.how == TFP_ARM_ALIGN_TENTATIVE && s.align.weapon == GUN2);
  eases(off);
  CHECK(settle(90) == 45 && stats().align.count == 6 && stats().align.how == TFP_ARM_ALIGN_REST && stats().align.weapon == GUN2);
  /* the first gun again, its draw still running: its own resting alignment, eased from what is shown */
  gun_is(GUN);
  body_is(body_crouch);
  CHECK(!frame());
  s = stats();
  CHECK(s.binds == 1 && s.align.count == 7 && s.align.how == TFP_ARM_ALIGN_KEPT && s.align.weapon == GUN && s.align.eased);
  body_is(body_now);
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f);
  for (unsigned n = 0; n < 90; n++) CHECK(!frame());
  CHECK(stats().align.count == 7 && stats().binds == 1);
  /* and the second: kept as well */
  gun_is(GUN2);
  body_is(body_draw);
  for (unsigned n = 0; n < 6; n++) CHECK(!frame());
  shown = socket_shown();
  CHECK(stats().align.count == 8 && stats().align.how == TFP_ARM_ALIGN_KEPT && stats().align.weapon == GUN2 && apart_m(&shown, rest) < .0001f);
  /* a third gun, nothing kept for it, while the ease to the first one's kept alignment is under way: provisional and
   * no more; an ease begun for something else is not a retake in the log */
  gun_is(GUN);
  body_is(body_crouch);
  CHECK(!frame());
  CHECK(stats().align.count == 9 && stats().align.how == TFP_ARM_ALIGN_KEPT && stats().align.eased);
  make_unit(GUN3, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN3);
  CHECK(!frame());
  s = stats();
  CHECK(s.binds == 1 && s.align.count == 10 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.weapon == GUN3);
  CHECK(!strstr(tfp_arm_drive_align_line(&s.align), "taken again") && strstr(tfp_arm_drive_align_line(&s.align), "provisional until its first rest"));
}

/* Round 84: a new binding in the middle of a draw with nothing kept for the weapon, and no rest after it (the player
 * looks down, or keeps moving): the first frame's alignment pairs the body's draw with the rig's settled socket (round
 * 83's first session: a Stalwart 0.50 m off the game's socket for ten seconds). Once the draw is over (what the frame
 * would give has stayed within STILL_* for DRAW_SETTLE_MS) it is taken again and eased in. A draw that ends where the
 * provisional one already shows the gun owes nothing and says nothing. */
static void test_draw_settles(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  stance = TFP_ARM_REST_NONE; /* looking down: never a rest */
  tfp_arm_drive_set_rest_why(TFP_ARM_WHY_PITCH);
  body_is(body_draw);
  CHECK(!frame());
  TfpArmDriveStats s = stats();
  CHECK(s.binds == 1 && s.align.count == 1 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && !s.align.retake);
  body_is(body_now); /* the draw is over */
  CHECK(!frame());
  TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(off > .05f);
  CHECK(settle(30) == 8); /* 264 ms still: the first frame past 250 */
  s = stats();
  CHECK(s.align.count == 2 && s.align.how == TFP_ARM_ALIGN_PROVISIONAL && s.align.retake == TFP_ARM_RETAKE_DRAW && s.align.eased && s.binds == 1);
  CHECK(fabsf(s.align.moved_m - off) < .001f && strstr(tfp_arm_drive_align_line(&s.align), "in the middle of a draw is taken again now that the draw is over"));
  eases(off);
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f && apart_degrees(&shown, rest) < .2f);
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  CHECK(stats().align.count == 2);
  /* a body that keeps moving never settles: nothing is taken in the middle of it */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  body_is(body_draw);
  CHECK(!frame());
  for (unsigned n = 0; n < 40; n++) {
    body_is(n & 1 ? body_now : body_crouch);
    CHECK(!frame());
  }
  CHECK(stats().align.count == 1);
  /* a draw that ends where the provisional alignment shows the gun: nothing owed, nothing said */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  body_is(body_now);
  for (unsigned n = 0; n < 60; n++) CHECK(!frame());
  CHECK(stats().align.count == 1);
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f);
  /* an action's still pose (a reload, an ammo check) is no carry: nothing taken there */
  rest_start();
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set_rest_why(TFP_ARM_WHY_ACTION);
  body_is(body_draw);
  CHECK(!frame());
  body_is(body_now);
  for (unsigned n = 0; n < 30; n++) CHECK(!frame());
  CHECK(stats().align.count == 1);
  tfp_arm_drive_set_rest_why(TFP_ARM_WHY_REST);
}
/* Round 84: another gun under a binding a lease keeps (a swap in a hold), nothing kept for it: the old gun's alignment
 * stays in use (round 76: a Stalwart picked up from the ground 0.53 m off the game's socket for twelve seconds while the
 * player looked down). Taken again once the new gun's draw is over, as for a new binding. */
static void test_draw_settles_other_gun(void) {
  const TfpGraftLocal *rest = &game_locals[TFP_GRAFT_RIG_SOCKET];
  rest_start();
  tfp_arm_drive_set_hold_ready(true);
  CHECK(!frame());
  kept_by_stillness();
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  stance = TFP_ARM_REST_NONE;
  tfp_arm_drive_set_rest_why(TFP_ARM_WHY_PITCH);
  body_is(body_draw);
  CHECK(!frame());
  CHECK(stats().align.how == TFP_ARM_ALIGN_PROVISIONAL && stats().align.weapon == GUN2);
  const uint64_t count = stats().align.count;
  body_is(body_crouch); /* the new gun's carry: another relation of body and rig than the first gun's */
  CHECK(!frame());
  TfpGraftLocal shown = socket_shown();
  const float off = apart_m(&shown, rest);
  CHECK(off > .05f);
  CHECK(settle(30) == 8);
  TfpArmDriveStats s = stats();
  CHECK(s.align.count == count + 1 && s.align.retake == TFP_ARM_RETAKE_DRAW && s.align.weapon == GUN2 && s.binds == 1);
  eases(off);
  shown = socket_shown();
  CHECK(apart_m(&shown, rest) < .0001f);
  /* the first gun again: its kept alignment, nothing owed */
  gun_is(GUN);
  body_is(body_now);
  CHECK(!frame());
  CHECK(stats().align.how == TFP_ARM_ALIGN_KEPT && stats().align.weapon == GUN);
  const uint64_t after = stats().align.count;
  for (unsigned n = 0; n < 40; n++) CHECK(!frame());
  CHECK(stats().align.count == after);
  tfp_arm_drive_set_rest_why(TFP_ARM_WHY_REST);
  tfp_arm_drive_set_hold_ready(false);
}

/* What the tick calls a rest (tfp_arm_drive_rest_of): the action alone is not enough. */
static void test_rest_of(void) {
  const TfpArmRestSample still = {.stance = TFP_ARM_REST_STAND, .has_speed = true, .has_pitch = true, .has_layers = true, .l1 = 75, .l3 = 68, .l14 = 36};
  TfpArmRestSample s = still;
  uint32_t key = 9, other = 9;
  unsigned why = 9;
  CHECK(tfp_arm_drive_rest_of(&s, &key, &why) == TFP_ARM_REST_STAND && why == TFP_ARM_WHY_REST && key);
  CHECK(tfp_arm_drive_rest_of(&s, NULL, NULL) == TFP_ARM_REST_STAND);
  s.stance = TFP_ARM_REST_PRONE;
  CHECK(tfp_arm_drive_rest_of(&s, NULL, &why) == TFP_ARM_REST_PRONE);
  s.stance = TFP_ARM_REST_NONE; /* an aim, a sprint, a reload the game flags, a hold */
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_ACTION);
  s.stance = TFP_ARM_REST_KINDS;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_ACTION);
  s = still, s.fire = true; /* hip fire is "idle" */
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_FIRE);
  s = still, s.speed = .46; /* a walk is "idle" (the session's log: action=idle speed=0.46) */
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_MOVING);
  s.speed = .04;
  CHECK(tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_REST);
  s.speed = NAN;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_MOVING);
  s = still, s.has_speed = false;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_MOVING);
  s = still, s.pitch = -.5; /* looking down at a weapon on the ground */
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_PITCH);
  s.pitch = .5;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_PITCH);
  s.pitch = -.2618; /* 15 degrees: seen from there the body's socket is some 20 mm from where it is at level, which is
                     * inside the sway of a rest, so a rest kept there would never be replaced at level */
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_PITCH);
  s.pitch = .2618;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_PITCH);
  s.pitch = -.1222; /* 7 degrees: within the 8 a rest is measured in */
  CHECK(tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_REST);
  s.pitch = .1222;
  CHECK(tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_REST);
  s.pitch = NAN;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_PITCH);
  s = still, s.has_pitch = false;
  CHECK(!tfp_arm_drive_rest_of(&s, NULL, &why) && why == TFP_ARM_WHY_PITCH);
  /* the layer states: one number per triple, 0 when not all three are known; not knowing them is not a refusal */
  s = still, s.l3 = 71;
  CHECK(tfp_arm_drive_rest_of(&s, &other, NULL) && other && other != key);
  s = still, s.l14 = -1;
  CHECK(tfp_arm_drive_rest_of(&s, &other, NULL) && other && other != key);
  s = still, s.has_layers = false;
  CHECK(tfp_arm_drive_rest_of(&s, &other, &why) == TFP_ARM_REST_STAND && !other);
  s.stance = TFP_ARM_REST_NONE, other = 9;
  CHECK(!tfp_arm_drive_rest_of(&s, &other, NULL) && !other);
}

/* The one recording there is of a standing player (the retired mod's 120 pose pairs, 75 ms apart, 9.0 s: every frame
 * of it, where the retired tree is there), played to the drive as a rest. The body's socket sways by up to 30 mm and
 * 8 degrees in it and is never still for longer than 1.1 s. What the rules make of it: measured once after 378 ms,
 * kept at the second measurement (1.9 s, 7.6 mm and 1.8 degrees from the first), never replaced in the seven seconds
 * that follow, and the gun never further from the rig's own socket than the sway. */
static void test_rest_recorded(const char *path) {
  enum { FRAMES = 120, RECORD = 64 * TFP_GRAFT_BODY_NODES + 64 * TFP_GRAFT_RIG_NODES + 16 + TFP_GRAFT_JOINTS * 64 + TFP_GRAFT_JOINTS * 64 +
                                3 * (16 + TFP_GRAFT_JOINTS * 64) + 16 + 64 + TFP_GRAFT_JOINTS * 64 + TFP_GRAFT_JOINTS * 64 };
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES];
  FILE *in = fopen(path, "rb");
  uint32_t head[4];
  uint64_t count = 0, tentative_ms = 0, kept_ms = 0;
  TfpArmDriveRest seen;
  CHECK(in && !fseek(in, 16, SEEK_SET) && fread(head, 4, 4, in) == 4 && head[0] == FRAMES);
  rest_start();
  clock_ms = 100000 - 75;
  for (unsigned n = 0; n < FRAMES; n++) {
    CHECK(!fseek(in, 32 + 8 * (TFP_GRAFT_BODY_NODES + TFP_GRAFT_RIG_NODES) + (3 * TFP_GRAFT_JOINTS + 4) * 4 + 128 + (long)n * RECORD, SEEK_SET) &&
          fread(body, 64, TFP_GRAFT_BODY_NODES, in) == TFP_GRAFT_BODY_NODES);
    if (!n) CHECK(!memcmp(body, body_now, sizeof body));
    body_is(body);
    clock_ms += 75 - 33;
    CHECK(!frame());
    const TfpArmDriveStats s = stats();
    if (s.align.count != count) {
      count = s.align.count;
      if (s.align.how == TFP_ARM_ALIGN_TENTATIVE) { CHECK(!tentative_ms); tentative_ms = clock_ms - 100000; }
      if (s.align.how == TFP_ARM_ALIGN_REST) { CHECK(!kept_ms); kept_ms = clock_ms - 100000; }
    }
    if (n == 25) tfp_arm_drive_rest_take(&seen); /* from here on the kept alignment is in use */
  }
  fclose(in);
  tfp_arm_drive_rest_take(&seen);
  printf("arm drive: the recording of a standing player: measured at %u ms, kept at %u ms; then %u measured, socket %.1f to %.1f mm / up to %.1f "
         "degrees off the rig's own, longest stillness %u ms\n", (unsigned)tentative_ms, (unsigned)kept_ms, (unsigned)seen.measured,
         (double)seen.least_off_m * 1000, (double)seen.most_off_m * 1000, (double)seen.most_off_degrees, (unsigned)seen.longest_still_ms);
  CHECK(count == 3 && stats().binds == 1 && tentative_ms == 375 && kept_ms == 1875);
  CHECK(seen.frames == 94 && seen.rest_frames == 94 && seen.how == TFP_ARM_ALIGN_KEPT && seen.measured >= 6 && seen.most_off_m < .020f &&
        seen.most_off_degrees < 6.5f && seen.longest_still_ms < 1200);
}

/* ---- the game sees its own socket (round 13, 2026-11-24) ----
 * The game's kind-6 evaluator seats the first-person eye by the rig's weapon socket (node 8; game+0x1287423 to
 * 0x1287785): it puts the rig so that the socket is at depth D before the eye. The model of it here: the eye's place
 * along the view is D less the socket's, the socket taken from the record the rig holds when the game next looks at
 * it, which is after the draw and whatever the drive does after the draw. With the game's values put back that record
 * is the game's own in every frame and the model eye does not move, whatever the body's hand does; with the written
 * values left, every move of the drawn socket along the view moves the eye the other way. */
static const float *view_axis(void) { return rig_world[TFP_GRAFT_RIG_EYE].values + 4; } /* the rig eye's forward: the Trace line's view= */
static float model_eye(void) {
  const float depth = .2102f; /* D as the game held it in the soaks of 2026-11-24 */
  const TfpGraftLocal socket = socket_shown();
  const float *root = rig_world[TFP_GRAFT_RIG_ROOT].values, *view = view_axis();
  float along = 0;
  for (unsigned i = 0; i < 3; i++) {
    float world = root[12 + i];
    for (unsigned j = 0; j < 3; j++) world += socket.position[j] * root[4 * j + i];
    along += world * view[i];
  }
  return depth - along;
}
/* The recorded body with its arms and gun `metres` further along the view: every node but the root and the head (the
 * arms are seen from the head, in the view's axes). */
static void pushed(float metres, TfpGraftMatrix *out) {
  memcpy(out, body_now, sizeof body_now);
  for (unsigned i = 1; i < TFP_GRAFT_BODY_NODES; i++)
    if (bn[i] != TFP_GRAFT_NAME_HEAD)
      for (unsigned k = 0; k < 3; k++) out[i].values[12 + k] += metres * view_axis()[k];
}
/* One tick and one primary draw `ms` after the one before, and what follows the draw. drawn: the rig as it was drawn. */
static bool frame_after(double ms, TfpGraftLocal drawn[TFP_GRAFT_RIG_NODES]) {
  static double clock;
  if (clock < (double)clock_ms) clock = (double)clock_ms;
  clock += ms, clock_ms = (uint64_t)clock;
  tfp_arm_drive_set_rest(clock_ms, stance, pose_key);
  const bool after = tfp_arm_drive_render(WORLD, true);
  if (drawn) rig_locals(drawn);
  if (after) tfp_arm_drive_after_render();
  return after;
}
static bool game_own(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  rig_locals(now);
  return !memcmp(now, game_locals, sizeof now);
}
/* A melee as the soak of 2026-11-24 had it (10:17:00): the hand and the gun 0.8 m along the view in 100 ms, 70 ms
 * there, back in 100 ms. */
static float melee_at(double ms) { return ms < 0 ? 0 : ms < 100 ? .8f * (float)(ms / 100) : ms < 170 ? .8f : ms < 270 ? .8f * (float)((270 - ms) / 100) : 0; }
static void test_game_sees_its_own_socket(void) {
  static const double times[] = {8, 16.7, 33.3, 50};
  /* what the binder asks for: put back, unless arms_live_keep.txt is beside the DLL; arms_live_restore.txt changes nothing */
  CHECK(tfp_arm_drive_put_back(false, false) && tfp_arm_drive_put_back(false, true) && !tfp_arm_drive_put_back(true, false) && !tfp_arm_drive_put_back(true, true));
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES];
  static TfpGraftLocal put_back[64][TFP_GRAFT_RIG_NODES], kept[TFP_GRAFT_RIG_NODES];
  float sock[64];
  for (unsigned at = 0; at < 4; at++) {
    const double dt = times[at];
    const unsigned frames = (unsigned)(400 / dt) + 2 < 64 ? (unsigned)(400 / dt) + 2 : 64;
    /* put back after every draw: the rule */
    rest_start();
    tfp_arm_drive_set(true, true, 1);
    CHECK(frame_after(dt, NULL) && game_own());
    const float eye = model_eye();
    CHECK(fabsf(stats().draw.sock_m) < .0005f && stats().draw.mode == TFP_ARM_DRAW_PUT_BACK); /* aligned on the rig's own socket */
    float most = 0;
    for (unsigned n = 0; n < frames; n++) {
      const float push = melee_at(n * dt - 30);
      pushed(push, body), body_is(body);
      CHECK(frame_after(dt, put_back[n]));
      /* drawn: the body's arms, the socket where the hand is; the Trace line's sock= says how far that is from the game's
       * own along the view (the rig's placement node turns the drawn arms a little against the view: within 6 %) */
      sock[n] = stats().draw.sock_m;
      CHECK(fabsf(sock[n] - push) <= .06f * push + .0005f);
      if (push > most) most = push;
      /* and when the game next looks: its own 63 records, to the bit, and so its own eye */
      CHECK(game_own() && stats().owned == 0 && model_eye() == eye);
    }
    CHECK(most > .5f && stats().binds == 1 && !stats().refused && stats().draw.count == frames + 1);
    /* the written values left (arms_live_keep.txt, the default until round 13): the same picture of the arms, bit for
     * bit, and the model eye thrown about by them */
    rest_start();
    CHECK(!frame_after(dt, NULL));
    CHECK(model_eye() == eye && stats().draw.mode == TFP_ARM_DRAW_KEPT);
    float before = eye, step = 0, jerk = 0, far = 0;
    for (unsigned n = 0; n < frames; n++) {
      pushed(melee_at(n * dt - 30), body), body_is(body);
      CHECK(!frame_after(dt, kept));
      CHECK(!memcmp(kept, put_back[n], sizeof kept));
      const float now = model_eye();
      CHECK(stats().draw.sock_m == sock[n] && fabsf((eye - now) - sock[n]) < .0002f); /* sock= is how far the eye was thrown */
      if (fabsf((now - before) - step) > jerk) jerk = fabsf((now - before) - step);
      if (fabsf(now - eye) > far) far = fabsf(now - eye);
      step = now - before, before = now;
    }
    CHECK(far > .5f);
    if (dt > 33 && dt < 34) CHECK(jerk >= .06f); /* over the judge's limit in a frame at 30 a second */
  }
}
/* The same through the two things of the mod's own that move the written socket with the body still: the aim fade
 * (the copy's weight 1 to 0 to 1 in 120 ms each way, the body's socket 0.455 m from the rig's own) and an alignment
 * taken at a rest and eased in over 150 ms. */
static void test_fade_and_ease_under_put_back(void) {
  static const double times[] = {8, 16.7, 33.3, 50};
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES];
  for (unsigned at = 0; at < 4; at++) {
    const double dt = times[at];
    rest_start();
    tfp_arm_drive_set(true, true, 1);
    CHECK(frame_after(dt, NULL));
    const float eye = model_eye();
    pushed(.455f, body), body_is(body);
    stance = TFP_ARM_REST_NONE; /* aiming: not a rest, nothing is measured */
    CHECK(frame_after(dt, NULL));
    const float full = stats().draw.sock_m;
    CHECK(fabsf(full - .455f) < .03f && game_own() && model_eye() == eye);
    float least = 1, most = 0;
    for (double ms = 0; ms <= 360; ms += dt) {
      const float weight = ms < 120 ? 1 - (float)(ms / 120) : ms < 240 ? 0 : ms < 360 ? (float)((ms - 240) / 120) : 1;
      tfp_arm_drive_set(true, true, weight);
      const bool after = frame_after(dt, NULL);
      CHECK(after == (weight > 0)); /* at weight 0 the targets are the game's own: nothing was written */
      CHECK(fabsf(stats().draw.sock_m - full * weight) < .002f);
      if (stats().draw.sock_m < least) least = stats().draw.sock_m;
      if (stats().draw.sock_m > most) most = stats().draw.sock_m;
      CHECK(game_own() && model_eye() == eye);
    }
    CHECK(least < .001f && most > .3f);
    /* at rest there, 0.455 m off: measured after 350 ms, shown at once (nothing is kept for the weapon) and eased */
    tfp_arm_drive_set(true, true, 1);
    stance = TFP_ARM_REST_STAND;
    const uint64_t count = stats().align.count;
    float last = 1;
    bool eased = false;
    for (double ms = 0; ms <= 700; ms += dt) {
      CHECK(frame_after(dt, NULL) || fabsf(stats().draw.sock_m) < .0005f);
      if (stats().align.count != count) eased = true;
      last = stats().draw.sock_m;
      CHECK(game_own() && model_eye() == eye);
    }
    CHECK(eased && stats().align.eased && stats().align.moved_m > .4f && fabsf(last) < .001f);
  }
}
/* The hold's edge (the soak of 2026-11-24: in 53 of 149 holds the eye made one step of 0.06 to 0.54 m along the view
 * 66 ms after "State: holding"; the socket going from written to the game's own). The drawn socket 0.2 m off along
 * the view, a hold begins: with the values put back in every frame the hold changes nothing the game sees. */
static void test_hold_begins_under_put_back(void) {
  static const double times[] = {8, 16.7, 33.3, 50};
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES];
  for (unsigned at = 0; at < 4; at++) {
    const double dt = times[at];
    for (int keep = 0; keep < 2; keep++) {
      rest_start();
      tfp_arm_drive_set(true, !keep, 1);
      stance = TFP_ARM_REST_NONE; /* an action: no rest is measured, the entry's alignment stays */
      CHECK(frame_after(dt, NULL) == !keep);
      const float eye = model_eye();
      pushed(.2f, body), body_is(body);
      float worst = 0, before = 0;
      for (unsigned n = 0; n < 12; n++) {
        if (n == 6) tfp_arm_drive_set_hold_ready(true), tfp_arm_drive_set_hold(true); /* the tick before this draw sees the action */
        CHECK(frame_after(dt, NULL) == (!keep || n >= 6));
        CHECK(fabsf(stats().draw.sock_m - .2f) < .012f && stats().draw.mode == (n >= 6 ? TFP_ARM_DRAW_HOLD : keep ? TFP_ARM_DRAW_KEPT : TFP_ARM_DRAW_PUT_BACK));
        const float now = model_eye();
        if (n && fabsf(now - before) > worst) worst = fabsf(now - before);
        before = now;
        if (!keep) CHECK(game_own() && now == eye);
      }
      CHECK(stats().binds == 1 && !stats().refused);
      if (keep) CHECK(fabsf(worst - stats().draw.sock_m) < .0002f && worst > .18f && fabsf(before - eye) < .0005f); /* the fault: the whole 0.2 m in the hold's first frame */
      else CHECK(worst == 0);
      tfp_arm_drive_set_hold(false), tfp_arm_drive_set_hold_ready(false);
    }
  }
}


/* ---- the support hand on the weapon's grip (round 23; src/offhand_grip.h) ----
 * The game pins the body's left hand on the gun's grip node in the world while the rig is the view. Here the gun hangs
 * on the rig's socket as the rig shows it, and its grip node (name 67C94E4B) is put where the recorded body's left hand
 * is: what the game does. The drawn left hand is then to be on that node as the drive draws the gun. */
#define GRIP_NAME_T UINT32_C(0x67c94e4b)
static unsigned body_left_hand(void) {
  for (unsigned i = 0; i < TFP_GRAFT_BODY_NODES; i++) if (bn[i] == TFP_GRAFT_NAME_L_HAND) return i;
  CHECK(!"the body has a left hand");
  return 0;
}
/* The gun (and, with a foregrip, the optic standing in for one) evaluated on the rig's own socket; grip nodes on gun
 * node 2 and optic node 1; `on_gun`, `on_optic`: where each is, relative to the body's left hand (NULL: no such node). */
static void grip_world(const TfpGraftMatrix *gun_root, const float *on_gun, const float *on_optic) {
  put(worlds_of(GUN), gun_root, 64);
  put(worlds_of(GUN) + 64, gun_root, 64); /* node 1, the optic's mount: at the root */
  put(worlds_of(OPTIC), gun_root, 64);
  const TfpGraftMatrix hand = body_now[body_left_hand()];
  if (on_gun) {
    TfpGraftMatrix g = hand;
    for (unsigned i = 0; i < 3; i++) g.values[12 + i] += on_gun[i];
    n32(names_of(GUN) + 2 * 4, GRIP_NAME_T), put(worlds_of(GUN) + 2 * 64, &g, 64);
  }
  if (on_optic) {
    TfpGraftMatrix g = hand;
    for (unsigned i = 0; i < 3; i++) g.values[12 + i] += on_optic[i];
    n32(names_of(OPTIC) + 1 * 4, GRIP_NAME_T), put(worlds_of(OPTIC) + 64, &g, 64);
  }
}
/* The drawn hand (rig node 13) and socket (node 8) in node 7's frame, from the rig's locals as written. */
static void drawn(TfpGraftMatrix *hand, TfpGraftMatrix *socket) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  rig_locals(now);
  const TfpGraftMatrix upper = tfp_graft_local_matrix(&now[10]), fore = tfp_graft_local_matrix(&now[12]), h = tfp_graft_local_matrix(&now[13]);
  const TfpGraftMatrix elbow = tfp_graft_product(&fore, &upper);
  *hand = tfp_graft_product(&h, &elbow);
  *socket = tfp_graft_local_matrix(&now[TFP_GRAFT_RIG_SOCKET]);
}
static float grip_m(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  float x = a->values[12] - b->values[12], y = a->values[13] - b->values[13], z = a->values[14] - b->values[14];
  return sqrtf(x * x + y * y + z * z);
}
static float grip_degrees(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  const TfpOgFrame x = tfp_og_frame(a), y = tfp_og_frame(b);
  return (float)(tfp_og_angle(x.r, y.r) * 180 / TFP_OG_PI);
}
/* One driven frame under put-back at clock `now`: the drawn hand and socket, then the game's values back. */
static void grip_draw(uint64_t now, TfpGraftMatrix *hand, TfpGraftMatrix *socket) {
  tfp_arm_drive_set_rest(now, TFP_ARM_REST_NONE, 0);
  const bool after = tfp_arm_drive_render(WORLD, true); /* false only when nothing was written (weight 0) */
  drawn(hand, socket);
  tfp_arm_drive_after_draw(); /* src/render_slot.c: after the draw, before the put-back */
  if (after) tfp_arm_drive_after_render();
}
/* Where the grip is, relative to the socket, in the game: the hand drawn there sits on it. */
static TfpGraftMatrix grip_on_socket(const float *offset) {
  TfpGraftMatrix g = body_now[body_left_hand()];
  for (unsigned i = 0; i < 3; i++) g.values[12 + i] += offset[i];
  return tfp_graft_relative(&g, &rig_world[TFP_GRAFT_RIG_SOCKET]);
}

static void test_grip_holds(void) {
  static const float zero[3] = {0, 0, 0};
  TfpGraftMatrix hand, socket, first_hand, first_socket;
  fresh();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  tfp_arm_drive_set(true, true, 1);
  /* switched off (the default): the drive is what it was, the hand where the body's pose puts it, 0.3 m and more from the grip */
  grip_draw(1000, &first_hand, &first_socket);
  const TfpGraftMatrix want = grip_on_socket(zero), held_at = tfp_graft_product(&want, &first_socket);
  const float before = grip_m(&first_hand, &held_at);
  CHECK(before > .25f && before < TFP_OG_SHIFT_M);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.frames && g.state == TFP_ARM_GRIP_OFF);
  tfp_arm_drive_set_grip(true, false);
  float last = before;
  uint64_t t = 1000;
  for (int i = 1; i <= 30; i++) {
    grip_draw(t += 16, &hand, &socket);
    const TfpGraftMatrix at = tfp_graft_product(&want, &socket);
    const float now = grip_m(&hand, &at);
    if (i == 1) CHECK(now == last); /* its first frame has no time before it: nothing moves yet */
    else if (i < 5) CHECK(now < last); /* on its way */
    last = now;
    CHECK(!memcmp(&socket, &first_socket, sizeof socket)); /* the gun is drawn where it was: only the arm moves */
  }
  const TfpGraftMatrix at = tfp_graft_product(&want, &socket);
  printf("arm drive: grip: the drawn left hand from the grip: %.3f m / %.1f degrees with the grip off, %.4f m / %.2f degrees on it\n",
         (double)before, (double)grip_degrees(&first_hand, &held_at), (double)grip_m(&hand, &at), (double)grip_degrees(&hand, &at));
  CHECK(grip_m(&hand, &at) < .001f && grip_degrees(&hand, &at) < .01f);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.frames == 30 && g.held > 10 && g.state == TFP_ARM_GRIP_HELD && g.found && !g.attachment && g.nodes == 1 && g.units == 1);
  CHECK(g.body_m < .001f && g.to_m < .001f && g.weight == 1 && g.step_degrees <= g.limit_degrees + 1e-3f && g.limit_degrees > 11 && g.limit_degrees < 12);
  CHECK(strstr(tfp_arm_drive_grip_line(&g), "30 frames") && strstr(tfp_arm_drive_grip_line(&g), "the reach wrote the rig's hand on the grip; the gun's own grip node"));
  /* round 36: a gun whose only grip node is its own; the optic hangs on it without one. The units line says so, once */
  CHECK(g.tree_units == 2 && g.listed == 2 && g.target_unit == 0 && g.gate_unit == 0 && g.target_node == 2 && g.gate_node == 2);
  const char *units = tfp_arm_drive_grip_units_line(&g, true);
  CHECK(units && strstr(units, "the gun's units: 2, 1 with a grip node: [0] the gun 0000000000000000, 4 nodes, grip node 2; "
                               "[1] on [0] node 1 (00000000) 0000000000000000, 2 nodes, no grip node"));
  CHECK(!tfp_arm_drive_grip_units_line(&g, true) && tfp_arm_drive_grip_units_line(&g, false));
  /* the rest of the arm and the right side are the drive's: only nodes 10, 12, 13 and what hangs on them moved */
  TfpGraftLocal with[TFP_GRAFT_RIG_NODES], without[TFP_GRAFT_RIG_NODES];
  tfp_arm_drive_set_rest(t += 16, TFP_ARM_REST_NONE, 0);
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(with);
  tfp_arm_drive_after_render();
  tfp_arm_drive_set_grip(false, false);
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  /* switched off it went back to the body's pose and holds nothing of the reach */
  CHECK(!memcmp(&hand, &first_hand, sizeof hand));
  tfp_arm_drive_set_rest(t += 16, TFP_ARM_REST_NONE, 0);
  CHECK(tfp_arm_drive_render(WORLD, true));
  rig_locals(without);
  tfp_arm_drive_after_render();
  for (unsigned n = 0; n < TFP_GRAFT_RIG_NODES; n++) {
    const bool corrected = n == 10 || n == 12 || n == 13;
    CHECK(corrected ? memcmp(with[n].basis, without[n].basis, 36) != 0 : !memcmp(&with[n], &without[n], 64));
    CHECK(!memcmp(with[n].position, without[n].position, 12)); /* bone lengths: positions never change */
  }
}
/* Round 26, from the feel.52 Grip: lines: a grip further forward along the gun than the recorded one (a foregrip or
 * vertical grip), so that it is 1.05 of the drawn arm's length from the drawn shoulder, where the logged hand stopped
 * 0.03 to 0.05 m short of it (the 97 % straightening limit). The hand is to be on it, the shoulder forward. */
static void test_grip_reach_forward(void) {
  static const float zero[3] = {0, 0, 0};
  TfpGraftMatrix hand, socket;
  /* the body's hand stays on the node (the game pins it there); the gun's root 0.19 m further back along it puts the
   * node 0.19 m further forward on the gun, as the rig draws it */
  TfpGraftMatrix root = rig_world[TFP_GRAFT_RIG_SOCKET];
  for (unsigned i = 0; i < 3; i++) root.values[12 + i] -= .19f * root.values[4 + i];
  fresh();
  grip_world(&root, zero, NULL);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  float most_step = 0;
  for (int i = 0; i < 60; i++) {
    grip_draw(t += 33, &hand, &socket);
    if (i == 29) { TfpArmDriveGrip g; tfp_arm_drive_grip_take(&g); }
  }
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  most_step = g.held_step_degrees;
  const TfpGraftMatrix want = tfp_graft_relative(&body_now[body_left_hand()], &root), at = tfp_graft_product(&want, &socket);
  printf("arm drive: grip %.2f of the arm's length from the shoulder: the drawn hand %.4f m from it, the shoulder %.3f m forward, held step %.2f degrees\n",
         (double)g.reach, (double)grip_m(&hand, &at), (double)g.shoulder_m, (double)most_step);
  CHECK(g.reach > 1.02f && g.reach < 1.10f);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.held == 30 && grip_m(&hand, &at) < .001f && grip_degrees(&hand, &at) < .01f && g.to_m < .001f);
  CHECK(fabsf(g.shoulder_m - (g.reach - (float)TFP_OG_STRETCH) * (float)(.3027 + .2872)) < .002f && g.most_shoulder_m >= g.shoulder_m);
  CHECK(most_step < 1 && !g.cut && !g.out_of_reach && !g.too_far);
  const char *line = tfp_arm_drive_grip_line(&g);
  CHECK(strstr(line, "reach 1.0") && strstr(line, "shoulder forward 0.0") && strstr(line, "0 frames cut, not taken: 0 out of reach, 0 too far"));
  /* the fake engine does not evaluate the rig and gun again after the write: what it reads is what the game held. The
   * hand as drawn is a line of its own since round 36b (test_grip_drawn_line) */
  CHECK(g.drawn && !strstr(line, "as written") && strstr(tfp_arm_drive_grip_drawn_line(&g), "as written at the hip (30 frames, 30 held)"));
  /* aiming fading in or out (the copy's weight under 1): measured too since round 36b, apart from the hip */
  tfp_arm_drive_set(true, true, .5f);
  for (int i = 0; i < 10; i++) grip_draw(t += 33, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.held == 10 && g.drawn && !g.hip.frames && g.aim.frames == 10 && g.aim.held == 10);
  CHECK(strstr(tfp_arm_drive_grip_drawn_line(&g), "as written at the hip: not measured; as written while aiming (10 frames, 10 held)"));
  tfp_arm_drive_set(true, true, 1);
  for (int i = 0; i < 10; i++) grip_draw(t += 33, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.drawn && g.hip.frames == 10 && !g.aim.frames);
  CHECK(strstr(tfp_arm_drive_grip_drawn_line(&g), "while aiming: not measured"));
}
/* A foregrip: its own node, where the body's hand is, and the gun's own node 17 cm from there: the foregrip's is held. */
static void test_grip_foregrip(void) {
  static const float zero[3] = {0, 0, 0}, gun_own[3] = {0, .17f, 0};
  TfpGraftMatrix hand, socket;
  fresh();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], gun_own, zero);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  const TfpGraftMatrix want = grip_on_socket(zero), at = tfp_graft_product(&want, &socket);
  CHECK(grip_m(&hand, &at) < .001f);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  CHECK(g.found && g.attachment && g.nodes == 2 && g.units == 2 && g.state == TFP_ARM_GRIP_HELD);
  CHECK(strstr(tfp_arm_drive_grip_line(&g), "an attachment's grip node (2 grip nodes on 2 of the gun's units)"));
  /* the gun evaluated a frame behind its rig (root and nodes 4 cm off together): the grip read through the gun's own
   * matrices is the same relation, and the hand stays on it */
  TfpGraftMatrix behind = rig_world[TFP_GRAFT_RIG_SOCKET];
  behind.values[12] += .04f;
  static const float shifted[3] = {.04f, 0, 0}, shifted_gun[3] = {.04f, .17f, 0};
  grip_world(&behind, shifted_gun, shifted);
  for (int i = 0; i < 3; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(grip_m(&hand, &at) < .002f);
}
/* Round 36 (the user's R-4 Hyena, "Hand on foregrip attachments is not working"): the game holds the body's left hand on
 * the gun's OWN grip node, while a fitted vertical grip carries its own node further forward (the Hyena's standard vertical
 * grip, mounted on the gun's attach_underbarrel node 7950E36E, has its node 0.169 m from the gun's: filediver, the unit
 * files). The hand is to go on the grip, the attachment's node; the body's hand on the gun's node is what says the game pins
 * it. Here the optic stands in for the grip unit, its node 0.12 m forward along the gun and 0.04 m down. */
enum { FOREGRIP = 603 };
static void grip_resources(void) {
  const uint64_t gun = UINT64_C(0xe5796355a8fd67e0);
  put(object_of(GUN) + 0x358, &gun, 8);
  n32(names_of(GUN) + 1 * 4, UINT32_C(0x7950e36e)); /* attach_underbarrel */
}
/* The grip fitted: a new unit, the gun's first child (the optic its sibling), on gun node 1, its grip node at `offset`
 * from the body's left hand. */
static void fit_grip(const float *offset) {
  const uint64_t grip = UINT64_C(0xf9df21c8e52cac95);
  make_unit(FOREGRIP, 2, object_of(GUN), (1u << 16) | 2);
  put(object_of(FOREGRIP) + 0x358, &grip, 8);
  p64(object_of(GUN) + 0x1d8, object_of(FOREGRIP)), p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
  put(worlds_of(FOREGRIP), &rig_world[TFP_GRAFT_RIG_SOCKET], 64);
  TfpGraftMatrix g = body_now[body_left_hand()];
  for (unsigned i = 0; i < 3; i++) g.values[12 + i] += offset[i];
  n32(names_of(FOREGRIP) + 1 * 4, GRIP_NAME_T), put(worlds_of(FOREGRIP) + 64, &g, 64);
}
static void forward_of_socket(float along, float up, float *out) {
  const float *s = rig_world[TFP_GRAFT_RIG_SOCKET].values;
  for (unsigned i = 0; i < 3; i++) out[i] = along * s[4 + i] + up * s[8 + i];
}
static void test_grip_foregrip_body_on_gun(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  /* first the gun alone, held on its own node; then the grip is fitted: the hand goes there within the step limits */
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && !g.attachment && g.target_unit == 0);
  fit_grip(ahead);
  const TfpGraftMatrix want = grip_on_socket(ahead), own = grip_on_socket(zero);
  TfpGraftMatrix at = tfp_graft_product(&want, &socket);
  const float from_own = grip_m(&want, &own);
  const float first = grip_m(&hand, &at);
  int frames = 0;
  for (; frames < 60; frames++) {
    grip_draw(t += 16, &hand, &socket);
    at = tfp_graft_product(&want, &socket);
    const float now = grip_m(&hand, &at);
    CHECK(now <= first + .01f); /* on its way: the joints' limits allow a wobble, not a turn back to the gun's own node */
    tfp_arm_drive_grip_take(&g);
    CHECK(g.step_degrees <= g.limit_degrees + 1e-3f);
    if (now < .001f && grip_degrees(&hand, &at) < .01f) break;
  }
  printf("arm drive: grip: a vertical grip fitted %.3f m from the gun's own node, the body's hand on the gun's: the drawn hand on the "
         "grip after %d frames, %.4f m / %.2f degrees from it\n", (double)from_own, frames + 1, (double)grip_m(&hand, &at), (double)grip_degrees(&hand, &at));
  CHECK(frames < 40 && grip_m(&hand, &at) < .001f && grip_degrees(&hand, &at) < .01f);
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.held == 30 && g.found && g.attachment && g.nodes == 2 && g.units == 2 && g.body_m < .001f);
  CHECK(g.target_unit == 1 && g.target_node == 1 && g.gate_unit == 0 && g.gate_node == 2 && g.drawn);
  CHECK(grip_m(&hand, &at) < .001f && g.step_degrees <= g.limit_degrees + 1e-3f);
  CHECK(strstr(tfp_arm_drive_grip_line(&g), "the reach wrote the rig's hand on the grip; an attachment's grip node (2 grip nodes on 2 of the gun's units), the body's hand 0.000 m from the gun's own"));
  const char *units = tfp_arm_drive_grip_units_line(&g, false);
  CHECK(strstr(units, "the gun's units: 3, 2 with a grip node: [0] the gun e5796355a8fd67e0, 4 nodes, grip node 2; [1] on [0] node 1 (7950e36e) "
                      "f9df21c8e52cac95, 2 nodes, grip node 1; [2] on [0] node 1 (7950e36e) 0000000000000000, 2 nodes, no grip node"));
  /* steady: the target stays the grip's while the body's hand stays on the gun's own node (no drift between the two) */
  TfpGraftMatrix before = hand;
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(!memcmp(&hand, &before, sizeof hand));
  /* the body's hand leaves the gun (a reload): the arm goes back to the body's pose; then back on the grip */
  static const float far[3] = {.2f, 0, 0};
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], far, NULL);
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_FREE);
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.target_unit == 1 && grip_m(&hand, &at) < .001f);
}
/* Round 36b (E of the Adjudicator diagnosis): the BR-14's standard vertical grip has its node 0.084 m straight below the gun's
 * own, nearer than the 0.10 m the latch keeps a node for. Wherever the body's hand is latched (on the gun's own node, on the
 * attachment's, or between the two inside the keep), the hand holds the attachment's node and never the gun's own. */
static void test_grip_attachment_never_gun_own(void) {
  float below[3], between[3];
  forward_of_socket(0, -.084f, below);
  forward_of_socket(0, -.05f, between);
  TfpGraftMatrix hand, socket;
  fresh();
  grip_resources();
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  /* where the two nodes are from the body's hand (the test world puts nodes against the hand, so the hand moving is the
   * nodes moving the other way): on the gun's own node; 0.05 m below it, the latch keeping the gun's own (0.034 m from
   * the attachment's: neither pins); on the attachment's; back on the gun's own */
  float gun[4][3], att[4][3];
  for (unsigned i = 0; i < 3; i++) {
    gun[0][i] = 0, att[0][i] = below[i];
    gun[1][i] = -between[i], att[1][i] = below[i] - between[i];
    gun[2][i] = -below[i], att[2][i] = 0;
    gun[3][i] = 0, att[3][i] = below[i];
  }
  static const int32_t gate[4] = {0, 0, 1, 0};
  for (unsigned phase = 0; phase < 4; phase++) {
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], gun[phase], NULL);
    fit_grip(att[phase]);
    TfpArmDriveGrip g = {0};
    for (int i = 0; i < 60; i++) {
      grip_draw(t += 16, &hand, &socket);
      tfp_arm_drive_grip_take(&g);
      CHECK(g.found && g.attachment && g.target_unit == 1); /* every frame: never the gun's own */
    }
    CHECK(g.state == TFP_ARM_GRIP_HELD && g.gate_unit == gate[phase]);
    const TfpGraftMatrix want = grip_on_socket(att[phase]), at = tfp_graft_product(&want, &socket);
    CHECK(grip_m(&hand, &at) < .001f);
  }
  printf("arm drive: grip: an attachment's node 0.084 m below the gun's own: held whichever node the body's hand is latched on\n");
}
/* Round 36b (A of the Adjudicator diagnosis): the hand as drawn, which the Grip line has to prove each cause with: the
 * wrist (rig node 13) from the node it holds, its turn from the node's, the palm (0.05 m along each one's X) from the
 * node's palm point, the fingers' curl (middle and index, joints 1 to 2, X to X) and the wrist from the gun's own node; at
 * the hip and while aiming apart. Here the rig's evaluated matrices are put by hand (the fake engine does not evaluate)
 * and each number is checked against them; and the two lines stay inside say()'s 700 characters, whatever the numbers. */
static void put_rig_world(unsigned node, const TfpGraftMatrix *m) { put(worlds_of(RIG) + 64 * (uintptr_t)node, m, 64); }
static TfpGraftMatrix own_turn(const TfpGraftMatrix *m, unsigned row, double degrees) {
  TfpOgFrame f = tfp_og_frame(m);
  double axis[3];
  memcpy(axis, f.r[row], sizeof axis);
  tfp_og_turn_rows(f.r, axis, degrees * TFP_OG_PI / 180);
  TfpGraftMatrix out = *m;
  for (unsigned i = 0; i < 3; i++)
    for (unsigned j = 0; j < 3; j++) out.values[4 * i + j] = (float)f.r[i][j];
  return out;
}
static void test_grip_drawn_line(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  fit_grip(ahead);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  /* the node it holds, the gun's own, and the drawn wrist: 1 cm along the node's X from it, turned 30 degrees about its Y */
  TfpGraftMatrix node = body_now[body_left_hand()], own = node;
  for (unsigned i = 0; i < 3; i++) node.values[12 + i] += ahead[i];
  TfpGraftMatrix wrist = own_turn(&node, 1, 30);
  for (unsigned i = 0; i < 3; i++) wrist.values[12 + i] += .01f * node.values[i];
  put_rig_world(13, &wrist);
  /* the fingers: middle 1 to 2 turned 60 degrees, index 1 to 2 turned 40 */
  const TfpGraftMatrix m2 = own_turn(&wrist, 1, 60), i2 = own_turn(&wrist, 1, 40);
  put_rig_world(20, &wrist), put_rig_world(21, &m2), put_rig_world(23, &wrist), put_rig_world(24, &i2);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  double palm[3];
  for (unsigned i = 0; i < 3; i++) palm[i] = wrist.values[12 + i] + .05 * wrist.values[i] - node.values[12 + i] - .05 * node.values[i];
  const double palm_m = tfp_og_len(palm), own_m = grip_m(&wrist, &own);
  printf("arm drive: grip as drawn: wrist %.4f m, turned %.2f degrees, palm %.4f m, fingers %.2f degrees, %.4f m from the gun's own node\n",
         (double)g.hip.m, (double)g.hip.turn, (double)g.hip.palm_m, (double)g.hip.curl, (double)g.hip.own_m);
  CHECK(g.drawn && g.hip.frames == 5 && g.hip.held == 5 && !g.aim.frames);
  CHECK(fabsf(g.hip.m - .01f) < 1e-5f && fabsf(g.hip.most_m - .01f) < 1e-5f);
  CHECK(fabsf(g.hip.turn - 30) < .01f && fabsf(g.hip.most_turn - 30) < .01f);
  CHECK(fabs(g.hip.palm_m - palm_m) < 1e-5 && fabs(g.hip.most_palm_m - palm_m) < 1e-5);
  CHECK(fabsf(g.hip.curl - 50) < .01f && fabsf(g.hip.least_curl - 50) < .01f);
  CHECK(fabs(g.hip.own_m - own_m) < 1e-5);
  const char *line = tfp_arm_drive_grip_drawn_line(&g);
  CHECK(line && strstr(line, "as written at the hip (5 frames, 5 held): the hand 0.010 m from the grip (most 0.010), turned 30.0 degrees (most 30.0), palm "));
  CHECK(strstr(line, "fingers curled 50.0 degrees (least 50.0)") && strstr(line, "m from the gun's own node; as written while aiming: not measured"));
  /* aiming: the same numbers in the other half */
  tfp_arm_drive_set(true, true, 0);
  for (int i = 0; i < 3; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  /* (the weight dropped at once, not over arm_weight.h's 120 ms: the arm eases to the grip on the game's aim pose, so these
   * frames are measured, not yet held) */
  CHECK(!g.hip.frames && g.aim.frames == 3 && fabsf(g.aim.m - .01f) < 1e-5f && fabsf(g.aim.curl - 50) < .01f);
  CHECK(strstr(tfp_arm_drive_grip_drawn_line(&g), "as written at the hip: not measured; as written while aiming (3 frames, "));
  CHECK(strstr(tfp_arm_drive_grip_drawn_line(&g), " held): the hand 0.010 m from the grip"));
  /* the body's hand off the gun (a reload): nothing measured, no line */
  static const float far[3] = {.3f, 0, 0};
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], far, NULL);
  for (int i = 0; i < 3; i++) grip_draw(t += 16, &hand, &socket); /* (the first: the body's hand may trail the node by a frame) */
  tfp_arm_drive_grip_take(&g);
  for (int i = 0; i < 3; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_FREE && !g.drawn && !tfp_arm_drive_grip_drawn_line(&g));
  /* the longest lines say() is ever given: within its 700 characters with "Grip: " before them */
  TfpArmDriveGrip big;
  memset(&big, 0, sizeof big);
  big.frames = big.held = big.nodes = big.units = big.cut = big.out_of_reach = big.too_far = UINT32_MAX;
  big.state = TFP_ARM_GRIP_FREE, big.found = true, big.attachment = true, big.target_unit = 1, big.gate_unit = 0;
  big.body_m = big.to_m = big.most_to_m = big.reach = big.most_reach = big.shoulder_m = big.most_shoulder_m = -999999.f;
  big.step_degrees = big.limit_degrees = big.weight = big.held_step_degrees = big.body_degrees = -999999.f;
  big.drawn = true;
  big.gate = TFP_ARM_GATE_NOT_AT_REST, big.taken = big.let_far = big.let_fast = big.let_action = UINT32_MAX;
  big.gun_mps = big.most_held_mps = -999999.f;
  TfpArmDriveDrawn *const b[2] = {&big.hip, &big.aim};
  for (unsigned k = 0; k < 2; k++) {
    b[k]->frames = b[k]->held = UINT32_MAX;
    b[k]->m = b[k]->most_m = b[k]->turn = b[k]->most_turn = b[k]->palm_m = b[k]->most_palm_m = b[k]->curl = b[k]->least_curl = b[k]->own_m = -999999.f;
  }
  for (uint32_t state = 0; state < TFP_ARM_GRIPS; state++) {
    big.state = state;
    for (uint32_t gate = 0; gate < TFP_ARM_GATES; gate++) {
      big.gate = gate, big.gun_mps = gate % 2 ? -1.f : -999999.f;
      CHECK(strlen(tfp_arm_drive_grip_line(&big)) + 6 < 700 && strlen(tfp_arm_drive_grip_gate_line(&big)) + 12 < 700);
    }
  }
  big.gate = TFP_ARM_GATE_NOT_AT_REST, big.gun_mps = -999999.f;
  CHECK(strlen(tfp_arm_drive_grip_drawn_line(&big)) + 6 < 700);
  printf("arm drive: grip lines at most %zu and %zu characters (say() keeps 699)\n", strlen(tfp_arm_drive_grip_line(&big)) + 6,
         strlen(tfp_arm_drive_grip_drawn_line(&big)) + 6);
}
/* Round 36: a grip unit that is not a child of the gun but hangs on one of its nodes from elsewhere (a child of the rig
 * whose external array is the gun's): seen, listed as from elsewhere, and held. */
static void test_grip_mounted_from_rig(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  fresh();
  grip_resources();
  make_unit(LOOSE_GRIP, 2, object_of(RIG), (1u << 16) | 2);
  p64(object_of(LOOSE_GRIP) + 0x78, worlds_of(GUN));
  { const uint64_t grip = UINT64_C(0x177863efec0c9807); put(object_of(LOOSE_GRIP) + 0x358, &grip, 8); }
  p64(object_of(RIG) + 0x1d8, object_of(LOOSE_GRIP)); /* the rig's first child; the gun is not in this list here */
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  put(worlds_of(LOOSE_GRIP), &rig_world[TFP_GRAFT_RIG_SOCKET], 64);
  {
    TfpGraftMatrix g = body_now[body_left_hand()];
    for (unsigned i = 0; i < 3; i++) g.values[12 + i] += ahead[i];
    n32(names_of(LOOSE_GRIP) + 1 * 4, GRIP_NAME_T), put(worlds_of(LOOSE_GRIP) + 64, &g, 64);
  }
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  const TfpGraftMatrix want = grip_on_socket(ahead), at = tfp_graft_product(&want, &socket);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.attachment && g.nodes == 2 && g.units == 2 && g.tree_units == 3 && g.target_unit == 2);
  CHECK(grip_m(&hand, &at) < .001f && grip_degrees(&hand, &at) < .01f);
  const char *units = tfp_arm_drive_grip_units_line(&g, false);
  CHECK(strstr(units, "[2] from elsewhere, on [0] node 1 (7950e36e) 177863efec0c9807, 2 nodes, grip node 1"));
  /* a unit of the rig that hangs on the rig, not on the gun, is not taken */
  p64(object_of(LOOSE_GRIP) + 0x78, worlds_of(RIG));
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.tree_units == 2 && !g.attachment && g.target_unit == 0);
}
/* Round 36b (B of the Adjudicator diagnosis): held on an attachment's grip node, the hand closes round the grip: each finger
 * joint (rig nodes 14 to 28, thumb joint 1 left the body's) turned about its own +Y towards the grip's curl by the grip's
 * weight; positions kept. Never on the gun's own node (test_grip_holds: only nodes 10, 12, 13 differ there), and back to
 * the body's fingers when let go. */
static double rig_curl(const TfpGraftLocal *l) { return tfp_gf_curl(l) * 180 / TFP_OG_PI; }
static void drawn_locals(uint64_t now, TfpGraftLocal out[TFP_GRAFT_RIG_NODES]) {
  tfp_arm_drive_set_rest(now, TFP_ARM_REST_NONE, 0);
  const bool after = tfp_arm_drive_render(WORLD, true);
  rig_locals(out);
  if (after) tfp_arm_drive_after_render();
}
static void test_grip_fingers_close(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  for (int aiming = 0; aiming < 2; aiming++) {
    TfpGraftLocal plain[TFP_GRAFT_RIG_NODES], held[TFP_GRAFT_RIG_NODES], easing[TFP_GRAFT_RIG_NODES], back[TFP_GRAFT_RIG_NODES];
    fresh();
    grip_resources();
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    fit_grip(ahead);
    tfp_arm_drive_set(true, true, aiming ? 0 : 1);
    uint64_t t = 1000;
    drawn_locals(t, plain); /* the grip off: the body's fingers (aiming: the game's) */
    tfp_arm_drive_set_grip(true, false);
    drawn_locals(t += 16, easing);
    drawn_locals(t += 16, easing); /* on its way: part of the curl */
    TfpArmDriveGrip g;
    tfp_arm_drive_grip_take(&g);
    const float part = g.weight;
    CHECK(part > 0 && part < 1);
    for (int i = 0; i < 40; i++) drawn_locals(t += 16, held);
    tfp_arm_drive_grip_take(&g);
    CHECK(g.state == TFP_ARM_GRIP_HELD && g.attachment && g.weight == 1);
    double least = 180;
    for (unsigned n = 14; n <= 28; n++) {
      const double was = rig_curl(&plain[n]), want = n >= 26 ? was + TFP_GF_THUMB_TURN_DEGREES : tfp_gf_curl_degrees[(n - 14) / 3];
      CHECK(!memcmp(held[n].position, plain[n].position, 12) && !memcmp(held[n].preserved, plain[n].preserved, 16));
      if (n == 26) { /* thumb joint 1: the body's */
        CHECK(!memcmp(&held[n], &plain[n], 64) && !memcmp(&easing[n], &plain[n], 64));
        continue;
      }
      CHECK(fabs(rig_curl(&held[n]) - want) < .01);
      CHECK(fabs(rig_curl(&easing[n]) - was - (want - was) * part) < .05); /* the grip's weight of the way */
      if (n < 26) least = fmin(least, rig_curl(&held[n]));
    }
    for (unsigned n = 0; n < TFP_GRAFT_RIG_NODES; n++) /* the rest is what the grip alone writes: the left arm */
      if ((n < 14 || n > 28) && n != 10 && n != 12 && n != 13) CHECK(!memcmp(&held[n], &plain[n], 64));
    /* let go (a reload): back to the body's fingers, exactly */
    static const float far[3] = {.2f, 0, 0};
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], far, NULL);
    for (int i = 0; i < 40; i++) drawn_locals(t += 16, back);
    for (unsigned n = 14; n <= 28; n++) CHECK(!memcmp(&back[n], &plain[n], 64));
    /* held again, then the grip switched off: the fingers ease out with the arm, no frame drops them at once */
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    fit_grip(ahead);
    for (int i = 0; i < 40; i++) drawn_locals(t += 16, held);
    tfp_arm_drive_set_grip(false, false);
    double last = rig_curl(&held[21]);
    for (int i = 0; i < 40; i++) {
      drawn_locals(t += 16, back);
      const double now = rig_curl(&back[21]);
      CHECK(now <= last + 1e-6 && last - now < (tfp_gf_curl_degrees[TFP_GF_MIDDLE] - rig_curl(&plain[21])) * 16 / 150.0 + .05);
      last = now;
    }
    for (unsigned n = 14; n <= 28; n++) CHECK(!memcmp(&back[n], &plain[n], 64));
    printf("arm drive: grip on an attachment%s: the fingers closed to %.1f degrees a joint at least (%.0f%% of it at weight %.2f)\n",
           aiming ? " while aiming" : "", least, 100.0 * part, (double)part);
  }
}
/* Round 36b (C of the Adjudicator diagnosis): while aiming the copy fades out and the game's own aim pose holds the gun
 * (src/arm_weight.h), and until now the hand went with it, off the grip (retail measured the game's aim hand 17 cm from a
 * foregrip's node) and slid there over 120 ms at every aim edge. The reach now runs on the mixed pose: the hand stays on the
 * grip through the fade and the whole aim; while aiming only the left arm (nodes 10, 12, 13) differs from the game's own,
 * so the socket, the right arm and the camera the game seats by the socket are the game's (the rifle still rises). */
static void test_grip_while_aiming(void) {
  static const float zero[3] = {0, 0, 0};
  TfpGraftMatrix hand, socket, game_hand, game_socket;
  /* where the game's aim pose has the hand: weight 0, the grip off */
  fresh();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  tfp_arm_drive_set(true, true, 0);
  grip_draw(1000, &game_hand, &game_socket);
  const TfpGraftMatrix want = grip_on_socket(zero), game_at = tfp_graft_product(&want, &game_socket);
  const float game_off = grip_m(&game_hand, &game_at);
  CHECK(game_off > .02f);
  /* held at the hip, then aim in (the weight down over 120 ms as arm_weight.h steps it), aim, aim out */
  fresh();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  float weight = 1, worst = 0, jump = 0;
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  for (int i = 0; i < 90; i++) {
    weight = tfp_arm_weight_step(weight, i < 60, 16);
    tfp_arm_drive_set(true, true, weight);
    grip_draw(t += 16, &hand, &socket);
    const TfpGraftMatrix at = tfp_graft_product(&want, &socket);
    worst = fmaxf(worst, grip_m(&hand, &at));
    /* the hand moves with the gun only: its place on the gun stays */
    const TfpGraftMatrix on_gun = tfp_graft_relative(&hand, &socket);
    jump = fmaxf(jump, grip_m(&on_gun, &want));
    if (i == 40) {
      tfp_arm_drive_grip_take(&g);
      CHECK(weight == 0 && g.state == TFP_ARM_GRIP_HELD && g.held == 41 && g.attachment == false);
      CHECK(!memcmp(&socket, &game_socket, sizeof socket) && stats().draw.sock_m == 0); /* the gun where the game's aim pose has it */
    }
  }
  printf("arm drive: grip while aiming: the game's aim pose has the hand %.3f m from the grip; held, at most %.4f m from it through "
         "the fade, the aim and back\n", (double)game_off, (double)worst);
  CHECK(worst < .001f && jump < .001f);
  /* at weight 0 every node but the left arm is the game's own, also the socket the camera is seated by */
  tfp_arm_drive_set(true, true, 0);
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  TfpGraftLocal drawn_now[TFP_GRAFT_RIG_NODES];
  tfp_arm_drive_set_rest(t += 16, TFP_ARM_REST_NONE, 0);
  CHECK(tfp_arm_drive_render(WORLD, true)); /* written: the game's values go back after the draw */
  rig_locals(drawn_now);
  tfp_arm_drive_after_render();
  for (unsigned n = 0; n < TFP_GRAFT_RIG_NODES; n++) {
    const bool left_arm = n == 10 || n == 12 || n == 13;
    if (!left_arm) CHECK(!memcmp(&drawn_now[n], &game_locals[n], 64));
    else CHECK(memcmp(drawn_now[n].basis, game_locals[n].basis, 36) != 0);
  }
  TfpGraftLocal after[TFP_GRAFT_RIG_NODES];
  rig_locals(after);
  CHECK(!memcmp(after, game_locals, sizeof after)); /* put back: the game finds its own */
  CHECK(stats().draw.sock_m == 0);
}
/* The body's left hand on no grip node (a reload, a weapon the game does not pin): the arm is the body's. One-handed (at
 * the hip, and aiming: weight 0, nothing written at all), and the test switch off: the same. (Aiming with a two-handed gun
 * holds the grip since round 36b: test_grip_while_aiming.) */
static void test_grip_left_alone(void) {
  static const float far[3] = {.2f, 0, 0}, zero[3] = {0, 0, 0};
  TfpGraftMatrix hand, socket, plain_hand, plain_socket;
  for (int way = 0; way < 5; way++) {
    fresh();
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], way == 0 || way == 4 ? far : zero, NULL);
    tfp_arm_drive_set(true, true, way == 2 || way == 4 ? 0 : 1);
    grip_draw(1000, &plain_hand, &plain_socket);
    tfp_arm_drive_set_grip(way != 3, way == 1 || way == 2);
    uint64_t t = 1000;
    for (int i = 0; i < 10; i++) {
      grip_draw(t += 16, &hand, &socket);
      CHECK(!memcmp(&hand, &plain_hand, sizeof hand) && !memcmp(&socket, &plain_socket, sizeof socket));
      if (way == 2 || way == 4) CHECK(!stats().owned); /* a handgun aimed, or a reload aimed: the game's own pose, nothing written */
    }
    TfpArmDriveGrip g;
    tfp_arm_drive_grip_take(&g);
    static const uint32_t expected[5] = {TFP_ARM_GRIP_FREE, TFP_ARM_GRIP_ONE_HANDED, TFP_ARM_GRIP_ONE_HANDED, TFP_ARM_GRIP_OFF,
                                         TFP_ARM_GRIP_FREE};
    CHECK(g.state == expected[way] && !g.held && g.frames == (way == 3 ? 0u : 10u));
    if (!way || way == 4) CHECK(g.nodes == 1 && g.body_m > .19f && strstr(tfp_arm_drive_grip_line(&g), "the body's left hand is on no grip"));
  }
  /* held, then the body's hand leaves (a reload): back to the body's pose within the step limit, then exactly it. At the
   * hip, and aiming (weight 0: the reach runs on the game's aim pose since round 36b, so a reload while aimed lets go to
   * the game's own pose, socket untouched throughout, and then nothing is written at all) */
  for (int aiming = 0; aiming < 2; aiming++) {
    fresh();
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    tfp_arm_drive_set(true, true, aiming ? 0 : 1);
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], far, NULL);
    grip_draw(1000, &plain_hand, &plain_socket); /* the pose with the body's hand off the grip */
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    tfp_arm_drive_set_grip(true, false);
    uint64_t t = 1000;
    for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
    TfpArmDriveGrip g;
    tfp_arm_drive_grip_take(&g);
    CHECK(g.state == TFP_ARM_GRIP_HELD && g.weight == 1);
    CHECK(memcmp(&hand, &plain_hand, sizeof hand) != 0);
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], far, NULL);
    TfpGraftMatrix prev = hand;
    int frames = 0;
    for (; frames < 40 && memcmp(&hand, &plain_hand, sizeof hand); frames++) {
      grip_draw(t += 16, &hand, &socket);
      CHECK(grip_degrees(&hand, &prev) < 60); /* the hand's world turn: a sum of three limited joints */
      if (aiming) CHECK(!memcmp(&socket, &plain_socket, sizeof socket)); /* the gun where the game's aim pose has it */
      prev = hand;
    }
    tfp_arm_drive_grip_take(&g);
    CHECK(frames > 2 && frames < 40 && g.state == TFP_ARM_GRIP_FREE && g.step_degrees <= g.limit_degrees + 1e-3f);
    for (int i = 0; i < 5; i++) {
      grip_draw(t += 16, &hand, &socket);
      CHECK(!memcmp(&hand, &plain_hand, sizeof hand) && !memcmp(&socket, &plain_socket, sizeof socket));
      if (aiming) CHECK(!stats().owned);
    }
    printf("arm drive: a reload %s: the hand back on the %s pose in %d frames\n", aiming ? "while aimed" : "at the hip",
           aiming ? "game's aim" : "body's", frames);
  }
}
/* A moving body and a grip that wanders, at four frame times: no written joint ever turns by more than the
 * frame's allowance. */
static void test_grip_step_limit(void) {
  static const unsigned frame_ms[4] = {8, 17, 33, 50};
  uint64_t seedling = 12345;
  for (unsigned k = 0; k < 4; k++) {
    TfpGraftMatrix hand, socket;
    fresh();
    tfp_arm_drive_set(true, true, 1);
    tfp_arm_drive_set_grip(true, false);
    uint64_t t = 1000;
    float most = 0;
    for (int i = 0; i < 200; i++) {
      seedling = seedling * 6364136223846793005u + 1442695040888963407u;
      float off[3];
      for (unsigned j = 0; j < 3; j++) off[j] = (float)((seedling >> (20 + 10 * j)) & 1023) / 1023.f * .02f - .01f;
      if (i % 37 == 36) off[1] += .3f; /* the hand off the grip for a frame */
      put(worlds_of(BODY), i % 2 ? body_later : body_now, sizeof body_now);
      grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], off, NULL);
      grip_draw(t += frame_ms[k], &hand, &socket);
      TfpArmDriveGrip g;
      tfp_arm_drive_grip_take(&g);
      const float allowed = fminf(720.f * (float)frame_ms[k] / 1000, 30);
      CHECK(g.step_degrees <= allowed + 1e-3f && fabsf(g.limit_degrees - allowed) < 1e-3f + (g.step_degrees == 0 ? 1e9f : 0));
      if (g.step_degrees > most) most = g.step_degrees;
    }
    printf("arm drive: grip at %u ms frames with a moving body: largest joint step %.2f degrees (allowed %.2f)\n", frame_ms[k], (double)most,
           (double)fminf(720.f * (float)frame_ms[k] / 1000, 30));
  }
}

/* ---- Round 38b: the grip gate (the user on feel.56, AR-23 Liberator with a vertical grip: "Still not holding onto the
 * grip"). The game rests the body's left hand some 9 cm from both grip nodes (the gun's own and the grip's), never within
 * the 3 cm that took a grip until now: 16925 frames free, 134 on the grip. The hand is now held whenever the body's hand
 * is with the gun (by the grip and steady against it) and let go when it truly leaves: beyond the leave radius, moving
 * fast against the gun (a reload's pull, a melee), or the game's own action (its reload flag, the drive's hold).
 * The test world puts the grip nodes against the body's hand, so the hand moving by d is every node moving by -d. */
static const float LIB_GUN[3] = {-.06f, .07f, 0}, LIB_GRIP[3] = {.06f, -.07f, 0}; /* along the socket, up: 0.092 m each */
static float lib_side[3];  /* the socket's X: a reload's reach to the magazine, across the gun */
static void liberator(const float *hand_moved) {
  float gun[3], grip[3], g[3], a[3];
  forward_of_socket(LIB_GUN[0], LIB_GUN[1], g), forward_of_socket(LIB_GRIP[0], LIB_GRIP[1], a);
  for (unsigned i = 0; i < 3; i++) gun[i] = g[i] - hand_moved[i], grip[i] = a[i] - hand_moved[i];
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], gun, NULL);
  fit_grip(grip);
}
static void liberator_at(float side) {
  float moved[3];
  for (unsigned i = 0; i < 3; i++) moved[i] = side * lib_side[i];
  liberator(moved);
}
static void reload_flag(bool on) {
  uint8_t byte;
  CHECK(read_fake(&f, AVATAR + FP_AVATAR_FLAGS + 15, &byte, 1));
  byte = on ? (uint8_t)(byte | 2) : (uint8_t)(byte & ~2);
  put(AVATAR + FP_AVATAR_FLAGS + 15, &byte, 1);
}
static float liberator_hand_off(const TfpGraftMatrix *hand, const TfpGraftMatrix *socket) {
  float a[3];
  forward_of_socket(LIB_GRIP[0], LIB_GRIP[1], a);
  const TfpGraftMatrix want = grip_on_socket(a), at = tfp_graft_product(&want, socket);
  return grip_m(hand, &at);
}
/* frames until held again (each checked within the step limits), at most `limit` */
static int until_held(uint64_t *t, int limit, TfpGraftMatrix *hand, TfpGraftMatrix *socket) {
  for (int i = 0; i < limit; i++) {
    grip_draw(*t += 16, hand, socket);
    TfpArmDriveGrip g;
    tfp_arm_drive_grip_take(&g);
    CHECK(g.step_degrees <= g.limit_degrees + 1e-3f);
    if (g.state == TFP_ARM_GRIP_HELD && liberator_hand_off(hand, socket) < .001f) return i + 1;
  }
  return limit + 1;
}
static void test_grip_gate_liberator(void) {
  TfpGraftMatrix hand, socket;
  static const float still[3] = {0, 0, 0};
  for (unsigned i = 0; i < 3; i++) lib_side[i] = rig_world[TFP_GRAFT_RIG_SOCKET].values[i];
  fresh();
  grip_resources();
  liberator(still);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  /* the body's hand 0.092 m from both nodes, steady: held on the grip's node, after a short settle */
  const int first = until_held(&t, 60, &hand, &socket);
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  printf("arm drive: grip gate: the body's hand %.3f m from both nodes and steady (the Liberator): held after %d frames, "
         "the drawn hand %.4f m from the grip's node\n", (double)g.body_m, first, (double)liberator_hand_off(&hand, &socket));
  CHECK(first < 30 && g.state == TFP_ARM_GRIP_HELD && g.held == 30 && g.attachment && g.target_unit == 1);
  CHECK(g.gate == TFP_ARM_GATE_WITH_GUN && g.body_m > .09f && g.body_m < .095f && g.gun_mps >= 0 && g.gun_mps < .01f);
  CHECK(liberator_hand_off(&hand, &socket) < .001f && g.step_degrees <= g.limit_degrees + 1e-3f);
  CHECK(strstr(tfp_arm_drive_grip_line(&g), "the reach wrote the rig's hand on the grip; an attachment's grip node"));
  CHECK(strstr(tfp_arm_drive_grip_gate_line(&g), "held, the body's hand with the gun (0.092 m from the nearest grip node, 0.00 m/s against the gun)"));
  /* aiming (round 36b's path, the weight down as arm_weight.h steps it): still held */
  for (float w = 1; w > 0;) {
    w = tfp_arm_weight_step(w, true, 16);
    tfp_arm_drive_set(true, true, w);
    grip_draw(t += 16, &hand, &socket);
  }
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.let_far && !g.let_fast && !g.let_action);
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.held == 10 && g.gate == TFP_ARM_GATE_WITH_GUN && liberator_hand_off(&hand, &socket) < .001f);
  for (float w = 0; w < 1;) {
    w = tfp_arm_weight_step(w, false, 16);
    tfp_arm_drive_set(true, true, w);
    grip_draw(t += 16, &hand, &socket);
  }
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  /* a reload: the body's hand goes 0.10 m across the gun to the magazine in 80 ms (still within the take radius of
   * both nodes), rests there 400 ms, comes back in 80 ms. Let go on the pull; not taken at the magazine; held again */
  tfp_arm_drive_grip_take(&g);
  bool let_go = false;
  int let_at = -1;
  for (int i = 1; i <= 5; i++) {
    liberator_at(.02f * (float)i);
    grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(g.step_degrees <= g.limit_degrees + 1e-3f);
    if (!let_go && g.state != TFP_ARM_GRIP_HELD) let_go = true, let_at = i;
  }
  CHECK(let_go && g.state != TFP_ARM_GRIP_HELD && g.body_m < .15f);
  bool any_held = false;
  TfpArmDriveGrip at_mag;
  memset(&at_mag, 0, sizeof at_mag);
  for (int i = 0; i < 25; i++) {
    grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    any_held |= g.held != 0;
    CHECK(g.step_degrees <= g.limit_degrees + 1e-3f);
    if (i == 24) at_mag = g;
  }
  CHECK(!any_held && at_mag.state == TFP_ARM_GRIP_FREE && at_mag.gate == TFP_ARM_GATE_NOT_AT_REST && at_mag.body_m < .15f);
  CHECK(strstr(tfp_arm_drive_grip_gate_line(&at_mag), "not held, the body's hand by the grip but not where it rests on this gun"));
  for (int i = 4; i >= 0; i--) {
    liberator_at(.02f * (float)i);
    grip_draw(t += 16, &hand, &socket);
  }
  const int back = until_held(&t, 60, &hand, &socket);
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  printf("arm drive: grip gate: a reload's pull (0.10 m in 80 ms) let go on frame %d, not taken at the magazine for 400 ms, "
         "held again %d frames after the hand came back\n", let_at, back);
  CHECK(back < 40 && g.state == TFP_ARM_GRIP_HELD);
  /* the game's reload flag lets go though the body's hand stays; back once it clears */
  reload_flag(true);
  for (int i = 0; i < 3; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_FREE && g.gate == TFP_ARM_GATE_ACTION && g.let_action == 1 && !g.held);
  CHECK(strstr(tfp_arm_drive_grip_gate_line(&g), "not held, the game's action (a reload it flags, or a hold)"));
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.held && g.gate == TFP_ARM_GATE_ACTION && g.step_degrees <= g.limit_degrees + 1e-3f);
  reload_flag(false);
  CHECK(until_held(&t, 60, &hand, &socket) < 40);
  /* a melee: the hand 0.30 m away in 100 ms: let go (fast, then far), then back */
  tfp_arm_drive_grip_take(&g);
  for (int i = 1; i <= 6; i++) {
    float moved[3];
    forward_of_socket(.05f * (float)i, 0, moved);
    liberator(moved);
    grip_draw(t += 16, &hand, &socket);
  }
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_FREE && g.gate == TFP_ARM_GATE_FAR && g.let_fast + g.let_far == 1 && g.body_m > .18f);
  liberator(still);
  CHECK(until_held(&t, 60, &hand, &socket) < 40);
  /* a throw or a stratagem: the drive's hold says the game is in an action */
  tfp_arm_drive_set_hold(true);
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_FREE && g.gate == TFP_ARM_GATE_ACTION && g.let_action == 1);
  tfp_arm_drive_set_hold(false);
  CHECK(until_held(&t, 60, &hand, &socket) < 40);
  /* moving slowly against the gun (walking sway, breathing: 0.2 m/s, a few centimetres) keeps it */
  tfp_arm_drive_grip_take(&g);
  for (int i = 0; i < 60; i++) {
    liberator_at(.02f * sinf((float)i * .2f));
    grip_draw(t += 16, &hand, &socket);
  }
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.held == 60 && !g.let_fast && !g.let_far && !g.let_action && g.most_held_mps > .05f);
  printf("arm drive: grip gate: the game's reload flag and a hold let go, a melee too; a sway of %.2f m/s against the gun keeps it\n",
         (double)g.most_held_mps);
  liberator(still);
}
/* Round 38b: the pinned case (the body's hand on the gun's own node, the old take) still holds at once, says so, and a hand
 * that only passes a node fast is not taken; far away the line says why. */
static void test_grip_gate_pinned(void) {
  static const float zero[3] = {0, 0, 0}, far[3] = {.2f, 0, 0};
  TfpGraftMatrix hand, socket;
  fresh();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  uint64_t t = 1000;
  grip_draw(t += 16, &hand, &socket);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state != TFP_ARM_GRIP_FREE && g.gate == TFP_ARM_GATE_ON_NODE && g.taken == 1); /* the first frame: no settle */
  for (int i = 0; i < 30; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.gate == TFP_ARM_GATE_ON_NODE);
  CHECK(strstr(tfp_arm_drive_grip_gate_line(&g), "held, the body's hand on a grip node (0.000 m"));
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], far, NULL);
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_FREE && g.gate == TFP_ARM_GATE_FAR && g.let_far + g.let_fast == 1);
  CHECK(strstr(tfp_arm_drive_grip_gate_line(&g), "not held, the body's hand 0.200 m from the nearest grip node"));
  /* swept through the node at 2.5 m/s: not taken on the way */
  for (int i = -4; i <= 4; i++) {
    const float at[3] = {.04f * (float)i, 0, 0};
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], at, NULL);
    grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(!g.held && g.state == TFP_ARM_GRIP_FREE);
  }
  printf("arm drive: grip gate: the body's hand on the node is held at once; swept through it at 2.5 m/s, not taken\n");
}

/* ---- round 42b: the game's own left-hand IK, its target (the gun's own IK_left) moved onto a fitted grip ---- */
/* The gun's grip node 2 as the game's IK_left: a leaf hanging on the gun's root (node 0), its record the one the fake's
 * worlds say. From here the fake engine evaluates the gun on World.update_unit (the node's world follows what is written
 * into its record), as the game's does. */
static TfpGraftLocal gik_game_record(void) {
  TfpGraftMatrix root, node;
  CHECK(read_fake(&f, worlds_of(GUN), &root, 64) && read_fake(&f, worlds_of(GUN) + 2 * 64, &node, 64));
  TfpGraftLocal l = REST;
  const TfpGraftMatrix local = tfp_graft_relative(&node, &root);
  tfp_graft_set_local(&l, &local);
  l.preserved[3] = 7; /* a word of the record nobody but the game writes */
  return l;
}
static void gik_gun(void) {
  n32(links_of(GUN) + 2 * 4, (0u << 16) | 1);
  const TfpGraftLocal l = gik_game_record();
  put(locals_of(GUN) + 2 * 64, &l, 64);
  evaluates = GUN;
}
static TfpGraftLocal gik_node(void) { TfpGraftLocal l; CHECK(read_fake(&f, locals_of(GUN) + 2 * 64, &l, 64)); return l; }
static bool gik_is(const TfpGraftLocal *l) { const TfpGraftLocal n = gik_node(); return !memcmp(&n, l, 64); }
static float gik_node_from(const float *p);
static TfpGraftMatrix gik_target(void) { /* the fitted grip's node in the frame of the gun's root */
  TfpGraftMatrix root, grip;
  CHECK(read_fake(&f, worlds_of(GUN), &root, 64) && read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, 64));
  return tfp_graft_relative(&grip, &root);
}
static float gik_from(const TfpGraftLocal *l, const float *p) {
  const float x = l->position[0] - p[0], y = l->position[1] - p[1], z = l->position[2] - p[2];
  return sqrtf(x * x + y * y + z * z);
}
static float gik_node_from(const float *p) { const TfpGraftLocal n = gik_node(); return gik_from(&n, p); }
/* Only the gun's node 2 is ever written on the gun, and only by this mod's setter. */
static void gik_writes_only_node(void) {
  for (unsigned i = 0; i < call_count; i++) if (!calls[i].update && calls[i].unit == GUN) CHECK(calls[i].node == 2);
}
static void test_game_ik_foregrip(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead); /* the AR-23's standard vertical grip: about 0.12 m forward and down from the gun's own node */
  TfpGraftMatrix hand, socket;
  TfpArmDriveGrip g;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  const TfpGraftLocal game = gik_node();
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  uint64_t t = 1000;
  /* the gun alone: the hand holds the gun's own node, where the game's IK already is: nothing moved */
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && !g.attachment && g.ik_on && !g.ik_frames && !g.ik_writes && g.ik_why == TFP_GIK_GUN_OWN);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "Animated arms on: the game's IK target stays on the gun's own IK_left: the hand holds the gun's own node"));
  /* the grip fitted: the gun's IK_left slides onto the grip's node, in the gun's frame, in the time its distance asks (tfp_gik_seconds), and stays */
  fit_grip(ahead);
  const TfpGraftMatrix want = gik_target();
  const float dist = sqrtf((want.values[12] - game.position[0]) * (want.values[12] - game.position[0]) +
                           (want.values[13] - game.position[1]) * (want.values[13] - game.position[1]) +
                           (want.values[14] - game.position[2]) * (want.values[14] - game.position[2]));
  CHECK(dist > .1f && dist < .15f);
  forget_calls();
  const double slide = tfp_gik_seconds(dist); /* 0.42 s for 0.126 m: a peak of 0.45 m/s */
  const int slide_frames = (int)(slide / .016);
  CHECK(slide > .4 && slide < .44);
  float last = 0, most_step = 0, first_step = 0;
  int on = -1;
  for (int i = 0; i < 40; i++) {
    grip_draw(t += 16, &hand, &socket);
    const TfpGraftLocal now = gik_node();
    const float moved = gik_from(&now, game.position), step = moved - last;
    CHECK(step >= -1e-6f); /* never back towards the gun's own node while held */
    if (step > most_step) most_step = step;
    if (i == 0) first_step = step;
    { /* the engine has the node where its record says (World.update_unit after the write) */
      TfpGraftMatrix root, world;
      CHECK(read_fake(&f, worlds_of(GUN), &root, 64) && read_fake(&f, worlds_of(GUN) + 2 * 64, &world, 64));
      const TfpGraftMatrix local = tfp_graft_local_matrix(&now), expect = tfp_graft_product(&local, &root);
      CHECK(grip_m(&world, &expect) < 1e-6f);
    }
    last = moved;
    CHECK(now.preserved[3] == 7 && !memcmp(now.preserved, game.preserved, 12)); /* the record's other words are the game's */
    tfp_arm_drive_grip_take(&g);
    CHECK(g.state == TFP_ARM_GRIP_HELD || g.state == TFP_ARM_GRIP_EASING); /* the gate still sees the body's hand where the game keeps the node */
    if (on < 0 && gik_from(&now, want.values + 12) < 1e-5f) on = i;
  }
  const TfpGraftLocal held = gik_node();
  TfpGraftMatrix held_m = tfp_graft_local_matrix(&held);
  printf("arm drive: game IK: the gun's IK_left moved %.3f m onto the fitted grip's node in %d frames of 16 ms, largest step %.4f m "
         "(smoothstep allows %.4f), %.2f degrees from its turn\n", (double)dist, on + 1, (double)most_step, (double)(1.5 * .016 / slide * dist),
         (double)grip_degrees(&held_m, &want));
  CHECK(on >= slide_frames - 1 && on <= slide_frames + 2 && most_step <= 1.5f * .016f / (float)slide * dist * 1.01f + 1e-5f);
  CHECK(most_step / .016f <= (float)TFP_GIK_PEAK_MPS * 1.01f); /* half of what the gate lets go at */
  CHECK(first_step > 0 && first_step < .25f * dist * .016f / (float)slide); /* it starts from rest (a smoothstep): a straight line's first step is dist x 0.016 / slide */
  CHECK(gik_from(&held, want.values + 12) < 1e-5f && grip_degrees(&held_m, &want) < .01f);
  CHECK(tfp_arm_drive_held() && strstr(tfp_arm_drive_held(), "IK_left")); /* the release on quitting knows to put it back */
  gik_writes_only_node();
  tfp_arm_drive_grip_take(&g);
  /* steady: no more writes once it is there */
  forget_calls();
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  for (unsigned i = 0; i < call_count; i++) CHECK(calls[i].update || calls[i].unit != GUN);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_frames == 20 && g.ik_full == 20 && !g.ik_writes && fabsf(g.ik_m - dist) < 1e-4f && g.ik_share == 1 && g.attachment);
  const char *line = tfp_arm_drive_grip_ik_line(&g);
  CHECK(strstr(line, "Animated arms on: the game's IK target (the gun's own IK_left) moved onto the fitted grip: 20 of 20 frames (20 all the way)"));
  CHECK(strstr(tfp_arm_drive_grip_line(&g), "an attachment's grip node") && g.body_m < .001f); /* the gate: the body's hand on the gun's own, unmoved */
  /* put-back after the draw leaves the gun's node alone: the game's IK is to find it there */
  CHECK(gik_is(&held));
  /* the hand lets go (the game's action: a hold here, its reload flag in the game): back over the same ease, ending on the
   * game's own record bit for bit */
  tfp_arm_drive_set_hold(true);
  int back = -1;
  last = dist;
  for (int i = 0; i < 40; i++) {
    grip_draw(t += 16, &hand, &socket);
    const TfpGraftLocal now = gik_node();
    const float moved = gik_from(&now, game.position);
    CHECK(moved <= last + 1e-6f && last - moved <= 1.5f * .016f / (float)slide * dist * 1.01f + 1e-5f);
    last = moved;
    if (back < 0 && !memcmp(&now, &game, 64)) back = i;
  }
  CHECK(back >= slide_frames - 1 && back <= slide_frames + 2 && gik_is(&game) && !tfp_arm_drive_held());
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_restores == 1 && g.gate == TFP_ARM_GATE_ACTION && g.ik_why == TFP_GIK_ACTION);
  printf("arm drive: game IK: let go, the gun's IK_left back on the game's own record in %d frames\n", back + 1);
  /* held again; the game writes its own record meanwhile: that is what goes back */
  tfp_arm_drive_set_hold(false);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  TfpGraftLocal game2 = gik_node();
  game2.position[2] += .01f; /* the game's own animation of the gun moved its IK_left by a centimetre */
  put(locals_of(GUN) + 2 * 64, &game2, 64);
  grip_draw(t += 16, &hand, &socket); /* taken as the game's: the node is ours again, on the grip */
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  /* switched off (game_ik_off.txt, or the grip): back at once, exactly, on the next frame */
  tfp_arm_drive_set_game_ik(false);
  grip_draw(t += 16, &hand, &socket);
  { /* the game's word where it wrote one (its height), the saved record elsewhere (graft_underlying's rule) */
    const TfpGraftLocal n = gik_node();
    CHECK(n.position[0] == game.position[0] && n.position[1] == game.position[1] && n.position[2] == game2.position[2]);
    CHECK(!memcmp(n.basis, game.basis, 36) && !tfp_arm_drive_held());
  }
  tfp_arm_drive_grip_take(&g);
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "switched off"));
  put(locals_of(GUN) + 2 * 64, &game, 64);
  tfp_arm_drive_set_game_ik(true);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  /* the drive stops (another camera): back at once */
  request(4);
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  request(6);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f && tfp_arm_drive_held());
  /* the mod lets go of everything (switched off, quitting) */
  tfp_arm_drive_set(false, true, 1);
  CHECK(tfp_arm_drive_release() && gik_is(&game) && !tfp_arm_drive_held());
  tfp_arm_drive_set(true, true, 1);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  /* the attachment goes: the hand holds the gun's own node again, and the node eases back onto the game's record */
  p64(object_of(GUN) + 0x1d8, object_of(OPTIC));
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_why == TFP_GIK_GUN_OWN && !g.attachment);
  /* fitted again, then another gun: the first gun's node goes back at once, on the first frame of the other */
  p64(object_of(GUN) + 0x1d8, object_of(FOREGRIP));
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  gun_is(GUN);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  /* the gun gone from the registry while moved: nothing to put back on it, and nothing held */
  gun_dead();
  grip_draw(t += 16, &hand, &socket);
  CHECK(!tfp_arm_drive_held());
  gun_alive();
}
/* The held grip node changes while the gun's IK_left is on the first one (another node of the attachment becomes the
 * target): the node slides to the new one over the same ease, never a jump. */
static void test_game_ik_target_change(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3], further[3];
  forward_of_socket(.12f, -.04f, ahead);
  forward_of_socket(.06f, 0, further);
  TfpGraftMatrix hand, socket;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  uint64_t t = 1000;
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  fit_grip(ahead);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  const TfpGraftMatrix first = gik_target();
  CHECK(gik_node_from(first.values + 12) < 1e-5f);
  /* the attachment is made again (another node count): its grip node is now node 2, 0.06 m further along the gun */
  TfpGraftMatrix moved, grip_root;
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &moved, 64) && read_fake(&f, worlds_of(FOREGRIP), &grip_root, 64));
  for (unsigned i = 0; i < 3; i++) moved.values[12 + i] += further[i];
  {
    const uint64_t resource = UINT64_C(0xf9df21c8e52cac95);
    make_unit(FOREGRIP, 3, object_of(GUN), (1u << 16) | 2);
    put(object_of(FOREGRIP) + 0x358, &resource, 8);
    p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
    put(worlds_of(FOREGRIP), &grip_root, 64), n32(names_of(FOREGRIP) + 2 * 4, GRIP_NAME_T), put(worlds_of(FOREGRIP) + 2 * 64, &moved, 64);
  }
  TfpGraftMatrix root;
  CHECK(read_fake(&f, worlds_of(GUN), &root, 64));
  const TfpGraftMatrix second = tfp_graft_relative(&moved, &root);
  const float gap = sqrtf(further[0] * further[0] + further[1] * further[1] + further[2] * further[2]);
  float most_step = 0;
  TfpGraftLocal last = gik_node();
  int on = -1;
  for (int i = 0; i < 40; i++) {
    grip_draw(t += 16, &hand, &socket);
    const TfpGraftLocal now = gik_node();
    const float step = gik_from(&now, last.position);
    if (step > most_step) most_step = step;
    last = now;
    if (on < 0 && gik_from(&now, second.values + 12) < 1e-5f) on = i;
  }
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  printf("arm drive: game IK: the held grip node changed %.3f m away: the gun's IK_left slid there in %d frames, largest step %.4f m\n",
         (double)gap, on + 1, (double)most_step);
  CHECK(g.attachment && g.ik_share == 1 && on >= 14 && on <= 17);
  CHECK(most_step <= 1.5f * .016f / (float)tfp_gik_seconds(gap) * gap * 1.01f + 1e-5f && tfp_gik_seconds(gap) == TFP_GIK_EASE_S);
  gik_writes_only_node();
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
}
/* A gun whose IK_left has a node hanging on it is never moved; one with none, or a handgun, neither. */
static void test_game_ik_refusals(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  TfpArmDriveGrip g;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  fit_grip(ahead);
  n32(links_of(GUN) + 3 * 4, (2u << 16) | 1); /* node 3 hangs on the IK_left */
  const TfpGraftLocal game = gik_node();
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  uint64_t t = 1000;
  forget_calls();
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.attachment && g.ik_why == TFP_GIK_NOT_LEAF && !g.ik_frames && gik_is(&game));
  gik_writes_only_node();
  for (unsigned i = 0; i < call_count; i++) CHECK(calls[i].update || calls[i].unit != GUN);
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "not a leaf"));
  /* a gun with no IK_left of its own (the grip unit's only): nothing to move */
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], NULL, NULL);
  fit_grip(zero);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.ik_why == TFP_GIK_NO_OWN && !g.ik_frames && !tfp_arm_drive_held());
  /* a handgun at the hip (one hand): nothing moved */
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  fit_grip(ahead);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, true);
  tfp_arm_drive_set_game_ik(true);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.ik_frames && gik_node_from(gik_game_record().position) == 0 && !tfp_arm_drive_held());
  printf("arm drive: game IK: refused for an IK_left that is not a leaf, a gun without one, a handgun; nothing written\n");
}
/* ---- round 42b, the independent check's gaps: each guard of the gun's IK_left with a test that fails without it ---- */
/* The gun with a grip fitted 0.126 m away and its IK_left on the grip's node: the game's own record returned, *want the
 * grip's node in the gun's frame. */
static TfpGraftLocal gik_moved(uint64_t *t, TfpGraftMatrix *want) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  const TfpGraftLocal game = gik_node();
  fit_grip(ahead);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  *t = 1000;
  for (int i = 0; i < 60; i++) grip_draw(*t += 16, &hand, &socket);
  *want = gik_target();
  CHECK(gik_node_from(want->values + 12) < 1e-5f && tfp_arm_drive_held() && !gik_is(&game));
  forget_calls();
  return game;
}
static unsigned gun_sets(uint32_t gun) {
  unsigned n = 0;
  for (unsigned i = 0; i < call_count; i++) n += !calls[i].update && calls[i].unit == gun;
  return n;
}
static unsigned gun_updates(uint32_t gun) {
  unsigned n = 0;
  for (unsigned i = 0; i < call_count; i++) n += calls[i].update && calls[i].unit == gun;
  return n;
}
/* A second gun with an IK_left of its own, a leaf on its root, as node `node` (the first gun's is node 2). */
static uint32_t second_node;
static TfpGraftLocal gik_second_gun(uint32_t node) {
  second_node = node;
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  put(worlds_of(GUN2), &rig_world[TFP_GRAFT_RIG_SOCKET], 64);
  const TfpGraftMatrix g = body_now[body_left_hand()];
  n32(names_of(GUN2) + node * 4, GRIP_NAME_T), put(worlds_of(GUN2) + node * 64, &g, 64), n32(links_of(GUN2) + node * 4, (0u << 16) | 1);
  TfpGraftLocal l = REST;
  const TfpGraftMatrix local = tfp_graft_relative(&g, &rig_world[TFP_GRAFT_RIG_SOCKET]);
  tfp_graft_set_local(&l, &local);
  l.preserved[3] = 9;
  put(locals_of(GUN2) + node * 64, &l, 64);
  return l;
}
static bool gun2_untouched(const TfpGraftLocal *own) {
  TfpGraftLocal l[4];
  CHECK(read_fake(&f, locals_of(GUN2), l, sizeof l));
  return !memcmp(&l[second_node], own, 64) && !memcmp(&l[5 - second_node], &REST, 64) && !gun_sets(GUN2);
}
static TfpGraftLocal gik_marked(const TfpGraftLocal *game) { TfpGraftLocal l = *game; l.preserved[3] = 11; return l; }
static void test_game_ik_guards(void) {
  TfpGraftMatrix hand, socket, want;
  TfpArmDriveGrip g;
  uint64_t t;
  /* the gate and the log see the gun's own node where the game keeps it, though the engine has it on the grip now
   * (grip_node_world): the body's hand, left where the game holds it, is still on that node */
  TfpGraftLocal game = gik_moved(&t, &want);
  {
    TfpGraftMatrix node, grip;
    CHECK(read_fake(&f, worlds_of(GUN) + 2 * 64, &node, 64) && read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, 64));
    CHECK(grip_m(&node, &grip) < 1e-5f); /* the engine evaluated the write: World.update_unit(gun) followed it */
    tfp_arm_drive_grip_take(&g);
    for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(g.state == TFP_ARM_GRIP_HELD && g.gate == TFP_ARM_GATE_ON_NODE && g.gate_unit == 0 && g.gate_node == 2 && g.body_m < 1e-4f && g.attachment);
    const float moved_own = g.hip.own_m;
    /* the same hand measured with the node really unmoved (switched off): the drawn hand is as far from the gun's own node */
    tfp_arm_drive_set_game_ik(false);
    for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(gik_is(&game) && g.hip.frames && moved_own > .05f && fabsf(g.hip.own_m - moved_own) < 1e-4f);
    CHECK(tfp_arm_drive_release());
  }
  /* every write of the node is followed by the gun's World.update_unit (the slide there: as many updates as writes) */
  game = gik_moved(&t, &want);
  tfp_arm_drive_set_hold(true);
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gun_sets(GUN) == 10 && gun_updates(GUN) >= 10);
  for (unsigned i = 0; i + 1 < call_count; i++)
    if (!calls[i].update && calls[i].unit == GUN) CHECK(calls[i + 1].update && calls[i + 1].unit == GUN);
  /* ... and the hold's gun away (a stow: the gun goes to the body): back at once, in that frame */
  break_gun_parent();
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  mend_gun_parent();
  tfp_arm_drive_set_hold(false);
  CHECK(tfp_arm_drive_release());
  /* the grip switched off (the option): back at once and exactly, not eased */
  game = gik_moved(&t, &want);
  tfp_arm_drive_set_grip(false, false);
  grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(gik_is(&game) && !tfp_arm_drive_held() && g.ik_why == TFP_GIK_OFF && gun_sets(GUN) == 1);
  /* one hand (a handgun's pose asked while moved): not held, eased back to the game's record */
  game = gik_moved(&t, &want);
  tfp_arm_drive_set_grip(true, true);
  grip_draw(t += 16, &hand, &socket);
  CHECK(!gik_is(&game) && gik_node_from(want.values + 12) > 1e-4f); /* on its way */
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(gik_is(&game) && !tfp_arm_drive_held() && g.ik_why == TFP_GIK_NOT_HELD);
  /* the drive switched off with only the gun's node written (the rig's joints went back after the draw): the next render
   * still puts it back; not from another thread */
  game = gik_moved(&t, &want);
  tfp_arm_drive_set(false, true, 1);
  CHECK(!tfp_arm_drive_render(WORLD, false) && !gik_is(&game) && tfp_arm_drive_held() && !call_count);
  CHECK(!tfp_arm_drive_render(WORLD, true) && gik_is(&game) && !tfp_arm_drive_held() && gun_sets(GUN) == 1 && gun_updates(GUN) == 1);
  /* the gun's unit gone from the registry while moved: nothing is written to it, and nothing is held */
  game = gik_moved(&t, &want);
  {
    const TfpGraftLocal moved = gik_node();
    gun_dead();
    grip_draw(t += 16, &hand, &socket);
    CHECK(!tfp_arm_drive_held() && !gun_sets(GUN) && !gun_updates(GUN) && gik_is(&moved));
    gun_alive();
    put(locals_of(GUN) + 2 * 64, &game, 64);
  }
  /* another gun that has a leaf IK_left of its own (the same node index, as two guns of a kind have): the first gun's
   * node goes back on the first frame of the second, on the first gun, and nothing of the first is written into the second */
  game = gik_moved(&t, &want);
  {
    const TfpGraftLocal own = gik_second_gun(2);
    gun_is(GUN2);
    grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&game) && !tfp_arm_drive_held() && gun_sets(GUN) == 1 && gun2_untouched(&own));
    for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(gik_is(&game) && gun2_untouched(&own) && g.ik_why == TFP_GIK_GUN_OWN);
    gun_is(GUN);
  }
  /* the same swap with the engine's setter faulting: the first gun's node cannot go back in that frame. It stays this
   * mod's (its unit and its node 2, not the second gun's node 3), the second gun is not touched, and it goes back
   * exactly on the next frame the setter works */
  game = gik_moved(&t, &want);
  {
    const TfpGraftLocal own = gik_second_gun(3), moved = gik_node();
    gun_is(GUN2);
    fault_set_at = sets + 1;
    grip_draw(t += 16, &hand, &socket);
    CHECK(tfp_arm_drive_held() && strstr(tfp_arm_drive_held(), "IK_left") && gik_is(&moved) && gun2_untouched(&own) && !gun_sets(GUN));
    tfp_arm_drive_grip_take(&g);
    fault_set_at = 0;
    grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&game) && !tfp_arm_drive_held() && gun_sets(GUN) == 1 && gun2_untouched(&own));
    for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&game) && gun2_untouched(&own));
    gun_is(GUN);
  }
  /* the same gun made again with one node more, its IK_left now node 4: what was written to node 2 goes back there, at
   * once, and the new node is the one moved from then on */
  game = gik_moved(&t, &want);
  {
    TfpGraftMatrix world;
    CHECK(read_fake(&f, worlds_of(GUN) + 2 * 64, &world, 64)); /* on the grip; the game keeps the new node where the old was */
    const TfpGraftLocal l = gik_marked(&game);
    const TfpGraftMatrix local = tfp_graft_local_matrix(&l), root = rig_world[TFP_GRAFT_RIG_SOCKET], at = tfp_graft_product(&local, &root);
    n32(object_of(GUN) + 0x70, 5), n32(names_of(GUN) + 2 * 4, 0), n32(names_of(GUN) + 4 * 4, GRIP_NAME_T), n32(links_of(GUN) + 4 * 4, (0u << 16) | 1);
    put(locals_of(GUN) + 4 * 64, &l, 64), put(worlds_of(GUN) + 4 * 64, &at, 64);
    grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&game) && gun_sets(GUN) >= 1);
    for (unsigned i = 0; i < call_count; i++) if (!calls[i].update && calls[i].unit == GUN) CHECK(calls[i].node == 2 || calls[i].node == 4);
    forget_calls();
    for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
    TfpGraftLocal four;
    CHECK(read_fake(&f, locals_of(GUN) + 4 * 64, &four, 64));
    CHECK(gik_is(&game) && gik_from(&four, want.values + 12) < 1e-5f && tfp_arm_drive_held());
    for (unsigned i = 0; i < call_count; i++) if (!calls[i].update && calls[i].unit == GUN) CHECK(calls[i].node == 4);
    CHECK(tfp_arm_drive_release());
    CHECK(read_fake(&f, locals_of(GUN) + 4 * 64, &four, 64) && !memcmp(&four, &l, 64));
  }
  /* a put-back that faults (switched off, the setter faulting): still this mod's to put back, and done on the next frame */
  game = gik_moved(&t, &want);
  tfp_arm_drive_set_game_ik(false);
  fault_set_at = sets + 1;
  grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(tfp_arm_drive_held() && strstr(tfp_arm_drive_held(), "IK_left") && !gik_is(&game));
  CHECK(!tfp_arm_drive_release() && tfp_arm_drive_held()); /* the release says it could not */
  fault_set_at = 0;
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  /* a unit comes to hang on the gun's IK_left while it is moved (the optic's link, standing in for one): back at once,
   * and not moved again; it would be dragged along, and a grip on it would run away from its own target */
  game = gik_moved(&t, &want);
  tfp_arm_drive_grip_take(&g);
  n32(links_of(OPTIC), (2u << 16) | 2);
  grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(gik_is(&game) && !tfp_arm_drive_held() && g.ik_why == TFP_GIK_CARRIES && gun_sets(GUN) == 1);
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "a unit hangs on the gun's IK_left"));
  forget_calls();
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !gun_sets(GUN));
  n32(links_of(OPTIC), (1u << 16) | 2);
  for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f); /* gone from the node: moved again */
  /* the same for a unit mounted from elsewhere on the gun's matrices (a child of the rig, as the R-4 Hyena's grip is) */
  make_unit(LOOSE_GRIP, 2, object_of(RIG), (2u << 16) | 2);
  p64(object_of(LOOSE_GRIP) + 0x78, worlds_of(GUN));
  put(worlds_of(LOOSE_GRIP), &rig_world[TFP_GRAFT_RIG_SOCKET], 64), put(worlds_of(LOOSE_GRIP) + 64, &rig_world[TFP_GRAFT_RIG_SOCKET], 64);
  p64(object_of(RIG) + 0x1d8, object_of(LOOSE_GRIP));
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket); /* found within ELSEWHERE_MS (250 ms) */
  tfp_arm_drive_grip_take(&g);
  CHECK(gik_is(&game) && !tfp_arm_drive_held() && g.ik_why == TFP_GIK_CARRIES);
  /* the IK_left's own link: a parent in the gun (kind 1) that comes before it, else never moved */
  for (int k = 0; k < 2; k++) {
    static const float zero[3] = {0, 0, 0};
    float ahead[3];
    forward_of_socket(.12f, -.04f, ahead);
    fresh();
    grip_resources();
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    gik_gun();
    fit_grip(ahead);
    evaluates = 0;
    n32(links_of(GUN) + 2 * 4, k ? (3u << 16) | 1 : (0u << 16) | 2); /* hanging on a later node; not a link to a node of the gun */
    game = gik_node();
    tfp_arm_drive_set(true, true, 1);
    tfp_arm_drive_set_grip(true, false);
    tfp_arm_drive_set_game_ik(true);
    t = 1000;
    for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(g.attachment && g.ik_why == TFP_GIK_NOT_LEAF && !g.ik_frames && gik_is(&game) && !gun_sets(GUN) && !tfp_arm_drive_held());
  }
  printf("arm drive: game IK: guards: the gate sees the node where the game keeps it; an update after every write; back at once for the gun away, "
         "the grip off, the drive off, another gun with its own IK_left; a dead gun is not written; a faulted put-back is kept and done next frame, "
         "on its own gun and node; a unit on the IK_left, a parent that is not an earlier node of the gun: not moved\n");
}
/* Round 42b: the fingers and the thumb with the game's IK holding the hand. The curl is for the handle, so it comes with
 * the gun's IK_left's share of its way there (none while that node is refused); on a vertical grip (its node's Y down the
 * gun) the thumb is straight when asked, wrapped otherwise and on every other grip. */
static void grip_node_vertical(bool vertical) {
  TfpGraftMatrix node;
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &node, 64));
  const float *root = rig_world[TFP_GRAFT_RIG_SOCKET].values; /* the gun's root */
  for (unsigned j = 0; j < 3; j++) {
    node.values[j] = vertical ? root[4 + j] : body_now[body_left_hand()].values[j];
    node.values[4 + j] = vertical ? -root[8 + j] : body_now[body_left_hand()].values[4 + j];
    node.values[8 + j] = vertical ? -root[j] : body_now[body_left_hand()].values[8 + j];
  }
  CHECK(tfp_graft_rigid(&node));
  put(worlds_of(FOREGRIP) + 64, &node, 64);
}
static void test_game_ik_fingers(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftLocal plain[TFP_GRAFT_RIG_NODES], now[TFP_GRAFT_RIG_NODES], straight[TFP_GRAFT_RIG_NODES], wrapped[TFP_GRAFT_RIG_NODES];
  TfpArmDriveGrip g;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  tfp_arm_drive_set(true, true, 1);
  uint64_t t = 1000;
  drawn_locals(t, plain); /* the grip off: the body's fingers */
  fit_grip(ahead);
  grip_node_vertical(true);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_grip_thumb(true);
  /* the curl follows the node's share, a frame behind (the reach's own weight runs ahead of a 0.42 s slide) */
  const double open_curl = rig_curl(&plain[21]), closed = tfp_gf_curl_degrees[TFP_GF_MIDDLE];
  double last = open_curl, share_before = 0;
  int behind = 0;
  for (int i = 0; i < 40; i++) {
    drawn_locals(t += 16, now);
    tfp_arm_drive_grip_take(&g);
    const double curl = rig_curl(&now[21]);
    CHECK(curl >= last - 1e-4);
    CHECK(curl <= open_curl + (closed - open_curl) * share_before + .05); /* never further closed than the node is on its way */
    behind += curl + .5 < open_curl + (closed - open_curl) * (double)g.weight; /* less than the reach's own weight would close it */
    last = curl, share_before = g.ik_share;
  }
  CHECK(behind >= 10 && g.ik_share == 1);
  drawn_locals(t += 16, straight);
  tfp_arm_drive_grip_take(&g);
  CHECK(fabs(rig_curl(&straight[21]) - closed) < .01 && g.vertical && g.thumb_straight == 1);
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "a vertical grip, the thumb straight along it: 1 frames"));
  /* the straight thumb: joints 2 and 3 the body's own, joint 1 turned; wrapped (the option): joint 1 the body's, 2 and 3
   * turned further closed; the four fingers the same either way */
  CHECK(!memcmp(&straight[27], &plain[27], 64) && !memcmp(&straight[28], &plain[28], 64) && memcmp(straight[26].basis, plain[26].basis, 36) &&
        !memcmp(straight[26].position, plain[26].position, 12));
  tfp_arm_drive_set_grip_thumb(false);
  drawn_locals(t += 16, wrapped);
  tfp_arm_drive_grip_take(&g);
  CHECK(!memcmp(&wrapped[26], &plain[26], 64) && fabs(rig_curl(&wrapped[27]) - rig_curl(&plain[27]) - TFP_GF_THUMB_TURN_DEGREES) < .01 &&
        fabs(rig_curl(&wrapped[28]) - rig_curl(&plain[28]) - TFP_GF_THUMB_TURN_DEGREES) < .01);
  for (unsigned n = 14; n <= 25; n++) CHECK(!memcmp(&wrapped[n], &straight[n], 64));
  CHECK(g.vertical && !g.thumb_straight && strstr(tfp_arm_drive_grip_ik_line(&g), "a vertical grip, the thumb wrapped"));
  /* a grip that is not vertical (its node turned as the body's hand is): wrapped, whatever the option says */
  tfp_arm_drive_set_grip_thumb(true);
  grip_node_vertical(false);
  for (int i = 0; i < 40; i++) drawn_locals(t += 16, now);
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.vertical && !memcmp(&now[26], &plain[26], 64) && fabs(rig_curl(&now[27]) - rig_curl(&plain[27]) - TFP_GF_THUMB_TURN_DEGREES) < .01);
  CHECK(!strstr(tfp_arm_drive_grip_ik_line(&g), "vertical"));
  CHECK(tfp_arm_drive_release());
  /* the node refused (a unit hangs on it): the game's IK keeps the hand on the gun's own node, and the fingers stay the body's */
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  tfp_arm_drive_set(true, true, 1);
  drawn_locals(t = 1000, plain);
  fit_grip(ahead);
  n32(links_of(OPTIC), (2u << 16) | 2);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  for (int i = 0; i < 40; i++) drawn_locals(t += 16, now);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD && g.attachment && g.ik_why == TFP_GIK_CARRIES);
  for (unsigned n = 14; n <= 28; n++) CHECK(!memcmp(&now[n], &plain[n], 64));
  /* a gun with no IK_left of its own: nothing for the game's IK to hold the hand on, the curl by the reach as before */
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], NULL, NULL);
  fit_grip(zero);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  for (int i = 0; i < 40; i++) drawn_locals(t += 16, now);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_why == TFP_GIK_NO_OWN && fabs(rig_curl(&now[21]) - closed) < .01);
  printf("arm drive: game IK: the fingers close with the gun's IK_left's way to the grip, not before; on a vertical grip the thumb is straight "
         "(joints 2 and 3 the body's) or wrapped as asked, wrapped on any other; the body's fingers while the node is refused\n");
}
/* The checker's follow test (round 42b's independent check): the third-person body's left-hand IK has the same target, so
 * the body's hand goes where the gun's IK_left goes, and the gate reads the body's hand. `follows`: the body's hand is on the
 * node as the engine evaluated it last (else it stays where the game keeps the node); `sway_mps`: with a 2 Hz sway of that
 * peak speed along the slide on top (the hand's own motion against the gun). `frames` of 16 ms from the grip's fitting. */
typedef struct { float dist, node_peak_mps, most_mps, end_m; unsigned taken, fast, far, action, frames, full; } GikFollow;
static GikFollow gik_follow(float along, float up, float sway_mps, int phase, bool follows, int frames) {
  static const float zero[3] = {0, 0, 0};
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES];
  float ahead[3];
  forward_of_socket(along, up, ahead);
  GikFollow r = {.dist = sqrtf(along * along + up * up)};
  TfpGraftMatrix hand, socket;
  TfpArmDriveGrip g;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  uint64_t t = 1000;
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  fit_grip(ahead);
  tfp_arm_drive_grip_take(&g);
  CHECK(g.state == TFP_ARM_GRIP_HELD);
  TfpGraftLocal last = gik_node();
  for (int i = 0; i < frames; i++) {
    TfpGraftMatrix node;
    CHECK(read_fake(&f, worlds_of(GUN) + 2 * 64, &node, 64));
    memcpy(body, body_now, sizeof body);
    float *at = body[body_left_hand()].values + 12;
    if (follows) memcpy(at, node.values + 12, 12);
    const float hz = 2, amplitude = sway_mps / (2 * (float)TFP_OG_PI * hz), o = amplitude * sinf(2 * (float)TFP_OG_PI * hz * (float)(i + phase) * .016f);
    for (unsigned k = 0; k < 3; k++) at[k] += o * ahead[k] / r.dist;
    body_is(body);
    grip_draw(t += 16, &hand, &socket);
    const TfpGraftLocal now = gik_node();
    const float mps = gik_from(&now, last.position) / .016f;
    if (mps > r.node_peak_mps) r.node_peak_mps = mps;
    last = now;
    tfp_arm_drive_grip_take(&g);
    r.fast += g.let_fast, r.far += g.let_far, r.action += g.let_action, r.taken += g.taken, r.full += g.ik_full, r.frames += g.ik_frames;
    if (g.most_held_mps > r.most_mps) r.most_mps = g.most_held_mps;
  }
  { /* where the engine has the gun's IK_left at the end, from the fitted grip's node */
    TfpGraftMatrix node, grip;
    CHECK(read_fake(&f, worlds_of(GUN) + 2 * 64, &node, 64) && read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, 64));
    r.end_m = grip_m(&node, &grip);
  }
  body_is(body_now);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  return r;
}
static void test_game_ik_follow(void) {
  static const float grips[6][2] = {{.08f, 0}, {.12f, -.04f}, {.14f, -.04f}, {.16f, -.04f}, {.18f, 0}, {.22f, 0}};
  printf("arm drive: game IK: the body's hand follows the gun's IK_left as moved, 600 frames of 16 ms:\n");
  for (unsigned k = 0; k < 6; k++) {
    const GikFollow r = gik_follow(grips[k][0], grips[k][1], 0, 0, true, 600);
    printf("arm drive: game IK:   grip %.3f m away: let go fast %u, far %u; %u of 600 frames all the way on the grip; the node's peak %.2f m/s, "
           "the hand's most against the gun %.2f m/s; ends %.4f m from the grip\n",
           (double)r.dist, r.fast, r.far, r.full, (double)r.node_peak_mps, (double)r.most_mps, (double)r.end_m);
    if (getenv("TFP_GIK_FOLLOW_TABLE")) continue; /* the table alone, as measured */
    const unsigned slide = (unsigned)ceil(tfp_gik_seconds(r.dist) / .016);
    CHECK(!r.fast && !r.far && !r.action && !r.taken); /* never let go, so never taken again */
    CHECK(r.full >= 600 - slide - 2 && r.frames == 600 && r.end_m < 1e-5f); /* it arrives, in the slide's time, and stays */
    CHECK(r.node_peak_mps <= TFP_GIK_PEAK_MPS * 1.02f || r.dist < .076f); /* the slide's own speed, well under the gate's 0.9 m/s */
    /* a hand that does not follow (the game may not move the body's hand with the node): the same */
    const GikFollow still = gik_follow(grips[k][0], grips[k][1], 0, 0, false, 200);
    CHECK(!still.fast && !still.far && !still.taken && still.full >= 200 - slide - 2 && still.end_m < 1e-5f);
    /* ... and its own 0.6 m/s is not made faster by the node's move (the lesser of the two speeds is the hand's) */
    const GikFollow apart = gik_follow(grips[k][0], grips[k][1], .6f, 0, false, 200);
    CHECK(!apart.fast && !apart.far && !apart.taken && apart.full >= 200 - slide - 2 && apart.end_m < 1e-5f);
    /* with the hand's own sway against the gun on top: 0.24 m/s (a walk; every phase at the AR-23's 0.126 m, where the
     * check saw one let-go in five), and 0.6 m/s (well under the gate's 0.9 m/s by itself; over it with the slide's own
     * speed added, were the slide counted as the hand's) */
    for (int phase = 0; phase < 30; phase += k == 1 ? 6 : 12) {
      const GikFollow walk = gik_follow(grips[k][0], grips[k][1], .24f, phase, true, 200), hard = gik_follow(grips[k][0], grips[k][1], .6f, phase, true, 200);
      CHECK(!walk.fast && !walk.far && !walk.taken && walk.full >= 200 - slide - 2 && walk.end_m < 1e-5f);
      CHECK(!hard.fast && !hard.far && !hard.taken && hard.full >= 200 - slide - 2 && hard.end_m < 1e-5f);
    }
  }
  printf("arm drive: game IK: no let-go from the slide at any of them, alone, with a 0.24 m/s and a 0.6 m/s sway of the hand, and with a hand that stays behind\n");
}
/* ---- round 63: the fitted grip is the game's IK target without the gate, Animated arms on or off ---- */
/* The user's report on feel.59 ("hand grip still not working", Animated arms off): with the arm drive off nothing ran, so the
 * gun's IK_left was never moved and the game's own arms held the receiver; and with it on, the move waited for the gate to
 * hold the body's hand on a grip node, which the body's hand on the gun's own IK_left 0.456 m away never was. */
static unsigned rig_sets(void) {
  unsigned n = 0;
  for (unsigned i = 0; i < call_count; i++) n += !calls[i].update && calls[i].unit == RIG;
  return n;
}
/* frames of 16 ms until the gun's IK_left is on `p` (gun frame), at most `most`; -1: never. Every step within the smoothstep's
 * bound for `dist`. */
static int gik_until_at(uint64_t *t, const float *p, float dist, int most) {
  TfpGraftMatrix hand, socket;
  const double slide = tfp_gik_seconds(dist);
  TfpGraftLocal last = gik_node();
  for (int i = 0; i < most; i++) {
    grip_draw(*t += 16, &hand, &socket);
    const TfpGraftLocal now = gik_node();
    CHECK(gik_from(&now, last.position) <= 1.5f * .016f / (float)slide * dist * 1.01f + 1e-5f);
    last = now;
    if (gik_from(&now, p) < 1e-5f) return i;
  }
  return -1;
}
static int gik_until_game(uint64_t *t, const TfpGraftLocal *game, float dist, int most) {
  TfpGraftMatrix hand, socket;
  const double slide = tfp_gik_seconds(dist);
  TfpGraftLocal last = gik_node();
  for (int i = 0; i < most; i++) {
    grip_draw(*t += 16, &hand, &socket);
    const TfpGraftLocal now = gik_node();
    CHECK(gik_from(&now, last.position) <= 1.5f * .016f / (float)slide * dist * 1.01f + 1e-5f);
    last = now;
    if (!memcmp(&now, game, 64)) return i;
  }
  return -1;
}
static void test_game_ik_foregrip_direct(void) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  TfpArmDriveGrip g;
  /* Animated arms off: the drive off, the game's IK target alone on */
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
  gik_gun();
  const TfpGraftLocal game = gik_node();
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  uint64_t t = 1000;
  /* the gun's own grip only: untouched, nothing written anywhere */
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(!call_count && gik_is(&game) && !tfp_arm_drive_held()); /* not asked for: the render entry does nothing */
  tfp_arm_drive_set_game_ik_alone(true);
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(!call_count && gik_is(&game) && !tfp_arm_drive_held() && g.ik_alone == 20 && !g.frames && g.ik_why == TFP_GIK_GUN_OWN);
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "Animated arms off: the game's IK target stays on the gun's own IK_left: "
                                               "the hand holds the gun's own node"));
  /* an attachment with no grip node of its own (the optic): untouched */
  {
    const TfpGraftLocal before = gik_node();
    for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&before) && !call_count);
  }
  /* a vertical grip fitted: the gun's IK_left slides onto its node, eased, the rig never written */
  fit_grip(ahead);
  const TfpGraftMatrix want = gik_target();
  const float dist = gik_from(&game, want.values + 12);
  const int on = gik_until_at(&t, want.values + 12, dist, 60);
  const int slide_frames = (int)(tfp_gik_seconds(dist) / .016);
  CHECK(on >= slide_frames - 1 && on <= slide_frames + 2);
  for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(gik_node_from(want.values + 12) < 1e-5f && tfp_arm_drive_held() && !rig_sets());
  gik_writes_only_node();
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_frames && g.ik_full >= 20 && g.ik_alone >= g.ik_frames && g.ik_share == 1 && !g.frames);
  CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "Animated arms off: the game's IK target (the gun's own IK_left) moved onto the fitted grip"));
  printf("arm drive: game IK: Animated arms off: the gun's IK_left on the fitted grip's node %.3f m away in %d frames of 16 ms, no gate, the rig not written\n",
         (double)dist, on + 1);
  /* a reload the game flags: eased back onto the game's own record, bit for bit; on again once it clears */
  reload_flag(true);
  const int back = gik_until_game(&t, &game, dist, 60);
  CHECK(back >= slide_frames - 1 && back <= slide_frames + 2 && !tfp_arm_drive_held());
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_why == TFP_GIK_ACTION && g.ik_restores == 1);
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.ik_frames && strstr(tfp_arm_drive_grip_ik_line(&g), "stays on the gun's own IK_left: the game's action (a reload it flags, or a hold)"));
  reload_flag(false);
  CHECK(gik_until_at(&t, want.values + 12, dist, 60) >= 0);
  /* a hold (a throw, a stratagem): the same */
  tfp_arm_drive_set_hold(true);
  CHECK(gik_until_game(&t, &game, dist, 60) >= 0);
  tfp_arm_drive_set_hold(false);
  CHECK(gik_until_at(&t, want.values + 12, dist, 60) >= 0);
  /* a handgun (one hand): eased back */
  tfp_arm_drive_set_grip(true, true);
  CHECK(gik_until_game(&t, &game, dist, 60) >= 0);
  tfp_arm_drive_set_grip(true, false);
  CHECK(gik_until_at(&t, want.values + 12, dist, 60) >= 0);
  /* another gun: the first one's node back at once */
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  gun_is(GUN);
  CHECK(gik_until_at(&t, want.values + 12, dist, 60) >= 0);
  /* another camera: back at once */
  request(4);
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  request(6);
  CHECK(gik_until_at(&t, want.values + 12, dist, 60) >= 0);
  /* the grip option off, or game_ik_off.txt: back at once */
  tfp_arm_drive_set_grip(false, false);
  grip_draw(t += 16, &hand, &socket);
  CHECK(gik_is(&game) && !tfp_arm_drive_held());
  tfp_arm_drive_set_grip(true, false);
  CHECK(gik_until_at(&t, want.values + 12, dist, 60) >= 0);
  /* switched off altogether (the hook comes out): released at once */
  tfp_arm_drive_set_game_ik_alone(false);
  CHECK(tfp_arm_drive_release() && gik_is(&game) && !tfp_arm_drive_held());
  forget_calls();
  for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(!call_count && gik_is(&game));
  /* Animated arms on, the body's hand nowhere near a grip node (0.456 m off, the user's log): the gate never holds it, and
   * the gun's IK_left still goes onto the fitted grip */
  static const float away[3] = {.456f, 0, 0};
  float away_ahead[3];
  for (unsigned i = 0; i < 3; i++) away_ahead[i] = away[i] + ahead[i];
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], away, NULL);
  gik_gun();
  const TfpGraftLocal game_far = gik_node();
  fit_grip(away_ahead);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  t = 1000;
  const TfpGraftMatrix want_far = gik_target();
  const float dist_far = gik_from(&game_far, want_far.values + 12);
  CHECK(gik_until_at(&t, want_far.values + 12, dist_far, 60) >= 0);
  tfp_arm_drive_grip_take(&g);
  CHECK(!g.held && g.state == TFP_ARM_GRIP_FREE && g.gate == TFP_ARM_GATE_FAR && g.ik_frames && g.ik_why == TFP_GIK_NONE);
  reload_flag(true);
  CHECK(gik_until_game(&t, &game_far, dist_far, 60) >= 0);
  reload_flag(false);
  CHECK(gik_until_at(&t, want_far.values + 12, dist_far, 60) >= 0);
  printf("arm drive: game IK: Animated arms on, the body's hand 0.456 m off any grip node: the gun's IK_left still on the fitted grip; a reload puts it back\n");
  /* Animated arms switched off live while the drive's values are in the rig (arms_live_keep.txt): they go back on the
   * next draw, and the gun's IK_left stays on the grip */
  tfp_arm_drive_set(true, false, 1);
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(stats().owned);
  tfp_arm_drive_set(false, false, 1);
  tfp_arm_drive_set_game_ik_alone(true);
  forget_calls();
  grip_draw(t += 16, &hand, &socket);
  CHECK(!stats().owned && rig_sets() && gik_node_from(want_far.values + 12) < 1e-5f);
  forget_calls();
  for (int i = 0; i < 5; i++) grip_draw(t += 16, &hand, &socket);
  CHECK(!rig_sets() && gik_node_from(want_far.values + 12) < 1e-5f);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
}
/* Two attachments with grip nodes: the one on the gun's underbarrel slot is the hand's, else the nearest to the gun's IK_left. */
static TfpGraftMatrix gik_choice(bool foregrip_on_slot) {
  static const float zero[3] = {0, 0, 0};
  float ahead[3], optic_grip[3];
  forward_of_socket(.12f, -.04f, ahead);
  forward_of_socket(.05f, .06f, optic_grip); /* nearer the gun's IK_left than the foregrip's, but not on the underbarrel slot */
  TfpGraftMatrix hand, socket;
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, optic_grip);
  n32(links_of(OPTIC), (3u << 16) | 2); /* the optic on gun node 3 (not attach_underbarrel) */
  gik_gun();
  fit_grip(ahead);
  if (!foregrip_on_slot) n32(links_of(FOREGRIP), (3u << 16) | 2);
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  uint64_t t = 1000;
  for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
  TfpGraftMatrix root, optic;
  CHECK(read_fake(&f, worlds_of(GUN), &root, 64) && read_fake(&f, worlds_of(OPTIC) + 64, &optic, 64));
  return tfp_graft_relative(&optic, &root);
}
/* The support hand's offset (src/support_hand.h): the hand's target moved along the gun's axes, with and without a fitted
 * grip, in both arm modes; zero leaves every path as before it, bit for bit. */
static TfpGraftMatrix sh_expect(const TfpGraftMatrix *target_in_root, const double off[6]) {
  TfpGraftMatrix root, out;
  CHECK(read_fake(&f, worlds_of(GUN), &root, 64));
  const TfpGraftMatrix gun = tfp_graft_relative(&root, &root); /* the IK_left hangs on the gun's root here */
  CHECK(tfp_sh_apply(target_in_root, &gun, off, &out));
  return out;
}
static void test_support_hand_offset(void) {
  static const float zero[3] = {0, 0, 0};
  static const double none[6] = {0, 0, 0, 0, 0, 0}, moved[6] = {.02, .03, -.01, 0, 0, 0}, turned[6] = {.02, .03, -.01, 20, -10, 5};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  TfpGraftMatrix hand, socket;
  TfpArmDriveGrip g;
  for (int alone = 0; alone < 2; alone++) {
    fresh();
    grip_resources();
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    gik_gun();
    const TfpGraftLocal game = gik_node();
    const TfpGraftMatrix own = tfp_graft_local_matrix(&game);
    tfp_arm_drive_set(!alone, true, 1);
    tfp_arm_drive_set_grip(true, false);
    tfp_arm_drive_set_game_ik(true);
    tfp_arm_drive_set_game_ik_alone(alone);
    uint64_t t = 1000;
    /* zero (also NULL): no grip fitted, the gun's own node is the game's and nothing is written: today's path */
    tfp_arm_drive_set_support_hand(none);
    for (int i = 0; i < 20; i++) grip_draw(t += 16, &hand, &socket);
    tfp_arm_drive_grip_take(&g);
    CHECK(gik_is(&game) && !g.ik_writes && !g.ik_hand && g.ik_why == TFP_GIK_GUN_OWN && !tfp_arm_drive_held());
    /* an offset, no grip fitted: the gun's own IK_left moves from where the game keeps it by the offset along the gun's axes */
    tfp_arm_drive_set_support_hand(moved);
    const TfpGraftMatrix want = sh_expect(&own, moved);
    CHECK(fabsf(want.values[12] - game.position[0] - .02f) < 1e-6f && fabsf(want.values[13] - game.position[1] - .03f) < 1e-6f &&
          fabsf(want.values[14] - game.position[2] + .01f) < 1e-6f);
    const float d1 = gik_from(&game, want.values + 12);
    CHECK(gik_until_at(&t, want.values + 12, d1, 60) >= 0);
    tfp_arm_drive_grip_take(&g);
    CHECK(g.ik_hand && g.ik_hand_own == g.ik_hand && g.ik_hand == g.ik_frames && tfp_arm_drive_held());
    CHECK(strstr(tfp_arm_drive_grip_ik_line(&g), "no grip fitted) moved by the support hand's offset"));
    gik_writes_only_node();
    { const TfpGraftLocal n = gik_node(); const TfpGraftMatrix m = tfp_graft_local_matrix(&n); CHECK(n.preserved[3] == 7 && grip_degrees(&m, &own) < .001f); } /* moved, not turned */
    /* and turned: yaw, pitch, roll about the hand's own place */
    tfp_arm_drive_set_support_hand(turned);
    const TfpGraftMatrix want2 = sh_expect(&own, turned);
    for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
    { const TfpGraftLocal n = gik_node(); const TfpGraftMatrix m = tfp_graft_local_matrix(&n);
      CHECK(gik_from(&n, want2.values + 12) < 1e-5f && grip_degrees(&m, &want2) < .01f && grip_degrees(&m, &own) > 15); }
    /* back to zero: eased back onto the game's own record bit for bit, and nothing held */
    tfp_arm_drive_set_support_hand(NULL);
    CHECK(gik_until_game(&t, &game, d1, 60) >= 0 && gik_is(&game) && !tfp_arm_drive_held());
    tfp_arm_drive_grip_take(&g);
    CHECK(g.ik_why == TFP_GIK_GUN_OWN);
    /* a fitted grip: with no offset its node exactly, as before; with one, its node moved along the gun's axes */
    fit_grip(ahead);
    const TfpGraftMatrix grip = gik_target();
    CHECK(gik_until_at(&t, grip.values + 12, gik_from(&game, grip.values + 12), 80) >= 0);
    for (int i = 0; i < 10; i++) grip_draw(t += 16, &hand, &socket);
    CHECK(gik_node_from(grip.values + 12) < 1e-5f);
    tfp_arm_drive_grip_take(&g);
    CHECK(!g.ik_hand);
    tfp_arm_drive_set_support_hand(turned);
    const TfpGraftMatrix want3 = sh_expect(&grip, turned);
    for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
    { const TfpGraftLocal n = gik_node(); const TfpGraftMatrix m = tfp_graft_local_matrix(&n);
      CHECK(gik_from(&n, want3.values + 12) < 1e-5f && grip_degrees(&m, &want3) < .01f); }
    tfp_arm_drive_grip_take(&g);
    CHECK(g.ik_hand && !g.ik_hand_own && strstr(tfp_arm_drive_grip_ik_line(&g), "with the support hand's offset"));
    tfp_arm_drive_set_support_hand(none);
    for (int i = 0; i < 60; i++) grip_draw(t += 16, &hand, &socket);
    CHECK(gik_node_from(grip.values + 12) < 1e-5f);
    /* a reload the game flags: the hand is the game's, offset or not, and the record goes back bit for bit */
    tfp_arm_drive_set_support_hand(moved);
    reload_flag(true);
    for (int i = 0; i < 80; i++) grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&game) && !tfp_arm_drive_held());
    reload_flag(false);
    tfp_arm_drive_set_support_hand(NULL);
    tfp_arm_drive_set(false, true, 1);
    tfp_arm_drive_set_game_ik_alone(false);
    CHECK(tfp_arm_drive_release() && gik_is(&game));
    printf("arm drive: support hand (Animated arms %s): an offset moves the game's IK target %.3f m from the gun's own IK_left and onto the fitted grip "
           "plus the offset, turned within 0.01 degrees; zero is the game's record bit for bit\n", alone ? "off" : "on", (double)d1);
  }
}
static void test_game_ik_foregrip_choice(void) {
  gik_choice(true);
  const TfpGraftMatrix want = gik_target();
  CHECK(gik_node_from(want.values + 12) < 1e-5f);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  const TfpGraftMatrix near = gik_choice(false);
  CHECK(gik_node_from(near.values + 12) < 1e-5f);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  printf("arm drive: game IK: two attachments with grip nodes: the underbarrel slot's is the target; neither on it, the nearest to the gun's IK_left\n");
}
/* ---- round 67: the hand that is drawn, and the left arm's reach with Animated arms off ---- */
/* The user, the third time ("still not grabbing the grip"), Animated arms off and on: every Grip line said held, yet each of
 * its numbers was of something this mod set itself (the gun's IK_left; rig node 13 read back straight after its own write)
 * or of the third-person body. Here the rig and the glove are evaluated by the fake engine, so what the probe reads at the
 * hook's entry, after the writes and once the draw has returned is the pose a renderer would get. */
static TfpArmDriveVisible vis_take(void) { TfpArmDriveVisible v; tfp_arm_drive_visible_take(&v); return v; }
static TfpGraftMatrix game_hand; /* rig node 13 as the game evaluated it */
static bool rig_is_games(void) {
  TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
  rig_locals(now);
  return !memcmp(now, game_locals, sizeof now);
}
/* the gun's own IK_left (gun node 2) on the rig's own static left hand, as in the game (round 38), and a vertical grip
 * fitted `ahead` of it when supplied; the rig and the glove evaluated by the fake engine */
static void visible_world(const float *ahead, bool vertical) {
  float own[3];
  const TfpGraftMatrix hand = body_now[body_left_hand()];
  for (unsigned i = 0; i < 3; i++) own[i] = rig_world[13].values[12 + i] - hand.values[12 + i];
  fresh();
  grip_resources();
  grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], own, NULL);
  gik_gun();
  if (ahead) { /* the vertical node's turn, placed back where fit_grip put it */
    float fitted[3];
    for (unsigned i = 0; i < 3; i++) fitted[i] = own[i] + ahead[i];
    fit_grip(fitted);
    grip_node_vertical(vertical);
    TfpGraftMatrix node;
    CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &node, 64));
    for (unsigned i = 0; i < 3; i++) node.values[12 + i] = hand.values[12 + i] + fitted[i];
    put(worlds_of(FOREGRIP) + 64, &node, 64);
  }
  evaluates_rig = evaluates_glove = true;
  evaluate_all(RIG), evaluate_all(GLOVE); /* as the game evaluated them for this frame */
  CHECK(read_fake(&f, worlds_of(RIG) + 13 * 64, &game_hand, 64) && grip_m(&game_hand, &rig_world[13]) < 1e-4f);
}
static float vis_grip_m(void) { /* rig node 13 as the fake evaluated it, from the fitted grip's node */
  TfpGraftMatrix h, g;
  CHECK(read_fake(&f, worlds_of(RIG) + 13 * 64, &h, 64) && read_fake(&f, worlds_of(FOREGRIP) + 64, &g, 64));
  return grip_m(&h, &g);
}
/* one draw: the hook, what the draw itself leaves (`inside`, NULL: nothing), the probe's last point, the put-back */
static bool vis_draw(uint64_t now, void (*inside)(void)) {
  tfp_arm_drive_set_rest(now, TFP_ARM_REST_NONE, 0);
  const bool after = tfp_arm_drive_render(WORLD, true);
  if (inside) inside();
  tfp_arm_drive_after_draw();
  if (after) tfp_arm_drive_after_render();
  return after;
}
static float drawn_m; /* rig node 13 from the grip as the draw had it (between the hook and the put-back) */
static void note_drawn(void) { drawn_m = vis_grip_m(); }
static void repose_hand(void) { put(worlds_of(RIG) + 13 * 64, &game_hand, 64); } /* the game's own hand put back inside the draw */
/* the game poses the rig anew between two draws (game_locals: what it holds now), evaluated with the glove on it */
static void game_pose(void) { put(locals_of(RIG), game_locals, sizeof game_locals), evaluate_all(RIG), evaluate_all(GLOVE); }
static TfpGraftLocal drawn_thumb;
static void note_drawn_thumb(void) {
  CHECK(read_fake(&f, locals_of(RIG) + 64 * 26, &drawn_thumb, sizeof drawn_thumb));
}
static void test_fixed_fitted_fingers(bool steady_arms) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tfp_arm_drive_set(steady_arms, true, 1);
  tfp_arm_drive_set_planted(steady_arms, TFP_ARM_REST_NONE, false);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  tfp_arm_drive_set_visible_hand(true);
  for (uint64_t t = 1000; t < 2000; t += 16) vis_draw(t, NULL);
  vis_draw(2000, note_drawn_thumb);
  CHECK(vis_take().reach_held > 0);
  const TfpGraftLocal held = drawn_thumb;
  const TfpGraftLocal bent = tfp_graft_bend_z(game_locals[26], 30);
  put(locals_of(RIG) + 64 * 26, &bent, sizeof bent);
  evaluate_all(RIG);
  vis_draw(2016, note_drawn_thumb);
  CHECK(!memcmp(held.basis, drawn_thumb.basis, sizeof held.basis));
  TfpGraftLocal restored;
  CHECK(read_fake(&f, locals_of(RIG) + 64 * 26, &restored, sizeof restored));
  CHECK(!memcmp(&restored, &bent, sizeof bent));
  reload_flag(true);
  for (uint64_t t = 2032; t < 2800; t += 16) vis_draw(t, NULL);
  vis_draw(2800, note_drawn_thumb);
  CHECK(!memcmp(bent.basis, drawn_thumb.basis, sizeof bent.basis));
}
/* round 68: the frames line's rows (X, Y, Z, origin: 12 floats) */
static float vis_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static double vis_rows_degrees(const float *a, const float *b) {
  double trace = 0;
  for (unsigned i = 0; i < 9; i++) trace += (double)a[i] * b[i];
  const double c = (trace - 1) / 2;
  return acos(c > 1 ? 1 : c < -1 ? -1 : c) * 180 / 3.14159265358979323846;
}
static float vis_gap(const float *a, const float *b) {
  const float d[3] = {a[9] - b[9], a[10] - b[10], a[11] - b[11]};
  return sqrtf(vis_dot(d, d));
}
static void test_animated_foregrip_uses_native_hand(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  evaluate_all(CAMERA);
  TfpGraftMatrix camera, shoulder_world;
  CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 10, &shoulder_world, sizeof shoulder_world));
  const TfpGraftMatrix shoulder_in_camera = tfp_graft_relative(&shoulder_world, &camera);
  const double anchor[3] = {shoulder_in_camera.values[12], shoulder_in_camera.values[13], shoulder_in_camera.values[14]};
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_anchor(true, true, anchor, NULL);
  uint64_t now = 1000;
  TfpArmDriveGrip grip;

  /* Third-person movement can swing its hand away while the native view is still carrying the weapon. */
  const unsigned left = body_left_hand();
  TfpGraftMatrix swung = body_now[left];
  swung.values[12] += .75f;
  put(worlds_of(BODY) + 64 * left, &swung, sizeof swung);
  for (int i = 0; i < 35; ++i) vis_draw(now += 16, note_drawn);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_RIG_ON && grip.attachment && grip.body_m > .4f);
  CHECK(grip.state == TFP_ARM_GRIP_HELD && drawn_m < 1e-3f && rig_is_games());

  /* A native reach away from the grip and IK target can release it even without an action flag. */
  const TfpGraftLocal shoulder = game_locals[10];
  game_locals[10] = tfp_graft_bend_z(shoulder, 70);
  game_pose();
  for (int i = 0; i < 35; ++i) vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_RIG_AWAY && grip.state == TFP_ARM_GRIP_FREE && grip.let_far == 1);

  /* Reload takes precedence even when the native hand is still near the grip. */
  game_locals[10] = shoulder;
  game_pose();
  reload_flag(true);
  vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_ACTION);
  reload_flag(false);
  for (int i = 0; i < 35; ++i) vis_draw(now += 16, note_drawn);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_RIG_ON && grip.state == TFP_ARM_GRIP_HELD && drawn_m < 1e-3f);
}
static void test_animated_stock_grip_uses_native_hand(void) {
  visible_world(NULL, false);
  evaluate_all(CAMERA);
  TfpGraftMatrix camera, shoulder_world;
  CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 10, &shoulder_world, sizeof shoulder_world));
  const TfpGraftMatrix shoulder_in_camera = tfp_graft_relative(&shoulder_world, &camera);
  const double anchor[3] = {shoulder_in_camera.values[12], shoulder_in_camera.values[13], shoulder_in_camera.values[14]};
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_anchor(true, true, anchor, NULL);
  uint64_t now = 1000;
  TfpArmDriveGrip grip;
  for (int i = 0; i < 35; ++i) vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.nodes == 1 && !grip.attachment && grip.gate == TFP_ARM_GATE_RIG_ON);

  /* Only the third-person arm swings away. The barrel and native wrist stay put. */
  const unsigned left = body_left_hand();
  TfpGraftMatrix swung = body_now[left];
  swung.values[12] += .50f;
  put(worlds_of(BODY) + 64 * left, &swung, sizeof swung);
  for (int i = 0; i < 20; ++i) vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_RIG_ON && grip.state == TFP_ARM_GRIP_HELD);
  CHECK(grip.let_fast == 0 && grip.let_far == 0 && grip.held == 20);

  reload_flag(true);
  vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_ACTION && grip.let_action == 1);
  reload_flag(false);
  for (int i = 0; i < 35; ++i) vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_RIG_ON && grip.state == TFP_ARM_GRIP_HELD);

  /* The same stock weapon can also release for a native, unflagged action. */
  const TfpGraftLocal shoulder = game_locals[10];
  game_locals[10] = tfp_graft_bend_z(shoulder, 70);
  game_pose();
  vis_draw(now += 16, NULL);
  tfp_arm_drive_grip_take(&grip);
  CHECK(grip.gate == TFP_ARM_GATE_RIG_AWAY && grip.state == TFP_ARM_GRIP_FREE && grip.let_far == 1);
  game_locals[10] = shoulder;
}
/* A pending native socket local models a direction change between the
 * particle update and the arm draw. Re-evaluating the rig would move it. */
static void test_fitted_support_skin(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  tfp_arm_drive_set_visible_hand(true);
  for (unsigned i = 0; i < 60; ++i) vis_draw(1000 + i * 16, NULL);
  tfp_arm_drive_set_early_point(true);
  tfp_arm_drive_set_plant_skin(true);
  tfp_arm_drive_set_fitted_skin(true, true);
  tfp_arm_drive_set_skin_sink(worlds_of(RIG));
  const unsigned socket = TFP_GRAFT_RIG_SOCKET;
  TfpGraftLocal staged = game_locals[socket];
  staged.position[0] += .016f;
  put(locals_of(RIG) + 64 * socket, &staged, sizeof staged);
  TfpGraftMatrix native, shown;
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * socket, &native, sizeof native));
  /* World-space rounding on the fitted target must not wake the rig
   * and apply the staged socket move during this draw. */
  TfpGraftMatrix grip;
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, sizeof grip));
  grip.values[12] += .00005f;
  put(worlds_of(FOREGRIP) + 64, &grip, sizeof grip);
  forget_calls();
  CHECK(!vis_draw(1960, NULL));
  CHECK(!rig_sets() && !updates);
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * socket, &shown, sizeof shown));
  CHECK(!memcmp(&native, &shown, sizeof native));
  const TfpArmSkinFrame *pose = tfp_arm_drive_skin_pose();
  CHECK(pose && pose->rig_worlds == worlds_of(RIG));
  const TfpSkinEarly *rig = &pose->mesh[0].pose;
  CHECK(rig->mask[13] && !rig->mask[34] && !rig->mask[socket] && !rig->mask[TFP_GRAFT_RIG_EYE]);
  CHECK(tfp_arm_drive_skin_scene(WORLD) == pose->binding);
  const uintptr_t flags = AVATAR + FP_AVATAR_FLAGS;
  put(flags + 10, (uint8_t[]){4}, 1);
  put(flags + 15, (uint8_t[]){32}, 1);
  CHECK(tfp_arm_drive_skin_scene(WORLD) == pose->binding);
  reload_flag(true);
  CHECK(!tfp_arm_drive_skin_scene(WORLD));
  reload_flag(false);
  put(flags + 10, (uint8_t[]){0}, 1);
  put(flags + 15, (uint8_t[]){0}, 1);
  tfp_arm_drive_set(true, true, 1);
  CHECK(!tfp_arm_drive_skin_scene(WORLD));
}

static void test_visible_hand_alone(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead); /* the standard vertical grip: 0.12 m forward and down from the gun's own node */
  visible_world(ahead, true);
  const TfpGraft map = bound_map();
  TfpGripFingers fingers;
  CHECK(tfp_grip_fingers_find(&map, fn, &fingers));
  bool allowed[TFP_GRAFT_RIG_NODES] = {false};
  allowed[10] = allowed[12] = allowed[13] = true;
  for (unsigned k = 0; k < TFP_GF_FINGERS; k++)
    for (unsigned j = 0; j < 3; j++) allowed[map.fp[fingers.joint[k][j]]] = true;
  const float entry_m = vis_grip_m();
  CHECK(entry_m > .1f && entry_m < .15f);
  const TfpGraftLocal ik_game = gik_node();
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  tfp_arm_drive_set_grip_thumb(true);
  uint64_t t = 1000;
  /* round 67b: without visible_hand_on.txt the reach never runs: round 63's behaviour (the IK target only), the rig never
   * written, the drawn hand off the grip; the probe still measures */
  for (int i = 0; i < 40; i++) CHECK(!vis_draw(t += 16, note_drawn));
  CHECK(!rig_sets() && rig_is_games() && fabsf(drawn_m - entry_m) < 1e-4f);
  TfpArmDriveVisible v = vis_take();
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  CHECK(v.frames == 40 && !v.drive_frames && !v.reach_on && !v.reach_frames && !v.no_grip && v.hand[TFP_ARM_VIS_DRAWN].n == 40 && !v.reposed);
  CHECK(fabsf(v.hand[TFP_ARM_VIS_ENTRY].m - entry_m) < 1e-4f && fabsf(v.hand[TFP_ARM_VIS_DRAWN].m - entry_m) < 1e-4f && v.own.n && v.own.m < 1e-3f);
  CHECK(v.arm_units == 2 && v.hand_bones == 1 && v.glove[TFP_ARM_VIS_DRAWN].n == 40 && v.glove_off_m < 1e-4f && v.ik_kept >= 30 && !v.ik_rewritten);
  {
    const char *line = tfp_arm_drive_visible_line(&v, 0), *more = tfp_arm_drive_visible_line(&v, 1);
    printf("arm drive: visible hand: round 63 alone: %s\n  %s\n", line, more);
    CHECK(strlen(line) < 640 && strlen(more) < 640);
    printf("  (%zu and %zu characters)\n", strlen(line), strlen(more));
    CHECK(strstr(line, "Animated arms off (the game's own arm pose; the mod's left-arm reach switched off)") &&
          strstr(line, "reading: off the grip, nothing of this mod moved the arm: the game's pose does not follow the moved IK_left"));
    CHECK(strstr(more, "frames still this mod's record, 0 rewritten by the game") && strstr(more, "forward of the grip as the camera sees it"));
    const char *ik = tfp_arm_drive_grip_ik_line(&g);
    CHECK(strstr(ik, "the game's IK target (the gun's own IK_left) moved onto the fitted grip") && !strstr(ik, "held by"));
    /* round 67b: node 13's turn against the grip node, measured (the vertical grip's node is turned from the game's hand) */
    CHECK(v.hand_turn[TFP_ARM_VIS_ENTRY].n == 40 && v.hand_turn[TFP_ARM_VIS_DRAWN].n == 40 && v.hand_turn[TFP_ARM_VIS_DRAWN].m > 1);
    CHECK(strstr(line, "(moved after the writes on 0 frames); turned from it: at the entry 51.9 deg (51.9 to 51.9), written 51.9 deg"));
  }
  CHECK(!stats().restores && !stats().reach_restores);
  /* round 67b: game_ik_off.txt too and no visible_hand_on.txt: the hook still runs the probe, nothing of the rig or the gun is
   * written */
  tfp_arm_drive_set_game_ik(false);
  forget_calls();
  for (int i = 0; i < 10; i++) CHECK(!vis_draw(t += 16, note_drawn));
  CHECK(!rig_sets() && rig_is_games() && gik_is(&ik_game) && fabsf(drawn_m - entry_m) < 1e-4f);
  v = vis_take();
  CHECK(v.frames == 10 && v.hand[TFP_ARM_VIS_DRAWN].n == 10 && !v.reach_on && !v.reach_frames);
  tfp_arm_drive_set_game_ik(true);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  (void)vis_take();
  /* round 67: the left arm reached onto the grip, eased, only nodes 10, 12, 13 and the fingers written, and put back after
   * every draw bit for bit */
  tfp_arm_drive_set_visible_hand(true);
  int on = -1;
  float last = entry_m;
  for (int i = 0; i < 60; i++) {
    forget_calls();
    CHECK(vis_draw(t += 16, note_drawn) || !i); /* round 67b: the reach's clock starts on its first frame (nothing of it ran while off) */
    CHECK(rig_is_games() && !stats().owned); /* every joint back after the draw, exactly */
    for (unsigned c = 0; c < call_count; c++) if (!calls[c].update && calls[c].unit == RIG) CHECK(allowed[calls[c].node]);
    CHECK(fabsf(drawn_m - last) < .03f); /* a glide, never a jump */
    last = drawn_m;
    if (on < 0 && drawn_m < 1e-3f) on = i;
  }
  CHECK(on >= 5 && on <= 30 && drawn_m < 1e-3f);
  v = vis_take();
  tfp_arm_drive_grip_take(&g);
  CHECK(v.reach_on && v.reach_frames >= 55 && v.reach_held >= 25 && v.hand[TFP_ARM_VIS_WRITTEN].m < 1e-3f && v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && !v.reposed);
  CHECK(!v.let_go && v.hand_turn[TFP_ARM_VIS_DRAWN].m < .5f);
  /* the reach's put-backs are not the drive's (the Arms: line with Animated arms off comes only on a change, as on main) */
  CHECK(!stats().restores && stats().reach_restores >= 55);
  CHECK(fabsf(v.hand[TFP_ARM_VIS_ENTRY].m - entry_m) < 1e-3f && v.glove[TFP_ARM_VIS_DRAWN].m < 1e-3f && v.glove_off_m < 1e-4f);
  CHECK(g.vertical && g.thumb_straight >= 50 && v.has_camera && fabsf(v.camera[0]) < 1e-3f && fabsf(v.camera[2]) < 1e-3f);
  CHECK(strstr(tfp_arm_drive_visible_line(&v, 0), "Animated arms off (the game's own arm pose; the mod's left-arm reach in force 59 of 60 frames") &&
        strstr(tfp_arm_drive_visible_line(&v, 0), "reading: off the grip as drawn on some frames (easing"));
  for (int i = 0; i < 20; i++) vis_draw(t += 16, note_drawn);
  v = vis_take();
  {
    const char *line = tfp_arm_drive_visible_line(&v, 0), *more = tfp_arm_drive_visible_line(&v, 1);
    printf("arm drive: visible hand: the reach on the grip in %d frames of 16 ms: %s\n  %s\n", on + 1, line, more);
    CHECK(strstr(line, "reach in force 20 of 20 frames, 20 all the way") && strstr(line, "reading: on the grip in the rig's matrices once the draw returned (not what the screen shows: round 68)"));
    CHECK(!strstr(line, "on the grip as drawn")); /* round 68: the rig's matrices after the draw are not what is drawn */
    CHECK(strstr(more, "drawn 0.000 m (0.000 to 0.000), 0.000 m from the rig's hand at most"));
    CHECK(strlen(line) < 690 && strlen(more) < 690);
    printf("  (%zu and %zu characters)\n", strlen(line), strlen(more));
    /* round 69: written before the render preparation (arms_prepare.txt), the rig's matrices once the draw returned are what was
     * drawn, and the reading says so; back at the draw, round 68's words again */
    tfp_arm_drive_set_early_point(true);
    line = tfp_arm_drive_visible_line(&v, 0);
    CHECK(strstr(line, "reading: on the grip as drawn (written before the render preparation, the point the screen shows: round 69)") &&
          strlen(line) < 690);
    tfp_arm_drive_set_early_point(false);
    line = tfp_arm_drive_visible_line(&v, 0);
    CHECK(strstr(line, "(not what the screen shows: round 68)"));
    /* round 68: the frames line, every matrix in the gun root's frame: the node, the hold (the node's own frame without a
     * pose), the hand at the three points, the camera */
    const char *frames = tfp_arm_drive_visible_frames_line(&v);
    printf("arm drive: visible hand: frames: %s (%zu characters)\n", frames, strlen(frames));
    CHECK(frames && strlen(frames) < 690 && v.has_frame == 0x3f);
    CHECK(strstr(frames, "node X(") && strstr(frames, "; hold X(") && strstr(frames, "; hand entry X(") && strstr(frames, "; hand written X(") &&
          strstr(frames, "; hand drawn X(") && strstr(frames, "; camera X("));
    CHECK(!memcmp(v.frame[0], v.frame[1], sizeof v.frame[0])); /* no pose: the hold is the node */
    CHECK(vis_rows_degrees(v.frame[4], v.frame[1]) < .5 && vis_gap(v.frame[4], v.frame[1]) < 1e-3);
  }
  /* round 81: the quiet put-back (tfp_arm_drive_set_reach_quiet): after the draw the game's own records go back bit for bit, but
   * nothing is evaluated (no World.update_unit of the rig or its arm units: in the game that update queues one more skin
   * message per mesh, with the game's pose, into the pool of the next frame, which the renderer may apply after the reach's).
   * The worlds keep the reach until the game's own next evaluation (game_pose here); the next frame reaches as before. Every
   * other put-back (a let-go, a refusal, the release) still evaluates. */
  {
    tfp_arm_drive_set_reach_quiet(true);
    const uint64_t restores = stats().reach_restores;
    TfpGraftMatrix reach_hand;
    for (int i = 0; i < 20; i++) {
      game_pose(); /* the game's frame: its records and its evaluation */
      tfp_arm_drive_set_rest(t += 16, TFP_ARM_REST_NONE, 0);
      CHECK(tfp_arm_drive_render(WORLD, true));
      note_drawn();
      CHECK(drawn_m < 1e-3f);
      CHECK(read_fake(&f, worlds_of(RIG) + 13 * 64, &reach_hand, 64));
      tfp_arm_drive_after_draw();
      forget_calls();
      tfp_arm_drive_after_render();
      CHECK(rig_is_games() && !stats().owned && sets > 0 && !updates); /* the records the game's again, nothing evaluated */
      for (unsigned c = 0; c < call_count; c++) CHECK(!calls[c].update && calls[c].unit == RIG && allowed[calls[c].node]);
      TfpGraftMatrix after;
      CHECK(read_fake(&f, worlds_of(RIG) + 13 * 64, &after, 64) && !memcmp(&after, &reach_hand, sizeof after)); /* not evaluated */
    }
    CHECK(stats().reach_restores == restores + 20);
    v = vis_take();
    CHECK(v.reach_frames == 20 && v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && v.hand[TFP_ARM_VIS_DRAWN].n == 20);
    /* the release with the reach in the rig: evaluated, quiet or not */
    game_pose();
    tfp_arm_drive_set_rest(t += 16, TFP_ARM_REST_NONE, 0);
    CHECK(tfp_arm_drive_render(WORLD, true));
    forget_calls();
    CHECK(tfp_arm_drive_release() && rig_is_games() && !stats().owned && updates >= 2);
    /* off again: the put-back after the draw evaluates (round 67) */
    tfp_arm_drive_set_reach_quiet(false);
    game_pose();
    tfp_arm_drive_set_rest(t += 16, TFP_ARM_REST_NONE, 0);
    CHECK(tfp_arm_drive_render(WORLD, true));
    tfp_arm_drive_after_draw();
    forget_calls();
    tfp_arm_drive_after_render();
    CHECK(rig_is_games() && !stats().owned && updates >= 2 && calls[sets].unit == RIG && calls[sets].update);
    for (int i = 0; i < 20; i++) vis_draw(t += 16, note_drawn);
    v = vis_take();
    CHECK(v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f);
    printf("arm drive: visible hand: the quiet put-back: the game's records back after 20 draws, nothing evaluated after them\n");
  }
  /* round 68: a pose for the hand on the grip (src/grip_pose.h; the feel build's grip_try.txt lever): fingers up the handle,
   * the back of the hand to the gun's left, the wrist 2 cm left of the node. The reach turns the hand to it (eased, as
   * every reach), the probe measures against it, the fingers close round the handle carried into the hand's frame; NULL
   * goes back to the node's own frame */
  {
    const TfpGripPose up = {{0, 0, 1}, {-1, 0, 0}, {-.02, 0, 0}, {50, 60, 62, 58}, 25};
    tfp_arm_drive_set_grip_pose(&up);
    for (int i = 0; i < 60; i++) vis_draw(t += 16, note_drawn);
    (void)vis_take();
    for (int i = 0; i < 20; i++) vis_draw(t += 16, note_drawn);
    v = vis_take();
    CHECK(v.has_frame == 0x3f && v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && v.hand_turn[TFP_ARM_VIS_DRAWN].m < .5f);
    const float *node = v.frame[0], *hold = v.frame[1];
    const float up_handle[3] = {-node[3], -node[4], -node[5]};
    CHECK(vis_dot(hold, up_handle) > .999f); /* the hand's X up the handle */
    CHECK(vis_rows_degrees(hold, node) > 30); /* not the node's turn */
    CHECK(fabsf(vis_gap(hold, node) - .02f) < 1e-3f); /* the wrist 2 cm from the node */
    CHECK(vis_rows_degrees(v.frame[4], hold) < .5 && vis_gap(v.frame[4], hold) < 1e-3);
    CHECK(rig_is_games() && !stats().owned); /* still put back after every draw */
    tfp_arm_drive_set_grip_pose(NULL);
    for (int i = 0; i < 60; i++) vis_draw(t += 16, note_drawn);
    (void)vis_take();
    for (int i = 0; i < 20; i++) vis_draw(t += 16, note_drawn);
    v = vis_take();
    CHECK(!memcmp(v.frame[0], v.frame[1], sizeof v.frame[0]) && v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && v.hand_turn[TFP_ARM_VIS_DRAWN].m < .5f);
    printf("arm drive: visible hand: a pose on the grip (fingers up the handle) held, then the node's own frame again\n");
  }
  /* round 70: the reach's style with Animated arms off: the shoulder fixed in the camera's frame, the elbow down and out from
   * the eye, the hand turned about the handle to its forearm, the straight thumb forward. The hand is on the hold the probe
   * measures (the natural hold's K), the shoulder written where the anchor is as the camera sees it, the rig still the game's
   * after every draw; the arm line says so. Off again: round 69's reach */
  {
    /* the anchor: the rig's own shoulder as the camera sees it, 4 cm lower and 2 cm further left (this fake's camera is not at a
     * head: TFP_REACH_SHOULDER_EYE would be out of reach) */
    CHECK(v.has_arm & 1);
    const double eye[3] = {v.arm[TFP_ARM_VIS_ENTRY][1][0] - .02, v.arm[TFP_ARM_VIS_ENTRY][1][1], v.arm[TFP_ARM_VIS_ENTRY][1][2] - .04};
    tfp_arm_drive_set_reach_style(TFP_REACH_POLE_EYE, true, true);
    tfp_arm_drive_set_reach_shoulder(eye);
    for (int i = 0; i < 120; i++) vis_draw(t += 16, note_drawn);
    (void)vis_take();
    for (int i = 0; i < 20; i++) vis_draw(t += 16, note_drawn);
    v = vis_take();
    CHECK(v.has_frame == 0x3f && v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && v.hand_turn[TFP_ARM_VIS_DRAWN].m < .5f);
    CHECK(rig_is_games() && !stats().owned);
    CHECK((v.has_arm & 3) == 3 && v.anchored && v.natural && v.pole == TFP_REACH_POLE_EYE && v.thumb_forward);
    { /* the shoulder at the anchor, or forward of it towards the hand by the stretch's move (SHOULDER of the arm at most) */
      double moved[3], to_hand[3];
      for (unsigned k = 0; k < 3; k++) moved[k] = v.arm[TFP_ARM_VIS_WRITTEN][1][k] - eye[k], to_hand[k] = v.arm[TFP_ARM_VIS_WRITTEN][4][k] - eye[k];
      const double m = sqrt(moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2]);
      const double h = sqrt(to_hand[0] * to_hand[0] + to_hand[1] * to_hand[1] + to_hand[2] * to_hand[2]);
      CHECK(m < TFP_OG_SHOULDER * .62 && (m < .002 || (moved[0] * to_hand[0] + moved[1] * to_hand[1] + moved[2] * to_hand[2]) / (m * h) > .999));
      printf("arm drive: round 70: the shoulder written %.3f m from the anchor, towards the hand\n", m);
    }
    CHECK(v.arm[TFP_ARM_VIS_WRITTEN][3][2] < v.arm[TFP_ARM_VIS_WRITTEN][1][2]); /* the elbow below the shoulder */
    const char *arm = tfp_arm_drive_visible_arm_line(&v);
    printf("arm drive: visible hand: round 70's reach: %s (%zu characters)\n", arm, strlen(arm));
    CHECK(arm && strlen(arm) < 690 && strstr(arm, "shoulder anchored to the eye, elbow down and out from the eye, hold natural") && strstr(arm, "thumb forward"));
    CHECK(strstr(arm, "root 7 axes X(") && strstr(arm, "; entry root 7(") && strstr(arm, "; written root 7("));
    /* Reframe the eye while the rifle and grip stay put. The shoulder
     * moves toward the new pose while the wrist stays on the hold. */
    {
      const float start = v.arm[TFP_ARM_VIS_WRITTEN][1][0];
      float hold[12];
      memcpy(hold, v.frame[1], sizeof hold);
      TfpGraftMatrix camera, moved;
      CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
      moved = camera;
      for (unsigned i = 0; i < 3; ++i) moved.values[12 + i] += .08f * camera.values[i];
      put(worlds_of(CAMERA), &moved, sizeof moved);
      vis_draw(t += 16, note_drawn);
      v = vis_take();
      CHECK(fabsf(v.arm[TFP_ARM_VIS_WRITTEN][1][0] + .08f - start) < .018f);
      CHECK(v.hand[TFP_ARM_VIS_DRAWN].m < .002f && rig_is_games());
      for (unsigned i = 0; i < 15; ++i) vis_draw(t += 16, note_drawn);
      v = vis_take();
      CHECK(v.arm[TFP_ARM_VIS_WRITTEN][1][0] + .08f - start > .04f);
      CHECK(v.hand[TFP_ARM_VIS_DRAWN].m < .002f && rig_is_games());
      CHECK(vis_gap(v.frame[1], hold) < .001f && vis_rows_degrees(v.frame[1], hold) < .1f);
      CHECK(vis_gap(v.frame[4], hold) < .001f && vis_rows_degrees(v.frame[4], hold) < .5f);
      put(worlds_of(CAMERA), &camera, sizeof camera);
    }
    /* A settled hip hold keeps its shoulder with the fitted receiver
     * even as the eye moves across it. */
    {
      tfp_arm_drive_set_planted(false, TFP_ARM_REST_STAND, true);
      for (unsigned i = 0; i < 20; ++i) vis_draw(t += 16, note_drawn);
      v = vis_take();
      const float start = v.arm[TFP_ARM_VIS_WRITTEN][1][0];
      TfpGraftMatrix camera, moved;
      CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
      moved = camera;
      for (unsigned i = 0; i < 3; ++i) moved.values[12 + i] += .05f * camera.values[i];
      put(worlds_of(CAMERA), &moved, sizeof moved);
      for (unsigned i = 0; i < 12; ++i) vis_draw(t += 16, note_drawn);
      v = vis_take();
      CHECK(fabsf(v.arm[TFP_ARM_VIS_WRITTEN][1][0] + .05f - start) < .003f);
      CHECK(v.hand[TFP_ARM_VIS_DRAWN].m < .002f && rig_is_games());
      tfp_arm_drive_set_planted(false, TFP_ARM_REST_NONE, false);
      tfp_arm_drive_set_sprinting(true);
      for (unsigned i = 0; i < 12; ++i) vis_draw(t += 16, note_drawn);
      v = vis_take();
      CHECK(fabsf(v.arm[TFP_ARM_VIS_WRITTEN][1][0] + .05f - start) < .003f);
      CHECK(v.hand[TFP_ARM_VIS_DRAWN].m < .002f && rig_is_games());
      tfp_arm_drive_set_planted(false, TFP_ARM_REST_STAND, true);
      tfp_arm_drive_set_sprinting(false);
      for (unsigned i = 0; i < 12; ++i) vis_draw(t += 16, note_drawn);
      v = vis_take();
      CHECK(fabsf(v.arm[TFP_ARM_VIS_WRITTEN][1][0] + .05f - start) < .003f);
      put(worlds_of(CAMERA), &camera, sizeof camera);
      tfp_arm_drive_set_planted(false, TFP_ARM_REST_NONE, false);
    }
    tfp_arm_drive_set_reach_style(TFP_REACH_POLE_FIXED, false, false);
    tfp_arm_drive_set_reach_shoulder(NULL);
    for (int i = 0; i < 120; i++) vis_draw(t += 16, note_drawn);
    (void)vis_take();
    for (int i = 0; i < 20; i++) vis_draw(t += 16, note_drawn);
    v = vis_take();
    CHECK(!v.anchored && !v.natural && !v.thumb_forward && v.pole == TFP_REACH_POLE_FIXED && !memcmp(v.frame[0], v.frame[1], sizeof v.frame[0]));
    CHECK(v.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && rig_is_games());
    CHECK(strstr(tfp_arm_drive_visible_arm_line(&v), "shoulder the rig's, elbow on the fixed pole, hold the node's"));
  }
  /* round 67b: an action the game does not flag (an ammo check, a melee, a throw with put-away off, a climb, an emote): its
   * own pose has the hand far from the grip and from the gun's own IK_left: the reach lets go, eased, then writes nothing,
   * and takes the hand again once the game brings it back */
  {
    const TfpGraftLocal shoulder = game_locals[10];
    game_locals[10] = tfp_graft_bend_z(shoulder, 70);
    game_pose();
    const float away_m = vis_grip_m();
    CHECK(away_m > TFP_ARM_VIS_LET_GO_M + .1f);
    int gone = -1;
    for (int i = 0; i < 40; i++) {
      forget_calls();
      vis_draw(t += 16, note_drawn);
      CHECK(rig_is_games());
      if (gone < 0 && !rig_sets()) gone = i;
    }
    CHECK(gone >= 3 && gone <= 30 && fabsf(drawn_m - away_m) < 1e-4f);
    v = vis_take();
    CHECK(v.let_go == 40 && v.hand[TFP_ARM_VIS_ENTRY].least_m > TFP_ARM_VIS_LET_GO_M && v.own.least_m > TFP_ARM_VIS_LET_GO_M);
    const char *line = tfp_arm_drive_visible_line(&v, 0);
    printf("arm drive: visible hand: an un-flagged action, the game's hand %.3f m away: let go in %d frames: %s\n", (double)away_m, gone + 1, line);
    CHECK(strstr(line, "let go on 40 (the game's hand over 0.25 m from grip and IK_left)"));
    CHECK(strstr(line, "reading: off the grip: the game has the hand away from it (an action it does not flag), so the reach let go"));
    game_locals[10] = shoulder;
    game_pose();
    for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
    CHECK(drawn_m < 1e-3f);
    v = vis_take();
    CHECK(v.let_go == 0);
  }
  /* a reload the game flags: eased back to the game's own arm, then nothing written at all */
  reload_flag(true);
  int off = -1;
  for (int i = 0; i < 40; i++) {
    forget_calls();
    vis_draw(t += 16, note_drawn);
    CHECK(rig_is_games() && fabsf(drawn_m - last) < .03f);
    last = drawn_m;
    if (off < 0 && !rig_sets()) off = i;
  }
  CHECK(off >= 5 && off <= 30 && fabsf(drawn_m - entry_m) < 1e-4f);
  reload_flag(false);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f);
  /* a hold, a handgun: let go the same way */
  tfp_arm_drive_set_hold(true);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  forget_calls(), vis_draw(t += 16, note_drawn);
  CHECK(!rig_sets() && fabsf(drawn_m - entry_m) < 1e-4f);
  tfp_arm_drive_set_hold(false);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f);
  tfp_arm_drive_set_grip(true, true);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  forget_calls(), vis_draw(t += 16, note_drawn);
  CHECK(!rig_sets() && fabsf(drawn_m - entry_m) < 1e-4f);
  tfp_arm_drive_set_grip(true, false);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f);
  /* another camera: nothing proven, nothing written, the game's own at once */
  request(4);
  forget_calls(), vis_draw(t += 16, note_drawn);
  CHECK(!rig_sets() && rig_is_games() && fabsf(drawn_m - entry_m) < 1e-4f);
  request(6);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f);
  /* another gun (no fitted grip on it): eased back, then nothing written */
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  forget_calls(), vis_draw(t += 16, note_drawn);
  CHECK(!rig_sets() && rig_is_games());
  gun_is(GUN);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f);
  /* the grip option off: back at once */
  tfp_arm_drive_set_grip(false, false);
  forget_calls(), vis_draw(t += 16, note_drawn);
  CHECK(!rig_sets() && rig_is_games() && fabsf(drawn_m - entry_m) < 1e-4f);
  tfp_arm_drive_set_grip(true, false);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f);
  /* the game's IK target switched off (game_ik_off.txt): the reach alone still holds the hand */
  tfp_arm_drive_set_game_ik(false);
  for (int i = 0; i < 10; i++) vis_draw(t += 16, note_drawn);
  CHECK(drawn_m < 1e-3f && gik_is(&ik_game)); /* the gun's IK_left the game's own again */
  tfp_arm_drive_set_game_ik(true);
  /* the rig freed (its generation changed): never written again */
  { const uint8_t generation = 1; put(REGISTRY + 0x1000 + RIG, &generation, 1); }
  forget_calls();
  for (int i = 0; i < 10; i++) vis_draw(t += 16, note_drawn);
  CHECK(!rig_sets());
  { const uint8_t generation = 0; put(REGISTRY + 0x1000 + RIG, &generation, 1); }
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  printf("arm drive: visible hand: let go for a reload (back in %d frames), a hold, a handgun, another camera, another gun, the option off; a freed rig never written\n",
         off + 1);
}
/* The support hand's offset (src/support_hand.h) on the visible-hand reach with Animated arms off (round 81): the rig's left
 * hand reaches the fitted grip's node moved by the offset along the gun's own axes, where the game's IK target is aimed too;
 * zero: on the node itself again, as before the offset. A fixture of its own (the independent check of 2026-12-07 asked). */
static TfpGraftMatrix sh_reach_want;
static float sh_drawn_off_m, sh_drawn_deg;
static void note_drawn_offset(void) {
  TfpGraftMatrix h;
  CHECK(read_fake(&f, worlds_of(RIG) + 13 * 64, &h, 64));
  sh_drawn_off_m = grip_m(&h, &sh_reach_want), sh_drawn_deg = grip_degrees(&h, &sh_reach_want);
  drawn_m = vis_grip_m();
}
static void test_support_hand_reach_alone(void) {
  static const double moved[6] = {.02, .03, -.01, 0, 0, 0}, turned[6] = {.02, .03, -.01, 20, -10, 5};
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  tfp_arm_drive_set_grip_thumb(true);
  tfp_arm_drive_set_grip_pose(NULL);
  tfp_arm_drive_set_reach_style(TFP_REACH_POLE_FIXED, false, false);
  tfp_arm_drive_set_reach_shoulder(NULL);
  tfp_arm_drive_set_visible_hand(true);
  tfp_arm_drive_set_support_hand(NULL);
  TfpGraftMatrix grip, gun;
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, 64) && read_fake(&f, worlds_of(GUN), &gun, 64));
  uint64_t t = 1000;
  double shown[6] = {0, 0, 0, 0, 0, 0};
  /* as src/mod_view.c feeds it: the offset eased towards the one wanted each frame (tfp_sh_ease), then handed on */
#define SH_FRAME(want) (tfp_sh_ease(shown, (want), .016, false), tfp_arm_drive_set_support_hand(shown), vis_draw(t += 16, note_drawn_offset))
  sh_reach_want = grip;
  for (int i = 0; i < 80; i++) vis_draw(t += 16, note_drawn_offset);
  CHECK(drawn_m < 1e-3f && sh_drawn_off_m < 1e-3f && rig_is_games()); /* zero: on the grip's node, as before */
  const float zero_deg = sh_drawn_deg;
  (void)vis_take();
  /* moved: the drawn hand on the node plus 2 cm right, 3 forward, 1 down along the gun, turned as the node is */
  CHECK(tfp_sh_apply(&grip, &gun, moved, &sh_reach_want));
  const float apart = grip_m(&grip, &sh_reach_want);
  CHECK(fabsf(apart - (float)sqrt(.02 * .02 + .03 * .03 + .01 * .01)) < 1e-5f);
  float last = drawn_m;
  for (int i = 0; i < 80; i++) {
    SH_FRAME(moved);
    CHECK(fabsf(drawn_m - last) < .03f && rig_is_games()); /* a glide, never a jump; put back after every draw */
    last = drawn_m;
  }
  CHECK(sh_drawn_off_m < 1e-3f && fabsf(drawn_m - apart) < 1e-3f && fabsf(sh_drawn_deg - zero_deg) < .5f);
  TfpArmDriveGrip g;
  tfp_arm_drive_grip_take(&g);
  CHECK(g.ik_hand && !g.ik_hand_own);   /* the game's IK target took the same offset (onto the fitted grip) */
  { /* and the IK target agrees: the gun's IK_left on the node plus the offset, in the gun root's frame */
    const TfpGraftMatrix in_root = gik_target(), want_root = sh_expect(&in_root, moved);
    CHECK(gik_node_from(want_root.values + 12) < 1e-4f);
  }
  /* turned: about the hand's own place, the same turn the IK target takes */
  CHECK(tfp_sh_apply(&grip, &gun, turned, &sh_reach_want));
  for (int i = 0; i < 80; i++) SH_FRAME(turned);
  CHECK(sh_drawn_off_m < 1e-3f && fabsf(sh_drawn_deg - zero_deg) < .5f);
  /* back to zero: on the node again */
  static const double none[6] = {0, 0, 0, 0, 0, 0};
  sh_reach_want = grip;
  for (int i = 0; i < 80; i++) SH_FRAME(none);
#undef SH_FRAME
  CHECK(tfp_sh_zero6(shown));
  CHECK(drawn_m < 1e-3f && sh_drawn_off_m < 1e-3f && rig_is_games());
  (void)vis_take();
  tfp_arm_drive_set_visible_hand(false);
  tfp_arm_drive_set_game_ik_alone(false);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  printf("arm drive: support hand, Animated arms off: the visible-hand reach on the fitted grip's node moved %.3f m by the offset (and turned), "
         "where the IK target is; zero on the node itself\n", (double)apart);
}
/* The support hand's offset with no grip fitted, in a reload the game flags: the gun's own IK_left is let go back onto the
 * game's own record bit for bit (the hand is the game's), and taken to the offset again once the reload ends. */
static void test_support_hand_reload_no_grip(void) {
  static const float zero[3] = {0, 0, 0};
  static const double moved[6] = {.02, .03, -.01, 0, 0, 0};
  for (int alone = 0; alone < 2; alone++) {
    TfpGraftMatrix hand, socket;
    TfpArmDriveGrip g;
    fresh();
    grip_resources();
    grip_world(&rig_world[TFP_GRAFT_RIG_SOCKET], zero, NULL);
    gik_gun();
    const TfpGraftLocal game = gik_node();
    const TfpGraftMatrix own = tfp_graft_local_matrix(&game);
    tfp_arm_drive_set(!alone, true, 1);
    tfp_arm_drive_set_grip(true, false);
    tfp_arm_drive_set_game_ik(true);
    tfp_arm_drive_set_game_ik_alone(alone);
    tfp_arm_drive_set_support_hand(moved);
    uint64_t t = 1000;
    const TfpGraftMatrix want = sh_expect(&own, moved);
    const float d = gik_from(&game, want.values + 12);
    CHECK(gik_until_at(&t, want.values + 12, d, 60) >= 0 && tfp_arm_drive_held());
    tfp_arm_drive_grip_take(&g);
    CHECK(g.ik_hand_own == g.ik_frames && g.ik_frames);
    /* the reload: eased back onto the game's own record, bit for bit, and kept there while it lasts */
    reload_flag(true);
    const int back = gik_until_game(&t, &game, d, 60);
    CHECK(back >= 0 && gik_is(&game) && !tfp_arm_drive_held());
    tfp_arm_drive_grip_take(&g);   /* the frames easing back: the gun's own IK_left, never a fitted grip (there is none) */
    CHECK(g.ik_frames && !strstr(tfp_arm_drive_grip_ik_line(&g), "fitted grip") && strstr(tfp_arm_drive_grip_ik_line(&g), "no grip fitted"));
    forget_calls();
    for (int i = 0; i < 40; i++) grip_draw(t += 16, &hand, &socket);
    CHECK(gik_is(&game) && !tfp_arm_drive_held());
    for (unsigned c = 0; c < call_count; c++) CHECK(calls[c].update || calls[c].unit != GUN);  /* nothing of the gun written */
    tfp_arm_drive_grip_take(&g);
    CHECK(!g.ik_frames && g.ik_why == TFP_GIK_ACTION && strstr(tfp_arm_drive_grip_ik_line(&g), "stays on the gun's own IK_left"));
    /* the reload over: back to the offset, eased */
    reload_flag(false);
    CHECK(gik_until_at(&t, want.values + 12, d, 80) >= 0 && tfp_arm_drive_held());
    tfp_arm_drive_set_support_hand(NULL);
    CHECK(gik_until_game(&t, &game, d, 60) >= 0 && gik_is(&game));
    tfp_arm_drive_set(false, true, 1);
    tfp_arm_drive_set_game_ik_alone(false);
    CHECK(tfp_arm_drive_release() && gik_is(&game));
    printf("arm drive: support hand, no grip fitted, Animated arms %s: a reload lets the gun's own IK_left go back onto the game's record "
           "bit for bit in %d frames, nothing written while it lasts, and the offset taken again after\n", alone ? "off" : "on", back + 1);
  }
}
/* The probe's readings for each cause it is there to tell apart. */
/* ---- round 73: the gun's units kept together (the user: "the hand, grip, muzzle attachment, and optic float off the weapon
 * when moving") ---- */
/* Each unit's local records made from its worlds as they are (node 0 on its parent's `socket`, the others on node 0), so the
 * fake engine's evaluation gives back what is there. */
static void tree_records(uint32_t ref, uintptr_t parent_worlds, uint32_t socket, uint32_t nodes) {
  TfpGraftMatrix w0, p, wi;
  CHECK(read_fake(&f, worlds_of(ref), &w0, 64) && read_fake(&f, parent_worlds + socket * 64, &p, 64));
  TfpGraftLocal l = REST;
  TfpGraftMatrix rel = tfp_graft_relative(&w0, &p);
  tfp_graft_set_local(&l, &rel), put(locals_of(ref) + 0, &l, 64);
  for (uint32_t i = 1; i < nodes; i++) {
    uint32_t link;
    CHECK(read_fake(&f, links_of(ref) + i * 4, &link, 4));
    if ((link & 65535) != 1) n32(links_of(ref) + i * 4, (0u << 16) | 1);
    CHECK(read_fake(&f, worlds_of(ref) + i * 64, &wi, 64));
    TfpGraftLocal li = REST;
    rel = tfp_graft_relative(&wi, &w0);
    tfp_graft_set_local(&li, &rel);
    if (ref == GUN && i == 2) CHECK(read_fake(&f, locals_of(GUN) + 2 * 64, &li, 64)); /* the IK_left keeps the game's record */
    put(locals_of(ref) + i * 64, &li, 64);
  }
}
/* the game's frame as the fake has it: the gun's units evaluated (update_scene), then the rig moved by `step` with the arms on it
 * (the placement and motion after update_scene, the first-person rig's update), the gun's units left where they were */
static void tree_frame(const float *step) {
  evaluate_all(GUN), evaluate_all(FOREGRIP), evaluate_all(OPTIC);
  TfpGraftMatrix w[TFP_GRAFT_RIG_NODES];
  CHECK(read_fake(&f, worlds_of(RIG), w, sizeof w));
  for (unsigned i = 0; i < TFP_GRAFT_RIG_NODES; i++)
    for (unsigned j = 0; j < 3; j++) w[i].values[12 + j] += step[j];
  put(worlds_of(RIG), w, sizeof w);
  evaluate_all(RIG), evaluate_all(GLOVE);
}
/* how far the fitted grip's node and the optic's root are from where the gun's evaluated node 1 puts them; the rig's hand
 * (node 13) from the grip's node as it is then */
static float tree_gap(float *hand_m) {
  TfpGraftMatrix g1, w[2];
  TfpGraftLocal l[2];
  float most = 0;
  CHECK(read_fake(&f, worlds_of(GUN) + 64, &g1, 64));
  CHECK(read_fake(&f, locals_of(FOREGRIP), l, sizeof l) && read_fake(&f, worlds_of(FOREGRIP), w, sizeof w));
  const TfpGraftMatrix m0 = tfp_graft_local_matrix(&l[0]), e0 = tfp_graft_product(&m0, &g1);
  const TfpGraftMatrix m1 = tfp_graft_local_matrix(&l[1]), e1 = tfp_graft_product(&m1, &e0);
  most = fmaxf(grip_m(&w[0], &e0), grip_m(&w[1], &e1));
  TfpGraftMatrix o, hand;
  TfpGraftLocal ol;
  CHECK(read_fake(&f, locals_of(OPTIC), &ol, 64) && read_fake(&f, worlds_of(OPTIC), &o, 64));
  const TfpGraftMatrix om = tfp_graft_local_matrix(&ol), oe = tfp_graft_product(&om, &g1);
  most = fmaxf(most, grip_m(&o, &oe));
  CHECK(read_fake(&f, worlds_of(RIG) + 13 * 64, &hand, 64));
  *hand_m = grip_m(&hand, &e1);
  return most;
}
static float tree_gap_seen, tree_hand_seen;
static void note_tree(void) { tree_gap_seen = tree_gap(&tree_hand_seen); }
static void test_gun_kept_together(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4), tree_records(FOREGRIP, worlds_of(GUN), 1, 2), tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluates = 0;
  static const float still[3] = {0, 0, 0};
  tree_frame(still);
  float hand_m;
  CHECK(tree_gap(&hand_m) < 1e-5f); /* the records give back what is there */
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  tfp_arm_drive_set_visible_hand(true);
  uint64_t t = 1000;
  for (int i = 0; i < 80; i++) tree_frame(still), vis_draw(t += 16, note_tree);
  (void)vis_take();
  CHECK(tree_gap_seen < 1e-5f && tree_hand_seen < 1e-3f); /* standing still: on the grip, the gun whole */
  /* moving: the rig 1 cm a frame sideways (0.6 m/s at 60 frames a second). Up to round 72 (tree=off): the reach's update of
   * the rig brings the gun along and leaves its attachments a frame behind, and the hand on the grip where it was */
  float step[3];
  for (unsigned j = 0; j < 3; j++) step[j] = .01f * rig_world[TFP_GRAFT_RIG_SOCKET].values[j];
  tfp_arm_drive_set_tree_refresh(false);
  float worst_gap = 0, worst_hand = 0;
  for (int i = 0; i < 30; i++) {
    tree_frame(step), vis_draw(t += 16, note_tree);
    if (i >= 5) worst_gap = fmaxf(worst_gap, tree_gap_seen), worst_hand = fmaxf(worst_hand, tree_hand_seen);
  }
  TfpArmDriveVisible v = vis_take();
  printf("arm drive: round 73: tree=off, moving 1 cm a frame: the attachments %.4f m off the gun as drawn, the hand %.4f m off the grip\n",
         (double)worst_gap, (double)worst_hand);
  CHECK(worst_gap > .009f && worst_hand > .009f); /* the float, reproduced */
  CHECK(v.float_m[TFP_ARM_VIS_WRITTEN].most_m > .009f && !v.tree_frames);
  /* round 73: the gun's units brought up to date before the grip is read and after the rig's update: nothing floats, the hand
   * on the grip where the gun is, every frame */
  tfp_arm_drive_set_tree_refresh(true);
  worst_gap = worst_hand = 0;
  for (int i = 0; i < 30; i++) {
    tree_frame(step), vis_draw(t += 16, note_tree);
    if (i >= 2) worst_gap = fmaxf(worst_gap, tree_gap_seen), worst_hand = fmaxf(worst_hand, tree_hand_seen);
  }
  v = vis_take();
  printf("arm drive: round 73: moving 1 cm a frame: the attachments %.6f m off the gun as drawn, the hand %.6f m off the grip\n",
         (double)worst_gap, (double)worst_hand);
  CHECK(worst_gap < 1e-4f && worst_hand < 1e-3f);
  CHECK(v.float_m[TFP_ARM_VIS_ENTRY].most_m < 1e-4f && v.gun_m[TFP_ARM_VIS_ENTRY].most_m > .009f); /* the game's: the gun a frame behind the rig */
  CHECK(v.float_m[TFP_ARM_VIS_WRITTEN].most_m < 1e-4f && v.gun_m[TFP_ARM_VIS_WRITTEN].most_m < 1e-4f && v.float_deg[TFP_ARM_VIS_WRITTEN].most_m < .1f);
  CHECK(v.tree_frames == 30 && v.tree_updates >= 90 && v.float_parts == 3);
  const char *line = tfp_arm_drive_visible_float_line(&v);
  printf("arm drive: round 73: %s (%zu characters)\n", line, strlen(line));
  CHECK(line && strlen(line) < 640 && strstr(line, "the gun's 3 units from where their parents put them") && strstr(line, "brought up to date by this mod on 30 frames"));
  /* the reach off (visible_hand_on.txt gone: round 73's default): nothing of the gun's units is updated by this mod (the IK
   * target already on the grip writes nothing), the game's own evaluation stays as it is */
  tfp_arm_drive_set_visible_hand(false);
  for (int i = 0; i < 30; i++) tree_frame(still), vis_draw(t += 16, NULL);
  (void)vis_take();
  forget_calls();
  for (int i = 0; i < 10; i++) tree_frame(step), vis_draw(t += 16, NULL);
  v = vis_take();
  for (unsigned c = 0; c < call_count; c++) CHECK(calls[c].unit != GUN && calls[c].unit != FOREGRIP && calls[c].unit != OPTIC);
  CHECK(!v.tree_frames && v.float_m[TFP_ARM_VIS_DRAWN].most_m < 1e-4f);
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
}
static void test_visible_hand_probe(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, false);
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_game_ik_alone(true);
  tfp_arm_drive_set_visible_hand(true);
  uint64_t t = 1000;
  for (int i = 0; i < 60; i++) vis_draw(t += 16, NULL);
  (void)vis_take();
  /* the draw puts the game's hand back after this mod's writes (H1) */
  for (int i = 0; i < 10; i++) vis_draw(t += 16, repose_hand);
  TfpArmDriveVisible v = vis_take();
  CHECK(v.reposed == 10 && v.hand[TFP_ARM_VIS_WRITTEN].m < 1e-3f && v.hand[TFP_ARM_VIS_DRAWN].m > .1f);
  CHECK(strstr(tfp_arm_drive_visible_line(&v, 0), "reading: the draw moves the hand after this mod's writes"));
  /* the glove not evaluated from the rig: another copy */
  evaluates_glove = false;
  for (int i = 0; i < 10; i++) vis_draw(t += 16, NULL);
  v = vis_take();
  CHECK(!v.reposed && v.glove_off_m > .01f && strstr(tfp_arm_drive_visible_line(&v, 0), "reading: the glove's bone is not where the rig's hand is"));
  evaluates_glove = true;
  /* the game rewrites the gun's IK_left before the hook every frame */
  const TfpGraftLocal game = gik_game_record();
  for (int i = 0; i < 10; i++) { put(locals_of(GUN) + 2 * 64, &game, 64); vis_draw(t += 16, NULL); }
  v = vis_take();
  CHECK(v.ik_rewritten == 10 && !v.ik_kept && strstr(tfp_arm_drive_visible_line(&v, 1), "0 frames still this mod's record, 10 rewritten by the game"));
  /* no fitted grip: said so, one line */
  gun_is(GUN2);
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  for (int i = 0; i < 40; i++) vis_draw(t += 16, NULL);
  v = vis_take();
  CHECK(v.no_grip == v.frames && strstr(tfp_arm_drive_visible_line(&v, 0), "no fitted grip node on the gun in the hands") && !tfp_arm_drive_visible_line(&v, 1));
  { /* round 67b: the log says both lines only in a second with a fitted grip; without one, one line when that starts */
    bool told = false;
    const TfpArmDriveVisible empty = {0};
    CHECK(tfp_arm_drive_visible_parts(&v, &told) == 1 && told);
    CHECK(tfp_arm_drive_visible_parts(&v, &told) == 0 && told);
    CHECK(tfp_arm_drive_visible_parts(&empty, &told) == 0 && told); /* no draw measured: nothing, and nothing changes */
    CHECK(tfp_arm_drive_visible_parts(&v, &told) == 0 && told);
    gun_is(GUN);
    for (int i = 0; i < 10; i++) vis_draw(t += 16, NULL);
    const TfpArmDriveVisible with = vis_take();
    CHECK(tfp_arm_drive_visible_parts(&with, &told) == 2 && !told);
    CHECK(tfp_arm_drive_visible_parts(&with, &told) == 2 && !told);
    CHECK(tfp_arm_drive_visible_parts(&v, &told) == 1 && told);
  }
  gun_is(GUN);
  /* Animated arms on: the frames are the drive's, its reach measured the same way */
  tfp_arm_drive_set(true, true, 1);
  for (int i = 0; i < 10; i++) vis_draw(t += 16, NULL);
  v = vis_take();
  CHECK(v.drive_frames == 10 && v.frames == 10 && v.hand[TFP_ARM_VIS_ENTRY].n == 10 && v.hand[TFP_ARM_VIS_DRAWN].n == 10);
  CHECK(strstr(tfp_arm_drive_visible_line(&v, 0), "Animated arms on (the mod's copy of the body's arms, its reach on the grip) 10 of 10 frames"));
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  printf("arm drive: visible hand: the probe reads a re-pose inside the draw, a glove on another copy, an IK_left the game rewrites, no fitted grip, Animated arms on\n");
}
/* The ease and the pose (src/game_ik.h). */
static void test_game_ik_maths(void) {
  CHECK(tfp_gik_ease(0, true, 0, .25) == 0 && tfp_gik_ease(.5, false, -1, .25) == .5 && tfp_gik_ease(.5, true, .1, 0) == .5);
  CHECK(fabs(tfp_gik_ease(0, true, .125, .25) - .5) < 1e-12 && tfp_gik_ease(.9, true, 1, .25) == 1 && tfp_gik_ease(.1, false, 1, .25) == 0);
  CHECK(fabs(tfp_gik_ease(0, true, .125, .5) - .25) < 1e-12 && fabs(tfp_gik_ease(1, false, .2, .8) - .75) < 1e-12);
  CHECK(tfp_gik_share(0) == 0 && tfp_gik_share(1) == 1 && tfp_gik_share(.5) == .5 && tfp_gik_share(NAN) == 0 && tfp_gik_share(.25) == .15625);
  /* the slide's time: the smoothstep's peak (1.5 x distance / time) at TFP_GIK_PEAK_MPS, within 0.25 to 0.8 s */
  CHECK(tfp_gik_seconds(0) == TFP_GIK_EASE_S && tfp_gik_seconds(.05) == TFP_GIK_EASE_S && tfp_gik_seconds(NAN) == TFP_GIK_EASE_S && tfp_gik_seconds(-1) == TFP_GIK_EASE_S);
  CHECK(tfp_gik_seconds(1) == TFP_GIK_EASE_MOST_S && tfp_gik_seconds(INFINITY) == TFP_GIK_EASE_MOST_S);
  for (int mm = 75; mm <= 240; mm += 5) {
    const double metres = mm / 1000., s = tfp_gik_seconds(metres);
    CHECK(fabs(1.5 * metres / s - TFP_GIK_PEAK_MPS) < 1e-9 && s >= TFP_GIK_EASE_S && s <= TFP_GIK_EASE_MOST_S);
  }
  CHECK(TFP_GIK_PEAK_MPS <= .5 * .9); /* half the gate's GRIP_FAST_MPS (src/arm_drive.c) */
  double last = 0;
  for (int i = 1; i <= 100; i++) {
    const double s = tfp_gik_share(i / 100.);
    CHECK(s >= last && s - last <= 1.5 / 100 + 1e-12);
    last = s;
  }
  TfpGraftLocal game = REST, out;
  game.position[1] = .13f, game.preserved[3] = 5;
  TfpGraftMatrix target = ID;
  const float c = cosf(1.4f), s = sinf(1.4f); /* the grip's node turned some 80 degrees from the gun's own, as on the AR-23 */
  target.values[0] = c, target.values[1] = s, target.values[4] = -s, target.values[5] = c;
  target.values[12] = -.004f, target.values[13] = .23f, target.values[14] = -.075f;
  CHECK(tfp_gik_pose(&game, &target, 0, &out) && !memcmp(&out, &game, 64));
  CHECK(tfp_gik_pose(&game, &target, 1, &out) && out.position[1] == .23f && out.basis[0] == c && out.preserved[3] == 5);
  CHECK(tfp_gik_pose(&game, &target, .5, &out) && fabsf(out.position[1] - .18f) < 1e-6f && out.preserved[3] == 5);
  const TfpGraftMatrix m = tfp_graft_local_matrix(&out);
  CHECK(tfp_graft_rigid(&m) && fabsf(grip_degrees(&m, &ID) - 40.107f) < .01f);
  { /* a change of grip node: from the old aim (share 0) to the new (share 1), halfway between */
    TfpGraftMatrix aim;
    CHECK(tfp_gik_cross(&game, &target, 1, &aim) && !memcmp(&aim, &target, 64));
    CHECK(tfp_gik_cross(&game, &target, 0, &aim) && fabsf(aim.values[13] - .13f) < 1e-6f && grip_degrees(&aim, &ID) < .01f);
    CHECK(tfp_gik_cross(&game, &target, .5, &aim) && fabsf(aim.values[13] - .18f) < 1e-6f && tfp_graft_rigid(&aim));
  }
  /* the node where the game keeps it */
  TfpGraftMatrix parent = ID;
  parent.values[12] = 1;
  const TfpGraftMatrix w = tfp_gik_unmoved(&game, &parent);
  CHECK(w.values[12] == 1 && fabsf(w.values[13] - .13f) < 1e-7f);
  CHECK(!strcmp(tfp_gik_why_name(TFP_GIK_GUN_OWN), "the hand holds the gun's own node, where the game's IK already is") && !strcmp(tfp_gik_why_name(99), "?"));
}

/* Round 82 (src/private_arms.h): the private arms, a second unit of the rig's resource linked to nothing, posed so that its world
 * matrices are the rig's (through the engine's setter and World.update_unit on it alone), only records that differ; refused for
 * a unit that is not the rig's twin, in another world, dead, or parented; and the units the tick hides. */
static void test_private_arms(void) {
  fresh();
  make_unit(PRIVATE_ARMS, TFP_GRAFT_RIG_NODES, 0, 0);
  put(links_of(PRIVATE_ARMS), fl, sizeof fl), put(names_of(PRIVATE_ARMS), fn, sizeof fn);
  { const uint64_t resource = UINT64_C(0xd0cf4d493ca08bed); put(object_of(PRIVATE_ARMS) + 0x358, &resource, 8); }
  TfpArmPrivateStats st;
  tfp_arm_drive_private_frame(WORLD); /* none set: nothing */
  tfp_arm_drive_private_take(&st);
  CHECK(!call_count && !st.calls);
  tfp_arm_drive_set_private(PRIVATE_ARMS);
  tfp_arm_drive_private_frame(WORLD);
  tfp_arm_drive_private_take(&st);
  CHECK(st.calls == 1 && st.frames == 1 && st.native == 1 && st.followed && st.written > 50 && sets == st.written && updates == 1);
  for (unsigned i = 0; i < call_count; i++) CHECK(calls[i].unit == PRIVATE_ARMS); /* the rig and the gun are not touched */
  TfpGraftMatrix mine[TFP_GRAFT_RIG_NODES];
  CHECK(read_fake(&f, worlds_of(PRIVATE_ARMS), mine, sizeof mine));
  float degrees;
  const float m = tfp_private_arms_gap(mine, rig_world, TFP_GRAFT_RIG_NODES, &degrees);
  CHECK(m < 1e-5f && degrees < .005f && st.gap_m < 1e-5f && st.gap_degrees < .005f);
  /* the same rig again: no record set, the update still made (its skin message is the frame's) */
  forget_calls();
  tfp_arm_drive_private_frame(WORLD);
  tfp_arm_drive_private_take(&st);
  CHECK(st.frames == 1 && st.written == 0 && sets == 0 && updates == 1);
  /* the rig's hand moves (the reach, or the game): that node alone */
  TfpGraftMatrix hand = rig_world[13];
  hand.values[12] += .01f;
  put(worlds_of(RIG) + 13 * 64, &hand, 64);
  forget_calls();
  tfp_arm_drive_private_frame(WORLD);
  tfp_arm_drive_private_take(&st);
  CHECK(st.frames == 1 && sets >= 1 && calls[0].node == 13);
  CHECK(read_fake(&f, worlds_of(PRIVATE_ARMS) + 13 * 64, &mine[13], 64) && fabsf(mine[13].values[12] - hand.values[12]) < 1e-5f);
  put(worlds_of(RIG) + 13 * 64, &rig_world[13], 64);
  /* another camera: still posed, not counted as the native view */
  request(4);
  tfp_arm_drive_private_frame(WORLD);
  tfp_arm_drive_private_take(&st);
  CHECK(st.frames == 1 && st.native == 0);
  request(6);
  /* refusals: nothing written */
  forget_calls();
  p64(object_of(PRIVATE_ARMS) + 0x1d0, object_of(RIG)); /* parented */
  tfp_arm_drive_private_frame(WORLD);
  p64(object_of(PRIVATE_ARMS) + 0x1d0, 0);
  { const uint64_t other = 1; put(object_of(PRIVATE_ARMS) + 0x358, &other, 8); } /* not the rig's resource */
  tfp_arm_drive_private_frame(WORLD);
  { const uint64_t resource = UINT64_C(0xd0cf4d493ca08bed); put(object_of(PRIVATE_ARMS) + 0x358, &resource, 8); }
  p64(object_of(PRIVATE_ARMS) + 0x18, WORLD + 8); /* another world */
  tfp_arm_drive_private_frame(WORLD);
  p64(object_of(PRIVATE_ARMS) + 0x18, WORLD);
  p64(REGISTRY + 0x2000 + (uintptr_t)PRIVATE_ARMS * 8, 0); /* dead */
  tfp_arm_drive_private_frame(WORLD);
  tfp_arm_drive_private_take(&st);
  CHECK(!call_count && st.calls == 4 && st.frames == 0 && st.bind == 2 && st.other_world == 1 && st.dead == 1 && !st.followed);
  p64(REGISTRY + 0x2000 + (uintptr_t)PRIVATE_ARMS * 8, object_of(PRIVATE_ARMS));
  tfp_arm_drive_set_private(0);
  /* what the tick hides: the rig, and after a binding its sleeve and glove (not the body's sleeve, not one whose external array
   * is not the rig's) */
  uint32_t rig = 0, arms[8];
  unsigned kind = 0;
  CHECK(tfp_arm_drive_private_source(&rig, &kind, arms, 8) == 0 && rig == RIG && kind == 6);
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().binds == 1);
  CHECK(tfp_arm_drive_private_source(&rig, &kind, arms, 8) == 2 && rig == RIG && arms[0] == SLEEVE && arms[1] == GLOVE);
  CHECK(tfp_arm_drive_private_source(&rig, &kind, arms, 1) == 1);
}

/* Round 78: the shake trace (tfp_arm_drive_shake_take). Off (the default): driven frames leave nothing and change nothing.
 * On: one sample per driven frame, read-only (the same joints written as with it off), with the weight and fire flag the
 * tick gave, the drawn socket in the rig's eye's frame equal to the socket the drive wrote, and the game's own socket. */
static void kick_stub(float out[3]) { out[0] = 1, out[1] = 2, out[2] = 3; }
static void test_shake_trace(void) {
  TfpArmShake got[8];
  TfpGraftLocal off[TFP_GRAFT_RIG_NODES], on[TFP_GRAFT_RIG_NODES];
  fresh();
  tfp_arm_drive_set(true, false, 1);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 1);
  CHECK(tfp_arm_drive_shake_take(got, 8) == 0);
  rig_locals(off);
  fresh();
  tfp_arm_drive_set_shake_trace(true, kick_stub);
  tfp_arm_drive_set_fire(true);
  tfp_arm_drive_set(true, false, .5f);
  CHECK(!tfp_arm_drive_render(WORLD, true) && stats().frames == 1);
  CHECK(tfp_arm_drive_shake_take(got, 8) == 1 && tfp_arm_drive_shake_take(got + 1, 7) == 0);
  CHECK(got[0].fire && got[0].weight == .5f && got[0].frame >= 1 && got[0].eye_turn == 0 && got[0].kick[0] == 1 && got[0].kick[2] == 3);
  const TfpGraftMatrix socket_in_torso = tfp_graft_relative(&body_now[84], &body_now[28]);
  CHECK(got[0].has_torso);
  for (unsigned i = 0; i < 3; ++i) CHECK(fabsf(got[0].torso[i] - socket_in_torso.values[12 + i]) < 1e-4f);
  { /* the drawn socket: the socket local the drive wrote, through the rig's root, in the eye's frame */
    TfpGraftLocal now[TFP_GRAFT_RIG_NODES];
    rig_locals(now);
    const TfpGraftMatrix local = tfp_graft_local_matrix(&now[TFP_GRAFT_RIG_SOCKET]), own_local = tfp_graft_local_matrix(&game_locals[TFP_GRAFT_RIG_SOCKET]);
    const TfpGraftMatrix world = tfp_graft_product(&local, &rig_world[TFP_GRAFT_RIG_ROOT]), own_world = tfp_graft_product(&own_local, &rig_world[TFP_GRAFT_RIG_ROOT]);
    const TfpGraftMatrix eye = tfp_graft_relative(&world, &rig_world[TFP_GRAFT_RIG_EYE]), own = tfp_graft_relative(&own_world, &rig_world[TFP_GRAFT_RIG_EYE]);
    for (unsigned i = 0; i < 3; ++i) CHECK(fabsf(got[0].drawn[i] - eye.values[12 + i]) < 1e-4f && fabsf(got[0].own[i] - own.values[12 + i]) < 1e-4f);
  }
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_fire(false);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(tfp_arm_drive_shake_take(got, 8) == 1 && !got[0].fire && got[0].weight == 1);
  rig_locals(on);
  CHECK(!memcmp(on, off, sizeof on)); /* read-only: the joints are those of the frame without the trace */
  tfp_arm_drive_set_shake_trace(false, NULL);
  CHECK(!tfp_arm_drive_render(WORLD, true) && tfp_arm_drive_shake_take(got, 8) == 0);
}

static void test_hand_trace(void) {
  for (unsigned animated = 0; animated < 2; ++animated) {
    fresh();
    n32(names_of(GUN) + 3 * 4, UINT32_C(0x789b7d63)); /* ejector */
    if (!animated) n32(names_of(GUN) + 2 * 4, UINT32_C(0x789b7d63));
    n32(links_of(GUN) + 3 * 4, 1);
    TfpGraftLocal ejector = REST;
    ejector.position[0] = .043f;
    put(locals_of(GUN) + 3 * 64, &ejector, sizeof ejector);
    evaluate_all(CAMERA);
    evaluate_all(GUN);
    tfp_arm_drive_set_grip(true, false);
    tfp_arm_drive_set_game_ik_alone(!animated);
    tfp_arm_drive_set(animated, true, .75f);

    unsigned without_trace;
    for (unsigned traced = 0; traced < 2; ++traced) {
      forget_calls();
      tfp_arm_drive_set_hand_trace(traced);
      TfpGraftMatrix entry_ejector, written_ejector;
      CHECK(read_fake(&f, worlds_of(GUN) + 3 * 64, &entry_ejector, sizeof entry_ejector));
      const bool put_back = tfp_arm_drive_render(WORLD, true);
      CHECK(read_fake(&f, worlds_of(GUN) + 3 * 64, &written_ejector, sizeof written_ejector));
      if (!traced) without_trace = call_count;
      else CHECK(call_count == without_trace);
      if (put_back) tfp_arm_drive_after_render();

      TfpArmHands rows[4];
      const unsigned count = tfp_arm_drive_hand_take(rows, 4);
      CHECK(count == (traced ? 2 : 0));
      if (!traced) continue;
      CHECK(!rows[0].written && rows[1].written && rows[0].frame == rows[1].frame && rows[0].weapon == GUN);
      CHECK(rows[0].animated == (bool)animated && rows[0].weight == (animated ? .75f : 0));
      TfpArmEjector casing;
      CHECK(tfp_arm_drive_ejector_take(&casing, 1) == animated);
      if (animated) {
        CHECK(casing.animated && casing.weapon == GUN);
        CHECK(!memcmp(casing.entry, entry_ejector.values + 12, sizeof casing.entry));
        CHECK(!memcmp(casing.written, written_ejector.values + 12, sizeof casing.written));
      }
      TfpGraftMatrix receiver, camera;
      CHECK(read_fake(&f, worlds_of(GUN), &receiver, 64) && read_fake(&f, worlds_of(CAMERA), &camera, 64));
      const TfpGraftMatrix in_view = tfp_graft_relative(&receiver, &camera);
      const TfpGraftMatrix left = tfp_graft_relative(&rig_world[13], &receiver);
      const TfpGraftMatrix right = tfp_graft_relative(&rig_world[34], &receiver);
      for (unsigned axis = 0; axis < 3; ++axis) {
        CHECK(fabsf(rows[0].receiver[axis] - in_view.values[12 + axis]) < 1e-4f);
        CHECK(fabsf(rows[0].left_wrist[axis] - left.values[12 + axis]) < 1e-4f);
        CHECK(fabsf(rows[0].right_wrist[axis] - right.values[12 + axis]) < 1e-4f);
      }
      request(4);
      CHECK(!tfp_arm_drive_render(WORLD, true) && tfp_arm_drive_hand_take(rows, 4) == 0);
    }
  }
  fresh();
  n32(names_of(GUN) + 3 * 4, UINT32_C(0x789b7d63));
  tfp_arm_drive_set(false, true, 0);
  tfp_arm_drive_set_grip(false, false);
  tfp_arm_drive_set_hand_trace(true);
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true) && call_count == 0);
  TfpArmEjector casing;
  CHECK(tfp_arm_drive_ejector_take(&casing, 1) == 1 && !casing.animated && casing.weapon == GUN);
  CHECK(!memcmp(casing.entry, casing.written, sizeof casing.entry));
  CHECK(!tfp_arm_drive_render(WORLD + 0x1000, true) && tfp_arm_drive_ejector_take(&casing, 1) == 0);
  tfp_arm_drive_set_hand_trace(false);
}

static void __attribute__((ms_abi)) carry_unexpected_append(TfpCarryNativeQueue *q, const TfpCarryCopyGraph *g,
                                                          const int32_t *indices, uint32_t count) {
  (void)q;
  (void)g;
  (void)indices;
  (void)count;
  CHECK(false); /* each graph has a complete native fixture message */
}

static TfpSkinMessage carry_test_message(TfpCarryNativeQueue *queue, uint8_t packet_bytes[4096],
                                         uint32_t unit, uint32_t nodes) {
  TfpSkinMessage skin;
  n32(object_of(unit) + 0x64, unit);
  memset(packet_bytes, 0, 4096);
  const uint16_t payload_at = 0x20;
  const uint32_t index_at = 0x18, data_at = (index_at + 2*nodes + 15) & ~15u;
  const uint32_t bytes = payload_at + data_at + TFP_SKIN_MATRIX * nodes, type = TFP_SKIN_TYPE;
  uint8_t *p = packet_bytes + payload_at;
  memcpy(packet_bytes + 8, &bytes, 4), memcpy(packet_bytes + 0xe, &payload_at, 2);
  memcpy(p, &type, 4), memcpy(p + 4, &unit, 4), memcpy(p + 8, &nodes, 4);
  memcpy(p + 0xc, &data_at, 4), memcpy(p + 0x10, &index_at, 4);
  for (uint16_t n = 0; n < nodes; ++n) {
    TfpGraftMatrix matrix = vault_world(unit, n);
    memcpy(p + index_at + 2*n, &n, 2);
    tfp_skin_pack_world(p + data_at + n*TFP_SKIN_MATRIX, (const uint8_t *)&matrix);
  }
  TfpCarryQueueLink *packet = (TfpCarryQueueLink *)(void *)packet_bytes;
  queue->tail->next = packet;
  queue->tail = packet;
  CHECK(tfp_skin_message(packet_bytes, &skin));
  return skin;
}

static void test_carry_pool_trial(void) {
  fresh();
  tfp_arm_drive_reset_carry();
  make_unit(GUN2, 16, object_of(RIG), (TFP_GRAFT_RIG_SOCKET << 16) | 2u);
  make_unit(LOOSE_GRIP, 13, object_of(BODY), (1u << 16) | 2u);
  p64(object_of(LOOSE_GRIP) + 0x78, worlds_of(GUN2));
  p64(object_of(BODY) + 0x1d8, object_of(LOOSE_GRIP));
  TfpCarryNativeQueue queues[16] = {0};
  TfpCarryNativePool pool = {.generation = 8, .queues = 2, .capacity = 16, .chunks = {queues}};
  const TfpCarryNativeScene scene = {.pool = &pool};
  p64(memory.game + 0x346bfa0, WORLD);
  p64(WORLD + TFP_SKIN_WORLD_SCENE, (uintptr_t)&scene);
  TfpCarryNativeQueue *lists[] = {&pool.first, &pool.last, &queues[0], &queues[1]};
  for (unsigned i = 0; i < 4; ++i) {
    lists[i]->allocator = &pool;
    lists[i]->reader = lists[i]->tail = &lists[i]->first;
    lists[i]->kind = i >= 2 ? 3 : 0;
  }
  enum { GRAPHS = 8 };
  const uint32_t units[GRAPHS] = {RIG, GUN, OPTIC, SLEEVE, GLOVE, BODY_SLEEVE, GUN2, LOOSE_GRIP};
  const uint32_t nodes[GRAPHS] = {TFP_GRAFT_RIG_NODES, 4, 2, 8, 8, 8, 16, 13};
  TfpSkinMessage skins[GRAPHS];
  static _Alignas(16) uint8_t packets[GRAPHS][4096];
  for (unsigned i = 0; i < GRAPHS; ++i) {
    skins[i] = carry_test_message(&queues[i == 0 ? 0 : 1], packets[i], units[i], nodes[i]);
  }
  CHECK(tfp_arm_drive_carry_pool(WORLD, 100, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  const uintptr_t secondary_world = WORLD + 0x400000;
  CHECK(tfp_arm_drive_carry_pool(secondary_world, 101, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  const unsigned origin = fl[TFP_GRAFT_RIG_ROOT] >> 16;
  TfpGraftMatrix raw = vault_world(RIG, origin), pitch;
  const float q[4] = {sinf(.015f), 0, 0, cosf(.015f)};
  tfp_graft_axes(q, &pitch);
  pitch = tfp_graft_product(&pitch, &raw);
  put(worlds_of(RIG) + origin * 64, &pitch, sizeof pitch);
  uint8_t original_eye[TFP_SKIN_MATRIX], original_rifle[TFP_SKIN_MATRIX];
  memcpy(original_eye, skins[0].matrices + TFP_GRAFT_RIG_EYE * TFP_SKIN_MATRIX, sizeof original_eye);
  memcpy(original_rifle, skins[1].matrices, sizeof original_rifle);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 133, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(!memcmp(original_eye, skins[0].matrices + TFP_GRAFT_RIG_EYE * TFP_SKIN_MATRIX, sizeof original_eye));
  CHECK(memcmp(original_rifle, skins[1].matrices, sizeof original_rifle));
  CHECK(tfp_arm_drive_carry_pool(secondary_world, 134, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 265, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(!memcmp(original_eye, skins[0].matrices + TFP_GRAFT_RIG_EYE * TFP_SKIN_MATRIX, sizeof original_eye));
  CHECK(!memcmp(original_rifle, skins[1].matrices, sizeof original_rifle));
  CHECK(tfp_arm_drive_carry_pool(WORLD, 298, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);

  /* The preparation can solve a wrist and appearance pieces in
   * render-only palettes while the units still hold the native pose. */
  static TfpArmSkinFrame skin;
  memset(&skin, 0, sizeof skin);
  skin.rig_worlds = worlds_of(RIG);
  skin.binding = tfp_plant_skin_binding(RIG, GUN);
  skin.body = BODY;
  const TfpGraftMatrix grip = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, .12f, .08f, .05f, 1}};
  const unsigned wrist = 13;
  skin.mesh[0].worlds = worlds_of(RIG);
  skin.mesh[0].pose.nodes = TFP_GRAFT_RIG_NODES;
  skin.mesh[0].pose.mask[wrist] = 1;
  skin.mesh[0].pose.rel[wrist] = grip;
  skin.mesh[1].worlds = worlds_of(GLOVE);
  skin.mesh[1].pose.nodes = 8;
  skin.mesh[1].pose.mask[0] = 1;
  skin.mesh[1].pose.rel[0] = grip;
  skin.mesh[2].worlds = worlds_of(BODY_SLEEVE);
  skin.mesh[2].body_piece = BODY_SLEEVE;
  skin.mesh[2].body_links = links_of(BODY_SLEEVE);
  skin.mesh[2].body_node_count = skin.mesh[2].pose.nodes = 8;
  skin.mesh[2].pose.mask[0] = 1;
  skin.mesh[2].pose.rel[0] = grip;
  uint8_t original_body_node[TFP_SKIN_MATRIX];
  memcpy(original_body_node, skins[5].matrices + TFP_SKIN_MATRIX, sizeof original_body_node);
  const TfpGraftMatrix native_wrist = vault_world(RIG, wrist);
  put(worlds_of(RIG) + origin * 64, &raw, sizeof raw);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 331, carry_unexpected_append, &skin) == TFP_CARRY_TRIAL_APPLIED);
  const uint8_t *shown_wrist = skins[0].matrices + wrist * TFP_SKIN_MATRIX;
  CHECK(!memcmp(shown_wrist, skins[4].matrices, TFP_SKIN_MATRIX));
  CHECK(!memcmp(shown_wrist, skins[5].matrices, TFP_SKIN_MATRIX));
  CHECK(!memcmp(original_body_node, skins[5].matrices + TFP_SKIN_MATRIX, TFP_SKIN_MATRIX));
  CHECK(!memcmp(original_eye, skins[0].matrices + TFP_GRAFT_RIG_EYE * TFP_SKIN_MATRIX, TFP_SKIN_MATRIX));
  uint8_t shown[TFP_SKIN_MATRIX];
  memcpy(shown, shown_wrist, sizeof shown);
  skin.binding = tfp_plant_skin_binding(RIG, GUN + 1);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 364, carry_unexpected_append, &skin) == TFP_CARRY_TRIAL_REFUSED);
  skin.binding = tfp_plant_skin_binding(RIG, GUN);
  skin.mesh[0].pose.mask[TFP_GRAFT_RIG_EYE] = 1;
  CHECK(tfp_arm_drive_carry_pool(WORLD, 364, carry_unexpected_append, &skin) == TFP_CARRY_TRIAL_REFUSED);
  CHECK(!memcmp(shown, shown_wrist, sizeof shown));
  CHECK(!memcmp(shown, skins[4].matrices, sizeof shown));
  CHECK(!memcmp(shown, skins[5].matrices, sizeof shown));
  CHECK(!memcmp(original_eye, skins[0].matrices + TFP_GRAFT_RIG_EYE * TFP_SKIN_MATRIX, TFP_SKIN_MATRIX));
  const TfpGraftMatrix current_wrist = vault_world(RIG, wrist);
  CHECK(!memcmp(&native_wrist, &current_wrist, sizeof native_wrist));

  /* Crouch, slide, prone, and dive can arrive before the motion tick.
   * They must not seed a standing anchor in either arm mode. */
  static const uint8_t postures[][3] = {{0x20, 0, 0}, {0x20, 2, 0}, {0x40, 0, 0}, {0x40, 0, 0x20}};
  for (unsigned mode = 0; mode < 2; ++mode) {
    tfp_arm_drive_set(mode != 0, true, 1);
    tfp_arm_drive_set_planted(false, TFP_ARM_REST_STAND, false); /* the previous tick */
    for (unsigned i = 0; i < sizeof postures / sizeof *postures; ++i) {
      tfp_arm_drive_reset_carry();
      put(AVATAR + FP_AVATAR_FLAGS + 9, postures[i], 2);
      put(AVATAR + FP_AVATAR_FLAGS + 12, &postures[i][2], 1);
      put(worlds_of(RIG) + origin * 64, &raw, sizeof raw);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 400, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
      put(worlds_of(RIG) + origin * 64, &pitch, sizeof pitch);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 433, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    }
  }
  put(AVATAR + FP_AVATAR_FLAGS + 9, (uint8_t[]){0, 0}, 2);
  put(AVATAR + FP_AVATAR_FLAGS + 12, (uint8_t[]){0}, 1);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 466, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  put(worlds_of(RIG) + origin * 64, &raw, sizeof raw);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 499, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  uint8_t before_vault[TFP_SKIN_MATRIX];
  memcpy(before_vault, skins[1].matrices, sizeof before_vault);
  uintptr_t controls;
  CHECK(read_fake(&f, memory.game + FP_CONTROLLER, &controls, sizeof controls));
  n32(controls, 0x20);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 532, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(!memcmp(before_vault, skins[1].matrices, sizeof before_vault));
  for (unsigned now = 565; now <= 697; now += 33)
    CHECK(tfp_arm_drive_carry_pool(WORLD, now, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 699, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(!memcmp(original_rifle, skins[1].matrices, sizeof original_rifle));
  CHECK(tfp_arm_drive_carry_pool(WORLD, 732, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  n32(controls, 0);

  /* A different receiver owns a grip which the game's unit tree
   * parents to the body. Its external matrices still follow the gun. */
  const uint8_t *second_gun = skins[6].matrices, *second_grip = skins[7].matrices;
  uint8_t second_native[TFP_SKIN_MATRIX], grip_native[TFP_SKIN_MATRIX];
  memcpy(second_native, second_gun, sizeof second_native);
  memcpy(grip_native, second_grip, sizeof grip_native);
  gun_is(GUN2);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 765, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  put(worlds_of(RIG) + origin * 64, &pitch, sizeof pitch);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 798, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(memcmp(second_native, second_gun, sizeof second_native));
  CHECK(memcmp(grip_native, second_grip, sizeof grip_native));
  CHECK(!memcmp(second_gun, second_grip, TFP_SKIN_MATRIX));
  CHECK(!memcmp(original_rifle, skins[1].matrices, sizeof original_rifle));
  CHECK(!call_count && !sets && !updates); /* only the outgoing render messages changed */

  tfp_arm_drive_set(true, true, 0);
  tfp_arm_drive_set_plant_melee(true);
  tfp_arm_drive_set_rest(812, TFP_ARM_REST_STAND, 0);
  if (tfp_arm_drive_render(WORLD, true)) tfp_arm_drive_after_render();
  CHECK(tfp_arm_drive_native_melee(101, 830));
  forget_calls();
  tfp_arm_drive_reset_carry();
  CHECK(tfp_arm_drive_carry_pool(WORLD, 831, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  put(worlds_of(RIG) + origin * 64, &raw, sizeof raw);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 864, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 1331, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  put(worlds_of(RIG) + origin * 64, &pitch, sizeof pitch);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 1364, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
  CHECK(!call_count && !sets && !updates);
  tfp_arm_drive_set_plant_melee(false);
  tfp_arm_drive_reset_carry();
}

static void test_casing_alignment(void) {
  fresh();
  TfpSnapshot view;
  CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &view, NULL, 0) && view.safe && view.weapon_unit == GUN);
  const uintptr_t renderer = 0x900200000ULL, manager = 0x900210000ULL, buckets = 0x900220000ULL;
  const uintptr_t descriptors = 0x900230000ULL, descriptor = 0x900240000ULL, rows = 0x900250000ULL;
  const uint32_t particle = 11313;
  p64(memory.game + 0x346bfa0, WORLD), p64(WORLD + 0x170040, renderer);
  p64(memory.game + 0x33266d8, manager);
  p64(manager + 0x50, buckets), n32(manager + 0x58, 1), n32(manager + 0x5c, UINT32_MAX), n32(manager + 0x60, 1);
  n32(buckets, view.weapon), n32(buckets + 4, 0);
  n32(manager + 0x38, 1), p64(manager + 0x68, descriptors), p64(descriptors, descriptor), p64(manager + 0x78, rows);
  const uint64_t br14 = UINT64_C(0x5fecab819f96a3e8), ar23 = UINT64_C(0x968211c0033dce64);
  p64(object_of(GUN) + 0x358, br14);
  p64(descriptor, br14), n32(descriptor + 8, view.weapon);
  n32(rows + 0x90, particle), n32(names_of(GUN) + 3 * 4, UINT32_C(0x789b7d63));

  const uintptr_t queue = WORLD + 0x170048, pose = queue + 8;
  const uintptr_t next = queue + 96, counter = queue + 96 * 8192;
  n32(counter, 2), n32(next, particle), n32(next + 4, UINT32_C(0xb232fef2)), p64(next + 88, 4);

  TfpGraftMatrix queued = ID, socket = ID, aligned;
  queued.values[0] = 0;
  queued.values[1] = 1;
  queued.values[4] = -1;
  queued.values[5] = 0;
  queued.values[12] = .08444f;
  queued.values[13] = 25.92534f;
  queued.values[14] = 521.66119f;
  socket.values[12] = .21871f;
  socket.values[13] = 25.92627f;
  socket.values[14] = 521.63647f;
  put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
  n32(rows + 0x90, 0);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  n32(rows + 0x90, particle);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle)); /* the pool can fill after the tick */
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle + 1));
  CHECK(!tfp_arm_drive_casing_candidate(renderer + 1, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);
  CHECK(!memcmp(queued.values, aligned.values, 12 * sizeof(float)));
  CHECK(!memcmp(socket.values + 12, aligned.values + 12, 3 * sizeof(float)));
  CHECK(tfp_arm_drive_align_casing(renderer, particle + 1, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  CHECK(tfp_arm_drive_align_casing(renderer + 1, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  const TfpGraftMatrix prior_alignment = aligned;
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &socket, &aligned) == TFP_CASING_ALIGNED);
  CHECK(memcmp(&prior_alignment, &aligned, sizeof aligned) == 0);
  TfpGraftMatrix nearby = socket;
  nearby.values[12] += .001f;
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &nearby, &aligned) == TFP_CASING_CORRECTED);
  CHECK(!memcmp(socket.values + 12, aligned.values + 12, 3 * sizeof(float)));
  nearby.values[12] = socket.values[12] + .0001f;
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &nearby, &aligned) == TFP_CASING_ALIGNED);
  /* The same owned receiver is on the local body before its rig pose is applied. */
  p64(object_of(GUN) + 0x1d0, object_of(BODY));
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);
  p64(object_of(GUN) + 0x1d0, object_of(GUN2));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  p64(object_of(GUN) + 0x1d0, object_of(RIG));
  tfp_arm_drive_watch_casing(true);
  const uintptr_t replacement_rows = 0x900260000ULL;
  p64(manager + 0x78, replacement_rows);
  n32(replacement_rows + 0x90, particle + 1);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle + 1));
  p64(manager + 0x78, rows);
  tfp_arm_drive_watch_casing(true);
  n32(counter, 1);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  n32(counter, 8193);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  n32(counter, 2);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose - 8, &queued, &aligned) == TFP_CASING_REFUSED);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose + 1, &queued, &aligned) == TFP_CASING_REFUSED);
  p64(next + 88, 5);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  p64(next + 88, 4), n32(next + 4, 0);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  n32(next + 4, UINT32_C(0xb232fef2)), n32(next, particle + 1);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  n32(next, particle);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);

  /* A burst may reuse the casing particle at a later queue index. Each
   * move must be checked against its own following emit. */
  const uintptr_t second_move = queue + 2 * 96, second_emit = second_move + 96;
  n32(counter, 4);
  n32(second_emit, particle), n32(second_emit + 4, UINT32_C(0xb232fef2)), p64(second_emit + 88, 4);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, second_move + 8, &queued, &aligned) == TFP_CASING_CORRECTED);
  p64(next + 88, 5);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, second_move + 8, &queued, &aligned) == TFP_CASING_CORRECTED);
  n32(counter, 2);
  p64(next + 88, 4);

  /* A watched particle is only a hint. Pose changes between the tick and
   * the drain must be checked again before any correction. */
  const uintptr_t flags = AVATAR + FP_AVATAR_FLAGS;
  const struct { uintptr_t offset; uint8_t bits; } blocked_poses[] = {{6, 1}, {15, 2}};
  for (unsigned i = 0; i < sizeof blocked_poses / sizeof *blocked_poses; ++i) {
    put(flags + blocked_poses[i].offset, &blocked_poses[i].bits, 1);
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
    put(flags + blocked_poses[i].offset, (uint8_t[]){0}, 1);
  }
  n32(CTX + 0x208, view.weapon + 1);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  request(6);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);

  n32(descriptor + 8, view.weapon + 1);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  n32(descriptor + 8, view.weapon);
  const float original_x = queued.values[12];
  queued.values[12] -= 1.f;
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  queued.values[12] = original_x;
  p64(descriptor, ar23);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  p64(object_of(GUN) + 0x358, ar23);
  n32(object_of(GUN) + 0x70, 5);
  const uintptr_t liberator_socket = names_of(GUN) + 4 * 4;
  n32(liberator_socket, UINT32_C(0xdc0a2993));
  TfpGraftMatrix other_socket = socket;
  other_socket.values[13] += .020f;
  put(worlds_of(GUN) + 4 * 64, &other_socket, sizeof other_socket);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);
  CHECK(!memcmp(other_socket.values + 12, aligned.values + 12, 3 * sizeof(float)));

  /* Replay the largest observed fitted Liberator miss in each pair of arm settings.
   * Fitted-grip assistance does not gate the late casing correction. */
  const struct {
    bool animated, first_person_arms;
    float queued_position[3], socket_position[3];
  } liberator_strafe[] = {
    {false, false, {.76672f, 25.59444f, 521.45245f}, {.63394f, 25.60349f, 521.43518f}},
    {true,  false, {.83950f, 25.55814f, 521.45386f}, {.70617f, 25.56578f, 521.43573f}},
    {false, true, {1.43905f, 24.09196f, 521.46497f}, {1.30666f, 24.08863f, 521.44897f}},
    {true,  true, {1.37160f, 24.07495f, 521.44629f}, {1.42899f, 24.07578f, 521.44897f}},
  };
  const TfpGraftMatrix prior_queue = queued;
  for (unsigned i = 0; i < sizeof liberator_strafe / sizeof *liberator_strafe; ++i) {
    tfp_arm_drive_set(liberator_strafe[i].animated, true, 1);
    tfp_arm_drive_set_grip(liberator_strafe[i].first_person_arms, false);
    memcpy(queued.values + 12, liberator_strafe[i].queued_position, sizeof liberator_strafe[i].queued_position);
    memcpy(other_socket.values + 12, liberator_strafe[i].socket_position, sizeof liberator_strafe[i].socket_position);
    put(worlds_of(GUN) + 4 * 64, &other_socket, sizeof other_socket);
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);
    TfpGraftMatrix expected = queued;
    memcpy(expected.values + 12, other_socket.values + 12, sizeof liberator_strafe[i].socket_position);
    CHECK(!memcmp(&expected, &aligned, sizeof aligned));
  }
  queued = prior_queue;

  /* The fitted Liberator displaced an ADS casing by 66.94 mm on RC4.
   * The update and renderer must agree that this is full first-person aim. */
  const float ads_emitter[3] = {.92589f, 23.80550f, 521.60382f};
  const float ads_socket[3] = {.85897f, 23.80735f, 521.60388f};
  memcpy(queued.values + 12, ads_emitter, sizeof ads_emitter);
  memcpy(other_socket.values + 12, ads_socket, sizeof ads_socket);
  put(worlds_of(GUN) + 4 * 64, &other_socket, sizeof other_socket);
  put(flags + 6, (uint8_t[]){1}, 1);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);
  CHECK(!memcmp(aligned.values + 12, ads_socket, sizeof ads_socket));
  CHECK(!memcmp(aligned.values, queued.values, 12 * sizeof(float)));

  /* The fitted AR-23 can first report shoulder aim at the watch itself.
   * The old port still identifies this receiver through this one refresh. */
  uintptr_t controls;
  CHECK(read_fake(&f, memory.game + FP_CONTROLLER, &controls, sizeof controls));
  put(controls + 4, (uint8_t[]){1}, 1);
  tfp_arm_drive_watch_casing(true);
  put(controls + 4, (uint8_t[]){0}, 1);
  put(flags + 10, (uint8_t[]){4}, 1), put(flags + 15, (uint8_t[]){32}, 1);
  put(worlds_of(GUN) + 4 * 64, &queued, sizeof queued);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  const uintptr_t exit_events = 0x9002a0000ULL;
  n32(renderer + 0x2e8, 0), n32(renderer + 0x2ec, 1), p64(renderer + 0x2f0, exit_events);
  tfp_arm_drive_note_scene_casing(renderer, particle, pose, &queued);
  CHECK(tfp_arm_drive_scene_casing_pending(renderer));
  block(exit_events, 52), n32(exit_events, particle), n32(exit_events + 4, UINT32_C(0xb232fef2));
  put(exit_events + 8, queued.values + 12, 12), put(exit_events + 48, (uint8_t[]){1}, 1);
  n32(renderer + 0x2e8, 1);
  put(worlds_of(GUN) + 4 * 64, &other_socket, sizeof other_socket);
  uintptr_t exit_position;
  TfpEjectionKind exit_kind;
  const char *exit_reason;
  float exit_port[3];
  CHECK(tfp_arm_drive_take_scene_casing(renderer, &exit_position, exit_port, &exit_kind, &exit_reason) == TFP_CASING_CORRECTED);
  CHECK(exit_position == exit_events + 8 && !memcmp(exit_port, ads_socket, sizeof exit_port));
  /* RC34 emitted all twelve sustained shoulder strafe shots at the prior
   * port. Start the watch in shoulder aim without a preceding scope. */
  tfp_arm_drive_watch_casing(false);
  put(worlds_of(GUN) + 4 * 64, &queued, sizeof queued);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  n32(renderer + 0x2e8, 0);
  tfp_arm_drive_note_scene_casing(renderer, particle, pose, &queued);
  CHECK(tfp_arm_drive_scene_casing_pending(renderer));
  put(exit_events + 8, queued.values + 12, 12);
  n32(renderer + 0x2e8, 1);
  put(worlds_of(GUN) + 4 * 64, &other_socket, sizeof other_socket);
  CHECK(tfp_arm_drive_take_scene_casing(renderer, &exit_position, exit_port, &exit_kind, &exit_reason) == TFP_CASING_CORRECTED);
  CHECK(exit_position == exit_events + 8 && !memcmp(exit_port, ads_socket, sizeof exit_port));
  /* Even a populated replacement slot for the same particle cannot inherit the watch. */
  put(controls + 4, (uint8_t[]){1}, 1);
  tfp_arm_drive_watch_casing(true);
  put(controls + 4, (uint8_t[]){0}, 1);
  p64(manager + 0x78, replacement_rows), n32(replacement_rows + 0x90, particle);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  p64(manager + 0x78, rows);
  put(flags + 10, (uint8_t[]){0}, 1), put(flags + 15, (uint8_t[]){0}, 1);
  tfp_arm_drive_watch_casing(true);

  make_unit(GUN2, 5, object_of(RIG), (TFP_GRAFT_RIG_SOCKET << 16) | 2u);
  p64(object_of(GUN2) + 0x358, ar23);
  n32(names_of(GUN2) + 4 * 4, UINT32_C(0xdc0a2993));
  put(worlds_of(GUN2) + 4 * 64, &other_socket, sizeof other_socket);
  gun_is(GUN2);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_CORRECTED);
  gun_is(GUN);
  tfp_arm_drive_watch_casing(true);

  put(flags + 6, (uint8_t[]){0}, 1);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  queued = prior_queue;

  p64(descriptor, br14), p64(object_of(GUN) + 0x358, br14);
  put(flags + 6, (uint8_t[]){1}, 1);
  /* The fitted BR-14 used the same casing socket in full aim in
   * both Animated Arms modes. Replay all eight RC4 aimed shots. */
  const struct {
    bool animated;
    TfpCasingResult expected;
    float emitted[3], port[3];
  } adjudicator_aimed[] = {
    {false, TFP_CASING_ALIGNED,   {1.51157f, 24.35639f, 521.59198f}, {1.51157f, 24.35639f, 521.59198f}},
    {false, TFP_CASING_ALIGNED,   {1.31625f, 24.33201f, 521.59680f}, {1.31625f, 24.33201f, 521.59680f}},
    {false, TFP_CASING_CORRECTED, {0.96971f, 24.34917f, 521.62299f}, {1.03578f, 24.35021f, 521.62335f}},
    {false, TFP_CASING_CORRECTED, {1.16626f, 24.33140f, 521.62909f}, {1.23253f, 24.33584f, 521.63000f}},
    {true,  TFP_CASING_ALIGNED,   {1.32945f, 24.24854f, 521.58771f}, {1.32945f, 24.24854f, 521.58771f}},
    {true,  TFP_CASING_CORRECTED, {1.12910f, 24.22352f, 521.59253f}, {1.06252f, 24.22573f, 521.59344f}},
    {true,  TFP_CASING_ALIGNED,   {0.81250f, 24.24021f, 521.62506f}, {0.81250f, 24.24021f, 521.62506f}},
    {true,  TFP_CASING_ALIGNED,   {1.01127f, 24.22314f, 521.63092f}, {1.01127f, 24.22314f, 521.63092f}},
  };
  for (unsigned i = 0; i < sizeof adjudicator_aimed / sizeof *adjudicator_aimed; ++i) {
    tfp_arm_drive_set(adjudicator_aimed[i].animated, true, 1);
    memcpy(queued.values + 12, adjudicator_aimed[i].emitted, 3 * sizeof(float));
    memcpy(socket.values + 12, adjudicator_aimed[i].port, 3 * sizeof(float));
    put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    TfpGraftMatrix expected = aligned;
    if (adjudicator_aimed[i].expected == TFP_CASING_CORRECTED) {
      expected = queued;
      memcpy(expected.values + 12, socket.values + 12, 3 * sizeof(float));
    }
    CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == adjudicator_aimed[i].expected);
    CHECK(!memcmp(&expected, &aligned, sizeof aligned));
  }
  queued = prior_queue;
  put(flags + 6, (uint8_t[]){0}, 1);

  /* All eight fitted BR-14 hip-fire shots from the RC4 queue traces.
   * Use the recorded move position and index, not the earlier socket sample. */
  const struct {
    bool animated;
    uint32_t move_index;
    TfpCasingResult expected;
    float move[3], port[3];
  } adjudicator_hip[] = {
    {false, 5, TFP_CASING_ALIGNED,   {0.956981f, 24.368055f, 521.534302f}, {0.95698f, 24.36806f, 521.53430f}},
    {false, 9, TFP_CASING_ALIGNED,   {1.290103f, 24.334391f, 521.512085f}, {1.29010f, 24.33439f, 521.51208f}},
    {true,  5, TFP_CASING_CORRECTED, {1.142075f, 24.358101f, 521.499939f}, {1.01018f, 24.35794f, 521.48541f}},
    {true,  5, TFP_CASING_CORRECTED, {0.802579f, 24.329453f, 521.485229f}, {0.72770f, 24.33392f, 521.48877f}},
    {false, 5, TFP_CASING_CORRECTED, {-0.588847f, 24.359348f, 521.507507f}, {-0.72197f, 24.35940f, 521.49170f}},
    {false, 5, TFP_CASING_ALIGNED,   {-0.937972f, 24.332148f, 521.494263f}, {-0.93797f, 24.33215f, 521.49426f}},
    {false, 5, TFP_CASING_CORRECTED, {-0.727711f, 24.346464f, 521.524841f}, {-0.59319f, 24.34497f, 521.50427f}},
    {false, 5, TFP_CASING_ALIGNED,   {-0.384165f, 24.314814f, 521.502014f}, {-0.38416f, 24.31481f, 521.50201f}},
  };
  const uint32_t recorded_particle = 74596;
  n32(rows + 0x90, recorded_particle);
  for (unsigned i = 0; i < sizeof adjudicator_hip / sizeof *adjudicator_hip; ++i) {
    const uint32_t move_index = adjudicator_hip[i].move_index;
    const uintptr_t move_pose = queue + move_index * 96 + 8;
    const uintptr_t emit = queue + (move_index + 1) * 96;
    n32(counter, move_index + 2);
    n32(emit, recorded_particle), n32(emit + 4, UINT32_C(0xb232fef2)), p64(emit + 88, 4);
    tfp_arm_drive_set(adjudicator_hip[i].animated, true, 1);
    memcpy(queued.values + 12, adjudicator_hip[i].move, 3 * sizeof(float));
    memcpy(socket.values + 12, adjudicator_hip[i].port, 3 * sizeof(float));
    put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, recorded_particle));
    TfpGraftMatrix expected = aligned;
    if (adjudicator_hip[i].expected == TFP_CASING_CORRECTED) {
      expected = queued;
      memcpy(expected.values + 12, socket.values + 12, 3 * sizeof(float));
    }
    CHECK(tfp_arm_drive_align_casing(renderer, recorded_particle, move_pose, &queued, &aligned) == adjudicator_hip[i].expected);
    CHECK(!memcmp(&expected, &aligned, sizeof aligned));
  }
  n32(rows + 0x90, particle);
  n32(counter, 2);
  queued = prior_queue;

  /* A fitted SG-225 uses another casing effect but the same owned
   * move-then-emit path. Check against the subsequent receiver palette. */
  const struct {
    unsigned move_index;
    TfpCasingResult expected;
    float queued[3], port[3], drawn[3];
  } breaker[] = {
    {37, TFP_CASING_ALIGNED, {-4.24259520f, 61.09865189f, 520.40332031f},
     {-4.24260f, 61.09871f, 520.40344f}, {-4.24259615f, 61.09870529f, 520.40344238f}},
    {35, TFP_CASING_CORRECTED, {-3.85167122f, 61.28905487f, 520.44012451f},
     {-3.81122f, 61.30993f, 520.44342f}, {-3.81121778f, 61.30992889f, 520.44342041f}},
    {35, TFP_CASING_ALIGNED, {-4.03072977f, 61.22646332f, 520.41851807f},
     {-4.03073f, 61.22646f, 520.41852f}, {-4.03072977f, 61.22646332f, 520.41851807f}},
    {35, TFP_CASING_CORRECTED, {-3.95384049f, 61.26507568f, 520.44079590f},
     {-3.90954f, 61.28617f, 520.44440f}, {-3.90953875f, 61.28617477f, 520.44439697f}},
  };
  const uint64_t sg225 = UINT64_C(0x46183b50961d1328);
  const uint32_t breaker_particle = 102255;
  p64(descriptor, sg225), p64(object_of(GUN) + 0x358, sg225);
  n32(rows + 0x90, 0);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, breaker_particle));
  n32(rows + 0x90, breaker_particle);
  for (unsigned i = 0; i < sizeof breaker / sizeof *breaker; ++i) {
    const uintptr_t move = queue + breaker[i].move_index * 96;
    const uintptr_t emit = move + 96;
    n32(counter, breaker[i].move_index + 2);
    n32(emit, breaker_particle), n32(emit + 4, UINT32_C(0xb232fef2)), p64(emit + 88, 4);
    memcpy(queued.values + 12, breaker[i].queued, sizeof breaker[i].queued);
    memcpy(socket.values + 12, breaker[i].port, sizeof breaker[i].port);
    put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    CHECK(tfp_arm_drive_casing_candidate(renderer, breaker_particle));
    const TfpCasingResult result = tfp_arm_drive_align_casing(renderer, breaker_particle, move + 8, &queued, &aligned);
    CHECK(result == breaker[i].expected);
    const float *origin = result == TFP_CASING_CORRECTED ? aligned.values + 12 : queued.values + 12;
    float offset[3];
    for (unsigned j = 0; j < 3; ++j) offset[j] = origin[j] - breaker[i].drawn[j];
    CHECK(vis_dot(offset, offset) < .00015f * .00015f);
  }
  p64(object_of(GUN) + 0x358, br14), n32(rows + 0x90, particle), n32(counter, 2);
  queued = prior_queue;

  /* The Pummeler owns its own casing slot, while its receiver reports
   * the Defender family resource. Both values must match this pairing. */
  const struct {
    bool animated, aiming;
    unsigned move_index, event_index;
    float origin[3], port[3];
  } pummeler[] = {
    {false, false, 5, 0, {1.25032783f, 24.16926765f, 521.51562500f}, {1.38520551f, 24.16724586f, 521.49194336f}},
    {false, true,  5, 0, {2.25256181f, 24.17849541f, 521.60229492f}, {2.18616128f, 24.17896271f, 521.60241699f}},
    {false, true,  7, 1, {2.06579256f, 24.17666435f, 521.63055420f}, {2.13197374f, 24.17558289f, 521.63165283f}},
    {true,  false, 5, 0, {1.21109724f, 24.19335556f, 521.52160645f}, {1.34478569f, 24.19399261f, 521.50067139f}},
    {true,  true,  5, 0, {2.15675187f, 24.20362282f, 521.60845947f}, {2.09036040f, 24.20259666f, 521.60852051f}},
    {true,  true,  5, 0, {2.04171443f, 24.20306778f, 521.63275146f}, {2.10849667f, 24.20395851f, 521.63354492f}},
  };
  const uint64_t smg72 = UINT64_C(0x0807aea5217e4767), smg37 = UINT64_C(0x4e4a613eb9bf5c24);
  const uint32_t pummeler_particle = 59213;
  const uintptr_t pummeler_events = 0x900270000ULL;
  n32(renderer + 0x2ec, 8), p64(renderer + 0x2f0, pummeler_events);
  block(pummeler_events, 52 * 2);
  p64(descriptor, smg72), p64(object_of(GUN) + 0x358, smg37);
  n32(rows + 0x90, pummeler_particle);
  for (unsigned i = 0; i < sizeof pummeler / sizeof *pummeler; ++i) {
    const uintptr_t move = queue + pummeler[i].move_index * 96;
    const uintptr_t emit = move + 96;
    n32(counter, pummeler[i].move_index + 2);
    n32(emit, pummeler_particle), n32(emit + 4, UINT32_C(0xb232fef2)), p64(emit + 88, 4);
    tfp_arm_drive_set(pummeler[i].animated, true, 1);
    put(flags + 6, (uint8_t[]){pummeler[i].aiming}, 1);
    memcpy(queued.values + 12, pummeler[i].origin, sizeof pummeler[i].origin);
    put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, pummeler_particle));
    n32(renderer + 0x2e8, pummeler[i].event_index);
    tfp_arm_drive_note_scene_casing(renderer, pummeler_particle, move + 8, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    const uintptr_t event = pummeler_events + pummeler[i].event_index * 52;
    n32(event, pummeler_particle), n32(event + 4, UINT32_C(0xb232fef2));
    put(event + 8, pummeler[i].origin, sizeof pummeler[i].origin);
    put(event + 48, (uint8_t[]){1, 0, 1, 0}, 4);
    n32(renderer + 0x2e8, pummeler[i].event_index + 1);
    memcpy(socket.values + 12, pummeler[i].port, sizeof pummeler[i].port);
    put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    uintptr_t target;
    float position[3];
    TfpEjectionKind kind;
    const char *reason;
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED);
    CHECK(kind == TFP_SHELL && !reason && target == event + 8);
    CHECK(!memcmp(position, pummeler[i].port, sizeof position));
  }
  p64(descriptor, smg37);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, pummeler_particle));
  p64(descriptor, smg72), p64(object_of(GUN) + 0x358, smg72);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, pummeler_particle));
  p64(object_of(GUN) + 0x358, br14), n32(rows + 0x90, particle), n32(counter, 2);
  put(flags + 6, (uint8_t[]){0}, 1);
  queued = prior_queue;

  p64(descriptor, UINT64_C(0xa7ee1ebf58fcdf1f)); /* AR-23A is unverified */
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  p64(descriptor, br14);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  tfp_arm_drive_watch_casing(false);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  request(4);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
}

static const uintptr_t casing_projectile_record = 0x900280000ULL;
typedef enum {
  CASING_CARBINE, CASING_DEADEYE, CASING_DEADEYE_RELOAD, CASING_ERUPTOR, CASING_MG43, CASING_STALWART, CASING_HMG
} AuthoredCasingFixture;
static const struct {
  uint64_t resource, receiver, effect, belt_effect;
  uint32_t particle, belt_particle, socket, belt_socket, anim_event;
  unsigned move_index, event_index;
  bool during_reload;
  float origin[3], port[3], belt_origin[3], velocity[3];
} authored_casings[] = {
  [CASING_CARBINE] = {
    .resource = UINT64_C(0xa7ee1ebf58fcdf1f), .effect = UINT64_C(0x5ae9276989f2bd5e),
    .particle = 4036, .socket = UINT32_C(0x789b7d63), .move_index = 5,
    .origin = {.89675438f, 24.22788811f, 521.49859619f}, .port = {1.03111959f, 24.23010826f, 521.47918701f},
  },
  [CASING_DEADEYE] = {
    .resource = UINT64_C(0xe6d932be83729076), .effect = UINT64_C(0xcda482684a202fd2),
    .particle = 64486, .socket = UINT32_C(0x789b7d63), .anim_event = UINT32_C(0xd9772077),
    .origin = {1.92646039f, 61.52181625f, 521.39544678f}, .port = {1.97398996f, 61.53544235f, 521.39166260f},
  },
  [CASING_DEADEYE_RELOAD] = {
    .resource = UINT64_C(0xe6d932be83729076), .effect = UINT64_C(0xcda482684a202fd2),
    .particle = 64486, .socket = UINT32_C(0x789b7d63), .anim_event = UINT32_C(0xd9772077),
    .during_reload = true,
    .origin = {1.81815636f, 61.44639206f, 521.42346191f}, .port = {1.87119925f, 61.44959641f, 521.42504883f},
    .velocity = {1.45440f, -.03645f, -.22122f},
  },
  [CASING_ERUPTOR] = {
    /* Fitted R-36, moving left. The rendered receiver and the projectile
     * descriptor carry different resource IDs on this draw. */
    .resource = UINT64_C(0xb6aff2195568767f), .receiver = UINT64_C(0x80f1a156d9fa1e36),
    .effect = UINT64_C(0xab9e1ad1597d5d9e), .particle = 1045, .socket = UINT32_C(0x789b7d63),
    .anim_event = UINT32_C(0xd9772077), .move_index = 2,
    .origin = {5.49961758f, 24.55825806f, 521.48620605f}, .port = {5.36085939f, 24.54707718f, 521.47399902f},
    .velocity = {-4.00070f, .15015f, -.35834f},
  },
  [CASING_MG43] = {
    .resource = UINT64_C(0x11c27d3babb38956), .effect = UINT64_C(0x7fdd884ecd57231b),
    .belt_socket = UINT32_C(0xf528bc44),
    .belt_effect = UINT64_C(0x8c0983098f06373f), .particle = 61391, .belt_particle = 66282,
    .socket = UINT32_C(0x789b7d63), .move_index = 5, .event_index = 1,
    .origin = {1.26647413f, 61.34154129f, 521.41357422f}, .port = {1.39719260f, 61.35975266f, 521.39697266f},
    .belt_origin = {1.26525962f, 61.33213425f, 521.44836426f},
  },
  [CASING_STALWART] = {
    .resource = UINT64_C(0xa6a735accb4a327f), .effect = UINT64_C(0x5ae9276989f2bd5e),
    .belt_socket = UINT32_C(0x31eabe41),
    .belt_effect = UINT64_C(0x8055bf0900902d9a), .particle = 4036, .belt_particle = 69189,
    .socket = UINT32_C(0x50b98e76), .move_index = 5,
    .origin = {1.37223148f, 61.14117050f, 521.48651123f}, .port = {1.50692415f, 61.14787674f, 521.47106934f},
    .belt_origin = {1.31904161f, 61.22171021f, 521.53454590f},
  },
  [CASING_HMG] = {
    .resource = UINT64_C(0x2152d5147b0ac418), .effect = UINT64_C(0x17c6e9bafcd646d2),
    .belt_socket = UINT32_C(0x7d99cc77),
    .belt_effect = UINT64_C(0x8c0983098f06373f), .particle = 69742, .belt_particle = 66282,
    .socket = UINT32_C(0xb232fef2), .move_index = 3,
    .origin = {1.31215274f, 61.41113663f, 521.37152100f}, .port = {1.44064522f, 61.42288208f, 521.35565186f},
    .belt_origin = {1.24528885f, 61.41825867f, 521.43420410f},
  },
};

static uintptr_t casing_projectile_fixture(uint64_t resource) {
  for (unsigned i = 0; i < sizeof authored_casings / sizeof *authored_casings; ++i)
    if (resource == authored_casings[i].resource) return casing_projectile_record;
  return 0;
}

static void test_authored_casing_alignment(AuthoredCasingFixture fixture, bool shoulder) {
  fresh();
  const TfpArmDriveHost host = {
    .memory = memory, .executable = is_executable, .set_local = set_local,
    .update_unit = update_unit, .projectile_record = casing_projectile_fixture,
  };
  tfp_arm_drive_set_host(&host);
  TfpSnapshot view;
  CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &view, NULL, 0) && view.safe && view.weapon_unit == GUN);
  const uintptr_t renderer = 0x900200000ULL, manager = 0x900210000ULL, buckets = 0x900220000ULL;
  const uintptr_t descriptors = 0x900230000ULL, descriptor = 0x900240000ULL, rows = 0x900250000ULL;
  const uintptr_t events = 0x900260000ULL, effects = 0x900270000ULL;
  const uintptr_t record = casing_projectile_record, queue = WORLD + 0x170048;
  const unsigned move_index = authored_casings[fixture].move_index;
  const unsigned event_index = authored_casings[fixture].event_index;
  const uintptr_t pose = queue + move_index * 96 + 8, emit = pose + 88, counter = queue + 8192 * 96;
  const uintptr_t event = events + 52 * event_index, belt_event = event + 52;
  const uint32_t particle = authored_casings[fixture].particle;
  const uint32_t anim_event = authored_casings[fixture].anim_event;
  const uint32_t socket = authored_casings[fixture].socket, eject = UINT32_C(0xb232fef2);
  const uint64_t resource = authored_casings[fixture].resource, effect = authored_casings[fixture].effect;
  const uint64_t belt_effect = authored_casings[fixture].belt_effect;
  const uint32_t belt_particle = authored_casings[fixture].belt_particle;
  const uintptr_t names = names_of(GUN), palette = worlds_of(GUN);
  p64(memory.game + 0x346bfa0, WORLD), p64(WORLD + 0x170040, renderer);
  p64(memory.game + 0x33266d8, manager), p64(manager + 0x50, buckets);
  n32(manager + 0x58, 1), n32(manager + 0x5c, UINT32_MAX), n32(manager + 0x60, 1);
  n32(buckets, view.weapon), n32(buckets + 4, 0);
  n32(manager + 0x38, 1), p64(manager + 0x68, descriptors), p64(descriptors, descriptor), p64(manager + 0x78, rows);
  p64(descriptor, resource), n32(descriptor + 8, view.weapon);
  const uint64_t receiver = authored_casings[fixture].receiver;
  p64(object_of(GUN) + 0x358, receiver ? receiver : resource), n32(names + 3 * 4, socket);
  block(record, 616), n32(record + 152, anim_event), p64(record + 176, effect), n32(record + 184, socket);
  p64(record + 200, belt_effect);
  n32(counter, move_index + 2), n32(emit, particle), n32(emit + 4, eject), p64(emit + 88, 4);
  n32(renderer + 0x2ec, 8), p64(renderer + 0x2f0, events);
  block(events, 52 * 3), n32(event, particle), n32(event + 4, eject);
  put(event + 48, (uint8_t[]){1, 0, 1, 0}, 4);
  n32(renderer + 0x100, 2), p64(renderer + 0x108, effects);
  n32(renderer + 0x118, 2), n32(renderer + 0x11c, 1);
  block(effects, 64);
  n32(effects, particle + 1), n32(effects + 24, 1);
  n32(effects + 32, particle), p64(effects + 40, effect), n32(effects + 56, UINT32_MAX);

  TfpGraftMatrix queued = ID, port = ID;
  memcpy(queued.values + 12, authored_casings[fixture].origin, 12);
  memcpy(port.values + 12, authored_casings[fixture].port, 12);
  put(palette + 3 * 64, &queued, sizeof queued);
  n32(rows + 0x90, 0);
  if (belt_effect) n32(rows + 0x94, belt_particle);
  put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){shoulder ? 4 : 0}, 1);
  put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){shoulder ? 32 : 0}, 1);
  CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &view, NULL, 0) && view.shoulder_aim == shoulder);
  reload_flag(authored_casings[fixture].during_reload);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  n32(rows + 0x90, particle);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));

  /* A nearby same-effect emitter can use this particle and event
   * without its queued origin matching the local receiver. */
  n32(renderer + 0x2e8, event_index);
  TfpGraftMatrix nearby = queued;
  nearby.values[12] += .12f;
  tfp_arm_drive_note_scene_casing(renderer, particle, pose, &nearby);
  CHECK(!tfp_arm_drive_scene_casing_pending(renderer));

  for (unsigned mode = 0; mode < (belt_effect ? 4u : 3u); ++mode) {
    n32(renderer + 0x2e8, event_index);
    put(event + 8, queued.values + 12, 12);
    put(event + 36, authored_casings[fixture].velocity, 12);
    tfp_arm_drive_note_scene_casing(renderer, particle, pose, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    put(palette + 3 * 64, &port, sizeof port);
    n32(renderer + 0x2e8, event_index + 1);
    uint8_t saved_link[52];
    if (belt_effect) {
      TfpGraftMatrix link = ID;
      memcpy(link.values + 12, authored_casings[fixture].belt_origin, 12);
      const uintptr_t link_emit = emit + 2 * 96;
      n32(counter, move_index + 4), n32(link_emit, belt_particle), n32(link_emit + 4, eject), p64(link_emit + 88, 4);
      tfp_arm_drive_note_scene_casing(renderer, belt_particle, pose + 2 * 96, &link);
      n32(belt_event, belt_particle), n32(belt_event + 4, eject);
      put(belt_event + 8, link.values + 12, 12);
      put(belt_event + 48, (uint8_t[]){1, 0, 1, 0}, 4);
      n32(renderer + 0x2e8, event_index + 2);
      CHECK(read_fake(&f, belt_event, saved_link, sizeof saved_link));
      if (mode == 3) n32(rows + 0x94, particle);
    }
    if (mode == 1) p64(effects + 40, effect + 1);
    if (mode == 2) n32(effects + 24, 2); /* The owned key is beyond this invalid link. */
    uintptr_t target;
    float position[3];
    TfpEjectionKind kind;
    const char *reason;
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) ==
          (mode == 0 ? TFP_CASING_CORRECTED : TFP_CASING_REFUSED));
    if (mode == 0) {
      CHECK(kind == TFP_SHELL && !reason && target == event + 8 && !memcmp(position, port.values + 12, 12));
      put(target, position, sizeof position);
      float velocity[3];
      CHECK(read_fake(&f, event + 36, velocity, sizeof velocity) &&
            !memcmp(velocity, authored_casings[fixture].velocity, sizeof velocity));
    } else CHECK(reason);
    CHECK(!tfp_arm_drive_scene_casing_pending(renderer));
    if (belt_effect) {
      uint8_t link_after[52];
      CHECK(read_fake(&f, belt_event, link_after, sizeof link_after));
      CHECK(!memcmp(link_after, saved_link, sizeof link_after));
      n32(rows + 0x94, belt_particle);
    }
    p64(effects + 40, effect), n32(effects + 24, 1);
  }

  if (fixture == CASING_ERUPTOR && !shoulder) {
    /* The last scoped tick and the transient shoulder flag at bolt emission
     * refer to the same held receiver. The next scene pose advances it. */
    uintptr_t controls;
    CHECK(read_fake(&f, memory.game + FP_CONTROLLER, &controls, sizeof controls));
    const uintptr_t flags = AVATAR + FP_AVATAR_FLAGS;
    put(controls + 4, (uint8_t[]){1}, 1);
    put(flags + 6, (uint8_t[]){1}, 1);
    put(palette + 3 * 64, &queued, sizeof queued);
    tfp_arm_drive_watch_casing(true);
    put(controls + 4, (uint8_t[]){0}, 1);
    put(flags + 10, (uint8_t[]){4}, 1);
    put(flags + 15, (uint8_t[]){32}, 1);
    CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &view, NULL, 0) && view.shoulder_aim);
    TfpGraftMatrix aligned;
    CHECK(tfp_arm_drive_align_casing(renderer, particle, pose, &queued, &aligned) == TFP_CASING_REFUSED);
    n32(renderer + 0x2e8, event_index);
    put(event + 8, queued.values + 12, 12);
    tfp_arm_drive_note_scene_casing(renderer, particle, pose, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    put(flags + 6, (uint8_t[]){0}, 1);
    put(palette + 3 * 64, &port, sizeof port);
    n32(renderer + 0x2e8, event_index + 1);
    uintptr_t target;
    float position[3];
    TfpEjectionKind kind;
    const char *reason;
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED);
    CHECK(target == event + 8 && !memcmp(position, port.values + 12, 12));

    /* Raising the weapon from hip into shoulder aim has no scoped predecessor. */
    put(flags + 15, (uint8_t[]){0}, 1);
    put(palette + 3 * 64, &queued, sizeof queued);
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    put(flags + 15, (uint8_t[]){32}, 1);
    n32(renderer + 0x2e8, event_index);
    tfp_arm_drive_note_scene_casing(renderer, particle, pose, &queued);
    CHECK(!tfp_arm_drive_scene_casing_pending(renderer));

    /* The next watch establishes the authored socket in shoulder aim. */
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    put(flags + 10, (uint8_t[]){0}, 1);
    put(flags + 15, (uint8_t[]){0}, 1);
  }

  if (belt_effect) {
    /* Replay both queued particles using each weapon's authored socket names. */
    const uint32_t belt_socket = authored_casings[fixture].belt_socket;
    n32(record + 208, belt_socket), n32(names + 2 * 4, belt_socket);
    TfpGraftMatrix link = queued, next = port;
    memcpy(link.values + 12, authored_casings[fixture].belt_origin, 12);
    for (unsigned axis = 0; axis < 3; ++axis)
      next.values[12 + axis] = link.values[12 + axis] + port.values[12 + axis] - queued.values[12 + axis];
    put(palette + 2 * 64, &link, sizeof link);
    put(palette + 3 * 64, &queued, sizeof queued);
    tfp_arm_drive_watch_casing(true);
    CHECK(tfp_arm_drive_casing_candidate(renderer, belt_particle));
    n32(effects, belt_particle), p64(effects + 8, belt_effect);
    n32(renderer + 0x2e8, event_index);
    put(event + 8, queued.values + 12, 12);
    tfp_arm_drive_note_scene_casing(renderer, particle, pose, &queued);
    n32(renderer + 0x2e8, event_index + 1);
    tfp_arm_drive_note_scene_casing(renderer, belt_particle, pose + 2 * 96, &link);
    n32(renderer + 0x2e8, event_index + 2);
    put(palette + 2 * 64, &next, sizeof next);
    put(palette + 3 * 64, &port, sizeof port);
    uintptr_t at;
    float xyz[3];
    TfpEjectionKind kind;
    const char *reason;
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &at, xyz, &kind, &reason) == TFP_CASING_CORRECTED &&
          kind == TFP_BELT_LINK && at == belt_event + 8 && !memcmp(xyz, next.values + 12, 12));
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &at, xyz, &kind, &reason) == TFP_CASING_CORRECTED &&
          kind == TFP_SHELL && at == event + 8 && !memcmp(xyz, port.values + 12, 12));
    CHECK(!tfp_arm_drive_scene_casing_pending(0));
    /* Reassignment of the pooled link or its effect after the move must
     * leave the renderer record alone. */
    for (unsigned changed = 0; changed < 2; ++changed) {
      put(palette + 2 * 64, &link, sizeof link);
      n32(renderer + 0x2e8, event_index + 1);
      tfp_arm_drive_note_scene_casing(renderer, belt_particle, pose + 2 * 96, &link);
      CHECK(tfp_arm_drive_scene_casing_pending(renderer));
      n32(renderer + 0x2e8, event_index + 2);
      if (changed) p64(effects + 8, effect);
      else n32(rows + 0x94, particle);
      CHECK(tfp_arm_drive_take_scene_casing(renderer, &at, xyz, &kind, &reason) == TFP_CASING_REFUSED);
      n32(rows + 0x94, belt_particle), p64(effects + 8, belt_effect);
    }

    /* A missing or ambiguous belt node leaves the casing eligible. */
    n32(names + 2 * 4, 0);
    tfp_arm_drive_watch_casing(true);
    CHECK(!tfp_arm_drive_casing_candidate(renderer, belt_particle));
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    n32(names + 2 * 4, belt_socket), n32(names + 4, belt_socket);
    tfp_arm_drive_watch_casing(true);
    CHECK(!tfp_arm_drive_casing_candidate(renderer, belt_particle));
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  }

  /* A component may name a socket the live receiver lacks. An unknown
   * event, disabled fire eject, or extra socket cannot use this path. */
  n32(names + 3 * 4, 0);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  n32(names + 3 * 4, socket);
  uint32_t original_socket;
  CHECK(read_fake(&f, names + 2 * 4, &original_socket, sizeof original_socket));
  n32(names + 2 * 4, socket);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  n32(names + 2 * 4, original_socket);
  const unsigned disqualifiers[] = {152, 188, 564};
  for (unsigned i = 0; i < sizeof disqualifiers / sizeof *disqualifiers; ++i) {
    n32(record + disqualifiers[i], 1);
    tfp_arm_drive_watch_casing(true);
    CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
    n32(record + disqualifiers[i], disqualifiers[i] == 152 ? anim_event : 0);
  }
  p64(record + 200, effect);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  p64(record + 200, belt_effect);
  const bool deadeye = fixture == CASING_DEADEYE || fixture == CASING_DEADEYE_RELOAD;
  reload_flag(true);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle) == deadeye);
  /* The reload exception requires the Deadeye and its authored lever cue. */
  n32(record + 152, deadeye ? 0 : UINT32_C(0xd9772077));
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  n32(record + 152, anim_event);
  reload_flag(false);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
}

static void test_scene_casing_alignment(void) {
  fresh();
  TfpSnapshot view;
  CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &view, NULL, 0) && view.safe && view.weapon_unit == GUN);
  const uintptr_t renderer = 0x900200000ULL, manager = 0x900210000ULL, buckets = 0x900220000ULL;
  const uintptr_t descriptors = 0x900230000ULL, descriptor = 0x900240000ULL, rows = 0x900250000ULL;
  const uintptr_t events = 0x900270000ULL, queue = WORLD + 0x170048, move = queue + 8;
  const uint64_t punisher = UINT64_C(0x41eac4a03987faa0);
  const uint32_t particle = 102909, event_hash = UINT32_C(0xb232fef2);
  p64(memory.game + 0x346bfa0, WORLD), p64(WORLD + 0x170040, renderer), p64(memory.game + 0x33266d8, manager);
  p64(manager + 0x50, buckets), n32(manager + 0x58, 1), n32(manager + 0x5c, UINT32_MAX), n32(manager + 0x60, 1);
  n32(buckets, view.weapon), n32(buckets + 4, 0);
  n32(manager + 0x38, 1), p64(manager + 0x68, descriptors), p64(descriptors, descriptor), p64(manager + 0x78, rows);
  p64(object_of(GUN) + 0x358, punisher), p64(descriptor, punisher), n32(descriptor + 8, view.weapon);
  n32(rows + 0x90, particle), n32(names_of(GUN) + 3 * 4, UINT32_C(0x789b7d63));
  n32(queue + 96 * 8192, 2), n32(queue + 96, particle), n32(queue + 100, event_hash), p64(queue + 184, 4);
  n32(renderer + 0x2ec, 8), p64(renderer + 0x2f0, events);
  block(events, 52 * 3);
  n32(events, particle + 1);
  const uintptr_t emitted = events + 52;
  n32(emitted, particle), n32(emitted + 4, event_hash);
  put(emitted + 48, (uint8_t[]){1, 0, 1, 0}, 4);
  put(emitted + 36, (float[]){-1.56387f, -.41670f, .44241f}, 12);
  const struct { bool reloading, shoulder; float origin[3], port[3]; } shots[] = {
    {false, false, {-6.80109f, 63.70559f, 520.57898f}, {-6.84785843f, 63.72928238f, 520.58197021f}},
    {false, false, {-6.02656f, 63.64772f, 520.57019f}, {-5.97402191f, 63.66287231f, 520.56860352f}},
    {true, false, {1.52633524f, 61.16924286f, 521.46557617f}, {1.50361669f, 61.16277695f, 521.45483398f}},
    {true, false, {5.98273325f, 61.92378616f, 521.47137451f}, {5.96314478f, 61.91204834f, 521.46508789f}},
    /* Fitted Punisher at 60 FPS, strafing in shoulder aim. */
    {true, true, {.87461f, 26.14564f, 521.58643f}, {.85708255f, 26.13727379f, 521.58532715f}},
    {false, true, {1.04273f, 26.17735f, 521.60547f}, {1.07700968f, 26.17193031f, 521.60595703f}},
  };
  TfpGraftMatrix queued = ID, socket = ID, unused;
  uintptr_t target;
  const char *reason;
  TfpEjectionKind kind;
  float position[3];
  for (unsigned shot = 0; shot < sizeof shots / sizeof *shots; ++shot) {
    /* The moving reload shots enter the same scene with the reload
     * flag already set. Their pump event occupies slot zero. */
    const unsigned event_index = shots[shot].reloading ? 0 : 1;
    const uintptr_t case_event = events + event_index * 52;
    put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){shots[shot].shoulder ? 4 : 0}, 1);
    put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){shots[shot].shoulder ? 32 : 0}, 1);
    CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &view, NULL, 0) && view.shoulder_aim == shots[shot].shoulder);
    reload_flag(shots[shot].reloading);
    tfp_arm_drive_watch_casing(true);
    memcpy(queued.values + 12, shots[shot].origin, 12);
    put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
    n32(case_event, particle), n32(case_event + 4, event_hash);
    put(case_event + 8, shots[shot].origin, 12);
    put(case_event + 48, (uint8_t[]){1, 0, 1, 0}, 4);
    n32(renderer + 0x2e8, event_index);
    CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
    CHECK(tfp_arm_drive_align_casing(renderer, particle, move, &queued, &unused) == TFP_CASING_REFUSED);
    tfp_arm_drive_note_scene_casing(renderer, particle, move, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(0));
    tfp_arm_drive_note_scene_casing(renderer, particle, move + 96, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    n32(renderer + 0x2e8, event_index + 1);
    /* The range can update a different renderer before the local weapon's. */
    CHECK(!tfp_arm_drive_scene_casing_pending(renderer + 0x10000));
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    memcpy(socket.values + 12, shots[shot].port, 12);
    put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    uint8_t before[156], expected[156], after[156];
    CHECK(read_fake(&f, events, before, sizeof before));
    memcpy(expected, before, sizeof expected);
    memcpy(expected + (case_event + 8 - events), shots[shot].port, 12);
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED && !reason && kind == TFP_PUMP_SHELL);
    CHECK(target == case_event + 8 && !memcmp(position, shots[shot].port, 12));
    put(target, position, sizeof position);
    CHECK(read_fake(&f, events, after, sizeof after) && !memcmp(after, expected, sizeof after));
    CHECK(!tfp_arm_drive_scene_casing_pending(0));
  }
  put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){0}, 1);
  put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){0}, 1);
  reload_flag(true);
  const uint64_t adjudicator = UINT64_C(0x5fecab819f96a3e8);
  p64(object_of(GUN) + 0x358, adjudicator), p64(descriptor, adjudicator);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  p64(object_of(GUN) + 0x358, punisher), p64(descriptor, punisher);
  reload_flag(false);
  n32(events, particle + 1);

  for (unsigned refusal = 0; refusal < 6; ++refusal) {
    n32(renderer + 0x2e8, 1);
    n32(emitted, particle);
    put(emitted + 8, queued.values + 12, 12);
    tfp_arm_drive_watch_casing(true);
    tfp_arm_drive_note_scene_casing(renderer, particle, move, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(0));
    if (refusal == 0) { /* expected vector index was never appended */
      n32(renderer + 0x2e8, 1);
    } else {
      n32(renderer + 0x2e8, 2);
    }
    if (refusal == 1) n32(emitted, particle + 1);
    if (refusal == 2) put(emitted + 8, socket.values + 12, 12);
    if (refusal == 3) tfp_arm_drive_watch_casing(false);
    if (refusal == 4) tfp_arm_drive_note_scene_casing(renderer, particle, move, &queued);
    CHECK(tfp_arm_drive_take_scene_casing(refusal == 5 ? 0 : renderer, &target, position, &kind, &reason) == TFP_CASING_REFUSED && reason);
    CHECK(!tfp_arm_drive_scene_casing_pending(0));
  }

  /* The fitted Liberator's port was stale at the drain with Animated Arms
   * off. The scene update sees the same receiver after the 134 mm advance. */
  const uint64_t liberator = UINT64_C(0x968211c0033dce64);
  const float first_origin[] = {.75995249f, 24.51449394f, 521.46899414f};
  const float second_origin[] = {.77f, 24.51449f, 521.46899f};
  const float updated_port[] = {.89151764f, 24.53717804f, 521.45446777f};
  p64(object_of(GUN) + 0x358, liberator), p64(descriptor, liberator);
  n32(names_of(GUN) + 3 * 4, UINT32_C(0xdc0a2993));
  tfp_arm_drive_watch_casing(true);
  n32(queue + 96 * 8192, 4), n32(queue + 288, particle), n32(queue + 292, event_hash), p64(queue + 376, 4);
  n32(renderer + 0x2e8, 1);
  memcpy(queued.values + 12, first_origin, sizeof first_origin);
  put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
  CHECK(tfp_arm_drive_align_casing(renderer, particle, move, &queued, &unused) == TFP_CASING_ALIGNED);
  tfp_arm_drive_note_scene_casing(renderer, particle, move, &queued);
  CHECK(tfp_arm_drive_scene_casing_pending(renderer));
  put(emitted + 8, first_origin, sizeof first_origin);
  n32(renderer + 0x2e8, 2);
  memcpy(queued.values + 12, second_origin, sizeof second_origin);
  put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
  tfp_arm_drive_note_scene_casing(renderer, particle, move + 192, &queued);
  const uintptr_t second_event = emitted + 52;
  n32(second_event, particle), n32(second_event + 4, event_hash);
  put(second_event + 8, second_origin, sizeof second_origin);
  put(second_event + 48, (uint8_t[]){1, 0, 1, 0}, 4);
  n32(renderer + 0x2e8, 3);
  memcpy(socket.values + 12, updated_port, sizeof updated_port);
  put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
  uint8_t expected[156], written[156];
  CHECK(read_fake(&f, events, expected, sizeof expected));
  memcpy(expected + 60, updated_port, sizeof updated_port);
  memcpy(expected + 112, updated_port, sizeof updated_port);
  CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED && !reason && kind == TFP_SHELL);
  CHECK(target == second_event + 8 && !memcmp(position, updated_port, sizeof updated_port));
  put(target, position, sizeof position);
  CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED && !reason && kind == TFP_SHELL);
  CHECK(target == emitted + 8 && !memcmp(position, updated_port, sizeof updated_port));
  put(target, position, sizeof position);
  CHECK(read_fake(&f, events, written, sizeof written) && !memcmp(written, expected, sizeof written));
  CHECK(!tfp_arm_drive_scene_casing_pending(0));

  /* A fitted Liberator turn in place can leave the case 32 mm behind
   * at the hip, or 2.3 mm behind on a slower full-aim turn. While
   * strafing and turning the gap was 162 mm. In one of those captures
   * the current receiver had already advanced by the renderer sample.
   * On aim release, exercise both sides of the queue-to-scene handoff. */
  const uint32_t pan_particle = 4036;
  const struct {
    bool aim_at_watch, aim_at_queue, aim_at_scene, advance_before_emit;
    TfpCasingResult result;
    float origin[3], port[3], velocity[3];
  } pan[] = {
    /* Fourth shot of two RC27 bursts, as the player reversed direction. */
    {false, false, false, false, TFP_CASING_CORRECTED, {-2.33177090f, 23.70930672f, 521.49938965f},
     {-2.33392048f, 23.70944595f, 521.50109863f}, {0}},
    {false, false, false, false, TFP_CASING_CORRECTED, {1.90649462f, 24.52690697f, 521.49591064f},
     {1.90669501f, 24.52743340f, 521.49688721f}, {0}},
    {false, false, false, false, TFP_CASING_CORRECTED, {.23759791f, 24.16584778f, 521.45404053f},
     {.26455677f, 24.14927864f, 521.45410156f}, {.52385f, -.23078f, -.00366f}},
    {true, true, true, false, TFP_CASING_CORRECTED, {.09687187f, 23.97041321f, 521.57537842f},
     {.09458441f, 23.97084236f, 521.57550049f}, {-.20267f, .03337f, 0}},
    {false, false, false, false, TFP_CASING_CORRECTED, {1.14234889f, 24.11984825f, 521.43896484f},
     {1.30043387f, 24.09530449f, 521.41772461f}, {4.74073f, -.49564f, -.55196f}},
    {false, false, false, true, TFP_CASING_CORRECTED, {1.08346224f, 24.44700432f, 521.44805908f},
     {1.24296618f, 24.42451668f, 521.43139648f}, {3.86805f, -.18717f, -.29618f}},
    {true, false, false, false, TFP_CASING_CORRECTED, {.42345694f, 24.14604568f, 521.58837891f},
     {.48966548f, 24.14609528f, 521.59118652f}, {1.97040f, .01125f, .13528f}},
    {true, true, false, false, TFP_CASING_CORRECTED, {.42345694f, 24.14604568f, 521.58837891f},
     {.48966548f, 24.14609528f, 521.59118652f}, {1.97040f, .01125f, .13528f}},
  };
  const uintptr_t pan_move = queue + 5 * 96, pan_emit = pan_move + 96;
  n32(rows + 0x90, pan_particle), n32(queue + 96 * 8192, 7);
  n32(pan_emit, pan_particle), n32(pan_emit + 4, event_hash), p64(pan_emit + 88, 4);
  for (unsigned i = 0; i < sizeof pan / sizeof *pan; ++i) {
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){pan[i].aim_at_watch}, 1);
    memcpy(queued.values + 12, pan[i].origin, 12);
    put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
    n32(renderer + 0x2e8, 0);
    tfp_arm_drive_watch_casing(true);
    memcpy(socket.values + 12, pan[i].port, 12);
    if (pan[i].advance_before_emit) put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){pan[i].aim_at_queue}, 1);
    tfp_arm_drive_note_scene_casing(renderer, pan_particle, pan_move + 8, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    n32(events, pan_particle), n32(events + 4, event_hash);
    put(events + 8, pan[i].origin, 12);
    put(events + 36, pan[i].velocity, 12);
    put(events + 48, (uint8_t[]){1, 0, 1, 0}, 4);
    n32(renderer + 0x2e8, 1);
    if (!pan[i].advance_before_emit) put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){pan[i].aim_at_scene}, 1);
    CHECK(read_fake(&f, events, expected, sizeof expected));
    target = 0;
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == pan[i].result);
    CHECK(!reason && kind == TFP_SHELL && !tfp_arm_drive_scene_casing_pending(0));
    if (pan[i].result == TFP_CASING_CORRECTED) {
      CHECK(target == events + 8 && !memcmp(position, pan[i].port, 12));
      put(target, position, sizeof position);
      memcpy(expected + 8, pan[i].port, 12);
    } else CHECK(target == 0);
    CHECK(read_fake(&f, events, written, sizeof written) && !memcmp(written, expected, sizeof written));
  }
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
  n32(rows + 0x90, particle), n32(events, particle + 1);

  /* The fitted Penetrator uses a distinct weapon ID on a Liberator
   * receiver. Its right strafe advanced the ejector about 136 mm. */
  const uint64_t penetrator = UINT64_C(0x43cb1033961a2276);
  const uintptr_t pen_move = move + 5 * 96;
  const float pen_origin[] = {.68561399f, 24.38209724f, 521.46862793f};
  const float pen_port[] = {.81808031f, 24.40659142f, 521.44842529f};
  p64(descriptor, penetrator);
  p64(object_of(GUN) + 0x358, penetrator);
  tfp_arm_drive_watch_casing(true);
  CHECK(!tfp_arm_drive_casing_candidate(renderer, particle));
  p64(object_of(GUN) + 0x358, liberator);
  tfp_arm_drive_watch_casing(true);
  CHECK(tfp_arm_drive_casing_candidate(renderer, particle));
  n32(queue + 96 * 8192, 7);
  n32(queue + 6 * 96, particle), n32(queue + 6 * 96 + 4, event_hash), p64(queue + 6 * 96 + 88, 4);
  n32(renderer + 0x2e8, 1);
  memcpy(queued.values + 12, pen_origin, sizeof pen_origin);
  put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
  tfp_arm_drive_note_scene_casing(renderer, particle, pen_move, &queued);
  CHECK(tfp_arm_drive_scene_casing_pending(renderer));
  put(emitted + 8, pen_origin, sizeof pen_origin);
  n32(renderer + 0x2e8, 2);
  memcpy(socket.values + 12, pen_port, sizeof pen_port);
  put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
  CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED && !reason && kind == TFP_SHELL);
  CHECK(target == emitted + 8 && !memcmp(position, pen_port, sizeof position));
  CHECK(!tfp_arm_drive_scene_casing_pending(0));

  /* The fitted Breaker reused the particle across two draws, with its
   * next event back at index zero. Each shell needs its own port pose. */
  const uint64_t breaker = UINT64_C(0x46183b50961d1328);
  const uint32_t breaker_particle = 31758;
  const struct {
    unsigned move, event;
    float origin[3], port[3], velocity[3];
  } breaker_pair[] = {
    {37, 1, {1.28448653f, 24.24597931f, 521.43945312f},
     {1.41956830f, 24.24460411f, 521.41973877f}, {4.02445f, -.05359f, -.67464f}},
    {35, 0, {2.01511073f, 24.23448372f, 521.44458008f},
     {2.06563663f, 24.23601341f, 521.44561768f}, {1.51946f, .05262f, .01097f}},
  };
  p64(object_of(GUN) + 0x358, breaker), p64(descriptor, breaker);
  n32(rows + 0x90, breaker_particle), n32(names_of(GUN) + 3 * 4, UINT32_C(0x789b7d63));
  tfp_arm_drive_watch_casing(true);
  for (unsigned i = 0; i < sizeof breaker_pair / sizeof *breaker_pair; ++i) {
    const uintptr_t move_at = queue + breaker_pair[i].move * 96;
    const uintptr_t next_at = move_at + 96;
    const uintptr_t event_at = events + breaker_pair[i].event * 52;
    n32(queue + 96 * 8192, breaker_pair[i].move + 2);
    n32(next_at, breaker_particle), n32(next_at + 4, event_hash), p64(next_at + 88, 4);
    n32(renderer + 0x2e8, breaker_pair[i].event);
    memcpy(queued.values + 12, breaker_pair[i].origin, sizeof breaker_pair[i].origin);
    put(worlds_of(GUN) + 3 * 64, &queued, sizeof queued);
    tfp_arm_drive_note_scene_casing(renderer, breaker_particle, move_at + 8, &queued);
    CHECK(tfp_arm_drive_scene_casing_pending(renderer));
    n32(event_at, breaker_particle), n32(event_at + 4, event_hash);
    put(event_at + 8, breaker_pair[i].origin, 12);
    put(event_at + 36, breaker_pair[i].velocity, 12);
    put(event_at + 48, (uint8_t[]){1, 0, 1, 0}, 4);
    n32(renderer + 0x2e8, breaker_pair[i].event + 1);
    memcpy(socket.values + 12, breaker_pair[i].port, sizeof breaker_pair[i].port);
    put(worlds_of(GUN) + 3 * 64, &socket, sizeof socket);
    CHECK(read_fake(&f, events, expected, sizeof expected));
    CHECK(tfp_arm_drive_take_scene_casing(renderer, &target, position, &kind, &reason) == TFP_CASING_CORRECTED && !reason && kind == TFP_SHELL);
    CHECK(target == event_at + 8 && !memcmp(position, breaker_pair[i].port, sizeof position));
    put(target, position, sizeof position);
    memcpy(expected + target - events, breaker_pair[i].port, sizeof position);
    CHECK(read_fake(&f, events, written, sizeof written) && !memcmp(written, expected, sizeof written));
    CHECK(!tfp_arm_drive_scene_casing_pending(renderer));
  }
}

static TfpArmHands hand_draw_pair(uint64_t at, TfpArmHands *entry, bool planted) {
  evaluate_all(RIG);
  evaluate_all(GUN);
  tfp_arm_drive_set_rest(at, TFP_ARM_REST_STAND, 0);
  const bool put_back = tfp_arm_drive_render(WORLD, true);
  TfpArmHands rows[2];
  CHECK(tfp_arm_drive_hand_take(rows, 2) == 2 && rows[1].written && rows[1].planted == planted);
  if (put_back) tfp_arm_drive_after_render();
  if (entry) *entry = rows[0];
  return rows[1];
}

static TfpArmHands planted_draw_pair(uint64_t at, TfpArmHands *entry) { return hand_draw_pair(at, entry, true); }

static TfpArmHands planted_draw(uint64_t at) { return planted_draw_pair(at, NULL); }

static float hand_trace_gap(const float a[3], const float b[3]) {
  const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
  return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void test_planted_carry(void) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);
  CHECK(planted_draw(1000).right_plant == 0);
  CHECK(planted_draw(1080).left_plant == 0);
  planted_draw(1160);
  TfpGraftLocal left = game_locals[13];
  left.position[1] += .013f;
  put(locals_of(RIG) + 64 * 13, &left, 64);
  CHECK(planted_draw(1240).left_plant == 0);
  const TfpArmHands still_drawing = planted_draw(1400);
  CHECK(still_drawing.left_plant == 0 && still_drawing.right_plant > .5f && still_drawing.right_plant < .6f);
  planted_draw(1500);
  planted_draw(1620);
  const TfpArmHands idle = planted_draw(1720);
  CHECK(idle.left_plant == 1 && idle.right_plant == 1);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, false);

  TfpGraftLocal receiver = game_locals[TFP_GRAFT_RIG_SOCKET];
  receiver.position[0] += .029f;
  left.position[1] += .016f;
  put(locals_of(RIG) + 64 * TFP_GRAFT_RIG_SOCKET, &receiver, 64);
  put(locals_of(RIG) + 64 * 13, &left, 64);
  const TfpArmHands walk = planted_draw(1760);
  CHECK(walk.left_plant == 1 && walk.right_plant == 1);
  CHECK(hand_trace_gap(idle.receiver, walk.receiver) > .02f);
  CHECK(hand_trace_gap(idle.left_wrist, walk.left_wrist) < 1e-4f);
  CHECK(hand_trace_gap(idle.right_wrist, walk.right_wrist) < 1e-4f);

  left.position[1] += .18f;
  put(locals_of(RIG) + 64 * 13, &left, 64);
  const TfpArmHands reach = planted_draw(1880);
  CHECK(reach.left_plant == 0 && reach.right_plant == 1);
  CHECK(hand_trace_gap(walk.left_wrist, reach.left_wrist) > .15f);
  CHECK(hand_trace_gap(walk.right_wrist, reach.right_wrist) < 1e-4f);
  put(locals_of(RIG) + 64 * TFP_GRAFT_RIG_SOCKET, &game_locals[TFP_GRAFT_RIG_SOCKET], 64);
  reload_flag(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  const TfpArmHands reload = planted_draw(2000);
  CHECK(reload.left_plant == 0 && reload.right_plant == 1);
  CHECK(hand_trace_gap(idle.right_wrist, reload.right_wrist) < 1e-4f);

  TfpGraftLocal trigger = game_locals[34];
  trigger.position[1] += .05f;
  put(locals_of(RIG) + 64 * 34, &trigger, 64);
  CHECK(planted_draw(2040).right_plant < 1);
  put(locals_of(RIG) + 64 * 34, &game_locals[34], 64);
  CHECK(planted_draw(2160).right_plant == 0);
  reload_flag(false);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  const float returning = planted_draw(2280).right_plant;
  CHECK(returning > .39f && returning < .41f);
  CHECK(planted_draw(2460).right_plant == 1);
  tfp_arm_drive_set_hold(true);
  CHECK(planted_draw(2580).right_plant == 0);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_body_skin_mount(void) {
  enum { CHEST = 28, SPINE = 21, RIG_CHEST = 59 };
  TfpGraftMatrix body[TFP_GRAFT_BODY_NODES] = {0}, rig[TFP_GRAFT_RIG_NODES] = {0};
  TfpGraftMatrix original[] = {ID, ID, ID, ID, ID}, drawn[5];
  uint8_t mapping[TFP_GRAFT_BODY_NODES];
  memset(mapping, UINT8_MAX, sizeof mapping);
  mapping[CHEST] = RIG_CHEST;
  mapping[SPINE] = TFP_GRAFT_RIG_NODES;
  body[CHEST] = ID;
  body[CHEST].values[12] = 2;
  rig[RIG_CHEST] = ID;
  rig[RIG_CHEST].values[12] = 5;
  original[0].values[12] = 2.25f;
  original[1].values[12] = 2.5f;
  original[1].values[0] = .75f;
  original[2].values[12] = 4;
  const uint32_t links[] = {(CHEST << 16) | 2, 1, (SPINE << 16) | 2, (2 << 16) | 1, 0};
  CHECK(tfp_plant_skin_body_mesh(links, 5, mapping, body, rig, original, drawn));
  CHECK(drawn[0].values[12] == 5.25f && drawn[1].values[12] == 5.5f && drawn[1].values[0] == .75f);
  CHECK(!memcmp(drawn + 2, original + 2, 3 * sizeof *drawn));
  mapping[CHEST] = UINT8_MAX;
  CHECK(!tfp_plant_skin_body_mesh(links, 5, mapping, body, rig, original, drawn));

  fresh();
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_redress_skin(true);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  static TfpArmSkinMesh mesh[TFP_ARM_SKIN_MESHES];
  mesh[1].worlds = worlds_of(BODY_SLEEVE);
  mesh[1].body_piece = BODY_SLEEVE;
  mesh[1].body_links = links_of(BODY_SLEEVE);
  mesh[1].body_node_count = 8;
  const uint64_t binding = tfp_plant_skin_binding(RIG, GUN);
  CHECK(tfp_arm_drive_body_skin_scene(WORLD, binding, worlds_of(RIG), BODY, mesh));
  CHECK(!tfp_arm_drive_body_skin_scene(WORLD + 32, binding, worlds_of(RIG), BODY, mesh));
  CHECK(!tfp_arm_drive_body_skin_scene(WORLD, tfp_plant_skin_binding(RIG, GUN + 1), worlds_of(RIG), BODY, mesh));
  CHECK(!tfp_arm_drive_body_skin_scene(WORLD, binding, worlds_of(RIG) + 64, BODY, mesh));
  reload_flag(true);
  CHECK(!tfp_arm_drive_skin_scene(WORLD) && tfp_arm_drive_body_skin_scene(WORLD, binding, worlds_of(RIG), BODY, mesh));
  reload_flag(false);
  n32(AVATAR + 0x546a70 + 0xdc + 16 * 4, 0);
  CHECK(!tfp_arm_drive_body_skin_scene(WORLD, binding, worlds_of(RIG), BODY, mesh));
  slots(SLEEVE, GLOVE);
  p64(object_of(BODY_SLEEVE) + 0x98, links_of(SLEEVE));
  CHECK(!tfp_arm_drive_body_skin_scene(WORLD, binding, worlds_of(RIG), BODY, mesh));
  p64(object_of(BODY_SLEEVE) + 0x98, links_of(BODY_SLEEVE));
  p64(object_of(BODY_SLEEVE) + 0x1d0, object_of(RIG));
  p64(object_of(BODY_SLEEVE) + 0x78, worlds_of(RIG));
  CHECK(!tfp_arm_drive_body_skin_scene(WORLD, binding, worlds_of(RIG), BODY, mesh));
  tfp_arm_drive_set_redress_skin(false);
}

static void test_planted_skin(void) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);
  for (uint64_t time = 1000; time <= 2000; time += 80) planted_draw(time);
  tfp_arm_drive_set_early_point(true);
  tfp_arm_drive_set_plant_skin(true);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_piece_drop(.07f, 0, 0);
  tfp_arm_drive_set_skin_sink(worlds_of(RIG));
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, false);

  /* Give the game a new left wrist and then stage a socket local that
   * its world transforms have yet to evaluate. */
  TfpGraftLocal local = game_locals[13];
  local.position[1] += .013f;
  put(locals_of(RIG) + 64 * 13, &local, 64);
  evaluate_all(RIG);
  evaluate_all(GUN);
  local = game_locals[TFP_GRAFT_RIG_SOCKET];
  local.position[0] += .029f;
  put(locals_of(RIG) + 64 * TFP_GRAFT_RIG_SOCKET, &local, 64);
  TfpGraftMatrix native[TFP_GRAFT_RIG_NODES], after[TFP_GRAFT_RIG_NODES];
  CHECK(read_fake(&f, worlds_of(RIG), native, sizeof native));
  evaluate_all(GLOVE);
  forget_calls();
  tfp_arm_drive_set_rest(2040, TFP_ARM_REST_STAND, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!sets && !updates);
  CHECK(read_fake(&f, worlds_of(RIG), after, sizeof after) && !memcmp(native, after, sizeof native));
  TfpArmHands rows[2];
  CHECK(tfp_arm_drive_hand_take(rows, 2) == 2 && rows[1].skin && rows[1].right_plant == 1);
  CHECK(!memcmp(rows[0].receiver, rows[1].receiver, sizeof rows[0].receiver));
  const TfpArmSkinFrame *frame = tfp_arm_drive_skin_pose();
  CHECK(frame && frame->rig_worlds == worlds_of(RIG));
  const uint64_t binding = frame->binding;
  CHECK(binding && tfp_arm_drive_skin_scene(WORLD) == binding);
  CHECK(tfp_arm_drive_skin_scene(WORLD + 8) == 0);
  break_snapshot();
  CHECK(tfp_arm_drive_skin_scene(WORLD) == 0);
  mend_snapshot();
  CHECK(tfp_arm_drive_skin_scene(WORLD) == binding);
  /* A different unit on the same first-person rig invalidates the old
   * palette, even when the game reused the weapon entity. */
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  CHECK(tfp_arm_drive_skin_scene(WORLD) == tfp_plant_skin_binding(RIG, GUN2));
  CHECK(tfp_arm_drive_skin_scene(WORLD) != binding);
  gun_is(GUN);
  const TfpSkinEarly *rig = &frame->mesh[0].pose;
  uint8_t carry_mask[TFP_GRAFT_RIG_NODES];
  CHECK(tfp_carry_rig_mask(fl, carry_mask));
  for (unsigned i = 0; i < TFP_GRAFT_RIG_NODES; ++i)
    CHECK(!rig->mask[i] || carry_mask[i]);
  CHECK(!rig->mask[TFP_GRAFT_RIG_ROOT] && !rig->mask[TFP_GRAFT_RIG_SOCKET] && !rig->mask[TFP_GRAFT_RIG_EYE]);
  CHECK(rig->nodes && rig->mask[13]);
  const TfpSkinEarly *glove = NULL;
  for (unsigned i = 1; i < TFP_ARM_SKIN_MESHES; i++)
    if (frame->mesh[i].worlds == worlds_of(GLOVE)) glove = &frame->mesh[i].pose;
  CHECK(glove && glove->mask[0] && !glove->mask[1]);
  CHECK(hand_trace_gap(glove->rel[0].values + 12, rig->rel[13].values + 12) < 1e-5f);
  tfp_arm_drive_after_render();
  CHECK(!sets && !updates);

  /* Entity lookups keep using WORLD while the engine draws a distinct
   * scene. Match the worker's world to the units proven for that draw. */
  const uint64_t render_world = WORLD + 0x1000;
  const uint32_t scene_units[] = {BODY, RIG, GUN, OPTIC, SLEEVE, GLOVE};
  for (unsigned i = 0; i < sizeof scene_units / sizeof *scene_units; i++)
    p64(object_of(scene_units[i]) + 0x18, render_world);
  tfp_arm_drive_set_rest(2056, TFP_ARM_REST_STAND, 0);
  CHECK(!tfp_arm_drive_render(render_world, true) && tfp_arm_drive_skin_pose());
  CHECK(tfp_arm_drive_skin_scene(render_world) == binding && tfp_arm_drive_skin_scene(WORLD) == 0);
  for (unsigned i = 0; i < sizeof scene_units / sizeof *scene_units; i++)
    p64(object_of(scene_units[i]) + 0x18, WORLD);

  reload_flag(true);
  CHECK(tfp_arm_drive_skin_scene(render_world) == 0);
  tfp_arm_drive_set_rest(2080, TFP_ARM_REST_STAND, 0);
  if (tfp_arm_drive_render(WORLD, true)) tfp_arm_drive_after_render();
  CHECK(!tfp_arm_drive_skin_pose());
  tfp_arm_drive_set_plant_skin(false);
  tfp_arm_drive_set_skin_sink(0);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_reload_release(void) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands carry = planted_draw(1840);
  CHECK(!carry.reloading && carry.left_plant == 1 && carry.right_plant == 1);

  TfpGraftLocal reach = game_locals[13];
  reach.position[1] += .045f;
  put(locals_of(RIG) + 64 * 13, &reach, 64);
  reload_flag(true);
  const TfpArmHands start = planted_draw(1860);
  CHECK(start.reloading);
  CHECK(hand_trace_gap(carry.left_wrist, start.left_wrist) < .009f);
  reach.position[1] += .060f;
  put(locals_of(RIG) + 64 * 13, &reach, 64);
  const TfpArmHands next = planted_draw(1880);
  CHECK(next.reloading);
  CHECK(hand_trace_gap(start.left_wrist, next.left_wrist) > .060f);
  CHECK(hand_trace_gap(start.left_wrist, next.left_wrist) < .075f);
  CHECK(hand_trace_gap(carry.right_wrist, next.right_wrist) < 1e-4f);

  /* Cancel a reload before its handoff finished. Finish yielding before
   * taking back the carry pose so the switch cannot jump to its old blend. */
  reload_flag(false);
  reach.position[1] -= .025f;
  put(locals_of(RIG) + 64 * 13, &reach, 64);
  const TfpArmHands cancelled = planted_draw(1900);
  CHECK(!cancelled.reloading && cancelled.left_plant < next.left_plant);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], 64);
  CHECK(planted_draw(1960).left_plant == 0);
  CHECK(planted_draw(2260).left_plant == 1);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_support_reach(void) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands carry = planted_draw(1840);
  CHECK(carry.left_plant == 1 && carry.right_plant == 1);

  TfpGraftLocal reach = game_locals[13];
  for (unsigned i = 1; i <= 3; ++i) {
    reach.position[1] = game_locals[13].position[1] + .006f * i;
    put(locals_of(RIG) + 64 * 13, &reach, 64);
    const TfpArmHands drift = planted_draw(1840 + 40 * i);
    CHECK(drift.left_plant == 1 && hand_trace_gap(carry.left_wrist, drift.left_wrist) < 1e-4f);
  }

  TfpArmHands previous = carry;
  for (unsigned i = 0; i < 23; ++i) {
    reach.position[1] = game_locals[13].position[1] + fminf(.024f + .006f * i, .145f);
    put(locals_of(RIG) + 64 * 13, &reach, 64);
    const TfpArmHands frame = planted_draw(1977 + 17 * i);
    if (i == 3) CHECK(frame.left_plant < 1);
    CHECK(hand_trace_gap(previous.left_wrist, frame.left_wrist) < .020f);
    CHECK(frame.right_plant == 1 && hand_trace_gap(carry.right_wrist, frame.right_wrist) < 1e-4f);
    previous = frame;
  }
  CHECK(previous.left_plant == 0 && fabsf(hand_trace_gap(carry.left_wrist, previous.left_wrist) - .145f) < 1e-4f);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], 64);
  for (uint64_t t = 2390; t <= 2510; t += 40) CHECK(planted_draw(t).left_plant == 0);
  put(locals_of(RIG) + 64 * 13, &reach, 64);
  CHECK(planted_draw(2550).left_plant == 0);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], 64);
  for (uint64_t t = 2590; t <= 2710; t += 40) CHECK(planted_draw(t).left_plant == 0);
  CHECK(planted_draw(2750).left_plant > 0);
  CHECK(planted_draw(3050).left_plant == 1);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_trigger_release(bool one_handed) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);

  /* Two bent arm poses with the same wrist position. The joints rotate
   * in opposite directions when the game twists the wrist off the grip. */
  TfpGraftLocal upper = REST, fore = REST, hand = REST;
  fore.position[0] = hand.position[0] = .28f;
  const TfpGraftLocal held_fore = tfp_graft_bend_z(fore, 90), held_hand = tfp_graft_bend_z(hand, -90);
  put(locals_of(RIG) + 64 * 30, &upper, 64);
  put(locals_of(RIG) + 64 * 32, &held_fore, 64);
  put(locals_of(RIG) + 64 * 34, &held_hand, 64);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands carry = planted_draw(1840);
  CHECK(carry.right_plant == 1);

  upper = tfp_graft_bend_z(upper, 90);
  fore = tfp_graft_bend_z(fore, -90);
  put(locals_of(RIG) + 64 * 30, &upper, 64);
  put(locals_of(RIG) + 64 * 32, &fore, 64);
  put(locals_of(RIG) + 64 * 34, &hand, 64);
  tfp_arm_drive_set_grip(false, one_handed);
  reload_flag(true);
  uint64_t at = 1860;
  TfpArmHands first = planted_draw(at);
  if (!one_handed) {
    /* The seated rifle can reload around a completely planted trigger arm.
     * A sustained wrist offset allows only the elbow to start moving. */
    CHECK(hand_trace_gap(carry.right_elbow, first.right_elbow) < .001f);
    upper.position[2] += .012f;
    put(locals_of(RIG) + 64 * 30, &upper, 64);
    for (unsigned i = 0; i < 3; ++i) {
      at += 20;
      CHECK(hand_trace_gap(carry.right_elbow, planted_draw(at).right_elbow) < .001f);
    }
    at += 20;
    first = planted_draw(at);
  }
  at += one_handed ? 100 : 200;
  const TfpArmHands articulated = planted_draw(at);
  CHECK(first.right_plant == 1 && articulated.right_plant == 1);
  CHECK(hand_trace_gap(carry.right_wrist, articulated.right_wrist) < .001f);
  CHECK(hand_trace_gap(carry.right_elbow, first.right_elbow) < .08f);
  CHECK(hand_trace_gap(carry.right_elbow, articulated.right_elbow) > .35f);
  if (!one_handed) {
    upper.position[2] -= .012f;
    put(locals_of(RIG) + 64 * 30, &upper, 64);
  }
  reload_flag(false);
  at += 120;
  CHECK(hand_trace_gap(carry.right_elbow, planted_draw(at).right_elbow) < .001f);

  tfp_arm_drive_set_grip(false, false);
  hand = tfp_graft_bend_z(hand, 15);
  put(locals_of(RIG) + 64 * 34, &hand, 64);
  reload_flag(true);
  const TfpArmHands began = planted_draw(at + 20);
  CHECK(began.right_plant < 1 && began.right_plant > 0);
  CHECK(hand_trace_gap(carry.right_wrist, began.right_wrist) < .001f);
  CHECK(hand_trace_gap(carry.right_wrist, planted_draw(at + 60).right_wrist) < .001f);
  CHECK(hand_trace_gap(carry.right_wrist, planted_draw(at + 100).right_wrist) < .001f);
  const TfpArmHands released = planted_draw(at + 120);
  CHECK(released.right_plant == 0 && hand_trace_gap(carry.right_wrist, released.right_wrist) < .001f);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_trigger_departure(void) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands carry = planted_draw(1840);
  CHECK(carry.right_plant == 1);

  reload_flag(true);
  TfpGraftLocal shoulder = game_locals[30];
  shoulder.position[0] += .007f;
  put(locals_of(RIG) + 64 * 30, &shoulder, 64);
  CHECK(planted_draw(1873).right_plant == 1);
  shoulder.position[0] += .006f;
  put(locals_of(RIG) + 64 * 30, &shoulder, 64);
  CHECK(planted_draw(1906).right_plant == 1);
  put(locals_of(RIG) + 64 * 30, &game_locals[30], 64);
  CHECK(planted_draw(1939).right_plant == 1);

  /* A fast motion close to the contact limit waits for the ordinary handoff. */
  for (unsigned i = 1; i <= 4; ++i) {
    shoulder.position[0] = game_locals[30].position[0] + .0045f * i;
    put(locals_of(RIG) + 64 * 30, &shoulder, 64);
    CHECK(planted_draw(1939 + 17 * i).right_plant == 1);
  }
  put(locals_of(RIG) + 64 * 30, &game_locals[30], 64);
  CHECK(planted_draw(2024).right_plant == 1);

  /* A gradual departure starts release before the normal contact limit. */
  for (unsigned i = 1; i <= 4; ++i) {
    shoulder.position[0] = game_locals[30].position[0] + .0025f * i;
    put(locals_of(RIG) + 64 * 30, &shoulder, 64);
    const TfpArmHands frame = planted_draw(2024 + 17 * i);
    if (i < 4) CHECK(frame.right_plant == 1);
    else CHECK(frame.right_plant < 1 && frame.right_plant > 0);
  }
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_trigger_cover(float bend) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);

  TfpGraftLocal fore = REST, hand = REST;
  fore.position[0] = hand.position[0] = .28f;
  const TfpGraftLocal held_fore = tfp_graft_bend_z(fore, bend);
  const TfpGraftLocal held_hand = tfp_graft_bend_z(hand, -bend);
  put(locals_of(RIG) + 64 * 30, &REST, 64);
  put(locals_of(RIG) + 64 * 32, &held_fore, 64);
  put(locals_of(RIG) + 64 * 34, &held_hand, 64);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands carry = planted_draw(1840);
  CHECK(carry.left_plant == 1 && carry.right_plant == 1);

  const TfpGraftLocal leaning_upper = tfp_graft_bend_z(REST, bend);
  const TfpGraftLocal leaning_fore = tfp_graft_bend_z(fore, -bend);
  put(locals_of(RIG) + 64 * 30, &leaning_upper, 64);
  put(locals_of(RIG) + 64 * 32, &leaning_fore, 64);
  put(locals_of(RIG) + 64 * 34, &hand, 64);
  CHECK(hand_trace_gap(carry.right_elbow, planted_draw(1860).right_elbow) < .001f);

  TfpGraftLocal reach = game_locals[13];
  reach.position[1] += .100f;
  put(locals_of(RIG) + 64 * 13, &reach, 64);
  const TfpArmHands first = planted_draw(1880);
  const bool extended = bend < 20;
  CHECK(hand_trace_gap(carry.right_elbow, first.right_elbow) < (extended ? .018f : .08f));
  TfpArmHands previous = first;
  for (uint64_t t = 1900; t <= 2360; t += 20) {
    const TfpArmHands leaning = planted_draw(t);
    CHECK(leaning.right_plant == 1 && hand_trace_gap(carry.right_wrist, leaning.right_wrist) < .001f);
    CHECK(hand_trace_gap(previous.right_elbow, leaning.right_elbow) < .070f);
    if (extended) CHECK(hand_trace_gap(carry.right_elbow, leaning.right_elbow) < .018f);
    else if (t >= 2320) CHECK(hand_trace_gap(carry.right_elbow, leaning.right_elbow) > .35f);
    previous = leaning;
  }
  put(locals_of(RIG) + 64 * 13, &game_locals[13], 64);
  for (uint64_t t = 2380; t < 3160; t += 20) planted_draw(t);
  const TfpArmHands home = planted_draw(3160);
  CHECK(home.left_plant == 1 && home.right_plant == 1);
  CHECK(hand_trace_gap(carry.right_elbow, home.right_elbow) < .001f);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_early_cover(uint64_t frame_ms) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set(true, true, 1);

  TfpGraftLocal fore = REST, hand = REST;
  fore.position[0] = hand.position[0] = .28f;
  const TfpGraftLocal held_fore = tfp_graft_bend_z(fore, 90), held_hand = tfp_graft_bend_z(hand, -90);
  put(locals_of(RIG) + 64 * 30, &REST, 64);
  put(locals_of(RIG) + 64 * 32, &held_fore, 64);
  put(locals_of(RIG) + 64 * 34, &held_hand, 64);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands carry = planted_draw(1840);
  CHECK(carry.left_plant == 1 && carry.right_plant == 1);

  /* Both wrists remain in the receiver's frame when the mount turns.
   * The right elbow follows its native change before a support release. */
  const unsigned socket = TFP_GRAFT_RIG_SOCKET;
  const TfpGraftLocal rest = game_locals[socket], turned = tfp_graft_bend_z(rest, 45);
  const TfpGraftMatrix rest_mount = tfp_graft_local_matrix(&rest), turned_mount = tfp_graft_local_matrix(&turned);
  put(locals_of(RIG) + socket * 64, &turned, sizeof turned);
  const TfpGraftLocal leaning_upper = tfp_graft_bend_z(REST, 90);
  TfpGraftLocal root[2] = {game_locals[10], leaning_upper};
  static const unsigned joints[] = {10, 30};
  for (unsigned side = 0; side < 2; ++side) {
    const TfpGraftMatrix original = tfp_graft_local_matrix(&root[side]);
    const TfpGraftMatrix in_mount = tfp_graft_relative(&original, &rest_mount);
    const TfpGraftMatrix posed = tfp_graft_product(&in_mount, &turned_mount);
    tfp_graft_set_local(&root[side], &posed);
    put(locals_of(RIG) + joints[side] * 64, &root[side], sizeof root[side]);
  }
  const TfpGraftLocal leaning_fore = tfp_graft_bend_z(fore, -90);
  put(locals_of(RIG) + 64 * 32, &leaning_fore, 64);
  put(locals_of(RIG) + 64 * 34, &hand, 64);
  TfpArmHands previous = carry;
  for (uint64_t t = 1840 + frame_ms; t <= 2340; t += frame_ms) {
    const TfpArmHands next = planted_draw(t);
    CHECK(next.left_plant == 1 && next.right_plant == 1);
    CHECK(hand_trace_gap(carry.right_wrist, next.right_wrist) < .001f);
    CHECK(hand_trace_gap(previous.right_elbow, next.right_elbow) < .004f * (float)frame_ms);
    previous = next;
  }
  CHECK(hand_trace_gap(carry.right_elbow, previous.right_elbow) > .35f);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_melee(bool cover, bool native_strike) {
  fresh();
  evaluate_all(CAMERA);
  evaluates_rig = evaluates_tree = true;
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_plant_melee(true);
  tfp_arm_drive_set(true, true, 1);
  for (uint64_t t = 1000; t < 1840; t += 40) planted_draw(t);
  const TfpArmHands rest = planted_draw(1840);
  CHECK(rest.left_plant == 1 && rest.right_plant == 1 && !rest.melee);

  enum { TORSO = 28, SOCKET = 84 };
  TfpGraftMatrix torso = body_now[TORSO], weapon = body_now[SOCKET];
  torso.values[12] += .40f;
  weapon.values[12] += .40f;
  put(worlds_of(BODY) + 64 * TORSO, &torso, sizeof torso);
  put(worlds_of(BODY) + 64 * SOCKET, &weapon, sizeof weapon);
  CHECK(!planted_draw(1880).melee); /* a whole-body move */

  const TfpGraftMatrix turn = {.values = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, .40f, 0, 0, 1}};
  const TfpGraftMatrix strike = tfp_graft_product(&turn, &weapon);
  put(worlds_of(BODY) + 64 * SOCKET, &strike, sizeof strike);
  CHECK(!tfp_arm_drive_native_melee(102, 1912)); /* another avatar's action */
  if (native_strike) CHECK(tfp_arm_drive_native_melee(101, 1912));
  if (!native_strike) {
    const TfpArmHands movement = planted_draw(1920);
    CHECK(!movement.melee && movement.left_plant == 1 && movement.right_plant == 1);
    CHECK(hand_trace_gap(rest.receiver, movement.receiver) < 1e-4f);
    tfp_arm_drive_set_plant_melee(false);
    tfp_arm_drive_set_hand_trace(false);
    return;
  }
  if (cover) {
    TfpGraftLocal contact = tfp_graft_bend_z(game_locals[TFP_GRAFT_RIG_SOCKET], 2.0f);
    contact.position[1] += .006f;
    put(locals_of(RIG) + 64 * TFP_GRAFT_RIG_SOCKET, &contact, 64);
    evaluate_all(RIG);
    evaluate_all(GUN);
    const TfpArmHands at_cover = planted_draw(1920);
    CHECK(!at_cover.melee);
    CHECK(at_cover.left_plant == 1 && at_cover.right_plant == 1);
    CHECK(hand_trace_gap(rest.right_wrist, at_cover.right_wrist) < 1e-4f);
    tfp_arm_drive_set_plant_melee(false);
    tfp_arm_drive_set_hand_trace(false);
    return;
  }
  const TfpArmHands swung = planted_draw(1920);
  CHECK(swung.melee && hand_trace_gap(rest.receiver, swung.receiver) > .02f);
  CHECK(hand_trace_gap(rest.left_wrist, swung.left_wrist) < 1e-4f);
  CHECK(hand_trace_gap(rest.right_wrist, swung.right_wrist) < 1e-4f);
  CHECK(rig_is_games());
  const TfpArmHands repeated_tick = planted_draw(1920);
  CHECK(repeated_tick.melee && hand_trace_gap(swung.receiver, repeated_tick.receiver) < 1e-4f);

  put(worlds_of(BODY) + 64 * SOCKET, &weapon, sizeof weapon);
  for (uint64_t t = 1960; t <= 2360; t += 40) planted_draw(t);
  const TfpArmHands back = planted_draw(2400);
  CHECK(!back.melee && hand_trace_gap(rest.receiver, back.receiver) < 1e-4f);
  TfpGraftLocal broken = game_locals[10];
  for (unsigned k = 0; k < 3; ++k) broken.basis[k] *= 2;
  put(locals_of(RIG) + 64 * 10, &broken, sizeof broken);
  put(worlds_of(BODY) + 64 * SOCKET, &strike, sizeof strike);
  evaluate_all(RIG);
  evaluate_all(GUN);
  CHECK(tfp_arm_drive_native_melee(101, 2430));
  tfp_arm_drive_set_rest(2440, TFP_ARM_REST_STAND, 0);
  const TfpArmDriveStats before = stats();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(stats().frames == before.frames + 1 && stats().joints == before.joints);
  tfp_arm_drive_set_plant_melee(false);
  tfp_arm_drive_set_hand_trace(false);
}

static bool fitted_raise_limited(uint64_t at, bool planted, bool align_grip) {
  if (planted || align_grip) return hand_draw_pair(at, NULL, planted).raise_anchor_limited;
  /* With both options off the draw leaves the game pose alone. */
  evaluate_all(RIG);
  evaluate_all(GUN);
  tfp_arm_drive_set_rest(at, TFP_ARM_REST_STAND, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  TfpArmHands sample;
  CHECK(!tfp_arm_drive_hand_take(&sample, 1));
  return false;
}

/* The rifle releases before the sidearm appears, so the sidearm can skip
 * the fitted reach. Drawing the same rifle again still needs a fresh reach. */
static void test_fitted_rifle_reselect(bool planted, bool align_grip) {
  float ahead[3];
  forward_of_socket(.085f, 0, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  TfpGraftMatrix camera, shoulder;
  CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 10, &shoulder, sizeof shoulder));
  const TfpGraftMatrix local = tfp_graft_relative(&shoulder, &camera);
  const double anchor[] = {local.values[12] + .1, local.values[13], local.values[14]};
  tfp_arm_drive_set(planted, true, 1);
  if (!planted) {
    tfp_arm_drive_set_visible_hand(true);
    tfp_arm_drive_set_game_ik_alone(true);
  }
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_fitted_reload_return(true);
  tfp_arm_drive_set_grip(align_grip, false);
  tfp_arm_drive_set_anchor(true, true, anchor, NULL);
  tfp_arm_drive_set_reach_shoulder(anchor);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);
  uint64_t now = 1000;
  unsigned acquired = 0, reacquired = 0;
  for (unsigned i = 0; i < 36; ++i) acquired += fitted_raise_limited(now += 33, planted, align_grip);
  tfp_arm_drive_set_hold(true);
  for (unsigned i = 0; i < 30; ++i) fitted_raise_limited(now += 33, planted, align_grip);
  make_unit(GUN2, 4, object_of(RIG), (8u << 16) | 2);
  gun_is(GUN2);
  tfp_arm_drive_set_grip(align_grip, true);
  for (unsigned i = 0; i < 20; ++i)
    CHECK(!fitted_raise_limited(now += 33, planted, align_grip));
  gun_is(GUN);
  tfp_arm_drive_set_hold(false);
  tfp_arm_drive_set_grip(align_grip, false);
  for (unsigned i = 0; i < 36; ++i) reacquired += fitted_raise_limited(now += 33, planted, align_grip);
  CHECK((acquired != 0) == align_grip);
  CHECK((reacquired != 0) == align_grip);
  for (unsigned i = 0; i < 6; ++i)
    CHECK(!fitted_raise_limited(now += 33, planted, align_grip));
  tfp_arm_drive_set_reach_shoulder(NULL);
  tfp_arm_drive_set_fitted_reload_return(false);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_fitted_skin(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);
  for (uint64_t now = 1000; now < 2800; now += 16) planted_draw(now);
  CHECK(planted_draw(2800).left_plant == 1);
  tfp_arm_drive_set_early_point(true);
  tfp_arm_drive_set_plant_skin(true);
  tfp_arm_drive_set_skin_sink(worlds_of(RIG));
  CHECK(!planted_draw(2816).skin);
  tfp_arm_drive_set_fitted_skin(true, true);
  CHECK(planted_draw(2832).skin);
  vis_take();

  TfpGraftLocal grip;
  CHECK(read_fake(&f, locals_of(FOREGRIP) + 64, &grip, sizeof grip));
  grip.position[0] += .000035f;
  put(locals_of(FOREGRIP) + 64, &grip, sizeof grip);
  evaluate_all(FOREGRIP);
  forget_calls();
  const TfpArmHands settled = planted_draw(2848);
  CHECK(settled.skin && settled.has_reach && settled.left_plant == 1 && !sets && !updates);
  CHECK(hand_trace_gap(settled.left_wrist, settled.grip_target) < .001f);
  /* Scene workers see the aim button before the first evaluated shoulder pose. */
  const uintptr_t flags = AVATAR + FP_AVATAR_FLAGS;
  put(flags + 10, (uint8_t[]){4}, 1);
  put(flags + 15, (uint8_t[]){32}, 1);
  CHECK(tfp_arm_drive_skin_scene(WORLD) == tfp_plant_skin_binding(RIG, GUN));
  reload_flag(true);
  CHECK(!tfp_arm_drive_skin_scene(WORLD));
  reload_flag(false);
  put(flags + 10, (uint8_t[]){0}, 1);
  put(flags + 15, (uint8_t[]){0}, 1);
  const TfpArmDriveVisible skin = vis_take();
  CHECK(skin.skin_frames == 1 && skin.hand[TFP_ARM_VIS_ENTRY].n == 1);
  CHECK(!skin.hand[TFP_ARM_VIS_WRITTEN].n && !skin.hand[TFP_ARM_VIS_DRAWN].n);
  CHECK(!skin.glove[TFP_ARM_VIS_WRITTEN].n && !skin.glove[TFP_ARM_VIS_DRAWN].n && !skin.has_camera);
  CHECK(strstr(tfp_arm_drive_visible_line(&skin, 0), "skipped post-entry on 1 skin frames"));
  CHECK(strstr(tfp_arm_drive_visible_line(&skin, 0), "post-entry pose uses the skin palette"));

  const unsigned socket = TFP_GRAFT_RIG_SOCKET;
  TfpGraftLocal pending = game_locals[socket];
  pending.position[0] += .029f;
  put(locals_of(RIG) + 64 * socket, &pending, sizeof pending);
  tfp_arm_drive_set_rest(2856, TFP_ARM_REST_STAND, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  TfpArmHands trace[2];
  CHECK(tfp_arm_drive_hand_take(trace, 2) == 2 && trace[1].skin && trace[1].has_reach);
  CHECK(!sets && !updates);
  CHECK(hand_trace_gap(trace[1].left_wrist, trace[1].grip_target) < .001f);
  put(locals_of(RIG) + 64 * socket, &game_locals[socket], sizeof pending);

  grip.position[0] += .003f;
  put(locals_of(FOREGRIP) + 64, &grip, sizeof grip);
  evaluate_all(FOREGRIP);
  forget_calls();
  CHECK(!planted_draw(2864).skin);
  bool set_ik = false;
  for (unsigned i = 0; i < call_count; i++)
    set_ik |= calls[i].unit == GUN && !calls[i].update;
  CHECK(set_ik);
  CHECK(planted_draw(2880).skin);
  tfp_arm_drive_set_fitted_skin(false, false);
  tfp_arm_drive_set_plant_skin(false);
  tfp_arm_drive_set_skin_sink(0);
  tfp_arm_drive_set_hand_trace(false);
}

/* Sample the displayed palm in foregrip space before render restoration. */
static void planted_palm_draw(uint64_t at, double palm[3]) {
  evaluate_all(RIG);
  evaluate_all(GUN);
  tfp_arm_drive_set_rest(at, TFP_ARM_REST_STAND, 0);
  const bool restore = tfp_arm_drive_render(WORLD, true);
  TfpArmHands rows[2];
  CHECK(tfp_arm_drive_hand_take(rows, 2) == 2 && rows[1].written && rows[1].has_reach);
  TfpGraftMatrix hand, grip;
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 13, &hand, sizeof hand));
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, sizeof grip));
  const TfpGraftMatrix in_grip = tfp_graft_relative(&hand, &grip);
  for (unsigned j = 0; j < 3; ++j) {
    palm[j] = in_grip.values[12 + j];
    for (unsigned i = 0; i < 3; ++i) palm[j] += tfp_gf_handle_at[i] * in_grip.values[4 * i + j];
  }
  if (restore) tfp_arm_drive_after_render();
}

static void test_planted_fitted_contact(bool enabled) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_reach_style(TFP_REACH_POLE_FIXED, true, false);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_fitted_plant(enabled);
  for (uint64_t now = 1000; now < 2800; now += 16) planted_draw(now);
  const TfpArmHands held = planted_draw(2800);
  CHECK(held.left_plant == 1 && held.has_reach);

  /* Move the native elbow while the grip's attachment node stays fixed.
   * The fixed hold keeps its wrist target on the grip. The legacy path
   * turns the wrist around the handle and eventually releases. */
  float target_travel = 0, wrist_travel = 0, minimum_share = 1;
  for (unsigned i = 1; i <= 30; ++i) {
    TfpGraftLocal shoulder = game_locals[10];
    shoulder.position[0] += fminf(.025f * i, .175f);
    put(locals_of(RIG) + 64 * 10, &shoulder, sizeof shoulder);
    const TfpArmHands frame = planted_draw(2800 + 16 * i);
    CHECK(frame.has_reach && frame.right_plant == 1);
    CHECK(hand_trace_gap(held.grip_node, frame.grip_node) < .001f);
    target_travel = fmaxf(target_travel, hand_trace_gap(held.grip_target, frame.grip_target));
    wrist_travel = fmaxf(wrist_travel, hand_trace_gap(held.left_wrist, frame.left_wrist));
    minimum_share = fminf(minimum_share, frame.left_plant);
  }
  CHECK(enabled ? target_travel < .001f : target_travel > .030f);
  CHECK(enabled ? minimum_share == 1 && wrist_travel < .001f : minimum_share == 0 && wrist_travel > .030f);
  if (enabled) {
    TfpGraftLocal away = game_locals[13];
    away.position[1] += .55f;
    put(locals_of(RIG) + 64 * 13, &away, sizeof away);
    CHECK(!planted_draw(3296).has_reach);
    CHECK(planted_draw(3552).left_plant == 0);
    put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof game_locals[13]);
    put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof game_locals[10]);
    for (uint64_t now = 3568; now < 4640; now += 16) planted_draw(now);
    const TfpArmHands standing = planted_draw(4640);
    CHECK(standing.left_plant == 1);

    /* Keep the same palm contact while the fitted grip moves through aim entry. */
    double seated[3];
    planted_palm_draw(4648, seated);
    TfpGraftLocal fit;
    CHECK(read_fake(&f, locals_of(FOREGRIP) + 64, &fit, sizeof fit));
    const TfpGraftLocal original_fit = fit;
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
    tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
    for (uint64_t t = 4656; t <= 4800; t += 16) {
      fit.position[0] += .004f;
      put(locals_of(FOREGRIP) + 64, &fit, sizeof fit);
      evaluate_all(FOREGRIP);
      double palm[3], delta[3];
      planted_palm_draw(t, palm);
      tfp_og_sub(palm, seated, delta);
      CHECK(tfp_og_len(delta) < .001);
    }
    put(locals_of(FOREGRIP) + 64, &original_fit, sizeof original_fit);
    evaluate_all(FOREGRIP);
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
    tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
    for (uint64_t t = 4816; t <= 6240; t += 16) planted_draw(t);

    tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
    tfp_arm_drive_set_sprinting(true);
    const TfpArmHands sprint = planted_draw(6256);
    CHECK(sprint.left_plant == 1 && sprint.right_plant == 1 && sprint.has_reach);
    CHECK(hand_trace_gap(standing.left_elbow, sprint.left_elbow) < .001f);
    reload_flag(true);
    const TfpArmHands released = planted_draw(6272);
    CHECK(released.left_plant < 1 && !released.has_reach);
    reload_flag(false);
    tfp_arm_drive_set_sprinting(false);
  }
  tfp_arm_drive_set_fitted_plant(true);
  tfp_arm_drive_set_hand_trace(false);
}

typedef enum {
  RELOAD_STANDARD, RELOAD_BR14_TACTICAL_ARMS_OFF, RELOAD_BR14_TACTICAL, RELOAD_BR14_EMPTY, RELOAD_BR14_EMPTY_ELBOW, RELOAD_PENETRATOR_EMPTY,
  RELOAD_LIBERATOR_AIM_ENTRY_ARMS_OFF, RELOAD_LIBERATOR_TACTICAL, RELOAD_LIBERATOR_ELBOW, RELOAD_LIBERATOR_EARLY_EXIT, RELOAD_LIBERATOR_EMPTY, RELOAD_LIBERATOR_EMPTY_ARMS_OFF, RELOAD_ERUPTOR_BRACE, RELOAD_ERUPTOR_TACTICAL, RELOAD_ERUPTOR_ALREADY_REACHING, RELOAD_OTHER_DESCRIPTOR
} ReloadFixture;

static const uintptr_t reload_feed = 0x9002b0000ULL, reload_reserve = 0x9002c0000ULL;
static void set_reload_ammo(const TfpSnapshot *snapshot, unsigned rounds, bool chambered) {
  const uintptr_t ammo = 0x900280000ULL, maps = 0x900290000ULL, descriptors = 0x9002a0000ULL;
  p64(memory.game + 0x3326648, ammo);
  p64(ammo + 0x20, maps), n32(ammo + 0x28, 1), n32(ammo + 0x2c, UINT32_MAX), n32(ammo + 0x30, 1);
  n32(maps, snapshot->weapon), n32(maps + 4, 0);
  p64(ammo + 0x38, descriptors), p64(descriptors, snapshot->weapon_component_descriptor);
  p64(ammo + 0x48, reload_feed), p64(ammo + 0x50, reload_reserve);
  block(reload_feed, 16), block(reload_reserve, 12);
  n32(reload_feed, rounds), n32(reload_reserve + 4, rounds);
  n32(reload_feed + 8, chambered ? 135 : 0);
}

static void test_eruptor_reload_during_raise(bool steady, unsigned magazine_rounds, bool chambered, bool shoulder_aim) {
  float ahead[3];
  forward_of_socket(-.265f, 0, ahead);
  visible_world(ahead, true);
  TfpGraftMatrix grip_root, grip_node, camera, shoulder;
  CHECK(read_fake(&f, worlds_of(FOREGRIP), &grip_root, sizeof grip_root));
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &grip_node, sizeof grip_node));
  make_unit(FOREGRIP, 13, object_of(GUN), (1u << 16) | 2);
  p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
  n32(names_of(FOREGRIP) + 4 * 2, UINT32_C(0xc4a53c5e));
  n32(names_of(FOREGRIP) + 4 * 8, GRIP_NAME_T);
  n32(names_of(FOREGRIP) + 4 * 12, UINT32_C(0x3b086ad5));
  put(worlds_of(FOREGRIP), &grip_root, sizeof grip_root);
  put(worlds_of(FOREGRIP) + 8 * 64, &grip_node, sizeof grip_node);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 13);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 10, &shoulder, sizeof shoulder));
  const TfpGraftMatrix local = tfp_graft_relative(&shoulder, &camera);
  const double anchor[] = {local.values[12] + .1, local.values[13], local.values[14]};

  TfpSnapshot snapshot;
  CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &snapshot, NULL, 0) && snapshot.weapon_unit == GUN);
  const uint64_t eruptor = UINT64_C(0xb6aff2195568767f);
  p64(object_of(GUN) + 0x358, UINT64_C(0x80f1a156d9fa1e36));
  p64(WORLD + FP_ENTITY_ROWS + 24, eruptor);
  p64(snapshot.weapon_component_descriptor, eruptor);
  set_reload_ammo(&snapshot, magazine_rounds, chambered);

  tfp_arm_drive_set(steady, true, 1);
  if (!steady) {
    tfp_arm_drive_set_visible_hand(true);
    tfp_arm_drive_set_game_ik_alone(true);
  }
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_fitted_reload_return(true);
  tfp_arm_drive_set_anchor(true, true, anchor, NULL);
  tfp_arm_drive_set_reach_shoulder(anchor);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);

  if (shoulder_aim) {
    put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){4}, 1);
    put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){32}, 1);
    CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &snapshot, NULL, 0) && snapshot.shoulder_aim);
    tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  }
  uint64_t now = 1000;
  TfpArmHands raising = hand_draw_pair(now, NULL, steady);
  for (unsigned i = 0; i < 4; ++i) raising = hand_draw_pair(now += 16, NULL, steady);
  CHECK(raising.raise_anchor_limited && raising.has_reach);
  CHECK(hand_trace_gap(raising.left_wrist, raising.grip_target) > .01f);
  reload_flag(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  TfpArmHands reload = hand_draw_pair(now += 16, NULL, steady);
  CHECK(reload.reloading && reload.has_reach && reload.raise_anchor_limited);
  CHECK(hand_trace_gap(raising.left_wrist, reload.left_wrist) < .04f);
  for (unsigned i = 0; i < 40; ++i) reload = hand_draw_pair(now += 16, NULL, steady);
  CHECK(reload.has_reach && hand_trace_gap(reload.left_wrist, reload.grip_target) < .002f);
  if (shoulder_aim) {
    /* The palm is already fixed to the grip when the camera asks the
     * shoulder to move. Keep the grip pinned while the shoulder follows. */
    const double shifted_anchor[] = {anchor[0] + .06, anchor[1], anchor[2]};
    tfp_arm_drive_set_reach_shoulder(shifted_anchor);
    TfpArmHands changed = hand_draw_pair(now += 16, NULL, steady);
    CHECK(changed.has_reach && changed.raise_anchor_limited);
    for (unsigned i = 0; i < 14; ++i) {
      CHECK(hand_trace_gap(changed.left_wrist, changed.grip_target) < .002f);
      changed = hand_draw_pair(now += 16, NULL, steady);
    }
    CHECK(changed.has_reach && !changed.raise_anchor_limited);
  }
  if (!chambered && !magazine_rounds) {
    set_reload_ammo(&snapshot, 4, false);
    reload = hand_draw_pair(now += 16, NULL, steady);
    CHECK(reload.has_reach && hand_trace_gap(reload.left_wrist, reload.grip_target) < .002f);
  }
  if (!chambered) {
    set_reload_ammo(&snapshot, 4, true);
    reload = hand_draw_pair(now += 16, NULL, steady);
    CHECK(reload.has_reach && hand_trace_gap(reload.left_wrist, reload.grip_target) < .002f);
  }
  TfpGraftLocal away = game_locals[13];
  away.position[1] += .48f;
  put(locals_of(RIG) + 64 * 13, &away, sizeof away);
  CHECK(!hand_draw_pair(now += 16, NULL, steady).has_reach);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof away);
  CHECK(!hand_draw_pair(now += 16, NULL, steady).has_reach);
  reload_flag(false);
  tfp_arm_drive_set_reach_shoulder(NULL);
  tfp_arm_drive_set_fitted_reload_return(false);
  tfp_arm_drive_set_hand_trace(false);
}

/* The last round can fire between the last idle render and the first
 * reload render. Rechambering during insertion cannot change that reload. */
static void test_magazine_lift_chamber_at_entry(bool extended, bool start_aimed, bool end_aimed) {
  fresh();
  TfpSnapshot snapshot;
  CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &snapshot, NULL, 0));
  const uint64_t liberator_id = UINT64_C(0x968211c0033dce64);
  p64(object_of(GUN) + 0x358, liberator_id);
  const uint64_t weapon = extended ? UINT64_C(0x43cb1033961a2276) : liberator_id;
  p64(snapshot.weapon_component_descriptor, weapon);
  p64(WORLD + FP_ENTITY_ROWS + 24, weapon);
  p64(memory.game + 0x346bfa0, WORLD);
  make_unit(FOREGRIP, 13, object_of(GUN), 2);
  n32(names_of(FOREGRIP) + 8, UINT32_C(0xc4a53c5e));
  n32(names_of(FOREGRIP) + 48, UINT32_C(0x3b086ad5));
  const uint32_t magazines[] = {OPTIC, LOOSE_GRIP};
  for (unsigned i = 0; i < 2; ++i) {
    make_unit(magazines[i], 18, object_of(GUN), 2);
    n32(names_of(magazines[i]) + 8, extended ? UINT32_C(0x04534db9) : UINT32_C(0x81d6f519));
    n32(names_of(magazines[i]) + 4 * (extended ? 6 : 9), UINT32_C(0xbccf91e5));
    n32(names_of(magazines[i]) + 68, UINT32_C(0x2737dd24));
  }
  TfpCarryNativePool pool = {.generation = 3};
  const TfpCarryNativeScene scene = {.pool = &pool};
  p64(WORLD + TFP_SKIN_WORLD_SCENE, (uintptr_t)&scene);
  pool.first.allocator = pool.last.allocator = &pool;
  pool.first.reader = pool.first.tail = &pool.first.first;
  pool.last.reader = pool.last.tail = &pool.last.first;
  n32(object_of(GUN) + 0x64, GUN);
  n32(object_of(RIG) + 0x64, RIG);
  const unsigned body_joint = extended ? 6 : 9;
  TfpGraftMatrix wrist = rig_world[13];
  wrist.values[14] = 1.f; /* the raised magazine is outside the seating blend */
  put(worlds_of(RIG) + 13 * 64, &wrist, sizeof wrist);
  TfpGraftMatrix raised = ID;
  raised.values[14] += .25f;
  put(worlds_of(LOOSE_GRIP) + 64 * body_joint, &raised, sizeof raised);
  _Alignas(16) uint8_t packet[4096];
  TfpSkinMessage skin = carry_test_message(&pool.last, packet, LOOSE_GRIP, 18);
  uint8_t native[18 * TFP_SKIN_MATRIX];
  memcpy(native, skin.matrices, sizeof native);
  p64(object_of(GUN) + 0x1d8, object_of(FOREGRIP));
  for (unsigned chambered = 0; chambered <= 1; ++chambered) {
    tfp_arm_drive_set_magazine_lift(true, NULL);
    put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){start_aimed ? 4 : 0}, 1);
    put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){start_aimed ? 32 : 0}, 1);
    reload_flag(false);
    p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
    set_reload_ammo(&snapshot, 1, true);
    CHECK(tfp_arm_drive_carry_pool(WORLD, 100, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    set_reload_ammo(&snapshot, chambered, chambered != 0);
    reload_flag(true);
    CHECK(tfp_arm_drive_carry_pool(WORLD, 116, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){end_aimed ? 4 : 0}, 1);
    put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){end_aimed ? 34 : 2}, 1);
    p64(object_of(FOREGRIP) + 0x1e0, object_of(LOOSE_GRIP));
    set_reload_ammo(&snapshot, 30, true);
    CHECK(tfp_arm_drive_carry_pool(WORLD, 132, carry_unexpected_append, NULL) ==
          (chambered ? TFP_CARRY_TRIAL_APPLIED : TFP_CARRY_TRIAL_IDLE));
    CHECK((memcmp(native, skin.matrices, sizeof native) != 0) == (chambered != 0));
    TfpGraftMatrix actual = vault_world(LOOSE_GRIP, body_joint);
    CHECK(!memcmp(&actual, &raised, sizeof raised));
    if (chambered) {
      /* Each hip pickup rotates about the contact with its own body fit. */
      const float standard_axes[3][3] = {
        {.99984797f,-.00129222f,.01738846f}, {-.00129222f,.98901614f,.14780190f}, {-.01738846f,-.14780190f,.98886412f}
      };
      const float extended_axes[3][3] = {
        {.98586190f,.04784043f,.16058522f}, {-.07322079f,.98502953f,.15606261f}, {-.15071508f,-.16561436f,.97460600f}
      };
      const float standard_offset[3] = {.001f, .002f, .0035f};
      const float extended_offset[3] = {.0096f, .0015f, .0063f};
      const float (*axes)[3] = extended ? extended_axes : standard_axes;
      const float *offset = extended ? extended_offset : standard_offset;
      float matrix[12];
      const float contact[3] = {-.048748f, -.054618f, -.149569f};
      uint64_t now = 132;
      if (extended) {
        /* The extended pickup keeps the baseline grasp before its carry fit. */
        memcpy(matrix, skin.matrices + body_joint * TFP_SKIN_MATRIX, sizeof matrix);
        for (unsigned axis = 0; axis < 3; ++axis) {
          for (unsigned j = 0; j < 3; ++j)
            CHECK(fabsf(matrix[4 * axis + j] - raised.values[4 * j + axis]) < .00001f);
          CHECK(fabsf(matrix[4 * axis + 3] + contact[axis] - wrist.values[12 + axis]) < .00001f);
        }
        CHECK(tfp_arm_drive_carry_pool(WORLD, now + 140, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
        memcpy(matrix, skin.matrices + body_joint * TFP_SKIN_MATRIX, sizeof matrix);
        for (unsigned axis = 0; axis < 3; ++axis) {
          float grip = matrix[4 * axis + 3];
          for (unsigned j = 0; j < 3; ++j) grip += matrix[4 * axis + j] * contact[j];
          CHECK(fabsf(grip - wrist.values[12 + axis] - offset[axis] * .5f) < .00001f);
        }
        now += 190;
        CHECK(tfp_arm_drive_carry_pool(WORLD, now, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
      }
      memcpy(matrix, skin.matrices + body_joint * TFP_SKIN_MATRIX, sizeof matrix);
      for (unsigned axis = 0; axis < 3; ++axis) {
        float grip = matrix[4 * axis + 3];
        for (unsigned j = 0; j < 3; ++j) {
          CHECK(fabsf(matrix[4 * axis + j] - axes[j][axis]) < .00001f);
          grip += matrix[4 * axis + j] * contact[j];
        }
        CHECK(fabsf(grip - wrist.values[12 + axis] - offset[axis]) < .00001f);
      }
      /* Once fully seated, no further replacement motion is applied for
       * this reload, even if the game updates the same graph again. */
      put(worlds_of(LOOSE_GRIP) + 64 * body_joint, &ID, sizeof ID);
      CHECK(tfp_arm_drive_carry_pool(WORLD, now + 16, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
      uint8_t packed[TFP_SKIN_MATRIX];
      tfp_skin_pack_world(packed, (const uint8_t *)&ID);
      CHECK(!memcmp(packed, skin.matrices + body_joint * TFP_SKIN_MATRIX, sizeof packed));
      put(worlds_of(LOOSE_GRIP) + 64 * body_joint, &raised, sizeof raised);
      CHECK(tfp_arm_drive_carry_pool(WORLD, now + 32, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    }
  }
  /* A native scope can take over after the reload has already started.
   * Its replacement palette belongs to that view until this reload ends. */
  tfp_arm_drive_set_magazine_lift(true, NULL);
  reload_flag(false);
  p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
  CHECK(tfp_arm_drive_carry_pool(WORLD, 180, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  reload_flag(true);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 196, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  p64(object_of(FOREGRIP) + 0x1e0, object_of(LOOSE_GRIP));
  put(snapshot.controller + 4, (uint8_t[]){1}, 1);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
  memcpy(skin.matrices, native, sizeof native);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 212, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  put(snapshot.controller + 4, (uint8_t[]){0}, 1);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
  CHECK(tfp_arm_drive_carry_pool(WORLD, 228, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
  CHECK(!memcmp(native, skin.matrices, sizeof native));

  /* A reload that starts in scope can use the same fitted seat after an
   * early scope release. A replacement already handled in scope stays native. */
  for (unsigned late_release = 0; late_release <= 1; ++late_release) {
    tfp_arm_drive_set_magazine_lift(true, NULL);
    reload_flag(false);
    p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
    set_reload_ammo(&snapshot, 1, true);
    put(snapshot.controller + 4, (uint8_t[]){1}, 1);
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
    memcpy(skin.matrices, native, sizeof native);
    CHECK(tfp_arm_drive_carry_pool(WORLD, 240, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    reload_flag(true);
    CHECK(tfp_arm_drive_carry_pool(WORLD, 256, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    if (late_release) p64(object_of(FOREGRIP) + 0x1e0, object_of(LOOSE_GRIP));
    CHECK(tfp_arm_drive_carry_pool(WORLD, 272, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
    CHECK(!memcmp(native, skin.matrices, sizeof native));
    put(snapshot.controller + 4, (uint8_t[]){0}, 1);
    put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
    p64(object_of(FOREGRIP) + 0x1e0, object_of(LOOSE_GRIP));
    CHECK(tfp_arm_drive_carry_pool(WORLD, 288, carry_unexpected_append, NULL) ==
          (late_release ? TFP_CARRY_TRIAL_IDLE : TFP_CARRY_TRIAL_APPLIED));
    CHECK((memcmp(native, skin.matrices, sizeof native) != 0) == !late_release);
    if (!late_release && extended) {
      const float normal_x = wrist.values[12] + .048748f;
      const float remaining[] = {.012f, .006f, 0.f};
      for (unsigned step = 0; step < 3; ++step) {
        if (step)
          CHECK(tfp_arm_drive_carry_pool(WORLD, 288 + step * 60, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_APPLIED);
        float translation_x;
        memcpy(&translation_x, skin.matrices + body_joint * TFP_SKIN_MATRIX + 3 * sizeof(float), sizeof translation_x);
        CHECK(fabsf(translation_x - (normal_x - remaining[step])) < .00005f);
      }
    }
  }
  if (!start_aimed && !end_aimed) {
    /* Returning to the rifle can leave just the chambered round. A
     * transient camera handoff keeps its verified seat for the next reload. */
    for (unsigned scenario = 0; scenario < 3; ++scenario) {
      const bool chambered = scenario != 1;
      const bool reset = scenario == 2;
      tfp_arm_drive_set_magazine_lift(true, NULL);
      reload_flag(false);
      p64(object_of(FOREGRIP) + 0x1e0, object_of(OPTIC));
      set_reload_ammo(&snapshot, 7, true);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 500, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
      reload_flag(true);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 516, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
      p64(object_of(FOREGRIP) + 0x1e0, 0);
      n32(snapshot.controller, 2);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 532, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
      n32(snapshot.controller, 0);
      if (reset) tfp_arm_drive_reset_carry();
      reload_flag(false);
      set_reload_ammo(&snapshot, 0, chambered);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 548, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
      reload_flag(true);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 564, carry_unexpected_append, NULL) == TFP_CARRY_TRIAL_IDLE);
      memcpy(skin.matrices, native, sizeof native);
      p64(object_of(FOREGRIP) + 0x1e0, object_of(LOOSE_GRIP));
      set_reload_ammo(&snapshot, 30, true);
      CHECK(tfp_arm_drive_carry_pool(WORLD, 580, carry_unexpected_append, NULL) ==
            (chambered && !reset ? TFP_CARRY_TRIAL_APPLIED : TFP_CARRY_TRIAL_IDLE));
      CHECK((memcmp(native, skin.matrices, sizeof native) != 0) == (chambered && !reset));
    }
  }
  tfp_arm_drive_set_magazine_lift(false, NULL);
}

static void test_hip_reload_regrip(ReloadFixture fixture) {
  const bool empty_liberator = fixture == RELOAD_LIBERATOR_EMPTY || fixture == RELOAD_LIBERATOR_EMPTY_ARMS_OFF;
  const bool aim_entry = fixture == RELOAD_LIBERATOR_AIM_ENTRY_ARMS_OFF;
  const bool arms_off = aim_entry || fixture == RELOAD_BR14_TACTICAL_ARMS_OFF || fixture == RELOAD_LIBERATOR_EMPTY_ARMS_OFF;
  const bool chambered_eruptor = fixture == RELOAD_ERUPTOR_TACTICAL || fixture == RELOAD_ERUPTOR_ALREADY_REACHING;
  const bool eruptor = fixture == RELOAD_ERUPTOR_BRACE || chambered_eruptor;
  const bool forward_brace = eruptor || fixture == RELOAD_OTHER_DESCRIPTOR;
  float ahead[3];
  /* Keep the long span within this fixture arm's reachable workspace. */
  forward_of_socket(forward_brace ? -.265f : .085f, 0, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  if (forward_brace) CHECK(vis_grip_m() > .25f);
  else CHECK(vis_grip_m() > .055f && vis_grip_m() < .105f);
  tfp_arm_drive_set(!arms_off, true, 1);
  if (arms_off) {
    tfp_arm_drive_set_game_ik_alone(true);
    tfp_arm_drive_set_visible_hand(true);
  }
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_fitted_reload_return(true);
  const bool empty_elbow = fixture == RELOAD_BR14_EMPTY_ELBOW;
  const bool empty = empty_elbow || fixture == RELOAD_BR14_EMPTY || fixture == RELOAD_PENETRATOR_EMPTY ||
                     empty_liberator || fixture == RELOAD_ERUPTOR_BRACE || fixture == RELOAD_OTHER_DESCRIPTOR;
  const bool liberator_elbow = fixture == RELOAD_LIBERATOR_ELBOW;
  const bool liberator_tactical = aim_entry || liberator_elbow || fixture == RELOAD_LIBERATOR_TACTICAL || fixture == RELOAD_LIBERATOR_EARLY_EXIT;
  const bool tactical = fixture == RELOAD_BR14_TACTICAL || liberator_tactical;
  if (fixture != RELOAD_STANDARD) {
    TfpSnapshot snapshot;
    CHECK(tfp_snapshot(&memory, TFP_SNAPSHOT_FULL, &snapshot, NULL, 0) && snapshot.weapon_unit == GUN);
    const uint64_t br14 = UINT64_C(0x5fecab819f96a3e8), ar23 = UINT64_C(0x968211c0033dce64);
    const uint64_t ar23p = UINT64_C(0x43cb1033961a2276);
    const bool penetrator = fixture == RELOAD_PENETRATOR_EMPTY;
    const bool liberator = empty_liberator || liberator_tactical;
    const uint64_t receiver = forward_brace ? UINT64_C(0x80f1a156d9fa1e36) : (penetrator || liberator ? ar23 : br14);
    const uint64_t resource = eruptor ? UINT64_C(0xb6aff2195568767f) : (penetrator ? ar23p : receiver);
    p64(object_of(GUN) + 0x358, receiver);
    p64(WORLD + FP_ENTITY_ROWS + 24, resource);
    p64(snapshot.weapon_component_descriptor, resource);
    set_reload_ammo(&snapshot, chambered_eruptor ? 2 : 0, !empty);
  }
  if (arms_off) {
    for (uint64_t now = 1000; now < 2800; now += 16) hand_draw_pair(now, NULL, false);
    const TfpArmHands carry = hand_draw_pair(2800, NULL, false);
    CHECK(carry.has_reach);
    reload_flag(true);
    const TfpArmHands first = hand_draw_pair(2816, NULL, false);
    CHECK(first.reloading && !first.has_reach && hand_trace_gap(first.left_wrist, carry.left_wrist) < .001f);
    const TfpArmHands second = hand_draw_pair(2832, NULL, false);
    CHECK(hand_trace_gap(first.left_wrist, second.left_wrist) > .001f);
    if (aim_entry) {
      /* Shoulder aim begins while the support hand is on the magazine.
       * This fitting has a settled carry pose and no previous aimed hold. */
      TfpGraftLocal away = game_locals[13];
      away.position[1] += .48f;
      put(locals_of(RIG) + 64 * 13, &away, sizeof away);
      put(AVATAR + FP_AVATAR_FLAGS + 10, (uint8_t[]){4}, 1);
      put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){34}, 1);
      for (uint64_t now = 2848; now < 3168; now += 16)
        CHECK(!hand_draw_pair(now, NULL, false).has_reach);
      put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof away);
      bool guided = false;
      for (uint64_t now = 3168; now < 3408; now += 16) {
        const TfpArmHands frame = hand_draw_pair(now, NULL, false);
        guided |= frame.has_reach && frame.reload_path;
      }
      CHECK(guided);
      reload_flag(false);
      TfpArmHands settled;
      for (uint64_t now = 3408; now <= 3808; now += 16)
        settled = hand_draw_pair(now, NULL, false);
      CHECK(settled.has_reach && hand_trace_gap(settled.left_wrist, settled.grip_target) < .002f);
    }
    reload_flag(false);
    tfp_arm_drive_set_fitted_reload_return(false);
    tfp_arm_drive_set_hand_trace(false);
    return;
  }
  /* Two elbow bends reach the same trigger with the same wrist orientation. */
  TfpGraftLocal trigger_upper = REST, trigger_fore = REST, trigger_wrist = REST;
  if (liberator_elbow || empty_elbow) {
    trigger_fore.position[0] = trigger_wrist.position[0] = .28f;
    const TfpGraftLocal bent = tfp_graft_bend_z(trigger_fore, 90);
    const TfpGraftLocal rest_hand = tfp_graft_bend_z(trigger_wrist, -90);
    put(locals_of(RIG) + 64 * 30, &trigger_upper, 64);
    put(locals_of(RIG) + 64 * 32, &bent, 64);
    put(locals_of(RIG) + 64 * 34, &rest_hand, 64);
  }
  for (uint64_t now = 1000; now < 2800; now += 16) planted_draw(now);
  const TfpArmHands carry = planted_draw(2800);
  CHECK(carry.has_reach);

  reload_flag(true);
  if (liberator_elbow || empty_elbow) {
    trigger_upper = tfp_graft_bend_z(trigger_upper, 90);
    trigger_fore = tfp_graft_bend_z(trigger_fore, -90);
    put(locals_of(RIG) + 64 * 30, &trigger_upper, 64);
    put(locals_of(RIG) + 64 * 32, &trigger_fore, 64);
    put(locals_of(RIG) + 64 * 34, &trigger_wrist, 64);
    TfpArmHands entry, drawn;
    for (uint64_t now = 2816; now <= 3120; now += 16) {
      drawn = planted_draw_pair(now, &entry);
      CHECK(drawn.reloading && drawn.right_plant == 1);
      CHECK(hand_trace_gap(carry.right_wrist, drawn.right_wrist) < .002f);
    }
    CHECK(hand_trace_gap(carry.right_elbow, entry.right_elbow) > .35f);
    CHECK(hand_trace_gap(drawn.right_elbow, entry.right_elbow) < .01f);
    reload_flag(false);
    tfp_arm_drive_set_hand_trace(false);
    return;
  }
  if (forward_brace) {
    const bool supported = eruptor;
    tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
    for (uint64_t now = 2816; now <= 3040; now += 16) {
      if (chambered_eruptor && (now == 2816 || now == 2832 || now == 2880)) {
        /* The trigger wrist leaves its seated pose while the other hand braces. */
        TfpGraftLocal reach = game_locals[30];
        float step = .016f;
        if (now == 2816 && fixture == RELOAD_ERUPTOR_TACTICAL) step = .003f;
        if (now == 2880) step = .040f;
        reach.position[0] += step;
        put(locals_of(RIG) + 64 * 30, &reach, sizeof reach);
      }
      TfpArmHands entry;
      const TfpArmHands frame = planted_draw_pair(now, &entry);
      if (fixture == RELOAD_ERUPTOR_TACTICAL && now == 2816)
        CHECK(frame.right_plant == 1);
      if ((chambered_eruptor && (now == 2832 || now == 2880)) ||
          (fixture == RELOAD_ERUPTOR_ALREADY_REACHING && now == 2816)) {
        CHECK(frame.right_plant > 0 && frame.right_plant < 1);
        CHECK(hand_trace_gap(frame.right_wrist, entry.right_wrist) < .005f);
      }
      CHECK(frame.reloading && frame.has_reach == supported);
      if (supported) CHECK(hand_trace_gap(frame.left_wrist, frame.grip_target) < .001f);
    }
    TfpGraftLocal away = game_locals[13];
    away.position[1] += .48f;
    put(locals_of(RIG) + 64 * 13, &away, sizeof away);
    CHECK(!planted_draw(3056).has_reach);
    put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof away);
    CHECK(!planted_draw(3072).has_reach);
    reload_flag(false);
    tfp_arm_drive_set_hand_trace(false);
    return;
  }
  TfpGraftLocal wrist = game_locals[13];
  wrist.position[1] += .48f;
  const bool seated_start = tactical || empty_liberator;
  if (!seated_start) put(locals_of(RIG) + 64 * 13, &wrist, sizeof wrist);
  for (uint64_t now = 2816; now < 3136; now += 16) {
    if (seated_start && now == 2832) put(locals_of(RIG) + 64 * 13, &wrist, sizeof wrist);
    if (empty || (tactical && now > 2816)) {
      const TfpGraftLocal shoulder = tfp_graft_bend_z(game_locals[10], 45.f * sinf((now - 2816) * .023f));
      put(locals_of(RIG) + 64 * 10, &shoulder, sizeof shoulder);
    }
    if (empty && now == 2976) {
      TfpGraftLocal bolt = game_locals[30];
      bolt.position[0] += .078f;
      put(locals_of(RIG) + 64 * 30, &bolt, sizeof bolt);
    }
    TfpArmHands entry;
    const TfpArmHands drawn = planted_draw_pair(now, &entry);
    CHECK(!drawn.has_reach);
    if (empty && now == 2976) {
      CHECK(drawn.right_plant > 0 && drawn.right_plant < 1);
      CHECK(hand_trace_gap(drawn.right_wrist, entry.right_wrist) < .005f);
    }
    if (seated_start && now == 2816)
      CHECK(hand_trace_gap(drawn.left_wrist, carry.left_wrist) < .001f);
    if ((empty || tactical) && drawn.left_plant == 0)
      CHECK(hand_trace_gap(drawn.left_wrist, entry.left_wrist) < .001f);
  }
  if (empty) put(locals_of(RIG) + 64 * 30, &game_locals[30], sizeof wrist);
  if (empty || tactical) {
    put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof wrist);
  }
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof wrist);
  evaluate_all(RIG), evaluate_all(GUN);

  TfpGraftMatrix native, fitting, fore;
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 13, &native, sizeof native));
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &fitting, sizeof fitting));
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 12, &fore, sizeof fore));
  const float native_gap = hand_trace_gap(native.values + 12, fitting.values + 12);
  CHECK(native_gap > .055f);
  wrist = game_locals[13];
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j)
      wrist.position[i] += .055f * (native.values[12 + j] - fitting.values[12 + j]) * fore.values[4 * i + j] / native_gap;

  uint64_t now = 3136;
  if (tactical) n32(reload_feed + 8, 0);
  if (empty) {
    /* The verified empty reloads pass the fitting during the bolt cycle.
     * Keep the support wrist native through that pass and the time it
     * spends away from its learned carry pose. */
    n32(reload_feed, 29), n32(reload_reserve + 4, 29);
    for (; now < 3200; now += 16) CHECK(!planted_draw(now).has_reach);
    put(locals_of(RIG) + 64 * 13, &wrist, sizeof wrist);
    n32(reload_feed + 8, 135);
    for (; now < 3380; now += 16) CHECK(!planted_draw(now).has_reach);
  }
  put(locals_of(RIG) + 64 * 13, &wrist, sizeof wrist);
  CHECK(!planted_draw(now).has_reach);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof wrist);
  CHECK(!planted_draw(now).has_reach);
  now += 16;
  const TfpArmHands capture = planted_draw(now);
  CHECK(capture.reloading && capture.has_reach && capture.left_plant == 0);
  const float gap = hand_trace_gap(capture.left_wrist, capture.grip_target);
  CHECK(gap > .04f);

  /* The game pulls back during the last part of the reload. This
   * must not pull the displayed hand away as it starts to regrip. */
  put(locals_of(RIG) + 64 * 13, &wrist, sizeof wrist);
  now += 16;
  TfpArmHands reached = planted_draw(now);
  CHECK(reached.has_reach && hand_trace_gap(reached.left_wrist, reached.grip_target) <= gap + .001f);
  if (fixture == RELOAD_LIBERATOR_EARLY_EXIT) {
    /* End the animation while the reach is approaching a previously learned grip. */
    reload_flag(false);
    put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof wrist);
    bool approaching = false;
    for (unsigned draw = 0; draw < 40; ++draw) {
      reached = planted_draw(now += 16);
      CHECK(reached.has_reach);
      if (hand_trace_gap(reached.grip_solved, reached.grip_target) > .001f) {
        approaching = true;
        CHECK(reached.left_plant == 0);
      }
    }
    CHECK(approaching && reached.left_plant == 1);
    CHECK(hand_trace_gap(reached.left_wrist, reached.grip_target) < .001f);
    tfp_arm_drive_set_fitted_reload_return(false);
    tfp_arm_drive_set_hand_trace(false);
    return;
  }
  const uint64_t settle = now + 288;
  for (now += 16; now <= settle; now += 16) reached = planted_draw(now);
  CHECK(reached.reloading && reached.has_reach && hand_trace_gap(reached.left_wrist, reached.grip_target) < .002f);
  reload_flag(false);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof wrist);
  tfp_arm_drive_set_fitted_reload_return(false);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_reload_retained_grip(void) {
  float ahead[3];
  forward_of_socket(.035f, 0, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  CHECK(vis_grip_m() < .055f);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_reach_style(TFP_REACH_POLE_FIXED, true, false);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);
  tfp_arm_drive_set_fitted_reload_return(true);
  for (uint64_t now = 1000; now < 2800; now += 16) planted_draw(now);
  const TfpArmHands carry = planted_draw(2800);
  CHECK(carry.left_plant == 1 && carry.right_plant == 1 && carry.has_reach);

  reload_flag(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  const unsigned trigger_wrist = 34;
  TfpGraftLocal trigger = game_locals[trigger_wrist];
  trigger.position[1] += .16f;
  put(locals_of(RIG) + 64 * trigger_wrist, &trigger, sizeof trigger);
  for (uint64_t now = 2816; now <= 3056; now += 16) {
    const TfpArmHands reload = planted_draw(now);
    CHECK(reload.reloading && reload.left_plant == 1 && reload.has_reach);
    CHECK(hand_trace_gap(carry.left_wrist, reload.left_wrist) < .001f);
    CHECK(hand_trace_gap(carry.left_elbow, reload.left_elbow) < .001f);
    if (now == 3056) CHECK(reload.right_plant == 0);
  }
  TfpGraftLocal support = game_locals[13];
  support.position[1] += .30f;
  put(locals_of(RIG) + 64 * 13, &support, sizeof support);
  const TfpArmHands released = planted_draw(3072);
  CHECK(released.left_plant < 1 && !released.has_reach);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof support);
  CHECK(!planted_draw(3088).has_reach);
  reload_flag(false);
  put(locals_of(RIG) + 64 * trigger_wrist, &game_locals[trigger_wrist], sizeof trigger);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
  for (uint64_t now = 3104; now < 4240; now += 16) planted_draw(now);
  const TfpArmHands aimed = planted_draw(4240);
  CHECK(aimed.has_reach && hand_trace_gap(aimed.left_wrist, aimed.grip_target) < .001f);

  reload_flag(true);
  TfpArmHands last_reload = {0};
  for (uint64_t now = 4256; now <= 4528; now += 16) {
    last_reload = planted_draw(now);
    CHECK(last_reload.reloading && last_reload.has_reach);
  }
  reload_flag(false);
  TfpGraftLocal shoulder = game_locals[10];
  shoulder.position[0] += .10f;
  put(locals_of(RIG) + 64 * 10, &shoulder, sizeof shoulder);
  vis_take();
  const TfpArmHands first_after_reload = planted_draw(4544);
  CHECK(!first_after_reload.reloading && first_after_reload.has_reach);
  CHECK(vis_take().reach_frames == 1);
  CHECK(hand_trace_gap(first_after_reload.left_wrist, last_reload.left_wrist) < .001f);
  CHECK(hand_trace_gap(first_after_reload.left_elbow, last_reload.left_elbow) < .001f);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
  tfp_arm_drive_set_fitted_reload_return(false);
  tfp_arm_drive_set_hand_trace(false);
}

/* Translate an occupied fitting without rotating it. The planted hand
 * must follow the grip and keep the wrist angle it acquired there. */
static void test_planted_fitted_wrist_angle(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_reach_style(TFP_REACH_POLE_EYE, true, true);
  TfpGraftMatrix camera;
  CHECK(read_fake(&f, worlds_of(CAMERA), &camera, sizeof camera));
  const TfpGraftMatrix home = tfp_graft_relative(&rig_world[10], &camera);
  const double shoulder[3] = {home.values[12] - .02, home.values[13], home.values[14] - .04};
  tfp_arm_drive_set_reach_shoulder(shoulder);
  tfp_arm_drive_set_hand_trace(true);
  TfpArmHands before, after;
  for (uint64_t t = 1000; t < 3000; t += 16) before = planted_draw(t);
  TfpArmDriveVisible held = vis_take();
  CHECK(held.natural && held.reach_held > 10);
  TfpGraftLocal fit;
  CHECK(read_fake(&f, locals_of(FOREGRIP) + 64, &fit, sizeof fit));
  fit.position[0] -= .06f;
  put(locals_of(FOREGRIP) + 64, &fit, sizeof fit);
  evaluate_all(FOREGRIP);
  CHECK(before.has_reach);
  for (uint64_t t = 3000; t < 3700; t += 16) {
    after = planted_draw(t);
    CHECK(after.has_reach);
    for (unsigned i = 3; i < 6; ++i) CHECK(fabsf(before.left_wrist[i] - after.left_wrist[i]) < .1f);
  }
  CHECK(hand_trace_gap(before.grip_node, after.grip_node) > .05f);
  CHECK(hand_trace_gap(after.left_wrist, after.grip_target) < .001f);
  tfp_arm_drive_set_hand_trace(false);
}

static void test_planted_fitted_grip(void) {
  float ahead[3];
  forward_of_socket(.12f, -.04f, ahead);
  visible_world(ahead, true);
  tree_records(GUN, worlds_of(RIG), TFP_GRAFT_RIG_SOCKET, 4);
  tree_records(FOREGRIP, worlds_of(GUN), 1, 2);
  tree_records(OPTIC, worlds_of(GUN), 1, 2);
  evaluates_tree = cascades_rig = true;
  evaluate_all(CAMERA);
  CHECK(vis_grip_m() > .1f);
  tfp_arm_drive_set(true, true, 1);
  tfp_arm_drive_set_grip(true, false);
  tfp_arm_drive_set_game_ik(true);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  tfp_arm_drive_set_hand_trace(true);
  for (uint64_t now = 1000; now < 2800; now += 16) {
    game_pose();
    tfp_arm_drive_set_rest(now, TFP_ARM_REST_STAND, 0);
    const bool put_back = tfp_arm_drive_render(WORLD, true);
    tfp_arm_drive_after_draw();
    if (put_back) tfp_arm_drive_after_render();
  }
  const TfpArmDriveVisible fitted = vis_take();
  CHECK(fitted.reach_held > 30 && fitted.hand[TFP_ARM_VIS_WRITTEN].m < 1e-3f);
  CHECK(fitted.hand[TFP_ARM_VIS_DRAWN].m < 1e-3f && rig_is_games());
  TfpArmHands trace[32];
  while (tfp_arm_drive_hand_take(trace, 32)) {}
  tfp_arm_drive_set_plant_melee(true);
  const TfpArmHands held = planted_draw(2800);
  CHECK(held.has_grip && held.has_reach && !held.fire_down);
  for (unsigned axis = 0; axis < 3; ++axis) {
    CHECK(fabsf(held.grip_target[axis] - held.grip_solved[axis]) < 1e-3f);
    CHECK(fabsf(held.grip_solved[axis] - held.left_wrist[axis]) < 1e-3f);
  }
  CHECK(held.right_plant == 1 && !held.melee);

  /* A sudden native arm pose change while the fitted grip stays in place. */
  TfpGraftLocal kicked_shoulder = game_locals[10];
  kicked_shoulder.position[2] += .12f;
  put(locals_of(RIG) + 64 * 10, &kicked_shoulder, sizeof kicked_shoulder);
  tfp_arm_drive_set_fire(true);
  const TfpArmHands kicked = planted_draw(2816);
  tfp_arm_drive_set_fire(false);
  CHECK(kicked.fire_down && kicked.has_reach && hand_trace_gap(held.grip_node, kicked.grip_node) < 1e-4f);
  CHECK(hand_trace_gap(kicked.grip_target, kicked.grip_solved) < .001f);
  CHECK(hand_trace_gap(held.right_wrist, kicked.right_wrist) < 1e-4f);
  put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof game_locals[10]);

  TfpGraftLocal grip_rest;
  CHECK(read_fake(&f, locals_of(FOREGRIP) + 64, &grip_rest, sizeof grip_rest));
  TfpGraftLocal grip_moved = grip_rest;
  grip_moved.position[0] -= .075f;
  put(locals_of(FOREGRIP) + 64, &grip_moved, sizeof grip_moved);
  evaluate_all(FOREGRIP);
  const TfpArmHands moved = planted_draw(2832);
  CHECK(moved.has_reach && moved.left_plant > 0 && hand_trace_gap(held.grip_node, moved.grip_node) > .07f);
  CHECK(hand_trace_gap(moved.grip_target, moved.left_wrist) < .001f);
  CHECK(hand_trace_gap(held.right_wrist, moved.right_wrist) < 1e-4f);
  put(locals_of(FOREGRIP) + 64, &grip_rest, sizeof grip_rest);
  evaluate_all(FOREGRIP);

  tfp_arm_drive_set_grip_thumb(true); /* the fitting stays solved while the cached support pose is invalidated */
  const TfpGraftMatrix turn = {.values = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, .40f, 0, 0, 1}};
  const TfpGraftMatrix strike = tfp_graft_product(&turn, &body_now[84]);
  put(worlds_of(BODY) + 64 * 84, &strike, sizeof strike);
  CHECK(tfp_arm_drive_native_melee(101, 2838));
  const TfpArmHands swung = planted_draw(2840);
  CHECK(swung.left_plant == 0 && swung.right_plant == 1 && swung.melee);
  CHECK(hand_trace_gap(held.right_wrist, swung.right_wrist) < 1e-4f);
  const TfpArmDriveVisible carried = vis_take();
  CHECK(carried.hand[TFP_ARM_VIS_WRITTEN].m < 1e-3f);
  tfp_arm_drive_set_plant_melee(false);
  put(worlds_of(BODY) + 64 * 84, &body_now[84], sizeof body_now[84]);
  tfp_arm_drive_set_grip(false, false);
  const TfpArmHands first = planted_draw(2880);
  CHECK(first.has_grip && !first.has_reach);
  CHECK(first.left_plant == 0 && first.right_plant == 1);
  for (uint64_t now = 2896; now < 3680; now += 16) planted_draw(now);
  const TfpArmDriveVisible released = vis_take();
  CHECK(released.hand[TFP_ARM_VIS_WRITTEN].m > .10f && rig_is_games());

  tfp_arm_drive_set_grip(true, false);
  for (uint64_t now = 3700; now < 4700; now += 16) planted_draw(now);
  const TfpArmHands before_return = planted_draw(4700);
  CHECK(before_return.left_plant == 1 && before_return.has_reach);
  /* Shift the modeled wrist while keeping this same grip fixed. The
   * transition back to carry must retain the final drawn pose. */
  TfpGraftMatrix receiver, grip;
  CHECK(read_fake(&f, worlds_of(GUN), &receiver, sizeof receiver));
  CHECK(read_fake(&f, worlds_of(FOREGRIP) + 64, &grip, sizeof grip));
  const TfpGraftMatrix local_grip = tfp_graft_relative(&grip, &receiver);
  double axes[3][3];
  CHECK(tfp_grip_frame(&local_grip, axes));
  TfpGripPose shifted = TFP_GRIP_POSE_NODE;
  shifted.at[0] = .020;
  for (unsigned i = 0; i < 3; ++i) {
    shifted.x[i] = shifted.z[i] = 0;
    for (unsigned j = 0; j < 3; ++j) {
      shifted.x[i] += local_grip.values[j] * axes[i][j];
      shifted.z[i] += local_grip.values[8 + j] * axes[i][j];
    }
  }
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  tfp_arm_drive_set_grip_pose(&shifted);
  for (uint64_t now = 4716; now < 5084; now += 16) planted_draw(now);
  TfpArmHands prior = planted_draw(5084);
  CHECK(prior.left_plant == 0 && prior.has_reach);
  CHECK(hand_trace_gap(prior.grip_node, before_return.grip_node) < 1e-4f);
  CHECK(hand_trace_gap(prior.grip_target, before_return.grip_target) > .019f);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
  for (uint64_t now = 5100; now <= 5644; now += 16) {
    /* A rapid shoulder movement on the first frame of carry. */
    if (now == 5100) put(locals_of(RIG) + 64 * 10, &kicked_shoulder, sizeof kicked_shoulder);
    /* Re-enter aim before the arm has finished following the fitted grip. */
    if (now == 5260) {
      CHECK(prior.left_plant > 0 && prior.left_plant < 1);
      put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
      tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
    }
    if (now == 5308) {
      put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
      tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
      put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof game_locals[10]);
    }
    if (now >= 5324 && now <= 5484) {
      shifted.at[0] += .0015;
      tfp_arm_drive_set_grip_pose(&shifted);
    }
    const TfpArmHands next = planted_draw(now);
    CHECK(next.has_reach && hand_trace_gap(next.left_wrist, next.grip_target) < .002f);
    CHECK(hand_trace_gap(prior.left_wrist, next.left_wrist) < .0025f);
    CHECK(hand_trace_gap(prior.left_elbow, next.left_elbow) < .012f);
    if (now <= 5548) CHECK(next.left_plant < 1);
    prior = next;
  }
  CHECK(prior.left_plant == 1 && rig_is_games());

  /* Relearn a new stance while the grip stays seated. The old elbow
   * cannot disappear in a single frame when the stance changes. */
  TfpGraftLocal lowered = game_locals[10];
  lowered.position[2] += .032f;
  put(locals_of(RIG) + 64 * 10, &lowered, sizeof lowered);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_CROUCH, true);
  const TfpArmHands first_stance = planted_draw(5660);
  CHECK(first_stance.left_plant == 0 && first_stance.has_reach);
  CHECK(hand_trace_gap(first_stance.left_elbow, prior.left_elbow) < .004f);
  CHECK(hand_trace_gap(first_stance.left_wrist, first_stance.grip_target) < .002f);
  prior = first_stance;
  for (uint64_t now = 5676; now <= 6292; now += 16) {
    const TfpArmHands next = planted_draw(now);
    CHECK(next.has_reach && hand_trace_gap(next.left_wrist, next.grip_target) < .002f);
    CHECK(hand_trace_gap(prior.left_elbow, next.left_elbow) < .012f);
    prior = next;
  }
  CHECK(prior.left_plant == 1);
  TfpGraftLocal restored;
  CHECK(read_fake(&f, locals_of(RIG) + 64 * 10, &restored, sizeof restored));
  CHECK(!memcmp(&restored, &lowered, sizeof restored));
  put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof lowered);
  CHECK(rig_is_games());

  /* The aimed reload returns to the fitted hold, even as the native
   * animation is still moving the support arm behind it. */
  tfp_arm_drive_set_fitted_reload_return(true);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  for (uint64_t now = 6308; now <= 6804; now += 16) prior = planted_draw(now);
  const TfpArmHands aimed_hold = prior;
  CHECK(aimed_hold.has_reach && hand_trace_gap(aimed_hold.left_wrist, aimed_hold.grip_target) < .001f);
  reload_flag(true);
  TfpGraftLocal magazine_reach = game_locals[13];
  magazine_reach.position[1] += .55f;
  put(locals_of(RIG) + 64 * 13, &magazine_reach, sizeof magazine_reach);
  for (uint64_t now = 6820; now <= 7156; now += 16) {
    const TfpArmHands reloading = planted_draw(now);
    CHECK(reloading.reloading && !reloading.has_reach);
  }
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof magazine_reach);
  const TfpArmHands reload_end = planted_draw(7172);
  reload_flag(false);
  prior = planted_draw(7188);
  CHECK(!prior.reloading && prior.has_reach);
  CHECK(hand_trace_gap(prior.left_wrist, reload_end.left_wrist) < .0002f);
  CHECK(hand_trace_gap(prior.left_elbow, reload_end.left_elbow) < .0002f);
  for (uint64_t now = 7204; now <= 7556; now += 16) {
    if (now == 7284) {
      CHECK(hand_trace_gap(prior.left_wrist, prior.grip_target) > .01f);
      put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
      tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
    }
    TfpGraftLocal native = game_locals[13];
    native.position[1] += .08f * sinf((float)(now - 7188) * .02f);
    put(locals_of(RIG) + 64 * 13, &native, sizeof native);
    const TfpArmHands next = planted_draw(now);
    CHECK(next.has_reach && hand_trace_gap(next.grip_target, aimed_hold.grip_target) < .001f);
    CHECK(hand_trace_gap(next.left_wrist, next.grip_target) <=
          hand_trace_gap(prior.left_wrist, prior.grip_target) + .001f);
    CHECK(hand_trace_gap(next.left_wrist, prior.left_wrist) < .023f);
    CHECK(hand_trace_gap(next.left_elbow, prior.left_elbow) < .022f);
    prior = next;
  }
  CHECK(hand_trace_gap(prior.left_wrist, prior.grip_target) < .001f);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof magazine_reach);

  /* Start from the last drawn pose on a repeat reload. The support hand
   * can come back before aim is released and before the bolt work ends. */
  planted_draw(7572); /* learn the native hip wrist after the action pose has settled */
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
  tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
  for (uint64_t now = 7588; now <= 8068; now += 16) prior = planted_draw(now);
  const TfpArmHands aim_released_hold = prior;
  CHECK(aim_released_hold.has_reach && hand_trace_gap(aim_released_hold.left_wrist, aim_released_hold.grip_target) < .001f);
  TfpGraftMatrix root;
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * TFP_GRAFT_RIG_ROOT, &root, sizeof root));
  const TfpGraftMatrix receiver_in_root = tfp_graft_relative(&receiver, &root);
  TfpGraftLocal returning_shoulder = game_locals[10];
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j)
      returning_shoulder.position[i] +=
          .14f * (aim_released_hold.grip_target[j] - reload_end.left_wrist[j]) * receiver_in_root.values[4 * j + i];
  reload_flag(true);
  put(locals_of(RIG) + 64 * 13, &magazine_reach, sizeof magazine_reach);
  TfpArmHands last_free = {0};
  for (uint64_t now = 8084; now <= 8324; now += 16) {
    last_free = planted_draw(now);
    CHECK(!last_free.has_reach);
  }
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof magazine_reach);
  put(locals_of(RIG) + 64 * 10, &returning_shoulder, sizeof returning_shoulder);
  evaluate_all(RIG);
  TfpGraftMatrix wrist;
  CHECK(read_fake(&f, worlds_of(RIG) + 64 * 13, &wrist, sizeof wrist));
  CHECK(read_fake(&f, worlds_of(GUN), &receiver, sizeof receiver));
  wrist = tfp_graft_relative(&wrist, &receiver);
  /* The native wrist returns near its carry pose, outside the fixed
   * approach radius of a grip mounted farther forward. */
  CHECK(hand_trace_gap(wrist.values + 12, aim_released_hold.grip_target) > .105f);
  const TfpArmHands early = planted_draw(8340);
  CHECK(early.reloading && early.has_reach);
  CHECK(hand_trace_gap(last_free.left_wrist, wrist.values + 12) > .05f);
  CHECK(hand_trace_gap(early.left_wrist, last_free.left_wrist) < .0002f);
  CHECK(hand_trace_gap(early.left_elbow, last_free.left_elbow) < .0002f);
  prior = early;
  for (uint64_t now = 8356; now <= 8900; now += 16) {
    if (now == 8420) {
      put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);
      tfp_arm_drive_set_planted(true, TFP_ARM_REST_STAND, true);
    }
    if (now == 8852) {
      CHECK(prior.reloading && hand_trace_gap(prior.left_wrist, prior.grip_target) < .001f);
      reload_flag(false);
    }
    const TfpArmHands next = planted_draw(now);
    CHECK(next.has_reach && hand_trace_gap(next.grip_target, aim_released_hold.grip_target) < .001f);
    CHECK(hand_trace_gap(next.left_wrist, next.grip_target) <= hand_trace_gap(prior.left_wrist, prior.grip_target) + .001f);
    CHECK(hand_trace_gap(next.left_wrist, prior.left_wrist) < .023f);
    CHECK(hand_trace_gap(next.left_elbow, prior.left_elbow) < .022f);
    prior = next;
  }
  CHECK(hand_trace_gap(prior.left_wrist, prior.grip_target) < .001f);
  put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof returning_shoulder);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);

  /* Firing can cut the reload before the native wrist approaches the
   * grip. Preserve the last displayed pose across that flag edge. */
  tfp_arm_drive_set_fitted_reload_return(false);
  planted_draw(8916);
  tfp_arm_drive_set_fitted_reload_return(true);
  for (uint64_t now = 8932; now <= 9508; now += 16) prior = planted_draw(now);
  CHECK(prior.has_reach && hand_trace_gap(prior.left_wrist, prior.grip_target) < .002f);
  TfpGraftLocal reaching_shoulder = game_locals[10];
  reaching_shoulder.position[1] += .35f;
  reload_flag(true);
  put(locals_of(RIG) + 64 * 10, &reaching_shoulder, sizeof reaching_shoulder);
  for (uint64_t now = 9524; now <= 9828; now += 16) last_free = planted_draw(now);
  CHECK(last_free.reloading && !last_free.has_reach && last_free.left_plant == 0);
  reload_flag(false);
  tfp_arm_drive_set_fire(true);
  put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof reaching_shoulder);
  prior = planted_draw(9844);
  CHECK(!prior.reloading && prior.has_reach);
  CHECK(hand_trace_gap(last_free.left_wrist, prior.left_wrist) < .0002f);
  CHECK(hand_trace_gap(last_free.left_elbow, prior.left_elbow) < .0002f);
  CHECK(hand_trace_gap(prior.left_wrist, prior.grip_target) > .20f);
  tfp_arm_drive_set_fire(false);
  for (uint64_t now = 9860; now <= 10564; now += 16) {
    if (now == 9924) {
      /* The player can raise the sights before the first aimed hold
       * has been learned. Keep the verified hold already in use. */
      put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){1}, 1);
      tfp_arm_drive_set_planted(true, TFP_ARM_REST_NONE, false);
    }
    const TfpArmHands next = planted_draw(now);
    CHECK(next.has_reach);
    CHECK(hand_trace_gap(prior.left_wrist, next.left_wrist) < .038f);
    CHECK(hand_trace_gap(prior.left_elbow, next.left_elbow) < .038f);
    prior = next;
  }
  CHECK(hand_trace_gap(prior.left_wrist, prior.grip_target) < .002f);
  reload_flag(true);
  put(locals_of(RIG) + 64 * 13, &magazine_reach, sizeof magazine_reach);
  for (uint64_t now = 10580; now <= 10900; now += 16) last_free = planted_draw(now);
  CHECK(last_free.reloading && !last_free.has_reach);
  put(locals_of(RIG) + 64 * 13, &game_locals[13], sizeof magazine_reach);
  put(locals_of(RIG) + 64 * 10, &returning_shoulder, sizeof returning_shoulder);
  const TfpArmHands repeat_return = planted_draw(10916);
  CHECK(repeat_return.reloading && repeat_return.has_reach);
  CHECK(hand_trace_gap(last_free.left_wrist, repeat_return.left_wrist) < .001f);
  reload_flag(false);
  put(locals_of(RIG) + 64 * 10, &game_locals[10], sizeof returning_shoulder);
  put(AVATAR + FP_AVATAR_FLAGS + 6, (uint8_t[]){0}, 1);

  tfp_arm_drive_set_fitted_reload_return(false);
  CHECK(rig_is_games());
  tfp_arm_drive_set_hand_trace(false);
}

/* Round 80b (src/piece_drop.h): the undergarment's arm piece (layer 1, slot 7) has nodes on the rig's chest nodes (the names of
 * the game's rig nodes 59 and 60): with a drop asked for they are written lower along the eye's down and kept so; written
 * again only when the game put its own record back (a weapon drawn); the game's records go back when the drop ends and when
 * the view is left. Another layer's piece on the same nodes, and the piece's node on an arm node, are not touched. */
static TfpGraftLocal piece_local(uint32_t unit, uint32_t node) {
  TfpGraftLocal now;
  CHECK(read_fake(&f, locals_of(unit) + node * 64, &now, 64));
  return now;
}
static int local_cmp(uint32_t unit, uint32_t node, const TfpGraftLocal *want, size_t n) {
  const TfpGraftLocal now = piece_local(unit, node);
  return memcmp(&now, want, n);
}
static void test_piece_drop(void) {
  enum { PIECE = 905, OUTER = 906 };
  fresh();
  n32(names_of(RIG) + 59 * 4, 0x37ef0820), n32(names_of(RIG) + 60 * 4, 0xb2bcd839);
  make_unit(PIECE, 3, object_of(RIG), (11u << 16) | 2);
  n32(links_of(PIECE) + 4, (59u << 16) | 2), n32(links_of(PIECE) + 8, (60u << 16) | 2);
  make_unit(OUTER, 3, object_of(RIG), (11u << 16) | 2);
  n32(links_of(OUTER) + 4, (59u << 16) | 2), n32(links_of(OUTER) + 8, (60u << 16) | 2);
  { uint32_t s[30] = {0};
    s[6] = SLEEVE, s[7] = OUTER, s[16] = UINT32_MAX, s[17] = PIECE;
    put(AVATAR + 0x546a70 + 0xdc, s, sizeof s); }
  const float m = .07f;
  float delta[3];
  { const float *z = rig_world[TFP_GRAFT_RIG_EYE].values + 8;
    const double len = sqrt((double)z[0] * z[0] + (double)z[1] * z[1] + (double)z[2] * z[2]);
    for (int j = 0; j < 3; j++) delta[j] = (float)(-m * z[j] / len); }
  TfpGraftLocal want[2];
  for (int k = 0; k < 2; k++) {
    want[k] = REST;
    CHECK(tfp_piece_drop_local(rig_world[59 + k].values, REST.position, delta, want[k].position));
    double moved[3] = {0, 0, 0}; /* the world move it gives: the eye's down, m long */
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) moved[i] += (double)(want[k].position[j] - REST.position[j]) * rig_world[59 + k].values[4 * j + i];
    for (int i = 0; i < 3; i++) CHECK(fabs(moved[i] - delta[i]) < 1e-5);
  }
  #define PIECE_LOCAL(unit, node) piece_local(unit, node)
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_piece_drop(m, 0, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  for (int k = 0; k < 2; k++) CHECK(!local_cmp(PIECE, 1 + k, &want[k], 48));
  CHECK(!local_cmp(PIECE, 0, &REST, 64));                                   /* on an arm node: the game's */
  for (int k = 0; k < 3; k++) CHECK(!local_cmp(OUTER, k, &REST, 64));      /* the armour layer: the game's */
  bool updated = false;
  for (unsigned c = 0; c < call_count; c++) updated |= calls[c].update && calls[c].unit == PIECE;
  CHECK(updated);
  TfpArmPieceDrop c;
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.held == 2 && c.nodes == 2 && c.writes == 1 && c.frames == 1 && !c.refused && !c.restored);
  /* held: not written again */
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  for (unsigned k = 0; k < call_count; k++) CHECK(calls[k].unit != PIECE);
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.held == 2 && !c.nodes && !c.writes && c.frames == 1);
  /* the game puts its own record back on one node (a weapon drawn; here another, so the game's record is new) */
  TfpGraftLocal game = REST;
  game.position[0] = .01f;
  put(locals_of(PIECE) + 64, &game, 64);
  forget_calls();
  CHECK(!tfp_arm_drive_render(WORLD, true));
  TfpGraftLocal again = game;
  CHECK(tfp_piece_drop_local(rig_world[59].values, game.position, delta, again.position));
  CHECK(!local_cmp(PIECE, 1, &again, 48) && !local_cmp(PIECE, 2, &want[1], 48));
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.nodes == 1 && c.writes == 1);
  CHECK(tfp_arm_drive_held() != NULL || stats().owned); /* something of this mod is in the game */
  /* the drop ends (aiming, a narrow field of view): the game's records back, its newest one included */
  tfp_arm_drive_set_piece_drop(0, 0, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!local_cmp(PIECE, 1, &game, 64) && !local_cmp(PIECE, 2, &REST, 64));
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.restored == 2 && !c.held);
  /* again, then the native view is left: given back on that draw */
  tfp_arm_drive_set_piece_drop(m, 0, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!local_cmp(PIECE, 2, &want[1], 48));
  request(4);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!local_cmp(PIECE, 1, &game, 64) && !local_cmp(PIECE, 2, &REST, 64));
  /* a record the game changed meanwhile is the game's: not written over on the way out */
  request(6);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  TfpGraftLocal newer = REST;
  newer.position[2] = .02f;
  put(locals_of(PIECE) + 128, &newer, 64);
  tfp_arm_drive_set(false, false, 1);
  CHECK(tfp_arm_drive_release());
  CHECK(!local_cmp(PIECE, 2, &newer, 64) && !local_cmp(PIECE, 1, &game, 64));
  CHECK(!tfp_arm_drive_held());
  /* the lever's own choice: rig node 11 by index, the armour layer's piece (bit 1 of the bound units: layer 0 slot 7) */
  fresh();
  make_unit(PIECE, 3, object_of(RIG), (11u << 16) | 2);
  make_unit(OUTER, 3, object_of(RIG), (11u << 16) | 2);
  { uint32_t s[30] = {0};
    s[6] = SLEEVE, s[7] = OUTER, s[17] = PIECE;
    put(AVATAR + 0x546a70 + 0xdc, s, sizeof s); }
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_piece_drop(m, UINT64_C(1) << 11, 1u << 1);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(local_cmp(OUTER, 0, &REST, 48) && !local_cmp(PIECE, 0, &REST, 64));
  tfp_arm_drive_set(false, false, 1);
  CHECK(tfp_arm_drive_release() && !local_cmp(OUTER, 0, &REST, 64));
  #undef PIECE_LOCAL
}

static void test_native_sidearm_wide_hip(bool align_grip) {
  enum { RIGHT_INNER = 905 };
  fresh();
  n32(names_of(RIG) + 59 * 4, TFP_PIECE_DROP_NAME_A);
  n32(names_of(RIG) + 60 * 4, TFP_PIECE_DROP_NAME_B);
  make_unit(RIGHT_INNER, 3, object_of(RIG), (11u << 16) | 2);
  n32(links_of(RIGHT_INNER) + 4, (59u << 16) | 2);
  n32(links_of(RIGHT_INNER) + 8, (60u << 16) | 2);
  uint32_t pieces[30] = {[6] = SLEEVE, [17] = RIGHT_INNER};
  put(AVATAR + 0x546a70 + 0xdc, pieces, sizeof pieces);
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_game_ik_alone(align_grip);
  tfp_arm_drive_set_grip(align_grip, false);
  tfp_arm_drive_set_piece_drop(.07f, 0, 0);
  CHECK(!tfp_arm_drive_collar_scene(WORLD, 0, true));
  tfp_arm_drive_set_grip(align_grip, true);
  CHECK(!tfp_arm_drive_collar_scene(WORLD, 0, false));

  CHECK(tfp_arm_drive_collar_scene(WORLD, 0, true) == 2);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(local_cmp(RIGHT_INNER, 1, &REST, 48));
  CHECK(local_cmp(RIGHT_INNER, 2, &REST, 48));
  CHECK(!local_cmp(RIGHT_INNER, 0, &REST, 64));
  CHECK(tfp_arm_drive_collar_held() == 2);

  tfp_arm_drive_set_piece_drop(0, 0, 0);
  CHECK(!tfp_arm_drive_collar_scene(WORLD, 0, true));
  CHECK(!local_cmp(RIGHT_INNER, 1, &REST, 64));
  CHECK(!tfp_arm_drive_collar_held());
  tfp_arm_drive_set_piece_drop(.07f, 0, 0);
  CHECK(tfp_arm_drive_collar_scene(WORLD, 0, true) == 2);

  request(4);
  CHECK(!tfp_arm_drive_collar_scene(WORLD, 0, true));
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!local_cmp(RIGHT_INNER, 1, &REST, 64));
  CHECK(!local_cmp(RIGHT_INNER, 2, &REST, 64));
  CHECK(!tfp_arm_drive_collar_held());
}

static void test_return_collar_with_steady_arms_off(bool align_grip) {
  enum { RIGHT_INNER = 905, LEFT_INNER = 906 };
  fresh();
  n32(names_of(RIG) + 59 * 4, TFP_PIECE_DROP_NAME_A);
  n32(names_of(RIG) + 60 * 4, TFP_PIECE_DROP_NAME_B);
  for (uint32_t sleeve = RIGHT_INNER; sleeve <= LEFT_INNER; ++sleeve) {
    make_unit(sleeve, 3, object_of(RIG), (11u << 16) | 2);
    n32(links_of(sleeve) + 4, (59u << 16) | 2);
    n32(links_of(sleeve) + 8, (60u << 16) | 2);
  }
  uint32_t pieces[30] = {[6] = SLEEVE, [16] = LEFT_INNER, [17] = RIGHT_INNER};
  put(AVATAR + 0x546a70 + 0xdc, pieces, sizeof pieces);
  tfp_arm_drive_set(false, true, 1);
  tfp_arm_drive_set_grip(align_grip, false);
  tfp_arm_drive_set_game_ik_alone(align_grip);

  /* The hip offset may be present when the return starts or Aim is released. */
  tfp_arm_drive_set_piece_drop(.07f, 0, 0);
  CHECK(tfp_arm_drive_collar_scene(WORLD, .14f, true) == 2);
  const TfpGraftLocal lowered = piece_local(RIGHT_INNER, 1);
  CHECK(memcmp(&lowered, &REST, 48) != 0);
  CHECK(!local_cmp(LEFT_INNER, 1, &REST, 64));
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!local_cmp(LEFT_INNER, 1, &REST, 64));
  CHECK(!local_cmp(RIGHT_INNER, 1, &lowered, 48));
  CHECK(tfp_arm_drive_collar_held() == 2);

  tfp_arm_drive_set_return_drop(0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!tfp_arm_drive_collar_held());
  CHECK(!local_cmp(RIGHT_INNER, 1, &REST, 64));
  CHECK(!local_cmp(RIGHT_INNER, 2, &REST, 64));
  CHECK(!local_cmp(LEFT_INNER, 2, &REST, 64));
}

/* Round 83 (in the game, round 80b's check): the body re-dressed while the drive stays bound (an armour change: the armour
 * lever, the ship's armoury with the view on). The avatar's arm rows name new pieces on the same rig: they are the ones
 * dropped from the next draw, the old piece's records go back (it is no longer one of the arms), nothing is refused. Before:
 * the bound list kept the old refs, every draw refused both pieces and the new collar was never lowered. */
static void test_piece_drop_redress(void) {
  enum { PIECE = 905, NEW_PIECE = 907 };
  fresh();
  n32(names_of(RIG) + 59 * 4, 0x37ef0820), n32(names_of(RIG) + 60 * 4, 0xb2bcd839);
  make_unit(PIECE, 3, object_of(RIG), (11u << 16) | 2);
  n32(links_of(PIECE) + 4, (59u << 16) | 2), n32(links_of(PIECE) + 8, (60u << 16) | 2);
  make_unit(NEW_PIECE, 3, object_of(RIG), (11u << 16) | 2);
  n32(links_of(NEW_PIECE) + 4, (59u << 16) | 2), n32(links_of(NEW_PIECE) + 8, (60u << 16) | 2);
  { uint32_t s[30] = {0};
    s[6] = SLEEVE, s[17] = PIECE;
    put(AVATAR + 0x546a70 + 0xdc, s, sizeof s); }
  const float m = .07f;
  tfp_arm_drive_set(true, false, 1);
  tfp_arm_drive_set_piece_drop(m, 0, 0);
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(local_cmp(PIECE, 1, &REST, 48) && local_cmp(PIECE, 2, &REST, 48)); /* dropped */
  CHECK(!local_cmp(NEW_PIECE, 1, &REST, 64));
  TfpArmPieceDrop c;
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.held == 2 && !c.refused);
  const unsigned binds = stats().binds;
  /* re-dressed: layer 1 slot 7 is another piece now, the rig, body and gun the same */
  { uint32_t s[30] = {0};
    s[6] = SLEEVE, s[17] = NEW_PIECE;
    put(AVATAR + 0x546a70 + 0xdc, s, sizeof s); }
  CHECK(!tfp_arm_drive_render(WORLD, true));
  CHECK(!local_cmp(PIECE, 1, &REST, 64) && !local_cmp(PIECE, 2, &REST, 64)); /* the old piece's own records back */
  CHECK(local_cmp(NEW_PIECE, 1, &REST, 48) && local_cmp(NEW_PIECE, 2, &REST, 48)); /* the new one dropped */
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.held == 2 && !c.refused && c.restored == 2);
  CHECK(stats().binds == binds); /* the map is not bound again for it */
  uint32_t refs[6];
  uint8_t layers[6], slots_of[6];
  const unsigned n = tfp_arm_drive_arm_units(refs, layers, slots_of, 6);
  bool named = false;
  for (unsigned i = 0; i < n; i++) named |= refs[i] == NEW_PIECE && layers[i] == 1 && slots_of[i] == 7;
  CHECK(named);
  /* the old piece removed by the game (freed) before the change is seen: nothing to give back, nothing refused */
  { uint32_t s[30] = {0};
    s[6] = SLEEVE, s[17] = PIECE;
    put(AVATAR + 0x546a70 + 0xdc, s, sizeof s); }
  CHECK(!tfp_arm_drive_render(WORLD, true));
  { const uint8_t generation = 1; put(REGISTRY + 0x1000 + PIECE, &generation, 1); }
  { uint32_t s[30] = {0};
    s[6] = SLEEVE, s[17] = NEW_PIECE;
    put(AVATAR + 0x546a70 + 0xdc, s, sizeof s); }
  CHECK(!tfp_arm_drive_render(WORLD, true));
  tfp_arm_drive_piece_drop_counts(&c);
  CHECK(c.held == 2 && !c.refused);
  CHECK(local_cmp(NEW_PIECE, 1, &REST, 48));
  tfp_arm_drive_set(false, false, 1);
  CHECK(tfp_arm_drive_release() && !local_cmp(NEW_PIECE, 1, &REST, 64) && !tfp_arm_drive_held());
}

static void test_crouch_pose(void) {
  enum { THIGH = 16, KNEE = 17, FOOT = 18, LEG_ARMOR = 625, LEG_CLOTH = 626 };
  fresh();
  evaluates_body = true;
  make_unit(LEG_ARMOR, 2, object_of(BODY), (KNEE << 16) | 2);
  make_unit(LEG_CLOTH, 2, object_of(BODY), (THIGH << 16) | 2);
  n32(AVATAR + 0x546a70 + 0xdc + 4 * 4, LEG_ARMOR);
  n32(AVATAR + 0x546a70 + 0xdc + 14 * 4, LEG_CLOTH);
  const uint64_t body_resource = UINT64_C(0x4d1c334d294dfa97);
  put(object_of(BODY) + 0x358, &body_resource, sizeof body_resource);
  put(worlds_of(BODY), &ID, 64);
  n32(links_of(BODY) + 4 * THIGH, 1);
  n32(links_of(BODY) + 4 * KNEE, (THIGH << 16) | 1);
  n32(links_of(BODY) + 4 * FOOT, (KNEE << 16) | 1);
  n32(names_of(BODY) + 4 * THIGH, 0x8e1c9de6);
  n32(names_of(BODY) + 4 * KNEE, 0x8fd2dfec);
  n32(names_of(BODY) + 4 * FOOT, 0x8eb19d6a);
  TfpGraftLocal thigh = REST, knee = REST, foot = REST;
  thigh.position[0] = -.081f; thigh.position[1] = .030f; thigh.position[2] = .332f;
  knee.position[0] = -.087f; knee.position[1] = .351f; knee.position[2] = .232f;
  foot.position[0] = .057f; foot.position[1] = -.050f; foot.position[2] = -.416f;
  put(locals_of(BODY) + THIGH * 64, &thigh, 64);
  put(locals_of(BODY) + KNEE * 64, &knee, 64);
  put(locals_of(BODY) + FOOT * 64, &foot, 64);
  evaluate_all(BODY);
  const TfpGraftMatrix planted = vault_world(BODY, FOOT);
  const TfpGraftMatrix unposed = vault_world(BODY, KNEE);
  put(AVATAR + FP_AVATAR_FLAGS + 9, (uint8_t[]){0x20}, 1);
  put(AVATAR + FP_AVATAR_FLAGS + 15, (uint8_t[]){2}, 1);
  CHECK(tfp_arm_drive_crouch_set(120, true));
  CHECK(!tfp_arm_drive_crouch_prepare(WORLD, 1000));
  CHECK(tfp_arm_drive_crouch_prepare(WORLD, 1008));
  CHECK(call_count == 5);
  CHECK(calls[0].unit == BODY && calls[0].node == THIGH && !calls[0].update);
  CHECK(calls[1].unit == BODY && calls[1].node == FOOT && !calls[1].update);
  CHECK(calls[2].update && calls[2].unit == BODY && calls[3].unit == LEG_ARMOR && calls[4].unit == LEG_CLOTH);
  CHECK(vault_world(BODY, KNEE).values[12] < unposed.values[12]);
  CHECK(fabsf(vault_world(BODY, FOOT).values[12] - planted.values[12]) < .00001f);
  CHECK(tfp_arm_drive_crouch_restore(WORLD) && stats().crouch_frames == 1 && stats().crouch_restores == 1);
  CHECK(!local_cmp(BODY, THIGH, &thigh, 64) && !local_cmp(BODY, FOOT, &foot, 64));

  CHECK(tfp_arm_drive_crouch_set(80, true)); /* Keep the prepare callback while easing out. */
  CHECK(tfp_arm_drive_crouch_prepare(WORLD, 1012));
  CHECK(fabsf(tfp_arm_drive_crouch_draw_angle() - .38f) < .001f);
  CHECK(tfp_arm_drive_crouch_restore(WORLD));
  CHECK(!tfp_arm_drive_crouch_prepare(WORLD, 1020));
  CHECK(!tfp_arm_drive_crouch_set(80, true));
  CHECK(tfp_arm_drive_crouch_set(120, true));
  CHECK(tfp_arm_drive_crouch_prepare(WORLD, 1028));
  CHECK(tfp_arm_drive_crouch_restore(WORLD));
  CHECK(!tfp_arm_drive_crouch_set(120, false));
  CHECK(!tfp_arm_drive_crouch_set(80, true));

  CHECK(tfp_arm_drive_crouch_set(120, true));
  CHECK(!tfp_arm_drive_crouch_prepare(WORLD, 1036));
  forget_calls();
  fault_set_at = 2;
  CHECK(!tfp_arm_drive_crouch_prepare(WORLD, 1044) && tfp_arm_drive_held() != NULL);
  fault_set_at = 0;
  CHECK(tfp_arm_drive_release() && !tfp_arm_drive_held());
  CHECK(!local_cmp(BODY, THIGH, &thigh, 64) && !local_cmp(BODY, FOOT, &foot, 64));
  request(4);
  forget_calls();
  CHECK(!tfp_arm_drive_crouch_prepare(WORLD, 1052) && call_count == 0);
}

int main(int argc, char **argv) {
  if (argc != 2 && argc != 3) { fprintf(stderr, "usage: arm_drive_test FIXTURE [EVERY-FRAME-FIXTURE]\n"); return 2; }
  load(argv[1]);
  test_crouch_pose();
  test_vault_mount(true);
  test_vault_mount(false);
  test_vault_turn(true, 8);
  test_vault_turn(true, 33);
  test_vault_turn(false, 8);
  test_vault_turn_gates();
  test_off_and_idle();
  test_shake_trace();
  test_hand_trace();
  test_carry_pool_trial();
  for (unsigned aim = 0; aim < 4; ++aim) {
    test_magazine_lift_chamber_at_entry(false, (aim & 1) != 0, (aim & 2) != 0);
    test_magazine_lift_chamber_at_entry(true, (aim & 1) != 0, (aim & 2) != 0);
  }
  test_casing_alignment();
  for (unsigned i = 0; i < sizeof authored_casings / sizeof *authored_casings; ++i) {
    test_authored_casing_alignment(i, false);
    test_authored_casing_alignment(i, true);
  }
  test_scene_casing_alignment();
  test_planted_carry();
  test_body_skin_mount();
  test_planted_skin();
  test_planted_reload_release();
  test_planted_support_reach();
  test_planted_trigger_release(true);
  test_planted_trigger_release(false);
  test_planted_trigger_departure();
  test_planted_trigger_cover(90);
  test_planted_trigger_cover(10);
  test_planted_early_cover(16);
  test_planted_early_cover(33);
  test_planted_melee(false, true);
  test_planted_melee(true, true);
  test_planted_melee(false, false);
  test_planted_fitted_contact(false);
  test_planted_fitted_contact(true);
  test_fixed_fitted_fingers(false);
  test_fixed_fitted_fingers(true);
  test_hip_reload_regrip(RELOAD_STANDARD);
  test_hip_reload_regrip(RELOAD_BR14_TACTICAL_ARMS_OFF);
  test_hip_reload_regrip(RELOAD_LIBERATOR_AIM_ENTRY_ARMS_OFF);
  test_hip_reload_regrip(RELOAD_BR14_TACTICAL);
  test_hip_reload_regrip(RELOAD_BR14_EMPTY);
  test_hip_reload_regrip(RELOAD_BR14_EMPTY_ELBOW);
  test_hip_reload_regrip(RELOAD_PENETRATOR_EMPTY);
  test_hip_reload_regrip(RELOAD_LIBERATOR_TACTICAL);
  test_hip_reload_regrip(RELOAD_LIBERATOR_ELBOW);
  test_hip_reload_regrip(RELOAD_LIBERATOR_EARLY_EXIT);
  test_hip_reload_regrip(RELOAD_LIBERATOR_EMPTY);
  test_hip_reload_regrip(RELOAD_LIBERATOR_EMPTY_ARMS_OFF);
  test_hip_reload_regrip(RELOAD_ERUPTOR_BRACE);
  test_hip_reload_regrip(RELOAD_ERUPTOR_TACTICAL);
  test_hip_reload_regrip(RELOAD_ERUPTOR_ALREADY_REACHING);
  test_hip_reload_regrip(RELOAD_OTHER_DESCRIPTOR);
  test_eruptor_reload_during_raise(false, 0, false, false);
  test_eruptor_reload_during_raise(false, 0, true, false);
  test_eruptor_reload_during_raise(false, 4, false, false);
  test_eruptor_reload_during_raise(false, 4, false, true);
  test_eruptor_reload_during_raise(true, 0, false, false);
  test_eruptor_reload_during_raise(true, 0, true, false);
  test_eruptor_reload_during_raise(true, 4, false, false);
  test_eruptor_reload_during_raise(true, 4, false, true);
  test_planted_reload_retained_grip();
  test_planted_fitted_wrist_angle();
  test_planted_fitted_grip();
  test_fitted_rifle_reselect(true, true);
  test_fitted_rifle_reselect(true, false);
  test_fitted_rifle_reselect(false, true);
  test_fitted_rifle_reselect(false, false);
  test_planted_fitted_skin();
  test_leave_native_view();
  test_put_back_keeps_game_writes();
  test_drive();
  test_current_optic();
  test_weight_zero_from_rest();
  test_release_writes_differences();
  test_restore_after_draw();
  test_bend();
  test_refusals();
  test_rebind_on_new_units();
  test_hold();
  test_hold_edge();
  test_rest_grip();
  test_view_pitch();
  test_rig_rotation();
  test_rest_after_a_draw();
  test_binding_while_aiming();
  test_rest_gates();
  test_rest_first();
  test_rest_kept_stays();
  test_rest_stances();
  test_rest_other_gun();
  test_draw_settles();
  test_draw_settles_other_gun();
  test_rest_of();
  test_game_sees_its_own_socket();
  test_fade_and_ease_under_put_back();
  test_hold_begins_under_put_back();
  test_grip_holds();
  test_grip_reach_forward();
  test_grip_foregrip();
  test_grip_foregrip_body_on_gun();
  test_grip_attachment_never_gun_own();
  test_grip_drawn_line();
  test_grip_mounted_from_rig();
  test_grip_while_aiming();
  test_grip_fingers_close();
  test_grip_left_alone();
  test_grip_step_limit();
  test_grip_gate_liberator();
  test_grip_gate_pinned();
  test_game_ik_maths();
  test_game_ik_foregrip();
  test_game_ik_target_change();
  test_game_ik_refusals();
  test_game_ik_guards();
  test_game_ik_fingers();
  test_game_ik_follow();
  test_game_ik_foregrip_direct();
  test_support_hand_offset();
  test_game_ik_foregrip_choice();
  test_animated_foregrip_uses_native_hand();
  test_animated_stock_grip_uses_native_hand();
  test_fitted_support_skin();
  test_visible_hand_alone();
  test_support_hand_reach_alone();
  test_support_hand_reload_no_grip();
  test_visible_hand_probe();
  test_gun_kept_together();
  test_piece_drop();
  test_native_sidearm_wide_hip(false);
  test_native_sidearm_wide_hip(true);
  test_return_collar_with_steady_arms_off(true);
  test_return_collar_with_steady_arms_off(false);
  test_piece_drop_redress();
  test_private_arms();
  if (argc == 3) test_rest_recorded(argv[2]);
  printf("arm drive: %u checks passed\n", checks);
  return 0;
}
