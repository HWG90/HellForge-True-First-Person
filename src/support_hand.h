/* The support hand's offset (testers' request, December 2026): where the left hand lands on the weapon, moved per weapon and
 * per action, apart from the weapon's own placement. A custom weapon model can put its grip somewhere other than the
 * game's model, and the hand then holds the air beside it.
 *
 * What it moves. The drawn left hand is placed by the game's own left-hand IK onto the gun's own IK_left node
 * (src/game_ik.h), which this mod moves onto a fitted grip's node, and (Animated arms off, round 81) by the drive's reach
 * of the rig's left arm onto that same grip node (src/arm_drive.c). The offset is applied to that one target: the fitted
 * grip's node when a grip is fitted, the gun's own IK_left otherwise. Both arm modes take it, since both aim at that
 * target. Not applied: with "Align left hand to grip" off (nothing of the hand is this mod's then), for a handgun held in
 * one hand, and while the game's own action (a reload, a hold) has the hand.
 *
 * In which frame. x right, y forward, z up, along the gun's own axes (the gun root: +Y its forward, +Z its up), metres;
 * yaw about the gun's up, pitch about its right, roll about its forward, degrees, turned about the hand's own place.
 * So "1 cm forward" is along the barrel however the gun is held.
 *
 * Zero is today's behaviour exactly: tfp_sh_apply hands the target back bit for bit and the drive takes the same paths.
 *
 * Saved in support_hand.json beside settings.json (src/tfp_settings.h), never in settings.json: every build up to 0.7.2
 * refuses a settings.json with a member it does not know and writes its defaults over it. */
#ifndef TFP_SUPPORT_HAND_H
#define TFP_SUPPORT_HAND_H
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "action_select.h"

/* The editor's and the file's limits: a hand moved further than this is no longer holding the gun. */
#define TFP_SH_MOVE_M .15
#define TFP_SH_TURN_DEG 45.0
/* How fast a change of offset (another action, another weapon, a save) is taken up: the hand glides, never jumps. */
#define TFP_SH_EASE_S .15

/* All six present, finite and within the limits. NULL: false. */
static inline bool tfp_sh_valid(const TfpActionPlacement *p) {
  if (!p || (p->present & TFP_PLACE_ALL) != TFP_PLACE_ALL) return false;
  const double v[6] = {p->x, p->y, p->z, p->yaw, p->pitch, p->roll};
  for (int i = 0; i < 6; i++) {
    const double limit = i < 3 ? TFP_SH_MOVE_M : TFP_SH_TURN_DEG;
    if (!(v[i] == v[i]) || !(fabs(v[i]) <= limit)) return false;
  }
  return true;
}
static inline bool tfp_sh_zero6(const double v[6]) {
  for (int i = 0; i < 6; i++) if (v[i] != 0) return false;
  return true;
}
static inline void tfp_sh_of(const TfpActionPlacement *p, double out[6]) {
  out[0] = p->x, out[1] = p->y, out[2] = p->z, out[3] = p->yaw, out[4] = p->pitch, out[5] = p->roll;
}
static inline TfpActionPlacement tfp_sh_placement(const double v[6]) {
  TfpActionPlacement p = {v[0], v[1], v[2], v[3], v[4], v[5], TFP_PLACE_ALL};
  return p;
}

/* The offset in force for a weapon and action from the saved table (`profiles`, `count` rows, NULL: none), in the order the
 * weapon's own placement is found (action_select.c tfp_action_resolve, action_placement.lua:82-88): the weapon's own for this
 * action, else "__all"'s for it (Save all), else the weapon's own idle, else "__all"'s idle, else zero. One difference: the
 * weapon's ADS placement has no idle fallback (an ADS placement is measured from the sight, not from the weapon's hold), the
 * hand's has, since the hand's offset is along the gun's own axes in every action. *source (may be NULL): "own", "all",
 * "own idle", "all idle" or "none". action TFP_ACT_NONE: as idle. */
static inline void tfp_sh_resolve(const TfpActionProfile *profiles, size_t count, const char *key, TfpAct action, double out[6],
                                  const char **source) {
  static const char *const names[4] = {"own", "all", "own idle", "all idle"};
  for (int i = 0; i < 6; i++) out[i] = 0;
  if (source) *source = "none";
  if ((unsigned)action >= TFP_ACT_COUNT) action = TFP_ACT_IDLE;
  const char *keys[2] = {key, "__all"};
  for (int step = 0; step < 4; step++) {
    const char *want = keys[step % 2];
    const TfpAct a = step / 2 ? TFP_ACT_IDLE : action;
    if (!want || !*want || (step / 2 && action == TFP_ACT_IDLE)) continue;
    for (size_t r = 0; r < count; r++) {
      if (!profiles[r].id || strcmp(profiles[r].id, want) || !(profiles[r].has & 1u << a) || !tfp_sh_valid(&profiles[r].action[a])) continue;
      tfp_sh_of(&profiles[r].action[a], out);
      if (source) *source = names[step];
      return;
    }
  }
}

/* An offset kept to 0.01 mm and 0.001 degrees (what is saved, read and imported): finer than the hand can show, and the
 * shortest text of each number then has at most a handful of digits, so support_hand.json stays small. -0 is 0. */
static inline double tfp_sh_quantum(double v, double per) {
  const double q = round(v * per) / per;
  return q == 0 ? 0 : q;
}
static inline void tfp_sh_quantize(TfpActionPlacement *p) {
  p->x = tfp_sh_quantum(p->x, 1e5), p->y = tfp_sh_quantum(p->y, 1e5), p->z = tfp_sh_quantum(p->z, 1e5);
  p->yaw = tfp_sh_quantum(p->yaw, 1e3), p->pitch = tfp_sh_quantum(p->pitch, 1e3), p->roll = tfp_sh_quantum(p->roll, 1e3);
}

/* `now` towards `want` over `seconds` of a frame: the whole gap closes in TFP_SH_EASE_S at a steady rate (each axis in
 * step, so the hand moves in a straight line), and lands on `want` exactly. seconds <= 0 or not finite: no change;
 * reset: at once. */
static inline void tfp_sh_ease(double now[6], const double want[6], double seconds, bool reset) {
  if (reset) { for (int i = 0; i < 6; i++) now[i] = want[i]; return; }
  if (!(seconds > 0) || !isfinite(seconds)) return;
  double share = seconds / TFP_SH_EASE_S, gap = 0;
  for (int i = 0; i < 6; i++) gap = fmax(gap, fabs(want[i] - now[i]) / (i < 3 ? TFP_SH_MOVE_M : TFP_SH_TURN_DEG));
  /* a steady rate: the share of the largest axis' full range a frame, not of what is left (no exponential tail) */
  if (!(gap > share)) { for (int i = 0; i < 6; i++) now[i] = want[i]; return; }
  share /= gap;
  for (int i = 0; i < 6; i++) now[i] += (want[i] - now[i]) * share;
}
#endif
