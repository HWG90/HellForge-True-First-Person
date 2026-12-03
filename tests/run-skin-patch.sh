#!/usr/bin/env bash
# Round 74: the skin messages (src/skin_patch.h).
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/skin_patch_test.c" -lm -o "$TFP_WORK/skin_patch"
"$TFP_WORK/skin_patch"
