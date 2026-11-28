#!/usr/bin/env bash
# Round 55e, THE CATCH through the camera helper (tests/camera_catch_helper_test.cpp, on the differential test's fake
# game memory), and the replay of tools/harness/replay_filter.c "event" against it. Needs g++ and Linux
# (process_vm_readv); no retail source.
set -euo pipefail
TFP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TFP_CC="${CC:-cc}"
mkdir -p "$TFP_ROOT/work/tests"
if ! command -v g++ >/dev/null || [ "$(uname -s)" != Linux ]; then echo "Camera catch helper: skipped (g++ or Linux not found)"; exit 0; fi
"$TFP_CC" -std=c11 -O1 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined -g -I "$TFP_ROOT/src" -c "$TFP_ROOT/src/camera_helper.c" \
  -o "$TFP_ROOT/work/tests/camera_helper_catch.o"
g++ -std=c++17 -O1 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined -g -I "$TFP_ROOT/src" -I "$TFP_ROOT/tests" \
  "$TFP_ROOT/tests/camera_catch_helper_test.cpp" "$TFP_ROOT/work/tests/camera_helper_catch.o" -lm -o "$TFP_ROOT/work/tests/camera_catch_helper_test"
# the replay as tools/harness/replay.py builds it (against this tree's headers)
"$TFP_CC" -std=c11 -O1 -ffp-contract=off -I "$TFP_ROOT/src" "$TFP_ROOT/tools/harness/replay_filter.c" -lm -o "$TFP_ROOT/work/tests/replay_filter_catch"
ASAN_OPTIONS=detect_leaks=0 "$TFP_ROOT/work/tests/camera_catch_helper_test" "$TFP_ROOT/work/tests/replay_filter_catch"
