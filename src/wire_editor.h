/* The placement editor's binder (TfpWire.ext[TFP_WIRE_EXT_EDITOR]): src/placement_editor.c behind the
 * runtime's seven editor_* host pointers.
 *
 *   the editor's controller  ->  the runtime's own pc_* entries (runtime.lua:739-752)
 *   the editor's store       ->  the runtime's store_* entries (runtime.lua:753-814): saved through
 *                                Actions.save, so the settings store counts a change and the file is
 *                                written once (docs/guides/POSER-AND-MENU.md)
 *   retail's MCM provider    ->  TfpEditorPlatform: the cursor, the mouse, the keys and the panel, which
 *                                src/mod_editor.c supplies from Goose Overlay Host and DBF-MCM
 *   Epic LUT                 ->  not on HellForge: never active
 *
 * No Windows here. Only the weapon mode: the eye-camera mode (retail's Shift+F8) needs the head
 * positioner, which this build leaves off. */
#ifndef TFP_WIRE_EDITOR_H
#define TFP_WIRE_EDITOR_H
#include "wire.h"
#include "placement_editor.h"
#include "editor_weapons.h"

typedef struct TfpEditorSample {
  bool click;              /* the left button is down */
  double x, y;             /* retail's units: pixels, origin bottom left, y up; NAN: not known yet */
  double wheel;            /* 120 a notch, + away from the user, since the last sample */
  double dt;               /* seconds since the last sample */
} TfpEditorSample;
typedef struct TfpEditorPlatform {
  void *user;
  bool (*available)(void *user);             /* the overlay host is there and took the panel */
  bool (*menu_close)(void *user);            /* DBF-MCM closed (or absent) */
  bool (*menu_is_open)(void *user);
  bool (*capture_busy)(void *user);          /* another frontend holds the game's input */
  bool (*acquire)(void *user);               /* take the cursor: the panel opens */
  bool (*release)(void *user);
  bool (*focused)(void *user);               /* the game window is in the foreground */
  bool (*sample)(void *user, TfpEditorSample *out);
  bool (*down)(void *user, int virtual_key); /* 2 and 4 are the right and middle mouse buttons, as in retail */
  bool (*resolution)(void *user, double *width, double *height);
  void (*draw)(void *user, const TfpEdCommand *commands, int count);
  /* stingray.Window.mouse_focus() and show_cursor(); false: the functions could not be asked. */
  bool (*window)(void *user, bool *mouse_focus, bool *show_cursor);
  /* Round 53 (src/editor_weapons.h): the weapons with a saved placement, sorted, the one in your hands first; handed
   * over at the editor's first drawn frame and again after "Reset all"; NULL, 0 when the editor stops drawing.
   * NULL: the platform shows no list. */
  void (*weapons)(void *user, const TfpEwWeapon *list, int count);
  /* 0.7.2 (editor hardening): files in the mod's user folder, the one settings.json is saved in, for Export, Import and
   * the backups taken before Reset all, Save all, an import and a restore. NULL: the editor has no export, import or backup (and so
   * refuses Reset all, Save all and Import). Folders are relative to the user folder, a backslash between names.
   * file_create: a new file <folder>\<prefix>-<local date and time>.json (another suffix when that name is taken: a file is
   * never written over), the folder made when needed; *made: its name relative to the user folder. false: `why`.
   * file_newest: the bytes (at most `size`) of the newest *.json directly in <folder> and its name relative to the user
   * folder. 0: no such file or it could not be read (`why`). */
  bool (*file_create)(void *user, const char *folder, const char *prefix, const char *text, size_t length, char *made, size_t made_size,
                      char *why, size_t why_size);
  size_t (*file_newest)(void *user, const char *folder, char *name, size_t name_size, char *text, size_t size, char *why, size_t why_size);
} TfpEditorPlatform;
/* Where the placement files go, relative to the user folder (docs/guides/POSER-AND-MENU.md "Export and import"). */
#define TFP_EDITOR_EXPORTS "placements"
#define TFP_EDITOR_BACKUPS "placements\\backups"

/* After the settings binder, before the runtime's on_enable. false: out of memory. */
bool tfp_wire_editor_bind(TfpWire *w, const TfpEditorPlatform *platform);
void tfp_wire_editor_unbind(TfpWire *w);
/* The menu's "Edit arms and weapon placement" button and the editor key (menu.lua:112-115): cancel when
 * open, else open for the weapon. NULL: done; otherwise why not (valid until the next call). */
const char *tfp_wire_editor_toggle(TfpWire *w);
bool tfp_wire_editor_active(const TfpWire *w);       /* open, opening or closing */
bool tfp_wire_editor_holds_draft(const TfpWire *w);  /* an edit that is neither saved nor put back */
const char *tfp_wire_editor_status(const TfpWire *w);
/* Round 53: the list the editor's panel shows (src/editor_weapons.h): every key of the settings' action_placements that
 * holds an action, and of the older weapon_placements, named and put in its category by the catalogue (a key it does
 * not know: the key itself, Other; "__all": "All weapons (shared)", Other), plus the weapon in your hands (held; NULL:
 * none) when it has none saved. Sorted (tfp_ew_sort). Returns how many; 0 when the settings are not bound. */
int tfp_wire_editor_weapon_list(TfpWire *w, const char *held, TfpEwWeapon *out, int capacity);
/* The bound editor, for the motion runtime (src/editor_motion.h): it draws the editor's yaw, pitch and roll.
 * NULL: none is bound yet. */
const TfpEditor *tfp_wire_editor_of(const TfpWire *w);
/* The support hand's offset to draw now (src/support_hand.h): the editor's preview while it is open with one, else what
 * is saved for the weapon in the hands (w->ops.placement_weapon_key) and `action`. *source (may be NULL): "editor", or
 * tfp_sh_resolve's. false: the settings are not bound (out: zero). */
bool tfp_wire_support_hand(TfpWire *w, TfpAct action, double out[6], const char **source);
/* The editor's host call as the editor makes it, for tests/wire_feel_test.c: the 0.7.2 export, import, backups and their
 * undo through the real settings store with no game. false: not bound, or the call raised (reply->a: the text). */
bool tfp_wire_editor_call(TfpWire *w, TfpEdCall which, const TfpEdArgs *args, TfpEdReply *reply);
/* What the binder tells the editor (its look), for tests/wire_feel_test.c. false: not bound. */
bool tfp_wire_editor_look(TfpWire *w, TfpEdLook *look);
#endif
