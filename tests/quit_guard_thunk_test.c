/* Round 57: the quit guard's detour (src/quit_guard_thunk.S) forwards the game's call untouched. The thunk is assembled
 * for this machine and called with the Windows calling convention (ms_abi): its C work (here a stand-in that writes
 * every argument register on purpose, as tfp_win_read did) runs on the first argument, then the original gets all six
 * integer arguments, the four floating ones and the stack arguments as they were given, and its result comes back. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void *tfp_quit_release_original;
/* The thunk as an address only: called through a pointer the optimiser cannot follow, with the type of the call made. */
extern const unsigned char tfp_quit_release_thunk[];
static void *volatile thunk_address = (void *)tfp_quit_release_thunk;

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("quit guard thunk: FAILED %s (line %d)\n", #c, __LINE__); } } while (0)

static volatile int work_calls; /* volatile: written behind the assembly thunk, which the optimiser cannot see through */
static volatile uint64_t work_pair;
__attribute__((ms_abi, noinline)) void tfp_quit_release_work(uint64_t *pair) {
  work_calls++, work_pair = (uint64_t)(uintptr_t)pair;
  /* what a C body may do with the volatile argument registers: everything */
  __asm__ volatile("movq $0x1111, %%rcx\n\tmovq $0x2222, %%rdx\n\tmovq $0x3333, %%r8\n\tmovq $0x4444, %%r9\n\t"
                   "pxor %%xmm0, %%xmm0\n\tpxor %%xmm1, %%xmm1\n\tpxor %%xmm2, %%xmm2\n\tpxor %%xmm3, %%xmm3"
                   ::: "rcx", "rdx", "r8", "r9", "xmm0", "xmm1", "xmm2", "xmm3", "memory");
}

static volatile uint64_t got[6];
static volatile double got_f[4];
static volatile int original_calls;
__attribute__((ms_abi, noinline)) static uint64_t original_ints(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
  original_calls++;
  got[0] = a, got[1] = b, got[2] = c, got[3] = d, got[4] = e, got[5] = f;
  return 0x5eed0000u + (uint64_t)original_calls;
}
__attribute__((ms_abi, noinline)) static double original_floats(double a, double b, double c, double d, uint64_t e) {
  original_calls++;
  got_f[0] = a, got_f[1] = b, got_f[2] = c, got_f[3] = d, got[4] = e;
  return a + b + c + d;
}
typedef uint64_t (__attribute__((ms_abi)) *IntsFn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef double (__attribute__((ms_abi)) *FloatsFn)(double, double, double, double, uint64_t);

int main(void) {
  uint64_t pair[6] = {0};
  /* the release routine's one argument, and five more a different routine at that address might take */
  tfp_quit_release_original = (void *)original_ints;
  IntsFn ints = (IntsFn)thunk_address;
  for (int round = 0; round < 3; round++) {
    const uint64_t a = (uint64_t)(uintptr_t)pair, b = 0xb0b0b0b0b0b0b0b0u + (uint64_t)round, c = 0xc0c0c0c0c0c0c0c0u, d = 0xd0d0d0d0d0d0d0d0u;
    const uint64_t e = 0xe0e0e0e0e0e0e0e0u, f = 0xf0f0f0f0f0f0f0f0u;
    const uint64_t r = ints(a, b, c, d, e, f);
    CHECK(work_calls == round + 1 && work_pair == a);
    CHECK(got[0] == a && got[1] == b && got[2] == c && got[3] == d);  /* RCX, RDX, R8, R9 */
    CHECK(got[4] == e && got[5] == f);                               /* the stack arguments, past the shadow space */
    CHECK(r == 0x5eed0000u + (uint64_t)original_calls);              /* the original's result, through the jump */
  }
  tfp_quit_release_original = (void *)original_floats;
  FloatsFn floats = (FloatsFn)thunk_address;
  const double r = floats(1.25, -2.5, 3.75, 1e9, 0x77u);
  CHECK(got_f[0] == 1.25 && got_f[1] == -2.5 && got_f[2] == 3.75 && got_f[3] == 1e9 && got[4] == 0x77u); /* XMM0-XMM3 */
  CHECK(r == 1.25 - 2.5 + 3.75 + 1e9);
  if (failures) { printf("quit guard thunk: %d of %d checks FAILED\n", failures, checks); return 1; }
  printf("quit guard thunk: %d checks passed (RCX, RDX, R8, R9, XMM0-XMM3 and two stack arguments reach the original; the work ran on the pair)\n", checks);
  return 0;
}
