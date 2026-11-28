#!/usr/bin/env bash
# Round 58: what HellForge's sandbox takes from the mod (src/sandbox_env.h). tests/sandbox_env_test.c injects each
# failure of the platform's answers; tests/sandbox_win_test.c runs the Windows answers (src/wire_win_sandbox.c) under
# Wine in a scratch prefix (TFP_WINEPREFIX, default ~/.cache/tfp-wine-tests) with a real read-only folder. No window is
# opened. Without HellForge's zig or wine the Windows part says so and stops.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$TFP_ROOT/work/tests"
cc -std=c11 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -g -I "$TFP_ROOT/src" -DTFP_SRC="\"$TFP_ROOT/src\"" \
  "$TFP_ROOT/src/sandbox_env.c" "$TFP_ROOT/tests/sandbox_env_test.c" -o "$TFP_ROOT/work/tests/sandbox_env_test"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/sandbox_env_test"
TFP_HF="${HF:-$HOME/.local/share/hellforge-prefix/pfx/drive_c/users/steamuser/Documents/HellForge}"
TFP_ZIG="${ZIG:-$TFP_HF/tools/zig-linux/zig}"
export ZIG_GLOBAL_CACHE_DIR="$TFP_ROOT/work/zig-global"
mkdir -p "$ZIG_GLOBAL_CACHE_DIR"
if [ ! -x "$TFP_ZIG" ]; then echo "Sandbox win: skipped (HellForge's zig not found)"; exit 0; fi
"$TFP_ZIG" cc -std=c11 -fms-extensions -target x86_64-windows-gnu -O2 -UNDEBUG -Wall -Wextra -Werror -I "$TFP_ROOT/src" \
  "$TFP_ROOT/src/sandbox_env.c" "$TFP_ROOT/src/wire_win_sandbox.c" "$TFP_ROOT/tests/sandbox_win_test.c" -ladvapi32 \
  -o "$TFP_ROOT/work/tests/sandbox_win_test.exe"
if ! command -v wine >/dev/null; then echo "Sandbox win: built; not run (no wine)"; exit 0; fi
tfp_scratch="$(mktemp -d "${TMPDIR:-/tmp}/tfp-sandbox.XXXXXX")"
trap 'chmod -R u+w "$tfp_scratch" 2>/dev/null || true; rm -rf "$tfp_scratch"' EXIT
mkdir -p "$tfp_scratch/readonly" "$tfp_scratch/scratch" "$tfp_scratch/settings/Goose/HellForge/TrueFirstPerson"
chmod 555 "$tfp_scratch/readonly" "$tfp_scratch/settings/Goose/HellForge/TrueFirstPerson"
TFP_PREFIX="${TFP_WINEPREFIX:-$HOME/.cache/tfp-wine-tests}"
mkdir -p "$TFP_PREFIX"
tfp_out="$(env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="$TFP_PREFIX" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" \
  timeout 300 wine "$TFP_ROOT/work/tests/sandbox_win_test.exe" "Z:$tfp_scratch/readonly" "Z:$tfp_scratch/scratch" "Z:$tfp_scratch/settings" 2>/dev/null | tr -d '\r' || true)"
echo "$tfp_out"
echo "$tfp_out" | grep -q "^Sandbox win: [0-9]* checks, 0 failed"
