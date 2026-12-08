/* See arm_drive.h. Build 25480438.
 *
 * Lifted from the retired First Person Controller (true-first-person-controller-body14-20261118), whose
 * versions 0.3.36 / 0.3.37 put the body's arm animation on this rig in the game and were accepted for
 * sprint, reload and inspection (its docs/VALIDATION.md). "graft:N" below is a line of its
 * src/native_arm_graft.h, "tree:N" of native_weapon_tree.h, "mount:N" of native_attachment_pose.h,
 * "view:N" of native_view.c, "source:N" of native_camera_source.h.
 *
 * One primary render, while switched on and the game's camera request for the local avatar is kind 6:
 *   1. prove the player, the body unit, the first-person rig unit, the gun on the rig's socket and the
 *      camera on the rig's eye, all in the world being rendered; prove the engine's setter and update;
 *   2. bind the joint map when nothing is bound or any of those units changed (never across a failed
 *      proof: every refusal drops the binding);
 *   3. read the rig's 63 local records; take the game's own value of each joint (graft_underlying);
 *      compute the 42 locals from the body's world matrices now (src/arm_graft.h);
 *   4. write each joint whose record differs, through the engine's setter (UnitAPI+0x60: the whole
 *      64-byte local record), then refresh the rig, the sleeve and glove units whose external parent
 *      array is this rig's, and the weapon's units, parents first;
 *   5. the caller forwards the render call.
 *
 * After the draw, the rule since round 13 (2026-11-24), restore_after_draw: the game's values are written
 * back right after every primary render (the retired mod's 0.3.46 path, graft:186-209, there only for
 * weapon draws and holsters). Why: the game's kind-6 evaluator seats the first-person eye by the rig's
 * weapon socket (node 8, joint 41 here; game+0x1287423 to 0x1287785: the socket is put at depth D before
 * the eye). A written socket left in the rig was what the evaluator read, so every move of the drawn arms
 * along the view moved the camera the other way: a melee 0.7 m in a frame, a backward dive, the aim fade,
 * the alignment's 150 ms ease, a reload. Proven in the game that day with the test switch
 * arms_live_restore.txt (docs/design/specs/2026-11-24-residual-jumps.md "Round 13"). The rig now holds
 * this mod's values only from the write to the end of the draw; whenever the game looks, it finds its own.
 * What that costs: one more write of the joints and a refresh per frame, and the gun is drawn where the
 * body's hand is while the game's update has it where the rig's own arms hold it (stats.draw.sock_m).
 *
 * The other behaviour, the retired mod's accepted one (0.3.36 / 0.3.37, graft:662-817 with graft.drawing
 * false) and this mod's default until round 13: nothing after the draw. The written values stay in the
 * rig; on the next frame each joint's game value is recovered by graft_underlying (the value saved before
 * the write where the record still holds what was written, the record itself where the game has written
 * since), and when the drive stops the game's values are written back once (graft_restore_graph,
 * graft:147-179). It is still here, behind the binder's test file arms_live_keep.txt, for the comparison
 * in the game. Under put-back graft_underlying finds the game's own record in every frame and returns it.
 *
 * What is not lifted: the per-action state machine (160 ms blends in and out, per-action profiles, the
 * resting-hip cache), the weapon draw and holster paths, and the evaluated-transform test of the two
 * attachments (view:373-402). The drive runs through the whole native view instead of per action.
 *
 * The alignment (0.3.37's, graft:293-303: the body's weapon socket made to land on the socket the rig shows) was
 * taken once, on the first driven frame of a binding. After a weapon swap that frame is in the middle of the draw,
 * and the offset between a hand on its way and the rig's resting socket stayed for the whole binding: the rifle
 * rested in another place after a swap than before it (0.6.0-feel.25, seen in the game). The retired mod never
 * aligned on such a frame: it aligned at an action's start against the hip pose it had displayed, and kept a resting
 * reference per gun that was sampled only after 350 ms of displayed hip (graft:267-290). Here the same condition is
 * put on the alignment itself: "the resting weapon pose" below, and arm_drive.h tfp_arm_drive_set_rest. One
 * measurement at rest is not kept either: what the tick can call a rest includes a pause in an ammo check, a melee
 * or a reload, so a weapon's resting alignment is the one a second measurement confirms.
 *
 * Threads: everything here runs on the game thread. The retired host established that the primary
 * world render (the application table's slot +0x28, called from game+0xab7ac7) is called on the same
 * thread as HellForge's game-thread tick (native_host.c:388, `same_thread`, a condition of every call
 * into its controller) and called the engine's setter and World update from there in the accepted
 * versions; it called the same setters from the tick as well (graft_release from native_hip_trial.h).
 * src/render_slot.c passes that condition in as `game_thread`; without it nothing is read or written. */
#include "piece_drop.h"
#include "arm_drive.h"
#include "offhand_grip.h"
#include "grip_fingers.h"
#include "grip_pose.h"
#include "grip_hold.h"
#include "arm_anchor.h"
#include "arm_weight.h"
#include "game_ik.h"
#include "support_hand_pose.h"
#include "profile.h"
#include "snapshot.h"
#include "private_arms.h"
#include "arm_shadow.h"
#include "vault_mount.h"
#include "crouch_pose.h"
#include <float.h>
#include <stdio.h>

/* ---- build constants, all from the retired sources for this same build ---- */
#define B_RIG_RESOURCE     UINT64_C(0xd0cf4d493ca08bed) /* view:256, :527: the first-person rig's unit resource */
#define B_GAME_MAIN_WORLD  UINT32_C(0x346bfa0)
#define B_EXE_API_ROOT     UINT32_C(0x27c8d80)  /* source:132: *(game+FP_API_ROOT) */
#define B_EXE_WORLD_API    UINT32_C(0x27cab40)  /* source:133: root+0x08 */
#define B_EXE_UNIT_API     UINT32_C(0x27c8f10)  /* source:137: root+0x18 */
#define L_UNIT_SET_LOCAL   0x60                 /* graft:88: UnitAPI slot of the full local-record setter */
#define B_EXE_SET_LOCAL    UINT32_C(0x1fcad0)   /* graft:88 */
#define B_HEX_SET_LOCAL    "48895c24084889742410574883ec20498bd84863fa" /* graft:89 */
#define L_WORLD_UPDATE     0x100                /* source:141: WorldAPI slot of update_unit */
#define B_EXE_UPDATE       UINT32_C(0x336530)   /* source:141 */
#define B_HEX_UPDATE       "40534883ec20488bd98bcae88073d6ff488bd0488bcb4883c4205be970c8e7ff" /* source:95 */
#define B_AVATAR_PHYSICS   UINT32_C(0x547844)   /* view:208: byte, bit 0x10 = ragdoll; stride 0x78 */
#define B_AVATAR_PARTS     UINT32_C(0x546a70)   /* view:249, :281; src/models.c: appearance rows, stride 0x1b8, slots at +0xdc */
/* -- unit object layout (the same offsets as src/pose_helper.c, camera_helper.c, models.c) -- */
#define L_UNIT_WORLD       0x18
#define L_UNIT_NODES       0x70
#define L_UNIT_EXTERNAL    0x78   /* the parent unit's world matrices, for a linked unit */
#define L_UNIT_LOCALS      0x80
#define L_UNIT_WORLDS      0x88
#define L_UNIT_LINKS       0x98
#define L_UNIT_NAMES       0xa0
#define L_UNIT_PARENT      0x1d0
#define L_UNIT_CHILD       0x1d8
#define L_UNIT_SIBLING     0x1e0
#define L_UNIT_RESOURCE    0x358
#define L_CONTEXT_CAMERA_UNIT 8   /* src/backend.c:158 */

enum { TREE_UNITS = 32, ARM_UNITS = 6, BEND_DEGREES = 70, DROP_NODES = 16 };
_Static_assert(ARM_UNITS + 1 == TFP_ARM_SKIN_MESHES, "room for the rig and each arm mesh");
typedef struct DropNode { uint32_t ref, node; uintptr_t object; TfpGraftLocal game, written; bool wanted; } DropNode; /* round 80b */
/* The resting weapon pose (arm_drive.h tfp_arm_drive_set_rest). A measurement: at rest for REST_MS (graft:269, the
 * retired resting hip's 350 ms) with both hands within STILL_* and the same layer states; one per stretch of
 * stillness. Kept: when the next one agrees within STILL_*, or, with nothing kept, when the stretch lasts LONG_MS. A
 * kept one is replaced only by two in a row that agree and are more than FAR_* from the one it was measured at, with
 * the body more than FAR_* away from them in between (the retired mod sampled once per gun and never again). A
 * change is eased over EASE_MS.
 * Where the numbers are from: the retired mod's recording of a standing player (120 pose pairs in 9.0 s, 75 ms
 * apart; arm_drive.h). In it the body's socket, in the head's frame, ranges over 30 mm and 8 degrees; ten stretches
 * reach 350 ms, the longest 1.1 s; measurements of neighbouring stretches are 5 to 16 mm and 1.3 to 5.2 degrees
 * apart, the first two 7.6 mm and 1.8 degrees: kept at 1.9 s; no later pair is both in agreement and FAR from it. */
enum { REST_MS = 350, LONG_MS = 2000, EASE_MS = 150, KEPT = 8 };
/* Round 84: a draw is over when the alignment a frame would give has stayed within STILL_* this long (round 83: the
 * body's draw of a Stalwart ran 0.9 s, the rig's socket was still from the first frame; under REST_MS, so that a rest
 * still measures first where there is one). */
enum { DRAW_SETTLE_MS = 250 };
static const float STILL_M = .015f, STILL_DEGREES = 2, FAR_M = .030f, FAR_DEGREES = 4;
/* 8 degrees: in the view's frame a pitch leaves the body's socket turned as at level and only shifted (some 20 mm at
 * 15 to 20 degrees), which is within FAR_*: a rest measured there was kept and never replaced at level. */
static const double REST_SPEED = .05, REST_PITCH = .139626; /* m/s; 8 degrees */
typedef struct Kept { /* one weapon's resting alignment in one stance, for this body in this world */
  bool has;
  uintptr_t world, body;
  uint32_t body_ref, weapon, key;
  unsigned stance;
  TfpGraftMatrix grip, alignment;
  TfpGraftMatrix source; /* the body's socket in the head's frame when it was measured */
} Kept;
typedef struct Part { uint32_t ref, depth; uintptr_t object, parent, graph_owner; } Part;   /* tree:4-7 */
enum { CROUCH_THIGH = 16, CROUCH_KNEE = 17, CROUCH_FOOT = 18 };
static const unsigned crouch_nodes[] = {CROUCH_THIGH, CROUCH_FOOT};
typedef struct CrouchLease {
  uintptr_t body, world, locals, worlds;
  uint32_t ref;
  unsigned written, count;
  Part legs[3];
  TfpGraftLocal game[2], posed[2];
} CrouchLease;
typedef struct Tree { Part units[TREE_UNITS]; unsigned count; } Tree;
typedef struct Units {
  uintptr_t world, body, rig, weapon, avatar_owner, camera;
  uintptr_t weapon_descriptor;
  uint32_t body_ref, rig_ref, weapon_ref, avatar, avatar_index, camera_ref; /* camera: the game's camera unit on the rig's eye (round 67, the probe) */
  uint32_t weapon_entity;
  bool gun_away; /* only ever true in a hold: no live gun on the rig's socket (weapon may then be 0) */
} Units;
typedef struct PlantMelee {
  uint64_t sampled, quiet_since, began;
  TfpGraftMatrix previous, rest, delta, previous_mount;
  bool written;
} PlantMelee;

typedef enum PlantSupportRelease { PLANT_SUPPORT_HELD, PLANT_SUPPORT_RELOAD, PLANT_SUPPORT_REACH } PlantSupportRelease;
typedef struct PlantArm {
  bool has;
  uint64_t still_since;
  float share;
  TfpGraftMatrix candidate, wrist;
} PlantArm;
typedef enum { RELOAD_AMMO_UNKNOWN, RELOAD_AMMO_EMPTY, RELOAD_AMMO_MAGAZINE, RELOAD_AMMO_CHAMBERED } ReloadAmmo;

typedef struct EmptyGripHold {
  TfpGraftMatrix arm[3], fingers[TFP_GF_FINGERS][3];
  float wrist[3];
  uint64_t contact_at, sampled_at, reload_at, blend_at;
  bool reloading, magazine_unchambered, chambered, seated;
} EmptyGripHold;

enum { RELOAD_ARM_SAMPLES = 24 };
typedef struct ReloadArmSample {
  uint64_t at;
  TfpGraftMatrix arm[3], wrist, fingers[TFP_GF_FINGERS][3];
} ReloadArmSample;
typedef struct ReloadPaceTiming {
  uint64_t start, merge;
  unsigned next, count;
  bool finished;
} ReloadPaceTiming;
typedef struct DiligenceDeparturePace {
  ReloadPaceTiming history;
  uint64_t reload_at, previous;
  double cursor;
  bool began_aiming;
} DiligenceDeparturePace;
typedef struct LiberatorMagazinePace {
  ReloadPaceTiming history;
  uint64_t reach_at, approach_at, previous;
  uint64_t tactical_at;
  double cursor;
  float tactical_wrist[3];
  unsigned reach_interval_ms;
  bool reach_began_aiming;
} LiberatorMagazinePace;
typedef struct LiberatorRegrip {
  ReloadPaceTiming history;
  bool returning_from_magazine;
} LiberatorRegrip;
typedef struct ReloadArmPace {
  struct {
    ReloadPaceTiming bolt;
    DiligenceDeparturePace departure;
    LiberatorMagazinePace liberator;
    LiberatorRegrip liberator_regrip;
  } timing;
  /* These passages occur on different rifles or at different points in
   * the reload, so they can share one support-arm pose history. */
  ReloadArmSample samples[RELOAD_ARM_SAMPLES];
} ReloadArmPace;

static struct {
  bool requested, fitted, fit_in_socket, redress;
  uint64_t sink;
  TfpArmSkinFrame frame;
  TfpGraftMatrix rig_drawn[TFP_GRAFT_RIG_NODES];
} plant_skin;
static bool fitted_plant = true;
static bool fitted_reload_return;
static bool fitted_reload_chain;
static bool cover_elbow = true;
typedef struct Api { uint64_t set_local, update_unit; } Api;
#define ERUPTOR_RESOURCE UINT64_C(0xb6aff2195568767f)
#define ERUPTOR_RECEIVER UINT64_C(0x80f1a156d9fa1e36)
#define ADJUDICATOR_RESOURCE UINT64_C(0x5fecab819f96a3e8)
#define DILIGENCE_RESOURCE UINT64_C(0x03e67a19b07c6523)
#define LIBERATOR_RESOURCE UINT64_C(0x968211c0033dce64)
#define PENETRATOR_RESOURCE UINT64_C(0x43cb1033961a2276)
#define PUNISHER_RESOURCE UINT64_C(0x41eac4a03987faa0)
enum { VAULT_ROOT_SLOT = TFP_GRAFT_JOINTS, OWNED_LOCALS = TFP_GRAFT_JOINTS + 1 };
#define VAULT_ROOT_BIT (UINT64_C(1) << VAULT_ROOT_SLOT)
typedef struct VisArm { uintptr_t object; uint32_t ref, nodes, node; } VisArm; /* round 67: an arm unit and its bone on the rig's left hand (UINT32_MAX: none) */
/* The support hand (offhand_grip.h): the grip nodes of one of the gun's units, read once per unit. GRIP_PIN_M: the body's
 * left hand is on a node (retail grip_hand.lua's 2 cm, and a centimetre for the frame it can trail by); GRIP_LEAVE_M: once
 * on it, it has left it. */
#define GRIP_NAME UINT32_C(0x67c94e4b) /* the weapon's left-hand grip node (retail grip_hand.lua GRIP) */
enum { GRIP_PER_UNIT = 4, GRIP_ELSEWHERE = 4, ELSEWHERE_MS = 250, ELSEWHERE_VISITS = 96 };
/* on, on_name: the node it hangs on (link >> 16) and that node's name in the unit it hangs on (round 36, for the log) */
typedef struct GripUnit {
  uintptr_t object;
  uint32_t ref, nodes;
  unsigned count;
  uint32_t node[GRIP_PER_UNIT];
  uint64_t resource;
  uint32_t on, on_name;
} GripUnit;
/* Round 38b, the gate: whether the body's left hand is with the gun. GRIP_PIN_M: on a node (the game pins it there):
 * taken at once unless moving fast. GRIP_TAKE_M: within this of the nearest grip node (either: the gun's own or an
 * attachment's) and steady (GRIP_STEADY_MPS against the gun) for GRIP_SETTLE_MS, it is taken; the feel.56 AR-23 Liberator
 * with a vertical grip rested the body's hand 0.085 to 0.101 m from both nodes, so the 3 cm take of rounds 23 to 37 held
 * it in 134 frames of 20910. Once held it is kept until the body's hand is beyond GRIP_LEAVE_M, moves faster than
 * GRIP_FAST_MPS against the gun (a reload's pull, a melee), or the game's action says so (its reload flag; the drive's
 * hold through a throw, a stratagem, an injection). Speeds are of the hand in a grip node's own frame (rigid on the gun),
 * over the last GRIP_SPEED_MS, so walking and turning, which move the two together, are not counted; nor is this mod's
 * own slide of the gun's IK_left (round 42b: grip_track, gik_commanded), which the body's hand follows. Where the hand rests
 * on this gun while held (GRIP_REST_S to follow it) is kept: after letting go it is taken again only back within
 * GRIP_RETURN_M of there, or after GRIP_SETTLE_LONG_MS steady anywhere by the grip (a pause at the magazine is neither). */
static const float GRIP_PIN_M = .03f, GRIP_TAKE_M = .15f, GRIP_LEAVE_M = .18f, GRIP_RETURN_M = .05f;
static const float GRIP_STEADY_MPS = .35f, GRIP_FAST_MPS = .9f;
static const double GRIP_REST_S = .5;
static const float GRIP_VERTICAL_DEGREES = 30;
enum { GRIP_SPEED_MS = 80, GRIP_TRACK_MS = 250, GRIP_SETTLE_MS = 150, GRIP_SETTLE_LONG_MS = 800, GRIP_TRACK = 32 };

typedef struct {
  uintptr_t renderer, slot, receiver, queue, descriptor, projectile_record;
  uint64_t resource, receiver_resource, effect, belt_effect;
  uint32_t socket, belt_socket, weapon_ref;
  float source_port[3], belt_source_port[3];
  bool belt_port_valid;
  bool aiming, scoped, shoulder, scope_exit, pump;
} CasingBinding;

typedef struct {
  CasingBinding binding;
  uintptr_t move;
  uint32_t particle, event_index;
  bool belt;
  float origin[3];
} SceneCasing;

enum { SCENE_CASING_LIMIT = 8 };

static struct {
  TfpArmDriveHost host;
  bool has_host, on, restore_after, bend;
  bool early_point; /* round 69: the drive writes before the render preparation (src/write_point.h), so "drawn" is what the screen shows */
  bool hold, ready; /* tfp_arm_drive_set_hold, tfp_arm_drive_set_hold_ready */
  bool sprinting, fire;
  CasingBinding casing_watch; /* refreshed on the game thread */
  SceneCasing scene_casings[SCENE_CASING_LIMIT];
  unsigned scene_casing_count;
  float weight;
  uint32_t retake; /* TFP_ARM_RETAKE_*: why the binding's provisional alignment is to be taken once more (0: it is not): align() */
  bool settling;   /* round 84 (TFP_ARM_RETAKE_DRAW): settle_at is what a frame would align to, unchanged since settle_since */
  TfpGraftMatrix settle_at;
  uint64_t settle_since;
  TfpArmDriveStats stats;
  /* the binding: only while `bound`, and only for exactly these units */
  bool bound, bound_bend, aligned;
  TfpGraft map;
  unsigned joints; /* 42, or 1 for the test bend */
  unsigned view; /* the rig node with the view's axes (src/arm_graft.h tfp_graft_view_node); not for the test bend */
  unsigned body_torso; /* first shared ancestor of the body's shoulder bones, 0 when unavailable */
  Units units;
  uintptr_t locals;
  uint32_t arms[ARM_UNITS];
  unsigned arm_count;
  uint8_t arm_layer[ARM_UNITS], arm_slot[ARM_UNITS]; /* round 80b: each arm unit's appearance layer and slot (6, 7) */
  /* Round 80b (src/piece_drop.h): the arm pieces' nodes on the rig's upper body lowered for the draw. m: metres (0: off);
   * sockets: the rig nodes (bit n); pieces: which arm units (bit i of `arms`; 0: by tfp_piece_drop_takes_piece). */
  struct {
    float m, return_m; uint64_t sockets; unsigned pieces;
    uint64_t scene_world; /* collar records verified before this world's scene queues skin matrices */
    bool scene_hip;
    DropNode held[DROP_NODES]; unsigned count;  /* what is written now, and the game's record under it */
    uint64_t nodes, frames, writes, refused, restored;
  } drop;
  /* what is written in the game now (graft.owned, .original, .applied, .attachments): its own record of
   * the unit, so it can be put back after the binding is gone */
  uint64_t owned;
  uintptr_t own_world, own_rig, own_locals, own_worlds;
  uint32_t own_ref, own_node[OWNED_LOCALS], own_arms[ARM_UNITS];
  unsigned own_arm_count;
  TfpGraftLocal original[OWNED_LOCALS], applied[OWNED_LOCALS];
  Tree attachments;
  struct { bool rotation, translation; Units units; TfpVaultMount timing; TfpVaultTurn turn; float offset[3], turn_degrees; } vault;
  /* the resting weapon pose */
  uint64_t now;  /* the tick's clock; 0: never told, and nothing below happens */
  unsigned rest; /* TFP_ARM_REST_*: what the tick says of this frame */
  uint32_t key;  /* the body's layer states, as the tick says; 0: not known */
  Kept kept[KEPT];
  unsigned kept_next;
  Kept last; /* the last measurement, while it is neither kept nor refuted: the next one confirms it or takes its place */
  bool left; /* since then the body's socket has been more than FAR_* from where it was measured */
  /* of the binding: whose alignment is in use (used: 1 + its index in kept, 0: a provisional or tentative one), what
   * it is going to (the map holds the eased value while easing), and how long the body's socket has been still */
  uint32_t cur_weapon;
  unsigned cur_stance, used;
  bool easing, still;
  bool measured, measured_long; /* of this stretch of stillness: its measurement is taken; its LONG_MS one as well */
  bool tentative;               /* the alignment in use is a single measurement of this weapon and stance, taken at tentative_at */
  uint32_t still_key;
  uint64_t ease_at, still_since;
  TfpGraftMatrix from_grip, from_alignment, to_grip, to_alignment, still_at[2]; /* the socket, the left hand */
  TfpGraftMatrix tentative_at;
  TfpArmDriveRest seen; /* tfp_arm_drive_rest_take */
  unsigned why;
  /* the support hand on the weapon's grip (tfp_arm_drive_set_grip) */
  struct {
    bool on, one_handed, ready;
    ReloadAmmo reload_start_ammo;
    uint64_t hip_reload_at;
    TfpOffhand ik;
    TfpReloadGrip reload;
    TfpReloadGripRetention reload_retention;
    TfpReloadCapture reload_capture;
    struct {
      TfpGraftMatrix hold[3], carry[3], from[3], landing[3], drawn[3]; /* shoulder in grip space, elbow and wrist in parent space */
      TfpGraftMatrix reload_pose[3];
      TfpGraftMatrix straight_thumb[3];
      float straight_wrist[3];
      EmptyGripHold empty_hold;
      struct {
        uint64_t at, bolt_pose_at;
        bool from_bolt, from_paced_aim;
        TfpGraftMatrix wrist;
        TfpGraftMatrix fingers[TFP_GF_FINGERS][3];
      } diligence_regrip;
      uint64_t started, reload_pose_at, grip_return_at;
      float progress, approach_speed;
      bool has_hold, has_carry, departed, planted, aiming, canceled, retained_handoff, forward_hip, reload_aimed;
      bool diligence_hip_return;
      bool has_straight_thumb, chambered_return, liberator_empty_return;
    } aim_reload;
    ReloadArmPace reload_arm_pace;
    float reload_home, reload_node_home, reload_path_wrist[3];
    float reload_return_gap;
    float reload_wrist_home[3];
    uint32_t reload_rig, reload_weapon, reload_grip, reload_node;
    bool raising_fitted_weapon;
    uint64_t at;     /* the clock at the last frame it saw (0: none) */
    uintptr_t rig;
    /* The first-person reach can follow this attachment directly after it has settled on it. */
    uintptr_t settled_grip;
    uint32_t settled_grip_ref, settled_grip_node, settled_weapon_ref;
    TfpGraftMatrix settled_grip_pose; /* fitted node in the presentation root, for planted carry */
    GripUnit units[TREE_UNITS];
    unsigned unit_count;
    /* the node the body's hand is on: taken once the body's hand was on it, kept while it is there and the hand is on no other */
    bool latched, held, has_rel, has_last;
    bool pinned; /* the gate holds the body's hand with the gun this frame (offhand_grip.h TfpOffhand.pinned; round 38b) */
    uintptr_t object;
    uint32_t ref, node, weapon;
    /* the node the hand holds (round 36): an attachment's when one is fitted, though the body's hand is on the gun's own */
    uintptr_t target_object;
    uint32_t target_ref, target_node;
    bool attachment;
    TfpGraftMatrix rel; /* the held node in the rig socket's frame, from the last frame it could be read */
    /* units that hang on the gun's nodes without being its children (mounted_elsewhere), looked for every ELSEWHERE_MS */
    struct { uintptr_t object; uint32_t ref; } elsewhere[GRIP_ELSEWHERE];
    unsigned elsewhere_count;
    uint64_t elsewhere_at;
    uint32_t elsewhere_weapon;
    TfpGripFingers fingers; /* the left hand's finger joints in the map (bound with it; src/grip_fingers.h) */
    double finger_weight;   /* the share of the grip's curl in the fingers: the reach's on an attachment's node, else easing out */
    bool fixed_hold, has_held_fingers;
    TfpGraftLocal held_fingers[TFP_GF_FINGERS][3];
    bool measure;       /* the body's hand on a grip node and the node held known this frame: grip_drawn() measures the hand */
    bool measure_held;  /* ...and the hand is held on it */
    uintptr_t own_object; /* the gun's own grip node nearest the one held (0: the gun has none), for the log */
    uint32_t own_node;
    float last[3];      /* its world position in the last frame: the body's hand trails it by up to a frame */
    /* round 38b, the gate: the body's hand in the frame of the gun's first grip node (ref_*), its last GRIP_TRACK_MS */
    bool action;        /* this frame: the game's reload flag (the snapshot's), or the drive's hold */
    uintptr_t ref_object;
    uint32_t ref_node, track_count, track_next;
    struct { uint64_t at; float p[3], c[3]; } track[GRIP_TRACK]; /* c: where this mod had moved the gun's IK_left then (gik_commanded) */
    uint64_t steady_since; /* the body's hand by the grip and steady since (0: it is not) */
    bool has_rest;
    unsigned thumb;                /* TFP_GF_THUMB_* of the hand as closed last */
    bool thumb_straight, vertical; /* round 42b: the option (tfp_arm_drive_set_grip_thumb); the grip held is a vertical one */
    float rest[3];      /* where it rests on this gun while held, in the same frame */
    /* round 68: the hand's pose on a fitted grip from the grip's axis and the gun's (src/grip_pose.h); off: the node's own
     * frame, as up to round 67. k: the last change from the node's frame to the hand's for the node held (has_k) */
    bool pose_on, has_k; /* pose_on: tfp_arm_drive_set_grip_pose gave a pose; off (the default): the node's own frame */
    TfpGripPose pose;
    TfpGraftMatrix k;
    /* round 70, the reach with Animated arms off (tfp_arm_drive_set_reach_style): the elbow on the game's own side, the hand
     * turned to its forearm (src/grip_hold.h), the straight thumb along the gun's forward. hold_k: this frame's change from the
     * node's frame to the hand's natural hold (has_hold); along: the gun's forward in that hand's frame (has_along) */
    bool natural_hold, thumb_forward, has_hold, has_along;
    unsigned pole;           /* TFP_REACH_POLE_*: the fixed pole in node 7's frame, the game's elbow side, or down and out from the eye */
    bool anchor_on;          /* round 70: the arm hangs from a shoulder fixed in the camera's frame (anchor_eye: right, forward, up) */
    double anchor_eye[3];
    bool has_receiver_shoulder, receiver_shoulder_lagging;
    unsigned receiver_shoulder_stance;
    double receiver_shoulder[3];
    TfpGraftMatrix hold_k;
    double along[3];
    float hold_turn, hold_tilt; /* degrees, the last frame's, for the log */
    TfpArmDriveGrip seen;
  } grip;
  /* round 42b: the gun's own IK_left, moved onto a fitted grip for the game's IK (src/game_ik.h; gik_* below) */
  struct {
    bool on;
    bool alone;              /* round 63: also while the drive is off (tfp_arm_drive_set_game_ik_alone) */
    bool bound;              /* node and parent known for this gun object and node count */
    uintptr_t bound_object;
    uint32_t bound_nodes, node, parent;
    bool owned;              /* the node holds a record of this mod: original is the game's, applied ours */
    uintptr_t object, world;
    uint32_t ref, own_node, own_parent; /* the unit and the node written, its own record: kept until it is put back or the unit is dead,
                                         * whatever gun is bound meanwhile */
    TfpGraftLocal original, applied;
    bool has_target;
    TfpGraftMatrix target;   /* the attachment's grip node in the frame of the IK_left's parent, last read */
    uintptr_t target_object;
    uint32_t target_node;
    double progress;         /* tfp_gik_ease */
    TfpGraftMatrix shown, from; /* the target as aimed at last frame; where a change of grip node slides from */
    double cross, cross_s;   /* that slide's progress (1: on the new target) and how long it takes */
    uint64_t at;             /* the clock at the last frame (0: none) */
    bool own_moved;          /* the support hand's offset has the gun's own IK_left as its target (no grip fitted) */
  } gik;
  /* the support hand's offset (src/support_hand.h; tfp_arm_drive_set_support_hand): on the game's IK target and the reach's
   * grip, along the gun's axes. any: not all zero (all zero: every path is the one before it, bit for bit) */
  struct { double off[6]; bool any; } sh;
  /* round 67: the left arm's reach with the drive off (Animated arms off; tfp_arm_drive_set_visible_hand) */
  bool visible_hand;
  bool reach_alone;          /* the last frame the grip's reach ran was one of the drive off (a change of mode starts the reach again) */
  bool own_reach;            /* round 67b: what this mod holds in the rig now is the alone reach's (its put-back counts apart) */
  bool reach_quiet;          /* round 81: the alone reach's put-back after the draw writes the records only (tfp_arm_drive_set_reach_quiet) */
  bool reach_keep;           /* round 71: the alone reach's writes stay in the rig past the draw, put back before the next write
                              * (tfp_arm_drive_set_reach_keep, src/write_point.h keep) */
  uint64_t reach_kept;       /* round 71: draws whose reach was kept past them (for the log) */
  bool gun_updated;          /* round 73: this frame's writes updated the gun unit (gik_frame) */
  bool tree_off;             /* round 73 lever (reach_try.txt tree=off): the gun's units are not brought up to date after this
                              * mod's writes (keep_gun_together), as up to round 72 */
  /* round 67, the probe of the hand that is drawn (tfp_arm_drive_visible_take): one primary draw at a time, from the hook's
   * entry to tfp_arm_drive_after_draw */
  struct {
    bool on;                 /* this draw is measured: the units below are of it */
    bool tree_on;            /* round 73: the gun's units of this draw are measured (the float), with or without a fitted grip */
    bool diligence_vertical, adjudicator_vertical_grip, penetrator_vertical, eruptor_vertical, punisher_pump;
    uintptr_t world;
    uintptr_t rig, rig_worlds, grip, camera, gun, body;
    uint32_t rig_ref, grip_ref, grip_node, camera_ref, gun_ref, body_ref;
    bool has_written;
    float written[3];        /* rig node 13 after this mod's writes */
    float entry_node_m;       /* native wrist to the fitted attachment's node */
    float entry_m, entry_own_m; /* native wrist to the posed hold, and to the gun's own IK_left */
    bool has_entry_wrist;
    float entry_wrist[3];     /* native support wrist relative to the receiver, before any of this mod's writes */
    VisArm arm[ARM_UNITS];   /* each arm unit's bone on the rig's left hand */
    unsigned arm_count;
    TfpArmDriveVisible seen;
  } vis;
  /* round 85 (src/arm_anchor.h, tfp_arm_drive_set_anchor): the copy hung from shoulders fixed in the camera's frame */
  struct {
    bool on, socket_game;
    double eye[2][3], pole[2][3];  /* left, right: the shoulder and the elbow's pole in the camera's frame */
    bool has_left;                 /* this frame: the left shoulder and pole in node 7's frame, for grip_frame */
    double left_at[3], left_pole[3];
    double guard[2];               /* round 85's view guard: the share of the copy each arm keeps (src/arm_anchor.h) */
    uint64_t guard_at;             /* the clock at its last step (0: none) */
    TfpArmDriveAnchor seen;
  } anim;
  struct {
    bool on, learn, trigger_release, support_following;
    PlantSupportRelease support_release;
    float support_previous_m, support_departure_ms, support_stance_share;
    float trigger_previous_m, trigger_departure_ms, trigger_offset_ms, trigger_reload_arm, trigger_cover_arm;
    TfpGraftMatrix trigger_mount;
    double trigger_bend[3];
    bool has_trigger_bend;
    unsigned stance, planted_stance;
    uint64_t at, support_return_at, support_free_at;
    Units units;
    uintptr_t fitted_grip;
    uint32_t fitted_ref, fitted_node;
    bool straight_thumb, has_support_grip;
    TfpGraftMatrix support_grip; /* fitted node in socket space when the support pose was learned */
    TfpGraftMatrix support_return_wrist;
    TfpGraftMatrix support_free_wrist;
    double support_return_points[2][3]; /* shoulder and elbow in socket space during carry return */
    double support_draw_at_ms;
    double support_draw_wrist[3];
    PlantArm arm[2];
    TfpGraftMatrix locals[TFP_GRAFT_JOINTS - 1], support_offset[TFP_GRAFT_JOINTS - 1];
    PlantMelee melee;
    TfpGraftMatrix trigger_contact_offset;
    uint64_t trigger_contact_at;
  } plant;
  bool plant_melee_on;
  struct {
    float limit, degrees;
    uint64_t tick;
    CrouchLease lease;
  } crouch;
  uint64_t melee_started; /* local avatar's native firearm melee ability */
  uintptr_t melee_world;
  uint32_t melee_avatar;
  struct { uintptr_t rig, glove; uint32_t rig_ref, glove_ref, glove_node; unsigned arms; uintptr_t arm[ARM_UNITS]; uint32_t arm_ref[ARM_UNITS]; } watch; /* round 74: the last draw's reach units (src/copy_watch.h, src/skin_patch.h) */
} d;

static const FpMemory *mem(void) { return &d.host.memory; }
static bool rd(uintptr_t at, void *out, size_t size) { return fp_read(mem(), at, out, size); }
static bool ptr(uintptr_t at, uintptr_t *out) { return fp_pointer(mem(), at, out); }
static bool u32(uintptr_t at, uint32_t *out) { return fp_u32(mem(), at, out); }
static uintptr_t unit(uint32_t ref) { return fp_unit_object(mem(), ref); }
static unsigned bits(uint64_t v) { unsigned n = 0; for (; v; v &= v - 1) n++; return n; }

/* ---- the engine's two functions (graft:82-91 graft_setter; source:129-141) ---- */
static bool api(Api *out) {
  const FpMemory *m = mem();
  uintptr_t root, world_api, unit_api, set, update;
  if (!ptr(m->game + FP_API_ROOT, &root) || root != m->exe + B_EXE_API_ROOT || !ptr(root + 8, &world_api) || world_api != m->exe + B_EXE_WORLD_API ||
      !ptr(root + 0x18, &unit_api) || unit_api != m->exe + B_EXE_UNIT_API || !ptr(unit_api + L_UNIT_SET_LOCAL, &set) ||
      set != m->exe + B_EXE_SET_LOCAL || !ptr(world_api + L_WORLD_UPDATE, &update) || update != m->exe + B_EXE_UPDATE ||
      !d.host.executable(d.host.user, set) || !d.host.executable(d.host.user, update) || !fp_bytes(m, set, B_HEX_SET_LOCAL) ||
      !fp_bytes(m, update, B_HEX_UPDATE))
    return false;
  out->set_local = set, out->update_unit = update;
  return true;
}
static bool update(const Api *a, uintptr_t world, uint32_t ref) { return d.host.update_unit(d.host.user, a->update_unit, world, ref); }

/* ---- the weapon's units (tree:14-30, mount:8-73) ---- */
/* Only units attached below this gun, parents before children. */
static bool collect(uintptr_t world, uintptr_t parent, uintptr_t object, uint32_t ref, unsigned depth, Tree *tree) {
  uintptr_t owner, current_world, child = 0;
  if (!object || depth > 8 || tree->count == TREE_UNITS || unit(ref) != object || !ptr(object + L_UNIT_WORLD, &current_world) ||
      current_world != world || !ptr(object + L_UNIT_PARENT, &owner) || owner != parent)
    return false;
  for (unsigned i = 0; i < tree->count; ++i)
    if (tree->units[i].object == object) return false;
  tree->units[tree->count++] = (Part){.ref = ref, .depth = depth, .object = object, .parent = parent};
  if (!rd(object + L_UNIT_CHILD, &child, sizeof child)) return false;
  while (child) {
    uint32_t child_ref;
    if (!u32(child + 8, &child_ref) || !collect(world, object, child, child_ref, depth + 1, tree) || !rd(child + L_UNIT_SIBLING, &child, sizeof child))
      return false;
  }
  return true;
}
/* fpc_branch_position_evaluated (retired pose_math.h:46-56) */
static bool position_evaluated(const TfpGraftLocal *local, const TfpGraftMatrix *parent, const TfpGraftMatrix *child) {
  for (unsigned i = 0; i < 3; ++i) {
    double expected = parent->values[12 + i];
    for (unsigned j = 0; j < 3; ++j) expected += (double)local->position[j] * parent->values[4 * j + i];
    if (!isfinite(expected) || !isfinite(child->values[12 + i]) || fabs(expected - child->values[12 + i]) > .001 + 4. * FLT_EPSILON * fabs(expected))
      return false;
  }
  return true;
}
/* The renderer can already have evaluated a mounted part: every external root is compared before a
 * refresh is asked for. false: the part is not mounted as expected. */
static bool mount_current(const Part *part, bool *current) {
  uintptr_t external, parent_worlds, links, locals, worlds;
  uint32_t nodes, parent_nodes;
  static uint32_t graph[512];
  if (!u32(part->object + L_UNIT_NODES, &nodes) || !nodes || nodes > 512 || !u32(part->parent + L_UNIT_NODES, &parent_nodes) || !parent_nodes ||
      parent_nodes > 512 || !ptr(part->object + L_UNIT_EXTERNAL, &external) || !ptr(part->parent + L_UNIT_WORLDS, &parent_worlds) ||
      external != parent_worlds || !ptr(part->object + L_UNIT_LINKS, &links) || !ptr(part->object + L_UNIT_LOCALS, &locals) ||
      !ptr(part->object + L_UNIT_WORLDS, &worlds) || !rd(links, graph, nodes * sizeof *graph))
    return false;
  bool mounted = false;
  *current = true;
  for (unsigned i = 0; i < nodes; ++i) {
    if ((uint16_t)graph[i] != 2) continue;
    unsigned socket = graph[i] >> 16;
    TfpGraftLocal local;
    TfpGraftMatrix parent, actual;
    if (socket >= parent_nodes || !rd(external + 64 * (uintptr_t)socket, &parent, sizeof parent) || !rd(locals + 64 * (uintptr_t)i, &local, sizeof local) ||
        !rd(worlds + 64 * (uintptr_t)i, &actual, sizeof actual))
      return false;
    mounted = true;
    /* The full affine basis: a folded or mirrored attachment can have a zero or negative local scale. */
    for (unsigned axis = 0; axis < 3; ++axis) {
      for (unsigned j = 0; j < 3; ++j) {
        double expected = 0;
        for (unsigned k = 0; k < 3; ++k) expected += (double)local.basis[3 * axis + k] * parent.values[4 * k + j];
        expected *= local.preserved[axis];
        double seen = actual.values[4 * axis + j];
        if (!isfinite(expected) || !isfinite(seen)) return false;
        if (fabs(expected - seen) > .00002 * (1 + fabs(expected))) *current = false;
      }
    }
    if (!position_evaluated(&local, &parent, &actual)) *current = false;
  }
  return mounted;
}
static bool part_owner(uintptr_t world, const Part *part) {
  uintptr_t owner, current_world;
  const uintptr_t expected = part->graph_owner ? part->graph_owner : part->parent;
  if (unit(part->ref) != part->object || !ptr(part->object + L_UNIT_PARENT, &owner) || owner != expected ||
      !ptr(part->object + L_UNIT_WORLD, &current_world) || current_world != world)
    return false;
  if (!part->graph_owner) return true;
  uintptr_t external, mount_worlds;
  return ptr(part->object + L_UNIT_EXTERNAL, &external) && ptr(part->parent + L_UNIT_WORLDS, &mount_worlds) &&
         external == mount_worlds;
}
/* The rig moved: the gun always, each mounted part that is not already where its parent puts it. A
 * mount that left is skipped with its descendants. 0: not this gun any more; -1: an engine call faulted. */
static int update_weapon(const Api *a, uintptr_t world, const Tree *tree) {
  if (!tree->count || !part_owner(world, &tree->units[0])) return 0;
  if (!update(a, world, tree->units[0].ref)) return -1;
  d.stats.pieces++;
  for (unsigned i = 1; i < tree->count; ++i) {
    const Part *part = &tree->units[i];
    bool current = false;
    if (!part_owner(world, part) || !mount_current(part, &current)) {
      while (i + 1 < tree->count && tree->units[i + 1].depth > part->depth) ++i;
      continue;
    }
    if (current) continue;
    if (!update(a, world, part->ref)) return -1;
    d.stats.pieces++;
  }
  return 1;
}
/* Armour sleeves and gloves have their own evaluated graphs: only the appearance units whose external
 * parent array is this exact rig (graft:124-134). */
static bool refresh_arms(const Api *a, uintptr_t world, uintptr_t rig, uintptr_t rig_worlds, const uint32_t *arms, unsigned count) {
  for (unsigned i = 0; i < count; ++i) {
    uintptr_t object = unit(arms[i]), external, parent, unit_world;
    if (object && ptr(object + L_UNIT_PARENT, &parent) && parent == rig && ptr(object + L_UNIT_WORLD, &unit_world) && unit_world == world &&
        ptr(object + L_UNIT_EXTERNAL, &external) && external == rig_worlds) {
      if (!update(a, world, arms[i])) return false;
      d.stats.pieces++;
    }
  }
  return true;
}

/* Round 80b (src/piece_drop.h): the chosen pieces' nodes hung on the chosen rig nodes kept d.drop.m lower along the eye's
 * down. The record written stays (the piece is drawn as the game evaluates it later in the frame); it is written again only
 * when the game changed it (a weapon drawn writes the game's back), and the game's own goes back with drop_release. Only
 * pieces hung on this rig with its world array, as refresh_arms. false: an engine call faulted. */
static bool drop_release_except(const Api *given, bool keep_wanted) {
  Api own;
  const Api *a = given;
  bool ok = true;
  unsigned left = 0;
  for (unsigned k = 0; k < d.drop.count; ++k) {
    DropNode *e = &d.drop.held[k];
    if (keep_wanted && e->wanted) { d.drop.held[left++] = *e; continue; }
    uintptr_t locals;
    TfpGraftLocal now;
    if (unit(e->ref) != e->object || !ptr(e->object + L_UNIT_LOCALS, &locals) || !rd(locals + 64 * (uintptr_t)e->node, &now, sizeof now)) continue; /* gone */
    if (memcmp(&now, &e->written, 48)) continue; /* the game's again */
    if (!a && !api(&own)) { d.drop.held[left++] = *e, ok = false; continue; }
    if (!a) a = &own;
    if (!d.host.set_local(d.host.user, a->set_local, e->ref, e->node, &e->game)) { d.drop.held[left++] = *e, ok = false; continue; }
    d.drop.restored++;
  }
  d.drop.count = left;
  return ok;
}
static bool drop_release(const Api *a) { return drop_release_except(a, false); }
static bool drop_bound_pieces(const Api *a, uintptr_t world, uintptr_t rig, uintptr_t rig_worlds,
                               const uint32_t *arms, const uint8_t *layers, const uint8_t *slots, unsigned count,
                               float usual_metres) {
  if (!(usual_metres > 0 || d.drop.return_m > 0)) return drop_release(a);
  static uint32_t graph[512], rig_names[512];
  uint32_t rig_nodes;
  uintptr_t names_at;
  TfpGraftMatrix eye;
  if (!u32(rig + L_UNIT_NODES, &rig_nodes) || !rig_nodes || rig_nodes > 512 || !ptr(rig + L_UNIT_NAMES, &names_at) ||
      !rd(names_at, rig_names, rig_nodes * sizeof *rig_names) || TFP_GRAFT_RIG_EYE >= rig_nodes ||
      !rd(rig_worlds + 64 * (uintptr_t)TFP_GRAFT_RIG_EYE, &eye, sizeof eye)) {
    d.drop.refused++;
    return drop_release(a);
  }
  const double up = sqrt((double)eye.values[8] * eye.values[8] + (double)eye.values[9] * eye.values[9] + (double)eye.values[10] * eye.values[10]);
  if (!(up > 1e-6) || !isfinite(up)) { d.drop.refused++; return drop_release(a); }
  for (unsigned k = 0; k < d.drop.count; ++k) d.drop.held[k].wanted = false;
  bool any = false;
  for (unsigned p = 0; p < count; ++p) {
    const bool usual_piece = d.drop.pieces ? ((d.drop.pieces >> p) & 1) != 0 : tfp_piece_drop_takes_piece(layers[p], slots[p]);
    const float usual = usual_piece ? usual_metres : 0;
    const float returning = layers[p] == 1 && slots[p] == 7 ? d.drop.return_m : 0;
    if (!(usual > 0 || returning > 0)) continue;
    uintptr_t object = unit(arms[p]), external, parent, unit_world, links, locals;
    uint32_t nodes;
    if (!object || !ptr(object + L_UNIT_PARENT, &parent) || parent != rig || !ptr(object + L_UNIT_WORLD, &unit_world) || unit_world != world ||
        !ptr(object + L_UNIT_EXTERNAL, &external) || external != rig_worlds || !u32(object + L_UNIT_NODES, &nodes) || !nodes || nodes > 512 ||
        !ptr(object + L_UNIT_LINKS, &links) || !ptr(object + L_UNIT_LOCALS, &locals) || !rd(links, graph, nodes * sizeof *graph)) {
      d.drop.refused++;
      continue;
    }
    bool wrote = false;
    for (unsigned i = 0; i < nodes; ++i) {
      const unsigned socket = graph[i] >> 16;
      if ((uint16_t)graph[i] != 2 || socket >= rig_nodes) continue;
      const bool collar = tfp_piece_drop_takes_name(rig_names[socket]);
      const bool usual_socket = d.drop.sockets ? socket < 64 && ((d.drop.sockets >> socket) & 1) : collar;
      const float metres = fmaxf(usual_socket ? usual : 0, collar ? returning : 0);
      if (!(metres > 0)) continue;
      float delta[3];
      for (unsigned j = 0; j < 3; ++j) delta[j] = (float)(-metres * eye.values[8 + j] / up);
      TfpGraftMatrix at;
      TfpGraftLocal now;
      if (!rd(rig_worlds + 64 * (uintptr_t)socket, &at, sizeof at) || !rd(locals + 64 * (uintptr_t)i, &now, sizeof now)) continue;
      unsigned k = 0;
      while (k < d.drop.count && !(d.drop.held[k].ref == arms[p] && d.drop.held[k].object == object && d.drop.held[k].node == i)) ++k;
      if (k == d.drop.count) {
        if (d.drop.count == DROP_NODES) { d.drop.refused++; continue; }
        d.drop.count++;
        d.drop.held[k] = (DropNode){.ref = arms[p], .object = object, .node = i, .game = now, .written = now};
      } else if (memcmp(&now, &d.drop.held[k].written, 48)) d.drop.held[k].game = now; /* the game wrote its own again */
      DropNode *e = &d.drop.held[k];
      TfpGraftLocal lower = e->game;
      if (!tfp_piece_drop_local(at.values, e->game.position, delta, lower.position)) continue;
      e->wanted = true;
      /* the same drop as written: kept (the eye's axes turn with the rig, so a small change of the delta is not chased) */
      if (!memcmp(&now, &e->written, 48) && fabsf(lower.position[0] - e->written.position[0]) + fabsf(lower.position[1] - e->written.position[1]) +
                                                   fabsf(lower.position[2] - e->written.position[2]) < .002f)
        continue;
      if (!d.host.set_local(d.host.user, a->set_local, e->ref, i, &lower)) return false;
      e->written = lower, wrote = true, d.drop.nodes++;
    }
    if (wrote && !update(a, world, arms[p])) return false;
    any |= wrote;
  }
  const bool restored = drop_release_except(a, true);
  d.drop.frames += d.drop.count > 0, d.drop.writes += any;
  return restored;
}

static bool drop_pieces(const Api *a, uintptr_t world, uintptr_t rig, uintptr_t rig_worlds, float hip_metres) {
  return drop_bound_pieces(a, world, rig, rig_worlds, d.arms, d.arm_layer, d.arm_slot, d.arm_count, hip_metres);
}

/* ---- round 73: the gun's units kept together (the float, docs/design/specs/2026-11-29-foregrip-direct.md "Round 73") ---- */
/* How far a mounted part's root (each node of it hung on its parent's array) is from where its parent's node and its own local
 * record put it: metres, and degrees between the axes with their scale taken out. false: not mounted as expected. */
static bool mount_gap(const Part *part, float *m, float *degrees) {
  uintptr_t external, parent_worlds, links, locals, worlds;
  uint32_t nodes, parent_nodes;
  static uint32_t graph[512];
  *m = *degrees = 0;
  if (!u32(part->object + L_UNIT_NODES, &nodes) || !nodes || nodes > 512 || !u32(part->parent + L_UNIT_NODES, &parent_nodes) || !parent_nodes ||
      parent_nodes > 512 || !ptr(part->object + L_UNIT_EXTERNAL, &external) || !ptr(part->parent + L_UNIT_WORLDS, &parent_worlds) ||
      external != parent_worlds || !ptr(part->object + L_UNIT_LINKS, &links) || !ptr(part->object + L_UNIT_LOCALS, &locals) ||
      !ptr(part->object + L_UNIT_WORLDS, &worlds) || !rd(links, graph, nodes * sizeof *graph))
    return false;
  bool mounted = false;
  for (unsigned i = 0; i < nodes; ++i) {
    if ((uint16_t)graph[i] != 2) continue;
    const unsigned socket = graph[i] >> 16;
    TfpGraftLocal local;
    TfpGraftMatrix parent, actual;
    if (socket >= parent_nodes || !rd(external + 64 * (uintptr_t)socket, &parent, sizeof parent) || !rd(locals + 64 * (uintptr_t)i, &local, sizeof local) ||
        !rd(worlds + 64 * (uintptr_t)i, &actual, sizeof actual))
      return false;
    mounted = true;
    double gap = 0, trace = 0;
    bool axes = true;
    for (unsigned j = 0; j < 3; ++j) {
      double expected = parent.values[12 + j];
      for (unsigned k = 0; k < 3; ++k) expected += (double)local.position[k] * parent.values[4 * k + j];
      gap += (expected - actual.values[12 + j]) * (expected - actual.values[12 + j]);
    }
    for (unsigned axis = 0; axis < 3 && axes; ++axis) {
      double e[3], a[3], el = 0, al = 0, dot = 0;
      for (unsigned j = 0; j < 3; ++j) {
        e[j] = 0;
        for (unsigned k = 0; k < 3; ++k) e[j] += (double)local.basis[3 * axis + k] * parent.values[4 * k + j];
        a[j] = actual.values[4 * axis + j], el += e[j] * e[j], al += a[j] * a[j];
      }
      if (!(el > 1e-12) || !(al > 1e-12)) { axes = false; break; } /* a folded part: its position alone */
      for (unsigned j = 0; j < 3; ++j) dot += e[j] * a[j];
      trace += dot / sqrt(el * al);
    }
    const double c = (trace - 1) / 2;
    const float here_m = (float)sqrt(gap), here_deg = axes ? (float)(acos(c > 1 ? 1 : c < -1 ? -1 : c) * 57.29577951308232) : 0;
    if (!isfinite(here_m) || !isfinite(here_deg)) return false;
    if (here_m > *m) *m = here_m;
    if (here_deg > *degrees) *degrees = here_deg;
  }
  return mounted;
}
static void mounted_elsewhere(const Units *u, Tree *tree);
/* The gun's units: the gun on the rig, its attachments, and units mounted on its matrices from elsewhere. false: none read. */
static bool gun_tree(const Units *u, Tree *tree) {
  tree->count = 0;
  if (u->gun_away || !u->weapon || !collect(u->world, u->rig, u->weapon, u->weapon_ref, 0, tree) || !tree->count) return false;
  mounted_elsewhere(u, tree);
  return true;
}
/* The most any part is off its mount (mount_gap), over the parts that could be read: the gun on the rig's socket (gun_*), and
 * every other unit on the gun (part_*); *parts: how many were read. */
static void tree_float(const Units *u, float *gun_m, float *gun_deg, float *part_m, float *part_deg, uint32_t *parts) {
  Tree tree;
  *gun_m = *gun_deg = *part_m = *part_deg = 0, *parts = 0;
  if (!gun_tree(u, &tree)) return;
  for (unsigned i = 0; i < tree.count; ++i) {
    float pm, pd;
    if (!part_owner(u->world, &tree.units[i]) || !mount_gap(&tree.units[i], &pm, &pd)) continue;
    ++*parts;
    float *m = i ? part_m : gun_m, *deg = i ? part_deg : gun_deg;
    if (pm > *m) *m = pm;
    if (pd > *deg) *deg = pd;
  }
}
/* Round 73 (the user, 2026-11-29: "the hand, grip, muzzle attachment, and optic float off the weapon when moving"): after this
 * mod's writes in a frame, every unit of the gun that is not where its parent now puts it is updated, parents first (the gun on
 * the rig's socket, then its attachments, then units mounted on it from elsewhere), so the gun's units are drawn together and
 * the reach aims at the grip where the gun is. A part not mounted as expected is skipped with its descendants. The number
 * updated; -1: an engine call faulted. */
static int keep_gun_together(const Units *u, const Api *a) {
  Tree tree;
  if (d.tree_off || !gun_tree(u, &tree)) return 0;
  int updated = 0;
  for (unsigned i = 0; i < tree.count; ++i) {
    const Part *part = &tree.units[i];
    bool current = false;
    if (!part_owner(u->world, part) || !mount_current(part, &current)) {
      while (i + 1 < tree.count && tree.units[i + 1].depth > part->depth) ++i;
      continue;
    }
    if (current) continue;
    if (!update(a, u->world, part->ref)) return -1;
    d.stats.pieces++, updated++;
  }
  if (updated > 0) d.vis.seen.tree_frames++, d.vis.seen.tree_updates += (uint32_t)updated;
  return updated;
}

/* ---- putting the game's values back (graft:147-179 graft_restore_graph) ---- */
/* Only a changed unit generation is a positive observation that the rig is gone (retired generation_retired). */
static bool generation_retired(uint32_t ref) {
  uintptr_t registry, generations;
  uint32_t count, index = ref & 0x3fffff;
  uint8_t generation;
  return ptr(mem()->exe + FP_REGISTRY, &registry) && u32(registry + 0x98, &count) && count <= 0x400000 && index < count &&
         ptr(registry + 0xa0, &generations) && rd(generations + index, &generation, 1) && generation != (uint8_t)(ref >> 22);
}
/* true: no joint holds a value of this mod any more. false: could not be done now; everything is kept
 * for the next try. evaluate false (round 81, the quiet put-back of the alone reach after the draw): the records only, no
 * World.update_unit of the rig, its arm units or the gun; the game's own next evaluation brings the worlds back. */
static bool restore_with(bool evaluate) {
  if (!d.owned) return true;
  if (!generation_retired(d.own_ref)) {
    uintptr_t locals, world, worlds;
    Api a;
    if (unit(d.own_ref) != d.own_rig || !ptr(d.own_rig + L_UNIT_WORLD, &world) || world != d.own_world || !ptr(d.own_rig + L_UNIT_LOCALS, &locals) ||
        locals != d.own_locals || !ptr(d.own_rig + L_UNIT_WORLDS, &worlds) || worlds != d.own_worlds || !api(&a))
      return false;
    for (unsigned i = 0; i < OWNED_LOCALS; ++i) {
      if (!(d.owned & (UINT64_C(1) << i))) continue;
      TfpGraftLocal now;
      if (!rd(locals + (uintptr_t)d.own_node[i] * sizeof now, &now, sizeof now)) return false;
      const TfpGraftLocal game = tfp_graft_underlying(true, &d.original[i], &d.applied[i], now);
      if (!memcmp(&game, &now, 48)) continue;
      if (!d.host.set_local(d.host.user, a.set_local, d.own_ref, d.own_node[i], &game)) return false;
      d.stats.joints++;
    }
    if (evaluate || (d.owned & VAULT_ROOT_BIT)) {
      if (!update(&a, world, d.own_ref) || !refresh_arms(&a, world, d.own_rig, worlds, d.own_arms, d.own_arm_count)) return false;
      /* The evaluated gun and optic in the same frame. A gun already returned to the body belongs to its new parent. */
      if (update_weapon(&a, world, &d.attachments) < 0) return false;
    }
    if (d.own_reach) d.stats.reach_restores++;
    else d.stats.restores++;
  }
  d.owned = 0, d.attachments.count = 0, d.own_reach = false;
  return true;
}
static bool restore(void) { return restore_with(true); }

/* ---- proofs ---- */
/* hold false: the proof as it always was. hold true (arm_drive.h): the gun's own conditions do not refuse;
 * they set gun_away instead. s may then be a player snapshot, whose weapon_unit is 0. */
static uint32_t prove(uintptr_t world, const TfpSnapshot *s, bool hold, Units *out) {
  Units u = {.world = world, .body_ref = s->body, .rig_ref = s->viewmodel, .weapon_ref = s->weapon_unit,
             .weapon_descriptor = s->weapon_component_descriptor, .weapon_entity = s->weapon,
             .avatar_owner = s->avatar_owner, .avatar = s->avatar, .avatar_index = s->avatar_index};
  uintptr_t unit_world, names, links, parent, external, rig_worlds, camera, context = s->context;
  uint64_t resource;
  uint32_t count, socket, eye, link, camera_ref;
  uint8_t physics = 0;
  /* view:208-210: the avatar's ragdoll flag outlives the gun attachment */
  if (!rd(u.avatar_owner + B_AVATAR_PHYSICS + (uintptr_t)u.avatar_index * 0x78, &physics, 1)) return TFP_ARM_SNAPSHOT;
  if (physics & 0x10) return TFP_ARM_RAGDOLL;
  /* view:493-509 resolve_rig, :520-531 */
  u.body = unit(u.body_ref), u.rig = unit(u.rig_ref), u.weapon = unit(u.weapon_ref);
  if (!u.body || !u.rig || (!u.weapon && !hold) || u.body == u.rig) return TFP_ARM_UNITS;
  if (!rd(u.rig + L_UNIT_RESOURCE, &resource, 8) || resource != B_RIG_RESOURCE || !u32(u.rig + L_UNIT_NODES, &count) || count != TFP_GRAFT_RIG_NODES ||
      !ptr(u.rig + L_UNIT_NAMES, &names) || !u32(names + TFP_GRAFT_RIG_SOCKET * 4, &socket) || socket != TFP_GRAFT_NAME_SOCKET ||
      !u32(names + TFP_GRAFT_RIG_EYE * 4, &eye) || eye != TFP_GRAFT_NAME_RIG_EYE || !ptr(u.rig + L_UNIT_WORLDS, &rig_worlds))
    return TFP_ARM_UNITS;
  if (!ptr(u.rig + L_UNIT_WORLD, &unit_world) || unit_world != world || !ptr(u.body + L_UNIT_WORLD, &unit_world) || unit_world != world)
    return TFP_ARM_WORLD;
  if (!u.weapon) u.gun_away = true; /* hold only (see above) */
  else if (!ptr(u.weapon + L_UNIT_WORLD, &unit_world) || unit_world != world) {
    if (!hold) return TFP_ARM_WORLD;
    u.gun_away = true;
  }
  /* view:758-766: the gun's root is linked to the rig's socket, the camera's to the rig's eye */
  else if (!ptr(u.weapon + L_UNIT_PARENT, &parent) || parent != u.rig || !ptr(u.weapon + L_UNIT_LINKS, &links) || !u32(links, &link) ||
           link != (((uint32_t)TFP_GRAFT_RIG_SOCKET << 16) | 2u) || !ptr(u.weapon + L_UNIT_EXTERNAL, &external) || external != rig_worlds) {
    if (!hold) return TFP_ARM_WEAPON;
    u.gun_away = true;
  }
  if (!u32(context + L_CONTEXT_CAMERA_UNIT, &camera_ref) || !(camera = unit(camera_ref)) || camera == u.rig || !ptr(camera + L_UNIT_PARENT, &parent) ||
      parent != u.rig || !ptr(camera + L_UNIT_LINKS, &links) || !u32(links, &link) || link != (((uint32_t)TFP_GRAFT_RIG_EYE << 16) | 2u))
    return TFP_ARM_CAMERA;
  u.camera = camera, u.camera_ref = camera_ref;
  *out = u;
  return TFP_ARM_NONE;
}
/* The gun's own conditions are not asked: in a hold, and while ready for one (arm_drive.h). */
static bool lenient(void) { return d.hold || d.ready; }
static bool same_units(const Units *a, const Units *b) {
  /* In a hold the gun is not part of what a binding is for: the map joins the body and the rig, and the entry
   * alignment is the rig's own socket. So the gun leaving, returning or being another does not unbind. */
  const bool any_gun = lenient();
  return a->world == b->world && a->body == b->body && a->rig == b->rig && (any_gun || a->weapon == b->weapon) && a->body_ref == b->body_ref &&
         a->rig_ref == b->rig_ref && (any_gun || a->weapon_ref == b->weapon_ref) && a->avatar_owner == b->avatar_owner &&
         a->avatar_index == b->avatar_index;
}
static bool body_matrices(uintptr_t body, TfpGraftMatrix *out) { /* graft:92-96 */
  uintptr_t p;
  return ptr(body + L_UNIT_WORLDS, &p) && rd(p, out, 64 * sizeof *out) &&
         rd(p + 64 * sizeof *out, out + 64, (TFP_GRAFT_BODY_NODES - 64) * sizeof *out);
}
/* The avatar's appearance rows: three armour layers, slots 6 and 7 of each are the arms (graft:135-144). Read at the bind and
 * again on every driven draw (round 83: a body re-dressed under the same rig names other pieces). false: not readable. */
static bool arm_rows(const Units *u, uint32_t *arms, uint8_t *layer, uint8_t *slot, unsigned *count) {
  uint32_t parts[30];
  if (!rd(u->avatar_owner + B_AVATAR_PARTS + (uintptr_t)u->avatar_index * 0x1b8 + 0xdc, parts, sizeof parts)) return false;
  unsigned n = 0;
  for (unsigned group = 0; group < 3; ++group)
    for (unsigned side = 6; side <= 7; ++side) {
      uint32_t ref = parts[group * 10 + side];
      if (!ref || ref == UINT32_MAX) continue;
      unsigned i = 0;
      while (i < n && arms[i] != ref) ++i;
      if (i == n) layer[n] = (uint8_t)group, slot[n] = (uint8_t)side, arms[n++] = ref;
    }
  *count = n;
  return true;
}
/* graft:210-229 graft_bind_rig, graft:135-144 graft_arm_units */
static unsigned body_arm_ancestor(const uint32_t *links, unsigned left, unsigned right) {
  bool ancestors[TFP_GRAFT_BODY_NODES] = {0};
  while ((links[left] & 65535) == 1 && (links[left] >> 16) < left) {
    left = links[left] >> 16;
    ancestors[left] = true;
  }
  while ((links[right] & 65535) == 1 && (links[right] >> 16) < right) {
    right = links[right] >> 16;
    if (ancestors[right]) return right;
  }
  return 0;
}

static bool bind(const Units *u) {
  static uint32_t bn[TFP_GRAFT_BODY_NODES], bl[TFP_GRAFT_BODY_NODES], fn[TFP_GRAFT_RIG_NODES], fl[TFP_GRAFT_RIG_NODES];
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES], fp[TFP_GRAFT_RIG_NODES];
  uint32_t body_count, fp_count;
  uintptr_t bnames, blinks, fnames, flinks, fworlds, locals;
  d.bound = false;
  d.grip.has_held_fingers = false;
  if (!u32(u->rig + L_UNIT_NODES, &fp_count) || fp_count != TFP_GRAFT_RIG_NODES || !ptr(u->rig + L_UNIT_NAMES, &fnames) ||
      !ptr(u->rig + L_UNIT_LINKS, &flinks) || !ptr(u->rig + L_UNIT_WORLDS, &fworlds) || !ptr(u->rig + L_UNIT_LOCALS, &locals) ||
      !rd(fnames, fn, sizeof fn) || !rd(flinks, fl, sizeof fl) || !rd(fworlds, fp, sizeof fp))
    return false;
  if (d.bend) {
    /* The test bend needs the rig only: the retired map's first joint, node 10, is l_shoulder under the root. */
    if (fn[TFP_GRAFT_RIG_ROOT] != TFP_GRAFT_NAME_RIG_ROOT || fn[10] != TFP_GRAFT_NAME_L_SHOULDER || fl[10] != ((7u << 16) | 1u)) return false;
    memset(&d.map, 0, sizeof d.map);
    d.map.fp[0] = 10, d.map.parent[0] = 7;
    d.joints = 1;
  } else {
    if (!u32(u->body + L_UNIT_NODES, &body_count) || body_count != TFP_GRAFT_BODY_NODES || !ptr(u->body + L_UNIT_NAMES, &bnames) ||
        !ptr(u->body + L_UNIT_LINKS, &blinks) || !rd(bnames, bn, sizeof bn) || !rd(blinks, bl, sizeof bl) || !body_matrices(u->body, body) ||
        !tfp_graft_view_node(fl, &d.view) || !tfp_graft_view(body, &fp[d.view]) || !tfp_graft_bind(&d.map, bn, bl, fn, fl, body, fp))
      return false;
    d.joints = TFP_GRAFT_JOINTS;
    d.body_torso = body_arm_ancestor(bl, d.map.body[0], d.map.body[20]);
    tfp_grip_fingers_find(&d.map, fn, &d.grip.fingers); /* not found: the fingers stay the body's */
  }
  if (!arm_rows(u, d.arms, d.arm_layer, d.arm_slot, &d.arm_count)) return false;
  d.units = *u, d.locals = locals, d.bound_bend = d.bend, d.aligned = false, d.bound = true;
  d.stats.binds++;
  return true;
}

/* ---- the resting weapon pose (arm_drive.h tfp_arm_drive_set_rest) ---- */
static void apart(const TfpGraftMatrix *a, const TfpGraftMatrix *b, float *m, float *degrees) {
  float distance = 0, trace = 0;
  for (unsigned i = 0; i < 3; ++i) {
    distance += (a->values[12 + i] - b->values[12 + i]) * (a->values[12 + i] - b->values[12 + i]);
    for (unsigned j = 0; j < 3; ++j) trace += a->values[4 * i + j] * b->values[4 * i + j];
  }
  const float c = (trace - 1) / 2;
  *m = sqrtf(distance), *degrees = acosf(c > 1 ? 1 : c < -1 ? -1 : c) * 57.29578f;
}
/* Rotation the shorter way round, position straight (tfp_graft_mix). false: not rigid. */
static bool mix(const TfpGraftMatrix *from, const TfpGraftMatrix *to, float weight, TfpGraftMatrix *out) {
  TfpGraftLocal a = {0}, b;
  tfp_graft_set_local(&a, from);
  if (!tfp_graft_mix(&a, to, weight, &b)) return false;
  *out = tfp_graft_local_matrix(&b);
  return true;
}
/* The rig's socket local an alignment shows for the body's socket `source` (tfp_graft_pose's three lines). */
static TfpGraftMatrix socket_of(const TfpGraftMatrix *grip, const TfpGraftMatrix *alignment, const TfpGraftMatrix *source) {
  TfpGraftMatrix m = tfp_graft_product(source, alignment);
  return tfp_graft_product(grip, &m);
}
/* any: no alignment for this stance, then the weapon's standing one, then any of the weapon's. */
static Kept *kept_find(const Units *u, uint32_t weapon, unsigned stance, bool any) {
  Kept *other = NULL;
  for (Kept *k = d.kept; k < d.kept + KEPT; ++k) {
    if (!k->has || k->world != u->world || k->body != u->body || k->body_ref != u->body_ref || k->weapon != weapon) continue;
    if (k->stance == stance) return k;
    if (any && (!other || k->stance == TFP_ARM_REST_STAND)) other = k;
  }
  return other;
}
static void use(const TfpGraftMatrix *grip, const TfpGraftMatrix *alignment, bool eased) {
  /* nothing to ease to what is already held (a measurement confirmed in place) */
  d.easing = eased && d.now && (d.easing || memcmp(grip, &d.map.grip, sizeof *grip) || memcmp(alignment, &d.map.alignment, sizeof *alignment));
  if (d.easing) d.from_grip = d.map.grip, d.from_alignment = d.map.alignment, d.ease_at = d.now; /* from what is shown, an ease under way included */
  else d.map.grip = *grip, d.map.alignment = *alignment;
  d.to_grip = *grip, d.to_alignment = *alignment;
}
static void aligned(uint32_t how, uint32_t weapon, unsigned stance, uint64_t rest_ms, float m, float degrees) {
  /* (.retake stays 0: only the retake in align() names one) */
  d.stats.align = (TfpArmDriveAlign){.count = d.stats.align.count + 1, .how = how, .weapon = weapon, .stance = stance,
                                     .rest_ms = rest_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)rest_ms, .key = d.key, .moved_m = m, .moved_degrees = degrees,
                                     .eased = d.easing};
}
static bool within(const TfpGraftMatrix *a, const TfpGraftMatrix *b, float limit_m, float limit_degrees) {
  float m, degrees;
  apart(a, b, &m, &degrees);
  return m <= limit_m && degrees <= limit_degrees; /* a NaN: not within */
}
/* The body is at rest and has been still for long enough: one measurement of this stretch of stillness. whole: the
 * stretch has lasted LONG_MS and nothing is kept for the weapon. source, shown: the body's socket in the head's frame,
 * the rig's own socket local. */
static void measure(const Units *u, const TfpGraftMatrix *body, const TfpGraftLocal *base, const TfpGraftMatrix *source, const TfpGraftMatrix *shown,
                    uint32_t weapon, bool whole) {
  TfpGraft fresh = d.map;
  float m, degrees;
  fresh.grip = d.to_grip;
  tfp_graft_grip(&fresh, body, base, &fresh.grip); /* not rigid: the grip in use stays */
  if (!tfp_graft_align(&fresh, body, &base[TFP_GRAFT_JOINTS - 1])) return; /* tried again on the next frame */
  d.measured = true, d.measured_long = whole;
  d.seen.measured++;
  const Kept now = {.has = true, .world = u->world, .body = u->body, .body_ref = u->body_ref, .weapon = weapon, .key = d.key, .stance = d.rest,
                    .grip = fresh.grip, .alignment = fresh.alignment, .source = *source};
  Kept *k = kept_find(u, weapon, d.rest, false);
  /* Within the sway of the rest the kept one was measured in: nothing to correct, and nothing to confirm later. */
  if (k && within(source, &k->source, FAR_M, FAR_DEGREES)) {
    d.last.has = false;
    return;
  }
  const bool agrees = d.last.has && d.last.world == now.world && d.last.body == now.body && d.last.body_ref == now.body_ref && d.last.weapon == weapon &&
                      d.last.stance == now.stance && d.last.key == now.key && within(source, &d.last.source, STILL_M, STILL_DEGREES);
  const TfpGraftMatrix in_use = socket_of(&d.to_grip, &d.to_alignment, source);
  apart(&in_use, shown, &m, &degrees);
  /* In place of a kept one, only a pose the body left and came back to: the sway of a held pose (an ammo check held
   * for seconds) ends one stretch of stillness and begins the next in the same place, and that is one visit. */
  if (k && agrees && !d.left) return;
  if (!agrees && !(whole && !k)) {
    /* Once: remembered for the next one. Shown only where nothing better is: nothing kept, and no tentative one from
     * about this place already. */
    d.last = now, d.left = false;
    if (k || (d.tentative && within(source, &d.tentative_at, FAR_M, FAR_DEGREES))) return;
    use(&now.grip, &now.alignment, true);
    d.tentative = true, d.tentative_at = *source, d.used = 0;
    aligned(TFP_ARM_ALIGN_TENTATIVE, weapon, d.rest, d.now - d.still_since, m, degrees);
    return;
  }
  if (!k) {
    for (k = d.kept; k < d.kept + KEPT && k->has; ++k) {}
    if (k == d.kept + KEPT) k = &d.kept[d.kept_next++ % KEPT];
  }
  *k = now;
  d.last.has = false, d.tentative = false;
  use(&k->grip, &k->alignment, true);
  d.used = (unsigned)(k - d.kept) + 1;
  aligned(TFP_ARM_ALIGN_REST, weapon, d.rest, d.now - d.still_since, m, degrees);
}
/* Each driven frame, before the pose: which alignment the map holds. base: the game's own values of the 42 joints. */
static bool align(const Units *u, const TfpGraftMatrix *body, const TfpGraftLocal *base) {
  const TfpGraftLocal *own = &base[TFP_GRAFT_JOINTS - 1];
  const uint32_t weapon = u->gun_away ? 0 : u->weapon_ref;
  float m = 0, degrees = 0;
  bool retaken = false;
  /* The gun is back on this frame and a rest alignment is kept for it: the branch for another gun below takes the kept
   * one, which replaces the provisional one. Nothing is taken again first: what the kept one moved is measured from
   * the alignment that was shown, and the frame has one record. (That branch ends what the binding owed.) */
  const unsigned to_stance = d.rest ? d.rest : d.cur_stance;
  const bool kept_now = d.aligned && weapon && (weapon != d.cur_weapon || to_stance != d.cur_stance) && kept_find(u, weapon, to_stance, weapon != d.cur_weapon);
  bool draw_over = d.retake != TFP_ARM_RETAKE_DRAW;
  if (d.aligned && d.retake == TFP_ARM_RETAKE_DRAW) {
    /* Round 84: the draw is over once what this frame would align to stays put (it moves while either the body or the
     * rig is still in its draw). Only where the tick says the stance is a carry that is no rest for its speed or its
     * pitch: a rest measures it anyway (REST_MS), and an action's or the fire button's pose is no carry. A draw that ends
     * where the alignment in use shows the gun owes nothing. */
    TfpGraft fresh = d.map;
    fresh.grip = d.to_grip;
    if (!d.now || !tfp_graft_align(&fresh, body, own)) d.settling = false;
    else if (!d.settling || !within(&fresh.alignment, &d.settle_at, STILL_M, STILL_DEGREES))
      d.settling = true, d.settle_at = fresh.alignment, d.settle_since = d.now;
    else if (d.now - d.settle_since >= DRAW_SETTLE_MS && (d.why == TFP_ARM_WHY_MOVING || d.why == TFP_ARM_WHY_PITCH)) {
      const TfpGraftMatrix anchor = tfp_graft_anchor(&d.map, body);
      const TfpGraftMatrix source = tfp_graft_relative(&body[d.map.body[TFP_GRAFT_JOINTS - 1]], &anchor);
      const TfpGraftMatrix before = socket_of(&d.to_grip, &d.to_alignment, &source), after = socket_of(&fresh.grip, &fresh.alignment, &source);
      if (tfp_graft_rigid(&source) && within(&after, &before, FAR_M, FAR_DEGREES)) d.retake = TFP_ARM_RETAKE_NONE, d.settling = false;
      else draw_over = true;
    }
  }
  if (d.aligned && d.retake && draw_over && d.weight >= 1 && !d.hold && !u->gun_away && !kept_now) {
    /* The first driven frame the copy is fully shown again and no action holds it (in a hold, or with the gun away,
     * the frame is mid-action and no better than the aim pose: the retake stays armed for the frame after). The
     * provisional alignment was taken in the aim pose, where body and rig differ most (src/arm_weight.h), or in the
     * middle of an action, and shown it leaves the rifle displaced at rest until a rest is measured, which a player
     * who keeps moving never gives. Unless a kept or a measured one replaced it meanwhile, it is taken again from
     * this frame (as good as any other provisional one) and eased in from what is shown. */
    const uint32_t why = d.retake;
    d.retake = TFP_ARM_RETAKE_NONE, d.settling = false;
    if (!d.used && !d.tentative) {
      TfpGraft fresh = d.map;
      fresh.grip = d.to_grip;
      if (tfp_graft_align(&fresh, body, own)) {
        const TfpGraftMatrix anchor = tfp_graft_anchor(&d.map, body);
        const TfpGraftMatrix source = tfp_graft_relative(&body[d.map.body[TFP_GRAFT_JOINTS - 1]], &anchor);
        if (tfp_graft_rigid(&source)) {
          const TfpGraftMatrix before = socket_of(&d.to_grip, &d.to_alignment, &source), after = socket_of(&fresh.grip, &fresh.alignment, &source);
          apart(&after, &before, &m, &degrees);
        }
        use(&fresh.grip, &fresh.alignment, true);
        aligned(TFP_ARM_ALIGN_PROVISIONAL, weapon, d.rest, 0, m, degrees);
        d.stats.align.retake = why;
        retaken = true;
        m = degrees = 0;
      } else d.retake = why; /* not rigid on this frame: the next one */
    }
  }
  if (!d.aligned) {
    /* A new binding. This frame may be in the middle of a draw or of any action: what was measured at rest for this
     * weapon is used from the start. With nothing kept, 0.3.37's entry alignment, until the weapon's first rest. */
    Kept *k = weapon ? kept_find(u, weapon, d.rest, true) : NULL;
    if (k) d.map.grip = k->grip, d.map.alignment = k->alignment;
    else if (!tfp_graft_align(&d.map, body, own)) return false;
    use(&d.map.grip, &d.map.alignment, false);
    d.aligned = true, d.still = false, d.tentative = false, d.used = k ? (unsigned)(k - d.kept) + 1 : 0, d.cur_weapon = weapon, d.cur_stance = d.rest;
    aligned(k ? TFP_ARM_ALIGN_KEPT : TFP_ARM_ALIGN_PROVISIONAL, weapon, d.rest, 0, 0, 0);
    /* Provisional, and taken in the middle of an action (a hold, or the gun away), or while the copy is hidden or
     * fading: once more when it is fully shown and no action holds it. A binding that begins again inside a hold
     * owes this whatever the weight, and whatever the binding before it owed. */
    d.retake = k ? TFP_ARM_RETAKE_NONE : d.hold || u->gun_away ? TFP_ARM_RETAKE_ACTION : d.weight < 1 ? TFP_ARM_RETAKE_AIM : TFP_ARM_RETAKE_DRAW;
    d.settling = false; /* round 84: and at full weight with no action, once the draw is over */
  }
  const TfpGraftMatrix anchor = tfp_graft_anchor(&d.map, body);
  const TfpGraftMatrix source = tfp_graft_relative(&body[d.map.body[TFP_GRAFT_JOINTS - 1]], &anchor), shown = tfp_graft_local_matrix(own);
  const TfpGraftMatrix left = tfp_graft_relative(&body[d.map.body[13 - 10]], &anchor); /* l_hand: it works while the gun hand waits */
  if (!tfp_graft_rigid(&source) || !tfp_graft_rigid(&shown) || !tfp_graft_rigid(&left)) return false;
  const unsigned stance = d.rest ? d.rest : d.cur_stance; /* an action between two rests keeps the stance it began in */
  if (weapon && (weapon != d.cur_weapon || stance != d.cur_stance)) {
    /* Another gun on a binding a lease keeps, or another stance: what is kept for it, eased from what is shown.
     * With nothing kept the alignment in use stays; for another gun it then counts as provisional. */
    const bool other_gun = weapon != d.cur_weapon;
    Kept *k = kept_find(u, weapon, stance, other_gun);
    const unsigned index = k ? (unsigned)(k - d.kept) + 1 : 0;
    if (k && index != d.used) {
      const TfpGraftMatrix before = socket_of(&d.to_grip, &d.to_alignment, &source), after = socket_of(&k->grip, &k->alignment, &source);
      apart(&after, &before, &m, &degrees);
      use(&k->grip, &k->alignment, true);
      d.used = index;
      d.retake = TFP_ARM_RETAKE_NONE; /* the provisional alignment is replaced: nothing is owed for it */
      aligned(TFP_ARM_ALIGN_KEPT, weapon, stance, 0, m, degrees);
    } else if (!k && other_gun) {
      d.used = 0;
      /* (taken again on this very frame, for this gun: that record says provisional already, and what it moved) */
      if (!retaken) aligned(TFP_ARM_ALIGN_PROVISIONAL, weapon, stance, 0, 0, 0);
      /* round 84: the old gun's alignment is in use; once this gun's draw is over, taken again (an action owed stays owed) */
      if (!d.retake) d.retake = TFP_ARM_RETAKE_DRAW, d.settling = false;
    }
    d.cur_weapon = weapon, d.cur_stance = stance, d.still = false, d.tentative = false;
  }
  if (d.last.has && !within(&source, &d.last.source, FAR_M, FAR_DEGREES)) d.left = true;
  const bool resting = d.now && d.rest && weapon && !d.hold;
  if (resting) {
    if (!d.still || d.key != d.still_key || !within(&source, &d.still_at[0], STILL_M, STILL_DEGREES) || !within(&left, &d.still_at[1], STILL_M, STILL_DEGREES))
      d.still = true, d.measured = d.measured_long = false, d.still_at[0] = source, d.still_at[1] = left, d.still_since = d.now, d.still_key = d.key;
    else if (!d.measured ? d.now - d.still_since >= REST_MS : !d.measured_long && d.now - d.still_since >= LONG_MS && !kept_find(u, weapon, d.rest, false))
      measure(u, body, base, &source, &shown, weapon, d.measured);
  } else d.still = false;
  if (d.now && weapon) { /* for the log (tfp_arm_drive_rest_take) */
    const TfpGraftMatrix in_use = socket_of(&d.to_grip, &d.to_alignment, &source);
    const uint64_t still = d.still ? d.now - d.still_since : 0;
    apart(&in_use, &shown, &m, &degrees);
    if (!d.seen.frames++ || m < d.seen.least_off_m) d.seen.least_off_m = m;
    if (m > d.seen.most_off_m) d.seen.most_off_m = m;
    if (degrees > d.seen.most_off_degrees) d.seen.most_off_degrees = degrees;
    d.seen.rest_frames += resting, d.seen.weapon = weapon, d.seen.key = d.key, d.seen.rest = d.rest, d.seen.off_m = m, d.seen.off_degrees = degrees;
    d.seen.still_ms = still > UINT32_MAX ? UINT32_MAX : (uint32_t)still;
    if (d.seen.still_ms > d.seen.longest_still_ms) d.seen.longest_still_ms = d.seen.still_ms;
    d.seen.how = d.used ? TFP_ARM_ALIGN_KEPT : d.tentative ? TFP_ARM_ALIGN_TENTATIVE : TFP_ARM_ALIGN_PROVISIONAL;
  }
  if (d.easing) {
    const float t = (float)(d.now - d.ease_at) / EASE_MS;
    if (!(t < 1) || !mix(&d.from_grip, &d.to_grip, t * t * (3 - 2 * t), &d.map.grip) ||
        !mix(&d.from_alignment, &d.to_alignment, t * t * (3 - 2 * t), &d.map.alignment))
      d.map.grip = d.to_grip, d.map.alignment = d.to_alignment, d.easing = false;
  }
  return true;
}

/* ---- the support hand on the weapon's grip (arm_drive.h tfp_arm_drive_set_grip; offhand_grip.h) ---- */
/* The unit's grip nodes, from its names; read again when the unit or its node count is another. NULL: not readable. */
static const GripUnit *grip_unit(const Part *part) {
  static uint32_t names[512];
  uint32_t nodes;
  uintptr_t at;
  if (!u32(part->object + L_UNIT_NODES, &nodes) || !nodes || nodes > 512) return NULL;
  for (unsigned i = 0; i < d.grip.unit_count; ++i)
    if (d.grip.units[i].object == part->object && d.grip.units[i].ref == part->ref && d.grip.units[i].nodes == nodes) return &d.grip.units[i];
  if (!ptr(part->object + L_UNIT_NAMES, &at) || !rd(at, names, nodes * sizeof *names)) return NULL;
  if (d.grip.unit_count == TREE_UNITS) d.grip.unit_count = 0; /* full: begin again (the gun has at most TREE_UNITS) */
  GripUnit *g = &d.grip.units[d.grip.unit_count++];
  *g = (GripUnit){.object = part->object, .ref = part->ref, .nodes = nodes};
  for (uint32_t i = 0; i < nodes && g->count < GRIP_PER_UNIT; ++i)
    if (names[i] == GRIP_NAME) g->node[g->count++] = i;
  /* for the log only: what it is and what it hangs on (a field not read stays 0) */
  uintptr_t links, parent_names;
  uint32_t link = 0, parent_nodes;
  if (!rd(part->object + L_UNIT_RESOURCE, &g->resource, sizeof g->resource)) g->resource = 0;
  if (ptr(part->object + L_UNIT_LINKS, &links) && u32(links, &link)) g->on = link >> 16;
  if (part->parent && u32(part->parent + L_UNIT_NODES, &parent_nodes) && g->on < parent_nodes && ptr(part->parent + L_UNIT_NAMES, &parent_names) &&
      !u32(parent_names + 4 * (uintptr_t)g->on, &g->on_name))
    g->on_name = 0;
  return g;
}
/* Units that hang on one of the gun's nodes without being its children (round 36: the R-4 Hyena's fitted vertical grip
 * was in none of the gun's units): the children of the rig and of the body, and theirs, whose external array is the
 * gun's world matrices. They are added to `tree` after the gun's own, each as if hanging from the gun (Part.parent), which
 * is what grip_in_socket follows. Looked for every ELSEWHERE_MS; in between those found are only checked again. */
static void elsewhere_walk(uintptr_t object, uintptr_t world, uintptr_t gun, uintptr_t gun_worlds, unsigned depth, unsigned *visits) {
  uintptr_t child = 0;
  if (depth > 2 || !rd(object + L_UNIT_CHILD, &child, sizeof child)) return;
  while (child && ++*visits <= ELSEWHERE_VISITS) {
    uint32_t ref;
    uintptr_t external, unit_world;
    if (!u32(child + 8, &ref) || unit(ref) != child) return;
    if (child != gun) {
      if (d.grip.elsewhere_count < GRIP_ELSEWHERE && ptr(child + L_UNIT_EXTERNAL, &external) && external == gun_worlds &&
          ptr(child + L_UNIT_WORLD, &unit_world) && unit_world == world)
        d.grip.elsewhere[d.grip.elsewhere_count].object = child, d.grip.elsewhere[d.grip.elsewhere_count++].ref = ref;
      elsewhere_walk(child, world, gun, gun_worlds, depth + 1, visits);
    }
    if (!rd(child + L_UNIT_SIBLING, &child, sizeof child)) return;
  }
}
static void mounted_elsewhere(const Units *u, Tree *tree) {
  uintptr_t gun_worlds;
  if (!ptr(u->weapon + L_UNIT_WORLDS, &gun_worlds)) return;
  if (d.grip.elsewhere_weapon != u->weapon_ref || !d.now || !d.grip.elsewhere_at || d.now < d.grip.elsewhere_at ||
      d.now - d.grip.elsewhere_at >= ELSEWHERE_MS) {
    unsigned visits = 0;
    d.grip.elsewhere_count = 0, d.grip.elsewhere_at = d.now, d.grip.elsewhere_weapon = u->weapon_ref;
    elsewhere_walk(u->rig, u->world, u->weapon, gun_worlds, 0, &visits);
    if (u->body) elsewhere_walk(u->body, u->world, u->weapon, gun_worlds, 1, &visits); /* the body's: its children only */
  }
  for (unsigned i = 0; i < d.grip.elsewhere_count && tree->count < TREE_UNITS; ++i) {
    const uintptr_t object = d.grip.elsewhere[i].object;
    uintptr_t external, unit_world, graph_owner;
    bool in_tree = false;
    for (unsigned k = 0; k < tree->count; ++k) in_tree |= tree->units[k].object == object;
    if (in_tree || unit(d.grip.elsewhere[i].ref) != object || !ptr(object + L_UNIT_EXTERNAL, &external) || external != gun_worlds ||
        !ptr(object + L_UNIT_WORLD, &unit_world) || unit_world != u->world || !ptr(object + L_UNIT_PARENT, &graph_owner))
      continue;
    tree->units[tree->count++] = (Part){.ref = d.grip.elsewhere[i].ref, .depth = 1, .object = object,
                                      .parent = u->weapon, .graph_owner = graph_owner};
  }
}
/* The grip node `node` of tree unit `index` in the frame of the rig's weapon socket, through each unit's own matrices up
 * to the gun's root and its local record on the socket: a unit the game evaluated a frame behind its parent still gives
 * the relation right. false: a link or a matrix is not as expected. */
static bool grip_in_socket(const Tree *tree, unsigned index, uint32_t node, TfpGraftMatrix *out) {
  TfpGraftMatrix acc, root;
  TfpGraftLocal local;
  uintptr_t worlds, locals, links;
  uint32_t link, nodes;
  if (!ptr(tree->units[index].object + L_UNIT_WORLDS, &worlds) || !rd(worlds + 64 * (uintptr_t)node, &acc, sizeof acc)) return false;
  for (unsigned steps = 0; steps <= 8; ++steps) {
    const Part *part = &tree->units[index];
    if (!ptr(part->object + L_UNIT_WORLDS, &worlds) || !ptr(part->object + L_UNIT_LOCALS, &locals) || !ptr(part->object + L_UNIT_LINKS, &links) ||
        !rd(worlds, &root, sizeof root) || !rd(locals, &local, sizeof local) || !u32(links, &link) || (link & 65535) != 2 || !tfp_graft_rigid(&root))
      return false;
    const TfpGraftMatrix mount = tfp_graft_local_matrix(&local), in_root = tfp_graft_relative(&acc, &root);
    acc = tfp_graft_product(&in_root, &mount); /* in the frame of the parent's node it hangs on */
    if (!index) {
      if (link >> 16 != TFP_GRAFT_RIG_SOCKET || !tfp_graft_rigid(&acc)) return false;
      *out = acc;
      return true;
    }
    unsigned parent = 0;
    while (parent < tree->count && tree->units[parent].object != part->parent) ++parent;
    TfpGraftMatrix socket;
    if (parent >= index || !u32(part->parent + L_UNIT_NODES, &nodes) || link >> 16 >= nodes || !ptr(part->parent + L_UNIT_WORLDS, &worlds) ||
        !rd(worlds + 64 * (uintptr_t)(link >> 16), &socket, sizeof socket) || !tfp_graft_rigid(&socket))
      return false;
    acc = tfp_graft_product(&acc, &socket);
    index = parent;
  }
  return false;
}
/* Round 42b: a grip node's world matrix as the gate and the log are to see it. The gun's own IK_left while this mod has
 * moved it (gik_frame) is where the game keeps it: its parent's world times the game's own record. */
static bool grip_node_world(uintptr_t object, uintptr_t worlds, uint32_t node, TfpGraftMatrix *out) {
  if (d.gik.owned && object == d.gik.object && node == d.gik.own_node) {
    TfpGraftMatrix parent;
    if (!rd(worlds + 64 * (uintptr_t)d.gik.own_parent, &parent, sizeof parent) || !tfp_graft_rigid(&parent)) return false;
    *out = tfp_gik_unmoved(&d.gik.original, &parent);
    return tfp_graft_rigid(out);
  }
  return rd(worlds + 64 * (uintptr_t)node, out, sizeof *out);
}
static void grip_unlatch(void) { d.grip.latched = d.grip.held = d.grip.pinned = d.grip.has_rel = d.grip.has_last = false, d.grip.target_object = 0; }
static float grip_gap(const float *a, const float *b) {
  const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return sqrtf(x * x + y * y + z * z);
}
/* ---- round 38b, the gate's track of the body's hand against the gun ---- */
static void grip_track_reset(void) { d.grip.track_count = d.grip.track_next = 0, d.grip.steady_since = 0; }
/* `hand` (world) in the frame of the rigid node matrix `ref`: its offset along the node's own axes */
static void grip_local(const TfpGraftMatrix *ref, const float *hand, float out[3]) {
  const float v[3] = {hand[0] - ref->values[12], hand[1] - ref->values[13], hand[2] - ref->values[14]};
  for (unsigned k = 0; k < 3; ++k) out[k] = v[0] * ref->values[4 * k] + v[1] * ref->values[4 * k + 1] + v[2] * ref->values[4 * k + 2];
}
/* Round 42b: how far this mod has the gun's own IK_left from where the game keeps it (what it wrote last frame, which the
 * body's hand has followed by now if the body's IK follows the node), along the axes of the gate's frame `ref`; zero
 * while the node is the game's. */
static void gik_commanded(uintptr_t gun, const TfpGraftMatrix *ref, float out[3]) {
  uintptr_t worlds;
  TfpGraftMatrix parent;
  out[0] = out[1] = out[2] = 0;
  if (!d.gik.owned || d.gik.object != gun || !ptr(gun + L_UNIT_WORLDS, &worlds) || !rd(worlds + 64 * (uintptr_t)d.gik.own_parent, &parent, sizeof parent) ||
      !tfp_graft_rigid(&parent))
    return;
  float v[3], w[3];
  for (unsigned k = 0; k < 3; ++k) v[k] = d.gik.applied.position[k] - d.gik.original.position[k];
  for (unsigned i = 0; i < 3; ++i) w[i] = v[0] * parent.values[i] + v[1] * parent.values[4 + i] + v[2] * parent.values[8 + i];
  for (unsigned k = 0; k < 3; ++k) out[k] = w[0] * ref->values[4 * k] + w[1] * ref->values[4 * k + 1] + w[2] * ref->values[4 * k + 2];
}
/* The speed (m/s) from the newest sample at least GRIP_SPEED_MS old (else the oldest there is) to `p`, then `p` kept;
 * -1: no clock or nothing within GRIP_TRACK_MS. `c` (gik_commanded): the hand's speed is also taken with this mod's own
 * move of the node left out (the body's hand on the node goes with it), and the lesser of the two is the hand's: whether
 * the body's hand follows the node or not, the mod's own slide is never read as the hand leaving the gun. */
static float grip_track(const float p[3], const float c[3]) {
  if (!d.now) return -1;
  float mps = -1;
  for (unsigned k = 1; k <= d.grip.track_count; ++k) { /* newest first */
    const unsigned i = (d.grip.track_next + GRIP_TRACK - k) % GRIP_TRACK;
    if (d.grip.track[i].at > d.now || d.now - d.grip.track[i].at > GRIP_TRACK_MS) break;
    const uint64_t age = d.now - d.grip.track[i].at;
    if (!age) continue;
    const float less[3] = {p[0] - c[0], p[1] - c[1], p[2] - c[2]};
    const float then[3] = {d.grip.track[i].p[0] - d.grip.track[i].c[0], d.grip.track[i].p[1] - d.grip.track[i].c[1], d.grip.track[i].p[2] - d.grip.track[i].c[2]};
    mps = fminf(grip_gap(p, d.grip.track[i].p), grip_gap(less, then)) / ((float)age / 1000);
    if (age >= GRIP_SPEED_MS) break;
  }
  const unsigned at = d.grip.track_next;
  d.grip.track[at].at = d.now, memcpy(d.grip.track[at].p, p, sizeof d.grip.track[at].p), memcpy(d.grip.track[at].c, c, sizeof d.grip.track[at].c);
  d.grip.track_next = (at + 1) % GRIP_TRACK;
  if (d.grip.track_count < GRIP_TRACK) d.grip.track_count++;
  return isfinite(mps) ? mps : -1;
}
static void grip_pose_fingers(void);
static void anchor_hold(const TfpGraftMatrix arm[3], const TfpGraftMatrix *node, TfpGraftMatrix *target); /* round 85 */
/* Round 68: K, the change from a grip node's frame to the hand's (src/grip_pose.h), from the node's world matrix and the gun
 * root's; false with the pose off or either not readable (the caller keeps the last K, or the node's own frame). node_g: the
 * node in the gun root's frame, for the log. */
static bool grip_pose_k(uintptr_t gun, const TfpGraftMatrix *node_world, TfpGraftMatrix *k, TfpGraftMatrix *node_g) {
  uintptr_t gun_worlds;
  TfpGraftMatrix root, in_gun;
  if (!d.grip.pose_on || !ptr(gun + L_UNIT_WORLDS, &gun_worlds) || !rd(gun_worlds, &root, sizeof root) || !tfp_graft_rigid(&root) || !tfp_graft_rigid(node_world))
    return false;
  in_gun = tfp_graft_relative(node_world, &root);
  if (node_g) *node_g = in_gun;
  return tfp_grip_pose_k(&d.grip.pose, &in_gun, k);
}
/* Round 42b: a vertical grip is one whose node's Y (down the handle, src/grip_fingers.h) runs down the gun, against the gun
 * root's Z, within GRIP_VERTICAL_DEGREES (the BR-14's standard vertical grip: 5 degrees). y: the node's world Y. */
static bool grip_vertical(uintptr_t gun, const float *y) {
  uintptr_t gun_worlds;
  TfpGraftMatrix root;
  return ptr(gun + L_UNIT_WORLDS, &gun_worlds) && rd(gun_worlds, &root, sizeof root) && tfp_graft_rigid(&root) &&
         -(y[0] * root.values[8] + y[1] * root.values[9] + y[2] * root.values[10]) >= cosf(GRIP_VERTICAL_DEGREES * (float)TFP_OG_PI / 180);
}
/* The reach's clock: seconds since the last frame it ran; none on the first, and after a gap (another camera, a refusal: the
 * poses since were not this mod's), another rig or a change between the drive's reach and the alone one (round 67: their arm
 * poses differ), everything of the reach starts again. */
static double grip_clock(uintptr_t rig, bool alone) {
  double seconds = 0;
  const bool other = d.grip.rig != rig || d.reach_alone != alone;
  if (other || !d.now || !d.grip.at || d.now < d.grip.at || d.now - d.grip.at > 250) {
    if (other || (d.grip.at && (!d.now || d.now < d.grip.at || d.now - d.grip.at > 250))) {
      tfp_offhand_reset(&d.grip.ik), grip_unlatch(), grip_track_reset(), d.grip.finger_weight = 0;
      d.grip.reload_capture = (TfpReloadCapture){0};
      memset(&d.grip.aim_reload, 0, sizeof d.grip.aim_reload);
      memset(&d.grip.reload_arm_pace.timing, 0, sizeof d.grip.reload_arm_pace.timing);
      d.grip.reload_retention = TFP_RELOAD_GRIP_IDLE;
      d.grip.reload_home = d.grip.reload_node_home = 0;
    }
    d.grip.rig = rig;
  } else seconds = (double)(d.now - d.grip.at) / 1000;
  d.grip.at = d.now, d.reach_alone = alone;
  return seconds;
}
static bool native_hand_with_gun(void) {
  return d.vis.entry_m <= TFP_ARM_VIS_LET_GO_M || d.vis.entry_own_m <= TFP_ARM_VIS_LET_GO_M;
}

/* Which grip node the hand is to hold, and where it is as the drive draws the gun: TFP_ARM_GRIP_HELD with *out, the node
 * in the frame of the rig's presentation root (node 7) under the socket local this frame writes; else why not.
 * Two nodes are told apart (round 36). The gate: the node the body's left hand is on, which says the game pins the hand
 * (held, free, the latch and its trailing frame are about it, as before). The target: the node the hand holds, the gate's
 * own when it is on an attachment, else an attachment's when one carries a grip node (the nearest to the gate), else the
 * gate. The R-4 Hyena showed why: the game held the body's hand on the gun's own node, 0.12 to 0.18 m behind every
 * vertical or angled grip's own node (filediver, the units' files), so a hand that followed the body's stopped short of a
 * fitted grip. Only underbarrel grips and pump fore-ends among the attachments carry the node. */
static uint32_t grip_target(const Units *u, const TfpGraftMatrix *body, const TfpGraftMatrix *socket_local, TfpGraftMatrix *out) {
  TfpArmDriveGrip *seen = &d.grip.seen;
  Tree tree = {0};
  if (d.grip.weapon != u->weapon_ref) grip_unlatch(), grip_track_reset(), d.grip.has_rest = false, d.grip.weapon = u->weapon_ref;
  seen->nodes = seen->units = seen->tree_units = seen->listed = 0, seen->found = false, seen->gate_unit = seen->target_unit = -1;
  seen->gate = TFP_ARM_GATE_NONE, seen->gun_mps = -1;
  if (!collect(u->world, u->rig, u->weapon, u->weapon_ref, 0, &tree)) { grip_unlatch(); return TFP_ARM_GRIP_NO_NODE; }
  const unsigned own = tree.count;
  mounted_elsewhere(u, &tree);
  seen->tree_units = tree.count;
  const float *hand = body[d.map.body[TFP_OG_HAND]].values + 12;
  int best = -1, kept = -1, fitted = -1;
  float best_m = FLT_MAX, kept_m = FLT_MAX;
  /* The third-person hand can swing away during a turn or strafe while the native hand keeps holding the gun. */
  const bool native_gate = d.anim.has_left && d.anim.socket_game && d.vis.gun == u->weapon;
  const bool native_fitted = native_gate && d.vis.on && (isfinite(d.vis.entry_m) || isfinite(d.vis.entry_own_m));
  struct { unsigned unit; uint32_t node; float at[3], y[3]; } seen_nodes[TREE_UNITS * GRIP_PER_UNIT];
  unsigned count = 0;
  TfpGraftMatrix ref_w = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}; /* the first grip node found: the frame the gate tracks the body's hand in */
  uintptr_t ref_object = 0;
  for (unsigned i = 0; i < tree.count; ++i) {
    const GripUnit *g = grip_unit(&tree.units[i]);
    if (g && i < TFP_ARM_GRIP_LIST) {
      unsigned on = 0;
      while (on < i && tree.units[on].object != tree.units[i].parent) ++on;
      seen->unit[i] = (TfpArmDriveGripUnit){.resource = g->resource, .nodes = g->nodes, .on = on, .on_node = g->on, .on_name = g->on_name,
                                            .grips = g->count, .grip_node = g->count ? g->node[0] : 0, .elsewhere = i >= own};
      seen->listed = i + 1;
    }
    uintptr_t worlds;
    if (!g || !g->count || !ptr(tree.units[i].object + L_UNIT_WORLDS, &worlds)) continue;
    seen->units++;
    for (unsigned k = 0; k < g->count; ++k) {
      TfpGraftMatrix w;
      if (!grip_node_world(tree.units[i].object, worlds, g->node[k], &w) || !tfp_graft_rigid(&w)) continue;
      seen_nodes[count].unit = i, seen_nodes[count].node = g->node[k];
      memcpy(seen_nodes[count].at, w.values + 12, sizeof seen_nodes[count].at), memcpy(seen_nodes[count].y, w.values + 4, sizeof seen_nodes[count].y);
      if (!count) ref_w = w, ref_object = tree.units[i].object;
      if (i && native_fitted && tree.units[i].object == d.vis.grip && tree.units[i].ref == d.vis.grip_ref && g->node[k] == d.vis.grip_node)
        fitted = (int)count;
      float m = grip_gap(w.values + 12, hand);
      const bool in_use = d.grip.latched && tree.units[i].object == d.grip.object && tree.units[i].ref == d.grip.ref && g->node[k] == d.grip.node;
      if (in_use && d.grip.has_last) m = fminf(m, grip_gap(d.grip.last, hand));
      if (in_use) kept = (int)count, kept_m = m;
      if (m < best_m) best = (int)count, best_m = m;
      count++;
    }
  }
  seen->nodes = count;
  if (!count) { grip_unlatch(); return TFP_ARM_GRIP_NO_NODE; }
  /* For a stock grip, use the native signal only if the verified IK_left is the sole grip candidate. */
  int native_target = fitted;
  if (native_gate && !d.vis.on && count == 1 && !seen_nodes[0].unit && seen_nodes[0].node == d.gik.node &&
      isfinite(d.vis.entry_own_m))
    native_target = 0;
  const bool was_held = d.grip.held;
  if (d.grip.ref_object != ref_object || d.grip.ref_node != seen_nodes[0].node)
    grip_track_reset(), d.grip.has_rest = false, d.grip.ref_object = ref_object, d.grip.ref_node = seen_nodes[0].node;
  float local[3], commanded[3];
  grip_local(&ref_w, hand, local);
  gik_commanded(tree.units[0].object, &ref_w, commanded);
  const uint64_t previous_at = d.grip.track_count ? d.grip.track[(d.grip.track_next + GRIP_TRACK - 1) % GRIP_TRACK].at : 0;
  const float mps = grip_track(local, commanded);
  const float near_m = kept >= 0 ? fminf(best_m, kept_m) : best_m;
  const bool fast = mps > GRIP_FAST_MPS, steady = mps >= 0 && mps <= GRIP_STEADY_MPS, on_node = near_m <= GRIP_PIN_M;
  if (near_m <= GRIP_TAKE_M && steady && !d.grip.action) { if (!d.grip.steady_since) d.grip.steady_since = d.now; }
  else d.grip.steady_since = 0;
  const uint64_t settled = d.grip.steady_since && d.now >= d.grip.steady_since ? d.now - d.grip.steady_since : 0;
  bool hold = false;
  uint32_t gate;
  if (d.grip.action) gate = TFP_ARM_GATE_ACTION;
  else if (native_target >= 0) {
    hold = native_hand_with_gun();
    gate = hold ? TFP_ARM_GATE_RIG_ON : TFP_ARM_GATE_RIG_AWAY;
  }
  else if (was_held && on_node) hold = true, gate = TFP_ARM_GATE_ON_NODE; /* the game pins it: kept however it moves */
  else if (was_held && near_m > GRIP_LEAVE_M) gate = TFP_ARM_GATE_FAR;
  else if (was_held && fast) gate = TFP_ARM_GATE_FAST;
  else if (was_held) hold = true, gate = TFP_ARM_GATE_WITH_GUN;
  else if (on_node && !fast) hold = true, gate = TFP_ARM_GATE_ON_NODE;
  else if (near_m > GRIP_TAKE_M) gate = TFP_ARM_GATE_FAR;
  else if (!steady) gate = TFP_ARM_GATE_MOVING;
  else if (settled < GRIP_SETTLE_MS) gate = TFP_ARM_GATE_SETTLING;
  else if (d.grip.has_rest && grip_gap(local, d.grip.rest) > GRIP_RETURN_M && settled < GRIP_SETTLE_LONG_MS) gate = TFP_ARM_GATE_NOT_AT_REST;
  else hold = true, gate = TFP_ARM_GATE_WITH_GUN;
  seen->gate = gate, seen->gun_mps = mps;
  if (hold && !was_held) seen->taken++;
  if (!hold && was_held)
    seen->let_far += gate == TFP_ARM_GATE_FAR || gate == TFP_ARM_GATE_RIG_AWAY, seen->let_fast += gate == TFP_ARM_GATE_FAST,
    seen->let_action += gate == TFP_ARM_GATE_ACTION;
  if (!hold) { grip_unlatch(); seen->body_m = near_m; return TFP_ARM_GRIP_FREE; }
  if (mps > seen->most_held_mps) seen->most_held_mps = mps;
  /* where the hand rests on this gun: followed while held and steady */
  if (steady && native_target < 0) {
    if (!d.grip.has_rest) memcpy(d.grip.rest, local, sizeof local), d.grip.has_rest = true;
    else if (previous_at && d.now > previous_at) {
      const float a = (float)(1 - exp(-(double)(d.now - previous_at) / 1000 / GRIP_REST_S));
      for (unsigned k = 0; k < 3; ++k) d.grip.rest[k] += a * (local[k] - d.grip.rest[k]);
    }
  }
  /* the node it is latched on stays unless the body's hand is on another, or it is beyond the leave radius of it
   * (retail grip_hand.lua: a foregrip's node 0.0 mm from the hand, the gun's own 17 cm from it) */
  int use = kept;
  float use_m = kept_m;
  if (native_target >= 0) use = native_target, use_m = grip_gap(seen_nodes[native_target].at, hand);
  else if (use < 0 || (best_m <= GRIP_PIN_M && kept_m > GRIP_PIN_M) || kept_m > GRIP_LEAVE_M) use = best, use_m = best_m;
  const Part *part = &tree.units[seen_nodes[use].unit];
  if (use != kept) {
    grip_unlatch();
    d.grip.latched = true, d.grip.object = part->object, d.grip.ref = part->ref, d.grip.node = seen_nodes[use].node;
  }
  memcpy(d.grip.last, seen_nodes[use].at, sizeof d.grip.last), d.grip.has_last = true;
  /* held; and for the reach (offhand_grip.h TfpOffhand.pinned, the walking keep of round 36b) the body's hand counts as
   * on the target whenever the gate holds it: the game keeps it with the gun, wherever the drawn hand swings */
  d.grip.held = true, d.grip.pinned = true;
  /* the target: fixed while the gate and the gun's units are (the nodes are rigid on the gun), so it does not drift. With
   * an attachment's node anywhere on the gun the gun's own is never the target, whichever node the latch keeps (round 36b,
   * E: the BR-14's vertical grip node is 0.084 m from the gun's own, inside GRIP_LEAVE_M) */
  int target = use;
  if (!seen_nodes[use].unit) {
    float near_m = FLT_MAX;
    for (unsigned k = 0; k < count; ++k) {
      const float m = grip_gap(seen_nodes[k].at, seen_nodes[use].at);
      if (seen_nodes[k].unit && m < near_m) target = (int)k, near_m = m;
    }
  }
  const Part *held = &tree.units[seen_nodes[target].unit];
  if (d.grip.target_object != held->object || d.grip.target_ref != held->ref || d.grip.target_node != seen_nodes[target].node) {
    d.grip.target_object = held->object, d.grip.target_ref = held->ref, d.grip.target_node = seen_nodes[target].node;
    d.grip.has_rel = false, d.grip.has_k = false;
  }
  d.grip.attachment = seen_nodes[target].unit != 0;
  d.grip.vertical = d.grip.attachment && grip_vertical(tree.units[0].object, seen_nodes[target].y);
  d.grip.own_object = 0;
  { /* for the log: the gun's own grip node nearest the one held */
    float own_m = FLT_MAX;
    for (unsigned k = 0; k < count; ++k)
      if (!seen_nodes[k].unit && grip_gap(seen_nodes[k].at, seen_nodes[target].at) < own_m)
        own_m = grip_gap(seen_nodes[k].at, seen_nodes[target].at), d.grip.own_object = tree.units[0].object, d.grip.own_node = seen_nodes[k].node;
  }
  seen->found = true, seen->attachment = d.grip.attachment, seen->body_m = use_m;
  seen->gate_unit = (int32_t)seen_nodes[use].unit, seen->gate_node = seen_nodes[use].node;
  seen->target_unit = (int32_t)seen_nodes[target].unit, seen->target_node = seen_nodes[target].node;
  TfpGraftMatrix rel;
  if (grip_in_socket(&tree, seen_nodes[target].unit, seen_nodes[target].node, &rel)) d.grip.rel = rel, d.grip.has_rel = true;
  else if (!d.grip.has_rel) return TFP_ARM_GRIP_STALE;
  if (!d.grip.held) return TFP_ARM_GRIP_FREE;
  *out = tfp_graft_product(&d.grip.rel, socket_local);
  { /* round 68: the hand's pose on the grip, not the node's own turn */
    uintptr_t worlds;
    TfpGraftMatrix w, k;
    if (ptr(held->object + L_UNIT_WORLDS, &worlds) && grip_node_world(held->object, worlds, seen_nodes[target].node, &w) &&
        grip_pose_k(tree.units[0].object, &w, &k, NULL))
      d.grip.k = k, d.grip.has_k = true;
    if (d.grip.pose_on && d.grip.has_k) *out = tfp_graft_product(&d.grip.k, out);
  }
  return TFP_ARM_GRIP_HELD;
}
/* Each driven frame, on the locals about to be written: after the blend with the game's own (round 36b), so the hand
 * is on the grip at any weight. While aiming (weight 0) the blend is the game's own aim pose, and only the left arm (nodes
 * 10, 12, 13) is changed from it: the socket and the right arm stay the game's, so the rifle still rises to the shoulder
 * (src/arm_weight.h) and the eye the game seats by the socket does not move. Until round 36b the reach ran on the copy
 * before the blend and was not asked for while aiming: the game's aim pose then held the hand some 17 cm short of a
 * foregrip (retail grip_hand.lua) and the hand slid there at every aim edge. */
static void grip_frame(const Units *u, const TfpGraftMatrix *body, TfpGraftLocal *mixed) {
  const TfpGraft *m = &d.map;
  TfpArmDriveGrip *seen = &d.grip.seen;
  if (m->fp[TFP_OG_UPPER] != 10 || m->parent[TFP_OG_UPPER] != TFP_GRAFT_RIG_ROOT || m->fp[TFP_OG_FORE] != 12 || m->parent[TFP_OG_FORE] != 10 ||
      m->fp[TFP_OG_HAND] != 13 || m->parent[TFP_OG_HAND] != 12)
    return;
  if (!d.grip.ready) tfp_offhand_reset(&d.grip.ik), d.grip.ready = true;
  const double seconds = grip_clock(u->rig, false); /* time since the last frame (grip_clock says when everything starts again) */
  d.grip.has_hold = d.grip.has_along = false, d.grip.ik.pose_pole = d.grip.ik.has_anchor = d.grip.ik.has_pole = false; /* round 70: the reach with Animated arms off only */
  if (d.anim.on && d.anim.has_left) { /* round 85: the anchored copy's reach hangs from the same shoulder, the elbow down and out from the eye */
    memcpy(d.grip.ik.anchor, d.anim.left_at, sizeof d.grip.ik.anchor), memcpy(d.grip.ik.pole, d.anim.left_pole, sizeof d.grip.ik.pole);
    d.grip.ik.has_anchor = d.grip.ik.has_pole = true;
  }
  uint32_t state;
  TfpGraftMatrix target, arm[3] = {tfp_graft_local_matrix(&mixed[TFP_OG_UPPER]), tfp_graft_local_matrix(&mixed[TFP_OG_FORE]),
                                   tfp_graft_local_matrix(&mixed[TFP_OG_HAND])};
  const TfpGraftMatrix socket = tfp_graft_local_matrix(&mixed[TFP_GRAFT_JOINTS - 1]);
  if (!d.grip.on) state = TFP_ARM_GRIP_OFF;
  else if (d.grip.one_handed) state = TFP_ARM_GRIP_ONE_HANDED;
  else if (u->gun_away || !u->weapon) state = TFP_ARM_GRIP_NO_GUN;
  else state = grip_target(u, body, &socket, &target);
  if (state == TFP_ARM_GRIP_HELD && d.grip.has_rel) {
    const TfpGraftMatrix node = tfp_graft_product(&d.grip.rel, &socket);
    if (d.grip.fingers.fitted_grasp) target = tfp_graft_product(&tfp_vertical_grip_wrist, &node);
    else if (d.anim.on && d.anim.has_left && d.grip.natural_hold) anchor_hold(arm, &node, &target);
  }
  if (state < TFP_ARM_GRIP_NO_GUN) seen->found = false, seen->nodes = seen->units = 0;
  if (state <= TFP_ARM_GRIP_NO_GUN) { /* the gate not asked: what it held is let go, and its track starts again */
    if (d.grip.held && state == TFP_ARM_GRIP_NO_GUN) seen->let_action++; /* the gun put away: a throw, a stratagem, a swap */
    grip_unlatch(), grip_track_reset(), seen->gate = TFP_ARM_GATE_NONE, seen->gun_mps = -1;
  }
  if (d.grip.on) seen->frames++;
  const bool wanted = state == TFP_ARM_GRIP_HELD;
  float to = 0, step = 0, limit = 0, weight = 0, weight_of_reach = 0;
  TfpOffhandResult r = {0};
  d.grip.measure = false;
  if (wanted || d.grip.ik.active || d.grip.ik.weight > 0) {
    d.grip.ik.pinned = wanted && d.grip.pinned; /* walking: the drawn hand swings off a grip the body's hand stays on (round 36b) */
    d.grip.ik.track_target = seen->gate == TFP_ARM_GATE_RIG_ON;
    d.grip.ik.native_carry_return = false;
    d.grip.ik.limit_raise_anchor = false;
    d.grip.ik.share_reach_progress = false;
    r = tfp_offhand_step(&d.grip.ik, &arm[0], &arm[1], &arm[2], wanted ? &target : NULL, wanted, seconds);
    /* the three locals as the reach left them (untouched ones come back bit for bit) */
    tfp_graft_set_local(&mixed[TFP_OG_UPPER], &arm[0]), tfp_graft_set_local(&mixed[TFP_OG_FORE], &arm[1]), tfp_graft_set_local(&mixed[TFP_OG_HAND], &arm[2]);
    to = r.to_target_m, step = r.step_degrees, limit = r.limit_degrees, weight = r.weight;
    if (wanted)
      state = r.reason == TFP_OG_HELD ? TFP_ARM_GRIP_HELD : r.reason == TFP_OG_TOO_FAR || r.reason == TFP_OG_OUT_OF_REACH ? TFP_ARM_GRIP_FAR
              : r.reason == TFP_OG_NOT_RIGID ? TFP_ARM_GRIP_POSE : TFP_ARM_GRIP_EASING;
    seen->cut += r.cut, seen->out_of_reach += r.reason == TFP_OG_OUT_OF_REACH, seen->too_far += r.reason == TFP_OG_TOO_FAR;
    weight_of_reach = r.weight;
    if (d.grip.ik.active && r.body_degrees > seen->body_degrees) seen->body_degrees = r.body_degrees;
  }
  /* drive(): the hand against the gun as drawn, at any weight (round 36b: until then held at full weight only, so the log
   * was blind while aiming): whenever the body's hand is on a node and the one held is known this frame */
  d.grip.measure = (state == TFP_ARM_GRIP_HELD || state == TFP_ARM_GRIP_EASING || state == TFP_ARM_GRIP_FAR || state == TFP_ARM_GRIP_POSE) &&
                   d.grip.latched && d.grip.held && d.grip.target_object;
  d.grip.measure_held = state == TFP_ARM_GRIP_HELD;
  /* round 36b: the hand closed on an attachment's grip, with the reach's weight; never on the gun's own node (the body's
   * fingers suit its handguard). Otherwise what is curled eases out over EASE_S. */
  const bool on_attachment = d.grip.attachment && d.grip.target_object && state >= TFP_ARM_GRIP_NO_NODE;
  if (on_attachment) {
    d.grip.finger_weight = weight_of_reach;
    /* round 42b: where the game's own IK holds the drawn hand (the gun has an IK_left of its own), the hand is on the
     * handle only as far as that node is (its share last frame; none while it is refused): the curl is for the handle,
     * and the body's fingers suit the handguard the hand is on until then */
    if (d.gik.on && d.gik.bound && d.gik.bound_object == u->weapon)
      d.grip.finger_weight = fmin(d.grip.finger_weight, d.gik.owned && d.gik.object == u->weapon ? tfp_gik_share(d.gik.progress) : 0);
    d.grip.thumb = d.grip.thumb_straight && d.grip.vertical ? TFP_GF_THUMB_STRAIGHT : TFP_GF_THUMB_WRAPPED; /* kept while it eases out */
  } else d.grip.finger_weight = fmax(0, d.grip.finger_weight - seconds / TFP_OG_EASE_S);
  grip_pose_fingers();
  tfp_grip_fingers_close(&d.grip.fingers, mixed, d.grip.finger_weight, d.grip.thumb);
  seen->vertical = d.grip.vertical && d.grip.attachment, seen->thumb_straight += d.grip.finger_weight > 0 && d.grip.thumb == TFP_GF_THUMB_STRAIGHT;
  seen->state = state, seen->weight = weight, seen->to_m = wanted ? to : 0;
  seen->reach = wanted ? r.reach_share : 0, seen->shoulder_m = r.shoulder_m;
  if (state == TFP_ARM_GRIP_HELD) {
    seen->held++;
    if (to > seen->most_to_m) seen->most_to_m = to;
    if (r.reach_share > seen->most_reach) seen->most_reach = r.reach_share;
    if (r.shoulder_m > seen->most_shoulder_m) seen->most_shoulder_m = r.shoulder_m;
    if (step > seen->held_step_degrees) seen->held_step_degrees = step;
  }
  if (step >= seen->step_degrees) seen->step_degrees = step, seen->limit_degrees = limit;
}
/* After the rig and the gun are evaluated for the draw (or, where nothing was written, as the game evaluated them): the rig's
 * left hand (node 13) against the grip node it holds, both as drawn. It settles what the solver's own numbers cannot: whether
 * the target was where the gun is drawn (a frame behind, another socket), whether the hand is turned as the node is, whether
 * the fingers are closed (round 36b), and how far the gun's own node is. */
static void palm_point(const TfpGraftMatrix *m, float out[3]) {
  for (unsigned i = 0; i < 3; ++i) out[i] = m->values[12 + i] + .05f * m->values[i];
}
static void grip_drawn(uintptr_t rig_worlds) {
  TfpGraftMatrix hand, grip, own;
  uintptr_t worlds;
  if (!d.grip.measure || !d.grip.target_object || !ptr(d.grip.target_object + L_UNIT_WORLDS, &worlds) || !rd(rig_worlds + 64 * 13, &hand, sizeof hand) ||
      !rd(worlds + 64 * (uintptr_t)d.grip.target_node, &grip, sizeof grip) || !tfp_graft_rigid(&hand) || !tfp_graft_rigid(&grip))
    return;
  TfpArmDriveDrawn *b = d.weight >= 1 ? &d.grip.seen.hip : &d.grip.seen.aim;
  const bool held = d.grip.measure_held;
  float a[3], c[3];
  const TfpOgFrame hf = tfp_og_frame(&hand), gf = tfp_og_frame(&grip);
  palm_point(&hand, a), palm_point(&grip, c);
  const float m = grip_gap(hand.values + 12, grip.values + 12), turn = (float)(tfp_og_angle(hf.r, gf.r) * 180 / TFP_OG_PI), palm = grip_gap(a, c);
  float curl = -1, own_m = -1;
  const TfpGripFingers *f = &d.grip.fingers;
  if (f->ok) {
    TfpGraftMatrix w[4];
    const unsigned nodes[4] = {d.map.fp[f->joint[TFP_GF_MIDDLE][0]], d.map.fp[f->joint[TFP_GF_MIDDLE][1]], d.map.fp[f->joint[TFP_GF_INDEX][0]],
                               d.map.fp[f->joint[TFP_GF_INDEX][1]]};
    bool read = true;
    for (unsigned i = 0; i < 4; ++i) read = read && rd(rig_worlds + 64 * (uintptr_t)nodes[i], &w[i], sizeof w[i]) && tfp_graft_rigid(&w[i]);
    if (read) curl = (float)((tfp_gf_x_degrees(&w[0], &w[1]) + tfp_gf_x_degrees(&w[2], &w[3])) / 2);
  }
  if (d.grip.own_object && ptr(d.grip.own_object + L_UNIT_WORLDS, &worlds) && grip_node_world(d.grip.own_object, worlds, d.grip.own_node, &own) &&
      tfp_graft_rigid(&own))
    own_m = grip_gap(hand.values + 12, own.values + 12);
  b->frames++, b->held += held;
  b->m = m, b->turn = turn, b->palm_m = palm, b->curl = curl, b->own_m = own_m;
  if (held) {
    if (m > b->most_m) b->most_m = m;
    if (turn > b->most_turn) b->most_turn = turn;
    if (palm > b->most_palm_m) b->most_palm_m = palm;
    if (curl >= 0 && (b->held == 1 || curl < b->least_curl)) b->least_curl = curl;
  }
  d.grip.seen.drawn = true;
}

/* ---- round 42b: the game's own left-hand IK, its target moved onto a fitted grip (src/game_ik.h) ---- */
/* The gun's own IK_left node and the node it hangs on, read once per gun object and node count. false: none, or not a leaf
 * with a parent in the gun (*why says which). */
static bool gik_bind(uintptr_t gun, uint32_t *why) {
  static uint32_t names[512], links[512];
  uint32_t nodes;
  uintptr_t at;
  if (!u32(gun + L_UNIT_NODES, &nodes) || !nodes || nodes > 512) { *why = TFP_GIK_UNREAD; return false; }
  if (d.gik.bound && d.gik.bound_object == gun && d.gik.bound_nodes == nodes) return true;
  d.gik.bound = false;
  if (!ptr(gun + L_UNIT_NAMES, &at) || !rd(at, names, nodes * sizeof *names) || !ptr(gun + L_UNIT_LINKS, &at) || !rd(at, links, nodes * sizeof *links)) {
    *why = TFP_GIK_UNREAD;
    return false;
  }
  uint32_t node = nodes;
  for (uint32_t i = 0; i < nodes && node == nodes; ++i)
    if (names[i] == GRIP_NAME) node = i;
  if (node == nodes) { *why = TFP_GIK_NO_OWN; return false; }
  /* a parent in the gun (link kind 1, an earlier node), and no node hanging on it: moving it moves nothing else */
  if ((links[node] & 65535) != 1 || (links[node] >> 16) >= node) { *why = TFP_GIK_NOT_LEAF; return false; }
  for (uint32_t i = 0; i < nodes; ++i)
    if ((links[i] & 65535) == 1 && links[i] >> 16 == node) { *why = TFP_GIK_NOT_LEAF; return false; }
  d.gik.bound = true, d.gik.bound_object = gun, d.gik.bound_nodes = nodes, d.gik.node = node, d.gik.parent = links[node] >> 16;
  return true;
}
/* Whether a unit hangs on the gun's node `node`: a child of the gun linked to it, or a unit mounted from elsewhere on the
 * gun's matrices (mounted_elsewhere: the R-4 Hyena's vertical grip) linked to it; or the gun's children cannot be read.
 * Asked every frame: an attachment can be fitted without the gun changing. */
static bool gik_carries(uintptr_t gun, uint32_t gun_ref, uint32_t node) {
  uintptr_t child = 0, links, external, gun_worlds;
  uint32_t link;
  if (!rd(gun + L_UNIT_CHILD, &child, sizeof child) || !ptr(gun + L_UNIT_WORLDS, &gun_worlds)) return true;
  for (unsigned n = 0; child; ++n) {
    if (n == TREE_UNITS || !ptr(child + L_UNIT_LINKS, &links) || !u32(links, &link)) return true;
    if ((link & 65535) == 2 && link >> 16 == node) return true;
    if (!rd(child + L_UNIT_SIBLING, &child, sizeof child)) return true;
  }
  for (unsigned i = 0; d.grip.elsewhere_weapon == gun_ref && i < d.grip.elsewhere_count; ++i) {
    const uintptr_t object = d.grip.elsewhere[i].object;
    if (unit(d.grip.elsewhere[i].ref) != object || !ptr(object + L_UNIT_EXTERNAL, &external) || external != gun_worlds) continue;
    if (!ptr(object + L_UNIT_LINKS, &links) || !u32(links, &link)) return true;
    if ((link & 65535) == 2 && link >> 16 == node) return true;
  }
  return false;
}
/* The game's own record goes back exactly, now, on the unit and the node it was written to (not the gun bound now). A gun
 * that is no longer this unit in this world, or no longer has the node, has nothing to put back.
 * false: it could not be done now (kept, with the unit and the node, for the next try). */
static bool gik_restore(void) {
  d.gik.progress = 0;
  if (!d.gik.owned) return true;
  uintptr_t world, locals;
  uint32_t nodes;
  if (unit(d.gik.ref) != d.gik.object || !ptr(d.gik.object + L_UNIT_WORLD, &world) || world != d.gik.world ||
      (u32(d.gik.object + L_UNIT_NODES, &nodes) && d.gik.own_node >= nodes)) {
    d.gik.owned = false;
    return true;
  }
  Api a;
  TfpGraftLocal now;
  if (!api(&a) || !ptr(d.gik.object + L_UNIT_LOCALS, &locals) || !rd(locals + 64 * (uintptr_t)d.gik.own_node, &now, sizeof now)) return false;
  const TfpGraftLocal game = tfp_graft_underlying(true, &d.gik.original, &d.gik.applied, now);
  if (memcmp(&game, &now, 48)) {
    d.gun_updated = true;
    if (!d.host.set_local(d.host.user, a.set_local, d.gik.ref, d.gik.own_node, &game) || !update(&a, world, d.gik.ref)) return false;
    d.grip.seen.ik_writes++;
  }
  d.gik.owned = false;
  d.grip.seen.ik_restores++;
  return true;
}
/* Round 63: the grip node a hand holds on this gun, as the game's IK target: an attachment's (never the gun's own; a
 * child of the gun or a unit mounted on its matrices from elsewhere), the one hanging on the gun's underbarrel slot
 * (attach_underbarrel, where the foregrips and vertical grips go) before any other, and among equals the nearest to the
 * gun's own IK_left where the game keeps it: the hand's own place on the gun, so the shortest slide. Pump fore-ends and
 * grips on other slots are taken by the same rule when no underbarrel grip is fitted. 1: *object, *node; 0: none; -1: not read. */
#define GIK_UNDERBARREL UINT32_C(0x7950e36e)
static int gik_choose(const Units *u, uintptr_t *object, uint32_t *ref, uint32_t *node) {
  Tree tree = {0};
  uintptr_t gun_worlds;
  TfpGraftMatrix own;
  if (!collect(u->world, u->rig, u->weapon, u->weapon_ref, 0, &tree) || !tree.count || tree.units[0].object != u->weapon) return -1;
  mounted_elsewhere(u, &tree);
  if (!ptr(u->weapon + L_UNIT_WORLDS, &gun_worlds) || !grip_node_world(u->weapon, gun_worlds, d.gik.node, &own) || !tfp_graft_rigid(&own)) return -1;
  bool found = false, best_slot = false;
  float best_m = FLT_MAX;
  for (unsigned i = 1; i < tree.count; ++i) {
    const GripUnit *g = tree.units[i].object != u->weapon ? grip_unit(&tree.units[i]) : NULL;
    uintptr_t worlds;
    if (!g || !g->count || !ptr(tree.units[i].object + L_UNIT_WORLDS, &worlds)) continue;
    const bool slot = tree.units[i].parent == u->weapon && g->on_name == GIK_UNDERBARREL;
    for (unsigned k = 0; k < g->count; ++k) {
      TfpGraftMatrix w;
      if (!grip_node_world(tree.units[i].object, worlds, g->node[k], &w) || !tfp_graft_rigid(&w)) continue;
      const float m = grip_gap(w.values + 12, own.values + 12);
      if (found && (best_slot && !slot)) continue;
      if (found && best_slot == slot && !(m < best_m)) continue;
      found = true, best_slot = slot, best_m = m, *object = tree.units[i].object, *ref = tree.units[i].ref, *node = g->node[k];
    }
  }
  return found;
}
/* One driven frame, after grip_frame has said whether the hand is held and on which node (round 63: or alone, with the
 * drive off: gik_alone_frame). */
static void gik_frame(const Units *u, const Api *a, bool settle_for_skin) {
  TfpArmDriveGrip *seen = &d.grip.seen;
  double seconds = 0;
  if (d.now && d.gik.at && d.now > d.gik.at && d.now - d.gik.at <= 250) seconds = (double)(d.now - d.gik.at) / 1000;
  d.gik.at = d.now;
  seen->ik_on = d.gik.on;
  /* another gun, or the gun away: the game's own record goes back at once, on the gun it was written to. Where that
   * cannot be done now and the unit lives, nothing of the gun in the hands is bound or written until it is (the record
   * kept is of the first gun's node). */
  if (d.gik.owned && (u->gun_away || !u->weapon || d.gik.ref != u->weapon_ref || d.gik.object != u->weapon || d.gik.world != u->world)) {
    d.gik.has_target = false;
    if (!gik_restore()) { seen->ik_why = TFP_GIK_FAULT, seen->ik_share = 0; return; }
  }
  uint32_t why = TFP_GIK_NONE;
  uintptr_t target_object = 0;
  uint32_t target_node = 0, target_ref = 0;
  int chosen;
  if (!d.gik.on || !d.grip.on) why = TFP_GIK_OFF;
  else if (u->gun_away || !u->weapon || d.grip.one_handed) why = TFP_GIK_NOT_HELD;
  else if (!gik_bind(u->weapon, &why)) {}
  else if ((chosen = gik_choose(u, &target_object, &target_ref, &target_node)) < 0) why = TFP_GIK_UNREAD; /* also brings the units from elsewhere up to date */
  else if (gik_carries(u->weapon, u->weapon_ref, d.gik.node)) why = TFP_GIK_CARRIES;
  else if (d.grip.action) why = TFP_GIK_ACTION;
  else if (d.on && d.grip.held && d.grip.latched && d.grip.attachment && d.grip.target_object && d.grip.target_object != u->weapon)
    target_object = d.grip.target_object, target_node = d.grip.target_node; /* the node the drive's own reach holds: the two agree */
  else if (!chosen && !d.sh.any) why = TFP_GIK_GUN_OWN;
  /* the support hand's offset with no grip fitted: the target is the gun's own IK_left where the game keeps it, moved by the
   * offset (below, once the game's record is read) */
  const bool own_moved = why == TFP_GIK_NONE && !chosen && d.sh.any && !target_object;
  if (own_moved) target_object = u->weapon, target_node = d.gik.node;
  /* the same gun made again with its IK_left on another node: the record kept is of the first */
  if (d.gik.owned && d.gik.bound && d.gik.bound_object == u->weapon && d.gik.own_node != d.gik.node) {
    d.gik.has_target = false;
    if (!gik_restore()) { seen->ik_why = TFP_GIK_FAULT, seen->ik_share = 0; return; }
  }
  if (why == TFP_GIK_OFF || why == TFP_GIK_NO_OWN || why == TFP_GIK_NOT_LEAF || why == TFP_GIK_CARRIES || (why == TFP_GIK_UNREAD && !d.gik.bound) ||
      (why == TFP_GIK_NOT_HELD && (u->gun_away || !u->weapon))) {
    /* switched off, or nothing of this gun to move: back at once, exactly */
    if (!gik_restore()) why = TFP_GIK_FAULT;
    d.gik.has_target = false;
    seen->ik_why = why, seen->ik_share = 0;
    return;
  }
  uintptr_t gun_worlds, gun_locals, grip_worlds;
  TfpGraftMatrix parent, grip;
  const bool want = why == TFP_GIK_NONE;
  if (want && !own_moved) {
    /* the attachment's grip node in the frame of the node the gun's IK_left hangs on, both as evaluated now */
    if (ptr(u->weapon + L_UNIT_WORLDS, &gun_worlds) && rd(gun_worlds + 64 * (uintptr_t)d.gik.parent, &parent, sizeof parent) &&
        tfp_graft_rigid(&parent) && ptr(target_object + L_UNIT_WORLDS, &grip_worlds) &&
        rd(grip_worlds + 64 * (uintptr_t)target_node, &grip, sizeof grip) && tfp_graft_rigid(&grip)) {
      TfpGraftMatrix target = tfp_graft_relative(&grip, &parent);
      if (d.sh.any) { /* the support hand's offset along the gun's axes, in the same frame */
        TfpGraftMatrix root, moved;
        if (rd(gun_worlds, &root, sizeof root) && tfp_graft_rigid(&root)) {
          const TfpGraftMatrix gun = tfp_graft_relative(&root, &parent);
          if (tfp_sh_apply(&target, &gun, d.sh.off, &moved)) target = moved;
        }
      }
      if (tfp_graft_rigid(&target)) {
        if (!d.gik.has_target || d.gik.target_object != target_object || d.gik.target_node != target_node) {
          /* another grip node while the node is on its way or there: it slides from where it was aimed, never jumps */
          if (d.gik.has_target && d.gik.progress > 0)
            d.gik.from = d.gik.shown, d.gik.cross = 0, d.gik.cross_s = tfp_gik_seconds((double)grip_gap(d.gik.shown.values + 12, target.values + 12));
          else d.gik.cross = 1;
          d.gik.target_object = target_object, d.gik.target_node = target_node;
        }
        d.gik.target = target, d.gik.has_target = true;
      } else why = TFP_GIK_UNREAD;
    } else why = TFP_GIK_UNREAD;
  }
  TfpGraftLocal now;
  if (!ptr(u->weapon + L_UNIT_LOCALS, &gun_locals) || !rd(gun_locals + 64 * (uintptr_t)d.gik.node, &now, sizeof now)) {
    seen->ik_why = TFP_GIK_UNREAD, seen->ik_share = 0;
    return;
  }
  /* the game's own record: what this mod saved where the record is still ours, what the game wrote since elsewhere */
  const TfpGraftLocal game = tfp_graft_underlying(d.gik.owned, &d.gik.original, &d.gik.applied, now);
  if (want && own_moved) { /* the gun's own IK_left where the game keeps it, moved by the support hand's offset, in its parent's frame */
    TfpGraftMatrix root, parent, target;
    const TfpGraftMatrix own = tfp_graft_local_matrix(&game);
    if (ptr(u->weapon + L_UNIT_WORLDS, &gun_worlds) && rd(gun_worlds, &root, sizeof root) && tfp_graft_rigid(&root) &&
        rd(gun_worlds + 64 * (uintptr_t)d.gik.parent, &parent, sizeof parent) && tfp_graft_rigid(&parent)) {
      const TfpGraftMatrix gun = tfp_graft_relative(&root, &parent);
      if (tfp_sh_apply(&own, &gun, d.sh.off, &target) && tfp_graft_rigid(&target)) {
        if (!d.gik.has_target || d.gik.target_object != target_object || d.gik.target_node != target_node) {
          if (d.gik.has_target && d.gik.progress > 0)
            d.gik.from = d.gik.shown, d.gik.cross = 0, d.gik.cross_s = tfp_gik_seconds((double)grip_gap(d.gik.shown.values + 12, target.values + 12));
          else d.gik.cross = 1;
          d.gik.target_object = target_object, d.gik.target_node = target_node;
        }
        d.gik.target = target, d.gik.has_target = true;
      } else why = TFP_GIK_UNREAD;
    } else why = TFP_GIK_UNREAD;
  }
  d.gik.own_moved = own_moved && why == TFP_GIK_NONE;
  /* held and read: towards the grip; else back towards the game's own on the last target read. The slide takes the time
   * its length asks (tfp_gik_seconds), so the node's own speed stays at half of what the gate lets go at. */
  const float *far_end = d.gik.target.values + 12;
  const double length = d.gik.has_target ? (double)grip_gap(far_end, game.position) : 0;
  d.gik.progress = tfp_gik_ease(d.gik.progress, why == TFP_GIK_NONE, seconds, tfp_gik_seconds(length));
  const double share = d.gik.has_target ? tfp_gik_share(d.gik.progress) : 0;
  if (!(share > 0)) {
    if (d.gik.owned && !gik_restore()) why = TFP_GIK_FAULT;
    d.gik.progress = 0;
    if (why == TFP_GIK_NONE) why = TFP_GIK_NOT_HELD; /* not reached the first frame of the ease: no time yet */
    seen->ik_why = why, seen->ik_share = 0;
    return;
  }
  TfpGraftMatrix aim = d.gik.target;
  d.gik.cross = tfp_gik_ease(d.gik.cross, true, seconds, d.gik.cross_s);
  if (d.gik.cross < 1) {
    TfpGraftLocal from;
    if (!tfp_gik_pose(&game, &d.gik.from, 1, &from) || !tfp_gik_cross(&from, &d.gik.target, tfp_gik_share(d.gik.cross), &aim)) aim = d.gik.target;
  }
  d.gik.shown = aim;
  TfpGraftLocal out;
  if (!tfp_gik_pose(&game, &aim, share, &out)) {
    if (!gik_restore()) why = TFP_GIK_FAULT;
    seen->ik_why = why == TFP_GIK_NONE ? TFP_GIK_UNREAD : why, seen->ik_share = 0;
    return;
  }
  /* A seated target can change by rounding alone when the attachment and
   * gun are transformed into world space and back. Keep the evaluated
   * record until the target has really moved, measured from the held
   * record each frame so small changes cannot accumulate unnoticed. */
  if (settle_for_skin && want && share == 1 && d.gik.cross == 1 && d.gik.owned && !memcmp(&now, &d.gik.applied, 48)) {
    const TfpGraftMatrix held = tfp_graft_local_matrix(&now), next = tfp_graft_local_matrix(&out);
    if (within(&held, &next, .0001f, .1f)) out = now, d.gik.shown = held;
  }
  if (!d.gik.owned) d.gik.object = u->weapon, d.gik.ref = u->weapon_ref, d.gik.world = u->world, d.gik.own_node = d.gik.node, d.gik.own_parent = d.gik.parent;
  d.gik.original = game;
  if (memcmp(&now, &out, 48)) {
    d.gun_updated = true;
    if (!d.host.set_local(d.host.user, a->set_local, u->weapon_ref, d.gik.node, &out)) {
      seen->ik_why = TFP_GIK_FAULT, seen->ik_share = 0;
      return;
    }
    /* the record is ours from here: the game's goes back from d.gik.original */
    d.gik.applied = out, d.gik.owned = true;
    seen->ik_writes++;
    if (!update(a, u->world, u->weapon_ref)) { seen->ik_why = TFP_GIK_FAULT, seen->ik_share = (float)share; return; }
  } else d.gik.applied = out, d.gik.owned = true;
  const float *g = d.gik.target.values + 12, *o = game.position;
  seen->ik_m = sqrtf((g[0] - o[0]) * (g[0] - o[0]) + (g[1] - o[1]) * (g[1] - o[1]) + (g[2] - o[2]) * (g[2] - o[2]));
  seen->ik_why = why, seen->ik_share = (float)share;
  seen->ik_frames++, seen->ik_full += share >= 1;
  /* the frames with an offset; and the frames whose target is the gun's own IK_left moved by one (no grip fitted), also while
   * it eases back (a reload, the offset gone), so the line never names a fitted grip that is not there */
  seen->ik_hand += d.sh.any;
  seen->ik_hand_own += d.gik.own_moved || (d.gik.has_target && d.gik.target_object == u->weapon);
}

/* ---- round 67: the hand that is drawn (arm_drive.h TfpArmDriveVisible), and the left arm's reach with the drive off ---- */
enum { RIG_HAND = 13 }; /* the rig's l_hand (the map's TFP_OG_HAND, checked where the reach runs) */
enum { RIG_ELBOW = 12 }; /* round 70: the rig's left elbow (the map's TFP_OG_FORE, checked where the reach runs) */
static void vis_point(TfpArmDriveVisPoint *p, float m) {
  if (!isfinite(m)) return;
  if (!p->n || m < p->least_m) p->least_m = m;
  if (!p->n || m > p->most_m) p->most_m = m;
  p->m = m, p->n++;
}
static bool world_of(uintptr_t object, uint32_t node, TfpGraftMatrix *out) {
  uintptr_t worlds;
  return ptr(object + L_UNIT_WORLDS, &worlds) && rd(worlds + 64 * (uintptr_t)node, out, sizeof *out) && tfp_graft_rigid(out);
}

/* Refresh the linked appearance units as well as the skeleton. The
 * skinning of the visible leg otherwise keeps the unadjusted pose. */
static bool crouch_refresh(const CrouchLease *lease, const Api *a, bool applying) {
  if (!update(a, lease->world, lease->ref)) return false;
  for (unsigned i = 0; i < lease->count; ++i) {
    const Part *leg = &lease->legs[i];
    if (!part_owner(lease->world, leg)) {
      if (applying) return false;
      continue;
    }
    if (!update(a, lease->world, leg->ref)) return false;
  }
  return true;
}

bool tfp_arm_drive_crouch_restore(uint64_t world) {
  CrouchLease *lease = &d.crouch.lease;
  if (!lease->written || (world && lease->world != world)) return true;
  if (!generation_retired(lease->ref)) {
    uintptr_t current_world, locals, worlds;
    Api a;
    if (unit(lease->ref) != lease->body || !ptr(lease->body + L_UNIT_WORLD, &current_world) ||
        current_world != lease->world || !ptr(lease->body + L_UNIT_LOCALS, &locals) || locals != lease->locals ||
        !ptr(lease->body + L_UNIT_WORLDS, &worlds) || worlds != lease->worlds || !api(&a)) return false;
    for (unsigned i = 0; i < 2; ++i) {
      if (!(lease->written & (1u << i))) continue;
      TfpGraftLocal current;
      if (!rd(locals + crouch_nodes[i] * sizeof current, &current, sizeof current)) return false;
      const TfpGraftLocal original = tfp_graft_underlying(true, &lease->game[i], &lease->posed[i], current);
      if (memcmp(&current, &original, 48) &&
          !d.host.set_local(d.host.user, a.set_local, lease->ref, crouch_nodes[i], &original)) return false;
    }
    if (!crouch_refresh(lease, &a, false)) return false;
  }
  *lease = (CrouchLease){0};
  ++d.stats.crouch_restores;
  return true;
}

bool tfp_arm_drive_crouch_set(float fov, bool view_enabled) {
  if (!view_enabled) {
    d.crouch.limit = d.crouch.degrees = 0;
    d.crouch.tick = 0;
    return false;
  }
  d.crouch.limit = 15 * fmaxf(0, fminf(1, (fov - 90) / 30));
  return d.crouch.limit > 0 || d.crouch.degrees > 0;
}

static bool crouch_leg_parts(const Units *u, CrouchLease *lease) {
  uint32_t parts[30];
  if (!rd(u->avatar_owner + B_AVATAR_PARTS + (uintptr_t)u->avatar_index * 0x1b8 + 0xdc, parts, sizeof parts)) return false;
  for (unsigned layer = 0; layer < 3; ++layer) {
    const uint32_t ref = parts[layer * 10 + 4];
    if (!ref || ref == UINT32_MAX) continue;
    unsigned i = 0;
    while (i < lease->count && lease->legs[i].ref != ref) ++i;
    if (i < lease->count) continue;
    Part leg = {.ref = ref, .object = unit(ref), .parent = u->body, .graph_owner = u->body};
    if (!leg.object || !part_owner(u->world, &leg)) return false;
    lease->legs[lease->count++] = leg;
  }
  return lease->count > 0;
}

bool tfp_arm_drive_crouch_prepare(uint64_t world, uint64_t now) {
  if (!d.has_host || !tfp_arm_drive_crouch_restore(0) || !(d.crouch.limit > 0 || d.crouch.degrees > 0)) return false;
  TfpSnapshot s;
  Units u;
  /* The snapshot's world is the gameplay registry. The render world
   * is proven separately through the avatar and rig's engine units. */
  if (!tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0) ||
      s.camera_kind != 6 || s.seated || (s.blocked && !s.reloading) ||
      prove((uintptr_t)world, &s, true, &u) != TFP_ARM_NONE) {
    d.crouch.tick = 0;
    d.crouch.degrees = 0;
    return false;
  }
  const unsigned posture = (s.flags[9] >> 5) & 3;
  const float target = posture == 1 && !(s.flags[10] & 2) && !s.aiming && !s.shoulder_aim ? d.crouch.limit : 0;
  const unsigned ms = d.crouch.tick && now >= d.crouch.tick && now - d.crouch.tick <= 50 ?
      (unsigned)(now - d.crouch.tick) : 0;
  d.crouch.tick = now;
  const float step = .095f * ms;
  d.crouch.degrees += fmaxf(-step, fminf(step, target - d.crouch.degrees));
  if (!(d.crouch.degrees > 0)) return false;

  CrouchLease lease = {.body = u.body, .world = world, .ref = u.body_ref};
  TfpGraftMatrix root, parent, thigh, knee, foot, local[2];
  uint64_t resource;
  uintptr_t names, links;
  uint32_t count, chain[3], hashes[3];
  Api a;
  if (!rd(u.body + L_UNIT_RESOURCE, &resource, sizeof resource) || resource != UINT64_C(0x4d1c334d294dfa97) ||
      !u32(u.body + L_UNIT_NODES, &count) || count != TFP_GRAFT_BODY_NODES ||
      !ptr(u.body + L_UNIT_NAMES, &names) || !rd(names + CROUCH_THIGH * 4, hashes, sizeof hashes) ||
      hashes[0] != 0x8e1c9de6 || hashes[1] != 0x8fd2dfec || hashes[2] != 0x8eb19d6a ||
      !ptr(u.body + L_UNIT_LINKS, &links) || !rd(links + CROUCH_THIGH * 4, chain, sizeof chain) ||
      (uint16_t)chain[0] != 1 || (chain[0] >> 16) >= CROUCH_THIGH ||
      chain[1] != ((CROUCH_THIGH << 16) | 1) || chain[2] != ((CROUCH_KNEE << 16) | 1) ||
      !ptr(u.body + L_UNIT_LOCALS, &lease.locals) || !ptr(u.body + L_UNIT_WORLDS, &lease.worlds) ||
      !crouch_leg_parts(&u, &lease) || !api(&a) ||
      !world_of(u.body, 0, &root) || !world_of(u.body, chain[0] >> 16, &parent) ||
      !world_of(u.body, CROUCH_THIGH, &thigh) || !world_of(u.body, CROUCH_KNEE, &knee) || !world_of(u.body, CROUCH_FOOT, &foot) ||
      !tfp_crouch_swivel(&root, &parent, &thigh, &knee, &foot, d.crouch.degrees, local)) {
    ++d.stats.crouch_refused;
    return false;
  }
  for (unsigned i = 0; i < 2; ++i) {
    if (!rd(lease.locals + crouch_nodes[i] * sizeof lease.game[i], &lease.game[i], sizeof lease.game[i])) return false;
    lease.posed[i] = lease.game[i];
    tfp_graft_set_local(&lease.posed[i], &local[i]);
  }
  d.crouch.lease = lease;
  for (unsigned i = 0; i < 2; ++i) {
    d.crouch.lease.written |= 1u << i;
    if (!d.host.set_local(d.host.user, a.set_local, lease.ref, crouch_nodes[i], &lease.posed[i])) {
      ++d.stats.crouch_refused;
      tfp_arm_drive_crouch_restore(world);
      return false;
    }
  }
  TfpGraftMatrix planted;
  if (!crouch_refresh(&lease, &a, true) || !world_of(u.body, CROUCH_FOOT, &planted) ||
      hypotf(hypotf(planted.values[12]-foot.values[12], planted.values[13]-foot.values[13]),
             planted.values[14]-foot.values[14]) > .004f) {
    ++d.stats.crouch_refused;
    tfp_arm_drive_crouch_restore(world);
    return false;
  }
  ++d.stats.crouch_frames;
  d.stats.crouch_degrees = d.crouch.degrees;
  return true;
}
float tfp_arm_drive_crouch_draw_angle(void) {
  return d.crouch.lease.written ? d.stats.crouch_degrees : 0;
}
static void vault_owner(const Units *u, uint32_t mask) {
  if (!d.vault.translation && !(d.vault.rotation && (mask == 0x20 || d.vault.turn.tick))) return;
  if (!d.early_point || !d.bound || d.bound_bend || u->gun_away) {
    d.vault.timing = (TfpVaultMount){0};
    d.vault.turn = (TfpVaultTurn){0};
    return;
  }
  const Units *last = &d.vault.units;
  if (!same_units(u, last) || u->weapon != last->weapon || u->weapon_ref != last->weapon_ref ||
      u->camera != last->camera || u->camera_ref != last->camera_ref) {
    d.vault.turn = (TfpVaultTurn){0};
    d.vault.timing = (TfpVaultMount){0};
  }
  d.vault.units = *u;
}

static bool vault_target(const Units *u, float offset[3]) {
  if (!d.vault.translation || !d.early_point || !d.bound || d.bound_bend || u->gun_away) return false;
  TfpCameraDrawSample sample;
  TfpGraftMatrix camera, eye, receiver;
  if (!d.host.camera_sample || !d.host.camera_sample(u->camera_ref, &sample) ||
      !world_of(u->camera, 0, &camera) ||
      !world_of(u->rig, TFP_GRAFT_RIG_EYE, &eye) || !world_of(u->weapon, 0, &receiver)) {
    d.vault.timing = (TfpVaultMount){0};
    return false;
  }
  return tfp_vault_mount_step(&d.vault.timing, &sample, camera.values + 12, eye.values + 12, receiver.values + 12, offset);
}

static uint32_t vault_action_mask(const TfpSnapshot *s) {
  return s->aiming || s->shoulder_aim || s->reloading || s->seated || s->controller_bytes[5] ? UINT32_MAX : s->mask;
}

static bool vault_turn(const Units *u, uint32_t mask, TfpGraftMatrix *turn) {
  if (!d.vault.rotation || !d.early_point || !d.bound || d.bound_bend || u->gun_away ||
      !tfp_vault_turn_interested(&d.vault.turn, d.now, mask)) return false;
  TfpGraftMatrix root, eye;
  if (!world_of(u->rig, TFP_GRAFT_RIG_ROOT, &root) || !world_of(u->rig, TFP_GRAFT_RIG_EYE, &eye)) {
    d.vault.turn = (TfpVaultTurn){0};
    return false;
  }
  return tfp_vault_turn_step(&d.vault.turn, d.now, mask, &root, &eye, turn);
}

/* The arms and socket descend from node 7. The camera eye descends
 * from node 4, outside this branch. Save the root with the other draw
 * locals and put back the evaluated rig and mounts after the draw. */
static bool vault_apply(const Units *u, const Api *a, const float offset[3], const TfpGraftMatrix *turn) {
  uintptr_t links, locals, worlds;
  uint32_t root_link, eye_link;
  TfpGraftLocal game;
  TfpGraftMatrix parent;
  Tree tree = {0};
  const unsigned root = TFP_GRAFT_RIG_ROOT;
  if (!ptr(u->rig + L_UNIT_LINKS, &links) || !u32(links + 4 * root, &root_link) || root_link != ((5u << 16) | 1) ||
      !u32(links + 4 * TFP_GRAFT_RIG_EYE, &eye_link) || eye_link != ((4u << 16) | 1) ||
      !ptr(u->rig + L_UNIT_LOCALS, &locals) || locals != d.locals || !ptr(u->rig + L_UNIT_WORLDS, &worlds) ||
      !world_of(u->rig, 5, &parent) || !rd(locals + 64 * root, &game, sizeof game) ||
      !gun_tree(u, &tree))
    return true;
  if (d.owned && (d.own_ref != u->rig_ref || d.own_rig != u->rig || d.own_world != u->world ||
                  d.own_locals != locals || d.own_worlds != worlds || (d.owned & VAULT_ROOT_BIT)))
    return false;
  TfpGraftLocal moved = game;
  if (turn) {
    const TfpGraftMatrix local = tfp_graft_local_matrix(&game);
    const TfpGraftMatrix rotated = tfp_graft_product(turn, &local);
    if (!tfp_graft_rigid(&rotated)) return true;
    tfp_graft_set_local(&moved, &rotated);
  }
  if (offset)
    for (unsigned axis = 0; axis < 3; ++axis)
      for (unsigned i = 0; i < 3; ++i)
        moved.position[axis] += offset[i] * parent.values[4 * axis + i];
  d.own_world = u->world, d.own_rig = u->rig, d.own_locals = locals, d.own_worlds = worlds, d.own_ref = u->rig_ref;
  memcpy(d.own_arms, d.arms, sizeof d.own_arms);
  d.own_arm_count = d.arm_count;
  d.attachments = tree;
  d.original[VAULT_ROOT_SLOT] = game, d.applied[VAULT_ROOT_SLOT] = moved, d.own_node[VAULT_ROOT_SLOT] = root;
  d.owned |= VAULT_ROOT_BIT;
  if (!d.host.set_local(d.host.user, a->set_local, u->rig_ref, root, &moved) ||
      !update(a, u->world, u->rig_ref) || !refresh_arms(a, u->world, u->rig, worlds, d.arms, d.arm_count) ||
      update_weapon(a, u->world, &tree) <= 0)
    return false;
  ++d.stats.joints;
  if (offset) memcpy(d.vault.offset, offset, sizeof d.vault.offset);
  else memset(d.vault.offset, 0, sizeof d.vault.offset);
  d.vault.turn_degrees = 0;
  if (turn) {
    const float cosine = (turn->values[0] + turn->values[5] + turn->values[10] - 1) / 2;
    d.vault.turn_degrees = acosf(fmaxf(-1, fminf(1, cosine))) * 57.29578f;
  }
  return true;
}
/* The arm units of the binding (bind(): the avatar's sleeve and glove slots) that hang on this rig with its world matrices as
 * their external array, each with its bone on the rig's left hand: the node linked to rig node 13, else the one named as rig
 * node 13 is. Looked for again only when a unit is another or has another node count. */
static void vis_arms(const Units *u, uintptr_t rig_worlds) {
  static uint32_t links[512], names[512];
  VisArm old[ARM_UNITS];
  const unsigned old_count = d.vis.arm_count;
  memcpy(old, d.vis.arm, sizeof old);
  uint32_t hand_name = 0;
  uintptr_t at;
  if (!ptr(u->rig + L_UNIT_NAMES, &at) || !u32(at + 4 * RIG_HAND, &hand_name)) hand_name = 0;
  d.vis.arm_count = 0;
  d.vis.seen.arm_units = d.vis.seen.hand_bones = 0;
  for (unsigned i = 0; d.bound && i < d.arm_count; ++i) {
    const uint32_t ref = d.arms[i];
    const uintptr_t object = unit(ref);
    uintptr_t parent, external;
    uint32_t nodes;
    if (!object || !ptr(object + L_UNIT_PARENT, &parent) || parent != u->rig || !ptr(object + L_UNIT_EXTERNAL, &external) || external != rig_worlds ||
        !u32(object + L_UNIT_NODES, &nodes) || !nodes || nodes > 512)
      continue;
    VisArm *e = &d.vis.arm[d.vis.arm_count++];
    *e = (VisArm){.object = object, .ref = ref, .nodes = nodes, .node = UINT32_MAX};
    unsigned k = 0;
    while (k < old_count && !(old[k].object == object && old[k].ref == ref && old[k].nodes == nodes)) ++k;
    if (k < old_count) e->node = old[k].node;
    else if (ptr(object + L_UNIT_LINKS, &at) && rd(at, links, nodes * sizeof *links)) {
      for (uint32_t n = 0; n < nodes && e->node == UINT32_MAX; ++n)
        if (links[n] == (((uint32_t)RIG_HAND << 16) | 2u)) e->node = n;
      if (e->node == UINT32_MAX && hand_name && ptr(object + L_UNIT_NAMES, &at) && rd(at, names, nodes * sizeof *names))
        for (uint32_t n = 0; n < nodes && e->node == UINT32_MAX; ++n)
          if (names[n] == hand_name) e->node = n;
    }
    d.vis.seen.arm_units++, d.vis.seen.hand_bones += e->node != UINT32_MAX;
  }
}
/* Round 70: the change from the grip node's frame to the hand's in force this frame: the natural hold's (the reach with
 * Animated arms off), else a pose's (grip_try.txt), else none (the node's own frame). */
static const TfpGraftMatrix *grip_k_now(void) {
  if (d.grip.has_hold) return &d.grip.hold_k;
  return d.grip.pose_on && d.grip.has_k ? &d.grip.k : NULL;
}
/* Round 70: the rig's left arm (nodes 7, 10, 11, 12, 13) in the camera's frame (right, forward, up) at the entry and as
 * written, for the arm line: where the shoulder, the elbow and the hand are seen from the eye. */
static void vis_arm(TfpArmDriveVisible *v, unsigned point) {
  static const unsigned nodes[TFP_ARM_VIS_ARM_NODES] = {7, 10, 11, 12, 13};
  TfpGraftMatrix camera, n;
  if (point > TFP_ARM_VIS_WRITTEN || unit(d.vis.camera_ref) != d.vis.camera || !world_of(d.vis.camera, 0, &camera) || !tfp_graft_rigid(&camera)) return;
  static const unsigned axis[3] = {0, 4, 8}; /* right (X), forward (Y), up (Z): the camera node's axes */
  for (unsigned i = 0; i < TFP_ARM_VIS_ARM_NODES; ++i) {
    if (!rd(d.vis.rig_worlds + 64 * (uintptr_t)nodes[i], &n, sizeof n) || !tfp_graft_rigid(&n)) return;
    for (unsigned k = 0; k < 3; ++k) {
      double at = 0;
      for (unsigned j = 0; j < 3; ++j) at += ((double)n.values[12 + j] - camera.values[12 + j]) * camera.values[axis[k] + j];
      v->arm[point][i][k] = (float)at;
      if (i == 0 && point == TFP_ARM_VIS_ENTRY)
        for (unsigned r = 0; r < 3; ++r) {
          double along = 0;
          for (unsigned j = 0; j < 3; ++j) along += (double)n.values[4 * r + j] * camera.values[axis[k] + j];
          v->root_axes[r][k] = (float)along;
        }
    }
  }
  v->has_arm |= 1u << point;
  v->joint1 = d.map.fp[1], v->joint1_parent = d.map.parent[1];
  v->hold_turn = d.grip.has_hold ? d.grip.hold_turn : 0, v->hold_tilt = d.grip.has_hold ? d.grip.hold_tilt : 0, v->natural = d.grip.has_hold;
  v->pole = d.grip.ik.has_pole ? TFP_REACH_POLE_EYE : d.grip.ik.pose_pole ? TFP_REACH_POLE_POSE : TFP_REACH_POLE_FIXED, v->thumb_forward = d.grip.has_along, v->anchored = d.grip.ik.has_anchor;
  if (point == TFP_ARM_VIS_ENTRY && d.vis.body && unit(d.vis.body_ref) == d.vis.body) { /* the body's own left shoulder, for comparison */
    uintptr_t worlds;
    if (ptr(d.vis.body + L_UNIT_WORLDS, &worlds) && rd(worlds + 64 * (uintptr_t)d.map.body[TFP_OG_UPPER], &n, sizeof n) && tfp_graft_rigid(&n)) {
      for (unsigned k = 0; k < 3; ++k) {
        double at = 0;
        for (unsigned j = 0; j < 3; ++j) at += ((double)n.values[12 + j] - camera.values[12 + j]) * camera.values[axis[k] + j];
        v->body_shoulder[k] = (float)at;
      }
      v->has_body_shoulder = true;
    }
  }
}
static void vis_frame(TfpArmDriveVisible *v, unsigned i, const TfpGraftMatrix *m) {
  for (unsigned r = 0; r < 4; ++r)
    for (unsigned j = 0; j < 3; ++j) v->frame[i][3 * r + j] = m->values[4 * r + j];
  v->has_frame |= 1u << i;
}
/* One of the three points of this draw (arm_drive.h TFP_ARM_VIS_*). Every unit is proven again first: nothing freed is read. */
static void vis_measure(unsigned point) {
  TfpArmDriveVisible *v = &d.vis.seen;
  TfpGraftMatrix hand, grip, bone;
  if (!d.vis.on) return;
  if (unit(d.vis.rig_ref) != d.vis.rig || unit(d.vis.grip_ref) != d.vis.grip) { d.vis.on = false; return; }
  /* Skin carry leaves the rig and glove's worlds native. Their post-write
   * matrices do not measure the prepared palette or its render-side refill. */
  if (point != TFP_ARM_VIS_ENTRY && plant_skin.frame.rig_worlds && plant_skin.frame.mesh[0].worlds == d.vis.rig_worlds) {
    if (point == TFP_ARM_VIS_WRITTEN) v->skin_frames++;
    return;
  }
  if (!rd(d.vis.rig_worlds + 64 * RIG_HAND, &hand, sizeof hand) || !tfp_graft_rigid(&hand) || !world_of(d.vis.grip, d.vis.grip_node, &grip)) return;
  if (point == TFP_ARM_VIS_ENTRY) d.vis.entry_node_m = grip_gap(hand.values + 12, grip.values + 12);
  { /* round 68: measured against the hold the reach aims at (the node with the hand's pose), and every frame in the gun's */
    uintptr_t gun_worlds;
    TfpGraftMatrix root;
    const TfpGraftMatrix *k_now = grip_k_now();
    const bool posed = k_now != NULL;
    if (unit(d.vis.gun_ref) == d.vis.gun && ptr(d.vis.gun + L_UNIT_WORLDS, &gun_worlds) && rd(gun_worlds, &root, sizeof root) && tfp_graft_rigid(&root)) {
      const TfpGraftMatrix in[2] = {tfp_graft_relative(&grip, &root), tfp_graft_relative(&hand, &root)};
      if (point == TFP_ARM_VIS_ENTRY) vis_frame(v, 0, &in[0]);
      vis_frame(v, 2 + point, &in[1]);
      if (point == TFP_ARM_VIS_DRAWN) {
        TfpGraftMatrix camera, held = in[0];
        if (posed) held = tfp_graft_product(k_now, &in[0]);
        vis_frame(v, 1, &held);
        if (unit(d.vis.camera_ref) == d.vis.camera && world_of(d.vis.camera, 0, &camera)) {
          const TfpGraftMatrix c = tfp_graft_relative(&camera, &root);
          vis_frame(v, 5, &c);
        }
      }
    }
    if (posed) grip = tfp_graft_product(k_now, &grip);
  }
  vis_point(&v->hand[point], grip_gap(hand.values + 12, grip.values + 12));
  { /* round 67b: its turn from the grip's node, so a wrong turn is measured, not inferred */
    float m, degrees;
    apart(&hand, &grip, &m, &degrees);
    vis_point(&v->hand_turn[point], degrees);
  }
  if (point == TFP_ARM_VIS_ENTRY) d.vis.entry_m = grip_gap(hand.values + 12, grip.values + 12);
  vis_arm(v, point); /* round 70 */
  if (point == TFP_ARM_VIS_ENTRY) { /* round 74: kept for the copy watch, which the tick arms */
    d.watch.rig = d.vis.rig, d.watch.rig_ref = d.vis.rig_ref, d.watch.glove = 0, d.watch.glove_node = UINT32_MAX, d.watch.arms = 0;
    for (unsigned i = 0; i < d.vis.arm_count && i < ARM_UNITS; ++i) d.watch.arm[d.watch.arms] = d.vis.arm[i].object, d.watch.arm_ref[d.watch.arms++] = d.vis.arm[i].ref;
    for (unsigned i = 0; i < d.vis.arm_count; ++i)
      if (d.vis.arm[i].node != UINT32_MAX) { d.watch.glove = d.vis.arm[i].object, d.watch.glove_ref = d.vis.arm[i].ref, d.watch.glove_node = d.vis.arm[i].node; break; }
  }
  for (unsigned i = 0; i < d.vis.arm_count; ++i) { /* the first arm unit with a bone on the hand: the glove */
    if (d.vis.arm[i].node == UINT32_MAX || unit(d.vis.arm[i].ref) != d.vis.arm[i].object || !world_of(d.vis.arm[i].object, d.vis.arm[i].node, &bone)) continue;
    vis_point(&v->glove[point], grip_gap(bone.values + 12, grip.values + 12));
    if (point == TFP_ARM_VIS_DRAWN) v->glove_off_m = fmaxf(v->glove_off_m, grip_gap(bone.values + 12, hand.values + 12));
    break;
  }
  if (point == TFP_ARM_VIS_WRITTEN) memcpy(d.vis.written, hand.values + 12, sizeof d.vis.written), d.vis.has_written = true;
  if (point != TFP_ARM_VIS_DRAWN) return;
  if (d.vis.has_written && grip_gap(hand.values + 12, d.vis.written) > .01f) v->reposed++;
  TfpGraftMatrix camera;
  if (unit(d.vis.camera_ref) == d.vis.camera && world_of(d.vis.camera, 0, &camera)) {
    float off[3];
    for (unsigned k = 0; k < 3; ++k) off[k] = hand.values[12 + k] - grip.values[12 + k];
    static const unsigned axis[3] = {0, 8, 4}; /* right (X), up (Z), forward (Y): the camera node's axes */
    for (unsigned k = 0; k < 3; ++k)
      v->camera[k] = off[0] * camera.values[axis[k]] + off[1] * camera.values[axis[k] + 1] + off[2] * camera.values[axis[k] + 2];
    v->has_camera = true;
  }
}
/* Round 73: the float at one of the three points: the gun's units from where their parents put them (tree_float). */
static void vis_float(unsigned point) {
  TfpArmDriveVisible *v = &d.vis.seen;
  if (!d.vis.tree_on) return;
  if (unit(d.vis.rig_ref) != d.vis.rig || unit(d.vis.gun_ref) != d.vis.gun) { d.vis.tree_on = false; return; }
  const Units u = {.world = d.vis.world, .rig = d.vis.rig, .rig_ref = d.vis.rig_ref, .weapon = d.vis.gun, .weapon_ref = d.vis.gun_ref,
                   .body = unit(d.vis.body_ref) == d.vis.body ? d.vis.body : 0, .body_ref = d.vis.body_ref};
  float gun_m, gun_deg, m, degrees;
  uint32_t parts;
  tree_float(&u, &gun_m, &gun_deg, &m, &degrees, &parts);
  if (!parts) return;
  vis_point(&v->float_m[point], m), vis_point(&v->float_deg[point], degrees);
  vis_point(&v->gun_m[point], gun_m), vis_point(&v->gun_deg[point], gun_deg);
  v->float_parts = parts;
}
static bool standard_vertical_grip(uintptr_t grip) {
  uintptr_t names;
  uint32_t count, model_name, mesh_name;
  return u32(grip + L_UNIT_NODES, &count) && count == 13 &&
      ptr(grip + L_UNIT_NAMES, &names) && u32(names + 4 * 2, &model_name) && model_name == UINT32_C(0xc4a53c5e) &&
      u32(names + 4 * 12, &mesh_name) && mesh_name == UINT32_C(0x3b086ad5);
}

static bool flashlight_vertical_grip(uintptr_t grip) {
  uintptr_t names;
  uint32_t count, model_name, mesh_name;
  return u32(grip + L_UNIT_NODES, &count) && count == 14 &&
      ptr(grip + L_UNIT_NAMES, &names) && u32(names + 4 * 2, &model_name) && model_name == UINT32_C(0x86fa91f4) &&
      u32(names + 4 * 12, &mesh_name) && mesh_name == UINT32_C(0xf46d5b81);
}
/* The hook's entry, before any write of this mod: which grip node is the fitted one (gik_choose: the one the game's IK target
 * goes to), and the first point. */
static void vis_begin(const Units *u, bool drive_on) {
  TfpArmDriveVisible *v = &d.vis.seen;
  uintptr_t rig_worlds, gun_worlds;
  uint32_t why;
  d.vis.on = false, d.vis.has_written = false, d.vis.has_entry_wrist = false, d.vis.diligence_vertical = false;
  d.vis.adjudicator_vertical_grip = false;
  d.vis.penetrator_vertical = d.vis.eruptor_vertical = d.vis.punisher_pump = false;
  d.grip.fingers.fitted_grasp = false;
  d.grip.fingers.wrapped_liberator_grip = false;
  d.vis.grip = 0, d.vis.entry_node_m = d.vis.entry_m = d.vis.entry_own_m = INFINITY;
  v->frames++, v->drive_frames += drive_on, v->reach_on = d.visible_hand;
  /* A one-handed sidearm can skip the fitted reach entirely. Observe the
   * receiver here so returning to the same rifle starts a fresh raise. */
  if (u->rig_ref != d.vis.rig_ref || u->weapon_ref != d.vis.gun_ref)
    d.grip.raising_fitted_weapon = true;
  /* round 73: the gun's units as the game left them (the float), whether or not a grip is fitted */
  d.vis.tree_on = !u->gun_away && u->weapon, d.vis.world = u->world, d.vis.rig = u->rig, d.vis.rig_ref = u->rig_ref;
  d.vis.gun = u->weapon, d.vis.gun_ref = u->weapon_ref, d.vis.body = u->body, d.vis.body_ref = u->body_ref;
  vis_float(TFP_ARM_VIS_ENTRY);
  if (!ptr(u->rig + L_UNIT_WORLDS, &rig_worlds)) return;
  vis_arms(u, rig_worlds);
  if (d.anim.on) { /* round 85: the copy's meshes for the early refill, with or without a fitted grip (vis_measure sets them again with one) */
    d.watch.rig = u->rig, d.watch.rig_ref = u->rig_ref, d.watch.glove = 0, d.watch.glove_node = UINT32_MAX, d.watch.arms = 0;
    for (unsigned i = 0; i < d.vis.arm_count && i < ARM_UNITS; ++i) d.watch.arm[d.watch.arms] = d.vis.arm[i].object, d.watch.arm_ref[d.watch.arms++] = d.vis.arm[i].ref;
  }
  uintptr_t grip = 0;
  uint32_t grip_ref = 0, grip_node = 0;
  if (u->gun_away || !u->weapon || !gik_bind(u->weapon, &why)) { v->no_grip++; return; }
  const int fitted = gik_choose(u, &grip, &grip_ref, &grip_node);
  TfpGraftMatrix hand, own;
  if (fitted >= 0 && rd(rig_worlds + 64 * RIG_HAND, &hand, sizeof hand) && tfp_graft_rigid(&hand) &&
      ptr(u->weapon + L_UNIT_WORLDS, &gun_worlds)) {
    if (grip_node_world(u->weapon, gun_worlds, d.gik.node, &own) && tfp_graft_rigid(&own))
      d.vis.entry_own_m = grip_gap(hand.values + 12, own.values + 12);
    TfpGraftMatrix receiver;
    if (fitted_reload_return && fitted == 1 && rd(gun_worlds, &receiver, sizeof receiver) && tfp_graft_rigid(&receiver)) {
      const TfpGraftMatrix wrist = tfp_graft_relative(&hand, &receiver);
      memcpy(d.vis.entry_wrist, wrist.values + 12, sizeof d.vis.entry_wrist);
      d.vis.has_entry_wrist = true;
    }
  }
  if (fitted != 1) { v->no_grip++; return; }
  /* Fitted attachment instances can have a zero resource field. Identify
   * the Vertical Grip by its named root and mesh in the 13-node model. */
  uint64_t weapon_asset, receiver_asset;
  const bool standard_vertical = grip_node == 8 && standard_vertical_grip(grip);
  d.grip.fingers.fitted_grasp = standard_vertical && !d.grip.pose_on && d.grip.fingers.ok;
  const bool flashlight_vertical = grip_node == 8 && flashlight_vertical_grip(grip);
  uint32_t grip_nodes;
  const bool pump = grip_node == 6 && u32(grip + L_UNIT_NODES, &grip_nodes) && grip_nodes == 11;
  const bool known_weapon = (standard_vertical || flashlight_vertical || pump) && u->weapon_descriptor &&
      rd(u->weapon_descriptor, &weapon_asset, sizeof weapon_asset);
  d.grip.fingers.wrapped_liberator_grip = standard_vertical && known_weapon && weapon_asset == LIBERATOR_RESOURCE;
  d.vis.penetrator_vertical = standard_vertical && known_weapon && weapon_asset == PENETRATOR_RESOURCE &&
      rd(u->weapon + L_UNIT_RESOURCE, &receiver_asset, sizeof receiver_asset) && receiver_asset == LIBERATOR_RESOURCE;
  d.vis.diligence_vertical = standard_vertical && known_weapon && weapon_asset == DILIGENCE_RESOURCE &&
      rd(u->weapon + L_UNIT_RESOURCE, &receiver_asset, sizeof receiver_asset) && receiver_asset == DILIGENCE_RESOURCE;
  d.vis.eruptor_vertical = standard_vertical && known_weapon && weapon_asset == ERUPTOR_RESOURCE &&
      rd(u->weapon + L_UNIT_RESOURCE, &receiver_asset, sizeof receiver_asset) && receiver_asset == ERUPTOR_RECEIVER;
  d.vis.adjudicator_vertical_grip = (standard_vertical || flashlight_vertical) && known_weapon &&
      weapon_asset == ADJUDICATOR_RESOURCE &&
      rd(u->weapon + L_UNIT_RESOURCE, &receiver_asset, sizeof receiver_asset) && receiver_asset == ADJUDICATOR_RESOURCE;
  d.vis.punisher_pump = pump && known_weapon && weapon_asset == PUNISHER_RESOURCE &&
      rd(u->weapon + L_UNIT_RESOURCE, &receiver_asset, sizeof receiver_asset) && receiver_asset == PUNISHER_RESOURCE;
  d.vis.on = true, d.vis.rig = u->rig, d.vis.rig_ref = u->rig_ref, d.vis.rig_worlds = rig_worlds, d.vis.camera = u->camera, d.vis.camera_ref = u->camera_ref;
  d.vis.body = u->body, d.vis.body_ref = u->body_ref;
  d.vis.grip = grip, d.vis.grip_ref = grip_ref, d.vis.grip_node = grip_node, d.vis.gun = u->weapon, d.vis.gun_ref = u->weapon_ref;
  vis_measure(TFP_ARM_VIS_ENTRY);
  if (isfinite(d.vis.entry_own_m)) vis_point(&v->own, d.vis.entry_own_m);
  uintptr_t locals;
  TfpGraftLocal now;
  if (d.gik.owned && d.gik.object == u->weapon && d.gik.ref == u->weapon_ref && ptr(u->weapon + L_UNIT_LOCALS, &locals) &&
      rd(locals + 64 * (uintptr_t)d.gik.own_node, &now, sizeof now)) {
    if (memcmp(&now, &d.gik.applied, 48)) v->ik_rewritten++;
    else v->ik_kept++;
  }
}
static void hand_trace_reach(const Units *u, const TfpGraftMatrix *root, const TfpGraftMatrix *aim, const TfpGraftMatrix arm[3],
                             const TfpOffhandResult *solve, bool reload_path);
static bool same_rifle_redraw_pending(const Units *u, uint64_t now);

/* The eye can travel quickly relative to the rifle as it leaves ADS.
 * Limit shoulder motion in the rifle's frame before solving the
 * fitted wrist. The wrist can still follow the grip directly. */
static void follow_reach_shoulder(const Units *u, bool settled, unsigned stance, double seconds, double shoulder[3]) {
  TfpGraftMatrix matrix;
  if (!world_of(u->weapon, 0, &matrix) || !tfp_graft_rigid(&matrix)) {
    d.grip.has_receiver_shoulder = false;
    return;
  }
  const TfpOgFrame receiver = tfp_og_frame(&matrix);
  const bool planted = stance && stance == d.grip.receiver_shoulder_stance && d.grip.has_receiver_shoulder;
  d.grip.receiver_shoulder_stance = stance;
  double rel[3], desired[3], delta[3];
  tfp_og_sub(shoulder, receiver.p, rel);
  for (unsigned i = 0; i < 3; ++i) desired[i] = tfp_og_dot(rel, receiver.r[i]);
  tfp_og_sub(desired, d.grip.receiver_shoulder, delta);
  const double gap = tfp_og_len(delta), limit = TFP_OG_SHOULDER_MPS * seconds;
  const bool lagging = settled && d.grip.has_receiver_shoulder && gap > limit;
  if (planted || lagging) {
    if (!planted) {
      d.grip.receiver_shoulder_lagging = true;
      for (unsigned i = 0; i < 3; ++i) d.grip.receiver_shoulder[i] += delta[i] * (limit / gap);
    }
    for (unsigned i = 0; i < 3; ++i) {
      shoulder[i] = receiver.p[i];
      for (unsigned j = 0; j < 3; ++j) shoulder[i] += d.grip.receiver_shoulder[j] * receiver.r[j][i];
    }
  } else memcpy(d.grip.receiver_shoulder, desired, sizeof desired);
  d.grip.has_receiver_shoulder = true;
}

static TfpGraftMatrix reach_wrist(const TfpGraftMatrix arm[3]) {
  const TfpGraftMatrix elbow = tfp_graft_product(&arm[1], &arm[0]);
  return tfp_graft_product(&arm[2], &elbow);
}

/* The fitted contact point carried by a wrist, in the wrist matrix's parent frame. */
static void fitted_palm(const TfpGraftMatrix *wrist, double out[3]) {
  double at[3];
  if (d.grip.fingers.fitted_grasp) tfp_grip_pose_in_hand(&tfp_vertical_grip_wrist, tfp_gf_handle_at, 1, at);
  else if (d.grip.pose_on && d.grip.has_k) tfp_grip_pose_in_hand(&d.grip.k, tfp_gf_handle_at, 1, at);
  else memcpy(at, tfp_gf_handle_at, sizeof at);
  tfp_arm_anchor_point(wrist, at, out);
}

static bool palm_on_handle(const double palm[3]) {
  double error[3];
  tfp_og_sub(palm, tfp_gf_handle_at, error);
  return tfp_og_len(error) <= .001;
}

/* Interpolate the wrist in grip space and solve the blended shoulder and
 * elbow to it. Interpolating the rotations alone can send the wrist in
 * the opposite direction before it reaches the grip. */
static bool aimed_reload_pose(const TfpGraftMatrix from[3], const TfpGraftMatrix to[3],
                              float share, TfpGraftMatrix arm[3]) {
  if (share == 0 || share == 1) {
    memcpy(arm, share == 0 ? from : to, 3 * sizeof *arm);
    return true;
  }
  for (unsigned i = 0; i < 3; ++i)
    if (!mix(&from[i], &to[i], share, &arm[i])) return false;
  const TfpGraftMatrix start = reach_wrist(from), end = reach_wrist(to);
  TfpGraftMatrix wrist;
  if (!mix(&start, &end, share, &wrist)) return false;
  /* When both holds already touch the handle, rotate around the palm.
   * A straight interpolation of the wrist cuts inside the grip on an aim change. */
  double start_palm[3], end_palm[3];
  fitted_palm(&start, start_palm);
  fitted_palm(&end, end_palm);
  if (palm_on_handle(start_palm) && palm_on_handle(end_palm)) {
    double shown[3];
    fitted_palm(&wrist, shown);
    for (unsigned j = 0; j < 3; ++j)
      wrist.values[12 + j] += (float)(start_palm[j] + share * (end_palm[j] - start_palm[j]) - shown[j]);
  }
  const TfpOgFrame local[3] = {tfp_og_frame(&arm[0]), tfp_og_frame(&arm[1]), tfp_og_frame(&arm[2])};
  const TfpOgFrame elbow = tfp_og_then(&local[1], &local[0]), goal = tfp_og_frame(&wrist);
  const double upper = tfp_og_len(local[1].p), fore = tfp_og_len(local[2].p);
  if (!(upper > 1e-4) || !(fore > 1e-4)) return false;
  TfpOffhand solve = {.has_pole = true};
  tfp_og_sub(elbow.p, local[0].p, solve.pole);
  tfp_og_full(&solve, local, local[0].p, local[0].p, elbow.p, upper, fore, &goal, 0, 1);
  if (!solve.has_full) return false;
  for (unsigned i = 0; i < 3; ++i) {
    arm[0].values[12 + i] += (float)solve.full_shift[i];
    for (unsigned row = 0; row < 3; ++row)
      for (unsigned col = 0; col < 3; ++col)
        arm[i].values[4 * row + col] = (float)solve.full[i][row][col];
  }
  const TfpGraftMatrix placed = reach_wrist(arm);
  return grip_gap(placed.values + 12, wrist.values + 12) < .001f;
}

/* Prefer the learned hip pose while it still describes this fitting and
 * stance. The ordinary reach saves its own hip hold for unplanted arms. */
static bool aimed_reload_carry(const Units *u, TfpGraftMatrix pose[3]) {
  if (!d.plant.on || !d.plant.arm[0].has || !d.plant.has_support_grip ||
      (d.plant.stance && d.plant.stance != d.plant.planted_stance) ||
      d.plant.units.weapon_ref != u->weapon_ref || d.plant.fitted_grip != d.vis.grip ||
      d.plant.fitted_ref != d.vis.grip_ref || d.plant.fitted_node != d.vis.grip_node) {
    if (!d.grip.aim_reload.has_carry) return false;
    if (pose) memcpy(pose, d.grip.aim_reload.carry, sizeof d.grip.aim_reload.carry);
    return true;
  }
  if (pose) {
    pose[0] = tfp_graft_relative(&d.plant.locals[TFP_OG_UPPER], &d.plant.support_grip);
    pose[1] = d.plant.locals[TFP_OG_FORE];
    pose[2] = d.plant.locals[TFP_OG_HAND];
  }
  return true;
}

static bool continue_hip_regrip(const Units *u, bool was_returning, float approach, bool chambered_reload) {
  /* A shot can clear reload while the chambered Adjudicator is still
   * reaching. Keep the owned chain moving through the shot. */
  const bool eligible = d.fire ? chambered_reload && d.vis.adjudicator_vertical_grip :
                        approach > TFP_RELOAD_GRIP_APPROACH_M || d.vis.punisher_pump;
  return was_returning && d.grip.ik.return_owned && d.grip.ik.active && d.grip.reload_return_gap > .025f &&
      eligible && aimed_reload_carry(u, NULL);
}

/* At a coarse cadence fire can clear reload on the first draw that
 * reaches the native return window. Require the previous departure
 * and an approach on this draw before advancing the saved pose. */
static bool hip_shot_on_approach(bool chambered_reload, float gap, float approach, float carry_gap) {
  const TfpReloadGrip *reload = &d.grip.reload;
  return d.fire && !d.grip.action && !d.sprinting && chambered_reload && d.vis.adjudicator_vertical_grip &&
      reload->away >= 100 && !reload->returning && d.now > reload->tick && d.now - reload->tick <= 40 &&
      d.grip.aim_reload.reload_pose_at == reload->tick &&
      carry_gap <= .04f && gap < reload->gap &&
      gap <= tfp_reload_node_approach(approach, d.grip.reload_node_home, carry_gap);
}

static bool aimed_reload_departure(const Units *u, bool aiming, bool returning) {
  const bool away = !returning && isfinite(d.vis.entry_m) && d.vis.entry_m >= .28f;
  /* Aim can come in after the magazine hand has started back. The
   * return cue has already seen it leave, so finish in grip space. */
  const bool late_aim = aiming && returning && d.vis.adjudicator_vertical_grip &&
                        d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  return (away || late_aim) && (d.grip.aim_reload.has_hold || aimed_reload_carry(u, NULL));
}

/* Advance the wrist path only as far as the arm can turn this frame.
 * Keep the last drawn chain on the ordinary solver's books so that a
 * canceled reach can yield from the pose that was actually displayed. */
static bool aimed_reload_reach(const Units *u, const TfpGraftMatrix *mount, bool aiming, bool from_drawn, bool native_carry, uint64_t previous_reload_at, double seconds,
                                TfpGraftMatrix arm[3], TfpGraftMatrix *aim, TfpOffhandResult *result) {
  TfpOffhand *ik = &d.grip.ik;
  const bool fresh_reload_motion = previous_reload_at && d.now > previous_reload_at && d.now - previous_reload_at <= 40;
  const bool native_approach = d.grip.aim_reload.departed && aiming && !from_drawn && !ik->return_owned && fresh_reload_motion;
  /* The native draw can advance sharply as the rifle rises late in a
   * chambered reload. Keep the last displayed chain as the reach starts. */
  const bool use_previous_draw = native_approach && d.vis.adjudicator_vertical_grip &&
      d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  if (d.grip.aim_reload.departed && (from_drawn || use_previous_draw)) {
    memcpy(d.grip.aim_reload.drawn, d.grip.aim_reload.reload_pose, sizeof d.grip.aim_reload.drawn);
  } else if (d.grip.aim_reload.departed) {
    TfpGraftMatrix start[3];
    memcpy(start, arm, sizeof start);
    /* The outgoing correction may still be visible during a repeat reload.
     * Start the return from that chain when it still owns the last draw. */
    if (ik->return_owned && ik->active) {
      for (unsigned joint = 0; joint < 3; ++joint)
        for (unsigned axis = 0; axis < 3; ++axis) {
          start[joint].values[12 + axis] = (float)ik->written_position[joint][axis];
          for (unsigned col = 0; col < 3; ++col)
            start[joint].values[4 * axis + col] = (float)ik->o[joint][axis][col];
        }
    }
    if (!tfp_graft_rigid(&start[0]) || !tfp_graft_rigid(&start[1]) || !tfp_graft_rigid(&start[2])) return false;
    memcpy(d.grip.aim_reload.drawn, start, sizeof d.grip.aim_reload.drawn);
    d.grip.aim_reload.drawn[0] = tfp_graft_relative(&start[0], mount);
  }
  TfpGraftMatrix carry[3];
  bool retarget = aiming != d.grip.aim_reload.aiming &&
                  (aiming ? d.grip.aim_reload.has_hold : aimed_reload_carry(u, carry));
  if (retarget && !d.grip.aim_reload.departed && (d.grip.aim_reload.started || d.grip.aim_reload.planted)) {
    /* If the two holds meet at the same handle, finish the current reach.
     * The subsequent wrist rotation can then pivot around the seated palm. */
    const TfpGraftMatrix old_wrist = reach_wrist(d.grip.aim_reload.landing);
    const TfpGraftMatrix new_wrist = reach_wrist(aiming ? d.grip.aim_reload.hold : carry);
    double old_palm[3], new_palm[3];
    fitted_palm(&old_wrist, old_palm);
    fitted_palm(&new_wrist, new_palm);
    if (palm_on_handle(old_palm) && palm_on_handle(new_palm)) {
      retarget = d.grip.aim_reload.planted;
      if (!retarget && d.grip.aim_reload.retained_handoff) {
        /* The palm may already be seated mid-turn. A second Aim edge can
         * reverse the wrist from its displayed pose without another reach. */
        const TfpGraftMatrix drawn = reach_wrist(d.grip.aim_reload.drawn);
        double palm[3];
        fitted_palm(&drawn, palm);
        retarget = palm_on_handle(palm);
      }
      if (retarget) d.grip.aim_reload.retained_handoff = true;
    }
  }
  if (d.grip.aim_reload.departed || retarget) {
    /* The forward hip path starts from the previous draw's owned chain.
     * When fire ends a confirmed approach, the saved pose is also from
     * the preceding draw and can advance on this one. */
    const bool previous_draw = d.grip.aim_reload.departed && !aiming &&
        (from_drawn ? fresh_reload_motion : d.grip.aim_reload.forward_hip);
    memcpy(d.grip.aim_reload.from, d.grip.aim_reload.drawn, sizeof d.grip.aim_reload.from);
    if ((aiming && d.grip.aim_reload.has_hold) || !aimed_reload_carry(u, d.grip.aim_reload.landing))
      memcpy(d.grip.aim_reload.landing, d.grip.aim_reload.hold, sizeof d.grip.aim_reload.landing);
    d.grip.aim_reload.approach_speed = 0;
    if (native_approach) {
      /* Retain the component of the animated wrist's velocity toward the
       * fitted hold. The previous and current wrists are in grip space. */
      const TfpGraftMatrix prior = reach_wrist(d.grip.aim_reload.reload_pose);
      TfpGraftMatrix begin = reach_wrist(d.grip.aim_reload.from);
      if (use_previous_draw) {
        const TfpGraftMatrix native_wrist = reach_wrist(arm);
        begin = tfp_graft_relative(&native_wrist, mount);
      }
      const TfpGraftMatrix end = reach_wrist(d.grip.aim_reload.landing);
      double along = 0;
      const double distance = grip_gap(begin.values + 12, end.values + 12);
      for (unsigned j = 12; j < 15; ++j)
        along += (begin.values[j] - prior.values[j]) * (end.values[j] - begin.values[j]);
      if (distance > .025) {
        const double speed = along * 1000 / (distance * (d.now - previous_reload_at));
        d.grip.aim_reload.approach_speed = (float)fmin(TFP_OG_RELEASE_MPS, fmax(0, speed));
      }
    }
    d.grip.aim_reload.aiming = aiming;
    if (aiming || from_drawn) d.grip.aim_reload.forward_hip = false;
    d.grip.aim_reload.progress = 0;
    d.grip.aim_reload.started = d.now;
    d.grip.aim_reload.departed = d.grip.aim_reload.planted = false;
    if (!previous_draw && !use_previous_draw) seconds = 0;
  }
  const bool canceled = d.grip.aim_reload.canceled;
  const unsigned expiry = canceled ? 850 : 500;
  if (!d.grip.aim_reload.planted && (!d.grip.aim_reload.started || d.now - d.grip.aim_reload.started >= expiry)) {
    d.grip.aim_reload.started = 0;
    return false;
  }
  const TfpGraftMatrix end = reach_wrist(d.grip.aim_reload.landing);
  const TfpGraftMatrix start = reach_wrist(d.grip.aim_reload.from);
  const double speed = canceled ? 2.25 : TFP_OG_RELEASE_MPS;
  /* A verified forward return is already in motion. Use the existing
   * endpoint speed limit and ease out from the approach. */
  const bool forward_hip = d.grip.aim_reload.forward_hip;
  const double travel = grip_gap(start.values + 12, end.values + 12);
  const double duration = forward_hip ? fmax(native_carry ? .10 : .15, 2 * travel / speed)
                                     : fmax(canceled ? .15 : .23, 1.5 * travel / speed);
  const float slope = travel > 0 ? (float)fmin(2, d.grip.aim_reload.approach_speed * duration / travel) : 0;
  const float previous = d.grip.aim_reload.progress;
  float next = fminf(1, previous + (float)(seconds / duration));
  const float limit = (float)fmin(TFP_OG_TURN_DPS * seconds, TFP_OG_TURN_CAP);
  TfpGraftMatrix pose[3];
  memcpy(pose, d.grip.aim_reload.drawn, sizeof pose);
  const TfpGraftMatrix previous_elbow = tfp_graft_product(&pose[1], &pose[0]);
  for (unsigned attempt = 0; next > previous && attempt < 6; ++attempt) {
    const float share = forward_hip ? next * (2 - next) :
        next * next * (3 - 2 * next) + slope * next * (1 - next) * (1 - next);
    TfpGraftMatrix proposed[3];
    if (aimed_reload_pose(d.grip.aim_reload.from, d.grip.aim_reload.landing, share, proposed) &&
        within(&proposed[0], &pose[0], INFINITY, limit) && within(&proposed[1], &pose[1], INFINITY, limit) &&
        within(&proposed[2], &pose[2], INFINITY, limit)) {
      const TfpGraftMatrix elbow = tfp_graft_product(&proposed[1], &proposed[0]);
      if (grip_gap(elbow.values + 12, previous_elbow.values + 12) <= speed * seconds) {
        memcpy(pose, proposed, sizeof pose);
        d.grip.aim_reload.progress = next;
        break;
      }
    }
    next = .5f * (next + previous);
  }
  memcpy(d.grip.aim_reload.drawn, pose, sizeof pose);
  *aim = tfp_graft_product(&end, mount);
  pose[0] = tfp_graft_product(&pose[0], mount);
  for (unsigned i = 0; i < 3; ++i) {
    const TfpOgFrame native = tfp_og_frame(&arm[i]), drawn = tfp_og_frame(&pose[i]);
    memcpy(ik->o[i], drawn.r, sizeof drawn.r);
    memcpy(ik->full[i], drawn.r, sizeof drawn.r);
    memcpy(ik->written_position[i], drawn.p, sizeof drawn.p);
    tfp_og_rmul_t(drawn.r, native.r, ik->c[i]);
    if (!i) tfp_og_sub(drawn.p, native.p, ik->shift);
    arm[i] = pose[i];
  }
  memcpy(ik->full_shift, ik->shift, sizeof ik->shift);
  const float progress = d.grip.aim_reload.progress;
  /* A hand that stayed on the grip keeps its fingers closed while
   * its arm blends back into the ordinary hold. */
  const float weight = d.grip.aim_reload.retained_handoff ? 1.f : progress;
  ik->weight = weight, ik->eased = weight * weight * (3 - 2 * weight);
  ik->active = ik->has_full = ik->return_owned = ik->reaching = true;
  const bool settled = progress >= 1;
  if (settled) d.grip.aim_reload.started = 0, d.grip.aim_reload.planted = true, d.grip.aim_reload.canceled = false;
  *result = (TfpOffhandResult){.reason = settled ? TFP_OG_HELD : TFP_OG_EASING, .weight = (float)ik->eased};
  return true;
}

static ReloadAmmo reload_bolt_ammo(const Units *u, uint32_t *rounds) {
  uintptr_t manager, descriptors, descriptor, magazine, reserve;
  uint64_t receiver, resource;
  uint32_t index, feed[3], stock[2];
  if (!u->weapon_descriptor || !rd(u->weapon + L_UNIT_RESOURCE, &receiver, sizeof receiver))
    return RELOAD_AMMO_UNKNOWN;
  /* Shared receiver units do not identify the equipped weapon. Only use
   * the magazine and chamber cue on verified receiver/descriptor pairs. */
  if (receiver != ADJUDICATOR_RESOURCE) {
    if (!rd(u->weapon_descriptor, &resource, sizeof resource)) return RELOAD_AMMO_UNKNOWN;
    const bool liberator = receiver == LIBERATOR_RESOURCE && (resource == LIBERATOR_RESOURCE || resource == PENETRATOR_RESOURCE);
    const bool eruptor = receiver == ERUPTOR_RECEIVER && resource == ERUPTOR_RESOURCE;
    const bool diligence = receiver == DILIGENCE_RESOURCE && resource == DILIGENCE_RESOURCE;
    if (!liberator && !eruptor && !diligence) return RELOAD_AMMO_UNKNOWN;
  }
  if (!ptr(mem()->game + 0x3326648, &manager) ||
      !fp_map(mem(), manager + 0x20, u->weapon_entity, 4096, &index) ||
      !ptr(manager + 0x38, &descriptors) || !ptr(descriptors + 8u * index, &descriptor) ||
      descriptor != u->weapon_descriptor || !ptr(manager + 0x48, &magazine) || !ptr(manager + 0x50, &reserve) ||
      !rd(magazine + 16u * index, feed, sizeof feed) || !rd(reserve + 12u * index, stock, sizeof stock) ||
      feed[0] != stock[1] || feed[0] > 128 || !ptr(descriptors + 8u * index, &descriptor) ||
      descriptor != u->weapon_descriptor)
    return RELOAD_AMMO_UNKNOWN;
  if (rounds) *rounds = feed[0];
  if (feed[2]) return RELOAD_AMMO_CHAMBERED;
  return feed[0] ? RELOAD_AMMO_MAGAZINE : RELOAD_AMMO_EMPTY;
}

static float reload_carry_gap(void) {
  return d.vis.has_entry_wrist && d.grip.reload_home > 0
      ? grip_gap(d.vis.entry_wrist, d.grip.reload_wrist_home) : INFINITY;
}

static bool reload_follows_unplanted_grip(bool carry_pose) {
  /* Shoulder aim can leave the grip solver in charge of the hand
   * after Steady Arms has yielded its carry blend. */
  return !d.on || (carry_pose && d.vis.penetrator_vertical && d.grip.fingers.fitted_grasp &&
                   !d.grip.thumb_straight && d.plant.arm[0].share == 0);
}

/* The left arm (nodes 10, 12, 13) of the game's own pose reached onto the fitted grip's node in
 * node 7's frame (the rig's presentation root, which nothing of this mod writes), the fingers closed round it; written as the
 * drive writes (the game's record kept for restore() after the draw); only joints that differ. With carry_pose, return the
 * fitted hold for the carry solver and let the drive own the writes and restoration. */
static bool plant_skin_prepare(const Units *u, uintptr_t rig_worlds, const TfpGraftLocal *target,
                               const TfpGraftLocal *native_locals);
static void clear_vertical_grip_on_reload(TfpGraftLocal *target, const TfpGraftMatrix *rig_root);
typedef struct {
  bool active, returning, leaving_bolt, bolt_finished, settled;
} DiligenceRegripDraw;
static void regrip_diligence(TfpGraftLocal *target, const TfpGraftMatrix *rig_root, DiligenceRegripDraw draw, bool aiming);
static void fit_penetrator_seating_wrist(const Units *u, bool reloading, const TfpGraftMatrix *rig_root, TfpGraftLocal *target);
static void keep_reload_trigger_grasp(const Units *u, bool eligible, bool reloading, bool aiming,
                                      const TfpGraftMatrix *root, const TfpGraftMatrix *rig, TfpGraftLocal *target);
static bool grip_return_active(void);
static bool diligence_departure_active(void);
static bool diligence_departure_pacing(void);
static bool liberator_magazine_reaching(void);
enum { DILIGENCE_RETURN_FADE_MS = 160, DILIGENCE_RETURN_END_MS = 210 };
enum { DILIGENCE_HIP_CLEARANCE_FADE_MS = 265, DILIGENCE_HIP_CLEARANCE_END_MS = 360 };
enum { LIBERATOR_EMPTY_RETURN_FADE_MS = 260, LIBERATOR_EMPTY_RETURN_END_MS = 360 };
enum { LIBERATOR_REGRIP_MS = 200, LIBERATOR_BOLT_REGRIP_MS = 235,
       LIBERATOR_POST_MAGAZINE_MS = 300, LIBERATOR_REGRIP_HANDOFF_MS = 580 };

static bool diligence_chambered_return(void) {
  return d.vis.diligence_vertical && d.grip.aim_reload.chambered_return;
}

static void release_diligence_aim_before_bolt(bool reloading, bool aiming) {
  /* An aim press during the magazine reach can end well before the
   * bolt cycle. Let the later return use the hip path in that case. */
  if (reloading && !aiming && d.vis.diligence_vertical && d.grip.fingers.fitted_grasp &&
      !d.grip.thumb_straight && d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY &&
      d.grip.aim_reload.reload_aimed && !d.grip.aim_reload.started &&
      !d.grip.aim_reload.empty_hold.chambered) {
    d.grip.aim_reload.reload_aimed = false;
    d.grip.aim_reload.departed = false;
  }
}

static bool liberator_empty_grip_return(void) {
  return d.grip.aim_reload.grip_return_at && d.grip.aim_reload.liberator_empty_return;
}

static bool liberator_guided_grip_return(void) {
  const EmptyGripHold *hold = &d.grip.aim_reload.empty_hold;
  return !d.grip.thumb_straight &&
      (d.grip.fingers.wrapped_liberator_grip || d.vis.penetrator_vertical) &&
      (d.grip.aim_reload.chambered_return || hold->magazine_unchambered || hold->chambered ||
       d.grip.reload_arm_pace.timing.liberator_regrip.history.start);
}

static void note_grip_return_draw(void) {
  d.grip.aim_reload.grip_return_at = d.now;
  d.grip.aim_reload.chambered_return = d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  d.grip.aim_reload.diligence_hip_return = !d.grip.aim_reload.reload_aimed && !d.on && diligence_chambered_return();
  /* The live reload state clears as the support hand starts its last reach. */
  d.grip.aim_reload.liberator_empty_return =
      d.grip.fingers.wrapped_liberator_grip && d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY;
}

static uint64_t grip_return_end_ms(void) {
  if (liberator_empty_grip_return()) return LIBERATOR_EMPTY_RETURN_END_MS;
  if (liberator_guided_grip_return() && d.grip.reload_arm_pace.timing.liberator_regrip.history.start)
    return LIBERATOR_REGRIP_HANDOFF_MS;
  if (d.grip.aim_reload.diligence_hip_return) return DILIGENCE_HIP_CLEARANCE_END_MS;
  return diligence_chambered_return() ? DILIGENCE_RETURN_END_MS : 120;
}

static void empty_grip_tick(bool allowed, bool reloading, ReloadAmmo ammo) {
  EmptyGripHold *hold = &d.grip.aim_reload.empty_hold;
  if (!allowed || (reloading && !hold->reloading)) *hold = (EmptyGripHold){0};
  if (!allowed) return;
  hold->reloading = reloading;
  hold->magazine_unchambered = reloading && ammo == RELOAD_AMMO_MAGAZINE;
  hold->chambered = reloading && ammo == RELOAD_AMMO_CHAMBERED;
  if (reloading && (hold->chambered || hold->seated)) hold->reload_at = d.now;
}
static void remember_straight_thumb(const TfpGraftLocal *target, const TfpGraftMatrix *wrist,
                                    const TfpGraftMatrix *grip);
static bool support_skin_published;

/* Keep the seated digit pose in wrist space. The scale and flags still
 * come from the current native records. */
static void hold_fitted_fingers(TfpGraftLocal *pose, bool capture) {
  for (unsigned finger = 0; finger < TFP_GF_FINGERS; ++finger)
    for (unsigned bone = 0; bone < 3; ++bone) {
      TfpGraftLocal *current = &pose[d.grip.fingers.joint[finger][bone]];
      TfpGraftLocal *held = &d.grip.held_fingers[finger][bone];
      memcpy(capture ? held : current, capture ? current : held, offsetof(TfpGraftLocal, preserved));
    }
}

static void reach_alone(const Units *u, const Api *a, TfpGraftLocal *carry_pose, bool update_mounts, bool fit_in_socket,
                        bool reloading, bool reload_allowed, bool aiming, DiligenceRegripDraw *deferred_regrip) {
  static TfpGraftLocal current[TFP_GRAFT_RIG_NODES], base[TFP_GRAFT_JOINTS], target[TFP_GRAFT_JOINTS];
  static TfpGraftMatrix rig_now[TFP_GRAFT_RIG_NODES];
  const TfpGraft *m = &d.map;
  TfpArmDriveVisible *v = &d.vis.seen;
  uintptr_t locals, rig_worlds;
  const bool same_grip = d.vis.grip && d.vis.grip == d.grip.settled_grip && d.vis.grip_ref == d.grip.settled_grip_ref &&
                         d.vis.grip_node == d.grip.settled_grip_node && u->weapon_ref == d.grip.settled_weapon_ref;
  d.grip.settled_grip = 0;
  d.grip.fixed_hold = false;
  if (!same_grip) d.grip.has_held_fingers = false;
  d.grip.receiver_shoulder_lagging = false;
  if (!d.visible_hand && !carry_pose) return;
  if (!d.bound || d.bound_bend || d.owned || m->fp[TFP_OG_UPPER] != 10 || m->parent[TFP_OG_UPPER] != TFP_GRAFT_RIG_ROOT || m->fp[TFP_OG_FORE] != 12 ||
      m->parent[TFP_OG_FORE] != 10 || m->fp[TFP_OG_HAND] != RIG_HAND || m->parent[TFP_OG_HAND] != 12)
    return;
  if (!d.grip.ready) tfp_offhand_reset(&d.grip.ik), d.grip.ready = true;
  const double seconds = grip_clock(u->rig, true);
  const bool fitted = d.grip.on && !d.grip.one_handed && !u->gun_away && u->weapon && d.vis.on && d.vis.gun == u->weapon;
  if (u->rig_ref != d.grip.reload_rig || u->weapon_ref != d.grip.reload_weapon ||
      d.vis.grip_ref != d.grip.reload_grip || d.vis.grip_node != d.grip.reload_node) {
    d.grip.reload = (TfpReloadGrip){0};
    d.grip.reload_retention = TFP_RELOAD_GRIP_IDLE;
    d.grip.reload_capture = (TfpReloadCapture){0};
    memset(&d.grip.aim_reload, 0, sizeof d.grip.aim_reload);
    memset(&d.grip.reload_arm_pace.timing, 0, sizeof d.grip.reload_arm_pace.timing);
    d.grip.reload_home = d.grip.reload_node_home = 0;
    d.grip.hip_reload_at = 0;
    d.grip.ik.shoulder_return_s = 0;
    d.grip.ik.pace_shoulder = false;
    d.grip.ik.has_carry_wrist = false;
    d.grip.reload_start_ammo = RELOAD_AMMO_UNKNOWN;
    d.grip.reload_return_gap = 0;
    d.grip.reload_rig = u->rig_ref;
    d.grip.reload_weapon = u->weapon_ref;
    d.grip.reload_grip = d.vis.grip_ref;
    d.grip.reload_node = d.vis.grip_node;
  }
  const bool guided = fitted_reload_return && fitted && (aiming || reload_allowed);
  const bool eruptor_raising = guided && d.vis.eruptor_vertical && d.grip.raising_fitted_weapon &&
      !d.hold && !d.sprinting && !d.fire;
  const bool eruptor_reaching = eruptor_raising && (d.grip.ik.advancing_raise || d.grip.ik.reaching);
  /* The rifle can enter aim while the support hand is still on its way to
   * the grip. A seated magazine with an empty chamber can resume the bolt
   * cycle from that raise. Learn its carry path in aim before reload starts. */
  const bool aimed_bolt_raise = eruptor_raising && aiming && !reloading &&
      reload_bolt_ammo(u, NULL) == RELOAD_AMMO_MAGAZINE;
  /* Learn where the game's wrist sits for this verified fitting. A
   * forward grip can be beyond the fixed radius even in native carry. */
  const bool learn_carry = guided && reload_allowed && !reloading && (same_grip || (eruptor_reaching && !aiming));
  if ((learn_carry || aimed_bolt_raise) &&
      d.vis.has_entry_wrist && isfinite(d.vis.entry_m)) {
    if (learn_carry && same_grip && d.vis.entry_m <= TFP_ARM_VIS_LET_GO_M) {
      d.grip.reload_home = d.vis.entry_m;
      memcpy(d.grip.reload_wrist_home, d.vis.entry_wrist, sizeof d.grip.reload_wrist_home);
    }
    if ((!aiming || aimed_bolt_raise) && !d.grip.action && d.vis.entry_own_m <= TFP_ARM_VIS_LET_GO_M) {
      d.grip.reload_node_home = d.vis.entry_node_m;
      memcpy(d.grip.reload_path_wrist, d.vis.entry_wrist, sizeof d.grip.reload_path_wrist);
    }
  }
  const float carry_gap = reload_carry_gap();
  float return_gap = d.vis.entry_m;
  float approach = tfp_reload_grip_approach(d.grip.reload_home, carry_gap);
  const bool recovering = d.grip.aim_reload.started || d.grip.aim_reload.planted;
  /* A saved aim hold can outlive its reload. Use the aim state
   * witnessed during this reload to choose the return path. */
  if (guided) release_diligence_aim_before_bolt(reloading, aiming);
  const bool was_aimed = d.grip.aim_reload.reload_aimed;
  const bool aimed_reload = guided && reloading && (aiming || was_aimed);
  d.grip.aim_reload.reload_aimed = aimed_reload;
  /* The rig, weapon, grip and node identity check above resets this timestamp.
   * A reload releases the fitted hold while those identities stay current. */
  if (reloading || !guided || aiming || was_aimed || d.grip.action || d.fire || carry_gap > .001f) {
    d.grip.ik.shoulder_return_s = 0;
    d.grip.ik.has_carry_wrist = false;
  }
  if (!guided || aiming || was_aimed || d.fire) d.grip.hip_reload_at = 0;
  else if (reloading) d.grip.hip_reload_at = d.now;
  const bool liberator_empty_grip = !d.grip.thumb_straight &&
      (d.vis.penetrator_vertical || d.grip.fingers.wrapped_liberator_grip);
  const bool empty_grip_supported = ((d.vis.diligence_vertical || liberator_empty_grip) && d.grip.fingers.fitted_grasp) ||
      (d.vis.adjudicator_vertical_grip && d.grip.fingers.ok && !d.grip.pose_on &&
       (aimed_reload || d.grip.aim_reload.empty_hold.seated));
  const bool watch_empty_grip = empty_grip_supported && d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY;
  ReloadAmmo ammo = RELOAD_AMMO_UNKNOWN;
  uint32_t magazine_rounds = 0;
  if (guided && reloading && (!aimed_reload || d.grip.reload_start_ammo == RELOAD_AMMO_UNKNOWN || watch_empty_grip)) {
    ammo = reload_bolt_ammo(u, &magazine_rounds);
    if (d.grip.reload_start_ammo == RELOAD_AMMO_UNKNOWN) d.grip.reload_start_ammo = ammo;
  }
  empty_grip_tick(guided && empty_grip_supported && !d.hold && !d.fire && (reloading || !d.grip.action),
                  reloading, watch_empty_grip ? ammo : RELOAD_AMMO_UNKNOWN);
  const bool chambered_reload = d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  if (guided && reloading && !aimed_reload) {
    if (chambered_reload &&
        fabsf(d.vis.entry_m - d.vis.entry_node_m) <= .0005f)
      approach = tfp_reload_node_approach(approach, d.grip.reload_node_home, carry_gap);
    if (d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY) {
      /* The support wrist can pass the fitting during the bolt cycle.
       * Track departure until the gun has chambered a round and the
       * wrist moves into its learned native carry. */
      return_gap = carry_gap;
      approach = ammo == RELOAD_AMMO_CHAMBERED ? .040f : -INFINITY;
    }
  } else if (!reloading) {
    d.grip.reload_start_ammo = RELOAD_AMMO_UNKNOWN;
  }
  /* The returning support wrist can steady the receiver while the
   * trigger hand is still working the bolt, including with aim held. */
  const bool was_returning = d.grip.reload.returning && d.now >= d.grip.reload.tick && d.now - d.grip.reload.tick <= 40;
  const bool at_carry = !aimed_reload && d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED && carry_gap <= .01f;
  const bool hip_shot_approaching = guided && !reloading && !aiming && !was_aimed &&
      hip_shot_on_approach(chambered_reload, return_gap, approach, carry_gap);
  const bool returning = tfp_reload_grip_return(&d.grip.reload, guided && reloading, d.now, return_gap, approach, at_carry);
  const bool first_reload_draw = d.grip.reload_retention == TFP_RELOAD_GRIP_IDLE;
  const bool was_retained = d.grip.reload_retention == TFP_RELOAD_GRIP_RETAINED;
  const bool eruptor_bolt_only = d.vis.eruptor_vertical && d.grip.reload_start_ammo == RELOAD_AMMO_MAGAZINE;
  float retention_gap = d.vis.entry_node_m;
  /* A forward fitting can lie beyond the native wrist even in settled carry.
   * While the trigger arm works the magazine and bolt, the native support
   * wrist may travel along that path even if aim changes. Keep testing the
   * path and factory node on every draw until the support hand departs. */
  const bool has_support_path = guided && reloading &&
      (d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY || d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED || eruptor_bolt_only) &&
      d.grip.reload_node_home > TFP_ARM_VIS_LET_GO_M && d.vis.has_entry_wrist && d.vis.entry_own_m <= TFP_ARM_VIS_LET_GO_M;
  if (has_support_path) {
    const float travel = grip_gap(d.vis.entry_wrist, d.grip.reload_path_wrist);
    retention_gap = tfp_reload_support_path_gap(d.grip.reload_node_home, travel, d.vis.entry_node_m);
  }
  const bool seated = guided && same_grip && d.grip.ik.reaching && d.grip.ik.eased >= 1;
  /* The Eruptor can resume either before insertion or during the bolt
   * cycle. Finish the support reach while the native wrist stays on its
   * carry path, then transfer to the fixed hold on contact. */
  const bool empty_magazine = magazine_rounds == 0 && (ammo == RELOAD_AMMO_EMPTY || ammo == RELOAD_AMMO_CHAMBERED);
  const bool acquiring = !seated && eruptor_reaching && (!aimed_reload || eruptor_bolt_only) && has_support_path &&
      retention_gap <= TFP_RELOAD_GRIP_ENTER_M &&
      (d.grip.reload_retention == TFP_RELOAD_GRIP_ACQUIRING ||
       (first_reload_draw && (empty_magazine || eruptor_bolt_only)));
  const bool retained = !acquiring && tfp_reload_retain_grip(&d.grip.reload_retention, reloading, seated, retention_gap);
  const bool liberator_fitted_grasp = d.grip.fingers.wrapped_liberator_grip && d.grip.fingers.fitted_grasp;
  const bool aimed_liberator_raise = aiming && liberator_fitted_grasp;
  if (liberator_fitted_grasp && same_rifle_redraw_pending(u, d.now)) d.grip.raising_fitted_weapon = true;
  if (acquiring) {
    d.grip.reload_retention = TFP_RELOAD_GRIP_ACQUIRING;
    d.grip.hip_reload_at = 0;
  } else if (reloading || (aiming && !aimed_bolt_raise && !aimed_liberator_raise) || d.sprinting || d.fire) {
    d.grip.raising_fitted_weapon = false;
  }
  /* A cut from fire or a retained hold can leave the native arm
   * ahead of the displayed pose as the reload ends. */
  const uint64_t reload_pose_at = d.grip.aim_reload.reload_pose_at;
  const bool can_land = guided && (reloading || reload_pose_at) &&
                        ((aiming && d.grip.aim_reload.has_hold) || aimed_reload_carry(u, NULL));
  /* Finish the hip reach from the last displayed arm after reload clears. */
  const bool continues_hip = guided && !reloading && !aiming && !was_aimed && !d.grip.action &&
                             continue_hip_regrip(u, was_returning, approach, chambered_reload);
  if (continues_hip) {
    d.grip.aim_reload.departed = true;
    d.grip.aim_reload.forward_hip = true;
  }
  d.grip.reload_return_gap = 0;
  const bool use_retained_pose = aiming ? d.grip.aim_reload.has_hold : carry_pose != NULL;
  const bool finish_retained = was_retained && same_grip && use_retained_pose;
  const bool canceled = !was_retained && d.fire;
  const bool from_drawn = !reloading && !(continues_hip && d.fire) && (finish_retained || canceled) && can_land &&
                         reload_pose_at && d.now >= reload_pose_at && d.now - reload_pose_at <= 40;
  if (from_drawn) {
    d.grip.aim_reload.departed = true;
    d.grip.aim_reload.canceled = canceled;
    d.grip.aim_reload.retained_handoff = finish_retained;
  } else if (!guided || reloading) {
    d.grip.aim_reload.canceled = d.grip.aim_reload.retained_handoff = false;
  }
  d.grip.aim_reload.reload_pose_at = 0;
  const bool save_reload = guided && reloading && can_land && (!carry_pose || d.plant.arm[0].share == 0) &&
                           (retained ? use_retained_pose : !returning);
  bool wanted = fitted && (!d.grip.action || acquiring || retained || returning);
  const bool native_contact = !wanted || native_hand_with_gun();
  /* round 67b: the game has the hand elsewhere (an action it does not flag: an ammo check, a melee, a throw or stim with
   * put-away off, a climb, an emote): its own pose at the hook's entry is far from the grip and from the gun's own IK_left
   * (not measured: far). Eased out like any other let-go; taken again once the game brings the hand back. */
  if (!native_contact && !d.grip.aim_reload.canceled) wanted = false, v->let_go++;
  const bool continue_hold = aiming || reloading || recovering || d.grip.aim_reload.departed;
  if (!guided || !continue_hold || (!reloading && !wanted)) {
    d.grip.aim_reload.has_hold = d.grip.aim_reload.departed = d.grip.aim_reload.planted = false;
    d.grip.aim_reload.started = 0;
    d.grip.aim_reload.canceled = d.grip.aim_reload.retained_handoff = d.grip.aim_reload.forward_hip = false;
  } else if (reloading) {
    if (!returning || !wanted) {
      d.grip.aim_reload.started = 0;
      d.grip.aim_reload.planted = d.grip.aim_reload.forward_hip = false;
      if (!aimed_reload) d.grip.aim_reload.departed = false;
    }
    /* Aim may start while the magazine is out. Either arm mode can use
     * its settled hold on this fitting until it learns an aimed hold. */
    if (aimed_reload && !d.grip.aim_reload.started && !d.grip.aim_reload.planted &&
        aimed_reload_departure(u, aiming, returning))
      d.grip.aim_reload.departed = true;
  }
  /* The plant fades its saved hold into the magazine animation. Once a
   * fitted hand has released, its IK correction must yield the base chain
   * so the two release blends do not accumulate. */
  const bool magazine_reload = d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY ||
                               d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  /* The handle can intersect the native approach before IK owns the wrist.
   * Wait for the hand to leave for the magazine. Keep the last few draws
   * across reload exit so a partially returned hand finishes the gesture. */
  if (!guided || !d.grip.fingers.fitted_grasp || d.fire || (!reloading && d.grip.action))
    d.grip.aim_reload.grip_return_at = 0;
  else if (reloading && magazine_reload &&
           (d.grip.aim_reload.grip_return_at || (isfinite(d.vis.entry_m) && d.vis.entry_m >= .28f))) {
    note_grip_return_draw();
  } else if (!reloading && (d.now < d.grip.aim_reload.grip_return_at ||
                            d.now - d.grip.aim_reload.grip_return_at > grip_return_end_ms()))
    d.grip.aim_reload.grip_return_at = 0;
  if (carry_pose && d.plant.arm[0].has && guided && reloading && magazine_reload &&
      !aimed_reload && !wanted && !returning && d.grip.ik.active)
    tfp_offhand_reset(&d.grip.ik);
  const bool regrip_allowed = guided && (!d.on || deferred_regrip) && !d.hold && !d.fire && !d.sprinting &&
      d.vis.diligence_vertical && d.grip.fingers.fitted_grasp && !d.grip.thumb_straight &&
      (reloading || !d.grip.action);
  if (!regrip_allowed || (reloading && first_reload_draw)) {
    d.grip.aim_reload.diligence_regrip.at = 0;
    d.grip.aim_reload.diligence_regrip.bolt_pose_at = 0;
  }
  if (aimed_reload) d.grip.aim_reload.diligence_regrip.bolt_pose_at = 0;
  if (reloading && first_reload_draw)
    memset(&d.grip.reload_arm_pace.timing, 0, sizeof d.grip.reload_arm_pace.timing);
  const bool regripping = d.grip.aim_reload.diligence_regrip.at != 0;
  const uint64_t bolt_pose_at = d.grip.aim_reload.diligence_regrip.bolt_pose_at;
  const bool bolt_finished = !reloading && bolt_pose_at && d.now >= bolt_pose_at && d.now - bolt_pose_at <= 65;
  const bool correct = wanted || regripping || bolt_finished || d.grip.ik.active || d.grip.ik.weight > 0 ||
      d.grip.finger_weight > 0;
  if (!correct && !save_reload && !grip_return_active() && !diligence_departure_active() &&
      !diligence_departure_pacing() && !liberator_magazine_reaching()) {
    tfp_reload_capture(&d.grip.reload_capture, returning, false, false, d.now);
    return;
  }
  /* round 73: the gun's units where the rig now puts them before the grip is read: the game's own evaluation of them can be from
   * before the rig last moved, and the reach's update of the rig brings the gun along but not its attachments (the float) */
  if (correct && update_mounts && keep_gun_together(u, a) < 0) return;
  if (!ptr(u->rig + L_UNIT_LOCALS, &locals) || locals != d.locals || !ptr(u->rig + L_UNIT_WORLDS, &rig_worlds) || !rd(locals, current, sizeof current) ||
      !rd(rig_worlds, rig_now, sizeof rig_now))
    return;
  for (unsigned i = 0; i < d.joints; ++i)
    base[i] = target[i] = carry_pose ? carry_pose[i] : current[m->fp[i]];
  TfpGraftMatrix draw_parent, grip, aim;
  const TfpGraftMatrix *root = &rig_now[TFP_GRAFT_RIG_ROOT];
  const bool support_skin = !carry_pose && !d.on && !d.hold && d.visible_hand && fitted &&
      reload_allowed && !reloading && !aiming && d.early_point && plant_skin.requested &&
      plant_skin.fitted && plant_skin.sink == rig_worlds && !d.gun_updated;
  if ((fit_in_socket || support_skin) && tfp_plant_skin_parent(&base[TFP_GRAFT_JOINTS - 1], &rig_now[TFP_GRAFT_RIG_SOCKET], &draw_parent))
    root = &draw_parent;
  bool have = wanted && world_of(d.vis.grip, d.vis.grip_node, &grip) && tfp_graft_rigid(root);
  if (have && d.sh.any) { /* the support hand's offset along the gun's axes: the reach aims where the game's IK target is aimed */
    TfpGraftMatrix gun, moved;
    if (world_of(u->weapon, 0, &gun) && tfp_sh_apply(&grip, &gun, d.sh.off, &moved) && tfp_graft_rigid(&moved)) grip = moved;
  }
  const bool carry_hold = (reload_allowed || aiming) && !reloading && !d.grip.action && !recovering &&
                          !d.grip.hip_reload_at && !d.grip.aim_reload.grip_return_at;
  const bool braced_hold = retained && same_grip && d.grip.has_held_fingers;
  const bool holding = fitted_plant && have && (carry_hold || braced_hold) && !regripping && !bolt_finished;
  /* The chosen wrist is fixed to the fitting throughout ordinary carry
   * and aim. The elbow can still bend to reach it. */
  const bool planted_hip = d.grip.anchor_on && carry_pose && d.on && d.plant.on && wanted && native_contact &&
                           !aiming && !reloading && !recovering && !d.grip.action && !d.fire;
  const bool keep_hold = (holding || planted_hip || (!d.on && !carry_pose) || d.grip.aim_reload.planted || retained) &&
                         same_grip && d.grip.natural_hold && d.grip.has_hold &&
                         d.grip.ik.reaching && d.grip.ik.eased >= 1;
  d.grip.has_hold = d.grip.has_along = false, d.grip.ik.has_anchor = d.grip.ik.has_pole = false;
  if (have) { /* round 68: the hand's pose on the grip (src/grip_pose.h), not the node's own turn */
    TfpGraftMatrix k;
    if (grip_pose_k(u->weapon, &grip, &k, NULL)) d.grip.k = k, d.grip.has_k = true;
    const bool posed = d.grip.pose_on && d.grip.has_k;
    TfpGraftMatrix hold = posed ? tfp_graft_product(&d.grip.k, &grip) : grip;
    double elbow[3] = {rig_now[RIG_ELBOW].values[12], rig_now[RIG_ELBOW].values[13], rig_now[RIG_ELBOW].values[14]};
    { /* round 70: the shoulder the arm hangs from, fixed in the camera's frame: the placement moves the rig's root, and with it
       * the rig's own shoulder (34 cm right and level with the eye at round 69's placement: the arm came from the right) */
      TfpGraftMatrix camera;
      const bool seen = u->camera && world_of(u->camera, 0, &camera) && tfp_graft_rigid(&camera);
      if (seen && d.grip.pole == TFP_REACH_POLE_EYE) { /* down and a little out as the eye sees it, in node 7's frame */
        static const double hint[3] = {-.35, -.15, -.92};
        double w[3];
        for (unsigned j = 0; j < 3; ++j) w[j] = hint[0] * camera.values[j] + hint[1] * camera.values[4 + j] + hint[2] * camera.values[8 + j];
        for (unsigned i = 0; i < 3; ++i) d.grip.ik.pole[i] = w[0] * root->values[4 * i] + w[1] * root->values[4 * i + 1] + w[2] * root->values[4 * i + 2];
        d.grip.ik.has_pole = true;
      }
      if (d.grip.anchor_on && seen && tfp_graft_rigid(&rig_now[10]) && tfp_graft_rigid(&rig_now[RIG_HAND])) {
        double w[3], rel[3];
        for (unsigned j = 0; j < 3; ++j)
          w[j] = camera.values[12 + j] + d.grip.anchor_eye[0] * camera.values[j] + d.grip.anchor_eye[1] * camera.values[4 + j] + d.grip.anchor_eye[2] * camera.values[8 + j];
        /* During a settled, unanimated hip hold, keep the shoulder with
         * the same receiver instead of chasing the eye's movement. */
        unsigned stance = TFP_ARM_REST_NONE;
        if (!d.on && !carry_pose && keep_hold && reload_allowed) {
          if (retained) stance = d.grip.receiver_shoulder_stance;
          else if (!reloading && !recovering && !d.grip.action) {
            stance = d.plant.stance;
            /* A sprint can move the whole weapon while the same grip
             * stays occupied. Continue the standing hold through it. */
            if (d.sprinting && d.grip.receiver_shoulder_stance == TFP_ARM_REST_STAND) stance = TFP_ARM_REST_STAND;
          }
        }
        follow_reach_shoulder(u, same_grip && d.grip.ik.reaching, stance, seconds, w);
        for (unsigned j = 0; j < 3; ++j) rel[j] = w[j] - root->values[12 + j];
        for (unsigned i = 0; i < 3; ++i) d.grip.ik.anchor[i] = rel[0] * root->values[4 * i] + rel[1] * root->values[4 * i + 1] + rel[2] * root->values[4 * i + 2];
        d.grip.ik.has_anchor = true;
        /* the elbow the reach will make from there (the hand's turn is chosen for it): the bones' lengths are the rig's */
        double pole[3] = {0, 0, -1}, e[3];
        if (d.grip.ik.has_pole)
          for (unsigned j = 0; j < 3; ++j) pole[j] = d.grip.ik.pole[0] * root->values[j] + d.grip.ik.pole[1] * root->values[4 + j] + d.grip.ik.pole[2] * root->values[8 + j];
        const double p[3] = {hold.values[12], hold.values[13], hold.values[14]};
        double ua[3], fa[3];
        for (unsigned j = 0; j < 3; ++j) ua[j] = rig_now[RIG_ELBOW].values[12 + j] - rig_now[10].values[12 + j], fa[j] = rig_now[RIG_HAND].values[12 + j] - rig_now[RIG_ELBOW].values[12 + j];
        if (tfp_og_elbow_at(w, p, tfp_og_len(ua), tfp_og_len(fa), pole, e)) memcpy(elbow, e, sizeof elbow);
      }
    }
    if (d.grip.fingers.fitted_grasp) {
      d.grip.hold_k = tfp_vertical_grip_wrist;
      d.grip.has_hold = true;
      hold = tfp_graft_product(&d.grip.hold_k, &grip);
    } else if (keep_hold) {
      hold = tfp_graft_product(&d.grip.hold_k, &grip);
      d.grip.has_hold = true;
    } else if (d.grip.natural_hold && tfp_graft_rigid(&rig_now[RIG_ELBOW])) {
      /* round 70: the hand turned about the handle to the game's own elbow (src/grip_hold.h); the handle in the hand's frame */
      double at[3], up[3], turn, tilt;
      if (posed) tfp_grip_pose_in_hand(&d.grip.k, tfp_gf_handle_at, 1, at), tfp_grip_pose_in_hand(&d.grip.k, tfp_gf_handle_up, 0, up);
      else memcpy(at, tfp_gf_handle_at, sizeof at), memcpy(up, tfp_gf_handle_up, sizeof up);
      TfpGraftMatrix natural;
      if (tfp_grip_hold_natural(&hold, at, up, elbow, TFP_GRIP_HOLD_TURN_DEGREES * TFP_OG_PI / 180, TFP_GRIP_HOLD_TILT_DEGREES * TFP_OG_PI / 180, &natural, &turn,
                                &tilt)) {
        d.grip.hold_k = tfp_graft_relative(&natural, &grip), d.grip.has_hold = tfp_graft_rigid(&d.grip.hold_k);
        if (d.grip.has_hold) hold = natural, d.grip.hold_turn = (float)(turn * 180 / TFP_OG_PI), d.grip.hold_tilt = (float)(tilt * 180 / TFP_OG_PI);
      }
    }
    if (d.grip.thumb_forward) { /* round 70: the gun's forward in the hand's frame, for the straight thumb */
      uintptr_t gun_worlds;
      TfpGraftMatrix gun_root;
      if (ptr(u->weapon + L_UNIT_WORLDS, &gun_worlds) && rd(gun_worlds, &gun_root, sizeof gun_root) && tfp_graft_rigid(&gun_root)) {
        for (unsigned j = 0; j < 3; ++j)
          d.grip.along[j] = (double)gun_root.values[4] * hold.values[4 * j] + (double)gun_root.values[5] * hold.values[4 * j + 1] + (double)gun_root.values[6] * hold.values[4 * j + 2];
        d.grip.has_along = true;
      }
    }
    aim = tfp_graft_relative(&hold, root), have = tfp_graft_rigid(&aim);
  }
  TfpGraftMatrix arm[3] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]), tfp_graft_local_matrix(&target[TFP_OG_FORE]),
                           tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  d.grip.ik.pinned = have; /* nothing pins the game's own hand: once held, the distance from it is not asked */
  d.grip.ik.pose_pole = d.grip.pole == TFP_REACH_POLE_POSE; /* round 70: the elbow on the game's own side */
  /* A settled hand must follow its fitted grip through a change in the native arm pose. Keep the reach's normal
   * acquisition and release when the grip is new or the game takes the hand away. */
  d.grip.ik.track_target = have && same_grip;
  /* Keep the native magazine movement as the base while the remaining
   * fitted correction winds down, including on the unplanted rig. */
  const bool follow_magazine = guided && magazine_reload && reload_follows_unplanted_grip(carry_pose != NULL);
  d.grip.ik.release_with_animation = (carry_pose || follow_magazine) && reloading && !wanted &&
      d.grip.reload_retention == TFP_RELOAD_GRIP_RELEASED;
  /* Once a fitted magazine hand releases, carry its remaining correction
   * on the moving native joints. An earlier reload can still own an
   * absolute return chain even though the weapon now needs the hand. */
  if (magazine_reload && d.grip.ik.release_with_animation && d.grip.ik.return_owned) {
    d.grip.ik.return_owned = d.grip.ik.return_frozen = false;
  }
  /* Let the hip reach approach from one sampled chain. The last
   * frames of the native reload can pull that chain back from the grip. */
  const bool hip_return = !aiming && !aimed_reload && !recovering;
  d.grip.ik.freeze_return = tfp_reload_capture(&d.grip.reload_capture, returning,
      (hip_return || fitted_reload_chain) && have && reload_allowed && (!d.grip.action || returning), same_grip, d.now);
  TfpOffhandResult r;
  TfpGraftMatrix mount;
  bool have_mount = false, aimed_path = false;
  const bool at_native_carry = have && !reloading && !d.grip.action && !d.fire && d.grip.hip_reload_at &&
      d.now >= d.grip.hip_reload_at && carry_gap <= .001f;
  const bool native_carry = at_native_carry && d.now - d.grip.hip_reload_at <= 300;
  if (guided && have && (!reloading || returning)) {
    mount = tfp_graft_relative(&grip, root);
    have_mount = tfp_graft_rigid(&mount);
    const uint64_t previous_reload_at = reloading || (from_drawn && !finish_retained && hip_shot_approaching)
        ? reload_pose_at : 0;
    /* Keep the finished chain as the carry blend starts. A fresh IK
     * solve on the same grip can put the elbow on a different bend. */
    aimed_path = have_mount && (d.grip.aim_reload.departed || d.grip.aim_reload.started || d.grip.aim_reload.planted) &&
                 aimed_reload_reach(u, &mount, aiming, from_drawn, native_carry, previous_reload_at, seconds, arm, &aim, &r);
  }
  /* The reload identity check resets wrist history on a fitting change.
   * same_grip requires a settled hold on the preceding draw, so it drops
   * throughout the return that the wrist presentation needs to pace. */
  const bool pace_wrist = have_mount && hip_return && at_native_carry && !aimed_path;
  const bool raise_anchor = guided && d.grip.raising_fitted_weapon && !d.grip.action &&
                            !returning && !recovering && !d.grip.hip_reload_at;
  /* An aimed redraw or bolt cycle can move the native shoulder under
   * the hand as it reaches. Solve from the shoulder it can draw here. */
  const bool paced_bolt = eruptor_bolt_only && aimed_reload && (acquiring || (retained && d.grip.ik.pace_shoulder));
  d.grip.ik.pace_shoulder = !aimed_path && have && !d.hold && !d.sprinting && !d.fire &&
                           ((raise_anchor && aimed_liberator_raise) || paced_bolt);
  if (aimed_path) d.grip.ik.has_carry_wrist = false;
  if (!aimed_path) {
    if (!reloading) {
      d.grip.aim_reload.departed = d.grip.aim_reload.canceled = d.grip.aim_reload.retained_handoff = d.grip.aim_reload.forward_hip = false;
      d.grip.aim_reload.started = 0;
      if (!native_contact) have = false;
    }
    /* The reload flag can arrive one draw before the
     * native wrist departs. Start release time at that seated sample. */
    const bool seated_release = follow_magazine && same_grip && reloading && first_reload_draw &&
        carry_gap <= .01f && !have && d.grip.reload_retention == TFP_RELOAD_GRIP_RELEASED &&
        d.grip.ik.reaching && d.grip.ik.eased >= 1;
    d.grip.ik.native_carry_return = native_carry || (at_native_carry && d.grip.ik.shoulder_return_s > 0);
    d.grip.ik.limit_raise_anchor = acquiring || d.grip.ik.pace_shoulder || raise_anchor;
    d.grip.ik.share_reach_progress = acquiring && eruptor_bolt_only;
    r = tfp_offhand_step(&d.grip.ik, &arm[0], &arm[1], &arm[2], have ? &aim : NULL, have, seated_release ? 0 : seconds);
    if (pace_wrist && have && (r.reason == TFP_OG_EASING || r.reason == TFP_OG_HELD)) {
      if (tfp_og_present_carry_wrist(&d.grip.ik, arm, &mount, seconds, r.to_target_m)) {
        r.reason = TFP_OG_EASING;
        r.carry_wrist_limited = r.cut = true;
      }
    } else d.grip.ik.has_carry_wrist = false;
    if (!reloading && r.reason == TFP_OG_HELD) d.grip.hip_reload_at = 0;
    if (returning && have && r.reason == TFP_OG_EASING) d.grip.reload_return_gap = r.to_target_m;
  }
  if (save_reload) {
    TfpGraftMatrix node;
    if (world_of(d.vis.grip, d.vis.grip_node, &node) && tfp_graft_rigid(root) && tfp_graft_rigid(&node) &&
        tfp_graft_rigid(&arm[0]) && tfp_graft_rigid(&arm[1]) && tfp_graft_rigid(&arm[2])) {
      const TfpGraftMatrix in_root = tfp_graft_relative(&node, root);
      memcpy(d.grip.aim_reload.reload_pose, arm, sizeof d.grip.aim_reload.reload_pose);
      d.grip.aim_reload.reload_pose[0] = tfp_graft_relative(&arm[0], &in_root);
      d.grip.aim_reload.reload_pose_at = d.now;
    }
  }
  if (have && r.reason == TFP_OG_HELD) {
    if (!r.raise_anchor_limited) d.grip.raising_fitted_weapon = false;
    d.grip.settled_grip = d.vis.grip;
    d.grip.settled_grip_ref = d.vis.grip_ref;
    d.grip.settled_grip_node = d.vis.grip_node;
    d.grip.settled_weapon_ref = u->weapon_ref;
    if (carry_pose) d.grip.settled_grip_pose = tfp_graft_relative(&grip, root);
    /* The first canceled reload in aim may use the hip hold. Once the
     * wrist settles there, the next aimed reload has a bound hold too. */
    const bool learn_hold = !aimed_path || (aiming && !d.grip.aim_reload.has_hold);
    if (have_mount && learn_hold && !reloading && r.to_target_m <= .002f) {
      TfpGraftMatrix *hold = aiming ? d.grip.aim_reload.hold : d.grip.aim_reload.carry;
      memcpy(hold, arm, sizeof d.grip.aim_reload.hold);
      hold[0] = tfp_graft_relative(&arm[0], &mount);
      if (aiming) d.grip.aim_reload.has_hold = true;
      else d.grip.aim_reload.has_carry = true;
    }
    if (aimed_path) {
      d.grip.hold_k = reach_wrist(d.grip.aim_reload.landing);
      d.grip.has_hold = true;
      const TfpGraftMatrix shoulder = tfp_graft_product(&arm[0], root);
      double at[3] = {shoulder.values[12], shoulder.values[13], shoulder.values[14]};
      follow_reach_shoulder(u, false, TFP_ARM_REST_NONE, seconds, at);
    }
  }
  if (have) hand_trace_reach(u, root, &aim, arm, &r, aimed_path);
  tfp_graft_set_local(&target[TFP_OG_UPPER], &arm[0]), tfp_graft_set_local(&target[TFP_OG_FORE], &arm[1]), tfp_graft_set_local(&target[TFP_OG_HAND], &arm[2]);
  if (have) {
    d.grip.finger_weight = r.weight, d.grip.vertical = grip_vertical(u->weapon, grip.values + 4);
    d.grip.thumb = d.grip.thumb_straight && d.grip.vertical ? TFP_GF_THUMB_STRAIGHT : TFP_GF_THUMB_WRAPPED; /* kept while it eases out */
  } else d.grip.finger_weight = fmax(0, d.grip.finger_weight - seconds / TFP_OG_EASE_S);
  grip_pose_fingers();
  d.grip.fixed_hold = holding && r.reason == TFP_OG_HELD && r.to_target_m <= .002f;
  if (!d.grip.fixed_hold || !d.grip.fingers.ok) d.grip.has_held_fingers = false;
  if (d.grip.has_held_fingers) hold_fitted_fingers(target, false);
  else {
    tfp_grip_fingers_close(&d.grip.fingers, target, d.grip.finger_weight, d.grip.thumb);
    if (d.grip.fixed_hold && d.grip.fingers.ok) {
      hold_fitted_fingers(target, true);
      d.grip.has_held_fingers = true;
    }
  }
  if (guided && have && !reloading && !d.grip.action && !d.fire && !d.grip.aim_reload.grip_return_at &&
      r.reason == TFP_OG_HELD && d.grip.finger_weight >= 1 && d.grip.thumb == TFP_GF_THUMB_STRAIGHT &&
      d.grip.fingers.fitted_grasp) {
    const TfpGraftMatrix wrist = reach_wrist(arm), mount = tfp_graft_relative(&grip, root);
    remember_straight_thumb(target, &wrist, &mount);
  }
  d.grip.seen.vertical = have && d.grip.vertical, d.grip.seen.thumb_straight += d.grip.finger_weight > 0 && d.grip.thumb == TFP_GF_THUMB_STRAIGHT;
  v->reach_frames += r.weight > 0, v->reach_held += r.reason == TFP_OG_HELD;
  DiligenceRegripDraw regrip = {
    .returning = (reloading && d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED && d.grip.reload.away >= 100) ||
        (!reloading && was_returning && d.grip.aim_reload.chambered_return),
    .leaving_bolt = reloading && d.grip.aim_reload.empty_hold.chambered && !d.grip.aim_reload.empty_hold.seated,
    .bolt_finished = bolt_finished,
    .settled = have && r.reason == TFP_OG_HELD && d.grip.finger_weight >= 1,
  };
  regrip.active = regrip_allowed && (regripping || bolt_finished || regrip.leaving_bolt ||
      (!aiming && !was_aimed && regrip.returning));
  if (carry_pose) {
    memcpy(carry_pose, target, d.joints * sizeof *target);
    if (deferred_regrip) *deferred_regrip = regrip;
    return;
  }
  /* A full rig update also evaluates the socket again during a turn. Only
   * the support arm needs the fitted pose on an ordinary hip-fire draw. */
  clear_vertical_grip_on_reload(target, root);
  regrip_diligence(target, root, regrip, aiming);
  fit_penetrator_seating_wrist(u, reloading, root, target);
  keep_reload_trigger_grasp(u, guided && !d.hold && !d.fire && !d.sprinting, reloading, aiming, root, rig_now, target);
  if (support_skin && plant_skin_prepare(u, rig_worlds, target, current)) return;
  bool changed = false;
  for (unsigned i = 0; i < d.joints; ++i) {
    const unsigned node = m->fp[i];
    if (!memcmp(&current[node], &target[i], 48)) continue;
    if (!changed) {
      d.attachments.count = 0; /* the socket is not written: the gun is not this mod's to refresh */
      d.own_world = u->world, d.own_rig = u->rig, d.own_locals = locals, d.own_worlds = rig_worlds, d.own_ref = u->rig_ref;
      memcpy(d.own_arms, d.arms, sizeof d.own_arms), d.own_arm_count = d.arm_count;
      d.own_reach = true;
    }
    d.original[i] = base[i], d.applied[i] = target[i], d.own_node[i] = node, d.owned |= UINT64_C(1) << i;
    changed = true;
    if (!d.host.set_local(d.host.user, a->set_local, u->rig_ref, node, &target[i])) return; /* what is written goes back after the draw */
    d.stats.joints++;
  }
  if (changed && update(a, u->world, u->rig_ref)) refresh_arms(a, u->world, u->rig, rig_worlds, d.arms, d.arm_count);
}
void tfp_arm_drive_after_draw(void) {
  if (!d.has_host) return;
  vis_float(TFP_ARM_VIS_DRAWN); /* round 73 */
  d.vis.tree_on = false;
  if (!d.vis.on) return;
  vis_measure(TFP_ARM_VIS_DRAWN);
  d.vis.on = false;
}
void tfp_arm_drive_set_visible_hand(bool on) { d.visible_hand = on; }
void tfp_arm_drive_visible_take(TfpArmDriveVisible *out) {
  *out = d.vis.seen;
  memset(&d.vis.seen, 0, sizeof d.vis.seen);
}
unsigned tfp_arm_drive_visible_parts(const TfpArmDriveVisible *v, bool *told_none) {
  if (!v->frames) return 0;
  if (v->no_grip < v->frames) return *told_none = false, 2;
  if (*told_none) return 0;
  return *told_none = true, 1;
}
static void vis_part(char *out, size_t size, const char *what, const TfpArmDriveVisPoint p[TFP_ARM_VIS_POINTS]) {
  /* round 67b: short words (the turn joined the line): the entry is the hook's, before any write; written: as the draw is
   * forwarded; drawn: once it returned */
  static const char *const when[TFP_ARM_VIS_POINTS] = {"at the entry (the game's pose)", "written", "drawn"};
  size_t at = (size_t)snprintf(out, size, "%s from the fitted grip's node:", what);
  for (unsigned k = 0; k < TFP_ARM_VIS_POINTS && at < size; ++k) {
    if (!p[k].n) at += (size_t)snprintf(out + at, size - at, "%s %s not measured", k ? "," : "", when[k]);
    else at += (size_t)snprintf(out + at, size - at, "%s %s %.3f m (%.3f to %.3f)", k ? "," : "", when[k], (double)p[k].m, (double)p[k].least_m, (double)p[k].most_m);
  }
}
/* Two lines (say() cuts at 700): part 0 what is drawn, where the rig's hand is and the reading; part 1 the glove, the gun's
 * own IK_left and the camera's view of it. */
const char *tfp_arm_drive_visible_line(const TfpArmDriveVisible *v, unsigned part) {
  static char line[2][690];
  char mode[240], points[330], turn[150];
  if (!v->frames || part > 1) return NULL;
  const bool none = v->no_grip >= v->frames;
  if (part == 1) {
    if (none) return NULL;
    char own[104], camera[112] = "", glove[290];
    if (v->glove[TFP_ARM_VIS_ENTRY].n || v->glove[TFP_ARM_VIS_DRAWN].n) {
      vis_part(glove, sizeof glove, "the glove's bone on the rig's hand", v->glove);
      const size_t at = strlen(glove);
      if (at < sizeof glove && v->glove[TFP_ARM_VIS_DRAWN].n)
        snprintf(glove + at, sizeof glove - at, ", %.3f m from the rig's hand at most", (double)v->glove_off_m);
    } else snprintf(glove, sizeof glove, "no glove bone on the rig's hand found (%u arm units on the rig)", (unsigned)v->arm_units);
    if (v->own.n) snprintf(own, sizeof own, "%.3f m (%.3f to %.3f) from the gun's own IK_left where the game keeps it", (double)v->own.m, (double)v->own.least_m, (double)v->own.most_m);
    else snprintf(own, sizeof own, "not measured against the gun's own IK_left");
    if (v->has_camera)
      snprintf(camera, sizeof camera, "; once drawn the hand is %+.3f m right, %+.3f m up, %+.3f m forward of the grip as the camera sees it", (double)v->camera[0],
               (double)v->camera[1], (double)v->camera[2]);
    snprintf(line[1], sizeof line[1], "%s; at the entry the rig's hand is %s; the gun's IK_left at the entry: %u frames still this mod's record, %u rewritten by the game%s",
             glove, own, (unsigned)v->ik_kept, (unsigned)v->ik_rewritten, camera);
    return line[1];
  }
  if (v->drive_frames) snprintf(mode, sizeof mode, "Animated arms on (the mod's copy of the body's arms, its reach on the grip) %u of %u frames", (unsigned)v->drive_frames, (unsigned)v->frames);
  else if (v->reach_on)
    snprintf(mode, sizeof mode, "Animated arms off (the game's own arm pose; the mod's left-arm reach in force %u of %u frames, %u all the way, let go on %u "
             "(the game's hand over %.2f m from grip and IK_left))", (unsigned)v->reach_frames, (unsigned)v->frames, (unsigned)v->reach_held,
             (unsigned)v->let_go, (double)TFP_ARM_VIS_LET_GO_M);
  else snprintf(mode, sizeof mode, "Animated arms off (the game's own arm pose; the mod's left-arm reach switched off)");
  if (none) {
    snprintf(line[0], sizeof line[0], "%s; the first-person rig's arms are drawn (the camera on its eye); no fitted grip node on the gun in the hands: nothing to measure", mode);
    return line[0];
  }
  vis_part(points, sizeof points, "the rig's left hand (node 13)", v->hand);
  { /* round 67b: its turn, degrees, at the same points */
    const TfpArmDriveVisPoint *r = v->hand_turn;
    size_t at = (size_t)snprintf(turn, sizeof turn, "turned from it:");
    static const char *const when[TFP_ARM_VIS_POINTS] = {"at the entry", "written", "drawn"};
    for (unsigned k = 0; k < TFP_ARM_VIS_POINTS && at < sizeof turn; ++k)
      at += r[k].n ? (size_t)snprintf(turn + at, sizeof turn - at, "%s %s %.1f deg (%.1f to %.1f)", k ? "," : "", when[k], (double)r[k].m, (double)r[k].least_m, (double)r[k].most_m)
                   : (size_t)snprintf(turn + at, sizeof turn - at, "%s %s not measured", k ? "," : "", when[k]);
  }
  const char *reading;
  const TfpArmDriveVisPoint *drawn = &v->hand[TFP_ARM_VIS_DRAWN], *gdrawn = &v->glove[TFP_ARM_VIS_DRAWN], *written = &v->hand[TFP_ARM_VIS_WRITTEN];
  if (!drawn->n) reading = v->skin_frames ? "post-entry pose uses the skin palette" : "the draw's return was not measured";
  else if (2 * v->reposed > drawn->n) reading = "the draw moves the hand after this mod's writes (an IK or pose inside it): writes at the hook cannot hold it";
  else if (gdrawn->n && v->glove_off_m > .01f) reading = "the glove's bone is not where the rig's hand is: the drawn glove follows another copy of the pose";
  else if (drawn->most_m <= .02f && (!gdrawn->n || gdrawn->most_m <= .02f))
    reading = d.early_point ? "on the grip as drawn (written before the render preparation, the point the screen shows: round 69)"
                            : "on the grip in the rig's matrices once the draw returned (not what the screen shows: round 68)";
  else if (written->n && written->most_m > .02f && !v->drive_frames && !v->reach_frames) reading = "off the grip, nothing of this mod moved the arm: the game's pose does not follow the moved IK_left";
  else if (2 * v->let_go > v->frames) reading = "off the grip: the game has the hand away from it (an action it does not flag), so the reach let go";
  else reading = "off the grip as drawn on some frames (easing, an action, or a reach not taken)";
  char skipped[56] = "";
  if (v->skin_frames)
    snprintf(skipped, sizeof skipped, "; skipped post-entry on %u skin frames", (unsigned)v->skin_frames);
  if (snprintf(line[0], sizeof line[0], "%s; %s (moved after the writes on %u frames)%s; %s; reading: %s", mode, points, (unsigned)v->reposed, skipped, turn,
               reading) >= (int)sizeof line[0])
    line[0][sizeof line[0] - 2] = '~'; /* cut (never at these numbers' widths: the tests hold it under 690) */
  return line[0];
}

const char *tfp_arm_drive_visible_frames_line(const TfpArmDriveVisible *v) {
  static char line[690];
  static const char *const names[6] = {"node", "hold", "hand entry", "hand written", "hand drawn", "camera"};
  size_t at = 0;
  if (!v->has_frame) return NULL;
  line[0] = 0;
  for (unsigned i = 0; i < 6 && at < sizeof line; ++i) {
    if (!(v->has_frame >> i & 1)) continue;
    const float *f = v->frame[i];
    at += (size_t)snprintf(line + at, sizeof line - at, "%s%s X(%.2f %.2f %.2f) Y(%.2f %.2f %.2f) Z(%.2f %.2f %.2f) @(%.3f %.3f %.3f)", at ? "; " : "", names[i],
                           (double)f[0], (double)f[1], (double)f[2], (double)f[3], (double)f[4], (double)f[5], (double)f[6], (double)f[7], (double)f[8],
                           (double)f[9], (double)f[10], (double)f[11]);
  }
  return line;
}

const char *tfp_arm_drive_visible_float_line(const TfpArmDriveVisible *v) {
  static char line[640];
  static const char *const at[TFP_ARM_VIS_POINTS] = {"at the hook's entry", "after this mod's writes", "once the draw returned"};
  if (!v->float_parts) return NULL;
  int n = snprintf(line, sizeof line, "the gun's %u units from where their parents put them (its attachments on the gun; the gun on the rig's socket):",
                   (unsigned)v->float_parts);
  for (unsigned p = 0; p < TFP_ARM_VIS_POINTS && n > 0 && (size_t)n < sizeof line; ++p) {
    if (!v->float_m[p].n) continue;
    n += snprintf(line + n, sizeof line - (size_t)n, " %s %.4f m / %.2f deg (most %.4f m / %.2f deg; the gun %.4f m / %.2f deg, most %.4f m / %.2f deg; %u frames);",
                  at[p], (double)v->float_m[p].m, (double)v->float_deg[p].m, (double)v->float_m[p].most_m, (double)v->float_deg[p].most_m,
                  (double)v->gun_m[p].m, (double)v->gun_deg[p].m, (double)v->gun_m[p].most_m, (double)v->gun_deg[p].most_m, (unsigned)v->float_m[p].n);
  }
  if (n > 0 && (size_t)n < sizeof line)
    snprintf(line + n, sizeof line - (size_t)n, " brought up to date by this mod on %u frames (%u units)%s", (unsigned)v->tree_frames,
             (unsigned)v->tree_updates, d.tree_off ? " [tree=off: not brought up to date]" : "");
  return line;
}
const char *tfp_arm_drive_visible_arm_line(const TfpArmDriveVisible *v) {
  static char line[690];
  static const char *const names[TFP_ARM_VIS_ARM_NODES] = {"root 7", "shoulder 10", "node 11", "elbow 12", "hand 13"};
  if (!(v->has_arm & 1)) return NULL;
  const float(*r)[3] = v->root_axes;
  size_t at = (size_t)snprintf(line, sizeof line, "root 7 axes X(%.2f %.2f %.2f) Y(%.2f %.2f %.2f) Z(%.2f %.2f %.2f); node 11 is joint 1's (parent node %u)",
                               (double)r[0][0], (double)r[0][1], (double)r[0][2], (double)r[1][0], (double)r[1][1], (double)r[1][2], (double)r[2][0],
                               (double)r[2][1], (double)r[2][2], (unsigned)v->joint1_parent);
  for (unsigned p = 0; p <= TFP_ARM_VIS_WRITTEN && at < sizeof line; ++p) {
    if (!(v->has_arm >> p & 1)) continue;
    at += (size_t)snprintf(line + at, sizeof line - at, "; %s", p ? "written" : "entry");
    for (unsigned i = 0; i < TFP_ARM_VIS_ARM_NODES && at < sizeof line; ++i)
      at += (size_t)snprintf(line + at, sizeof line - at, " %s(%.3f %.3f %.3f)", names[i], (double)v->arm[p][i][0], (double)v->arm[p][i][1], (double)v->arm[p][i][2]);
  }
  if (v->has_body_shoulder && at < sizeof line)
    at += (size_t)snprintf(line + at, sizeof line - at, "; the body's l_shoulder (%.3f %.3f %.3f)", (double)v->body_shoulder[0], (double)v->body_shoulder[1], (double)v->body_shoulder[2]);
  if (at < sizeof line)
    snprintf(line + at, sizeof line - at, "; shoulder %s, elbow %s, hold %s (turn %.0f, tilt %.0f deg), thumb %s", v->anchored ? "anchored to the eye" : "the rig's",
             v->pole == TFP_REACH_POLE_EYE ? "down and out from the eye" : v->pole == TFP_REACH_POLE_POSE ? "on the game's side" : "on the fixed pole",
             v->natural ? "natural" : "the node's", (double)v->hold_turn, (double)v->hold_tilt, v->thumb_forward ? "forward" : "up the handle");
  return line;
}

/* ---- one frame (graft:662-817 graft_present, its steady action path) ---- */
/* ---- round 78b: the body's weapon socket, each driven frame (arm_drive.h tfp_arm_drive_body_socket) ---- */
static struct { float at[3]; uint64_t now; uint32_t frame; } body_sock;
bool tfp_arm_drive_body_socket(float out[3], uint64_t *now, uint32_t *frame) {
  if (!body_sock.frame) return false;
  for (unsigned k = 0; k < 3; ++k) out[k] = body_sock.at[k];
  *now = body_sock.now, *frame = body_sock.frame;
  return true;
}
/* ---- round 78: the shake trace (arm_drive.h tfp_arm_drive_shake_take) ---- */
enum { SHAKE_RING = 512 };
static struct { void (*kick)(float out[3]); bool on, has_eye; uint32_t frame; unsigned head, count; TfpGraftMatrix eye; TfpArmShake ring[SHAKE_RING]; } shake;
static void shake_vector(const TfpGraftMatrix *m, float out[6]) {
  float q[4] = {0, 0, 0, 1};
  for (unsigned i = 0; i < 3; ++i) out[i] = m->values[12 + i];
  if (!tfp_graft_quaternion(m, q)) { out[3] = out[4] = out[5] = NAN; return; }
  if (q[3] < 0) q[0] = -q[0], q[1] = -q[1], q[2] = -q[2], q[3] = -q[3];
  const float sine = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
  const float scale = sine > 1e-7f ? 2 * atan2f(sine, q[3]) / sine * 57.29578f : 2 * 57.29578f;
  for (unsigned i = 0; i < 3; ++i) out[3 + i] = q[i] * scale;
}
static void shake_sample(const TfpGraftMatrix *rig_now, const TfpGraftMatrix *body, const TfpGraftMatrix *body_socket,
                         const TfpGraftLocal *target, const TfpGraftLocal *base) {
  if (!shake.on) return;
  const unsigned socket = TFP_GRAFT_JOINTS - 1;
  const TfpGraftMatrix *parent = &rig_now[d.map.parent[socket]], *eye = &rig_now[TFP_GRAFT_RIG_EYE];
  const TfpGraftMatrix drawn_l = tfp_graft_local_matrix(target), own_l = tfp_graft_local_matrix(base);
  const TfpGraftMatrix drawn_w = tfp_graft_product(&drawn_l, parent), own_w = tfp_graft_product(&own_l, parent);
  const TfpGraftMatrix drawn = tfp_graft_relative(&drawn_w, eye), own = tfp_graft_relative(&own_w, eye), root = tfp_graft_relative(&rig_now[TFP_GRAFT_RIG_ROOT], eye);
  TfpArmShake *s = &shake.ring[(shake.head + shake.count) % SHAKE_RING];
  if (shake.count < SHAKE_RING) shake.count++; else shake.head = (shake.head + 1) % SHAKE_RING;
  s->now = d.now, s->frame = ++shake.frame, s->weight = d.weight, s->fire = d.fire;
  shake_vector(&drawn, s->drawn), shake_vector(&own, s->own), shake_vector(body_socket, s->body);
  s->has_torso = d.body_torso && tfp_graft_rigid(&body[d.body_torso]) && tfp_graft_rigid(&body[d.map.body[socket]]);
  memset(s->torso, 0, sizeof s->torso);
  if (s->has_torso) {
    const TfpGraftMatrix in_torso = tfp_graft_relative(&body[d.map.body[socket]], &body[d.body_torso]);
    shake_vector(&in_torso, s->torso);
  }
  for (unsigned i = 0; i < 3; ++i) s->root[i] = root.values[12 + i];
  float m = 0, degrees = 0;
  if (shake.has_eye) apart(eye, &shake.eye, &m, &degrees);
  s->eye_turn = shake.has_eye ? degrees : 0, shake.eye = *eye, shake.has_eye = true;
  s->kick[0] = s->kick[1] = s->kick[2] = 0;
  if (shake.kick) shake.kick(s->kick);
}
void tfp_arm_drive_set_fire(bool down) { d.fire = down; }
void tfp_arm_drive_set_shake_trace(bool on, void (*kick)(float out[3])) { shake.on = on, shake.kick = kick; }
unsigned tfp_arm_drive_shake_take(TfpArmShake *out, unsigned max) {
  unsigned n = 0;
  for (; n < max && shake.count; ++n, shake.head = (shake.head + 1) % SHAKE_RING, shake.count--) out[n] = shake.ring[shake.head];
  return n;
}

enum { HAND_RING = 256, RIG_RIGHT_SHOULDER = 30, RIG_RIGHT_ELBOW = 32, RIG_RIGHT_HAND = 34 };
static struct {
  bool on, has_reach, carry_wrist_limited, raise_anchor_limited, shoulder_shift_limited, endpoint_limited, reload_path;
  unsigned head, count;
  float grip_target[3], grip_solved[3];
  TfpArmHands ring[HAND_RING];
} hands;
static struct {
  unsigned head, count;
  TfpArmEjector ring[HAND_RING];
} ejectors;

static void hand_trace_reach(const Units *u, const TfpGraftMatrix *root, const TfpGraftMatrix *aim, const TfpGraftMatrix arm[3],
                             const TfpOffhandResult *solve, bool reload_path) {
  if (!hands.on) return;
  TfpGraftMatrix receiver;
  if (!world_of(u->weapon, 0, &receiver)) return;
  const TfpGraftMatrix root_to_receiver = tfp_graft_relative(root, &receiver);
  const TfpGraftMatrix target = tfp_graft_product(aim, &root_to_receiver);
  const TfpGraftMatrix shoulder = tfp_graft_product(&arm[0], &root_to_receiver);
  const TfpGraftMatrix elbow = tfp_graft_product(&arm[1], &shoulder);
  const TfpGraftMatrix solved = tfp_graft_product(&arm[2], &elbow);
  memcpy(hands.grip_target, target.values + 12, sizeof hands.grip_target);
  memcpy(hands.grip_solved, solved.values + 12, sizeof hands.grip_solved);
  hands.raise_anchor_limited = solve->raise_anchor_limited;
  hands.carry_wrist_limited = solve->carry_wrist_limited;
  hands.shoulder_shift_limited = solve->shoulder_limited;
  hands.endpoint_limited = solve->endpoint_limited;
  hands.reload_path = reload_path;
  hands.has_reach = true;
}

#define EJECTOR UINT32_C(0x789b7d63)
#define EJECTOR_SOCKET UINT32_C(0xdc0a2993)
#define DEADEYE UINT64_C(0xe6d932be83729076)
/* Keep sub-millimetre pose noise from rewriting an already seated emitter. */
#define CASING_PORT_TOLERANCE_M .00025f
#define CASING_EVENT UINT32_C(0xb232fef2)
#define CASING_ANIMATION_EVENT UINT32_C(0xd9772077)

static bool read_ejector(uintptr_t receiver, uint32_t socket, uint32_t *node, float position[3]) {
  uint32_t nodes, names[512];
  uintptr_t at;
  if (!u32(receiver + L_UNIT_NODES, &nodes) || !nodes || nodes > sizeof names / sizeof *names ||
      !ptr(receiver + L_UNIT_NAMES, &at) || !rd(at, names, nodes * sizeof *names)) return false;
  uint32_t ejector = nodes;
  for (uint32_t i = 0; i < nodes; ++i) {
    if (names[i] != socket) continue;
    if (ejector != nodes) return false;
    ejector = i;
  }
  TfpGraftMatrix pose;
  if (ejector == nodes || !world_of(receiver, ejector, &pose)) return false;
  memcpy(position, pose.values + 12, 3 * sizeof *position);
  *node = ejector;
  return true;
}

static uint32_t casing_socket(uint64_t resource, uint64_t receiver) {
  /* The Penetrator's gameplay descriptor is distinct from the base
   * Liberator family identifier on its live receiver. */
  if (resource == PENETRATOR_RESOURCE)
    return receiver == LIBERATOR_RESOURCE ? EJECTOR_SOCKET : 0;
  /* The SMG-72 reports the Defender family on its receiver. */
  if (resource == UINT64_C(0x0807aea5217e4767))
    return receiver == UINT64_C(0x4e4a613eb9bf5c24) ? EJECTOR : 0;
  if (receiver != resource) return 0;
  switch (resource) {
  case PUNISHER_RESOURCE: return EJECTOR;                  /* SG-8 Punisher */
  case UINT64_C(0x46183b50961d1328): return EJECTOR;        /* SG-225 Breaker */
  case ADJUDICATOR_RESOURCE: return EJECTOR;               /* BR-14 Adjudicator */
  case LIBERATOR_RESOURCE: return EJECTOR_SOCKET;          /* AR-23 Liberator */
  default: return 0;
  }
}

/* Build 25480438. The loader resolves the entity's own projectile
 * component. The Deadeye's ejection cue reaches the same owned renderer
 * event as automatic casings. Belt-fed weapons can use the same event
 * for a separate belt link with its own socket and particle slot. */
static bool casing_authored(CasingBinding *binding, bool require_animation_cue) {
  struct {
    uint32_t event;
    uint8_t ejection[20];
    uint64_t effect;
    uint32_t nodes[4];
    uint64_t belt;
    uint32_t belt_socket, impact;
  } source;
  _Static_assert(sizeof source == 64, "Projectile casing definition must match build 25480438");
  uint8_t disabled;
  if (!binding->projectile_record ||
      !rd(binding->projectile_record + 152, &source, sizeof source) ||
      !rd(binding->projectile_record + 564, &disabled, sizeof disabled) ||
      ((source.event || require_animation_cue) && source.event != CASING_ANIMATION_EVENT) ||
      disabled || !source.effect || source.belt == source.effect)
    return false;
  for (unsigned i = 0; i < sizeof source.nodes / sizeof *source.nodes; ++i) {
    if (!source.nodes[i]) continue;
    if (binding->socket) return false;
    binding->socket = source.nodes[i];
  }
  binding->effect = source.effect;
  binding->belt_effect = source.belt;
  binding->belt_socket = source.belt_socket;
  return binding->socket != 0;
}

typedef enum { CASING_WATCH, CASING_SCENE, CASING_MOVE } CasingSample;

static bool casing_binding(CasingBinding *binding, CasingSample sample) {
  const FpMemory *m = mem();
  TfpSnapshot s;
  Units u;
  uintptr_t world, receiver_world, parent, manager, descriptors, descriptor, rows;
  uint32_t index, count, entity;
  uint64_t resource, unit_resource;
  if (!d.has_host || !ptr(m->game + B_GAME_MAIN_WORLD, &world) || !ptr(world + 0x170040, &binding->renderer) ||
      !tfp_snapshot(m, TFP_SNAPSHOT_FULL, &s, NULL, 0) || s.camera_kind != 6 ||
      !s.safe || s.weapon_transition ||
      prove(world, &s, true, &u) != TFP_ARM_NONE || !u.weapon ||
      (u.gun_away && (!ptr(u.weapon + L_UNIT_WORLD, &receiver_world) || receiver_world != world ||
                      !ptr(u.weapon + L_UNIT_PARENT, &parent) || parent != u.body)) ||
      !ptr(m->game + 0x33266d8, &manager) || !fp_map(m, manager + 0x50, s.weapon, 65536, &index) ||
      !u32(manager + 0x38, &count) || count > 65536 || index >= count ||
      !ptr(manager + 0x68, &descriptors) || !ptr(descriptors + 8u * index, &descriptor) ||
      !rd(descriptor, &resource, sizeof resource) || !rd(u.weapon + L_UNIT_RESOURCE, &unit_resource, sizeof unit_resource) ||
      !u32(descriptor + 8, &entity) || entity != s.weapon || !ptr(manager + 0x78, &rows))
    return false;
  /* Shoulder ejection waits until the scene has the receiver's final pose.
   * For an authored socket, establish the held receiver and its effect at
   * the watch before accepting a shoulder scene or scoped handoff. */
  binding->socket = casing_socket(resource, unit_resource);
  binding->pump = resource == PUNISHER_RESOURCE;
  binding->shoulder = s.shoulder_aim;
  if (s.shoulder_aim && (sample == CASING_MOVE ||
      (sample == CASING_SCENE && !binding->socket && !d.casing_watch.shoulder && !d.casing_watch.scoped)))
    return false;
  /* The Punisher pump and Deadeye lever can emit the fired shell after
   * loading begins. The emitter and receiver must still prove ownership. */
  if (s.reloading && resource != PUNISHER_RESOURCE && resource != DEADEYE) return false;
  binding->descriptor = descriptor;
  binding->resource = resource;
  binding->receiver_resource = unit_resource;
  binding->slot = rows + 0xa8u * index + 0x90u;
  binding->receiver = u.weapon;
  binding->weapon_ref = u.weapon_ref;
  binding->queue = world + 0x170048;
  binding->aiming = s.aiming;
  binding->scoped = s.aiming && s.controller_active;
  binding->scope_exit = s.shoulder_aim && !binding->pump && d.casing_watch.scoped;
  if (!binding->socket) {
    if (binding->pump || !d.host.projectile_record) return false;
    const CasingBinding *watch = &d.casing_watch;
    if (sample == CASING_WATCH) {
      binding->projectile_record = d.host.projectile_record(resource);
    } else {
      if (descriptor != watch->descriptor || resource != watch->resource ||
          unit_resource != watch->receiver_resource || binding->queue != watch->queue)
        return false;
      binding->projectile_record = watch->projectile_record;
    }
    if (!casing_authored(binding, s.reloading)) return false;
  }
  if (sample == CASING_WATCH && !binding->pump) {
    uint32_t node;
    if (!read_ejector(u.weapon, binding->socket, &node, binding->source_port)) return false;
    binding->belt_port_valid = binding->belt_effect && binding->belt_socket && binding->belt_socket != binding->socket &&
        read_ejector(u.weapon, binding->belt_socket, &node, binding->belt_source_port);
  }
  return true;
}

static bool same_casing_owner(const CasingBinding *a, const CasingBinding *b) {
  /* The same receiver and emitter carry their casing across a native aim edge. */
  return a->renderer == b->renderer && a->slot == b->slot && a->queue == b->queue &&
      a->receiver == b->receiver && a->weapon_ref == b->weapon_ref &&
      a->descriptor == b->descriptor && a->resource == b->resource &&
      a->receiver_resource == b->receiver_resource && a->effect == b->effect &&
      a->belt_effect == b->belt_effect && a->belt_socket == b->belt_socket &&
      a->socket == b->socket && a->pump == b->pump;
}

void tfp_arm_drive_watch_casing(bool enabled) {
  CasingBinding binding = {0};
  const bool valid = enabled && casing_binding(&binding, CASING_WATCH) &&
      (!binding.scope_exit || same_casing_owner(&binding, &d.casing_watch));
  d.casing_watch = valid ? binding : (CasingBinding){0};
  if (!enabled) d.scene_casing_count = 0;
}

bool tfp_arm_drive_casing_candidate(uintptr_t renderer, uint32_t particle) {
  /* Ignore unrelated moves before reading the queued matrix or the full pose. */
  uint32_t pooled;
  return particle && particle != UINT32_MAX && d.casing_watch.slot && renderer == d.casing_watch.renderer &&
      ((u32(d.casing_watch.slot, &pooled) && pooled == particle) ||
       (d.casing_watch.belt_port_valid && u32(d.casing_watch.slot + 4, &pooled) && pooled == particle));
}

/* In the verified queue drain, the MoveParameters matrix is eight bytes
 * into a 96-byte record. The next record must emit this particle's eject
 * event. A pooled casing may also be moved without emitting a new shell. */
static bool casing_emit_follows(uintptr_t queue, uintptr_t pose, uint32_t particle) {
  enum { STRIDE = 96, CAPACITY = 8192, POSE = 8, OPCODE = 88, EMIT = 4 };
  uint32_t count, header[2];
  uint64_t opcode;
  if (pose < queue + POSE) return false;
  const uintptr_t offset = pose - queue - POSE;
  if (offset % STRIDE || offset / STRIDE >= CAPACITY - 1 ||
      !u32(queue + STRIDE * CAPACITY, &count) || count > CAPACITY || offset / STRIDE + 1 >= count)
    return false;
  const uintptr_t next = queue + offset + STRIDE;
  return rd(next, header, sizeof header) && header[0] == particle && header[1] == CASING_EVENT &&
      rd(next + OPCODE, &opcode, sizeof opcode) && opcode == EMIT;
}

static bool casing_origin_matches(const CasingBinding *binding, bool belt, const float origin[3]) {
  /* The renderer can share a pooled particle ID among weapons with
   * the same effect. Match the held receiver's port as seen on the
   * tick or still present at the drain. */
  const float tolerance = .001f;
  if (binding->pump || grip_gap(origin, belt ? d.casing_watch.belt_source_port : d.casing_watch.source_port) <= tolerance) return true;
  uint32_t node;
  float current[3];
  return read_ejector(binding->receiver, belt ? binding->belt_socket : binding->socket, &node, current) &&
      grip_gap(origin, current) <= tolerance;
}

/* Confirm the owned pooled particle is the casing in the live definition.
 * The native renderer uses a chained map with a separate bucket modulus. */
static bool casing_effect_matches(const CasingBinding *binding, uint32_t particle, bool belt) {
  if (!binding->effect) return true;
  uint32_t link;
  if (binding->belt_effect && (!u32(binding->slot + (belt ? 0 : 4), &link) || link == particle)) return false;
  const uintptr_t map = binding->renderer + 0x100;
  uintptr_t rows;
  uint32_t slots, filled, buckets;
  if (!u32(map, &slots) || !ptr(map + 8, &rows) || !u32(map + 24, &filled) ||
      !u32(map + 28, &buckets) || !buckets || buckets > slots ||
      filled > slots || slots > 1048576)
    return false;
  const uint32_t hash = particle * UINT32_C(0x5bd1e995);
  uint32_t index = ((hash ^ (hash >> 24)) * UINT32_C(0x5bd1e995)) % buckets;
  for (unsigned visited = 0; visited < filled && visited < 64 && index < slots; ++visited) {
    struct {
      uint32_t particle, pad;
      uint64_t effect;
      uint32_t emitter, unused, next, reserved;
    } row;
    _Static_assert(sizeof row == 32, "Renderer particle map row must match build 25480438");
    if (!rd(rows + index * sizeof row, &row, sizeof row) || row.next == UINT32_C(0xfffffffe))
      return false;
    if (row.particle == particle) return row.effect == (belt ? binding->belt_effect : binding->effect);
    index = row.next;
  }
  return false;
}

typedef struct {
  uint32_t count, capacity;
  uintptr_t records;
} CasingEvents;

typedef struct {
  uint32_t particle, event;
  float position[3], orientation[4], velocity[3];
  uint8_t has_position, has_override, has_velocity, extra;
} CasingEvent;
_Static_assert(sizeof(CasingEvent) == 52, "Scene casing event must match the renderer");

static bool casing_events(uintptr_t renderer, CasingEvents *events) {
  return rd(renderer + 0x2e8, events, sizeof *events) && events->count <= events->capacity &&
      events->count <= 2048 && (!events->count || events->records >= 65536);
}

void tfp_arm_drive_note_scene_casing(uintptr_t renderer, uint32_t particle, uintptr_t pose,
                                    const TfpGraftMatrix *queued) {
  /* The pool also receives moves that carry no emit. They say nothing about
   * the identity of an earlier, already matched emit in this drain. */
  if (!tfp_arm_drive_casing_candidate(renderer, particle) || !casing_emit_follows(d.casing_watch.queue, pose, particle))
    return;
  if (d.scene_casing_count && d.scene_casings[0].particle == UINT32_MAX) return;
  CasingBinding binding = {0};
  CasingEvents events;
  uint32_t shell;
  if (!u32(d.casing_watch.slot, &shell)) return;
  const bool belt = particle != shell;
  if (!tfp_graft_rigid(queued) || !casing_binding(&binding, CASING_SCENE) ||
      !same_casing_owner(&binding, &d.casing_watch) ||
      !casing_origin_matches(&binding, belt, queued->values + 12) ||
      !casing_events(renderer, &events))
    return;
  /* Each successive burst shot must identify a distinct appended record. */
  if (d.scene_casing_count == SCENE_CASING_LIMIT ||
      (d.scene_casing_count && (pose <= d.scene_casings[d.scene_casing_count-1].move ||
                               events.count <= d.scene_casings[d.scene_casing_count-1].event_index ||
                               !same_casing_owner(&binding, &d.scene_casings[0].binding)))) {
    d.scene_casings[0].particle = UINT32_MAX;
    d.scene_casing_count = 1;
    return;
  }
  SceneCasing *pending = &d.scene_casings[d.scene_casing_count++];
  *pending = (SceneCasing){.binding = binding, .move = pose, .particle = particle, .belt = belt, .event_index = events.count};
  memcpy(pending->origin, queued->values + 12, sizeof pending->origin);
}

bool tfp_arm_drive_scene_casing_pending(uintptr_t renderer) {
  return d.scene_casing_count && (!renderer || d.scene_casings[0].binding.renderer == renderer);
}

TfpCasingResult tfp_arm_drive_take_scene_casing(uintptr_t renderer, uintptr_t *position_at, float position[3],
                                              TfpEjectionKind *kind, const char **reason) {
  *reason = "pending emitter unavailable or ambiguous";
  *kind = TFP_SHELL;
  if (!d.scene_casing_count) return TFP_CASING_REFUSED;
  const SceneCasing pending = d.scene_casings[--d.scene_casing_count];
  *kind = pending.belt ? TFP_BELT_LINK : pending.binding.pump ? TFP_PUMP_SHELL : TFP_SHELL;
  if (pending.particle == UINT32_MAX) return TFP_CASING_REFUSED;
  CasingBinding binding = {0};
  CasingEvents events;
  CasingEvent event;
  uint32_t pooled, node;
  *reason = "scene renderer changed";
  if (renderer != pending.binding.renderer) return TFP_CASING_REFUSED;
  *reason = "held receiver or stance changed";
  if (!casing_binding(&binding, CASING_SCENE) || !same_casing_owner(&binding, &pending.binding))
    return TFP_CASING_REFUSED;
  *reason = "casing emitter changed";
  if (!u32(binding.slot + (pending.belt ? 4 : 0), &pooled) || pooled != pending.particle) return TFP_CASING_REFUSED;
  *reason = "casing effect or particle slot differs from the owned projectile record";
  if (!casing_effect_matches(&binding, pooled, pending.belt)) return TFP_CASING_REFUSED;
  *reason = "scene event was not appended";
  if (!casing_events(renderer, &events) || pending.event_index >= events.count) return TFP_CASING_REFUSED;
  const uintptr_t at = events.records + pending.event_index * sizeof event;
  *reason = "event identity changed";
  if (!rd(at, &event, sizeof event) || event.particle != pooled || event.event != CASING_EVENT ||
      event.has_position != 1) return TFP_CASING_REFUSED;
  *reason = "event origin differs from the queued move";
  if (memcmp(event.position, pending.origin, sizeof pending.origin)) return TFP_CASING_REFUSED;
  *reason = "ejection port unavailable";
  if (!read_ejector(binding.receiver, pending.belt ? binding.belt_socket : binding.socket, &node, position)) return TFP_CASING_REFUSED;
  const float gap = grip_gap(event.position, position);
  *reason = NULL;
  if (gap < CASING_PORT_TOLERANCE_M) return TFP_CASING_ALIGNED;
  if (!(gap <= .30f)) {
    *reason = "ejection port too far from the original event";
    return TFP_CASING_REFUSED;
  }
  *position_at = at + offsetof(CasingEvent, position);
  return TFP_CASING_CORRECTED;
}

TfpCasingResult tfp_arm_drive_align_casing(uintptr_t renderer, uint32_t particle, uintptr_t pose,
                                         const TfpGraftMatrix *queued, TfpGraftMatrix *aligned) {
  CasingBinding binding = {0};
  const CasingBinding *watch = &d.casing_watch;
  uint32_t pooled, node;
  /* A cached slot only identifies a candidate. Recheck the local weapon,
   * view and pool at the drain, including aim changes since the tick. */
  if (!particle || particle == UINT32_MAX || !watch->slot || watch->scope_exit || watch->renderer != renderer || !tfp_graft_rigid(queued) ||
      !casing_binding(&binding, CASING_MOVE) || binding.pump || binding.aiming != watch->aiming || !same_casing_owner(&binding, watch) ||
      !u32(binding.slot, &pooled) || pooled != particle || !casing_effect_matches(&binding, particle, false) ||
      !casing_emit_follows(binding.queue, pose, particle))
    return TFP_CASING_REFUSED;
  float position[3];
  if (!read_ejector(binding.receiver, binding.socket, &node, position)) return TFP_CASING_REFUSED;
  const float gap = grip_gap(queued->values + 12, position);
  if (gap < CASING_PORT_TOLERANCE_M) return TFP_CASING_ALIGNED;
  if (!(gap <= .30f)) return TFP_CASING_REFUSED;
  *aligned = *queued;
  memcpy(aligned->values + 12, position, sizeof position);
  return TFP_CASING_CORRECTED;
}

static void hand_sample(const Units *u, bool written, bool reloading) {
  if (!written) hands.has_reach = false;
  if (!hands.on || !d.bound || d.bend || u->gun_away || !u->camera || !u->weapon) return;
  TfpGraftMatrix camera, receiver;
  if (!world_of(u->camera, 0, &camera) || !world_of(u->weapon, 0, &receiver)) return;

  TfpArmHands sample = {.now = d.now, .frame = d.stats.draw.count, .weapon = u->weapon_ref,
                       .animated = d.on, .written = written, .weight = d.on && !d.plant.on ? d.weight : 0,
                       .planted = d.on && d.plant.on, .left_plant = d.plant.arm[0].share,
                       .right_plant = d.plant.arm[1].share, .fire_down = d.fire, .reloading = reloading};
  sample.native_grip_gap = d.vis.entry_own_m;
  sample.reload_home_gap = d.grip.reload_home;
  sample.reload_carry_gap = reload_carry_gap();
  sample.has_vault_mount = written && (d.owned & VAULT_ROOT_BIT);
  if (sample.has_vault_mount) {
    memcpy(sample.vault_offset, d.vault.offset, sizeof sample.vault_offset);
    sample.vault_turn_degrees = d.vault.turn_degrees;
  }
  sample.melee = written && sample.planted && d.plant.melee.written;
  sample.skin = written && plant_skin.frame.rig_worlds && plant_skin.frame.mesh[0].worlds;
  const TfpGraftMatrix in_view = tfp_graft_relative(&receiver, &camera);
  shake_vector(&in_view, sample.receiver);
  TfpGraftMatrix rig_eye, rig_root, rig_socket;
  const unsigned socket = d.map.fp[TFP_GRAFT_JOINTS - 1];
  if (world_of(u->rig, TFP_GRAFT_RIG_EYE, &rig_eye) && world_of(u->rig, TFP_GRAFT_RIG_ROOT, &rig_root) &&
      world_of(u->rig, socket, &rig_socket)) {
    sample.has_mount_trace = true;
    shake_vector(&camera, sample.camera_world);
    shake_vector(&rig_eye, sample.eye_world);
    shake_vector(&rig_root, sample.root_world);
    shake_vector(&rig_socket, sample.socket_world);
    shake_vector(&receiver, sample.receiver_world);
    if (!written && d.host.camera_sample)
      sample.has_camera_sample = d.host.camera_sample(u->camera_ref, &sample.camera_sample);
  }
  static const uint32_t nodes[] = {RIG_ELBOW, RIG_HAND, RIG_RIGHT_ELBOW, RIG_RIGHT_HAND};
  float *const limbs[] = {sample.left_elbow, sample.left_wrist, sample.right_elbow, sample.right_wrist};
  for (unsigned i = 0; i < sizeof nodes / sizeof *nodes; ++i) {
    TfpGraftMatrix joint;
    if (sample.skin) joint = plant_skin.rig_drawn[nodes[i]];
    else if (!world_of(u->rig, nodes[i], &joint)) return;
    const TfpGraftMatrix on_receiver = tfp_graft_relative(&joint, &receiver);
    shake_vector(&on_receiver, limbs[i]);
  }
  TfpGraftMatrix grip;
  if (d.vis.on && d.vis.gun == u->weapon && unit(d.vis.grip_ref) == d.vis.grip && world_of(d.vis.grip, d.vis.grip_node, &grip)) {
    const TfpGraftMatrix on_receiver = tfp_graft_relative(&grip, &receiver);
    memcpy(sample.grip_node, on_receiver.values + 12, sizeof sample.grip_node);
    sample.has_grip = true;
  }
  if (written && hands.has_reach) {
    memcpy(sample.grip_target, hands.grip_target, sizeof sample.grip_target);
    memcpy(sample.grip_solved, hands.grip_solved, sizeof sample.grip_solved);
    sample.shoulder_anchor_limited = d.grip.receiver_shoulder_lagging;
    sample.raise_anchor_limited = hands.raise_anchor_limited;
    sample.carry_wrist_limited = hands.carry_wrist_limited;
    sample.shoulder_shift_limited = hands.shoulder_shift_limited;
    sample.endpoint_limited = hands.endpoint_limited;
    sample.reload_path = hands.reload_path;
    sample.has_reach = true;
  }
  hands.ring[(hands.head + hands.count) % HAND_RING] = sample;
  if (hands.count < HAND_RING) hands.count++;
  else hands.head = (hands.head + 1) % HAND_RING;
}
void tfp_arm_drive_set_hand_trace(bool on) {
  hands.on = on;
  if (!on) hands.head = hands.count = ejectors.head = ejectors.count = 0;
}
unsigned tfp_arm_drive_hand_take(TfpArmHands *out, unsigned max) {
  unsigned n = 0;
  for (; n < max && hands.count; ++n, hands.head = (hands.head + 1) % HAND_RING, hands.count--) out[n] = hands.ring[hands.head];
  return n;
}
unsigned tfp_arm_drive_ejector_take(TfpArmEjector *out, unsigned max) {
  unsigned n = 0;
  for (; n < max && ejectors.count; ++n, ejectors.head = (ejectors.head + 1) % HAND_RING, ejectors.count--)
    out[n] = ejectors.ring[ejectors.head];
  return n;
}

/* ---- round 85: the copy hung from shoulders fixed in the camera's frame (src/arm_anchor.h) ---- */
static unsigned joint_of(unsigned node) {
  return node >= 10 && node < 50 ? node - 10 : node == 58 ? 40 : node == TFP_GRAFT_RIG_SOCKET ? TFP_GRAFT_JOINTS - 1 : TFP_GRAFT_JOINTS;
}
/* poses: the copy's 42 locals (tfp_graft_pose), changed in place: with socket_game the arms carried onto the game's socket and the
 * socket the game's; then each arm re-hung from its anchor. rig_now: the rig as the game seated it this frame; base: the game's
 * locals. */
static void anchor_copy(const Units *u, const TfpGraftMatrix *rig_now, const TfpGraftLocal *base, TfpGraftMatrix *poses) {
  TfpArmDriveAnchor *a = &d.anim.seen;
  const unsigned socket = TFP_GRAFT_JOINTS - 1;
  d.anim.has_left = false;
  if (!d.anim.on || d.bend || d.joints != TFP_GRAFT_JOINTS) return;
  a->frames++;
  if (d.anim.socket_game) { /* the gun stays the game's: the copy's arms go with it, as the body holds it */
    const TfpGraftMatrix game = tfp_graft_local_matrix(&base[socket]);
    TfpGraftMatrix c;
    if (!u->gun_away && tfp_arm_anchor_rebase(&poses[socket], &game, &c)) {
      for (unsigned i = 0; i < d.joints; ++i)
        if (i != socket && d.map.parent[i] == TFP_GRAFT_RIG_ROOT) poses[i] = tfp_graft_product(&poses[i], &c);
      a->rebased++;
    }
    poses[socket] = game, a->socket_kept++;
  }
  TfpGraftMatrix camera;
  if (!u->camera || !world_of(u->camera, 0, &camera) || !tfp_graft_rigid(&camera) || !tfp_graft_rigid(&rig_now[TFP_GRAFT_RIG_ROOT])) {
    a->refused += 2;
    return;
  }
  const TfpGraftMatrix eye = tfp_graft_relative(&camera, &rig_now[TFP_GRAFT_RIG_ROOT]); /* the camera in node 7's frame */
  const double seconds = d.anim.guard_at && d.now > d.anim.guard_at ? (double)(d.now - d.anim.guard_at) / 1000 : 0;
  if (d.now) d.anim.guard_at = d.now;
  static const unsigned hands[2] = {13, 34};
  for (unsigned side = 0; side < 2; ++side) {
    const unsigned h = joint_of(hands[side]);
    const unsigned fj = h < d.joints && d.map.fp[h] == hands[side] ? joint_of(d.map.parent[h]) : TFP_GRAFT_JOINTS;
    const unsigned uj = fj < d.joints ? joint_of(d.map.parent[fj]) : TFP_GRAFT_JOINTS;
    if (uj >= d.joints || uj == socket) { a->refused++; continue; }
    /* the upper arm's parent in node 7's frame (identity when it hangs from 7), and the node under 7 that carries it */
    TfpGraftMatrix pw = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    unsigned top = uj, steps = 0;
    bool ok = true;
    for (unsigned p = d.map.parent[uj]; p != TFP_GRAFT_RIG_ROOT; p = d.map.parent[joint_of(p)]) {
      const unsigned pj = joint_of(p);
      if (pj >= d.joints || pj == socket || ++steps > 4) { ok = false; break; }
      pw = tfp_graft_product(&pw, &poses[pj]), top = pj;
    }
    a->chain[side][0] = d.map.fp[uj], a->chain[side][1] = d.map.fp[fj], a->chain[side][2] = hands[side], a->top[side] = d.map.fp[top];
    TfpGraftMatrix upper = tfp_graft_product(&poses[uj], &pw), fore = poses[fj], hand = poses[h];
    const TfpGraftMatrix was = upper;
    double at[3], pole[3];
    tfp_arm_anchor_point(&eye, d.anim.eye[side], at), tfp_arm_anchor_direction(&eye, d.anim.pole[side], pole);
    TfpArmAnchorResult r;
    if (!ok || !tfp_arm_anchor_solve(&upper, &fore, &hand, at, pole, &r)) { a->refused++; continue; }
    if (top == uj) poses[uj] = upper;
    else { /* the carrier moved by the shoulder's move; the upper arm's own turn from the solved one, its position kept */
      for (unsigned k = 0; k < 3; ++k) poses[top].values[12 + k] += upper.values[12 + k] - was.values[12 + k];
      TfpGraftMatrix ur = upper, pr = pw;
      for (unsigned k = 0; k < 3; ++k) ur.values[12 + k] = pr.values[12 + k] = 0;
      const TfpGraftMatrix lr = tfp_graft_relative(&ur, &pr);
      for (unsigned i = 0; i < 3; ++i) memcpy(poses[uj].values + 4 * i, lr.values + 4 * i, 3 * sizeof(float));
    }
    poses[fj] = fore, poses[h] = hand;
    a->solved[side]++;
    { /* the view guard: the copy's hand as the eye sees it; an arm whose hand rises into the view eases to the game's own pose */
      const TfpGraftMatrix wf = tfp_graft_product(&fore, &upper), wh = tfp_graft_product(&hand, &wf);
      double rel[3], forward = 0, up = 0;
      for (unsigned k = 0; k < 3; ++k) rel[k] = (double)wh.values[12 + k] - eye.values[12 + k];
      for (unsigned k = 0; k < 3; ++k) forward += rel[k] * eye.values[4 + k], up += rel[k] * eye.values[8 + k];
      const double want = tfp_arm_anchor_guard_share(forward, up);
      if (!d.anim.guard_at || !(d.anim.guard[side] >= 0)) d.anim.guard[side] = want;
      d.anim.guard[side] = tfp_arm_anchor_guard_ease(d.anim.guard[side], want, seconds);
      const float g = (float)d.anim.guard[side];
      if (g < 1) {
        a->guarded[side]++;
        if (g < a->least[side]) a->least[side] = g;
        for (unsigned j = 0; j < d.joints; ++j) { /* the upper arm, its carrier, and everything hanging from the upper arm */
          bool under = j == uj || j == top;
          for (unsigned p = d.map.fp[j], n = 0; !under && p != TFP_GRAFT_RIG_ROOT && n < 8; ++n) {
            const unsigned pj = joint_of(p);
            if (pj >= d.joints) break;
            under = pj == uj;
            p = d.map.parent[pj];
          }
          if (!under || j == socket) continue;
          TfpGraftLocal mixed;
          if (tfp_graft_mix(&base[j], &poses[j], g, &mixed)) poses[j] = tfp_graft_local_matrix(&mixed);
        }
      }
    }
    if (r.hand_m > a->hand_m[side]) a->hand_m[side] = r.hand_m;
    if (r.shoulder_m > a->shoulder_m[side]) a->shoulder_m[side] = r.shoulder_m;
    if (r.elbow_m > a->elbow_m[side]) a->elbow_m[side] = r.elbow_m;
    if (!side) d.anim.has_left = true, memcpy(d.anim.left_at, at, sizeof at), memcpy(d.anim.left_pole, pole, sizeof pole);
  }
}
/* grip_frame's reach with the anchored copy: the hand turned to the forearm the anchored arm will make (round 70's hold). node:
 * the grip node's frame, target: the hand's (both in node 7's frame); arm: the three locals the reach starts from. */
static void anchor_hold(const TfpGraftMatrix arm[3], const TfpGraftMatrix *node, TfpGraftMatrix *target) {
  if (!tfp_og_frame_ok(&arm[0]) || !tfp_og_frame_ok(&arm[1]) || !tfp_og_frame_ok(&arm[2])) return;
  const TfpOgFrame L[3] = {tfp_og_frame(&arm[0]), tfp_og_frame(&arm[1]), tfp_og_frame(&arm[2])};
  const TfpOgFrame wf = tfp_og_then(&L[1], &L[0]), wh = tfp_og_then(&L[2], &wf);
  double ua[3], fa[3], e[3];
  tfp_og_sub(wf.p, L[0].p, ua), tfp_og_sub(wh.p, wf.p, fa);
  const double p[3] = {target->values[12], target->values[13], target->values[14]};
  if (!tfp_og_elbow_at(d.anim.left_at, p, tfp_og_len(ua), tfp_og_len(fa), d.anim.left_pole, e)) return;
  const bool posed = d.grip.pose_on && d.grip.has_k;
  double at[3], up[3], turn, tilt;
  if (posed) tfp_grip_pose_in_hand(&d.grip.k, tfp_gf_handle_at, 1, at), tfp_grip_pose_in_hand(&d.grip.k, tfp_gf_handle_up, 0, up);
  else memcpy(at, tfp_gf_handle_at, sizeof at), memcpy(up, tfp_gf_handle_up, sizeof up);
  TfpGraftMatrix natural;
  if (!tfp_grip_hold_natural(target, at, up, e, TFP_GRIP_HOLD_TURN_DEGREES * TFP_OG_PI / 180, TFP_GRIP_HOLD_TILT_DEGREES * TFP_OG_PI / 180, &natural, &turn, &tilt))
    return;
  d.grip.hold_k = tfp_graft_relative(&natural, node), d.grip.has_hold = tfp_graft_rigid(&d.grip.hold_k);
  if (d.grip.has_hold) *target = natural, d.grip.hold_turn = (float)(turn * 180 / TFP_OG_PI), d.grip.hold_tilt = (float)(tilt * 180 / TFP_OG_PI);
}
void tfp_arm_drive_set_anchor(bool on, bool socket_game, const double left_eye[3], const double right_eye[3]) {
  static const double lp[3] = TFP_ARM_ANCHOR_LEFT_POLE, rp[3] = TFP_ARM_ANCHOR_RIGHT_POLE, le[3] = TFP_ARM_ANCHOR_LEFT_EYE, re[3] = TFP_ARM_ANCHOR_RIGHT_EYE;
  d.anim.on = on, d.anim.socket_game = on && socket_game;
  memcpy(d.anim.eye[0], left_eye ? left_eye : le, sizeof le), memcpy(d.anim.eye[1], right_eye ? right_eye : re, sizeof re);
  memcpy(d.anim.pole[0], lp, sizeof lp), memcpy(d.anim.pole[1], rp, sizeof rp);
  if (d.anim.seen.frames == 0) d.anim.seen.least[0] = d.anim.seen.least[1] = 1;
  if (!on) d.anim.has_left = false;
}
void tfp_arm_drive_anchor_take(TfpArmDriveAnchor *out) {
  *out = d.anim.seen;
  const TfpArmDriveAnchor keep = d.anim.seen;
  memset(&d.anim.seen, 0, sizeof d.anim.seen);
  d.anim.seen.least[0] = d.anim.seen.least[1] = 1;
  memcpy(d.anim.seen.chain, keep.chain, sizeof keep.chain), memcpy(d.anim.seen.top, keep.top, sizeof keep.top);
}
const char *tfp_arm_drive_anchor_line(const TfpArmDriveAnchor *a) {
  static char line[520];
  snprintf(line, sizeof line,
           "%llu frames, left re-hung %llu (nodes %u-%u-%u under %u; most: hand %.3f, shoulder %.3f, elbow %.3f m from the copy's), right %llu "
           "(nodes %u-%u-%u under %u; hand %.3f, shoulder %.3f, elbow %.3f m), %llu refused; the socket the game's on %llu (%llu carried onto it); "
           "the view guard: left on %llu frames (least share %.2f), right on %llu (%.2f)",
           (unsigned long long)a->frames, (unsigned long long)a->solved[0], a->chain[0][0], a->chain[0][1], a->chain[0][2], a->top[0], (double)a->hand_m[0],
           (double)a->shoulder_m[0], (double)a->elbow_m[0], (unsigned long long)a->solved[1], a->chain[1][0], a->chain[1][1], a->chain[1][2], a->top[1],
           (double)a->hand_m[1], (double)a->shoulder_m[1], (double)a->elbow_m[1], (unsigned long long)a->refused, (unsigned long long)a->socket_kept,
           (unsigned long long)a->rebased, (unsigned long long)a->guarded[0], (double)a->least[0], (unsigned long long)a->guarded[1], (double)a->least[1]);
  return line;
}

void tfp_arm_drive_set_planted(bool on, unsigned stance, bool learn) {
  if (d.plant.on && !on) memset(&d.plant, 0, sizeof d.plant);
  d.plant.on = on, d.plant.stance = stance, d.plant.learn = learn;
}
void tfp_arm_drive_set_sprinting(bool on) { d.sprinting = on; }
void tfp_arm_drive_set_plant_melee(bool on) {
  if (!on) {
    memset(&d.plant.melee, 0, sizeof d.plant.melee);
    d.melee_started = 0;
  }
  d.plant_melee_on = on;
}
bool tfp_arm_drive_native_melee(uint32_t avatar, uint64_t now) {
  if (!d.plant_melee_on || !d.bound || !avatar || d.units.avatar != avatar) return false;
  d.melee_started = now;
  d.melee_world = d.units.world;
  d.melee_avatar = avatar;
  return true;
}

static bool native_melee_recent(const Units *u, uint64_t now) {
  return d.melee_started && u->avatar == d.melee_avatar && u->world == d.melee_world &&
         (now >= d.melee_started ? now - d.melee_started <= 500 : d.melee_started - now <= 35);
}

static unsigned plant_side(unsigned joint) {
  const unsigned node = joint < 40 ? d.map.fp[joint] : d.map.parent[joint];
  return node >= RIG_RIGHT_SHOULDER;
}

static void store_plant_locals(unsigned side, const TfpGraftLocal *pose, const TfpGraftMatrix *socket) {
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS - 1; ++i) {
    if (plant_side(i) != side) continue;
    const TfpGraftMatrix local = tfp_graft_local_matrix(&pose[i]);
    d.plant.locals[i] = d.map.parent[i] == TFP_GRAFT_RIG_ROOT ? tfp_graft_relative(&local, socket) : local;
  }
}

static const float PLANT_RETURN_MS = 300.f;
static const float PLANT_SETTLING_SHARE = .99f;
static const float PLANT_REACH_RELEASE_MS = 220.f;
static const float PLANT_TRIGGER_ELBOW_MS = 200.f;
static const float PLANT_COVER_ELBOW_MS = 240.f;

static bool plant_wrist_still(PlantArm *arm, const TfpGraftMatrix *wrist, uint64_t settle_ms) {
  if (!arm->still_since || !within(wrist, &arm->candidate, .006f, 6.f)) {
    arm->still_since = d.now;
    arm->candidate = *wrist;
  }
  return d.now - arm->still_since >= settle_ms;
}

static void store_support_points(const TfpGraftMatrix *on_socket) {
  static const unsigned nodes[] = {10, RIG_ELBOW};
  for (unsigned n = 0; n < 2; ++n)
    for (unsigned i = 0; i < 3; ++i)
      d.plant.support_return_points[n][i] = on_socket[joint_of(nodes[n])].values[12 + i];
}

/* Fit the return around the wrist, with the other two joints approaching
 * carry in the rifle's frame. Each point is a guide for the rigid arm solve. */
static bool follow_plant_support(const TfpGraftMatrix *socket, float elapsed, double shoulder[3], double elbow[3],
                                 const float wrist[3], double upper, double fore, double return_speed,
                                 const double *previous_wrist) {
  const TfpOgFrame frame = tfp_og_frame(socket);
  const double limit = .00039 * elapsed;
  double *const points[] = {shoulder, elbow};
  double (*const followed)[3] = d.plant.support_return_points;
  double next[2][3];
  bool lagging = false;
  for (unsigned n = 0; n < 2; ++n) {
    double rel[3], delta[3];
    tfp_og_sub(points[n], frame.p, rel);
    for (unsigned i = 0; i < 3; ++i) next[n][i] = tfp_og_dot(rel, frame.r[i]);
    tfp_og_sub(next[n], followed[n], delta);
    const double gap = tfp_og_len(delta);
    if (gap > limit) {
      lagging = true;
      for (unsigned i = 0; i < 3; ++i) next[n][i] = followed[n][i] + delta[i] * (limit / gap);
    }
  }
  if (return_speed > 0 && elapsed > 0) {
    const double contact[] = {wrist[0], wrist[1], wrist[2]};
    if (tfp_og_limit_return_guide_from(followed, next, contact, previous_wrist ? previous_wrist : contact,
                                       upper, fore, return_speed * elapsed)) lagging = true;
  }
  memcpy(followed, next, sizeof next);
  for (unsigned n = 0; n < 2; ++n) {
    for (unsigned i = 0; i < 3; ++i) {
      points[n][i] = frame.p[i];
      for (unsigned j = 0; j < 3; ++j) points[n][i] += followed[n][j] * frame.r[j][i];
    }
  }
  return lagging;
}

/* Keep the elbow bend on a continuous arc around the fixed trigger wrist.
 * The blended pole can cross the reach line and appear on the opposite
 * side. Bound that turn in the receiver frame before solving the arm. */
static bool follow_cover_elbow(const TfpGraftMatrix *socket, float elapsed, const double shoulder[3],
                               const double wrist[3], double pole[3]) {
  const TfpOgFrame mount = tfp_og_frame(socket);
  double axis[3], current[3] = {0}, desired[3];
  tfp_og_sub(wrist, shoulder, axis);
  const double length = tfp_og_len(axis);
  if (length < 1e-6) return false;
  for (unsigned i = 0; i < 3; ++i) axis[i] /= length;
  if (!d.plant.has_trigger_bend) {
    const unsigned upper = joint_of(RIG_RIGHT_SHOULDER), fore = joint_of(RIG_RIGHT_ELBOW);
    const TfpGraftMatrix elbow = tfp_graft_product(&d.plant.locals[fore], &d.plant.locals[upper]);
    for (unsigned i = 0; i < 3; ++i)
      d.plant.trigger_bend[i] = elbow.values[12 + i] - d.plant.locals[upper].values[12 + i];
  }
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j) current[i] += d.plant.trigger_bend[j] * mount.r[j][i];
  const double along = tfp_og_dot(current, axis), target_along = tfp_og_dot(pole, axis);
  for (unsigned i = 0; i < 3; ++i) {
    current[i] -= along * axis[i];
    desired[i] = pole[i] - target_along * axis[i];
  }
  const double have = tfp_og_len(current), want = tfp_og_len(desired);
  if (have < 1e-6) return false;
  for (unsigned i = 0; i < 3; ++i) current[i] /= have;
  double tangent[3];
  tfp_og_cross(axis, current, tangent);
  const double across = tfp_og_dot(desired, tangent), forward = tfp_og_dot(desired, current);
  double turn = want < 1e-6 ? 0 : atan2(across, forward);
  if (forward < 0 && fabs(across) <= want * .001)
    turn = tangent[2] > 0 ? -TFP_OG_PI : TFP_OG_PI; /* prefer down at the exact opposite bend */
  const double limit = elapsed * (620. * TFP_OG_PI / 180000.);
  const double step = fmin(limit, fmax(-limit, turn));
  const double along_bend = cos(step), around_bend = sin(step);
  for (unsigned i = 0; i < 3; ++i) pole[i] = along_bend * current[i] + around_bend * tangent[i];
  for (unsigned i = 0; i < 3; ++i) d.plant.trigger_bend[i] = tfp_og_dot(pole, mount.r[i]);
  d.plant.has_trigger_bend = true;
  return fabs(turn) > limit;
}

/* Independent shoulder and forearm blends can move the wrist off the grip.
 * Use the blended shoulder and elbow to solve to the intended wrist.
 * A nonnegative interval follows the support guides or the trigger bend. */
static bool plant_arm_to_wrist(unsigned side, const TfpGraftMatrix *wrist, const TfpGraftMatrix *socket, TfpGraftLocal *target,
                              float follow_ms, bool keep_extension, double return_speed, const double *previous_wrist) {
  static const unsigned bones[2][3] = {{10, RIG_ELBOW, RIG_HAND}, {RIG_RIGHT_SHOULDER, RIG_RIGHT_ELBOW, RIG_RIGHT_HAND}};
  const unsigned *nodes = bones[side];
  const unsigned upper = joint_of(nodes[0]), fore = joint_of(nodes[1]), hand = joint_of(nodes[2]);
  if (d.map.parent[upper] != TFP_GRAFT_RIG_ROOT || d.map.parent[fore] != nodes[0] || d.map.parent[hand] != nodes[1]) return false;
  const TfpGraftMatrix in_rig = tfp_graft_product(wrist, socket);
  const TfpGraftMatrix arm[3] = {tfp_graft_local_matrix(&target[upper]), tfp_graft_local_matrix(&target[fore]), tfp_graft_local_matrix(&target[hand])};
  const TfpOgFrame local[3] = {tfp_og_frame(&arm[0]), tfp_og_frame(&arm[1]), tfp_og_frame(&arm[2])};
  const TfpOgFrame elbow = tfp_og_then(&local[1], &local[0]), goal = tfp_og_frame(&in_rig);
  const double upper_length = tfp_og_len(local[1].p), fore_length = tfp_og_len(local[2].p);
  if (!(upper_length > 1e-4) || !(fore_length > 1e-4)) return false;
  double shoulder[3], guide[3];
  memcpy(shoulder, local[0].p, sizeof shoulder);
  memcpy(guide, elbow.p, sizeof guide);
  bool lagging = !side && follow_ms >= 0 && follow_plant_support(socket, follow_ms, shoulder, guide,
                                                                wrist->values + 12, upper_length, fore_length, return_speed,
                                                                previous_wrist);
  TfpOffhand reach = {.has_pole = true, .has_anchor = true};
  tfp_og_sub(guide, shoulder, reach.pole);
  if (side && follow_ms >= 0) lagging = follow_cover_elbow(socket, follow_ms, shoulder, goal.p, reach.pole);
  double stretch = TFP_OG_STRETCH;
  if (keep_extension) {
    /* The planted trigger arm may already be almost straight. Starting
     * the solve should not pull that shoulder forward and bend the elbow. */
    const TfpOgFrame placed_wrist = tfp_og_then(&local[2], &elbow);
    double extent[3];
    tfp_og_sub(placed_wrist.p, local[0].p, extent);
    stretch = fmax(stretch, fmin(1., tfp_og_len(extent) / (upper_length + fore_length)));
  }
  tfp_og_full(&reach, local, shoulder, local[0].p, elbow.p, upper_length, fore_length, &goal, 0, stretch);
  if (!reach.has_full) return false;
  const unsigned joints[3] = {upper, fore, hand};
  for (unsigned i = 0; i < 3; ++i) {
    target[upper].position[i] += (float)reach.full_shift[i];
    for (unsigned row = 0; row < 3; ++row)
      for (unsigned col = 0; col < 3; ++col)
        target[joints[i]].basis[3 * row + col] = (float)reach.full[i][row][col];
  }
  return lagging;
}

/* A chambered reload can open the trigger-side grip even though that hand
 * has no task. Retain its sampled carry contact while the stock arm moves
 * the elbow. The index stays animated. The Diligence's thumb is idle too. */
static struct {
  uintptr_t world;
  uint32_t rig, weapon, grip;
  uint64_t seen_at, carry_at, begin, last_reload;
  TfpGraftMatrix wrist, fingers[12];
  bool reloading, active;
} trigger_grasp_hold;

static float trigger_grasp_weight(float gap, uint64_t elapsed, uint64_t after) {
  const float acquire = fminf(1, (float)elapsed / 24);
  const float retreat = fminf(1, fmaxf(0, (.028f - gap) / .008f));
  const float exit = 1 - fminf(1, after > 50 ? (float)(after - 50) / 35 : 0);
  return acquire*acquire*(3-2*acquire) * retreat*retreat*(3-2*retreat) * exit*exit*(3-2*exit);
}

static void keep_reload_trigger_grasp(const Units *u, bool eligible, bool reloading, bool aiming,
                                      const TfpGraftMatrix *root, const TfpGraftMatrix *rig, TfpGraftLocal *target) {
  bool supported = (d.vis.adjudicator_vertical_grip || d.vis.diligence_vertical) &&
      d.grip.fingers.ok && !d.grip.pose_on;
  if (!supported && eligible && d.grip.fingers.fitted_grasp) {
    uint64_t weapon;
    supported = u->weapon_descriptor && rd(u->weapon_descriptor, &weapon, sizeof weapon) &&
        (weapon == LIBERATOR_RESOURCE || weapon == PENETRATOR_RESOURCE);
  }
  if (!eligible || !supported) {
    memset(&trigger_grasp_hold, 0, sizeof trigger_grasp_hold);
    return;
  }
  if (trigger_grasp_hold.world != u->world || trigger_grasp_hold.rig != u->rig_ref ||
      trigger_grasp_hold.weapon != u->weapon_ref || trigger_grasp_hold.grip != d.vis.grip_ref ||
      d.now < trigger_grasp_hold.seen_at || d.now - trigger_grasp_hold.seen_at > 100) {
    memset(&trigger_grasp_hold, 0, sizeof trigger_grasp_hold);
    trigger_grasp_hold.world = u->world;
    trigger_grasp_hold.rig = u->rig_ref;
    trigger_grasp_hold.weapon = u->weapon_ref;
    trigger_grasp_hold.grip = d.vis.grip_ref;
  }
  trigger_grasp_hold.seen_at = d.now;
  const TfpGraftMatrix *socket = &rig[TFP_GRAFT_RIG_SOCKET], *wrist = &rig[RIG_RIGHT_HAND];
  if (!tfp_graft_rigid(root) || !tfp_graft_rigid(socket) || !tfp_graft_rigid(wrist)) return;
  const TfpGraftMatrix local_wrist = tfp_graft_relative(wrist, socket);
  /* Each chain has three joints. The index is between the middle finger
   * and the thumb in the rig, so the last chain skips it. */
  static const unsigned chain_start[] = {1, 4, 7, 13};
  const unsigned finger_joints = d.vis.diligence_vertical ? 12 : 9;
  unsigned joint[12];
  for (unsigned i = 0; i < finger_joints; ++i) {
    const unsigned node = RIG_RIGHT_HAND + chain_start[i / 3] + i % 3;
    joint[i] = joint_of(node);
    const unsigned parent = i % 3 == 0 ? RIG_RIGHT_HAND : node - 1;
    if (joint[i] >= d.joints || d.map.fp[joint[i]] != node || d.map.parent[joint[i]] != parent) return;
  }
  if (reloading && !trigger_grasp_hold.reloading) {
    /* Acquire only at the hip. A reload that already owns this contact
     * still needs it when the player raises the rifle into aim. */
    trigger_grasp_hold.active = !aiming && trigger_grasp_hold.carry_at &&
        d.now - trigger_grasp_hold.carry_at <= 100 && d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
    trigger_grasp_hold.begin = d.now;
  }
  trigger_grasp_hold.reloading = reloading;
  if (reloading) trigger_grasp_hold.last_reload = d.now;
  const uint64_t after = d.now - trigger_grasp_hold.last_reload;
  if (!reloading && (!trigger_grasp_hold.active || after >= 85)) {
    trigger_grasp_hold.active = false;
    if (aiming || d.grip.action) {
      trigger_grasp_hold.carry_at = 0;
      return;
    }
    trigger_grasp_hold.wrist = local_wrist;
    for (unsigned i = 0; i < finger_joints; ++i)
      trigger_grasp_hold.fingers[i] = tfp_graft_local_matrix(&target[joint[i]]);
    trigger_grasp_hold.carry_at = d.now;
    return;
  }
  if (!trigger_grasp_hold.active) return;
  const float gap = grip_gap(local_wrist.values + 12, trigger_grasp_hold.wrist.values + 12);
  if (gap >= .028f) {
    trigger_grasp_hold.active = false;
    return;
  }
  const float weight = trigger_grasp_weight(gap, d.now - trigger_grasp_hold.begin, after);
  if (weight == 0) return;
  TfpGraftLocal eased = {0};
  tfp_graft_set_local(&eased, &local_wrist);
  if (!tfp_graft_mix(&eased, &trigger_grasp_hold.wrist, weight, &eased)) return;
  const TfpGraftMatrix wrist_target = tfp_graft_local_matrix(&eased);
  const TfpGraftMatrix socket_in_rig = tfp_graft_relative(socket, root);
  plant_arm_to_wrist(1, &wrist_target, &socket_in_rig, target, -1, true, 0, NULL);
  for (unsigned i = 0; i < finger_joints; ++i)
    tfp_graft_mix(&target[joint[i]], &trigger_grasp_hold.fingers[i], weight, &target[joint[i]]);
}

/* The support wrist and glove pass around the front edge of the standard
 * Vertical Grip on the way back from the magazine. The key positions are
 * distances to the settled wrist. Offsets are in the fitting's frame (mm),
 * rotations in the wrist's and each finger's own frame (degrees). */
static bool grip_return_shape(double distance_mm, bool empty, double out[11]) {
  static const double partial_keys[] = {0, 20, 42, 64, 88, 116, 155, 205};
  static const double partial_pose[][11] = {
    {0},
    { .1, .7, 1.4, 2.2,-3.6, -.4, -3.0, -.5,  0, -1.2, -1.2},
    {8.3,2.7, 2.8, 9.5,-7.5,-5.9, -8.5,-4.3,  0, -3.3, -2.5},
    {16.8,4.3,6.7,13.7,-11.6,-12.3,-13.7,-7.1,-.7,-3.3,-6.1},
    {22.6,5.5,12.6,16.3,-15.2,-18.5,-18.4,-8.6,-.5,-3.1,-10.4},
    {23.7,6.4,16.3,16.1,-19.8,-23.7,-20.5,-8.3,-.5,-3.0,-10.0},
    {21.9,6.1,15.3,15.0,-19.0,-22.3,-19.4,-7.7,-.5,-2.8,-9.3},
    {0}
  };
  /* The empty magazine animation approaches the same fitting from a different
   * angle before the trigger hand operates the bolt. Distances are in mm. */
  static const double empty_keys[] = {0, 11, 22, 35, 52, 74, 94, 120, 150, 180, 202, 245};
  static const double empty_pose[][11] = {
    {0},
    {1.08, 0.02, -0.76, -0.08, -0.27, -0.02, -2.16, 0.01, 0.00, 0.00, 0.00},
    {5.67, 0.52, -1.68, 2.15, -2.83, -1.13, -5.61, -1.70, 0.00, 0.00, -1.22},
    {13.70, 1.77, -1.85, 6.83, -4.19, -3.98, -9.94, -4.72, 0.00, 0.00, -2.26},
    {20.22, 4.67, -0.51, 13.21, -8.91, -7.38, -14.21, -8.84, 0.71, 0.00, -4.65},
    {24.77, 7.42, 2.03, 18.00, -13.12, -8.18, -16.39, -11.96, 1.42, 0.00, -5.43},
    {24.59, 8.03, 2.38, 18.20, -14.65, -7.58, -15.85, -13.57, 1.38, 0.00, -5.26},
    {23.77, 7.76, 2.30, 17.59, -14.26, -7.33, -15.32, -13.11, 1.27, 0.00, -5.08},
    {22.94, 7.49, 2.22, 16.98, -13.76, -7.08, -14.79, -12.66, 1.23, 0.00, -4.91},
    {22.36, 7.30, 2.16, 16.56, -13.42, -6.90, -14.42, -12.34, 1.20, 0.00, -4.78},
    {21.95, 7.17, 2.12, 16.25, -13.17, -6.77, -14.15, -12.11, 1.17, 0.00, -4.69},
    {0}
  };
  const double *distance = empty ? empty_keys : partial_keys;
  const double (*pose)[11] = empty ? empty_pose : partial_pose;
  const size_t last = (empty ? sizeof empty_keys : sizeof partial_keys) / sizeof(double) - 1;
  if (!(distance_mm > 0 && distance_mm < distance[last])) return false;
  size_t i = 0;
  while (distance_mm > distance[i+1]) ++i;
  const double span = distance[i+1]-distance[i], t = (distance_mm-distance[i])/span, u = 1-t;
  for (unsigned j = 0; j < 11; ++j) {
    const double a = i ? (pose[i+1][j]-pose[i-1][j])/(distance[i+1]-distance[i-1]) : 0;
    const double b = i+1 < last ? (pose[i+2][j]-pose[i][j])/(distance[i+2]-distance[i]) : 0;
    out[j] = (1+2*t)*u*u*pose[i][j] + t*u*u*span*a + t*t*(3-2*t)*pose[i+1][j] - t*t*u*span*b;
  }
  return true;
}

#include "grip_pad_contact.h"

static void clear_returning_fingertips(TfpGraftLocal *target, const TfpGraftMatrix *mount, double weight) {
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const double gap = grip_gap(local.values+12, tfp_vertical_grip_wrist.values+12);
  if (!(gap > .012 && gap < .2)) return;
  for (unsigned digit = 0; digit < TFP_GF_THUMB; ++digit) {
    TfpGraftMatrix chain[3];
    for (unsigned i = 0; i < 3; ++i)
      chain[i] = tfp_graft_local_matrix(&target[d.grip.fingers.joint[digit][i]]);
    const double angle = weight * tfp_pad_open_angle(digit, chain, &local);
    if (angle == 0) continue;
    const double radians = angle * TFP_OG_PI/180, cosine = cos(radians), sine = sin(radians);
    for (unsigned i = 0; i < 3; ++i) {
      tfp_pad_open_joint(&chain[i], cosine, sine);
      TfpGraftLocal *joint = &target[d.grip.fingers.joint[digit][i]];
      for (unsigned row = 0; row < 3; ++row)
        memcpy(joint->basis+3*row, chain[i].values+4*row, 3*sizeof(float));
    }
  }
}

static double grip_return_pose_weight(void) {
  const uint64_t last_reload_draw = d.grip.aim_reload.grip_return_at;
  const bool diligence = d.grip.aim_reload.diligence_hip_return;
  if ((!diligence && !liberator_empty_grip_return()) || d.now <= last_reload_draw) return 1;
  const uint64_t elapsed = d.now - last_reload_draw;
  /* The hip reload flag can clear while the support arm is still on its
   * way back. Keep the fitted approach through that part of the motion,
   * then ease it out if the wrist has not settled yet. */
  const uint64_t fade = diligence ? DILIGENCE_HIP_CLEARANCE_FADE_MS : LIBERATOR_EMPTY_RETURN_FADE_MS;
  const uint64_t end = diligence ? DILIGENCE_HIP_CLEARANCE_END_MS : LIBERATOR_EMPTY_RETURN_END_MS;
  if (elapsed <= fade) return 1;
  if (elapsed >= end) return 0;
  const double t = (double)(end - elapsed) / (end - fade);
  return t*t*(3-2*t);
}

static void turn_grip_joint(TfpGraftLocal *joint, const TfpGraftMatrix *local, unsigned axis, double degrees) {
  const TfpOgFrame original = tfp_og_frame(local);
  TfpOgFrame turned = original;
  tfp_og_turn_rows(turned.r, original.r[axis], degrees*TFP_OG_PI/180);
  for (unsigned row = 0; row < 3; ++row)
    for (unsigned j = 0; j < 3; ++j) joint->basis[3*row+j] = (float)turned.r[row][j];
}

static void offset_grip_pose(TfpGraftLocal *target, const TfpGraftMatrix *mount,
                             TfpGraftMatrix local, unsigned digits, const double offsets[11]) {
  const TfpOgFrame basis = tfp_og_frame(&local);
  TfpOgFrame turned = basis;
  for (unsigned axis = 0; axis < 3; ++axis)
    tfp_og_turn_rows(turned.r, basis.r[axis], offsets[3+axis]*TFP_OG_PI/180);
  for (unsigned i = 0; i < 3; ++i) {
    local.values[12+i] += (float)(offsets[i]*.001);
    for (unsigned j = 0; j < 3; ++j) local.values[4*i+j] = (float)turned.r[i][j];
  }
  plant_arm_to_wrist(0, &local, mount, target, -1, true, 0, NULL);
  for (unsigned f = 0; f < digits; ++f) {
    for (unsigned k = 0; k < 3; ++k) {
      TfpGraftLocal *digit = &target[d.grip.fingers.joint[f][k]];
      const TfpGraftMatrix joint = tfp_graft_local_matrix(digit);
      turn_grip_joint(digit, &joint, f == TFP_GF_THUMB ? 2 : 1, offsets[6+f]);
    }
  }
}

static void apply_grip_return_pose(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  const double weight = grip_return_pose_weight();
  if (weight == 0) return;
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const double distance = grip_gap(local.values+12, tfp_vertical_grip_wrist.values+12);
  const bool empty = d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY || liberator_empty_grip_return();
  const unsigned digits = d.grip.thumb_straight ? TFP_GF_THUMB : TFP_GF_FINGERS;
  /* During chambering the native finger animation keeps changing after the
   * wrist seats. Blend into the fitted grasp as the support hand arrives. */
  if (empty && distance < .012) {
    const double t = fmin(1, (.012 - distance) / .010);
    tfp_fitted_grip_fingers(&d.grip.fingers, target, weight*t*t*(3-2*t), digits);
  }
  if (distance <= .002) {
    if (!empty && !d.grip.thumb_straight) d.grip.aim_reload.grip_return_at = 0;
    return;
  }
  double offsets[11];
  if (!grip_return_shape(distance*1000, empty, offsets)) return;
  for (unsigned i = 0; i < 11; ++i) offsets[i] *= weight;
  offset_grip_pose(target, mount, local, digits, offsets);
  clear_returning_fingertips(target, mount, weight);
}

static void remember_straight_thumb(const TfpGraftLocal *target, const TfpGraftMatrix *wrist,
                                    const TfpGraftMatrix *grip) {
  const TfpGraftMatrix in_grip = tfp_graft_relative(wrist, grip);
  if (!tfp_graft_rigid(&in_grip)) return;
  TfpGraftMatrix joints[3];
  for (unsigned i = 0; i < 3; ++i) {
    joints[i] = tfp_graft_local_matrix(&target[d.grip.fingers.joint[TFP_GF_THUMB][i]]);
    if (!tfp_graft_rigid(&joints[i])) return;
  }
  memcpy(d.grip.aim_reload.straight_thumb, joints, sizeof joints);
  memcpy(d.grip.aim_reload.straight_wrist, in_grip.values + 12, sizeof d.grip.aim_reload.straight_wrist);
  d.grip.aim_reload.has_straight_thumb = true;
}

static void return_straight_thumb(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const double gap = grip_gap(local.values + 12, d.grip.aim_reload.straight_wrist);
  if (!(gap < .115)) return;
  /* Start once the thumb is approaching the grip again. The usual reach
   * takes over as the reload finishes and the thumb settles. */
  const double approach = fmin(1, (.115 - gap)/.035);
  const double release = fmax(0, fmin(1, (120.0 - (double)(d.now - d.grip.aim_reload.grip_return_at))/50.0));
  const float weight = (float)(approach*approach*(3-2*approach) * release*release*(3-2*release));
  for (unsigned i = 0; i < 3; ++i) {
    TfpGraftLocal *joint = &target[d.grip.fingers.joint[TFP_GF_THUMB][i]];
    TfpGraftMatrix goal = d.grip.aim_reload.straight_thumb[i];
    memcpy(goal.values + 12, joint->position, sizeof joint->position);
    tfp_graft_mix(joint, &goal, weight, joint);
  }
}

static double diligence_return_lift(double distance, uint64_t elapsed) {
  if (!(distance > .002 && distance < .180) || elapsed >= DILIGENCE_RETURN_END_MS) return 0;
  const double enter = fmin(1, (.180 - distance) / .108);
  const double land = fmin(1, (distance - .002) / .040);
  const double finish = fmin(1, (double)(DILIGENCE_RETURN_END_MS - elapsed) /
                              (DILIGENCE_RETURN_END_MS - DILIGENCE_RETURN_FADE_MS));
  return .041 * enter*enter*(3-2*enter) * land*land*(3-2*land) * finish*finish*(3-2*finish);
}

static void lift_diligence_return(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  const uint64_t last_reload_draw = d.grip.aim_reload.grip_return_at;
  if (!diligence_chambered_return() || !last_reload_draw || d.now < last_reload_draw) return;
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm);
  TfpGraftMatrix local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const double distance = grip_gap(local.values + 12, tfp_vertical_grip_wrist.values + 12);
  const double lift = diligence_return_lift(distance, d.now - last_reload_draw);
  if (lift == 0) return;
  /* The chambered Diligence returns through the side of the fitted grip.
   * Raise the approach in grip space after the wrist leaves the magazine. */
  local.values[13] += (float)lift;
  plant_arm_to_wrist(0, &local, mount, target, -1, true, 0, NULL);
}

static bool empty_grip_contact_dwelled(EmptyGripHold *hold, bool touching, uint64_t dwell_ms) {
  if (!touching || !hold->sampled_at || d.now - hold->sampled_at > 50)
    hold->contact_at = 0;
  hold->sampled_at = touching ? d.now : 0;
  if (touching && !hold->contact_at) hold->contact_at = d.now;
  return touching && hold->contact_at && d.now - hold->contact_at >= dwell_ms;
}

static void keep_empty_grip_hold(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  EmptyGripHold *hold = &d.grip.aim_reload.empty_hold;
  if (!hold->chambered && !hold->seated) return;
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[joints[0]]), tfp_graft_local_matrix(&target[joints[1]]),
                                tfp_graft_local_matrix(&target[joints[2]])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const bool learned_grasp = d.vis.adjudicator_vertical_grip;
  const bool preserve_seated_draw = learned_grasp && d.grip.fingers.fitted_grasp;
  const float *reference = tfp_vertical_grip_wrist.values + 12;
  if (learned_grasp) {
    if (!hold->seated) {
      /* Each fitting has its own grasp. Compare to the settled shoulder-aim
       * pose learned on this weapon and attachment. */
      if (!d.grip.aim_reload.has_hold) return;
      const TfpGraftMatrix learned = reach_wrist(d.grip.aim_reload.hold);
      if (!tfp_graft_rigid(&learned)) return;
      memcpy(hold->wrist, learned.values + 12, sizeof hold->wrist);
    }
    reference = hold->wrist;
  }
  const float gap = grip_gap(local.values + 12, reference);
  const bool touching = gap <= (learned_grasp ? .004f : .002f);
  if (!hold->seated) {
    if (!empty_grip_contact_dwelled(hold, hold->chambered && touching, 16)) return;
    memcpy(hold->arm, arm, sizeof hold->arm);
    hold->arm[0] = tfp_graft_relative(&arm[0], mount);
    if (preserve_seated_draw) memcpy(hold->wrist, local.values + 12, sizeof hold->wrist);
    for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
      for (unsigned bone = 0; bone < 3; ++bone)
        hold->fingers[digit][bone] = tfp_graft_local_matrix(&target[d.grip.fingers.joint[digit][bone]]);
    hold->seated = true;
    hold->contact_at = hold->sampled_at = 0;
    return;
  }

  /* The closed bolt leaves the support hand back on the grip. Bridge the
   * end of the reload until ordinary carry is seated in the same frame. */
  if (preserve_seated_draw && !hold->blend_at) {
    /* The standard Adjudicator can finish this reload already on the grip.
     * Let that pose through and bridge only a departure during the handoff. */
    const bool still_on_grip = gap <= .002f;
    if (!hold->reloading && d.now - hold->reload_at >= 260) {
      if (still_on_grip) {
        *hold = (EmptyGripHold){0};
        return;
      }
      hold->blend_at = d.now;
    } else if (still_on_grip) return;
  } else if (!hold->reloading && !hold->blend_at &&
             (empty_grip_contact_dwelled(hold, touching, 35) || d.now - hold->reload_at >= 260)) {
    hold->blend_at = d.now;
  }
  const uint64_t elapsed = hold->blend_at ? d.now - hold->blend_at : 0;
  if (elapsed >= 120) {
    *hold = (EmptyGripHold){0};
    return;
  }
  const float t = (float)elapsed / 120;
  const float keep = 1 - t*t*(3-2*t);
  const TfpGraftMatrix shoulder = tfp_graft_product(&hold->arm[0], mount);
  tfp_graft_mix(&target[joints[0]], &shoulder, keep, &target[joints[0]]);
  for (unsigned joint = 1; joint < 3; ++joint)
    tfp_graft_mix(&target[joints[joint]], &hold->arm[joint], keep, &target[joints[joint]]);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      TfpGraftLocal *target_bone = &target[d.grip.fingers.joint[digit][bone]];
      tfp_graft_mix(target_bone, &hold->fingers[digit][bone], keep, target_bone);
    }
}

static bool grip_return_active(void) {
  const EmptyGripHold *hold = &d.grip.aim_reload.empty_hold;
  return d.grip.aim_reload.grip_return_at || hold->magazine_unchambered || hold->chambered || hold->seated;
}

/* On an empty reload, the thumb brushes the fitting between the newly
 * seated magazine and the bolt. Ease the thumb out of the way while the
 * wrist passes through this part of grip space, measured in mm. */
static double diligence_bolt_thumb_angle(const float *wrist) {
  const double x = 1000*wrist[0], y = 1000*wrist[1], z = 1000*wrist[2];
  const double edge = fmin(95 - fabs(y - 91), 85 - fabs(z + 100));
  if (!(x > -100 && x < 104 && edge > 0)) return 0;
  const double travel = x < 22 ? (x + 100)/122 : (104 - x)/82;
  const double side = fmin(1, edge/45);
  return 21*travel*travel*(3 - 2*travel)*side*side*(3 - 2*side);
}

static void clear_diligence_thumb_on_bolt_reach(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  if (!d.grip.aim_reload.empty_hold.magazine_unchambered) return;
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const double angle = diligence_bolt_thumb_angle(local.values + 12);
  if (angle == 0) return;
  TfpGraftLocal *thumb = &target[d.grip.fingers.joint[TFP_GF_THUMB][0]];
  const TfpGraftMatrix thumb_local = tfp_graft_local_matrix(thumb);
  if (tfp_graft_rigid(&thumb_local)) turn_grip_joint(thumb, &thumb_local, 1, angle);
}

/* The empty Diligence approaches the fitting from above and behind. Clear
 * the thumb first, then turn the palm around the grip into the seated hold.
 * Keys and translations are in grip-space mm. The rotation vector is in
 * grip-space degrees and the last column turns the thumb about its own Y. */
static bool diligence_empty_approach(double distance_mm, double offset[7]) {
  static const double keys[] = {2, 19, 38, 66, 102, 143, 182, 220};
  static const double pose[][7] = {
    {0},
    {  0,      14.700,  16.800, 8.990, -8.990, 0,     -13.640},
    { -6.888,  18.900,  13.020, 4.060, -8.178, 1.450,  -9.680},
    {-15.120,  20.076,   7.140, 1.682, -6.380, 2.610,  -9.680},
    {-21.084,  23.940,  -6.636, 3.480,  0.870, 0,     -11.440},
    {-13.020,  13.020, -13.020, 4.060,  8.990, 0,      -4.752},
    { -5.460,   5.460,  -5.460, 1.160,  3.770, 0,      -2.200},
    {0}
  };
  if (!(distance_mm > keys[0] && distance_mm < keys[sizeof keys/sizeof *keys - 1])) return false;
  size_t i = 0;
  while (distance_mm > keys[i + 1]) ++i;
  const double t = (distance_mm - keys[i]) / (keys[i + 1] - keys[i]);
  const double share = t*t*(3-2*t);
  for (unsigned j = 0; j < 7; ++j) offset[j] = pose[i][j] + share*(pose[i + 1][j] - pose[i][j]);
  return true;
}

static void guide_diligence_empty_approach(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  if (!d.grip.aim_reload.empty_hold.chambered || d.grip.aim_reload.empty_hold.seated) return;
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm);
  TfpGraftMatrix local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  double offset[7];
  if (!diligence_empty_approach(1000*grip_gap(local.values + 12, tfp_vertical_grip_wrist.values + 12), offset)) return;
  TfpGraftLocal *thumb = &target[d.grip.fingers.joint[TFP_GF_THUMB][0]];
  const TfpGraftMatrix thumb_local = tfp_graft_local_matrix(thumb);
  if (!tfp_graft_rigid(&thumb_local)) return;

  TfpOgFrame hand = tfp_og_frame(&local);
  const double angle = tfp_og_len(offset + 3);
  if (angle > 1e-8) {
    const double axis[] = {offset[3]/angle, offset[4]/angle, offset[5]/angle};
    tfp_og_turn_rows(hand.r, axis, angle*TFP_OG_PI/180);
  }
  for (unsigned row = 0; row < 3; ++row) {
    local.values[12+row] += (float)(offset[row]*.001);
    for (unsigned axis = 0; axis < 3; ++axis) local.values[4*row+axis] = (float)hand.r[row][axis];
  }
  plant_arm_to_wrist(0, &local, mount, target, -1, true, 0, NULL);

  turn_grip_joint(thumb, &thumb_local, 1, offset[6]);
}

static double diligence_regrip_ease(double t) {
  t = fmax(0, fmin(1, t));
  return t * t * (3 - 2 * t);
}

typedef struct {
  double at;
  double offset[11]; /* grip-space translation in mm, wrist and digit rotations in degrees */
} DiligenceGripPoseKey;

static bool diligence_grip_offset(const DiligenceGripPoseKey *path, size_t count, double at,
                                  double weight, double offset[11]) {
  if (!(at > path[0].at && at < path[count - 1].at)) return false;
  size_t i = 0;
  while (at > path[i + 1].at) ++i;
  const double t = diligence_regrip_ease((at - path[i].at)/(path[i + 1].at - path[i].at));
  for (unsigned j = 0; j < 11; ++j)
    offset[j] = weight*((1 - t)*path[i].offset[j] + t*path[i + 1].offset[j]);
  return true;
}

static bool diligence_departure_active(void) {
  return d.vis.diligence_vertical && d.grip.fingers.fitted_grasp && !d.grip.thumb_straight &&
      d.grip.aim_reload.empty_hold.reloading && !d.hold && !d.fire &&
      d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY && !d.grip.aim_reload.grip_return_at;
}

static bool diligence_departure_pacing(void) {
  const ReloadPaceTiming *history = &d.grip.reload_arm_pace.timing.departure.history;
  return d.vis.diligence_vertical && d.grip.fingers.fitted_grasp && !d.grip.thumb_straight &&
      history->start && !history->finished && d.grip.aim_reload.empty_hold.reloading;
}

/* The fitted fingers open as the hand leaves for an empty magazine.
 * The steady carry blend starts from a different wrist path. Sample
 * each departure by where the wrist is relative to the grip. */
static void clear_diligence_departure(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  static const DiligenceGripPoseKey native[] = {
    {10, {0}},
    {17, {1.5, -.65, 4.15, -5.5, -7.25, 2, -.15, .25, .1, .25, 19}},
    {25, {1.02, -.22, 4.54, -8.93, -9.51, 6.82, -.26, .03, -.15, .08, 11.63}},
    {33, {.95, .25, 2.82, -5.06, -6.35, 4.25, -.37, .29, -.09, .49, 7.54}},
    {41, {.75, .25, 1.8, -3, -4.75, 2.5, -.5, .4, -.25, .5, 5.5}},
    {50, {.25, 0, 1.4, -2.5, -3.85, 1.35, -.5, .5, 0, .5, 4.65}},
    {61, {-.7, .25, 1.25, -2.75, -3.4, .6, 0, .25, .25, 0, 5.25}},
    {70, {0}},
  };
  static const DiligenceGripPoseKey steady[] = {
    {19.55, {0}},
    {20.68, {-.06, -.03, 2.26, -2.84, -11.42, -2.85, .37, -.38, -.14, -.13, 20.06}},
    {22, {-.60, -.08, 2.74, -5.60, -10.27, -1.84, .62, -.39, -.10, -.18, 18.02}},
    {27, {-.25, .38, 3.43, -5.38, -9.34, .33, .43, -.08, .10, -.07, 16.59}},
    {35, {.31, .84, 3.41, -3.02, -7.49, 1.23, .23, -.36, -.11, -.09, 13.90}},
    {44, {.70, .51, 4.21, -1.56, -7.77, 2.14, -.13, -.80, -.63, .15, 9.78}},
    {54, {.52, .67, 6.50, -.80, -8.87, 3.06, .15, -1.53, -1.14, -.23, 5.17}},
    {65, {-3.21, .54, 5.44, -.92, -6.96, 1.47, .11, -.46, -.34, -.24, 2.46}},
    {78, {0}},
  };
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  if (!tfp_graft_rigid(&local)) return;
  const double x = 1000*local.values[12], y = 1000*local.values[13], z = 1000*local.values[14];
  double edge = fmin(fmin((x + 100)/20, (82 - x)/17), (111 - y)/20);
  if (d.on) edge = fmin(edge, fmin((z + 2)/8, (28 - z)/10));
  if (!(edge > 0)) return;
  const DiligenceGripPoseKey *path = d.on ? steady : native;
  const size_t count = d.on ? sizeof steady/sizeof *steady : sizeof native/sizeof *native;
  const double at = d.on ? y + .5*fmax(0, x - 1000*tfp_vertical_grip_wrist.values[12]) : z;
  double offset[11];
  if (!diligence_grip_offset(path, count, at, diligence_regrip_ease(edge), offset)) return;
  if (d.on) {
    /* Keep room for the open glove as it sweeps away past the side of
     * the fitting. The steady carry blend can bring that pass closer. */
    const double sweep = diligence_regrip_ease(1 - fabs(x + 62) / 48);
    const double clearance = 18 - z - offset[2];
    offset[2] += sweep * fmin(8, fmax(0, clearance));
  }
  offset_grip_pose(target, mount, local, TFP_GF_FINGERS, offset);
}

/* The released hand passes the vertical grip again after the bolt closes.
 * The wrist X coordinate follows that pass. Y and Z confine the correction
 * to the measured path between the bolt and the grip. */
static bool diligence_bolt_clearance(const float *wrist, double offset[11]) {
  static const DiligenceGripPoseKey path[] = {
    {-109, {0}},
    { -94, {-.75, 6, 1.5, .75, -12, 6, 0, -1.5, -2.25, -9, .75}},
    { -80, {-1.64, 11.35, 4.03, .01, -22.68, 4.13, -.48, -4.13, -5.04, -14.69, 1.40}},
    { -68, {-1.77, 13.95, 7.69, -2.26, -25.75, 1.79, -1.08, -7.56, -8.12, -8.81, 1.85}},
    { -53, {-3.25, 19, 11.5, 1.5, -24, -1, -1, -11.5, -13, -5.25, .75}},
    { -42, {-3.25, 19, 18.25, 5.25, -24.75, -3, -2.5, -17.25, -10, -3, 0}},
    { -29, {-3.25, 12.5, 12, 5.75, -19.25, -2.25, -1, -11.25, -6.75, -1.5, 0}},
    { -14, {-4.5, 10, 10, 5, -15, -3, -.25, -7.25, -3.75, -.75, 0}},
    {   1, {-2.25, 4.5, 4.5, 2.25, -8.25, -1.5, 0, -3.75, -2.25, 0, 0}},
    {  13, {-.75, 2.25, .75, .75, -3.75, 0, 0, -2.25, -.75, 0, 0}},
    {  24, {0, .75, -2.25, 0, 0, 2, 0, -.75, 0, 0, 0}},
    {  37, {0}}
  };
  const double x = 1000*wrist[0], y = 1000*wrist[1], z = 1000*wrist[2];
  const double edge = fmin(fmin((y + 36)/11, (160 - y)/15), fmin((z + 125)/15, (-12 - z)/13));
  return edge > 0 && diligence_grip_offset(path, sizeof path/sizeof *path, x, diligence_regrip_ease(edge), offset);
}

static void clear_diligence_bolt_pass(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  const EmptyGripHold *hold = &d.grip.aim_reload.empty_hold;
  if (!hold->chambered || hold->seated || d.grip.thumb_straight) return;
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, mount);
  double offset[11];
  if (!tfp_graft_rigid(&local) || !diligence_bolt_clearance(local.values + 12, offset)) return;
  offset_grip_pose(target, mount, local, TFP_GF_FINGERS, offset);
}

static const unsigned reload_arm_joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};

static void read_reload_arm_sample(ReloadArmSample *sample, const TfpGraftLocal *target,
                                         const TfpGraftMatrix *mount) {
  sample->at = d.now;
  for (unsigned joint = 0; joint < 3; ++joint)
    sample->arm[joint] = tfp_graft_local_matrix(&target[reload_arm_joints[joint]]);
  sample->arm[0] = tfp_graft_relative(&sample->arm[0], mount);
  sample->wrist = reach_wrist(sample->arm);
}

static const ReloadArmSample *reload_arm_sample(const ReloadPaceTiming *history, unsigned index) {
  const unsigned first = history->next + RELOAD_ARM_SAMPLES - history->count;
  return &d.grip.reload_arm_pace.samples[(first + index) % RELOAD_ARM_SAMPLES];
}

static void record_reload_arm_sample(ReloadPaceTiming *history, ReloadArmSample *live,
                                           const TfpGraftLocal *target) {
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      live->fingers[digit][bone] = tfp_graft_local_matrix(&target[d.grip.fingers.joint[digit][bone]]);
  const ReloadArmSample *latest = history->count ? reload_arm_sample(history, history->count - 1) : NULL;
  if (latest && d.now - latest->at < 3) return;
  d.grip.reload_arm_pace.samples[history->next] = *live;
  history->next = (history->next + 1) % RELOAD_ARM_SAMPLES;
  if (history->count < RELOAD_ARM_SAMPLES) ++history->count;
}

static void blend_reload_arm_sample(const ReloadArmSample *from, const ReloadArmSample *to,
                                          float share, ReloadArmSample *result) {
  if (!aimed_reload_pose(from->arm, to->arm, share, result->arm))
    memcpy(result->arm, from->arm, sizeof result->arm);
  result->at = from->at;
  result->wrist = reach_wrist(result->arm);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      if (!mix(&from->fingers[digit][bone], &to->fingers[digit][bone], share, &result->fingers[digit][bone]))
        result->fingers[digit][bone] = from->fingers[digit][bone];
}

static void sample_reload_arm_at(const ReloadPaceTiming *history, const ReloadArmSample *live,
                                      double playback, ReloadArmSample *shown) {
  const ReloadArmSample *from = reload_arm_sample(history, 0);
  const ReloadArmSample *to = live;
  for (unsigned i = 1; i < history->count; ++i) {
    const ReloadArmSample *sample = reload_arm_sample(history, i);
    if (sample->at >= playback) {
      to = sample;
      break;
    }
    from = sample;
  }
  const float share = to->at > from->at ? (float)fmax(0, (playback - from->at) / (to->at - from->at)) : 0;
  blend_reload_arm_sample(from, to, share, shown);
}

static void draw_reload_arm_sample(TfpGraftLocal *target, const TfpGraftMatrix *mount,
                                         const ReloadArmSample *shown) {
  const TfpGraftMatrix shoulder = tfp_graft_product(&shown->arm[0], mount);
  tfp_graft_set_local(&target[reload_arm_joints[0]], &shoulder);
  for (unsigned joint = 1; joint < 3; ++joint)
    tfp_graft_set_local(&target[reload_arm_joints[joint]], &shown->arm[joint]);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      tfp_graft_set_local(&target[d.grip.fingers.joint[digit][bone]], &shown->fingers[digit][bone]);
}

enum { LIBERATOR_GRIP_RELEASE_FADE_MS = 180, LIBERATOR_GRIP_RELEASE_END_MS = 215 };

static bool liberator_magazine_reaching(void) {
  const uint64_t at = d.grip.reload_arm_pace.timing.liberator.reach_at;
  const bool chambered = d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  const bool empty = d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY;
  const bool supported = d.grip.fingers.wrapped_liberator_grip ? empty || chambered : d.vis.penetrator_vertical && empty;
  return d.vis.on && d.grip.fingers.fitted_grasp && supported &&
      !d.grip.thumb_straight && !d.hold && !d.fire && !d.sprinting &&
      d.grip.reload_retention == TFP_RELOAD_GRIP_RELEASED &&
      (at ? d.now >= at && d.now - at < LIBERATOR_GRIP_RELEASE_END_MS : chambered || d.vis.penetrator_vertical || !d.grip.aim_reload.reload_aimed);
}

/* Lift the glove clear of the foregrip as it opens. When the native wrist
 * crosses toward the other side of the handle, it already supplies much of
 * that travel. Guide it around the handle without adding a second lurch in
 * the same direction. Rejoin the live pose before magazine contact. */
static bool liberator_magazine_reach_offset(const float *wrist, bool chambered, double offset[11]) {
  const double toward_magazine = -1000 * wrist[0];
  if (toward_magazine >= 314) return false;
  const float *held = tfp_vertical_grip_wrist.values + 12;
  const double from_grip = 1000 * grip_gap(wrist, held);
  const double peel = diligence_regrip_ease((from_grip - .8) / 5.3) *
      (1 - diligence_regrip_ease((from_grip - 24.6) / 112.6));
  const double sweep = diligence_regrip_ease((toward_magazine - 32.8) / 56.1) *
      (1 - diligence_regrip_ease((toward_magazine - 139.2) / 174.8));
  if (peel + sweep <= 0) return false;
  const double across = diligence_regrip_ease((1000 * (wrist[1] - held[1]) - 1.3) / 12.6);
  double lift = peel;
  double thumb_clearance = 0;
  double rising_clearance = 0;
  if (chambered) {
    /* In this release the fingers cross the handle before the palm does.
     * Uncurl them during that passage so the wrist can leave at the
     * native pace. Ease back into the native grasp before the magazine. */
    const double near_handle = 1 - diligence_regrip_ease((from_grip - 29.4) / 11.9);
    const double wrist_lift_mm = 1000 * (wrist[2] - held[2]);
    const double low_wrist = 1 - diligence_regrip_ease((wrist_lift_mm + 3) / 12);
    lift *= 1 - near_handle * (.89 - .56 * across - .08 * low_wrist);
    /* Leave room for the wrapped thumb as the wrist first leaves the handle. */
    thumb_clearance = peel * (1 - across) * (1 - diligence_regrip_ease((from_grip - 16) / 14)) *
        diligence_regrip_ease((wrist_lift_mm - 4.4) / 5);
    /* Some releases lift the wrist alongside the handle before sweeping back.
     * Keep the wrapped thumb clear until the hand has passed the grip. */
    const double lift_ahead_of_reach = wrist_lift_mm - .8 * toward_magazine;
    rising_clearance = (1 - across) * diligence_regrip_ease((lift_ahead_of_reach - 5) / 3.3) *
        (1 - diligence_regrip_ease((from_grip - 28.1) / 21.6));
    const double uncurl = diligence_regrip_ease((from_grip - .8) / 30.8) *
        (1 - diligence_regrip_ease((from_grip - 53.4) / 11.9)) * (1 + .60 * low_wrist);
    static const double outside[TFP_GF_THUMB] = {18.4, 18.4, 17, 21.5};
    static const double inside[TFP_GF_THUMB] = {13, 14, 14, 12};
    for (unsigned digit = 0; digit < TFP_GF_THUMB; ++digit)
      offset[6 + digit] = -uncurl * (outside[digit] + across * (inside[digit] - outside[digit]));
    /* The ring finger passes the handle as the wrist starts to lift. */
    offset[6 + TFP_GF_RING] -= 1.25 * diligence_regrip_ease((from_grip - 4) / 8) *
        (1 - diligence_regrip_ease((from_grip - 17) / 10));
  }
  offset[0] = (-5.2 + 2.1 * across) * lift - 44.9 * sweep - 1.3 * thumb_clearance - 3.8 * rising_clearance;
  offset[1] = (26.8 - 33.4 * across) * lift + 11.6 * sweep + .6 * thumb_clearance + 5.6 * rising_clearance;
  offset[2] = (38.3 - 20 * across) * lift - 26.2 * sweep - .9 * thumb_clearance - 8.5 * rising_clearance;
  offset[3] = (-2.5 + 4.3 * across) * lift;
  offset[4] = (-7 - 2.5 * across) * lift;
  offset[5] = (1.3 - 3.5 * across) * lift;
  if (chambered) {
    /* A shallow sideways peel can brush the lip with the wrapped thumb.
     * Lead a little toward the magazine only while the wrist is crossing. */
    double shown[3];
    for (unsigned axis = 0; axis < 3; ++axis)
      shown[axis] = 1000 * (wrist[axis] - held[axis]) + offset[axis];
    const double gap = tfp_og_len(shown);
    const double crossing = diligence_regrip_ease((gap - 5) / 6) *
        (1 - diligence_regrip_ease((gap - 16) / 10));
    const double sideways = diligence_regrip_ease((shown[1] - 4) / 4);
    const double shallow = 1 - diligence_regrip_ease((shown[2] - 2.5) / 5);
    offset[0] -= 3 * crossing * sideways * shallow;
  }
  return true;
}

/* The fitted Penetrator's empty reload sweeps the glove past the
 * handle on its way to the extended magazine. Open the grasp as the
 * wrist leaves and let the native pose take over before pickup. */
static bool penetrator_magazine_reach_offset(const float *wrist, bool aimed, double offset[11]) {
  const float *held = tfp_vertical_grip_wrist.values + 12;
  const double gap = 1000 * grip_gap(wrist, held);
  if (gap <= 1 || gap >= 153) return false;
  const double opening = diligence_regrip_ease((gap - 1) / 15.9) *
      (1 - diligence_regrip_ease((gap - 63) / 90));
  const double thumb = diligence_regrip_ease((gap - 1) / 20) *
      (1 - diligence_regrip_ease((gap - 21.6) / 45.4));
  const double across = diligence_regrip_ease((1000 * (wrist[1] - held[1]) - 1) / 21);
  const double toward_magazine = -1000 * wrist[0];
  const double sweep = diligence_regrip_ease((toward_magazine - 20) / 45) *
      (1 - diligence_regrip_ease((toward_magazine - 80) / 110)) *
      (1 - diligence_regrip_ease((gap - 125) / 28));
  /* A higher, sideways release already lifts the wrist past the grip.
   * Use that travel and open the wrapped thumb a little further. */
  const double rise = 1000 * (wrist[2] - held[2]);
  const double high_across = across * diligence_regrip_ease((rise - 9.1) / 11.7);
  const double thumb_pass = high_across * (1 - diligence_regrip_ease((gap - 63.6) / 24.2));
  offset[0] = -3.6 * thumb_pass;
  offset[1] = 7.5 * opening - 13.3 * thumb * across - .4 * thumb_pass;
  offset[2] = (28.1 * opening + 5.3 * sweep) * (1 - .75 * high_across);
  offset[6 + TFP_GF_RING] = -12.5 * opening;
  offset[6 + TFP_GF_MIDDLE] = -8.7 * opening;
  offset[6 + TFP_GF_INDEX] = opening * (1 + 2 * (1 - diligence_regrip_ease((gap - 20) / 17)));
  offset[6 + TFP_GF_THUMB] = -18.2 * thumb - 9.2 * thumb_pass;
  if (aimed) {
    /* Shoulder aim can send the fingers across the outer face of the
     * grip before the lift. Open the digits that cross this face. */
    const double open = diligence_regrip_ease((gap - 2.5) / 10) *
        (1 - diligence_regrip_ease((gap - 48.5) / 34));
    const double side = diligence_regrip_ease((1000 * (wrist[1] - held[1]) - 18.5) / 6);
    const double lifted = diligence_regrip_ease((rise - 17) / 12);
    const double inside = open * (1 - side);
    const double outside = open * side * (1 - lifted);
    /* Give the fingertips room as a shallow reach first leaves the grip. */
    const double peel = 8 * inside * (1 - diligence_regrip_ease((gap - 11) / 12));
    offset[6 + TFP_GF_PINKY] += 6 * outside - peel;
    offset[6 + TFP_GF_RING] -= 5 * outside + peel;
    offset[6 + TFP_GF_MIDDLE] -= 3 * inside + 10 * outside + peel;
    offset[6 + TFP_GF_INDEX] -= 8 * inside + 26 * outside + peel;
    offset[6 + TFP_GF_THUMB] -= open * (6.5 - 2 * side * lifted);
  }
  return true;
}

static void guide_liberator_magazine_reach(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  LiberatorMagazinePace *pace = &d.grip.reload_arm_pace.timing.liberator;
  if (!pace->reach_at) {
    pace->reach_at = d.now;
    pace->reach_began_aiming = d.grip.aim_reload.reload_aimed;
  }
  ReloadArmSample sample;
  read_reload_arm_sample(&sample, target, mount);
  if (!tfp_graft_rigid(&sample.wrist)) return;
  const bool chambered = d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED;
  const uint64_t age = d.now - pace->reach_at;
  if (age && !pace->reach_interval_ms) pace->reach_interval_ms = (unsigned)age;
  if (age <= 32) {
    float gap, turn;
    apart(&sample.wrist, &tfp_vertical_grip_wrist, &gap, &turn);
    /* Reload can start one draw before the wrist leaves. Use the seated
     * grasp for that draw, even if the native fingers have started to open. */
    if (gap <= .0025f && turn <= 2) {
      plant_arm_to_wrist(0, &tfp_vertical_grip_wrist, mount, target, -1, true, 0, NULL);
      tfp_fitted_grip_fingers(&d.grip.fingers, target, 1, TFP_GF_FINGERS);
      return;
    }
  }
  double offset[11] = {0};
  const bool penetrator = d.vis.penetrator_vertical;
  const float *wrist = sample.wrist.values + 12;
  const bool adjusted = penetrator ? penetrator_magazine_reach_offset(wrist, pace->reach_began_aiming, offset) :
                                    liberator_magazine_reach_offset(wrist, chambered, offset);
  if (!adjusted) return;
  if (age > LIBERATOR_GRIP_RELEASE_FADE_MS) {
    const double weight = 1 - diligence_regrip_ease((double)(age - LIBERATOR_GRIP_RELEASE_FADE_MS) /
        (LIBERATOR_GRIP_RELEASE_END_MS - LIBERATOR_GRIP_RELEASE_FADE_MS));
    for (unsigned i = 0; i < sizeof offset / sizeof offset[0]; ++i) offset[i] *= weight;
  }
  if (!penetrator && !d.on && !chambered) {
    /* Start the magazine reach earlier once the displayed wrist has
     * cleared the fitting. Fade out before the game takes the magazine. */
    const double travel = -1000 * sample.wrist.values[12] - offset[0];
    const double lead = diligence_regrip_ease((travel - 12) / 22) *
        (1 - diligence_regrip_ease((travel - 66) / 77));
    offset[0] -= 32 * lead;
    offset[1] += 3 * lead;
    offset[2] -= 18 * lead;
  }
  const unsigned fingers = penetrator ? TFP_GF_FINGERS : offset[6 + TFP_GF_PINKY] != 0 ? TFP_GF_THUMB : 0;
  offset_grip_pose(target, mount, sample.wrist, fingers, offset);
}

/* The fitted release adds travel before the hand takes the old magazine.
 * Limit the longest low-rate step once the hand is clear of the handle.
 * End before the old magazine's contact window. */
static void pace_liberator_tactical_reach(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  LiberatorMagazinePace *pace = &d.grip.reload_arm_pace.timing.liberator;
  if (d.grip.reload_start_ammo != RELOAD_AMMO_CHAMBERED || pace->reach_began_aiming ||
      d.grip.aim_reload.reload_aimed || d.now < pace->reach_at || d.now-pace->reach_at > 112) return;
  ReloadArmSample sample;
  read_reload_arm_sample(&sample, target, mount);
  if (!tfp_graft_rigid(&sample.wrist)) {
    pace->tactical_at = 0;
    return;
  }
  const uint64_t dt = d.now-pace->tactical_at;
  const float *seated = tfp_vertical_grip_wrist.values + 12;
  float *wrist = sample.wrist.values + 12;
  if (pace->tactical_at && dt >= 26 && dt <= 45 && wrist[0] > -.320f && grip_gap(wrist, seated) >= .110f) {
    const float step = grip_gap(wrist, pace->tactical_wrist);
    const float trim = fminf(.040f, step-.00425f*(float)dt);
    if (trim > 0) {
      for (unsigned i = 0; i < 3; ++i) wrist[i] += (pace->tactical_wrist[i]-wrist[i])*(trim/step);
      if (grip_gap(wrist, seated) >= .110f)
        plant_arm_to_wrist(0, &sample.wrist, mount, target, -1, true, 0, NULL);
      read_reload_arm_sample(&sample, target, mount);
    }
  }
  pace->tactical_at = d.now;
  memcpy(pace->tactical_wrist, wrist, sizeof pace->tactical_wrist);
}

static double penetrator_free_reach_weight(uint64_t age, unsigned interval) {
  if (interval < 24 || interval > 52 || age <= 38 || age >= 151) return 0;
  return diligence_regrip_ease(((double)age - 38) / 24) *
      (1 - diligence_regrip_ease(((double)age - 135) / 16));
}

static double penetrator_free_reach_clearance(float x) {
  const double depart = diligence_regrip_ease((-x - .015) / .012);
  const double approach = 1 - diligence_regrip_ease((-x - .270) / .060);
  return depart * approach;
}

/* During the free reach, let part of the grip correction fade sooner
 * when draws are far apart. Keep the opening and magazine contact on
 * their original poses, and leave the sideways clearance intact. */
static void lead_penetrator_magazine_reach(TfpGraftLocal *target, const TfpGraftMatrix *mount,
                                           const TfpGraftMatrix *grip) {
  const LiberatorMagazinePace *pace = &d.grip.reload_arm_pace.timing.liberator;
  if (!d.vis.has_entry_wrist || !pace->reach_at || d.now < pace->reach_at) return;
  const double timing = penetrator_free_reach_weight(d.now - pace->reach_at, pace->reach_interval_ms);
  if (timing <= 0) return;
  ReloadArmSample sample;
  read_reload_arm_sample(&sample, target, mount);
  if (!tfp_graft_rigid(&sample.wrist)) return;
  const double weight = timing * penetrator_free_reach_clearance(sample.wrist.values[12]);
  TfpGraftMatrix receiver;
  if (weight <= 0 || !world_of(d.vis.gun, 0, &receiver) || !tfp_graft_rigid(&receiver)) return;
  const TfpGraftMatrix receiver_to_grip = tfp_graft_relative(&receiver, grip);
  /* Allow a little more fore-aft lead when the wrist has already
   * travelled farther back. Keep the downward correction smaller. */
  const double back = -sample.wrist.values[12];
  const double fore_aft = .44 + .14 * diligence_regrip_ease((back - .068) / .014) *
      (1 - diligence_regrip_ease((back - .097) / .035));
  for (unsigned axis = 0; axis <= 2; axis += 2) {
    const double share = axis == 0 ? fore_aft : .28;
    const float *w = d.vis.entry_wrist;
    const float *m = receiver_to_grip.values;
    const double native = m[12+axis] + w[0]*m[axis] + w[1]*m[4+axis] + w[2]*m[8+axis];
    sample.wrist.values[12+axis] += (float)(share * weight * (native - sample.wrist.values[12+axis]));
  }
  plant_arm_to_wrist(0, &sample.wrist, mount, target, -1, true, 0, NULL);
}

/* Leave clearance for the two fingers that pass the front edge of the
 * grip. The adjustment ends before the wrist seats. */
static void clear_liberator_magazine_return(TfpGraftLocal *pose, double grip_x) {
  const double enter = diligence_regrip_ease((grip_x + .145) / .035);
  const double exit = diligence_regrip_ease((grip_x + .030) / .023);
  const double degrees = -9 * enter * (1 - exit);
  if (degrees == 0) return;
  for (unsigned digit = TFP_GF_MIDDLE; digit <= TFP_GF_INDEX; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      TfpGraftLocal *joint = &pose[d.grip.fingers.joint[digit][bone]];
      const TfpGraftMatrix local = tfp_graft_local_matrix(joint);
      turn_grip_joint(joint, &local, 1, degrees);
    }
}

/* Guide the wrist under the grip from the displayed approach. A late Aim
 * press can pull the stock wrist back through the handle. After an empty
 * reload seats its magazine, the support hand holds the grip while the
 * bolt cycles.
 * All points are in the fitting's frame. */
static void regrip_liberator(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  LiberatorRegrip *pace = &d.grip.reload_arm_pace.timing.liberator_regrip;
  ReloadPaceTiming *history = &pace->history;
  const bool bolt_cycle = !d.grip.aim_reload.chambered_return;
  if (d.hold || d.fire || d.sprinting) {
    if (history->start) history->finished = true;
    apply_grip_return_pose(target, mount);
    return;
  }
  if (!history->start || history->finished) {
    apply_grip_return_pose(target, mount);
    if (history->finished ||
        d.grip.reload_start_ammo != (bolt_cycle ? RELOAD_AMMO_EMPTY : RELOAD_AMMO_CHAMBERED)) return;
    ReloadArmSample start;
    read_reload_arm_sample(&start, target, mount);
    const float *wrist = start.wrist.values + 12;
    if (!tfp_graft_rigid(&start.wrist)) return;
    if (bolt_cycle) {
      const float min_x = d.vis.penetrator_vertical ? -.160f : -.183f;
      const float min_y = d.vis.penetrator_vertical ? .024f : .015f;
      const float max_y = d.vis.penetrator_vertical ? .051f : .062f;
      if (wrist[0] < min_x || wrist[0] > -.108f || wrist[1] < min_y || wrist[1] > max_y ||
          wrist[2] < -.018f || wrist[2] > .015f) return;
    } else {
      /* The Liberator can jump into the close approach after releasing
       * the newly seated magazine. Pick up the reach before that jump. */
      const bool from_magazine = d.grip.fingers.wrapped_liberator_grip &&
          wrist[0] > -.299f && wrist[0] < -.221f &&
          wrist[1] > .134f && wrist[1] < .182f &&
          wrist[2] > -.214f && wrist[2] < -.144f;
      const float center_x = d.vis.penetrator_vertical ? -.095f : -.0835f;
      const float center_y = d.vis.penetrator_vertical ? .071f : .055f;
      if (!from_magazine && (fabsf(wrist[0] - center_x) > .0125f || fabsf(wrist[1] - center_y) > .012f ||
          fabsf(wrist[2] + .055f) > .013f)) return;
      pace->returning_from_magazine = from_magazine;
    }
    record_reload_arm_sample(history, &start, target);
    history->start = d.now;
    return;
  }

  const uint64_t age = d.now - history->start;
  const bool from_magazine = pace->returning_from_magazine;
  const unsigned duration = from_magazine ? LIBERATOR_POST_MAGAZINE_MS :
      bolt_cycle || d.vis.penetrator_vertical ? LIBERATOR_BOLT_REGRIP_MS : LIBERATOR_REGRIP_MS;
  const TfpGraftMatrix *seat = &tfp_vertical_grip_wrist;
  if (age >= duration && (!bolt_cycle || !d.grip.aim_reload.empty_hold.reloading)) {
    ReloadArmSample live;
    read_reload_arm_sample(&live, target, mount);
    float gap, turn;
    apart(&live.wrist, seat, &gap, &turn);
    /* The wrapped Liberator grasp is already seated after chambering.
     * A few millimetres of remaining reach can move its palm into the
     * grip for one draw, so wait for the ordinary solve at the seat. */
    const bool seated_liberator = bolt_cycle && d.grip.fingers.wrapped_liberator_grip;
    const float handoff_gap = seated_liberator ? .00025f : .003f;
    const float handoff_turn = seated_liberator ? .3f : 3.f;
    if (gap < handoff_gap && turn < handoff_turn && d.grip.finger_weight >= .99f) {
      history->finished = true;
      return;
    }
  }

  const ReloadArmSample *start = reload_arm_sample(history, 0);
  const double t = fmin(1, (double)age / duration), u = 1 - t;
  TfpGraftMatrix wrist;
  const double turn_fraction = bolt_cycle ? .72 : .92;
  if (!mix(&start->wrist, seat, (float)diligence_regrip_ease(t / turn_fraction), &wrist)) return;
  const double from_offset[] = {.022, .060, .019}, to_offset[] = {-.004, .041, -.001};
  const double bolt_from[] = {.042, .042, .011}, bolt_to[] = {-.0095, .0443, .0085};
  const double liberator_bolt_to[] = {-.001, .046, .005};
  const double magazine_from[] = {.105, -.029, .166}, magazine_to[] = {.001, .092, .006};
  const double *departure = from_magazine ? magazine_from : bolt_cycle ? bolt_from : from_offset;
  const double *arrival = from_magazine ? magazine_to : to_offset;
  if (bolt_cycle) arrival = d.vis.penetrator_vertical ? bolt_to : liberator_bolt_to;
  for (unsigned i = 0; i < 3; ++i) {
    const double from = start->wrist.values[12+i], to = seat->values[12+i];
    wrist.values[12+i] = (float)(u*u*u*from + 3*t*u*u*(from+departure[i]) +
                                3*t*t*u*(to+arrival[i]) + t*t*t*to);
  }
  plant_arm_to_wrist(0, &wrist, mount, target, -1, true, 0, NULL);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      tfp_graft_set_local(&target[d.grip.fingers.joint[digit][bone]], &start->fingers[digit][bone]);
  const double close = from_magazine ? (t - .51) / .49 : bolt_cycle ? (t - .54) / .46 : t;
  tfp_fitted_grip_fingers(&d.grip.fingers, target, diligence_regrip_ease(close), TFP_GF_FINGERS);
  if (from_magazine) clear_liberator_magazine_return(target, wrist.values[12]);
}

/* Limit travel along the rendered path in grip space. Angular and linear
 * motion use the stricter of their budgets on each recorded segment. */
static double advance_reload_arm_sample(const ReloadPaceTiming *history, const ReloadArmSample *live,
                                       double cursor, double interval, double metres_per_s, double degrees_per_s) {
  const ReloadArmSample *from = reload_arm_sample(history, 0);
  cursor = fmax(cursor, from->at);
  for (unsigned i = 1; i <= history->count; ++i) {
    const ReloadArmSample *to = i == history->count ? live : reload_arm_sample(history, i);
    if (cursor < to->at) {
      float metres, degrees;
      apart(&from->wrist, &to->wrist, &metres, &degrees);
      const double segment = to->at - from->at;
      const double cost = fmax(metres * (1000.0 / metres_per_s), degrees * (1000.0 / degrees_per_s));
      const double remaining = cost * (to->at - cursor) / segment;
      if (interval < remaining) return cursor + segment * interval / cost;
      interval -= remaining;
      cursor = to->at;
    }
    from = to;
  }
  return cursor;
}

/* The empty Liberator can jump from its old-magazine hold straight into
 * the next reach. Only catch a fast departure from that hold. In particular,
 * leave the pickup, the magazine's own motion and the next grasp on time. */
static void pace_liberator_magazine_release(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  LiberatorMagazinePace *pace = &d.grip.reload_arm_pace.timing.liberator;
  ReloadPaceTiming *history = &pace->history;
  if (history->finished || d.grip.reload_start_ammo != RELOAD_AMMO_EMPTY) return;
  if (d.hold || d.fire || d.sprinting) {
    history->finished = history->start != 0;
    return;
  }
  if (!pace->approach_at) pace->approach_at = d.now;
  ReloadArmSample live;
  read_reload_arm_sample(&live, target, mount);
  if (!tfp_graft_rigid(&live.wrist)) return;

  if (!history->start) {
    if (d.now - pace->approach_at > 245) {
      history->finished = true;
      return;
    }
    if (history->count) {
      const ReloadArmSample *prior = reload_arm_sample(history, history->count - 1);
      const float *from = prior->wrist.values + 12, *to = live.wrist.values + 12;
      if (d.now - prior->at <= 55 && from[0] > -.43f && from[0] < -.29f &&
          from[1] > -.04f && from[1] < .18f && from[2] > -.29f && from[2] < -.18f &&
          to[1] - from[1] > .063f && grip_gap(to, from) > .10f) {
        history->start = d.now;
        pace->previous = prior->at;
        pace->cursor = (double)prior->at;
      }
    }
    if (!history->start) {
      record_reload_arm_sample(history, &live, target);
      return;
    }
  }

  const uint64_t age = d.now - history->start;
  if (age >= 190) {
    history->finished = true;
    return;
  }
  record_reload_arm_sample(history, &live, target);
  if (d.now > pace->previous) {
    const double catch_up = 1 + .45 * diligence_regrip_ease(((double)age - 85) / 60);
    const double delay = 80 * (1 - diligence_regrip_ease(((double)age - 80) / 110));
    const double next = advance_reload_arm_sample(history, &live, pace->cursor, (d.now - pace->previous)*catch_up, 3, 980);
    pace->cursor = fmax((double)d.now - delay, next);
    pace->previous = d.now;
  }
  if (pace->cursor >= d.now) {
    history->finished = true;
    return;
  }
  ReloadArmSample shown;
  sample_reload_arm_at(history, &live, pace->cursor, &shown);
  draw_reload_arm_sample(target, mount, &shown);
}

/* Preserve the initial peel. Pace the larger sweep only after the wrist
 * is clear of the hold, and return to live animation before the old
 * magazine starts moving. */
static void pace_diligence_departure(TfpGraftLocal *target, const TfpGraftMatrix *mount, bool leaving) {
  DiligenceDeparturePace *pace = &d.grip.reload_arm_pace.timing.departure;
  ReloadPaceTiming *history = &pace->history;
  if (history->finished || (!leaving && !history->start)) return;
  if (!d.grip.aim_reload.empty_hold.reloading || d.grip.aim_reload.empty_hold.chambered ||
      d.hold || d.fire || d.sprinting) {
    history->finished = true;
    return;
  }
  if (!pace->reload_at) {
    pace->reload_at = d.now;
    pace->began_aiming = d.grip.aim_reload.reload_aimed;
  }
  const uint64_t age = d.now - pace->reload_at;
  enum { LIVE_BY_MS = 269, DEPARTURE_START_LIMIT_MS = 104 };
  if (age >= LIVE_BY_MS) {
    history->finished = true;
    return;
  }
  ReloadArmSample live;
  read_reload_arm_sample(&live, target, mount);
  if (!tfp_graft_rigid(&live.wrist)) return;
  if (!history->start) {
    const float x = live.wrist.values[12], y = live.wrist.values[13], z = live.wrist.values[14];
    if (age >= DEPARTURE_START_LIMIT_MS) history->finished = true;
    if (history->finished || !(x > -.074f && x < .065f && y > .035f && y < .090f && z > .009f)) return;
    history->start = pace->previous = d.now;
    pace->cursor = (double)d.now;
  }
  record_reload_arm_sample(history, &live, target);
  const double lag_limit = fmin(65, (LIVE_BY_MS - age) * 1.25);
  const double next = advance_reload_arm_sample(history, &live, pace->cursor, (double)(d.now - pace->previous), 2.2, 650);
  pace->cursor = fmax((double)d.now - lag_limit, next);
  pace->previous = d.now;
  if (pace->cursor >= d.now) return;

  ReloadArmSample shown;
  sample_reload_arm_at(history, &live, pace->cursor, &shown);
  draw_reload_arm_sample(target, mount, &shown);
  if (d.on) {
    /* Between widely spaced draws the wrist can cut across the fitting.
     * Keep the paced wrist on the outer side during that crossing. */
    const double x = 1000*shown.wrist.values[12], y = 1000*shown.wrist.values[13], z = 1000*shown.wrist.values[14];
    const double edge = diligence_regrip_ease(fmin(fmin((x + 112)/26, (-x - 7)/26),
                                                   fmin((y - 31)/20, (104 - y)/20)));
    const double outer_z = 24 + fmin(0, x + 72)*.32;
    const double delay = (double)d.now - pace->cursor;
    const double clearance = edge * fmin(23, fmax(0, outer_z - z)) * diligence_regrip_ease(delay/8);
    if (clearance > 0) {
      shown.wrist.values[14] += (float)(clearance*.001);
      plant_arm_to_wrist(0, &shown.wrist, mount, target, -1, true, 0, NULL);
    }
  }
}

/* Shoulder aim changes the initial peel while the wrapped thumb is still
 * beside the foregrip. Clear the displayed pose before the hand reaches
 * either magazine. The path works from the paced wrist in both arm modes. */
static void clear_aimed_diligence_departure(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  const DiligenceDeparturePace *pace = &d.grip.reload_arm_pace.timing.departure;
  if (!pace->began_aiming || !pace->reload_at) return;
  const double weight = 1 - diligence_regrip_ease(((double)(d.now - pace->reload_at) - 145) / 70);
  if (weight <= 0) return;
  static const DiligenceGripPoseKey path[] = {
    {19.35, {0}},
    {23, {-1.95, -4.16, 5.98, -7.56, -15.66, -2.50, 0, 0, -2, 0, 3}},
    {32, {-0.96, -7, 4.98, -10.09, -19.5, -4.62, 0, 0, -1, 0, 14.52}},
    {47, {-0.51, -3.03, 2.51, -5.86, -11.16, -.61, 0, 0, -.5, 0, 10.17}},
    {62, {0, -1.5, 1.5, -3.5, -7, -.5, 0, 0, 0, 0, 8}},
    {80, {0, -.5, 1.5, -2.5, -5.5, 0, 0, 0, 0, 0, 7}},
    {99, {-.5, 0, 2.5, -2, -6, 0, 0, 0, 0, 0, 7}},
    {115, {-1, 0, 1, -1, -5, 0, 0, 0, 0, 0, 4}},
    {136, {0}},
  };
  ReloadArmSample shown;
  read_reload_arm_sample(&shown, target, mount);
  if (!tfp_graft_rigid(&shown.wrist)) return;
  const float *at = shown.wrist.values + 12, *rest = tfp_vertical_grip_wrist.values + 12;
  const double wrist_gap_mm = 1000 * grip_gap(at, rest);
  if (!d.on && wrist_gap_mm < 18 && d.now - pace->reload_at < 48) {
    /* The unplanted fingers can open one draw before the wrist moves.
     * Clear the wrapped thumb while it is still against the grip. */
    const double angle = -4 * diligence_regrip_ease((18 - wrist_gap_mm) / 12);
    for (unsigned i = 0; i < 3; ++i) {
      TfpGraftLocal *thumb = &target[d.grip.fingers.joint[TFP_GF_THUMB][i]];
      const TfpGraftMatrix local = tfp_graft_local_matrix(thumb);
      if (tfp_graft_rigid(&local)) turn_grip_joint(thumb, &local, 2, angle);
    }
  }
  const double across = 1000 * (at[1] + .5 * fmax(0, at[0] - rest[0]));
  const double away = 1000 * rest[1] - .05 + .55 * fmax(0, wrist_gap_mm - 1);
  double correction[11];
  if (diligence_grip_offset(path, sizeof path/sizeof *path, fmax(across, away), weight, correction))
    offset_grip_pose(target, mount, shown.wrist, TFP_GF_FINGERS, correction);
}

/* Ease the quick swing through the foregrip after the bolt has closed.
 * Replay the corrected arm and fingers together in grip space, then
 * catch the live pose while the hand pauses before its last reach. */
static void pace_diligence_bolt_pass(TfpGraftLocal *target, const TfpGraftMatrix *mount) {
  ReloadPaceTiming *history = &d.grip.reload_arm_pace.timing.bolt;
  const EmptyGripHold *hold = &d.grip.aim_reload.empty_hold;
  if (history->finished || !d.grip.fingers.fitted_grasp || d.grip.thumb_straight) return;
  if (!hold->chambered || hold->seated || d.hold || d.fire || d.sprinting) {
    history->finished = history->start != 0;
    return;
  }
  ReloadArmSample live;
  read_reload_arm_sample(&live, target, mount);
  if (!tfp_graft_rigid(&live.wrist)) return;
  const float x = live.wrist.values[12], y = live.wrist.values[13], z = live.wrist.values[14];
  if (!history->start) {
    /* Here the hand is off the closed bolt and clear of the receiver. */
    if (!(x > .057f && x < .081f && y > .012f && y < .061f && z > -.217f && z < -.188f)) return;
    history->start = d.now;
  }
  const uint64_t age = d.now - history->start;
  if (age >= 250 || (history->merge && d.now - history->merge >= 27)) {
    history->finished = true;
    return;
  }

  record_reload_arm_sample(history, &live, target);
  if (!age) return;
  const double playback = (double)d.now - 59*diligence_regrip_ease(age / 145.0);
  ReloadArmSample shown;
  sample_reload_arm_at(history, &live, playback, &shown);
  if (age >= 147 && !history->merge && x < -.037f && x > -.056f && y < .012f && z > -.025f &&
      grip_gap(shown.wrist.values + 12, live.wrist.values + 12) <= .024f) history->merge = d.now;
  if (history->merge && d.now > history->merge) {
    ReloadArmSample blended;
    blend_reload_arm_sample(&shown, &live, (float)diligence_regrip_ease((d.now - history->merge) / 27.0), &blended);
    shown = blended;
  }
  draw_reload_arm_sample(target, mount, &shown);
}

static void clear_vertical_grip_on_reload(TfpGraftLocal *target, const TfpGraftMatrix *rig_root) {
  const bool departure = diligence_departure_active();
  const bool reaching_magazine = liberator_magazine_reaching();
  TfpGraftMatrix grip;
  if ((!grip_return_active() && !departure && !diligence_departure_pacing() && !reaching_magazine) ||
      (!d.grip.fingers.fitted_grasp && !d.vis.adjudicator_vertical_grip) || !d.vis.on ||
      !tfp_graft_rigid(rig_root) || !world_of(d.vis.grip, d.vis.grip_node, &grip) || !tfp_graft_rigid(&grip)) return;
  const TfpGraftMatrix mount = tfp_graft_relative(&grip, rig_root);
  if (departure && !d.grip.aim_reload.reload_aimed && !d.grip.reload_arm_pace.timing.departure.began_aiming)
    clear_diligence_departure(target, &mount);
  if (d.grip.fingers.fitted_grasp) {
    if (d.grip.aim_reload.grip_return_at) {
      if (liberator_guided_grip_return()) regrip_liberator(target, &mount);
      else apply_grip_return_pose(target, &mount);
      if (d.grip.thumb_straight && d.grip.aim_reload.has_straight_thumb)
        return_straight_thumb(target, &mount);
      lift_diligence_return(target, &mount);
    }
  }
  if (d.vis.diligence_vertical) {
    if (departure || diligence_departure_pacing()) {
      pace_diligence_departure(target, &mount, departure);
      clear_aimed_diligence_departure(target, &mount);
    }
    clear_diligence_thumb_on_bolt_reach(target, &mount);
    guide_diligence_empty_approach(target, &mount);
    clear_diligence_bolt_pass(target, &mount);
    pace_diligence_bolt_pass(target, &mount);
  }
  if (reaching_magazine) {
    guide_liberator_magazine_reach(target, &mount);
    if (d.vis.penetrator_vertical) lead_penetrator_magazine_reach(target, &mount, &grip);
    else pace_liberator_tactical_reach(target, &mount);
  }
  if (d.grip.fingers.fitted_grasp && d.grip.fingers.wrapped_liberator_grip)
    pace_liberator_magazine_release(target, &mount);
  if (!d.vis.penetrator_vertical && !d.grip.fingers.wrapped_liberator_grip) keep_empty_grip_hold(target, &mount);
}

/* The measured entry to the fitted Diligence's clear return from the bolt.
 * The waypoint and digit rotations are in grip and digit-parent space. */
static const TfpGraftMatrix diligence_aim_waypoint = {.values = {
  0.77582741f, 0.45722869f, 0.43477520f, 0, -0.09038298f, 0.76252180f, -0.64061624f, 0, -0.62443411f, 0.45771280f, 0.63291121f, 0, -0.13359344f, -0.00576189f, -0.11172448f, 1}};
static const TfpGraftMatrix diligence_aim_digits[TFP_GF_FINGERS][3] = {
  {
    {.values = {
      0.65424551f, 0.09477585f, -0.75031381f, 0,
      -0.42411816f, 0.86740178f, -0.26024978f, 0,
      0.62616136f, 0.48849488f, 0.60769261f, 0,
      0.08452980f, 0.03477769f, -0.02533525f, 1,
    }},
    {.values = {
      0.99111547f, 0.03725165f, -0.12764400f, 0,
      -0.02907999f, 0.99743842f, 0.06529532f, 0,
      0.12975018f, -0.06100045f, 0.98966610f, 0,
      0.02899393f, 0.00001299f, 0.00002076f, 1,
    }},
    {.values = {
      0.80240355f, -0.00000094f, -0.59677509f, 0,
      0.00000001f, 0.99999632f, 0.00000159f, 0,
      0.59677387f, 0.00000130f, 0.80240533f, 0,
      0.02563532f, 0.00001027f, 0.00001466f, 1,
    }},
  },
  {
    {.values = {
      0.74817042f, 0.14655079f, -0.64711247f, 0,
      -0.32878233f, 0.92902397f, -0.16973392f, 0,
      0.57631123f, 0.33975412f, 0.74325431f, 0,
      0.09186178f, 0.01190396f, -0.02258319f, 1,
    }},
    {.values = {
      0.93226258f, 0.07528184f, -0.35384940f, 0,
      -0.07544952f, 0.99705681f, 0.01334350f, 0,
      0.35381414f, 0.01426158f, 0.93520434f, 0,
      0.03509135f, -0.00001547f, -0.00001830f, 1,
    }},
    {.values = {
      0.87674917f, -0.03106875f, -0.47993466f, 0,
      0.02227254f, 0.99945995f, -0.02400924f, 0,
      0.48042173f, 0.01036365f, 0.87697283f, 0,
      0.03234890f, -0.00090138f, 0.00184915f, 1,
    }},
  },
  {
    {.values = {
      0.72823752f, 0.16366576f, -0.66548804f, 0,
      -0.35336059f, 0.92169826f, -0.16000420f, 0,
      0.58719487f, 0.35168348f, 0.72905106f, 0,
      0.09522721f, -0.00882444f, -0.01616583f, 1,
    }},
    {.values = {
      0.80730696f, 0.02888437f, -0.58941664f, 0,
      0.00010895f, 0.99879045f, 0.04909706f, 0,
      0.59012382f, -0.03969758f, 0.80633244f, 0,
      0.04119329f, -0.00001269f, -0.00001763f, 1,
    }},
    {.values = {
      0.73835821f, 0.05761830f, -0.67193793f, 0,
      0.00144143f, 0.99620279f, 0.08701264f, 0,
      0.67440038f, -0.06521374f, 0.73547416f, 0,
      0.03693349f, -0.00001546f, -0.00001726f, 1,
    }},
  },
  {
    {.values = {
      0.91574033f, 0.17000260f, -0.36401918f, 0,
      -0.15681681f, 0.98543645f, 0.06571385f, 0,
      0.36989103f, -0.00308978f, 0.92906556f, 0,
      0.09520535f, -0.03267782f, -0.02076104f, 1,
    }},
    {.values = {
      0.78272004f, 0.00605618f, -0.62233663f, 0,
      0.01711916f, 0.99936224f, 0.03125593f, 0,
      0.62213119f, -0.03511539f, 0.78212012f, 0,
      0.03540467f, 0.00000942f, 0.00000476f, 1,
    }},
    {.values = {
      0.79221731f, -0.01864653f, -0.60994700f, 0,
      0.00353943f, 0.99965408f, -0.02595976f, 0,
      0.61022100f, 0.01840965f, 0.79201194f, 0,
      0.03174060f, 0.00002101f, 0.00001524f, 1,
    }},
  },
  {
    {.values = {
      0.35499193f, -0.69539528f, -0.62481951f, 0,
      0.46588396f, -0.44785249f, 0.76313208f, 0,
      -0.81050866f, -0.56200446f, 0.16498802f, 0,
      0.01160665f, -0.01828792f, -0.02013385f, 1,
    }},
    {.values = {
      0.93545444f, -0.08537102f, -0.34296883f, 0,
      0.07198244f, 0.99606505f, -0.05160446f, 0,
      0.34602961f, 0.02358564f, 0.93792517f, 0,
      0.04514897f, 0.00000027f, -0.00001869f, 1,
    }},
    {.values = {
      0.97771345f, -0.08874836f, 0.19024201f, 0,
      0.08380127f, 0.99590028f, 0.03390987f, 0,
      -0.19246958f, -0.01721186f, 0.98114954f, 0,
      0.03601978f, 0.00000041f, 0.00001757f, 1,
    }},
  },
};

enum { DILIGENCE_AIM_WAYPOINT_MS = 220 };

static void approach_diligence_aim_waypoint(TfpGraftLocal *target, const TfpGraftMatrix *mount,
                                           const TfpGraftMatrix *start, const TfpGraftMatrix fingers[TFP_GF_FINGERS][3],
                                           uint64_t age) {
  const double t = (double)age / DILIGENCE_AIM_WAYPOINT_MS, left = 1 - t;
  const float turn = (float)diligence_regrip_ease((t - .05) / .77);
  const double first_offset[] = {-.050, .045, -.020};
  const double last_offset[] = {.035, .055, -.006};
  TfpGraftMatrix wrist;
  if (!mix(start, &diligence_aim_waypoint, turn, &wrist)) return;
  for (unsigned axis = 0; axis < 3; ++axis) {
    const double s = start->values[12 + axis], e = diligence_aim_waypoint.values[12 + axis];
    wrist.values[12 + axis] = (float)(left*left*left*s + 3*left*left*t*(s+first_offset[axis]) +
                                      3*left*t*t*(e+last_offset[axis]) + t*t*t*e);
  }
  plant_arm_to_wrist(0, &wrist, mount, target, -1, true, 0, NULL);

  const double opening = -15 * TFP_OG_PI / 180 * diligence_regrip_ease(t / .23) *
      (1 - diligence_regrip_ease((t - .78) / .22));
  const double sine = sin(opening), cosine = cos(opening);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      TfpGraftMatrix finger;
      if (!mix(&fingers[digit][bone], &diligence_aim_digits[digit][bone], turn, &finger)) continue;
      if (digit != TFP_GF_THUMB) tfp_pad_open_joint(&finger, cosine, sine);
      tfp_graft_set_local(&target[d.grip.fingers.joint[digit][bone]], &finger);
    }
}

static void regrip_diligence(TfpGraftLocal *target, const TfpGraftMatrix *rig_root, DiligenceRegripDraw draw, bool aiming) {
  uint64_t *at = &d.grip.aim_reload.diligence_regrip.at;
  if (!draw.active || (!*at && !draw.returning && !draw.leaving_bolt && !draw.bolt_finished)) return;
  TfpGraftMatrix grip;
  if (!tfp_graft_rigid(rig_root) || !world_of(d.vis.grip, d.vis.grip_node, &grip) || !tfp_graft_rigid(&grip)) return;
  const TfpGraftMatrix mount = tfp_graft_relative(&grip, rig_root);
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm), local = tfp_graft_relative(&wrist, &mount);
  const float *seat = tfp_vertical_grip_wrist.values + 12;
  if (!tfp_graft_rigid(&local)) return;

  TfpGraftMatrix *const start = &d.grip.aim_reload.diligence_regrip.wrist;
  TfpGraftMatrix (*const fingers)[3] = d.grip.aim_reload.diligence_regrip.fingers;
  if (!*at && draw.bolt_finished) {
    /* Use the last drawn hand after it clears the bolt. The native wrist
     * can move inside the grip on the first draw after the reload flag. */
    d.grip.aim_reload.diligence_regrip.bolt_pose_at = 0;
    d.grip.aim_reload.diligence_regrip.from_bolt = true;
    d.grip.aim_reload.diligence_regrip.from_paced_aim = false;
    *at = d.now;
  } else if (!*at) {
    const float back = local.values[12] - seat[0], below = local.values[13] - seat[1], side = local.values[14] - seat[2];
    /* A hand leaving the bolt reaches the underside from farther back.
     * Start each approach once the native wrist clears the action. */
    ReloadPaceTiming *bolt = &d.grip.reload_arm_pace.timing.bolt;
    if (draw.leaving_bolt && d.grip.aim_reload.reload_aimed && bolt->start && !bolt->finished) {
      /* With Aim held, start the clear return from the displayed wrist as
       * soon as the hand leaves the bolt. This also handles a mid-swing aim. */
      bolt->finished = true;
      d.grip.aim_reload.diligence_regrip.bolt_pose_at = 0;
      d.grip.aim_reload.diligence_regrip.from_bolt = true;
      d.grip.aim_reload.diligence_regrip.from_paced_aim = true;
      *at = d.now;
    } else if (draw.leaving_bolt && !d.grip.aim_reload.reload_aimed) {
      if (back < -.155f || back > -.108f || below < -.040f || below > -.010f || side < -.145f || side > -.100f) return;
      d.grip.aim_reload.diligence_regrip.bolt_pose_at = d.now;
    } else if (!draw.returning || back < -.140f || back > -.067f || below < .045f || side < -.056f || side > .004f) {
      return;
    } else {
      d.grip.aim_reload.diligence_regrip.from_bolt = false;
      d.grip.aim_reload.diligence_regrip.from_paced_aim = false;
      *at = d.now;
    }
    *start = local;
    for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
      for (unsigned joint = 0; joint < 3; ++joint)
        fingers[digit][joint] = tfp_graft_local_matrix(&target[d.grip.fingers.joint[digit][joint]]);
    return;
  }

  if (d.grip.aim_reload.diligence_regrip.from_paced_aim) {
    const uint64_t age = d.now - *at;
    if (age < DILIGENCE_AIM_WAYPOINT_MS) {
      approach_diligence_aim_waypoint(target, &mount, start, fingers, age);
      return;
    }
    *start = diligence_aim_waypoint;
    memcpy(fingers, diligence_aim_digits, sizeof diligence_aim_digits);
    *at += DILIGENCE_AIM_WAYPOINT_MS;
    d.grip.aim_reload.diligence_regrip.from_paced_aim = false;
  }

  const bool from_bolt = d.grip.aim_reload.diligence_regrip.from_bolt;
  const double back = start->values[12] - seat[0], side = start->values[14] - seat[2];
  /* The closer bolt pose needs more room below the fitting to turn the
   * palm. Blend the guides using the sampled wrist in grip space. */
  const double close_bolt = from_bolt ? diligence_regrip_ease((back + .136) / .014) : 0;
  const double reach_ms = from_bolt ? 255 + 35*close_bolt : 292;
  const uint64_t handoff_end_ms = aiming ? 560 : 460;
  const uint64_t age = d.now - *at;
  if (age >= handoff_end_ms || (age >= reach_ms && draw.settled && grip_gap(local.values + 12, seat) < .002f)) {
    *at = 0;
    return;
  }
  const double t = fmin(1, age / reach_ms), left = 1 - t;
  const float turn = (float)diligence_regrip_ease(t / (from_bolt ? .82 - .02*close_bolt : .77));
  TfpGraftLocal posed = {0};
  tfp_graft_set_local(&posed, start);
  tfp_graft_mix(&posed, &tfp_vertical_grip_wrist, turn, &posed);
  TfpGraftMatrix aim = tfp_graft_local_matrix(&posed);
  /* Guide the palm under the fitting in its own frame. End by moving up
   * into the planted hold as the fingers close around it. */
  const double bolt_first[3] = {(1.20 - .165*close_bolt)*back, .036 + .117*close_bolt, .555*close_bolt*side};
  const double bolt_guide[3] = {.002 + .019*close_bolt, .012 + .086*close_bolt, .004 + .015*close_bolt};
  for (unsigned axis = 0; axis < 3; ++axis) {
    const double delta = start->values[12 + axis] - seat[axis];
    const double first = from_bolt ? bolt_first[axis] : (axis == 1 ? fmax(.046, delta) : .30 * delta);
    const double last = from_bolt ? bolt_guide[axis] : (axis == 1 ? .020 : 0);
    aim.values[12 + axis] = seat[axis] + (float)(left*left*left*delta + 3*t*left*left*first + 3*t*t*left*last);
  }
  plant_arm_to_wrist(0, &aim, &mount, target, -1, true, 0, NULL);

  const double open = (from_bolt ? -30 + 8*close_bolt : -15) *
      diligence_regrip_ease(t / (.29 + .02*close_bolt)) *
      (1 - diligence_regrip_ease((t - .65) / .35));
  const double angle = open * TFP_OG_PI / 180, sine = sin(angle), cosine = cos(angle);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit) {
    for (unsigned joint = 0; joint < 3; ++joint) {
      TfpGraftLocal *bone = &target[d.grip.fingers.joint[digit][joint]];
      tfp_graft_set_local(bone, &fingers[digit][joint]);
    }
  }
  tfp_fitted_grip_fingers(&d.grip.fingers, target, turn, TFP_GF_FINGERS);
  for (unsigned digit = 0; digit < TFP_GF_THUMB; ++digit)
    for (unsigned joint = 0; joint < 3; ++joint) {
      TfpGraftLocal *bone = &target[d.grip.fingers.joint[digit][joint]];
      TfpGraftMatrix opened = tfp_graft_local_matrix(bone);
      tfp_pad_open_joint(&opened, cosine, sine);
      tfp_graft_set_local(bone, &opened);
    }
}

static bool planted_reload_starts_seated(bool aiming) {
  if (aiming || !d.plant.has_support_grip || d.grip.reload_retention != TFP_RELOAD_GRIP_RELEASED) return false;
  const float share = d.plant.arm[0].share;
  if (d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED) return share == 1;
  if (d.grip.reload_start_ammo != RELOAD_AMMO_EMPTY || !(reload_carry_gap() <= .01f)) return false;
  if (share == 1) return true;
  /* The elbow can still be settling while the wrist is pinned. The
   * grip solver yields its hold on this draw, so check the fitting
   * against the planted pose's own binding. */
  return share == PLANT_SETTLING_SHARE && d.plant.support_following &&
      d.vis.on && d.vis.penetrator_vertical && d.grip.fingers.fitted_grasp && !d.grip.thumb_straight &&
      d.vis.grip && d.vis.grip == d.plant.fitted_grip &&
      d.vis.grip_ref == d.plant.fitted_ref && d.vis.grip_node == d.plant.fitted_node;
}

/* Capture the game's held pose. The two shoulder roots are kept in the
 * weapon socket's frame and everything below them keeps its own local pose.
 * Because the weapon still uses the game's socket, the hands follow recoil,
 * sway, and turns with the receiver. Native action poses can take each arm
 * back independently when its wrist moves off the captured hold. */
static void plant_pose(const Units *u, bool action, bool aiming, bool reloading, const TfpGraftLocal *base, TfpGraftLocal *target) {
  const unsigned socket_joint = TFP_GRAFT_JOINTS - 1;
  memcpy(target, base, TFP_GRAFT_JOINTS * sizeof *base);
  const bool new_binding = !same_units(u, &d.plant.units) || u->weapon != d.plant.units.weapon || u->weapon_ref != d.plant.units.weapon_ref;
  const bool new_stance = d.plant.stance && d.plant.stance != d.plant.planted_stance;
  if (new_binding || new_stance) {
    if (new_binding) d.plant.support_stance_share = 0;
    else if (d.plant.arm[0].share == 1 && d.plant.has_support_grip && d.plant.support_release == PLANT_SUPPORT_HELD)
      d.plant.support_stance_share = 1;
    d.plant.at = 0;
    d.plant.support_following = false;
    d.plant.support_free_at = 0;
    d.plant.support_release = PLANT_SUPPORT_HELD;
    d.plant.trigger_release = false;
    d.plant.trigger_reload_arm = 0;
    memset(d.plant.arm, 0, sizeof d.plant.arm);
    memset(&d.plant.melee, 0, sizeof d.plant.melee);
    d.plant.units = *u, d.plant.planted_stance = d.plant.stance;
  }
  const float elapsed = d.plant.at && d.now > d.plant.at ? (float)(d.now - d.plant.at) : 0;
  if (!d.plant.at) {
    d.plant.support_departure_ms = d.plant.trigger_departure_ms = d.plant.trigger_offset_ms = 0;
    d.plant.trigger_cover_arm = 0;
    d.plant.has_trigger_bend = false;
  }
  d.plant.at = d.now;
  if (!reloading || new_binding || new_stance || u->gun_away || !u->weapon) d.plant.trigger_contact_at = 0;
  if (u->gun_away || !u->weapon || !d.now) {
    for (unsigned side = 0; side < 2; ++side) d.plant.arm[side].share = 0, d.plant.arm[side].still_since = 0;
    d.plant.support_release = PLANT_SUPPORT_HELD;
    d.plant.support_departure_ms = 0;
    d.plant.support_following = false;
    d.plant.support_free_at = 0;
    d.plant.trigger_release = false;
    d.plant.trigger_departure_ms = 0;
    d.plant.trigger_offset_ms = 0;
    d.plant.trigger_reload_arm = 0;
    d.plant.trigger_cover_arm = 0;
    d.plant.has_trigger_bend = false;
    d.plant.support_stance_share = 0;
    return;
  }

  const TfpGraftMatrix socket = tfp_graft_local_matrix(&base[socket_joint]);
  if (!tfp_graft_rigid(&socket)) return;
  TfpGraftMatrix on_socket[TFP_GRAFT_JOINTS - 1];
  for (unsigned i = 0; i < socket_joint; ++i) {
    const TfpGraftMatrix local = tfp_graft_local_matrix(&base[i]);
    if (!tfp_graft_rigid(&local)) return;
    const unsigned parent = d.map.parent[i];
    on_socket[i] = parent == TFP_GRAFT_RIG_ROOT ? tfp_graft_relative(&local, &socket)
                                              : tfp_graft_product(&local, &on_socket[joint_of(parent)]);
  }

  static const unsigned wrists[2] = {RIG_HAND - 10, RIG_RIGHT_HAND - 10};
  const bool ready = !action && !reloading && d.plant.stance;
  const bool sprint_carry = d.sprinting && !action && !aiming && !reloading &&
                            d.plant.planted_stance == TFP_ARM_REST_STAND && elapsed > 0 && elapsed <= 80;
  /* If aim was released during a fitted reload return, finish that
   * reach before blending the support arm into the learned carry. */
  if (d.grip.aim_reload.started) d.plant.arm[0].share = 0;
  if (ready) {
    const bool fitted = d.vis.on && d.grip.on && !d.grip.one_handed;
    const uintptr_t grip = fitted ? d.vis.grip : 0;
    const uint32_t ref = fitted ? d.vis.grip_ref : 0, node = fitted ? d.vis.grip_node : 0;
    const bool straight = fitted && d.grip.thumb_straight;
    if (grip != d.plant.fitted_grip || ref != d.plant.fitted_ref || node != d.plant.fitted_node || straight != d.plant.straight_thumb) {
      memset(&d.plant.arm[0], 0, sizeof d.plant.arm[0]);
      d.plant.support_release = PLANT_SUPPORT_HELD;
      d.plant.support_departure_ms = 0;
      d.plant.has_support_grip = false;
      d.plant.support_following = false;
      d.plant.support_free_at = 0;
      d.plant.fitted_grip = grip, d.plant.fitted_ref = ref, d.plant.fitted_node = node, d.plant.straight_thumb = straight;
    }
  }
  const bool fitted = d.vis.on && d.plant.fitted_grip && d.grip.settled_grip == d.plant.fitted_grip &&
                      d.grip.settled_grip_ref == d.plant.fitted_ref && d.grip.settled_grip_node == d.plant.fitted_node &&
                      d.grip.settled_weapon_ref == u->weapon_ref;
  const bool fitted_hold = ready && fitted;
  const bool reload_carry = reloading && !action && d.grip.reload_retention == TFP_RELOAD_GRIP_RETAINED;
  /* During a chambered reload with the forward grip still braced, the
   * trigger wrist starts the magazine reach while the support hand stays put. */
  const bool braced_swap = reload_carry && fitted && !aiming && d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED &&
                           d.grip.reload_node_home > TFP_ARM_VIS_LET_GO_M;
  const bool fitted_available = fitted_hold || ((sprint_carry || reload_carry) && fitted);
  TfpGraftMatrix fitted_pose;
  if (fitted_available) fitted_pose = tfp_graft_relative(&d.grip.settled_grip_pose, &socket);
  const bool fitted_moving = fitted_available && d.plant.has_support_grip && !within(&fitted_pose, &d.plant.support_grip, .003f, 2.f);
  /* The natural hold rotates around the handle as its elbow input moves.
   * That can move the proposed wrist well away from the planted wrist
   * while the reach still has the same fixed grip. */
  const bool fitted_contact = fitted_plant && fitted_available && d.plant.has_support_grip && !fitted_moving && d.grip.has_hold;
  /* Drop the learned stance, but blend its drawn arm out while the same
   * fixed grip is still held. A stance change can alter the elbow much
   * more than it alters the wrist. */
  d.plant.support_stance_share = fitted_hold && d.plant.has_support_grip && !fitted_moving ?
      tfp_arm_weight_step(d.plant.support_stance_share, true, elapsed) : 0;
  const float stance_share = d.plant.support_stance_share;
  const float stance_pose = stance_share * stance_share * (3.f - 2.f * stance_share);
  const float previous_support_share = d.plant.arm[0].share;
  bool fitted_cover = false;
  for (unsigned side = 0; side < 2; ++side) {
    const TfpGraftMatrix *wrist = &on_socket[wrists[side]];
    if (!d.plant.arm[side].has) {
      if (!ready || !d.plant.learn ||
          (!side && ((d.plant.fitted_grip && !fitted_hold) || (d.gik.progress > 0 && d.gik.progress < 1)))) {
        d.plant.arm[side].still_since = 0;
        continue;
      }
      if (!plant_wrist_still(&d.plant.arm[side], wrist, 260)) continue;
      store_plant_locals(side, base, &socket);
      d.plant.arm[side].wrist = *wrist;
      d.plant.arm[side].has = true;
      if (!side) {
        d.plant.has_support_grip = fitted_hold;
        if (fitted_hold) d.plant.support_grip = fitted_pose;
      } else d.plant.trigger_mount = socket;
    }
    const bool holding = d.plant.arm[side].share > 0;
    float m, degrees;
    apart(wrist, &d.plant.arm[side].wrist, &m, &degrees);
    const bool near = m <= (holding ? .085f : .060f) && degrees <= (holding ? 35.f : 25.f);
    const bool keep_reload = !side && reload_carry && fitted_contact && d.plant.arm[side].share == 1 &&
                             d.plant.support_release == PLANT_SUPPORT_HELD;
    if (!side) {
      /* Unsignalled reaches can break contact before the ordinary release
       * threshold when the first-person wrist is already travelling away.
       * Keep small or slow drift within the planted hold. */
      const bool continuous = elapsed > 0 && elapsed <= 80;
      const bool moving_out = ready && holding && continuous && m - d.plant.support_previous_m > .00027f * elapsed;
      d.plant.support_departure_ms = moving_out ? d.plant.support_departure_ms + fminf(elapsed, 20) : 0;
      if (elapsed > 0) d.plant.support_previous_m = m;
      const bool reaching = moving_out && (m > .045f || (m > .030f && d.plant.support_departure_ms >= 32.f));
      fitted_cover = fitted_contact && holding && continuous &&
                     (!near || reaching || (d.plant.trigger_cover_arm > 0 && m > .025f));
      if (holding && d.plant.support_release == PLANT_SUPPORT_HELD &&
          ((reloading && !keep_reload) ||
           (ready && !fitted_contact && continuous && d.plant.arm[side].share == 1 && (!near || reaching)))) {
        /* Keep the outgoing hold continuous while the native pose moves.
         * The difference is fixed at release and fades away independently. */
        for (unsigned i = 0; i < socket_joint; ++i) {
          if (plant_side(i)) continue;
          const TfpGraftMatrix native = d.map.parent[i] == TFP_GRAFT_RIG_ROOT ? on_socket[i] : tfp_graft_local_matrix(&base[i]);
          d.plant.support_offset[i] = tfp_graft_relative(&d.plant.locals[i], &native);
        }
        d.plant.support_release = reloading ? PLANT_SUPPORT_RELOAD : PLANT_SUPPORT_REACH;
        d.plant.arm[side].still_since = 0;
        /* Capture the fitted hold on the handoff draw. Its release time
         * starts here, so only subsequent draw intervals count. */
        if (!reloading) continue;
        if (planted_reload_starts_seated(aiming)) {
          d.plant.arm[0].share = 1;
          continue;
        }
      }
      if (d.plant.support_release == PLANT_SUPPORT_REACH) {
        if (holding) {
          d.plant.arm[side].share = fmaxf(0.f, d.plant.arm[side].share - elapsed / PLANT_REACH_RELEASE_MS);
          continue;
        }
        /* Cover can move the hand past the grip several times. Keep the
         * native pose until the wrist settles on the grip again. */
        const bool seated = ready && continuous && within(wrist, &d.plant.arm[side].wrist, .025f, 12.f);
        if (!seated) d.plant.arm[side].still_since = 0;
        if (!reloading && (!seated || !plant_wrist_still(&d.plant.arm[side], wrist, 160))) continue;
        d.plant.support_release = PLANT_SUPPORT_HELD;
      }
    }
    /* Let a sustained trigger-wrist departure start the blend early,
     * before the fast part of the reach. A brief shift keeps the hold. */
    if (side && elapsed > 0) {
      const bool reload_held = reloading && !action && holding && elapsed <= 80;
      const bool moving_out = reload_held && m - d.plant.trigger_previous_m >= .00012f * elapsed;
      /* Require at least three samples, including at lower frame rates. */
      d.plant.trigger_departure_ms = moving_out ? d.plant.trigger_departure_ms + fminf(elapsed, 20) : 0;
      d.plant.trigger_offset_ms = reload_held && m >= .008f ? d.plant.trigger_offset_ms + fminf(elapsed, 20) : 0;
      d.plant.trigger_previous_m = m;
    }
    /* Leave the ordinary handoff in charge once the wrist is close to
     * the contact limit. The early cue is for a gradual departure. */
    const bool early_departure = m >= .008f && m < .016f && d.plant.trigger_departure_ms >= 60;
    const bool keep_trigger = reloading && !action && side == 1 && d.plant.arm[side].share == 1 &&
                              m <= (braced_swap ? .008f : .020f) && degrees <= 12.f && !early_departure;
    if (side && keep_trigger && (d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY ||
                                 d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED)) {
      /* Preserve the small contact correction on the last seated frame.
       * The native wrist can travel several centimetres on the first reach frame. */
      d.plant.trigger_contact_offset = tfp_graft_relative(&d.plant.arm[1].wrist, wrist);
      d.plant.trigger_contact_at = d.now;
    }
    if (side && reloading && !keep_trigger && holding) d.plant.trigger_release = true;
    /* Sprint can move the rifle with both hands still on it. Retain an
     * already planted arm while its contact still qualifies. */
    const bool sprint_near = m <= .025f && degrees <= 16.f;
    const bool sprint_contact = side ? sprint_near : !d.grip.one_handed &&
                               (d.plant.has_support_grip ? fitted_contact : sprint_near);
    const bool keep_sprint = sprint_carry && d.plant.arm[side].share == 1 && sprint_contact &&
                             (side || d.plant.support_release == PLANT_SUPPORT_HELD);
    /* Start blending a learned fitted hold only after the reach has settled.
     * A nearby wrist can still be travelling at the end of a reload. */
    const bool support_can_plant = holding || !d.plant.has_support_grip || fitted_hold;
    const bool keep = (ready && (side ? near : support_can_plant && !d.grip.aim_reload.started &&
                       (near || fitted_contact) && d.plant.support_release == PLANT_SUPPORT_HELD)) ||
                       keep_trigger || keep_sprint || keep_reload;
    /* Yield quickly for the action. Give the elbow time to settle back into carry, especially after ADS. */
    const float step_ms = keep ? elapsed * (TFP_ARM_WEIGHT_MS / PLANT_RETURN_MS) : elapsed;
    d.plant.arm[side].share = tfp_arm_weight_step(d.plant.arm[side].share, !keep, step_ms);
  }
  if (d.plant.arm[0].share == 0 && d.plant.support_release == PLANT_SUPPORT_RELOAD) d.plant.support_release = PLANT_SUPPORT_HELD;
  if (d.plant.arm[1].share == 0 || d.plant.arm[1].share == 1) d.plant.trigger_release = false;
  const float trigger_share = d.plant.arm[1].share;
  bool trigger_articulates = false;
  if (trigger_share > 0 && reloading && !action) {
    trigger_articulates = d.grip.one_handed || d.plant.trigger_reload_arm > 0;
    const bool magazine_reload = d.grip.reload_start_ammo == RELOAD_AMMO_CHAMBERED ||
                                 d.grip.reload_start_ammo == RELOAD_AMMO_EMPTY;
    if (!trigger_articulates && trigger_share == 1 && (magazine_reload || d.plant.trigger_offset_ms >= 80)) {
      /* A sustained wrist offset can precede the actual reach. Give the
       * elbow time to follow while the solved wrist stays on the trigger. */
      const unsigned upper = joint_of(RIG_RIGHT_SHOULDER), fore = joint_of(RIG_RIGHT_ELBOW);
      const TfpGraftMatrix held_elbow = tfp_graft_product(&d.plant.locals[fore], &d.plant.locals[upper]);
      /* The rifle can roll into a reload with the wrist still on the
       * trigger. Let a large elbow departure articulate the planted chain. */
      const float distance = d.plant.trigger_offset_ms >= 80 ? .025f : .060f;
      trigger_articulates = !within(&held_elbow, &on_socket[fore], distance, INFINITY);
    }
  }
  const float articulation_ms = trigger_articulates && !d.grip.one_handed ?
      elapsed * (TFP_ARM_WEIGHT_MS / PLANT_TRIGGER_ELBOW_MS) : elapsed;
  d.plant.trigger_reload_arm = trigger_share > 0 ?
      tfp_arm_weight_step(d.plant.trigger_reload_arm, !trigger_articulates, articulation_ms) : 0;
  /* The game can turn the rifle aside at cover while leaving the trigger
   * wrist seated. Start following that bend as the mount turns, before
   * the support reach would otherwise start the elbow blend. */
  float cover_arm = 0;
  if (trigger_share > 0 && ready) {
    const unsigned upper = joint_of(RIG_RIGHT_SHOULDER), fore = joint_of(RIG_RIGHT_ELBOW);
    const TfpGraftMatrix held_elbow = tfp_graft_product(&d.plant.locals[fore], &d.plant.locals[upper]);
    const float gap = grip_gap(held_elbow.values + 12, on_socket[fore].values + 12);
    const float elbow_share = fminf(1.f, fmaxf(0.f, (gap - .025f) / .140f));
    if (fitted_cover || d.plant.support_release == PLANT_SUPPORT_REACH) cover_arm = elbow_share;
    else if (cover_elbow && elbow_share > 0 && trigger_share == 1 && !d.grip.one_handed &&
             within(&on_socket[wrists[1]], &d.plant.arm[1].wrist, .025f, 16.f)) {
      float distance, turn;
      apart(&socket, &d.plant.trigger_mount, &distance, &turn);
      cover_arm = fminf(elbow_share, fmaxf(0.f, (turn - 7.f) / 29.f));
    }
  }
  const float cover_step = cover_elbow && ready ? fminf(elapsed, 40.f) / PLANT_COVER_ELBOW_MS : fminf(elapsed, 20.f) / 100.f;
  d.plant.trigger_cover_arm = trigger_share > 0 ?
      d.plant.trigger_cover_arm + fminf(cover_step, fmaxf(-cover_step, cover_arm - d.plant.trigger_cover_arm)) : 0;
  const float articulated_arm = fmaxf(d.plant.trigger_reload_arm, d.plant.trigger_cover_arm);
  const float trigger_plant = 1.f - articulated_arm * articulated_arm * (3.f - 2.f * articulated_arm);
  const bool returning = fitted_hold && d.plant.arm[0].share > 0 && previous_support_share < 1 &&
                         d.plant.arm[0].share >= previous_support_share && d.plant.support_release == PLANT_SUPPORT_HELD &&
                         (previous_support_share == 0 || d.plant.support_following);
  const bool returning_fixed = returning && !fitted_moving;
  /* Aim can interrupt a carry return before its solved elbow catches up
   * with the blended arm. Keep that solve through the handoff to aim. */
  const bool aim_handoff = aiming && !reloading && fitted && elapsed <= 80 &&
                           d.plant.support_following && d.plant.support_return_at;
  if (returning_fixed) {
    const TfpGraftMatrix *wrist = &on_socket[wrists[0]];
    if (!d.plant.support_following || !d.plant.support_return_at || elapsed > 80) {
      const bool near_free_pose = d.plant.support_free_at && d.now >= d.plant.support_free_at &&
                                  d.now - d.plant.support_free_at <= 80 &&
                                  within(wrist, &d.plant.support_free_wrist, .025f, 12.f);
      if (!near_free_pose) store_support_points(on_socket);
    }
    if (!d.plant.support_following || !d.plant.support_return_at || !within(wrist, &d.plant.support_return_wrist, .001f, 1.f)) {
      d.plant.support_return_at = d.now;
      d.plant.support_return_wrist = *wrist;
    }
    /* Finish the pose blend once the shoulder and wrist have settled. */
    if (d.plant.arm[0].share == 1 && (d.grip.receiver_shoulder_lagging || d.now - d.plant.support_return_at < 80))
      d.plant.arm[0].share = PLANT_SETTLING_SHARE;
  } else if (!aim_handoff) d.plant.support_return_at = 0;
  for (unsigned i = 0; i < socket_joint; ++i) {
    const unsigned parent = d.map.parent[i];
    const unsigned side = plant_side(i);
    float share = d.plant.arm[side].share;
    if (!side) share = fmaxf(share, stance_pose);
    if (!(share > 0)) continue;
    TfpGraftMatrix local = d.plant.locals[i];
    /* Ease the trigger arm into the native reload pose. The wrist solve
     * below still tracks the linear release to keep its motion timely. */
    if (side && d.plant.trigger_release) share = share * share * (3.f - 2.f * share);
    if (side && d.map.fp[i] <= RIG_RIGHT_HAND) share *= trigger_plant;
    if (!side && d.plant.support_release != PLANT_SUPPORT_HELD) {
      const TfpGraftMatrix native = parent == TFP_GRAFT_RIG_ROOT ? on_socket[i] : tfp_graft_local_matrix(&base[i]);
      local = tfp_graft_product(&d.plant.support_offset[i], &native);
      if (d.plant.support_release == PLANT_SUPPORT_REACH) share = share * share * (3.f - 2.f * share);
    }
    if (parent == TFP_GRAFT_RIG_ROOT) local = tfp_graft_product(&local, &socket);
    if (!tfp_graft_mix(&base[i], &local, share, &target[i])) {
      memcpy(target, base, TFP_GRAFT_JOINTS * sizeof *base);
      return;
    }
  }
  /* Follow a seated wrist from the start of a carry return. At the end,
   * save what was drawn so the next frame starts from that same pose. */
  const float support_share = d.plant.arm[0].share;
  /* Use the time between actual pose writes for a continuous fixed-grip
   * return. A coarse update tick can spend too much travel on one draw. */
  const double draw_at = returning_fixed && d.host.draw_clock_ms ? d.host.draw_clock_ms() : 0;
  const double draw_elapsed = draw_at - d.plant.support_draw_at_ms;
  const bool timed_return = returning_fixed && d.plant.support_following && d.plant.support_draw_at_ms > 0 &&
      elapsed <= 80 && draw_elapsed > 0 && draw_elapsed <= 80;
  bool lagging = false;
  /* Aim fades the carry chain while the fitted reach can still own the
   * same handle. Pin the blended arm to the solved wrist on those draws. */
  const bool blended_aim = aiming && fitted && support_share > 0 && support_share < 1;
  const bool braced_aim = blended_aim && reloading && d.grip.reload_retention == TFP_RELOAD_GRIP_RETAINED;
  const bool fixed_fit = fitted && d.grip.fixed_hold;
  if (aim_handoff || braced_aim || stance_share > 0 || (support_share > 0 && ((fixed_fit && !reloading) || fitted_moving || returning))) {
    const float interval = timed_return ? (float)draw_elapsed : elapsed;
    const float follow_ms = returning_fixed ? fminf(interval, 40.f) : aim_handoff ? fminf(elapsed, 20.f) : -1.f;
    const double return_speed = returning_fixed ? (timed_return ? .000335 : .00030) : 0;
    const TfpGraftMatrix *wrist = &on_socket[wrists[0]];
    lagging = plant_arm_to_wrist(0, wrist, &socket, target, follow_ms, false, return_speed,
                                 timed_return ? d.plant.support_draw_wrist : NULL);
    if (returning_fixed)
      for (unsigned axis = 0; axis < 3; ++axis) d.plant.support_draw_wrist[axis] = wrist->values[12 + axis];
    if (returning_fixed && support_share == 1 && lagging) d.plant.arm[0].share = PLANT_SETTLING_SHARE;
  } else if (blended_aim && !reloading && d.grip.ik.reaching && d.grip.ik.eased >= 1) {
    /* Keep the palm on the grip while the native wrist angle and elbow
     * bend ease in. Both points are in the upper arm parent's frame. */
    const TfpGraftMatrix shown_arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
        tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
    const TfpGraftMatrix shown = reach_wrist(shown_arm), held = tfp_graft_product(&on_socket[wrists[0]], &socket);
    double shown_palm[3], held_palm[3];
    fitted_palm(&shown, shown_palm);
    fitted_palm(&held, held_palm);
    for (unsigned j = 0; j < 3; ++j)
      target[TFP_OG_UPPER].position[j] += (float)(held_palm[j] - shown_palm[j]);
  }
  if (fixed_fit && d.grip.has_held_fingers) hold_fitted_fingers(target, false);
  d.plant.support_draw_at_ms = draw_at;
  d.plant.support_following = (returning && d.plant.arm[0].share < 1) || (aim_handoff && (support_share > 0 || lagging));
  d.plant.support_free_at = 0;
  if (support_share == 0 && stance_share == 0 && !d.plant.support_following && d.vis.on && d.vis.grip == d.plant.fitted_grip) {
    store_support_points(on_socket);
    d.plant.support_free_wrist = on_socket[wrists[0]];
    d.plant.support_free_at = d.now;
  }
  if (returning_fixed && d.plant.arm[0].share == 1) {
    store_plant_locals(0, target, &socket);
    const TfpGraftMatrix elbow = tfp_graft_product(&d.plant.locals[joint_of(RIG_ELBOW)], &d.plant.locals[joint_of(10)]);
    d.plant.arm[0].wrist = tfp_graft_product(&d.plant.locals[wrists[0]], &elbow);
  }
  const bool cover_bend = cover_elbow && ready && trigger_share == 1 &&
                          (d.plant.trigger_cover_arm > 0 || d.plant.has_trigger_bend);
  bool bend_lagging = false;
  if (d.plant.trigger_release || articulated_arm > 0 || cover_bend) {
    TfpGraftMatrix wrist;
    TfpGraftMatrix held = d.plant.arm[1].wrist;
    if (d.plant.trigger_release && reloading && !action && elapsed <= 80 &&
        d.plant.trigger_contact_at && d.now >= d.plant.trigger_contact_at &&
        d.now - d.plant.trigger_contact_at <= 80) {
      held = tfp_graft_product(&d.plant.trigger_contact_offset, &on_socket[wrists[1]]);
      d.plant.trigger_contact_at = d.now;
    } else if (d.plant.trigger_release && braced_swap && !d.plant.trigger_contact_at) {
      /* A low-rate draw can see the reach already in progress on the
       * first reload frame, before any seated offset could be sampled. */
      held = on_socket[wrists[1]];
    }
    if (mix(&on_socket[wrists[1]], &held, trigger_share, &wrist))
      bend_lagging = plant_arm_to_wrist(1, &wrist, &socket, target, cover_bend ? fminf(elapsed, 40.f) : -1.f,
                                       d.plant.trigger_cover_arm > 0 || cover_bend, 0, NULL);
  }
  if (!cover_bend || (!bend_lagging && d.plant.trigger_cover_arm == 0)) d.plant.has_trigger_bend = false;
}

/* The body shows the swing even when the first-person rig holds still. Carry
 * its weapon-space delta over at reduced scale and move the already solved
 * hold with the socket. Writing only for the draw keeps the game's eye on its
 * usual socket and keeps both wrists attached to the weapon. */
static bool plant_melee(const Units *u, bool action, bool reloading, TfpGraftLocal *target) {
  static const TfpGraftMatrix identity = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  PlantMelee *melee = &d.plant.melee;
  const unsigned joint = TFP_GRAFT_JOINTS - 1;
  const bool support_on_grip = d.vis.on && d.vis.gun == u->weapon && d.grip.ik.pinned && d.grip.ik.weight >= .95;
  TfpGraftMatrix torso, weapon, rig_root, rig_socket;
  if (!d.body_torso || action || reloading || u->gun_away || !d.plant.stance || !d.now ||
      (d.plant.arm[0].share < .95f && !support_on_grip) || d.plant.arm[1].share < .95f ||
      !world_of(u->body, d.body_torso, &torso) || !world_of(u->body, d.map.body[joint], &weapon) ||
      !world_of(u->rig, TFP_GRAFT_RIG_ROOT, &rig_root) || !world_of(u->rig, d.map.fp[joint], &rig_socket) ||
      !tfp_graft_rigid(&torso) || !tfp_graft_rigid(&weapon) ||
      !tfp_graft_rigid(&rig_root) || !tfp_graft_rigid(&rig_socket)) {
    melee->sampled = 0;
    return false;
  }
  const TfpGraftMatrix sample = tfp_graft_relative(&weapon, &torso);
  const TfpGraftMatrix mount = tfp_graft_relative(&rig_socket, &rig_root);
  const uint64_t elapsed = d.now > melee->sampled ? d.now - melee->sampled : 0;
  if (!melee->sampled || d.now < melee->sampled || elapsed > 80) {
    *melee = (PlantMelee){.sampled = d.now, .previous = sample, .rest = sample, .delta = identity, .previous_mount = mount};
    return false;
  }
  if (elapsed) {
    float step, distance, angle;
    apart(&sample, &melee->previous, &step, &angle);
    apart(&sample, &melee->rest, &distance, &angle);
    melee->sampled = d.now, melee->previous = sample;
    const float speed = step * 1000.f / (float)elapsed;
    if (melee->began && (distance < .10f || d.now - melee->began > 850)) melee->began = 0;
    /* Cover moves the native socket in its own rig as the body swings
     * sideways. Only supply motion for a swing the native socket omits. */
    const bool mount_still = within(&mount, &melee->previous_mount, .00012f * (float)elapsed, .030f * (float)elapsed);
    melee->previous_mount = mount;
    /* The ability may start after the tick that supplied this draw's time. */
    if (!melee->began && native_melee_recent(u, d.now) && mount_still && speed >= 4.5f && distance > .14f && angle > 18.f) {
      melee->began = d.now;
      d.melee_started = 0;
    }
    if (!melee->began && speed < .3f) {
      if (!melee->quiet_since) melee->quiet_since = d.now;
      if (d.now - melee->quiet_since >= 240) melee->rest = sample;
    } else melee->quiet_since = 0;
    TfpGraftMatrix desired = identity;
    if (melee->began) {
      const TfpGraftMatrix swing = tfp_graft_relative(&sample, &melee->rest);
      if (!mix(&identity, &swing, .28f, &desired)) return false;
      const float travel = sqrtf(desired.values[12] * desired.values[12] + desired.values[13] * desired.values[13] + desired.values[14] * desired.values[14]);
      if (travel > .11f)
        for (unsigned k = 12; k < 15; ++k) desired.values[k] *= .11f / travel;
    }
    if (!mix(&melee->delta, &desired, 1.f - expf(-(float)elapsed / 55.f), &melee->delta)) return false;
  }
  if (within(&melee->delta, &identity, .001f, .4f)) return false;
  const TfpGraftMatrix socket = tfp_graft_local_matrix(&target[joint]);
  if (!tfp_graft_rigid(&socket)) return false;
  const TfpGraftMatrix moved = tfp_graft_product(&melee->delta, &socket);
  if (!tfp_graft_rigid(&moved)) return false;
  const unsigned roots[2] = {joint_of(10), joint_of(RIG_RIGHT_SHOULDER)};
  TfpGraftMatrix carried[2];
  for (unsigned side = 0; side < 2; ++side) {
    const unsigned i = roots[side];
    const TfpGraftMatrix root = tfp_graft_local_matrix(&target[i]);
    if (d.map.parent[i] != TFP_GRAFT_RIG_ROOT || !tfp_graft_rigid(&root)) return false;
    const TfpGraftMatrix relative = tfp_graft_relative(&root, &socket);
    carried[side] = tfp_graft_product(&relative, &moved);
    if (!tfp_graft_rigid(&carried[side])) return false;
  }
  for (unsigned side = 0; side < 2; ++side) tfp_graft_set_local(&target[roots[side]], &carried[side]);
  tfp_graft_set_local(&target[joint], &moved);
  return true;
}

/* Known body-only spine links have no counterpart in the first-person
 * attachment. For the rest, require an unambiguous joint name. */
static bool body_skin_map(const Units *u, uint8_t *mapping, TfpGraftMatrix *body, uint32_t *rig_names) {
  uint32_t body_names[TFP_GRAFT_BODY_NODES], count = 0;
  uint64_t resource = 0;
  uintptr_t names;
  if (!u32(u->body + L_UNIT_NODES, &count) || count != TFP_GRAFT_BODY_NODES ||
      !rd(u->body + L_UNIT_RESOURCE, &resource, sizeof resource) || resource != UINT64_C(0x4d1c334d294dfa97) ||
      !ptr(u->body + L_UNIT_NAMES, &names) || !rd(names, body_names, sizeof body_names) ||
      !ptr(u->rig + L_UNIT_NAMES, &names) || !rd(names, rig_names, TFP_GRAFT_RIG_NODES * sizeof *rig_names) ||
      !body_matrices(u->body, body))
    return false;
  memset(mapping, UINT8_MAX, TFP_GRAFT_BODY_NODES);
  for (unsigned i = 0; i < TFP_GRAFT_BODY_NODES; ++i) {
    if (body_names[i] == UINT32_C(0x58d886fb) || body_names[i] == UINT32_C(0x5a4bbaa2)) {
      mapping[i] = TFP_GRAFT_RIG_NODES;
    } else if (body_names[i]) {
      for (unsigned j = 0; j < TFP_GRAFT_RIG_NODES; ++j) {
        if (rig_names[j] != body_names[i]) continue;
        if (mapping[i] != UINT8_MAX) { mapping[i] = UINT8_MAX; break; }
        mapping[i] = (uint8_t)j;
      }
    }
  }
  return true;
}

/* Build a palette for the regular rig and its proven appearance units.
 * Without a planted target, remount only the body-owned appearance
 * units onto the rig evaluated by the usual aim or reload drive. */
static bool plant_skin_prepare(const Units *u, uintptr_t rig_worlds, const TfpGraftLocal *target,
                               const TfpGraftLocal *native_locals) {
  static TfpGraftMatrix rig_native[TFP_GRAFT_RIG_NODES];
  static TfpGraftMatrix native[TFP_SKIN_EARLY_NODES], drawn[TFP_SKIN_EARLY_NODES];
  static uint32_t links[TFP_SKIN_EARLY_NODES];
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES], lowered[TFP_GRAFT_RIG_NODES];
  static uint8_t mapping[TFP_GRAFT_BODY_NODES];
  static uint32_t rig_names[TFP_GRAFT_RIG_NODES];
  uintptr_t body_worlds = 0;
  TfpArmSkinFrame *frame = &plant_skin.frame;
  uint64_t moved = 0;
  const TfpGraftMatrix *rig_pose = rig_native;
  const TfpGraftMatrix *socket = &rig_native[TFP_GRAFT_RIG_SOCKET];
  frame->mesh[0].worlds = 0;
  if (target) {
    if (!rd(rig_worlds, rig_native, sizeof rig_native) ||
        !tfp_plant_skin_rig(&d.map, target, rig_native, plant_skin.rig_drawn, &moved)) return false;
    if (native_locals) {
      moved = 0;
      for (unsigned i = 0; i < TFP_GRAFT_JOINTS - 1; ++i) {
        const unsigned node = d.map.fp[i], parent = d.map.parent[i];
        if (memcmp(&native_locals[node], &target[i], 48) || (moved & (UINT64_C(1) << parent)))
          moved |= UINT64_C(1) << node;
        else
          plant_skin.rig_drawn[node] = rig_native[node];
      }
    }
    rig_pose = plant_skin.rig_drawn;
    tfp_skin_early_keep(&frame->mesh[0].pose, (const uint8_t *)rig_native, (const uint8_t *)rig_pose,
                        TFP_GRAFT_RIG_NODES, socket, socket);
    frame->mesh[0].worlds = rig_worlds;
  }
  frame->body = 0;
  for (unsigned i = 0; i < ARM_UNITS; i++) {
    TfpArmSkinMesh *mesh = &frame->mesh[i + 1];
    mesh->worlds = 0;
    mesh->body_piece = 0;
    if (i >= d.arm_count) continue;
    const uintptr_t object = unit(d.arms[i]);
    uintptr_t parent, world, external, worlds, graph;
    uint32_t count;
    if (!object || !ptr(object + L_UNIT_PARENT, &parent) ||
        !ptr(object + L_UNIT_WORLD, &world) || world != u->world ||
        !ptr(object + L_UNIT_EXTERNAL, &external))
      continue;
    const bool on_rig = parent == u->rig && external == rig_worlds;
    if (on_rig && !target) continue;
    if (!on_rig) {
      if (native_locals || !plant_skin.redress || parent != u->body) continue;
      if (!body_worlds) {
        uintptr_t matrices;
        if (!ptr(u->body + L_UNIT_WORLDS, &matrices) || external != matrices ||
            !body_skin_map(u, mapping, body, rig_names)) continue;
        if (!target && !rd(rig_worlds, rig_native, sizeof rig_native)) return false;
        body_worlds = matrices;
        memcpy(lowered, rig_pose, sizeof lowered);
        const float *up = rig_native[TFP_GRAFT_RIG_EYE].values + 8;
        const double len = sqrt((double)up[0]*up[0] + (double)up[1]*up[1] + (double)up[2]*up[2]);
        if (d.drop.m > 0 && !d.drop.sockets && len > 1e-6 && isfinite(len))
          for (unsigned n = 0; n < TFP_GRAFT_RIG_NODES; ++n)
            if (tfp_piece_drop_takes_name(rig_names[n]))
              for (unsigned j = 0; j < 3; ++j) lowered[n].values[12+j] -= (float)(d.drop.m * up[j] / len);
      }
      if (external != body_worlds) continue;
    }
    if (!u32(object + L_UNIT_NODES, &count) || !count || count > TFP_SKIN_EARLY_NODES ||
        !ptr(object + L_UNIT_WORLDS, &worlds) || !ptr(object + L_UNIT_LINKS, &graph) ||
        !rd(graph, links, count * sizeof *links) || !rd(worlds, native, count * sizeof *native))
      return false;
    if (on_rig) {
      if (!tfp_plant_skin_mesh(links, count, rig_native, rig_pose, moved, native, drawn)) return false;
    } else {
      const TfpGraftMatrix *rig = tfp_piece_drop_takes_piece(d.arm_layer[i], d.arm_slot[i]) ? lowered : rig_pose;
      if (!tfp_plant_skin_body_mesh(links, count, mapping, body, rig, native, drawn)) continue;
      frame->body = u->body_ref;
      mesh->body_piece = d.arms[i], mesh->body_node_count = count, mesh->body_links = graph;
    }
    tfp_skin_early_keep(&mesh->pose, (const uint8_t *)native, (const uint8_t *)drawn, count, socket, socket);
    mesh->worlds = worlds;
  }
  if (!target && !frame->body) return false;
  frame->rig_worlds = rig_worlds;
  support_skin_published = native_locals != NULL;
  frame->binding = tfp_plant_skin_binding(u->rig_ref, u->weapon_ref);
  return true;
}

static uint32_t drive(const Units *u, bool action, bool aiming, bool reloading, uint32_t mask) {
  static TfpGraftMatrix body[TFP_GRAFT_BODY_NODES], poses[TFP_GRAFT_JOINTS];
  static TfpGraftLocal current[TFP_GRAFT_RIG_NODES], base[TFP_GRAFT_JOINTS], target[TFP_GRAFT_JOINTS];
  uintptr_t locals, rig_worlds;
  Api a;
  if (!api(&a)) return TFP_ARM_API;
  if (d.owned && (!d.bound || !same_units(u, &d.units) || d.bound_bend != d.bend)) {
    /* What is written belongs to another binding: the game's values go back before anything is bound. */
    d.bound = false;
    if (!restore()) return TFP_ARM_RESTORE;
  }
  if ((!d.bound || !same_units(u, &d.units) || d.bound_bend != d.bend) && !bind(u)) return TFP_ARM_BIND;
  { /* round 83: re-dressed under the same binding (an armour change): the new arm pieces from this draw; the collar drop's
     * records of the pieces that left go back first (those the game freed are only forgotten) */
    uint32_t arms[ARM_UNITS];
    uint8_t layer[ARM_UNITS], slot[ARM_UNITS];
    unsigned count;
    if (arm_rows(u, arms, layer, slot, &count) &&
        (count != d.arm_count || memcmp(arms, d.arms, count * sizeof *arms) || memcmp(layer, d.arm_layer, count) || memcmp(slot, d.arm_slot, count))) {
      if (!drop_release(&a)) return TFP_ARM_FAULT;
      memcpy(d.arms, arms, sizeof arms), memcpy(d.arm_layer, layer, sizeof layer), memcpy(d.arm_slot, slot, sizeof slot), d.arm_count = count;
      d.stats.redressed++;
    }
  }
  if (!d.bend) vis_begin(u, true); /* round 67: the probe's first point, before any write */
  hand_sample(u, false, reloading);
  float vault_offset[3];
  vault_owner(u, mask);
  const bool vault = vault_target(u, vault_offset);
  if (!ptr(u->rig + L_UNIT_LOCALS, &locals) || locals != d.locals || !ptr(u->rig + L_UNIT_WORLDS, &rig_worlds) || !rd(locals, current, sizeof current) ||
      (!d.bend && !d.plant.on && !body_matrices(u->body, body)))
    return TFP_ARM_READ;
  bool skin_carry = false;
  static TfpGraftMatrix rig_now[TFP_GRAFT_RIG_NODES]; /* the rig in the world as the game seated it for this frame */
  if (!d.bend && !d.plant.on) { /* the arms are seen in the view's frame (src/arm_graft.h tfp_graft_view) */
    if (!rd(rig_worlds, rig_now, sizeof rig_now)) return TFP_ARM_READ;
    if (!tfp_graft_view(body, &rig_now[d.view])) return TFP_ARM_POSE;
  }
  for (unsigned i = 0; i < d.joints; ++i)
    base[i] = tfp_graft_underlying((d.owned >> i) & 1, &d.original[i], &d.applied[i], current[d.map.fp[i]]);
  if (d.bend) {
    target[0] = tfp_graft_bend_z(base[0], BEND_DEGREES);
  } else if (d.plant.on) {
    d.grip.held = d.grip.measure = d.gun_updated = false;
    const bool want_skin = !vault && plant_skin.requested && plant_skin.sink == rig_worlds && d.early_point && d.plant.stance &&
        !action && !reloading && !u->gun_away && !d.owned;
    const bool allow_fitted = want_skin && plant_skin.fitted;
    if (d.gik.on || d.gik.owned) gik_frame(u, &a, allow_fitted);
    const bool settled_ik = allow_fitted && d.gik.progress == 1 && d.gik.cross == 1 && d.grip.seen.ik_why == TFP_GIK_NONE;
    skin_carry = want_skin && (!d.gik.owned || settled_ik) && !d.gun_updated;
    static TfpGraftLocal fitted[TFP_GRAFT_JOINTS];
    const TfpGraftLocal *pose = base;
    DiligenceRegripDraw regrip = {0};
    if (d.vis.on || d.grip.ik.active || d.grip.finger_weight > 0) {
      memcpy(fitted, base, sizeof fitted);
      reach_alone(u, &a, fitted, !skin_carry, allow_fitted && plant_skin.fit_in_socket, reloading, !action, aiming, &regrip);
      pose = fitted;
    }
    plant_pose(u, action, aiming, reloading, pose, target);
    TfpGraftMatrix return_root;
    if ((grip_return_active() || regrip.active || diligence_departure_active() || diligence_departure_pacing() ||
         liberator_magazine_reaching()) &&
        world_of(u->rig, TFP_GRAFT_RIG_ROOT, &return_root)) {
      clear_vertical_grip_on_reload(target, &return_root);
      fit_penetrator_seating_wrist(u, reloading, &return_root, target);
      /* Use the hand that will be drawn after the steady carry blend. */
      regrip_diligence(target, &return_root, regrip, aiming);
    }
    if (d.plant_melee_on) d.plant.melee.written = plant_melee(u, action, reloading, target);
  } else {
    if (!align(u, body, base)) return TFP_ARM_POSE;
    if (!tfp_graft_pose(&d.map, body, poses)) return TFP_ARM_POSE;
    anchor_copy(u, rig_now, base, poses); /* round 85 */
    for (unsigned i = 0; i < d.joints; ++i)
      if (!tfp_graft_mix(&base[i], &poses[i], d.weight, &target[i])) return TFP_ARM_POSE;
    d.grip.measure = false; /* grip_frame says, when it runs */
    if (d.grip.on || d.grip.ik.active || d.grip.ik.weight > 0 || d.grip.finger_weight > 0) grip_frame(u, body, target);
    d.gun_updated = false;
    if (d.gik.on || d.gik.owned) gik_frame(u, &a, false); /* round 42b: the game's IK target, after grip_frame said what is held */
    /* For the log (stats.draw.sock_m): the socket as it is about to be drawn less the game's own, along the view.
     * Both are locals of the socket's parent (the rig's root, which the drive does not write), so the difference
     * goes through that node's axes into the world and onto the forward axis of the rig's eye. */
    const unsigned socket = TFP_GRAFT_JOINTS - 1;
    const float *parent = rig_now[d.map.parent[socket]].values, *forward = rig_now[TFP_GRAFT_RIG_EYE].values + 4;
    float along = 0;
    for (unsigned k = 0; k < 3; ++k) {
      float world = 0;
      for (unsigned j = 0; j < 3; ++j) world += (target[socket].position[j] - base[socket].position[j]) * parent[4 * j + k];
      along += world * forward[k];
    }
    d.stats.draw.sock_m = isfinite(along) ? along : 0;
    { /* round 78b: the body's weapon socket in the anchor frame, for the kicks of its recoil (tfp_arm_drive_body_socket) */
      const TfpGraftMatrix anchor = tfp_graft_anchor(&d.map, body);
      const TfpGraftMatrix source = tfp_graft_relative(&body[d.map.body[socket]], &anchor);
      for (unsigned k = 0; k < 3; ++k) body_sock.at[k] = source.values[12 + k];
      body_sock.now = d.now, ++body_sock.frame;
      if (shake.on) shake_sample(rig_now, body, &source, &target[socket], &base[socket]); /* round 78 */
    }
  }
  const bool prepare_skin = skin_carry && !d.plant.melee.written;
  TfpGraftMatrix turn;
  bool turned = false;
  if (prepare_skin) {
    if (!drop_pieces(&a, u->world, u->rig, rig_worlds, d.drop.m)) return TFP_ARM_FAULT;
    if (plant_skin_prepare(u, rig_worlds, target, NULL)) {
      turned = vault_turn(u, mask, &turn);
      if (!turned) {
        vis_measure(TFP_ARM_VIS_WRITTEN);
        vis_float(TFP_ARM_VIS_WRITTEN);
        hand_sample(u, true, reloading);
        return TFP_ARM_NONE;
      }
      /* Apply the prepared carry through the evaluated rig while the whole
       * mount is turning. The unrotated palette must not replace it. */
      plant_skin.frame.rig_worlds = 0;
    }
  }
  if (skin_carry && d.vis.on && keep_gun_together(u, &a) < 0) return TFP_ARM_FAULT;
  Tree tree = {0};
  bool changed = false;
  for (unsigned i = 0; i < d.joints; ++i) {
    unsigned node = d.map.fp[i];
    if (!memcmp(&current[node], &target[i], 48)) continue;
    if (!changed) {
      /* gun_away (a hold): the gun is not this rig's to refresh; the tree stays empty, here and when the values go back */
      if (!u->gun_away && !collect(u->world, u->rig, u->weapon, u->weapon_ref, 0, &tree)) return TFP_ARM_TREE;
      d.attachments = tree;
      d.own_world = u->world, d.own_rig = u->rig, d.own_locals = locals, d.own_worlds = rig_worlds, d.own_ref = u->rig_ref;
      memcpy(d.own_arms, d.arms, sizeof d.own_arms), d.own_arm_count = d.arm_count;
      d.own_reach = false;
    }
    d.original[i] = base[i], d.applied[i] = target[i], d.own_node[i] = node, d.owned |= UINT64_C(1) << i;
    changed = true;
    if (!d.host.set_local(d.host.user, a.set_local, u->rig_ref, node, &target[i])) return TFP_ARM_FAULT;
    d.stats.joints++;
  }
  if (changed) {
    if (!update(&a, u->world, u->rig_ref) || !refresh_arms(&a, u->world, u->rig, rig_worlds, d.arms, d.arm_count)) return TFP_ARM_FAULT;
    int weapon = u->gun_away ? 1 : update_weapon(&a, u->world, &tree);
    if (weapon <= 0) return weapon ? TFP_ARM_FAULT : TFP_ARM_TREE;
  }
  if (!d.bend && !changed && d.gun_updated && keep_gun_together(u, &a) < 0) return TFP_ARM_FAULT; /* round 73: gik_frame's update of the gun when no joint changed */
  if (!turned) turned = vault_turn(u, mask, &turn);
  if ((vault || turned) && !vault_apply(u, &a, vault ? vault_offset : NULL, turned ? &turn : NULL)) return TFP_ARM_FAULT;
  if (!d.bend && !prepare_skin && !drop_pieces(&a, u->world, u->rig, rig_worlds, d.drop.m)) return TFP_ARM_FAULT; /* round 80b */
  if (plant_skin.redress && plant_skin.sink == rig_worlds && d.early_point &&
      !d.bend && !d.hold && !u->gun_away && !vault && !turned)
    plant_skin_prepare(u, rig_worlds, NULL, NULL);
  vis_measure(TFP_ARM_VIS_WRITTEN); /* round 67: the probe's second point, as the draw is forwarded */
  vis_float(TFP_ARM_VIS_WRITTEN);
  hand_sample(u, true, reloading);
  if (!d.bend) grip_drawn(rig_worlds); /* nothing written: the hand as the game evaluated it (round 36b) */
  return TFP_ARM_NONE;
}

/* ---- the interface ---- */
void tfp_arm_drive_set_host(const TfpArmDriveHost *host) { d.host = *host, d.has_host = true; }
void tfp_arm_drive_set(bool on, bool restore_after_draw, float weight) {
  if (on != d.on) memset(&trigger_grasp_hold, 0, sizeof trigger_grasp_hold);
  d.on = on, d.restore_after = restore_after_draw;
  d.weight = weight >= 0 && weight <= 1 ? weight : weight > 1 ? 1 : 0; /* a NaN: 0, the game's own pose */
}
void tfp_arm_drive_set_bend(bool on) { d.bend = on; }
void tfp_arm_drive_set_early_point(bool on) { d.early_point = on; }
void tfp_arm_drive_set_vault_mount(bool rotation, bool translation) {
  if (d.vault.rotation != rotation) d.vault.turn = (TfpVaultTurn){0};
  if (d.vault.translation != translation) d.vault.timing = (TfpVaultMount){0};
  d.vault.rotation = rotation;
  d.vault.translation = translation;
}
void tfp_arm_drive_set_grip(bool on, bool one_handed) { d.grip.on = on, d.grip.one_handed = one_handed; }
void tfp_arm_drive_set_game_ik(bool on) { d.gik.on = on; }
void tfp_arm_drive_set_game_ik_alone(bool on) { d.gik.alone = on; }
void tfp_arm_drive_set_grip_thumb(bool straight) {
  if (d.grip.thumb_straight != straight) {
    d.grip.aim_reload.has_straight_thumb = false;
    d.grip.has_held_fingers = false;
  }
  d.grip.thumb_straight = straight;
}
/* Round 68: what the fingers close to, for the hand's pose on the grip: the pose's curls and thumb turn, and the handle's axis
 * (src/grip_fingers.h, measured in the node's frame) carried into the hand's by K; with the pose off, the constants. */
static void grip_pose_fingers(void) {
  TfpGripFingers *f = &d.grip.fingers;
  if (!f->ok) return;
  const TfpGripPose *pose = &d.grip.pose;
  const TfpGraftMatrix *k = grip_k_now();
  const bool posed = d.grip.pose_on && d.grip.has_k;
  for (unsigned i = 0; i < TFP_GF_THUMB; ++i) f->curl[i] = posed ? pose->curl[i] : tfp_gf_curl_degrees[i];
  f->thumb_turn = posed ? pose->thumb_turn : TFP_GF_THUMB_TURN_DEGREES;
  if (!k) memcpy(f->handle_at, tfp_gf_handle_at, sizeof f->handle_at), memcpy(f->handle_up, tfp_gf_handle_up, sizeof f->handle_up);
  else tfp_grip_pose_in_hand(k, tfp_gf_handle_at, 1, f->handle_at), tfp_grip_pose_in_hand(k, tfp_gf_handle_up, 0, f->handle_up);
  memcpy(f->thumb_along, f->handle_up, sizeof f->thumb_along);
  if (d.grip.has_along) { /* round 70: forward beside the handle; square to the handle, so it lies along its side */
    double along[3], rise = 0;
    memcpy(along, d.grip.along, sizeof along);
    for (unsigned j = 0; j < 3; ++j) rise += along[j] * f->handle_up[j];
    for (unsigned j = 0; j < 3; ++j) along[j] -= rise * f->handle_up[j];
    const double n = tfp_og_len(along);
    if (n > 1e-6)
      for (unsigned j = 0; j < 3; ++j) f->thumb_along[j] = along[j] / n;
  }
}
void tfp_arm_drive_set_reach_style(unsigned pole, bool natural_hold, bool thumb_forward) {
  if (d.grip.natural_hold != natural_hold || d.grip.thumb_forward != thumb_forward) d.grip.has_held_fingers = false;
  d.grip.pole = pole, d.grip.natural_hold = natural_hold, d.grip.thumb_forward = thumb_forward;
}
void tfp_arm_drive_set_reach_keep(bool keep) { d.reach_keep = keep; }
void tfp_arm_drive_set_reach_quiet(bool quiet) { d.reach_quiet = quiet; }
void tfp_arm_drive_set_tree_refresh(bool on) { d.tree_off = !on; }
void tfp_arm_drive_set_piece_drop(float metres, uint64_t sockets, unsigned pieces) {
  d.drop.m = isfinite(metres) && metres > 0 ? (metres > .3f ? .3f : metres) : 0, d.drop.sockets = sockets, d.drop.pieces = pieces;
}
void tfp_arm_drive_set_return_drop(float metres) {
  d.drop.return_m = isfinite(metres) && metres > 0 ? fminf(metres, .15f) : 0;
}
unsigned tfp_arm_drive_collar_held(void) { return d.drop.count; }
static bool native_hip_pose(const TfpSnapshot *s) {
  return s->request_local && s->safe && s->weapon_ready && !s->weapon_transition &&
      !s->aiming && !s->shoulder_aim && !s->seated && !s->reloading && !d.hold;
}
unsigned tfp_arm_drive_collar_scene(uint64_t world, float return_metres, bool allow_hip) {
  const bool had_scene_pose = world && d.drop.scene_world == world;
  if (had_scene_pose) d.drop.scene_world = 0;
  const bool returning = return_metres > 0;
  const bool native_hip = allow_hip && !returning && !d.on && !d.bend && d.grip.one_handed && d.drop.m > 0;
  TfpSnapshot s;
  Units u;
  Api a;
  uintptr_t rig_worlds;
  uint32_t arms[ARM_UNITS];
  uint8_t layers[ARM_UNITS], slots[ARM_UNITS];
  unsigned count;
  if (!d.has_host || !(returning || native_hip) || !tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &s, NULL, 0) ||
      s.camera_kind != 6 || s.weapon_transition || (native_hip && !native_hip_pose(&s)) ||
      prove((uintptr_t)world, &s, false, &u) != TFP_ARM_NONE || u.gun_away ||
      !api(&a) || !ptr(u.rig + L_UNIT_WORLDS, &rig_worlds) ||
      !arm_rows(&u, arms, layers, slots, &count)) {
    if (had_scene_pose) drop_release(NULL);
    return 0;
  }
  tfp_arm_drive_set_return_drop(return_metres);
  if (!drop_bound_pieces(&a, u.world, u.rig, rig_worlds, arms, layers, slots, count, native_hip ? d.drop.m : 0)) {
    drop_release(&a);
    return 0;
  }
  if (!d.on && d.drop.count) {
    d.drop.scene_world = world;
    d.drop.scene_hip = native_hip;
  }
  return d.drop.count;
}
void tfp_arm_drive_piece_drop_counts(TfpArmPieceDrop *out) {
  *out = (TfpArmPieceDrop){d.drop.frames, d.drop.writes, d.drop.nodes, d.drop.refused, d.drop.restored, d.drop.count};
  d.drop.frames = d.drop.writes = d.drop.nodes = d.drop.refused = d.drop.restored = 0;
}
unsigned tfp_arm_drive_arm_units(uint32_t *refs, uint8_t *layers, uint8_t *slots, unsigned max) {
  unsigned n = 0;
  for (; d.bound && n < d.arm_count && n < max; ++n) refs[n] = d.arms[n], layers[n] = d.arm_layer[n], slots[n] = d.arm_slot[n];
  return n;
}
/* Round 74 (src/copy_watch.h, a test): the addresses of the drawn left hand's translation, 8 bytes each: the glove unit's bone
 * on the rig's hand (first, when found) and the rig's hand node (rig node 13), both in their units' world arrays; game thread,
 * every unit proven first. The count (0: the reach's units are not known). */
unsigned tfp_arm_drive_watch_targets(uint64_t out[2]) {
  unsigned n = 0;
  uintptr_t worlds;
  /* the last draw's units (d.vis is only on inside a draw): proven again here */
  if (!d.watch.rig || unit(d.watch.rig_ref) != d.watch.rig || !ptr(d.watch.rig + L_UNIT_WORLDS, &worlds) || !worlds) return 0;
  const uint64_t rig_hand = (uint64_t)worlds + 64 * (uint64_t)RIG_HAND + 48;
  if (d.watch.glove && d.watch.glove_node != UINT32_MAX && unit(d.watch.glove_ref) == d.watch.glove && ptr(d.watch.glove + L_UNIT_WORLDS, &worlds) && worlds)
    out[n++] = (uint64_t)worlds + 64 * (uint64_t)d.watch.glove_node + 48;
  out[n++] = rig_hand;
  return n;
}
/* Round 74 (src/skin_patch.h): the world arrays of the reach's meshes, the rig's and its arm units' (the last draw's, every
 * unit proven again); the count, at most max. Game thread. */
unsigned tfp_arm_drive_skin_worlds(uint64_t *out, unsigned max) {
  unsigned n = 0;
  uintptr_t worlds;
  if (!max || !d.watch.rig || unit(d.watch.rig_ref) != d.watch.rig || !ptr(d.watch.rig + L_UNIT_WORLDS, &worlds) || !worlds) return 0;
  out[n++] = worlds;
  for (unsigned i = 0; i < d.watch.arms && n < max; ++i)
    if (unit(d.watch.arm_ref[i]) == d.watch.arm[i] && ptr(d.watch.arm[i] + L_UNIT_WORLDS, &worlds) && worlds) out[n++] = worlds;
  return n;
}
void tfp_arm_drive_set_plant_skin(bool on) { plant_skin.requested = on; }
void tfp_arm_drive_set_redress_skin(bool on) { plant_skin.redress = on; }
void tfp_arm_drive_set_fitted_plant(bool on) { fitted_plant = on; }
void tfp_arm_drive_set_fitted_reload_return(bool on) { fitted_reload_return = on; }
void tfp_arm_drive_set_fitted_reload_chain(bool on) { fitted_reload_chain = on; }
void tfp_arm_drive_set_cover_elbow(bool on) { cover_elbow = on; }
void tfp_arm_drive_set_fitted_skin(bool on, bool fit_in_socket) {
  plant_skin.fitted = on, plant_skin.fit_in_socket = fit_in_socket;
}
void tfp_arm_drive_set_skin_sink(uint64_t rig_worlds) { plant_skin.sink = rig_worlds; }
const TfpArmSkinFrame *tfp_arm_drive_skin_pose(void) {
  return plant_skin.frame.rig_worlds ? &plant_skin.frame : NULL;
}

/* The local binding whose arm pose is allowed onto this scene's jobs.
 * Sample after native animation and before the scene workers take the pose. */
uint64_t tfp_arm_drive_skin_scene(uint64_t world) {
  /* The snapshot's world owns the entity tables. The bound rig records
   * the engine scene whose workers will copy its skin matrices. */
  const bool supported = support_skin_published && !d.on && d.gik.alone && d.visible_hand && plant_skin.fitted;
  if (!d.has_host || !d.bound || d.units.world != world ||
      (!supported && (support_skin_published || !d.on || !d.plant.on)) || !plant_skin.requested || d.hold)
    return 0;
  TfpSnapshot scene;
  if (!tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &scene, NULL, 0) ||
      scene.camera_kind != 6 || !scene.safe || !scene.weapon_ready ||
      scene.reloading) return 0;
  if (scene.aiming || scene.shoulder_aim) {
    /* The first shoulder scene consumes the preceding hip draw before
     * the evaluated arm reaches the workers. Keep the preceding fitted grip on
     * its own rig for this handoff, including the support-hand-only pose. */
    if (!scene.shoulder_aim || scene.controller_active || !plant_skin.fitted ||
        !d.grip.ik.active || !plant_skin.frame.mesh[0].worlds) return 0;
  }
  return tfp_plant_skin_binding(scene.viewmodel, scene.weapon_unit);
}

/* This assembly is private to the game-thread pool submission callback. */
enum { CARRY_GRAPHS = TREE_UNITS + ARM_UNITS + 1, CARRY_NODES = CARRY_GRAPHS * TFP_SKIN_MAX_NODES,
       CARRY_MESSAGES = CARRY_GRAPHS * 8, CARRY_UNIT_GRAPH = 0x60 };
static TfpCarryAnchor carry_anchor;
static struct {
  TfpGraftMatrix native[CARRY_NODES], posed[CARRY_NODES];
  TfpCarryCopyGraph graphs[CARRY_GRAPHS], copies[CARRY_GRAPHS];
  uint32_t ids[CARRY_GRAPHS];
  const uint8_t *moves[CARRY_GRAPHS];
  uint8_t masks[CARRY_GRAPHS][TFP_SKIN_MAX_NODES], metadata[CARRY_GRAPHS][16];
  TfpCarryQueueMessage messages[CARRY_MESSAGES];
  TfpCarryQueueEdit edits[CARRY_MESSAGES];
  TfpCarryMissingNodes missing[CARRY_GRAPHS];
  unsigned count, nodes;
} carry_pool;

typedef struct {
  uintptr_t world;
  uint32_t rig, receiver, grip, original, body_node;
  TfpGraftMatrix pose;
} MagazineSeat;
typedef struct {
  uintptr_t world;
  uint64_t pickup_at;
  uint32_t rig, receiver, replacement;
  bool have_seat, reloading, chambered, scoped, started_scoped, finished;
} MagazineLift;
static bool magazine_lift_enabled;
static TfpCarryAddWorker magazine_add_worker;
static MagazineLift magazine_lift;
static MagazineSeat magazine_seat;
typedef struct {
  uintptr_t world, body, rig;
  uint32_t avatar, body_ref, weapon, rig_ref;
  uint64_t seen_at;
  unsigned passes;
  bool interrupted, prime_pending;
} ArmRedraw;
static ArmRedraw redraw_pose;
static uint32_t lift_queue_counts[TFP_LIFT_COUNT];
static const float magazine_wrist_contact[3] = {-.048748f,-.054618f,-.149569f};

const uint32_t *tfp_arm_drive_lift_queue_counts(void) {
  return lift_queue_counts;
}

void tfp_arm_drive_set_magazine_lift(bool enabled, TfpCarryAddWorker add_worker) {
  magazine_lift_enabled = enabled;
  magazine_add_worker = add_worker;
  magazine_lift = (MagazineLift){0};
  magazine_seat = (MagazineSeat){0};
  redraw_pose = (ArmRedraw){0};
}
static void reset_carry_pose(void) {
  carry_anchor = (TfpCarryAnchor){0};
  magazine_lift = (MagazineLift){0};
}
void tfp_arm_drive_reset_carry(void) {
  reset_carry_pose();
  magazine_seat = (MagazineSeat){0};
  redraw_pose = (ArmRedraw){0};
}

static bool carry_pool_graph(uintptr_t owner, const uint8_t *moves,
                             const TfpArmSkinMesh *skin, const TfpGraftMatrix *socket) {
  const unsigned index = carry_pool.count;
  TfpCarryCopyGraph graph;
  if (index == CARRY_GRAPHS || !rd(owner + CARRY_UNIT_GRAPH, &graph, sizeof graph) ||
      !graph.worlds || !graph.nodes || graph.nodes > TFP_SKIN_MAX_NODES ||
      graph.nodes > CARRY_NODES - carry_pool.nodes) return false;
  const TfpGraftMatrix *worlds = graph.worlds;
  TfpGraftMatrix *pose = carry_pool.native + carry_pool.nodes;
  for (uint32_t n = 0; n < graph.nodes; n += 128) {
    const uint32_t count = graph.nodes - n > 128 ? 128 : graph.nodes - n;
    if (!rd((uintptr_t)(worlds + n), pose + n, count * sizeof *pose)) return false;
  }
  if (skin && skin->pose.nodes) {
    if (!moves || !socket || skin->worlds != (uintptr_t)worlds || skin->pose.nodes != graph.nodes ||
        graph.nodes > TFP_SKIN_EARLY_NODES)
      return false;
    for (uint32_t n = 0; n < graph.nodes; ++n) {
      if (!skin->pose.mask[n]) continue;
      if (!moves[n]) return false;
      pose[n] = tfp_graft_product(&skin->pose.rel[n], socket);
    }
  }
  if (graph.update_data) {
    if (!rd((uintptr_t)graph.update_data, carry_pool.metadata[index], sizeof carry_pool.metadata[index])) return false;
    graph.update_data = carry_pool.metadata[index];
  }
  graph.worlds = pose;
  carry_pool.graphs[index] = graph;
  carry_pool.ids[index] = graph.id;
  carry_pool.moves[index] = moves;
  carry_pool.count++;
  carry_pool.nodes += graph.nodes;
  return true;
}

static bool carry_pool_arm_pieces(const Units *u, uintptr_t rig_worlds,
                                  const TfpArmSkinFrame *skin, const TfpGraftMatrix *socket) {
  uint32_t refs[ARM_UNITS];
  uint8_t layer[ARM_UNITS], slots[ARM_UNITS];
  unsigned count;
  if (!arm_rows(u, refs, layer, slots, &count)) return false;
  for (unsigned i = 0; i < count; ++i) {
    const uintptr_t piece = unit(refs[i]);
    uintptr_t parent, worlds, external, world, links;
    uint32_t nodes;
    if (!piece || !ptr(piece + L_UNIT_PARENT, &parent)) return false;
    const bool on_rig = parent == u->rig;
    const bool on_body = skin && skin->body == u->body_ref && parent == u->body;
    if (!on_rig && !on_body) continue;
    if (!ptr(piece + L_UNIT_EXTERNAL, &external) || !ptr(piece + L_UNIT_WORLDS, &worlds)) return false;
    if (on_rig && external != rig_worlds) continue;
    const TfpArmSkinMesh *prepared = NULL;
    if (skin)
      for (unsigned m = 1; m < TFP_ARM_SKIN_MESHES; ++m)
        if (skin->mesh[m].worlds == worlds) {
          prepared = &skin->mesh[m];
          break;
        }
    if (on_body && (!prepared || !prepared->pose.nodes || prepared->body_piece != refs[i])) continue;
    if (carry_pool.count == CARRY_GRAPHS || !ptr(piece + L_UNIT_WORLD, &world) || world != u->world ||
        !u32(piece + L_UNIT_NODES, &nodes) || !nodes || nodes > TFP_SKIN_MAX_NODES ||
        !ptr(piece + L_UNIT_LINKS, &links)) return false;
    uint8_t *mask = carry_pool.masks[carry_pool.count];
    if (on_body) {
      uintptr_t body_worlds;
      if (!ptr(u->body + L_UNIT_WORLDS, &body_worlds) || external != body_worlds ||
          prepared->body_links != links || prepared->body_node_count != nodes || nodes > TFP_SKIN_EARLY_NODES) return false;
      memcpy(mask, prepared->pose.mask, nodes);
    } else {
      uint32_t link[TFP_SKIN_MAX_NODES];
      if (!rd(links, link, nodes * sizeof *link)) return false;
      for (unsigned n = 0; n < nodes; ++n) {
        const unsigned kind = link[n] & 65535, parent_node = link[n] >> 16;
        if (kind == 1 && parent_node < n) mask[n] = mask[parent_node];
        else if (kind == 2 && parent_node < TFP_GRAFT_RIG_NODES) mask[n] = carry_pool.masks[0][parent_node];
        else if (!kind) mask[n] = 0;
        else return false;
      }
    }
    if (!carry_pool_graph(piece, mask, prepared, socket)) return false;
  }
  return true;
}

static void turn_magazine_about_contact(const TfpGraftMatrix *body, const TfpGraftMatrix *shown,
                                        const float pivot[3], const float offset[3], const float q[4],
                                        float weight, TfpGraftMatrix *shift) {
  TfpGraftMatrix turn;
  tfp_graft_axes(q, &turn);
  float rotated[3];
  tfp_graft_rotate(q, pivot, rotated);
  for (unsigned i = 0; i < 3; ++i)
    turn.values[12+i] = pivot[i] - rotated[i] + weight * offset[i];
  const TfpGraftMatrix posed = tfp_graft_product(&turn, shown);
  const TfpGraftMatrix identity = {.values = {[0]=1,[5]=1,[10]=1,[15]=1}};
  const TfpGraftMatrix inverse = tfp_graft_relative(&identity, body);
  *shift = tfp_graft_product(&inverse, &posed);
}

/* Rotate about the existing contact during pickup and taper to the authored seat. */
static void standard_magazine_grasp(const TfpGraftMatrix *body, const TfpGraftMatrix *seat,
                                    const float pivot[3], TfpGraftMatrix *shift) {
  const TfpGraftMatrix shown = tfp_graft_product(body, shift);
  const float distance = grip_gap(shown.values + 12, seat->values + 12);
  if (distance <= .015f) return;
  float weight = fminf(1.f, (distance - .015f) / .160f);
  weight *= weight * (3.f - 2.f * weight);
  /* Rotation vector (8.5, -1, 0) degrees in magazine space. */
  const float half_angle = .0746880613f * weight;
  const float sine = sinf(half_angle);
  const float q[4] = {.99315060f * sine, -.11684125f * sine, 0, cosf(half_angle)};
  const float offset[3] = {.001f, .002f, .0035f};
  turn_magazine_about_contact(body, &shown, pivot, offset, q, weight, shift);
}

/* The Penetrator's extended magazine has a different profile under the palm.
 * Fit the hip pickup in magazine space and remove the correction before entry. */
static void penetrator_magazine_grasp(const TfpGraftMatrix *body, const TfpGraftMatrix *seat,
                                      const float pivot[3], uint64_t pickup_elapsed_ms, TfpGraftMatrix *shift) {
  /* Preserve the initial pickup before easing the new angle into the carry. */
  if (pickup_elapsed_ms <= 90) return;
  const float pickup = fminf(1.f, (float)(pickup_elapsed_ms - 90) / 100.f);
  const TfpGraftMatrix shown = tfp_graft_product(body, shift);
  const float distance = grip_gap(shown.values + 12, seat->values + 12);
  if (distance <= .025f) return;
  float weight = fminf(1.f, (distance - .025f) / .130f);
  weight *= weight * (3.f - 2.f * weight);
  weight *= pickup * pickup * (3.f - 2.f * pickup);
  /* Rotation vector (9.3, -9, 3.5) degrees in magazine space. */
  const float half_angle = .116995657f * weight;
  const float sine = sinf(half_angle);
  const float q[4] = {.693682247f * sine, -.671305400f * sine, .261063211f * sine, cosf(half_angle)};
  const float offset[3] = {.0096f, .0015f, .0063f};
  turn_magazine_about_contact(body, &shown, pivot, offset, q, weight, shift);
}

/* Reconstruct the presented magazine from the evaluated body and wrist. */
static TfpGraftMatrix magazine_lift_pose(const TfpGraftMatrix *body, const TfpGraftMatrix *grip,
                                         const TfpGraftMatrix *wrist, float distance, uint64_t resource,
                                         uint32_t body_node, uint64_t now) {
  TfpGraftMatrix shift = {.values = {[0]=1,[5]=1,[10]=1,[15]=1}};
  float blend = fminf(1, fmaxf(0, (distance-.015f)/.095f));
  blend *= blend*(3-2*blend);
  if (blend == 0) return shift;
  float contact[3];
  memcpy(contact, magazine_wrist_contact, sizeof contact);
  if (body_node == 6 && magazine_lift.started_scoped && now >= magazine_lift.pickup_at) {
    /* Bring the near face to the fingers after scope release, then ease back to the grasp. */
    const float t = fminf(1.f, (float)(now - magazine_lift.pickup_at) / 120.f);
    contact[0] += .012f * (1.f - t) * (1.f - t) * (1.f + 2.f * t);
  }
  for (unsigned j=0;j<3;++j) {
    float at = body->values[12+j];
    for (unsigned i=0;i<3;++i) at += contact[i]*body->values[4*i+j];
    shift.values[12+j] = blend*(wrist->values[12+j]-at);
  }
  const TfpGraftMatrix seat = tfp_graft_product(&magazine_seat.pose, grip);
  if (resource == LIBERATOR_RESOURCE && body_node == 9)
    standard_magazine_grasp(body, &seat, contact, &shift);
  else if (resource == PENETRATOR_RESOURCE && body_node == 6 && !magazine_lift.started_scoped && now >= magazine_lift.pickup_at)
    penetrator_magazine_grasp(body, &seat, contact, now - magazine_lift.pickup_at, &shift);
  return shift;
}

static float penetrator_seating_weight(float magazine_distance, float wrist_distance) {
  if (!(magazine_distance < .125f && wrist_distance < .055f)) return 0;
  const float enter = fminf(1, (.125f - magazine_distance) / .095f);
  const float leave = fminf(1, (.055f - wrist_distance) / .033f);
  return enter*enter*(3-2*enter) * leave*leave*(3-2*leave);
}

static float reload_clearance_ramp(float distance, float travel) {
  const float t = fminf(1, fmaxf(0, distance / travel));
  return t*t*(3-2*t);
}

static float penetrator_release_weight(float magazine_distance, float wrist_distance) {
  return reload_clearance_ramp(.016f - magazine_distance, .010f) *
      reload_clearance_ramp(wrist_distance - .008f, .025f) *
      reload_clearance_ramp(.105f - wrist_distance, .048f);
}

static void clear_penetrator_seated_thumb(TfpGraftLocal *target, float weight) {
  if (weight == 0) return;
  /* Paired X/Y swing at the thumb base, with a small curl at each joint. */
  static const double axes[3][3] = {{.4472135955, -.894427191, 0}, {0, 0, 1}, {0, 0, 1}};
  static const double degrees[] = {10.06230590, -3.5, -2.5};
  for (unsigned i = 0; i < 3; ++i) {
    TfpGraftLocal *joint = &target[d.grip.fingers.joint[TFP_GF_THUMB][i]];
    const TfpGraftMatrix local = tfp_graft_local_matrix(joint);
    TfpOgFrame pose = tfp_og_frame(&local);
    double axis[3];
    for (unsigned j = 0; j < 3; ++j)
      axis[j] = axes[i][0]*pose.r[0][j] + axes[i][1]*pose.r[1][j] + axes[i][2]*pose.r[2][j];
    tfp_og_turn_rows(pose.r, axis, weight*degrees[i]*TFP_OG_PI/180);
    for (unsigned row = 0; row < 3; ++row)
      for (unsigned j = 0; j < 3; ++j) joint->basis[3*row+j] = (float)pose.r[row][j];
  }
}

/* Clear the palm during the final insertion and release the correction as the
 * support wrist leaves for the grip. The receiver and seat keep their pose. */
static void fit_penetrator_seating_wrist(const Units *u, bool reloading, const TfpGraftMatrix *rig_root, TfpGraftLocal *target) {
  if (!reloading || !d.vis.on || !d.grip.fingers.fitted_grasp || !magazine_lift_enabled ||
      !magazine_lift.reloading || !magazine_lift.chambered || magazine_lift.scoped ||
      magazine_lift.world != u->world || magazine_lift.rig != u->rig_ref || magazine_lift.receiver != u->weapon_ref ||
      !magazine_lift.replacement || magazine_seat.body_node != 6 || d.vis.grip_ref != magazine_seat.grip || d.now < magazine_lift.pickup_at ||
      d.now - magazine_lift.pickup_at > 1000 || !tfp_graft_rigid(rig_root)) return;
  uint64_t resource;
  const uintptr_t magazine = fp_unit_object(mem(), magazine_lift.replacement);
  uintptr_t parent, world;
  TfpGraftMatrix body, grip;
  if (!u->weapon_descriptor || !rd(u->weapon_descriptor, &resource, sizeof resource) ||
      resource != PENETRATOR_RESOURCE || !magazine || d.vis.grip_node != 8 ||
      !ptr(magazine + L_UNIT_PARENT, &parent) || parent != u->weapon ||
      !ptr(magazine + L_UNIT_WORLD, &world) || world != u->world ||
      !world_of(magazine, 6, &body) || !world_of(d.vis.grip, d.vis.grip_node, &grip)) return;
  const TfpGraftMatrix local_body = tfp_graft_relative(&body, &grip);
  const float approach = grip_gap(local_body.values + 12, magazine_seat.pose.values + 12);
  if (approach >= .125f) return;
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[TFP_OG_UPPER]),
      tfp_graft_local_matrix(&target[TFP_OG_FORE]), tfp_graft_local_matrix(&target[TFP_OG_HAND])};
  const TfpGraftMatrix wrist = reach_wrist(arm);
  const TfpGraftMatrix wrist_world = tfp_graft_product(&wrist, rig_root);
  const TfpGraftMatrix shift = magazine_lift_pose(&body, &grip, &wrist_world, approach, resource, 6, d.now);
  const TfpGraftMatrix shown = tfp_graft_product(&body, &shift);
  const TfpGraftMatrix magazine_in_rig = tfp_graft_relative(&shown, rig_root);
  const TfpGraftMatrix local_wrist = tfp_graft_relative(&wrist, &magazine_in_rig);
  if (!tfp_graft_rigid(&local_wrist)) return;
  const float wrist_distance = grip_gap(local_wrist.values + 12, magazine_wrist_contact);
  const float weight = penetrator_seating_weight(approach, wrist_distance);
  const float release = penetrator_release_weight(approach, wrist_distance);
  if (weight == 0 && release == 0) return;
  /* Rotation vector (1.5, 3.5, -7.5) degrees about the wrist in magazine space. */
  const float half_angle = .0734024564f * weight, sine = sinf(half_angle);
  const float q[4] = {.178331489f*sine, .416106809f*sine, -.891657448f*sine, cosf(half_angle)};
  TfpGraftMatrix turn;
  tfp_graft_axes(q, &turn);
  TfpGraftMatrix fitted = tfp_graft_product(&local_wrist, &turn);
  const float seated_wrist[] = {local_wrist.values[12] - .014f*weight, local_wrist.values[13],
      local_wrist.values[14] - .0035f*weight};
  if (release > 0) {
    /* Tilt the palm off the seated magazine while following the return to the foregrip.
     * The rotation vector (-1, 0, 4) is expressed in magazine space. */
    const float half_release = .0359808843f * release, release_sine = sinf(half_release);
    const float release_q[4] = {-.242535625f*release_sine, 0, .970142500f*release_sine, cosf(half_release)};
    tfp_graft_axes(release_q, &turn);
    fitted = tfp_graft_product(&fitted, &turn);
  }
  fitted.values[12] = seated_wrist[0] - .0085f*release;
  fitted.values[13] = seated_wrist[1] - .016f*release;
  fitted.values[14] = seated_wrist[2] - .015f*release;
  plant_arm_to_wrist(0, &fitted, &magazine_in_rig, target, -1, true, 0, NULL);
  static const float thumb_contact[] = {-.0625f, -.0538f, -.1518f};
  const float thumb_retreat = grip_gap(seated_wrist, thumb_contact);
  const float thumb = reload_clearance_ramp(.042f - approach, .033f) *
      reload_clearance_ramp(.048f - thumb_retreat, .034f);
  clear_penetrator_seated_thumb(target, thumb);
}

/* Presentation of the standard and extended Liberator magazines during reload.
 * Only the replacement's queued graph copy is posed. The original magazine
 * supplies the seat before the reload and retains its authored removal. The
 * seat is grip-relative and remains valid when the player changes aim. */
static TfpCarryTrialResult magazine_lift_pool(const Units *u, const TfpSnapshot *s, uint64_t now, TfpCarryIndexedWriter writer) {
  uint64_t resource;
  if (!u->weapon_descriptor || !rd(u->weapon_descriptor, &resource, sizeof resource) ||
      (resource != LIBERATOR_RESOURCE && resource != PENETRATOR_RESOURCE)) {
    magazine_lift = (MagazineLift){0};
    return TFP_CARRY_TRIAL_IDLE;
  }
  const bool scoped = s->aiming && s->controller_active;
  if (magazine_lift.world != u->world || magazine_lift.rig != u->rig_ref || magazine_lift.receiver != u->weapon_ref)
    magazine_lift = (MagazineLift){.world=u->world, .rig=u->rig_ref, .receiver=u->weapon_ref};
  if (!s->reloading) {
    magazine_lift.have_seat = false;
    magazine_lift.replacement = 0;
    magazine_lift.finished = false;
  } else if (!magazine_lift.reloading) {
    magazine_lift.chambered = reload_bolt_ammo(u, NULL) == RELOAD_AMMO_CHAMBERED;
    magazine_lift.started_scoped = scoped;
  } else if (scoped && !magazine_lift.scoped) {
    /* Entering native scope gives it the rest of this reload. */
    magazine_lift.finished = true;
  }
  magazine_lift.reloading = s->reloading;
  magazine_lift.scoped = scoped;
  if (s->reloading && (!magazine_lift.have_seat || !magazine_lift.chambered || magazine_lift.finished)) return TFP_CARRY_TRIAL_IDLE;
  Tree tree;
  if (!gun_tree(u, &tree)) return TFP_CARRY_TRIAL_IDLE;
  const Part *mag = NULL, *vertical = NULL;
  uint32_t body_node = 0;
  for (unsigned i = 1; i < tree.count; ++i) {
    const Part *part = &tree.units[i];
    uintptr_t names;
    uint32_t count, model, mesh, root;
    if (part->parent != u->weapon || !part_owner(u->world, part)) continue;
    if (standard_vertical_grip(part->object)) {
      if (vertical) return TFP_CARRY_TRIAL_IDLE;
      vertical = part;
      continue;
    }
    if (!u32(part->object + L_UNIT_NODES, &count) || count != 18 ||
        !ptr(part->object + L_UNIT_NAMES, &names) || !u32(names + 8, &model) ||
        !u32(names + 17*4, &mesh) || mesh != UINT32_C(0x2737dd24)) continue;
    /* The two 18-node models put the rigid magazine body on different
     * joints. Validate the named root before taking its world transform. */
    if (model == UINT32_C(0x81d6f519)) body_node = 9;
    else if (model == UINT32_C(0x04534db9)) body_node = 6;
    else continue;
    if (!u32(names + 4 * body_node, &root) || root != UINT32_C(0xbccf91e5) || mag)
      return TFP_CARRY_TRIAL_IDLE;
    mag = part;
  }
  TfpGraftMatrix body, grip;
  if (!vertical || !world_of(vertical->object, 8, &grip)) return TFP_CARRY_TRIAL_IDLE;
  if (!mag) {
    /* A reload can resume with a round in the chamber and no old
     * magazine on the receiver. Reuse this rifle and grip's seated pose. */
    uint32_t rounds;
    if (!s->reloading && magazine_seat.world == u->world && magazine_seat.rig == u->rig_ref
        && magazine_seat.receiver == u->weapon_ref && magazine_seat.grip == vertical->ref
        && reload_bolt_ammo(u, &rounds) == RELOAD_AMMO_CHAMBERED && rounds == 0)
      magazine_lift.have_seat = true;
    return TFP_CARRY_TRIAL_IDLE;
  }
  if (!world_of(mag->object, body_node, &body)) return TFP_CARRY_TRIAL_IDLE;
  const TfpGraftMatrix local = tfp_graft_relative(&body, &grip);
  if (!s->reloading) {
    magazine_seat = (MagazineSeat){.world=u->world, .rig=u->rig_ref, .receiver=u->weapon_ref,
        .grip=vertical->ref, .original=mag->ref, .body_node=body_node, .pose=local};
    magazine_lift.have_seat = true;
    return TFP_CARRY_TRIAL_IDLE;
  }
  if (vertical->ref != magazine_seat.grip || body_node != magazine_seat.body_node || mag->ref == magazine_seat.original)
    return TFP_CARRY_TRIAL_IDLE;
  /* Retain the seat for an early scope release. Once the replacement
   * appears in scope, keep the native pickup through seating. */
  if (scoped || (magazine_lift.replacement && mag->ref != magazine_lift.replacement)) {
    magazine_lift.finished = true;
    return TFP_CARRY_TRIAL_IDLE;
  }
  if (!magazine_lift.replacement) magazine_lift.pickup_at = now;
  magazine_lift.replacement = mag->ref;
  const float distance = grip_gap(local.values + 12, magazine_seat.pose.values + 12);
  TfpGraftMatrix wrist;
  uintptr_t scene;
  if (!world_of(u->rig, RIG_HAND, &wrist) || !ptr(u->world + TFP_SKIN_WORLD_SCENE, &scene)) {
    ++lift_queue_counts[TFP_LIFT_WRIST];
    return TFP_CARRY_TRIAL_REFUSED;
  }
  const TfpGraftMatrix shift = magazine_lift_pose(&body, &grip, &wrist, distance, resource, body_node, now);
  /* A moving magazine or receiver can have no type-2 message of its
   * own. The first-person rig is another producer for this exact local
   * assembly. Zero masks keep the receiver and rig palettes untouched. */
  static const uint8_t anchor_mask[TFP_SKIN_MAX_NODES] = {0};
  carry_pool.count = carry_pool.nodes = 0;
  if (!carry_pool_graph(mag->object, NULL, NULL, NULL) || carry_pool.nodes != 18 ||
      !carry_pool_graph(u->weapon, anchor_mask, NULL, NULL) ||
      !carry_pool_graph(u->rig, anchor_mask, NULL, NULL) ||
      !tfp_carry_prepare_graph_copies(carry_pool.graphs, carry_pool.ids, carry_pool.moves, 3, &shift,
                                     carry_pool.posed, CARRY_NODES, carry_pool.copies)) {
    ++lift_queue_counts[TFP_LIFT_COPY];
    return TFP_CARRY_TRIAL_REFUSED;
  }
  const TfpCarryQueueWork work = {.messages=carry_pool.messages, .edits=carry_pool.edits, .missing=carry_pool.missing,
                                  .message_capacity=CARRY_MESSAGES, .graph_capacity=3};
  TfpCarryQueueResult result = tfp_carry_update_pool_result((const TfpCarryNativeScene *)scene,
      carry_pool.copies, carry_pool.moves, 3, work, writer);
  if (result == TFP_QUEUE_NO_GRAPH)
    result = tfp_carry_submit_missing_magazine((const TfpCarryNativeScene *)scene, &carry_pool.copies[0], writer);
  if (result == TFP_QUEUE_NO_GRAPH && magazine_add_worker)
    result = tfp_carry_create_magazine_worker((const TfpCarryNativeScene *)scene, &carry_pool.copies[0],
                                              writer, magazine_add_worker);
  if (result == TFP_QUEUE_NO_GRAPH && hands.on) {
    /* The complete pool scan accepted every list. Record what was
     * available on this pass before the producer hands the pool over. */
    const TfpCarryNativePool *pool = ((const TfpCarryNativeScene *)scene)->pool;
    unsigned category = pool->queues ? TFP_LIFT_OTHER_WORKERS : TFP_LIFT_NO_WORKERS;
    for (uint16_t i = 0; i < pool->queues; ++i) {
      const TfpCarryNativeQueue *queue = tfp_carry_pool_queue(pool, i);
      if (queue->kind != 3) continue;
      unsigned found = queue->first.next ? TFP_LIFT_BUSY_SKIN_WORKER : TFP_LIFT_EMPTY_SKIN_WORKER;
      for (TfpCarryQueueLink *link = queue->first.next; link; link = link->next) {
        TfpSkinMessage skin;
        if (tfp_skin_message((uint8_t *)link, &skin)) {
          found = TFP_LIFT_SKIN_PACKET;
          break;
        }
      }
      if (found > category) category = found;
      if (found == TFP_LIFT_SKIN_PACKET) break;
    }
    ++lift_queue_counts[category];
    if (pool->first.first.next || pool->last.first.next) ++lift_queue_counts[TFP_LIFT_SERIAL];
  }
  ++lift_queue_counts[result];
  if (result != TFP_QUEUE_OK)
    return TFP_CARRY_TRIAL_REFUSED;
  magazine_lift.finished = distance < .012f;
  return TFP_CARRY_TRIAL_APPLIED;
}

/* A weapon change can publish a worn sleeve or glove before its rig.
 * Refresh both arms from the evaluated pose in the same skin batch. */
enum { REDRAW_LEFT_SHOULDER = 10, REDRAW_POOL_PASSES = 3, REDRAW_AVATAR_TIMEOUT_MS = 1500 };

static bool arm_redraw_continues(uintptr_t world, uint32_t avatar, uint32_t body_ref, uint64_t now) {
  return redraw_pose.weapon && redraw_pose.world == world &&
      redraw_pose.avatar == avatar && redraw_pose.body_ref == body_ref &&
      now >= redraw_pose.seen_at && now - redraw_pose.seen_at <= REDRAW_AVATAR_TIMEOUT_MS;
}

/* A cut before the sidearm draws can keep the same rifle binding. Use
 * the recorded transition to start its fitted reach on the return. */
static bool same_rifle_redraw_pending(const Units *u, uint64_t now) {
  return redraw_pose.interrupted && arm_redraw_continues(u->world, u->avatar, u->body_ref, now) &&
      redraw_pose.body == u->body && redraw_pose.rig == u->rig && redraw_pose.rig_ref == u->rig_ref &&
      redraw_pose.weapon == u->weapon_ref;
}

static void note_arm_draw_interruption(const TfpSnapshot *s, uintptr_t world, uint64_t now) {
  /* A quick return can leave the rig and come back to the same weapon
   * without a completed draw for the other one. */
  if (s->request_local && s->weapon_transition && s->viewmodel == redraw_pose.rig_ref &&
      arm_redraw_continues(world, s->avatar, s->body, now)) redraw_pose.interrupted = true;
}

static bool advance_arm_redraw(const Units *u, const TfpSnapshot *s, uint64_t now) {
  const bool continuing = arm_redraw_continues(u->world, s->avatar, s->body, now) && redraw_pose.body == u->body;
  const bool same_rig = redraw_pose.rig == u->rig && redraw_pose.rig_ref == u->rig_ref;
  if (!continuing || redraw_pose.weapon != u->weapon_ref || redraw_pose.interrupted) {
    redraw_pose.passes = continuing && (redraw_pose.weapon != u->weapon_ref || same_rig) ? REDRAW_POOL_PASSES : 0;
    redraw_pose.prime_pending = redraw_pose.passes && same_rig;
    redraw_pose.interrupted = false;
    redraw_pose.world = u->world;
    redraw_pose.body = u->body;
    redraw_pose.body_ref = u->body_ref;
    redraw_pose.avatar = u->avatar;
    redraw_pose.weapon = u->weapon_ref;
  }
  if (!same_rig) redraw_pose.prime_pending = false;
  redraw_pose.rig = u->rig;
  redraw_pose.rig_ref = u->rig_ref;
  redraw_pose.seen_at = now;
  /* Aiming still uses the evaluated pose. Reload has its own skin writes. */
  if (s->reloading || s->controller_active) redraw_pose.passes = 0, redraw_pose.prime_pending = false;
  if (!redraw_pose.passes) return false;
  --redraw_pose.passes;
  return true;
}

static bool redraw_arm_mask(const uint32_t *hierarchy, uint8_t *mask) {
  memset(mask, 0, TFP_GRAFT_RIG_NODES);
  mask[REDRAW_LEFT_SHOULDER] = 1;
  mask[RIG_RIGHT_SHOULDER] = 2;
  for (unsigned i = REDRAW_LEFT_SHOULDER + 1; i < TFP_GRAFT_RIG_NODES; ++i) {
    const unsigned link = hierarchy[i], parent = link >> 16;
    if (!mask[i] && (link & 65535) == 1 && parent < i) mask[i] = mask[parent];
  }
  return mask[RIG_ELBOW] == 1 && mask[RIG_HAND] == 1 &&
      mask[RIG_RIGHT_ELBOW] == 2 && mask[RIG_RIGHT_HAND] == 2 &&
      !mask[TFP_GRAFT_RIG_SOCKET] && !mask[TFP_GRAFT_RIG_EYE];
}

static void refresh_redrawn_arms(const Units *u, const TfpSnapshot *s, uint64_t now, TfpCarryIndexedWriter writer) {
  if (!advance_arm_redraw(u, s, now)) return;

  uintptr_t scene, rig_worlds, links, name_at;
  uint32_t hierarchy[TFP_GRAFT_RIG_NODES], names[TFP_GRAFT_RIG_NODES];
  uint8_t *const mask = carry_pool.masks[0];
  if (!ptr(u->world + TFP_SKIN_WORLD_SCENE, &scene) ||
      !ptr(u->rig + L_UNIT_WORLDS, &rig_worlds) || !ptr(u->rig + L_UNIT_LINKS, &links) ||
      !rd(links, hierarchy, sizeof hierarchy) || !ptr(u->rig + L_UNIT_NAMES, &name_at) || !rd(name_at, names, sizeof names) ||
      names[REDRAW_LEFT_SHOULDER] != TFP_GRAFT_NAME_L_SHOULDER || names[RIG_HAND] != TFP_GRAFT_NAME_L_HAND ||
      names[RIG_RIGHT_SHOULDER] != TFP_GRAFT_NAME_R_SHOULDER || names[RIG_RIGHT_HAND] != TFP_GRAFT_NAME_R_HAND ||
      !redraw_arm_mask(hierarchy, mask)) return;
  static const TfpGraftMatrix identity = {.values = {[0]=1,[5]=1,[10]=1,[15]=1}};
  carry_pool.count = carry_pool.nodes = 0;
  if (!carry_pool_graph(u->rig, mask, NULL, NULL) || carry_pool.nodes != TFP_GRAFT_RIG_NODES ||
      !carry_pool_arm_pieces(u, rig_worlds, NULL, NULL) ||
      !tfp_carry_prepare_graph_copies(carry_pool.graphs, carry_pool.ids, carry_pool.moves, carry_pool.count,
                                     &identity, carry_pool.posed, CARRY_NODES, carry_pool.copies)) return;

  /* A worn piece may have a skin packet before its rig. Use that scene
   * packet as the worker anchor for the missing arm nodes. */
  const TfpCarryQueueWork work = {.messages=carry_pool.messages, .edits=carry_pool.edits, .missing=carry_pool.missing,
      .message_capacity=CARRY_MESSAGES, .graph_capacity=CARRY_GRAPHS};
  const TfpCarryNativeScene *native = (const TfpCarryNativeScene *)scene;
  const TfpCarryQueueResult result = tfp_carry_update_pool_result(native, carry_pool.copies,
      carry_pool.moves, carry_pool.count, work, writer);
  if (redraw_pose.prime_pending && result == TFP_QUEUE_NO_GRAPH) {
    /* The rig already belongs to this avatar. Publish its arm poses
     * on the earlier draw, before its next ordinary skin packet arrives. */
    redraw_pose.prime_pending = false;
    if (tfp_carry_submit_missing_graphs(native, carry_pool.copies, carry_pool.moves, carry_pool.count, writer)
        == TFP_QUEUE_NO_GRAPH)
      tfp_carry_create_skin_worker(native, carry_pool.copies, carry_pool.moves, carry_pool.count, writer, magazine_add_worker);
  } else if (result != TFP_QUEUE_NO_GRAPH) {
    redraw_pose.prime_pending = false;
  }
}

TfpCarryTrialResult tfp_arm_drive_carry_pool(uintptr_t world, uint64_t now, TfpCarryIndexedWriter writer,
                                           const TfpArmSkinFrame *prepared_skin) {
  uintptr_t main_world;
  if (!d.has_host || !world || !writer) return TFP_CARRY_TRIAL_IDLE;
  if (!ptr(mem()->game + B_GAME_MAIN_WORLD, &main_world)) return TFP_CARRY_TRIAL_REFUSED;
  /* The secondary world also reaches render preparation. Only the primary
   * world's local player can advance or clear the anchor. */
  if (world != main_world) return TFP_CARRY_TRIAL_IDLE;
  if (magazine_seat.world != world) magazine_seat = (MagazineSeat){0};

  TfpSnapshot s;
  Units u;
  uintptr_t scene, links, rig_worlds;
  uint32_t rig_links[TFP_GRAFT_RIG_NODES];
  unsigned view;
  const bool has_snapshot = tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &s, NULL, 0);
  /* The verified vault request still draws this rig. Let go of the
   * correction over the handoff while the local weapon remains proven. */
  const bool vault = has_snapshot && vault_action_mask(&s) == 0x20;
  const bool bound = has_snapshot && (s.safe || vault) && s.request_local && s.camera_kind == 6 && !s.seated &&
                     prove(world, &s, false, &u) == TFP_ARM_NONE;
  if (magazine_lift_enabled) {
    if (bound && s.safe) refresh_redrawn_arms(&u, &s, now, writer);
    else if (redraw_pose.weapon &&
             (has_snapshot || tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0)))
      note_arm_draw_interruption(&s, world, now);
  }
  if (!bound || s.weapon_transition) {
    reset_carry_pose();
    return TFP_CARRY_TRIAL_IDLE;
  }
  if (magazine_lift_enabled) return magazine_lift_pool(&u, &s, now, writer);
  TfpGraftMatrix view_pose, placement;
  if (!ptr(world + TFP_SKIN_WORLD_SCENE, &scene) || !ptr(u.rig + L_UNIT_LINKS, &links) ||
      !rd(links, rig_links, sizeof rig_links) || !tfp_graft_view_node(rig_links, &view) ||
      !ptr(u.rig + L_UNIT_WORLDS, &rig_worlds) || !tfp_carry_rig_mask(rig_links, carry_pool.masks[0]) ||
      !world_of(u.rig, view, &view_pose) || !world_of(u.rig, rig_links[TFP_GRAFT_RIG_ROOT] >> 16, &placement))
    return TFP_CARRY_TRIAL_REFUSED;

  const bool native_posture = (s.flags[9] & 0x60) != 0; /* crouch, slide, prone or dive */
  const bool same_drive = d.owned && d.own_rig == u.rig && d.own_world == world;
  const bool evaluated_action = same_drive && ((d.owned & VAULT_ROOT_BIT) || (d.on && d.plant.melee.written));
  const bool action = !s.weapon_ready || s.reloading || s.aiming || s.shoulder_aim || d.hold || d.fire || d.sprinting ||
                      native_posture || vault || native_melee_recent(&u, now) || evaluated_action ||
                      (d.plant.stance && d.plant.stance != TFP_ARM_REST_STAND);
  const TfpCarryBinding binding = {scene, u.rig_ref, u.weapon_ref};
  TfpCarryAnchor next = carry_anchor;
  TfpGraftMatrix transform;
  if (!tfp_carry_anchor_update(&next, binding, (double)now, action ? TFP_CARRY_RELOAD : TFP_CARRY_STANDING,
                               &view_pose, &placement, &transform)) {
    carry_anchor = next;
    return TFP_CARRY_TRIAL_IDLE;
  }
  Tree tree;
  TfpGraftMatrix socket;
  if (prepared_skin &&
      (prepared_skin->rig_worlds != rig_worlds || prepared_skin->binding != tfp_plant_skin_binding(u.rig_ref, u.weapon_ref) ||
       !world_of(u.rig, TFP_GRAFT_RIG_SOCKET, &socket))) return TFP_CARRY_TRIAL_REFUSED;
  carry_pool.count = carry_pool.nodes = 0;
  if (!gun_tree(&u, &tree) ||
      !carry_pool_graph(u.rig, carry_pool.masks[0], prepared_skin ? &prepared_skin->mesh[0] : NULL, &socket))
    return TFP_CARRY_TRIAL_REFUSED;
  for (unsigned i = 0; i < tree.count; ++i)
    if (!part_owner(world, &tree.units[i]) || !carry_pool_graph(tree.units[i].object, NULL, NULL, NULL))
      return TFP_CARRY_TRIAL_REFUSED;
  const TfpCarryQueueWork work = {.messages = carry_pool.messages, .edits = carry_pool.edits,
                                 .missing = carry_pool.missing, .message_capacity = CARRY_MESSAGES,
                                 .graph_capacity = CARRY_GRAPHS, .required_graphs = 2}; /* native rig and receiver */
  if (!carry_pool_arm_pieces(&u, rig_worlds, prepared_skin, &socket) ||
      !tfp_carry_prepare_graph_copies(carry_pool.graphs, carry_pool.ids, carry_pool.moves, carry_pool.count,
                                     &transform, carry_pool.posed, CARRY_NODES, carry_pool.copies) ||
      !tfp_carry_update_pool((const TfpCarryNativeScene *)scene, carry_pool.copies, carry_pool.moves,
                             carry_pool.count, work, writer)) return TFP_CARRY_TRIAL_REFUSED;
  carry_anchor = next;
  return TFP_CARRY_TRIAL_APPLIED;
}

bool tfp_arm_drive_body_skin_scene(uint64_t world, uint64_t binding, uint64_t rig_worlds,
                                  uint32_t ref, const TfpArmSkinMesh *meshes) {
  TfpSnapshot s;
  if (!plant_skin.redress || !d.on || !d.bound || d.hold ||
      !tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &s, NULL, 0) || s.body != ref ||
      s.camera_kind != 6 || !s.safe || !s.weapon_ready ||
      tfp_plant_skin_binding(s.viewmodel, s.weapon_unit) != binding) return false;
  const uintptr_t rig = unit(s.viewmodel);
  const uintptr_t body = unit(ref);
  const Units owner = {.avatar_owner = s.avatar_owner, .avatar_index = s.avatar_index};
  uintptr_t matrices, body_world, rig_world, rig_matrices;
  uint32_t refs[ARM_UNITS];
  uint8_t layers[ARM_UNITS], slots[ARM_UNITS];
  unsigned count;
  if (!rig || !ptr(rig + L_UNIT_WORLD, &rig_world) || rig_world != world ||
      !ptr(rig + L_UNIT_WORLDS, &rig_matrices) || rig_matrices != rig_worlds ||
      !body || !ptr(body + L_UNIT_WORLD, &body_world) || body_world != world ||
      !ptr(body + L_UNIT_WORLDS, &matrices) || !arm_rows(&owner, refs, layers, slots, &count)) return false;
  for (unsigned i = 1; i < TFP_ARM_SKIN_MESHES; ++i) {
    const TfpArmSkinMesh *mesh = &meshes[i];
    if (!mesh->body_piece) continue;
    bool worn = false;
    for (unsigned j = 0; j < count; ++j) worn |= refs[j] == mesh->body_piece;
    const uintptr_t object = worn ? unit(mesh->body_piece) : 0;
    uintptr_t parent, unit_world, external, worlds, links;
    uint32_t nodes;
    if (!object || !ptr(object + L_UNIT_PARENT, &parent) || parent != body ||
        !ptr(object + L_UNIT_WORLD, &unit_world) || unit_world != world ||
        !ptr(object + L_UNIT_EXTERNAL, &external) || external != matrices ||
        !ptr(object + L_UNIT_WORLDS, &worlds) || worlds != mesh->worlds ||
        !ptr(object + L_UNIT_LINKS, &links) || links != mesh->body_links ||
        !u32(object + L_UNIT_NODES, &nodes) || nodes != mesh->body_node_count) return false;
  }
  return true;
}
/* ---- round 82: the private arms (src/private_arms.h; arm_drive.h tfp_arm_drive_private_frame) ---- */
static struct { uint32_t ref; TfpArmPrivateStats st; } pv;
void tfp_arm_drive_set_private(uint32_t ref) { pv.ref = ref; }
uint64_t tfp_arm_drive_private_worlds(void) {
  const uintptr_t mine = pv.ref ? unit(pv.ref) : 0;
  uintptr_t worlds = 0;
  return mine && ptr(mine + L_UNIT_WORLDS, &worlds) ? (uint64_t)worlds : 0;
}
void tfp_arm_drive_private_take(TfpArmPrivateStats *out) {
  *out = pv.st;
  const bool followed = pv.st.followed;
  memset(&pv.st, 0, sizeof pv.st);
  pv.st.followed = followed;
}
void tfp_arm_drive_private_frame(uint64_t world) {
  static TfpSnapshot s;
  static TfpGraftMatrix rig_worlds[TFP_GRAFT_RIG_NODES], mine_worlds[TFP_GRAFT_RIG_NODES];
  static TfpGraftLocal own[TFP_GRAFT_RIG_NODES], want[TFP_GRAFT_RIG_NODES];
  static uint32_t links[TFP_GRAFT_RIG_NODES];
  bool changed[TFP_GRAFT_RIG_NODES];
  TfpArmPrivateStats *t = &pv.st;
  if (!pv.ref || !d.has_host) return;
  t->calls++, t->followed = false;
  if (!tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0)) { t->no_rig++; return; }
  const uintptr_t rig = unit(s.viewmodel), mine = unit(pv.ref);
  uintptr_t rig_world, mine_world, at, parent = 1, mine_locals;
  uint32_t rig_nodes = 0, mine_nodes = 0;
  uint8_t rig_resource[8], mine_resource[8];
  if (!rig) { t->no_rig++; return; }
  if (!mine) { t->dead++; return; }
  if (!ptr(rig + L_UNIT_WORLD, &rig_world) || rig_world != world || !ptr(mine + L_UNIT_WORLD, &mine_world) || mine_world != world) { t->other_world++; return; }
  if (!u32(rig + L_UNIT_NODES, &rig_nodes) || rig_nodes != TFP_GRAFT_RIG_NODES || !u32(mine + L_UNIT_NODES, &mine_nodes) || mine_nodes != TFP_GRAFT_RIG_NODES ||
      !rd(rig + L_UNIT_RESOURCE, rig_resource, 8) || !rd(mine + L_UNIT_RESOURCE, mine_resource, 8) || memcmp(rig_resource, mine_resource, 8) ||
      !rd(mine + L_UNIT_PARENT, &parent, sizeof parent) || parent) { t->bind++; return; }
  if (!ptr(rig + L_UNIT_WORLDS, &at) || !rd(at, rig_worlds, sizeof rig_worlds) || !ptr(mine + L_UNIT_LINKS, &at) || !rd(at, links, sizeof links) ||
      !ptr(mine + L_UNIT_LOCALS, &mine_locals) || !rd(mine_locals, own, sizeof own)) { t->bind++; return; }
  Api a;
  const int n = tfp_private_arms_locals(rig_worlds, links, TFP_GRAFT_RIG_NODES, own, want, changed);
  if (n < 0 || !api(&a)) { t->refused++; return; }
  for (unsigned i = 0; i < TFP_GRAFT_RIG_NODES; ++i)
    if (changed[i] && !d.host.set_local(d.host.user, a.set_local, pv.ref, i, &want[i])) { t->faults++; return; }
  if (!update(&a, world, pv.ref)) { t->faults++; return; }
  float degrees = 0, m = 0;
  if (ptr(mine + L_UNIT_WORLDS, &at) && rd(at, mine_worlds, sizeof mine_worlds)) m = tfp_private_arms_gap(mine_worlds, rig_worlds, TFP_GRAFT_RIG_NODES, &degrees);
  else m = INFINITY;
  if (m > t->gap_m) t->gap_m = m;
  if (degrees > t->gap_degrees) t->gap_degrees = degrees;
  t->frames++, t->written += (uint64_t)n, t->native += s.camera_kind == 6, t->followed = true;
}
unsigned tfp_arm_drive_private_source(uint32_t *rig, unsigned *camera_kind, uint32_t *arms, unsigned max) {
  static TfpSnapshot s;
  unsigned n = 0;
  uintptr_t rig_worlds;
  *rig = 0, *camera_kind = 0;
  if (!d.has_host || !tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0)) return 0;
  const uintptr_t object = unit(s.viewmodel);
  if (!object || !ptr(object + L_UNIT_WORLDS, &rig_worlds)) return 0;
  *rig = s.viewmodel, *camera_kind = s.camera_kind;
  for (unsigned i = 0; i < d.arm_count && n < max; ++i) { /* the binding's arm units that hang on this rig node to node (vis_arms) */
    const uintptr_t arm = unit(d.arms[i]);
    uintptr_t parent, external;
    if (arm && ptr(arm + L_UNIT_PARENT, &parent) && parent == object && ptr(arm + L_UNIT_EXTERNAL, &external) && external == rig_worlds) arms[n++] = d.arms[i];
  }
  return n;
}
/* Arm shadows (src/arm_shadow.h): the pieces, the body, their shadow bits. */
static bool shadow_masks(uintptr_t object, bool *casts) { /* unit +0xC8 mesh count, +0xD0 mesh array (16 a row), mesh +0xDC pass mask */
  uint32_t count;
  uintptr_t array;
  *casts = false;
  if (!u32(object + 0xc8, &count) || count > 512 || !ptr(object + 0xd0, &array) || (count && !array)) return false;
  for (uint32_t i = 0; i < count && !*casts; ++i) {
    uintptr_t mesh;
    uint8_t mask;
    if (!ptr(array + 16 * (uintptr_t)i, &mesh) || !mesh || !rd(mesh + 0xdc, &mask, 1)) return false;
    *casts = tfp_arm_shadow_casts(&mask, 1);
  }
  return true;
}
bool tfp_arm_drive_shadow_scene(TfpArmShadowScene *out) {
  static TfpSnapshot s;
  memset(out, 0, sizeof *out);
  if (!d.has_host || !tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0)) return false;
  const uintptr_t body = unit(s.body);
  uintptr_t world, body_worlds;
  if (!body || !ptr(body + L_UNIT_WORLD, &world) || !ptr(body + L_UNIT_WORLDS, &body_worlds) || !shadow_masks(body, &out->body_casts))
    return false;
  out->body = s.body, out->rig = s.viewmodel, out->camera_kind = s.camera_kind, out->seated = s.seated, out->world = world;
  const Units owner = {.avatar_owner = s.avatar_owner, .avatar_index = s.avatar_index};
  uint32_t refs[ARM_UNITS];
  uint8_t layers[ARM_UNITS], slots[ARM_UNITS];
  unsigned count = 0;
  if (!arm_rows(&owner, refs, layers, slots, &count)) return false;
  for (unsigned i = 0; i < count && out->count < 6; ++i) {
    TfpArmShadowPiece *piece = &out->pieces[out->count++];
    piece->ref = refs[i];
    const uintptr_t object = unit(refs[i]);
    uintptr_t piece_world, parent, external;
    if (!object || !ptr(object + L_UNIT_WORLD, &piece_world) || piece_world != world || !ptr(object + L_UNIT_PARENT, &parent) ||
        !ptr(object + L_UNIT_EXTERNAL, &external) || !u32(object + L_UNIT_NODES, &piece->nodes) || !shadow_masks(object, &piece->casts))
      continue;
    piece->alive = true;
    piece->on_body = parent == body && external == body_worlds;
  }
  return true;
}
static bool shadow_names(uintptr_t object, uint32_t *names, unsigned max, unsigned *n) {
  uint32_t count;
  uintptr_t at;
  if (!object || !u32(object + L_UNIT_NODES, &count) || !count || count > max || !ptr(object + L_UNIT_NAMES, &at) ||
      !rd(at, names, count * sizeof *names)) return false;
  *n = count;
  return true;
}
bool tfp_arm_drive_shadow_map(uint32_t piece, uint32_t body, int16_t *map, unsigned max, unsigned *nodes, unsigned *linked, unsigned *missing) {
  static uint32_t links[TFP_ARM_SHADOW_MAX_NODES], mount_names[512], body_names[512];
  unsigned n, mount_n, body_n;
  const uintptr_t object = unit(piece);
  uintptr_t mount, at;
  if (!d.has_host || !object || !ptr(object + L_UNIT_PARENT, &mount) || !mount || !u32(object + L_UNIT_NODES, &n) || !n ||
      n > TFP_ARM_SHADOW_MAX_NODES || n > max || !ptr(object + L_UNIT_LINKS, &at) || !rd(at, links, n * sizeof *links) ||
      !shadow_names(mount, mount_names, 512, &mount_n) || !shadow_names(unit(body), body_names, 512, &body_n))
    return false;
  const TfpArmShadowMap m = tfp_arm_shadow_map(links, n, mount_names, mount_n, body_names, body_n, map);
  *nodes = n, *linked = m.linked, *missing = m.missing;
  return true;
}
bool tfp_arm_drive_shadow_passes(uint32_t copy, bool *drawn, bool *casts) {
  const uintptr_t object = unit(copy);
  uint32_t count;
  uintptr_t array;
  *drawn = *casts = false;
  if (!d.has_host || !object || !u32(object + 0xc8, &count) || !count || count > 512 || !ptr(object + 0xd0, &array) || !array) return false;
  for (uint32_t i = 0; i < count; ++i) {
    uintptr_t mesh;
    uint8_t mask;
    if (!ptr(array + 16 * (uintptr_t)i, &mesh) || !mesh || !rd(mesh + 0xdc, &mask, 1)) return false;
    *drawn = *drawn || (mask & 1u), *casts = *casts || (mask & 2u);
  }
  return true;
}
bool tfp_arm_drive_shadow_twin(uint32_t copy, uint32_t piece) {
  static uint32_t a[TFP_ARM_SHADOW_MAX_NODES], b[TFP_ARM_SHADOW_MAX_NODES];
  unsigned na, nb;
  return d.has_host && copy != piece && shadow_names(unit(copy), a, TFP_ARM_SHADOW_MAX_NODES, &na) &&
         shadow_names(unit(piece), b, TFP_ARM_SHADOW_MAX_NODES, &nb) && na == nb && !memcmp(a, b, na * sizeof *a);
}
bool tfp_arm_drive_shadow_copy(uint32_t copy, uint32_t ref_body, const int16_t *map, unsigned nodes, bool *on_body, float *gap) {
  static TfpGraftMatrix copy_worlds[TFP_ARM_SHADOW_MAX_NODES], body_worlds[512];
  const uintptr_t object = unit(copy), body = unit(ref_body);
  uintptr_t parent, external, worlds, matrices;
  uint32_t n, body_n;
  *on_body = false, *gap = -1;
  if (!d.has_host || !object || !body || !ptr(object + L_UNIT_PARENT, &parent) || !ptr(object + L_UNIT_EXTERNAL, &external) ||
      !ptr(body + L_UNIT_WORLDS, &matrices) || !u32(object + L_UNIT_NODES, &n) || !u32(body + L_UNIT_NODES, &body_n))
    return false;
  *on_body = parent == body && external == matrices;
  if (*on_body && map && n == nodes && n <= TFP_ARM_SHADOW_MAX_NODES && body_n && body_n <= 512 && ptr(object + L_UNIT_WORLDS, &worlds) &&
      rd(worlds, copy_worlds, n * sizeof *copy_worlds) && rd(matrices, body_worlds, body_n * sizeof *body_worlds))
    *gap = tfp_arm_shadow_gap(copy_worlds, body_worlds, map, n, body_n);
  return true;
}
bool tfp_arm_drive_keep_written(void) {
  const bool keep = d.reach_keep && d.owned && d.own_reach && !(d.owned & VAULT_ROOT_BIT);
  d.reach_kept += keep;
  return keep;
}
uint64_t tfp_arm_drive_kept_take(void) {
  const uint64_t n = d.reach_kept;
  d.reach_kept = 0;
  return n;
}
void tfp_arm_drive_set_reach_shoulder(const double *eye) {
  d.grip.anchor_on = eye != NULL;
  d.grip.has_receiver_shoulder = false;
  if (eye) memcpy(d.grip.anchor_eye, eye, sizeof d.grip.anchor_eye);
}
void tfp_arm_drive_set_support_hand(const double offset[6]) {
  d.sh.any = false;
  for (int i = 0; i < 6; i++) {
    d.sh.off[i] = offset && isfinite(offset[i]) ? offset[i] : 0;
    d.sh.any = d.sh.any || d.sh.off[i] != 0;
  }
}
void tfp_arm_drive_set_grip_pose(const TfpGripPose *pose) {
  if (pose) d.grip.pose = *pose;
  d.grip.pose_on = pose != NULL, d.grip.has_k = false, d.grip.has_hold = false;
  d.grip.has_held_fingers = false;
}
void tfp_arm_drive_grip_take(TfpArmDriveGrip *out) {
  *out = d.grip.seen;
  const TfpArmDriveGrip keep = d.grip.seen;
  memset(&d.grip.seen, 0, sizeof d.grip.seen);
  /* the last frame's state stays for the next line */
  d.grip.seen.state = keep.state, d.grip.seen.nodes = keep.nodes, d.grip.seen.units = keep.units, d.grip.seen.found = keep.found;
  d.grip.seen.attachment = keep.attachment, d.grip.seen.body_m = keep.body_m, d.grip.seen.weight = keep.weight;
  d.grip.seen.tree_units = keep.tree_units, d.grip.seen.listed = keep.listed, memcpy(d.grip.seen.unit, keep.unit, sizeof keep.unit);
  d.grip.seen.gate_unit = keep.gate_unit, d.grip.seen.gate_node = keep.gate_node;
  d.grip.seen.target_unit = keep.target_unit, d.grip.seen.target_node = keep.target_node;
  d.grip.seen.gate = keep.gate, d.grip.seen.gun_mps = keep.gun_mps;
  d.grip.seen.ik_on = keep.ik_on, d.grip.seen.ik_why = keep.ik_why, d.grip.seen.ik_share = keep.ik_share, d.grip.seen.ik_m = keep.ik_m;
}
/* Round 38b: the gate's words, "held, the body's hand with the gun (0.092 m from the nearest grip node, 0.02 m/s against
 * the gun)"; then the takes and let-gos since the last line. */
static void gate_part(char *out, size_t size, const TfpArmDriveGrip *g) {
  char mps[24];
  if (g->gun_mps < 0) snprintf(mps, sizeof mps, "speed not known");
  else snprintf(mps, sizeof mps, "%.2f m/s", (double)g->gun_mps);
  const double m = g->body_m;
  int at;
  switch (g->gate) {
  case TFP_ARM_GATE_ON_NODE: at = snprintf(out, size, "held, the body's hand on a grip node (%.3f m, %s against the gun)", m, mps); break;
  case TFP_ARM_GATE_WITH_GUN: at = snprintf(out, size, "held, the body's hand with the gun (%.3f m from the nearest grip node, %s against the gun)", m, mps); break;
  case TFP_ARM_GATE_SETTLING: at = snprintf(out, size, "not held yet, the body's hand by the grip and settling (%.3f m, %s)", m, mps); break;
  case TFP_ARM_GATE_NOT_AT_REST:
    at = snprintf(out, size, "not held, the body's hand by the grip but not where it rests on this gun (%.3f m, %s)", m, mps);
    break;
  case TFP_ARM_GATE_MOVING: at = snprintf(out, size, "not held, the body's hand by the grip but moving (%.3f m, %s against the gun)", m, mps); break;
  case TFP_ARM_GATE_FAR: at = snprintf(out, size, "not held, the body's hand %.3f m from the nearest grip node (%s)", m, mps); break;
  case TFP_ARM_GATE_FAST: at = snprintf(out, size, "let go, the body's hand moving fast against the gun (%.3f m, %s)", m, mps); break;
  case TFP_ARM_GATE_ACTION: at = snprintf(out, size, "not held, the game's action (a reload it flags, or a hold)"); break;
  case TFP_ARM_GATE_RIG_ON: at = snprintf(out, size, "held, the first-person hand is with the gun (body hand %.3f m from the selected grip)", m); break;
  case TFP_ARM_GATE_RIG_AWAY: at = snprintf(out, size, "not held, the first-person hand moved away from the grip and IK target"); break;
  default: at = snprintf(out, size, "not asked"); break;
  }
  if (at > 0 && (size_t)at < size)
    snprintf(out + at, size - (size_t)at, "; taken %u, let go %u far, %u fast, %u for an action; most %.2f m/s held", (unsigned)g->taken,
             (unsigned)g->let_far, (unsigned)g->let_fast, (unsigned)g->let_action, (double)g->most_held_mps);
}
const char *tfp_arm_drive_grip_state_name(uint32_t state) {
  static const char *const names[TFP_ARM_GRIPS] = {
      "switched off", "a handgun: held in one hand", "aiming: the game's own aim pose holds the gun", "no gun on the rig",
      "no grip node on the gun's units", "the gun's units could not be read in the socket's frame", ("the body's left hand is on no grip (a reload, "
      "or not with the gun: the gate says why)"), "the reach wrote the rig's hand on the grip", "easing", "the grip is out of the arm's reach or too far from the drawn hand",
      "the arm's pose was not usable"};
  return state < TFP_ARM_GRIPS ? names[state] : "?";
}
const char *tfp_arm_drive_grip_line(const TfpArmDriveGrip *g) {
  static char line[720];
  char where[160];
  if (g->found)
    snprintf(where, sizeof where, "%s grip node (%u grip nodes on %u of the gun's units), the body's hand %.3f m from %s", g->attachment ? "an attachment's" : "the gun's own",
             (unsigned)g->nodes, (unsigned)g->units, (double)g->body_m, g->target_unit != g->gate_unit && !g->gate_unit ? "the gun's own" : "it");
  else if (g->nodes) snprintf(where, sizeof where, "%u grip nodes on %u of the gun's units, the body's hand %.3f m from the nearest", (unsigned)g->nodes, (unsigned)g->units, (double)g->body_m);
  else snprintf(where, sizeof where, "no grip node");
  snprintf(line, sizeof line, "%u frames, %u held: %s; %s; hand %.3f m from the grip (most %.3f while held), largest joint step %.1f degrees (allowed %.1f), weight %.2f; "
           "reach %.2f of the arm (most %.2f), shoulder forward %.3f m (most %.3f), held step %.1f degrees, the body's arm turned %.1f degrees, %u frames cut, "
           "not taken: %u out of reach, %u too far",
           (unsigned)g->frames, (unsigned)g->held, tfp_arm_drive_grip_state_name(g->state), where, (double)g->to_m, (double)g->most_to_m, (double)g->step_degrees,
           (double)g->limit_degrees, (double)g->weight, (double)g->reach, (double)g->most_reach, (double)g->shoulder_m, (double)g->most_shoulder_m,
           (double)g->held_step_degrees, (double)g->body_degrees, (unsigned)g->cut, (unsigned)g->out_of_reach, (unsigned)g->too_far);
  return line;
}
const char *tfp_arm_drive_grip_gate_line(const TfpArmDriveGrip *g) {
  static char line[400];
  gate_part(line, sizeof line, g);
  return line;
}
static void drawn_part(char *out, size_t size, const char *when, const TfpArmDriveDrawn *b) {
  if (!b->frames) { snprintf(out, size, "%s: not measured", when); return; }
  /* the last frame's numbers; in brackets the worst of the held frames, when there were any */
  char most[3][32] = {"", "", ""}, curl[72], own[48];
  if (b->held) {
    snprintf(most[0], sizeof most[0], " (most %.3f)", (double)b->most_m), snprintf(most[1], sizeof most[1], " (most %.1f)", (double)b->most_turn);
    snprintf(most[2], sizeof most[2], " (most %.3f)", (double)b->most_palm_m);
  }
  if (b->curl < 0) snprintf(curl, sizeof curl, "fingers not read");
  else if (b->held) snprintf(curl, sizeof curl, "fingers curled %.1f degrees (least %.1f)", (double)b->curl, (double)b->least_curl);
  else snprintf(curl, sizeof curl, "fingers curled %.1f degrees", (double)b->curl);
  if (b->own_m < 0) snprintf(own, sizeof own, "no gun's own node");
  else snprintf(own, sizeof own, "%.3f m from the gun's own node", (double)b->own_m);
  snprintf(out, size, "%s (%u frames, %u held): the hand %.3f m from the grip%s, turned %.1f degrees%s, palm %.3f m%s, %s, %s", when, (unsigned)b->frames,
           (unsigned)b->held, (double)b->m, most[0], (double)b->turn, most[1], (double)b->palm_m, most[2], curl, own);
}
const char *tfp_arm_drive_grip_drawn_line(const TfpArmDriveGrip *g) {
  static char line[690];
  char hip[340], aim[340];
  if (!g->drawn) return NULL;
  /* round 67: read back straight after this mod's own write, before the draw is forwarded: not the hand the screen shows
   * (the "visible hand" lines are) */
  drawn_part(hip, sizeof hip, "as written at the hip", &g->hip), drawn_part(aim, sizeof aim, "as written while aiming", &g->aim);
  snprintf(line, sizeof line, "%s; %s", hip, aim);
  return line;
}
const char *tfp_arm_drive_grip_ik_line(const TfpArmDriveGrip *g) {
  static char line[400];
  /* round 63: with the drive off (Animated arms off) the frames are those the IK target ran alone */
  const bool alone = !g->frames;
  const unsigned frames = alone ? g->ik_alone : g->frames;
  if (!frames) return NULL;
  /* round 67: this line is of the target only. It never said where the drawn hand is, and "held by the game's IK" claimed
   * what nothing had measured (the "visible hand" lines measure it) */
  const char *who = alone ? "Animated arms off" : "Animated arms on";
  if (!g->ik_on) snprintf(line, sizeof line, "%s: the game's IK target is not moved (switched off)", who);
  else if (g->ik_frames && g->ik_hand_own == g->ik_frames)
    snprintf(line, sizeof line, "%s: the game's IK target (the gun's own IK_left, no grip fitted) moved by the support hand's offset, or easing back: %u of %u frames "
             "(%u all the way), %.3f m from where the game keeps it, now %.2f of the way; %u writes, %u put back", who, (unsigned)g->ik_frames, frames,
             (unsigned)g->ik_full, (double)g->ik_m, (double)g->ik_share, (unsigned)g->ik_writes, (unsigned)g->ik_restores);
  else if (g->ik_frames)
    snprintf(line, sizeof line, "%s: the game's IK target (the gun's own IK_left) moved onto the fitted grip: %u of %u frames (%u all the way), "
             "%.3f m from where the game keeps it, now %.2f of the way; %u writes, %u put back (the target only: whether the drawn hand follows it is "
             "the visible hand line's)", who, (unsigned)g->ik_frames, frames, (unsigned)g->ik_full, (double)g->ik_m, (double)g->ik_share,
             (unsigned)g->ik_writes, (unsigned)g->ik_restores);
  else
    snprintf(line, sizeof line, "%s: the game's IK target stays on the gun's own IK_left: %s; %u writes, %u put back", who,
             tfp_gik_why_name(g->ik_why), (unsigned)g->ik_writes, (unsigned)g->ik_restores);
  size_t used = strlen(line);
  if (g->ik_hand && g->ik_hand_own != g->ik_frames) snprintf(line + used, sizeof line - used, "; with the support hand's offset: %u frames", (unsigned)g->ik_hand);
  used = strlen(line);
  if (g->thumb_straight) snprintf(line + used, sizeof line - used, "; a vertical grip, the thumb straight along it: %u frames", (unsigned)g->thumb_straight);
  else if (g->vertical) snprintf(line + used, sizeof line - used, "; a vertical grip, the thumb wrapped");
  return line;
}
static char grip_units_last[700];
const char *tfp_arm_drive_grip_units_line(const TfpArmDriveGrip *g, bool only_changed) {
  static char line[700];
  size_t at = 0;
  unsigned with = 0;
  for (unsigned i = 0; i < g->listed && i < TFP_ARM_GRIP_LIST; ++i) with += g->unit[i].grips != 0;
  if (!g->tree_units) snprintf(line, sizeof line, "the gun's units: none read");
  else {
    at = (size_t)snprintf(line, sizeof line, "the gun's units: %u, %u%s with a grip node", (unsigned)g->tree_units, with, g->tree_units > g->listed ? " of those listed" : "");
    for (unsigned i = 0; i < g->listed && i < TFP_ARM_GRIP_LIST && at < sizeof line; ++i) {
      const TfpArmDriveGripUnit *x = &g->unit[i];
      char grips[40];
      if (x->grips) snprintf(grips, sizeof grips, "grip node %u%s", (unsigned)x->grip_node, x->grips > 1 ? " and more" : "");
      else snprintf(grips, sizeof grips, "no grip node");
      if (!i) at += (size_t)snprintf(line + at, sizeof line - at, ": [0] the gun %016llx, %u nodes, %s", (unsigned long long)x->resource, (unsigned)x->nodes, grips);
      else
        at += (size_t)snprintf(line + at, sizeof line - at, "; [%u] %son [%u] node %u (%08x) %016llx, %u nodes, %s", i, x->elsewhere ? "from elsewhere, " : "",
                               (unsigned)x->on, (unsigned)x->on_node, (unsigned)x->on_name, (unsigned long long)x->resource, (unsigned)x->nodes, grips);
    }
  }
  if (only_changed) {
    if (!strcmp(line, grip_units_last)) return NULL;
    memcpy(grip_units_last, line, sizeof line);
  }
  return line;
}
void tfp_arm_drive_set_hold(bool on) { d.hold = on; }
void tfp_arm_drive_set_hold_ready(bool on) { d.ready = on; }
void tfp_arm_drive_set_rest(uint64_t now_ms, unsigned rest, uint32_t pose_key) {
  d.now = now_ms, d.rest = rest < TFP_ARM_REST_KINDS ? rest : TFP_ARM_REST_NONE, d.key = pose_key;
}
void tfp_arm_drive_set_rest_why(unsigned why) { d.why = why < TFP_ARM_WHYS ? why : TFP_ARM_WHY_ACTION; }
unsigned tfp_arm_drive_rest_of(const TfpArmRestSample *s, uint32_t *pose_key, unsigned *why) {
  /* each comparison is false for a NaN, which is then not a rest */
  const unsigned reason = !s->stance || s->stance >= TFP_ARM_REST_KINDS ? TFP_ARM_WHY_ACTION : s->fire ? TFP_ARM_WHY_FIRE
                          : !s->has_speed || !(s->speed <= REST_SPEED) ? TFP_ARM_WHY_MOVING
                          : !s->has_pitch || !(s->pitch >= -REST_PITCH && s->pitch <= REST_PITCH) ? TFP_ARM_WHY_PITCH : TFP_ARM_WHY_REST;
  if (why) *why = reason;
  /* 10 bits a layer (a state is -1, none, or an index into the layer's states: 78 is the highest this mod names);
   * the top bit keeps a known triple from being 0 */
  if (pose_key) *pose_key = reason || !s->has_layers ? 0 : UINT32_C(0x80000000) | ((uint32_t)(s->l1 + 1) & 0x3ff) << 20 |
                                                             ((uint32_t)(s->l3 + 1) & 0x3ff) << 10 | ((uint32_t)(s->l14 + 1) & 0x3ff);
  return reason ? TFP_ARM_REST_NONE : s->stance;
}
void tfp_arm_drive_rest_take(TfpArmDriveRest *out) {
  *out = d.seen;
  out->why = d.why;
  memset(&d.seen, 0, sizeof d.seen);
}
static void refused(uint32_t reason) { d.stats.refused++, d.stats.reason = reason; }

/* Round 63: a primary draw with the drive off and the game's IK target alone on (Animated arms off): the same proof of the
 * local player's rig, gun and camera, the same action flags, then gik_frame (what the drive had written before it was
 * switched off goes back first). Round 67: then the left arm's reach onto the fitted grip (reach_alone; only nodes 10, 12,
 * 13 and the fingers, put back after the draw), and the probe's first two points. The binding (bind) is made for the map and
 * the arm units even when nothing is written. false: not proven (everything goes back). */
static bool gik_alone_frame(uint64_t world) {
  static TfpSnapshot s;
  Units u;
  Api a;
  /* round 67b: also with the game's IK target and the reach both off (game_ik_off.txt, no visible_hand_on.txt): the probe */
  if (!d.grip.on || !tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &s, NULL, 0) || s.camera_kind != 6) return false;
  d.grip.action = d.hold || s.reloading;
  if (prove((uintptr_t)world, &s, lenient(), &u) != TFP_ARM_NONE || !api(&a)) return false;
  if (d.owned) {
    d.bound = false;
    if (!restore()) return false;
  }
  if (d.bend || ((!d.bound || !same_units(&u, &d.units) || d.bound_bend) && !bind(&u))) d.bound = false; /* no map: the reach does not run */
  vis_begin(&u, false);
  hand_sample(&u, false, s.reloading);
  const uint32_t mask = vault_action_mask(&s);
  float vault_offset[3];
  vault_owner(&u, mask);
  const bool vault = vault_target(&u, vault_offset);
  const bool ready = !d.hold && !s.seated && !s.weapon_transition && s.weapon_ready;
  const bool aiming = s.aiming || s.shoulder_aim;
  uintptr_t rig_worlds;
  const bool hip_pose = d.drop.scene_world == world && d.drop.scene_hip;
  if (d.drop.return_m > 0 || (d.drop.count && !(hip_pose && native_hip_pose(&s)))) {
    if (d.bound && ptr(u.rig + L_UNIT_WORLDS, &rig_worlds)) {
      if (!drop_pieces(&a, u.world, u.rig, rig_worlds, 0)) return false;
    } else if (!drop_release(&a)) return false;
  }
  const bool settled_fit = ready && !aiming && !s.reloading && !mask && !vault &&
      d.visible_hand && d.bound && !d.bound_bend && d.vis.on && d.vis.gun == u.weapon &&
      d.early_point && plant_skin.requested && plant_skin.fitted && plant_skin.sink &&
      ptr(u.rig + L_UNIT_WORLDS, &rig_worlds) && plant_skin.sink == rig_worlds;
  d.grip.seen.ik_alone++;
  d.gun_updated = false;
  gik_frame(&u, &a, settled_fit);
  /* round 73: the gun's units together before the reach reads the grip (gik_frame's update moves the gun alone), and again
   * after the reach's update of the rig the gun hangs on */
  if (d.gun_updated && keep_gun_together(&u, &a) < 0) return false;
  const uint64_t joints = d.stats.joints;
  reach_alone(&u, &a, NULL, true, false, s.reloading, ready && !aiming, ready && aiming, NULL);
  if (d.stats.joints != joints && keep_gun_together(&u, &a) < 0) return false;
  TfpGraftMatrix turn;
  const bool turned = vault_turn(&u, mask, &turn);
  if ((vault || turned) && !vault_apply(&u, &a, vault ? vault_offset : NULL, turned ? &turn : NULL)) return false;
  vis_measure(TFP_ARM_VIS_WRITTEN);
  vis_float(TFP_ARM_VIS_WRITTEN);
  hand_sample(&u, true, s.reloading);
  return true;
}
static bool arm_drive_render(uint64_t world, bool game_thread) {
  d.vis.on = d.vis.tree_on = false; /* the probe measures only a draw it began (vis_begin) */
  plant_skin.frame.rig_worlds = 0;
  if (!d.has_host || (!d.on && !d.gik.alone && !d.owned && !d.gik.owned && !d.drop.count)) return false;
  if (!game_thread) {
    if (d.on) refused(TFP_ARM_THREAD);
    return false;
  }
  uint32_t reason = TFP_ARM_NONE;
  bool native_view = false;
  d.stats.draw.count++, d.stats.draw.mode = TFP_ARM_DRAW_NONE, d.stats.draw.sock_m = 0;
  if (d.on) {
    static TfpSnapshot s;
    Units u;
    d.grip.action = d.hold; /* round 38b: the grip's gate lets go in the game's actions (and its reload flag, below) */
    bool action = true, aiming = false, reloading = false;
    uint32_t mask = UINT32_MAX;
    if (tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &s, NULL, 0)) {
      native_view = s.camera_kind == 6;
      reloading = s.reloading;
      mask = vault_action_mask(&s);
      d.grip.action |= reloading;
      const bool unavailable = d.hold || s.seated || s.weapon_transition || !s.weapon_ready;
      aiming = !unavailable && (s.aiming || s.shoulder_aim);
      action = unavailable || aiming;
      if (native_view) reason = prove((uintptr_t)world, &s, lenient(), &u);
    } else {
      /* Not provable in full (no weapon, a request for another weapon): a refusal only in the native view of the local avatar. */
      native_view = tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0) && s.camera_kind == 6;
      d.grip.action |= native_view && s.reloading;
      reason = TFP_ARM_SNAPSHOT;
      /* In a hold that is the expected state (a stow, a throw, an injection): the player's snapshot has the body,
       * the rig and the camera request; it names no weapon unit, so the gun counts as away. */
      if (native_view && lenient()) reason = prove((uintptr_t)world, &s, true, &u);
    }
    if (native_view && reason == TFP_ARM_NONE) reason = drive(&u, action, aiming, reloading, mask);
    if (native_view && reason == TFP_ARM_NONE) {
      d.stats.frames++;
      /* With restore_after (the rule since round 13: see the top of this file) the game's values go back after
       * every draw, and what follows here is of the test switch that leaves them written.
       * In a hold the game's values go back after every draw, the retired mod's path for weapon draws and holsters
       * (0.3.46, graft:186-209), not the leave-written path. Why: the leave-written path recovers the
       * game's value of a joint on the next frame from the record it finds there, which is right only while the
       * game keeps animating the same rig with the same gun on it. During a stow, a draw, a throw or an injection
       * the game re-parents the gun and may stop writing some joints or replace the rig unit between two frames;
       * a value of this mod left in the rig would then be taken for the game's, and the gun's units would be
       * evaluated against it by the game's own update. Put back at once, the rig holds only the game's values
       * whenever the game looks at it. (That path's acceptance in the game was still pending when the mod it
       * comes from was retired; the soaks of 2026-11-22 to -24 ran every hold on it, and round 13's on every frame.)
       * The same in a frame whose gun is away while only ready: that is an action's first drawn frame, before the
       * tick that makes the controller hold. */
      const bool put_back = d.restore_after || d.plant.melee.written || (d.owned & VAULT_ROOT_BIT);
      d.stats.draw.mode = d.hold || u.gun_away ? TFP_ARM_DRAW_HOLD : put_back ? TFP_ARM_DRAW_PUT_BACK : TFP_ARM_DRAW_KEPT;
      return (put_back || d.hold || u.gun_away) && d.owned != 0;
    }
    d.vis.on = false;
    if (native_view) refused(reason);
    else d.stats.idle++;
    d.stats.draw.sock_m = 0; /* not driven: no socket was written, so the Trace row's sock= reads 0 with arms=0 */
  } else if (d.gik.alone && gik_alone_frame(world)) return d.owned != 0; /* round 67: the reach's joints go back after the draw */
  /* Not driven: nothing of the binding is kept, and what is written goes back to the game's values. */
  d.grip.aim_reload.has_hold = d.grip.aim_reload.departed = d.grip.aim_reload.planted = false;
  d.grip.aim_reload.canceled = d.grip.aim_reload.retained_handoff = d.grip.aim_reload.forward_hip = false;
  d.grip.aim_reload.reload_aimed = false;
  d.grip.aim_reload.empty_hold = (EmptyGripHold){0};
  memset(&d.grip.reload_arm_pace.timing, 0, sizeof d.grip.reload_arm_pace.timing);
  d.grip.aim_reload.started = d.grip.aim_reload.reload_pose_at = 0;
  d.plant.at = d.plant.trigger_contact_at = d.melee_started = 0;
  d.plant.support_following = false;
  d.plant.support_release = PLANT_SUPPORT_HELD;
  d.plant.trigger_release = false;
  for (unsigned side = 0; side < 2; ++side) d.plant.arm[side].share = 0, d.plant.arm[side].still_since = 0;
  d.vis.on = false;
  d.bound = false;
  d.vault.timing = (TfpVaultMount){0};
  d.vault.turn = (TfpVaultTurn){0};
  restore();
  gik_restore(); /* round 42b: the gun's IK_left too, at once */
  /* Keep the scene's collar pose through preparation when grip alignment is off. */
  const float scene_metres = d.drop.scene_hip ? d.drop.m : d.drop.return_m;
  if (!world || d.drop.scene_world != world || d.gik.alone || d.on || !(scene_metres > 0))
    drop_release(NULL);
  return false;
}
bool tfp_arm_drive_render(uint64_t world, bool game_thread) {
  if (!hands.on || !game_thread || !d.has_host) return arm_drive_render(world, game_thread);
  static TfpSnapshot s;
  Units u;
  if (!tfp_snapshot(mem(), TFP_SNAPSHOT_FULL, &s, NULL, 0) || s.camera_kind != 6 ||
      prove((uintptr_t)world, &s, false, &u) != TFP_ARM_NONE || u.gun_away)
    return arm_drive_render(world, game_thread);

  TfpArmEjector sample = {.now=d.now, .weapon=u.weapon_ref, .animated=d.on, .reloading=s.reloading, .fire_down=d.fire};
  uint32_t node;
  if (!read_ejector(u.weapon, EJECTOR, &node, sample.entry)) return arm_drive_render(world, game_thread);
  const bool put_back = arm_drive_render(world, game_thread);
  TfpGraftMatrix pose;
  if (unit(u.weapon_ref) == u.weapon && world_of(u.weapon, node, &pose)) {
    memcpy(sample.written, pose.values + 12, sizeof sample.written);
    ejectors.ring[(ejectors.head + ejectors.count) % HAND_RING] = sample;
    if (ejectors.count < HAND_RING) ejectors.count++;
    else ejectors.head = (ejectors.head + 1) % HAND_RING;
  }
  return put_back;
}
void tfp_arm_drive_after_render(void) {
  /* round 81: the alone reach's own put-back after the draw, quiet when asked: World.update_unit of the rig and its arm units
   * queues one skin message per mesh with the game's pose into the next frame's pool (src/skin_patch.h) */
  /* round 85: and the anchored copy's at the preparation point with the socket left the game's (nothing of the gun to evaluate) */
  if (d.has_host && d.owned) restore_with(!(d.reach_quiet && (d.own_reach || (d.anim.on && d.anim.socket_game && d.early_point))));
}
bool tfp_arm_drive_release(void) {
  d.vault.timing = (TfpVaultMount){0};
  d.vault.turn = (TfpVaultTurn){0};
  d.drop.return_m = 0;
  d.drop.scene_world = 0;
  const bool crouch = tfp_arm_drive_crouch_restore(0);
  d.crouch.tick = 0;
  d.crouch.degrees = 0;
  if (!d.has_host || (!d.owned && !d.gik.owned && !d.drop.count)) return crouch;
  d.bound = false;
  const bool rig = restore(), gun = gik_restore(), pieces = drop_release(NULL);
  return crouch && rig && gun && pieces;
}
const char *tfp_arm_drive_held(void) {
  if (d.crouch.lease.written) return "the crouch pose still holds the diver's joint records";
  if (d.owned) return "the arm drive has not put the first-person rig's own joint poses back";
  if (d.drop.count) return "the arm drive has not put the arm pieces' own collar records back";
  return d.gik.owned ? "the arm drive has not put the gun's own IK_left node back" : NULL;
}
void tfp_arm_drive_stats(TfpArmDriveStats *out) {
  *out = d.stats;
  out->owned = bits(d.owned);
}
static const char *const stances[TFP_ARM_REST_KINDS] = {"in an action", "standing", "crouched", "prone"};
static const char *layers(uint32_t key, char out[24]) {
  if (!key) return "not known";
  snprintf(out, 24, "%d:%d:%d", (int)(key >> 20 & 0x3ff) - 1, (int)(key >> 10 & 0x3ff) - 1, (int)(key & 0x3ff) - 1);
  return out;
}
const char *tfp_arm_drive_align_line(const TfpArmDriveAlign *a) {
  static char line[280];
  char key[24];
  const char *stance = stances[a->stance < TFP_ARM_REST_KINDS ? a->stance : 0];
  if (a->how == TFP_ARM_ALIGN_REST || a->how == TFP_ARM_ALIGN_TENTATIVE)
    snprintf(line, sizeof line, "aligned (weapon %u, at rest for %u ms, layers %s, %s, moved %.3f m / %.1f degrees from the one in use%s); %s",
             (unsigned)a->weapon, (unsigned)a->rest_ms, layers(a->key, key),
             a->how == TFP_ARM_ALIGN_REST ? "confirmed: kept" : "measured once: shown, not kept yet", (double)a->moved_m, (double)a->moved_degrees,
             a->eased ? ", eased" : "", stance);
  else if (a->how == TFP_ARM_ALIGN_KEPT && a->eased)
    snprintf(line, sizeof line, "aligned (weapon %u, the rest alignment kept for it, moved %.3f m / %.1f degrees from the one in use, eased); %s",
             (unsigned)a->weapon, (double)a->moved_m, (double)a->moved_degrees, stance);
  else if (a->how == TFP_ARM_ALIGN_KEPT)
    snprintf(line, sizeof line, "aligned (weapon %u, the rest alignment kept for it, from the first frame of a new binding); %s", (unsigned)a->weapon, stance);
  else if (a->how == TFP_ARM_ALIGN_PROVISIONAL && a->retake)
    snprintf(line, sizeof line, "aligned (weapon %u, no rest alignment kept for it yet: the one taken %s, "
             "moved %.3f m / %.1f degrees from the one in use%s; provisional until its first rest); %s", (unsigned)a->weapon,
             a->retake == TFP_ARM_RETAKE_ACTION ? "in the middle of an action is taken again now that the action is over"
             : a->retake == TFP_ARM_RETAKE_DRAW ? "in the middle of a draw is taken again now that the draw is over"
                                                : "while aiming is taken again now that the arms show",
             (double)a->moved_m, (double)a->moved_degrees, a->eased ? ", eased" : "", stance);
  else if (a->how == TFP_ARM_ALIGN_PROVISIONAL && a->weapon)
    snprintf(line, sizeof line, "aligned (weapon %u, no rest alignment kept for it yet: provisional until its first rest); %s", (unsigned)a->weapon, stance);
  else if (a->how == TFP_ARM_ALIGN_PROVISIONAL)
    snprintf(line, sizeof line, "aligned (no gun on the rig: the first driven frame's alignment, provisional); %s", stance);
  else snprintf(line, sizeof line, "no alignment yet");
  return line;
}
const char *tfp_arm_drive_rest_line(const TfpArmDriveRest *r) {
  static const char *const whys[TFP_ARM_WHYS] = {"at rest", "in an action", "the fire button is down", "moving", "looking up or down"};
  static char line[320];
  char key[24];
  snprintf(line, sizeof line, "%u frames, %u at rest (%s), layers %s, socket %.3f to %.3f m / up to %.1f degrees off the rig's own (now %.3f m / %.1f), "
           "still for %u ms (longest %u), %u measured, alignment %s",
           (unsigned)r->frames, (unsigned)r->rest_frames, r->rest && r->rest < TFP_ARM_REST_KINDS ? stances[r->rest] : whys[r->why < TFP_ARM_WHYS && r->why ? r->why : TFP_ARM_WHY_ACTION],
           layers(r->key, key), (double)r->least_off_m, (double)r->most_off_m, (double)r->most_off_degrees, (double)r->off_m, (double)r->off_degrees,
           (unsigned)r->still_ms, (unsigned)r->longest_still_ms, (unsigned)r->measured,
           r->how == TFP_ARM_ALIGN_KEPT ? "kept" : r->how == TFP_ARM_ALIGN_TENTATIVE ? "measured once" : "provisional");
  return line;
}
const char *tfp_arm_drive_reason_name(uint32_t reason) {
  static const char *const names[TFP_ARM_REASONS] = {
      "none", "not the game thread", "player or weapon not proven", "ragdoll", "body or rig unit", "another world",
      "gun not on the rig's socket", "camera not on the rig's eye", "engine setter or tables differ", "joint map did not bind",
      "pose not readable", "pose not rigid", "weapon units", "engine call faulted", "game values not put back yet"};
  return reason < TFP_ARM_REASONS ? names[reason] : "?";
}
void tfp_arm_drive_reset_for_tests(void) {
  memset(&d, 0, sizeof d), memset(&shake, 0, sizeof shake), memset(&body_sock, 0, sizeof body_sock), grip_units_last[0] = 0;
  tfp_arm_drive_set_hand_trace(false);
}

/* ---- the hold's log line (arm_drive.h); reads only ---- */
void tfp_arm_drive_probe(uint32_t gun, TfpArmDriveProbe *out) {
  static TfpSnapshot s;
  uintptr_t body, rig, weapon, parent = 0, camera, links, worlds;
  uint32_t camera_ref, link;
  TfpGraftMatrix m;
  memset(out, 0, sizeof *out);
  if (!d.has_host || !tfp_snapshot(mem(), TFP_SNAPSHOT_PLAYER, &s, NULL, 0)) return;
  out->proven = true;
  body = unit(s.body), rig = unit(s.viewmodel), weapon = gun ? unit(gun) : 0;
  if (!weapon || !rd(weapon + L_UNIT_PARENT, &parent, sizeof parent) || !parent) out->gun_parent = "none";
  else out->gun_parent = parent == rig ? "rig" : parent == body ? "body" : "other";
  if (u32(s.context + L_CONTEXT_CAMERA_UNIT, &camera_ref) && (camera = unit(camera_ref)) != 0) {
    out->has_camera = true;
    out->camera_parent_is_rig_eye = rig && rd(camera + L_UNIT_PARENT, &parent, sizeof parent) && parent == rig && ptr(camera + L_UNIT_LINKS, &links) &&
                                    u32(links, &link) && link == (((uint32_t)TFP_GRAFT_RIG_EYE << 16) | 2u);
    if (ptr(camera + L_UNIT_WORLDS, &worlds) && rd(worlds, &m, sizeof m)) {
      const float length = sqrtf(m.values[4] * m.values[4] + m.values[5] * m.values[5] + m.values[6] * m.values[6]);
      const float up = length > 0 ? fmaxf(-1.0f, fminf(1.0f, m.values[6] / length)) : 0;
      out->has_eye = true, out->eye[0] = m.values[12], out->eye[1] = m.values[13], out->eye[2] = m.values[14];
      out->camera_pitch = asinf(up) * 57.29577951f; /* the forward row (y), as the camera hook's held_axes */
    }
  }
  if (rig && ptr(rig + L_UNIT_WORLDS, &worlds) && rd(worlds + 64 * (uintptr_t)TFP_GRAFT_RIG_EYE, &m, sizeof m))
    out->has_rig_eye = true, out->rig_eye[0] = m.values[12], out->rig_eye[1] = m.values[13], out->rig_eye[2] = m.values[14];
}
