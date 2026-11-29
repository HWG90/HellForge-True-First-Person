/* Round 74 probe (feel build, a test file only): who reads and writes the first-person arm's pose, and when in the frame
 * (docs/design/specs/2026-11-29-foregrip-direct.md, "Round 74").
 *
 * copy_watch.txt in the user's folder (beside locked_view.json), read once a second: when its text changes to something not
 * empty, and the left arm's reach has its units (the rig's hand node and the glove unit's bone on it), the x86 debug
 * registers DR0 and DR1 of every thread of the game are set for one second to watch 8 bytes each (read or write): the rig's
 * hand node world matrix's translation and the glove bone's. A vectored handler records each hit (thread, instruction
 * after the access, which register, the time) and the game thread records the frame's points (the render hook's slots and
 * the rig hook, src/render_slot.c); then the registers are cleared again on every thread where they still hold this
 * watch's values, and both lists go to copy_watch.tsv beside it, with a summary in the log.
 *
 * Threads whose DR7 already enables DR0 or DR1 (a debugger, another tool) are left alone and counted. The handler swallows
 * only single-step exceptions while the watch is set and for five seconds after (DR6 says which register fired); it is
 * taken out when the build is unloaded. */
#ifndef TFP_COPY_WATCH_H
#define TFP_COPY_WATCH_H
#include <stdbool.h>
#include <stdint.h>

/* DR7 for slots 0..n-1 (n <= 4): local enable, read-or-write (RW 11), 8 bytes (LEN 10). Pure: tests/copy_watch_test.c. */
static inline uint64_t tfp_copy_watch_dr7(unsigned n) {
  uint64_t v = 0;
  for (unsigned i = 0; i < n && i < 4; i++) v |= (UINT64_C(1) << (2 * i)) | (UINT64_C(0xB) << (16 + 4 * i)); /* RW=11 LEN=10: 0b1011 */
  return v;
}
/* The bits of DR7 a watch of n slots needs free (enables, both local and global, and the slots' RW/LEN fields). */
static inline uint64_t tfp_copy_watch_dr7_mask(unsigned n) {
  uint64_t v = 0;
  for (unsigned i = 0; i < n && i < 4; i++) v |= (UINT64_C(3) << (2 * i)) | (UINT64_C(0xF) << (16 + 4 * i));
  return v;
}
/* DR7 with this watch's slots taken out (the other slots and bits kept). */
static inline uint64_t tfp_copy_watch_dr7_clear(uint64_t dr7, unsigned n) { return dr7 & ~tfp_copy_watch_dr7_mask(n); }
/* true: the slots this watch needs are free in dr7 */
static inline bool tfp_copy_watch_free(uint64_t dr7, unsigned n) { return !(dr7 & tfp_copy_watch_dr7_mask(n)); }

/* The frame's points the game thread records (render_slot.c), and the rig hook's. */
enum { TFP_CW_ANIM_RETURN = 1, TFP_CW_SCENE, TFP_CW_RIG_ENTRY, TFP_CW_RIG_RETURN, TFP_CW_END_ENTRY, TFP_CW_END_RETURN, TFP_CW_PREPARE, TFP_CW_DRAW,
       TFP_CW_DRAW_RETURN, TFP_CW_WRITE, TFP_CW_PUT_BACK };

#ifdef _WIN32
/* Game thread. Arms the watch on addresses[0..n-1] (n 1 or 2, each 8-aligned) for `ms` milliseconds; NULL: armed, else why not. */
const char *tfp_copy_watch_arm(const uint64_t *addresses, unsigned n, unsigned ms);
/* Game thread, every tick: once the time is up, clears the registers and writes the lists (path: copy_watch.tsv). Returns a
 * summary line once (then NULL). */
const char *tfp_copy_watch_tick(const char *path);
bool tfp_copy_watch_active(void);
/* Any thread: a point of the frame (cheap; recorded only while armed, only on the thread that armed). */
void tfp_copy_watch_point(int code);
/* Unload: clears the registers on every thread (if still set) and takes the handler out. */
void tfp_copy_watch_end(void);
#endif
#endif
