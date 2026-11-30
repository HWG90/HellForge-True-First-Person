/* Round 81's check (docs/design/specs/2026-11-29-foregrip-direct.md, "Round 81's check"): what the skin matrix copy's hook
 * (exe+0x4f20b0, src/render_slot.c skin_detour) costs the threads it runs on, and the frame times beside it. Pure; the engine
 * half is src/render_slot.c.
 *
 * The copy runs on the job workers for every skinned mesh of the world, many times a frame, so the counters are not shared:
 * each thread has its own slot (one cache line), found from its thread id and claimed once with a compare-and-swap, written
 * only by that thread with plain adds; the tick sums them once a second and takes the difference from the last sum. A thread
 * that finds no free slot within TFP_HOOK_COST_PROBE of its home counts in a shared pair (interlocked, by the caller). The
 * times are the counter's ticks (rdtsc): own is the detour's own work after the original copy has returned, copy the
 * original's (with HellForge's trampoline), so own is what this mod adds to every copy. */
#ifndef TFP_HOOK_COST_H
#define TFP_HOOK_COST_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum { TFP_HOOK_COST_SLOTS = 64, TFP_HOOK_COST_PROBE = 8 };
typedef struct TfpHookCostSlot {
  volatile uint32_t tid; /* the thread that owns it (0: free) */
  uint32_t pad;
  volatile uint64_t calls, own, copy; /* since the session's start, written by the owner only */
  volatile uint64_t most;             /* the largest own since the tick last took it */
  uint64_t pad2[3];
} TfpHookCostSlot;

static inline unsigned tfp_hook_cost_home(uint32_t tid) { return (unsigned)((tid * 2654435761u) >> 26) & (TFP_HOOK_COST_SLOTS - 1); }
/* The calling thread's slot; claim: a compare-and-swap of a free tid to the caller's (true: it holds the caller's now). NULL:
 * none free near its home. */
static inline TfpHookCostSlot *tfp_hook_cost_slot(TfpHookCostSlot *slots, uint32_t tid, bool (*claim)(volatile uint32_t *, uint32_t)) {
  const unsigned home = tfp_hook_cost_home(tid);
  for (unsigned k = 0; k < TFP_HOOK_COST_PROBE; k++) {
    TfpHookCostSlot *s = &slots[(home + k) & (TFP_HOOK_COST_SLOTS - 1)];
    if (s->tid == tid) return s;
    if (!s->tid && claim(&s->tid, tid)) return s;
  }
  return NULL;
}
static inline void tfp_hook_cost_add(TfpHookCostSlot *s, uint64_t copy, uint64_t own) {
  s->calls++, s->copy += copy, s->own += own;
  if (own > s->most) s->most = own;
}

typedef struct TfpHookCostTotals {
  uint64_t calls, own, copy, most;        /* the workers (every thread but the game thread), most since the last sum */
  uint64_t game_calls, game_own, game_most; /* the game thread (World.update_unit: the reach's own messages) */
  unsigned threads;                       /* worker threads seen since the start */
} TfpHookCostTotals;
/* Sums every slot (game: the game thread's id); shared_calls / shared_own: the overflow pair, counted with the workers. The
 * largest values are taken (cleared) here. */
static inline void tfp_hook_cost_sum(TfpHookCostSlot *slots, uint32_t game, uint64_t shared_calls, uint64_t shared_own, TfpHookCostTotals *out) {
  TfpHookCostTotals t = {0, 0, 0, 0, 0, 0, 0, 0};
  for (unsigned i = 0; i < TFP_HOOK_COST_SLOTS; i++) {
    TfpHookCostSlot *s = &slots[i];
    if (!s->tid) continue;
    const uint64_t most = s->most;
    s->most = 0;
    if (s->tid == game) {
      t.game_calls += s->calls, t.game_own += s->own;
      if (most > t.game_most) t.game_most = most;
      continue;
    }
    t.calls += s->calls, t.own += s->own, t.copy += s->copy, t.threads++;
    if (most > t.most) t.most = most;
  }
  t.calls += shared_calls, t.own += shared_own;
  *out = t;
}
/* The Cost line's part for the second between before and now; ticks_us: the counter's ticks a microsecond (0: not known yet);
 * frames: the primary draws in that second. */
static inline void tfp_hook_cost_line(char *out, size_t size, bool hooked, const TfpHookCostTotals *now, const TfpHookCostTotals *before,
                                      double ticks_us, uint64_t frames) {
  if (!hooked) { snprintf(out, size, "skin copy hook: not in"); return; }
  const uint64_t calls = now->calls - before->calls, own = now->own - before->own, copy = now->copy - before->copy;
  const uint64_t game_calls = now->game_calls - before->game_calls, game_own = now->game_own - before->game_own;
  if (!(ticks_us > 0)) {
    snprintf(out, size, "skin copy hook: %llu calls on %u worker threads, %llu on the game thread; not timed yet", (unsigned long long)calls,
             now->threads, (unsigned long long)game_calls);
    return;
  }
  const double own_us = (double)own / ticks_us;
  char frame[80];
  if (frames) snprintf(frame, sizeof frame, "%.2f us a frame over %llu frames", own_us / (double)frames, (unsigned long long)frames);
  else snprintf(frame, sizeof frame, "no frames");
  snprintf(out, size,
           "skin copy hook: %llu calls on %u worker threads, %.1f us in the detour on the workers (%s, %.0f ns a call, largest %.1f us); "
           "%llu calls on the game thread, %.1f us (largest %.1f us); the copy itself %.1f us on the workers",
           (unsigned long long)calls, now->threads, own_us, frame, calls ? own_us * 1000.0 / (double)calls : 0.0, (double)now->most / ticks_us,
           (unsigned long long)game_calls, (double)game_own / ticks_us, (double)now->game_most / ticks_us, (double)copy / ticks_us);
}

/* The game thread's primary draws, entry to entry (QPC ticks): the frame times of the Cost line. */
typedef struct TfpFrameTimes { uint64_t count, sum, most, over; } TfpFrameTimes;
#define TFP_FRAME_SLOW_MS 50.0
/* slow: the ticks of TFP_FRAME_SLOW_MS */
static inline void tfp_frame_times_add(TfpFrameTimes *f, uint64_t ticks, uint64_t slow) {
  f->count++, f->sum += ticks;
  if (ticks > f->most) f->most = ticks;
  if (ticks > slow) f->over++;
}
static inline void tfp_frame_times_line(char *out, size_t size, const TfpFrameTimes *f, double rate) {
  if (!f->count || !(rate > 0)) { snprintf(out, size, "frames: none timed"); return; }
  const double ms = 1000.0 / rate;
  snprintf(out, size, "frames: %llu timed, %.1f ms mean, %.1f ms largest, %llu over %.0f ms", (unsigned long long)f->count,
           (double)f->sum * ms / (double)f->count, (double)f->most * ms, (unsigned long long)f->over, TFP_FRAME_SLOW_MS);
}
static inline void tfp_frame_times_take(TfpFrameTimes *f) { f->count = f->sum = f->most = f->over = 0; }
#endif
