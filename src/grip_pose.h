/* Round 68: a pose for the left hand on a fitted vertical or angled grip, from the grip's axis and the gun's (pure maths;
 * nothing here reads the game).
 *
 * Why. Up to round 67 the reach put rig node 13 (l_hand) on the fitted grip's IK_left node with that node's own turn, and the
 * user's picture showed the hand palm up, fingers open. Round 68's harness run settled that the turn is not why: three
 * very different turns written to rig node 13 (the node's own, palm up, fingers up) and a 70-degree turn of the shoulder
 * (arm_bend.txt) drew the same hand, the game's own pose, while the probe read each written pose in the rig's matrices
 * after the draw (docs/design/specs/2026-11-29-foregrip-direct.md, round 68). So nothing here changes what is drawn yet,
 * and the default is still the node's own frame. It is kept for the round that finds a write the screen shows, with the
 * feel build's grip_try.txt lever (src/mod_view.c) to try poses live.
 *
 * What. A pose that does not depend on how the grip's author oriented the node: the grip frame G from the grip's handle
 * axis (the node's -Y, up the handle towards the gun; the game's node and filediver's agree, round 68's frames line) and the
 * gun's forward (the gun root's +Y): U up the handle, F the gun's forward square to U, R = F x U (the gun's right). The hand
 * is a fixed pose in G: its X (wrist to knuckles), its Z (the back of the hand; the palm is -Z, where the fingers curl,
 * src/grip_fingers.h), the wrist's place from the node's origin along R, F and U, and the finger curls. On an angled grip U
 * leans with the handle, so the hand leans with it.
 *
 * tfp_grip_pose_k gives the change from the node's frame to the hand's (K, a rigid local in the node's frame): the hand's
 * target is K * (the node's matrix) in whatever frame the node is given, so the drive's reach and the alone one both keep
 * their own frames. */
#ifndef TFP_GRIP_POSE_H
#define TFP_GRIP_POSE_H
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "arm_graft.h"

typedef struct TfpGripPose {
  double x[3]; /* the hand's X (wrist to knuckles) along R, F, U */
  double z[3]; /* the hand's Z (the back of the hand) along R, F, U; made square to X */
  double at[3]; /* the wrist (rig node 13's origin) from the grip node's origin, metres along R, F, U */
  double curl[4]; /* each finger joint's curl about its own +Y, degrees: pinky, ring, middle, index (src/grip_fingers.h) */
  double thumb_turn; /* added to the body's own curl of thumb joints 2 and 3 (the Wrapped thumb), degrees */
} TfpGripPose;

/* The standard vertical grip's own node frame in G (filediver's, and the game's: round 68 read it in the gun's frame on the
 * AR-23 Liberator, X(0.49 0.87 0.01) Y(-0.08 0.05 -1.00) Z(-0.87 0.49 0.09)), with the finger constants of
 * src/grip_fingers.h: the hand as round 67 put it. The base of the feel build's grip_try.txt lever. */
#define TFP_GRIP_POSE_NODE {{.490, .872, 0}, {-.872, .490, 0}, {0, 0, 0}, {53, 63, 65, 60}, 20}

static inline double tfp_gp_dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline void tfp_gp_cross(const double a[3], const double b[3], double out[3]) {
  out[0] = a[1] * b[2] - a[2] * b[1], out[1] = a[2] * b[0] - a[0] * b[2], out[2] = a[0] * b[1] - a[1] * b[0];
}
static inline bool tfp_gp_unit(double v[3]) {
  const double n = sqrt(tfp_gp_dot(v, v));
  if (!(n > 1e-9) || !isfinite(n)) return false;
  for (unsigned j = 0; j < 3; ++j) v[j] /= n;
  return true;
}
/* The grip frame G (rows R, F, U) of a grip node given in the gun root's frame (node_g: row vectors, rows 0..2 the node's
 * X, Y, Z, row 3 its origin). false: the handle runs along the gun (no forward square to it) or the node is not rigid. */
static inline bool tfp_grip_frame(const TfpGraftMatrix *node_g, double g[3][3]) {
  if (!tfp_graft_rigid(node_g)) return false;
  double u[3] = {-node_g->values[4], -node_g->values[5], -node_g->values[6]}, f[3] = {0, 1, 0};
  if (!tfp_gp_unit(u)) return false;
  const double along = tfp_gp_dot(f, u);
  for (unsigned j = 0; j < 3; ++j) f[j] -= along * u[j];
  if (fabs(along) > .9 || !tfp_gp_unit(f)) return false; /* over 64 degrees from square to the gun: not a foregrip's handle */
  tfp_gp_cross(f, u, g[0]);
  memcpy(g[1], f, sizeof f), memcpy(g[2], u, sizeof u);
  return true;
}
/* The hand's target in the gun root's frame (row vectors, as node_g). false: as tfp_grip_frame, or the pose's axes are
 * parallel. */
static inline bool tfp_grip_pose_hand(const TfpGripPose *p, const TfpGraftMatrix *node_g, TfpGraftMatrix *hand_g) {
  double g[3][3], x[3], z[3], y[3];
  if (!tfp_grip_frame(node_g, g)) return false;
  for (unsigned j = 0; j < 3; ++j) x[j] = p->x[0] * g[0][j] + p->x[1] * g[1][j] + p->x[2] * g[2][j], z[j] = p->z[0] * g[0][j] + p->z[1] * g[1][j] + p->z[2] * g[2][j];
  if (!tfp_gp_unit(x)) return false;
  const double along = tfp_gp_dot(z, x);
  for (unsigned j = 0; j < 3; ++j) z[j] -= along * x[j];
  if (!tfp_gp_unit(z)) return false;
  tfp_gp_cross(z, x, y); /* right-handed: X x Y = Z */
  memset(hand_g, 0, sizeof *hand_g);
  for (unsigned j = 0; j < 3; ++j) {
    hand_g->values[j] = (float)x[j], hand_g->values[4 + j] = (float)y[j], hand_g->values[8 + j] = (float)z[j];
    hand_g->values[12 + j] = (float)(node_g->values[12 + j] + p->at[0] * g[0][j] + p->at[1] * g[1][j] + p->at[2] * g[2][j]);
  }
  hand_g->values[15] = 1;
  return tfp_graft_rigid(hand_g);
}
/* K: the hand's frame in the node's (hand = K * node, in any frame the node is given in). false: no pose for this node;
 * the caller keeps the node's own frame (K the identity), as before round 68. */
static inline bool tfp_grip_pose_k(const TfpGripPose *p, const TfpGraftMatrix *node_g, TfpGraftMatrix *k) {
  TfpGraftMatrix hand;
  if (!tfp_grip_pose_hand(p, node_g, &hand)) return false;
  *k = tfp_graft_relative(&hand, node_g);
  return tfp_graft_rigid(k);
}
/* A point (w 1) or a direction (w 0) given in the node's frame, in the hand's (K as tfp_grip_pose_k gives it). */
static inline void tfp_grip_pose_in_hand(const TfpGraftMatrix *k, const double in[3], double w, double out[3]) {
  for (unsigned j = 0; j < 3; ++j) {
    double v = 0;
    for (unsigned i = 0; i < 3; ++i) v += (in[i] - w * k->values[12 + i]) * k->values[4 * j + i];
    out[j] = v;
  }
}
#endif
