/* Round 80b: the arm pieces' upper body lowered at a wide field of view (docs/design/specs/2026-11-29-armor-shoulders.md).
 *
 * DigsBeard (field of view 120, SR-18 Roadblock): a dark quilted block at the bottom left of the view at the hip. Found live
 * (harness session 1, the Roadblock put on by the armour lever, mesh by mesh): the arm piece of the undergarment layer
 * (appearance layer 1, slot 7) on the first-person rig; hiding it takes the block away and the sleeve round the gun's hand
 * with it (one mesh per level of detail: the engine has no smaller unit to hide).
 *
 * An arm piece is its own unit hung on the rig: each of its nodes linked to a rig node is evaluated as that rig node times
 * the piece node's local record. So a piece's node is moved alone, without the rig, the camera, the gun or the other
 * pieces, by changing its local record: the position, which is in the rig node's axes, is changed by the world delta (the
 * eye's down) brought into those axes (tfp_piece_drop_local). Session 5 (the engine's own setter from the harness, the
 * record left written): the block went and the arm and the gun stayed. A record changed for one draw and put back at
 * once (the first attempt) showed nothing: the piece is drawn as the game evaluates it later in the frame.
 *
 * Which: the pieces of the undergarment layer's arm slots (tfp_piece_drop_takes_piece), and of each only the nodes hung on
 * the two rig nodes named in tfp_piece_drop_takes_name (session 5: the Roadblock's right sleeve, layer 1 slot 7, has its
 * collar nodes 8 and 9 there; lowering those two alone took the block away); the rest of the piece, the sleeve along the arm
 * and round the hand, stays where the arm is.
 *
 * When: the game writes those records back when a weapon is drawn (session 5: after a swap the record was the game's
 * again), so the drive keeps them lowered: each driven draw it compares the record with the one it wrote and writes again
 * only when the game changed it (no event tells of that write); the game's own record goes back when the drop ends, the
 * view is left or the drive is released.
 *
 * How much: nothing up to 90 degrees; above, in proportion to how far the lower edge of the view reaches, tan(f/2) - 1,
 * TFP_PIECE_DROP_AT_120 at 120; never more than TFP_PIECE_DROP_MOST. */
#ifndef TFP_PIECE_DROP_H
#define TFP_PIECE_DROP_H
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#define TFP_PIECE_DROP_FROM_DEG 90.0
#define TFP_PIECE_DROP_AT_120 0.07      /* metres at 120 degrees (session 5: 3 cm left a sliver, 5 cm took it away; 7 for the sway) */
#define TFP_PIECE_DROP_MOST 0.15        /* metres */
/* The rig nodes (by name, build 25480438's first-person rig: nodes 59 and 60) the pieces' collar nodes hang on: two nodes
 * on the chest, 15 and 13 cm left of the eye and 19 cm under it, which the first-person animation does not move. */
#define TFP_PIECE_DROP_NAME_A UINT32_C(0x37ef0820)
#define TFP_PIECE_DROP_NAME_B UINT32_C(0xb2bcd839)

static inline double tfp_piece_drop_m(double fov_deg) {
  if (!(fov_deg > TFP_PIECE_DROP_FROM_DEG) || !(fov_deg < 179)) return 0;
  const double rad = 3.14159265358979323846 / 360; /* half the angle */
  const double from = tan(TFP_PIECE_DROP_FROM_DEG * rad), at = tan(120 * rad);
  const double m = TFP_PIECE_DROP_AT_120 * (tan(fov_deg * rad) - from) / (at - from);
  return m > TFP_PIECE_DROP_MOST ? TFP_PIECE_DROP_MOST : m;
}
static inline bool tfp_piece_drop_takes_piece(unsigned layer, unsigned slot) { return layer == 1 && (slot == 6 || slot == 7); }
static inline bool tfp_piece_drop_takes_name(uint32_t rig_node_name) { return rig_node_name == TFP_PIECE_DROP_NAME_A || rig_node_name == TFP_PIECE_DROP_NAME_B; }

/* parent: the rig node's world matrix (rows 0-2 its axes, scaled; 12-14 its position); position: the piece node's local
 * position; delta: the wanted world move. out: the local position that gives it. false: the axes are not orthogonal enough
 * to say (a folded or degenerate node) or a value is not finite; out is then not written. */
static inline bool tfp_piece_drop_local(const float parent[16], const float position[3], const float delta[3], float out[3]) {
  double row[3][3], len[3];
  for (int j = 0; j < 3; ++j) {
    len[j] = 0;
    for (int i = 0; i < 3; ++i) {
      row[j][i] = parent[4 * j + i];
      if (!isfinite(row[j][i])) return false;
      len[j] += row[j][i] * row[j][i];
    }
    if (!(len[j] > 1e-8)) return false;
  }
  for (int a = 0; a < 3; ++a)
    for (int b = a + 1; b < 3; ++b) {
      double dot = 0;
      for (int i = 0; i < 3; ++i) dot += row[a][i] * row[b][i];
      if (fabs(dot) > 1e-3 * sqrt(len[a] * len[b])) return false;
    }
  float result[3];
  for (int j = 0; j < 3; ++j) {
    double along = 0;
    for (int i = 0; i < 3; ++i) along += (double)delta[i] * row[j][i];
    const double v = position[j] + along / len[j];
    if (!isfinite(v) || !isfinite(position[j])) return false;
    result[j] = (float)v;
  }
  for (int j = 0; j < 3; ++j) out[j] = result[j];
  return true;
}
#endif
