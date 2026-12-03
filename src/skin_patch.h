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
#include "arm_graft.h"

#define TFP_SKIN_COPY      UINT32_C(0x4f20b0)  /* exe: the copy (rcx queue, rdx scene graph, r8 indices, r9d count) */
#define TFP_SKIN_PIN {"skin_copy",true,UINT32_C(0x4f20b0),"4585c90f84bc00000048895c24084889742410574883ec20418bd9498bf04c8b4a48448bc3488bfae8c3fdffff"}
#define TFP_SKIN_LIVE 16
/* Round 81: the render side's applier of one queue (exe+0x1e84a0: rcx the render scene, rdx the queue, r8, r9, one more on the
 * stack; a type-2 message's matrices go into the render mesh's palette there), run as a job per kind-3/4 queue (exe+0x1e9500)
 * and in order for the others (exe+0x1e9540). The feel build's apply probe hooks it to read each queue before it is applied. */
#define TFP_SKIN_APPLY_PIN {"skin_apply",true,UINT32_C(0x1e84a0),"488bc44c89401848895010555356574154415541564157488d68a84881ec180100000f2978984c8d9910010000"}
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
static inline void tfp_skin_pack_world(uint8_t *out, const uint8_t *world) {
  for (unsigned r = 0; r < 3; r++)
    for (unsigned c = 0; c < 4; c++) memcpy(out + 4 * (r * 4 + c), world + 4 * (c * 4 + r), 4);
}

static inline uint32_t tfp_skin_refill(uint8_t *node, const uint8_t *worlds, uint32_t nodes) {
  TfpSkinMessage m;
  if (!worlds || !tfp_skin_message(node, &m)) return 0;
  for (uint32_t i = 0; i < m.count; i++)
    if (m.indices[i] >= nodes) return 0;
  for (uint32_t i = 0; i < m.count; i++) {
    const uint8_t *w = worlds + (size_t)m.indices[i] * 64;
    uint8_t *out = m.matrices + (size_t)i * TFP_SKIN_MATRIX;
    tfp_skin_pack_world(out, w);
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
/* Round 81: where a message's queue is. A world's scene object (world + 0x2301f8) holds its current message pool at +0x10; a
 * pool's queues come from exe+0x9e570, 0x30 bytes each, 16 to a 0x300-byte chunk (the chunks' pointers at pool + 0x98, the
 * count at pool + 0x94, u16). The render preparation (exe+0x318090 -> exe+0x108780) hands the pool to the render thread and
 * puts a new one in; the render side reads a queue from its +0x10 (the sentinel at +0x18 until the first message is taken). */
#define TFP_SKIN_WORLD_SCENE   UINT32_C(0x2301f8)
#define TFP_SKIN_SCENE_POOL    0x10
#define TFP_SKIN_POOL_COUNT    0x94
#define TFP_SKIN_POOL_CHUNKS   0x98
#define TFP_SKIN_QUEUE_SIZE    0x30u
#define TFP_SKIN_QUEUE_READ    0x10
#define TFP_SKIN_QUEUE_SENTINEL 0x18
static inline bool tfp_skin_queue_in_pool(const uint8_t *pool, const uint8_t *queue) {
  uint16_t count;
  if (!pool || !queue) return false;
  memcpy(&count, pool + TFP_SKIN_POOL_COUNT, 2);
  for (unsigned c = 0; c < (count + 15u) / 16u && c < 16; c++) {
    uint64_t chunk;
    memcpy(&chunk, pool + TFP_SKIN_POOL_CHUNKS + 8 * c, 8);
    const uint64_t q = (uint64_t)(uintptr_t)queue;
    if (!chunk || q < chunk || q >= chunk + 16 * TFP_SKIN_QUEUE_SIZE || (q - chunk) % TFP_SKIN_QUEUE_SIZE) continue;
    return c * 16 + (q - chunk) / TFP_SKIN_QUEUE_SIZE < count;
  }
  return false;
}
static inline bool tfp_skin_queue_read(const uint8_t *queue) {
  uint64_t at;
  memcpy(&at, queue + TFP_SKIN_QUEUE_READ, 8);
  return at != (uint64_t)(uintptr_t)(queue + TFP_SKIN_QUEUE_SENTINEL);
}
/* Round 81: the early refill. The render side takes the workers' messages of a frame before the render preparation (the
 * pool holding them is handed over between update_scene's copies and the preparation, and the render thread applies it
 * while the game thread goes on: docs/design/specs/2026-11-29-foregrip-direct.md "Round 81"), so a refill at the write comes
 * too late on most frames. Instead the worker's own message is refilled right after the copy appends it, from the previous
 * frame's reach: each node the reach moved relative to the rig's node 7 (the presentation root, which nothing of this mod
 * writes) is kept as its world matrix relative to node 7 (tfp_skin_early_keep, at the write: the mesh's worlds before it, the
 * game's, and after it, the reach's, with node 7 of each), and put on node 7 as the worker finds it (tfp_skin_early_refill).
 * The nodes the reach did not move keep the game's matrices of this frame. */
#define TFP_SKIN_EARLY_NODES 256u
#define TFP_SKIN_EARLY_MOVED 1e-5f
typedef struct TfpSkinEarly { uint32_t nodes; uint8_t mask[TFP_SKIN_EARLY_NODES]; TfpGraftMatrix rel[TFP_SKIN_EARLY_NODES]; } TfpSkinEarly;
static inline uint32_t tfp_skin_early_keep(TfpSkinEarly *e, const uint8_t *game, const uint8_t *reach, uint32_t nodes, const TfpGraftMatrix *game_root,
                                           const TfpGraftMatrix *reach_root) {
  uint32_t moved = 0;
  e->nodes = 0;
  if (!game || !reach || !game_root || !reach_root || !nodes || nodes > TFP_SKIN_EARLY_NODES) return 0;
  for (uint32_t i = 0; i < nodes; i++) {
    TfpGraftMatrix g, r;
    memcpy(&g, game + (size_t)i * 64, 64), memcpy(&r, reach + (size_t)i * 64, 64);
    const TfpGraftMatrix gr = tfp_graft_relative(&g, game_root), rr = tfp_graft_relative(&r, reach_root);
    float worst = 0;
    for (unsigned k = 0; k < 16; k++) {
      const float d = gr.values[k] > rr.values[k] ? gr.values[k] - rr.values[k] : rr.values[k] - gr.values[k];
      if (d > worst) worst = d;
    }
    e->mask[i] = worst > TFP_SKIN_EARLY_MOVED;
    if (e->mask[i]) e->rel[i] = rr, moved++;
  }
  if (moved) e->nodes = nodes;
  return moved;
}
static inline uint32_t tfp_skin_early_refill(uint8_t *node, const TfpSkinEarly *e, const TfpGraftMatrix *root_now) {
  TfpSkinMessage m;
  uint32_t n = 0;
  if (!e || !e->nodes || !root_now || !tfp_skin_message(node, &m)) return 0;
  for (uint32_t i = 0; i < m.count; i++)
    if (m.indices[i] >= e->nodes) return 0;
  for (uint32_t i = 0; i < m.count; i++) {
    const uint32_t k = m.indices[i];
    if (!e->mask[k]) continue;
    const TfpGraftMatrix w = tfp_graft_product(&e->rel[k], root_now);
    uint8_t *out = m.matrices + (size_t)i * TFP_SKIN_MATRIX;
    for (unsigned r = 0; r < 3; r++)
      for (unsigned c = 0; c < 4; c++) memcpy(out + 4 * (r * 4 + c), &w.values[c * 4 + r], 4);
    n++;
  }
  return n;
}
#endif
