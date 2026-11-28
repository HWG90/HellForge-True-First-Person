/* See start_trace.h. */
#include "start_trace.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char *name, *loss; } steps[TFP_START_STEPS] = {
  [TFP_START_LUA_HOOKS] = {"lua51-hooks", "no engine bridge: head and body hiding, sleeves, hand grips and the engine's aim button stay off "
                                          "(lua_pcall / lua_close are not hooked)"},
  [TFP_START_FIRST_TICK] = {"first-tick", "nothing: the first tick's checks wait 15 seconds after the game's first update"},
  [TFP_START_IMAGE] = {"image", "everything: True First Person stays off for this start (the image checks are not run)"},
  [TFP_START_PINS] = {"pins", "everything: True First Person stays off for this start (the code pins are not compared)"},
  [TFP_START_LUA_CHECK] = {"lua51-check", "no engine bridge: the lua51.dll hooks stay passive, so head and body hiding, sleeves, hand grips "
                                          "and the engine's aim button stay off"},
  [TFP_START_SETTINGS] = {"settings", "everything: True First Person stays off for this start (its settings and binders are not set up)"},
  [TFP_START_ENGINE_HEAD] = {"engine-head", "head and body hiding (its engine functions are not checked, so it stays refused)"},
  [TFP_START_ENGINE_ARMS] = {"engine-arms", "sleeves (the arm pieces' engine functions are not checked)"},
  [TFP_START_ENGINE_GRIP] = {"engine-grip", "hand grips (the grip hand's engine functions are not checked)"},
  [TFP_START_MATHS] = {"maths", "sleeves and hand grips (the engine maths are not checked)"},
  [TFP_START_EDITOR_PANEL] = {"editor-panel", "the placement editor (Page Up): its panel is not registered with NEST"},
  [TFP_START_QUIT_GUARD] = {"quit-guard", "the quit guard: the game may fault while closing, as it does without the mod"},
  [TFP_START_MENU] = {"menu", "the DBF-MCM page: the settings are in the mod's own NEST panel instead (F10)"},
  [TFP_START_SETTINGS_PANEL] = {"settings-panel", "the in-game settings panel: settings.json is still read, but F10 opens nothing"},
};

const char *tfp_start_step_name(TfpStartStep step) { return (unsigned)step < TFP_START_STEPS ? steps[step].name : "?"; }
const char *tfp_start_step_loss(TfpStartStep step) { return (unsigned)step < TFP_START_STEPS ? steps[step].loss : "?"; }
static int step_of(const char *word, size_t length) {
  for (int i = 0; i < TFP_START_STEPS; i++)
    if (strlen(steps[i].name) == length && !memcmp(steps[i].name, word, length)) return i;
  return -1;
}

static void say(TfpStartTrace *t, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void say(TfpStartTrace *t, const char *format, ...) {
  char line[600];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof line, format, args);
  va_end(args);
  if (t->io.say) t->io.say(t->io.user, line);
}
static size_t record_text(const TfpStartTrace *t, char *text, size_t size, const char *end);
/* A line that did not reach the file. The rest of this start is untraced, and the file is marked ended ("end untraced")
 * when it still takes that, so a begin whose done never reached it cannot skip that step at the next start. */
static void io_failed(TfpStartTrace *t, const char *what) {
  char text[TFP_START_TEXT_MAX];
  if (t->io_failed) return;
  t->io_failed = true, t->open = false;
  size_t n = record_text(t, text, sizeof text, "untraced");
  bool marked = t->io.rewrite && t->io.rewrite(t->io.user, text, n);
  say(t, "Start: " TFP_START_FILE " could not be %s; this start is not traced (the skips decided above still hold; %s)", what,
      marked ? "the file is marked untraced, so nothing is skipped for this start" : "the file could not be marked either");
}
static bool append(TfpStartTrace *t, const char *kind, TfpStartStep step, bool flush) {
  char line[64];
  int n = snprintf(line, sizeof line, "%s %s\n", kind, steps[step].name);
  if (!t->io.append || !t->io.append(t->io.user, line, (size_t)n, flush)) { io_failed(t, "written"); return false; }
  return true;
}
/* The header and the record: "tfp-start 1 <build>", then "record <step> <stops>" for each step with stops, then
 * "end <how>" when the start is over (end NULL: it is starting). */
static size_t record_text(const TfpStartTrace *t, char *text, size_t size, const char *end) {
  size_t n = (size_t)snprintf(text, size, "tfp-start 1 %s\n", t->build);
  for (int i = 0; i < TFP_START_STEPS && n < size; i++)
    if (t->stops[i]) n += (size_t)snprintf(text + n, size - n, "record %s %u\n", steps[i].name, t->stops[i]);
  if (end && n < size) n += (size_t)snprintf(text + n, size - n, "end %s\n", end);
  return n < size ? n : size - 1;
}
static bool any_record(const TfpStartTrace *t) {
  for (int i = 0; i < TFP_START_STEPS; i++) if (t->stops[i]) return true;
  return false;
}

/* What the last start left. */
static void parse(TfpStartTrace *t, const char *text, size_t length, bool *same_build) {
  bool ended = false, done_last[TFP_START_STEPS] = {false};
  int last_kind = 0, last_step = -1; /* 1 begin, 2 done or skip */
  size_t at = 0;
  *same_build = false;
  for (int line_no = 0; at < length; line_no++) {
    const char *line = text + at, *end = memchr(line, '\n', length - at);
    size_t n = end ? (size_t)(end - line) : length - at;
    at += n + (end ? 1 : 0);
    if (n && line[n - 1] == '\r') n--;
    const char *space = memchr(line, ' ', n);
    size_t word = space ? (size_t)(space - line) : n;
    const char *rest = space ? space + 1 : line + n;
    size_t rest_n = n - (space ? word + 1 : word);
    if (line_no == 0) {
      /* "tfp-start 1 <build>" */
      const size_t head = strlen("tfp-start 1 ");
      *same_build = n > head && !memcmp(line, "tfp-start 1 ", head) && n - head == strlen(t->build) && !memcmp(line + head, t->build, n - head);
      if (!*same_build) return;
      continue;
    }
    if (word == 3 && !memcmp(line, "end", 3)) { ended = true; continue; }
    if (word == 6 && !memcmp(line, "record", 6)) {
      const char *gap = memchr(rest, ' ', rest_n);
      int step = gap ? step_of(rest, (size_t)(gap - rest)) : -1;
      if (step >= 0) {
        unsigned stops = (unsigned)strtoul(gap + 1, NULL, 10);
        t->stops[step] = stops > 1000 ? 1000 : stops;
      }
      continue;
    }
    int step = step_of(rest, rest_n);
    if (step < 0) continue;
    if (word == 5 && !memcmp(line, "begin", 5)) last_kind = 1, last_step = step;
    else if ((word == 4 && !memcmp(line, "done", 4)) || (word == 4 && !memcmp(line, "skip", 4))) {
      last_kind = 2, last_step = step;
      if (line[0] == 'd') done_last[step] = true;
    }
  }
  for (int i = 0; i < TFP_START_STEPS; i++) if (done_last[i]) t->stops[i] = 0; /* it ran to its end in the last start */
  if (ended) return;
  if (last_kind == 1) t->stopped = last_step, t->stops[last_step]++;
  else t->stopped_after = last_step; /* -1: it stopped before its first marker */
}

void tfp_start_trace_open(TfpStartTrace *t, const TfpStartIo *io, const char *build) {
  char text[TFP_START_TEXT_MAX];
  memset(t, 0, sizeof *t);
  t->io = *io, t->stopped = t->stopped_after = -1;
  snprintf(t->build, sizeof t->build, "%s", build && *build ? build : "unknown");
  for (char *c = t->build; *c; c++) if (*c == ' ' || *c == '\n' || *c == '\r') *c = '_';
  size_t length = io->read ? io->read(io->user, text, sizeof text) : 0;
  bool same_build = false, had_file = length > 0;
  if (had_file) parse(t, text, length, &same_build);
  if (had_file && !same_build) {
    memset(t->stops, 0, sizeof t->stops), t->stopped = t->stopped_after = -1;
    say(t, "Start: " TFP_START_FILE " is from another copy of the mod; its record is not used");
  } else if (had_file && t->stopped >= 0) {
    say(t, "Start: the last start stopped at %s (the game closed inside that step; %u start(s) in a row stopped there with none running it "
        "to its end)", steps[t->stopped].name, t->stops[t->stopped]);
  } else if (had_file && t->stopped_after >= 0) {
    say(t, "Start: the last start stopped after %s, between two steps (outside the mod's start-up steps): nothing is skipped for it",
        steps[t->stopped_after].name);
  }
  /* This start's file: the record, and the markers to come. A folder that takes no file keeps the record in memory. */
  size_t n = record_text(t, text, sizeof text, NULL);
  const char *off = io->no_writes;
  if (!off && (!io->rewrite || !io->rewrite(io->user, text, n))) off = TFP_START_FILE " could not be written";
  if (off) {
    t->memory = true;
    say(t, "Start: the start-up record is off for this session (%s): it is kept in memory only, the steps are said in the log "
        "only and nothing is skipped", off);
    return;
  }
  t->open = true;
  for (int i = 0; i < TFP_START_STEPS; i++) {
    if (!t->stops[i]) continue;
    /* skipped: the step the last start stopped in, and a step held after a second stop */
    t->skip[i] = i == t->stopped || t->stops[i] >= 2;
    if (t->skip[i]) {
      t->notice_due = true;
      say(t, t->stops[i] >= 2 ? "Start: %s is held: it stopped the game's start %u times with no start running it to its end; it is skipped "
                                "at every start until a new copy of the mod (or " TFP_START_FILE " deleted). Lost: %s"
                              : "Start: this start skips %s (stops: %u). Lost for this start: %s",
          steps[i].name, t->stops[i], steps[i].loss);
    } else {
      say(t, "Start: %s stopped one earlier start and was skipped since; this start tries it again (a second stop there holds it)", steps[i].name);
    }
  }
}

bool tfp_start_trace_begin(TfpStartTrace *t, TfpStartStep step) {
  if ((unsigned)step >= TFP_START_STEPS) return true;
  if (t->skip[step]) {
    if (!t->told[step]) {
      t->told[step] = true;
      say(t, "Start: %s skipped this start (the last start stopped there). Lost: %s", steps[step].name, steps[step].loss);
      if (t->open && !t->ended) append(t, "skip", step, false);
    }
    return false;
  }
  if (t->ended || t->begun[step]) return true;
  if (t->memory) { t->begun[step] = true; say(t, "Start: %s", steps[step].name); return true; }
  if (!t->open) return true;
  t->begun[step] = true;
  if (append(t, "begin", step, true)) say(t, "Start: %s", steps[step].name);
  return true;
}
void tfp_start_trace_done(TfpStartTrace *t, TfpStartStep step) {
  if ((unsigned)step >= TFP_START_STEPS || !t->begun[step] || t->done[step]) return;
  t->done[step] = true;
  if (t->open && !t->ended) append(t, "done", step, false);
}
void tfp_start_trace_end(TfpStartTrace *t, bool complete) {
  char text[TFP_START_TEXT_MAX];
  if (t->ended) return;
  t->ended = true;
  for (int i = 0; i < TFP_START_STEPS; i++) if (t->done[i]) t->stops[i] = 0;
  const char *how = complete ? "complete" : "over before it was complete (refused or the session ended)";
  if (t->memory) { say(t, "Start: %s (the start-up record is off for this session: nothing written)", how); return; }
  /* Rewritten, never deleted: a sandboxed session's copy-back carries a file, not a deletion. */
  size_t n = record_text(t, text, sizeof text, complete ? "complete" : "over");
  bool ok = t->io.rewrite && t->io.rewrite(t->io.user, text, n);
  if (!any_record(t)) say(t, "Start: %s; " TFP_START_FILE " %s", how, ok ? "marked ended with an empty record" : "could not be rewritten");
  else {
    for (int i = 0; i < TFP_START_STEPS; i++)
      if (t->stops[i]) say(t, "Start: %s; %s kept in " TFP_START_FILE " (%u stop(s)): %s", how, steps[i].name, t->stops[i],
                           t->stops[i] >= 2 ? "held, skipped at every start" : "tried again at the next start");
    if (!ok) say(t, "Start: " TFP_START_FILE " could not be rewritten");
  }
  t->open = false;
}
bool tfp_start_trace_notice(TfpStartTrace *t, char *text, size_t size) {
  if (!t->notice_due) return false;
  t->notice_due = false;
  int count = 0, first = -1;
  for (int i = 0; i < TFP_START_STEPS; i++) if (t->skip[i]) { if (first < 0) first = i; count++; }
  if (first < 0) return false;
  if (t->stopped >= 0 && t->skip[t->stopped])
    snprintf(text, size, "True First Person: the last start stopped at %s, so this start skips it%s (the mod log says what is off)",
             steps[t->stopped].name, count > 1 ? " and held steps" : "");
  else snprintf(text, size, "True First Person: %s is held after stopping two starts and is skipped (the mod log says what is off)", steps[first].name);
  return true;
}

static TfpStartTrace *bound;
void tfp_start_bind(TfpStartTrace *t) { bound = t; }
bool tfp_start_begin(TfpStartStep step) { return bound ? tfp_start_trace_begin(bound, step) : true; }
void tfp_start_done(TfpStartStep step) { if (bound) tfp_start_trace_done(bound, step); }
