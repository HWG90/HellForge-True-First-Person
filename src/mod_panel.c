/* See mod_panel.h. */
#include <windows.h>
#include <stdio.h>
#include "mod_panel.h"
#include "mod_menu.h"
#include "wire_panel.h"
#include "wire_win.h"
#include "start_trace.h"
#include "goose_mcm.h"

static SRWLOCK lock = SRWLOCK_INIT;
static const HfApi *hf_api;
static HfMod *hf_mod;
static TfpWire *bound;
static const char PANEL_ID[] = "goose.true-first-person/settings";
static char panel_id[96];   /* PANEL_ID@<process>-<tick>: this load's own */

static void p_lock(void *u) { (void)u; AcquireSRWLockExclusive(&lock); }
static void p_unlock(void *u) { (void)u; ReleaseSRWLockExclusive(&lock); }
/* As ov_connect(), but asking for the API the panel draws with: ov_connect() asks for the header's newest, and
 * the host answers NULL to a request above its own API, so hosts 0.4.0 and 0.5.0 would give no panel at all. */
/* Round 57: the start-up breadcrumbs (src/start_trace.h) around the two registrations: the settings panel with NEST
 * (begun when the host first answers: the panel is registered in the same update, and done after it) and the settings
 * with DBF-MCM (begun when MCM first answers, before its register_mod). A step skipped this start: no panel (the host is
 * not given to the panel's search), or the mod's own panel instead of MCM's page. */
static bool panel_step_begun, panel_step_skipped;
static const OvApi *p_connect(void *u, uint32_t version) {
  (void)u;
  HMODULE host = GetModuleHandleA(OV_HOST_DLL);
  OvApiFn get = host ? (OvApiFn)(void *)GetProcAddress(host, "ov_api") : NULL;
  const OvApi *api = get ? get(version) : NULL;
  if (!api || panel_step_skipped) return NULL;
  if (!panel_step_begun) {
    panel_step_begun = true;
    if (!tfp_start_begin(TFP_START_SETTINGS_PANEL)) {
      panel_step_skipped = true;
      if (hf_api) hf_api->log(hf_mod, "Settings panel: off this start: it is not registered with NEST (the last start stopped while it was registered)");
      return NULL;
    }
  }
  return api;
}
static TfpMcmState p_mcm(void *u, TfpWire *w, unsigned unavailable, TfpMenuEditFn edit) {
  (void)u;
  if (!tfp_mod_menu_registered() && mcm_connect()) { /* about to register with DBF-MCM */
    if (!tfp_start_begin(TFP_START_MENU)) {
      if (hf_api) hf_api->log(hf_mod, "Menu: DBF-MCM is not used this start (the last start stopped while the settings were registered with it); "
                                      "the settings menu is the mod's own panel");
      return TFP_MCM_REFUSED;
    }
    const TfpMcmState state = tfp_mod_menu_try(hf_api, hf_mod, w, unavailable, edit);
    tfp_start_done(TFP_START_MENU);
    return state;
  }
  return tfp_mod_menu_try(hf_api, hf_mod, w, unavailable, edit);
}
/* round 50: F10 through the tap reader (src/key_tap.h); the tap itself is only answered with the game in front */
static bool p_key(void *u, int vk) { (void)u; return tfp_win_focused() && tfp_win_key_level(vk); }
static bool p_tapped(void *u, int vk) { (void)u; return tfp_win_key_tapped(vk); }
static const char *p_show(void *u, bool *opened) { (void)u; return tfp_mod_menu_show(opened); }
static bool p_editing(void *u) { (void)u; return tfp_mod_menu_editing(); }
static bool keys_off_now; /* round 2: tfp_mod_panel_set_keys_off */
static bool p_keys_off(void *u) { (void)u; return keys_off_now; }
void tfp_mod_panel_set_keys_off(bool off) { keys_off_now = off; }

void tfp_mod_panel_tick(const HfApi *hf, HfMod *mod, TfpWire *w, bool panel_forced, unsigned unavailable, TfpMenuEditFn edit) {
  ULONGLONG now = GetTickCount64();
  hf_api = hf, hf_mod = mod, bound = w;
  /* The panel's id is the same at every game start, so the host keeps the window's place and size and its config
   * can give the panel another key (hotkey.<id> in overlay-host.ini). But the host cannot take a panel out and
   * refuses a second one with the same id, and a replaced build of this mod leaves its panel behind: for that
   * case every load also has an id of its own, tried when the host does not take the first. */
  if (!panel_id[0])
    snprintf(panel_id, sizeof panel_id, "%s@%lx-%llx", PANEL_ID, (unsigned long)GetCurrentProcessId(), (unsigned long long)now);
  const TfpPanelPlatform platform = {NULL, p_lock, p_unlock, p_connect, p_mcm, panel_forced, PANEL_ID, panel_id, TFP_EDITOR_KEY, p_key, p_show, p_tapped, p_editing, p_keys_off};
  tfp_wire_panel_tick(w, &platform, now, unavailable, edit);
  if (panel_step_begun && !panel_step_skipped) tfp_start_done(TFP_START_SETTINGS_PANEL); /* the registration, if any, was in that update */
}
bool tfp_mod_panel_is_open(void) { return bound && tfp_wire_panel_is_open(bound); }
void tfp_mod_panel_close(void) { if (bound) tfp_wire_panel_close(bound); }
void tfp_mod_panel_retire(void) { if (bound) tfp_wire_panel_retire(bound); }
