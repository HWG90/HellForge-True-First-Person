/* Playback of an overlay host that accepts or refuses a placement window.
 *
 * editor-polish (0.7.3.1 candidate check, editor-panels-sheet.png): a small rounded-square outline drew right of the
 * editor's panel in every shot. It was the host's own window for the panel: empty, auto-sized to its padding, its
 * background at alpha 0 but its 1 px border drawn, at the host's first-use place (480, 80 at 1080, a 32 px cascade step
 * per window). With a host that places windows (set_panel_rect, API 9) the window is no longer auto-sized and lies
 * exactly on the editor's panel, its border under the panel's own; it is placed before it opens and again only when the
 * panel moves (an event, not a write per frame). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "windows.h"
#include "mod_editor.h"
#include "goose_overlay.h"

struct OvPanel { bool open; };
static OvPanel panel;
static bool drawing;

static OvPanelDef registered;
static OvPanel *register_panel(const OvPanelDef *def) {
  assert(def->kind == OV_PANEL_WINDOW && def->draw);
  registered = *def;
  return &panel;
}
static int rect_calls;
static float rect[4];
static int set_panel_rect(OvPanel *handle, float x, float y, float width, float height) {
  assert(handle == &panel);
  rect_calls++; rect[0] = x; rect[1] = y; rect[2] = width; rect[3] = height;
  return 1;
}
static bool near(float a, float b) { return fabsf(a - b) < .01f; }
static void mouse_pos(float *x, float *y) { *x = 640; *y = 360; }
static int key_down(int vk) { (void)vk; return 0; }
static void draw_rect(float x0, float y0, float x1, float y1, uint32_t c, float r, float t) { (void)x0; (void)y0; (void)x1; (void)y1; (void)c; (void)r; (void)t; }
static void draw_rect_filled(float x0, float y0, float x1, float y1, uint32_t c, float r) { (void)x0; (void)y0; (void)x1; (void)y1; (void)c; (void)r; }
/* editor-weapon-delete: the colour each text was drawn in (theme() answers 0x1000 + the token), to check the roles' tokens */
static struct { char text[64]; uint32_t colour; } texts[16];
static int ntexts;
static void draw_text(float x, float y, uint32_t c, int f, float s, const char *t) {
  (void)x; (void)y; (void)f; (void)s;
  if (ntexts < 16) snprintf(texts[ntexts].text, sizeof texts[ntexts].text, "%s", t), texts[ntexts++].colour = c;
}
static uint32_t drawn_colour(const char *t) {
  for (int i = 0; i < ntexts; i++) if (!strcmp(texts[i].text, t)) return texts[i].colour;
  return 0;
}
static void set_open(OvPanel *handle, int open) {
  if (open && !drawing) return;
  handle->open = open != 0;
}
static int is_open(OvPanel *handle) { return drawing && handle->open; }
static uint32_t theme(int token) { return 0x1000u + (uint32_t)token; }
static int mouse_down(int button) { (void)button; return 0; }
static void draw_layer(int layer) { (void)layer; }
static float mouse_wheel(void) { return 0; }
static const OvApi api = {
  .version = 9, .size = sizeof(OvApi),   /* NEST 0.8.3 is API 11: set_panel_rect (9) is there */
  .register_panel = register_panel, .set_open = set_open, .is_open = is_open,
  .theme = theme, .mouse_down = mouse_down, .draw_layer = draw_layer, .mouse_wheel = mouse_wheel,
  .mouse_pos = mouse_pos, .key_down = key_down, .draw_rect = draw_rect, .draw_rect_filled = draw_rect_filled, .draw_text = draw_text,
  .set_panel_rect = set_panel_rect,
};
static const OvApi *get_api(uint32_t version) { return version <= api.version ? &api : NULL; }
HMODULE GetModuleHandleA(const char *name) { return strcmp(name, OV_HOST_DLL) ? NULL : &panel; }
FARPROC GetProcAddress(HMODULE module, const char *name) {
  return module == &panel && !strcmp(name, "ov_api") ? (FARPROC)get_api : NULL;
}
static int game_window;
HWND GetForegroundWindow(void) { return &game_window; }
int GetClientRect(HWND hwnd, RECT *rectangle) {   /* the game at 1280 x 720 */
  if (hwnd != &game_window) return 0;
  rectangle->left = rectangle->top = 0; rectangle->right = 1280; rectangle->bottom = 720;
  return 1;
}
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
  /* editor-polish: no auto-sized window; placed on the editor's panel before it opens (24, 24, 530 x 314 at 1080: the
   * hardened panel, src/placement_editor.h tfp_editor_panel_rect, in the host's logical pixels), once: the host keeps
   * the place for later openings */
  assert(!(registered.window_flags & OV_WINDOW_AUTO_SIZE) && (registered.window_flags & OV_WINDOW_NO_MOVE));
  rect_calls = 0;

  assert(!platform->acquire(platform->user));
  assert(!platform->sample(platform->user, &sample));
  assert(!panel.open);

  drawing = true;
  assert(platform->acquire(platform->user));
  assert(rect_calls == 1 && near(rect[0], 24) && near(rect[1], 24) && near(rect[2], 530) && near(rect[3], 314));
  /* the editor draws its panel elsewhere (retail's: 24, h - 280, 530 x 256 at 1080): the window follows, once */
  {
    TfpEdCommand items[2];
    memset(items, 0, sizeof items);
    items[0] = (TfpEdCommand){false, true, 16, 720 - 280 * 720.0 / 1080, 530 * 720.0 / 1080, 256 * 720.0 / 1080, 0, TFP_ED_COLOR_PANEL, 300, ""};
    items[1] = (TfpEdCommand){true, false, 30, 600, 0, 0, 12, TFP_ED_COLOR_ACCENT, 301, "WEAPON PLACEMENT"};
    platform->draw(platform->user, items, 2);
    const OvFrame frame = {1280, 720, 1.0f / 60, 1, 720.0f / 1080, 1};
    for (int i = 0; i < 5; i++) registered.draw(&frame, registered.user);
    assert(rect_calls == 2 && near(rect[0], 24) && near(rect[1], 24) && near(rect[2], 530) && near(rect[3], 256));
    /* the host's interface scale (its scale setting) is what its logical pixels are measured in */
    const OvFrame bigger = {1280, 720, 1.0f / 60, 2, 720.0f / 1080 * 1.25f, 1};
    registered.draw(&bigger, registered.user);
    assert(rect_calls == 3 && near(rect[0], 24 / 1.25f) && near(rect[3], 256 / 1.25f));
    registered.draw(&bigger, registered.user);
    assert(rect_calls == 3);
  }
  /* editor-weapon-delete: every role is a theme token; a disabled control's label is `text_off` (HD2-UI-Style "Disabled") */
  {
    TfpEdCommand items[4];
    memset(items, 0, sizeof items);
    items[0] = (TfpEdCommand){false, true, 16, 400, 530, 314, 0, TFP_ED_COLOR_PANEL, 300, ""};
    items[1] = (TfpEdCommand){true, false, 30, 420, 0, 0, 12, TFP_ED_COLOR_TEXT_OFF, 301, "Delete"};
    items[2] = (TfpEdCommand){true, false, 30, 440, 0, 0, 12, TFP_ED_COLOR_DANGER, 301, "Confirm?"};
    items[3] = (TfpEdCommand){true, false, 30, 460, 0, 0, 12, TFP_ED_COLOR_TEXT_DIM, 301, "Undo (0)"};
    platform->draw(platform->user, items, 4);
    const OvFrame frame = {1280, 720, 1.0f / 60, 3, 720.0f / 1080 * 1.25f, 1};
    ntexts = 0;
    registered.draw(&frame, registered.user);
    assert(drawn_colour("Delete") == 0x1000u + OV_THEME_TEXT_OFF);
    assert(drawn_colour("Confirm?") == 0x1000u + OV_THEME_DANGER);
    assert(drawn_colour("Undo (0)") == 0x1000u + OV_THEME_TEXT_DIM);
  }
  assert(platform->sample(platform->user, &sample));
  set_open(&panel, 0);
  assert(!platform->sample(platform->user, &sample));
  assert(platform->release(platform->user));
  assert(platform->acquire(platform->user));

  drawing = false;
  assert(!platform->sample(platform->user, &sample));
  assert(platform->release(platform->user));
  assert(!panel.open);
  puts("mod editor: host panel refusal, host close, input recovery and the host window on the editor's panel passed");
  return 0;
}
