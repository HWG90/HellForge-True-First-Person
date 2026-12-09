/* Editor hardening (0.7.2): the placement editor made harder to break and smoother to edit, with no game.
 *
 * Tester (Discord, 2026-12-07): Reset is too easy to hit by accident and loses his poses; he wants a confirmation for
 * every destructive action, an undo, an export and import of weapon positions. The user: "make it harder to break and
 * smoother to edit". The real editor (src/placement_editor.c) is driven through its own update with scripted input and
 * a host that answers as src/wire_editor.c does with TfpEdLook.hardened set. Checked:
 *   - Reset, Reset all, Save all, Import and a Cancel / Esc that would drop edits each do nothing on the first press:
 *     the button reads "Confirm?" in the danger role and the second press within TFP_ED_CONFIRM_S does it; the wait
 *     running out, Esc, or another button disarms it;
 *   - Reset all, Save all and Import ask the host for a snapshot (a backup) first, and do nothing when it is refused;
 *   - Ctrl+Z and the Undo button step back through drags, held arrows, wheel turns, an action switch, a reset, Reset all
 *     and an import, one step per gesture, at most TFP_ED_UNDO steps;
 *   - Export asks for every weapon, with Shift for the weapon in hands only;
 *   - a lost focus pauses (nothing moves, nothing is dropped) instead of cancelling;
 *   - Ctrl makes the wheel and the arrows coarse, Shift fine; Page Up and Page Down are still never asked;
 *   - with hardened false the editor is retail's: Reset previews at once;
 *   - the support hand: its own draft, preview, limits, undo, reset and save; the weapon's save failing after the hand's
 *     takes the hand's back (no half saves); a switch between weapon and hand alone is no edit for Esc or Cancel; with
 *     "Align left hand to grip" off the hand's mode says the offset does nothing;
 *   - Delete (editor-weapon-delete): this weapon's saved placement taken out, the weapon named in the question and the
 *     status line; disabled (text_off) when the weapon has nothing saved; asked first like Reset all, backed up first,
 *     undone by Ctrl+Z exactly (the host's snapshot put back, the hand's offset too); the wait, Esc or another button
 *     change nothing; then Save all and then Import go on from the default. */
#ifdef TFP_ED_RETAIL_PAGE_KEYS
#error "this test checks the shipped editor: build without TFP_ED_RETAIL_PAGE_KEYS"
#endif
#include "placement_editor.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { printf("editor safety: FAILED %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)

static bool hardened = true, focused = true, snapshot_ok = true;
static TfpEdPlace live, saved[2], defaults[2];
static bool held[256];
static double wheel, clock_now = 10, mx = 1500, my = 200;
static bool click;
static unsigned asked[256];
static TfpEdCommand drawn[TFP_ED_COMMANDS];
static int ndrawn;
static char log_text[64][600];
static int nlog;
/* what the host was asked, in order */
static char calls[4096];
static int saves, resets_all, exports, previews, applies, restores, snapshots;
static bool save_all_flag, export_one;
static double restored_token;
/* the support hand (src/support_hand.h): what the host saves for idle and ads, and what the editor previews */
static bool hand_on, hand_preview_on, hand_inert, save_fail;
static bool backup_ok = true;
static int backup_previews, backup_applies;
static TfpEdPlace hand_before[2];
static TfpEdPlace hand_saved[2], hand_preview, hand_written;
static int hand_calls, hand_saves;
static char hand_action[16];
/* editor-polish: the weapon's name for the title (TFP_ED_S_WEAPON_NAME) */
static bool name_known = true;
static int name_calls;
/* editor-weapon-delete: whether the host holds a saved placement for the weapon (TFP_ED_S_WEAPON_SAVED), the deletes
 * (TFP_ED_S_DELETE_WEAPON), and what each snapshot token kept, so that S_RESTORE puts back exactly that */
static bool weapon_saved = true, delete_fail;
static int saved_asks, deletes;
static TfpEdPlace save_place;
static struct { TfpEdPlace saved[2], hand[2]; bool weapon_saved; } kept[256];

static TfpEdPlace place(double x, double y, double z) {
  TfpEdPlace p = {{true, true, true, true, true, true}, {x, y, z, 0, 0, 0}};
  return p;
}
static int action_of(const char *text) { return text && !strcmp(text, "ads") ? 1 : 0; }
static void note(const char *what) { snprintf(calls + strlen(calls), sizeof calls - strlen(calls), "%s;", what); }
static bool ed_call(void *user, TfpEdCall which, const TfpEdArgs *a, TfpEdReply *r) {
  (void)user;
  switch (which) {
    case TFP_ED_CLOCK: r->a.kind = TFP_ED_NUMBER; r->a.n = clock_now; return true;
    case TFP_ED_C_IS_CLEAN: case TFP_ED_C_IS_ENABLED: case TFP_ED_S_SELECT_MODE: case TFP_ED_S_CAN_START: case TFP_ED_S_ACTION_SUPPORTED:
    case TFP_ED_A_CLOSE: case TFP_ED_I_SET_FOCUS: case TFP_ED_I_RELEASE: case TFP_ED_C_START: case TFP_ED_I_ACQUIRE:
      r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_I_FOCUSED: r->a.kind = focused ? TFP_ED_TRUE : TFP_ED_FALSE; return true;
    case TFP_ED_C_RESULT: r->a.kind = TFP_ED_TABLE; snprintf(r->a.s, sizeof r->a.s, "running"); return true;
    case TFP_ED_C_SET_PLACEMENT: live = a->place; r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_C_GET_PLACEMENT: case TFP_ED_S_GET: r->a.kind = TFP_ED_TABLE; r->place = saved[0]; return true;
    case TFP_ED_S_TARGET: r->a.kind = r->b.kind = TFP_ED_TEXT; snprintf(r->a.s, sizeof r->a.s, "5fecab819f96a3e8"); snprintf(r->b.s, sizeof r->b.s, "me"); return true;
    case TFP_ED_S_GET_ACTION: r->a.kind = TFP_ED_TABLE; r->place = saved[action_of(a->text)]; return true;
    case TFP_ED_S_BASELINE: r->a.kind = TFP_ED_TABLE; r->place = defaults[action_of(a->text)]; return true;
    case TFP_ED_S_SAVE:
      saves++; save_all_flag = a->flag; save_place = a->place; note("save");
      if (save_fail) { r->a.kind = TFP_ED_FALSE; r->b.kind = TFP_ED_TEXT; snprintf(r->b.s, sizeof r->b.s, "disk full"); return true; }
      r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_S_RESET_ALL: resets_all++; note("reset_all"); saved[0] = defaults[0]; saved[1] = defaults[1]; r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_S_SNAPSHOT:
      snapshots++; note("snapshot");
      if (!snapshot_ok) { r->a.kind = TFP_ED_FALSE; r->b.kind = TFP_ED_TEXT; snprintf(r->b.s, sizeof r->b.s, "disk full"); return true; }
      r->a.kind = TFP_ED_NUMBER; r->a.n = 40 + snapshots; r->b.kind = TFP_ED_TEXT; snprintf(r->b.s, sizeof r->b.s, "backups/%s.json", a->text);
      memcpy(kept[(40 + snapshots) & 255].saved, saved, sizeof saved); memcpy(kept[(40 + snapshots) & 255].hand, hand_saved, sizeof hand_saved);
      kept[(40 + snapshots) & 255].weapon_saved = weapon_saved;
      return true;
    case TFP_ED_S_RESTORE: {   /* what the snapshot of that token kept, exactly */
      const int t = (int)a->number & 255;
      restores++; restored_token = a->number; note("restore");
      memcpy(saved, kept[t].saved, sizeof saved); memcpy(hand_saved, kept[t].hand, sizeof hand_saved); weapon_saved = kept[t].weapon_saved;
      r->a.kind = TFP_ED_TRUE; return true;
    }
    case TFP_ED_S_WEAPON_SAVED:
      saved_asks++;
      r->a.kind = weapon_saved && a->key.kind == TFP_ED_TEXT && !strcmp(a->key.s, "5fecab819f96a3e8") ? TFP_ED_TRUE : TFP_ED_FALSE;
      return true;
    case TFP_ED_S_DELETE_WEAPON:
      deletes++; note("delete");
      r->b.kind = TFP_ED_TEXT;
      if (delete_fail) { r->a.kind = TFP_ED_FALSE; snprintf(r->b.s, sizeof r->b.s, "disk full"); return true; }
      if (a->key.kind != TFP_ED_TEXT || strcmp(a->key.s, "5fecab819f96a3e8")) { r->a.kind = TFP_ED_FALSE; snprintf(r->b.s, sizeof r->b.s, "wrong key"); return true; }
      saved[0] = defaults[0]; saved[1] = defaults[1]; hand_saved[0] = hand_saved[1] = place(0, 0, 0); weapon_saved = false;
      r->a.kind = TFP_ED_TRUE; snprintf(r->b.s, sizeof r->b.s, "2 actions, 1 hand offset");
      return true;
    case TFP_ED_S_EXPORT:
      exports++; export_one = a->flag; note("export");
      r->a.kind = TFP_ED_TRUE; r->b.kind = TFP_ED_TEXT; snprintf(r->b.s, sizeof r->b.s, "Exported 3 weapons to placements/export.json");
      return true;
    case TFP_ED_S_IMPORT_PREVIEW:
      previews++; note("preview");
      r->a.kind = TFP_ED_TRUE; r->b.kind = TFP_ED_TEXT; snprintf(r->b.s, sizeof r->b.s, "export.json: 2 weapons, 3 placements");
      return true;
    case TFP_ED_S_IMPORT_APPLY: applies++; note("apply"); saved[0] = place(.2, .02, -.2); weapon_saved = true; r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_S_BACKUP_PREVIEW:
      backup_previews++; note("backup_preview");
      r->b.kind = TFP_ED_TEXT;
      if (!backup_ok) { r->a.kind = TFP_ED_FALSE; snprintf(r->b.s, sizeof r->b.s, "no .json file in placements\\backups"); return true; }
      r->a.kind = TFP_ED_TRUE; snprintf(r->b.s, sizeof r->b.s, "before-save-all-20261207-120000.json: 3 weapons, 5 placements, 2 hand offsets");
      return true;
    case TFP_ED_S_BACKUP_APPLY:
      backup_applies++; note("backup_apply");
      saved[0] = place(.18, .03, -.1); hand_saved[0] = place(0, 0, -.01);
      r->a.kind = TFP_ED_TRUE; r->b.kind = TFP_ED_TEXT;
      snprintf(r->b.s, sizeof r->b.s, "Restored every saved placement and hand offset from before-save-all-20261207-120000.json");
      return true;
    case TFP_ED_S_HAND_GET: hand_calls++; r->a.kind = TFP_ED_TABLE; r->place = hand_saved[action_of(a->text)]; return true;
    case TFP_ED_S_HAND_PREVIEW: hand_calls++; hand_preview_on = a->flag; if (a->flag) hand_preview = a->place; r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_S_HAND_SAVE:
      hand_calls++; hand_saves++; note("hand_save"); hand_written = a->place; save_all_flag = a->flag;
      snprintf(hand_action, sizeof hand_action, "%s", a->text ? a->text : "");
      memcpy(hand_before, hand_saved, sizeof hand_before);
      hand_saved[action_of(a->text)] = a->place;
      r->a.kind = TFP_ED_TRUE;
      return true;
    case TFP_ED_S_HAND_ROLLBACK: hand_calls++; note("hand_rollback"); memcpy(hand_saved, hand_before, sizeof hand_saved); r->a.kind = TFP_ED_TRUE; return true;
    case TFP_ED_S_WEAPON_NAME:
      name_calls++;
      if (name_known && a->key.kind == TFP_ED_TEXT && !strcmp(a->key.s, "5fecab819f96a3e8")) { r->a.kind = TFP_ED_TEXT; snprintf(r->a.s, sizeof r->a.s, "BR-14 Adjudicator"); }
      return true;
    case TFP_ED_A_IS_OPEN: r->a.kind = TFP_ED_FALSE; return true;
    case TFP_ED_A_INPUT_STATUS: r->a.kind = TFP_ED_TABLE; return true;
    case TFP_ED_A_RESOLUTION: r->a.kind = r->b.kind = TFP_ED_NUMBER; r->a.n = 1920; r->b.n = 1080; return true;
    case TFP_ED_A_CREATE_VIEW: r->a.kind = TFP_ED_TABLE; r->view.has_draw = r->view.has_release = true; return true;
    case TFP_ED_I_SAMPLE:
      r->a.kind = TFP_ED_TABLE;
      r->sample.click = click; r->sample.x = mx; r->sample.y = my; r->sample.wheel = wheel; r->sample.dt = 1.0 / 60;
      wheel = 0;
      return true;
    case TFP_ED_I_DOWN: {
      int key = (int)a->number;
      if (key > 0 && key < 256) asked[key]++;
      r->a.kind = key > 0 && key < 256 && held[key] ? TFP_ED_TRUE : TFP_ED_FALSE;
      return true;
    }
    case TFP_ED_V_DRAW: ndrawn = a->ncommands; memcpy(drawn, a->commands, sizeof drawn[0] * (size_t)a->ncommands); return true;
    default: return true;
  }
}
static void ed_look(void *user, TfpEdLook *l) {
  (void)user;
  l->has_select_mode = l->has_can_start = l->has_target = l->has_action_supported = l->reset_all = true;
  l->nactions = 2; l->action_id[0] = "idle"; l->action_label[0] = "Idle"; l->action_id[1] = "ads"; l->action_label[1] = "ADS";
  l->baseline = 2;
  l->provider = l->provider_input = 1; l->provider_supported = true;
  l->hardened = hardened;
  l->support_hand = hand_on;
  l->support_hand_inert = hand_inert;
}
static void ed_log(void *user, const char *text) { (void)user; snprintf(log_text[nlog++ % 64], sizeof log_text[0], "%s", text); }
static const char *last_log(void) { return nlog ? log_text[(nlog - 1) % 64] : ""; }

static TfpEditor *ed;
static void frame(void) {
  clock_now += 1.0 / 60;
  TfpEdResult r = tfp_editor_update(ed);
  if (r.raised) { printf("editor safety: the editor raised %s\n", r.r1.s); exit(1); }
}
static void frames(int n) { for (int i = 0; i < n; i++) frame(); }
static const TfpEdCommand *text_of(const char *label) {
  for (int i = 0; i < ndrawn; i++) if (drawn[i].is_text && !strcmp(drawn[i].text, label)) return &drawn[i];
  return NULL;
}
static const TfpEdCommand *text_with(const char *part) {
  for (int i = 0; i < ndrawn; i++) if (drawn[i].is_text && strstr(drawn[i].text, part)) return &drawn[i];
  return NULL;
}
/* The rectangle drawn just before a button's label. */
static const TfpEdCommand *button_of(const TfpEdCommand *label) { return label && label > drawn && !label[-1].is_text ? &label[-1] : NULL; }
/* A click on the button whose label reads `label`: press for two frames, release, one more frame. */
static void press(const char *label) {
  const TfpEdCommand *t = text_of(label);
  if (!t) { printf("editor safety: no button \"%s\" is drawn\n", label); exit(1); }
  const double x = t->x + 4, y = t->y + 4, old_x = mx, old_y = my;
  mx = x, my = y;
  click = true; frames(2); click = false; frame();
  mx = old_x, my = old_y;
}
static void key(int vk) { held[vk] = true; frames(2); held[vk] = false; frame(); }
static void ctrl_z(void) { held[17] = true; frame(); key(90); held[17] = false; frame(); }
static bool same(const TfpEdPlace *a, const TfpEdPlace *b) {
  for (int i = 0; i < 6; i++) if (a->has[i] != b->has[i] || fabs(a->v[i] - b->v[i]) > 1e-12) return false;
  return true;
}
static void open_editor(void) {
  ed = tfp_editor_new(&(TfpEdHost){NULL, ed_call, ed_look, ed_log});
  CHECK(ed != NULL);
  CHECK(tfp_editor_request_open(ed, "weapon").r1.kind == TFP_ED_TRUE);
  for (int i = 0; i < 6 && strcmp(tfp_editor_phase(ed), "active"); i++) frame();
  CHECK(!strcmp(tfp_editor_phase(ed), "active"));
  frames(2);
}
static bool active(void) { return !strcmp(tfp_editor_phase(ed), "active"); }

int main(void) {
  saved[0] = place(.15, .05, -.12); saved[1] = place(0, 0, 0);
  defaults[0] = place(.15, 0, -.12); defaults[1] = place(0, 0, 0);
  live = saved[0];
  open_editor();
  const TfpEdPlace start = live;

  /* The panel: the new buttons and help, in theme roles only; no Page Up / Page Down. */
  CHECK(text_of("Undo (0)") && text_of("Export") && text_of("Import"));
  CHECK(text_of("Undo (0)")->color == TFP_ED_COLOR_TEXT_DIM);                             /* nothing to undo: dimmed */
  CHECK(text_with("Ctrl+Z: undo") && text_with("Ctrl: coarse") && !text_with("PgUp") && !text_with("PgDn"));
  CHECK(ndrawn <= TFP_ED_COMMANDS);
  for (int i = 0; i < ndrawn; i++) CHECK(drawn[i].color >= TFP_ED_COLOR_PANEL && drawn[i].color <= TFP_ED_COLOR_TEXT_OFF);
  for (int i = 0; i < ndrawn; i++)   /* every item inside the frame and the panel above the saved-placements list (src/editor_weapons.h) */
    CHECK(drawn[i].x >= 0 && drawn[i].y >= 0 && drawn[i].x + drawn[i].w <= 1920 && drawn[i].y + drawn[i].h <= 1080);
  CHECK(!drawn[0].is_text && drawn[0].color == TFP_ED_COLOR_PANEL && drawn[0].y >= 1080 - 358 + 20);
  {   /* the panel where src/mod_editor.c lays the overlay host's window before the first frame */
    double r[4];
    tfp_editor_panel_rect(1920, 1080, true, r);
    CHECK(drawn[0].x == r[0] && drawn[0].y == r[1] && drawn[0].w == r[2] && drawn[0].h == r[3]);
  }
  /* editor-polish (0.7.3.1 candidate check, editor-panels-sheet.png): the footer line ("Save weapon / all: ...") drew
   * under the panel's bottom edge, outside its background. It is the last item and lies inside the panel now, clear of
   * the second row of buttons; every text item does. */
  {
    const TfpEdCommand *panel = &drawn[0], *footer = &drawn[ndrawn - 1];
    CHECK(footer->is_text && strstr(footer->text, "Save weapon / all") && footer->color == TFP_ED_COLOR_ACCENT);
    for (int i = 1; i < ndrawn; i++)
      if (drawn[i].is_text)
        CHECK(drawn[i].x >= panel->x && drawn[i].y >= panel->y && drawn[i].y + drawn[i].size <= panel->y + panel->h);
    const TfpEdCommand *undo = button_of(text_of("Undo (0)"));
    CHECK(undo && footer->y + footer->size <= undo->y);
  }
  /* editor-polish: the title names the weapon in hands as the list does (the host's TFP_ED_S_WEAPON_NAME), its key only
   * when no name is known; the name is asked once for the key, not every frame */
  CHECK(text_of("WEAPON PLACEMENT  BR-14 Adjudicator") && !text_with("[5fecab819f96a3e8]"));
  CHECK(text_of("WEAPON PLACEMENT  BR-14 Adjudicator")->color == TFP_ED_COLOR_ACCENT);
  CHECK(name_calls == 1);
  frames(30);
  CHECK(name_calls == 1);

  /* Reset: the first press only arms it. */
  press("Reset");
  CHECK(same(&live, &start) && tfp_editor_armed(ed) && !strcmp(tfp_editor_armed(ed), "reset"));
  CHECK(text_of("Confirm?") && text_of("Confirm?")->color == TFP_ED_COLOR_DANGER && button_of(text_of("Confirm?"))->color == TFP_ED_COLOR_DANGER);
  CHECK(strstr(last_log(), "again"));
  /* the wait runs out: nothing changed, disarmed */
  frames(60 * 3 + 30);
  CHECK(!tfp_editor_armed(ed) && same(&live, &start) && text_of("Reset"));
  /* armed, then Esc: disarmed, the editor stays */
  press("Reset"); CHECK(tfp_editor_armed(ed));
  key(27);
  CHECK(active() && !tfp_editor_armed(ed) && same(&live, &start));
  /* armed, then another button: disarmed */
  press("Reset"); press("Export");
  CHECK(!tfp_editor_armed(ed) && same(&live, &start) && exports == 1 && !export_one);
  /* two presses: the default, and one undo step */
  press("Reset"); press("Confirm?");
  CHECK(same(&live, &defaults[0]) && !tfp_editor_armed(ed) && tfp_editor_undo_depth(ed) == 1 && text_of("Undo (1)"));
  CHECK(text_of("Undo (1)")->color == TFP_ED_COLOR_TEXT);
  ctrl_z();
  CHECK(same(&live, &start) && tfp_editor_undo_depth(ed) == 0);

  /* Held arrows and the wheel: one undo step per gesture, not per frame. */
  held[39] = true; frames(30); held[39] = false; frames(40);
  CHECK(live.v[0] > start.v[0] + .05 && tfp_editor_undo_depth(ed) == 1);
  const TfpEdPlace moved = live;
  wheel = 120; frame(); wheel = 120; frames(5); wheel = 120; frame(); frames(40);
  CHECK(fabs(live.v[1] - (moved.v[1] + .03)) < 1e-9 && tfp_editor_undo_depth(ed) == 2);
  /* Ctrl: coarse (4 cm a notch); Shift: fine (1 mm) */
  held[17] = true; wheel = 120; frame(); held[17] = false; frames(40);
  CHECK(fabs(live.v[1] - (moved.v[1] + .07)) < 1e-9);
  held[16] = true; wheel = 120; frame(); held[16] = false; frames(40);
  CHECK(fabs(live.v[1] - (moved.v[1] + .071)) < 1e-9 && tfp_editor_undo_depth(ed) == 4);
  /* a left drag outside the panel */
  mx = 1500, my = 200; click = true; frame(); mx = 1600; frames(3); mx = 1700; frame(); click = false; frames(40);
  CHECK(tfp_editor_undo_depth(ed) == 5 && live.v[0] > moved.v[0]);
  press("Undo (5)"); CHECK(fabs(live.v[1] - (moved.v[1] + .071)) < 1e-9 && tfp_editor_undo_depth(ed) == 4);
  ctrl_z(); ctrl_z(); ctrl_z();
  CHECK(same(&live, &moved) && tfp_editor_undo_depth(ed) == 1);
  ctrl_z();
  CHECK(same(&live, &start) && tfp_editor_undo_depth(ed) == 0);
  ctrl_z();   /* nothing left: says so, changes nothing */
  CHECK(same(&live, &start) && strstr(last_log(), "Nothing to undo"));

  /* An action switch is a step too. */
  press(">");
  CHECK(!strcmp(tfp_editor_preview_action(ed), "ads") && same(&live, &saved[1]) && tfp_editor_undo_depth(ed) == 1);
  ctrl_z();
  CHECK(!strcmp(tfp_editor_preview_action(ed), "idle") && same(&live, &start));

  /* Reset all: armed first; then a snapshot, then the reset; Ctrl+Z restores that snapshot. */
  calls[0] = 0;
  press("Reset all");
  CHECK(resets_all == 0 && snapshots == 0 && !strcmp(tfp_editor_armed(ed), "reset-all") && strstr(last_log(), "every saved placement"));
  press("Confirm?");
  CHECK(!strcmp(calls, "snapshot;reset_all;") && same(&live, &defaults[0]) && tfp_editor_undo_depth(ed) == 1);
  CHECK(strstr(last_log(), "backups/reset-all.json"));
  ctrl_z();
  CHECK(restores == 1 && restored_token == 41 && same(&live, &start) && tfp_editor_undo_depth(ed) == 0);
  /* a refused snapshot refuses the reset */
  snapshot_ok = false;
  press("Reset all"); press("Confirm?");
  CHECK(resets_all == 1 && same(&live, &start) && strstr(last_log(), "disk full"));
  snapshot_ok = true;

  /* Export: Shift for the weapon in hands only. */
  held[16] = true; press("Export"); held[16] = false;
  CHECK(exports == 2 && export_one && strstr(last_log(), "Exported"));

  /* Import: a preview first (nothing applied), the second press backs up and applies; undo restores. */
  calls[0] = 0;
  press("Import");
  CHECK(previews == 1 && applies == 0 && !strcmp(tfp_editor_armed(ed), "import") && strstr(last_log(), "2 weapons"));
  press("Confirm?");
  CHECK(!strcmp(calls, "preview;snapshot;apply;") && applies == 1 && fabs(live.v[0] - .2) < 1e-12 && tfp_editor_undo_depth(ed) == 1);
  ctrl_z();
  CHECK(restores == 2 && same(&live, &start));

  /* Restore backup: a preview of the newest backup first (weapons and hand offsets counted), nothing applied; the second
   * press backs up what is there now and then replaces everything with the backup; Ctrl+Z undoes the restore. */
  calls[0] = 0;
  CHECK(text_of("Restore") && text_of("Restore")->color == TFP_ED_COLOR_TEXT);
  press("Restore");
  CHECK(backup_previews == 1 && backup_applies == 0 && !strcmp(tfp_editor_armed(ed), "restore") && same(&live, &start));
  CHECK(strstr(last_log(), "3 weapons") && strstr(last_log(), "2 hand offsets") && strstr(last_log(), "again") && strstr(last_log(), "replace"));
  CHECK(text_of("Confirm?") && button_of(text_of("Confirm?"))->color == TFP_ED_COLOR_DANGER);
  press("Confirm?");
  CHECK(!strcmp(calls, "backup_preview;snapshot;backup_apply;") && backup_applies == 1 && fabs(live.v[0] - .18) < 1e-12);
  CHECK(strstr(log_text[(nlog - 2) % 64], "backups/restore.json") && strstr(last_log(), "Restored") && strstr(last_log(), "Ctrl+Z"));
  CHECK(tfp_editor_undo_depth(ed) == 1);
  ctrl_z();
  CHECK(restores == 3 && restored_token == 40 + snapshots && same(&live, &start) && tfp_editor_undo_depth(ed) == 0);
  /* no backup to restore: said, not armed; a refused backup of what is there now refuses the restore */
  backup_ok = false;
  press("Restore");
  CHECK(!tfp_editor_armed(ed) && backup_applies == 1 && strstr(last_log(), "Restore backup: no .json file"));
  backup_ok = true; snapshot_ok = false;
  press("Restore"); press("Confirm?");
  CHECK(backup_applies == 1 && same(&live, &start) && strstr(last_log(), "disk full") && strstr(last_log(), "nothing was restored"));
  snapshot_ok = true;
  saved[0] = start;

  /* Focus lost: paused, not cancelled; nothing moves; back in focus the keys work again once released. */
  focused = false; held[39] = true; frames(30);
  CHECK(active() && same(&live, &start) && strstr(last_log(), "paused"));
  focused = true; frames(5);
  CHECK(same(&live, &start));           /* the arrow still held from before: waits for a release */
  held[39] = false; frames(2); held[39] = true; frames(10); held[39] = false; frames(40);
  CHECK(live.v[0] > start.v[0] && tfp_editor_undo_depth(ed) == 1);

  /* The undo list keeps the last TFP_ED_UNDO steps. */
  for (int i = 0; i < TFP_ED_UNDO + 8; i++) { wheel = 120; frame(); frames(40); }
  CHECK(tfp_editor_undo_depth(ed) == TFP_ED_UNDO);

  /* Esc with edits: armed; Esc again: cancelled, the placement put back. */
  key(27);
  CHECK(active() && !strcmp(tfp_editor_armed(ed), "cancel") && strstr(last_log(), "Unsaved"));
  key(27);
  CHECK(!active());
  CHECK(asked[33] == 0 && asked[34] == 0);
  tfp_editor_free(ed);

  /* Esc with no edits closes at once; Cancel with edits asks first. */
  open_editor(); key(27); CHECK(!active()); tfp_editor_free(ed);
  open_editor(); wheel = 120; frame(); frames(40);
  press("Cancel [Esc]"); CHECK(active() && !strcmp(tfp_editor_armed(ed), "cancel"));
  press("Confirm?"); CHECK(!active()); tfp_editor_free(ed);

  /* Save all: armed first; then a backup and the save; Save weapon saves at once. */
  open_editor();
  press("Save all");
  CHECK(saves == 0 && !strcmp(tfp_editor_armed(ed), "save-all") && strstr(last_log(), "every weapon"));
  calls[0] = 0;
  press("Confirm?");
  CHECK(!strcmp(calls, "snapshot;save;") && saves == 1 && save_all_flag && !active());
  tfp_editor_free(ed);
  open_editor(); press("Save weapon"); CHECK(saves == 2 && !save_all_flag && !active()); tfp_editor_free(ed);

  /* Retail's editor (hardened false): Reset previews at once, no Undo button, no snapshot asked. */
  hardened = false; snapshots = 0;
  open_editor();
  CHECK(!text_with("Undo") && !text_of("Export") && text_with("Wheel: depth   Arrows: move"));
  press("Reset");
  CHECK(same(&live, &defaults[0]) && !tfp_editor_armed(ed) && tfp_editor_undo_depth(ed) == 0 && snapshots == 0);
  focused = false; frame(); CHECK(!active());   /* retail cancels on a lost focus */
  focused = true;
  tfp_editor_free(ed);

  CHECK(hand_calls == 0);   /* never asked without TfpEdLook.support_hand */

  /* The support hand (src/support_hand.h): the "Edit: weapon / hand" switch, its own draft, preview, limits, undo, reset, save. */
  hardened = true; hand_on = true;
  saved[0] = place(.15, .05, -.12);
  hand_saved[0] = place(.01, 0, 0); hand_saved[1] = place(0, 0, 0);
  open_editor();
  const TfpEdPlace weapon0 = live;
  CHECK(text_of("Edit: weapon") && hand_preview_on && same(&hand_preview, &hand_saved[0]) && !tfp_editor_hand_mode(ed));
  CHECK(ndrawn <= TFP_ED_COMMANDS);
  for (int i = 0; i < ndrawn; i++) CHECK(drawn[i].x + drawn[i].w <= 1920 && drawn[i].color <= TFP_ED_COLOR_TEXT_OFF);
  /* six buttons on the second row (Undo, Export, Import, Restore, Delete, Edit): each inside the panel, none over the next */
  {
    const char *row[6] = {"Undo (0)", "Export", "Import", "Restore", "Delete", "Edit: weapon"};
    for (int i = 0; i < 6; i++) {
      const TfpEdCommand *b = button_of(text_of(row[i]));
      CHECK(b && b->x >= drawn[0].x && b->x + b->w <= drawn[0].x + drawn[0].w);
      if (i) CHECK(b->x >= button_of(text_of(row[i - 1]))->x + button_of(text_of(row[i - 1]))->w);
    }
  }
  /* Restore backup brings the hand's saved offset back with the weapon's */
  press("Restore"); press("Confirm?");
  CHECK(same(&hand_preview, &hand_saved[0]) && fabs(hand_saved[0].v[2] + .01) < 1e-12 && fabs(live.v[0] - .18) < 1e-12);
  ctrl_z();
  hand_saved[0] = place(.01, 0, 0); saved[0] = place(.15, .05, -.12);
  key(27); tfp_editor_free(ed);
  open_editor();
  CHECK(same(&live, &weapon0) && same(&hand_preview, &hand_saved[0]));
  press("Edit: weapon");
  CHECK(tfp_editor_hand_mode(ed) && text_of("Edit: hand") && text_of("Edit: hand")->color == TFP_ED_COLOR_ACCENT && text_with("(support hand)"));
  CHECK(text_with("Hand: Right +1.0 cm") && tfp_editor_undo_depth(ed) == 1);
  /* the wheel moves the hand a quarter as far (2.5 mm a notch); the weapon stays */
  wheel = 120; frame(); frames(40);
  CHECK(same(&live, &weapon0) && fabs(hand_preview.v[1] - .0025) < 1e-12 && tfp_editor_undo_depth(ed) == 2);
  { double out[6]; CHECK(tfp_editor_hand_place(ed, out) && fabs(out[1] - .0025) < 1e-12); }
  /* held arrows: right; and never past 15 cm */
  held[39] = true; frames(30); held[39] = false; frames(40);
  CHECK(same(&live, &weapon0) && hand_preview.v[0] > .01 + .015 && tfp_editor_undo_depth(ed) == 3);
  held[17] = true; held[39] = true; frames(400); held[39] = false; held[17] = false; frames(40);
  CHECK(fabs(hand_preview.v[0] - .15) < 1e-12 && same(&live, &weapon0));
  /* a right drag turns it, within 45 degrees */
  held[2] = true; mx = 1500; my = 200; frame(); mx = 1900; frames(3); held[2] = false; frames(40);
  CHECK(hand_preview.v[3] < 0 && hand_preview.v[3] >= -45 && same(&live, &weapon0));
  /* undo steps back through the hand's edits and then the switch */
  ctrl_z(); CHECK(hand_preview.v[3] == 0 && fabs(hand_preview.v[0] - .15) < 1e-12);
  ctrl_z(); ctrl_z(); CHECK(fabs(hand_preview.v[1] - .0025) < 1e-12 && hand_preview.v[0] == .01);
  ctrl_z(); CHECK(same(&hand_preview, &hand_saved[0]) && tfp_editor_hand_mode(ed));
  ctrl_z(); CHECK(!tfp_editor_hand_mode(ed) && text_of("Edit: weapon") && tfp_editor_undo_depth(ed) == 0);
  /* Reset in the hand's mode: no offset, the weapon untouched; asked first */
  press("Edit: weapon");
  press("Reset"); CHECK(!strcmp(tfp_editor_armed(ed), "reset") && strstr(last_log(), "support hand"));
  press("Confirm?");
  { const TfpEdPlace none = place(0, 0, 0); CHECK(same(&hand_preview, &none) && same(&live, &weapon0)); }
  ctrl_z(); CHECK(same(&hand_preview, &hand_saved[0]));
  /* the other action: the hand's draft is that action's */
  press(">");
  CHECK(!strcmp(tfp_editor_preview_action(ed), "ads") && same(&hand_preview, &hand_saved[1]) && same(&live, &saved[1]));
  ctrl_z(); CHECK(!strcmp(tfp_editor_preview_action(ed), "idle") && same(&hand_preview, &hand_saved[0]));
  /* Save weapon: the hand first (it changed), then the weapon; the preview is taken back on closing */
  wheel = 240; frame(); frames(40);
  calls[0] = 0;
  press("Save weapon");
  CHECK(!strcmp(calls, "hand_save;save;") && !save_all_flag && !strcmp(hand_action, "idle") && fabs(hand_written.v[1] - .005) < 1e-12);
  CHECK(!active() && !hand_preview_on);
  tfp_editor_free(ed);
  /* nothing changed on the hand: Save writes the weapon alone */
  open_editor(); calls[0] = 0; press("Save weapon");
  CHECK(!strcmp(calls, "save;") && !hand_preview_on); tfp_editor_free(ed);
  /* Cancel: the hand's edit is dropped, the preview taken back, nothing saved */
  open_editor();
  const int before_saves = hand_saves;
  press("Edit: weapon"); wheel = 120; frame(); frames(40);
  CHECK(hand_preview_on && tfp_editor_holds_draft(ed));
  key(27); CHECK(!strcmp(tfp_editor_armed(ed), "cancel")); key(27);
  CHECK(!active() && !hand_preview_on && hand_saves == before_saves);
  tfp_editor_free(ed);
  /* no half saves: the weapon's save failing after the hand's takes the hand's back; the editor stays open with both drafts */
  open_editor();
  const TfpEdPlace hand_kept = hand_saved[0];
  press("Edit: weapon"); wheel = 120; frame(); frames(40);
  calls[0] = 0; save_fail = true;
  press("Save weapon");
  CHECK(!strcmp(calls, "hand_save;save;hand_rollback;") && active() && same(&hand_saved[0], &hand_kept) && tfp_editor_holds_draft(ed));
  CHECK(strstr(last_log(), "Save failed") && strstr(last_log(), "support hand") && hand_preview_on);
  calls[0] = 0; save_fail = false;
  press("Save weapon");
  CHECK(!strcmp(calls, "hand_save;save;") && !active() && !same(&hand_saved[0], &hand_kept));
  tfp_editor_free(ed);
  hand_saved[0] = hand_kept;
  /* switching between the weapon and the hand alone is not an edit: Esc and Cancel close at once (an undo step it stays) */
  open_editor();
  press("Edit: weapon"); CHECK(tfp_editor_hand_mode(ed) && tfp_editor_undo_depth(ed) == 1 && !tfp_editor_holds_draft(ed));
  key(27); CHECK(!active() && !tfp_editor_armed(ed));
  tfp_editor_free(ed);
  open_editor();
  press("Edit: weapon"); press("Edit: hand"); CHECK(!tfp_editor_hand_mode(ed) && tfp_editor_undo_depth(ed) == 2);
  press("Cancel [Esc]"); CHECK(!active());
  tfp_editor_free(ed);
  open_editor();   /* a switch and an edit: asked, as before */
  press("Edit: weapon"); wheel = 120; frame(); frames(40);
  key(27); CHECK(active() && !strcmp(tfp_editor_armed(ed), "cancel")); key(27); CHECK(!active());
  tfp_editor_free(ed);
  /* "Align left hand to grip" off: the hand's mode says the offset does nothing until it is on */
  open_editor();
  press("Edit: weapon"); CHECK(!text_with("Align left hand to grip"));
  key(27); tfp_editor_free(ed);
  hand_inert = true;
  open_editor();
  CHECK(!text_with("Align left hand to grip"));   /* the weapon's mode: nothing about the hand */
  const TfpEdCommand weapon_footer = drawn[ndrawn - 1];   /* the footer: the last item drawn, under the panel */
  CHECK(weapon_footer.is_text && strstr(weapon_footer.text, "Save weapon / all"));
  press("Edit: weapon");
  CHECK(text_with("Align left hand to grip is off") && strstr(last_log(), "Align left hand to grip is off"));
  /* the footer itself says so (not only the status line): the whole sentence, where the footer is drawn, in its role */
  {
    const TfpEdCommand *footer = text_of("Align left hand to grip is off: the hand's offset does nothing");
    CHECK(footer && footer == &drawn[ndrawn - 1] && footer->x == weapon_footer.x && footer->y == weapon_footer.y && footer->color == weapon_footer.color);
  }
  key(27); tfp_editor_free(ed);
  hand_inert = false;
  /* ---- Delete this weapon's saved placement (editor-weapon-delete) ---- */
  hand_on = false; snapshots = 0; restores = 0; saves = 0;
  saved[0] = place(.15, .05, -.12); saved[1] = place(.01, .02, .03); weapon_saved = true; saved_asks = 0;
  open_editor();
  const TfpEdPlace kept0 = live;
  /* the control: on the second row, in the text role while there is something to delete; asked once, not every frame */
  CHECK(text_of("Delete") && text_of("Delete")->color == TFP_ED_COLOR_TEXT && button_of(text_of("Delete"))->color == TFP_ED_COLOR_FIELD);
  CHECK(button_of(text_of("Delete"))->y == button_of(text_of("Undo (0)"))->y);
  CHECK(saved_asks == 1);
  frames(30);
  CHECK(saved_asks == 1);
  {   /* five buttons on the second row without the support hand: inside the panel, none over the next */
    const char *row[5] = {"Undo (0)", "Export", "Import", "Restore", "Delete"};
    for (int i = 0; i < 5; i++) {
      const TfpEdCommand *b = button_of(text_of(row[i]));
      CHECK(b && b->x >= drawn[0].x && b->x + b->w <= drawn[0].x + drawn[0].w);
      if (i) CHECK(b->x >= button_of(text_of(row[i - 1]))->x + button_of(text_of(row[i - 1]))->w);
    }
  }
  /* the first press only asks, naming the weapon; nothing is backed up or deleted */
  calls[0] = 0;
  press("Delete");
  CHECK(tfp_editor_armed(ed) && !strcmp(tfp_editor_armed(ed), "delete") && !calls[0] && deletes == 0 && same(&live, &kept0));
  CHECK(strstr(last_log(), "Delete BR-14 Adjudicator's saved placement") && strstr(last_log(), "again"));
  CHECK(strstr(tfp_editor_status(ed), "BR-14 Adjudicator"));                     /* the status line is the question */
  CHECK(text_of("Confirm?") && text_of("Confirm?")->color == TFP_ED_COLOR_DANGER && button_of(text_of("Confirm?"))->color == TFP_ED_COLOR_DANGER);
  CHECK(!text_of("Delete"));
  /* cancel: the wait running out, Esc, another button: nothing changed */
  frames(60 * 3 + 30);
  CHECK(!tfp_editor_armed(ed) && text_of("Delete") && strstr(last_log(), "nothing was changed"));
  press("Delete"); key(27);
  CHECK(active() && !tfp_editor_armed(ed));
  press("Delete"); press("Export");
  CHECK(!tfp_editor_armed(ed));
  CHECK(!strcmp(calls, "export;") && deletes == 0 && snapshots == 0 && weapon_saved && same(&live, &kept0) && tfp_editor_undo_depth(ed) == 0);
  /* confirmed: the backup first, then the delete; the default shown; the status names the weapon; one undo step */
  calls[0] = 0;
  press("Delete"); press("Confirm?");
  CHECK(!strcmp(calls, "snapshot;delete;") && deletes == 1 && snapshots == 1);
  CHECK(same(&live, &defaults[0]) && tfp_editor_undo_depth(ed) == 1 && text_of("Undo (1)"));
  CHECK(strstr(log_text[(nlog - 2) % 64], "backups/delete.json"));
  CHECK(strstr(last_log(), "Deleted BR-14 Adjudicator's saved placement") && strstr(last_log(), "2 actions, 1 hand offset") && strstr(last_log(), "Ctrl+Z"));
  CHECK(strstr(tfp_editor_status(ed), "BR-14 Adjudicator"));
  /* nothing saved now: the control is disabled (text_off); a press says so and asks nothing */
  CHECK(text_of("Delete") && text_of("Delete")->color == TFP_ED_COLOR_TEXT_OFF && saved_asks == 2);
  calls[0] = 0;
  press("Delete");
  CHECK(!tfp_editor_armed(ed) && !calls[0] && deletes == 1 && strstr(last_log(), "BR-14 Adjudicator has no saved placement to delete"));
  /* the other action shows its default too (what the host holds now) */
  press(">");
  CHECK(same(&live, &defaults[1]));
  ctrl_z();
  CHECK(same(&live, &defaults[0]) && tfp_editor_undo_depth(ed) == 1);
  /* Ctrl+Z: what the snapshot kept, exactly; the weapon's placement shown again; the control enabled again */
  ctrl_z();
  CHECK(restores == 1 && restored_token == 41 && same(&live, &kept0) && weapon_saved && tfp_editor_undo_depth(ed) == 0);
  CHECK(same(&saved[0], &kept0) && same(&saved[1], &(TfpEdPlace){{true, true, true, true, true, true}, {.01, .02, .03, 0, 0, 0}}));
  CHECK(text_of("Delete") && text_of("Delete")->color == TFP_ED_COLOR_TEXT);
  /* a refused backup refuses the delete */
  snapshot_ok = false;
  press("Delete"); press("Confirm?");
  CHECK(deletes == 1 && weapon_saved && same(&live, &kept0) && strstr(last_log(), "nothing was deleted") && tfp_editor_undo_depth(ed) == 0);
  snapshot_ok = true;
  /* a refused delete: said, no undo step, the placement as it was */
  delete_fail = true;
  press("Delete"); press("Confirm?");
  CHECK(deletes == 2 && same(&live, &kept0) && tfp_editor_undo_depth(ed) == 0 && strstr(last_log(), "Delete failed") && strstr(last_log(), "disk full"));
  delete_fail = false;
  /* delete, then Import: the import goes on from the default; Ctrl+Z takes back the import, then the delete */
  calls[0] = 0;
  press("Delete"); press("Confirm?"); press("Import"); press("Confirm?");
  CHECK(!strcmp(calls, "snapshot;delete;preview;snapshot;apply;") && fabs(live.v[0] - .2) < 1e-12 && weapon_saved && tfp_editor_undo_depth(ed) == 2);
  ctrl_z();
  CHECK(same(&live, &defaults[0]) && !weapon_saved);
  ctrl_z();
  CHECK(same(&live, &kept0) && weapon_saved && tfp_editor_undo_depth(ed) == 0);
  /* delete, then Save all: asked, backed up, the default saved for every weapon */
  calls[0] = 0;
  press("Delete"); press("Confirm?"); press("Save all"); press("Confirm?");
  CHECK(!strcmp(calls, "snapshot;delete;snapshot;save;") && saves == 1 && save_all_flag && same(&save_place, &defaults[0]) && !active());
  tfp_editor_free(ed);
  /* a weapon with nothing saved: disabled from the opening */
  weapon_saved = false; saved[0] = defaults[0];
  open_editor();
  CHECK(text_of("Delete") && text_of("Delete")->color == TFP_ED_COLOR_TEXT_OFF);
  press("Delete");
  CHECK(!tfp_editor_armed(ed) && deletes == 4 && strstr(last_log(), "no saved placement to delete"));
  key(27); tfp_editor_free(ed);
  /* in the support hand's mode: the hand's offset goes too, and comes back with Ctrl+Z */
  hand_on = true; weapon_saved = true; saved[0] = place(.15, .05, -.12);
  hand_saved[0] = place(.01, 0, 0); hand_saved[1] = place(0, 0, 0);
  open_editor();
  press("Edit: weapon");
  press("Delete"); press("Confirm?");
  { const TfpEdPlace none = place(0, 0, 0); CHECK(deletes == 5 && same(&hand_preview, &none) && same(&live, &defaults[0])); }
  ctrl_z();
  CHECK(same(&hand_preview, &hand_saved[0]) && hand_saved[0].v[0] == .01 && same(&live, &kept0) && tfp_editor_hand_mode(ed));
  key(27); key(27); tfp_editor_free(ed);
  hand_on = false;
  /* no name known: the key names the weapon */
  name_known = false;
  open_editor();
  press("Delete");
  CHECK(strstr(last_log(), "[5fecab819f96a3e8]"));
  key(27); key(27); tfp_editor_free(ed);
  name_known = true;
  /* retail's editor: no Delete, never asked */
  hardened = false; saved_asks = 0;
  open_editor(); CHECK(!text_of("Delete") && saved_asks == 0); key(27); tfp_editor_free(ed);
  hardened = true;

  /* no name known: the key, as before */
  name_known = false; name_calls = 0;
  open_editor(); CHECK(text_of("WEAPON PLACEMENT  [5fecab819f96a3e8]") && name_calls == 1); key(27); tfp_editor_free(ed);
  name_known = true;
  /* retail's editor never asks, whatever the host offers */
  hardened = false; hand_calls = 0; name_calls = 0;
  open_editor(); CHECK(!text_with("Edit:") && hand_calls == 0 && name_calls == 0 && text_of("WEAPON PLACEMENT  [5fecab819f96a3e8]")); key(27); tfp_editor_free(ed);

  printf("editor safety: %u checks passed (confirmations, undo, export and import, Restore backup, focus pause, coarse and fine steps, the support hand and its footer, Delete this weapon's saved placement)\n", checks);
  return 0;
}
