#!/usr/bin/env bash
# Round 57: the start-up breadcrumbs (src/start_trace.c): tests/start_trace_test.c over an in-memory file.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
cc -std=c11 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/src/start_trace.c" "$TFP_ROOT/tests/start_trace_test.c" -o "$TFP_WORK/start_trace_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_WORK/start_trace_test"
