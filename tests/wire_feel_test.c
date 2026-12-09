/* The feel build's join (src/wire_feel.c) and the motion binder's adapters (src/wire_motion.c),
 * run with no game behind them: every read fails, the engine's script state never arrives, the pose
 * helper is a scripted table. What this proves: all five module binders can be bound together, the
 * runtime's on_enable and its per-update order run through them without a fault, each module that
 * cannot work says so, and the adapters with logic of their own (snapshot and action-state shapes,
 * presentation:action / :resume, the Feel line, the markers table) answer as written.
 * It does not prove anything about the game: that is docs/wiring/WIRING-FEEL.md, "unproven". */
#include "wire_feel.h"
#include "wire_off.h"
#include "feel_bound.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { printf("wire feel: FAILED %s (line %d)\n", #x, __LINE__); for (int i_ = 0; i_ < line_count; i_++) printf("  log: %s\n", lines[i_]); return 1; } } while (0)
static char lines[256][900];
static int line_count;
static void capture(void *user, const char *text) { (void)user; if (line_count < 256) snprintf(lines[line_count++], sizeof lines[0], "%s", text); }
static bool logged(const char *part) { for (int i = 0; i < line_count; i++) if (strstr(lines[i], part)) return true; return false; }

/* ---- a host with no game behind it ---- */
static double now_seconds = 100;
static uint64_t no_module(void *u, TfpOpsModule which) { (void)u; (void)which; return 0; }
static bool no_read(void *u, uint64_t at, void *out, size_t size) { (void)u; (void)at; (void)out; (void)size; return false; }
static bool no_write(void *u, uint64_t at, const void *bytes, size_t size) { (void)u; (void)at; (void)bytes; (void)size; return false; }
static void no_query(void *u, uint64_t at, TfpOpsRegion *out) { (void)u; (void)at; memset(out, 0, sizeof *out); }
static bool no_call(void *u, TfpOpsNative which, uint64_t address, const uint64_t args[4], uint64_t *result, TfpOpsText *raised) {
  (void)u; (void)which; (void)address; (void)args; (void)result;
  raised->present = true;
  snprintf(raised->text, sizeof raised->text, "no game");
  return false;
}
static double test_clock(void *u) { (void)u; return now_seconds; }
static int64_t fake_tick_count;
static int64_t fake_ticks(void) { return fake_tick_count += 3; } /* round 32: the laps' clock */
static int test_mouse(void *u, int button) { (void)u; (void)button; return 0; }
static uint32_t h_validate_c(const TfpCameraConfig *c) { (void)c; return 0; }
static uint32_t h_begin_c(const TfpCameraConfig *c, uint64_t *g) { (void)c; (void)g; return 0; }
static uint32_t h_end(uint64_t g) { (void)g; return 1; }
static uint32_t h_stats_c(uint64_t g, TfpCameraStats *s) { (void)g; (void)s; return 0; }
static uint32_t h_error(void) { return 0; }
static uint32_t h_generation(uint64_t g) { (void)g; return 0; }
static uint32_t h_handoff(uint64_t g, float a, float b) { (void)g; (void)a; (void)b; return 0; }
static uint32_t h_u32(uint64_t g, uint32_t v) { (void)g; (void)v; return 0; }
static uint32_t h_validate_f(const TfpFovConfig *c) { (void)c; return 0; }
static uint32_t h_begin_f(const TfpFovConfig *c, uint64_t *g) { (void)c; (void)g; return 0; }
static uint32_t h_bind_f(uint64_t g, uint64_t r, uint32_t w) { (void)g; (void)r; (void)w; return 0; }
static uint32_t h_transition_f(uint64_t g, uint64_t e, float p, uint32_t a) { (void)g; (void)e; (void)p; (void)a; return 0; }
static uint32_t h_stats_f(uint64_t g, TfpFovStats *s) { (void)g; (void)s; return 0; }
static uint32_t h_begin_n(const TfpNearConfig *c, uint64_t *g) { (void)c; (void)g; return 0; }
static uint32_t h_set_n(uint64_t g, float a, float b) { (void)g; (void)a; (void)b; return 0; }
static uint32_t h_stats_n(uint64_t g, TfpNearStats *s) { (void)g; (void)s; return 0; }
static uint32_t h_validate_b(const TfpBlurConfig *c) { (void)c; return 0; }
static uint32_t h_begin_b(const TfpBlurConfig *c, uint64_t *g) { (void)c; (void)g; return 0; }
static uint32_t h_stats_b(uint64_t g, TfpBlurStats *s) { (void)g; (void)s; return 0; }

/* ---- a pose helper that is never reached (no game: the backend refuses before prepare) ---- */
static unsigned pose_calls;
static uint32_t p_config(const TfpPoseConfig *c) { (void)c; pose_calls++; return 1; }
static uint32_t p_begin(const TfpPoseConfig *c, uint64_t *g) { (void)c; (void)g; pose_calls++; return 0; }
static uint32_t p_xyz(uint64_t g, float x, float y, float z) { (void)g; (void)x; (void)y; (void)z; pose_calls++; return 0; }
static uint32_t p_transform(uint64_t g, float a, float b, float c, float d, float e, float f, float h) {
  (void)g; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)h; pose_calls++; return 0;
}
static uint32_t p_u32(uint64_t g, uint32_t v) { (void)g; (void)v; pose_calls++; return 0; }
static uint32_t p_transition(uint64_t g, uint64_t e, float p, uint32_t a) { (void)g; (void)e; (void)p; (void)a; pose_calls++; return 0; }
static uint32_t p_end(uint64_t g) { (void)g; pose_calls++; return 0; }
static uint32_t p_stats(uint64_t g, TfpPoseHelperStats *s) { (void)g; (void)s; pose_calls++; return 0; }
static uint32_t p_depth(uint64_t g, TfpPoseDepthStats *s) { (void)g; (void)s; pose_calls++; return 0; }
static uint32_t p_input(uint64_t g, TfpPoseInputStats *s) { (void)g; (void)s; pose_calls++; return 0; }
static uint32_t p_error(void) { return 7; }
static uint64_t pose_tick(void *u) { (void)u; return 1000; }

/* ---- an engine whose script state never arrives ---- */
static bool e_ready(void *u) { (void)u; return false; }
static uint64_t e_generation(void *u) { (void)u; return 0; }
static const char *e_error(void *u) { (void)u; return "no engine"; }
static bool e_has(void *u, const char *p) { (void)u; (void)p; return false; }
static uintptr_t e_cfunction(void *u, const char *p) { (void)u; (void)p; return 0; }
static bool e_call(void *u, const char *p, const char *s, va_list a) { (void)u; (void)p; (void)s; (void)a; return false; }
static void e_unref(void *u, TfpEngRef *r) { (void)u; *r = 0; }
static uintptr_t e_pointer(void *u, TfpEngRef r) { (void)u; (void)r; return 0; }
static int e_type(void *u, TfpEngRef r) { (void)u; (void)r; return -1; }
static bool e_boolean(void *u, TfpEngRef r, bool *o) { (void)u; (void)r; (void)o; return false; }
static int e_len(void *u, TfpEngRef t) { (void)u; (void)t; return 0; }
static bool e_index(void *u, TfpEngRef t, int i, TfpEngRef *o) { (void)u; (void)t; (void)i; (void)o; return false; }
static int e_array(void *u, TfpEngRef t, uintptr_t *o, int m) { (void)u; (void)t; (void)o; (void)m; return -1; }
static double e_ticks(void *u) { (void)u; return now_seconds; }
static uint64_t e_exe(void *u) { (void)u; return 0; }

/* ---- an effects platform with no engine and no game ---- */
static bool f_ready(void *u, const char **why) { (void)u; *why = "no engine"; return false; }
static uint64_t f_zero(void *u) { (void)u; return 0; }
static uint64_t f_function(void *u, const char *p) { (void)u; (void)p; return 0; }
static bool f_table(void *u, const char *n) { (void)u; (void)n; return false; }
#define NO(e) do { *(e) = "no engine"; return false; } while (0)
static bool f_render_setting(void *u, const char *k, int *v, const char **e) { (void)u; (void)k; (void)v; NO(e); }
static TfpFxSet f_set_render_setting(void *u, const char *k, bool v, const char **e) { (void)u; (void)k; (void)v; *e = "no engine"; return TFP_FX_SET_RAISED; }
static bool f_main_world(void *u, uint64_t *w, const char **e) { (void)u; (void)w; NO(e); }
static bool f_entities(void *u, uint64_t w, uint64_t *l, uint32_t c, TfpVignetteList *k, uint32_t *n, const char **e) { (void)u; (void)w; (void)l; (void)c; (void)k; (void)n; NO(e); }
static bool f_component(void *u, uint64_t w, uint64_t *m, const char **e) { (void)u; (void)w; (void)m; NO(e); }
static bool f_alive(void *u, uint64_t x, bool *a, const char **e) { (void)u; (void)x; (void)a; NO(e); }
static bool f_instances(void *u, uint64_t m, uint64_t x, double *i, uint32_t c, uint32_t *n, const char **e) { (void)u; (void)m; (void)x; (void)i; (void)c; (void)n; NO(e); }
static bool f_get(void *u, uint64_t m, uint64_t x, double i, const char *p, TfpVignetteValue *o, const char **e) { (void)u; (void)m; (void)x; (void)i; (void)p; (void)o; NO(e); }
static bool f_set(void *u, uint64_t m, uint64_t x, double i, const char *p, bool v, bool *r, const char **e) { (void)u; (void)m; (void)x; (void)i; (void)p; (void)v; (void)r; NO(e); }
static bool f_find(void *u, bool i, const char *n, bool *h, double *k, const char **e) { (void)u; (void)i; (void)n; (void)h; (void)k; NO(e); }
static bool f_button(void *u, double k, bool *h, double *v, const char **e) { (void)u; (void)k; (void)h; (void)v; NO(e); }
static bool f_flag(void *u, bool *o, const char **e) { (void)u; (void)o; NO(e); }
static size_t f_query(void *u, uint64_t a, void *r, size_t s) { (void)u; (void)a; (void)r; (void)s; return 0; }
static int f_write(void *u, uint64_t a, const uint8_t *b, size_t s, size_t *w) { (void)u; (void)a; (void)b; (void)s; (void)w; return 0; }
static bool f_widget(void *u, uint64_t f, uint64_t w, uint8_t s, const char **e) { (void)u; (void)f; (void)w; (void)s; NO(e); }

static TfpWire wire;
static TfpWireFeel feel;
static bool text_is(TfpRtValue v, const char *text) { return v.kind == TFP_RT_TEXT && v.length == strlen(text) && !memcmp(v.text, text, v.length); }

/* The placement editor's platform, scripted: what the overlay host and DBF-MCM would answer. */
static struct { bool available, menu_open, busy, acquired, focused; int closes, draws, released, last_count; TfpEditorSample sample; bool down[256]; } ed;
static bool ed_available(void *u) { (void)u; return ed.available; }
static bool ed_menu_close(void *u) { (void)u; ed.closes++; ed.menu_open = false; return true; }
static bool ed_menu_is_open(void *u) { (void)u; return ed.menu_open; }
static bool ed_busy(void *u) { (void)u; return ed.busy; }
static bool ed_acquire(void *u) { (void)u; ed.acquired = true; return true; }
static bool ed_release(void *u) { (void)u; ed.acquired = false; ed.released++; return true; }
static bool ed_focused(void *u) { (void)u; return ed.focused; }
static bool ed_sample(void *u, TfpEditorSample *out) { (void)u; *out = ed.sample; return true; }
static bool ed_down(void *u, int key) { (void)u; return ed.down[key & 255]; }
static bool ed_resolution(void *u, double *w, double *h) { (void)u; *w = 1920; *h = 1080; return true; }
static void ed_draw(void *u, const TfpEdCommand *c, int n) { (void)u; (void)c; ed.draws++; ed.last_count = n; }
static bool ed_window(void *u, bool *focus, bool *cursor) { (void)u; *focus = true; *cursor = false; return true; }
static void ed_weapons(void *u, const TfpEwWeapon *list, int count) { (void)u; (void)list; (void)count; }   /* round 53: only with a drawn frame, which needs a game */
/* 0.7.2: the user folder's placement files, in memory */
static struct { char name[16][200]; char *text[16]; size_t length[16]; int count; bool refuse; } files;
static bool ed_file_create(void *u, const char *folder, const char *prefix, const char *text, size_t length, char *made, size_t made_size, char *why,
                           size_t why_size) {
  (void)u;
  if (files.refuse || files.count == 16) { snprintf(why, why_size, "the folder takes no file"); return false; }
  snprintf(files.name[files.count], sizeof files.name[0], "%s\\%s-20261207-120000-%d.json", folder, prefix, files.count);
  files.text[files.count] = malloc(length + 1);
  memcpy(files.text[files.count], text, length); files.text[files.count][length] = 0;
  files.length[files.count] = length;
  snprintf(made, made_size, "%s", files.name[files.count]);
  files.count++;
  return true;
}
static size_t ed_file_newest(void *u, const char *folder, char *name, size_t name_size, char *text, size_t size, char *why, size_t why_size) {
  (void)u;
  const size_t prefix = strlen(folder);
  for (int i = files.count - 1; i >= 0; i--)   /* the newest directly in the folder: not one of a subfolder */
    if (!strncmp(files.name[i], folder, prefix) && files.name[i][prefix] == '\\' && !strchr(files.name[i] + prefix + 1, '\\') && files.length[i] <= size) {
      snprintf(name, name_size, "%s", files.name[i]);
      memcpy(text, files.text[i], files.length[i]);
      return files.length[i];
    }
  snprintf(why, why_size, "no .json file in %s", folder);
  return 0;
}
static const TfpEditorPlatform editor_platform = {NULL, ed_available, ed_menu_close, ed_menu_is_open, ed_busy, ed_acquire, ed_release, ed_focused,
                                                  ed_sample, ed_down, ed_resolution, ed_draw, ed_window, ed_weapons, ed_file_create, ed_file_newest};

int main(void) {
  static const TfpCameraHelperApi camera = {h_validate_c, h_begin_c, h_end, h_stats_c, h_error, h_generation, h_handoff, h_u32, h_u32};
  static const TfpFovHelperApi fov = {h_validate_f, h_begin_f, h_bind_f, h_transition_f, h_end, h_stats_f, h_error};
  static const TfpNearHelperApi near_clip = {h_begin_n, h_set_n, h_end, h_stats_n, h_error};
  static const TfpBlurHelperApi blur = {h_validate_b, h_begin_b, h_end, h_stats_b, h_error};
  static const TfpPoseHelperApi pose = {p_config, p_config, p_begin, p_begin, p_begin, p_begin, p_xyz, p_xyz, p_transform, p_transform, p_u32,
                                        p_transition, p_end, p_stats, p_depth, p_input, p_error};
  static const TfpPoseAdapterIo pose_io = {NULL, NULL, pose_tick};
  static const TfpWireEngineApi engine = {NULL, e_ready, e_generation, e_error, e_has, e_cfunction, e_call, e_unref, e_pointer, e_type, e_boolean,
                                          e_len, e_index, e_array, e_ticks, e_exe};
  static const TfpFxPlatform effects = {NULL, f_ready, f_zero, f_function, f_table, f_zero, f_render_setting, f_set_render_setting, f_main_world,
                                        f_entities, f_component, f_alive, f_instances, f_get, f_set, f_find, f_button, f_flag, f_flag, f_query,
                                        f_write, f_widget, NULL};
  TfpOpsHost memory;
  memset(&memory, 0, sizeof memory);
  memory.module = no_module, memory.read = no_read, memory.write = no_write, memory.query = no_query, memory.call = no_call;
  TfpWirePlatform platform = {NULL, test_clock, test_mouse, capture};
  TfpWireHelpers helpers = {&camera, &fov, &near_clip, &blur};
  TfpRtValue r[30];

  /* ---- the motion binder's two shape conversions ---- */
  TfpOpsSnapshot ops;
  TfpSnapshot snap;
  memset(&ops, 0, sizeof ops);
  ops.base = 0x1000, ops.camera = 0x2000, ops.player = 0x3000, ops.body = 11, ops.viewmodel = 12, ops.weapon = 13, ops.weapon_unit = 14;
  ops.camera_kind = 6, ops.safe = true, ops.aiming = true, ops.full = true, ops.avatar_index = 2, ops.avatar_owner = 0x6000;
  memcpy(ops.controller_bytes, "\x01\x02\x03\x04\x05\x06", 6);
  tfp_wire_motion_snapshot(&ops, &snap);
  CHECK(snap.base == 0x1000 && snap.camera == 0x2000 && snap.player == 0x3000 && snap.body == 11 && snap.viewmodel == 12 && snap.weapon == 13);
  CHECK(snap.weapon_unit == 14 && snap.camera_kind == 6 && snap.safe && snap.aiming && snap.full && snap.avatar_index == 2 && snap.avatar_owner == 0x6000);
  CHECK(snap.mask == 0x04030201u && !memcmp(snap.controller_bytes, ops.controller_bytes, 6));
  TfpOpsAction action;
  TfpActionState state;
  memset(&action, 0, sizeof action);
  action.body = 11, action.layer_count = 20, action.resource_match = true;
  memcpy(action.resource, "\x11\x22\x33\x44\x55\x66\x77\x88", 8);
  action.sampled = 1u << 1 | 1u << 3 | 1u << 14, action.unknown = 1u << 14;
  action.states[1] = 75, action.states[3] = 71, action.states[14] = 9;
  tfp_wire_motion_action(&action, &snap, &state);
  CHECK(!strcmp(state.resource, "8877665544332211") && state.resource_match && state.layer_count == 20 && state.player.body == 11);
  CHECK(state.has[1] && state.has[3] && state.has[14] && !state.has[2] && state.states[3] == 71 && state.unknown_count == 1 && state.unknown_layers[0] == 14);

  /* ---- everything bound, no game ---- */
  tfp_wire_init(&wire, &memory, &platform, &helpers);
  TfpRtHost off = wire.host;
  static const char locked_json[] = "{\"format\":1,\"locked_view\":{\"kick_max_degrees\":11}}";
  TfpWireFeelParts parts = {NULL, 0, "settings.json", &pose, &pose_io, &engine, &effects, &editor_platform, locked_json, sizeof locked_json - 1, "locked_view.json", NULL, 0, "support_hand.json"};
  tfp_wire_feel_bind(&wire, &feel, &parts);
  CHECK(feel.has_pose && feel.has_motion && feel.has_engine && feel.has_effects && feel.has_editor && logged("Ready: placement editor bound"));
  CHECK(logged("Refused: settings:") && logged("Ready: settings are retail's defaults")); /* no file */
  CHECK(logged("Ready: locked view options read from locked_view.json") && tfp_locked_view_kick_max_degrees(&wire) == 11); /* its own file, read all the same */
  CHECK(logged("Ready: pose") && logged("Ready: motion bound") && logged("Ready: model shadows"));
  TfpRtHost *h = &wire.host;
  CHECK(wire.pose_helper && wire.placement_decode && wire.lease_extra && wire.controller_extra && wire.frame_extra && wire.pose_counts);
  CHECK(h->mod_set && h->config_field != off.config_field && h->actions_resolve != off.actions_resolve && h->motion_update != off.motion_update);
  CHECK(h->transition_action != off.transition_action && h->head_update != off.head_update && h->arm_pieces_new && h->grip_hand_new);
  CHECK(h->dof_update != off.dof_update && h->movement_update != off.movement_update && h->native_aim_update != off.native_aim_update);
  CHECK(h->aim_markers_update != off.aim_markers_update && h->helper_depth_stats != off.helper_depth_stats);
  /* what stays the view build's off answer */
  CHECK(h->editor_request_open != off.editor_request_open && h->editor_update != off.editor_update && h->compat_update == off.compat_update &&
        h->fird_start == off.fird_start);
  CHECK(h->head_positioner_start == off.head_positioner_start && h->camera_free_aim == off.camera_free_aim && h->menu_update == off.menu_update);

  /* tests/feel_bound.h is exactly what the binders replaced: every pointer of wire_off.h's lists is
   * either still wire_off.c's own function or named there (an optional pointer: NULL before, set now). */
#define SAME(name, ...) \
  if (((const void *)h->name != (const void *)off.name) != feel_bound(#name)) { printf("wire feel: %s is %s but feel_bound says otherwise\n", #name, (const void *)h->name != (const void *)off.name ? "bound" : "still off"); mismatches++; }
  int mismatches = 0;
  TFP_OFF_S0(SAME) TFP_OFF_S1(SAME) TFP_OFF_S2(SAME) TFP_OFF_ST(SAME) TFP_OFF_G0(SAME)
  SAME(menu_fird_person_arms) SAME(menu_show_torso) SAME(menu_near_options) SAME(menu_motion_options) SAME(arm_pieces_new) SAME(grip_hand_new)
  SAME(head_sdk_handles) SAME(camera_is_pinned) SAME(camera_look_stats) SAME(mod_set) SAME(actions_resolve) SAME(actions_saved)
  SAME(actions_default_placement) SAME(actions_weapon_info) SAME(actions_observed) SAME(config_field) SAME(config_action_mapped)
  SAME(helper_depth_stats) SAME(helper_input_stats) SAME(backend_prepare_pose) SAME(backend_alignment_context) SAME(backend_pose_status)
  SAME(arm_pieces_update) SAME(grip_hand_update) SAME(aim_markers_toggle) SAME(aim_markers_set_setting) SAME(motion_capture_neutral)
  SAME(editor_cancel) SAME(camera_free_aim) SAME(head_positioner_save) SAME(fird_start) SAME(ref_field)
#undef SAME
  CHECK(mismatches == 0);

  tfp_wire_feel_begin(&wire);
  CHECK(tfp_wire_call(&wire, TFP_RT_E_on_update, NULL, r) == TFP_RT_OK);
  CHECK(tfp_wire_call(&wire, TFP_RT_E_on_enable, NULL, r) == TFP_RT_OK);
  CHECK(!logged("Idle. F11") && wire.rt.has[TFP_RT_O_CONTROLLER] && wire.rt.has[TFP_RT_O_MOTION]); /* round 36b: retail's Idle line is not written (src/wire_rt.c) */
  CHECK(wire.ops.has_pose_placement && wire.ops.pose_placement.x == .15 && wire.ops.pose_placement.z == -.12);
  for (int i = 0; i < 90; i++) {
    now_seconds += 1 / 60.0;
    tfp_wire_feel_begin(&wire);
    tfp_wire_frame(&wire, NULL);
  }
  CHECK(!wire.controller.enabled && !logged("the frame raised") && !logged("Feel:")); /* off: no Feel line */
  wire.toggle_requested = true; /* the toggle key with no game: retail's own refusal; nothing reaches the pose helper */
  now_seconds += 1 / 60.0;
  tfp_wire_feel_begin(&wire);
  tfp_wire_frame(&wire, NULL);
  CHECK(logged("State: enter requested (toggle key)") && logged("Refused: toggle key enter: Start refused: game.dll unavailable") && !pose_calls);
  CHECK(!wire.controller.enabled && !wire.controller.lease);

  /* ---- round 32: the laps of the Perf frame line (wire.h); from here on every frame runs with them ---- */
  TfpRtValue o1, o2;
  {
    const TfpRtHost before = wire.host;
    CHECK(!wire.laps.clock);
    for (int i = 0; i < TFP_LAPS; i++) CHECK(wire.laps.tick[i] == 0); /* no clock: nothing timed */
    tfp_wire_laps_start(&wire, fake_ticks);
    tfp_wire_laps_start(&wire, fake_ticks); /* a second start does not wrap the wrappers */
    CHECK(h->fov_update != before.fov_update && wire.laps.update[0] == before.fov_update && wire.laps.update[1] == before.blur_update);
    CHECK(wire.laps.update[2] == before.camera_update && wire.laps.update[3] == before.head_update && wire.laps.update[4] == before.movement_update);
    CHECK(wire.laps.update[5] == before.near_update && wire.laps.update[6] == before.dof_update);
    CHECK(h->camera_stop == before.camera_stop && h->fov_result == before.fov_result); /* only the seven updates */
    const int lines_before = line_count;
    now_seconds += 1 / 60.0;
    tfp_wire_feel_begin(&wire);
    tfp_wire_frame(&wire, NULL);
    CHECK(wire.laps.tick[TFP_LAP_UPDATE] > 0 && wire.laps.tick[TFP_LAP_EXTRA] > 0 && wire.laps.tick[TFP_LAP_HOLD] > 0 && wire.laps.tick[TFP_LAP_VIEW_LOG] > 0);
    CHECK(wire.laps.tick[TFP_LAP_POSE] > 0 && wire.laps.tick[TFP_LAP_MOTION] > 0 && wire.laps.tick[TFP_LAP_ENGINE] > 0 && wire.laps.tick[TFP_LAP_EFFECTS] > 0);
    CHECK(line_count == lines_before); /* idle: the laps say nothing */
    { /* round 35: on_update's parts add up to its lap, the runtime marked its parts, the snapshot calls are timed */
      int64_t parts = 0;
      for (int i = 0; i < TFP_UPDS; i++) { CHECK(wire.laps.part[i] >= 0); parts += wire.laps.part[i]; }
      CHECK(parts == wire.laps.tick[TFP_LAP_UPDATE] && !wire.laps.in_update);
      CHECK(wire.laps.part[TFP_UPD_ENTRY] > 0 && wire.laps.part[TFP_UPD_MENU] > 0 && wire.laps.part[TFP_UPD_DIAGNOSTICS] > 0 &&
            wire.laps.part[TFP_UPD_FRAME] > 0);
      CHECK(wire.rt.lap && wire.rt.lap_user == &wire && wire.ops.perf.clock == fake_ticks);
    }
    /* each wrapper answers what the target's own update answers, and times it */
    static const int laps[7] = {TFP_LAP_FOV, TFP_LAP_BLUR, TFP_LAP_CAMERA, TFP_LAP_HEAD, TFP_LAP_MOVEMENT, TFP_LAP_NEAR, TFP_LAP_DOF};
    bool (*const lapped[7])(TfpRtHost *, TfpRtValue *, TfpRtValue *) = {h->fov_update, h->blur_update, h->camera_update, h->head_update,
                                                                       h->movement_update, h->near_update, h->dof_update};
    int64_t parts_before[TFP_UPDS];
    memcpy(parts_before, wire.laps.part, sizeof parts_before);
    for (int i = 0; i < 7; i++) {
      TfpRtValue a1, a2, b1, b2;
      const int64_t spent = wire.laps.tick[laps[i]];
      const bool own = wire.laps.update[i](h, &a1, &a2), timed = lapped[i](h, &b1, &b2);
      CHECK(own == timed && a1.kind == b1.kind && a2.kind == b2.kind && wire.laps.tick[laps[i]] > spent);
    }
    CHECK(!memcmp(parts_before, wire.laps.part, sizeof parts_before)); /* round 35: outside on_update no part is charged */
    { /* round 35: inside on_update a target's call is the targets part; the part it was called from carries on after it */
      wire.laps.in_update = true, wire.laps.current = TFP_UPD_MANAGED, wire.laps.mark = fake_ticks();
      TfpRtValue a1, a2;
      const int64_t targets = wire.laps.part[TFP_UPD_TARGETS], managed = wire.laps.part[TFP_UPD_MANAGED];
      lapped[0](h, &a1, &a2);
      CHECK(wire.laps.current == TFP_UPD_MANAGED && wire.laps.part[TFP_UPD_TARGETS] > targets && wire.laps.part[TFP_UPD_MANAGED] > managed);
      wire.laps.in_update = false;
    }
    int64_t lap[TFP_LAPS];
    memcpy(lap, wire.laps.tick, sizeof lap);
    tfp_perf_laps_close(lap);
    CHECK(lap[TFP_LAP_EXTRA_OTHER] >= 0 && lap[TFP_LAP_UPDATE_OTHER] >= 0);
    memset(wire.laps.tick, 0, sizeof wire.laps.tick);
    memset(wire.laps.part, 0, sizeof wire.laps.part);
  }

  /* ---- presentation:action and :resume through the motion binder (transition.lua:85-104) ---- */
  CHECK(h->transition_action(h, tfp_wire_nil(), now_seconds, &o1, &o2) && o1.kind == TFP_RT_NIL);           /* text(action) fails */
  CHECK(h->transition_action(h, tfp_wire_text(""), now_seconds, &o1, &o2) && o1.kind == TFP_RT_NIL);
  CHECK(h->transition_resume(h, tfp_wire_text("W:zz"), tfp_wire_text("P:0000000000000001"), now_seconds, &o1, &o2) && o1.kind == TFP_RT_NIL);
  CHECK(h->transition_resume(h, tfp_wire_text("W:0000000000000001"), tfp_wire_text("P:0000000000000001"), now_seconds, &o1, &o2) &&
        o1.kind == TFP_RT_NIL); /* no packet has that identity */

  /* ---- the motion module with no player: result() is a table with no action ---- */
  TfpRtTable table;
  CHECK(h->motion_result(h, &table) && table.present && table.f[TFP_RT_MOTION_ACTION].kind == TFP_RT_NIL &&
        table.f[TFP_RT_MOTION_DX].kind == TFP_RT_NUMBER && table.f[TFP_RT_MOTION_DX].number == 0);
  TfpLocomotionSample sample;
  const char *why = NULL;
  CHECK(!tfp_wire_motion_sample(&wire, NULL, &sample, &why) && why && *why); /* no lease: the sampler says why */

  /* ---- the settings store's aim_markers table as the effects binder reads it ---- */
  static const char *const keys[] = {"aaaa000011112222", "bbbb000011112222"};
  TfpAimMarkersSaved saved;
  memset(&saved, 0, sizeof saved);
  TfpRtValue markers = tfp_wire_settings_markers(&wire, keys, 2);
  CHECK(markers.kind == TFP_RT_REF && tfp_wire_feel_markers(&wire, markers, &saved) && saved.count == 2 && !strcmp(saved.keys[0], keys[0]) &&
        !strcmp(saved.keys[1], keys[1]));
  CHECK(!tfp_wire_feel_markers(&wire, tfp_wire_number(1), &saved) && !tfp_wire_feel_markers(&wire, tfp_wire_ref(tfp_rt_default_placement), &saved));
  CHECK(tfp_wire_call(&wire, TFP_RT_E_markers_settings, NULL, r) == TFP_RT_OK && tfp_wire_feel_markers(&wire, r[0], &saved) && saved.count == 0);

  /* ---- the placement editor with no game: retail's own steps and refusals, through the runtime's controller and store ---- */
  {
    const char *why;
    line_count = 0;
    CHECK(!tfp_wire_editor_active(&wire) && !tfp_wire_feel_held(&wire));
    CHECK((why = tfp_wire_editor_toggle(&wire)) && strstr(why, "DBF-MCM captured placement input is unavailable")); /* no overlay platform yet */
    ed.available = ed.focused = true; ed.menu_open = true;
    CHECK(!tfp_wire_editor_toggle(&wire) && tfp_wire_editor_active(&wire) && logged("Placement editor: Opening placement editor"));
    {                                                                                                     /* round 16: motion is handed the editor */
      const TfpMotionRuntime *motion = tfp_wire_motion_runtime(&wire);
      bool open = false;
      TfpActionPlacement preview;
      CHECK(motion && motion->host->editor_is_active && motion->host->editor_preview_rotation);       /* feel.1-feel.50: both NULL */
      CHECK(motion->host->editor_preview_ads);                                                         /* round 20: the ADS draft, live in full aim */
      CHECK(motion->host->editor_is_active(motion->host->user, &open, NULL) && open);                  /* queued counts as active, as retail */
      CHECK(motion->host->editor_preview_rotation(motion->host->user, &preview) == TFP_MOTION_GOT_NIL); /* no draft before it is active */
      bool authored = true;                                                                            /* round 20, the binder's own path: */
      const char *refused = NULL;                                                                      /* queued, no draft: nothing sent */
      CHECK(motion->host->editor_preview_ads(motion->host->user, NULL, &authored, &refused) && !authored && !refused);
    }
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "the placement editor is open"));            /* a live replace waits for it */
    CHECK(wire.rt.store_mode == 1);                                                                     /* store.select_mode('weapon') reached the runtime */
    CHECK((why = tfp_wire_editor_toggle(&wire)) == NULL && !tfp_wire_editor_active(&wire));              /* the key again: cancelled */
    CHECK(logged("Placement editor: Placement editing cancelled; first person stays on"));
    CHECK(!tfp_wire_editor_toggle(&wire));
    now_seconds += 1 / 60.0; tfp_wire_feel_begin(&wire); tfp_wire_frame(&wire, NULL);                    /* queued: the settings menu is closed first */
    CHECK(ed.closes == 1 && tfp_wire_editor_active(&wire) && !ed.acquired);
    now_seconds += 1 / 60.0; tfp_wire_feel_begin(&wire); tfp_wire_frame(&wire, NULL);                    /* handoff: first person cannot start without a game */
    CHECK(logged("Placement editor: First-person entry refused: Start refused: game.dll unavailable"));
    CHECK(!tfp_wire_editor_active(&wire) && !ed.acquired && !ed.draws && !tfp_wire_editor_holds_draft(&wire) && !tfp_wire_feel_held(&wire));
    CHECK(wire.ops.pose_placement.x == .15 && wire.ops.pose_placement.z == -.12);                        /* the placement it prepared was put back */
    ed.busy = true;                                                                                      /* another frontend holds the input */
    CHECK(!tfp_wire_editor_toggle(&wire));
    for (int i = 0; i < 2; i++) { now_seconds += 1 / 60.0; tfp_wire_feel_begin(&wire); tfp_wire_frame(&wire, NULL); }
    CHECK(logged("Placement editor: Close other menus before positioning the weapon") && !tfp_wire_editor_active(&wire));
    ed.busy = false;
    CHECK(!strcmp(tfp_wire_editor_status(&wire), "Close other menus before positioning the weapon"));
    {
      const TfpMotionRuntime *motion = tfp_wire_motion_runtime(&wire);
      bool open = true;
      CHECK(motion->host->editor_is_active(motion->host->user, &open, NULL) && !open);                 /* closed: motion's play path */
    }
    if (getenv("TFP_SHOW_LOG")) for (int i = 0; i < line_count; i++) printf("  log: %s\n", lines[i]);
  }
  /* An idle motion phase retains the previous sampled action during disable or a lost lease. */
  {
    TfpMotionRuntime *motion = (TfpMotionRuntime *)tfp_wire_motion_runtime(&wire);
    CHECK(motion != NULL);
    TfpMotionRuntimeState previous = motion->state;
    line_count = 0;
    motion->state.action = TFP_ACT_IDLE;
    motion->state.phase = TFP_MOTION_PHASE_IDLE;
    for (unsigned frame = 0; frame < 120; ++frame) tfp_wire_motion_frame(&wire);
    CHECK(line_count == 0);
    wire.controller.enabled = true;
    motion->state.phase = TFP_MOTION_PHASE_ACTIVE;
    const TfpAct actions[] = {TFP_ACT_IDLE, TFP_ACT_SPRINT, TFP_ACT_IDLE};
    for (int i = 0; i < 3; ++i) {
      motion->state.action = actions[i];
      for (unsigned frame = 0; frame < 120; ++frame) tfp_wire_motion_frame(&wire);
      CHECK(line_count == i + 1 && strstr(lines[i], tfp_action_name(actions[i])));
    }
    motion->state.phase = TFP_MOTION_PHASE_IDLE;
    tfp_wire_motion_frame(&wire);
    motion->state.phase = TFP_MOTION_PHASE_ACTIVE;
    tfp_wire_motion_frame(&wire);
    CHECK(line_count == 3);
    wire.controller.enabled = false;
    tfp_wire_motion_frame(&wire);
    wire.controller.enabled = true;
    tfp_wire_motion_frame(&wire);
    CHECK(line_count == 4 && strstr(lines[3], "Motion: action=idle"));
    wire.controller.enabled = false;
    motion->state = previous;
  }
  /* ---- the Feel line: once a second while the controller is enabled ---- */
  if (getenv("TFP_SHOW_LOG")) for (int i = 0; i < line_count; i++) printf("  log: %s\n", lines[i]);
  line_count = 0;
  wire.controller.enabled = true; /* the line's gate only; nothing else is called with it here */
  wire.rt.clock_previous = tfp_wire_number(500);
  wire.frame_extra(&wire);
  wire.rt.clock_previous = tfp_wire_number(500.5);
  wire.frame_extra(&wire);
  CHECK(!logged("Feel:"));
  wire.rt.clock_previous = tfp_wire_number(501.01);
  wire.frame_extra(&wire);
  CHECK(logged("Feel: t=501.0 pose=") && logged(" motion=") && logged(" head=") && logged(" dof="));
  if (getenv("TFP_SHOW_LOG")) for (int i = 0; i < line_count; i++) printf("  log: %s\n", lines[i]);
  /* ---- round 66: the feel model's numbers at the Feel line's end, and one Motion: landing line per landing ---- */
  {
    TfpMotionRuntime *motion = (TfpMotionRuntime *)tfp_wire_motion_runtime(&wire);
    CHECK(motion != NULL);
    TfpMotionRuntimeState previous = motion->state;
    motion->state.phase = TFP_MOTION_PHASE_ACTIVE;
    motion->state.action = TFP_ACT_IDLE;
    tfp_wire_motion_frame(&wire);                               /* a Motion: action line, not counted below */
    line_count = 0;
    motion->state.has_feel = true;
    const double cants[4] = {.02, -.0436332, .03, 0};           /* rad: the largest magnitude is -2.50 deg */
    const double idles[4] = {.0004, .00085, .0002, 0};
    const double dips[4] = {0, -.006, -.017, -.004};
    double t = 501.5;
    for (int i = 0; i < 4; i++) {
      motion->state.feel_cant = cants[i]; motion->state.feel_idle = idles[i]; motion->state.feel_dip = dips[i];
      if (i == 1) { motion->state.landings++; motion->state.landing_speed = 6.25; motion->state.landing_depth = .034; }
      wire.rt.clock_previous = tfp_wire_number(t += .1);
      wire.frame_extra(&wire);
      wire.frame_extra(&wire);                                  /* a second tick of the same landing: no second line */
    }
    int events = 0, feels = 0;
    for (int i = 0; i < line_count; i++) {
      if (strstr(lines[i], "Motion: landing")) events++;
      if (strstr(lines[i], "Feel:")) feels++;
    }
    CHECK(events == 1 && logged("Motion: landing fall=6.25 depth=3.40"));
    CHECK(feels == 0);
    wire.rt.clock_previous = tfp_wire_number(502.05);           /* the second ends */
    wire.frame_extra(&wire);
    const char *feel_line = NULL;
    for (int i = 0; i < line_count; i++) if (strstr(lines[i], "Feel:")) feel_line = lines[i];
    CHECK(feel_line && strstr(feel_line, " motion=") && strstr(feel_line, " dof="));
    const char *tail = " cant=-2.50 sway=0.85 dip=1.70 landings=1";
    CHECK(strlen(feel_line) > strlen(tail) && !strcmp(feel_line + strlen(feel_line) - strlen(tail), tail));
    /* the next second: the peaks start again, no landing */
    line_count = 0;
    motion->state.feel_cant = .0087266; motion->state.feel_idle = 0; motion->state.feel_dip = 0;
    wire.rt.clock_previous = tfp_wire_number(502.6); wire.frame_extra(&wire);
    wire.rt.clock_previous = tfp_wire_number(503.1); wire.frame_extra(&wire);
    CHECK(line_count == 1 && strstr(lines[0], "Feel:") && strstr(lines[0], " cant=+0.50 sway=0.00 dip=0.00 landings=0") &&
          !logged("Motion: landing"));
    /* a counter that went back (a new runtime) is no landing */
    motion->state.landings = 0;
    wire.rt.clock_previous = tfp_wire_number(503.2); wire.frame_extra(&wire);
    CHECK(!logged("Motion: landing"));
    motion->state = previous;
  }
  wire.controller.enabled = false;
  CHECK(text_is(tfp_wire_text("x"), "x"));

  /* ---- live replace (docs/guides/LIVE-REPLACE.md): idle and clean, or the first thing still held ---- */
  {
    TfpWireFeelFacts none, f;
    const char *why;
    TfpFx *fx = tfp_wire_effects_of(&wire);
    CHECK(!tfp_wire_feel_held(&wire));                        /* enabled, never entered: nothing is held */
    tfp_wire_feel_facts(&wire, &none);
    CHECK(!none.view_on && none.phase == TFP_PHASE_IDLE && !none.lease && !none.recovering && !none.pose_lease && !none.look_pending);
    CHECK(!none.head && !none.sleeves && !none.grip && !none.dof && !none.vignette && !none.markers && !none.movement && !none.aim_option);
    /* the gathering reads the modules' own state */
    wire.controller.enabled = true;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "the view is on") && strstr(why, "the toggle key") && !strstr(why, "F11"));
    wire.controller.enabled = false;
    wire.controller.phase = TFP_PHASE_WAITING;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "has not finished switching off"));
    wire.controller.phase = TFP_PHASE_CLEANUP_PENDING;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "cleanup is still pending"));
    wire.controller.phase = TFP_PHASE_IDLE;
    fx->movement.has_owned = true;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "movement"));
    fx->movement.has_owned = false;
    fx->markers.has_lease = true;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "aim markers"));
    fx->markers.has_lease = false;
    fx->aim.has_lease = true;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "native aim option"));
    fx->aim.has_lease = false;
    fx->dof.dof.has_record = true;
    CHECK((why = tfp_wire_feel_held(&wire)) && strstr(why, "depth of field"));
    fx->dof.dof.has_record = false;
    CHECK(!tfp_wire_feel_held(&wire));
    /* each fact has its own answer, and the view comes first */
#define HELD(field, text) f = none; f.field = true; CHECK((why = tfp_wire_feel_held_of(&f)) && strstr(why, text));
    HELD(view_on, "the view is on") HELD(lease, "native-view lease") HELD(recovering, "being recovered") HELD(pose_lease, "pose helper")
    HELD(look_pending, "look-gain") HELD(head, "head visibility") HELD(sleeves, "arm pieces") HELD(grip, "grip hand")
    HELD(dof, "depth of field") HELD(vignette, "vignette") HELD(markers, "aim markers") HELD(movement, "movement")
    HELD(aim_option, "native aim option")
    HELD(editor, "the placement editor is open");
    HELD(unsaved, "settings that could not be saved");
    f = none; f.editor = f.unsaved = true; CHECK(strstr(tfp_wire_feel_held_of(&f), "placement editor")); /* the editor first: closing it may save */
#undef HELD
    f = none; f.phase = TFP_PHASE_RUNNING; CHECK((why = tfp_wire_feel_held_of(&f)) && strstr(why, "has not finished switching off"));
    f = none; f.phase = TFP_PHASE_DISABLED; CHECK(!tfp_wire_feel_held_of(&f));
    f = none; f.head = f.view_on = true; CHECK(strstr(tfp_wire_feel_held_of(&f), "the view is on"));
  }

  /* ---- disable: every module shuts down clean ---- */
  line_count = 0;
  CHECK(tfp_wire_call(&wire, TFP_RT_E_on_disable, NULL, r) == TFP_RT_OK && !logged("Refused"));
  CHECK(!tfp_wire_feel_held(&wire));                          /* and nothing is held afterwards */

  /* ---- round 35: the snapshot memo's switch (tfp_wire_set_memo): on this backend and every one made after it, until a check
   * turns it off for the session; off, the backend is as round 32 left it ---- */
  CHECK(!wire.memo_on && !wire.ops.perf.memo_on && tfp_wire_memo_state(&wire) == TFP_PERF_MEMO_SHADOW);
  {
    const TfpOpsPerf before = wire.ops.perf;
    tfp_wire_set_memo(&wire, false); /* memo_off.txt: the backend is not touched */
    CHECK(!memcmp(&before, &wire.ops.perf, sizeof before));
  }
  tfp_wire_set_memo(&wire, true);
  CHECK(wire.ops.perf.memo_on && wire.ops.perf.memo_live && tfp_wire_memo_state(&wire) == TFP_PERF_MEMO_LIVE);
  CHECK(h->backend_new(h) && wire.ops.perf.memo_on && wire.ops.perf.memo_live && wire.ops.perf.clock == fake_ticks); /* a new backend */
  wire.ops.perf.off.has = true, wire.ops.perf.off.field = "controller_bytes", wire.ops.perf.off.epoch = 7, wire.ops.perf.memo_live = false;
  CHECK(tfp_wire_memo_state(&wire) == TFP_PERF_MEMO_TURNED_OFF);
  CHECK(h->backend_new(h) && wire.ops.perf.memo_on && !wire.ops.perf.memo_live && !wire.ops.perf.off.has && wire.memo_off &&
        !strcmp(wire.memo_off_cause.field, "controller_bytes") && wire.memo_off_cause.epoch == 7);
  CHECK(tfp_wire_memo_state(&wire) == TFP_PERF_MEMO_TURNED_OFF); /* the session's check holds on the new backend */
  tfp_wire_set_memo(&wire, true);
  CHECK(!wire.ops.perf.memo_live);
  tfp_wire_set_memo(&wire, false);
  CHECK(!wire.ops.perf.memo_on && !wire.ops.perf.memo_live && tfp_wire_memo_state(&wire) == TFP_PERF_MEMO_SHADOW);
  /* ---- round 40: the start's switch files (src/mod_view.c): the memo on by default, memo_off.txt switches it off,
   * memo_on.txt changes nothing; a check that turned it off still holds for the session ---- */
  {
    static TfpWire fresh;
    tfp_wire_init(&fresh, &memory, &platform, &helpers);
    CHECK(!fresh.memo_on && tfp_wire_memo_state(&fresh) == TFP_PERF_MEMO_SHADOW); /* before the start reads the files */
    CHECK(tfp_wire_memo_start(&fresh, false) && fresh.memo_on && fresh.ops.perf.memo_on && fresh.ops.perf.memo_live &&
          tfp_wire_memo_state(&fresh) == TFP_PERF_MEMO_LIVE); /* no file: on */
    CHECK(fresh.host.backend_new(&fresh.host) && fresh.ops.perf.memo_live); /* and on every new backend */
    fresh.ops.perf.off.has = true, fresh.ops.perf.off.moved = true, fresh.ops.perf.off.field = "state", fresh.ops.perf.memo_live = false;
    CHECK(tfp_wire_memo_state(&fresh) == TFP_PERF_MEMO_TURNED_OFF); /* a check failed (backend_ops_test: a mismatch, a move) */
    CHECK(fresh.host.backend_new(&fresh.host) && fresh.ops.perf.memo_on && !fresh.ops.perf.memo_live && fresh.memo_off &&
          fresh.memo_off_cause.moved && tfp_wire_memo_state(&fresh) == TFP_PERF_MEMO_TURNED_OFF); /* off for the session */
    tfp_wire_init(&fresh, &memory, &platform, &helpers);
    const TfpOpsPerf before = fresh.ops.perf;
    CHECK(!tfp_wire_memo_start(&fresh, true) && !fresh.memo_on && tfp_wire_memo_state(&fresh) == TFP_PERF_MEMO_SHADOW &&
          !memcmp(&before, &fresh.ops.perf, sizeof before)); /* memo_off.txt: the backend untouched, round 32's shadow */
    CHECK(fresh.host.backend_new(&fresh.host) && !fresh.ops.perf.memo_on);
  }
  CHECK(wire.memo_off && tfp_wire_memo_start(&wire, false) && !wire.ops.perf.memo_live &&
        tfp_wire_memo_state(&wire) == TFP_PERF_MEMO_TURNED_OFF); /* the session's failed check is not undone */
  /* ---- round 53: the placement editor's list of saved placements (src/editor_weapons.h), from the settings store and the
   * catalogue: every key that holds an action, the older per-weapon rows, the held weapon; in its category, by name ---- */
  {
    static TfpEwWeapon list[TFP_EW_MAX];
    TfpSettings *store = tfp_wire_settings(&wire);
    const char *why = NULL;
    CHECK(store != NULL);
    CHECK(tfp_wire_editor_weapon_list(&wire, NULL, list, TFP_EW_MAX) == 0);                              /* nothing saved, nothing held */
    CHECK(tfp_wire_editor_weapon_list(&wire, "64ce3d03c0118296", list, TFP_EW_MAX) == 1 && list[0].held && !list[0].saved &&
          !strcmp(list[0].name, "AR-23 Liberator") && list[0].group == TFP_EW_PRIMARY);                    /* the held weapon alone */
    TfpActionProfile rows[8];
    memset(rows, 0, sizeof rows);
    static const char *const ids[8] = {"5689b3ab3b7dc211" /* MG-43 Machine Gun */, "0294f1b2a3523d8d" /* P-4 Senator */, "28131d96503b1846" /* SG-225 Breaker */,
                                       "__all", "ffff000011112222" /* not in the catalogue */, "a2446edbc2e5e405" /* P-2 Peacemaker: a row without an action */,
                                       /* editor-hardening shot 01: in the gear table, not the placement catalogue */
                                       "fe53b97b32446e00" /* GL-15 Evictor */, "f4585f2a735109b8" /* the kit's "Item 1639485025": the AR-23L Liberator Legacy (editor-polish) */};
    for (int i = 0; i < 8; i++) {
      rows[i].id = ids[i];
      if (i == 5) continue;
      rows[i].has = 1u << TFP_ACT_IDLE;
      rows[i].action[TFP_ACT_IDLE] = (TfpActionPlacement){.1, .2, .3, 0, 0, 0, TFP_PLACE_XYZ};
    }
    const TfpActionLegacy legacy[2] = {{"64ce3d03c0118296" /* AR-23 Liberator */, {.1, .2, .3, 0, 0, 0, TFP_PLACE_XYZ}},
                                       {"28131d96503b1846" /* also in action_placements: once */, {.1, .2, .3, 0, 0, 0, TFP_PLACE_XYZ}}};
    CHECK(tfp_settings_set(store, TFP_SET_action_placements, tfp_settings_new_profiles(store, rows, 8), &why));
    CHECK(tfp_settings_set(store, TFP_SET_weapon_placements, tfp_settings_new_placements(store, legacy, 2), &why));
    int n = tfp_wire_editor_weapon_list(&wire, "0294f1b2a3523d8d", list, TFP_EW_MAX);
    static const struct { const char *name; TfpEwGroup group; } want[8] = {
      {"P-4 Senator", TFP_EW_SECONDARY}, {"AR-23 Liberator", TFP_EW_PRIMARY}, {"AR-23L Liberator Legacy", TFP_EW_PRIMARY}, {"GL-15 Evictor", TFP_EW_PRIMARY},
      {"SG-225 Breaker", TFP_EW_PRIMARY}, {"MG-43 Machine Gun", TFP_EW_SUPPORT},
      {"All weapons (shared)", TFP_EW_OTHER}, {"Unknown weapon (ffff000011112222)", TFP_EW_OTHER}};
    CHECK(n == 8);
    for (int i = 0; i < 8; i++) CHECK(!strcmp(list[i].name, want[i].name) && list[i].group == want[i].group && list[i].saved && list[i].held == (i == 0));
    n = tfp_wire_editor_weapon_list(&wire, "a2446edbc2e5e405", list, TFP_EW_MAX);                          /* held, its row holds no action: listed as not saved */
    CHECK(n == 9 && list[0].held && !list[0].saved && !strcmp(list[0].name, "P-2 Peacemaker") && !strcmp(list[1].name, "AR-23 Liberator") &&
          !strcmp(list[5].name, "P-4 Senator") && list[5].group == TFP_EW_SECONDARY && !list[5].held);
    CHECK(tfp_wire_editor_weapon_list(&wire, NULL, list, 3) == 3);                                         /* a short list is filled, not overrun */
    /* editor-polish: the editor's title asks the weapon's name: the list's name, nothing for a key without one */
    {
      static const struct { const char *key, *name; } titles[4] = {{"0294f1b2a3523d8d", "P-4 Senator"}, {"F4585F2A735109B8", "AR-23L Liberator Legacy"},
                                                                    {"fe53b97b32446e00", "GL-15 Evictor"}, {"ffff000011112222", NULL}};
      for (int i = 0; i < 4; i++) {
        TfpEdArgs a; TfpEdReply r;
        memset(&a, 0, sizeof a);
        a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "%s", titles[i].key);
        CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_NAME, &a, &r));
        CHECK(titles[i].name ? r.a.kind == TFP_ED_TEXT && !strcmp(r.a.s, titles[i].name) : r.a.kind == TFP_ED_NIL);
      }
      TfpEdArgs none; TfpEdReply r;
      memset(&none, 0, sizeof none);
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_NAME, &none, &r) && r.a.kind == TFP_ED_NIL);           /* no key */
    }
    static TfpWire unbound;
    CHECK(tfp_wire_editor_weapon_list(&unbound, "64ce3d03c0118296", list, TFP_EW_MAX) == 0);              /* no settings bound */
  }
  /* ---- 0.7.2: the editor's export, import, backups and their undo through the binder and the real settings store ---- */
  {
    TfpSettings *store = tfp_wire_settings(&wire);
    TfpEdArgs a;
    TfpEdReply r;
    const TfpSettingsValue *before_p = store->field[TFP_SET_action_placements], *before_l = store->field[TFP_SET_weapon_placements];
    const uint64_t writes = store->writes;
    const double revision = wire.has_revision ? wire.revision : 0;
    memset(&a, 0, sizeof a);
    /* export every weapon: one file in placements, with the catalogue's names */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_EXPORT, &a, &r) && r.a.kind == TFP_ED_TRUE && strstr(r.b.s, "Exported 8 weapons to placements\\export-"));
    CHECK(files.count == 1 && strstr(files.text[0], "\"name\": \"MG-43 Machine Gun\"") && strstr(files.text[0], "\"category\": \"Support\"") &&
          !strstr(files.text[0], "\"global\""));
    /* the gear table names what the placement catalogue leaves out, as the editor's list does (tfp_ew_gear_name) */
    CHECK(strstr(files.text[0], "\"name\": \"GL-15 Evictor\"") && strstr(files.text[0], "\"name\": \"AR-23L Liberator Legacy\"") &&
          !strstr(files.text[0], "\"name\": \"f4585f2a735109b8\""));
    CHECK(store->writes == writes);                                                                       /* an export writes no setting */
    /* the weapon in hands only (Shift): its name in the file's name */
    a.flag = true; a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "28131d96503b1846");
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_EXPORT, &a, &r) && r.a.kind == TFP_ED_TRUE && strstr(r.b.s, "Exported 1 weapon to placements\\export-sg-225-breaker-"));
    snprintf(a.key.s, sizeof a.key.s, "1111222233334444");                                                /* nothing saved for it */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_EXPORT, &a, &r) && r.a.kind == TFP_ED_FALSE && strstr(r.b.s, "no saved placement") && files.count == 2);
    /* a snapshot: a backup in placements\backups with the global, and a token */
    memset(&a, 0, sizeof a); a.text = "reset-all";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_NUMBER && strstr(r.b.s, "placements\\backups\\before-reset-all-"));
    CHECK(files.count == 3 && strstr(files.text[2], "\"global\""));
    const double token = r.a.n;
    /* a reset of everything (the runtime is off here, so as its store_reset_all writes: empty tables), then the undo */
    const char *emptied = NULL;
    CHECK(tfp_settings_set(store, TFP_SET_action_placements, tfp_settings_new_empty(store, TFP_SETTINGS_PROFILES), &emptied));
    CHECK(tfp_settings_set(store, TFP_SET_weapon_placements, tfp_settings_new_empty(store, TFP_SETTINGS_PLACEMENTS), &emptied));
    CHECK(store->field[TFP_SET_action_placements] != before_p && store->field[TFP_SET_action_placements]->count == 0);
    memset(&a, 0, sizeof a); a.number = token;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_RESTORE, &a, &r) && r.a.kind == TFP_ED_TRUE);
    CHECK(store->field[TFP_SET_action_placements] == before_p && store->field[TFP_SET_weapon_placements] == before_l);
    CHECK(wire.has_revision && wire.revision > revision);                                                /* the placements are resolved again */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_RESTORE, &a, &r) && r.a.kind == TFP_ED_FALSE);            /* used up */
    /* import: the newest file of placements (not a backup): the one-weapon export, previewed, then applied */
    TfpActionProfile changed[1];
    memset(changed, 0, sizeof changed);
    changed[0].id = "28131d96503b1846"; changed[0].has = 1u << TFP_ACT_IDLE;
    changed[0].action[TFP_ACT_IDLE] = (TfpActionPlacement){.05, .05, .05, 0, 0, 0, TFP_PLACE_XYZ};
    const char *why = NULL;
    CHECK(tfp_settings_set(store, TFP_SET_action_placements, tfp_settings_new_profiles(store, changed, 1), &why));
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_IMPORT_APPLY, NULL, &r) && r.a.kind == TFP_ED_FALSE);       /* nothing previewed */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_IMPORT_PREVIEW, NULL, &r) && r.a.kind == TFP_ED_TRUE && strstr(r.b.s, "export-sg-225-breaker-") &&
          strstr(r.b.s, "1 weapon, 2 placements, 0 hand offsets (SG-225 Breaker)"));
    CHECK(store->field[TFP_SET_action_placements]->profiles[0].action[TFP_ACT_IDLE].x == .05);           /* a preview changes nothing */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_IMPORT_APPLY, NULL, &r) && r.a.kind == TFP_ED_TRUE && strstr(r.b.s, "Imported 1 weapon from"));
    CHECK(store->field[TFP_SET_action_placements]->count == 1 && store->field[TFP_SET_action_placements]->profiles[0].action[TFP_ACT_IDLE].x == .1);
    /* a refused backup file: no token */
    files.refuse = true; memset(&a, 0, sizeof a); a.text = "import";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_FALSE && strstr(r.b.s, "takes no file"));
    files.refuse = false;
    /* a file that is not an export is refused at the preview */
    const char not_export[] = "{\"format\": 1, \"first_person\": {}}";
    files.text[files.count] = malloc(sizeof not_export); memcpy(files.text[files.count], not_export, sizeof not_export);
    files.length[files.count] = sizeof not_export - 1;
    snprintf(files.name[files.count++], sizeof files.name[0], "placements\\settings-copy.json");
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_IMPORT_PREVIEW, NULL, &r) && r.a.kind == TFP_ED_FALSE && strstr(r.b.s, "not a placement export"));
    for (int i = 0; i < files.count; i++) free(files.text[i]);
  }
  /* ---- the support hand (src/support_hand.h) through the binder and the real store: get, preview, save, Reset all and its undo ---- */
  {
    TfpSettings *store = tfp_wire_settings(&wire);
    TfpEdArgs a;
    TfpEdReply r;
    double v[6];
    const char *source = NULL;
    files.count = 0;
    memset(&a, 0, sizeof a);
    a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "64ce3d03c0118296"); a.text = "idle";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_GET, &a, &r) && r.a.kind == TFP_ED_TABLE && r.place.has[5] && r.place.v[0] == 0);
    a.text = "cartwheel";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_GET, &a, &r) && r.a.kind == TFP_ED_FALSE);
    /* a preview counts only while the editor is open (it is not here): what is saved is drawn */
    memset(&a, 0, sizeof a); a.flag = true;
    for (int i = 0; i < 6; i++) a.place.has[i] = true;
    a.place.v[0] = .03;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_PREVIEW, &a, &r) && r.a.kind == TFP_ED_TRUE);
    CHECK(tfp_wire_support_hand(&wire, TFP_ACT_IDLE, v, &source) && v[0] == 0 && strcmp(source, "editor"));
    memset(&a, 0, sizeof a);
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_PREVIEW, &a, &r));
    /* save for this weapon, idle: the store holds it, support_hand.json counts a change, settings.json none */
    const uint64_t writes = store->writes, hand_writes = store->hand_writes;
    memset(&a, 0, sizeof a);
    for (int i = 0; i < 6; i++) a.place.has[i] = true;
    a.place.v[1] = .02; a.place.v[3] = 6;
    a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "64ce3d03c0118296"); a.text = "idle";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_SAVE, &a, &r) && r.a.kind == TFP_ED_TRUE);
    CHECK(store->hand_writes == hand_writes + 1 && store->writes == writes);
    tfp_settings_hand(store, "64ce3d03c0118296", TFP_ACT_AIM, v, &source);
    CHECK(v[1] == .02 && v[3] == 6 && !strcmp(source, "own idle"));
    a.place.v[0] = .5;   /* beyond the limits: refused, nothing changed */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_SAVE, &a, &r) && r.a.kind == TFP_ED_FALSE && store->hand_writes == hand_writes + 1);
    /* an export carries it; a snapshot keeps it, a Reset all's emptying is undone with it */
    memset(&a, 0, sizeof a);
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_EXPORT, &a, &r) && r.a.kind == TFP_ED_TRUE && strstr(files.text[files.count - 1], "\"support_hand\""));
    const TfpSettingsValue *kept = store->hand;
    a.text = "reset-all";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_NUMBER);
    const double token = r.a.n;
    CHECK(tfp_settings_put_hand(store, NULL, NULL) && !store->hand);
    memset(&a, 0, sizeof a); a.number = token;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_RESTORE, &a, &r) && r.a.kind == TFP_ED_TRUE && store->hand == kept);
    /* Save all for the hand (flag): every weapon reads it, its own offset for that action included (the weapon's own row
     * loses the action, as the weapon's Save all does); the save-all snapshot's undo puts the weapon's own back */
    memset(&a, 0, sizeof a);
    for (int i = 0; i < 6; i++) a.place.has[i] = true;
    a.place.v[2] = .05;
    a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "64ce3d03c0118296"); a.text = "idle";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_SAVE, &a, &r) && r.a.kind == TFP_ED_TRUE);
    tfp_settings_hand(store, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == .05 && !strcmp(source, "own"));
    const TfpEdArgs own_save = a;
    memset(&a, 0, sizeof a); a.text = "save-all";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_NUMBER);
    const double before_all = r.a.n;
    a = own_save; a.flag = true; a.place.v[2] = -.03;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_SAVE, &a, &r) && r.a.kind == TFP_ED_TRUE);
    tfp_settings_hand(store, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == -.03 && !strcmp(source, "all"));
    memset(&a, 0, sizeof a); a.number = before_all;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_RESTORE, &a, &r) && r.a.kind == TFP_ED_TRUE);
    tfp_settings_hand(store, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == .05 && !strcmp(source, "own"));
    /* The refused merge (2026-12-07): with the editor closed in between (no undo token), Import of the Save all backup
     * kept the shared offset. Restore backup replaces the tables from the newest backup: exactly the state before. */
    {
      memset(&a, 0, sizeof a); a.text = "save-all";
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_NUMBER);
      const int backup = files.count - 1;
      CHECK(strstr(files.text[backup], "\"complete\": {"));
      a = own_save; a.flag = true; a.place.v[2] = -.03;
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_SAVE, &a, &r) && r.a.kind == TFP_ED_TRUE);
      tfp_settings_hand(store, "28131d96503b1846", TFP_ACT_IDLE, v, &source);
      CHECK(v[2] == -.03 && !strcmp(source, "all"));
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_BACKUP_APPLY, NULL, &r) && r.a.kind == TFP_ED_FALSE);     /* nothing previewed */
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_BACKUP_PREVIEW, NULL, &r) && r.a.kind == TFP_ED_TRUE);
      CHECK(strstr(r.b.s, "before-save-all-") && !strstr(r.b.s, "placements\\") && strstr(r.b.s, " weapons, ") && strstr(r.b.s, ", 1 hand offset"));
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_IMPORT_APPLY, NULL, &r) && r.a.kind == TFP_ED_FALSE);     /* a backup's preview is not an import's */
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_BACKUP_PREVIEW, NULL, &r) && r.a.kind == TFP_ED_TRUE);
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_BACKUP_APPLY, NULL, &r) && r.a.kind == TFP_ED_TRUE && strstr(r.b.s, "Restored"));
      tfp_settings_hand(store, "28131d96503b1846", TFP_ACT_IDLE, v, &source);
      CHECK(v[2] == 0 && !strcmp(source, "none"));
      tfp_settings_hand(store, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
      CHECK(v[2] == .05 && !strcmp(source, "own"));
      /* every table as it was: a backup taken now holds what the one before Save all held, byte for byte */
      memset(&a, 0, sizeof a); a.text = "check";
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_NUMBER);
      CHECK(files.length[files.count - 1] == files.length[backup] && !memcmp(files.text[files.count - 1], files.text[backup], files.length[backup]));
      /* an import's preview is not a backup's either; and the import preview counts the hand offsets */
      memset(&a, 0, sizeof a);
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_EXPORT, &a, &r) && r.a.kind == TFP_ED_TRUE);
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_IMPORT_PREVIEW, NULL, &r) && r.a.kind == TFP_ED_TRUE && strstr(r.b.s, ", 1 hand offset ("));
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_BACKUP_APPLY, NULL, &r) && r.a.kind == TFP_ED_FALSE);
      /* a backup without the record (an earlier build's) is refused: Import merges it */
      static const char older[] = "{\"format\": \"true-first-person-placements\", \"version\": 1, \"weapons\": []}";
      files.text[files.count] = malloc(sizeof older); memcpy(files.text[files.count], older, sizeof older);
      files.length[files.count] = sizeof older - 1;
      snprintf(files.name[files.count++], sizeof files.name[0], "placements\\backups\\before-import-old.json");
      CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_BACKUP_PREVIEW, NULL, &r) && r.a.kind == TFP_ED_FALSE && strstr(r.b.s, "Import merges"));
    }
    /* "Align left hand to grip" off: the editor is told the offset does nothing (it says so in the hand's mode) */
    TfpEdLook look;
    CHECK(tfp_wire_editor_look(&wire, &look) && look.support_hand && !look.support_hand_inert);
    CHECK(tfp_settings_set_menu(store, TFP_MENU_fird_person_arms, true, false, 0));
    CHECK(tfp_wire_editor_look(&wire, &look) && look.support_hand && look.support_hand_inert);
    CHECK(tfp_settings_set_menu(store, TFP_MENU_fird_person_arms, true, true, 0));
    CHECK(tfp_wire_editor_look(&wire, &look) && !look.support_hand_inert);
    /* no half saves: the hand's save taken back when the weapon's save after it fails (the editor asks for it) */
    const TfpSettingsValue *before_save = store->hand;
    a = own_save; a.place.v[2] = .07;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_SAVE, &a, &r) && r.a.kind == TFP_ED_TRUE && store->hand != before_save);
    memset(&a, 0, sizeof a);
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_ROLLBACK, &a, &r) && r.a.kind == TFP_ED_TRUE && store->hand == before_save);
    tfp_settings_hand(store, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == .05);
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_HAND_ROLLBACK, &a, &r) && r.a.kind == TFP_ED_FALSE && store->hand == before_save); /* once */
    for (int i = 0; i < files.count; i++) free(files.text[i]);
    files.count = 0;
  }
  /* ---- editor-weapon-delete: Delete this weapon's saved placement through the binder and the real store: asked whether
   * anything is saved, backed up, deleted (every action, the older row, the hand's offsets), the others untouched, the
   * list without it, undone exactly ---- */
  {
    TfpSettings *store = tfp_wire_settings(&wire);
    TfpEdArgs a;
    TfpEdReply r;
    const char *why = NULL;
    static TfpEwWeapon list[TFP_EW_MAX];
    files.count = 0;
    TfpActionProfile rows[2];
    memset(rows, 0, sizeof rows);
    rows[0].id = "28131d96503b1846";   /* SG-225 Breaker: idle and ads */
    rows[0].has = 1u << TFP_ACT_IDLE | 1u << TFP_ACT_ADS;
    rows[0].action[TFP_ACT_IDLE] = (TfpActionPlacement){.12, .02, -.1, 1, 0, 0, TFP_PLACE_ALL};
    rows[0].action[TFP_ACT_ADS] = (TfpActionPlacement){0, .01, 0, 0, 0, 0, TFP_PLACE_XYZ};
    rows[1].id = "0294f1b2a3523d8d";   /* P-4 Senator */
    rows[1].has = 1u << TFP_ACT_IDLE;
    rows[1].action[TFP_ACT_IDLE] = (TfpActionPlacement){.1, 0, -.1, 0, 0, 0, TFP_PLACE_XYZ};
    const TfpActionLegacy older[2] = {{"28131d96503b1846", {.05, 0, -.05, 0, 0, 0, TFP_PLACE_XYZ}}, {"64ce3d03c0118296", {.04, 0, -.04, 0, 0, 0, TFP_PLACE_XYZ}}};
    CHECK(tfp_settings_set(store, TFP_SET_action_placements, tfp_settings_new_profiles(store, rows, 2), &why));
    CHECK(tfp_settings_set(store, TFP_SET_weapon_placements, tfp_settings_new_placements(store, older, 2), &why));
    CHECK(tfp_settings_put_hand(store, NULL, &why));
    const TfpActionPlacement offset = {.01, 0, 0, 0, 0, 0, TFP_PLACE_ALL};
    CHECK(tfp_settings_set_hand(store, "28131d96503b1846", TFP_ACT_IDLE, &offset, &why) && tfp_settings_set_hand(store, "0294f1b2a3523d8d", TFP_ACT_IDLE, &offset, &why));
    /* asked: something saved for the Breaker, nothing for a weapon without a row, nothing without a key */
    memset(&a, 0, sizeof a);
    a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "28131d96503b1846");
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_SAVED, &a, &r) && r.a.kind == TFP_ED_TRUE);
    snprintf(a.key.s, sizeof a.key.s, "1111222233334444");
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_SAVED, &a, &r) && r.a.kind != TFP_ED_TRUE);
    TfpEdArgs none;
    memset(&none, 0, sizeof none);
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_SAVED, &none, &r) && r.a.kind != TFP_ED_TRUE);
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_DELETE_WEAPON, &none, &r) && r.a.kind == TFP_ED_FALSE);          /* no weapon in hands */
    /* the editor's order: the backup first (it holds what goes), then the delete */
    const TfpSettingsValue *was_p = store->field[TFP_SET_action_placements], *was_l = store->field[TFP_SET_weapon_placements], *was_h = store->hand;
    const TfpSettingsValue *was_g = store->field[TFP_SET_placement];
    const size_t senator_n = tfp_settings_write_export(store, "0294f1b2a3523d8d", false, NULL, NULL, NULL, 0, NULL);
    char *senator = malloc(senator_n + 1);
    tfp_settings_write_export(store, "0294f1b2a3523d8d", false, NULL, NULL, senator, senator_n + 1, NULL);
    memset(&a, 0, sizeof a); a.text = "delete";
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_SNAPSHOT, &a, &r) && r.a.kind == TFP_ED_NUMBER && strstr(r.b.s, "placements\\backups\\before-delete-"));
    const double token = r.a.n;
    CHECK(files.count == 1 && strstr(files.text[0], "\"28131d96503b1846\"") && strstr(files.text[0], "\"complete\": {"));
    const double revision = wire.has_revision ? wire.revision : 0;
    const uint64_t writes = store->writes, hand_writes = store->hand_writes;
    memset(&a, 0, sizeof a);
    a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "28131d96503b1846");
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_DELETE_WEAPON, &a, &r) && r.a.kind == TFP_ED_TRUE);
    CHECK(!strcmp(r.b.s, "2 actions, 1 older placement, 1 hand offset"));
    CHECK(store->writes == writes + 2 && store->hand_writes == hand_writes + 1);       /* settings.json and support_hand.json saved */
    CHECK(wire.has_revision && wire.revision > revision);                                /* the placements are resolved again */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_SAVED, &a, &r) && r.a.kind != TFP_ED_TRUE);
    CHECK(store->field[TFP_SET_placement] == was_g);
    {   /* the others byte for byte */
      char *now = malloc(senator_n + 1);
      CHECK(tfp_settings_write_export(store, "0294f1b2a3523d8d", false, NULL, NULL, now, senator_n + 1, NULL) == senator_n && !strcmp(now, senator));
      free(now);
      CHECK(tfp_settings_row(store->field[TFP_SET_weapon_placements], "64ce3d03c0118296") >= 0);
    }
    double v[6];
    const char *source = NULL;
    tfp_settings_hand(store, "28131d96503b1846", TFP_ACT_IDLE, v, &source);
    CHECK(v[0] == 0 && !strcmp(source, "none"));
    tfp_settings_hand(store, "0294f1b2a3523d8d", TFP_ACT_IDLE, v, &source);
    CHECK(v[0] == .01 && !strcmp(source, "own"));
    /* the list of saved placements no longer has it (held: listed as not saved) */
    int n = tfp_wire_editor_weapon_list(&wire, NULL, list, TFP_EW_MAX);
    for (int i = 0; i < n; i++) CHECK(strcmp(list[i].key, "28131d96503b1846"));
    n = tfp_wire_editor_weapon_list(&wire, "28131d96503b1846", list, TFP_EW_MAX);
    CHECK(n >= 1 && list[0].held && !list[0].saved && !strcmp(list[0].name, "SG-225 Breaker"));
    /* again: nothing left, said with the weapon's name; nothing written */
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_DELETE_WEAPON, &a, &r) && r.a.kind == TFP_ED_FALSE && strstr(r.b.s, "SG-225 Breaker has no saved placement"));
    CHECK(store->writes == writes + 2 && store->hand_writes == hand_writes + 1);
    /* the undo: the snapshot's values back, the very same ones */
    memset(&a, 0, sizeof a); a.number = token;
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_RESTORE, &a, &r) && r.a.kind == TFP_ED_TRUE);
    CHECK(store->field[TFP_SET_action_placements] == was_p && store->field[TFP_SET_weapon_placements] == was_l && store->hand == was_h);
    memset(&a, 0, sizeof a);
    a.key.kind = TFP_ED_TEXT; snprintf(a.key.s, sizeof a.key.s, "28131d96503b1846");
    CHECK(tfp_wire_editor_call(&wire, TFP_ED_S_WEAPON_SAVED, &a, &r) && r.a.kind == TFP_ED_TRUE);
    free(senator);
    for (int i = 0; i < files.count; i++) free(files.text[i]);
    files.count = 0;
  }
  tfp_wire_set_memo(&wire, false);
  printf("wire feel: %u checks passed (all five module binders joined with no game: enable, 90 frames, F11 refused, the placement editor opened and refused, disable, what a live replace finds held; the motion "
         "binder's shapes and presentation calls; the markers table; the Feel line; the laps and parts; the memo switch, on by default; the editor's list of saved placements; 0.7.2's export, import, backups and undo; the support hand's get, preview, save, Save all, its undo, Restore backup and the rollback of a half save; Delete this weapon's saved placement and its undo)\n", checks);
  return 0;
}
