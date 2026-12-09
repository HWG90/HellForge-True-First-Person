/* The camera handshake with War Journalist's HellForge port (src/photo_handshake.h): goose_photo.dll exports
 * int goose_photo_camera_wanted(void), 1 from the P press until Photo Mode has closed and given the camera back. Here
 * with a fake module loader: an absent module, a module without the export, the export answering 0 and 1 and flipping,
 * an unload and a reload (a new handle, and the same handle with the export moved), and the retry rate while nothing
 * is resolved. No Windows. */
#include "photo_handshake.h"
#include <stdio.h>
#include <string.h>
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

/* The fake loader: which module is loaded (0: none), whether it exports the function, and what the export answers. */
static int answer_a, answer_b, calls_a, calls_b;
static int export_a(void) { calls_a++; return answer_a; }
static int export_b(void) { calls_b++; return answer_b; }
typedef struct Io {
  void *module;           /* GetModuleHandleW's answer */
  TfpPhotoWantedFn proc;  /* GetProcAddress's answer for that module */
  unsigned module_calls, proc_calls, says;
  char said[8][200];
} Io;
static void *io_module(void *u) { Io *io = u; io->module_calls++; return io->module; }
static TfpPhotoWantedFn io_proc(void *u, void *module) { Io *io = u; io->proc_calls++; return module == io->module ? io->proc : NULL; }
static void io_say(void *u, const char *line) { Io *io = u; if (io->says < 8) snprintf(io->said[io->says], sizeof io->said[0], "%s", line); io->says++; }
static TfpPhotoHandshakeIo io_of(Io *io) { return (TfpPhotoHandshakeIo){io, io_module, io_proc, io_say}; }
static bool said(const Io *io, const char *part) {
  for (unsigned i = 0; i < io->says && i < 8; i++) if (strstr(io->said[i], part)) return true;
  return false;
}
static void *const MOD_A = (void *)0x180000000, *const MOD_B = (void *)0x7ff800000000;

/* Ticks of 16 ms from *now for ms milliseconds; returns how many answered wanted. */
static int run(TfpPhotoHandshake *h, Io *io, uint64_t *now, unsigned ms) {
  const TfpPhotoHandshakeIo f = io_of(io);
  int wanted = 0;
  for (unsigned t = 0; t < ms; t += 16, *now += 16) wanted += tfp_photo_handshake_poll(h, &f, *now);
  return wanted;
}

static void absent_module_is_zero_and_rate_limited(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  uint64_t now = 50000;
  CHECK(run(&h, &io, &now, 5000) == 0);
  CHECK(io.module_calls >= 5 && io.module_calls <= 6); /* about once a second, not every tick (312 ticks) */
  CHECK(io.proc_calls == 0 && io.says == 0);
  CHECK(!tfp_photo_handshake_found(&h));
}
static void module_without_export_is_zero_and_rate_limited(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  io.module = MOD_A; /* War Journalist .7: loaded, no export */
  uint64_t now = 50000;
  CHECK(run(&h, &io, &now, 5000) == 0);
  CHECK(io.module_calls >= 5 && io.module_calls <= 6 && io.proc_calls >= 5 && io.proc_calls <= 6);
  CHECK(io.says == 0);
}
static void export_zero_one_and_flips_log_edges_only(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  io.module = MOD_A, io.proc = export_a, answer_a = 0, calls_a = 0;
  uint64_t now = 50000;
  CHECK(run(&h, &io, &now, 1000) == 0);
  CHECK(tfp_photo_handshake_found(&h));
  CHECK(io.says == 1 && said(&io, "goose_photo_camera_wanted found in goose_photo.dll"));
  CHECK(calls_a >= 60); /* once found it is read every tick: the flag is an edge the camera must follow at once */
  answer_a = 1;
  const TfpPhotoHandshakeIo f = io_of(&io);
  CHECK(tfp_photo_handshake_poll(&h, &f, now) == true); /* the first tick that reads 1 answers 1 */
  now += 16;
  CHECK(io.says == 2 && said(&io, "Photo Mode wants the camera"));
  CHECK(run(&h, &io, &now, 2000) == 125);
  CHECK(io.says == 2); /* no per-tick logging */
  answer_a = 0;
  CHECK(tfp_photo_handshake_poll(&h, &f, now) == false);
  now += 16;
  CHECK(io.says == 3 && said(&io, "Photo Mode gave the camera back"));
  CHECK(run(&h, &io, &now, 2000) == 0 && io.says == 3);
  answer_a = 7; /* any answer but 0 holds the camera: pausing is the safe reading */
  CHECK(tfp_photo_handshake_poll(&h, &f, now) == true);
  now += 16;
  CHECK(io.says == 4);
}
static void unload_while_wanted_drops_to_zero_and_never_calls_stale(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  io.module = MOD_A, io.proc = export_a, answer_a = 1;
  uint64_t now = 50000;
  CHECK(run(&h, &io, &now, 100) > 0);
  io.module = NULL, io.proc = NULL; /* War Journalist taken out of the running game */
  calls_a = 0;
  CHECK(run(&h, &io, &now, 3000) == 0);
  CHECK(calls_a == 0); /* the old pointer is never called once the handle is gone */
  CHECK(said(&io, "goose_photo.dll unloaded") && said(&io, "Photo Mode gave the camera back"));
  CHECK(!tfp_photo_handshake_found(&h));
}
static void reload_at_new_handle_resolves_again(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  io.module = MOD_A, io.proc = export_a, answer_a = 0;
  uint64_t now = 50000;
  run(&h, &io, &now, 100);
  io.module = MOD_B, io.proc = export_b, answer_b = 1; /* swapped between two ticks: a new handle */
  calls_a = calls_b = 0;
  const TfpPhotoHandshakeIo f = io_of(&io);
  CHECK(tfp_photo_handshake_poll(&h, &f, now) == true); /* re-resolved in the same tick, not after a retry wait */
  now += 16;
  CHECK(calls_a == 0 && calls_b == 1);
  CHECK(said(&io, "goose_photo.dll reloaded"));
}
static void reload_at_same_handle_with_moved_export(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  io.module = MOD_A, io.proc = export_a, answer_a = 0;
  uint64_t now = 50000;
  run(&h, &io, &now, 100);
  io.proc = export_b, answer_b = 1; /* a new build loaded at the same base: same handle, the export elsewhere */
  calls_a = calls_b = 0;
  const TfpPhotoHandshakeIo f = io_of(&io);
  CHECK(tfp_photo_handshake_poll(&h, &f, now) == true);
  CHECK(calls_a == 0 && calls_b == 1);
}
static void export_appears_later(void) {
  TfpPhotoHandshake h = {0};
  Io io = {0};
  uint64_t now = 50000;
  run(&h, &io, &now, 2500);
  io.module = MOD_A, io.proc = export_a, answer_a = 1; /* War Journalist .8 installed live */
  int wanted = run(&h, &io, &now, 1100);
  CHECK(wanted > 0 && tfp_photo_handshake_found(&h)); /* found within about a second */
  CHECK(said(&io, "goose_photo_camera_wanted found") && said(&io, "Photo Mode wants the camera"));
}
static void null_io_is_zero(void) {
  TfpPhotoHandshake h = {0};
  const TfpPhotoHandshakeIo none = {0};
  CHECK(!tfp_photo_handshake_poll(&h, &none, 1000));
  CHECK(!tfp_photo_handshake_poll(NULL, &none, 1000));
}

int main(void) {
  absent_module_is_zero_and_rate_limited();
  module_without_export_is_zero_and_rate_limited();
  export_zero_one_and_flips_log_edges_only();
  unload_while_wanted_drops_to_zero_and_never_calls_stale();
  reload_at_new_handle_resolves_again();
  reload_at_same_handle_with_moved_export();
  export_appears_later();
  null_io_is_zero();
  printf("photo handshake: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
