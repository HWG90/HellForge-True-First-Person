/* Round 57: the quit guard's detour on game.dll+0x873a70 (src/quit_guard.h, docs/design/QUIT-CRASH.md), in assembly
   so that the game's call reaches the original exactly as it was made.

   Until round 56 the detour was a C function of one argument that called the original with only RCX: the C code
   before that call (tfp_win_read) used RDX, R8 and R9, so a release routine of more arguments, at that address in
   another game or HellForge release, would have been given garbage. Here every argument register is kept:

     entry       RCX, RDX, R8, R9 (the integer and pointer arguments) pushed; XMM0-XMM3 (the floating ones) stored;
                 32 bytes of shadow space and the stack aligned to 16 for the call
     work        tfp_quit_release_work(pair = RCX): the guard's own reads and its emptying of the faulty pairs (C)
     exit        XMM0-XMM3 and R9, R8, RDX, RCX restored, the frame gone, then a jump (not a call) to the original
                 through tfp_quit_release_original: the original sees the caller's own return address, its shadow space
                 and every stack argument where the caller put them, and returns to the caller itself.

   tests/run-quit-guard.sh runs this file (assembled for the host, the C work with the Windows calling convention) with
   six arguments and four floating ones, and tools/check_quit_thunk.py checks the assembled code at build time
   (build.sh): no write to RCX, RDX, R8, R9 or XMM0-XMM3 between their restore and the jump. */
#if defined(__ELF__)
#define FUNC(name) .globl name; .type name,@function; name:
#define SEH_PROC(name)
#define SEH(...)
#define SEH_END
#define ORIGINAL tfp_quit_release_original(%rip)
#else
#define FUNC(name) .globl name; .def name; .scl 2; .type 32; .endef; name:
#define SEH_PROC(name) .seh_proc name
#define SEH(...) __VA_ARGS__
#define SEH_END .seh_endproc
#define ORIGINAL tfp_quit_release_original(%rip)
#endif
.text
.p2align 4
SEH_PROC(tfp_quit_release_thunk)
FUNC(tfp_quit_release_thunk)
 pushq %rcx
 SEH(.seh_pushreg %rcx)
 pushq %rdx
 SEH(.seh_pushreg %rdx)
 pushq %r8
 SEH(.seh_pushreg %r8)
 pushq %r9
 SEH(.seh_pushreg %r9)
 subq $0x68,%rsp
 SEH(.seh_stackalloc 0x68)
 SEH(.seh_endprologue)
 movdqu %xmm0,0x20(%rsp)
 movdqu %xmm1,0x30(%rsp)
 movdqu %xmm2,0x40(%rsp)
 movdqu %xmm3,0x50(%rsp)
 call tfp_quit_release_work
 movdqu 0x20(%rsp),%xmm0
 movdqu 0x30(%rsp),%xmm1
 movdqu 0x40(%rsp),%xmm2
 movdqu 0x50(%rsp),%xmm3
 addq $0x68,%rsp
 popq %r9
 popq %r8
 popq %rdx
 popq %rcx
 jmpq *ORIGINAL
SEH_END
