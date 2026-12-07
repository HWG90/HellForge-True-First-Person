/* Replays tests/vectors/backend_ops_vectors.h against src/backend_ops.c: the same scripts the
 * retail backend.lua answered under LuaJIT (tools/retail_ref/run_backend_ops.lua), on the same
 * game states written in build 25480438's layout. After every step the ordered trace (engine
 * calls with arguments, page queries, memory writes, helper and hook calls, log lines), the
 * answer and the state of the backend, of every lease and of every token must be retail's text.
 *
 * Built twice by tests/run-vectors-backend-ops.sh: against the production object (runs that use
 * the presentation switch are left out; that it refuses is checked here), and against the object
 * with the test-only open constants (-DOPS_OPEN_CONSTANTS; every run). */
#define _POSIX_C_SOURCE 200809L
#include "backend_ops.h"
#include "profile.h"
#include "vectors/backend_ops_vectors.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- trace ---- */
static char *trace;
static size_t trace_used, trace_size;
static void emit(const char *format, ...) {
  va_list args;
  for (;;) {
    va_start(args, format);
    int n = vsnprintf(trace + trace_used, trace_size - trace_used, format, args);
    va_end(args);
    if (n >= 0 && (size_t)n < trace_size - trace_used) {
      trace_used += (size_t)n;
      return;
    }
    trace_size = trace_size ? trace_size * 2 : 1 << 16;
    trace = realloc(trace, trace_size);
  }
}
static void line(void) {
  if (trace_used) emit("\n");
}
/* Rotating buffers for formatted values. */
static char *scratch(void) {
  static char buffers[64][512];
  static unsigned next;
  return buffers[next++ % 64];
}
static const char *N(double x) {
  char *out = scratch();
  if (x != x) snprintf(out, 512, "nan");
  else if (x == floor(x) && fabs(x) < 1e17) snprintf(out, 512, "%.0f", x);
  else snprintf(out, 512, "%.17g", x);
  return out;
}
static const char *B(bool value) { return value ? "t" : "f"; }
static const char *tri(int value) { return value < 0 ? "-" : value ? "t" : "f"; }
static const char *hex(const uint8_t *bytes, size_t size) {
  char *out = scratch();
  for (size_t i = 0; i < size; i++) snprintf(out + i * 2, 3, "%02x", bytes[i]);
  return out;
}

/* ---- the fake process ---- */
#define MEMORY_SLOTS (1u << 18)
static struct { uint64_t at; uint8_t value, used; } *memory;
static struct { uint64_t game, exe; bool wine; struct { uint32_t state, kind, protect; int allocation; bool answered; } region; } state;
static const OpsRun *run;
static unsigned slot_of_address(uint64_t at) {
  unsigned i = (unsigned)((at * UINT64_C(0x9E3779B97F4A7C15)) >> 46) & (MEMORY_SLOTS - 1);
  while (memory[i].used && memory[i].at != at) i = (i + 1) & (MEMORY_SLOTS - 1);
  return i;
}
static void poke(uint64_t at, int value) { /* value < 0: unmapped */
  unsigned i = slot_of_address(at);
  memory[i].at = at;
  memory[i].used = value < 0 ? 2 : 1;
  memory[i].value = (uint8_t)value;
}
static bool peek(uint64_t at, uint8_t *out) {
  unsigned i = slot_of_address(at);
  if (memory[i].used != 1) return false;
  *out = memory[i].value;
  return true;
}
static void apply_records(const OpsRecord *records, unsigned count) {
  for (unsigned i = 0; i < count; i++) {
    const OpsRecord *r = records + i;
    if (r->at == 1 || r->at == 2) {
      uint64_t value;
      memcpy(&value, r->bytes, 8);
      if (r->at == 1) state.game = value;
      else state.exe = value;
      continue;
    }
    for (unsigned j = 0; j < r->size; j++) poke(r->at + j, r->bytes ? r->bytes[j] : -1);
  }
}
static void first_image(void) {
  memset(memory, 0, sizeof *memory * MEMORY_SLOTS);
  apply_records(run->init, run->init_count);
  state.game = run->game, state.exe = run->exe;
}
static TfpOps backend;
static bool memo_vectors;
static void apply_patch(int index) {
  if (memo_vectors) tfp_ops_memo_forget(&backend); /* round 35: the scene changed inside the frame without a backend call */
  if (index >= 0) apply_records(run->patches[index].records, run->patches[index].count);
}
static struct { uint64_t at, size; int patch, count; } armed[64];
static unsigned armed_count;
/* A read that covers an armed address counts down; at zero the scene changes, after that read. */
static void sprung(uint64_t at, size_t size) {
  for (int i = (int)armed_count - 1; i >= 0; i--) {
    if (at >= armed[i].at + armed[i].size || armed[i].at >= at + size || --armed[i].count > 0) continue;
    int patch = armed[i].patch;
    memmove(armed + i, armed + i + 1, sizeof *armed * (armed_count - (unsigned)i - 1));
    armed_count--;
    apply_patch(patch);
  }
}
static const char *address_name(uint64_t at) {
  char *out = scratch();
  for (size_t i = 0; i < sizeof ops_game_names / sizeof *ops_game_names; i++)
    if (at >= state.game && at - state.game == ops_game_names[i].offset) return snprintf(out, 512, "game:%s", ops_game_names[i].name), out;
  for (size_t i = 0; i < sizeof ops_exe_names / sizeof *ops_exe_names; i++)
    if (at >= state.exe && at - state.exe == ops_exe_names[i].offset) return snprintf(out, 512, "exe:%s", ops_exe_names[i].name), out;
  return N((double)at);
}
/* A text in quotes, with retail's "at0x<address>" spelled by name, as the Lua runner does. */
static const char *Q(const char *text) {
  char *out = scratch();
  size_t used = 0;
  out[used++] = '"';
  while (*text && used < 440) {
    if (!strncmp(text, "at0x", 4)) {
      char *end;
      unsigned long long value = strtoull(text + 4, &end, 16);
      if (end != text + 4) {
        used += (size_t)snprintf(out + used, 512 - used, "at%s", address_name(value));
        text = end;
        continue;
      }
    }
    out[used++] = *text++;
  }
  out[used++] = '"';
  out[used] = 0;
  return out;
}

/* ---- scripted answers ---- */
typedef struct Answer { int code, patch; unsigned count; double nums[12]; bool has_text; char text[96]; } Answer;
typedef struct Port { char name[64]; Answer fifo[64]; unsigned head, tail; bool has_default; Answer fallback; } Port;
static Port ports[40];
static unsigned port_count;
static Port *port(const char *name, bool create) {
  for (unsigned i = 0; i < port_count; i++)
    if (!strcmp(ports[i].name, name)) return ports + i;
  if (!create) return NULL;
  memset(ports + port_count, 0, sizeof *ports);
  snprintf(ports[port_count].name, sizeof ports[port_count].name, "%s", name);
  return ports + port_count++;
}
static bool answer(const char *name, Answer *out) {
  Port *p = port(name, false);
  if (!p) return false;
  if (p->head != p->tail) {
    *out = p->fifo[p->head++ % 64];
    return true;
  }
  if (p->has_default) *out = p->fallback;
  return p->has_default;
}
/* took(): the patch, then the raise. true: raised, `why` holds the text. */
static bool took(bool has, const Answer *a, TfpOpsText *why) {
  if (!has) return false;
  apply_patch(a->patch);
  if (a->code != 99) return false;
  why->present = true;
  snprintf(why->text, sizeof why->text, "%s", a->has_text ? a->text : "raised");
  return true;
}
static void second(const Answer *a, TfpOpsText *why) {
  why->present = a->has_text;
  snprintf(why->text, sizeof why->text, "%s", a->has_text ? a->text : "");
}

/* ---- slots ---- */
static bool live;
/* Round 35: TFP_OPS_MEMO=1 runs every vector with the memo live (tfp_ops_set_memo after each "new"); the counts of the
 * backends the runs made are summed here for the summary line. */
static uint64_t memo_served_total, memo_checked_total, memo_saved_total;
static unsigned memo_off_backends;
static void memo_tally(void) {
  if (!memo_vectors || !live) return;
  for (int m = 0; m < TFP_OPS_TAKES; m++) memo_served_total += backend.perf.memo_served[m], memo_checked_total += backend.perf.memo_checked[m];
  memo_saved_total += backend.perf.memo_saved_reads;
  memo_off_backends += backend.perf.off.has;
  if (backend.perf.off.has && getenv("TFP_OPS_MEMO_WHY"))
    fprintf(stderr, "memo off: run %s, mode %d, %s at %s (+0x%zx), epoch %llu\n", run->name, backend.perf.off.mode,
            backend.perf.off.moved ? "moved" : "mismatch", backend.perf.off.field, backend.perf.off.offset, (unsigned long long)backend.perf.off.epoch);
}
static TfpOpsSnapshot snaps[16];
static bool has_snap[16];
static TfpOpsLease *leases[63];
static TfpOpsToken *tokens[63];
static TfpOpsAction actions[4];
static bool has_action[4];
static void *arena[4096];
static unsigned arena_count;
static void *fresh(size_t size) {
  void *p = calloc(1, size);
  arena[arena_count++] = p;
  return p;
}
static const char *lease_slot(const TfpOpsLease *l) {
  if (!l) return "-";
  for (int i = 0; i < 63; i++)
    if (leases[i] == l) return N(i);
  return "?";
}

/* ---- host ---- */
static uint64_t host_module(void *user, TfpOpsModule which) {
  (void)user;
  return which == TFP_OPS_GAME ? state.game : state.exe;
}
/* HellForge 0.5 (src/entity_fields.h): in the second pass every script runs with the entity records moved MOVED_RECORDS
 * from the manager (before it). The scripts write them at the game's place; the fake process serves them at the moved
 * place and denies the game's, so a read at the old place fails the run. Every answer must still be retail's. */
#define MOVED_RECORDS (-INT64_C(0x2000000))
#define RECORDS_SPAN (1048576u * 24u) /* every index the maps may name (their limit), not only 0.5's 4096 */
static bool moved_pass;
static TfpEntityFields moved_fields;
static uint64_t record_view(uint64_t at, bool *denied) { /* the scripts' address of a byte the backend reads */
  static uint64_t world; /* the last world the game's cell named: a script may unmap the cell after the backend read it */
  uint8_t bytes[8];
  bool readable = true;
  *denied = false;
  if (!moved_pass) return at;
  for (unsigned i = 0; i < 8 && readable; i++) readable = peek(state.game + FP_WORLD + i, bytes + i);
  if (readable) memcpy(&world, bytes, 8);
  if (!world) return at;
  const uint64_t moved = world + (uint64_t)MOVED_RECORDS, own = world + FP_ENTITY_ROWS;
  if (at - moved < RECORDS_SPAN) return own + (at - moved);
  if (at - own < RECORDS_SPAN) *denied = true;
  return at;
}
static bool host_read(void *user, uint64_t at, void *out, size_t size) {
  bool all = true, denied = false;
  (void)user;
  for (size_t i = 0; i < size && all; i++) {
    const uint64_t from = record_view(at + i, &denied);
    all = !denied && peek(from, (uint8_t *)out + i);
  }
  sprung(size ? record_view(at, &denied) : at, size);
  return all;
}
static bool host_write(void *user, uint64_t at, const void *bytes, size_t size) {
  uint64_t value = 0;
  (void)user;
  memcpy(&value, bytes, size);
  line();
  emit("write %s %u %s", N((double)at), (unsigned)size, N((double)value));
  for (size_t i = 0; i < size; i++) poke(at + i, ((const uint8_t *)bytes)[i]);
  return true;
}
static void host_query(void *user, uint64_t at, TfpOpsRegion *out) {
  (void)user;
  line();
  emit("query %s", address_name(at));
  out->answered = state.region.answered;
  out->state = state.region.state, out->kind = state.region.kind, out->protect = state.region.protect;
  out->allocation = state.region.allocation == 1 ? state.game : state.region.allocation == 2 ? state.exe : 0;
}
static bool host_call(void *user, TfpOpsNative which, uint64_t address, const uint64_t args[4], uint64_t *result, TfpOpsText *raised) {
  static const char *const names[] = {"allowed", "enter", "exit", "presentation", "body_exists", "body_trigger", "detach"};
  static const unsigned counts[] = {2, 3, 1, 4, 2, 2, 2};
  Answer a;
  (void)user;
  line();
  emit("call %s %s", names[which], address_name(address));
  for (unsigned i = 0; i < counts[which]; i++) emit(" %s", N((double)args[i]));
  bool has = answer(names[which], &a);
  if (took(has, &a, raised)) return false;
  *result = has ? (uint64_t)(int64_t)a.code : 1;
  return true;
}
static void host_log(void *user, const char *text) {
  (void)user;
  const char *spelled = Q(text); /* the same spelling of addresses as in answers; without the quotes */
  line();
  emit("log %.*s", (int)strlen(spelled) - 2, spelled + 1);
}
static TfpOpsForeign hook_foreign(void *user, TfpOpsText *raised) {
  Answer a;
  (void)user;
  line();
  emit("hook foreign_camera");
  bool has = answer("foreign_camera", &a);
  if (took(has, &a, raised)) return TFP_OPS_FOREIGN_RAISED;
  if (!has || a.code == 0) return TFP_OPS_FOREIGN_FALSE;
  return a.code == 1 ? TFP_OPS_FOREIGN_TRUE : TFP_OPS_FOREIGN_OTHER;
}
static TfpOpsResult hook_before_entry(void *user, TfpOpsText *why) {
  Answer a;
  (void)user;
  line();
  emit("hook camera_before_entry");
  bool has = answer("camera_before_entry", &a);
  if (took(has, &a, why)) return TFP_OPS_RAISED;
  if (!has || a.code == 1) return TFP_OPS_TRUE;
  second(&a, why);
  return a.code == 0 ? TFP_OPS_FALSE : TFP_OPS_NIL;
}
static bool placement_from(const double *nums, TfpOpsPlacement *p) {
  memset(p, 0, sizeof *p);
  if (nums[0] < 0) return false;
  p->present = (unsigned)nums[0];
  p->x = nums[1], p->y = nums[2], p->z = nums[3], p->yaw = nums[4], p->pitch = nums[5], p->roll = nums[6];
  return true;
}
static TfpOpsResult hook_resolver(void *user, const char *key, TfpOpsPlacement *out, TfpOpsText *raised) {
  Answer a;
  (void)user;
  line();
  emit("hook placement_resolver %s", key);
  bool has = answer("placement_resolver", &a);
  if (took(has, &a, raised)) return TFP_OPS_RAISED;
  if (!has || a.code != 1 || !placement_from(a.nums, out)) return TFP_OPS_NIL;
  if (!(out->present & TFP_OPS_YAW)) out->yaw = 0;
  if (!(out->present & TFP_OPS_PITCH)) out->pitch = 0;
  if (!(out->present & TFP_OPS_ROLL)) out->roll = 0;
  return TFP_OPS_TRUE;
}
static uint64_t identity_of(double slot, bool player) {
  int index = (int)slot;
  if (index == -1) return 0;
  if (index == -2) return UINT64_C(0xA07E4);
  if (index < 0 || index > 15 || !has_snap[index]) return 0;
  return player ? tfp_ops_player_key(snaps + index) : tfp_ops_identity_key(snaps + index);
}
static bool phase_from(const double *nums, TfpOpsPhase *t) {
  memset(t, 0, sizeof *t);
  if (nums[0] < 0) return false;
  t->has_epoch = nums[1] == nums[1], t->epoch = nums[1];
  t->has_progress = nums[2] == nums[2], t->progress = nums[2];
  t->ads = nums[3] == 0 ? 0 : nums[3] == 1 ? 1 : -1;
  t->identity = identity_of(nums[4], false);
  t->player_identity = identity_of(nums[5], true);
  t->has_started = nums[6] == nums[6], t->started = nums[6];
  t->has_duration = nums[7] == nums[7], t->duration = nums[7];
  t->continuous = nums[8] == 0 ? 0 : nums[8] == 1 ? 1 : -1;
  t->reason = nums[9] >= 1 && nums[9] <= 10 ? (int)nums[9] : 0;
  t->action = nums[10] >= 0 ? (int)nums[10] : -1;
  return true;
}
static TfpOpsResult hook_transition(void *user, TfpOpsPhase *out, TfpOpsText *raised) {
  Answer a;
  (void)user;
  line();
  emit("hook presentation_transition");
  bool has = answer("presentation_transition", &a);
  if (took(has, &a, raised)) return TFP_OPS_RAISED;
  if (!has || a.code != 1 || !phase_from(a.nums, out)) return TFP_OPS_NIL;
  return TFP_OPS_TRUE;
}

/* ---- the scripted pose and alignment helpers ---- */
typedef struct FakeHandle { TfpOpsHandle handle; int id; } FakeHandle;
typedef struct Fake { char tag; TfpOpsPoseHelper api; FakeHandle *owned; } Fake;
static Fake fakes[2];
static int native_count, handle_count;
static const char *handle_id(const TfpOpsHandle *handle) {
  char *out = scratch();
  if (!handle) return "h-";
  snprintf(out, 512, "h%d", ((const FakeHandle *)handle)->id);
  return out;
}
static const char *config_text(const TfpOpsHelperConfig *c) {
  char *out = scratch();
  snprintf(out, 512, "%s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s", address_name(c->game), address_name(c->exe),
           N((double)c->context), N((double)c->request - (double)c->context), N((double)c->avatar_owner), N(c->avatar_index),
           N(c->avatar), N(c->weapon), N(c->body), N(c->viewmodel), N(c->duration_ms), c->pose ? N((double)c->weapon_descriptor) : "-",
           c->pose ? N(c->weapon_unit) : "-", c->pose ? N(c->blend_ms) : "-", c->pose ? B(c->steady_entry) : "-",
           c->pose ? N(c->offset_x) : "-", c->pose ? N(c->offset_y) : "-", c->pose ? N(c->offset_z) : "-");
  return out;
}
static bool helper_port(Fake *f, const char *name, const char *text, Answer *a) {
  char full[40];
  line();
  emit("helper %c.%s%s%s", f->tag, name, text ? " " : "", text ? text : "");
  snprintf(full, sizeof full, "%c.%s", f->tag, name);
  return answer(full, a);
}
static TfpOpsResult plain(bool has, const Answer *a, TfpOpsText *why) {
  if (took(has, a, why)) return TFP_OPS_RAISED;
  if (!has) return TFP_OPS_TRUE;
  second(a, why);
  return a->code == 1 ? TFP_OPS_TRUE : a->code == 0 ? TFP_OPS_FALSE : TFP_OPS_NIL;
}
static FakeHandle *own(Fake *f) {
  FakeHandle *h = fresh(sizeof *h);
  h->handle.owner = &f->api;
  h->id = ++handle_count;
  f->owned = h;
  return h;
}
static void stats_from(const Answer *a, bool numeric, TfpOpsHelperStats *s) {
  double armed = a && a->count > 0 ? a->nums[0] : 1, expired = a && a->count > 1 ? a->nums[1] : 0;
  memset(s, 0, sizeof *s);
  /* stats(): 0 false, 1 true, n: the number n-1. finish(): the number itself. */
  s->armed = numeric ? (int)armed : armed <= 1 ? (int)armed : (int)armed - 1;
  s->expired = numeric ? (int)expired : expired <= 1 ? (int)expired : (int)expired - 1;
  s->has_error = !(a && a->count > 2) || a->nums[2] == a->nums[2];
  s->error = a && a->count > 2 && s->has_error ? a->nums[2] : 0;
  s->target_weight = a && a->count > 3 ? a->nums[3] : 1;
  s->blend = a && a->count > 4 ? a->nums[4] : 1;
}
static TfpOpsResult fake_prepare(void *user, const TfpOpsHelperConfig *config, void **native, TfpOpsText *why) {
  Answer a;
  bool has = helper_port(user, "prepare", config_text(config), &a);
  if (took(has, &a, why)) return TFP_OPS_RAISED;
  if (!has || a.code == 1) {
    *native = (void *)(intptr_t)++native_count;
    return TFP_OPS_TRUE;
  }
  second(&a, why);
  return a.code == 0 ? TFP_OPS_FALSE : TFP_OPS_NIL;
}
static TfpOpsResult fake_begin(void *user, const TfpOpsHelperConfig *config, void *native, TfpOpsHandle **handle, TfpOpsText *why) {
  Fake *f = user;
  Answer a;
  char text[640];
  snprintf(text, sizeof text, "%s n%s", config_text(config), N((double)(intptr_t)native));
  bool has = helper_port(f, "begin", text, &a);
  if (has) apply_patch(a.patch);
  if (!has || a.code == 1) {
    *handle = &own(f)->handle;
    return TFP_OPS_TRUE;
  }
  second(&a, why);
  if (a.code == 2) return own(f), TFP_OPS_FALSE;
  if (a.code == 98 || a.code == 99) {
    if (a.code == 98) own(f);
    why->present = true;
    snprintf(why->text, sizeof why->text, "%s", a.has_text ? a.text : "raised");
    return TFP_OPS_RAISED;
  }
  return a.code == 0 ? TFP_OPS_FALSE : TFP_OPS_NIL;
}
static TfpOpsResult fake_owned_handle(void *user, TfpOpsHandle **handle, TfpOpsText *why) {
  Fake *f = user;
  Answer a;
  bool has = helper_port(f, "owned_handle", NULL, &a);
  if (took(has, &a, why)) return TFP_OPS_RAISED;
  *handle = NULL;
  if (!has) *handle = f->owned ? &f->owned->handle : NULL;
  else if (a.code == 3) {
    FakeHandle *other = fresh(sizeof *other);
    other->handle.owner = &f->api;
    *handle = &other->handle;
  }
  return TFP_OPS_TRUE;
}
static TfpOpsResult fake_finish(void *user, TfpOpsHandle *handle, bool *has_stats, TfpOpsHelperStats *stats, TfpOpsText *why) {
  Fake *f = user;
  Answer a;
  bool has = helper_port(f, "finish", handle_id(handle), &a);
  if (took(has, &a, why)) return TFP_OPS_RAISED;
  if (has && (a.code == 0 || a.code == -1)) {
    second(&a, why);
    return a.code == 0 ? TFP_OPS_FALSE : TFP_OPS_NIL;
  }
  if (handle) handle->disarmed = true;
  if (f->owned && &f->owned->handle == handle) f->owned = NULL;
  *has_stats = has && a.code == 1;
  if (*has_stats) stats_from(&a, true, stats);
  return TFP_OPS_TRUE;
}
static TfpOpsResult fake_stats(void *user, TfpOpsHandle *handle, TfpOpsHelperStats *stats, TfpOpsText *why) {
  Answer a;
  bool has = helper_port(user, "stats", handle_id(handle), &a);
  if (took(has, &a, why)) return TFP_OPS_RAISED;
  if (!has || a.code == 1) {
    stats_from(has ? &a : NULL, false, stats);
    return TFP_OPS_TRUE;
  }
  second(&a, why);
  return a.code == 0 ? TFP_OPS_NIL : TFP_OPS_FALSE;
}
static TfpOpsResult fake_set_placement(void *user, TfpOpsHandle *handle, double x, double y, double z, TfpOpsText *why) {
  Answer a;
  char text[256];
  snprintf(text, sizeof text, "%s %s %s %s", handle_id(handle), N(x), N(y), N(z));
  bool has = helper_port(user, "set_placement", text, &a);
  return plain(has, &a, why);
}
static TfpOpsResult fake_set_ads_placement(void *user, TfpOpsHandle *handle, double x, double y, double z, TfpOpsText *why) {
  Answer a;
  char text[256];
  snprintf(text, sizeof text, "%s %s %s %s", handle_id(handle), N(x), N(y), N(z));
  bool has = helper_port(user, "set_ads_placement", text, &a);
  return plain(has, &a, why);
}
static TfpOpsResult fake_set_zoom_policy(void *user, TfpOpsHandle *handle, bool active, TfpOpsText *why) {
  Answer a;
  char text[64];
  snprintf(text, sizeof text, "%s %s", handle_id(handle), B(active));
  bool has = helper_port(user, "set_zoom_policy", text, &a);
  return plain(has, &a, why);
}
static TfpOpsResult fake_transition(void *user, TfpOpsHandle *handle, const TfpOpsPhase *token, TfpOpsText *why) {
  Answer a;
  char text[256];
  snprintf(text, sizeof text, "%s %s %s %s", handle_id(handle), N(token->epoch), N(token->progress), B(token->ads == 1));
  bool has = helper_port(user, "transition", text, &a);
  return plain(has, &a, why);
}
static TfpOpsResult fake_set_motion(void *user, TfpOpsHandle *handle, double dx, double dy, double dz, double qx, double qy, double qz,
                                    double qw, bool authored, TfpOpsText *why) {
  Answer a;
  char text[400];
  snprintf(text, sizeof text, "%s %s %s %s %s %s %s %s %s", handle_id(handle), N(dx), N(dy), N(dz), N(qx), N(qy), N(qz), N(qw), B(authored));
  bool has = helper_port(user, "set_motion", text, &a);
  return plain(has, &a, why);
}
static void fake_init(Fake *f, char tag) {
  memset(f, 0, sizeof *f);
  f->tag = tag;
  f->api = (TfpOpsPoseHelper){f, fake_prepare, fake_begin, fake_owned_handle, fake_finish, fake_stats, fake_set_placement,
                              fake_set_zoom_policy, fake_set_ads_placement, fake_transition, fake_set_motion};
}
static const TfpOpsPoseHelper *load(int which, TfpOpsText *raised) {
  Answer a;
  line();
  emit("load %c", fakes[which].tag);
  bool has = answer(which ? "load_A" : "load_P", &a);
  if (took(has, &a, raised)) return NULL;
  return &fakes[which].api;
}
static const TfpOpsPoseHelper *load_pose(void *user, TfpOpsText *raised) { return (void)user, load(0, raised); }
static const TfpOpsPoseHelper *load_alignment(void *user, TfpOpsText *raised) { return (void)user, load(1, raised); }
static TfpOpsHost host = {NULL, false, host_module, host_read, host_write, host_query, host_call, NULL, host_log,
                          NULL, NULL, NULL, NULL, load_pose, load_alignment, NULL};

/* ---- printing what retail's tables hold ---- */
static const char *same_list(const TfpOpsSnapshot *s, bool player) {
  char *out = scratch();
  size_t used = 0;
  out[0] = 0;
  for (int i = 0; i < 16; i++) {
    if (!has_snap[i]) continue;
    bool same = player ? tfp_ops_same_player(snaps + i, s) : tfp_ops_same_identity(snaps + i, s);
    if (same) used += (size_t)snprintf(out + used, 512 - used, "%s%d", used ? "," : "", i);
  }
  return out;
}
static void action_text(const TfpOpsAction *a) {
  static const unsigned shown[] = {1, 3, 10, 11, 14};
  emit("%s %s %s %s %s ", N(a->body), N((double)a->body_object), N((double)a->graph), N((double)a->instance), N(a->layer_count));
  for (int i = 7; i >= 0; i--) emit("%02X", a->resource[i]);
  emit(" %s", B(a->resource_match));
  for (int i = 0; i < 5; i++) emit(" %s", a->sampled >> shown[i] & 1 ? N(a->states[shown[i]]) : "-");
  emit(" u");
  bool first = true;
  for (unsigned layer = 1; layer <= 32; layer++)
    if (a->unknown >> layer & 1) emit("%s%u", first ? "" : ",", layer), first = false;
  emit(" %s", B(a->sprint_hypothesis));
}
static void snapshot_text(const TfpOpsSnapshot *s) {
  emit("k=%s h=%s t=%s rec=%s ra=%s rw=%s ctx=%s cam=%s world=%s ctl=%s cb=%s ca=%s bl=%s av=%s ad=%s rl=%s own=%s ai=%s body=%s", N(s->camera_kind),
       N(s->head), N(s->tail), N((double)s->record - (double)s->context), N(s->request_avatar), N(s->request_weapon), N((double)s->context),
       N((double)s->camera), N((double)s->world), N((double)s->controller), hex(s->controller_bytes, 6), B(s->controller_active),
       B(s->blocked), N(s->avatar), hex(s->avatar_descriptor, 20), B(s->request_local), N((double)s->avatar_owner), N(s->avatar_index),
       N(s->body));
  emit(" fa=%s fl=%s vm=%s aim=%s sh=%s seat=%s rel=%s safe=%s wt=%s hct=%s pin=%s cu=%s fc=%s why=%s",
       N((double)s->flags_address - (double)s->avatar_owner - (double)s->avatar_index * OPS_STRIDE - (double)OPS_FLAGS), hex(s->flags, 24),
       N(s->viewmodel), B(s->aiming), B(s->shoulder_aim), B(s->seated), B(s->reloading), B(s->safe), B(s->weapon_transition),
       B(s->head_camera_transition), s->pin_camera ? "t" : "-", s->pin_camera ? N(s->camera_unit) : "-", s->foreign_camera ? "t" : "-",
       s->has_reason ? Q(s->reason) : "-");
  if (s->full)
    emit(" w=%s wu=%s wcd=%s wd=%s wr=%s es=%s npe=%s act=", N(s->weapon), N(s->weapon_unit), N((double)s->weapon_component_descriptor),
         hex(s->weapon_descriptor, 20), B(s->weapon_ready), B(s->engine_safe), B(s->native_pose_eligible));
  else emit(" w=- wu=- wcd=- wd=- wr=- es=- npe=- act=");
  if (s->has_action) action_text(&s->action);
  else emit("-");
  emit(" ae=%s id=%s pid=%s", s->has_action_error ? Q(s->action_error) : "-", same_list(s, false), same_list(s, true));
}
static const char *stats_text(bool has, const TfpOpsHelperStats *s) {
  char *out = scratch();
  if (!has) return "-";
  snprintf(out, 512, "%s,%s,%s,%s,%s", s->normalised ? B(s->armed) : N(s->armed), s->normalised ? B(s->expired) : N(s->expired),
           s->has_error ? N(s->error) : "-", N(s->target_weight), N(s->blend));
  return out;
}
static char *shown[64];
/* Drops what was just written from `start` when it is what this slot showed last time. */
static void unchanged(int slot, size_t start) {
  if (shown[slot] && !strcmp(shown[slot], trace + start)) {
    trace_used = start;
    trace[start] = 0;
    return;
  }
  free(shown[slot]);
  shown[slot] = strdup(trace + start);
}
static void forget_shown(void) {
  for (int i = 0; i < 64; i++) free(shown[i]), shown[i] = NULL;
}
static void state_text(void) {
  const TfpOps *b = &backend;
  line();
  emit("B e=%s a=%s al=%s wl=%s pp=", N((double)b->frame_epoch), B(b->frame_active), lease_slot(b->alignment_lease), lease_slot(b->warm_lease));
  if (b->has_pose_placement)
    emit("%s,%s,%s,%s,%s,%s", N(b->pose_placement.x), N(b->pose_placement.y), N(b->pose_placement.z), N(b->pose_placement.yaw),
         N(b->pose_placement.pitch), N(b->pose_placement.roll));
  else emit("-");
  emit(" key=%s%s keeps=%s det=%s ppe=%s ppl=%s pub=%s coi=%s rdc=", b->has_placement_weapon_key ? "1" : "-",
       b->has_placement_weapon_key ? b->placement_weapon_key : "", b->aim_view_keeps ? N(b->aim_view_keeps) : "-",
       b->seated_detaches ? N(b->seated_detaches) : "-", b->has_presentation_pose_epoch ? N(b->presentation_pose_epoch) : "-",
       lease_slot(b->presentation_pose_lease), B(b->publication.has), b->camera_only_identity.has ? B(b->camera_only_identity.hammer) : "-");
  if (b->renderer.has)
    emit("t%s%s%s", B(b->renderer.has_indices), b->renderer.has_indices && b->renderer.has_index[0] ? N(b->renderer.index[0]) : "-",
         b->renderer.has_indices && b->renderer.has_index[1] ? N(b->renderer.index[1]) : "-");
  else emit("f---");
  emit(" ph=%s ah=%s pose=%s align=%s", fakes[0].owned ? N(fakes[0].owned->id) : "-", fakes[1].owned ? N(fakes[1].owned->id) : "-",
       B(b->pose != NULL), B(b->alignment != NULL));
  for (int i = 0; i < 63; i++) { /* a lease line (and the token line) only when it changed, as the Lua runner does */
    const TfpOpsLease *l = leases[i];
    if (!l) continue;
    size_t start = trace_used;
    emit("\nL%d o=%s,%s req=%s boot=%s own=%s done=%s cu=%s err=%s pbe=%s al=", i, N(l->origin.camera_kind), N(l->origin.tail),
         N((double)l->request - (double)l->origin.context), l->bootstrap ? "t" : "-", B(l->owner != NULL), l->done ? "t" : "-",
         l->cleanup_only ? "t" : "-", l->has_error ? Q(l->error) : "-", tri(l->pose_blend_entry));
    if (l->has_alignment) {
      char tag = l->alignment.helper == &fakes[0].api ? 'P' : 'A';
      emit("%s,%s,%s,n%s,%c", l->alignment.kind == TFP_OPS_KIND_POSE ? "pose" : "alignment", B(l->alignment.ended),
           l->alignment.handle ? handle_id(l->alignment.handle) : "h-", N((double)(intptr_t)l->alignment.prepared), tag);
    } else emit("-");
    emit(" eac=%s ecc=%s bac=%s bcc=%s as=%s ps=%s pe=%s por=%s prr=%s op=%s bpa=%s bpr=%s", tri(l->entry_aim_changed),
         tri(l->entry_controller_changed), tri(l->body_event_aim_changed), tri(l->body_event_controller_changed),
         stats_text(l->has_alignment_stats, &l->alignment_stats), stats_text(l->has_pose_stats, &l->pose_stats),
         l->has_pose_error ? N(l->pose_error) : "-", l->pose_owner_retired ? "t" : "-", l->has_pose_retire_reason ? Q(l->pose_retire_reason) : "-",
         l->orphan_polls ? N(l->orphan_polls) : "-", l->body_pose_attempted ? "t" : "-", l->body_pose_released ? "t" : "-");
    unchanged(i, start);
  }
  size_t start = trace_used;
  emit("\nT ");
  bool first = true;
  for (int i = 0; i < 63; i++)
    if (tokens[i]) emit("%s%d=%s", first ? "" : " ", i, B(tokens[i]->used)), first = false;
  unchanged(63, start);
}
static void result(TfpOpsResult r, const TfpOpsText *why) {
  line();
  if (r == TFP_OPS_RAISED) {
    emit("= R %s", Q(why->text));
    return;
  }
  emit("= %s", r == TFP_OPS_TRUE ? "t" : r == TFP_OPS_FALSE ? "f" : "-");
  if (why->present) emit(" %s", Q(why->text));
}
static void config_result(TfpOpsResult r, const TfpOpsConfig *c, const TfpOpsText *why) {
  if (r != TFP_OPS_TRUE) {
    result(r, why);
    return;
  }
  line();
  emit("= %s %s %s %s %s %s %s %s %s %s", address_name(c->game), address_name(c->exe), N((double)c->context), N((double)c->camera),
       N((double)c->avatar_owner), c->has_request ? N((double)c->request - (double)c->context) : "-", N(c->avatar_index), N(c->avatar),
       N(c->body), c->has_weapon ? N(c->weapon) : "-");
  if (c->is_camera)
    emit(" f f %s f %s %s %s %s %s %s %s %s", B(c->presentation_enabled), N(c->camera_unit), N(c->camera_kind), N(c->forward), N(c->up),
         c->has_right ? N(c->right) : "-", N(c->smoothing_ms), N(c->blend_ms), N(c->max_gap_ms));
  else emit(" - - - - - - - - - - - -");
}
static void context_result(bool ok, const TfpOpsContext *c, const TfpOpsText *why) {
  line();
  if (!ok) {
    emit("= R %s", Q(why->text));
    return;
  }
  emit("= %s %s %s %s %s %s %s %s %s %s", address_name(c->exe), N(c->unit), N(c->index), N(c->generation), N((double)c->object),
       N((double)c->registry), N((double)c->units), N((double)c->generations), c->has_owner ? N((double)c->owner) : "-",
       c->has_avatar_index ? N(c->avatar_index) : "-");
  if (c->pose)
    emit(" %s %s %s %s %s %s", N((double)c->weapon_descriptor), hex(c->weapon_bytes, 20), N(c->weapon_unit), N(c->weapon_index),
         N(c->weapon_generation), N((double)c->weapon_object));
  else emit(" - - - - - -");
}

/* ---- steps ---- */
static const TfpOpsSnapshot *snap_arg(double index) { return index >= 0 && index < 16 && has_snap[(int)index] ? snaps + (int)index : NULL; }
static TfpOpsLease *lease_arg(double index) { return index >= 0 && index < 63 ? leases[(int)index] : NULL; }
static TfpOpsToken *token_arg(double index) { return index >= 0 && index < 63 ? tokens[(int)index] : NULL; }
static void keep_lease(double index, TfpOpsResult r, TfpOpsLease *l) {
  if (r == TFP_OPS_TRUE && index >= 0 && index < 63) leases[(int)index] = l;
}
static void keep_token(double index, TfpOpsResult r, TfpOpsToken *t) {
  if (r == TFP_OPS_TRUE && index >= 0 && index < 63) tokens[(int)index] = t;
}
static const void *binding_ids[8][4];
static TfpOpsBinding binding(double kind, double which) {
  static const uint64_t offsets[3] = {OPS_RENDER_GET, OPS_RENDER_SET, 0x1234};
  TfpOpsBinding b = {&binding_ids[(int)kind][(int)which], state.exe + offsets[(int)which], kind != 0};
  return b;
}
static void step(const OpsStep *s) {
  const double *a = s->nums;
  const char *op = s->op;
  TfpOps *b = &backend;
  TfpOpsText why;
  TfpOpsResult r;
  memset(&why, 0, sizeof why);
#define IS(name) (!strcmp(op, name))
  if (IS("new")) {
    state.wine = a[0] == 1;
    host.wine = state.wine;
    fake_init(fakes, 'P');
    fake_init(fakes + 1, 'A');
    memo_tally();
    tfp_ops_init(b, &host, a[2] == 1 ? &fakes[1].api : NULL, a[1] == 1 ? &fakes[0].api : NULL);
    if (memo_vectors) tfp_ops_set_memo(b, true);
    memset(has_snap, 0, sizeof has_snap);
    memset(leases, 0, sizeof leases);
    memset(tokens, 0, sizeof tokens);
    memset(has_action, 0, sizeof has_action);
    native_count = handle_count = 0;
    forget_shown();
    live = true;
  } else if (IS("patch")) {
    apply_patch((int)a[0]);
  } else if (IS("load")) {
    first_image();
    apply_patch((int)a[0]);
    armed_count = 0;
    for (unsigned i = 0; i < port_count; i++) ports[i].head = ports[i].tail = 0;
  } else if (IS("trap")) {
    if (a[0] < 0) armed_count = 0;
    else {
      armed[armed_count].at = run->traps[(int)a[0]].at, armed[armed_count].size = run->traps[(int)a[0]].size;
      armed[armed_count].patch = (int)a[1], armed[armed_count++].count = (int)a[2];
    }
  } else if (IS("ans")) {
    char name[64];
    const char *bar = strchr(s->text, '|');
    snprintf(name, sizeof name, "%.*s", bar ? (int)(bar - s->text) : (int)strlen(s->text), s->text);
    Port *p = port(name, true);
    Answer entry;
    memset(&entry, 0, sizeof entry);
    entry.code = (int)a[0], entry.patch = (int)a[1];
    for (unsigned i = 3; i < s->count && entry.count < 12; i++) entry.nums[entry.count++] = a[i];
    entry.has_text = bar != NULL;
    if (bar) snprintf(entry.text, sizeof entry.text, "%s", bar + 1);
    if (a[2] == 1) p->has_default = true, p->fallback = entry;
    else if (a[2] == 2) p->has_default = false, p->head = p->tail = 0;
    else p->fifo[p->tail++ % 64] = entry;
  } else if (IS("hook")) {
    bool on = a[0] == 1;
    if (memo_vectors) tfp_ops_memo_forget(b); /* round 35: a hook added or taken away inside the frame */
    if (!strcmp(s->text, "foreign_camera")) host.foreign_camera = on ? hook_foreign : NULL;
    else if (!strcmp(s->text, "camera_before_entry")) host.camera_before_entry = on ? hook_before_entry : NULL;
    else if (!strcmp(s->text, "placement_resolver")) host.placement_resolver = on ? hook_resolver : NULL;
    else if (!strcmp(s->text, "presentation_transition")) host.presentation_transition = on ? hook_transition : NULL;
    else if (!strcmp(s->text, "P.owned_handle")) fakes[0].api.owned_handle = on ? fake_owned_handle : NULL;
    else if (!strcmp(s->text, "P.transition")) fakes[0].api.transition = on ? fake_transition : NULL;
    else abort();
  } else if (IS("set")) {
    if (memo_vectors) tfp_ops_memo_forget(b); /* round 35: the profile or the scene changed inside the frame */
    if (!strcmp(s->text, "region")) {
      state.region.state = (uint32_t)a[0], state.region.kind = (uint32_t)a[1], state.region.protect = (uint32_t)a[2];
      state.region.allocation = (int)a[3], state.region.answered = a[4] == 1;
    } else if (!strcmp(s->text, "keep_aim_view")) b->profile.keep_aim_view = a[0] == 1;
    else if (!strcmp(s->text, "seated_head")) b->profile.seated_head = a[0] == 1;
    else if (!strcmp(s->text, "camera_profile")) b->profile.has_camera = a[0] == 1;
    else if (!strcmp(s->text, "support_grip_tracking")) b->support_grip_tracking = a[0] == 1;
    else if (!strcmp(s->text, "loader")) host.load_pose = a[0] == 1 ? load_pose : NULL, host.load_alignment = a[0] == 1 ? load_alignment : NULL;
    else if (!strcmp(s->text, "fird")) {
      b->fird_camera_active = a[0] == 1;
      b->has_fird_camera_offset = a[1] == 1;
      if (b->has_fird_camera_offset) b->fird_camera_offset[0] = a[2], b->fird_camera_offset[1] = a[3], b->fird_camera_offset[2] = a[4];
    } else abort();
  } else if (IS("begin_frame")) {
    tfp_ops_begin_frame(b);
  } else if (IS("end_frame")) {
    tfp_ops_end_frame(b);
  } else if (IS("camera_ready")) {
    r = tfp_ops_camera_ready(b, &why);
    result(r, &why);
  } else if (IS("snap")) {
    TfpOpsSnapshot taken;
    r = a[0] == 0 ? tfp_ops_snapshot(b, &taken, &why) : a[0] == 1 ? tfp_ops_player_snapshot(b, &taken, &why) : tfp_ops_pin_player_snapshot(b, &taken, &why);
    if (r == TFP_OPS_TRUE) {
      snaps[(int)a[1]] = taken, has_snap[(int)a[1]] = true;
      line();
      emit("= ");
      snapshot_text(&taken);
    } else result(r, &why);
  } else if (IS("backpack")) {
    TfpOpsBackpack pack;
    r = tfp_ops_backpack(b, snap_arg(a[0]), &pack, &why);
    if (r == TFP_OPS_TRUE) {
      line();
      emit("= %s %s %s", N(pack.ref), N(pack.entity), hex(pack.descriptor, 20));
    } else result(r, &why);
  } else if (IS("camera_only")) {
    r = tfp_ops_camera_only_weapon(b, snap_arg(a[0]), &why);
    result(r, &why);
  } else if (IS("action")) {
    TfpOpsAction action;
    r = tfp_ops_action_state(b, snap_arg(a[0]), &action, &why);
    if (r == TFP_OPS_TRUE) {
      actions[(int)a[1]] = action, has_action[(int)a[1]] = true;
      line();
      emit("= ");
      action_text(&action);
    } else result(r, &why);
  } else if (IS("on_foot")) {
    bool on = tfp_ops_on_foot(b, snap_arg(a[0]), a[1] >= 0 && has_action[(int)a[1]] ? actions + (int)a[1] : NULL);
    result(on ? TFP_OPS_TRUE : TFP_OPS_FALSE, &why);
  } else if (IS("camera_config") || IS("fov_config") || IS("blur_config") || IS("fird_fov_config")) {
    TfpOpsConfig c;
    memset(&c, 0, sizeof c);
    r = IS("camera_config") ? tfp_ops_camera_config(b, &c, &why)
        : IS("fov_config") ? tfp_ops_fov_config(b, lease_arg(a[0]), &c, &why)
        : IS("blur_config") ? tfp_ops_blur_config(b, lease_arg(a[0]), &c, &why) : tfp_ops_fird_fov_config(b, &c, &why);
    config_result(r, &c, &why);
  } else if (IS("warm_start")) {
    TfpOpsLease *l = fresh(sizeof *l);
    r = tfp_ops_warm_start(b, snap_arg(a[0]), l, &why);
    keep_lease(a[1], r, l);
    result(r, &why);
  } else if (IS("warm_finish")) {
    r = tfp_ops_warm_finish(b, lease_arg(a[0]), &why);
    result(r, &why);
  } else if (IS("presentation")) {
    r = tfp_ops_invoke_presentation(b, snap_arg(a[0]), a[1] == 1, &why);
    result(r, &why);
  } else if (IS("prepare_pose") || IS("prepare_alignment") || IS("prepare_body_pose")) {
    TfpOpsToken *t = fresh(sizeof *t);
    r = IS("prepare_pose") ? tfp_ops_prepare_pose(b, snap_arg(a[0]), t, &why)
        : IS("prepare_alignment") ? tfp_ops_prepare_alignment(b, snap_arg(a[0]), t, &why) : tfp_ops_prepare_body_pose(b, snap_arg(a[0]), t, &why);
    keep_token(a[1], r, t);
    result(r, &why);
  } else if (IS("enter")) {
    TfpOpsLease *l = fresh(sizeof *l);
    r = tfp_ops_enter(b, snap_arg(a[0]), token_arg(a[1]), l, &why);
    keep_lease(a[2], r, l);
    result(r, &why);
  } else if (IS("enter_pose")) {
    TfpOpsLease *l = fresh(sizeof *l);
    r = tfp_ops_enter_pose(b, snap_arg(a[0]), token_arg(a[1]), a[2], a[3] < 0 ? -1 : (int)a[3], l, &why);
    keep_lease(a[4], r, l);
    result(r, &why);
  } else if (IS("set_placement_defaults") || IS("set_pose_placement") || IS("set_ads_placement")) {
    TfpOpsPlacement p;
    unsigned at = IS("set_placement_defaults") ? 0 : 1;
    bool has = placement_from(a + at, &p);
    r = IS("set_placement_defaults") ? tfp_ops_set_placement_defaults(b, has ? &p : NULL, &why)
        : IS("set_pose_placement") ? tfp_ops_set_pose_placement(b, lease_arg(a[0]), has ? &p : NULL, &why)
                                   : tfp_ops_set_ads_placement(b, lease_arg(a[0]), has ? &p : NULL, &why);
    result(r, &why);
  } else if (IS("set_pose_zoom_policy")) {
    r = tfp_ops_set_pose_zoom_policy(b, lease_arg(a[0]), a[1] == 1, &why);
    result(r, &why);
  } else if (IS("set_pose_transition")) {
    TfpOpsPhase token;
    bool has = phase_from(a + 1, &token);
    r = tfp_ops_set_pose_transition(b, lease_arg(a[0]), has ? &token : NULL, &why);
    result(r, &why);
  } else if (IS("set_pose_motion")) {
    TfpOpsMotion m;
    memset(&m, 0, sizeof m);
    if (a[1] >= 0) {
      m.q_present = (unsigned)a[1];
      m.dx = a[2], m.dy = a[3], m.dz = a[4];
      for (int i = 0; i < 4; i++) m.q[i] = a[6 + i];
      m.authored_ads = a[10] == 1;
    }
    r = tfp_ops_set_pose_motion(b, lease_arg(a[0]), a[1] >= 0 ? &m : NULL, &why);
    result(r, &why);
  } else if (IS("pose_status") || IS("alignment_status")) {
    TfpOpsHelperStats stats;
    r = IS("pose_status") ? tfp_ops_pose_status(b, lease_arg(a[0]), &stats, &why) : tfp_ops_alignment_status(b, lease_arg(a[0]), &stats, &why);
    if (r == TFP_OPS_TRUE) {
      line();
      emit("= %s", stats_text(true, &stats));
    } else result(r, &why);
  } else if (IS("release_body_pose")) {
    r = tfp_ops_release_body_pose(b, lease_arg(a[0]), token_arg(a[1]), &why);
    result(r, &why);
  } else if (IS("keep_aim_view")) {
    r = tfp_ops_keep_aim_view(b, snap_arg(a[0]), &why);
    result(r, &why);
  } else if (IS("detach_seated_camera")) {
    r = tfp_ops_detach_seated_camera(b, &why);
    result(r, &why);
  } else if (IS("release")) {
    r = tfp_ops_release(b, lease_arg(a[0]), &why);
    result(r, &why);
  } else if (IS("renderer")) {
    static const TfpOpsSetting settings[] = {TFP_OPS_SETTING_DOF, TFP_OPS_SETTING_VIGNETTE, TFP_OPS_SETTING_OTHER, TFP_OPS_SETTING_DEFAULT};
    r = tfp_ops_renderer_dof_value(b, binding(a[0], a[1]), binding(a[2], a[3]), settings[(int)a[4]], &why);
    result(r, &why);
  } else if (IS("context")) {
    const TfpOpsSnapshot *snap = snap_arg(a[0]);
    TfpOpsContext c;
    if (!snap) {
      line();
      emit("= -");
    } else {
      bool ok = a[1] == 3 ? tfp_ops_pose_context(b, snap, &c, &why)
                          : tfp_ops_alignment_context(b, a[1] == 0 ? snap->viewmodel : a[1] == 1 ? snap->body : snap->full ? snap->weapon_unit : 0,
                                                      true, snap->avatar_owner, true, snap->avatar_index, true, &c, &why);
      context_result(ok, &c, &why);
    }
  } else if (IS("module") || IS("executable")) {
    uint64_t base = 0;
    bool ok = IS("module") ? tfp_ops_module(b, (TfpOpsScope)(int)a[0], &base, &why) : tfp_ops_alignment_executable(b, (TfpOpsExecutable)(int)a[0], &base, &why);
    line();
    if (ok) emit("= %s", address_name(base));
    else emit("= R %s", Q(why.text));
  } else if (IS("invalidate")) {
    tfp_ops_invalidate_frame_checks(b);
  } else if (IS("map") || IS("descriptor") || IS("peek")) {
    const TfpOpsSnapshot *snap = snap_arg(IS("map") ? a[3] : IS("descriptor") ? a[1] : a[2]);
    line();
    if (!snap) emit("= -");
    else if (IS("map")) {
      uint32_t index = 0;
      uint64_t at = a[0] == 0 ? snap->world + OPS_ENTITY_MAP : a[0] == 1 ? snap->avatar_owner + 0xf8 : snap->world + OPS_LIGHT_MAP;
      if (tfp_ops_map(b, at, (uint32_t)a[1], a[2] >= 0 ? (uint32_t)a[2] : 0, a[2] >= 0, &index, &why)) emit("= %s", N(index));
      else emit("= R %s", Q(why.text));
    } else if (IS("descriptor")) {
      uint8_t d[24];
      if (tfp_ops_descriptor(b, snap->world, (uint32_t)a[0], d, &why)) emit("= %s", hex(d, 24));
      else emit("= R %s", Q(why.text));
    } else {
      const uint64_t places[] = {snap->controller, snap->context, snap->context + 0x1f8, 4096, snap->camera, UINT64_C(0x800000000000) - 4};
      const size_t sizes[] = {0, 0, 0, 6, 0, 1025, 1024};
      uint64_t at = places[(int)a[1]], pointer = 0;
      uint8_t bytes[1025], byte = 0;
      uint32_t word = 0;
      int kind = (int)a[0];
      bool ok = kind == 0 ? tfp_ops_u8(b, at, &byte, &why) : kind == 1 ? tfp_ops_u32(b, at, &word, &why)
                : kind == 2 ? tfp_ops_ptr(b, at, &pointer, &why) : tfp_ops_read(b, at, bytes, sizes[kind], &why);
      if (!ok) emit("= R %s", Q(why.text));
      else if (kind == 0) emit("= %s", N(byte));
      else if (kind == 1) emit("= %s", N(word));
      else if (kind == 2) emit("= %s", N((double)pointer));
      else emit("= %u:%s", (unsigned)sizes[kind], hex(bytes, sizes[kind] < 8 ? sizes[kind] : 8));
    }
  } else {
    fprintf(stderr, "unknown op %s\n", op);
    exit(2);
  }
#undef IS
  if (live) state_text();
}

#ifndef OPS_OPEN_CONSTANTS
static bool uses_presentation(const OpsRun *r) {
  for (unsigned i = 0; i < r->step_count; i++)
    if (!strcmp(r->steps[i].op, "presentation")) return true;
  return false;
}
#endif
/* ---- the held release's host: an exit call that takes the top request off (or not), and its lines ---- */
static struct { uint64_t queue, exit_context; uint32_t tail; unsigned exits, logs; bool pop, exit_logged, replaced_logged;
                /* the camera's unlink (TFP_OPS_DETACH): how often, its arguments, the parent cell it clears */
                unsigned detaches; uint64_t detach_world, detach_unit, camera_parent; bool unlinked_logged; } held;
static void poke_bytes(uint64_t at, const void *bytes, size_t size) {
  for (size_t i = 0; i < size; i++) poke(at + i, ((const uint8_t *)bytes)[i]);
}
static void held_push(unsigned above) { /* the ring's tail: `above` records above where the lease began (0: the lease's row is free again) */
  const uint32_t tail = (held.tail + above) % 32;
  poke_bytes(held.queue + 4, &tail, 4);
}
static bool held_call(void *user, TfpOpsNative which, uint64_t address, const uint64_t args[4], uint64_t *result, TfpOpsText *raised) {
  (void)user; (void)address; (void)raised;
  if (which == TFP_OPS_EXIT) {
    held.exits++, held.exit_context = args[0];
    if (held.pop) held_push(0);
  }
  if (which == TFP_OPS_DETACH) { /* the game's unlink: the camera unit has no parent after it */
    static const uint8_t none[8] = {0};
    held.detaches++, held.detach_world = args[0], held.detach_unit = args[1];
    if (held.camera_parent) poke_bytes(held.camera_parent, none, 8);
  }
  *result = 1;
  return true;
}
static void held_log(void *user, const char *text) {
  (void)user;
  held.logs++;
  if (strstr(text, "Hold: owned native camera exit acknowledged")) held.exit_logged = true;
  if (strstr(text, "Hold: lease ended without a native exit")) held.replaced_logged = true;
  if (strstr(text, "Camera: unlinked from the first-person rig's eye")) held.unlinked_logged = true;
}

/* A live pose resolves the same units after the registry grows. Preparation
 * still requires a stable registry across the handoff to the native helper. */
static const char *pose_registry_growth_test(void) {
  static TfpOpsHost quiet;
  quiet = host;
  quiet.log = NULL;
  quiet.call = held_call;
  quiet.foreign_camera = NULL;
  quiet.camera_before_entry = NULL;
  quiet.placement_resolver = NULL;
  quiet.presentation_transition = NULL;
  run = NULL;
  for (unsigned i = 0; i < sizeof ops_runs / sizeof *ops_runs; i++)
    if (!strcmp(ops_runs[i].name, "pose_status")) { run = &ops_runs[i]; break; }
  if (!run) return "pose status fixture is missing";
  state.region.state = 0x1000, state.region.kind = 0x1000000, state.region.protect = 0x20;
  state.region.allocation = 1, state.region.answered = true;
  first_image();
  port_count = armed_count = 0;
  fake_init(&fakes[0], 'P');
  tfp_ops_init(&backend, &quiet, NULL, NULL);
  TfpOpsSnapshot normal;
  TfpOpsToken token;
  TfpOpsText why;
  if (tfp_ops_snapshot(&backend, &normal, &why) != TFP_OPS_TRUE || normal.camera_kind != 4 ||
      tfp_ops_prepare_pose(&backend, &normal, &token, &why) != TFP_OPS_TRUE)
    return "fixture must prepare a pose in the normal view";

  const TfpOpsContext *initial = &token.context;
  const uint64_t units_slot = initial->registry + 0x88, generations_slot = initial->registry + 0xa0;
  const uint64_t units = UINT64_C(0x300000000000), generations = UINT64_C(0x300000100000);
  uint32_t capacity;
  if (!host_read(NULL, initial->registry + 0x98, &capacity, sizeof capacity))
    return "fixture must have a registry capacity";
  for (unsigned i = 0; i < MEMORY_SLOTS; i++) {
    if (memory[i].used != 1) continue;
    const uint64_t unit_offset = memory[i].at - initial->units;
    const uint64_t generation_offset = memory[i].at - initial->generations;
    if (unit_offset < (uint64_t)capacity * 8) poke(units + unit_offset, memory[i].value);
    if (generation_offset < capacity) poke(generations + generation_offset, memory[i].value);
  }
  poke_bytes(units_slot, &units, 8);

  TfpOpsLease lease;
  if (tfp_ops_enter_pose(&backend, &normal, &token, 0, 0, &lease, &why) != TFP_OPS_FALSE || token.used ||
      strcmp(why.text, "Prepared viewmodel or executable changed before entry"))
    return "a prepared token must stop before arming on different registry storage";

  FakeHandle handle = {.handle = {.owner = &fakes[0].api}};
  lease = (TfpOpsLease){.origin = normal, .has_alignment = true,
    .request = normal.context + 0x200 + (uint64_t)normal.tail * 0xe8,
    .alignment = {.context = *initial, .helper = &fakes[0].api, .kind = TFP_OPS_KIND_POSE, .handle = &handle.handle}};
  backend.alignment_lease = &lease;
  const uint32_t record[5] = {6, normal.avatar, normal.weapon, normal.body, 0};
  poke_bytes(lease.request, record, sizeof record);
  held.queue = normal.context + 0x1f8, held.tail = normal.tail;
  held_push(1);

  TfpOpsHelperStats stats;
  if (tfp_ops_pose_status(&backend, &lease, &stats, &why) != TFP_OPS_TRUE || !stats.armed ||
      lease.pose_owner_retired || lease.alignment.ended || lease.alignment.context.units != units) {
    if (why.present) fprintf(stderr, "pose status: %s\n", why.text);
    return "relocated unit table must preserve the live pose";
  }
  poke_bytes(generations_slot, &generations, 8);
  const TfpOpsPlacement placement = {.present = TFP_OPS_X | TFP_OPS_Y | TFP_OPS_Z, .x = .12, .y = .25, .z = -.08};
  const TfpOpsMotion motion = {.dx = .025};
  if (tfp_ops_set_pose_placement(&backend, &lease, &placement, &why) != TFP_OPS_TRUE ||
      tfp_ops_set_pose_motion(&backend, &lease, &motion, &why) != TFP_OPS_TRUE ||
      lease.alignment.context.generations != generations)
    return "relocated generations must allow placement and motion for the same pose";
  const uint64_t replacement = initial->weapon_object + 0x100000;
  poke_bytes(units + 8 * initial->weapon_index, &replacement, 8);
  if (tfp_ops_set_pose_motion(&backend, &lease, &motion, &why) != TFP_OPS_FALSE ||
      tfp_ops_pose_status(&backend, &lease, &stats, &why) != TFP_OPS_NIL || !lease.pose_owner_retired ||
      !lease.alignment.ended || !handle.handle.disarmed)
    return "replacement weapon object must refuse updates and retire the pose";
  return NULL;
}

int main(int argc, char **argv) {
  const char *commit = argc > 1 ? argv[1] : "1d0d453";
  if (strcmp(BACKEND_OPS_VECTOR_COMMIT, commit) || strlen(BACKEND_OPS_VECTOR_SHA256) != 64) {
    fprintf(stderr, "backend ops vectors were cut from retail %s, expected %s\n", BACKEND_OPS_VECTOR_COMMIT, commit);
    return 2;
  }
  unsigned run_count = sizeof ops_runs / sizeof *ops_runs, steps = 0, calls = 0, failures = 0, skipped = 0, natives = 0, writes = 0;
  memo_vectors = getenv("TFP_OPS_MEMO") && !strcmp(getenv("TFP_OPS_MEMO"), "1");
  memory = malloc(sizeof *memory * MEMORY_SLOTS);
  moved_fields = tfp_fields_game();
  moved_fields.records = MOVED_RECORDS, moved_fields.moved = TFP_FIELD_RECORDS;
  unsigned moved_runs = 0;
  for (unsigned pass = 0; pass < 2; pass++) {
  moved_pass = pass == 1;
  host.fields = moved_pass ? &moved_fields : NULL;
  for (unsigned n = 0; n < run_count; n++) {
    run = ops_runs + n;
#ifndef OPS_OPEN_CONSTANTS
    if (uses_presentation(run)) {
      skipped++;
      continue;
    }
#endif
    memset(&state, 0, sizeof state);
    state.region.state = 0x1000, state.region.kind = 0x1000000, state.region.protect = 0x20, state.region.allocation = 1;
    state.region.answered = true;
    port_count = 0;
    armed_count = 0;
    live = false;
    host.foreign_camera = NULL, host.camera_before_entry = NULL, host.placement_resolver = NULL, host.presentation_transition = NULL;
    host.load_pose = load_pose, host.load_alignment = load_alignment;
    first_image();
    for (unsigned i = 0; i < run->step_count; i++) {
      const OpsStep *s = run->steps + i;
      trace_used = 0;
      emit("%s", "");
      trace[0] = 0;
      step(s);
      steps++;
      if (strcmp(s->op, "new") && strcmp(s->op, "patch") && strcmp(s->op, "ans") && strcmp(s->op, "hook") && strcmp(s->op, "set") &&
          strcmp(s->op, "trap") && strcmp(s->op, "invalidate") && strcmp(s->op, "load"))
        calls++;
      for (const char *p = trace; (p = strstr(p, "\ncall ")); p++) natives++;
      if (!strncmp(trace, "call ", 5)) natives++;
      for (const char *p = trace; (p = strstr(p, "write ")); p++) writes += p == trace || p[-1] == '\n';
      if (strcmp(trace, s->expected)) {
        if (failures++ < 6)
          fprintf(stderr, "run %s%s, step %u (%s): the C differs from retail\n--- C\n%s\n--- retail\n%s\n", run->name, moved_pass ? " (records moved)" : "", i, s->op, trace, s->expected);
        break;
      }
    }
    memo_tally();
    for (unsigned i = 0; i < arena_count; i++) free(arena[i]);
    arena_count = 0;
    moved_runs += moved_pass;
  }
  if (!pass) steps = calls = natives = writes = 0, skipped = 0; /* counted once: the second pass repeats them */
  }
  moved_pass = false;
  host.fields = NULL;
#ifndef OPS_OPEN_CONSTANTS
  { /* the open constants: the production object must refuse, touching nothing */
    TfpOpsText why;
    TfpOpsSnapshot none;
    memset(&none, 0, sizeof none);
    memset(&why, 0, sizeof why);
    run = ops_runs;
    trace_used = 0;
    trace[0] = 0;
    fake_init(fakes, 'P');
    tfp_ops_init(&backend, &host, NULL, NULL);
    if (tfp_ops_invoke_presentation(&backend, &none, true, &why) != TFP_OPS_RAISED || strcmp(why.text, "FP presentation is not established on build 25480438 (function, code pins and mode byte are open)") ||
        trace_used) {
      fprintf(stderr, "the presentation switch must refuse while its constants are open: \"%s\"\n", why.text);
      failures++;
    }
  }
#endif
  { /* a write the host cannot make (retail stores through a raw pointer and has no such answer): raised, nothing counted */
    static TfpOpsHost dry;
    TfpOpsText why;
    TfpOpsSnapshot view;
    uint8_t active[6] = {0, 0, 0, 0, 1, 0};
    memset(&why, 0, sizeof why);
    memset(&view, 0, sizeof view);
    memset(memory, 0, sizeof *memory * MEMORY_SLOTS);
    dry = host;
    dry.write = NULL;
    view.safe = view.controller_active = view.request_local = true;
    view.camera_kind = 6, view.controller = 0x500000000, view.record = 0x300000200;
    memcpy(view.controller_bytes, active, 6);
    for (int i = 0; i < 6; i++) poke(view.controller + (unsigned)i, active[i]);
    tfp_ops_init(&backend, &dry, NULL, NULL);
    if (tfp_ops_keep_aim_view(&backend, &view, &why) != TFP_OPS_RAISED || strcmp(why.text, "Memory write unavailable") || backend.aim_view_keeps) {
      fprintf(stderr, "a refused write must be raised: \"%s\"\n", why.text);
      failures++;
    }
  }
  unsigned hold_worlds = 0;
  { /* the action hold's view (not in retail): on every run's first image that has a safe player with a firearm */
    static TfpOpsHost quiet;
    quiet = host;
    quiet.log = NULL, quiet.foreign_camera = NULL, quiet.camera_before_entry = NULL, quiet.placement_resolver = NULL, quiet.presentation_transition = NULL;
    for (unsigned n = 0; n < run_count && !failures; n++) {
      TfpOpsSnapshot full, again;
      TfpOpsHold hold;
      TfpOpsText why;
      uint64_t wield = 0, rows = 0;
      uint32_t index = 0;
      const char *wrong = NULL;
      run = ops_runs + n;
      memset(&state, 0, sizeof state);
      armed_count = 0;
      first_image();
      tfp_ops_init(&backend, &quiet, NULL, NULL);
      if (tfp_ops_snapshot(&backend, &full, &why) != TFP_OPS_TRUE || !full.safe) continue;
      uint64_t physics = full.avatar_owner + 0x547844 + (uint64_t)full.avatar_index * 0x78;
      if (tfp_ops_hold_snapshot(&backend, &hold, &why) != TFP_OPS_NIL) wrong = "an unreadable ragdoll byte must be no answer";
      poke(physics, 0x01);
      if (!wrong && (tfp_ops_hold_snapshot(&backend, &hold, &why) != TFP_OPS_TRUE || !tfp_ops_same_player(&hold.player, &full) || hold.player.full ||
                     !hold.player.safe || hold.ragdoll || hold.foreign_camera || hold.wielded != full.weapon ||
                     hold.player.record != full.record || hold.player.camera_kind != full.camera_kind))
        wrong = "a safe player with its firearm";
      poke(full.controller, 2); /* an action */
      if (!wrong && (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || again.safe)) wrong = "the full snapshot must be unsafe in an action";
      if (!wrong && (tfp_ops_hold_snapshot(&backend, &hold, &why) != TFP_OPS_TRUE || hold.player.safe || hold.wielded != full.weapon ||
                     !tfp_ops_same_player(&hold.player, &full)))
        wrong = "an action: the same player, unsafe, the firearm still wielded";
      if (!wrong && (!tfp_ops_ptr(&backend, full.base + 53634080ULL, &wield, &why) || !tfp_ops_map(&backend, wield + 0x30, full.avatar, 4096, true, &index, &why) ||
                     !tfp_ops_ptr(&backend, wield + 0x60, &rows, &why)))
        wrong = "the wield row of the test image";
      if (!wrong) {
        for (int i = 0; i < 4; i++) poke(rows + (uint64_t)index * 0x1d0 + (unsigned)i, 0); /* empty hands */
        if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_NIL) wrong = "the full snapshot must fail with empty hands";
        else if (tfp_ops_hold_snapshot(&backend, &hold, &why) != TFP_OPS_TRUE || hold.wielded || hold.player.safe ||
                 !tfp_ops_same_player(&hold.player, &full))
          wrong = "empty hands: still the player, nothing wielded";
      }
      poke(physics, 0x11);
      if (!wrong && (tfp_ops_hold_snapshot(&backend, &hold, &why) != TFP_OPS_TRUE || !hold.ragdoll)) wrong = "the ragdoll bit";
      if (wrong) {
        fprintf(stderr, "hold view, run %s: %s (\"%s\")\n", run->name, wrong, why.present ? why.text : "");
        failures++;
      }
      hold_worlds++;
    }
    if (!hold_worlds && !failures) {
      fprintf(stderr, "hold view: no run starts with a safe full snapshot\n");
      failures++;
    }
  }
  unsigned held_releases = 0;
  { /* the release of a held lease (not in retail): the lease's own record is still the top request, kind 6, for the
     * lease's avatar, but the game put another weapon into it. Off: retail's answer. On: the game's own exit. */
    static TfpOpsHost popping;
    popping = host;
    popping.log = held_log, popping.call = held_call;
    popping.foreign_camera = NULL, popping.camera_before_entry = NULL, popping.placement_resolver = NULL, popping.presentation_transition = NULL;
    for (unsigned n = 0; n < run_count && !failures; n++) {
      TfpOpsSnapshot full, native_view;
      static TfpOpsLease lease;
      TfpOpsText why;
      const char *wrong = NULL;
      run = ops_runs + n;
      memset(&state, 0, sizeof state);
      state.region.state = 0x1000, state.region.kind = 0x1000000, state.region.protect = 0x20, state.region.allocation = 1;
      state.region.answered = true;
      armed_count = 0;
      first_image();
      tfp_ops_init(&backend, &popping, NULL, NULL);
      if (tfp_ops_snapshot(&backend, &full, &why) != TFP_OPS_TRUE || !full.safe || full.camera_kind != 4) continue;
      /* the lease as enter makes it, and the game's native request in its row */
      memset(&lease, 0, sizeof lease);
      lease.origin = full;
      lease.request = full.context + 0x200 + (uint64_t)full.tail * 0xe8;
      lease.pose_blend_entry = lease.entry_aim_changed = lease.entry_controller_changed = -1;
      lease.body_event_aim_changed = lease.body_event_controller_changed = -1;
      held.queue = full.context + 0x1f8, held.tail = full.tail;
      const uint32_t header[5] = {6, full.avatar, full.weapon, full.body, 0};
      poke_bytes(lease.request, header, sizeof header);
      held_push(1);
      if (tfp_ops_snapshot(&backend, &native_view, &why) != TFP_OPS_TRUE || native_view.camera_kind != 6 || native_view.record != lease.request)
        wrong = "the test's native view";
      const uint32_t other = full.weapon + 1;
      poke_bytes(lease.request + 8, &other, 4); /* the game renamed the request's weapon during the held action */
      /* off: retail's branch, no exit */
      held.exits = held.logs = 0, held.pop = true;
      if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera request was replaced") || !lease.done ||
                     held.exits || held.logs))
        wrong = "off: retail's answer, no exit, no line";
      /* on, the exit does not take: not done, asked again on the next poll */
      lease.done = false;
      tfp_ops_set_hold(&backend, true);
      held.pop = false;
      if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_FALSE || lease.done || held.exits != 1 || held.exit_context != full.context))
        wrong = "on: the game's exit is called and an exit that did not take is not done";
      /* on, the exit takes */
      held.pop = true;
      if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera exited") || !lease.done || held.exits != 2 ||
                     !held.exit_logged))
        wrong = "on: the game's exit ends the request and the lease is done";
      /* on, full aim owns the request: the player's, as retail leaves it */
      lease.done = false, held.exits = 0;
      held_push(1);
      poke(full.controller + 4, 1);
      if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Player aiming took ownership") || !lease.done || held.exits))
        wrong = "on: a request the player's aim took is left alone";
      poke(full.controller + 4, 0);
      /* on, the record really is another one: done without an exit, and the line that says so */
      lease.done = false, held.exits = held.logs = 0, held.replaced_logged = false;
      const uint32_t another[5] = {6, full.avatar, full.weapon, full.body, 0};
      poke_bytes(full.context + 0x200 + (uint64_t)((full.tail + 1) % 32) * 0xe8, another, sizeof another);
      held_push(2);
      if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera request was replaced") || !lease.done ||
                     held.exits || !held.replaced_logged))
        wrong = "on: a replaced record ends the lease without an exit and says so";
      /* The hold ended with the lease's own request still on top (kind 6, the lease's weapon in it) while an
       * action flag is set and the wield row no longer holds the lease's weapon: neither the full snapshot nor
       * the retiring one can be had. Off: retail waits four polls before the game's exit. On: the exit at once. */
      {
        uint64_t wield = 0, rows = 0;
        uint32_t index = 0;
        const uint32_t ours[5] = {6, full.avatar, full.weapon, full.body, 0};
        poke_bytes(lease.request, ours, sizeof ours);
        held_push(1);
        poke(full.controller, 2);
        if (!wrong && (!tfp_ops_ptr(&backend, full.base + 53634080ULL, &wield, &why) || !tfp_ops_map(&backend, wield + 0x30, full.avatar, 4096, true, &index, &why) ||
                       !tfp_ops_ptr(&backend, wield + 0x60, &rows, &why)))
          wrong = "the wield row of the test image";
        if (!wrong) for (int i = 0; i < 4; i++) poke(rows + (uint64_t)index * 0x1d0 + (unsigned)i, 0);
        tfp_ops_set_hold(&backend, false);
        lease.done = false, lease.orphan_polls = 0, held.exits = held.logs = 0, held.pop = true, held.exit_logged = false;
        for (int poll = 0; poll < 3 && !wrong; poll++)
          if (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_FALSE || strncmp(why.text, "Waiting for owned native request to retire", 42) || held.exits)
            wrong = "off: retail waits three polls with no exit";
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || !lease.done || held.exits != 1 || held.logs != 1 || held.exit_logged))
          wrong = "off: retail's exit on the fourth poll, with retail's line";
        tfp_ops_set_hold(&backend, true);
        held_push(1);
        lease.done = false, lease.orphan_polls = 0, held.exits = held.logs = 0;
        poke(full.controller, 64); /* a stim: the game does not take the exit yet */
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_FALSE || lease.done || held.exits))
          wrong = "on: an action that does not allow the exit is waited for";
        poke(full.controller, 2);
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera exited") || !lease.done || held.exits != 1 ||
                       !held.exit_logged))
          wrong = "on: the game's exit on the first poll";
        poke(full.controller, 0);
      }
      /* The first hellpod drop (2026-12-07): the avatar appears with the normal camera for one frame, the native view
       * is entered, and the next frame the hellpod's camera request (kind 10) is on top. The lease ends without the
       * game's exit, and the exit's unlink of the camera from the first-person rig's eye (node 50) never happens: the
       * camera stays the rig's child through the drop, and the landing's native entry seeds its look from it. With the
       * orphan unlink on, the release does the exit's unlink itself, only while no native first-person request is on
       * top and only for a camera that is the lease's rig's eye's child. */
      if (!wrong) {
        static const uint8_t zero8[8] = {0};
        uint64_t registry = 0, units = 0, rig = 0;
        const uint32_t rig_index = full.viewmodel % 0x400000;
        if (!tfp_ops_ptr(&backend, state.exe + FP_REGISTRY, &registry, &why) || !tfp_ops_ptr(&backend, registry + 0x88, &units, &why) ||
            !tfp_ops_ptr(&backend, units + (uint64_t)rig_index * 8, &rig, &why))
          wrong = "the test image has no first-person rig in the registry";
        /* the camera unit's object (camera+0x18 is its scene graph, object+0x60), its parent and its link */
        const uint64_t object = UINT64_C(0x6f0000001000), graph = object + 0x60, links = object + 0x800;
        const uint64_t root = UINT64_C(0x6f0000010000), api = UINT64_C(0x6f0000020000), unlink = UINT64_C(0x6f0000030000);
        const uint64_t world = UINT64_C(0x6f0000040000), elsewhere = UINT64_C(0x6f0000050000);
        const uint32_t camera_unit = 0x1234, eye_link = (50u << 16) | 2u, root_link = (7u << 16) | 2u;
        const uint32_t pod[5] = {10, 0, 0, 0, 0};
        poke_bytes(full.camera + 0x18, &graph, 8);
        poke_bytes(object + 0x98, &links, 8);
        poke_bytes(state.game + FP_API_ROOT, &root, 8);
        poke_bytes(root + 8, &api, 8);
        poke_bytes(api + 0xf0, &unlink, 8);
        poke_bytes(full.context + 0x180, &world, 8);
        poke_bytes(full.context + 8, &camera_unit, 4);
        held.camera_parent = object + 0x1d0;
        const uint32_t ours[5] = {6, full.avatar, full.weapon, full.body, 0};
        poke_bytes(lease.request, ours, sizeof ours);
        poke_bytes(full.context + 0x200 + (uint64_t)((full.tail + 1) % 32) * 0xe8, pod, sizeof pod);
        held_push(2);
        tfp_ops_set_hold(&backend, true);
        /* off (tfp_ops_init's): as before, the camera is left where it is */
        poke_bytes(object + 0x1d0, &rig, 8), poke_bytes(links, &eye_link, 4);
        lease.done = false, held.exits = held.detaches = 0, held.unlinked_logged = false;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera request was replaced") ||
                       !lease.done || held.exits || held.detaches))
          wrong = "unlink off: a replaced record ends the lease and leaves the camera";
        /* on: the exit's unlink, with the context's world and camera unit, and the line that says so */
        tfp_ops_set_orphan_unlink(&backend, true);
        lease.done = false, held.detaches = 0, held.unlinked_logged = false;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera request was replaced") ||
                       !lease.done || held.exits || held.detaches != 1 || held.detach_world != world || held.detach_unit != camera_unit ||
                       !held.unlinked_logged))
          wrong = "unlink on: the hellpod's request replaced the lease's: the camera is unlinked from the rig's eye";
        /* on, the action hold off: the same */
        tfp_ops_set_hold(&backend, false);
        poke_bytes(object + 0x1d0, &rig, 8);
        lease.done = false, held.detaches = 0;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || !lease.done || held.detaches != 1))
          wrong = "unlink on, hold off: the camera is unlinked from the rig's eye";
        tfp_ops_set_hold(&backend, true);
        /* on, an unlink the game did not take: the lease still ends (the answer never changes) and the line says so */
        poke_bytes(object + 0x1d0, &rig, 8);
        held.camera_parent = 0, held.unlinked_logged = false;
        lease.done = false, held.detaches = 0;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || strcmp(why.text, "Native camera request was replaced") ||
                       !lease.done || held.detaches != 1 || held.unlinked_logged || backend.orphan_unlinks != 2))
          wrong = "unlink on: an unlink that did not take is not counted and the lease still ends";
        held.camera_parent = object + 0x1d0;
        /* on, the camera has no parent (the game's exit ran): nothing to do */
        poke_bytes(object + 0x1d0, zero8, 8);
        lease.done = false, held.detaches = 0;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || !lease.done || held.detaches))
          wrong = "unlink on: a camera with no parent is left alone";
        /* on, the camera is another unit's child (a camera that links it on purpose): left alone */
        poke_bytes(object + 0x1d0, &elsewhere, 8);
        lease.done = false, held.detaches = 0;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || !lease.done || held.detaches))
          wrong = "unlink on: a camera on another unit is left alone";
        /* on, the rig's child on another node than the eye: left alone */
        poke_bytes(object + 0x1d0, &rig, 8), poke_bytes(links, &root_link, 4);
        lease.done = false, held.detaches = 0;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || !lease.done || held.detaches))
          wrong = "unlink on: the rig's child on another node is left alone";
        /* on, a native first-person request of the same avatar is on top (the player's aim took the view): its link */
        poke_bytes(links, &eye_link, 4);
        const uint32_t another[5] = {6, full.avatar, full.weapon, full.body, 0};
        poke_bytes(full.context + 0x200 + (uint64_t)((full.tail + 1) % 32) * 0xe8, another, sizeof another);
        lease.done = false, held.detaches = 0;
        if (!wrong && (tfp_ops_release(&backend, &lease, &why) != TFP_OPS_TRUE || !lease.done || held.detaches))
          wrong = "unlink on: a native first-person request on top keeps the camera on the rig";
        tfp_ops_set_orphan_unlink(&backend, false);
        held.camera_parent = 0;
      }
      if (wrong) {
        fprintf(stderr, "held release, run %s: %s (\"%s\")\n", run->name, wrong, why.present ? why.text : "");
        failures++;
      }
      held_releases++;
    }
    if (!held_releases && !failures) {
      fprintf(stderr, "held release: no run starts with a safe full snapshot of the normal camera\n");
      failures++;
    }
  }
  unsigned memo_worlds = 0;
  { /* round 32: the shadow memo (backend_ops.h TfpOpsPerf) counts and compares, and never changes an answer */
    static TfpOpsHost quiet;
    static TfpOps fresh_backend;
    quiet = host;
    quiet.log = NULL, quiet.camera_before_entry = NULL, quiet.placement_resolver = NULL, quiet.presentation_transition = NULL;
    for (unsigned n = 0; n < run_count && !failures; n++) {
      TfpOpsSnapshot full, again, alone;
      TfpOpsText why, why_alone;
      const char *wrong = NULL;
      run = ops_runs + n;
      memset(&state, 0, sizeof state);
      armed_count = 0;
      first_image();
      tfp_ops_init(&backend, &quiet, NULL, NULL);
      if (tfp_ops_snapshot(&backend, &full, &why) != TFP_OPS_TRUE || !full.safe) continue;
      const TfpOpsPerf *p = &backend.perf;
      /* outside a frame: never a hit */
      if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || p->memo_calls[TFP_OPS_TAKE_FULL] != 2 || p->memo_hits[TFP_OPS_TAKE_FULL] ||
          p->takes[TFP_OPS_TAKE_FULL] != 2 || !p->reads)
        wrong = "outside a frame: two calls, two takes, no hit";
      /* in a frame, unchanged memory: a hit per repeated mode, no mismatch, the backend's state untouched by the hit's take */
      tfp_ops_begin_frame(&backend);
      for (int mode = 0; mode < TFP_OPS_TAKES && !wrong; mode++) {
        TfpOpsResult (*take)(TfpOps *, TfpOpsSnapshot *, TfpOpsText *) =
            mode == TFP_OPS_TAKE_FULL ? tfp_ops_snapshot : mode == TFP_OPS_TAKE_PLAYER ? tfp_ops_player_snapshot : tfp_ops_pin_player_snapshot;
        const uint64_t hits = p->memo_hits[mode];
        TfpOpsResult first = take(&backend, &full, &why), second = take(&backend, &again, &why);
        if (first != second || (first == TFP_OPS_TRUE && memcmp(&full, &again, sizeof full)) || p->memo_hits[mode] != hits + 1 ||
            p->memo_mismatches[mode] || p->memo_moved)
          wrong = "in a frame: the second call of a mode is a hit with the same answer, no mismatch, nothing moved";
        /* the same answer as a backend that never kept anything */
        tfp_ops_init(&fresh_backend, &quiet, NULL, NULL);
        tfp_ops_begin_frame(&fresh_backend);
        if (!wrong && (take(&fresh_backend, &alone, &why_alone) != second ||
                       (second == TFP_OPS_TRUE ? memcmp(&alone, &again, sizeof alone) : strcmp(why.text, why_alone.text))))
          wrong = "the answer differs from a backend without the memo";
      }
      /* the game's memory changes in the frame without an invalidate: the hit is a mismatch, its first field kept */
      if (!wrong) {
        poke(full.controller, 2); /* an action */
        if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || again.safe || p->memo_mismatches[TFP_OPS_TAKE_FULL] != 1 || !p->first.has ||
            p->first.mode != TFP_OPS_TAKE_FULL || strcmp(p->first.field, "controller_bytes") ||
            p->first.offset != offsetof(TfpOpsSnapshot, controller_bytes))
          wrong = "a change without an invalidate: one mismatch, at controller_bytes";
        poke(full.controller, 0);
      }
      /* an invalidate (any native call or write) moves the epoch: the next call is not a hit */
      if (!wrong) {
        const uint64_t hits = p->memo_hits[TFP_OPS_TAKE_FULL];
        tfp_ops_invalidate_frame_checks(&backend);
        if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || p->memo_hits[TFP_OPS_TAKE_FULL] != hits ||
            p->memo_mismatches[TFP_OPS_TAKE_FULL] != 1)
          wrong = "after an invalidate: no hit";
      }
      /* a failure is compared by its text; the next frame starts with nothing stored */
      tfp_ops_end_frame(&backend);
      tfp_ops_begin_frame(&backend);
      if (!wrong) {
        const uint64_t hits = p->memo_hits[TFP_OPS_TAKE_FULL];
        if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || p->memo_hits[TFP_OPS_TAKE_FULL] != hits) wrong = "a new frame: no hit";
      }
      if (!wrong && (strcmp(tfp_ops_snapshot_field(offsetof(TfpOpsSnapshot, action) + offsetof(TfpOpsAction, states) + 3), "action.states") ||
                     strcmp(tfp_ops_snapshot_field(offsetof(TfpOpsSnapshot, camera_kind)), "camera_kind")))
        wrong = "the field names";
      if (wrong) {
        fprintf(stderr, "shadow memo, run %s: %s (\"%s\")\n", run->name, wrong, why.present ? why.text : "");
        failures++;
      }
      memo_worlds++;
    }
    if (!memo_worlds && !failures) {
      fprintf(stderr, "shadow memo: no run starts with a safe full snapshot\n");
      failures++;
    }
  }
  unsigned live_worlds = 0, live_nil_worlds = 0, live_moved_worlds = 0;
  { /* round 35: the memo live (tfp_ops_set_memo): served hits answer as a fresh take would, a check catches a stale answer */
    static TfpOpsHost quiet;
    static TfpOps fresh_backend;
    quiet = host;
    quiet.log = NULL, quiet.camera_before_entry = NULL, quiet.placement_resolver = NULL, quiet.presentation_transition = NULL;
    for (unsigned n = 0; n < run_count && !failures; n++) {
      TfpOpsSnapshot full, again, alone, stored;
      TfpOpsText why, why_alone;
      const char *wrong = NULL;
      run = ops_runs + n;
      memset(&state, 0, sizeof state);
      armed_count = 0;
      first_image();
      tfp_ops_init(&backend, &quiet, NULL, NULL);
      tfp_ops_set_memo(&backend, true);
      const TfpOpsPerf *p = &backend.perf;
      if (!p->memo_on || !p->memo_live) wrong = "set_memo(true): on and live";
      if (tfp_ops_snapshot(&backend, &full, &why) != TFP_OPS_TRUE || !full.safe) continue;
      /* outside a frame: never served */
      if (!wrong && (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || p->memo_hits[TFP_OPS_TAKE_FULL] || p->memo_served[TFP_OPS_TAKE_FULL] ||
                     p->takes[TFP_OPS_TAKE_FULL] != 2))
        wrong = "outside a frame: two takes, nothing served";
      /* in a frame: the first call takes and stores, the first hit is checked, the next ones are served */
      tfp_ops_begin_frame(&backend);
      tfp_ops_init(&fresh_backend, &quiet, NULL, NULL);
      tfp_ops_begin_frame(&fresh_backend);
      if (!wrong && (tfp_ops_snapshot(&backend, &stored, &why) != TFP_OPS_TRUE || !p->memo[TFP_OPS_TAKE_FULL].reads ||
                     tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || memcmp(&stored, &again, sizeof again) ||
                     p->memo_checked[TFP_OPS_TAKE_FULL] != 1 || p->memo_served[TFP_OPS_TAKE_FULL] || p->takes[TFP_OPS_TAKE_FULL] != 4))
        wrong = "in a frame: a take, then a checked hit with the same answer";
      const uint64_t reads = p->reads, per_take = p->memo[TFP_OPS_TAKE_FULL].reads;
      for (int i = 0; i < 7 && !wrong; i++) {
        memset(&again, 0x5a, sizeof again);
        if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || memcmp(&stored, &again, sizeof again) || why.present ||
            tfp_ops_snapshot(&fresh_backend, &alone, &why_alone) != TFP_OPS_TRUE || memcmp(&alone, &again, sizeof alone))
          wrong = "a served hit answers what a fresh take (and a backend without the memo) answers";
      }
      if (!wrong && (p->memo_served[TFP_OPS_TAKE_FULL] != 7 || p->reads != reads || p->takes[TFP_OPS_TAKE_FULL] != 4 ||
                     p->memo_saved_reads != 7 * per_take || p->memo_hits[TFP_OPS_TAKE_FULL] != 8 || p->memo_mismatches[TFP_OPS_TAKE_FULL] ||
                     p->memo_moved || p->off.has))
        wrong = "served hits: counted, no read made, the reads they saved counted";
      /* the other modes: a hit each, served the same way (their first live hit is a later one of the shared sample) */
      for (int mode = TFP_OPS_TAKE_PLAYER; mode < TFP_OPS_TAKES && !wrong; mode++) {
        TfpOpsResult (*take)(TfpOps *, TfpOpsSnapshot *, TfpOpsText *) = mode == TFP_OPS_TAKE_PLAYER ? tfp_ops_player_snapshot : tfp_ops_pin_player_snapshot;
        TfpOpsResult first = take(&backend, &full, &why), second = take(&backend, &again, &why), alone_r = take(&fresh_backend, &alone, &why_alone);
        if (first != second || second != alone_r || (first == TFP_OPS_TRUE && (memcmp(&full, &again, sizeof full) || memcmp(&alone, &again, sizeof alone))) ||
            (first != TFP_OPS_TRUE && strcmp(why.text, why_alone.text)) || p->memo_served[mode] != 1)
          wrong = "the player and pin modes: the hit served, the same answer";
      }
      /* the game's memory changes in the frame without an invalidate: served hits answer the stale snapshot until the next
       * check (the 17th live hit), which finds the mismatch and turns the memo off; from then on every answer is fresh */
      if (!wrong) {
        poke(stored.controller, 2); /* an action */
        unsigned stale = 0;
        while (p->memo_live && stale < 2 * TFP_OPS_MEMO_CHECK_EVERY) {
          const uint64_t checked = p->memo_checked[TFP_OPS_TAKE_FULL];
          if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE) { wrong = "the stale run answers"; break; }
          if (p->memo_checked[TFP_OPS_TAKE_FULL] == checked && memcmp(&stored, &again, sizeof again)) { wrong = "a served hit is the stored answer"; break; }
          stale++;
        }
        if (!wrong && (p->memo_live || !p->memo_on || !p->off.has || p->off.moved || p->off.mode != TFP_OPS_TAKE_FULL ||
                       strcmp(p->off.field, "controller_bytes") || p->off.offset != offsetof(TfpOpsSnapshot, controller_bytes) ||
                       p->memo_mismatches[TFP_OPS_TAKE_FULL] != 1 || p->memo_live_hits != TFP_OPS_MEMO_CHECK_EVERY + 1 || again.safe))
          wrong = "the check after the change: one mismatch at controller_bytes, the memo off, the fresh (unsafe) answer returned";
        const uint64_t served = p->memo_served[TFP_OPS_TAKE_FULL], takes = p->takes[TFP_OPS_TAKE_FULL];
        if (!wrong && (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || again.safe || p->memo_served[TFP_OPS_TAKE_FULL] != served ||
                       p->takes[TFP_OPS_TAKE_FULL] != takes + 1))
          wrong = "after the memo is off: fresh takes again";
        tfp_ops_set_memo(&backend, true);
        if (!wrong && p->memo_live) wrong = "turned off by a check: set_memo(true) does not make it live again on this backend";
        poke(stored.controller, 0);
      }
      if (wrong) {
        fprintf(stderr, "live memo, run %s: %s (\"%s\")\n", run->name, wrong, why.present ? why.text : "");
        failures++;
      }
      live_worlds++;
      /* a failure: a served NIL answers the fresh text and leaves the backend's why as the take did */
      if (!failures) {
        memset(&state, 0, sizeof state);
        first_image();
        tfp_ops_init(&backend, &quiet, NULL, NULL);
        tfp_ops_set_memo(&backend, true);
        tfp_ops_init(&fresh_backend, &quiet, NULL, NULL);
        poke(full.controller, -1); /* unmapped */
        tfp_ops_begin_frame(&backend);
        tfp_ops_begin_frame(&fresh_backend);
        TfpOpsResult r0 = tfp_ops_snapshot(&backend, &again, &why), r1 = tfp_ops_snapshot(&backend, &again, &why);
        memcpy(backend.why, "something else", 15);
        TfpOpsResult r2 = tfp_ops_snapshot(&backend, &again, &why), r3 = tfp_ops_snapshot(&fresh_backend, &alone, &why_alone);
        if (r0 == TFP_OPS_TRUE) continue; /* the controller is not read in this image */
        if (r0 != TFP_OPS_NIL || r1 != r0 || r2 != r0 || r3 != r0 || !why.present || strcmp(why.text, why_alone.text) ||
            strcmp(backend.why, fresh_backend.why) || p->memo_served[TFP_OPS_TAKE_FULL] != 1 || p->off.has) {
          fprintf(stderr, "live memo, run %s: a served failure answers the fresh text and why (\"%s\" / \"%s\")\n", run->name, why.text,
                  why_alone.text);
          failures++;
        }
        live_nil_worlds++;
      }
      /* round 40: a check whose fresh take moved the backend's own state turns the memo off even though the answer is the
       * same (backend_ops.c taken_body: `moved`). The game check cache is dropped between the stored take and the 17th live
       * hit, so the checked take reads the module again and sets it: a state a served hit would have skipped. */
      if (!failures) {
        const char *bad = NULL;
        memset(&state, 0, sizeof state);
        first_image();
        tfp_ops_init(&backend, &quiet, NULL, NULL);
        tfp_ops_set_memo(&backend, true);
        tfp_ops_begin_frame(&backend);
        if (tfp_ops_snapshot(&backend, &stored, &why) != TFP_OPS_TRUE || !stored.safe) continue;
        for (unsigned i = 0; i < TFP_OPS_MEMO_CHECK_EVERY && !bad; i++) /* the first hit checked, 15 served */
          if (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || memcmp(&stored, &again, sizeof again)) bad = "the hits before the moved check";
        if (!bad && (p->memo_checked[TFP_OPS_TAKE_FULL] != 1 || p->memo_served[TFP_OPS_TAKE_FULL] != TFP_OPS_MEMO_CHECK_EVERY - 1 || !p->memo_live))
          bad = "one checked, 15 served, still live";
        for (int s = 0; s < 3; s++) backend.frame_game_checks[s].has = false;
        const uint64_t takes = p->takes[TFP_OPS_TAKE_FULL];
        if (!bad && (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || memcmp(&stored, &again, sizeof again) ||
                     p->memo_checked[TFP_OPS_TAKE_FULL] != 2 || p->takes[TFP_OPS_TAKE_FULL] != takes + 1 || !p->memo_moved ||
                     p->memo_mismatches[TFP_OPS_TAKE_FULL]))
          bad = "the 17th hit is checked: a fresh take, the same answer, the state moved, no mismatch";
        if (!bad && (p->memo_live || !p->off.has || !p->off.moved || p->off.mode != TFP_OPS_TAKE_FULL || strcmp(p->off.field, "state") ||
                     p->off.offset != 0))
          bad = "a moved check turns the memo off, naming the state";
        const uint64_t served = p->memo_served[TFP_OPS_TAKE_FULL];
        if (!bad && (tfp_ops_snapshot(&backend, &again, &why) != TFP_OPS_TRUE || p->memo_served[TFP_OPS_TAKE_FULL] != served ||
                     p->takes[TFP_OPS_TAKE_FULL] != takes + 2))
          bad = "after a moved check: fresh takes again";
        if (bad) {
          fprintf(stderr, "live memo, run %s: %s\n", run->name, bad);
          failures++;
        }
        live_moved_worlds++;
      }
    }
    if (!live_worlds && !failures) {
      fprintf(stderr, "live memo: no run starts with a safe full snapshot\n");
      failures++;
    }
  }
  if (!failures) {
    const char *wrong = pose_registry_growth_test();
    if (wrong) {
      fprintf(stderr, "pose registry growth: %s\n", wrong);
      failures++;
    } else puts("Backend operations, live pose registry growth: prepared entry refuses relocation, the live pose keeps the same objects");
  }
  if (failures) {
    fprintf(stderr, "%u runs differ from retail\n", failures);
    return 1;
  }
#ifdef OPS_OPEN_CONSTANTS
  const char *object = "test-only open constants", *presentation = "included";
#else
  const char *object = "production object", *presentation = "left out (it refuses: open constants)";
#endif
  printf("Backend operations (%s): %u runs, %u steps, %u method calls answered as retail's backend.lua (%s); %u engine calls and %u memory "
         "writes compared; %u runs with the presentation switch %s\n",
         object, run_count - skipped, steps, calls, BACKEND_OPS_VECTOR_COMMIT, natives, writes, skipped, presentation);
  printf("Backend operations, HellForge 0.5 (not in retail): the %u runs again with the entity records %lld bytes from the manager, "
         "the game's place denied: every answer retail's\n", moved_runs, (long long)MOVED_RECORDS);
  printf("Backend operations, hold view (not in retail): on %u first images: the player with a firearm, in an action, with empty hands, as a ragdoll\n",
         hold_worlds);
  printf("Backend operations, held release (not in retail): on %u first images: off as retail; on, the game's exit for the lease's own record "
         "whose weapon the game renamed, an exit that did not take, the player's aim, a replaced record, the exit at once when only the "
         "player's snapshot can be had; the camera unlinked from the rig's eye when another kind replaced the lease's request (the first "
         "hellpod drop), and left alone with no parent, on another unit or node, or under a native first-person request\n", held_releases);
  printf("Backend operations, shadow memo (round 32, logging only): on %u first images: hits only in a frame and the same epoch, the same answers "
         "as a backend without it, a change without an invalidate counted as a mismatch at its field\n", memo_worlds);
  printf("Backend operations, live memo (round 35; the game's default since round 40): on %u first images: served hits answer as a fresh take and a backend without "
         "it and read nothing; a change without an invalidate is answered stale until the next check, which turns the memo off at its field; "
         "on %u, a served failure answers the fresh text; on %u, a check whose take moved the backend's state turns it off (round 40)\n",
         live_worlds, live_nil_worlds, live_moved_worlds);
  if (memo_vectors)
    printf("Backend operations, every vector with the memo live (TFP_OPS_MEMO=1): every answer retail's; %llu hits served, %llu checked, "
           "%llu guarded reads saved; %u backends turned it off\n", (unsigned long long)memo_served_total, (unsigned long long)memo_checked_total,
           (unsigned long long)memo_saved_total, memo_off_backends);
  return 0;
}
