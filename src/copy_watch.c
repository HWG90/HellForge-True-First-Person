/* See copy_watch.h. Round 74, feel build, a test file only. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>
#include "copy_watch.h"
#include "wire_win.h"

enum { CW_HITS = 16384, CW_POINTS = 8192, GRACE_MS = 5000 };
typedef struct Hit { LONG64 qpc; uint64_t rip; uint32_t tid, dr6; uint64_t stack[3]; } Hit;
static uint64_t copy_rip; /* exe+0x4f2125: inside the skin matrix copy (exe+0x4f20b0) the stack holds its caller and the message queue */
typedef struct Point { LONG64 qpc; int code; } Point;
static Hit hits[CW_HITS];
static Point points[CW_POINTS];
static volatile LONG hit_count, point_count, swallowed;
static volatile LONG watching;        /* the registers are (being) set */
static volatile LONG64 grace_until;   /* GetTickCount64 until which a single step is still this watch's */
static volatile LONG owner_thread;    /* the thread that armed (the game thread): only its points are recorded */
static PVOID handler;
static uint64_t watched[2];
static unsigned watched_n;
static ULONGLONG until_ms;
static unsigned set_threads, skipped_threads, failed_threads, verified_threads;
static char summary[700];

static LONG CALLBACK on_exception(EXCEPTION_POINTERS *e) {
  if (!e || !e->ExceptionRecord || e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
  const bool ours_now = InterlockedCompareExchange(&watching, 0, 0) != 0;
  if (!ours_now && (LONG64)GetTickCount64() > InterlockedCompareExchange64(&grace_until, 0, 0)) return EXCEPTION_CONTINUE_SEARCH;
  CONTEXT *c = e->ContextRecord;
  if (c && !(c->Dr6 & 0xF) && (c->EFlags & 0x100)) return EXCEPTION_CONTINUE_SEARCH; /* a real single step (trap flag), not a register's */
  if (ours_now && c) {
    const LONG i = InterlockedIncrement(&hit_count) - 1;
    if (i < CW_HITS) {
      LARGE_INTEGER t;
      QueryPerformanceCounter(&t);
      hits[i] = (Hit){t.QuadPart, (uint64_t)c->Rip, GetCurrentThreadId(), (uint32_t)c->Dr6, {0, 0, 0}};
      if (copy_rip && (uint64_t)c->Rip == copy_rip) { /* its return address, the caller's rbx (saved by it) and the caller's [rsp+0x58] */
        const uint64_t *sp = (const uint64_t *)(uintptr_t)c->Rsp;
        hits[i].stack[0] = sp[5], hits[i].stack[1] = sp[6], hits[i].stack[2] = sp[0x11];
      }
    }
  }
  InterlockedIncrement(&swallowed);
  if (c) c->Dr6 = 0;
  return EXCEPTION_CONTINUE_EXECUTION;
}

void tfp_copy_watch_point(int code) {
  if (!InterlockedCompareExchange(&watching, 0, 0) || (LONG)GetCurrentThreadId() != InterlockedCompareExchange(&owner_thread, 0, 0)) return;
  const LONG i = InterlockedIncrement(&point_count) - 1;
  if (i >= CW_POINTS) return;
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  points[i] = (Point){t.QuadPart, code};
}

/* Sets (set true) or clears this watch's slots on one thread. 1 done, 0 left alone (slots taken by someone else / not ours), -1 failed. */
static int one_thread(DWORD tid, bool set) {
  const bool self = tid == GetCurrentThreadId();
  HANDLE h = self ? GetCurrentThread() : OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
  if (!h) return -1;
  int result = -1;
  if (!self && SuspendThread(h) == (DWORD)-1) { CloseHandle(h); return -1; }
  CONTEXT c;
  memset(&c, 0, sizeof c);
  c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
  if (GetThreadContext(h, &c)) {
    if (set) {
      if (!tfp_copy_watch_free(c.Dr7, watched_n)) result = 0;
      else {
        c.Dr0 = watched[0];
        if (watched_n > 1) c.Dr1 = watched[1];
        c.Dr6 = 0;
        c.Dr7 = (c.Dr7 & ~tfp_copy_watch_dr7_mask(watched_n)) | tfp_copy_watch_dr7(watched_n);
        c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        result = SetThreadContext(h, &c) ? 1 : -1;
        if (result == 1) {
          CONTEXT back;
          memset(&back, 0, sizeof back);
          back.ContextFlags = CONTEXT_DEBUG_REGISTERS;
          if (GetThreadContext(h, &back) && back.Dr0 == watched[0] && (back.Dr7 & tfp_copy_watch_dr7(watched_n)) == tfp_copy_watch_dr7(watched_n))
            verified_threads++;
        }
      }
    } else if (c.Dr0 == watched[0] && (watched_n < 2 || c.Dr1 == watched[1]) &&
               (c.Dr7 & tfp_copy_watch_dr7(watched_n)) == tfp_copy_watch_dr7(watched_n)) {
      c.Dr0 = 0;
      if (watched_n > 1) c.Dr1 = 0;
      c.Dr6 = 0;
      c.Dr7 = tfp_copy_watch_dr7_clear(c.Dr7, watched_n);
      c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
      result = SetThreadContext(h, &c) ? 1 : -1;
    } else result = 0;
  }
  if (!self) ResumeThread(h), CloseHandle(h);
  return result;
}
/* Every thread of this process. */
static void all_threads(bool set) {
  const DWORD pid = GetCurrentProcessId();
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return;
  THREADENTRY32 t;
  t.dwSize = sizeof t;
  for (BOOL more = Thread32First(snap, &t); more; t.dwSize = sizeof t, more = Thread32Next(snap, &t)) {
    if (t.th32OwnerProcessID != pid) continue;
    const int r = one_thread(t.th32ThreadID, set);
    if (set) r > 0 ? set_threads++ : r == 0 ? skipped_threads++ : failed_threads++;
  }
  CloseHandle(snap);
}

bool tfp_copy_watch_active(void) { return InterlockedCompareExchange(&watching, 0, 0) != 0; }
const char *tfp_copy_watch_arm(const uint64_t *addresses, unsigned n, unsigned ms) {
  if (tfp_copy_watch_active()) return "already watching";
  if (!addresses || n < 1 || n > 2) return "no address";
  for (unsigned i = 0; i < n; i++)
    if (!addresses[i] || (addresses[i] & 7)) return "an address is not 8-aligned";
  if (!handler) handler = AddVectoredExceptionHandler(1, on_exception);
  if (!handler) return "the exception handler could not be added";
  copy_rip = tfp_win_exe() ? tfp_win_exe() + 0x4f2125 : 0;
  watched[0] = addresses[0], watched[1] = n > 1 ? addresses[1] : 0, watched_n = n;
  InterlockedExchange(&hit_count, 0), InterlockedExchange(&point_count, 0), InterlockedExchange(&swallowed, 0);
  set_threads = skipped_threads = failed_threads = verified_threads = 0;
  InterlockedExchange(&owner_thread, (LONG)GetCurrentThreadId());
  InterlockedExchange64(&grace_until, (LONG64)GetTickCount64() + GRACE_MS);
  InterlockedExchange(&watching, 1); /* before any register is set: the handler must own every hit */
  all_threads(true);
  until_ms = GetTickCount64() + ms;
  return NULL;
}
static void disarm(void) {
  if (!tfp_copy_watch_active()) return;
  all_threads(false);
  InterlockedExchange64(&grace_until, (LONG64)GetTickCount64() + GRACE_MS);
  InterlockedExchange(&watching, 0);
}

/* the module and offset of an address, for the summary */
static void where(uint64_t rip, char *out, size_t size) {
  HMODULE m = NULL;
  char name[MAX_PATH] = "?";
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(uintptr_t)rip, &m) && m) {
    GetModuleFileNameA(m, name, sizeof name);
    const char *base = strrchr(name, '\\');
    snprintf(out, size, "%s+%#llx", base ? base + 1 : name, (unsigned long long)(rip - (uint64_t)(uintptr_t)m));
  } else snprintf(out, size, "%#llx", (unsigned long long)rip);
}

const char *tfp_copy_watch_tick(const char *path) {
  if (!tfp_copy_watch_active() || GetTickCount64() < until_ms) return NULL;
  disarm();
  const LONG nh = hit_count < CW_HITS ? hit_count : CW_HITS, np = point_count < CW_POINTS ? point_count : CW_POINTS;
  LARGE_INTEGER rate;
  QueryPerformanceFrequency(&rate);
  FILE *f = path ? fopen(path, "w") : NULL;
  if (f) {
    fprintf(f, "# round 74 copy watch\nfreq\t%lld\ngame\t%#llx\nexe\t%#llx\nself\t%#llx\nowner\t%ld\nwatch\t%#llx\t%#llx\n", (long long)rate.QuadPart,
            (unsigned long long)tfp_win_game(), (unsigned long long)tfp_win_exe(), (unsigned long long)(uintptr_t)GetModuleHandleA("goose_true_first_person.dll"),
            (long)owner_thread, (unsigned long long)watched[0], (unsigned long long)watched[1]);
    for (LONG i = 0; i < np; i++) fprintf(f, "P\t%lld\t%d\n", (long long)points[i].qpc, points[i].code);
    for (LONG i = 0; i < nh; i++)
      fprintf(f, "H\t%lld\t%u\t%#llx\t%#x\t%#llx\t%#llx\t%#llx\n", (long long)hits[i].qpc, hits[i].tid, (unsigned long long)hits[i].rip, hits[i].dr6,
              (unsigned long long)hits[i].stack[0], (unsigned long long)hits[i].stack[1], (unsigned long long)hits[i].stack[2]);
    fclose(f);
  }
  /* the summary: the most frequent instructions (up to six), with how many hits came from other threads than the game's */
  uint64_t rips[64];
  unsigned counts[64], others[64], distinct = 0;
  for (LONG i = 0; i < nh; i++) {
    unsigned k = 0;
    while (k < distinct && rips[k] != hits[i].rip) k++;
    if (k == distinct) {
      if (distinct == 64) continue;
      rips[distinct] = hits[i].rip, counts[distinct] = others[distinct] = 0, distinct++;
    }
    counts[k]++, others[k] += hits[i].tid != (uint32_t)owner_thread;
  }
  int at = snprintf(summary, sizeof summary, "%ld hits (%ld swallowed), %ld frame points; threads set %u (read back %u), left alone %u, failed %u; %u places:",
                    (long)hit_count, (long)swallowed, (long)point_count, set_threads, verified_threads, skipped_threads, failed_threads, distinct);
  for (unsigned shown = 0; shown < 6 && shown < distinct && at > 0 && (size_t)at < sizeof summary; shown++) {
    unsigned best = 0;
    for (unsigned k = 1; k < distinct; k++)
      if (counts[k] > counts[best]) best = k;
    char w[96];
    where(rips[best], w, sizeof w);
    at += snprintf(summary + at, sizeof summary - (size_t)at, " %s x%u (%u off the game thread);", w, counts[best], others[best]);
    counts[best] = 0;
  }
  return summary;
}
void tfp_copy_watch_end(void) {
  disarm();
  if (handler) RemoveVectoredExceptionHandler(handler), handler = NULL;
}
