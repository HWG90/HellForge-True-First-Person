#!/usr/bin/env bash
# Round 60, the motion feel: idle sway, weapon cant and landing dip in src/motion_math.c, and the camera's share of
# the dip through the presented eye's jump code (src/camera_continuity.h): tests/motion_feel_test.c; the weapon's dip
# through the real motion runtime's jump guard: tests/motion_feel_runtime_test.c.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
mkdir -p "$TFP_ROOT/work/tests"
"$TFP_CC" -std=c11 -O1 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g \
  -I "$TFP_ROOT/src" -I "$TFP_ROOT/tests" "$TFP_ROOT/src/motion_math.c" "$TFP_ROOT/tests/motion_feel_test.c" -lm \
  -o "$TFP_ROOT/work/tests/motion_feel_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/motion_feel_test" || tfp_failed=1
# Round 60 review: the weapon's dip through the real motion runtime and its jump guard (soften): tests/motion_feel_runtime_test.c.
TFP_SOURCES=()
for tfp_unit in motion_runtime motion_math action_select locomotion action_state snapshot backend; do TFP_SOURCES+=("$TFP_ROOT/src/$tfp_unit.c"); done
"$TFP_CC" -std=c11 -O1 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g \
  -I "$TFP_ROOT/src" "${TFP_SOURCES[@]}" "$TFP_ROOT/tests/motion_feel_runtime_test.c" -lm -o "$TFP_ROOT/work/tests/motion_feel_runtime_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/motion_feel_runtime_test"
[ -z "${tfp_failed:-}" ]
