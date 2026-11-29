/* Round 70: a natural hold of the left hand on a fitted vertical or angled grip, made from the arm that holds it (pure maths;
 * nothing here reads the game).
 *
 * Why. Round 69 found the write point the screen shows, and with it the reach's hand on the grip: closed round the handle on
 * the grip node's own frame, its fingers straight forward along the gun, the wrist behind the handle. That frame is a hand
 * whose forearm runs straight back from the handle, level with it: at the user's hip placement and with the gun moved into
 * view the forearm then points at the camera, and the drawn arm came from the lower right and filled the view
 * (docs/design/specs/2026-11-29-foregrip-direct.md, round 70). A real hold on a vertical grip has the handle across the palm
 * with the forearm coming up to it from the elbow, which hangs below and to the side of the shoulder.
 *
 * What. The hand keeps the handle where the node's frame has it in the palm (the point tfp_gf_handle_at, 7.1 cm out along the
 * hand's X and 4.9 cm under the palm, on the handle's axis), and is turned about two axes through that point, so the handle
 * never leaves the palm:
 *   - about the handle's own axis (up it, towards the gun), until the back of the hand's X (wrist to knuckles, the way the
 *     forearm leaves the wrist when the wrist is straight) points, seen along the handle, at the elbow; at most `max_turn`;
 *   - then about the palm's normal (the hand's Z), until it points at the elbow; at most `max_tilt`: the handle then lies
 *     across the palm on a slant, as it does in a hand whose forearm comes up to a vertical grip from below.
 * The elbow is the game's own pose of the rig's left elbow (round 70: the reach's elbow stays on that side), so the forearm
 * comes to the grip from where the game's own forearm does, and the wrist stays near straight.
 * The result is the hand's target in the frame `hold` is given in; its change from the node's frame (src/grip_pose.h K) is
 * the caller's, and the fingers close on the handle carried into the new hand's frame (src/grip_fingers.h handle_at, up). */
#ifndef TFP_GRIP_HOLD_H
#define TFP_GRIP_HOLD_H
#include "offhand_grip.h"

#define TFP_GRIP_HOLD_TURN_DEGREES 75.0 /* the most the hand turns about the handle from the node's frame */
#define TFP_GRIP_HOLD_TILT_DEGREES 30.0 /* the most the handle slants across the palm */

/* The signed angle about unit `axis` from u to v, each seen across the axis; 0 where either lies along it. */
static inline double tfp_gh_angle_about(const double axis[3], const double u_in[3], const double v_in[3]) {
  double u[3], v[3], c[3];
  const double ua = tfp_og_dot(u_in, axis), va = tfp_og_dot(v_in, axis);
  for (unsigned j = 0; j < 3; ++j) u[j] = u_in[j] - ua * axis[j], v[j] = v_in[j] - va * axis[j];
  if (!(tfp_og_len(u) > 1e-6) || !(tfp_og_len(v) > 1e-6)) return 0;
  tfp_og_cross(u, v, c);
  return atan2(tfp_og_dot(c, axis), tfp_og_dot(u, v));
}
static inline double tfp_gh_clamp(double v, double most) { return v > most ? most : v < -most ? -most : v; }
/* rows and the point p turned about unit `axis` through `at` by `angle` */
static inline void tfp_gh_turn(double r[3][3], double p[3], const double at[3], const double axis[3], double angle) {
  double off[3];
  tfp_og_sub(p, at, off);
  tfp_og_turn_rows(r, axis, angle), tfp_og_turn_vector(off, axis, angle);
  for (unsigned j = 0; j < 3; ++j) p[j] = at[j] + off[j];
}
/* hold: the hand on the grip as the node's frame (or a pose) has it, in any frame (row vectors: X, Y, Z, origin = the wrist);
 * handle_at, handle_up: the handle's axis in that hand's frame (a point on it, a direction up it); elbow: the elbow in the
 * frame of `hold`. out: the turned hand; turn, tilt: radians used (either may be NULL). false: nothing usable (out = *hold). */
static inline bool tfp_grip_hold_natural(const TfpGraftMatrix *hold, const double handle_at[3], const double handle_up[3], const double elbow[3],
                                         double max_turn, double max_tilt, TfpGraftMatrix *out, double *turn, double *tilt) {
  *out = *hold;
  if (turn) *turn = 0;
  if (tilt) *tilt = 0;
  if (!tfp_graft_rigid(hold) || !isfinite(elbow[0]) || !isfinite(elbow[1]) || !isfinite(elbow[2])) return false;
  TfpOgFrame f = tfp_og_frame(hold);
  double c[3], u[3], back[3], to[3];
  for (unsigned j = 0; j < 3; ++j) {
    c[j] = f.p[j] + handle_at[0] * f.r[0][j] + handle_at[1] * f.r[1][j] + handle_at[2] * f.r[2][j];
    u[j] = handle_up[0] * f.r[0][j] + handle_up[1] * f.r[1][j] + handle_up[2] * f.r[2][j];
  }
  const double un = tfp_og_len(u);
  if (!(un > 1e-6)) return false;
  for (unsigned j = 0; j < 3; ++j) u[j] /= un;
  tfp_og_sub(elbow, c, to);
  if (!(tfp_og_len(to) > .05)) return false; /* the elbow on the handle: no direction */
  for (unsigned j = 0; j < 3; ++j) back[j] = -f.r[0][j];
  const double a = tfp_gh_clamp(tfp_gh_angle_about(u, back, to), max_turn);
  tfp_gh_turn(f.r, f.p, c, u, a);
  double z[3];
  memcpy(z, f.r[2], sizeof z);
  for (unsigned j = 0; j < 3; ++j) back[j] = -f.r[0][j];
  const double b = tfp_gh_clamp(tfp_gh_angle_about(z, back, to), max_tilt);
  tfp_gh_turn(f.r, f.p, c, z, b);
  for (unsigned i = 0; i < 3; ++i) {
    for (unsigned j = 0; j < 3; ++j) out->values[4 * i + j] = (float)f.r[i][j];
    out->values[12 + i] = (float)f.p[i];
  }
  if (turn) *turn = a;
  if (tilt) *tilt = b;
  return tfp_graft_rigid(out);
}
#endif
