/* Windows shims for the single-threaded menu and placement adapter tests on Linux. */
#ifndef TFP_FAKE_WINDOWS_H
#define TFP_FAKE_WINDOWS_H
#include <stdint.h>
typedef void *HMODULE;
typedef void (*FARPROC)(void);
typedef void *HWND;
typedef int32_t LONG;
typedef unsigned long long ULONGLONG;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef int SRWLOCK;
#define SRWLOCK_INIT 0
static inline void AcquireSRWLockExclusive(SRWLOCK *lock) { (void)lock; }
static inline void ReleaseSRWLockExclusive(SRWLOCK *lock) { (void)lock; }
static inline LONG InterlockedExchange(volatile LONG *value, LONG next) { LONG previous = *value; *value = next; return previous; }
static inline LONG InterlockedCompareExchange(volatile LONG *value, LONG next, LONG expected) {
  return *value == expected ? InterlockedExchange(value, next) : *value;
}
HMODULE GetModuleHandleA(const char *name);
FARPROC GetProcAddress(HMODULE module, const char *name);
HWND GetForegroundWindow(void);
int GetClientRect(HWND hwnd, RECT *rectangle);
ULONGLONG GetTickCount64(void);
unsigned long GetCurrentProcessId(void);
#endif
