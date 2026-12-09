#!/usr/bin/env bash
# Delete this weapon's saved placement: the settings store's part (src/tfp_settings.c): tests/weapon_delete_test.c.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
mkdir -p "$TFP_ROOT/work/tests"
"$TFP_CC" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/src/tfp_settings.c" "$TFP_ROOT/src/action_select.c" "$TFP_ROOT/tests/weapon_delete_test.c" -lm -o "$TFP_ROOT/work/tests/weapon_delete"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/weapon_delete"
