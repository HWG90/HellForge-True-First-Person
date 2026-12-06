/* Playback of an overlay host that accepts or refuses a placement window. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "windows.h"
#include "mod_editor.h"
#include "goose_overlay.h"

struct OvPanel { bool open; };
static OvPanel panel;
static bool drawing;

static OvPanel *register_panel(const OvPanelDef *def) {
  assert(def->kind == OV_PANEL_WINDOW && def->draw);
  return &panel;
}
static void set_open(OvPanel *handle, int open) {
  if (open && !drawing) return;
  handle->open = open != 0;
}
static int is_open(OvPanel *handle) { return drawing && handle->open; }
static uint32_t theme(int token) { (void)token; return 0; }
static int mouse_down(int button) { (void)button; return 0; }
static void draw_layer(int layer) { (void)layer; }
static float mouse_wheel(void) { return 0; }
static const OvApi api = {
  .version = OV_API_VERSION, .size = sizeof(OvApi),
  .register_panel = register_panel, .set_open = set_open, .is_open = is_open,
  .theme = theme, .mouse_down = mouse_down, .draw_layer = draw_layer, .mouse_wheel = mouse_wheel,
};
static const OvApi *get_api(uint32_t version) { return version <= api.version ? &api : NULL; }
HMODULE GetModuleHandleA(const char *name) { return strcmp(name, OV_HOST_DLL) ? NULL : &panel; }
FARPROC GetProcAddress(HMODULE module, const char *name) {
  return module == &panel && !strcmp(name, "ov_api") ? (FARPROC)get_api : NULL;
}
HWND GetForegroundWindow(void) { return NULL; }
int GetClientRect(HWND hwnd, RECT *rectangle) { (void)hwnd; (void)rectangle; return 0; }
ULONGLONG GetTickCount64(void) { return 1000; }
unsigned long GetCurrentProcessId(void) { return 1; }
bool tfp_mod_menu_close(void) { return true; }
bool tfp_mod_menu_is_open(void) { return false; }
static void hf_log(HfMod *mod, const char *format, ...) { (void)mod; (void)format; }

int main(void) {
  const HfApi hf = {.log = hf_log};
  const TfpEditorPlatform *platform = tfp_mod_editor_platform(NULL);
  TfpEditorSample sample;
  tfp_mod_editor_tick(&hf, NULL, 33);
  assert(platform->available(platform->user));

  assert(!platform->acquire(platform->user));
  assert(!platform->sample(platform->user, &sample));
  assert(!panel.open);

  drawing = true;
  assert(platform->acquire(platform->user));
  assert(platform->sample(platform->user, &sample));
  set_open(&panel, 0);
  assert(!platform->sample(platform->user, &sample));
  assert(platform->release(platform->user));
  assert(platform->acquire(platform->user));

  drawing = false;
  assert(!platform->sample(platform->user, &sample));
  assert(platform->release(platform->user));
  assert(!panel.open);
  puts("mod editor: host panel refusal, host close and input recovery passed");
  return 0;
}
