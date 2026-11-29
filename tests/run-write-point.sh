#!/usr/bin/env bash
# Round 69: the arm drive's write point (src/write_point.h), with a recorder for the drive.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/write_point_test.c" -o "$TFP_WORK/write_point"
"$TFP_WORK/write_point"
