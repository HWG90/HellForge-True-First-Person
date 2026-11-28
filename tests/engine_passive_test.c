/* Round 57: lua51.dll's hooks are passive until the first tick has checked the game and lua51.dll (src/engine.c eng_arm),
 * and then act only on the game thread and only on the game's state. engine.c is compiled into this test over
 * tests/wire_engine_host/windows.h with its loader calls played here: lua51.dll is a fake module whose Lua C API
 * functions count every call. "No Lua API call" below is that count not moving.
 *
 *   G  the game's state: stingray.Unit.set_mesh_visibility is exe+0x4128e0
 *   F  a foreign state (another VM, in the same lua51.dll): no stingray
 * Threads: 100 the loader's (init), 7 the game's (the tick's), 9 any other. */
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "windows.h"
uint64_t tfp_test_ticks = 1;
static DWORD test_thread = 100;
static HMODULE test_module_now;
static HMODULE test_module(const char *name);
static FARPROC test_proc(HMODULE module, const char *name);
static DWORD test_thread_id(void) { return test_thread; }
#define GetModuleHandleA test_module
#define GetProcAddress test_proc
#define GetCurrentThreadId test_thread_id
#include "../src/engine.c"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("engine passive: FAILED %s (line %d)\n", #c, __LINE__); } } while (0)

/* ---- the fake lua51.dll ---- */
static uint8_t lua_image[0x200], other_image[0x200];
static const uintptr_t EXE = 0x140000000u;
static unsigned api_calls, pcalls, closes;
typedef struct { const void *registry; int top; int stack[16]; } FakeState; /* stack tags: 1 globals key, 2 stingray, 3 Unit, 4 the C function, 0 nil */
static FakeState game = {(const void *)0x1000, 0, {0}}, foreign = {(const void *)0x2000, 0, {0}};
#define G ((lua_State *)&game)
#define F ((lua_State *)&foreign)
static FakeState *S(lua_State *L) { return (FakeState *)L; }
static int k_checkstack(lua_State *L, int n) { (void)L; (void)n; api_calls++; return 1; }
static int k_gettop(lua_State *L) { api_calls++; return S(L)->top; }
static void k_settop(lua_State *L, int n) { api_calls++; S(L)->top = n >= 0 ? n : S(L)->top + n + 1; }
static int k_pushthread(lua_State *L) { api_calls++; S(L)->stack[S(L)->top++] = 0; return 1; }
static const char *pushed_text[16];
static void k_pushstring(lua_State *L, const char *s) { api_calls++; pushed_text[S(L)->top] = s; S(L)->stack[S(L)->top++] = 1; }
static void k_rawget(lua_State *L, int index) {
  api_calls++;
  FakeState *s = S(L);
  const char *key = pushed_text[s->top - 1];
  int table = index == LUA_GLOBALSINDEX ? 0 : s->stack[s->top + index];
  int value = 0;
  if (s == &game) {
    if (table == 0 && !strcmp(key, "stingray")) value = 2;
    else if (table == 2 && !strcmp(key, "Unit")) value = 3;
    else if (table == 3 && !strcmp(key, "set_mesh_visibility")) value = 4;
  }
  s->stack[s->top - 1] = value;
}
static int k_type(lua_State *L, int index) {
  api_calls++;
  int v = S(L)->stack[S(L)->top + index];
  return v == 2 || v == 3 ? LUA_TTABLE : v == 4 ? LUA_TFUNCTION : LUA_TNIL;
}
static lua_CFunction k_tocfunction(lua_State *L, int index) { (void)L; (void)index; api_calls++; return (lua_CFunction)(EXE + 0x4128e0); }
static const void *k_topointer(lua_State *L, int index) { (void)index; api_calls++; return S(L)->registry; }
static int k_pcall(lua_State *L, int a, int b, int c) { (void)L; (void)a; (void)b; (void)c; pcalls++; return 0; }
static void k_close(lua_State *L) { (void)L; closes++; }
static int k_other(void) { api_calls++; return 0; }
static HMODULE test_module(const char *name) { return strcmp(name, "lua51.dll") ? NULL : test_module_now; }
static FARPROC test_proc(HMODULE module, const char *name) {
  if (module != test_module_now) return NULL;
  static const struct { const char *name; FARPROC fn; } table[] = {
    {"lua_pcall", (FARPROC)k_pcall}, {"lua_close", (FARPROC)k_close}, {"lua_checkstack", (FARPROC)k_checkstack}, {"lua_gettop", (FARPROC)k_gettop},
    {"lua_settop", (FARPROC)k_settop}, {"lua_pushthread", (FARPROC)k_pushthread}, {"lua_pushstring", (FARPROC)k_pushstring},
    {"lua_rawget", (FARPROC)k_rawget}, {"lua_type", (FARPROC)k_type}, {"lua_tocfunction", (FARPROC)k_tocfunction},
    {"lua_topointer", (FARPROC)k_topointer}};
  for (size_t i = 0; i < sizeof table / sizeof *table; i++) if (!strcmp(table[i].name, name)) return table[i].fn;
  return (FARPROC)k_other; /* every other export: counted, never expected to run here */
}
/* ---- HellForge ---- */
static char log_lines[40][300];
static int log_count;
static void hf_log(HfMod *mod, const char *format, ...) {
  (void)mod;
  va_list a;
  va_start(a, format);
  if (log_count < 40) vsnprintf(log_lines[log_count++], 300, format, a);
  va_end(a);
}
static int logged_at(const char *part) {
  for (int i = 0; i < log_count; i++) if (strstr(log_lines[i], part)) return i;
  return -1;
}
static uintptr_t hf_module_base(const char *module, size_t *size) { *size = 0x39e8000; return strcmp(module, "helldivers2.exe") ? 0 : EXE; }
static int hf_hook(HfMod *mod, uintptr_t target, void *detour, void **original) { (void)mod; (void)detour; *original = (void *)target; return 0; }
static int hf_read(uintptr_t at, void *out, size_t size) {
  const uint8_t *images[2] = {lua_image, other_image};
  for (int i = 0; i < 2; i++)
    if (at >= (uintptr_t)images[i] && at + size <= (uintptr_t)images[i] + sizeof lua_image) { memcpy(out, (const void *)at, size); return 0; }
  return -1;
}
static void pe(uint8_t *image, uint32_t stamp, uint32_t size) {
  memset(image, 0, 0x200);
  image[0] = 'M', image[1] = 'Z', image[0x3c] = 0x80;
  memcpy(image + 0x80, "PE\0\0", 4);
  memcpy(image + 0x88, &stamp, 4), memcpy(image + 0xd0, &size, 4);
}
static int probes;
static void probe(void) { probes++; }

int main(void) {
  HfApi hf;
  memset(&hf, 0, sizeof hf);
  hf.log = hf_log, hf.module_base = hf_module_base, hf.hook = hf_hook, hf.read = hf_read;
  pe(lua_image, TFP_LUA51_STAMP, TFP_LUA51_SIZE);
  test_module_now = (HMODULE)lua_image;
  char why[200];

  /* 1. Init on the loader's thread: hooked, passive. Every call passes straight through without one Lua API call. */
  test_thread = 100;
  CHECK(eng_init(&hf, NULL) && s_pcallInstalled && s_closeInstalled && !s_captureEnabled);
  CHECK(logged_at("lua51.dll hooked: passive") >= 0);
  eng_set_script_probe(probe);
  api_calls = 0;
  PcallHook(G, 0, 0, 0), PcallHook(F, 0, 0, 0), CloseHook(F);
  test_thread = 7;
  PcallHook(G, 0, 0, 0), PcallHook(F, 0, 0, 0);
  CHECK(api_calls == 0 && pcalls == 4 && closes == 1 && !g_state && !probes);

  /* 2. The check refuses another lua51.dll: a different time stamp, a different size, another module by that name. */
  pe(lua_image, TFP_LUA51_STAMP + 1, TFP_LUA51_SIZE);
  CHECK(!eng_arm(7, why, sizeof why) && strstr(why, "time stamp") && !s_captureEnabled);
  pe(lua_image, TFP_LUA51_STAMP, TFP_LUA51_SIZE + 0x1000);
  CHECK(!eng_arm(7, why, sizeof why) && strstr(why, "size") && !s_captureEnabled);
  pe(lua_image, TFP_LUA51_STAMP, TFP_LUA51_SIZE);
  pe(other_image, TFP_LUA51_STAMP, TFP_LUA51_SIZE);
  test_module_now = (HMODULE)other_image;
  CHECK(!eng_arm(7, why, sizeof why) && strstr(why, "not the module") && !s_captureEnabled);
  test_module_now = (HMODULE)lua_image;
  api_calls = 0;
  PcallHook(G, 0, 0, 0);
  CHECK(api_calls == 0 && !g_state); /* still passive after a refused check */

  /* 3. Armed for the game thread 7. */
  CHECK(eng_arm(7, why, sizeof why) && s_captureEnabled && s_gameThread == 7);
  CHECK(logged_at("lua51.dll checked") > logged_at("lua51.dll hooked: passive"));
  /* foreign thread: nothing, whatever the state */
  test_thread = 9;
  api_calls = 0;
  PcallHook(G, 0, 0, 0), PcallHook(F, 0, 0, 0), CloseHook(F);
  CHECK(api_calls == 0 && !g_state && !probes);
  /* the game thread, a foreign state, before the game's is known: looked at once (stack-neutral), then never again */
  test_thread = 7;
  api_calls = 0;
  PcallHook(F, 0, 0, 0);
  CHECK(api_calls > 0 && !g_state && foreign.top == 0);
  api_calls = 0;
  for (int i = 0; i < 5; i++) PcallHook(F, 0, 0, 0);
  CHECK(api_calls == 0 && !g_state);
  /* remembered for 2 seconds, then looked at once more (the game's state met before its stingray table is not lost) */
  tfp_test_ticks += 2500;
  PcallHook(F, 0, 0, 0);
  CHECK(api_calls > 0 && !g_state && foreign.top == 0);
  api_calls = 0;
  PcallHook(F, 0, 0, 0);
  CHECK(api_calls == 0);
  /* the game's own state: caught at its next call on the game thread (the catch works when armed late) */
  PcallHook(G, 0, 0, 0);
  CHECK(g_state == G && g_stateGeneration == 1 && game.top == 0);
  CHECK(logged_at("the engine's Lua state is") > logged_at("lua51.dll checked"));
  CHECK(probes == 1); /* the catching call itself goes on to the probe */
  /* 4. Caught: a foreign state is never touched, on any thread; the game's state passes with only the probe */
  api_calls = 0, probes = 0;
  PcallHook(F, 0, 0, 0);
  test_thread = 9;
  PcallHook(F, 0, 0, 0), PcallHook(G, 0, 0, 0);
  CHECK(api_calls == 0 && probes == 0);
  test_thread = 7;
  PcallHook(G, 0, 0, 0);
  CHECK(api_calls == 0 && probes == 1);
  /* 5. Close: another VM's close on another thread touches nothing and keeps the capture; the game's state closed
   * anywhere is let go by its pointer alone */
  test_thread = 9;
  api_calls = 0;
  CloseHook(F);
  CHECK(api_calls == 0 && g_state == G);
  CloseHook(G);
  CHECK(api_calls == 0 && !g_state && g_stateGeneration == 2);
  /* a new state is caught again on the game thread */
  test_thread = 7;
  PcallHook(G, 0, 0, 0);
  CHECK(g_state == G && g_stateGeneration == 3);

  if (failures) { printf("engine passive: %d of %d checks FAILED\n", failures, checks); for (int i = 0; i < log_count; i++) printf("  log: %s\n", log_lines[i]); return 1; }
  printf("engine passive: %d checks passed (passive until lua51.dll is checked; no Lua API call from a foreign thread or on a foreign "
         "state once known; the game's state caught when armed late)\n", checks);
  return 0;
}
