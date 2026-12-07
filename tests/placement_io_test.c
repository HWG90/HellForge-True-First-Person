/* Editor hardening (0.7.2): the placement export file and its import (src/tfp_settings.h "placement export and import").
 * The tester's request: export all placements, or one weapon's, to a readable file with weapon names; import such a file
 * without touching what it does not name; keep settings.json's own format. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tfp_settings.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

static const char SETTINGS[] =
  "{\"format\": 1, \"first_person\": {"
  "\"action_placements\": {"
  "  \"5fecab819f96a3e8\": {\"idle\": {\"x\": 0.15, \"y\": 0.01, \"z\": -0.12, \"yaw\": 1, \"pitch\": 2, \"roll\": 3}, \"ads\": {\"x\": 0, \"y\": 0, \"z\": 0}},"
  "  \"b6aff2195568767f\": {\"idle\": {\"x\": 0.1, \"y\": 0, \"z\": -0.1}},"
  "  \"__all\": {\"sprint\": {\"x\": 0.2, \"y\": 0, \"z\": -0.2}}},"
  "\"weapon_placements\": {\"0123456789abcdef\": {\"x\": 0.05, \"y\": 0.02, \"z\": -0.03}},"
  "\"placement\": {\"x\": 0.15, \"y\": 0, \"z\": -0.12}}}";

static void namer(void *user, const char *key, const char **name, const char **category, int *rank) {
  (void)user;
  if (!strcmp(key, "5fecab819f96a3e8")) *name = "AR-23 Liberator", *category = "Primary", *rank = 0;
  else if (!strcmp(key, "b6aff2195568767f")) *name = "P-2 \"Peacemaker\"", *category = "Secondary", *rank = 1;
  else if (!strcmp(key, "__all")) *name = "All weapons (shared)", *category = "Other", *rank = 3;
  else *name = NULL, *category = "Other", *rank = 3;
}
static char *export_text(const TfpSettings *s, const char *only, bool global, int *weapons) {
  size_t n = tfp_settings_write_export(s, only, global, namer, NULL, NULL, 0, weapons);
  char *text = malloc(n + 1);
  CHECK(tfp_settings_write_export(s, only, global, namer, NULL, text, n + 1, weapons) == n);
  CHECK(strlen(text) == n);
  return text;
}
static const TfpActionProfile *row(const TfpSettings *s, const char *key) {
  const TfpSettingsValue *v = s->field[TFP_SET_action_placements];
  int i = v ? tfp_settings_row(v, key) : -1;
  return i < 0 ? NULL : &v->profiles[i];
}

int main(void) {
  static TfpSettings s, other;
  static TfpSettingsImport in;
  char why[200];
  CHECK(tfp_settings_load(&s, SETTINGS, strlen(SETTINGS), why, sizeof why));

  /* every weapon: readable names and categories, in the editor list's order, the key kept */
  int weapons = -1;
  char *all = export_text(&s, NULL, false, &weapons);
  CHECK(weapons == 4);
  CHECK(strstr(all, "\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\"") && strstr(all, "\"version\": 1"));
  CHECK(strstr(all, "\"name\": \"AR-23 Liberator\"") && strstr(all, "\"category\": \"Primary\""));
  CHECK(strstr(all, "\"name\": \"P-2 \\\"Peacemaker\\\"\""));                       /* escaped */
  CHECK(strstr(all, "\"key\": \"0123456789abcdef\"") && strstr(all, "\"older\": {"));  /* a weapon_placements row */
  CHECK(strstr(all, "AR-23") < strstr(all, "Peacemaker") && strstr(all, "Peacemaker") < strstr(all, "All weapons"));
  CHECK(!strstr(all, "\"global\""));                                                 /* an export leaves the global out */

  /* read back: the same placements */
  CHECK(tfp_settings_read_export(all, strlen(all), &in, why, sizeof why));
  CHECK(in.count == 4 && !in.has_global && in.placements == 5);
  bool seen = false;
  for (size_t i = 0; i < in.count; i++)
    if (!strcmp(in.ids[i], "5fecab819f96a3e8")) {
      seen = true;
      CHECK(!strcmp(in.names[i], "AR-23 Liberator"));
      CHECK(in.profiles[i].has == (1u << TFP_ACT_IDLE | 1u << TFP_ACT_ADS));
      CHECK(in.profiles[i].action[TFP_ACT_IDLE].x == .15 && in.profiles[i].action[TFP_ACT_IDLE].roll == 3);
    }
  CHECK(seen);

  /* one weapon only */
  char *one = export_text(&s, "5fecab819f96a3e8", false, &weapons);
  CHECK(weapons == 1 && strstr(one, "AR-23") && !strstr(one, "Peacemaker") && !strstr(one, "__all"));
  /* a backup holds the global as well */
  char *backup = export_text(&s, NULL, true, &weapons);
  CHECK(strstr(backup, "\"global\": {"));
  CHECK(tfp_settings_read_export(backup, strlen(backup), &in, why, sizeof why) && in.has_global && in.global.z == -.12);

  /* import into a store that has other placements: the file's actions replace, the rest stays */
  static const char MINE[] =
    "{\"format\": 1, \"first_person\": {\"action_placements\": {"
    "\"5fecab819f96a3e8\": {\"idle\": {\"x\": 0.3, \"y\": 0, \"z\": 0}, \"sprint\": {\"x\": 0.25, \"y\": 0, \"z\": 0}},"
    "\"ffffffffffffffff\": {\"idle\": {\"x\": 0.01, \"y\": 0, \"z\": 0}}}, \"placement\": {\"x\": 0.1, \"y\": 0, \"z\": -0.1}}}";
  CHECK(tfp_settings_load(&other, MINE, strlen(MINE), why, sizeof why));
  const uint64_t before = other.writes;
  CHECK(tfp_settings_read_export(one, strlen(one), &in, why, sizeof why));
  int changed = -1;
  const char *problem = NULL;
  CHECK(tfp_settings_apply_import(&other, &in, &changed, &problem) && changed == 1 && other.writes > before);
  const TfpActionProfile *mine = row(&other, "5fecab819f96a3e8");
  CHECK(mine && mine->action[TFP_ACT_IDLE].x == .15 && mine->action[TFP_ACT_IDLE].yaw == 1);     /* replaced */
  CHECK(mine && (mine->has >> TFP_ACT_SPRINT & 1) && mine->action[TFP_ACT_SPRINT].x == .25);    /* kept */
  CHECK(mine && (mine->has >> TFP_ACT_ADS & 1));                                                /* added */
  CHECK(row(&other, "ffffffffffffffff") && row(&other, "ffffffffffffffff")->action[TFP_ACT_IDLE].x == .01); /* untouched */
  CHECK(other.field[TFP_SET_placement]->placement.x == .1);                                     /* no global in an export */
  /* settings.json's format is unchanged: what the store writes loads again as settings */
  size_t length = tfp_settings_write(&other, NULL, 0);
  char *settings = malloc(length + 1);
  tfp_settings_write(&other, settings, length + 1);
  static TfpSettings again;
  CHECK(tfp_settings_load(&again, settings, length, why, sizeof why));
  CHECK(row(&again, "5fecab819f96a3e8") && row(&again, "5fecab819f96a3e8")->action[TFP_ACT_ADS].x == 0);
  tfp_settings_free(&again);
  free(settings);

  /* the backup restores the global too */
  CHECK(tfp_settings_read_export(backup, strlen(backup), &in, why, sizeof why));
  CHECK(tfp_settings_apply_import(&other, &in, &changed, &problem) && changed == 3);
  CHECK(other.field[TFP_SET_placement]->placement.x == .15);
  CHECK(other.field[TFP_SET_weapon_placements] && tfp_settings_row(other.field[TFP_SET_weapon_placements], "0123456789abcdef") >= 0);

  /* refusals: nothing usable, `why` says what */
  static const struct { const char *json, *why; } BAD[] = {
    {"[]", "object"},
    {"{\"format\": \"something-else\", \"version\": 1, \"weapons\": []}", "format"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 2, \"weapons\": []}", "version"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"key\": \"a\", \"actions\": {\"idle\": {\"x\": 0.9, \"y\": 0, \"z\": 0}}}]}", "50 cm"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"key\": \"a\", \"actions\": {\"idle\": {\"x\": 0, \"y\": 0, \"z\": 0, \"yaw\": 120}}}]}", "90"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"key\": \"a\", \"actions\": {\"jump\": {\"x\": 0, \"y\": 0, \"z\": 0}}}]}", "action"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"key\": \"a\", \"actions\": {\"idle\": {\"x\": 0, \"y\": 0, \"z\": 0, \"w\": 1}}}]}", "x, y, z"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"key\": \"a\"}, {\"key\": \"a\"}]}", "twice"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"name\": \"no key\"}]}", "key"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"weapons\": [{\"key\": \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}]}", "key"},
    {"{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1}", "weapons"},
    {"not json", "JSON"},
  };
  for (size_t i = 0; i < sizeof BAD / sizeof *BAD; i++) {
    why[0] = 0;
    const bool read = tfp_settings_read_export(BAD[i].json, strlen(BAD[i].json), &in, why, sizeof why);
    CHECK(!read);
    if (read || !strstr(why, BAD[i].why)) fprintf(stderr, "  bad file %zu: why=\"%s\" (wanted \"%s\")\n", i, why, BAD[i].why);
  }
  /* a member the reader does not know (a later build's) is skipped */
  static const char LATER[] = "{\"format\": \"" TFP_SETTINGS_EXPORT_FORMAT "\", \"version\": 1, \"made_by\": \"x\", \"weapons\": "
                              "[{\"key\": \"a\", \"colour\": 3, \"actions\": {\"idle\": {\"x\": 0, \"y\": 0, \"z\": 0}}}]}";
  CHECK(tfp_settings_read_export(LATER, strlen(LATER), &in, why, sizeof why) && in.count == 1 && in.placements == 1);

  free(all); free(one); free(backup);
  tfp_settings_free(&s);
  tfp_settings_free(&other);
  if (failures) { printf("placement io: FAILED %d checks\n", failures); return 1; }
  puts("placement io: export (all, one weapon, backup with the global), read back, merge import, refusals, settings.json format kept");
  return 0;
}
