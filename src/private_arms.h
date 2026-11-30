/* Round 82: the private arms, a prototype behind a test file (private_arms.txt beside locked_view.json, read once a second;
 * docs/design/specs/2026-11-29-private-arms.md). Pure; the game halves are src/arm_drive.c (tfp_arm_drive_private_frame, at
 * the arm drive's write point) and src/mod_view.c (the tick: spawn, hide, destroy, through the engine's Lua).
 *
 * The flicker of rounds 71-75 is two copies of the drawn arm's skin per frame: the game's, made by update_scene's workers
 * from the game's pose of the first-person rig, and this mod's, made on the game thread by its World.update_unit after the
 * reach (src/skin_patch.h). A unit that no animation graph and no game code poses has only the second. So: a second unit of
 * the rig's own resource (0xd0cf4d493ca08bed), spawned unparented in the main world with its animation state machine off,
 * shown in the camera's pass while the game's rig and its arm units (sleeves, gloves, gauntlets) are hidden there; at the
 * write point, after this mod's own writes, its records are set so that its world matrices are the rig's (whatever wrote
 * them: the game, or the reach), then World.update_unit on it alone. The gun stays the game's, on the game's rig.
 *
 * Each node's local record: the rig's world matrix of that node in the rig's world matrix of its parent, the parent taken
 * from the private unit's own link words (mode 1 in the low half: the parent node in the high half; anything else a root of
 * its own, whose local record is the world matrix as it is: the private unit is linked to nothing). The record's last 16
 * bytes (scale and one word) stay the private unit's own. Matrices are the engine's: 4 x 4 of row axes, position in row 3,
 * world = local * parent's world. */
#ifndef TFP_PRIVATE_ARMS_H
#define TFP_PRIVATE_ARMS_H
#include "arm_graft.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TFP_PRIVATE_ARMS_MAX_NODES 64u
#define TFP_PRIVATE_ARMS_RESOURCE UINT64_C(0xd0cf4d493ca08bed) /* the first-person rig's unit (head_visibility.c RIG_RESOURCE) */
#define TFP_PRIVATE_ARMS_PAD_L UINT32_C(0x44E19D12)             /* g_l_shoulderpad (head_visibility.c RIG_PADS) */
#define TFP_PRIVATE_ARMS_PAD_R UINT32_C(0xCB0E1712)             /* g_r_shoulderpad */

/* The records that make the private unit's worlds the rig's. own: the private unit's records now (their last 16 bytes are
 * kept; a record whose first 48 bytes already are the wanted ones is not changed). out[i], changed[i] for every node.
 * Returns how many records changed, or -1 (nothing to write): a node count of 0 or over the bound, a parent at or after its
 * child, or a world matrix that is not rigid. */
static inline int tfp_private_arms_locals(const TfpGraftMatrix *rig_worlds, const uint32_t *links, unsigned n, const TfpGraftLocal *own,
                                          TfpGraftLocal *out, bool *changed) {
  if (!n || n > TFP_PRIVATE_ARMS_MAX_NODES) return -1;
  for (unsigned i = 0; i < n; ++i) {
    if (!tfp_graft_rigid(&rig_worlds[i])) return -1;
    if ((links[i] & 0xffff) == 1 && (links[i] >> 16) >= i) return -1;
  }
  int count = 0;
  for (unsigned i = 0; i < n; ++i) {
    const TfpGraftMatrix local = (links[i] & 0xffff) == 1 ? tfp_graft_relative(&rig_worlds[i], &rig_worlds[links[i] >> 16]) : rig_worlds[i];
    out[i] = own[i];
    tfp_graft_set_local(&out[i], &local);
    changed[i] = memcmp(&out[i], &own[i], 48) != 0;
    count += changed[i];
  }
  return count;
}
/* The largest distance (metres) and turn (degrees, into *degrees) between two arrays of world matrices: the readback. */
static inline float tfp_private_arms_gap(const TfpGraftMatrix *a, const TfpGraftMatrix *b, unsigned n, float *degrees) {
  float most = 0, turn = 0;
  for (unsigned i = 0; i < n; ++i) {
    float distance = 0, frobenius = 0;
    for (unsigned k = 0; k < 3; ++k) {
      const float d = a[i].values[12 + k] - b[i].values[12 + k];
      distance += d * d;
      for (unsigned j = 0; j < 3; ++j) {
        const float e = a[i].values[4 * k + j] - b[i].values[4 * k + j];
        frobenius += e * e;
      }
    }
    /* the turn from the difference of the two rotations (|A - B| = 2 sqrt 2 sin(t / 2)): no acos near 1, whose float noise is
     * some 0.06 degrees */
    const float half = sqrtf(frobenius) / 2.828427f;
    const float t = 2 * asinf(half > 1 ? 1 : half) * 57.29578f;
    if (sqrtf(distance) > most) most = sqrtf(distance);
    if (t > turn) turn = t;
  }
  if (degrees) *degrees = turn;
  return most;
}

/* What the tick does with the unit. want: the test file says on; follow: the rig is known (the local player's, in the
 * native first-person view or not); have: a unit was spawned; alive: it still is (a new world kills it). */
enum { TFP_PRIVATE_ARMS_KEEP = 0, TFP_PRIVATE_ARMS_SPAWN, TFP_PRIVATE_ARMS_DESTROY, TFP_PRIVATE_ARMS_FORGET };
static inline unsigned tfp_private_arms_step(bool want, bool follow, bool have, bool alive) {
  if (!want) return have ? (alive ? TFP_PRIVATE_ARMS_DESTROY : TFP_PRIVATE_ARMS_FORGET) : TFP_PRIVATE_ARMS_KEEP;
  if (have && alive) return TFP_PRIVATE_ARMS_KEEP;
  return follow ? TFP_PRIVATE_ARMS_SPAWN : TFP_PRIVATE_ARMS_KEEP;
}
/* The private unit is drawn (and the game's rig hidden) in the native first-person view (camera kind 6), and (session 1: the
 * game draws its rig in a swap's head-camera stretch and in a sprint too, so gating on kind 6 alone showed the game's armoured
 * arms there) while this mod's view holds a lease or an action hold, whatever the camera kind; with the private unit alive and
 * posed from the rig on the last frame. It is the game's rig's own pose, so it is drawn wherever the game's rig would be. */
static inline bool tfp_private_arms_shown(bool native_view, bool view_held, bool alive, bool followed) { return (native_view || view_held) && alive && followed; }
/* The private unit's own meshes that are hidden in every pass: the two shoulder pads (the head module hides the rig's). */
static inline bool tfp_private_arms_hide_mesh(uint32_t name_hash) { return name_hash == TFP_PRIVATE_ARMS_PAD_L || name_hash == TFP_PRIVATE_ARMS_PAD_R; }
/* The test file's text: absent, empty or starting with "off": off; anything else on. */
static inline bool tfp_private_arms_word(const char *text) { return text && text[0] && strncmp(text, "off", 3) != 0; }
/* Merge of rounds 81 and 82: which meshes the skin copy hook records this tick, and whether round 81's early refill (and round
 * 75's late refill at the write) runs on them. reach: the reach's meshes are wanted (round 81's default with Animated arms off,
 * or the reach_try.txt lever); early: the early refill as round 81 has it now; spawned / shown: the private unit exists / is
 * drawn with the game's rig and its arm units hidden in the camera's pass; private_worlds: its world array is readable.
 * Precedence: the private arms, while shown, replace the refill for the arms they draw: the game's rig and its arm units are
 * not drawn, so nothing of theirs is refilled, and the private unit's own messages (the game thread's, after this mod's
 * World.update_unit, already the reach) are only counted, never refilled; the early refill is off for that tick (its kept
 * frame is then stale and is not applied when it comes back on). Not shown (the gate let go, or private_arms.txt off), round
 * 81's refill of the game's rig is as it is without the private arms; a spawned unit's messages are counted only when the reach's
 * meshes are not wanted (round 82 as merged). */
enum { TFP_PRIVATE_SKIN_NONE = 0, TFP_PRIVATE_SKIN_REACH, TFP_PRIVATE_SKIN_PRIVATE };
typedef struct TfpPrivateSkinPlan { unsigned meshes; bool early, patch; } TfpPrivateSkinPlan;
static inline TfpPrivateSkinPlan tfp_private_arms_skin_plan(bool reach, bool early, bool spawned, bool shown, bool private_worlds) {
  if (spawned && shown && private_worlds) return (TfpPrivateSkinPlan){TFP_PRIVATE_SKIN_PRIVATE, false, false};
  if (reach) return (TfpPrivateSkinPlan){TFP_PRIVATE_SKIN_REACH, early, true};
  if (spawned && private_worlds) return (TfpPrivateSkinPlan){TFP_PRIVATE_SKIN_PRIVATE, false, false};
  return (TfpPrivateSkinPlan){TFP_PRIVATE_SKIN_NONE, early, true};
}
#endif
