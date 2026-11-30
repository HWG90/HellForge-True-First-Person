/* Round 81's check: what the skin matrix copy's hook (exe+0x4f20b0) costs the threads it runs on (src/hook_cost.h): one slot
 * per thread, written only by its thread, summed by the tick once a second; the frame times beside it.
 *
 *   hook_cost_test */
#include "hook_cost.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static bool claim(volatile uint32_t *tid, uint32_t want) { /* a compare-and-swap of 0 to want, single-threaded here */
  if (*tid) return *tid == want;
  *tid = want;
  return true;
}

static void test_slots(void) {
  static TfpHookCostSlot slots[TFP_HOOK_COST_SLOTS];
  memset(slots, 0, sizeof slots);
  CHECK(sizeof(TfpHookCostSlot) == 64); /* a cache line each: the workers never share one */
  CHECK(tfp_hook_cost_home(1234) < TFP_HOOK_COST_SLOTS);
  TfpHookCostSlot *a = tfp_hook_cost_slot(slots, 100, claim), *b = tfp_hook_cost_slot(slots, 200, claim);
  CHECK(a && b && a != b && a->tid == 100 && b->tid == 200);
  CHECK(tfp_hook_cost_slot(slots, 100, claim) == a); /* the same thread finds its own slot again */
  /* threads whose home is the same slot take the next free ones */
  const unsigned home = tfp_hook_cost_home(300);
  uint32_t same[TFP_HOOK_COST_PROBE + 1], n = 0;
  for (uint32_t t = 301; n < TFP_HOOK_COST_PROBE + 1 && t < 10000000; t++)
    if (tfp_hook_cost_home(t) == home && t != 300) same[n++] = t;
  CHECK(n == TFP_HOOK_COST_PROBE + 1);
  TfpHookCostSlot *first = tfp_hook_cost_slot(slots, same[0], claim);
  CHECK(first && first->tid == same[0]);
  for (unsigned i = 1; i < TFP_HOOK_COST_PROBE; i++) CHECK(tfp_hook_cost_slot(slots, same[i], claim) != NULL);
  CHECK(tfp_hook_cost_slot(slots, same[TFP_HOOK_COST_PROBE], claim) == NULL); /* all its probes taken: counted apart (shared) */
}

static void test_sum_and_line(void) {
  static TfpHookCostSlot slots[TFP_HOOK_COST_SLOTS];
  memset(slots, 0, sizeof slots);
  TfpHookCostSlot *w1 = tfp_hook_cost_slot(slots, 11, claim), *w2 = tfp_hook_cost_slot(slots, 12, claim), *g = tfp_hook_cost_slot(slots, 7, claim);
  for (int i = 0; i < 1000; i++) tfp_hook_cost_add(w1, 3000, 100), tfp_hook_cost_add(w2, 3000, 300);
  for (int i = 0; i < 150; i++) tfp_hook_cost_add(g, 3000, 1000);
  tfp_hook_cost_add(w2, 3000, 9000); /* one slow call on a worker */
  CHECK(w2->most == 9000 && w1->most == 100);
  TfpHookCostTotals before, now;
  memset(&before, 0, sizeof before);
  tfp_hook_cost_sum(slots, 7, 0, 0, &now);
  CHECK(now.calls == 2001 && now.own == 100000 + 300000 + 9000 && now.copy == 2001ull * 3000 && now.threads == 2);
  CHECK(now.game_calls == 150 && now.game_own == 150000 && now.most == 9000 && now.game_most == 1000);
  CHECK(w2->most == 0 && g->most == 0); /* the largest is taken by the sum */
  char line[512];
  /* 3000 ticks a microsecond (a 3 GHz counter), one second of 30 frames */
  tfp_hook_cost_line(line, sizeof line, true, &now, &before, 3000.0, 30);
  CHECK(strstr(line, "2001 calls on 2 worker threads"));
  CHECK(strstr(line, "136.3 us in the detour on the workers")); /* 409000 ticks */
  CHECK(strstr(line, "4.54 us a frame over 30 frames"));
  CHECK(strstr(line, "68 ns a call"));
  CHECK(strstr(line, "largest 3.0 us"));
  CHECK(strstr(line, "150 calls on the game thread, 50.0 us"));
  CHECK(strstr(line, "the copy itself 2001.0 us"));
  /* the next second: differences only */
  before = now;
  for (int i = 0; i < 10; i++) tfp_hook_cost_add(w1, 300, 30);
  tfp_hook_cost_sum(slots, 7, 0, 0, &now);
  tfp_hook_cost_line(line, sizeof line, true, &now, &before, 3000.0, 0);
  CHECK(strstr(line, "10 calls on 2 worker threads") && strstr(line, "0.1 us in the detour") && strstr(line, "no frames"));
  /* the shared overflow counts as one more worker */
  tfp_hook_cost_sum(slots, 7, 5, 500, &now);
  CHECK(now.calls == 2001 + 10 + 5 && now.own == 409000 + 300 + 500);
  tfp_hook_cost_line(line, sizeof line, false, &now, &before, 3000.0, 30);
  CHECK(!strcmp(line, "skin copy hook: not in"));
  tfp_hook_cost_line(line, sizeof line, true, &now, &before, 0, 30); /* no rate yet (the first second) */
  CHECK(strstr(line, "not timed yet"));
}

static void test_frames(void) {
  TfpFrameTimes f;
  memset(&f, 0, sizeof f);
  char line[200];
  tfp_frame_times_line(line, sizeof line, &f, 1e7);
  CHECK(!strcmp(line, "frames: none timed"));
  /* QPC at 10 MHz: 33.3 ms = 333333 ticks */
  for (int i = 0; i < 29; i++) tfp_frame_times_add(&f, 333333, 500000);
  tfp_frame_times_add(&f, 600000, 500000); /* one 60 ms frame */
  CHECK(f.count == 30 && f.most == 600000 && f.over == 1);
  tfp_frame_times_line(line, sizeof line, &f, 1e7);
  CHECK(strstr(line, "frames: 30 timed, 34.2 ms mean, 60.0 ms largest, 1 over 50 ms") != NULL);
  tfp_frame_times_take(&f);
  CHECK(!f.count && !f.sum && !f.most && !f.over);
}

int main(void) {
  test_slots();
  test_sum_and_line();
  test_frames();
  printf("hook cost: %u checks passed\n", checks);
  return 0;
}
