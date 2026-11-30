/* src/camera_traversal.h (round 24): what the continuity and the eye damping are told in a clamber or a vault. */
#include "camera_traversal.h"
#include "camera_continuity.h"
#include "camera_uphill.h"
#include <stdio.h>
#include "reference/hard-vault-landings.h"
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static void vault_recovery(double frame_ms) {
  const float step = (float)(frame_ms/1000.0);
  TfpVaultRecovery motion = {0};
  double tick = 1000;
  float root[3] = {0}, eye[3] = {0, 0, 1.5f};
  CHECK(!tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));
  const double vault_end = tick+240;
  while (tick < vault_end) {
    tick += frame_ms;
    eye[0] = root[0];
    root[0] += step;
    root[2] += 2*step;
    eye[2] += 2*step;
    CHECK(!tfp_vault_recovery_step(&motion, true, 0x20, root, eye, tick, 250));
  }

  tick += frame_ms;
  eye[0] = root[0];
  root[0] += step;
  eye[2] += 2*step;
  CHECK(tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));

  TfpVaultRecovery trial = motion;
  tick += frame_ms;
  eye[0] = root[0];
  root[0] += step;
  eye[2] += 2*step;
  CHECK(!tfp_vault_recovery_step(&trial, false, 0, root, eye, tick, 250)); /* camera or aim changed */
  trial = motion;
  CHECK(!tfp_vault_recovery_step(&trial, true, 2, root, eye, tick, 250)); /* another action took over */
  trial = motion;
  CHECK(!tfp_vault_recovery_step(&trial, true, 0, root, eye, tick+120, 250)); /* no continuous frames */

  trial = motion;
  eye[2] += .4f;
  CHECK(!tfp_vault_recovery_step(&trial, true, 0, root, eye, tick, 250)); /* a rig jump still receives full correction */
  eye[2] -= .4f;
  trial = motion;
  eye[0] += .08f;
  CHECK(!tfp_vault_recovery_step(&trial, true, 0, root, eye, tick, 250)); /* eye left the horizontal path */
  eye[0] -= .08f;
  trial = motion;
  root[2] -= .4f;
  CHECK(!tfp_vault_recovery_step(&trial, true, 0, root, eye, tick, 250)); /* the root fell */
  root[2] += .4f;
  CHECK(tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));
  CHECK(!trial.rising_vault);

  const double recover_until = motion.last_vault+TFP_VAULT_RECOVERY_MS;
  do {
    tick += frame_ms;
    eye[0] = root[0];
    root[0] += step;
    eye[2] += 2*step;
    CHECK(tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250) == (tick <= recover_until));
    CHECK(!tfp_vault_recovery_step(&trial, true, 0, root, eye, tick, 250));
  } while (tick <= recover_until);
}

static void hard_landing(double ms) {
  const float stride = (float)(3.0*ms/1000.0);
  double tick = 1000;
  TfpVaultRecovery motion = {0};
  float root[3] = {0}, eye[3] = {0, 0, 1.5f};
  tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250);
  while (tick < 1240) {
    eye[0] = root[0]; root[0] += stride; root[2] += .04f; eye[2] += .04f;
    tick += ms;
    CHECK(!tfp_vault_recovery_step(&motion, true, 0x20, root, eye, tick, 250));
  }

  eye[0] = root[0]; root[2] -= .24f;
  tick += ms;
  CHECK(!tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));
  CHECK(motion.landed == tick && !motion.landing_confirmed);

  TfpVaultRecovery rebound = motion;
  root[2] += .03f;
  CHECK(!tfp_vault_recovery_step(&rebound, true, 0, root, eye, tick+ms, 250));
  CHECK(!rebound.landed && !rebound.had_vault);
  root[2] -= .09f; /* continuing down 0.06 m from the initial impact */

  eye[2] -= .18f;
  tick += ms;
  CHECK(!tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));
  CHECK(motion.landing_confirmed);
  for (unsigned i = 0; i < 7; ++i) {
    eye[2] -= .01f;
    tick += ms;
    const double age = tick-motion.landed;
    CHECK(tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250) == (i > 0 && age >= 45 && age <= TFP_VAULT_RECOVERY_MS));
  }
  TfpVaultRecovery brief = motion;
  CHECK(!tfp_vault_recovery_step(&brief, true, 0x20, root, eye, tick+ms, 250));
  root[2] -= .24f;
  CHECK(!tfp_vault_recovery_step(&brief, true, 0, root, eye, tick+2*ms, 250) && !brief.landed);
  root[2] += .24f;
  eye[0] += .18f; /* the eye left the body's horizontal course */
  tick += ms;
  CHECK(!tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));
  eye[0] = root[0];
  tick += ms;
  CHECK(!tfp_vault_recovery_step(&motion, true, 0, root, eye, tick, 250));
}

static void recorded_landing(const LandingFrame *frames, unsigned count, double released, bool continued) {
  const TfpContinuityTuning tuning = TFP_CONTINUITY_DEFAULT;
  TfpContinuity base = {0}, candidate = {0};
  TfpVaultRecovery recovery = {0};
  float base_peak = 0, candidate_peak = 0;
  unsigned recovered = 0;
  for (unsigned i = 0; i < count; ++i) {
    const LandingFrame *frame = &frames[i];
    float relative[3] = {0}, before[3], after[3];
    for (unsigned a = 0; a < 3; ++a) for (unsigned k = 0; k < 3; ++k)
      relative[a] += (frame->eye[k]-frame->root[k])*frame->axes[a*3+k];
    const bool reduced = tfp_vault_recovery_step(&recovery, true, frame->mask, frame->root, frame->eye, frame->ms, 250);
    base.vault_recovery = reduced && !recovery.landing_recovery;
    candidate.vault_recovery = reduced;
    const float original = tfp_continuity_step_in(&base, relative, frame->eye, frame->axes, TFP_CONTINUITY_SOURCE_NATIVE,
                                                frame->detect, false, frame->ms, 250, &tuning, before);
    const float changed = tfp_continuity_step_in(&candidate, relative, frame->eye, frame->axes, TFP_CONTINUITY_SOURCE_NATIVE,
                                               frame->detect, false, frame->ms, 250, &tuning, after);
    if (frame->ms >= released) {
      base_peak = fmaxf(base_peak, original);
      candidate_peak = fmaxf(candidate_peak, changed);
      if (recovery.landing_recovery) ++recovered;
      if (!continued) CHECK(memcmp(before, after, sizeof before) == 0);
    }
  }
  CHECK((recovered > 0) == continued);
  if (continued) CHECK(base_peak > .23f && candidate_peak < .14f);
  else CHECK(base_peak > .15f && candidate_peak == base_peak);
}

static void uphill_recovery(uint32_t mask, bool rebound, bool interrupt) {
  TfpUphillVault state = {0};
  float root[3] = {0}, want[3] = {0, 0, 1.5f}, base[3] = {0, 0, 1.5f};
  double tick = 1000;
  CHECK(tfp_uphill_step(&state, true, 0, root, want, base, tick, 250) == 0);
  for (unsigned i = 0; i < 9; ++i) {
    root[2] += .04f;
    want[2] += .04f;
    base[2] += .04f;
    CHECK(tfp_uphill_step(&state, true, mask, root, want, base, tick += 20, 250) == 0);
  }
  if (rebound) {
    root[2] -= .14f;
    CHECK(tfp_uphill_step(&state, true, 0, root, want, base, tick += 20, 250) == 0);
  }
  root[2] += .04f;
  want[2] += .35f;
  base[2] += .04f;
  const bool qualified = mask == TFP_TRAVERSAL_BIT && !rebound;
  const float first = tfp_uphill_step(&state, true, 0, root, want, base, tick += 20, 250);
  CHECK(state.started == qualified && (first > 0) == qualified);
  if (!qualified) return;

  for (unsigned i = 0; i < 6; ++i) {
    const double dt = i % 2 == 0 ? 16 : 33;
    CHECK(tfp_uphill_step(&state, true, 0, root, want, base, tick += dt, 250) > 0);
  }
  const float offset = state.offset, speed = state.speed;
  CHECK(offset > .10f);
  CHECK(tfp_uphill_step(&state, !interrupt, 0, root, want, base, tick+1, 250) == offset);
  CHECK(!state.started && state.pursuing == !interrupt && state.tick == tick && state.speed == speed);
  CHECK(tfp_uphill_step(&state, true, 0, root, want, base, tick += 20, 250) > .09f);
  CHECK(state.pursuing == !interrupt);
  for (unsigned i = 0; i < 60; ++i) {
    const double dt = i == 1 ? 96 : 20;
    const float previous = state.offset;
    const float next = tfp_uphill_step(&state, true, 0, root, want, base, tick += dt, 250);
    CHECK(fabsf(next-previous) <= .0017f*(float)dt && !state.started);
  }
  CHECK(state.offset == 0 && state.speed == 0 && !state.pursuing);
  tfp_uphill_reset(&state);
  CHECK(!state.known && state.offset == 0);
}

static void uphill_prime(bool confirm) {
  TfpUphillVault state = {0};
  float root[3] = {0}, eye[3] = {0, 0, 1.5f};
  double tick = 1000;
  CHECK(tfp_uphill_step(&state, true, 0, root, eye, eye, tick, 250) == 0);
  for (unsigned i = 0; i < 9; ++i) {
    root[2] += .04f;
    eye[2] += .04f;
    CHECK(tfp_uphill_step(&state, true, 0x20, root, eye, eye, tick += 20, 250) == 0);
  }
  for (unsigned i = 0; i < 3; ++i) {
    root[2] += .005f;
    eye[2] += .005f;
    CHECK(tfp_uphill_step(&state, true, 0, root, eye, eye, tick += 20, 250) == 0);
  }
  root[2] += .026f; eye[2] += .016f;
  float offset = tfp_uphill_step(&state, true, 0, root, eye, eye, tick += 20, 250);
  CHECK(state.primed && !state.started && offset > 0 && offset < .02f);
  CHECK(tfp_uphill_step(&state, true, 0, root, eye, eye, tick+1, 250) == offset);
  root[2] += confirm ? .06f : .005f; eye[2] += confirm ? .064f : .005f;
  (void)tfp_uphill_step(&state, true, 0, root, eye, eye, tick += 20, 250);
  CHECK(state.started == confirm && state.catch_up == confirm);
  for (unsigned i = 0; i < 55; ++i) {
    offset = tfp_uphill_step(&state, true, 0, root, eye, eye, tick += 20, 250);
    if (!confirm) CHECK(fabsf(offset) < .03f);
  }
  CHECK(state.offset == 0 && state.speed == 0 && !state.pursuing);
}

int main(void) {
  uphill_recovery(0x20, false, false);
  uphill_recovery(0x20, false, true);
  uphill_recovery(0x20, true, false);
  uphill_recovery(0x22, false, false);
  uphill_prime(true);
  uphill_prime(false);
  recorded_landing(continued_descent, sizeof continued_descent/sizeof continued_descent[0], 1934.733, true);
  recorded_landing(rebound, sizeof rebound/sizeof rebound[0], 1968.817, false);
  recorded_landing(uphill_vault, sizeof uphill_vault/sizeof uphill_vault[0], 1633.077, false);
  /* the bit: a low vault 0x20, a high clamber 0x22; a swap 2, a stim 0x40, nothing 0 are not */
  CHECK(tfp_traversal(0x20) && tfp_traversal(0x22) && !tfp_traversal(0) && !tfp_traversal(2) && !tfp_traversal(0x40));
  /* the window opens again on a change of mask, not into, out of or within a traversal */
  CHECK(tfp_traversal_mask_rearms(0, 2) && tfp_traversal_mask_rearms(2, 0x40) && !tfp_traversal_mask_rearms(2, 2));
  CHECK(!tfp_traversal_mask_rearms(0, 0x22) && !tfp_traversal_mask_rearms(0x22, 0x20) && !tfp_traversal_mask_rearms(0x20, 2) && !tfp_traversal_mask_rearms(0x20, 0));
  /* the root's motion, at 8, 16.7, 33.3 and 50 ms a frame: 6 m/s is moving; it lingers 300 ms after it stops; 0.3 m/s is not */
  static const float times[] = {8, 16.7f, 33.3f, 50};
  for (unsigned d = 0; d < 4; ++d) {
    vault_recovery(times[d]);
    hard_landing(times[d]);
    TfpRootMotion m = {0}; double tick = 1000; float z = 0; bool moving = false;
    for (int i = 0; i < 10; ++i, tick += times[d]) { const float root[3] = {0, 0, z}; moving = tfp_root_motion_step(&m, root, tick, 250); }
    CHECK(!moving);
    for (int i = 0; i < 10; ++i, tick += times[d]) { z += 6*times[d]/1000; const float root[3] = {0, 0, z}; moving = tfp_root_motion_step(&m, root, tick, 250); }
    CHECK(moving);
    const double stopped = tick-times[d];
    bool still_at = false;
    for (int i = 0; i < 40; ++i, tick += times[d]) { const float root[3] = {0, 0, z}; moving = tfp_root_motion_step(&m, root, tick, 250);
      if (tick-stopped < 300-1e-6 && !moving) still_at = true; }
    CHECK(!still_at && !moving);
    for (int i = 0; i < 20; ++i, tick += times[d]) { z += .3f*times[d]/1000; const float root[3] = {0, 0, z}; moving = tfp_root_motion_step(&m, root, tick, 250); CHECK(!moving); }
    /* a pause longer than the frame gap forgets it */
    { const float root[3] = {0, 0, z+1}; tick += 400; CHECK(!tfp_root_motion_step(&m, root, tick, 250)); }
    /* the traversal lingers 600 ms for the damping, and a pause forgets it */
    TfpTraversalWatch w = {0}; tick = 5000;
    CHECK(tfp_traversal_recent(&w, 0x20, tick, 250));
    bool gone_early = false; double t0 = tick;
    for (tick += times[d]; tick-t0 < 590; tick += times[d]) if (!tfp_traversal_recent(&w, 2, tick, 250)) gone_early = true;
    CHECK(!gone_early);
    for (; tick-t0 < 620; tick += times[d]) (void)tfp_traversal_recent(&w, 2, tick, 250);
    CHECK(!tfp_traversal_recent(&w, 2, tick, 250));
    CHECK(tfp_traversal_recent(&w, 0x22, tick, 250) && !tfp_traversal_recent(&w, 0, tick+300, 250));
  }
  /* detect: off for a head-camera frame of a traversal with the root moving, only */
  CHECK(!tfp_traversal_detect(true, true, 0x22, true) && !tfp_traversal_detect(true, true, 0x20, true));
  CHECK(tfp_traversal_detect(true, true, 0x20, false) && tfp_traversal_detect(true, false, 0x20, true) && tfp_traversal_detect(true, true, 2, true));
  CHECK(!tfp_traversal_detect(false, false, 0, false));
  CHECK(tfp_traversal_damps(true, false) && !tfp_traversal_damps(true, true) && !tfp_traversal_damps(false, false));
  printf("camera traversal: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
