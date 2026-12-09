/* The camera handshake's flag reaching the runtime (src/wire_rt.c, tfp_wire_set_photo_camera): while Photo Mode wants
 * the camera, compat:foreign() answers true, so backend.foreign_camera() does, and the next on_update takes retail's
 * foreign branch (runtime.lua:618-622): fov, blur, camera, head, movement and near stop. When the flag returns to 0 the
 * following update runs the managed targets again (the camera's update, not its stop), as after look capture. The
 * whole binder with no game behind it, as tests/wire_glue_test.c runs it. */
#include <stdio.h>
#include <string.h>
#include "wire.h"

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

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
static int test_mouse(void *u, int button) { (void)u; (void)button; return 0; }
static void quiet(void *u, const char *text) { (void)u; (void)text; }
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

/* The camera and FOV policies' stop and update, counted around the wire's own. */
typedef bool (*Pair2)(TfpRtHost *h, TfpRtValue *out1, TfpRtValue *out2);
static Pair2 real_camera_stop, real_camera_update, real_fov_stop, real_fov_update;
static unsigned camera_stops, camera_updates, fov_stops, fov_updates;
static bool c_stop(TfpRtHost *h, TfpRtValue *a, TfpRtValue *b) { camera_stops++; return real_camera_stop(h, a, b); }
static bool c_update(TfpRtHost *h, TfpRtValue *a, TfpRtValue *b) { camera_updates++; return real_camera_update(h, a, b); }
static bool f_stop(TfpRtHost *h, TfpRtValue *a, TfpRtValue *b) { fov_stops++; return real_fov_stop(h, a, b); }
static bool f_update(TfpRtHost *h, TfpRtValue *a, TfpRtValue *b) { fov_updates++; return real_fov_update(h, a, b); }

static TfpWire wire;
static void frame(void) { now_seconds += 1 / 60.0; tfp_wire_frame(&wire, NULL); }
static TfpRtKind foreign_now(void) {
  TfpRtValue r[30];
  if (tfp_wire_call(&wire, TFP_RT_E_foreign_camera, NULL, r) != TFP_RT_OK) return TFP_RT_NIL;
  return r[0].kind;
}

int main(void) {
  static const TfpCameraHelperApi camera = {h_validate_c, h_begin_c, h_end, h_stats_c, h_error, h_generation, h_handoff, h_u32, h_u32};
  static const TfpFovHelperApi fov = {h_validate_f, h_begin_f, h_bind_f, h_transition_f, h_end, h_stats_f, h_error};
  static const TfpNearHelperApi near_clip = {h_begin_n, h_set_n, h_end, h_stats_n, h_error};
  static const TfpBlurHelperApi blur = {h_validate_b, h_begin_b, h_end, h_stats_b, h_error};
  TfpOpsHost memory;
  memset(&memory, 0, sizeof memory);
  memory.module = no_module, memory.read = no_read, memory.write = no_write, memory.query = no_query, memory.call = no_call;
  TfpWirePlatform platform = {NULL, test_clock, test_mouse, quiet};
  TfpWireHelpers helpers = {&camera, &fov, &near_clip, &blur};
  TfpRtValue r[30];
  tfp_wire_init(&wire, &memory, &platform, &helpers);
  real_camera_stop = wire.host.camera_stop, real_camera_update = wire.host.camera_update;
  real_fov_stop = wire.host.fov_stop, real_fov_update = wire.host.fov_update;
  wire.host.camera_stop = c_stop, wire.host.camera_update = c_update, wire.host.fov_stop = f_stop, wire.host.fov_update = f_update;
  CHECK(tfp_wire_call(&wire, TFP_RT_E_on_enable, NULL, r) == TFP_RT_OK);
  for (int i = 0; i < 3; i++) frame();
  CHECK(foreign_now() == TFP_RT_FALSE); /* no Photo Mode: the off answer, as before */

  /* first person on (the controller enabled: the managed targets run every update) */
  wire.controller.enabled = true;
  camera_stops = camera_updates = fov_stops = fov_updates = 0;
  frame();
  CHECK(camera_updates == 1 && camera_stops == 0 && fov_updates == 1 && fov_stops == 0);

  /* P pressed: goose_photo_camera_wanted() is 1. The next update closes the camera and FOV policies. */
  tfp_wire_set_photo_camera(&wire, true);
  CHECK(foreign_now() == TFP_RT_TRUE);
  camera_stops = camera_updates = fov_stops = fov_updates = 0;
  frame();
  CHECK(camera_stops == 1 && camera_updates == 0); /* within one tick */
  CHECK(fov_stops == 1 && fov_updates == 0);
  for (int i = 0; i < 30; i++) frame(); /* Photo Mode open: still nothing driven */
  CHECK(camera_updates == 0 && fov_updates == 0 && camera_stops == 31);
  CHECK(wire.controller.enabled); /* paused, not switched off: it resumes by itself */

  /* Photo Mode closed and gave the camera back: 0. The next update runs the camera policy again. */
  tfp_wire_set_photo_camera(&wire, false);
  CHECK(foreign_now() == TFP_RT_FALSE);
  camera_stops = camera_updates = fov_stops = fov_updates = 0;
  frame();
  CHECK(camera_updates == 1 && camera_stops == 0 && fov_updates == 1 && fov_stops == 0);

  wire.controller.enabled = false;
  CHECK(tfp_wire_call(&wire, TFP_RT_E_on_disable, NULL, r) == TFP_RT_OK);
  printf("photo handshake runtime: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
