/* Round 57: the start-up breadcrumbs (src/start_trace.c) over an in-memory file. The order of the markers, the flush of
 * every begin, the file marked ended (rewritten, never deleted) at the end, the skip that a stale file selects (for each
 * step, exactly that step), the retry after one stop, the hold after two, another copy's record ignored, a failing disk,
 * HellForge's sandbox copy-back (files only, no deletions) and a folder that takes no file (nothing skipped). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "start_trace.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("start trace: FAILED %s (line %d)\n", #c, __LINE__); } } while (0)

typedef struct Disk {
  bool exists;
  char text[8192];
  size_t length;
  int flushes_at[64];  /* the file length after each flushed append */
  int flushes;
  bool fail_append;
  int append_budget;   /* > 0: appends that succeed before every later one fails */
  bool fail_rewrite;
  const char *no_writes;
  int writes;          /* rewrites and appends that reached the file */
  char log[60][600];
  int log_count;
} Disk;
static size_t d_read(void *u, char *text, size_t size) {
  Disk *d = u;
  if (!d->exists) return 0;
  size_t n = d->length < size ? d->length : size;
  memcpy(text, d->text, n);
  return n;
}
static bool d_rewrite(void *u, const char *text, size_t length) {
  Disk *d = u;
  if (d->fail_rewrite) return false;
  memcpy(d->text, text, length), d->length = length, d->exists = true, d->writes++;
  return true;
}
static bool d_append(void *u, const char *line, size_t length, bool flush) {
  Disk *d = u;
  if (d->fail_append) return false;
  if (d->append_budget > 0 && --d->append_budget == 0) d->fail_append = true;
  memcpy(d->text + d->length, line, length), d->length += length, d->exists = true, d->writes++;
  if (flush && d->flushes < 64) d->flushes_at[d->flushes++] = (int)d->length;
  return true;
}
static void d_say(void *u, const char *line) { Disk *d = u; if (d->log_count < 60) snprintf(d->log[d->log_count++], 600, "%s", line); }
static bool logged(const Disk *d, const char *part) {
  for (int i = 0; i < d->log_count; i++) if (strstr(d->log[i], part)) return true;
  return false;
}
static TfpStartIo io_of(Disk *d) { TfpStartIo io = {d, d_read, d_rewrite, d_append, d_say, d->no_writes}; return io; }
static void fresh_log(Disk *d) { d->log_count = 0, d->flushes = 0; }
static const char *text(Disk *d) { d->text[d->length] = 0; return d->text; }
/* The file a complete start with nothing left in the record leaves (it is rewritten, never deleted). */
static bool clean(Disk *d, const char *build) {
  char want[96];
  snprintf(want, sizeof want, "tfp-start 1 %s\nend complete\n", build);
  return d->exists && !strcmp(text(d), want);
}

/* A start that runs every step in order, each to its end, unless it is skipped; `crash_in` >= 0 stops inside that step. */
static void run(Disk *d, const char *build, int crash_in, bool *skipped) {
  TfpStartTrace t;
  TfpStartIo io = io_of(d);
  tfp_start_trace_open(&t, &io, build);
  for (int s = 0; s < TFP_START_STEPS; s++) {
    bool go = tfp_start_trace_begin(&t, (TfpStartStep)s);
    if (skipped) skipped[s] = !go;
    if (!go) continue;
    if (s == crash_in) return; /* the process is gone: nothing more is written */
    tfp_start_trace_done(&t, (TfpStartStep)s);
  }
  tfp_start_trace_end(&t, true);
}

int main(void) {
  Disk d;
  bool skipped[TFP_START_STEPS];

  /* 1. Written in step order, each begin flushed before its step runs, cleared at the end. */
  memset(&d, 0, sizeof d);
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    CHECK(d.exists && !strcmp(text(&d), "tfp-start 1 dll-1\n"));
    for (int s = 0; s < TFP_START_STEPS; s++) {
      CHECK(tfp_start_trace_begin(&t, (TfpStartStep)s));
      char want[64];
      snprintf(want, sizeof want, "begin %s\n", tfp_start_step_name((TfpStartStep)s));
      /* the begin is the file's last line and that length was flushed */
      CHECK(d.length >= strlen(want) && !strcmp(text(&d) + d.length - strlen(want), want));
      CHECK(d.flushes == s + 1 && d.flushes_at[s] == (int)d.length);
      CHECK(tfp_start_trace_begin(&t, (TfpStartStep)s) && d.flushes == s + 1); /* a second begin writes nothing */
      tfp_start_trace_done(&t, (TfpStartStep)s);
    }
    /* the lines, in the order the steps ran */
    const char *at = text(&d) + strlen("tfp-start 1 dll-1\n");
    for (int s = 0; s < TFP_START_STEPS; s++) {
      char pair[96];
      snprintf(pair, sizeof pair, "begin %s\ndone %s\n", tfp_start_step_name((TfpStartStep)s), tfp_start_step_name((TfpStartStep)s));
      CHECK(!strncmp(at, pair, strlen(pair)));
      at += strlen(pair);
    }
    CHECK(*at == 0);
    CHECK(logged(&d, "Start: lua51-hooks") && logged(&d, "Start: quit-guard"));
    tfp_start_trace_end(&t, true);
    CHECK(clean(&d, "dll-1") && logged(&d, "Start: complete; start-progress.txt marked ended with an empty record"));
  }

  /* 2. A stale file selects the safe start for exactly the step it stopped in, for every step. */
  for (int stop = 0; stop < TFP_START_STEPS; stop++) {
    memset(&d, 0, sizeof d);
    run(&d, "dll-1", stop, NULL);
    CHECK(d.exists);
    fresh_log(&d);
    memset(skipped, 0, sizeof skipped);
    run(&d, "dll-1", -1, skipped);
    for (int s = 0; s < TFP_START_STEPS; s++) CHECK(skipped[s] == (s == stop));
    char want[160];
    snprintf(want, sizeof want, "Start: the last start stopped at %s", tfp_start_step_name((TfpStartStep)stop));
    CHECK(logged(&d, want));
    snprintf(want, sizeof want, "Start: %s skipped this start", tfp_start_step_name((TfpStartStep)stop));
    CHECK(logged(&d, want));
    /* the skipping start reached the end: the step is kept for one more try, nothing else */
    char record[96];
    snprintf(record, sizeof record, "record %s 1\nend complete\n", tfp_start_step_name((TfpStartStep)stop));
    CHECK(d.exists && strstr(text(&d), record) != NULL);
    /* 3. the next start tries it again; run to its end, the record is empty */
    memset(skipped, 0, sizeof skipped);
    run(&d, "dll-1", -1, skipped);
    for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
    CHECK(clean(&d, "dll-1"));
  }

  /* 4. Two stops at one step with no full run of it between: held, at every start, through the end of a start. */
  memset(&d, 0, sizeof d);
  run(&d, "dll-1", TFP_START_QUIT_GUARD, NULL);          /* stop 1 */
  run(&d, "dll-1", -1, skipped);                         /* skipped, the end reached */
  CHECK(skipped[TFP_START_QUIT_GUARD]);
  run(&d, "dll-1", TFP_START_QUIT_GUARD, skipped);       /* tried again: stop 2 */
  CHECK(!skipped[TFP_START_QUIT_GUARD]);
  for (int i = 0; i < 3; i++) {
    fresh_log(&d);
    run(&d, "dll-1", -1, skipped);
    CHECK(skipped[TFP_START_QUIT_GUARD] && d.exists && strstr(text(&d), "record quit-guard 2\n"));
    CHECK(logged(&d, "Start: quit-guard is held"));
    for (int s = 0; s < TFP_START_STEPS; s++) if (s != TFP_START_QUIT_GUARD) CHECK(!skipped[s]);
  }
  /* a new copy of the mod starts over */
  fresh_log(&d);
  run(&d, "dll-2", -1, skipped);
  CHECK(!skipped[TFP_START_QUIT_GUARD] && clean(&d, "dll-2") && logged(&d, "from another copy of the mod"));

  /* 5. A stop between two steps (the last line a done) skips nothing. */
  memset(&d, 0, sizeof d);
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    tfp_start_trace_begin(&t, TFP_START_LUA_HOOKS), tfp_start_trace_done(&t, TFP_START_LUA_HOOKS);
    tfp_start_trace_begin(&t, TFP_START_FIRST_TICK), tfp_start_trace_done(&t, TFP_START_FIRST_TICK);
  }
  fresh_log(&d);
  run(&d, "dll-1", -1, skipped);
  for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
  CHECK(logged(&d, "stopped after first-tick, between two steps") && clean(&d, "dll-1"));

  /* 6. A start that was refused or whose session ended is no stop. */
  memset(&d, 0, sizeof d);
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    tfp_start_trace_begin(&t, TFP_START_PINS);
    tfp_start_trace_end(&t, false);
    CHECK(d.exists && !strcmp(text(&d), "tfp-start 1 dll-1\nend over\n") && logged(&d, "over before it was complete"));
  }
  run(&d, "dll-1", -1, skipped);
  for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);

  /* 7. A disk that takes no line: the start goes on untraced, said once. */
  memset(&d, 0, sizeof d);
  d.fail_append = true;
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    CHECK(tfp_start_trace_begin(&t, TFP_START_LUA_HOOKS) && tfp_start_trace_begin(&t, TFP_START_FIRST_TICK));
    CHECK(logged(&d, "could not be written") && d.log_count == 1);
  }

  /* 8. With no trace bound, every step runs and nothing is written; bound, the module calls reach it. */
  CHECK(tfp_start_begin(TFP_START_MENU));
  memset(&d, 0, sizeof d);
  run(&d, "dll-1", TFP_START_MENU, NULL);
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    tfp_start_bind(&t);
    CHECK(!tfp_start_begin(TFP_START_MENU) && tfp_start_begin(TFP_START_EDITOR_PANEL));
    tfp_start_done(TFP_START_EDITOR_PANEL);
    CHECK(strstr(text(&d), "skip menu\nbegin editor-panel\ndone editor-panel\n") != NULL);
    char notice[200];
    CHECK(tfp_start_trace_notice(&t, notice, sizeof notice) && strstr(notice, "stopped at menu") && !tfp_start_trace_notice(&t, notice, sizeof notice));
    tfp_start_bind(NULL);
  }

  /* 9. HellForge's sandbox: each session on a copy of userdata, files copied back, deletions dropped. A stop, the safe
   * start, the try that runs the step: then nothing is skipped and nothing said, start after start, and one more stop
   * there is one stop again (the check of 2026-11-28: the removal never came back, so the record stayed for good). */
  for (int stop = 0; stop < TFP_START_STEPS; stop++) {
    Disk userdata, box;
    memset(&userdata, 0, sizeof userdata);
    int session = 0;
#define SESSION(crash) do { memset(&box, 0, sizeof box); box.exists = userdata.exists, box.length = userdata.length; \
    memcpy(box.text, userdata.text, userdata.length); run(&box, "dll-1", (crash), skipped); session++; \
    if (box.exists) userdata.exists = true, userdata.length = box.length, memcpy(userdata.text, box.text, box.length); } while (0)
    SESSION(stop);
    SESSION(-1);
    CHECK(skipped[stop]);
    SESSION(-1);
    for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
    for (int i = 0; i < 3; i++) {
      SESSION(-1);
      for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
      CHECK(!logged(&box, "stopped one earlier start") && !logged(&box, "the last start stopped") && clean(&userdata, "dll-1"));
    }
    SESSION(stop);
    SESSION(-1);
    CHECK(skipped[stop] && !logged(&box, "is held") && logged(&box, "(stops: 1)"));
    CHECK(session == 8);
#undef SESSION
  }

  /* 10. The sandbox refused the folder (round 58's probe): kept in memory, said once, nothing skipped or written, even
   * with a stale record that names a held step and a step the last start stopped in. */
  memset(&d, 0, sizeof d);
  static const char stale[] = "tfp-start 1 dll-1\nrecord quit-guard 2\nbegin menu\n";
  memcpy(d.text, stale, sizeof stale - 1), d.length = sizeof stale - 1, d.exists = true;
  d.no_writes = "the sandbox refuses the settings' folder";
  for (int i = 0; i < 2; i++) {
    fresh_log(&d);
    run(&d, "dll-1", -1, skipped);
    for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
    CHECK(d.writes == 0 && !strcmp(text(&d), stale));
    int off = 0;
    for (int l = 0; l < d.log_count; l++) if (strstr(d.log[l], "the start-up record is off for this session (the sandbox refuses")) off++;
    CHECK(off == 1 && logged(&d, "Start: quit-guard") && !logged(&d, "is held") && !logged(&d, "skips"));
  }
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    char notice[200];
    CHECK(!tfp_start_trace_notice(&t, notice, sizeof notice));
  }

  /* 11. The first write fails (a folder that takes no file with no probe to say so): the same, nothing skipped. */
  memset(&d, 0, sizeof d);
  memcpy(d.text, stale, sizeof stale - 1), d.length = sizeof stale - 1, d.exists = true;
  d.fail_rewrite = true, d.fail_append = true;
  run(&d, "dll-1", -1, skipped);
  for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
  CHECK(logged(&d, "the start-up record is off for this session (start-progress.txt could not be written)") && !strcmp(text(&d), stale));

  /* 12. A write that fails later (a done that never reached the file after its begin did): the file is marked untraced,
   * so the next start skips nothing for it. */
  memset(&d, 0, sizeof d);
  d.append_budget = 3; /* begin and done of lua51-hooks, begin of first-tick; its done fails */
  run(&d, "dll-1", -1, skipped);
  CHECK(logged(&d, "could not be written") && logged(&d, "marked untraced"));
  d.fail_append = false, d.append_budget = 0;
  fresh_log(&d);
  run(&d, "dll-1", -1, skipped);
  for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);
  CHECK(clean(&d, "dll-1"));
  /* the same, but the process is gone right after the failed done: the untraced mark still says nothing stopped there */
  memset(&d, 0, sizeof d);
  d.append_budget = 3;
  {
    TfpStartTrace t;
    TfpStartIo io = io_of(&d);
    tfp_start_trace_open(&t, &io, "dll-1");
    tfp_start_trace_begin(&t, TFP_START_LUA_HOOKS), tfp_start_trace_done(&t, TFP_START_LUA_HOOKS);
    tfp_start_trace_begin(&t, TFP_START_FIRST_TICK), tfp_start_trace_done(&t, TFP_START_FIRST_TICK);
  }
  CHECK(strstr(text(&d), "end untraced\n") != NULL);
  d.fail_append = false, d.append_budget = 0;
  run(&d, "dll-1", -1, skipped);
  for (int s = 0; s < TFP_START_STEPS; s++) CHECK(!skipped[s]);

  if (failures) { printf("start trace: %d of %d checks FAILED\n", failures, checks); return 1; }
  printf("start trace: %d checks passed (order, flushes, ended not deleted, a skip for each of %d steps, retry, hold, refusal, disk failure, sandbox copy-back, no-write folder)\n", checks, TFP_START_STEPS);
  return 0;
}
