/* Round 58 (src/sandbox_env.h): what the sandbox takes, with each platform answer injected. Every failure an answer can
 * have is given once: an unset or empty variable, an unreadable token, an unreadable job, a refused probe, a missing
 * io member, a NULL io, a line buffer too small. Also checked: src/mod_view.c gives the settings store no writer while
 * saves are off, and the settings' folder named here is mod_view.c's. */
#include "sandbox_env.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

typedef struct Fake {
  const char *stats;          /* HELLFORGE_SANDBOX_STATS, NULL: unset */
  bool integrity_ok; uint32_t rid; const char *integrity_why;
  TfpSandboxAnswer job; uint32_t limit; const char *job_why;
  bool probe_ok; const char *folder, *probe_why;
  bool wine;
  int probes, envs;
} Fake;
static bool f_env(void *u, const char *name, char *out, size_t size) {
  Fake *f = u;
  f->envs++;
  if (strcmp(name, TFP_SANDBOX_STATS_VARIABLE) || !f->stats) return false;
  snprintf(out, size, "%s", f->stats);
  return true;
}
static bool f_integrity(void *u, uint32_t *rid, char *why, size_t size) {
  Fake *f = u;
  if (!f->integrity_ok) { snprintf(why, size, "%s", f->integrity_why ? f->integrity_why : ""); return false; }
  *rid = f->rid;
  return true;
}
static TfpSandboxAnswer f_job(void *u, uint32_t *limit, char *why, size_t size) {
  Fake *f = u;
  if (f->job == TFP_SANDBOX_YES) *limit = f->limit;
  if (f->job == TFP_SANDBOX_UNKNOWN) snprintf(why, size, "%s", f->job_why ? f->job_why : "");
  return f->job;
}
static bool f_probe(void *u, char *folder, size_t folder_size, char *why, size_t why_size) {
  Fake *f = u;
  f->probes++;
  snprintf(folder, folder_size, "%s", f->folder ? f->folder : "");
  if (!f->probe_ok) snprintf(why, why_size, "%s", f->probe_why ? f->probe_why : "");
  return f->probe_ok;
}
static bool f_wine(void *u) { return ((Fake *)u)->wine; }
static TfpSandboxIo io_of(Fake *f) { return (TfpSandboxIo){f, f_env, f_integrity, f_job, f_probe, f_wine}; }

static char *read_text(const char *path) {
  FILE *file = fopen(path, "rb");
  if (!file) return NULL;
  fseek(file, 0, SEEK_END);
  long n = ftell(file);
  fseek(file, 0, SEEK_SET);
  char *text = malloc((size_t)n + 1);
  if (text && fread(text, 1, (size_t)n, file) != (size_t)n) { free(text); text = NULL; }
  if (text) text[n] = 0;
  fclose(file);
  return text;
}

int main(void) {
  TfpSandbox s;
  char line[680];
  const char *folder = "C:\\HellForge\\logs\\sessions\\r\\game\\environment\\Local\\Goose\\HellForge\\TrueFirstPerson";

  /* 1. Unsandboxed Windows: medium integrity, no job, no variable. Nothing probed, nothing said, saves as before. */
  {
    Fake f = {.integrity_ok = true, .rid = 0x2000, .job = TFP_SANDBOX_NO, .probe_ok = true, .folder = folder};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.checked && !s.sandboxed && !s.low_integrity && s.integrity_known && s.rid == 0x2000);
    CHECK(f.probes == 0 && !s.probed);
    CHECK(tfp_sandbox_saves(&s));
    CHECK(!tfp_sandbox_line(&s, line, sizeof line) && line[0] == 0);
  }
  /* Unsandboxed at high integrity (an administrator), and under Wine with no variable: still nothing. */
  {
    Fake f = {.integrity_ok = true, .rid = 0x3000, .job = TFP_SANDBOX_NO, .wine = true};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(!s.sandboxed && f.probes == 0 && tfp_sandbox_saves(&s) && !tfp_sandbox_line(&s, line, sizeof line));
  }
  /* 2. Windows sandbox: low integrity, a job of one process, the variable set, the user folder takes a file. */
  {
    Fake f = {.stats = "C:\\x\\sandbox-stats", .integrity_ok = true, .rid = 0x1000, .job = TFP_SANDBOX_YES, .limit = 1, .probe_ok = true, .folder = folder};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.sandboxed && s.low_integrity && s.stats_variable && s.job == TFP_SANDBOX_YES && s.job_limit == 1);
    CHECK(f.probes == 1 && s.probed && s.user_folder_ok && !s.saves_off && tfp_sandbox_saves(&s));
    CHECK(tfp_sandbox_line(&s, line, sizeof line));
    CHECK(!strncmp(line, "Sandbox: on (Windows: low integrity 0x1000", 42));
    CHECK(strstr(line, "a job of at most 1 process, no child process") != NULL);
    CHECK(strstr(line, TFP_SANDBOX_STATS_VARIABLE " set") != NULL);
    CHECK(strstr(line, "Settings are saved in C:\\HellForge") != NULL && strstr(line, "TrueFirstPerson, the session's copy") != NULL);
    CHECK(strstr(line, "Not available") == NULL);
    CHECK(strstr(line, "Nothing is written beside the DLL") != NULL);
    CHECK(strlen(line) < sizeof line - 1); /* not cut: the whole line fits the mod's log line (700) */
  }
  /* 3. Windows sandbox, the probe refused: saves off, one line naming why and what is lost. */
  {
    Fake f = {.stats = "s", .integrity_ok = true, .rid = 0x1000, .job = TFP_SANDBOX_YES, .limit = 1, .probe_ok = false, .folder = folder,
              .probe_why = "no file can be made there (Windows error 5)"};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.sandboxed && s.probed && !s.user_folder_ok && s.saves_off && !tfp_sandbox_saves(&s));
    CHECK(tfp_sandbox_line(&s, line, sizeof line));
    CHECK(strstr(line, "Not available: saving the settings (C:\\HellForge") != NULL);
    CHECK(strstr(line, ": no file can be made there (Windows error 5))") != NULL);
    CHECK(strstr(line, "lasts until the game closes") != NULL && strstr(line, "Settings are saved in") == NULL);
  }
  /* 4. The token alone (the variable unset: a HellForge that does not set it): low integrity is the sandbox. */
  {
    Fake f = {.integrity_ok = true, .rid = 0x1000, .job = TFP_SANDBOX_NO, .probe_ok = true, .folder = folder};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.sandboxed && !s.stats_variable && f.probes == 1);
    CHECK(tfp_sandbox_line(&s, line, sizeof line) && strstr(line, TFP_SANDBOX_STATS_VARIABLE) == NULL && strstr(line, "job") == NULL);
  }
  /* Untrusted integrity (below low) counts as low too. */
  {
    Fake f = {.integrity_ok = true, .rid = 0, .job = TFP_SANDBOX_NO, .probe_ok = true};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.sandboxed && s.low_integrity);
    CHECK(tfp_sandbox_line(&s, line, sizeof line) && strstr(line, "the user folder") != NULL); /* no folder name given */
  }
  /* 5. Linux sandbox: the variable set, Wine's token at high integrity (no boundary), no job. */
  {
    Fake f = {.stats = "Z:\\run\\game\\sandbox-stats", .integrity_ok = true, .rid = 0x3000, .job = TFP_SANDBOX_NO, .probe_ok = true, .folder = folder, .wine = true};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.sandboxed && !s.low_integrity && s.wine && f.probes == 1 && tfp_sandbox_saves(&s));
    CHECK(tfp_sandbox_line(&s, line, sizeof line));
    CHECK(!strncmp(line, "Sandbox: on (Linux: HellForge's own domain, the mods read-only; integrity 0x3000, Wine's token, no boundary", 107));
  }
  /* 6. Sandboxed by the variable, the token and the job unreadable: said, and the start goes on. */
  {
    Fake f = {.stats = "s", .integrity_ok = false, .integrity_why = "OpenProcessToken: Windows error 5", .job = TFP_SANDBOX_UNKNOWN,
              .job_why = "IsProcessInJob: Windows error 5", .probe_ok = true, .folder = folder};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(s.sandboxed && !s.integrity_known && s.job == TFP_SANDBOX_UNKNOWN);
    CHECK(tfp_sandbox_line(&s, line, sizeof line));
    CHECK(strstr(line, "integrity unread: OpenProcessToken: Windows error 5") != NULL);
    CHECK(strstr(line, "job unread: IsProcessInJob: Windows error 5") != NULL);
  }
  /* Failures that give no reason get one. */
  {
    Fake f = {.stats = "s", .integrity_ok = false, .job = TFP_SANDBOX_UNKNOWN, .probe_ok = false};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(!strcmp(s.integrity_why, "the token could not be asked") && !strcmp(s.job_why, "the job could not be asked"));
    CHECK(!strcmp(s.probe_why, "the folder could not be tried") && s.saves_off);
    CHECK(tfp_sandbox_line(&s, line, sizeof line) && strstr(line, "saving the settings (the folder could not be tried)") != NULL);
  }
  /* 11. An empty variable is unset. */
  {
    Fake f = {.stats = "", .integrity_ok = true, .rid = 0x2000, .job = TFP_SANDBOX_NO};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(!s.sandboxed && !s.stats_variable && f.probes == 0);
  }
  /* 12. A job of several processes (a debugger's, Steam's) is named as such; alone it is no sandbox. */
  {
    Fake f = {.integrity_ok = true, .rid = 0x2000, .job = TFP_SANDBOX_YES, .limit = 4};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(!s.sandboxed && s.job_limit == 4);
    f.stats = "s";
    tfp_sandbox_check(&s, &io);
    CHECK(tfp_sandbox_line(&s, line, sizeof line) && strstr(line, "a job of at most 4 processes;") != NULL);
  }
  /* 7. Missing io members and a NULL io: no fault; an unanswered sandbox question is "not sandboxed". */
  {
    tfp_sandbox_check(&s, NULL);
    CHECK(s.checked && !s.sandboxed && tfp_sandbox_saves(&s) && !tfp_sandbox_line(&s, line, sizeof line));
    TfpSandboxIo empty = {0};
    tfp_sandbox_check(&s, &empty);
    CHECK(!s.sandboxed && s.job == TFP_SANDBOX_UNKNOWN && tfp_sandbox_saves(&s));
    /* 8. Sandboxed with no probe: saves off. */
    Fake f = {.stats = "s"};
    TfpSandboxIo only_env = {&f, f_env, NULL, NULL, NULL, NULL};
    tfp_sandbox_check(&s, &only_env);
    CHECK(s.sandboxed && s.saves_off && !tfp_sandbox_saves(&s) && strstr(s.probe_why, "could not be tried"));
    CHECK(tfp_sandbox_line(&s, line, sizeof line) && strstr(line, "integrity unread") && strstr(line, "job unread"));
    CHECK(tfp_sandbox_saves(NULL)); /* no check made: saves as before */
    TfpSandbox unchecked;
    memset(&unchecked, 0, sizeof unchecked);
    CHECK(!tfp_sandbox_line(&unchecked, line, sizeof line));
    CHECK(!tfp_sandbox_line(NULL, line, sizeof line) && !tfp_sandbox_line(&s, NULL, 10) && !tfp_sandbox_line(&s, line, 0));
  }
  /* 9. Small buffers are cut and end in a NUL. */
  {
    Fake f = {.stats = "s", .integrity_ok = true, .rid = 0x1000, .job = TFP_SANDBOX_YES, .limit = 1, .probe_ok = true, .folder = folder};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    char tiny[16];
    memset(tiny, 'x', sizeof tiny);
    CHECK(tfp_sandbox_line(&s, tiny, sizeof tiny) && strlen(tiny) == sizeof tiny - 1 && !strncmp(tiny, "Sandbox: on (Wi", 15));
    char one[1] = {'x'};
    CHECK(tfp_sandbox_line(&s, one, 1) && one[0] == 0);
  }
  /* 10. The longest answers: a 299-character folder and reasons, cut to the struct's fields; the line still ends in a NUL
   * within the mod's buffer. */
  {
    char long_folder[400], long_why[400], long_stats[400];
    memset(long_folder, 'F', sizeof long_folder - 1), long_folder[sizeof long_folder - 1] = 0;
    memset(long_why, 'W', sizeof long_why - 1), long_why[sizeof long_why - 1] = 0;
    memset(long_stats, 'S', sizeof long_stats - 1), long_stats[sizeof long_stats - 1] = 0;
    Fake f = {.stats = long_stats, .integrity_ok = false, .integrity_why = long_why, .job = TFP_SANDBOX_UNKNOWN, .job_why = long_why,
              .probe_ok = false, .folder = long_folder, .probe_why = long_why};
    TfpSandboxIo io = io_of(&f);
    tfp_sandbox_check(&s, &io);
    CHECK(strlen(s.folder) == sizeof s.folder - 1 && strlen(s.probe_why) == sizeof s.probe_why - 1);
    CHECK(strlen(s.integrity_why) < sizeof s.integrity_why && strlen(s.job_why) < sizeof s.job_why);
    memset(line, 'x', sizeof line);
    CHECK(tfp_sandbox_line(&s, line, sizeof line) && strlen(line) == sizeof line - 1);
  }
  /* The wiring: mod_view.c's settings folder is the one probed, and the store gets no writer while saves are off. */
  {
    char *view = read_text(TFP_SRC "/mod_view.c");
    CHECK(view != NULL);
    if (view) {
      CHECK(strstr(view, "#define TFP_USER_FOLDERS {\"Goose\", \"Goose\\\\HellForge\", \"Goose\\\\HellForge\\\\TrueFirstPerson\"}") != NULL);
      CHECK(!strcmp(TFP_SANDBOX_USER_SUBFOLDER, "Goose\\HellForge\\TrueFirstPerson"));
      CHECK(strstr(view, "tfp_sandbox_check(&sandbox, tfp_win_sandbox_io());") != NULL);
      CHECK(strstr(view, "tfp_wire_settings_disk(&wire, tfp_sandbox_saves(&sandbox) ? &user_disk : NULL, user_file);") != NULL);
      CHECK(strstr(view, "tfp_wire_settings_disk(&wire, &user_disk, user_file);") == NULL);
      free(view);
    }
    char *win = read_text(TFP_SRC "/wire_win_sandbox.c");
    CHECK(win && strstr(win, "{\"Goose\", \"HellForge\", \"TrueFirstPerson\"}") != NULL);
    free(win);
  }
  printf("Sandbox env: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
