#!/usr/bin/env bash
# Editor hardening (0.7.2): the placement export file and its import (src/tfp_settings.c): tests/placement_io_test.c.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
mkdir -p "$TFP_ROOT/work/tests"
"$TFP_CC" -std=c11 -Wall -Wextra -Werror -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/src/tfp_settings.c" "$TFP_ROOT/src/action_select.c" "$TFP_ROOT/tests/placement_io_test.c" -lm -o "$TFP_ROOT/work/tests/placement_io"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/placement_io"
