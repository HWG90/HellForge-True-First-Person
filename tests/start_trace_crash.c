/* Round 57, for tests/test_harness_round57.py: a start that really faults. The real breadcrumbs (src/start_trace.c) over a
 * real file (POSIX: O_APPEND writes, fsync for a flushed line, rename for a rewrite), in the step order of the mod's start
 * (src/mod_view.c). With a step's name as the second argument the process writes to address 0 at the moment that step
 * would run, after its begin answered "run": the harness then reads what is on disk. Every line of the mod log goes to
 * stdout, and the steps this start skipped are printed as "skipped <step>".
 * With TFP_START_NO_WRITES set, the trace is opened as the mod opens it when round 58's sandbox probe refused the folder.
 *   start_trace_crash <folder> [<step>|-]  */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "start_trace.h"

static char path[4096], temp[4200];
static size_t f_read(void *u, char *text, size_t size) {
  (void)u;
  int fd = open(path, O_RDONLY);
  if (fd < 0) return 0;
  ssize_t n = read(fd, text, size);
  close(fd);
  return n > 0 ? (size_t)n : 0;
}
static bool f_rewrite(void *u, const char *text, size_t length) {
  (void)u;
  int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return false;
  bool ok = write(fd, text, length) == (ssize_t)length && fsync(fd) == 0;
  close(fd);
  return ok && rename(temp, path) == 0;
}
static bool f_append(void *u, const char *line, size_t length, bool flush) {
  (void)u;
  int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0) return false;
  bool ok = write(fd, line, length) == (ssize_t)length && (!flush || fsync(fd) == 0);
  close(fd);
  return ok;
}
static void f_say(void *u, const char *line) { (void)u; printf("log: %s\n", line); fflush(stdout); }

/* The order the mod's start takes them on build 25480438 (the session log of 2026-11-28): init, then the first tick. */
static const TfpStartStep order[] = {TFP_START_LUA_HOOKS, TFP_START_FIRST_TICK, TFP_START_IMAGE, TFP_START_PINS, TFP_START_LUA_CHECK,
                                     TFP_START_SETTINGS, TFP_START_ENGINE_HEAD, TFP_START_ENGINE_ARMS, TFP_START_ENGINE_GRIP, TFP_START_MATHS,
                                     TFP_START_EDITOR_PANEL, TFP_START_QUIT_GUARD, TFP_START_MENU, TFP_START_SETTINGS_PANEL};

int main(int argc, char **argv) {
  if (argc < 2) return 2;
  snprintf(path, sizeof path, "%s/" TFP_START_FILE, argv[1]);
  snprintf(temp, sizeof temp, "%s.new", path);
  const char *crash = argc > 2 ? argv[2] : "-";
  TfpStartIo io = {NULL, f_read, f_rewrite, f_append, f_say, getenv("TFP_START_NO_WRITES")};
  TfpStartTrace t;
  tfp_start_trace_open(&t, &io, "crash-test");
  for (size_t i = 0; i < sizeof order / sizeof *order; i++) {
    if (!tfp_start_trace_begin(&t, order[i])) { printf("skipped %s\n", tfp_start_step_name(order[i])); continue; }
    if (!strcmp(crash, tfp_start_step_name(order[i]))) {
      fflush(stdout);
      *(volatile int *)(uintptr_t)0 = 1; /* an access violation inside the step */
    }
    tfp_start_trace_done(&t, order[i]);
  }
  tfp_start_trace_end(&t, true);
  printf("ended\n");
  return 0;
}
