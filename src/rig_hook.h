/* Round 74: the code hook after the first-person rig's update (docs/design/specs/2026-11-29-foregrip-direct.md, "Round 74").
 * Pure; the engine half is src/render_slot.c.
 *
 * The game's main update (game.dll 0xab5000) calls the first-person rig's update 0x127a420 last at game+0xab6f11, with
 * RCX = the game state + 0x2561c40 and XMM1 = dt, and goes on at game+0xab6f16. It is a direct call, not an engine table
 * slot, so the only way to act right after it is a hook of the function itself (HellForge's hook: one chain per function;
 * hf->unhook takes it out). The detour forwards every call unchanged and acts only on the return to game+0xab6f16, on the game
 * thread, while the render hook is in (the same rule as the table slots' thunks). 0x127a420 has five other call sites
 * (game+0xab6ecd, 0x11d1289, 0x1280702, 0x13f8af5, 0x13f8b39): only forwarded.
 *
 * The pins, compared through HellForge's read_code (the code before any hook) before the hook goes in, refused on any
 * difference, and the function's live first bytes must still equal them (no other hook on it):
 *   - rig_update: the function's first 58 bytes (its prologue, the stack cookie's load and the game state's load, both
 *     rip-relative), once in game.dll (the saved images of build 25480438 and the live image HellForge 0.5 rewrote:
 *     tests/test_harness_round74.py);
 *   - rig_update_call: the call site, `lea rcx,[r14+0x2561c40]; movaps xmm1,xmm7; call 0x127a420; mov edx,[r14+0x2a87768]`
 *     from game+0xab6f07, once in game.dll. */
#ifndef TFP_RIG_HOOK_H
#define TFP_RIG_HOOK_H
#include <stdbool.h>
#include <stdint.h>

#define TFP_RIG_HOOK_FUNCTION UINT32_C(0x127a420)
#define TFP_RIG_HOOK_CALL     UINT32_C(0xab6f07)  /* the call site's pinned bytes start here (the call itself at +0xa) */
#define TFP_RIG_HOOK_RETURN   UINT32_C(0xab6f16)  /* where the call returns: the only return the detour acts on */
#define TFP_RIG_HOOK_SELF     UINT32_C(0x2561c40) /* RCX of that call: the game state (*(game+0x3326340)) + this */
#define TFP_RIG_HOOK_STATE    UINT32_C(0x3326340)
#define TFP_RIG_HOOK_WORLD    UINT32_C(0x10e8)    /* the main world in the game state (the world the render hook writes for) */
#define TFP_RIG_HOOK_PIN {"rig_update",UINT32_C(0x127a420),"40554156488dac24f8feffff4881ec080200000f29b424d0010000488b05ce1b3c014833c448894530488b81800100004c8bf1488b0de6be0a02"}
#define TFP_RIG_HOOK_CALL_PIN {"rig_update_call",UINT32_C(0xab6f07),"498d8e401c56020f28cfe80a357c00418b966877a802"}
#define TFP_RIG_HOOK_LIVE 16 /* the function's live first bytes compared with the pin: HellForge's hook writes a 14-byte jump */

typedef enum TfpRigPinState {
  TFP_RIG_PIN_OK,          /* build 25480438's function and call, not hooked by anyone: the hook may go in */
  TFP_RIG_PIN_UNREADABLE,  /* read_code or the live read failed */
  TFP_RIG_PIN_CHANGED,     /* the code before any hook differs from a pin */
  TFP_RIG_PIN_CALL_HOOKED, /* the call site's live bytes differ from its code before any hook */
  TFP_RIG_PIN_HOOKED       /* the function's live first bytes differ from its code before any hook: another hook is on it */
} TfpRigPinState;

static inline unsigned tfp_rig_hex_byte(const char *hex, unsigned i) {
  unsigned hi = (unsigned)hex[i * 2], lo = (unsigned)hex[i * 2 + 1];
  hi = hi <= '9' ? hi - '0' : hi - 'a' + 10, lo = lo <= '9' ? lo - '0' : lo - 'a' + 10;
  return hi << 4 | lo;
}
static inline unsigned tfp_rig_pin_bytes(const char *hex) {
  unsigned n = 0;
  while (hex[n * 2] && hex[n * 2 + 1]) n++;
  return n;
}
typedef struct TfpRigPin { const char *name; uint32_t rva; const char *hex; } TfpRigPin;
/* function / call: the pins' lengths from read_code; live_function: TFP_RIG_HOOK_LIVE bytes read live; live_call: the call
 * site's length read live (NULL: unreadable). *at: the first differing byte; *which: 0 the function, 1 the call. */
static inline TfpRigPinState tfp_rig_hook_check(const uint8_t *function, const uint8_t *call, const uint8_t *live_function, const uint8_t *live_call,
                                                unsigned *at, unsigned *which) {
  static const TfpRigPin pins[2] = {TFP_RIG_HOOK_PIN, TFP_RIG_HOOK_CALL_PIN};
  const uint8_t *code[2] = {function, call};
  *at = 0, *which = 0;
  if (!function || !call || !live_function || !live_call) return TFP_RIG_PIN_UNREADABLE;
  for (unsigned p = 0; p < 2; p++) {
    const unsigned n = tfp_rig_pin_bytes(pins[p].hex);
    for (unsigned i = 0; i < n; i++)
      if (code[p][i] != (uint8_t)tfp_rig_hex_byte(pins[p].hex, i)) { *at = i, *which = p; return TFP_RIG_PIN_CHANGED; }
  }
  const unsigned call_n = tfp_rig_pin_bytes(pins[1].hex);
  for (unsigned i = 0; i < call_n; i++)
    if (live_call[i] != call[i]) { *at = i, *which = 1; return TFP_RIG_PIN_CALL_HOOKED; }
  for (unsigned i = 0; i < TFP_RIG_HOOK_LIVE; i++)
    if (live_function[i] != function[i]) { *at = i, *which = 0; return TFP_RIG_PIN_HOOKED; }
  return TFP_RIG_PIN_OK;
}
/* The detour acts only on this: its own call site's return, the self pointer that call passes, the game thread, the hook armed.
 * Anything else is only forwarded. */
static inline bool tfp_rig_hook_acts(uint64_t game, uint64_t from, uint64_t self, uint64_t state, bool game_thread, bool armed) {
  return game && from == game + TFP_RIG_HOOK_RETURN && state && self == state + TFP_RIG_HOOK_SELF && game_thread && armed;
}
#endif
