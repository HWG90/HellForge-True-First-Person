// Round 55e, THE CATCH (src/camera_damp.h tfp_eye_catch_step_guarded) as the camera helper runs it (src/camera_helper.c
// lock_damp_eye, lock_catch_eye, smooth_present), on the fake game memory of the differential test (this build's
// layout). Every frame is one call of the hook as the game's call site makes it; what is judged is the eye the game
// would draw. tests/camera_damp_test.c pins the header's rules on their own; this pins what the helper hands them: that
// it does not take a snap while the continuity carries a correction, that the damping's lag it measures the limit
// against is the helper's, the shadow THE FLOAT GUARD is given (the damping had the catch never had the eye), the root
// it bounds the eye's step in the world with, THE CUT's frame, and that a catch that never takes the eye leaves every
// forwarded byte as with the catch off. Then the same scenes, logged with the catch off, through
// tools/harness/replay_filter.c "event" (what the soak numbers rest on): the replay's eye is the helper's.
// No retail source needed. Linux (process_vm_readv).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/uio.h>
#include <unistd.h>
#define _Static_assert static_assert
extern "C" {
#include "camera_helper.h"
#include "camera_damp.h"
}
#include "diff_camera_helper_world.h"
using namespace dt;

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static World W;
static double clock_ms = 1000;
static struct { float position[4]; bool own_buffer, seen; } sent;
static void hook_marker() {}
static bool host_read(void *, uint64_t at, void *out, size_t length) {
  struct iovec local = {out, length}, remote = {reinterpret_cast<void *>(at), length};
  return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(length);
}
static bool host_readable_span(void *, uint64_t, size_t) { return true; }
static double host_now(void *) { return clock_ms; }
static bool host_true_slot(void *, uint64_t, uint64_t) { return true; }
static bool host_executable(void *, uint64_t) { return true; }
static bool host_cas(void *, uint64_t slot, uint64_t expected, uint64_t desired, uint64_t *observed) {
  *observed = __sync_val_compare_and_swap(reinterpret_cast<uint64_t *>(slot), expected, desired); return true;
}
static bool host_write(void *, void *out, const void *data, size_t length) { std::memcpy(out, data, length); return true; }
static bool host_pin(void *, uint64_t) { return true; }
static void host_lock(void *, int) {}
static void host_forward(void *, uint64_t, void *camera, uint32_t, const float *point) {
  sent.seen = true; sent.own_buffer = reinterpret_cast<uint64_t>(point) != W.native();
  std::memcpy(sent.position, point, 16);
  if (reinterpret_cast<uint64_t>(camera) == W.a[A_CAMERA]) {
    std::memcpy(reinterpret_cast<void *>(W.a[A_CAM_LOCALS] + 0x24), point, 12);
    std::memcpy(reinterpret_cast<void *>(W.a[A_CAM_WORLDS] + 0x30), point, 12);
  }
}

// The game, as tests/camera_smooth_test.cpp drives it (the ordinary camera and the native view; the body root and the head).
struct Game {
  Scene s;
  float right[3] = {1, 0, 0}, ahead[3] = {0, 1, 0}, above[3] = {0, 0, 1};
  float eye[3] = {0, .1f, .05f};
  uint64_t gen = 0;
  float shown[3] = {};
  void pose(float x, float y, float z, float yaw, float head_height = 1.5f) {
    const float c = std::cos(yaw), n = std::sin(yaw);
    const float m[16] = {c, n, 0, 0, -n, c, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    std::memcpy(s.root, m, sizeof m);
    s.head[0] = x + .03f * c - .06f * n; s.head[1] = y + .03f * n + .06f * c; s.head[2] = z + head_height;
  }
  void look(float yaw, float pitch) {
    const float c = std::cos(yaw), n = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    right[0] = c; right[1] = n; right[2] = 0; ahead[0] = -n * cp; ahead[1] = c * cp; ahead[2] = sp; above[0] = n * sp; above[1] = -c * sp; above[2] = cp;
    for (int i = 0; i < 3; ++i) { s.context[i] = right[i]; s.context[4 + i] = ahead[i]; s.context[8 + i] = above[i]; s.camera_rotation[i] = right[i]; s.camera_rotation[4 + i] = ahead[i]; s.camera_rotation[8 + i] = above[i]; }
  }
  void rotation_from_look() {
    const float yaw = std::atan2(right[1], right[0]), pitch = std::atan2(ahead[2], std::sqrt(ahead[0] * ahead[0] + ahead[1] * ahead[1]));
    const float cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cp = std::cos(pitch / 2), sp = std::sin(pitch / 2);
    if (pitch == 0) { s.argument_rotation[0] = 0; s.argument_rotation[1] = 0; s.argument_rotation[2] = sy; s.argument_rotation[3] = cy; return; }
    s.argument_rotation[0] = cy * sp; s.argument_rotation[1] = sy * sp; s.argument_rotation[2] = sy * cp; s.argument_rotation[3] = cy * cp;
  }
  void hip(uint32_t mask = 0) {
    s.request[0] = 4; s.linked = false; s.mask = mask; s.aim = 0; s.camera_rotation_given = false;
    for (int i = 0; i < 3; ++i) s.argument[i] = s.head[i] - ahead[i] * 2.0f + above[i] * .4f;
    s.argument[3] = 0; rotation_from_look();
  }
  void rig_at_head() {
    for (int i = 0; i < 3; ++i) { s.rig[i] = right[i]; s.rig[4 + i] = ahead[i]; s.rig[8 + i] = above[i]; s.rig[12 + i] = s.head[i] + right[i] * eye[0] + ahead[i] * eye[1] + above[i] * eye[2]; }
    s.rig[3] = s.rig[7] = s.rig[11] = 0; s.rig[15] = 1;
  }
  void native(uint32_t mask = 0) {
    s.request[0] = 6; s.linked = true; s.mask = mask; s.aim = 0; s.camera_rotation_given = true;
    rig_at_head();
    s.argument[0] = .02f; s.argument[1] = .01f; s.argument[2] = .03f; s.argument[3] = 0;
    s.argument_rotation[0] = s.argument_rotation[1] = s.argument_rotation[2] = 0; s.argument_rotation[3] = 1;
  }
  void begin() {
    TfpCameraConfig c{};
    c.size = sizeof c; c.abi = 1; c.game = W.a[A_GAME]; c.exe = W.a[A_EXE]; c.context = W.a[A_CONTEXT]; c.camera = W.a[A_CAMERA]; c.avatar_owner = W.a[A_OWNER];
    c.avatar_index = 0; c.avatar = 0x333; c.body = 0x400003; c.camera_unit = 0x400004; c.forward = .18f; c.up = .04f; c.smoothing_ms = 100; c.blend_ms = 120; c.max_gap_ms = 250;
    World::put<uint64_t>(W.slot(), W.native_value);
    W.apply(s, 0);
    if (tfp_camera_begin(&c, &gen) != 1 || tfp_camera_set_presentation(gen) != 1 || tfp_camera_set_cut_hold(gen, 15) != 1) {
      std::printf("the helper did not arm (error %u)\n", tfp_camera_error()); std::exit(2);
    }
  }
  void end() { tfp_camera_end(gen); }
  void frame(double dt) {
    clock_ms += dt; W.apply(s, 0); sent.seen = false;
    tfp_camera_setter_from(W.a[A_GAME] + HERE.call + 4, reinterpret_cast<void *>(W.a[A_CAMERA]), 0x400004, reinterpret_cast<const float *>(W.native()));
    if (!sent.seen) { std::printf("the hook did not forward\n"); std::exit(2); }
    if (s.linked) for (int i = 0; i < 3; ++i) shown[i] = s.rig[12 + i] + sent.position[0] * s.rig[i] + sent.position[1] * s.rig[4 + i] + sent.position[2] * s.rig[8 + i];
    else std::memcpy(shown, sent.position, 12);
  }
};

static void fresh(bool smooth, float damping_ms, bool bodycam, bool catching) {
  tfp_camera_reset_for_tests();
  tfp_camera_set_catch(catching);
  TfpCameraHost host{};
  host.hook = reinterpret_cast<uint64_t>(&hook_marker); host.read = host_read; host.readable_span = host_readable_span; host.now = host_now;
  host.writable_slot = host_true_slot; host.executable = host_executable; host.cas = host_cas; host.write = host_write; host.pin = host_pin;
  host.lock_exclusive = host_lock; host.unlock_exclusive = host_lock; host.lock_shared = host_lock; host.unlock_shared = host_lock; host.forward = host_forward;
  tfp_camera_set_host(&host);
  tfp_camera_set_lock(true, 0, 0, 300, 0, 0, damping_ms, bodycam);
  tfp_camera_set_continuity(smooth, true); // the trace on: it changes nothing shown (camera_smooth_test.cpp 23)
}

// One run of a script: per frame the forwarded bytes, the eye drawn in the world, the head and the root in the world,
// and the frame's Trace row.
enum { MOST = 1800 };
struct Run {
  int n = 0;
  float at[MOST][4], eye[MOST][3], head[MOST][3], root[MOST][3];
  TfpCameraTraceRow row[MOST];
  bool row_known[MOST];
};
struct Setting { bool smooth; float damping_ms; bool bodycam; };
template <class Script> static void play(Run &r, const Setting &set, bool catching, Script script) {
  fresh(set.smooth, set.damping_ms, set.bodycam, catching);
  clock_ms = 900000;
  Game g; g.pose(1, 2, 0, .2f); g.look(.2f, 0); g.hip(); g.begin();
  r.n = 0;
  auto keep = [&]() {
    if (r.n >= MOST) { std::printf("too many frames\n"); std::exit(2); }
    const int i = r.n++;
    std::memcpy(r.at[i], sent.position, 16); std::memcpy(r.eye[i], g.shown, 12);
    std::memcpy(r.head[i], g.s.head, 12); r.root[i][0] = g.s.root[12]; r.root[i][1] = g.s.root[13]; r.root[i][2] = g.s.root[14];
    TfpCameraTraceRow rows[16]; tfp_camera_trace_edge(); const uint32_t count = tfp_camera_trace_read(rows, 16);
    r.row_known[i] = count >= 1 && rows[count - 1].tick == clock_ms;
    if (r.row_known[i]) r.row[i] = rows[count - 1];
  };
  script(g, keep);
  CHECK(tfp_camera_error() == 0);
  g.end();
}
static float length3(const float *v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static float apart3(const float *a, const float *b) { const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; return length3(d); }
static bool same_runs(const Run &a, const Run &b) { return a.n == b.n && !std::memcmp(a.at, b.at, sizeof(float) * 4 * a.n); }
static int first_apart(const Run &a, const Run &b) { for (int i = 0; i < a.n && i < b.n; ++i) if (std::memcmp(a.at[i], b.at[i], 16)) return i; return -1; }
// How much the drawn eye's step in the world changed in frame i (the soak's measure).
static float world_change(const Run &r, int i) {
  float d[3]; for (int k = 0; k < 3; ++k) d[k] = r.eye[i][k] - 2 * r.eye[i - 1][k] + r.eye[i - 2][k];
  return length3(d);
}
static float root_change(const Run &r, int i) {
  float d[3]; for (int k = 0; k < 3; ++k) d[k] = r.root[i][k] - 2 * r.root[i - 1][k] + r.root[i - 2][k];
  return length3(d);
}
// The soak's float (tools/harness/trace.py FLOAT_MS): the most, over the run, of the eye's least distance from the
// head's eye over 300 ms. The head's eye: the head plus 0.18 m along the level view and 0.04 m up (a view of yaw 0.2).
static float head_eye_off(const Run &r, int i) {
  const float t[3] = {r.head[i][0] - std::sin(.2f) * .18f, r.head[i][1] + std::cos(.2f) * .18f, r.head[i][2] + .04f};
  return apart3(r.eye[i], t);
}
static float worst_float(const Run &r, double dt, int from, int to) {
  const int span = static_cast<int>(std::ceil(300 / dt)); float worst = 0;
  for (int i = from + span; i < to; ++i) { float least = 1e9f; for (int j = i - span; j <= i; ++j) least = std::fmin(least, head_eye_off(r, j)); worst = std::fmax(worst, least); }
  return worst;
}

// ---- tools/harness/replay_filter.c "event", on the rows a run with the catch off logs ----
static const char *replay_binary;
// One row for the filter (tools/harness/replay.py row_text) from a Trace row; the head node as replay.py head_node
// finds it from the row (the wanted eye less the damping, 0.18 m along the level view and 0.04 m up).
static std::string replay_row(const TfpCameraTraceRow &row, bool first, bool stable) {
  char text[1024];
  const bool given = row.kind == 4 && row.source == 1 && !(row.what & TFP_CAMERA_TRACE_OFF_FOOT) && !(row.what & TFP_CAMERA_TRACE_QUIET);
  const float level = std::sqrt(row.view[0] * row.view[0] + row.view[1] * row.view[1]);
  float node[3] = {0, 0, 0};
  if (given) for (int k = 0; k < 3; ++k) node[k] = row.wanted[k] - row.damp[k] - (k < 2 ? row.view[k] / level * .18f : .04f);
  const int damped = row.what & TFP_CAMERA_TRACE_DAMPED ? 1 : 0;
  std::snprintf(text, sizeof text, "%.6f %u %d %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g "
                "%d %.9g %.9g %.9g 0 %u %d %d %.9g %.9g %.9g %d 0 -1 %.9g %.9g %.9g %d\n",
                row.tick, row.source, row.what & TFP_CAMERA_TRACE_LOOKED ? 1 : 0, row.what & TFP_CAMERA_TRACE_QUIET ? 1 : 0, first ? 1 : 0,
                row.wanted[0], row.wanted[1], row.wanted[2], row.root[0], row.root[1], row.root[2], row.eye[0], row.eye[1], row.eye[2],
                row.axes[0], row.axes[1], row.axes[2], row.axes[3], row.axes[4], row.axes[5], row.axes[6], row.axes[7], row.axes[8],
                given ? 1 : 0, node[0], node[1], node[2], row.kind, damped, row.what & TFP_CAMERA_TRACE_OFF_FOOT ? 1 : 0,
                row.damp[0], row.damp[1], row.damp[2], stable ? 1 : 0, row.view[0], row.view[1], row.view[2], row.dive ? 1 : 0);
  return text;
}
// The filter's eye for each row of `off` (a run with the catch off), with "event" or without; false: it did not run.
static bool replayed(const Run &off, bool stable, bool event, float (*out)[3]) {
  if (!replay_binary) return false;
  const char *dir = std::getenv("TMPDIR");
  const std::string path = std::string(dir && *dir ? dir : "/tmp") + "/tfp-catch-replay-XXXXXX";
  std::vector<char> name(path.begin(), path.end()); name.push_back(0);
  const int fd = mkstemp(name.data());
  if (fd < 0) return false;
  FILE *file = fdopen(fd, "w");
  for (int i = 0; i < off.n; ++i) { if (!off.row_known[i]) { std::fclose(file); unlink(name.data()); return false; } std::fputs(replay_row(off.row[i], i == 0, stable).c_str(), file); }
  std::fclose(file);
  const std::string command = std::string(replay_binary) + " run" + (event ? " event" : "") + " < " + name.data() + " 2>/dev/null";
  FILE *pipe = popen(command.c_str(), "r");
  int got = 0; char line[2048];
  while (pipe && got < off.n && std::fgets(line, sizeof line, pipe)) { if (std::sscanf(line, "%f %f %f", &out[got][0], &out[got][1], &out[got][2]) == 3) ++got; }
  const int status = pipe ? pclose(pipe) : -1;
  unlink(name.data());
  return status == 0 && got == off.n;
}

int main(int argc, char **argv) {
  W.build(HERE);
  W.native_value = W.a[A_EXE] + HERE.setter; W.hook_value = reinterpret_cast<uint64_t>(&hook_marker);
  replay_binary = argc > 1 ? argv[1] : nullptr;
  const Setting bodycam_300{false, 300, true}, bodycam_180{false, 180, true}, smooth_300{true, 300, true};

  // ---- 1. A catch that never takes the eye is the catch off, every forwarded byte (main had no catch at all). The
  // body walks at 1.5 m/s with the head bobbing 3 cm at 2 Hz, the view turns 0.6 rad and back, the head crouches
  // 0.35 m over 400 ms and rises again, the native view comes and goes, the root alone is re-seated 0.4 m, and the head
  // dips 0.28 m in one frame and comes back up in one 1.3 s later; the smooth eye on and off, Bodycam (180 ms) and
  // Stable, 60 and 144 frames a second. In none of it does the damping's step change by THE CATCH's trigger (the dip's
  // 0.08 m is the most, and round 55d's 0.06 m trigger took it), and with the smooth eye on the one-frame drop of 0.5 m
  // from rest is THE CUT's (the damping's in that frame), and the damping at its limit after it is THE FULL DAMPING's:
  // none taken. ----
  {
    int scenes = 0, same = 0;
    for (int smooth = 0; smooth < 2; ++smooth) for (int stable = 0; stable < 2; ++stable) for (int rate = 0; rate < 2; ++rate) {
      const double dt = rate ? 1000.0 / 144 : 1000.0 / 60;
      const Setting set{smooth != 0, 180, stable == 0};
      static Run on, off; int dip = 0;
      for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, set, catching != 0, [&](Game &g, auto keep) {
        float y = 2; double t = 0; float yaw = .2f;
        auto walk = [&](int frames, float speed, float crouch_to, bool native_view) {
          for (int i = 0; i < frames; ++i) {
            t += dt; y += speed * static_cast<float>(dt) / 1000;
            const float bob = .03f * std::sin(static_cast<float>(t) / 1000 * 2 * 3.14159265f * 2);
            g.pose(1, y, 0, .2f, crouch_to + bob); g.look(yaw, 0);
            if (native_view) g.native(); else g.hip();
            g.frame(dt); keep();
          }
        };
        walk(static_cast<int>(1300 / dt), 0, 1.5f, false);  // 1.3 s still: nothing looked for
        walk(static_cast<int>(800 / dt), 1.5f, 1.5f, false);
        for (int i = 0; i < static_cast<int>(400 / dt); ++i) { yaw += .6f / static_cast<float>(400 / dt); walk(1, 1.5f, 1.5f, false); }
        for (int i = 0; i < static_cast<int>(400 / dt); ++i) { yaw -= .6f / static_cast<float>(400 / dt); walk(1, 1.5f, 1.5f, false); }
        const int crouch = static_cast<int>(400 / dt);
        for (int i = 1; i <= crouch; ++i) walk(1, 0, 1.5f - .35f * static_cast<float>(i) / crouch, false);
        for (int i = 1; i <= crouch; ++i) walk(1, 0, 1.15f + .35f * static_cast<float>(i) / crouch, false);
        walk(static_cast<int>(300 / dt), 0, 1.5f, true);    // the native view, and back
        walk(static_cast<int>(1300 / dt), 0, 1.5f, false);
        // the root alone re-seated by 0.4 m, the head where it was
        g.pose(1, y, 0, .2f, 1.5f); const float head[3] = {g.s.head[0], g.s.head[1], g.s.head[2]};
        g.pose(1.4f, y, 0, .2f); std::memcpy(g.s.head, head, 12); g.hip(); g.frame(dt); keep();
        g.pose(1.4f, y, 0, .2f); std::memcpy(g.s.head, head, 12); g.hip(); g.frame(dt); keep();
        g.pose(1, y, 0, .2f); walk(static_cast<int>(1300 / dt), 0, 1.5f, false);
        // 0.28 m down in one frame and, 1.3 s later, up again: the damping's step changes by up to 0.08 m (under the
        // trigger; round 55d's 0.06 m took it)
        dip = catching ? on.n : off.n;
        walk(static_cast<int>(1300 / dt), 0, 1.22f, false); walk(static_cast<int>(1300 / dt), 0, 1.5f, false);
        if (smooth) { // THE CUT: 0.5 m in one frame from rest; then the damping at its limit
          g.pose(1, y, 0, .2f, 1.0f); g.hip(); g.frame(dt); keep();
          walk(static_cast<int>(600 / dt), 0, 1.0f, false);
        }
      });
      if (!stable) { // Bodycam's 0.10 m limit: the dip's 0.22 m of head node is a step of the damping's at the limit
        const float dips = std::fmax(world_change(off, dip + 1), world_change(off, dip + 2));
        std::printf("  the dip of 0.28 m, smooth eye %s, %g frames a second: the damping's step changes by %.4f m\n", smooth ? "on" : "off", 1000 / dt, dips);
        CHECK(dips > .06f && dips < TFP_EYE_CATCH_TRIGGER_M);
      }
      ++scenes; if (same_runs(on, off)) ++same;
      else std::printf("  unengaged: smooth %d stable %d %g fps: first apart at frame %d of %d\n", smooth, stable, 1000 / dt, first_apart(on, off), on.n);
      if (smooth) { // the cut was the cut's
        bool cut = false; for (int i = 0; i < off.n; ++i) cut = cut || (off.row_known[i] && (off.row[i].what & TFP_CAMERA_TRACE_CUT));
        CHECK(cut);
      }
    }
    std::printf("THE CATCH never taking the eye: %d of %d scenes forward the catch off's bytes, every frame\n", same, scenes);
    CHECK(same == scenes);
  }

  // ---- 2. Not while the continuity carries a correction (smooth_present: `may` is !(detect || smooth.active)).
  // The smooth eye on, Bodycam at 300 ms (0.10 m), 144 frames a second, 1.3 s still: nothing looked for. THE CUT
  // (the head 0.4 m down in one frame from rest): the continuity eases it, carrying 0.24 m and down to nothing by 330 ms.
  // 125 ms after the cut (0.12 m carried, the damping's lag 0.066 m, under its limit) the head drops 0.22 m in one
  // frame (no cut: under 0.25 m): the damping's step changes by 0.19 m, a snap. While the cut's correction is carried
  // that is the damping's, every byte as with the catch off; the same drop 375 ms after the cut (the correction gone;
  // the head node, which the head camera's own smoothing trails by up to 0.06 m, moves 0.17 m) is taken. ----
  {
    const double dt = 1000.0 / 144;
    for (int late = 0; late < 2; ++late) {
      static Run on, off;
      int drop = 0;
      for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, smooth_300, catching != 0, [&](Game &g, auto keep) {
        for (int i = 0; i < 190; ++i) { g.hip(); g.frame(dt); keep(); }
        g.pose(1, 2, 0, .2f, 1.1f); g.hip(); g.frame(dt); keep();
        for (int i = 0; i < (late ? 54 : 18); ++i) { g.hip(); g.frame(dt); keep(); }
        drop = catching ? on.n : off.n;
        g.pose(1, 2, 0, .2f, .88f); g.hip(); g.frame(dt); keep();
        for (int i = 0; i < 144; ++i) { g.hip(); g.frame(dt); keep(); }
      });
      const TfpCameraTraceRow &before = off.row[drop - 1], &at = off.row[drop];
      const bool cut_first = off.row_known[190] && (off.row[190].what & TFP_CAMERA_TRACE_CUT);
      const bool carried = off.row_known[drop] && at.correction > 1e-4f && !(at.what & TFP_CAMERA_TRACE_LOOKED) && !(at.what & TFP_CAMERA_TRACE_CUT);
      std::printf("THE CATCH and a correction carried: the drop %s after the cut, the continuity carrying %.4f m, the damping's lag %.4f m before it: %s\n",
                  late ? "375 ms" : "125 ms", at.correction, length3(before.damp), same_runs(on, off) ? "the damping's, every byte" : "taken");
      CHECK(cut_first && off.row_known[drop - 1] && length3(before.damp) < .095f && !(at.what & TFP_CAMERA_TRACE_CUT));
      if (!late) CHECK(carried && same_runs(on, off));
      else CHECK(at.correction < 1e-6f && !same_runs(on, off) && first_apart(on, off) == drop);
    }
  }

  // ---- 3. THE FULL DAMPING, through the helper: the head going down at a steady speed, then 0.3 m in one frame (no
  // smooth eye), Bodycam at 300 ms (0.10 m), 144 frames a second. At 0.5 m/s the damping's lag is at its limit before
  // the drop (it already follows the head at the limit): the damping's, every byte as with the catch off. At 0.3 m/s
  // it is 0.09 m (90 % of the limit, under TFP_EYE_CATCH_FULL): taken, and the eye's step in the world changes by no
  // more than the catch's bound. ----
  {
    const double dt = 1000.0 / 144;
    for (int run = 0; run < 2; ++run) {
      const float speed = run ? .3f : .5f;
      static Run on, off; int drop = 0;
      for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, bodycam_300, catching != 0, [&](Game &g, auto keep) {
        float h = 1.5f;
        for (int i = 0; i < 144; ++i) { g.hip(); g.frame(dt); keep(); }
        for (int i = 0; i < 288; ++i) { h -= speed * static_cast<float>(dt) / 1000; g.pose(1, 2, 0, .2f, h); g.hip(); g.frame(dt); keep(); }
        drop = catching ? on.n : off.n;
        h -= .3f; g.pose(1, 2, 0, .2f, h); g.hip(); g.frame(dt); keep();
        for (int i = 0; i < 144; ++i) { h -= speed * static_cast<float>(dt) / 1000; g.pose(1, 2, 0, .2f, h); g.hip(); g.frame(dt); keep(); }
        for (int i = 0; i < 288; ++i) { g.hip(); g.frame(dt); keep(); }
      });
      const float lag = length3(off.row[drop - 1].damp);
      float most = 0; for (int i = drop; i < on.n; ++i) most = std::fmax(most, world_change(on, i));
      std::printf("THE FULL DAMPING through the helper: the head at %.1f m/s, the damping's lag %.4f m (%.0f %% of its limit) before a drop of 0.3 m: %s; "
                  "the step changes by %.4f m at most (catch off %.4f)\n", speed, lag, lag / .10f * 100, same_runs(on, off) ? "the damping's, every byte" : "taken", most,
                  world_change(off, drop + 1));
      CHECK(off.row_known[drop - 1]);
      if (!run) CHECK(lag > .0999f && same_runs(on, off));
      else CHECK(lag > .085f && lag < .093f && first_apart(on, off) == drop && most <= TFP_EYE_CATCH_STEP_M + 1e-3f);
    }
  }

  // ---- 4. The hand-back is never to a damping pulled along at its limit: a snap and rise as a get-up's (the head
  // 0.5 m down and 0.24 m sideways in one frame, then up 0.8 m at 5 m/s, then still), Bodycam at 300 ms and Stable, 30 and 60 frames
  // a second, no smooth eye. Through the whole of it the eye's step in the world changes by no more than
  // TFP_EYE_CATCH_STEP_M in any frame (the damping alone: 0.17 m), and it ends on the head. Handed back where the
  // damping's step from the catch's place is at its limit, the damping carries the eye at the limit up the rise and
  // stops it with the head, the whole step of 5 m/s in one frame. ----
  {
    for (int stable = 0; stable < 2; ++stable) for (int rate = 0; rate < 2; ++rate) {
      const double dt = rate ? 1000.0 / 60 : 1000.0 / 30;
      const Setting set{false, 300, stable == 0};
      static Run on, off; int snap = 0;
      for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, set, catching != 0, [&](Game &g, auto keep) {
        for (int i = 0; i < static_cast<int>(1000 / dt); ++i) { g.hip(); g.frame(dt); keep(); }
        snap = catching ? on.n : off.n;
        double t = 0;
        for (int i = 0; i < static_cast<int>(1500 / dt); ++i) {
          t += dt; const float rise = static_cast<float>(std::fmin(.8, std::fmax(0.0, (t - dt) / 1000 * 5)));
          g.pose(1, 2, 0, .2f, 1.0f + rise); g.s.head[0] += .24f; g.hip(); g.frame(dt); keep();
        }
      });
      float most = 0, alone = 0;
      for (int i = snap; i < on.n; ++i) { most = std::fmax(most, world_change(on, i)); alone = std::fmax(alone, world_change(off, i)); }
      std::printf("THE CATCH through a get-up, %s, %g frames a second: the step changes by %.4f m at most (the damping alone %.4f m), %.5f m off the head's eye at the end\n",
                  stable ? "Stable" : "Bodycam", 1000 / dt, most, alone, head_eye_off(on, on.n - 1));
      CHECK(alone > .1f && most <= TFP_EYE_CATCH_STEP_M + 1e-3f && head_eye_off(on, on.n - 1) < .005f);
    }
  }

  // ---- 5. The bound is on the eye's step in the world, and the root's own change passes. Bodycam at 300 ms, 60
  // frames a second, no smooth eye: the head drops 0.5 m in one frame (the catch takes it), and two frames later, the
  // catch still holding the eye, the body launches at 6 m/s from one frame to the next (the root and the head with it:
  // a dive's launch). The eye is not left behind: its distance from the head's eye is the same, within 1 cm, as with
  // no launch at all (bounded at 0.058 m alone, 0.1 m of root step would leave it 0.04 m further behind every frame). ----
  {
    const double dt = 1000.0 / 60;
    static Run launch, still, off;
    int at = 0;
    for (int run = 0; run < 3; ++run) play(run == 0 ? launch : run == 1 ? still : off, bodycam_300, run != 2, [&](Game &g, auto keep) {
      for (int i = 0; i < 60; ++i) { g.hip(); g.frame(dt); keep(); }
      g.pose(1, 2, 0, .2f, 1.0f); g.hip(); g.frame(dt); keep();
      for (int i = 0; i < 2; ++i) { g.hip(); g.frame(dt); keep(); }
      at = run == 0 ? launch.n : run == 1 ? still.n : off.n;
      float y = 2;
      for (int i = 0; i < 40; ++i) { if (run != 1) y += 6 * static_cast<float>(dt) / 1000; g.pose(1, y, 0, .2f, 1.0f); g.hip(); g.frame(dt); keep(); }
    });
    float behind = 0;
    for (int i = at; i < launch.n; ++i) behind = std::fmax(behind, head_eye_off(launch, i) - head_eye_off(still, i));
    const bool caught = first_apart(still, off) >= 0 && first_apart(still, off) < at;
    std::printf("THE CATCH over a launch of 6 m/s at 60 frames a second: the eye at most %.4f m further from the head's eye than without the launch (root's change %.3f m)\n",
                behind, root_change(launch, at));
    CHECK(caught && root_change(launch, at) > .09f && behind < .01f);
  }

  // ---- 6. THE FLOAT GUARD, given the damping alone (lock_eye_alone: the damping run on from where it was when the
  // catch took the eye, not the damping the catch hands its place to). The head runs down in jerks (12 m/s and still
  // by turns, 30 frames a second, four of them) and back up the same way, Bodycam at 180 ms (0.10 m), no smooth eye.
  // The damping alone snaps at its limit with every jerk and comes near the head between them; the catch, its step's
  // change held under its bound, would hang behind the head for longer. With the guard the soak's float is within
  // TFP_EYE_CATCH_GUARD_M (and a little) of the damping alone's. ----
  {
    const double dt = 1000.0 / 30;
    static Run on, off;
    for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, bodycam_180, catching != 0, [&](Game &g, auto keep) {
      float h = 1.5f;
      for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
      for (int i = 0; i < 16; ++i) { if (i % 2 == 0) h += i < 8 ? -.4f : .4f; g.pose(1, 2, 0, .2f, h); g.hip(); g.frame(dt); keep(); }
      for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
    });
    const float floats[2] = {worst_float(off, dt, 40, off.n), worst_float(on, dt, 40, on.n)};
    std::printf("THE FLOAT GUARD through the helper, a head running in jerks: held off the head's eye %.4f m (the damping alone %.4f m)\n", floats[1], floats[0]);
    CHECK(!same_runs(on, off) && floats[1] <= floats[0] + TFP_EYE_CATCH_GUARD_M + .005f);
  }

  // ---- 7. THE CUT's frame is the damping's whatever the catch had. The smooth eye on, Bodycam at 300 ms (0.10 m),
  // 144 frames a second, 1.3 s still. The head drops 0.28 m in one frame (no cut): the catch takes it. 30 ms later,
  // the catch still holding the eye, the head drops 0.4 m in one frame from rest: THE CUT. In that frame and every
  // frame after, what the damping added to the head is within its limit (the catch let the eye go to the damping's,
  // and the cut takes the step up whole); held on, the catch's place is 0.4 m above the head. ----
  {
    const double dt = 1000.0 / 144;
    static Run on, off; int snap = 0, cut = 0;
    for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, smooth_300, catching != 0, [&](Game &g, auto keep) {
      for (int i = 0; i < 190; ++i) { g.hip(); g.frame(dt); keep(); }
      snap = catching ? on.n : off.n;
      g.pose(1, 2, 0, .2f, 1.22f); g.hip(); g.frame(dt); keep();
      for (int i = 0; i < 4; ++i) { g.hip(); g.frame(dt); keep(); }
      cut = catching ? on.n : off.n;
      g.pose(1, 2, 0, .2f, .82f); g.hip(); g.frame(dt); keep();
      for (int i = 0; i < 144; ++i) { g.hip(); g.frame(dt); keep(); }
    });
    float added = 0; for (int i = cut; i < on.n; ++i) added = std::fmax(added, on.row_known[i] ? length3(on.row[i].damp) : 1);
    const bool held = first_apart(on, off) == snap && on.row_known[cut - 1] && std::fabs(length3(on.row[cut - 1].damp) - length3(off.row[cut - 1].damp)) > .01f;
    const bool was_cut = on.row_known[cut] && (on.row[cut].what & TFP_CAMERA_TRACE_CUT);
    std::printf("THE CUT while the catch holds the eye: %s; the damping adds %.4f m at most from that frame on\n", was_cut ? "a cut" : "no cut", added);
    CHECK(held && was_cut && added <= .10f + 1e-4f);
  }

  // ---- 8. The way into the native view starts from the eye the catch showed (lock_catch_eye moves last_relative with
  // it). Bodycam at 300 ms, 144 frames a second, the smooth eye off and on: the head drops 0.28 m in one frame (no
  // cut) and 20 ms later, the catch holding the eye above the damping's, the native view begins: its first frame is where the eye was, as the
  // damping's own lag is handed on (camera_smooth_test.cpp 17). ----
  {
    const double dt = 1000.0 / 144;
    for (int smooth = 0; smooth < 2; ++smooth) {
      const Setting set{smooth != 0, 300, true};
      static Run on, off; int entry = 0;
      for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, set, catching != 0, [&](Game &g, auto keep) {
        for (int i = 0; i < 190; ++i) { g.hip(); g.frame(dt); keep(); }
        g.pose(1, 2, 0, .2f, 1.22f);
        for (int i = 0; i < 3; ++i) { g.hip(); g.frame(dt); keep(); }
        entry = catching ? on.n : off.n;
        for (int i = 0; i < 40; ++i) { g.native(); g.frame(dt); keep(); }
      });
      const float step = apart3(on.eye[entry], on.eye[entry - 1]), held = apart3(on.eye[entry - 1], off.eye[entry - 1]);
      std::printf("the native view while the catch holds the eye (%.3f m from the damping's), smooth eye %s: %.4f m in its first frame (catch off %.4f m)\n",
                  held, smooth ? "on" : "off", step, apart3(off.eye[entry], off.eye[entry - 1]));
      CHECK(held > .02f && step < .02f);
    }
  }

  // ---- 9. Back on foot inside the let-go of a lag the catch carried. Bodycam at 300 ms, no smooth eye, 144 frames a
  // second: the head drops 0.5 m, 20 ms later the body is off foot for 50 ms (the catch is started again, and its
  // 0.31 m, over the damping's 0.10 m limit, is let go no faster than a lag at the limit), then on foot again with the
  // head still. The damping takes the eye on from where the let-go left it, its limit in force coming down from that
  // lag at TFP_EYE_DAMP_LIMIT_M_S: the eye's step in the world changes by under 0.02 m in any frame (round 55e as
  // first built clamped the 0.31 m to the limit in one frame: 0.20 m). ----
  {
    const double dt = 1000.0 / 144;
    static Run on; int back = 0;
    play(on, bodycam_300, true, [&](Game &g, auto keep) {
      for (int i = 0; i < 190; ++i) { g.hip(); g.frame(dt); keep(); }
      g.pose(1, 2, 0, .2f, 1.0f);
      for (int i = 0; i < 3; ++i) { g.hip(); g.frame(dt); keep(); }
      g.s.state = 50;
      for (int i = 0; i < 7; ++i) { g.hip(); g.frame(dt); keep(); }
      g.s.state = 36; back = on.n;
      for (int i = 0; i < 100; ++i) { g.hip(); g.frame(dt); keep(); }
    });
    float before = 0, after = 0;
    for (int i = back - 5; i < back; ++i) before = std::fmax(before, world_change(on, i));
    for (int i = back; i < on.n; ++i) after = std::fmax(after, world_change(on, i));
    std::printf("on foot again 50 ms into the let-go of the catch's lag: the step changes by %.4f m at most (in the let-go %.4f m)\n", after, before);
    CHECK(after < .02f);
  }

  // ---- 11. A change of camera style while the catch holds the eye (camera_smooth_test.cpp 20 runs its lag with the
  // catch off). Stable, no smooth eye: the head drops 0.5 m in one frame (the catch takes it, 0.4 m from the head), and
  // in the next frame the style is Bodycam at the default 60 % (180 ms, 0.10 m), or at camera damping 0 (no damping:
  // what the catch carried is let go at TFP_EYE_DAMP_LIMIT_M_S). 30, 60 and 144 frames a second. The eye's step in the
  // world changes by no more than the catch's bound in any frame, and it ends on the head. ----
  {
    for (int to = 0; to < 2; ++to) for (int rate = 0; rate < 3; ++rate) {
      static const double rates[] = {30, 60, 144};
      const double dt = 1000.0 / rates[rate];
      static Run on, off; int drop = 0;
      for (int catching = 0; catching < 2; ++catching) play(catching ? on : off, Setting{false, 180, false}, catching != 0, [&](Game &g, auto keep) {
        for (int i = 0; i < static_cast<int>(rates[rate]); ++i) { g.hip(); g.frame(dt); keep(); }
        drop = catching ? on.n : off.n;
        g.pose(1, 2, 0, .2f, 1.0f); g.hip(); g.frame(dt); keep();
        tfp_camera_set_lock(true, 0, 0, 300, 0, 0, to ? 0.0f : 180.0f, true);
        for (int i = 0; i < static_cast<int>(rates[rate] * 1.5); ++i) { g.hip(); g.frame(dt); keep(); }
      });
      float most = 0; for (int i = drop; i < on.n; ++i) most = std::fmax(most, world_change(on, i));
      const float bound = std::fmin(TFP_EYE_CATCH_ACCEL * static_cast<float>(dt * dt) / 1e6f * (.5f / TFP_EYE_CATCH_KNEE_M), TFP_EYE_CATCH_STEP_M) + 1e-3f;
      std::printf("Stable to Bodycam%s while the catch holds the eye, %g frames a second: the step changes by %.4f m at most (the damping alone %.4f), %.5f m off the head's eye at the end\n",
                  to ? " at damping 0" : "", rates[rate], most, [&]() { float d = 0; for (int i = drop; i < off.n; ++i) d = std::fmax(d, world_change(off, i)); return d; }(), head_eye_off(on, on.n - 1));
      CHECK(first_apart(on, off) == drop && most <= bound && head_eye_off(on, on.n - 1) < .005f);
    }
  }

  // ---- 10. The replay is the helper. tools/harness/replay_filter.c "event" runs THE CATCH again on logged rows of a
  // build without it (the soak numbers of round 55 rest on it): here the rows are this helper's Trace rows with the
  // catch off, written as tools/harness/replay.py writes a log's, and the replay's eye is judged against the eye this
  // helper shows with the catch on, frame by frame. Without "event" it is the catch off's eye (the rows are read
  // right). The smooth eye on in every scene (the replay always runs the continuity): the drop while a cut's
  // correction is carried and after it (2), a catch a cut takes the frame from (7), a get-up at 30 and 60 frames a
  // second (lying, the head 0.3 m sideways in one frame, then up 0.8 m at 5 m/s), and a head that runs in jerks of
  // 0.22 m (no cuts) where THE FLOAT GUARD acts (6). Bodycam at 300 ms (180 for the jerks): the replay learns its
  // time constant from the log, so each scene has a frame it can learn it from before the catch takes the eye. ----
  {
    struct Tied { float plain, event; bool taken, ran; };
    auto tie = [&](const char *name, const Setting &set, auto script) {
      static Run on, off; static float plain[MOST][3], event[MOST][3];
      play(off, set, false, script); play(on, set, true, script);
      Tied t{0, 0, !same_runs(on, off), false};
      if (!replayed(off, !set.bodycam, false, plain) || !replayed(off, !set.bodycam, true, event)) { std::printf("  %s: the replay did not run\n", name); return t; }
      t.ran = true;
      for (int i = 0; i < off.n; ++i) { t.plain = std::fmax(t.plain, apart3(plain[i], off.eye[i])); t.event = std::fmax(t.event, apart3(event[i], on.eye[i])); }
      std::printf("the replay against the helper, %s: the catch off's eye within %.5f m, the catch on's within %.5f m (the two helper runs %.4f m apart at most)\n",
                  name, t.plain, t.event, [&]() { float d = 0; for (int i = 0; i < on.n; ++i) d = std::fmax(d, apart3(on.eye[i], off.eye[i])); return d; }());
      return t;
    };
    if (!replay_binary) { std::printf("the replay against the helper: no replay_filter given\n"); CHECK(false); }
    const double fast = 1000.0 / 144;
    for (int late = 0; late < 2; ++late) {
      const Tied t = tie(late ? "a drop after a cut's correction" : "a drop while a cut's correction is carried", smooth_300, [&](Game &g, auto keep) {
        for (int i = 0; i < 190; ++i) { g.hip(); g.frame(fast); keep(); }
        g.pose(1, 2, 0, .2f, 1.1f); g.hip(); g.frame(fast); keep();
        for (int i = 0; i < (late ? 54 : 18); ++i) { g.hip(); g.frame(fast); keep(); }
        g.pose(1, 2, 0, .2f, .88f); g.hip(); g.frame(fast); keep();
        for (int i = 0; i < 144; ++i) { g.hip(); g.frame(fast); keep(); }
      });
      CHECK(t.ran && t.taken == (late != 0) && t.plain < 1e-3f && t.event < 1e-3f);
    }
    {
      const Tied t = tie("a cut while the catch holds the eye", smooth_300, [&](Game &g, auto keep) {
        g.pose(1, 2, 0, .2f, 1.45f); // the replay learns Bodycam's time constant from the log: a dip of 5 cm first
        for (int i = 0; i < 190; ++i) { g.hip(); g.frame(fast); keep(); }
        g.pose(1, 2, 0, .2f);
        for (int i = 0; i < 190; ++i) { g.hip(); g.frame(fast); keep(); }
        g.pose(1, 2, 0, .2f, 1.22f); g.hip(); g.frame(fast); keep();
        for (int i = 0; i < 4; ++i) { g.hip(); g.frame(fast); keep(); }
        g.pose(1, 2, 0, .2f, .82f); g.hip(); g.frame(fast); keep();
        for (int i = 0; i < 144; ++i) { g.hip(); g.frame(fast); keep(); }
      });
      CHECK(t.ran && t.taken && t.plain < 1e-3f && t.event < 1e-3f);
    }
    for (int rate = 0; rate < 2; ++rate) {
      const double dt = rate ? 1000.0 / 60 : 1000.0 / 30;
      char name[96]; std::snprintf(name, sizeof name, "a get-up, %g frames a second", 1000 / dt);
      const Tied t = tie(name, smooth_300, [&](Game &g, auto keep) {
        g.pose(1, 2, 0, .2f, .95f); // the dip the replay learns Bodycam's time constant from
        for (int i = 0; i < static_cast<int>(1300 / dt); ++i) { g.hip(); g.frame(dt); keep(); }
        g.pose(1, 2, 0, .2f, 1.0f);
        for (int i = 0; i < static_cast<int>(1300 / dt); ++i) { g.hip(); g.frame(dt); keep(); }
        double ms = 0;
        for (int i = 0; i < static_cast<int>(1500 / dt); ++i) {
          ms += dt; const float rise = static_cast<float>(std::fmin(.8, std::fmax(0.0, (ms - dt) / 1000 * 5)));
          g.pose(1, 2, 0, .2f, 1.0f + rise); g.s.head[0] += .30f; g.hip(); g.frame(dt); keep();
        }
      });
      CHECK(t.ran && t.taken && t.plain < 1e-3f && t.event < 1e-3f);
    }
    {
      const double dt = 1000.0 / 30;
      const Tied t = tie("a head running in jerks of 0.22 m", Setting{true, 180, true}, [&](Game &g, auto keep) {
        float h = 1.5f;
        for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
        for (int i = 0; i < 24; ++i) { if (i % 2 == 0) h += i < 12 ? -.22f : .22f; g.pose(1, 2, 0, .2f, h); g.hip(); g.frame(dt); keep(); }
        for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
      });
      CHECK(t.ran && t.taken && t.plain < 1e-3f && t.event < 1e-3f);
    }
    // ---- Round 61: a body root snapped alone under a dive (Bodycam soak 72-C, 23:41:33.554; tests/reference/soak-72-root-snap.h).
    // The smooth eye on, Bodycam at 300 ms (0.10 m), 30 frames a second. The body gathers way down a slope to 0.22 m
    // a frame forwards and 0.13 m down (7.7 m/s), the head with the root; then the root drops 0.86 m in one frame by
    // itself and goes on from there, the head going on as it went. THE CUT took that for a pose cut (the head 0.86 m
    // against the root from rest against it, 0.26 m in the world) and kept the eye against the root: 0.86 m with it in
    // one frame; and the damping, low-passing the head against the root, went with it by its 0.10 m limit. Now the eye
    // goes on with the head, and the replay is the helper's. ----
    {
      const double dt = 1000.0 / 30; static Run snapped; int at = 0;
      auto script = [&](Game &g, auto keep) {
        g.pose(1, 2, 0, .2f, 1.45f); // the replay learns Bodycam's time constant from the log: a dip of 5 cm first
        for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
        g.pose(1, 2, 0, .2f);
        for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
        float y = 2, z = 0, drop = 0;
        for (int i = 1; i <= 60; ++i) {
          const float share = std::fmin(1.0f, static_cast<float>(i) / 30);
          y += .22f * share; z -= .13f * share;
          if (i == 40) { drop = .86f; at = snapped.n + 1; }
          g.pose(1, y, z - drop, .2f, 1.5f + drop); g.hip(); g.frame(dt); keep();
        }
      };
      const Tied t = tie("a root snapped alone under a dive", smooth_300, script);
      play(snapped, smooth_300, true, script);
      float most = 0, step = 0;
      for (int i = at - 1; i <= at + 6; ++i) most = std::fmax(most, world_change(snapped, i));
      { float d[3]; for (int k = 0; k < 3; ++k) d[k] = snapped.eye[at - 1][k] - snapped.eye[at - 2][k]; step = length3(d); }
      bool cut = false; for (int i = 0; i < snapped.n; ++i) cut = cut || (snapped.row_known[i] && (snapped.row[i].what & TFP_CAMERA_TRACE_CUT));
      std::printf("  a root snapped 0.86 m alone under a dive: the drawn eye's step %.4f m in the frame (the head's 0.255), its step change at most %.4f m; %s\n",
                  static_cast<double>(step), static_cast<double>(most), cut ? "taken as a cut" : "no cut");
      CHECK(!cut);
      CHECK(most < .02f);
      CHECK(t.ran && t.plain < 1e-3f && t.event < 1e-3f);
    }
    // ---- Round 62: THE FULL DAMPING in a dive (Bodycam soak 74-C, 03:10:28.768, a dive backwards; tests/reference/
    // soak-74-dive-back.h). The smooth eye on, Bodycam at 180 ms (0.10 m), 30 frames a second, the root still. The head
    // runs 2 m/s against the root for 400 ms (the damping's lag at its limit), drops 0.5 m at 7.5 m/s and stops dead.
    // Without the dive told the landing is the damping's at its limit (THE FULL DAMPING keeps the catch off); with the
    // dive told (tfp_camera_set_dive, the binder's word, in Bodycam too) THE CATCH takes it: the drawn eye's step change
    // comes down from the head's own (0.24 m) to the catch's bound, it is back on the head's eye at the end, and the
    // replay (replay_filter.c "event", the rows' dive) is the helper's. ----
    {
      const double dt = 1000.0 / 30; static Run told, plain; int from = 0;
      auto script = [&](bool dive) {
        return [&, dive](Game &g, auto keep) {
          g.pose(1, 2, 0, .2f, 1.45f); // the replay learns Bodycam's time constant from the log: a dip of 5 cm first
          for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
          g.pose(1, 2, 0, .2f);
          for (int i = 0; i < 40; ++i) { g.hip(); g.frame(dt); keep(); }
          tfp_camera_set_dive(dive); from = (dive ? told : plain).n;
          double ms = 0;
          for (int i = 0; i < 36; ++i) {
            ms += dt;
            const double fall = ms < 400 ? 0 : ms < 400 + 500 / 7.5 ? (ms - 400) * 7.5 / 1000 : .5;
            g.pose(1, 2, 0, .2f, 1.5f - static_cast<float>(fall)); g.s.head[0] += static_cast<float>(std::fmin(ms, 400 + 500 / 7.5) * 2 / 1000);
            g.hip(); g.frame(dt); keep();
          }
          tfp_camera_set_dive(false);
        };
      };
      play(plain, Setting{true, 180, true}, true, script(false));
      play(told, Setting{true, 180, true}, true, script(true));
      float worst_plain = 0, worst_told = 0;
      for (int i = from + 2; i < told.n; ++i) { worst_plain = std::fmax(worst_plain, world_change(plain, i)); worst_told = std::fmax(worst_told, world_change(told, i)); }
      std::printf("  a dive's landing under a damping at its limit (Bodycam 180 ms, 30 frames a second): the drawn eye's step change %.4f m, the dive told %.4f m; "
                  "at the end %.4f m from the head's eye\n", static_cast<double>(worst_plain), static_cast<double>(worst_told), static_cast<double>(head_eye_off(told, told.n - 1)));
      CHECK(worst_plain > .2f);
      CHECK(worst_told < .07f && head_eye_off(told, told.n - 1) < .005f);
      const Tied t = tie("a dive's landing, the dive told", Setting{true, 180, true}, script(true));
      CHECK(t.ran && t.taken && t.plain < 1e-3f && t.event < 1e-3f);
    }
  }

  std::printf("camera catch helper: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
