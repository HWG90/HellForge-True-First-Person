/* Round 58: the Windows answers of src/wire_win_sandbox.c, run under Wine (tests/run-sandbox.sh). Each failure is made
 * for real: LOCALAPPDATA unset, LOCALAPPDATA a file, a read-only folder (argv[1], made read-only by the runner), a stale
 * probe file; the job question before and after this process joins a job of one process. The token's integrity is
 * read as Wine gives it (no lowering is possible here; tests/sandbox_env_test.c covers the low answers). */
#define WIN32_LEAN_AND_MEAN
#include "wire_win_sandbox.h"
#include <stdio.h>
#include <string.h>
#include <windows.h>
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static bool exists(const char *path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

int main(int argc, char **argv) {
  if (argc < 3) { printf("Sandbox win: usage: sandbox_win_test.exe <read-only folder> <scratch folder> [<folder with a read-only settings folder>]\n"); return 2; }
  const char *readonly = argv[1], *scratch = argv[2];
  const TfpSandboxIo *io = tfp_win_sandbox_io();
  char out[300], why[300], folder[300];
  uint32_t rid = 0, limit = 0;

  /* env */
  SetEnvironmentVariableA(TFP_SANDBOX_STATS_VARIABLE, NULL);
  CHECK(!io->env(io->user, TFP_SANDBOX_STATS_VARIABLE, out, sizeof out) && out[0] == 0);
  SetEnvironmentVariableA(TFP_SANDBOX_STATS_VARIABLE, "C:\\stats");
  CHECK(io->env(io->user, TFP_SANDBOX_STATS_VARIABLE, out, sizeof out) && !strcmp(out, "C:\\stats"));
  CHECK(!io->env(io->user, TFP_SANDBOX_STATS_VARIABLE, out, 4)); /* does not fit: unset, never cut */
  CHECK(!io->env(io->user, TFP_SANDBOX_STATS_VARIABLE, out, 1));
  SetEnvironmentVariableA(TFP_SANDBOX_STATS_VARIABLE, NULL);

  /* integrity: Wine answers some level; it is read */
  why[0] = 0;
  CHECK(io->integrity(io->user, &rid, why, sizeof why));
  printf("Sandbox win: integrity 0x%x%s%s\n", (unsigned)rid, why[0] ? ", " : "", why);
  CHECK(io->wine(io->user));

  /* job: none, then a job of one process */
  why[0] = 0;
  TfpSandboxAnswer before = io->job(io->user, &limit, why, sizeof why);
  CHECK(before == TFP_SANDBOX_NO || (before == TFP_SANDBOX_UNKNOWN && why[0]));
  HANDLE job = CreateJobObjectA(NULL, NULL);
  CHECK(job != NULL);
  if (job) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
    memset(&limits, 0, sizeof limits);
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit = 1;
    bool set = SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits) &&
               AssignProcessToJobObject(job, GetCurrentProcess());
    if (set) {
      why[0] = 0, limit = 0;
      TfpSandboxAnswer after = io->job(io->user, &limit, why, sizeof why);
      printf("Sandbox win: in a job of one process: %s%s%s\n", after == TFP_SANDBOX_YES ? "seen" : after == TFP_SANDBOX_NO ? "not seen" : "unread",
             why[0] ? ": " : "", why);
      /* Wine keeps no job limits (its own query of the job's handle answers no flags: measured with Wine 11), so there
       * the answer can only be "not seen"; where the job's own handle shows the limit, the mod must see it too. */
      JOBOBJECT_BASIC_LIMIT_INFORMATION own;
      memset(&own, 0, sizeof own);
      bool kept = QueryInformationJobObject(job, JobObjectBasicLimitInformation, &own, sizeof own, NULL) &&
                  (own.LimitFlags & JOB_OBJECT_LIMIT_ACTIVE_PROCESS);
      if (kept) CHECK((after == TFP_SANDBOX_YES && limit == 1) || (after == TFP_SANDBOX_UNKNOWN && why[0]));
      else { CHECK(after != TFP_SANDBOX_YES); printf("Sandbox win: this Wine keeps no job limits; the limit is not checked\n"); }
    } else printf("Sandbox win: this Wine does not put a process in a job (error %lu); the job answer is not checked\n", (unsigned long)GetLastError());
  }

  /* probe: LOCALAPPDATA unset */
  SetEnvironmentVariableA("LOCALAPPDATA", NULL);
  why[0] = 0, folder[0] = 'x';
  CHECK(!io->probe(io->user, folder, sizeof folder, why, sizeof why) && !strcmp(why, "LOCALAPPDATA is not set") && folder[0] == 0);

  /* probe: a writable folder; the folders are made, the probe file does not outlive the call */
  char base[MAX_PATH], path[MAX_PATH + 80];
  snprintf(base, sizeof base, "%s\\local", scratch);
  CreateDirectoryA(base, NULL);
  SetEnvironmentVariableA("LOCALAPPDATA", base);
  why[0] = 0;
  CHECK(io->probe(io->user, folder, sizeof folder, why, sizeof why));
  snprintf(path, sizeof path, "%s\\Goose\\HellForge\\TrueFirstPerson", base);
  CHECK(!strcmp(folder, path) && exists(path));
  snprintf(path, sizeof path, "%s\\Goose\\HellForge\\TrueFirstPerson\\" TFP_SANDBOX_PROBE_FILE, base);
  CHECK(!exists(path));
  /* a stale probe file is taken away and the probe still answers */
  HANDLE stale = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
  CHECK(stale != INVALID_HANDLE_VALUE);
  if (stale != INVALID_HANDLE_VALUE) CloseHandle(stale);
  CHECK(io->probe(io->user, folder, sizeof folder, why, sizeof why) && !exists(path));

  /* probe: LOCALAPPDATA is a file */
  snprintf(path, sizeof path, "%s\\a-file", scratch);
  HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
  SetEnvironmentVariableA("LOCALAPPDATA", path);
  why[0] = 0;
  CHECK(!io->probe(io->user, folder, sizeof folder, why, sizeof why) && strstr(why, "the folder could not be made (Windows error") == why);

  /* probe: a read-only folder (what a low-integrity process sees in the player's own folders, and the Linux view's
   * read-only binds): refused, with the Windows error */
  SetEnvironmentVariableA("LOCALAPPDATA", readonly);
  why[0] = 0;
  CHECK(!io->probe(io->user, folder, sizeof folder, why, sizeof why) && strstr(why, "Windows error") != NULL);
  printf("Sandbox win: read-only folder: %s (%s)\n", why, folder);

  /* probe: the folders are there, the last one read-only (argv[3]: the runner made <it>\Goose\HellForge\TrueFirstPerson
   * and took its write bit): the folder counts, the file is refused */
  if (argc > 3) {
    SetEnvironmentVariableA("LOCALAPPDATA", argv[3]);
    why[0] = 0;
    CHECK(!io->probe(io->user, folder, sizeof folder, why, sizeof why) && strstr(why, "no file can be made there (Windows error") == why);
    CHECK(strstr(folder, "TrueFirstPerson") != NULL);
    printf("Sandbox win: read-only settings folder: %s\n", why);
  }

  /* the whole check, sandboxed by the variable, on the read-only folder: saves off and said */
  SetEnvironmentVariableA(TFP_SANDBOX_STATS_VARIABLE, "C:\\stats");
  TfpSandbox s;
  char line[680];
  tfp_sandbox_check(&s, io);
  CHECK(s.sandboxed && s.wine && s.saves_off && !tfp_sandbox_saves(&s));
  CHECK(tfp_sandbox_line(&s, line, sizeof line) && strstr(line, "Not available: saving the settings") != NULL);
  printf("Sandbox win: %s\n", line);
  /* and on the writable one: saves on */
  SetEnvironmentVariableA("LOCALAPPDATA", base);
  tfp_sandbox_check(&s, io);
  CHECK(s.sandboxed && !s.saves_off && tfp_sandbox_line(&s, line, sizeof line) && strstr(line, "Settings are saved in") != NULL);
  /* unsandboxed: nothing probed (a folder that does not exist stays so) */
  SetEnvironmentVariableA(TFP_SANDBOX_STATS_VARIABLE, NULL);
  snprintf(path, sizeof path, "%s\\never", scratch);
  SetEnvironmentVariableA("LOCALAPPDATA", path);
  tfp_sandbox_check(&s, io);
  if (!s.low_integrity) CHECK(!s.sandboxed && !s.probed && !exists(path) && tfp_sandbox_saves(&s));

  printf("Sandbox win: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
