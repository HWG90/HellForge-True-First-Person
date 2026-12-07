/* The feel build's engine half: head visibility with its model shadow source, the sleeves
 * (arm pieces) and the hand grips, bound to the game's own script functions.
 *
 *   tfp_runtime.c -> TfpRtHost -> wire_engine.c -> head_visibility.c, model_shadow_source.c,
 *                                                  arm_pieces.c, grip_hand.c
 *                                               -> TfpWireEngineApi: the lua51.dll bridge (src/engine.h)
 *                                               -> TfpWireEngineMemory: the backend's readers
 *
 * Nothing here is Windows: the bridge comes in as a table of functions (src/wire_win_engine.c fills
 * it from src/engine.c; tests/wire_engine_test.c from a scripted engine). Every engine function a
 * module uses is resolved and compared with this build's own C function before the module may run
 * (tfp_wire_engine_functions), and a set of read-only checks runs once in the game before a module
 * is allowed to write (work/feel-doc/engine.md, arms.md). Until then, and after a refusal, the
 * module's host pointers give the "off" answers of wire_off.c.
 *
 * Calls come from the game-thread tick only, inside the tick's eng_temp_begin / eng_temp_end. */
#ifndef TFP_WIRE_ENGINE_H
#define TFP_WIRE_ENGINE_H
#include "wire.h"
#include "engine_iface.h"
#include "arm_engine_iface.h"
#include "head_log.h"
#include "head_visibility.h"
#include <stdarg.h>

typedef int TfpEngRef; /* src/engine.h's EngRef: 0 is none */

/* src/engine.h, as a table. `call` takes eng_call's signatures. */
typedef struct TfpWireEngineApi {
  void *user;
  bool (*ready)(void *user);                              /* eng_ready */
  uint64_t (*generation)(void *user);                     /* eng_state_generation */
  const char *(*error)(void *user);                       /* eng_error */
  bool (*has)(void *user, const char *path);              /* eng_has */
  uintptr_t (*cfunction)(void *user, const char *path);   /* eng_cfunction: 0 when it is not a C function */
  bool (*call)(void *user, const char *path, const char *sig, va_list args); /* eng_callv */
  void (*unref)(void *user, TfpEngRef *ref);
  uintptr_t (*pointer)(void *user, TfpEngRef ref);        /* eng_pointer */
  int (*type)(void *user, TfpEngRef ref);                 /* eng_type: 1 boolean, 5 table, ... */
  bool (*boolean)(void *user, TfpEngRef ref, bool *out);  /* eng_toboolean */
  int (*len)(void *user, TfpEngRef table);                /* eng_len */
  bool (*index)(void *user, TfpEngRef table, int i, TfpEngRef *out);            /* eng_index */
  int (*userdata_array)(void *user, TfpEngRef table, uintptr_t *out, int max);  /* eng_userdata_array */
  double (*ticks)(void *user);                            /* GetTickCount64() / 1000: head visibility's clock */
  uint64_t (*exe)(void *user);                            /* base of helldivers2.exe; 0: not known yet */
} TfpWireEngineApi;

/* Game memory for the in-game checks and the modules' readers. NULL in tfp_wire_engine_bind: the
 * binder's backend (tfp_ops_read, tfp_ops_alignment_context). The tests give a scripted one. */
typedef struct TfpWireEngineMemory {
  void *user;
  bool (*read)(void *user, uint64_t at, void *out, size_t size);
  /* backend:_alignment_context{viewmodel=unit, avatar_owner=, avatar_index=}.object */
  bool (*object)(void *user, uint32_t unit, bool has_owner, uint64_t owner, bool has_index, uint32_t index, uint64_t *object,
                 char *why, size_t why_size);
} TfpWireEngineMemory;

typedef enum TfpWireEngineModule {
  TFP_WE_HEAD,     /* "head visibility" */
  TFP_WE_SHADOWS,  /* "model shadows" */
  TFP_WE_SLEEVES,  /* "arm pieces" */
  TFP_WE_GRIP,     /* "grip hand" */
  TFP_WE_MODULES
} TfpWireEngineModule;
typedef enum TfpWireEngineState {
  TFP_WE_WAITING,   /* the engine's Lua state is not caught yet: off answers */
  TFP_WE_RESOLVED,  /* every function is this build's; the in-game checks have not passed yet: off answers */
  TFP_WE_READY,     /* bound */
  TFP_WE_REFUSED    /* off for the session */
} TfpWireEngineState;
const char *tfp_wire_engine_module_name(TfpWireEngineModule module);

/* One engine function a module needs: its path under `stingray`, where this build's C body is
 * (exe + rva; 0: a constructor table, only its presence is asked) and the line of
 * docs/history/research-0.5.34/live-sdk-census-g1-9472b065.tsv that says so. */
typedef struct TfpWireEngineFunction { const char *path; uint32_t rva; uint16_t census; uint8_t modules; /* bit per module */ } TfpWireEngineFunction;
const TfpWireEngineFunction *tfp_wire_engine_functions(size_t *count);

/* After tfp_wire_init, before the runtime's on_enable. false: no memory for the modules (nothing
 * was bound; the off answers stay). `memory` may be NULL. */
bool tfp_wire_engine_bind(TfpWire *w, const TfpWireEngineApi *api, const TfpWireEngineMemory *memory);
/* First thing in every tick (inside the temp frame): notices the engine's Lua state arriving,
 * leaving or being replaced, resolves the functions and logs the Ready / Refused lines. */
void tfp_wire_engine_begin(TfpWire *w);
/* Once per tick after on_update: this frame's numbers for the session log. */
void tfp_wire_engine_frame(TfpWire *w);
/* Once a second while the mode is on: "head=active:3 sleeves=linked:8 grip=on corr=12
 * max=0.004m/1.2deg"; the accumulators start again. Returns the characters written. */
size_t tfp_wire_engine_second(TfpWire *w, char *out, size_t size);
/* For a live replace: bit 0 head visibility owns rows, bit 1 arm pieces are hung, bit 2 the grip hand
 * has written bones or hidden a hand. Reads only. */
unsigned tfp_wire_engine_held(const TfpWire *w);
TfpWireEngineState tfp_wire_engine_state(const TfpWire *w, TfpWireEngineModule module);
/* Beyond retail (the camera lock). `body` answers the reference of the body whose head the camera helper is
 * holding the head camera at while it is off foot (thrown, dead), or 0 (tfp_camera_lock_off_foot_body). For that
 * body head hiding takes the on-foot answer as yes, so the helmet, torso and shoulders stay hidden around the eye.
 * NULL (the default): retail's answers. Process-wide. */
void tfp_wire_engine_set_held_body(uint32_t (*body)(void));
/* Round 44. `body` answers the reference of the body whose eye the camera helper holds or lets go at the native view's
 * in a head-camera frame (tfp_camera_lock_eye_held_body), or 0. For that body Show torso waits (TfpHeadIo.eye_held).
 * NULL (the default): never. Process-wide. */
void tfp_wire_engine_set_eye_held(uint32_t (*body)(void));
/* Beyond retail (the camera lock; 0.6.0-feel.26). `lock` answers whether the camera lock is on. While it is, and the
 * game presents the controller's lease's own first-person request (kind 6, the lease's record, not seated), head
 * hiding stays on whatever the action flags say: a stim (mask 0x40) keeps that request for about 0.85 s, and the
 * rig's eye sits at the body's head for most of it. Only the head module's snapshots are touched (the flag it takes
 * for a vault and a high clamber). NULL (the default): retail's answers. Process-wide. */
void tfp_wire_engine_set_lock_view(bool (*lock)(void));
/* Round 38 (docs/design/specs/2026-11-25-exosuit-seat.md). `body` answers the reference of the body the camera lock
 * shows from an exosuit's seat, or is gliding out of one from (tfp_camera_lock_seat_body), or 0; `see_through` the
 * option "See through the exosuit cockpit". For that body head hiding hides the whole diver (TfpHeadIo.seat), and,
 * with the option on, the suit it sits in is found by guarded reads (src/cockpit_find.h: the body's link, else the
 * suit whose seat node is at the body's root; looked for at most every 60 frames while none is known) and seen
 * through (TfpHeadIo.cockpit). The body also counts as held off foot (tfp_wire_engine_set_held_body). Seat lines
 * are said on entering and leaving, and when a suit is found or lost. NULL (the default): never a seat. */
void tfp_wire_engine_set_seat(uint32_t (*body)(void), bool (*see_through)(void));
/* For the "Seat:" line: what head visibility and the suit search hold now. Reads only. false: the module is not bound. */
typedef struct TfpWireSeat {
  bool seat, see_through;            /* the head module's last update was a seat; the option */
  uint32_t body, suit;               /* the seated body; the suit found (0: none) */
  int how;                           /* src/cockpit_find.h TfpCockpitHow of the suit */
  float distance;                    /* its seat node from the body's root, m (inf: not measured) */
  uint32_t searches, looked, suits;  /* searches made since the seat began; units read and suits among them in the last */
  double hidden, limbs, cockpit;     /* rows head visibility owns: all, the limb slots, the suit's meshes */
  double gear;                       /* round 43: ... and units hung on the body */
} TfpWireSeat;
bool tfp_wire_engine_seat(const TfpWire *w, TfpWireSeat *out);
/* Rows head visibility hides now (its phase is "active"); 0: it hides nothing; -1: the module is not bound. Reads only. */
int tfp_wire_engine_head_hidden(const TfpWire *w);
/* For the "Head:" line (src/head_log.h): what head visibility owns after this tick's update and what that update saw
 * of the camera pass (TfpHeadWatch), with the camera kind of the snapshot the module took in it (0: it took none).
 * `view` is left false: the caller knows whether the view is on. false, and all of it zero: the module is not bound.
 * Reads the module's own numbers only; no engine call, no memory read. */
bool tfp_wire_engine_head_tick(const TfpWire *w, TfpHeadTick *out);
struct TfpHeadRenderWatch;
bool tfp_wire_engine_head_render_watch(const TfpWire *w, uint32_t body, uint64_t world,
                                      bool (*hide)(uint64_t setter, uint64_t mesh), struct TfpHeadRenderWatch *out);
const char *tfp_wire_engine_swap_sleeves_begin(const TfpWire *w, uint32_t body, uint64_t world, bool scoped_exit,
                                               TfpHeadCameraPass pass, TfpHeadSleeveMask *mask, bool *held_swap);
float tfp_wire_engine_return_collar(const TfpWire *w, uint64_t world, uint64_t now);
unsigned tfp_wire_engine_swap_sleeves_end(const TfpWire *w, TfpHeadCameraPass pass, TfpHeadSleeveMask *mask);

/* The 27 Vector3 / Quaternion / Matrix4x4 value functions, computed here on 32-bit floats with the
 * engine's conventions (Quaternion.multiply(second, first); Matrix4x4.multiply(a, b) is a, then b).
 * A Matrix4x4 is a rigid pose: the rotation in m[0..3], the position in m[4..6]. Only those 27
 * pointers of *engine are written. tests/run-wire-engine.sh replays the arm modules' vectors over
 * them (same value-maths checksums as retail's reference run). */
void tfp_wire_engine_maths(TfpArmEngine *engine);

/* ---- for tests/wire_engine_test.c: the pieces with logic of their own ---- */
/* The tables the modules get (filled once by bind; the pointers never change afterwards). */
const TfpEngineIface *tfp_wire_engine_head_iface(const TfpWire *w);
const TfpArmEngine *tfp_wire_engine_arm_iface(const TfpWire *w, TfpWireEngineModule module);
/* userdata_address of a handle: the number the retail host gives for the engine value. */
double tfp_wire_engine_address(const TfpWire *w, const void *handle);
/* The in-game checks, each logging its Check / Refused line through tfp_wire_say. */
/* Whose units: the fields of a snapshot the checks ask the backend with. */
typedef struct TfpWireEngineBody { uint32_t body, viewmodel, avatar_index; uint64_t avatar_owner; bool has_owner; } TfpWireEngineBody;
bool tfp_wire_engine_check_head(TfpWire *w, const TfpWireEngineBody *s);
/* A failed run of those checks does not end head visibility for the session: it is tried again every 120
 * frames, saying only the first failure and the pass. due: a run may be made now. checked: what a run found. */
bool tfp_wire_engine_head_due(TfpWire *w);
void tfp_wire_engine_head_checked(TfpWire *w, bool passed);
/* 1 passed, 0 refused, -1 cannot be judged yet (nothing hangs on the rig). `sleeves` / `grip`: each module's verdict. */
int tfp_wire_engine_check_arms(TfpWire *w, const TfpWireEngineBody *s, const TfpArmHandles *handles, bool *sleeves, bool *grip);
bool tfp_wire_engine_check_maths(TfpWire *w);
/* Round 57: the start-up breadcrumbs (src/start_trace.h) around each module's engine check (what: the module) and the maths
 * check (what: TFP_WE_MODULES). begin answering false skips that check this start: the module is refused. */
void tfp_wire_engine_set_start_steps(bool (*begin)(int what), void (*done)(int what));
/* Tests only: a module's state without its checks (which need a live player). */
void tfp_wire_engine_force(TfpWire *w, TfpWireEngineModule module, TfpWireEngineState state);
#endif
