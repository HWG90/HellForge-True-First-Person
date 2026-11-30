/* Round 85: the copy of the body's arms (Animated arms on) hung from shoulders fixed in the camera's frame (pure maths; nothing
 * here reads the game). docs/design/specs/2026-11-29-foregrip-direct.md "Round 85".
 *
 * Why. Round 69 found the point the screen shows (before the primary world's render preparation) and round 70 drew the drive's
 * copy of the body's arms there for the first time: at the user's hip placement the copied upper arm and elbow covered the lower
 * left third of the view. The copy is the body's arms seen from the body's head and moved by the alignment that puts the body's
 * weapon socket on the rig's: the placement (the gun higher and further forward than the body holds it) carries the body's
 * shoulders and upper arms up into the view with it. Round 70 solved the same for the reach with Animated arms off by hanging the
 * arm from a shoulder fixed in the camera's frame with the elbow down and out as the eye sees it; this is that rule for both arms
 * of the copy.
 *
 * What. Each arm's hand keeps the copy's pose in node 7's frame (position and turn: the body's forearm and hand motion, the
 * fingers with it), the upper arm's position goes to the anchor (the shoulder seen from the eye), and the upper arm and forearm
 * are swung, each by the shortest arc from the copy's (so the body's twist about each bone is kept), until the elbow is where a
 * two-bone arm from that shoulder to that hand bends towards the pole. A hand beyond the arm's reach (STRETCH of its length) pulls
 * the shoulder towards it by up to SHOULDER of the length (offhand_grip.h's rule) and is otherwise left short on the line to it.
 *
 * Frames: matrices are the engine's (rows are axes, the position in row 3, a node's world is its local times its parent's).
 * upper: the upper arm's local in node 7's frame; fore: the forearm's in the upper arm's; hand: the hand's in the forearm's. */
#ifndef TFP_ARM_ANCHOR_H
#define TFP_ARM_ANCHOR_H
#include "offhand_grip.h"

/* The shoulders and the elbows' pole in the camera's frame (right, forward, up), metres; the left one is round 70's reach's
 * (TFP_REACH_SHOULDER_EYE and its eye pole), the right one its mirror. */
#define TFP_ARM_ANCHOR_LEFT_EYE {-.15, -.02, -.32}
#define TFP_ARM_ANCHOR_RIGHT_EYE {.15, -.02, -.32}
#define TFP_ARM_ANCHOR_LEFT_POLE {-.35, -.15, -.92}
#define TFP_ARM_ANCHOR_RIGHT_POLE {.35, -.15, -.92}

typedef struct TfpArmAnchorResult {
  float hand_m;     /* the hand as solved from the copy's hand (0 unless out of reach) */
  float shoulder_m; /* the shoulder as solved from the copy's */
  float elbow_m;    /* the elbow as solved from the copy's */
} TfpArmAnchorResult;

/* A point and a direction given in the camera's frame (right, forward, up of `camera`, a matrix in node 7's frame) into node 7's
 * frame. */
static inline void tfp_arm_anchor_point(const TfpGraftMatrix *camera, const double eye[3], double out[3]) {
  for (unsigned j = 0; j < 3; ++j)
    out[j] = camera->values[12 + j] + eye[0] * camera->values[j] + eye[1] * camera->values[4 + j] + eye[2] * camera->values[8 + j];
}
static inline void tfp_arm_anchor_direction(const TfpGraftMatrix *camera, const double eye[3], double out[3]) {
  for (unsigned j = 0; j < 3; ++j) out[j] = eye[0] * camera->values[j] + eye[1] * camera->values[4 + j] + eye[2] * camera->values[8 + j];
}

/* The arm re-hung from S (node 7's frame), the elbow bent towards `pole` (a direction in node 7's frame). false: a pose is not
 * rigid, a bone has no length or the hand is on the shoulder; nothing is changed then. */
static inline bool tfp_arm_anchor_solve(TfpGraftMatrix *upper, TfpGraftMatrix *fore, TfpGraftMatrix *hand, const double S[3], const double pole[3],
                                        TfpArmAnchorResult *out) {
  TfpArmAnchorResult r = {0};
  if (!tfp_og_frame_ok(upper) || !tfp_og_frame_ok(fore) || !tfp_og_frame_ok(hand)) return false;
  const TfpOgFrame L[3] = {tfp_og_frame(upper), tfp_og_frame(fore), tfp_og_frame(hand)};
  const TfpOgFrame wu = L[0], wf = tfp_og_then(&L[1], &wu), wh = tfp_og_then(&L[2], &wf);
  double es[3], he[3], to[3], dir[3], side[3];
  tfp_og_sub(wf.p, wu.p, es), tfp_og_sub(wh.p, wf.p, he), tfp_og_sub(wh.p, S, to);
  const double a = tfp_og_len(es), b = tfp_og_len(he), dist = tfp_og_len(to), pn = tfp_og_len(pole);
  if (!(a > 1e-4) || !(b > 1e-4) || !(dist > 1e-6) || !(pn > 1e-9)) return false;
  for (unsigned i = 0; i < 3; ++i) dir[i] = to[i] / dist;
  const double most = (a + b) * TFP_OG_STRETCH, forward = fmin(fmax(dist - most, 0), (a + b) * TFP_OG_SHOULDER);
  const double reach = fmax(fabs(a - b) + 1e-4, fmin(dist - forward, most));
  const double h = tfp_og_dot(pole, dir) / pn;
  for (unsigned i = 0; i < 3; ++i) side[i] = pole[i] / pn - dir[i] * h;
  double n = tfp_og_len(side);
  if (n < 1e-6) { /* the pole along the reach: any side across it */
    double angle;
    tfp_og_arc(dir, dir, side, &angle);
    tfp_og_cross(dir, side, side);
    n = tfp_og_len(side);
    if (!(n > 1e-9)) return false;
  }
  const double along = (a * a - b * b + reach * reach) / (2 * reach), up = sqrt(fmax(0, a * a - along * along));
  double S2[3], E2[3], H2[3], ru[3][3], rf[3][3], d[3];
  for (unsigned i = 0; i < 3; ++i)
    S2[i] = S[i] + dir[i] * forward, E2[i] = S2[i] + dir[i] * along + side[i] / n * up, H2[i] = S2[i] + dir[i] * reach;
  memcpy(ru, wu.r, sizeof ru), memcpy(rf, wf.r, sizeof rf);
  tfp_og_swing(ru, rf, L[1].p, L[2].p, S2, E2, H2);
  double lf[3][3], lh[3][3];
  tfp_og_rmul_t(rf, ru, lf);   /* the forearm's local: its world turn in the upper arm's */
  tfp_og_rmul_t(wh.r, rf, lh); /* the hand's local: the copy's world turn kept */
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned k = 0; k < 3; ++k)
      upper->values[4 * i + k] = (float)ru[i][k], fore->values[4 * i + k] = (float)lf[i][k], hand->values[4 * i + k] = (float)lh[i][k];
  for (unsigned i = 0; i < 3; ++i) upper->values[12 + i] = (float)S2[i];
  tfp_og_sub(H2, wh.p, d), r.hand_m = (float)tfp_og_len(d);
  tfp_og_sub(S2, wu.p, d), r.shoulder_m = (float)tfp_og_len(d);
  tfp_og_sub(E2, wf.p, d), r.elbow_m = (float)tfp_og_len(d);
  if (out) *out = r;
  return true;
}

/* Round 85's view guard (session 4: walking into a crate, the body braced its left hand on it and the copy's forearm and raised
 * hand filled the middle of the view at the user's hip placement). The share of the copy an arm keeps, from where the copy's
 * hand is as the eye sees it (forward, up: metres in the camera's frame): all of it while the hand is GUARD_FULL degrees or more
 * below the view's centre, none at GUARD_NONE or higher, a smoothstep between; a hand within GUARD_NEAR_M forward counts as at
 * that distance. The arm then eases (GUARD_EASE_S from all to none) to the game's own pose of it. */
#define TFP_ARM_GUARD_FULL_DEGREES 28.0
#define TFP_ARM_GUARD_NONE_DEGREES 18.0
#define TFP_ARM_GUARD_NEAR_M .10
#define TFP_ARM_GUARD_EASE_S .15
static inline double tfp_arm_anchor_guard_share(double forward, double up) {
  if (!isfinite(forward) || !isfinite(up)) return 0;
  const double below = atan2(-up, fmax(forward, TFP_ARM_GUARD_NEAR_M)) * 180 / TFP_OG_PI;
  const double t = (below - TFP_ARM_GUARD_NONE_DEGREES) / (TFP_ARM_GUARD_FULL_DEGREES - TFP_ARM_GUARD_NONE_DEGREES);
  const double c = t < 0 ? 0 : t > 1 ? 1 : t;
  return c * c * (3 - 2 * c);
}
/* the eased share: towards `want` by at most seconds / GUARD_EASE_S; down at once when `seconds` is not known (0 or more than
 * 0.25 s: a hitch shows nothing it should not) */
static inline double tfp_arm_anchor_guard_ease(double now, double want, double seconds) {
  if (!(seconds > 0) || seconds > .25) return want < now ? want : now;
  const double step = seconds / TFP_ARM_GUARD_EASE_S;
  return want > now ? fmin(want, now + step) : fmax(want, now - step);
}

/* Round 85, with the socket left to the game: the copy's arms carried rigidly (every joint hanging from node 7 but the socket)
 * so the copy's socket lands on the game's. drive: the copy's socket local; game: the game's (both in node 7's frame). The
 * returned matrix C is applied as `local x C`. false: not rigid. */
static inline bool tfp_arm_anchor_rebase(const TfpGraftMatrix *drive, const TfpGraftMatrix *game, TfpGraftMatrix *c) {
  if (!tfp_graft_rigid(drive) || !tfp_graft_rigid(game)) return false;
  const TfpGraftMatrix identity = {.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  const TfpGraftMatrix inverse = tfp_graft_relative(&identity, drive);
  *c = tfp_graft_product(&inverse, game);
  return tfp_graft_rigid(c);
}
#endif
