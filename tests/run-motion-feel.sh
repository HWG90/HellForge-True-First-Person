#!/usr/bin/env bash
# Round 60, the motion feel: idle sway, weapon cant and landing dip in src/motion_math.c, and the camera's share of
# the dip through the presented eye's jump code (src/camera_continuity.h): tests/motion_feel_test.c.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
mkdir -p "$TFP_ROOT/work/tests"
"$TFP_CC" -std=c11 -O1 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g \
  -I "$TFP_ROOT/src" -I "$TFP_ROOT/tests" "$TFP_ROOT/src/motion_math.c" "$TFP_ROOT/tests/motion_feel_test.c" -lm \
  -o "$TFP_ROOT/work/tests/motion_feel_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/motion_feel_test"
