/* The saved settings of the first-person mode: what retail's `mod.config` and `mod.set` answer
 * (src/first_person.lua:12-24 of the kit at 0.5.41-smooth.66, commit 1d0d453), plus the values of
 * the first-person menu controls that retail reads through the menu framework's `handle.get`
 * (menu.lua:144-242). Loaded from the text of `settings.json`, which tools/convert_settings.py
 * makes from a retail settings snapshot at build time.
 *
 * No Windows, no game, no dependency: the JSON reader is in tfp_settings.c. A missing or invalid
 * text leaves retail's defaults. Writes go to memory only; tfp_settings_write gives the same JSON
 * shape back, and src/wire_settings.c hands it to whoever keeps the file.
 *
 * A saved table is a TfpSettingsValue the store made and owns. A value never changes once made: a
 * write swaps the field's pointer and the old value stays readable until tfp_settings_free, as a
 * Lua table someone still holds would (runtime.lua:806-810 keeps the old tables to put them back).
 * (src/settings.h is the older 0.5.34 store and is unrelated.) */
#ifndef TFP_SETTINGS_H
#define TFP_SETTINGS_H
#include "action_select.h"
#include "motion_math.h"

enum { TFP_SETTINGS_ID = 32,     /* a key's text with its NUL */
       TFP_SETTINGS_ROWS = 256,  /* most rows of one saved table */
       TFP_SETTINGS_MAX = 1 << 20, /* most bytes of settings.json */
       /* most bytes of support_hand.json: the loader's and the writer's limit and src/mod_view.c's read buffer, one number */
       TFP_SETTINGS_HAND_MAX = 1 << 20 };

typedef enum TfpSettingsKind {
  TFP_SETTINGS_BOOL, TFP_SETTINGS_NUMBER,
  TFP_SETTINGS_PLACEMENT,   /* {x, y, z, yaw, pitch, roll}, each there or not */
  TFP_SETTINGS_PLACEMENTS,  /* key -> placement */
  TFP_SETTINGS_PROFILES,    /* key -> action -> placement */
  TFP_SETTINGS_MAPPING,     /* resource -> 'l1:l3' -> action name */
  TFP_SETTINGS_MARKERS,     /* key -> true */
  TFP_SETTINGS_NEAR         /* key -> {hip_cm, aim_cm} */
} TfpSettingsKind;

typedef struct TfpSettingsNear { bool has_hip, has_aim; double hip_cm, aim_cm; } TfpSettingsNear;
typedef struct TfpSettingsValue {
  TfpSettingsKind kind;
  struct TfpSettingsValue *next;     /* the store's list of everything it made */
  bool boolean;
  double number;
  TfpActionPlacement placement;
  size_t count;                      /* rows of a table kind */
  char (*ids)[TFP_SETTINGS_ID];      /* PLACEMENTS, PROFILES, MARKERS, NEAR: the row keys, sorted */
  TfpActionLegacy *placements;       /* PLACEMENTS: `id` points into ids */
  TfpActionProfile *profiles;        /* PROFILES: likewise */
  TfpSettingsNear *near_clip;        /* NEAR */
  TfpActionMapRow *rows;             /* MAPPING: count rows; their three texts live in `texts` */
  char *texts;
  TfpActionMapping mapping;          /* MAPPING: {rows, count}, as tfp_action_select takes it */
} TfpSettingsValue;

/* config.first_person: X(name, kind, retail default). Defaults: src/first_person.lua:9-11. The three
 * without one are nil until saved (aim_markers.lua:134-143, action_placement.lua:98, menu.lua:138-143).
 * grab_offset / grab_offsets are in saved files but no file of retail 1d0d453 reads them. */
#define TFP_SETTINGS_FIELDS(X) \
  X(placement, PLACEMENT, 1) X(motion_enabled, BOOL, 1) X(motion_scale, NUMBER, 1) X(weapon_placements, PLACEMENTS, 1) \
  X(action_placements, PROFILES, 1) X(action_state_mapping, MAPPING, 1) X(fird_head_camera, PLACEMENT, 1) \
  X(camera_kick_enabled, BOOL, 1) X(aim_markers, MARKERS, 1) X(show_aim_markers, BOOL, 0) \
  X(family_placement_defaults, BOOL, 0) X(near_clip_profiles, NEAR, 0) X(grab_offset, PLACEMENT, 0) X(grab_offsets, PLACEMENTS, 0)
typedef enum TfpSettingsField {
#define TFP_SETTINGS_FIELD_ID(name, kind, has_default) TFP_SET_##name,
  TFP_SETTINGS_FIELDS(TFP_SETTINGS_FIELD_ID)
#undef TFP_SETTINGS_FIELD_ID
  TFP_SET_COUNT
} TfpSettingsField;

/* The first-person menu controls whose value retail reads: X(id, 1 Boolean / 0 number, registered default)
 * (menu.lua:21-27, 343-418). A control nobody touched reads as its default (src/first_person.lua:58-61). */
#define TFP_SETTINGS_MENU(X) \
  X(true_native_ads, 1, 0) X(show_torso, 1, 0) X(fird_person_arms, 1, 1) X(motion_enabled, 1, 1) X(motion_bob_enabled, 1, 1) \
  X(motion_sway_enabled, 1, 1) X(motion_sprint_enabled, 1, 1) X(near_clip_aim, 1, 0) X(ads_mode, 0, 1) X(motion_preset, 0, 1) \
  X(motion_strength, 0, 100) X(near_clip_cm, 0, 15) X(weapon_near_hip_cm, 0, 15) X(weapon_near_aim_cm, 0, 5) \
  X(weapon_bob_strength, 0, 100) X(weapon_bob_speed, 0, 100) X(weapon_sway_strength, 0, 100) X(weapon_sway_speed, 0, 100) \
  X(sprint_motion_strength, 0, 100) X(editor_key, 0, 119) X(toggle_key, 0, 122)
typedef enum TfpSettingsMenuId {
#define TFP_SETTINGS_MENU_ID(name, is_bool, value) TFP_MENU_##name,
  TFP_SETTINGS_MENU(TFP_SETTINGS_MENU_ID)
#undef TFP_SETTINGS_MENU_ID
  TFP_MENU_COUNT
} TfpSettingsMenuId;
typedef struct TfpSettingsMenuValue { bool is_bool, boolean; double number; } TfpSettingsMenuValue;

/* The locked view's options (docs/design/specs/2026-11-22-locked-view-design.md), which retail does not have:
 * X(id, 1 Boolean / 0 number, default, least, most, step). The two strengths and camera_damping are percentages
 * (camera_damping: src/camera_damp.h; a file from before it was an option reads as its default). bodycam is the
 * camera style (src/camera_damp.h TfpCameraStyle): off is the Stable camera, and a file from before it was an option
 * reads as off. They are stored
 * in their own file, locked_view.json beside settings.json (tfp_settings_write_locked / tfp_settings_load_locked):
 * 0.6.0-feel.19 and older refuse a settings.json with a member they do not know, and their saver then writes
 * their defaults over it. 0.6.0-feel.20 to feel.24 kept them under "locked_view" in settings.json; that member is
 * still read (src/wire_settings.h converts such a file once). No file: the defaults. The store only
 * holds them: what they do is the camera's and the arm rig's business (the getters are in src/wire_settings.h).
 * animated_arms, put_away and smooth_eye switch a feature live (src/wire_options.h); one_handed_pistols sets nothing. */
#define TFP_SETTINGS_LOCKED(X) \
  X(camera_lock, 1, 1, 0, 1, 1) X(fov_lock, 1, 1, 0, 1, 1) X(fov_degrees, 0, 80, 50, 120, 1) X(fov_zoom_when_aiming, 1, 1, 0, 1, 1) \
  X(bodycam, 1, 0, 0, 1, 1) X(kick_strength, 0, 35, 0, 100, 5) X(kick_max_degrees, 0, 8, 0, 20, 1) X(thrown_kick_strength, 0, 70, 0, 100, 5) \
  X(camera_damping, 0, 60, 0, 100, 5) X(animated_arms, 1, 1, 0, 1, 1) X(one_handed_pistols, 1, 1, 0, 1, 1) X(put_away, 1, 1, 0, 1, 1) X(smooth_eye, 1, 1, 0, 1, 1) \
  X(fov_aim, 0, 1, 1, 3, 1) X(fov_aim_degrees, 0, 50, 20, 90, 1) X(ads_sight_cm, 0, 0, 0, 30, 1) X(see_through_cockpit, 1, 1, 0, 1, 1) \
  X(cockpit_frame, 1, 1, 0, 1, 1) X(cockpit_frame_opacity, 0, 90, 20, 100, 5) \
  X(foregrip_thumb_wrapped, 1, 0, 0, 1, 1) X(ads_transition_ms, 0, 180, 0, 300, 10) \
  X(idle_sway_strength, 0, 100, 0, 200, 5) X(weapon_cant_strength, 0, 100, 0, 200, 5) X(landing_dip_strength, 0, 100, 0, 200, 5) \
  X(optic_zoom, 1, 1, 0, 1, 1)
/* Round 77 (src/fov_lock.h tfp_fov_optic_magnifies): optic_zoom is "Scopes: the game's zoom": on, the default, a
 * magnifying optic in full aim shows the game's zoom whatever fov_aim says; off, fov_aim decides for scopes too (as
 * before). A file from before it reads as on. */
/* Round 60 (src/motion_math.h TFP_MOTION_FEEL): the motion feel's three strengths in percent, shown on the "Bob and sway"
 * page: the idle sway, the weapon cant and the landing dip. 0 turns one off; 100, the default, is the tuned amount, so a
 * file from before them reads as all three on. tfp_settings_motion_feel hands them to the motion model. */
/* Round 42b: foregrip_thumb_wrapped is "Foregrip thumb" (src/grip_fingers.h): off, the default, is Straight (the thumb
 * laid up along a vertical grip); on is Wrapped (round it, as before the option). A file from before reads as off. */
/* Round 20 (docs/design/specs/2026-11-22-locked-view-design.md "Round 20"): fov_aim is "Aim field of view", 1 the game's
 * zoom, 2 your locked view, 3 the chosen fov_aim_degrees. It took the place of the toggle fov_zoom_when_aiming, which
 * is still stored and kept in step (on exactly when fov_aim is 1) so a build before this one reads the nearest answer;
 * a file that names the toggle and not fov_aim (feel.51 and before) reads as 1 or 2. ads_sight_cm: how far from the eye
 * full aim seats the sight the game sets the near clip to (src/ads_seat.h); 0 leaves the game's own seat. Default 0 (round 20c):
 * off, the game's own seat as on feel.51, until a game run shows how the game moves its sight between zoom levels
 * (docs/design/specs/2026-11-22-locked-view-design.md "Round 20c"). */
/* Round 45 (src/cockpit_frame.h): cockpit_frame draws a cockpit frame over the see-through seat (needs see_through_cockpit);
 * cockpit_frame_opacity is its opacity in percent. */
/* Round 42 (aim-in time): ads_transition_ms is how long the shared transition clock (src/transition.h) takes to bring the
 * view into aim once the game enters it (ADS_ENTER only; aim-out keeps 180). Default 180, the clock's own time before this
 * round, so a file without it is the view of feel.59, frame for frame. 0: in one frame. The game's own wait between the aim
 * button and full aim (about 0.4 s in the logs) is the game's and is not changed. Not in retail. */
/* "holster_animation" (an option until 0.6.0-feel.23 that did nothing) is read as put_away when the file has no
 * put_away of its own, and is never written: the next save holds put_away only. */
#define TFP_SETTINGS_LOCKED_OLD_PUT_AWAY "holster_animation"
typedef enum TfpSettingsLockedId {
#define TFP_SETTINGS_LOCKED_ID(name, is_bool, value, least, most, step) TFP_LOCKED_##name,
  TFP_SETTINGS_LOCKED(TFP_SETTINGS_LOCKED_ID)
#undef TFP_SETTINGS_LOCKED_ID
  TFP_LOCKED_COUNT
} TfpSettingsLockedId;
typedef struct TfpSettingsLockedInfo { const char *name; bool is_bool; double value, min, max, step; } TfpSettingsLockedInfo;

typedef struct TfpSettings {
  const TfpSettingsValue *field[TFP_SET_COUNT]; /* NULL: nil */
  TfpSettingsMenuValue menu[TFP_MENU_COUNT];
  TfpSettingsValue *made;                       /* everything the store made, newest first */
  bool from_file;                               /* the last load took a text (false: defaults) */
  uint64_t writes;                              /* tfp_settings_set calls that changed a field */
  uint64_t menu_writes;                         /* tfp_settings_set_menu calls that changed a control's value */
  TfpSettingsMenuValue locked[TFP_LOCKED_COUNT];
  uint64_t locked_writes;                       /* tfp_settings_set_locked calls that changed an option */
  bool locked_in_settings;                      /* the settings.json last loaded had a "locked_view" member (feel.20 to feel.24) */
  uint32_t locked_named;                        /* bit per TfpSettingsLockedId: the option that member named and gave a value this build took */
  char locked_skipped[160];                     /* what the last load of either file skipped in the locked view's options; "": nothing */
  /* locked_view.json's "taken_from_settings" member: the options settings.json's own "locked_view" member named, with
   * the values they had when locked_view.json was written from it and settings.json could not yet be written without
   * it. tfp_settings_load_locked reads it (locked_taken: the file had one), tfp_settings_write_locked writes it while
   * locked_taken is set. Whoever owns the store decides when (src/wire_settings.c). */
  bool locked_taken;
  uint32_t locked_taken_named;                  /* bit per TfpSettingsLockedId */
  TfpSettingsMenuValue locked_taken_values[TFP_LOCKED_COUNT];
  /* The support hand's offsets (src/support_hand.h), their own file support_hand.json beside settings.json: never in
   * settings.json, which every build up to 0.7.2 refuses whole for a member it does not know. hand: key -> action ->
   * offset, a PROFILES value the store made (NULL: none saved); hand_writes counts the changes, as `writes` does;
   * hand_skipped: what the last load of that file skipped (a later build's members or actions); "": nothing. */
  const TfpSettingsValue *hand;
  uint64_t hand_writes;
  char hand_skipped[160];
} TfpSettings;

const char *tfp_settings_field_name(TfpSettingsField field);
TfpSettingsKind tfp_settings_field_kind(TfpSettingsField field);
int tfp_settings_field(const char *name);          /* -1: not a key of this store */
const char *tfp_settings_menu_name(TfpSettingsMenuId id);
int tfp_settings_menu(const char *name);           /* -1 */
const TfpSettingsLockedInfo *tfp_settings_locked_info(TfpSettingsLockedId id); /* NULL: not an option */
int tfp_settings_locked(const char *name);         /* -1 */

/* Retail's defaults into *s. *s must be zeroed or freed. false: out of memory (nothing is kept). */
bool tfp_settings_defaults(TfpSettings *s);
/* The text of settings.json. true: loaded; a key of first_person the text does not name is nil, as in
 * a saved table that lacks it (retail lays no defaults under a saved table when reading it). false:
 * `why` says what was wrong (a line of text) and *s holds retail's defaults. json NULL or n 0: "no settings file". *s must be zeroed or freed. */
bool tfp_settings_load(TfpSettings *s, const char *json, size_t n, char *why, size_t why_size);
void tfp_settings_free(TfpSettings *s);
/* The text of locked_view.json, {"format": 1, "locked_view": {option: value, ...}}, over what *s holds (a loaded
 * store or the defaults). A "taken_from_settings" object beside it is read into s->locked_taken* (see there; what it
 * holds that this build cannot read is skipped without a note, and it changes no option). An option the text does not name keeps its value; a name this build does not know is
 * skipped (s->locked_skipped lists them), and so is a member beside "locked_view" that this build does not know. false: `why` says what was wrong (not JSON, no "locked_view" object, a
 * known option of the wrong type) and no option changed. settings.json's own "locked_view" member is read with the
 * same rules, except that nothing in it refuses settings.json: a wrong type is skipped as well. */
bool tfp_settings_load_locked(TfpSettings *s, const char *json, size_t n, char *why, size_t why_size);
/* The locked view's options as locked_view.json text; lengths as tfp_settings_write. */
size_t tfp_settings_write_locked(const TfpSettings *s, char *out, size_t size);
/* The store as settings.json text (sorted keys), without the locked view's options: its top-level members are
 * "first_person", "format" and "menu", which every build since 0.6.0-feel.1 reads. Returns the length without the NUL; when that is
 * >= size the text was cut. out may be NULL with size 0 to measure. */
size_t tfp_settings_write(const TfpSettings *s, char *out, size_t size);

/* ---- values: made by the store, owned by it, never changed. NULL: out of memory, or a row count
 * above TFP_SETTINGS_ROWS, or a key that does not fit TFP_SETTINGS_ID. Rows are copied and sorted by key. */
const TfpSettingsValue *tfp_settings_new_bool(TfpSettings *s, bool value);
const TfpSettingsValue *tfp_settings_new_number(TfpSettings *s, double value);
const TfpSettingsValue *tfp_settings_new_placement(TfpSettings *s, const TfpActionPlacement *value);
const TfpSettingsValue *tfp_settings_new_placements(TfpSettings *s, const TfpActionLegacy *rows, size_t count);
const TfpSettingsValue *tfp_settings_new_profiles(TfpSettings *s, const TfpActionProfile *rows, size_t count);
const TfpSettingsValue *tfp_settings_new_mapping(TfpSettings *s, const TfpActionMapRow *rows, size_t count);
const TfpSettingsValue *tfp_settings_new_markers(TfpSettings *s, const char *const *keys, size_t count);
const TfpSettingsValue *tfp_settings_new_near(TfpSettings *s, const char *const *keys, const TfpSettingsNear *rows, size_t count);
/* An empty table of a table kind ({}), an all-absent placement for PLACEMENT. */
const TfpSettingsValue *tfp_settings_new_empty(TfpSettings *s, TfpSettingsKind kind);
/* The value at this address when the store made it, else NULL (the address is not read). */
const TfpSettingsValue *tfp_settings_owned(const TfpSettings *s, const void *address);

/* mod.set(key, value). value NULL: nil. false with a text when the value's kind is not the field's
 * (retail's table would take anything; this store cannot hold it) or the store did not make it.
 * As retail's (first_person.lua:18-21), a write also gives every other key that was nil and has a
 * default its default. */
bool tfp_settings_set(TfpSettings *s, TfpSettingsField field, const TfpSettingsValue *value, const char **why);
bool tfp_settings_set_menu(TfpSettings *s, TfpSettingsMenuId id, bool is_bool, bool boolean, double number);
/* A locked-view option. false: not an option, the wrong kind, or not a number. A number outside the option's
 * range is stored as the nearest end of it. */
bool tfp_settings_set_locked(TfpSettings *s, TfpSettingsLockedId id, bool is_bool, bool boolean, double number);

/* ---- typed reads ---- */
/* mod.config as action_placement.lua takes it: the view stays valid until the next write to one of
 * its four fields is followed by tfp_settings_free. */
void tfp_settings_action_config(const TfpSettings *s, TfpActionConfig *out);
const TfpActionMapping *tfp_settings_mapping(const TfpSettings *s); /* config.action_state_mapping; NULL: nil */
/* The row of a keyed table: its index, or -1. */
int tfp_settings_row(const TfpSettingsValue *table, const char *key);
/* A Boolean field: 1 true, 0 false, -1 nil. */
int tfp_settings_flag(const TfpSettings *s, TfpSettingsField field);
/* handle.get('<id>') of the menu: a Boolean control's value, a number control's value. */
bool tfp_settings_menu_flag(const TfpSettings *s, TfpSettingsMenuId id);
double tfp_settings_menu_number(const TfpSettings *s, TfpSettingsMenuId id);
bool tfp_settings_locked_flag(const TfpSettings *s, TfpSettingsLockedId id);
double tfp_settings_locked_number(const TfpSettings *s, TfpSettingsLockedId id);

/* menu:motion_options(defaults), menu.lua:150-169, on the stored control values. default_enabled /
 * default_scale are the runtime's defaults (runtime.lua:818), used only where retail falls back to
 * them. Every field retail's table has is written; the rest are absent. */
void tfp_settings_motion_options(const TfpSettings *s, bool default_enabled, double default_scale, TfpMotionOptions *out);
/* Round 60: the motion feel's strengths into out->feel (percent / 100, 0 .. 2); nothing else of *out is touched. */
void tfp_settings_motion_feel(const TfpSettings *s, TfpMotionOptions *out);
/* menu:near_options(), menu.lua:144-149, 172-182: the two distances in metres (0: the game's own)
 * for the weapon `key` (NULL: no current weapon). *profile: a saved clipping profile supplied them. */
void tfp_settings_near_options(const TfpSettings *s, const char *key, double *hip, double *aim, bool *profile);

/* ---- the support hand's offsets (src/support_hand.h) -------------------------------------------------------
 * support_hand.json: {"format": "true-first-person-support-hand", "version": 1, "weapons": {key: {action: offset}}}, an
 * offset being {x, y, z, yaw, pitch, roll} with all six and within TFP_SH_MOVE_M / TFP_SH_TURN_DEG. A build that does not
 * know the file never opens it, so a settings.json stays readable by every build. */
#define TFP_SETTINGS_HAND_FORMAT "true-first-person-support-hand"
/* The text of support_hand.json over *s (a loaded store or the defaults), at most TFP_SETTINGS_HAND_MAX - 1 bytes (the
 * writer's limit too); offsets are kept to 0.01 mm and 0.001 degrees. false: `why` (not JSON, another format or version, an
 * offset beyond the limits, too large) and s->hand is left as it was. An action this build does not know and a member
 * beside "format", "version" and "weapons" are skipped (s->hand_skipped). The change counter is left alone. */
bool tfp_settings_load_hand(TfpSettings *s, const char *json, size_t n, char *why, size_t why_size);
/* The offsets as support_hand.json text; lengths as tfp_settings_write. */
size_t tfp_settings_write_hand(const TfpSettings *s, char *out, size_t size);
/* One weapon's (or "__all"'s) offset for one action, kept to 0.01 mm and 0.001 degrees. value NULL: that action's offset
 * taken out (the action then follows "__all"'s, then the weapon's idle, then "__all"'s idle). "__all" with a value is Save all:
 * the action is also taken out of every weapon's own row, as the weapon's Save all does (action_select.c tfp_action_saved),
 * so every weapon reads it; a weapon's row left with nothing goes. false: `why` (a key that does not fit, an offset beyond
 * the limits, out of memory); nothing changed. A value equal to what is saved changes nothing and counts no write. */
bool tfp_settings_set_hand(TfpSettings *s, const char *key, TfpAct action, const TfpActionPlacement *value, const char **why);
/* The whole table put back (an undo of Reset all or an import; NULL: none saved). false: not a table the store made. */
bool tfp_settings_put_hand(TfpSettings *s, const TfpSettingsValue *table, const char **why);
/* The offset in force (tfp_sh_resolve over s->hand). source may be NULL. */
void tfp_settings_hand(const TfpSettings *s, const char *key, TfpAct action, double out[6], const char **source);

/* ---- one weapon's saved placement deleted (editor-weapon-delete) --------------------------------------------------
 * Whether anything is saved for the weapon `key`: an action placement (a row of action_placements holding an action), a row
 * of the older weapon_placements, or a support-hand offset. NULL or "": false. */
bool tfp_settings_weapon_saved(const TfpSettings *s, const char *key);
/* What a delete took out: the actions of the weapon's action_placements row, whether it had an older weapon_placements row,
 * and its support-hand offsets. */
typedef struct TfpSettingsDeleted { int actions; bool older; int hands; } TfpSettingsDeleted;
/* Delete this weapon's saved placement: the weapon's row of action_placements (every action, and a row that holds none), of
 * weapon_placements and of the support hand's offsets taken out, so that it follows what a weapon with nothing saved follows
 * ("__all", then the family or global placement; the hand likewise). Every other row, config.placement and every other
 * field keep their values, so each other weapon is written byte for byte as before. A table that loses no row is not
 * written; a weapon with nothing saved: true, nothing counted, nothing written. The old values stay readable (the store never
 * changes a value), so putting them back with tfp_settings_set / tfp_settings_put_hand undoes it exactly. deleted (may be
 * NULL): what went. false: `why` (a key that does not fit, out of memory) and nothing changed. */
bool tfp_settings_delete_weapon(TfpSettings *s, const char *key, TfpSettingsDeleted *deleted, const char **why);

/* ---- placement export and import (editor hardening, 0.7.2) --------------------------------------------------
 * A file of weapon placements a player can read, keep and share, apart from settings.json (whose format is unchanged):
 *
 *   {
 *    "format": "true-first-person-placements",
 *    "version": 1,
 *    "weapons": [
 *     {"key": "5fecab819f96a3e8", "name": "AR-23 Liberator", "category": "Primary",
 *      "actions": {"idle": {"pitch": 0, "roll": 0, "x": 0.15, "y": 0, "yaw": 0, "z": -0.12}, "ads": {...}},
 *      "older": {...}}                     one weapon_placements row of a build before action placements, when there is one
 *    ],
 *    "global": {...},                      config.placement: in backups only (with_global)
 *    "complete": {"actions": 2, "older": 0, "support_hand": 1, "global": true}
 *   }
 *
 * "complete" (backups only, with_global and every weapon): the file holds the whole tables, and says how many rows each
 * holds (weapons with action placements, older rows, weapons with support-hand offsets; "__all" counted as a weapon) and
 * whether there is a global, zeros and false included. Restore backup (tfp_settings_restore_backup) replaces the tables
 * with such a file, so a table the file leaves empty is emptied; the ordinary Import merges. A build before it skips the
 * member, so a backup still imports there (as a merge).
 *
 * Since the support hand (src/support_hand.h) a weapon may also hold "support_hand": {action: offset}, and a weapon with
 * only support-hand offsets is listed with "actions": {}. A build before it skips the member (it reads only "key",
 * "name", "actions" and "older" of a weapon), so its files stay importable there.
 *
 * The key is what the placements are saved under (the name and category are read by people: an import takes the key);
 * "__all" is the placement saved for all weapons. Weapons are written in the editor list's order: Primary, Secondary,
 * Support, Other, by name. */
#define TFP_SETTINGS_EXPORT_FORMAT "true-first-person-placements"
enum { TFP_SETTINGS_NAME = 64 };
/* The name and category label ("Primary", "Secondary", "Support", "Other") of a key, and the category's rank in that
 * order (0 .. 3). NULL name: the key is written as its name. */
typedef void (*TfpSettingsNamer)(void *user, const char *key, const char **name, const char **category, int *rank);
/* The placements as an export file. only_key: that weapon alone (NULL: every weapon). with_global: a backup:
 * config.placement too, and (every weapon) the "complete" record. Lengths as tfp_settings_write; *weapons (may be NULL):
 * how many weapons it holds. */
size_t tfp_settings_write_export(const TfpSettings *s, const char *only_key, bool with_global, TfpSettingsNamer namer, void *user, char *out,
                                 size_t size, int *weapons);
/* An export file read, not yet applied. */
typedef struct TfpSettingsImport {
  size_t count;                                   /* weapons */
  char ids[TFP_SETTINGS_ROWS][TFP_SETTINGS_ID];
  char names[TFP_SETTINGS_ROWS][TFP_SETTINGS_NAME]; /* the file's "name"; "": none */
  TfpActionProfile profiles[TFP_SETTINGS_ROWS];   /* id points into ids; has 0: no actions */
  bool has_older[TFP_SETTINGS_ROWS];
  TfpActionPlacement older[TFP_SETTINGS_ROWS];
  bool has_global;
  TfpActionPlacement global;
  size_t placements;                              /* action placements + older rows + global */
  TfpActionProfile hand[TFP_SETTINGS_ROWS];       /* the weapon's "support_hand" (src/support_hand.h); has 0: none */
  size_t hands;                                   /* support-hand offsets in the file */
  bool complete;                                  /* a backup with the "complete" record, checked against what was read */
} TfpSettingsImport;
/* false: `why` says what is wrong and *out holds nothing usable. Every placement must be one the editor could save
 * (finite, XYZ within 50 cm, angles within 90 degrees); a weapon named twice, an action this build does not know or a
 * member of a placement other than x, y, z, yaw, pitch, roll refuses the file. Members it does not read (name,
 * category, a later build's) are skipped. */
bool tfp_settings_read_export(const char *json, size_t n, TfpSettingsImport *out, char *why, size_t why_size);
/* (The "complete" record, when there is one, must be an object of the three counts and "global", and match what the file
 * holds; anything else refuses the file.) */
/* The file's placements into the store: each weapon's actions replace the same weapon's same actions, and the weapon's
 * other actions, and every weapon the file does not name, stay as they are. "older", "global" and "support_hand"
 * likewise. false: nothing changed (`why`: too many weapons, out of memory). *changed: how many tables were written
 * (0 .. 4: the three fields and the support hand's). */
bool tfp_settings_apply_import(TfpSettings *s, const TfpSettingsImport *in, int *changed, const char **why);
/* Restore backup: a complete backup (in->complete) replaces the four tables, action_placements, weapon_placements,
 * config.placement (the default when the backup has none) and the support hand's offsets (none when it has none), so the
 * store holds exactly what it held when the backup was written: what Save all and Reset all take out comes back, and what
 * they put in ("__all" rows) goes. false: nothing changed (`why`: not a complete backup, out of memory). *changed: how
 * many tables were written (4). */
bool tfp_settings_restore_backup(TfpSettings *s, const TfpSettingsImport *in, int *changed, const char **why);
#endif
