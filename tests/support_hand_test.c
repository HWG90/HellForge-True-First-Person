/* The support hand's offset (src/support_hand.h, src/support_hand_pose.h) with no game: the maths, the choice of offset for
 * a weapon and action, the ease, support_hand.json, and the placement export and import that carry it.
 *
 * Testers' requests (Discord): a per-weapon support-hand offset for modded weapon models whose grip is elsewhere, and hand
 * placement adjustable independently of the weapon. Checked:
 *   - a zero offset gives the target back bit for bit, whatever the gun's frame (today's behaviour);
 *   - an offset moves the target along the gun's own right, forward and up, and turns it about its own place; the answer is
 *     the same placement whether the target is given in the world or in a node's frame;
 *   - the offset in force, in the weapon placements' order: the weapon's own for the action, else "__all"'s for it, else the
 *     weapon's own idle, else "__all"'s idle, else zero; Save all takes the action out of every weapon's own row;
 *   - numbers are kept to 0.01 mm and 0.001 degrees, and the fullest file fits the size the mod reads;
 *   - the ease is a straight line at a steady rate that lands on the target exactly;
 *   - support_hand.json round-trips; a later build's members and actions are skipped, an offset beyond the limits refuses;
 *   - an export carries "support_hand"; an import merges it; an export from before the support hand leaves the offsets as
 *     they are; a file whose support_hand is beyond the limits is refused whole;
 *   - settings.json is not changed by any of it (written to work/ for tests/run-support-hand.sh, which has the loader and
 *     the importer of the build before this one read it and the export). */
#include "support_hand_pose.h"
#include "tfp_settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { printf("support hand: FAILED %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)

static TfpGraftMatrix turned_frame(double yaw_deg, double pitch_deg, const float at[3]) {
  /* a rigid frame: rotation about Z by yaw then X by pitch, rows as axes */
  const double y = yaw_deg * 3.14159265358979 / 180, p = pitch_deg * 3.14159265358979 / 180;
  const double rz[3][3] = {{cos(y), sin(y), 0}, {-sin(y), cos(y), 0}, {0, 0, 1}}, rx[3][3] = {{1, 0, 0}, {0, cos(p), sin(p)}, {0, -sin(p), cos(p)}};
  TfpGraftMatrix m;
  memset(&m, 0, sizeof m);
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) {
      double v = 0;
      for (int k = 0; k < 3; k++) v += rx[i][k] * rz[k][j];
      m.values[4 * i + j] = (float)v;
    }
  for (int j = 0; j < 3; j++) m.values[12 + j] = at[j];
  m.values[15] = 1;
  return m;
}
static double gap(const float *a, const float *b) { return sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }
static double degrees_between(const TfpGraftMatrix *a, const TfpGraftMatrix *b) {
  double trace = 0;
  for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) trace += (double)a->values[4 * i + k] * b->values[4 * i + k];
  const double c = fmax(-1, fmin(1, (trace - 1) / 2)), angle = acos(c) * 180 / 3.14159265358979;
  if (angle > 1) return angle;
  /* near zero acos loses float's precision: the largest chord between matching axes instead */
  double most = 0;
  for (int i = 0; i < 3; i++) {
    double d2 = 0;
    for (int k = 0; k < 3; k++) d2 += ((double)a->values[4 * i + k] - b->values[4 * i + k]) * ((double)a->values[4 * i + k] - b->values[4 * i + k]);
    most = fmax(most, 2 * asin(fmin(1, sqrt(d2) / 2)) * 180 / 3.14159265358979);
  }
  return most;
}

static void maths(void) {
  static const float gun_at[3] = {1.5f, -2, .8f}, hand_at[3] = {1.7f, -1.6f, .7f};
  const TfpGraftMatrix gun = turned_frame(37, -12, gun_at), hand = turned_frame(-20, 30, hand_at);
  CHECK(tfp_graft_rigid(&gun) && tfp_graft_rigid(&hand));
  TfpGraftMatrix out;
  static const double zero[6] = {0, 0, 0, 0, 0, 0};
  CHECK(tfp_sh_apply(&hand, &gun, zero, &out) && !memcmp(&out, &hand, sizeof out));          /* bit for bit */
  TfpGraftMatrix broken = gun;
  broken.values[0] = NAN;
  CHECK(tfp_sh_apply(&hand, &broken, zero, &out) && !memcmp(&out, &hand, sizeof out));       /* zero never looks at the gun */
  /* a move: along the gun's right, forward and up */
  static const double move[6] = {.02, .05, -.01, 0, 0, 0};
  CHECK(tfp_sh_apply(&hand, &gun, move, &out));
  for (int k = 0; k < 3; k++) {
    const double want = hand.values[12 + k] + .02 * gun.values[k] + .05 * gun.values[4 + k] - .01 * gun.values[8 + k];
    CHECK(fabs(out.values[12 + k] - want) < 1e-6);
  }
  CHECK(degrees_between(&out, &hand) < 1e-3 && fabs(gap(out.values + 12, hand.values + 12) - sqrt(.02 * .02 + .05 * .05 + .01 * .01)) < 1e-6);
  /* a yaw of 90 about the gun's up turns the hand's axes about the gun's Z: the hand's X goes where the gun's -X x ... is,
   * checked through the gun's coordinates: (c_r, c_f, c_u) -> (-c_f, c_r, c_u) */
  static const double yaw[6] = {0, 0, 0, 90, 0, 0};
  CHECK(tfp_sh_apply(&hand, &gun, yaw, &out) && tfp_graft_rigid(&out) && gap(out.values + 12, hand.values + 12) < 1e-9);
  for (int r = 0; r < 3; r++) {
    double before[3], after[3];
    for (int j = 0; j < 3; j++) {
      before[j] = after[j] = 0;
      for (int k = 0; k < 3; k++) before[j] += (double)hand.values[4 * r + k] * gun.values[4 * j + k], after[j] += (double)out.values[4 * r + k] * gun.values[4 * j + k];
    }
    CHECK(fabs(after[0] + before[1]) < 1e-5 && fabs(after[1] - before[0]) < 1e-5 && fabs(after[2] - before[2]) < 1e-5);
  }
  /* pitch about the gun's right, roll about its forward: each axis' coordinate along that line stays */
  static const double pitch[6] = {0, 0, 0, 0, 30, 0}, roll[6] = {0, 0, 0, 0, 0, -25};
  for (int which = 0; which < 2; which++) {
    const int fixed = which ? 1 : 0;
    CHECK(tfp_sh_apply(&hand, &gun, which ? roll : pitch, &out) && tfp_graft_rigid(&out));
    for (int r = 0; r < 3; r++) {
      double b = 0, a = 0;
      for (int k = 0; k < 3; k++) b += (double)hand.values[4 * r + k] * gun.values[4 * fixed + k], a += (double)out.values[4 * r + k] * gun.values[4 * fixed + k];
      CHECK(fabs(a - b) < 1e-5);
    }
    CHECK(fabs(degrees_between(&out, &hand) - (which ? 25 : 30)) < 1e-3);
  }
  /* the same placement in another frame: offset in a parent's frame, then back to the world, equals offset in the world */
  static const float parent_at[3] = {.3f, .1f, -.4f};
  const TfpGraftMatrix parent = turned_frame(70, 15, parent_at);
  static const double both[6] = {.03, -.04, .05, 12, -8, 20};
  TfpGraftMatrix world_out, local_out;
  const TfpGraftMatrix hand_local = tfp_graft_relative(&hand, &parent), gun_local = tfp_graft_relative(&gun, &parent);
  CHECK(tfp_sh_apply(&hand, &gun, both, &world_out) && tfp_sh_apply(&hand_local, &gun_local, both, &local_out));
  const TfpGraftMatrix back = tfp_graft_product(&local_out, &parent);
  CHECK(gap(back.values + 12, world_out.values + 12) < 1e-5 && degrees_between(&back, &world_out) < 1e-2);
  /* a degenerate gun: refused, the target unchanged */
  TfpGraftMatrix flat = gun;
  for (int k = 0; k < 3; k++) flat.values[k] = 0;
  CHECK(!tfp_sh_apply(&hand, &flat, move, &out) && !memcmp(&out, &hand, sizeof out));
  printf("support hand: maths: zero bit for bit; moves along the gun's axes; yaw, pitch, roll about the hand's place; the same in any frame\n");
}

static void choice_and_ease(void) {
  TfpActionProfile rows[2];
  memset(rows, 0, sizeof rows);
  rows[0].id = "5fecab819f96a3e8";
  rows[0].has = 1u << TFP_ACT_IDLE | 1u << TFP_ACT_ADS;
  rows[0].action[TFP_ACT_IDLE] = (TfpActionPlacement){.01, .02, .03, 0, 0, 0, TFP_PLACE_ALL};
  rows[0].action[TFP_ACT_ADS] = (TfpActionPlacement){0, 0, 0, 0, 0, 0, TFP_PLACE_ALL};   /* zero for ADS on purpose */
  rows[1].id = "__all";
  rows[1].has = 1u << TFP_ACT_AIM;
  rows[1].action[TFP_ACT_AIM] = (TfpActionPlacement){-.01, 0, 0, 5, 0, 0, TFP_PLACE_ALL};
  double v[6];
  const char *source;
  tfp_sh_resolve(rows, 2, "5fecab819f96a3e8", TFP_ACT_IDLE, v, &source);
  CHECK(v[0] == .01 && v[2] == .03 && !strcmp(source, "own"));
  tfp_sh_resolve(rows, 2, "5fecab819f96a3e8", TFP_ACT_SPRINT, v, &source);    /* none for sprint, own or all: the weapon's idle */
  CHECK(v[1] == .02 && !strcmp(source, "own idle"));
  /* the weapon placements' order (action_select.c tfp_action_resolve): "__all" for the action before the weapon's own idle */
  tfp_sh_resolve(rows, 2, "5fecab819f96a3e8", TFP_ACT_AIM, v, &source);
  CHECK(v[0] == -.01 && v[3] == 5 && !strcmp(source, "all"));
  tfp_sh_resolve(rows, 2, "5fecab819f96a3e8", TFP_ACT_ADS, v, &source);       /* an explicit zero wins over idle */
  CHECK(tfp_sh_zero6(v) && !strcmp(source, "own"));
  tfp_sh_resolve(rows, 2, "1111111111111111", TFP_ACT_AIM, v, &source);       /* another weapon: "__all" */
  CHECK(v[0] == -.01 && v[3] == 5 && !strcmp(source, "all"));
  tfp_sh_resolve(rows, 2, "1111111111111111", TFP_ACT_IDLE, v, &source);
  CHECK(tfp_sh_zero6(v) && !strcmp(source, "none"));
  { /* "__all" idle last: after the weapon's own idle; ADS too (the hand's offset is in the gun's frame in every action) */
    TfpActionProfile three[3];
    memcpy(three, rows, sizeof rows);
    memset(&three[2], 0, sizeof three[2]);
    three[2].id = "__all", three[2].has = 1u << TFP_ACT_IDLE;
    three[2].action[TFP_ACT_IDLE] = (TfpActionPlacement){0, 0, -.02, 0, 0, 0, TFP_PLACE_ALL};
    three[0].has &= ~(1u << TFP_ACT_ADS);
    tfp_sh_resolve(three, 3, "5fecab819f96a3e8", TFP_ACT_SPRINT, v, &source);
    CHECK(v[1] == .02 && !strcmp(source, "own idle"));
    tfp_sh_resolve(three, 3, "5fecab819f96a3e8", TFP_ACT_ADS, v, &source);
    CHECK(v[1] == .02 && !strcmp(source, "own idle"));
    tfp_sh_resolve(three, 3, "1111111111111111", TFP_ACT_SPRINT, v, &source);
    CHECK(v[2] == -.02 && !strcmp(source, "all idle"));
    tfp_sh_resolve(three, 3, "1111111111111111", TFP_ACT_AIM, v, &source);
    CHECK(v[0] == -.01 && !strcmp(source, "all"));
  }
  tfp_sh_resolve(NULL, 0, NULL, TFP_ACT_NONE, v, &source);
  CHECK(tfp_sh_zero6(v) && !strcmp(source, "none"));
  /* a saved offset beyond the limits is not taken */
  rows[0].action[TFP_ACT_IDLE].x = .5;
  tfp_sh_resolve(rows, 1, "5fecab819f96a3e8", TFP_ACT_IDLE, v, &source);
  CHECK(tfp_sh_zero6(v) && !strcmp(source, "none"));
  /* the ease: straight, steady, exact at the end */
  double now[6] = {0, 0, 0, 0, 0, 0};
  const double want[6] = {.03, -.06, 0, 0, 0, 9};
  int frames = 0;
  double last[6];
  while (memcmp(now, want, sizeof now) && frames < 1000) {
    memcpy(last, now, sizeof now);
    tfp_sh_ease(now, want, 1.0 / 120, false);
    frames++;
    /* in a straight line: the share done is the same on every axis */
    const double share = now[1] / want[1];
    CHECK(fabs(now[0] - want[0] * share) < 1e-12 && fabs(now[5] - want[5] * share) < 1e-9);
    CHECK(fabs(now[1] - last[1]) <= TFP_SH_MOVE_M / TFP_SH_EASE_S / 120 + 1e-12);
  }
  CHECK(!memcmp(now, want, sizeof now) && frames >= 7 && frames <= 9);   /* 0.06 of 0.15 m over 0.15 s: about 0.06 s */
  tfp_sh_ease(now, (const double[6]){0}, NAN, false);
  CHECK(!memcmp(now, want, sizeof now));                                  /* no clock: no change */
  tfp_sh_ease(now, (const double[6]){0}, 0, true);
  CHECK(tfp_sh_zero6(now));                                               /* the editor's preview: at once */
  printf("support hand: the offset in force (own, all, own idle, all idle, none: the weapon placements' order) and a straight steady ease that lands exactly\n");
}

static TfpSettings store;
static void hand_file(void) {
  char why[200];
  CHECK(tfp_settings_defaults(&store));
  CHECK(!store.hand && store.hand_writes == 0);
  /* set, resolve, write, read back */
  const TfpActionPlacement a = {.012, -.034, .005, 10, -5, 2.5, TFP_PLACE_ALL}, b = {0, .02, 0, 0, 0, 0, TFP_PLACE_ALL};
  const char *problem = NULL;
  CHECK(tfp_settings_set_hand(&store, "5fecab819f96a3e8", TFP_ACT_IDLE, &a, &problem) && store.hand_writes == 1);
  CHECK(tfp_settings_set_hand(&store, "5fecab819f96a3e8", TFP_ACT_IDLE, &a, &problem) && store.hand_writes == 1);   /* the same: no write */
  CHECK(tfp_settings_set_hand(&store, "__all", TFP_ACT_ADS, &b, &problem) && store.hand_writes == 2);
  const TfpActionPlacement far = {.2, 0, 0, 0, 0, 0, TFP_PLACE_ALL};
  CHECK(!tfp_settings_set_hand(&store, "5fecab819f96a3e8", TFP_ACT_AIM, &far, &problem) && problem && store.hand_writes == 2);
  double v[6], w6[6];
  const char *source;
  tfp_settings_hand(&store, "5fecab819f96a3e8", TFP_ACT_ADS, v, &source);   /* "__all" for the action before the weapon's own idle */
  CHECK(v[1] == .02 && !strcmp(source, "all"));
  tfp_settings_hand(&store, "1111111111111111", TFP_ACT_ADS, v, &source);
  CHECK(v[1] == .02 && !strcmp(source, "all"));
  tfp_settings_hand(&store, "5fecab819f96a3e8", TFP_ACT_RELOAD, v, &source);
  CHECK(v[0] == .012 && v[3] == 10 && !strcmp(source, "own idle"));
  char text[4096];
  const size_t n = tfp_settings_write_hand(&store, text, sizeof text);
  CHECK(n < sizeof text && strstr(text, "\"format\": \"" TFP_SETTINGS_HAND_FORMAT "\"") && strstr(text, "\"5fecab819f96a3e8\""));
  TfpSettings again;
  CHECK(tfp_settings_defaults(&again) && tfp_settings_load_hand(&again, text, n, why, sizeof why));
  char text2[4096];
  CHECK(tfp_settings_write_hand(&again, text2, sizeof text2) == n && !strcmp(text, text2) && !again.hand_skipped[0] && again.hand_writes == 0);
  tfp_settings_free(&again);
  /* taking one out */
  CHECK(tfp_settings_set_hand(&store, "__all", TFP_ACT_ADS, NULL, &problem) && store.hand_writes == 3 && store.hand->count == 1);
  CHECK(tfp_settings_set_hand(&store, "__all", TFP_ACT_ADS, &b, &problem));
  { /* Save all ("__all" for an action) takes that action out of every weapon's own row, as the weapon's Save all does
     * (action_select.c tfp_action_saved): the weapon reads "__all" from then on; its other actions stay */
    TfpSettings all;
    const TfpActionPlacement own = {0, 0, .05, 0, 0, 0, TFP_PLACE_ALL}, aim = {.01, 0, 0, 0, 0, 0, TFP_PLACE_ALL},
                             every = {0, 0, -.03, 0, 0, 0, TFP_PLACE_ALL};
    CHECK(tfp_settings_defaults(&all));
    CHECK(tfp_settings_set_hand(&all, "5fecab819f96a3e8", TFP_ACT_IDLE, &own, &problem));
    CHECK(tfp_settings_set_hand(&all, "2222222222222222", TFP_ACT_IDLE, &own, &problem));
    CHECK(tfp_settings_set_hand(&all, "2222222222222222", TFP_ACT_AIM, &aim, &problem));
    const TfpSettingsValue *before = all.hand;
    tfp_settings_hand(&all, "5fecab819f96a3e8", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == .05 && !strcmp(source, "own"));
    CHECK(tfp_settings_set_hand(&all, "__all", TFP_ACT_IDLE, &every, &problem));
    tfp_settings_hand(&all, "5fecab819f96a3e8", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == -.03 && !strcmp(source, "all"));
    tfp_settings_hand(&all, "2222222222222222", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == -.03 && !strcmp(source, "all"));
    tfp_settings_hand(&all, "2222222222222222", TFP_ACT_AIM, v, &source);
    CHECK(v[0] == .01 && !strcmp(source, "own"));
    CHECK(all.hand->count == 2);   /* the weapon left with nothing is gone; "__all" and the one with aim stay */
    /* the table before is unchanged (the store's values never change once made): an undo puts it back */
    CHECK(tfp_settings_put_hand(&all, before, &problem));
    tfp_settings_hand(&all, "5fecab819f96a3e8", TFP_ACT_IDLE, v, &source);
    CHECK(v[2] == .05 && !strcmp(source, "own"));
    tfp_settings_free(&all);
  }
  { /* numbers with sensible precision: 0.01 mm and 0.001 degrees, so the file stays small and reads back the same */
    TfpSettings fine;
    const TfpActionPlacement odd = {.0123456789, -.098765432, 1e-9, 12.3456789, -0.00049, 44.99999, TFP_PLACE_ALL};
    CHECK(tfp_settings_defaults(&fine) && tfp_settings_set_hand(&fine, "5fecab819f96a3e8", TFP_ACT_IDLE, &odd, &problem));
    char small[2048];
    const size_t m = tfp_settings_write_hand(&fine, small, sizeof small);
    CHECK(m < sizeof small && strstr(small, "\"x\": 0.01235") && strstr(small, "\"y\": -0.09877") && strstr(small, "\"z\": 0}") &&
          strstr(small, "\"yaw\": 12.346") && strstr(small, "\"pitch\": 0,") && strstr(small, "\"roll\": 45") && !strstr(small, "0123456"));
    tfp_settings_hand(&fine, "5fecab819f96a3e8", TFP_ACT_IDLE, v, &source);
    CHECK(v[0] == .01235 && v[2] == 0 && v[3] == 12.346);
    TfpSettings back;
    CHECK(tfp_settings_defaults(&back) && tfp_settings_load_hand(&back, small, m, why, sizeof why));
    tfp_settings_hand(&back, "5fecab819f96a3e8", TFP_ACT_IDLE, w6, NULL);
    CHECK(!memcmp(v, w6, sizeof v));
    tfp_settings_free(&back);
    /* a file (or an import) written elsewhere with more digits is kept to the same steps when read */
    static const char long_numbers[] = "{\"format\": \"true-first-person-support-hand\", \"version\": 1, \"weapons\": {\"aa\": {\"idle\": "
                                       "{\"x\": 0.0123456789, \"y\": 0, \"z\": 0, \"yaw\": 12.3456789, \"pitch\": 0, \"roll\": 0}}}}";
    CHECK(tfp_settings_defaults(&back) && tfp_settings_load_hand(&back, long_numbers, sizeof long_numbers - 1, why, sizeof why));
    tfp_settings_hand(&back, "aa", TFP_ACT_IDLE, w6, NULL);
    CHECK(w6[0] == .01235 && w6[3] == 12.346);
    tfp_settings_free(&back);
    /* the largest table the store holds, every number at its longest, written within the size the mod reads back */
    for (int r = 0; r < TFP_SETTINGS_ROWS; r++) {
      char key[17];
      snprintf(key, sizeof key, "%016x", 0x10000000u + (unsigned)r);
      for (int a = 0; a < TFP_ACT_COUNT; a++) {
        const TfpActionPlacement longest = {-.14999, -.14999, -.14999, -44.999, -44.999, -44.999, TFP_PLACE_ALL};
        CHECK(tfp_settings_set_hand(&fine, r ? key : "5fecab819f96a3e8", (TfpAct)a, &longest, &problem));
      }
    }
    const size_t most = tfp_settings_write_hand(&fine, NULL, 0);
    printf("support hand: the fullest support_hand.json is %zu bytes (read buffer and loader limit %d)\n", most, TFP_SETTINGS_HAND_MAX);
    CHECK(most < TFP_SETTINGS_HAND_MAX && TFP_SETTINGS_HAND_MAX <= TFP_SETTINGS_MAX);
    char *big = malloc(most + 1);
    CHECK(big && tfp_settings_write_hand(&fine, big, most + 1) == most);
    CHECK(tfp_settings_defaults(&back) && tfp_settings_load_hand(&back, big, most, why, sizeof why) && back.hand->count == fine.hand->count);
    tfp_settings_free(&back);
    free(big);
    tfp_settings_free(&fine);
  }
  /* a later build's file: members and actions it adds are skipped */
  static const char later[] = "{\"format\": \"true-first-person-support-hand\", \"version\": 1, \"weapons\": {\"aa\": {\"idle\": "
                              "{\"x\": 0.01, \"y\": 0, \"z\": 0, \"yaw\": 0, \"pitch\": 0, \"roll\": 0}, \"cartwheel\": {\"x\": 0}}}, \"grip\": 3}";
  CHECK(tfp_settings_defaults(&again) && tfp_settings_load_hand(&again, later, sizeof later - 1, why, sizeof why));
  CHECK(again.hand && again.hand->count == 1 && strstr(again.hand_skipped, "cartwheel") && strstr(again.hand_skipped, "grip"));
  tfp_settings_free(&again);
  /* refused: beyond the limits, a missing axis, another format; s->hand left as it was */
  static const char *const bad[] = {
      "{\"format\": \"true-first-person-support-hand\", \"version\": 1, \"weapons\": {\"aa\": {\"idle\": {\"x\": 0.3, \"y\": 0, \"z\": 0, \"yaw\": 0, \"pitch\": 0, \"roll\": 0}}}}",
      "{\"format\": \"true-first-person-support-hand\", \"version\": 1, \"weapons\": {\"aa\": {\"idle\": {\"x\": 0.01}}}}",
      "{\"format\": \"true-first-person-placements\", \"version\": 1, \"weapons\": {}}",
      "{\"format\": \"true-first-person-support-hand\", \"version\": 2, \"weapons\": {}}", "not json"};
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    const TfpSettingsValue *before = store.hand;
    CHECK(!tfp_settings_load_hand(&store, bad[i], strlen(bad[i]), why, sizeof why) && why[0] && store.hand == before);
  }
  /* put back (an undo) */
  const TfpSettingsValue *kept = store.hand;
  CHECK(tfp_settings_put_hand(&store, NULL, &problem) && !store.hand);
  CHECK(tfp_settings_put_hand(&store, kept, &problem) && store.hand == kept);
  CHECK(!tfp_settings_put_hand(&store, (const TfpSettingsValue *)&store, &problem) && problem);
  printf("support hand: support_hand.json round-trips; a later build's members skipped; beyond the limits, a missing axis, another format refused\n");
}

static void export_import(const char *work) {
  char why[200];
  const TfpActionPlacement idle = {.15, .02, -.12, 0, 0, 0, TFP_PLACE_ALL};
  TfpActionProfile row;
  memset(&row, 0, sizeof row);
  row.id = "5fecab819f96a3e8", row.has = 1u << TFP_ACT_IDLE, row.action[TFP_ACT_IDLE] = idle;
  const char *problem = NULL;
  CHECK(tfp_settings_set(&store, TFP_SET_action_placements, tfp_settings_new_profiles(&store, &row, 1), &problem));
  /* a weapon with only a hand offset is listed too */
  const TfpActionPlacement hand_only = {0, 0, .01, 0, 0, 0, TFP_PLACE_ALL};
  CHECK(tfp_settings_set_hand(&store, "9999999999999999", TFP_ACT_IDLE, &hand_only, &problem));
  static char text[1 << 16];
  int weapons = 0;
  const size_t n = tfp_settings_write_export(&store, NULL, false, NULL, NULL, text, sizeof text, &weapons);
  CHECK(n < sizeof text && weapons == 3 && strstr(text, "\"support_hand\": {") && strstr(text, "\"9999999999999999\""));
  static TfpSettingsImport in;
  CHECK(tfp_settings_read_export(text, n, &in, why, sizeof why) && in.count == 3 && in.hands == 3);
  /* into a store with none: everything arrives */
  TfpSettings other;
  int changed = 0;
  CHECK(tfp_settings_defaults(&other) && tfp_settings_apply_import(&other, &in, &changed, &problem) && changed == 2);
  double v[6], w[6];
  for (int a = 0; a < TFP_ACT_COUNT; a++) {
    tfp_settings_hand(&store, "5fecab819f96a3e8", (TfpAct)a, v, NULL), tfp_settings_hand(&other, "5fecab819f96a3e8", (TfpAct)a, w, NULL);
    CHECK(!memcmp(v, w, sizeof v));
  }
  /* an export from before the support hand: the offsets stay as they are */
  static const char older[] = "{\"format\": \"true-first-person-placements\", \"version\": 1, \"weapons\": [{\"key\": \"5fecab819f96a3e8\", "
                              "\"actions\": {\"idle\": {\"x\": 0.1, \"y\": 0, \"z\": -0.1, \"yaw\": 0, \"pitch\": 0, \"roll\": 0}}}]}";
  const TfpSettingsValue *hands = other.hand;
  CHECK(tfp_settings_read_export(older, sizeof older - 1, &in, why, sizeof why) && in.hands == 0);
  CHECK(tfp_settings_apply_import(&other, &in, &changed, &problem) && changed == 1 && other.hand == hands);
  /* a support_hand beyond the limits, or an action this build does not know there: the file is refused whole */
  static const char beyond[] = "{\"format\": \"true-first-person-placements\", \"version\": 1, \"weapons\": [{\"key\": \"aa\", \"actions\": {}, "
                               "\"support_hand\": {\"idle\": {\"x\": 0.5, \"y\": 0, \"z\": 0, \"yaw\": 0, \"pitch\": 0, \"roll\": 0}}}]}";
  static const char unknown[] = "{\"format\": \"true-first-person-placements\", \"version\": 1, \"weapons\": [{\"key\": \"aa\", \"actions\": {}, "
                                "\"support_hand\": {\"cartwheel\": {\"x\": 0, \"y\": 0, \"z\": 0, \"yaw\": 0, \"pitch\": 0, \"roll\": 0}}}]}";
  CHECK(!tfp_settings_read_export(beyond, sizeof beyond - 1, &in, why, sizeof why) && strstr(why, "15 cm"));
  CHECK(!tfp_settings_read_export(unknown, sizeof unknown - 1, &in, why, sizeof why) && strstr(why, "does not know"));
  tfp_settings_free(&other);
  /* for tests/run-support-hand.sh: the export and the settings.json of a store with offsets, read by the build before */
  char path[600];
  snprintf(path, sizeof path, "%s/export-with-hand.json", work);
  FILE *file = fopen(path, "wb");
  CHECK(file && fwrite(text, 1, n, file) == n);
  fclose(file);
  static char settings[1 << 18];
  const size_t m = tfp_settings_write(&store, settings, sizeof settings);
  CHECK(m < sizeof settings && !strstr(settings, "support") && !strstr(settings, "hand"));   /* settings.json holds none of it */
  snprintf(path, sizeof path, "%s/settings-with-hand.json", work);
  file = fopen(path, "wb");
  CHECK(file && fwrite(settings, 1, m, file) == m);
  fclose(file);
  printf("support hand: export carries \"support_hand\" (and weapons with only that); import merges it; an older export leaves it; "
         "beyond the limits refused whole; settings.json unchanged\n");
}

/* Undoing a Save all or a Reset all from its backup file (the refused merge of 2026-12-07: the live run's
 * work/tests/support-hand-live2.fz4DlN/made-support_hand.json kept the shared idle z -0.03 after an Import of the Save
 * all backup). The backups taken before Save all, Reset all and an import record the complete tables ("complete": how many
 * rows each holds, explicit zeros included), and Restore backup replaces the tables with them: afterwards the store
 * exports byte for byte what it did before the change. The ordinary Import stays a merge. */
static void backup_restore(const char *work) {
  static TfpSettings s;
  static TfpSettingsImport in;
  static char backup[1 << 16], after[1 << 16];
  char why[200];
  const char *problem = NULL;
  int changed = 0;
  CHECK(tfp_settings_defaults(&s));
  /* two weapons with their own placements (one with ADS too), one own hand offset, another weapon with none */
  const TfpActionPlacement idle_a = {.15, .02, -.12, 0, 0, 0, TFP_PLACE_ALL}, ads_a = {0, .01, 0, 1, 0, 0, TFP_PLACE_ALL},
                           idle_b = {.12, 0, -.1, 0, 2, 0, TFP_PLACE_ALL}, own_hand = {.01, 0, .02, 0, 0, 3, TFP_PLACE_ALL};
  TfpActionProfile rows[2];
  memset(rows, 0, sizeof rows);
  rows[0].id = "5fecab819f96a3e8", rows[0].has = 1u << TFP_ACT_IDLE | 1u << TFP_ACT_ADS, rows[0].action[TFP_ACT_IDLE] = idle_a;
  rows[0].action[TFP_ACT_ADS] = ads_a;
  rows[1].id = "64ce3d03c0118296", rows[1].has = 1u << TFP_ACT_IDLE, rows[1].action[TFP_ACT_IDLE] = idle_b;
  CHECK(tfp_settings_set(&s, TFP_SET_action_placements, tfp_settings_new_profiles(&s, rows, 2), &problem));
  CHECK(tfp_settings_set_hand(&s, "5fecab819f96a3e8", TFP_ACT_IDLE, &own_hand, &problem));
  /* the backup: global, the complete record, no "__all" anywhere yet */
  const size_t nb = tfp_settings_write_export(&s, NULL, true, NULL, NULL, backup, sizeof backup, NULL);
  CHECK(nb < sizeof backup && strstr(backup, "\"global\"") && strstr(backup, "\"complete\": {\"actions\": 2, \"older\": 0, \"support_hand\": 1, \"global\": true}"));
  CHECK(!strstr(backup, "__all"));
  {   /* an ordinary export records nothing of the kind */
    static char plain[1 << 16];
    tfp_settings_write_export(&s, NULL, false, NULL, NULL, plain, sizeof plain, NULL);
    CHECK(!strstr(plain, "\"complete\""));
  }
  /* Save all on idle for both: "__all" rows, the action taken out of every weapon's own row (B's row goes) */
  const TfpActionPlacement shared_hand = {0, 0, -.03, 0, 0, 0, TFP_PLACE_ALL}, shared_idle = {.1, 0, -.1, 0, 0, 0, TFP_PLACE_ALL};
  CHECK(tfp_settings_set_hand(&s, "__all", TFP_ACT_IDLE, &shared_hand, &problem));
  TfpActionProfile saved_all[2];
  memset(saved_all, 0, sizeof saved_all);
  saved_all[0] = rows[0], saved_all[0].has = 1u << TFP_ACT_ADS;
  saved_all[1].id = "__all", saved_all[1].has = 1u << TFP_ACT_IDLE, saved_all[1].action[TFP_ACT_IDLE] = shared_idle;
  CHECK(tfp_settings_set(&s, TFP_SET_action_placements, tfp_settings_new_profiles(&s, saved_all, 2), &problem));
  double v[6];
  const char *source = NULL;
  CHECK(tfp_settings_read_export(backup, nb, &in, why, sizeof why) && in.complete && in.hands == 1);
  /* Import merges (unchanged): the backup's own rows come back, but "__all" stays, so a weapon without its own offset keeps
   * the shared one; that is why Import does not undo a Save all */
  CHECK(tfp_settings_apply_import(&s, &in, &changed, &problem));
  tfp_settings_hand(&s, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
  CHECK(v[2] == -.03 && !strcmp(source, "all"));
  /* Restore backup replaces: every table exactly as before the Save all */
  CHECK(tfp_settings_restore_backup(&s, &in, &changed, &problem) && changed == 4);
  size_t na = tfp_settings_write_export(&s, NULL, true, NULL, NULL, after, sizeof after, NULL);
  CHECK(na == nb && !memcmp(after, backup, nb));
  tfp_settings_hand(&s, "64ce3d03c0118296", TFP_ACT_IDLE, v, &source);
  CHECK(v[2] == 0 && !strcmp(source, "none"));
  /* Reset all (empty tables, the default global, no hand offsets) and its backup restored: exactly as before again */
  CHECK(tfp_settings_set(&s, TFP_SET_action_placements, tfp_settings_new_empty(&s, TFP_SETTINGS_PROFILES), &problem));
  CHECK(tfp_settings_set(&s, TFP_SET_weapon_placements, tfp_settings_new_empty(&s, TFP_SETTINGS_PLACEMENTS), &problem));
  CHECK(tfp_settings_put_hand(&s, NULL, &problem));
  CHECK(tfp_settings_restore_backup(&s, &in, &changed, &problem));
  na = tfp_settings_write_export(&s, NULL, true, NULL, NULL, after, sizeof after, NULL);
  CHECK(na == nb && !memcmp(after, backup, nb));
  /* the other way round: a backup of empty tables (explicit zeros) restored over saved ones empties them */
  static char empty_backup[4096];
  static TfpSettings bare;
  CHECK(tfp_settings_defaults(&bare));
  const size_t ne = tfp_settings_write_export(&bare, NULL, true, NULL, NULL, empty_backup, sizeof empty_backup, NULL);
  CHECK(strstr(empty_backup, "\"complete\": {\"actions\": 0, \"older\": 0, \"support_hand\": 0, \"global\": true}"));
  CHECK(tfp_settings_read_export(empty_backup, ne, &in, why, sizeof why) && in.complete && in.count == 0);
  CHECK(tfp_settings_restore_backup(&s, &in, &changed, &problem) && !s.hand);
  CHECK(s.field[TFP_SET_action_placements] && s.field[TFP_SET_action_placements]->count == 0);
  tfp_settings_free(&bare);
  /* an ordinary export, or a backup of a build before this one, is no complete record: Restore refuses it (Import merges it) */
  static char plain[1 << 16];
  CHECK(tfp_settings_read_export(backup, nb, &in, why, sizeof why));
  const size_t np = tfp_settings_write_export(&s, NULL, false, NULL, NULL, plain, sizeof plain, NULL);
  CHECK(tfp_settings_read_export(plain, np, &in, why, sizeof why) && !in.complete);
  const TfpSettingsValue *untouched = s.field[TFP_SET_action_placements];
  CHECK(!tfp_settings_restore_backup(&s, &in, &changed, &problem) && problem && strstr(problem, "Import") && s.field[TFP_SET_action_placements] == untouched);
  /* a record that does not match the file (a weapon taken out by hand) refuses the file */
  static char cut[1 << 16];
  memcpy(cut, backup, nb + 1);
  char *count = strstr(cut, "\"actions\": 2");
  CHECK(count);
  count[11] = '3';
  CHECK(!tfp_settings_read_export(cut, nb, &in, why, sizeof why) && strstr(why, "complete"));
  /* for tests/run-support-hand.sh: the build before reads (and merges) a backup with the record */
  char path[600];
  snprintf(path, sizeof path, "%s/backup-complete.json", work);
  FILE *file = fopen(path, "wb");
  CHECK(file && fwrite(backup, 1, nb, file) == nb);
  fclose(file);
  tfp_settings_free(&s);
  printf("support hand: backups record the complete tables; Restore backup replaces them (Save all and Reset all undone byte for byte); "
         "Import still merges; an export or an older backup is refused by Restore; a record that does not match refuses the file\n");
}

int main(int argc, char **argv) {
  maths();
  choice_and_ease();
  hand_file();
  export_import(argc > 1 ? argv[1] : ".");
  backup_restore(argc > 1 ? argv[1] : ".");
  tfp_settings_free(&store);
  printf("support hand: %u checks passed\n", checks);
  return 0;
}
