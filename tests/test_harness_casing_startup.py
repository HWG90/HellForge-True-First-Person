"""Exercise the casing dispatch registration with a controllable loader."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { TFP_CASING_CORRECTED, TFP_CASING_ALIGNED, TFP_CASING_REFUSED, TFP_CASING_RESULTS };
typedef long LONG;
typedef struct { int (*hook)(void *, uintptr_t, void *, void **); } HfApi;
static const uintptr_t game_exe = 0x140000000;
static struct { struct { bool enabled; } controller; } wire;
static bool casing_align_hooked, casing_update_hooked;
static LONG casing_align_thread, casing_other_thread;
static LONG casing_results[TFP_CASING_RESULTS], pump_casing_results[TFP_CASING_RESULTS];
static void *casing_move_original, *casing_update_original, *owner;
static unsigned calls, armed_calls;
static int scenario;
static uintptr_t registered[2];
static bool watching;

static LONG InterlockedCompareExchange(LONG *value, LONG next, LONG old) {
    LONG actual = *value;
    if (actual == old) *value = next;
    return actual;
}
static void InterlockedExchange(LONG *value, LONG next) { *value = next; }
static void say(const char *format, ...) { (void)format; }
static LONG GetCurrentThreadId(void) { return 17; }
static uintptr_t tfp_win_exe(void) { return game_exe; }
static void casing_move(void) {}
static void casing_update(void) {}
static unsigned pins;
static bool tfp_win_pin(uintptr_t address) {
    assert(address == (uintptr_t)casing_update);
    ++pins;
    return scenario != 4;
}
static bool casing_sites_known(uintptr_t exe) { return exe == game_exe && scenario != 2; }
static bool casing_update_site_known(uintptr_t exe) { return exe == game_exe && scenario != 3; }
static void tfp_arm_drive_watch_casing(bool enabled) {
    watching = enabled;
    ++armed_calls;
}
static int hook(void *mod, uintptr_t target, void *detour, void **original) {
    assert(mod == owner && calls < 2 && !watching && casing_align_thread == 0);
    registered[calls++] = target;
    if (target == game_exe + 0x1875a0) {
        assert(detour == (void *)casing_update);
        if (scenario == 5) return 1;
    } else {
        assert(target == game_exe + 0x181f20 && detour == (void *)casing_move);
        assert(casing_update_hooked && casing_update_original);
        if (scenario == 6) return 1;
    }
    *original = (void *)target;
    return 0;
}
static HfApi api = {hook};
static const HfApi *hf = &api;
"""

MAIN = r"""
int main(int argc, char **argv) {
    assert(argc == 2);
    scenario = atoi(argv[1]);
    if (scenario == 1) api.hook = NULL;
    wire.controller.enabled = false;
    casing_align_tick();
    assert(calls == 0 && pins == 0);
    wire.controller.enabled = true;
    casing_align_tick();
    if (scenario < 5 && scenario != 0) {
        assert(calls == 0 && !casing_update_hooked && !casing_align_hooked);
    } else {
        assert(registered[0] == game_exe + 0x1875a0);
        assert(calls == (scenario == 5 ? 1u : 2u));
        assert(casing_update_hooked == (scenario != 5));
        assert(casing_align_hooked == (scenario == 0));
        if (calls == 2) assert(registered[1] == game_exe + 0x181f20);
    }
    assert(watching == (scenario == 0));
    assert(casing_align_thread == (scenario == 0 ? 17 : 0));
    unsigned prior_calls = calls;
    wire.controller.enabled = false;
    casing_align_tick();
    assert(!watching && casing_align_thread == 0);
    wire.controller.enabled = true;
    casing_align_tick();
    assert(prior_calls == calls);
    assert(armed_calls == (scenario == 0 ? 3u : 0u));
}
"""


class CasingStartupTests(unittest.TestCase):
    def test_pair_registration_and_disable(self):
        source = (ROOT / "src/mod_view.c").read_text()
        start = source.index("static bool casing_install_hooks(")
        tick = source.index("static void casing_align_tick(", start)
        stop = source.index("\n}\n", tick) + len("\n}\n")
        with tempfile.TemporaryDirectory(prefix="tfp-casing-hooks-") as temp:
            path = Path(temp)
            driver = path / "driver.c"
            program = path / "driver"
            driver.write_text(HARNESS + source[start:stop] + MAIN)
            compiler = shlex.split(os.environ.get("CC", "cc"))
            subprocess.run([*compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            str(driver), "-o", str(program)], check=True)
            for scenario in range(7):
                with self.subTest(scenario=scenario):
                    subprocess.run([str(program), str(scenario)], check=True, cwd=path)


if __name__ == "__main__":
    unittest.main()
