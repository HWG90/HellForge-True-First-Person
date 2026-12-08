#!/usr/bin/env bash
# Arm shadows (src/arm_shadow.h, 2026-12-07).
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/arm_shadow_test.c" -o "$TFP_WORK/arm_shadow" -lm
"$TFP_WORK/arm_shadow"
