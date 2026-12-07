/* A placement export read and imported by the importer of another commit of this repository: tests/run-support-hand.sh
 * compiles this file against that commit's src/tfp_settings.c (1c54cd2: 0.7.2's hardened editor, the build before the
 * support hand) to prove that a file this build exports, "support_hand" members and all, still imports there.
 *   old_export_check <export.json>    exit 0: read and applied, with what it held on stdout; 1: refused, with why */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tfp_settings.h"

int main(int argc, char **argv) {
  static char text[TFP_SETTINGS_MAX + 1];
  static TfpSettings s;
  static TfpSettingsImport in;
  char why[200] = "";
  const char *problem = NULL;
  FILE *file = argc == 2 ? fopen(argv[1], "rb") : NULL;
  if (!file) { printf("old importer: no file\n"); return 2; }
  size_t n = fread(text, 1, sizeof text, file);
  fclose(file);
  if (!tfp_settings_defaults(&s)) return 2;
  if (!tfp_settings_read_export(text, n, &in, why, sizeof why)) { printf("old importer: refused: %s\n", why); return 1; }
  int changed = 0;
  if (!tfp_settings_apply_import(&s, &in, &changed, &problem)) { printf("old importer: not applied: %s\n", problem ? problem : "?"); return 1; }
  const TfpSettingsValue *profiles = s.field[TFP_SET_action_placements];
  printf("old importer: read %zu weapons, %zu placements; applied, %zu placement profiles\n", in.count, in.placements, profiles ? profiles->count : 0);
  tfp_settings_free(&s);
  return 0;
}
