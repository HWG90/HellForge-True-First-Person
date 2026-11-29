/* Round 74: the skin messages (src/skin_patch.h): a message laid out as exe+0x4f1ea0 lays it out, recognised, matched to the
 * indices it was copied for, and one message's matrices copied over another's only when both are the same mesh's.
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
  printf("skin patch: %u checks passed\n", checks);
  return 0;
}
