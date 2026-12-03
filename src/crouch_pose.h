#ifndef TFP_CROUCH_POSE_H
#define TFP_CROUCH_POSE_H

#include "arm_graft.h"
#include "offhand_grip.h"

/* The thigh turns around the hip-to-foot axis, keeping the foot in
 * place. Express the original foot orientation in the rotated knee's
 * frame so the planted foot keeps its orientation as well. */
static inline bool tfp_crouch_swivel(const TfpGraftMatrix *root, const TfpGraftMatrix *parent,
                                   const TfpGraftMatrix *thigh, const TfpGraftMatrix *knee,
                                   const TfpGraftMatrix *foot, double degrees, TfpGraftMatrix local[2]) {
  double axis[3], upper[3], outward[3], tangent[3], rotation[3][3];
  for (unsigned i = 0; i < 3; ++i) {
    axis[i] = (double)foot->values[12+i] - thigh->values[12+i];
    upper[i] = (double)knee->values[12+i] - thigh->values[12+i];
    outward[i] = -root->values[i];
    for (unsigned j = 0; j < 3; ++j) rotation[i][j] = thigh->values[4*i+j];
  }
  const double length = tfp_og_len(axis);
  if (!(length > .18 && length < 1.1) || !(degrees > 0 && degrees <= 15)) return false;
  for (unsigned i = 0; i < 3; ++i) axis[i] /= length;
  tfp_og_cross(axis, upper, tangent);
  const double lateral = tfp_og_dot(outward, tangent);
  if (fabs(lateral) < .04) return false;
  tfp_og_turn_rows(rotation, axis, copysign(degrees * .017453292519943295, lateral));
  TfpGraftMatrix turned = *thigh;
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j)
      turned.values[4*i+j] = (float)rotation[i][j];
  const TfpGraftMatrix knee_in_thigh = tfp_graft_relative(knee, thigh);
  const TfpGraftMatrix turned_knee = tfp_graft_product(&knee_in_thigh, &turned);
  local[0] = tfp_graft_relative(&turned, parent);
  local[1] = tfp_graft_relative(foot, &turned_knee);
  return tfp_graft_rigid(&local[0]) && tfp_graft_rigid(&local[1]);
}
#endif
