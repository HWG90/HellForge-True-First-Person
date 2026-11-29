/* Round 74: the code hook after the first-person rig's update (src/rig_hook.h) and the copy watch's DR7 (src/copy_watch.h).
 *
 *   rig_hook_test */
#include "rig_hook.h"
#include "copy_watch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static void bytes_of(const char *hex, uint8_t *out) {
  const unsigned n = tfp_rig_pin_bytes(hex);
  for (unsigned i = 0; i < n; i++) out[i] = (uint8_t)tfp_rig_hex_byte(hex, i);
}
static void test_pins(void) {
  static const TfpRigPin fn = TFP_RIG_HOOK_PIN, call = TFP_RIG_HOOK_CALL_PIN;
  uint8_t f[64], c[32], lf[64], lc[32];
  unsigned at, which;
  CHECK(fn.rva == TFP_RIG_HOOK_FUNCTION && call.rva == TFP_RIG_HOOK_CALL);
  CHECK(tfp_rig_pin_bytes(fn.hex) == 58 && tfp_rig_pin_bytes(call.hex) == 22);
  bytes_of(fn.hex, f), bytes_of(call.hex, c), memcpy(lf, f, sizeof lf), memcpy(lc, c, sizeof lc);
  /* the call's rel32 lands on the function: call at +0xa, 5 bytes, from TFP_RIG_HOOK_CALL */
  int32_t rel;
  memcpy(&rel, c + 11, 4);
  CHECK(c[10] == 0xe8 && TFP_RIG_HOOK_CALL + 0xa + 5 + (uint32_t)rel == TFP_RIG_HOOK_FUNCTION);
  CHECK(TFP_RIG_HOOK_CALL + 0xa + 5 == TFP_RIG_HOOK_RETURN);
  /* lea rcx,[r14+disp32]: the self pointer the call passes */
  uint32_t disp;
  memcpy(&disp, c + 3, 4);
  CHECK(c[0] == 0x49 && c[1] == 0x8d && c[2] == 0x8e && disp == TFP_RIG_HOOK_SELF);
  CHECK(tfp_rig_hook_check(f, c, lf, lc, &at, &which) == TFP_RIG_PIN_OK);
  CHECK(tfp_rig_hook_check(NULL, c, lf, lc, &at, &which) == TFP_RIG_PIN_UNREADABLE);
  CHECK(tfp_rig_hook_check(f, c, lf, NULL, &at, &which) == TFP_RIG_PIN_UNREADABLE);
  f[40] ^= 1;
  CHECK(tfp_rig_hook_check(f, c, lf, lc, &at, &which) == TFP_RIG_PIN_CHANGED && at == 40 && which == 0);
  f[40] ^= 1, c[12] ^= 1;
  CHECK(tfp_rig_hook_check(f, c, lf, lc, &at, &which) == TFP_RIG_PIN_CHANGED && at == 12 && which == 1);
  c[12] ^= 1, lc[10] = 0xe9; /* someone patched the call itself */
  CHECK(tfp_rig_hook_check(f, c, lf, lc, &at, &which) == TFP_RIG_PIN_CALL_HOOKED && at == 10 && which == 1);
  lc[10] = c[10], lf[0] = 0xff, lf[1] = 0x25; /* another hook's jump on the function */
  CHECK(tfp_rig_hook_check(f, c, lf, lc, &at, &which) == TFP_RIG_PIN_HOOKED && at == 0 && which == 0);
}
static void test_acts(void) {
  const uint64_t game = 0x180000000, state = 0x2000000;
  CHECK(tfp_rig_hook_acts(game, game + 0xab6f16, state + 0x2561c40, state, true, true));
  CHECK(!tfp_rig_hook_acts(game, game + 0xab6ed2, state + 0x2561c40, state, true, true)); /* the first call (game+0xab6ecd) */
  CHECK(!tfp_rig_hook_acts(game, game + 0x11d128e, state + 0x2561c40, state, true, true)); /* another caller */
  CHECK(!tfp_rig_hook_acts(game, game + 0xab6f16, state + 0x248b408, state, true, true)); /* another object */
  CHECK(!tfp_rig_hook_acts(game, game + 0xab6f16, state + 0x2561c40, state, false, true)); /* not the game thread */
  CHECK(!tfp_rig_hook_acts(game, game + 0xab6f16, state + 0x2561c40, state, true, false)); /* the render hook is out */
  CHECK(!tfp_rig_hook_acts(game, game + 0xab6f16, 0x2561c40, 0, true, true));
  CHECK(!tfp_rig_hook_acts(0, 0xab6f16, state + 0x2561c40, state, true, true));
}
static void test_dr7(void) {
  CHECK(tfp_copy_watch_dr7(1) == 0xB0001u);           /* L0, RW0 = 11 (read or write), LEN0 = 10 (8 bytes) */
  CHECK(tfp_copy_watch_dr7(2) == 0xBB0005u);          /* and L1, RW1/LEN1 */
  CHECK(tfp_copy_watch_dr7_mask(2) == 0xFF000Fu);
  CHECK(tfp_copy_watch_free(0x400, 2));               /* DR7's reserved bit 10 alone: free */
  CHECK(!tfp_copy_watch_free(0x2, 1));                /* G0 taken */
  CHECK(!tfp_copy_watch_free(0x4, 2) && tfp_copy_watch_free(0x4, 1)); /* L1: free for one slot only */
  CHECK(tfp_copy_watch_free(0x40 | 0xF0000000u, 2)); /* L3 and slot 3's fields: someone else's, left alone */
  CHECK(tfp_copy_watch_dr7_clear(tfp_copy_watch_dr7(2) | 0x40 | 0xF0000000u, 2) == (0x40 | 0xF0000000u));
}
int main(void) {
  test_pins();
  test_acts();
  test_dr7();
  printf("rig hook: %u checks passed\n", checks);
  return 0;
}
