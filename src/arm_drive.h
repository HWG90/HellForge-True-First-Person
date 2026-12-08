/* The arm drive: the third-person body's arm animation written onto the game's first-person arm rig at
 * the primary world render, every frame the game's own first-person view (camera request kind 6) is
 * shown. Build 25480438. Lifted from the retired First Person Controller's writer
 * (true-first-person-controller-body14-20261118 src/native_arm_graft.h, native_weapon_tree.h,
 * native_attachment_pose.h, native_view.c); the maths is src/arm_graft.h. See arm_drive.c.
 *
 * No Windows calls: memory, the two engine functions and the page test come through the host, so the
 * whole drive runs offline (tests/arm_drive_test.c). The game half is src/render_slot.c. */
#ifndef TFP_ARM_DRIVE_H
#define TFP_ARM_DRIVE_H
#include "arm_graft.h"
#include "backend.h"
#include "camera_helper.h"
#include "carry_queue.h"
#include "plant_skin.h"

/* Why a primary render was not driven (the stats' `reason`, and tfp_arm_drive_reason_name). */
enum {
  TFP_ARM_NONE = 0,
  TFP_ARM_THREAD,   /* the render call was not on the game thread, or no tick preceded it: nothing is read or written */
  TFP_ARM_SNAPSHOT, /* the local player, its camera request or its weapon could not be proven (src/snapshot.c) */
  TFP_ARM_RAGDOLL,  /* the avatar is a ragdoll */
  TFP_ARM_UNITS,    /* the body or the rig is not a live unit, or not the first-person rig resource */
  TFP_ARM_WORLD,    /* a unit is not in the world being rendered */
  TFP_ARM_WEAPON,   /* the gun is not on the rig's socket (node 8) */
  TFP_ARM_CAMERA,   /* the game's camera is not on the rig's eye (node 50) */
  TFP_ARM_API,      /* the engine's setter, its update function or their tables are not the pinned ones */
  TFP_ARM_BIND,     /* the two units are not the two rigs of this build (names, links, counts, a matrix) */
  TFP_ARM_READ,     /* a pose could not be read */
  TFP_ARM_POSE,     /* the body's pose is not rigid, or a blend was not possible */
  TFP_ARM_TREE,     /* the weapon's units could not be collected or refreshed */
  TFP_ARM_FAULT,    /* an engine call faulted */
  TFP_ARM_RESTORE,  /* the game's own values could not be put back yet; tried again on the next frame */
  TFP_ARM_REASONS
};

/* The resting weapon pose (see tfp_arm_drive_set_rest). How the alignment in use was come by: */
enum {
  TFP_ARM_ALIGN_NONE = 0,
  TFP_ARM_ALIGN_PROVISIONAL, /* no rest alignment is kept for this weapon yet: the first driven frame's (a new binding), or the one
                              * already in use (another gun on a kept binding); replaced at the weapon's first rest. One
                              * taken while the copy was hidden or fading (weight under 1: the player aiming), in a hold or
                              * with the gun away is taken once more, eased, on the first driven frame at full weight with no
                              * hold and the gun on the rig, unless a better one replaced it */
  TFP_ARM_ALIGN_KEPT,        /* the rest alignment kept for this weapon and stance: on a new binding at once, otherwise eased */
  TFP_ARM_ALIGN_REST,        /* measured with the body at rest and confirmed by a second measurement; kept for this weapon and
                              * stance; eased */
  TFP_ARM_ALIGN_TENTATIVE    /* measured with the body at rest, once: shown (eased) while nothing is kept for the weapon, and not
                              * kept: a new binding does not start from it */
};
enum { TFP_ARM_REST_NONE = 0, TFP_ARM_REST_STAND, TFP_ARM_REST_CROUCH, TFP_ARM_REST_PRONE, TFP_ARM_REST_KINDS };
enum {
  TFP_ARM_RETAKE_NONE = 0,
  TFP_ARM_RETAKE_AIM,   /* taken while the copy was hidden or fading: the player aiming */
  TFP_ARM_RETAKE_ACTION, /* taken in a hold or with the gun away: the middle of an action */
  TFP_ARM_RETAKE_DRAW    /* round 84: taken on a draw's first frame (a new binding), or the old gun's (another gun): once the draw is over */
};
typedef struct TfpArmDriveAlign {
  uint64_t count;
  uint32_t how, weapon, stance; /* TFP_ARM_ALIGN_*, the gun's unit, TFP_ARM_REST_* */
  uint32_t rest_ms;             /* TFP_ARM_ALIGN_REST, _TENTATIVE: how long the body's weapon socket had been still */
  uint32_t key;                 /* TFP_ARM_ALIGN_REST, _TENTATIVE: the body's animation layer states then (tfp_arm_drive_rest_of; 0: not known) */
  float moved_m, moved_degrees; /* the weapon socket as the new alignment shows it now, from where the one in use shows it */
  bool eased;
  uint32_t retake;              /* TFP_ARM_ALIGN_PROVISIONAL: taken once more, and why the first one was not good (TFP_ARM_RETAKE_*; 0: not a retake) */
} TfpArmDriveAlign;

/* What the last primary draw did (TfpArmDriveStats.draw). The game's kind-6 evaluator seats the first-person eye by the
 * rig's weapon socket (node 8; game+0x1287423 to 0x1287785: the rig is put so that the socket is at depth D before the
 * eye). sock_m says how far the socket this mod drew is from the game's own along the view: under put-back the gun's
 * depth error on screen; with the written values left, how far the eye is thrown the other way. */
enum {
  TFP_ARM_DRAW_NONE = 0, /* not driven: switched off, another camera, refused */
  TFP_ARM_DRAW_PUT_BACK, /* driven; the game's joint values were put back after the draw (the rule) */
  TFP_ARM_DRAW_KEPT,     /* driven; the written values were left in the rig (the test switch arms_live_keep.txt) */
  TFP_ARM_DRAW_HOLD      /* driven in a hold or with the gun away; the game's values were put back, as always there */
};
typedef struct TfpArmDriveDraw {
  uint64_t count;  /* primary draws seen on the game thread while the drive was switched on or held something */
  uint32_t mode;   /* TFP_ARM_DRAW_* of the last one */
  float sock_m;    /* of the last one, when driven: the socket as written less the game's own, along the view (the
                    * forward axis of the rig's eye, the Trace line's view=), in metres; positive: drawn further out */
} TfpArmDriveDraw;
typedef struct TfpArmDriveStats {
  uint64_t frames;   /* primary renders driven: the proofs held and the joints hold the wanted poses */
  uint64_t joints;   /* joint records written through the engine's setter (a record already as wanted is not written) */
  uint64_t pieces;   /* sleeve, glove and weapon units refreshed after the rig */
  uint64_t binds;    /* times the joint map was bound to a body and a rig */
  uint64_t redressed; /* round 83: times the bound body's arm pieces changed under the same binding (an armour change) */
  uint64_t refused;  /* primary renders while switched on, in the native view, that were not driven */
  uint64_t idle;     /* primary renders while switched on with another camera kind than 6 */
  uint64_t crouch_frames, crouch_restores, crouch_refused;
  float crouch_degrees;
  uint64_t restores; /* times the game's own values were put back */
  uint64_t reach_restores; /* round 67b: of the left arm's reach with Animated arms off (visible_hand_on.txt), counted apart so
                            * that its put-back after every draw does not make the "Arms:" line come every second */
  uint32_t reason;   /* of the last refusal, TFP_ARM_* */
  uint32_t owned;    /* joints holding a value of this mod now */
  TfpArmDriveAlign align; /* the last time an alignment was taken or replaced (count: how many times so far) */
  TfpArmDriveDraw draw;   /* the last primary draw */
} TfpArmDriveStats;

typedef struct TfpArmDriveHost {
  void *user;
  FpMemory memory; /* reads; game and exe bases */
  /* `at` is committed, executable code (the retired query_executable). */
  bool (*executable)(void *user, uint64_t at);
  /* The engine's own functions, called at the proven address. false: the call faulted.
   *   set_local:   UnitAPI+0x60, exe+0x1fcad0: void(uint32 unit, uint32 node, const local record *)
   *   update_unit: WorldAPI+0x100, exe+0x336530: void(world, uint32 unit) */
  bool (*set_local)(void *user, uint64_t function, uint32_t unit, uint32_t node, const TfpGraftLocal *local);
  bool (*update_unit)(void *user, uint64_t function, uint64_t world, uint32_t unit);
  bool (*camera_sample)(uint32_t camera_unit, TfpCameraDrawSample *out);
  uintptr_t (*projectile_record)(uint64_t resource);
  double (*draw_clock_ms)(void); /* monotonic clock at the pose write, or zero when unavailable */
} TfpArmDriveHost;

/* Once, before anything else. The struct is copied. */
void tfp_arm_drive_set_host(const TfpArmDriveHost *host);
/* The switch. on: drive while the native first-person view is shown (the caller passes its own view
 * state in `on`). restore_after_draw: put the game's values back right after each primary render. That is
 * the rule since round 13 (2026-11-24): the rig holds this mod's joint values only from the draw's write to
 * the end of that draw, because the game seats the first-person eye by the rig's weapon socket (see
 * TfpArmDriveDraw) and a written socket left in the rig moved the camera against every move of the drawn
 * arms along the view. false: the written values are left and the game's own recovered on the next frame
 * (the retired mod's accepted 0.3.36 / 0.3.37 action path, this mod's default until then): kept for the
 * comparison in the game, behind a test file. weight: 1 the body's pose, below 1 a blend from the game's own. */
void tfp_arm_drive_set(bool on, bool restore_after_draw, float weight);
/* What the binder passes as restore_after_draw, from its two test files beside the DLL: arms_live_keep.txt asks for
 * the written values to be left; arms_live_restore.txt, the switch of the proof run, asks for what is now the rule
 * and changes nothing. */
static inline bool tfp_arm_drive_put_back(bool keep_file, bool restore_file) { (void)restore_file; return !keep_file; }
/* The test of the first game run: ignore the body and turn the rig's l_shoulder by 70 degrees about its
 * own Z, through the same writer and refresh. */
void tfp_arm_drive_set_bend(bool on);
/* Round 69: the drive's writes are made before the render preparation (src/write_point.h, arms_prepare.txt), where the screen
 * shows them; only the probe's reading words change. */
void tfp_arm_drive_set_early_point(bool on);
void tfp_arm_drive_set_vault_mount(bool rotation, bool translation);

/* The action hold (a probe; docs/design/ACTION-CAMERA.md "Action hold"). Off at the start and for good
 * unless this is called with true; off, nothing below differs from before. While on (the controller is
 * holding the native view through an action):
 *   - a gun that is absent, or no longer on the rig's socket, is not a refusal;
 *   - when the full snapshot fails (empty hands, a request that names another weapon than the hands hold)
 *     the player's snapshot gives the body, the rig and the camera;
 *   - the binding and its entry alignment are kept while only the gun differs;
 *   - the gun's units are collected and refreshed only while the gun is on the rig;
 *   - the game's joint values are put back after every primary render (tfp_arm_drive_render answers true),
 *     whatever restore_after_draw says (with restore_after_draw, the rule, a hold changes nothing here). */
void tfp_arm_drive_set_hold(bool on);
/* "Ready": a lease runs and the hold's switch is on, whether or not the controller holds yet. The binder sets it
 * every tick beside tfp_arm_drive_set_hold. Why it exists: the tick comes before the game's update, so the first
 * frame of an action is drawn before the tick that sees the action; with only the controller's state the drive
 * would still be strict in that frame, refuse a gun that already left the rig, drop the binding, and bind anew a
 * frame later with an entry alignment taken from a pose in the middle of the action. While ready, everything in
 * the list above applies except the last point: without restore_after_draw the game's values go back after a draw
 * only in a frame whose gun is away (and, as before, in every frame of a hold). With the gun on the rig a ready
 * frame is the frame it always was. Off at the start and for good unless this is called with true. */
void tfp_arm_drive_set_hold_ready(bool on);
/* The resting weapon pose. The tick says each frame what time it is, whether the player is at rest and in which
 * stance (TFP_ARM_REST_*; 0: not at rest), and the body's animation layer states (pose_key; 0: not known); both are
 * tfp_arm_drive_rest_of's answers. Never called (the clock stays 0), the drive is what it was: the first driven
 * frame's alignment for the whole binding.
 *
 * Called, the weapon's resting place is the rig's own socket, the one the game's first-person placement shows:
 *   - a measurement is taken only at rest: the tick says so, the gun is on the rig, no hold, and the body's weapon
 *     socket and its left hand (in the head's frame) have stayed within 15 mm and 2 degrees for 350 ms with the same
 *     layer states. It makes the body's socket as it is then land on the rig's own socket local, and takes the
 *     hand-to-gun relation from the rig's own joint values of that moment. One stretch of stillness gives one;
 *   - one measurement is not kept. The tick's "at rest" is also a pause inside a reload, an ammo check or a melee
 *     (they are "idle" to it), and stillness alone does not tell a held pose from the rest. It is kept, per weapon unit
 *     and stance (8 entries, for this body in this world), when the next measurement, from a later stretch of
 *     stillness, has the body's socket within 15 mm and 2 degrees of it and the same layer states: the pose the body
 *     came back to. With nothing kept for the weapon, one stretch that lasts 2000 ms is kept as well (a body that does
 *     not sway never gives a second stretch);
 *   - while nothing is kept for the weapon, its first measurement is shown at once (tentative; a later one replaces it
 *     only from more than 30 mm or 4 degrees away), so the first driven frame's alignment does not stay;
 *   - a new binding (after a swap, a frame in another camera, a refusal) uses the kept alignment of its weapon from its
 *     first frame, so a draw plays around the resting place and ends on it. A weapon with none kept starts on the
 *     first driven frame's alignment;
 *   - a kept alignment is replaced only by two measurements in a row that agree as above, are both more than 30 mm
 *     or 4 degrees (of the body's socket) from the one it was measured at (outside the sway of the rest it was taken
 *     in), and have the body more than that far from them at some frame in between: a pose the body left and came
 *     back to. One stretch of stillness never replaces it, however long (a held pose, a paused game), and neither do
 *     the stretches a held pose's own sway cuts it into;
 *   - another gun on a kept binding, or another stance, changes to what is kept for it;
 *   - every change inside a binding is eased over 150 ms (hands, arms and gun as one piece) and starts from what is
 *     shown, so no frame steps. Each is counted in the stats' `align`.
 * The numbers are from the one recording there is of a standing player (the retired mod's 120 pose pairs, 9 s: the
 * body's socket sways by up to 30 mm and 8 degrees and is never still for longer than 1.1 s); tfp_arm_drive_rest_take
 * is there to measure them in the game. */
void tfp_arm_drive_set_rest(uint64_t now_ms, unsigned rest, uint32_t pose_key);
/* What the tick knows of a frame, and whether that is a rest. stance: the action (TFP_ARM_REST_*; 0: an action, a
 * hold, no lease, the motion not active). Not a rest either: the fire button down, a speed over the ground that is
 * not known or above 0.05 m/s (a walk is "idle" to the action), a look pitch that is not known or more than 8
 * degrees from level (the body aims with its spine: its arms are elsewhere against the head). *why: TFP_ARM_WHY_*.
 * *pose_key: the three layer states as one number, 0 when not all are known. Both may be NULL. */
typedef struct TfpArmRestSample {
  unsigned stance;
  bool fire, has_speed, has_pitch, has_layers;
  double speed, pitch; /* metres per second; radians, up positive */
  int l1, l3, l14;     /* the body's animation layers 1, 3 and 14 (src/action.c); -1: none */
} TfpArmRestSample;
enum { TFP_ARM_WHY_REST = 0, TFP_ARM_WHY_ACTION, TFP_ARM_WHY_FIRE, TFP_ARM_WHY_MOVING, TFP_ARM_WHY_PITCH, TFP_ARM_WHYS };
unsigned tfp_arm_drive_rest_of(const TfpArmRestSample *sample, uint32_t *pose_key, unsigned *why);
/* What the driven frames since the last call saw of the resting pose, for the log (the numbers above are to be
 * checked against it): the call empties it. off: how far the weapon socket as the alignment in use shows it is from
 * the rig's own; still: how long the body's socket and left hand had been within the stillness bounds. */
typedef struct TfpArmDriveRest {
  uint32_t frames, rest_frames; /* driven with a gun on the rig; of those, frames the tick called a rest outside a hold */
  uint32_t measured;            /* measurements taken (kept or not) */
  uint32_t weapon, key, rest, why; /* of the last frame; why as the tick gave it (tfp_arm_drive_set_rest_why) */
  uint32_t still_ms, longest_still_ms;
  float off_m, off_degrees, least_off_m, most_off_m, most_off_degrees;
  uint32_t how;                 /* TFP_ARM_ALIGN_*: what the alignment in use is */
} TfpArmDriveRest;
void tfp_arm_drive_set_rest_why(unsigned why); /* for the line only */
void tfp_arm_drive_rest_take(TfpArmDriveRest *out);
/* "30 frames, 30 at rest (standing), layers 75:68:36, socket 0.004 to 0.017 m / up to 6.1 degrees off the rig's own
 * (now 0.006 m / 1.2), still for 302 ms (longest 1132), 2 measured, alignment kept". A static buffer. */
const char *tfp_arm_drive_rest_line(const TfpArmDriveRest *rest);
/* For the hold's log line; reads only, game thread. gun: the unit the lease was entered with (0: none).
 * proven false: the local player's snapshot failed and nothing else is filled. */
typedef struct TfpArmDriveProbe {
  bool proven, has_camera, camera_parent_is_rig_eye, has_eye, has_rig_eye;
  const char *gun_parent;      /* "rig", "body", "other" (another unit), "none" (no live gun unit, or no parent) */
  float eye[3], rig_eye[3];    /* world positions: the game's camera unit, the rig's eye node (50) */
  float camera_pitch;          /* with has_eye: the camera unit's look above the horizon, degrees (its world matrix's forward row) */
} TfpArmDriveProbe;
void tfp_arm_drive_probe(uint32_t gun, TfpArmDriveProbe *out);

/* The primary world render is about to be forwarded. `world` is its first argument. game_thread: the
 * call is on the thread of the mod's tick and a tick ran shortly before (src/render_slot.c).
 * Returns true when tfp_arm_drive_after_render must be called once the render call has returned. */
bool tfp_arm_drive_render(uint64_t world, bool game_thread);
void tfp_arm_drive_after_render(void);
bool tfp_arm_drive_crouch_set(float fov, bool view_enabled);
bool tfp_arm_drive_crouch_prepare(uint64_t world, uint64_t now);
bool tfp_arm_drive_crouch_restore(uint64_t world);
float tfp_arm_drive_crouch_draw_angle(void);
/* Game thread only (the tick). Puts the game's own values back if any joint still holds this mod's.
 * true: nothing is held any more. */
bool tfp_arm_drive_release(void);
/* NULL, or why the mod still holds something in the game. */
const char *tfp_arm_drive_held(void);

/* The support hand on the weapon's grip (round 23, 2026-11-24; src/offhand_grip.h, docs/design/specs/2026-11-24-offhand-grip.md).
 * Off at the start and until this is called with true. on: the left hand of the drawn arms reaches the weapon's left-hand
 * grip node (name 67C94E4B; a foregrip's or vertical grip's own node when one is fitted) as the gun is drawn, whenever the
 * body's left hand is on that node in the world (the game pins it there, also while the rig is the view), by a two-bone
 * reach of the upper arm, forearm and hand (rig nodes 10, 12, 13) on the poses the drive writes, with its step limits; the
 * shoulder (node 10) comes forward where the grip is beyond 97 % of the arm (round 26). Round 36: the body's hand on any
 * grip node of the gun says the game pins it; the hand holds a fitted grip's node even when the body's is on the gun's own
 * (the R-4 Hyena's case), and units hanging on the gun's nodes from elsewhere (the rig's or the body's) are searched too.
 * one_handed: a handgun, held in one hand: the hand stays as the body (or, aiming, the game's aim pose) holds it. While aiming
 * the copy fades out (the drive's weight) and the game's own aim pose holds the gun; since round 36b the reach runs on that
 * blend, so the hand stays on the grip, and only the left arm (nodes 10, 12, 13) differs from the game's own there. */
void tfp_arm_drive_set_grip(bool on, bool one_handed);
/* Round 42b (src/game_ik.h, docs/design/specs/2026-11-25-game-ik.md): the game solves the drawn left arm onto the gun's own
 * IK_left node by its own IK (the first-person rig's state machine, chain 0C92A44D), whatever the drive writes into nodes
 * 10, 12, 13. on: while the hand is held on an attachment's grip node (round 63: whenever the gun is in both hands with a
 * fitted grip node and no action runs; tfp_arm_drive_set_game_ik_alone), the gun's own IK_left node (a leaf locator) is given
 * that node's pose in the gun's frame, easing there and back in the time the distance asks (tfp_gik_seconds), so the game's IK puts the hand on the
 * fitted grip; the game's own record goes back exactly when the gun changes or goes, the drive stops or is not driven, or
 * this is switched off, and eased when the hand lets go or the attachment goes. Only the local player's first-person gun
 * (the one the drive proved on the rig's socket). The drive's own reach of nodes 10, 12, 13 runs as before: it aims at the
 * same pose, so the two agree. Off at the start and until this is called with true. */
void tfp_arm_drive_set_game_ik(bool on);
/* Round 63 (docs/design/specs/2026-11-29-foregrip-direct.md): the game's IK target also while the drive itself is off
 * (Animated arms off: the first-person arms are the game's own, posed by that same IK chain). on: each primary draw on the
 * game thread proves the local player's rig, gun and camera as the drive does and runs the IK target alone, writing nothing
 * of the rig. The binder keeps the render hook in while this is on. The target itself, in both modes since round 63: the
 * fitted attachment's grip node (the one on the gun's underbarrel slot, else the nearest to the gun's own IK_left) whenever
 * the gun is in both hands and no reload the game flags and no hold is running, without the body's-hand gate (the drive's
 * own reach still waits for it); the game's own record back as before. Off at the start. */
void tfp_arm_drive_set_game_ik_alone(bool on);
/* Round 42b (src/grip_fingers.h): how the thumb closes on a VERTICAL grip (an attachment's grip node whose Y runs down the
 * gun). straight: laid up along the handle, joints 2 and 3 the body's own; else wrapped round it as on every other grip.
 * Off (wrapped) at the start. With the game's IK target on, the fingers close by that target's share of its way, since
 * the drawn hand is on the handle only as far as the target is. */
void tfp_arm_drive_set_grip_thumb(bool straight);
/* Round 68: the left hand's pose on a fitted grip (src/grip_pose.h): built from the grip's handle axis and the gun's forward
 * instead of the grip node's own turn. NULL: the node's own frame (up to round 67). Copied. */
struct TfpGripPose;
void tfp_arm_drive_set_grip_pose(const struct TfpGripPose *pose);
/* The support hand's offset (src/support_hand.h): x, y, z metres along the gun's right, forward and up, yaw, pitch, roll
 * degrees. Added to the left hand's target wherever this mod places it: the game's IK target (the gun's own IK_left, moved
 * onto a fitted grip's node, or with no grip fitted moved from where the game keeps it) and the drive's reach of the rig's
 * left arm onto a fitted grip. Easing in and out goes with the IK target's own ease; a change of offset while held is taken
 * as it comes (the caller eases it, src/support_hand.h tfp_sh_ease). NULL or all zero: no offset, every path as before it,
 * bit for bit. Copied. */
void tfp_arm_drive_set_support_hand(const double offset[6]);
/* What the grip did in the driven frames since the last call, for the "Grip:" line (the call empties it). */
enum {
  TFP_ARM_GRIP_OFF = 0,   /* switched off */
  TFP_ARM_GRIP_ONE_HANDED,/* a handgun at the hip */
  TFP_ARM_GRIP_AIMING,    /* not used since round 36b (the hand holds the grip while aiming too); kept for the numbering */
  TFP_ARM_GRIP_NO_GUN,    /* no gun on the rig */
  TFP_ARM_GRIP_NO_NODE,   /* none of the gun's units carries a grip node */
  TFP_ARM_GRIP_STALE,     /* the gun's units were not where the rig puts them, and no earlier reading of the grip is kept */
  TFP_ARM_GRIP_FREE,      /* the body's left hand is not on any grip node (a reload, a weapon the game does not pin) */
  TFP_ARM_GRIP_HELD,      /* the hand is on the grip */
  TFP_ARM_GRIP_EASING,    /* on its way to the grip or back */
  TFP_ARM_GRIP_FAR,       /* the grip is too far from the drawn hand or out of the arm's reach: as the body holds it */
  TFP_ARM_GRIP_POSE,      /* the arm's pose was not usable this frame */
  TFP_ARM_GRIPS
};
/* Round 38b: why the body's left hand counts as with the gun or not (the Grip line's "gate:"). The game pins the body's
 * hand on a grip node for some guns (held at once) and only rests it near one for others (the AR-23 Liberator with a
 * vertical grip: some 9 cm from both nodes, held once it has been there and steady for a moment). */
enum {
  TFP_ARM_GATE_NONE = 0,    /* not asked: switched off, a handgun, no gun, no grip node */
  TFP_ARM_GATE_ON_NODE,     /* held: the body's hand on a grip node (the game pins it there) */
  TFP_ARM_GATE_WITH_GUN,    /* held: the body's hand by the grip and steady against the gun, or kept there */
  TFP_ARM_GATE_SETTLING,    /* not yet: by the grip and steady, not long enough */
  TFP_ARM_GATE_NOT_AT_REST, /* not yet: by the grip, steady, but not where it rests on this gun (a pause at the magazine) */
  TFP_ARM_GATE_MOVING,      /* not held: by the grip but moving against the gun */
  TFP_ARM_GATE_FAR,         /* not held: beyond the take radius (once held, the leave radius) */
  TFP_ARM_GATE_FAST,        /* let go this frame: moved fast against the gun (a reload's pull, a melee) */
  TFP_ARM_GATE_ACTION,      /* not held: the game's action (its reload flag, or the drive's hold through a throw or stratagem) */
  TFP_ARM_GATE_RIG_ON,      /* held: the unmodified first-person hand is by the fitted grip or own IK target */
  TFP_ARM_GATE_RIG_AWAY,    /* not held: the unmodified first-person hand is away from both */
  TFP_ARM_GATES
};
/* One of the gun's units as the grip search saw it (round 36). */
enum { TFP_ARM_GRIP_LIST = 6 };
typedef struct TfpArmDriveGripUnit {
  uint64_t resource;              /* the unit's resource (its 64-bit name hash) */
  uint32_t nodes;
  uint32_t on, on_node, on_name;  /* the unit[] index it hangs on, that unit's node and the node's name (unit 0: the gun, on the rig) */
  uint32_t grips, grip_node;      /* its grip nodes (name 67C94E4B), and the first */
  bool elsewhere;                 /* not a child of the gun: a unit of the rig or the body mounted on one of the gun's nodes */
} TfpArmDriveGripUnit;
/* The hand as drawn against the node it holds, both as the game evaluated them for the draw (round 36b): what the Grip
 * line proves each cause of "the hand is not on the foregrip" with. Measured on every frame the body's hand is on a grip
 * node and the node the hand holds is known, at any weight; at the hip (weight 1) and while aiming (under 1) apart. */
typedef struct TfpArmDriveDrawn {
  uint32_t frames, held;          /* frames measured; of those, held on the grip */
  float m, most_m;                /* the wrist (rig node 13) from the node: last frame, the most while held */
  float turn, most_turn;          /* degrees between node 13's rotation and the node's: last, the most while held */
  float palm_m, most_palm_m;      /* the palm (0.05 m along node 13's X) from the node's palm point (0.05 m along its X) */
  float curl, least_curl;         /* degrees, the fingers' curl: middle and index, joints 1 to 2, X to X, their mean; last, the
                                   * least while held; -1: the finger joints are not known */
  float own_m;                    /* the wrist from the gun's own grip node, last frame; -1: the gun has none */
} TfpArmDriveDrawn;
typedef struct TfpArmDriveGrip {
  uint32_t frames, held;          /* driven frames with the grip switched on; of those, held on the grip */
  uint32_t state;                 /* TFP_ARM_GRIP_* of the last frame */
  uint32_t nodes, units;          /* grip nodes found on the gun's units, and those units, in the last frame */
  bool attachment;                /* the node in use is on an attachment, not on the gun itself */
  bool found;                     /* a node is in use */
  float body_m;                   /* the body's left hand from the node in use, last frame */
  float to_m, most_to_m;          /* the drawn hand from the grip as drawn: last frame, and the most while held */
  float step_degrees, limit_degrees; /* the largest turn of a written joint in one frame, and that frame's allowance */
  float weight;                   /* last frame */
  /* round 26 (what the next game run settles) */
  uint32_t cut;                   /* frames a joint or the shoulder was held back by its limit */
  uint32_t out_of_reach, too_far; /* frames the grip was not taken: beyond the arm's reach, or too far from the drawn hand */
  float reach, most_reach;        /* the grip from the drive's shoulder in arm lengths: last frame, and the most while held */
  float shoulder_m, most_shoulder_m; /* the shoulder brought forward to reach it: last frame, and the most while held */
  float held_step_degrees;        /* the largest turn of a written joint in a frame held on the grip (steady holding) */
  float body_degrees;             /* the largest turn of the drive's own arm joints in one frame while the reach was in force */
  bool drawn;                     /* the drawn hand was measured against the gun as evaluated for the draw (hip or aim below) */
  TfpArmDriveDrawn hip, aim;      /* round 36b: at the hip (the drive's weight 1) and while aiming or fading (under 1) */
  /* round 36: the gun's units as the last grip search saw them, and which node the hand holds and the body's is on */
  uint32_t tree_units;            /* the gun, its attachments, and units from elsewhere mounted on its nodes */
  uint32_t listed;                /* of them in unit[] (the first TFP_ARM_GRIP_LIST) */
  TfpArmDriveGripUnit unit[TFP_ARM_GRIP_LIST];
  int32_t target_unit, gate_unit; /* unit[] indices: the node the hand holds, the node the body's hand is on (-1: none) */
  uint32_t target_node, gate_node;
  /* round 38b: the gate */
  uint32_t gate;                  /* TFP_ARM_GATE_* of the last frame */
  float gun_mps;                  /* the body's hand against the gun over the last ~80 ms, last frame; -1: not known */
  float most_held_mps;            /* the most of that while held */
  uint32_t taken, let_far, let_fast, let_action; /* times the grip was taken, and let go for each reason */
  /* round 42b: the game's IK target (tfp_arm_drive_set_game_ik) */
  bool ik_on;                     /* switched on */
  uint32_t ik_why;                /* TFP_GIK_* of the last frame (src/game_ik.h; 0: moved or easing) */
  float ik_share;                 /* how far the gun's IK_left is on its way to the grip, last frame (0 to 1) */
  float ik_m;                     /* the grip's node from where the game keeps the gun's IK_left, last frame it was read */
  uint32_t ik_hand, ik_hand_own;  /* of ik_frames: with a support-hand offset (tfp_arm_drive_set_support_hand); aimed at the gun's own IK_left moved by
                                   * one (no grip fitted), easing back included */
  uint32_t ik_frames, ik_full;    /* frames the node was moved; of those, all the way onto the grip */
  uint32_t ik_writes, ik_restores;/* writes of the node; times the game's own record went back */
  uint32_t ik_alone;              /* round 63: frames the game's IK target ran with the drive off (Animated arms off) */
  bool vertical;                  /* the grip held is a vertical one (its node's Y runs down the gun), last frame */
  uint32_t thumb_straight;        /* frames the hand was closed with the straight thumb (tfp_arm_drive_set_grip_thumb) */
} TfpArmDriveGrip;
void tfp_arm_drive_grip_take(TfpArmDriveGrip *out);
/* "the gun's units: 2, 2 with a grip node: [0] the gun e5796355a8fd67e0, 39 nodes, grip node 13; [1] on [0] node 17
 * (7950e36e) f9df21c8e52cac95, 13 nodes, grip node 8". Resources are the units' 64-bit name hashes (filediver's), the
 * name in brackets is that of the node a unit hangs on, grip nodes are those named 67C94E4B; "[2] from elsewhere, on
 * [0] ..." is a unit that is not the gun's child but hangs on one of its nodes. only_changed: NULL when the list is the one
 * last returned with only_changed (which node the hand holds is in the Grip: line). A static buffer. */
const char *tfp_arm_drive_grip_units_line(const TfpArmDriveGrip *grip, bool only_changed);
/* "60 frames, 60 held: on the attachment's grip (2 grip nodes on 3 units), the body's hand 0.002 m from it; hand 0.000 m from
 * the grip (most 0.004), largest joint step 3.1 degrees (allowed 12.0), weight 1.00; reach 1.05 of the arm (most 1.08), shoulder
 * forward 0.047 m (most 0.065), held step 0.4 degrees, the body's arm turned 2.0 degrees, 0 frames cut, not taken: 0 out of reach,
 * 0 too far". A static buffer. */
const char *tfp_arm_drive_grip_line(const TfpArmDriveGrip *grip);
/* Round 38b, a line of its own beside it ("Grip: gate: ..."): why the hand is held or not, "held, the body's hand with the
 * gun (0.092 m from the nearest grip node, 0.02 m/s against the gun); taken 1, let go 0 far, 1 fast, 0 for an action; most
 * 0.21 m/s held". A static buffer. */
const char *tfp_arm_drive_grip_gate_line(const TfpArmDriveGrip *grip);
/* Round 36b, a line of its own so that say()'s 700 characters cut nothing: "as drawn at the hip (60 frames, 60 held): the hand
 * 0.000 m from the grip (most 0.001), turned 2.1 degrees (most 4.0), palm 0.002 m (most 0.004), fingers curled 65.0 degrees
 * (least 64.2), 0.084 m from the gun's own node; while aiming (30 frames, 30 held): ...". NULL: nothing measured. A static buffer. */
const char *tfp_arm_drive_grip_drawn_line(const TfpArmDriveGrip *grip);
/* Round 42b, a line of its own ("Grip: hand: ..."): which path holds the hand. "held by the game's IK, its target (the gun's
 * own IK_left) moved onto the fitted grip: 52 of 52 frames (51 all the way), 0.124 m from where the game keeps it; 1 write,
 * 0 put back", or "the mod's reach alone; the game's IK target stays on the gun's own IK_left: <why>". NULL: no frames. */
const char *tfp_arm_drive_grip_ik_line(const TfpArmDriveGrip *grip);
const char *tfp_arm_drive_grip_state_name(uint32_t state);

/* Round 67 (docs/design/specs/2026-11-29-foregrip-direct.md "Round 67"): the user saw the left hand off a fitted grip with
 * Animated arms off and on while every Grip line said it was held, because every one of those numbers was of something
 * this mod set itself (the gun's IK_left, the rig's node 13 read back straight after its own write) or of the third-person
 * body. The probe below measures the hand that is drawn: the first-person rig's left hand (node 13) and the glove's bone on
 * it, against the fitted grip's node, at three points of the same primary draw: the hook's entry (the pose the game made,
 * before any write of this mod), after this mod's writes (the moment the draw is forwarded), and once the draw has
 * returned (tfp_arm_drive_after_draw: whatever ran inside it). Reads only; once a second in the log. */
typedef struct TfpArmDriveVisPoint {
  uint32_t n;                     /* frames measured at this point */
  float m, least_m, most_m;       /* the distance in the last of them, the least and the most */
} TfpArmDriveVisPoint;
enum { TFP_ARM_VIS_ENTRY = 0, TFP_ARM_VIS_WRITTEN, TFP_ARM_VIS_DRAWN, TFP_ARM_VIS_POINTS };
enum { TFP_ARM_VIS_ARM_NODES = 5 };
typedef struct TfpArmDriveVisible {
  uint32_t frames;                /* primary draws in the native view of the local player's rig (the camera on its eye) */
  uint32_t drive_frames;          /* of them with Animated arms on (the mod's arm copy) */
  uint32_t no_grip;               /* of them with no fitted grip node to measure against */
  uint32_t skin_frames;           /* fitted grip draws prepared through skin carry */
  bool reach_on;                  /* Animated arms off: the mod's left-arm reach is switched on (tfp_arm_drive_set_visible_hand) */
  uint32_t reach_frames, reach_held; /* Animated arms off: frames the mod's left-arm reach was in force; of them at full weight */
  uint32_t arm_units, hand_bones; /* last frame: glove and sleeve units on the rig; of them with a bone on the rig's left hand */
  TfpArmDriveVisPoint hand[TFP_ARM_VIS_POINTS];  /* rig node 13 from the fitted grip's node. Skin frames only contribute at entry. */
  TfpArmDriveVisPoint hand_turn[TFP_ARM_VIS_POINTS]; /* round 67b: rig node 13's turn from the fitted grip's node, degrees */
  uint32_t let_go;                /* round 67b: frames the reach let go because the game's own hand was away (TFP_ARM_VIS_LET_GO_M) */
  TfpArmDriveVisPoint glove[TFP_ARM_VIS_POINTS]; /* the glove's bone on the left hand from the grip's node */
  float glove_off_m;              /* the most of that bone from rig node 13 once the draw returned */
  TfpArmDriveVisPoint own;        /* at the entry: rig node 13 from the gun's own IK_left where the game keeps it */
  uint32_t ik_kept, ik_rewritten; /* at the entry with the gun's IK_left moved by this mod: its record still this mod's, or the
                                   * game's since (its own animation writes it every frame) */
  uint32_t reposed;               /* frames rig node 13 was more than 1 cm from where this mod's writes left it, once the draw returned */
  bool has_camera;
  float camera[3];                /* the hand less the grip along the camera's right, up and forward, once the draw returned, last frame */
  /* round 68: the last frame's matrices in the gun root's frame (rows X, Y, Z, origin: 12 floats), for the frames line: the
   * fitted grip's node, the hold the reach aims at (the node with the hand's pose, src/grip_pose.h), the rig's hand at each
   * point and the camera; has_frame bit i: 0 node, 1 hold, 2..4 the hand at the points, 5 camera */
  uint32_t has_frame;
  float frame[6][12];
  /* round 70: the rig's left arm in the camera's frame (right, forward, up) at the entry and as written (has_arm bits 0 and 1):
   * nodes 7 (the root), 10 (shoulder), 11, 12 (elbow), 13 (hand); the root's axes at the entry; joint 1 of the map (node 11)
   * and its parent; the reach's style in force (src/grip_hold.h), the hold's turn and tilt in degrees */
  uint32_t has_arm, joint1, joint1_parent;
  float arm[2][TFP_ARM_VIS_ARM_NODES][3], root_axes[3][3];
  bool natural, thumb_forward, anchored, has_body_shoulder;
  unsigned pole; /* TFP_REACH_POLE_* in force */
  float hold_turn, hold_tilt, body_shoulder[3]; /* the body's l_shoulder in the camera's frame at the entry */
  /* round 73, the float: the most any of the gun's mounted units (the gun on the rig's socket, its attachments, units mounted on
   * it from elsewhere) is from where its parent's node and its own local record put it, at the three points (measured with or
   * without a fitted grip); float_parts: the units measured in the last frame. tree_frames: frames in which this mod brought the
   * gun's units up to date after its writes; tree_updates: the units it updated */
  TfpArmDriveVisPoint float_m[TFP_ARM_VIS_POINTS], float_deg[TFP_ARM_VIS_POINTS]; /* the attachments on the gun (and units mounted on it) */
  TfpArmDriveVisPoint gun_m[TFP_ARM_VIS_POINTS], gun_deg[TFP_ARM_VIS_POINTS];     /* the gun on the rig's socket */
  uint32_t float_parts, tree_frames, tree_updates;
} TfpArmDriveVisible;
void tfp_arm_drive_visible_take(TfpArmDriveVisible *out);
/* Round 67b: how many of the two lines the log says for a second's measure: 2 in a second with a fitted grip node; with none,
 * 1 when that starts (the first such second after one with a grip, or the first ever) and 0 after; 0 for a second with no
 * draw measured (*told_none, the caller's, unchanged). */
unsigned tfp_arm_drive_visible_parts(const TfpArmDriveVisible *v, bool *told_none);
/* Round 67b: the reach (visible_hand_on.txt) lets go when the game's own pose of the rig's left hand, at the hook's entry, is
 * more than this from both the fitted grip's node and the gun's own IK_left (an action the game does not flag: an ammo
 * check, a melee, a throw or stim with put-away off, a climb, an emote). At rest it is some 0.12 m from a vertical grip and
 * on the IK_left. */
#define TFP_ARM_VIS_LET_GO_M .25f
/* part 0: "Grip: visible hand: Animated arms off (...); the rig's arms are drawn (the camera on its eye); the rig's left hand
 * (node 13) from the fitted grip's node: at the hook's entry (the game's pose) 0.124 m (...), after this mod's writes 0.000 m
 * (...), once the draw returned 0.000 m (...) (moved after the writes on 0 frames); reading: ..."; part 1: the glove's bone at
 * the same points, the rig's hand from the gun's own IK_left at the entry, whether the game rewrote the IK_left, and the
 * hand's offset from the grip along the camera's axes. Static buffers; NULL: nothing for that part. */
const char *tfp_arm_drive_visible_line(const TfpArmDriveVisible *v, unsigned part);
/* Round 68: "the fitted grip's node X(..) Y(..) Z(..) @(..); the hold ...; the hand at the entry / written / drawn ...; the
 * camera ...", each in the gun root's frame (X right, Y forward, Z up), the last frame of the second. NULL: none measured. */
const char *tfp_arm_drive_visible_frames_line(const TfpArmDriveVisible *v);
/* Round 70: "root 7 axes X(..) Y(..) Z(..); node 11 is joint 1's (parent node N); entry root 7(..) shoulder 10(..) node 11(..)
 * elbow 12(..) hand 13(..); written ...; elbow ..., hold ... (turn T, tilt T deg), thumb ...", positions in the camera's frame
 * (right, forward, up), the last frame of the second. NULL: none measured. */
const char *tfp_arm_drive_visible_arm_line(const TfpArmDriveVisible *v);
/* Round 70: the left arm's reach with Animated arms off: pose_pole bends the elbow to the side the game's own pose has it on
 * (src/offhand_grip.h TfpOffhand.pose_pole), natural_hold turns the hand about the handle to the game's own elbow
 * (src/grip_hold.h), thumb_forward lays the straight thumb along the gun's forward beside the handle instead of up it.
 * All off: round 69's reach. Animated arms on (the drive's reach) keeps round 69's in every case. */
enum { TFP_REACH_POLE_FIXED = 0, TFP_REACH_POLE_POSE, TFP_REACH_POLE_EYE };
void tfp_arm_drive_set_reach_style(unsigned pole, bool natural_hold, bool thumb_forward);
/* Round 70: the shoulder the reach with Animated arms off hangs the left arm from, in the camera's frame (metres right, forward,
 * up; src/offhand_grip.h TfpOffhand.anchor); NULL: the rig's own shoulder (round 69), which the placement moves with the gun. */
void tfp_arm_drive_set_reach_shoulder(const double *eye);
/* Round 71: with keep the alone reach's writes (Animated arms off) stay in the rig after the primary draw and go back before
 * the next write (src/write_point.h keep) instead of at once: the left arm only, which the game's update does not read.
 * tfp_arm_drive_keep_written answers the write point once a draw has returned (game thread); _kept_take: how many since. */
void tfp_arm_drive_set_reach_keep(bool keep);
/* Round 81: with quiet the alone reach's put-back right after the primary draw (Animated arms off) writes the game's records
 * back bit for bit but evaluates nothing (no World.update_unit of the rig, its arm units or the gun): in the game that update
 * queues a skin message per mesh with the game's pose into the next frame's message pool, which the render side may apply
 * after the reach's (docs/design/specs/2026-11-29-foregrip-direct.md, "Round 81"). The worlds keep the reach until the
 * game's own evaluation of the next frame. Every other put-back (a let-go, a refusal, the release, put_back=next) evaluates. */
void tfp_arm_drive_set_reach_quiet(bool quiet);
/* Round 73: after this mod's writes in a frame (the gun's IK_left, the reach, the drive), every unit of the gun not where its
 * parent puts it is updated, parents first, so the gun's attachments and the hand stay on the gun (the user's "float"). Off
 * (the feel build's reach_try.txt tree=off): as up to round 72. On by default. */
void tfp_arm_drive_set_tree_refresh(bool on);
/* Round 80b (src/piece_drop.h): the arm pieces' collar nodes kept `metres` lower along the eye's down while the drive drives
 * (0: the game's records back). sockets: 0 the rig nodes tfp_piece_drop_takes_name names, else bit n for rig node n (a
 * test); pieces: 0 the undergarment layer's (tfp_piece_drop_takes_piece), else bit i of the bound arm units (a test). */
void tfp_arm_drive_set_piece_drop(float metres, uint64_t sockets, unsigned pieces);
/* Since the last call: driven draws with a node held lower, draws that wrote, records written, pieces refused, records given
 * back; held: records held lower now. */
typedef struct TfpArmPieceDrop { uint64_t frames, writes, nodes, refused, restored, held; } TfpArmPieceDrop;
void tfp_arm_drive_set_return_drop(float metres);
unsigned tfp_arm_drive_collar_held(void);
unsigned tfp_arm_drive_collar_scene(uint64_t world, float return_metres, bool allow_hip);
void tfp_arm_drive_piece_drop_counts(TfpArmPieceDrop *out);
/* Round 80b: the bound arm units (appearance layer, slot), for the log; the count. */
unsigned tfp_arm_drive_arm_units(uint32_t *refs, uint8_t *layers, uint8_t *slots, unsigned max);
/* Round 73: "the gun's N units from where their parents put them: at the hook's entry M m / D deg (most M m / D deg), after this
 * mod's writes ..., once the draw returned ...; brought up to date on F frames (U units)". NULL: nothing measured. */
const char *tfp_arm_drive_visible_float_line(const TfpArmDriveVisible *v);
bool tfp_arm_drive_keep_written(void);
/* Round 74 (src/copy_watch.h): the glove bone's and the rig hand's translations in their world arrays; the count. */
unsigned tfp_arm_drive_watch_targets(uint64_t out[2]);
/* Round 74 (src/skin_patch.h): the world arrays of the rig and its arm units (the reach's meshes); the count. */
unsigned tfp_arm_drive_skin_worlds(uint64_t *out, unsigned max);
void tfp_arm_drive_set_plant_skin(bool on);
void tfp_arm_drive_set_redress_skin(bool on);
void tfp_arm_drive_set_fitted_plant(bool on);
void tfp_arm_drive_set_fitted_reload_return(bool on);
void tfp_arm_drive_set_fitted_reload_chain(bool on);
void tfp_arm_drive_set_cover_elbow(bool on);
void tfp_arm_drive_set_fitted_skin(bool on, bool fit_in_socket);
void tfp_arm_drive_set_skin_sink(uint64_t rig_worlds);
const TfpArmSkinFrame *tfp_arm_drive_skin_pose(void);
uint64_t tfp_arm_drive_skin_scene(uint64_t world);
typedef enum TfpCarryTrialResult { TFP_CARRY_TRIAL_IDLE, TFP_CARRY_TRIAL_APPLIED, TFP_CARRY_TRIAL_REFUSED } TfpCarryTrialResult;
TfpCarryTrialResult tfp_arm_drive_carry_pool(uintptr_t world, uint64_t now, TfpCarryIndexedWriter writer,
                                           const TfpArmSkinFrame *prepared_skin);
void tfp_arm_drive_reset_carry(void);
void tfp_arm_drive_set_magazine_lift(bool enabled, TfpCarryAddWorker add_worker);
enum { TFP_LIFT_WRIST = TFP_QUEUE_APPEND + 1, TFP_LIFT_COPY,
       TFP_LIFT_NO_WORKERS, TFP_LIFT_OTHER_WORKERS, TFP_LIFT_EMPTY_SKIN_WORKER, TFP_LIFT_BUSY_SKIN_WORKER,
       TFP_LIFT_SKIN_PACKET, TFP_LIFT_SERIAL, TFP_LIFT_COUNT };
const uint32_t *tfp_arm_drive_lift_queue_counts(void);
bool tfp_arm_drive_body_skin_scene(uint64_t world, uint64_t binding, uint64_t rig_worlds,
                                  uint32_t ref, const TfpArmSkinMesh *meshes);
uint64_t tfp_arm_drive_kept_take(void);
/* Round 82 (src/private_arms.h, a prototype behind private_arms.txt): the private arms unit (its 32-bit reference; 0: none).
 * tfp_arm_drive_private_frame, at the drive's write point after the drive (src/render_slot.c ops_render), sets its records
 * so that its world matrices are the local player's first-person rig's, then World.update_unit on it alone; every unit
 * proven first (the rig's resource, 63 nodes each, both in the world being rendered, the private unit linked to nothing).
 * Game thread. */
typedef struct TfpArmPrivateStats {
  uint64_t calls, frames, written; /* frames: posed and updated; written: records set */
  uint64_t no_rig, dead, other_world, bind, refused, faults; /* why a call did not pose it */
  uint64_t native;                 /* posed frames in the native first-person view (camera kind 6) */
  float gap_m, gap_degrees;        /* the largest readback gap, the private unit's world matrices from the rig's, after the update */
  bool followed;                   /* the last call posed it */
} TfpArmPrivateStats;
void tfp_arm_drive_set_private(uint32_t ref);
void tfp_arm_drive_private_frame(uint64_t world);
void tfp_arm_drive_private_take(TfpArmPrivateStats *out); /* and starts the counts again; followed is kept */
/* The private unit's world matrix array (for the skin messages' record, src/skin_patch.h); 0: none or dead. */
uint64_t tfp_arm_drive_private_worlds(void);
/* The local player's first-person rig (its reference; 0: not proven), the camera kind, and the arm units bound to it (the
 * avatar's sleeves, gloves and gauntlets linked to the rig node to node; at most max): what the tick hides while the private
 * arms are shown. Reads only. */
unsigned tfp_arm_drive_private_source(uint32_t *rig, unsigned *camera_kind, uint32_t *arms, unsigned max);
/* Arm shadows (src/arm_shadow.h, docs/design/specs/2026-12-07-arm-shadows.md): what the tick needs of the local player's
 * arm pieces (appearance slots 6 and 7 of each layer) and body. Reads only, through the snapshot and the unit registry. */
typedef struct TfpArmShadowPiece {
  uint32_t ref;           /* the piece's reference (0: none in this slot) */
  bool alive;             /* resolved in the unit registry, in the body's world */
  bool on_body, casts;    /* hung on the body (parent +0x1D0, its external worlds the body's); any mesh with the shadow pass */
  uint32_t nodes;
} TfpArmShadowPiece;
typedef struct TfpArmShadowScene {
  uint32_t body, rig, camera_kind;
  bool seated, body_casts;
  uintptr_t world;
  unsigned count;
  TfpArmShadowPiece pieces[6];
} TfpArmShadowScene;
bool tfp_arm_drive_shadow_scene(TfpArmShadowScene *out);
/* The copy's links: which body node each of a piece's nodes follows (src/arm_shadow.h tfp_arm_shadow_map, from the piece's
 * link words on its mount now and the mount's and the body's node names). false: a unit not readable or over the bound. */
bool tfp_arm_drive_shadow_map(uint32_t piece, uint32_t body, int16_t *map, unsigned max, unsigned *nodes, unsigned *linked, unsigned *missing);
/* A copy as it is: alive, hung on the body (parent the body, external worlds the body's), and the readback's gap (metres,
 * src/arm_shadow.h tfp_arm_shadow_gap; -1 when not compared). */
bool tfp_arm_drive_shadow_copy(uint32_t copy, uint32_t body, const int16_t *map, unsigned nodes, bool *on_body, float *gap);
/* The copy's pass bits: drawn, any mesh in the camera's pass (bit 1); casts, any in the shadow pass (bit 2). false: unreadable. */
bool tfp_arm_drive_shadow_passes(uint32_t copy, bool *drawn, bool *casts);
/* A freshly spawned copy is the piece's twin: the same node count and the same node names in the same order. Checked before
 * anything is linked: World.link_unit and Unit.set_local_pose on a node the unit does not have fault in the engine. */
bool tfp_arm_drive_shadow_twin(uint32_t copy, uint32_t piece);
#define TFP_REACH_SHOULDER_EYE {-.15, -.02, -.32}
#define TFP_REACH_SHOULDER_ANCHORED true
/* Round 70: the defaults (the feel build's reach_try.txt changes them live, a test) */
#define TFP_REACH_POLE TFP_REACH_POLE_EYE
#define TFP_REACH_NATURAL_HOLD true
#define TFP_REACH_QUIET false /* round 81: the lever's default (arm_points.txt): reach_try.txt put_back=locals; the default build's reach is quiet (src/write_point.h want.early) */
#define TFP_REACH_KEEP false /* round 71: put back after the draw unless reach_try.txt says put_back=next */
#define TFP_REACH_THUMB_FORWARD true
/* After the primary draw has returned (src/render_slot.c, before tfp_arm_drive_after_render, on every draw the hook acted on):
 * the probe's third point. Reads only. */
void tfp_arm_drive_after_draw(void);
/* Round 67: with the drive off (Animated arms off, the alone path of tfp_arm_drive_set_game_ik_alone) the left arm of the
 * first-person rig (nodes 10, 12, 13) is reached onto the fitted grip's node by the drive's own two-bone reach, on the
 * game's own pose of it, the fingers closed round the grip (the straight thumb on a vertical one), eased in and out; let go
 * for a reload the game flags, a hold, a handgun, the gun away, another camera, and (round 67b) the game's own hand more
 * than TFP_ARM_VIS_LET_GO_M from the grip and the gun's IK_left; written at the primary draw and put back exactly after it
 * (nothing else of the rig: the socket and the eye stay the game's). Off at the start; round 67b: a test only, the binder
 * turns it on only when visible_hand_on.txt is beside the DLL. Off, nothing of it runs (round 63's Animated arms off). */
void tfp_arm_drive_set_visible_hand(bool on);

/* Round 78: a trace of the drawn weapon, one sample per driven frame, for the shake under sustained fire (the feel build's
 * shake_trace.txt; docs/design/specs/2026-11-29-mg-shake.md). Reads only what the drive already read. In the rig's eye's
 * frame (node 50, the game's camera): drawn: the socket (node 8) as this mod writes it, own: the game's own socket,
 * position (m) then rotation vector (degrees); root: the rig's root (node 7) position; body: the body's socket in the
 * drive's anchor frame; torso (when has_torso): the same socket in the body's shared shoulder ancestor's frame;
 * eye_turn: the eye's turn in the world since the last sample (degrees). */
typedef struct TfpArmShake {
  uint64_t now;
  uint32_t frame;
  float weight;
  bool fire, has_torso;
  float drawn[6], own[6], root[3], body[6], torso[6], eye_turn, kick[3]; /* kick: the camera's, through the trace's callback */
} TfpArmShake;
/* Round 78b: the third-person body's weapon socket (node 8's body counterpart) in the drive's anchor frame, metres, as the
 * last driven frame read it, with that frame's clock (the tick's, ms) and a count of driven frames that took one; false
 * before the first. For the kicks of the body's recoil that tell automatic fire (src/arm_weight.h tfp_arm_kick_step). */
bool tfp_arm_drive_body_socket(float out[3], uint64_t *now, uint32_t *frame);
void tfp_arm_drive_set_fire(bool down);
void tfp_arm_drive_set_shake_trace(bool on, void (*kick)(float out[3]));
unsigned tfp_arm_drive_shake_take(TfpArmShake *out, unsigned max);

/* Read-only samples at the arm drive's entry and after its writes. Six values
 * per pose give position in metres and rotation vector in degrees. Elbows
 * and wrists are relative to the receiver, which is relative to the camera.
 * The fitted grip node, reach target and wrist solved before planting are
 * optional positions in receiver space. fire_down is the sampled fire
 * button state for the tick. */
typedef struct TfpArmHands {
  uint64_t now, frame;
  uint32_t weapon;
  bool animated, written, planted, melee, has_grip, has_reach, fire_down, skin, reloading;
  float weight, left_plant, right_plant;
  float receiver[6], left_elbow[6], left_wrist[6], right_elbow[6], right_wrist[6];
  float grip_node[3], grip_target[3], grip_solved[3];
  bool carry_wrist_limited, raise_anchor_limited, shoulder_anchor_limited, shoulder_shift_limited, endpoint_limited, reload_path;
  float native_grip_gap, reload_home_gap, reload_carry_gap;
  bool has_mount_trace;
  float camera_world[6], eye_world[6], root_world[6], socket_world[6], receiver_world[6];
  bool has_camera_sample;
  TfpCameraDrawSample camera_sample;
  bool has_vault_mount;
  float vault_offset[3], vault_turn_degrees;
} TfpArmHands;
void tfp_arm_drive_set_hand_trace(bool on);
unsigned tfp_arm_drive_hand_take(TfpArmHands *out, unsigned max);
typedef struct TfpArmEjector {
  uint64_t now;
  uint32_t weapon;
  bool animated, reloading, fire_down;
  float entry[3], written[3];
} TfpArmEjector;
unsigned tfp_arm_drive_ejector_take(TfpArmEjector *out, unsigned max);
void tfp_arm_drive_watch_casing(bool enabled);
bool tfp_arm_drive_casing_candidate(uintptr_t renderer, uint32_t particle);
typedef enum {
  TFP_CASING_REFUSED, TFP_CASING_ALIGNED, TFP_CASING_CORRECTED, TFP_CASING_RESULTS
} TfpCasingResult;
TfpCasingResult tfp_arm_drive_align_casing(uintptr_t renderer, uint32_t particle, uintptr_t pose,
                                         const TfpGraftMatrix *queued, TfpGraftMatrix *aligned);
void tfp_arm_drive_note_scene_casing(uintptr_t renderer, uint32_t particle, uintptr_t pose, const TfpGraftMatrix *queued);
/* A zero renderer selects any pending event for timeout or state checks. */
bool tfp_arm_drive_scene_casing_pending(uintptr_t renderer);
typedef enum { TFP_SHELL, TFP_PUMP_SHELL, TFP_BELT_LINK } TfpEjectionKind;
TfpCasingResult tfp_arm_drive_take_scene_casing(uintptr_t renderer, uintptr_t *position_at, float position[3],
                                              TfpEjectionKind *kind, const char **reason);
void tfp_arm_drive_set_planted(bool on, unsigned stance, bool learn);
void tfp_arm_drive_set_sprinting(bool on);
void tfp_arm_drive_set_plant_melee(bool on);
/* Called on the game thread when the local avatar plays a native firearm strike. */
bool tfp_arm_drive_native_melee(uint32_t avatar, uint64_t now);
void tfp_arm_drive_stats(TfpArmDriveStats *out);
/* Round 85 (docs/design/specs/2026-11-29-foregrip-direct.md "Round 85"; src/arm_anchor.h): the drive's copy of the body's arms
 * (Animated arms on) hung from shoulders fixed in the camera's frame. on: each arm's hand keeps the copy's pose in node 7's frame,
 * the upper arm goes to the anchor (left_eye / right_eye: right, forward, up of the eye, metres) and the elbow bends down and out
 * as the eye sees it; the left hand's reach onto a fitted grip hangs from the same shoulder with round 70's hold. socket_game: the
 * weapon socket (rig node 8) is never written: the copy's arms are carried rigidly so its socket lands on the game's, so the gun
 * stays where the game and the placement put it and the eye the game seats by the socket is the game's (round 13). Off: as before
 * round 85. Taken on the next driven frame. */
void tfp_arm_drive_set_anchor(bool on, bool socket_game, const double left_eye[3], const double right_eye[3]);
typedef struct TfpArmDriveAnchor {
  uint64_t frames;          /* driven frames the rule ran on */
  uint64_t solved[2];       /* of them, the left and right arm re-hung */
  uint64_t refused;         /* an arm left as copied: no chain, not rigid, or no camera */
  uint64_t rebased;         /* the copy carried onto the game's socket (socket_game, the gun in the hands) */
  uint64_t socket_kept;     /* frames whose socket was left the game's */
  float hand_m[2], shoulder_m[2], elbow_m[2]; /* the largest moves from the copy's, left and right */
  uint32_t chain[2][3];     /* the rig nodes of each arm's upper arm, forearm and hand (0: not found) */
  uint32_t top[2];          /* the node under node 7 that carries each upper arm (the upper arm itself when it hangs from 7) */
  uint64_t guarded[2];      /* frames an arm kept less than all of the copy: its hand rose into the view (the view guard) */
  float least[2];           /* the least share kept (1: none guarded) */
} TfpArmDriveAnchor;
void tfp_arm_drive_anchor_take(TfpArmDriveAnchor *out); /* and starts the counts again */
const char *tfp_arm_drive_anchor_line(const TfpArmDriveAnchor *a); /* a static buffer: game thread only */
/* The log's words for an alignment taken or replaced: "aligned (weapon 472, at rest for 363 ms, layers 75:68:36,
 * confirmed, moved 0.213 m / 12.4 degrees from the one in use, eased); standing". A static buffer: game thread only. */
const char *tfp_arm_drive_align_line(const TfpArmDriveAlign *align);
const char *tfp_arm_drive_reason_name(uint32_t reason);
void tfp_arm_drive_reset_for_tests(void);
#endif
