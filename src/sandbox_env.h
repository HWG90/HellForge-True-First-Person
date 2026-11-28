/* Round 58: what HellForge's sandbox takes from this mod, found once at the start and said in one "Sandbox:" Ready line
 * The rules below are HellForge 0.5.0-beta's own (its docs/steam-bridge.md "The rest of a low-integrity session",
 * src/HellForge.Session/HostBoundedProcess.cs and PlaySession.Sandbox.cs, app/linux/linux-sandbox.md "The domain's view").
 *
 * HellForge 0.5's sandbox (Settings > Sandbox, launcher-settings.json "sandboxed"):
 *   - Windows: the game at low integrity (a lowered copy of the runner's token, SECURITY_MANDATORY_LOW_RID 0x1000) in a
 *     job with an active-process limit of 1 (no child process), Steam through HellForge's broker. Low integrity refuses
 *     writes to the player's files and registry ("no write up"); reads still work. What the game may write is a folder
 *     made new with a low label: %LOCALAPPDATA% / %APPDATA% / %TEMP% point into the session's copy of
 *     userdata\environment, copied back when the game is gone. The mods folder is not writable.
 *   - Linux: the game in its own user and mount namespace (app/linux/hf-sandbox): the mods are read-only binds, C: is an
 *     overlay whose writes are dropped, the session's game folder (with the environment copy) is the writable part and
 *     goes back at the end. Wine's token and job calls are no boundary there, so the integrity level reads as usual.
 *   - Both: HELLFORGE_SANDBOX_STATS names the session's sandbox-stats folder in the game's environment (HellForge's own
 *     editor reads it to know it is sandboxed: native/editor/editor.cpp).
 *
 * The one write of this mod that the sandbox can refuse is the settings save (settings.json and locked_view.json in
 * %LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson). Everything else the mod calls is either allowed at low integrity in
 * its own process (VirtualAlloc/VirtualQuery, WriteProcessMemory on itself, hf->hook/write, a WH_KEYBOARD hook on the
 * game window's own thread, GetAsyncKeyState) or only read (the settings and test files beside the DLL), and each of
 * those is already checked where it is called. So, sandboxed:
 *   - the user folder is tried once with a probe file (made with CREATE_NEW and FILE_FLAG_DELETE_ON_CLOSE, so it never
 *     outlives its handle); refused, the settings are not saved this session (one line here, not one per change), and
 *     what was read is used as it is;
 *   - nothing is ever written beside the DLL (the mod never does), and the test files there can only be made before the
 *     session (HellForge switches off a mod whose folder changed during a session).
 * Unsandboxed, nothing is probed and the line is not said: the start is as before.
 *
 * Pure C, no Windows: the platform's answers come through TfpSandboxIo (src/wire_win_sandbox.c), tests/sandbox_env_test.c
 * injects each failure, tests/sandbox_win_test.c runs the Windows side under Wine. */
#ifndef TFP_SANDBOX_ENV_H
#define TFP_SANDBOX_ENV_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TFP_SANDBOX_STATS_VARIABLE "HELLFORGE_SANDBOX_STATS"
#define TFP_SANDBOX_LOW_RID 0x1000u    /* SECURITY_MANDATORY_LOW_RID */
#define TFP_SANDBOX_MEDIUM_RID 0x2000u /* SECURITY_MANDATORY_MEDIUM_RID */
#define TFP_SANDBOX_PROBE_FILE "sandbox-probe.tmp"
/* The settings' folder below %LOCALAPPDATA%: src/mod_view.c TFP_USER_FOLDERS' last entry (tests/sandbox_env_test.c holds
 * the two the same). */
#define TFP_SANDBOX_USER_SUBFOLDER "Goose\\HellForge\\TrueFirstPerson"

typedef enum TfpSandboxAnswer { TFP_SANDBOX_UNKNOWN, TFP_SANDBOX_NO, TFP_SANDBOX_YES } TfpSandboxAnswer;

typedef struct TfpSandboxIo {
  void *user;
  /* The variable's value into out (cut to size); false: it is not set (or empty). */
  bool (*env)(void *user, const char *name, char *out, size_t size);
  /* The process token's integrity RID; false: it could not be read (why says so). */
  bool (*integrity)(void *user, uint32_t *rid, char *why, size_t why_size);
  /* YES: in a job that limits its active processes (*limit the limit); NO: not in one, or no such limit; UNKNOWN: the
   * question failed (why). */
  TfpSandboxAnswer (*job)(void *user, uint32_t *limit, char *why, size_t why_size);
  /* The user folder (made when missing) takes a file: true. false: why (the folder and the Windows error). folder: the
   * folder, for the line, either way ("" when LOCALAPPDATA is not set). */
  bool (*probe)(void *user, char *folder, size_t folder_size, char *why, size_t why_size);
  /* Under Wine (the Linux sandbox when sandboxed). */
  bool (*wine)(void *user);
} TfpSandboxIo;

typedef struct TfpSandbox {
  bool checked;
  bool sandboxed;               /* HELLFORGE_SANDBOX_STATS set, or the token below medium integrity */
  bool stats_variable;          /* HELLFORGE_SANDBOX_STATS was set */
  bool integrity_known, low_integrity;
  uint32_t rid;
  TfpSandboxAnswer job;
  uint32_t job_limit;
  bool wine;
  bool probed, user_folder_ok;  /* probed only when sandboxed */
  bool saves_off;               /* the settings are not written this session */
  char folder[300], probe_why[300], integrity_why[160], job_why[160];
} TfpSandbox;

/* Asks the platform once. A NULL io member counts as a failed answer of that kind (never a fault). */
void tfp_sandbox_check(TfpSandbox *s, const TfpSandboxIo *io);
/* The settings' writer may be given to the settings store: false while saves_off. */
bool tfp_sandbox_saves(const TfpSandbox *s);
/* The Ready line ("Sandbox: ..."), cut to size; false: nothing to say (unsandboxed, or not checked). */
bool tfp_sandbox_line(const TfpSandbox *s, char *out, size_t size);
#endif
