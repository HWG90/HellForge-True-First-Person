/* Round 74: the skin messages (src/skin_patch.h): a message laid out as exe+0x4f1ea0 lays it out, recognised, matched to the
 * indices it was copied for, and one message's matrices copied over another's only when both are the same mesh's.
 *
 * Round 75: the two copies of a mesh carry different nodes (each copies the nodes its own dirty bits name: exe+0x1a5370 on the
 * workers, exe+0x4f2180 for World.update_unit), so a message is refilled from the unit's live world matrices instead
 * (tfp_skin_refill), in the copy's own layout (exe+0x4f20f0: each row of the message a column of the 4 x 4 matrix).
 *
 *   skin_patch_test */
#include "skin_patch.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* A node with its payload at 0x20: header 0x18, indices right after, matrices 16-aligned after them (as exe+0x4f1ea0). */
static uint8_t *message(uint8_t *node, uint32_t id, const int32_t *indices, uint32_t count, float fill) {
  memset(node, 0, 4096);
  const uint16_t poff = 0x20;
  const uint32_t ioff = 0x18, moff = (ioff + count * 2 + 15) & ~15u, size = poff + moff + count * TFP_SKIN_MATRIX;
  memcpy(node + 8, &size, 4), memcpy(node + 0xe, &poff, 2);
  uint8_t *p = node + poff;
  const uint32_t type = TFP_SKIN_TYPE;
  memcpy(p, &type, 4), memcpy(p + 4, &id, 4), memcpy(p + 8, &count, 4), memcpy(p + 0xc, &moff, 4), memcpy(p + 0x10, &ioff, 4);
  for (uint32_t i = 0; i < count; i++) {
    const uint16_t n = (uint16_t)indices[i];
    memcpy(p + ioff + 2 * i, &n, 2);
    for (unsigned k = 0; k < 12; k++) { const float v = fill + (float)(i * 12 + k); memcpy(p + moff + i * TFP_SKIN_MATRIX + 4 * k, &v, 4); }
  }
  return node;
}
static float first(uint8_t *node, uint32_t i) {
  TfpSkinMessage m;
  float v;
  if (!tfp_skin_message(node, &m)) return -1;
  memcpy(&v, m.matrices + i * TFP_SKIN_MATRIX, 4);
  return v;
}
int main(void) {
  static uint8_t a[4096], b[4096], c[4096];
  const int32_t idx[5] = {0, 7, 10, 12, 13}, other[5] = {0, 7, 10, 12, 14};
  TfpSkinMessage m;
  message(a, 0x55, idx, 5, 1000), message(b, 0x55, idx, 5, 0);
  CHECK(tfp_skin_message(a, &m) && m.count == 5 && m.id == 0x55 && m.indices[4] == 13);
  CHECK(tfp_skin_message_of(a, idx, 5) && !tfp_skin_message_of(a, other, 5) && !tfp_skin_message_of(a, idx, 4));
  CHECK(tfp_skin_patch(a, b) == 1 && first(a, 0) == 0.0f && first(a, 4) == 48.0f); /* the game's message carries the reach's matrices */
  message(a, 0x55, idx, 5, 1000), message(c, 0x56, idx, 5, 0);
  CHECK(tfp_skin_patch(a, c) == 0 && first(a, 0) == 1000.0f); /* another mesh (id): untouched */
  message(c, 0x55, other, 5, 0);
  CHECK(tfp_skin_patch(a, c) == 0 && first(a, 0) == 1000.0f); /* other nodes: untouched */
  message(c, 0x55, idx, 4, 0);
  CHECK(tfp_skin_patch(a, c) == 0); /* another count */
  uint32_t type = 3;
  message(c, 0x55, idx, 5, 0), memcpy(c + 0x20, &type, 4);
  CHECK(tfp_skin_patch(a, c) == -1 && !tfp_skin_message(c, &m)); /* not a skin message */
  uint32_t small = 0x40;
  message(c, 0x55, idx, 5, 0), memcpy(c + 8, &small, 4);
  CHECK(!tfp_skin_message(c, &m)); /* the matrices would run past the node */
  CHECK(!tfp_skin_message(NULL, &m));
  { /* round 75: refilled from the live world matrices, whatever nodes the message carries */
    static float worlds[16 * 16];
    for (unsigned i = 0; i < 16 * 16; i++) worlds[i] = (float)i;
    const int32_t some[3] = {2, 7, 15};
    message(a, 0x55, some, 3, 1000);
    CHECK(tfp_skin_refill(a, (const uint8_t *)worlds, 16) == 3);
    CHECK(tfp_skin_message(a, &m));
    for (uint32_t i = 0; i < 3; i++)
      for (unsigned r = 0; r < 3; r++)
        for (unsigned c = 0; c < 4; c++) {
          float v;
          memcpy(&v, m.matrices + i * TFP_SKIN_MATRIX + 4 * (r * 4 + c), 4);
          CHECK(v == worlds[some[i] * 16 + c * 4 + r]); /* exe+0x4f210e..0x4f215d: row r, column c = W[c][r] */
        }
    CHECK(m.indices[0] == 2 && m.indices[2] == 15); /* the indices are the game's */
    message(a, 0x55, some, 3, 1000);
    CHECK(tfp_skin_refill(a, (const uint8_t *)worlds, 15) == 0 && first(a, 0) == 1000.0f); /* a node past the unit's count: untouched */
    CHECK(tfp_skin_refill(a, NULL, 16) == 0 && tfp_skin_refill(NULL, (const uint8_t *)worlds, 16) == 0);
    message(c, 0x55, idx, 5, 0), memcpy(c + 0x20, &type, 4);
    CHECK(tfp_skin_refill(c, (const uint8_t *)worlds, 16) == 0); /* not a skin message */
    /* the common nodes of two messages (the diagnosis of round 74's unmatched patch) */
    const int32_t x[4] = {1, 3, 5, 9}, y[3] = {3, 9, 11};
    message(a, 0x55, x, 4, 0), message(b, 0x55, y, 3, 0);
    CHECK(tfp_skin_common(a, b) == 2 && tfp_skin_common(a, NULL) == 0);
  }
  printf("skin patch: %u checks passed\n", checks);
  return 0;
}
