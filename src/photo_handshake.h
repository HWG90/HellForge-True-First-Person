/* The camera handshake with War Journalist's HellForge port (goose.photo-mode, goose_photo.dll). Agreed with that port:
 *   __declspec(dllexport) int goose_photo_camera_wanted(void);
 * answers 1 from the P press (an open still pending included) until Photo Mode has closed and given the camera back,
 * else 0; lock-free, callable from any thread. While it answers anything but 0 this mod treats Photo Mode as owning the
 * camera, exactly as it treats the Goose Overlay Host's look capture: its hotkeys are off and the runtime's compat
 * answer is "foreign", so the camera, FOV, blur, near, head and movement policies stop (src/wire_rt.c,
 * tfp_wire_set_photo_camera); at 0 they run again.
 *
 * Resolving: GetModuleHandleW(L"goose_photo.dll") and GetProcAddress, through the caller's io. While nothing is
 * resolved (no module, or a module without the export, as War Journalist 1.4.0-hellforge.7 and older) the lookup is
 * tried at most once in TFP_PHOTO_RETRY_MS, never every tick; that answers 0. Once found, both lookups are made every
 * tick before the call (two read-only loader lookups): a module taken out of the running game is seen before its old
 * pointer could be called, and a new build loaded at the same base, whose export may sit elsewhere, is called at its
 * own address. A handle that changed is resolved again in the same tick; a handle that is gone answers 0 and goes back
 * to the slow retry.
 *
 * Logging: one line through io->say when the export is first found (and found again after an unload), when the module
 * goes or comes back, and when the flag changes. Nothing per tick.
 *
 * Header only, no Windows: src/mod_view.c binds the loader, tests/photo_handshake_test.c a fake one. */
#ifndef TFP_PHOTO_HANDSHAKE_H
#define TFP_PHOTO_HANDSHAKE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define TFP_PHOTO_DLL "goose_photo.dll"
#define TFP_PHOTO_EXPORT "goose_photo_camera_wanted"
#define TFP_PHOTO_RETRY_MS 1000u

typedef int (*TfpPhotoWantedFn)(void);

typedef struct TfpPhotoHandshakeIo {
  void *user;
  void *(*module)(void *user);                            /* GetModuleHandleW(L"goose_photo.dll"); NULL: not loaded */
  TfpPhotoWantedFn (*proc)(void *user, void *module);    /* GetProcAddress(module, "goose_photo_camera_wanted") */
  void (*say)(void *user, const char *line);              /* one log line; may be NULL */
} TfpPhotoHandshakeIo;

typedef struct TfpPhotoHandshake {
  void *module;         /* the handle the export was found in; NULL: unresolved */
  bool resolved;
  bool tried;           /* a slow-retry lookup was made at next_try - TFP_PHOTO_RETRY_MS */
  uint64_t next_try;
  bool wanted;          /* the flag's last answer, for the edge lines */
  bool ever_found;
  unsigned found, losses, flips;
} TfpPhotoHandshake;

static inline void tfp_photo_handshake_say(const TfpPhotoHandshakeIo *io, const char *line) {
  if (io && io->say) io->say(io->user, line);
}
static inline bool tfp_photo_handshake_found(const TfpPhotoHandshake *h) { return h && h->resolved; }

/* Once a tick (or more often; the clock is the caller's, in ms). Returns true while Photo Mode wants the camera. */
static inline bool tfp_photo_handshake_poll(TfpPhotoHandshake *h, const TfpPhotoHandshakeIo *io, uint64_t now_ms) {
  if (!h) return false;
  if (!io || !io->module || !io->proc) return h->wanted = false;
  char line[220];
  TfpPhotoWantedFn fn = NULL;
  if (h->resolved) {
    void *module = io->module(io->user);
    if (module && module == h->module) fn = io->proc(io->user, module);
    else if (module) { /* a new handle: the module was swapped between two ticks; resolve it now */
      fn = io->proc(io->user, module);
      snprintf(line, sizeof line, "Photo Mode handshake: " TFP_PHOTO_DLL " reloaded at a new handle; %s",
               fn ? TFP_PHOTO_EXPORT " found again" : "it has no " TFP_PHOTO_EXPORT " export (the camera stays first person's)");
      tfp_photo_handshake_say(io, line);
      h->module = module;
    } else {
      tfp_photo_handshake_say(io, "Photo Mode handshake: " TFP_PHOTO_DLL " unloaded; the camera flag reads 0 until it is back");
    }
    if (!fn) { /* gone, or no export any more: back to the slow retry, and never the old pointer */
      h->resolved = false, h->module = NULL, h->losses++;
      h->tried = true, h->next_try = now_ms + TFP_PHOTO_RETRY_MS;
    }
  } else if (!h->tried || now_ms >= h->next_try) {
    h->tried = true, h->next_try = now_ms + TFP_PHOTO_RETRY_MS;
    void *module = io->module(io->user);
    fn = module ? io->proc(io->user, module) : NULL;
    if (fn) {
      h->resolved = true, h->module = module, h->found++;
      snprintf(line, sizeof line, "Photo Mode handshake: " TFP_PHOTO_EXPORT " found in " TFP_PHOTO_DLL " (%p)%s: while it answers 1 first "
               "person pauses and leaves the camera to Photo Mode", module, h->ever_found ? " again" : "");
      tfp_photo_handshake_say(io, line);
      h->ever_found = true;
    }
  }
  const bool wanted = fn ? fn() != 0 : false;
  if (wanted != h->wanted) {
    h->flips++;
    tfp_photo_handshake_say(io, wanted ? "Photo Mode handshake: Photo Mode wants the camera (1): first person paused, hotkeys off"
                                       : "Photo Mode handshake: Photo Mode gave the camera back (0): first person resumes");
  }
  return h->wanted = wanted;
}
#endif
