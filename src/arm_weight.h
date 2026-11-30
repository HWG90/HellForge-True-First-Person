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
 * (MG-43, MG-206) the third-person body's arms and weapon swing 15 to 20 mm and 2 to 3 degrees from frame to frame against
 * the head (the body's own recoil animation), and the copy drew that onto the first-person arms at the hip: "the arms shake
 * like crazy". The game's own first-person pose has its own recoil, 3 to 4 mm and 0.2 to 0.5 degrees, and is what aiming
 * already shows. So while the fire button has been held for TFP_ARM_FIRE_HOLD_MS the copy gives way to it (the weight's
 * 120 ms fade), and comes back TFP_ARM_FIRE_LINGER_MS after the button is let go (the body's last recoil settles, and a
 * gap between bursts does not pump the copy in and out). A tap shorter than the hold (a single-shot weapon, or quick
 * taps of a semi-automatic) changes nothing: the copy and its kick show as before. The frame the button goes down counts
 * as 0 ms held (a long frame before it is not held time); a time that is not a number or not above 0 counts 0. */
#define TFP_ARM_FIRE_HOLD_MS 150.0f
#define TFP_ARM_FIRE_LINGER_MS 250.0f
typedef struct TfpArmFire { float held_ms, released_ms; bool down, sustained; } TfpArmFire;
static inline bool tfp_arm_fire_step(TfpArmFire *f, bool down, float dt_ms) {
  if (!(dt_ms > 0) || !isfinite(dt_ms)) dt_ms = 0;
  if (down) {
    f->held_ms = f->down ? f->held_ms + dt_ms : 0;
    f->released_ms = 0;
    if (f->held_ms >= TFP_ARM_FIRE_HOLD_MS) f->sustained = true;
  } else {
    f->released_ms = f->down ? 0 : f->released_ms + dt_ms;
    f->held_ms = 0;
    if (f->released_ms >= TFP_ARM_FIRE_LINGER_MS) f->sustained = false;
  }
  f->down = down;
  return f->sustained;
}
/* The weight's target: the copy is hidden while aiming (tfp_arm_aiming) or under sustained fire (tfp_arm_fire_step). */
static inline bool tfp_arm_hidden(bool aiming, bool sustained_fire) { return aiming || sustained_fire; }
#endif
