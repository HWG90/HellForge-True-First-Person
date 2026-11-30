/* Round 80b (src/piece_drop.h): an arm piece's node hung on a rig node is lowered in the world by changing its local
 * record (its position in the rig node's axes); the amount by field of view; which pieces and which nodes. */
#include "piece_drop.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
static bool near(double a, double b, double tol) { return fabs(a - b) <= tol; }

/* world = parent position + sum_j local.position[j] * parent row j (the engine's evaluation, arm_drive.c position_evaluated) */
static void world_of(const float parent[16], const float position[3], double out[3]) {
  for (int i = 0; i < 3; ++i) {
    out[i] = parent[12 + i];
    for (int j = 0; j < 3; ++j) out[i] += (double)position[j] * parent[4 * j + i];
  }
}

static void test_move(void) {
  /* a rig node turned 30 degrees about the world up and tilted, scaled 1.2: the local change gives exactly the world delta */
  const double c = cos(0.5236), s = sin(0.5236), t = cos(0.3), u = sin(0.3), k = 1.2;
  float parent[16] = {0};
  /* rows: x (c, s, 0), y (-s t, c t, u), z (s u, -c u, t), each times k; orthogonal */
  parent[0] = (float)(k * c), parent[1] = (float)(k * s), parent[2] = 0;
  parent[4] = (float)(-k * s * t), parent[5] = (float)(k * c * t), parent[6] = (float)(k * u);
  parent[8] = (float)(k * s * u), parent[9] = (float)(-k * c * u), parent[10] = (float)(k * t);
  parent[12] = 1, parent[13] = 2, parent[14] = 3, parent[15] = 1;
  float position[3] = {0.1f, -0.2f, 0.05f}, moved[3];
  const float delta[3] = {0, 0, -0.06f};
  CHECK(tfp_piece_drop_local(parent, position, delta, moved));
  double before[3], after[3];
  world_of(parent, position, before);
  world_of(parent, moved, after);
  CHECK(near(after[0] - before[0], 0, 1e-5));
  CHECK(near(after[1] - before[1], 0, 1e-5));
  CHECK(near(after[2] - before[2], -0.06, 1e-5));
  /* a folded node (a zero row) is refused: nothing to move it along */
  float folded[16];
  memcpy(folded, parent, sizeof folded);
  folded[4] = folded[5] = folded[6] = 0;
  CHECK(!tfp_piece_drop_local(folded, position, delta, moved));
  /* a NaN is refused */
  float bad[16];
  memcpy(bad, parent, sizeof bad);
  bad[0] = NAN;
  CHECK(!tfp_piece_drop_local(bad, position, delta, moved));
}

static void test_amount(void) {
  /* nothing at or under 90 degrees (the harness and the user's own field of view leave the arms as they were) */
  CHECK(tfp_piece_drop_m(60) == 0);
  CHECK(tfp_piece_drop_m(80) == 0);
  CHECK(tfp_piece_drop_m(90) == 0);
  /* the measured amount at 120, the most the menu gives */
  CHECK(near(tfp_piece_drop_m(120), TFP_PIECE_DROP_AT_120, 1e-9));
  /* in between it grows with the lower edge's reach, tan(f/2) */
  const double at105 = tfp_piece_drop_m(105);
  CHECK(at105 > 0 && at105 < TFP_PIECE_DROP_AT_120);
  const double rad = 3.14159265358979323846 / 360;
  CHECK(near(at105 / TFP_PIECE_DROP_AT_120, (tan(105 * rad) - 1) / (tan(120 * rad) - 1), 1e-9));
  /* rising, never over the cap, never for a nonsense angle */
  double last = 0;
  for (int f = 91; f <= 120; ++f) { const double m = tfp_piece_drop_m(f); CHECK(m >= last); last = m; }
  CHECK(tfp_piece_drop_m(170) <= TFP_PIECE_DROP_MOST);
  CHECK(tfp_piece_drop_m(NAN) == 0);
  CHECK(tfp_piece_drop_m(-5) == 0);
}

static void test_choice(void) {
  /* the pieces: the arm slots of the undergarment layer (layer 1; bind order layer 0 left, right, layer 1 left, right, ...) */
  CHECK(tfp_piece_drop_takes_piece(1, 6));
  CHECK(tfp_piece_drop_takes_piece(1, 7));
  CHECK(!tfp_piece_drop_takes_piece(0, 6));
  CHECK(!tfp_piece_drop_takes_piece(0, 7));
  CHECK(!tfp_piece_drop_takes_piece(2, 7));
  CHECK(!tfp_piece_drop_takes_piece(1, 5));
  /* the nodes: those hung on the two chest nodes of the rig (names of build 25480438's rig nodes 59 and 60, session 5),
   * never an arm chain's, a hand's, the gun socket's or the eye's (names read from the same rig) */
  CHECK(tfp_piece_drop_takes_name(0x37ef0820));
  CHECK(tfp_piece_drop_takes_name(0xb2bcd839));
  static const uint32_t others[] = {0x4a182741, 0x7f30e61c, 0x9b115563, 0x1620b2ce, 0x82403d12, 0x31e34dac, 0x9310b36c,
                                    0x03752c98, 0x154cc798, 0x1ca2cd66, 0x5c0c68d3, 0x4fdd3337, 0, 0xffffffff};
  for (unsigned i = 0; i < sizeof others / sizeof *others; ++i) CHECK(!tfp_piece_drop_takes_name(others[i]));
}

int main(void) {
  test_move();
  test_amount();
  test_choice();
  if (failures) { fprintf(stderr, "%d failed\n", failures); return 1; }
  puts("piece_drop: ok");
  return 0;
}
