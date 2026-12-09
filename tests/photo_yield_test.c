/* Round 2 of the Photo Mode camera handshake: the per-tick paths of src/mod_view.c that run outside the runtime's gate
 * (src/photo_yield.h): the field-of-view lock (fov_lock_tick), the camera lock (lock_note, once a second) and the arm
 * drive with the private arm rig (arms_tick, private_arms_tick). Each stands aside on the first tick the flag reads 1
 * and comes back on the first tick it reads 0, ticks as src/mod_view.c runs them (16 ms apart, the view's frames
 * counted while the runtime presents it). No Windows. */
#include "photo_yield.h"
#include <stdio.h>
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

typedef struct Tick { bool fov_view, camera_lock, camera_lock_set, first_person; } Tick;
static uint64_t shown_at;
static TfpPhotoYieldNote note;
static bool lock_now = true; /* what tfp_camera_set_lock was last given */
/* one tick in mod_view.c's order: the flag first, then fov_lock_tick, lock_note, arms_tick */
static Tick tick(uint64_t now, bool photo, bool presented_before) {
  Tick t = {0};
  if (presented_before) shown_at = now - 8; /* a frame of the view since the last tick */
  t.fov_view = tfp_photo_yield_fov_view(shown_at, now, true, photo);
  if (tfp_photo_yield_note_due(&note, now, photo)) lock_now = tfp_photo_yield_camera_lock(true, true, photo), t.camera_lock_set = true;
  t.camera_lock = lock_now;
  t.first_person = tfp_photo_yield_first_person(true, photo);
  return t;
}

int main(void) {
  uint64_t now = 100000;
  bool presented = true;
  for (int i = 0; i < 70; i++, now += 16) { /* first person on: everything held, the camera lock set once a second */
    const Tick t = tick(now, false, presented);
    CHECK(t.fov_view && t.camera_lock && t.first_person);
  }
  /* P: the flag reads 1. The view was presented up to the tick before (the runtime stops it in this tick's update). */
  Tick t = tick(now, true, presented);
  now += 16;
  CHECK(!t.fov_view);        /* not up to 250 ms later: this tick */
  CHECK(t.camera_lock_set && !t.camera_lock); /* not at the next once-a-second note: this tick */
  CHECK(!t.first_person);    /* the arm drive and the private arms stand aside this tick */
  presented = false;
  for (int i = 0; i < 200; i++, now += 16) { /* Photo Mode open for 3.2 s */
    t = tick(now, true, presented);
    CHECK(!t.fov_view && !t.camera_lock && !t.first_person);
  }
  /* Photo Mode closed: 0. The runtime presents the view again from this tick's update; everything comes back. */
  t = tick(now, false, presented);
  now += 16;
  CHECK(t.camera_lock_set && t.camera_lock && t.first_person);
  presented = true;
  t = tick(now, false, presented);
  now += 16;
  CHECK(t.fov_view && t.camera_lock && t.first_person); /* the FOV lock with the first frame shown */
  /* a flip inside one second sets the lock again at once, both ways */
  t = tick(now, true, presented); now += 16;
  CHECK(t.camera_lock_set && !t.camera_lock);
  t = tick(now, false, false); now += 16;
  CHECK(t.camera_lock_set && t.camera_lock);
  /* off stays off: the controller disabled or the lock not wanted is not turned on by the flag's end */
  CHECK(!tfp_photo_yield_first_person(false, false) && !tfp_photo_yield_camera_lock(false, true, false) &&
        !tfp_photo_yield_camera_lock(true, false, false) && !tfp_photo_yield_fov_view(now - 8, now, false, false));
  CHECK(!tfp_photo_yield_fov_view(0, now, true, false)); /* never shown */
  CHECK(!tfp_photo_yield_fov_view(now - 300, now, true, false)); /* the 250 ms of before, without Photo Mode */
  printf("photo yield: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
