#!/usr/bin/env bash
# Round 85: the copy of the body's arms hung from shoulders fixed in the camera's frame (src/arm_anchor.h), and its write point.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/arm_anchor_test.c" -o "$TFP_WORK/arm_anchor" -lm
"$TFP_WORK/arm_anchor"
