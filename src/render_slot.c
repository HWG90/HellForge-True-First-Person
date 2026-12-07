/* See render_slot.h. Build 25480438.
 *
 * Lifted from the retired First Person Controller's host (true-first-person-controller-body14-20261118
 * src/native_host.c; "host:N" is a line of it): the game draws a world by calling the engine's
 * application table, slot +0x28, which holds the world renderer, exe+0x318150. The primary draw of a
 * frame is the call at game+0xab7ac7; its return address is game+0xab7b00 (host:232, native_bindings.h
 * FPC_NATIVE_PRIMARY_RETURN). This mod's function goes into that slot while the arm drive is switched
 * on; it lets the arm drive write the first-person rig's joints just before the primary draw is forwarded
 * (src/arm_drive.c) and forwards every call unchanged, with the caller's own arguments.
 *
 * The contract (host:141-164 read_render_contract), all proven before the slot is written (and once at
 * start-up, for the log):
 *   - game.dll and helldivers2.exe are the images of build 25480438 (time stamp and size);
 *   - the primary draw's call bytes at game+0xab7ac7, and the renderer's first bytes at exe+0x318150 in
 *     executable memory: both as they were before any HellForge hook AND as they are now (a function
 *     another mod hooked is refused, as the retired host's plain read refused it);
 *   - *(game+0x3326308) is the engine's root, exe+0x27c8d80, and *(root+0x10) the application table,
 *     exe+0x27c9e60;
 *   - the slot, application+0x28, is 8 writable bytes of the exe's image and holds the renderer or this
 *     mod's own hook. Anything else is another mod's: refused, nothing written.
 * The slot is written with one compare-and-swap from the renderer to the hook, and put back with one
 * from the hook to the renderer: a value another mod put there afterwards is never overwritten
 * (host:123-134), the same rule as src/wire_win.c and src/wire_win_pose.c. No code byte is written.
 * On every primary draw, before the arm drive is called, the root, the application table and the slot
 * are read again and must be what the hook was put on (host:114-122 slot_owned).
 *
 * Threads (host:388-393): the world render is called on the game thread, the thread of HellForge's
 * game-thread tick; the retired host required exactly that (`same_thread`, and a tick at most 500 ms
 * old) before it let its controller call the engine's setters from here, and the accepted versions did.
 * The hook passes the same condition to the arm drive, which does nothing without it. A call on another
 * thread, a nested call, or a call that is not the primary draw's is only forwarded. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "render_slot.h"
#include "arm_drive.h"
#include "camera_math.h"
#include "profile.h"
#include "slot_platform.h"
#include "write_point.h"
#include "rig_hook.h"
#include "copy_watch.h"
#include "skin_patch.h"
#include "hook_cost.h"

#define B_GAME_PRIMARY_CALL   UINT32_C(0xab7ac7)  /* host:149 */
#define B_HEX_PRIMARY_CALL    "488b053ae886024c8bc583bb78c40a0002" /* host:143 */
#define B_GAME_PRIMARY_RETURN UINT32_C(0xab7b00)  /* host:232 */
#define B_EXE_RENDER          UINT32_C(0x318150)  /* host:150 */
#define B_HEX_RENDER          "48895c240848896c2410488974241848897c242041564883ec60" /* host:142 */
#define B_EXE_ROOT            UINT32_C(0x27c8d80) /* host:152 */
#define B_EXE_APPLICATION     UINT32_C(0x27c9e60) /* host:153 */
#define L_ROOT_APPLICATION    0x10
#define L_APPLICATION_RENDER  0x28                /* host:154 */
enum { TICK_MAX_AGE_MS = 500 };                   /* host:392 */

typedef void (*RenderWorld)(void *, void *, void *, const float *, void *, const void *, uint32_t, uint32_t); /* host:14 */
static LONG64 cost_total, cost_max, cost_count; /* game thread only: the wrapper's measured branch and the tick */
/* Round 71: the draws whose frame shows the game's own pose although an earlier write point is chosen (write_point.h
 * missed), the earlier point's calls refused at the chosen point (not the game thread, inside another call, the slot not
 * ours) and primary draws off the game thread; any thread counts, the tick reads and clears (tfp_render_slot_misses). */
static volatile LONG miss_draws, miss_missed, miss_refused, miss_off_thread;
/* Round 72: where the frame's time goes between the points (game thread, primary world only; QPC stamps of the last calls:
 * after update_animations, before update_scene, before the render preparation, the draw's entry and return). Per gap the
 * sum, the largest and the count since the tick last read them (tfp_render_slot_timing). */
static LONG64 stamp_at[5];
static LONG64 gap_sum[4], gap_max[4], gap_count[4];
static void stamp(int at) {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  stamp_at[at] = t.QuadPart;
  if (at == 0) return;
  const LONG64 from = stamp_at[at - 1];
  if (!from || t.QuadPart < from) return;
  const LONG64 gap = t.QuadPart - from;
  gap_sum[at - 1] += gap, gap_count[at - 1]++;
  if (gap > gap_max[at - 1]) gap_max[at - 1] = gap;
}
static const HfApi *hf;
static TfpWinHook hook;                  /* slot, original: where the hook is in now */
static volatile LONG armed, inflight, calls;
static volatile LONG tick_thread;
static volatile ULONGLONG tick_ms;
static unsigned depth;                   /* game thread only */
static char contract_text[200];
static uint32_t (*visibility_probe)(uint64_t world, bool prepare);
static void (*return_collar_scene)(uint64_t world);
static void (*visibility_restore)(void);
static bool (*visibility_pending)(void);
static uint32_t prepared_body;
static uint64_t prepared_world;
static void (*camera_probe)(uint64_t world, uint64_t camera);
static bool camera_entry_enabled;
static uint64_t crouch_world;
static unsigned camera_entries, camera_entry_restores; /* game thread */
static unsigned swap_exits, swap_exit_restores;
void tfp_render_slot_set_visibility_probe(uint32_t (*probe)(uint64_t world, bool prepare)) { visibility_probe = probe; }
void tfp_render_slot_set_return_collar_scene(void (*apply)(uint64_t world)) { return_collar_scene = apply; }
void tfp_render_slot_set_visibility_restore(void (*restore)(void), bool (*pending)(void)) {
  visibility_restore = restore;
  visibility_pending = pending;
}
void tfp_render_slot_set_camera_probe(void (*probe)(uint64_t world, uint64_t camera)) { camera_probe = probe; }
void tfp_render_slot_set_camera_entry_enabled(bool on) { camera_entry_enabled = on; }
void tfp_render_slot_camera_entry_totals(unsigned *held, unsigned *restored) {
  *held = camera_entries;
  *restored = camera_entry_restores;
}
void tfp_render_slot_swap_exit_totals(unsigned *held, unsigned *restored) {
  *held = swap_exits;
  *restored = swap_exit_restores;
}

static void render_thunk(void *world, void *camera, void *viewport, const float *optional4, void *opaque5, const void *opaque6, uint32_t opaque7,
                         uint32_t opaque8);
static uint64_t thunk_address(void) { return (uint64_t)(uintptr_t)render_thunk; }

/* ---- round 69: earlier write points (tfp_render_slot_set_point) ----
 * Round 68 proved that nothing written into the first-person rig at the primary draw reaches the screen, while the
 * rig's matrices read back as written. Three earlier points of the same frame, each the game's own call of an engine
 * table slot (the same compare-and-swap rule as the draw's slot; build 25480438, game.dll's main update 0xab5000 and
 * render 0xab7680):
 *   - ANIM: the main world's World.update_animations, WorldAPI (root+0x08, exe+0x27cab40) slot +0x3f0 (exe+0x333dc0),
 *     called at game+0xab61e3 (return 0xab61e9); this mod acts once it has returned.
 *   - SCENE: the main world's World.update_scene, WorldAPI slot +0x420 (exe+0x334120), called at game+0xab6235 (return
 *     0xab623b) after the game's post-animation job (game+0xab621a); this mod acts before it is forwarded.
 *   - PREPARE: the primary world's render preparation, application table +0x30 (exe+0x318090), called at game+0xab76e8
 *     (return 0xab76ea) just before the primary draw; this mod acts before it is forwarded.
 * At such a point the arm drive runs as it does at the draw (tfp_arm_drive_render); the draw then only forwards, and the
 * game's values go back once it has returned, as at the draw (src/write_point.h holds that rule and its test). ANIM acts
 * once update_animations has returned, SCENE and PREPARE before their call is forwarded. In the game (round 69) a write at
 * any of the three is drawn and a write at the draw is not; arms_prepare.txt uses PREPARE, the latest that shows. */
typedef struct ExtraSlot {
  const char *name;
  uint32_t table_exe, slot_offset, function_exe, call_game, return_game;
  const char *function_hex, *call_hex;
  uint64_t slot, original;
} ExtraSlot;
static uint64_t extra_thunk_address(int which);
static ExtraSlot extras[] = {
    [TFP_WRITE_POINT_ANIM - 1] = {"update_animations (WorldAPI +0x3f0)", UINT32_C(0x27cab40), 0x3f0, UINT32_C(0x333dc0), UINT32_C(0xab61c8),
                                   UINT32_C(0xab61e9), "e9abc8e7ff", "488b05390187024533c9498b8ee81000004533c00f28cf488b5008ff92f0030000", 0, 0},
    [TFP_WRITE_POINT_SCENE - 1] = {"update_scene (WorldAPI +0x420)", UINT32_C(0x27cab40), 0x420, UINT32_C(0x334120), UINT32_C(0xab6220),
                                    UINT32_C(0xab623b), "488b0501c16d01f30f10905c050000e9dcc9e7ff",
                                    "488b05e10087020f28cf498b8ee8100000488b5008ff9220040000", 0, 0},
    [TFP_WRITE_POINT_PREPARE - 1] = {"render preparation (application +0x30)", UINT32_C(0x27c9e60), 0x30, UINT32_C(0x318090), UINT32_C(0xab76d6),
                                      UINT32_C(0xab76ea), "48895c2408574883ec30488bf9488b0d64816f01", "488b052bec8602498bca488b5010488b4230ffd0", 0, 0},
    /* round 73: the main update's last engine call, WorldAPI +0x30 (exe+0x335360) on the main world (G+0x10e8), called at
     * game+0xab7646 (return 0xab7649) after the first-person rig's update (0x127a420 at game+0xab6f11); this mod acts once it has
     * returned. A lever only (arm_points.txt, arm_write_point.txt "end"). */
    [TFP_WRITE_POINT_END - 1] = {"the main update's end (WorldAPI +0x30)", UINT32_C(0x27cab40), 0x30, UINT32_C(0x335360), UINT32_C(0xab7634),
                                  UINT32_C(0xab7649), "48894c24085541574883ec484c8bf9488b8950002300", "488b05cdec8602498b8ee8100000488b5008ff5230", 0, 0},
};
enum { EXTRAS = sizeof extras / sizeof extras[0] };
static volatile LONG point;          /* TFP_WRITE_POINT_*: where the drive writes (any thread sets it; the game thread reads it) */
static unsigned extras_wanted;       /* set at start-up: a mask of 1 << (TFP_WRITE_POINT_* - 1), the extra slots that go in with the draw's */
static TfpWritePoint wp;             /* game thread: src/write_point.h */
/* ---- round 74: the skin messages (src/skin_patch.h) ----
 * A code hook on exe+0x4f20b0 (skin_patch.h; pinned, HellForge's hook, kept for the session like the rig hook) records, for the
 * meshes of the reach (the rig and its arm units: skin_graphs, set by the game thread before update_scene's copies), the
 * message each copy appended: on the workers the game's pose, on the game thread this mod's reach. Right after the reach's
 * refresh (ops_render, game thread, before the render preparation is forwarded) the game's messages of this frame get the
 * reach's matrices. The detour on the workers only compares, reads the node it has just appended and stores it with one
 * interlocked increment; it calls nothing. */
static bool game_thread_now(void);
static HfMod *hf_mod;
enum { SKIN_RECORDS = 128, SKIN_GRAPHS = 8 };
typedef struct SkinRecord { volatile LONG64 node, worlds, frame, graph, queue; volatile LONG game; } SkinRecord; /* queue: round 81 */ /* graph: round 75 (the node count) */
static SkinRecord skin_records[SKIN_RECORDS];
static volatile LONG skin_next;
static volatile LONG64 skin_frame = 1;            /* this frame's number: the primary draw's return starts the next */
static volatile LONG64 skin_worlds[SKIN_GRAPHS];  /* the world arrays of the reach's meshes (0: none) */
static volatile LONG skin_on;                      /* records wanted */
static void *skin_original;
static bool skin_wanted, skin_hooked;
static volatile LONG skin_patched, skin_unmatched, skin_seen_worker, skin_seen_game;
static char skin_text[200];
static char skin_sample[160]; /* round 75: one worker message against the game thread's of the same mesh, for the Skin: line */
typedef void (*SkinCopy)(void *, void *, const int32_t *, uint32_t);
/* ---- round 81: the early refill (reach_try.txt skin=early; src/skin_patch.h tfp_skin_early_keep / _refill) ----
 * At the write (game thread) the reach's meshes' worlds are taken before it (the game's) and after it (the reach's) and kept as
 * the moved nodes relative to the rig's node 7 (early_buf, by frame); on the next frame each worker message of those meshes is
 * refilled from them in the detour, right after the copy appended it, on the rig's node 7 as the worker finds it. */
enum { EARLY_NODES = 256 };
typedef struct EarlyFrame {
  volatile LONG64 frame;
  uint64_t rig_worlds, carry_binding;
  uint32_t body;
  unsigned anchor_node;
  TfpArmSkinMesh mesh[8];
} EarlyFrame;
static EarlyFrame early_buf[2];
static uint8_t early_game[8][EARLY_NODES * 64];
static uint64_t early_game_worlds[8];
static uint32_t early_game_nodes[8];
static TfpGraftMatrix early_game_root;
static uint64_t early_rig;
static bool early_on;
static volatile LONG early_patched, early_left, early_kept_nodes;
static volatile LONG carry_guard = 1, carry_rejected, carry_stale, carry_matched;
static volatile LONG carry_scenes, carry_ready_scenes;
static struct { volatile LONG64 frame, binding; volatile LONG body; } carry_scene;
static volatile LONG body_skin_refills;
static volatile LONG64 *skin_frame_ref(void);

/* The previous pose is only reusable on the same ready weapon. Publish
 * this scene's identity on the game thread before its skin jobs start. */
static void skin_carry_scene(uint64_t world) {
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0);
  const EarlyFrame *b = &early_buf[(frame - 1) & 1];
  InterlockedExchange64(&carry_scene.frame, 0);
  if (!early_on || b->frame != frame - 1 || !b->carry_binding) return;
  const uint64_t binding = tfp_arm_drive_skin_scene(world);
  InterlockedIncrement(&carry_scenes);
  if (binding) InterlockedIncrement(&carry_ready_scenes);
  InterlockedExchange64(&carry_scene.binding, (LONG64)binding);
  InterlockedExchange(&carry_scene.body, b->body &&
      tfp_arm_drive_body_skin_scene(world, b->carry_binding, b->rig_worlds, b->body, b->mesh));
  InterlockedExchange64(&carry_scene.frame, frame);
}

static bool skin_body_world(uint64_t worlds) {
  const LONG64 now = *skin_frame_ref();
  if (InterlockedCompareExchange64(&carry_scene.frame, 0, 0) != now ||
      !InterlockedCompareExchange(&carry_scene.body, 0, 0)) return false;
  const EarlyFrame *b = &early_buf[(now - 1) & 1];
  if (InterlockedCompareExchange64((volatile LONG64 *)&b->frame, 0, 0) != now - 1) return false;
  for (unsigned i = 1; i < TFP_ARM_SKIN_MESHES; ++i)
    if (b->mesh[i].body_piece && b->mesh[i].worlds == worlds) return true;
  return false;
}

static void early_refill(uint8_t *node, uint64_t worlds) {
  const LONG64 now = *skin_frame_ref();
  const EarlyFrame *b = &early_buf[(now - 1) & 1];
  if (InterlockedCompareExchange64((volatile LONG64 *)&b->frame, 0, 0) != now - 1) return;
  for (int i = 0; i < 8; i++) {
    if (b->mesh[i].worlds != worlds) continue;
    const bool carry = b->carry_binding && b->mesh[i].pose.nodes;
    const bool body = b->mesh[i].body_piece != 0;
    const bool matches = carry && InterlockedCompareExchange64(&carry_scene.frame, 0, 0) == now &&
        (body ? InterlockedCompareExchange(&carry_scene.body, 0, 0) != 0 :
         (uint64_t)InterlockedCompareExchange64(&carry_scene.binding, 0, 0) == b->carry_binding) &&
        InterlockedCompareExchange64(&carry_scene.frame, 0, 0) == now;
    if (carry && !matches && (body || InterlockedCompareExchange(&carry_guard, 0, 0))) {
      InterlockedIncrement(&carry_rejected);
      return;
    }
    TfpGraftMatrix root;
    uint32_t n = 0;
    __try { /* the worker's own message and the rig's live worlds; a fault leaves the game's message as it is */
      memcpy(&root, (const void *)(uintptr_t)(b->rig_worlds + 64 * (uint64_t)b->anchor_node), 64);
      n = tfp_skin_early_refill(node, &b->mesh[i].pose, &root);
    } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; }
    InterlockedIncrement(n ? &early_patched : &early_left);
    if (n && carry) InterlockedIncrement(matches ? &carry_matched : &carry_stale);
    if (n && body) InterlockedIncrement(&body_skin_refills);
    return;
  }
}
/* Round 81's check (src/hook_cost.h): the detour's own time and the copy's, per thread, every call. */
static TfpHookCostSlot skin_cost[TFP_HOOK_COST_SLOTS] __attribute__((aligned(64)));
static volatile LONG64 skin_cost_shared_calls, skin_cost_shared_own;
static bool skin_cost_claim(volatile uint32_t *tid, uint32_t want) {
  const LONG was = InterlockedCompareExchange((volatile LONG *)tid, (LONG)want, 0);
  return was == 0 || (uint32_t)was == want;
}
static void skin_after_copy(void *queue, void *graph, const int32_t *indices, uint32_t count);
static void skin_detour(void *queue, void *graph, const int32_t *indices, uint32_t count) {
  const uint64_t t0 = __rdtsc();
  ((SkinCopy)(uintptr_t)skin_original)(queue, graph, indices, count);
  const uint64_t t1 = __rdtsc();
  skin_after_copy(queue, graph, indices, count);
  const uint64_t t2 = __rdtsc();
  TfpHookCostSlot *slot = tfp_hook_cost_slot(skin_cost, (uint32_t)GetCurrentThreadId(), skin_cost_claim);
  if (slot) tfp_hook_cost_add(slot, t1 - t0, t2 - t1);
  else InterlockedIncrement64(&skin_cost_shared_calls), InterlockedExchangeAdd64(&skin_cost_shared_own, (LONG64)(t2 - t1));
}
static void skin_after_copy(void *queue, void *graph, const int32_t *indices, uint32_t count) {
  if (!InterlockedCompareExchange(&skin_on, 0, 0) || !queue || !graph || !count) return;
  const LONG64 worlds = *(volatile LONG64 *)((uint8_t *)graph + TFP_SKIN_GRAPH_WORLDS); /* the copy has just read it */
  bool ours = false;
  for (int i = 0; i < SKIN_GRAPHS && !ours; i++) ours = worlds && InterlockedCompareExchange64(&skin_worlds[i], 0, 0) == worlds;
  if (!ours && worlds && early_on) ours = skin_body_world((uint64_t)worlds);
  if (!ours) return;
  uint8_t *node = (uint8_t *)(uintptr_t)*(volatile LONG64 *)((uint8_t *)queue + TFP_SKIN_QUEUE_TAIL);
  if (!tfp_skin_message_of(node, indices, count)) return; /* another thread's append came between: not recorded */
  const LONG i = (InterlockedIncrement(&skin_next) - 1) & (SKIN_RECORDS - 1);
  const LONG game = game_thread_now();
  InterlockedExchange64(&skin_records[i].node, 0);
  skin_records[i].queue = (LONG64)(uintptr_t)queue;
  skin_records[i].worlds = worlds, skin_records[i].graph = (LONG64)(uintptr_t)graph, skin_records[i].frame = InterlockedCompareExchange64(&skin_frame, 0, 0), skin_records[i].game = game;
  InterlockedExchange64(&skin_records[i].node, (LONG64)(uintptr_t)node);
  InterlockedIncrement(game ? &skin_seen_game : &skin_seen_worker);
  if (early_on && !game) early_refill(node, (uint64_t)worlds); /* round 81 */
}
/* Game thread, after the reach's refresh: every worker message of this frame for a reach mesh is refilled from the mesh's own
 * world matrices, which now hold the reach (round 75, tfp_skin_refill: round 74 copied the game thread's message of the same
 * mesh over it, but the two never carry the same nodes, so nothing was ever patched). The first such message of the frame is
 * also compared with the game thread's newest of the same mesh, for the log. */
/* Round 81 probe: where the workers' messages of this frame are when the reach is written (before the render preparation hands
 * the pool over) and once the draw has returned: in the world's current pool or an earlier one, read by the render side yet
 * (src/skin_patch.h tfp_skin_queue_in_pool / _read). Reads only, through tfp_win_read. */
static volatile LONG skin_probe[5]; /* in the current pool, in another, read at the write, read at the draw's return, not readable */
static bool skin_queue_was_read(uint64_t queue) {
  uint8_t q[0x20];
  if (!tfp_win_read(queue, q, sizeof q)) return InterlockedIncrement(&skin_probe[4]), false;
  uint64_t at;
  memcpy(&at, q + TFP_SKIN_QUEUE_READ, 8);
  return at != queue + TFP_SKIN_QUEUE_SENTINEL;
}
static void skin_probe_frame(uint64_t world, bool at_return) {
  uint8_t pool[TFP_SKIN_POOL_CHUNKS + 16 * 8];
  uint64_t scene = 0, at = 0;
  const bool have_pool = !at_return && world && tfp_win_read(world + TFP_SKIN_WORLD_SCENE, &scene, 8) && scene &&
                         tfp_win_read(scene + TFP_SKIN_SCENE_POOL, &at, 8) && at && tfp_win_read(at, pool, sizeof pool);
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0);
  const LONG last = InterlockedCompareExchange(&skin_next, 0, 0);
  for (LONG k = 0; k < SKIN_RECORDS; k++) {
    SkinRecord *r = &skin_records[(last - 1 - k) & (SKIN_RECORDS - 1)];
    if (!InterlockedCompareExchange64(&r->node, 0, 0) || r->frame != frame || r->game || !r->queue) continue;
    if (have_pool) InterlockedIncrement(&skin_probe[tfp_skin_queue_in_pool(pool, (const uint8_t *)(uintptr_t)r->queue) ? 0 : 1]);
    if (skin_queue_was_read((uint64_t)r->queue)) InterlockedIncrement(&skin_probe[at_return ? 3 : 2]);
  }
}
void tfp_render_slot_skin_probe(uint64_t out[5]) {
  for (int i = 0; i < 5; i++) out[i] = (uint64_t)InterlockedExchange(&skin_probe[i], 0);
}
static bool skin_late; /* round 81: the refill at the write (skin=on, skin=all), a lever only */
void tfp_render_slot_set_skin_late(bool on) { skin_late = on; }
static volatile LONG skin_patch_on = 1; /* round 82: off while the meshes are only recorded (the private arms' messages counted) */
void tfp_render_slot_set_skin_patch(bool on) { InterlockedExchange(&skin_patch_on, on ? 1 : 0); }
static void skin_patch_frame(void) {
  if (!skin_late || !skin_hooked || !InterlockedCompareExchange(&skin_on, 0, 0) || !InterlockedCompareExchange(&skin_patch_on, 0, 0)) return;
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0);
  const LONG last = InterlockedCompareExchange(&skin_next, 0, 0);
  bool sampled = false;
  for (LONG k = 0; k < SKIN_RECORDS; k++) {
    SkinRecord *d = &skin_records[(last - 1 - k) & (SKIN_RECORDS - 1)];
    const LONG64 dnode = InterlockedCompareExchange64(&d->node, 0, 0);
    if (!dnode || d->frame != frame || d->game) continue;
    const uint8_t *graph = (const uint8_t *)(uintptr_t)d->graph;
    const uint32_t nodes = graph ? *(const volatile uint32_t *)(graph + TFP_SKIN_GRAPH_NODES) : 0;
    const uint64_t worlds = graph ? *(const volatile uint64_t *)(graph + TFP_SKIN_GRAPH_WORLDS) : 0;
    if (!sampled) {
      uint8_t *src = NULL;
      for (LONG j = 0; j < SKIN_RECORDS && !src; j++) { /* the newest game-thread message of the same mesh */
        SkinRecord *g = &skin_records[(last - 1 - j) & (SKIN_RECORDS - 1)];
        const LONG64 gnode = InterlockedCompareExchange64(&g->node, 0, 0);
        if (gnode && g->frame == frame && g->game && g->worlds == d->worlds) src = (uint8_t *)(uintptr_t)gnode;
      }
      TfpSkinMessage a, b;
      if (src && tfp_skin_message((uint8_t *)(uintptr_t)dnode, &a) && tfp_skin_message(src, &b))
        snprintf(skin_sample, sizeof skin_sample, "a worker message of %u nodes, the game thread's of the same mesh %u, %u in common (the unit has %u)",
                 a.count, b.count, tfp_skin_common((uint8_t *)(uintptr_t)dnode, src), nodes), sampled = true;
    }
    if (worlds == (uint64_t)d->worlds && nodes && nodes < 4096 && tfp_skin_refill((uint8_t *)(uintptr_t)dnode, (const uint8_t *)(uintptr_t)worlds, nodes))
      InterlockedIncrement(&skin_patched);
    else InterlockedIncrement(&skin_unmatched);
  }
}
/* Round 81 (lever skin=all): the put-back's own messages (World.update_unit after the draw: the game's pose, appended into the next
 * frame's pool, src/skin_patch.h) refilled with the reach's matrices as the draw had them. skin_keep_frame (game thread, after
 * skin_patch_frame) copies the reach's meshes' world arrays; skin_after_put_back (game thread, once the put-back has run) refills
 * the game thread's messages recorded since the draw returned from those copies. */
enum { SKIN_KEEP_NODES = 256, SKIN_KEEP_FRAMES = 4 };
typedef struct SkinKept { volatile uint64_t worlds; volatile uint32_t nodes, id; uint8_t m[SKIN_KEEP_NODES * 64]; } SkinKept;
static SkinKept skin_ring[SKIN_KEEP_FRAMES][SKIN_GRAPHS]; /* round 81: the reach's matrices of the last frames (the apply probe) */
static SkinKept *skin_kept = skin_ring[0];                /* this frame's */
static bool skin_all;
static volatile LONG apply_armed;
static volatile LONG skin_after_patched, skin_after_left;
static void skin_keep_frame(void) {
  if ((!skin_all && !InterlockedCompareExchange(&apply_armed, 0, 0)) || !skin_hooked || !InterlockedCompareExchange(&skin_on, 0, 0)) return;
  skin_kept = skin_ring[InterlockedCompareExchange64(&skin_frame, 0, 0) % SKIN_KEEP_FRAMES];
  for (int i = 0; i < SKIN_GRAPHS; i++) skin_kept[i].worlds = 0;
  if (!InterlockedCompareExchange(&skin_patch_on, 0, 0)) return; /* merge of rounds 81 and 82: the private arms' messages are counted, never refilled */
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0);
  const LONG last = InterlockedCompareExchange(&skin_next, 0, 0);
  int kept = 0;
  for (LONG k = 0; k < SKIN_RECORDS && kept < SKIN_GRAPHS; k++) {
    SkinRecord *r = &skin_records[(last - 1 - k) & (SKIN_RECORDS - 1)];
    if (!InterlockedCompareExchange64(&r->node, 0, 0) || r->frame != frame || !r->graph) continue;
    const uint8_t *graph = (const uint8_t *)(uintptr_t)r->graph;
    const uint32_t nodes = *(const volatile uint32_t *)(graph + TFP_SKIN_GRAPH_NODES);
    const uint64_t worlds = *(const volatile uint64_t *)(graph + TFP_SKIN_GRAPH_WORLDS);
    if (worlds != (uint64_t)r->worlds || !nodes || nodes > SKIN_KEEP_NODES) continue;
    bool have = false;
    for (int j = 0; j < kept && !have; j++) have = skin_kept[j].worlds == worlds;
    if (have) continue;
    memcpy(skin_kept[kept].m, (const void *)(uintptr_t)worlds, (size_t)nodes * 64);
    skin_kept[kept].nodes = nodes, skin_kept[kept].id = *(const volatile uint32_t *)(graph + 4), skin_kept[kept].worlds = worlds, kept++;
  }
}
static void skin_after_put_back(void) {
  if (!skin_all || !skin_hooked) return;
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0); /* the draw's return started it: the next pool's */
  const LONG last = InterlockedCompareExchange(&skin_next, 0, 0);
  for (LONG k = 0; k < SKIN_RECORDS; k++) {
    SkinRecord *r = &skin_records[(last - 1 - k) & (SKIN_RECORDS - 1)];
    const LONG64 node = InterlockedCompareExchange64(&r->node, 0, 0);
    if (!node || r->frame != frame || !r->game) continue;
    int j = 0;
    while (j < SKIN_GRAPHS && skin_kept[j].worlds != (uint64_t)r->worlds) j++;
    if (j < SKIN_GRAPHS && skin_kept[j].worlds && tfp_skin_refill((uint8_t *)(uintptr_t)node, skin_kept[j].m, skin_kept[j].nodes))
      InterlockedIncrement(&skin_after_patched);
    else InterlockedIncrement(&skin_after_left);
  }
}
void tfp_render_slot_set_skin_all(bool on) { skin_all = on; }
/* ---- round 81: the apply probe (src/skin_patch.h TFP_SKIN_APPLY_PIN) ----
 * A HellForge hook on the render side's queue applier (exe+0x1e84a0); while armed (reach_try.txt probe=apply) it reads, before
 * forwarding, every message of the queue still to be applied, and for each type-2 message of one of the reach's meshes (by the
 * scene graph's id) says whether its matrices are the reach's as written in one of the last four frames (skin_ring), whether
 * a message of the same mesh that is the reach's follows it in the same queue, and whether it was appended by the hooked copy
 * (exe+0x4f20b0, skin_records). Reads only, inside __try; it calls nothing. Forwarded as it came. */
typedef uint64_t (*ApplyQueue)(void *, void *, void *, void *, void *);
static void *apply_original;
static bool apply_hooked, apply_wanted;
enum { AP_MESSAGES, AP_REACH, AP_NEAR, AP_OTHER, AP_OTHER_LAST, AP_UNKNOWN, AP_OTHER_UNKNOWN, AP_QUEUES, AP_FAULTS, AP_PARALLEL, AP_COUNT };
static volatile LONG apply_counts[AP_COUNT];
static char apply_sample[200];
static volatile LONG apply_sampled;
static int apply_mesh(uint32_t id) {
  for (int i = 0; i < SKIN_GRAPHS; i++)
    if (skin_kept[i].worlds && skin_kept[i].id == id) return i;
  return -1;
}
/* the smallest largest difference of the message's matrices from the reach's of the same mesh in the kept frames */
static float apply_off(uint32_t id, const TfpSkinMessage *m) {
  float best = 1e30f;
  for (int f = 0; f < SKIN_KEEP_FRAMES; f++)
    for (int g = 0; g < SKIN_GRAPHS; g++) {
      const SkinKept *k = &skin_ring[f][g];
      if (!k->worlds || k->id != id) continue;
      float worst = 0;
      for (uint32_t i = 0; i < m->count && worst < best; i++) {
        const uint32_t node = m->indices[i];
        if (node >= k->nodes) continue;
        for (unsigned r = 0; r < 3; r++)
          for (unsigned c = 0; c < 4; c++) {
            float a, b;
            memcpy(&a, m->matrices + (size_t)i * TFP_SKIN_MATRIX + 4 * (r * 4 + c), 4), memcpy(&b, k->m + (size_t)node * 64 + 4 * (c * 4 + r), 4);
            const float d = a > b ? a - b : b - a;
            if (d > worst) worst = d;
          }
      }
      if (worst < best) best = worst;
    }
  return best;
}
static bool apply_known(const uint8_t *node) {
  for (int k = 0; k < SKIN_RECORDS; k++)
    if ((const uint8_t *)(uintptr_t)skin_records[k].node == node) return true;
  return false;
}
static void apply_scan(const uint8_t *queue) {
  enum { SEEN = 32 };
  struct { uint32_t id; bool reach, known; unsigned at; float off; } seen[SEEN];
  unsigned n = 0, at = 0, kind = 0;
  __try {
    kind = *(const volatile uint32_t *)(queue + 0x28);
    const uint8_t *p = *(const uint8_t *const volatile *)(queue + TFP_SKIN_QUEUE_READ);
    while (p && (p = *(const uint8_t *const volatile *)p) != NULL && at < 200000) {
      at++;
      const uint16_t poff = *(const volatile uint16_t *)(p + 0xe);
      const uint8_t *payload = p + poff;
      if (*(const volatile uint32_t *)payload != TFP_SKIN_TYPE) continue;
      const uint32_t id = *(const volatile uint32_t *)(payload + 4);
      if (apply_mesh(id) < 0 || n >= SEEN) continue;
      TfpSkinMessage m;
      if (!tfp_skin_message((uint8_t *)(uintptr_t)p, &m)) continue;
      const float off = apply_off(id, &m);
      seen[n].id = id, seen[n].off = off, seen[n].reach = off < 1e-4f, seen[n].known = apply_known(p), seen[n].at = at, n++;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&apply_counts[AP_FAULTS]); return; }
  if (!n) return;
  InterlockedIncrement(&apply_counts[AP_QUEUES]);
  if (kind == 3 || kind == 4) InterlockedIncrement(&apply_counts[AP_PARALLEL]);
  for (unsigned i = 0; i < n; i++) {
    InterlockedIncrement(&apply_counts[AP_MESSAGES]);
    if (!seen[i].known) InterlockedIncrement(&apply_counts[AP_UNKNOWN]);
    if (seen[i].reach) { InterlockedIncrement(&apply_counts[AP_REACH]); continue; }
    if (seen[i].off < .01f) { InterlockedIncrement(&apply_counts[AP_NEAR]); continue; } /* round 81: within 1 cm of a reach (the early refill) */
    InterlockedIncrement(&apply_counts[AP_OTHER]);
    if (!seen[i].known) InterlockedIncrement(&apply_counts[AP_OTHER_UNKNOWN]);
    bool later = false;
    for (unsigned j = i + 1; j < n && !later; j++) later = seen[j].id == seen[i].id && seen[j].reach;
    if (later) continue;
    InterlockedIncrement(&apply_counts[AP_OTHER_LAST]);
    if (!InterlockedCompareExchange(&apply_sampled, 1, 0))
      snprintf(apply_sample, sizeof apply_sample, "one: mesh %08x, queue kind %u, message %u of the queue, %s, %.4f off the nearest reach",
               seen[i].id, kind, seen[i].at, seen[i].known ? "from the hooked copy" : "not from the hooked copy", (double)seen[i].off);
  }
}
static uint64_t apply_detour(void *scene, void *queue, void *a, void *b, void *c) {
  if (queue && InterlockedCompareExchange(&apply_armed, 0, 0)) apply_scan((const uint8_t *)queue);
  return ((ApplyQueue)(uintptr_t)apply_original)(scene, queue, a, b, c);
}
static const char *apply_install(void) {
  static const struct { const char *name; bool exe; uint32_t rva; const char *hex; } pin = TFP_SKIN_APPLY_PIN;
  uint8_t code[64], live[TFP_SKIN_LIVE];
  if (apply_hooked) return NULL;
  if (!hf || !hf_mod || !hf->hook || !hf->read_code) return "HellForge's hook is not available";
  const uint64_t exe = tfp_win_exe(), at = exe + pin.rva;
  const unsigned n = (unsigned)strlen(pin.hex) / 2;
  if (!exe || n > sizeof code || hf->read_code((uintptr_t)at, code, n) != 0 || hf->read((uintptr_t)at, live, sizeof live) != 0)
    return "the render side's queue applier (exe+0x1e84a0) could not be read";
  for (unsigned i = 0; i < n; i++) {
    unsigned byte = 0;
    sscanf(pin.hex + 2 * i, "%2x", &byte);
    if (code[i] != (uint8_t)byte) return "the render side's queue applier (exe+0x1e84a0) differs from build 25480438's";
  }
  if (memcmp(code, live, sizeof live)) return "the render side's queue applier (exe+0x1e84a0) is hooked by another mod";
  if (!tfp_win_executable(at)) return "the render side's queue applier (exe+0x1e84a0) is not executable code";
  void *original = NULL;
  if (hf->hook(hf_mod, (uintptr_t)at, (void *)apply_detour, &original) != 0 || !original) return "HellForge refused the hook of the render side's queue applier (exe+0x1e84a0)";
  apply_original = original;
  apply_hooked = true;
  return NULL;
}
void tfp_render_slot_want_apply(bool on) { apply_wanted = on; }
void tfp_render_slot_set_apply_probe(bool on) { InterlockedExchange(&apply_armed, on && apply_hooked); }
const char *tfp_render_slot_apply_line(void) {
  static char line[600];
  LONG v[AP_COUNT];
  for (int i = 0; i < AP_COUNT; i++) v[i] = InterlockedExchange(&apply_counts[i], 0);
  if (!v[AP_MESSAGES] && !v[AP_FAULTS]) return NULL;
  snprintf(line, sizeof line, "%ld messages of the reach's meshes read by the render side before applying, in %ld queues (%ld of kind 3/4, applied as parallel jobs): "
           "%ld the reach's, %ld within 0.01 of one, %ld not (%ld of them last of their mesh in their queue; %ld not from the hooked copy); %ld of all not from the hooked copy; "
           "%ld faults%s%s", (long)v[AP_MESSAGES], (long)v[AP_QUEUES], (long)v[AP_PARALLEL], (long)v[AP_REACH], (long)v[AP_NEAR], (long)v[AP_OTHER], (long)v[AP_OTHER_LAST],
           (long)v[AP_OTHER_UNKNOWN], (long)v[AP_UNKNOWN], (long)v[AP_FAULTS], InterlockedExchange(&apply_sampled, 0) ? "; " : "", apply_sample);
  return line;
}
void tfp_render_slot_skin_after_counts(uint64_t *patched, uint64_t *left) {
  *patched = (uint64_t)InterlockedExchange(&skin_after_patched, 0), *left = (uint64_t)InterlockedExchange(&skin_after_left, 0);
}
static volatile LONG64 *skin_frame_ref(void) { return &skin_frame; }
/* the reach's meshes' worlds as the game left them (before the write), with their node counts from this frame's records */
static void early_take_game(void) {
  early_rig = 0;
  for (int i = 0; i < 8; i++) early_game_worlds[i] = 0;
  if (!early_on || !skin_hooked || !InterlockedCompareExchange(&skin_on, 0, 0)) return;
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0);
  const LONG last = InterlockedCompareExchange(&skin_next, 0, 0);
  const uint64_t rig = (uint64_t)InterlockedCompareExchange64(&skin_worlds[0], 0, 0);
  if (!rig || !tfp_win_read(rig + 64 * (uint64_t)TFP_GRAFT_RIG_ROOT, &early_game_root, 64)) return;
  for (int g = 0; g < SKIN_GRAPHS && g < 8; g++) {
    const uint64_t worlds = (uint64_t)InterlockedCompareExchange64(&skin_worlds[g], 0, 0);
    if (!worlds) continue;
    for (LONG k = 0; k < SKIN_RECORDS; k++) {
      SkinRecord *r = &skin_records[(last - 1 - k) & (SKIN_RECORDS - 1)];
      if (!InterlockedCompareExchange64(&r->node, 0, 0) || r->frame != frame || (uint64_t)r->worlds != worlds || !r->graph) continue;
      uint32_t nodes = 0;
      if (!tfp_win_read((uint64_t)r->graph + TFP_SKIN_GRAPH_NODES, &nodes, 4) || !nodes || nodes > EARLY_NODES ||
          !tfp_win_read(worlds, early_game[g], (size_t)nodes * 64))
        break;
      early_game_nodes[g] = nodes, early_game_worlds[g] = worlds;
      break;
    }
  }
  early_rig = rig;
}
/* after the write: the moved nodes relative to node 7 kept for the next frame's workers */
static void early_publish(const TfpArmSkinFrame *carry) {
  if (!early_on || !early_rig) return;
  const LONG64 frame = InterlockedCompareExchange64(&skin_frame, 0, 0);
  EarlyFrame *b = &early_buf[frame & 1];
  static uint8_t reach[EARLY_NODES * 64];
  TfpGraftMatrix root;
  InterlockedExchange64(&b->frame, 0);
  if (carry) {
    b->rig_worlds = carry->rig_worlds;
    b->carry_binding = carry->binding;
    b->body = carry->body;
    b->anchor_node = TFP_GRAFT_RIG_SOCKET;
    for (unsigned i = 0; i < TFP_ARM_SKIN_MESHES; i++) {
      b->mesh[i].worlds = carry->mesh[i].worlds;
      b->mesh[i].body_piece = 0;
      if (b->mesh[i].worlds) b->mesh[i] = carry->mesh[i];
    }
    b->mesh[TFP_ARM_SKIN_MESHES].worlds = 0;
    InterlockedExchange64(&b->frame, frame);
    return;
  }
  b->carry_binding = 0;
  b->body = 0;
  if (!tfp_win_read(early_rig + 64 * (uint64_t)TFP_GRAFT_RIG_ROOT, &root, 64)) return;
  LONG kept = 0;
  for (int g = 0; g < 8; g++) {
    b->mesh[g].worlds = 0;
    b->mesh[g].body_piece = 0;
    if (!early_game_worlds[g] || !tfp_win_read(early_game_worlds[g], reach, (size_t)early_game_nodes[g] * 64)) continue;
    const uint32_t moved = tfp_skin_early_keep(&b->mesh[g].pose, early_game[g], reach, early_game_nodes[g], &early_game_root, &root);
    if (moved) b->mesh[g].worlds = early_game_worlds[g], kept += (LONG)moved;
  }
  b->rig_worlds = early_rig;
  b->anchor_node = TFP_GRAFT_RIG_ROOT;
  InterlockedExchangeAdd(&early_kept_nodes, kept);
  InterlockedExchange64(&b->frame, frame);
}
void tfp_render_slot_set_skin_early(bool on) { early_on = on; }
uint64_t tfp_render_slot_skin_body_count(void) { return (uint64_t)InterlockedExchange(&body_skin_refills, 0); }
void tfp_render_slot_set_skin_carry_guard(bool on) { InterlockedExchange(&carry_guard, on); }
void tfp_render_slot_skin_carry_counts(uint64_t *matched, uint64_t *rejected, uint64_t *stale, uint64_t *scenes, uint64_t *ready) {
  *matched = (uint64_t)InterlockedExchange(&carry_matched, 0);
  *rejected = (uint64_t)InterlockedExchange(&carry_rejected, 0);
  *stale = (uint64_t)InterlockedExchange(&carry_stale, 0);
  *scenes = (uint64_t)InterlockedExchange(&carry_scenes, 0);
  *ready = (uint64_t)InterlockedExchange(&carry_ready_scenes, 0);
}
void tfp_render_slot_skin_early_counts(uint64_t *patched, uint64_t *left, uint64_t *kept) {
  *patched = (uint64_t)InterlockedExchange(&early_patched, 0), *left = (uint64_t)InterlockedExchange(&early_left, 0);
  *kept = (uint64_t)InterlockedExchange(&early_kept_nodes, 0);
}
const char *tfp_render_slot_skin_sample(void) { return skin_sample; }
void tfp_render_slot_set_skin_meshes(const uint64_t *worlds, unsigned n) {
  for (unsigned i = 0; i < SKIN_GRAPHS; i++) InterlockedExchange64(&skin_worlds[i], i < n ? (LONG64)worlds[i] : 0);
  InterlockedExchange(&skin_on, n && skin_hooked);
}
void tfp_render_slot_want_skin(bool on) { skin_wanted = on; }
bool tfp_render_slot_skin_hooked(void) { return skin_hooked; }
void tfp_render_slot_skin_counts(uint64_t *worker, uint64_t *game, uint64_t *patched, uint64_t *unmatched) {
  *worker = (uint64_t)InterlockedExchange(&skin_seen_worker, 0), *game = (uint64_t)InterlockedExchange(&skin_seen_game, 0);
  *patched = (uint64_t)InterlockedExchange(&skin_patched, 0), *unmatched = (uint64_t)InterlockedExchange(&skin_unmatched, 0);
}
static const char *skin_install(void) {
  static const struct { const char *name; bool exe; uint32_t rva; const char *hex; } pin = TFP_SKIN_PIN;
  uint8_t code[64], live[TFP_SKIN_LIVE];
  if (skin_hooked) return NULL;
  if (!hf || !hf_mod || !hf->hook || !hf->read_code) return "HellForge's hook is not available";
  const uint64_t exe = tfp_win_exe(), at = exe + pin.rva;
  const unsigned n = (unsigned)strlen(pin.hex) / 2;
  if (!exe || n > sizeof code || hf->read_code((uintptr_t)at, code, n) != 0 || hf->read((uintptr_t)at, live, sizeof live) != 0)
    return "the skin matrix copy (exe+0x4f20b0) could not be read";
  for (unsigned i = 0; i < n; i++) {
    unsigned byte = 0;
    sscanf(pin.hex + 2 * i, "%2x", &byte);
    if (code[i] != (uint8_t)byte) return snprintf(skin_text, sizeof skin_text, "the skin matrix copy (exe+0x4f20b0) differs from build 25480438's (byte %u)", i), skin_text;
  }
  if (memcmp(code, live, sizeof live)) return "the skin matrix copy (exe+0x4f20b0) is hooked by another mod";
  if (!tfp_win_executable(at)) return "the skin matrix copy (exe+0x4f20b0) is not executable code";
  void *original = NULL;
  if (hf->hook(hf_mod, (uintptr_t)at, (void *)skin_detour, &original) != 0 || !original) return "HellForge refused the hook of the skin matrix copy (exe+0x4f20b0)";
  skin_original = original;
  skin_hooked = true;
  return NULL;
}

typedef void (*CarryPoolTransfer)(void *, void *, float, float, uint32_t);
enum { CARRY_PREPARE_CALL = 0x31813e, CARRY_PREPARE_RETURN = CARRY_PREPARE_CALL + 5 };
static void *carry_transfer_original;
static volatile LONG carry_trial_active, carry_applied, carry_refused;
static const TfpArmSkinFrame *carry_prepared_skin; /* game thread, during primary render preparation */

static TfpCarryIndexedWriter carry_indexed_writer(uintptr_t exe) {
  static const uint8_t prefix[] = {0x45,0x85,0xc9,0x0f,0x84,0xbc,0x00,0x00,0x00,0x48,0x89,0x5c,0x24,0x08};
  uint8_t live[sizeof prefix];
  if (skin_hooked) return (TfpCarryIndexedWriter)(uintptr_t)skin_original;
  if (!tfp_win_read(exe + TFP_SKIN_COPY, live, sizeof live) || memcmp(live, prefix, sizeof live)) return NULL;
  return (TfpCarryIndexedWriter)(exe + TFP_SKIN_COPY);
}

static __declspec(noinline) void carry_pool_transfer(void *manager, void *world, float dt, float time, uint32_t flags) {
  const uintptr_t exe = tfp_win_exe();
  if ((uintptr_t)_ReturnAddress() == exe + CARRY_PREPARE_RETURN && !flags && manager && world && !depth &&
      game_thread_now() && InterlockedCompareExchange(&carry_trial_active, 0, 0)) {
    uintptr_t application, current_manager;
    uint8_t threaded;
    if (exe && tfp_win_read(exe + 0x1a10208, &application, sizeof application) && application &&
        tfp_win_read(application + 0x338, &current_manager, sizeof current_manager) &&
        current_manager == (uintptr_t)manager &&
        tfp_win_read(current_manager + 0x1480, &threaded, sizeof threaded) && threaded) {
      const TfpCarryIndexedWriter writer = carry_indexed_writer(exe);
      TfpCarryTrialResult result = TFP_CARRY_TRIAL_REFUSED;
      __try {
        if (writer) result = tfp_arm_drive_carry_pool((uintptr_t)world, GetTickCount64(), writer, carry_prepared_skin);
      } __except (EXCEPTION_EXECUTE_HANDLER) {
        tfp_arm_drive_reset_carry();
      }
      if (result == TFP_CARRY_TRIAL_APPLIED) InterlockedIncrement(&carry_applied);
      else if (result == TFP_CARRY_TRIAL_REFUSED) InterlockedIncrement(&carry_refused);
    }
  }
  ((CarryPoolTransfer)(uintptr_t)carry_transfer_original)(manager, world, dt, time, flags);
}

const char *tfp_render_slot_carry_trial(bool active) {
  if (!active) {
    if (InterlockedExchange(&carry_trial_active, 0)) tfp_arm_drive_reset_carry();
    return NULL;
  }
  if (!carry_transfer_original) {
    const uintptr_t exe = tfp_win_exe(), at = exe + 0x108780;
    const uint8_t prefix[] = {0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x68,0x10,0x48,0x89,0x70,0x18,
                              0x48,0x89,0x78,0x20,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x70};
    const uint8_t prepare_call[] = {0xe8,0x3d,0x06,0xdf,0xff};
    uint8_t live[sizeof prefix], original[sizeof prefix], call[sizeof prepare_call];
    if (!exe || !hf || !hf_mod || !hf->hook || !hf->read_code || !tfp_win_executable(at) ||
        hf->read_code(at, original, sizeof original) != 0 || memcmp(original, prefix, sizeof original) ||
        !tfp_win_read(at, live, sizeof live) || memcmp(live, prefix, sizeof live))
      return "the native world pool transfer did not match build 25480438";
    if (!tfp_win_read(exe + CARRY_PREPARE_CALL, call, sizeof call) || memcmp(call, prepare_call, sizeof call))
      return "the render preparation call did not match build 25480438";
    if (!carry_indexed_writer(exe)) return "the indexed graph writer is not available";
    if (!tfp_win_pin((uintptr_t)carry_pool_transfer) ||
        hf->hook(hf_mod, at, (void *)carry_pool_transfer, &carry_transfer_original) != 0 || !carry_transfer_original)
      return "HellForge refused the world pool transfer hook";
  }
  InterlockedExchange(&carry_trial_active, 1);
  return NULL;
}

bool tfp_render_slot_carry_hooked(void) { return carry_transfer_original != NULL; }
void tfp_render_slot_carry_counts(uint32_t *applied, uint32_t *refused) {
  *applied = (uint32_t)InterlockedCompareExchange(&carry_applied, 0, 0);
  *refused = (uint32_t)InterlockedCompareExchange(&carry_refused, 0, 0);
}

static bool ops_render(void *user, uint64_t world) {
  (void)user;
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  tfp_copy_watch_point(TFP_CW_WRITE);
  early_take_game(); /* round 81: the reach's meshes as the game left them */
  tfp_arm_drive_set_skin_sink(extras[TFP_WRITE_POINT_SCENE - 1].slot ? early_rig : 0);
  const bool after = tfp_arm_drive_render(world, true);
  const TfpArmSkinFrame *carry = tfp_arm_drive_skin_pose();
  tfp_arm_drive_private_frame(world); /* round 82: the private arms (src/private_arms.h) posed from the rig, after the drive; nothing without one */
  if (after || carry) early_publish(carry);
  if (after && apply_wanted && skin_hooked && InterlockedCompareExchange(&skin_on, 0, 0)) skin_probe_frame(world, false); /* round 81 (lever), before the refill */
  if (after) skin_patch_frame(), skin_keep_frame(); /* round 74: the game's messages of the reach's meshes carry the reach too */
  QueryPerformanceCounter(&t1);
  const LONG64 spent = t1.QuadPart - t0.QuadPart; /* what the arm drive costs this frame, for the Arms line */
  cost_total += spent, cost_count++;
  if (spent > cost_max) cost_max = spent;
  return after || carry;
}
static void ops_after_draw(void *user) { (void)user; tfp_arm_drive_after_draw(); }
static void ops_after_render(void *user) { (void)user; tfp_arm_drive_after_render(); skin_after_put_back(); tfp_copy_watch_point(TFP_CW_PUT_BACK); }
static bool ops_keep(void *user) { (void)user; return tfp_arm_drive_keep_written(); }
static const TfpWritePointOps drive_ops = {ops_render, ops_after_draw, ops_after_render, NULL, ops_keep};

/* ---- the contract ---- */
static bool image_is(uint64_t base, uint32_t stamp, uint32_t size) {
  uint8_t dos[64], nt[0x58];
  uint32_t pe, found_stamp, found_size;
  if (!tfp_win_read(base, dos, sizeof dos) || dos[0] != 'M' || dos[1] != 'Z') return false;
  memcpy(&pe, dos + 0x3c, 4);
  if (pe > 0x1000 || !tfp_win_read(base + pe, nt, sizeof nt) || memcmp(nt, "PE\0\0", 4)) return false;
  memcpy(&found_stamp, nt + 8, 4), memcpy(&found_size, nt + 0x50, 4);
  return found_stamp == stamp && found_size == size;
}
/* 1: the pinned bytes, before any hook and now; 0: not the pinned bytes; -1: the pinned bytes with a hook on them now. */
static int code_state(uint64_t at, const char *hex) {
  uint8_t now[64], want[64];
  const size_t n = strlen(hex) / 2;
  if (!tfp_win_code_is(at, hex) || n > sizeof now) return 0;
  for (size_t i = 0; i < n; i++) {
    unsigned byte = 0;
    sscanf(hex + i * 2, "%2x", &byte);
    want[i] = (uint8_t)byte;
  }
  return hf && hf->read((uintptr_t)at, now, n) == 0 && !memcmp(now, want, n) ? 1 : -1;
}
typedef struct Contract { uint64_t slot, original, current; } Contract;
static const char *contract(Contract *out) {
  const uint64_t game = tfp_win_game(), exe = tfp_win_exe();
  uint64_t root = 0, application = 0, current = 0;
  int state;
  if (!game || !exe) return "game.dll or helldivers2.exe is not loaded";
  if (!image_is(game, FP_GAME_STAMP, FP_GAME_SIZE)) return "game.dll is not the image of build 25480438";
  if (!image_is(exe, FP_EXE_STAMP, FP_EXE_SIZE)) return "helldivers2.exe is not the image of build 25480438";
  if ((state = code_state(game + B_GAME_PRIMARY_CALL, B_HEX_PRIMARY_CALL)) != 1)
    return state ? "the primary draw's call site (game+0xab7ac7) is hooked by another mod" : "the primary draw's call site (game+0xab7ac7) differs";
  if ((state = code_state(exe + B_EXE_RENDER, B_HEX_RENDER)) != 1)
    return state ? "the world renderer (exe+0x318150) is hooked by another mod" : "the world renderer's entry (exe+0x318150) differs";
  if (!tfp_win_executable(exe + B_EXE_RENDER)) return "the world renderer's entry (exe+0x318150) is not executable code";
  if (!tfp_win_read(game + FP_API_ROOT, &root, 8) || root != exe + B_EXE_ROOT || !tfp_win_read(root + L_ROOT_APPLICATION, &application, 8) ||
      application != exe + B_EXE_APPLICATION)
    return "the engine's root or application table differs";
  const uint64_t slot = application + L_APPLICATION_RENDER;
  if ((slot & 7) || !tfp_win_writable_slot(slot, exe) || !tfp_win_read(slot, &current, 8)) return "the render slot (application table +0x28) is not accessible";
  if (current != exe + B_EXE_RENDER && current != thunk_address()) {
    snprintf(contract_text, sizeof contract_text, "the render slot (application table +0x28) holds %#llx, not the world renderer (exe+0x318150): another mod owns it",
             (unsigned long long)current);
    return contract_text;
  }
  *out = (Contract){slot, exe + B_EXE_RENDER, current};
  return NULL;
}
static char extra_text[200];
/* The extra slot's table, slot and function as pinned; *current what the slot holds. NULL: it may go in. */
static const char *extra_contract(int i, uint64_t *slot, uint64_t *current) {
  const uint64_t game = tfp_win_game(), exe = tfp_win_exe();
  ExtraSlot *x = &extras[i];
  uint64_t root = 0, table = 0;
  int state;
  if ((state = code_state(game + x->call_game, x->call_hex)) != 1)
    return snprintf(extra_text, sizeof extra_text, "the call of %s at game+%#x %s", x->name, (unsigned)x->call_game, state ? "is hooked by another mod" : "differs"), extra_text;
  if ((state = code_state(exe + x->function_exe, x->function_hex)) != 1)
    return snprintf(extra_text, sizeof extra_text, "%s's entry exe+%#x %s", x->name, (unsigned)x->function_exe, state ? "is hooked by another mod" : "differs"), extra_text;
  if (!tfp_win_read(game + FP_API_ROOT, &root, 8) || root != exe + B_EXE_ROOT) return "the engine's root differs";
  if (!tfp_win_read(root + (x->table_exe == B_EXE_APPLICATION ? L_ROOT_APPLICATION : 0x08), &table, 8) || table != exe + x->table_exe)
    return snprintf(extra_text, sizeof extra_text, "the table of %s differs", x->name), extra_text;
  *slot = table + x->slot_offset;
  if ((*slot & 7) || !tfp_win_writable_slot(*slot, exe) || !tfp_win_read(*slot, current, 8))
    return snprintf(extra_text, sizeof extra_text, "the slot of %s is not accessible", x->name), extra_text;
  if (*current != exe + x->function_exe && *current != extra_thunk_address(i))
    return snprintf(extra_text, sizeof extra_text, "the slot of %s holds %#llx: another mod owns it", x->name, (unsigned long long)*current), extra_text;
  return NULL;
}
void tfp_render_slot_want_points(unsigned mask) { extras_wanted = mask & ((1u << EXTRAS) - 1); }

/* ---- round 74: the code hook after the first-person rig's update (src/rig_hook.h) ----
 * Goes in with the draw's slot when wanted (tfp_render_slot_want_rig), all or none, and then stays in the function's chain for
 * the session (render_slot.h says why); while the render hook is out the detour only forwards. */
static HfMod *hf_mod;
static bool rig_wanted, rig_hooked;
static void *rig_original;               /* HellForge's: the next hook in the chain or the function's own code */
static char rig_text[200];
static uint64_t rig_detour(void *self, float dt, void *r8, void *r9);
void tfp_render_slot_set_mod(HfMod *mod) { hf_mod = mod; }
void tfp_render_slot_want_rig(bool on) { rig_wanted = on; }
bool tfp_render_slot_rig_hooked(void) { return rig_hooked; }
static const char *rig_install(void) {
  static const char *const names[2] = {"the first-person rig's update (game+0x127a420)", "its call at game+0xab6f07"};
  static const char *const states[] = {"", "could not be read", "differs from build 25480438's", "is hooked by another mod", "is hooked by another mod"};
  enum { FN = 58, CALL = 22 };
  uint8_t function[FN], call[CALL], live_function[TFP_RIG_HOOK_LIVE], live_call[CALL];
  unsigned at = 0, which = 0;
  if (rig_hooked) return NULL;
  if (!hf || !hf_mod || !hf->hook || !hf->read_code) return "HellForge's hook is not available";
  const uint64_t game = tfp_win_game();
  const bool ok = game && hf->read_code((uintptr_t)(game + TFP_RIG_HOOK_FUNCTION), function, FN) == 0 &&
                  hf->read_code((uintptr_t)(game + TFP_RIG_HOOK_CALL), call, CALL) == 0 &&
                  hf->read((uintptr_t)(game + TFP_RIG_HOOK_FUNCTION), live_function, sizeof live_function) == 0 &&
                  hf->read((uintptr_t)(game + TFP_RIG_HOOK_CALL), live_call, CALL) == 0;
  const TfpRigPinState state = tfp_rig_hook_check(ok ? function : NULL, ok ? call : NULL, ok ? live_function : NULL, ok ? live_call : NULL, &at, &which);
  if (state != TFP_RIG_PIN_OK)
    return snprintf(rig_text, sizeof rig_text, "%s %s (byte %u)", names[state == TFP_RIG_PIN_UNREADABLE ? 0 : which], states[state], at), rig_text;
  if (!tfp_win_executable(game + TFP_RIG_HOOK_FUNCTION)) return "the first-person rig's update (game+0x127a420) is not executable code";
  void *original = NULL;
  if (hf->hook(hf_mod, (uintptr_t)(game + TFP_RIG_HOOK_FUNCTION), (void *)rig_detour, &original) != 0 || !original)
    return "HellForge refused the hook of the first-person rig's update (game+0x127a420)";
  rig_original = original;
  rig_hooked = true;
  return NULL;
}
void tfp_render_slot_set_point(unsigned p) { InterlockedExchange(&point, p < TFP_WRITE_POINTS ? (LONG)p : 0); }
unsigned tfp_render_slot_point(void) { return (unsigned)InterlockedCompareExchange(&point, 0, 0); }
/* One extra slot in. NULL: in (or already). */
static const char *extra_install(int i) {
  const uint64_t exe = tfp_win_exe();
  uint64_t slot = 0, current = 0;
  uintptr_t found = 0;
  if (extras[i].slot) return NULL;
  const char *why = extra_contract(i, &slot, &current);
  if (why) return why;
  if (current == extra_thunk_address(i)) { extras[i].slot = slot, extras[i].original = exe + extras[i].function_exe; return NULL; }
  extras[i].original = current;
  if (!fp_atomic_pointer((uintptr_t)slot, (uintptr_t)current, (uintptr_t)extra_thunk_address(i), &found) || found != current)
    return snprintf(extra_text, sizeof extra_text, "the slot of %s changed hands while the hook was going in", extras[i].name), extra_text;
  extras[i].slot = slot;
  return NULL;
}
/* Puts the wanted extra slots in (all or none). NULL: in. */
static const char *extras_install(void) {
  for (int i = 0; i < EXTRAS; i++) {
    if (!(extras_wanted & (1u << i))) continue;
    const char *why = extra_install(i);
    if (why) return why;
  }
  return NULL;
}
static unsigned extra_restore(int i) {
  uintptr_t found = 0;
  unsigned restored = 0;
  if (!extras[i].slot) return 0;
  if (fp_atomic_pointer((uintptr_t)extras[i].slot, (uintptr_t)extra_thunk_address(i), (uintptr_t)extras[i].original, &found) &&
      found == extra_thunk_address(i))
    restored++;
  extras[i].slot = 0;
  return restored;
}
static unsigned extras_restore(void) {
  unsigned restored = 0;
  for (int i = 0; i < EXTRAS; i++) restored += extra_restore(i);
  return restored;
}
static const char *skin_install(void);
unsigned tfp_render_slot_points_in(void) {
  unsigned mask = 0;
  for (int i = 0; i < EXTRAS; i++)
    if (extras[i].slot) mask |= 1u << i;
  return mask;
}
/* Round 81's check (src/write_point.h tfp_write_point_sync): the wanted slots and the skin hook from now on; while the render
 * hook is in, the slots go in or out and the hook goes in at once (game thread, between frames). */
const char *tfp_render_slot_sync(unsigned mask, bool skin) {
  extras_wanted = mask & ((1u << EXTRAS) - 1);
  skin_wanted = skin; /* the next install's; once in, the hook stays for the session whatever is wanted */
  if (!hook.slot) return NULL;  /* the next tfp_render_slot_install puts them in */
  const char *why = NULL;
  for (int i = 0; i < EXTRAS; i++) {
    if (!(extras_wanted & (1u << i))) extra_restore(i);
    else if (!why) why = extra_install(i);
  }
  if (!why && skin) why = skin_install();
  return why;
}
const char *tfp_render_slot_contract(void) {
  Contract c;
  return contract(&c);
}
/* The hook is where it was put, on the same tables (host:114-122 slot_owned). */
static bool slot_owned(void) {
  uint64_t root = 0, application = 0, current = 0;
  return hook.slot && tfp_win_read(tfp_win_game() + FP_API_ROOT, &root, 8) && root == tfp_win_exe() + B_EXE_ROOT &&
         tfp_win_read(root + L_ROOT_APPLICATION, &application, 8) && application + L_APPLICATION_RENDER == hook.slot &&
         tfp_win_read(hook.slot, &current, 8) && current == thunk_address();
}

/* ---- the slot ---- */
const char *tfp_render_slot_install(void) {
  Contract c;
  uintptr_t found = 0;
  const char *why = contract(&c);
  if (why) return why;
  if (c.current == thunk_address()) { /* already in (this build put it there: nothing else knows the address) */
    hook.slot = c.slot, hook.original = c.original;
    const char *extra = extras_install();
    if (extra) return extra;
    if (rig_wanted && (extra = rig_install())) return extra;
    if (skin_wanted && (extra = skin_install())) return extra;
    if (apply_wanted && (extra = apply_install())) return extra; /* round 81: the lever only */
    tfp_write_point_reset(&wp, tfp_render_slot_point());
    InterlockedExchange(&armed, 1);
    return NULL;
  }
  hook.original = c.original; /* before the swap: a call can come through the hook at once */
  if (!fp_atomic_pointer((uintptr_t)c.slot, (uintptr_t)c.original, (uintptr_t)thunk_address(), &found) || found != c.original) {
    hook.refused = 1;
    return "the render slot changed hands while the hook was going in";
  }
  hook.slot = c.slot;
  const char *extra = extras_install();
  if (!extra && rig_wanted) extra = rig_install(); /* round 74 */
  if (!extra && skin_wanted) extra = skin_install();
  if (!extra && apply_wanted) extra = apply_install(); /* round 81: the lever only */
  if (extra) { /* all or none: the draw's slot comes out again */
    extras_restore();
    tfp_render_slot_restore();
    return extra;
  }
  tfp_write_point_reset(&wp, tfp_render_slot_point());
  InterlockedExchange(&armed, 1);
  return NULL;
}
unsigned tfp_render_slot_restore(void) {
  uintptr_t found = 0;
  unsigned restored = 0;
  InterlockedExchange(&armed, 0);
  restored += extras_restore();
  if (!hook.slot) return restored;
  if (fp_atomic_pointer((uintptr_t)hook.slot, (uintptr_t)thunk_address(), (uintptr_t)hook.original, &found) && found == thunk_address()) restored++;
  hook.slot = 0; /* whatever is there now is not this mod's */
  return restored;
}
bool tfp_render_slot_remove(void) {
  tfp_render_slot_restore();
  return true;
}
bool tfp_render_slot_installed(void) { return hook.slot != 0; }
bool tfp_render_slot_idle(void) { return InterlockedCompareExchange(&inflight, 0, 0) == 0; }
const TfpWinHook *tfp_render_slot_hook(void) {
  hook.calls = (uint32_t)InterlockedCompareExchange(&calls, 0, 0);
  return &hook;
}
void tfp_render_slot_tick(void) {
  tfp_arm_drive_crouch_restore(0);
  crouch_world = 0;
  tick_ms = GetTickCount64();
  InterlockedExchange(&tick_thread, (LONG)GetCurrentThreadId());
}

/* Round 81's check: the game thread's primary draws, entry to entry (src/hook_cost.h), for the Cost line. */
static TfpFrameTimes frame_times;
static LONG64 frame_last;
static void frame_time(void) {
  LARGE_INTEGER now, rate;
  QueryPerformanceCounter(&now), QueryPerformanceFrequency(&rate);
  if (frame_last && now.QuadPart > frame_last) tfp_frame_times_add(&frame_times, (uint64_t)(now.QuadPart - frame_last), (uint64_t)((double)rate.QuadPart * TFP_FRAME_SLOW_MS / 1000.0));
  frame_last = now.QuadPart;
}
void tfp_render_slot_frame_line(char *out, size_t size) {
  LARGE_INTEGER rate;
  QueryPerformanceFrequency(&rate);
  tfp_frame_times_line(out, size, &frame_times, (double)rate.QuadPart);
  tfp_frame_times_take(&frame_times);
}
/* Round 81's check: the skin copy hook's cost in the second since the last call (tick); frames: the primary draws in it. The
 * counter's rate is measured against QPC between calls. */
void tfp_render_slot_hook_cost_line(char *out, size_t size, uint64_t frames) {
  static TfpHookCostTotals before;
  static uint64_t tsc_before;
  static LONG64 qpc_before;
  TfpHookCostTotals now;
  LARGE_INTEGER q, rate;
  const uint64_t tsc = __rdtsc();
  QueryPerformanceCounter(&q), QueryPerformanceFrequency(&rate);
  const double seconds = qpc_before && rate.QuadPart ? (double)(q.QuadPart - qpc_before) / (double)rate.QuadPart : 0;
  const double ticks_us = seconds > 0.2 && tsc > tsc_before ? (double)(tsc - tsc_before) / (seconds * 1e6) : 0;
  tfp_hook_cost_sum(skin_cost, (uint32_t)InterlockedCompareExchange(&tick_thread, 0, 0), (uint64_t)InterlockedCompareExchange64(&skin_cost_shared_calls, 0, 0),
                    (uint64_t)InterlockedCompareExchange64(&skin_cost_shared_own, 0, 0), &now);
  tfp_hook_cost_line(out, size, skin_hooked, &now, &before, ticks_us, frames);
  before = now, tsc_before = tsc, qpc_before = q.QuadPart;
}

static bool render_camera_pointer(uint64_t at, uint64_t *value) {
  return tfp_win_read(at, value, sizeof *value) && *value >= 65536;
}

static uint64_t render_camera_object(uint64_t world, uint64_t camera, uint64_t graph) {
  const uint64_t exe = tfp_win_exe();
  uint64_t app, manager, table, game_scene, render = 0, owner, sparse, slots, object, vtable;
  uint32_t rows, mask, mapped, kind, render_graph, host_graph, camera_id;
  if (!render_camera_pointer(exe + 0x1a10208, &app) || !render_camera_pointer(app + 0x338, &manager) ||
      !render_camera_pointer(manager + 0x1490, &table) || !tfp_win_read(manager + 0x1488, &rows, 4) ||
      !rows || rows > 64 || !render_camera_pointer(world + 0x2301f8, &game_scene) ||
      !tfp_win_read(camera + 4, &camera_id, 4) || camera_id == UINT32_MAX) return 0;
  for (uint32_t i = 0; i < rows; ++i) {
    const uint64_t at = table + 32u*i;
    uint64_t row_world, row_scene;
    if (!tfp_win_read(at, &row_world, 8)) return 0;
    if (row_world != world) continue;
    if (render || !render_camera_pointer(at + 8, &render) || !render_camera_pointer(at + 16, &row_scene) ||
        row_scene != game_scene) return 0;
  }
  if (!render || !render_camera_pointer(render + 0x150, &owner) || !tfp_win_read(owner + 0x40, &mask, 4) ||
      !mask || mask > 0x3fffff || (mask & (mask + 1)) ||
      !render_camera_pointer(render + 0x1c0, &sparse) ||
      !tfp_win_read(sparse + 4u*(camera_id & mask), &mapped, 4) || mapped > mask ||
      !render_camera_pointer(render + 0x170, &slots) || !render_camera_pointer(slots + 8u*mapped, &object) ||
      !render_camera_pointer(object, &vtable) || vtable != exe + 0x166aa70 ||
      !tfp_win_read(object + 8, &kind, 4) || kind != 4 ||
      !tfp_win_read(object + 0x14, &render_graph, 4) ||
      !tfp_win_read(graph + 4, &host_graph, 4) || render_graph != host_graph) return 0;
  return object;
}

/* The renderer obtains the camera node from the packed graph, then
 * composes the camera's native local transform into that node. Carry a
 * submitted eye only into the update of that particular camera and
 * its matching native packet. */
enum {
  RENDER_CAMERA_UPDATE = 0x4cfe40,
  RENDER_CAMERA_CALL = 0x1ead16,
  RENDER_CAMERA_RETURN = RENDER_CAMERA_CALL + 5,
  RENDER_CAMERA_VTABLE = 0x166aa70,
  RENDER_CAMERA_NODE = 0x10,
  RENDER_CAMERA_GRAPH_ID = 0x14,
  RENDER_CAMERA_GRAPH = 0x18,
  RENDER_CAMERA_WORLD_POSE = 0xb8,
  RENDER_GRAPH_MATRICES = 0x18,
  RENDER_CAMERA_LOCAL_POSE = 0x238,
  RENDER_CAMERA_LOCAL_POS = 0x268,
};
typedef void (*RenderCameraUpdate)(void *, float, float, float);
typedef struct RenderCameraCarry {
  uint64_t object, graph, frame, time;
  uint32_t graph_id;
  float raw[3], held[3];
  float raw_axes[12], held_axes[12];
  bool rotation_held;
} RenderCameraCarry;
typedef struct RenderCameraWrite {
  float raw[16], held[16];
  bool position, rotation;
} RenderCameraWrite;
/* The loader retains the address of the original slot for hook chaining. */
static void *render_camera_original;
static volatile LONG64 render_camera_offer_frame;
static SRWLOCK render_camera_lock = SRWLOCK_INIT;
static SRWLOCK render_camera_update_lock = SRWLOCK_INIT;
static RenderCameraCarry render_camera_carry[2];
enum { RC_PUBLISHED, RC_CONSUMED, RC_RESTORED, RC_DIFFERENT, RC_FAULT, RC_BUSY, RC_COUNTS };
static volatile LONG render_camera_stats[RC_COUNTS];

static void render_camera_rebase_turn(const RenderCameraCarry *carry, TfpCameraDrawEntry *entry) {
  if (!entry->rotation_held) return;
  const uint64_t object = carry->object;
  float rendered[16], verify[16];
  uint64_t graph, table;
  uint32_t graph_id;
  /* During submission this is the camera composed by the preceding
   * renderer update. Require a coherent read of that same camera. */
  if (tfp_win_read(object + RENDER_CAMERA_WORLD_POSE, rendered, sizeof rendered) &&
      tfp_win_read(object + RENDER_CAMERA_WORLD_POSE, verify, sizeof verify) &&
      memcmp(rendered, verify, sizeof rendered) == 0 && rendered[15] == 1.0f &&
      tfp_win_read(object, &table, sizeof table) && table == tfp_win_exe() + RENDER_CAMERA_VTABLE &&
      tfp_win_read(object + RENDER_CAMERA_GRAPH, &graph, sizeof graph) && graph == carry->graph &&
      tfp_win_read(object + RENDER_CAMERA_GRAPH_ID, &graph_id, sizeof graph_id) && graph_id == carry->graph_id)
    tfp_camera_draw_entry_rebase_turn(entry, rendered);
}

static void render_camera_offer(TfpCameraDrawEntry *entry) {
  if (!render_camera_original) return;
  RenderCameraCarry carry = {0};
  carry.object = render_camera_object(entry->world, entry->camera, entry->graph);
  if (!carry.object || !tfp_win_read(carry.object + RENDER_CAMERA_GRAPH, &carry.graph, 8) || !carry.graph ||
      !tfp_win_read(entry->graph + 4, &carry.graph_id, 4)) return;
  render_camera_rebase_turn(&carry, entry);
  carry.frame = (uint64_t)InterlockedCompareExchange64(&skin_frame, 0, 0);
  carry.time = GetTickCount64();
  memcpy(carry.raw, entry->raw, sizeof carry.raw);
  memcpy(carry.held, entry->held, sizeof carry.held);
  carry.rotation_held = entry->rotation_held;
  if (carry.rotation_held) {
    memcpy(carry.raw_axes, entry->raw_axes, sizeof carry.raw_axes);
    memcpy(carry.held_axes, entry->held_axes, sizeof carry.held_axes);
  }
  AcquireSRWLockExclusive(&render_camera_lock);
  render_camera_carry[carry.frame & 1] = carry;
  InterlockedExchange64(&render_camera_offer_frame, (LONG64)carry.frame);
  InterlockedIncrement(&render_camera_stats[RC_PUBLISHED]);
  ReleaseSRWLockExclusive(&render_camera_lock);
}

static bool render_camera_same_axes(const float *a, const float *b) {
  for (unsigned axis = 0; axis < 3; ++axis)
    if (memcmp(a + axis*4, b + axis*4, 3*sizeof *a)) return false;
  return true;
}

static bool render_camera_pose(void *camera, RenderCameraWrite *write) {
  const uint8_t *object = camera;
  uint64_t table, graph, matrices;
  uint32_t kind, node, graph_id;
  float packed[12];
  memcpy(&table, object, 8);
  memcpy(&kind, object+8, 4);
  memcpy(&node, object+RENDER_CAMERA_NODE, 4);
  memcpy(&graph_id, object+RENDER_CAMERA_GRAPH_ID, 4);
  memcpy(&graph, object+RENDER_CAMERA_GRAPH, 8);
  if (table != tfp_win_exe() + RENDER_CAMERA_VTABLE || kind != 4 || node != 0 || !graph) return false;
  memcpy(&matrices, (const uint8_t *)(uintptr_t)graph + RENDER_GRAPH_MATRICES, 8);
  if (!matrices) return false;
  memcpy(packed, (const void *)(uintptr_t)matrices, sizeof packed);
  float eye[3];
  TfpGraftMatrix packed_pose = {0};
  packed_pose.values[15] = 1;
  for (unsigned row = 0; row < 3; ++row) {
    eye[row] = packed[4*row + 3];
    for (unsigned col = 0; col < 4; ++col)
      packed_pose.values[4*col + row] = packed[4*row + col];
  }
  if (!tfp_graft_rigid(&packed_pose)) return false;

  const uint64_t frame = (uint64_t)InterlockedCompareExchange64(&skin_frame, 0, 0);
  const uint64_t time = GetTickCount64();
  RenderCameraCarry carry = {0};
  bool found = false;
  AcquireSRWLockExclusive(&render_camera_lock);
  for (unsigned i = 0; i < 2 && !found; ++i) {
    RenderCameraCarry *slot = &render_camera_carry[(frame - i) & 1];
    if (slot->object != (uint64_t)(uintptr_t)camera || slot->graph != graph || slot->graph_id != graph_id ||
        slot->frame != frame - i || time < slot->time || time - slot->time > 55) continue;
    const bool needs_rotation = slot->rotation_held && render_camera_same_axes(slot->raw_axes, packed_pose.values);
    if (memcmp(slot->raw, eye, sizeof eye) && (!needs_rotation || memcmp(slot->held, eye, sizeof eye))) {
      InterlockedIncrement(&render_camera_stats[RC_DIFFERENT]);
      continue;
    }
    carry = *slot;
    slot->object = 0;
    found = true;
  }
  ReleaseSRWLockExclusive(&render_camera_lock);
  if (!found) return false;

  write->position = memcmp(carry.raw, eye, sizeof eye) == 0;
  const bool needs_rotation = carry.rotation_held && render_camera_same_axes(carry.raw_axes, packed_pose.values);
  if (needs_rotation) {
    TfpQ raw, held, local;
    memcpy(write->raw, object+RENDER_CAMERA_LOCAL_POSE, sizeof write->raw);
    memcpy(write->held, write->raw, sizeof write->held);
    if (tfp_matrix_q(packed_pose.values, &raw) && tfp_matrix_q(carry.held_axes, &held)
        && tfp_matrix_q(write->raw, &local)) {
      /* Put the corrected node ahead of the camera's own local rotation. */
      const TfpQ delta = tfp_q_mul(tfp_q_inv(tfp_q_normalised(raw)), held);
      const TfpQ rotated = tfp_q_normalised(tfp_q_mul(delta, local));
      if (tfp_q_valid(rotated)) {
        tfp_q_write_axes(rotated, write->held);
        write->rotation = true;
      }
    }
  }
  if (write->position) {
    memcpy(write->raw+12, object+RENDER_CAMERA_LOCAL_POS, sizeof carry.raw);
    for (unsigned axis = 0; axis < 3; ++axis) {
      float held = write->raw[12+axis];
      for (unsigned row = 0; row < 3; ++row)
        held += packed[4*row + axis]*(carry.held[row] - eye[row]);
      if (!isfinite(held)) return false;
      write->held[12+axis] = held;
    }
  }
  if (write->rotation)
    memcpy((uint8_t *)camera+RENDER_CAMERA_LOCAL_POSE, write->held, 15*sizeof(float));
  else if (write->position)
    memcpy((uint8_t *)camera+RENDER_CAMERA_LOCAL_POS, write->held+12, sizeof carry.held);
  return write->position || write->rotation;
}

static __declspec(noinline) void render_camera_detour(void *camera, float width, float height, float aspect) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress();
  const RenderCameraUpdate original = (RenderCameraUpdate)(uintptr_t)render_camera_original;
  const uint64_t offered = (uint64_t)InterlockedCompareExchange64(&render_camera_offer_frame, 0, 0);
  const uint64_t frame = (uint64_t)InterlockedCompareExchange64(&skin_frame, 0, 0);
  if (!offered || frame < offered || frame - offered > 1 ||
      !camera || from != tfp_win_exe() + RENDER_CAMERA_RETURN || !InterlockedCompareExchange(&armed, 0, 0)) {
    original(camera, width, height, aspect);
    return;
  }
  RenderCameraWrite write = {0};
  bool changed = false;
  /* The renderer can finish the previous update while the game submits
   * the next eye. The packet lock only protects copying that submission. */
  const bool locked = TryAcquireSRWLockExclusive(&render_camera_update_lock);
  if (locked) {
    __try { changed = render_camera_pose(camera, &write); }
    __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&render_camera_stats[RC_FAULT]); }
    if (changed) InterlockedIncrement(&render_camera_stats[RC_CONSUMED]);
    else ReleaseSRWLockExclusive(&render_camera_update_lock);
  } else InterlockedIncrement(&render_camera_stats[RC_BUSY]);
  __try { original(camera, width, height, aspect); }
  __finally {
    if (changed) {
      __try {
        uint8_t *pose = (uint8_t *)camera + RENDER_CAMERA_LOCAL_POSE;
        uint8_t *position = (uint8_t *)camera + RENDER_CAMERA_LOCAL_POS;
        const bool same_axes = !write.rotation || !memcmp(pose, write.held, 12*sizeof(float));
        const bool same_position = !write.position || !memcmp(position, write.held+12, 3*sizeof(float));
        if (write.rotation && same_axes) memcpy(pose, write.raw, 12*sizeof(float));
        if (write.position && same_position) memcpy(position, write.raw+12, 3*sizeof(float));
        if (same_axes && same_position) InterlockedIncrement(&render_camera_stats[RC_RESTORED]);
      } __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&render_camera_stats[RC_FAULT]); }
      ReleaseSRWLockExclusive(&render_camera_update_lock);
    }
  }
}

bool tfp_render_slot_render_camera_hooked(void) { return render_camera_original != NULL; }
void tfp_render_slot_render_camera_totals(unsigned out[6]) {
  for (unsigned i = 0; i < RC_COUNTS; ++i)
    out[i] = (unsigned)InterlockedCompareExchange(&render_camera_stats[i], 0, 0);
}

const char *tfp_render_slot_start_render_camera(HfMod *mod) {
  static const uint8_t entry[] = {0x48,0x8b,0xc4,0x55,0x53,0x48,0x8d,0xa8,0xf8,0xfe,0xff,0xff,
                                  0x48,0x81,0xec,0xf8,0x01,0x00,0x00};
  static const uint8_t call[] = {0xe8,0x25,0x51,0x2e,0x00,0x83,0xbe,0x30,0x01,0x00,0x00,0x00};
  const uintptr_t exe = tfp_win_exe(), function = exe + RENDER_CAMERA_UPDATE, caller = exe + RENDER_CAMERA_CALL;
  uint8_t saved[sizeof entry], live[sizeof entry], site[sizeof call], live_site[sizeof call];
  if (!hf || !hf->hook || !hf->read_code || !mod || !exe ||
      !tfp_win_executable(function) || !tfp_win_executable(caller) ||
      hf->read_code(function, saved, sizeof saved) || hf->read(function, live, sizeof live) ||
      hf->read_code(caller, site, sizeof site) || hf->read(caller, live_site, sizeof live_site) ||
      memcmp(saved, entry, sizeof entry) || memcmp(live, entry, sizeof entry) ||
      memcmp(site, call, sizeof call) || memcmp(live_site, call, sizeof call))
    return "renderer camera update does not match build 25480438";
  if (hf->hook(mod, function, (void *)render_camera_detour, &render_camera_original) || !render_camera_original)
    return "HellForge refused the renderer camera update hook";
  return NULL;
}

/* ---- the function in the slot (host:364-429) ---- */
static __declspec(noinline) void render_thunk(void *world, void *camera, void *viewport, const float *optional4, void *opaque5, const void *opaque6,
                                              uint32_t opaque7, uint32_t opaque8) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress();
  const RenderWorld original = (RenderWorld)(uintptr_t)hook.original; /* set before the slot ever held this function */
  bool acted = false, eye_held = false;
  bool swap_exit = false;
  bool restore_visibility = false;
  bool restore_crouch = false;
  TfpCameraDrawEntry eye;
  TfpWritePointDraw drawn = {false, false, false};
  InterlockedIncrement(&inflight);
  InterlockedIncrement(&calls);
  if (from == tfp_win_game() + B_GAME_PRIMARY_RETURN && InterlockedCompareExchange(&armed, 0, 0)) {
    const ULONGLONG now = GetTickCount64(), ticked = tick_ms;
    const bool game_thread = (LONG)GetCurrentThreadId() == InterlockedCompareExchange(&tick_thread, 0, 0) && ticked && now >= ticked &&
                             now - ticked <= TICK_MAX_AGE_MS;
    if (!hook.first_thread) hook.first_return = from, hook.first_thread = GetCurrentThreadId();
    if (!game_thread) {
      InterlockedIncrement(&miss_off_thread);
      tfp_arm_drive_render((uint64_t)(uintptr_t)world, false); /* counted as a refusal; nothing read or written */
    } else if (!depth && slot_owned()) {
      frame_time(); /* round 81's check */
      depth = 1;
      stamp(3);
      const uint64_t render_world = (uint64_t)(uintptr_t)world;
      const uint64_t render_camera = (uint64_t)(uintptr_t)camera;
      restore_crouch = crouch_world == render_world && render_world != 0;
      if (restore_crouch) crouch_world = 0;
      const uint32_t hidden = visibility_probe ? visibility_probe(render_world, false) : 0;
      restore_visibility = visibility_restore && visibility_pending && visibility_pending();
      const uint32_t swap_body = prepared_world == render_world && hidden == prepared_body ? hidden : 0;
      prepared_body = 0;
      prepared_world = 0;
      tfp_copy_watch_point(TFP_CW_DRAW);
      tfp_write_point_set(&wp, tfp_render_slot_point());
      drawn = tfp_write_point_draw_begin(&wp, (uint64_t)(uintptr_t)world, &drive_ops);
      swap_exit = swap_body && tfp_camera_draw_swap_exit_begin(render_world, render_camera, swap_body, &eye);
      if (swap_exit) {
        eye_held = true;
        ++swap_exits;
      } else if (camera_entry_enabled && tfp_camera_draw_entry_begin(render_world, render_camera, &eye)) {
        eye_held = true;
        ++camera_entries;
      }
      if (eye_held) render_camera_offer(&eye);
      if (camera_probe) camera_probe((uint64_t)(uintptr_t)world, (uint64_t)(uintptr_t)camera);
      InterlockedIncrement(&miss_draws);
      if (drawn.missed) InterlockedIncrement(&miss_missed);
      acted = drawn.acted;
      if (!acted && !eye_held && !restore_visibility && !restore_crouch) depth = 0;
    }
  }
  /* An exception of the engine's own passes through; the game's values still go back and the count still comes down. */
  __try {
    original(world, camera, viewport, optional4, opaque5, opaque6, opaque7, opaque8);
  } __finally {
    /* round 67: the probe's last point, the hand as the draw left it (reads only); then the game's values go back */
    if (acted) stamp(4), tfp_copy_watch_point(TFP_CW_DRAW_RETURN);
    if (acted && apply_wanted && skin_hooked && InterlockedCompareExchange(&skin_on, 0, 0)) skin_probe_frame(0, true); /* round 81 (lever) */
    if (from == tfp_win_game() + B_GAME_PRIMARY_RETURN) InterlockedIncrement64(&skin_frame); /* round 74: the next frame's messages */
    if (eye_held && tfp_camera_draw_entry_end(&eye)) {
      if (swap_exit) ++swap_exit_restores;
      else ++camera_entry_restores;
    }
    tfp_write_point_draw_end(&wp, &drawn, &drive_ops);
    if (restore_visibility) visibility_restore();
    if (restore_crouch) tfp_arm_drive_crouch_restore((uint64_t)(uintptr_t)world);
    if (acted || eye_held || restore_visibility || restore_crouch) depth = 0;
    InterlockedDecrement(&inflight);
  }
}

/* ---- round 69: the extra slots' functions ---- */
static bool game_thread_now(void) {
  const ULONGLONG now = GetTickCount64(), ticked = tick_ms;
  return (LONG)GetCurrentThreadId() == InterlockedCompareExchange(&tick_thread, 0, 0) && ticked && now >= ticked && now - ticked <= TICK_MAX_AGE_MS;
}
/* The drive at an earlier point of the frame (game thread, its own call site; src/write_point.h runs it at the chosen point). */
static void write_point(int i, uint64_t world) {
  if (!InterlockedCompareExchange(&armed, 0, 0)) return;
  if (depth || !game_thread_now() || !slot_owned()) {
    if ((unsigned)i + 1 == tfp_render_slot_point()) InterlockedIncrement(&miss_refused); /* round 71: the chosen point refused */
    return;
  }
  depth = 1;
  if (i < 3) stamp(i); /* round 73: the main update's end is not one of the Timing line's points */
  if (i == TFP_WRITE_POINT_SCENE - 1) {
    if (return_collar_scene) return_collar_scene(world);
    skin_carry_scene(world);
  }
  if (i == 2 && visibility_probe) {
    prepared_world = world;
    prepared_body = visibility_probe(world, true);
  }
  tfp_write_point_set(&wp, tfp_render_slot_point());
  tfp_write_point_early(&wp, (unsigned)i + 1, world, &drive_ops);
  if (i == TFP_WRITE_POINT_PREPARE - 1) {
    if (wp.point == TFP_WRITE_POINT_PREPARE && InterlockedCompareExchange(&carry_trial_active, 0, 0))
      carry_prepared_skin = tfp_arm_drive_skin_pose();
    crouch_world = tfp_arm_drive_crouch_prepare(world, GetTickCount64()) ? world : 0;
  }
  depth = 0;
}
typedef void (*WorldDt)(void *, float, void *, void *);   /* update_animations (world, dt, r8, r9) */
typedef void (*WorldDt2)(void *, float);                   /* update_scene (world, dt) */
typedef void (*WorldOnly)(void *);                         /* render preparation (world) */
static __declspec(noinline) void anim_thunk(void *world, float dt, void *r8, void *r9) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress();
  InterlockedIncrement(&inflight);
  __try {
    ((WorldDt)(uintptr_t)extras[0].original)(world, dt, r8, r9);
    if (from == tfp_win_game() + extras[0].return_game) tfp_copy_watch_point(TFP_CW_ANIM_RETURN), write_point(0, (uint64_t)(uintptr_t)world);
  } __finally { InterlockedDecrement(&inflight); }
}
static __declspec(noinline) void scene_thunk(void *world, float dt) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress();
  InterlockedIncrement(&inflight);
  __try {
    if (from == tfp_win_game() + extras[1].return_game) tfp_copy_watch_point(TFP_CW_SCENE), write_point(1, (uint64_t)(uintptr_t)world);
    ((WorldDt2)(uintptr_t)extras[1].original)(world, dt);
  } __finally { InterlockedDecrement(&inflight); }
}
static volatile LONG wait_us; /* round 73 lever: tfp_render_slot_set_wait_us */
void tfp_render_slot_set_wait_us(unsigned us) { InterlockedExchange(&wait_us, (LONG)(us > 5000 ? 5000 : us)); }
static void wait_before_write(void) {
  const LONG us = InterlockedCompareExchange(&wait_us, 0, 0);
  if (us <= 0 || tfp_render_slot_point() != TFP_WRITE_POINT_PREPARE || !game_thread_now()) return;
  LARGE_INTEGER rate, t0, t;
  QueryPerformanceFrequency(&rate), QueryPerformanceCounter(&t0);
  const LONG64 until = t0.QuadPart + rate.QuadPart * us / 1000000;
  do { SwitchToThread(); QueryPerformanceCounter(&t); } while (t.QuadPart < until);
}
static __declspec(noinline) void prepare_thunk(void *world) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress();
  const bool primary = from == tfp_win_game() + extras[2].return_game;
  const bool own_skin = primary && game_thread_now();
  InterlockedIncrement(&inflight);
  __try {
    if (primary) tfp_copy_watch_point(TFP_CW_PREPARE), wait_before_write(), write_point(2, (uint64_t)(uintptr_t)world);
    ((WorldOnly)(uintptr_t)extras[2].original)(world);
  } __finally {
    if (own_skin) carry_prepared_skin = NULL;
    InterlockedDecrement(&inflight);
  }
}
/* round 73: the main update's end (WorldAPI +0x30, world only); this mod acts once it has returned */
static __declspec(noinline) void end_thunk(void *world) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress();
  const bool main_end = from == tfp_win_game() + extras[3].return_game;
  InterlockedIncrement(&inflight);
  __try {
    /* END_BEFORE: before it is forwarded (after the first-person rig's update 0x127a420 at game+0xab6f11) */
    if (main_end) tfp_copy_watch_point(TFP_CW_END_ENTRY);
    if (main_end && tfp_render_slot_point() == TFP_WRITE_POINT_END_BEFORE) write_point(TFP_WRITE_POINT_END_BEFORE - 1, (uint64_t)(uintptr_t)world);
    ((WorldOnly)(uintptr_t)extras[3].original)(world);
    if (main_end) tfp_copy_watch_point(TFP_CW_END_RETURN), write_point(3, (uint64_t)(uintptr_t)world);
  } __finally { InterlockedDecrement(&inflight); }
}
/* round 74: the first-person rig's update (0x127a420), hooked through HellForge; acts once its call at game+0xab6f11 has
 * returned (src/rig_hook.h tfp_rig_hook_acts). RCX, XMM1 (dt), R8 and R9 are forwarded; RDX is not set by any caller. */
typedef uint64_t (*RigUpdate)(void *, float, void *, void *);
static __declspec(noinline) uint64_t rig_detour(void *self, float dt, void *r8, void *r9) {
  const uint64_t from = (uint64_t)(uintptr_t)_ReturnAddress(), game = tfp_win_game();
  uint64_t result = 0;
  const bool ours = from == game + TFP_RIG_HOOK_RETURN;
  InterlockedIncrement(&inflight);
  __try {
    if (ours) tfp_copy_watch_point(TFP_CW_RIG_ENTRY);
    result = ((RigUpdate)(uintptr_t)rig_original)(self, dt, r8, r9);
    if (ours) {
      uint64_t state = 0, world = 0;
      tfp_copy_watch_point(TFP_CW_RIG_RETURN);
      if (tfp_win_read(game + TFP_RIG_HOOK_STATE, &state, 8) &&
          tfp_rig_hook_acts(game, from, (uint64_t)(uintptr_t)self, state, game_thread_now(), InterlockedCompareExchange(&armed, 0, 0) != 0) &&
          tfp_win_read(state + TFP_RIG_HOOK_WORLD, &world, 8) && world)
        write_point(TFP_WRITE_POINT_RIG - 1, world);
      else if (tfp_render_slot_point() == TFP_WRITE_POINT_RIG && InterlockedCompareExchange(&armed, 0, 0)) InterlockedIncrement(&miss_refused);
    }
  } __finally { InterlockedDecrement(&inflight); }
  return result;
}
static uint64_t extra_thunk_address(int which) {
  return which == 0 ? (uint64_t)(uintptr_t)anim_thunk : which == 1 ? (uint64_t)(uintptr_t)scene_thunk
       : which == 2 ? (uint64_t)(uintptr_t)prepare_thunk : (uint64_t)(uintptr_t)end_thunk;
}

/* The arm drive's own time inside the primary draw since the last call: frames measured, mean and largest in
 * microseconds. Read and reset by the tick (the game thread, the same thread the wrapper measures on). */
void tfp_render_slot_misses(uint64_t *draws, uint64_t *missed, uint64_t *refused, uint64_t *off_thread) {
  *draws = (uint64_t)InterlockedExchange(&miss_draws, 0), *missed = (uint64_t)InterlockedExchange(&miss_missed, 0);
  *refused = (uint64_t)InterlockedExchange(&miss_refused, 0), *off_thread = (uint64_t)InterlockedExchange(&miss_off_thread, 0);
}
void tfp_render_slot_timing(double mean_us[4], double max_us[4]) {
  LARGE_INTEGER rate;
  QueryPerformanceFrequency(&rate);
  const double us = rate.QuadPart ? 1e6 / (double)rate.QuadPart : 0;
  for (int i = 0; i < 4; i++) {
    mean_us[i] = gap_count[i] ? (double)gap_sum[i] * us / (double)gap_count[i] : -1, max_us[i] = (double)gap_max[i] * us;
    gap_sum[i] = gap_max[i] = gap_count[i] = 0;
  }
}
void tfp_render_slot_cost(uint64_t *frames, double *mean_us, double *max_us) {
  LARGE_INTEGER rate;
  QueryPerformanceFrequency(&rate);
  const double us = rate.QuadPart ? 1e6 / (double)rate.QuadPart : 0;
  *frames = (uint64_t)cost_count, *mean_us = cost_count ? (double)cost_total * us / (double)cost_count : 0, *max_us = (double)cost_max * us;
  cost_total = cost_max = 0, cost_count = 0;
}

/* ---- the arm drive's host ---- */
typedef void (*SetLocal)(uint32_t, uint32_t, const TfpGraftLocal *); /* the retired FpcSetUnitPose */
typedef void (*UpdateUnit)(void *, uint32_t);                        /* the retired FpcUpdateUnit */
static __declspec(noinline) void call_set_local(uint64_t function, uint32_t unit, uint32_t node, const TfpGraftLocal *local) {
  ((SetLocal)(uintptr_t)function)(unit, node, local);
}
static __declspec(noinline) void call_update_unit(uint64_t function, uint64_t world, uint32_t unit) {
  ((UpdateUnit)(uintptr_t)function)((void *)(uintptr_t)world, unit);
}
/* Called through volatile pointers so the compiler keeps the calls inside their __try (src/slot_atomic.c). */
static void (*volatile set_local_dispatch)(uint64_t, uint32_t, uint32_t, const TfpGraftLocal *) = call_set_local;
static void (*volatile update_unit_dispatch)(uint64_t, uint64_t, uint32_t) = call_update_unit;
static bool host_read(void *user, uintptr_t at, void *out, size_t size) { (void)user; return tfp_win_read(at, out, size); }
static bool host_executable(void *user, uint64_t at) { (void)user; return tfp_win_executable(at); }
static bool host_set_local(void *user, uint64_t function, uint32_t unit, uint32_t node, const TfpGraftLocal *local) {
  (void)user;
  __try { set_local_dispatch(function, unit, node, local); return true; }
  __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool host_update_unit(void *user, uint64_t function, uint64_t world, uint32_t unit) {
  (void)user;
  __try { update_unit_dispatch(function, world, unit); return true; }
  __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static uintptr_t host_projectile_record(uint64_t resource) {
  uint32_t stride = 0;
  const uintptr_t record = hf->component_record("ProjectileWeaponComponentData", resource, &stride);
  return stride == sizeof(HfProjectileWeapon) ? record : 0;
}
static double host_draw_clock_ms(void) {
  static LARGE_INTEGER frequency;
  LARGE_INTEGER now;
  if ((!frequency.QuadPart && !QueryPerformanceFrequency(&frequency)) ||
      !QueryPerformanceCounter(&now)) return 0;
  return (double)now.QuadPart * 1000.0 / (double)frequency.QuadPart;
}
void tfp_render_slot_setup(const HfApi *api) {
  TfpArmDriveHost host;
  hf = api;
  memset(&host, 0, sizeof host);
  host.memory.read = host_read, host.memory.game = (uintptr_t)tfp_win_game(), host.memory.exe = (uintptr_t)tfp_win_exe();
  host.memory.fields = tfp_win_fields(); /* src/entity_fields.h, read from the game's code at start */
  host.executable = host_executable, host.set_local = host_set_local, host.update_unit = host_update_unit;
  host.camera_sample = tfp_camera_draw_sample;
  if (api->component_record) host.projectile_record = host_projectile_record;
  host.draw_clock_ms = host_draw_clock_ms;
  tfp_arm_drive_set_host(&host);
}
