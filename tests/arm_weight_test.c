/* The arm drive's weight while aiming (src/arm_weight.h): the copy of the body's arms gives way to the game's own aim pose. */
#include "arm_weight.h"
#include "arm_fire_fixture.h"
#include <stdio.h>
#include <string.h>
static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
/* Round 78c: the rule must not depend on the frame rate. Round 78b's (a kick = the socket at 0.6 m/s after under 0.3) was
 * fitted at 30 and 60 frames a second and failed below about 55: a coarse frame holds the recoil's kick and part of its
 * return, and its mean speed falls under the threshold. The replay: each recorded hold resampled at 20 to 144 frames a
 * second, the socket interpolated between the recorded frames, the frame times varying as the recorded ones do (the
 * Stalwart trace's 11 to 22 ms at 60 fps, scaled: real frames are not evenly spaced, and evenly spaced ones lock onto a
 * gun's cadence, e.g. the MG-206's 100 ms at exactly 20 fps), from four starting phases of the first frame. */
static const float replay_jitter[] = {16,17,17,16,17,18,16,16,17,16,17,18,16,17,17,16,15,17,17,18,17,16,17,17,16,17,16,18,16,17,18,16,17,16,
                                      16,16,18,16,18,16,17,17,16,17,18,15,17,17,17,16,18,16,17,17,17,17,17,17,15,16,21,17,19,17,11,22,14,16,
                                      18,18,16,19,17};
#define REPLAY_JITTER_N (int)(sizeof replay_jitter / sizeof replay_jitter[0])
static const int replay_fps[] = {20, 30, 45, 60, 90, 144};
#define REPLAY_FPS_N (int)(sizeof replay_fps / sizeof replay_fps[0])
/* The latest an automatic hold may be told, per rate: 700 ms from 45 fps up. Below that the frames cannot always show it
 * sooner. At 20 fps a frame (50 ms) is about the Stalwart's shot interval (60 to 80 ms): the frames alias its recoil into a
 * slower swing of 10 to 13 mm, as large as the Scythe beam's sway, for up to a second in some phases (the turns of the
 * Stalwart, MG-206 and Liberator then come later: up to 1.3 s). At 30 fps only the Stalwart under load (a 47 fps trace,
 * so twice sampled) is later than 700 ms: 730. */
static const double replay_limit_ms[] = {1300, 750, 700, 700, 700, 700};
/* One replay: the held ms at the first sustained frame, or -1. */
static double replay_hold(const TfpFireHold *h, int fps, int phase_quarter) {
  double times[2048];
  if (h->count > 2048 || h->count < 2) return -2;
  double mean = 0;
  for (int j = 0; j < REPLAY_JITTER_N; ++j) mean += replay_jitter[j];
  mean /= REPLAY_JITTER_N;
  times[0] = 0;
  for (unsigned k = 1; k < h->count; ++k) times[k] = times[k - 1] + h->frames[k].dt_ms;
  const double dt = 1000.0 / fps, phase = phase_quarter / 4.0, down_at = times[1], end = times[h->count - 1];
  TfpArmKick kick = {0};
  TfpArmFire fire = {0};
  { const float at[3] = {h->frames[0].x / 1000, h->frames[0].y / 1000, h->frames[0].z / 1000};
    tfp_arm_kick_step(&kick, at, 0); tfp_arm_fire_step(&fire, false, false, 0); }
  double t = down_at - dt * (1 - phase), last = 0, held = -1;
  if (t <= 0) t += dt;
  unsigned seg = 0;
  for (int n = phase_quarter * 7; t <= end + 1e-6; ++n) {
    while (seg + 2 < h->count && times[seg + 1] < t) ++seg;
    const TfpFireFrame *a = &h->frames[seg], *b = &h->frames[seg + 1];
    const double u = times[seg + 1] > times[seg] ? (t - times[seg]) / (times[seg + 1] - times[seg]) : 0;
    const double uu = u < 0 ? 0 : u > 1 ? 1 : u;
    const float at[3] = {(float)((a->x + (b->x - a->x) * uu) / 1000), (float)((a->y + (b->y - a->y) * uu) / 1000), (float)((a->z + (b->z - a->z) * uu) / 1000)};
    const float step = (float)(t - last);
    const bool down = t >= down_at - 1e-6, kicked = tfp_arm_kick_step(&kick, at, step);
    if (down) held = held < 0 ? 0 : held + step;
    if (tfp_arm_fire_step(&fire, down, kicked, step) && down) return held;
    last = t;
    t += dt * replay_jitter[n % REPLAY_JITTER_N] / mean;
  }
  return -1;
}
/* The replay over every hold, rate and phase; the table per weapon and rate (earliest to latest sustained, ms into the
 * hold; "never"). Every automatic hold (Stalwart, MG-206, MG-43, Liberator) sustained from 250 ms to replay_limit_ms at
 * every rate; no other hold (one shot held, a burst, a charge, the Quasar, a beam, the flamethrower, a throw, a last round)
 * ever. */
static void fire_replay(void) {
  const char *weapons[] = {"stalwart", "hmg", "mg43", "liberator", "diligence", "penetrator", "railgun", "quasar", "scythe", "flamethrower", "stratagem", "lastround"};
  static double at[sizeof fire_holds / sizeof fire_holds[0]][REPLAY_FPS_N][4];
  for (unsigned i = 0; i < sizeof fire_holds / sizeof fire_holds[0]; ++i)
    for (int r = 0; r < REPLAY_FPS_N; ++r)
      for (int q = 0; q < 4; ++q) {
        const TfpFireHold *h = &fire_holds[i];
        const double t = at[i][r][q] = replay_hold(h, replay_fps[r], q);
        const bool ok = h->automatic ? t >= TFP_ARM_FIRE_SETTLE_MS && t <= replay_limit_ms[r] : t < 0;
        CHECK(ok);
        if (!ok) printf("  replay: %s at %d fps, phase %d/4: sustained at %.0f ms\n", h->name, replay_fps[r], q, t);
      }
  printf("  replay, ms into the hold the fire is sustained (earliest-latest over the holds and phases; +Nx: N never):\n  %-13s", "");
  for (int r = 0; r < REPLAY_FPS_N; ++r) printf(" %8d fps", replay_fps[r]);
  printf("\n");
  for (unsigned w = 0; w < sizeof weapons / sizeof weapons[0]; ++w) {
    const size_t len = strlen(weapons[w]);
    int holds = 0;
    for (unsigned i = 0; i < sizeof fire_holds / sizeof fire_holds[0]; ++i) holds += !strncmp(fire_holds[i].name, weapons[w], len) && fire_holds[i].name[len] == '_';
    printf("  %-13s", weapons[w]);
    for (int r = 0; r < REPLAY_FPS_N; ++r) {
      double lo = 1e9, hi = -1; int never = 0, runs = 0;
      for (unsigned i = 0; i < sizeof fire_holds / sizeof fire_holds[0]; ++i) {
        if (strncmp(fire_holds[i].name, weapons[w], len) || fire_holds[i].name[len] != '_') continue;
        for (int q = 0; q < 4; ++q) {
          const double t = at[i][r][q];
          ++runs;
          if (t < 0) ++never; else { if (t < lo) lo = t; if (t > hi) hi = t; }
        }
      }
      char cell[40];
      if (never == runs) snprintf(cell, sizeof cell, "never");
      else if (never) snprintf(cell, sizeof cell, "%.0f-%.0f+%dx", lo, hi, never);
      else snprintf(cell, sizeof cell, "%.0f-%.0f", lo, hi);
      printf(" %12s", cell);
    }
    printf("   (%d holds)\n", holds);
  }
}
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
    /* The recorded holds (tests/arm_fire_fixture.h) at the rate they were recorded, and replayed at other rates
     * (fire_replay below): every automatic one sustained 250 to 700 ms into the hold, none of the others ever. */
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
      const bool ok = h->automatic ? sustained_at >= TFP_ARM_FIRE_SETTLE_MS && sustained_at <= 700 : sustained_at < 0;
      CHECK(ok);
      if (!ok) printf("  %s (%s): sustained at %.0f ms\n", h->name, h->what, (double)sustained_at);
    }
    fire_replay();
    static const int rates[] = {20, 30, 60, 144};
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; ++r) { /* 20 to 144 frames a second: the same timings */
      const int fps = rates[r];
      const float dt = 1000.0f / (float)fps;
      /* A recoil sampled at this rate: every 200 ms the socket kicks 50 mm back in 30 ms and comes back in 170 ms: two
       * turns of its path a shot (tfp_arm_kick_step), whether a frame sees the kick's top or not. */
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
      /* Two late kicks (one shot's kick and return), and a third farther than TFP_ARM_FIRE_KICK_GAP_MS after them: not
       * automatic fire either. */
      fire = (TfpArmFire){0};
      for (t = 0; t < 2000; t += dt)
        CHECK(!tfp_arm_fire_step(&fire, true, (t >= 400 && t < 400 + dt) || (t >= 700 && t < 700 + dt) || (t >= 1200 && t < 1200 + dt), dt));
      for (t = 0; t < 500; t += dt) tfp_arm_fire_step(&fire, false, false, dt);
      /* Automatic fire (the recoil above through tfp_arm_kick_step): sustained at the third turn from TFP_ARM_FIRE_SETTLE_MS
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
      CHECK(kicks >= 28 && kicks <= 31); /* two turns per shot at every rate */
      if (kicks < 28 || kicks > 31) printf("  %d fps: %d turns\n", fps, kicks);
      CHECK(sustained_at >= TFP_ARM_FIRE_SETTLE_MS && sustained_at <= TFP_ARM_FIRE_SETTLE_MS + 250 + 2 * dt);
      if (!(sustained_at <= TFP_ARM_FIRE_SETTLE_MS + 250 + 2 * dt)) printf("  %d fps: sustained at %.0f ms\n", fps, (double)sustained_at);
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
        for (t = 0; t < 600; t += dt) weight = tfp_arm_weight_step(weight, tfp_arm_fire_step(&fire, true, fmodf(t, 50) < dt, dt), dt);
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
    { /* tfp_arm_kick_step (round 78c): a kick is a turn of the socket's path: TFP_ARM_KICK_TURN_M (11 mm) or more away from
       * the last turn, then TFP_ARM_KICK_TURN_M back from the farthest point it reached. Positions only: the time between
       * them does not count. */
      TfpArmKick k = {0};
      const float a[3] = {0, 0, 0}, b[3] = {0, 0.012f, 0}, c[3] = {0, 0.020f, 0}, d[3] = {0, 0.008f, 0}, e[3] = {0, 0.015f, 0},
                  f[3] = {0, 0.025f, 0}, bad[3] = {0.0f / 0.0f, 0, 0};
      CHECK(!tfp_arm_kick_step(&k, a, 16)); /* the first sample: nothing to compare */
      CHECK(!tfp_arm_kick_step(&k, b, 16) && !tfp_arm_kick_step(&k, c, 16)); /* going away: no turn however fast */
      CHECK(!tfp_arm_kick_step(&k, a, 0)); /* no time: no sample (the way back is measured from c, not a) */
      CHECK(tfp_arm_kick_step(&k, d, 16)); /* 12 mm back from c, after 20 mm out: c was a turn */
      CHECK(!tfp_arm_kick_step(&k, e, 16)); /* 7 mm back towards c: not yet */
      CHECK(tfp_arm_kick_step(&k, f, 5000)); /* 17 mm past d after 12 mm out to it: d was a turn, the long frame or not */
      CHECK(!tfp_arm_kick_step(&k, bad, 16) && !tfp_arm_kick_step(&k, a, 16)); /* not a number: starts over */
      /* A sway of 10 mm each way (under TFP_ARM_KICK_TURN_M) never turns, at any rate. */
      for (int i = 0; i < 200; ++i) { const float s[3] = {0.010f * (float)(i % 2), 0, 0}; CHECK(!tfp_arm_kick_step(&k, s, 16)); }
      /* The same path seen by fewer frames: a 30 mm kick out and back read as two turns in 2 frames or in 12. */
      for (int frames = 2; frames <= 12; frames += 10) {
        TfpArmKick m = {0};
        int turns = 0;
        tfp_arm_kick_step(&m, a, 16);
        for (int cycle = 0; cycle < 3; ++cycle)
          for (int i = 1; i <= frames; ++i) {
            const float u = (float)i / (float)frames, y = u <= 0.5f ? u * 2 * 0.030f : (1 - u) * 2 * 0.030f, s[3] = {0, y, 0};
            turns += tfp_arm_kick_step(&m, s, 16);
          }
        CHECK(turns >= 5 && turns <= 6);
      }
    }
    /* The weight's target with both: aiming or sustained fire hides the copy; neither shows it. */
    CHECK(tfp_arm_weight_step(1, tfp_arm_hidden(false, true), 1000) == 0 && tfp_arm_weight_step(1, tfp_arm_hidden(true, false), 1000) == 0);
    CHECK(tfp_arm_weight_step(0, tfp_arm_hidden(false, false), 1000) == 1);
  }
  printf("arm weight: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
