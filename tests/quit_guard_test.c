/* Round 57: the quit guard's pin (src/quit_guard.h tfp_quit_guard_check). The routine of build 25480438 passes; a changed
 * body, a changed prologue, another function that starts with the same 20-byte prologue (what round 56 checked), a live
 * hook and an unreadable read are refused. With the saved game.dll image (argument 1, file offset = RVA) the routine and
 * a second function with the same prologue are taken from it; without, the pin's own bytes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "quit_guard.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("quit guard: FAILED %s (line %d)\n", #c, __LINE__); } } while (0)

int main(int argc, char **argv) {
  static const TfpQuitGuardPin pin = TFP_QUIT_GUARD_PIN;
  uint8_t routine[TFP_QUIT_GUARD_PIN_BYTES], other[TFP_QUIT_GUARD_PIN_BYTES], copy[TFP_QUIT_GUARD_PIN_BYTES];
  bool have_other = false;
  unsigned at;
  CHECK(strlen(pin.hex) == 2 * TFP_QUIT_GUARD_PIN_BYTES && pin.rva == TFP_QUIT_GUARD_RELEASE);
  for (unsigned i = 0; i < TFP_QUIT_GUARD_PIN_BYTES; i++) { unsigned b; sscanf(pin.hex + 2 * i, "%2x", &b); routine[i] = (uint8_t)b; }
  if (argc > 1) {
    FILE *f = fopen(argv[1], "rb");
    if (f) {
      static uint8_t image[0x900000];
      size_t n = fread(image, 1, sizeof image, f);
      fclose(f);
      CHECK(n > TFP_QUIT_GUARD_RELEASE + TFP_QUIT_GUARD_PIN_BYTES && !memcmp(image + TFP_QUIT_GUARD_RELEASE, routine, sizeof routine));
      /* the nearest other function that begins with the same 20 bytes */
      for (size_t i = 0x1000; i + TFP_QUIT_GUARD_PIN_BYTES < n && !have_other; i++)
        if (i != TFP_QUIT_GUARD_RELEASE && !memcmp(image + i, routine, TFP_QUIT_GUARD_LIVE)) memcpy(other, image + i, sizeof other), have_other = true;
      CHECK(have_other);
    }
  }
  CHECK(tfp_quit_guard_check(routine, routine, &at) == TFP_QUIT_PIN_OK);
  memcpy(copy, routine, sizeof copy), copy[40] ^= 0x01;
  CHECK(tfp_quit_guard_check(copy, copy, &at) == TFP_QUIT_PIN_CHANGED && at == 40);           /* the body after the prologue */
  memcpy(copy, routine, sizeof copy), copy[TFP_QUIT_GUARD_PIN_BYTES - 1] ^= 0x80;
  CHECK(tfp_quit_guard_check(copy, copy, &at) == TFP_QUIT_PIN_CHANGED && at == TFP_QUIT_GUARD_PIN_BYTES - 1);
  memcpy(copy, routine, sizeof copy), copy[3] = 0x18;
  CHECK(tfp_quit_guard_check(copy, copy, &at) == TFP_QUIT_PIN_CHANGED && at == 3);            /* the prologue */
  if (have_other) CHECK(tfp_quit_guard_check(other, other, &at) == TFP_QUIT_PIN_CHANGED && at >= TFP_QUIT_GUARD_LIVE); /* round 56 took it */
  uint8_t hooked[TFP_QUIT_GUARD_PIN_BYTES];
  memcpy(hooked, routine, sizeof hooked), hooked[0] = 0xe9;
  CHECK(tfp_quit_guard_check(routine, hooked, &at) == TFP_QUIT_PIN_HOOKED && at == 0);
  CHECK(tfp_quit_guard_check(NULL, routine, &at) == TFP_QUIT_PIN_UNREADABLE && tfp_quit_guard_check(routine, NULL, &at) == TFP_QUIT_PIN_UNREADABLE);
  if (failures) { printf("quit guard: %d of %d checks FAILED\n", failures, checks); return 1; }
  printf("quit guard: %d checks passed (the %d-byte pin; a changed body, a changed prologue, %s, a live hook and an unreadable read refused)\n", checks,
         TFP_QUIT_GUARD_PIN_BYTES, have_other ? "another function with the same 20-byte prologue from game.dll" : "no game.dll image here");
  return 0;
}
