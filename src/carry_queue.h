#ifndef TFP_CARRY_QUEUE_H
#define TFP_CARRY_QUEUE_H

#include "carry_presentation.h"

typedef struct TfpCarryQueueLink {
  struct TfpCarryQueueLink *next;
} TfpCarryQueueLink;

/* Build 25480438. The queue allocator initializes these fields at
 * exe+0x9e600. The indexed writer reads allocator and tail only. */
typedef struct TfpCarryNativeQueue {
  void *allocator;
  TfpCarryQueueLink *tail, *reader;
  TfpCarryQueueLink first;
  uint64_t reserved_20;
  uint32_t kind, reserved_2c;
} TfpCarryNativeQueue;

typedef struct TfpCarryNativePool {
  uint8_t reserved_00[0x88];
  void *message_allocator;
  uint32_t generation;
  uint16_t queues, capacity;
  TfpCarryNativeQueue *chunks[4];
  TfpCarryNativeQueue first, last;
} TfpCarryNativePool;

typedef struct TfpCarryNativeScene {
  uint8_t reserved_00[0x10];
  const TfpCarryNativePool *pool;
} TfpCarryNativeScene;

_Static_assert(offsetof(TfpCarryNativeQueue, tail) == TFP_SKIN_QUEUE_TAIL &&
               offsetof(TfpCarryNativeQueue, reader) == TFP_SKIN_QUEUE_READ &&
               offsetof(TfpCarryNativeQueue, first) == TFP_SKIN_QUEUE_SENTINEL &&
               offsetof(TfpCarryNativeQueue, kind) == 0x28 &&
               sizeof(TfpCarryNativeQueue) == TFP_SKIN_QUEUE_SIZE, "native queue layout");
_Static_assert(offsetof(TfpCarryNativePool, message_allocator) == 0x88 &&
               offsetof(TfpCarryNativePool, generation) == 0x90 &&
               offsetof(TfpCarryNativePool, queues) == TFP_SKIN_POOL_COUNT &&
               offsetof(TfpCarryNativePool, chunks) == TFP_SKIN_POOL_CHUNKS &&
               offsetof(TfpCarryNativePool, first) == 0xb8 &&
               offsetof(TfpCarryNativePool, last) == 0xe8, "native queue pool layout");
_Static_assert(offsetof(TfpCarryNativeScene, pool) == TFP_SKIN_SCENE_POOL, "native scene pool offset");

typedef struct TfpCarryQueueState {
  const TfpCarryNativeScene *scene;
  const TfpCarryNativePool *pool;
  TfpCarryNativeQueue *queue;
  TfpCarryQueueLink *first, *tail;
  void *allocator;
  uint32_t generation, kind;
  uint16_t count, queue_index;
} TfpCarryQueueState;

enum { TFP_CARRY_POOL_QUEUES = 64, TFP_CARRY_FIRST_QUEUE = 64, TFP_CARRY_LAST_QUEUE = 65 };

static inline const TfpCarryNativeQueue *tfp_carry_pool_queue(const TfpCarryNativePool *pool, uint16_t index) {
  if (index == TFP_CARRY_FIRST_QUEUE) return &pool->first;
  if (index == TFP_CARRY_LAST_QUEUE) return &pool->last;
  if (index >= pool->queues || index >= TFP_CARRY_POOL_QUEUES) return NULL;
  const TfpCarryNativeQueue *chunk = pool->chunks[index / 16];
  return chunk ? chunk + index % 16 : NULL;
}

/* The caller holds the outgoing pool on the producer thread. Capture
 * the queue identity before collecting and planning its messages. */
static inline TfpCarryQueueState tfp_carry_bind_queue(const TfpCarryNativeScene *scene, const TfpCarryNativePool *pool,
                                                      uint16_t index) {
  TfpCarryNativeQueue *queue = (TfpCarryNativeQueue *)(uintptr_t)tfp_carry_pool_queue(pool, index);
  if (scene->pool != pool || !queue || !queue->allocator || queue->reader != &queue->first ||
      !queue->first.next || !queue->tail || queue->tail == &queue->first || queue->tail->next)
    return (TfpCarryQueueState){0};
  return (TfpCarryQueueState){.scene = scene, .pool = pool, .queue = queue, .first = queue->first.next,
                              .tail = queue->tail, .allocator = queue->allocator, .generation = pool->generation,
                              .kind = queue->kind, .count = pool->queues, .queue_index = index};
}

static inline bool tfp_carry_queue_unchanged(const TfpCarryQueueState *state) {
  if (!state->scene || !state->pool || !state->queue || !state->tail ||
      state->count > TFP_CARRY_POOL_QUEUES || state->scene->pool != state->pool ||
      state->pool->generation != state->generation || state->pool->queues != state->count) return false;
  const TfpCarryNativeQueue *queue = state->queue;
  return tfp_carry_pool_queue(state->pool, state->queue_index) == queue &&
         queue->kind == state->kind && queue->allocator == state->allocator &&
         queue->reader == &queue->first && queue->first.next == state->first &&
         queue->tail == state->tail && !state->tail->next;
}

#if defined(_WIN32)
typedef void (*TfpCarryIndexedWriter)(TfpCarryNativeQueue *, const TfpCarryCopyGraph *, const int32_t *, uint32_t);
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
typedef void (__attribute__((ms_abi)) *TfpCarryIndexedWriter)(TfpCarryNativeQueue *, const TfpCarryCopyGraph *,
                                                              const int32_t *, uint32_t);
#endif

/* World.update_unit requests one kind-3 worker when none exists.
 * Return value is the worker index before incrementing the count. */
#if defined(_WIN32)
typedef uint32_t (*TfpCarryAddWorker)(TfpCarryNativePool *, uint32_t, uint32_t);
#else
typedef uint32_t (__attribute__((ms_abi)) *TfpCarryAddWorker)(TfpCarryNativePool *, uint32_t, uint32_t);
#endif

/* Allocate off the outgoing list. The arena still owns any abandoned
 * nodes until the pool is retired. */
static inline bool tfp_carry_stage_message(TfpCarryNativeQueue *detached, const TfpCarryCopyGraph *graph,
                                            const TfpCarryMissingNodes *pending, TfpCarryIndexedWriter write_indices) {
  if (!write_indices || pending->count > TFP_SKIN_MAX_NODES) return false;
  TfpCarryQueueLink *last = detached->tail;
  write_indices(detached, graph, pending->indices, pending->count);
  TfpSkinMessage added;
  if (!detached->tail || detached->tail == last || last->next != detached->tail || detached->tail->next ||
      !tfp_skin_message((uint8_t *)detached->tail, &added) ||
      added.id != graph->id || added.count != pending->count) return false;
  for (uint32_t i = 0; i < added.count; ++i)
    if (added.indices[i] != (uint32_t)pending->indices[i]) return false;
  return true;
}

typedef struct TfpCarryQueueWork {
  TfpCarryQueueMessage *messages;
  TfpCarryQueueEdit *edits;
  TfpCarryMissingNodes *missing;
  unsigned message_capacity, graph_capacity, required_graphs;
} TfpCarryQueueWork;

/* Scan the serial queues as well as the worker queues so every native
 * write for a selected graph receives the same correction. */
static inline bool tfp_carry_find_queue_messages(const TfpCarryNativeQueue *queue, const TfpCarryCopyGraph *graphs,
                                                 unsigned graph_count, TfpCarryQueueMessage *messages,
                                                 unsigned capacity, unsigned *used) {
  if (queue->reader != &queue->first || !queue->tail || queue->tail->next) return false;
  if (!queue->first.next) return queue->tail == &queue->first;
  const TfpCarryQueueLink *link = queue->first.next;
  for (unsigned visited = 0; link && visited < 131072; ++visited, link = link->next) {
    uint8_t *node = (uint8_t *)(uintptr_t)link;
    uint32_t size, type, id;
    uint16_t payload;
    memcpy(&size, node + 8, 4);
    memcpy(&payload, node + 0xe, 2);
    if (payload < 0x10 || (uint32_t)payload + 4 > size) return false;
    memcpy(&type, node + payload, 4);
    if (type == TFP_SKIN_TYPE) {
      if ((uint32_t)payload + 8 > size) return false;
      memcpy(&id, node + payload + 4, 4);
      if (tfp_carry_queue_graph(graphs, graph_count, id) < graph_count) {
        TfpSkinMessage skin;
        uint32_t metadata;
        if (*used >= capacity || (uint32_t)payload + 0x18 > size || !tfp_skin_message(node, &skin) ||
            (uintptr_t)skin.indices % _Alignof(uint16_t) ||
            !tfp_carry_disjoint(node, payload + 0x18u, skin.indices, skin.count * sizeof *skin.indices) ||
            !tfp_carry_disjoint(node, payload + 0x18u, skin.matrices, skin.count * TFP_SKIN_MATRIX) ||
            !tfp_carry_disjoint(skin.indices, skin.count * sizeof *skin.indices,
                                skin.matrices, skin.count * TFP_SKIN_MATRIX)) return false;
        memcpy(&metadata, node + payload + 0x14, 4);
        if (metadata && (metadata < 0x18 || (uint64_t)payload + metadata + 16 > size ||
                         !tfp_carry_disjoint(node + payload + metadata, 16, skin.matrices,
                                             skin.count * TFP_SKIN_MATRIX))) return false;
        messages[(*used)++] = (TfpCarryQueueMessage){.skin = skin, .queue = (uintptr_t)queue};
      }
    }
    if (link == queue->tail) return true;
  }
  return false;
}

typedef enum {
  TFP_QUEUE_OK, TFP_QUEUE_INVALID, TFP_QUEUE_SCAN, TFP_QUEUE_BIND, TFP_QUEUE_NO_GRAPH,
  TFP_QUEUE_PLAN, TFP_QUEUE_REQUIRED, TFP_QUEUE_CHANGED, TFP_QUEUE_APPEND
} TfpCarryQueueResult;

/* Entry point for an exclusively held, unpublished native producer pool.
 * The caller supplies the build-qualified writer (its original trampoline
 * if there is an active skin hook) and the already bound current assembly. */
static inline TfpCarryQueueResult tfp_carry_update_pool_result(const TfpCarryNativeScene *scene, const TfpCarryCopyGraph *graphs,
                                         const uint8_t *const *moves, unsigned graph_count, TfpCarryQueueWork work,
                                         TfpCarryIndexedWriter write_indices) {
  if (!scene || !scene->pool || !graphs || !moves || !graph_count || graph_count > work.graph_capacity ||
      work.required_graphs > graph_count || !work.messages || !work.edits ||
      !work.missing || !work.message_capacity) return TFP_QUEUE_INVALID;
  const TfpCarryNativePool *pool = scene->pool;
  const uint16_t num_queues = pool->queues;
  const uint32_t generation = pool->generation;
  if (num_queues > TFP_CARRY_POOL_QUEUES || num_queues > pool->capacity) return TFP_QUEUE_INVALID;
  unsigned used = 0;
  struct { TfpCarryQueueState state; TfpCarryNativeQueue detached; } batches[TFP_CARRY_POOL_QUEUES + 2];
  unsigned batch_count = 0;
  for (uint16_t q = 0; q < num_queues + 2u; ++q) {
    const uint16_t index = q < num_queues ? q : TFP_CARRY_FIRST_QUEUE + q - num_queues;
    const TfpCarryNativeQueue *queue = tfp_carry_pool_queue(pool, index);
    const unsigned prior = used;
    if (!queue || !tfp_carry_find_queue_messages(queue, graphs, graph_count, work.messages,
                                                   work.message_capacity, &used)) return TFP_QUEUE_SCAN;
    if (used == prior) continue;
    TfpCarryQueueState state = tfp_carry_bind_queue(scene, pool, index);
    if (!state.scene || state.generation != generation || state.count != num_queues) return TFP_QUEUE_BIND;
    batches[batch_count].state = state;
    TfpCarryNativeQueue *detached = &batches[batch_count++].detached;
    *detached = (TfpCarryNativeQueue){.allocator = state.allocator, .kind = state.kind};
    detached->tail = detached->reader = &detached->first;
  }
  if (!batch_count) return TFP_QUEUE_NO_GRAPH;
  if (!tfp_carry_plan_pool(work.messages, used, graphs, moves, graph_count, work.edits, work.missing))
    return TFP_QUEUE_PLAN;
  for (unsigned g = 0; g < work.required_graphs; ++g)
    if (!work.missing[g].queue) return TFP_QUEUE_REQUIRED;
  for (unsigned g = 0; g < graph_count; ++g) {
    const TfpCarryMissingNodes *pending = &work.missing[g];
    if (!pending->count) continue;
    unsigned batch = 0;
    if (pending->queue) {
      while (batch < batch_count && (uintptr_t)batches[batch].state.queue != pending->queue) ++batch;
    }
    if (batch == batch_count || !tfp_carry_queue_unchanged(&batches[batch].state)) return TFP_QUEUE_CHANGED;
    if (!tfp_carry_stage_message(&batches[batch].detached, &graphs[g], pending, write_indices)) return TFP_QUEUE_APPEND;
  }
  for (unsigned b = 0; b < batch_count; ++b)
    if (!tfp_carry_queue_unchanged(&batches[b].state)) return TFP_QUEUE_CHANGED;
  tfp_carry_apply_queue(work.edits, used);
  for (unsigned b = 0; b < batch_count; ++b) {
    const TfpCarryQueueState *state = &batches[b].state;
    const TfpCarryNativeQueue *detached = &batches[b].detached;
    if (!detached->first.next) continue;
    state->tail->next = detached->first.next;
    state->queue->tail = detached->tail;
  }
  return TFP_QUEUE_OK;
}

static inline bool tfp_carry_stage_graphs(TfpCarryNativeQueue *packet, const TfpCarryCopyGraph *graphs,
                                          const uint8_t *const *moves, unsigned count, TfpCarryIndexedWriter writer) {
  packet->tail = packet->reader = &packet->first;
  for (unsigned g = 0; g < count; ++g) {
    if (!graphs[g].worlds || !graphs[g].nodes || graphs[g].nodes > TFP_SKIN_MAX_NODES) return false;
    const uint8_t *mask = moves ? moves[g] : NULL;
    TfpCarryMissingNodes pending = {0};
    for (uint32_t n = 0; n < graphs[g].nodes; ++n)
      if (!mask || mask[n]) pending.indices[pending.count++] = (int32_t)n;
    if (pending.count && !tfp_carry_stage_message(packet, &graphs[g], &pending, writer)) return false;
  }
  return packet->first.next != NULL;
}

/* Called only after a complete scan found no message for the local
 * assembly. A worker already carrying a native skin packet can also
 * deliver its missing palette in this generation. */
static inline TfpCarryQueueResult tfp_carry_submit_missing_graphs(const TfpCarryNativeScene *scene,
    const TfpCarryCopyGraph *graphs, const uint8_t *const *moves, unsigned count, TfpCarryIndexedWriter writer) {
  const TfpCarryNativePool *pool = scene->pool;
  if (!pool || pool->queues > TFP_CARRY_POOL_QUEUES || pool->queues > pool->capacity || !graphs || !count)
    return TFP_QUEUE_INVALID;
  for (uint16_t q = 0; q < pool->queues; ++q) {
    TfpCarryQueueState state = tfp_carry_bind_queue(scene, pool, q);
    TfpSkinMessage native;
    if (!state.queue || state.kind != 3 || !tfp_skin_message((uint8_t *)state.tail, &native)) continue;
    TfpCarryNativeQueue packet = {.allocator = state.allocator, .kind = state.kind};
    if (!tfp_carry_stage_graphs(&packet, graphs, moves, count, writer)) return TFP_QUEUE_APPEND;
    if (!tfp_carry_queue_unchanged(&state)) return TFP_QUEUE_CHANGED;
    state.tail->next = packet.first.next;
    state.queue->tail = packet.tail;
    return TFP_QUEUE_OK;
  }
  return TFP_QUEUE_NO_GRAPH;
}

/* Use only after the full scene scan found no native packet for this
 * assembly. Stage all selected nodes before requesting a worker in
 * an already allocated chunk. A failed copy leaves the pool untouched. */
static inline TfpCarryQueueResult tfp_carry_create_skin_worker(const TfpCarryNativeScene *scene,
    const TfpCarryCopyGraph *graphs, const uint8_t *const *moves, unsigned count,
    TfpCarryIndexedWriter writer, TfpCarryAddWorker add_worker) {
  const TfpCarryNativePool *pool = scene->pool;
  if (!pool || !graphs || !count) return TFP_QUEUE_INVALID;
  const uint16_t index = pool->queues;
  if (!add_worker || !pool->message_allocator || index >= TFP_CARRY_POOL_QUEUES || index >= pool->capacity ||
      !pool->chunks[index / 16]) return TFP_QUEUE_NO_GRAPH;
  for (uint16_t i = 0; i < index; ++i) {
    const TfpCarryNativeQueue *queue = tfp_carry_pool_queue(pool, i);
    if (!queue || queue->kind == 3) return TFP_QUEUE_NO_GRAPH;
  }
  const uint32_t generation = pool->generation;
  const TfpCarryNativeQueue *chunk = pool->chunks[index / 16];
  TfpCarryNativeQueue packet = {.allocator = pool->message_allocator, .kind = 3};
  if (!tfp_carry_stage_graphs(&packet, graphs, moves, count, writer)) return TFP_QUEUE_APPEND;
  if (scene->pool != pool || pool->generation != generation || pool->queues != index ||
      pool->capacity <= index || pool->chunks[index / 16] != chunk || pool->message_allocator != packet.allocator)
    return TFP_QUEUE_CHANGED;
  if (add_worker((TfpCarryNativePool *)(uintptr_t)pool, 1, 3) != index || scene->pool != pool ||
      pool->generation != generation || pool->queues != index + 1u || pool->chunks[index / 16] != chunk)
    return TFP_QUEUE_CHANGED;
  TfpCarryNativeQueue *queue = pool->chunks[index / 16] + index % 16;
  if (queue->kind != 3 || queue->allocator != packet.allocator || queue->first.next ||
      queue->reader != &queue->first || queue->tail != &queue->first) return TFP_QUEUE_CHANGED;
  queue->first.next = packet.first.next;
  queue->tail = packet.tail;
  return TFP_QUEUE_OK;
}

static inline TfpCarryQueueResult tfp_carry_submit_missing_magazine(const TfpCarryNativeScene *scene,
    const TfpCarryCopyGraph *magazine, TfpCarryIndexedWriter writer) {
  if (!magazine->worlds || !magazine->nodes || magazine->nodes > TFP_SKIN_MAX_NODES) return TFP_QUEUE_INVALID;
  return tfp_carry_submit_missing_graphs(scene, magazine, NULL, 1, writer);
}

static inline TfpCarryQueueResult tfp_carry_create_magazine_worker(const TfpCarryNativeScene *scene,
    const TfpCarryCopyGraph *magazine, TfpCarryIndexedWriter writer, TfpCarryAddWorker add_worker) {
  if (!magazine->worlds || !magazine->nodes || magazine->nodes > TFP_SKIN_MAX_NODES) return TFP_QUEUE_INVALID;
  return tfp_carry_create_skin_worker(scene, magazine, NULL, 1, writer, add_worker);
}

static inline bool tfp_carry_update_pool(const TfpCarryNativeScene *scene, const TfpCarryCopyGraph *graphs,
                                         const uint8_t *const *moves, unsigned graph_count, TfpCarryQueueWork work,
                                         TfpCarryIndexedWriter writer) {
  return tfp_carry_update_pool_result(scene, graphs, moves, graph_count, work, writer) == TFP_QUEUE_OK;
}

#endif
