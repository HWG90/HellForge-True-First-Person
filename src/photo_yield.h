/* Round 2 of the Photo Mode camera handshake (src/photo_handshake.h): the per-tick paths of src/mod_view.c that run
 * outside the runtime's gate, so that compat:foreign() alone does not stop them. While Photo Mode has the camera each
 * stands aside on the first tick the flag reads 1 and comes back on the first tick it reads 0:
 *   fov_lock_tick       the field-of-view lock: before, it kept locking up to 250 ms after the view stopped showing
 *   lock_note           the camera lock: set once a second before; the flag's edge makes it due at once
 *   arms_tick, private_arms_tick   the arm drive, the game-IK target, the crouch preparation, the swap clearance and the
 *                       private arm rig: "first person on" is the controller enabled and no Photo Mode
 * The flag is polled at the top of the tick, before these run. Header only, no Windows: tests/photo_yield_test.c. */
#ifndef TFP_PHOTO_YIELD_H
#define TFP_PHOTO_YIELD_H
#include <stdbool.h>
#include <stdint.h>

#define TFP_PHOTO_YIELD_FOV_MS 250u   /* fov_lock_tick: the view counts as shown this long after its last frame */
#define TFP_PHOTO_YIELD_NOTE_MS 1000u /* lock_note's cadence */

/* arms_tick, private_arms_tick: first person on, for everything they drive */
static inline bool tfp_photo_yield_first_person(bool controller_enabled, bool photo) { return controller_enabled && !photo; }
/* fov_lock_tick: the view is being shown (shown_at: the tick its frame count last moved; 0: never) */
static inline bool tfp_photo_yield_fov_view(uint64_t shown_at, uint64_t now_ms, bool lock_wanted, bool photo) {
  return !photo && lock_wanted && shown_at && now_ms - shown_at < TFP_PHOTO_YIELD_FOV_MS;
}
/* lock_note: the camera lock's on/off as tfp_camera_set_lock takes it */
static inline bool tfp_photo_yield_camera_lock(bool lock_wanted, bool lock_option, bool photo) { return !photo && lock_wanted && lock_option; }
/* lock_note's once-a-second gate, due at once on a change of the flag (either way). Zero-initialised to start. */
typedef struct TfpPhotoYieldNote { uint64_t next; bool photo; } TfpPhotoYieldNote;
static inline bool tfp_photo_yield_note_due(TfpPhotoYieldNote *n, uint64_t now_ms, bool photo) {
  const bool edge = photo != n->photo;
  n->photo = photo;
  if (!edge && now_ms < n->next) return false;
  n->next = now_ms + TFP_PHOTO_YIELD_NOTE_MS;
  return true;
}
#endif
