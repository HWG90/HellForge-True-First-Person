/* True First Person for HellForge, view build 0.6.0-view.1 (game build 25480438).
 *
 * U (the menu's toggle key; F11 until round 36) toggles the game's own first-person camera through the translated retail units: the runtime
 * order (tfp_runtime.c) with the controller, the backend, the camera / FOV / near / blur adapters
 * and helpers bound for real (wire_rt.c, wire_win.c), and every other module answering "off"
 * (wire_off.c). No arms, sleeves, motion or effects in this build. docs/wiring/WIRING-VIEW.md.
 *
 * One tick on the game thread; four dispatch-slot hooks that the helpers install while the view is
 * on and take out again when it goes off; nothing else is hooked, no code byte is written. */
#define WIN32_LEAN_AND_MEAN
#include <math.h>
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "quit_guard.h"
#include "start_trace.h"
void tfp_head_set_parts(unsigned parts); /* head_visibility.c: beyond-retail test switch */
void tfp_wire_engine_allow_arms(bool allowed); /* wire_engine.c: beyond-retail switch */
#include "hellforge_mod.h"
#include "profile.h"
#include "native_contract.h"
#ifdef TFP_FEEL
/* The feel build: the same entry with the module binders joined on (src/wire_feel.h, docs/wiring/WIRING-FEEL.md). */
#include "wire_win_pose.h" /* first: it settles the two TfpPoseStats names */
#include "wire_feel.h"
#include "wire_win_engine.h"
#include "wire_win_effects.h"
#include "perf_line.h"
#include "trace_row.h"
#include "wire_warp.h"
#include "engine.h"
#include "head_visibility.h"
#include "mod_menu.h"
#include "mod_panel.h"
#include "wire_panel.h"
#include "mod_editor.h"
#include "render_slot.h"
#include "write_point.h"
#include "copy_watch.h"
#include "private_arms.h" /* round 82 */
#include "arm_shadow.h" /* 2026-12-07: the arms in the player's shadow */
#include "grip_pose.h"
#include "support_hand.h"
#include "arm_drive.h"
#include "arm_anchor.h"
#include "wire_options.h"
#include "arm_weight.h"
#include "trace_edges.h"
#include "wire_win_sandbox.h" /* round 58 */
#define TFP_VIEW_VERSION "0.7.1"
#else
#include "wire_win.h"
#include "wire_action.h"
#include "camera_helper.h"
#define TFP_VIEW_VERSION "0.6.0-view.1"
#endif
#include "camera_damp.h"
#include "piece_drop.h"
#ifdef TFP_FEEL
#include "aim_log.h"
#include "near_helper.h"
#include "pose_helper.h"
#include "fov_helper.h"
#include "placement_editor.h"
#include "editor_motion.h"
#include "aim_bind.h"
#endif
#define TFP_CONFLICT_ID "goose.first-person-controller"

static const HfApi *hf;
static HfMod *owner;
#ifdef TFP_FEEL
static bool casing_align_hooked, casing_update_hooked;
static bool carry_pool_trial, magazine_lift_enabled;
static void *casing_move_original, *casing_update_original;
static volatile LONG casing_align_thread, casing_other_thread;
static volatile LONG casing_results[TFP_CASING_RESULTS];
static volatile LONG pump_casing_results[TFP_CASING_RESULTS];
static ULONGLONG scene_casing_recorded;
#endif
static TfpWire wire;
static enum { WAIT_MODULES, WAIT_PINS, RUNNING, REFUSED } stage;
/* Photo Mode has the camera this tick (src/photo_handshake.h): set by photo_camera_tick at the top of the tick, before
 * the per-tick paths outside the runtime's gate read it (src/photo_yield.h). */
#include "photo_yield.h"
static bool photo_now;
static bool told_waiting, told_fields_waiting, told_tick_thread, hook_told[TFP_WIN_HOOKS];
#ifdef TFP_FEEL
/* The two bound keys' presses. A key bound in the menu is still down at the next tick: it acts only once it has been let go. */
static TfpKeyEdge toggle_edge, editor_edge;
#else
static bool key_held;
#endif
static uint64_t next_pin_check;
/* Live replace (docs/guides/LIVE-REPLACE.md). closing: hellforge_mod_unload has taken over, the tick does
 * nothing. in_tick: a tick is between its first and last line. Each side sets its own flag and then
 * reads the other's, both with interlocked operations, so one of the two always sees the other. */
static volatile LONG closing, in_tick;
static DWORD tick_thread; /* the game thread, as the tick last saw it */
#ifdef TFP_FEEL
static TfpWireFeel feel;
static TfpFxPlatform fx_platform;
static bool lock_wanted = true;
static LONG64 tick_cost_total, tick_cost_max, tick_cost_count; /* game thread: the tick's own time, for the Cost line */
/* Round 28 (src/perf_line.h, docs/design/specs/2026-11-25-performance.md): the tick in sections, for the Perf line.
 * Logging only: QueryPerformanceCounter at each section's end (about ten a tick), nothing allocated or formatted. */
static int64_t perf_tick[TFP_PERF_SECTIONS], perf_total[TFP_PERF_SECTIONS], perf_most[TFP_PERF_SECTIONS];
static int64_t perf_qpc(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static void perf_lap(int section, int64_t *mark) { const int64_t now = perf_qpc(); perf_tick[section] += now - *mark; *mark = now; }
/* The depth of field's and the vignette's time since the last take (src/wire_effects.c), taken out of `from`. */
static void perf_effects(int from) {
  int64_t dof = 0, vignette = 0;
  tfp_wire_effects_take_spent(&wire, &dof, &vignette);
  perf_tick[TFP_PERF_DOF] += dof, perf_tick[TFP_PERF_VIGNETTE] += vignette;
  perf_tick[from] -= dof + vignette;
  if (perf_tick[from] < 0) perf_tick[from] = 0;
}
/* After the tick: what is left is rest; each section into the second's sums. */
/* Round 32: the frame's laps (src/perf_line.h TFP_LAP_*, timed by the wire), per tick into the second's sums. */
static int64_t lap_total[TFP_LAPS], lap_most[TFP_LAPS];
/* Round 35: on_update's parts (TFP_UPD_*) and the backend's snapshot calls (every caller), per tick into the second's sums. */
static int64_t part_total[TFP_UPDS], part_most[TFP_UPDS], snap_total, snap_most;
static uint64_t snap_told;
static void perf_laps_close(void) {
  int64_t lap[TFP_LAPS];
  memcpy(lap, wire.laps.tick, sizeof lap);
  memset(wire.laps.tick, 0, sizeof wire.laps.tick);
  tfp_perf_laps_close(lap);
  for (int i = 0; i < TFP_LAPS; i++) {
    lap_total[i] += lap[i];
    if (lap[i] > lap_most[i]) lap_most[i] = lap[i];
  }
  for (int i = 0; i < TFP_UPDS; i++) {
    part_total[i] += wire.laps.part[i];
    if (wire.laps.part[i] > part_most[i]) part_most[i] = wire.laps.part[i];
  }
  memset(wire.laps.part, 0, sizeof wire.laps.part);
  const uint64_t now = wire.ops.perf.snapshot_ticks; /* a backend made anew starts at 0 again */
  const int64_t snap = (int64_t)(now >= snap_told ? now - snap_told : now);
  snap_told = now;
  snap_total += snap;
  if (snap > snap_most) snap_most = snap;
}
/* Round 32: a running count's growth since the last line (a backend made anew starts its counts at 0 again). */
static uint32_t perf_delta(uint64_t now, uint64_t *told) {
  const uint64_t d = now >= *told ? now - *told : now;
  *told = now;
  return d > UINT32_MAX ? UINT32_MAX : (uint32_t)d;
}
static void perf_close(int64_t spent) {
  perf_laps_close();
  perf_effects(TFP_PERF_MENUS); /* a stop from the options or the menu, after the frame */
  int64_t rest = spent;
  for (int i = 0; i < TFP_PERF_REST; i++) rest -= perf_tick[i];
  perf_tick[TFP_PERF_REST] = rest > 0 ? rest : 0;
  for (int i = 0; i < TFP_PERF_SECTIONS; i++) {
    perf_total[i] += perf_tick[i];
    if (perf_tick[i] > perf_most[i]) perf_most[i] = perf_tick[i];
    perf_tick[i] = 0;
  }
}
/* Three features are switched by options of the settings panel's "Locked view" tab, live (src/wire_options.h): the
 * arm drive (Animated arms), the action hold (Weapon put-away) and the eye's continuity (Smooth eye). Test files
 * beside the DLL, read once at the start, override the option: arms_live.txt / hold_lease.txt force the feature on,
 * arms_off.txt / hold_off.txt / smooth_off.txt force it off. The three flags below are what is in effect now; only
 * the setters option_arms / option_hold / option_smooth write them, on the game thread. */
static TfpWireOptions options;
/* Under the camera lock: the eye's continuity (src/camera_continuity.h) and the per-frame "Trace:" lines after each
 * State edge. A file trace_off.txt beside the DLL switches the lines off; neither does anything without the lock. */
static bool smooth_wanted = true, trace_wanted = true;
/* Test switch panel_on.txt: the settings menu is the mod's own panel even when DBF-MCM is loaded (src/wire_panel.h).
 * mcm_on.txt, the switch of builds up to 0.6.0-feel.59, is still read and changes nothing: MCM is the default now. */
static bool panel_wanted;
/* The arm drive (src/arm_drive.h). arms_live: it is on (the Animated arms option, or its files). While it is on, the
 * game's joint values are put back after every primary draw (round 13, 2026-11-24: the game seats the first-person
 * eye by the rig's weapon socket, and a written socket left in the rig moved the camera; src/arm_drive.c). Test
 * switches, files beside the DLL read once at the start: arms_live_keep.txt leaves the written values in the rig until
 * the next frame, as every build before round 13 did, for the comparison in the game; arms_live_restore.txt, the
 * switch that proved put-back in 0.6.0-feel.59, is still read and changes nothing; arm_bend.txt makes the drive bend one
 * shoulder instead of following the body; rest_trace.txt makes the "Rest:" line (the resting weapon pose, once a
 * second) come every tick. */
static bool arms_live, arms_keep, arms_restore, arms_bend, arms_rest_trace, grip_off;
static bool shake_trace; /* round 78: shake_trace.txt beside the DLL, the feel build: one "Shake:" line per driven frame (src/arm_drive.h TfpArmShake) */
static bool hand_trace; /* hand_trace.txt beside the feel DLL: both arms and the receiver at the arm drive's write point */
/* Round 69 and 70 switches, files beside the DLL read once at the start (src/write_point.h tfp_write_point_want):
 *   arms_prepare: the render preparation's slot (application table +0x30) goes in with the draw's. Round 70: by default
 *     (round 69: only with arms_prepare.txt, which is still read and changes nothing): with Animated arms off the left arm's
 *     reach onto a fitted grip is written there, the point the screen shows; Animated arms on stays at the draw;
 *   arms_draw.txt (round 70): the draw for Animated arms off too, as before round 70, and no reach (visible_hand_on.txt
 *     still asks for it, at the draw, where it is not seen);
 *   arm_points.txt: three earlier points' slots go in (update_animations, update_scene, the render preparation), and
 *     arm_write_point.txt beside locked_view.json (draw, anim, scene, prepare), read once a second, chooses one: the
 *     experiment that found the point. */
static bool arm_points, arms_prepare, arms_draw, arms_prepare_file; /* round 73: arms_prepare only with visible_hand_on.txt (the reach off by default) */
static bool skin_try; /* round 74: reach_try.txt skin=on (src/skin_patch.h) */
/* Round 42b test switch game_ik_off.txt: the gun's own IK_left (the target of the game's left-hand IK) is never moved onto a
 * fitted grip (src/game_ik.h), to compare. */
static bool game_ik_off;
/* Round 67b test switch visible_hand_on.txt: with Animated arms off the first-person rig's left arm is reached onto a fitted
 * grip (src/arm_drive.h tfp_arm_drive_set_visible_hand). Without it Animated arms off is round 63's: the game's IK target alone,
 * nothing of the rig written. A test only until the game shows the reach (round 67's check: it may not show, as the same
 * writes do not with Animated arms on). */
static bool visible_hand_on, visible_hand_file; /* round 70: on by default; round 73: off again, the file switches it on (src/write_point.h); _file: the file itself is here */
static bool visible_hand_off;                    /* round 81: on by default again (TFP_REACH_ON_BY_DEFAULT); the file visible_hand_off.txt switches it off */
static bool skin_default;                        /* round 81: the early refill of the workers' skin messages (src/write_point.h want.early); round 81's check: live, with Animated arms off only */
/* Round 81's check: the reach as it runs this tick (src/write_point.h tfp_write_point_live), and the feel build's reach_try.txt
 * levers over the default: early_lever / quiet_lever -1 (the default), 0 or 1; skin_hold: skin_hook=out keeps the hook out */
static bool reach_now;
/* Round 85 (src/write_point.h tfp_write_point_want_animated, src/arm_anchor.h): Animated arms on before the render preparation with
 * the copy hung from shoulders fixed in the camera's frame. animated_prepare: asked for (the default, or the feel build's files
 * animated_prepare_on.txt / _off.txt beside the DLL); the feel build's lever anim_try.txt (beside locked_view.json, read once a second)
 * over it: point=draw|prepare, anchor=on|off, socket=game|write, left=X,Y,Z, right=X,Y,Z (the shoulders, right forward up of the eye) */
static bool animated_prepare = TFP_ANIMATED_PREPARE_BY_DEFAULT, animated_prepare_on, animated_prepare_off;
static int anim_point_lever = -1, anim_anchor_lever = -1, anim_socket_lever = -1;
static double anim_left[3] = TFP_ARM_ANCHOR_LEFT_EYE, anim_right[3] = TFP_ARM_ANCHOR_RIGHT_EYE;
static int early_lever = -1, quiet_lever = -1;
static bool skin_hold;
/* Test switch depth_off.txt, read once at the start: the pose helper's zoom-depth term adds nothing on any frame, so
 * neither the rig nor its root is shifted for the optic. It is there to find out in the game whether that shift is
 * part of the unzoom gate's flipping (docs/design/specs/2026-11-23-gate-flip.md). */
static bool depth_off;
/* Test switch depth_steady_off.txt, read once at the start: the rig's depth is not held steady against the game's
 * unzoom gate (src/depth_steady.h); it is still worked out and counted, so the "Steady:" line says what would have
 * been held. For comparing a game run with and without. */
static bool depth_steady_off;
/* Test switch zoom_steady.txt, read once at the start (round 20c, docs/guides/AIM-TEST.md): round20-zoom-shake's two
 * corrections in full aim, the field of view held at the optic's own zoom while the unzoom gate flips
 * (src/fov_lock.h tfp_aim_lens_goal) and the rig's depth held at full strength (src/depth_steady.h tfp_steady_aim and
 * tfp_steady_carry). Without it full aim is feel.59's; the "Aim:" line counts the same either way. */
#ifdef TFP_FEEL
static bool zoom_steady;
#endif
/* The action hold (docs/design/ACTION-CAMERA.md "Action hold") is on: the Weapon put-away option, or its files.
 * While it is off none of the hold's code is reached. */
static bool hold_lease;
static char arms_refusal[200]; /* why the render hook may not go in, as last logged: one line per reason */
static bool engine_hooked, pose_hook_told[TFP_WIN_POSE_HOOKS];
static char engine_refusal[240]; /* round 57: why the engine bridge is off when it is not lua51.dll's own status */
static char settings_text[TFP_SETTINGS_MAX], locked_text[1 << 16], hand_text[TFP_SETTINGS_HAND_MAX]; /* support_hand.json: the loader's and the writer's limit */
/* Two places hold settings.json. The one beside this DLL is made at build time (tools/convert_settings.py)
 * and is the first run's; HellForge holds a session's mod files read-only, so what the menu and the poser
 * change is saved to the user's own file, which is read first from then on:
 *   %LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson\settings.json
 * The locked view's options are in locked_view.json in that folder, and only there (src/wire_settings.h says why
 * they are not in settings.json, and what is copied aside before a file is replaced). */
#define TFP_USER_FOLDERS {"Goose", "Goose\\HellForge", "Goose\\HellForge\\TrueFirstPerson"}
static const char *const user_file_names[TFP_SETTINGS_FILES] = {"settings.json", "locked_view.json", "support_hand.json"}; /* by TfpSettingsFile */
static bool user_file_path(char *path, size_t size, TfpSettingsFile file, bool make_folders) {
  char base[MAX_PATH];
  static const char *const folders[] = TFP_USER_FOLDERS;
  DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
  if (!n || n >= sizeof base) return false;
  for (size_t i = 0; make_folders && i < sizeof folders / sizeof *folders; i++) {
    snprintf(path, size, "%s\\%s", base, folders[i]);
    CreateDirectoryA(path, NULL); /* an existing folder is fine; a real failure shows when the file is made */
  }
  return (size_t)snprintf(path, size, "%s\\%s\\%s", base, folders[sizeof folders / sizeof *folders - 1], user_file_names[file]) < size;
}
static size_t read_file(const char *path, char *text, size_t size) {
  HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE) return 0;
  DWORD got = 0, total = 0;
  while (total < size && ReadFile(file, text + total, (DWORD)(size - total), &got, NULL) && got) total += got;
  CloseHandle(file);
  return total;
}
/* 0: no file in either place. *user_file: the text is the user's own file (the one the saver replaces). When it is
 * false the user's file is either not there or gave no bytes (it did not open: another program holds it, or the read
 * failed); the saver does not know which, so copy_user_file is asked before the first write (src/wire_settings.h:
 * <name>.unread). The same holds for read_locked answering 0. */
static size_t read_settings(char *where, size_t where_size, bool *user_file) {
  HMODULE self = NULL;
  char path[MAX_PATH + 32];
  where[0] = 0, *user_file = false;
  if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
    size_t total = read_file(path, settings_text, sizeof settings_text);
    if (total) { snprintf(where, where_size, "%s", path); *user_file = true; return total; }
  }
  if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(void *)read_settings, &self))
    return 0;
  DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
  if (!n || n >= MAX_PATH) return 0;
  char *slash = strrchr(path, '\\');
  if (!slash) return 0;
  strcpy(slash + 1, "settings.json");
  snprintf(where, where_size, "%s", path);
  return read_file(path, settings_text, sizeof settings_text);
}
static size_t read_locked(char *where, size_t where_size) { /* 0: no locked_view.json */
  where[0] = 0;
  if (!user_file_path(where, where_size, TFP_LOCKED_FILE, false)) { where[0] = 0; return 0; }
  return read_file(where, locked_text, sizeof locked_text);
}
static size_t read_hand(char *where, size_t where_size) { /* 0: no support_hand.json (src/support_hand.h) */
  where[0] = 0;
  if (!user_file_path(where, where_size, TFP_HAND_FILE, false)) { where[0] = 0; return 0; }
  return read_file(where, hand_text, sizeof hand_text);
}
/* TfpSettingsDisk.write: a temporary file beside the target, flushed, then renamed over it. Game thread only
 * (tfp_wire_settings_disk is called from the first tick's start-up, tfp_wire_settings_save_frame from the tick). */
static bool write_user_file(void *user, TfpSettingsFile which, const char *text, size_t length, char *why, size_t why_size) {
  char path[MAX_PATH + 32], temp[MAX_PATH + 40];
  (void)user;
  if (!user_file_path(path, sizeof path, which, true)) { snprintf(why, why_size, "LOCALAPPDATA is not set"); return false; }
  snprintf(temp, sizeof temp, "%s.new", path);
  HANDLE file = CreateFileA(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE) { snprintf(why, why_size, "%s could not be made (Windows error %lu)", temp, (unsigned long)GetLastError()); return false; }
  DWORD put = 0;
  bool ok = WriteFile(file, text, (DWORD)length, &put, NULL) && put == length && FlushFileBuffers(file);
  DWORD code = GetLastError();
  CloseHandle(file);
  if (ok && !MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) ok = false, code = GetLastError();
  if (!ok) { DeleteFileA(temp); snprintf(why, why_size, "%s could not be written (Windows error %lu)", path, (unsigned long)code); }
  return ok;
}
/* 0.7.2: the placement editor's files (src/wire_editor.h file_create / file_newest): Export, Import and the backups
 * taken before Reset all, Save all and an import, in folders under the user folder, beside settings.json. Game thread. */
static bool editor_folder(char *path, size_t size, const char *folder, bool make) {
  char base[MAX_PATH + 32];
  if (!user_file_path(base, sizeof base, TFP_SETTINGS_FILE, make)) return false;
  char *slash = strrchr(base, '\\');
  if (!slash) return false;
  *slash = 0;
  if ((size_t)snprintf(path, size, "%s", base) >= size) return false;
  for (const char *part = folder; part && *part;) {   /* one folder at a time: placements, then placements\backups */
    const char *end = strchr(part, '\\');
    const size_t n = end ? (size_t)(end - part) : strlen(part);
    const size_t used = strlen(path);
    if (used + n + 2 >= size) return false;
    snprintf(path + used, size - used, "\\%.*s", (int)n, part);
    if (make) CreateDirectoryA(path, NULL);   /* one that is there is fine; a real failure shows when the file is made */
    part = end ? end + 1 : NULL;
  }
  return true;
}
static bool editor_file_create(void *user, const char *folder, const char *prefix, const char *text, size_t length, char *made, size_t made_size,
                               char *why, size_t why_size) {
  char dir[MAX_PATH + 64], path[MAX_PATH + 200];
  SYSTEMTIME now;
  (void)user;
  if (!editor_folder(dir, sizeof dir, folder, true)) { snprintf(why, why_size, "the user folder is not known (LOCALAPPDATA)"); return false; }
  GetLocalTime(&now);
  for (int n = 1; n <= 20; n++) {
    char suffix[8] = "";
    if (n > 1) snprintf(suffix, sizeof suffix, "-%d", n);
    snprintf(made, made_size, "%s\\%s-%04u%02u%02u-%02u%02u%02u%s.json", folder, prefix, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
             now.wSecond, suffix);
    snprintf(path, sizeof path, "%s\\%s-%04u%02u%02u-%02u%02u%02u%s.json", dir, prefix, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
             now.wSecond, suffix);
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);   /* CREATE_NEW: never over a file */
    if (file == INVALID_HANDLE_VALUE) {
      const DWORD code = GetLastError();
      if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) continue;
      snprintf(why, why_size, "%s could not be made (Windows error %lu)", path, (unsigned long)code);
      return false;
    }
    DWORD put = 0;
    const bool ok = WriteFile(file, text, (DWORD)length, &put, NULL) && put == length && FlushFileBuffers(file);
    const DWORD code = GetLastError();
    CloseHandle(file);
    if (!ok) { DeleteFileA(path); snprintf(why, why_size, "%s could not be written (Windows error %lu)", path, (unsigned long)code); }
    return ok;
  }
  snprintf(why, why_size, "twenty files of that name are already there");
  return false;
}
static size_t editor_file_newest(void *user, const char *folder, char *name, size_t name_size, char *text, size_t size, char *why, size_t why_size) {
  char dir[MAX_PATH + 64], pattern[MAX_PATH + 80], path[MAX_PATH + 340], best[MAX_PATH] = "";
  WIN32_FIND_DATAA found;
  FILETIME newest = {0, 0};
  (void)user;
  if (!editor_folder(dir, sizeof dir, folder, false)) { snprintf(why, why_size, "the user folder is not known (LOCALAPPDATA)"); return 0; }
  snprintf(pattern, sizeof pattern, "%s\\*.json", dir);
  HANDLE search = FindFirstFileA(pattern, &found);
  if (search == INVALID_HANDLE_VALUE) { snprintf(why, why_size, "no .json file in %s", folder); return 0; }
  do {
    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    if (!best[0] || CompareFileTime(&found.ftLastWriteTime, &newest) > 0) newest = found.ftLastWriteTime, snprintf(best, sizeof best, "%s", found.cFileName);
  } while (FindNextFileA(search, &found));
  FindClose(search);
  if (!best[0]) { snprintf(why, why_size, "no .json file in %s", folder); return 0; }
  snprintf(path, sizeof path, "%s\\%s", dir, best);
  snprintf(name, name_size, "%s\\%s", folder, best);
  const size_t n = read_file(path, text, size);
  if (!n) snprintf(why, why_size, "%s could not be read, or is empty", name);
  if (n >= size) { snprintf(why, why_size, "%s is too large", name); return 0; }
  return n;
}
/* TfpSettingsDisk.copy: the file as it is on disk to <name><suffix>, never over a file that is there. */
static TfpSettingsCopy copy_user_file(void *user, TfpSettingsFile which, const char *suffix, char *why, size_t why_size) {
  char path[MAX_PATH + 32], copy[MAX_PATH + 64];
  (void)user;
  if (!user_file_path(path, sizeof path, which, false)) { snprintf(why, why_size, "LOCALAPPDATA is not set"); return TFP_COPY_FAILED; }
  if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
    DWORD code = GetLastError();
    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return TFP_COPY_NONE;
    snprintf(why, why_size, "%s could not be looked at (Windows error %lu)", path, (unsigned long)code);
    return TFP_COPY_FAILED;
  }
  snprintf(copy, sizeof copy, "%s%s", path, suffix);
  if (CopyFileA(path, copy, TRUE)) return TFP_COPY_DONE; /* TRUE: fail when the copy's name is taken */
  DWORD code = GetLastError();
  if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) return TFP_COPY_EXISTS;
  snprintf(why, why_size, "Windows error %lu", (unsigned long)code);
  return TFP_COPY_FAILED;
}
/* TfpSettingsDisk.same: <name><suffix> is there and holds the file's bytes as they are now. Anything that cannot be
 * opened or read answers false, and a further copy is then made as before. Game thread only, at a save. */
static bool same_user_file(void *user, TfpSettingsFile which, const char *suffix) {
  static char one[4096], other[4096];
  char path[MAX_PATH + 32], copy[MAX_PATH + 64];
  (void)user;
  if (!user_file_path(path, sizeof path, which, false)) return false;
  snprintf(copy, sizeof copy, "%s%s", path, suffix);
  /* Read while another program has either file open, for writing too: a sharing violation would answer "not the same". */
  const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
  HANDLE a = CreateFileA(path, GENERIC_READ, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  HANDLE b = a == INVALID_HANDLE_VALUE ? a : CreateFileA(copy, GENERIC_READ, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  LARGE_INTEGER size_a, size_b;
  bool same = b != INVALID_HANDLE_VALUE && GetFileSizeEx(a, &size_a) && GetFileSizeEx(b, &size_b) && size_a.QuadPart == size_b.QuadPart;
  for (LONGLONG left = same ? size_a.QuadPart : 0; same && left > 0;) {
    DWORD got_a = 0, got_b = 0;
    same = ReadFile(a, one, sizeof one, &got_a, NULL) && ReadFile(b, other, sizeof other, &got_b, NULL) && got_a && got_a == got_b && !memcmp(one, other, got_a);
    left -= got_a;
  }
  if (b != INVALID_HANDLE_VALUE) CloseHandle(b);
  if (a != INVALID_HANDLE_VALUE) CloseHandle(a);
  return same;
}
#endif

static uint64_t say_lines; /* round 28: lines said, for the Perf line */
static void say(const char *format, ...) {
  char line[700]; /* TFP_LOG_LINE (src/trace_row.h): what is longer is cut; tests/trace_row_test.c holds the Trace row under it */
  say_lines++;
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof line, format, args);
  va_end(args);
  hf->log(owner, "%s", line);
}
#ifdef TFP_FEEL
typedef uint64_t (*TfpStartAbility)(void *, uint32_t, uint32_t, uint32_t, float, uint64_t, uint64_t);
static TfpStartAbility start_ability_original;

static uint64_t start_ability(void *manager, uint32_t entity, uint32_t ability, uint32_t mode, float speed, uint64_t s6, uint64_t s7) {
  const uint64_t result = start_ability_original(manager, entity, ability, mode, speed, s6, s7);
  /* The game starts these two firearm bashes on the avatar, regardless
   * of the key or controller binding that requested the strike. */
  if (mode == 1 && (ability == 81 || ability == 82) && GetCurrentThreadId() == tick_thread &&
      !InterlockedCompareExchange(&closing, 0, 0)) {
    const uint64_t now = GetTickCount64();
    if (tfp_arm_drive_native_melee(entity, now) && hand_trace)
      say("HandAbility: tick=%llu entity=%u ability=%u mode=%u", (unsigned long long)now, entity, ability, mode);
  }
  return result;
}
#endif
/* ---- round 57: start-up breadcrumbs (src/start_trace.h, docs/design/START-TRACE.md) ---------------------------------
 * start-progress.txt in the mod's own user folder (the settings' folder, %LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson,
 * which HellForge redirects under Documents\HellForge\userdata; never the game folder). */
static TfpStartTrace start_trace;
static bool start_path(char *path, size_t size, bool make_folders, const char *suffix) {
  char base[MAX_PATH];
  static const char *const folders[] = {"Goose", "Goose\\HellForge", "Goose\\HellForge\\TrueFirstPerson"};
  DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
  if (!n || n >= sizeof base) return false;
  for (size_t i = 0; make_folders && i < sizeof folders / sizeof *folders; i++) {
    snprintf(path, size, "%s\\%s", base, folders[i]);
    CreateDirectoryA(path, NULL);
  }
  return (size_t)snprintf(path, size, "%s\\%s\\" TFP_START_FILE "%s", base, folders[2], suffix) < size;
}
static size_t start_read(void *u, char *text, size_t size) {
  char path[MAX_PATH + 64];
  DWORD got = 0, total = 0;
  (void)u;
  if (!start_path(path, sizeof path, false, "")) return 0;
  HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE) return 0;
  while (total < size && ReadFile(file, text + total, (DWORD)(size - total), &got, NULL) && got) total += got;
  CloseHandle(file);
  return total;
}
static bool start_rewrite(void *u, const char *text, size_t length) {
  char path[MAX_PATH + 64], temp[MAX_PATH + 64];
  DWORD put = 0;
  (void)u;
  if (!start_path(path, sizeof path, true, "") || !start_path(temp, sizeof temp, false, ".new")) return false;
  HANDLE file = CreateFileA(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE) return false;
  bool ok = WriteFile(file, text, (DWORD)length, &put, NULL) && put == length && FlushFileBuffers(file);
  CloseHandle(file);
  if (ok) ok = MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
  if (!ok) DeleteFileA(temp);
  return ok;
}
/* One line at the end of the file; FlushFileBuffers when asked (each begin), so the marker is on the disk before the step. */
static bool start_append(void *u, const char *line, size_t length, bool flush) {
  char path[MAX_PATH + 64];
  DWORD put = 0;
  (void)u;
  if (!start_path(path, sizeof path, false, "")) return false;
  HANDLE file = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE) return false;
  bool ok = WriteFile(file, line, (DWORD)length, &put, NULL) && put == length && (!flush || FlushFileBuffers(file));
  CloseHandle(file);
  return ok;
}
static void start_say(void *u, const char *line) { (void)u; say("%s", line); }
/* At init: what the last start left decides this start's skips. The record belongs to this copy of the DLL (its size and time). */
#ifdef TFP_FEEL
static TfpSandbox sandbox; /* round 58 (src/sandbox_env.h): asked once, before the trace opens */
#endif
static void start_trace_open(void) {
  TfpStartIo io = {NULL, start_read, start_rewrite, start_append, start_say, NULL};
#ifdef TFP_FEEL
  /* A sandboxed session whose settings' folder takes no file: the start-up record is kept in memory, nothing is skipped. */
  if (!sandbox.checked) tfp_sandbox_check(&sandbox, tfp_win_sandbox_io());
  if (sandbox.saves_off) io.no_writes = "the sandbox refuses the settings' folder";
#endif
  char build[64] = TFP_VIEW_VERSION, dll[MAX_PATH];
  HMODULE self = NULL;
  WIN32_FILE_ATTRIBUTE_DATA data;
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(void *)start_trace_open, &self)
      && GetModuleFileNameA(self, dll, sizeof dll) && GetFileAttributesExA(dll, GetFileExInfoStandard, &data))
    snprintf(build, sizeof build, "%s-%lx-%08lx%08lx", TFP_VIEW_VERSION, (unsigned long)data.nFileSizeLow,
             (unsigned long)data.ftLastWriteTime.dwHighDateTime, (unsigned long)data.ftLastWriteTime.dwLowDateTime);
  tfp_start_trace_open(&start_trace, &io, build);
  tfp_start_bind(&start_trace);
}
static bool start_step(TfpStartStep step) { return tfp_start_trace_begin(&start_trace, step); }
static void start_done(TfpStartStep step) { tfp_start_trace_done(&start_trace, step); }
static void refuse(const char *why) {
  stage = REFUSED;
  say("Refused: %s. True First Person stays off for this session.", why);
  tfp_start_trace_end(&start_trace, false); /* a refusal is no stop: nothing is skipped for it next time */
}

/* ---- load-time checks ---------------------------------------------------------------------------- */
static bool image_is(uint64_t base, uint32_t stamp, uint32_t size) {
  uint8_t dos[64], nt[0x58];
  uint32_t pe, found_stamp, found_size;
  if (!tfp_win_read(base, dos, sizeof dos) || dos[0] != 'M' || dos[1] != 'Z') return false;
  memcpy(&pe, dos + 0x3c, 4);
  if (pe > 0x1000 || !tfp_win_read(base + pe, nt, sizeof nt) || memcmp(nt, "PE\0\0", 4)) return false;
  memcpy(&found_stamp, nt + 8, 4);
  memcpy(&found_size, nt + 0x50, 4);
  return found_stamp == stamp && found_size == size;
}
static bool conflicting_mod(void) {
  if (hf->size < offsetof(HfApi, mods) + sizeof hf->mods || !hf->mods) return false;
  for (uint32_t i = 0; i < 4096; i++) {
    HfModInfo info;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    if (!hf->mods(owner, i, &info)) break;
    if (info.id && !strcmp(info.id, TFP_CONFLICT_ID) && info.loaded) return true;
  }
  return false;
}
/* 1 equal, 0 different, -1 unreadable; *hooked: the code in memory now differs from the code before HellForge's hooks. */
static int pin_state(uint64_t at, const char *hex, bool *hooked) {
  uint8_t want[64], original[64], live[64];
  size_t n = strlen(hex) / 2;
  if (n > sizeof want) n = sizeof want;
  for (size_t i = 0; i < n; i++) {
    unsigned byte = 0;
    sscanf(hex + i * 2, "%2x", &byte);
    want[i] = (uint8_t)byte;
  }
  if (hf->read_code((uintptr_t)at, original, n) != 0) return -1;
  if (hf->read((uintptr_t)at, live, n) == 0 && memcmp(live, original, n)) *hooked = true;
  return !memcmp(original, want, n);
}
/* Every code pin of src/profile.h and src/native_contract.h, compared through hf->read_code.
 * 1: all equal and unhooked; 0: refused (said why); -1: some are not readable yet. */
static int check_pins(bool report) {
  unsigned ok = 0, bad = 0, unread = 0, foreign = 0;
  char first_bad[96] = "", first_hooked[96] = "";
  for (size_t i = 0; i < FP_WITNESS_COUNT + FP_NATIVE_SITE_COUNT; i++) {
    bool exe = i >= FP_WITNESS_COUNT && fp_native_sites[i - FP_WITNESS_COUNT].exe;
    const char *name = i < FP_WITNESS_COUNT ? fp_witnesses[i].name : fp_native_sites[i - FP_WITNESS_COUNT].name;
    uint32_t rva = i < FP_WITNESS_COUNT ? fp_witnesses[i].rva : fp_native_sites[i - FP_WITNESS_COUNT].rva;
    const char *hex = i < FP_WITNESS_COUNT ? fp_witnesses[i].hex : fp_native_sites[i - FP_WITNESS_COUNT].hex;
    bool hooked = false;
    int state = pin_state((exe ? tfp_win_exe() : tfp_win_game()) + rva, hex, &hooked);
    if (state < 0) unread++;
    else if (!state) { if (!bad++) snprintf(first_bad, sizeof first_bad, "%s (%s+%#x)", name, exe ? "exe" : "game", (unsigned)rva); }
    else ok++;
    if (hooked && !foreign++) snprintf(first_hooked, sizeof first_hooked, "%s (%s+%#x)", name, exe ? "exe" : "game", (unsigned)rva);
  }
  if (bad) {
    say("Pins: %u ok, %u mismatched, %u unreadable; first mismatch %s", ok, bad, unread, first_bad);
    refuse("a code pin of build 25480438 does not match this game");
    return 0;
  }
  if (foreign) {
    say("Pins: %u ok, %u of them hooked by another mod; first %s", ok, foreign, first_hooked);
    refuse("another mod hooks a function this mod pins (the session's hooks.tsv names it); the two cannot run together");
    return 0;
  }
  if (unread) return -1;
  if (report) say("Pins: %u ok, 0 mismatched, 0 unreadable (read as the code was before any hook)", ok);
  return 1;
}

static void measure_reads(void) { /* docs/wiring/WIRING-INVENTORY.md section 4: the helpers read many times per hook call */
  LARGE_INTEGER f, a, b;
  uint64_t value = 0;
  if (!QueryPerformanceFrequency(&f) || !QueryPerformanceCounter(&a)) return;
  for (int i = 0; i < 2000; i++) tfp_win_read(tfp_win_game() + FP_CAMERA, &value, sizeof value);
  QueryPerformanceCounter(&b);
  say("Reads: %.2f microseconds per guarded 8-byte read (2000 reads)", (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)f.QuadPart / 2000.0);
}

#ifdef TFP_FEEL
/* The aim button from the engine, as retail reads it (src/wire_mouse.h). Called inside the tick's eng_temp scope. */
#include "wire_mouse.h"
static bool mouse_engine_ready(void *u) { (void)u; return eng_ready(); }
static uint64_t mouse_engine_function(void *u, const char *path) { (void)u; return (uint64_t)eng_cfunction(path); }
static uint64_t mouse_exe_base(void *u) { (void)u; return tfp_win_exe(); }
static uint64_t mouse_engine_generation(void *u) { (void)u; return eng_state_generation(); }
static bool mouse_number(EngRef *value, bool *has, double *out) {
  *has = eng_type(*value) == 3 /* LUA_TNUMBER */ && eng_tonumber(*value, out);
  eng_unref(value);
  return true;
}
static bool mouse_engine_index(void *u, const char *path, const char *name, bool *has, double *index) {
  EngRef value = 0;
  (void)u;
  return eng_call(path, "s>r", name, &value) && mouse_number(&value, has, index);
}
static bool mouse_engine_button(void *u, double index, bool *has, double *level) {
  EngRef value = 0;
  (void)u;
  return eng_call("Mouse.button", "n>r", index, &value) && mouse_number(&value, has, level);
}
static const TfpWireMouseHost mouse_engine = {NULL, mouse_engine_ready, mouse_engine_function, mouse_exe_base, mouse_engine_index,
                                              mouse_engine_button, mouse_engine_generation, NULL};
#endif

#ifdef TFP_FEEL
/* The aim button once more as the engine's script update begins (src/wire_action.h): the game's own input is
 * newer there than in the tick. Runs inside lua_pcall's hook, so: the tick's thread only, never inside the tick
 * (its own engine calls pass through the same hook), Windows' level only, and at most a few times a frame. */
static void aim_script_probe(void) {
  if (stage != RUNNING || GetCurrentThreadId() != tick_thread || InterlockedCompareExchange(&in_tick, 0, 0) ||
      InterlockedCompareExchange(&closing, 0, 0)) return;
  if (!tfp_wire_aim_due(&wire)) return;
  int right, middle;
  tfp_win_buttons(&right, &middle);
  tfp_wire_aim_probe(&wire, right, middle);
}
#endif

#ifdef TFP_FEEL
/* How far the eye moves when the native view comes back, and in which direction: the helper's own record of
 * the first native frames (read-only), a few frames after each return. Level and up are world axes. */
static void entry_note(void) {
  static bool was_leased;
  static int countdown;
  static float told[3];
  const bool leased = wire.log.has_lease;
  if (leased && !was_leased) countdown = 8;
  was_leased = leased;
  if (!countdown || --countdown) return;
  TfpCameraEntryTraceData trace;
  memset(&trace, 0, sizeof trace);
  if (!tfp_camera_entry_trace(&trace) || trace.count < 1 || trace.rows[0].frame != 0) return;
  /* Both points are in the world: the head camera's last eye, and the rig eye the camera becomes a child of on the
   * native view's first frame (the game's own argument there is within a few centimetres of that node). The camera
   * unit's own world matrix is not used: on the frames after the link it still holds a world-valued local position
   * under the rig's transform, which printed the player's distance from the world origin (9 to 36 m, until feel.22). */
  const TfpCameraEntryTraceRow *first = &trace.rows[0];
  if (!first->rig_known || !memcmp(told, first->head_world, sizeof told)) return; /* this return came from no head-camera frame: an old record */
  memcpy(told, first->head_world, sizeof told);
  const double x = first->rig_world[0] - first->head_world[0], y = first->rig_world[1] - first->head_world[1],
               z = first->rig_world[2] - first->head_world[2];
  say("Entry: the native view's eye was %.3f m (%.3f level, %+.3f up) from the head camera's last eye on its first frame; "
      "camera %s the rig on that frame",
      sqrt(x * x + y * y + z * z), sqrt(x * x + y * y), z, first->linked ? "linked to" : "not yet linked to");
}
#endif

#ifdef TFP_FEEL
/* The per-frame trace (docs/design/ACTION-CAMERA.md "Trace"): written for the 0.5 s after each State edge (the native
 * view entered or left, a hold begun or ended) and the six frames before it, from the camera helper's own record of
 * what it presented. Nothing outside those windows, nothing with trace_off.txt or without the lock.
 *   t            ms from the edge to the frame's camera call (negative: before it)
 *   kind         the game's top camera request on that frame
 *   eye_world    the eye as presented; step: its distance from the frame before
 *   wanted       the eye before the continuity correction; correction: the length of what is carried
 *   lease        the controller's native request record (0: none) when the line is written, pose_armed likewise
 *   entry_ease   the eased entry's progress (1: not easing)
 *   source       head (the head camera), native (the game's first-person camera), repeat (its last argument repeated)
 *   root, axes, looked, taken, quiet, tick: what the continuity was given and what it did (below)
 *   off_foot     1: a head-camera frame of a body that was not on foot (a native frame never says it)
 *   damped       1: the eye damping ran in this frame (src/camera_damp.h)
 *   damp         what the damping added to the true eye, in the world: wanted - damp is the head camera's own eye.
 *                With damped=0 it is a lag being let go. (Round 10, 2026-11-24: the wanted eye is written after the
 *                damping, so the lines could not say whether its 0.25 m limit came into force in a frame, nor give
 *                the head's own path for a change to the damping to be tried on.)
 *   view         which way the view pointed, a unit vector in the world (the head camera's forward; in a native frame
 *                the forward axis of the rig eye the camera hangs on). With the root's axes it says whether the root
 *                turned under a still view (a backwards dive) or with it (the mouse): what is carried goes round with
 *                the root either way (W), and nothing the continuity is given tells the two apart.
 *   sock         the weapon socket as the arm drive drew it in this frame less the game's own, along the view (m):
 *                under put-back the gun's depth error on screen; with arms=2, how far the written socket threw the
 *                eye the other way (the eye the game would have had is eye + sock * view). 0 with arms=0.
 *   arms         what the arm drive did at this frame's draw: 0 not driven (off, another camera, refused) or not
 *                known for the frame, 1 driven and the game's joint values put back after the draw, 2 driven and the
 *                written values left (arms_live_keep.txt), 3 driven in a hold or with the gun away (put back)
 *   eye_edge     1: the presented eye's step changed by 0.15 m or more in this frame; the camera helper opened this
 *                window itself, or kept it open (src/trace_edges.h)
 *   turn         round 24: the direction the frame was shown with (the forward axis of the rotation handed to the game,
 *                in the world; in the native view through the rig eye's axes), (0 0 0) where it was not known
 *   veil         round 19: how far the helmet veil moved the eye handed to the game in this frame, in the world
 *                (src/camera_helper.h tfp_camera_set_veil), or 0 where it moved nothing. eye_world is the eye before
 *                it, so the eye shown is eye_world + veil (round 18: up to 0.32 m forward at a leave of the native
 *                view, which no row said); round 26: also the veil's move being let out in the frames after it closes
 *   veil_head    round 26: in a frame the veil was open for, the head node from the eye before the veil: (ahead up), m
 *                along the level view and up (the veil moves the eye less where the head is below the view); else 0
 *   head_shown   round 44: in every head-camera frame of the lock, the head node from the eye shown (eye_world + veil):
 *                (ahead up), m; a negative ahead is the eye that far in front of the head. 0 in any other frame
 *   clear        round 44: how far src/camera_clear.h pushed the eye the frame was built on along the level view (m)
 * Round 49's fields are not on the row (it has no room: src/trace_row.h). They are on two lines written straight after
 * the row they belong to, each with that row's t=, tick= and kind=:
 * "Turn:", in every frame a direction is carried in:
 *   turn_carry   how far the direction shown (the row's turn) is off the game's own in this frame, degrees: the
 *                difference carried across a change of camera and eased out (src/camera_turn.h)
 *   turn_edge    only on the frame a change of camera began a carry: the degrees it began with (the player's own turn
 *                of that frame taken out), then the probe: game_turn, the game's own direction in the world; game_cam,
 *                where the game put its ordinary (kind 4) camera, in this frame at a leave of the native view, in the
 *                last ordinary frame at an entry ("-": not known); heading, the body root's forward axis as a compass
 *                angle, degrees (atan2(x, y)). Why the game's two cameras point apart is not known; this is what a
 *                cause can be read from
 * "Held:", for a row that has either:
 *   hold         only in a head-camera frame whose eye a swap holds: the held difference, the eye from the head
 *                camera's own in the body root's frame (m): the held native eye, its glide to the incoming weapon's
 *                eye, or its release
 *   dive         only where it is 1: the body is in a dive (the motion runtime's action, or without its sample the
 *                avatar's own flags: round 55), as the camera helper was told (in the Stable style THE CATCH is held
 *                on there, src/camera_damp.h)
 * A window is also opened when the body's action changes (src/trace_edges.h); such a window has no State line before
 * it, and "t=" starts again in it. So does one the eye opens itself (eye_edge), unless a window was open. */
static void trace_note(void) {
  static TfpTraceEdges edges;
  /* The body's action, where the motion runtime samples it: a change of it opens a window too (src/trace_edges.h). */
  const TfpMotionRuntime *motion = tfp_wire_motion_runtime(&wire);
  const int action = motion && motion->state.phase == TFP_MOTION_PHASE_ACTIVE && motion->state.action != TFP_ACT_NONE ? (int)motion->state.action : -1;
  const unsigned edge = tfp_trace_edges_step(&edges, wire.log.has_lease, wire.controller.holding, action);
  if ((edge & TFP_TRACE_EDGE_EVENT) && lock_wanted) tfp_camera_continuity_event(); /* a lease or a hold begun or ended: the rig may be re-seated */
  /* Round 49: the body in a dive, for the camera helper (src/camera_helper.h tfp_camera_set_dive). Round 55: where the
   * motion runtime has no sample (it is idle without a controller lease: a dive in the head camera, the gun out of the
   * hands, was never told, and no kind-4 row said dive=1), from the avatar's own flags in the player snapshot
   * (src/action_select.h tfp_action_flags_dive). */
  bool diving = action == (int)TFP_ACT_DIVE;
  if (lock_wanted && action < 0) {
    TfpOpsSnapshot snapshot;
    TfpOpsText why = {false, ""};
    diving = tfp_ops_player_snapshot(&wire.ops, &snapshot, &why) == TFP_OPS_TRUE && tfp_action_flags_dive(snapshot.flags, sizeof snapshot.flags);
  }
  tfp_camera_set_dive(lock_wanted && diving);
  /* Round 24: the native view left because its request or firearm changed (a backpack picked up): the next entry may
   * hold the eye until the rig has settled (THE SETTLE). On the leave only. */
  static bool had_lease;
  if (had_lease && !wire.log.has_lease && lock_wanted && strstr(wire.controller.wait_reason, "Native camera request or firearm changed")) tfp_camera_settle_arm();
  had_lease = wire.log.has_lease;
  if (!lock_wanted || !trace_wanted) return;
  { /* What the arm drive drew in the frame just presented: its draw came after that frame's camera call and before this
     * tick. Said before the rows are read, once for each draw the drive saw. */
    static uint64_t draws;
    TfpArmDriveStats arms;
    tfp_arm_drive_stats(&arms);
    if (arms.draw.count != draws) draws = arms.draw.count, tfp_camera_trace_draw(arms.draw.sock_m, arms.draw.mode);
  }
  if (edge & TFP_TRACE_EDGE_WINDOW) tfp_camera_trace_edge();
  TfpCameraTraceRow rows[48];
  const uint32_t count = tfp_camera_trace_read(rows, 48);
  if (!count) return;
  TfpPoseHoldProbe pose;
  memset(&pose, 0, sizeof pose);
  tfp_pose_hold_probe(&pose);
  const unsigned long long lease = wire.controller.lease ? (unsigned long long)wire.controller.lease->request : 0;
  for (uint32_t i = 0; i < count; i++) {
    const TfpCameraTraceRow *r = &rows[i];
    /* root: the body root the eye was measured against, axes: its three axis rows (the soak of 2026-11-22 on feel.59:
     * a root whose axes turned 0.26 rad in one frame carried the eye 0.18 m, and the lines could not say so); looked:
     * jumps within the camera were looked for; taken:
     * what the continuity did with the frame (jump, edge: taken up; root: the root alone re-seated, nothing taken
     * up; restart; start: it began from nothing in this frame). Without the root a jump of the root cannot be told
     * from a jump of the eye in these lines. quiet: full aim, nothing is taken up. tick: the frame's time on the
     * helper's clock (ms). With these the line holds all the continuity was given, and tools/harness/replay.py can
     * run it again frame for frame (the soaks of 2026-11-22 on feel.59: without the time across edges, full aim and
     * the starts, and with places to 0.1 mm, 29 of 3447 frames could not be replayed: two decisions that fell
     * within the rounding). */
    /* The text is src/trace_row.h's (its length is tested there). Round 49's fields are not on the row, which has no
     * room for them (701 to 706 characters on a dive + swap's edge row, of the 699 a line holds): Turn and Held follow
     * the row they belong to, with its t=, tick= and kind=. */
    char line[TFP_LOG_LINE];
    tfp_trace_row_text(line, sizeof line, r, lease, pose.armed != 0);
    say("%s", line);
    if (tfp_trace_turn_text(line, sizeof line, r) > 0) say("%s", line);
    if (tfp_trace_held_text(line, sizeof line, r) > 0) say("%s", line);
    if (r->uphill_prime || r->uphill_start || r->uphill_pursuit || r->uphill_m != 0)
      say("Uphill: tick=%.3f offset=%+.5f start=%d pursuing=%d prime=%d",
          r->tick, (double)r->uphill_m, r->uphill_start, r->uphill_pursuit, r->uphill_prime);
    if (r->swap_head_known)
      say("Swap clear: tick=%.3f head=(%.5f %.5f %.5f) aimed=%d",
          r->tick, (double)r->swap_head[0], (double)r->swap_head[1], (double)r->swap_head[2], r->swap_aimed);
    if (r->swap_lead > 0)
      say("Swap lead: tick=%.3f shift=%.5f", r->tick, (double)r->swap_lead);
    if (r->swap_projected)
      say("Swap floor: tick=%.3f ahead=%.5f", r->tick, (double)r->swap_floor);
  }
}
#endif

#ifdef TFP_FEEL
/* ---- the orphaned native frames (0.6.0-feel.26; src/wire_action.h, src/camera_helper.h tfp_camera_set_orphan) ----
 * A stim: the game keeps its first-person request for about 0.85 s after the exit was asked for, with the gun on
 * the body and the rig's eye at the body's head. Each tick, after the controller decided: the camera helper is told
 * while that lasts (it presents the head camera's eye in those frames), and one line is written when it is over.
 * Nothing is read and nothing is said with the camera lock off, or outside the controller's wait for an exit.
 *   frames       frames presented at the head's eye (camera calls, not ticks)
 *   rig eye      how far behind that eye the game's own eye was at most, along the level view direction
 *   head hidden  1: head visibility was hiding rows on every tick of the window
 *   why          what the exit waited for; then, when there were any, the frames that could not be presented so */
static bool lock_view_now(void) { return lock_wanted && tfp_locked_view_camera_lock(&wire); }
static void orphan_note(void) {
  static bool was;
  static unsigned ticks, hidden;
  static TfpCameraOrphanStats start;
  static float behind;
  static char why[200];
  const bool on = lock_view_now() && tfp_wire_orphan(&wire);
  if (on != was) {
    tfp_camera_set_orphan(on);
    tfp_camera_continuity_event();
    if (trace_wanted) tfp_camera_trace_edge();
  }
  TfpCameraOrphanStats now;
  if (on || was) tfp_camera_orphan_stats(&now);
  if (on && !was) {
    start = now, ticks = hidden = 0, behind = 0;
    const char *label = wire.controller.label, *reason = strstr(label, "Waiting for the held native request: ");
    snprintf(why, sizeof why, "%s", reason ? reason + strlen("Waiting for the held native request: ") : label);
  }
  if (on) {
    ticks++;
    if (tfp_wire_engine_head_hidden(&wire) > 0) hidden++;
    if (now.frames != start.frames && now.behind_m > behind) behind = now.behind_m;
  }
  if (!on && was) {
    char extra[160] = "";
    if (now.frames != start.frames && now.behind_m > behind) behind = now.behind_m;
    if (now.refused != start.refused)
      snprintf(extra, sizeof extra, "; +%llu frames followed the rig's eye (the head or the rig's eye was not proven)", (unsigned long long)(now.refused - start.refused));
    say("Orphan: kind=6 frames=+%llu eye held at the head (rig eye %.3f m behind), head hidden=%d, why=%s%s%s", (unsigned long long)(now.frames - start.frames),
        (double)behind, (int)(ticks && hidden == ticks), why[0] ? why : "-", extra,
        ticks && hidden != ticks ? hidden ? "; head visibility was not hiding on every tick" : "; head visibility hid nothing" : "");
  }
  was = on;
}
#endif

#ifdef TFP_FEEL
/* ---- the "Head:" line (src/head_log.h; docs/design/specs/2026-11-24-helmet-in-view.md) ----------------------------
 * Each tick, after the runtime's update: what head visibility owns of the head, torso and shoulders when that
 * changes, meshes it had seen hidden and found drawn again, meshes it leaves drawn, and its stopping or starting
 * while the view is on, and the veil's counts. Reads the module's own counts; the one thing it sets is the camera
 * helper's veil (round 14): armed while the module is active, closed by the update that switched the body off. */
static bool head_draw_probe_on, head_draw_hide_on;
static bool swap_sleeves_on;
static float prepared_return_collar;
static TfpHeadSleeveMask swap_sleeves;
static unsigned sleeve_draws, sleeve_writes, sleeve_restores, swap_weapon_writes;
static const char *sleeve_refusal;
static bool swap_sleeves_pending(void) { return swap_sleeves.count != 0; }
static void restore_swap_sleeves(void) {
  if (swap_sleeves.count)
    sleeve_restores += tfp_wire_engine_swap_sleeves_end(&wire, tfp_win_engine_set_camera_mesh, &swap_sleeves);
}
static bool swap_exit_supported;
typedef struct HeadDrawSample {
  uint64_t leave, sampled_at;
  unsigned frame;
  bool prepare;
  TfpHeadRenderWatch rows;
} HeadDrawSample;
static HeadDrawSample head_draw_samples[8];
static unsigned head_draw_count;

typedef struct DrawViewSample {
  uint64_t frame, world, camera;
  double tick;
  float eye[3], fov, crouch;
} DrawViewSample;
static DrawViewSample draw_view_samples[16];
static unsigned draw_view_count;
static bool draw_entry_enabled = true;

static void draw_view_sample(uint64_t world, uint64_t camera) {
  static uint64_t frame;
  static LARGE_INTEGER frequency;
  ++frame;
  if (!wire.controller.enabled || !camera || !world || draw_view_count >= sizeof draw_view_samples / sizeof *draw_view_samples)
    return;
  uint64_t context, active, camera_world, worlds;
  uint32_t nodes;
  struct CameraFields { uint64_t graph; uint32_t node; uint8_t reserved[16]; float fov; } fields;
  _Static_assert(sizeof(struct CameraFields) == 32, "camera fields");
  TfpGraftMatrix matrix;
  /* The active game camera and its scene node, after evaluation. The
   * lens field is the one read by the camera getter (fov_helper.c). */
  if (!tfp_win_read(tfp_win_game() + FP_CAMERA, &context, 8) || !context ||
      !tfp_win_read(context, &active, 8) || active != camera ||
      !tfp_win_read(context + 0x180, &camera_world, 8) || camera_world != world ||
      !tfp_win_read(camera + 0x18, &fields, sizeof fields) || fields.graph < 65536 ||
      !tfp_win_read(fields.graph + 0x10, &nodes, 4) || nodes > 512 || fields.node >= nodes ||
      !tfp_win_read(fields.graph + 0x28, &worlds, 8) || worlds < 65536 ||
      !tfp_win_read(worlds + 64 * (uint64_t)fields.node, &matrix, sizeof matrix) ||
      !tfp_graft_rigid(&matrix) || !isfinite(fields.fov) || fields.fov <= 0 || fields.fov >= 3.141593f)
    return;
  if (!frequency.QuadPart && !QueryPerformanceFrequency(&frequency)) return;
  const double tick = 1000.0 * (double)perf_qpc() / (double)frequency.QuadPart;
  DrawViewSample *sample = &draw_view_samples[draw_view_count++];
  *sample = (DrawViewSample){.frame=frame, .world=world, .camera=camera, .tick=tick, .fov=fields.fov};
  sample->crouch = tfp_arm_drive_crouch_draw_angle();
  memcpy(sample->eye, matrix.values + 12, sizeof sample->eye);
}

static void draw_view_note(void) {
  if (hand_trace) {
    static unsigned reported[6];
    unsigned total[6];
    tfp_render_slot_render_camera_totals(total);
    if (memcmp(total, reported, sizeof total)) {
      say("RenderCameraCarry: offered=%u consumed=%u restored=%u different=%u faults=%u busy=%u",
          total[0],total[1],total[2],total[3],total[4],total[5]);
      memcpy(reported, total, sizeof total);
    }
  }
  if (hand_trace && draw_entry_enabled) {
    static unsigned reported;
    unsigned held, restored;
    tfp_render_slot_camera_entry_totals(&held, &restored);
    if (held != reported) {
      say("DrawEntry: held=%u restored=%u", held, restored);
      reported = held;
    }
  }
  if (head_draw_probe_on) {
    static unsigned last_held, last_restored;
    unsigned held, restored;
    tfp_render_slot_swap_exit_totals(&held, &restored);
    if (held != last_held || restored != last_restored) {
      say("SwapExit: held=%u restored=%u", held, restored);
      last_held = held;
      last_restored = restored;
    }
  }
  for (unsigned i = 0; i < draw_view_count; ++i) {
    const DrawViewSample *sample = &draw_view_samples[i];
    say("DrawView: frame=%llu tick=%.3f world=%llx camera=%llx eye=(%.5f %.5f %.5f) fov=%.6f",
        (unsigned long long)sample->frame, sample->tick, (unsigned long long)sample->world, (unsigned long long)sample->camera,
        (double)sample->eye[0], (double)sample->eye[1], (double)sample->eye[2], (double)sample->fov);
    if (sample->crouch > 0)
      say("CrouchDraw: frame=%llu angle=%.3f", (unsigned long long)sample->frame, (double)sample->crouch);
  }
  draw_view_count = 0;
}

static float return_collar_metres(uint64_t world) {
  return lock_view_now() ? tfp_wire_engine_return_collar(&wire, world, GetTickCount64()) : 0;
}
static void collar_scene(uint64_t world) {
  const float metres = return_collar_metres(world);
  const bool allow_hip = wire.controller.enabled && lock_view_now();
  const unsigned held = tfp_arm_drive_collar_scene(world, metres, allow_hip);
  if (hand_trace && metres > 0) say("Return collar scene: mm=%.2f held=%u", (double)(1000.f * metres), held);
  if (hand_trace && !(metres > 0) && held) say("Native hip collar scene: held=%u", held);
}
static uint32_t head_draw_sample(uint64_t world, bool prepare) {
  static uint64_t held_world;
  static uint32_t held_body;
  static unsigned preparations;
  uint32_t armor_body = 0;
  if (swap_sleeves_on) {
    if (prepare) restore_swap_sleeves();
    if (!swap_sleeves.count) {
      const uint32_t body = tfp_camera_lock_eye_held_body();
      const bool scoped_exit = body && body == tfp_camera_scope_exit_body();
      bool held_swap;
      sleeve_refusal = tfp_wire_engine_swap_sleeves_begin(&wire, body, world, scoped_exit,
                                                         tfp_win_engine_set_camera_mesh, &swap_sleeves, &held_swap);
      if (swap_sleeves.count) {
        ++sleeve_draws;
        sleeve_writes += swap_sleeves.count;
        swap_weapon_writes += swap_sleeves.weapon_count;
      }
      if (prepare) {
        /* The game can show the head armor again before the first local holster draw.
         * The transition snapshot identifies that draw even on outfits without separate sleeves. */
        if (!held_swap || body != held_body || world != held_world) preparations = 0;
        held_body = held_swap ? body : 0;
        held_world = world;
        if (held_swap && preparations < 2) {
          ++preparations;
          armor_body = body;
        }
      }
    }
  }
  if (prepare && swap_exit_supported) {
    prepared_return_collar = return_collar_metres(world);
    tfp_arm_drive_set_return_drop(prepared_return_collar);
  }
  const uint32_t swap_body = tfp_camera_swap_exit_body();
  if (!swap_body && !armor_body && !head_draw_probe_on) return 0;
  static uint64_t leave;
  static unsigned shown;
  if (head_draw_probe_on) {
    TfpCameraVeilStats stats;
    tfp_camera_veil_stats(&stats);
    if (leave != stats.leaves) { leave = stats.leaves; shown = 0; }
  }
  const bool probing = head_draw_probe_on && leave && shown < 3;
  if (!probing && !swap_body && !armor_body) return 0;
  const uint32_t body = swap_body ? swap_body : armor_body;
  const uint32_t watched_body = body ? body : tfp_camera_lock_eye_held_body();
  TfpHeadRenderWatch rows = {0};
  if (watched_body) {
    const TfpHeadRenderHide hide = prepare && (swap_body || armor_body || (head_draw_hide_on && shown < 2))
        ? tfp_win_engine_hide_camera_mesh : NULL;
    tfp_wire_engine_head_render_watch(&wire, watched_body, world, hide, &rows);
  }
  if (head_draw_probe_on && watched_body && head_draw_count < sizeof head_draw_samples/sizeof head_draw_samples[0]) {
    HeadDrawSample *sample = &head_draw_samples[head_draw_count++];
    *sample = (HeadDrawSample){.leave=leave, .sampled_at=GetTickCount64(), .frame=shown+1, .prepare=prepare, .rows=rows};
  }
  if (head_draw_probe_on && !prepare) ++shown;
  return rows.covered ? swap_body : 0;
}
static void head_note(void) {
  static TfpHeadLog seen;
  TfpHeadTick tick;
  char text[800];
  if (swap_sleeves_on) restore_swap_sleeves();
  if (hand_trace && prepared_return_collar > 0)
    say("Return collar prepare: mm=%.2f held=%u", (double)(1000.f * prepared_return_collar), tfp_arm_drive_collar_held());
  prepared_return_collar = 0;
  if (swap_sleeves_on && hand_trace) {
    static unsigned reported;
    static const char *last_refusal;
    if (sleeve_refusal && sleeve_refusal != last_refusal) say("Swap sleeves refused: %s", sleeve_refusal);
    last_refusal = sleeve_refusal;
    if (reported != sleeve_draws) {
      reported = sleeve_draws;
      say("Swap sleeves: draws=%u hidden=%u restored=%u weapon=%u", sleeve_draws, sleeve_writes, sleeve_restores,
          swap_weapon_writes);
    }
  }
  for (unsigned i = 0; i < head_draw_count; ++i) {
    const HeadDrawSample *sample = &head_draw_samples[i];
    const TfpHeadRenderWatch *rows = &sample->rows;
    say("Head draw: leave=%llu frame=%u point=%s at=%llu checked=%u refused=%u visible=%u head=%u torso=%u shoulders=%u hidden=%u acquired=%u covered=%u",
        (unsigned long long)sample->leave, sample->frame, sample->prepare ? "prepare" : "draw", (unsigned long long)sample->sampled_at,
        rows->checked, rows->refused, rows->visible, rows->head, rows->torso, rows->shoulders, rows->hidden, rows->acquired, (unsigned)rows->covered);
  }
  head_draw_count = 0;
  if (!tfp_wire_engine_head_tick(&wire, &tick)) { tfp_camera_veil_from_head(NULL); return; }
  tick.view = wire.controller.enabled;
  tick.now_ms = (double)GetTickCount64(); /* round 24: how long hiding was let go */
  /* Round 14, the veil (src/camera_helper.h tfp_camera_veil_from_head): this tick's update closes the one a leave
   * opened once it found the body drawn again and left none of it drawn; it stays armed while the module is active. */
  /* Round 26: the field of view the veil judges "the head below the view" with: the wider of the game's and the one
   * shown (the lock off: shown is 0), the widest of the last two seconds (a swap from full aim widens it after the leave). */
  static float fov_widest; static double fov_at;
  TfpFovLockStats fov; tfp_fov_lock_stats(&fov);
  const float fov_now = fmaxf(isfinite(fov.game_radians) ? fov.game_radians : 0, isfinite(fov.shown_radians) ? fov.shown_radians : 0);
  if (fov_now >= fov_widest || tick.now_ms-fov_at > 2000) fov_widest = fov_now, fov_at = tick.now_ms;
  tfp_camera_set_veil_fov(fov_widest);
  tfp_camera_veil_from_head(&tick);
  TfpCameraVeilStats veil;
  tfp_camera_veil_stats(&veil);
  tick.veil_leaves = veil.leaves, tick.veil_frames = veil.frames, tick.veil_moved = veil.moved, tick.veil_behind = veil.behind;
  tick.veil_largest_m = veil.largest_m, tick.veil_second = veil.second; /* round 19 */
  tick.veil_under = veil.under, tick.veil_far = veil.too_far; /* round 26 */
  if (tfp_head_log_step(&seen, &tick, text, sizeof text)) say("%s", text);
}
/* ---- the "Warp:" line (round 22; src/wire_warp.h, docs/design/specs/2026-11-24-warp-pack-glow.md) ----------------- */
static TfpWarp warp;
static bool warp_hide; /* warp_hide.txt beside the DLL: the stops are on (off by default until a game run has proven them) */
static void warp_say(const char *line) { say("%s", line); }
static void warp_note(void) {
  TfpHeadTick tick;
  const bool owns = wire.controller.enabled && tfp_wire_engine_head_tick(&wire, &tick) && tick.active;
  tfp_wire_warp_tick(&wire, &warp, owns, warp_hide, (double)GetTickCount64() / 1000.0, warp_say);
}
#endif

#ifdef TFP_FEEL
/* ---- the action hold (the Weapon put-away option): the binder's two hooks (src/wire.h TfpWireHold) ----------------
 * Each tick, after the controller decided. The pose helper tolerates an action from the moment a lease runs
 * (armed), not only once the controller holds: HellForge runs this tick before the game's update, so the game's
 * first rig write of an action comes before the tick that sees the action. The arm drive is told both: "ready"
 * for the same reason (the action's first drawn frame must not cost its binding and entry alignment when the gun
 * has already left the rig), and the hold itself (the game's joint values go back after every draw there, as they do
 * in every driven frame since round 13; with arms_live_keep.txt only in a hold and with the gun away). */
static void hold_apply(TfpWire *w, bool armed, bool holding) {
  (void)w;
  tfp_pose_set_hold(armed || holding);
  tfp_arm_drive_set_hold_ready(armed || holding);
  tfp_arm_drive_set_hold(holding);
}
static void hold_probe(TfpWire *w, const TfpOpsHold *view, uint32_t weapon_unit, TfpWireHoldProbe *out) {
  TfpPoseHoldProbe pose;
  TfpArmDriveProbe rig;
  (void)w; (void)view;
  if (tfp_pose_hold_probe(&pose)) out->has_pose = true, out->pose_armed = pose.armed != 0, out->pose_error = pose.error, out->node5_calls = pose.node5_calls;
  tfp_arm_drive_probe(weapon_unit, &rig);
  if (!rig.proven) return;
  out->gun_parent = rig.gun_parent;
  out->has_camera = rig.has_camera, out->camera_parent_is_rig_eye = rig.camera_parent_is_rig_eye;
  out->has_eye = rig.has_eye, out->has_rig_eye = rig.has_rig_eye;
  for (int i = 0; i < 3; i++) out->eye[i] = rig.eye[i], out->rig_eye[i] = rig.rig_eye[i];
  out->camera_pitch = rig.camera_pitch;
}
/* The two hooks are there from the start (nothing calls them while the hold is off); the switch itself is option_hold's. */
static void hold_start(void) { /* after tfp_wire_init and tfp_wire_options_start, before on_enable */
  wire.hold.apply = hold_apply, wire.hold.probe = hold_probe;
  if (!hold_lease) { say("Hold: off: an action (weapon swap, grenade, stim) ends the native first-person view, as before the hold"); return; }
  say("Hold: on: while a lease runs, an action (weapon swap, grenade, stim) no longer ends the game's "
      "first-person camera request as long as that request is still the lease's own (kind 6, same record, same player, not a ragdoll, "
      "not seated, not full aim, no other camera owner); at most 4000 ms, then the exit as without the hold");
  say("Hold: the pose helper keeps its placement through an action; \"Hold:\" lines say what the rig and the camera do; %s",
      arms_live ? "the arm drive is on: while a lease runs it keeps its binding when the gun leaves the rig; the game's joint "
                  "values go back after every draw, in a hold as outside one"
                : "the arm drive is off, so the rig's arms are the game's own during a hold");
}

/* ---- the three live features' setters (src/wire_options.h) ----------------------------------------------
 * Called on the game thread only: once from start(), then from the tick when the answer changed, and never while
 * the controller holds a lease through an action or waits for a lease's native exit (tfp_wire_options_busy).
 *
 * The arm drive: only the flag. arms_tick, later in the same tick, does the rest with the discipline it has for
 * The toggle key (U): on, the render hook goes in (retried every 500 ms, refusals said once); off, the drive is switched off,
 * the game's joint values are put back here on the game thread, and only then the hook comes out. */
static bool arms_option; /* round 78: the option's own answer, under shake_try.txt's arms= (feel build) */
/* Round 80b (src/piece_drop.h): the arm pieces' collar nodes lowered at a wide field of view. The feel build's lever,
 * piece_drop_try.txt in the user's folder (read once a second), replaces the rule for the comparison: drop=CM (0: none),
 * sockets=all or N,N,... (rig nodes), pieces=N,N,... (the bound arm units, 0 based; none given: the rule's), fov=DEGREES
 * (the shown field of view instead of the user's). */
static int piece_try_mm = -1, piece_try_fov;
static bool crouch_try_off;
static uint64_t piece_try_sockets;
static unsigned piece_try_pieces;
static double shown_fov_degrees(void) {
  return piece_try_fov > 0 ? piece_try_fov : tfp_locked_view_fov_degrees(&wire);
}
#ifdef TFP_FEEL
static void piece_try_poll(uint64_t now) {
  static uint64_t next;
  static char told[160] = "";
  if (now < next) return;
  next = now + 1000;
  char path[MAX_PATH + 32] = "", text[160] = "";
  if (!user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) return;
  char *slash = strrchr(path, '\\');
  if (!slash) return;
  strcpy(slash + 1, "piece_drop_try.txt");
  const size_t n = read_file(path, text, sizeof text - 1);
  text[n < sizeof text ? n : sizeof text - 1] = 0;
  for (char *c = text; *c; ++c) if (*c == '\r' || *c == '\n') *c = ' ';
  const char *d = strstr(text, "drop="), *s = strstr(text, "sockets="), *p = strstr(text, "pieces="), *f = strstr(text, "fov=");
  piece_try_mm = d ? (int)(atof(d + 5) * 10 + .5) : -1;
  if (piece_try_mm > 300) piece_try_mm = 300;
  piece_try_fov = f ? atoi(f + 4) : 0;
  crouch_try_off = strstr(text, "knee=off") != NULL;
  if (piece_try_fov && (piece_try_fov < 50 || piece_try_fov > 120)) piece_try_fov = 0;
  piece_try_sockets = 0, piece_try_pieces = 0;
  if (s) {
    if (!strncmp(s + 8, "all", 3)) piece_try_sockets = ~UINT64_C(0);
    else for (const char *c = s + 8; *c && *c != ' ';) {
      const long v = strtol(c, (char **)&c, 10);
      if (v >= 0 && v < 64) piece_try_sockets |= UINT64_C(1) << v;
      if (*c == ',') ++c; else break;
    }
  }
  if (p) for (const char *c = p + 7; *c && *c != ' ';) {
    const long v = strtol(c, (char **)&c, 10);
    if (v >= 0 && v < 16) piece_try_pieces |= 1u << v;
    if (*c == ',') ++c; else break;
  }
  if (strcmp(text, told)) {
    snprintf(told, sizeof told, "%s", text);
    say("Test: piece_drop_try.txt: \"%s\" (drop %.1f cm, -0.1: the rule's; sockets %016llx; pieces %x, 0: the rule's; field of view %d, 0: the user's)",
        text, piece_try_mm / 10.0, (unsigned long long)piece_try_sockets, piece_try_pieces, piece_try_fov);
  }
}
#endif
static bool shake_fire_off; /* round 78 lever (shake_try.txt fire=off): sustained fire does not hide the copy (the build before round 78) */
static bool plant_carry =
#ifdef TFP_FEEL
    true;
#else
    false;
#endif
static int shake_style = -1, shake_arms = -1; /* round 78 lever (shake_try.txt): -1 the user's, 0 off / Stable, 1 on / Bodycam */
static void option_arms(void *user, bool on) { (void)user; arms_option = on; arms_live = shake_arms >= 0 ? shake_arms == 1 : on; }
#ifdef TFP_FEEL
static bool plant_stationary, plant_skin_requested, vault_translation_trial;
/* Round 78 lever (feel build, a test): shake_try.txt in the user's folder (beside locked_view.json), read once a second:
 * words style=bodycam|stable|user and arms=on|off|user override the camera style and Animated arms live; fire=off: sustained
 * fire does not hide the arm copy (src/arm_weight.h tfp_arm_fire_step). plant=off restores the arm copy for comparisons.
 * plant_stationary=on requires ground speed near zero when learning planted carry.
 * plant_skin=off restores the previous presentation of planted arms.
 * plant_skin=raw skips the binding check for comparisons.
 * fitted_skin=off skips the skin copy for fitted grips.
 * fitted_release=legacy lets the previous fitted-wrist release rule run.
 * fitted_reload=baseline waits until the reload flag clears before reaching.
 * fitted_reload=trial drives the recovering arm from the three poses at the start of the reach.
 * fitted_reload=adaptive is the older name for the captured-chain trial.
 * cover_elbow=legacy uses the previous trigger-side cover blend.
 * fitted_skin=root keeps the previous fit frame for comparison.
 * redress_skin=off leaves body-mounted sleeves on the game's pose for comparisons.
 * vault_mount=off hands the full vault transition back to the game.
 * swap_camera=baseline disables the scope exit draw correction for comparisons.
 * low_hip_exit=baseline disables the low hip exit draw correction for comparisons.
 * low_glide=baseline disables the extended low holster glide for comparisons. */
static void shake_try_poll(uint64_t now) {
  static uint64_t next;
  static char told[96] = "";
  static bool scope_exit_baseline, low_hip_exit_baseline, low_glide_baseline, crouch_entry_baseline, crouch_damping_baseline;
  if (now < next) return;
  next = now + 1000;
  char path[MAX_PATH + 32] = "", text[96] = "";
  if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
    char *slash = strrchr(path, '\\');
    if (slash) {
      strcpy(slash + 1, "shake_try.txt");
      const size_t n = read_file(path, text, sizeof text - 1);
      text[n < sizeof text ? n : sizeof text - 1] = 0;
    }
  }
  shake_style = strstr(text, "style=bodycam") ? 1 : strstr(text, "style=stable") ? 0 : -1;
  shake_arms = strstr(text, "arms=on") ? 1 : strstr(text, "arms=off") ? 0 : -1;
  shake_fire_off = strstr(text, "fire=off") != NULL;
  plant_carry = strstr(text, "plant=off") == NULL;
  plant_stationary = strstr(text, "plant_stationary=on") != NULL;
  const bool raw_skin = strstr(text, "plant_skin=raw") != NULL;
  plant_skin_requested = strstr(text, "plant_skin=off") == NULL;
  const bool vault = strstr(text, "vault_mount=off") == NULL;
  tfp_arm_drive_set_vault_mount(vault, vault && vault_translation_trial);
  const bool baseline = strstr(text, "swap_camera=baseline") != NULL;
  if (baseline != scope_exit_baseline) {
    scope_exit_baseline = baseline;
    tfp_camera_set_scope_exit(swap_exit_supported && !baseline);
  }
  const bool original_hip = strstr(text, "low_hip_exit=baseline") != NULL;
  if (original_hip != low_hip_exit_baseline) {
    low_hip_exit_baseline = original_hip;
    tfp_camera_set_low_hip_exit(swap_exit_supported && !original_hip);
  }
  const bool original_glide = strstr(text, "low_glide=baseline") != NULL;
  if (original_glide != low_glide_baseline) {
    low_glide_baseline = original_glide;
    tfp_camera_set_low_holster_glide(!original_glide);
  }
  const bool original_entry = strstr(text, "crouch_entry=baseline") != NULL;
  if (original_entry != crouch_entry_baseline) {
    crouch_entry_baseline = original_entry;
    tfp_camera_set_crouch_entry_rebase(!original_entry);
  }
  const bool original_damping = strstr(text, "crouch_damping=baseline") != NULL;
  if (original_damping != crouch_damping_baseline) {
    crouch_damping_baseline = original_damping;
    tfp_camera_set_crouch_entry_damping(!original_damping);
  }
  tfp_arm_drive_set_plant_skin(plant_skin_requested);
  tfp_arm_drive_set_redress_skin(strstr(text, "redress_skin=off") == NULL);
  tfp_arm_drive_set_fitted_plant(strstr(text, "fitted_release=legacy") == NULL);
  tfp_arm_drive_set_fitted_reload_return(strstr(text, "fitted_reload=baseline") == NULL);
  tfp_arm_drive_set_fitted_reload_chain(strstr(text, "fitted_reload=adaptive") != NULL ||
                                       strstr(text, "fitted_reload=trial") != NULL);
  tfp_arm_drive_set_cover_elbow(strstr(text, "cover_elbow=legacy") == NULL);
  tfp_render_slot_set_skin_carry_guard(!raw_skin);
  const bool fitted = strstr(text, "fitted_skin=off") == NULL;
  const bool fitted_socket = strstr(text, "fitted_skin=root") == NULL;
  tfp_arm_drive_set_fitted_skin(fitted, fitted_socket);
  arms_live = shake_arms >= 0 ? shake_arms == 1 : arms_option;
  for (char *c = text; *c; ++c) if (*c == '\r' || *c == '\n') *c = ' ';
  if (strcmp(text, told)) {
    snprintf(told, sizeof told, "%s", text);
    say("Test: shake_try.txt: \"%s\" (style %d, arms %d; -1: the user's; carry: %s; sustained fire hides the copy: %s)",
        text, shake_style, shake_arms, plant_carry ? "planted" : "copied", shake_fire_off ? "no" : "yes");
  }
}
#endif
/* The action hold: the controller's switch (an exit an action causes is held back, or taken as in retail), the
 * backend's (how a lease is released after a hold) and the binder's per-tick part. Off, the pose helper's tolerance
 * and the arm drive's two hold flags are cleared once, since the binder's tick no longer reaches them. No lease is
 * being held or released when this runs, so no native request changes owner here: with a lease running and no action
 * the next action is simply held (on) or ends the native view as in retail (off). */
static void option_hold(void *user, bool on) {
  const bool was_on = hold_lease; /* never on: the pose helper and the arm drive were never told of a hold, and are not now */
  (void)user;
  hold_lease = on;
  tfp_wire_hold_set(&wire, on);
  if (!on && was_on) hold_apply(&wire, false, false);
}
/* The eye's continuity: one atomic flag the camera hook reads each frame. Off, a correction still being carried is
 * dropped with the next frame (at most one small step, never during a hold); on, it starts from the next change of
 * camera. Without the camera lock (lock_off.txt) it stays off. */
static void option_smooth(void *user, bool on) {
  (void)user;
  smooth_wanted = on;
  tfp_camera_set_continuity(lock_wanted && on, lock_wanted && trace_wanted);
}

/* ---- the arm drive (src/arm_drive.c, src/render_slot.c) ----------------------------------------------
 * Start-up: the switches, and whether the render hook's contract holds (reads only). */
static void arms_start(void) {
#ifndef TFP_FEEL
  { /* round 81: the reach before the render preparation by default (the feel build reads its test files instead) */
    const TfpWritePointWant want = tfp_write_point_want(false, false, tfp_write_point_reach_asked(false, false), false);
    visible_hand_on = want.reach, arms_prepare = want.slots != 0;
  }
#endif
  tfp_render_slot_setup(hf);
  const bool watch_head_draw = head_draw_probe_on || swap_exit_supported || swap_sleeves_on;
  if (watch_head_draw) tfp_render_slot_set_visibility_probe(head_draw_sample);
  if (swap_exit_supported) tfp_render_slot_set_collar_scene(collar_scene);
  if (swap_sleeves_on) tfp_render_slot_set_visibility_restore(restore_swap_sleeves, swap_sleeves_pending);
  if (hand_trace) tfp_render_slot_set_camera_probe(draw_view_sample);
  tfp_render_slot_set_camera_entry_enabled(draw_entry_enabled);
  if (draw_entry_enabled) {
    const char *camera_consumer = tfp_render_slot_start_render_camera(owner);
    if (camera_consumer) say("Refused: render camera correction: %s", camera_consumer);
    else say("Ready: render camera continuity at the primary view update");
  }
  tfp_arm_drive_set_bend(arms_bend);
  tfp_arm_drive_set_reach_style(TFP_REACH_POLE, TFP_REACH_NATURAL_HOLD, TFP_REACH_THUMB_FORWARD); /* round 70 */
  {
    static const double eye[3] = TFP_REACH_SHOULDER_EYE;
    tfp_arm_drive_set_reach_shoulder(TFP_REACH_SHOULDER_ANCHORED ? eye : NULL);
  }
  {
    const TfpWritePointWant want = tfp_write_point_want_animated(arms_live || arms_bend, arms_draw, visible_hand_on, arm_points, animated_prepare); /* round 85 */
    tfp_render_slot_want_points(want.slots | (head_draw_probe_on ? 1u << (TFP_WRITE_POINT_PREPARE - 1) : 0));
    tfp_render_slot_set_mod(owner), tfp_render_slot_want_rig(want.rig), tfp_render_slot_want_skin(want.skin); /* round 74 */
    /* round 81: the early refill and the quiet put-back with the reach (the lever's reach_try.txt chooses for itself); the
     * render side's apply probe only with the lever */
    skin_default = want.early, tfp_render_slot_set_skin_early(want.early), tfp_render_slot_want_apply(arm_points);
    tfp_arm_drive_set_reach_quiet(arm_points ? TFP_REACH_QUIET : want.early);
    if (want.point < TFP_WRITE_POINTS) tfp_render_slot_set_point(want.point), tfp_arm_drive_set_early_point(want.point != TFP_WRITE_POINT_DRAW);
  }
  if (arms_prepare && !arm_points)
    say("%s: with Animated arms off the left arm is reached onto a fitted grip before the primary world's render preparation (application table +0x30, "
        "exe+0x318090, called at game+0xab76e8), the point the screen shows (rounds 69 and 70), from a shoulder fixed in the camera's frame, the hand "
        "turned to its forearm; the game's records go back once the draw has returned, evaluated by the game's next update. The drawn arm is the game's "
        "skin messages: the render side takes the workers' messages before the preparation, so those of the rig and its arm units are refilled as "
        "they are copied (a code hook on exe+0x4f20b0, in for the session once it is wanted) from the last frame's reach on the rig's node 7 (round 81). Animated arms on "
        "%s. A file visible_hand_off.txt beside the DLL switches the reach off; arms_draw.txt keeps the draw for both and no reach%s", visible_hand_file ? "Test: visible_hand_on.txt" : "Arms",
        animated_prepare ? "writes there too, the copy of the body's arms hung from shoulders fixed in the camera's frame, the weapon socket left the game's, its "
                           "arm meshes refilled the same way (round 85; animated_prepare_off.txt in the feel build: at the draw, as before)"
                         : "writes at the primary draw, as before round 85 (not shown), with neither the preparation's slot nor that hook in",
        arms_prepare_file ? "; arms_prepare.txt is here and changes nothing" : "");
  else if (arms_draw && !arm_points)
    say("Test: arms_draw.txt: the arm drive writes at the primary draw with Animated arms off too (not shown, as before round 70); the left arm's reach %s",
        visible_hand_on ? "runs there (visible_hand_on.txt)" : "is off");
  if (arm_points)
    say("Test: arm_points.txt: four earlier write points go in with the render hook (update_animations WorldAPI +0x3f0, update_scene WorldAPI +0x420, "
        "the main update's end WorldAPI +0x30, the render preparation application +0x30); arm_write_point.txt beside locked_view.json (draw, anim, scene, "
        "end_before, end or prepare), read once a second, chooses where the arm drive writes; the game's values go back after the primary draw at every point");
  if (arms_bend) say("Test: arm_bend.txt: while the native first-person view is shown, the first-person rig's l_shoulder (node 10) is turned "
                     "70 degrees about its own Z at the primary draw; the body is ignored");
  else if (arms_live) say("Arms: on: the body's arm animation is written onto the first-person arm rig at the primary draw while the "
                          "native first-person view is shown (42 joints)");
  else if (grip_off) say("Arms: off: the first-person rig's arms are the game's own pose; nothing of the rig is written");
  else if (visible_hand_on)
    say("Arms: off: the first-person rig's arms are the game's own pose except the left arm: %s reaches it (nodes 10, 12, 13 and the "
        "fingers) onto a fitted grip %s and puts it back after the draw; %s", visible_hand_file ? "visible_hand_on.txt" : "the mod",
        arms_prepare ? "before the render preparation" : "at the primary draw",
        game_ik_off ? "the gun's IK_left stays the game's (game_ik_off.txt)" : "the gun's IK_left (the game's IK target) is moved onto the grip as well");
  else
    say("Arms: off: the first-person rig's arms are the game's own pose and nothing of the rig is written; %s. The left arm's reach onto a "
        "fitted grip is %s",
        game_ik_off ? "the gun's IK_left stays the game's too (game_ik_off.txt)"
                    : "on a fitted grip only the gun's IK_left (the game's IK target) is moved onto the grip (round 63)",
        visible_hand_off ? "switched off by visible_hand_off.txt (on by default since round 81)" : "not asked for (arms_draw.txt)");
  /* Said whether or not Animated arms is on now: the option is live, and the files are read once. */
  if (tfp_arm_drive_put_back(arms_keep, arms_restore))
    say("Arms: the rig's own joint values are put back after every primary draw, so the game always finds its own weapon socket (it seats the "
        "first-person eye by it); the written values are in the rig for the draw only. A file arms_live_keep.txt beside the DLL leaves them "
        "written until the next frame instead, as the builds before round 13 (2026-11-24) did%s", arms_restore ? "; arms_live_restore.txt is here and changes nothing" : "");
  else
    say("Test: arms_live_keep.txt: written joint values stay in the rig until the next frame, where the game's own are recovered (the way of "
        "builds before round 13, 2026-11-24: the written weapon socket moves the camera); in a hold and with the gun away they are put back as always%s",
        arms_restore ? "; arms_live_restore.txt is here too and is overruled" : "");
  if (arms_live && arms_rest_trace) say("Test: rest_trace.txt: the \"Rest:\" line of the resting weapon pose comes every tick instead of once a second");
  if (grip_off) say("Test: grip_off.txt: the left hand is not put on the weapon's grip; it stays where the body's arm puts it (as before round 23), "
                    "whatever Align left hand to grip says");
  else say("Grip: the left hand of the drawn arms is reached onto the weapon's grip node (a foregrip's or vertical grip's own node when one is fitted): "
           "with Animated arms on whenever the body's left hand is on a grip node, also while aiming (on the game's own aim pose, the left arm only); "
           "with Animated arms off %s; not for a handgun. A file grip_off.txt beside the DLL leaves the hand as the body puts it, to compare",
           visible_hand_on ? "(visible_hand_on.txt) on a fitted grip whenever the gun is in both hands and the game's own hand is within 0.25 m of the grip "
                             "or the gun's IK_left, on the game's own arm pose"
                           : "only the game's IK target is moved (below): the rig's left arm is not reached (visible_hand_off.txt or arms_draw.txt)");
  if (!grip_off && visible_hand_on)
    say("%s: with Animated arms off the rig's left arm is reached onto a fitted grip %s, let go for a reload, "
        "a hold, a handgun and whenever the game's own hand is more than 0.25 m from both the grip and the gun's IK_left (an action it does not flag)",
        visible_hand_file ? "Test: visible_hand_on.txt" : "Grip", arms_prepare ? "before the render preparation" : "at the primary draw");
  if (!grip_off) say("Grip: \"Grip: visible hand:\" once a second measures the hand that is drawn (the first-person rig's left hand and the glove's bone on it) against the "
                     "fitted grip's node at the hook's entry, after this mod's writes and once the draw returned, and says which of those moves it");
  if (!grip_off && game_ik_off) say("Test: game_ik_off.txt: the game's left-hand IK keeps its target on the gun's own IK_left node; a fitted grip is held "
                                    "by the mod's reach alone (Animated arms on, or off with visible_hand_on.txt)");
  else if (!grip_off)
    say("Grip: on a fitted foregrip or vertical grip the game's own left-hand IK is aimed there: the gun's own IK_left node (its "
        "target) is moved onto the grip's node whenever the gun is in both hands, with Animated arms on or off (round 63: no longer only "
        "once the body's hand is on a grip node), and put back for a reload the game flags, an action, a swap or the gun put away. "
        "A file game_ik_off.txt beside the DLL leaves the game's IK on the gun's own node, to compare");
  const char *why = tfp_render_slot_contract();
  if (why) {
    snprintf(arms_refusal, sizeof arms_refusal, "%s", why);
    say("Arms: render hook contract refused: %s. The arm drive stays off while that holds.", why);
  }
  else say("Arms: render hook contract passed: the primary draw (game+0xab7ac7) calls the world renderer (exe+0x318150) through the "
           "application table's slot +0x28, which holds it; %s", arms_live || arms_bend ? "the hook goes in when the view is switched on"
           : !grip_off ? (visible_hand_on ? "with Animated arms off it goes in when the view is switched on, for the left arm's reach, the game's IK target on a fitted grip and the probe"
                                           : "with Animated arms off it goes in when the view is switched on, for the game's IK target on a fitted grip and the probe (nothing of the rig is written)")
           : "the hook is not put in while Animated arms is off (it goes in when the option is switched on with the view on)");
}
/* Every tick while running. The hook is in only while the drive is switched on (Animated arms, or arm_bend.txt, and the view on);
 * when it goes off the game's joint values are put back first, here on the game thread, then the hook comes out. */
#ifdef TFP_FEEL
/* ---- round 82: the private arms (src/private_arms.h), a prototype behind private_arms.txt ----------------------------
 * private_arms.txt beside locked_view.json, read once a second (text "off" or no file: off). On, the tick spawns one unit of
 * the first-person rig's own resource in the main world (World.spawn_unit; its animation state machine off, its shoulder
 * pads hidden, its shadow off), the render hook poses it from the rig every frame after the drive (tfp_arm_drive_private_frame),
 * and while that holds in the native first-person view the game's rig and its arm units are hidden in the camera's pass
 * ("default"; their shadows stay) and the private unit is shown. Off: everything put back, the unit destroyed. All on the
 * game thread through the engine's Lua; Unit handles as World.units makes them (reference * 4 + 1). */
#define PA_HIDDEN 64
typedef struct PaHidden { uint32_t ref; int mesh; } PaHidden;
static struct {
  bool want, spawned, shown;
  uint32_t ref;
  PaHidden hidden[PA_HIDDEN];
  unsigned hidden_count;
  uint64_t spawns, destroys, rehides, hide_calls, errors;
  char error[200];
} pa;
static uintptr_t pa_handle(uint32_t ref) { return (uintptr_t)ref * 4 + 1; }
static void pa_fail(const char *what) {
  pa.errors++;
  if (pa.errors <= 20) say("Private arms: %s failed: %s", what, eng_error());
}
static bool pa_alive(uint32_t ref) {
  int alive = 0;
  return ref && eng_call("Unit.alive", "l>b", pa_handle(ref), &alive) && alive;
}
static int pa_meshes(uint32_t ref) {
  double n = 0;
  if (!eng_call("Unit.num_meshes", "l>n", pa_handle(ref), &n) || n < 0 || n > 256) return -1;
  return (int)n;
}
static bool pa_mesh_visible(uint32_t ref, int index, bool *visible) {
  EngRef mesh = 0;
  int v = 0;
  bool ok = eng_call("Unit.mesh", "ln>r", pa_handle(ref), (double)index, &mesh) && mesh && eng_call("Mesh.visibility", "r>b", mesh, &v);
  eng_unref(&mesh);
  if (ok) *visible = v != 0;
  return ok;
}
static bool pa_set_mesh(uint32_t ref, int index, bool visible, const char *pass) {
  pa.hide_calls++;
  return pass ? eng_call("Unit.set_mesh_visibility", "lnbs", pa_handle(ref), (double)index, visible ? 1 : 0, pass)
              : eng_call("Unit.set_mesh_visibility", "lnb", pa_handle(ref), (double)index, visible ? 1 : 0);
}
/* The game's units back to what they were (only the meshes this hid, and only those still alive). */
static void pa_unhide(const uint32_t *keep, unsigned keep_count) {
  unsigned w = 0;
  for (unsigned i = 0; i < pa.hidden_count; ++i) {
    bool kept = false;
    for (unsigned k = 0; k < keep_count && !kept; ++k) kept = keep[k] == pa.hidden[i].ref;
    if (kept) { pa.hidden[w++] = pa.hidden[i]; continue; }
    if (pa_alive(pa.hidden[i].ref) && !pa_set_mesh(pa.hidden[i].ref, pa.hidden[i].mesh, true, "default")) pa_fail("Unit.set_mesh_visibility (put back)");
  }
  pa.hidden_count = w;
}
/* One unit's meshes out of the camera's pass; a mesh this hid that reads visible again (the game showed it) is hidden again. */
static void pa_hide(uint32_t ref) {
  const int n = pa_meshes(ref);
  for (int index = 1; index <= n; ++index) {
    bool visible = false, known = false;
    if (!pa_mesh_visible(ref, index, &visible)) { pa_fail("Mesh.visibility"); return; }
    for (unsigned i = 0; i < pa.hidden_count && !known; ++i) known = pa.hidden[i].ref == ref && pa.hidden[i].mesh == index;
    if (!visible) continue; /* hidden already: by the game, the head module (the rig's shoulder pads) or this */
    if (!pa_set_mesh(ref, index, false, "default")) { pa_fail("Unit.set_mesh_visibility (hide)"); return; }
    if (known) pa.rehides++;
    else if (pa.hidden_count < PA_HIDDEN) pa.hidden[pa.hidden_count++] = (PaHidden){ref, index};
  }
}
static void pa_spawn(void) {
  EngRef world = 0, unit = 0;
  static const float origin[3] = {0, 0, 0}, turn[4] = {0, 0, 0, 1};
  if (!eng_call("Application.main_world", ">r", &world) || !world) { pa_fail("Application.main_world"); return; }
  const bool made = eng_call("World.spawn_unit", "ruvq>r", world, (uint64_t)TFP_PRIVATE_ARMS_RESOURCE, origin, turn, &unit) && unit;
  eng_unref(&world);
  if (!made) { pa_fail("World.spawn_unit"); eng_unref(&unit); return; }
  const uintptr_t handle = eng_pointer(unit);
  eng_unref(&unit);
  if ((handle & 3) != 1 || (handle >> 2) >= UINT32_MAX) { say("Private arms: World.spawn_unit gave a handle %#llx that is not a Unit's", (unsigned long long)handle); pa.errors++; return; }
  pa.ref = (uint32_t)(handle >> 2), pa.spawned = true, pa.spawns++;
  int has = 0;
  const bool asked = eng_call("Unit.has_animation_state_machine", "l>b", pa_handle(pa.ref), &has);
  const bool off = asked && has && eng_call("Unit.disable_animation_state_machine", "l", pa_handle(pa.ref));
  if (asked && has && !off) pa_fail("Unit.disable_animation_state_machine");
  const int n = pa_meshes(pa.ref);
  unsigned pads = 0;
  for (int index = 1; index <= n; ++index) {
    EngRef mesh = 0;
    double name = 0;
    if (eng_call("Unit.mesh", "ln>r", pa_handle(pa.ref), (double)index, &mesh) && mesh && eng_call("Mesh.name", "r>n", mesh, &name) &&
        tfp_private_arms_hide_mesh((uint32_t)fmod(name, 4294967296.0)))
      pads += pa_set_mesh(pa.ref, index, false, NULL);
    eng_unref(&mesh);
    if (!pa_set_mesh(pa.ref, index, false, "shadow_caster")) pa_fail("Unit.set_mesh_visibility (shadow)");
  }
  if (!eng_call("Unit.set_unit_visibility", "lb", pa_handle(pa.ref), 0)) pa_fail("Unit.set_unit_visibility");
  pa.shown = false;
  tfp_arm_drive_set_private(pa.ref);
  say("Private arms: spawned unit %u (%#llx, the first-person rig's resource) in the main world: animation state machine %s, %d meshes, "
      "%u shoulder pads hidden, shadows off", pa.ref, (unsigned long long)TFP_PRIVATE_ARMS_RESOURCE,
      !asked ? "not asked (failed)" : !has ? "none" : off ? "switched off" : "still on", n, pads);
}
static void pa_destroy(bool alive) {
  tfp_arm_drive_set_private(0);
  pa_unhide(NULL, 0);
  if (alive) {
    EngRef world = 0;
    if (!eng_call("Application.main_world", ">r", &world) || !world || !eng_call("World.destroy_unit", "rl", world, pa_handle(pa.ref))) pa_fail("World.destroy_unit");
    eng_unref(&world);
  }
  say("Private arms: unit %u %s", pa.ref, alive ? "destroyed" : "gone with its world");
  pa.ref = 0, pa.spawned = pa.shown = false, pa.destroys++;
}
static void private_arms_tick(uint64_t now) {
  static uint64_t next_read, next_line;
  static char told[16] = "\x01";
  if (now >= next_read) {
    char path[MAX_PATH + 32], text[16] = "";
    next_read = now + 1000;
    if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
      char *slash = strrchr(path, '\\');
      if (slash) {
        strcpy(slash + 1, "private_arms.txt");
        const size_t n = read_file(path, text, sizeof text - 1);
        text[n] = 0;
      }
    }
    if (strcmp(text, told)) {
      snprintf(told, sizeof told, "%s", text);
      pa.want = tfp_private_arms_word(text);
      if (pa.want || pa.spawned) say("Test: private_arms.txt: the private arms %s", pa.want ? "on" : "off");
    }
  }
  if (!pa.want && !pa.spawned) return;
  if (!eng_ready()) return;
  uint32_t rig = 0, arms[8];
  unsigned kind = 0;
  const unsigned arm_count = tfp_arm_drive_private_source(&rig, &kind, arms, 8);
  const bool alive = pa.spawned && pa_alive(pa.ref);
  /* round 2: the private arm rig stands aside while Photo Mode has the camera (src/photo_yield.h) */
  switch (tfp_private_arms_step(pa.want && tfp_photo_yield_first_person(wire.controller.enabled, photo_now), rig != 0, pa.spawned, alive)) {
  case TFP_PRIVATE_ARMS_SPAWN: if (pa.spawned) pa_destroy(false); pa_spawn(); break;
  case TFP_PRIVATE_ARMS_DESTROY: pa_destroy(true); return;
  case TFP_PRIVATE_ARMS_FORGET: pa_destroy(false); return;
  default: break;
  }
  if (!pa.spawned) return;
  TfpArmPrivateStats st;
  tfp_arm_drive_private_take(&st);
  const bool show = tfp_private_arms_shown(kind == 6, wire.log.has_lease || wire.controller.holding, pa_alive(pa.ref), st.followed);
  uint32_t units[9];
  unsigned count = 0;
  if (show) {
    units[count++] = rig;
    for (unsigned i = 0; i < arm_count; ++i) units[count++] = arms[i];
  }
  pa_unhide(units, count); /* what is no longer the rig's or an arm unit of it (or everything, not shown) */
  for (unsigned i = 0; i < count; ++i) pa_hide(units[i]);
  if (show != pa.shown) {
    if (!eng_call("Unit.set_unit_visibility", "lb", pa_handle(pa.ref), show ? 1 : 0)) pa_fail("Unit.set_unit_visibility");
    else pa.shown = show, say("Private arms: %s", show ? "shown; the game's rig and its arm units hidden in the camera's pass" : "hidden; the game's rig and arm units put back");
  }
  static TfpArmPrivateStats sum;
  sum.calls += st.calls, sum.frames += st.frames, sum.written += st.written, sum.native += st.native, sum.no_rig += st.no_rig, sum.dead += st.dead,
  sum.other_world += st.other_world, sum.bind += st.bind, sum.refused += st.refused, sum.faults += st.faults;
  if (st.gap_m > sum.gap_m) sum.gap_m = st.gap_m;
  if (st.gap_degrees > sum.gap_degrees) sum.gap_degrees = st.gap_degrees;
  if (now >= next_line) {
    next_line = now + 1000;
    say("Private arms: unit %u, %s; %llu of %llu calls posed it (%llu in the native view), %llu records set; readback at most %.6f m / %.3f deg "
        "from the rig's; not posed: no rig %llu, dead %llu, another world %llu, not the rig's twin %llu, refused %llu, faulted %llu; %u game meshes hidden "
        "(%llu hidden again after the game showed them), %u arm units, %llu visibility calls; %llu spawns, %llu errors",
        pa.ref, pa.shown ? "shown" : "hidden", (unsigned long long)sum.frames, (unsigned long long)sum.calls, (unsigned long long)sum.native,
        (unsigned long long)sum.written, (double)sum.gap_m, (double)sum.gap_degrees, (unsigned long long)sum.no_rig, (unsigned long long)sum.dead,
        (unsigned long long)sum.other_world, (unsigned long long)sum.bind, (unsigned long long)sum.refused, (unsigned long long)sum.faults,
        pa.hidden_count, (unsigned long long)pa.rehides, arm_count, (unsigned long long)pa.hide_calls, (unsigned long long)pa.spawns, (unsigned long long)pa.errors);
    memset(&sum, 0, sizeof sum);
    pa.rehides = pa.hide_calls = 0;
  }
}
/* ---- 2026-12-07: the arms in the player's shadow (src/arm_shadow.h; docs/design/specs/2026-12-07-arm-shadows.md) ----------
 * In the first-person view the game hangs the arm pieces on the first-person rig at the camera and head visibility switches
 * their shadow off; the body's shadow then has no arms. For each piece off the body this keeps a shadow-only copy (its own
 * resource, World.spawn_unit; every mesh out of the camera's pass) hung on the body where the game hangs the piece in third
 * person (World.link_unit node to node, local poses the identity), shown only while the piece has no shadow of its own and the
 * body has its own (not a seat). Off: arm_shadow.txt beside locked_view.json starting with "off" (a test, for comparisons).
 * Game thread, through the engine's Lua; Unit handles as World.units makes them (reference * 4 + 1). */
typedef struct ArmShadowCopy {
  uint32_t source, body, copy;
  uint64_t resource;
  uintptr_t world;
  int16_t map[TFP_ARM_SHADOW_MAX_NODES];
  unsigned nodes, linked, missing;
  bool shown;
} ArmShadowCopy;
static struct {
  bool off, told_off;
  ArmShadowCopy copies[TFP_ARM_SHADOW_PIECES];
  uint64_t retry_at[TFP_ARM_SHADOW_PIECES];
  uint64_t spawns, destroys, shows, hides, errors, redrawn;
  float gap;
} as;
static void as_fail(const char *what) {
  as.errors++;
  if (as.errors <= 20) say("Arm shadows: %s failed: %s", what, eng_error());
}
static void as_destroy(ArmShadowCopy *c, bool alive) {
  if (alive) {
    EngRef world = 0;
    if (!eng_call("Application.main_world", ">r", &world) || !world || !eng_call("World.destroy_unit", "rl", world, pa_handle(c->copy)))
      as_fail("World.destroy_unit");
    eng_unref(&world);
  }
  say("Arm shadows: the copy %u of piece %#x %s", c->copy, c->source, alive ? "destroyed" : "gone with its world");
  memset(c, 0, sizeof *c);
  as.destroys++;
}
/* The piece's unit resource: its debug name "#ID[<16 hex digits>]" (the name World.units' units carry in this build). */
static bool as_resource(uint32_t ref, uint64_t *resource) {
  char name[64] = "";
  unsigned long long value = 0;
  char tail = 0;
  if (!eng_call("Unit.debug_name", "l>s", pa_handle(ref), name, sizeof name)) { as_fail("Unit.debug_name"); return false; }
  if (strlen(name) != 21 || sscanf(name, "#ID[%16llx%c", &value, &tail) != 2 || tail != ']' || !value) {
    as.errors++;
    if (as.errors <= 20) say("Arm shadows: piece %#x: its debug name \"%s\" names no resource", ref, name);
    return false;
  }
  *resource = value;
  return true;
}
/* One pass on every mesh of a copy. Never Unit.set_unit_visibility: showing a unit switches every pass of every mesh back on, the
 * camera's too (in the game: the copy's grey arms drawn over the first-person arms). */
static bool as_pass(uint32_t copy, const char *pass, bool on) {
  const int meshes = pa_meshes(copy);
  for (int index = 1; index <= meshes; ++index)
    if (!eng_call("Unit.set_mesh_visibility", "lnbs", pa_handle(copy), (double)index, on ? 1 : 0, pass)) { as_fail("Unit.set_mesh_visibility"); return false; }
  return meshes > 0;
}
static bool as_spawn(ArmShadowCopy *c, const TfpArmShadowScene *sc, const TfpArmShadowPiece *piece) {
  ArmShadowCopy made = {.source = piece->ref, .body = sc->body, .world = sc->world};
  if (!as_resource(piece->ref, &made.resource)) return false;
  if (!tfp_arm_drive_shadow_map(piece->ref, sc->body, made.map, TFP_ARM_SHADOW_MAX_NODES, &made.nodes, &made.linked, &made.missing) ||
      !made.linked) {
    as.errors++;
    if (as.errors <= 20) say("Arm shadows: piece %#x: no node of it is hung by a name the body has (%u nodes)", piece->ref, made.nodes);
    return false;
  }
  EngRef world = 0, unit = 0, identity = 0;
  static const float origin[3] = {0, 0, 0}, turn[4] = {0, 0, 0, 1};
  if (!eng_call("Application.main_world", ">r", &world) || !world) { as_fail("Application.main_world"); return false; }
  const bool spawned = eng_call("World.spawn_unit", "ruvq>r", world, made.resource, origin, turn, &unit) && unit;
  const uintptr_t handle = spawned ? eng_pointer(unit) : 0;
  eng_unref(&unit);
  if (!spawned || (handle & 3) != 1 || (handle >> 2) >= UINT32_MAX) {
    if (spawned) say("Arm shadows: World.spawn_unit gave a handle %#llx that is not a Unit's", (unsigned long long)handle), as.errors++;
    else as_fail("World.spawn_unit");
    eng_unref(&world);
    return false;
  }
  made.copy = (uint32_t)(handle >> 2);
  *c = made;
  as.spawns++;
  if (!tfp_arm_drive_shadow_twin(c->copy, c->source)) { /* not the piece's twin: never linked, never shown */
    say("Arm shadows: piece %#x: the unit spawned from %#llx (%u) is not its twin (node count or names differ); destroyed", c->source,
        (unsigned long long)c->resource, c->copy);
    eng_unref(&world);
    as_destroy(c, true);
    as.errors++;
    return false;
  }
  /* hidden while it is made: both passes off; the camera's stays off for good, the shadow's is what shows and hides it */
  int has = 0;
  if (eng_call("Unit.has_animation_state_machine", "l>b", pa_handle(c->copy), &has) && has &&
      !eng_call("Unit.disable_animation_state_machine", "l", pa_handle(c->copy))) as_fail("Unit.disable_animation_state_machine");
  const int meshes = pa_meshes(c->copy);
  bool drawn = true, casts = true;
  const bool passes = as_pass(c->copy, "default", false) && as_pass(c->copy, "shadow_caster", false) &&
                      tfp_arm_drive_shadow_passes(c->copy, &drawn, &casts) && !drawn && !casts;
  unsigned links = 0;
  if (!eng_call("Matrix4x4.identity", ">r", &identity) || !identity) as_fail("Matrix4x4.identity");
  else
    for (unsigned i = 0; i < c->nodes; ++i) {
      if (c->map[i] < 0) continue;
      if (!eng_call("World.link_unit", "rlnln", world, pa_handle(c->copy), (double)(i + 1), pa_handle(c->body), (double)(c->map[i] + 1)) ||
          !eng_call("Unit.set_local_pose", "lnr", pa_handle(c->copy), (double)(i + 1), identity)) { as_fail("World.link_unit"); break; }
      links++;
    }
  eng_unref(&identity);
  eng_unref(&world);
  say("Arm shadows: piece %#x (resource %#llx, %u nodes): copy %u spawned, %d meshes shadow only, %u of %u mounted nodes hung on the "
      "body %u (%u with no body node)", c->source, (unsigned long long)c->resource, c->nodes, c->copy, meshes, links, c->linked, c->body, c->missing);
  if (links == c->linked && meshes > 0 && passes) return true;
  if (!passes) say("Arm shadows: copy %u: its passes did not read back off (camera %d, shadow %d)", c->copy, drawn, casts);
  as_destroy(c, true); /* half made: never shown */
  return false;
}
static void arm_shadow_tick(uint64_t now) {
  static uint64_t next_read, next_line;
  if (now >= next_read) {
    char path[MAX_PATH + 32], text[16] = "";
    next_read = now + 1000;
    if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
      char *slash = strrchr(path, '\\');
      if (slash) {
        strcpy(slash + 1, "arm_shadow.txt");
        const size_t n = read_file(path, text, sizeof text - 1);
        text[n] = 0;
      }
    }
    as.off = !strncmp(text, "off", 3);
    if (as.off != as.told_off) as.told_off = as.off, say("Test: arm_shadow.txt: the arms in the shadow %s", as.off ? "off" : "on");
  }
  bool any = false;
  for (unsigned i = 0; i < TFP_ARM_SHADOW_PIECES; ++i) any = any || as.copies[i].copy;
  const bool view = wire.controller.enabled && !as.off;
  if (!view && !any) return;
  if (!eng_ready()) return;
  TfpArmShadowScene sc;
  const bool known = tfp_arm_drive_shadow_scene(&sc);
  unsigned shown = 0, copies = 0;
  for (unsigned i = 0; i < TFP_ARM_SHADOW_PIECES; ++i) {
    ArmShadowCopy *c = &as.copies[i];
    const TfpArmShadowPiece *piece = known && i < sc.count ? &sc.pieces[i] : NULL;
    const bool source = piece && piece->alive && piece->ref;
    const bool have = c->copy != 0, alive = have && pa_alive(c->copy);
    const bool same = source && c->source == piece->ref && c->body == sc.body && c->world == sc.world;
    switch (tfp_arm_shadow_step(view && known, source, source && !piece->on_body, have, alive, same)) {
    case TFP_ARM_SHADOW_SPAWN:
      if (now >= as.retry_at[i] && !as_spawn(c, &sc, piece)) as.retry_at[i] = now + 1000;
      break;
    case TFP_ARM_SHADOW_DESTROY: as_destroy(c, true); break;
    case TFP_ARM_SHADOW_FORGET: as_destroy(c, false); break;
    default: break;
    }
    if (!c->copy) continue;
    copies++;
    bool on_body = false;
    float gap = -1;
    tfp_arm_drive_shadow_copy(c->copy, c->body, c->map, c->nodes, &on_body, &gap);
    if (gap > as.gap) as.gap = gap;
    const TfpArmShadowFacts f = {.view = view && known, .body_casts = sc.body_casts, .source_alive = source,
                                 .source_on_body = source && piece->on_body, .source_casts = source && piece->casts,
                                 .copy_alive = true, .copy_on_body = on_body};
    const bool show = tfp_arm_shadow_shown(&f);
    shown += show;
    bool drawn = false, casts = false;
    if (tfp_arm_drive_shadow_passes(c->copy, &drawn, &casts) && drawn) { /* something showed it to the camera: off again */
      as.redrawn++;
      if (as.redrawn <= 20) say("Arm shadows: copy %u was in the camera's pass; taken out again", c->copy);
      as_pass(c->copy, "default", false);
    }
    if (show != c->shown || casts != show) {
      if (!as_pass(c->copy, "shadow_caster", show)) as.errors++;
      else if (show != c->shown) {
        c->shown = show;
        show ? as.shows++ : as.hides++;
        say("Arm shadows: copy %u of piece %#x %s (kind %u: the piece %s, %s; the body %s)", c->copy, c->source, show ? "casts" : "hidden",
            known ? sc.camera_kind : 0, !source ? "gone" : piece->on_body ? "on the body" : "off the body",
            !source ? "-" : piece->casts ? "casting" : "not casting", sc.body_casts ? "casting" : "not casting");
      }
    }
  }
  if (copies && now >= next_line) {
    next_line = now + 1000;
    say("Arm shadows: %u copies, %u casting; readback at most %.6f m from the body's nodes; %llu spawns, %llu destroyed, %llu shown, "
        "%llu hidden, %llu taken out of the camera's pass again, %llu errors", copies, shown, (double)as.gap, (unsigned long long)as.spawns,
        (unsigned long long)as.destroys, (unsigned long long)as.shows, (unsigned long long)as.hides, (unsigned long long)as.redrawn,
        (unsigned long long)as.errors);
    as.gap = 0;
  }
}
#endif
#ifdef TFP_FEEL
/* Pair the local casing with its queued emit. The receiver may still have
 * its previous pose here, so a live scene hook owns the correction. */
static void casing_move(void *renderer, uint32_t particle, const TfpGraftMatrix *pose) {
  TfpGraftMatrix queued;
  const DWORD game_thread = (uintptr_t)_ReturnAddress() == tfp_win_exe() + 0x2f1f2d
      ? (DWORD)InterlockedCompareExchange(&casing_align_thread, 0, 0) : 0;
  if (game_thread) {
    const DWORD thread = GetCurrentThreadId();
    if (game_thread != thread) {
      InterlockedCompareExchange(&casing_other_thread, (LONG)thread, 0);
    } else if (tfp_arm_drive_casing_candidate((uintptr_t)renderer, particle) &&
               tfp_win_read((uintptr_t)pose, &queued, sizeof queued)) {
      const bool pending = tfp_arm_drive_scene_casing_pending(0);
      tfp_arm_drive_note_scene_casing((uintptr_t)renderer, particle, (uintptr_t)pose, &queued);
      if (!pending && tfp_arm_drive_scene_casing_pending(0)) scene_casing_recorded = GetTickCount64();
    }
  }
  ((void (*)(void *, uint32_t, const TfpGraftMatrix *))casing_move_original)(renderer, particle, pose);
}

/* Each world's verified update waits for its scene pose before starting
 * particle jobs. Only the renderer that owns the emit may correct it. */
static __declspec(noinline) void casing_update(void *renderer, float delta) {
  const DWORD game_thread = (DWORD)InterlockedCompareExchange(&casing_align_thread, 0, 0);
  if ((uintptr_t)_ReturnAddress() == tfp_win_exe() + 0x1b12e4 && game_thread == GetCurrentThreadId()) {
    const bool fresh = GetTickCount64() - scene_casing_recorded <= 24;
    /* Another renderer can reach this update before the one that owns the emit. */
    const uintptr_t owner = fresh ? (uintptr_t)renderer : 0;
    while (tfp_arm_drive_scene_casing_pending(owner)) {
      float position[3];
      uintptr_t at;
      const char *reason;
      TfpEjectionKind kind;
      TfpCasingResult result = tfp_arm_drive_take_scene_casing(owner, &at, position, &kind, &reason);
      if (result == TFP_CASING_CORRECTED && !tfp_win_write((void *)at, position, sizeof position)) {
        result = TFP_CASING_REFUSED;
        reason = "could not write the event position";
      }
      if (result == TFP_CASING_REFUSED)
        say("Casing trial refused an emit: %s", fresh ? reason : "expired before the scene update");
      if (kind != TFP_BELT_LINK)
        InterlockedIncrement(&(kind == TFP_PUMP_SHELL ? pump_casing_results : casing_results)[result]);
    }
  }
  ((void (*)(void *, float))casing_update_original)(renderer, delta);
}

static bool casing_update_site_known(uintptr_t exe) {
  const uint8_t entry[] = {0xf3,0x0f,0x11,0x4c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x56,0x57};
  const uint8_t call[] = {0x0f,0xb6,0x87,0x40,0x0a,0x23,0x00,0x84,0xc0,0x74,0xf5,0x48,0x8b,0x8f,0x88,0x08,
                          0x23,0x00,0x48,0x85,0xc9,0x74,0x18,0x48,0x8b,0x01,0x0f,0x28,0xce,0xff,0x90,0x48,0x01,0x00,0x00};
  uint8_t actual[sizeof call];
  return tfp_win_read(exe + 0x1875a0, actual, sizeof entry) && !memcmp(actual, entry, sizeof entry) &&
      tfp_win_read(exe + 0x1b12c1, actual, sizeof call) && !memcmp(actual, call, sizeof call);
}

static bool casing_sites_known(uintptr_t exe) {
  /* The move copies all 64 bytes into renderer-owned storage before
   * returning. Check the live entry to exclude an interposed hook. */
  static const uint8_t move[] = {
    0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x49, 0x8b, 0xd8, 0xe8, 0x12, 0x6f,
    0xff, 0xff, 0x48, 0x85, 0xc0, 0x74, 0x1f, 0x0f, 0x10, 0x03, 0x0f, 0x11,
    0x40, 0x38, 0x0f, 0x10, 0x4b, 0x10, 0x0f, 0x11, 0x48, 0x48, 0x0f, 0x10,
    0x43, 0x20, 0x0f, 0x11, 0x40, 0x58, 0x0f, 0x10, 0x4b, 0x30, 0x0f, 0x11,
    0x48, 0x68, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xc3
  };
  static const uint8_t drain[] = {
    0x48, 0x8b, 0x07, 0x4c, 0x8d, 0x43, 0xc8, 0x8b, 0x53, 0xc0, 0x48, 0x8b,
    0xcf, 0xff, 0x90, 0xc8, 0x00, 0x00, 0x00, 0xeb, 0x29
  };
  static const uint8_t emit[] = {
    0x48, 0x8d, 0x51, 0x38, 0x48, 0x03, 0xd0, 0x48, 0x8d, 0x4d, 0xb0, 0xf2,
    0x0f, 0x10, 0x42, 0x30, 0x8b, 0x42, 0x38, 0xf2, 0x0f, 0x11, 0x45, 0xc8,
    0x89, 0x45, 0xd0
  };
  uint8_t actual[sizeof move];
  return exe && tfp_win_read(exe + 0x181f20, actual, sizeof move) && !memcmp(actual, move, sizeof move) &&
      tfp_win_read(exe + 0x2f1f1a, actual, sizeof drain) && !memcmp(actual, drain, sizeof drain) &&
      tfp_win_read(exe + 0x17d577, actual, sizeof emit) && !memcmp(actual, emit, sizeof emit);
}

static bool casing_install_hooks(uintptr_t exe) {
  if (!hf->hook || !casing_sites_known(exe) || !casing_update_site_known(exe) ||
      !tfp_win_pin((uintptr_t)casing_update))
    return false;
  /* Install the verified scene callback first. If the drain hook is refused,
   * the scene callback stays passive because no tick arms this pair. */
  if (hf->hook(owner, exe + 0x1875a0, casing_update, &casing_update_original) != 0) return false;
  casing_update_hooked = true;
  return hf->hook(owner, exe + 0x181f20, casing_move, &casing_move_original) == 0;
}

static void casing_align_tick(void) {
  static bool attempted;
  static LONG reported[TFP_CASING_RESULTS], pump_reported[TFP_CASING_RESULTS], reported_other_thread;
  const uintptr_t exe = tfp_win_exe();
  if (wire.controller.enabled && !attempted) {
    attempted = true;
    casing_align_hooked = casing_install_hooks(exe);
    say("Casing alignment trial: %s", casing_align_hooked ? "renderer move active" : "renderer move refused");
    say("Pump casing trial: %s", casing_align_hooked ? "scene update active" :
        casing_update_hooked ? "scene update passive" : "scene update refused");
  }
  if (!casing_align_hooked) return;
  tfp_arm_drive_watch_casing(wire.controller.enabled);
  InterlockedExchange(&casing_align_thread, wire.controller.enabled ? (LONG)GetCurrentThreadId() : 0);
  LONG counts[TFP_CASING_RESULTS];
  for (unsigned i = 0; i < TFP_CASING_RESULTS; ++i) counts[i] = InterlockedCompareExchange(&casing_results[i], 0, 0);
  const LONG other_thread = InterlockedCompareExchange(&casing_other_thread, 0, 0);
  if (other_thread != reported_other_thread) {
    reported_other_thread = other_thread;
    say("Casing alignment trial: queue also seen on thread %lu outside the game thread", (unsigned long)other_thread);
  }
  if (memcmp(counts, reported, sizeof counts)) {
    memcpy(reported, counts, sizeof counts);
    say("Casing alignment trial: %ld corrected moves, %ld already aligned, %ld refused",
        counts[TFP_CASING_CORRECTED], counts[TFP_CASING_ALIGNED], counts[TFP_CASING_REFUSED]);
  }
  for (unsigned i = 0; i < TFP_CASING_RESULTS; ++i) counts[i] = InterlockedCompareExchange(&pump_casing_results[i], 0, 0);
  if (memcmp(counts, pump_reported, sizeof counts)) {
    memcpy(pump_reported, counts, sizeof counts);
    say("Pump casing trial: %ld corrected emits, %ld already aligned, %ld refused",
        counts[TFP_CASING_CORRECTED], counts[TFP_CASING_ALIGNED], counts[TFP_CASING_REFUSED]);
  }
}

static TfpCarryAddWorker magazine_worker_allocator(void) {
  const uintptr_t exe = tfp_win_exe();
  /* Build 25480438: World.update_unit requests one worker of kind 3.
   * The call target returns the first index in the new range. */
  static const uint8_t call[] = {0xba,1,0,0,0,0x44,0x8d,0x42,2,0xe8,0x67,0xb4,0xee,0xff};
  static const uint8_t entry[] = {0x48,0x89,0x5c,0x24,8,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
  uint8_t live[sizeof entry];
  if (!exe || !tfp_win_executable(exe + 0x9e570) ||
      !tfp_win_read(exe + 0x1b30fb, live, sizeof call) || memcmp(live, call, sizeof call) ||
      !tfp_win_read(exe + 0x9e570, live, sizeof entry) || memcmp(live, entry, sizeof entry)) return NULL;
  return (TfpCarryAddWorker)(exe + 0x9e570);
}

static void carry_pool_tick(uint64_t now) {
  static bool attempted;
  static uint64_t report_at;
  static uint32_t last_applied, last_refused;
  const bool active = wire.controller.enabled;
  if (!active || tfp_render_slot_carry_hooked()) (void)tfp_render_slot_carry_trial(active);
  else if (!attempted) {
    attempted = true;
    const char *why = tfp_render_slot_carry_trial(true);
    if (why) say("Carry pool trial refused: %s", why);
    else say("Render queue active for %s", carry_pool_trial ? "carry trial" : "first-person magazine pickup");
  }
  if ((!carry_pool_trial && !hand_trace) || !tfp_render_slot_carry_hooked() || now < report_at) return;
  report_at = now + 1000;
  uint32_t applied, refused;
  tfp_render_slot_carry_counts(&applied, &refused);
  if (applied != last_applied || refused != last_refused) {
    say("Carry pool trial: %u applied, %u refused", applied, refused);
    if (magazine_lift_enabled) {
      const uint32_t *counts = tfp_arm_drive_lift_queue_counts();
      say("Magazine queue: ok=%u invalid=%u scan=%u bind=%u missing=%u plan=%u required=%u changed=%u append=%u wrist=%u copy=%u",
          counts[TFP_QUEUE_OK], counts[TFP_QUEUE_INVALID], counts[TFP_QUEUE_SCAN], counts[TFP_QUEUE_BIND],
          counts[TFP_QUEUE_NO_GRAPH], counts[TFP_QUEUE_PLAN], counts[TFP_QUEUE_REQUIRED], counts[TFP_QUEUE_CHANGED],
          counts[TFP_QUEUE_APPEND], counts[TFP_LIFT_WRIST], counts[TFP_LIFT_COPY]);
      say("Missing magazine update: no workers=%u other workers only=%u empty kind 3=%u occupied kind 3=%u "
          "kind 3 with skin=%u serial occupied=%u",
          counts[TFP_LIFT_NO_WORKERS], counts[TFP_LIFT_OTHER_WORKERS], counts[TFP_LIFT_EMPTY_SKIN_WORKER],
          counts[TFP_LIFT_BUSY_SKIN_WORKER], counts[TFP_LIFT_SKIN_PACKET], counts[TFP_LIFT_SERIAL]);
    }
    last_applied = applied, last_refused = refused;
  }
}
#endif
/* The support hand's offset (src/support_hand.h), once a tick: the placement editor's preview while it holds one (taken at
 * once, so a drag moves the hand live), else what is saved for the weapon in the hands and the motion's action, eased over
 * TFP_SH_EASE_S. One `Hand:` line when the offset in force or its weapon or action changes (never per frame). */
static void support_hand_tick(uint64_t now) {
  static double shown[6];
  static uint64_t last;
  static char told[200];
  double want[6];
  const char *source = "none";
  const TfpAct action = tfp_wire_motion_action_now(&wire);
  tfp_wire_support_hand(&wire, action, want, &source);
  const bool editor = !strcmp(source, "editor");
  tfp_sh_ease(shown, want, last && now > last && now - last < 250 ? (double)(now - last) / 1000 : 0, editor);
  last = now;
  tfp_arm_drive_set_support_hand(shown);
  const char *key = wire.ops.has_placement_weapon_key ? wire.ops.placement_weapon_key : "none";
  char line[200];
  snprintf(line, sizeof line, "%s %s %s %+.4f %+.4f %+.4f %+.2f %+.2f %+.2f", key, tfp_action_name(action), source, want[0], want[1], want[2], want[3], want[4],
           want[5]);
  if (!strcmp(line, told) || (editor && told[0] && strstr(told, " editor "))) return;
  snprintf(told, sizeof told, "%s", line);
  if (tfp_sh_zero6(want) && !strcmp(source, "none")) {
    say("Hand: no support-hand offset for weapon %s, action %s: the hand where the game and the grip put it", key, tfp_action_name(action));
    return;
  }
  say("Hand: support-hand offset for weapon %s, action %s (%s): right %+.1f cm forward %+.1f cm up %+.1f cm yaw %+.1f pitch %+.1f roll %+.1f deg; "
      "applied to the game's IK target and the left arm's reach while \"Align left hand to grip\" holds the hand", key, tfp_action_name(action),
      editor ? "the editor's preview" : source, want[0] * 100, want[1] * 100, want[2] * 100, want[3], want[4], want[5]);
}
static void arms_tick(void) {
  static uint64_t next_try, next_note;
  static bool hook_fired_told;
  static TfpArmDriveStats before;
  const uint64_t now = GetTickCount64();
  support_hand_tick(now);
#ifdef TFP_FEEL
  shake_try_poll(now);
  piece_try_poll(now);
  casing_align_tick();
  if (carry_pool_trial || magazine_lift_enabled) carry_pool_tick(now);
#endif
  /* round 2 of the Photo Mode handshake: "first person on" for everything below is the controller enabled and no Photo
   * Mode, so the arm drive, the game-IK target, the crouch preparation and the swap clearance stand aside on the first
   * tick Photo Mode has the camera, and come back on the first tick it gave it back (src/photo_yield.h) */
  const bool fp_on = tfp_photo_yield_first_person(wire.controller.enabled, photo_now);
  const bool wanted = (arms_live || arms_bend) && fp_on;
  /* Round 63: with Animated arms off the game's own arms are posed by the game's IK onto the gun's IK_left, so the hook is
   * also wanted for the IK target alone (src/arm_drive.h tfp_arm_drive_set_game_ik_alone): the grip option on, no test file
   * against it. Nothing of the rig is written then. */
  /* round 67b: also with game_ik_off.txt, for the probe ("Grip: visible hand:"); the left arm's reach only with visible_hand_on.txt */
  const bool ik_alone = !arms_live && !arms_bend && !grip_off && tfp_wire_settings_first_person_arms(&wire) && fp_on;
  const double crouch_fov = fp_on && tfp_locked_view_camera_lock(&wire) &&
      tfp_locked_view_fov_lock(&wire) && !crouch_try_off ? shown_fov_degrees() : 0;
  const bool crouch_prepare = tfp_arm_drive_crouch_set((float)crouch_fov, fp_on);
  const bool hooked = wanted || ik_alone || crouch_prepare || (swap_exit_supported && fp_on);
  if (!arm_points) { /* round 70: the option is live: Animated arms on at the draw, off before the preparation. Round 81's check: the
                      * preparation's slot, the skin hook, the early refill and the quiet put-back follow it (src/write_point.h
                      * tfp_write_point_sync / _live): with Animated arms on nothing of them is in or runs (main's frame) */
    static int told_point = -1;
    static uint64_t next_sync;
    static char told_sync[200];
    const bool animated = arms_live || arms_bend;
    const bool prepare_animated = anim_point_lever >= 0 ? anim_point_lever == 1 : animated_prepare; /* round 85 */
    TfpWritePointWant want = tfp_write_point_want_animated(animated, arms_draw, visible_hand_on, false, prepare_animated);
    if (head_draw_probe_on || crouch_prepare) want.slots |= 1u << (TFP_WRITE_POINT_PREPARE - 1);
    if (skin_hold) want = tfp_write_point_hold_skin(want);
    const unsigned points = tfp_render_slot_points_in();
    const bool skin_hooked = tfp_render_slot_skin_hooked();
#ifdef TFP_FEEL
    /* Swap clearance may use preparation even when the arms do not.
     * Install the primary draw and the arms' own slots first. */
    if (swap_exit_supported && tfp_render_slot_installed() && (points & want.slots) == want.slots)
      want.slots |= 1u << (TFP_WRITE_POINT_PREPARE - 1);
    /* Add the scene hook once the usual drawing path is ready, so a scene slot
     * refusal cannot prevent that path from starting. */
    const bool carry_skin = plant_skin_requested && want.early && (animated || (ik_alone && want.reach)) && skin_hooked;
    if ((swap_exit_supported || carry_skin) && tfp_render_slot_installed() && (points & want.slots) == want.slots)
      want.slots |= 1u << (TFP_WRITE_POINT_SCENE - 1);
#endif
    const TfpWritePointSync sync = tfp_write_point_sync(points, skin_hooked, want);
    if ((sync.slots_in || sync.slots_out || sync.skin_in) && (!tfp_render_slot_installed() || now >= next_sync)) {
      const unsigned had = tfp_render_slot_points_in();
      const bool had_skin = tfp_render_slot_skin_hooked(), installed = tfp_render_slot_installed();
      const char *why = tfp_render_slot_sync(want.slots, want.skin);
      if (installed) {
        next_sync = why ? now + 500 : 0;
        const unsigned has = tfp_render_slot_points_in(), prep = 1u << (TFP_WRITE_POINT_PREPARE - 1);
        if ((had ^ has) & prep)
          say("Arms: the render preparation's slot (application table +0x30) %s (Animated arms %s)", has & prep ? "in" : "out", animated ? "on" : "off");
        if (!had_skin && tfp_render_slot_skin_hooked())
          say("Arms: the skin matrix copy's hook in (exe+0x4f20b0, the early refill, Animated arms %s); it stays for the session", animated ? "on (round 85)" : "off");
        if (why && strcmp(why, told_sync)) snprintf(told_sync, sizeof told_sync, "%s", why), say("Refused: arms: %s", why);
      }
    }
    const TfpWritePointLive live = tfp_write_point_live(tfp_render_slot_points_in(), tfp_render_slot_skin_hooked(), want);
    reach_now = live.reach;
    if ((int)live.point != told_point) {
      tfp_render_slot_set_point(live.point), tfp_arm_drive_set_early_point(live.point != TFP_WRITE_POINT_DRAW);
      if (told_point >= 0) say("Arms: the arm drive writes %s (Animated arms %s)", tfp_write_point_name(live.point), animated ? "on" : "off");
      told_point = (int)live.point;
    }
    skin_default = live.early;
    { /* round 85: the copy hung from the eye's shoulders only where it is drawn (an earlier point than the draw) */
      const bool anchor = want.anchor && live.point != TFP_WRITE_POINT_DRAW && (anim_anchor_lever < 0 || anim_anchor_lever == 1);
      const bool socket_game = anim_socket_lever < 0 || anim_socket_lever == 1;
      tfp_arm_drive_set_anchor(anchor, socket_game, anim_left, anim_right);
      static int told_anchor = -1;
      const int now_anchor = anchor ? 1 + socket_game : 0;
      if (now_anchor != told_anchor) {
        if (told_anchor >= 0 || anchor)
          say("Arms: the copy of the body's arms %s", !anchor ? "as copied (round 85's shoulders off)"
              : socket_game ? "hung from shoulders fixed in the camera's frame, the weapon socket left the game's (round 85)"
                            : "hung from shoulders fixed in the camera's frame, the weapon socket written as copied (round 85, socket=write)");
        told_anchor = now_anchor;
      }
    }
    tfp_render_slot_set_skin_early(early_lever >= 0 ? early_lever == 1 : live.early);
    tfp_arm_drive_set_reach_quiet(quiet_lever >= 0 ? quiet_lever == 1 : live.early);
  } else reach_now = visible_hand_on;
  tfp_render_slot_tick();
  { /* While aiming the game's own aim pose shows (src/arm_weight.h): the copy fades out and back in 120 ms. */
    static float weight = 1; static uint64_t weighed;
    static bool aiming; /* the last tick's answer: kept when no witness can be asked (tfp_arm_aiming) */
    const TfpMotionRuntime *aim_motion = tfp_wire_motion_runtime(&wire);
    const bool active = aim_motion && aim_motion->state.phase == TFP_MOTION_PHASE_ACTIVE;
    const bool holding = wire.controller.holding;
    bool flags_read = false, flags_aim = false;
    if (wanted && !active && !holding) { /* no running lease, or a refused sample: the player's own flags, read here on the game thread */
      TfpOpsSnapshot player;
      TfpOpsText why;
      if (tfp_ops_player_snapshot(&wire.ops, &player, &why) == TFP_OPS_TRUE)
        flags_read = true, flags_aim = player.controller_active || player.shoulder_aim || player.aiming;
    }
    aiming = tfp_arm_aiming(active, active && (aim_motion->state.action == TFP_ACT_AIM || aim_motion->state.action == TFP_ACT_ADS), holding,
                            flags_read, flags_aim, wanted && aiming);
    { /* Round 80b (src/piece_drop.h): at the hip, with the lock's field of view over 90 degrees, the undergarment's arm pieces'
       * collar nodes lower; not while aiming (the eye is forward at the sight) */
      const double fov = tfp_locked_view_fov_lock(&wire) ? shown_fov_degrees() : 0;
      const bool lever = piece_try_mm >= 0;
      const float m = aiming ? 0 : lever ? (float)piece_try_mm / 1000 : (float)tfp_piece_drop_m(fov);
      const uint64_t sockets = lever ? piece_try_sockets : 0; /* 0: the rig nodes by name (tfp_piece_drop_takes_name) */
      tfp_arm_drive_set_piece_drop(m, sockets, lever ? piece_try_pieces : 0);
      static float told_m = -1;
      static uint64_t told_sockets;
      if (wanted && (m != told_m || sockets != told_sockets)) {
        told_m = m, told_sockets = sockets;
        uint32_t refs[8];
        uint8_t layers[8], slots[8];
        const unsigned units = tfp_arm_drive_arm_units(refs, layers, slots, 8);
        char list[200] = "";
        for (unsigned i = 0; i < units; ++i) {
          const size_t at = strlen(list);
          snprintf(list + at, sizeof list - at, "%s%u: 0x%x layer %u slot %u", i ? ", " : "", i, refs[i], layers[i], slots[i]);
        }
        say("Arms: wide view: the arm pieces' collar nodes (rig nodes %016llx, 0: by name) %.1f cm lower (field of view %.0f degrees%s%s); arm units %s",
            (unsigned long long)sockets, m * 100.0, fov, aiming ? ", aiming: none" : "", lever ? ", piece_drop_try.txt" : "", units ? list : "not bound");
      }
      static uint64_t next_count;
      if (wanted && now >= next_count) {
        next_count = now + 1000;
        TfpArmPieceDrop c;
        tfp_arm_drive_piece_drop_counts(&c);
        if (c.writes || c.refused || c.restored)
          say("Arms: wide view: %llu draws with collar nodes held lower (%llu held now), %llu written on %llu draws (the game had put its own back), "
              "%llu given back, %llu pieces refused", (unsigned long long)c.frames, (unsigned long long)c.held, (unsigned long long)c.nodes,
              (unsigned long long)c.writes, (unsigned long long)c.restored, (unsigned long long)c.refused);
      }
    }
    /* Round 78: sustained fire hides the copy as aiming does (src/arm_weight.h tfp_arm_fire_step): the body's recoil shook the
     * arms at the hip. The left mouse button, as the rest's gate reads it (the game's key bindings are not read). Round 78b:
     * automatic fire only, told by the kicks of the body's recoil (tfp_arm_kick_step) on the drive's newest frame. */
    static TfpArmFire fire;
    static TfpArmKick kick;
    static uint64_t kick_at;
    static uint32_t kick_frame;
    bool kicked = false;
    { float socket[3]; uint64_t at; uint32_t frame;
      if (tfp_arm_drive_body_socket(socket, &at, &frame) && frame != kick_frame) {
        kicked = tfp_arm_kick_step(&kick, socket, kick_at && at > kick_at ? (float)(at - kick_at) : 0);
        if (at > kick_at || !kick_at) kick_at = at;
        kick_frame = frame;
      } }
    const bool sustained = tfp_arm_fire_step(&fire, tfp_win_focused() && tfp_win_key_down(VK_LBUTTON), kicked, weighed ? (float)(now - weighed) : 0) &&
                           !shake_fire_off && !plant_carry;
    static bool told_sustained;
    if (wanted && sustained != told_sustained) {
      if (sustained) say("Arms: sustained fire (automatic: %d turns of the body's recoil %.0f ms or more into the hold, the fire button held %.0f ms): "
                         "the copy gives way to the game's own pose and its recoil", fire.late_kicks, (double)TFP_ARM_FIRE_SETTLE_MS, (double)fire.held_ms);
      else say("Arms: sustained fire over (%.0f ms after the button was let go): the copy comes back", (double)TFP_ARM_FIRE_LINGER_MS);
    }
    told_sustained = wanted && sustained;
    const bool hidden = tfp_arm_hidden(aiming, sustained);
    static bool was_wanted;
    if (wanted && !was_wanted) weight = hidden ? 0 : 1; /* the drive starts: nothing of it was shown, so there is nothing to fade from */
    was_wanted = wanted;
    weight = tfp_arm_weight_step(weight, hidden, weighed ? (float)(now - weighed) : 0); weighed = now;
    tfp_arm_drive_set(wanted, tfp_arm_drive_put_back(arms_keep, arms_restore), weight);
    /* Round 23: the left hand on the weapon's grip (src/offhand_grip.h): the option, the test switch, a handgun at the hip */
    tfp_arm_drive_set_grip(!grip_off && tfp_wire_settings_first_person_arms(&wire), tfp_wire_settings_sidearm(&wire));
    tfp_pose_set_sidearm(tfp_wire_settings_sidearm(&wire)); /* round 49e: for the "Reload rest:" line only */
    tfp_arm_drive_set_game_ik(!game_ik_off); /* round 42b: the game's IK target on a fitted grip (only while the grip runs) */
    tfp_arm_drive_set_game_ik_alone(ik_alone); /* round 63: and with the drive off */
    tfp_arm_drive_set_visible_hand(reach_now); /* round 67b: with the drive off, the rig's left arm reached onto a fitted grip (round 81: by default; its check: once the preparation's slot is in) */
    tfp_arm_drive_set_grip_thumb(!tfp_locked_view_foregrip_thumb_wrapped(&wire)); /* round 42b: "Foregrip thumb", Straight unless Wrapped */
  }
  { /* The resting weapon pose (src/arm_drive.h): the clock, whether this tick is a rest and in which stance, and the body's layer states.
     * The action alone is not a rest: a walk, hip fire, an ammo check and a melee are "idle" to it (src/action_select.c), and in the game
     * a reload was too. So also: the speed over the ground, the look pitch and the fire button (the left mouse button: the game's key
     * bindings are not read, so fire on another key is not seen). An ammo check, a melee and a reload that the game does not flag are
     * told from a rest by nothing here; the drive's own rule is for them (a measurement is kept only when a second one confirms it). */
    const TfpMotionRuntime *motion = tfp_wire_motion_runtime(&wire);
    const bool live = motion && motion->state.phase == TFP_MOTION_PHASE_ACTIVE && wire.log.has_lease && !wire.controller.holding;
    const TfpAct act = live ? motion->state.action : TFP_ACT_NONE;
    TfpArmRestSample sample = {.stance = act == TFP_ACT_IDLE ? TFP_ARM_REST_STAND : act == TFP_ACT_CROUCH ? TFP_ARM_REST_CROUCH
                                         : act == TFP_ACT_PRONE ? TFP_ARM_REST_PRONE : TFP_ARM_REST_NONE,
                               .fire = tfp_win_focused() && tfp_win_key_down(VK_LBUTTON)};
    if (live) {
      sample.has_speed = motion->state.has_speed, sample.speed = motion->state.speed;
      sample.has_pitch = motion->model.has_previous, sample.pitch = motion->model.previous.pitch; /* of the model's last sample: the camera's forward */
      sample.has_layers = motion->state.has_l1 && motion->state.has_l3 && motion->state.has_l14;
      sample.l1 = motion->state.l1, sample.l3 = motion->state.l3, sample.l14 = motion->state.l14;
    }
    static uint64_t told, next_rest;
    uint32_t key = 0;
    unsigned why = 0;
    const unsigned rest = tfp_arm_drive_rest_of(&sample, &key, &why);
#ifdef TFP_FEEL
    tfp_arm_drive_set_fire(sample.fire);
    /* Planted carry learns steady first-person wrists relative to the socket.
     * The body's rest alignment still needs a stationary, level view. */
    const bool learn_carry = !sample.fire && sample.has_speed && isfinite(sample.speed) &&
                             (!plant_stationary || why == TFP_ARM_WHY_REST || why == TFP_ARM_WHY_PITCH);
    tfp_arm_drive_set_planted(plant_carry && arms_live, sample.stance, learn_carry);
    tfp_arm_drive_set_sprinting(act == TFP_ACT_SPRINT);
    if (shake_trace) { /* round 78: the drawn weapon against the eye, every driven frame since the last tick */
      static bool told_shake;
      if (!told_shake) told_shake = true, tfp_arm_drive_set_shake_trace(true, tfp_camera_last_kick),
                       say("Test: shake_trace.txt: one \"Shake:\" line per driven frame (the drawn socket, the game's own, the rig's root, in the eye's frame; the body's socket in the anchor's; the eye's turn; the camera kick)");
      TfpArmShake ring[64];
      for (unsigned n; (n = tfp_arm_drive_shake_take(ring, 64));)
        for (unsigned i = 0; i < n; i++) {
          const TfpArmShake *k = &ring[i];
          say("Shake: f=%u t=%llu w=%.2f fire=%d act=%s drawn=%.4f,%.4f,%.4f r=%.2f,%.2f,%.2f own=%.4f,%.4f,%.4f r=%.2f,%.2f,%.2f root=%.4f,%.4f,%.4f "
              "body=%.4f,%.4f,%.4f r=%.2f,%.2f,%.2f eye=%.2f kick=%.2f,%.2f,%.2f torso_known=%d torso=%.4f,%.4f,%.4f tr=%.2f,%.2f,%.2f",
              k->frame, (unsigned long long)k->now, (double)k->weight, k->fire,
              live ? tfp_action_name(act) : "-", (double)k->drawn[0], (double)k->drawn[1], (double)k->drawn[2], (double)k->drawn[3], (double)k->drawn[4], (double)k->drawn[5],
              (double)k->own[0], (double)k->own[1], (double)k->own[2], (double)k->own[3], (double)k->own[4], (double)k->own[5], (double)k->root[0], (double)k->root[1],
              (double)k->root[2], (double)k->body[0], (double)k->body[1], (double)k->body[2], (double)k->body[3], (double)k->body[4], (double)k->body[5],
              (double)k->eye_turn, (double)k->kick[0], (double)k->kick[1], (double)k->kick[2], k->has_torso,
              (double)k->torso[0], (double)k->torso[1], (double)k->torso[2], (double)k->torso[3], (double)k->torso[4], (double)k->torso[5]);
        }
    }
    if (hand_trace) {
      TfpArmHands ring[32];
      for (unsigned n; (n = tfp_arm_drive_hand_take(ring, 32));)
        for (unsigned i = 0; i < n; ++i) {
          const TfpArmHands *sample = &ring[i];
          static const char *const names[] = {"receiver", "left_elbow", "left_wrist", "right_elbow", "right_wrist"};
          const float *const poses[] = {sample->receiver, sample->left_elbow, sample->left_wrist, sample->right_elbow, sample->right_wrist};
          char line[768];
          int at = snprintf(line, sizeof line, "Hands: frame=%llu tick=%llu weapon=%u animated=%d weight=%.2f point=%s plant=%d share=%.2f,%.2f skin=%d reload=%d",
                            (unsigned long long)sample->frame, (unsigned long long)sample->now, sample->weapon,
                            sample->animated, (double)sample->weight, sample->written ? "written" : "entry", sample->planted,
                            (double)sample->left_plant, (double)sample->right_plant, sample->skin, sample->reloading);
          for (unsigned p = 0; p < sizeof names / sizeof *names && at >= 0 && (size_t)at < sizeof line; ++p) {
            const float *pose = poses[p];
            at += snprintf(line + at, sizeof line - (size_t)at, " %s=%.6f,%.6f,%.6f/%.2f,%.2f,%.2f", names[p],
                           (double)pose[0], (double)pose[1], (double)pose[2], (double)pose[3], (double)pose[4], (double)pose[5]);
          }
          const char *const names_grip[] = {"grip_node", "grip_target", "grip_solved"};
          const float *const grip[] = {sample->grip_node, sample->grip_target, sample->grip_solved};
          const bool seen[] = {sample->has_grip, sample->has_reach, sample->has_reach};
          for (unsigned p = 0; p < sizeof seen / sizeof *seen && at >= 0 && (size_t)at < sizeof line; ++p) {
            if (!seen[p]) continue;
            at += snprintf(line + at, sizeof line - (size_t)at, " %s=%.6f,%.6f,%.6f", names_grip[p],
                           (double)grip[p][0], (double)grip[p][1], (double)grip[p][2]);
          }
          if (sample->has_reach && at >= 0 && (size_t)at < sizeof line)
            snprintf(line + at, sizeof line - (size_t)at, " anchor_limited=%d shift_limited=%d endpoint_limited=%d reload_path=%d raise_anchor_limited=%d carry_wrist_limited=%d",
                     sample->shoulder_anchor_limited, sample->shoulder_shift_limited, sample->endpoint_limited, sample->reload_path, sample->raise_anchor_limited, sample->carry_wrist_limited);
          if (!sample->written && sample->has_grip && isfinite(sample->native_grip_gap) && at >= 0 && (size_t)at < sizeof line)
            snprintf(line + at, sizeof line - (size_t)at, " native_grip_gap=%.6f reload_home_gap=%.6f reload_carry_gap=%.6f",
                     (double)sample->native_grip_gap, (double)sample->reload_home_gap, (double)sample->reload_carry_gap);
          say("%s melee=%d fire_down=%d", line, sample->melee, sample->fire_down);
          if (sample->has_mount_trace) {
            const char *const labels[] = {"camera", "eye", "root", "socket", "receiver"};
            const float *const frames[] = {sample->camera_world, sample->eye_world, sample->root_world,
                                          sample->socket_world, sample->receiver_world};
            at = snprintf(line, sizeof line, "HandMount: frame=%llu point=%s",
                          (unsigned long long)sample->frame, sample->written ? "written" : "entry");
            for (unsigned p = 0; p < sizeof labels / sizeof *labels && at >= 0 && (size_t)at < sizeof line; ++p) {
              const float *pose = frames[p];
              at += snprintf(line + at, sizeof line - (size_t)at, " %s=%.4f,%.4f,%.4f/%.2f,%.2f,%.2f", labels[p],
                             (double)pose[0], (double)pose[1], (double)pose[2], (double)pose[3], (double)pose[4], (double)pose[5]);
            }
            say("%s", line);
          }
          if (sample->has_camera_sample) {
            const TfpCameraDrawSample *camera = &sample->camera_sample;
            say("MountView: frame=%llu camera=%u sequence=%llu age_ms=%.3f mask=%08x wanted=%.4f,%.4f,%.4f shown=%.4f,%.4f,%.4f",
                (unsigned long long)sample->frame, camera->camera_unit, (unsigned long long)camera->sequence,
                camera->age_ms, camera->mask, (double)camera->wanted[0], (double)camera->wanted[1], (double)camera->wanted[2],
                (double)camera->shown[0], (double)camera->shown[1], (double)camera->shown[2]);
          }
          if (sample->has_vault_mount)
            say("VaultMount: frame=%llu offset=%.5f,%.5f,%.5f turn=%.3f", (unsigned long long)sample->frame,
                (double)sample->vault_offset[0], (double)sample->vault_offset[1], (double)sample->vault_offset[2],
                (double)sample->vault_turn_degrees);
        }
      TfpArmEjector samples[32];
      for (unsigned n; (n = tfp_arm_drive_ejector_take(samples, 32));)
        for (unsigned i = 0; i < n; ++i) {
          const TfpArmEjector *s = &samples[i];
          say("Ejector: tick=%llu weapon=%u animated=%d reload=%d fire_down=%d entry=(%.5f %.5f %.5f) written=(%.5f %.5f %.5f)",
              (unsigned long long)s->now, s->weapon, s->animated, s->reloading, s->fire_down,
              (double)s->entry[0], (double)s->entry[1], (double)s->entry[2],
              (double)s->written[0], (double)s->written[1], (double)s->written[2]);
        }
    }
#endif
    TfpArmDriveStats a;
    tfp_arm_drive_set_rest(now, rest, key);
    tfp_arm_drive_set_rest_why(why);
    tfp_arm_drive_stats(&a);
    if (a.align.count != told) told = a.align.count, say("Arms: %s", tfp_arm_drive_align_line(&a.align));
    if (arms_rest_trace || now >= next_rest) { /* once a second; with rest_trace.txt every tick that had a driven frame */
      TfpArmDriveRest seen;
      next_rest = now + 1000;
      tfp_arm_drive_rest_take(&seen);
      if (seen.frames) say("Rest: %s", tfp_arm_drive_rest_line(&seen));
    }
    { /* round 85: the copy hung from the eye's shoulders, once a second while it runs */
      static uint64_t next_anchor;
      if (now >= next_anchor) {
        next_anchor = now + 1000;
        TfpArmDriveAnchor seen;
        tfp_arm_drive_anchor_take(&seen);
        if (seen.frames) say("Arms: anchored copy: %s", tfp_arm_drive_anchor_line(&seen));
      }
    }
    { /* round 81: the reach's meshes for the early refill of the workers' skin messages, every tick (the feel build's block below
       * does the same with its levers); round 81's check: none without the early refill (Animated arms on), so the hook only forwards */
      uint64_t worlds[8];
      const unsigned n = skin_default && tfp_render_slot_skin_hooked() ? tfp_arm_drive_skin_worlds(worlds, 8) : 0;
      tfp_render_slot_set_skin_meshes(worlds, n);
    }
#ifdef TFP_FEEL
    if (arm_points) { /* round 69 lever (feel build, a test): arm_write_point.txt beside locked_view.json, read once a second */
      static uint64_t next_point;
      static int told_point = -1;
      if (now >= next_point) {
        char path[MAX_PATH + 32], text[32] = "";
        next_point = now + 1000;
        if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
          char *slash = strrchr(path, '\\');
          if (slash) {
            strcpy(slash + 1, "arm_write_point.txt");
            const size_t n = read_file(path, text, sizeof text - 1);
            text[n] = 0;
          }
        }
        const unsigned want = !strncmp(text, "anim", 4) ? TFP_WRITE_POINT_ANIM : !strncmp(text, "scene", 5) ? TFP_WRITE_POINT_SCENE
                            : !strncmp(text, "prepare", 7) ? TFP_WRITE_POINT_PREPARE : !strncmp(text, "end_before", 10) ? TFP_WRITE_POINT_END_BEFORE
                            : !strncmp(text, "end", 3) ? TFP_WRITE_POINT_END : !strncmp(text, "rig", 3) ? TFP_WRITE_POINT_RIG
                            : TFP_WRITE_POINT_DRAW;
        if ((int)want != told_point) {
          tfp_render_slot_set_point(want);
          tfp_arm_drive_set_early_point(want != TFP_WRITE_POINT_DRAW);
          say("Test: arm_write_point.txt: the arm drive writes %s", tfp_write_point_name(want));
          told_point = (int)want;
        }
      }
    }
    { /* round 74 (feel build, a test): the reach's meshes for the skin messages (reach_try.txt skin=on), every tick */
      uint64_t worlds[8];
      /* merge of rounds 81 and 82 (src/private_arms.h tfp_private_arms_skin_plan): the private arms, while shown, replace the
       * early refill for the arms they draw (the game's rig and its arm units are hidden): their own messages are counted, not
       * refilled, and the early refill is off that tick; not shown, round 81's refill of the game's rig as without them */
      const bool early_now = early_lever >= 0 ? early_lever == 1 : skin_default;
      const uint64_t private_worlds = pa.spawned && tfp_render_slot_skin_hooked() ? tfp_arm_drive_private_worlds() : 0;
      TfpPrivateSkinPlan plan = tfp_private_arms_skin_plan(skin_try || skin_default, early_now, pa.spawned, pa.shown, private_worlds != 0);
      unsigned n = 0;
      if (plan.meshes == TFP_PRIVATE_SKIN_REACH && tfp_render_slot_skin_hooked()) n = tfp_arm_drive_skin_worlds(worlds, 8);
      else if (plan.meshes == TFP_PRIVATE_SKIN_PRIVATE) worlds[0] = private_worlds, n = 1; /* round 82: the private arms' messages, counted only */
      if (!n && plan.meshes == TFP_PRIVATE_SKIN_REACH && private_worlds) /* round 82 as merged: no reach meshes known, the private arms' counted */
        worlds[0] = private_worlds, n = 1, plan = (TfpPrivateSkinPlan){TFP_PRIVATE_SKIN_PRIVATE, false, false};
      tfp_render_slot_set_skin_patch(plan.patch);
      tfp_render_slot_set_skin_early(plan.early); /* without the private arms the same as the tick above set (early_now) */
      tfp_render_slot_set_skin_meshes(worlds, n);
      static uint64_t next_skin;
      if (tfp_render_slot_skin_hooked() && now >= next_skin) {
        uint64_t worker, game, patched, unmatched;
        next_skin = now + 1000;
        tfp_render_slot_skin_counts(&worker, &game, &patched, &unmatched);
        uint64_t after_patched, after_left, probe[5];
        tfp_render_slot_skin_after_counts(&after_patched, &after_left);
        tfp_render_slot_skin_probe(probe);
        uint64_t early[3];
        tfp_render_slot_skin_early_counts(&early[0], &early[1], &early[2]);
        if (early[0] || early[1] || early[2])
          say("Skin: early: %llu workers' messages refilled as they were copied, from the last frame's reach on the rig's node 7 as found; %llu left; %llu nodes kept at the writes",
              (unsigned long long)early[0], (unsigned long long)early[1], (unsigned long long)early[2]);
        uint64_t matched, rejected, stale, scenes, ready_scenes;
        tfp_render_slot_skin_carry_counts(&matched, &rejected, &stale, &scenes, &ready_scenes);
        const uint64_t body = tfp_render_slot_skin_body_count();
        if (body && hand_trace) say("Skin: body-mounted sleeves refilled %llu worker messages", (unsigned long long)body);
        if (matched || rejected || stale || scenes)
          say("Skin: carry: matched=%llu rejected=%llu unchecked=%llu scenes=%llu ready=%llu",
              (unsigned long long)matched, (unsigned long long)rejected, (unsigned long long)stale,
              (unsigned long long)scenes, (unsigned long long)ready_scenes);
        const char *applied = tfp_render_slot_apply_line();
        if (applied) say("Skin: applied: %s", applied);
        if (probe[0] || probe[1] || probe[2] || probe[3] || probe[4])
          say("Skin: pools: the workers' messages at the write %llu in the world's current pool, %llu in an earlier one, %llu already read by the render side; "
              "%llu read once the draw returned; %llu queues not readable", (unsigned long long)probe[0], (unsigned long long)probe[1],
              (unsigned long long)probe[2], (unsigned long long)probe[3], (unsigned long long)probe[4]);
        if (worker || game || patched || unmatched)
          say("Skin: %u meshes; messages recorded: %llu by the workers, %llu by the game thread; %llu of the game's refilled with the reach's matrices, %llu left; "
              "after the draw %llu refilled, %llu left; %s",
              n, (unsigned long long)worker, (unsigned long long)game, (unsigned long long)patched, (unsigned long long)unmatched,
              (unsigned long long)after_patched, (unsigned long long)after_left, tfp_render_slot_skin_sample());
      }
    }
    { /* round 74 probe (feel build, a test): copy_watch.txt in the user's folder (beside locked_view.json), read once a second;
       * when its text changes to something not empty, the drawn left hand's translations (the glove's bone, the rig's hand) are
       * watched for one second with the debug registers of every thread (src/copy_watch.h); copy_watch.tsv beside it */
      static uint64_t next_watch;
      static char told_watch[40] = "";
      char path[MAX_PATH + 32] = "";
      bool have_path = false;
      if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
        char *slash = strrchr(path, '\\');
        if (slash) have_path = true, slash[1] = 0;
      }
      if (have_path && tfp_copy_watch_active()) {
        char out[MAX_PATH + 32];
        snprintf(out, sizeof out, "%scopy_watch.tsv", path);
        const char *line = tfp_copy_watch_tick(out);
        if (line) say("Test: copy_watch.txt: %s", line);
      } else if (have_path && now >= next_watch) {
        char file[MAX_PATH + 32], text[40] = "";
        next_watch = now + 1000;
        snprintf(file, sizeof file, "%scopy_watch.txt", path);
        const size_t n = read_file(file, text, sizeof text - 1);
        text[n] = 0;
        if (strcmp(text, told_watch)) {
          snprintf(told_watch, sizeof told_watch, "%s", text);
          if (text[0]) {
            uint64_t at[2] = {0, 0};
            unsigned long long given = 0;
            /* "at 0x...": that address (8-aligned) alone instead of the hand's */
            const unsigned count = !strncmp(text, "at ", 3) && sscanf(text + 3, "%llx", &given) == 1 && given ? (at[0] = given, 1u) : tfp_arm_drive_watch_targets(at);
            const char *why = count ? tfp_copy_watch_arm(at, count, 1000) : "the reach's units are not known (no reach on a fitted grip now)";
            if (why) say("Test: copy_watch.txt: not armed: %s", why);
            else say("Test: copy_watch.txt: watching %s%#llx and the rig's hand %#llx for 1 s (point: %s)", count > 1 ? "the glove's bone " : "",
                     (unsigned long long)at[0], (unsigned long long)at[count - 1], tfp_write_point_name(tfp_render_slot_point()));
          }
        }
      }
    }
    private_arms_tick(now); /* round 82 (a test): the private arms */
    arm_shadow_tick(now); /* 2026-12-07: the arms in the player's shadow */
    { /* round 85 lever (feel build, a test): anim_try.txt in the user's folder (beside locked_view.json), read once a second:
       * point=draw|prepare, anchor=on|off, socket=game|write, left=X,Y,Z, right=X,Y,Z; a word left out, or no file: the default */
      static uint64_t next_anim;
      static char told_anim[160] = "\x01";
      if (now >= next_anim) {
        char path[MAX_PATH + 32], text[160] = "";
        next_anim = now + 1000;
        if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
          char *slash = strrchr(path, '\\');
          if (slash) {
            strcpy(slash + 1, "anim_try.txt");
            const size_t n = read_file(path, text, sizeof text - 1);
            text[n] = 0;
          }
        }
        for (char *c = text; *c; ++c) if (*c == '\r' || *c == '\n') *c = ' ';
        if (strcmp(text, told_anim)) {
          anim_point_lever = strstr(text, "point=prepare") ? 1 : strstr(text, "point=draw") ? 0 : -1;
          anim_anchor_lever = strstr(text, "anchor=on") ? 1 : strstr(text, "anchor=off") ? 0 : -1;
          anim_socket_lever = strstr(text, "socket=game") ? 1 : strstr(text, "socket=write") ? 0 : -1;
          static const double le[3] = TFP_ARM_ANCHOR_LEFT_EYE, re[3] = TFP_ARM_ANCHOR_RIGHT_EYE;
          memcpy(anim_left, le, sizeof le), memcpy(anim_right, re, sizeof re);
          const char *l = strstr(text, "left="), *r = strstr(text, "right=");
          if (l) sscanf(l + 5, "%lf,%lf,%lf", &anim_left[0], &anim_left[1], &anim_left[2]);
          if (r) sscanf(r + 6, "%lf,%lf,%lf", &anim_right[0], &anim_right[1], &anim_right[2]);
          say("Test: anim_try.txt: \"%s\" (point %d, anchor %d, socket %d; -1: the default; left shoulder %.3f %.3f %.3f, right %.3f %.3f %.3f of the eye)", text,
              anim_point_lever, anim_anchor_lever, anim_socket_lever, anim_left[0], anim_left[1], anim_left[2], anim_right[0], anim_right[1], anim_right[2]);
          snprintf(told_anim, sizeof told_anim, "%s", text);
        }
      }
    }
    { /* round 70 lever (feel build, a test): reach_try.txt in the user's folder (beside locked_view.json), read once a second:
       * words "pole=hint|pose", "hold=node|natural", "thumb=up|forward" set the reach's style with Animated arms off
       * (tfp_arm_drive_set_reach_style); a word left out, or no file: the default */
      static uint64_t next_style;
      static char told_style[120] = "\x01";
      if (now >= next_style) {
        char path[MAX_PATH + 32], text[120] = "";
        next_style = now + 1000;
        if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
          char *slash = strrchr(path, '\\');
          if (slash) {
            strcpy(slash + 1, "reach_try.txt");
            const size_t n = read_file(path, text, sizeof text - 1);
            text[n] = 0;
          }
        }
        if (strcmp(text, told_style)) {
          const unsigned pole = strstr(text, "pole=pose") ? TFP_REACH_POLE_POSE : strstr(text, "pole=hint") ? TFP_REACH_POLE_FIXED
                              : strstr(text, "pole=eye") ? TFP_REACH_POLE_EYE : TFP_REACH_POLE;
          const bool hold = strstr(text, "hold=natural") ? true : strstr(text, "hold=node") ? false : TFP_REACH_NATURAL_HOLD;
          const bool thumb = strstr(text, "thumb=forward") ? true : strstr(text, "thumb=up") ? false : TFP_REACH_THUMB_FORWARD;
          tfp_arm_drive_set_reach_style(pole, hold, thumb);
          double eye[3] = TFP_REACH_SHOULDER_EYE;
          const char *anchor = strstr(text, "anchor=");
          if (anchor) sscanf(anchor + 7, "%lf,%lf,%lf", &eye[0], &eye[1], &eye[2]);
          const bool rig_shoulder = strstr(text, "shoulder=rig") != NULL || (!strstr(text, "shoulder=eye") && !TFP_REACH_SHOULDER_ANCHORED);
          tfp_arm_drive_set_reach_shoulder(rig_shoulder ? NULL : eye);
          const bool keep = strstr(text, "put_back=next") ? true : strstr(text, "put_back=draw") ? false : TFP_REACH_KEEP;
          tfp_arm_drive_set_reach_keep(keep);
          const bool tree = !strstr(text, "tree=off"); /* round 73: the gun's units brought up to date after this mod's writes */
          tfp_arm_drive_set_tree_refresh(tree);
          unsigned wait = 0; /* round 73: a wait before the write at the render preparation (a test of the flicker's race) */
          const char *wait_at = strstr(text, "wait_us=");
          if (wait_at) sscanf(wait_at + 8, "%u", &wait);
          tfp_render_slot_set_wait_us(wait);
          /* round 74: the game's skin messages of the reach's meshes given the reach; round 81: skin=on (and skin=all) refill them at the
           * write (late: the render side has mostly taken them), skin=early as they are copied (the default with the reach; no skin=
           * word keeps the default) */
          skin_try = strstr(text, "skin=on") != NULL || strstr(text, "skin=all") != NULL || strstr(text, "skin=early") != NULL;
          const bool late = strstr(text, "skin=on") != NULL || strstr(text, "skin=all") != NULL;
          early_lever = strstr(text, "skin=early") ? 1 : strstr(text, "skin=") ? 0 : -1; /* round 81's check: the tick applies it over the default */
          const bool early = early_lever >= 0 ? early_lever == 1 : skin_default;
          skin_hold = strstr(text, "skin_hook=out") != NULL; /* round 81's check: the hook kept out (if not in yet), for the cost's comparison */
          tfp_render_slot_set_skin_late(late), tfp_render_slot_set_skin_early(early);
          tfp_render_slot_set_skin_all(strstr(text, "skin=all") != NULL); /* round 81: the put-back's messages too */
          tfp_render_slot_set_apply_probe(strstr(text, "probe=apply") != NULL); /* round 81: the render side's queues read before applying */
          quiet_lever = strstr(text, "put_back=locals") ? 1 : strstr(text, "put_back=update") ? 0 : arm_points ? (int)TFP_REACH_QUIET : -1;
          const bool quiet = quiet_lever >= 0 ? quiet_lever == 1 : skin_default;
          tfp_arm_drive_set_reach_quiet(quiet); /* round 81 */
          say("Test: reach_try.txt: the reach's put-back after the draw %s; the put-back's skin messages %s", quiet ? "writes the records only (put_back=locals; round 81)" : "writes the records and updates the rig and its arm units",
              strstr(text, "skin=all") ? "refilled with the reach's matrices (skin=all; round 81)" : "left as the game made them");
          say("Test: reach_try.txt: the workers' skin messages of the reach's meshes %s%s", early ? "are refilled as they are copied, from the last frame's reach on the rig's node 7 (round 81)" : "are left as the game copied them",
              late ? "; at the write they are refilled from the reach's meshes' own world matrices (skin=on; round 75)" : "");
          if (skin_hold) say("Test: reach_try.txt: skin_hook=out: the skin matrix copy's hook %s (round 81's check: the cost's comparison)",
                             tfp_render_slot_skin_hooked() ? "is in already and stays for the session (only the early refill stops)" : "is kept out, and so the early refill");
          say("Test: reach_try.txt: the gun's units %s; %u us waited before the write at the render preparation",
              tree ? "brought up to date after this mod's writes (round 73)" : "not brought up to date (tree=off, as up to round 72)", wait);
          say("Test: reach_try.txt: the reach's writes go back %s", keep ? "before the next write (kept past the draw: round 71)" : "after the draw");
          say("Test: reach_try.txt: the shoulder %s", rig_shoulder ? "the rig's own" : "anchored to the eye");
          if (!rig_shoulder) say("Test: reach_try.txt: the shoulder at %.3f right, %.3f forward, %.3f up of the eye", eye[0], eye[1], eye[2]);
          say("Test: reach_try.txt: the reach with Animated arms off: elbow %s, hand %s, straight thumb %s",
              pole == TFP_REACH_POLE_EYE ? "down and out from the eye" : pole == TFP_REACH_POLE_POSE ? "on the game's side" : "on the fixed pole",
              hold ? "turned to the forearm (natural hold)" : "on the grip node's own frame", thumb ? "forward beside the handle" : "up the handle");
          snprintf(told_style, sizeof told_style, "%s", text);
        }
      }
    }
    { /* round 68 lever (feel build, a test): grip_try.txt in the user's folder (beside locked_view.json), read once a second:
       * 9 to 14 numbers, the hand's pose on a fitted grip (src/grip_pose.h: X along R F U, Z along R F U, the wrist from the
       * node along R F U) then the curls (pinky ring middle index) and the thumb turn (the rest TFP_GRIP_POSE_NODE's). "node",
       * anything else or no file: the grip node's own frame, as up to round 67. Round 68 found that no turn written here is
       * drawn (the spec); the lever is for the round that finds a write the screen shows. */
      static uint64_t next_try_pose;
      static char told_pose[200] = "\x01";
      if (now >= next_try_pose) {
        char path[MAX_PATH + 32], text[200] = "";
        next_try_pose = now + 1000;
        if (user_file_path(path, sizeof path, TFP_SETTINGS_FILE, false)) {
          char *slash = strrchr(path, '\\');
          if (slash) {
            strcpy(slash + 1, "grip_try.txt");
            const size_t n = read_file(path, text, sizeof text - 1);
            text[n] = 0;
          }
        }
        if (strcmp(text, told_pose)) {
          TfpGripPose p = TFP_GRIP_POSE_NODE;
          double v[14];
          int got = sscanf(text, "%lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9],
                           &v[10], &v[11], &v[12], &v[13]);
          if (!strncmp(text, "node", 4)) tfp_arm_drive_set_grip_pose(NULL), say("Test: grip_try.txt: the hand on the grip node's own frame (as without the file)");
          else if (got >= 9) {
            memcpy(p.x, v, sizeof p.x), memcpy(p.z, v + 3, sizeof p.z), memcpy(p.at, v + 6, sizeof p.at);
            for (int i = 0; i < 4 && 9 + i < got; i++) p.curl[i] = v[9 + i];
            if (got >= 14) p.thumb_turn = v[13];
            tfp_arm_drive_set_grip_pose(&p);
            say("Test: grip_try.txt: the hand's pose X(%.2f %.2f %.2f) Z(%.2f %.2f %.2f) @(%.3f %.3f %.3f) curls %.0f %.0f %.0f %.0f thumb %.0f", p.x[0], p.x[1], p.x[2],
                p.z[0], p.z[1], p.z[2], p.at[0], p.at[1], p.at[2], p.curl[0], p.curl[1], p.curl[2], p.curl[3], p.thumb_turn);
          } else {
            tfp_arm_drive_set_grip_pose(NULL);
            if (told_pose[0] != 1) say("Test: grip_try.txt: gone or unread; the hand on the grip node's own frame again");
          }
          snprintf(told_pose, sizeof told_pose, "%s", text);
        }
      }
    }
#endif
    { /* the grip: once a second while it runs, and once whenever it lets go of the grip for another reason */
      static uint64_t next_grip;
      static uint32_t told_state = UINT32_MAX;
      TfpArmDriveGrip g;
      if (now >= next_grip) {
        next_grip = now + 1000;
        tfp_arm_drive_grip_take(&g);
        if (g.frames) say("Grip: %s", tfp_arm_drive_grip_line(&g));
        if (g.frames) say("Grip: gate: %s", tfp_arm_drive_grip_gate_line(&g)); /* round 38b: why it holds or lets go */
        const char *drawn = g.frames ? tfp_arm_drive_grip_drawn_line(&g) : NULL; /* round 36b: the hand as drawn, a line of its own */
        if (drawn) say("Grip: %s", drawn);
        const char *ik = tfp_arm_drive_grip_ik_line(&g); /* round 42b: where the game's IK target is (the target only, round 67) */
        if (ik) say("Grip: IK target: %s", ik);
        { /* round 67: the hand that is drawn, measured at the hook's entry, after this mod's writes and once the draw returned.
           * Round 67b: both lines only in a second with a fitted grip node; with none, one line when that starts */
          static bool told_none;
          TfpArmDriveVisible v;
          tfp_arm_drive_visible_take(&v);
          const unsigned parts = tfp_arm_drive_visible_parts(&v, &told_none);
          const char *seen = parts ? tfp_arm_drive_visible_line(&v, 0) : NULL, *more = parts > 1 ? tfp_arm_drive_visible_line(&v, 1) : NULL;
          if (seen) say("Grip: visible hand: %s", seen);
          if (more) say("Grip: visible hand, glove and gun: %s", more);
          const char *frames = parts > 1 ? tfp_arm_drive_visible_frames_line(&v) : NULL; /* round 68 */
          if (frames) say("Grip: frames in the gun's (X right, Y forward, Z up): %s", frames);
          const char *arm = parts > 1 ? tfp_arm_drive_visible_arm_line(&v) : NULL; /* round 70 */
          if (arm) say("Grip: arm in the camera's (right, forward, up): %s", arm);
          const char *drift = tfp_arm_drive_visible_float_line(&v); /* round 73 */
          if (drift) say("Grip: float: %s", drift);
        }
        const char *units = g.frames ? tfp_arm_drive_grip_units_line(&g, true) : NULL; /* round 36: whenever the gun's units change */
        if (units) say("Grip: %s", units);
        if (g.frames && g.state != told_state && g.state != TFP_ARM_GRIP_HELD && g.state != TFP_ARM_GRIP_EASING)
          say("Grip: left as the body holds it: %s", tfp_arm_drive_grip_state_name(g.state));
        if (g.frames) told_state = g.state;
      }
    }
  }
  if (hooked) {
    if (!tfp_render_slot_installed() && now >= next_try) {
      next_try = now + 500;
      const char *why = tfp_render_slot_install();
      if (!why) say("Arms: render hook in (application table +0x28, was the world renderer exe+0x318150)%s",
                    arm_points ? "; with it update_animations (WorldAPI +0x3f0), update_scene (+0x420), the main update's end (+0x30), the render preparation (application +0x30) the code hook after the first-person rig's update (game+0x127a420) and the one on the skin matrix copy (exe+0x4f20b0), pins matched: arm_points.txt"
                    : (tfp_render_slot_points_in() & (1u << (TFP_WRITE_POINT_PREPARE - 1)))
                        ? (tfp_render_slot_skin_hooked() ? "; with it the render preparation (application table +0x30, was exe+0x318090), where the reach with Animated arms off writes, and the skin matrix copy's hook (exe+0x4f20b0, the early refill)"
                                                         : "; with it the render preparation (application table +0x30, was exe+0x318090), where the reach with Animated arms off writes")
                        : "");
      else if (strcmp(why, arms_refusal)) { /* one line per reason, not one per try */
        snprintf(arms_refusal, sizeof arms_refusal, "%s", why);
        say("Refused: arms: the render hook was not put in: %s", why);
      }
    }
  } else if (tfp_render_slot_installed() && tfp_arm_drive_release()) {
    tfp_render_slot_remove(); /* round 74: the rig hook (arm_points.txt) stays in its chain and only forwards from here (see the unload) */
    say("Arms: render hook out; the first-person rig holds the game's own joint values");
  }
  const TfpWinHook *hook = tfp_render_slot_hook();
  if (hook->first_thread && !hook_fired_told) {
    hook_fired_told = true;
    say("Hook: primary draw first passed on thread %lu, called from game+%#llx (the tick is thread %lu)", (unsigned long)hook->first_thread,
        (unsigned long long)(hook->first_return - tfp_win_game()), (unsigned long)GetCurrentThreadId());
  }
  if (now < next_note) return;
  next_note = now + 1000;
  TfpArmDriveStats s;
  tfp_arm_drive_stats(&s);
  if (s.crouch_frames != before.crouch_frames || s.crouch_restores != before.crouch_restores ||
      s.crouch_refused != before.crouch_refused) {
    say("Crouch pose: frames=%llu restored=%llu refused=%llu angle=%.3f",
        (unsigned long long)s.crouch_frames, (unsigned long long)s.crouch_restores,
        (unsigned long long)s.crouch_refused, (double)s.crouch_degrees);
    before.crouch_frames = s.crouch_frames;
    before.crouch_restores = s.crouch_restores;
    before.crouch_refused = s.crouch_refused;
  }
  if (s.frames != before.frames || s.refused != before.refused || s.idle != before.idle || s.restores != before.restores) {
    say("Arms: +%llu frames driven, %llu joints, %llu pieces refreshed, binds %llu, refused %llu (%s); +%llu frames in another camera, %u joints held",
        (unsigned long long)(s.frames - before.frames), (unsigned long long)(s.joints - before.joints), (unsigned long long)(s.pieces - before.pieces),
        (unsigned long long)s.binds, (unsigned long long)(s.refused - before.refused),
        s.refused != before.refused ? tfp_arm_drive_reason_name(s.reason) : "none", (unsigned long long)(s.idle - before.idle), (unsigned)s.owned);
    if (s.redressed != before.redressed) /* round 83 */
      say("Arms: the body was re-dressed under the same rig %llu time(s): its arm pieces read again (the collar drop's records of the old ones given back)",
          (unsigned long long)(s.redressed - before.redressed));
    before = s;
  }
  /* Round 28: every second, whatever the arm stats did (they were the only trigger up to 0.6.0-feel.59, so seconds with
   * the drive idle were folded into the next line): what the mod costs, then the Perf line. */
  { /* what the mod costs: its tick and the arm drive's part of the draw, per frame, in the second just past */
    uint64_t drawn = 0; double mean = 0, most = 0;
    tfp_render_slot_cost(&drawn, &mean, &most);
    LARGE_INTEGER rate; QueryPerformanceFrequency(&rate);
    const double us = rate.QuadPart ? 1e6 / (double)rate.QuadPart : 0;
    uint64_t draws = 0, missed = 0, refused = 0, off_thread = 0; /* round 71: draws that show the game's own pose */
    tfp_render_slot_misses(&draws, &missed, &refused, &off_thread);
    const uint64_t kept = tfp_arm_drive_kept_take();
    char hook_line[400], frame_line[120]; /* round 81's check: the skin copy hook's cost on the workers, the frame times */
    tfp_render_slot_hook_cost_line(hook_line, sizeof hook_line, draws);
    tfp_render_slot_frame_line(frame_line, sizeof frame_line);
    say("Cost: tick %.0f us mean, %.0f us largest over %ld ticks; arms in the draw %.0f us mean, %.0f us largest over %llu frames; "
        "write point: %llu primary draws, %llu without the chosen point's write before them (the game's own pose drawn), %llu calls of the "
        "point refused, %llu draws off the game thread, the reach kept past %llu; %s; %s",
        tick_cost_count ? (double)tick_cost_total * us / (double)tick_cost_count : 0, (double)tick_cost_max * us, (long)tick_cost_count, mean, most,
        (unsigned long long)drawn, (unsigned long long)draws, (unsigned long long)missed, (unsigned long long)refused, (unsigned long long)off_thread,
        (unsigned long long)kept, hook_line, frame_line);
    { /* round 72: the frame's points in time (src/render_slot.h tfp_render_slot_timing) */
      double gap_mean[4], gap_most[4];
      tfp_render_slot_timing(gap_mean, gap_most);
      say("Timing: update_animations to update_scene %.0f us mean (%.0f largest), to the render preparation %.0f (%.0f), to the primary draw %.0f (%.0f), "
          "the draw %.0f (%.0f); -1: not measured",
          gap_mean[0], gap_most[0], gap_mean[1], gap_most[1], gap_mean[2], gap_most[2], gap_mean[3], gap_most[3]);
    }
    /* the Perf line: the same ticks in sections, the vignette's entity copy, and what was counted in the second */
    static uint64_t told_counts[TFP_WIN_COUNTS], told_calls, told_logs, told_say;
    static uint32_t told_scans;
    TfpPerfSecond p;
    uint64_t counts[TFP_WIN_COUNTS], calls = 0, logs = 0;
    memset(&p, 0, sizeof p);
    p.ticks = (uint32_t)tick_cost_count;
    for (int i = 0; i < TFP_PERF_SECTIONS; i++) {
      p.mean_us[i] = tick_cost_count ? (double)perf_total[i] * us / (double)tick_cost_count : 0;
      p.most_us[i] = (double)perf_most[i] * us;
      perf_total[i] = perf_most[i] = 0;
    }
    tfp_win_effects_last_scan(&p.scan_entries, &p.scan_us, &p.scan_worst_us);
    const uint32_t scans = tfp_win_effects_scans();
    p.scans = scans - told_scans, told_scans = scans;
    tfp_win_counts(counts);
    eng_counts(&calls, &logs);
    p.host_writes = (uint32_t)(counts[TFP_WIN_COUNT_HOST_WRITE] - told_counts[TFP_WIN_COUNT_HOST_WRITE]);
    p.process_writes = (uint32_t)(counts[TFP_WIN_COUNT_PROCESS_WRITE] - told_counts[TFP_WIN_COUNT_PROCESS_WRITE]);
    p.queries = (uint32_t)(counts[TFP_WIN_COUNT_QUERY] - told_counts[TFP_WIN_COUNT_QUERY]);
    p.engine_calls = (uint32_t)(calls - told_calls);
    p.log_lines = (uint32_t)(counts[TFP_WIN_COUNT_LOG] - told_counts[TFP_WIN_COUNT_LOG] + (logs - told_logs) + (say_lines - told_say));
    memcpy(told_counts, counts, sizeof counts), told_calls = calls, told_logs = logs, told_say = say_lines;
    char line[700];
    tfp_perf_line(line, sizeof line, &p);
    say("%s", line);
    { /* round 32: the frame in laps, over the same ticks */
      double mean[TFP_LAPS], most[TFP_LAPS];
      for (int i = 0; i < TFP_LAPS; i++) {
        mean[i] = tick_cost_count ? (double)lap_total[i] * us / (double)tick_cost_count : 0;
        most[i] = (double)lap_most[i] * us;
        lap_total[i] = lap_most[i] = 0;
      }
      tfp_perf_frame_line(line, sizeof line, mean, most);
      say("%s", line);
    }
    { /* round 35: on_update in parts, and every snapshot call's time, over the same ticks */
      double mean[TFP_UPDS], most[TFP_UPDS];
      for (int i = 0; i < TFP_UPDS; i++) {
        mean[i] = tick_cost_count ? (double)part_total[i] * us / (double)tick_cost_count : 0;
        most[i] = (double)part_most[i] * us;
        part_total[i] = part_most[i] = 0;
      }
      tfp_perf_update_line(line, sizeof line, mean, most, tick_cost_count ? (double)snap_total * us / (double)tick_cost_count : 0,
                           (double)snap_most * us);
      snap_total = snap_most = 0;
      say("%s", line);
    }
    { /* round 32: what the backend did in the second, and the shadow memo (src/backend_ops.h TfpOpsPerf); round 35: the
       * memo live (the default since round 40; memo_off.txt: the shadow) */
      static uint64_t told_reads, told_takes[3], told_tables, told_invokes, told_bodies, told_memo[3][3], told_moved;
      static uint64_t told_served[3], told_checked[3], told_saved;
      static bool told_mismatch, told_off;
      const TfpOpsPerf *o = &wire.ops.perf;
      TfpPerfSnapshots n;
      memset(&n, 0, sizeof n);
      n.reads = perf_delta(o->reads, &told_reads);
      for (int m = 0; m < 3; m++) {
        n.takes[m] = perf_delta(o->takes[m], &told_takes[m]);
        n.calls[m] = perf_delta(o->memo_calls[m], &told_memo[0][m]);
        n.hits[m] = perf_delta(o->memo_hits[m], &told_memo[1][m]);
        n.mismatches[m] = perf_delta(o->memo_mismatches[m], &told_memo[2][m]);
      }
      n.tables = perf_delta(wire.snap_next, &told_tables);
      n.invokes = perf_delta(o->invokes, &told_invokes), n.invoke_bodies = perf_delta(o->invoke_bodies, &told_bodies);
      n.moved = perf_delta(o->memo_moved, &told_moved);
      n.memo = tfp_wire_memo_state(&wire);
      if (n.memo != TFP_PERF_MEMO_SHADOW) {
        for (int m = 0; m < 3; m++)
          n.served[m] = perf_delta(o->memo_served[m], &told_served[m]), n.checked[m] = perf_delta(o->memo_checked[m], &told_checked[m]);
        n.saved_reads = perf_delta(o->memo_saved_reads, &told_saved);
      }
      tfp_perf_snapshots_line(line, sizeof line, &n);
      say("%s", line);
      if (wire.memo_on && !told_off && (o->off.has || wire.memo_off)) { /* round 35: the check that turned it off, once */
        told_off = told_mismatch = true;
        if (o->off.has) tfp_perf_memo_off_line(line, sizeof line, o->off.mode, o->off.moved, o->off.field, o->off.offset, o->off.epoch);
        else
          tfp_perf_memo_off_line(line, sizeof line, wire.memo_off_cause.mode, wire.memo_off_cause.moved, wire.memo_off_cause.field,
                                 wire.memo_off_cause.offset, wire.memo_off_cause.epoch);
        say("%s", line);
      }
      if (o->first.has && !told_mismatch) {
        told_mismatch = true;
        tfp_perf_mismatch_line(line, sizeof line, o->first.mode, o->first.field, o->first.offset, o->first.epoch);
        say("%s", line);
      }
    }
    tick_cost_total = tick_cost_max = 0, tick_cost_count = 0;
  }
}
#endif

/* The entity records, the entity maps and the player fields, read once from the game's code before anything reads
 * them (src/entity_fields.h): HellForge 0.5 moves the records out of the EntityManager, a mod may move the player
 * lists. A cold page waits; an instruction that is not the reviewed one, or values that do not hold together, refuse
 * the session: nothing reads those fields at a guessed place. */
static bool fields_ready(void) {
  char why[200], line[400];
  TfpFieldsResult r = tfp_win_resolve_fields(why, sizeof why);
  if (r == TFP_FIELDS_UNREADABLE) {
    if (!told_fields_waiting) told_fields_waiting = true, say("Waiting: %s", why);
    return false;
  }
  if (r != TFP_FIELDS_OK) {
    char text[320];
    snprintf(text, sizeof text, "the entity and player fields could not be read from the game's code: %s", why);
    refuse(text);
    return false;
  }
  tfp_fields_describe(tfp_win_fields(), line, sizeof line);
  say("Ready: fields read from the game's code: %s", line);
#ifdef TFP_FEEL
  tfp_pose_set_entity_fields(tfp_win_fields());
#endif
  return true;
}
#ifdef TFP_FEEL
#include "seat_log.h"
/* Round 38 (src/seat_log.h): once a second while the lock shows first person from an exosuit's seat or glides out. */
static bool see_through_cockpit_now(void) { return tfp_locked_view_see_through_cockpit(&wire); }
static void seat_note(void) {
  static TfpCameraSeatStats told; static TfpArmDriveStats arms_told;
  TfpCameraSeatStats c; tfp_camera_seat_stats(&c);
  TfpArmDriveStats a; tfp_arm_drive_stats(&a);
  TfpWireSeat w;
  if (c.frames != told.frames && tfp_wire_engine_seat(&wire, &w)) {
    TfpSeatLine l = {c.frames - told.frames, c.refused - told.refused, c.glided - told.glided, c.settled, c.gliding, c.hands,
                     {c.offset[0], c.offset[1], c.offset[2]}, {c.left[0], c.left[1], c.left[2]}, {c.right[0], c.right[1], c.right[2]},
                     w.see_through, w.suit, w.how, w.searches, w.hidden, w.limbs, w.cockpit, a.frames - arms_told.frames, a.idle - arms_told.idle, w.gear};
    char line[700];
    tfp_seat_line(line, sizeof line, &l);
    say("%s", line);
  }
  told = c; arms_told = a;
}
#endif
static void start(void) {
  TfpOpsHost memory;
  TfpWirePlatform platform;
  TfpWireHelpers helpers;
  TfpRtValue r[2];
  tfp_win_hosts(&memory, &platform, &helpers);
#ifdef TFP_FEEL
  tfp_win_pose_hosts();
#endif
  tfp_wire_init(&wire, &memory, &platform, &helpers);
  wire.mouse_source = tfp_win_mouse_source;
  tfp_camera_set_clear(true); /* round 44: the head camera's eye kept in front of the head (src/camera_clear.h); clear_off.txt below */
#ifdef TFP_FEEL
  tfp_arm_drive_set_plant_melee(true);
  tfp_arm_drive_set_fitted_reload_return(true);
  swap_exit_supported = true;
  swap_sleeves_on = true;
  tfp_camera_set_scope_exit(true);
  tfp_camera_set_low_hip_exit(true);
  tfp_camera_set_low_holster_glide(true);
  tfp_camera_set_crouch_entry_rebase(true);
  tfp_camera_set_crouch_entry_damping(true);
#endif
  {
    /* Test switch: a file "head_parts.txt" beside the DLL holding one hex digit 1-f (bit 0 head, 1 torso, 2 shoulders,
     * 3 the cape slot, round 80; f is the default, 7 retail). */
    char parts_path[MAX_PATH];
    HMODULE self_module;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(void *)read_settings, &self_module)) {
      DWORD length = GetModuleFileNameA(self_module, parts_path, MAX_PATH);
      char *slash = length && length < MAX_PATH - 20 ? strrchr(parts_path, '\\') : NULL;
      if (slash) {
        strcpy(slash + 1, "head_parts.txt");
        FILE *parts_file = fopen(parts_path, "r");
        int digit = parts_file ? fgetc(parts_file) : EOF;
        if (parts_file) fclose(parts_file);
        strcpy(slash + 1, "arms_on.txt");
        FILE *arms_file = fopen(parts_path, "r");
        if (arms_file) fclose(arms_file);
        tfp_wire_engine_allow_arms(arms_file != NULL);
        if (arms_file) say("Test: arms_on.txt: sleeves and hand grips are allowed to run");
        strcpy(slash + 1, "lock_off.txt");
        FILE *lock_file = fopen(parts_path, "r");
        if (lock_file) fclose(lock_file);
        lock_wanted = lock_file == NULL;
        strcpy(slash + 1, "smooth_off.txt");
        FILE *smooth_file = fopen(parts_path, "r");
        if (smooth_file) fclose(smooth_file);
        if (smooth_file) options.force_off[TFP_FEATURE_SMOOTH] = "smooth_off.txt";
        strcpy(slash + 1, "trace_off.txt");
        FILE *trace_file = fopen(parts_path, "r");
        if (trace_file) fclose(trace_file);
        trace_wanted = trace_file == NULL;
        strcpy(slash + 1, "trace_long.txt");
        FILE *trace_long_file = fopen(parts_path, "r");
        if (trace_long_file) {
          fclose(trace_long_file);
          tfp_camera_set_trace_long(true);
          if (trace_wanted) say("Test: trace_long.txt: record 1500 ms of recovery after a camera trace event");
        }
#ifdef TFP_FEEL
        strcpy(slash + 1, "head_draw_probe.txt");
        FILE *head_draw_file = fopen(parts_path, "r");
        if (head_draw_file) {
          fclose(head_draw_file);
          head_draw_probe_on = true;
          say("Test: head_draw_probe.txt: read owned body mesh camera bits at render preparation and the primary draw");
        }
        strcpy(slash + 1, "head_draw_hide.txt");
        FILE *head_draw_hide_file = fopen(parts_path, "r");
        if (head_draw_hide_file) {
          fclose(head_draw_hide_file);
          head_draw_probe_on = head_draw_hide_on = true;
          say("Test: head_draw_hide.txt: hide re-shown local body mesh camera passes before render preparation");
        }
        strcpy(slash + 1, "swap_sleeves_off.txt");
        FILE *sleeve_off_file = fopen(parts_path, "r");
        if (sleeve_off_file) {
          fclose(sleeve_off_file);
          swap_sleeves_on = false;
          say("Test: swap_sleeves_off.txt: use the original sleeve visibility during weapon swaps");
        }
#endif
        strcpy(slash + 1, "swap_clear_trace.txt");
        FILE *swap_clear_file = fopen(parts_path, "r");
        if (swap_clear_file) {
          fclose(swap_clear_file);
          tfp_camera_set_trace_swap_clear(true);
          if (trace_wanted) say("Test: swap_clear_trace.txt: record the body head on native weapon draws");
        }
        strcpy(slash + 1, "swap_clear_lead_on.txt");
        FILE *swap_lead_file = fopen(parts_path, "r");
        if (swap_lead_file) {
          fclose(swap_lead_file);
          tfp_camera_set_swap_clear_lead(true);
          say("Test: swap_clear_lead_on.txt: approach head clearance during native hip draws");
        }
        strcpy(slash + 1, "swap_clear_project_on.txt");
        FILE *swap_project_file = fopen(parts_path, "r");
        if (swap_project_file) {
          fclose(swap_project_file);
          tfp_camera_set_swap_clear_project(true);
          say("Test: swap_clear_project_on.txt: project head clearance for raised hip draws in Stable and Bodycam");
        }
#ifdef TFP_FEEL
        strcpy(slash + 1, "swap_clear_off.txt");
        FILE *swap_clear_off_file = fopen(parts_path, "r");
        const bool swap_clearance = swap_clear_off_file == NULL;
        if (swap_clear_off_file) {
          fclose(swap_clear_off_file);
          say("Test: swap_clear_off.txt: skip the holster approach and projected clearance");
        }
        tfp_camera_set_swap_clear_lead(swap_clearance);
        tfp_camera_set_swap_clear_project(swap_clearance);
#endif
        strcpy(slash + 1, "vault_uphill_on.txt");
        FILE *uphill_file = fopen(parts_path, "r");
        if (uphill_file) {
          fclose(uphill_file);
          tfp_camera_set_uphill(true);
          say("Test: vault_uphill_on.txt: uphill low-vault recovery in Stable");
        }
        strcpy(slash + 1, "mcm_on.txt");
        FILE *mcm_file = fopen(parts_path, "r");
        if (mcm_file) fclose(mcm_file);
        if (mcm_file) say("Test: mcm_on.txt is no longer needed and changes nothing: the settings menu is DBF-MCM's whenever it is loaded");
        strcpy(slash + 1, "panel_on.txt");
        FILE *panel_file = fopen(parts_path, "r");
        if (panel_file) fclose(panel_file);
        panel_wanted = panel_file != NULL;
        /* Round 35 (docs/design/specs/2026-11-25-performance.md section 6): the snapshot memo live. On by default since
         * round 40 (section 7, the A/B in the game); memo_off.txt switches it off (the memo then only compares, as in round
         * 32). memo_on.txt is still read and changes nothing. */
        strcpy(slash + 1, "memo_off.txt");
        FILE *memo_off_file = fopen(parts_path, "r");
        if (memo_off_file) fclose(memo_off_file);
        strcpy(slash + 1, "memo_on.txt");
        FILE *memo_on_file = fopen(parts_path, "r");
        if (memo_on_file) fclose(memo_on_file);
        tfp_wire_memo_start(&wire, memo_off_file != NULL);
        {
          char memo_line[512];
          tfp_perf_memo_start_line(memo_line, sizeof memo_line, memo_off_file != NULL, memo_on_file != NULL);
          say("%s", memo_line);
        }
#ifdef TFP_FEEL
        static const char *const arm_files[] = {"arms_live_keep.txt", "arms_live_restore.txt", "arm_bend.txt", "rest_trace.txt", "grip_off.txt", "game_ik_off.txt",
                                                "visible_hand_on.txt", "arm_points.txt", "arms_prepare.txt", "arms_draw.txt", "visible_hand_off.txt",
                                                "shake_trace.txt", "hand_trace.txt", "carry_pool_trial.txt"};
        bool *const arm_switches[] = {&arms_keep, &arms_restore, &arms_bend, &arms_rest_trace, &grip_off, &game_ik_off, &visible_hand_on, &arm_points,
                                      &arms_prepare_file, &arms_draw, &visible_hand_off, &shake_trace, &hand_trace, &carry_pool_trial};
        for (unsigned i = 0; i < sizeof arm_files / sizeof *arm_files; ++i) {
          strcpy(slash + 1, arm_files[i]);
          FILE *arm_file = fopen(parts_path, "r");
          if (arm_file) fclose(arm_file);
          *arm_switches[i] = arm_file != NULL;
        }
        magazine_lift_enabled = !carry_pool_trial;
        tfp_arm_drive_set_magazine_lift(magazine_lift_enabled, magazine_lift_enabled ? magazine_worker_allocator() : NULL);
        tfp_arm_drive_set_hand_trace(hand_trace);
        strcpy(slash + 1, "vault_mount_on.txt");
        FILE *vault_mount_file = fopen(parts_path, "r");
        vault_translation_trial = vault_mount_file != NULL;
        if (vault_mount_file) fclose(vault_mount_file);
        tfp_arm_drive_set_vault_mount(true, vault_translation_trial);
        tfp_camera_set_draw_sample(hand_trace || vault_translation_trial);
        if (vault_translation_trial) say("Test: vault_mount_on.txt: follow the drawn camera's translation through a native vault reset");
        if (hand_trace) say("Test: hand_trace.txt: both wrists and elbows relative to the receiver, receiver relative to the camera, at entry and after the arm drive's writes");
        strcpy(slash + 1, "draw_entry_off.txt");
        FILE *draw_entry_file = fopen(parts_path, "r");
        draw_entry_enabled = draw_entry_file == NULL;
        if (draw_entry_file) {
          fclose(draw_entry_file);
          say("Test: draw_entry_off.txt: skip continuity on the first rig-attached draw");
        }
        strcpy(slash + 1, "plant_melee_off.txt");
        FILE *melee_off = fopen(parts_path, "r");
        if (melee_off) {
          fclose(melee_off);
          tfp_arm_drive_set_plant_melee(false);
          say("Test: plant_melee_off.txt: the planted hold stays on the game's weapon socket during melee");
        } else if (hf->size < offsetof(HfApi, hook_function) + sizeof hf->hook_function || !hf->hook_function ||
                   hf->hook_function(owner, "StartAbility", (void *)start_ability, (void **)&start_ability_original, 0) != 0) {
          tfp_arm_drive_set_plant_melee(false);
          say("Arms: the native melee signal is unavailable");
        }
        { /* round 85: Animated arms on before the preparation (src/write_point.h tfp_write_point_animated_asked) */
          strcpy(slash + 1, "animated_prepare_on.txt");
          FILE *f = fopen(parts_path, "r");
          if (f) fclose(f);
          animated_prepare_on = f != NULL;
          strcpy(slash + 1, "animated_prepare_off.txt");
          f = fopen(parts_path, "r");
          if (f) fclose(f);
          animated_prepare_off = f != NULL;
          animated_prepare = tfp_write_point_animated_asked(animated_prepare_on, animated_prepare_off);
        }
        { /* round 70: the reach and the preparation's slot by default; round 73: only with visible_hand_on.txt; round 81: by default
           * again, visible_hand_off.txt stops it (src/write_point.h tfp_write_point_want, tfp_write_point_reach_asked) */
          visible_hand_file = visible_hand_on;
          const TfpWritePointWant want = tfp_write_point_want(false, arms_draw, tfp_write_point_reach_asked(visible_hand_on, visible_hand_off), arm_points);
          visible_hand_on = want.reach, arms_prepare = !arm_points && want.slots != 0;
        }
        strcpy(slash + 1, "depth_off.txt");
        FILE *depth_file = fopen(parts_path, "r");
        if (depth_file) fclose(depth_file);
        depth_off = depth_file != NULL;
        strcpy(slash + 1, "depth_steady_off.txt");
        FILE *steady_file = fopen(parts_path, "r");
        if (steady_file) fclose(steady_file);
        depth_steady_off = steady_file != NULL;
        strcpy(slash + 1, "zoom_steady.txt");
        FILE *zoom_file = fopen(parts_path, "r");
        if (zoom_file) fclose(zoom_file);
        zoom_steady = zoom_file != NULL;
        /* Round 19: the helmet veil opens at the tick that sees a leave of the native view, not at the first head-camera
         * frame (src/camera_helper.h tfp_camera_set_veil_second). The "Head:" line says which way it opens. */
        strcpy(slash + 1, "veil_second.txt");
        FILE *veil_file = fopen(parts_path, "r");
        if (veil_file) fclose(veil_file);
        tfp_camera_set_veil_second(veil_file != NULL);
        if (veil_file) say("Test: veil_second.txt: the helmet veil opens at the tick that sees a leave of the native view, so only the frame that draws the body is moved");
        /* Round 44: the head camera's eye kept in front of the head (src/camera_clear.h), unless clear_off.txt. */
        strcpy(slash + 1, "clear_off.txt");
        FILE *clear_file = fopen(parts_path, "r");
        if (clear_file) fclose(clear_file), tfp_camera_set_clear(false);
        if (clear_file) say("Test: clear_off.txt: the head camera's eye is not kept in front of the head (a throw's held eye shows the cape, as before round 44)");
        /* Round 22: the Warp Pack's glow (src/warp_glow.h). Off by default: the "Warp:" line only says what plays. */
        strcpy(slash + 1, "warp_hide.txt");
        FILE *warp_file = fopen(parts_path, "r");
        if (warp_file) fclose(warp_file);
        warp_hide = warp_file != NULL;
        say(warp_hide ? "Test: warp_hide.txt: while the view is TFP's and full ADS is off, the Warp Pack's playing effects of its three stop lists are "
                        "stopped with the game's own stop (game+0x8abb20, no network message), as the game does in full ADS; leaving the view writes "
                        "0xffffffff to the pack's cached mode word so the game plays them again. \"Warp:\" lines say each step"
                      : "Warp: the Warp Pack's glow is left to the game (a file warp_hide.txt beside the DLL stops it while the view is TFP's); "
                        "\"Warp:\" lines say what the game plays");
        /* Round 24: THE SETTLE (src/camera_continuity.h), off by default: replayed, it made soak windows worse and
         * held back the rig's real motion; on only to compare in the game. */
        strcpy(slash + 1, "settle_on.txt");
        FILE *settle_file = fopen(parts_path, "r");
        if (settle_file) fclose(settle_file);
        tfp_camera_set_settle(settle_file != NULL);
        if (settle_file) say("Test: settle_on.txt: the native view coming back on mask 0 after it was left for a new request or firearm holds the "
                             "eye against the root until the rig is steady (3 frames, 350 ms at most), then eases once (THE SETTLE)");
        /* Round 49: the frame the head camera's eye is damped in (src/camera_damp.h tfp_damp_frame_step), off by default:
         * it takes the 0.31 m out of a get-up from lying on the back, and replayed over the soaks (tools/harness/replay.py
         * --damp-frame against --root-frame) it made other frames worse by more than 5 mm; on only to compare in the game. */
        strcpy(slash + 1, "damp_frame_on.txt");
        FILE *damp_frame_file = fopen(parts_path, "r");
        if (damp_frame_file) fclose(damp_frame_file);
        tfp_camera_set_damp_frame(damp_frame_file != NULL);
        if (damp_frame_file) say("Test: damp_frame_on.txt: the head camera's eye is damped in a level frame that turns with the body only as far as "
                                 "the view turns the same way (a body that turns under a still view does not swing the eye)");
        /* Round 55: THE CATCH (src/camera_damp.h tfp_eye_catch_step), on by default; catch_off.txt turns it off, to compare in
         * the game with the eye damping alone (as before round 55). */
        strcpy(slash + 1, "catch_off.txt");
        FILE *catch_file = fopen(parts_path, "r");
        if (catch_file) fclose(catch_file);
        tfp_camera_set_catch(catch_file == NULL);
        if (catch_file) say("Test: catch_off.txt: the head camera's eye is the eye damping's alone; a snap of it (a get-up from lying on the back, "
                            "a dive) is shown as before round 55");
        /* The overrides of the three live features (src/wire_options.h): for testing only. */
        static const struct { const char *name; TfpFeature feature; bool on; } forced[] = {
          {"arms_live.txt", TFP_FEATURE_ARMS, true}, {"arms_off.txt", TFP_FEATURE_ARMS, false},
          {"hold_lease.txt", TFP_FEATURE_HOLD, true}, {"hold_off.txt", TFP_FEATURE_HOLD, false}};
        for (size_t i = 0; i < sizeof forced / sizeof *forced; i++) {
          strcpy(slash + 1, forced[i].name);
          FILE *forced_file = fopen(parts_path, "r");
          if (!forced_file) continue;
          fclose(forced_file);
          *(forced[i].on ? &options.force_on[forced[i].feature] : &options.force_off[forced[i].feature]) = forced[i].name;
        }
#endif
        const int parts = digit >= '1' && digit <= '9' ? digit - '0' : digit >= 'a' && digit <= 'f' ? digit - 'a' + 10
                        : digit >= 'A' && digit <= 'F' ? digit - 'A' + 10 : 0;
        if (parts) {
          tfp_head_set_parts((unsigned)parts);
          say("Test: head_parts.txt: hiding parts mask %d (1 head, 2 torso, 4 shoulders, 8 the cape slot)", parts);
        }
      }
    }
  }
  /* What build 25480438 does differently during actions (src/wire_action.h). */
  tfp_camera_set_action_tuning(TFP_ACTION_CLAMBER_MASK, TFP_ACTION_EYE_IDLE_MS, TFP_ACTION_EYE_RETURN);
  /* The camera lock (docs/design/specs/2026-11-22-locked-view-design.md): first person through every action and camera. */
  tfp_camera_set_lock(lock_wanted, .35f, 8.0f, 300.0f, .7f, 35.0f, tfp_camera_damping_ms(60), false); /* the options' defaults (the Stable camera); lock_note sets the saved ones */
#ifdef TFP_FEEL
  tfp_wire_engine_set_held_body(tfp_camera_lock_off_foot_body); /* head hiding stays on while the lock holds a body that is off foot */
  tfp_wire_engine_set_lock_view(lock_view_now);                 /* and while the game presents the lease's own first-person request (a stim) */
  tfp_wire_engine_set_seat(tfp_camera_lock_seat_body, see_through_cockpit_now); /* round 38: the whole diver hidden in an exosuit, the suit seen through */
  tfp_wire_engine_set_eye_held(tfp_camera_lock_eye_held_body); /* round 44: Show torso waits while a throw's held eye is kept or let go */
#endif
  say(lock_wanted ? "Ready: camera lock: the view stays first person through every action and camera of your own character, death included; "
                    "the camera style is Stable unless Bodycam is switched on in the panel: in Bodycam body movement kicks the view (35 %% up to 8 degrees "
                    "on foot, 70 %% up to 35 when thrown), in Stable only a thrown body does, at half that strength (a file lock_off.txt beside the DLL "
                    "switches the lock off)"
                  : "Test: lock_off.txt: the camera lock is off");
  tfp_camera_set_continuity(false, lock_wanted && trace_wanted); /* the continuity itself: option_smooth, once the settings are read */
  if (lock_wanted && !trace_wanted) say("Test: trace_off.txt: no \"Trace:\" lines after State edges");
  say("Ready: action camera: the head camera also takes a high clamber (mask 0x%x); the eye is held through %u ms without an action "
      "(a stim) and glides back before the weapon returns; the aim button is read from Windows, again as the script update begins",
      TFP_ACTION_CLAMBER_MASK, TFP_ACTION_EYE_IDLE_MS);
#ifdef TFP_FEEL
  tfp_win_mouse_engine(&mouse_engine);
  eng_set_script_probe(aim_script_probe);
#endif
  measure_reads();
#ifdef TFP_FEEL
  {
    char where[MAX_PATH + 32], where_locked[MAX_PATH + 32], text[360];
    bool user_file = false;
    TfpWireFeelParts parts;
    memset(&parts, 0, sizeof parts);
    parts.settings_length = read_settings(where, sizeof where, &user_file);
    parts.settings_json = parts.settings_length ? settings_text : NULL;
    parts.settings_origin = where[0] ? where : "settings.json";
    parts.locked_length = read_locked(where_locked, sizeof where_locked);
    parts.locked_json = parts.locked_length ? locked_text : NULL;
    parts.locked_origin = where_locked[0] ? where_locked : "locked_view.json";
    {
      static char where_hand[MAX_PATH + 32];
      parts.hand_length = read_hand(where_hand, sizeof where_hand);
      parts.hand_json = parts.hand_length ? hand_text : NULL;
      parts.hand_origin = where_hand[0] ? where_hand : "support_hand.json";
    }
    parts.pose = tfp_wire_pose_linked(), parts.pose_io = tfp_win_pose_io();
    parts.engine = engine_hooked ? tfp_win_engine_api() : NULL;
    if (!engine_hooked) say("Refused: engine bridge: %s", engine_refusal[0] ? engine_refusal : eng_status());
    tfp_win_effects_platform(&fx_platform, tfp_win_exe());
    parts.effects = &fx_platform;
    tfp_mod_editor_files(editor_file_create, editor_file_newest); /* 0.7.2: Export, Import, the backups */
    parts.editor = tfp_mod_editor_platform(&fx_platform);
    tfp_wire_feel_bind(&wire, &feel, &parts);
    tfp_wire_laps_start(&wire, perf_qpc); /* round 32: after every binder's pointers, before on_enable (the Perf frame line) */
    /* Where the two files are saved. A settings.json of 0.6.0-feel.20 to feel.24 is converted here, at once. */
    static const TfpSettingsDisk user_disk = {NULL, write_user_file, copy_user_file, same_user_file};
    /* Round 58: what HellForge's sandbox takes (src/sandbox_env.h): one line when sandboxed, and no writer for the
     * settings when their folder takes no file (one refusal here instead of one at every change). */
    if (!sandbox.checked) tfp_sandbox_check(&sandbox, tfp_win_sandbox_io()); /* asked at init, before the start-up record */
    { char sandbox_line[680]; if (tfp_sandbox_line(&sandbox, sandbox_line, sizeof sandbox_line)) say("%s", sandbox_line); }
    tfp_wire_settings_disk(&wire, tfp_sandbox_saves(&sandbox) ? &user_disk : NULL, user_file);
    /* The three live features, now that the settings are read: each setter once, and a line each that says whether the
     * feature is on and whether the option or a file decided. Then what each one's start-up has to say. */
    options.set[TFP_FEATURE_ARMS] = option_arms, options.set[TFP_FEATURE_HOLD] = option_hold, options.set[TFP_FEATURE_SMOOTH] = option_smooth;
    tfp_wire_options_start(&wire, &options);
    arms_start();
    hold_start();
    /* The game's unzoom gate, watched for the log (src/gate_log.h), and the depth switch. */
    tfp_pose_set_gate_reads(1);
    tfp_pose_set_depth_off(depth_off);
    say("Ready: unzoom gate watched: a \"Gate:\" line in a second in which a gate byte changes or the zoom depth is added in some frames and "
        "passed in others, and once at each native entry; the avatar's main row is read for it (two guarded reads a frame); nothing is changed by it");
    if (depth_off) say("Test: depth_off.txt: the mod's zoom depth is forced to nothing on every frame (neither the rig nor its root is shifted for the optic)");
    /* The rig's depth held steady against that gate (src/depth_steady.h), or only counted. */
    tfp_pose_set_depth_steady(depth_steady_off ? 2 : 1);
    if (depth_steady_off) say("Test: depth_steady_off.txt: the rig's depth is not held steady; it follows the game's lens target as before, and a \"Steady:\" line "
                              "says what would have been held");
    else say("Ready: rig depth held steady: in the hip view the first-person rig and its root rest at the selected optic's distance instead of following "
             "the lens target the unzoom gate switches; a \"Steady:\" line in a second in which something was moved (depth_steady_off.txt switches it off)");
    /* Round 20c: the zoom-shake corrections in full aim, only with zoom_steady.txt */
    tfp_aim_bind_switches(zoom_steady); /* src/aim_bind.h */
    if (zoom_steady) say("Test: zoom_steady.txt: in full aim the rig's depth is held at full strength, and with Aim field of view the game's zoom the "
                         "field of view is held at the optic's own zoom while the unzoom gate flips (round 20 zoom-shake corrections)");
    if (!lock_wanted) say("Smooth: eye continuity stays off whatever the option says: the camera lock is off (lock_off.txt)");
    else say(smooth_wanted ? "Smooth: on: while the lock holds the view, a change of camera (head camera, native view) and a one-frame move of the "
                             "first-person rig are carried as a correction of at most 1 m and eased out over 100 to 400 ms; farther than 1.5 m is "
                             "shown at once; nothing is taken up in full aim"
                           : "Smooth: off: changes of camera and rig moves are shown as they are");
    int slots = tfp_win_pose_check(text, sizeof text);
    say(slots == 1 ? "Ready: pose slots: %s" : slots == 0 ? "Refused: pose: %s" : "Waiting: pose slots are not readable yet: %s", text);
  }
#endif
  memset(r, 0, sizeof r);
  TfpRtStatus status = tfp_wire_call(&wire, TFP_RT_E_on_enable, NULL, r);
  if (status != TFP_RT_OK) {
    TfpRtValue e = wire.rt.error;
    char why[300];
    snprintf(why, sizeof why, "the mode could not start: %.*s", e.kind == TFP_RT_TEXT ? (int)(e.length < 200 ? e.length : 200) : 7,
             e.kind == TFP_RT_TEXT ? e.text : "unknown");
    refuse(why);
    return;
  }
  stage = RUNNING;
#ifdef TFP_FEEL
  char toggle_name[16];
  const int toggle_now = tfp_wire_menu_toggle_key(&wire);
  tfp_wire_menu_key_name(toggle_now, toggle_name);
  say("Keys: %s toggles True First Person%s", toggle_now ? toggle_name : "nothing (the menu's toggle key is not bound)",
      tfp_wire_menu_toggle_moved(&wire) ? " (the default; F11, the old default, now opens HellForge's Armor LUT editor, so a saved F11 "
                                          "reads as U; another key can be chosen in the menu)" : "");
  say("Ready. The toggle key switches True First Person (view, weapon and arm placement, motion; head hiding, sleeves, hand grips and the effects once "
      "their checks pass: see the Ready / Check / Refused lines). F10 opens the settings menu: DBF-MCM's page when DBF-MCM is loaded, "
      "else the mod's own panel through NEST (Goose Overlay Host; also in the host's panel list, Page Down); a file panel_on.txt beside "
      "the DLL asks for the panel. Settings are saved when they change. Page Up (the menu's editor key) opens the placement "
      "editor; F8 is HellForge's own editor. Photo Mode (War Journalist 1.4.0-hellforge.8 or later): while it has the camera, from "
      "its P press until it closes, first person pauses and its keys are off, then resumes. Not in this build: the eye-camera editor.");
#else
  say("Ready. U toggles the view (F11 is HellForge's Armor LUT editor). Not in this build: arms and weapon placement, sleeves, hand grips, motion, head and body hiding, "
      "depth of field, vignette, aiming markers, movement policy, the F8 editor, the menu. Photo Mode (War Journalist 1.4.0-hellforge.8 "
      "or later): while it has the camera the view pauses and U is off.");
#endif
}

#ifdef TFP_FEEL
static unsigned menu_unavailable(void) {
  /* Round 23: Align left hand to grip is the left hand on the grip, done by the arm drive: available while the drive's render hook
   * contract holds, whatever the retail sleeves and hand grips (still held back) say. */
  bool arms = !arms_refusal[0] || tfp_wire_engine_state(&wire, TFP_WE_SLEEVES) != TFP_WE_REFUSED || tfp_wire_engine_state(&wire, TFP_WE_GRIP) != TFP_WE_REFUSED;
  return (arms ? 0 : TFP_MENU_NO_ARMS) | (tfp_mod_editor_available() ? 0 : TFP_MENU_NO_EDITOR);
}
/* A live replace asked for the mod's registrations with other mods to be taken out; this is the game
 * thread, where DBF-MCM allows it. Nothing is released while the mod still holds something in the game. */
static volatile LONG release_state; /* 0 not answered, 1 released, 2 refused (release_why) */
static const char *volatile release_why;
static void release_on_game_thread(void) {
  const char *why = stage == RUNNING ? tfp_wire_feel_held(&wire) : NULL;
  if (!why) tfp_wire_warp_release(&wire, &warp, warp_say); /* round 22: a restore still owed (the view is off by now, so normally none) */
  if (!why) { /* the arm drive: its joint values go back here, on the game thread, then its hook comes out */
    tfp_arm_drive_set(false, false, 1.0f);
    if (tfp_arm_drive_release()) {
      tfp_render_slot_remove();
    } else why = tfp_arm_drive_held();
  }
  if (!why && !tfp_mod_menu_release(hf, owner, &wire)) why = "DBF-MCM did not release the settings menu";
  release_why = why;
  InterlockedExchange(&release_state, why ? 2 : 1);
}
#endif
/* docs/design/QUIT-CRASH.md. The engine's own release routine for a {pointer, count} pair is hooked once; when it is
 * called for the one object whose release faults, each of its three pairs that the block allocator cannot own is
 * emptied first, so the routine skips it. Those few pages are then simply left to the process exit. Every other call passes through untouched. */
/* Round 57: the detour is src/quit_guard_thunk.S, which keeps every argument register around this work and then jumps
 * to the original (tfp_quit_release_original) as the game called it. Here only the pair in RCX is looked at. */
void *tfp_quit_release_original;
void tfp_quit_release_work(uint64_t *pair) {
  uint64_t state = 0;
  if (pair && tfp_win_read(tfp_win_game() + TFP_QUIT_GUARD_STATE, &state, sizeof state) && state
      && (uint64_t)(uintptr_t)pair == state + TFP_QUIT_GUARD_TABLE) {
    for (int i = 0; i < TFP_QUIT_GUARD_PAIRS; i++)
      if (tfp_quit_guard_faulty(pair[i * 2])) pair[i * 2] = 0, *(uint32_t *)&pair[i * 2 + 1] = 0;
  }
}
static bool quit_guard_tried;
static void quit_guard(void) {
  uint8_t original[TFP_QUIT_GUARD_PIN_BYTES], live[TFP_QUIT_GUARD_LIVE];
  unsigned at = 0;
  if (quit_guard_tried) return;
  quit_guard_tried = true;
  if (!start_step(TFP_START_QUIT_GUARD)) { say("Quit guard: off: skipped this start (the last start stopped while it was hooked)"); return; }
  const uint64_t where = tfp_win_game() + TFP_QUIT_GUARD_RELEASE;
  /* round 57: the 93-byte pin through read_code (the code before any hook), and the live first bytes unchanged */
  const bool read_original = hf->read_code((uintptr_t)where, original, sizeof original) == 0, read_live = tfp_win_read(where, live, sizeof live);
  switch (tfp_quit_guard_check(read_original ? original : NULL, read_live ? live : NULL, &at)) {
  case TFP_QUIT_PIN_OK: break;
  case TFP_QUIT_PIN_UNREADABLE:
    say("Quit guard: off: game.dll+0x%x could not be read", TFP_QUIT_GUARD_RELEASE);
    start_done(TFP_START_QUIT_GUARD);
    return;
  case TFP_QUIT_PIN_CHANGED:
    say("Quit guard: off: game.dll+0x%x is not the release routine of build 25480438 (its %u pinned bytes differ from byte %u on)",
        TFP_QUIT_GUARD_RELEASE, (unsigned)TFP_QUIT_GUARD_PIN_BYTES, at);
    start_done(TFP_START_QUIT_GUARD);
    return;
  case TFP_QUIT_PIN_HOOKED:
    say("Quit guard: off: another mod already hooks game.dll+0x%x (its live byte %u differs from the code before any hook)", TFP_QUIT_GUARD_RELEASE, at);
    start_done(TFP_START_QUIT_GUARD);
    return;
  }
  if (hf->hook(owner, (uintptr_t)where, (void *)tfp_quit_release_thunk, &tfp_quit_release_original) != 0 || !tfp_quit_release_original) {
    tfp_quit_release_original = NULL;
    say("Quit guard: off: HellForge refused the hook at game.dll+0x%x", TFP_QUIT_GUARD_RELEASE);
    start_done(TFP_START_QUIT_GUARD);
    return;
  }
  start_done(TFP_START_QUIT_GUARD);
  say("Quit guard: on: the game's faulty release of its table at state+0x%x is skipped while closing (game.dll+0x%x; its %u-byte pin matched; "
      "every argument register is passed on)", TFP_QUIT_GUARD_TABLE, TFP_QUIT_GUARD_RELEASE, (unsigned)TFP_QUIT_GUARD_PIN_BYTES);
}

static void fov_lock_tick(void) { /* every tick: the field of view is locked while the view is being shown */
  static uint64_t frames, shown_at;
  /* (frames the view is shown, not frames the camera lock held: the two are separate toggles in the panel) */
  const uint64_t now = GetTickCount64(), held = tfp_camera_view_frames();
  if (held != frames) { frames = held; shown_at = now; }
  /* round 2: not while Photo Mode has the camera, from its first tick (before: up to 250 ms after the view stopped) */
  const bool view = tfp_photo_yield_fov_view(shown_at, now, lock_wanted, photo_now), shown = view && tfp_locked_view_fov_lock(&wire);
  /* "Aim field of view" (round 20): a chosen value holds in full aim with the lock off too, while the view is shown */
  const float aim = tfp_locked_view_aim_field(&wire);
  tfp_fov_set_lock_aim(shown ? (float)(shown_fov_degrees()*3.14159265358979/180) : 0, view || !(aim > 0) ? aim : TFP_FOV_AIM_ZOOM, (double)now);
  tfp_fov_set_optic_zoom(tfp_locked_view_optic_zoom(&wire)); /* round 77: "Scopes: the game's zoom" (src/fov_lock.h) */
}
static void lock_note(void) { /* once a second while the view is on: frames by camera, frames missed, the largest kick */
  static uint64_t told_frames, told_foreign, told_missed;
  static TfpPhotoYieldNote due; /* once a second, and at once when Photo Mode takes or gives back the camera (round 2) */
  const uint64_t now = GetTickCount64();
  if (!tfp_photo_yield_note_due(&due, now, photo_now)) return;
  /* The Locked view tab's options (src/wire_settings.h); lock_off.txt beside the DLL overrides the toggle. */
  const bool bodycam = shake_style >= 0 ? shake_style == 1 : tfp_locked_view_bodycam(&wire); /* the camera style (src/camera_damp.h): live, like the sliders; round 78: shake_try.txt overrides it */
  tfp_camera_set_lock(tfp_photo_yield_camera_lock(lock_wanted, tfp_locked_view_camera_lock(&wire), photo_now), (float)(tfp_locked_view_kick_strength(&wire)/100),
                      (float)tfp_locked_view_kick_max_degrees(&wire), 300.0f, (float)(tfp_locked_view_thrown_kick_strength(&wire)/100), 35.0f,
                      tfp_camera_damping_ms(tfp_locked_view_camera_damping(&wire)), bodycam);
  static int told_style = -1;
  if (lock_wanted && told_style != (int)bodycam) {
    told_style = bodycam;
    say(bodycam ? "Camera style: Bodycam (the view moves with the head: the kick sliders and camera damping apply)"
                : "Camera style: Stable (no view kick on foot; a thrown body sways the view at half the thrown strength; the head camera follows the head slowly)");
  }
#ifdef TFP_FEEL
  seat_note();
#endif
  TfpCameraLockStats s; tfp_camera_lock_stats(&s);
  if (s.frames == told_frames && s.missed == told_missed) return;
  /* The kind and error are the last missed frame's: 0 in a second without one. tools/harness/matrix.py reads this line. */
  const bool missed = s.missed != told_missed;
  say("Lock: +%llu frames held (+%llu in another camera, kind now %u), +%llu missed (kind %u, helper error %u), largest kick %.1f degrees",
      (unsigned long long)(s.frames - told_frames), (unsigned long long)(s.foreign_frames - told_foreign), s.last_kind,
      (unsigned long long)(s.missed - told_missed), missed ? s.missed_kind : 0, missed ? s.missed_error : 0, (double)s.peak_kick_degrees);
  if (s.last_kind != 6 && (s.off_foot || s.ragdoll) && s.frames != told_frames)
    say("Body: off foot %u, ragdoll flag %u, head %.2f m from its root (the last head-camera frame the lock held)", s.off_foot, s.ragdoll, (double)s.head_distance);
  if (missed && s.missed_why == TFP_CAMERA_WHY_SPACE) say("Missed: the camera's local and world position were %.3f m apart (0: not read)", (double)s.missed_apart);
  if (missed) say("Missed: kind %u, helper error %u (%s); the body on the last frame held: off foot %u, ragdoll flag %u, head %.2f m from its root",
                  s.missed_kind, s.missed_error, tfp_camera_why_text(s.missed_why), s.off_foot, s.ragdoll, (double)s.head_distance);
  told_frames = s.frames; told_foreign = s.foreign_frames; told_missed = s.missed;
  /* While the body is down under the lock (physics has it: thrown or dead; camera_helper.h TfpCameraDownStats). */
  static uint64_t told_down, told_refused; TfpCameraDownStats d; tfp_camera_down_stats(&d);
  if (d.frames != told_down || d.refused != told_refused) {
    char reason[200];
    if (d.refused != told_refused) snprintf(reason, sizeof reason, "helper error %u: %s", d.error,
                                            d.kind == 0xffff ? "the camera record is not the player's" : tfp_camera_why_text(d.why));
    else snprintf(reason, sizeof reason, "none; ragdoll flag %u, off foot %u, head %.2f m from its root", d.ragdoll, d.off_foot, (double)d.head_distance);
    say("Dead: kind=%u head=(%.3f %.3f %.3f) frames=+%llu refused=+%llu (%s)", d.kind, (double)d.head[0], (double)d.head[1], (double)d.head[2],
        (unsigned long long)(d.frames - told_down), (unsigned long long)(d.refused - told_refused), reason);
    told_down = d.frames; told_refused = d.refused;
  }
  if (smooth_wanted) {
    static uint64_t told_jumps, told_edges, told_reseats, told_cuts;
    TfpCameraContinuityStats c; tfp_camera_continuity_stats(&c);
    if (c.jumps != told_jumps || c.edges != told_edges || c.reseats != told_reseats || c.cuts != told_cuts)
      say("Smooth: +%llu changes of camera and +%llu rig moves taken up, +%llu moves of the body root alone set aside, +%llu head-camera pose cuts taken up, "
          "largest correction %.3f m (%llu restarts so far)",
          (unsigned long long)(c.edges - told_edges), (unsigned long long)(c.jumps - told_jumps), (unsigned long long)(c.reseats - told_reseats),
          (unsigned long long)(c.cuts - told_cuts), (double)c.largest_m, (unsigned long long)c.restarts);
    told_jumps = c.jumps; told_edges = c.edges; told_reseats = c.reseats; told_cuts = c.cuts;
  }
  /* The eye going back and forth (src/camera_alternation.h): counted, nothing is done. A second without it writes nothing. */
  static TfpCameraAlternationStats told_alternation; TfpCameraAlternationStats a; tfp_camera_alternation_stats(&a);
  if (a.frames != told_alternation.frames)
    say("Alternation: %llu frames of the eye going back and forth (would be held; nothing is done), largest move %.3f m; jumps were looked for in "
        "%llu of them; the fire flag was set in %llu (flag byte 12 bit 0x40, not proven on this build); kind %u",
        (unsigned long long)(a.frames - told_alternation.frames), (double)a.largest_m, (unsigned long long)(a.looked - told_alternation.looked),
        (unsigned long long)(a.fire - told_alternation.fire), a.kind);
  told_alternation = a;
}
#ifdef TFP_FEEL
/* Round 20c: the "Aim:" line (src/aim_log.h), fed by steady_note and ads_seat_tick. */
static TfpAimLog aim_log;
static void gate_note(void) { /* once a second: what the pose helper counted of the game's unzoom gate, where it is worth a line (src/gate_log.h) */
  static uint64_t next, told_generation;
  const uint64_t now = GetTickCount64();
  if (now < next) return;
  next = now + 1000;
  TfpGateSecond g;
  if (!tfp_pose_gate_take(&g) || !g.frames) return;
  const bool entry = g.generation != told_generation; /* the first frames of a new lease: written whatever they hold */
  told_generation = g.generation;
  if (!entry && !tfp_gate_worth(&g)) return;
  char line[640];
  tfp_gate_line(&g, entry, line, sizeof line);
  say("%s", line);
}
static void steady_note(void) { /* once a second: the rig's depth held steady (src/depth_steady.h), where something was moved or passed for its values */
  static uint64_t next;
  const uint64_t now = GetTickCount64();
  if (now < next) return;
  next = now + 1000;
  TfpSteadySecond held;
  char line[640];
  if (!tfp_pose_steady_take(&held)) return;
  tfp_aim_log_add_rig(&aim_log, &held); /* round 20c: the rig's depth in full aim, for the "Aim:" line */
  if (tfp_steady_stop_line(&held, line, sizeof line)) say("%s", line); /* the root did not follow: said once, in the second it stopped */
  /* round 39: once a reload, in the second it ended (src/reload_hold.h) */
  for (uint32_t i = 0; i < held.reload.count && i < TFP_RELOAD_LOGGED; ++i) { tfp_reload_line(&held.reload.ends[i], line, sizeof line); say("%s", line); }
  if (held.reload.count > TFP_RELOAD_LOGGED) say("Reload: %u more reloads ended in the same second", held.reload.count - TFP_RELOAD_LOGGED);
  /* round 49e: the edges of each, looked at (the frame before it, its start and its end: src/reload_hold.h) */
  for (uint32_t i = 0; i < held.reload.edge_count && i < TFP_RELOAD_EDGES_LOGGED; ++i)
    for (uint32_t k = 0; tfp_reload_edges_line(&held.reload.edges[i], k, line, sizeof line); ++k) say("%s", line);
  if (!tfp_steady_worth(&held)) return;
  tfp_steady_line(&held, line, sizeof line);
  say("%s", line);
}
/* Round 20: the sight distance in aim (src/ads_seat.h) and the "Aim:" line (src/aim_log.h), every tick. The near
 * helper saw the game's sight (its near clip); the pose helper is handed it with the wanted distance and pulls the gun
 * in full aim. How much closer the gun was drawn the near helper reads from the pose helper itself, in its own calls
 * (src/wire_win_pose.c), not through this tick, which would leave the near clip a tick behind the gun. */
static void ads_seat_tick(void) {
  float sight = 0, native = 0, applied = 0;
  const bool near_on = tfp_near_ads_probe(&sight, &native, &applied);
  const TfpEditor *editor = tfp_wire_editor_of(&wire);
  /* Round 42: "Aim-in time", worked out once (whole ms; not a number or outside 0 .. 300: 180) so the shared clock and
   * the helpers take the same value (review: 0.4 was instant in the helpers and three frames on the clock). */
  const double aim_in_ms = (double)tfp_aim_bind_aim_in(tfp_locked_view_ads_transition_ms(&wire));
  tfp_wire_set_aim_in(&wire, aim_in_ms); /* the shared clock's ADS_ENTER (src/transition.h), before this tick's runtime update */
  tfp_aim_bind_tick(near_on, sight, tfp_locked_view_ads_sight_cm(&wire), tfp_editor_motion_editing_ads(editor), aim_in_ms); /* src/aim_bind.h */
  { /* round 53: the "Clip:" line's fields of view and full-aim scale, the helpers' own (src/wire_settings.h); the log only */
    float game_fov = 0, shown_fov = 0;
    const bool has_fov = tfp_fov_frame_pair(&game_fov, &shown_fov, NULL);
    tfp_wire_clip_note(&wire, has_fov, game_fov, shown_fov, tfp_near_ads_scale());
  }
  TfpPoseAdsProbe ads;
  const bool pose_on = tfp_pose_ads_probe(&ads) && ads.armed;
  TfpFovLockStats f; tfp_fov_lock_stats(&f);
  TfpAimSample sample = {
    .full_ads = pose_on && ads.full_ads, .weapon = tfp_wire_settings_weapon_name(&wire),
    .game_fov = f.game_radians > 0 ? f.game_radians : NAN, .shown_fov = f.shown_radians > 0 ? f.shown_radians : NAN,
    .aim_field = tfp_fov_optic_zoom_shown() ? TFP_FOV_AIM_OPTIC : tfp_locked_view_aim_field(&wire), /* round 77 */ .sight = near_on && sight > 0 ? sight : NAN,
    .wanted = (float)(tfp_locked_view_ads_sight_cm(&wire)/100), .pull = ads.pull, .closer = ads.closer, .ads_forward = ads.ads_forward,
    .near_clip = near_on ? applied : NAN, .depth = ads.depth, .editor = editor && tfp_editor_is_active(editor),
    .editor_action = editor ? tfp_editor_preview_action(editor) : NULL, .now_ms = (double)GetTickCount64(),
    .aim_in_ms = aim_in_ms};
  TfpFovAimSecond frames; tfp_fov_aim_take(&frames); tfp_aim_log_add_fov(&aim_log, &frames); /* round 20c: the frames since the last tick */
  char line[TFP_AIM_LINE];
  if (tfp_aim_log_step(&aim_log, &sample, line, sizeof line)) say("%s", line);
}
#endif
static void fov_note(void) { /* once a second, on its own: the field-of-view lock also runs with the camera lock off, when lock_note has nothing to say */
  static uint64_t next, told_fov;
  const uint64_t now = GetTickCount64();
  if (now < next) return;
  next = now + 1000;
  TfpFovLockStats f; tfp_fov_lock_stats(&f);
  if (f.applied != told_fov) say("Fov: +%llu frames locked; the game asked for %.1f degrees, shown %.1f", (unsigned long long)(f.applied - told_fov),
                                (double)f.game_radians*57.29578, (double)f.shown_radians*57.29578);
  told_fov = f.applied;
}
/* Round 36b: the toggle key (a letter since round 36) is not taken while text is typed (src/key_guard.h). The chat
 * flag's place is read from the game's code once its pages read (tried every 5 s); until then one snapshot of the
 * keyboard is taken each tick for the typing fallback. Round 36c: the whole toggle path (level, edge, sample, verdict)
 * is tfp_key_guard_toggle, so the tick's press only comes out of it. Round 50c: the flag (three guarded reads), the host
 * (one call) and the panel are asked every tick the key is watched with the game in front, not only on a press: a tap
 * is refused when any of them had the keyboard at the previous tick, or the window took an Enter since. */
#include "key_guard.h"
#include "goose_overlay.h"
static TfpKeyGuard key_guard;
static TfpChatLayout chat_layout;
static uint64_t chat_next_try;
static char chat_why[160];
static bool guard_read(void *u, uint64_t at, void *out, size_t size) { (void)u; return tfp_win_read(at, out, size); }
/* round 50: the toggle key and F11 through the tap reader (src/key_tap.h): the level, and a tap between two ticks */
static bool guard_key(void *u, int vk) { (void)u; return tfp_win_key_level(vk); }
static bool guard_tapped(void *u, int vk) { (void)u; return tfp_win_key_tapped(vk); }
/* round 50c: when the game window last took an Enter (a chat line sent, a text field committed): src/key_guard.h */
static uint64_t guard_enter(void *u) { (void)u; return tfp_win_enter_ms(); }
static bool guard_keyboard(void *u, uint8_t keys[256]) { (void)u; return tfp_win_keyboard(keys); }
static int guard_chat(void *u) { (void)u; return tfp_chat_open(guard_read, NULL, &chat_layout); }
static bool guard_overlay(void *u) { /* a host window open or look capture held: the host has the keyboard */
  (void)u;
  HMODULE host = GetModuleHandleA(OV_HOST_DLL);
  OvApiFn get = host ? (OvApiFn)(void *)GetProcAddress(host, "ov_api") : NULL;
  const OvApi *ov = get ? get(3) : NULL; /* every host since API 3 answers; input_captured from API 8 (host 0.6.0) */
  if (!ov) return false;
  if (ov->version >= 8 && ov->size >= offsetof(OvApi, input_captured) + sizeof ov->input_captured && ov->input_captured)
    return ov->input_captured() != 0;
  return ov->look_capture && ov->look_capture() != 0;
}
/* Round 2: the overlay host's free-look capture (a panel steering the camera; not an open window), for F10 */
static bool look_captured(void) {
  HMODULE host = GetModuleHandleA(OV_HOST_DLL);
  OvApiFn get = host ? (OvApiFn)(void *)GetProcAddress(host, "ov_api") : NULL;
  const OvApi *ov = get ? get(3) : NULL;
  return ov && ov->look_capture && ov->look_capture() != 0;
}
static bool guard_panel(void *u) {
  (void)u;
#ifdef TFP_FEEL
  return tfp_mod_panel_is_open() || tfp_wire_editor_active(&wire);
#else
  return false;
#endif
}
static void guard_say(void *u, const char *line) { (void)u; say("Keys: %s", line); }
static void guard_say_line(void *u, const char *line) { (void)u; say("%s", line); }
static bool guard_edge(void *u, int key, bool down) {
  (void)u;
#ifdef TFP_FEEL
  return tfp_wire_menu_key_edge(&toggle_edge, key, down);
#else
  (void)key;
  const bool pressed = down && !key_held;
  key_held = down;
  return pressed;
#endif
}
/* Round 2: a tick on which Photo Mode has the camera: the toggle key's edge is held, not told "up", so a key still down
 * when Photo Mode gives the camera back is no press (tfp_wire_menu_key_hold) */
static void toggle_hold(int key) {
#ifdef TFP_FEEL
  tfp_wire_menu_key_hold(&toggle_edge, key);
#else
  (void)key;
  key_held = true;
#endif
}
static const TfpKeyGuardIo guard_io = {NULL, guard_key, guard_edge, guard_keyboard, guard_chat, guard_overlay, guard_panel, guard_say, guard_tapped, guard_enter};
/* The camera handshake with War Journalist's HellForge port (src/photo_handshake.h): goose_photo.dll's
 * goose_photo_camera_wanted() answers 1 from the P press until Photo Mode has given the camera back. While it does, this
 * mod's hotkeys are off as under look capture, and the runtime sees another camera owner (tfp_wire_set_photo_camera):
 * the camera, FOV, blur, near, head and movement policies stop on the next update and run again once it is 0. */
#include "photo_handshake.h"
static TfpPhotoHandshake photo_handshake;
/* round 2: pinned for the poll (a reference of this mod's own), given back by photo_release after the export's call */
static void *photo_module(void *u) { (void)u; HMODULE m = NULL; return GetModuleHandleExW(0, L"" TFP_PHOTO_DLL, &m) ? (void *)m : NULL; }
static void photo_release(void *u, void *module) { (void)u; FreeLibrary((HMODULE)module); }
static TfpPhotoWantedFn photo_proc(void *u, void *module) {
  (void)u;
  return (TfpPhotoWantedFn)(void *)GetProcAddress((HMODULE)module, TFP_PHOTO_EXPORT);
}
static void photo_say(void *u, const char *line) { (void)u; say("%s", line); }
static bool photo_camera_tick(void) { /* once a tick, game thread: true while Photo Mode wants the camera */
  static const TfpPhotoHandshakeIo io = {NULL, photo_module, photo_proc, photo_say, photo_release};
  const bool wanted = tfp_photo_handshake_poll(&photo_handshake, &io, GetTickCount64());
  tfp_wire_set_photo_camera(&wire, wanted); /* again after start() (its tfp_wire_init clears it): tick_body */
  return photo_now = wanted;
}
/* Round 41: F11 (the old toggle key, HellForge's Armor LUT editor now) pressed in the game gets one notice naming the
 * toggle key (src/f11_hint.h): the host's HUD, the chat/overlay/panel answers of the guard above, F11 only read. */
#include "f11_hint.h"
static TfpF11Hint f11_hint;
static TfpF11HintHud f11_hud;
static bool f11_show(void *u, const char *notice, char *why, size_t why_size) {
  (void)u;
  HMODULE host = GetModuleHandleA(OV_HOST_DLL);
  OvApiFn get = host ? (OvApiFn)(void *)GetProcAddress(host, "ov_api") : NULL;
  return tfp_f11_hint_hud_show(&f11_hud, get ? get(3) : NULL, "goose.true-first-person/f11-notice", notice, why, why_size);
}
static void f11_hint_tick(int toggle_key, bool focused) {
  static const TfpF11HintIo io = {NULL, guard_key, guard_chat, guard_overlay, guard_panel, guard_say_line, f11_show, guard_tapped};
  char name[16] = "";
#ifdef TFP_FEEL
  if (toggle_key) tfp_wire_menu_key_name(toggle_key, name);
#else
  if (toggle_key >= 'A' && toggle_key <= 'Z') snprintf(name, sizeof name, "%c", toggle_key);
#endif
  tfp_f11_hint_tick(&f11_hint, &io, GetTickCount64(), toggle_key, name, stage == RUNNING, focused);
}
#ifdef TFP_FEEL
/* Round 45: the cockpit frame (src/cockpit_frame.h). With See through the exosuit cockpit and Cockpit frame on, and
 * first person shown from an exosuit's seat (the camera lock's seat body and its seated flag, not gliding in or out;
 * the suit found and seen through, src/wire_engine.h TfpWireSeat), the Goose Overlay Host draws a static cockpit frame
 * as a HUD panel under an id of this load's own. The seat has no event: its body is an atomic the camera helper
 * publishes, read once a tick; the rest is read, and the host asked, only while seated or on leaving. */
#include "cockpit_frame.h"
static TfpCockpitFrame cockpit_frame;
static TfpCockpitHud cockpit_hud;
static char cockpit_panel_id[96];
static void cockpit_say(void *u, const char *line) { (void)u; say("%s", line); }
static const OvApi *cockpit_host(void) { /* the host as it is now (on the seat's edges only) */
  HMODULE host = GetModuleHandleA(OV_HOST_DLL);
  OvApiFn get = host ? (OvApiFn)(void *)GetProcAddress(host, "ov_api") : NULL;
  return get ? get(2) : NULL;
}
static bool cockpit_show(void *u, float opacity, char *why, size_t why_size) {
  (void)u;
  if (!cockpit_panel_id[0]) tfp_cockpit_panel_id(cockpit_panel_id, sizeof cockpit_panel_id, (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
  return tfp_cockpit_hud_show(&cockpit_hud, cockpit_host(), cockpit_panel_id, opacity, why, why_size);
}
static void cockpit_hide(void *u) { (void)u; tfp_cockpit_hud_hide(&cockpit_hud, cockpit_host()); }
static void cockpit_opacity(void *u, float opacity) { (void)u; tfp_cockpit_hud_opacity(&cockpit_hud, opacity); }
static bool cockpit_drawn(void *u, char *description, size_t size) { (void)u; return tfp_cockpit_hud_drawn(&cockpit_hud, description, size); }
static void cockpit_frame_tick(void) {
  static const TfpCockpitFrameIo io = {NULL, cockpit_say, cockpit_show, cockpit_hide, cockpit_opacity, cockpit_drawn};
  TfpCockpitFrameIn in = {false, false, false, false, 0};
  const uint32_t body = stage == RUNNING ? tfp_camera_lock_seat_body() : 0;
  if (body) {
    TfpCameraSeatStats c; tfp_camera_seat_stats(&c);
    in.seated = c.seated && !c.gliding;
  }
  if (!in.seated && !cockpit_frame.seat) return; /* on foot: nothing more */
  if (in.seated) {
    TfpWireSeat seat;
    in.see_through = tfp_locked_view_see_through_cockpit(&wire);
    in.option = tfp_locked_view_cockpit_frame(&wire);
    in.suit = tfp_wire_engine_seat(&wire, &seat) && seat.suit && seat.body == body;
    in.opacity = (float)(tfp_locked_view_cockpit_frame_opacity(&wire) / 100);
  }
  tfp_cockpit_frame_tick(&cockpit_frame, &io, GetTickCount64(), &in);
}
#endif
/* end of round 45's cockpit frame */
static void guard_resolve(void) {
  const uint64_t now = GetTickCount64();
  if (chat_layout.resolved || now < chat_next_try || !tfp_win_game()) return;
  char why[160];
  chat_next_try = now + 5000;
  if (tfp_chat_resolve(guard_read, NULL, tfp_win_game(), FP_GAME_SIZE, &chat_layout, why, sizeof why))
    say("Keys: the toggle key waits while the game's chat is open (its flag at UI root game+0x%llx + 0x%x, from two of the game's "
        "own chat-gated handlers)", (unsigned long long)(chat_layout.root - tfp_win_game()), (unsigned)chat_layout.flag);
  else if (strcmp(why, chat_why)) {
    snprintf(chat_why, sizeof chat_why, "%s", why);
    say("Keys: the game's chat state is not readable yet (%s); until it is, a toggle press right after other typing is ignored", why);
  }
}
/* Round 57: the first tick, with its step skipped (the last start stopped in it), waits 15 seconds after the game's first update. */
static uint64_t first_tick_wait_until;
static bool first_tick_seen;
static bool first_tick_ready(void) {
  if (!first_tick_seen) {
    first_tick_seen = true;
    if (!start_step(TFP_START_FIRST_TICK)) {
      first_tick_wait_until = GetTickCount64() + 15000;
      say("Start: the first tick's checks wait 15 seconds (the last start stopped in the first tick)");
    }
  }
  return GetTickCount64() >= first_tick_wait_until;
}
/* Round 57: the start-up is complete once the quit guard was tried and (feel) the engine checks ran, the placement editor
 * and the settings menu are settled; at most 30 seconds after Ready. Then start-progress.txt goes, and a skip of this start
 * is shown once on the screen (the host's HUD, as the F11 notice; not when a NEST registration was the step skipped). */
static uint64_t running_since;
static TfpF11HintHud start_hud;
static void start_settle(void) {
  if (start_trace.ended) return;
  const uint64_t now = GetTickCount64();
  bool settled = quit_guard_tried;
#ifdef TFP_FEEL
  settled = settled && tfp_mod_editor_settled() && tfp_wire_panel_choice(&wire) != TFP_CHOICE_DECIDING &&
            (!engine_hooked || tfp_wire_engine_state(&wire, TFP_WE_HEAD) != TFP_WE_WAITING);
#endif
  if (!settled && now < running_since + 30000) return;
  tfp_start_trace_end(&start_trace, true);
  char notice[200], why[160];
  if (tfp_start_trace_notice(&start_trace, notice, sizeof notice) && !start_trace.skip[TFP_START_EDITOR_PANEL] && !start_trace.skip[TFP_START_SETTINGS_PANEL]) {
    HMODULE host = GetModuleHandleA(OV_HOST_DLL);
    OvApiFn get = host ? (OvApiFn)(void *)GetProcAddress(host, "ov_api") : NULL;
    if (!tfp_f11_hint_hud_show(&start_hud, get ? get(3) : NULL, "goose.true-first-person/start-notice", notice, why, sizeof why))
      say("Start: the notice could not be shown on the screen (%s)", why);
  }
}
#ifdef TFP_FEEL
/* Round 57: after the pins, lua51.dll is checked and the hooks armed (src/engine.c eng_arm), then the tick waits for the
 * engine's state, caught at the game's next script call (at most 3 seconds), so that start() and the Ready lines come
 * as before. False: not yet. */
static int engine_check_stage; /* 0 not begun, 1 armed and waiting for the state, 2 done */
static uint64_t engine_wait_until;
static bool engine_check(uint64_t now) {
  if (engine_check_stage == 2) return true;
  if (engine_check_stage == 0) {
    engine_check_stage = 2;
    if (!engine_hooked) return true;
    if (!start_step(TFP_START_LUA_CHECK)) {
      engine_hooked = false;
      snprintf(engine_refusal, sizeof engine_refusal, "skipped this start (the last start stopped while lua51.dll was checked and the state caught); "
               "the lua51.dll hooks stay passive");
      return true;
    }
    char why[200];
    if (!eng_arm(GetCurrentThreadId(), why, sizeof why)) {
      engine_hooked = false;
      snprintf(engine_refusal, sizeof engine_refusal, "%s; the lua51.dll hooks stay passive (every call passes straight through)", why);
      start_done(TFP_START_LUA_CHECK);
      return true;
    }
    engine_check_stage = 1, engine_wait_until = now + 3000;
    if (!eng_ready()) return false; /* caught at the game's script update after this tick */
  }
  if (!eng_ready() && now < engine_wait_until) return false;
  if (!eng_ready()) say("Waiting: the engine's Lua state was not caught within 3 seconds of the checks; starting without it (it is caught at a later script call)");
  start_done(TFP_START_LUA_CHECK);
  engine_check_stage = 2;
  return true;
}
/* Round 57: the engine binder's checks as start-up steps (src/wire_engine.h tfp_wire_engine_set_start_steps). */
static TfpStartStep engine_step(int what) {
  return what == TFP_WE_HEAD ? TFP_START_ENGINE_HEAD : what == TFP_WE_SLEEVES ? TFP_START_ENGINE_ARMS : what == TFP_WE_GRIP ? TFP_START_ENGINE_GRIP : TFP_START_MATHS;
}
static bool engine_step_begin(int what) { return start_step(engine_step(what)); }
static void engine_step_done(int what) { start_done(engine_step(what)); }
#endif
static bool pins_passed;
static void tick_body(void) {
  if (stage == WAIT_MODULES && !first_tick_ready()) return; /* round 57 */
  /* Photo Mode's camera handshake, first: the per-tick paths just below (fov_lock_tick, lock_note) and arms_tick read it */
  const bool photo = stage != REFUSED && photo_camera_tick();
#ifdef TFP_FEEL
  int64_t mark = perf_qpc(); /* round 28: the sections of the Perf line */
  if (stage == RUNNING) { gate_note(); steady_note(); ads_seat_tick(); }
  cockpit_frame_tick(); /* round 45: the cockpit frame over the see-through seat; hidden when not RUNNING */
#endif
  if (stage == RUNNING) { quit_guard(); start_settle(); fov_lock_tick(); lock_note(); fov_note(); }   /* not earlier: the game module and the guarded reader are set up in WAIT_MODULES */
#ifdef TFP_FEEL
  perf_lap(TFP_PERF_PRE, &mark);
#endif
  if (stage == REFUSED) return;
  tick_thread = GetCurrentThreadId();
  if (!told_tick_thread) {
    told_tick_thread = true;
    say("Tick: game-thread callback on thread %lu (HellForge runs it before the game's own update)", (unsigned long)GetCurrentThreadId());
  }
  if (stage == WAIT_MODULES) {
    start_done(TFP_START_FIRST_TICK);
    if (!start_step(TFP_START_IMAGE)) {
      refuse("its image checks are skipped this start: the last start stopped in them (start-progress.txt in the settings' folder)");
      return;
    }
    if (!tfp_win_setup(hf, owner)) { start_done(TFP_START_IMAGE); return; }
    if (conflicting_mod()) {
      refuse(TFP_CONFLICT_ID " is loaded. It hooks game.dll+0x12b2ae0 (the aim controller's exit), which this mod pins; switch it off "
             "on the Mods page");
      return;
    }
    if (!image_is(tfp_win_game(), FP_GAME_STAMP, FP_GAME_SIZE) || !image_is(tfp_win_exe(), FP_EXE_STAMP, FP_EXE_SIZE)) {
      refuse("game.dll or helldivers2.exe is not the image of build 25480438");
      return;
    }
    say("Image: game.dll and helldivers2.exe are build 25480438");
    start_done(TFP_START_IMAGE);
    stage = WAIT_PINS;
  }
#ifdef TFP_FEEL
  /* The toggle key is the menu's (default U, a stored F11 reads as U: src/wire_menu.h; 0: unbound). Polled as before: the SDK
   * has no key event. */
  const int toggle_key = stage == RUNNING ? tfp_wire_menu_toggle_key(&wire) : TFP_TOGGLE_KEY;
#else
  const int toggle_key = TFP_TOGGLE_KEY;
#endif
  /* Photo Mode's camera handshake (polled at the top of the tick): while it wants the camera the hotkeys below see an
   * unfocused game, so nothing is pressed, and the runtime pauses. Their edges are held meanwhile (toggle_hold, and the
   * editor's below; tfp_wire_menu_key_hold), not told "up": a key still down when Photo Mode gives the camera back is
   * no press, only a new press after it is. F10 is off as well (tfp_mod_panel_set_keys_off). */
  const bool focused = tfp_win_focused() && !photo;
  /* round 50: the keys below are level-polled once a tick, and a tap that began and ended between two ticks (20 to 30
   * ticks a second in a heavy mission, fewer in a hitch) is a press too: src/key_tap.h, tfp_win_keys_begin */
  tfp_win_keys_begin(focused);
  for (char keys_line[320]; tfp_win_keys_note(keys_line, sizeof keys_line);) say("%s", keys_line);
  if (toggle_key && focused) guard_resolve();
  /* round 36b/36c: the press, refused while text is typed (src/key_guard.h tfp_key_guard_toggle) */
  const bool pressed = tfp_key_guard_toggle(&key_guard, &guard_io, GetTickCount64(), toggle_key, focused, !chat_layout.resolved);
  if (photo) toggle_hold(toggle_key);
  f11_hint_tick(toggle_key, focused); /* round 41: F11 pressed in the game, one notice naming the toggle key */
  if (stage == WAIT_PINS) {
    uint64_t now = GetTickCount64();
    if (pressed) say("Refused: the toggle key before the game's code pages could be read; try again once a mission or the ship is loaded");
    if (!pins_passed) {
      if (now < next_pin_check) return;
      next_pin_check = now + 500;
      if (!start_step(TFP_START_PINS)) {
        refuse("its code pins are skipped this start: the last start stopped while they were compared (start-progress.txt in the settings' folder)");
        return;
      }
      int pins = check_pins(true);
      if (pins < 0 && !told_waiting) {
        told_waiting = true;
        say("Waiting: some pinned code pages are not readable yet (they are once a player exists)");
      }
      const bool ready = pins > 0 && fields_ready();
      start_done(TFP_START_PINS);
      if (!ready) return;
      pins_passed = true;
    }
#ifdef TFP_FEEL
    if (!engine_check(now)) return; /* round 57: lua51.dll checked, the hooks armed, the engine's state caught */
#endif
    if (!start_step(TFP_START_SETTINGS)) {
      refuse("its start (settings, binders) is skipped this start: the last start stopped in it (start-progress.txt in the settings' folder)");
      return;
    }
    start();
    start_done(TFP_START_SETTINGS);
    if (stage != RUNNING) return;
    running_since = GetTickCount64();
    tfp_wire_set_photo_camera(&wire, photo); /* round 2: start()'s tfp_wire_init cleared it; this tick's frame already yields */
  }
  if (pressed) wire.toggle_requested = true;

  char extra[160];
  snprintf(extra, sizeof extra, "calls=cam:%u,fov:%u,near:%u,blur:%u", tfp_win_hook(0)->calls, tfp_win_hook(1)->calls, tfp_win_hook(2)->calls,
           tfp_win_hook(3)->calls);
#ifdef TFP_FEEL
  /* Engine values made in the tick live in the engine's per-frame buffer (src/engine.h). */
  eng_temp_begin();
  tfp_wire_feel_begin(&wire);
  mark = perf_qpc();
  /* The editor's key (the menu's; default Page Up), on its edge. The panel is registered before the menu, so
   * the menu knows whether to offer the editor. */
  int editor_key = tfp_wire_menu_editor_key(&wire, TFP_EDITOR_KEY);
  tfp_mod_editor_tick(hf, owner, editor_key);
  const bool editor_down = editor_key && focused && tfp_win_key_level(editor_key);
  const bool editor_tapped = editor_key && focused && !editor_down && tfp_win_key_tapped(editor_key); /* round 50: down and up in one tick */
  const bool editor_pressed = tfp_wire_menu_key_edge(&editor_edge, editor_key, editor_down || editor_tapped);
  if (editor_tapped) tfp_wire_menu_key_edge(&editor_edge, editor_key, false);
  if (photo) tfp_wire_menu_key_hold(&editor_edge, editor_key); /* round 2: a key held across Photo Mode's end is no press */
  if (editor_pressed) {
    const char *refused = tfp_wire_editor_toggle(&wire);
    if (refused) say("Placement editor: %s", refused);
  }
  tfp_mod_panel_set_keys_off(photo || look_captured()); /* round 2: F10 off while Photo Mode has the camera or look capture is held */
  if (tfp_mod_editor_settled()) tfp_mod_panel_tick(hf, owner, &wire, panel_wanted, menu_unavailable(), tfp_wire_editor_toggle);
  perf_lap(TFP_PERF_MENUS, &mark);
  tfp_wire_frame(&wire, extra);
  perf_lap(TFP_PERF_FRAME, &mark);
  perf_effects(TFP_PERF_FRAME);
  entry_note();
  head_note();   /* before the trace: a "Head:" line then stands above the rows of the frames it is about */
  warp_note();   /* round 22: the Warp Pack's glow */
  orphan_note(); /* before the trace: its edges open a trace window too */
  trace_note();
  draw_view_note();
  perf_lap(TFP_PERF_NOTES, &mark);
  tfp_wire_panel_frame(&wire);         /* what the user did in the mod's own panel since the last tick */
  tfp_wire_menu_frame(&wire);          /* the menu's queued buttons and toggles, and the two status rows */
  tfp_wire_options_tick(&wire, &options); /* Animated arms, Weapon put-away, Smooth eye: a changed answer reaches its setter (not during a hold) */
  tfp_wire_settings_save_frame(&wire); /* writes only when the store changed since the last write */
  perf_lap(TFP_PERF_MENUS, &mark);
  eng_temp_end();
  perf_lap(TFP_PERF_FRAME, &mark); /* the frame's engine temporaries, released */
  arms_tick();
  perf_lap(TFP_PERF_ARMS, &mark);
  for (int i = 0; i < TFP_WIN_POSE_HOOKS; i++) {
    const TfpWinHook *hook = tfp_win_pose_hook(i);
    if (hook->refused) {
      say("Refused: the pose %s slot was not swapped: the function it points at is not the pinned one (read with read_code)", tfp_win_pose_hook_name(i));
      tfp_win_pose_hook_refusal_seen(i);
    }
    if (hook->first_thread && !pose_hook_told[i]) {
      pose_hook_told[i] = true;
      say("Hook: pose %s first fired on thread %lu, called from game+%#llx (the tick is thread %lu)", tfp_win_pose_hook_name(i),
          (unsigned long)hook->first_thread, (unsigned long long)(hook->first_return - tfp_win_game()), (unsigned long)GetCurrentThreadId());
    }
  }
#else
  tfp_wire_frame(&wire, extra);
#endif

  {
    char why[160];
    if (tfp_win_mouse_note(why, sizeof why))
      say(*why ? "Aim button: %s" : "Aim button: read from the engine (Mouse.button at exe+0x482480, proven), as retail reads it%s", *why ? why : "");
  }
  for (int i = 0; i < TFP_WIN_HOOKS; i++) {
    const TfpWinHook *hook = tfp_win_hook(i);
    if (hook->refused) {
      say("Refused: the %s slot was not swapped: the function it points at is not the pinned one (read with read_code)", tfp_win_hook_name(i));
      tfp_win_hook_refusal_seen(i);
    }
    if (hook->first_thread && !hook_told[i]) {
      uint64_t from = hook->first_return, game = tfp_win_game();
      hook_told[i] = true;
      say("Hook: %s first fired on thread %lu, called from game+%#llx (the tick is thread %lu)", tfp_win_hook_name(i),
          (unsigned long)hook->first_thread, (unsigned long long)(from - game), (unsigned long)GetCurrentThreadId());
    }
  }
}

static void tick(HfMod *mod, float dt, void *unused) {
  (void)mod; (void)dt; (void)unused;
  InterlockedExchange(&in_tick, 1);
  if (!InterlockedCompareExchange(&closing, 0, 0)) {
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    tick_body();
    QueryPerformanceCounter(&t1);
    const LONG64 spent = t1.QuadPart - t0.QuadPart;
    tick_cost_total += spent, tick_cost_count++;
    if (spent > tick_cost_max) tick_cost_max = spent;
#ifdef TFP_FEEL
    perf_close(spent);
#endif
  }
#ifdef TFP_FEEL
  else if (!InterlockedCompareExchange(&release_state, 0, 0)) release_on_game_thread();
#endif
  InterlockedExchange(&in_tick, 0);
}

/* The session is ending (possibly under the loader lock, other threads gone): no game call, no
 * lock, no helper state. Only put the dispatch slots back if they still hold this mod's hooks. */
static void session_end(HfMod *mod, HfEvent event, void *unused) {
  (void)event; (void)unused;
  unsigned restored = tfp_win_restore_slots();
#ifdef TFP_FEEL
  InterlockedExchange(&casing_align_thread, 0);
  (void)tfp_render_slot_carry_trial(false);
  restored += tfp_win_pose_restore_slots();
  restored += tfp_render_slot_restore();
#endif
  hf->log(mod, "Session end: %u dispatch slot(s) put back", restored);
  tfp_start_trace_end(&start_trace, false); /* round 57: a session that ended before the start-up was complete is no stop */
}

#ifdef TFP_FEEL
/* SDK 16, "live": true. HellForge is taking this build out of the running game (reason: removed, or
 * replaced by a new build). Called on the loader's change thread: no game call, no engine call and
 * no helper call from here. It only succeeds when the mod already holds nothing in the game, which
 * the tick's own stop paths (toggled off) bring about; then the dispatch slots are put back as at the
 * session's end. Anything else: 1, and HellForge keeps this build for the session. */
__declspec(dllexport) int hellforge_mod_unload(const HfApi *api, HfMod *mod, uint32_t reason) {
  const char *why = NULL;
  (void)api;
  /* The game thread answers: it checks that nothing is held and takes the menu out of DBF-MCM, which
   * only that thread may do. */
  InterlockedExchange(&release_state, 0);
  InterlockedExchange(&closing, 1);
  for (int waited = 0; !InterlockedCompareExchange(&release_state, 0, 0) && waited < 2000; waited++) Sleep(1);
  LONG answer = InterlockedCompareExchange(&release_state, 0, 0);
  if (answer == 2) why = release_why;
  else if (!answer) {
    /* No game update came in two seconds. Without a menu registration this thread can still judge it, once no update is in flight. */
    for (int waited = 0; InterlockedCompareExchange(&in_tick, 0, 0); waited++) {
      if (waited >= 2000) { why = "a game update of this mod did not finish within 2 seconds"; break; }
      Sleep(1);
    }
    if (!why && tfp_mod_menu_registered())
      why = "the game thread did not run during the change, and the settings menu can only be taken out of DBF-MCM from it";
    if (!why && stage == RUNNING) why = tfp_wire_feel_held(&wire);
    if (!why) why = tfp_arm_drive_held(); /* joint values can only be put back from the game thread */
  }
  unsigned render_restored = 0;
  if (!why && tfp_render_slot_render_camera_hooked()) why = "the render camera continuity hook stays for the session";
  if (!why && casing_update_hooked) why = "the casing alignment trial's renderer hooks stay for the session";
  if (!why && tfp_render_slot_carry_hooked()) why = "the carry pool trial's renderer hook stays for the session";
  if (!why) {
    /* The render hook comes out first; a world render that is inside it now (it stays inside for a whole draw)
     * must have returned before this build may be taken out of memory. */
    render_restored = tfp_render_slot_restore();
    tfp_copy_watch_end(); /* round 74: the debug registers cleared and the handler out */
    /* round 74: HellForge's unhook of game+0x127a420 left the function's entry broken in the game (the next call jumped to
     * 0x1a408c0 and faulted, session 1): the rig hook, once placed, is never taken out, so this build stays for the session */
    if (tfp_render_slot_rig_hooked()) why = "the hook of the first-person rig's update (game+0x127a420, arm_points.txt) stays for the session";
    /* round 81: the skin matrix copy's hook runs on the job workers and is never taken out either (the reach's early refill) */
    else if (tfp_render_slot_skin_hooked()) why = "the hook of the skin matrix copy (exe+0x4f20b0, the left arm's reach) stays for the session; the change applies at the next start";
    for (int waited = 0; !why && !tfp_render_slot_idle(); waited++) {
      if (waited >= 2000) { why = "a world render did not leave this mod's render hook within 2 seconds"; break; }
      Sleep(1);
    }
  }
  /* round 50: the keyboard hook (src/key_tap.h) must be off the game window's thread, and no call of it under way,
   * before this build may be taken out of memory. Last: nothing after it refuses. */
  if (!why && !tfp_win_keys_end()) why = "the keyboard hook on the game window's thread could not be taken off";
  if (why) {
    InterlockedExchange(&release_state, 0);
    InterlockedExchange(&closing, 0);
    hf->log(mod, "Refused: live %s: %s. This build stays for the session.", reason == HF_UNLOAD_REPLACE ? "replace" : "removal", why);
    return 1;
  }
  eng_set_script_probe(NULL);
  tfp_start_trace_end(&start_trace, false); /* round 57 */
  tfp_mod_editor_retire();   /* its panel stays registered with the overlay host: closed, and drawing nothing */
  tfp_mod_panel_retire();    /* the settings panel likewise */
  tfp_cockpit_hud_retire(&cockpit_hud, cockpit_host()); /* round 45: the cockpit frame's HUD panel likewise (closed already: no seat is held) */
  unsigned restored = tfp_win_restore_slots() + tfp_win_pose_restore_slots() + render_restored;
  hf->log(mod, "Live %s: the mod held nothing in the game; %u dispatch slot(s) put back; this build does nothing from here on.",
          reason == HF_UNLOAD_REPLACE ? "replace" : "removal", restored);
  return 0;
}
#endif

__declspec(dllexport) int hellforge_mod_init(const HfApi *api, HfMod *mod) {
  if (!api || !mod || api->version < 16 || api->size < offsetof(HfApi, read_code) + sizeof api->read_code || !api->log || !api->read ||
      !api->write || !api->read_code || !api->module_base || !api->build_id || !api->on_game_thread || !api->on) return 1;
  hf = api;
  owner = mod;
  if (strcmp(api->build_id(), "25480438")) {
    api->log(mod, "Refused: this build of True First Person is for game build 25480438, not %s", api->build_id());
    return 1;
  }
#ifdef TFP_FEEL
  bool live = api->size >= offsetof(HfApi, load_phase) + sizeof api->load_phase && api->load_phase && api->load_phase(mod) == HF_LOAD_LIVE;
  say("True First Person " TFP_VIEW_VERSION " (feel build): retail 0.5.41-smooth.66 in C for build 25480438. %s", live
      ? "Set up live, while the game runs: the same set-up as at the game's start." : "Set up as the game started.");
  start_trace_open(); /* round 57: what the last start left; this start's breadcrumbs */
  /* hooks lua51.dll's lua_pcall / lua_close, from the loader's thread as the donor did; passive until the first tick has
   * checked the game and lua51.dll (round 57, src/engine.h eng_arm) */
  if (start_step(TFP_START_LUA_HOOKS)) engine_hooked = tfp_win_engine_init(api, mod), start_done(TFP_START_LUA_HOOKS);
  else snprintf(engine_refusal, sizeof engine_refusal, "skipped this start (the last start stopped while lua51.dll was hooked); lua51.dll is not hooked");
  tfp_wire_engine_set_start_steps(engine_step_begin, engine_step_done);
#else
  start_trace_open();
  say("True First Person " TFP_VIEW_VERSION " (view only): retail 0.5.41-smooth.66 in C for build 25480438.");
#endif
  api->on(mod, HF_EVENT_SESSION_END, session_end, NULL);
  if (!api->on_game_thread(mod, tick, NULL)) {
    say("Refused: the game-thread callback could not be registered");
    tfp_start_trace_end(&start_trace, false);
    return 1;
  }
  return 0;
}
