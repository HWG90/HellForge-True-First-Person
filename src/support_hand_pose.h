/* The support hand's offset (src/support_hand.h) on a hand target matrix: pure maths, nothing here reads the game.
 *
 * Matrices are the engine's row vectors (src/arm_graft.h): rows 0..2 a node's X, Y, Z, row 3 its origin, all in some
 * frame P. `gun` is the gun root's matrix in that same frame P: its rows give the gun's right (X), forward (Y) and up (Z).
 * The target moves by x, y, z along those, and turns about its own (moved) origin by yaw about the gun's up, then pitch
 * about its right, then roll about its forward. P can be the world (the drive's reach) or the frame of the node the gun's
 * IK_left hangs on (the game's IK target): the answer is the same placement in either. */
#ifndef TFP_SUPPORT_HAND_POSE_H
#define TFP_SUPPORT_HAND_POSE_H
#include "arm_graft.h"
#include "support_hand.h"

/* false: the gun's axes are not usable (not finite, or degenerate); *out is then the target unchanged. A zero offset gives
 * the target back bit for bit (true), whatever the gun is. */
static inline bool tfp_sh_apply(const TfpGraftMatrix *target, const TfpGraftMatrix *gun, const double offset[6], TfpGraftMatrix *out) {
  *out = *target;
  if (tfp_sh_zero6(offset)) return true;
  double axis[3][3];
  for (int r = 0; r < 3; r++) {
    double n = 0;
    for (int c = 0; c < 3; c++) axis[r][c] = gun->values[4 * r + c], n += axis[r][c] * axis[r][c];
    n = sqrt(n);
    if (!(n > 1e-6) || !isfinite(n)) return false;
    for (int c = 0; c < 3; c++) axis[r][c] /= n;
  }
  const double rad = 3.14159265358979323846 / 180;
  const double cy = cos(offset[3] * rad), sy = sin(offset[3] * rad), cp = cos(offset[4] * rad), sp = sin(offset[4] * rad),
               cr = cos(offset[5] * rad), sr = sin(offset[5] * rad);
  /* in the gun's coordinates (right, forward, up) as columns: Rz(yaw) Rx(pitch) Ry(roll) */
  const double rz[3][3] = {{cy, -sy, 0}, {sy, cy, 0}, {0, 0, 1}}, rx[3][3] = {{1, 0, 0}, {0, cp, -sp}, {0, sp, cp}},
               ry[3][3] = {{cr, 0, sr}, {0, 1, 0}, {-sr, 0, cr}};
  double zx[3][3], turn[3][3];
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) {
      zx[i][j] = 0;
      for (int k = 0; k < 3; k++) zx[i][j] += rz[i][k] * rx[k][j];
    }
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) {
      turn[i][j] = 0;
      for (int k = 0; k < 3; k++) turn[i][j] += zx[i][k] * ry[k][j];
    }
  for (int r = 0; r < 3; r++) { /* each of the target's axes: into the gun's coordinates, turned, back into P */
    double c[3], t[3];
    for (int j = 0; j < 3; j++) {
      c[j] = 0;
      for (int k = 0; k < 3; k++) c[j] += (double)target->values[4 * r + k] * axis[j][k];
    }
    for (int i = 0; i < 3; i++) t[i] = turn[i][0] * c[0] + turn[i][1] * c[1] + turn[i][2] * c[2];
    for (int k = 0; k < 3; k++) out->values[4 * r + k] = (float)(t[0] * axis[0][k] + t[1] * axis[1][k] + t[2] * axis[2][k]);
  }
  for (int k = 0; k < 3; k++)
    out->values[12 + k] = (float)((double)target->values[12 + k] + offset[0] * axis[0][k] + offset[1] * axis[1][k] + offset[2] * axis[2][k]);
  return true;
}
#endif
