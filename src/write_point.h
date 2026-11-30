/* Round 69: where in the frame the arm drive writes the first-person rig (docs/design/specs/2026-11-29-foregrip-direct.md,
 * "Round 69"). Pure; the engine half is src/render_slot.c, the drive is src/arm_drive.c.
 *
 * Round 68 proved in the game that nothing written into the rig at the primary draw (application table +0x28) reaches the
 * screen, although the rig's matrices read back as written: the renderer has taken the frame's poses before that call.
 * Round 69 showed a 70-degree l_shoulder bend and the left hand's reach on the screen when the same writes are made before
 * the primary world's render preparation (application table +0x30, exe+0x318090, called at game+0xab76e8 just before the
 * draw), and also before update_scene and after update_animations (WorldAPI +0x420 / +0x3f0 in the game's update).
 *
 * The rule kept here, for every point:
 *   - only the chosen point runs the drive (tfp_arm_drive_render);
 *   - the primary draw then only forwards, and once it has returned the probe reads (after_draw) and the game's values go
 *     back (after_render), exactly as when the drive wrote at the draw;
 *   - a write that no primary draw followed is put back before the next write, or by tfp_write_point_release when the hook
 *     comes out, so the rig never keeps this mod's values into a frame the game evaluates. */
#ifndef TFP_WRITE_POINT_H
#define TFP_WRITE_POINT_H
#include <stdbool.h>
#include <stdint.h>

/* Round 73: END, after the main update's last engine call (WorldAPI +0x30 on the main world, game+0xab7646): after the
 * first-person rig's update (0x127a420) and before the Lua render callback and the render preparation. A lever only. */
/* END_BEFORE: the same call, this mod acting before it is forwarded (the slot is END's: TFP_WRITE_POINT_SLOTS). */
/* Round 74: RIG, once the first-person rig's update 0x127a420 has returned to its call at game+0xab6f11 (return game+0xab6f16):
 * a code hook on 0x127a420 (src/rig_hook.h), not an engine table slot; the earliest point after the game's last pose of the
 * first-person arm in the main update. */
enum { TFP_WRITE_POINT_DRAW = 0, TFP_WRITE_POINT_ANIM, TFP_WRITE_POINT_SCENE, TFP_WRITE_POINT_PREPARE, TFP_WRITE_POINT_END, TFP_WRITE_POINT_END_BEFORE,
       TFP_WRITE_POINT_RIG, TFP_WRITE_POINTS };
enum { TFP_WRITE_POINT_SLOTS = 4 }; /* the earlier points' slots: ANIM, SCENE, PREPARE, END (END_BEFORE shares END's) */

/* The drive, as the hook calls it. render: true when values were written that must go back (after_render). */
typedef struct TfpWritePointOps {
  bool (*render)(void *user, uint64_t world);
  void (*after_draw)(void *user);
  void (*after_render)(void *user);
  void *user;
  /* round 71: asked once a draw at an earlier point has returned with values written: true keeps them written (pending) to
   * the next write, the next draw or the release, which put them back first; NULL or false puts them back at once */
  bool (*keep)(void *user);
} TfpWritePointOps;

typedef struct TfpWritePoint {
  unsigned point;  /* TFP_WRITE_POINT_* */
  bool acted;      /* the chosen earlier point ran the drive this frame, and no primary draw has returned since */
  bool after;      /* values written that must go back */
} TfpWritePoint;

/* what the draw's end must do; missed (round 71): an earlier point is chosen and did not run before this draw, so the frame
 * shows the game's own pose (counted for the log: nothing else sees it) */
typedef struct TfpWritePointDraw { bool acted, after, missed; } TfpWritePointDraw;

static inline const char *tfp_write_point_name(unsigned point) {
  return point == TFP_WRITE_POINT_ANIM ? "after update_animations" : point == TFP_WRITE_POINT_SCENE ? "before update_scene"
       : point == TFP_WRITE_POINT_PREPARE ? "before the render preparation" : point == TFP_WRITE_POINT_END ? "after the main update's end" : point == TFP_WRITE_POINT_END_BEFORE ? "before the main update's end"
       : point == TFP_WRITE_POINT_RIG ? "after the first-person rig's update" : "at the primary draw";
}
/* Round 70: what the hook is to do, from the switches. animated: the Animated arms option (live); arms_draw: the file
 * arms_draw.txt beside the DLL (round 69's point, the draw, for Animated arms off too); visible_hand: the file
 * visible_hand_on.txt; lever: arm_points.txt (round 69's experiment: every earlier slot in, arm_write_point.txt chooses).
 *   - Round 73 (until round 81, below): by default the left hand's reach is off again (Animated arms off is round 63's: the game's IK target alone,
 *     at the draw, no extra slot). Why: on a busy machine up to half the drawn frames show the game's own arm instead (rounds
 *     71 and 72: a race with the game's own work that no write point of this mod wins yet), so the hand flickers.
 *   - visible_hand_on.txt: round 70's reach with Animated arms off, written before the render preparation, the point the screen
 *     shows (rounds 69 and 70). With arms_draw.txt too: at the draw (not shown).
 *   - Animated arms on: the drive's copy of the body's arms is written at the draw, where it is not shown, as before round 70.
 *     With the reach asked for the preparation's slot stays in, so the option can be switched off live (round 81's check: no
 *     more; the tick puts the slot in when the option is switched off, tfp_write_point_sync).
 * point: TFP_WRITE_POINTS when the lever's file chooses. slots: the earlier slots wanted (bit point - 1). */
/* rig (round 74): the code hook after the first-person rig's update goes in with the render hook (src/rig_hook.h); skin: the
 * code hook on the skin matrix copy (src/skin_patch.h); early (round 81): the workers' skin messages of the reach's meshes are
 * refilled as they are copied (src/skin_patch.h tfp_skin_early_refill), the reach's put-back after the draw evaluates nothing.
 *   - Round 81: the reach is on by default again. The flicker was the render side applying the workers' messages (the game's
 *     pose) before the reach is written: the pool holding them is handed over before the render preparation (round 81 probe:
 *     150 of 150 a second in an earlier pool at the write, up to 90 already read). With the early refill no message the render
 *     side applies carries the game's pose (0 of 300 captures under 8 busy loops against 132 of 300 without). The skin hook
 *     goes in with the preparation's slot whenever the reach runs there; visible_hand_off.txt beside the DLL switches it off. */
typedef struct TfpWritePointWant { unsigned point, slots; bool reach, rig, skin, early, anchor; } TfpWritePointWant; /* anchor: round 85 */
#define TFP_WRITE_POINT_ANIMATED TFP_WRITE_POINT_DRAW /* Animated arms on: round 70's verdict */
#define TFP_REACH_ON_BY_DEFAULT true /* round 81 (round 73 had it off) */
/* Round 81: whether the reach is asked for: visible_hand_on.txt asks, visible_hand_off.txt stops the default. */
static inline bool tfp_write_point_reach_asked(bool on_file, bool off_file) { return on_file || (TFP_REACH_ON_BY_DEFAULT && !off_file); }
static inline TfpWritePointWant tfp_write_point_want(bool animated, bool arms_draw, bool visible_hand, bool lever) {
  TfpWritePointWant w = {TFP_WRITE_POINT_DRAW, 0, visible_hand, false, false, false, false};
  if (lever) w.point = TFP_WRITE_POINTS, w.slots = (1u << TFP_WRITE_POINT_SLOTS) - 1, w.reach = visible_hand || !arms_draw, w.rig = w.skin = true;
  else if (visible_hand && !arms_draw && animated) w.point = TFP_WRITE_POINT_ANIMATED; /* round 81's check: main's Animated arms on */
  else if (visible_hand && !arms_draw) w.point = TFP_WRITE_POINT_PREPARE, w.slots = 1u << (TFP_WRITE_POINT_PREPARE - 1), w.skin = w.early = true;
  return w;
}
/* Round 85 (docs/design/specs/2026-11-29-foregrip-direct.md "Round 85"): Animated arms on before the render preparation, the copy
 * hung from shoulders fixed in the camera's frame (src/arm_anchor.h, anchor), its arm meshes' workers' skin messages refilled as
 * they are copied (round 81's early refill, extended to the copy's arms: the hook goes in) and its put-back quiet. animated_prepare:
 * asked for (TFP_ANIMATED_PREPARE_BY_DEFAULT; the feel build's files animated_prepare_on.txt / animated_prepare_off.txt beside the
 * DLL, and the lever anim_try.txt point=). arms_draw.txt keeps the draw for both settings. Without it, main's frame. */
#define TFP_ANIMATED_PREPARE_BY_DEFAULT true /* round 85: the default after its sessions (0 of 350 captures flickered under 8 busy loops; never filled the view at FOV 90 or 120) */
static inline bool tfp_write_point_animated_asked(bool on_file, bool off_file) { return on_file || (TFP_ANIMATED_PREPARE_BY_DEFAULT && !off_file); }
static inline TfpWritePointWant tfp_write_point_want_animated(bool animated, bool arms_draw, bool visible_hand, bool lever, bool animated_prepare) {
  TfpWritePointWant w = tfp_write_point_want(animated, arms_draw, visible_hand, lever);
  if (!lever && animated && animated_prepare && !arms_draw)
    w.point = TFP_WRITE_POINT_PREPARE, w.slots = 1u << (TFP_WRITE_POINT_PREPARE - 1), w.skin = w.early = w.anchor = true;
  return w;
}
/* Round 81's check: the skin hook, the early refill and the quiet put-back belong to the reach with Animated arms off alone;
 * with Animated arms on (the user's configuration) nothing of them goes in and the frame is main's: the drive at the draw,
 * no preparation slot (above). Animated arms is a live option, so the tick keeps what is in to the want of the moment:
 * tfp_write_point_sync says what goes in and out (the hook never comes out: it stays for the session, and then only
 * forwards: no meshes, no refill), tfp_write_point_live what runs with what is in (an earlier point whose slot is not in yet
 * writes at the draw and the reach waits: round 63's Animated arms off; the early refill only with the hook in).
 * tfp_write_point_hold_skin: the lever reach_try.txt skin_hook=out (the feel build, a test: the cost's comparison), the
 * hook kept out and so the early refill, the reach as round 75 had it. */
static inline TfpWritePointWant tfp_write_point_hold_skin(TfpWritePointWant w) { w.skin = w.early = false; return w; }
typedef struct TfpWritePointSync { unsigned slots_in, slots_out; bool skin_in; } TfpWritePointSync;
static inline TfpWritePointSync tfp_write_point_sync(unsigned have_slots, bool have_skin, TfpWritePointWant w) {
  const TfpWritePointSync s = {w.slots & ~have_slots, have_slots & ~w.slots, w.skin && !have_skin};
  return s;
}
typedef struct TfpWritePointLive { unsigned point; bool reach, early; } TfpWritePointLive;
static inline TfpWritePointLive tfp_write_point_live(unsigned have_slots, bool have_skin, TfpWritePointWant w) {
  TfpWritePointLive l = {w.point, w.reach, w.early && have_skin};
  if (w.point != TFP_WRITE_POINT_DRAW && w.point < TFP_WRITE_POINTS && w.point <= TFP_WRITE_POINT_SLOTS && !(have_slots & (1u << (w.point - 1))))
    l.point = TFP_WRITE_POINT_DRAW, l.reach = l.early = false;
  return l;
}
/* Between frames (the tick). A write left pending by the old point is not this frame's: it goes back at the next draw or write. */
static inline void tfp_write_point_set(TfpWritePoint *w, unsigned point) {
  const unsigned p = point < TFP_WRITE_POINTS ? point : TFP_WRITE_POINT_DRAW;
  if (p != w->point) w->acted = false;
  w->point = p;
}
/* When the hook goes in: nothing pending (whatever an earlier hook wrote was put back by the drive's release). */
static inline void tfp_write_point_reset(TfpWritePoint *w, unsigned point) {
  w->acted = w->after = false;
  w->point = point < TFP_WRITE_POINTS ? point : TFP_WRITE_POINT_DRAW;
}
/* The game's call of an earlier point `at` (game thread, its own call site): the drive runs if `at` is the chosen point. */
static inline void tfp_write_point_early(TfpWritePoint *w, unsigned at, uint64_t world, const TfpWritePointOps *ops) {
  if (at == TFP_WRITE_POINT_DRAW || at != w->point) return;
  if (w->after) ops->after_render(ops->user); /* the last write met no draw */
  w->after = ops->render(ops->user, world);
  w->acted = true;
}
/* The primary draw, before it is forwarded. */
static inline TfpWritePointDraw tfp_write_point_draw_begin(TfpWritePoint *w, uint64_t world, const TfpWritePointOps *ops) {
  TfpWritePointDraw d = {false, false, false};
  if (w->acted) { /* written at an earlier point of this frame: only forwarded here */
    d.acted = true, d.after = w->after;
    w->acted = w->after = false;
    return d;
  }
  if (w->after) ops->after_render(ops->user), w->after = false; /* a pending write from another point */
  if (w->point != TFP_WRITE_POINT_DRAW) {
    d.missed = true;
    return d;
  }
  d.acted = true;
  d.after = ops->render(ops->user, world);
  return d;
}
/* Once the primary draw has returned (also when it raised). Round 71: a write made at an earlier point may be kept to the
 * next write (ops->keep), never one made at the draw. */
static inline void tfp_write_point_draw_end(TfpWritePoint *w, const TfpWritePointDraw *d, const TfpWritePointOps *ops) {
  if (d->acted) ops->after_draw(ops->user);
  if (!d->after) return;
  if (w->point != TFP_WRITE_POINT_DRAW && ops->keep && ops->keep(ops->user)) w->after = true;
  else ops->after_render(ops->user);
}
/* The hook is coming out (game thread): a pending write goes back now. true: something was put back. */
static inline bool tfp_write_point_release(TfpWritePoint *w, const TfpWritePointOps *ops) {
  const bool pending = w->after;
  if (pending) ops->after_render(ops->user);
  w->acted = w->after = false;
  return pending;
}
#endif
