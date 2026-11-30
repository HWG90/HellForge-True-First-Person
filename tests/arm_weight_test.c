/* The arm drive's weight while aiming (src/arm_weight.h): the copy of the body's arms gives way to the game's own aim pose. */
#include "arm_weight.h"
#include <stdio.h>
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
int main(void) {
  float w = 1;
  /* Not aiming: stays 1. */
  for (int i = 0; i < 10; ++i) w = tfp_arm_weight_step(w, false, 16);
  CHECK(w == 1);
  /* Aiming: falls to 0 in about 120 ms, never below, never a step larger than the time allows. */
  float last = w; int frames = 0;
  while (w > 0 && frames < 100) { w = tfp_arm_weight_step(w, true, 16); CHECK(w <= last && last - w <= 16.0f/120.0f + 1e-6f); last = w; ++frames; }
  CHECK(w == 0 && frames >= 7 && frames <= 9);
  /* Released: back to 1 the same way. */
  frames = 0;
  while (w < 1 && frames < 100) { w = tfp_arm_weight_step(w, false, 16); ++frames; }
  CHECK(w == 1 && frames >= 7 && frames <= 9);
  /* A long gap (a hitch, the first tick) does not overshoot; a bad value starts from the target. */
  CHECK(tfp_arm_weight_step(1, true, 5000) == 0 && tfp_arm_weight_step(0, false, 5000) == 1);
  CHECK(tfp_arm_weight_step(0.0f/0.0f, true, 16) == 0 && tfp_arm_weight_step(-3, false, 0) == 0 && tfp_arm_weight_step(7, true, 0) == 1);
  /* Who says "aiming" (tfp_arm_aiming). A motion runtime in phase ACTIVE: its action, whatever the flags say. */
  CHECK(tfp_arm_aiming(true, true, false, true, false, false) && !tfp_arm_aiming(true, false, false, true, true, true));
  CHECK(tfp_arm_aiming(true, true, true, false, false, false)); /* (active wins over holding: the runtime is the nearer witness) */
  /* Not ACTIVE and the controller holding through an action: the body's arms show, not aiming. */
  CHECK(!tfp_arm_aiming(false, true, true, true, true, true));
  /* Not ACTIVE, not holding (no running lease in the game's own aim view, or a tick whose sample was refused): the
   * player's own aim flags, never plain "not aiming". */
  CHECK(tfp_arm_aiming(false, false, false, true, true, false) && !tfp_arm_aiming(false, false, false, true, false, true));
  /* The flags cannot be read this tick: the last answer stands. */
  CHECK(tfp_arm_aiming(false, false, false, false, false, true) && !tfp_arm_aiming(false, false, false, false, true, false));
  { /* the two cases of the finding, tick by tick at 60 fps */
    float weight = 0; bool aiming = true;
    /* (a) aim held, the lease gone (full aim, the 4 s cap, F11 pressed in the game's aim view): the copy stays hidden */
    for (int i = 0; i < 120; ++i) { aiming = tfp_arm_aiming(false, false, false, true, true, aiming); weight = tfp_arm_weight_step(weight, aiming, 16); }
    CHECK(weight == 0);
    /* (b) aim held with a running lease; one tick's sample is refused, with and without readable flags: no twitch */
    for (int i = 0; i < 60; ++i) {
      const bool refused = i == 20 || i == 40;
      aiming = tfp_arm_aiming(!refused, true, false, i != 40, true, aiming); weight = tfp_arm_weight_step(weight, aiming, 16);
      CHECK(weight == 0);
    }
    /* released: the copy comes back in 120 ms */
    for (int i = 0; i < 8; ++i) { aiming = tfp_arm_aiming(false, false, false, true, false, aiming); weight = tfp_arm_weight_step(weight, aiming, 16); }
    CHECK(weight == 1);
  }
  { /* Round 78: sustained fire (tfp_arm_fire_step). The body's arms under a machine gun's fire swing 15 to 20 mm and 2 to 3
     * degrees from frame to frame (session 2 of round 78); the copy gives way to the game's own pose, which keeps its own
     * recoil (4 mm, 0.2 degrees), while the fire button is held, as it does for aiming. */
    for (int fps = 30; fps <= 144; fps += 114 - 30 + 30) { /* 30 and 144 frames a second: the same timings */
      const float dt = 1000.0f / (float)fps;
      TfpArmFire fire = {0};
      float weight = 1;
      /* A tap (a single-shot weapon, 100 ms down): never sustained, the weight never moves: the old feel bit for bit. */
      for (float t = 0; t < 100; t += dt) { CHECK(!tfp_arm_fire_step(&fire, true, dt)); weight = tfp_arm_weight_step(weight, false, dt); }
      for (float t = 0; t < 1000; t += dt) { CHECK(!tfp_arm_fire_step(&fire, false, dt)); weight = tfp_arm_weight_step(weight, false, dt); }
      CHECK(weight == 1);
      /* Taps at 6 a second (a semi-automatic weapon fired fast): still never sustained. */
      for (int shot = 0; shot < 12; ++shot) {
        for (float t = 0; t < 90; t += dt) CHECK(!tfp_arm_fire_step(&fire, true, dt));
        for (float t = 0; t < 77; t += dt) CHECK(!tfp_arm_fire_step(&fire, false, dt));
      }
      /* Held (a machine gun): sustained from TFP_ARM_FIRE_HOLD_MS; the copy is gone TFP_ARM_WEIGHT_MS after that. */
      fire = (TfpArmFire){0}, weight = 1;
      float t = 0, sustained_at = -1, hidden_at = -1;
      for (; t < 3000; t += dt) {
        const bool s = tfp_arm_fire_step(&fire, true, dt);
        weight = tfp_arm_weight_step(weight, s, dt);
        if (s && sustained_at < 0) sustained_at = t;
        if (weight == 0 && hidden_at < 0) hidden_at = t;
        if (hidden_at >= 0) CHECK(weight == 0 && s); /* steady for the rest of the burst */
      }
      CHECK(sustained_at >= TFP_ARM_FIRE_HOLD_MS - 2 * dt && sustained_at <= TFP_ARM_FIRE_HOLD_MS + dt);
      CHECK(hidden_at > 0 && hidden_at <= TFP_ARM_FIRE_HOLD_MS + TFP_ARM_WEIGHT_MS + 2 * dt);
      /* Released: still hidden while the body's last recoil settles, then back in 120 ms. */
      float back_at = -1;
      for (t = 0; t < 2000; t += dt) {
        const bool s = tfp_arm_fire_step(&fire, false, dt);
        weight = tfp_arm_weight_step(weight, s, dt);
        if (t < TFP_ARM_FIRE_LINGER_MS - dt) CHECK(s && weight == 0);
        if (weight == 1 && back_at < 0) back_at = t;
      }
      CHECK(back_at >= TFP_ARM_FIRE_LINGER_MS && back_at <= TFP_ARM_FIRE_LINGER_MS + TFP_ARM_WEIGHT_MS + 2 * dt);
      /* Bursts with short gaps between them (shorter than the linger): the copy does not pump back in between. */
      fire = (TfpArmFire){0}, weight = 1;
      for (int burst = 0; burst < 4; ++burst) {
        for (t = 0; t < 600; t += dt) weight = tfp_arm_weight_step(weight, tfp_arm_fire_step(&fire, true, dt), dt);
        CHECK(weight == 0);
        for (t = 0; t < 150; t += dt) { weight = tfp_arm_weight_step(weight, tfp_arm_fire_step(&fire, false, dt), dt); CHECK(weight == 0); }
      }
      /* A hitch (a long frame) does not count as holding for longer than the button was held. */
      fire = (TfpArmFire){0};
      CHECK(!tfp_arm_fire_step(&fire, false, 5000) && !tfp_arm_fire_step(&fire, true, 5000)); /* first frame down: not yet */
      CHECK(tfp_arm_fire_step(&fire, true, dt * 4 + TFP_ARM_FIRE_HOLD_MS)); /* (held on through the next frame: yes) */
      /* Bad times are not time. */
      fire = (TfpArmFire){0};
      CHECK(!tfp_arm_fire_step(&fire, true, 0.0f / 0.0f) && !tfp_arm_fire_step(&fire, true, -5) && !tfp_arm_fire_step(&fire, true, 1.0f / 0.0f));
    }
    /* The weight's target with both: aiming or sustained fire hides the copy; neither shows it. */
    CHECK(tfp_arm_weight_step(1, tfp_arm_hidden(false, true), 1000) == 0 && tfp_arm_weight_step(1, tfp_arm_hidden(true, false), 1000) == 0);
    CHECK(tfp_arm_weight_step(0, tfp_arm_hidden(false, false), 1000) == 1);
  }
  printf("arm weight: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
