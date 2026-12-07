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

/* The reload can still own the last draw as a pump return or an early
 * shot ends it. The fitted grip should move with the existing reach. */
static bool hip_return_continues_from_drawn_wrist(bool early_shot) {
  const Units units = {0};
  TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  TfpGraftMatrix arm[3], target, drawn[3];
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  d.grip.aim_reload.has_carry = true;
  memcpy(d.grip.aim_reload.carry, lowered, sizeof lowered);
  memcpy(drawn, lowered, sizeof drawn);
  drawn[0].values[12] += .046f;
  d.grip.ik.return_owned = d.grip.ik.active = true;
  d.grip.reload_return_gap = .046f;
  for (unsigned joint = 0; joint < 3; ++joint) {
    const TfpOgFrame pose = tfp_og_frame(&drawn[joint]);
    memcpy(d.grip.ik.written_position[joint], pose.p, sizeof pose.p);
    memcpy(d.grip.ik.o[joint], pose.r, sizeof pose.r);
  }
  const float approach = TFP_RELOAD_GRIP_APPROACH_M;
  d.fire = early_shot;
  if (continue_hip_regrip(&units, true, approach, true)) return false;
  d.vis.punisher_pump = !early_shot;
  d.vis.adjudicator_vertical_grip = early_shot;
  const bool eligible = continue_hip_regrip(&units, true, approach, true);
  const bool no_prior_return = continue_hip_regrip(&units, false, approach, true);
  const bool empty = early_shot && continue_hip_regrip(&units, true, approach, false);
  d.vis.punisher_pump = d.vis.adjudicator_vertical_grip = d.fire = false;
  if (!eligible || no_prior_return || empty) return false;
  d.grip.aim_reload.departed = d.grip.aim_reload.forward_hip = true;
  const TfpGraftMatrix end = reach_wrist(lowered);
  float previous = .046f;
  for (unsigned frame = 0; frame < 24; ++frame) {
    d.now = 1000 + 16 * frame;
    mount.values[12] = .002f * frame;
    memcpy(arm, lowered, sizeof arm);
    if (!aimed_reload_reach(&units, &mount, false, false, frame >= 4, 0, .016, arm, &target, &result)) return false;
    const TfpGraftMatrix wrist = reach_wrist(arm);
    const TfpGraftMatrix relative = tfp_graft_relative(&wrist, &mount);
    const float gap = grip_gap(relative.values + 12, end.values + 12);
    if (gap > previous + .0001f || (!frame && gap <= .001f)) return false;
    previous = gap;
  }
  return previous < .0001f && d.grip.aim_reload.planted;
}

/* At a 33 ms cadence, a chambered shot can end reload before the
 * ordinary solver sees the return. Advance from the last drawn wrist. */
static bool first_hip_shot_draw(bool approaching) {
  const Units units = {0};
  const TfpGraftMatrix mount = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .08f,-.04f,.03f,1}};
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  d.grip.reload = (TfpReloadGrip){.tick = 967, .away = 900, .gap = .193f};
  d.grip.aim_reload.reload_pose_at = 967;
  d.grip.reload_node_home = .162f;
  d.now = 1000;
  d.fire = d.vis.adjudicator_vertical_grip = true;
  const float carry_gap = approaching ? .025f : .115f;
  const float approach = tfp_reload_grip_approach(.162f, carry_gap);
  const bool forward = hip_shot_on_approach(true, .159f, approach, carry_gap);
  const bool empty = hip_shot_on_approach(false, .159f, approach, carry_gap);
  const bool retreat = hip_shot_on_approach(true, .20f, approach, carry_gap);
  d.grip.aim_reload.reload_pose_at -= 8;
  const bool stale = hip_shot_on_approach(true, .159f, approach, carry_gap);
  d.fire = d.vis.adjudicator_vertical_grip = false;
  if (forward != approaching || empty || retreat || stale) return false;
  memcpy(d.grip.aim_reload.carry, lowered, sizeof lowered);
  memcpy(d.grip.aim_reload.reload_pose, lowered, sizeof lowered);
  d.grip.aim_reload.reload_pose[0].values[13] += .159f;
  d.grip.aim_reload.has_carry = d.grip.aim_reload.departed = d.grip.aim_reload.canceled = true;
  memcpy(arm, lowered, sizeof arm);
  arm[0] = tfp_graft_product(&arm[0], &mount);
  if (!aimed_reload_reach(&units, &mount, false, true, false, forward ? 967 : 0, .033, arm, &target, &result)) return false;
  const TfpGraftMatrix previous = reach_wrist(d.grip.aim_reload.reload_pose);
  const TfpGraftMatrix landed = reach_wrist(lowered);
  const TfpGraftMatrix wrist = reach_wrist(arm);
  const TfpGraftMatrix relative = tfp_graft_relative(&wrist, &mount);
  const float step = grip_gap(previous.values + 12, relative.values + 12);
  const float gap = grip_gap(landed.values + 12, relative.values + 12);
  if (!approaching) return step < .0001f;
  return step > .010f && step <= TFP_OG_RELEASE_MPS * .033 + .0001 && gap < .149f;
}

/* The reach reads the same-rifle cue before the skin refresh consumes
 * it. Another rifle, rig, avatar or stale draw must never inherit it. */
static bool same_rifle_redraw_is_local_and_fresh(void) {
  const Units rifle = {.world=1, .body=2, .rig=3, .avatar=4, .body_ref=5, .rig_ref=6, .weapon_ref=7};
  const TfpSnapshot transition = {.request_local=true, .weapon_transition=true,
                                  .avatar=4, .body=5, .viewmodel=6};
  redraw_pose = (ArmRedraw){.world=1, .body=2, .rig=3, .avatar=4, .body_ref=5,
                          .rig_ref=6, .weapon=7, .seen_at=1000};
  const bool idle = same_rifle_redraw_pending(&rifle, 1008);
  TfpSnapshot foreign = transition;
  foreign.viewmodel++;
  note_arm_draw_interruption(&foreign, rifle.world, 1008);
  const bool wrong_viewmodel = same_rifle_redraw_pending(&rifle, 1016);
  note_arm_draw_interruption(&transition, rifle.world, 1016);
  const bool matches = same_rifle_redraw_pending(&rifle, 1024);
  Units other = rifle;
  other.weapon_ref++;
  const bool wrong_weapon = same_rifle_redraw_pending(&other, 1024);
  other = rifle;
  other.rig++;
  const bool wrong_rig = same_rifle_redraw_pending(&other, 1024);
  other = rifle;
  other.avatar++;
  const bool wrong_avatar = same_rifle_redraw_pending(&other, 1024);
  const bool stale = same_rifle_redraw_pending(&rifle, 2600);
  const bool refreshed = advance_arm_redraw(&rifle, &transition, 1024);
  const bool reused = same_rifle_redraw_pending(&rifle, 1032);
  redraw_pose = (ArmRedraw){0};
  return matches && refreshed && !(idle || wrong_viewmodel || wrong_weapon || wrong_rig || wrong_avatar || stale || reused);
}

/* Aim can become active once the native reload has already started
 * bringing the wrist back. The fitted reach then follows the grip. */
static bool adjudicator_continues_late_aim_return(void) {
  const Units units = {0};
  TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  d.vis.adjudicator_vertical_grip = true;
  d.vis.entry_m = .102f;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  if (aimed_reload_departure(&units, true, true)) return false;
  memcpy(d.grip.aim_reload.carry, lowered, sizeof lowered);
  d.grip.aim_reload.has_carry = true;
  if (aimed_reload_departure(&units, false, true) || aimed_reload_departure(&units, true, false))
    return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  if (aimed_reload_departure(&units, true, true)) return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  d.vis.adjudicator_vertical_grip = false;
  if (aimed_reload_departure(&units, true, true)) return false;
  d.vis.adjudicator_vertical_grip = true;
  d.grip.aim_reload.departed = aimed_reload_departure(&units, true, true);
  if (!d.grip.aim_reload.departed) return false;

  /* The current native draw can be 32 mm ahead of the last submitted
   * pose. The first guided draw should continue the visible reach. */
  memcpy(d.grip.aim_reload.reload_pose, lowered, sizeof lowered);
  d.grip.aim_reload.reload_pose[0].values[13] += .134f;
  memcpy(arm, lowered, sizeof arm);
  arm[0].values[13] += .102f;
  const TfpGraftMatrix end = reach_wrist(lowered);
  float previous = .134f;
  for (unsigned frame = 0; frame < 50; ++frame) {
    d.now = 1000 + 8 * frame;
    mount.values[12] = .003f * frame;
    if (!aimed_reload_reach(&units, &mount, true, false, false, frame ? 0 : 992, .008, arm, &target, &result))
      return false;
    const TfpGraftMatrix wrist = reach_wrist(arm);
    const TfpGraftMatrix relative = tfp_graft_relative(&wrist, &mount);
    const float gap = grip_gap(relative.values + 12, end.values + 12);
    if (gap > previous + .0001f || (!frame && (gap < .120f || gap >= .133f))) return false;
    previous = gap;
  }
  d.vis.adjudicator_vertical_grip = false;
  return previous < .0001f && d.grip.aim_reload.planted;
}

/* A second Aim press while the seated wrist is still rotating toward hip
 * should turn it back from the displayed pose. */
static bool reverses_seated_turn(bool vertical_grip) {
  const Units units = {0};
  const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  TfpGraftMatrix from[3], to[3];
  memcpy(from, aimed, sizeof from);
  memcpy(to, lowered, sizeof to);
  if (vertical_grip) {
    double contact[3];
    tfp_grip_pose_in_hand(&tfp_vertical_grip_wrist, tfp_gf_handle_at, 1, contact);
    seat_custom(from, contact);
    seat_custom(to, contact);
  }
  const TfpGraftMatrix shoulder = reach_wrist(from);
  TfpGraftMatrix arm[3], target;
  TfpOffhandResult result;
  memset(&d.grip, 0, sizeof d.grip);
  memcpy(arm, from, sizeof arm);
  memcpy(d.grip.aim_reload.drawn, from, sizeof from);
  memcpy(d.grip.aim_reload.landing, from, sizeof from);
  memcpy(d.grip.aim_reload.hold, from, sizeof from);
  memcpy(d.grip.aim_reload.carry, to, sizeof to);
  d.grip.fingers.fitted_grasp = vertical_grip;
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

/* Reproduce the measured 88 mm approach key in a rotated fitting frame.
 * Verify the wrist, both bone lengths and one curl axis on each finger. */
static bool clears_fitted_handle(void) {
  const TfpGraftMatrix mount = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .08f,-.04f,.03f,1}};
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0};
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  TfpGraftMatrix arm[3];
  memcpy(arm, aimed, sizeof arm);
  const TfpGraftMatrix before = reach_wrist(arm);
  for (unsigned i = 0; i < 3; ++i)
    arm[0].values[12+i] += tfp_vertical_grip_wrist.values[12+i] - before.values[12+i];
  arm[0].values[12] += .088f;
  arm[0] = tfp_graft_product(&arm[0], &mount);
  const unsigned joints[3] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&pose[joints[i]], &arm[i]);
  const TfpGraftMatrix identity = {.values = {[0]=1,[5]=1,[10]=1,[15]=1}};
  for (unsigned f = 0; f < TFP_GF_FINGERS; ++f)
    for (unsigned k = 0; k < 3; ++k) {
      const unsigned j = 4+3*f+k;
      d.grip.fingers.joint[f][k] = j;
      tfp_graft_set_local(&pose[j], &identity);
    }
  apply_grip_return_pose(pose, &mount);
  for (unsigned i = 0; i < 3; ++i) {
    const TfpGraftMatrix next = tfp_graft_local_matrix(&pose[joints[i]]);
    if (i && memcmp(next.values+12, arm[i].values+12, 3*sizeof(float))) return false;
    arm[i] = next;
  }
  const TfpGraftMatrix after = reach_wrist(arm), in_grip = tfp_graft_relative(&after, &mount);
  const double offset[] = {.088+.0226, .0055, .0126};
  for (unsigned i = 0; i < 3; ++i)
    if (fabs(in_grip.values[12+i]-tfp_vertical_grip_wrist.values[12+i]-offset[i])>.0001) return false;
  const double curl[] = {-18.4,-8.6,-.5,-3.1,-10.4};
  for (unsigned f = 0; f < TFP_GF_FINGERS; ++f) {
    const TfpGraftLocal *digit = &pose[d.grip.fingers.joint[f][1]];
    const double radians = atan2(f == TFP_GF_THUMB ? digit->basis[1] : -digit->basis[2], digit->basis[0]);
    if (fabs(radians*180/TFP_OG_PI-curl[f])>.01) return false;
  }
  /* Seat the wrist on the rotated mount and start with extended digits.
   * The bolt cycle should keep the grasp without moving either arm bone. */
  const TfpGraftMatrix home = tfp_graft_product(&tfp_vertical_grip_wrist, &mount);
  for (unsigned i = 0; i < 3; ++i) arm[0].values[12+i] += home.values[12+i] - after.values[12+i];
  tfp_graft_set_local(&pose[joints[0]], &arm[0]);
  TfpGraftLocal saved_arm[3];
  for (unsigned i = 0; i < 3; ++i) saved_arm[i] = pose[joints[i]];
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  d.grip.fingers.ok = d.grip.fingers.fitted_grasp = true;
  d.grip.aim_reload.grip_return_at = 123;
  apply_grip_return_pose(pose, &mount);
  if (d.grip.aim_reload.grip_return_at != 123) return false;
  for (unsigned i = 0; i < 3; ++i)
    if (memcmp(&pose[joints[i]], &saved_arm[i], sizeof saved_arm[i])) return false;
  for (unsigned f = 0; f < TFP_GF_FINGERS; ++f)
    for (unsigned k = 0; k < 3; ++k)
      for (unsigned i = 0; i < 9; ++i)
        if (fabs(pose[d.grip.fingers.joint[f][k]].basis[i] - tfp_vertical_grip_digit[3*f+k][i]) > .0001)
          return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  apply_grip_return_pose(pose, &mount);
  if (d.grip.aim_reload.grip_return_at) return false;
  double sample[11];
  if (!grip_return_shape(52, true, sample) || fabs(sample[2] + .51) > .001 ||
      grip_return_shape(245, true, sample)) return false;
  return !grip_return_shape(0, false, sample) && !grip_return_shape(205, false, sample) && !grip_return_shape(NAN, true, sample);
}

/* Moving Penetrator reload with the fitted vertical grip, 107 ms before exit.
 * This middle fingertip crossed the fitting while the other hand worked. */
static bool returning_pad_stops_at_contact(void) {
  TfpGraftMatrix wrist = {{0.85589665f, -0.00890186f, 0.51707351f, 0.00000000f, 0.26545525f, 0.86564285f, -0.42449740f, 0.00000000f, -0.44382128f, 0.50058419f, 0.74326313f, 0.00000000f, -0.03746227f, 0.03647625f, -0.02618331f, 1.00000000f}};
  const TfpGraftMatrix middle[3] = {
    {{0.52259001f, 0.02618344f, -0.85218427f, 0.00000000f, -0.36457694f, 0.91040049f, -0.19560069f, 0.00000000f, 0.77070739f, 0.41290370f, 0.48531039f, 0.00000000f, 0.09521874f, -0.00886162f, -0.01617967f, 1.00000000f}},
    {{0.70999858f, 0.03628112f, -0.70327036f, 0.00000000f, -0.00107013f, 0.99872892f, 0.05044080f, 0.00000000f, 0.70420501f, -0.03506058f, 0.70913464f, 0.00000000f, 0.04119370f, 0.00001519f, 0.00000970f, 1.00000000f}},
    {{0.85448871f, 0.04595454f, -0.51743829f, 0.00000000f, 0.00066456f, 0.99598447f, 0.08954970f, 0.00000000f, 0.51947293f, -0.07686228f, 0.85102548f, 0.00000000f, 0.03693801f, -0.00001657f, -0.00000080f, 1.00000000f}}
  };
  const double degrees = tfp_pad_open_angle(TFP_GF_MIDDLE, middle, &wrist);
  if ((degrees < -4.5 || degrees > -2.5) || tfp_pad_clearance(TFP_GF_MIDDLE,middle,&wrist,0) >= -.4 ||
      tfp_pad_clearance(TFP_GF_MIDDLE,middle,&wrist,degrees) < -.25) return false;
  wrist.values[12] += .3f;
  return tfp_pad_open_angle(TFP_GF_MIDDLE,middle,&wrist) == 0;
}

static bool empty_liberator_return_keeps_its_correction(void) {
  memset(&d, 0, sizeof d);
  d.now = 1000;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  d.grip.fingers.wrapped_liberator_grip = true;
  note_grip_return_draw();
  d.grip.reload_start_ammo = RELOAD_AMMO_UNKNOWN;
  d.now = 1132;
  if (grip_return_end_ms() <= 132 || grip_return_pose_weight() != 1) return false;
  d.now = 1300;
  const double earlier = grip_return_pose_weight();
  d.now += 8;
  const double later = grip_return_pose_weight();
  if (!(earlier < 1 && later > 0 && earlier > later && earlier - later < .13)) return false;
  d.now = 1000 + grip_return_end_ms();
  if (grip_return_pose_weight() != 0) return false;
  d.grip.aim_reload.grip_return_at = 0;
  if (grip_return_end_ms() != 120 || grip_return_pose_weight() != 1) return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  note_grip_return_draw();
  if (grip_return_end_ms() != 120 || grip_return_pose_weight() != 1) return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  d.grip.fingers.wrapped_liberator_grip = false;
  note_grip_return_draw();
  return grip_return_end_ms() == 120 && grip_return_pose_weight() == 1;
}

static bool diligence_hip_return_fades_its_clearance(void) {
  memset(&d, 0, sizeof d);
  d.vis.diligence_vertical = true;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  d.now = 1000;
  note_grip_return_draw();
  d.now += DILIGENCE_RETURN_END_MS;
  if (grip_return_end_ms() <= DILIGENCE_RETURN_END_MS || grip_return_pose_weight() != 1) return false;
  d.now = 1300;
  const double first = grip_return_pose_weight();
  d.now += 8;
  const double next = grip_return_pose_weight();
  if (!(next > 0 && first < 1 && first > next && first - next < .15)) return false;
  d.now = 1000 + grip_return_end_ms();
  if (grip_return_pose_weight() != 0) return false;

  d.grip.aim_reload.reload_aimed = true;
  note_grip_return_draw();
  return grip_return_end_ms() == DILIGENCE_RETURN_END_MS;
}

/* The real ring pad passed just outside the grip in this empty reload.
 * A landmark attached rigidly to the nearest joint opened it too far. */
static bool empty_reload_keeps_ring_contact(void) {
  const TfpGraftMatrix wrist = {{0.94448590f, 0.21628849f, 0.24731719f, 0.00000000f, -0.14278162f, 0.94815511f, -0.28392521f, 0.00000000f, -0.29590377f, 0.23285033f, 0.92640197f, 0.00000000f, -0.05555926f, 0.02312807f, -0.00024996f, 1.00000000f}};
  const TfpGraftMatrix ring[3] = {
    {{0.73251441f, 0.24145636f, -0.63648999f, 0.00000000f, -0.44305596f, 0.87895414f, -0.17646239f, 0.00000000f, 0.51684084f, 0.41126028f, 0.75082591f, 0.00000000f, 0.09187902f, 0.01188278f, -0.02257433f, 1.00000000f}},
    {{0.95975156f, 0.07611977f, -0.27033381f, 0.00000000f, -0.07516264f, 0.99707332f, 0.01390117f, 0.00000000f, 0.27060237f, 0.00697457f, 0.96266596f, 0.00000000f, 0.03509670f, -0.00000258f, 0.00000089f, 1.00000000f}},
    {{0.99812703f, -0.02078213f, 0.05751723f, 0.00000000f, 0.02212833f, 0.99949305f, -0.02284404f, 0.00000000f, -0.05701256f, 0.02407102f, 0.99808307f, 0.00000000f, 0.03235029f, -0.00089503f, 0.00182349f, 1.00000000f}}
  };
  return tfp_pad_open_angle(TFP_GF_RING, ring, &wrist) == 0;
}

static bool straight_thumb_reacquires_its_carry_pose(void) {
  const TfpGraftMatrix identity = {.values = {[0]=1,[5]=1,[10]=1,[15]=1}};
  const TfpGraftMatrix curled = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .02f,0,0,1}};
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0};
  const unsigned arm[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  for (unsigned i = 0; i < 3; ++i) {
    tfp_graft_set_local(&pose[arm[i]], &identity);
    d.grip.fingers.joint[TFP_GF_THUMB][i] = 20 + i;
    tfp_graft_set_local(&pose[20+i], &identity);
  }
  remember_straight_thumb(pose, &identity, &identity);
  if (!d.grip.aim_reload.has_straight_thumb) return false;
  d.now = d.grip.aim_reload.grip_return_at = 100;
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&pose[20+i], &curled);
  pose[TFP_OG_HAND].position[0] = .2f;
  TfpGraftLocal original[TFP_GRAFT_JOINTS];
  memcpy(original, pose, sizeof original);
  return_straight_thumb(pose, &identity);
  if (memcmp(original, pose, sizeof pose)) return false;

  pose[TFP_OG_HAND].position[0] = .05f;
  memcpy(original, pose, sizeof original);
  return_straight_thumb(pose, &identity);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i) {
    if (i >= 20 && i <= 22) {
      if (pose[i].basis[0] != 1 || pose[i].basis[1] != 0 ||
          memcmp(pose[i].position, original[i].position, sizeof pose[i].position)) return false;
    } else if (memcmp(&pose[i], &original[i], sizeof pose[i])) return false;
  }
  d.now = 220;
  return_straight_thumb(original, &identity);
  if (original[20].basis[0] != 0 || original[20].basis[1] != 1) return false;
  d.grip.thumb_straight = true;
  tfp_arm_drive_set_grip_thumb(false);
  return !d.grip.aim_reload.has_straight_thumb;
}

static bool fitted_grasp_shares_non_thumb_fingers(void) {
  const TfpGraftMatrix joint = {.values = {[0]=1,[5]=1,[10]=1,[12]=.02f,[15]=1}};
  TfpGraftLocal straight[TFP_GRAFT_JOINTS] = {0}, wrapped[TFP_GRAFT_JOINTS] = {0};
  TfpGripFingers fingers = {.ok=true, .fitted_grasp=true, .thumb_along={0,1,0}, .handle_up={0,0,1}};
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      const unsigned index = 3 * digit + bone;
      fingers.joint[digit][bone] = index;
      tfp_graft_set_local(&straight[index], &joint);
      wrapped[index] = straight[index];
    }
  tfp_grip_fingers_close(&fingers, straight, 1, TFP_GF_THUMB_STRAIGHT);
  tfp_grip_fingers_close(&fingers, wrapped, 1, TFP_GF_THUMB_WRAPPED);
  for (unsigned digit = 0; digit < TFP_GF_THUMB; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      const unsigned index = fingers.joint[digit][bone];
      if (memcmp(&straight[index], &wrapped[index], sizeof straight[index])) return false;
    }
  const unsigned base = fingers.joint[TFP_GF_THUMB][0], tip = fingers.joint[TFP_GF_THUMB][2];
  return memcmp(straight[base].basis, wrapped[base].basis, sizeof straight[base].basis) &&
         straight[tip].basis[0] == 1 && straight[tip].position[0] == joint.values[12];
}

static bool diligence_keeps_a_clear_return_path(void) {
  const TfpGraftMatrix mount = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .08f,-.04f,.03f,1}};
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0}, original[TFP_GRAFT_JOINTS];
  TfpGraftMatrix arm[3];
  memcpy(arm, aimed, sizeof arm);
  const TfpGraftMatrix home = reach_wrist(arm);
  for (unsigned i = 0; i < 3; ++i)
    arm[0].values[12+i] += tfp_vertical_grip_wrist.values[12+i] - home.values[12+i];
  arm[0].values[12] += .060f;
  arm[0] = tfp_graft_product(&arm[0], &mount);
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&pose[joints[i]], &arm[i]);
  memcpy(original, pose, sizeof original);
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  d.now = 1120;
  d.grip.aim_reload.grip_return_at = 1000;
  d.grip.aim_reload.chambered_return = true;
  lift_diligence_return(pose, &mount);
  if (memcmp(original, pose, sizeof pose)) return false;
  d.vis.diligence_vertical = true;
  d.grip.aim_reload.chambered_return = false;
  lift_diligence_return(pose, &mount);
  if (memcmp(original, pose, sizeof pose)) return false;
  d.grip.aim_reload.chambered_return = true;
  const TfpGraftMatrix was = reach_wrist(arm);
  lift_diligence_return(pose, &mount);
  for (unsigned i = 0; i < 3; ++i) {
    const TfpGraftMatrix next = tfp_graft_local_matrix(&pose[joints[i]]);
    if (i && memcmp(next.values + 12, arm[i].values + 12, 3*sizeof(float))) return false;
    arm[i] = next;
  }
  const TfpGraftMatrix wrist = reach_wrist(arm), before = tfp_graft_relative(&was, &mount), after = tfp_graft_relative(&wrist, &mount);
  d.vis.diligence_vertical = false;
  d.grip.aim_reload.chambered_return = false;
  d.grip.aim_reload.grip_return_at = 0;
  return fabs(after.values[13] - before.values[13] - .041) < .0005 &&
      fabs(after.values[12] - before.values[12]) < .0005 && fabs(after.values[14] - before.values[14]) < .0005 &&
      diligence_return_lift(.267, 0) == 0 && diligence_return_lift(.002, 0) == 0 &&
      fabs(diligence_return_lift(.060, 185) - .0205) < .00001 && diligence_return_lift(.060, 210) == 0;
}

static bool empty_handoff_stays_seated(const float *learned_wrist, bool fitted_grasp) {
  const TfpGraftMatrix mount = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .08f,-.04f,.03f,1}};
  const TfpGraftMatrix identity = {.values = {[0]=1,[5]=1,[10]=1,[15]=1}};
  const TfpGraftMatrix open_finger = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, 0,0,0,1}};
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  TfpGraftLocal seated[TFP_GRAFT_JOINTS] = {0}, pose[TFP_GRAFT_JOINTS];
  TfpGraftMatrix arm[3];
  memcpy(arm, aimed, sizeof arm);
  const TfpGraftMatrix before = reach_wrist(arm);
  const float *reference = learned_wrist ? learned_wrist : tfp_vertical_grip_wrist.values + 12;
  d.vis.adjudicator_vertical_grip = learned_wrist != NULL;
  d.grip.fingers.fitted_grasp = fitted_grasp;
  for (unsigned i = 0; i < 3; ++i)
    arm[0].values[12+i] += reference[i] - before.values[12+i];
  if (learned_wrist) memcpy(d.grip.aim_reload.hold, arm, sizeof arm);
  arm[0] = tfp_graft_product(&arm[0], &mount);
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&seated[joints[i]], &arm[i]);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      const unsigned index = 4 + 3*digit + bone;
      d.grip.fingers.joint[digit][bone] = index;
      tfp_graft_set_local(&seated[index], &identity);
    }
  memcpy(pose, seated, sizeof pose);
  for (d.now = 1000; d.now <= 1024; d.now += 8) {
    empty_grip_tick(true, true, RELOAD_AMMO_EMPTY);
    keep_empty_grip_hold(pose, &mount);
  }
  if (d.grip.aim_reload.empty_hold.seated) return false;
  if (learned_wrist) {
    d.grip.aim_reload.has_hold = false;
    for (d.now = 1032; d.now <= 1056; d.now += 8) {
      empty_grip_tick(true, true, RELOAD_AMMO_CHAMBERED);
      keep_empty_grip_hold(pose, &mount);
    }
    if (d.grip.aim_reload.empty_hold.seated) return false;
    d.grip.aim_reload.has_hold = true;
  }
  const uint64_t returned = d.now;
  for (; d.now <= returned + 16; d.now += 8) {
    empty_grip_tick(true, true, RELOAD_AMMO_CHAMBERED);
    keep_empty_grip_hold(pose, &mount);
  }
  if (!d.grip.aim_reload.empty_hold.seated) return false;

  if (learned_wrist && fitted_grasp) {
    pose[joints[0]].position[0] += .001f;
    const float stable_position = pose[joints[0]].position[0];
    keep_empty_grip_hold(pose, &mount);
    if (pose[joints[0]].position[0] != stable_position) return false;
  }
  d.grip.aim_reload.has_hold = false;
  const uint64_t reload_end = d.now + 16;
  for (; d.now <= reload_end + 64; d.now += 16) {
    empty_grip_tick(true, d.now < reload_end, RELOAD_AMMO_CHAMBERED);
    memcpy(pose, seated, sizeof pose);
    pose[joints[0]].position[0] += .08f;
    tfp_graft_set_local(&pose[4], &open_finger);
    pose[35].position[0] = .12f;
    keep_empty_grip_hold(pose, &mount);
    if (fabsf(pose[joints[0]].position[0] - seated[joints[0]].position[0]) > .0001f ||
        pose[4].basis[0] < .999f || pose[35].position[0] != .12f) return false;
  }
  for (; d.now <= reload_end + 288; d.now += 16) {
    empty_grip_tick(true, false, RELOAD_AMMO_UNKNOWN);
    memcpy(pose, seated, sizeof pose);
    keep_empty_grip_hold(pose, &mount);
  }
  if (d.grip.aim_reload.empty_hold.seated) return false;
  empty_grip_tick(false, false, RELOAD_AMMO_UNKNOWN);
  d.vis.adjudicator_vertical_grip = false;
  d.grip.fingers.fitted_grasp = false;
  return !grip_return_active();
}

static bool diligence_empty_approach_tracks_the_fitting(void) {
  const TfpGraftMatrix mount = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .08f,-.04f,.03f,1}};
  const TfpGraftMatrix thumb = {.values = {[0]=1,[5]=1,[10]=1,[12]=.021f,[13]=.003f,[15]=1}};
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND}, thumb_joint = 18;
  TfpGraftMatrix arm[3];
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0}, start[TFP_GRAFT_JOINTS];
  memcpy(arm, aimed, sizeof arm);
  const TfpGraftMatrix initial = reach_wrist(arm);
  for (unsigned i = 0; i < 3; ++i)
    arm[0].values[12+i] += tfp_vertical_grip_wrist.values[12+i] - initial.values[12+i];
  arm[0].values[12] += .102f;
  arm[0] = tfp_graft_product(&arm[0], &mount);
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&pose[joints[i]], &arm[i]);
  tfp_graft_set_local(&pose[thumb_joint], &thumb);
  memcpy(start, pose, sizeof start);
  const TfpGraftMatrix before = reach_wrist(arm), local_before = tfp_graft_relative(&before, &mount);
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  d.grip.fingers.joint[TFP_GF_THUMB][0] = thumb_joint;
  guide_diligence_empty_approach(pose, &mount);
  if (memcmp(start, pose, sizeof pose)) return false;
  d.grip.aim_reload.empty_hold.chambered = true;
  d.grip.aim_reload.empty_hold.seated = true;
  guide_diligence_empty_approach(pose, &mount);
  if (memcmp(start, pose, sizeof pose)) return false;
  d.grip.aim_reload.empty_hold.seated = false;
  guide_diligence_empty_approach(pose, &mount);
  d.grip.aim_reload.empty_hold.chambered = false;
  for (unsigned i = 0; i < 3; ++i) {
    const TfpGraftMatrix next = tfp_graft_local_matrix(&pose[joints[i]]);
    if (i && memcmp(next.values + 12, arm[i].values + 12, 3*sizeof(float))) return false;
    arm[i] = next;
  }
  const TfpGraftMatrix after = reach_wrist(arm), local_after = tfp_graft_relative(&after, &mount);
  const double expected[] = {-.021084, .02394, -.006636};
  for (unsigned i = 0; i < 3; ++i)
    if (fabs(local_after.values[12+i] - local_before.values[12+i] - expected[i]) > .0005) return false;
  const TfpOgFrame old_wrist = tfp_og_frame(&local_before), new_wrist = tfp_og_frame(&local_after);
  const double turn = tfp_og_angle(old_wrist.r, new_wrist.r)*180/TFP_OG_PI;
  double offset[7];
  return tfp_graft_rigid(&local_after) && !diligence_empty_approach(2, offset) && !diligence_empty_approach(220, offset) &&
      fabs(turn - hypot(3.48, .87)) < .05 &&
      fabs(pose[thumb_joint].basis[0] - cos(11.44*TFP_OG_PI/180)) < .0001 &&
      !memcmp(pose[thumb_joint].position, start[thumb_joint].position, 3*sizeof(float)) &&
      !memcmp(&pose[thumb_joint+1], &start[thumb_joint+1], sizeof pose[thumb_joint+1]);
}

static bool diligence_departure_requires_the_initial_empty_reload(void) {
  memset(&d, 0, sizeof d);
  d.vis.diligence_vertical = true;
  d.grip.fingers.fitted_grasp = true;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  if (diligence_departure_active()) return false;
  empty_grip_tick(true, true, RELOAD_AMMO_EMPTY);
  if (!diligence_departure_active()) return false;
  d.on = true;
  if (!diligence_departure_active()) return false;
  d.grip.aim_reload.reload_aimed = true;
  if (!diligence_departure_active()) return false;
  d.grip.aim_reload.reload_aimed = false;
  d.grip.aim_reload.grip_return_at = 1;
  if (diligence_departure_active()) return false;
  d.grip.aim_reload.grip_return_at = 0;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  const bool correct = !diligence_departure_active();
  memset(&d, 0, sizeof d);
  return correct;
}

static bool diligence_departure_rejoins_before_magazine_moves(void) {
  static const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  /* Grip-space wrist positions from an empty reload at 30 FPS. */
  static const float path[][3] = {
    {.006f,.019f,.010f}, {.027f,.017f,.016f}, {-.004f,.046f,.019f},
    {-.128f,.090f,-.016f}, {-.209f,.093f,-.078f}, {-.219f,.084f,-.103f},
    {-.229f,.079f,-.119f}, {-.237f,.079f,-.125f}, {-.239f,.077f,-.127f},
    {-.239f,.076f,-.126f},
  };
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  const TfpGraftMatrix base = reach_wrist(aimed);
  TfpGraftMatrix previous = {0};
  memset(&d.grip, 0, sizeof d.grip);
  d.on = false;
  d.grip.aim_reload.empty_hold.reloading = true;
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      d.grip.fingers.joint[digit][bone] = 6 + 3*digit + bone;

  for (unsigned frame = 0; frame < sizeof path/sizeof *path; ++frame) {
    TfpGraftLocal target[TFP_GRAFT_JOINTS] = {0};
    for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i)
      tfp_graft_set_local(&target[i], &mount);
    for (unsigned i = 0; i < 3; ++i) {
      tfp_graft_set_local(&target[joints[i]], &aimed[i]);
      target[TFP_OG_UPPER].position[i] += path[frame][i] - base.values[12 + i];
    }
    d.now = 1000 + frame * 33;
    /* Raising aim after the hand starts moving must retain the pace. */
    pace_diligence_departure(target, &mount, frame < 3);
    const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[joints[0]]),
        tfp_graft_local_matrix(&target[joints[1]]), tfp_graft_local_matrix(&target[joints[2]])};
    const TfpGraftMatrix shown = reach_wrist(arm);
    if (frame > 0 && grip_gap(shown.values + 12, previous.values + 12) > .076f) return false;
    if ((frame <= 2 || frame >= 8) && grip_gap(shown.values + 12, path[frame]) > .001f) return false;
    if (frame == 3 && grip_gap(shown.values + 12, path[frame]) < .055f) return false;
    previous = shown;
  }
  return d.grip.reload_arm_pace.timing.departure.history.finished;
}

static bool diligence_empty_reload_releases_early_aim(void) {
  memset(&d.grip, 0, sizeof d.grip);
  d.vis.diligence_vertical = true;
  d.grip.fingers.fitted_grasp = true;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  d.grip.aim_reload.reload_aimed = d.grip.aim_reload.departed = true;
  release_diligence_aim_before_bolt(true, true);
  if (!d.grip.aim_reload.reload_aimed) return false;
  release_diligence_aim_before_bolt(true, false);
  if (d.grip.aim_reload.reload_aimed || d.grip.aim_reload.departed) return false;
  d.grip.aim_reload.reload_aimed = true;
  d.grip.aim_reload.empty_hold.chambered = true;
  release_diligence_aim_before_bolt(true, false);
  return d.grip.aim_reload.reload_aimed;
}

static bool diligence_aimed_departure_clears_before_magazine_reach(void) {
  static const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  const float departing[] = {.0319f, .0248f, .0237f};
  const TfpGraftMatrix wrist = reach_wrist(aimed);
  TfpGraftLocal stock[TFP_GRAFT_JOINTS] = {0}, posed[TFP_GRAFT_JOINTS];
  memset(&d, 0, sizeof d);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i)
    tfp_graft_set_local(&stock[i], &mount);
  for (unsigned axis = 0; axis < 3; ++axis) {
    tfp_graft_set_local(&stock[joints[axis]], &aimed[axis]);
    stock[TFP_OG_UPPER].position[axis] += departing[axis] - wrist.values[12 + axis];
  }
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      d.grip.fingers.joint[digit][bone] = 6 + 3*digit + bone;
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  DiligenceDeparturePace *pace = &d.grip.reload_arm_pace.timing.departure;
  pace->reload_at = 1000;
  d.now = 1024;
  memcpy(posed, stock, sizeof posed);
  clear_aimed_diligence_departure(posed, &mount);
  if (memcmp(posed, stock, sizeof posed)) return false;
  pace->began_aiming = true;
  clear_aimed_diligence_departure(posed, &mount);
  const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&posed[joints[0]]),
      tfp_graft_local_matrix(&posed[joints[1]]), tfp_graft_local_matrix(&posed[joints[2]])};
  const TfpGraftMatrix shown = reach_wrist(arm);
  if (shown.values[14] - departing[2] < .002f || grip_gap(shown.values + 12, departing) > .012f) return false;
  /* On the first release draw the fingers open with the wrist still seated. */
  const unsigned thumb = d.grip.fingers.joint[TFP_GF_THUMB][0];
  for (unsigned axis = 0; axis < 3; ++axis)
    stock[TFP_OG_UPPER].position[axis] += tfp_vertical_grip_wrist.values[12+axis] - departing[axis];
  memcpy(posed, stock, sizeof posed);
  d.now = pace->reload_at;
  clear_aimed_diligence_departure(posed, &mount);
  if (memcmp(posed, stock, thumb * sizeof *stock) ||
      memcmp(posed[thumb].position, stock[thumb].position, sizeof stock[thumb].position) ||
      fabs(posed[thumb].basis[1] - sin(-4 * TFP_OG_PI / 180)) > .001) return false;
  d.now = 1215;
  memcpy(posed, stock, sizeof posed);
  clear_aimed_diligence_departure(posed, &mount);
  return !memcmp(posed, stock, sizeof posed);
}

static bool diligence_bolt_pass_slows_and_rejoins(bool aim_mid_pass) {
  static const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  /* Consecutive 30 FPS samples of the wrist after the empty bolt closes. */
  static const float path[][3] = {
    {.070f,.026f,-.204f}, {.063f,.064f,-.180f}, {.015f,.137f,-.074f},
    {-.010f,.087f,-.029f}, {-.035f,.018f,-.017f}, {-.046f,.003f,-.016f},
    {-.045f,.003f,-.016f}, {-.082f,.006f,-.063f}, {-.107f,-.006f,-.097f}
  };
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  TfpGraftMatrix prior = {0};
  const TfpGraftMatrix base = reach_wrist(aimed);
  memset(&d.grip, 0, sizeof d.grip);
  d.grip.fingers.fitted_grasp = true;
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      d.grip.fingers.joint[digit][bone] = 6 + 3*digit + bone;

  for (unsigned frame = 0; frame < sizeof path/sizeof *path; ++frame) {
    TfpGraftLocal target[TFP_GRAFT_JOINTS] = {0};
    for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i)
      tfp_graft_set_local(&target[i], &mount);
    for (unsigned i = 0; i < 3; ++i) {
      tfp_graft_set_local(&target[joints[i]], &aimed[i]);
      target[TFP_OG_UPPER].position[i] += path[frame][i] - base.values[12 + i];
    }
    d.now = 1000 + 33*frame;
    if (frame == 0) {
      pace_diligence_bolt_pass(target, &mount);
      if (d.grip.reload_arm_pace.timing.bolt.start) return false;
      d.grip.aim_reload.empty_hold.chambered = true;
      d.grip.aim_reload.empty_hold.seated = true;
      pace_diligence_bolt_pass(target, &mount);
      if (d.grip.reload_arm_pace.timing.bolt.start) return false;
      d.grip.aim_reload.empty_hold.seated = false;
    }
    d.grip.aim_reload.reload_aimed = aim_mid_pass && frame >= 4;
    pace_diligence_bolt_pass(target, &mount);
    const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[joints[0]]),
        tfp_graft_local_matrix(&target[joints[1]]), tfp_graft_local_matrix(&target[joints[2]])};
    const TfpGraftMatrix shown = reach_wrist(arm);
    if (frame && grip_gap(shown.values + 12, prior.values + 12) > .085f) return false;
    if ((frame == 0 || frame >= 7) && grip_gap(shown.values + 12, path[frame]) > .001f) return false;
    if (frame == 2 && grip_gap(shown.values + 12, path[frame]) < .060f) return false;
    prior = shown;
  }
  return d.grip.reload_arm_pace.timing.bolt.finished && d.grip.reload_arm_pace.timing.bolt.merge;
}

static bool liberator_departure_waits_for_release(void) {
  memset(&d, 0, sizeof d);
  d.now = 1000;
  d.vis.on = true;
  d.grip.fingers.fitted_grasp = d.grip.fingers.wrapped_liberator_grip = true;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  d.grip.reload_retention = TFP_RELOAD_GRIP_RETAINED;
  if (liberator_magazine_reaching()) return false;
  d.grip.reload_retention = TFP_RELOAD_GRIP_RELEASED;
  d.grip.aim_reload.reload_aimed = true;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  if (liberator_magazine_reaching()) return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  if (!liberator_magazine_reaching()) return false;
  d.grip.aim_reload.reload_aimed = false;
  if (!liberator_magazine_reaching()) return false;

  const float *seated = tfp_vertical_grip_wrist.values + 12;
  const float loose[] = {seated[0] - .007f, seated[1], seated[2]};
  /* First unseated draw from the 120 FPS Steady Arms off capture. */
  const float across_handle[] = {-.0086f, .0415f, .0305f};
  const float passing[] = {-.091f, .068f, -.025f};
  const float near_magazine[] = {-.315f, .035f, -.100f};
  double offset[11] = {0};
  if (liberator_magazine_reach_offset(seated, true, offset) ||
      !liberator_magazine_reach_offset(loose, false, offset) || offset[2] < 35 || fabs(offset[3]) > 4 ||
      !liberator_magazine_reach_offset(passing, false, offset) || offset[0] > -40 ||
      liberator_magazine_reach_offset(near_magazine, true, offset)) return false;
  if (!liberator_magazine_reach_offset(across_handle, false, offset) || offset[1] >= 0 || offset[2] <= 14) return false;
  float released[3];
  for (unsigned axis = 0; axis < 3; ++axis) released[axis] = across_handle[axis] + (float)(offset[axis] * .001);
  if (grip_gap(released, seated) > .052f) return false;
  /* The native first wrist step is 15 mm on this chambered, moving reload.
   * Keep the palm close to that path while the fingers uncurl. */
  const float first_release[] = {-.0037f, .0110f, .0187f};
  if (!liberator_magazine_reach_offset(first_release, true, offset)) return false;
  for (unsigned axis = 0; axis < 3; ++axis) released[axis] = first_release[axis] + (float)(offset[axis] * .001);
  if (grip_gap(released, seated) > .025f || offset[6 + TFP_GF_INDEX] > -5 || offset[6 + TFP_GF_THUMB] != 0)
    return false;
  const float low_release[] = {-.00002f, .02023f, .00461f};
  if (!liberator_magazine_reach_offset(low_release, true, offset) || offset[6 + TFP_GF_INDEX] > -4.2 ||
      offset[6 + TFP_GF_THUMB] != 0) return false;
  const float rising_release[] = {-.0038f, .0066f, .0321f};
  if (!liberator_magazine_reach_offset(rising_release, true, offset) || offset[2] >= -.003 ||
      offset[6 + TFP_GF_THUMB] != 0) return false;
  /* At 30 FPS this first lifted pose brushed the handle sideways. */
  const float shallow_release[] = {-.0019382f, .0302346f, -.0024042f};
  if (!liberator_magazine_reach_offset(shallow_release, true, offset) || offset[0] > -5.2 ||
      offset[0] < -5.4 || offset[6 + TFP_GF_THUMB] != 0) return false;
  if (!liberator_magazine_reach_offset(passing, true, offset) || offset[6 + TFP_GF_INDEX] != 0) return false;

  d.grip.reload_arm_pace.timing.liberator.reach_at = d.now;
  d.grip.aim_reload.reload_aimed = true;
  d.now += LIBERATOR_GRIP_RELEASE_FADE_MS;
  if (!liberator_magazine_reaching()) return false;
  d.now += LIBERATOR_GRIP_RELEASE_END_MS - LIBERATOR_GRIP_RELEASE_FADE_MS;
  if (liberator_magazine_reaching()) return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_UNKNOWN;
  d.now -= 1;
  return !liberator_magazine_reaching();
}

static bool penetrator_empty_reload_releases_the_grasp(void) {
  memset(&d, 0, sizeof d);
  d.now = 1000;
  d.vis.on = d.vis.penetrator_vertical = d.grip.fingers.fitted_grasp = true;
  d.on = true;
  if (!reload_follows_unplanted_grip(true) || reload_follows_unplanted_grip(false)) return false;
  d.plant.arm[0].share = .99f;
  if (reload_follows_unplanted_grip(true)) return false;
  d.plant.arm[0].share = 0;
  d.on = false;
  if (!reload_follows_unplanted_grip(false)) return false;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  d.grip.reload_retention = TFP_RELOAD_GRIP_RETAINED;
  if (liberator_magazine_reaching()) return false;
  d.grip.reload_retention = TFP_RELOAD_GRIP_RELEASED;
  if (!liberator_magazine_reaching()) return false;
  d.grip.aim_reload.reload_aimed = true;
  if (!liberator_magazine_reaching()) return false;
  d.grip.aim_reload.reload_aimed = false;
  d.grip.thumb_straight = true;
  if (liberator_magazine_reaching()) return false;
  d.grip.thumb_straight = false;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  if (liberator_magazine_reaching()) return false;

  const float *held = tfp_vertical_grip_wrist.values + 12;
  const float opening[] = {-.00805f, -.00061f, .0267f};
  const float high_opening[] = {.00446f, .05127f, .04339f};
  const float aimed_crossing[] = {-.01121f, .06755f, .02682f};
  const float aimed_shallow[] = {-.00026f, .01697f, .01511f};
  const float magazine[] = {-.165f, .015f, .030f};
  double offset[11] = {0};
  if (penetrator_magazine_reach_offset(held, false, offset) ||
      !penetrator_magazine_reach_offset(opening, false, offset) ||
      offset[2] <= 0 || offset[6 + TFP_GF_MIDDLE] >= 0 || offset[6 + TFP_GF_THUMB] >= 0 ||
      penetrator_magazine_reach_offset(magazine, false, offset)) return false;
  if (!penetrator_magazine_reach_offset(high_opening, false, offset) ||
      offset[2] >= 8 || offset[6 + TFP_GF_THUMB] > -16) return false;
  double aimed_offset[11] = {0};
  if (!penetrator_magazine_reach_offset(aimed_crossing, false, offset) ||
      !penetrator_magazine_reach_offset(aimed_crossing, true, aimed_offset) ||
      memcmp(offset, aimed_offset, 6 * sizeof *offset) ||
      aimed_offset[6 + TFP_GF_INDEX] >= offset[6 + TFP_GF_INDEX] - 10 ||
      aimed_offset[6 + TFP_GF_THUMB] >= offset[6 + TFP_GF_THUMB]) return false;
  memset(aimed_offset, 0, sizeof aimed_offset);
  return penetrator_magazine_reach_offset(aimed_shallow, true, aimed_offset) &&
      aimed_offset[6 + TFP_GF_PINKY] < -4;
}

static bool penetrator_release_starts_from_the_seated_carry(void) {
  const Units units = {.weapon = 1, .weapon_ref = 2};
  const TfpGraftMatrix socket = {.values = {[0] = 1, [5] = 1, [10] = 1, [15] = 1}};
  const unsigned socket_joint = TFP_GRAFT_JOINTS - 1;
  TfpGraftLocal native[TFP_GRAFT_JOINTS] = {0}, seated[TFP_GRAFT_JOINTS], shown[TFP_GRAFT_JOINTS];
  memset(&d, 0, sizeof d);
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i) {
    d.map.fp[i] = i < 40 ? i + 10 : i == 40 ? 58 : TFP_GRAFT_RIG_SOCKET;
    d.map.parent[i] = TFP_GRAFT_RIG_ROOT;
    tfp_graft_set_local(&native[i], &socket);
  }
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  tfp_graft_set_local(&native[TFP_OG_HAND], &tfp_vertical_grip_wrist);
  memcpy(seated, native, sizeof seated);
  native[TFP_OG_HAND].position[1] -= .145f;
  d.vis.on = d.vis.penetrator_vertical = d.vis.has_entry_wrist = true;
  d.vis.grip = d.plant.fitted_grip = 3;
  d.vis.grip_ref = d.plant.fitted_ref = 4;
  d.vis.grip_node = d.plant.fitted_node = 8;
  d.grip.fingers.fitted_grasp = true;
  d.grip.reload_home = .145f;
  d.grip.reload_start_ammo = RELOAD_AMMO_EMPTY;
  d.grip.reload_retention = TFP_RELOAD_GRIP_RELEASED;
  /* The grip solver just yielded its settled-grip record to the reload. */
  d.plant.units = units;
  d.plant.has_support_grip = d.plant.support_following = d.plant.arm[0].has = true;
  d.plant.arm[0].share = .99f;
  d.plant.arm[0].wrist = tfp_vertical_grip_wrist;
  d.plant.at = 1000;
  d.now = 1010;
  store_plant_locals(0, seated, &socket);
  plant_pose(&units, false, false, true, native, shown);
  if (d.plant.support_release != PLANT_SUPPORT_RELOAD ||
      grip_gap(shown[TFP_OG_HAND].position, seated[TFP_OG_HAND].position) > .0001f ||
      memcmp(&shown[socket_joint], &native[socket_joint], sizeof shown[socket_joint])) return false;
  d.now += 8;
  d.vis.entry_wrist[1] -= .015f;
  native[TFP_OG_HAND].position[1] -= .015f;
  plant_pose(&units, false, false, true, native, shown);
  return d.plant.arm[0].share < 1 &&
      grip_gap(shown[TFP_OG_HAND].position, seated[TFP_OG_HAND].position) > .001f;
}

static bool penetrator_free_reach_stays_between_contacts(void) {
  const double fade = penetrator_free_reach_weight(143, 33);
  return penetrator_free_reach_weight(100, 8) == 0 &&
      penetrator_free_reach_weight(100, 65) == 0 &&
      penetrator_free_reach_weight(33, 33) == 0 &&
      penetrator_free_reach_weight(151, 33) == 0 &&
      penetrator_free_reach_clearance(0) == 0 &&
      penetrator_free_reach_clearance(-.34f) == 0 &&
      penetrator_free_reach_clearance(-.16f) == 1 &&
      penetrator_free_reach_weight(135, 33) == 1 && fade > 0 && fade < 1;
}

static bool liberator_magazine_release_rejoins_before_the_next_reach(bool empty, bool smaller_step) {
  static const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  static const float path[][3] = {
    {-.348f,.051f,-.233f}, {-.373f,.014f,-.256f}, {-.392f,.191f,-.192f},
    {-.473f,.220f,-.114f}, {-.512f,.231f,-.077f}, {-.517f,.236f,-.070f},
    {-.519f,.235f,-.068f}, {-.518f,.206f,-.054f}, {-.515f,.204f,-.052f},
    {-.512f,.203f,-.050f}, {-.509f,.201f,-.048f}
  };
  static const float smaller_release[][3] = {
    {-.348f,.051f,-.233f}, {-.350f,.137f,-.248f}, {-.403f,.224f,-.202f},
    {-.479f,.235f,-.118f}, {-.498f,.242f,-.092f}
  };
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  const TfpGraftMatrix base = reach_wrist(aimed);
  TfpGraftMatrix previous = {0};
  memset(&d, 0, sizeof d);
  d.grip.reload_start_ammo = empty ? RELOAD_AMMO_EMPTY : RELOAD_AMMO_CHAMBERED;
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      d.grip.fingers.joint[digit][bone] = 6 + 3*digit + bone;
  for (unsigned i = 0; i < sizeof path/sizeof *path; ++i) {
    const float *wrist = smaller_step && i < sizeof smaller_release/sizeof *smaller_release ? smaller_release[i] : path[i];
    TfpGraftLocal target[TFP_GRAFT_JOINTS] = {0};
    for (unsigned joint = 0; joint < TFP_GRAFT_JOINTS; ++joint)
      tfp_graft_set_local(&target[joint], &mount);
    for (unsigned axis = 0; axis < 3; ++axis) {
      tfp_graft_set_local(&target[joints[axis]], &aimed[axis]);
      target[TFP_OG_UPPER].position[axis] += wrist[axis] - base.values[12 + axis];
    }
    d.now = 1000 + i*33;
    pace_liberator_magazine_release(target, &mount);
    const TfpGraftMatrix arm[] = {tfp_graft_local_matrix(&target[joints[0]]),
        tfp_graft_local_matrix(&target[joints[1]]), tfp_graft_local_matrix(&target[joints[2]])};
    const TfpGraftMatrix shown = reach_wrist(arm);
    const float departure = grip_gap(shown.values + 12, wrist);
    if ((!empty || i < 2 || i > 8) && departure > .001f) return false;
    if (empty && i >= 2 && grip_gap(shown.values + 12, previous.values + 12) > .125f) return false;
    if (empty && i == 2 && departure < (smaller_step ? .008f : .055f)) return false;
    previous = shown;
  }
  const ReloadPaceTiming *history = &d.grip.reload_arm_pace.timing.liberator.history;
  return empty ? history->start && history->finished : !history->start;
}

static bool liberator_keeps_the_grasp_until_the_wrist_lifts(bool chambered) {
  static const TfpGraftMatrix mount = {.values = {[0]=1, [5]=1, [10]=1, [15]=1}};
  const unsigned arm[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0};
  memset(&d, 0, sizeof d);
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  d.grip.reload_start_ammo = chambered ? RELOAD_AMMO_CHAMBERED : RELOAD_AMMO_EMPTY;
  for (unsigned joint = 0; joint < 3; ++joint) tfp_graft_set_local(&pose[arm[joint]], &aimed[joint]);
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      const unsigned joint = 6 + 3 * digit + bone;
      d.grip.fingers.joint[digit][bone] = joint;
      tfp_graft_set_local(&pose[joint], &mount);
    }
  tfp_fitted_grip_fingers(&d.grip.fingers, pose, 1, TFP_GF_FINGERS);
  const unsigned thumb = d.grip.fingers.joint[TFP_GF_THUMB][0];
  const TfpGraftLocal seated_thumb = pose[thumb];
  for (unsigned frame = 0; frame < 3; ++frame) {
    TfpGraftMatrix wrist = tfp_vertical_grip_wrist;
    wrist.values[12] -= frame < 2 ? .0005f * frame : .012f;
    TfpGraftLocal draw[TFP_GRAFT_JOINTS];
    memcpy(draw, pose, sizeof draw);
    plant_arm_to_wrist(0, &wrist, &mount, draw, -1, true, 0, NULL);
    tfp_graft_set_local(&draw[thumb], &mount);
    d.now = 1000 + 8 * frame;
    guide_liberator_magazine_reach(draw, &mount);
    ReloadArmSample shown;
    read_reload_arm_sample(&shown, draw, &mount);
    const float distance = grip_gap(shown.wrist.values + 12, tfp_vertical_grip_wrist.values + 12);
    const TfpGraftMatrix expected = tfp_graft_local_matrix(&seated_thumb);
    const TfpGraftMatrix actual = tfp_graft_local_matrix(&draw[thumb]);
    float position, rotation;
    apart(&expected, &actual, &position, &rotation);
    if (frame < 2 ? rotation > .05f || distance > .0002f : rotation < 1 || distance < .010f)
      return false;
  }
  if (!chambered) {
    const float travel[] = {-.040f, -.200f};
    for (unsigned sample = 0; sample < sizeof travel / sizeof travel[0]; ++sample) {
      TfpGraftMatrix wrist = tfp_vertical_grip_wrist;
      wrist.values[12] = travel[sample];
      wrist.values[14] += .045f;
      TfpGraftLocal native[TFP_GRAFT_JOINTS];
      memcpy(native, pose, sizeof native);
      plant_arm_to_wrist(0, &wrist, &mount, native, -1, true, 0, NULL);
      TfpGraftLocal steady[TFP_GRAFT_JOINTS];
      memcpy(steady, native, sizeof steady);
      d.now = 1066 + 34 * sample;
      d.on = true;
      guide_liberator_magazine_reach(steady, &mount);
      d.on = false;
      guide_liberator_magazine_reach(native, &mount);
      ReloadArmSample guided, control;
      read_reload_arm_sample(&guided, native, &mount);
      read_reload_arm_sample(&control, steady, &mount);
      const float advance = control.wrist.values[12] - guided.wrist.values[12];
      if (sample == 0 ? advance < .020f || advance > .0321f : fabsf(advance) > .0002f)
        return false;
    }
  }
  return true;
}

static bool liberator_tactical_pace_preserves_magazine_contact(unsigned interval) {
  static const TfpGraftMatrix mount = {.values = {[0]=1, [5]=1, [10]=1, [15]=1}};
  const unsigned arm[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0};
  memset(&d, 0, sizeof d);
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  d.grip.reload_start_ammo = RELOAD_AMMO_CHAMBERED;
  d.grip.reload_arm_pace.timing.liberator.reach_at = 1000;
  for (unsigned j = 0; j < 3; ++j) tfp_graft_set_local(&pose[arm[j]], &aimed[j]);
  static const float free_reach[][3] = {{-.160f,.030f,.050f}, {-.310f,.065f,-.060f}, {-.351f,.062f,-.178f}};
  ReloadArmSample previous;
  for (unsigned draw = 0; draw < 3; ++draw) {
    TfpGraftLocal target[TFP_GRAFT_JOINTS];
    memcpy(target, pose, sizeof target);
    TfpGraftMatrix wanted = tfp_vertical_grip_wrist;
    memcpy(wanted.values + 12, free_reach[draw], 3*sizeof(float));
    plant_arm_to_wrist(0, &wanted, &mount, target, -1, true, 0, NULL);
    ReloadArmSample raw, shown;
    read_reload_arm_sample(&raw, target, &mount);
    d.now = draw < 2 ? 1066 + draw*interval : 1132;
    pace_liberator_tactical_reach(target, &mount);
    read_reload_arm_sample(&shown, target, &mount);
    if (draw == 1 && interval >= 26) {
      const float raw_step = grip_gap(raw.wrist.values + 12, previous.wrist.values + 12);
      const float trimmed = grip_gap(raw.wrist.values + 12, shown.wrist.values + 12);
      if (!(raw_step > .155f && trimmed > .020f && trimmed <= .0401f)) return false;
    } else if (grip_gap(raw.wrist.values + 12, shown.wrist.values + 12) > .0001f) return false;
    previous = shown;
  }
  return true;
}

static bool liberator_regrip_ignores_a_retreat(bool penetrator, bool bolt_cycle, bool from_magazine) {
  static const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  const TfpGraftMatrix base = reach_wrist(aimed);
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0};
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  memset(&d, 0, sizeof d);
  d.vis.penetrator_vertical = penetrator;
  d.grip.fingers.wrapped_liberator_grip = !penetrator;
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      const unsigned joint = 6 + 3*digit + bone;
      d.grip.fingers.joint[digit][bone] = joint;
      tfp_graft_set_local(&pose[joint], &mount);
    }
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&pose[joints[i]], &aimed[i]);
  const float raw_approach[] = {
    from_magazine ? -.262f : bolt_cycle ? (penetrator ? -.158f : -.161f) : (penetrator ? -.118f : -.105f),
    from_magazine ? .159f : bolt_cycle ? (penetrator ? .027f : .046f) : (penetrator ? .065f : .046f),
    from_magazine ? -.181f : bolt_cycle ? -.005f : -.070f,
  };
  for (unsigned i = 0; i < 3; ++i)
    pose[TFP_OG_UPPER].position[i] += raw_approach[i] - base.values[12+i];
  const TfpGraftLocal retreat_shoulder = pose[TFP_OG_UPPER];
  d.now = 1000;
  d.grip.reload_start_ammo = bolt_cycle ? RELOAD_AMMO_EMPTY : RELOAD_AMMO_CHAMBERED;
  d.grip.aim_reload.grip_return_at = d.now;
  d.grip.aim_reload.chambered_return = !bolt_cycle;
  d.grip.aim_reload.empty_hold.reloading = bolt_cycle;
  if (bolt_cycle && liberator_guided_grip_return()) return false;
  d.grip.aim_reload.empty_hold.magazine_unchambered = bolt_cycle;
  if (!liberator_guided_grip_return()) return false;
  ReloadPaceTiming *history = &d.grip.reload_arm_pace.timing.liberator_regrip.history;
  if (bolt_cycle && !penetrator) {
    d.grip.reload_arm_pace.timing.liberator.history =
        (ReloadPaceTiming){.start=600, .finished=true, .count=7, .next=7};
  }
  TfpGraftLocal before[TFP_GRAFT_JOINTS];
  memcpy(before, pose, sizeof before);
  d.fire = true;
  regrip_liberator(pose, &mount);
  if (history->finished || history->start) return false;
  d.fire = false;
  memcpy(pose, before, sizeof before);
  regrip_liberator(pose, &mount);
  ReloadArmSample shown;
  read_reload_arm_sample(&shown, pose, &mount);
  if (history->start != d.now || history->count != 1) {
    fprintf(stderr, "Chambered approach did not bind at %.3f %.3f %.3f.\n",
            shown.wrist.values[12], shown.wrist.values[13], shown.wrist.values[14]);
    return false;
  }
  TfpGraftMatrix previous = shown.wrist;
  const unsigned frames = from_magazine ? 10 : penetrator || bolt_cycle ? 8 : 7;
  bool checked_finger_clearance = !from_magazine;
  for (unsigned frame = 1; frame <= frames; ++frame) {
    pose[TFP_OG_UPPER] = retreat_shoulder;
    pose[TFP_OG_UPPER].position[0] += (bolt_cycle ? .015f : .008f) * frame;
    if (from_magazine) {
      /* The next native draw jumped 192 mm toward the fitted grip. */
      pose[TFP_OG_UPPER].position[0] += .129f;
      pose[TFP_OG_UPPER].position[1] -= .062f;
      pose[TFP_OG_UPPER].position[2] += .120f;
    }
    turn_grip_joint(&pose[TFP_OG_FORE], &aimed[1], 2, -6. * frame);
    tfp_graft_set_local(&pose[TFP_OG_HAND], &aimed[2]);
    d.now = history->start + 33*frame;
    regrip_liberator(pose, &mount);
    read_reload_arm_sample(&shown, pose, &mount);
    const float step = grip_gap(previous.values + 12, shown.wrist.values + 12);
    if (step > (from_magazine ? .065f : .04f)) {
      fprintf(stderr, "Chambered return moved %.1f mm on draw %u.\n", 1000*step, frame);
      return false;
    }
    previous = shown.wrist;
    if (from_magazine && shown.wrist.values[12] > -.105f && shown.wrist.values[12] < -.035f) {
      TfpGraftLocal unadjusted[TFP_GRAFT_JOINTS] = {0};
      const ReloadArmSample *sample = reload_arm_sample(history, 0);
      for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
        for (unsigned bone = 0; bone < 3; ++bone)
          tfp_graft_set_local(&unadjusted[d.grip.fingers.joint[digit][bone]], &sample->fingers[digit][bone]);
      const double t = (double)(d.now - history->start) / LIBERATOR_POST_MAGAZINE_MS;
      tfp_fitted_grip_fingers(&d.grip.fingers, unadjusted, diligence_regrip_ease((t - .51) / .49), TFP_GF_FINGERS);
      for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
        for (unsigned bone = 0; bone < 3; ++bone) {
          const unsigned index = d.grip.fingers.joint[digit][bone];
          const TfpGraftMatrix original = tfp_graft_local_matrix(&unadjusted[index]);
          const TfpGraftMatrix finger = tfp_graft_local_matrix(&pose[index]);
          float position, rotation;
          apart(&original, &finger, &position, &rotation);
          const float expected = digit == TFP_GF_MIDDLE || digit == TFP_GF_INDEX ? 9 : 0;
          if (position > .0001f || fabsf(rotation - expected) > .05f) {
            fprintf(stderr, "Finger %u/%u at %.1f mm opened %.3f degrees (expected %.1f).\n",
                    digit, bone, 1000 * shown.wrist.values[12], rotation, expected);
            return false;
          }
        }
      checked_finger_clearance = true;
    }
  }
  float gap, turn;
  apart(&shown.wrist, &tfp_vertical_grip_wrist, &gap, &turn);
  if (gap > .002f || turn > .5f || history->finished) {
    fprintf(stderr, "Chambered return ended %.1f mm and %.1f degrees from the grip (finished %d).\n",
            1000*gap, turn, history->finished);
    return false;
  }
  if (!checked_finger_clearance) {
    fputs("The return fixture missed the fingertip clearance window.\n", stderr);
    return false;
  }
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone) {
      const TfpGraftLocal *joint = &pose[d.grip.fingers.joint[digit][bone]];
      for (unsigned i = 0; i < 9; ++i)
        if (fabsf(joint->basis[i] - tfp_vertical_grip_digit[3 * digit + bone][i]) > .0002f) {
          fprintf(stderr, "Finger %u/%u differed from the seated curl (%d %d %d).\n",
                  digit, bone, penetrator, bolt_cycle, from_magazine);
          return false;
        }
    }
  d.grip.finger_weight = 1;
  ++d.now;
  regrip_liberator(pose, &mount);
  if (bolt_cycle) {
    if (history->finished) return false;
    d.grip.aim_reload.empty_hold.reloading = false;
    if (!penetrator) {
      /* One 120 FPS draw before the normal solve caught up, the
       * displayed wrist fell back 2 mm into the front of the grip. */
      pose[TFP_OG_UPPER].position[0] -= .00028f;
      pose[TFP_OG_UPPER].position[1] -= .00122f;
      pose[TFP_OG_UPPER].position[2] -= .00161f;
      ++d.now;
      regrip_liberator(pose, &mount);
      read_reload_arm_sample(&shown, pose, &mount);
      apart(&shown.wrist, &tfp_vertical_grip_wrist, &gap, &turn);
      if (history->finished || gap > .0002f || turn > .3f) {
        fprintf(stderr,"Empty Liberator lost its seated wrist during handoff (%.2f mm, %.3f degrees, finished %d).\n", 1000*gap, turn, history->finished);
        return false;
      }
    }
    ++d.now;
    regrip_liberator(pose, &mount);
  }
  return history->finished;
}

enum { WAYPOINT_TEST_GRIP = 0x10000, WAYPOINT_TEST_WORLDS = 0x20000 };
static bool read_waypoint_test_grip(void *mount, uintptr_t address, void *out, size_t size) {
  const uintptr_t worlds = WAYPOINT_TEST_WORLDS;
  if (address == WAYPOINT_TEST_GRIP + L_UNIT_WORLDS && size == sizeof worlds)
    memcpy(out, &worlds, size);
  else if (address == worlds && size == sizeof(TfpGraftMatrix))
    memcpy(out, mount, size);
  else return false;
  return true;
}

static bool diligence_aim_waypoint_joins_the_bolt_return(bool aiming_before_bolt) {
  static const TfpGraftMatrix mount = {.values = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
  static const float aim_during_pass[] = {.0324f, .1107f, -.1129f};
  static const float aim_held_at_bolt[] = {.0695f, .0264f, -.2038f};
  const float *origin = aiming_before_bolt ? aim_held_at_bolt : aim_during_pass;
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND};
  const DiligenceRegripDraw draw = {.active = true, .leaving_bolt = true};
  TfpGraftMatrix test_mount = mount;
  memset(&d, 0, sizeof d);
  d.host.memory = (FpMemory){.read = read_waypoint_test_grip, .user = &test_mount};
  d.vis.grip = WAYPOINT_TEST_GRIP;
  d.grip.fingers.fitted_grasp = true;
  d.grip.aim_reload.empty_hold.chambered = true;
  d.grip.aim_reload.reload_aimed = true;
  d.map.parent[TFP_OG_UPPER] = TFP_GRAFT_RIG_ROOT;
  d.map.parent[TFP_OG_FORE] = 10;
  d.map.parent[TFP_OG_HAND] = RIG_ELBOW;
  for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
    for (unsigned bone = 0; bone < 3; ++bone)
      d.grip.fingers.joint[digit][bone] = 6 + 3*digit + bone;
  const TfpGraftMatrix base = reach_wrist(aimed);
  TfpGraftMatrix start = base;
  for (unsigned axis = 0; axis < 3; ++axis)
    start.values[12 + axis] = origin[axis];
  const uint64_t ages[] = {0, 33, 66, 99, 132, 165, 198, DILIGENCE_AIM_WAYPOINT_MS};
  TfpGraftMatrix last = start;
  for (unsigned sample = 0; sample < sizeof ages/sizeof *ages; ++sample) {
    TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0};
    for (unsigned i = 0; i < 3; ++i) {
      tfp_graft_set_local(&pose[joints[i]], &aimed[i]);
      pose[TFP_OG_UPPER].position[i] += start.values[12 + i] - base.values[12 + i];
    }
    for (unsigned digit = 0; digit < TFP_GF_FINGERS; ++digit)
      for (unsigned bone = 0; bone < 3; ++bone)
        tfp_graft_set_local(&pose[d.grip.fingers.joint[digit][bone]], &diligence_aim_digits[digit][bone]);
    d.now = 1000 + ages[sample];
    if (!sample) {
      if (aiming_before_bolt) pace_diligence_bolt_pass(pose, &mount);
      else d.grip.reload_arm_pace.timing.bolt.start = d.now - 55;
    }
    regrip_diligence(pose, &mount, draw, true);
    if (!sample && (!d.grip.aim_reload.diligence_regrip.from_paced_aim ||
                    !d.grip.reload_arm_pace.timing.bolt.finished)) return false;
    const TfpGraftMatrix drawn[] = {tfp_graft_local_matrix(&pose[joints[0]]),
        tfp_graft_local_matrix(&pose[joints[1]]), tfp_graft_local_matrix(&pose[joints[2]])};
    const TfpGraftMatrix shown = reach_wrist(drawn);
    if (grip_gap(last.values + 12, shown.values + 12) > (sample ? .065f : .001f)) return false;
    last = shown;
  }
  float distance, turn;
  apart(&last, &diligence_aim_waypoint, &distance, &turn);
  d.host.memory = (FpMemory){0};
  return distance < .001f && turn < .4f && !d.grip.aim_reload.diligence_regrip.from_paced_aim;
}

static bool diligence_unloaded_chamber_clears_only_the_thumb(void) {
  const TfpGraftMatrix mount = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .08f,-.04f,.03f,1}};
  const TfpGraftMatrix thumb = {.values = {0,1,0,0, -1,0,0,0, 0,0,1,0, .021f,.003f,0,1}};
  const unsigned joints[] = {TFP_OG_UPPER, TFP_OG_FORE, TFP_OG_HAND}, thumb_joint = 18;
  const float passage[] = {.022f,.091f,-.100f};
  const float approach[] = {-.039f,.091f,-.100f};
  const float outside[] = {.105f,.091f,-.100f};
  TfpGraftMatrix arm[3];
  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0}, start[TFP_GRAFT_JOINTS];
  memcpy(arm, aimed, sizeof arm);
  const TfpGraftMatrix initial = reach_wrist(arm);
  for (unsigned i = 0; i < 3; ++i)
    arm[0].values[12+i] += passage[i] - initial.values[12+i];
  arm[0] = tfp_graft_product(&arm[0], &mount);
  for (unsigned i = 0; i < 3; ++i) tfp_graft_set_local(&pose[joints[i]], &arm[i]);
  tfp_graft_set_local(&pose[thumb_joint], &thumb);
  d.grip.fingers.joint[TFP_GF_THUMB][0] = thumb_joint;
  memcpy(start, pose, sizeof pose);

  empty_grip_tick(true, true, RELOAD_AMMO_EMPTY);
  clear_diligence_thumb_on_bolt_reach(pose, &mount);
  if (memcmp(start, pose, sizeof pose) || grip_return_active()) return false;
  empty_grip_tick(true, true, RELOAD_AMMO_MAGAZINE);
  if (!grip_return_active()) return false;
  clear_diligence_thumb_on_bolt_reach(pose, &mount);
  const double radians = 21*TFP_OG_PI/180;
  if (fabs(pose[thumb_joint].basis[1] - cos(radians)) > .0001 ||
      fabs(pose[thumb_joint].basis[2] + sin(radians)) > .0001) return false;
  memcpy(pose[thumb_joint].basis, start[thumb_joint].basis, sizeof pose[thumb_joint].basis);
  if (memcmp(start, pose, sizeof pose)) return false;

  empty_grip_tick(true, true, RELOAD_AMMO_CHAMBERED);
  clear_diligence_thumb_on_bolt_reach(pose, &mount);
  if (memcmp(start, pose, sizeof pose)) return false;
  empty_grip_tick(false, true, RELOAD_AMMO_MAGAZINE);
  clear_diligence_thumb_on_bolt_reach(pose, &mount);
  if (memcmp(start, pose, sizeof pose) || grip_return_active()) return false;
  empty_grip_tick(true, false, RELOAD_AMMO_MAGAZINE);
  return !grip_return_active() && fabs(diligence_bolt_thumb_angle(approach) - 10.5) < .0001 &&
      diligence_bolt_thumb_angle(outside) == 0;
}

static bool penetrator_clearance_stays_with_the_magazine(void) {
  if (penetrator_release_weight(.016f, .04f) != 0 || penetrator_release_weight(0, .006f) != 0 ||
      penetrator_release_weight(0, .106f) != 0 || penetrator_release_weight(0, .04f) != 1) return false;

  TfpGraftLocal pose[TFP_GRAFT_JOINTS] = {0}, start[TFP_GRAFT_JOINTS];
  const TfpGraftMatrix local = {.values = {[0]=1, [5]=1, [10]=1, [12]=.02f, [15]=1}};
  for (unsigned i = 0; i < 3; ++i) d.grip.fingers.joint[TFP_GF_THUMB][i] = i;
  for (unsigned i = 0; i < TFP_GRAFT_JOINTS; ++i) tfp_graft_set_local(&pose[i], &local);
  memcpy(start, pose, sizeof pose);
  clear_penetrator_seated_thumb(pose, 0);
  if (memcmp(start, pose, sizeof pose)) return false;
  clear_penetrator_seated_thumb(pose, 1);
  for (unsigned i = 0; i < 3; ++i) {
    const TfpGraftMatrix rotated = tfp_graft_local_matrix(&pose[i]);
    if (!tfp_graft_rigid(&rotated) || !memcmp(start[i].basis, pose[i].basis, sizeof pose[i].basis)) return false;
    memcpy(pose[i].basis, start[i].basis, sizeof pose[i].basis);
  }
  return !memcmp(start, pose, sizeof pose);
}

static bool arm_redraw_follows_the_returning_weapon(void) {
  Units u = {.world=1, .body=2, .rig=3, .avatar=4, .body_ref=5, .rig_ref=6, .weapon_ref=7};
  TfpSnapshot s = {.request_local=true, .avatar=4, .body=5, .viewmodel=6};
  tfp_arm_drive_reset_carry();
  if (advance_arm_redraw(&u, &s, 1000)) return false;

  /* The sidearm never finishes drawing. The same rifle returns in shoulder aim. */
  s.weapon_transition = true;
  note_arm_draw_interruption(&s, u.world, 1020);
  s.weapon_transition = false;
  s.shoulder_aim = true;
  for (unsigned i = 0; i < REDRAW_POOL_PASSES; ++i)
    if (!advance_arm_redraw(&u, &s, 1040 + i) || !redraw_pose.prime_pending) return false;
  if (advance_arm_redraw(&u, &s, 1050)) return false;

  /* A completed swap still refreshes while in the native scope. */
  s.shoulder_aim = false;
  s.aiming = true;
  ++u.weapon_ref;
  if (!advance_arm_redraw(&u, &s, 1055) || !redraw_pose.prime_pending) return false;
  s.reloading = true;
  if (advance_arm_redraw(&u, &s, 1060) || redraw_pose.prime_pending) return false;
  s.reloading = false;

  /* An old interruption or one on another rig cannot prime this rig. */
  s.weapon_transition = true;
  ++s.viewmodel;
  note_arm_draw_interruption(&s, u.world, 1080);
  --s.viewmodel;
  s.weapon_transition = false;
  if (advance_arm_redraw(&u, &s, 1090)) return false;
  s.weapon_transition = true;
  note_arm_draw_interruption(&s, u.world, 1100);
  s.weapon_transition = false;
  if (advance_arm_redraw(&u, &s, 1090 + REDRAW_AVATAR_TIMEOUT_MS + 1)) return false;
  ++u.weapon_ref;
  ++u.rig;
  return advance_arm_redraw(&u, &s, 1100 + REDRAW_AVATAR_TIMEOUT_MS) && !redraw_pose.prime_pending;
}

static bool redraw_includes_both_arms(void) {
  uint32_t links[TFP_GRAFT_RIG_NODES] = {0};
  uint8_t mask[TFP_GRAFT_RIG_NODES];
  links[RIG_ELBOW] = (REDRAW_LEFT_SHOULDER << 16) | 1;
  links[RIG_HAND] = (RIG_ELBOW << 16) | 1;
  links[RIG_HAND+1] = (RIG_HAND << 16) | 1;
  links[RIG_RIGHT_ELBOW] = (RIG_RIGHT_SHOULDER << 16) | 1;
  links[RIG_RIGHT_HAND] = (RIG_RIGHT_ELBOW << 16) | 1;
  links[RIG_RIGHT_HAND+1] = (RIG_RIGHT_HAND << 16) | 1;
  links[TFP_GRAFT_RIG_SOCKET] = (TFP_GRAFT_RIG_ROOT << 16) | 1;
  links[TFP_GRAFT_RIG_EYE] = (TFP_GRAFT_RIG_ROOT << 16) | 1;
  if (!redraw_arm_mask(links, mask) || mask[RIG_HAND+1] != 1 ||
      mask[RIG_RIGHT_HAND+1] != 2 || mask[TFP_GRAFT_RIG_SOCKET] || mask[TFP_GRAFT_RIG_EYE]) return false;
  links[TFP_GRAFT_RIG_EYE] = (RIG_RIGHT_SHOULDER << 16) | 1;
  if (redraw_arm_mask(links, mask)) return false;
  links[TFP_GRAFT_RIG_EYE] = (TFP_GRAFT_RIG_ROOT << 16) | 1;
  links[RIG_RIGHT_HAND] = (RIG_ELBOW << 16) | 1;
  return !redraw_arm_mask(links, mask);
}

int main(void) {
  if (!redraw_includes_both_arms()) {
    fputs("A weapon redraw must refresh both arm branches without changing the camera or weapon socket.\n", stderr);
    return 1;
  }
  if (!arm_redraw_follows_the_returning_weapon()) {
    fputs("The arm redraw missed an aimed return or primed an unverified rig.\n", stderr);
    return 1;
  }
  if (!hip_return_continues_from_drawn_wrist(false) || !hip_return_continues_from_drawn_wrist(true)) {
    fputs("The hip regrip lost its owned chain after a pump reload or an early shot.\n", stderr);
    return 1;
  }
  if (!first_hip_shot_draw(true) || !first_hip_shot_draw(false)) {
    fputs("The first hip draw paused an approaching wrist or advanced a canceled reload.\n", stderr);
    return 1;
  }
  if (!same_rifle_redraw_is_local_and_fresh()) {
    fputs("An interrupted rifle return lost its cue or inherited it from another binding.\n", stderr);
    return 1;
  }
  if (!adjudicator_continues_late_aim_return()) {
    fputs("Late Aim lost the Adjudicator's fitted reload return.\n", stderr);
    return 1;
  }
  if (trigger_grasp_weight(.016f, 0, 0) != 0 || trigger_grasp_weight(.016f, 24, 45) != 1 ||
      trigger_grasp_weight(.028f, 40, 0) != 0 || trigger_grasp_weight(.016f, 40, 85) != 0 ||
      fabsf(trigger_grasp_weight(.024f, 40, 0) - .5f) > .0001f) {
    fputs("Trigger-side contact must enter and release smoothly within the reload window.\n", stderr);
    return 1;
  }
  if (penetrator_seating_weight(.126f, 0) != 0 || penetrator_seating_weight(0, .056f) != 0 ||
      penetrator_seating_weight(.001f, .010f) != 1 ||
      fabsf(penetrator_seating_weight(.0775f, .0385f) - .25f) > .00001f) {
    fputs("The Penetrator seating wrist changed the approach or departure fade.\n", stderr);
    return 1;
  }
  if (!penetrator_clearance_stays_with_the_magazine()) {
    fputs("Penetrator clearance extended beyond the magazine or changed unrelated joints.\n", stderr);
    return 1;
  }
  if (!diligence_unloaded_chamber_clears_only_the_thumb()) { fputs("The Diligence bolt reach lost its thumb clearance or disturbed unrelated joints.\n", stderr); return 1; }
  if (!diligence_empty_approach_tracks_the_fitting()) { fputs("The empty Diligence approach missed the fitting or disturbed unrelated joints.\n", stderr); return 1; }
  const float flashlight_grip[] = {.020031f, .036575f, .010223f};
  const float standard_grip[] = {.005725f, .019244f, .009873f};
  if (!empty_handoff_stays_seated(NULL, true) || !empty_handoff_stays_seated(flashlight_grip, false) ||
      !empty_handoff_stays_seated(standard_grip, true)) {
    fputs("The fitted grip dropped its empty-reload hold or retained an unrelated pose.\n", stderr);
    return 1;
  }
  if (!diligence_keeps_a_clear_return_path()) { fputs("The Diligence return missed its arc or changed an unrelated pose.\n", stderr); return 1; }
  if (!fitted_grasp_shares_non_thumb_fingers()) { fputs("The fitted grasp changed its fingers or lost the separate thumb pose.\n", stderr); return 1; }
  if (!straight_thumb_reacquires_its_carry_pose()) { fputs("Straight thumb return moved an unrelated joint or missed its carry pose.\n", stderr); return 1; }
  if (!empty_reload_keeps_ring_contact()) { fputs("Ring finger left the grip during empty reload.\n", stderr); return 1; }
  if (!returning_pad_stops_at_contact()) { fputs("Fitted finger contact missed the recorded approach.\n", stderr); return 1; }
  if (!clears_fitted_handle()) { fputs("Vertical Grip return missed its fitted wrist or finger pose.\n", stderr); return 1; }
  if (!empty_liberator_return_keeps_its_correction()) {
    fputs("The empty Liberator return dropped its correction before the support hand settled.\n", stderr);
    return 1;
  }
  if (!diligence_hip_return_fades_its_clearance()) {
    fputs("The Diligence hip reload dropped its grip clearance before the return finished.\n", stderr);
    return 1;
  }
  const float approaching = first_return_step(.016f, 16);
  const float retreating = first_return_step(-.016f, 16);
  const float expired = first_return_step(.016f, 80);
  if (!(approaching > .012f && approaching < .021f && retreating > 0 && retreating < .003f &&
        fabsf(expired - retreating) < .00001f)) {
    fprintf(stderr, "Unexpected shoulder return steps (m): %.5f %.5f %.5f\n", approaching, retreating, expired);
    return 1;
  }

  if (!reverses_seated_turn(false) || !reverses_seated_turn(true)) {
    fputs("Changing aim unseated the fitted hand or reopened its fingers.\n", stderr);
    return 1;
  }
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
  if (!stays_seated("Custom grip", custom_aim, custom_lower, custom_point)) return 1;
  if (!diligence_departure_requires_the_initial_empty_reload()) {
    fputs("The Diligence grip departure changed a different phase of the reload.\n", stderr);
    return 1;
  }
  if (!diligence_bolt_pass_slows_and_rejoins(false) || !diligence_bolt_pass_slows_and_rejoins(true)) {
    fputs("The Diligence bolt return replay moved too far in one draw or failed to rejoin the live pose.\n", stderr);
    return 1;
  }
  if (!liberator_magazine_release_rejoins_before_the_next_reach(true, false) ||
      !liberator_magazine_release_rejoins_before_the_next_reach(true, true) ||
      !liberator_magazine_release_rejoins_before_the_next_reach(false, false)) {
    fputs("The Liberator magazine release lost continuity or changed a chambered reload.\n", stderr);
    return 1;
  }
  if (!liberator_departure_waits_for_release()) {
    fputs("The Liberator departure exceeded its wrist travel budget or ran in the wrong reload phase.\n", stderr);
    return 1;
  }
  if (!penetrator_empty_reload_releases_the_grasp()) {
    fputs("The Penetrator grip release moved the seated grasp or opened it too late.\n", stderr);
    return 1;
  }
  if (!penetrator_release_starts_from_the_seated_carry()) {
    fputs("The Penetrator moved its planted hand on the reload flag before the native wrist departed.\n", stderr);
    return 1;
  }
  if (!penetrator_free_reach_stays_between_contacts()) {
    fputs("The Penetrator changed a held grip, magazine pickup, or ordinary draw interval.\n", stderr);
    return 1;
  }
  if (!liberator_keeps_the_grasp_until_the_wrist_lifts(true) ||
      !liberator_keeps_the_grasp_until_the_wrist_lifts(false)) {
    fputs("The Liberator changed a seated grasp or missed its early reload reach.\n", stderr);
    return 1;
  }
  if (!liberator_tactical_pace_preserves_magazine_contact(33) ||
      !liberator_tactical_pace_preserves_magazine_contact(8)) {
    fputs("The Liberator tactical reach missed its pace or changed magazine contact.\n", stderr);
    return 1;
  }
  if (!liberator_regrip_ignores_a_retreat(false, false, false) ||
      !liberator_regrip_ignores_a_retreat(true, false, false) ||
      !liberator_regrip_ignores_a_retreat(true, true, false) ||
      !liberator_regrip_ignores_a_retreat(false, true, false) ||
      !liberator_regrip_ignores_a_retreat(false, false, true)) {
    fputs("The Liberator return failed to hold the fitted grip through the native retreat.\n", stderr);
    return 1;
  }
  if (!diligence_departure_rejoins_before_magazine_moves()) {
    fputs("The Diligence foregrip release moved too far in one draw or missed its handoff to the magazine.\n", stderr);
    return 1;
  }
  if (!diligence_empty_reload_releases_early_aim()) {
    fputs("An early aim release selected the wrong path for the Diligence bolt return.\n", stderr);
    return 1;
  }
  if (!diligence_aimed_departure_clears_before_magazine_reach()) {
    fputs("The Diligence's aimed foregrip clearance escaped its departure window.\n", stderr);
    return 1;
  }
  if (!diligence_aim_waypoint_joins_the_bolt_return(false) || !diligence_aim_waypoint_joins_the_bolt_return(true)) {
    fputs("The Diligence lost continuity on the way to the bolt-return pose.\n", stderr);
    return 1;
  }
  return 0;
}
