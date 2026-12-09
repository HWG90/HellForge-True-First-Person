#!/usr/bin/env bash
# The camera handshake with War Journalist's HellForge port (goose_photo.dll's goose_photo_camera_wanted): the resolve and
# poll unit with a fake module loader (tests/photo_handshake_test.c, src/photo_handshake.h), and the flag reaching the
# runtime's foreign branch through the wire (tests/photo_handshake_runtime_test.c, src/wire_rt.c).
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
mkdir -p "$TFP_ROOT/work/tests"
"$TFP_CC" -std=c11 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -I "$TFP_ROOT/src" \
  "$TFP_ROOT/tests/photo_handshake_test.c" -o "$TFP_ROOT/work/tests/photo_handshake"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/photo_handshake"
TFP_SOURCES=()
for tfp_unit in wire_rt wire_off wire_recovery wire_log tfp_runtime backend_ops controller recovery transition camera_adapter \
    fov_adapter near_adapter blur_adapter; do TFP_SOURCES+=("$TFP_ROOT/src/$tfp_unit.c"); done
"$TFP_CC" -std=c11 -Wall -Wextra -Werror -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -g \
  -I "$TFP_ROOT/src" "${TFP_SOURCES[@]}" "$TFP_ROOT/tests/photo_handshake_runtime_test.c" -lm -o "$TFP_ROOT/work/tests/photo_handshake_runtime"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/photo_handshake_runtime"
