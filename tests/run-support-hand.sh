#!/usr/bin/env bash
# The support hand's offset (src/support_hand.h): maths, choice, ease, support_hand.json, export and import (tests/support_hand_test.c),
# then the build before it (1c54cd2, 0.7.2) reading what this build writes: settings.json with offsets saved, an export
# carrying "support_hand", and a backup carrying the "complete" record of Restore backup.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
TFP_WORK="$TFP_ROOT/work/tests/support-hand"
mkdir -p "$TFP_WORK"
"$TFP_CC" -std=c11 -Wall -Wextra -Werror -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/src/tfp_settings.c" "$TFP_ROOT/src/action_select.c" "$TFP_ROOT/tests/support_hand_test.c" -lm -o "$TFP_WORK/support_hand"
ASAN_OPTIONS=detect_leaks=0 "$TFP_WORK/support_hand" "$TFP_WORK"
# src/mod_view.c (Windows only) reads support_hand.json into a buffer of the size the loader and the writer take: one number.
if ! grep -q 'hand_text\[TFP_SETTINGS_HAND_MAX\]' "$TFP_ROOT/src/mod_view.c" || ! grep -q 'TFP_SETTINGS_HAND_MAX' "$TFP_ROOT/src/wire_settings.c"; then
  echo "support hand: FAILED src/mod_view.c's read buffer or src/wire_settings.c's write limit is not TFP_SETTINGS_HAND_MAX"; exit 1
fi
TFP_OLD="${TFP_OLD:-1c54cd2}"
if git -C "$TFP_ROOT" cat-file -e "$TFP_OLD:src/tfp_settings.c" 2>/dev/null; then
  rm -rf "$TFP_WORK/old"; mkdir -p "$TFP_WORK/old"
  git -C "$TFP_ROOT" archive "$TFP_OLD" src | tar -x -C "$TFP_WORK/old"
  "$TFP_CC" -std=c11 -w -I "$TFP_WORK/old/src" "$TFP_WORK/old/src/tfp_settings.c" "$TFP_WORK/old/src/action_select.c" \
    "$TFP_ROOT/tests/old_loader_check.c" -lm -o "$TFP_WORK/old_loader_check"
  "$TFP_CC" -std=c11 -w -I "$TFP_WORK/old/src" "$TFP_WORK/old/src/tfp_settings.c" "$TFP_WORK/old/src/action_select.c" \
    "$TFP_ROOT/tests/old_export_check.c" -lm -o "$TFP_WORK/old_export_check"
  "$TFP_WORK/old_loader_check" "$TFP_WORK/settings-with-hand.json"
  "$TFP_WORK/old_export_check" "$TFP_WORK/export-with-hand.json" | tee "$TFP_WORK/old-import.txt"
  grep -q "read 3 weapons" "$TFP_WORK/old-import.txt"
  # a backup with the "complete" record (Restore backup's): the build before skips the record and imports it as a merge
  "$TFP_WORK/old_export_check" "$TFP_WORK/backup-complete.json" | tee "$TFP_WORK/old-backup.txt"
  grep -q "read 2 weapons" "$TFP_WORK/old-backup.txt"
  echo "support hand: the build before ($TFP_OLD) reads the settings.json this build writes with offsets saved, and imports its export and its backup"
else
  echo "support hand: commit $TFP_OLD is not in this clone; the build before was not run on the files"
fi
