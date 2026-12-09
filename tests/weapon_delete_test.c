/* Delete this weapon's saved placement (src/tfp_settings.h tfp_settings_delete_weapon), with no game.
 *
 * The placement editor had Reset (a preview of the default, saved only with Save), Reset all, Save all, Import and
 * Restore, but no way to take one weapon's saved placement out so that it follows the defaults again. Checked here, on
 * the real settings store:
 *   - a weapon with entries: its action_placements row (every action), its older weapon_placements row and its
 *     support-hand offsets all go; the counts say how many; settings.json and support_hand.json each count one write;
 *     tfp_settings_weapon_saved turns false and the action config no longer finds a row for it;
 *   - a weapon without entries: true, nothing counted, no write, every table the same value;
 *   - every other weapon byte for byte: each one's export, the whole export, settings.json and support_hand.json are
 *     the texts a store that never held the deleted weapon writes;
 *   - undo: the old values put back (what the editor's binder keeps) write the same texts as before, and so does
 *     Restore backup of the backup taken before the delete;
 *   - delete, then Save all: the deleted weapon gets no row back, it reads the shared placement;
 *   - delete, then Import: an export taken before brings the weapon back exactly; a file that does not name it leaves
 *     it deleted;
 *   - refusals: a NULL or too long key; nothing changes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tfp_settings.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

#define TARGET "5fecab819f96a3e8"
/* the target: idle and ads, an older row, a hand offset for idle; three other weapons and the shared row */
static const char FULL[] =
  "{\"format\": 1, \"first_person\": {"
  "\"action_placements\": {"
  "  \"" TARGET "\": {\"idle\": {\"x\": 0.15, \"y\": 0.01, \"z\": -0.12, \"yaw\": 1, \"pitch\": 2, \"roll\": 3}, \"ads\": {\"x\": 0, \"y\": 0.02, \"z\": 0}},"
  "  \"b6aff2195568767f\": {\"idle\": {\"x\": 0.1, \"y\": 0, \"z\": -0.1}},"
  "  \"28131d96503b1846\": {\"sprint\": {\"x\": 0.12, \"y\": 0.03, \"z\": -0.11, \"roll\": 4}},"
  "  \"__all\": {\"sprint\": {\"x\": 0.2, \"y\": 0, \"z\": -0.2}}},"
  "\"weapon_placements\": {\"" TARGET "\": {\"x\": 0.05, \"y\": 0.02, \"z\": -0.03}, \"0123456789abcdef\": {\"x\": 0.04, \"y\": 0, \"z\": -0.02}},"
  "\"placement\": {\"x\": 0.15, \"y\": 0, \"z\": -0.12}}}";
static const char WITHOUT[] =
  "{\"format\": 1, \"first_person\": {"
  "\"action_placements\": {"
  "  \"b6aff2195568767f\": {\"idle\": {\"x\": 0.1, \"y\": 0, \"z\": -0.1}},"
  "  \"28131d96503b1846\": {\"sprint\": {\"x\": 0.12, \"y\": 0.03, \"z\": -0.11, \"roll\": 4}},"
  "  \"__all\": {\"sprint\": {\"x\": 0.2, \"y\": 0, \"z\": -0.2}}},"
  "\"weapon_placements\": {\"0123456789abcdef\": {\"x\": 0.04, \"y\": 0, \"z\": -0.02}},"
  "\"placement\": {\"x\": 0.15, \"y\": 0, \"z\": -0.12}}}";
#define OFFSET(x) "{\"x\": " x ", \"y\": 0, \"z\": 0, \"yaw\": 0, \"pitch\": 0, \"roll\": 0}"
static const char HAND_FULL[] = "{\"format\": \"" TFP_SETTINGS_HAND_FORMAT "\", \"version\": 1, \"weapons\": {"
                                "\"" TARGET "\": {\"idle\": " OFFSET("0.01") ", \"reload\": " OFFSET("0.02") "},"
                                "\"b6aff2195568767f\": {\"idle\": " OFFSET("-0.01") "}}}";
static const char HAND_WITHOUT[] = "{\"format\": \"" TFP_SETTINGS_HAND_FORMAT "\", \"version\": 1, \"weapons\": {"
                                   "\"b6aff2195568767f\": {\"idle\": " OFFSET("-0.01") "}}}";
static const char *const OTHERS[] = {"b6aff2195568767f", "28131d96503b1846", "0123456789abcdef", "__all"};

static void namer(void *user, const char *key, const char **name, const char **category, int *rank) {
  (void)user; (void)key;
  *name = NULL, *category = "Other", *rank = 3;
}
static char *export_of(const TfpSettings *s, const char *only, bool global) {
  int weapons = 0;
  const size_t n = tfp_settings_write_export(s, only, global, namer, NULL, NULL, 0, &weapons);
  char *text = malloc(n + 1);
  tfp_settings_write_export(s, only, global, namer, NULL, text, n + 1, &weapons);
  return text;
}
static char *settings_of(const TfpSettings *s) {
  const size_t n = tfp_settings_write(s, NULL, 0);
  char *text = malloc(n + 1);
  tfp_settings_write(s, text, n + 1);
  return text;
}
static char *hand_of(const TfpSettings *s) {
  const size_t n = tfp_settings_write_hand(s, NULL, 0);
  char *text = malloc(n + 1);
  tfp_settings_write_hand(s, text, n + 1);
  return text;
}
static bool same_text(char *a, char *b) {   /* frees both */
  const bool same = a && b && !strcmp(a, b);
  if (!same && a && b) fprintf(stderr, "  ---- got\n%s\n  ---- wanted\n%s\n", a, b);
  free(a); free(b);
  return same;
}
static void load(TfpSettings *s, const char *settings, const char *hand) {
  char why[200];
  CHECK(tfp_settings_load(s, settings, strlen(settings), why, sizeof why));
  CHECK(tfp_settings_load_hand(s, hand, strlen(hand), why, sizeof why));
  /* the first write of any key gives the nil keys their defaults (retail's rule): done here once, so that the texts
   * compared are of the same keys */
  const char *problem = NULL;
  CHECK(tfp_settings_set(s, TFP_SET_placement, s->field[TFP_SET_placement], &problem));
}
static bool config_has(const TfpSettings *s, const char *key) {
  TfpActionConfig c;
  tfp_settings_action_config(s, &c);
  for (size_t i = 0; i < c.profile_count; i++) if (!strcmp(c.profiles[i].id, key)) return true;
  for (size_t i = 0; i < c.legacy_count; i++) if (!strcmp(c.legacy[i].id, key)) return true;
  return false;
}

int main(void) {
  static TfpSettings s, without, again;
  const char *why = NULL;
  TfpSettingsDeleted gone;

  /* ---- a weapon with entries ---- */
  load(&s, FULL, HAND_FULL);
  load(&without, WITHOUT, HAND_WITHOUT);
  CHECK(tfp_settings_weapon_saved(&s, TARGET) && tfp_settings_weapon_saved(&s, "b6aff2195568767f") && tfp_settings_weapon_saved(&s, "0123456789abcdef"));
  CHECK(!tfp_settings_weapon_saved(&s, "1111222233334444") && !tfp_settings_weapon_saved(&s, NULL));
  char *before_settings = settings_of(&s), *before_hand = hand_of(&s), *before_target = export_of(&s, TARGET, false);
  char *before_backup = export_of(&s, NULL, true);
  char *before_others[4];
  for (int i = 0; i < 4; i++) before_others[i] = export_of(&s, OTHERS[i], false);
  const TfpSettingsValue *old_p = s.field[TFP_SET_action_placements], *old_l = s.field[TFP_SET_weapon_placements], *old_g = s.field[TFP_SET_placement];
  const TfpSettingsValue *old_h = s.hand;
  const uint64_t writes = s.writes, hand_writes = s.hand_writes;
  memset(&gone, 0x55, sizeof gone);
  CHECK(tfp_settings_delete_weapon(&s, TARGET, &gone, &why) && !why);
  CHECK(gone.actions == 2 && gone.older && gone.hands == 2);
  CHECK(s.writes == writes + 2 && s.hand_writes == hand_writes + 1);   /* two fields of settings.json, support_hand.json once */
  CHECK(!tfp_settings_weapon_saved(&s, TARGET) && !config_has(&s, TARGET));
  CHECK(s.field[TFP_SET_placement] == old_g);                           /* the global placement is not the weapon's */
  {
    double v[6];
    const char *source = NULL;
    tfp_settings_hand(&s, TARGET, TFP_ACT_IDLE, v, &source);
    CHECK(v[0] == 0 && !strcmp(source, "none"));                        /* the hand follows the defaults too */
  }
  /* every other weapon byte for byte, and the files as a store that never held the weapon writes them */
  for (int i = 0; i < 4; i++) CHECK(same_text(export_of(&s, OTHERS[i], false), strdup(before_others[i])));
  CHECK(same_text(export_of(&s, NULL, false), export_of(&without, NULL, false)));
  CHECK(same_text(settings_of(&s), settings_of(&without)));
  CHECK(same_text(hand_of(&s), hand_of(&without)));
  {
    int weapons = -1;
    CHECK(tfp_settings_write_export(&s, TARGET, false, namer, NULL, NULL, 0, &weapons) > 0 && weapons == 0);   /* nothing left to export */
  }

  /* ---- a weapon without entries: nothing counted, nothing written, the same values ---- */
  const TfpSettingsValue *now_p = s.field[TFP_SET_action_placements], *now_l = s.field[TFP_SET_weapon_placements], *now_h = s.hand;
  const uint64_t w2 = s.writes, h2 = s.hand_writes;
  memset(&gone, 0x55, sizeof gone);
  CHECK(tfp_settings_delete_weapon(&s, TARGET, &gone, &why));            /* again: nothing left */
  CHECK(gone.actions == 0 && !gone.older && gone.hands == 0 && s.writes == w2 && s.hand_writes == h2);
  CHECK(tfp_settings_delete_weapon(&s, "1111222233334444", &gone, &why) && gone.actions == 0 && !gone.older && gone.hands == 0);
  CHECK(s.writes == w2 && s.hand_writes == h2 && s.field[TFP_SET_action_placements] == now_p && s.field[TFP_SET_weapon_placements] == now_l && s.hand == now_h);
  CHECK(tfp_settings_delete_weapon(&s, "1111222233334444", NULL, NULL));   /* the counts and the reason are optional */
  /* a row that holds no action and nothing else: not saved, and taken out all the same */
  {
    TfpActionProfile rows[2];
    memset(rows, 0, sizeof rows);
    rows[0].id = "a2446edbc2e5e405";
    rows[1].id = "b6aff2195568767f"; rows[1].has = 1u << TFP_ACT_IDLE; rows[1].action[TFP_ACT_IDLE] = (TfpActionPlacement){.1, 0, -.1, 0, 0, 0, TFP_PLACE_XYZ};
    static TfpSettings empty_row;
    CHECK(tfp_settings_defaults(&empty_row));
    CHECK(tfp_settings_set(&empty_row, TFP_SET_action_placements, tfp_settings_new_profiles(&empty_row, rows, 2), &why));
    CHECK(!tfp_settings_weapon_saved(&empty_row, "a2446edbc2e5e405"));
    CHECK(tfp_settings_delete_weapon(&empty_row, "a2446edbc2e5e405", &gone, &why) && gone.actions == 0);
    CHECK(empty_row.field[TFP_SET_action_placements]->count == 1 && tfp_settings_row(empty_row.field[TFP_SET_action_placements], "b6aff2195568767f") == 0);
    tfp_settings_free(&empty_row);
  }

  /* ---- refusals: nothing changes ---- */
  CHECK(!tfp_settings_delete_weapon(&s, NULL, &gone, &why) && why);
  why = NULL;
  CHECK(!tfp_settings_delete_weapon(&s, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", &gone, &why) && why);
  CHECK(!tfp_settings_delete_weapon(&s, "", &gone, &why) && why);
  CHECK(s.writes == w2 && s.hand_writes == h2);

  /* ---- undo: the values kept from before put back write exactly what was there ---- */
  CHECK(tfp_settings_set(&s, TFP_SET_action_placements, old_p, &why) && tfp_settings_set(&s, TFP_SET_weapon_placements, old_l, &why));
  CHECK(tfp_settings_put_hand(&s, old_h, &why));
  CHECK(tfp_settings_weapon_saved(&s, TARGET) && config_has(&s, TARGET));
  {
    char *a = settings_of(&s), *b = hand_of(&s), *c = export_of(&s, TARGET, false);
    CHECK(!strcmp(a, before_settings) && !strcmp(b, before_hand) && !strcmp(c, before_target));
    free(a); free(b); free(c);
  }
  /* Restore backup of the backup taken before the delete: the same */
  CHECK(tfp_settings_delete_weapon(&s, TARGET, &gone, &why) && gone.actions == 2);
  {
    static TfpSettingsImport in;
    char problem[200];
    int changed = 0;
    CHECK(tfp_settings_read_export(before_backup, strlen(before_backup), &in, problem, sizeof problem) && in.complete);
    CHECK(tfp_settings_restore_backup(&s, &in, &changed, &why) && changed == 4);
    char *a = settings_of(&s), *b = hand_of(&s);
    CHECK(!strcmp(a, before_settings) && !strcmp(b, before_hand));
    free(a); free(b);
  }

  /* ---- delete, then Save all (idle for every weapon, src/action_select.c tfp_action_saved): no row comes back for the
   * deleted weapon; it reads the shared row ---- */
  CHECK(tfp_settings_delete_weapon(&s, TARGET, &gone, &why) && !tfp_settings_weapon_saved(&s, TARGET));
  {
    static TfpActionProfile rows[TFP_SETTINGS_ROWS + 1];
    TfpActionConfig config;
    size_t count = 0;
    const char *error = NULL;
    const TfpActionPlacement shared = {.11, .01, -.13, 0, 0, 0, TFP_PLACE_ALL};
    tfp_settings_action_config(&s, &config);
    CHECK(tfp_action_saved(&config, TARGET, TFP_ACT_IDLE, &shared, true, rows, TFP_SETTINGS_ROWS + 1, &count, &error));
    CHECK(tfp_settings_set(&s, TFP_SET_action_placements, tfp_settings_new_profiles(&s, rows, count), &why));
    CHECK(!config_has(&s, TARGET) && !tfp_settings_weapon_saved(&s, TARGET));
    const TfpSettingsValue *p = s.field[TFP_SET_action_placements];
    const int all = tfp_settings_row(p, "__all");
    CHECK(all >= 0 && (p->profiles[all].has & 1u << TFP_ACT_IDLE) && p->profiles[all].action[TFP_ACT_IDLE].x == .11);
    CHECK(tfp_settings_weapon_saved(&s, "__all"));
  }

  /* ---- delete, then Import: an export of the weapon taken before brings it back exactly; one that does not name it
   * leaves it deleted ---- */
  {
    static TfpSettingsImport in;
    char problem[200];
    int changed = 0;
    CHECK(tfp_settings_read_export(before_others[0], strlen(before_others[0]), &in, problem, sizeof problem));
    CHECK(tfp_settings_apply_import(&s, &in, &changed, &why));
    CHECK(!tfp_settings_weapon_saved(&s, TARGET));
    CHECK(tfp_settings_read_export(before_target, strlen(before_target), &in, problem, sizeof problem) && in.count == 1);
    CHECK(tfp_settings_apply_import(&s, &in, &changed, &why) && changed == 3);
    CHECK(tfp_settings_weapon_saved(&s, TARGET) && config_has(&s, TARGET));
    CHECK(same_text(export_of(&s, TARGET, false), strdup(before_target)));
    /* and deleted again: gone, the others as they are */
    char *others_now = export_of(&s, "b6aff2195568767f", false);
    CHECK(tfp_settings_delete_weapon(&s, TARGET, &gone, &why) && gone.actions == 2 && gone.older && gone.hands == 2);
    CHECK(same_text(export_of(&s, "b6aff2195568767f", false), others_now));
  }

  /* a store loaded again from what it wrote after the delete: still deleted */
  {
    char *text = settings_of(&s), *hand = hand_of(&s);
    char problem[200];
    CHECK(tfp_settings_load(&again, text, strlen(text), problem, sizeof problem) && tfp_settings_load_hand(&again, hand, strlen(hand), problem, sizeof problem));
    CHECK(!tfp_settings_weapon_saved(&again, TARGET) && tfp_settings_weapon_saved(&again, "b6aff2195568767f"));
    free(text); free(hand);
  }

  free(before_settings); free(before_hand); free(before_target); free(before_backup);
  for (int i = 0; i < 4; i++) free(before_others[i]);
  tfp_settings_free(&s); tfp_settings_free(&without); tfp_settings_free(&again);
  if (failures) { printf("weapon delete: FAILED %d checks\n", failures); return 1; }
  puts("weapon delete: one weapon's saved placement out (every action, the older row, the support hand), others byte for byte, nothing saved: "
       "nothing written, undo and Restore backup exact, then Save all and Import");
  return 0;
}
