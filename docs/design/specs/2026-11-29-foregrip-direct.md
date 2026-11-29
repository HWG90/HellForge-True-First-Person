# Round 63: the fitted grip is the game's IK target without the gate, Animated arms on or off

Written 2026-11-29 (branch `round63-foregrip`, from main at fa682c9). **Nothing here has run in the game.** The version
is not changed.

## What the user saw

"hand grip still not working": the support (left) hand stays under the receiver, not on a fitted foregrip. The user plays
with `animated_arms: false` (`locked_view.json`, written 22:21 at the end of session `fbf171227e9c4f9d9d1a99a5acc67588`)
and Bodycam on.

## What the log says (session fbf17122, read only)

- That session started with Animated arms **on** (`Option: Animated arms: on`, no `switched` line later). In it the
  game's IK target did work on the BR-14 Adjudicator with its vertical grip: `Grip: hand: held by the game's IK, its
  target (the gun's own IK_left) moved onto the fitted grip: 30 of 30 frames ... 0.101 m from where the game keeps it`
  (124 such seconds). The stored option was off when the session ended, so the user's report is of Animated arms off.
- `Grip: gate: not held, the body's hand 0.456 m from the nearest grip node` is one frame, the last driven one before
  the session ended (`Rest: ... in an action`, then `Arms: +0 frames driven`): an action, not a resting hand.
- `Feel: ... grip=refused` is **not this path**. It is the retail `grip_hand.lua` port in the engine bridge
  (`src/wire_engine.c` `tfp_wire_engine_second`, `TFP_WE_GRIP`), held back on purpose since feel.18
  (`Refused: grip hand: held back on build 25480438 observed=in 0.6.0-feel.18 the hand grips turned a hand bone by 70
  degrees every frame ...; a file arms_on.txt beside the DLL switches them on for testing`). It says `refused` with
  Animated arms on or off; it never moved the hand on a foregrip in any build since.

## Why the hand never went onto the grip

1. **Animated arms off ran nothing.** `src/mod_view.c` `arms_tick`: `wanted = (arms_live || arms_bend) &&
   wire.controller.enabled`; with it false the render hook comes out (`tfp_render_slot_remove`) and
   `tfp_arm_drive_render` returns at its first line (`!d.on && !d.owned && !d.gik.owned`). `gik_frame` is only called
   from `drive()`, so the gun's IK_left was never moved. Yet the first-person arms the player sees with Animated arms
   off are the game's own, posed by the very chain round 42b found (0C92A44D, bound to the gun's IK_left 67C94E4B): the
   one mechanism that moves that hand was switched off together with the drive.
2. **With the drive on, the move waited for the gate.** `gik_frame` (main, `src/arm_drive.c:1254`):
   `else if (!(d.grip.held && d.grip.latched && d.grip.target_object)) why = TFP_GIK_NOT_HELD;`. The gate holds only a
   body's hand near a grip node (`GRIP_PIN_M` 0.03 m, `GRIP_TAKE_M` 0.15 m and steady). Where the body's hand is not
   there (0.456 m in the frame above), the IK target is never moved, so nothing brings the hand there: a chicken-and-egg.
   On the guns the user played it was there (the body's hand follows the gun's own IK_left, which carries a grip node), so
   this was the lesser cause; it still made the move hang on the third-person body's pose.

## What changed

- **`gik_choose`** (`src/arm_drive.c`): the grip node the hand holds, chosen from the gun itself, not from the body's
  hand: an attachment's grip node (never the gun's own; children of the gun and units mounted on its matrices from
  elsewhere, as `grip_target` reads them), the unit on the gun's underbarrel slot (`attach_underbarrel`, 7950E36E, where
  foregrips and vertical grips go) before any other, and among equals the node nearest the gun's own IK_left where the
  game keeps it (the hand's place on the gun, so the shortest slide). Why this rule: only underbarrel grips and pump
  fore-ends carry the node (round 36, filediver); a gun with two (a grip and a pump fore-end, a grip unit with two nodes)
  should take the one under the barrel, and nearest-to-IK_left is the one the hand would reach first.
- **`gik_frame`'s rule** (both modes): moved whenever the IK target is on and the grip option is on, the gun is in the
  rig's hands (not away), two-handed (not a handgun), its IK_left a bindable leaf with nothing hanging on it, no reload
  the game flags and no hold (`d.grip.action`: the new reason `TFP_GIK_ACTION`, "the game's action (a reload it flags,
  or a hold)"), and an attachment carries a grip node. With the drive on and its gate holding the hand on an
  attachment's node, that node is the target (the reach and the IK agree, as before); otherwise `gik_choose`'s. The
  gate's far and fast let-gos no longer put the target back: the game's IK has its own weight from the animation, so
  where the target sits does not show while an unflagged action takes the hand off the gun, and it is already on the
  grip when the hand comes back.
- **Animated arms off** (`tfp_arm_drive_set_game_ik_alone`, `gik_alone_frame`): `arms_tick` keeps the render hook in
  when Animated arms is off and First Person Arms is on with neither `grip_off.txt` nor `game_ik_off.txt`; each primary
  draw on the game thread then takes the full snapshot, proves the local player's rig, gun and camera as the drive does
  (`prove`, native view kind 6), sets the action flag the same way, and runs `gik_frame` alone. Nothing of the rig is
  written; values the drive left there (Animated arms switched off live with `arms_live_keep.txt`) go back on the first
  such draw. Not proven: everything goes back, as before.
- **Kept**: the eased slide (`tfp_gik_seconds`, `tfp_gik_ease`, `tfp_gik_cross` for a change of node), the exact
  put-back on another gun, another camera, the gun away, the option or the test file off, release; the straight thumb
  and finger wrap of the drive (Animated arms on: the curl still by the IK target's share). With Animated arms off the
  fingers are the game's own: the curl needs the drive's rig writes.
- **The log**: with the drive off the `Grip: hand:` line still comes once a second, "the game's own arms (Animated arms
  off), held by the game's IK, its target (the gun's own IK_left) moved onto the fitted grip: ..." or "the game's own
  arms (Animated arms off); the game's IK target stays on the gun's own IK_left: <why>". The start-up lines say the
  hook goes in for the IK target alone.

## Tests (`tests/arm_drive_test.c`)

- `test_game_ik_foregrip_direct`: Animated arms off (the drive off, the IK target alone on): the gun's own grip only,
  and an attachment with no grip node: untouched, nothing written anywhere, why "the hand holds the gun's own node"; a
  vertical grip fitted 0.126 m away: the IK_left on its node in 27 frames of 16 ms, every step within the smoothstep's
  bound, the rig never written; a reload the game flags: eased back to the game's record bit for bit, why the action,
  on again when it clears; a hold, a handgun: the same; another gun, another camera, the grip option off: back at once;
  switched off: released. Animated arms on with the body's hand 0.456 m from every grip node (the gate FAR, never
  held): the IK_left still on the grip, a reload puts it back. Animated arms switched off live with the drive's values
  kept in the rig: they go back on the next draw, the IK_left stays on the grip, no rig write after.
- `test_game_ik_foregrip_choice`: an optic grip node nearer the IK_left and a foregrip on the underbarrel slot: the
  foregrip's; neither on the slot: the nearer one.
- Changed: `test_game_ik_foregrip` expects `TFP_GIK_ACTION` (was `TFP_GIK_NOT_HELD`) for the hold's let-go.
- Mutants that fail them: the old gate rule put back (fails at the first Animated-arms-off check), the render's alone
  path removed, the slot preference removed, the action rule removed (fails the round 42b test too), the rig's restore
  on entering the alone path removed.

## Proving it live with the harness (Animated arms off)

1. Build `bash build.sh --feel`; `tools/harness/session.sh up` (installs `dist/true-first-person-feel` with a backup,
   launches through the Bingus harness to a solo difficulty 1 mission). Animated arms off: the Locked view tab's option,
   or a file `arms_off.txt` beside the DLL in `mods/true-first-person/` (read once at the start, beats the option).
2. `python3 tools/harness/levers.py loadout primary "AR-23 Liberator" --grip` (Vertical Grip on the underbarrel slot;
   `--with=NAME` for another; `levers.py attachments "AR-23 Liberator"` lists them). The BR-14 Adjudicator works the same.
3. Within a second the mod log (`logs/sessions/<id>/mod-goose.true-first-person.log`) has `Grip: hand: the game's own
   arms (Animated arms off), held by the game's IK, its target (the gun's own IK_left) moved onto the fitted grip: 30 of
   30 frames (... all the way), 0.12x m from where the game keeps it`. `python3 tools/harness/drive.py shot
   /path/grip-on.png` shows the hand on the grip (the pieces draw magenta under the levers; the shape is right).
4. Reload (`drive.py` input `key r`): the line goes to "... stays on the gun's own IK_left: the game's action (a reload
   it flags, or a hold)" and back to held after it; the hand slides back to the grip in about 0.4 s.
5. Compare: `game_ik_off.txt` beside the DLL and a fresh session: the hand under the receiver, the line "switched off".
6. `tools/harness/session.sh down`.

## Only the game can show

- That the game's own first-person arms take the moved IK_left with the drive off (round 42b proved the chain and its
  binding from the game's data and code; its live acceptance was with the drive on).
- Whether the hand's turn on the grip looks right with the game's fingers (no curl with Animated arms off).
- Whether any unflagged action (an ammo check, a melee) shows the target's place while the hand is off the gun.

## Round 64 (2026-11-29): a fitted grip with no grip node on the harness's Liberator

Branch `round64-grip-nodes`, from main at b2d07ef. **The mod is not changed**; the harness lever is.

### What the harness showed

`~/.cache/tfp-grip63/`: the lever fitted `Vertical Grip (slot 1, f9df21c8e52cac95, in place of the default)` to an
AR-23 Liberator (`loadout.out`), and from 06:35:24 every `Grip: hand:` line of `session.log` says "the game's IK target
stays on the gun's own IK_left: the hand holds the gun's own node, where the game's IK already is" (`TFP_GIK_GUN_OWN`:
`gik_choose` found no attachment unit with a node named 67C94E4B). The user's own BR-14 Adjudicator in the same session
(06:35:16 to 06:35:20) was held on its grip, 0.101 m from the gun's own node. Animated arms was off, and with the drive
off the units line is not written, so that session cannot say what the grip unit was.

### Diagnosis: the lever built a one-node stand-in; the grip itself has the node

- **The grip asset has the node.** `f9df21c8e52cac95` is the name hash of
  `content/fac_helldivers/equipment/attachment/underbarrel/standard_verticalgrip.unit` (filediver's listing of
  HellForge's game folder, build 25480438). The bind-pose dumper of round 36 run on that data: 13 nodes, `IK_left`
  (67C94E4B) node 8 at (+0.0779, -0.0146, +0.0587). The same name and hash as every other gun and grip; no other
  hash, no sub-unit. The arm drive's own comment (`src/arm_drive.h`, "13 nodes, grip node 8") is this unit.
- **The unit the game fitted did not.** The lever run of 2026-11-27 (`runs/20261127-192952-mods-hellforge`, Animated
  arms on, so the units line is there) has, for the lever's Liberator, `[4] on [0] node 11 (7950e36e)
  0000000000000000, 1 nodes, no grip node`, and for the lever's BR-14 the same at node 14: **one node**. The user's own
  BR-14 in that session: `14 nodes, grip node 8`; the Liberators of the runs of 2026-11-25: `14 nodes, grip node 8`
  (the flashlight vertical grip: 14 nodes, IK_left node 8). Node 11 of the Liberator (`assault_rifle.unit`, 43 nodes)
  is its `attach_underbarrel` (7950E36E), so the stand-in sits on the right slot; the defaults beside it (magazine 18
  nodes and so on) are their full units.
- **Why.** The lever loads the weapon's package (`dbd9381f9ea9788f`) and spawns with the customization list. The
  standard vertical grip's unit is in other packages (`64f56a84b883af7d`, `ca8d89f4fb0ce5ef`, `fc5b6bff0db90aab`), which
  nothing loaded; the game's own loadout loads them ("The game finds the package of a vanilla attachment's unit",
  HellForge SDK content.md). A unit not resident is fitted as a one-node unit. The magenta of the lever's pieces is a
  separate matter (materials, HARNESS.md).
- So a real foregrip does not lack the node: every vertical grip of the game carries it (below), and the user's game
  loads them. No fallback node is needed, and none is added: a guessed hand place on a stand-in would be wrong on the
  real unit.

### Which attachment units carry IK_left (build 25480438, `tools/harness/attachment_units.json`)

| Unit | Nodes | IK_left | On the Liberator: from its own IK_left | Packages (HellForge loads) |
|---|---|---|---|---|
| `underbarrel/standard_verticalgrip` (`f9df21c8e52cac95`, the lever's "Vertical Grip") | 13 | 8 | 0.124 m | 3 (`ca8d89f4fb0ce5ef`, the SG-8P's) |
| `underbarrel/flashlight_verticalgrip` (`9549ff64ba3fd5a1`) | 14 | 8 | 0.136 m | 1 (none) |
| `underbarrel/advanced_verticalgrip` (`177863efec0c9807`) | 17 | 11 | 0.100 m | 1 (none) |
| `underbarrel/45degree_verticalgrip` (`ce5a33e0063824f1`) | 16 | 10 | 0.084 m | 1 (none) |
| ten units filediver has no name for (11 to 40 nodes: the 11- to 14-node ones likely angled grips or fore-ends, the larger ones guns; not identified) | | 6, 8, 11 or 12 | | 3 of them |

No magazine, muzzle, optic, bayonet, flashlight or laser unit carries it (138 attachment units read). The distances
are the bind poses on the Liberator's `attach_underbarrel` (0, 0.245, 0.035; turned 180 degrees about the long axis),
against its own `IK_left` node 15 at (-0.074, 0.132, 0.051).

### What changed (the lever)

- `tools/harness/attachment_units_gen.py` makes `attachment_units.json`: every attachment unit and every unnamed unit
  with IK_left, its nodes, IK_left, packages, and which of them HellForge's `load_package` takes
  (`mappings/references.json`).
- `levers.py loadout`: the customization is read first (`K.customization` also returns the named items' ids), each
  named attachment's unit is made resident through the packages holding it (HellForge's first, then those the game may
  already hold), then the spawn. None resident: refused, "the game would fit a one-node stand-in with no grip node",
  unless `--stand-in`. The result's `units` gives the unit, its nodes, grip node and package; the phase summary says
  it.
- Tests (`tests/test_harness_levers.py`): the order (customization, the grip's package, spawn), the refusal with
  nothing spawned and each package tried in order, `--stand-in`, a package the game holds, no attachment named, a
  unit the table lacks, and the table's grip nodes. They fail on the old lever and with the package step removed.

### What is left

- In the game: `levers.py loadout primary "AR-23 Liberator" --grip` should now say `units: ... package
  ca8d89f4fb0ce5ef, grip node 8`, and with Animated arms on the units line `13 nodes, grip node 8`; with it off the
  `Grip: hand:` line should say held by the game's IK, about 0.12 m from where the game keeps it. Whether HellForge
  loads `ca8d89f4fb0ce5ef` mid-mission and whether the grip then draws textured are not known.
- The flashlight, advanced and 45-degree grips cannot be fitted by the lever unless the game already holds their
  package (no package HellForge knows holds them).
- With Animated arms off the mod writes no units line (`tfp_arm_drive_grip_units_line` needs the drive's frames), so a
  session like 06:35 cannot say which unit was fitted. A units line from `gik_choose` would have settled this round
  from the log alone; left for a mod round.
