/* Round 57: start-up breadcrumbs and a safe start after a crash (docs/design/START-TRACE.md).
 *
 * Before each risky step of the mod's start-up, one line "begin <step>" is appended to start-progress.txt in the mod's
 * own user folder (%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson, the settings' folder; never the game's) and the file is
 * flushed (FlushFileBuffers), and the same is said in the mod log. After the step a "done <step>" line follows (written,
 * not flushed: a process that faults keeps what it wrote, only a machine that stops loses it). When the start-up is
 * over the file is rewritten (never deleted) to its header, the record and "end complete" (or "end over"): HellForge's
 * sandbox runs the game on a copy of userdata\environment and copies back files only, never a deletion
 * (Fork/HellForge src/HellForge.Core/SandboxFolders.cs, PlaySession.CleanUp.cs, NativeSandboxCopyBack.cs), so a removed
 * file would come back as it was before the removal. A file whose last line is an "end" line skips nothing.
 *
 * When the folder takes no file (round 58's sandbox probe refused it, so the caller gives no_writes; or the first rewrite
 * fails), the record is kept in memory only: one line says the start-up record is off for this session, the steps are
 * said in the log only, and nothing is skipped (a record that cannot move on would hold a stale skip for good). A write
 * that fails later in the start never skips anything either: the file is marked "end untraced" if it still takes that.
 *
 * At the next start the file says where the last start stopped:
 *   - the last line is "begin X": the game closed inside step X. That start's record of X counts one stop more, and this
 *     start skips X (each step has a skip that loses only what it names, below), with one notice in the log and on the
 *     screen.
 *   - the last line is "done X" or "skip X": the game closed between two steps. Nothing is skipped (the record says so).
 * A step with one stop is tried again at the start after the skipping one (a one-off crash, such as HellForge 0.5.0-beta's
 * loader race, costs nothing for good). A step that stops a second time with no start in between that ran it to its end
 * is held: skipped at every start until a start that runs it reaches the end of start-up, which needs a new copy of the
 * mod (the record names the DLL's size and time; a different one starts over) or the file deleted by hand.
 *
 * Pure C, no Windows: the file and the log are the caller's (src/mod_view.c), tests/start_trace_test.c and
 * tests/test_harness_start_trace.py (a real crash at each step in a child process). */
#ifndef TFP_START_TRACE_H
#define TFP_START_TRACE_H
#include <stdbool.h>
#include <stddef.h>

typedef enum TfpStartStep {
  TFP_START_LUA_HOOKS,      /* init: lua51.dll's lua_pcall / lua_close hooked (engine.c eng_init) */
  TFP_START_FIRST_TICK,     /* the first game-thread tick, up to the image checks */
  TFP_START_IMAGE,          /* tfp_win_setup, the conflicting mod, image_is of game.dll and helldivers2.exe */
  TFP_START_PINS,           /* the code pins and the entity fields */
  TFP_START_LUA_CHECK,      /* lua51.dll's size and time checked, the hooks armed, the engine's state caught */
  TFP_START_SETTINGS,       /* start(): the settings, the binders, on_enable */
  TFP_START_ENGINE_HEAD,    /* the engine-function check of head visibility */
  TFP_START_ENGINE_ARMS,    /* ... of the arm pieces (sleeves) */
  TFP_START_ENGINE_GRIP,    /* ... of the grip hand */
  TFP_START_MATHS,          /* the engine maths check */
  TFP_START_EDITOR_PANEL,   /* the placement editor's panel registered with NEST */
  TFP_START_QUIT_GUARD,     /* the quit guard's hook on game.dll+0x873a70 */
  TFP_START_MENU,           /* the settings registered with DBF-MCM */
  TFP_START_SETTINGS_PANEL, /* the mod's own settings panel registered with NEST */
  TFP_START_STEPS
} TfpStartStep;

/* The step's word in the file and the log, and what a start that skips it goes without. */
const char *tfp_start_step_name(TfpStartStep step);
const char *tfp_start_step_loss(TfpStartStep step);

typedef struct TfpStartIo {
  void *user;
  size_t (*read)(void *user, char *text, size_t size);                       /* the whole file; 0: none */
  bool (*rewrite)(void *user, const char *text, size_t length);              /* the file replaced, flushed */
  bool (*append)(void *user, const char *line, size_t length, bool flush);   /* one line added; flushed when asked */
  void (*say)(void *user, const char *line);                                 /* one line in the mod log */
  const char *no_writes;  /* non-NULL: the folder takes no file this session (why, for the log); nothing is written */
} TfpStartIo;

#define TFP_START_FILE "start-progress.txt"
#define TFP_START_TEXT_MAX 4096

typedef struct TfpStartTrace {
  TfpStartIo io;
  bool open;                           /* this start is being traced: markers go to the file */
  bool ended;
  bool io_failed;                      /* a write failed: said once, the start goes on untraced */
  bool memory;                         /* the record is off this session: kept in memory, nothing written or skipped */
  char build[64];                      /* this copy of the mod (the DLL's size and time) */
  unsigned stops[TFP_START_STEPS];     /* the record: stops at each step with no full run of it since */
  bool skip[TFP_START_STEPS];          /* this start skips it */
  bool begun[TFP_START_STEPS], done[TFP_START_STEPS], told[TFP_START_STEPS];
  int stopped;                         /* the step the last start stopped in, or -1 */
  int stopped_after;                   /* the last step the last start finished or skipped when it stopped between steps, or -1 */
  bool notice_due;                     /* a skip to show on the screen once */
} TfpStartTrace;

/* Reads what the last start left, decides this start's skips (logged), and starts this start's file. build: names this
 * copy of the mod; a record of another copy is not used. */
void tfp_start_trace_open(TfpStartTrace *t, const TfpStartIo *io, const char *build);
/* Before a step. True: run it (its marker is on disk now, the first time it begins). False: skip it this start
 * (said once, with what is lost). Steps may begin in any order and more than once; only the first begin and the first
 * done of a step are written. */
bool tfp_start_trace_begin(TfpStartTrace *t, TfpStartStep step);
void tfp_start_trace_done(TfpStartTrace *t, TfpStartStep step);
/* The start-up is over: complete (true), or the mod refused or the session ended (false). A step that ran to its end
 * leaves the record; the file is rewritten (truncated, flushed) with its header, what is left of the record and an end
 * line, so the copy-back of a sandboxed session carries it. */
void tfp_start_trace_end(TfpStartTrace *t, bool complete);
/* The notice for the screen, once (false: none due). */
bool tfp_start_trace_notice(TfpStartTrace *t, char *text, size_t size);

/* The mod's one trace, for the modules that mark their own steps (src/mod_editor.c, src/mod_panel.c). With none bound,
 * begin answers true and nothing is written. */
void tfp_start_bind(TfpStartTrace *t);
bool tfp_start_begin(TfpStartStep step);
void tfp_start_done(TfpStartStep step);
#endif
