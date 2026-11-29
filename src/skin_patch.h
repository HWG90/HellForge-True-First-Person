/* Round 74: the copy of the arm's pose that is drawn (docs/design/specs/2026-11-29-foregrip-direct.md, "Round 74"). Pure.
 *
 * Build 25480438's skinned meshes are drawn from messages, not from the units' world matrices: exe+0x4f20b0 (rcx a message
 * queue, rdx a unit's scene graph = the unit + 0x60, whose world matrices are at +0x28; r8 the node indices, r9d their
 * count) allocates a message through exe+0x4f1ea0, appends it to the queue with one `xchg [queue+8]` (the queue's tail; its
 * list starts at the sentinel queue+0x18, each node's first qword the next node) and fills it with each node's world matrix
 * as 3 x 4 floats (transposed: rows are the matrix's columns), 48 bytes each. In the game's frame the copy runs on the job
 * workers, in jobs (exe+0x1a4c10) that World.update_scene (exe+0x1b0b10) kicks at exe+0x1b116e through exe+0x1b20e0, into
 * the workers' queues; World.update_unit runs it on the calling thread (through exe+0x1b2dc0) into another queue. This
 * mod's reach refreshes the rig and its arm units with World.update_unit after update_scene, so a frame carries two
 * messages for each of those meshes, the game's pose (the workers') and the reach (the game thread's), in different
 * queues, and the drawn one is whichever the render side applies last.
 *
 * A message, as exe+0x4f1ea0 lays it out: the node at N: +0 next, +8 u32 size, +0xc u16 0, +0xe u16 the payload's offset
 * from N; the payload P: +0 u32 type (2), +4 u32 an id, +8 u32 the count, +0xc u32 the matrices' offset from P, +0x10 u32
 * the u16 node indices' offset from P. tfp_skin_patch copies the matrices of one message (the reach's) over another's (the
 * game's) when both are type 2 with the same count and the same indices, and both lie inside their nodes' sizes. */
#ifndef TFP_SKIN_PATCH_H
#define TFP_SKIN_PATCH_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TFP_SKIN_COPY      UINT32_C(0x4f20b0)  /* exe: the copy (rcx queue, rdx scene graph, r8 indices, r9d count) */
#define TFP_SKIN_PIN {"skin_copy",true,UINT32_C(0x4f20b0),"4585c90f84bc00000048895c24084889742410574883ec20418bd9498bf04c8b4a48448bc3488bfae8c3fdffff"}
#define TFP_SKIN_LIVE 16
#define TFP_SKIN_GRAPH_WORLDS 0x28              /* the scene graph's world matrices (the unit's +0x88: the graph is the unit + 0x60) */
#define TFP_SKIN_QUEUE_TAIL   0x08
#define TFP_SKIN_TYPE  2u
#define TFP_SKIN_MATRIX 48u
#define TFP_SKIN_MAX_NODES 512u

typedef struct TfpSkinMessage { uint8_t *matrices; const uint16_t *indices; uint32_t count, id; } TfpSkinMessage;
/* The message at node (size checked); false: not a skin message laid out as above. */
static inline bool tfp_skin_message(uint8_t *node, TfpSkinMessage *m) {
  uint32_t size, type, count, moff, ioff, id;
  uint16_t poff;
  if (!node) return false;
  memcpy(&size, node + 8, 4), memcpy(&poff, node + 0xe, 2);
  if (size < 0x18 || size > (1u << 20) || poff < 0x10 || (uint32_t)poff + 0x14 > size) return false;
  uint8_t *p = node + poff;
  memcpy(&type, p, 4), memcpy(&id, p + 4, 4), memcpy(&count, p + 8, 4), memcpy(&moff, p + 0xc, 4), memcpy(&ioff, p + 0x10, 4);
  if (type != TFP_SKIN_TYPE || !count || count > TFP_SKIN_MAX_NODES) return false;
  const uint64_t end = (uint64_t)poff + 0, msize = (uint64_t)count * TFP_SKIN_MATRIX, isize = (uint64_t)count * 2;
  if (end + moff + msize > size || end + ioff + isize > size || moff < 0x14 || ioff < 0x14) return false;
  m->matrices = p + moff, m->indices = (const uint16_t *)(const void *)(p + ioff), m->count = count, m->id = id;
  return true;
}
/* The message at node is the copy of these indices (as exe+0x4f20b0 was given them: 32-bit, stored as u16). */
static inline bool tfp_skin_message_of(uint8_t *node, const int32_t *indices, uint32_t count) {
  TfpSkinMessage m;
  if (!tfp_skin_message(node, &m) || m.count != count) return false;
  for (uint32_t i = 0; i < count; i++)
    if (m.indices[i] != (uint16_t)indices[i]) return false;
  return true;
}
/* 1: dst's matrices are now src's; 0: not the same mesh's message (type, count, indices, id); -1: either is not a skin message. */
static inline int tfp_skin_patch(uint8_t *dst_node, uint8_t *src_node) {
  TfpSkinMessage d, s;
  if (!tfp_skin_message(dst_node, &d) || !tfp_skin_message(src_node, &s)) return -1;
  if (d.count != s.count || d.id != s.id || memcmp(d.indices, s.indices, (size_t)d.count * 2)) return 0;
  memcpy(d.matrices, s.matrices, (size_t)d.count * TFP_SKIN_MATRIX);
  return 1;
}
/* Round 75: round 74's patch never matched in the game (session 1: 150 of 150 of the workers' messages a second "left"): each
 * copy carries the nodes its own dirty bits name (the workers' job builds its index list at exe+0x1a5370, World.update_unit's
 * through exe+0x4f2180), so the game's message and the reach's never have the same nodes. Instead the game's message is
 * refilled from the unit's own world matrices (`worlds`: 64 bytes a node, 4 x 4 floats), which hold the reach once the
 * refresh has run, in the copy's layout (exe+0x4f210e..0x4f215d: the message's row r, column c is the matrix's [c][r]).
 * nodes: the unit's node count (its scene graph +0x10, the bound exe+0x4f2180 walks); a message naming a node past it is left
 * as it is. Returns the matrices written (0: not a skin message, or left alone). */
#define TFP_SKIN_GRAPH_NODES 0x10
static inline uint32_t tfp_skin_refill(uint8_t *node, const uint8_t *worlds, uint32_t nodes) {
  TfpSkinMessage m;
  if (!worlds || !tfp_skin_message(node, &m)) return 0;
  for (uint32_t i = 0; i < m.count; i++)
    if (m.indices[i] >= nodes) return 0;
  for (uint32_t i = 0; i < m.count; i++) {
    const uint8_t *w = worlds + (size_t)m.indices[i] * 64;
    uint8_t *out = m.matrices + (size_t)i * TFP_SKIN_MATRIX;
    for (unsigned r = 0; r < 3; r++)
      for (unsigned c = 0; c < 4; c++) memcpy(out + 4 * (r * 4 + c), w + 4 * (c * 4 + r), 4);
  }
  return m.count;
}
/* How many nodes two messages have in common (for the log: why round 74's patch did not match). */
static inline uint32_t tfp_skin_common(uint8_t *a_node, uint8_t *b_node) {
  TfpSkinMessage a, b;
  uint32_t n = 0;
  if (!tfp_skin_message(a_node, &a) || !tfp_skin_message(b_node, &b)) return 0;
  for (uint32_t i = 0; i < a.count; i++)
    for (uint32_t j = 0; j < b.count; j++)
      if (a.indices[i] == b.indices[j]) { n++; break; }
  return n;
}
#endif
