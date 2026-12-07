/* Translation of retail src/first_person/head_visibility.lua (0.5.41-smooth.66, commit
 * 1d0d453). Comments of the form ":NN" are the retail line.
 *
 * How the Lua is carried over:
 * - A raised error is a longjmp to the nearest pcall (protect()); its text is in h->error.
 *   Assertion texts carry "<chunk>:<line>: " as the reference LuaJIT prints them.
 * - Tables are objects on one list, freed by mark and sweep at the end of each public
 *   call, so rows, layouts and observations live exactly as long as something refers to
 *   them (a row is shared between `owned`, a spec's rows, `wanted` and the steady record).
 * - Tables walked with pairs() are sorted maps, walked in ascending key order; a walk
 *   that removes entries walks a copy of the keys and reads the live value.
 * - nil against false and 0: every optional value has its own has_* flag. */
#include "head_visibility.h"
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK "src/first_person/head_visibility.lua"
#define HIGH 140737488355328.0   /* 2^47 */
#define NONE 4294967295.0

typedef bool (*Setter)(void *user, TfpEngineUnit unit, int mesh_index, bool visible, const char *pass_name, TfpEngineError *error);
/* Beyond retail: which of retail's parts may be hidden (bit PART_HEAD = 1, PART_TORSO = 2, PART_SHOULDER = 4), and
 * (round 80) the cape slot (8). 7 is retail; 15 the default. Set once before the view is first used. */
#define PARTS_CAPE 8u
static unsigned tfp_head_parts = 15;
void tfp_head_set_parts(unsigned parts) { tfp_head_parts = parts & 15u; }
typedef enum Part { PART_HEAD, PART_TORSO, PART_SHOULDER, PART_BACKPACK, PART_BODY, PART_MODEL, PART_LIMB, PART_COCKPIT, PART_GEAR } Part;
static const char *const PART_NAMES[] = {"head", "torso", "shoulder", "backpack", "body", "model", "limb", "cockpit", "gear"};
typedef struct Selected { int slot; Part part; } Selected;
static const Selected SELECTED[] = {{0, PART_HEAD}, {2, PART_TORSO}, {8, PART_SHOULDER}, {9, PART_SHOULDER}};   /* :5 */
typedef struct Pass { double mask; const char *name; bool visible; } Pass;
static const Pass PASSES[] = {{1, "default", false}, {2, "shadow_caster", true}};              /* :7 */
static const Pass SHADOW_ONLY[] = {{2, "shadow_caster", false}};                                /* :8 */
static const Pass HIDDEN_NO_SHADOW[] = {{1, "default", false}, {2, "shadow_caster", false}};    /* :9 */
/* Beyond retail, round 38: an exosuit seen through from its seat loses the camera pass only; its shadow stays. */
static const Pass CAMERA_ONLY[] = {{1, "default", false}};
/* The exosuit (every EXO model is this one unit; its weapons are units of their own): the resource name hash of
 * content/fac_helldivers/vehicles/combat_walker/combat_walker at unit +0x358, and its body mesh and the mesh's three
 * levels of detail, with their name hashes (Mesh.name). The cockpit, the console and the sticks are UDIM regions of
 * that one mesh (the game's visibility masks walker_l_front_whole / walker_r_front_whole), not meshes of their own,
 * so the mesh is seen through whole. The shadow mesh g_combat_walker_shadow is not touched. Checked against the
 * game data with filediver 2026-11-25 (docs/design/specs/2026-11-25-exosuit-seat.md). */
static const uint8_t WALKER_RESOURCE[8] = {0xe3, 0x45, 0x5e, 0xda, 0xd2, 0xb3, 0xe4, 0x79};
typedef struct Named { const char *name; double hash; } Named;
static const Named WALKER_MESHES[] = {{"g_combat_walker", 0x3F684F2A}, {"g_combat_walker_LOD1", 0x370E4756},
                                      {"g_combat_walker_LOD2", 0x7231CF3D}, {"g_combat_walker_LOD3", 0x8CCFAAA2}};
#define TORSO_SETTLE .6
static const uint8_t RIG_RESOURCE[8] = {237, 139, 160, 60, 73, 77, 207, 208};                   /* :12 */
typedef struct Pad { const char *name; double hash, node; } Pad;
static const Pad RIG_PADS[] = {{"g_l_shoulderpad", 0x44E19D12, 57}, {"g_r_shoulderpad", 0xCB0E1712, 58}};   /* :13 */

enum { CAPE_NONE, CAPE_TAKEN, CAPE_OFF, CAPE_RIG, CAPE_PACK, CAPE_NAMED, CAPE_KEPT };
#define CAPE_REPORTS 48

/* ---- objects ---- */
typedef enum Kind { K_NMAP, K_SMAP, K_LAYOUT, K_SPEC, K_ROW, K_OBSERVED, K_STEADY, K_SHAPE, K_BLOB } Kind;
typedef struct Obj { struct Obj *next; uint8_t kind, mark; } Obj;
/* A table keyed by a number. What an entry holds depends on the table. */
typedef struct NEntry { double key; Obj *obj; const void *raw; double a, b; bool flag; } NEntry;
typedef struct NMap { Obj o; NEntry *e; size_t n, room; } NMap;
/* A table keyed by "<unit reference>:<mesh address>". */
#define KEY 48
typedef struct SEntry { char key[KEY]; Obj *obj; double num; } SEntry;
typedef struct SMap { Obj o; SEntry *e; size_t n, room; } SMap;
typedef struct Blob { Obj o; uint8_t bytes[32]; } Blob;
/* {count=,array=,bytes=,indices=}: `indices` maps a mesh address to its 1-based index (entry.a). */
typedef struct Layout { Obj o; double count; bool has_array; double array; uint8_t *bytes; size_t len; NMap *indices; } Layout;
/* An entry of `refs`: what one renderer contributes. */
typedef struct Spec {
  Obj o;
  Part part;
  double offsets[8]; int offset_count;
  bool body_only, rig, shadow_rig, model_shadow, has_backpack, has_model_parent, has_model_owner;
  bool seat, cockpit;   /* beyond retail, round 38: a seat's row (camera and shadow out, the body's too); the exosuit's */
  double seat_parent;   /* a seat's clothing: the body or the first-person rig it hangs on (a limb can be on either);
                         * gear (round 43): the unit object it was found under */
  bool gear;            /* beyond retail, round 43: a unit hung on the body (directly or deeper), found in a seat */
  bool cape;            /* beyond retail, round 80: the cape slot's renderer on foot (optional: never a failed check) */
  TfpVisIdentity backpack;
  double model_parent;
  TfpModelOwner model_owner;
  SMap *rows;
  Layout *layout;
  bool has_object, has_resource, has_retry;
  double object, retry;
  uint8_t resource[8];
} Spec;

/* One mesh whose pass bits may be owned. */
typedef struct Row {
  Obj o;
  double ref, object, world, mesh, bits, before, written, body_ref, body_object, customization, current, last;
  TfpEngineUnit handle;
  Setter setter;
  TfpVisIdentity owner, backpack;
  double offsets[8]; int offset_count;
  Part part;
  bool body_only, rig, has_backpack, shadow_suppressed, shadow_only, has_model_owner, has_model_parent, has_last, restoring_default;
  bool seat, cockpit, gear;   /* beyond retail, rounds 38 and 43: as the Spec's */
  bool cape;                  /* beyond retail, round 80: as the Spec's */
  double seat_parent;
  const Pad *rig_pad;
  TfpModelOwner model_owner;
  double model_parent;
  bool has_reset_epoch, has_reset_default_frame, has_reset_shadow_frame;
  double reset_epoch, reset_bits, reset_default_frame, reset_shadow_frame;
} Row;
/* Beyond retail, round 43: what the seat's walk of the body's child list saw (src/head_visibility.h TfpHeadIo.seat). */
#define GEAR_MAX 64      /* units looked at in one walk */
#define GEAR_DEPTH 8     /* levels below the body */
#define GEAR_SIBLINGS 32 /* units in one child list */
#define GEAR_REPORTS 6   /* reports in one seat entry: the first and changes of the set */
typedef enum GearWhy { GEAR_TAKEN, GEAR_SLOT, GEAR_PACK, GEAR_RIG, GEAR_SUIT, GEAR_FOREIGN, GEAR_RETIRED, GEAR_WORLD, GEAR_PARENT } GearWhy;
typedef struct GearSeen {
  double ref, object, parent, parent_ref;
  int depth; GearWhy why;
  bool has_node, has_hash, has_resource; uint32_t link, node, hash, meshes; double vtable;
  uint8_t resource[8];
} GearSeen;
typedef struct Observed {
  Obj o;
  TfpVisIdentity owner, pack_identity;
  double body, body_ref, world, customization, viewmodel;
  TfpEngineWorld sdk_world;
  uint8_t appearance[120];
  bool has_viewmodel, rig_capable, full_body, hide_torso, show_torso, has_model_signature;
  bool seat; double cockpit;   /* beyond retail, round 38: observed in a seat; the exosuit asked for (0: none) */
  NMap *refs;           /* unit reference -> Spec */
  NMap *kept_layouts;   /* unit reference -> Layout, a = object, b = parent */
  uint8_t *model_signature; size_t model_signature_len;
  int gear_n; double gear[GEAR_MAX][2];   /* beyond retail, round 43: the gear taken in a seat, (ref, parent) by ref */
} Observed;
typedef struct Shape {
  Obj o;
  double object, parent;
  Layout *layout;
  bool has_parent, has_handle;
  uint8_t resource[8];
  TfpEngineUnit handle;
} Shape;
typedef struct Bindings { void (*engine[9])(void); void (*backend[4])(void); } Bindings;
typedef struct Steady {
  Obj o;
  Observed *observed;
  SMap *wanted;
  NMap *layouts, *shapes;
  Bindings bindings;
  uint8_t flags[32]; uint8_t flags_len;
} Steady;

struct TfpHead {
  const TfpHeadIo *io;
  const TfpEngineIface *engine;
  TfpModelShadow *models;
  const TfpHeadBuild *build;
  /* self */
  TfpHeadPhase phase;
  bool closing, has_model_shadow_error;
  TfpVisText reason;
  double hidden, hidden_head, hidden_torso, hidden_shoulders, hidden_body, hidden_backpack;
  double preserved_partial, writes, restores, retired, foreign_masks, shadows_disabled, steady_observations, full_observations;
  double hidden_limbs, hidden_cockpit;   /* beyond retail, round 38 */
  double hidden_gear;                    /* beyond retail, round 43 */
  /* Beyond retail, round 43: the last seat walk, said after the update that made it when `gear_say` (the first walk of
   * a seat entry, or the set changed); `gear_reports` counts the reports of this seat entry. */
  GearSeen gear_seen[GEAR_MAX]; int gear_seen_n, gear_reports; bool gear_say; char gear_walk[96];
  /* Beyond retail, round 80: the cape slot of each layer at the last rebuild on foot, and why it was or was not taken
   * (CAPE_*); said when that changes (at most CAPE_REPORTS lines a run). */
  double cape_ref[3]; int cape_why[3]; bool cape_seen; char cape_said[256]; int cape_reports;
  int slots_reports; double slots_kind;   /* round 80: the dumps of every slot's meshes (slots_report) */
  bool seat;                             /* the last update's answer of io->seat */
  char *model_shadow_error; size_t model_shadow_error_len;
  /* upvalues */
  SMap *owned, *ignored;      /* key -> Row; key -> pass bits (entry.num) */
  TfpVisIdentity identity;
  Observed *observed;
  Steady *steady;
  NMap *handles;              /* unit reference -> SDK Unit (entry.raw); entry.flag false is Lua false */
  unsigned long long handles_table;
  bool has_cache_world, has_cache_time, has_cache_request, has_checked, has_epoch, has_torso_steady_since;
  double cache_world, cache_time, exe, checked, checked_game, update_serial, torso_steady_since;
  TfpEngineWorld cache_sdk_world;
  char *cache_request;
  Setter setter;
  struct { TfpVisIdentity owner; double kind, record, head, tail, weapon, serial, started; bool ads, aim, seat; } epoch;
  TfpHeadWatch watch;   /* beyond retail: counts of the last call, for the log (head_visibility.h) */
  /* machinery */
  Obj *objects;
  jmp_buf *jump;
  TfpVisText error;
};

static bool gear_chain(TfpHead *h, double parent, double body);   /* round 43, with the seat walk below */
static void *new_obj(TfpHead *h, Kind kind, size_t size) {
  Obj *o = calloc(1, size);
  o->kind = (uint8_t)kind;
  o->next = h->objects;
  h->objects = o;
  return o;
}
static NMap *new_nmap(TfpHead *h) { return new_obj(h, K_NMAP, sizeof(NMap)); }
static SMap *new_smap(TfpHead *h) { return new_obj(h, K_SMAP, sizeof(SMap)); }
static void mark(Obj *o) {
  if (!o || o->mark) return;
  o->mark = 1;
  switch ((Kind)o->kind) {
  case K_NMAP: for (size_t i = 0; i < ((NMap *)o)->n; i++) mark(((NMap *)o)->e[i].obj); break;
  case K_SMAP: for (size_t i = 0; i < ((SMap *)o)->n; i++) mark(((SMap *)o)->e[i].obj); break;
  case K_LAYOUT: mark((Obj *)((Layout *)o)->indices); break;
  case K_SPEC: mark((Obj *)((Spec *)o)->rows); mark((Obj *)((Spec *)o)->layout); break;
  case K_OBSERVED: mark((Obj *)((Observed *)o)->refs); mark((Obj *)((Observed *)o)->kept_layouts); break;
  case K_STEADY:
    mark((Obj *)((Steady *)o)->observed); mark((Obj *)((Steady *)o)->wanted);
    mark((Obj *)((Steady *)o)->layouts); mark((Obj *)((Steady *)o)->shapes);
    break;
  case K_SHAPE: mark((Obj *)((Shape *)o)->layout); break;
  case K_ROW: case K_BLOB: break;
  }
}
static void release(Obj *o) {
  switch ((Kind)o->kind) {
  case K_NMAP: free(((NMap *)o)->e); break;
  case K_SMAP: free(((SMap *)o)->e); break;
  case K_LAYOUT: free(((Layout *)o)->bytes); break;
  case K_OBSERVED: free(((Observed *)o)->model_signature); break;
  default: break;
  }
  free(o);
}
static void collect_garbage(TfpHead *h) {
  mark((Obj *)h->owned); mark((Obj *)h->ignored); mark((Obj *)h->observed); mark((Obj *)h->steady); mark((Obj *)h->handles);
  for (Obj **at = &h->objects; *at;) {
    Obj *o = *at;
    if (o->mark) { o->mark = 0; at = &o->next; }
    else { *at = o->next; release(o); }
  }
}

static NEntry *nget(const NMap *m, double key) {
  if (!m) return NULL;
  for (size_t i = 0; i < m->n && m->e[i].key <= key; i++) if (m->e[i].key == key) return &m->e[i];
  return NULL;
}
static NEntry *nset(NMap *m, double key) {
  size_t at = 0;
  while (at < m->n && m->e[at].key < key) at++;
  if (at < m->n && m->e[at].key == key) return &m->e[at];
  if (m->n == m->room) m->e = realloc(m->e, (m->room = m->room * 2 + 8) * sizeof *m->e);
  memmove(&m->e[at + 1], &m->e[at], (m->n - at) * sizeof *m->e);
  m->e[at] = (NEntry){.key = key};
  m->n++;
  return &m->e[at];
}
static void ndel(NMap *m, double key) {
  NEntry *e = nget(m, key);
  if (!e) return;
  memmove(e, e + 1, (size_t)(m->e + m->n - (e + 1)) * sizeof *e);
  m->n--;
}
static SEntry *sget(const SMap *m, const char *key) {
  if (!m) return NULL;
  for (size_t i = 0; i < m->n; i++) {
    int order = strcmp(m->e[i].key, key);
    if (order == 0) return &m->e[i];
    if (order > 0) break;
  }
  return NULL;
}
static SEntry *sset(SMap *m, const char *key) {
  size_t at = 0;
  while (at < m->n && strcmp(m->e[at].key, key) < 0) at++;
  if (at < m->n && strcmp(m->e[at].key, key) == 0) return &m->e[at];
  if (m->n == m->room) m->e = realloc(m->e, (m->room = m->room * 2 + 8) * sizeof *m->e);
  memmove(&m->e[at + 1], &m->e[at], (m->n - at) * sizeof *m->e);
  memset(&m->e[at], 0, sizeof *m->e);
  snprintf(m->e[at].key, KEY, "%s", key);
  m->n++;
  return &m->e[at];
}
static void sdel(SMap *m, const char *key) {
  SEntry *e = sget(m, key);
  if (!e) return;
  memmove(e, e + 1, (size_t)(m->e + m->n - (e + 1)) * sizeof *e);
  m->n--;
}
/* The keys of a table as they are when a walk starts. */
static SMap *skeys(TfpHead *h, const SMap *m) {
  SMap *copy = new_smap(h);
  copy->e = malloc((m->n + 1) * sizeof *copy->e);
  if (m->n) memcpy(copy->e, m->e, m->n * sizeof *copy->e);
  copy->n = copy->room = m->n;
  return copy;
}

/* ---- errors ---- */
static _Noreturn void raise(TfpHead *h) {
  h->error.present = true;
  longjmp(*h->jump, 1);
}
static _Noreturn void fail(TfpHead *h, int line, const char *message) {
  char text[TFP_VIS_TEXT];
  snprintf(text, sizeof text, "%s", message);   /* the message may be h->error.text itself */
  snprintf(h->error.text, sizeof h->error.text, CHUNK ":%d: %.400s", line, text);
  raise(h);
}
#define CHECK(condition, line, message) do { if (!(condition)) fail(h, line, message); } while (0)
static bool protect(TfpHead *h, void (*call)(TfpHead *, void *), void *arg) {
  jmp_buf here;
  jmp_buf *outer = h->jump;
  h->jump = &here;
  bool ok = setjmp(here) == 0;
  if (ok) call(h, arg);
  h->jump = outer;
  return ok;
}

/* ---- numbers ---- */
static double lmod(double a, double b) { return a - floor(a / b) * b; }                 /* Lua's % */
static bool has(double value, double mask) { return lmod(value, mask * 2) >= mask; }     /* :16 */
static double assign(double value, double mask, bool on) {                               /* :17-20 */
  if (has(value, mask) == on) return value;
  return value + (on ? mask : -mask);
}
static double integer(const uint8_t *bytes, size_t offset) {   /* :82-86; every caller's buffer is long enough */
  return bytes[offset] + bytes[offset + 1] * 256.0 + bytes[offset + 2] * 65536.0 + bytes[offset + 3] * 16777216.0;
}
static void make_key(char *key, double ref, double mesh) {   /* :348 */
  char a[24], b[23];   /* "%.14g" is at most 21 characters */
  tfp_vis_number(ref, a, sizeof a); tfp_vis_number(mesh, b, sizeof b);
  snprintf(key, KEY, "%s:%s", a, b);
}

/* ---- memory (:78-95) ---- */
static void rd(TfpHead *h, double at, size_t n, uint8_t *out) {
  CHECK(at >= 65536 && at + (double)n < HIGH && n > 0 && n <= 256, 79, "Head visibility read bounds changed");
  if (!h->io->read(h->io->user, at, n, out, &h->error)) raise(h);
}
static double u32(TfpHead *h, double at) { uint8_t b[4]; rd(h, at, 4, b); return integer(b, 0); }
static double pointer(TfpHead *h, const uint8_t *bytes, size_t offset) {
  double value = integer(bytes, offset) + integer(bytes, offset + 4) * 4294967296.0;
  CHECK(value >= 65536 && value < HIGH, 91, "Head visibility pointer unavailable");
  return value;
}
static double ptr(TfpHead *h, double at) { uint8_t b[8]; rd(h, at, 8, b); return pointer(h, b, 0); }
static double byte_at(TfpHead *h, double at) { uint8_t b[1]; rd(h, at, 1, b); return b[0]; }
static bool bytes_at(TfpHead *h, double at, size_t n, const uint8_t *expected) {
  uint8_t now[256];
  rd(h, at, n, now);
  return memcmp(now, expected, n) == 0;
}
static double address(TfpHead *h, const void *handle) { return h->io->userdata_address(h->io->user, handle); }
static double handle_ref(TfpHead *h, const void *handle) { return floor(address(h, handle) / 4); }   /* :49 */
static double world_address(TfpHead *h, TfpEngineWorld world) {                                     /* :51 */
  double at = address(h, world), value;
  if (!h->io->ptr(h->io->user, at, &value, &h->error)) raise(h);
  return value;
}

/* ---- the engine ---- */
static _Noreturn void engine_raise(TfpHead *h, const TfpEngineError *error) {
  snprintf(h->error.text, sizeof h->error.text, "%s", error->text);
  raise(h);
}
static _Noreturn void no_function(TfpHead *h, int line, const char *field) {
  char text[96];
  snprintf(text, sizeof text, "attempt to call field '%s' (a nil value)", field);
  fail(h, line, text);
}
static Setter current_setter(const TfpHead *h) { return h->engine ? h->engine->Unit_set_mesh_visibility : NULL; }

/* ---- snapshots and options ---- */
static bool view_snapshot(TfpHead *h, TfpVisSnapshot *out, TfpVisText *why) {   /* :55-63 */
  TfpVisText unused = {0};
  why->present = false;
  if (h->io->pinned_ready && h->io->pin_player_snapshot && h->io->pin_player_snapshot(h->io->user, out, &unused)) return true;
  if (!h->io->player_snapshot) {
    why->present = true;
    snprintf(why->text, sizeof why->text, "attempt to call a nil value");
    return false;
  }
  return h->io->player_snapshot(h->io->user, out, why);
}
static bool pinned_ready(TfpHead *h, const TfpVisSnapshot *s) {   /* :64-68 */
  if (!s || !h->io->pinned_ready) return false;
  return h->io->pinned_ready(h->io->user, s);
}
static bool foreign(TfpHead *h) {   /* :278-281 */
  if (!h->io->foreign_camera) return false;
  return h->io->foreign_camera(h->io->user) != 0;
}
static bool seated_head(TfpHead *h) { return h->io->seated_head && h->io->seated_head(h->io->user); }   /* :282 */
/* Beyond retail, round 38: an exosuit's seat (TfpHeadIo.seat): the seat, and the glide out of it while the diver is
 * no longer seated but the view has not reached the head, in whatever camera kind the glide runs (the head camera's
 * 4 or the native view's 6: the round 38 check of 2026-11-25 saw the diver and the rig drawn again on a kind 6 frame
 * of the glide with the eye still up to 3 m away in the cockpit). The answer is the camera helper's own, published
 * only while it shows a seat or the glide out of one (tfp_camera_lock_seat_body), so it stands for first person. */
static bool in_seat(TfpHead *h, const TfpVisSnapshot *s) { return s && h->io->seat && h->io->seat(h->io->user, s); }
/* Beyond retail, round 76 (docs/design/specs/2026-11-24-helmet-in-view.md "Round 76"): the camera holds this
 * snapshot's body's eye at the native view's in its head camera (a swap's or a throw's hold, or its release;
 * TfpHeadIo.eye_held, the lock's own proof made in the frame it presented). Through that stretch the head camera is
 * first person whatever the game's flags say this tick, as a seat is: retail's gates (a safe or swap snapshot, the
 * fallback lease, the action state's owner, on foot) are read every tick, and one of them failing mid-swap gave every
 * row back, drawing the helmet, collar and shoulders round an eye that sits inside the head. Kind 4, not seated. */
static bool held_head(TfpHead *h, const TfpVisSnapshot *s) {
  if (!s || s->camera_kind != 4 || s->seated || !h->io->eye_held || !h->io->eye_held(h->io->user, s)) return false;
  h->watch.held = true;
  return true;
}
static bool available(TfpHead *h, const TfpVisSnapshot *s) {   /* :284-291 */
  if (!s || !s->player_identity.present || s->player_identity.len == 0) return false;
  if (pinned_ready(h, s)) return true;
  if (in_seat(h, s)) return true;   /* beyond retail, round 38 */
  if ((s->camera_kind == 4 || s->camera_kind == 6) && !s->seated && (s->safe || s->weapon_transition || s->head_camera_transition)) return true;
  if (held_head(h, s)) return true;   /* beyond retail, round 76 */
  return s->camera_kind == 4 && s->seated && seated_head(h);
}
static bool retail_first_person(TfpHead *h, const TfpVisSnapshot *s) {   /* :292-303 */
  TfpHeadActionState state;
  if (pinned_ready(h, s)) return true;
  if (s->camera_kind == 6) return true;
  if (in_seat(h, s)) return true;   /* beyond retail, round 38 */
  if (!h->io->fallback_ready) return false;
  if (h->io->fallback_ready(h->io->user, s) != 1) return false;
  if (!h->io->action_state || !h->io->action_state(h->io->user, s, &state)) return false;
  if (!(tfp_vis_identity_equal(&state.owner, &s->player_identity) && state.body == s->body)) return false;
  return h->io->on_foot && h->io->on_foot(h->io->user, s, &state) == 1;
}
/* Beyond retail, round 76: retail's answer first; the held eye only where it says no (or available() already needed
 * it), so TfpHeadWatch.held counts the ticks retail would have stopped in. */
static bool first_person(TfpHead *h, const TfpVisSnapshot *s) {
  if (h->watch.held) return true;
  return retail_first_person(h, s) || held_head(h, s);
}
static void report(TfpHead *h, TfpHeadPhase phase, const char *reason) {   /* :73-77 */
  char text[TFP_VIS_TEXT];
  h->phase = phase;
  if (reason) {
    snprintf(text, sizeof text, "%s", reason);
    if (!(h->reason.present && strcmp(h->reason.text, text) == 0) && h->io->log) {
      char line[TFP_VIS_TEXT + 32];
      snprintf(line, sizeof line, "FPV head visibility: %s", text);
      h->io->log(h->io->user, line);
    }
    memcpy(h->reason.text, text, sizeof text);
  }
  h->reason.present = reason != NULL;
}

/* ---- the executable and the unit registry ---- */
const TfpHeadBuild tfp_head_build_retail = {
  0x3f4ca0, {0x48, 0x8b, 0xd1, 0xe9, 0xa8, 0xf8, 0xff, 0xff},
  0x51fe80, {0x40, 0x57, 0x48, 0x83, 0xec, 0x30, 0x44, 0x0f, 0xb6, 0x89, 0xdc, 0x00, 0x00, 0x00},
  0x3f4c23, {0x3b, 0x3d, 0x97, 0x0e, 0x48, 0x02, 0x75, 0x04, 0xb1, 0x01, 0xeb, 0x36, 0x3b, 0x3d, 0x93, 0x0e, 0x48, 0x02, 0x75, 0x04, 0xb1, 0x02, 0xeb, 0x2a},
  0x51feaa, {0x84, 0xd2, 0x74, 0x05, 0x45, 0x0a, 0xc8, 0xeb, 0x06, 0x41, 0xf6, 0xd0, 0x45, 0x22, 0xc8, 0x48, 0x8b, 0x59, 0x08, 0x44, 0x88, 0x89, 0xdc, 0x00, 0x00, 0x00},
  0x2875ac0, 0xF2760503, 0x2875ac8, 0x3100C3D2,
  0xa06d0, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x35, 0x12, 0x70, 0xa1, 0x01},
  0x1ab76f8, 0x28d3e0, 0x293600, 0x546ab0};
const TfpHeadBuild tfp_head_build_25480438 = {
  0x4128e0, {0x48, 0x8b, 0xd1, 0xe9, 0xe8, 0xfb, 0xff, 0xff},                       /* feature_contract.h FP_FEATURE_MESH */
  0x50f620, {0x40, 0x57, 0x48, 0x83, 0xec, 0x30, 0x44, 0x0f, 0xb6, 0x89, 0xdc, 0x00, 0x00, 0x00},   /* feature_contract.h */
  0x412875, {0x3b, 0x3d, 0x35, 0xbd, 0x3b, 0x02, 0x75, 0x04, 0xb1, 0x01, 0xeb, 0x36, 0x3b, 0x3d, 0x41, 0xbd, 0x3b, 0x02, 0x75, 0x04, 0xb1, 0x02, 0xeb, 0x2a},
  0x50f64a, {0x84, 0xd2, 0x74, 0x05, 0x45, 0x0a, 0xc8, 0xeb, 0x06, 0x41, 0xf6, 0xd0, 0x45, 0x22, 0xc8, 0x48, 0x8b, 0x59, 0x08, 0x44, 0x88, 0x89, 0xdc, 0x00, 0x00, 0x00},
  0x27ce5b0, 0xF2760503, 0x27ce5c8, 0x3100C3D2,                                     /* build_map; the two addresses context_a compares with */
  0x9d8c0, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x35, 0x1a, 0x28, 0x97, 0x01},
  0x1a100f0,                                                                        /* profile.h FP_REGISTRY; what registry_code loads */
  0x2bd890, 0x2c3990, 0x546a70};                                                    /* build_map */
/* Beyond retail: 0 is "not filled yet". The engine fills both ids inside its own Unit.set_mesh_visibility the first
 * time that runs (a guarded static before exe+0x412875 on build 25480438); on HellForge nothing calls it before this
 * module's first write. The two code sites that compare with them are still checked byte for byte above. */
static bool pass_id(TfpHead *h, double at, uint32_t value) {
  uint32_t seen = u32(h, at);
  return seen == value || seen == 0;
}
static void contract(TfpHead *h, const TfpVisSnapshot *s) {   /* :97-121 */
  const TfpEngineIface *sr = h->engine;
  CHECK(sr && sr->Application_main_world && sr->World_units && sr->Unit_set_mesh_visibility, 98, "Head mesh SDK unavailable");
  CHECK(!h->setter || h->setter == sr->Unit_set_mesh_visibility || h->owned->n == 0, 101,
        "Head mesh SDK binding changed; original restoration remains pending");
  if (h->has_checked && h->setter == sr->Unit_set_mesh_visibility && s->base == h->checked_game) return;
  double exe;
  if (!h->io->alignment_executable(h->io->user, &exe, &h->error)) raise(h);
  h->exe = exe;
  const TfpHeadBuild *b = h->build;
  CHECK(bytes_at(h, exe + b->binding, 8, b->binding_bytes), 113, "Head mesh visibility binding changed");
  CHECK(bytes_at(h, exe + b->mask_layout, 14, b->mask_layout_bytes), 114, "Head mesh pass-mask layout changed");
  CHECK(bytes_at(h, exe + b->context_a, 24, b->context_a_bytes) && bytes_at(h, exe + b->context_b, 26, b->context_b_bytes)
        && pass_id(h, exe + b->context_default, b->context_default_value) && pass_id(h, exe + b->context_shadow, b->context_shadow_value), 115,
        "Head camera/shadow visibility contexts changed");
  CHECK(bytes_at(h, exe + b->registry_code, 22, b->registry_code_bytes), 119, "Head Unit registry changed");
  h->checked = exe; h->has_checked = true; h->checked_game = s->base;
  h->setter = sr->Unit_set_mesh_visibility;
  h->observed = NULL;
}
typedef struct Registry { double address, objects, capacity, generations; NMap *types; } Registry;
static Registry registry(TfpHead *h) {   /* :122-127 */
  Registry r;
  uint8_t fields[32];
  r.address = ptr(h, h->exe + h->build->unit_registry);
  rd(h, r.address + 0x88, 32, fields);
  r.capacity = integer(fields, 16);
  CHECK(r.capacity > 0 && r.capacity <= 0x400000, 125, "Head Unit registry capacity changed");
  r.objects = pointer(h, fields, 0);
  r.generations = pointer(h, fields, 24);
  r.types = new_nmap(h);
  return r;
}
/* :128-146. false: nil. `context` NULL: a fresh registry(). */
static bool unit(TfpHead *h, bool has_ref, double ref, bool has_expected, double expected, Registry *context, double *object, uint8_t header[32]) {
  Registry fresh;
  CHECK(has_ref && ref > 0 && ref < NONE && ref == floor(ref), 129, "Head Unit reference invalid");
  if (!context) { fresh = registry(h); context = &fresh; }
  double index = lmod(ref, 0x400000), generation = lmod(floor(ref / 0x400000), 256);
  CHECK(index < context->capacity, 132, "Head Unit index changed");
  if (byte_at(h, context->generations + index) != generation) return false;
  *object = ptr(h, context->objects + index * 8);
  if (has_expected && expected != *object) return false;
  rd(h, *object, 32, header);
  if (byte_at(h, context->generations + index) != generation || ptr(h, context->objects + index * 8) != *object) return false;
  CHECK(integer(header, 8) == ref, 138, "Head Unit self reference changed");
  double vt = pointer(h, header, 0);
  if (!nget(context->types, vt)) {
    uint8_t methods[56];
    rd(h, vt + 0xC8, 56, methods);
    CHECK(pointer(h, methods, 48) == h->exe + h->build->renderer_method_6 && pointer(h, methods, 0) == h->exe + h->build->renderer_method_0,
          142, "Head renderer type changed");
    nset(context->types, vt);
  }
  return true;
}
static double mesh_fields(TfpHead *h, double object, bool *has_array, double *array) {   /* :147-151 */
  uint8_t fields[16];
  rd(h, object + 0xC8, 16, fields);
  double count = integer(fields, 0);
  CHECK(count <= 128, 149, "Head mesh count changed");
  *has_array = count > 0;
  *array = *has_array ? pointer(h, fields, 8) : 0;
  return count;
}
static Layout *mesh_layout(TfpHead *h, double object) {   /* :152-156 */
  Layout *layout = new_obj(h, K_LAYOUT, sizeof *layout);
  layout->count = mesh_fields(h, object, &layout->has_array, &layout->array);
  layout->len = (size_t)layout->count * 16;
  layout->bytes = calloc(1, layout->len + 1);
  for (size_t offset = 0; offset < layout->len; offset += 256) {
    size_t n = layout->len - offset < 256 ? layout->len - offset : 256;
    rd(h, layout->array + (double)offset, n, layout->bytes + offset);
  }
  return layout;
}
static Layout *index_layout(TfpHead *h, Layout *layout) {   /* :157-164 */
  NMap *indices = new_nmap(h);
  for (int index = 1; index <= (int)layout->count; index++) {
    double mesh = pointer(h, layout->bytes, (size_t)(index - 1) * 16);
    CHECK(!nget(indices, mesh), 161, "Head mesh object is ambiguous");
    nset(indices, mesh)->a = index;
  }
  layout->indices = indices;
  return layout;
}
static bool same_layout(const Layout *a, const Layout *b) {   /* count, array and bytes */
  return a->count == b->count && a->has_array == b->has_array && (!a->has_array || a->array == b->array)
    && a->len == b->len && memcmp(a->bytes, b->bytes, a->len) == 0;
}

/* :189-204. false: nil. */
static bool rig_mesh(TfpHead *h, TfpEngineUnit handle, const Pad *pad, double *out) {
  const TfpEngineIface *sr = h->engine;
  TfpEngineError error = {{0}};
  TfpEngineMesh mesh = NULL;
  bool present = false, material = false;
  double name = 0, node = 0, count = 0;
  if (!sr->Unit_has_mesh) no_function(h, 190, "has_mesh");
  if (!sr->Unit_has_mesh(sr->user, handle, pad->name, &present, &error)) engine_raise(h, &error);
  if (!present) return false;
  if (!sr->Unit_mesh) no_function(h, 193, "mesh");
  if (!sr->Unit_mesh(sr->user, handle, pad->name, &mesh, &error)) engine_raise(h, &error);
  CHECK(mesh, 193, "Named rig shoulder unavailable");
  if (!sr->Mesh_name) no_function(h, 194, "name");
  if (!sr->Mesh_name(sr->user, mesh, &name, &error)) engine_raise(h, &error);
  if (!sr->Mesh_node) no_function(h, 194, "node");
  if (!sr->Mesh_node(sr->user, mesh, &node, &error)) engine_raise(h, &error);
  if (!sr->Mesh_num_materials) no_function(h, 194, "num_materials");
  if (!sr->Mesh_num_materials(sr->user, mesh, &count, &error)) engine_raise(h, &error);
  if (!sr->Mesh_has_material) no_function(h, 195, "has_material");
  if (!sr->Mesh_has_material(sr->user, mesh, "m_armor_standard", &material, &error)) engine_raise(h, &error);
  /* A readable replacement is retired; an unavailable query keeps an old
   * lease pending rather than restoring into geometry we cannot identify. */
  if (lmod(name, 4294967296.0) != pad->hash || node != pad->node || count != 1 || !material) return false;
  double at = address(h, mesh);
  CHECK(at >= 65536 && at < HIGH, 202, "Rig shoulder address unavailable");
  *out = at;
  return true;
}
/* Beyond retail, round 38: one of the exosuit's meshes by name (Unit.has_mesh, Unit.mesh), proven by its name hash
 * (Mesh.name). false: the suit has no such mesh, or it is another. */
static bool cockpit_mesh(TfpHead *h, TfpEngineUnit handle, const Named *named, double *out) {
  const TfpEngineIface *sr = h->engine;
  TfpEngineError error = {{0}};
  TfpEngineMesh mesh = NULL;
  bool present = false;
  double name = 0;
  if (!sr->Unit_has_mesh || !sr->Unit_mesh || !sr->Mesh_name) return false;
  if (!sr->Unit_has_mesh(sr->user, handle, named->name, &present, &error)) engine_raise(h, &error);
  if (!present) return false;
  if (!sr->Unit_mesh(sr->user, handle, named->name, &mesh, &error)) engine_raise(h, &error);
  if (!mesh) return false;
  if (!sr->Mesh_name(sr->user, mesh, &name, &error)) engine_raise(h, &error);
  if (lmod(name, 4294967296.0) != named->hash) return false;
  double at = address(h, mesh);
  if (!(at >= 65536 && at < HIGH)) return false;
  *out = at;
  return true;
}
/* :168-182. false: nil. A layout is observed once per renderer in an operation; generation, world,
 * array and slot checks still surround every SDK write. */
static bool locate(TfpHead *h, Row *row, NMap *layouts, bool check_rig, double *index_out) {
  NEntry *known = nget(layouts, row->ref);
  Layout *layout = known ? (Layout *)known->obj : NULL;
  double object, array, pad_mesh;
  uint8_t header[32];
  bool has_array;
  if (!unit(h, true, row->ref, true, row->object, NULL, &object, header) || pointer(h, header, 24) != row->world) return false;
  if (row->rig && (!bytes_at(h, object + 0x358, 8, RIG_RESOURCE)
                   || (check_rig && row->rig_pad && !(rig_mesh(h, row->handle, row->rig_pad, &pad_mesh) && pad_mesh == row->mesh)))) return false;
  if (row->cockpit && !bytes_at(h, object + 0x358, 8, WALKER_RESOURCE)) return false;   /* beyond retail: not the exosuit any more */
  CHECK(handle_ref(h, row->handle) == row->ref, 174, "Head SDK handle changed");
  double count = mesh_fields(h, object, &has_array, &array);
  NEntry *index = layout ? nget(layout->indices, row->mesh) : NULL;
  if (!layout || layout->has_array != has_array || (has_array && layout->array != array) || layout->count != count
      || (index && ptr(h, array + (index->a - 1) * 16) != row->mesh)) {
    layout = index_layout(h, mesh_layout(h, object));
    nset(layouts, row->ref)->obj = &layout->o;
    index = nget(layout->indices, row->mesh);
  }
  if (!index) return false;
  *index_out = index->a;
  return true;
}
static double mask(TfpHead *h, const Row *row) { return byte_at(h, row->mesh + 0xDC); }   /* :183 */
static void set_pass(TfpHead *h, Row *row, double index, bool visible, const char *pass) {   /* :184-188 */
  TfpEngineError error = {{0}};
  CHECK(current_setter(h) == row->setter, 185, "Head mesh SDK binding ownership changed");
  if (!visible && !strcmp(pass, "default")) h->watch.turned_off += 1;   /* beyond retail, for the log: the engine is asked */
  if (!row->setter(h->engine->user, row->handle, (int)index, visible, pass, &error)) engine_raise(h, &error);
  CHECK(current_setter(h) == row->setter, 187, "Head mesh SDK binding changed during visibility update");
}
static const Pass *passes(const Row *row, int *count) {   /* :10 */
  if (row->cockpit) { *count = 1; return CAMERA_ONLY; }   /* beyond retail, round 38 */
  if (row->shadow_only) { *count = 1; return SHADOW_ONLY; }
  *count = 2;
  return row->shadow_suppressed ? HIDDEN_NO_SHADOW : PASSES;
}

/* ---- restore (:205-236) ---- */
typedef struct Restore { const char *key; Row *row; NMap *layouts; const TfpVisSnapshot *exiting; const Pass *pass; } Restore;
static void restore_pass(TfpHead *h, void *arg) {   /* :217-231 */
  Restore *q = arg;
  Row *row = q->row;
  const Pass *pass = q->pass;
  double index;
  CHECK(locate(h, row, q->layouts, true, &index), 218, "Head mesh retired during restore");
  double before = mask(h, row);
  if (has(before, pass->mask) != has(row->written, pass->mask)) {
    h->foreign_masks += 1;
    SEntry *ignored = sset(h->ignored, q->key);
    ignored->num = assign(ignored->num, pass->mask, true);
  } else {
    double unused;
    if (pass->mask == 1 && has(row->before, 1)) row->restoring_default = true;
    set_pass(h, row, index, has(row->before, pass->mask), pass->name);
    CHECK(locate(h, row, q->layouts, true, &unused) && mask(h, row) == assign(before, pass->mask, has(row->before, pass->mask)),
          226, "Head mesh pass restore readback failed");
    h->restores += 1;
  }
  row->bits = assign(row->bits, pass->mask, false);
}
static void restore(TfpHead *h, void *arg) {
  Restore *q = arg;
  Row *row = q->row;
  const TfpVisSnapshot *exiting = q->exiting;
  double index;
  if (!locate(h, row, q->layouts, true, &index)) { h->retired += 1; sdel(h->owned, q->key); return; }
  double current = mask(h, row);
  /* Native exit can publish a complete visible mask after our shadow-only
   * 0->2 write. That publication supersedes the old visibility lease;
   * clearing its shadow bit would incorrectly turn TPV255 into253. */
  if (!row->restoring_default && has(current, 1) && !has(row->written, 1)
      && (current == 255 || (exiting && exiting->camera_kind == 4 && tfp_vis_identity_equal(&exiting->player_identity, &row->owner)
                             && exiting->body == row->body_ref))) { sdel(h->owned, q->key); return; }
  char problem[TFP_VIS_TEXT];
  bool has_problem = false;
  int count;
  const Pass *list = passes(row, &count);
  for (int i = 0; i < count; i++) if (has(row->bits, list[i].mask)) {
    q->pass = &list[i];
    if (!protect(h, restore_pass, q)) { has_problem = true; memcpy(problem, h->error.text, sizeof problem); }
  }
  if (row->bits == 0) sdel(h->owned, q->key);
  CHECK(!has_problem, 235, problem);
}
static double count_owned(TfpHead *h) {   /* :237-247 */
  double total = 0, head = 0, torso = 0, shoulder = 0, body = 0, backpack = 0, shadows = 0, limbs = 0, cockpit = 0, gear = 0;
  for (size_t i = 0; i < h->owned->n; i++) {
    const Row *row = (const Row *)h->owned->e[i].obj;
    total += 1;
    if (row->shadow_suppressed && has(row->bits, 2)) shadows += 1;
    if (row->shadow_only) continue;
    if (row->part == PART_TORSO) torso += 1; else if (row->part == PART_SHOULDER) shoulder += 1;
    else if (row->part == PART_BODY) body += 1; else if (row->part == PART_BACKPACK) backpack += 1;
    else if (row->part == PART_LIMB) limbs += 1; else if (row->part == PART_COCKPIT) cockpit += 1;
    else if (row->part == PART_GEAR) gear += 1; else head += 1;
  }
  h->hidden_limbs = limbs; h->hidden_cockpit = cockpit; h->hidden_gear = gear;
  h->hidden = total; h->hidden_head = head; h->hidden_torso = torso; h->hidden_shoulders = shoulder;
  h->hidden_body = body; h->hidden_backpack = backpack;
  h->shadows_disabled = shadows;
  return total;
}
static bool stop(TfpHead *h, TfpVisText *why) {   /* :249-256 */
  char reason[TFP_VIS_TEXT];
  bool has_reason = false, has_exiting = false;
  TfpVisSnapshot exiting;
  TfpVisText unused;
  NMap *layouts = new_nmap(h);
  h->steady = NULL;
  h->watch.put_back += (double)h->owned->n;   /* beyond retail: for the log */
  if (h->owned->n) has_exiting = view_snapshot(h, &exiting, &unused);
  SMap *keys = skeys(h, h->owned);
  for (size_t i = 0; i < keys->n; i++) {
    SEntry *live = sget(h->owned, keys->e[i].key);
    if (!live) continue;
    Restore q = {keys->e[i].key, (Row *)live->obj, layouts, has_exiting ? &exiting : NULL, NULL};
    if (!protect(h, restore, &q)) { has_reason = true; memcpy(reason, h->error.text, sizeof reason); }
  }
  if (count_owned(h) > 0) {
    report(h, TFP_HEAD_CLEANUP_PENDING, has_reason ? reason : "Head mesh restoration pending");
    if (why) *why = h->reason;
    return false;
  }
  h->identity.present = false; h->observed = NULL; h->ignored = new_smap(h); h->has_epoch = false; h->seat = false;
  report(h, TFP_HEAD_IDLE, NULL);
  if (why) why->present = false;
  return true;
}

/* ---- collect (:304-372) ---- */
typedef struct Collect {
  double ref; Spec *spec; const TfpVisSnapshot *s; Registry *context; double body; const uint8_t *body_header;
  double world_native, base; bool unchanged;
  Layout *layout; bool changed;   /* results */
} Collect;
static void collect(TfpHead *h, void *arg) {
  Collect *q = arg;
  Spec *spec = q->spec;
  const TfpVisSnapshot *s = q->s;
  double ref = q->ref, body = q->body, object;
  uint8_t header[32], resource[8] = {0};
  bool found = true;
  if (spec->body_only) { object = body; memcpy(header, q->body_header, 32); }
  else found = unit(h, true, ref, false, 0, q->context, &object, header);
  CHECK(found, 307, "Head customization generation retired");
  /* Beyond retail, round 38: in a seat a clothing renderer may hang on the body or on the first-person rig (the kept
   * limbs of retail's keep(), :509-522); both are the diver's own. */
  double seat_parent = 0;
  bool seat_attached = false;
  if (spec->seat && !spec->body_only) {
    seat_parent = ptr(h, object + 0x1D0);
    seat_attached = spec->gear ? seat_parent == spec->seat_parent && gear_chain(h, seat_parent, body)   /* round 43: where the walk found it */
      : seat_parent == body;
    if (!seat_attached && !spec->gear && s->has_viewmodel && s->viewmodel > 0 && s->viewmodel < NONE && s->viewmodel == floor(s->viewmodel)) {
      double rig;
      uint8_t rig_header[32];
      seat_attached = unit(h, true, s->viewmodel, false, 0, q->context, &rig, rig_header) && seat_parent == rig && pointer(h, rig_header, 24) == q->world_native;
    }
  }
  const bool in_world = pointer(h, header, 24) == q->world_native;
  bool on_body = false;
  if (in_world && !spec->body_only && !spec->rig && !spec->model_shadow && !spec->cockpit && !spec->seat) {
    const double parent = ptr(h, object + 0x1D0);
    on_body = parent == body;
    /* A held shield can still be in the backpack slot. A backpack on the
     * current first-person rig uses the game's visibility. */
    if (!on_body && spec->part == PART_BACKPACK && s->has_viewmodel && s->viewmodel > 0 && s->viewmodel < NONE
        && s->viewmodel == floor(s->viewmodel)) {
      double rig;
      uint8_t rig_header[32];
      if (unit(h, true, s->viewmodel, false, 0, q->context, &rig, rig_header) && parent == rig
          && pointer(h, rig_header, 24) == q->world_native) {
        spec->rows = NULL;
        spec->layout = NULL;
        return;
      }
    }
  }
  CHECK(in_world
        && ((spec->body_only && object == body) || (spec->rig && s->has_viewmodel && ref == s->viewmodel)
            || (spec->model_shadow && ptr(h, object + 0x1D0) == spec->model_parent)
            || (spec->cockpit && bytes_at(h, object + 0x358, 8, WALKER_RESOURCE))   /* beyond retail: the exosuit, by its resource */
            || (spec->seat && !spec->body_only && seat_attached)
            || on_body),
        308, "Head customization attachment changed");
  NEntry *held = nget(h->handles, ref);
  CHECK(held && held->flag, 312, "Head SDK Unit handle unavailable");
  TfpEngineUnit handle = held->raw;
  CHECK(handle_ref(h, handle) == ref, 313, "Head SDK handle changed");
  if (spec->rig) rd(h, object + 0x358, 8, resource);
  bool is_rig = spec->rig && memcmp(resource, RIG_RESOURCE, 8) == 0;
  Layout *layout;
  if (spec->rig && !is_rig) {
    layout = new_obj(h, K_LAYOUT, sizeof *layout);
    layout->bytes = calloc(1, 1);
    layout->indices = new_nmap(h);
  } else layout = mesh_layout(h, object);
  Layout *old = q->unchanged ? spec->layout : NULL;
  bool same = old && spec->has_object && spec->object == object && spec->has_resource == spec->rig
    && (!spec->rig || memcmp(spec->resource, resource, 8) == 0) && same_layout(old, layout);
  if (same) layout = old;
  if (same && spec->has_retry) {
    double now = h->io->clock(h->io->user);
    if (now >= spec->retry - .5 && now < spec->retry) { q->layout = layout; q->changed = false; return; }
  }
  bool changed = !same || spec->has_retry;
  if (!same || spec->has_retry) {
    if (!same) layout = index_layout(h, layout);
    /* A weapon-tree change can rebuild specs while these renderers
     * remain unchanged. Keep their last observation even when they
     * own no bits, so a foreign pass change is not mistaken for an
     * unseen native baseline. This history cannot authorize a write. */
    const Observed *seen = h->observed;
    const NEntry *previous = seen && tfp_vis_identity_equal(&seen->owner, &s->player_identity) && seen->body_ref == s->body
      && seen->body == body && seen->world == q->world_native && seen->customization == q->base ? nget(seen->refs, ref) : NULL;
    const SMap *history = previous ? ((const Spec *)previous->obj)->rows : NULL;
    spec->rows = new_smap(h);
    spec->layout = layout; spec->object = object; spec->has_object = true;
    spec->has_resource = spec->rig; memcpy(spec->resource, resource, 8);
    spec->has_retry = false;
    const Pad *selected[2] = {NULL, NULL};
    double selected_mesh[2] = {0, 0};
    bool has_selected = false;
    /* Beyond retail, round 38: the exosuit's body mesh and its levels of detail, by name; nothing else of the suit. */
    double walker[sizeof WALKER_MESHES / sizeof *WALKER_MESHES];
    size_t walker_count = 0;
    for (size_t i = 0; spec->cockpit && i < sizeof WALKER_MESHES / sizeof *WALKER_MESHES; i++) {
      double mesh;
      if (cockpit_mesh(h, handle, &WALKER_MESHES[i], &mesh) && nget(layout->indices, mesh)) walker[walker_count++] = mesh;
    }
    if (is_rig) {
      CHECK(layout->count == 5, 339, "Known rig shoulder layout changed");
      has_selected = true;
      for (int i = 0; i < 2; i++) {
        double mesh;
        CHECK(rig_mesh(h, handle, &RIG_PADS[i], &mesh), 341, "Rig shoulder mesh identity changed");
        CHECK(nget(layout->indices, mesh) && !(i == 1 && selected_mesh[0] == mesh), 342, "Named shoulder is not a unique current rig mesh");
        selected[i] = &RIG_PADS[i]; selected_mesh[i] = mesh;
      }
    }
    for (size_t i = 0; i < layout->indices->n; i++) {
      double mesh = layout->indices->e[i].key;
      const Pad *pad = has_selected ? (selected_mesh[0] == mesh ? selected[0] : selected_mesh[1] == mesh ? selected[1] : NULL) : NULL;
      if (!(!spec->rig || spec->shadow_rig || pad)) continue;
      if (spec->cockpit) {   /* beyond retail */
        bool named = false;
        for (size_t w = 0; w < walker_count; w++) named = named || walker[w] == mesh;
        if (!named) continue;
      }
      char key[KEY];
      make_key(key, ref, mesh);
      const SEntry *past = sget(history, key);
      Row *earlier = past ? (Row *)past->obj : NULL;
      if (earlier && (!tfp_vis_identity_equal(&earlier->owner, &s->player_identity) || earlier->body_ref != s->body
                      || earlier->handle != handle || earlier->setter != h->setter || earlier->part != spec->part)) earlier = NULL;
      const SEntry *mine = sget(h->owned, key);
      Row *existing = mine ? (Row *)mine->obj : earlier;
      bool shadow_suppressed = spec->shadow_rig || spec->model_shadow || spec->seat;
      bool shadow_only = spec->model_shadow || (spec->shadow_rig && !pad);
      Row *row = existing && existing->object == object && existing->body_object == body
        && existing->shadow_suppressed == shadow_suppressed && existing->shadow_only == shadow_only
        && existing->has_model_parent == spec->has_model_parent && (!spec->has_model_parent || existing->model_parent == spec->model_parent)
        && existing->seat == spec->seat && existing->cockpit == spec->cockpit && existing->seat_parent == seat_parent && existing->gear == spec->gear
        && existing->cape == spec->cape
        ? existing : NULL;
      if (!row) {
        row = new_obj(h, K_ROW, sizeof *row);
        row->ref = ref; row->object = object; row->world = q->world_native; row->handle = handle; row->mesh = mesh;
        row->setter = h->setter; row->body_ref = s->body; row->body_object = body; row->customization = q->base;
        row->owner = s->player_identity;
      }
      memcpy(row->offsets, spec->offsets, sizeof row->offsets); row->offset_count = spec->offset_count;
      row->part = spec->part; row->body_only = spec->body_only; row->rig = spec->rig; row->seat = spec->seat; row->cockpit = spec->cockpit; row->seat_parent = seat_parent; row->gear = spec->gear; row->cape = spec->cape;
      row->has_backpack = spec->has_backpack; row->backpack = spec->backpack;
      row->rig_pad = pad;
      row->shadow_suppressed = shadow_suppressed;
      row->shadow_only = shadow_only;
      row->has_model_owner = spec->has_model_owner; row->model_owner = spec->model_owner;
      row->has_model_parent = spec->has_model_parent; row->model_parent = spec->model_parent;
      sset(spec->rows, key)->obj = &row->o;
    }
  }
  for (size_t i = 0; spec->rows && i < spec->rows->n; i++) {
    Row *row = (Row *)spec->rows->e[i].obj;
    row->current = mask(h, row);
  }
  q->layout = layout; q->changed = changed;
}

/* Beyond retail, round 80, for the log only: every appearance slot's renderer, what it hangs on and the pass masks of
 * its meshes (bit 0 the camera's, bit 1 the shadow's), and the first-person rig's own meshes: what is drawn round the
 * eye with an armour the harness cannot put on (heavy collars). Reads only; at most SLOTS_REPORTS a run, once for each
 * camera kind change after a cape line. */
#define SLOTS_REPORTS 6
typedef struct SlotsProbe { const TfpVisSnapshot *s; double body; const uint8_t *appearance; } SlotsProbe;
static void slots_probe(TfpHead *h, void *arg) {
  const SlotsProbe *q = arg;
  Registry context = registry(h);
  double rig = 0, object;
  uint8_t header[32];
  if (q->s->has_viewmodel && q->s->viewmodel > 0 && q->s->viewmodel < NONE && q->s->viewmodel == floor(q->s->viewmodel)
      && !unit(h, true, q->s->viewmodel, false, 0, &context, &rig, header)) rig = 0;
  char line[400];
  static const char *const NAMES[] = {"helmet", "cape", "torso", "hips", "left leg", "right leg", "left arm", "right arm", "left shoulder", "right shoulder"};
  for (int layer = 0; layer <= 2; layer++) for (int slot = 0; slot < 10; slot++) {
    const double ref = integer(q->appearance, (size_t)(layer * 40 + slot * 4));
    if (ref == 0 || ref == NONE) continue;
    if (!unit(h, true, ref, false, 0, &context, &object, header)) continue;
    const double parent = ptr(h, object + 0x1D0), count = u32(h, object + 0xC8), array = ptr(h, object + 0xD0);
    size_t at = (size_t)snprintf(line, sizeof line, "FPV head visibility: slots (kind %.0f): layer %d slot %d (%s) %#llx on the %s, %.0f meshes:",
                                 q->s->camera_kind, layer, slot, NAMES[slot], (unsigned long long)ref,
                                 parent == q->body ? "body" : rig && parent == rig ? "rig" : "other", count);
    for (double i = 0; i < count && i < 24 && at + 6 < sizeof line; i++)
      at += (size_t)snprintf(line + at, sizeof line - at, " %.0f", byte_at(h, ptr(h, array + i * 16) + 0xDC));
    h->io->log(h->io->user, line);
  }
  if (rig) {
    const double count = u32(h, rig + 0xC8), array = ptr(h, rig + 0xD0);
    size_t at = (size_t)snprintf(line, sizeof line, "FPV head visibility: slots (kind %.0f): the rig %#llx, %.0f meshes:", q->s->camera_kind,
                                 (unsigned long long)q->s->viewmodel, count);
    for (double i = 0; i < count && i < 24 && at + 6 < sizeof line; i++)
      at += (size_t)snprintf(line + at, sizeof line - at, " %.0f", byte_at(h, ptr(h, array + i * 16) + 0xDC));
    h->io->log(h->io->user, line);
  }
}
static void slots_report(TfpHead *h, const TfpVisSnapshot *s) {
  if (!h->io->log || !h->observed || !(tfp_head_parts & PARTS_CAPE) || h->slots_reports >= SLOTS_REPORTS || s->camera_kind == h->slots_kind) return;
  h->slots_kind = s->camera_kind; h->slots_reports += 1;
  SlotsProbe q = {s, h->observed->body, h->observed->appearance};
  TfpVisText keep = h->error;
  if (!protect(h, slots_probe, &q)) h->io->log(h->io->user, "FPV head visibility: slots: not read");
  h->error = keep;
}

/* Beyond retail, round 80: one line when the cape slot's answer changes. */
static bool cape_report(TfpHead *h) {
  if (!h->cape_seen || !h->io->log || !(tfp_head_parts & PARTS_CAPE) || h->cape_reports >= CAPE_REPORTS) return false;
  static const char *const WHY[] = {"none", "hidden", "left drawn: the cape option is off or full body", "left drawn: the body or the rig",
                                    "left drawn: the backpack", "left drawn: another slot names it", "left drawn: a kept limb shares it"};
  char text[256];
  size_t at = 0;
  for (int layer = 0; layer <= 2; layer++) {
    double rows = 0, drawn = 0;
    char masks[48] = "";
    size_t m = 0;
    for (size_t r = 0; h->cape_why[layer] == CAPE_TAKEN && r < h->owned->n; r++) {
      const Row *row = (const Row *)h->owned->e[r].obj;
      if (row->ref == h->cape_ref[layer] && !row->seat) { rows += 1; drawn += has(row->current, 1); }
    }
    /* the masks of all its meshes as last read (owned or not), for the log */
    const NEntry *spec_entry = h->cape_why[layer] == CAPE_TAKEN && h->observed ? nget(h->observed->refs, h->cape_ref[layer]) : NULL;
    const SMap *spec_rows = spec_entry ? ((const Spec *)spec_entry->obj)->rows : NULL;
    for (size_t r = 0; spec_rows && r < spec_rows->n && m + 5 < sizeof masks; r++)
      m += (size_t)snprintf(masks + m, sizeof masks - m, "%s%.0f", r ? "/" : "", ((const Row *)spec_rows->e[r].obj)->current);
    if (h->cape_why[layer] == CAPE_NONE) at += (size_t)snprintf(text + at, sizeof text - at, "%slayer %d none", layer ? "; " : "", layer);
    else at += (size_t)snprintf(text + at, sizeof text - at, "%slayer %d %#llx %s (%.0f rows owned, %.0f drawn%s%s)", layer ? "; " : "", layer,
                                (unsigned long long)h->cape_ref[layer], WHY[h->cape_why[layer]], rows, drawn, m ? ", masks " : "", masks);
    if (at >= sizeof text) at = sizeof text - 1;
  }
  if (!strcmp(text, h->cape_said)) return false;
  memcpy(h->cape_said, text, sizeof text);
  char line[320];
  snprintf(line, sizeof line, "FPV head visibility: cape slot: %s", text);
  h->io->log(h->io->user, line);
  h->cape_reports += 1;
  return true;
}

/* ---- inventory (:373-385) ---- */
typedef struct Inventory { TfpEngineWorld world; NMap *refs, *found; } Inventory;
static void inventory(TfpHead *h, void *arg) {
  Inventory *q = arg;
  const TfpEngineUnit *list = NULL;
  size_t count = 0;
  TfpEngineError error = {{0}};
  if (!h->engine->World_units(h->engine->user, q->world, &list, &count, &error)) engine_raise(h, &error);
  CHECK(list && count <= 131072, 374, "Head SDK Unit inventory unavailable");
  NMap *found = new_nmap(h);
  for (size_t i = 0; i < count; i++) {
    double ref = handle_ref(h, list[i]);
    const NEntry *wanted = nget(q->refs, ref);
    if (!wanted) continue;
    NEntry *seen = nget(found, ref);
    if (seen) {
      CHECK(((const Spec *)wanted->obj)->rig, 380, "Head SDK Unit reference is ambiguous");
      seen->flag = false; seen->raw = NULL;
    } else {
      seen = nset(found, ref);
      seen->flag = true; seen->raw = list[i];
    }
  }
  q->found = found;
}

/* ---- resolve (:386-542) ---- */
typedef struct Resolve { const TfpVisSnapshot *s; bool refresh; SMap *wanted; NMap *layouts; } Resolve;
typedef struct Keep { const TfpVisSnapshot *s; Registry *context; double body, world_native; NMap *kept, *kept_layouts; } Keep;
static void keep(TfpHead *h, Keep *k, double ref) {   /* :509-522 */
  double object, rig;
  uint8_t part_header[32], rig_header[32];
  if (ref == 0 || ref == NONE || nget(k->kept, ref)) return;
  CHECK(unit(h, true, ref, false, 0, k->context, &object, part_header), 511, "Kept limb generation retired");
  double parent = ptr(h, object + 0x1D0);
  if (parent != k->body) {
    bool found = unit(h, k->s->has_viewmodel, k->s->viewmodel, false, 0, k->context, &rig, rig_header);
    CHECK(found && parent == rig && pointer(h, rig_header, 24) == k->world_native, 515, "Kept limb rig attachment changed");
  }
  CHECK(pointer(h, part_header, 24) == k->world_native, 517, "Kept limb world changed");
  Layout *layout = mesh_layout(h, object);
  nset(k->kept, ref);
  NEntry *entry = nset(k->kept_layouts, ref);
  entry->obj = &layout->o; entry->a = object; entry->b = parent;
  for (int i = 1; i <= (int)layout->count; i++) nset(k->kept, pointer(h, layout->bytes, (size_t)(i - 1) * 16));
}
static Spec *new_spec(TfpHead *h, Part part) {
  Spec *spec = new_obj(h, K_SPEC, sizeof *spec);
  spec->part = part;
  return spec;
}
/* ---- beyond retail, round 43: gear hung on the body in a seat ----
 * The body's child list (unit +0x1D8 first child, +0x1E0 next sibling, +8 the child's reference, +0x1D0 its parent;
 * the walk of src/models.c), read without raising: one odd unit is left out, never the end of all hiding. Every
 * unit taken is proven like any renderer here (current generation, the object the registry holds, the renderer's
 * method table, the body's world) and is checked again by collect() and before each write. */
static bool valid_ptr(double v) { return v >= 65536 && v < HIGH; }
static bool soft_rd(TfpHead *h, double at, size_t n, uint8_t *out) {
  TfpVisText unused = {0};
  return at >= 65536 && at + (double)n < HIGH && n > 0 && n <= 256 && h->io->read(h->io->user, at, n, out, &unused);
}
static bool soft_ptr(TfpHead *h, double at, double *out) {   /* any value, 0 included */
  uint8_t b[8];
  if (!soft_rd(h, at, 8, b)) return false;
  *out = integer(b, 0) + integer(b, 4) * 4294967296.0;
  return true;
}
static double raw_ptr(const uint8_t *bytes, size_t offset) { return integer(bytes, offset) + integer(bytes, offset + 4) * 4294967296.0; }
/* unit() without raising. 0: the current unit at `expected`, of the renderer type; 1: not current; 2: another type. */
static int gear_unit(TfpHead *h, Registry *context, double ref, double expected, uint8_t header[32], double *vt) {
  uint8_t b[1], methods[56];
  double object;
  if (!(ref > 0 && ref < NONE && ref == floor(ref))) return 1;
  double index = lmod(ref, 0x400000), generation = lmod(floor(ref / 0x400000), 256);
  if (index >= context->capacity) return 1;
  if (!soft_rd(h, context->generations + index, 1, b) || b[0] != generation) return 1;
  if (!soft_ptr(h, context->objects + index * 8, &object) || object != expected) return 1;
  if (!soft_rd(h, object, 32, header) || integer(header, 8) != ref) return 1;
  if (!soft_rd(h, context->generations + index, 1, b) || b[0] != generation || !soft_ptr(h, context->objects + index * 8, &object)
      || object != expected) return 1;
  *vt = raw_ptr(header, 0);
  if (nget(context->types, *vt)) return 0;
  if (!valid_ptr(*vt) || !soft_rd(h, *vt + 0xC8, 56, methods) || raw_ptr(methods, 48) != h->exe + h->build->renderer_method_6
      || raw_ptr(methods, 0) != h->exe + h->build->renderer_method_0) return 2;
  nset(context->types, *vt);
  return 0;
}
/* `parent` is the body, or hangs under it by parent fields (+0x1D0) within GEAR_DEPTH levels. */
static bool gear_chain(TfpHead *h, double parent, double body) {
  for (int i = 0; i < GEAR_DEPTH && parent != body; i++) if (!valid_ptr(parent) || !soft_ptr(h, parent + 0x1D0, &parent)) return false;
  return parent == body;
}
typedef struct GearWalk {
  Registry *context;
  double body_ref, world_native, viewmodel, cockpit;
  bool has_viewmodel;
  NMap *listed;   /* reference -> a: 1 an appearance slot's, 2 the backpack */
} GearWalk;
static void gear_note(TfpHead *h, const char *note) { if (!strcmp(h->gear_walk, "complete")) snprintf(h->gear_walk, sizeof h->gear_walk, "stopped: %s", note); }
static void gear_list(TfpHead *h, GearWalk *w, double parent, double parent_ref, int depth) {
  double child, next;
  if (!soft_ptr(h, parent + 0x1D8, &child)) { gear_note(h, "a child list could not be read"); return; }
  for (int siblings = 0; child != 0; siblings++, child = next) {
    if (siblings == GEAR_SIBLINGS) { gear_note(h, "more than 32 units in one list"); return; }
    if (h->gear_seen_n == GEAR_MAX) { gear_note(h, "more than 64 units"); return; }
    uint8_t bytes[4], header[32];
    if (!valid_ptr(child) || !soft_rd(h, child + 8, 4, bytes) || !soft_ptr(h, child + 0x1E0, &next)) { gear_note(h, "a unit could not be read"); return; }
    for (int i = 0; i < h->gear_seen_n; i++) if (h->gear_seen[i].object == child) { gear_note(h, "a unit seen twice"); return; }
    GearSeen *g = &h->gear_seen[h->gear_seen_n++];
    memset(g, 0, sizeof *g);
    g->ref = integer(bytes, 0); g->object = child; g->parent = parent; g->parent_ref = parent_ref; g->depth = depth;
    double links, hashes, actual;
    if (soft_ptr(h, child + 0x98, &links) && valid_ptr(links) && soft_rd(h, links, 4, bytes)) {   /* the link of its root node */
      g->link = (uint32_t)integer(bytes, 0);
      g->has_node = (g->link & 0xFFFF) == 2; g->node = g->link >> 16;
      if (g->has_node && soft_rd(h, parent + 0x70, 4, bytes) && g->node < integer(bytes, 0) && soft_ptr(h, parent + 0xA0, &hashes)
          && valid_ptr(hashes) && soft_rd(h, hashes + g->node * 4.0, 4, bytes)) { g->hash = (uint32_t)integer(bytes, 0); g->has_hash = true; }
    }
    bool walk = false;
    const int kind = gear_unit(h, w->context, g->ref, child, header, &g->vtable);
    if (kind == 1) g->why = GEAR_RETIRED;
    else if (kind == 2) g->why = GEAR_FOREIGN;
    else {
      g->has_resource = soft_rd(h, child + 0x358, 8, g->resource);
      if (soft_rd(h, child + 0xC8, 4, bytes)) g->meshes = (uint32_t)integer(bytes, 0);
      const NEntry *listed = nget(w->listed, g->ref);
      if (w->has_viewmodel && g->ref == w->viewmodel) g->why = GEAR_RIG;
      else if (g->ref == w->cockpit || (g->has_resource && !memcmp(g->resource, WALKER_RESOURCE, 8))) g->why = GEAR_SUIT;
      else if (raw_ptr(header, 24) != w->world_native) g->why = GEAR_WORLD;
      else if (g->ref == w->body_ref || !soft_ptr(h, child + 0x1D0, &actual) || actual != parent) g->why = GEAR_PARENT;
      else { g->why = listed ? (listed->a == 2 ? GEAR_PACK : GEAR_SLOT) : GEAR_TAKEN; walk = true; }
    }
    if (walk && depth < GEAR_DEPTH) gear_list(h, w, child, g->ref, depth + 1);
    else if (walk && soft_ptr(h, child + 0x1D8, &actual) && actual != 0) gear_note(h, "deeper than 8 levels");
  }
}
static int gear_order(const void *a, const void *b) { const double *x = a, *y = b; return x[0] < y[0] ? -1 : x[0] > y[0]; }
static const char *gear_why(const GearSeen *g, char *buffer, size_t size) {
  switch (g->why) {
  case GEAR_TAKEN: return "gear";
  case GEAR_SLOT: return "already hidden: appearance slot";
  case GEAR_PACK: return "already hidden: backpack";
  case GEAR_RIG: return "left: the first-person rig, the game's own (nothing under it walked)";
  case GEAR_SUIT: return "left: the exosuit";
  case GEAR_FOREIGN: snprintf(buffer, size, "left: not a renderer unit (method table %#llx)", (unsigned long long)g->vtable); return buffer;
  case GEAR_RETIRED: return "left: reference not current";
  case GEAR_WORLD: return "left: in another world";
  case GEAR_PARENT: return "left: its parent field is not the unit it hangs under";
  }
  return "?";
}
/* Said after the update that walked (the game thread's tick: the module's own update), never from a render callback. */
static void gear_report(TfpHead *h) {
  if (!h->io->log) return;
  int taken = 0, listed = 0;
  double rows = 0;
  double per[GEAR_MAX] = {0};
  for (int i = 0; i < h->gear_seen_n; i++) {
    const GearSeen *g = &h->gear_seen[i];
    taken += g->why == GEAR_TAKEN; listed += g->why == GEAR_SLOT || g->why == GEAR_PACK;
    for (size_t r = 0; r < h->owned->n; r++) {
      const Row *row = (const Row *)h->owned->e[r].obj;
      if (row->ref == g->ref && row->seat) per[i] += 1;
    }
    if (g->why == GEAR_TAKEN) rows += per[i];
  }
  char line[TFP_VIS_TEXT + 64];
  snprintf(line, sizeof line, "FPV head visibility: seat gear: %d units under the body, %d hidden as gear (%.0f rows), %d already hidden by the "
           "slots or the backpack, %d left; walk %s", h->gear_seen_n, taken, rows, listed, h->gear_seen_n - taken - listed, h->gear_walk);
  h->io->log(h->io->user, line);
  for (int i = 0; i < h->gear_seen_n; i++) {
    const GearSeen *g = &h->gear_seen[i];
    char node[64], resource[24], why[96];
    if (g->has_hash) snprintf(node, sizeof node, "%u (hash 0x%08x)", g->node, g->hash);
    else if (g->has_node) snprintf(node, sizeof node, "%u (name not read)", g->node);
    else if (g->link) snprintf(node, sizeof node, "? (root link %#x)", g->link);
    else snprintf(node, sizeof node, "? (links not read)");
    if (g->has_resource) {
      unsigned long long value = 0;
      for (int b = 7; b >= 0; b--) value = value << 8 | g->resource[b];
      snprintf(resource, sizeof resource, "0x%016llx", value);
    } else snprintf(resource, sizeof resource, "not read");
    snprintf(line, sizeof line, "FPV head visibility: seat gear: unit %d/%d %#llx (depth %d) under %#llx at node %s, resource %s, %u meshes, "
             "%.0f rows hidden: %s", i + 1, h->gear_seen_n, (unsigned long long)g->ref, g->depth, (unsigned long long)g->parent_ref, node,
             resource, g->meshes, per[i], g->why == GEAR_TAKEN && per[i] == 0 && g->meshes > 0
             ? "gear, but no rows taken yet (no engine handle for it, or its meshes not read this frame)" : gear_why(g, why, sizeof why));
    h->io->log(h->io->user, line);
  }
  h->gear_reports += 1;
  h->gear_say = false;
}
static bool blob_equal(bool has_a, const uint8_t *a, size_t a_len, bool has_b, const uint8_t *b, size_t b_len) {
  if (!has_a || !has_b) return has_a == has_b;
  return a_len == b_len && memcmp(a, b, a_len) == 0;
}
static void resolve(TfpHead *h, void *arg) {
  Resolve *q = arg;
  const TfpVisSnapshot *s = q->s;
  const TfpEngineIface *sr;
  TfpEngineError error = {{0}};
  contract(h, s);
  sr = h->engine;
  Registry context = registry(h);
  double body;
  uint8_t header[32];
  CHECK(unit(h, true, s->body, false, 0, &context, &body, header), 389, "Head body generation retired");
  double world_native = pointer(h, header, 24);
  TfpEngineWorld world = NULL;
  if (!sr->Application_main_world(sr->user, &world, &error)) engine_raise(h, &error);
  CHECK(world && world_address(h, world) == world_native, 391, "Head SDK world changed");
  CHECK(s->avatar_index >= 0 && s->avatar_index < 8, 392, "Head avatar index changed");
  double base = s->avatar_owner + h->build->appearance + s->avatar_index * 0x1B8;
  uint8_t appearance[120];
  rd(h, base + 0xDC, 120, appearance);
  bool full_body = h->io->full_body && h->io->full_body(h->io->user);
  bool hide_torso = h->io->hide_torso && h->io->hide_torso(h->io->user);
  /* Menu option: leave the torso meshes drawn in the ordinary (head, torso and shoulders hidden) view.
   * Never while the first-person rig is up (native request): its arms do not join the body's torso.
   * Nor while something is being drawn or put away: through a swap the camera is held at the rig's eye,
   * which sits in the body's neck and back. The torso appears once the rig-less state has been steady
   * for TORSO_SETTLE seconds, and (round 44) once the camera no longer holds or lets go that eye: a throw holds it
   * for TFP_ACTION_EYE_IDLE_MS (900) of this state and lets it go over 300 to 450 ms more (TfpHeadIo.eye_held). */
  const uint8_t *bytes = s->controller_bytes;
  bool steady = s->camera_kind == 4 && s->has_controller_bytes && s->controller_len >= 6
    && bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 0 && bytes[5] == 0;
  double now = h->io->clock(h->io->user);
  if (!steady) h->has_torso_steady_since = false;
  else if (!h->has_torso_steady_since || now < h->torso_steady_since) { h->torso_steady_since = now; h->has_torso_steady_since = true; }
  bool settled = h->has_torso_steady_since && now - h->torso_steady_since >= TORSO_SETTLE;
  bool show_torso = !full_body && settled && h->io->show_torso && h->io->show_torso(h->io->user)
    && !(h->io->eye_held && h->io->eye_held(h->io->user, s));
  /* Beyond retail, round 38: in an exosuit's seat the whole diver is out of sight whatever the options say, and the
   * suit may be seen through (TfpHeadIo.seat, .cockpit). */
  const bool seat = in_seat(h, s);
  double cockpit = 0;
  if (seat && h->io->cockpit && !(h->io->cockpit(h->io->user, s, &cockpit) && cockpit > 0 && cockpit < NONE && cockpit == floor(cockpit)
                                  && cockpit != s->body && !(s->has_viewmodel && cockpit == s->viewmodel))) cockpit = 0;
  h->seat = seat;
  if (seat) full_body = hide_torso = show_torso = false;
  bool has_models = false, has_model_signature = false;
  const uint8_t *model_signature = NULL;
  size_t model_signature_len = 0;
  if (!full_body && !seat && h->models) {
    has_models = tfp_model_shadow_probe(h->models, s, appearance, 120, &model_signature, &model_signature_len);
    has_model_signature = true;
    h->has_model_shadow_error = !has_models;
    if (!has_models) {
      free(h->model_shadow_error);
      h->model_shadow_error = malloc(model_signature_len + 1);
      memcpy(h->model_shadow_error, model_signature, model_signature_len + 1);
      h->model_shadow_error_len = model_signature_len;
    }
  } else h->has_model_shadow_error = false;
  static const int KEPT_FULL[] = {3, 4, 5, 6, 7, 8, 9}, KEPT[] = {3, 4, 5, 6, 7};
  const int *kept_slots = full_body && hide_torso ? KEPT_FULL : KEPT;
  int kept_count = seat ? 0 : full_body && hide_torso ? 7 : 5;   /* a seat keeps nothing */
  bool rig_capable = sr->Unit_has_mesh && sr->Unit_mesh && sr->Mesh_name && sr->Mesh_node && sr->Mesh_num_materials && sr->Mesh_has_material;
  TfpHeadBackpack backpack;
  TfpVisText unused;
  bool has_backpack = h->io->backpack && h->io->backpack(h->io->user, s, &backpack, &unused) == 1;
  Observed *previous = h->observed;
  /* Beyond retail, round 43: in a seat, the units hung on the body (src/head_visibility.h TfpHeadIo.seat). */
  int gear_n = 0;
  double gear[GEAR_MAX][2];
  if (seat) {
    NMap *listed = new_nmap(h);
    for (int at = 0; at < 120; at += 4) {
      const double ref = integer(appearance, (size_t)at);
      if (ref != 0 && ref != NONE) nset(listed, ref)->a = 1;
    }
    if (has_backpack && !nget(listed, backpack.ref)) nset(listed, backpack.ref)->a = 2;
    GearWalk walk = {&context, s->body, world_native, s->viewmodel, cockpit, s->has_viewmodel, listed};
    h->gear_seen_n = 0;
    snprintf(h->gear_walk, sizeof h->gear_walk, "complete");
    gear_list(h, &walk, body, s->body, 1);
    for (int i = 0; i < h->gear_seen_n; i++) if (h->gear_seen[i].why == GEAR_TAKEN) {
      gear[gear_n][0] = h->gear_seen[i].ref; gear[gear_n][1] = h->gear_seen[i].parent; gear_n++;
    }
    qsort(gear, (size_t)gear_n, sizeof gear[0], gear_order);
    const bool gear_changed = !previous || !previous->seat || previous->gear_n != gear_n || memcmp(previous->gear, gear, sizeof gear[0] * (size_t)gear_n);
    if (h->gear_reports == 0 || (gear_changed && h->gear_reports < GEAR_REPORTS)) h->gear_say = true;
  }
  bool unchanged = previous && tfp_vis_identity_equal(&previous->owner, &s->player_identity) && previous->body == body
    && previous->body_ref == s->body && previous->world == world_native && previous->sdk_world == world && previous->customization == base
    && blob_equal(previous->pack_identity.present, previous->pack_identity.bytes, previous->pack_identity.len,
                  has_backpack && backpack.identity.present, backpack.identity.bytes, backpack.identity.len)
    && memcmp(previous->appearance, appearance, 120) == 0
    && previous->has_viewmodel == s->has_viewmodel && (!s->has_viewmodel || previous->viewmodel == s->viewmodel)
    && previous->rig_capable == rig_capable && previous->full_body == full_body && previous->hide_torso == hide_torso
    && previous->show_torso == show_torso && previous->seat == seat && previous->cockpit == cockpit
    && previous->gear_n == gear_n && !memcmp(previous->gear, gear, sizeof gear[0] * (size_t)gear_n)   /* beyond retail, round 43 */
    && blob_equal(previous->has_model_signature, previous->model_signature, previous->model_signature_len,
                  has_model_signature, model_signature, model_signature_len);
  NMap *refs = unchanged ? previous->refs : new_nmap(h);
  bool changed = !unchanged || q->refresh;
  if (!unchanged && seat) {
    /* Beyond retail, round 38: every slot of the three layers (a renderer named by several slots keeps the first
     * one's part), the backpack and the body's own meshes, camera and shadow; nothing kept, no rig, no model
     * shadows. Then the exosuit, when one is asked for. */
    for (int layer = 0; layer <= 2; layer++) for (int slot = 0; slot < 10; slot++) {
      int offset = layer * 40 + slot * 4;
      double ref = integer(appearance, (size_t)offset);
      if (ref == 0 || ref == NONE) continue;
      CHECK(ref != s->body && !(s->has_viewmodel && ref == s->viewmodel), 436, "Customization reference overlaps player rig");
      NEntry *entry = nget(refs, ref);
      if (!entry) {
        const Part part = slot == 0 ? PART_HEAD : slot == 2 ? PART_TORSO : slot >= 8 ? PART_SHOULDER : PART_LIMB;
        Spec *spec = new_spec(h, part);
        spec->seat = true;
        entry = nset(refs, ref); entry->obj = &spec->o;
      }
      Spec *spec = (Spec *)entry->obj;
      if (spec->offset_count < 8) spec->offsets[spec->offset_count++] = 0xDC + offset;
    }
    if (has_backpack && backpack.ref != s->body && !nget(refs, backpack.ref)) {
      Spec *spec = new_spec(h, PART_BACKPACK);
      spec->seat = true; spec->has_backpack = backpack.identity.present; spec->backpack = backpack.identity;
      nset(refs, backpack.ref)->obj = &spec->o;
    }
    Spec *body_spec = new_spec(h, PART_BODY);
    body_spec->body_only = true; body_spec->seat = true;
    nset(refs, s->body)->obj = &body_spec->o;
    if (cockpit > 0 && !nget(refs, cockpit)) {
      Spec *spec = new_spec(h, PART_COCKPIT);
      spec->cockpit = true;
      nset(refs, cockpit)->obj = &spec->o;
    }
    for (int i = 0; i < gear_n; i++) if (!nget(refs, gear[i][0])) {   /* round 43: the gear, camera and shadow, as the slots */
      Spec *spec = new_spec(h, PART_GEAR);
      spec->seat = spec->gear = true; spec->seat_parent = gear[i][1];
      nset(refs, gear[i][0])->obj = &spec->o;
    }
  } else if (!unchanged) {
    for (int layer = 0; layer <= 2; layer++) for (size_t i = 0; i < 4; i++) {
      const Selected *selected = &SELECTED[i];
      if (!(tfp_head_parts & (1u << selected->part))) continue;   /* beyond retail; all parts by default */
      if (!((!full_body && !(show_torso && selected->part == PART_TORSO)) || selected->part == PART_HEAD
            || (hide_torso && selected->part == PART_TORSO))) continue;
      int offset = layer * 40 + selected->slot * 4;
      double ref = integer(appearance, (size_t)offset);
      if (ref == 0 || ref == NONE) continue;
      CHECK(ref != s->body && !(s->has_viewmodel && ref == s->viewmodel), 436, "Customization reference overlaps player rig");
      NEntry *entry = nget(refs, ref);
      CHECK(!entry || ((Spec *)entry->obj)->part == selected->part, 437, "Head and torso share an ambiguous renderer");
      if (!entry) { entry = nset(refs, ref); entry->obj = &new_spec(h, selected->part)->o; }
      Spec *spec = (Spec *)entry->obj;
      if (spec->offset_count < 8) spec->offsets[spec->offset_count++] = 0xDC + offset;
    }
    /* Beyond retail, round 80: the cape slot (1). Every armour names a cape-slot piece of its own (the game data of
     * build 25480438: content/fac_helldivers/capes/medium_cape or shock_trooper_cape), and the heavy ones' is a mantle
     * over both shoulders and the collar, which retail never read: it stood in the view at the hip and filled it
     * whenever the eye passed behind the head (swaps, pick-ups). It goes as the shoulders go (camera pass, shadow
     * kept). A renderer another slot or the backpack already names, or that a kept limb shares, is left drawn. */
    h->cape_seen = true;
    for (int layer = 0; layer <= 2; layer++) {
      const int offset = layer * 40 + 1 * 4;
      const double ref = integer(appearance, (size_t)offset);
      h->cape_ref[layer] = ref; h->cape_why[layer] = CAPE_NONE;
      if (ref == 0 || ref == NONE) continue;
      h->cape_why[layer] = CAPE_OFF;
      if (!(tfp_head_parts & PARTS_CAPE) || full_body) continue;
      h->cape_why[layer] = CAPE_RIG;
      if (ref == s->body || (s->has_viewmodel && ref == s->viewmodel)) continue;
      h->cape_why[layer] = CAPE_PACK;
      if (has_backpack && ref == backpack.ref) continue;
      h->cape_why[layer] = CAPE_NAMED;
      NEntry *entry = nget(refs, ref);
      if (entry && !((Spec *)entry->obj)->cape) continue;
      bool shared = false;
      for (int kl = 0; kl <= 2; kl++) for (int i = 0; i < kept_count; i++)
        shared = shared || integer(appearance, (size_t)(kl * 40 + kept_slots[i] * 4)) == ref;
      h->cape_why[layer] = CAPE_KEPT;
      if (shared) continue;
      h->cape_why[layer] = CAPE_TAKEN;
      if (!entry) {
        Spec *spec = new_spec(h, PART_SHOULDER);
        spec->cape = true;
        entry = nset(refs, ref); entry->obj = &spec->o;
      }
      Spec *spec = (Spec *)entry->obj;
      if (spec->offset_count < 8) spec->offsets[spec->offset_count++] = 0xDC + offset;
    }
    /* Never hide a combined renderer which also contains a kept limb. */
    for (int layer = 0; layer <= 2; layer++) for (int i = 0; i < kept_count; i++) {
      double ref = integer(appearance, (size_t)(layer * 40 + kept_slots[i] * 4));
      NEntry *entry = nget(refs, ref);
      if (full_body && hide_torso && entry && ((Spec *)entry->obj)->part == PART_TORSO) { ndel(refs, ref); entry = NULL; }
      CHECK(!entry, 448, "Selected customization renderer is shared with kept clothing");
    }
    if (full_body && hide_torso && has_backpack) {
      NEntry *entry = nget(refs, backpack.ref);
      if (entry && ((Spec *)entry->obj)->part == PART_TORSO) ndel(refs, backpack.ref);
    }
    if (has_backpack && !full_body) {
      CHECK(!nget(refs, backpack.ref), 454, "Backpack overlaps customization renderer");
      Spec *spec = new_spec(h, PART_BACKPACK);
      spec->has_backpack = backpack.identity.present; spec->backpack = backpack.identity;
      nset(refs, backpack.ref)->obj = &spec->o;
    }
    Spec *body_spec = new_spec(h, PART_BODY);
    body_spec->body_only = true;
    nset(refs, s->body)->obj = &body_spec->o;
    if (!full_body && rig_capable && s->has_viewmodel && s->viewmodel > 0 && s->viewmodel < NONE
        && s->viewmodel == floor(s->viewmodel) && s->viewmodel != s->body) {
      Spec *spec = new_spec(h, PART_SHOULDER);
      spec->rig = true;
      nset(refs, s->viewmodel)->obj = &spec->o;
    }
    for (size_t i = 0; has_models && i < h->models->row_count; i++) {
      const TfpModelRow *row = &h->models->rows[i];
      NEntry *entry = nget(refs, row->unit);
      CHECK(!entry || ((Spec *)entry->obj)->rig, 463, "First-person shadow target overlaps hidden clothing");
      Spec *spec = new_spec(h, row->rig ? PART_SHOULDER : PART_MODEL);
      if (row->rig) spec->rig = spec->shadow_rig = true;
      else {
        spec->model_shadow = true; spec->has_model_parent = true; spec->model_parent = row->model_parent;
        spec->has_model_owner = true; spec->model_owner = row->owner;
      }
      nset(refs, row->unit)->obj = &spec->o;
    }
  }
  if (!h->has_cache_world || h->cache_world != world_native || h->cache_sdk_world != world) {
    h->handles = new_nmap(h); h->handles_table++;
    h->cache_world = world_native; h->has_cache_world = true; h->cache_sdk_world = world;
    h->has_cache_request = false; h->has_cache_time = false;
  }
  bool missing = false, required_missing = false;
  for (size_t i = 0; i < refs->n; i++) {
    const NEntry *held = nget(h->handles, refs->e[i].key);
    if (!held || !held->flag || handle_ref(h, held->raw) != refs->e[i].key) {
      missing = true;
      const Spec *spec = (const Spec *)refs->e[i].obj;
      required_missing = required_missing || !(spec->rig || spec->cockpit || spec->gear || spec->cape);
    }
  }
  /* No public Unit-created event exists here. Enumerate only on a missing
   * required handle; a failed, unchanged request retries at most twice/sec. */
  if (missing) {
    char *request = malloc(refs->n * 40 + 1);
    size_t length = 0;
    for (size_t i = 0; i < refs->n; i++) {
      if (i) request[length++] = ':';
      length += tfp_vis_number(refs->e[i].key, request + length, 40);
    }
    request[length] = 0;
    double timestamp = h->io->clock(h->io->user);
    bool due = !h->has_cache_request || strcmp(h->cache_request, request) != 0 || !h->has_cache_time
      || timestamp < h->cache_time || timestamp - h->cache_time >= .5;
    bool clock_ok = timestamp == timestamp && fabs(timestamp) < INFINITY;
    if (clock_ok && due) {
      free(h->cache_request);
      h->cache_request = request; h->has_cache_request = true;
      h->cache_time = timestamp; h->has_cache_time = true;
    } else free(request);
    CHECK(clock_ok, 481, "Head visibility clock unavailable");
    CHECK(due || !required_missing, 483, "Head SDK Unit handle refresh pending");
    if (due) {
      Inventory inv = {world, refs, NULL};
      if (protect(h, inventory, &inv)) { h->handles = inv.found; h->handles_table++; }
      else CHECK(!required_missing, 487, h->error.text);
    }
  }
  SMap *wanted = new_smap(h);
  NMap *layouts = new_nmap(h);
  for (size_t i = 0; i < refs->n; i++) {
    Spec *spec = (Spec *)refs->e[i].obj;
    Collect c = {refs->e[i].key, spec, s, &context, body, header, world_native, base, unchanged, NULL, false};
    if (spec->rig || spec->cockpit || spec->gear || spec->cape) {   /* beyond retail: the exosuit, the gear and the cape are optional too */
      /* The FPV rig may be absent during a weapon gap, or use an
       * unsupported armor layout. It is optional; verified body and
       * clothing passes keep working independently of its metadata. */
      if (!protect(h, collect, &c)) {
        c.layout = NULL;
        spec->rows = new_smap(h);
        spec->retry = h->io->clock(h->io->user) + .5; spec->has_retry = true;
      }
    } else collect(h, &c);
    if (c.layout) {
      changed = changed || c.changed;
      nset(layouts, refs->e[i].key)->obj = &c.layout->o;
      for (size_t r = 0; spec->rows && r < spec->rows->n; r++) sset(wanted, spec->rows->e[r].key)->obj = spec->rows->e[r].obj;
    }
  }
  NMap *kept_layouts = previous && previous->kept_layouts ? previous->kept_layouts : new_nmap(h);
  if (changed) {
    kept_layouts = new_nmap(h);
    Keep k = {s, &context, body, world_native, new_nmap(h), kept_layouts};
    for (int layer = 0; layer <= 2; layer++) for (int i = 0; i < kept_count; i++) keep(h, &k, integer(appearance, (size_t)(layer * 40 + kept_slots[i] * 4)));
    if (full_body && hide_torso && has_backpack) keep(h, &k, backpack.ref);
    SMap *keys = skeys(h, wanted);
    for (size_t i = 0; i < keys->n; i++) {
      SEntry *live = sget(wanted, keys->e[i].key);
      if (!live) continue;
      Row *row = (Row *)live->obj;
      if (nget(k.kept, row->mesh) && full_body && hide_torso && row->part == PART_TORSO) {
        /* A combined torso/limb mesh cannot be hidden selectively.
         * Remove its cached row too, so unchanged frames keep it. */
        sdel(wanted, keys->e[i].key);
        NEntry *from = nget(refs, row->ref);
        if (from) sdel(((Spec *)from->obj)->rows, keys->e[i].key);
      } else if (!row->shadow_only) CHECK(!nget(k.kept, row->mesh), 530, "Selected mesh is shared with kept clothing");
    }
    TfpVisSnapshot after;
    TfpVisText why;
    bool has_after = view_snapshot(h, &after, &why);
    CHECK(available(h, has_after ? &after : NULL) && tfp_vis_identity_equal(&after.player_identity, &s->player_identity), 532,
          why.present ? why.text : "Head player changed during observation");
    double again;
    uint8_t again_header[32];
    CHECK(unit(h, true, s->body, true, body, NULL, &again, again_header) && again == body && !foreign(h) && first_person(h, &after),
          533, "Head owner or first-person camera changed during observation");
    CHECK(bytes_at(h, base + 0xDC, 120, appearance), 534, "Customization changed during observation");
  }
  Observed *observed = new_obj(h, K_OBSERVED, sizeof *observed);
  observed->owner = s->player_identity; observed->body = body; observed->body_ref = s->body; observed->world = world_native;
  observed->sdk_world = world; observed->customization = base; memcpy(observed->appearance, appearance, 120);
  if (has_backpack) observed->pack_identity = backpack.identity;
  observed->has_viewmodel = s->has_viewmodel; observed->viewmodel = s->viewmodel; observed->rig_capable = rig_capable;
  observed->full_body = full_body; observed->hide_torso = hide_torso; observed->show_torso = show_torso;
  observed->seat = seat; observed->cockpit = cockpit;
  observed->gear_n = gear_n; memcpy(observed->gear, gear, sizeof gear[0] * (size_t)gear_n);
  observed->refs = refs; observed->kept_layouts = kept_layouts;
  observed->has_model_signature = has_model_signature;
  if (has_model_signature) {
    observed->model_signature = malloc(model_signature_len + 1);
    memcpy(observed->model_signature, model_signature, model_signature_len);
    observed->model_signature_len = model_signature_len;
  }
  h->observed = observed;
  h->preserved_partial = 0;
  q->wanted = wanted; q->layouts = layouts;
}

/* ---- epochs (:543-568) ---- */
static bool same_epoch(const TfpHead *h, const TfpVisSnapshot *s) {
  return h->has_epoch && tfp_vis_identity_equal(&h->epoch.owner, &s->player_identity) && h->epoch.kind == s->camera_kind
    && h->epoch.record == s->record && h->epoch.head == s->head && h->epoch.tail == s->tail && h->epoch.weapon == s->request_weapon
    && h->epoch.ads == s->controller_active && h->epoch.aim == s->aiming
    && h->epoch.seat == h->seat;   /* beyond retail, round 38: a seat begins an epoch of its own, and so does its end */
}
static bool new_epoch(TfpHead *h, const TfpVisSnapshot *s) {
  bool changed = !same_epoch(h, s);
  if (changed) {
    double serial = h->has_epoch ? h->epoch.serial : 0;
    h->epoch.owner = s->player_identity; h->epoch.kind = s->camera_kind; h->epoch.record = s->record;
    h->epoch.head = s->head; h->epoch.tail = s->tail; h->epoch.weapon = s->request_weapon;
    h->epoch.ads = s->controller_active; h->epoch.aim = s->aiming; h->epoch.seat = h->seat;
    h->epoch.serial = serial + 1; h->has_epoch = true;
    h->epoch.started = h->io->clock(h->io->user);
  }
  return changed;
}
static bool native_reset(TfpHead *h, Row *row, double current, const Pass *pass) {   /* :555-563 */
  /* Beyond retail, round 80: the game shows the cape slot's meshes again at the head camera's first tick and again at
   * its second (session 2 of round 80: every swap and pick-up); retail's one reset per pass and epoch left them drawn
   * through the rest of the head camera. The cape's camera pass is the game's to show whenever, and this module's to
   * take back whenever, while the view is first person: never a foreign change. Its shadow pass keeps retail's rule. */
  if (row->cape && pass->mask == 1) return true;
  if (!h->has_epoch || (current != 0 && current != 1 && current != 254 && current != 255)) return false;
  double now = h->io->clock(h->io->user);
  if (now < h->epoch.started || now - h->epoch.started > .25) return false;
  if (!row->has_reset_epoch || row->reset_epoch != h->epoch.serial) { row->reset_epoch = h->epoch.serial; row->has_reset_epoch = true; row->reset_bits = 0; }
  bool *has_frame = pass->mask == 1 ? &row->has_reset_default_frame : &row->has_reset_shadow_frame;
  double *frame = pass->mask == 1 ? &row->reset_default_frame : &row->reset_shadow_frame;
  if (has(row->reset_bits, pass->mask)) return *has_frame && *frame == h->update_serial;
  *frame = h->update_serial; *has_frame = true;
  row->reset_bits = assign(row->reset_bits, pass->mask, true);
  return true;
}

/* ---- the steady path (:569-662) ---- */
static Bindings bindings(const TfpHead *h) {
  const TfpEngineIface *sr = h->engine;
  Bindings b;
  memset(&b, 0, sizeof b);
  if (sr) {
    b.engine[0] = (void (*)(void))sr->Application_main_world; b.engine[1] = (void (*)(void))sr->World_units;
    b.engine[2] = (void (*)(void))sr->Unit_set_mesh_visibility; b.engine[3] = (void (*)(void))sr->Unit_has_mesh;
    b.engine[4] = (void (*)(void))sr->Unit_mesh; b.engine[5] = (void (*)(void))sr->Mesh_name;
    b.engine[6] = (void (*)(void))sr->Mesh_node; b.engine[7] = (void (*)(void))sr->Mesh_num_materials;
    b.engine[8] = (void (*)(void))sr->Mesh_has_material;
  }
  b.backend[0] = (void (*)(void))h->io->player_snapshot; b.backend[1] = (void (*)(void))h->io->pin_player_snapshot;
  b.backend[2] = (void (*)(void))h->io->backpack; b.backend[3] = (void (*)(void))h->io->foreign_camera;
  return b;
}
typedef struct Apply { const TfpVisSnapshot *s; SMap *wanted; NMap *layouts; } Apply;
static void retain_steady(TfpHead *h, void *arg) {
  Apply *q = arg;
  const TfpVisSnapshot *s = q->s;
  const Observed *observed = h->observed;
  h->steady = NULL;
  if (s->camera_kind != 6 || !s->safe || !s->has_flags || s->flags_len != 24 || !observed || observed->full_body
      || h->has_model_shadow_error || !h->models || !tfp_model_shadow_has_observation(h->models)
      || observed->seat) return;   /* beyond retail, round 43: a seat is observed whole every frame (its gear walk with it) */
  NMap *shapes = new_nmap(h);
  for (size_t i = 0; i < observed->refs->n; i++) {
    const Spec *spec = (const Spec *)observed->refs->e[i].obj;
    const NEntry *seen = nget(q->layouts, observed->refs->e[i].key);
    if (spec->has_retry || !spec->layout || !seen || &spec->layout->o != seen->obj) return;
    Shape *shape = new_obj(h, K_SHAPE, sizeof *shape);
    shape->object = spec->object; shape->layout = spec->layout;
    if (!spec->body_only && !spec->rig) { shape->has_parent = true; shape->parent = spec->gear ? spec->seat_parent : spec->has_model_parent ? spec->model_parent : observed->body; }
    nset(shapes, observed->refs->e[i].key)->obj = &shape->o;
  }
  for (size_t i = 0; i < observed->kept_layouts->n; i++) {
    const NEntry *kept = &observed->kept_layouts->e[i];
    const NEntry *seen = nget(shapes, kept->key);
    if (seen) {
      const Shape *old = (const Shape *)seen->obj;
      if (old->object != kept->a || !same_layout(old->layout, (const Layout *)kept->obj)) return;
    } else {
      Shape *shape = new_obj(h, K_SHAPE, sizeof *shape);
      shape->object = kept->a; shape->has_parent = true; shape->parent = kept->b; shape->layout = (Layout *)kept->obj;
      nset(shapes, kept->key)->obj = &shape->o;
    }
  }
  for (size_t i = 0; i < q->wanted->n; i++) if (!((const Row *)q->wanted->e[i].obj)->has_last) return;
  /* Resource bytes and handles are cached as values only. A later
   * matching observation cannot authorize even one SDK pass write. */
  for (size_t i = 0; i < shapes->n; i++) {
    Shape *shape = (Shape *)shapes->e[i].obj;
    rd(h, shape->object + 0x358, 8, shape->resource);
    const NEntry *held = nget(h->handles, shapes->e[i].key);
    shape->has_handle = held && held->flag;
    shape->handle = shape->has_handle ? held->raw : NULL;
  }
  Steady *steady = new_obj(h, K_STEADY, sizeof *steady);
  steady->observed = h->observed; steady->wanted = q->wanted; steady->layouts = q->layouts; steady->shapes = shapes;
  steady->bindings = bindings(h);
  steady->flags_len = s->flags_len; memcpy(steady->flags, s->flags, sizeof steady->flags);
  h->steady = steady;
}
typedef struct Inspect { TfpHead *h; Registry *context; NMap *objects; double id, expected; bool has_expected; double object; uint8_t *header; } Inspect;
static void inspect(TfpHead *h, void *arg) {   /* :617-625 */
  Inspect *q = arg;
  NEntry *found = nget(q->objects, q->id);
  if (!found) {
    double object;
    Blob *blob = new_obj(h, K_BLOB, sizeof *blob);
    CHECK(unit(h, true, q->id, q->has_expected, q->expected, q->context, &object, blob->bytes), 620, "Head steady generation retired");
    found = nset(q->objects, q->id);
    found->a = object; found->obj = &blob->o;
  }
  CHECK(!q->has_expected || q->expected == found->a, 623, "Head steady object changed");
  q->object = found->a;
  memcpy(q->header, ((Blob *)found->obj)->bytes, 32);
}
static bool inspect_for_models(void *context, double id, double expected, double *object, uint8_t header[32], TfpVisText *why) {
  Inspect *q = context;
  q->id = id; q->expected = expected; q->has_expected = true; q->header = header;
  if (!protect(q->h, inspect, q)) { *why = q->h->error; return false; }
  *object = q->object;
  return true;
}
static bool flags_equal(const TfpVisSnapshot *s, const uint8_t *flags, uint8_t len) {
  return s->has_flags && s->flags_len == len && memcmp(s->flags, flags, len) == 0;
}
#define STEADY(condition) do { if (!(condition)) fail(h, 0, "steady"); } while (0)   /* the text is never read: pcall(observe_steady) */
static void observe_steady(TfpHead *h, void *arg) {
  const TfpVisSnapshot *s = arg;
  const Steady *saved = h->steady;
  const Observed *observed = h->observed;
  const TfpEngineIface *sr;
  TfpEngineError error = {{0}};
  uint8_t header[32], appearance[120];
  STEADY(saved->observed == observed && s->safe && s->camera_kind == 6 && same_epoch(h, s) && flags_equal(s, saved->flags, saved->flags_len)
         && tfp_vis_identity_equal(&observed->owner, &s->player_identity) && observed->body_ref == s->body
         && observed->has_viewmodel == s->has_viewmodel && (!s->has_viewmodel || observed->viewmodel == s->viewmodel)
         && observed->customization == s->avatar_owner + h->build->appearance + s->avatar_index * 0x1B8
         && !(h->io->full_body && h->io->full_body(h->io->user))
         && observed->hide_torso == (h->io->hide_torso && h->io->hide_torso(h->io->user))
         && !observed->show_torso);   /* steady observation is the native view, where the torso is always hidden */
  Bindings now = bindings(h);
  STEADY(memcmp(&now, &saved->bindings, sizeof now) == 0);
  contract(h, s);
  sr = h->engine;
  Registry context = registry(h);
  STEADY(h->observed);   /* contract() drops the observation when it qualifies the executable again */
  Inspect q = {h, &context, new_nmap(h), s->body, observed->body, true, 0, header};
  inspect(h, &q);
  STEADY(pointer(h, header, 24) == observed->world);
  TfpEngineWorld world = NULL;
  if (!sr->Application_main_world(sr->user, &world, &error)) engine_raise(h, &error);
  STEADY(world == observed->sdk_world && world && world_address(h, world) == observed->world);
  double base = observed->customization;
  rd(h, base + 0xDC, 120, appearance);
  STEADY(memcmp(appearance, observed->appearance, 120) == 0);
  TfpHeadBackpack pack;
  TfpVisText unused;
  int packed = h->io->backpack ? h->io->backpack(h->io->user, s, &pack, &unused) : 0;
  STEADY(packed >= 0 && blob_equal(packed == 1 && pack.identity.present, pack.identity.bytes, pack.identity.len,
                                   observed->pack_identity.present, observed->pack_identity.bytes, observed->pack_identity.len));
  STEADY(tfp_model_shadow_unchanged(h->models, s, appearance, 120, inspect_for_models, &q, NULL));
  for (size_t i = 0; i < saved->shapes->n; i++) {
    const Shape *shape = (const Shape *)saved->shapes->e[i].obj;
    double ref = saved->shapes->e[i].key;
    q.id = ref; q.expected = shape->object; q.has_expected = true; q.header = header;
    inspect(h, &q);
    STEADY(pointer(h, header, 24) == observed->world && bytes_at(h, q.object + 0x358, 8, shape->resource)
           && (!shape->has_parent || ptr(h, q.object + 0x1D0) == shape->parent));
    Layout *layout = mesh_layout(h, q.object);
    STEADY(same_layout(layout, shape->layout));
    if (shape->has_handle) {
      const NEntry *held = nget(h->handles, ref);
      STEADY(held && held->flag && held->raw == shape->handle && handle_ref(h, shape->handle) == ref);
    }
  }
  for (size_t i = 0; i < saved->wanted->n; i++) {
    const Row *row = (const Row *)saved->wanted->e[i].obj;
    STEADY(mask(h, row) == row->last);
  }
  /* Close player, appearance and registry ownership after the bounded
   * read. No saved proof survives into a native/SDK mutation path. */
  TfpVisSnapshot after;
  STEADY(view_snapshot(h, &after, &unused));
  STEADY(available(h, &after) && after.safe && after.camera_kind == 6 && first_person(h, &after)
         && tfp_vis_identity_equal(&after.player_identity, &s->player_identity) && after.body == s->body
         && after.has_viewmodel == s->has_viewmodel && (!s->has_viewmodel || after.viewmodel == s->viewmodel)
         && after.has_flags == s->has_flags && (!s->has_flags || flags_equal(&after, s->flags, s->flags_len))
         && same_epoch(h, &after) && !foreign(h));
  STEADY(bytes_at(h, base + 0xDC, 120, appearance));
  Registry closing = registry(h);
  STEADY(closing.address == context.address && closing.objects == context.objects && closing.generations == context.generations
         && closing.capacity == context.capacity);
  for (size_t i = 0; i < q.objects->n; i++) {
    double ref = q.objects->e[i].key;
    double index = lmod(ref, 0x400000), generation = lmod(floor(ref / 0x400000), 256);
    STEADY(byte_at(h, context.generations + index) == generation && ptr(h, context.objects + index * 8) == q.objects->e[i].a);
  }
}

/* ---- update (:663-764) ---- */
static void apply(TfpHead *h, void *arg) {   /* :694-756 */
  Apply *q = arg;
  const TfpVisSnapshot *s = q->s;
  SMap *wanted = q->wanted;
  NMap *layouts = q->layouts;
  SMap *keys = skeys(h, h->owned);
  for (size_t i = 0; i < keys->n; i++) {
    const char *key = keys->e[i].key;
    SEntry *live = sget(h->owned, key), *want = sget(wanted, key);
    if (!live || (want && want->obj == live->obj)) continue;
    Restore r = {key, (Row *)live->obj, layouts, NULL, NULL};
    restore(h, &r);
    want = sget(wanted, key);
    if (want) ((Row *)want->obj)->current = mask(h, (Row *)want->obj);
  }
  for (size_t i = 0; i < wanted->n; i++) {
    const char *key = wanted->e[i].key;
    Row *row = (Row *)wanted->e[i].obj;
    double current = row->current;
    int count;
    const Pass *list;
    /* Beyond retail, for the log: the camera pass of a mesh this module wants out of the camera's sight, as found. */
    const bool camera_row = !row->shadow_only && (!row->body_only || row->seat);
    if (camera_row) {
      h->watch.camera_rows += 1;
      if (has(current, 1)) {
        if (!row->has_last) h->watch.on_new += 1;
        else if (has(row->last, 1)) h->watch.on_still += 1;
        else { h->watch.on_again += 1; if (row->part == PART_HEAD) h->watch.on_again_head += 1; }
      }
    }
    if (row->has_last && current == 255 && !has(row->last, 1)) {
      row->bits = 0; sdel(h->owned, key);   /* Complete native/foreign visibility supersedes the old cohort. */
      if (!native_reset(h, row, current, &PASSES[0])) sset(h->ignored, key)->num = row->shadow_suppressed ? 1 : 3;
    }
    list = passes(row, &count);
    for (int p = 0; p < count; p++) {
      const Pass *pass = &list[p];
      bool targeted = !row->body_only || pass->mask == 2 || row->seat;   /* beyond retail: a seat hides the body's own meshes too */
      if (targeted && has(current, pass->mask) != pass->visible
          && (has(row->bits, pass->mask) || (row->has_last && has(row->last, pass->mask) == pass->visible))) {
        row->bits = assign(row->bits, pass->mask, false);
        if (!(row->shadow_suppressed && pass->mask == 2) && !native_reset(h, row, current, pass)) {
          h->foreign_masks += 1;
          SEntry *ignored = sset(h->ignored, key);
          ignored->num = assign(ignored->num, pass->mask, true);
        }
      }
    }
    if (row->bits == 0) sdel(h->owned, key);
    list = passes(row, &count);
    for (int p = 0; p < count; p++) {
      const Pass *pass = &list[p];
      bool desired = !row->body_only || pass->mask == 2 || row->seat;
      const SEntry *ignored = sget(h->ignored, key);
      if (!(desired && has(current, pass->mask) != pass->visible && !has(row->bits, pass->mask)
            && !has(ignored ? ignored->num : 0, pass->mask))) continue;
      double again, index, unused, pad_mesh;
      uint8_t header[32];
      CHECK(unit(h, true, row->body_ref, true, row->body_object, NULL, &again, header) && again == row->body_object
            && (row->cockpit ? bytes_at(h, row->object + 0x358, 8, WALKER_RESOURCE)   /* beyond retail: still the exosuit */
                : row->seat && !row->body_only ? ptr(h, row->object + 0x1D0) == row->seat_parent   /* beyond retail: where the seat found it */
                : (row->body_only || row->rig || (row->has_model_owner && ptr(h, row->object + 0x1D0) == row->model_parent)
                   || (!row->has_model_owner && ptr(h, row->object + 0x1D0) == row->body_object)))
            && !foreign(h), 721, "Head owner changed before hide");
      bool present = row->body_only || row->cockpit || (row->gear && gear_chain(h, row->seat_parent, row->body_object));   /* round 43 */
      if (row->has_backpack) {
        TfpHeadBackpack pack;
        TfpVisText why;
        bool packed = h->io->backpack && h->io->backpack(h->io->user, s, &pack, &why) == 1;
        CHECK(packed && pack.ref == row->ref && tfp_vis_identity_equal(&pack.identity, &row->backpack), 728, "Backpack changed before pass update");
        present = true;
      }
      if (row->rig) {
        CHECK(s->has_viewmodel && row->ref == s->viewmodel && bytes_at(h, row->object + 0x358, 8, RIG_RESOURCE)
              && (!row->rig_pad || (rig_mesh(h, row->handle, row->rig_pad, &pad_mesh) && pad_mesh == row->mesh)),
              732, "Owned rig shoulder changed before pass update");
        present = true;
      }
      if (row->has_model_owner) {
        CHECK(h->models && tfp_model_shadow_valid(h->models, s, &row->model_owner), 737, "First-person shadow owner changed before pass update");
        present = true;
      }
      for (int o = 0; o < row->offset_count; o++) if (u32(h, row->customization + row->offsets[o]) == row->ref) present = true;
      CHECK(locate(h, row, layouts, false, &index), 742, "Head mesh retired before hide");
      CHECK(present && mask(h, row) == current, 743, "Head customization changed before pass update");
      row->before = assign(row->before, pass->mask, has(current, pass->mask));
      row->written = assign(current, pass->mask, pass->visible);
      if (pass->mask == 1) row->restoring_default = false;
      row->bits = assign(row->bits, pass->mask, true);
      sset(h->owned, key)->obj = &row->o;   /* Retain uncertain SDK outcomes before calling it. */
      set_pass(h, row, index, pass->visible, pass->name);
      h->writes += 1;
      CHECK(locate(h, row, layouts, false, &unused) && mask(h, row) == row->written, 750, "Head mesh pass update readback failed");
      current = row->written; row->current = current;
    }
    row->last = current; row->has_last = true;
    if (camera_row && has(current, 1)) h->watch.left_on += 1;   /* beyond retail: for the log */
  }
}
static bool unavailable(TfpHead *h, TfpVisText *why) {   /* :687-688, :758-759 */
  char problem[TFP_VIS_TEXT];
  memcpy(problem, h->error.text, sizeof problem);
  if (!stop(h, why)) return false;
  report(h, TFP_HEAD_UNAVAILABLE, problem);
  if (why) *why = h->reason;
  return true;
}
static bool update(TfpHead *h, TfpVisText *why) {
  TfpVisSnapshot s;
  TfpVisText unused;
  if (h->phase == TFP_HEAD_CLEANUP_PENDING) return stop(h, why);
  bool pose_offset = h->io->controller_result_is_pose_offset(h->io->user);
  if (h->closing || !h->io->controller_is_enabled(h->io->user) || !pose_offset || foreign(h)) return stop(h, why);
  bool has_s = view_snapshot(h, &s, &unused);
  if (!(has_s && in_seat(h, &s))) h->gear_reports = 0;   /* beyond retail, round 43: the next seat is a new entry */
  if (!available(h, has_s ? &s : NULL) || !first_person(h, &s)) return stop(h, why);
  if (h->identity.present && !tfp_vis_identity_equal(&h->identity, &s.player_identity) && !stop(h, why)) return false;
  if (why) why->present = false;
  bool refresh = false;
  if (h->steady) {
    if (protect(h, observe_steady, &s)) {
      h->steady_observations += 1;
      count_owned(h); report(h, TFP_HEAD_ACTIVE, NULL);
      return true;
    }
    /* Any unreadable/changed fingerprint immediately takes the full
     * observation path, including newly linked formerly-empty leaves.
     * Retain row.last / ignored bits for foreign-mask arbitration.
     * A forced full observation refreshes kept membership without
     * erasing the ownership history of unchanged mesh objects. */
    h->steady = NULL; refresh = true;
  }
  h->full_observations += 1;
  h->watch.full = true;
  Resolve r = {&s, refresh, NULL, NULL};
  if (!protect(h, resolve, &r)) return unavailable(h, why);
  h->identity = s.player_identity;
  h->update_serial += 1;
  if (new_epoch(h, &s)) h->ignored = new_smap(h);
  Apply a = {&s, r.wanted, r.layouts};
  if (!protect(h, apply, &a)) return unavailable(h, why);
  count_owned(h); report(h, TFP_HEAD_ACTIVE, NULL);
  if (h->gear_say && h->seat) gear_report(h);   /* beyond retail, round 43 */
  if (!h->seat && cape_report(h)) slots_report(h, &s);   /* beyond retail, round 80 */
  if (!protect(h, retain_steady, &a)) h->steady = NULL;
  return true;
}

/* ---- public ---- */
TfpHead *tfp_head_new(const TfpHeadIo *io, const TfpEngineIface *engine, TfpModelShadow *models, const TfpHeadBuild *build) {
  TfpHead *h = calloc(1, sizeof *h);
  h->io = io; h->engine = engine; h->models = models; h->build = build;
  h->owned = new_smap(h); h->ignored = new_smap(h);
  return h;
}
void tfp_head_free(TfpHead *h) {
  if (!h) return;
  for (Obj *o = h->objects; o;) { Obj *next = o->next; release(o); o = next; }
  free(h->model_shadow_error); free(h->cache_request);
  free(h);
}
bool tfp_head_update(TfpHead *h, TfpVisText *why) { memset(&h->watch, 0, sizeof h->watch); h->seat = false; bool ok = update(h, why); collect_garbage(h); return ok; }
bool tfp_head_stop(TfpHead *h, TfpVisText *why) { memset(&h->watch, 0, sizeof h->watch); bool ok = stop(h, why); collect_garbage(h); return ok; }
bool tfp_head_shutdown(TfpHead *h, TfpVisText *why) { h->closing = true; return tfp_head_stop(h, why); }   /* :257 */
bool tfp_head_is_clean(const TfpHead *h) { return h->owned->n == 0; }   /* :248 */
const char *tfp_head_phase_name(TfpHeadPhase phase) {
  static const char *const names[] = {"idle", "active", "unavailable", "cleanup_pending"};
  return names[phase];
}
void tfp_head_result(TfpHead *h, TfpHeadResult *out) {   /* :265-273 */
  double total = count_owned(h);
  *out = (TfpHeadResult){h->phase, total, h->hidden_head, h->hidden_torso, h->hidden_shoulders, h->hidden_body, h->hidden_backpack,
                         h->preserved_partial, h->writes, h->restores, h->retired, h->foreign_masks, h->phase == TFP_HEAD_CLEANUP_PENDING,
                         h->reason, h->has_model_shadow_error, h->model_shadow_error, h->model_shadow_error_len, h->shadows_disabled,
                         h->steady_observations, h->full_observations, h->seat, h->hidden_limbs, h->hidden_cockpit,
                         h->hidden_cockpit > 0 && h->observed ? h->observed->cockpit : 0, h->hidden_gear};
}
size_t tfp_head_status(TfpHead *h, char *out, size_t size) {   /* :274-277 */
  char head[40], torso[40], shoulders[40], body[40];
  count_owned(h);
  tfp_vis_number(h->hidden_head, head, sizeof head); tfp_vis_number(h->hidden_torso, torso, sizeof torso);
  tfp_vis_number(h->hidden_shoulders, shoulders, sizeof shoulders); tfp_vis_number(h->hidden_body, body, sizeof body);
  return (size_t)snprintf(out, size, "%s; owned head/torso/shoulder/body passes=%s/%s/%s/%s; %s", tfp_head_phase_name(h->phase), head, torso,
                          shoulders, body, h->reason.present ? h->reason.text : "");
}
bool tfp_head_render_appearance(const TfpHead *h, const uint8_t **appearance, TfpVisIdentity *owner, double *world) {   /* :260-262 */
  if (!h->observed) return false;
  *appearance = h->observed->appearance; *owner = h->observed->owner; *world = h->observed->world;
  return true;
}
bool tfp_head_sdk_handles(const TfpHead *h, size_t *count, unsigned long long *table) {   /* :264 */
  if (!h->handles) return false;
  *count = h->handles->n; *table = h->handles_table;
  return true;
}
TfpHeadHandle tfp_head_sdk_handle(const TfpHead *h, size_t index) {
  const NEntry *e = &h->handles->e[index];
  return (TfpHeadHandle){e->key, e->flag ? (TfpEngineUnit)e->raw : NULL};
}
void tfp_head_watch(const TfpHead *h, TfpHeadWatch *out) { *out = h->watch; }
static bool render_read(const TfpHead *h, double address, void *out, size_t size) {
  TfpVisText why = {0};
  return h->io->read(h->io->user, address, size, out, &why);
}
static bool render_unit_current(const TfpHead *h, const Registry *r, uint32_t ref, double object) {
  const uint32_t slot = ref & 0x3fffff;
  uint64_t live;
  uint8_t generation;
  return slot < r->capacity && render_read(h, r->generations+slot, &generation, sizeof generation)
      && generation == (uint8_t)(ref >> 22) && render_read(h, r->objects+8*slot, &live, sizeof live)
      && (double)live == object;
}
bool tfp_head_render_watch(TfpHead *h, uint32_t body, uint64_t world, TfpHeadRenderHide hide, TfpHeadRenderWatch *out) {
  *out = (TfpHeadRenderWatch){0};
  const Observed *seen = h->observed;
  if (!body || !world || h->phase != TFP_HEAD_ACTIVE || !h->has_checked || !seen || seen->seat || seen->full_body
      || seen->body_ref != body || seen->world != (double)world) return false;
  uint8_t fields[32], appearance[120];
  uint64_t registry_address, objects, generations;
  if (!render_read(h, h->exe+h->build->unit_registry, &registry_address, sizeof registry_address) || !registry_address
      || !render_read(h, (double)registry_address+0x88, fields, sizeof fields)
      || !render_read(h, seen->customization+0xDC, appearance, sizeof appearance)
      || memcmp(appearance, seen->appearance, sizeof appearance)) return false;
  memcpy(&objects, fields, sizeof objects);
  memcpy(&generations, fields+24, sizeof generations);
  const Registry context = {.objects=(double)objects, .generations=(double)generations, .capacity=integer(fields,16)};
  if (!objects || !generations || !(context.capacity > 0 && context.capacity <= 0x400000)
      || !render_unit_current(h, &context, body, seen->body)) return false;
  const double setter = h->exe+h->build->mask_layout;
  if (hide) {
    uint8_t prefix[14], command[26];
    if (!render_read(h, setter, prefix, sizeof prefix) || memcmp(prefix, h->build->mask_layout_bytes, sizeof prefix)
        || !render_read(h, h->exe+h->build->context_b, command, sizeof command)
        || memcmp(command, h->build->context_b_bytes, sizeof command)) return false;
  }
  bool covered = tfp_head_parts == 15u && !seen->show_torso;
  for (unsigned layer = 0; covered && layer < 3; ++layer) {
    static const unsigned slots[] = {0, 1, 2, 8, 9};
    for (size_t i = 0; i < sizeof slots / sizeof slots[0]; ++i) {
      const double ref = integer(appearance, layer * 40u + slots[i] * 4u);
      if (ref == 0 || ref == NONE) continue;
      const NEntry *entry = nget(seen->refs, ref);
      const Spec *spec = entry ? (const Spec *)entry->obj : NULL;
      if (!spec || spec->part > PART_SHOULDER || spec->rig || spec->body_only) covered = false;
    }
  }
  unsigned parts = 0;
  for (size_t i = 0; i < seen->refs->n; ++i) {
    const Spec *spec = (const Spec *)seen->refs->e[i].obj;
    if (spec->part > PART_SHOULDER || spec->rig || spec->body_only) continue;
    if (!spec->rows || !spec->rows->n) { covered = false; continue; }
    const double ref = seen->refs->e[i].key, renderer = spec->object;
    uint64_t parent, array, slots[128][2];
    uint8_t header[32], layout[16];
    if (!spec->has_object || !render_unit_current(h, &context, (uint32_t)ref, renderer)
        || !render_read(h, renderer, header, sizeof header) || integer(header,8) != ref
        || !render_read(h, renderer+0x1D0, &parent, sizeof parent) || (double)parent != seen->body
        || !render_read(h, renderer+0xC8, layout, sizeof layout)) { out->refused += (unsigned)spec->rows->n; continue; }
    uint64_t seen_world;
    memcpy(&seen_world, header+24, sizeof seen_world);
    memcpy(&array, layout+8, sizeof array);
    const double n = integer(layout,0);
    if (seen_world != world || !(n > 0 && n <= 128) || !array
        || !render_read(h, (double)array, slots, (size_t)n*sizeof slots[0])) { out->refused += (unsigned)spec->rows->n; continue; }
    if (covered && (!spec->layout || !spec->layout->has_array || spec->layout->array != (double)array || spec->layout->count != n))
      covered = false;
    for (size_t j = 0; covered && j < (size_t)n; ++j)
      if (pointer(h, spec->layout->bytes, j*sizeof slots[0]) != (double)slots[j][0]) covered = false;
    for (size_t j = 0; j < spec->rows->n; ++j) {
      const SEntry *candidate = &spec->rows->e[j];
      Row *row = (Row *)candidate->obj;
      const SEntry *ignored = sget(h->ignored, candidate->key), *owned = sget(h->owned, candidate->key);
      if (row->shadow_only) continue;
      if (row->seat || row->body_ref != body || !row->has_last || has(row->last,1)
          || (ignored && has(ignored->num,1)) || (owned && owned->obj != &row->o)) { covered = false; continue; }
      uint32_t index = 0;
      while (index < (uint32_t)n && (double)slots[index][0] != row->mesh) ++index;
      uint8_t bits;
      if (index == (uint32_t)n || !render_read(h, row->mesh+0xDC, &bits, sizeof bits)) { ++out->refused; continue; }
      ++out->checked;
      parts |= 1u << row->part;
      if (!(bits & 1)) continue;
      ++out->visible;
      out->head += row->part == PART_HEAD;
      out->torso += row->part == PART_TORSO;
      out->shoulders += row->part == PART_SHOULDER;
      if (!hide) continue;
      uint64_t current_mesh;
      /* The cape's camera bit is a native re-show at any mask (native_reset). */
      if ((!row->cape && bits != 1 && bits != 255) || !render_read(h, (double)array+16*index, &current_mesh, sizeof current_mesh)
          || (double)current_mesh != row->mesh) { ++out->refused; continue; }
      const bool acquire = !has(row->bits,1);
      if (acquire) row->before = assign(row->before,1,true);
      row->written = bits & ~1u;
      row->bits = assign(row->bits,1,true);
      row->restoring_default = false;
      sset(h->owned, candidate->key)->obj = &row->o; /* Keep ownership if the native result is uncertain. */
      if (!hide((uint64_t)setter, current_mesh) || !render_read(h, row->mesh+0xDC, &bits, sizeof bits)
          || bits != row->written) { ++out->refused; continue; }
      row->current = row->last = bits;
      ++h->writes;
      ++out->hidden;
      out->acquired += acquire;
    }
  }
  const unsigned required = (1u << PART_HEAD) | (1u << PART_TORSO);
  out->covered = covered && (parts & required) == required && !out->refused && out->visible == out->hidden;
  return out->checked || out->refused;
}

static bool sleeve_registry(const TfpHead *h, Registry *r) {
  uint64_t address, objects, generations;
  uint8_t fields[32], setter[14], command[26];
  if (!h->has_checked || !render_read(h, h->exe+h->build->unit_registry, &address, sizeof address) || !address ||
      !render_read(h, address+0x88, fields, sizeof fields) ||
      !render_read(h, h->exe+h->build->mask_layout, setter, sizeof setter) ||
      memcmp(setter, h->build->mask_layout_bytes, sizeof setter) ||
      !render_read(h, h->exe+h->build->context_b, command, sizeof command) ||
      memcmp(command, h->build->context_b_bytes, sizeof command)) return false;
  memcpy(&objects, fields, sizeof objects);
  memcpy(&generations, fields+24, sizeof generations);
  *r = (Registry){.objects=(double)objects, .generations=(double)generations, .capacity=integer(fields,16)};
  return objects && generations && r->capacity > 0 && r->capacity <= 0x400000;
}

static bool sleeve_unit(const TfpHead *h, const Registry *r, uint32_t ref, uint64_t world, uint64_t *object) {
  const uint32_t slot = ref & 0x3fffff;
  uint64_t current_world;
  return ref && ref != UINT32_MAX && slot < r->capacity &&
      render_read(h, r->objects+8*slot, object, sizeof *object) && *object &&
      render_unit_current(h, r, ref, (double)*object) &&
      render_read(h, *object+0x18, &current_world, sizeof current_world) && current_world == world;
}

static bool swap_mask_unit(TfpHead *h, uint32_t ref, uint64_t object, TfpHeadCameraPass pass,
                           TfpHeadSleeveMask *mask) {
  uint64_t array;
  uint32_t count;
  if (!render_read(h, object+0xC8, &count, sizeof count) || count == 0 || count > 128 ||
      !render_read(h, object+0xD0, &array, sizeof array) || !array ||
      count > sizeof mask->rows/sizeof mask->rows[0] - mask->count) return false;
  for (uint32_t index = 0; index < count; ++index) {
    uint64_t mesh;
    uint8_t bits, changed;
    if (!render_read(h, array+16*index, &mesh, sizeof mesh) || !mesh ||
        !render_read(h, mesh+0xDC, &bits, sizeof bits) || !(bits & 1u)) continue;
    /* Keep the receipt if the write's readback fails. Cleanup rechecks the live row and mask. */
    mask->rows[mask->count++] = (TfpHeadSleeveRow){object, array, mesh, ref, index, bits};
    if (!pass(h->exe+h->build->mask_layout, mesh, false) ||
        !render_read(h, mesh+0xDC, &changed, sizeof changed) || changed != (uint8_t)(bits & ~1u)) break;
  }
  return true;
}

/* A mounted scope can cross the still-narrow frame when the game drops
 * from the rifle camera to the head camera. Find the optical housing and
 * lens on the receiver's own attachment graph. */
static uint32_t scoped_optic(const TfpHead *h, const Registry *registry, uint32_t receiver,
                             uint64_t world, uint64_t body, uint64_t rig, uint64_t *optic) {
  uint64_t gun, parent, gun_worlds, child;
  if (!sleeve_unit(h, registry, receiver, world, &gun)
      || !render_read(h, gun+0x1D0, &parent, sizeof parent) || (parent != rig && parent != body)
      || !render_read(h, gun+0x88, &gun_worlds, sizeof gun_worlds) || !gun_worlds
      || !render_read(h, gun+0x1D8, &child, sizeof child)) return 0;
  uint32_t result = 0;
  for (unsigned checked = 0; child; ++checked) {
    uint64_t next, object, attached, external, names;
    uint32_t ref, count, nodes[64];
    if (checked == 32 || !render_read(h, child+0x1E0, &next, sizeof next)
        || !render_read(h, child+8, &ref, sizeof ref)
        || !sleeve_unit(h, registry, ref, world, &object) || object != child
        || !render_read(h, child+0x1D0, &attached, sizeof attached) || attached != gun) return 0;
    if (render_read(h, child+0x78, &external, sizeof external) && external == gun_worlds
        && render_read(h, child+0x70, &count, sizeof count) && count && count <= sizeof nodes/sizeof nodes[0]
        && render_read(h, child+0xA0, &names, sizeof names)
        && render_read(h, names, nodes, count * sizeof nodes[0])) {
      bool housing = false, lens = false;
      for (uint32_t i = 0; i < count; ++i) {
        housing |= nodes[i] == UINT32_C(0x3be75c1e); /* g_scope */
        lens |= nodes[i] == UINT32_C(0x4517e2b9); /* g_lens */
      }
      if (housing && lens) {
        if (result) return 0;
        result = ref;
        *optic = child;
      }
    }
    child = next;
  }
  return result;
}

const char *tfp_head_sleeves_begin(TfpHead *h, uint32_t body, uint32_t rig, uint64_t world, uint32_t swap_weapon,
                                   uint32_t scoped_receiver,
                                   TfpHeadCameraPass pass, TfpHeadSleeveMask *mask) {
  const Observed *seen = h->observed;
  Registry registry;
  uint64_t rig_object;
  uint8_t appearance[120];
  if (mask->count || !pass || h->phase != TFP_HEAD_ACTIVE || !seen || seen->seat || seen->full_body)
    return "armor visibility inactive";
  if (seen->body_ref != body || !seen->has_viewmodel || seen->viewmodel != rig || seen->world != (double)world)
    return "appearance owner changed";
  if (!render_read(h, seen->customization+0xDC, appearance, sizeof appearance) ||
      memcmp(appearance, seen->appearance, sizeof appearance)) return "appearance slots changed";
  if (!sleeve_registry(h, &registry)) return "mesh registry unavailable";
  if (!render_unit_current(h, &registry, body, seen->body) || !sleeve_unit(h, &registry, rig, world, &rig_object))
    return "arm rig changed";
  mask->world = world;
  unsigned matched = 0;
  for (unsigned i = 0; i < 30; ++i) {
    if (i % 10 != 6 && i % 10 != 7) continue;
    const uint32_t ref = (uint32_t)integer(appearance, 4*i);
    if (!ref || ref == UINT32_MAX || ref == rig || ref == body) continue;
    bool shared = false;
    for (unsigned j = 0; j < 30; ++j) {
      if (j == i || integer(appearance, 4*j) != ref) continue;
      if (j < i || (j % 10 != 6 && j % 10 != 7)) shared = true;
    }
    uint64_t object, parent;
    /* The stock swap moves the same appearance units to the avatar for the
     * head-camera interval, then links them back to the rig on attachment. */
    if (shared || !sleeve_unit(h, &registry, ref, world, &object) ||
        !render_read(h, object+0x1D0, &parent, sizeof parent) ||
        (parent != rig_object && parent != (uint64_t)seen->body)) continue;
    if (swap_mask_unit(h, ref, object, pass, mask)) ++matched;
  }
  mask->weapon_count = 0;
  if (swap_weapon && swap_weapon != body && swap_weapon != rig) {
    bool separate = true;
    for (unsigned i = 0; i < 30; ++i)
      if (integer(appearance, 4*i) == swap_weapon) separate = false;
    uint64_t object;
    if (separate && sleeve_unit(h, &registry, swap_weapon, world, &object)) {
      const unsigned before = mask->count;
      swap_mask_unit(h, swap_weapon, object, pass, mask);
      mask->weapon_count = mask->count - before;
    }
  }
  if (scoped_receiver && scoped_receiver != body && scoped_receiver != rig) {
    uint64_t object;
    const uint32_t ref = scoped_optic(h, &registry, scoped_receiver, world, (uint64_t)seen->body, rig_object, &object);
    if (ref && ref != swap_weapon) {
      const unsigned before = mask->count;
      swap_mask_unit(h, ref, object, pass, mask);
      mask->weapon_count += mask->count - before;
    }
  }
  return mask->count ? NULL : matched ? "verified sleeves already hidden" : "no sleeve renderers qualified";
}

unsigned tfp_head_sleeves_end(TfpHead *h, TfpHeadCameraPass pass, TfpHeadSleeveMask *mask) {
  unsigned restored = 0;
  Registry registry;
  if (!mask->count || !pass || !sleeve_registry(h, &registry)) { mask->count = 0; return 0; }
  for (unsigned i = 0; i < mask->count; ++i) {
    const TfpHeadSleeveRow *row = &mask->rows[i];
    uint64_t object, array, mesh;
    uint32_t count;
    uint8_t bits;
    if (!sleeve_unit(h, &registry, row->ref, mask->world, &object) || object != row->unit ||
        !render_read(h, object+0xC8, &count, sizeof count) || row->index >= count ||
        !render_read(h, object+0xD0, &array, sizeof array) || array != row->array ||
        !render_read(h, array+16*row->index, &mesh, sizeof mesh) || mesh != row->mesh ||
        !render_read(h, mesh+0xDC, &bits, sizeof bits)) continue;
    if (bits == row->before) { ++restored; continue; }
    if (bits == (uint8_t)(row->before & ~1u) && pass(h->exe+h->build->mask_layout, mesh, true) &&
        render_read(h, mesh+0xDC, &bits, sizeof bits) && bits == row->before) ++restored;
  }
  mask->count = 0;
  return restored;
}
void tfp_head_debug(const TfpHead *h, TfpHeadDebug *out) {
  memset(out, 0, sizeof *out);
  out->owned = h->owned->n; out->ignored = h->ignored->n;
  out->steady = h->steady != NULL; out->has_epoch = h->has_epoch; out->epoch_serial = h->epoch.serial; out->epoch_started = h->epoch.started;
  out->update_serial = h->update_serial; out->identity = h->identity;
  out->has_cache_request = h->has_cache_request; out->cache_request = h->cache_request;
  out->has_cache_time = h->has_cache_time; out->cache_time = h->cache_time;
  out->has_torso_steady_since = h->has_torso_steady_since; out->torso_steady_since = h->torso_steady_since;
}
void tfp_head_debug_owned(const TfpHead *h, size_t index, TfpHeadOwnedRow *out) {
  const Row *row = (const Row *)h->owned->e[index].obj;
  *out = (TfpHeadOwnedRow){h->owned->e[index].key, PART_NAMES[row->part], row->bits, row->before, row->written, row->last, row->current,
                           row->reset_epoch, row->reset_bits, row->has_last, row->has_reset_epoch, row->restoring_default,
                           row->shadow_suppressed, row->shadow_only};
}
double tfp_head_debug_ignored(const TfpHead *h, size_t index, const char **key) {
  *key = h->ignored->e[index].key;
  return h->ignored->e[index].num;
}
