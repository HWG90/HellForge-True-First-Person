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
 * to 1.6). Now: a kick is the body's weapon socket (in the drive's anchor frame) moving at 0.6 m/s or faster
 * after it moved at less than half that (tfp_arm_kick_step); the kicks from the button going down to TFP_ARM_FIRE_SETTLE_MS
 * are the raise, the first shot's own and a burst's, and do not count; two later kicks no more than
 * TFP_ARM_FIRE_KICK_GAP_MS apart are automatic fire. In the recorded holds the automatic weapons qualified 360 to 600 ms
 * into the burst (30 and 60 frames a second), the others never (tests/arm_fire_fixture.h). A tap changes nothing: the
 * copy and its kick show as before. The frame the button goes down counts as 0 ms held (a long frame before it is not held
 * time); a time that is not a number or not above 0 counts 0.
 *
 * Round 78c: the kick is told by where the socket goes, not how fast. Round 78b's kick (the socket at 0.6 m/s after under
 * half of it, per frame) depended on the frame rate: a coarse frame holds the recoil's kick (within one 16 ms frame at
 * 60 fps) and part of its return, so its mean speed falls under the threshold. Replayed at other rates
 * (tests/arm_weight_test.c fire_replay) it never told the Stalwart or the Liberator at 20 fps, missed or was late (up to
 * 2.7 s) for every automatic weapon at 30, and was late for the Stalwart up to 2.3 s at 45 and 1.6 s at 60. Now a kick is
 * a turn of the socket's path: the socket went TFP_ARM_KICK_TURN_M or more away from the last turn and then came back
 * TFP_ARM_KICK_TURN_M from the farthest point it reached (tfp_arm_kick_step). The positions alone decide it, whatever the
 * time between them; a recoil cycle (the kick out, the return) is two turns, and the frames see both at any rate that
 * shows the swing at all. Automatic fire: TFP_ARM_FIRE_KICKS turns from TFP_ARM_FIRE_SETTLE_MS on, each no more than
 * TFP_ARM_FIRE_KICK_GAP_MS after the last. One shot's kick and return (a held semi-automatic, the Quasar firing at the end
 * of its charge, a last round) are two turns at most, a burst's fall in its first 250 ms, the Scythe beam's sway turns by
 * 9.5 mm at most (hence 11), the flamethrower and a charge barely move and a throw moves one way. Replayed at 20 to 144 fps
 * the automatic weapons are told 320 to 625 ms into the hold from 45 fps up (730 at 30); at 20 fps a frame is about the
 * Stalwart's shot interval and the aliased swing can be as small as the Scythe's for a while: up to 1.3 s. */
#define TFP_ARM_KICK_TURN_M 0.011f       /* metres */
#define TFP_ARM_FIRE_SETTLE_MS 250.0f
#define TFP_ARM_FIRE_KICK_GAP_MS 400.0f
#define TFP_ARM_FIRE_KICKS 3
#define TFP_ARM_FIRE_LINGER_MS 250.0f
typedef struct TfpArmKick { float turn[3], peak[3], peak_m; bool has; } TfpArmKick;
static inline float tfp_arm_kick_distance(const float a[3], const float b[3]) {
  const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
  return sqrtf(dx * dx + dy * dy + dz * dz);
}
/* One driven frame's body socket (metres, the anchor frame) and the time since the last: true on a kick (a turn of the
 * socket's path). The time only says whether this is a new sample: a frame with no time is no sample; a position that is
 * not a number starts over (the next one is the first). */
static inline bool tfp_arm_kick_step(TfpArmKick *k, const float at[3], float dt_ms) {
  if (!isfinite(at[0]) || !isfinite(at[1]) || !isfinite(at[2])) { k->has = false; return false; }
  if (!k->has) {
    k->turn[0] = k->peak[0] = at[0], k->turn[1] = k->peak[1] = at[1], k->turn[2] = k->peak[2] = at[2];
    k->peak_m = 0, k->has = true;
    return false;
  }
  if (!(dt_ms > 0) || !isfinite(dt_ms)) return false;
  const float out = tfp_arm_kick_distance(at, k->turn);
  if (out >= k->peak_m) { k->peak[0] = at[0], k->peak[1] = at[1], k->peak[2] = at[2], k->peak_m = out; return false; } /* still going away */
  if (k->peak_m < TFP_ARM_KICK_TURN_M || tfp_arm_kick_distance(at, k->peak) < TFP_ARM_KICK_TURN_M) return false;
  k->turn[0] = k->peak[0], k->turn[1] = k->peak[1], k->turn[2] = k->peak[2]; /* the farthest point was a turn */
  k->peak[0] = at[0], k->peak[1] = at[1], k->peak[2] = at[2], k->peak_m = tfp_arm_kick_distance(at, k->turn);
  return true;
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
