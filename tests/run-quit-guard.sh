#!/usr/bin/env bash
# Round 57: the quit guard (src/quit_guard.h, src/quit_guard_thunk.S):
#  1. tests/quit_guard_test.c: the 93-byte pin, refused on a changed body (against the saved game.dll image when present);
#  2. tests/quit_guard_thunk_test.c: the detour, assembled for this machine and called with the Windows convention, gives
#     the original RCX, RDX, R8, R9, XMM0-XMM3 and the stack arguments as the caller passed them;
#  3. tools/check_quit_thunk.py on the thunk assembled for Windows (HellForge's zig), as build.sh does.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_HF="${HF:-$HOME/.local/share/hellforge-prefix/pfx/drive_c/users/steamuser/Documents/HellForge}"
TFP_ZIG="${ZIG:-$TFP_HF/tools/zig-linux/zig}"
TFP_IMAGE="${TFP_GAME_IMAGE:-$HOME/Documents/ChatGPT/Linux HD2/native-work/evidence/game-pre1020.dll}"
TFP_WORK="$TFP_ROOT/work/tests"
mkdir -p "$TFP_WORK"
TFP_FLAGS=(-std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src")
cc "${TFP_FLAGS[@]}" -O1 "$TFP_ROOT/tests/quit_guard_test.c" -o "$TFP_WORK/quit_guard_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_WORK/quit_guard_test" "$TFP_IMAGE"
cc "${TFP_FLAGS[@]}" -O2 "$TFP_ROOT/src/quit_guard_thunk.S" "$TFP_ROOT/tests/quit_guard_thunk_test.c" -o "$TFP_WORK/quit_guard_thunk_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_WORK/quit_guard_thunk_test"
if [ -x "$TFP_ZIG" ]; then
  ZIG_GLOBAL_CACHE_DIR="$TFP_ROOT/work/zig-global" "$TFP_ZIG" cc -target x86_64-windows-gnu -c "$TFP_ROOT/src/quit_guard_thunk.S" -o "$TFP_WORK/quit_guard_thunk.obj"
  python3 "$TFP_ROOT/tools/check_quit_thunk.py" "$TFP_WORK/quit_guard_thunk.obj"
else
  echo "quit guard: HellForge's zig is not at $TFP_ZIG: the Windows thunk is checked by build.sh only"
fi
