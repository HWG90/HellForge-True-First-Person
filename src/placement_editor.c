/* Retail src/first_person/placement_editor.lua in C: see placement_editor.h. Line numbers in the
 * comments are the Lua file's at 1d0d453. */
#include "placement_editor.h"
#include "support_hand.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* TFP_ED_RETAIL_PAGE_KEYS: a test-only switch, set by tests/run-vectors-placement-editor.sh alone (never by
 * build.sh). It restores retail's two depth keys, Page Up (33) and Page Down (34), and the help line's
 * "   PgUp/PgDn: depth", so tests/placement_editor_test.c compares every recorded retail call as retail made
 * it. The shipped editor has neither (round 17); tests/editor_keys_test.c checks that build. */
#ifdef TFP_ED_RETAIL_PAGE_KEYS
#define TFP_ED_RETAIL_PAGE_BINDINGS , {33, 1, 1}, {34, 1, -1}
#define TFP_ED_RETAIL_HELP_TAIL "   PgUp/PgDn: depth"
#else
#define TFP_ED_RETAIL_PAGE_BINDINGS
#define TFP_ED_RETAIL_HELP_TAIL ""
#endif

typedef enum Phase { IDLE, QUEUED, HANDOFF, ACTIVE, CLOSING } Phase;
static const char *const PHASE[] = {"idle", "queued", "handoff", "active", "closing"};
enum { B_PREVIOUS, B_NEXT, B_SAVE, B_SAVE_ALL, B_CANCEL, B_RESET, B_RESET_ALL, B_UNDO, B_EXPORT, B_IMPORT, B_HAND, B_RESTORE, B_DELETE, B_COUNT };   /* from B_UNDO: not in retail */
typedef struct Rect { bool has; double x, y, w, h; } Rect;

struct TfpEditor {
  TfpEdHost host;
  Phase phase;
  unsigned api, input;                 /* identities; 0 nil */
  bool view, view_draw, view_refresh;  /* `view` kept only when it has release (:293) */
  bool has_original, has_draft;
  TfpEdPlace original, draft;
  bool input_owned, placement_owned;
  TfpEdValue weapon_key, weapon_owner;
  int action_index;                    /* 1-based */
  int nactions;
  char action_id[TFP_ED_ACTIONS][48], action_label[TFP_ED_ACTIONS][64];
  bool restored, committed;
  char label[512];
  bool ready, click_held, enter_held, escape_held;
  Rect drag, panel, buttons[B_COUNT];
  bool has_buttons;
  bool right_held, middle_held, has_rotation_drag, has_middle_drag;
  double rotation_x, rotation_y, middle_x;
  bool has_kind;
  char kind[48];
  /* 0.7.2: the hardened editor (TfpEdLook.hardened at the opening). armed: the button waiting for its second press
   * (-1: none) until armed_until. undo: the session's steps, oldest first; an edit made of many frames (a drag, a held
   * arrow, turns of the wheel) is one step: `changing` is set from its first changed frame until the input has been
   * still for EDIT_GAP_S. paused: the game lost focus; nothing is read until it is back and everything is let go. */
  bool hardened, paused, changing, undo_held;
  double clock, last_change, armed_until;
  int armed;
  struct { bool settings; double token; int action_index; TfpEdPlace draft, original; char what[32];
           bool hand_mode, mode_only; TfpEdPlace hand_draft, hand_original; } undo[TFP_ED_UNDO];
  int nundo;
  /* The support hand (src/support_hand.h; hardened and TfpEdLook.support_hand only). hand_ok: the host answered its offset
   * at the opening; hand_mode: the mouse, wheel and arrows move the hand; hand_shown: the host holds a preview of hand_draft
   * (taken back on closing); hand_original: what is saved for this weapon and action. */
  bool hand_ok, hand_mode, hand_shown;
  TfpEdPlace hand_draft, hand_original;
  /* editor-polish (hardened only): the title's weapon name (TFP_ED_S_WEAPON_NAME), asked once for named_key; "" none known */
  bool has_named;
  char named_key[200], weapon_name[200];
  /* editor-weapon-delete (hardened only): whether the host holds a saved placement for the weapon (TFP_ED_S_WEAPON_SAVED):
   * -1 not asked yet (asked again after anything that changes the saved placements), 0 nothing (Delete disabled), 1 */
  int saved_state;
};
static const double EDIT_GAP_S = .3;
#define TFP_ED_HAND_INERT_TEXT "Align left hand to grip is off: the hand's offset does nothing"

static const double BASELINE[3] = {.15, 0, -.12};
static const double LIMIT = .5;

static void set_text(char *out, size_t size, const char *in) {
  size_t n = strlen(in);
  if (n >= size) n = size - 1;
  memcpy(out, in, n); out[n] = 0;
}
/* ---- values ---- */
static TfpEdValue nil(void) { TfpEdValue v; memset(&v, 0, sizeof v); return v; }
static TfpEdValue boolean(bool b) { TfpEdValue v = nil(); v.kind = b ? TFP_ED_TRUE : TFP_ED_FALSE; return v; }
static TfpEdValue text(const char *s) { TfpEdValue v = nil(); v.kind = TFP_ED_TEXT; set_text(v.s, sizeof v.s, s); return v; }
static bool truthy(const TfpEdValue *v) { return v->kind != TFP_ED_NIL && v->kind != TFP_ED_FALSE; }
static bool is_true(const TfpEdValue *v) { return v->kind == TFP_ED_TRUE; }
static bool same(const TfpEdValue *a, const TfpEdValue *b) {
  if (a->kind != b->kind) return false;
  if (a->kind == TFP_ED_NUMBER) return a->n == b->n;
  if (a->kind == TFP_ED_TEXT) return !strcmp(a->s, b->s);
  return a->kind != TFP_ED_TABLE;
}
/* tostring(v) */
static const char *tostr(const TfpEdValue *v, char out[224]) {
  switch (v->kind) {
    case TFP_ED_NIL: return "nil";
    case TFP_ED_FALSE: return "false";
    case TFP_ED_TRUE: return "true";
    case TFP_ED_NUMBER: snprintf(out, 224, "%.14g", v->n); return out;
    case TFP_ED_TEXT: return v->s;
    default: return "table";
  }
}
/* tostring(v or fallback) */
static const char *tostr_or(const TfpEdValue *v, const char *fallback, char out[224]) { return truthy(v) ? tostr(v, out) : fallback; }
static bool finite_number(double n) { return n == n && n > -INFINITY && n < INFINITY; }

/* ---- placements (:10-17) ---- */
static TfpEdPlace copy(const TfpEdPlace *p) {
  TfpEdPlace out = *p;
  for (int i = 3; i < 6; i++) if (!p->has[i]) { out.has[i] = true; out.v[i] = 0; }
  return out;
}
static bool valid(bool table, const TfpEdPlace *p) {
  if (!table) return false;
  for (int i = 0; i < 3; i++) if (!p->has[i] || !finite_number(p->v[i])) return false;
  for (int i = 0; i < 3; i++) if (!(fabs(p->v[i]) <= LIMIT)) return false;
  double yaw = p->has[3] ? p->v[3] : 0, pitch = p->has[4] ? p->v[4] : 0, roll = p->has[5] ? p->v[5] : 0;
  return finite_number(yaw) && finite_number(pitch) && fabs(yaw) <= 90 && fabs(pitch) <= 90 && finite_number(roll) && fabs(roll) <= 90;
}
static double clamp(double n) { return fmax(-LIMIT, fmin(LIMIT, n)); }
static bool inside(double x, double y, const Rect *r) {
  return finite_number(x) && finite_number(y) && x >= r->x && x <= r->x + r->w && y >= r->y && y <= r->y + r->h;
}
static TfpEdPlace baseline_place(void) {
  TfpEdPlace p; memset(&p, 0, sizeof p);
  for (int i = 0; i < 6; i++) { p.has[i] = true; p.v[i] = i < 3 ? BASELINE[i] : 0; }
  return p;
}

static TfpEdPlace zero_place(void) {
  TfpEdPlace p; memset(&p, 0, sizeof p);
  for (int i = 0; i < 6; i++) p.has[i] = true;
  return p;
}
static bool hand_valid(const TfpEdPlace *p) {
  for (int i = 0; i < 6; i++) if (!p->has[i] || !finite_number(p->v[i]) || !(fabs(p->v[i]) <= (i < 3 ? TFP_SH_MOVE_M : TFP_SH_TURN_DEG))) return false;
  return true;
}

/* ---- the host ---- */
static void look(const TfpEditor *e, TfpEdLook *out) { memset(out, 0, sizeof *out); e->host.look(e->host.user, out); }
/* plain(target, name, ...) (:42-47): a raise answers nil, text. */
static void plain(TfpEditor *e, TfpEdCall which, const TfpEdArgs *args, TfpEdReply *r) {
  TfpEdArgs none; memset(&none, 0, sizeof none);
  memset(r, 0, sizeof *r);
  if (!e->host.call(e->host.user, which, args ? args : &none, r)) { TfpEdValue why = r->a; memset(r, 0, sizeof *r); r->b = why; r->b.kind = TFP_ED_TEXT; }
}
/* invoke(target, name, ...) (:36-41): a raise answers false, text. */
static void invoke(TfpEditor *e, TfpEdCall which, const TfpEdArgs *args, TfpEdReply *r) {
  TfpEdArgs none; memset(&none, 0, sizeof none);
  memset(r, 0, sizeof *r);
  if (!e->host.call(e->host.user, which, args ? args : &none, r)) {
    TfpEdValue why = r->a; memset(r, 0, sizeof *r); r->a = boolean(false); r->b = why; r->b.kind = TFP_ED_TEXT;
  }
}
/* plain(input, name, ...) when `input` may be nil (the provider lost its camera_input): nil, 'Missing <name>' and no call (:43). */
static void plain_input(TfpEditor *e, TfpEdCall which, const char *name, const TfpEdArgs *args, TfpEdReply *r) {
  if (e->input) { plain(e, which, args, r); return; }
  char why[64];
  snprintf(why, sizeof why, "Missing %s", name);
  memset(r, 0, sizeof *r); r->b = text(why);
}
static void report(TfpEditor *e, const char *message) {   /* :35 */
  char line[560];
  set_text(e->label, sizeof e->label, message);
  snprintf(line, sizeof line, "Placement editor: %s", e->label);
  if (e->host.log) e->host.log(e->host.user, line);
}
static bool now(TfpEditor *e) {   /* :48-52: whether the clock answered a finite number */
  TfpEdArgs none; TfpEdReply r; memset(&none, 0, sizeof none); memset(&r, 0, sizeof r);
  if (!e->host.call(e->host.user, TFP_ED_CLOCK, &none, &r) || r.a.kind != TFP_ED_NUMBER || !finite_number(r.a.n)) return false;
  e->clock = r.a.n;
  return true;
}
static bool clean_controller(TfpEditor *e) {   /* :53-56 */
  TfpEdArgs none; TfpEdReply r; memset(&none, 0, sizeof none); memset(&r, 0, sizeof r);
  return e->host.call(e->host.user, TFP_ED_C_IS_CLEAN, &none, &r) && is_true(&r.a);
}
static bool enabled(TfpEditor *e) { TfpEdReply r; invoke(e, TFP_ED_C_IS_ENABLED, NULL, &r); return is_true(&r.a); }   /* :57-59 */
static bool status_busy(const TfpEdReply *r) {
  return r->a.kind != TFP_ED_TABLE || truthy(&r->status.owner) || r->status.active || r->status.pending_restore;
}
static bool foreign_lut_active(TfpEditor *e) {   /* :60-73 */
  TfpEdLook l; look(e, &l);
  if (!l.lut || l.lut_closed) return false;
  if (l.lut_menu_visible) return true;
  if (l.lut_was_visible) return true;
  if (l.lut_capture) {
    if (l.lut_capture_active) return true;
    TfpEdReply r;
    if (l.lut_capture_status) plain(e, TFP_ED_LUT_STATUS, NULL, &r); else memset(&r, 0, sizeof r);
    if (r.a.kind == TFP_ED_TABLE && (truthy(&r.status.owner) || r.status.pending_restore)) return true;
  }
  return false;
}
static bool gameplay_cursor_ready(TfpEditor *e) {   /* :74-81 */
  TfpEdLook l; look(e, &l);
  TfpEdReply r;
  if (!l.window) return true;
  if (l.window_mouse_focus) { plain(e, TFP_ED_W_MOUSE_FOCUS, NULL, &r); if (!is_true(&r.a)) return false; }
  if (l.window_show_cursor) { plain(e, TFP_ED_W_SHOW_CURSOR, NULL, &r); if (r.a.kind != TFP_ED_FALSE) return false; }
  return true;
}
static bool controller_running(TfpEditor *e) {   /* :93-98 */
  TfpEdReply r;
  invoke(e, TFP_ED_C_RESULT, NULL, &r);
  if (!enabled(e) || r.a.kind != TFP_ED_TABLE) return false;
  return !strcmp(r.a.s, "running") || !strcmp(r.a.s, "reacquiring") || !strcmp(r.a.s, "waiting") || !strcmp(r.a.s, "suspended")
      || !strcmp(r.a.s, "suspend_pending");
}
static void take_actions(TfpEditor *e, const TfpEdLook *l, bool fallback) {
  e->nactions = l->nactions;
  if (l->nactions < 0 && fallback) { e->nactions = 1; snprintf(e->action_id[0], sizeof e->action_id[0], "idle"); snprintf(e->action_label[0], sizeof e->action_label[0], "Idle"); return; }
  for (int i = 0; i < l->nactions && i < TFP_ED_ACTIONS; i++) {
    snprintf(e->action_id[i], sizeof e->action_id[i], "%s", l->action_id[i]);
    snprintf(e->action_label[i], sizeof e->action_label[i], "%s", l->action_label[i]);
  }
}
static const char *action(const TfpEditor *e) { return e->action_id[e->action_index - 1]; }

/* apply(value) (:99-106). false: *problem is retail's second result. */
static bool apply(TfpEditor *e, const TfpEdPlace *value, TfpEdValue *problem) {
  if (!valid(true, value)) { *problem = text("Placement must be finite XYZ within 50 cm"); return false; }
  if (e->has_draft) {
    bool equal = value->v[0] == e->draft.v[0] && value->v[1] == e->draft.v[1] && value->v[2] == e->draft.v[2];
    for (int i = 3; i < 6 && equal; i++) equal = (value->has[i] ? value->v[i] : 0) == e->draft.v[i];
    if (equal) return true;
  }
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  a.place = copy(value);
  invoke(e, TFP_ED_C_SET_PLACEMENT, &a, &r);
  if (!is_true(&r.a)) { *problem = truthy(&r.b) ? r.b : text("Live placement update refused"); return false; }
  e->draft = copy(value); e->has_draft = true;
  return true;
}

static void append(char *errors, size_t size, const char *one) {
  size_t used = strlen(errors);
  snprintf(errors + used, size - used, "%s%s", used ? "; " : "", one);
}
static TfpEdResult ok(void) { TfpEdResult r; memset(&r, 0, sizeof r); r.r1 = boolean(true); return r; }
static TfpEdResult refuse(const char *why) { TfpEdResult r; memset(&r, 0, sizeof r); r.r1 = boolean(false); if (why) r.r2 = text(why); return r; }

/* ---- the support hand (not in retail) ---- */
/* The offset in force for the weapon and the action being edited. false: the host has none to give. */
static bool hand_fetch(TfpEditor *e, TfpEdPlace *out) {
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  a.key = e->weapon_key; a.text = action(e);
  plain(e, TFP_ED_S_HAND_GET, &a, &r);
  if (r.a.kind != TFP_ED_TABLE || !hand_valid(&r.place)) return false;
  *out = r.place;
  return true;
}
static void hand_show(TfpEditor *e, const TfpEdPlace *p) {
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  a.flag = true; a.place = *p;
  plain(e, TFP_ED_S_HAND_PREVIEW, &a, &r);
  e->hand_shown = true;
}
static void hand_clear(TfpEditor *e) {
  if (!e->hand_shown) return;
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  plain(e, TFP_ED_S_HAND_PREVIEW, &a, &r);
  e->hand_shown = false;
}

static TfpEdResult release_all(TfpEditor *e) {   /* :107-136 */
  char errors[1024] = "", scratch[224];
  bool failed = false;
  TfpEdLook l; TfpEdReply r;
  look(e, &l);
  if (truthy(&e->weapon_key) && l.has_target) {
    plain(e, TFP_ED_S_TARGET, NULL, &r);
    if (!same(&r.a, &e->weapon_key) || !same(&r.b, &e->weapon_owner)) e->placement_owned = false;
  }
  if (e->placement_owned && !e->restored && !e->committed && e->has_original) {
    TfpEdArgs a; memset(&a, 0, sizeof a);
    a.place = copy(&e->original);
    invoke(e, TFP_ED_C_SET_PLACEMENT, &a, &r);
    e->restored = is_true(&r.a);
    if (!e->restored) { append(errors, sizeof errors, tostr_or(&r.b, "Placement restoration pending", scratch)); failed = true; }
  }
  hand_clear(e);   /* not in retail: what is saved for the hand shows again (never asked when no preview was given) */
  if (e->input_owned) {
    plain_input(e, TFP_ED_I_RELEASE, "release", NULL, &r);
    if (is_true(&r.a)) e->input_owned = false;
    else { append(errors, sizeof errors, tostr_or(&r.b, "Input restoration pending", scratch)); failed = true; }
  }
  if (e->view) {
    plain(e, TFP_ED_V_RELEASE, NULL, &r);
    if (r.a.kind != TFP_ED_FALSE && r.b.kind == TFP_ED_NIL) e->view = false;
    else { append(errors, sizeof errors, tostr_or(&r.b, "Editor view cleanup pending", scratch)); failed = true; }
  }
  if (failed) { e->phase = CLOSING; return refuse(errors); }
  e->api = e->input = 0; e->view = false; e->has_original = e->has_draft = false;
  e->weapon_key = e->weapon_owner = nil();
  e->input_owned = e->placement_owned = false;
  e->hand_ok = e->hand_mode = false;
  e->has_named = false;
  e->drag.has = e->panel.has = false; e->has_buttons = false;
  e->has_rotation_drag = false; e->right_held = false; e->has_middle_drag = false; e->middle_held = false;
  e->phase = IDLE;
  return ok();
}
/* close(reason, saved) (:137-143). reason NULL: nil. */
static TfpEdResult close_editor(TfpEditor *e, const char *reason, bool saved) {
  if (e->phase == IDLE) return ok();
  if (e->phase != CLOSING) report(e, reason ? reason : saved ? "Placement saved" : "Placement cancelled");
  e->committed = e->committed || saved;
  e->phase = CLOSING;
  return release_all(e);
}
static TfpEdResult closef(TfpEditor *e, const char *prefix, const char *detail) {
  char reason[480];
  snprintf(reason, sizeof reason, "%s%s", prefix, detail);
  return close_editor(e, reason, false);
}
static int button_at(const TfpEditor *e, double x, double y) {   /* :144-146 */
  if (!e->has_buttons) return -1;
  for (int i = 0; i < B_COUNT; i++) if (e->buttons[i].has && inside(x, y, &e->buttons[i])) return i;
  return -1;
}

/* The hardened editor's status: e->label in up to two lines of at most `width` characters, cut at a space. */
static void status_lines(const char *label, int width, char first[128], char second[128]) {
  size_t n = strlen(label), cut = n;
  if ((int)n > width) {
    cut = (size_t)width;
    while (cut > (size_t)width / 2 && label[cut] != ' ') cut--;
    if (label[cut] != ' ') cut = (size_t)width;
  }
  snprintf(first, 128, "%.*s", (int)cut, label);
  snprintf(second, 128, "%.*s", width, label[cut] == ' ' ? label + cut + 1 : label + cut);
}
static const char *armed_name(int button) {
  switch (button) {
    case B_RESET: return "reset";
    case B_RESET_ALL: return "reset-all";
    case B_SAVE_ALL: return "save-all";
    case B_CANCEL: return "cancel";
    case B_IMPORT: return "import";
    case B_RESTORE: return "restore";
    case B_DELETE: return "delete";
    default: return NULL;
  }
}

/* editor-polish: the name of the weapon being edited, or NULL (none known, or no key). Asked of the host once for each
 * key: the title is drawn every frame, the name changes only with the key. */
static const char *weapon_name(TfpEditor *e) {
  char key[224];
  if (e->weapon_key.kind != TFP_ED_TEXT || !e->weapon_key.s[0]) return NULL;
  snprintf(key, sizeof key, "%s", e->weapon_key.s);
  if (!e->has_named || strcmp(key, e->named_key)) {
    TfpEdArgs a; TfpEdReply r;
    memset(&a, 0, sizeof a);
    a.key = e->weapon_key;
    plain(e, TFP_ED_S_WEAPON_NAME, &a, &r);
    e->has_named = true;
    set_text(e->named_key, sizeof e->named_key, key);
    set_text(e->weapon_name, sizeof e->weapon_name, r.a.kind == TFP_ED_TEXT ? r.a.s : "");
  }
  return e->weapon_name[0] ? e->weapon_name : NULL;
}
/* editor-weapon-delete: the weapon as the question and the status line name it: its name, else its key as the title shows it. */
static const char *weapon_label(TfpEditor *e, char out[224]) {
  const char *name = weapon_name(e);
  char scratch[224];
  if (name) snprintf(out, 224, "%s", name);
  else snprintf(out, 224, "[%.200s]", tostr(&e->weapon_key, scratch));
  return out;
}
/* Whether anything is saved for the weapon: asked of the host once, and again after a change to the saved placements. */
static bool weapon_saved(TfpEditor *e) {
  if (e->saved_state < 0) {
    TfpEdArgs a; TfpEdReply r;
    memset(&a, 0, sizeof a);
    a.key = e->weapon_key;
    plain(e, TFP_ED_S_WEAPON_SAVED, &a, &r);
    e->saved_state = is_true(&r.a) ? 1 : 0;
  }
  return e->saved_state == 1;
}
/* draw(w, h) (:147-190). false: *why is retail's second result. The hardened editor (0.7.2) draws a taller panel: its
 * own help, a two-line status, the armed button as "Confirm?" in the danger role, and a second row (Undo, Export,
 * Import) under retail's buttons; with hardened false every item is retail's. */
static bool draw(TfpEditor *e, double w, double h, TfpEdValue *why) {
  TfpEdCommand commands[TFP_ED_COMMANDS];
  int n = 0;
  TfpEdLook l;
  char scratch[224];
  const bool hard = e->hardened;
  double scale = fmax(.6, fmin(1.5, h / 1080));
  memset(commands, 0, sizeof commands);
  /* editor-polish: the hardened panel reaches TFP_ED_FOOTER_STRIP lower than 0.7.2's and holds its footer line there;
   * everything above the strip keeps its place (src/placement_editor.h tfp_editor_panel_rect) */
  {
    double r[4];
    tfp_editor_panel_rect(w, h, hard, r);
    e->panel = (Rect){true, r[0], r[1], r[2], r[3]};
  }
  const double base = e->panel.y + (hard ? TFP_ED_FOOTER_STRIP * scale : 0);   /* the bottom of the panel's buttons' area */
#define RECT(r, c, pa) (commands[n++] = (TfpEdCommand){false, pa, (r).x, (r).y, (r).w, (r).h, 0, c, 300, ""})
#define TEXT(value, tx, ty, ts, c) do { commands[n] = (TfpEdCommand){true, false, tx, ty, 0, 0, (ts) * scale, c, 301, ""}; \
    set_text(commands[n].text, sizeof commands[n].text, value); n++; } while (0)
  RECT(e->panel, TFP_ED_COLOR_PANEL, true);
  double x = e->panel.x + 16 * scale, top = e->panel.y + e->panel.h - 28 * scale;
  char line[400];
  look(e, &l);
  const char *name = hard ? weapon_name(e) : NULL;   /* editor-polish: the weapon's name as the list has it, the key only without one */
  if (name) snprintf(line, sizeof line, "%s  %s", l.title ? l.title : "WEAPON PLACEMENT", name);
  else if (truthy(&e->weapon_key)) snprintf(line, sizeof line, "%s  [%s]", l.title ? l.title : "WEAPON PLACEMENT", tostr(&e->weapon_key, scratch));
  else snprintf(line, sizeof line, "%s", l.title ? l.title : "WEAPON PLACEMENT");
  TEXT(line, x, top, 17, TFP_ED_COLOR_ACCENT);
  const bool hand = hard && e->hand_mode;   /* not in retail: the support hand's offset is what is shown and moved */
  const TfpEdPlace *shown = hand ? &e->hand_draft : &e->draft;
  snprintf(line, sizeof line, hand ? "Editing: %s   (support hand)" : "Editing: %s   (placement preview)", e->action_label[e->action_index - 1]);
  TEXT(line, x + 80 * scale, top - 30 * scale, 16, hand ? TFP_ED_COLOR_ACCENT : TFP_ED_COLOR_TEXT);
  snprintf(line, sizeof line, "%sRight %+.1f cm   Forward %+.1f cm   Up %+.1f cm", hand ? "Hand: " : "", shown->v[0] * 100, shown->v[1] * 100, shown->v[2] * 100);
  TEXT(line, x, top - 66 * scale, 16, TFP_ED_COLOR_TEXT);
  snprintf(line, sizeof line, "Yaw %+.1f  Pitch %+.1f  Roll %+.1f deg", shown->v[3], shown->v[4], shown->v[5]);
  TEXT(line, x, top - 94 * scale, 15, TFP_ED_COLOR_TEXT);
  look(e, &l);
  if (hard)
    TEXT(l.rotation_false ? "Left drag: move   Wheel: depth   Shift: fine   Ctrl: coarse" : "L: move  R: yaw/pitch  M: roll  Wheel: depth  Shift: fine  Ctrl: coarse",
         x, top - 118 * scale, 15, TFP_ED_COLOR_TEXT);
  else
    TEXT(l.rotation_false ? "Left drag: move   Wheel: depth   Shift: fine" : "L: move  R: yaw/pitch  M: roll  Wheel: depth  Shift: fine", x,
         top - 118 * scale, 15, TFP_ED_COLOR_TEXT);
  bool supported = true;
  if (l.has_action_supported) {
    TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
    a.text = action(e);
    plain(e, TFP_ED_S_ACTION_SUPPORTED, &a, &r);
    supported = is_true(&r.a);
  }
  if (hard)
    TEXT(supported ? "Arrows: move   Ctrl+Z: undo   Enter: save   Esc: cancel" : "Preset only: automatic action mapping needs a live trace", x,
         top - 142 * scale, 14, TFP_ED_COLOR_TEXT);
  else
    TEXT(supported ? "Wheel: depth   Arrows: move" TFP_ED_RETAIL_HELP_TAIL : "Preset only: automatic action mapping needs a live trace", x,
         top - 142 * scale, 14, TFP_ED_COLOR_TEXT);
  if (hard) {
    char first[128], second[128];
    status_lines(e->ready ? e->label : e->paused ? "Game focus lost: editing paused; your edits are kept" : "Release the keys and buttons to begin",
                 74, first, second);
    const TfpEdColor role = e->armed >= 0 ? TFP_ED_COLOR_DANGER : TFP_ED_COLOR_TEXT_DIM;
    TEXT(first, x, top - 162 * scale, 13, role);
    if (second[0]) TEXT(second, x, top - 178 * scale, 13, role);
  } else {
    snprintf(line, sizeof line, "%.72s", e->ready ? e->label : "Release the activation click/key to begin");
    TEXT(line, x, top - 174 * scale, 13, TFP_ED_COLOR_TEXT_DIM);
  }
  for (int i = 0; i < B_COUNT; i++) e->buttons[i].has = false;
  e->has_buttons = true;
  for (int i = 1; i <= 2; i++) {
    Rect r = {true, x + (i - 1) * 40 * scale, top - 36 * scale, 32 * scale, 26 * scale};
    e->buttons[i == 1 ? B_PREVIOUS : B_NEXT] = r;
    RECT(r, TFP_ED_COLOR_FIELD, false);
    TEXT(i == 1 ? "<" : ">", r.x + 10 * scale, r.y + 6 * scale, 15, TFP_ED_COLOR_TEXT);
  }
  look(e, &l);
  int count = 4 + (l.reset_all ? 1 : 0) - (l.single_save ? 1 : 0);
  double bw = count == 4 ? 112 * scale : (e->panel.w - 32 * scale - (count - 1) * 10 * scale) / count, gap = 10 * scale,
         by = base + (hard ? 46 : 12) * scale;
  int names[12], items = 0;
  const char *labels[12];
  names[items] = B_SAVE; labels[items++] = l.save_label ? l.save_label : "Save weapon";
  if (!l.single_save) { names[items] = B_SAVE_ALL; labels[items++] = l.all_label ? l.all_label : "Save all"; }
  names[items] = B_CANCEL; labels[items++] = "Cancel [Esc]";
  names[items] = B_RESET; labels[items++] = "Reset";
  if (l.reset_all) { names[items] = B_RESET_ALL; labels[items++] = "Reset all"; }
  const int first_row = items;
  char undo_label[32];
  if (hard) {
    snprintf(undo_label, sizeof undo_label, "Undo (%d)", e->nundo);
    names[items] = B_UNDO; labels[items++] = undo_label;
    names[items] = B_EXPORT; labels[items++] = "Export";
    names[items] = B_IMPORT; labels[items++] = "Import";
    names[items] = B_RESTORE; labels[items++] = "Restore";   /* Restore backup: the newest backup replaces the tables */
    names[items] = B_DELETE; labels[items++] = "Delete";     /* editor-weapon-delete: this weapon's saved placement */
    if (e->hand_ok) { names[items] = B_HAND; labels[items++] = e->hand_mode ? "Edit: hand" : "Edit: weapon"; }
  }
  /* the second row as wide as the first, or narrower when it holds more buttons than the first */
  const int second_row = items - first_row;
  const double bw2 = second_row > 0 ? fmin(bw, (e->panel.w - 32 * scale - (second_row - 1) * gap) / second_row) : bw;
  for (int index = 1; index <= items; index++) {
    const int column = index <= first_row ? index : index - first_row;
    const double width = index <= first_row ? bw : bw2;
    Rect bounds = {true, x + (column - 1) * (width + gap), index <= first_row ? by : base + 12 * scale, width, 28 * scale};
    const int name = names[index - 1];
    const bool armed = hard && name == e->armed;
    e->buttons[name] = bounds;
    RECT(bounds, armed ? TFP_ED_COLOR_DANGER : TFP_ED_COLOR_FIELD, false);
    const TfpEdColor label_role = armed ? TFP_ED_COLOR_DANGER
                                : name == B_UNDO && !e->nundo ? TFP_ED_COLOR_TEXT_DIM
                                : name == B_DELETE && !weapon_saved(e) ? TFP_ED_COLOR_TEXT_OFF   /* nothing to delete: disabled */
                                : name == B_HAND && e->hand_mode ? TFP_ED_COLOR_ACCENT : TFP_ED_COLOR_TEXT;
    TEXT(armed ? "Confirm?" : labels[index - 1], bounds.x + 10 * scale, bounds.y + 7 * scale, 14, label_role);
  }
  /* not in retail: in the hand's mode with "Align left hand to grip" off, the footer says the offset does nothing */
  const bool inert = hand && l.support_hand_inert;
  TEXT(inert ? TFP_ED_HAND_INERT_TEXT
       : l.footer ? l.footer : hard ? "Save weapon / all: the selected action only.   Shift+Export: the weapon in hands only"
                                    : "Save weapon / all applies to the selected action only",
       hard ? x : e->panel.x, hard ? e->panel.y + 8 * scale : e->panel.y - 20 * scale, 13, TFP_ED_COLOR_ACCENT);   /* hardened: inside, in the strip */
#undef RECT
#undef TEXT
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  a.commands = commands; a.ncommands = n;
  if (e->view_draw) plain(e, TFP_ED_V_DRAW, &a, &r);
  else { memset(&r, 0, sizeof r); r.b = text("Missing draw"); }
  if (r.a.kind == TFP_ED_FALSE || r.b.kind != TFP_ED_NIL) { *why = truthy(&r.b) ? r.b : text("Editor drawing refused"); return false; }
  return true;
}

/* ---- public (:192-226) ---- */
TfpEditor *tfp_editor_new(const TfpEdHost *host) {
  TfpEditor *e = calloc(1, sizeof *e);
  TfpEdLook l;
  e->host = *host;
  e->action_index = 1;
  e->armed = -1;
  look(e, &l);
  take_actions(e, &l, true);
  snprintf(e->label, sizeof e->label, "Placement editor closed");
  return e;
}
void tfp_editor_free(TfpEditor *e) { free(e); }
bool tfp_editor_is_active(const TfpEditor *e) { return e->phase != IDLE; }
bool tfp_editor_waiting_for_shoulder_release(const TfpEditor *e) {
  return (e->phase == QUEUED || e->phase == HANDOFF) && !strcmp(action(e), "aim");
}
bool tfp_editor_is_clean(const TfpEditor *e) { return e->phase == IDLE; }
const char *tfp_editor_status(const TfpEditor *e) { return e->label; }
const char *tfp_editor_phase(const TfpEditor *e) { return PHASE[e->phase]; }
const char *tfp_editor_kind(const TfpEditor *e) { return e->has_kind ? e->kind : NULL; }
const char *tfp_editor_preview_action(const TfpEditor *e) { return action(e); }
bool tfp_editor_preview_rotation(const TfpEditor *e, double out[3]) {
  if (e->phase != ACTIVE || !e->has_draft) return false;
  for (int i = 0; i < 3; i++) out[i] = e->draft.v[3 + i];
  return true;
}
bool tfp_editor_select_action(TfpEditor *e, const char *id) {   /* not in retail (round 20) */
  if (!e || !id || e->phase != QUEUED) return false;
  for (int i = 0; i < e->nactions && i < TFP_ED_ACTIONS; i++)
    if (!strcmp(e->action_id[i], id)) {
      e->action_index = i + 1;
      if (!strcmp(id, "aim")) {
        /* Shoulder aim can outlast the weapon that requested the editor. */
        TfpEdLook l;
        look(e, &l);
        if (l.has_target) {
          TfpEdReply target;
          plain(e, TFP_ED_S_TARGET, NULL, &target);
          e->weapon_key = target.a;
          e->weapon_owner = target.b;
        }
      }
      return true;
    }
  return false;
}
bool tfp_editor_preview_place(const TfpEditor *e, double out[6]) {
  if (!e || e->phase != ACTIVE || !e->has_draft) return false;
  for (int i = 0; i < 6; i++) out[i] = e->draft.v[i];
  return true;
}
bool tfp_editor_original_place(const TfpEditor *e, TfpEdPlace *out) {
  if (!e || !e->has_original) return false;
  *out = copy(&e->original);
  return true;
}
int tfp_editor_undo_depth(const TfpEditor *e) { return e && e->hardened ? e->nundo : 0; }
const char *tfp_editor_armed(const TfpEditor *e) { return e && e->hardened && e->phase == ACTIVE ? armed_name(e->armed) : NULL; }
bool tfp_editor_holds_draft(const TfpEditor *e) {
  if (!e->has_draft || !e->has_original || e->committed) return false;
  TfpEdPlace o = copy(&e->original);
  for (int i = 0; i < 6; i++) if (e->draft.v[i] != o.v[i]) return true;
  if (e->hand_ok) for (int i = 0; i < 6; i++) if (e->hand_draft.v[i] != e->hand_original.v[i]) return true;
  return false;
}
bool tfp_editor_hand_mode(const TfpEditor *e) { return e && e->phase == ACTIVE && e->hand_ok && e->hand_mode; }
bool tfp_editor_hand_place(const TfpEditor *e, double out[6]) {
  if (!e || e->phase != ACTIVE || !e->hand_ok) return false;
  for (int i = 0; i < 6; i++) out[i] = e->hand_draft.v[i];
  return true;
}

TfpEdResult tfp_editor_request_open(TfpEditor *e, const char *kind) {   /* :197-218 */
  TfpEdLook l; TfpEdReply r;
  look(e, &l);
  if (e->phase == IDLE && l.has_select_mode) {
    TfpEdArgs a; memset(&a, 0, sizeof a);
    a.text = kind ? kind : "weapon";
    plain(e, TFP_ED_S_SELECT_MODE, &a, &r);
    if (!truthy(&r.a)) { TfpEdResult out; memset(&out, 0, sizeof out); out.r1 = boolean(false); out.r2 = r.b; return out; }
    look(e, &l);
    take_actions(e, &l, false);
    e->has_kind = true; snprintf(e->kind, sizeof e->kind, "%s", kind ? kind : "weapon");
  }
  if (e->phase != IDLE) return refuse("Placement editor or its cleanup is already active");
  look(e, &l);
  if (l.has_can_start) {
    plain(e, TFP_ED_S_CAN_START, NULL, &r);
    if (!is_true(&r.a)) {
      TfpEdResult out = refuse("Placement camera cleanup remains pending");
      if (truthy(&r.b)) out.r2 = r.b;
      return out;
    }
  }
  if (foreign_lut_active(e)) return refuse("Close the Epic LUT editor before positioning arms and weapon");
  if (!enabled(e) && !clean_controller(e)) return refuse("Camera cleanup is still pending");
  look(e, &l);
  e->api = l.provider;
  if (!l.provider || !l.provider_supported) { e->api = 0; return refuse("DBF-MCM captured placement input is unavailable"); }
  e->hardened = l.hardened;
  e->paused = e->changing = e->undo_held = false; e->armed = -1; e->nundo = 0;
  e->hand_ok = e->hand_mode = e->hand_shown = false;
  e->saved_state = -1;
  e->phase = QUEUED;
  e->restored = e->committed = false;
  e->ready = e->click_held = e->enter_held = e->escape_held = false; e->drag.has = false;
  e->action_index = 1; e->right_held = false; e->has_rotation_drag = false; e->middle_held = false; e->has_middle_drag = false;
  report(e, "Opening placement editor");
  return ok();
}
TfpEdResult tfp_editor_cancel(TfpEditor *e, const char *reason) { return close_editor(e, reason ? reason : "Placement cancelled", false); }
TfpEdResult tfp_editor_finish(TfpEditor *e, bool all_weapons) {   /* :220-225 */
  if (e->phase != ACTIVE) return refuse("Placement editor is not ready to save");
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  char scratch[224], line[300];
  bool hand_saved = false;           /* not in retail: this save wrote the hand's offset (taken back if the weapon's fails) */
  const TfpEdPlace hand_was = e->hand_original;
  if (e->hardened && e->hand_ok) {   /* not in retail: the hand's offset first, when it was changed; a refusal saves nothing */
    bool edited = false;
    for (int i = 0; i < 6; i++) edited = edited || e->hand_draft.v[i] != e->hand_original.v[i];
    if (edited) {
      a.place = e->hand_draft; a.key = e->weapon_key; a.owner = e->weapon_owner; a.flag = all_weapons; a.text = action(e);
      plain(e, TFP_ED_S_HAND_SAVE, &a, &r);
      if (!is_true(&r.a)) {
        snprintf(line, sizeof line, "Save failed: the support hand: %s", tostr_or(&r.b, "Settings write refused", scratch));
        report(e, line);
        TfpEdResult out; memset(&out, 0, sizeof out); out.r1 = boolean(false); out.r2 = r.b;
        return out;
      }
      e->hand_original = e->hand_draft;
      hand_saved = true;
      memset(&a, 0, sizeof a);
    }
  }
  a.place = copy(&e->draft); a.key = e->weapon_key; a.owner = e->weapon_owner; a.flag = all_weapons; a.text = action(e);
  plain(e, TFP_ED_S_SAVE, &a, &r);
  if (!is_true(&r.a)) {
    snprintf(line, sizeof line, "Save failed: %s", tostr_or(&r.b, "Settings write refused", scratch));
    if (hand_saved) {   /* not in retail: no half saves, the hand's offset goes back to what was saved before */
      TfpEdArgs b; TfpEdReply back; memset(&b, 0, sizeof b);
      plain(e, TFP_ED_S_HAND_ROLLBACK, &b, &back);
      const size_t used = strlen(line);
      if (is_true(&back.a)) {
        e->hand_original = hand_was;
        snprintf(line + used, sizeof line - used, "; the support hand's offset was not kept either");
      } else snprintf(line + used, sizeof line - used, "; the support hand's offset was saved and could not be taken back");
    }
    report(e, line);
    TfpEdResult out; memset(&out, 0, sizeof out); out.r1 = boolean(false); out.r2 = r.b;
    return out;
  }
  return close_editor(e, all_weapons ? "Placement saved for all weapons" : "Placement saved for this weapon", true);
}
TfpEdResult tfp_editor_shutdown(TfpEditor *e) { return close_editor(e, "Placement editor disabled", false); }

static TfpEdResult answer(bool value) { TfpEdResult r; memset(&r, 0, sizeof r); r.r1 = boolean(value); return r; }
static TfpEdResult raise(const char *what) { TfpEdResult r; memset(&r, 0, sizeof r); r.raised = true; r.r1 = text(what); return r; }
static bool down(TfpEditor *e, double key) {
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  a.number = key;
  plain(e, TFP_ED_I_DOWN, &a, &r);
  return is_true(&r.a);
}

/* ---- 0.7.2: the hardened editor's steps ---- */
static bool place_differs(const TfpEdPlace *a, const TfpEdPlace *b) {
  for (int i = 0; i < 6; i++) if ((a->has[i] ? a->v[i] : 0) != (b->has[i] ? b->v[i] : 0)) return true;
  return false;
}
/* The draft, the original and the action as they are now, as the newest step; the oldest goes when the list is full. */
static void push_undo(TfpEditor *e, const char *what, bool settings, double token) {
  if (e->nundo == TFP_ED_UNDO) { memmove(e->undo, e->undo + 1, sizeof e->undo[0] * (TFP_ED_UNDO - 1)); e->nundo--; }
  e->undo[e->nundo].settings = settings; e->undo[e->nundo].token = token; e->undo[e->nundo].action_index = e->action_index;
  e->undo[e->nundo].draft = copy(&e->draft); e->undo[e->nundo].original = e->original;
  e->undo[e->nundo].hand_mode = e->hand_mode; e->undo[e->nundo].hand_draft = e->hand_draft; e->undo[e->nundo].hand_original = e->hand_original;
  set_text(e->undo[e->nundo].what, sizeof e->undo[e->nundo].what, what);
  e->undo[e->nundo].mode_only = false;
  e->nundo++;
}
/* Is there an edit Esc or Cancel would drop? Every undo step is one, but the switch between the weapon and the hand (not in
 * retail): it changes what the mouse moves, not a draft. */
static bool edits_to_drop(const TfpEditor *e) {
  for (int i = 0; i < e->nundo; i++) if (!e->undo[i].mode_only) return true;
  return false;
}
static void arm(TfpEditor *e, int button, const char *message) {
  e->armed = button; e->armed_until = e->clock + TFP_ED_CONFIRM_S;
  report(e, message);
}
/* The saved placements kept (and written to a backup file) before a change to them. false: refused, reported. */
static bool snapshot(TfpEditor *e, const char *why, double *token, const char *otherwise) {
  TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
  a.text = why;
  plain(e, TFP_ED_S_SNAPSHOT, &a, &r);
  if (r.a.kind != TFP_ED_NUMBER) {
    char line[400];
    snprintf(line, sizeof line, "Backup failed (%.200s): %s", r.b.kind == TFP_ED_TEXT ? r.b.s : "refused", otherwise);
    report(e, line);
    return false;
  }
  if (token) *token = r.a.n;
  if (r.b.kind == TFP_ED_TEXT) report(e, r.b.s);   /* the backup's name, for the caller's message (e->label) */
  return true;
}
/* Ctrl+Z / Undo: the newest step back. false: nothing to undo, or the saved placements could not be put back. */
static bool undo_step(TfpEditor *e, TfpEdPlace *next, TfpEdPlace *hand_next) {
  char line[200];
  if (!e->nundo) { report(e, "Nothing to undo"); return false; }
  const int last = e->nundo - 1;
  if (e->undo[last].settings) {
    TfpEdArgs a; TfpEdReply r; memset(&a, 0, sizeof a);
    a.number = e->undo[last].token;
    plain(e, TFP_ED_S_RESTORE, &a, &r);
    if (!is_true(&r.a)) {
      snprintf(line, sizeof line, "Undo refused: %.150s", r.b.kind == TFP_ED_TEXT ? r.b.s : "the saved placements could not be put back");
      report(e, line);
      return false;
    }
    e->saved_state = -1;
  }
  e->nundo--;
  e->action_index = e->undo[last].action_index;
  e->original = e->undo[last].original;
  *next = e->undo[last].draft;
  e->hand_mode = e->undo[last].hand_mode; e->hand_original = e->undo[last].hand_original; *hand_next = e->undo[last].hand_draft;
  e->drag.has = false; e->has_rotation_drag = false; e->has_middle_drag = false; e->changing = false;
  snprintf(line, sizeof line, "Undid %s (%d more to undo)", e->undo[last].what, e->nundo);
  report(e, line);
  return true;
}
static TfpEdResult redraw(TfpEditor *e, double w, double h) {
  char scratch[224];
  TfpEdValue why = nil();
  if (!draw(e, w, h, &why)) return closef(e, "Editor overlay failed: ", tostr(&why, scratch));
  return ok();
}

TfpEdResult tfp_editor_update(TfpEditor *e) {   /* :227-394 */
  TfpEdLook l; TfpEdReply r; TfpEdArgs a;
  char scratch[224];
  if (e->phase == IDLE) return ok();
  if (e->phase == CLOSING) return release_all(e);
  if (foreign_lut_active(e)) return close_editor(e, "Epic LUT owns the cursor; placement editing cancelled", false);
  look(e, &l);
  if (l.provider != e->api) return close_editor(e, "MCM provider changed; placement cancelled", false);
  if (!now(e)) return close_editor(e, "Editor clock unavailable; placement cancelled", false);
  if (e->phase == QUEUED) {
    plain(e, TFP_ED_A_CLOSE, NULL, &r);
    if (!is_true(&r.a)) return closef(e, "MCM input handoff refused: ", tostr(&r.b, scratch));
    e->phase = HANDOFF;
    return ok();
  }
  if (e->phase == HANDOFF) {
    TfpEdReply capture;
    plain(e, TFP_ED_A_IS_OPEN, NULL, &r);
    plain(e, TFP_ED_A_INPUT_STATUS, NULL, &capture);
    if (r.a.kind != TFP_ED_FALSE || status_busy(&capture)) return close_editor(e, "Close other menus before positioning the weapon", false);
    if (!gameplay_cursor_ready(e)) return close_editor(e, "Game cursor is owned elsewhere; placement editing cancelled", false);
    if (!strcmp(action(e), "aim")) {
      /* Let the game see the aim release before the overlay consumes input. */
      plain(e, TFP_ED_S_SHOULDER_AIM, NULL, &r);
      const bool shoulder_held = r.a.kind == TFP_ED_TRUE;
      if (!shoulder_held && r.a.kind != TFP_ED_FALSE)
        return close_editor(e, "Shoulder aim state unavailable; placement editing cancelled", false);
      if (l.has_target) {
        plain(e, TFP_ED_S_TARGET, NULL, &r);
        /* A brief gap can occur while aim is held. A proven target change still cancels. */
        const bool target_observed = truthy(&r.a) && truthy(&r.b);
        if ((!shoulder_held || target_observed) &&
            (!truthy(&e->weapon_key) || !same(&r.a, &e->weapon_key) || !same(&r.b, &e->weapon_owner)))
          return close_editor(e, "Weapon changed before aim release; placement editing cancelled", false);
      }
      if (shoulder_held) return ok();
    }
    if (enabled(e)) invoke(e, TFP_ED_C_GET_PLACEMENT, NULL, &r); else plain(e, TFP_ED_S_GET, NULL, &r);
    if (!valid(r.a.kind == TFP_ED_TABLE, &r.place)) return closef(e, "Saved placement unavailable: ", tostr_or(&r.b, "Invalid XYZ", scratch));
    TfpEdPlace saved = r.place;
    e->original = copy(&saved); e->has_original = true;
    memset(&a, 0, sizeof a); a.place = copy(&saved);
    invoke(e, TFP_ED_C_SET_PLACEMENT, &a, &r);
    if (!is_true(&r.a)) return closef(e, "Placement preparation refused: ", tostr(&r.b, scratch));
    e->draft = copy(&saved); e->has_draft = true; e->placement_owned = true;
    if (!enabled(e)) {
      invoke(e, TFP_ED_C_START, NULL, &r);
      if (!is_true(&r.a)) return closef(e, "First-person entry refused: ", tostr(&r.b, scratch));
    }
    look(e, &l);
    if (l.has_target) {
      plain(e, TFP_ED_S_TARGET, NULL, &r);
      e->weapon_key = r.a; e->weapon_owner = r.b;
      if (!truthy(&e->weapon_key)) return close_editor(e, "Equip a firearm and wait for first person before editing", false);
      invoke(e, TFP_ED_C_GET_PLACEMENT, NULL, &r);
      if (!valid(r.a.kind == TFP_ED_TABLE, &r.place)) return close_editor(e, "Weapon placement unavailable", false);
      saved = r.place;
      e->original = copy(&saved);
      memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
      plain(e, TFP_ED_S_GET_ACTION, &a, &r);
      e->draft = valid(r.a.kind == TFP_ED_TABLE, &r.place) ? copy(&r.place) : copy(&saved);
      memset(&a, 0, sizeof a); a.place = e->draft;
      invoke(e, TFP_ED_C_SET_PLACEMENT, &a, &r);
      if (!is_true(&r.a)) return closef(e, "Action preview refused: ", tostr(&r.b, scratch));
    }
    plain(e, TFP_ED_A_INPUT_STATUS, NULL, &capture);
    if (status_busy(&capture)) return close_editor(e, "Editor input became owned by another frontend", false);
    if (foreign_lut_active(e) || !gameplay_cursor_ready(e)) return close_editor(e, "Another frontend took the cursor; placement editing cancelled", false);
    look(e, &l);
    e->input = l.provider_input; e->input_owned = false;
    plain_input(e, TFP_ED_I_ACQUIRE, "acquire", NULL, &r);
    if (truthy(&r.a)) e->input_owned = true;
    else {
      TfpEdValue problem = r.b;
      plain(e, TFP_ED_A_INPUT_STATUS, NULL, &capture);
      e->input_owned = capture.a.kind == TFP_ED_TABLE && capture.status.owner.kind == TFP_ED_TEXT && !strcmp(capture.status.owner.s, "goose_first_person_editor");
      return closef(e, "Editor input refused: ", tostr(&problem, scratch));
    }
    memset(&a, 0, sizeof a); a.flag = true;
    plain_input(e, TFP_ED_I_SET_FOCUS, "set_focus", &a, &r);
    if (!is_true(&r.a)) return closef(e, "Editor cursor refused: ", tostr(&r.b, scratch));
    plain(e, TFP_ED_A_CREATE_VIEW, NULL, &r);
    bool table = r.a.kind == TFP_ED_TABLE;
    e->view = table; e->view_draw = table && r.view.has_draw; e->view_refresh = table && r.view.has_refresh_font;
    if (!table || !r.view.has_draw || !r.view.has_release) {
      if (!table || !r.view.has_release) e->view = false;
      return closef(e, "Editor overlay unavailable: ", tostr_or(&r.b, "Unsupported view", scratch));
    }
    if (e->view_refresh) plain(e, TFP_ED_V_REFRESH_FONT, NULL, &r);
    if (e->hardened) {   /* not in retail: the support hand's offset for this weapon and action, shown as the draft from here */
      look(e, &l);
      TfpEdPlace hand;
      if (l.support_hand && hand_fetch(e, &hand)) {
        e->hand_ok = true; e->hand_mode = false; e->hand_draft = e->hand_original = hand;
        hand_show(e, &hand);
      }
    }
    e->phase = ACTIVE;
    report(e, "Drag to place arms and weapon; save to keep changes");
    return ok();
  }
  look(e, &l);
  if (l.has_target) {
    plain(e, TFP_ED_S_TARGET, NULL, &r);
    if (!same(&r.a, &e->weapon_key) || !same(&r.b, &e->weapon_owner)) {
      e->placement_owned = false;
      return close_editor(e, "Weapon changed; unsaved placement cancelled", false);
    }
  }
  if (!controller_running(e)) return close_editor(e, "Native camera stopped; unsaved placement cancelled", false);
  look(e, &l);
  if (l.provider_input != e->input) return close_editor(e, "MCM input provider changed; unsaved placement cancelled", false);
  plain(e, TFP_ED_A_IS_OPEN, NULL, &r);
  if (r.a.kind != TFP_ED_FALSE) return close_editor(e, "MCM opened; unsaved placement cancelled", false);
  plain(e, TFP_ED_I_FOCUSED, NULL, &r);
  if (!is_true(&r.a)) {
    if (!e->hardened) return close_editor(e, "Game focus lost; unsaved placement cancelled", false);
    /* 0.7.2: paused, not cancelled. Nothing is read until the focus is back and every key and button has been let go. */
    if (!e->paused) report(e, "Game focus lost: editing paused; your edits are kept");
    e->paused = true; e->ready = false; e->armed = -1; e->changing = false;
    e->drag.has = false; e->has_rotation_drag = false; e->has_middle_drag = false;
  } else if (e->paused) {
    e->paused = false;
    report(e, "Focus is back: let go of the keys and buttons to go on editing");
  }
  TfpEdReply sample;
  plain(e, TFP_ED_I_SAMPLE, NULL, &sample);
  if (sample.a.kind != TFP_ED_TABLE) return closef(e, "Editor input lost: ", tostr_or(&sample.b, "Ownership changed", scratch));
  double sx = sample.sample.x, sy = sample.sample.y;
  memset(&a, 0, sizeof a); memset(&r, 0, sizeof r);
  bool resolved = e->host.call(e->host.user, TFP_ED_A_RESOLUTION, &a, &r);
  double w = NAN, h = NAN;
  if (resolved) { w = r.a.kind == TFP_ED_NUMBER ? r.a.n : NAN; h = r.b.kind == TFP_ED_NUMBER ? r.b.n : NAN; }
  if (!finite_number(w) || !finite_number(h) || w < 1 || h < 1) return close_editor(e, "Editor resolution unavailable", false);
  if (e->paused) return redraw(e, w, h);
  look(e, &l);
  bool right = !l.rotation_false && down(e, 2);
  look(e, &l);
  bool middle = !l.rotation_false && down(e, 4);
  bool click = sample.sample.click, enter = down(e, 13), escape = down(e, 27);
  /* 0.7.2: Shift fine, Ctrl coarse, Ctrl+Z undo (retail asks for Shift later, and for nothing else) */
  bool shift = false, ctrl = false, undo_keys = false;
  if (e->hardened) { shift = down(e, 16); ctrl = down(e, 17); undo_keys = ctrl && down(e, 90); }
  if (!e->ready) {
    e->ready = !click && !right && !middle && !enter && !escape;
    if (e->hardened) {   /* also the arrows and Ctrl+Z: nothing held over from before the pause (or the opening) acts */
      static const int HELD[] = {37, 38, 39, 40};
      for (size_t i = 0; i < sizeof HELD / sizeof *HELD && e->ready; i++) e->ready = !down(e, HELD[i]);
      e->ready = e->ready && !undo_keys;
      e->undo_held = undo_keys;
    }
    e->right_held = right; e->middle_held = middle;
    e->click_held = click; e->enter_held = enter; e->escape_held = escape;
  } else {
    bool click_edge = click && !e->click_held, enter_edge = enter && !e->enter_held, escape_edge = escape && !e->escape_held;
    const bool undo_edge = undo_keys && !e->undo_held;
    e->click_held = click; e->enter_held = enter; e->escape_held = escape; e->undo_held = undo_keys;
    bool stepped = false;   /* this frame's change is a step of its own (a button, Ctrl+Z): not an edit to record */
    if (e->hardened && e->armed >= 0 && e->clock > e->armed_until) {
      e->armed = -1;
      report(e, "Not confirmed in time: nothing was changed");
    }
    if (escape_edge) {
      if (!e->hardened) return close_editor(e, "Placement cancelled", false);
      if (e->armed == B_CANCEL || (e->armed < 0 && !edits_to_drop(e))) return close_editor(e, "Placement cancelled", false);
      if (e->armed >= 0) { e->armed = -1; report(e, "Confirmation cancelled: nothing was changed"); }
      else arm(e, B_CANCEL, "Unsaved edits: press Esc or Cancel again to discard them, Enter saves them");
      return redraw(e, w, h);
    }
    if (enter_edge) { tfp_editor_finish(e, false); return answer(e->phase != CLOSING); }
    TfpEdPlace next = copy(&e->draft);
    TfpEdPlace hand_next = e->hand_draft;   /* not in retail: the support hand's draft (hand_ok only) */
    if (undo_edge) { e->armed = -1; stepped = undo_step(e, &next, &hand_next) || stepped; }
    if (click_edge) {
      int hit = button_at(e, sx, sy);
      const int was = e->armed;
      const bool confirmed = e->hardened && hit >= 0 && hit == was;
      if (e->hardened && hit != was) e->armed = -1;
      if (confirmed) e->armed = -1;
      if (hit == B_SAVE) { tfp_editor_finish(e, false); return answer(e->phase != CLOSING); }
      else if (hit == B_SAVE_ALL) {
        if (e->hardened && !confirmed) { arm(e, B_SAVE_ALL, "Save all replaces this action's placement on every weapon. Press again to confirm"); return redraw(e, w, h); }
        if (e->hardened && !snapshot(e, "save-all", NULL, "nothing was saved")) return redraw(e, w, h);
        tfp_editor_finish(e, true); return answer(e->phase != CLOSING);
      }
      else if (hit == B_CANCEL) {
        if (e->hardened && !confirmed && edits_to_drop(e)) { arm(e, B_CANCEL, "Unsaved edits: press Cancel or Esc again to discard them, Enter saves them"); return redraw(e, w, h); }
        return close_editor(e, "Placement cancelled", false);
      }
      else if (hit == B_NEXT || hit == B_PREVIOUS) {
        if (e->hardened) push_undo(e, "the action switch", false, 0), stepped = true;
        int index = e->action_index - 1 + (hit == B_NEXT ? 1 : -1);
        e->action_index = ((index % e->nactions) + e->nactions) % e->nactions + 1;
        memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
        plain(e, TFP_ED_S_GET_ACTION, &a, &r);
        next = valid(r.a.kind == TFP_ED_TABLE, &r.place) ? copy(&r.place) : baseline_place();
        if (e->hand_ok) { TfpEdPlace hand; if (hand_fetch(e, &hand)) hand_next = e->hand_original = hand; }
        char line[200];
        snprintf(line, sizeof line, e->hardened ? "Editing %s; the edits of the other action are not saved (Ctrl+Z goes back)"
                                                : "Editing %s; switching actions discards unsaved edits", e->action_label[e->action_index - 1]);
        report(e, line);
        e->drag.has = false; e->has_rotation_drag = false;
      } else if (hit == B_RESET_ALL) {
        double token = 0;
        char backup[200] = "";
        if (e->hardened) {
          if (!confirmed) { arm(e, B_RESET_ALL, "Reset all deletes every saved placement of every weapon. Press again to confirm"); return redraw(e, w, h); }
          if (!snapshot(e, "reset-all", &token, "nothing was reset")) return redraw(e, w, h);
          set_text(backup, sizeof backup, e->label);
        }
        plain(e, TFP_ED_S_RESET_ALL, NULL, &r);
        if (!truthy(&r.a)) { report(e, tostr_or(&r.b, "Reset all refused", scratch)); return ok(); }
        if (e->hardened) push_undo(e, "Reset all", true, token), stepped = true;
        e->saved_state = -1;
        memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
        plain(e, TFP_ED_S_GET_ACTION, &a, &r);
        if (!valid(r.a.kind == TFP_ED_TABLE, &r.place)) return close_editor(e, "Reset value unavailable", false);
        e->original = copy(&r.place); e->has_original = true; next = copy(&r.place);
        if (e->hand_ok) { TfpEdPlace hand; if (hand_fetch(e, &hand)) hand_next = e->hand_original = hand; }
        if (e->hardened) {
          char line[400];
          snprintf(line, sizeof line, "All saved placements reset (backup %.200s). Ctrl+Z undoes it", backup);
          report(e, line);
        } else report(e, "All saved placements in this editor reset");
      } else if (hit == B_RESET) {
        if (e->hardened && !confirmed) {
          arm(e, B_RESET, e->hand_mode ? "Reset previews no offset for the support hand. Press again to confirm"
                                       : "Reset previews the default placement. Press again to confirm");
          return redraw(e, w, h);
        }
        if (e->hardened) push_undo(e, "the reset", false, 0), stepped = true;
        if (e->hand_mode) {   /* not in retail: the hand back where the game and the grip put it; the weapon untouched */
          hand_next = zero_place();
          report(e, "No support-hand offset previewed; save to keep it, Ctrl+Z undoes it");
        } else {
          bool table = false;
          TfpEdPlace baseline; memset(&baseline, 0, sizeof baseline);
          look(e, &l);
          if (l.baseline == 2) {
            memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
            plain(e, TFP_ED_S_BASELINE, &a, &r);
            table = r.a.kind == TFP_ED_TABLE; baseline = r.place;
          } else if (l.baseline == 1) { table = true; baseline = l.baseline_place; }
          if (valid(table, &baseline)) next = copy(&baseline);
          else if (!strcmp(action(e), "ads")) { memset(&next, 0, sizeof next); next.has[0] = next.has[1] = next.has[2] = true; }
          else next = baseline_place();
          report(e, e->hardened ? "Default placement previewed; save to keep it, Ctrl+Z undoes it" : "Default placement previewed; save to keep it");
        }
      } else if (hit == B_UNDO) {
        stepped = undo_step(e, &next, &hand_next) || stepped;
      } else if (hit == B_HAND) {   /* not in retail: what the mouse moves, the weapon or the support hand */
        push_undo(e, "the target switch", false, 0), stepped = true;
        e->undo[e->nundo - 1].mode_only = true;   /* a step to undo, not an edit to ask about on Esc */
        e->hand_mode = !e->hand_mode;
        e->drag.has = false; e->has_rotation_drag = false; e->has_middle_drag = false;
        look(e, &l);
        report(e, !e->hand_mode ? "Editing the weapon's placement; the hand's draft is kept and saved with it"
                  : l.support_hand_inert ? "Editing the support hand; " TFP_ED_HAND_INERT_TEXT " (turn it on in the menu)"
                                         : "Editing the support hand: drag, wheel and arrows move the left hand on this weapon; Save keeps both");
      } else if (hit == B_EXPORT) {
        memset(&a, 0, sizeof a); a.flag = shift; a.key = e->weapon_key;
        plain(e, TFP_ED_S_EXPORT, &a, &r);
        char line[400];
        snprintf(line, sizeof line, "%s%.199s", is_true(&r.a) ? "" : "Export failed: ",
                 r.b.kind == TFP_ED_TEXT ? r.b.s : is_true(&r.a) ? "Exported" : "the file was not written");
        report(e, line);
      } else if (hit == B_IMPORT) {
        char line[400];
        if (!confirmed) {
          plain(e, TFP_ED_S_IMPORT_PREVIEW, NULL, &r);
          if (!is_true(&r.a)) {
            snprintf(line, sizeof line, "Import: %.300s", r.b.kind == TFP_ED_TEXT ? r.b.s : "no file to import");
            report(e, line);
            return redraw(e, w, h);
          }
          snprintf(line, sizeof line, "Import %.200s? Press again to apply", r.b.kind == TFP_ED_TEXT ? r.b.s : "the file");
          arm(e, B_IMPORT, line);
          return redraw(e, w, h);
        }
        double token = 0;
        if (!snapshot(e, "import", &token, "nothing was imported")) return redraw(e, w, h);
        plain(e, TFP_ED_S_IMPORT_APPLY, NULL, &r);
        if (!is_true(&r.a)) {
          snprintf(line, sizeof line, "Import failed: %.300s", r.b.kind == TFP_ED_TEXT ? r.b.s : "the placements were not changed");
          report(e, line);
          return redraw(e, w, h);
        }
        push_undo(e, "the import", true, token), stepped = true;
        e->saved_state = -1;
        snprintf(line, sizeof line, "%.300s. Ctrl+Z undoes it", r.b.kind == TFP_ED_TEXT ? r.b.s : "Imported");
        memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
        plain(e, TFP_ED_S_GET_ACTION, &a, &r);
        if (valid(r.a.kind == TFP_ED_TABLE, &r.place)) { e->original = copy(&r.place); e->has_original = true; next = copy(&r.place); }
        if (e->hand_ok) { TfpEdPlace hand; if (hand_fetch(e, &hand)) hand_next = e->hand_original = hand; }
        report(e, line);
      } else if (hit == B_RESTORE) {   /* not in retail: undo a Save all, Reset all or import from its backup file */
        char line[400];
        if (!confirmed) {
          plain(e, TFP_ED_S_BACKUP_PREVIEW, NULL, &r);
          if (!is_true(&r.a)) {
            snprintf(line, sizeof line, "Restore backup: %.300s", r.b.kind == TFP_ED_TEXT ? r.b.s : "no backup to restore");
            report(e, line);
            return redraw(e, w, h);
          }
          snprintf(line, sizeof line, "Restore %.200s? Press again to replace everything saved", r.b.kind == TFP_ED_TEXT ? r.b.s : "the newest backup");
          arm(e, B_RESTORE, line);
          return redraw(e, w, h);
        }
        double token = 0;
        if (!snapshot(e, "restore", &token, "nothing was restored")) return redraw(e, w, h);
        plain(e, TFP_ED_S_BACKUP_APPLY, NULL, &r);
        if (!is_true(&r.a)) {
          snprintf(line, sizeof line, "Restore failed: %.300s", r.b.kind == TFP_ED_TEXT ? r.b.s : "the placements were not changed");
          report(e, line);
          return redraw(e, w, h);
        }
        push_undo(e, "the restore", true, token), stepped = true;
        e->saved_state = -1;
        snprintf(line, sizeof line, "%.300s. Ctrl+Z undoes it", r.b.kind == TFP_ED_TEXT ? r.b.s : "Restored");
        memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
        plain(e, TFP_ED_S_GET_ACTION, &a, &r);
        if (valid(r.a.kind == TFP_ED_TABLE, &r.place)) { e->original = copy(&r.place); e->has_original = true; next = copy(&r.place); }
        if (e->hand_ok) { TfpEdPlace hand; if (hand_fetch(e, &hand)) hand_next = e->hand_original = hand; }
        report(e, line);
      } else if (hit == B_DELETE) {   /* editor-weapon-delete: this weapon's saved placement out; it follows the defaults */
        char line[640], who[224];
        weapon_label(e, who);
        if (!weapon_saved(e)) {   /* disabled: says why, asks nothing */
          snprintf(line, sizeof line, "%.200s has no saved placement to delete", who);
          report(e, line);
          return redraw(e, w, h);
        }
        if (!confirmed) {
          snprintf(line, sizeof line, "Delete %.200s's saved placement (every action and the support hand's offsets)? Press again to confirm", who);
          arm(e, B_DELETE, line);
          return redraw(e, w, h);
        }
        double token = 0;
        if (!snapshot(e, "delete", &token, "nothing was deleted")) return redraw(e, w, h);
        memset(&a, 0, sizeof a); a.key = e->weapon_key;
        plain(e, TFP_ED_S_DELETE_WEAPON, &a, &r);
        e->saved_state = -1;
        if (!is_true(&r.a)) {
          snprintf(line, sizeof line, "Delete failed for %.200s: %.200s", who, r.b.kind == TFP_ED_TEXT ? r.b.s : "the saved placement was not changed");
          report(e, line);
          return redraw(e, w, h);
        }
        push_undo(e, "the delete", true, token), stepped = true;
        char what[200];
        set_text(what, sizeof what, r.b.kind == TFP_ED_TEXT && r.b.s[0] ? r.b.s : "every action");
        memset(&a, 0, sizeof a); a.key = e->weapon_key; a.text = action(e);
        plain(e, TFP_ED_S_GET_ACTION, &a, &r);
        if (valid(r.a.kind == TFP_ED_TABLE, &r.place)) { e->original = copy(&r.place); e->has_original = true; next = copy(&r.place); }
        if (e->hand_ok) { TfpEdPlace hand; if (hand_fetch(e, &hand)) hand_next = e->hand_original = hand; }
        snprintf(line, sizeof line, "Deleted %.200s's saved placement (%.200s); the default is shown. Ctrl+Z undoes it", who, what);
        report(e, line);
      } else if (!e->panel.has || !inside(sx, sy, &e->panel)) {
        if (finite_number(sx) && finite_number(sy)) e->drag = (Rect){true, sx, sy, 0, 0};
      }
    }
    if (right && !middle && !e->right_held && !click && finite_number(sx) && finite_number(sy) && (!e->panel.has || !inside(sx, sy, &e->panel))) {
      e->has_rotation_drag = true; e->rotation_x = sx; e->rotation_y = sy; e->drag.has = false;
    }
    e->right_held = right;
    if (middle && !e->middle_held && !right && !click && finite_number(sx) && finite_number(sy) && (!e->panel.has || !inside(sx, sy, &e->panel))) {
      e->has_middle_drag = true; e->middle_x = sx; e->drag.has = false; e->has_rotation_drag = false;
    }
    e->middle_held = middle;
    double fine = e->hardened ? (shift ? .1 : ctrl ? 4 : 1) : down(e, 16) ? .1 : 1;
    /* Not in retail: in the support hand's mode the same input moves the hand's draft instead, a quarter as far (a
     * wheel notch 2.5 mm) and turning half as fast, within its own limits (src/support_hand.h). Retail: edit is &next. */
    const bool hand = e->hand_ok && e->hand_mode;
    TfpEdPlace *const edit = hand ? &hand_next : &next;
    const double move_scale = hand ? .25 : 1, turn_scale = hand ? .5 : 1, turn = hand ? TFP_SH_TURN_DEG : 90;
    if (middle && !right && !click && e->has_middle_drag && finite_number(sx)) {
      if (!edit->has[5]) return raise("src/first_person/placement_editor.lua:368: attempt to perform arithmetic on field 'roll' (a nil value)");
      edit->v[5] = fmax(-turn, fmin(turn, edit->v[5] + (sx - e->middle_x) / w * 180 * fine * turn_scale));
      e->middle_x = sx;
    } else if (!middle) e->has_middle_drag = false;
    if (right && !middle && e->has_rotation_drag && finite_number(sx) && finite_number(sy)) {
      if (!edit->has[3]) return raise("src/first_person/placement_editor.lua:372: attempt to perform arithmetic on field 'yaw' (a nil value)");
      edit->v[3] = fmax(-turn, fmin(turn, edit->v[3] - (sx - e->rotation_x) / w * 120 * fine * turn_scale));
      edit->v[4] = fmax(-turn, fmin(turn, edit->v[4] - (sy - e->rotation_y) / h * 90 * fine * turn_scale));
      e->rotation_x = sx; e->rotation_y = sy;
    } else if (!right) e->has_rotation_drag = false;
    if (!right && click && e->drag.has && finite_number(sx) && finite_number(sy)) {
      edit->v[0] = edit->v[0] + (sx - e->drag.x) / w * fine * move_scale;
      edit->v[2] = edit->v[2] + (sy - e->drag.y) / h * .6 * fine * move_scale;
      e->drag.x = sx; e->drag.y = sy;
    } else if (!click) e->drag.has = false;
    if (finite_number(sample.sample.wheel)) edit->v[1] = edit->v[1] + sample.sample.wheel / 120 * .01 * fine * move_scale;
    double dt = finite_number(sample.sample.dt) ? fmax(0, fmin(.1, sample.sample.dt)) : 0;
    double step = .15 * dt * fine * move_scale;
    /* Retail (:384) also bound Page Up (33) and Page Down (34) to depth. Not here (round 17): Page Up is the
     * editor's own open/close key and Page Down opens the overlay host's panel list; depth is the wheel's.
     * TFP_ED_RETAIL_PAGE_KEYS puts them back for the retail comparison only (see the switch at the top). */
    static const struct { double key; int axis; double sign; } BINDINGS[] = {{37, 0, -1}, {39, 0, 1}, {38, 2, 1}, {40, 2, -1}
                                                                             TFP_ED_RETAIL_PAGE_BINDINGS};
    for (size_t i = 0; i < sizeof BINDINGS / sizeof BINDINGS[0]; i++)
      if (down(e, BINDINGS[i].key)) edit->v[BINDINGS[i].axis] = edit->v[BINDINGS[i].axis] + step * BINDINGS[i].sign;
    for (int i = 0; i < 3; i++) next.v[i] = clamp(next.v[i]);
    if (e->hand_ok) for (int i = 0; i < 3; i++) hand_next.v[i] = fmax(-TFP_SH_MOVE_M, fmin(TFP_SH_MOVE_M, hand_next.v[i]));
    if (e->hardened) {   /* one undo step per edit: from its first changed frame until the input rests EDIT_GAP_S */
      const bool differs = !e->has_draft || place_differs(&next, &e->draft) || (e->hand_ok && place_differs(&hand_next, &e->hand_draft));
      if (stepped) e->changing = false;
      else if (differs) {
        if (!e->changing) push_undo(e, "the edit", false, 0);
        e->changing = true; e->last_change = e->clock;
      } else if (e->changing && !click && !right && !middle && e->clock - e->last_change > EDIT_GAP_S) e->changing = false;
    }
    TfpEdValue problem = nil();
    if (!apply(e, &next, &problem)) return closef(e, "Placement update failed: ", tostr(&problem, scratch));
    if (e->hand_ok && place_differs(&hand_next, &e->hand_draft)) { e->hand_draft = hand_next; hand_show(e, &hand_next); }
  }
  TfpEdValue why = nil();
  if (!draw(e, w, h, &why)) return closef(e, "Editor overlay failed: ", tostr(&why, scratch));
  return ok();
}
