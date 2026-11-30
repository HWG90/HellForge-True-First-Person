/* The arm drive's weight while aiming (src/arm_weight.h): the copy of the body's arms gives way to the game's own aim pose. */
#include "arm_weight.h"
#include "arm_fire_fixture.h"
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
  { /* Round 78, narrowed in round 78b (docs/design/specs/2026-11-29-mg-shake.md): sustained fire is automatic fire, told by the
     * third-person body's own recoil (tfp_arm_kick_step), not by how long the button is held. Round 78's rule (the button
     * held 150 ms) also hid the copy for one held shot of a semi-automatic, a burst, a charge, a beam and a throw: the gun
     * then glided from the copy's pose to the game's and back for nothing (round 78b session 1). */
    /* The recorded holds (tests/arm_fire_fixture.h): every automatic one sustained within 650 ms of the button going down,
     * none of the others ever. */
    for (unsigned i = 0; i < sizeof fire_holds / sizeof fire_holds[0]; ++i) {
      const TfpFireHold *h = &fire_holds[i];
      TfpArmKick kick = {0};
      TfpArmFire fire = {0};
      float held = 0, sustained_at = -1;
      for (unsigned k = 0; k < h->count; ++k) {
        const TfpFireFrame *f = &h->frames[k];
        const float at[3] = {f->x / 1000, f->y / 1000, f->z / 1000};
        const bool down = k > 0, kicked = tfp_arm_kick_step(&kick, at, f->dt_ms);
        if (k > 1) held += f->dt_ms;
        if (tfp_arm_fire_step(&fire, down, kicked, f->dt_ms) && sustained_at < 0) sustained_at = held;
      }
      const bool ok = h->automatic ? sustained_at >= TFP_ARM_FIRE_SETTLE_MS && sustained_at <= 650 : sustained_at < 0;
      CHECK(ok);
      if (!ok) printf("  %s (%s): sustained at %.0f ms\n", h->name, h->what, (double)sustained_at);
    }
    for (int fps = 30; fps <= 144; fps += 114 - 30 + 30) { /* 30 and 144 frames a second: the same timings */
      const float dt = 1000.0f / (float)fps;
      /* A recoil sampled at this rate: every 200 ms the socket kicks 50 mm back in 30 ms (1.7 m/s) and comes back in 170 ms
       * (0.29 m/s), so that a kick split evenly over two frames of 33 ms still reads above TFP_ARM_KICK_SPEED. */
#define RECOIL(t) (fmodf((t), 200.0f) < 30 ? fmodf((t), 200.0f) / 30 * 0.05f : 0.05f * (1 - (fmodf((t), 200.0f) - 30) / 170))
      TfpArmFire fire = {0};
      TfpArmKick kick = {0};
      float weight = 1, t = 0;
      /* A tap (a single-shot weapon, 100 ms down, one kick): never sustained, the weight never moves: the old feel bit for bit. */
      for (t = 0; t < 100; t += dt) { CHECK(!tfp_arm_fire_step(&fire, true, t < dt, dt)); weight = tfp_arm_weight_step(weight, false, dt); }
      for (t = 0; t < 1000; t += dt) { CHECK(!tfp_arm_fire_step(&fire, false, false, dt)); weight = tfp_arm_weight_step(weight, false, dt); }
      CHECK(weight == 1);
      /* Taps at 6 a second (a semi-automatic weapon fired fast), a kick at each: never sustained. */
      for (int shot = 0; shot < 12; ++shot) {
        for (t = 0; t < 90; t += dt) CHECK(!tfp_arm_fire_step(&fire, true, t < dt, dt));
        for (t = 0; t < 77; t += dt) CHECK(!tfp_arm_fire_step(&fire, false, false, dt));
      }
      /* One shot with the button held (a semi-automatic, a charge weapon's release, a Quasar firing at the end of its charge):
       * a kick at the start or one late kick, never sustained however long the button stays down. */
      fire = (TfpArmFire){0};
      for (t = 0; t < 4000; t += dt) CHECK(!tfp_arm_fire_step(&fire, true, t < dt || (t >= 3000 && t < 3000 + dt), dt));
      /* A burst (three kicks 100 ms apart from the button going down), then the button held: never sustained. */
      fire = (TfpArmFire){0};
      for (t = 0; t < 1000; t += dt) CHECK(!tfp_arm_fire_step(&fire, true, fmodf(t, 100) < dt && t < 300, dt));
      /* Two late kicks farther apart than TFP_ARM_FIRE_KICK_GAP_MS: not automatic fire either. */
      fire = (TfpArmFire){0};
      for (t = 0; t < 2000; t += dt) CHECK(!tfp_arm_fire_step(&fire, true, (t >= 400 && t < 400 + dt) || (t >= 900 && t < 900 + dt), dt));
      for (t = 0; t < 500; t += dt) tfp_arm_fire_step(&fire, false, false, dt);
      /* Automatic fire (the recoil above through tfp_arm_kick_step): sustained at the second kick from TFP_ARM_FIRE_SETTLE_MS
       * on, the copy gone TFP_ARM_WEIGHT_MS after that. */
      fire = (TfpArmFire){0}, kick = (TfpArmKick){0}, weight = 1;
      float sustained_at = -1, hidden_at = -1;
      int kicks = 0;
      { const float rest[3] = {0, 0, 0}; tfp_arm_kick_step(&kick, rest, dt); }
      for (t = 0; t < 3000; t += dt) {
        const float at[3] = {0, -RECOIL(t + dt), 0};
        const bool k = tfp_arm_kick_step(&kick, at, dt);
        kicks += k;
        const bool s = tfp_arm_fire_step(&fire, true, k, dt);
        weight = tfp_arm_weight_step(weight, s, dt);
        if (s && sustained_at < 0) sustained_at = t;
        if (weight == 0 && hidden_at < 0) hidden_at = t;
        if (hidden_at >= 0) CHECK(weight == 0 && s); /* steady for the rest of the burst */
      }
      CHECK(kicks >= 15 && kicks <= 16); /* one kick per shot at both rates (the 16th at 3000 ms) */
      if (kicks < 15 || kicks > 16) printf("  %d fps: %d kicks\n", fps, kicks);
      CHECK(sustained_at >= TFP_ARM_FIRE_SETTLE_MS && sustained_at <= TFP_ARM_FIRE_SETTLE_MS + 2 * 200 + 2 * dt);
      CHECK(hidden_at > 0 && hidden_at <= sustained_at + TFP_ARM_WEIGHT_MS + 2 * dt);
      /* Released: still hidden while the body's last recoil settles, then back in 120 ms. */
      float back_at = -1;
      for (t = 0; t < 2000; t += dt) {
        const bool s = tfp_arm_fire_step(&fire, false, false, dt);
        weight = tfp_arm_weight_step(weight, s, dt);
        if (t < TFP_ARM_FIRE_LINGER_MS - dt) CHECK(s && weight == 0);
        if (weight == 1 && back_at < 0) back_at = t;
      }
      CHECK(back_at >= TFP_ARM_FIRE_LINGER_MS && back_at <= TFP_ARM_FIRE_LINGER_MS + TFP_ARM_WEIGHT_MS + 2 * dt);
      /* Bursts with short gaps between them (shorter than the linger): the copy does not pump back in between, even in each
       * burst's first 250 ms, before its own kicks could say so again. */
      fire = (TfpArmFire){0}, weight = 1;
      for (int burst = 0; burst < 4; ++burst) {
        for (t = 0; t < 600; t += dt) weight = tfp_arm_weight_step(weight, tfp_arm_fire_step(&fire, true, fmodf(t, 100) < dt, dt), dt);
        CHECK(weight == 0);
        for (t = 0; t < 150; t += dt) { weight = tfp_arm_weight_step(weight, tfp_arm_fire_step(&fire, false, false, dt), dt); CHECK(weight == 0); }
      }
      /* A hitch (a long frame) does not count as holding for longer than the button was held: kicks in the first frames of a
       * hold are the raise and the first shot's own. */
      fire = (TfpArmFire){0};
      CHECK(!tfp_arm_fire_step(&fire, false, false, 5000) && !tfp_arm_fire_step(&fire, true, true, 5000)); /* first frame down */
      CHECK(!tfp_arm_fire_step(&fire, true, true, dt)); /* (held one frame: the kick is too early to count) */
      /* Bad times are not time. */
      fire = (TfpArmFire){0};
      CHECK(!tfp_arm_fire_step(&fire, true, true, 0.0f / 0.0f) && !tfp_arm_fire_step(&fire, true, true, -5) && !tfp_arm_fire_step(&fire, true, true, 1.0f / 0.0f));
      CHECK(!tfp_arm_fire_step(&fire, true, true, 1.0f / 0.0f));
#undef RECOIL
    }
    { /* tfp_arm_kick_step: a kick is the socket's speed reaching TFP_ARM_KICK_SPEED after it fell below half of it. */
      TfpArmKick k = {0};
      const float a[3] = {0, 0, 0}, b[3] = {0, 0.010f, 0}, c[3] = {0, 0.020f, 0}, c2[3] = {0, 0.0201f, 0}, bad[3] = {0.0f / 0.0f, 0, 0};
      CHECK(!tfp_arm_kick_step(&k, a, 16)); /* the first sample: nothing to compare */
      CHECK(tfp_arm_kick_step(&k, b, 16)); /* 10 mm in 16 ms: 0.63 m/s */
      CHECK(!tfp_arm_kick_step(&k, c, 16)); /* still fast: the same kick */
      CHECK(!tfp_arm_kick_step(&k, a, 0)); /* no time: no sample (the next one is measured from c) */
      CHECK(!tfp_arm_kick_step(&k, c2, 16)); /* slow: armed again */
      CHECK(tfp_arm_kick_step(&k, a, 16)); /* and a kick */
      CHECK(!tfp_arm_kick_step(&k, bad, 16) && !tfp_arm_kick_step(&k, a, 16)); /* not a number: starts over */
      CHECK(!tfp_arm_kick_step(&k, c, 5000)); /* a hitch: 20 mm over 5 s is not a kick */
    }
    /* The weight's target with both: aiming or sustained fire hides the copy; neither shows it. */
    CHECK(tfp_arm_weight_step(1, tfp_arm_hidden(false, true), 1000) == 0 && tfp_arm_weight_step(1, tfp_arm_hidden(true, false), 1000) == 0);
    CHECK(tfp_arm_weight_step(0, tfp_arm_hidden(false, false), 1000) == 1);
  }
  printf("arm weight: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
