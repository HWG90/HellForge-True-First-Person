/* Round 58: src/sandbox_env.h. */
#include "sandbox_env.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void copy(char *out, size_t size, const char *text) {
  if (!size) return;
  snprintf(out, size, "%s", text ? text : "");
}

void tfp_sandbox_check(TfpSandbox *s, const TfpSandboxIo *io) {
  memset(s, 0, sizeof *s);
  s->checked = true;
  static const TfpSandboxIo none = {0};
  if (!io) io = &none;
  char value[300] = "";
  s->stats_variable = io->env && io->env(io->user, TFP_SANDBOX_STATS_VARIABLE, value, sizeof value) && value[0];
  char why[160] = "";
  uint32_t rid = 0;
  if (io->integrity && io->integrity(io->user, &rid, why, sizeof why)) s->integrity_known = true, s->rid = rid;
  else copy(s->integrity_why, sizeof s->integrity_why, why[0] ? why : "the token could not be asked");
  s->low_integrity = s->integrity_known && s->rid < TFP_SANDBOX_MEDIUM_RID;
  why[0] = 0;
  uint32_t limit = 0;
  s->job = io->job ? io->job(io->user, &limit, why, sizeof why) : TFP_SANDBOX_UNKNOWN;
  if (s->job == TFP_SANDBOX_YES) s->job_limit = limit;
  if (s->job == TFP_SANDBOX_UNKNOWN) copy(s->job_why, sizeof s->job_why, why[0] ? why : "the job could not be asked");
  s->wine = io->wine && io->wine(io->user);
  s->sandboxed = s->stats_variable || s->low_integrity;
  if (!s->sandboxed) return;
  s->probed = true;
  char folder[300] = "", probe_why[300] = "";
  s->user_folder_ok = io->probe && io->probe(io->user, folder, sizeof folder, probe_why, sizeof probe_why);
  copy(s->folder, sizeof s->folder, folder);
  if (!s->user_folder_ok) copy(s->probe_why, sizeof s->probe_why, probe_why[0] ? probe_why : "the folder could not be tried");
  s->saves_off = !s->user_folder_ok;
}

bool tfp_sandbox_saves(const TfpSandbox *s) { return !s || !s->saves_off; }

typedef struct Line { char *out; size_t size, at; } Line;
static void add(Line *l, const char *format, ...) {
  if (l->at >= l->size) return;
  va_list args;
  va_start(args, format);
  int n = vsnprintf(l->out + l->at, l->size - l->at, format, args);
  va_end(args);
  if (n < 0) return;
  l->at += (size_t)n;
  if (l->at >= l->size) l->at = l->size - 1; /* cut: vsnprintf kept the end NUL */
}

bool tfp_sandbox_line(const TfpSandbox *s, char *out, size_t size) {
  if (!out || !size) return false;
  out[0] = 0;
  if (!s || !s->checked || !s->sandboxed) return false;
  Line l = {out, size, 0};
  add(&l, "Sandbox: on (");
  if (s->wine) add(&l, "Linux: HellForge's own domain, the mods read-only; ");
  else add(&l, "Windows: ");
  if (s->low_integrity) add(&l, "low integrity 0x%x", (unsigned)s->rid);
  else if (s->integrity_known) add(&l, "integrity 0x%x%s", (unsigned)s->rid, s->wine ? ", Wine's token, no boundary" : "");
  else add(&l, "integrity unread: %s", s->integrity_why);
  if (s->job == TFP_SANDBOX_YES) add(&l, "; a job of at most %u process%s", (unsigned)s->job_limit, s->job_limit == 1 ? ", no child process" : "es");
  else if (s->job == TFP_SANDBOX_UNKNOWN) add(&l, "; job unread: %s", s->job_why);
  if (s->stats_variable) add(&l, "; " TFP_SANDBOX_STATS_VARIABLE " set");
  add(&l, "). ");
  if (s->user_folder_ok)
    add(&l, "Settings are saved in %s, the session's copy, which HellForge puts back when the game is gone. ", s->folder[0] ? s->folder : "the user folder");
  else
    add(&l, "Not available: saving the settings (%s%s%s): what the menus change lasts until the game closes, and no settings file is "
            "written this session. ", s->folder[0] ? s->folder : "", s->folder[0] ? ": " : "", s->probe_why);
  add(&l, "Nothing is written beside the DLL; its test files are read at the start, so make them before the session.");
  return true;
}
