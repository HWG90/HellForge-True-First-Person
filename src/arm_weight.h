/* Beyond retail and beyond the retired controller's per-action machine: how much of the body's arm animation the arm
 * drive shows. While the player aims the game's own first-person aim pose is the right one (seen in the game
 * 2026-11-23: with the body's arms copied, the rifle sank to the bottom of the view instead of rising to the
 * shoulder; the retired controller released its transfer on aim for the same reason). The weight moves linearly,
 * 120 ms from end to end, so nothing steps. */
#ifndef TFP_ARM_WEIGHT_H
#define TFP_ARM_WEIGHT_H
#include <math.h>
#include <stdbool.h>
#define TFP_ARM_WEIGHT_MS 120.0f
static inline float tfp_arm_weight_step(float weight, bool aiming, float dt_ms) {
  const float target = aiming ? 0.0f : 1.0f;
  if (!(weight >= 0)) weight = isnan(weight) ? target : 0;   /* a NaN starts from the target */
  if (weight > 1) weight = 1;
  if (!(dt_ms > 0)) return weight;
  const float step = dt_ms/TFP_ARM_WEIGHT_MS;
  if (weight < target) { weight += step; if (weight > target) weight = target; }
  else if (weight > target) { weight -= step; if (weight < target) weight = target; }
  return weight;
}
/* Whether the player is aiming, for the weight, each tick. The witnesses in order:
 *   - a motion runtime in phase ACTIVE (a pose lease runs and this tick's sample was taken): its action is AIM or ADS;
 *   - else the controller is holding the lease through an action: not aiming (the body's arms show through it);
 *   - else (no running lease while the game shows its own first-person aim: a hold ended by full aim or by its cap,
 *     the view switched on in the game's aim view; or a tick whose sample was refused) the player's own aim flags,
 *     the ones src/aim_markers.c uses, when they could be read this tick;
 *   - else what the previous tick answered. Never plain "not aiming": that showed the body's arms over the game's
 *     aim pose (the rifle sunk), for the whole aim or as a twitch. */
static inline bool tfp_arm_aiming(bool active, bool runtime_aim, bool holding, bool flags_read, bool flags_aim, bool previous) {
  if (active) return runtime_aim;
  if (holding) return false;
  return flags_read ? flags_aim : previous;
}
/* Round 78 (docs/design/specs/2026-11-29-mg-shake.md): sustained fire hides the copy too. Under a machine gun's fire
 * (MG-43, MG-206, M-105) the third-person body's arms and weapon swing 6 to 20 mm and 0.4 to 3 degrees from frame to frame
 * against the head (the body's own recoil animation), and the copy drew that onto the first-person arms at the hip: "the arms
 * shake like crazy". The game's own first-person pose has its own recoil, 2 to 4 mm and 0.1 to 0.5 degrees, and is what
 * aiming already shows. So under automatic fire the copy gives way to it (the weight's 120 ms fade), and comes back
 * TFP_ARM_FIRE_LINGER_MS after the button is let go (the body's last recoil settles, and a gap between bursts does not pump
 * the copy in and out).
 *
 * Round 78b: automatic fire is told by the body's recoil, not by the button's time alone. Round 78 took a button held
 * 150 ms; that also hid the copy for one held shot of a semi-automatic (R-63), a three-round burst (AR-23P), a charge
 * (RS-422), a beam (LAS-5), the flamethrower and a stratagem throw, where the body barely moves: the gun glided from the
 * copy's pose to the game's and back (5 to 10 cm) for nothing (round 78b session 1: 0.4 to 0.6 degrees a frame became 0.9
 * to 1.6). Now: a kick is the body's weapon socket (in the drive's anchor frame) moving at TFP_ARM_KICK_SPEED or faster
 * after it moved at less than half that (tfp_arm_kick_step); the kicks from the button going down to TFP_ARM_FIRE_SETTLE_MS
 * are the raise, the first shot's own and a burst's, and do not count; two later kicks no more than
 * TFP_ARM_FIRE_KICK_GAP_MS apart are automatic fire. In the recorded holds the automatic weapons qualified 360 to 600 ms
 * into the burst (30 and 60 frames a second), the others never (tests/arm_fire_fixture.h). A tap changes nothing: the
 * copy and its kick show as before. The frame the button goes down counts as 0 ms held (a long frame before it is not held
 * time); a time that is not a number or not above 0 counts 0. */
#define TFP_ARM_KICK_SPEED 0.6f          /* m/s */
#define TFP_ARM_FIRE_SETTLE_MS 250.0f
#define TFP_ARM_FIRE_KICK_GAP_MS 400.0f
#define TFP_ARM_FIRE_KICKS 2
#define TFP_ARM_FIRE_LINGER_MS 250.0f
typedef struct TfpArmKick { float at[3]; bool has, fast; } TfpArmKick;
/* One driven frame's body socket (metres, the anchor frame) and the time since the last: true on a kick. A frame with no
 * time is no sample (the next is measured from the last one taken); a position that is not a number starts over. */
static inline bool tfp_arm_kick_step(TfpArmKick *k, const float at[3], float dt_ms) {
  if (!isfinite(at[0]) || !isfinite(at[1]) || !isfinite(at[2])) { k->has = false; return false; }
  if (!k->has) { k->at[0] = at[0], k->at[1] = at[1], k->at[2] = at[2], k->has = true, k->fast = false; return false; }
  if (!(dt_ms > 0) || !isfinite(dt_ms)) return false;
  const float dx = at[0] - k->at[0], dy = at[1] - k->at[1], dz = at[2] - k->at[2];
  const float speed = sqrtf(dx * dx + dy * dy + dz * dz) / dt_ms * 1000.0f;
  k->at[0] = at[0], k->at[1] = at[1], k->at[2] = at[2];
  if (!k->fast && speed >= TFP_ARM_KICK_SPEED) { k->fast = true; return true; }
  if (speed < TFP_ARM_KICK_SPEED / 2) k->fast = false;
  return false;
}
typedef struct TfpArmFire { float held_ms, released_ms, since_kick_ms; int late_kicks; bool down, sustained; } TfpArmFire;
static inline bool tfp_arm_fire_step(TfpArmFire *f, bool down, bool kick, float dt_ms) {
  if (!(dt_ms > 0) || !isfinite(dt_ms)) dt_ms = 0;
  if (down) {
    if (!f->down) f->held_ms = 0, f->late_kicks = 0, f->since_kick_ms = 0;
    else f->held_ms += dt_ms, f->since_kick_ms += dt_ms;
    f->released_ms = 0;
    if (kick && f->down && f->held_ms >= TFP_ARM_FIRE_SETTLE_MS) {
      f->late_kicks = f->late_kicks > 0 && f->since_kick_ms <= TFP_ARM_FIRE_KICK_GAP_MS ? f->late_kicks + 1 : 1;
      f->since_kick_ms = 0;
    }
    if (f->late_kicks >= TFP_ARM_FIRE_KICKS) f->sustained = true;
  } else {
    f->released_ms = f->down ? 0 : f->released_ms + dt_ms;
    f->held_ms = 0, f->late_kicks = 0;
    if (f->released_ms >= TFP_ARM_FIRE_LINGER_MS) f->sustained = false;
  }
  f->down = down;
  return f->sustained;
}
/* The weight's target: the copy is hidden while aiming (tfp_arm_aiming) or under sustained fire (tfp_arm_fire_step). */
static inline bool tfp_arm_hidden(bool aiming, bool sustained_fire) { return aiming || sustained_fire; }
#endif
