#!/usr/bin/env bash
# Round 81's check: the skin copy hook's cost accumulators and the frame times (src/hook_cost.h).
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/hook_cost_test.c" -o "$TFP_WORK/hook_cost"
"$TFP_WORK/hook_cost"
