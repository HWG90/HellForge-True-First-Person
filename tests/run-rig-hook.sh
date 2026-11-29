#!/usr/bin/env bash
# Round 74: the rig hook's pins and rule (src/rig_hook.h) and the copy watch's DR7 (src/copy_watch.h).
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/rig_hook_test.c" -o "$TFP_WORK/rig_hook"
"$TFP_WORK/rig_hook"
