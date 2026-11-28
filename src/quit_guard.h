/* The quit guard (docs/design/QUIT-CRASH.md). Build 25480438 releases the table at
 * [game.dll+0x3326340] + 0xF846C8 through its block allocator although the table sits alone at the start of a
 * 64 KiB-aligned mapping. Depending on the table's contents the release then writes 2 bytes below the table, into
 * unmapped memory, and the game faults while closing. The memory below the table cannot be mapped (tried in
 * feel.16: it is the unusable tail of the allocation before it), so the release itself is skipped instead. */
#ifndef TFP_QUIT_GUARD_H
#define TFP_QUIT_GUARD_H
#include <stdbool.h>
#include <stdint.h>

#define TFP_QUIT_GUARD_STATE  UINT32_C(0x3326340)   /* game.dll: the game state pointer (profile.h FP_STATE) */
#define TFP_QUIT_GUARD_TABLE  UINT32_C(0xF846C8)    /* in the state: {pointer, 32-bit count} */
#define TFP_QUIT_GUARD_RELEASE UINT32_C(0x873a70)   /* game.dll: releases a {pointer, count} pair; rcx = the pair (TFP_QUIT_GUARD_PIN) */
#define TFP_QUIT_GUARD_REGION UINT64_C(0x10000)

/* The release routine frees three {pointer, count} pairs, at +0x00, +0x10 and +0x20 of its argument. */
#define TFP_QUIT_GUARD_PAIRS 3

/* True for a pointer the block allocator can never have handed out: one exactly at a 64 KiB boundary, where the
 * allocator keeps its own span header. Releasing such a pointer through it is the fault. */
static inline bool tfp_quit_guard_faulty(uint64_t pointer) {
  return pointer && !(pointer & (TFP_QUIT_GUARD_REGION - 1));
}

/* Round 57: the pin of the release routine (docs/design/START-TRACE.md section 3). Until round 56 the hook went in after a
 * compare of the routine's first 20 bytes, a plain MSVC prologue that game.dll of build 25480438 holds 1823 times. The
 * pin is the routine's first 93 bytes: the prologue, the first release (`mov rdx,[rcx]` ... `call [rax+0x60]`, its two
 * rip-relative loads included), the second, and the third's first load. They occur once in game.dll (the saved image of
 * build 25480438 and the image as HellForge 0.5 rewrites it: tests/test_harness_round57.py; tools/verify_profile.py reads the
 * row below). Compared through HellForge's read_code (the code before any hook), refused on any difference; the live
 * first TFP_QUIT_GUARD_LIVE bytes must still equal it, else another mod (or an earlier build of this one) hooks it. */
#define TFP_QUIT_GUARD_PIN {"quit_release",UINT32_C(0x873a70),"48895c240848896c24104889742418574883ec20488b1133ed488bd94885d27417488b052029ab02488b0dd928ab02ff506048892b896b08488b53104885d27418488b050029ab02488b0db928ab02ff506048896b10896b18488b5320"}
#define TFP_QUIT_GUARD_PIN_BYTES 93
#define TFP_QUIT_GUARD_LIVE 20
typedef struct TfpQuitGuardPin { const char *name; uint32_t rva; const char *hex; } TfpQuitGuardPin;
typedef enum TfpQuitPinState {
  TFP_QUIT_PIN_OK,          /* build 25480438's routine, not hooked by anyone: the hook may go in */
  TFP_QUIT_PIN_UNREADABLE,  /* read_code or the live read failed */
  TFP_QUIT_PIN_CHANGED,     /* the code before any hook differs from the pin: not this build's routine */
  TFP_QUIT_PIN_HOOKED       /* the routine is the pinned one, but its live first bytes were changed by a hook */
} TfpQuitPinState;
/* original: TFP_QUIT_GUARD_PIN_BYTES bytes from read_code (NULL: unreadable); live: TFP_QUIT_GUARD_LIVE bytes read live
 * (NULL: unreadable). *at: the first differing byte for TFP_QUIT_PIN_CHANGED / _HOOKED. */
static inline TfpQuitPinState tfp_quit_guard_check(const uint8_t *original, const uint8_t *live, unsigned *at) {
  static const TfpQuitGuardPin pin = TFP_QUIT_GUARD_PIN;
  *at = 0;
  if (!original || !live) return TFP_QUIT_PIN_UNREADABLE;
  for (unsigned i = 0; i < TFP_QUIT_GUARD_PIN_BYTES; i++) {
    unsigned hi = (unsigned)pin.hex[i * 2], lo = (unsigned)pin.hex[i * 2 + 1];
    hi = hi <= '9' ? hi - '0' : hi - 'a' + 10, lo = lo <= '9' ? lo - '0' : lo - 'a' + 10;
    if (original[i] != (uint8_t)(hi << 4 | lo)) { *at = i; return TFP_QUIT_PIN_CHANGED; }
  }
  for (unsigned i = 0; i < TFP_QUIT_GUARD_LIVE; i++)
    if (live[i] != original[i]) { *at = i; return TFP_QUIT_PIN_HOOKED; }
  return TFP_QUIT_PIN_OK;
}
/* The detour (src/quit_guard_thunk.S): RCX, RDX, R8, R9 and XMM0-XMM3 kept around tfp_quit_release_work, then a jump to
 * the original through tfp_quit_release_original. Defined in src/mod_view.c. */
extern void *tfp_quit_release_original;
void tfp_quit_release_thunk(void);
void tfp_quit_release_work(uint64_t *pair);
#endif
