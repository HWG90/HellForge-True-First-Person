#!/usr/bin/env bash
# Round 80b: an arm piece's nodes on the rig's upper body lowered at a wide field of view (src/piece_drop.h): tests/piece_drop_test.c.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$TFP_ROOT/work/tests"
cc -std=c11 -O1 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined -g -I "$TFP_ROOT/src" -I "$TFP_ROOT/tests" "$TFP_ROOT/tests/piece_drop_test.c" -lm -o "$TFP_ROOT/work/tests/piece_drop_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/piece_drop_test"
