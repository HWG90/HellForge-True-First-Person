# The settings menu, saving, and the placement editor (0.6.0-feel.7)

Three things retail has that the first HellForge builds lacked. All three are built as of 0.6.0-feel.7 (the editor's eye-camera mode is not). The menu and saving ran in no game yet, nor has the editor: none of it has run in the game yet.

| Part | State in 0.6.0-feel.7 |
|---|---|
| Saving settings | Built. `src/wire_settings.c` (when), `src/mod_view.c` (the file) |
| Settings menu | Built. DBF-MCM when it is loaded, else the mod's own panel (round 15). `src/wire_menu.c` (the one list), `src/mod_menu.c`, `src/wire_panel.c` |
| Placement editor | Built for the weapon and arms. `src/placement_editor.c` (retail's editor), `src/wire_editor.c` (binder), `src/mod_editor.c` (the panel), `src/editor_weapons.h` (the list of saved placements, by category) |

## Saving

- **Where:** `%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson\settings.json` (placements and menu values) and `locked_view.json` beside it (the Locked view tab's options, since 0.6.0-feel.25). HellForge holds a session's mod files read-only, so the mod cannot write beside its DLL.
- **Reading:** that file is read first. Until it exists, the `settings.json` shipped beside the DLL is used (the placements and menu values imported from the retail mod, `import/`).
- **When:** only when something changed. The store counts every change (`mod.set`, a menu control); the tick compares that count with what was last written and writes once per change. Nothing is written per frame or on a timer.
- **How:** the whole file to `settings.json.new`, flushed, then renamed over `settings.json`; `locked_view.json` the same way, and only when one of its options changed. Game thread only.
- **Why two files:** 0.6.0-feel.19 and older refuse a `settings.json` with a member they do not know and then save their defaults over it. So `settings.json` only ever holds `first_person`, `format` and `menu`, and anything newer goes into a file of its own. In `locked_view.json` a name the build does not know is skipped with one log line, and so is a member beside `locked_view`; such a file was written by a later build, and before this build first writes it the file as it is is copied to `locked_view.json.newer` (`.newer-2` to `-9`).
- **Conversion:** a `settings.json` that holds `locked_view` (written by 0.6.0-feel.20 to feel.24) is converted when the mod starts, not at the next change: `locked_view.json` is written from it, the file is copied to `settings.json.before-feel25` (or to the first free of `.before-feel25-2` to `-9` when that name is taken; a taken name is never written over, and all nine taken refuses the conversion until some are moved away), and `settings.json` is written again without the member. When `locked_view.json` is already there, an older build has written the member since: the member is the newer one, the options it names take its values, and where that changes a value the `locked_view.json` as it was is copied to `locked_view.json.replaced` (`.replaced-2` to `-9`) before it is written again. A step that fails logs one `Refused:` line; the session uses the loaded values and the next start tries again. While all nine names are taken, no save of that `settings.json` goes through either.
- **A refused file is kept:** when a file could not be read (the log says `Refused: settings: …`), the first save of the session first copies it to `settings.json.refused` (`.refused-2` … `.refused-9` when the name is taken; `locked_view.json.refused` for the other file). If the copy cannot be made the save fails.
- **A file that did not open is kept:** when a file is there but could not be opened at the start (another program holds it), the mod runs on the file beside the DLL or the defaults, and the first save of the session first copies the file to `settings.json.unread` (`.unread-2` … `.unread-9`; `locked_view.json.unread` for the other file). If the copy cannot be made the save fails. With no file there nothing is copied.
- **One copy per file:** for every numbered copy above, a copy that already holds the same bytes is the one kept and no new name is taken. A save that keeps failing therefore leaves one copy, however often the mod is started, and the nine names are only used up by nine different files.
- **A failed write** is tried once per change, not once a frame. The log says `Refused: settings were not saved: …`, the session keeps its values, and a live replace is refused while a change is unsaved.
- **Support hand (December 2026):** the support hand's offsets (the placement editor's **Edit: hand**, below) are in
  `support_hand.json` beside `settings.json`, never in `settings.json` (the builds before refuse a member they do not
  know). It is written like `locked_view.json`: once per change, `.refused` / `.unread` copies kept first, and a file
  from a later build (one naming what this build skips) kept as `support_hand.json.newer` before it is first written
  over. Numbers are kept to 0.01 mm and 0.001 degrees. No file: no offsets. Builds before it never open it;
  `settings.json` stays readable by all of them.
- **Consequence:** once your own file exists, a newer build's shipped `settings.json` no longer applies. Delete your file to take the shipped one again.

## The settings menu: DBF-MCM first, the mod's own panel without it (round 15)

Built after 0.6.0-feel.50, not yet run in the game. One list of every option, `src/wire_menu.c` (`TfpMenuControl`), is the single source of both menus, so both show the same three pages with the same options: **First person**, **Bob and sway** and **Locked view**. Tests: `tests/run-wire-settings.sh` (the list, the MCM definition through MCM's own schema parser) `tests/run-wire-panel.sh` (the panel, and which menu a session gets) and `tests/run-mod-menu.sh` (the glue to MCM: while it holds the menu, the once-a-second re-ask and the per-update menu frame call nothing in MCM).

### Which menu you get

| Situation | Menu | F10 |
|---|---|---|
| DBF-MCM (`goose.mcm`) loaded and ready within 15 s of the mod's start | DBF-MCM, page "True First Person" (DEL opens MCM as always). No panel of the mod's own is made | Opens MCM on this mod's first page; closes MCM when it is open (not while MCM is taking a key or text) |
| DBF-MCM not loaded, not ready within 15 s, or refuses the registration | The mod's own panel through NEST (Goose Overlay Host, API 6 or newer), with its own 15 s search | Opens and closes the panel (the host's hotkey; also in the host's panel list, Page Down) |
| `panel_on.txt` beside the DLL (test file) | The mod's own panel at once; DBF-MCM is not tried | As above |
| Neither DBF-MCM nor NEST | None. One log line says so and that `settings.json` and `locked_view.json` in `%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson` can be edited by hand while the game is closed | Nothing |

- The search: DBF-MCM is asked once a second (its API answers only after its first update, so it may come after this mod). Without an answer after 15 s, one line (`Menu: DBF-MCM (goose.mcm) did not answer within 15 seconds ...`) and the panel's search begins. An MCM that comes later than that changes nothing for the session.
- `mcm_on.txt`, the switch of builds up to 0.6.0-feel.50, is still read and changes nothing (one `Test:` line): MCM is the default now.
- While MCM holds the menu it is asked again once a second; that is what makes a registration released for a refused live replace come back. If MCM then refuses it, the panel takes over. While the registration stands, the re-ask is answered inside the mod (`tfp_mod_menu_try` returns at once): MCM is not called, so its page, focus and scroll stay as the player left them.
- In MCM every choice (Camera style, Motion preset) is a selector, `< Stable >`: one click on an arrow, or Left/Right on the focused row, changes it. There is no drop-down.

### Where a value lives

Only in this mod's two files: `settings.json` (the `menu` member, and `first_person` for Show aim markers and Use weapon-family placement defaults, which the runtime saves there as retail does) and `locked_view.json`. A change in either menu goes through the same setters (`tfp_wire_settings_menu_set`, `tfp_wire_settings_locked_set`, or the runtime for the two `first_person` ones), on the game thread, takes effect live, and is written by the next save frame, once per change.

- **DBF-MCM keeps no file for this mod.** The registration says `"storage": true`; its load answers "no values", so every control starts at the definition's default, which is the store's value, and its save does nothing (the store saves). MCM's reset therefore goes back to the value the menu was registered with, not to retail's factory default.
- **The MCM id is `goose_tfp`.** Not `goose_true_first_person` (an old Lua experiment's page, whose saved values MCM may still hold), not `true_first_person` (the id builds up to feel.50 used behind `mcm_on.txt`, with two pages) and not `first_person` (retail's). With `"storage": true` MCM reads no `<id>.ini` and imports none from LLL's old folder anyway; the new id also keeps any old registration apart.
- **The panel** is the menu's host as MCM is: what the user does is queued by the host's render thread and applied by the game thread at its next update. A slider is taken when it is let go.

### Every option

Defaults are the store's defaults (retail's, and the locked view's); on a first run the shipped `settings.json` holds your imported retail values instead.

| Page | Option | Kind | Range / choices | Default | Stored in |
|---|---|---|---|---|---|
| First person | Enable True First Person | button |  |  | - |
| First person | Turn first-person view off | button |  |  | - |
| First person | Show aim markers | checkbox |  | as saved | settings.json first_person.show_aim_markers (through the runtime) |
| First person | Edit arms and weapon placement | button |  |  | - |
| First person | Open / close placement editor | key |  | Page Up (stored 119, retail's F8) | settings.json menu.editor_key |
| First person | Toggle True First Person | key |  | U (a stored 122, F11, reads as U) | settings.json menu.toggle_key |
| First person | True First Person: native ADS | checkbox |  | off | settings.json menu.true_native_ads |
| First person | True First Person: show torso | checkbox |  | off | settings.json menu.show_torso |
| First person | Align left hand to grip | checkbox |  | on | settings.json menu.fird_person_arms |
| First person | Steady arms while moving | toggle |  | on | locked_view.json animated_arms |
| First person | Use weapon-family placement defaults | checkbox |  | as saved | settings.json first_person.family_placement_defaults (through the runtime) |
| First person | Motion preset | choice | Custom (keep existing sliders) / Comfort / Natural | Custom (keep existing sliders) | settings.json menu.motion_preset |
| First person | Weapon movement | toggle |  | on | settings.json menu.motion_enabled |
| First person | Weapon movement strength | slider | 0 to 200, step 5 | 100 | settings.json menu.motion_strength |
| First person | Weapon movement: walking bob | checkbox |  | on | settings.json menu.motion_bob_enabled |
| First person | Weapon movement: sway | checkbox |  | on | settings.json menu.motion_sway_enabled |
| First person | Weapon movement: sprint pose | checkbox |  | on | settings.json menu.motion_sprint_enabled |
| First person | Near clip distance (cm) | slider | 5 to 40, step 1 | 15 | settings.json menu.near_clip_cm |
| First person | Near clip while aiming | toggle |  | off | settings.json menu.near_clip_aim |
| First person | Weapon: no active firearm | status line |  |  | - |
| First person | This weapon: hip clearance (cm) | slider | 5 to 40, step 1 | 15 | settings.json menu.weapon_near_hip_cm |
| First person | This weapon: normal-aim clearance (cm) | slider | 5 to 40, step 1 | 5 | settings.json menu.weapon_near_aim_cm |
| First person | Save clipping for this weapon | button |  |  | - |
| First person | Use global clipping for this weapon | button |  |  | - |
| First person | Status: First person off | status line |  |  | - |
| Bob and sway | Weapon bob strength | slider | 0 to 300, step 5 | 100 | settings.json menu.weapon_bob_strength |
| Bob and sway | Weapon bob speed | slider | 25 to 200, step 5 | 100 | settings.json menu.weapon_bob_speed |
| Bob and sway | Weapon sway strength | slider | 0 to 300, step 5 | 100 | settings.json menu.weapon_sway_strength |
| Bob and sway | Weapon sway response speed | slider | 25 to 200, step 5 | 100 | settings.json menu.weapon_sway_speed |
| Bob and sway | Sprint weapon movement | slider | 0 to 200, step 5 | 100 | settings.json menu.sprint_motion_strength |
| Bob and sway | Idle sway (%) | slider | 0 to 200, step 5 | 100 | locked_view.json idle_sway_strength (round 60; src/motion_math.h TFP_MOTION_FEEL); 0 off |
| Bob and sway | Weapon cant (%) | slider | 0 to 200, step 5 | 100 | locked_view.json weapon_cant_strength (round 60); 0 off |
| Bob and sway | Landing dip (%) | slider | 0 to 200, step 5 | 100 | locked_view.json landing_dip_strength (round 60); 0 off |
| Locked view | Camera lock | toggle |  | on | locked_view.json camera_lock |
| Locked view | Field of view lock | toggle |  | on | locked_view.json fov_lock |
| Locked view | Field of view (degrees) | slider | 50 to 120, step 1 | 80 | locked_view.json fov_degrees |
| Locked view | Aim field of view | choice | The game's zoom / Your locked view / A chosen value | The game's zoom | locked_view.json fov_aim (1, 2, 3); fov_zoom_when_aiming is kept in step for older builds |
| Locked view | Aim field of view (degrees) | slider | 20 to 90, step 1 | 50 | locked_view.json fov_aim_degrees; greyed unless A chosen value |
| Locked view | Sight distance in aim (cm) | slider | 0 to 30, step 1 | 0 | locked_view.json ads_sight_cm; 0 (the default since round 20c) is the game's own seat, as feel.51 |
| Locked view | Aim-in time (ms) | slider | 0 to 300, step 10 | 180 | locked_view.json ads_transition_ms; 180 is the shared clock's time before round 42, 0 is instant |
| Locked view | Camera style | choice | Stable / Bodycam | Stable | locked_view.json bodycam |
| Locked view | View kick strength (%) | slider | 0 to 100, step 5 | 35 | locked_view.json kick_strength |
| Locked view | View kick limit (degrees) | slider | 0 to 20, step 1 | 8 | locked_view.json kick_max_degrees |
| Locked view | View kick when thrown (%) | slider | 0 to 100, step 5 | 70 | locked_view.json thrown_kick_strength |
| Locked view | Camera damping (%) | slider | 0 to 100, step 5 | 60 | locked_view.json camera_damping |
| Locked view | One-handed pistols | toggle |  | on | locked_view.json one_handed_pistols |
| Locked view | Foregrip thumb | choice | Straight / Wrapped | Straight | locked_view.json foregrip_thumb_wrapped; the thumb on a vertical foregrip (round 42b) |
| Locked view | Weapon put-away | toggle |  | on | locked_view.json put_away |
| Locked view | Smooth eye | toggle |  | on | locked_view.json smooth_eye |
| Locked view | See through the exosuit cockpit | toggle |  | on | locked_view.json see_through_cockpit |
| Locked view | Cockpit frame | toggle |  | on | locked_view.json cockpit_frame |
| Locked view | Cockpit frame opacity (%) | slider | 20 to 100, step 5 | 90 | locked_view.json cockpit_frame_opacity |

Notes on the list:

- **Align left hand to grip** guides the support hand onto the fitted foregrip or the weapon’s own grip. Turn it off to let the animation place the hand. The control is disabled if the arm drive fails to load. Existing profiles keep the stored key `fird_person_arms`.
- **Steady arms while moving** steadies the hands while you look around or strafe. Reloads and other actions still animate. You can use either setting independently.
- **Open / close placement editor** and **Edit arms and weapon placement** are disabled when NEST is not loaded (the editor needs it). The editor key's default is Page Up: F8 is HellForge's own editor, and a stored 119 is read as Page Up. The panel's key row does not take F8 for it.
- **Toggle True First Person**: the default is U. It was F11 (retail's default, stored as 122); HellForge 0.5's Armor LUT editor now opens on F11, so a stored 122 is read as U: a player who never changed the key gets U with no file rewritten, and a key you chose is kept. F11 cannot be chosen for it: the panel's key row says so and keeps asking, and in DBF-MCM the choice is put back with one `Menu:` line in the log. The log's `Keys:` line at the start names the key in use.
- **Camera style** is the Boolean `bodycam` of `locked_view.json` (Stable is off). While it is Stable, View kick strength, View kick limit and Camera damping are disabled (Bodycam only); the panel says so under the row, MCM at the end of the description.
- **Aim-in time (ms)** (round 42) is how long the view takes to come into aim once the game has entered it: the gun's move onto the sight and the motion handoff take that long. Below 180 the field-of-view lock's glide, the near clip's ease, the lens handoff and the gun's own blend where no shared packet reaches it are shortened with it (by the time over 180); at 180 or more they keep their own eases. Aim-out keeps 180 ms. At 0 they take their aim values in the frame the game enters aim; with Aim field of view set to a value other than the game's zoom the zoom then changes in one frame too. The game's own wait between the aim button and full aim (about 0.4 s in feel.58's logs) is the game's and is not changed, and neither is the game's own optic zoom on a scope. The camera's own eases do not follow it: the eye's curve into full aim at a change from the head camera to the native view (round 49, a swap with the aim held: 194 to 345 ms by the distance) and the eye kept in front of the head at a throw (round 44) keep their lengths at every aim-in time, so at 0 the gun is on the sight in the first frame of aim while, on such an entry only, the eye still comes in on its curve. With full aim shown wider than the game's lens (round 53's near-clip scaling), a near clip coming in is taken at once at every aim-in time, and the near clip is never past the scaled value nor under the game's 0.05 m; at 180 it is main's to the bit. Not in retail.
- **One-handed pistols** is stored and nothing acts on it: always disabled, with its note.
- **Steady arms while moving**, **Weapon put-away** and **Smooth eye** switch a feature while the game runs (`src/wire_options.c`): the change is made at the next update, and waits while a lease is held through an action. Test files beside the DLL beat the option: `arms_live.txt` / `hold_lease.txt` force on, `arms_off.txt` / `hold_off.txt` / `smooth_off.txt` force off (off wins); the `Option:` lines say which decided.
- **Show aim markers** and **Use weapon-family placement defaults** go through the runtime (retail's aim-marker setting and `save_presentation`) at the next tick; a refusal is logged and the control is put back.
- **This weapon: hip / normal-aim clearance** are drafts that follow the weapon in your hands; **Save clipping for this weapon** writes them to `near_clip_profiles`, **Use global clipping for this weapon** removes the weapon's row. They are disabled without a firearm.
- **The near clip in full aim** (round 53, `src/weapon_clip.h`). **Near clip distance** and the two per-weapon clearances are handed to the game as they are set, at the hip and in normal aim; nothing holds or changes them. In full aim the game sets the near clip itself, for a sight to the sight's distance (seen: 9.8 cm for the Adjudicator's 30 degree level, 22 and 35 cm for a scope's two levels; other weapons keep 5 cm). At the game's zoom that is left alone, to the bit. When **Aim field of view** shows full aim wider than the game's zoom (*Your locked view* or *A chosen value*), the game's distance is multiplied by tan(game lens / 2) / tan(shown / 2) and never goes under the game's 5 cm, because drawn wide the game's own distance cuts away the scope, the receiver and the stock. It goes toward the eye at once and eases back out. Whatever is nearer than 5 cm to the eye is still cut, as everywhere in the game. The session log says, per weapon and view (`hip`, `aim`, `ads`), what the game's setters were handed: `Clip: weapon=... view=ads fov=90.0 (game 30.0) near in force 0.050 m (game 0.098 m, scaled by 0.268); computed: ...`. Everything after `computed` is arithmetic, not a measurement; the hip line's figures come from the placement's x and z alone and know nothing of rotation, movement or the weapon's mesh.
- **The two status lines** are text in the panel and always-disabled buttons in MCM (MCM relabels only a control it can find by id).
- **Buttons answer in the log** (`Menu: "<label>": <why>`), not in MCM's footer: they are done at the mod's next tick.
- **Not offered:** retail's "Free aim (30 seconds)" and "Compare native ADS camera (30 seconds)", test tools of modes this build does not wire.

Keys of the two files that are no option (`tfp_wire_menu_not_offered`; the test checks that every key of both files is a control's or one of these, once):

| File | Key | Why it is no option |
|---|---|---|
| settings.json first_person | `placement` | the global weapon placement; written by the placement editor |
| settings.json first_person | `weapon_placements` | older per-weapon placements; read as a fallback, written by no control (the editor writes action_placements) |
| settings.json first_person | `action_placements` | per-weapon, per-action placements; written by the placement editor |
| settings.json first_person | `action_state_mapping` | which game state is which action (idle, aim, sprint, ...); data the runtime reads, not a choice |
| settings.json first_person | `fird_head_camera` | the eye-camera placement; its editor (retail's Shift+F8) is not in this build |
| settings.json first_person | `motion_enabled` | retail's runtime default for Weapon movement; the control's own value always wins, so it changes nothing |
| settings.json first_person | `motion_scale` | retail's fallback for Weapon movement strength, used only while the stored strength is outside 0 to 200 |
| settings.json first_person | `camera_kick_enabled` | retail's own camera kick switch; no unit of this build reads it (the locked view's kick sliders replace it) |
| settings.json first_person | `aim_markers` | per-weapon aim-marker choices, saved by the runtime; Show aim markers is the control |
| settings.json first_person | `near_clip_profiles` | per-weapon near clip, written by Save clipping for this weapon / Use global clipping for this weapon |
| settings.json first_person | `grab_offset` | kept from older files; no unit of retail or of this build reads it |
| settings.json first_person | `grab_offsets` | kept from older files; no unit of retail or of this build reads it |
| settings.json menu | `ads_mode` | retail's control is commented out (Fird Person ADS behaviour); only its free-aim test tool, not in this build, reads it |

### The panel itself

- One NEST window, "True First Person", a tab per page; colours from the host's theme tokens only (`ov->theme()`, HD2-UI-Style/DESIGN.md). The first button, Enable True First Person, is the window's one main button.
- **Keys:** the host has no key-binding widget. A key row is its label, the key as a key cap, and **Change**, which takes the next key pressed (Esc keeps the old one, Delete clears it; after ten seconds the question goes away).
- A greyed row still shows its description as a tooltip (an unseen item of its rectangle carries it).
- **The placement editor** closes the settings menu, panel or MCM, before it takes the cursor.
- **Live replace:** the panel stays registered with the host, closed and drawing nothing (the host cannot take a panel out). Its id is `goose.true-first-person/settings` at every game start, so the host keeps its place and size and `hotkey.goose.true-first-person/settings` in `overlay-host.ini` moves its key; the build that replaces one registers as `goose.true-first-person/settings@<process>-<tick>` for the rest of that session (one log line).

### Only the game can show

1. That DBF-MCM takes the definition in the game (natively it passes MCM's own schema parser), with `"storage": true`, and that its load and save callbacks are called as its source says.
2. That F10 reaches the mod while MCM's window is open (MCM may hold the keyboard), and that `focus_page` opens on the First person page.
3. That the Bodycam-only sliders grey and un-grey in MCM when the camera style changes (`set_disabled` from the mod's tick).
4. The panel on the host, as before: sizes, the three tabs, the key rows.
5. A live replace while MCM holds the menu: the registration taken out on the game thread and made again by the new build under the same id.

### Menu visibility and input in Riggs’ Room

Fresh installs of the 0.7.0 and RC58 bundles both drew the NEST
launcher with Page Down, weapon placement with Page Up, and the True
First Person page in DBF-MCM with F10. Both installs included Bingus
Shared Loader v20. Each panel held movement while open and released
it when closed. With DBF-MCM disabled, F10 opened the RC58 standalone
settings panel through NEST. The test still needs the original
reporter's exact renderer and install to explain the reported blank
menu.

[0.7.0 menu captures](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/tfp-070-clean-bundle-menu.0ADyQLZH/menu-evidence.json) ·
[RC58 bundle captures](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc58-clean-bundle-menu.AMI7cHQK/menu-evidence.json) ·
[RC58 standalone captures](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc58-standalone-menu.XsbvhvEr/menu-evidence.json)

The placement adapter checks that NEST opened its window before it
accepts input. If NEST later closes the window, the editor cancels the
unsaved session on its next update. The adapter regression exercises
refused opens, a host close, reacquisition and lost drawing. In the
game, the candidate drew all three panels. Closing an active editor
from NEST logged the cancellation. After closing NEST, the fitted
Adjudicator moved 1.61 m on the standard movement input.

[Candidate menu captures](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/placement-panel-ownership.w6s4nAJG/menu-evidence.json) ·
[Host-close receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/placement-panel-ownership.w6s4nAJG/host-close/receipt.json)

## Live replace

- The registration is taken out of DBF-MCM on the game thread (MCM refuses it from any other). `hellforge_mod_unload` asks, the next tick checks that nothing is held, unregisters and answers; with no tick within two seconds a registered menu refuses the replace.
- DBF-MCM's header says it does not support live mods. That is about a registration it cannot take out; this build takes its own out first. Unproven until tried.

## The placement editor

Retail's editor (`src/first_person/placement_editor.lua`) translated to C and compared with the unmodified Lua (`tests/run-vectors-placement-editor.sh`): results, state, the order of every call it makes and every item it draws. All 20,094 recorded operations (103,351 calls) are compared. Page Up and Page Down are not depth keys in the mod (round 17, below); the comparison builds the editor with retail's two depth keys and help line put back (`TFP_ED_RETAIL_PAGE_KEYS`, set only by that script), and `tests/run-editor-keys.sh` checks the shipped editor has neither. The panel, the cursor and the mouse come from Goose Overlay Host; the editor needs it loaded.

**Open and close:** Page Up (the menu's "Open / close placement editor" key), or the menu's "Edit arms and weapon placement" button. Opening closes the settings menu first and switches first person on if it was off. F8 is HellForge's own editor and is not used.

**What it edits:** the placement of weapon and arms for the weapon in your hands and one action at a time.

**Normal aim:** This is the pose used in the game's shoulder aim. With the
default PC bindings, hold the right mouse button while the weapon is in
shoulder aim to see its saved Normal aim placement. Pressing the aim-mode
switch while holding aim selects full aim and uses the **ADS** placement.
The default aim-mode switch is the middle mouse button. Press it again
while still holding Aim to return to the saved **Normal aim** placement.
Use the same switch if the game remembers full aim for the weapon.
To open the editor on **Normal aim**, press Page Up while in shoulder aim
and then release aim. The game receives that release before the editor
takes input.

**In full aim (round 20):** opened while aiming, the editor begins on the ADS action and the log says so. What you drag
and scroll then moves what full aim draws, live: the ADS placement, on top of the Sight distance in aim if one is set
(the wheel moves the sight toward you or away). Saving keeps it for this weapon's ADS action; cancel puts the saved
one back at once; the hip placement is left alone. Before round 20 the editor opened on idle and its preview went to
the hip placement, which full aim does not draw, so nothing moved while aiming. Whether the game keeps the aim while
the editor has the cursor is not yet known; the `Aim:` line says whether the editor was open in an aim
(`editor open on "ads"`). See `docs/design/specs/2026-11-22-locked-view-design.md` "Round 20" and "Round 20c", and
`docs/guides/AIM-TEST.md` for the game run that is to settle it.

**Sight distance in aim (round 20c):** 0 by default, which is the game's own seat (feel.51). Set it (10 to 15 cm is
the range tried offline) and full aim pulls the gun toward the eye until the sight the game sets the near clip to is
that far away; the near clip moves in with it. At a zoom-level change the pull gives way only as fast as the game's
own depth moves, so the gun does not jump. How the game moves its sight between zoom levels has not been logged yet,
which is why it is off.

**Test file `zoom_steady.txt` (round 20c):** beside the DLL, read at the start. It switches on the zoom-shake
corrections in full aim: the rig's depth held at full strength, and with Aim field of view "The game's zoom" and the
lock on, the field of view held at the optic's own zoom while the unzoom gate flips. Without it full aim is feel.51's.
A `Test:` line says when it is on. The `Aim:` line is the same either way.

| Input | Effect |
|---|---|
| `<` `>` buttons | The action being edited (idle, aim, ADS, sprint, …). The edits of the action you leave are not saved; Ctrl+Z goes back to them |
| Left drag (outside the panel) | Right / left and up / down |
| Right drag | Yaw and pitch |
| Middle drag | Roll |
| Wheel | Forward / back (depth): 1 cm a notch |
| Arrow keys (held) | Right / left and up / down: 15 cm a second |
| Shift | Fine steps (a tenth) |
| Ctrl (0.7.2) | Coarse steps (four times) |
| Ctrl+Z, Undo (0.7.2) | One step back: a drag, a held arrow, turns of the wheel, an action switch, a reset, Reset all, an import, a restore or a delete (up to 32) |
| Save weapon / Enter | Saves this action for this weapon and closes |
| Save all | Saves this action for all weapons and closes. Asks first (0.7.2), and backs up the saved placements before saving |
| Cancel / Esc | Closes and puts the placement back. With edits made, asks first (0.7.2): press again |
| Page Up | Closes and puts the placement back |
| Reset | Previews the default for this weapon and action; save to keep it. Asks first (0.7.2); Ctrl+Z undoes it |
| Reset all | Clears every saved placement the editor manages (retail's rule). Asks first (0.7.2), backs up first, Ctrl+Z undoes it |
| Export (0.7.2) | Writes every weapon's saved placements to a new file; Shift+Export only the weapon in your hands |
| Edit: weapon / Edit: hand (support hand) | Switches what the mouse, wheel and arrows move: the weapon's placement, or the left hand's offset on the weapon (below) |
| Import (0.7.2) | Reads the newest export file and says what it holds; press again to merge it in (backed up first; Ctrl+Z undoes it) |
| Restore (support hand) | Reads the newest backup and says what it holds; press again to put everything back exactly as it was then (backed up first; Ctrl+Z undoes it) |
| Delete | Deletes the saved placement of the weapon in your hands (every action, its older row and its support-hand offsets), so it follows the defaults again. Asks first, naming the weapon; backs up first; Ctrl+Z undoes it. Drawn in `text_off` and does nothing when the weapon has nothing saved (below) |
| Click on a category header of the list | Folds or unfolds that category (round 53, below) |
| Wheel over the list | Scrolls the list instead of moving the depth |

Limits are retail's: 50 cm on each axis, 90 degrees on each angle. A weapon swap, the first-person view ending or the settings menu opening cancels the edit and puts the placement back. The game losing focus pauses the editor (0.7.2): nothing is read until the game has focus again and every key and button has been let go, and the edits are kept.

### Harder to break (0.7.2)

A tester lost his poses to a Reset he did not mean to press, and asked for a confirmation on everything destructive, an
undo and an export of his weapon positions. With the user's "harder to break and smoother to edit":

- **Confirmations.** Reset, Reset all, Save all, Import, Restore, Delete, and Cancel or Esc when there are edits, do nothing on the first
  press: the button then reads **Confirm?** with a `danger` outline and the status line says what the second press
  will do. Press it again within 3 seconds to go on. The wait running out, Esc, or any other button cancels the
  question and nothing changes. Save weapon and Enter save at once: they only write the action and weapon you are on.
- **Undo.** The editor keeps the last 32 steps of the session (until it closes): a drag, a held arrow or a run of wheel
  notches is one step (it ends when the input has been still for 0.3 s); an action switch, a Reset, Reset all, an
  import and a restore are a step each. Ctrl+Z or the **Undo (n)** button takes the newest one back. Reset all, an
  import and a restore are undone by putting back the saved placements as they were (the store's values never change
  once made, so the editor's binder keeps them, `src/wire_editor.c`).
- **Backups.** Before Reset all, Save all, an import, a restore or a delete the saved placements and the support hand's
  offsets are written to a new file in `placements\backups\` (`before-reset-all-<date>-<time>.json`, `before-save-all-...`,
  `before-import-...`, `before-restore-...`, `before-delete-...`) in the user folder. If that file cannot be written the action is refused.
  A backup holds the whole tables, the shared (`"__all"`) rows included, and a `"complete"` record of how many rows each
  table holds (zeros too), so it can put back exactly what was there.
- **Undoing a change once the editor has closed: Restore, not Import.** Ctrl+Z only reaches the steps of the open
  editor. Later, press **Restore**: it reads the newest file in `placements\backups\`, says what it holds
  (`before-save-all-<date>-<time>.json: 22 weapons, 46 placements, 3 hand offsets`) and on the second press replaces
  every saved placement and every hand offset with the backup's: what Save all or Reset all took out comes back, and what
  Save all put in (the shared placement and the shared hand offset) goes. It backs up first (`before-restore-...`), so
  Ctrl+Z, or a second Restore of that newest backup, takes it back. For an older backup, move the newer ones out of
  `placements\backups\` first. A backup written by a build before this one has no `"complete"` record and is refused
  (it can still be Imported, as a merge). **Import merges**, so it cannot undo a Save all: the shared row the Save all
  wrote is not in the backup, and an import leaves alone what the file does not name.
- **Export.** Writes `placements\export-<date>-<time>.json` (Shift+Export: `export-<weapon name>-<date>-<time>.json`,
  only the weapon in your hands) in the user folder, beside `settings.json`:
  `%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson\`. A file is never written over. The format is readable, with each
  weapon's name and category beside the key its placements are saved under:

  ```json
  {
   "format": "true-first-person-placements",
   "version": 1,
   "weapons": [
    {
     "key": "5fecab819f96a3e8",
     "name": "AR-23 Liberator",
     "category": "Primary",
     "actions": {
      "idle": {"pitch": 0, "roll": 0, "x": 0.15, "y": 0.02, "yaw": 0, "z": -0.12}
     }
    }
   ]
  }
  ```

  The name and category are for people: an import goes by the key. `"older"` holds a placement saved by a build before
  action placements; a backup also holds `"global"` and the `"complete"` record (builds before it skip both members when
  importing it).
- **Import.** Reads the newest `.json` directly in `placements\` (a file someone sent you: put it there) and says what it
  holds (`<file>: 3 weapons, 5 placements, 2 hand offsets (AR-23 Liberator, SG-225 Breaker, +1)`). Nothing changes
  until the second press. Then each weapon's actions in the file replace that weapon's same actions; its other actions
  and every weapon the file does not name stay as they are (a merge: use it to bring in someone's placements, and
  Restore to undo a change of your own). A file that is not an export, names an action this build does not know, or
  holds a placement the editor could not save (beyond 50 cm or 90 degrees) is refused whole.
- **settings.json is unchanged:** placements are saved in it as before, and every build since 0.6.0-feel.1 reads it.
- **Smoother editing:** Ctrl for coarse steps beside Shift for fine; the help lines name Ctrl+Z, Enter and Esc; the
  status line has two lines so a whole message shows; a lost focus pauses instead of throwing the edits away; Ctrl+Z,
  the arrows and the buttons only act once everything held from before the pause or the opening has been let go.

`tests/run-editor-safety.sh` drives the real editor through all of it with no game; `tests/run-placement-io.sh` checks
the file, the import's merge and its refusals; `tests/run-wire-feel.sh` checks the binder's files, backups and undo
through the real settings store. Retail's comparison (`tests/run-vectors-placement-editor.sh`) is unchanged: the binder
switches these on (`TfpEdLook.hardened`), and with it off the editor is retail's, call for call. The panel is 34 px
taller for the second row of buttons (Undo, Export, Import, and since the support hand Restore and Edit: weapon, and Delete since editor-weapon-delete), and the list of saved placements under it starts 34 px
lower.

**Seen in the game (2026-12-07, build e791833, devnew/light 1280x720, Riggs' Room, the fitted BR-14 Adjudicator in
hands):** the editor opened on Page Up with the saved-placements list under it grouped PRIMARY (13), SECONDARY (2),
SUPPORT (3), OTHER (3) and the held weapon first; two wheel notches moved Forward from +17.0 to +19.0 cm; Reset's first
press drew **Confirm?** outlined in `danger` with the red status line, the second previewed the default, Ctrl+Z took it
back ("Undid the reset (1 more to undo)"); a third Reset left unconfirmed for 3.6 s timed out with nothing changed;
Export wrote `placements\export-20261207-103152.json` (22 weapons: 14 Primary, 2 Secondary, 3 Support, 3 Other, with
names); Import previewed it ("22 weapons, 46 placements (AR-2 Coyote, AR-23 Liberator, +20)") and applied it on the
second press after writing `placements\backups\before-import-20261207-103155.json`; Ctrl+Z undid the import; Esc with
edits asked first and the second Esc cancelled. The import and its undo saved settings.json twice with the same 6927
bytes: the user's placement files were byte for byte as before. The import prompt then lost its "(a backup is kept)"
tail, which did not fit the status line's two lines. Not run in the game: Reset all, Save all, a lost focus.

### Delete this weapon's saved placement (editor-weapon-delete, December 2026)

Reset only previews the default (it is kept when you save), and Reset all takes out every weapon's placements. **Delete**
(second row, after Restore) takes out one weapon's: the one in your hands.

- **What goes:** the weapon's whole `action_placements` row (every action, not only the one you are editing), its older
  `weapon_placements` row and its support-hand offsets in `support_hand.json`. The weapon then follows what a weapon with
  nothing saved follows: the shared ("__all") placement, then the family or global default; the hand likewise. Every
  other weapon, the global placement and every other setting keep their values, so each is written byte for byte as
  before (`tests/run-weapon-delete.sh` compares the files with those of a store that never held the weapon).
- **Disabled when there is nothing to delete:** the label is drawn in `text_off` (HD2-UI-Style "Disabled", the overlay
  host's `OV_THEME_TEXT_OFF`), and a press only says `<weapon> has no saved placement to delete`. The editor asks the
  binder once when it opens and again after anything that changes the saved placements (a delete, its undo, Reset all,
  an import, a restore), not every frame.
- **Asked first, like Reset all:** the first press arms it (the button reads **Confirm?** outlined in `danger`) and the
  status line names the weapon: `Delete BR-14 Adjudicator's saved placement (every action and the support hand's
  offsets)? Press again to confirm`. The 3 s wait running out, Esc or another button changes nothing.
- **Backed up first, like Save all:** the second press writes `placements\backups\before-delete-<date>-<time>.json` (the
  whole tables, the `"complete"` record included) before anything changes; if the backup cannot be written nothing is
  deleted. The settings files are then saved once each (`settings.json`, and `support_hand.json` when it had offsets).
- **Undo:** Ctrl+Z or Undo puts back the very values the store held before (the store never changes a value once made,
  `src/wire_editor.c` keeps them), so the files are written again with the same bytes. After the editor has closed,
  **Restore** of that newest backup does the same.
- **The status line names the weapon too:** `Deleted BR-14 Adjudicator's saved placement (2 actions, 1 hand offset); the
  default is shown. Ctrl+Z undoes it`. The draft shows the default at once; saving it afterwards writes a new row as any
  save does. A weapon with no name known is named by its key, as the title does.

`tests/run-weapon-delete.sh` (the store), `tests/run-editor-safety.sh` (the editor: the question, the order backup then
delete, cancel, undo, disabled, then Save all and Import) and `tests/run-wire-feel.sh` (the binder through the real store)
check it with no game.

### The support hand (December 2026)

Testers asked for a per-weapon offset for the support (left) hand, for modded weapon models whose grip is not where the
game's model has it, and for hand placement adjustable apart from the weapon. The editor's second row has a fourth
button, **Edit: weapon**. Press it and it reads **Edit: hand** in the accent colour, the "Editing:" line ends
`(support hand)` and the number lines read `Hand: Right ... Forward ... Up ...`: the mouse, wheel and arrows now move
the left hand on the weapon instead of the weapon, for the weapon in your hands and the action shown. Press it again
to go back to the weapon; the hand's draft is kept.

- **What moves:** where this mod puts the left hand, both with Animated arms on and off: the fitted grip's node when a
  grip is fitted, the gun's own `IK_left` (the game's own place for the hand) otherwise. The game's left-hand IK and the
  visible-hand reach both aim there, so the drawn hand moves.
- **Axes:** right, forward and up along the gun (forward is along the barrel however the gun is held); yaw, pitch and
  roll about the hand's own place. Moves go a quarter as far as the weapon's (a wheel notch 2.5 mm, arrows 3.75 cm a
  second), turns half as fast; Shift fine, Ctrl coarse. At most 15 cm and 45 degrees each way.
- **Which offset applies:** the same order as the weapon's placements: the weapon's own for the action; else the one
  saved with Save all for the action; else the weapon's own on Idle (so one offset saved on Idle covers the whole
  weapon); else the one saved with Save all on Idle; else none. **A deliberate difference from the weapon's
  placements:** the weapon's ADS placement never falls back to Idle (ADS has its own sight picture), but the hand's ADS
  does, like every other action: the hand's offset is along the gun's own axes, so the same offset fits the gun in
  every action, ADS included. Save one on ADS to give ADS its own.
- **Save weapon / Enter** saves the hand's offset (when you changed it) and then the weapon's placement; **Save all**
  saves both for every weapon (it asks first and backs up first, as before) and, like the weapon's Save all, takes that
  action's own offset off every weapon, so each one then reads the shared one. To undo a Save all, press Ctrl+Z while
  the editor is open, or later **Restore** (above), which puts back the backup taken before it exactly; not Import,
  which merges and so keeps the shared offset. If the weapon's placement cannot be saved, the hand's offset is not
  kept either: nothing is half saved.
  **Cancel / Esc / Page Up** drop both drafts; they ask first only when something was edited (switching between
  weapon and hand alone is not an edit).
- **Reset** in the hand's mode previews no offset and leaves the weapon alone; **Reset all** takes out every hand
  offset too. Both ask first; Ctrl+Z undoes them, and every hand edit and switch is an undo step.
- **Export / Import** carry the offsets: each weapon of the file may hold `"support_hand": {action: offset}`. An export
  from before the support hand imports as before and leaves the offsets alone; the builds before it import this build's
  export and skip the offsets.
- **Not applied:** with "Align left hand to grip" off (the hand is then the game's alone; in the hand's mode the editor
  says so under its panel, and the option's tip in the menu says so), for a handgun held in one hand, and while the
  game's own action has the hand (a reload, a throw); it eases out and back in with the hand.
- **Zero is today's behaviour exactly:** with no offset nothing of the hand's path changes, bit for bit.

The log has a `Hand:` line when the offset in force changes (weapon, action, or a save) and a `Placement editor:
support-hand offset saved ...` line on a save. Design and tests: `docs/design/specs/2026-12-07-support-hand.md`.

**Saving:** a save goes through the same store as the menu, so the file is written once, on the save.

**How rotation is shown (fixed in round 16, after 0.6.0-feel.50):** moving and rotating take different roads. A move goes to the controller and the pose helper, which take x, y, z only. Yaw, pitch and roll are drawn by the motion runtime, as in retail: while the editor is open it asks the editor for the draft's rotation and hands it to the pose helper as the motion rotation, on the rig node that carries the arms and the gun (`src/arm_graft.h`, `tfp_graft_view_node`). In play it adds the saved placement's yaw, pitch and roll to its own bob and sway. Up to feel.50 the motion runtime was never given the editor (`src/wire_motion.c` had both editor hooks empty). A right or middle drag changed the numbers on the panel, but nothing on screen moved until the placement was saved and used in play. Now `src/editor_motion.h` hands the editor over, and `tests/run-editor-rotation.sh` drags each axis through the real editor and motion runtime and checks that the drawn rotation changes during the drag, that the save keeps it, and that it is drawn in play. As in retail, bob and sway pause while the editor is open: only the edited rotation is drawn.

**How it is drawn:** the editor lays out its own panel (retail's geometry, top left of the screen) and hit-tests its own buttons. `src/mod_editor.c` draws those rectangles and texts with the overlay host's theme tokens (`ov->theme()`), shaped per `HD2-UI-Style/DESIGN.md` (panel rounding 10 with a 1 px line border, buttons rounding 6, hover fill under the pointer). It holds no placement logic.

**The list of saved placements (round 53):** a tester asked for the editor's weapon list sorted into categories. Up to
round 53 the editor had no list: it only named the weapon in your hands by its key. Now a second panel under the
editor's own, "SAVED PLACEMENTS", names every weapon the settings hold a placement for (`action_placements` rows with
at least one action, and the older `weapon_placements`), by the catalogue's name:

- **First:** the weapon in your hands, as `IN HANDS: <name>` in the accent colour (with `(none saved)` when the settings
  hold nothing for it). It is not repeated under its category.
- **Then a header per category that has a weapon:** `PRIMARY`, `SECONDARY`, `SUPPORT`, `OTHER`, with the count. The
  category is the loadout slot of the kit's catalogue (`src/action_placement_data.h` `kind`: 1, 3, 2), the field the
  `Weapon:` line's family is derived from; it is not read from the game. A key the catalogue does not know is shown as
  the key under Other, and the shared `__all` row as "All weapons (shared)" under Other.
- **Inside a category:** by name, capitals and small letters alike.
- **A click on a header** folds or unfolds it (`+` folded, `-` open). What is folded is kept until the mod is loaded
  again (a game start or a live replace); it is not written to a file.
- **The wheel over the list** scrolls it when it does not fit (the title line then says `1-20 of 34 (wheel)`); anywhere
  else the wheel is depth as before. A press that begins on the list is not a move drag.

The list is read only: the editor edits the weapon in your hands, as before, and a click on a weapon's row does nothing.
It is filled when the editor draws its first frame and again after "Reset all". No key is read for it: the keys in the
table above are unchanged, and the overlay host gives the editor no controller input, before or after. Colours are the
same five roles as the editor's panel, each an `ov->theme()` token: section headings and the held weapon in the accent
with the bold face, header rows as controls (rounding 6, hover fill), names in `text`.
`src/editor_weapons.h` holds the grouping, the order, the layout and the hit test with no game
(`tests/run-editor-weapons.sh`); `src/wire_editor.c` builds the list from the settings store and the catalogue
(`tests/run-wire-feel.sh`); `src/mod_editor.c` only draws it. Not yet seen in the game: how the panel sits on screen
and reads, and that a click on a header reaches it there.

**While it is open** the overlay host has the game's keyboard and mouse, as retail's captured input did: you cannot move or look around.

### Not built

- **The eye-camera editor** (retail's Shift+F8). It needs the head positioner, which this build leaves off; the editor only opens in its weapon mode.

### Live replace and the panel

- A live replace is refused while the editor is open, opening or closing.
- Overlay Host cannot take a panel out and refuses a second one with the same id. Each load of the mod therefore registers its panel under an id of its own, and a replaced build closes its panel and draws nothing from then on. Its entry stays in the host's panel list (F7) as a dead "True First Person: placement" until the game restarts.

### Decisions you may want different

- **Page Up and Page Down are not depth keys** (round 17, at the user's request). In retail, holding either moved the weapon forward or back while an action other than idle was edited, and the help line read "Wheel: depth   Arrows: move   PgUp/PgDn: depth". Here Page Up is the editor's own open/close key and Page Down opens the overlay host's panel list, so both clashed. Depth is the wheel's alone (Shift for fine steps); the help line reads "Wheel: depth   Arrows: move", and the editor no longer reads either key (`src/placement_editor.c`, `src/mod_editor.c`). `tests/run-editor-keys.sh` holds each for a second during an action edit and checks the placement does not move, and that the wheel and the arrows still do. The retail comparison still checks every recorded call: it compiles the two keys back in for the test only (`TFP_ED_RETAIL_PAGE_KEYS`), and `tests/run-editor-keys.sh` also checks that the shipped source binds neither and that nothing but the comparison sets the switch; retail's vector file is unchanged.
- The panel sits where retail puts it and is not movable.

## Unproven until it runs in the game

1. That `%LOCALAPPDATA%` is writable from the game under HellForge's sandbox, and that the rename replaces the file there.
2. That DBF-MCM accepts the definition in game. Natively it passes MCM's own schema parser (`tests/run-wire-settings.sh`, when the MCM source is beside this repository).
3. That this mod's tick and MCM's update are the same thread (MCM refuses calls from any other).
4. `set_label` and `set_disabled` on the status rows, and the per-weapon drafts following the weapon.
5. Unregistering during a live replace.
6. The editor in the game, all of it: that the overlay host's window gives the cursor and the mouse as the panel expects (buttons and wheel are read in the host's draw callback on the render thread and handed to the game thread), that the first frame arrives before the editor's first input sample, that `Window.mouse_focus()` / `show_cursor()` answer true / false when it opens, text sizes and positions against the panel, and the key poll while the host holds the keyboard.
7. That the editor's yaw, pitch and roll turn the drawn gun and arms in the game, live while dragging, in the direction you drag. The test above follows the rotation only up to what the pose helper is handed. Whether the rig turns the way the drag suggests, and what the arm drive's put-back after each draw does to it, can only be seen in the game.
8. `%+.1f` number texts are formatted by the C library of the build (zig's), compared natively with glibc only.
