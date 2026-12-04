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

int main(void) {
  TfpGraftMatrix away[3];
  memcpy(away, lowered, sizeof away);
  away[0].values[13] += .08f;
  if (!follows_free_wrist(aimed, away) || !follows_free_wrist(away, aimed)) {
    fputs("The detached wrist deviated from its action path.\n", stderr);
    return 1;
  }
  double peak = 0;
  for (unsigned step = 0; step <= 50; ++step) {
    TfpGraftMatrix arm[3];
    if (!aimed_reload_pose(aimed, lowered, step / 50.f, arm)) return 1;
    const TfpGraftMatrix wrist = reach_wrist(arm);
    double palm[3], error[3];
    tfp_arm_anchor_point(&wrist, tfp_gf_handle_at, palm);
    tfp_og_sub(palm, tfp_gf_handle_at, error);
    if (!isfinite(tfp_og_len(error))) return 1;
    peak = fmax(peak, tfp_og_len(error));
  }
  printf("Adjudicator palm drift through aim release: %.3f mm\n", peak * 1000);
  return peak > .0001;
}
