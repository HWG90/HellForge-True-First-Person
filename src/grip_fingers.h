/* The hand closed on an attachment's grip (round 36b, 2026-11-25: the BR-14 Adjudicator with a vertical grip, "Hand on
 * foregrip attachments is not working"). Pure maths on the drive's locals: nothing here reads the game.
 *
 * Why. The arm drive copies the body's finger locals (rig nodes 14 to 28, src/arm_graft.h tfp_graft_pose), and the reach
 * (src/offhand_grip.h) puts the wrist on the grip node (name 67C94E4B, IK_left). On a vertical grip that node is the wrist
 * of a hand wrapped round the handle: its X runs forward and to the right across the handle's front, its Y straight down
 * (filediver, standard_verticalgrip on battle_rifle). The body's fingers are shaped for the gun's own handguard, and the
 * round-23 photo showed them nearly flat: with the wrist on the node the hand sat beside the handle and pointed past it.
 *
 * What. The hand is on the grip node, so the handle is where the node's mesh has it in the hand's own frame, whatever the
 * body plays: the round-36b check put standard_verticalgrip's handle (4.6 cm across, along the node's Y) 7.2 cm out along
 * the hand's X and 4.9 cm under the palm. So each finger joint (index, middle, ring, pinky, joints 1 to 3) is set to a
 * curl of the grip's own about its own +Y, the same for the three joints of a finger and chosen per finger
 * (tfp_gf_curl_degrees) so that on fp_cha_avatar's bind pose every fingertip lies 2.7 to 3.1 cm from the handle's axis
 * and no bone comes nearer than 2.6 cm: round the handle's surface (radius 2.3 cm), not into it. The curl is absolute,
 * not added to the body's: the body's fingers are shaped for the gun's own handguard and change with what it plays, and
 * a finger the body already curls further would go through the handle (70 degrees on all three joints put the index
 * and pinky tips 1.5 and 1.7 cm from the axis). `weight` (the caller's grip weight) takes each joint that share of the
 * way from the body's curl to the grip's, so the hand closes and opens with the reach.
 * The thumb is the body's at joint 1 and turned a little further closed at joints 2 and 3 (TFP_GF_THUMB_TURN_DEGREES
 * added to the body's own, by `weight`): an absolute curl measured from the hand's X does not fit thumb joint 1, whose
 * bind pose is -51.6 degrees that way, and turning it to +30 swept the thumb tip across the palm and through the
 * handle past the pinky's knuckle (the check's probe). With the turn the tip stays on the thumb's side, beyond the
 * index knuckle, and round the far side of the handle (tests/offhand_grip_test.c, test_fingers_on_bind).
 * Positions and the rest of each record are kept. On this rig each finger bone's +Y is its curl axis (fp_cha_avatar's
 * bind pose: the axis between finger1 and finger2 has a dot of 1.0 with finger1's Y) and a positive turn about it closes
 * the finger (X towards -Z, where the bind fingers bend). No vertical-grip hand pose of the game's own was found to take
 * the angles from.
 *
 * The straight thumb (round 42b; a request: "grip the vertical grip with a straight thumb instead of the full hollywood
 * grip"). TFP_GF_THUMB_STRAIGHT, for a vertical grip: thumb joints 2 and 3 stay the body's own and joint 1 is turned, the
 * shortest way, until the thumb (joint 1 to the tip) lies up along the handle, leaning TFP_GF_THUMB_LEAN_DEGREES towards
 * it: beside the handle on the thumb's own side, not round it. The handle's axis in the hand's frame is the measure
 * above (7.1 cm out along the hand's X, 4.9 cm under the palm, running along the hand's Y; up, towards the gun, is -Y but for 5 degrees).
 * On the bind pose that takes the thumb from 52 degrees off the handle's axis, its tip against the handle's top, to 10
 * degrees off it with the tip 4.8 cm from the axis (the last bone 22 degrees off it: the body's own bend of the thumb). TFP_GF_THUMB_WRAPPED is the thumb as before.
 *
 * The joints are found by name in the drive's map (tfp_grip_fingers_find), never by their numbers. */
#ifndef TFP_GRIP_FINGERS_H
#define TFP_GRIP_FINGERS_H
#include "offhand_grip.h"

enum { TFP_GF_PINKY = 0, TFP_GF_RING, TFP_GF_MIDDLE, TFP_GF_INDEX, TFP_GF_THUMB, TFP_GF_FINGERS };
/* the grip's curl of each joint of a finger, about the bone's own +Y (pinky, ring, middle, index: the enum's order) */
static const double tfp_gf_curl_degrees[TFP_GF_THUMB] = {53, 63, 65, 60};
#define TFP_GF_THUMB_TURN_DEGREES 20.0 /* added to the body's own curl of thumb joints 2 and 3 (joint 1 the body's) */
enum { TFP_GF_THUMB_WRAPPED = 0, TFP_GF_THUMB_STRAIGHT };
#define TFP_GF_THUMB_LEAN_DEGREES 10.0 /* the straight thumb's lean from the handle's axis towards the handle */
#define TFP_GF_TIP_M .025              /* a fingertip: this far along the third joint's X */
static const double tfp_gf_handle_at[3] = {.071, 0, -.049}; /* a point of the vertical grip's axis, in the hand's frame */
static const double tfp_gf_handle_up[3] = {.009, -.9955, .094}; /* along it, towards the gun (a unit vector) */

typedef struct TfpGripFingers {
  bool ok;
  unsigned joint[TFP_GF_FINGERS][3]; /* joints of the drive's map (TfpGraft.fp[joint] is the rig node) */
  /* round 68: what the hand closes to, set by tfp_grip_fingers_find to the constants above; the caller may change them for
   * a hand that is not on the node's own frame (src/grip_pose.h): the curls, thumb joints 2 and 3's turn, and the handle's
   * axis in the hand's frame (a point, and up it towards the gun) */
  double curl[TFP_GF_THUMB], thumb_turn, handle_at[3], handle_up[3];
  /* round 70: the way the straight thumb lies, in the hand's frame (a unit vector): up the handle (handle_up, the default and
   * every round before) or along the gun's forward, beside the handle (the caller's) */
  double thumb_along[3];
  bool wrapped_vertical_grip;
} TfpGripFingers;

/* fp_cha_avatar's left fingers, joints 1 to 3 (the engine's 32-bit name ids; filediver's thin hash list) */
static const uint32_t tfp_gf_names[TFP_GF_FINGERS][3] = {
    {UINT32_C(0x7a19e054), UINT32_C(0xd5371e86), UINT32_C(0x30545cb9)}, /* l_pinky_finger1..3 */
    {UINT32_C(0x7881f640), UINT32_C(0x2db8f964), UINT32_C(0xa2917eea)}, /* l_ring_finger1..3 */
    {UINT32_C(0xe4767875), UINT32_C(0xda6cc994), UINT32_C(0x83e16077)}, /* l_middle_finger1..3 */
    {UINT32_C(0xc7d1ff28), UINT32_C(0xb15bab98), UINT32_C(0x6cd7940d)}, /* l_index_finger1..3 */
    {UINT32_C(0xb7d89ff0), UINT32_C(0xc2235d63), UINT32_C(0xdf1f5d92)}, /* l_thumb_finger1..3 */
};

/* The fifteen joints in the map: each named as above, joint 1 a child of the left hand (the map's TFP_OG_HAND, rig node 13),
 * joints 2 and 3 of the one before. fn: the rig's node names. false: not this rig; out->ok false. */
static inline bool tfp_grip_fingers_find(const TfpGraft *g, const uint32_t *fn, TfpGripFingers *out) {
  memset(out, 0, sizeof *out);
  for (unsigned f = 0; f < TFP_GF_FINGERS; ++f)
    for (unsigned k = 0; k < 3; ++k) {
      const unsigned parent = k ? g->fp[out->joint[f][k - 1]] : g->fp[TFP_OG_HAND];
      unsigned found = TFP_GRAFT_JOINTS;
      for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i)
        if (g->fp[i] < TFP_GRAFT_RIG_NODES && fn[g->fp[i]] == tfp_gf_names[f][k] && g->parent[i] == parent) found = i;
      if (found == TFP_GRAFT_JOINTS) return false;
      out->joint[f][k] = found;
    }
  for (unsigned f = 0; f < TFP_GF_THUMB; ++f) out->curl[f] = tfp_gf_curl_degrees[f];
  out->thumb_turn = TFP_GF_THUMB_TURN_DEGREES;
  memcpy(out->handle_at, tfp_gf_handle_at, sizeof out->handle_at), memcpy(out->handle_up, tfp_gf_handle_up, sizeof out->handle_up);
  memcpy(out->thumb_along, tfp_gf_handle_up, sizeof out->thumb_along);
  out->ok = true;
  return true;
}
/* Radians a local is curled about its own +Y: from the parent's X (seen across the bone's Y) to the bone's X, positive
 * closing. A turn of the record about its own +Y adds exactly that angle. */
static inline double tfp_gf_curl_rows(const double r[3][3]) {
  const double *y = r[1], *x = r[0];
  double u[3] = {1 - y[0] * y[0], -y[0] * y[1], -y[0] * y[2]}, c[3]; /* the parent's X less its part along Y */
  tfp_og_cross(u, x, c);
  return atan2(tfp_og_dot(c, y), tfp_og_dot(u, x));
}
static inline double tfp_gf_curl(const TfpGraftLocal *l) {
  const TfpGraftMatrix m = tfp_graft_local_matrix(l);
  const TfpOgFrame f = tfp_og_frame(&m);
  return tfp_gf_curl_rows(f.r);
}
/* The straight thumb by `weight`: joint 1 turned that share of the shortest way that lays the thumb (joint 1 to the tip)
 * up along the handle with its lean; joints 2 and 3, positions and the rest of the record untouched. */
static inline void tfp_grip_thumb_straight(const TfpGripFingers *fingers, TfpGraftLocal *locals, double weight) {
  TfpGraftLocal *l = &locals[fingers->joint[TFP_GF_THUMB][0]];
  const TfpGraftMatrix m1 = tfp_graft_local_matrix(l), m2 = tfp_graft_local_matrix(&locals[fingers->joint[TFP_GF_THUMB][1]]),
                       m3 = tfp_graft_local_matrix(&locals[fingers->joint[TFP_GF_THUMB][2]]);
  if (!tfp_graft_rigid(&m1) || !tfp_graft_rigid(&m2) || !tfp_graft_rigid(&m3)) return;
  const TfpGraftMatrix f2 = tfp_graft_product(&m2, &m1), f3 = tfp_graft_product(&m3, &f2); /* in the hand's frame */
  double thumb[3], in[3], aim[3], axis[3];
  for (unsigned j = 0; j < 3; ++j) thumb[j] = (double)f3.values[12 + j] + TFP_GF_TIP_M * (double)f3.values[j] - (double)m1.values[12 + j];
  for (unsigned j = 0; j < 3; ++j) in[j] = fingers->handle_at[j] - (double)m1.values[12 + j];
  const double length = tfp_og_len(thumb), rise = tfp_og_dot(in, fingers->handle_up);
  for (unsigned j = 0; j < 3; ++j) in[j] -= rise * fingers->handle_up[j]; /* from the thumb's root straight to the handle's axis */
  { /* round 70: the lean is square to the way the thumb lies (up the handle, or forward beside it) */
    const double along = tfp_og_dot(in, fingers->thumb_along);
    for (unsigned j = 0; j < 3; ++j) in[j] -= along * fingers->thumb_along[j];
  }
  const double away = tfp_og_len(in), lean = away > 1e-6 ? TFP_GF_THUMB_LEAN_DEGREES * (TFP_OG_PI / 180) : 0;
  if (!(length > 1e-6)) return;
  for (unsigned j = 0; j < 3; ++j) thumb[j] /= length, aim[j] = cos(lean) * fingers->thumb_along[j] + (lean > 0 ? sin(lean) * in[j] / away : 0);
  tfp_og_cross(thumb, aim, axis);
  const double sine = tfp_og_len(axis);
  if (!(sine > 1e-9)) return; /* there already (or straight away from it: left alone) */
  for (unsigned j = 0; j < 3; ++j) axis[j] /= sine;
  TfpOgFrame fr = tfp_og_frame(&m1);
  tfp_og_turn_rows(fr.r, axis, atan2(sine, tfp_og_dot(thumb, aim)) * weight);
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j) l->basis[3 * i + j] = (float)fr.r[i][j];
}
/* A point on the distal thumb pad has skin weights on the last two joints.
 * Project it against the outside bevel of the named Vertical Grip in its IK_left
 * frame. Both measurements use metres. Solve only for the base joint's swing. */
static inline void tfp_gf_pad_point(const TfpGraftMatrix *joint, const double p[3], double weight, double out[3]) {
  const float *m = joint->values;
  for (unsigned i = 0; i < 3; ++i)
    out[i] = p[0]*m[i] + p[1]*m[4+i] + p[2]*m[8+i] + weight*m[12+i];
}
static inline double tfp_gf_held_swing(const TfpGraftMatrix *wrist, const TfpGraftMatrix *base,
                                       const TfpGraftMatrix *middle, const TfpGraftMatrix *tip) {
  const double normal[3] = {-.87060671, -.05371765, -.48903820};
  const double axis[3] = {0, .7071067811865475, -.7071067811865475};
  const double distal_pad[3] = {.0169306, .0115790, -.0080841};
  const double middle_pad[3] = {.0009061, .0002029, -.0001363};
  double tip_in_middle[3], pad_in_base[3], arm[3], pivot[3], origin[3], n[3], cross[3];
  tfp_gf_pad_point(tip, distal_pad, .9829853, tip_in_middle);
  for (unsigned i = 0; i < 3; ++i) tip_in_middle[i] += middle_pad[i];
  tfp_gf_pad_point(middle, tip_in_middle, 1, pad_in_base);
  tfp_gf_pad_point(base, pad_in_base, 0, arm);
  for (unsigned i = 0; i < 3; ++i) {
    pivot[i] = base->values[12+i];
    const float *row = wrist->values + 4*i;
    n[i] = row[0]*normal[0] + row[1]*normal[1] + row[2]*normal[2];
  }
  tfp_gf_pad_point(wrist, pivot, 1, origin);
  const double parallel = tfp_og_dot(axis, arm) * tfp_og_dot(axis, n);
  tfp_og_cross(axis, arm, cross);
  /* Rodrigues' rotation projected onto the bevel normal. The desired gap is 0.35 mm. */
  const double constant = tfp_og_dot(origin, normal) + .0146512792 + parallel - .00035;
  const double cosine = tfp_og_dot(arm, n) - parallel, sine = tfp_og_dot(cross, n);
  if (constant + cosine >= 0) return 0;
  const double rad = TFP_OG_PI / 180;
  if (constant + cosine*cos(24*rad) + sine*sin(24*rad) <= 0) return 24;
  double lo = 0, hi = 24;
  for (unsigned i = 0; i < 10; ++i) {
    const double mid = .5*(lo+hi);
    if (constant + cosine*cos(mid*rad) + sine*sin(mid*rad) < 0) lo = mid;
    else hi = mid;
  }
  return hi;
}
/* The hand closed on the grip by `weight` (0..1): each finger joint that share of the way from its curl to the grip's; the
 * thumb as `thumb` says: TFP_GF_THUMB_WRAPPED, joints 2 and 3 turned by that share of THUMB_TURN; TFP_GF_THUMB_STRAIGHT,
 * tfp_grip_thumb_straight. locals: the 42 joints in the map's order. */
static inline void tfp_grip_fingers_close(const TfpGripFingers *fingers, TfpGraftLocal *locals, double weight, unsigned thumb,
                                          const TfpGraftMatrix *wrist_in_grip, double *held_degrees) {
  if (!fingers->ok || !(weight > 0)) return;
  if (weight > 1) weight = 1;
  if (thumb == TFP_GF_THUMB_STRAIGHT) tfp_grip_thumb_straight(fingers, locals, weight);
  for (unsigned f = 0; f < (thumb == TFP_GF_THUMB_STRAIGHT ? (unsigned)TFP_GF_THUMB : (unsigned)TFP_GF_FINGERS); ++f)
    for (unsigned k = f == TFP_GF_THUMB ? 1 : 0; k < 3; ++k) {
      TfpGraftLocal *l = &locals[fingers->joint[f][k]];
      TfpGraftMatrix m = tfp_graft_local_matrix(l);
      if (!tfp_graft_rigid(&m)) continue;
      TfpOgFrame fr = tfp_og_frame(&m);
      const double turn = f == TFP_GF_THUMB ? fingers->thumb_turn * (TFP_OG_PI / 180)
                                            : fingers->curl[f] * (TFP_OG_PI / 180) - tfp_gf_curl_rows(fr.r);
      if (turn == 0) continue;
      double axis[3];
      memcpy(axis, fr.r[1], sizeof axis);
      tfp_og_turn_rows(fr.r, axis, turn * weight);
      for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) l->basis[3 * i + j] = (float)fr.r[i][j];
    }
  if (thumb == TFP_GF_THUMB_WRAPPED && fingers->wrapped_vertical_grip) {
    /* Swing the thumb from its base so its last bone wraps round the
     * upper lip of the standard vertical grip when the wrist is seated. */
    TfpGraftLocal *base = &locals[fingers->joint[TFP_GF_THUMB][0]];
    const TfpGraftMatrix pose = tfp_graft_local_matrix(base);
    if (tfp_graft_rigid(&pose)) {
      TfpOgFrame frame = tfp_og_frame(&pose);
      const double thumb_swing[3] = {0, .7071067811865475, -.7071067811865475};
      /* The wrist starts withdrawing while the pad is still beside the lip.
       * Keep the thumb clear for the first quarter of the release, then ease
       * it back to the animated pose. Regripping follows the same path. */
      if (tfp_graft_rigid(wrist_in_grip)) {
        const TfpGraftMatrix middle = tfp_graft_local_matrix(&locals[fingers->joint[TFP_GF_THUMB][1]]);
        const TfpGraftMatrix tip = tfp_graft_local_matrix(&locals[fingers->joint[TFP_GF_THUMB][2]]);
        if (tfp_graft_rigid(&middle) && tfp_graft_rigid(&tip))
          *held_degrees = tfp_gf_held_swing(wrist_in_grip, &pose, &middle, &tip);
      }
      const double blend = fmin(weight / .75, 1.0);
      const double swing = blend * blend * (3.0 - 2.0 * blend);
      /* Peak near the held pose where the pad passes the grip lip, with zero extra
       * rotation and zero extra angular speed at either endpoint. */
      const double closure = weight * weight * weight;
      const double transit = 4.0 * closure * (1.0 - closure);
      const double degrees = *held_degrees * (swing + (1.5 / 24) * transit * transit);
      tfp_og_turn_rows(frame.r, thumb_swing, degrees * TFP_OG_PI / 180.0);
      for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) base->basis[3 * i + j] = (float)frame.r[i][j];
    }
  }
}
/* Degrees between the X axes of two world matrices (the drawn curl of a finger joint, for the log). */
static inline double tfp_gf_x_degrees(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  const double x[3] = {a->values[0], a->values[1], a->values[2]}, y[3] = {b->values[0], b->values[1], b->values[2]};
  double c[3];
  tfp_og_cross(x, y, c);
  return atan2(tfp_og_len(c), tfp_og_dot(x, y)) * 180 / TFP_OG_PI;
}
#endif
