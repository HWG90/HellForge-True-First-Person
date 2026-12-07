/* The primary world render hook of the arm drive, and the drive's Windows host. See render_slot.c.
 * Call tfp_win_setup (wire_win.h) first. */
#ifndef TFP_RENDER_SLOT_H
#define TFP_RENDER_SLOT_H
#include "wire_win.h"

/* Once: the HellForge API (for reads of code as it is now, beside the reads from before any hook), and the
 * arm drive's host (tfp_arm_drive_set_host). */
void tfp_render_slot_setup(const HfApi *api);
/* Update the sleeve before the scene queues skin matrices. */
void tfp_render_slot_set_return_collar_scene(void (*apply)(uint64_t world));
/* Optional game-thread observer at preparation and draw. Returns the
 * approved local body reference for a scoped exit, or zero. */
void tfp_render_slot_set_visibility_probe(uint32_t (*probe)(uint64_t world, bool prepare));
void tfp_render_slot_set_visibility_restore(void (*restore)(void), bool (*pending)(void));
/* Optional observer of the game thread's primary world-render arguments,
 * after the arm drive has prepared the draw. */
void tfp_render_slot_set_camera_probe(void (*probe)(uint64_t world, uint64_t camera));
void tfp_render_slot_set_camera_entry_enabled(bool on);
const char *tfp_render_slot_start_render_camera(HfMod *mod);
bool tfp_render_slot_render_camera_hooked(void);
void tfp_render_slot_render_camera_totals(unsigned out[6]);
void tfp_render_slot_camera_entry_totals(unsigned *held, unsigned *restored);
void tfp_render_slot_swap_exit_totals(unsigned *held, unsigned *restored);
/* The contract of build 25480438, reads only: the two images, the primary draw's call bytes, the world
 * renderer's entry, the engine's root and application table, and what the slot holds. NULL: it holds the
 * renderer or this mod's hook, and the hook may go in. Otherwise one line saying what differs. */
const char *tfp_render_slot_contract(void);
/* Game thread. Checks the contract, then swaps the slot from the renderer to this mod's hook with one
 * compare-and-swap. NULL: the hook is in (or was already). Otherwise why not; nothing was written. */
const char *tfp_render_slot_install(void);
/* Puts the renderer back if the slot still holds this mod's hook; a value another mod put there since is
 * left alone. true: this mod's hook is not in the slot any more. */
bool tfp_render_slot_remove(void);
bool tfp_render_slot_installed(void);
/* Session end and live replace, as tfp_win_restore_slots: one compare-and-swap, nothing else. 1: put back. */
unsigned tfp_render_slot_restore(void);
/* Every tick of the mod: which thread the game thread is, and when it last ran. The hook acts only on that
 * thread, within half a second of a tick. */
void tfp_render_slot_tick(void);
const char *tfp_render_slot_carry_trial(bool active);
bool tfp_render_slot_carry_hooked(void);
void tfp_render_slot_carry_counts(uint32_t *applied, uint32_t *refused);
/* No call is inside the hook now (a call stays inside for a whole world render). */
bool tfp_render_slot_idle(void);
/* The arm drive's time inside the primary draw since the last call (game thread). */
void tfp_render_slot_cost(uint64_t *frames, double *mean_us, double *max_us);
/* Round 71, since the last call (and cleared): primary draws on the game thread, of them those an earlier chosen write
 * point did not run before (the frame shows the game's own pose), the chosen point's calls refused (not the game thread,
 * inside another call, the slot not ours), primary draws off the game thread. */
/* Round 72, since the last call (and cleared; game thread): the mean and largest time in microseconds from after
 * update_animations to before update_scene, from there to before the render preparation, from there to the primary draw's
 * entry, and the draw itself (its entry to its return); a mean of -1: no such pair (the earlier slots are only in with
 * arm_points.txt; with the default only the last two). */
void tfp_render_slot_timing(double mean_us[4], double max_us[4]);
void tfp_render_slot_misses(uint64_t *draws, uint64_t *missed, uint64_t *refused, uint64_t *off_thread);
/* calls: every call through the slot; first_thread / first_return: of the first primary draw seen. */
const TfpWinHook *tfp_render_slot_hook(void);
/* Round 69 (src/write_point.h): where the arm drive writes. Each earlier point is the game's own call of an engine table
 * slot in the same frame (render_slot.c); the wanted slots (a mask of 1 << (TFP_WRITE_POINT_* - 1)) go in and out with
 * the draw's, all or none. Call tfp_render_slot_want_points before the hook goes in. */
void tfp_render_slot_want_points(unsigned mask);
void tfp_render_slot_set_point(unsigned point);
/* Round 73 lever (the feel build's reach_try.txt wait_us=N, a test only): before the drive writes at the render preparation the
 * game thread waits N microseconds (at most 5000), to see whether the flicker is work of other threads still in flight there.
 * 0: no wait (the default). */
void tfp_render_slot_set_wait_us(unsigned us);
unsigned tfp_render_slot_point(void);
/* Round 74 (src/rig_hook.h): the code hook on the first-person rig's update (game+0x127a420), for TFP_WRITE_POINT_RIG. Wanted
 * before the render hook goes in (set_mod first: HellForge's hook is per mod); it goes in with the draw's slot, all or none,
 * after its pins (read_code) matched, and only forwards while the render hook is out. Once placed it stays for the session:
 * HellForge's unhook of it broke the function's entry in the game (round 74, session 1), so it is never taken out and a live
 * unload is refused while tfp_render_slot_rig_hooked. */
void tfp_render_slot_set_mod(HfMod *mod);
/* Round 74 (src/skin_patch.h): the code hook on the skin matrix copy (exe+0x4f20b0), wanted before the render hook goes in; it
 * goes in with it (all or none) and stays for the session like the rig hook. set_skin_meshes (game thread, every frame before
 * update_scene): the world arrays of the reach's meshes (the rig and its arm units), whose messages are recorded; n 0 stops the
 * records. The counts since the last call: messages recorded on the workers and on the game thread, game messages given the
 * reach's matrices, and those left (no reach message of the same mesh in the frame). */
void tfp_render_slot_want_skin(bool on);
bool tfp_render_slot_skin_hooked(void);
void tfp_render_slot_set_skin_meshes(const uint64_t *worlds, unsigned n);
/* Round 82: the recorded meshes' worker messages are refilled (round 75's patch) only while this is on (the default). */
void tfp_render_slot_set_skin_patch(bool on);
void tfp_render_slot_skin_counts(uint64_t *worker, uint64_t *game, uint64_t *patched, uint64_t *unmatched);
/* Round 75: the last frame's comparison of a worker message with the game thread's (empty: none yet). */
const char *tfp_render_slot_skin_sample(void);
/* Round 81 (reach_try.txt skin=all): the put-back's own messages (after the draw, into the next frame's pool) refilled with the
 * reach's matrices as drawn; the counts since the last call (refilled, left). */
void tfp_render_slot_set_skin_all(bool on);
void tfp_render_slot_skin_after_counts(uint64_t *patched, uint64_t *left);
/* Round 81 probe (with the skin records): of this frame's workers' messages, since the last call: [0] in the world's current
 * pool when the reach is written, [1] in another (an earlier) pool, [2] their queue already read by the render side then, [3]
 * read once the draw has returned, [4] a queue not readable. */
void tfp_render_slot_skin_probe(uint64_t out[5]);
/* Round 81 apply probe (reach_try.txt probe=apply; the hook goes in with the skin hook): the render side's queue applier read
 * before each queue is applied; the line since the last call (NULL: nothing seen). */
void tfp_render_slot_set_apply_probe(bool on);
void tfp_render_slot_want_apply(bool on); /* before the render hook goes in: the probe's hook (the lever only) */
/* Round 81 (reach_try.txt skin=early): the workers' messages of the reach's meshes refilled as the copy appends them, from the
 * last frame's reach relative to the rig's node 7 (src/skin_patch.h tfp_skin_early_keep / _refill); the counts since the last
 * call: refilled, left (no kept frame matched), nodes kept at the writes. */
void tfp_render_slot_set_skin_early(bool on);
void tfp_render_slot_set_skin_late(bool on); /* round 81: the round 75 refill at the write (skin=on / skin=all), a lever only */
void tfp_render_slot_skin_early_counts(uint64_t *patched, uint64_t *left, uint64_t *kept);
void tfp_render_slot_set_skin_carry_guard(bool on);
void tfp_render_slot_skin_carry_counts(uint64_t *matched, uint64_t *rejected, uint64_t *stale, uint64_t *scenes, uint64_t *ready);
uint64_t tfp_render_slot_skin_body_count(void);
const char *tfp_render_slot_apply_line(void);
/* Round 81's check (src/write_point.h tfp_write_point_sync; game thread, between frames): the extra slots wanted from now on
 * (a mask as tfp_render_slot_want_points) and whether the skin hook is; while the render hook is in, slots go in and out and
 * the skin hook goes in at once (it never comes out). NULL, or why something did not go in. points_in: the slots in now. */
const char *tfp_render_slot_sync(unsigned mask, bool skin);
unsigned tfp_render_slot_points_in(void);
/* Round 81's check (src/hook_cost.h), the Cost line's parts for the second since the last call (tick): the skin copy hook's
 * time on the workers and the game thread (frames: the primary draws of that second), and the frame times. */
void tfp_render_slot_hook_cost_line(char *out, size_t size, uint64_t frames);
void tfp_render_slot_frame_line(char *out, size_t size);
void tfp_render_slot_want_rig(bool on);
bool tfp_render_slot_rig_hooked(void);
#endif
