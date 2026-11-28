#!/usr/bin/env bash
# Round 57: lua51.dll's hooks pass every call straight through until eng_arm, then act only on the game thread and the
# game's state (src/engine.c): tests/engine_passive_test.c over tests/wire_engine_host/windows.h and a counting fake lua51.dll.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_HF="${HF:-$HOME/.local/share/hellforge-prefix/pfx/drive_c/users/steamuser/Documents/HellForge}"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
cc -std=c11 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/tests/wire_engine_host" \
  -I "$TFP_HF/app/sdk" -I "$TFP_ROOT/src" "$TFP_ROOT/tests/engine_passive_test.c" -lm -o "$TFP_WORK/engine_passive_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_WORK/engine_passive_test"
