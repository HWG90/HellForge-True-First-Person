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

## Round 67 (2026-11-29): the hand that is drawn, measured; the left arm reached onto the grip with Animated arms off

Branch `round67-visible-hand`, from main at df37514. **Nothing here has run in the game.** The version is not changed.

### What the user saw

"still not grabbing the grip" (the third report), on main (rounds 63 and later), with Animated arms off and on. Session
`2e2d1548f57c4bb3a7e151128d637187` said every second, Animated arms off, `Grip: hand: the game's own arms (Animated arms
off), held by the game's IK, its target (the gun's own IK_left) moved onto the fitted grip: 94 of 94 frames ... 0.101 m
from where the game keeps it`, and with Animated arms on `Grip: ... on the grip`, the body's hand 0.000 m from it, and `as
drawn at the hip ... the hand 0.000 m from the grip, turned 0.0 degrees`.

### Why the log said held: nothing in it measured the drawn hand

- `Grip: hand: held by the game's IK` counted writes of the gun's own IK_left local. It never looked at a hand.
- The gate and the Grip line's "the body's hand 0.000 m" are of the third-person body's `l_hand`, which was already on
  the BR-14's vertical grip node before round 42b existed (soak 43): it takes the attachment node by its own route.
- `as drawn at the hip` read rig node 13 straight after this mod had written node 13 onto that same pose, before the
  draw was forwarded: 0.000 m and 0.0 degrees by construction.
- With Animated arms off no line read the rig's hand at all. The one picture after round 63 (`~/.cache/tfp-grip64/`,
  harness, Liberator with the real Vertical Grip, the log saying held 0.124 m all the way) has the glove by the
  magwell, not forward on the grip: the game's own first-person arms do not follow the moved IK_left (or not this one).

### Which arms are drawn (from the code, unchanged)

In the native first-person view (camera kind 6, Stable and Bodycam alike, outside Bodycam's head-camera stretches) the
arms on screen are the first-person rig `fp_cha_avatar` (`s->viewmodel`) with the armour's sleeve and glove units
(appearance slots 6 and 7) evaluated on its world matrices; every proof (`prove`) needs the camera on the rig's eye.
With Animated arms off their pose is entirely the game's; with it on the drive writes 42 rig joints at the primary draw
and the reach then writes nodes 10, 12, 13; both are put back after the draw (round 13).

### What the evidence decides, and what it does not

- For Animated arms off the harness picture shows the game's own arm off the grip while the IK target was moved: the
  target alone does not do it (the rig's IK follows another target, its target is reset by the gun's animation before
  the IK reads it, or the rig has no live hip IK). Rig joint writes at the primary draw do reach the screen (feel.21's
  bend, the arms in sprint, reload and ammo check). So the step for Animated arms off is the one the drive already
  takes with Animated arms on: the rig's left arm reached onto the grip at the primary draw.
- For Animated arms on that is already done, and the user still sees the hand off the grip (and saw it in the round 42
  keep test). Either something re-poses the hand after the hook (inside the draw), or the glove follows another copy
  of the pose, or the hand is on the grip and looks wrong (its turn, its fingers). Nothing measured so far can tell
  these apart; the probe below can, in one session.

### What changed

1. **The probe** (`TfpArmDriveVisible`, `tfp_arm_drive_visible_take`, `tfp_arm_drive_visible_line`,
   `tfp_arm_drive_after_draw`; reads only). In every primary draw of the native view of the local player's rig, both
   modes: the fitted grip node (`gik_choose`'s, the one the game's IK target goes to), and rig node 13 and the glove's
   bone on it (each arm unit's node linked to rig node 13, else the one named as it) against that node at three points:
   the hook's entry (the game's pose, before any write), after this mod's writes (as the draw is forwarded), and once
   the draw returned (`src/render_slot.c` calls `tfp_arm_drive_after_draw` in its `__finally` for every draw the hook
   acted on, before the put-back). At the entry also the rig's hand from the gun's own IK_left where the game keeps it,
   and whether the gun's IK_left still holds this mod's record or the game wrote it since; once drawn, the hand's
   offset from the grip along the camera unit's right, up and forward (to set against `drive.py shot`). Every unit is
   proven again before each point (`unit(ref) == object`). Two lines once a second:
   `Grip: visible hand: <mode>; the rig's arms are drawn (the camera on its eye); the rig's left hand (node 13) from the
   fitted grip's node: at the hook's entry (the game's pose) X m (least to most), after this mod's writes Y m (...), once
   the draw returned Z m (...) (moved after the writes on N frames); reading: <one of the readings below>` and
   `Grip: visible hand, glove and gun: the glove's bone on the rig's hand from the fitted grip's node: ... ; at the entry
   the rig's hand is ... from the gun's own IK_left where the game keeps it; the gun's IK_left at the entry: K frames
   still this mod's record, W rewritten by the game; once drawn the hand is ... m right, ... m up, ... m forward of the
   grip as the camera sees it`.
   Readings, first that applies: "the draw moves the hand after this mod's writes (an IK or pose inside it): writes at
   the hook cannot hold it" (over half the frames more than 1 cm from where the writes left it); "the glove's bone is
   not where the rig's hand is: the drawn glove follows another copy of the pose" (more than 1 cm); "on the grip as drawn
   (if the screen shows it off: its turn, its fingers, or another pose drawn)" (within 2 cm all second); "off the grip,
   nothing of this mod moved the arm: the game's pose does not follow the moved IK_left"; "off the grip as drawn on some
   frames (easing, an action, or a reach not taken)".
2. **The fix, Animated arms off** (`reach_alone`, `tfp_arm_drive_set_visible_hand`): on each primary draw of the alone
   path, after `gik_frame`, the drive's own two-bone reach (`tfp_offhand_step`) runs on the game's own locals of rig
   nodes 10, 12, 13 towards the fitted grip's node in node 7's frame (the rig's presentation root, which nothing of this
   mod writes), and the fingers close round it by the reach's weight (`tfp_grip_fingers_close`; the straight thumb on a
   vertical grip with the Foregrip thumb option Straight). Only the joints that differ are written, through the same
   setter and bookkeeping as the drive, and the rig and its arm units refreshed; the gun is not touched (the socket is
   not written, so the eye the game seats by it does not move). Put back exactly after every draw (`restore()`, the
   render answers true). Wanted only with the grip option on, two hands, the gun on the rig, a fitted grip node, no
   reload the game flags and no hold; eased in and out at the reach's own rate (`TFP_OG_EASE_S`, its turn limits);
   another camera, a refusal, the option off or a gap of more than 250 ms puts everything back at once and starts the
   reach again (`grip_clock`, shared with the drive's reach; a change between the two modes also starts it again). The
   binding (`bind`) is made in the alone path for the map, the finger joints and the arm units; it writes nothing.
   The hook is kept in with Animated arms off unless both `game_ik_off.txt` and the new `visible_hand_off.txt` are
   there. `visible_hand_off.txt` beside the DLL: round 63's behaviour (the IK target alone), to compare.
3. **Animated arms on**: unchanged; the probe says whether its reach shows.
4. **The log's words.** `Grip: hand:` is now `Grip: IK target: Animated arms off: the game's IK target (the gun's own
   IK_left) moved onto the fitted grip: ... (the target only: whether the drawn hand follows it is the visible hand
   line's)`; "held by the game's IK" is gone. The Grip line's state "on the grip" is "the reach wrote the rig's hand on
   the grip"; "as drawn at the hip" / "while aiming" are "as written at the hip" / "as written while aiming".

### Tests (`tests/arm_drive_test.c`)

The fake engine now evaluates the rig (its own links) and the glove (on the rig's worlds) for these tests
(`evaluates_rig`, `evaluates_glove`), so the probe reads what a renderer would. `test_visible_hand_alone`: the gun's
own IK_left on the rig's static hand, a vertical grip 0.126 m ahead. Round 63 alone (the reach off): nothing of the rig
written, the drawn hand 0.126 m off at every point, the reading "the game's pose does not follow the moved IK_left",
the IK target line without "held by". The reach on: the drawn hand on the grip in 13 frames of 16 ms, never more than
0.03 m a frame, only nodes 10, 12, 13 and the finger joints written, the rig's locals the game's own bit for bit after
every draw, the straight thumb, the glove's bone on the grip once drawn, the camera offset 0; a reload eases it back
in 13 frames and then nothing is written; a hold, a handgun, another gun: the same; another camera, the grip option
off: back at once; `game_ik_off`: the reach alone still holds it and the IK_left is the game's; a freed rig is never
written. `test_visible_hand_probe`: a draw that puts the game's hand back after the writes reads as re-posed inside
the draw; a glove not evaluated from the rig reads as another copy; the game rewriting the gun's IK_left each frame is
counted; no fitted grip is one line; Animated arms on is counted as the drive's frames. Every earlier arm-drive test
passes, with the reworded lines.

### Proving it live with the harness

1. `bash build.sh --feel`; `tools/harness/session.sh up` (installs `dist/true-first-person-feel` with a backup and
   launches through the Bingus harness to a solo difficulty 1 mission). Animated arms off (the Locked view tab, or
   `arms_off.txt` beside the DLL).
2. `python3 tools/harness/levers.py loadout primary "AR-23 Liberator" --grip` (round 64: the result's `units` must say
   `underbarrel/standard_verticalgrip from package ca8d89f4fb0ce5ef, grip node 8`).
3. Stand still at the hip 5 s; `python3 tools/harness/drive.py shot ~/.cache/tfp-grip67/off-hip.png`. In the mod log
   (`logs/sessions/<id>/mod-goose.true-first-person.log`): `Grip: visible hand: Animated arms off (... reach in force N
   of N frames, N all the way) ... once the draw returned 0.00x m ...; reading: on the grip as drawn`, and the glove
   line's bone within 0.02 m. The shot should show the glove on the vertical grip.
4. `drive.py run "key r"` (reload): the visible hand line's reach frames drop and come back after it.
5. Switch Animated arms on (the option) and repeat 3 with `on-hip.png`: the reading for the drive's reach.
6. Compare: `visible_hand_off.txt` beside the DLL and a fresh session: the reading "off the grip, nothing of this mod
   moved the arm", entry about 0.12 m.
7. `tools/harness/session.sh down`.

What the readings decide next: "on the grip as drawn" with a shot off the grip: the screen is not drawn from this pose
or the hand's turn is wrong (compare the camera offset with the shot). "The draw moves the hand after this mod's
writes": the hook is too early; the next round must change the rig's IK target itself (script slot +0x270 / +0x288 on
chain 0C92A44D, game+0x823149's way) instead of writing joints. "The glove's bone is not where the rig's hand is": the
glove's own locals must be written as well. `W rewritten by the game` near the frame count: the gun's animation resets
IK_left every frame, which is why the IK target alone never showed.

### Only the game can show

- That the reach shows with Animated arms off (the bet: writes at the primary draw show there as in sprint and reload).
- Why the drive's reach does not show with Animated arms on: the probe's reading.
- How the glove looks on the grip (the reach copies the grip node's turn onto rig node 13; the round 42 keep test put
  it there too and the user did not see a grip).

## Round 67b (2026-11-29): the probe ships; the reach with Animated arms off is a test file

Same branch, after main (rounds 64 to 66, 0.7.0) was merged in. **Nothing here has run in the game either.** The
version is not changed.

### Why

A check of round 67 found three faults in the reach with Animated arms off (`reach_alone`): it had no gate on the
game's own hand and never let go by distance, so it would have held the hand on the grip through every left-hand
action the game does not flag (an ammo check or inspect, a melee, a throw or stim with put-away off, climbing,
emotes); it writes rig node 13 at the primary draw, the same mechanism that already does not show with Animated arms
on, so it is likely not to show here either; and it was on by default. The decision: the probe ships, the reach does
not by default.

### What changed

1. **The reach is a test.** It runs only when a file `visible_hand_on.txt` is beside the DLL (read once at the start,
   feel build). Without it `reach_alone` returns before anything (not even its clock runs), so Animated arms off is
   round 63's: only the gun's IK_left (the game's IK target) is moved onto a fitted grip, nothing of the rig is
   written. `visible_hand_off.txt` is gone (no longer read).
2. **The hook stays in with Animated arms off for the probe**, also with `game_ik_off.txt` (round 67 left it out when
   both test files were there). The alone path no longer needs the IK target or the reach on; it needs the grip
   option on. With nothing to move it binds (reads), measures and writes nothing.
3. **The let-go (file on).** At the hook's entry the probe now keeps this draw's game pose of rig node 13 from the
   fitted grip's node and from the gun's own IK_left where the game keeps it. When both are more than
   `TFP_ARM_VIS_LET_GO_M` (0.25 m; at rest the hand is some 0.12 m from a vertical grip and on the IK_left; not
   measured counts as far) the reach is not wanted that frame: it eases out like every other let-go, writes nothing
   once out, and takes the hand again when the game brings it back. Counted as `let_go`.
4. **The probe's log volume.** `tfp_arm_drive_visible_parts`: both "Grip: visible hand" lines only in a second with a
   fitted grip node; a second with none says the one "no fitted grip node" line when that starts, then nothing until a
   grip is back. The reach's put-back after every draw is counted apart (`reach_restores`), so the once-a-second
   "Arms:" line still comes with Animated arms off only when something changes, as on main.
5. **The hand's turn is measured.** The first line now has `turned from it: at the entry A deg (least to most),
   written B deg (...), drawn C deg (...)`: the angle between rig node 13's basis and the fitted grip node's at the
   three points. The point labels are shorter to keep the line under say()'s 700 (`at the entry (the game's pose)`,
   `written`, `drawn`), the "the rig's arms are drawn (the camera on its eye)" clause left the measured line (it is
   always so when measured), and the reach's mode says `let go on N (the game's hand over 0.25 m from grip and
   IK_left)`. A new reading, before the last: "off the grip: the game has the hand away from it (an action it does not
   flag), so the reach let go" (let go on over half the frames).
6. **The start-up lines say what is true**: "Arms: off: the first-person rig's arms are the game's own pose and nothing
   of the rig is written; on a fitted grip only the gun's IK_left (the game's IK target) is moved onto the grip (round
   63)" without the file (or "...the gun's IK_left stays the game's too (game_ik_off.txt)"); with it "...except the left
   arm: visible_hand_on.txt reaches it (nodes 10, 12, 13 and the fingers) onto a fitted grip at the primary draw and
   puts it back after the draw; ..."; with grip_off.txt "...nothing of the rig is written". The Grip and render-hook
   start lines say the same; "Test: visible_hand_on.txt: ..." when the file is there.
7. **`tools/harness/hand_check.py`** reads the probe lines of a session (or of `--window FROM-TO` stretches) and prints,
   for each mode seen (Animated arms on; off, the reach off; off + visible_hand_on.txt), the seconds with a grip, the
   drawn hand's distance and turn (median, most), the game's hand at the entry, the seconds the reach let go, the
   glove, the gun's IK_left rewritten by the game, the camera's offset and the readings counted.

### Tests

`tests/arm_drive_test.c` `test_visible_hand_alone`: without the file the rig is never written, the drawn hand stays
0.126 m off, the turn is measured (51.9 degrees from the vertical grip's node at all three points) and no put-back is
counted; with `game_ik_off` as well the probe still measures 10 of 10 draws and neither the rig nor the gun's IK_left
is written. With the file: the reach takes the hand in 14 frames (the first frame starts its clock and writes nothing),
turned 0.0 degrees once drawn, its put-backs counted as `reach_restores` and none as `restores`; an un-flagged action
(the game's own shoulder turned 70 degrees, the hand 0.598 m from the grip and the IK_left, no reload flag): let go on
40 of 40 frames, nothing written after 16, the drawn hand the game's, the new reading; the game's arm back: on the grip
again, no let-go. Reload, hold, handgun, camera, other gun, option off and freed rig as in round 67.
`test_visible_hand_probe`: the lines to say (`tfp_arm_drive_visible_parts`): a grip 2 and 2; none 1 then 0; no draw
measured 0 and nothing changes; none after a grip 1 again. `tests/test_harness_visible_hand.py`: hand_check.py reads
the lines the C test prints (both parts, the three modes, no grip, windows, the exit code).

### Reading the probe live (harness)

1. `bash build.sh --feel`; `tools/harness/session.sh up` (installs `dist/true-first-person-feel` with a backup,
   launches through the Bingus harness to a solo difficulty 1 mission). The mod log is
   `logs/sessions/<id>/mod-goose.true-first-person.log` (hand_check.py takes the newest by default).
2. `python3 tools/harness/levers.py loadout primary "AR-23 Liberator" --grip` (the result's `units` must say
   `underbarrel/standard_verticalgrip from package ca8d89f4fb0ce5ef, grip node 8`).
3. **Animated arms on** (the option on). Stand still at the hip 5 s, `python3 tools/harness/drive.py shot
   ~/.cache/tfp-grip67/on-hip.png`, then `drive.py run "key r"` (reload) and 3 s still. Note the stamps of the still
   stretch. `python3 tools/harness/hand_check.py --window FROM-TO`: under "Animated arms on" the drawn distance and
   turn, the glove, the reading. This is the one that tells why the drive's reach does not show: "the draw moves the
   hand after this mod's writes" (the hook is too early), "the glove's bone is not where the rig's hand is" (the glove
   follows another copy), or "on the grip as drawn" with a shot off the grip (its turn: compare the turn and the
   camera offset with the shot).
4. **Animated arms off, no file** (the option off, live). The same 5 s, `off-hip.png`, reload. hand_check.py: under
   "Animated arms off, the reach off (round 63)" the entry and drawn distance alike (about 0.12 m), the turn, the IK_left
   "rewritten by the game" count (near the frame count: the gun's animation resets it every frame, which is why the IK
   target alone never shows), the reading "off the grip, nothing of this mod moved the arm". No rig joint is written: the
   "Arms:" line does not come every second.
5. **Animated arms off + `visible_hand_on.txt`**: `tools/harness/session.sh down`; `touch
   "$HF/mods/true-first-person/visible_hand_on.txt"` (`$HF` as in session.sh; `up` copies only the DLL, the manifest and
   settings.json, so the file stays); `session.sh up` again (the file is read at the start: the start-up line must say
   "visible_hand_on.txt reaches it" and "Test: visible_hand_on.txt"), the loadout lever, Animated arms off. The same 5 s,
   `off-reach-hip.png`, then a melee (`drive.py run "key v"`, the default melee key), an ammo check (its key in the
   game's bindings) and a reload, 3 s still after each, a shot during each if it can be timed. hand_check.py: under
   "Animated arms off + visible_hand_on.txt" "on the grip as drawn" while still and let go in the seconds of the melee
   and the ammo check, back after; `--window` on each action prints the entry distance the let-go saw. The shot decides
   whether the written hand shows.
6. `tools/harness/session.sh down`, then `rm "$HF/mods/true-first-person/visible_hand_on.txt"` (the mod list goes back;
   the file would otherwise switch the reach on in every later feel session).

What decides next: if step 5's shot shows the glove on the grip, the reach can be considered for a default later, with
the let-go's threshold checked against the step 5 actions' entry distances; if it does not, the next round changes the
rig's IK target itself (round 67's "What the readings decide next").

## Round 68 (2026-11-29): the hand's turn is not why; no write of the rig's left arm at the primary draw is drawn

Branch `round68-grip-pose`, from main at 1b1fb6d. Three harness sessions (AR-23 Liberator with the real Vertical Grip,
`levers.py loadout ... --grip`, `grip_node 8` in every one). The version is not changed.

### The task, and what the run found instead

The task was to turn the hand: round 67's probe had the drawn hand on the grip's node 8 (0.000 m, 0.2 degrees) and the
user's picture had it palm up with the fingers open, so the node's frame looked like the wrong frame for a hand. To see
the hand the Liberator was moved into the middle of the screen (a placement of 34 cm right, 25 forward, 16.5 up and 35
degrees of yaw: the editor, live, in session 1; the same written to the user's `settings.json` for sessions 2 and 3; the
user's files put back byte for byte afterwards), and a live lever (below) let the hand's written pose be changed once a
second inside one session.

- **Session 1** (Animated arms on). The written pose was changed three times while the gun and the camera stayed still:
  the node's own frame; palm up (the hand's X along the gun's forward, its back down); fingers up the handle (X up the
  handle, its back to the gun's left). Each time the probe read the rig's node 13 and the glove's bone on the new pose
  once the draw returned (written and drawn 0.000 m, 0.0 to 0.3 degrees from the pose; the entry, the game's pose, 56.8
  and then 117.3 degrees from it). The three pictures show the same hand in the same pose: the left glove behind
  the vertical grip, between it and the trigger guard, fingers straight and pointing away from the camera (up on the
  screen). That is where the game's own pose has it (projected through the camera's frame: within the error that the
  grip's own projection shows), not where any of the three writes put it (the node's own frame would have the wrist
  7.8 cm to the gun's left of the handle, nearer the camera than the grip).
- **Session 2** (Animated arms on, `arms_live_keep.txt`: the written joints left in the rig to the next frame, as before
  round 13). The same three poses, the same three identical pictures.
- **Session 3** (Animated arms on, `arm_bend.txt`: the drive turns l_shoulder, rig node 10, 70 degrees at the primary
  draw; `Arms: +30 frames driven` every second). The left arm on the screen is the game's, unchanged.

So the user's words ("the arms look no different on or off") are exactly right: in this build nothing the arm drive or
the alone reach writes into the first-person rig at the primary draw reaches the picture, kept to the next frame or
not, whatever the hand's turn. Round 67's probe reads the rig's CPU matrices (the world array the drive writes and
`World.update_unit` evaluates), and those are not what the renderer skins the arms from in that frame. No turn or finger
rule can make a grip by this road, so this round does not change the default turn. What the screen is skinned from
(the animation's own bone matrices, sent to the renderer before the world render the hook sits in, is the likely one;
the placement, which the pose helper writes during the game's own update, does move the arms and the gun) is for the next round: the hand has to be posed where the
animation is (the rig's IK target in the animation's own state, round 67's "script slot +0x270 / +0x288 on chain
0C92A44D, game+0x823149's way"), or the bone matrices the renderer gets have to be found and written.

Pictures (`~/.cache/tfp-grip68/`): `s1-node-a.png` (the first placement, hand off screen), `s1-node-b.png` (node frame),
`s1-palmup.png`, `s1-up.png` (session 1; `cmp1.png` the three side by side), `s2-node.png`, `s2-palmup.png`, `s2-up.png`
(session 2; `cmp2.png`), `s3-bend.png` (session 3; `cmp3.png` against `s2-node.png`). In the repository:
`docs/design/specs/img/round68-hand-writes.jpg` (80 KB): node frame, palm up, fingers up (session 1) and the 70-degree
shoulder bend (session 3). The session logs are `session1.log` to `session3.log` beside them.

### What the frames line showed (session 1, in the gun root's frame: X right, Y forward, Z up)

- The fitted grip's node 8 on the Liberator: X(0.49 0.87 0.01) Y(-0.08 0.05 -1.00) Z(-0.87 0.49 0.09) at
  (-0.078, 0.230, -0.023): the same turn as filediver's standard_verticalgrip on the BR-14 (`tests/fp_hand_bind.h`). The
  node's frame is what round 36b took it for (a hand on the left of the handle, fingers forward round its front, palm to
  the right); it was never shown.
- The game's own hand at the entry: X(0.69 0.69 0.19) Y(0.61 -0.42 -0.67) Z(-0.38 0.58 -0.72) at (-0.061, 0.099,
  -0.058): 13 cm behind the node, 56.8 degrees from its turn. That is the hand on the screen.

### What changed

1. **The probe says what it measures.** The reading "on the grip as drawn (if the screen shows it off: ...)" is now
   "on the grip in the rig's matrices once the draw returned (not what the screen shows: round 68)"
   (`tfp_arm_drive_visible_line`; `tools/harness/hand_check.py`'s comment). The lines and their numbers are unchanged.
2. **A frames line** (`tfp_arm_drive_visible_frames_line`, `TfpArmDriveVisible.frame`, `has_frame`): once a second with
   the two visible-hand lines, `Grip: frames in the gun's (X right, Y forward, Z up): node X(..) Y(..) Z(..) @(..); hold
   ...; hand entry ...; hand written ...; hand drawn ...; camera ...`, the last frame of the second, each matrix in the gun
   root's frame. With it a picture can be checked against the pose by projection.
3. **A pose for the hand on a grip** (`src/grip_pose.h`, not on by default): the grip frame G from the handle's axis (the
   node's -Y) and the gun's forward (R, F, U), the hand a fixed pose in G (X, Z, the wrist's place, the finger curls, the
   thumb's turn), `tfp_grip_pose_k` the change K from the node's frame to the hand's. `tfp_arm_drive_set_grip_pose`
   (NULL: the node's own frame, the default and every earlier round's behaviour) applies K to the target of both
   reaches (the drive's `grip_target`, the alone `reach_alone`) and to the probe's hold; the fingers then close to the
   pose's curls and to the handle carried into the hand's frame (`TfpGripFingers` now carries its curls, thumb turn and
   handle axis; `tfp_grip_fingers_find` sets them to the constants, so nothing changes without a pose). The node's own
   frame as a pose is `TFP_GRIP_POSE_NODE`.
4. **The lever** (feel build, a test): `grip_try.txt` beside `locked_view.json`
   (`%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson`), read once a second: 9 to 14 numbers (X along R F U, Z along R F U,
   the wrist from the node along R F U, then the curls of pinky ring middle index and the thumb's turn), `Test:
   grip_try.txt: the hand's pose ...` when it changes; `node`, anything else or no file: the node's own frame. For the
   round that finds a write the screen shows: the pose can then be tuned in one session.

### Tests

`tests/offhand_grip_test.c` `test_grip_pose`: on the vertical grip's node G is within 6 degrees of the gun's axes (the
handle stands 5.4 degrees off square); `TFP_GRIP_POSE_NODE` gives K = identity within 0.1 degree and 1 mm; a pose's hand
(X up the handle, Z made square, the wrist where the pose says); K carries the node to the hand in another frame; the
handle point and direction carried into the hand's frame land where they were; an angled grip leaning 30 degrees leans the
hand 30 degrees; a handle along the gun is refused; `tfp_grip_fingers_find` starts the fingers' targets at the
constants. `tests/arm_drive_test.c` `test_visible_hand_alone`: the reworded reading, the frames line (all six frames,
under 690 characters, the hold the node without a pose, the drawn hand on it); with a pose (fingers up the handle, the
wrist 2 cm left) the reach turns the hand to it and the probe measures against it, still put back after every draw;
NULL goes back to the node's own frame. `tests/test_harness_visible_hand.py` reads the reworded reading.

### Only the game can show (next round)

- Where the renderer's arm bone matrices come from and when they are made, and a write that reaches them (or the
  rig's IK target in the animation's state). Until then neither Animated arms nor the reach changes the arms on screen,
  which also means every earlier "the hand is on the grip" in the log was of matrices that were not drawn.
- With such a write: the grip pose, tuned with `grip_try.txt` (the starting point for a vertical-grip hold: fingers
  forward round the handle's front, `TFP_GRIP_POSE_NODE`, the node's own frame, which is a sound hold on paper).
