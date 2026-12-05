/* Adjudicator with a fitted foregrip, releasing shoulder aim after a tactical reload.
 * The two seated holds were reconstructed from the rendered joints in grip space. */
#include "arm_drive.c"
#include <stdio.h>

static const TfpGraftMatrix aimed[3] = {
  {.values = { /* upper arm */
    9.205002219e-01f, 2.391417375e-01f, 3.090098174e-01f, 0,
    -3.476949691e-01f, 8.621393535e-01f, 3.685377245e-01f, 0,
    -1.782796649e-01f, -4.466848947e-01f, 8.767514034e-01f, 0,
    -5.162785600e-01f, 3.275819000e-02f, -1.322941200e-01f, 1,
  }},
  {.values = { /* forearm */
    8.817173200e-01f, -4.576350700e-01f, 1.146468400e-01f, 0,
    4.680678500e-01f, 8.789764000e-01f, -9.117583000e-02f, 0,
    -5.904718000e-02f, 1.340533600e-01f, 9.892140600e-01f, 0,
    3.027429049e-01f, -4.849825586e-06f, 2.679299006e-06f, 1,
  }},
  {.values = { /* hand */
    7.938205000e-01f, -5.062393500e-01f, -3.369986100e-01f, 0,
    2.248339800e-01f, 7.591744700e-01f, -6.108235100e-01f, 0,
    5.650628200e-01f, 4.091146600e-01f, 7.164691700e-01f, 0,
    2.871794932e-01f, -3.514586011e-06f, 1.364810829e-06f, 1,
  }},
};

static const TfpGraftMatrix lowered[3] = {
  {.values = { /* upper arm */
    9.343268291e-01f, 1.965784239e-01f, 2.973015450e-01f, 0,
    -3.054070766e-01f, 8.715771609e-01f, 3.835092218e-01f, 0,
    -1.837324899e-01f, -4.491233745e-01f, 8.743753759e-01f, 0,
    -5.484017700e-01f, 3.739984000e-02f, -1.495314400e-01f, 1,
  }},
  {.values = { /* forearm */
    8.817172600e-01f, -4.500333700e-01f, 1.415760200e-01f, 0,
    4.651380200e-01f, 8.794114600e-01f, -1.013995000e-01f, 0,
    -7.887064000e-02f, 1.552576700e-01f, 9.847206500e-01f, 0,
    3.027368166e-01f, -3.263939854e-05f, 2.050518031e-05f, 1,
  }},
  {.values = { /* hand */
    9.690924300e-01f, -3.058503000e-02f, -2.447925200e-01f, 0,
    -6.867511000e-02f, 9.196148500e-01f, -3.867728100e-01f, 0,
    2.369441400e-01f, 3.916291600e-01f, 8.890917300e-01f, 0,
    2.871836683e-01f, -1.157313036e-05f, 5.282798291e-06f, 1,
  }},
};

/* When one endpoint is away from the handle, an action should carry the wrist
 * freely in either direction. Use the same orientation change as the seated case. */
static bool follows_free_wrist(const TfpGraftMatrix from[3], const TfpGraftMatrix to[3]) {
  const TfpGraftMatrix start = reach_wrist(from), end = reach_wrist(to);
  for (unsigned step = 1; step < 20; ++step) {
    const float t = step / 20.f;
    TfpGraftMatrix arm[3], expected;
    if (!aimed_reload_pose(from, to, t, arm) || !mix(&start, &end, t, &expected)) return false;
    const TfpGraftMatrix actual = reach_wrist(arm);
    if (!(grip_gap(actual.values + 12, expected.values + 12) < .0001f)) return false;
  }
  return true;
}

static bool stays_seated(const char *label, const TfpGraftMatrix from[3], const TfpGraftMatrix to[3],
                         const double in_hand[3]) {
  double peak = 0;
  for (unsigned step = 0; step <= 50; ++step) {
    TfpGraftMatrix arm[3];
    if (!aimed_reload_pose(from, to, step / 50.f, arm)) return false;
    const TfpGraftMatrix wrist = reach_wrist(arm);
    double palm[3], error[3];
    tfp_arm_anchor_point(&wrist, in_hand, palm);
    tfp_og_sub(palm, tfp_gf_handle_at, error);
    if (!isfinite(tfp_og_len(error))) return false;
    peak = fmax(peak, tfp_og_len(error));
  }
  printf("%s peak palm drift: %.3f mm\n", label, peak * 1000);
  return peak <= .0001;
}

/* Seat this custom hand placement at the handle using its independently known
 * wrist-local contact point. Keep all three observed joint orientations. */
static void seat_custom(TfpGraftMatrix arm[3], const double in_hand[3]) {
  const TfpGraftMatrix wrist = reach_wrist(arm);
  double palm[3];
  tfp_arm_anchor_point(&wrist, in_hand, palm);
  for (unsigned j = 0; j < 3; ++j)
    arm[0].values[12 + j] += (float)(tfp_gf_handle_at[j] - palm[j]);
}

/* Start a returning hand 12 cm off the fitted grip. Release shoulder aim
 * with the hand still travelling, then check the grip and the final hip pose. */
static bool finishes_regrip(bool release, unsigned *arrived) {
  const Units units = {0};
  const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  memcpy(arm, aimed, sizeof arm);
  arm[0].values[13] += .12f;
  memcpy(d.grip.aim_reload.hold, aimed, sizeof aimed);
  memcpy(d.grip.aim_reload.carry, lowered, sizeof lowered);
  d.grip.aim_reload.has_hold = d.grip.aim_reload.has_carry = d.grip.aim_reload.departed = true;
  *arrived = 0;
  for (unsigned frame = 0; frame < 50; ++frame) {
    d.now = 1000 + frame * 33;
    if (!aimed_reload_reach(&units, &mount, !release || frame < 5, false, false, 0, .033, arm, &target, &result)) return false;
    TfpGraftMatrix wrist = reach_wrist(arm);
    double palm[3], error[3];
    fitted_palm(&wrist, palm);
    tfp_og_sub(palm, tfp_gf_handle_at, error);
    if (tfp_og_len(error) <= .0005) {
      if (!*arrived) *arrived = frame;
    } else if (*arrived) return false;
  }
  const TfpGraftMatrix expected = reach_wrist(release ? lowered : aimed);
  const TfpGraftMatrix final = reach_wrist(arm);
  for (unsigned i = 0; i < 16; ++i)
    if (fabsf(final.values[i] - expected.values[i]) > .0001f) return false;
  return *arrived > 5 && d.grip.aim_reload.planted;
}

/* A second Aim press while the seated wrist is still rotating toward hip
 * should turn it back from the displayed pose. */
static bool reverses_seated_turn(void) {
  const Units units = {0};
  const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  const TfpGraftMatrix shoulder = reach_wrist(aimed);
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  memcpy(arm, aimed, sizeof arm);
  memcpy(d.grip.aim_reload.drawn, aimed, sizeof aimed);
  memcpy(d.grip.aim_reload.landing, aimed, sizeof aimed);
  memcpy(d.grip.aim_reload.hold, aimed, sizeof aimed);
  memcpy(d.grip.aim_reload.carry, lowered, sizeof lowered);
  d.grip.aim_reload.has_hold = d.grip.aim_reload.has_carry = true;
  d.grip.aim_reload.planted = d.grip.aim_reload.aiming = true;
  float before = 0;
  for (unsigned frame = 0; frame < 18; ++frame) {
    d.now = 1000 + frame * 33;
    if (!aimed_reload_reach(&units, &mount, frame >= 3, false, false, 0, .033, arm, &target, &result)) return false;
    const TfpGraftMatrix wrist = reach_wrist(arm);
    const float gap = grip_gap(wrist.values, shoulder.values);
    double palm[3], error[3];
    fitted_palm(&wrist, palm);
    tfp_og_sub(palm, tfp_gf_handle_at, error);
    if (tfp_og_len(error) > .0005 || result.weight < .999f) return false;
    if (frame == 2) before = gap;
    if (frame == 4 && !(gap < before && before > .001f)) {
      fprintf(stderr, "Seated wrist direction error before and after pressing Aim: %.4f -> %.4f\n", before, gap);
      return false;
    }
    if (frame == 17 && gap > .0001f) return false;
  }
  return true;
}

/* Measure the first travelling draw from the same shoulder pose, with
 * a fresh incoming approach, a retreat, or an expired pose sample. */
static float first_return_step(float previous_offset, unsigned age) {
  const Units units = {0};
  const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  memcpy(arm, aimed, sizeof arm);
  arm[0].values[13] += .12f;
  memcpy(d.grip.aim_reload.reload_pose, arm, sizeof arm);
  d.grip.aim_reload.reload_pose[0].values[13] += previous_offset;
  memcpy(d.grip.aim_reload.hold, aimed, sizeof aimed);
  d.grip.aim_reload.has_hold = d.grip.aim_reload.departed = true;
  d.now = 1000;
  if (!aimed_reload_reach(&units, &mount, true, false, false, d.now - age, .016, arm, &target, &result)) return -1;
  const TfpGraftMatrix start = reach_wrist(arm);
  d.now += 16;
  if (!aimed_reload_reach(&units, &mount, true, false, false, 0, .016, arm, &target, &result)) return -1;
  const TfpGraftMatrix next = reach_wrist(arm);
  return start.values[13] - next.values[13];
}

/* Fitted Liberator in shoulder aim, drawn chain at the start and end of
 * the RC39 return (Riggs’ Room, steady-on, draws 3711 and 3727). */
static const TfpGraftMatrix liberator_approach[3] = {
  {.values = {
    0.65006917f, 0.74742390f, -0.13699548f, 0.00000000f,
    -0.73128606f, 0.66434782f, 0.15447218f, 0.00000000f,
    0.20646937f, -0.00023491f, 0.97845501f, 0.00000000f,
    -0.55838001f, -0.05617744f, 0.07056770f, 1.00000000f,
  }},
  {.values = {
    0.13517642f, -0.99028349f, 0.03264129f, 0.00000000f,
    0.99062723f, 0.13442434f, -0.02424777f, 0.00000000f,
    0.01962430f, 0.03561295f, 0.99917364f, 0.00000000f,
    0.30274428f, -0.00000872f, 0.00001534f, 1.00000000f,
  }},
  {.values = {
    0.56742394f, 0.82299697f, -0.02656522f, 0.00000000f,
    -0.45034149f, 0.28316048f, -0.84676671f, 0.00000000f,
    -0.68936354f, 0.49243903f, 0.53130215f, 0.00000000f,
    0.28718947f, -0.00000003f, 0.00001650f, 1.00000000f,
  }},
};

static const TfpGraftMatrix liberator_hold[3] = {
  {.values = {
    0.80003177f, 0.52156475f, 0.29651604f, 0.00000000f,
    -0.59900783f, 0.72223101f, 0.34579665f, 0.00000000f,
    -0.03379730f, -0.45426173f, 0.89022760f, 0.00000000f,
    -0.47028723f, 0.02252319f, -0.08705811f, 1.00000000f,
  }},
  {.values = {
    0.33637545f, -0.90960294f, 0.24387495f, 0.00000000f,
    0.93904167f, 0.34352097f, -0.01395263f, 0.00000000f,
    -0.07108457f, 0.23370232f, 0.96970654f, 0.00000000f,
    0.30274630f, -0.00001123f, 0.00000125f, 1.00000000f,
  }},
  {.values = {
    0.88234901f, 0.41235855f, -0.22676468f, 0.00000000f,
    -0.46874443f, 0.81282741f, -0.34581882f, 0.00000000f,
    0.04171899f, 0.41142768f, 0.91048765f, 0.00000000f,
    0.28720427f, -0.00000708f, -0.00000315f, 1.00000000f,
  }},
};

static bool keeps_liberator_return_moving(void) {
  const Units units = {0};
  const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  memcpy(arm, liberator_approach, sizeof arm);
  memcpy(d.grip.aim_reload.from, arm, sizeof arm);
  memcpy(d.grip.aim_reload.drawn, arm, sizeof arm);
  memcpy(d.grip.aim_reload.landing, liberator_hold, sizeof arm);
  d.grip.aim_reload.aiming = true;
  d.grip.aim_reload.started = 1000;
  d.grip.aim_reload.approach_speed = 1.206475f;
  d.now = 1017;
  double dt = .01685;
  if (!aimed_reload_reach(&units, &mount, true, false, false, 0, dt, arm, &target, &result)) return false;
  const TfpGraftMatrix from = reach_wrist(liberator_approach), to = reach_wrist(arm);
  const TfpGraftMatrix before = tfp_graft_product(&liberator_approach[1], &liberator_approach[0]);
  const TfpGraftMatrix after = tfp_graft_product(&arm[1], &arm[0]);
  double wrist = grip_gap(from.values + 12, to.values + 12);
  double elbow = grip_gap(before.values + 12, after.values + 12);
  printf("Liberator return step: wrist %.3f mm, elbow %.3f mm\n", 1000*wrist, 1000*elbow);
  return wrist > .014 && elbow <= TFP_OG_RELEASE_MPS * dt + .00001;
}

int main(void) {
  if (!keeps_liberator_return_moving()) return 1;
  const float approaching = first_return_step(.016f, 16);
  const float retreating = first_return_step(-.016f, 16);
  const float expired = first_return_step(.016f, 80);
  if (!(approaching > .012f && approaching < .021f && retreating > 0 && retreating < .003f &&
        fabsf(expired - retreating) < .00001f)) {
    fprintf(stderr, "Unexpected shoulder return steps (m): %.5f %.5f %.5f\n", approaching, retreating, expired);
    return 1;
  }

  if (!reverses_seated_turn()) return 1;
  unsigned held, released;
  if (!finishes_regrip(false, &held) || !finishes_regrip(true, &released) || released != held) {
    fputs("Releasing shoulder aim interrupted the return to the fitted grip.\n", stderr);
    return 1;
  }
  TfpGraftMatrix away[3];
  memcpy(away, lowered, sizeof away);
  away[0].values[13] += .08f;
  if (!follows_free_wrist(aimed, away) || !follows_free_wrist(away, aimed)) {
    fputs("The detached wrist deviated from its action path.\n", stderr);
    return 1;
  }
  if (!stays_seated("Recorded Adjudicator", aimed, lowered, tfp_gf_handle_at)) return 1;

  /* Quarter turn about Z, plus a 2 cm wrist offset in grip space. */
  d.grip.k = (TfpGraftMatrix){.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .02f,0,0,1}};
  d.grip.pose_on = d.grip.has_k = true;
  const double custom_point[] = {tfp_gf_handle_at[1], .02 - tfp_gf_handle_at[0], tfp_gf_handle_at[2]};
  TfpGraftMatrix custom_aim[3], custom_lower[3];
  memcpy(custom_aim, aimed, sizeof custom_aim);
  memcpy(custom_lower, lowered, sizeof custom_lower);
  seat_custom(custom_aim, custom_point);
  seat_custom(custom_lower, custom_point);
  return !stays_seated("Custom grip", custom_aim, custom_lower, custom_point);
}
