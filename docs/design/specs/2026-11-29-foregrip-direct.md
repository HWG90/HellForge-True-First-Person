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

## Round 69 (2026-11-29): the write point the screen shows: before the render preparation

Branch `round69-arm-pose`, from main at 1b1fb6d with round 68 cherry-picked. Five harness sessions (the fourth crashed in
the lever's loadout before the view was on, below). The version is not changed.

### Where the frame's poses go to the renderer (game.dll and the exe of build 25480438, read offline)

The game's own order in one frame (game.dll main update 0xab5000, then the native render 0xab7680, which the engine calls
after the Lua `render` callback; `NATIVE`: the exe's engine tables, root `*(game+0x3326308)` = exe+0x27c8d80):

| Where | What | Engine call |
|---|---|---|
| game+0xab61e3 | `World.update_animations` of the main world (`G+0x10e8`) | WorldAPI (root+0x08, exe+0x27cab40) slot +0x3f0, exe+0x333dc0 → exe+0x1b0670 |
| game+0xab621a | a game job over the animated units (0xab41f0) | |
| game+0xab6235 | `World.update_scene` of the main world | WorldAPI +0x420, exe+0x334120 → exe+0x1b0b10 |
| game+0xab6250 | `World.update` of the second world (`G+0x1118`) | WorldAPI +0x3e0, exe+0x333bd0 (both of the above) |
| game+0xab6f11 | the first-person rig's update 0x127a420 | |
| game+0xab76e8 | the primary world's **render preparation** | application table (root+0x10, exe+0x27c9e60) slot +0x30, exe+0x318090 |
| game+0xab7700 | the second world's render preparation | the same slot |
| game+0xab7afc | the primary draw (where every write up to round 68 was made) | application table +0x28, exe+0x318150 |

The Lua names come from the exe's registration of `World` (exe+0x3ecb67 `update_animations` → exe+0x3ecf60 → 0x1b0670,
exe+0x3eccbb `update_scene` → exe+0x3ed660 → 0x1b0b10). exe+0x318090 calls the render interface (`*(exe+0x1a10208)+0x338`)
at exe+0x108780 with the world: it looks the world up in the renderer's table and either hands a 0x58-byte command to the
render thread's queue or runs the world's render update at once (exe+0x1e6220, 0x62ee70, 0x62e910, 0x62e6b0).

### What the game showed (`~/.cache/tfp-arm69/`)

A test build put the arm drive's write at any of four points, chosen live (`arm_points.txt` beside the DLL, then
`arm_write_point.txt` beside `locked_view.json`: `draw`, `anim` after update_animations, `scene` before update_scene,
`prepare` before the render preparation). The Liberator with the real Vertical Grip (`levers.py loadout ... --grip`),
moved into view as in round 68 (its idle placement 34.1 cm right, 25 forward, 16.5 up, 35 degrees yaw in the user's
`settings.json` for the session; the user's files put back byte for byte after each session).

- **Session 1** (`arm_bend.txt`: l_shoulder, rig node 10, turned 70 degrees). At the draw: the left arm on screen, the
  glove behind the vertical grip by the trigger guard (`s1-draw.png`, `s1-draw2.png` after switching back). At `anim`,
  `scene` and `prepare`: the left arm is gone from the view (`s1-anim.png`, `s1-scene.png`, `s1-prepare.png`;
  `cmp1.png`, `cmp1-zoom.png`). So the renderer does skin the first-person arms from the rig's own joints; it takes them
  after update_scene and no later than the render preparation of the primary world, and a write at the draw comes after
  that. Every arm write since feel.21 was therefore never on screen (below).
- **Session 2** (Animated arms on, the user's own option). At the draw the game's arm; at `prepare` the mod's copy of
  the body's arms and its reach: the left glove with its wrist display on the vertical grip, the upper arm filling the
  left of the view because of the moved placement (`s2-draw.png`, `s2-prepare.png`, `cmp2.png`, `cmp2-hand.png`).
- **Session 3** (the build below: `arms_prepare.txt` and `arms_off.txt`, Animated arms off). The left arm reached forward,
  the hand on the vertical grip (`s3-reach.png`); the log every second `Grip: visible hand: Animated arms off (...
  reach in force 30 of 30 frames, 30 all the way ...) ... reading: on the grip as drawn (written before the render
  preparation, the point the screen shows: round 69)`.
- **Session 4** crashed in `levers.py loadout` before the view was switched on (`helldivers2.exe+0x66d26c`, writing
  0x500000000, under lua51.dll; no render hook was in: the log has no "render hook in"; `session4-crash.txt`).
- **Session 5** (`arm_points.txt`, `arms_off.txt`, `visible_hand_on.txt`: the reach with Animated arms off, the point
  switched live in one scene): draw, prepare, draw, prepare (`s5-draw.png`, `s5-prepare.png`, `s5-draw2.png`,
  `s5-prepare2.png`; `cmp5.png`). At the draw the game's glove behind the grip, the grip itself in view; before the
  preparation the left hand closed on the grip, the grip hidden in it, the straight thumb up the receiver's side. Fire
  and reload: the reach lets go for the reload the game flags (`Grip: IK target: ... the game's action`) and the game's
  reload shows (`s5-reload.png`), then the hand is on the grip again (`s5-after.png`, `cmp5-reload.png`). A turn from
  `grip_try.txt` (fingers up the handle) changes the drawn hand (`s5-try-up.png`, `cmp5-turn.png`): the round 68 lever
  now tunes what is seen.

In the repository: `docs/design/specs/img/round69-write-point.jpg` (the bend and the reach, each written at the draw and
before the preparation).

### Earlier claims, checked

- **feel.21's "with arm_bend.txt the left arm left the view and the pistol was held in one hand"**
  (`2026-11-22-locked-view-design.md`) has no picture or log behind it. The capture of that evening
  (`work/captures/feel21-arms-2026-11-22.jpg`) shows the same arm pose in sprint, reload and ammo check, that is the
  game's own still pose, and a pistol in one hand at the hip is the game's own pose too. Rounds 68 and 69 measured the
  same bend at the same call (the primary draw) and it is not drawn. The claim was a misreading; so is round 67's "rig
  joint writes at the primary draw do reach the screen (feel.21's bend, the arms in sprint, reload and ammo check)".
- What did reach the game from the draw was what the game reads back in its next update: the weapon socket written with
  `arms_live_keep.txt` moved the camera (round 12), because the kind-6 evaluator seats the eye by it during the update.
- The script-level bend of feel.20 (`tools/harness/arm_bend.lua`, at the Lua `render` callback, which runs before the
  native render and so before the preparation) was not drawn either. Session 1 contradicts that only if the probe bent the
  drawn rig: its `find()` takes the first unit with `weapon_aim`, `attach_hand_r` and `fp_cha_avatar` nodes, and it was
  not checked that this was `s->viewmodel`. Not settled; it changes nothing here.
- Lead (b), the game's own left-hand IK (chain 0C92A44D bound to the gun's IK_left), is not needed for the hand on screen
  any more, and the moved IK_left alone still does not move the drawn hand (round 64's picture, and the draw shots of
  session 5 with the IK target moved all the way).

### What changed

1. **`src/write_point.h`** (new, pure): the drive's write point. Only the chosen point runs the drive
   (`tfp_write_point_early`); the primary draw then only forwards; once it has returned the probe reads and the game's
   values go back (`tfp_write_point_draw_end`), as when the drive wrote at the draw. A write that no primary draw followed
   goes back before the next write (or at the draw, or by `tfp_write_point_release`); a change of point between frames
   drops a stale "acted"; the reset when the hook goes in drops anything pending. The point `draw` is every earlier
   round's behaviour, bit for bit.
2. **`src/render_slot.c`**: besides the draw's slot, the wanted extra slots go in and out with it, all or none, by the
   same compare-and-swap rule, each with its contract (the call site's bytes at game+0xab61c8 / 0xab6220 / 0xab76d6, the
   function's first bytes at exe+0x333dc0 / 0x334120 / 0x318090 as before any hook and now, the engine's root and table,
   a writable slot holding the function or this mod's thunk). Each thunk acts only on its own call site's return
   (game+0xab61e9, 0xab623b, 0xab76ea), on the game thread, with the hook armed and the draw's slot still owned; the
   other calls (the second world's preparation at game+0xab7700, other code's update_scene) are only forwarded. Every
   thunk counts as in flight, so a live unload still waits for all of them.
3. **The test file `arms_prepare.txt`** beside the DLL (read once at the start, off by default): only the render
   preparation's slot goes in with the draw's, the drive writes there, and with Animated arms off the left arm's reach
   onto a fitted grip runs (as `visible_hand_on.txt` does; its let-go for a reload, a hold, a handgun, a hand the game has
   elsewhere, its put-back after every draw, are the reach's own, unchanged). With Animated arms on the drive's whole
   copy of the body's arms is drawn for the first time; it was never seen before this round and is not judged here.
4. **The experiment lever `arm_points.txt`** (all three extra slots) with `arm_write_point.txt` (read once a second), kept
   for the next rounds.
5. **The probe's reading** with an early point: "on the grip as drawn (written before the render preparation, the point
   the screen shows: round 69)" (`tfp_arm_drive_set_early_point`); at the draw round 68's words stay.
6. **The log**: `Test: arms_prepare.txt: ...` at the start, and the hook-in line names the extra slot.

### Tests

`tests/write_point_test.c` (`tests/run-write-point.sh`, 19 checks, a recorder for the drive): the draw point as before
(render, draw, after-draw, put-back; nothing to put back when nothing was written); the preparation point (written there
once per frame, the draw only forwards, put back after it, six frames); only the chosen point writes; a write with no
draw after it put back before the next (twice) and by the release; a switch of point with a write pending; a point out of
range is the draw's; an earlier point chosen with nothing written leaves the draw alone; the reset drops a stale write.
`tests/arm_drive_test.c`: the reading with the early point and back. The whole suite (93 scripts) and the 387 harness
tests pass; `build.sh --feel` builds.

### Only the game can show (next round)

- **The hand's turn on the grip**, now that it is seen: `grip_try.txt` live with `arms_prepare.txt` (session 5 showed
  the node's own frame closing the hand round the grip with the straight thumb up the receiver's side; a turn from the
  file changes it at once). Then the default.
- **The user's own placement**: every picture here has the gun moved into view; at the user's hip placement the hand and
  the forearm's path past the camera are to be seen (the forearm came from the lower right through the view with the
  moved gun).
- **Animated arms on at the preparation**: the drive's copy (42 joints, the weapon socket, the alignment) has never been
  on screen before; session 2 shows it running, with the upper arm in front of the camera at the moved placement. Its
  look in motion is a round of its own before `arms_prepare.txt` can become the default.
- Making the preparation point the default (the test file's switch the other way round), once the two above are judged.

## Round 70 (2026-11-29): a natural hold, the arm from the left shoulder; the preparation point is the default

Branch `round70-natural-grip`, from main at 898f3ae. Six harness sessions (AR-23 Liberator with the real Vertical Grip,
`levers.py loadout ... --grip`; the user's TFP files put back byte for byte after each, every test file removed). The
version is not changed.

### Why the reach's arm crossed from the lower right

A new log line once a second (`Grip: arm in the camera's (right, forward, up): ...`, below) put the rig's left arm in the
camera's frame. Round 69's placement (the gun moved into view: 34.1 cm right, 25 forward, 16.5 up, 35 degrees yaw) is a
move of the rig's presentation root, node 7, and everything that hangs from it moves too, the arms included:

| | root 7 | l_shoulder (node 10) | the game's elbow (node 12) | written elbow (round 69's reach) |
|---|---|---|---|---|
| the user's hip placement | (0.115 0.030 -0.207) | (-0.050 -0.094 -0.258) | (-0.081 0.151 -0.433) | (-0.026 0.250 -0.374) |
| round 69's moved placement | (0.341 0.029 0.041), turned 35 degrees | (0.278 -0.166 -0.010) | (0.110 0.016 -0.185) | (0.099 0.130 -0.124) |

So the shoulder chosen was the cause: the rig's own shoulder sits 28 cm right of the eye and level with it at the moved
placement (5 cm left of the eye and 26 cm under it at the user's own). The two-bone solve was right for that shoulder; its
elbow came 10 cm right of the eye, 13 forward and 12 down, and the forearm from there to the grip runs through the lower
right of the view. The hand's turn added to it: the grip node's own frame is a hand whose forearm runs straight back from
the handle, level with it, which with the gun turned 35 degrees points at the camera. The fixed pole (down, a little left
and back in node 7's frame, which the placement also turns) and the drive's alignment (not used with Animated arms off) were
not the cause: at the hip both poles gave the same elbow within 3 mm (the arm is nearly straight there).

### What changed

1. **The shoulder fixed in the camera's frame** (`TfpOffhand.has_anchor`, `anchor`; `tfp_arm_drive_set_reach_shoulder`):
   the reach with Animated arms off hangs the left arm from (-0.15 right, -0.02 forward, -0.32 up) of the eye
   (`TFP_REACH_SHOULDER_EYE`; the body's own l_shoulder measured -0.13 to -0.18, -0.10 to +0.04, -0.31 to -0.39), whatever
   the placement. The upper arm's position (rig node 10) is moved there with the reach's ease (SHOULDER_MPS) and back with
   it, the reach is measured and solved from it, and the stretch's forward move is added as before.
2. **The elbow down and out as the eye sees it** (`TfpOffhand.has_pole`, `pole`; `TFP_REACH_POLE_EYE`): round 23's pole
   (-0.35, -0.15, -0.92) taken in the camera's frame instead of node 7's. `pose_pole` (the side of the game's own elbow) is
   kept as a lever setting; tried in session 2, it bends the arm as the game's rig does, from the rig's shoulder, and does
   not help.
3. **A natural hold** (`src/grip_hold.h`, `tfp_grip_hold_natural`): the hand keeps the handle where the node's frame has it
   in the palm and is turned about the handle's axis (up to 75 degrees) and then across the palm (up to 30) until the way the
   forearm leaves the wrist points at the elbow the reach will make (`tfp_og_elbow_at`: the same stretch and pole as the full
   reach, from the anchored shoulder to the node). Its change from the node's frame is the probe's hold and carries the
   handle into the new hand's frame for the fingers. At the hip it is small (turn -3, tilt -8 degrees), with the gun moved
   into view -43 and -30.
4. **The straight thumb forward** (`TfpGripFingers.thumb_along`): the Straight thumb option lays the thumb along the gun's
   forward beside the handle (square to it, with its 10-degree lean towards it) instead of up the handle to the receiver.
   The default `thumb_along` is up the handle (the Animated arms on reach keeps that).
5. **The default** (`src/write_point.h` `tfp_write_point_want`, tested first): with Animated arms off the left hand's reach
   runs and writes before the render preparation; `arms_prepare.txt` is no longer needed (still read, changes nothing);
   `arms_draw.txt` beside the DLL puts both back at the draw with no reach (round 69's default; `visible_hand_on.txt` still
   asks for the reach there). The preparation's slot goes in with the draw's and the point follows the Animated arms option
   live (the tick). Animated arms on stays at the draw (below).
6. **The log**: `Grip: arm in the camera's (right, forward, up): root 7 axes ...; node 11 is joint 1's (parent node 10);
   entry root 7(..) shoulder 10(..) node 11(..) elbow 12(..) hand 13(..); written ...; the body's l_shoulder (..); shoulder
   ..., elbow ..., hold ... (turn T, tilt T deg), thumb ...` once a second with the frames line; the start lines say where
   the reach writes.
7. **The lever** (feel build, a test): `reach_try.txt` beside `locked_view.json`, read once a second: words `pole=hint|pose|eye`,
   `hold=node|natural`, `thumb=up|forward`, `shoulder=rig|eye`, `anchor=X,Y,Z`; a word left out is the default.
   `pole=hint hold=node thumb=up shoulder=rig` is round 69's reach.

The drive's reach (Animated arms on) is untouched: it clears the anchor, the pole and the hold every frame.

### What the game showed (`~/.cache/tfp-arm70/`)

- **Session 1** (the user's hip placement, round 69's build of this branch: the game's-side pole and the hold, no anchor):
  the hand is under the bottom edge at the hip; the arm line gave the table above. `s1-new.png`, `s1-new-down*.png`,
  `s1-old-down*.png`, `s1-actions.png`.
- **Session 2** (moved placement): the same build, new and round 69's style alike, the forearm from the lower right
  (`s2-new.png`, `s2-old.png`); the arm line showed the shoulder 28 cm right of the eye.
- **Session 3** (moved, the anchor with the game's elbow carried to it for the hold): the arm from the lower left, but the
  hold's turn clamped at 75 degrees (the carried elbow was wrong) and the hand under the grip (`s3-b-bright.png`).
- **Session 4** (moved, the build above with the eye pole and `tfp_og_elbow_at`): the forearm comes from the lower left
  like the game's own arm, the elbow below and out of the view, the hand wrapped round the vertical grip, the back of the
  hand to the gun's left, the fingers round its front (`s4-new.png`, `s4-new-hand.png`); fire then reload: the reach lets
  go and the game's reload shows, then the hand is back; melee: the gun swings away, then back; a walk and a turn keep the
  hold (`s4-actions.png`). Round 69's style in the same scene: `s4-old.png` (`cmp-moved.png`).
- **Session 5** (the user's hip placement, the default build: only `arms_off.txt`; the log: `Arms: with Animated arms off
  the left arm is reached onto a fitted grip before the primary world's render preparation ...`, the hook in with the
  preparation's slot): the forearm comes into the bottom of the view from the left, the hand on the grip under the edge
  (`s5-new.png`, `s5-new-down2.png`; round 69's style `s5-old-down.png`, its forearm straight up the middle). Reload, melee,
  sprint and rest (`s5-actions.png`): let go for the reload and the melee, held again after.
- **Session 6** (Animated arms on, the user's option; `arm_points.txt`, `arm_write_point.txt` draw then prepare, the hip
  placement): before the preparation the drive's copy of the body's left arm is drawn with its upper arm and elbow filling
  the lower left of the view and the forearm across to the grip, standing and walking (`s6-cmp.png`, `s6-cmp2.png`).
  **Not usable**: Animated arms on keeps writing at the draw (where it is not shown, the game's own arms are), so turning the
  option on changes nothing on screen, as before this round.

In the repository: `docs/design/specs/img/round70-natural-grip.jpg` (top: the gun moved into view, round 69's reach and
round 70's; bottom: the user's hip placement looking down, the same two) and `round70-animated-arms-prepare.jpg` (Animated
arms on at the draw and before the preparation).

### Tests

`tests/offhand_grip_test.c`: `test_anchor_and_poles` (an anchored arm ends on its targets with the shoulder at the anchor
plus the stretch's move, the reach measured from the anchor, the elbow on the pole's side and where `tfp_og_elbow_at` puts
it; an anchor out of reach refused; `pose_pole` bends to the pose's side, the explicit pole goes before it),
`test_natural_hold` (the handle's point in the palm kept, the limits kept, -X on the elbow as seen across the palm whenever
the slant is free, nothing turned for an elbow straight behind, refusals), `test_thumb_forward_on_bind` (the straight thumb
forward lies 10.0 degrees from the gun's forward, outside the handle, no higher up it than the body's own). `tests/write_point_test.c`
`test_default_choice` (the default above, arms_draw.txt, visible_hand_on.txt, the lever). `tests/arm_drive_test.c`: the
round 70 reach in the fake world (on the hold, the shoulder at its anchor towards the hand, the elbow below it, the arm line,
put back every draw; off again is round 69's). The whole suite (93 scripts), the 387 harness tests and `build.sh --feel` pass.

### Only the game can show (next round)

- The user's own eyes on the hold in play (only harness pictures so far), other fitted grips (angled, flashlight) and guns
  with a fore-end node, prone and crouch.
- The anchor is one fixed point: a placement far from the user's (much higher or lower) may want it moved with
  `reach_try.txt anchor=...` before a default per stance or per placement is chosen.
- Animated arms on: its copy of the body's arms would need its own shoulder rule (the same placement move carries the body's
  arms into the view) before it can be drawn.

## Round 71 (2026-11-29, `round71-live-verify`): the flicker seen, counted from the hook's side

The live check of round 70 saw, on single frames, the drawn left arm in the game's own pose instead of on the grip (the
sleeve and glove up at the trigger guard, the gauntlet off the forearm): about 5 of 170 captures in one session, 1 of 46 in
the next, 0 of 220 in the last (`~/.cache/tfp-verify71/`, `s2-fl-moved-zoom.png`, `strip1/f14-16.png`). The Cost line
gained the write point's counters (primary draws, draws without the chosen point's write, the point's calls refused, draws
off the game thread): every second 30 draws, 0 missed, 0 refused, 0 off thread, the second of a bad frame included.
`reach_try.txt put_back=next` (off by default) keeps the reach's writes in the rig past the draw and puts them back just
before the next write, on the guess that the renderer reads the joints on another thread after the draw has returned.

## Round 72 (2026-11-29): put_back=next does not cure it; the flicker is a race with the game's own work, worse under load

Branch `round72-grip-flicker`, from main at 8377e39. Four harness sessions (the Liberator with the standard Vertical Grip,
`levers.py loadout primary "AR-23 Liberator" --grip` about 9 s after the view came on, swap 2 then 1; the gun moved into
view as in rounds 69-71; Animated arms off by `arms_off.txt`; sessions 3 and 4 with `arm_points.txt` so
`arm_write_point.txt` could choose the point live). The user's TFP files were put back byte for byte after the last
session and every test file removed (`~/.cache/tfp-flicker72/restore.sh`: `RESTORED-IDENTICAL`). The version is not
changed and no default changes.

### How the frames were counted

`tools/harness/flicker.py` (new; `tests/test_harness_flicker.py`): `burst` takes consecutive captures of the game window
with nothing played (Spectacle, about 2.7 a second at 30 game frames a second, so each capture is one frame sampled from
about every eleventh); it asks the engine whether the game has the focus before every capture and never takes it (it waits,
then stops), and deletes unread any capture that is not the game window's size. `count` decides each capture by the box
right of the gauntlet (x 700-940, y 430-780 of the 1430 x 871 capture), where the game's sleeve rises to the trigger guard:
the box with its light and contrast taken out is correlated with two templates (one capture of each kind from the same
session) refined as their classes' means per 100 captures. The two kinds sit far apart (margins +-0.4 to 0.6; no capture
within 0.05 in the blocks below); every count was checked by eye on its sheet of bad frames and their neighbours. The bad
frames are of three looks: the whole left arm the game's (`img/round72-grip-flicker.jpg`, middle), and mixed ones where the
gauntlet, or the glove and gauntlet, are on the reach while the sleeve is the game's (right): the arm's appearance units
come out of one frame each on their own.

The blocks alternated the modes (`reach_try.txt` and `arm_write_point.txt` rewritten between blocks), because the rate
changes with time: with nothing else on the machine it is near 0, while the desktop or other processes keep the CPUs busy
it rises to 15-60%. To have that state at will, some blocks ran with 8 or 16 busy loops on the 16 CPUs (`load72.sh`).

### What was measured (captures with the game's own arm / captures)

| condition | before the preparation, put back after the draw (default) | before the preparation, `put_back=next` |
|---|---|---|
| s2, 600 in a row each, the machine busy by itself (load average 7-8) | 92 / 600 (15.3%) | 114 / 600 (19.0%) |
| s2, alternating blocks of 50, quiet | 1 / 300 | 0 / 300 |
| s4, alternating blocks of 100, quiet | 0 / 500 | 3 / 400 |
| s2, alternating blocks of 50, 16 busy loops | 111 / 200 (55.5%) | 104 / 200 (52.0%) |
| s4, alternating blocks of 50, 8 busy loops | 29 / 100 | 25 / 100 |

The rate followed the machine, not the mode: in the s2 runs every 10 s with 0 bad captures had the capture rate up and the
tick and the drive cheaper (`Cost:` tick 400 us mean against 550-690, the arms in the draw 60-70 us against 90-130), and both
long runs fell from 30% to 0 when the load did. (One s4 block in which the player was killed and dropped in again, and the
captures of other windows deleted unread while the user had the desktop, are not counted.)

The earlier write points (`arm_points.txt`; the reach the same, only where it is written):

| condition | after update_animations | before update_scene | before the preparation |
|---|---|---|---|
| no added load (load average 3-9), `put_back=next` (s4) | 10 / 50 | 10 / 50 | 3 / 400 |
| no added load, put back after the draw (s4) | 25 / 30 | | 0 / 500 |
| 8 busy loops, `put_back=next` (s4) | 56 / 100 | 56 / 100 | 25 / 100 |
| 16 busy loops (s3, first run; counted, the captures not kept) | 43 / 50 (next), 47 / 50 (draw) | 46 / 50 (next), 23 / 30 (draw) | 31 / 58 (next), 46 / 100 (draw) |

### What that rules out, and what it points at

- **Not the put-back racing the renderer after the draw.** With `put_back=next` the reach stays in the rig from the
  preparation until just before the next frame's write, and the rate is the same as with the put-back right after the draw,
  quiet and loaded. So it is not made the default (the task's condition), and the lever stays as it was.
- **Not a frame the write point missed.** The Cost line kept reading 30 draws, 0 missed, 0 refused, 0 off the game thread
  every second, the loaded seconds included; the probe's `Grip: visible hand, glove and gun:` line kept reading the rig's
  hand and the glove unit's hand bone on the grip once the draw had returned (written 0.000 m, drawn 0.000 m, every frame).
  So the rig's and the glove unit's own matrices hold the reach through the draw on the bad frames too; what is drawn on
  those frames comes from a copy of the pose that the mod's writes and refresh did not reach in time.
- **A race with the game's own work, which load stretches.** The new `Timing:` line (below) shows the game thread's
  spacing unchanged under load (update_animations to update_scene 3 us, to the preparation 1.1-1.2 ms, to the draw 0.1-0.2
  ms, the draw itself 0.08-0.1 ms: it only queues the frame), so what moves is work on other threads. The earlier the write,
  the more often the game's pose wins, even with no added load (20% after update_animations or before update_scene against under 1%
  before the preparation): between those points and the preparation the game evaluates the arm again, and the drawn copy is
  made from whichever of its evaluation and the mod's refresh finished last. The mixed frames say the drawn copy is made per
  appearance unit (sleeve, glove, gauntlet), each on its own: consistent with jobs on other threads that evaluate those units
  from the rig, started before the preparation and finishing before or after the mod's refresh depending on load.

### Where the frame's work is (from the live image of game.dll, dumped read-only in session 4)

The main update (0xab5000) runs update_animations (game+0xab61e3), a game job (0xab621a), update_scene (0xab6235), the
second world's update (0xab6250), then systems with dt; 0x127a420 is called twice (game+0xab6ecd with `[G+0x248b408]`,
game+0xab6f11 with `G+0x2561c40`) around a second `World.update` (WorldAPI +0x3e0 at game+0xab6f01), and the update ends with
WorldAPI +0x30 on the main world (game+0xab7646). The render preparation is not in the update: it is in the native render
function 0xab7680 (game+0xab76e8, then the second world's at +0xab7700), which runs after the Lua render callback, then the
draw. So there is a whole stretch (the end of the update, the Lua render callback) between the game's last write of the arm
and the preparation, in which the units' evaluation can be in flight.

### What changed

1. **`Timing:` line** (`src/render_slot.c` `tfp_render_slot_timing`, `src/mod_view.c`): once a second with the Cost line,
   the mean and largest time from after update_animations to before update_scene, from there to before the preparation,
   from there to the primary draw's entry, and the draw itself (game thread, the primary world; with the default only the
   last two are measured, the others need `arm_points.txt`, -1 when not measured). Reads the clock only.
2. **`tools/harness/flicker.py`** and **`tests/test_harness_flicker.py`** (above).
3. Nothing else: the default stays as round 71 left it (`put_back=draw`: the reach is put back after the draw; the lever
   `put_back=next` is kept for the next round's tries).

### Only the game can show (next round)

- Which copy is drawn: the appearance units' (sleeve, glove, gauntlet) skinning data and who fills it when. Read it, not the
  units' matrices, at the draw's return on loaded frames (the probe's glove reading is the unit's world array, which holds
  the reach on bad frames too).
- A write point after the game's last evaluation of the arm and before its appearance units are evaluated: the end of the
  main update (WorldAPI +0x30 at game+0xab7646) and after 0x127a420 (game+0xab6f11) are the candidates in the dump; or waiting
  for the game's jobs before the write at the preparation, if the engine's own join can be called there.
- Any fix needs the loaded A/B above (8 busy loops, blocks alternated) to show 0 bad frames; quiet runs do not tell.

## Round 73 (2026-11-29): the float found and fixed; the flicker not, so the reach is off by default again

Branch `round73-race-float`, from main at 61313b0. Two harness sessions (`~/.cache/tfp-race73/`; the Liberator with the real
Vertical Grip moved into view as in rounds 69-72, Animated arms off by `arms_off.txt`, `arm_points.txt` so the point is chosen
live). The user's TFP files were put back byte for byte after the last session and every test file removed
(`restore.sh`: `RESTORED-IDENTICAL`). The version is not changed.

### B, the float ("the hand, grip, muzzle attachment, and optic float off the weapon when moving")

A new line once a second, `Grip: float:`, measures every unit of the gun against where its parent's node and its own local
record put it, at the hook's entry, after this mod's writes and once the draw returned: the gun on the rig's socket, and its
attachments (and units mounted on it from elsewhere) on the gun. With the round 72 code path (`reach_try.txt tree=off`) while
strafing and turning (session 1):

| | at the hook's entry | after this mod's writes |
|---|---|---|
| attachments on the gun | 0.0000 m / 0.00 deg | 0.0000 m / 0.00 deg |
| the gun on the rig's socket | 0.0000 m / 0.00 deg | up to 0.0198 m / 5.87 deg (means 0.5-8.8 mm a second) |

**Cause.** When the hook runs, the game has already changed the rig for this frame (placement, motion) but its world matrices
are still those the gun's units were evaluated against: everything agrees. The reach then calls `World.update_unit` on the
rig (to show its arm), which evaluates the whole rig from its records: the rig, its weapon socket and the arm units move to
this frame's place, the gun's units do not. So the right hand and the socket are where they belong and the gun's units, and
the left hand reaching for the grip read before the update, are a frame of motion behind: 0 standing still, up to 2 cm and 6
degrees in a strafe or a turn. (The IK target's own update of the gun does not take part: the gun's IK_left was rewritten by
the game on 0 frames, so it is written once and never again while held.)

**Fix** (`src/arm_drive.c` `keep_gun_together`): after this mod's writes in a frame (the reach's update of the rig, the IK
target's update of the gun, the drive's frames with no joint changed), and before the reach reads the grip, every unit of the
gun that is not where its parent now puts it is updated, parents first (the gun on the socket, then its attachments, then
units mounted on it from elsewhere); a part not mounted as expected is skipped with its descendants. With the reach off
nothing of it runs. Live (session 1, the same strafes and turns): **0.0000 m / 0.00 deg** after the writes and once the draw
returned, every second (the line rounds to 0.05 mm / 0.005 deg). Screenshots mid-strafe and mid-turn, each way:
`s1-strafe*-off.png`, `s1-strafe*-on.png`, `s1-turn-*.png`, `cmp-float.png`; in the repository `img/round73-float-strafe.jpg`
(left tree=off, right fixed). It costs 5 unit updates a frame with the Liberator (its parts are never bit-exact current to
`mount_current`'s tolerance, so they are always updated; the drive's own path did the same since round 13).

Test (`tests/arm_drive_test.c` `test_gun_kept_together`): a fake engine whose update of the rig also evaluates the gun on it
but not its attachments, the rig moved 1 cm a frame after the game's evaluation: with `tree=off` the attachments 0.0100 m off
the gun and the hand 0.0100 m off the grip (the float reproduced); with the fix 0.000000 m and 0.000017 m; the reach off: no
gun unit is touched.

### A, the flicker: a race this mod's write points cannot win

The same alternating test as round 72 with 8 busy loops (blocks of 50 captures, modes interleaved; counted by
`flicker.py`'s classifier in session 1 and, where lighting changed, by nearest labelled captures in session 2, 48 labelled by
eye with 48 of 48 right left-one-out; every bad sheet checked by eye: `ab/*/bad-*.png`, `knn-*.png`):

| session | before the preparation (round 70) | after the main update's end (new: WorldAPI +0x30 at game+0xab7646, after it) | before the main update's end (new: the same call, before it) | before the preparation, 3 ms waited first (new) |
|---|---|---|---|---|
| 1 | 124 / 300 (41%) | 55 / 300 (18%) | | 150 / 150 (100%) |
| 2 | 113 / 300 (38%) | | 69 / 300 (23%) | |

(`img/round73-flicker.jpg`: a good frame, a mixed one, a whole bad one, a 3 ms one.) What it shows:
- **Waiting is worse, every time.** With 3 ms between the hook's entry at the preparation and the write, all 150 frames show
  the game's own arm. So the drawn copy of the arm is taken by work on another thread that is already running when the game
  thread reaches the preparation; the earlier the write lands, the more often it is in the copy.
- **Earlier is better only down to the game's last write of the arm.** At the main update's end (after the first-person rig's
  update 0x127a420) the rate is about half the preparation's; before update_scene and after update_animations it was worse
  (round 72), because the game poses the arm again in between.
- **No point is free of it.** Even before the main update's end, the latest call the game makes before the copy that this
  mod can hook through a table slot, 23% of frames under load. The copy therefore starts at or before that call, so with no
  code patch inside the game's own update the race stays. Round 72's other leads are what remains: a write straight after
  0x127a420 (game+0xab6f11, a direct call: a code hook), or finding and waiting on the job that copies the arm.

### Default chosen

The reach is **off by default again**: Animated arms off is round 63's (the game's IK target alone, at the draw, no extra slot;
`src/write_point.h` `tfp_write_point_want`, tested first in `tests/write_point_test.c`). `visible_hand_on.txt` beside the DLL
switches round 70's reach on (before the preparation), now with the gun's units kept together. The float fix is in that path
and in the drive's (Animated arms on) and costs nothing with the reach off.

### What changed

1. `keep_gun_together` and `tfp_arm_drive_set_tree_refresh` (`src/arm_drive.c`, `src/arm_drive.h`), and the `Grip: float:`
   line (`tfp_arm_drive_visible_float_line`).
2. The default above.
3. Levers (feel build, tests): `arm_write_point.txt` `end` and `end_before` (the main update's end, WorldAPI +0x30, called at
   game+0xab7646: a fourth extra slot with its contract in `src/render_slot.c`; `arm_points.txt` puts it in with the others);
   `reach_try.txt` `tree=off` (round 72's path) and `wait_us=N` (a wait before the write at the preparation, at most 5 ms).

### Only the game can show (next round)

- A write point between 0x127a420's return and the copy (a code hook at game+0xab6f16), or the copying job itself, then the
  same loaded A/B with 0 bad frames before the reach can be the default again.
- The float with the reach on at the user's own placement and other guns (measured here only with the Liberator moved into
  view).

## Round 74 (2026-11-29): the copy of the arm that is drawn, found; the flicker not cured, the reach stays off

Branch `round74-arm-copy`, from main at d6d9111. Five harness sessions (`~/.cache/tfp-arm74/`; the Liberator with the real
Vertical Grip moved into view as in rounds 69-73, Animated arms off by `arms_off.txt`, `arm_points.txt` and
`visible_hand_on.txt`). The user's TFP files were put back byte for byte after every session and every test file removed
(`restore.sh`: `RESTORED-IDENTICAL` five times; the 151 earlier backup folders kept, the sessions' own removed). The version is
not changed and **no default changes**: the left arm's reach stays off (round 73's default).

### The copy, found (the debug registers of every thread, read live)

A new test probe, `copy_watch.txt` (`src/copy_watch.c`, below), set DR0 and DR1 of all 85 threads of the game (read back on
85, none left alone, none failed) on the translation of the glove's bone on the rig's hand and of the rig's hand (node 13), for
one second, with the reach written before the render preparation, and recorded every access (thread, instruction, time)
beside the frame's points from the render hook's slots and the rig hook (`s2-watch-prepare.tsv`, `s3-watch1.tsv`; 31 frames
each):

| who | where | thread | when, after update_animations returned |
|---|---|---|---|
| the game's evaluation of the units' world matrices (writes) | exe+0x5967e0..0x596b96, 0x596d3e | the job workers | 36-1962 us, mean 261 |
| **the copy of the drawn pose** (reads) | **exe+0x4f20b0** (reads at exe+0x4f2122/0x4f213e) | the job workers | 900-4890 us; every frame 74-567 us (mean 99-115) **before the first-person rig's update 0x127a420 is entered** |
| this mod's refresh of the reach and its put-back (World.update_unit) | exe+0x597158.., 0x59776c.., and the copy again through exe+0x1b2dc0 | the game thread | after the hook's write, and after the draw |

**What exe+0x4f20b0 is.** rcx a message queue, rdx a unit's scene graph (the unit + 0x60: its world matrices at +0x28 are the
unit's +0x88), r8 the node indices, r9d their count. It allocates a message through exe+0x4f1ea0, appends it to the queue with
one `xchg [queue+8]` (a lock-free list: the tail at +8, the sentinel at +0x18, each node's first qword the next), and fills it
with each node's world matrix as 3 x 4 floats (the skinning palette), type 2, with the mesh's id and the u16 node indices
(`src/skin_patch.h` has the layout). The drawn arm is made from these messages, not from the units' matrices: that is why the
probe always read the reach in the rig and the glove on bad frames (round 72).

**When it is scheduled.** In the game's frame the copy runs in jobs (exe+0x1a4c10, calling it at exe+0x1a53aa) that
exe+0x1b20e0 kicks through the job system (exe+0x626500) from **World.update_scene** (exe+0x1b0b10, the call at exe+0x1b116e),
after the evaluation jobs; they finish about 0.1 ms before the game thread enters 0x127a420 (game+0xab6f11). World.update_unit,
which this mod calls to refresh the rig and its arm units, runs the same copy on the game thread into **another queue** (the
game thread's: 0x3b5fba770 against the workers' 0x3b5fba8c0 in session 3; queue objects come from a per-frame pool, allocated
at exe+0x9e636 on the game thread and reset at exe+0x53e630 by another thread). So a frame with the reach carries two
messages for each of the five meshes (the rig and the four arm units of its binding: sleeves, glove, gauntlet), the game's pose
from the workers and the reach from the game thread, in different queues; the drawn one is whichever the render side applies
last. That fits everything seen since round 71: the appearance units come out on their own (one message each), and no write
point of this mod's frame removes it, because none decides the order of the two queues.

Consequences for the write point: the copy is inside update_scene, after the game's last pose of the arm and before any point
this mod has (the earliest, after 0x127a420, comes ~0.1 ms after it); a write before update_scene is undone by the game's
evaluation (rounds 72, 73).

### The write point after 0x127a420 (the round 73 lead), measured

`src/rig_hook.h` and `src/render_slot.c` `rig_detour`: a HellForge hook on 0x127a420 that acts only when its call at
game+0xab6f11 returns to game+0xab6f16 with RCX = the game state + 0x2561c40, on the game thread, while the render hook is in
(`tfp_rig_hook_acts`); pinned through read_code (the function's first 58 bytes, once in game.dll; the call site's 22 bytes, once)
and its live bytes; RCX, XMM1, R8, R9 forwarded. `arm_write_point.txt` `rig` (lever, with `arm_points.txt`). The reach shows
there (`s1-rig.png`). Alternating blocks of 50, 8 busy loops, counted by `flicker.py`'s classifier (one window per run, the bad
template from the run; checked by eye on samples, `img/round74-ab-check.jpg`: top two rows counted bad, the bottom row good):

| run | before the preparation | after 0x127a420 (rig) |
|---|---|---|
| session 1 (5 blocks each; two cut short by focus loss and Spectacle timeouts) | 55 / 182 | 51 / 214 |
| session 2 (3 blocks each) | 67 / 134 | 62 / 150 |
| **total** | **122 / 316 (38.6%)** | **113 / 364 (31.0%)** |

Better than the preparation, about as round 73's main update's end (18-23%), not 0: as expected now that the copy is known to
be before it.

### The fix tried, not measured: the game's messages given the reach

`src/skin_patch.h` and `src/render_slot.c` `skin_detour` / `skin_patch_frame` (lever: `arm_points.txt` puts the hook in,
`reach_try.txt` word `skin=on` switches it): a HellForge hook on exe+0x4f20b0 (pinned: its first 45 bytes, once in the saved and
the live helldivers2.exe, ending in the call of exe+0x4f1ea0) records, for the five meshes of the reach (their world arrays, set
by the tick from the last draw's units), the message each copy has just appended (the queue's tail, checked to be this copy's
indices); on the workers it only compares, reads and stores with one interlocked increment. Right after the reach's refresh
(game thread, before the preparation is forwarded) every worker message of this frame for those meshes gets the matrices of
the game thread's newest message of the same mesh (same id, count and indices: `tfp_skin_patch`), so both queues carry the reach
whatever order they are applied in. Live (session 5): the hook in, the workers' messages recorded (150 a second: 5 meshes x 30
frames), but by then the reach was not in force (the swap left the pistol in hand) and, with the Liberator back, the game
window lost the focus to the user's desktop for good: no frame with the reach and `skin=on` was drawn, so it is **not
measured**. Next round: the same A/B, `skin=on` against off at the preparation, 8 busy loops, >= 300 frames each.

### The sessions

- **Session 1**: the rig point's first blocks; then `key u` (view off) took the render hook out and, at that time,
  `hf->unhook` of 0x127a420; 8 ms later the game thread's next call of 0x127a420 jumped to 0x1a408c0 and faulted
  (`s1-crash.txt`: `c0000005 ... at ?+0x1a408c0`, the stack's top game+0xab6f16; modloader: "hook of game.dll+0x127a420 left its
  chain (0 left)" then the crash). So **HellForge's unhook of a function hooked mid-session broke its entry**. The rig and skin
  hooks are therefore never taken out: once placed they stay for the session and only forward while the render hook is out,
  and a live unload is refused while the rig hook is in (`hellforge_mod_unload`).
- **Session 2**: the copy watch (above), then the rig/preparation blocks.
- **Session 3**: the watch with the copy's stack (its caller and queue), then a watch on the game thread's queue tail.
- **Session 4**: crashed in `levers.py loadout` before the reach was on, at helldivers2.exe+0x66d26c under lua51.dll, the same
  place as round 69's session 4 crash (no reach, no patch running; `s4-crash.txt`).
- **Session 5**: the skin patch, not measured (above). Two captures turned out to be of other windows (the user's desktop):
  deleted; no capture was taken without the game's focus after that, and the session was ended.

### What changed

1. `src/rig_hook.h` (pins, `tfp_rig_hook_check`, `tfp_rig_hook_acts`), `src/render_slot.c` (the rig hook, all or none with the
   render hook; never unhooked), `src/write_point.h` (`TFP_WRITE_POINT_RIG`; `TfpWritePointWant.rig`/`.skin`, both only with
   the lever).
2. `src/copy_watch.c`, `src/copy_watch.h` (the debug register probe; `copy_watch.txt` beside `locked_view.json`, its text changed
   to anything arms it for one second on the glove's bone and the rig's hand, `at 0x...` on one given address; the lists in
   `copy_watch.tsv` beside it, a summary in the log; the handler out at unload). Feel build only, test file only.
3. `src/skin_patch.h`, the skin hook and patch in `src/render_slot.c`, `tfp_arm_drive_skin_worlds` /
   `tfp_arm_drive_watch_targets` (`src/arm_drive.c`), `Skin:` line once a second while the hook is in.
4. `src/mod_view.c`: the levers above; the unload refusal.

### Tests

`tests/rig_hook_test.c` (`run-rig-hook.sh`: the pins' shape, the call's target and self pointer, the five pin states, the acting
rule, the copy watch's DR7), `tests/skin_patch_test.c` (`run-skin-patch.sh`: a message as exe+0x4f1ea0 lays it out recognised,
matched to its indices, patched only from the same mesh's), `tests/write_point_test.c` (the RIG point, the lever's rig and skin),
`tests/test_harness_round74.py` (the rig pins once in the three game.dll images, the skin pin once in the saved and live exe,
`tools/verify_profile.py` on both headers). The whole suite (95 scripts), the 396 harness tests and `build.sh --feel` pass.

### Only the game can show (next round)

- `skin=on` against off before the preparation under 8 busy loops (the lever is in this build): if 0, the reach can be the
  default again with the skin hook in (it is a code hook on the exe that runs on the job workers: its detour only compares and
  records; it must then be proven not to fire for other units and not to slow the workers).
- If not 0: the order the render side applies the queues in (the reset at exe+0x53e630 is on the consuming thread; its caller
  applies them), or the copy job's own call (exe+0x1a53aa) given the reach's matrices before it reads, from the last frame's
  solve relative to the rig's root.

## Round 75 (2026-11-29): the skin patch measured (it never matched; refilled, still not 0), scoped rifles in full aim checked

Branch `round75-skin-scope`, from main at d00468d. Five harness sessions (`~/.cache/tfp-skin75/`; the mod's default settings
in the user folder with the Liberator's idle placement moved into view as in rounds 69-74, `arms_off.txt`, `arm_points.txt`,
`visible_hand_on.txt`). The user's TFP files were put back byte for byte after every session and every test file removed
(`restore.sh`: `RESTORED-IDENTICAL` five times; the 151 earlier backup folders kept, the sessions' own removed). The version
is not changed and **no default changes**: the left arm's reach stays off (round 73's default).

### A, the skin patch: why round 74's never acted, and the measurement

**It never matched.** Session 1, `skin=on` before the preparation with the reach in force: `Skin: 5 meshes; messages recorded:
150 by the workers, 300 by the game thread; 0 of the game's given the reach's matrices, 150 left` every second. The copy's
two callers each build their own node list from dirty bits (the workers' job at exe+0x1a5370 before its call at exe+0x1a53aa;
World.update_unit's through exe+0x4f2180, which walks the unit's bits up to its node count, the scene graph's +0x10), so the
game's message and the reach's never name the same nodes. Session 5 logged it: a worker message of **36** nodes, the game
thread's of the same mesh **29**, all 29 in common (the rig has 38). Round 74's `tfp_skin_patch` asked for the same count and
indices, so it copied nothing.

**Fix (`src/skin_patch.h` `tfp_skin_refill`, test first in `tests/skin_patch_test.c`).** Each worker message of the frame for
a reach mesh is refilled from the mesh's own world matrices (the scene graph's +0x28, 64 bytes a node), which hold the reach
once its refresh has run, in the copy's own layout (exe+0x4f210e..0x4f215d: the message's row r, column c is the matrix's
[c][r]), for the nodes the message itself names; a message naming a node at or past the unit's count is left alone. The
`Skin:` line now says how many were refilled and compares one worker message with the game thread's. Live (session 5): every
second with the reach in force, 150 of 150 worker messages refilled, 0 left (69235 refilled over the run, 0 left).

**Measured** (session 5; alternating blocks of 50, `skin=on` against off, both before the preparation, 8 busy loops;
counted by `flicker.py`'s classifier, one window, margins 0.145 or more, none close; checked by eye: `chk-*.png`, in the
repository `img/round75-skin-ab.jpg`: rows 1 and 3 counted good, rows 2 and 4 bad, `skin=on` the top two):

| | `skin=on` (refilled) | off |
|---|---|---|
| blocks under the full load (on 1-4, off 1-5) | 73 / 133 (55%) | 126 / 227 (56%) |
| all captures (with on-5, 1 capture, and on-6, the loops ended during it: 6 / 34) | 79 / 168 (47%) | |

Not 0, and no better than off: the bad frames are the same two looks as since round 71 (the whole arm the game's, or the
sleeve the game's with the glove on the grip). Spectacle under the busy loops kept timing out (30 s), so the blocks are short
of 50 and the totals short of the 300 asked for; the difference is nowhere near what 0 would need. No other artefact was seen
with `skin=on` (no stretched or torn mesh in any capture). So the workers' messages, refilled in place before the preparation,
are not what the bad frames draw: either the render side has taken them before the preparation, or a later message wins. The
next candidates: the game thread's own message after the draw (the put-back's World.update_unit, the game's pose: 5 more
messages every frame, applied into the next frame's), and the order the render side applies the queues in.

### Default chosen

The reach stays **off** by default (the task's condition: `skin=on` did not reach 0). `skin=on` keeps the refill as the lever
(feel build, `arm_points.txt`), `tfp_skin_patch` is kept for the tests.

### B, scoped rifles (a tester's report: a telescopic scope sits low and right "while aiming"; a red-dot gun aims centred)

Session 1, the mod's default placements, Animated arms off: R-63 Diligence, R-63CS Diligence Counter Sniper, and the
Liberator with SNIPER SCOPE 10x HELGHAST (`levers.py loadout primary "AR-23 Liberator" "--with=SNIPER SCOPE 10x HELGHAST"`;
the plain SNIPER SCOPE 10x is not in `attachment_units.json`), each at the hip, in shoulder aim (right button held) and in
full aim (right button and the aim-mode middle button, the log's `State: aim in` after one press, 0.68-0.73 s):
`~/.cache/tfp-skin75/scope/*-sheet.png`, `img/round75-scope-aim.jpg` (left shoulder aim, right full aim; rows Diligence,
Counter Sniper, Liberator 10x).

- **Full aim puts the scope on the eye with the default placement**, all three: the scope's ring centred and its reticle on
  the screen's centre (Diligence: the reticle at 715,425 of the 1430 x 871 capture, the centre 715,426). Nothing to fix.
- **Shoulder aim is the tester's frame**: the gun low and right with the scope's eyepiece off the eye and the game's shoulder
  crosshair at the centre. That is the game's over-the-shoulder aim seen from the eye, placed by the `__all` aim placement
  (0.094 m right, 0.032 m down, roll -4.3 deg); a red-dot gun "aims centred" in the tester's other frame because that is
  full aim. Sighting through a scope is full aim: the middle mouse button while aiming.
- **Camera inside geometry** (the tester's 0:20 frame: a dark slab across the top left with thin lines, as a resupply pod came
  down): not seen in any capture of these sessions (rifles at the hip, in both aims, a rock spire close in front).

### The sessions

- **Session 1**: the scoped rifles (above); `skin=on` unmatched (above). It ended in a crash (21:58:44, in JIT code under
  lua51.dll and divers_best_friend.dll, reading 0x1b3133b16) while a Lua read of this mod's skin records through the harness
  was running (a read of stale message nodes is the likely cause: not done again).
- **Sessions 2, 3, 4**: crashed in `levers.py loadout primary "AR-23 Liberator" --grip` about 9 s after the view came on,
  each right after HellForge requested the Liberator's package (`packages/generated/loadout/assault_rifle`), a 3 s freeze,
  then `helldivers2.exe+0x66d26c` under lua51.dll (the game's buddy allocator: a free list's next pointer overwritten, one
  with ASCII text) as in rounds 69 and 74. Session 2 also started without the game window's focus and the harness's input
  took it once (the drive's own focus step); the next 20 minutes were waited. From session 3 on every input step checked the
  focus first and gave up without it (`g.py`); the game was focused once at each session's start, after a minute's steady
  desktop.
- **Session 5**: the Liberator's package made resident first (`K.ready` right after control, one poll), then the view, 8 s,
  the loadout with the grip: no crash. The A/B (above). Two first tries of it stopped at once on the engine's focus answer
  timing out under the busy loops (the game kept the focus: KWin's active window was the game); from then a no or no answer
  from the engine was checked against KWin's active window, never by taking the focus.

### What changed

1. `src/skin_patch.h` `tfp_skin_refill`, `tfp_skin_common`, `TFP_SKIN_GRAPH_NODES`; `src/render_slot.c` `skin_patch_frame`
   refills (the record keeps the scene graph); `tfp_render_slot_skin_sample` and the `Skin:` line (`src/mod_view.c`).
2. Tests: `tests/skin_patch_test.c` (refilled in the copy's layout for the message's own nodes, a node past the count left
   alone, not a message left alone, the common nodes). The whole suite (95 scripts), the 396 harness tests and
   `build.sh --feel` pass.

### Only the game can show (next round)

- With `skin=on`, the game thread's message after the draw (the put-back's refresh, the game's pose) left out or refilled
  with the reach, and the same loaded A/B: if the bad frames are that message applied after the next frame's, it goes to 0.
- Where the render side takes the messages (the consumer that resets the queues at exe+0x53e630) relative to the
  preparation: if before, no write after update_scene can be drawn and the copy job's own input (exe+0x1a53aa) is the place.
- The loadout crash (`helldivers2.exe+0x66d26c`, four of five `--grip` loadouts in this round): making the weapon's package
  resident before the view goes on avoided it once.

## Round 81 (2026-11-29): the copy the render side takes, found; refilled as the workers copy it, the reach is the default again

Branch `round81-last-copy`, from main at 57eeb18. Five harness sessions (`~/.cache/tfp-last81/`; the mod's settings in the
user folder with the Liberator's idle placement moved into view as in rounds 69-75; sessions 1-4 with `arms_off.txt`,
`arm_points.txt`, `visible_hand_on.txt`, session 5 with `arms_off.txt` only, the default build). The user's TFP files were put
back byte for byte after every session and every test file removed (`restore.sh`: `RESTORED-IDENTICAL` five times; the
backup list of `backport-backups` the same as before). The version is not changed.

### The tries the task named, measured first (session 2)

Alternating blocks of 50, 8 busy loops, counted by `flicker.py`'s classifier (one window, margins 0.209 or more), checked by
eye on the sheets:

| | `skin=on` (round 75's refill at the write) | (a) `skin=on put_back=locals`: the put-back writes the records only, no World.update_unit | (b) `skin=all`: the put-back's own messages refilled with the reach |
|---|---|---|---|
| session 2 | 61 / 150 (41%) | 63 / 150 (42%) | 47 / 150 (31%) |

(a) did what it says (the `Skin:` line: 150 messages a second by the game thread instead of 300) and changed nothing; (b) is
within the noise of it. So the put-back's message is not what the bad frames draw, and (c) had nothing left to drop. The
bad frames had to come from a message this mod never reached in time.

### Where the render side takes the messages, and in what order

Read statically from the saved live image (`~/.cache/tfp-flicker72/exe-live.bin`, objdump, RVA = offset):

- **A world's messages live in a pool.** The scene object (`world+0x2301f8`) holds the current pool at `+0x10`. Queues are
  0x30-byte records from exe+0x9e570 (`pool, count, kind`: +0 the allocator, +8 the tail, +0x10 the reader's position, +0x18
  the sentinel, +0x28 the kind), 16 to a 0x300-byte chunk (`pool+0x98`, the count at `pool+0x94`). update_scene's copy jobs
  allocate **kind 3** queues (exe+0x1b22aa); World.update_unit appends to **the pool's first kind-3 queue** and allocates one
  only when there is none (exe+0x1b30b7..0x1b3104).
- **A pool is handed over** by exe+0x108780: when it holds anything a new pool is acquired (exe+0x1e6050) and the old one is
  posted to the render thread as a 0x58-byte command (exe+0x108922..0x1089d7; threaded rendering, render manager +0x1480), or
  recycled at once (exe+0x1e6220 -> exe+0x53e630). The render preparation calls it (exe+0x318090, the call at exe+0x31813e); it has 30
  other callers.
- **The render thread applies a pool with parallel jobs.** Its handler (exe+0x108e80..0x10908e) calls exe+0x1e9540, which
  adds a job (exe+0x1e9500 -> exe+0x1e84a0) for every queue of kind 3 or 4 and kicks them all through the job system
  (exe+0x626500), then applies the other kinds in order; exe+0x1e84a0 walks one queue in append order and writes each type-2
  message's matrices into the render mesh's palette (found by the message's id, `mesh+0x18`, 48 bytes a node) with its dirty
  bits. Within a queue the last message wins; between the workers' queues and update_unit's, whichever job runs last.
- **No frame stamp**: a message is type 2, the scene graph's id (`graph+4`), the count, the offsets of the 3 x 4 matrices and
  the u16 node indices, and 16 bytes from `graph+0x48` (exe+0x4f1ea0). The pool is the only frame boundary.

Then measured (session 3, two probes in the feel build, levers only): **`Skin: pools:`** at the write (before the
preparation is forwarded) looks for each of the frame's workers' messages' queue in the world's current pool and at its
reader: **0 of 150 a second in the current pool, 150 in an earlier one, 40 to 90 already read by the render side** (quiet
and under 8 busy loops). **`Skin: applied:`**, a hook on exe+0x1e84a0 (`TFP_SKIN_APPLY_PIN`, `probe=apply`) that reads every
queue before it is applied: **300 messages of the reach's meshes a second, in 120 kind-3 queues (parallel jobs): 150 the
reach's (the game thread's), 135-150 not, every one of them a worker message from the hooked copy, the last of its mesh in
its queue**, and none from any other copy. So the consumption order is: update_scene's copy jobs append the game's pose; the
pool holding them is handed over before the render preparation, and the render side applies them (in parallel jobs) mostly
before this mod's write; the reach's own message lands in the next pool, where it races the next frame's workers' messages in
parallel jobs. That is the flicker of rounds 71-75: a race between two job queues of the same pool, which load decides, and
why every refill at the write (round 75, (a), (b)) came too late.

### The fix: the workers' messages refilled as they are copied (`skin=early`)

`src/skin_patch.h` `tfp_skin_early_keep` / `tfp_skin_early_refill`, `src/render_slot.c` `early_take_game` / `early_publish` /
`early_refill` (tests first in `tests/skin_patch_test.c`). At the write (game thread) the reach's five meshes' worlds are read
before it (the game's) and after it (the reach's); each node the reach moved **relative to the rig's node 7** (the
presentation root, which nothing of this mod writes; a node the reach's update only carried along with node 7 is not one) is
kept as its world matrix relative to node 7, by frame. On the next frame the skin hook, right after the worker's copy has
appended its message, refills those nodes with the kept matrix on node 7 **as the worker finds it** (evaluated by the game
for that frame); the other nodes keep the game's matrices of that frame. Every message the render side applies for those
meshes then carries the reach: session 4's apply probe read **150 the reach's, 150 within 0.01 of one, 0 not** every second.
It is the last frame's solve relative to node 7: the hand follows the gun through a strafe and a turn (`move-e-mosaic.png`,
`move-d-mosaic.png`: on the grip in every capture). With it, the reach's put-back after the draw is quiet (records only: a
World.update_unit there would queue the game's pose into the pool the workers' messages share).

Measured (alternating blocks of 50, 8 busy loops, the classifier, every sheet looked at;
`docs/design/specs/img/round81-early-refill.jpg`: left `skin=on` bad, middle `skin=early`, right the default):

| session | round 75's refill at the write | the early refill |
|---|---|---|
| 4 (`arm_points.txt`; `skin=on probe=apply` against `skin=early put_back=locals probe=apply`) | 132 / 300 (44%) | **0 / 300** |
| 5 (the default build; `reach_try.txt` `skin=on` against none) | 160 / 300 (53%) | **1 / 300** |

The one capture of session 5 (D-3 f0027, 22:51:35.025) is a frame the reach was not in force: that second the game ran 24
frames, one gap over 250 ms, and the reach started again from nothing as it always has after such a gap (`grip_clock`: "in
force 23 of 24 frames, 19 all the way"; the next second "30 of 30, 7 all the way", easing back). No other artefact in any
capture: no torn or stretched mesh, the gun's units together, the hand on the grip in strafes and turns; a reload lets go and
takes the grip again (session 5: "in force 8 of 30", "0 of 30", "28 of 30, 1 all the way", then 30 of 30).

### Default chosen

**The left arm's reach is on by default again** with Animated arms off (`src/write_point.h`: `TFP_REACH_ON_BY_DEFAULT`,
`tfp_write_point_reach_asked`; `TfpWritePointWant.skin` and `.early` whenever the reach runs before the render preparation;
tested first in `tests/write_point_test.c`), with round 73's `keep_gun_together`, the early refill and the quiet put-back
after the draw. Every let-go is as it was (reload, holds, a handgun, the hand over 0.25 m away, the 250 ms gap); every other
put-back (a let-go, a refusal, the release, `put_back=next`) evaluates as before. `visible_hand_off.txt` beside the DLL
switches the reach off (round 63's Animated arms off); `visible_hand_on.txt` still asks for it. The skin hook (exe+0x4f20b0)
now goes in with the preparation's slot and, like the rig hook, stays for the session: a live unload is refused once it is in
("the change applies at the next start"). The refill at the write (`skin=on`, `skin=all`) and both probes are levers only
(`reach_try.txt`; the apply hook only with `arm_points.txt`).

### What changed

1. `src/arm_drive.c` `restore_with` and `tfp_arm_drive_set_reach_quiet` (the quiet put-back; `tests/arm_drive_test.c`: the records
   back bit for bit after 20 draws, no update, the worlds left to the game's evaluation, the release still evaluated).
2. `src/skin_patch.h`: the pool and queue probes (`tfp_skin_queue_in_pool`, `tfp_skin_queue_read`), the applier's pin
   (`TFP_SKIN_APPLY_PIN`, `tests/test_harness_round81.py`: once in the saved and the live exe), the early refill.
3. `src/render_slot.c`: the early refill in the skin hook, the late refill only as a lever (`tfp_render_slot_set_skin_late`),
   `skin=all`, the probes (`Skin: pools:`, `Skin: applied:`, `Skin: early:` lines once a second).
4. `src/mod_view.c`: the default, `visible_hand_off.txt`, the levers (`reach_try.txt` `skin=early`, `skin=all`,
   `put_back=locals|update`, `probe=apply`), the unload refusal, the log lines.

### The sessions

- **Session 1**: crashed in `levers.py loadout primary "AR-23 Liberator" --grip` (the Liberator's package made resident first),
  `helldivers2.exe+0x66d26c` under lua51.dll after a 3 s freeze, as in rounds 69, 74 and 75. From session 2 on the loadout ran
  right after control, before the view was switched on: no crash in four.
- **Session 2**: (a) and (b) (above). **Session 3**: the pool and apply probes. **Session 4**: the early refill against
  round 75's, motion. **Session 5**: the default build, motion and a reload.
- No session started while the game ran or another round's session was on; each after a minute's steady active window.

### Only the game can show

- The early refill with Animated arms off at the user's own placement and with other guns with a fitted grip (measured with
  the Liberator moved into view only), and over a long play (the cost on the job workers: measured in round 81's check,
  below).
- The 250 ms gap's restart is the reach's own rule since round 67; a hitch that long shows the game's arm for a frame and
  eases back in. Whether that is worth changing is the user's call.

## Round 81's check (2026-11-30): round 81 only with Animated arms off; the hook's cost measured; both settings live

The check blocked round 81's default on two counts: the new default also put in the skin copy hook (exe+0x4f20b0) and
refilled the drive's output with **Animated arms on** (the user's configuration, `animated_arms` true), untested, and the
hook's cost on the job workers was not measured.

### What changed (tests first)

- `src/write_point.h`: `tfp_write_point_want` gives Animated arms on main's frame (the drive at the draw, no preparation
  slot, no skin hook, no early refill); the reach with Animated arms off alone wants the preparation's slot, the hook, the
  early refill and the quiet put-back. `tfp_write_point_sync` (what goes in or out this tick) and `tfp_write_point_live`
  (what runs with what is in: an earlier point whose slot is not in yet writes at the draw and the reach waits; the early
  refill only with the hook in) follow the live option. The hook never comes out once in (it then only forwards: no meshes,
  no refill). `tests/write_point_test.c` covers both settings and the switch either way.
- `src/mod_view.c`: the tick applies that every frame (`reach_now`, the early and quiet levers over the default);
  `reach_try.txt` `skin_hook=out` (feel build) keeps the hook out for the comparison.
- `src/hook_cost.h` (`tests/hook_cost_test.c`): rdtsc accumulators per thread in the detour and around the copy; the Cost
  line gains `skin copy hook: N calls on T worker threads, X us in the detour on the workers (us a frame, ns a call,
  largest); calls on the game thread; the copy itself` and `frames: N timed, mean, largest, over 50 ms`.

### The sessions (main merged, round 78b in; the Liberator with a vertical grip moved into view; `light` preset, 30 fps cap)

- **Session 1** (Animated arms off, `skin_hook=out` then removed live): the cost, normal and under 8 busy loops. The
  desktop's agent host was killed at 05:26 (an unclean exit of the whole tool host, not the game: the game's heartbeat ran
  to 05:26:10 with 0 errors); restored afterwards byte for byte.
- **Session 2** (Animated arms **on**, no test file): `Option: Animated arms: on`; `Arms: render hook in` with **no**
  preparation slot and **no** skin hook (hooks.tsv and the modloader's log have no exe+0x4f20b0); every Cost line `skin
  copy hook: not in`; no `Skin: early` line; the drive at the draw, the hand on the vertical grip in every capture (idle 49,
  strafe/turn 15, reload 20; `docs/design/specs/img/round81-check.jpg`, top), the reload's let-go and re-take as main.
  Tick 305 us mean.
- **Session 3** (Animated arms off, `arms_off.txt`): the cost again (30 s each), then alternating blocks of 50 under 8
  busy loops, the default (`D`) against round 75's refill (`skin=on`, `L`, the known-bad reference), classified and every
  sheet looked at: **D 0 / 227**, L 115 / 280 (41%), no capture within 0.228 of the boundary. `Skin: early` 135-150 of
  150 messages refilled a second, 0 left. A reload lets go (in force 2 and 4 of 30) and takes the grip again (30 of 30, 7
  then 30 all the way) (`round81-check.jpg`, bottom). Spectacle timed out under the busy loops in the first three blocks
  (one capture worker afterwards); the counts are the captures that were taken.

### The cost (Cost line, one line a second, per phase)

| phase | frame mean / worst | tick mean | hook on the workers | per frame | per call | game thread | the copy itself |
|---|---|---|---|---|---|---|---|
| s1 hook out, normal | 33.39 / 41.1 ms | 357 us | - | - | - | - | - |
| s1 hook out, 8 loops | 33.41 / 41.8 ms | 505 us | - | - | - | - | - |
| s1 hook in, normal | 33.47 / 40.6 ms | 595 us | 395 us/s, 3840 calls/s on 14 threads | 13.2 us | 103 ns | 105 us/s | 1431 us/s |
| s1 hook in, 8 loops (9 s) | 33.46 / 43.4 ms | 665 us | 313 us/s | 10.4 us | 81 ns | 24 us/s | 1182 us/s |
| s3 hook out, normal | 33.47 / 42.2 ms | 527 us | - | - | - | - | - |
| s3 hook out, 8 loops | 33.44 / 53.3 ms | 614 us | - | - | - | - | - |
| s3 hook in, normal | 33.44 / 43.8 ms | 536 us | 451 us/s, 3759 calls/s | 15.0 us | 119 ns | 50 us/s | 1842 us/s |
| s3 hook in, 8 loops | 33.47 / 83.0 ms | 555 us | 484 us/s, 4274 calls/s | 16.1 us | 113 ns | 75 us/s | 2186 us/s |
| s3 blocks, 8 loops + captures (698 s) | 33.6-33.7 ms | 1008-1166 us | 320-347 us/s | 10.7-11.6 us | 71-76 ns | 107-114 us/s | 2016-2159 us/s |
| s2 Animated arms on | 33.41 / 100.4 ms | 305 us | not in | - | - | - | - |

The hook costs about 0.3-0.5 ms of worker time a second spread over 14 threads (11-16 us a frame, about 0.1 us a call):
about 0.04% of one core, against the copy itself (the game's work) of 1.4-2.8 ms a second. Frame times did not move with
the hook in or out (33.4-33.5 ms means either way: the light preset caps at 30 fps, so a cost under the cap's slack cannot
show in the mean); the worst frames under load (53-760 ms) came with Spectacle's captures and the busy loops, with or
without the hook. The largest single detour calls under load (0.6-4.6 ms) are a worker preempted inside the detour by the
busy loops (the mean per call stays under 0.12 us). The tick's mean varies 305-1166 us between phases with the load and
the captures, not with the hook (s3: 527 out, 536 in).

### Only the game can show

- An uncapped frame rate's comparison (the `FPS=` lever of `session.sh`): not run, to keep the flicker counts comparable
  with round 81's.
- Switching Animated arms in the menu mid-mission: covered by the tests (`tfp_write_point_sync` / `_live` both ways), not
  played (each session used one setting from the start).

## Merge with round 82 (2026-11-30): the private arms and the early refill together

Main took round 82's private arms (`private_arms.txt`, feel build only, off by default; `docs/design/specs/2026-11-29-private-arms.md`)
while round 81 was being checked. Both now build together; nothing changes for either alone:

- **Round 81's defaults are as checked.** Animated arms off: the reach before the render preparation, the early refill, the
  quiet put-back, the copy hook in only then. Animated arms on: main's frame (no preparation slot, no hook, no refill). The
  every-build skin block in `arms_tick` is the branch's, unchanged.
- **The render hook** (`src/render_slot.c` `ops_render`): round 81's `early_take_game`, the drive, then round 82's
  `tfp_arm_drive_private_frame` (the private unit posed from the rig as the drive left it), then round 81's `early_publish`,
  probe, late patch and keep. The private frame changes nothing of the rig, so the publish sees the same worlds either way.
- **Both on: who wins** (`src/private_arms.h` `tfp_private_arms_skin_plan`, feel build's skin block). While the private arms are
  shown, the game's rig and its arm units are hidden in the camera's pass, so they replace the refill for the arms they draw:
  the hook records only the private unit's messages (counted, never refilled: `tfp_render_slot_set_skin_patch` gates the late
  patch and the put-back keep too), and the early refill is off for that tick (its kept frame is then a frame old and is not
  applied when it comes back). When the gate lets go (a swap's head camera) or the file goes off, the game's rig is drawn
  again and round 81's refill of it is back on the next tick. A spawned but hidden unit's messages are counted only when the
  reach's meshes are not wanted, as on main. The early refill is never switched on by the private arms and never runs on the
  private unit's meshes (`tests/private_arms_test.c` `skin_plan`, every input).
- Not played: both on together in the game.

## Round 83's live check (2026-11-30): main 045e15d in the game

Three sessions (`~/.cache/tfp-r83`, the flock on `~/.cache/tfp-harness.lock` held from the backup to the last restore;
each session after a steady minute of the active window; the user's TFP files put back byte for byte after each).

- **NEST 0.8.3-tfp.4** (session 1): `NEST 0.8.3-tfp.4 (API 11)`, hooked at the first game update (d3d12core+0x3eb000,
  dxgi+0x10a0a0/+0x10bb30/+0x10c080, user32+0xa87c/+0xa9fc/+0xbe20, each second of three behind HellForge's editor), the
  Direct3D 11 probe skipped (`the Direct3D 12 swap chain's methods are DXGI's own`), drawing on the swap chain's queue
  (+0x8, 1280x720, 3 back buffers), `the first overlay frame went to queue ...; the device was not removed`; no refusal.
  F10 opened and closed DBF-MCM's page, Page Up the placement editor (`s1-nest-sheet.png`). It had in fact already run in
  round 81's sessions (the same version line in their logs from 2026-11-30 00:20 on).
- **Round 81's default, Animated arms off** (session 1, the 30 fps cap; `shake_try.txt arms=off` live, so the switch
  from on to off was played too: `Skin: early: 150 workers' messages refilled ... 0 left` every second from then, the
  write point `0 without the chosen point's write`). The Liberator with the Vertical Grip (`levers.py loadout ... --grip`
  right after control, before the view) moved into view (round 69's placement). Under 8 busy loops (`load.sh`), classified
  with `cls.py` against a capture of the game's arm: **still 0 / 206, strafing 0 / 166** (5 blocks each; Spectacle timed
  out at the start of several blocks under the loops, so the counts are the captures taken); round 75's refill
  (`reach_try.txt skin=on`) in the same place 10 / 45, every one of them the game's sleeve when looked at
  (`s1-Lref-sheet.png`, `s1-strafe-sheet.png`, `s1-still-sheet.png`). A reload let go (the magazine change) and took the
  grip again (`s1-reload-sheet.png`).

## Round 85 shows Animated arms before render preparation (2026-11-30)

With Animated arms on, the body’s arm pose is copied before render preparation. The same skin refill that holds the
foregrip in round 81 supplies the copied pose to the renderer. Each arm hangs from a shoulder in the camera’s frame.
The weapon socket keeps the game’s pose, and the copy is aligned to that socket before the shoulder solve. Animated
arms off still uses the round 81 foregrip reach. `animated_prepare_off.txt` beside the DLL selects the previous write
point for Animated arms on.

Claude’s loaded capture tests used a Liberator with a vertical grip. With the early refill enabled, none of 200 captures
at 90° FOV or 150 captures at 120° showed the game’s pose. With that refill disabled, 26 of 100 and 12 of 50 captures
showed the game’s pose, respectively (`~/.cache/tfp-r85/s2-class.txt` and `s3-class.txt`). These captures predate the
view guard.

During the first default-build test, the copied left forearm crossed the centre of the screen when the diver braced
against a crate (`s4-wall.png`). The guard now starts blending each copied arm toward its game pose when the copied
hand rises to 28° below the centre line. The target is fully blended at 18° below centre, with up to 150 ms to fade
between the two poses. The guard first ran in `c0440f1`, in the 90° session interrupted by Claude’s usage limit. That run captured a walk
against a wall with the weapon and sleeve below the centre of the screen (`s5-def-walk-0.png`).

### Turning and strafing with a fitted foregrip

The 120° retest of `c0440f1` reproduced the user’s detachment report. During a strafe the glove reached 0.746 m from
the grip while the gun and its attachments stayed aligned. The gate released when the third-person arm swung away or
too fast. The original first-person hand stayed about 0.14 m from the fitted grip throughout the same strafe.

When the animated copy keeps the game’s weapon socket, the fitted-grip gate now uses the unmodified first-person
hand and the same distance check as the reach used with Animated arms off. A reload or held action takes precedence.
The hand releases when it moves away from both the fitted grip and the gun’s own IK target, including unflagged
actions. The native check applies only when the same fitted grip is verified on the current gun. The body-hand gate
still handles weapons without a verified fitted grip and the alternate path that writes the copied socket.

The BR-14 replay kept the gate latched through turns and strafes. Sharp turns still separated the hand from the grip
by as much as 0.159 m because the shoulder could fall outside the normal reach and the solver limited the hand’s
motion per frame. Once the hand has settled on a verified grip, it now follows the grip’s position and rotation every
frame. The shoulder can move a bounded extra distance toward the grip to keep the solve in range without changing
bone lengths. Taking and releasing the grip still ease through the existing blend.

The final 120° Bodycam replay used the player’s BR-14 Adjudicator with its fitted grip. The log recorded 961 of 961
held frames across the turn, strafe and walk test window, with 0.000 m maximum glove separation at log precision and
zero releases. The test included sharp yaw reversals and pitch changes. Afterward the reload released the hand and
the grip was retaken, including through shoulder aim. The test session exited cleanly and its temporary settings were
restored byte for byte. Logs and captures are in `~/.cache/tfp-r85/codex-takeover.95tA63/`.

### Stock fore-end during strafe reversals

The AR-23 Liberator with its stock fore-end reproduced the detachment in a
clear-ground replay. Its support wrist moved 517–546 mm relative to the receiver
with the stock presentation and 521–588 mm with the private forearm copy. The
weapon socket stayed within 0.002 mm. The grip log recorded releases for
third-person hand speed or distance with no reload or held action.

With the native weapon socket retained, a single verified, readable `IK_left`
on the receiver now uses the existing first-person grip check. The body-hand
gate still covers an unverified stock target or a copied weapon socket. Reload
and action holds release first, and the native hand can also release when it
moves away from the target without an action flag. The offline regression
covers a third-person arm swing, the reload and return, and the unflagged release.

The repeat on build 25480438 used the same strafe inputs on a different mission
layout. Peak wrist travel in clear-ground reversals was 10.0 mm with the stock
presentation and 10.8 mm with the private forearms. The grip log recorded no
uncommanded releases in those windows. Reload registered one action release,
dropped the magazine from the linked parts, and reacquired the grip afterward.
[Before replay](/home/goose/.cache/tfp-private-strafe-ab.0yz4xgjx/summary.json) ·
[Fixed replay](/home/goose/.cache/tfp-stock-native-grip.opteth4t/summary.json)

### Planted first-person carry pose

The player described both hands jittering during ordinary movement and
asked to hold the arms in their carry pose until an action needs them.
A 30-second capture of player-controlled movement showed the stock
Liberator through turns, strafes, and a reload at 90° in Stable. Wrist
and elbow coverage varied with framing. The gun and its attachments
stayed aligned in the live attachment trace.

`hand_trace.txt` beside the feel DLL records both wrists and elbows
relative to the receiver and the receiver relative to the camera, at
entry and after the arm drive writes. `plant=on` in the feel build's
`shake_try.txt` selects the experimental carry pose while Animated Arms
is on. The pose uses the game's first-person shoulder roots in weapon
space and preserves the other arm joints in their local spaces. It
keeps the game's current weapon socket, so recoil and weapon sway carry
the hands along. A native action or an arm moving off its last hold
fades the affected pose back to the game's current animation. A
different weapon or stance clears the old hold.

The first live trace, on mission 503, verified all three Liberator
strafe and turn passes with the same inputs. The table reports maximum
movement between adjacent frames relative to the receiver at the arm
drive's write point.

| Liberator pass | Left elbow | Left wrist | Right elbow | Right wrist |
| --- | ---: | ---: | ---: | ---: |
| Copied arms A | 33.13 mm | 8.70 mm | 29.45 mm | 0.33 mm |
| Planted carry, 233 frames | 0.00 mm | 0.00 mm | 0.00 mm | 0.00 mm |
| Copied arms C | 30.86 mm | 8.20 mm | 30.38 mm | 0.33 mm |

Receiver motion remained visible. Reload and shoulder aim each
released the carry pose and returned both arms to full weight. The
first Senator and MG-43 passes held the right wrist and elbow but
never planted the left. The follow-up learns each arm independently
after its native wrist remains within 6 mm and 6° of the candidate
for 260 ms in a ready stance. This lets the trigger hand settle while
the offhand is still completing its draw.

[Player's footage](/home/goose/.cache/tfp-prone-clear.GgolrJJv/user-two-hand-repro.mp4) ·
[First Liberator comparison](/home/goose/.cache/tfp-planted-carry.cALUfdsD/liberator-carry-comparison.mp4) ·
[First live trace summary](/home/goose/.cache/tfp-planted-carry.cALUfdsD/comparison-summary.json)

Mission 377 repeated the test at 90° with each weapon drawn on the
first-person rig. The stock Liberator, P-4 Senator, and MG-43 each held
both planted poses through all 233 movement samples. Peak elbow
movement relative to the receiver was at most 0.1 mm. The LAS-5 Scythe
used its native arm pose and also measured steady through 233 frames.
For the weapons added mid-mission, the first equip calls changed the
reported wielded entity while its receiver remained on the body.
Those runs supplied no hands trace. Loading into the holstered primary
slot and drawing it through the normal weapon switch attached the new
receiver to the rig.

The properly drawn Liberator with a resident Vertical Grip exposed a
different limit. The first planted build used the native hand under
the receiver, which stayed 137 mm from the fitted grip's hand target.
The copy put the hand on the fitted target. The planted path now
starts with the existing fitted-grip reach when the attachment is
verified. The reach supplies the left-arm pose and the arm drive owns
the writes and restoration alongside the planted trigger hand.

[Follow-up trace summary](/home/goose/.cache/tfp-planted-settle.mck53vLJ/comparison-summary.json) ·
[Liberator side-by-side](/home/goose/.cache/tfp-planted-settle.mck53vLJ/liberator-carry-comparison.mp4)

On mission 32 the fitted Liberator used the actual 13-node Vertical
Grip with grip node 8. The ordinary shot, reload and aim sequence
showed both arms release and return to full carry weight. During the
movement pass, both arms were fully planted in all 233 samples. The
support hand was at most 8 mm from the posed grip target in seven
complete one-second windows and ended on the target at log precision.
The 90° game-window capture shows the support glove on the attachment.
The feature remains a feel-build experiment while wider FOVs,
additional weapons and action sequences are checked.

[Fitted Liberator comparison](/home/goose/.cache/tfp-planted-grip.DWgVCHgb/fitted-liberator-carry-comparison.mp4) ·
[Receiver-relative trace](/home/goose/.cache/tfp-planted-grip.DWgVCHgb/comparison-summary.json) ·
[Grip-target trace](/home/goose/.cache/tfp-planted-grip.DWgVCHgb/fitted-grip-summary.json)

#### 120° stance and movement replay

Mission 28 ran with the same fitted-reach candidate, a measured 120°
hip FOV, and a real Vertical Grip on the Liberator. One sequence
covered standing strafes and turns, crouch strafes and turns, going
prone, a prone turn, and rising. The game reported each intended
stance in all three Liberator passes. A fourth pass drew the
Senator on the first-person rig and used the same Bodycam sequence.

| Pass | Peak elbow step relative to the weapon, stance sequence | Peak wrist step |
| --- | ---: | ---: |
| Fitted Liberator, Stable, copied arms | 28.53 mm | 6.57 mm |
| Fitted Liberator, Stable, planted | 1.99 mm | 0.41 mm |
| Fitted Liberator, Bodycam, planted | 5.19 mm | 2.04 mm |
| Senator, Bodycam, planted | 0.10 mm | 0.00 mm |

Both arms held full weight in all sampled settled-stance windows
of the planted passes. The fitted left hand stayed within 5 mm
of the posed grip target in Stable and within 6 mm in Bodycam
in the complete one-second grip samples. The native reload, aim,
and sprint paths each resumed the hold afterward. The frame
samples kept the weapon and visible sleeves in view during the
stance checks. This pass used the harness's current armour.

[120° Liberator comparison](/home/goose/.cache/tfp-planted-wide.ZvefVHHf/wide-liberator-comparison.mp4) ·
[Stance and motion logs](/home/goose/.cache/tfp-planted-wide.ZvefVHHf/wide-summary.json) ·
[120° Bodycam Senator frames](/home/goose/.cache/tfp-planted-wide.ZvefVHHf/wide-bodycam-senator-frames.jpg)

#### Planted carry as the feel-build default

Animated arms now uses the regular first-person rig's planted carry
pose by default. It learns the hands independently in the weapon's
frame. Each hand follows the receiver during ordinary movement and
recoil. Fitting a grip or changing its thumb pose refreshes the
support hand's capture only. The `plant=off` lever lets the harness
compare against the body-copy path.

A reload frees the support hand. A settled trigger hand stays planted
while the native pose keeps its wrist within 20 mm and 12° of the
hold. If the trigger hand leaves, the stock animation keeps control
of it until the reload ends. Aim and weapon transitions can release
both arms. The arm-drive fixture exercises both trigger-hand reload
paths and switching off a fitted grip while keeping the trigger hand
planted.

Mission 39 ran at 90° in Bodycam with the regular stock loadout on
the secondary display. Both hands were fully planted in all 233
samples of the Adjudicator strafe-and-pan script and all 233 samples
of the Senator run. The copied Adjudicator elbows moved up to 22.10
and 25.69 mm per frame relative to the weapon. The planted elbows
and wrists were steady at trace precision. Across two Adjudicator
reloads, the trigger wrist remained planted in all 100 sampled
interior frames. The native support hand traveled about 450 mm
relative to the weapon. Both arms returned to the carry pose
after the reload and subsequent aim. The fitted Liberator movement
check above used the earlier candidate. A new fitted reload check
and broader weapon coverage are still pending.

[Stock movement comparison](/home/goose/.cache/tfp-carry-capture.LVGLStbk/stock-primary-carry-comparison.mp4) ·
[Adjudicator reload footage](/home/goose/.cache/tfp-carry-capture.LVGLStbk/plant-reload-aim-1.mp4) ·
[Reload measurements](/home/goose/.cache/tfp-carry-capture.LVGLStbk/reload-intervals.json)

#### Support elbow after ADS

Mission 20 ran the 120° Bodycam action replay with the Adjudicator
and Senator in the harness profile. The Adjudicator had a fitted
grip. Crouch and prone movement retained carry after each stance
change. Sprint, dive and full ADS yielded to the game. During the
crouched ADS exit, the support elbow moved up to 51.42 mm in one
frame relative to the receiver as it returned to carry. The trigger
wrist stayed fixed relative to the receiver. The attempted ammo
check opened the weapon wheel. The melee input produced no recorded
arm action and remains unverified.

The planted pose now returns over 300 ms. Release still uses 120 ms
so the game's action can move the arm promptly. Mission 23 repeated
the crouched ADS input at the same field of view and with the same
loadout in a separate location. In the first 400 ms after aim exit,
the largest support-elbow step was 33.88 mm and the support-wrist
step fell from 14.02 to 11.86 mm. The receiver's largest step was
about 64 mm in both passes. Both arms were fully planted 300 ms
after exit in the revised pass. The revised grenade replay also
returned both arms to carry. The dive input in mission 23 did not
produce a confirmed dive.

The opt-in pre-draw armor fix was enabled in these tests. Its watch
reported zero visible body meshes across 15 sampled draws after a
throw and four swaps in mission 20, and across three sampled draws
after a throw in mission 23.

[ADS exit comparison](/home/goose/.cache/tfp-arm-return.FpiIXmyK/ads-arm-return-comparison.mp4) ·
[ADS return measurements](/home/goose/.cache/tfp-arm-return.FpiIXmyK/ads-return-comparison.json) ·
[Action matrix](/home/goose/.cache/tfp-regular-action-matrix.PWLFhsS9/action-summary.json) ·
[Grenade and swap render checks](/home/goose/.cache/tfp-regular-action-matrix.PWLFhsS9/render-draw-summary.json)

#### Normal MG-43 pickup, Senator reload and the missing melee motion

In mission 71, a ground-spawned MG-43 was picked up with the normal
interact input. The same entity was confirmed in the support slot,
in hand, and on the regular first-person rig. Both hands stayed
planted through the recorded turns and burst. During the reload,
both eventually followed the game and then returned to carry.
The equipped Senator also released its trigger hand once its
reload moved it out of the grip, then replanted both hands.
The same ground-pickup approach did not equip the Liberator in
mission 28.

The Adjudicator emitted three ordinary melee animations under the
same input in third person. During the matching planted first-person
pass, both wrists remained fixed relative to the receiver and the
receiver moved at most 4.91 mm in a frame. The copied pass confirmed
the underlying body weapon swing, even though the weapon's visible
first-person movement was still small. The existing action selector
reported idle or crouch through the swing.

Mission 28 logged the body socket in the existing arm alignment
frame. Its displacement during the tested melee repeats reached
0.76–0.88 m across the standing and crouched Adjudicator and the
standing Senator. Ordinary Adjudicator turns and strafes reached
0.43 m and 127°, while the fire sequence reached 0.10 m and 9°.
The movement sample rules out a simple low displacement-and-angle
trigger.

[Normal MG-43 pickup and fire](/home/goose/.cache/tfp-melee-normal-equip.9fYxWv9O/normal-mg43-pickup.mp4) ·
[Senator reload](/home/goose/.cache/tfp-melee-normal-equip.9fYxWv9O/senator-reload.mp4) ·
[Third-person melee frames](/home/goose/.cache/tfp-melee-normal-equip.9fYxWv9O/third-person-melee-detail.jpg) ·
[Body alignment frame measurements](/home/goose/.cache/tfp-melee-gesture-witness.q36XmEz9/gesture-witness.json)

The read-only `Shake:` trace also records the weapon socket relative
to the nearest shared ancestor of the body's shoulders. The binder
walks the verified body links to find that node. The recorded
fixture resolves it to node 28. The trace reports when a shared
ancestor or a rigid pose is unavailable.

Mission 135 repeated the inputs in the torso frame. The table gives
the greatest displacement from the pre-input hold in each pass.

| Input | Socket displacement |
| --- | ---: |
| Adjudicator turn and strafe | 233 mm |
| Adjudicator burst | 79 mm |
| Adjudicator standing melee | 725 mm |
| Adjudicator crouched melee | 593 mm |
| Senator standing melee | 858 mm |

Every recorded strike crossed 350 mm in a separate episode, and
no sample in the turn, strafe or burst controls crossed it. This
supports testing a torso-relative action gate. Timing before the
first visible movement, simultaneous turning and melee, and more
weapons still need checks. The added trace performs no pose writes.

[Torso-relative measurements](/home/goose/.cache/tfp-torso-gesture.pV37bLKp/torso-witness.json) ·
[Measured action episodes](/home/goose/.cache/tfp-torso-gesture.pV37bLKp/witness-separation.json)

#### Planted melee swing

The feel build can test the swing with `plant_melee.txt` beside
the DLL. During planted hip carry, the driver takes the weapon
socket's change relative to the torso. A fast step combined with
distance and turn from the settled hold starts the swing. The
driver filters a reduced copy of that delta, limits translation
to 110 mm and carries the resolved shoulder roots together with
the weapon socket. The receiver, glove and attachments follow
the same draw-time transform. The game's animation and camera can
read their original joints after the draw. The driver keeps the
filtered delta through repeated timestamps and refuses invalid
root or socket matrices before applying the swing.

Mission 15 recorded eight Adjudicator strikes while standing,
turning or crouching and three standing Senator strikes at 90°.
All played and kept both wrists fixed relative to the receiver at
trace precision. The turn-and-strafe and fire-and-reload controls
had zero swing draws. Mission 454 recorded three MG-43 strikes
at 120° after a normal support pickup. Both wrists stayed on the
weapon. The wide movement, ADS and MG-43 burst controls had no
swing draws.

The first wide run's fitted Adjudicator held its left hand on the
attachment at trace precision while its cached support pose had
zero weight. Requiring both cached poses prevented the three
strikes from playing. The revised gate also accepts the existing
fitted-grip solve when that solve has reached the live attachment.
The fixture verifies a swing with the support cache invalidated
and the solved hand still on the grip.

[Rifle and revolver footage](/home/goose/.cache/tfp-melee-swing.iYVadRnb/melee-demonstration.mp4) ·
[MG-43 at 120°](/home/goose/.cache/tfp-melee-wide-support.B89jaslF/support-wide-melee.mp4) ·
[90° movement and melee trace](/home/goose/.cache/tfp-melee-swing.iYVadRnb/melee-summary.json) ·
[Initial 120° trace](/home/goose/.cache/tfp-melee-wide-support.B89jaslF/melee-summary.json)

Mission 11 used the revised gate on the same fitted Adjudicator at
120° Bodycam. The left cached pose stayed at zero weight, and the
drawn glove remained on the attachment at trace precision. Three
input strikes produced three swings, each returning to carry. The
receiver moved up to 109 mm and turned up to 22° in this run.
The movement and ADS controls produced zero swing draws across
350 paired samples. The trial remains opt-in for broader weapon,
placement and frame-rate coverage.

[Fitted Adjudicator at 120°](/home/goose/.cache/tfp-melee-fitted-wide.ilwml7Xj/rifle-wide-melee.mp4) ·
[Fitted-grip replay trace](/home/goose/.cache/tfp-melee-fitted-wide.ilwml7Xj/melee-summary.json)

Mission 199 equipped an AR-23 Liberator through the native briefing
menu on a disposable profile. It drew on the regular rig at 120°
Bodycam. The five replay phases each rendered at 59.8 FPS on
average. The three standing strikes and two turning strikes played,
moving the receiver up to 110 mm and 29°. Both wrists stayed fixed
relative to the receiver at trace precision. The fast movement,
ADS and reload phases had no melee draws across 1,073 paired
samples. During the reload, the support arm released for the
animation while the trigger hand stayed planted. Both returned
to full carry weight afterward.

[60 FPS Liberator melee](/home/goose/.cache/tfp-briefing-fps.ytWDOp75/rifle-wide-melee.mp4) ·
[60 FPS Liberator reload](/home/goose/.cache/tfp-briefing-fps.ytWDOp75/rifle-reload.mp4) ·
[Melee trace](/home/goose/.cache/tfp-briefing-fps.ytWDOp75/melee-summary.json)

#### Melee as the feel-build default

The feel build enables the action-gated melee swing on the regular
first-person rig during planted carry. `plant_melee_off.txt` beside
the DLL restores the previous melee behavior for comparison.

Mission 20 used the native briefing loadout with the SG-8 Punisher
and P-2 Peacemaker. The replay drew both weapons on the regular rig
in Stable at 120° hip FOV. All seven phases averaged 59.8 FPS. The
Punisher played three standing and two turning strikes, and the
Peacemaker played all three standing strikes. Both wrists stayed
fixed relative to the receiver during the strikes at trace precision.
Strafing, turning, ADS, a shot and single-shell reload, and sprinting
into a dive produced zero swing draws across 1,555 paired samples.
The reload freed the support hand while the trigger hand stayed on
the grip, then returned both hands to full carry weight. At the
fastest release frame the support wrist moved 110 mm relative to the
receiver after the arm drive wrote the pose, compared with 86 mm in
the trace at entry. Compare the visible handoff against a native-only
reload before adjusting its timing. Repeated shell insertions and
more weapon and armour combinations still need gameplay checks.

[Punisher turning melee](/home/goose/.cache/tfp-melee-stable-default.Z2AhXg0Y/rifle-turn-melee.mp4) ·
[Punisher movement](/home/goose/.cache/tfp-melee-stable-default.Z2AhXg0Y/rifle-wide-movement.mp4) ·
[Punisher reload](/home/goose/.cache/tfp-melee-stable-default.Z2AhXg0Y/rifle-reload.mp4) ·
[Peacemaker melee](/home/goose/.cache/tfp-melee-stable-default.Z2AhXg0Y/sidearm-melee.mp4) ·
[Melee trace](/home/goose/.cache/tfp-melee-stable-default.Z2AhXg0Y/melee-summary.json) ·
[Action trace](/home/goose/.cache/tfp-melee-stable-default.Z2AhXg0Y/action-summary.json)

#### Support hand release for reloads

Mission 23 fired three separate Punisher rounds before each reload
and alternated native and planted arms twice on the same loadout.
The reload lasted 1.47 seconds in each pass. In the first 250 ms,
the largest support-wrist step relative to the receiver was 80 mm
with native arms and 110–112 mm with the planted blend. The elbow
step rose from 79 mm to 119–120 mm. The trigger wrist stayed planted.

When the native reload starts, the driver now takes the difference
between the current support pose and the planted pose. It applies
that difference to the moving native pose and fades it over the
existing 120 ms release. An interrupted reload finishes the release
before blending back to carry. The fixture covers the wrist following
the native reach while it fades, a planted trigger hand, and an early
reload interruption.

Mission 28 repeated the native and revised planted passes twice
with the Punisher at 120° in Stable. The revised peak support-wrist
step was 80–81 mm, compared with 81 mm in the native passes. The
revised peak elbow step was 79–80 mm, compared with 80–81 mm native.
The trigger wrist stayed planted during both reloads. Both wrists
and elbows stayed fixed relative to the receiver in all 169 frames
of the separate turn-and-strafe control at trace precision.

Mission 110 compared planted and native magazine reloads for the
AR-23 Liberator and P-2 Peacemaker under the same camera settings.
The largest support-wrist step in the first 250 ms differed by less
than 0.2 mm between the modes for either weapon. Both planted passes
returned to full carry. The Liberator's trigger wrist stayed planted.
On the Peacemaker it took a 57 mm step about 430 ms into the reload
as the trigger hand released, compared with a 7 mm peak in the
native pass. The native wrist was still within 19 mm of the planted
position on the release frame. The intermediate joint blend sent it
farther from the grip than either endpoint. This is a separate
release to resolve on the trigger arm.

[Recorded reload comparison](/home/goose/.cache/tfp-shotgun-release.9Titbvux/punisher-reload-comparison.mp4) ·
[Native and previous planted measurements](/home/goose/.cache/tfp-shotgun-handoff.ZY57HKOs/handoff-summary.json) ·
[Native and revised shotgun measurements](/home/goose/.cache/tfp-shotgun-release.9Titbvux/handoff-summary.json) ·
[Liberator reload](/home/goose/.cache/tfp-magazine-release.uDaRZGV7/liberator-reload.mp4) ·
[Peacemaker reload](/home/goose/.cache/tfp-magazine-release.uDaRZGV7/peacemaker-reload.mp4) ·
[Magazine reload measurements](/home/goose/.cache/tfp-magazine-release.uDaRZGV7/handoff-summary.json)

#### Trigger hand release for reloads

At the Peacemaker release the native trigger wrist turned 13° and
was 19 mm from the planted pose. The independent shoulder and
forearm blends carried the wrist as far as 93 mm from its hold.
Native arms travelled at most 21 mm during the same reload.

When the trigger hand yields, the arm drive now blends its wrist
in the weapon socket's frame and solves the shoulder and forearm
to that wrist with the existing two-bone reach. The mixed elbow
gives the bend direction, and the rig's bone lengths remain the
same. The release criteria and the fully planted pose are the
same as before. The fixture rotates two opposing arm joints
between poses with the wrist in the same position. It reproduces
the departure on the previous build and verifies that the new
blend keeps the wrist within 1 mm until native motion takes over.

Mission 454 checked both hands were fully planted before each
revised pass at 120° in Stable at 59.8 FPS. The Peacemaker's peak
trigger-wrist step fell from 57 mm to 5.8 mm in two standing
repeats and 5.9 mm while turning and strafing into the reload.
Its native pass peaked at 6.5 mm. The total trigger-wrist excursion
from the hold fell from 93 mm to 21 mm, the same as the native
pass. Both hands returned to full carry after each reload. In the
separate turn-and-strafe control, both wrists and elbows stayed
fixed relative to the receiver across 171 frames at trace precision.
On the Liberator the trigger hand stayed planted and the maximum
support-wrist step was 108 mm in both modes.

At the first landing on mission 71, both Peacemaker carry weights
stayed at zero even with both native wrists steady for 648 ms before
firing. The camera trace showed a 10.2° downward look after the
swap. The existing rest gate accepts pitch within 8° of level.
The retry levelled the view after each swap and required ten
consecutive draws with both hands fully planted before each planted
comparison. This points to the pitch gate as a carry-acquisition
limit to reproduce separately.

[Recorded Peacemaker comparison](/home/goose/.cache/tfp-trigger-preflight.VI6TaueN/peacemaker-reload-comparison.mp4) ·
[Previous measurements](/home/goose/.cache/tfp-trigger-reload.WQrNOuw1/previous-trigger-summary.json) ·
[Revised measurements](/home/goose/.cache/tfp-trigger-preflight.VI6TaueN/trigger-summary.json) ·
[First landing measurements](/home/goose/.cache/tfp-trigger-reload.WQrNOuw1/trigger-summary.json)

#### Learning planted carry at different look angles

Mission 38 reproduced the acquisition failure after a swap to the
Peacemaker at 34° down and a swap back to the Liberator at 31° up.
Neither arm took a planted weight in either angled replay. At level
pitch both hands planted on the Liberator, and a final level swap
planted both Peacemaker hands within 0.56 seconds of the first draw.

Planted carry learns steady first-person wrists relative to the
weapon socket, so its learner now accepts an otherwise valid rest
at any pitch. The drive still requires a valid stance, low ground
speed, no firing, a proven native rig and steady wrists. The
body-based rest alignment keeps its existing 8° pitch limit.

Mission 9 repeated both swaps in Stable at 120° and about 60 FPS.
Both hands reached full planted weight about 0.55 seconds after
the first draw at 35° down on the Peacemaker and 31° up on the
Liberator. Both wrists and elbows stayed fixed relative to the
receivers through the following turns and strafes at trace
precision. The normal reloads released the hands they used and
both weapons returned to full carry while still angled. The
Liberator's trigger hand stayed planted through its reload.

With Bodycam selected, both hands also planted about 0.55 seconds
after drawing the Liberator at 59° down and the Peacemaker at 63°
up. The replay verified each weapon on the regular native rig.

[Recorded downward swap comparison](/home/goose/.cache/tfp-pitch-carry.UCbFbefR/downward-swap-comparison.mp4) ·
[Previous angle measurements](/home/goose/.cache/tfp-pitch-baseline.F1zLBZEs/pitch-summary.json) ·
[Revised angle measurements](/home/goose/.cache/tfp-pitch-carry.UCbFbefR/pitch-summary.json)

#### Learning planted carry during walking swaps

The feel build now lets the native carry learner run during ground
movement. It still needs a verified ready stance and stable wrists
relative to the weapon. Firing blocks learning. The body-based
rest alignment continues to require a stationary player.
`plant_stationary=on` in `shake_try.txt` restores the previous
speed gate for comparisons.

Mission 23 compared both policies on the same Liberator and
Peacemaker loadout at 120° and 59.8 FPS. With the stationary gate,
both arms remained unplanted across each strafe and reached full
weight 2.84–2.87 seconds after the first draw, after the player
stopped. The revised policy planted both arms about 0.55 seconds
after the draw at measured ground speeds of 1.8–2.6 m/s. It held both
wrists and elbows fixed relative to the receiver in 91–92 moving
frames per replay. Both directions passed in Stable and Bodycam.

[Recorded walking swap comparison](/home/goose/.cache/tfp-moving-carry.1rE8cI0l/moving-swap-comparison.mp4) ·
[Ground-motion and hand measurements](/home/goose/.cache/tfp-moving-carry.1rE8cI0l/moving-summary.json)

#### Automatic sidearm, beam weapon and belt-fed support checks

Mission 15 used the game briefing's P-19 Redeemer and LAS-5 Scythe.
Selecting the MG-43 stratagem loaded its assets. The harness
spawned the ground pickup and used the normal interact input.
Every measured weapon was verified in hand on the regular
first-person rig.

| Weapon | Time to full carry after moving draw | Moving frames fully planted | Native reload |
| --- | ---: | ---: | --- |
| P-19 Redeemer | 0.550 s | 81 | Magazine |
| LAS-5 Scythe | 0.551 s | 83 | Heat sink |
| MG-43 Machine Gun | 0.548 s | 58 | Stationary belt |

At 120° Stable and approximately 60 FPS, both wrists and elbows
remained fixed relative to each receiver through the planted
movement samples at trace precision. All three replays began the
reload with a fully planted carry, released both hands in the actual
reload and returned to full carry. The MG-43's largest trigger-wrist
step was 67 mm during the belt reload. It was the same before and
after the arm drive wrote the joints, when both carry weights were
zero.

The Scythe's support hand temporarily released on two of the moving
beam bursts beside a rock. Its native wrist moved about 14 cm from
its prior hold while its trigger hand stayed planted. The stationary
beam pass held both hands until the heat-sink reload. Open ground
and close cover need separate moving beam replays to tell which part
of that motion the player should see.

[Recorded reloads](/home/goose/.cache/tfp-weapon-native.bhEV0XTG/reloading-weapon-matrix.mp4) ·
[Weapon and hand measurements](/home/goose/.cache/tfp-weapon-native.bhEV0XTG/matrix-summary.json)

#### Scythe beam firing and the support hand at rocks

Mission 199 repeated a Scythe strafe from the same open-ground
position with the beam off and on. Both hands stayed planted. The
beam pass travelled 4.94 m and its native support wrist moved
1.71 mm relative to the receiver.

The first rock approach ran short of contact. Mission 50 started
close to a rock that deflected the forward input along its face.
The player used the same starting position for each pass. Both
the forward approach and the forward-left pass released the
support hand with the beam on or off. The trigger hand stayed
planted in all four passes. The forward beam pass ended with the
support hand still released beside the rock.

The native-arms repeat of the forward approach had the same
147 mm support-wrist excursion as the planted pass. The fastest
wrist step rose from 12.83 mm in native arms to 26.45 mm in the
planted pass. The other planted cover passes peaked at
25.50–26.55 mm while their incoming poses peaked at 12.45–13.21 mm.
Preserve the native cover reach and smooth the release from the
held pose into that motion.

[Open ground, planted cover and native cover footage](/home/goose/.cache/tfp-scythe-contact.vskgYxSa/scythe-cover-comparison.mp4) ·
[Open-ground measurements](/home/goose/.cache/tfp-scythe-cover.6y65FmF2/cover-summary.json) ·
[Cover and native control measurements](/home/goose/.cache/tfp-scythe-contact.vskgYxSa/cover-summary.json)

The support arm now follows a reach from its planted pose using the
pose difference captured at release. It can release early when the
native wrist is more than 45 mm from the hold and moving away faster
than 0.27 m/s. The pose difference fades over 220 ms. The explicit
reload continues to use its own release timing.

Mission 37 repeated the Scythe at 120° Stable and 60 FPS. Both wrists
and elbows stayed fixed relative to the weapon throughout the open
strafe, with the beam off and on. The first approach to cover also
kept both hands planted. A closer approach toward the rock beside
the bunker produced a 141 mm native support reach in both passes.
The trigger wrist stayed planted, and the support wrist reached its
native pose with peak drawn steps of 17.17 mm walking and 17.40 mm
with the beam on. Their incoming steps peaked at 12.28 and 12.48 mm.
The previous build peaked at 25.50–26.55 mm at a different rock.
Both closer passes ended against cover with the support hand
released. The arm-drive fixture checks that the wrist returns to
plant after the reach, and that slow drift within the hold stays
filtered.

[Open-ground and cover footage](/home/goose/.cache/tfp-scythe-release.OghChpTy/scythe-planted-arms.mp4) ·
[Mission 37 hand and movement measurements](/home/goose/.cache/tfp-scythe-release.OghChpTy/cover-summary.json)

#### Liberator turn, strafe and moving reload

Mission 20 tested the support-arm release candidate with the
AR-23 Liberator, the regular first-person rig, 120° Stable and 60 FPS.
The planted and native turn passes both travelled 3.2 m and ended
18–19° from their starting heading. Both wrists and elbows stayed
fixed relative to the rifle in both modes to trace precision. The
native turn was replayed after a loss of focus to match the first
pass's travel and heading.

The player travelled 3.15 m during the planted reload and 2.98 m
during the native reload. The planted support hand released for the
magazine and returned to full carry. The trigger wrist and elbow
stayed fixed relative to the rifle. The support wrist's largest step
in the first 250 ms was 77.72 mm planted and 77.73 mm native. The
largest step across the reload was 108.58 mm planted and 108.41 mm
native. Those moves were present in the game pose at entry.

[Turn and reload footage](/home/goose/.cache/tfp-liberator-candidate.iYAaYrnX/liberator-turn-and-reload.mp4) ·
[Paired hand traces and movement](/home/goose/.cache/tfp-liberator-candidate.iYAaYrnX/liberator-summary.json)

#### Punisher pump cycles with planted carry

Mission 39 drew the SG-8 Punisher on the regular first-person rig
and compared planting on and off at 120° Stable and 60 FPS.
Both modes used the fitted-grip adjustment. Each mode cycled the
pump twice standing and once while strafing, then refilled the
spent shells. The strafing passes covered 4.90 m with planting on
and 5.87 m with planting off.

The native support wrist moved 140 mm rearward on each cycle.
The rendered stroke was 117–119 mm in both modes, and the rendered
wrist reached 20 mm of rearward travel 49–51 ms after the incoming
wrist in both. Through the shooting and reload passes, planting
kept the trigger wrist and elbow fixed relative to the receiver.
The support hand returned to its planted pose after each shell reload.

The grip trace's worst drawn wrist distance from the fitted target,
in the one-second samples ending before reload, was 36 mm standing
and 27 mm strafing with planting enabled. With planting disabled
it was 84 mm standing and 81 mm strafing. A subsequent per-frame
grip trace can separate movement of the fore-end from delay in the
hand tracking it.

[Standing and strafing footage](/home/goose/.cache/tfp-punisher-pump.meAYvnJW/punisher-pump-comparison.mp4) ·
[Pump measurements](/home/goose/.cache/tfp-punisher-pump.meAYvnJW/pump-summary.json) ·
[Trace verification](/home/goose/.cache/tfp-punisher-pump.meAYvnJW/verification.log)

The hand trace now records the fitted grip node in receiver space
at entry and after the writes. The written row also records the
fitted wrist target and the solver's wrist before planting when the
solver has a target. These fields use the existing hand-trace flag.

Mission 484 repeated the standing and strafing comparison with this
trace. In all six cycles the grip node, fitted target, solver wrist
and rendered wrist crossed 20 mm of rearward travel on the same
frame. That frame came 49–51 ms after the incoming game wrist
crossed 20 mm.

Before the pump moved, the fitted solver put the wrist 80–83 mm
above its target while the grip node was stationary to trace
precision. With planting enabled, peak rendered separation was
26.6–35.5 mm. The next correction belongs in the fitted reach
during the stationary part of the cycle. Keep the grip's existing
rearward timing and let the support hand go for shell reloads.

[Per-frame grip and wrist comparison](/home/goose/.cache/tfp-punisher-grip-replay.mFqxsnjs/punisher-grip-timing.png) ·
[Diagnostic measurements](/home/goose/.cache/tfp-punisher-grip-replay.mFqxsnjs/grip-diagnosis.json) ·
[Standing and strafing footage](/home/goose/.cache/tfp-punisher-grip-replay.mFqxsnjs/punisher-pump-comparison.mp4)

#### Keep the planted wrist on a moving fitted grip

A first-person reach now follows the same selected grip directly
after it has settled there. The normal reach still acquires a new
grip and yields for reload. Mission 3 verified that direct tracking
removed the fitted solver's lift. The planted arm's existing blend
still lagged the pump by two frames at 20 mm of rearward travel
and left up to 72 mm between the drawn wrist and its target.

Planted carry records the fitted node's socket-space pose when it
learns the support arm. When the same settled grip moves, the
planted arm solves to the fitted wrist while the shoulder and elbow
blend. The correction engages above 3 mm of translation or 2° of
rotation from the grip's captured pose.

Mission 32 repeated two standing pump cycles and one strafing
cycle in each mode at 120° Stable and 60 FPS. In every cycle the
wrist and grip crossed 20 mm rearward on the same frame. With
planting on, peak rendered wrist distance from the target was
2.28 mm, 3.93 mm and 3.77 mm, compared with 26.6–35.5 mm in
the previous planted test. The trigger wrist and elbow stayed
planted through both shell reloads. The support hand released to
load the shells and returned to full carry.

[Previous and updated gameplay](/home/goose/.cache/tfp-punisher-plant-follow.rv4fYIVs/punisher-pump-before-and-after.mp4) ·
[Updated measurements](/home/goose/.cache/tfp-punisher-plant-follow.rv4fYIVs/grip-diagnosis.json) ·
[Direct-solver trial measurements](/home/goose/.cache/tfp-punisher-grip-follow.dlbQRWXA/grip-diagnosis.json)

#### Fixed Vertical Grip after the moving-grip correction

Mission 23 checked the support-wrist candidate on an AR-23
Liberator with a resident 13-node Vertical Grip on grip node 8.
The normal draw attached the rifle to the regular first-person rig.
The Stable and Bodycam passes ran at 120° and about 60 FPS.

The two planted turn-and-strafe passes each travelled about 5.3 m
and ended 18–19° from their starting headings. The two wrists
and elbows held the same positions and rotations relative to the
rifle at trace precision. The fixed grip did not move relative to
the receiver. The receiver still moved relative to the camera,
by up to 24 mm in Stable and 25 mm in Bodycam. The modeled fitted
wrist target stayed within 4.63 mm in Stable and 4.58 mm in Bodycam.
In the comparable Stable pass with planting off, the support elbow travelled 24.96 mm
relative to the rifle while the solver wrist followed the target.

In the two planted reloads the player moved about 3.1 m during
the reload animation. The support arm was released and both
arms were back at full carry within 0.42 seconds of reload end.
The trigger wrist stayed planted. Peak opening steps for the
support wrist were 75.18 mm in Stable and 75.00 mm in Bodycam,
against 77.98 mm with planting off in Stable.

[Stable and Bodycam footage](/home/goose/.cache/tfp-fixed-grip-carry.D5HHMZRY/fitted-liberator-carry.mp4) ·
[Planting on and off in Stable](/home/goose/.cache/tfp-fixed-grip-carry.D5HHMZRY/liberator-planted-arms-comparison.mp4) ·
[Carry and reload measurements](/home/goose/.cache/tfp-fixed-grip-carry.D5HHMZRY/fixed-grip-summary.json)

#### Moving draws and reloads on the Peacemaker and Railgun

Mission 13 used the regular rig at 120° Stable and about 60 FPS.
The briefing supplied the P-2 Peacemaker and the Railgun stratagem.
The RS-422 Railgun entered the loadout through a ground pickup.
The harness alternated strafe directions during the draws and
compared stationary reloads with Animated Arms on and off.

| Draw | Time to full carry | Speed at full carry | Moving frames fully planted |
| --- | ---: | ---: | ---: |
| Liberator to Peacemaker | 0.55 s | 2.94 m/s | 83 |
| Peacemaker to Railgun | 0.55 s | 3.80 m/s | 68 |
| Railgun to Liberator | 0.55 s | 2.92 m/s | 78 |

Both wrists and elbows stayed at the same receiver-relative position
in those planted samples at trace precision. The Peacemaker held both
arms through two shots before a partial-magazine reload. The Railgun
held them through charge and discharge. Both arms yielded during
each reload and returned to full carry within 0.31 seconds of the
reload ending.

The Peacemaker's peak support wrist step was about 199 mm in both
passes, after the mod had released that arm. Planting reduced the peak
trigger elbow step from 91.50 mm to 47.59 mm. On the Railgun the trigger
wrist peaked at about 62 mm in both passes, after the mod's hold reached
zero. The trigger elbow peaked at 61.05 mm with planting active and
45.85 mm with Animated Arms off. The larger planted step occurred
near the end of the elbow's fade to the native reload.

[Recorded draws and reloads](/home/goose/.cache/tfp-native-carry-swaps.dCGHIL4p/sidearm-support-swaps.mp4) ·
[Carry and reload measurements](/home/goose/.cache/tfp-native-carry-swaps.dCGHIL4p/swap-and-reload-summary.json)

#### Ease the trigger arm during reload

The trigger arm's joint blend now eases in and out during a reload
that needs it. The wrist solve uses the existing linear release.
Mission 43 repeated the moving draws and stationary reloads on the
regular rig at 120° Stable and about 60 FPS.

| Reload | Previous planted elbow peak | Eased elbow peak | Native elbow peak |
| --- | ---: | ---: | ---: |
| RS-422 Railgun | 61.05 mm | 54.60 and 54.68 mm | 45.93 mm |
| P-2 Peacemaker | 47.59 mm | 54.75 mm | 91.54 mm |
| AR-23 Liberator | Trigger arm stayed planted | 0.00 mm | 47.64 mm |

The Railgun's peak trigger wrist step was about 62 mm in each
mode, after the hold reached zero. The Liberator's trigger wrist
stayed planted and its support wrist followed its reload. Both hands
returned to full carry about 0.30 seconds after each planted reload.
The wrists and elbows stayed steady relative to each weapon after
the moving draws.

An experimental solver turned the elbow's bend around the wrist
axis during release. In a fixture with opposite elbow bends, it
reduced a 396 mm flip to a series of steps of at most 113 mm while
holding the wrist. Mission 484 measured a 94.86 mm Peacemaker elbow
step with that solver and 91.50 mm with Animated Arms off. The
worktree keeps the easing method.

[Railgun reload at half speed](/home/goose/.cache/tfp-trigger-elbow-fade.PVSgXXAG/railgun-reload-comparison.mp4) ·
[Easing measurements](/home/goose/.cache/tfp-trigger-elbow-fade.PVSgXXAG/swap-and-reload-summary.json) ·
[Experimental solver measurements](/home/goose/.cache/tfp-trigger-elbow-arc.jkyCBpO8/swap-and-reload-summary.json)

#### Begin a gradual trigger-hand release earlier

The Railgun's native trigger wrist starts moving away several frames
before crossing the 20 mm contact limit. With the previous handoff,
the elbow was still catching up while the native reach accelerated.
During reload, steady outward wrist motion at 0.12 m/s for at least
60 ms of qualifying samples can now start release between 8 and
16 mm of displacement. Each sample contributes up to 20 ms, so a
brief grip adjustment observed in two coarse frames keeps its hold.
The ordinary contact limit still handles a reach that passes through
that range too quickly.

Mission 135 tested the change at 30 FPS. Both Railgun releases started
about 134 ms after reload began, with the native wrist 15.4 mm from
its hold. The trigger elbow peak was 87 mm per sampled frame in both
passes and in the native comparison. The Peacemaker used its ordinary
handoff at 18.6 mm. Its trigger elbow peaked at 108 mm with planting
and 168 mm in the stock animation at that frame rate.

Mission 50 used the same DLL at 60 FPS. The Railgun started releasing
at 84–85 ms into the reload, about 66 ms earlier than in mission 43.
Its peak trigger elbow step dropped from about 55 mm to 46 mm in
both passes, close to the stock animation's peak. The Peacemaker
released at 434 ms with a 54.88 mm peak, comparable to 436 ms and
54.75 mm before the change. That ordinary release avoided the 66 mm
peak measured when an earlier trial allowed the cue at 18.4 mm.

During the moving Liberator reloads, the player strafed and panned
through 3.92 m at 30 FPS and 5.31 m at 60 FPS. The trigger wrist
and elbow held their receiver-relative positions at trace precision
throughout both reloads. The support hand released and both hands
returned to full carry.

[Railgun reload comparison at half speed](/home/goose/.cache/tfp-trigger-departure-final60.MdvVLVYs/railgun-reload-comparison.mp4) ·
[60 FPS reload measurements](/home/goose/.cache/tfp-trigger-departure-final60.MdvVLVYs/swap-and-reload-summary.json) ·
[30 FPS reload measurements](/home/goose/.cache/tfp-trigger-departure-30.q6oTrz7q/swap-and-reload-summary.json)

#### Sprint and ADS in the harness profile's 90° Bodycam view

Mission 39 compared the stock Liberator with Animated Arms on and
off at 60 FPS. Each pass entered and left a forward sprint, then
entered full ADS standing and crouched. It strafed and panned in
both ADS stances before returning to hip carry. The game identified
each action, and the regular first-person camera remained active
through the sampled transitions.

With planting active, both carry weights reached zero during each
action and returned to full carry about 300 ms after it ended.
Both wrists and elbows stayed fixed relative to the rifle in the
sampled entry and exit windows, with either arm setting. The rifle
moved relative to the camera during the transitions. Its largest
sampled step on crouched ADS exit was 44 mm with planting and
42 mm with Animated Arms off.

[Stock Liberator sprint and ADS footage](/home/goose/.cache/tfp-sprint-ads-handoffs.xl7cLy9B/liberator-sprint-ads-comparison.mp4) ·
[Stock Liberator hand and camera measurements](/home/goose/.cache/tfp-sprint-ads-handoffs.xl7cLy9B/handoff-summary.json)

Mission 11 repeated those passes with the same build and a real
Vertical Grip. The fitted attachment had 13 nodes and used grip
node 8. The camera remained on the regular first-person path in
the sampled action windows, and the trigger wrist and elbow held
their receiver-relative positions at trace precision.

| Action | Peak support-elbow step at exit, planting active | Animated Arms off | Full carry after exit |
| --- | ---: | ---: | ---: |
| Sprint | 8.62 mm | 7.00 mm | 0.301 s |
| Standing ADS | 46.67 mm | 47.14 mm | 0.434 s |
| Crouched ADS | 47.19 mm | 47.47 mm | 0.418 s |

The stock in-game support pose at entry was steady relative to the
receiver during the ADS exits. The elbow excursion appeared after
the fitted reach wrote the pose, in both arm settings. The attachment
node stayed fixed relative to the receiver and the drawn support
wrist stayed within 3 mm of the modeled grip target during the
first 230 ms after aim exit. The largest fitted elbow steps occurred
about 170 ms after aim exit, while planted carry was still fading in.

[Fitted Liberator sprint and ADS footage](/home/goose/.cache/tfp-fitted-sprint-ads.six0H4FS/liberator-sprint-ads-comparison.mp4) ·
[Fitted Liberator hand and camera measurements](/home/goose/.cache/tfp-fitted-sprint-ads.six0H4FS/handoff-summary.json)

#### Fitted shoulder motion on ADS exit

Mission 37 repeated both ADS exits on the fitted Liberator at
60 FPS in 90° Bodycam, with Animated Arms off. Each pass changed
one input to the fitted reach.

| Fitted reach | Standing support-elbow peak | Crouched support-elbow peak |
| --- | ---: | ---: |
| Camera shoulder, camera elbow direction, natural wrist | 46.76 mm | 48.45 mm |
| Rig shoulder | 0.14 mm | 0.33 mm |
| Rig elbow direction | 44.72 mm | 48.07 mm |
| Fixed grip-node wrist orientation | 44.46 mm | 46.38 mm |

The camera moves relative to the rifle as the sights lower.
Keeping the shoulder fixed to the camera transfers that motion
into the elbow while the wrist is held by the fitted grip. Using
the rig's shoulder for the diagnostic removed that motion.

[Shoulder, elbow and wrist isolation measurements](/home/goose/.cache/tfp-ads-reach-isolation.IWIA1uTM/handoff-summary.json)

For a settled fitted grip, the reach now follows its eye-based
shoulder target at up to 0.6 m/s relative to the receiver. The
wrist still follows the current fitted hold. A different grip
or a fresh reach starts from the current shoulder target.

Mission 28 repeated the standing and crouched ADS walks and the
sprint at 60 FPS and 90° Bodycam. The planted support-elbow peaks
on ADS exit fell from 46.67 and 47.19 mm to 16.54 and 17.40 mm.
With Animated Arms off the revised peaks were 16.43 and 16.56 mm.
The sampled camera stayed in first person, and the support-wrist
peak step during ADS return was about 3.35 mm with planting active.

The planted poses returned to full carry at 568 and 535 ms, about
120–134 ms later than in mission 11. The largest gaps to the modeled
wrist target during that blend were 7.68 and 9.78 mm. After full
carry the largest sampled gap was 2.05 mm. The fitted reach with
Animated Arms off tracked its wrist target within 0.1 mm.

An experimental wrist constraint during partial planting brought
the fitted wrist within 2.17 mm on ADS return. It also introduced
a 15.42 mm wrist step at the end of the sprint handoff when the
carry weight reached one. The worktree keeps the shoulder limit.

[Fitted shoulder comparison at half speed](/home/goose/.cache/tfp-ads-shoulder-follow.v5Zet39L/liberator-ads-shoulder-comparison.mp4) ·
[Shoulder limit measurements](/home/goose/.cache/tfp-ads-shoulder-follow.v5Zet39L/handoff-summary.json) ·
[Experimental wrist constraint measurements](/home/goose/.cache/tfp-ads-seated-grip.HLDzK2hG/handoff-summary.json)

#### Finish carry with the seated wrist pose

When a fixed fitted grip is seated at the start of a return, the
support arm keeps the fitted wrist through the joint blend. The
blend finishes after the shoulder catches up and the modeled wrist
stays within 1 mm and 1° for 80 ms. The final drawn joints and wrist
become the planted pose for subsequent frames.

An intermediate replay in mission 3 brought the sprint-lock step
below 1 mm. It still froze a moving target too early. The modeled
wrist was 25 mm from that frozen pose by the end of the standing
ADS return. Mission 454 repeated the sprint, standing ADS, crouched
ADS, moving reload and the sprint again with settled capture enabled.
Both missions ran at 60 FPS in 90° Bodycam on the fitted Liberator.

| Transition | Time to full support carry | Wrist step when carry locked | Largest seated blend gap |
| --- | ---: | ---: | ---: |
| Sprint | 0.635 s | 0.14 mm | 0.00 mm |
| Standing ADS | 0.601 s | 0.00 mm | 0.00 mm |
| Crouched ADS | 0.586 s | 0.00 mm | 0.00 mm |
| Repeat sprint | 0.636 s | 0.10 mm | 0.10 mm |

The modeled wrist gap over the full sampled ADS returns was at
most 2.13 mm. The previous shoulder-only build reached 9.78 mm.
The support elbow still peaked at about 17 mm per frame on ADS
exit. The reload freed the support hand and kept the trigger
hand planted. The support pose locked at 0.418 seconds after
reload end and stayed within 0.52 mm of the fitted target in the
sampled full-carry window.

[Sprint and ADS comparison at half speed](/home/goose/.cache/tfp-fitted-carry-settled.3mxo0xS9/liberator-carry-handoff-comparison.mp4) ·
[Settled carry measurements](/home/goose/.cache/tfp-fitted-carry-settled.3mxo0xS9/handoff-summary.json) ·
[Earlier capture measurements](/home/goose/.cache/tfp-fitted-carry-rebase.Cgqf79TP/handoff-summary.json)

#### Guide the elbow back to carry with the wrist seated

During the return on a fixed fitted grip, the shoulder and elbow
guide points approach their blended positions in rifle space at up
to 0.39 m/s. The arm solve uses those guides and keeps the wrist on
the fitted target. It keeps the rig's two bone lengths and saves
the drawn pose after the guides and wrist settle.

The first live pass reduced the number of ADS return steps above
10 mm from ten to three standing and eleven to four crouched. The
first step was still 15.93 mm standing and 15.43 mm crouched. That
pass started the guide at the current fitted pose. The final
version starts from the preceding frame's shoulder and elbow when
the wrist is already close to the fitted pose. The regression
fixture moves the shoulder as carry starts and checks the
successive wrist and elbow steps.

Mission 20 replayed the sprint twice, standing and crouched ADS, and
a moving reload with the fitted Liberator at 90° Bodycam and 60 FPS.

| ADS exit | First elbow step, previous → revised | Peak elbow step, previous → revised | Revised time to full carry |
| --- | ---: | ---: | ---: |
| Standing | 16.45 → 5.67 mm | 16.45 → 11.21 mm | 0.703 s |
| Crouched | 16.98 → 6.29 mm | 16.98 → 11.16 mm | 0.702 s |

The modeled wrist gap over each ADS return stayed within 0.70 mm.
The two sprint peaks were 7.87 and 7.67 mm, with full carry back
within 0.67 seconds. The moving reload freed the support hand,
kept the trigger arm planted, and restored full carry within
0.419 seconds of the reload ending.

[Standing and crouched ADS at half speed](/home/goose/.cache/tfp-carry-elbow-origin.M2ROBMz5/liberator-ads-elbow-comparison.mp4) ·
[Carry and wrist measurements](/home/goose/.cache/tfp-carry-elbow-origin.M2ROBMz5/handoff-summary.json) ·
[Elbow measurements](/home/goose/.cache/tfp-carry-elbow-origin.M2ROBMz5/elbow-summary.json) ·
[First guided replay measurements](/home/goose/.cache/tfp-carry-elbow.AtysCpvp/elbow-summary.json)

#### Recheck the moving Punisher grip with guided carry

Mission 65 loaded the SG-8 Punisher through the native loadout screen
and used the regular first-person rig at 120° Stable and 60 FPS. Two
standing cycles and one cycle while strafing were checked in each
Animated Arms mode. In all six cycles the receiver-space grip, fitted
target and drawn wrist crossed 20 mm of rearward travel on the same
frame. With carry planted, the drawn wrist travelled 115.2–117.6 mm.
The trigger wrist and elbow stayed planted through both shell reloads.

The highest drawn wrist-to-model gap was 6.31 mm during the strafing
pass, when the grip node was at its rest position and the solved target
shifted. The drawn wrist itself stayed within 0.10 mm of its planted
position in those 26 stationary-grip frames. While the grip was more than 3.2 mm from rest, the fitted
wrist gap was zero at trace precision in all three planted cycles.
The first aimed transition fired just after leaving ADS. Carry was
already fully back when the pump began moving.

Mission 15 fired while aimed and released ADS at three different
times. The pump started 16 ms after the first ADS exit and 85 and
184 ms before the other two. Across the three passes, the grip moved
while the support arm blended back to carry for 14 frames. The
drawn wrist matched the fitted target to trace precision in all
14 frames and crossed 20 mm of rearward travel on the same frame
as the grip each time. Full carry returned 0.451–0.518 seconds
after ADS exit. Each shell reload released the support hand and
kept the trigger hand planted.

[Standing and strafing comparison](/home/goose/.cache/tfp-punisher-elbow.mVVJH2DD/punisher-pump-guided-carry.mp4) ·
[Punisher carry verification](/home/goose/.cache/tfp-punisher-elbow.mVVJH2DD/carry-verification.json) ·
[Stationary grip measurements](/home/goose/.cache/tfp-punisher-elbow.mVVJH2DD/stationary-wrist.json) ·
[ADS exit and pump at half speed](/home/goose/.cache/tfp-punisher-overlap.UkDo63KI/punisher-ads-pump.mp4) ·
[Three ADS exit measurements](/home/goose/.cache/tfp-punisher-overlap.UkDo63KI/overlap.json)

#### Let the trigger elbow follow a sidearm reload

Mission 428 compared moving reloads on the P-2 Peacemaker and
RS-422 Railgun with planting on and off at 90° Bodycam and 60 FPS.
In camera space, the planted Peacemaker trigger elbow stepped
167.96 mm as the pistol turned, about 0.40 s into the reload. The
wrist was still locked on the receiver. The largest trigger elbow
step with the game animation alone was 72.47 mm. The Railgun's
planted and game-only peaks were 50.25 and 51.11 mm.

For sidearms, the reload flag now hands the trigger shoulder and
forearm back to the native animation over 120 ms. The trigger wrist
keeps its existing hold and release checks. A rigid two-link solve
uses the blended shoulder and elbow to keep the wrist on its
intended pose during the handoff. The fixture checks that the elbow
can follow the reload while the wrist stays fixed and that the
planted pose returns after the reload.

Mission 38 repeated both moving reloads and the game-only controls.

| Weapon | Previous planted trigger-elbow peak | Revised planted peak | Game-only peak in mission 38 |
| --- | ---: | ---: | ---: |
| P-2 Peacemaker | 167.96 mm | 75.39 mm | 76.04 mm |
| RS-422 Railgun | 50.25 mm | 51.03 mm | 49.83 mm |

The Peacemaker trigger wrist stayed fixed relative to the pistol
for 26 reload frames and released at 0.434 s. The pistol's turn
still carried that wrist up to 81.71 mm in camera space in one
frame. Both weapons reached full carry about 0.30 s after reload.
The largest Peacemaker support-elbow step was 319 mm in the
planted pass and 317 mm in the game-only pass. The game had
already taken the support arm back at that point.

[Sidearm elbow comparison at half speed](/home/goose/.cache/tfp-sidearm-elbow.s9uGFksQ/peacemaker-elbow-comparison.mp4) ·
[Paired reload verification](/home/goose/.cache/tfp-sidearm-elbow.s9uGFksQ/sidearm-verification.json) ·
[Baseline camera-space measurements](/home/goose/.cache/tfp-bodycam-reload.qTcXmJ4u/reload-camera-space.json) ·
[Revised camera-space measurements](/home/goose/.cache/tfp-sidearm-elbow.s9uGFksQ/reload-camera-space.json)

#### Locate the Peacemaker support-arm steps in the footage

The largest support-elbow camera-space step at 0.182 s into the
planted reload travelled between points 269 and 141 mm behind the
eye. The largest wrist step at 0.383 s travelled between points
560 and 446 mm behind the eye. Both jumps also occurred behind the
eye in the game-only pass. The synchronized frame sequences show
no support arm entering the picture at those moments. The native
support-arm pose remains in use during that part of the reload.

[Planted frame sequence](/home/goose/.cache/tfp-peacemaker-support.iK07G9AS/peacemaker-moving-planted-witness.jpg) ·
[Game-only frame sequence](/home/goose/.cache/tfp-peacemaker-support.iK07G9AS/peacemaker-moving-native-witness.jpg)

#### Verify the sidearm handoff on the automatic Redeemer

Mission 484 used the native P-19 Redeemer loadout on the regular
first-person rig at 90° Bodycam and about 60 FPS. The four passes
paired standing and strafing automatic bursts and reloads with
Animated Arms on and off.

Both wrists and elbows held their receiver-space positions at
trace precision throughout 37 sampled burst frames in each planted
pass. The receiver itself moved up to 21.28 mm per frame in camera
space while standing and 26.22 mm while strafing. The game-only
passes measured 21.24 and 26.97 mm.

| Reload | Planted trigger-elbow peak in camera space | Game-only peak |
| --- | ---: | ---: |
| Standing | 32.40 mm | 34.99 mm |
| Strafing | 31.65 mm | 34.51 mm |

The trigger wrist stayed fixed relative to the gun for the first
six reload frames in both planted passes. Both arms yielded during
the reload and returned to full carry in 0.301 s. The strafing
passes travelled 1.32 and 1.53 m during the reload itself.

[Standing and strafing bursts and reloads at half speed](/home/goose/.cache/tfp-redeemer-sidearm.7OiP8bBe/redeemer-burst-and-reload.mp4) ·
[Redeemer burst and reload verification](/home/goose/.cache/tfp-redeemer-sidearm.7OiP8bBe/redeemer-verification.json)

#### Recheck fitted carry through rapid stance changes

Mission 39 tested the AR-23 Liberator with the resident 13-node
Vertical Grip on node 8 at 90° Bodycam and about 60 FPS. The
ordinary passes crouched, strafed and panned, went prone, crawled
with pans, and rose. The quick passes entered prone about 418 ms
after crouch and rose about 568 ms later. Both sequences ran with
planting enabled and disabled. An earlier rehearsal completed the
planted pass and stopped when the harness refused an ambiguous
position reset. The paired replay used out-and-back movement.

| Planted sequence | Maximum modeled wrist gap | Largest support-wrist step relative to the rifle |
| --- | ---: | ---: |
| Ordinary | 3.68 mm | 2.09 mm |
| Quick | 3.48 mm | 0.49 mm |

The trigger wrist stayed fixed relative to the rifle at trace
precision in both sequences. Full planting returned within 0.57 s
of each ordinary transition. In the quick sequence the arms were
still settling when the next transition started. The wrist stayed
seated and full planting returned 0.569 s after rising. The
largest camera step for each transition matched the corresponding
planting-off pass within 0.02 mm, and the camera stayed on the
regular first-person rig throughout.

[Paired stance footage](/home/goose/.cache/tfp-liberator-stance-paired.Arb22tww/liberator-stance-comparison.mp4) ·
[Grip, stance and camera measurements](/home/goose/.cache/tfp-liberator-stance-paired.Arb22tww/stance-summary.json)

#### Ease the support elbow out of the old stance after a dive

Mission 23 paired forward and backward dives with planting on and
off, using the fitted Liberator at 90° Bodycam and 60 FPS. Each
dive landed prone, paused for a short pan, and rose. Planted
weight reached zero in both dives. The fitted reach still held the
left wrist on the grip as the rifle moved with the animation.

Rising after the forward dive dropped the old fitted support pose
in one frame. The elbow stepped 10.98 mm relative to the rifle
when both weights fell to zero. The wrist stayed seated.
For a settled support hand on the same fixed attachment, the
previous stance's arm now eases out over 120 ms when the planted
pose is invalidated. The wrist is solved directly to the fitted
target throughout the fade. The new stance learns its pose
normally. The fixture covers a shoulder shift on the first frame
of a stance change and verifies wrist contact, elbow continuity,
and restoration of the game's joint records.

Mission 52 repeated both dives on different ground. The first
elbow step as the old stance released dropped from 10.98 to
0.55 mm after the forward dive and from 1.58 to 0.17 mm after
the backward dive. Peak elbow step in the first 170 ms of rising
was 2.15 mm or less. The modeled wrist gap across landing and
rising was at most 2.91 mm and full carry returned within 0.57 s
of rising in both planted passes. The rapid crouch, prone, and rise
sequence had a 3.74 mm peak modeled gap and returned to full carry
in 0.602 s.

The largest camera step of each dive was also present in the
planting-off pass. At those peaks the camera trace recorded zero
carried correction and the eye matched the requested eye. The
body root moved 100–106 mm per frame at the largest planted
camera steps, which ranged from 116 to 121 mm across both missions.

[Original dive comparison](/home/goose/.cache/tfp-fitted-dive.BkCRRK8Q/liberator-dive-comparison.mp4) ·
[Dive rises before and after at half speed](/home/goose/.cache/tfp-dive-stance-blend.rIXARgGJ/liberator-dive-rise-comparison.mp4) ·
[Before and after measurements](/home/goose/.cache/tfp-dive-stance-blend.rIXARgGJ/dive-verification.json) ·
[Rapid stance replay](/home/goose/.cache/tfp-dive-stance-blend.rIXARgGJ/quick-stance-summary.json)

#### Fitted Liberator across a car vault

City mission 185 paired two crossings of the same wrecked car at
90° Bodycam. The real Vertical Grip remained resident on the
regular first-person rig. The second approach started 0.18 m
from the first approach position and within 0.32° of its heading.
The game asserted the traversal control mask in both passes. The
hold lasted 0.820 s with planting and 0.484 s with planting off.
The body rose 1.25 m and 1.20 m respectively during those holds.

The planted arms reached zero weight 0.134 s after the traversal
began and stayed there through its release. The fitted support
wrist reacquired the grip in 0.250 s with planting and 0.251 s
with planting off. Once seated, the modeled wrist gap stayed
within 1.88 mm in the planted pass. Full carry returned in
0.434 s. The trigger wrist stayed fixed relative to the rifle
through the sampled recovery. The camera stayed in first person
in both passes.

[Vault entry and grip return at half speed](/home/goose/.cache/tfp-fitted-vault.esjlSQOo/liberator-vault-comparison.mp4) ·
[Traversal and recovery measurements](/home/goose/.cache/tfp-fitted-vault.esjlSQOo/vault-summary.json)

#### Fitted carry through a quick grenade throw

Mission 15 paired quick grenade throws with planting enabled and
disabled, using the same AR-23 Liberator with the resident Vertical
Grip at 90° Bodycam. Both throws switched to the head camera and
returned the same rifle to the regular first-person rig before the
input sequence explicitly selected it. The footage shows the grenade
and throwing arm in both passes. Both replays ended with an
out-and-back strafe and pan.

With planting enabled, both arm weights reached zero 0.134 s after
the native stow mask appeared. They stayed at zero during the last
13 sampled stow frames. The fitted support wrist returned within
0.284 s of the rifle returning to the rig, compared with 0.285 s
with planting disabled. Full planting returned in 0.434 s and
stayed at full weight across 114 sampled frames of the ensuing
pan and strafe. After contact, the modeled support-wrist gap stayed within 3.32 mm
in the planted pass. The largest support-elbow step relative to the
rifle after contact was 1.06 mm with planting and 8.08 mm with it
disabled. The trigger wrist stayed fixed relative to the rifle at
trace precision in both. The camera stayed in first person.

[Quick grenade and return to carry](/home/goose/.cache/tfp-fitted-holster.2pT3fKi5/liberator-grenade-comparison.mp4) ·
[Hand and camera measurements](/home/goose/.cache/tfp-fitted-holster.2pT3fKi5/holster-summary.json)

#### Fitted carry through a stim

Mission 37 ran two sprints into a stim with the same AR-23
Liberator and resident Vertical Grip at 90° Bodycam and about
60 FPS. Both stims asserted mask 0x40. The
rifle moved to the body on the next sampled frame. The first-person
view used the head position until the same rifle returned to the
rig 0.94 s after the initial mask. The two sprints ended on
different ground, so the footage compares the action sequence and
return to carry.

Both passes recorded zero missed first-person frames around the
stim. The camera matrix measured maximum step changes of 20.6 mm
with planting and 22.8 mm with it off. The support wrist reseated at
0.267 s in both passes. With planting, the modeled wrist gap
stayed within 4.01 mm after seating and both arms reached full
weight 0.970 s after the rifle returned. Both stayed planted
through the following strafe and pan.

The matrix and soak now require the 0x40 mask in the named stim
phase. Removing the mask lines from either capture makes it an
unplayed action, even though the remaining camera trace passes.

[Stim and return to carry](/home/goose/.cache/tfp-fitted-stim.x3ofCmRI/liberator-stim-comparison.mp4) ·
[Hand and camera measurements](/home/goose/.cache/tfp-fitted-stim.x3ofCmRI/stim-summary.json) · [Matrix verdicts](/home/goose/.cache/tfp-fitted-stim.x3ofCmRI/matrix-stim-verdicts.json)

#### Eruptor bolt cycle and Exploding Crossbow reload

Mission 454 tested the R-36 Eruptor and CB-9 Exploding Crossbow
at 90° Bodycam and 60 FPS. The harness equipped each primary
while the sidearm was drawn. The player then selected the
primary normally and the weapon was confirmed on the regular
first-person rig. With planting on and off, each pass panned
and strafed out and back, fired twice from the hip, and
completed a native reload.

Both hands stayed planted throughout the initial strafe on both
weapons. Wrist movement relative to the receiver was at most
0.10 mm per sampled frame. The Eruptor's right hand left the
grip and worked the bolt. Its largest trigger-wrist step during
each cycle was 71.8 mm in both passes. The Crossbow kept both
hands planted through its shots, with at most 0.10 mm of relative
wrist movement per frame. Its support hand released for the reload,
which is visible in the footage.

| Weapon | Full planting after reload | Planted reload peak left/right wrist step |
| --- | ---: | ---: |
| R-36 Eruptor | 0.300 s | 23.22 / 62.40 mm |
| CB-9 Exploding Crossbow | 0.301 s | 56.32 / 7.56 mm |

The peak reload wrist steps matched the planting-off passes
at trace precision. During recovery, wrist steps stayed within
0.10 mm per sampled frame on both weapons. The camera trace
remained in the regular first-person view for all four passes.
These checks cover hip fire and stationary reloads.

[Eruptor bolt cycle and reload](/home/goose/.cache/tfp-bolt-carry.oumFL7lu/eruptor-comparison.mp4) ·
[Crossbow fire and reload](/home/goose/.cache/tfp-bolt-carry.oumFL7lu/crossbow-comparison.mp4) ·
[Hand measurements](/home/goose/.cache/tfp-bolt-carry.oumFL7lu/bolt-summary.json)

#### Backpack-fed reloads on the Recoilless Rifle and Autocannon

Mission 428 tested the GR-8 Recoilless Rifle and AC-8 Autocannon
with their matching backpacks at 90° Bodycam and about 60 FPS.
The player picked both items up with the game's interact input.
The harness verified the backpack in its slot and the weapon on
the regular first-person rig. Both weapons kept both hands
planted during the pre-fire pan and strafe. Each was fired and
reloaded with planting on and off.

The Recoilless Rifle's single-round reload took 6.00 s. The support
hand reached zero planting weight after 0.134 s. The trigger hand
followed after 0.200 s. The peak wrist steps during the reload
matched the planting-off pass within 0.08 mm. Full carry returned
0.300 s after the action ended.

The Autocannon topped up a half-empty magazine in 1.30 s. The
support hand reached zero planting weight after 0.134 s. The
trigger hand stayed fully planted through the reload, with zero
wrist or elbow movement relative to the receiver at trace precision.
With planting off, the largest trigger-wrist step was 5.91 mm
and the largest trigger-elbow step was 26.86 mm. The support hand
returned to full carry 0.318 s after the reload ended.

All four clips stayed in first person with zero missed camera
frames. The matrix and soak now require the native reload event in
the named rifle and pistol reload phases. Removing the event from
these live captures reports the phase as unplayed.

[Recoilless Rifle reload](/home/goose/.cache/tfp-backpack-reload.rWtDsQPX/recoilless-comparison.mp4) ·
[Autocannon reload](/home/goose/.cache/tfp-backpack-reload.rWtDsQPX/autocannon-comparison.mp4) ·
[Hand and camera measurements](/home/goose/.cache/tfp-backpack-reload.rWtDsQPX/backpack-summary.json) ·
[Matrix verdicts](/home/goose/.cache/tfp-backpack-reload.rWtDsQPX/matrix-backpack.json)

#### Ballistic Shield clips the helmet into the Crossbow view

Mission 23 reproduced the player's helmet and shoulder flashing
across the view during an out-and-back strafe with an Exploding
Crossbow and an SH-20 Ballistic Shield. This appeared with planting
enabled and disabled. The camera stayed on the first-person rig.
The planted hip capture recorded 834 attachment refusals and the
aimed capture recorded 522. Head visibility reported unavailable
throughout both captures.

The shield stayed in the backpack inventory slot. Read-only
observations showed the same shield renderer linked to the body
when stowed and to the first-person rig when held. The armor
visibility pass required the backpack to be attached to the body.
It now gives visibility back to the game when that backpack's
parent is the current first-person rig in the same world. Armor
visibility proceeds independently of those backpack meshes.
The fixture checks an already hidden backpack moving onto the
rig, then returning to the body and being hidden again.

Mission 9 retested the rebuilt DLL at 90° Bodycam. Head visibility
stayed active with zero attachment refusals during both hip passes
and an aimed strafe. The footage shows the shield with the helmet
and shoulder outside the view. The game registered a reload
with planting in both builds. Switching back to the Liberator
returned the same shield renderer to the body and the backpack
visibility mask was applied again.

[Shield strafe comparison](/home/goose/.cache/tfp-shield-verified.ERTbzFdX/shield-strafe-comparison.mp4) ·
[Visibility and attachment evidence](/home/goose/.cache/tfp-shield-verified.ERTbzFdX/shield-verification.json)

#### Directional Shield and Peacemaker

Mission 65 tested the same shield visibility change with the SH-51
Directional Shield and the mission's P-2 Peacemaker. An earlier run
picked up the shield and stopped when HellForge's catalogue refused
the harness's Redeemer package. The replay used the regular mission
sidearm and drew it with the normal input.

The directional shield stayed in the backpack slot. The same
renderer moved from the body to the regular first-person rig on
the Peacemaker draw and returned to the body on the Liberator draw.
With planting on and off, hip strafing, two shots, reload, and aimed
strafing all kept head visibility active. The camera reports recorded
zero missed first-person frames and zero attachment refusals.
The shield's barrier was visible in the aimed footage.

With planting, both hands stayed fixed relative to the sidearm
during the opening strafe. Full carry returned 0.301 s after the
reload. At the largest receiver-relative support-wrist step, both
planting weights were already zero. The wrist moved 286 mm in the
rotating receiver's coordinates and 3.12 mm relative to the eye.
The same frame with planting off measured 3.16 mm relative to the
eye. The hand was behind and about 0.50 m below the camera in both
passes, outside the captured view.

[Directional Shield comparison](/home/goose/.cache/tfp-directional-native-sidearm.JWnOIUGM/directional-shield-comparison.mp4) ·
[Shield visibility and attachment evidence](/home/goose/.cache/tfp-directional-native-sidearm.JWnOIUGM/directional-verification.json) ·
[Reload wrist in eye space](/home/goose/.cache/tfp-directional-native-sidearm.JWnOIUGM/directional-motion-space.json)

#### Stock Liberator turns, strafes and reload at 120°

Mission 110 drew an AR-23 Liberator with its stock fore-end on the regular
first-person rig. The 60 FPS comparison used the same pan, strafe, and
forward/backward inputs in all three passes. Animated Arms was on. The
first pass selected the third-person arm copy with `plant=off`. The
other passes used the default planted hold in Stable and Bodycam.

| Carry pass | Written samples | Largest left/right elbow step relative to the rifle | Largest left/right wrist step relative to the rifle |
| --- | ---: | ---: | ---: |
| Copied, Stable | 462 | 19.46 / 19.64 mm | 5.17 / 0.24 mm |
| Planted, Stable | 452 | 0 / 0 mm | 0 / 0 mm |
| Planted, Bodycam | 457 | 0 / 0 mm | 0 / 0 mm |

Both arms held full planting weight throughout their two movement passes
and were steady at trace precision. The rifle still travelled up to 41 mm
relative to the eye in Stable and 34 mm in Bodycam. The game confirmed a
reload in the Stable action pass. The support arm released for the
magazine change, the trigger wrist stayed on the grip, and both arms
were fully planted again before shoulder aim. The largest support elbow
and wrist steps during reload matched the incoming game pose at trace
precision on the same frames. The camera reported zero missed
first-person frames across the four captures.

[Turn and strafe comparison](/home/goose/.cache/tfp-liberator-plant-current.8g4wyoy3/liberator-carry-comparison.mp4) ·
[Reload and return to carry](/home/goose/.cache/tfp-liberator-plant-current.8g4wyoy3/liberator-planted-reload.mp4) ·
[Receiver-relative measurements](/home/goose/.cache/tfp-liberator-plant-current.8g4wyoy3/verified-carry.json)

The feel build reproduced the tested DLL byte for byte. After 426 Python
tests, all 98 individual shell wrappers and the unique native aggregate
tests passed, the regular rig candidate was fast-forwarded into local
`main`. The installed DLL is the captured build. A fresh HellForge launch
verified its loader checksum and returned to a focused ship on DP-1 with
the original camera configuration. The preceding DLL is in the promotion
directory.

[Build and configuration checksums](/home/goose/.cache/tfp-liberator-plant-current.8g4wyoy3/promotion/promoted.sha256) ·
[Loader receipt](/home/goose/.cache/tfp-liberator-plant-current.8g4wyoy3/promotion/promoted-loader.log)

#### Discarding the EAT-17 and returning to the Liberator

Mission 484 used the installed regular rig at 120° and 60 FPS. In
Bodycam and Stable, the harness picked up a fresh EAT-17 Expendable
Anti-Tank in the support slot and confirmed the receiver was on the
first-person rig. The replay panned and strafed with the launcher,
fired once, then panned and strafed after the Liberator came back.
The game cleared the support slot and drew the same Liberator in
both passes without a manual weapon selection.

The wrists and elbows held their receiver-relative poses at trace
precision across the 146 Bodycam and 147 Stable samples before
firing. The last launcher sample and first Liberator sample were
318 ms apart in both passes. The rifle returned to full planting
551 ms after its first sample in Bodycam and 552 ms in Stable.
Both wrists and elbows remained fixed relative to the Liberator
through all 142 settled samples in each pass.

The traces show about 302 ms on the head camera at the handoff.
The largest eye step in that interval was 32.2 mm in Bodycam
and 29.2 mm in Stable. The largest measured turn per frame during
the handoff was 0.47° and 0.27°, respectively. The footage shows
the launcher discharge and the Liberator settling into view.

[EAT-17 discharge and automatic draw](/home/goose/.cache/tfp-disposable-launcher.__34au2a/eat17-fire-and-draw.mp4) ·
[Inventory, arm and camera measurements](/home/goose/.cache/tfp-disposable-launcher.__34au2a/disposable-summary.json)

#### Sustained support fire and the Laser Cannon reload

The harness picked up the regular FLAM-40 Flamethrower and LAS-98
Laser Cannon in the support slot at 120° and 60 FPS, then turned and
strafed while firing. The flamethrower stayed planted through all
274 firing samples. The Laser Cannon stayed planted through all
490 samples in each camera style. The largest drawn wrist or elbow
step against either receiver was 0.10 mm.

The Laser Cannon's native trigger elbow started moving about 50 ms
into the reload. Its wrist stayed close to the grip while the elbow
moved 285 mm against the receiver. The previous handoff held the
elbow until the wrist crossed its contact limit about 0.72 s into
the animation. The elbow then moved 58.12 mm in one Bodycam frame
and 61.68 mm in one Stable frame. The native elbow moved 0.35 mm in
each of those frames.

The first candidate started a two-handed shoulder and forearm
handoff at 25 mm of elbow departure while the wrist remained on the
grip. The wrist retained its existing release checks.

[Turning and strafing with sustained fire](/home/goose/.cache/tfp-support-streams.aqx57aui/support-stream-turn-and-strafe.mp4) ·
[Original firing and reload measurements](/home/goose/.cache/tfp-support-streams.aqx57aui/support-stream-summary.json) ·
[Original reload peaks by joint](/home/goose/.cache/tfp-support-streams.aqx57aui/support-reload-peaks.json)

Mission 377 replayed the same support inputs with the change. The
Laser Cannon's trigger elbow began to move 82–83 ms after reload began.
The trigger wrist stayed fixed relative to the weapon until its hold
started releasing 718 ms into the reload. Both arms returned to full
carry about 0.30 s after the animation ended.

| LAS-98 reload | Original elbow peak | Revised elbow peak | Incoming animation at the revised peak |
| --- | ---: | ---: | ---: |
| Bodycam | 58.12 mm | 25.71 mm | 25.71 mm |
| Stable | 61.68 mm | 27.68 mm | 15.89 mm |

The Flamethrower and Laser Cannon retained full planting throughout
their firing passes. Both arms continued to follow the Flamethrower's
fuel-canister reload, with the largest joint steps matching the
incoming animation on the same frames. The replay reported zero
first-person misses and zero missing arm writes for both weapons.

[Stable reload comparison at half speed](/home/goose/.cache/tfp-laser-elbow.UkQcx38O/laser-stable-reload-comparison.mp4) ·
[Bodycam reload comparison at half speed](/home/goose/.cache/tfp-laser-elbow.UkQcx38O/laser-bodycam-reload-comparison.mp4) ·
[Stable reload elbow trace](/home/goose/.cache/tfp-laser-elbow.UkQcx38O/laser-stable-elbow-trace.png) ·
[Verified elbow and wrist timing](/home/goose/.cache/tfp-laser-elbow.UkQcx38O/verified-reload-transition.json)

The first Liberator control began beside a fence in the revised build
and on an open road in the previous build. The incoming first-person
elbow step during the burst reached 45.87 mm by the fence and 9.58 mm
on the road. The support arm released during the fence pass. Its
release began before the reload, outside the revised elbow handoff.

[Position and pose in both Liberator captures](/home/goose/.cache/tfp-laser-elbow.UkQcx38O/liberator-poses.jpg) ·
[Initial Liberator control measurements](/home/goose/.cache/tfp-laser-elbow.UkQcx38O/liberator-control-comparison.json)

Mission 11 repeated the Liberator control in two directions near
the landing point. Both arms stayed fully planted throughout all 179
firing samples in each pass. The trigger wrist stayed fixed through
both reloads. The first elbow rule drew 58–60 mm elbow steps in a part
of the reload where the previous build could keep the trigger arm
completely still. The native wrist had already returned to within
about 1 mm of the planted hold while the elbow continued moving.

The two-handed elbow handoff now also requires the incoming wrist
to remain at least 8 mm away from its hold for 80 ms of continuous
samples. It gives the elbow 200 ms to follow while the wrist is
still planted. The fixture checks that an elbow swing with the
wrist seated keeps the entire two-handed hold, then checks that a
sustained wrist offset frees the elbow without loosening the wrist.
The one-handed reload blend keeps its existing timing.

[Liberator open-ground measurements with the first elbow rule](/home/goose/.cache/tfp-liberator-open.4FWTlfpF/support-stream-summary.json)

Mission 3 repeated the Liberator, Flamethrower and Laser Cannon at
120° and about 60 FPS. Both Liberator hands stayed planted through
all 179 firing samples. The trigger wrist and elbow stayed fixed
through the magazine change. Both arms were fully planted again
300 ms after the reload ended.

The Laser Cannon's trigger elbow began moving 183–184 ms into the
reload. The wrist stayed planted until 718–719 ms. The largest
trigger elbow step fell to 25.75 mm in Bodycam and 25.78 mm in Stable.
Both matched the incoming game animation on those frames, after
release. The Flamethrower and Laser Cannon held both arms through
all sustained fire samples. The largest joint step against either
receiver during firing was 0.10 mm. There were no missing arm writes
or missed first-person frames in the four passes.

[Liberator burst and reload](/home/goose/.cache/tfp-trigger-contact.SCF4ffdd/liberator-planted-carry.mp4) ·
[Final Laser Cannon reload comparison at half speed](/home/goose/.cache/tfp-trigger-contact.SCF4ffdd/laser-stable-reload-comparison.mp4) ·
[Verified firing and reload timings](/home/goose/.cache/tfp-trigger-contact.SCF4ffdd/verified-reload-transition.json)

The arm drive and weight suites passed, and a rebuild matched the
captured DLL byte for byte. HellForge loaded that exact DLL with
the normal profile and camera settings, then returned to a focused
ship on DP-1.

[Installed checksums](/home/goose/.cache/tfp-trigger-contact.SCF4ffdd/promotion/promoted.sha256) ·
[Loader receipt](/home/goose/.cache/tfp-trigger-contact.SCF4ffdd/promotion/promoted-loader.log)

#### Liberator support grip near cover

Mission 503 tested the installed regular rig at 120° Bodycam and
60 FPS. The Liberator held both grips in the open through all 178
firing samples. Approaching the fence, strafing with a pan, and
backing away produced three support-arm releases in the walking
pass and one in the firing pass. The trigger arm stayed planted.
The matched walking pass with game arms confirmed that the native
support wrist reaches away at the fence. The largest support-wrist
step with planting was 14.81 mm against the receiver, compared with
7.88 mm with game arms.

A sustained outward reach can now begin the support handoff above
30 mm after at least 32 ms of motion above 0.27 m/s. The existing
larger displacement limits still release a quick reach. When the
reach is over, the game wrist must remain near the held grip and
settled for 160 ms before the carry blend resumes. Explicit reloads
retain their separate handoff and return. The fixture checks the
earlier release, a brief pass back through the grip, and a complete
return after contact settles.

Mission 155 repeated the approach at a rock. Revised planting and
game arms used the same starting coordinates and inputs. The
incoming support-wrist peak was 7.81 mm in both passes. Revised
planting peaked at 12.62 mm, released once, and reached full carry
after retreating. The earlier fence comparison used a different
obstacle. In the revised firing approach, the wrist peaked at
11.99 mm against 8.93 mm from the incoming pose. The trigger wrist
and elbow stayed fixed relative to the receiver in both revised
approaches. The separate reload kept the trigger arm fixed and
returned to full carry. All 179 open-ground firing samples stayed
planted, with zero first-person misses or missing arm draws.

[Fence and rock playback](/home/goose/.cache/tfp-obstacle-candidate.GNoaibkQ/liberator-cover-comparison.mp4) ·
[Installed-build fence measurements](/home/goose/.cache/tfp-obstacle.nFwT1JI3/obstacle-summary.json) ·
[Revised rock measurements](/home/goose/.cache/tfp-obstacle-candidate.GNoaibkQ/obstacle-summary.json) ·
[Verified cover and recovery events](/home/goose/.cache/tfp-obstacle-candidate.GNoaibkQ/verified-cover-grip.json)

The arm drive and weight suites passed. A rebuild reproduced the
tested DLL byte for byte. HellForge loaded that DLL and returned
to a focused ship on DP-1 with the normal profile.

[Installed checksums](/home/goose/.cache/tfp-obstacle-candidate.GNoaibkQ/promotion/promoted.sha256) ·
[Loader receipt](/home/goose/.cache/tfp-obstacle-candidate.GNoaibkQ/promotion/promoted-loader.log)

#### Keep the trigger wrist seated as the elbow follows cover

The mission 155 Liberator trace recorded a native trigger-elbow
departure of about 340 mm against the receiver as the rifle turned
aside at the rock. In frames where the rifle had turned at least
33°, the drawn elbow averaged 310 mm away from the native elbow.
The native elbow sat about 61 mm ahead of the camera on those
frames, and the planted arm carried it about 300 mm forward.
The wrist stayed seated on the trigger. The difference brought
the sleeve further into the first-person view.

During an unsignalled support reach, the trigger elbow can now
follow the native pose when it moves more than 25 mm away from
planted carry. The blend increases with the elbow gap, while the
wrist solve retains the planted trigger position. The existing
reload release still controls wrist contact.

The first implementation reached a mean elbow error of 2.16 mm
with the rifle turned against the container in mission 46. The
trigger wrist held at trace precision. The start of the solve
made a 47.69 mm step on a frame where the incoming elbow moved
about 5 mm. The normal grip solver limits elbow extension to
97 percent of arm length. The cover solve can now preserve
extension already present in the blended pose, up to full
arm length. The bent and nearly extended arm fixtures verify
the cover handoff and the first solved frame.

[Previous and first revised elbow measurements](/home/goose/.cache/tfp-cover-trigger.tKsLK2gk/elbow-summary.json) ·
[Previous rock measurements](/home/goose/.cache/tfp-cover-trigger.tKsLK2gk/previous-elbow-summary.json)

Mission 58 repeated the Liberator approach at a rock. The revised
Bodycam run and the game-arms control started at the same coordinates
and used the same input. Their native support-wrist peaks matched
within 0.1 mm. The revised trigger elbow averaged 2.96 mm from
the incoming elbow while the rifle was turned at least 33°.
Holding the original elbow on the same recorded receiver transforms
would have drawn it about 312 mm from that pose.

The first cover handoff moved the drawn elbow 12.24 mm in one frame.
A later contact still moved it 50.31 mm, compared with 50.64 mm for
the same receiver transforms with the elbow kept planted. The
Stable firing pass averaged 4.68 mm of elbow error during the
strongest turn, with a 33.37 mm peak step. The trigger wrist
stayed fixed against the receiver across both passes, and both
arms replanted after retreating. The open-ground burst kept
both hands planted through all 178 firing samples. The separate
reload kept the trigger wrist and elbow fixed. No arm writes or
first-person frames were missed.

[Cover comparison at half speed](/home/goose/.cache/tfp-cover-extension.E37y5zb6/liberator-trigger-arm-cover.mp4) ·
[Verified elbow and wrist measurements](/home/goose/.cache/tfp-cover-extension.E37y5zb6/verified-cover-trigger.json)

The arm-drive, arm-weight, and grip suites passed. The tested DLL
rebuilt byte for byte. HellForge loaded it under the normal profile
and returned to the ship with focus on DP-1.

[Installed checksums](/home/goose/.cache/tfp-cover-extension.E37y5zb6/promotion/promoted.sha256) ·
[Loader receipt](/home/goose/.cache/tfp-cover-extension.E37y5zb6/promotion/promoted-loader.log)

#### Keep the cover pose when the melee detector sees body motion

On mission 71 the drawn receiver moved 32.78 mm in one cover
recontact frame. The incoming receiver had moved 3.24 mm. On the
previous frame the arm write moved the socket and receiver by
33.15 mm and 9.89° with a fixed camera and rig eye.

Drawing from the already evaluated pose did not prevent the snap.
On mission 100 the camera and rig eye stayed fixed through the
write and the false melee started two frames before the support
hand released. The largest extra shift was 29.33 mm and 7.89°.
Repeating the same inputs against the same container with native
arms produced no movement during the write. Three intentional
strikes in the same mission played with no measurable rotation
of the native socket relative to its rig root at onset. Cover
contact turned the native socket by 0.99° in a single frame as the
body crossed the old melee threshold.

The planted melee overlay now requires the evaluated native
socket to be steady relative to its rig root at onset. Aim and
camera movement are outside that comparison. A fixture applies
the same body swipe with a stationary mount and with a changing
native mount. The first case plays a supported strike and the
second keeps both wrists planted on the native receiver.

[Previous rocky-wall measurements](/home/goose/.cache/tfp-cover-recontact.1Bj8YESp/cover-mount-summary.json) ·
[Matched container comparison](/home/goose/.cache/tfp-rendered-live.5QFNYuyX/obstacle-summary.json) ·
[Mounted receiver measurements](/home/goose/.cache/tfp-rendered-live.5QFNYuyX/cover-mount-summary.json)

Mission 377 replayed the stock Liberator into a solid rock wall
with an equivalent approach, turn and retreat. The game turned
the receiver 50.8° and the false melee stayed off. At support
handoff the largest rendered receiver step was 9.70 mm for a
9.80 mm incoming step. The arm write itself changed the receiver
by at most 0.83 mm in the handoff window, compared with 29.31 mm
in the preceding container run. The native arms control repeated
the rock pass from the same position and heading. The trigger
wrist stayed fixed relative to the receiver and the support hand
replanted at the end.

A separate burst kept both arms planted across 178 firing samples.
The reload freed the support hand and returned it to the rifle
with the trigger wrist fixed. All three deliberate melee strikes
played with both grips held. The arm-drive and arm-weight suites
passed, and the tested DLL rebuilt byte for byte.

A separate movement remains on the turn away from this wall.
At its largest frame, the native rig root rotated 3.62° within
the arm write and the receiver moved with it by 17.90 mm.
The camera, eye and the root's translation stayed fixed.
This is the next pose to isolate.

[Half-speed cover footage](/home/goose/.cache/tfp-cover-melee-gate.X4A8tct4/liberator-cover-comparison.mp4) ·
[Measured gameplay checks](/home/goose/.cache/tfp-cover-melee-gate.X4A8tct4/verified-rendered-socket.json)

HellForge loaded the exact tested build under the normal profile
and returned to the ship with game focus on DP-1. The original
view and placement settings matched their pre-test checksums.

[Installed checksums](/home/goose/.cache/tfp-cover-melee-gate.X4A8tct4/promotion/promoted.sha256) ·
[Loader receipt](/home/goose/.cache/tfp-cover-melee-gate.X4A8tct4/promotion/promoted-loader.log)

#### The regular rig's pending root and cover timing

On mission 50 the stock Liberator replay returned repeatedly to the
same dome and slope. The arm refresh evaluated the pending
placement and root locals. Their product against the previously
evaluated view predicted the written root within the trace's
precision. In Bodycam the largest root refresh rotated it 3.60°
and moved the receiver 9.97 mm during that frame's write.
Stable reproduced the same mechanism at 3.67° and 10.70 mm.
The game-arm controls at the same starting coordinates showed no
within-write changes.

The trial correction expressed the shoulders and weapon socket
against the pending root while preserving their evaluated
position for the current draw. A fixture with 5° staged above the
arms preserved both grips. The live correction also removed the
receiver shift during the largest observed root refreshes.
However, the next incoming poses could jump further. The maximum
visible receiver step was 24.86 mm in the trial, compared with
10.56 mm with game arms and 10.97 mm before correction when
false melee frames are excluded. The trial remains isolated in
commit `a168f0b`.

Each of four planted cover replays also produced a false swing
near the end of the descent after retreating. At onset the camera
had descended by 29–32 mm in one 60 FPS frame and by 36–42 mm in
the preceding frame. The game-arm controls showed the descent
without the extra swing. This is distinct from the pending
root bump during the turn at the cover.

[Matched mount traces](/home/goose/.cache/tfp-keep-cover-root.07VZYVUq/cover-mount-summary.json) ·
[Cover replay at half speed](/home/goose/.cache/tfp-keep-cover-root.07VZYVUq/liberator-cover-timing.mp4)

#### Distinguish a landing from deliberate melee

The landing prototype uses sustained downward movement of the
native body root to identify a fall and its immediate landing.
The fixture injects the same body swing during that interval
and after settling. It suppresses the first swing and plays the
second with the trigger wrist seated. The arm-drive and arm-weight
suites passed. Both motions use the existing first-person rig.

Mission 43 tested the stock Liberator. A matched backward walk
down the same slope reached 3.56 m/s downward with the guard
disabled and 4.17 m/s with it enabled. Both runs had zero melee
frames. Other descent routes with the guard disabled reached
7.57 m/s without reproducing the cover-route false trigger.
With the guard enabled, two standing strikes and one turning
strafe strike played. Each retained both grips. The comparison
establishes that those intentional strikes still play. The
false swing from mission 50 remains the live acceptance case
for the isolated prototype in commit `2027ce2`.

[Matched slope and deliberate melee traces](/home/goose/.cache/tfp-landing-guard.ZIrq2KOE/body-landing-summary.json) ·
[Mission 50 false swings](/home/goose/.cache/tfp-keep-cover-root.07VZYVUq/obstacle-summary.json)

#### Require the game's melee event before animating a planted firearm

The avatar's general action slot stayed at zero during five
visible strikes in mission 39. The ability-start trace on the
next mission recorded the local avatar's native IDs 82 for the
AR-23 Liberator and 81 for the P-2 Peacemaker, in each case before
the overlay began. Burst fire and reload used separate native
abilities. The recorded downhill pass started neither strike ID.

The arm drive now requires a recent strike event from the same
local avatar and world. The existing pose calculation still
determines the motion of an authorized swing. A fixture stages
the same body swipe with and without the event, verifies that
another avatar's event is ignored, and checks that the native
cover motion retains priority. The new fixture fails without
the native gate. The arm-drive and arm-weight suites passed.
The tested build also rebuilt byte for byte.

On mission 150 all nine deliberate strikes played with both
wrists planted. The Liberator in Bodycam began the overlay
16–18 ms after the event, the Peacemaker in Stable in 1 ms,
and the MG-43 Machine Gun in Bodycam in 17 ms. The Liberator
kept both wrists on the rifle through the sustained burst. The
reload freed and replanted the support hand. A separate 0.79 m
descent from the platform kept both hands on the rifle and
produced zero melee events or overlays. The console log also
yielded the seed for the original dome route on mission 50.

[Initial avatar action trace](/home/goose/.cache/tfp-native-melee-signal.7Mz9fhXO/native-actions.json) ·
[Native ability discovery](/home/goose/.cache/tfp-native-ability.mWP9o54m/native-abilities.json) ·
[Candidate checks](/home/goose/.cache/tfp-native-melee-gate.ZPbkWyom/verified-native-melee.json) ·
[Half-speed Liberator and Peacemaker footage](/home/goose/.cache/tfp-native-melee-gate.ZPbkWyom/native-firearm-melee.mp4) ·
[Original landing replay receipt](/home/goose/.cache/tfp-native-melee-gate.ZPbkWyom/original-landing-replay.json)

HellForge loaded the tested build on the normal profile and
installed the named melee listener. The game returned to the
ship with focus on DP-1. The view and placement checksums
matched the pre-test settings.

[Installed checksums](/home/goose/.cache/tfp-native-melee-gate.ZPbkWyom/promotion/promoted.sha256) ·
[Native listener on the normal profile](/home/goose/.cache/tfp-native-melee-gate.ZPbkWyom/promotion/promoted-melee-signal.log)

#### Locate the remaining cover-turn step within the frame

Mission 35 replayed the same walk into cover and strafing turns
with the stock Liberator at 60 FPS in Bodycam. Each run began at
the same position and within half a degree of the baseline
heading. The planted runs retained the trigger grip through the
turns. The support grip released and returned during the game's
cover animation.

The restore probe observed 153 frames of actual arm writes in the
default path. All 153 restored the game joint records without a
second rig evaluation. Forcing that path explicitly gave a peak
camera-relative receiver step of 14.61 mm versus 14.72 mm in the
default run. Forcing a full rig and attachment refresh after the
draw gave 15.15 mm. Neither restore mode moved the sampled rig
root or receiver after the draw.

At 3.26 seconds in the default run, the incoming receiver stepped
2.64 mm from the previous frame. The arm write changed the
receiver by 12.78 mm and rotated the rig root by 2.75 degrees with
the camera stationary. The same turn with Animated Arms off
stepped 13.68 mm on the following frame, and its largest step over
the route was 13.80 mm. That traces most of the motion to a native
rig transition that the arm evaluation can expose a frame early.
A write at primary draw still evaluated the root and measured
15.10 mm at its write point. The existing draw is too late to
reliably show the planted sleeve pose.

The diagnostic fixture verified that both restore modes return
the same native joint locals. The full fixture run passed in both
frame timings. The instrumentation and redundant override remain
on diagnostic commit `0717dcf`. The next carry-path comparison
should hold the game receiver fixed for the draw and check whether
the renderer can take the solved arm pose in that receiver's
frame without re-evaluating the weapon tree. Native cover, reload,
recoil, and melee remain controls for that experiment.

[Matched receiver and restore traces](/home/goose/.cache/tfp-cover-restore.eOgZpGqz/cover-mount-summary.json) ·
[Half-speed restore comparison](/home/goose/.cache/tfp-cover-restore.eOgZpGqz/liberator-cover-restore.mp4) ·
[Half-speed write-point comparison](/home/goose/.cache/tfp-cover-restore.eOgZpGqz/liberator-cover-draw.mp4)

#### Present the planted arms through the regular rig's skin messages

The prototype on `round99-planted-skin` computes the solved arm
bones in the evaluated weapon socket's frame. The existing worker
skin copy places them on the current socket. The receiver, rig
root, eye and their local records remain the game's in this path.
An appearance bone carries the correction from its proven rig
parent. The existing wide-FOV collar adjustment still runs. Frames
that write the weapon IK, perform a melee overlay, or play a reload
or another native action can use the existing arm drive. The fixture
stages a socket local ahead of its evaluated transform and proves
that the trial's skin pose leaves the rig worlds and weapon alone.

Mission 100 on planet 114 replayed the same movement at 60 FPS.
During the cover turn the current arm refresh added as much as
14.14 mm to the receiver in one frame. The prototype measured zero
added movement in all 412 sampled frames. The maximum step between
sampled frames was 18.81 mm with current carry, 15.09 mm in the
prototype, and 15.94 mm with the game's arms. The prototype refilled
489 worker skin messages over the measured interval. The trigger
hand kept its planted pose throughout and the support hand released
twice and re-seated. The open turn and strafe had no changed wrist or
elbow poses at trace precision, so there was no skin refill to do
during that pass.

The stock Liberator fired, reloaded with the support hand released,
and played two deliberate melee strikes. The P-2 Peacemaker in Stable
and the MG-43 Machine Gun in Bodycam each used the new carry path
and played a deliberate melee strike. The arm-drive suite passed on
both the 30- and 120-frame recordings and the skin-message suite
passed. The change stays on opt-in commit `fb076c0`. Fitted grip
hand-off around native IK writes and the wider weapon set still need
live coverage before changing the default.

[Half-speed cover comparison](/home/goose/.cache/tfp-planted-skin.M6zkRvTu/liberator-cover-skin.mp4) ·
[Matched receiver traces](/home/goose/.cache/tfp-planted-skin.M6zkRvTu/cover-mount-summary.json) ·
[Skin and action trace summary](/home/goose/.cache/tfp-planted-skin.M6zkRvTu/skin-cases.json)

#### Keep a fitted grip in the socket's evaluated frame

The fitted carry trial on `round99-planted-skin` permits skin
presentation while the native IK target has settled. Differences
under 0.1 mm and 0.1 degrees in a still-owned IK record keep the
evaluated record. A genuine target change or an incomplete IK
transition still uses the existing update and handoff. The fixture
covers both decisions.

The fitted reach now solves in the same evaluated socket frame as
the arm palette. With a 29 mm pending socket translation, the earlier
prototype's posed wrist missed the solved target by 28.98 mm in the
fixture. Solving and presenting in the same frame keeps the error
below 1 mm without refreshing the rig or rifle. Both arm-drive
recordings and the skin-message fixture passed at `940dfd2`.

The harness equipped a Liberator normally from its holstered slot
after making the actual 13-node Vertical Grip resident. That grip
used node 8. Mission 230 confirmed that the settled-IK prototype ran
through 281 fitted carry frames and used the existing reload path.
Mission 155 replayed the same 60 FPS rock turn with regular carry,
the rig-root fitted solve, and the evaluated-socket solve. The
regular arm refresh added 23.23 mm of receiver motion in one frame.
Both skin variants added zero in their 412 sampled frames. The
socket variant refilled 1,332 worker messages during the interval.
The three runs used the same starting position and headings within
0.11 degrees. The successive native receiver steps still varied
between passes.

The published support wrist's position and rotation relative to the
grip held steady at trace precision in all three passes. The natural
hold solver proposed a different wrist position as its input elbow
moved. It rotates around the handle, so the distance from the planted
wrist to that proposed wrist does not measure separation from the
vertical grip. The socket fit also yielded through aim, reload, and
sprint and returned to carry. The candidate stays opt-in for broader
weapon and attachment coverage.

[Initial fitted carry trace](/home/goose/.cache/tfp-fitted-skin.QtUq3GvH/skin-cases.json) ·
[Three-way cover footage](/home/goose/.cache/tfp-fitted-socket.P5pubvU8/liberator-fitted-socket.mp4) ·
[Receiver traces](/home/goose/.cache/tfp-fitted-socket.P5pubvU8/cover-mount-summary.json) ·
[Grip contact summary](/home/goose/.cache/tfp-fitted-socket.P5pubvU8/fitted-contact-summary.json) ·
[Action handoffs](/home/goose/.cache/tfp-fitted-socket.P5pubvU8/skin-cases.json)

#### Validate planted skin presentation across four weapon families

Mission 20 compared regular carry and the skin prototype with
identical inputs on each weapon at 120 degrees and 60 FPS. The
SG-8 Punisher and LAS-98 Laser Cannon used Bodycam. The LAS-5 Scythe
and GR-8 Recoilless Rifle used Stable. The harness confirmed each
weapon was on the first-person rig and the Recoilless Rifle backpack
was equipped for its reload.

All four prototype runs kept both hands planted through the initial
turn and strafe. The largest receiver-relative wrist or elbow step
during that interval was 0.10 mm at trace precision. The Scythe
kept its hold across 95 firing samples and the Laser Cannon across
490 in the longer firing pass. The shorter Laser Cannon run never
entered the native heat-sink reload, so the longer matched pair
supplies that check.

| Weapon | Native reload | Support and trigger at minimum carry weight | Full carry after reload |
| --- | ---: | --- | ---: |
| SG-8 Punisher | 0.77 s | Support released, trigger stayed seated | 0.366 s |
| LAS-5 Scythe | 3.01 s | Both released | 0.300 s |
| LAS-98 Laser Cannon | 5.01 s | Both released | 0.301 s |
| GR-8 Recoilless Rifle | 6.00 s | Both released | 0.301 s |

The regular first-person camera passed the harness checks throughout
the eight recorded reload passes, with zero misses. After the first
35 ms of each native reload, the prototype supplied no skin carry
frames during the remaining reload interval. Peak joint steps in
the reloads stayed close to the current carry replays. For the
Laser Cannon, the trigger-elbow peak measured 25.88 mm versus
25.78 mm with the regular refresh. The shorter Laser Cannon pair
contains hand traces and footage for the firing control.

The opt-in source has been merged into main. The main rebuild and
the tested DLL differ only in the PE build hash and debugging
metadata. The installed normal build was restored. Automatic
weapon replacement and rapid swaps still need coverage before
changing the default.

[Matched weapon and camera measurements](/home/goose/.cache/tfp-skin-weapon-matrix.Qwr9fLSx/weapon-summary.json) ·
[Half-speed Laser Cannon and Recoilless Rifle comparisons](/home/goose/.cache/tfp-skin-weapon-matrix.Qwr9fLSx/weapon-carry-and-reloads.mp4) ·
[Rebuild comparison](/home/goose/.cache/tfp-skin-weapon-matrix.Qwr9fLSx/runtime-binary-proof.txt)

#### Keep a previous pose off the new weapon during a swap

The early renderer can still be using the previous frame's arm
palette when the same rig starts drawing a different weapon. The
planted palette now includes the rig and weapon unit identities.
At the main scene update, after native animation and before the
worker copies, the game thread supplies the current ready binding.
Workers only reuse the planted palette when the binding and scene
frame agree. A transition without a ready local weapon leaves the
message's native matrices in place.

The first live version compared the scene argument to the entity
table's world and rejected all planted refills. The corrected
version compares the argument to the rig's proven render world.
The fixture separates those worlds and covers a weapon unit
replacement on the same rig, a pending camera request, and a
reload. The arm-drive and skin fixtures passed. The separate
view-only build has existing compile errors in both source trees.
The feel DLL is the one used by the live harness.

Mission 155 replayed the same rapid Liberator and Peacemaker inputs
with the binding check bypassed and enforced. Both passes registered
four weapon changes, retained all 369 verified carry refills, and
passed the camera checks with zero misses. The bypassed pass applied
three refills without a matching ready binding. The enforced pass
skipped three and applied zero unverified refills. The held wrists
had zero receiver-relative step at trace precision.

The EAT-17 was spent and the game automatically drew the fitted
Liberator on both runs. The bypassed run applied five unverified
refills. The guarded replay encountered no rejected refill and
applied zero unverified refills. Both camera traces passed with
zero misses, including the temporary head-based first-person view.
The guard is merged into the opt-in prototype.

[Matched swap and launcher traces](/home/goose/.cache/tfp-skin-scene.Z7Ock4AP/swap-summary.json) ·
[Half-speed swap and launcher comparison](/home/goose/.cache/tfp-skin-scene.Z7Ock4AP/weapon-swap-comparison.mp4) ·
[First live guard trial](/home/goose/.cache/tfp-skin-identity.CHCRkMnv/swap-summary.json)

#### Use guarded planted arms with Animated Arms

The feel build now uses the guarded skin presentation and evaluated
fitted-grip socket by default. The additional scene slot goes in
after the existing preparation and skin hooks. A refusal at the
scene slot leaves those hooks available. The test override
`plant_skin=off` restores the earlier arm rendering for comparisons.

Mission 20 replayed walking into rock cover, simultaneous turn and
strafe, aim, firing, reload and sprint at 120 degrees and 60 FPS.
The stock Liberator ran in Bodycam and Stable. A separate Bodycam
pair used the actual 13-node Vertical Grip. The first Bodycam run
used the saved Animated Arms setting with no override file. The
paired runs started within 2 mm and 1.5 degrees of one another.

Both wrists had zero receiver-relative step at trace precision
between fully planted frames in each replay. The three default
passes used 1,667 skin carry frames and accepted 2,395 verified
worker refills. Six refills lacked a matching ready binding and
were skipped. No unverified refill was applied. The planted path
added no receiver motion on its frames, and handed off during
native reload and sprint. The three default passes passed the
camera checks with zero misses. The earlier Stable rendering had
one 61 mm camera step over the limit. The trajectories diverged
slightly on the rock during the run.

The Vertical Grip support hand still changes pose during the
native cover turn. The planted rendering reduced the support hold
weight during two cover windows. The earlier rendering did so
during one. The trigger hand stayed seated through the turns.
Separate repeated cover passes are needed to compare the support
hand's timing under the same native rifle movement.

The feel build, both arm-drive fixtures, the skin patch suite and
the write-point suite passed. The tested DLL loaded on the normal
profile after a clean restart. The game was focused on DP-1 at the
ship. Both saved settings files matched their pre-test checksums.

[Live measurements](/home/goose/.cache/tfp-skin-default.CfSdMur7/verified-default.json) ·
[Half-speed comparisons](/home/goose/.cache/tfp-skin-default.CfSdMur7/planted-arms-comparison.mp4) ·
[Loader receipt](/home/goose/.cache/tfp-skin-default.CfSdMur7/promotion/promoted-loader.log) ·
[Installed checksums](/home/goose/.cache/tfp-skin-default.CfSdMur7/promotion/promoted.sha256)

#### Hold fixed fitted grips through cover turns

The fitted grip's natural hold can rotate around a fixed handle as
the native elbow moves. Its proposed wrist can then cross the
departure threshold while the same fitted grip is still held. The
plant now keeps the learned support wrist when the reach is settled
on the same fitting and the attachment is still fixed relative to
the socket. The existing reach and timing rules still represent an
actual release or a moving grip. The near-cover cue can still
articulate the trigger-side elbow with the wrist seated.

Mission 13 replayed three passes per rule using the same fitted
Liberator at 60 FPS in Bodycam. The old rule was selected with
`fitted_release=legacy`. Both rules used the guarded skin copy.
The rifle turned approximately 47 degrees against a rock in both
sets. The grip node held steady at trace precision. The prior
rule let the drawn support wrist travel 63.87 to 65.71 mm in the
receiver frame. The new rule measured zero movement at trace
precision across 1,189 samples. The trigger wrist also stayed
seated. The fitted arm subsequently released during reload and
sprint, returned to carry, and passed the camera check.

Both rules still show an abrupt step in the trigger-side elbow
during cover. The camera-relative elbow step was 103 to 113 mm
across the six replays, with native entry steps of 19 to 26 mm.
In one new-rule pass the native elbow stayed at exactly the same
receiver-relative coordinates for five consecutive frames while
the drawn elbow shifted 278 mm. The change came during the
trigger-arm cover blend.

The arm-drive fixtures passed with the same fixed node, a moving
wrist proposal, a genuine departure and a reload. The skin patch
suite and feel build passed. The tested DLL loaded on the normal
profile after a clean restart. Both saved settings files matched
their pre-test checksums. The game was focused on DP-1 at the ship.

[Matched grip, camera and elbow measurements](/home/goose/.cache/tfp-fitted-contact.h85B4tGF/verified-contact.json) ·
[Fitted Liberator at half speed](/home/goose/.cache/tfp-fitted-contact.h85B4tGF/vertical-grip-cover.mp4) ·
[Loader receipt](/home/goose/.cache/tfp-fitted-contact.h85B4tGF/promotion/promoted-loader.log)

#### Ease the trigger elbow as the rifle turns into cover

The former cover blend started after the support reach moved far
enough to signal a release. The native rifle could already be
turned 47 degrees before the trigger elbow started catching up.
The draw now starts the bend as the native mount turns away from
its learned pose, while the trigger wrist remains seated. The
cover blend weight takes at least 240 ms to traverse its full
range at normal frame intervals. The arm solve follows a continuous
bend around the shoulder-to-wrist line in the receiver frame.
This handles the case where the blended elbow guide crosses that
line and would otherwise jump to the other side.

The timing-only build ran an open-terrain control. The first
fixture showed a 396 mm elbow jump when the held and native arm
planes were opposite. The guided bend passed the regression with
16 and 33 ms frame intervals. Both arm-drive recordings and the
skin patch suite passed.

The Liberator with Vertical Grip replayed a wall approach,
simultaneous turn and strafe, and a retreat on mission 79 at
120-degree field of view and 60 FPS. The previous blend had a
camera-relative trigger-elbow step of 103–108 mm in Bodycam and
98 mm in Stable. The guided blend measured 32–34 mm in Bodycam
and 32 mm in Stable. Native entry peaks were 26–28 mm over the
same passes. The trigger wrist had zero step at trace precision.
The support wrist's largest step was 0.1 mm in either mode.
An additional pass registered native aim, reload and sprint and
returned to the planted hold. Its camera check passed with zero
misses. The tested DLL loaded on the normal profile. The user
settings matched their pre-test checksums and the game was
focused on DP-1 at the ship.

[Open-terrain control](/home/goose/.cache/tfp-cover-elbow.q613jkxZ/trigger-elbow-summary.json) ·
[Matched cover measurements](/home/goose/.cache/tfp-cover-arc.6ri1ThWS/verified-elbow.json) ·
[Half-speed wall comparison](/home/goose/.cache/tfp-cover-arc.6ri1ThWS/trigger-elbow-cover.mp4) ·
[Loader receipt](/home/goose/.cache/tfp-cover-arc.6ri1ThWS/promotion/promoted-loader.log)

#### Recheck weapon movement and handoffs on the installed build

Mission 150 ran six captures on the regular first-person rig at
120 degrees and 60 FPS. Each used the build containing the guided
trigger elbow. The route repeated turns and strafes on open
terrain, with the actual rifle, shotgun, sidearm and support
weapon drawn in turn.

| Weapon and style | Observed hand behavior |
| --- | --- |
| Stock AR-23 Liberator, Bodycam | Both wrists stayed fixed in receiver space through the strafe and all 133 firing frames. The support hand released to reload and full carry returned in 301 ms. |
| SG-8 Punisher, Stable and Bodycam | All four pump strokes crossed 20 mm on the same frame for the wrist and grip. The wrist was within 0.1 mm of the solved target through 64 moving grip frames. Two strokes overlapped the exit from ADS. The trigger hand stayed planted during all three shell reloads. |
| P-2 Peacemaker, Stable | Aim and reload were observed with one-handed pistols enabled. The hands released for reload and returned to full carry in 301 ms. The sprint input did not register a separate sprint animation. |
| LAS-98 Laser Cannon, Bodycam | Both hands remained planted through 284 sustained firing frames, including the turns and strafes. The reload input did not start a native reload in this pass. |

The five action captures passed the camera check. The sustained
Laser Cannon pass stayed on camera kind 6. It produced no
transition trace for that camera check. Planted skin writes added
zero receiver motion at trace precision in all six captures.
The normal profile loaded the same DLL after the tests and
returned to the ship with focus on DP-1.

[Weapon and animation measurements](/home/goose/.cache/tfp-cover-weapon-matrix.lz1VOqVM/verified-weapon-matrix.json) ·
[Half-speed replay](/home/goose/.cache/tfp-cover-weapon-matrix.lz1VOqVM/weapon-handoff-replays.mp4) ·
[Normal profile loader receipt](/home/goose/.cache/tfp-cover-weapon-matrix.lz1VOqVM/normal-loader-hash.log)

#### Verify the hot Laser Cannon reload

On mission 15 the guided-elbow build held both hands planted for
all 524 firing samples, including the turns and strafes. The
longer burst produced a native reload. The animation took
5.015 seconds and freed both hands. The planted hold returned
301 ms after the reload. The reload camera check measured a
9 mm peak step, zero slide along the view, and zero misses.

[Reload and hand measurements](/home/goose/.cache/tfp-sprint-hot-reload.UE1xF51M/weapon-handoffs.json) ·
[Reload camera check](/home/goose/.cache/tfp-sprint-hot-reload.UE1xF51M/laser-reload-camera.json) ·
[Half-speed hot reload](/home/goose/.cache/tfp-sprint-hot-reload.UE1xF51M/laser-hot-reload.mp4)

#### Use the on-foot sprint gait for the sidearm handoff

The earlier build picked up the stock Liberator's sprint but
kept the Peacemaker planted. On the same mission 15 runway and
inputs, the three runs reached 5.47–5.48 m/s. The two sidearm
runs, in Stable and Bodycam, never left full carry. Movement
speed exposed the missed action independently of the mod label.

Mission 13 sampled the native gait while the player moved.
Both weapons had byte 9 equal to `0x84` at sprint speed,
`0x88` during ordinary walking, and `0x00` when stopped.
Backward movement with Shift also reached `0x84` and the
recorded pace increased from 2.59 m/s to 5.04 m/s. Crouch-walking
used `0xA8`.

The sprint detector now accepts the exact mission gait in
the verified on-foot graph. The earlier animation-layer route
still handles the native sprint carry state. The candidate
registered sprint for the Liberator and for the Peacemaker in
Stable, Bodycam, and the backward run. Both arms yielded and
regained full carry in 300–301 ms. The crouch-walk stayed in
its own action. All five motion captures passed the camera
checks with zero misses. The locomotion, motion runtime and
action-placement suites passed.

The first restoration launch exited when the focus check timed
out. The harness finalized the stopped session with zero restore
problems. A fresh launch with a bounded focus retry loaded the
verified DLL on the normal profile and returned to the ship with
focus on DP-1. The saved settings matched their pre-test checksums.

[Previous runway measurements](/home/goose/.cache/tfp-sprint-hot-reload.UE1xF51M/sprint-paces.json) ·
[Live native gait and handoff measurements](/home/goose/.cache/tfp-native-sprint.d1LP3lLU/verified-native-sprint.json) ·
[Peacemaker sprint on the two builds](/home/goose/.cache/tfp-native-sprint.d1LP3lLU/peacemaker-sprint.mp4) ·
[Normal profile loader receipt](/home/goose/.cache/tfp-native-sprint.d1LP3lLU/promotion/promoted-loader.log)

#### Check sprint into a dive and return to carry

Mission 79 ran at 90 degrees and 60 FPS. The stock Liberator in
Stable and the Liberator with a Vertical Grip in Bodycam each
registered a sprint, dive, prone movement, rise and a second sprint.
The stock rifle dived backward and the fitted rifle dived forward.
Both arms yielded during each dive. After rising, both regained full
carry in 568 ms on the stock rifle and 569 ms on the fitted rifle.

After the final sprint the stock rifle regained full carry in 300 ms.
On the fitted rifle the trigger hand took 301 ms and the support hand
took 769 ms. During that fitted sprint exit, the support wrist's peak
receiver-relative step was 1.42 mm. It stayed within 0.98 mm of the
solved grip target on frames with a target. Once both hands were fully
planted, the largest wrist step was 0.1 mm.

The two lower-ground passes stayed on the native first-person camera
and passed the camera checks with zero misses. During their largest
world-space dive steps, the traced eye matched the native target and
had zero carried correction or veil. The initial stock Bodycam
attempt crossed steep terrain and registered no dive. The same
insertion point produced a dive with planted carry in Stable and with
Animated Arms off in Bodycam. The split-screen replay uses those two
camera styles. Both had brief gaps in written hand samples after the
dive when the player fell down the slope.

The first harness attempt stopped at the focus check before any
traversal input. The retry omitted the separate Spectacle stills and
checked the game's focus again before each capture. All five videos
recorded with zero failed input events. The normal profile returned
to the ship on DP-1 with the same DLL and matching saved settings
checksums.

[Traversal measurements](/home/goose/.cache/tfp-sprint-dive-retry.zctHRI5H/traversal-summary.json) ·
[Stock Liberator backward dive](/home/goose/.cache/tfp-sprint-dive-retry.zctHRI5H/liberator-backward-dive.mp4) ·
[Fitted Liberator forward dive](/home/goose/.cache/tfp-sprint-dive-retry.zctHRI5H/liberator-vertical-grip-dive.mp4) ·
[Split-screen sprint and dive](/home/goose/.cache/tfp-sprint-dive-retry.zctHRI5H/liberator-dive-compare.mp4) ·
[Normal profile loader receipt](/home/goose/.cache/tfp-sprint-dive-retry.zctHRI5H/normal-loader-hash.log)

#### Measure fitted grip settle after sprint into a strafe

Mission 39 used Bodycam at 90 degrees and 60 FPS. Six passes started
within 15 mm and two degrees of the same pose. The stock and fitted
Liberators each ran a sprint to a stop and a sprint into opposing
turns and strafes. The fitted rifle also did steady turns and strafes
and repeated the sprint and strafe with Animated Arms off.

| Liberator | After stopping | After turning and strafing |
| --- | ---: | ---: |
| Stock, full carry | 302 ms | 301 ms |
| Vertical Grip, trigger hand | 301 ms | 301 ms |
| Vertical Grip, support hand | 686 ms | 636 ms |

After the first 300 ms, the fitted support wrist advanced at most
1.51 mm and 1.24 degrees per recorded frame relative to the rifle.
Both wrists and elbows remained at the same receiver-relative pose
at trace precision after full carry returned in all five planted
passes. The camera stayed native and passed the camera checks during
all sprint passes. The steady fitted pass recorded 298 planted
draws without a camera transition.

[Matched sprint and strafe footage](/home/goose/.cache/tfp-sprint-exit-trace.SpjdGsbl/liberator-sprint-strafe.mp4) ·
[Measurements](/home/goose/.cache/tfp-sprint-exit-trace.SpjdGsbl/sprint-exit-summary.json)

#### Exclude skin carry from post-entry rig measurements

Skin carry presents the solved hand through the render palette while
the rig and glove retain their native transforms. The older grip
probe called the native position off the grip even on frames with
verified palette writes. It now keeps the entry measurement and
counts the skin frames it skips at the written and drawn points.
The log reader reports the skipped frames and only counts seconds
with a drawn grip measurement when one was available.

Mission 454 loaded the diagnostic build and used a real Vertical
Grip on the Liberator. Four complete report intervals during planted
carry skipped 241 frames. The skin receipts for the same intervals
reported zero rejected or unchecked writes. The native reload kept
skeletal samples in the intervals that also contained skin frames.
With Animated Arms off all sampled intervals kept their written and
drawn measurements. The arm drive, skin patch and log reader tests
passed.

[In-game diagnostic measurements](/home/goose/.cache/tfp-skin-grip-diagnostics.VUfvUAhp/verified-diagnostics.json) ·
[Diagnostic build loader receipt](/home/goose/.cache/tfp-skin-grip-diagnostics.VUfvUAhp/candidate-loader-hash.log)

#### Carry through charged and spooled weapon fire

Mission 484 used 90-degree Bodycam at 60 FPS and the diagnostic
build. The regular rig replayed turns and strafes on the stock
Liberator, Purifier, Sickle, Arc Thrower and Quasar Cannon. All five
passes started at the same coordinates. The primary headings were
within half a degree. The support pickups ended 9 and 15 degrees
left of the control heading, respectively.

The footage showed two Purifier shots, Sickle fire after spool-up,
two Arc Thrower discharges, and a Quasar shot followed by its
cooldown indicator. Both arms stayed planted throughout trigger
hold and the first 250 ms after release in all five recordings.
The largest step of either planted wrist or elbow relative to the
receiver was 0.1 mm at trace precision. Native camera kind 6 was
observed on each weapon.

| Weapon | Fully planted frames in the trigger and release windows | Return to full carry after a native reload |
| --- | ---: | ---: |
| AR-23 Liberator | 195 | 301 ms |
| PLAS-101 Purifier | 328 | 300 ms |
| LAS-16 Sickle | 419 | 351 ms |
| ARC-3 Arc Thrower | 329 | — |
| LAS-99 Quasar Cannon | 356 | — |

Both hands yielded during the Purifier and Sickle reloads. The
Liberator released its support hand and kept the trigger hand
planted. The three reload recordings passed the camera checks with
zero misses. The two support recordings had no transition trace.

[Half-speed charge and spool replay](/home/goose/.cache/tfp-charge-handling.ydt6IiVw/charge-handling-replay.mp4) ·
[Hand and reload measurements](/home/goose/.cache/tfp-charge-handling.ydt6IiVw/charge-summary.json) ·
[Diagnostic build loader receipt](/home/goose/.cache/tfp-charge-handling.ydt6IiVw/candidate-loader-hash.log)

#### Replay planted carry and animation handoffs at 120 FPS

Mission 43 ran at 90 degrees in Bodycam. The five passes started
at the same coordinates with headings within one degree. The hand
trace measured 119.1–119.3 draws per second and recorded video
measured 120 FPS.

The stock Liberator's steady turns and strafes kept both arms planted
for 928 samples. The fitted rifle regained full carry 687 ms after
sprint, 704 ms after ADS, and 419 ms after reload. Its trigger hand
stayed planted through reload. The fitted sprint and its Animated
Arms off control had zero camera misses and measured a 3 mm peak
camera step in the traced transition.

The stock sprint pass had one camera miss while strafing, 2.28
seconds after sprint ended. The pose lease reported an ownership
mismatch and re-entered nine milliseconds later. Across the gap
the rifle moved 352.45 mm relative to the camera. Both sampled
wrists stayed fixed relative to the rifle. The on-screen dip is
visible in the replay. The original log gives the same weapon
reference on both sides and does not name the changed context
field.

A diagnostic build reports the first changed pose context field.
It kept the guarded ownership decisions and passed the backend
replays. A replay compiled with the diagnostic enabled reported
the viewmodel or weapon object in the corresponding fixture.
Mission 52 repeated the stock inputs five times at 120 FPS.
Each pass had zero misses and the reset did not recur on that
route. The original mismatch is still open.

[Fitted sprint comparison](/home/goose/.cache/tfp-120fps.M5WeAkeZ/liberator-120fps-handoff.mp4) ·
[Stock rifle pose reset](/home/goose/.cache/tfp-120fps.M5WeAkeZ/stock-liberator-pose-reset.mp4) ·
[Pose reset measurements](/home/goose/.cache/tfp-120fps.M5WeAkeZ/pose-drop.json) ·
[Frame timing and action measurements](/home/goose/.cache/tfp-120fps.M5WeAkeZ/120fps-summary.json) ·
[Diagnostic repeat measurements](/home/goose/.cache/tfp-pose-retire.JXcUnvHv/120fps-summary.json)

#### Keep the live pose when its registry tables move

The backend fixture relocates the registry's unit and generation
storage while retaining the same objects, handles, and weapon
descriptor. The previous live status rejected the changed table
address with the same ownership error reported in mission 43.
The native pose helper already resolves handles through the
current registry on each use.

The live backend now confirms the new storage with a second lookup
before accepting it. Status, placement and motion continue for
the same proven rig and weapon. The fixture also replaces the
weapon object under the same handle. That replacement refuses a
motion update and disarms the old pose. Prepared entry still
requires the exact storage used to prepare the token.

The regression failed on the previous backend and passed in all
four backend test modes on the candidate. The native pose suite
passed 9,678 checks. The diagnostic mission saw the registry
count grow while both sampled table addresses stayed stable.
It did not establish the field behind the original mission 43
reset.

Mission 155 replayed the candidate at 120 FPS on DP-1. All six
captures had zero camera misses. Four live draws alternated the
stock Liberator and Peacemaker, and both arms rejoined the carry
pose after each draw. The fitted rifle also completed sprint, full
ADS, and a native reload. The live candidate capture contained no
registry relocation event.

The verified DLL loaded on the normal profile at the ship on DP-1.
Both saved settings files matched their pre-test copies, and the
previous DLL was retained for rollback.

[Previous backend regression](/home/goose/.cache/tfp-pose-registry-stress.9kaduKi8/baseline-registry-test.log) ·
[Passing backend checks](/home/goose/.cache/tfp-pose-registry-stress.9kaduKi8/fixed-registry-test.log) ·
[Native pose checks](/home/goose/.cache/tfp-pose-registry-stress.9kaduKi8/wire-pose-tests.log) ·
[Live candidate checks](/home/goose/.cache/tfp-pose-registry-fixed.f34Bb6Wn/verified-registry-live.json) ·
[120 FPS handoff footage](/home/goose/.cache/tfp-pose-registry-fixed.f34Bb6Wn/liberator-120fps-handoff.mp4) ·
[Normal profile loader receipt](/home/goose/.cache/tfp-pose-registry-fixed.f34Bb6Wn/promotion/promoted-loader.log)

#### Check every written draw during settled carry

`tools/harness/carry_check.py` verifies consecutive written draws,
both plant shares, both wrists and elbows against the receiver, and
the receiver against the camera. It rejects the archived mission 43
reset. That window had one missed draw in the hand trace, 36 samples
before both hands were planted again, and a 352.45 mm rifle step.
The wrists and elbows held their positions relative to the rifle at
the trace's precision. A clean control window passes.

Mission 39 ran at 120 FPS with 90-degree Bodycam. Six recordings
covered the full input interval. The stock and Vertical Grip
Liberators repeated opposing turns and strafes from the same point.
The fitted pass also swept through 60.84 degrees of pitch. The
eight settled windows included three returns from sprint. Across
13,267 consecutive written draws within those windows, both arms
stayed planted and the recorded poses held their positions and
rotations relative to the rifle at trace precision. There were zero
missed camera frames in the six runs. Another 88-second stock pass
had 10,536 consecutive planted draws, documented by trace for the
full interval and by video for the opening 23 seconds.

The third sprint crossed a rock ledge. The native traversal hold
ended at 11:37:17.665, briefly returning the action to idle before
sprint resumed eight milliseconds later. The rifle stepped 73.18 mm
and rotated 15.44 degrees in camera space on the next draw. The
camera moved 3.10 mm and the four sampled arm joints held their
poses relative to the rifle. The receiver step was already present
on entry to the arm hook. In world space the rig root rotated
15.44 degrees while the rig eye turned 0.01 degrees. The same pose
lease remained armed.
The three settled sprint-return windows begin 400 ms after their
final idle event, after this traversal handoff. The obstacle pop
remains open, independently of the earlier missing-draw reset.

The matching start for this replay was approximately
`(0.959, 3.825, 24.542)` at 90 degrees in mission 39 on planet 114.
The obstacle transition was around `(16.383, 3.360, 25.483)` at the
player root. Repeat the ledge approach with and without planted
carry and compare the native receiver mount against the presented
eye across the hold exit.

The normal profile returned to the ship on DP-1. Both saved
settings matched their pre-test hashes and the loader confirmed the
same DLL.

[Settled carry results](/home/goose/.cache/tfp-carry-endurance.mVEgmcjb/endurance.json) ·
[Stock and fitted turns at half speed](/home/goose/.cache/tfp-carry-endurance.mVEgmcjb/liberator-carry-reversals.mp4) ·
[Obstacle transition trace](/home/goose/.cache/tfp-carry-endurance.mVEgmcjb/sprint-traversal-kick.json) ·
[Obstacle transition at one-eighth speed](/home/goose/.cache/tfp-carry-endurance.mVEgmcjb/sprint-traversal-kick.mp4) ·
[Long stock trace results](/home/goose/.cache/tfp-carry-endurance.8OOhswvq/entire-first-pass.json) ·
[Archived reset check](/home/goose/.cache/tfp-carry-endurance.6EfAq6w4/original-dip-check.json) ·
[Restored build receipt](/home/goose/.cache/tfp-carry-endurance.mVEgmcjb/verified-normal-loader-hash.log)

#### Separate the camera catch from the vault exit rifle drop

On 120 FPS city mission 185, the stock Liberator repeated the
same low obstacle in Bodycam and Stable at 90 degrees. Every
case started at approximately `(-3.84, -9.60, 0.10)`, facing
`184°`. The walk trials held forward for 0.59 s before the first
of two climb presses. The sprint trials held forward for 0.30 s
before sprinting. All six cases showed a native traversal and
release while the same rifle stayed active. The hand trace shows the
camera-relative receiver step at entry to the arm hook in all six
cases, and the footage shows the rifle drop with either arms setting.

The camera trace and the arm hook can see different stages in a
draw. At the matched steps the helper's presented eye stayed near
its previous position while the rig, socket, and weapon followed
the game's downward reset. Pairing the receiver with the helper's
presented eye puts the drop about 24–25 ms after hold release.
The renderer's sampled camera unit catches up on the next draw in
the Bodycam walk pair. Joining the records uses their timestamps
within 2.1 ms and requires the recorded raw eye and the helper's
target to agree within 10 mm.

The following is an offline translation replay. It applies the
difference between the presented eye and native target to the
first-person mount when that difference jumps after a low vault
and the native receiver stays close to its position relative to
the native eye. The replay gate looks for a correction change of
at least 60 mm within 70 ms of release, with at most 35 mm of
receiver movement relative to the native eye. The values are the largest translation of the
receiver relative to the presented eye from 20 ms before release
to 180 ms after release, in millimetres.

| Input and camera | Animated Arms | Recorded | Replay |
| --- | --- | ---: | ---: |
| Walk, Bodycam | On | 128.75 | 1.29 |
| Walk, Bodycam | Off | 134.68 | 1.19 |
| Sprint, Bodycam | On | 119.07 | 4.95 |
| Sprint, Bodycam | Off | 122.46 | 5.20 |
| Walk, Stable | On | 135.40 | 1.70 |
| Walk, Stable | Off | 134.49 | 1.46 |

All six offsets were zero by 645–646 ms. The earlier rock-ledge
rotation does not qualify for this translation. Its measured
73.02 mm step is unchanged in the same replay. A runtime candidate
needs the camera and mount from the same draw, one correction for
the entire visible weapon and arms, and a handoff that preserves
weapon changes, aim and movement transitions. This replay establishes
the translation on the sampled exits. Runtime draw order, cleanup,
fitted weapons, and nearby actions remain to be verified.

The harness returned to the ship on DP-1 with the same loaded DLL
and matching saved settings.

[Matched on/off footage](/home/goose/.cache/tfp-vault-mount-ab.pbk07vwO/liberator-vault-arms-ab.mp4) ·
[Live mount readings](/home/goose/.cache/tfp-vault-mount-ab.pbk07vwO/current.json) ·
[Offline presentation replay](/home/goose/.cache/tfp-vault-mount-ab.pbk07vwO/paired-new-vaults.json) ·
[Rock-ledge control](/home/goose/.cache/tfp-vault-mount-ab.pbk07vwO/paired-original-vault.json) ·
[Restored build receipt](/home/goose/.cache/tfp-vault-mount-ab.pbk07vwO/verified-normal-loader.log)

#### Match the arm draw to the forwarded camera

With `hand_trace.txt` enabled, `MountView` records the last
accepted native camera setter that completed on the arm draw's
thread. The sample contains the setter sequence, age, traversal
mask, target eye and forwarded eye. The probe checks the current
camera unit and lease generation. It discards the sample at a
non-native setter, after lease loss, or when the sample is over
50 ms old. The camera math and arm writes have no new behavior.

In 120 FPS mission 185, all 147 arm draws in the five recorded
vault-exit windows paired with distinct setter samples. The
newest sample was available within 3.44 ms of the setter in each
draw. The old city route missed its ledge on this instance. The
rubble and sloped-wall routes supplied the vaults. The rubble
starts settled at different heights across the arms settings.
Their step sizes do not isolate the effect of Animated Arms.

The second rubble exit with Animated Arms off showed a 101.94 mm
rifle step at release plus 25 ms. The forwarded eye still agreed
with the camera target, which was 95.90 mm from the rig eye.
The next draw, at plus 34 ms, was the first to report a 102.80 mm
camera correction. Applying only that correction would miss the
first draw of the visible drop.

An offline replay triggers on the change between the forwarded
eye and the current rig eye while the receiver remains stable
relative to the rig eye. It briefly carries the target-to-rig
difference, blends that difference to zero over 90 ms, and lets the
existing camera correction run its course. The peak step on the
new input falls from 101.94 to 1.68 mm. The revised replay keeps
the earlier six results at 5.20 mm or less, and leaves the
73.02 mm rotational control and four smaller new exits unchanged.
No translation was applied in the running game.

The recorded rig hierarchy places the weapon socket and both
arms below presentation root 7. Camera eye 50 is on a separate
branch. A draw-time translation at 7 can move the visible pieces
together if the renderer accepts the weapon and skin transforms in
the same draw. A trial still needs that proof and must restore the
local pose as soon as the draw returns.

The camera suite passed 733 checks, including the sample's
identity, expiry and invalidation. Both arm-drive fixture sets
passed. The harness verified the diagnostic DLL at load and
restored the normal DLL and settings. The normal profile reached
the ship with focus on DP-1.

[Paired setter and render samples](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/verified-render-order.json) ·
[New offline result](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/replay-earlier-signal.json) ·
[Prior cases replayed on the revised model](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/earlier-signal-archived.json) ·
[Recorded first-person rig branches](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/rig-branches.json) ·
[Rubble vault at one-eighth speed](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/one-draw-vault-delay.mp4) ·
[Diagnostic load receipt](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/verified-diagnostic-loader.log) ·
[Normal load receipt](/home/goose/.cache/tfp-vault-presentation-order.uxQt1oP5/verified-normal-loader.log)

#### Move the visible rig with the camera during vault recovery

The opt-in trial writes the translation at presentation root 7
after the normal arm pose. It refreshes the sleeves, gloves,
weapon, and verified attachments before render preparation.
The existing arm draw transaction restores the original local
record and evaluates the model again after the draw. The fixture
covers both Animated Arms settings and confirms that the camera
eye stays on its own branch.

The first version activated on the forwarded camera sample.
On the north-return route at 120 FPS, the recorded camera unit
still agreed with the native rig eye on the first corrected draw.
Its position disagreed with the forwarded position by 121 mm.
The trial lifted the rifle 120 mm while the camera was still at
the lower position. That lift was visible in the capture.
Measuring the scene against the forwarded position had hidden it.
The direct camera-unit measurement gives a 128.61 mm step for
that trial, compared with a 124.63 mm step in its native inputs.
The disabled-control video was obscured by a blast. The Animated
Arms on attempt was interrupted by a ragdoll before it supplied
a comparable exit.

The revised gate samples the world camera transform read at render
preparation. On a replay of the first trial, that rule waits for
the next draw, when the camera separates from the rig. It predicts
0.44 mm movement on the frame that previously lifted the rifle and
0.57 mm on the following frame. A 40.48 mm native shift of the
receiver relative to the rig is a separate input and stays present.

At 120 FPS in the second mission instance, the stock Liberator
with Animated Arms off triggered the revised gate on two runs.
The normal-pitch crossing reduced the largest receiver step
relative to the camera unit from 139.11 mm to 7.15 mm. On the
trigger draw itself the step was 1.73 mm. The run at about
13 degrees of pitch reduced the largest step from 59.06 mm
to 20.28 mm. The camera and rig eye held their measured
positions through the write on both runs. The four arm joints
retained their rifle-relative positions on both trigger draws.
The correction-off control measured a 92.33 mm step on another
crossing at the same start. Obstacles hid the rifle during the
first qualifying capture. The higher-pitch footage shows the
rifle through the transition.

The open-cover Animated Arms on run reached a native vault with
a 2.93 mm step, below the activation threshold. A live qualifying
Animated Arms on run and fitted-weapon coverage are still needed.
Both 30- and 120-frame arm fixtures passed with the revised rule,
including the case where the camera follows the raw rig on one
draw before its correction shows up in the scene.

The regular DLL and saved settings were restored and verified at
the ship with focus on DP-1. The correction remains an opt-in trial.

[First trial's upward flick](/home/goose/.cache/tfp-vault-mount-trial.0dgZuZcc/first-trial-visible-flick.mp4) ·
[Measurements relative to the camera unit](/home/goose/.cache/tfp-vault-mount-trial.0dgZuZcc/initial-actual-camera.json) ·
[Replay using the camera unit](/home/goose/.cache/tfp-vault-render-camera.rsAJqdrK/replay-actual-camera.json) ·
[Revised live draw measurements](/home/goose/.cache/tfp-vault-render-camera.rsAJqdrK/verified-active.json) ·
[Revised vault footage at one-eighth speed](/home/goose/.cache/tfp-vault-render-camera.rsAJqdrK/liberator-vault-revised.mp4) ·
[Trial load receipt](/home/goose/.cache/tfp-vault-render-camera.rsAJqdrK/verified-trial-loader.log) ·
[Restored build receipt](/home/goose/.cache/tfp-vault-render-camera.rsAJqdrK/verified-normal-loader.log)

#### Animated Arms on with the Liberator Vertical Grip

The 120 FPS run verified the Vertical Grip attachment on the
equipped AR-23 and kept focus through the recorded look, left
strafe, right strafe, shot, and reload. Both wrists and elbows
held the same rifle-relative poses to trace precision for all
346 consecutive frames before the shot. The left arm began to
yield for the reload while the right arm stayed planted. Both
arms returned to full carry after the reload.

A walking vault over the wreck rose about 0.53 m. With the
correction enabled, disabled, and enabled at a higher pitch,
the largest drawn rifle steps were 7.9 mm, 5.2 mm, and 9.6 mm.
All three crossings recorded zero correction writes and resumed
full carry 419 to 428 ms after the vault flag cleared.

A sprint vault over the same wreck rose 0.85 m and produced
an 87.9 mm drawn rifle step 7 ms after the vault flag cleared.
On that draw the presentation root and weapon socket rotated
24.7 degrees. The camera moved 3.9 mm and rotated 0.03 degrees,
and the camera and rig eye occupied the same position. The
translation gate recorded zero writes. The larger step belongs
to the rig and socket handoff, with a different source from
the camera translation seen in the earlier trials. The
correction-off sprint crossed without a matching vault flag,
and the final repeat lost focus before it supplied a sample.

Earlier attempts stopped during deployment or input setup.
The input driver now retries after retaking
focus if Wine refuses the entire sequence at the foreground
check. All 414 harness tests passed. The desktop window was
placed on DP-1 at launch with its normal idle behavior.

[Look, strafe, and reload capture](/home/goose/.cache/tfp-vault-animated-fitted.BlULNrlA/liberator-vertical-grip-strafe-reload.mp4) ·
[Planted hand measurements](/home/goose/.cache/tfp-vault-animated-fitted.BlULNrlA/fitted-strafe-carry.json) ·
[Sprint vault at one-eighth speed](/home/goose/.cache/tfp-vault-animated-fitted.BlULNrlA/liberator-sprint-vault.mp4) ·
[Vault camera and rifle measurements](/home/goose/.cache/tfp-vault-animated-fitted.BlULNrlA/measured-progress.json) ·
[Fitted hand recovery](/home/goose/.cache/tfp-vault-animated-fitted.BlULNrlA/fitted-vault-summary.json) ·
[Trial load receipt](/home/goose/.cache/tfp-vault-animated-fitted.BlULNrlA/verified-trial-loader.log)

#### Reproduce the sprint vault in Developer Section

Developer Section 0.3.0 builds the range in the ship scene.
With the shipped configuration, TFPV waits at its normal
on-foot check. The room reports avatar flag bit 2 set in its
combat area. A temporary copy with the room's documented
`ship_turn = 25` option cleared that bit and TFPV entered the
native first-person request. Cycling secondary and primary,
followed by aiming once, left the rifle attached to the
first-person rig. The trace identified the equipped weapon as
the BR-14 Adjudicator.

Gun Range Lane 1 has a fixed vault at its shooting bench.
From the room spawn, face north and sprint toward the range
gate, then pass the return pad on the right. The forward
crossing started near camera position (2.57, 79.62, 521.80),
facing north. The return crossed the same bench southbound.
The vault flag held for 469 and 534 ms, respectively, and each
crossing raised the player root about one metre.

At 30 FPS, the sprint crossing raised the root one metre and
reproduced a 24.16-degree step at the presentation root and
rifle socket. The camera turned 0.11 degrees on that draw.
The rifle moved 30.06 mm relative to the camera. This supplies
a fixed crossing for testing the mount handoff across weapons
and frame rates. The installed room archive and mod settings
were restored and their original checksums verified.

[Native entry and weapon attachment](/home/goose/.cache/tfp-dev-room.oO7Tf8Hl/room-trial-rig.log) ·
[Room flag readback](/home/goose/.cache/tfp-dev-room.oO7Tf8Hl/room-trial-zone.log) ·
[Walking and sprint-vault measurements](/home/goose/.cache/tfp-dev-room.oO7Tf8Hl/verified-mounts.json) ·
[Gun Range Lane 1 sprint vault](/home/goose/.cache/tfp-dev-room.oO7Tf8Hl/developer-section-sprint-vault.mp4)

#### Ease the sprint-vault rotation around the presentation root

The older camera sample still reported a vault on the draw
where the fitted Liberator's presentation root turned
24.7 degrees. The current controller had already cleared
its vault flag. The rotational trial samples the current
controller at render preparation and checks the evaluated
presentation root relative to the rig eye. A jump between
12 and 45 degrees in the first 70 ms after a vault starts a
120 ms release of the local rotation correction.

The correction rotates around the native presentation pivot
and uses the existing draw transaction for the two arms,
rifle, and attachments. The synthetic fixtures exercise
30 and 120 FPS and both Animated Arms settings. They check
the camera and rig eye, both wrists, the weapon, glove,
optic, and restoration of the original poses after the draw.
They also cover an ordinary turn, a shared camera turn at
vault exit, a weapon swap, and a gap between draws.

In Developer Section at 120 FPS, the rack supplied the stock
AR-23 Liberator. Animated Arms was on for the matched sprint
vaults. With the rotation and translation trial disabled,
the largest receiver step relative to the camera was
24.10 degrees and 88.04 mm. The two enabled runs peaked
at 1.65 and 1.58 degrees, and 21.07 and 20.20 mm. Each
used 14 rotation writes. The walking vault under the same
trial settings peaked at 0.65 degrees and 3.30 mm with
zero rotation writes. The correction remains an opt-in trial.

The follow-up used the same build, lane, stock Liberator and
120 FPS capture with Animated Arms off. The control peaked
at 23.79 degrees and 77.58 mm relative to the camera. The
two enabled runs peaked at 1.66 and 1.60 degrees, and 18.77
and 20.75 mm. They used 14 and 15 rotation writes, all with
zero translation offsets. On the first corrected draw, the
camera, rig eye and presentation pivot held their positions.
Both wrists and elbows held their rifle-relative positions
within 0.10 mm and their prior orientation to trace precision.

The P-2 Peacemaker sprint vault used Animated Arms on and the
same correction settings. The mount correction recorded zero
writes on the pistol's 1.67-degree exit. The transition
stayed in the native first-person request.

The MG-43 Machine Gun also crossed the same barrier with
Animated Arms on. The rotation correction recorded a peak
offset of 23.94 degrees over 14 draws, with zero translation
offsets. The largest drawn step relative to the camera was
1.67 degrees and 21.05 mm. Video timestamps and the native
draw trace bound this capture. The trial timer stopped the
session before the end-of-run position query completed.

Earlier movement toward the support rack exposed a separate
failure. The pose backend reported moved registry tables
with the same rig and weapon, then the FOV helper reported
owner mismatch (code 7) and ended first person on that tick.
A toggle re-entered the native view and the rifle attached
again. The FOV, camera and blur checks currently require
the original registry backing-table pointers. The spatial
transition and accepted identities are recorded for a
registry-migration regression test.

[MG-43 sprint vault](/home/goose/.cache/tfp-dev-room-native-arms.XDV3oDWp/mg43-sprint-vault.mp4) ·
[Registry change and FOV exit](/home/goose/.cache/tfp-dev-room-native-arms.XDV3oDWp/support-fov-exit.log) ·
[Recovery readback](/home/goose/.cache/tfp-dev-room-native-arms.XDV3oDWp/support-fov-reentry.log) ·
[Animated Arms off comparison](/home/goose/.cache/tfp-dev-room-native-arms.XDV3oDWp/liberator-native-arms-vault-comparison.mp4) ·
[Animated Arms off and sidearm measurements](/home/goose/.cache/tfp-dev-room-native-arms.XDV3oDWp/room-turn-measurements.json)

#### Keep first person active when the registry tables move

The camera, FOV and blur helpers now accept a backing-table move inside
the same registry after confirming the original body reference and
object, descriptor and controller. The camera helper also resolves the
original camera-unit reference and object. Each helper closes the table
header and checks the registry address before retaining the lease.
Fixtures cover a stable relocation, a camera or body identity change,
a changed generation and a table move during validation.

In Developer Section at 120 FPS, the registry moved as the stock
AR-23 Liberator approached the return vault. The camera stayed in
the native view through the event, the same rifle stayed attached,
and the next 120-frame sample reported zero frame gaps and zero FOV
jump. The Liberator remained attached through the return vault,
the support rack and the trip back to the range. The run reached
the point where the earlier build exited with FOV code 7.

The captured northbound sprint vault used Animated Arms and the opt-in
rotation correction. The player root rose 1.052 m. Across 26 paired
draws near release, the largest step of the corrected receiver
relative to the camera was 1.70 degrees and 20.36 mm.

[Live registry move](/home/goose/.cache/tfp-registry-presentation.2IIgjisq/registry-move-live.log) ·
[Return route](/home/goose/.cache/tfp-registry-presentation.2IIgjisq/registry-resumed.log) ·
[Liberator vault footage](/home/goose/.cache/tfp-registry-presentation.2IIgjisq/registry-resumed-vault.mp4) ·
[Vault measurements](/home/goose/.cache/tfp-registry-presentation.2IIgjisq/registry-vault-measurements.json)

#### Default vault rotation

The rotation correction runs during the native vault and its release
window. The drawn-camera translation correction remains behind
`vault_mount_on.txt`. The default path skips matrix sampling during
ordinary carry and uses the existing game pose through the vault.
Both corrections can be suppressed for a comparison with
`vault_mount=off` in `shake_try.txt`.

The draw transaction now refreshes and restores parts whose external
matrices come from the rifle even when another rig branch owns them.
The fixture models a fitted grip parented to the rig and mounted on
the rifle's matrices. It verifies the grip's position through the
corrected draw and exact restoration afterwards at 30 and 120 FPS
with both Animated Arms settings.

Two live stock Liberator sprint vaults at 120 FPS used the default
rotation policy. The earlier control measured a peak receiver step
of 24.10 degrees and 88.04 mm relative to the camera. The two default
runs measured 1.64 and 1.71 degrees, and 20.94 and 20.20 mm. A
walking vault measured 0.65 degrees and recorded zero correction
writes. The P-2 Peacemaker measured 1.00 degree on the same sprint
route with zero correction writes. The MG-43 sprint crossing
measured 1.89 degrees and 21.80 mm over a release with 15 rotation
writes and zero translation writes. Every valid recording kept the
game focused through the input sequence. The loadout harness requires
a mission to equip the Hyena's grip.

[Liberator comparison at quarter speed](/home/goose/.cache/tfp-vault-default.YXsKBaYx/liberator-default-vault-comparison.mp4) ·
[Default vault measurements](/home/goose/.cache/tfp-vault-default.YXsKBaYx/default-vault-measurements.json)

#### Fitted Hyena mission check

The installed default-rotation build ran a solo difficulty-one mission
at 120 FPS. The harness verified the owned R-4 Hyena in the primary slot
with a resident standard Vertical Grip, 13 nodes and grip node 8.
During the look, strafe and step sequence, all 824 written frames kept
both wrists and elbows fixed relative to the receiver to trace precision.
The largest receiver step relative to the camera was 2.00 mm.

The support hand started releasing on the next sampled frame after
the reload began. Both hands replanted 2.03 s after reload began, and
the view stayed native throughout. The car vault raised the player
root 0.693 m. Across the release, the largest receiver step at entry
was 24.79 degrees and 63.62 mm. The written step peaked at 2.26 degrees
and 20.58 mm over the same draw interval. The correction ran for
14 draws. The mount probe reported zero attachment gap at its
0.1 mm reporting resolution in the second containing the release.

The Hyena switched to the P-2 and back, then entered and released
full aim. On the first swap, the update sample recorded a 148 mm
camera cut. The forwarded camera held position on the first draw
of the handoff and stepped at most 15.2 mm in the next 300 ms.
A match against static background patches in the 640-pixel-wide
capture found a maximum median shift of 2.5 pixels near that edge.
Use the camera passed to the draw and the captured motion to
qualify that transition.

[Hyena mission footage](/home/goose/.cache/tfp-hyena-mission.kfX6m2XG/hyena-mission-review.mp4) ·
[Equipped grip and package](/home/goose/.cache/tfp-hyena-mission.kfX6m2XG/hyena-loadout.json) ·
[Carry measurements](/home/goose/.cache/tfp-hyena-mission.kfX6m2XG/hyena-carry-summary.json) ·
[Reload measurements](/home/goose/.cache/tfp-hyena-mission.kfX6m2XG/hyena-reload-summary.json) ·
[Vault measurements](/home/goose/.cache/tfp-hyena-mission.kfX6m2XG/hyena-vault-measurements.json) ·
[Swap handoff measurements](/home/goose/.cache/tfp-hyena-mission.kfX6m2XG/hyena-swap-summary.json)

#### Sample the eye at primary draw

With hand tracing enabled, the probe reads the matched local camera
passed to the primary world renderer. It records the evaluated eye
and lens after preparation, with a draw sequence and the camera
helper's clock. The harness measures consecutive samples and uses
them to judge stationary swaps. An update sample can occur before
the camera has reached its draw position.

The 120 FPS fitted Hyena swap replay provided 638 primary-draw
samples with zero gaps. After each re-entry, the camera drew the
raw rig eye for one frame and moved back to the corrected eye on
the next draw. The first corrected kind-6 setter ran 5.1 ms after
the P-2's raw draw and 5.6 ms after the Hyena's. The return steps
were 132 mm and 206 mm respectively. On the Hyena's entry, the
setter trace reported an 11.3 mm step and the update summary
reported a 9 mm cut. The draw sequence isolates the frame missed
by both. The update had already reported a running kind-6 lease
on both entries while the camera was still detached from the rig.
The next handoff correction needs to cover the draw where the
camera attaches to the rig, before the first corrected setter.

The full aim replay recorded 607 draws with zero gaps. The
largest lens step was 2.23 degrees on entry and 4.59 degrees on
release. The game-update lens samples reported larger changes
over the same interval.

[Primary-draw measurements](/home/goose/.cache/tfp-primary-draw.olHog22p/primary-draw-measurements.json) ·
[Raw draw and corrected setter timing](/home/goose/.cache/tfp-primary-draw.olHog22p/raw-eye-handoff.log)

#### Carry the eye across the rig attachment

`draw_entry_on.txt` enables a trial in the Feel build. The primary draw
uses the last corrected head eye, translated with the body root, when the
local camera has attached to the rig and its evaluated eye still matches
the raw rig eye. The helper checks the on-foot state, the camera request,
the rig link, the draw's world and camera, and the age of the last setter.
It writes only the world translation for that draw. On return it restores
the original translation if the camera still holds the trial's value.
The setter then continues the regular handoff.

In the fitted Hyena ↔ Peacemaker replay the largest re-entry step was
20.4 mm, with a largest change in step of 8.0 mm. Before the trial those
were 206.0 and 404.5 mm. With the stock Liberator ↔ Peacemaker they were
11.0 and 3.0 mm. All six accepted trial writes in the mission were
restored. These are camera samples at the primary draw. The X11 capture
could not attach during this run. The Hyena aim check reached shoulder
aim. Full-scope behavior still needs a replay.

The outgoing swap still jumped by up to 187 mm in a draw. Its first
head-camera setter ran 1.8 ms before that draw. The next replay reconciled
196 draws with the latest head setter using the common clock. The largest
difference was 184 mm from `eye_world` alone and 0.014 mm after adding the
logged `veil` offset. The draw received the result after helmet clearance.
An additional render-write trial made zero outgoing writes and was removed.
The rig-entry trial remains opt-in.

The same replay confirmed the Hyena's 45° full scope and its return to
90° hip FOV across 511 consecutive draw samples. Its largest eye step
was 6.6 mm and its largest change of lens was 4.36° on release.

[Hyena and Liberator draw measurements](/home/goose/.cache/tfp-camera-entry.8ks2kv1w/entry-and-exit-measurements.json) ·
[Fitted Hyena swap trace](/home/goose/.cache/tfp-camera-entry.8ks2kv1w/hyena-swap-trace.log) ·
[Stock Liberator swap trace](/home/goose/.cache/tfp-camera-entry.8ks2kv1w/liberator-swap-trace.log) ·
[Clearance reconciliation](/home/goose/.cache/tfp-camera-exit.p601xyc5/head-setter-reconciliation.json) ·
[Full-scope replay](/home/goose/.cache/tfp-camera-exit.p601xyc5/hyena-ads.json)

#### Start clearing the head during the holster

The next solo mission combined `draw_entry_on.txt` with the existing
`swap_clear_lead_on.txt` and `swap_clear_project_on.txt` trials. At 120 FPS
in Bodycam, both stationary swap pairs passed the camera matrix with no
missed lock frames and no draw gaps.

| Weapon pair | Largest outgoing eye step | Largest re-entry eye step |
| --- | ---: | ---: |
| Fitted Hyena ↔ Peacemaker | 15.1 mm | 9.8 mm |
| Stock Liberator ↔ Peacemaker | 15.0 mm | 18.0 mm |

The earlier run with only the rig-entry trial had outgoing steps up to
187 mm for the Hyena pair and 171 mm for the Liberator pair. The combined
trial also reached the Hyena's 45° scope and returned to 90° hip FOV on
517 draw samples. The worst eye step in that scope replay was 1.8 mm.
The stock Liberator's separate strafe and look replay kept both wrists
planted through 842 written frames at trace precision. A second swap
pair with strafing and mouse turns had a largest draw step of 10.6 mm
and a largest change in step of 6.6 mm over 670 draws with no gaps.
Both weapon selections and both rig-entry restores were verified.
The window recorder could not attach. The switches remain opt-in.

[Combined trial measurements](/home/goose/.cache/tfp-draw-clearance.gu3r1830/draw-handoff-measurements.json) ·
[Stationary camera verdicts](/home/goose/.cache/tfp-draw-clearance.gu3r1830/swap-verdicts.json) ·
[Liberator carry verdict](/home/goose/.cache/tfp-draw-clearance.gu3r1830/liberator-strafe-verdict.json)

#### Crouched and prone swap coverage

Body and head height verified both postures on open ground at 120 FPS.
The crouched Hyena and Peacemaker passed with a largest eye step of
22.0 mm. Prone re-entry stayed within 14.7 mm for the same weapons.
One prone exit reached 64.7 mm because of helmet clearance, so earlier
movement during the holster remains a test option.

When the MG-43 attached while prone, its first draw showed the raw rig
eye 484 mm away from the previous eye. The next setter supplied the
corrected position 5.6 ms after that draw. The original entry trial
allowed up to 320 mm. The entry check now uses the same distance limit
as the continuity filter in that setter. The camera, rig link, body
and age checks still apply. The fixture covers a larger attachment
offset and refuses a displacement above the filter's limit.

[Verified stance replays](/home/goose/.cache/tfp-swap-stance.cffeutb4/stance-swap-results.json) ·
[Prone MG-43 draw samples](/home/goose/.cache/tfp-swap-stance.cffeutb4/liberator-mg43-prone-trace.log)

#### Rig-entry continuity in the normal Feel build

Rig-entry continuity is now enabled by default. `draw_entry_off.txt`
allows a baseline replay. While the last corrected camera is native,
the primary draw skips the policy lock and camera reads.

The default candidate ran with no gameplay trial files. Both Hyena
re-entries peaked below 10 mm and both Liberator re-entries below
15 mm. In the prone Liberator and MG-43 replay, the first MG-43 draw
carried the previous eye through a 445 mm raw rig offset. The draw
moved less than 1 mm from its predecessor. Its largest subsequent
re-entry step was 17.6 mm, and the return to the Liberator stayed
within 10.7 mm. Both writes were restored. The outgoing support swap
still reached 382 mm with the holster-approach experiment off.

The candidate reached the Hyena's 45° scope and returned to 90° hip
FOV in 522 draws. A separate swap started in the full scope at 45°,
selected the Peacemaker with aim held, then drew the Hyena after
release. Its first head-camera draw moved 111 mm at scope exit.
The window recorder was unavailable. The Feel build, camera,
continuity, write-point, guarded-write and Python tests passed.

[Default rifle replays](/home/goose/.cache/tfp-entry-default.78k50zxo/draw-handoff-measurements.json) ·
[Default prone support replay](/home/goose/.cache/tfp-entry-default.78k50zxo/default-support-verdict.json) ·
[Full-scope swap](/home/goose/.cache/tfp-entry-default.78k50zxo/default-aimed-swap-verdict.json)

#### Prone holster and re-entry while aim is held

The installed rig-entry build ran at 120 FPS in Bodycam with the
holster approach and projected clearance enabled. The prone Liberator
and MG-43 both attached, and the largest camera step across the whole
swap pair was 28.7 mm over 591 draws with zero gaps. The earlier run
with the approach off reached 382 mm. The starting terrain pose
differed, so this is a second live replay of the same action.

With the re-hide test active, render preparation re-hid all 29 local
armor meshes that reappeared at the Hyena's full-scope exit. The draw
verified all 30 watched meshes hidden. The camera still advanced
81 mm on that exit to clear the body. Later in the same take, the
Peacemaker attached with aim held. The actual eye went to the rig's
raw eye for one frame and came back 93 mm at the next draw. The head
setter before attachment was still out of full aim. The incoming
setter already applied its aim-entry continuity correction.

[Prone holster trial](/home/goose/.cache/tfp-weapon-exits.75djpqic/default-support-verdict.json) ·
[Full-scope aim and armor trace](/home/goose/.cache/tfp-weapon-exits.75djpqic/default-aimed-swap-trace.log)

The next Feel build enabled the holster approach and projected clearance
by default. It also applies the existing aim-entry rule to the rig's
first draw when the previous head-camera sample was hip. The
`swap_clear_off.txt` flag restores the previous holster path for comparison.

The default prone Liberator and MG-43 replay peaked at 31.2 mm per draw
and 32.1 mm in change of step, with zero gaps. With aim held through the
Hyena-to-Peacemaker swap, the sidearm attachment peaked at 7.8 mm and
the draw restored the corrected eye. The scope exit from 45° to 90°
still stepped 81.9 mm. The window recorder could not attach, so these
measurements come from the renderer trace. HellForge loaded the tested
DLL on a normal launch and returned to the ship with matching settings
and locked-view checksums.

[Default prone support replay](/home/goose/.cache/tfp-holster-default.k2w6hpi8/default-support-verdict.json) ·
[Default held-aim replay](/home/goose/.cache/tfp-holster-default.k2w6hpi8/holster-aimed-verdict.json) ·
[Installed build receipt](/home/goose/.cache/tfp-holster-default.k2w6hpi8/promoted-loader.log)

#### Hold the smaller first-draw shifts

The first rig-attached draw now carries the previous eye when the
evaluated rig camera is at least 20 mm away. The world, rig parent,
body position, and existing maximum-distance checks still govern
the hold. The regular-build candidate passed 757 camera checks and
ran in a solo mission with only diagnostic tracing staged.

At the 120 FPS cap, the first-draw corrections caught one 21.4 mm
separation on the Laser Cannon and two separations of 26.3 and
28.7 mm on the Peacemaker. The rendered steps on those draws were
0.7–1.1 mm. All three temporary writes restored. Between both weapons
and the Liberator, the largest step around attachment was 11.6 mm
over the eight hip transitions. Standing strafe and turn takes
covered 732–735 consecutive planted samples on each weapon. The
largest wrist or elbow drift relative to the receiver was 0.1 mm.

The fitted Hyena switched to the Peacemaker with aim held and
returned from 45° scope to 90° hip FOV. The draw 9 ms after the
scope released still stepped 118 mm while the head camera held
the view. The first-draw change applies when the incoming rig
attaches. A normal launch loaded the qualified DLL and reached
the ship. The original DLL is saved with its own digest.

[Gameplay qualification](/home/goose/.cache/tfp-qualify-first-draw.DlRQfZje/qualification.json) ·
[Standing strafe footage](/home/goose/.cache/tfp-qualify-first-draw.DlRQfZje/standing-strafe-and-turns.mp4) ·
[Scope exit trace](/home/goose/.cache/tfp-qualify-first-draw.DlRQfZje/default-aimed-swap-trace.log) ·
[Regular build load receipt](/home/goose/.cache/tfp-qualify-first-draw.DlRQfZje/normal-loader.log) ·
[Installed file digests](/home/goose/.cache/tfp-qualify-first-draw.DlRQfZje/promoted.sha256) ·
[Original DLL digest](/home/goose/.cache/tfp-qualify-first-draw.DlRQfZje/rollback.sha256)

#### Ease the camera out of a scope during a held-aim swap

When a weapon swap leaves full aim, the head camera normally
advances at once to clear the helmet and torso. The draw correction
eases that advance over 100 ms when the local armor can be re-hidden
during render preparation and the draw verifies the same body,
world and hidden camera passes. Incomplete armor coverage continues
through the ordinary clearance path. The render setup can install the
preparation hook for the camera independently of Animated Arms.
Preparation is added after the required render hooks are in place.

| Captured held-aim swap at 120 FPS | Original step | Corrected step | Watched meshes visible on first draw |
| --- | ---: | ---: | ---: |
| Bodycam, B-01 Tactical, 90° hip FOV | 134.6 mm | 26.4 mm | 29 of 30 → 0 of 30 |
| Stable, B-01 Tactical, 90° hip FOV | 164.1 mm | 25.5 mm | 29 of 30 → 0 of 30 |
| Bodycam, SR-18 Roadblock, 120° hip FOV | 156.8 mm | 26.5 mm | 34 of 34 → 0 of 34 |
| Bodycam, Animated Arms off, 90° hip FOV | 120.6 mm | 29.7 mm | 29 of 30 → 0 of 30 |

These takes use the same fitted Hyena and start in the 45° scope.
Every temporary camera write in the corrected takes restored.
The original takes produced no corrective writes. Roadblock was
replaced by the original B-01 kit before the session ended and
the saved account files matched.

The same DLL ran in a fresh session with the armor probe absent.
Using the normal settings with no override file, the scope-exit
step was 26.9 mm. With the correction disabled, it was 133.8 mm.
The equivalent Animated Arms off pair went from 160.2 to 25.0 mm.
All of these captures returned to the same weapon and hip FOV.
The qualified DLL loaded on the regular profile and reached the ship.
The previous DLL is saved separately with its original digest.

[Bodycam comparison at quarter speed](/home/goose/.cache/tfp-scope-default-test.SGv6iZpI/bodycam90-scope-comparison.mp4) ·
[Roadblock comparison at quarter speed](/home/goose/.cache/tfp-scope-default-test.SGv6iZpI/roadblock120-scope-comparison.mp4) ·
[Draw and armor measurements](/home/goose/.cache/tfp-scope-default-test.SGv6iZpI/watched-summary.json) ·
[Normal render setup results](/home/goose/.cache/tfp-scope-normal-path.tdSddzxy/normal-path-summary.json) ·
[Regular build load receipt](/home/goose/.cache/tfp-scope-normal-path.tdSddzxy/normal-loader.log) ·
[Installed file digests](/home/goose/.cache/tfp-scope-normal-path.tdSddzxy/promoted.sha256) ·
[Previous DLL digest](/home/goose/.cache/tfp-scope-normal-path.tdSddzxy/rollback.sha256)

[Stock Liberator comparison at quarter speed](/home/goose/.cache/tfp-dev-room-vault-turn.JVzKU7Mt/liberator-vault-turn-comparison.mp4) ·
[Per-draw movement from the live captures](/home/goose/.cache/tfp-dev-room-vault-turn.JVzKU7Mt/room-turn-measurements.json) ·
[Equipped weapon identity](/home/goose/.cache/tfp-dev-room-vault-turn.JVzKU7Mt/room-liberator.json) ·
[Candidate load receipt](/home/goose/.cache/tfp-dev-room-vault-turn.JVzKU7Mt/room-trial-loader.log)

#### Clean-install smoke test for the regular release candidate

Build `769d8f1` from a clean source export. The local ZIP contained the
regular DLL, manifest, and bundled settings, with the installed HellForge
companion mods available. The harness extracted the ZIP, started with an
empty TFP settings directory, and verified the loaded DLL digest against
the ZIP. A separate run captured default carry without diagnostics. The
measured run used the same package with the startup hand trace enabled.

At 60 FPS, the fitted AR-23 Liberator kept both grips for all 352 measured
default carry frames. The eye traveled 2.77 m and turned 9.02°. Wrist
positions stayed within 0.15 mm of their starting points relative to the
receiver. The explicit Animated Arms on repeat matched that result. With
Animated Arms off, the game provided the arm movement and the support
wrist traveled 6.01 mm relative to the receiver. Both settings kept the
native first-person view during the carry replay.

The tactical reload returned both hands to full grip before the follow-up
shot. The support wrist was within 0.10 mm of its starting grip at the
first follow-up input. A held-aim swap out of the 45° scope returned to
80° hip FOV and back to the same rifle. The manual view toggle stopped
and re-entered first person. The session quit cleanly and restored the
installed mod files and user settings.

[Local core ZIP](/home/goose/.cache/tfp-release-traced.PqJfKuNc/true-first-person-local-rc.zip) ·
[Clean-install smoke measurements](/home/goose/.cache/tfp-release-traced.PqJfKuNc/release-smoke-proof.json) ·
[Animated Arms comparison](/home/goose/.cache/tfp-release-traced.PqJfKuNc/regular-arms-comparison.mp4) ·
[Reload and scope footage](/home/goose/.cache/tfp-release-traced.PqJfKuNc/regular-reload-and-scope.mp4)

#### Keep long low holster glides smooth at the travel limit

The descending prone Laser Cannon take requested 440.0 mm of
held-eye travel in the body-root frame. Its first 8 ms step in
the requested offset was 47.6 mm. The 70 ms fallback fit the
recorded offsets to within 0.1 mm. With that input, a replay of
the continuity filter reproduced the recorded setter output
within 0.07 mm.

The low on-foot hip swap now glides as far as 14 m/s² of
acceleration allows in 320 ms and lets the native camera handoff
cover the remaining distance. At that timing the limit is
430.08 mm. The glide holds there for an unchanged target. A
new weapon target is processed once, with the existing velocity
kept if the glide is still in progress. If the same target returns
while the eye is braking after a cancelled swap, the glide resumes
from its current position and speed. The low path uses the
camera continuity option while moving between rigs.

With the Laser Cannon trace as input, the bounded path reduced
the peak head-camera step from 43.0 to 21.7 mm and the peak
change between consecutive steps from 36.3 to 4.5 mm. It left
10.0 mm of the held offset for the handoff. The largest step in
the first 110 ms after reattachment was 15.7 mm in both replays.
The replay keeps the recorded body pose and native rig samples.

[Observed Laser Cannon trace](/home/goose/.cache/tfp-arsenal-swaps.uNtjb0Yg/follow-stable-liberator-laser-baseline-trace.log) ·
[Fit to the recorded held offsets](/home/goose/.cache/tfp-long-laser-replay.0s73Tgkq/fit.txt) ·
[Continuity replay](/home/goose/.cache/tfp-long-laser-replay.0s73Tgkq/verdict.txt)

A Stable, Animated Arms on mission comparison used the same stock
Liberator, Laser Cannon, body-root position and standing swap
preparation before going prone. The starting angles were within
0.5 degrees. Both takes held 118 FPS. Held-eye travel into the
Laser Cannon was 331.1 mm in the control and 325.0 mm in the trial.
The largest drawn head-camera step was 38.7 versus 17.3 mm. The
first held-eye step was 36.1 versus 0.4 mm, and peak movement in
the reattachment window was 11.5 versus 11.3 mm.

The return to the Liberator also began its held-eye glide gently
(41.7 versus 0.5 mm for 385.8 versus 388.7 mm of travel).
The first drawn head-camera frame still snapped 113.6 mm with
the glide, versus 136.3 mm in the control. The trace recorded the
snap before the held-eye offset began moving. At the trial's
handoff, the setter kept the eye at its prior position within
0.01 mm. Draw frame 30693 showed the requested position from
that handoff, about 120 mm away from the setter's position.
Peak movement in the later rig reattachment window was 12.7
versus 13.2 mm.

The matched live case reached 389 mm, so the 440 mm case was
verified by replay and fixtures. The change that restores a
cancelled glide during braking was added after building the
live trial and verified by the arithmetic regression and helper
suite. Keep this candidate separate until a longer in-game swap
and the first rendered frame on return are qualified.

[Matched in-game comparison at quarter speed](/home/goose/.cache/tfp-bounded-glide-test.e4VvG2js/stable-liberator-laser-matched-baseline-vs-trial.mp4) ·
[Control trace](/home/goose/.cache/tfp-bounded-glide-test.e4VvG2js/follow-stable-liberator-laser-matched-baseline-trace.log) ·
[Trial trace](/home/goose/.cache/tfp-bounded-glide-test.e4VvG2js/follow-stable-liberator-laser-matched-trial-trace.log) ·
[Trial DLL loaded in the mission](/home/goose/.cache/tfp-bounded-glide-test.e4VvG2js/mission-loader.log)

#### Ease head clearance at a low hip holster

On the prone Laser Cannon to Liberator swap, the first rendered
head-camera frame stepped 136 mm. The continuity filter held the eye
near its previous position and the head-clearance pass then pushed
it ahead. This happened before the held-eye glide began.

The draw correction used for a scope exit now also accepts an on-foot
hip holster when the head is low relative to the body root and the eye
is raised above it. It keeps the full head clearance in the camera
setter. The renderer eases into that clearance over 100 ms after
render preparation and primary draw verify the same local body and
hidden armor passes. The camera position used for draw is restored
afterwards. The scope path keeps its existing qualification.

A replay aligned the drawn camera to the recorded setter positions
within 0.02 mm. Easing the recorded clearance put the first step at
5.9 mm and the largest step in the 125 ms window at 17.3 mm.
The helper fixtures cover the scoped and low hip exits, held and
restored eye positions, missing armor coverage, and ordinary standing
hip swaps.

[Draw replay](/home/goose/.cache/tfp-prone-exit-live.jufekYpa/replay-exit.txt)

A live Stable comparison used the stock Liberator and LAS-98 Laser
Cannon with Animated Arms on. Both takes used the same body position,
body heading and settled prone posture at about 118 FPS. The target
camera pitch matched within 0.02 degrees. The largest draw step in
the first 125 ms of the return to the Liberator fell from 112.9 to
13.2 mm. The first draw showed 29 of the 30 watched armor passes
in the control. Preparation hid all 29 in the trial, and the draw
verified zero visible passes. All 12 temporary eye writes restored.
The peak around native rig reattachment was 12.6 versus 13.2 mm.

An Animated Arms off pair repeated the same prone handoff. The
peak fell from 133.4 to 17.3 mm and all 12 corrective draws restored.
Preparation again hid the 29 re-shown armor passes, with zero
visible on the corrected draw. Native reattachment peaked at
13.1 versus 13.3 mm.

The same pair's outbound Laser Cannon equip peaked at 37.7 versus
37.1 mm. This was a held-eye glide step farther into the holster.
The early tests in which the native clearance lead was already in
position produced no corrective writes. The trial remains separate
for testing alongside the low holster glide and across camera styles.

[Live comparison at quarter speed](/home/goose/.cache/tfp-prone-exit-live.jufekYpa/stable-liberator-laser-arms-on-root110-baseline-vs-trial.mp4) ·
[Rendered motion and armor check receipts](/home/goose/.cache/tfp-prone-exit-live.jufekYpa/exit-measurements.json) ·
[Live candidate load receipt](/home/goose/.cache/tfp-prone-exit-live.jufekYpa/mission-loader.log)

The combined trial enables both corrections and retains their
independent comparison switches. Its change to the drawn camera
and the longer held-eye glide need qualification in the same run.

#### Test both prone corrections together

A Stable mission pair used the stock AR-23 Liberator and LAS-98 Laser
Cannon at the same body position and heading, with Animated Arms on.
The first held-eye offset step fell from 41.7 to 0.5 mm on equip,
and from 46.9 to 0.5 mm on return. The peak drawn head-camera step
fell from 34.3 to 17.6 mm on equip and from 36.2 to 20.2 mm on
return. Native-rig reattachment peaked at 11.1 and 13.0 mm with
both corrections enabled. All 12 corrected draws restored and
showed zero visible watched armor passes.

The combined DLL also loaded in Riggs' Developer Section 0.3.0.
The isolated room used the documented ship-turn option so the
native first-person rig could attach. The fitted Liberator was
spawned with the standard Vertical Grip, a 13-node unit with grip
node 8. The live inventory and rig trace agreed on the spawned
weapon. The room's original archive was restored after the run.

[Mission measurements](/home/goose/.cache/tfp-prone-swap-combined.jYgLcUaD/exit-measurements.json) ·
[Mission video at quarter speed](/home/goose/.cache/tfp-prone-swap-combined.jYgLcUaD/stable-liberator-laser-arms-on-root110-baseline-vs-trial.mp4) ·
[Room fitted weapon](/home/goose/.cache/tfp-riggs-prone.6JRbUfcj/fitted-spawn.json)

#### Begin reaching for the fitted grip during reload recovery

A spawned Liberator with the standard Vertical Grip reproduced
the late grab in Riggs' Developer Section. The native wrist came
within 69 mm of the fitted node about 108 ms before the reload flag
cleared, then moved back to its stock pose. The drawn fitted reach
began one frame after the flag cleared.

The fitted reach can now start during reload recovery on the same rig,
weapon and attachment. It waits until the wrist has been at least
280 mm away for 100 ms and then approaches within 105 mm of the fitted
node. The reach uses the regular joint limits and yields again if the
native wrist moves beyond 170 mm. The magazine animation and the
weapon's native IK target follow their normal path.

The Bodycam room comparison used the same owned fitted rifle throughout:

| Animated Arms | Peak wrist gap near reload end | Stable within 20 mm after reload |
| --- | ---: | ---: |
| On | 135.0 to 59.1 mm | 177 to 75 ms |
| Off | 131.4 to 59.4 mm | 194 to 83 ms |

The fitted reach started roughly 185 ms before the flag cleared. Peak
support-wrist travel during the magazine work stayed about 778 mm,
and the settled wrist-to-grip offset stayed at 11.4 mm. A second
candidate using the stock IK position as an earlier cue started at
the same point in the measured takes. The earlier fitted approach is
the retained change. A smaller pullback still appears before the grab
settles.

[Reload comparison at quarter speed](/home/goose/.cache/tfp-riggs-reload-fix.vqVxTNV0/fitted-liberator-reload-arms-on.mp4) ·
[Verified reload measurements](/home/goose/.cache/tfp-riggs-reload-fix.vqVxTNV0/reattachment-measurements.json) ·
[Spawned Liberator and grip](/home/goose/.cache/tfp-riggs-reload-fix.vqVxTNV0/fitted-spawn.json)

#### Drive the last part of the fitted reach from the mod

A second trial captured the departing pose and gave the offhand a
160 ms path to the fitted grip, with the existing joint speed limits.
In Riggs' Room with Animated Arms on, the wrist initially followed
the new path closer to the grip. It then pulled back farther at the
end of the reload. The peak wrist-to-grip gap rose from 62.1 to
67.2 mm and the largest per-frame wrist step rose from 6.7 to 7.6 mm.
The wrist settled within 20 mm at 75 ms, down from 84 ms. These were
single takes on the same fitted Liberator. The trial was discarded.

Over the last 77 ms of the trial reload, the grip node moved 0.1 mm
and the desired contact point moved 1.3 mm. The solve moved the wrist
46.4 mm before the result was written to the rig. The next experiment
needs the shoulder, elbow and wrist as a chain so the final reach can
be driven independently of the changing native pose.

[Quarter-speed comparison](/home/goose/.cache/tfp-riggs-wrist-path.j8Lf0IXT/fitted-liberator-reload-arms-on.mp4) ·
[Measured reloads](/home/goose/.cache/tfp-riggs-wrist-path.j8Lf0IXT/reattachment-measurements.json) ·
[Trial patch](/home/goose/.cache/tfp-riggs-wrist-path.j8Lf0IXT/owned-wrist-path.patch)

#### Drive all three support-arm joints during the fitted reach

The next recovery captures the shoulder, elbow and wrist locals when
the approach is confirmed. The reach blends from those captured poses
toward the live grip, preserving the arm's joint speed and shoulder
translation limits. At full contact the existing fitted hold tracks the
grip. If the reach is interrupted, the shoulder eases back from its
last written position. The magazine phase still supplies the pose up
to the recovery cue.

In Riggs' Room, the AR-23 Liberator with the standard Vertical Grip
completed three comparisons in the same isolated session. The largest
gap increase after reach began and before stable contact was measured
in the rifle's frame. Stable contact starts when the wrist stays within
20 mm of the grip node for at least 120 ms.

| Comparison | Largest pullback | Stable contact relative to the end of the reload flag | Largest elbow step near reload exit |
| --- | ---: | ---: | ---: |
| Standing, Animated Arms on | 22.2 to 0.0 mm | 84 ms after to 16 ms before | 9.3 to 5.7 mm |
| Standing, Animated Arms off | 23.1 to 0.0 mm | 84 ms after to 9 ms before | 9.4 to 6.3 mm |
| Turning and strafing, Animated Arms on | 19.5 to 0.0 mm | 76 ms after to 17 ms before | 9.2 to 5.8 mm |

The peak magazine excursion stayed within 0.5 mm of the comparison,
and the settled support wrist stayed 11.3–11.4 mm from the grip node.
The moving trial exceeded the harness's settled carry tolerance with
0.224 mm of trigger-side wrist drift against a 0.2 mm target. No planted
arm released in that window. The offhand tests reproduce the pullback
when the captured poses are disabled and cover recovery, handoff and
cancellation at 30, 60 and 120 FPS.

The follow-up Adjudicator spawn ended the game before a second rifle
could be tested. The launch used a direct spawn without the harness's
usual package-residency check. The test script now requires residency
before requesting a spawn. The dump and rollback receipt are retained.
The joint recovery remains available only through the feel build's
`fitted_reload=trial` switch while wider compatibility is evaluated.

[Standing comparison with Animated Arms on](/home/goose/.cache/tfp-riggs-reload-chain.sivOpEdG/fitted-liberator-reload-arms-on.mp4) ·
[Standing comparison with Animated Arms off](/home/goose/.cache/tfp-riggs-reload-chain.sivOpEdG/fitted-liberator-reload-arms-off.mp4) ·
[Moving comparison](/home/goose/.cache/tfp-riggs-reload-chain.sivOpEdG/fitted-reload-arms-on-moving.mp4) ·
[Standing measurements](/home/goose/.cache/tfp-riggs-reload-chain.sivOpEdG/reattachment-measurements.json) ·
[Moving measurements](/home/goose/.cache/tfp-riggs-reload-chain.sivOpEdG/moving-reattachment-measurements.json) ·
[Crash and rollback receipt](/home/goose/.cache/tfp-riggs-reload-chain.sivOpEdG/mission-stop.json)

#### Hand back the captured arm when a weapon switch starts

The captured pose is scoped to one recovery cue, on the same rig,
weapon and attachment. It expires after 350 ms, on lost eligibility,
or at settled contact. A switch during the approach exposed a 44.2 mm
support-wrist step as the solver returned the arm to the stock pose.
The elbow moved 30.7 mm in the same release window. The existing
per-joint angular limits still allowed the combined arm to move that
far in one frame.

During handoff, a shared limit also bounds the elbow and wrist travel
from the last drawn arm pose. The switch and camera transitions still
follow the game's action state. In a fresh Riggs' Room run with the
fitted Liberator and Animated Arms on, peak wrist and elbow steps in the
first 120 ms of release were 4.7 and 4.6 mm. The earlier blend measured
13.3 and 13.6 mm in that run. The pistol attached about 0.71 s after the
switch hold started, with zero fitted reach writes across 198 measured
pistol frames. The fitted rifle reacquired its grip after switching back.

On the same build, a complete reload reduced the largest pullback
from 21.7 mm to zero and settled at the end of reload, 75 ms sooner.
The turning-and-strafing retest also had zero pullback, with 0.150 mm
as the largest settled hand or elbow step across 203 drawn samples.
The trace logs positions to 0.001 mm so rounding does not obscure the
0.2 mm carry check. These runs were measured from live draw traces.
The X11 window was unmapped, so the recorder did not produce footage
for these takes.

A read-only package check in the fresh room found zero references for
the BR-14 Adjudicator package, two for the Liberator and one for the
fitted grip. The prior crash preceded any Adjudicator reload sample.
The next rifle needs a loaded weapon package and an attached grip
verified before measuring its animation.

[Earlier interrupted reach](/home/goose/.cache/tfp-riggs-reload-interrupt.ohCWQsIf/interruption-measurements.json) ·
[Limited handoff](/home/goose/.cache/tfp-riggs-reload-handoff.gSfY56cW/interruption-measurements.json) ·
[Complete reload](/home/goose/.cache/tfp-riggs-reload-handoff.gSfY56cW/reattachment-measurements.json) ·
[Moving retest](/home/goose/.cache/tfp-riggs-reload-handoff.gSfY56cW/fitted-riggs-moving-reload-on-trial-verdict.json) ·
[Package check](/home/goose/.cache/tfp-riggs-reload-handoff.gSfY56cW/weapon-package-availability.json)

#### Check the native arm path and the Adjudicator

With Animated Arms off, the Liberator's complete reload lost the
22.9 mm pullback and settled at the flag change, 91 ms earlier. A
late switch to the pistol reduced the largest support-wrist step
from 13.1 to 4.7 mm and the elbow step from 13.3 to 3.5 mm. None of
the 200 measured pistol frames carried a fitted reach.

The harness's normal package loader brought the Adjudicator's
weapon package from zero to one reference. A separate spawn and
equip then verified the owned rifle and the 13-node Vertical Grip.
The fitted reach ran on both Animated Arms paths. The wrist settled
about 210 ms after reload, and chain capture made no repeatable
difference. The smallest native wrist-to-grip gap during reload
was about 120 mm, above the existing 105 mm cue. The Liberator
passed within 70 mm, which is why the same cue works there.

A trial using proximity to the gun's native IK marker also started
too late on the Adjudicator. At rest that marker was about 164 mm
from the native wrist. The receiver-relative wrist position at
settled carry gives a directly measured reference for timing the
longer fitted reach.

[Liberator complete reload](/home/goose/.cache/tfp-riggs-arms-off.fY7UHUf6/reattachment-measurements.json) ·
[Liberator interrupted reload](/home/goose/.cache/tfp-riggs-arms-off.fY7UHUf6/interruption-measurements.json) ·
[Adjudicator package](/home/goose/.cache/tfp-riggs-arms-off.fY7UHUf6/adjudicator-package-result.json) ·
[Fitted Adjudicator](/home/goose/.cache/tfp-riggs-arms-off.fY7UHUf6/adjudicator-spawn.json) ·
[Adjudicator comparisons](/home/goose/.cache/tfp-riggs-arms-off.fY7UHUf6/adjudicator-reattachment-measurements.json) ·
[IK marker comparison](/home/goose/.cache/tfp-riggs-adaptive-reload.21JYXPZd/recovery-cue-measurements.json)

#### Time longer reaches from the observed carry pose

The adaptive trial samples the native wrist in the receiver's frame
while a fitted hold is settled. It keeps that reference for the same
rig, weapon and attachment into reload. Once the hand has departed for
magazine work, a longer fitted reach can start as it approaches its
usual carry position and comes closer to the attachment than it was
at rest. Missing or unproved carry data uses the original 105 mm cue.
The existing release and handoff limits still apply.

In the fitted Adjudicator comparisons, the native and fitted positions
at rest differed by about 159 mm. The new cue fired 93 ms before reload
ended with the wrist 68 mm from native carry. The fixed cue enabled
the fitted reach about 9 ms after reload. Stable contact within 20 mm
of the grip moved from 202 to 25 ms after reload with Animated Arms on,
and from 211 to 32 ms with it off. The peak wrist step near reload exit
increased by 1.4 to 1.8 mm. The peak magazine excursion and settled
grip offset stayed within 0.1 mm of the comparison.

The fitted Liberator settled 34 ms before reload ended, up from
18 ms before, with zero measured pullback in both takes. A late
switch to the pistol after re-equipping the verified Liberator kept
the peak support-wrist step to 4.4 mm. The pistol carried no fitted
reach in 200 measured frames. The cue remains behind the feel build's
`fitted_reload=adaptive` switch pending wider weapon and visual checks.

[Adjudicator measurements](/home/goose/.cache/tfp-riggs-carry-cue.0Gvnm7xY/adjudicator-reattachment-measurements.json) ·
[Liberator measurements](/home/goose/.cache/tfp-riggs-carry-cue.0Gvnm7xY/reattachment-measurements.json) ·
[Carry and cue distances](/home/goose/.cache/tfp-riggs-carry-cue.0Gvnm7xY/recovery-cue-measurements.json) ·
[Late-switch measurements](/home/goose/.cache/tfp-riggs-carry-cue.0Gvnm7xY/adaptive-interruption-measurements.json)

#### Show the captured pose on the first recovery frame

The Adjudicator's native animation moved the wrist about 14 mm
between the frame before capture and the capture frame. The blend
also spent that interval advancing the new reach, adding 1.8 to
2.3 mm of wrist displacement relative to the native pose on the
first frame. The captured chain now appears at the sampled pose.
The blend advances using the next frame's interval.

In Riggs' Room, the capture frame matched the native wrist and
elbow positions with Animated Arms on and off at the trace's
0.001 mm precision. The peak steps in the reload-exit window
matched those of the fixed cue alone at 14.0 mm for the wrist
and 14.5 mm for the elbow. The adaptive reach still settled
177 ms sooner with either setting, at 32 ms after reload with
Animated Arms on and 42 ms with it off. In a turn-and-strafe take
the hand settled 33 ms after reload with zero measured pullback.

The Liberator settled 26 ms before reload ended and showed zero
pullback. Its late switch to the pistol kept the support-wrist step
to 4.2 mm. No fitted reach appeared in 200 pistol frames. The
regression fixture fails on the previous capture behavior at the
first frame and passes at 30, 60 and 120 FPS with the correction.

[First-frame comparison](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/takeover-frame-measurements.json) ·
[Adjudicator reloads](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/adjudicator-reattachment-measurements.json) ·
[Adjudicator strafe](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/moving-reattachment-measurements.json) ·
[Liberator reloads](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/reattachment-measurements.json) ·
[Liberator switch](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/adaptive-interruption-measurements.json)

#### Check which hand moves on the Punisher Plasma

The SG-8P Punisher Plasma equipped with the verified 13-node
Vertical Grip after the weapon and grip package was resident. A
shot clear of the platform kept the reload tests in a matched
stance. Both complete reload traces show the native support wrist
within 43 mm of the fitted node throughout the reload. It never
reached the departure threshold used on the Liberator and
Adjudicator.

The fitted reach started after reload in both configurations.
The wrist stayed within 5 mm of the intended grip pose starting
244–252 ms after reload. At steady carry the wrist bone is about
27 mm from the raw attachment node and within 2 mm of the fitted
pose target, so the rifles' 20 mm node-radius check is unsuitable
for this weapon. The next comparison should keep the fitted
support hold while the native support hand remains near the grip,
and verify that rifles still let go for their magazine work.

[Verified Plasma fit](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/plasma-spawn.json) ·
[Native support wrist during reload](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/plasma-native-support-hand.json) ·
[Fitted pose distances](/home/goose/.cache/tfp-riggs-clean-takeover.OUdyNwqt/plasma-target-measurements.json)

#### Keep a settled grip through reload while the native hand stays close

The adaptive trial now carries an existing settled hold into reload
when the native wrist remains within 55 mm of the same fitted
attachment node. It releases when the wrist exceeds 75 mm, the
settled hold is lost, or another action takes over. A release lasts
through the current reload and the ordinary return cue can handle
recovery after the native magazine work.

The first live pass used the distance to the mod's posed wrist target
at entry. That distance was about 65 mm at the start of the Plasma's
reload, so the hold dropped as before. Measuring the native wrist
against the unadjusted attachment node matched the premise tested
in the original traces.

The fitted Punisher Plasma held its fitted target in all 298 measured
reload frames with Animated Arms on and all 299 frames with it off.
The peak wrist-to-pose error was 0.953 mm and 0.110 mm respectively.
The earlier reach had a fitted target only on the opening boundary
frame and then spent about 250 ms reattaching after reload. On a
separate turn-and-strafe take, the Plasma's support wrist stayed
within 2.8 mm of the fitted pose across all 299 reload frames.

The Liberator and Adjudicator still let go for their magazine work
with Animated Arms on and off. The Liberator reached about 778 mm
away and settled 34 ms before reload ended. The Adjudicator reached
about 466 mm away and settled 33–42 ms after reload. Both kept zero
measured pullback. The adaptive mode remains opt-in.

[Half-speed Plasma comparison](/home/goose/.cache/tfp-riggs-node-retention.bhanYkm7/plasma-reload-comparison.mp4) ·
[Plasma hold and strafe measurements](/home/goose/.cache/tfp-riggs-node-retention.bhanYkm7/reload-hold-measurements.json) ·
[Liberator release and return](/home/goose/.cache/tfp-riggs-node-retention.bhanYkm7/reattachment-measurements.json) ·
[Adjudicator release and return](/home/goose/.cache/tfp-riggs-node-retention.bhanYkm7/adjudicator-reattachment-measurements.json)

#### Keep the settled wrist on the fitted grip with Animated Arms off

In Riggs’ Room, a fitted Liberator stayed fully planted through 717
frames of turns, pitch changes and strafes with Animated Arms on.
Both wrists stayed within 0.12 mm of their opening positions relative
to the rifle in Bodycam and Stable. With Animated Arms off, the trigger
wrist still stayed within 0.11 mm. The fitted support wrist moved
9.59 mm as the natural hold recalculated its angle from the elbow.

The settled reach now keeps its wrist offset relative to the fitted
attachment while it owns the same grip. The left elbow and shoulder
can still move with the view. A grip change or a new grip-pose setting
qualifies a new hold. The normal release and reach remain responsible
for reload and other actions.

The new Bodycam take had 715 written frames. The fitted support wrist
stayed within 0.15 mm of its opening position and no rotation change
was resolved by the trace. The left elbow still moved about 39 mm
relative to the weapon through the input sequence. During a separate
turning reload the support wrist moved 775 mm away for magazine work
and settled within 0.10 mm of the fitted target after the reload.

[Bodycam and Stable baseline measurements](/home/goose/.cache/tfp-riggs-regular-carry.gu0cj4pl/measurements.json) ·
[Before and after recording](/home/goose/.cache/tfp-riggs-fixed-native-grip.1sfxmz1t/regular-grip-comparison.mp4) ·
[New hold measurements](/home/goose/.cache/tfp-riggs-fixed-native-grip.1sfxmz1t/measurements.json) ·
[Reload release and return](/home/goose/.cache/tfp-riggs-fixed-native-grip.1sfxmz1t/reload-and-return.json)

#### Keep the support arm continuous when aim interrupts the carry return

At 120 FPS in Riggs’ Room, re-entering aim during the fitted Liberator’s
return to hip abruptly switched from the solved support arm to the
local joint blend. The game still supplied the same fitted grip on
that frame. The support elbow stepped as much as 127.5 mm relative to
the receiver and the wrist stepped 16.4 mm.

The same grip now keeps the shoulder and elbow guides running through
the handoff to aim. They stop following once the joint blend and
guides settle, or when the grip or weapon binding changes. Reload
continues to release the arm for magazine work.

Across four rapid aim exits on the final build, the peak support elbow
step was 3.29 mm and the peak wrist step was 1.36 mm. The wrist stayed
within 0.09 mm of the solved grip target in those windows. A turning
reload still reached 774 mm away and settled within 0.84 mm of the
target over the final 139 frames. These measurements come from the
live draw trace. The game window was unavailable to the recorder.

[Baseline](/home/goose/.cache/tfp-riggs-aim-reentry.8gofvo_q/measurements.json) ·
[Final aim trace measurements](/home/goose/.cache/tfp-riggs-aim-handoff-final.yL64PbVl/measurements.json) ·
[Turning reload measurements](/home/goose/.cache/tfp-riggs-aim-handoff-final.yL64PbVl/reload-measurements.json)

#### Measure the support-hand pullback when aim stays held through reload

In Riggs’ Room at 120 FPS with Animated Arms on, the fitted Liberator
stayed scoped through a partial reload. The camera action remained ADS
while the native reload flag cycled. The hand trace now records that
flag on each draw. Measure recovery from its falling edge to the first
120 ms within 2 mm of the fitted wrist target.

| Liberator comparison | Largest wrist pullback after the reach started | Settled after the reload flag cleared |
| --- | ---: | ---: |
| Aim held, default recovery | 120.4 mm | 595 ms |
| Aim held, adaptive recovery | 120.2 mm | 594 ms |
| Aim released during the reload, default recovery | 21.0 mm | 135 ms |
| Aim held, native arm chain captured at the flag edge | 117.1 mm | 604 ms |
| Aim held, captured arm and receiver-relative shoulder limit | 91.6 mm | 604 ms |

The aimed default reach started on the same frame the flag cleared.
It kept a live fitted target throughout the return. The wrist went
farther from that target during the blend, then settled. The native
magazine work displaced the wrist about 778 mm in each comparison.
Capturing the arm chain made the first written wrist match the native
pose exactly. Limiting shoulder travel reduced the later pullback.
Both pose experiments were reverted because the aimed reach still took
about 600 ms. The remaining test is to solve the arm to intermediate
wrist positions relative to the rifle through the recovery.

[Matched baseline and release control](/home/goose/.cache/tfp-riggs-aim-reload-flag.vhLrX0Gp/aimed-reload-measurements.json) ·
[Native end-frame capture](/home/goose/.cache/tfp-riggs-aim-reload-capture.KwiKfkJR/aimed-reload-measurements.json) ·
[Receiver-relative shoulder experiment](/home/goose/.cache/tfp-riggs-aim-reload-steady-shoulder.8nTXlZN2/aimed-reload-measurements.json)

#### Guide the wrist back to the fitted grip after an aimed reload

Save the settled support-arm pose in the fitted grip’s coordinates.
When the reload ends, start at the drawn wrist and solve the arm along
a direct path back to the saved wrist position. Limit joint rotation
and elbow travel per frame. Releasing aim during that reach keeps the
same path while the weapon and grip are still bound. The ordinary
release can resume from the last displayed pose if the reach loses
ownership. The game supplies the magazine motion during the reload.

Riggs’ Room draw traces at 120 FPS showed no measured wrist pullback
for either fitted rifle when aim stayed held. The Liberator’s wrist
settled in 370 ms with Animated Arms on and 369 ms with it off, down
from 595 ms with Animated Arms on before the change. Releasing aim
286 ms into the return settled in 370 ms. The fitted Adjudicator settled
in 303 ms. The support wrist still traveled 778 mm for magazine work on
the Liberator and 467 mm on the Adjudicator. When aim was released
during the Liberator reload, the existing reach settled in 134 ms
with 21.6 mm of pullback. These runs measured joint poses in the draw
trace. The new runs have no matching video.

[Liberator draw measurements](/home/goose/.cache/tfp-riggs-aim-reload-continuity.x78sjcsJ/aimed-reload-measurements.json) ·
[Liberator joint steps](/home/goose/.cache/tfp-riggs-aim-reload-continuity.x78sjcsJ/aimed-reload-joint-steps.json) ·
[Adjudicator draw measurements](/home/goose/.cache/tfp-riggs-aim-reload-continuity.x78sjcsJ/adjudicator/aimed-reload-measurements.json)

#### Return to the hip grip when aim ends during a reload

Keep the fitted hold through the magazine exchange and watch for the
native wrist returning even while aim is held. With aim released, the
guided reach can start on that cue before the reload flag clears. It
lands on the saved hip pose, and blends to the newly selected pose if
aim changes during the return. On a repeat reload, a still-visible
outgoing reach supplies the starting arm pose. The settled arm keeps
its elbow bend while the planted carry blends back in.

In Riggs’ Room, the fitted Liberator ran four consecutive partial
reloads at 120 FPS. Releasing aim about 0.84 seconds into the reload
previously produced 20.36 mm of wrist pullback with Animated Arms on
and 23.10 mm with it off. The new path measured zero in both takes.
The hand settled 25 ms and 33 ms after the reload ended, respectively.
With aim released about 1.86 seconds into the reload, the hand settled
128 ms after the end. The held-aim control settled after 203 ms and
returned to its hip grip when aim was released. Across the four takes,
the settled hip wrist was within 0.24 mm of its pre-aim position.

[Half-speed comparison](/home/goose/.cache/tfp-riggs-regular-release-repeat.6mEMQ1Xs/aimed-reload-release-comparison.mp4) ·
[Baseline trace measurements](/home/goose/.cache/tfp-riggs-regular-release.XVFqlfVT/aimed-reload-measurements.json) ·
[Final trace measurements](/home/goose/.cache/tfp-riggs-regular-release-repeat.6mEMQ1Xs/aimed-reload-measurements.json)

#### Seat the support hand during the bolt action with aim held

The native support wrist can return from magazine work before the
trigger hand finishes the empty reload. Use the existing fitted return
cue with aim held. The guided reach lands on the saved aimed hold and
can switch to the saved hip hold when aim is released. The empty-reload
fixture keeps the native reload flag set through the support regrip.

In a 120 FPS Riggs’ Room replay with the fitted Liberator, the support
wrist settled 218 ms after an empty reload in the previous build. It
now settled 873 ms before the reload ended. The trigger wrist moved
340 mm from carry to work the bolt in both takes. The new path measured
no wrist pullback in the held-aim and late-release takes or in the
release control with Animated Arms off. In the aimed partial reload,
the support wrist settled 51 ms after the flag cleared.

In a separate empty replay, the rifle fired on the first trigger input
262 ms after the reload ended. The draw trace put the support wrist
0.026 mm from its fitted target at that input. The scope hid most of
the support hand during the shot.

The fitted Adjudicator’s native wrist came within 135 mm of the grip
during the empty reload. That is outside the default 105 mm return
threshold. The default reach settled 294 ms after the flag cleared.
With the existing opt-in calibration, it settled 882 ms before the
flag cleared. The fitted partial replay improved from 302 ms to
194 ms after the flag cleared with that calibration. Neither fitted
Adjudicator replay showed wrist pullback.

[Empty reload comparison](/home/goose/.cache/tfp-riggs-regular-empty-early.OpLwXHFl/empty-held-comparison.mp4) ·
[First shot after reloading](/home/goose/.cache/tfp-riggs-regular-empty-early.OpLwXHFl/empty-first-shot.mp4) ·
[Earlier trace measurements](/home/goose/.cache/tfp-riggs-regular-empty.3zqlEQYL/aimed-reload-measurements.json) ·
[New trace measurements](/home/goose/.cache/tfp-riggs-regular-empty-early.OpLwXHFl/aimed-reload-measurements.json) ·
[Adjudicator default](/home/goose/.cache/tfp-riggs-regular-empty-early.OpLwXHFl/adjudicator/aimed-reload-measurements.json) ·
[Adjudicator with calibration](/home/goose/.cache/tfp-riggs-regular-empty-early.OpLwXHFl/adjudicator-adaptive/aimed-reload-measurements.json)

#### Calibrate the reload return to the fitted weapon by default

Learn the game's settled wrist position relative to the verified
receiver before a reload. A forward fitting can put that position
outside the fixed 105 mm approach radius. The wider cue requires
the return to be near the learned position after the usual sustained
departure. Changing the rig, receiver, or fitted grip clears the
sample. The reload-retention trial keeps its separate setting.

The fitted Adjudicator regripped 866 ms before the end of the aimed
empty reload, compared with 294 ms after the end on the prior default.
It settled 913 ms before the end when aim was released with Animated
Arms off. The aimed partial regrip settled in 193 ms after the reload,
compared with 302 ms before the calibration. These takes measured no
wrist pullback. The fitted Liberator still settled during its empty
reload. Three calibrated partial takes settled 84–150 ms after reload,
compared with 51 ms in the previous comparison. One take had a 36 mm
elbow step in the native pose 12 frames before the fitted regrip.

The fitted Punisher Plasma kept its native support wrist within 43 mm
of the grip node through its reload. The default reach recorded no
fitted override in that window. With the separate retention trial
enabled, the wrist stayed within 0.34 mm of its fitted pose through all
298 reload draws.

[Adjudicator comparison](/home/goose/.cache/tfp-riggs-calibrated.QquKzo6e/adjudicator/empty-held-comparison.mp4) ·
[Adjudicator measurements](/home/goose/.cache/tfp-riggs-calibrated.QquKzo6e/adjudicator/aimed-reload-measurements.json) ·
[Liberator partial regrip measurements](/home/goose/.cache/tfp-riggs-calibrated.QquKzo6e/liberator-regrip-steps.json) ·
[Plasma measurements](/home/goose/.cache/tfp-riggs-calibrated.QquKzo6e/plasma/plasma-measurements.json)

#### Plant the settled support shoulder with Animated Arms off

In Riggs’ Room, the regular rig ran the fitted Liberator through
opposing turns, pitch changes, reversals, and strafes at 120 FPS.
With both Bodycam and Stable, the previous build kept both wrists
within 0.28 mm per draw of their positions relative to the rifle.
The support elbow still moved relative to the rifle when Animated
Arms was off. The largest camera-relative rifle and screen-space
cuff steps occurred together in the on and off footage.

The settled fitted reach now keeps its shoulder in rifle space
during unanimated hip carry. A stance change, released grip or
weapon action lets the existing reach move the shoulder again.
The reach still solves the elbow and keeps the wrist on the
fitting.

| Turns and strafes, Animated Arms off | Previous largest support-elbow step | Planted shoulder |
| --- | ---: | ---: |
| Bodycam | 4.31 mm | 0.98 mm |
| Stable | 5.15 mm | 1.06 mm |

Both wrists stayed within 0.22 mm per draw relative to the rifle in
the off replays. The Bodycam control with Animated Arms on kept
both wrists and elbows within 0.18 mm per draw. The rifle and cuffs
still move together in screen space.
The sprint replay's 95th-percentile support-elbow step dropped
from 3.68 to 2.62 mm. Its peak during the sprint rose from 7.03 to
9.64 mm. The candidate replay had fewer consecutive draws.

In the aimed partial reload with Animated Arms off, the support
wrist moved 777 mm away for magazine work. It reached the grip
143 ms after the reload flag cleared with no measured pullback or
target loss during the return.

[Animated Arms on and off](/home/goose/.cache/tfp-riggs-regular-shoulder.qfNmJTkg/regular-animated-arms-comparison.mp4) ·
[Bodycam shoulder comparison](/home/goose/.cache/tfp-riggs-regular-shoulder.qfNmJTkg/bodycam-off-carry-shoulder-comparison.mp4) ·
[Stable shoulder comparison](/home/goose/.cache/tfp-riggs-regular-shoulder.qfNmJTkg/stable-off-carry-shoulder-comparison.mp4) ·
[Final carry and sprint measurements](/home/goose/.cache/tfp-riggs-regular-shoulder.qfNmJTkg/motion-measurements.json) ·
[Aimed partial reload](/home/goose/.cache/tfp-riggs-regular-shoulder.qfNmJTkg/partial-reload-arms-off.mp4) ·
[Reload measurements](/home/goose/.cache/tfp-riggs-regular-shoulder.qfNmJTkg/aimed-reload-measurements.json)

#### Keep the fitted shoulder planted into a sprint

The standing shoulder hold used to release when the motion action
changed to sprint, even as the fitted wrist stayed on the grip.
Continue the previously settled standing hold for the same grip
with Animated Arms off. The reach still releases when the game
takes the hand off the grip or starts another action.

The previous 9.64 mm elbow step was in the first 250 ms of sprint,
on a 12 ms draw. Before the standing shoulder change the peak
was 7.03 mm on a 9 ms draw. Both reached about 0.8 m/s relative to
the rifle.

Two Bodycam takes and one Stable take of the fitted Liberator kept
the support-elbow step at or below 1.36 mm during sprint and
0.82 mm in the first 350 ms after exit. Both wrists moved at most
0.21 mm per draw relative to the rifle in those windows. The
Bodycam fitted Adjudicator reached 1.26 mm in sprint and 0.73 mm
at exit. The pitch and strafe carry replay still held both wrists
within 0.21 mm per draw. With Animated Arms on, the sprint control
had a 7.13 mm support-elbow step at entry and a 3.91 mm step at
exit.

[Liberator sprint comparison](/home/goose/.cache/tfp-riggs-sprint-carry.Q5ebvJPG/sprint-shoulder-comparison.mp4) ·
[Adjudicator sprint](/home/goose/.cache/tfp-riggs-sprint-carry.Q5ebvJPG/adjudicator-sprint.mp4) ·
[Sprint-phase measurements](/home/goose/.cache/tfp-riggs-sprint-carry.Q5ebvJPG/sprint-phase-measurements.json)

#### Keep planted Animated Arms through sprint while contact holds

Keep each already planted arm in receiver space through a standing
sprint while it still holds the same weapon. The fitted support arm
uses the verified grip and reach. The trigger arm uses the wrist's
distance and rotation relative to its planted pose. The sprint
allowance ends when another action takes over, contact is lost, or
draw timing is discontinuous. It never retains a one-handed
weapon's free arm.

In the final Bodycam replay of the fitted Liberator, the largest
support-elbow step relative to the rifle went from 7.13 to 0.12 mm
during sprint and from 3.91 to 0.07 mm on exit. Both hands stayed
planted through all 77 sprint draws. Earlier candidate replays of
the fitted Liberator in Bodycam and Stable and the fitted Adjudicator
in Bodycam held both arms with a peak step of 0.14 mm across sprint
and exit. Rifle motion continued through the transition.

The Animated Arms off control stayed below 1.3 mm in sprint. In the
aimed partial reload after a sprint, the support hand released for
magazine work and settled on the Liberator's grip 135 ms after the
reload flag cleared, with no measured pullback or lost contact
once it started the return.

[Half-speed sprint comparison](/home/goose/.cache/tfp-riggs-sprint-animated.FhznWdwb/animated-sprint-comparison.mp4) ·
[Candidate replays](/home/goose/.cache/tfp-riggs-sprint-animated.FhznWdwb/sprint-phase-measurements.json) ·
[Final build replay](/home/goose/.cache/tfp-riggs-sprint-animated-final.vrxLjngv/sprint-phase-measurements.json) ·
[Reload measurements](/home/goose/.cache/tfp-riggs-sprint-animated.FhznWdwb/aimed-reload-measurements.json)

#### Keep the support arm continuous when firing cancels a reload

Keep the last drawn support-arm chain in the verified grip's frame
during magazine work. When the reload flag clears with the trigger
held, start the existing guided reach from that chain. The player
can raise the sights during recovery. Use the learned hip hold
until the same binding has a valid aimed hold. Record the first
settled recovery in aim so subsequent reloads can use that hold
before the native reload flag clears. Discard the captured chain
when its binding changes or it is more than 40 ms old.

In paired 120 FPS Riggs’ Room replays with the fitted Liberator,
the early hip cancellation reduced the peak receiver-relative
support-wrist step from 35.0 to 20.0 mm. The late hip cancellation
went from 36.9 to 21.5 mm. Both settled on the grip within 10 ms of
the previous timing. On the early aimed cancellation, the peak
step went from 74.0 to 20.8 mm, and the hand settled 370 ms after
the flag cleared, down from 496 ms. On the following late aimed
cancel, the wrist was within 0.03 mm of the target as the flag
cleared and its peak step around the cut was 0.19 mm. The receiver
kept the game's recoil motion.

With Animated Arms off and a fresh fitted Liberator in both takes,
the early hip cancel went from a 34.4 mm peak wrist step to 19.9 mm.
It settled in 300 ms, compared with 294 ms before the change.

Raising the sights during a 1.12 m turning strafe after the
early hip cancel settled in 302 ms with a 19.4 mm peak wrist
step. The fitted Adjudicator's early hip cancel settled in
191 ms. The Liberator's uninterrupted partial reload settled
in 124 ms after the flag cleared, compared with 138 ms in
the earlier build.

The regression fixture forces the native wrist to jump toward the
grip at the cancel edge and then raises aim before a scoped hold
has been learned. The first cancellation draw holds the previous
pose and the wrist continues to its fitted target. A repeat reload
uses the saved hold while still reloading. The previous arm-drive
source fails the first drawn-pose comparison.

[Half-speed hip replay](/home/goose/.cache/tfp-riggs-cancel-repeat.D5qamFdt/hip-early-cancel-comparison.mp4) ·
[Half-speed aimed replay](/home/goose/.cache/tfp-riggs-cancel-repeat.D5qamFdt/aim-early-cancel-comparison.mp4) ·
[Draw measurements](/home/goose/.cache/tfp-riggs-cancel-repeat.D5qamFdt/reload-cancel-comparison.json) ·
[Turning strafe and Adjudicator](/home/goose/.cache/tfp-riggs-cancel-repeat.D5qamFdt/reload-cancel-controls.json)

#### Keep a settled support grip during reload when the hand remains on it

Use the existing contact rule by default on a verified fitted grip.
The hand has to be settled and within 55 mm of the native attachment
at reload entry. It yields if the native wrist goes beyond 75 mm,
the fitting changes, or another action takes ownership. Until then
the wrist keeps its fitted angle. An already planted arm keeps its
hold while the grip is still. When the part moves, the arm bends
to follow it. A retained aimed hold resumes from the last displayed
chain at reload exit.

In four 120 FPS Riggs’ Room replays with the fitted Punisher Plasma,
all 1,192 reload draws stayed within 1.6 mm of the fitted wrist
target. The previous build supplied no fitted target during these
reloads. Before the pump moved, the difference from the pre-reload
hip wrist pose fell from 50.5 mm to 0.16 mm with Animated Arms on.
The unanimated and aimed controls stayed within 1 mm during that
stationary interval. The moving take covered 3.15 m during
the reload. Its wrist also stayed within 1 mm until the pump moved.

The foregrip moved about 140 mm late in the reload. The support
hand followed that stroke, and the native trigger-hand excursion
remained about 369 mm. The initial retention trial changed the
aimed wrist position by 23.3 mm at the end of reload. Continuing
from the last drawn pose reduced that boundary step to 0.012 mm.
The turning strafe still had a 10.1 mm wrist step at reload exit.

The fitted Liberator and Adjudicator still released for magazine
work. The Liberator's support wrist reached 423 mm from its grip
before an early fire cancel and settled 294 ms after it. The
Adjudicator reached 466 mm away on an uninterrupted reload and
settled 168 ms after the flag cleared. The integrated fixture
also checks that a held support grip yields immediately when the
native hand leaves and that the trigger arm can animate separately.

[Standing comparison](/home/goose/.cache/tfp-riggs-plasma-handoff.SoUelspD/plasma-hip-comparison.mp4) ·
[Turning strafe comparison](/home/goose/.cache/tfp-riggs-plasma-handoff.SoUelspD/plasma-strafe-comparison.mp4) ·
[Draw measurements](/home/goose/.cache/tfp-riggs-plasma-handoff.SoUelspD/plasma-reload-comparison.json) ·
[Rifle release controls](/home/goose/.cache/tfp-riggs-plasma-handoff.SoUelspD/rifle-release-controls.json)

### Keep the fitted hold through the hip reload exit

When the support hand remains on the same fitted grip throughout the
reload and the reach is supplying the visible pose, start the carry
blend from the last displayed arm chain. Keep the fingers closed
through that blend. The existing contact check still releases the
support hand when the game takes it away for an action.

In Riggs’ Room with the fitted Punisher Plasma, the wrist step on the
frame that cleared reload fell from 4.31 to 0.05 mm during a turning
strafe. The camera traveled 0.82 m across 200 ms around the handoff in
both replays. The loaded test build stayed within 0.32 mm of its
fitted target over all 294 reload draws in that replay. With movement
ending earlier in the reload, the wrist step fell from 5.23 to
0.05 mm. The scoped and Animated Arms off controls stayed below
0.05 mm on the handoff frame. The full reload still includes the
weapon’s pump travel. The largest support elbow step during that
travel was 15.9 mm in the moving test and 12.0 mm in its control.

The native regression fixture verifies that a retained, aimed reload
keeps the reach fully active on the first carry frame. The previous
build fails that assertion.

[Turning strafe through the handoff](/home/goose/.cache/tfp-riggs-reload-exit.eANfQhEa/plasma-reload-strafe-exit.mp4) ·
[Draw measurements](/home/goose/.cache/tfp-riggs-reload-exit.eANfQhEa/plasma-exit-comparison.json)

### Use the captured arm for the ordinary hip regrip

Once a returning support hand qualifies for the fitted grip, take
the shoulder, elbow and wrist from the same draw. Use the existing
captured-chain solve to approach the live fitting. The native
animation still poses the magazine exchange. A guided aim return
keeps its previously selected path. The existing capture timeout,
binding checks and joint limits apply.

With the fitted Liberator in Riggs’ Room at 120 FPS, the draw trace
measured how soon the wrist stayed within 5 mm of its pre-reload
pose relative to the fitting for at least 110 ms. With Animated Arms
on during a turning strafe, the wrist returned 17 ms after reload,
down from 126 ms. The flag-edge gap to that pose fell from 67.8 to
9.6 mm. Standing improved from 118 to 25 ms. With Animated Arms
off during the strafe, the wrist settled within 2 mm of the live
fitted target in 26 ms, down from 185 ms. The scoped control
settled within 2 mm in 134 ms, compared with 135 ms before.

The fitted Adjudicator's turning strafe reduced the peak wrist
step from 22.3 to 14.0 mm. Its gap to the pre-reload pose at exit
fell from 83.8 to 40.0 mm. The wrist settled within 5 mm in 202 ms,
compared with 194 ms before.

As a retained-grip control, the fitted Punisher Plasma stayed
within 0.88 mm of its target through all 296 reload draws. The
foregrip still moved 140 mm during pump travel and the wrist's
flag-edge step was 0.04 mm.

The moving Liberator’s dynamic reach target continued to change
while the planted carry took over. The maximum gap increase
relative to that proposed target fell from 28.8 to 9.3 mm.
The integrated regression fixture makes the native wrist pull
away after capture. The previous arm-drive source fails the
first approach comparison.

[Liberator turning strafe comparison](/home/goose/.cache/tfp-riggs-normal-reload.DVJvanLa/hip-strafe-comparison.mp4) ·
[Adjudicator turning strafe comparison](/home/goose/.cache/tfp-riggs-normal-reload.DVJvanLa/adjudicator-hip-strafe-comparison.mp4) ·
[Draw measurements](/home/goose/.cache/tfp-riggs-normal-reload.DVJvanLa/regular-reload-comparison.json) ·
[Plasma control measurements](/home/goose/.cache/tfp-riggs-normal-reload.DVJvanLa/plasma-retention-control.json)

### Install the verified regular rig locally

The regular build at `f5c854e` was compared with the installed
build in Riggs’ Room at 90° Bodycam and 120 FPS. The paired
replays used the fitted AR-23 Liberator with the resident Vertical
Grip and covered ordinary turns and strafes, sprint and recovery,
reload recovery with Animated Arms on and off, and a prone switch
to the equipped sidearm and back.

During carry, the candidate’s peak drawn wrist step was 0.17 mm.
With Animated Arms on, the support hand returned within 5 mm of its
starting carry pose 100 ms after reload compared with 261 ms on the
previous build. With Animated Arms off, the wrist stayed within
2 mm of its live grip target 25 ms after reload compared with
271 ms. During sprint, peak support elbow travel per draw fell
from 7.38 to 0.10 mm. Peak camera travel on the prone return was
27.13 mm in the candidate and 26.90 mm in the control, sampled
across 11.31 and 8.79 ms respectively.

The ordinary HellForge profile restarted at the ship with the
candidate DLL `9e00d3e0a9ec8f15c366b2c15b8706b2fa33b8c88db34b4531e72b68cf1853df`.
The previous DLL and both settings files were copied to the
rollback directory before replacement.

[Animated Arms on reload](/home/goose/.cache/tfp-riggs-regular-matrix.7yy1QkCt/reload-on-comparison.mp4) ·
[Animated Arms off reload](/home/goose/.cache/tfp-riggs-regular-matrix.7yy1QkCt/reload-off-repeat-comparison.mp4) ·
[Sprint comparison](/home/goose/.cache/tfp-riggs-regular-matrix.7yy1QkCt/sprint-on-comparison.mp4) ·
[Paired draw measurements](/home/goose/.cache/tfp-riggs-regular-matrix.7yy1QkCt/regular-matrix-measurements.json) ·
[Installed checksum receipt](/home/goose/.cache/tfp-riggs-regular-matrix.7yy1QkCt/promoted.sha256) ·
[Rollback checksum receipt](/home/goose/.cache/tfp-riggs-regular-matrix.7yy1QkCt/pre-install/sha256sums)

### Carry the displayed camera pace into a moving weapon draw

The first fitted Liberator draw after a prone swap moved the rendered
camera 27.1 mm. The surrounding draws moved about 14 mm. The latest
head-camera setter had applied one body update since the last draw,
and rig attachment advanced the body again. The draw used both
updates at once. A standing strafe showed the same pattern with a
69.2 mm step between draws normally about 35 mm apart.

The draw now measures the last two displayed head-camera positions.
When the first rig-attached draw advances by more than that pace
predicts and in the same direction, it takes the excess out of the
draw. The offset fades over 42 ms against subsequent evaluated
native poses. A pose ahead of the setter must agree with recent
camera movement. Each correction is temporary and restores the
evaluated camera record after the draw.

At 120 FPS in Riggs’ Room, the peak through the prone return dropped
from 27.1 to 15.9 mm per draw. The standing repeat peaks were 45.4 and
43.5 mm after the 69.2 mm control. The follow-up draws carried the
offset gradually. The stationary prone return used the existing
single-draw hold. This test used a verified Vertical Grip on the
Liberator and the already equipped sidearm.

[Prone swap footage](/home/goose/.cache/tfp-riggs-moving-draw-follow.tnlSuBxH/prone-camera-handoff.mp4) ·
[Standing swap footage](/home/goose/.cache/tfp-riggs-moving-draw-follow.tnlSuBxH/standing-camera-handoff.mp4) ·
[Per-draw measurements](/home/goose/.cache/tfp-riggs-moving-draw-follow.tnlSuBxH/draw-pace-measurements.json)

### Match the handoff to the draw interval

At 60 FPS, the first fitted Liberator draw during a standing strafe
covered 137.8 mm, with surrounding steps of about 69.8 mm. The
initial 50 mm correction limit refused that step. The handoff now
accepts an offset consistent with the measured pace, bounded to
95 mm. It fades the offset over four recent draw intervals within
a 42–96 ms window. The follow-up draws can accept an evaluated
camera pose farther ahead of the setter when its direction and
distance agree with the observed body movement.

In matched 60 FPS Riggs’ Room captures, the prone return peak fell
from 52.8 to 32.4 mm. The standing return’s first step was 71.1 mm
and the peak across the next five draws was 90.1 mm. A standing
repeat peaked at 90.5 mm. In the scoped case, the return from the
sidearm peaked at 86.1 mm after a 137.6 mm control. The earlier
handoff from full aim to the sidearm still peaked at 112.9 mm.
Both scoped takes recorded entry and exit at the same minimum
field of view. The stationary prone return used a single temporary
draw hold.

The same DLL repeated the prone, standing, and scoped returns at
120 FPS. The prone peak was 15.7 mm after a 27.1 mm control. The
standing peak was 44.3 mm after a 69.2 mm control. The scoped return
peaked at 41.7 mm. Every temporary camera write was restored after
its draw in both frame-rate trials.

[Prone swap at 60 FPS](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/prone-60-handoff.mp4) ·
[Standing swap at 60 FPS](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/standing-60-handoff.mp4) ·
[Scoped swap at 60 FPS](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/scoped-swap-60-handoff.mp4) ·
[Per-draw measurements at 60 FPS](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/draw-60-measurements.json) ·
[Per-draw measurements at 120 FPS](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/adaptive120/draw-pace-measurements.json)

The regular HellForge profile loaded DLL
`9b6d7629b3f29fa05bcb7b3f3e29adbc3df1474dd405e430e8d1f63cab58e269`
and reached the ship. Both settings files matched their pre-install
copies. The previous DLL is backed up alongside them.

[Loader receipt](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/promoted-loader.log) ·
[Installed checksum receipt](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/promoted.sha256) ·
[Rollback checksum receipt](/home/goose/.cache/tfp-riggs-draw-60.fa4Xrun4/pre-install/sha256sums)

### Pace the sidearm attachment after a scoped swap

The 112.9 mm step in the sidearm direction came at the first
rig-attached draw, 719 ms after the scope closed. The last native
rig had been scoped, so its stored aim state still vetoed pacing.
The incoming rig now uses the current aim state and recent head
draws. Full aim and an active scope-to-head anchor both exclude a
draw from movement history. The draw still requires a verified rig
parent and consecutive eligible history before applying a correction.

Two fitted Liberator replays in Riggs’ Room at 60 FPS brought the
first sidearm step to 62.2 and 57.2 mm, with preceding steps of 58.8
and 54.1 mm. The peaks through the following five draws were 83.8
and 87.6 mm. The earlier build stepped 112.9 mm on the attach. The
minimum scope field of view was 88.46° in all three takes. The
unscoped standing swap stayed within 3 mm of the earlier build’s
peaks in both directions.

Holding aim through the sidearm draw let the sidearm re-enter aim
and used one temporary draw hold at that attachment. A stationary
scoped swap stepped 2.8 mm onto the sidearm and 1.0 mm back onto the
rifle. Each stationary attachment used one hold.

At 120 FPS the first sidearm step was 28.8 mm, after a preceding
27.2 mm step. The peak was 38.2 mm against the earlier build’s
57.3 mm. The fitted Liberator return peaked at 40.9 mm, versus
41.7 mm before the change. The minimum scope field of view differed
by 0.01°. Each temporary camera write was restored after the draw.
The camera regression test fails on the old build when scoped play
precedes the same head-camera transition.

[Sidearm attachment comparison](/home/goose/.cache/tfp-riggs-scoped-to-sidearm.65dmGus9/scope-to-sidearm-comparison.mp4) ·
[Draw measurements](/home/goose/.cache/tfp-riggs-scoped-to-sidearm.65dmGus9/scoped-sidearm-measurements.json)

Both trial sessions quit cleanly and restored the test files. The
prior ordinary session had produced a crash dump on quit before
either trial started. The regular HellForge profile then loaded DLL
`03ba83244acbf2a502091d9d0e0f8b89a18506dc99ac75bf0dbc4c42bb5836a9`
and reached the ship with both settings files matching their
pre-install copies.

[Loader receipt](/home/goose/.cache/tfp-riggs-scoped-to-sidearm.65dmGus9/promoted-loader.log) ·
[Installed checksums](/home/goose/.cache/tfp-riggs-scoped-to-sidearm.65dmGus9/promoted.sha256) ·
[Rollback checksums](/home/goose/.cache/tfp-riggs-scoped-to-sidearm.65dmGus9/pre-install/sha256sums)

### Trial the Adjudicator’s last step onto its fitted grip

At 120 FPS in Riggs’ Room, the installed build drew the fitted
Adjudicator’s wrist 41–44 mm from its settled carry pose on the first
draw after reload. The wrist took 175–201 ms to stay within 5 mm of
that pose for 110 ms. The fitted return already starts about 100 ms
before this flag edge. A saved grip path from that cue settled
sooner, with a larger gap on the flag edge. An ease-out path from
the same cue reduced the moving gap to 42.6 mm and the moving settle
time to 84 ms. Its standing and Animated Arms off gaps were still
63–65 mm.

The final trial guides the hip wrist from the last displayed chain
only after the reload clears, after a verified forward return and
with more than 25 mm still to travel. It uses the saved fitted grip
and the same endpoint speed limit. Across the three hip replays the
wrist settled in 101–109 ms. The flag-edge gaps were 47–48 mm.

The standing and Animated Arms off captures showed early wrist
steps of 27.9 and 25.6 mm respectively. They occurred about 92–94 ms
before the flag edge, during the captured reach that precedes the
new exit handoff. The previous build’s matched peaks were about
14 mm. The existing combined endpoint limit runs after the captured
reach yields. This trial remains on its experimental branch while
that earlier part of the return is investigated.

The same DLL brought the fitted Liberator within 5 mm of its
turning carry pose 8 ms after reload, after a 7.4 mm flag-edge gap.
The fitted Punisher Plasma stayed within 2 mm of its target for
298 of 299 reload draws. Its maximum gap was 2.11 mm and the
retained foregrip completed its 140 mm travel.

[Early saved path](/home/goose/.cache/tfp-riggs-adjudicator-hip-return.EaIROFrO/adjudicator-hip-return-measurements.json) ·
[Ease out from the return cue](/home/goose/.cache/tfp-riggs-adjudicator-hip-return.EaIROFrO/adjudicator-hip-return-easeout.json) ·
[Reload exit measurements](/home/goose/.cache/tfp-riggs-adjudicator-hip-return.EaIROFrO/adjudicator-hip-return-exit.json) ·
[Moving comparison](/home/goose/.cache/tfp-riggs-adjudicator-hip-return.EaIROFrO/adjudicator-hip-return-exit.mp4) ·
[Fitted Liberator and Plasma controls](/home/goose/.cache/tfp-riggs-adjudicator-hip-return.EaIROFrO/other-fitted-controls.json)

### Finish the regular hip reload from the last drawn arm

The captured reach checks the wrist and elbow travel calculated from
the proposed joint poses. If either endpoint would move too far, the
solver shortens that draw’s step. It uses the original grip target and
joint limits. A forward regrip that is already in motion can use the
elapsed time on the first draw after reload. The normal handoff starts
from the last arm pose drawn onto the same verified fitting.

The arm drive records whether the current reload used aim before it
chooses the return path. In a hip replay immediately after a scoped
reload, the old saved aim state had left a 101 mm support-wrist gap on
the flag edge. With the current reload choosing its own path, that gap
was 42.1 mm and the wrist settled in 93 ms.

The other fitted Adjudicator hip replays settled within 5 mm of carry
in 99–101 ms, compared with 175–201 ms in the installed controls.
Flag-edge gaps were 42–47 mm, compared with 41–44 mm in those controls.
The scoped return settled in 111 ms. The largest raw support-wrist
step in the hip cases was 18.0 mm. The earlier captured reach had
shown isolated steps of 25.6 and 27.9 mm. The measurements include
the actual draw intervals and the peaks scaled to 120 Hz.

The fitted Adjudicator could fire before the reload finished and
settled on the grip within 143 ms of cancellation. A fitted Liberator
turning strafe settled within 5 mm after 8 ms. The fitted Punisher
Plasma retained its grip within 2 mm for all 298 reload draws while
the foregrip travelled 140 mm.

[Adjudicator turning strafe comparison](/home/goose/.cache/tfp-riggs-actual-reload-step.xiyeU0kJ/adjudicator-regular-turning-comparison.mp4) ·
[Timing and fitted controls](/home/goose/.cache/tfp-riggs-actual-reload-step.xiyeU0kJ/measurement.json) ·
[Qualification checks](/home/goose/.cache/tfp-riggs-actual-reload-step.xiyeU0kJ/install-gate.json)

The locally installed regular DLL loaded with SHA-256
`545208900336e7227590cd08d6784ad2d4c79290c594d04f62ab76237750a8e5`.
The normal harness reached the ship and matched both installed settings
files against their pre-install copies.

[Loader receipt](/home/goose/.cache/tfp-riggs-actual-reload-step.xiyeU0kJ/promoted-loader.log) ·
[Installed checksums](/home/goose/.cache/tfp-riggs-actual-reload-step.xiyeU0kJ/promoted.sha256) ·
[Rollback checksums](/home/goose/.cache/tfp-riggs-actual-reload-step.xiyeU0kJ/pre-install/sha256sums)

### Verify the 0.7.1 release bundle with reload recovery

Source `0773804` pairs the new reload return with NEST 0.8.3-tfp.4 and
DBF-MCM 0.1.74-hellforge.4. HellForge’s Add Mods imported the three
extracted manifests into an empty installation. The runtime loaded all
three DLLs at their packaged SHA-256 checksums and displayed 0.7.1 in
the True First Person log. The final archive has the same bytes as the
ZIP used for the clean installation and in-game replay.

In Riggs’ Room, the fitted Liberator held both grips through 353 default
carry samples while turning and strafing. After a tactical reload, the
support wrist reached its fitted hold in 116 ms and the first follow-up
shot left it 0.02 mm from that target. With aim held during an empty
reload, the support hand seated 953 ms before the reload flag cleared.
The wrist was within 0.10 mm of the fitted target on the follow-up shot.

The scope swap returned from 45° to 80° without a gap in the sampled
first-person draws. The replay verified the view toggle, F10 settings,
and the Page Up placement editor on the equipped Liberator. The test
quit cleanly, restored the original mods and settings, and returned
the original profile to the ship.

[0.7.1 release ZIP](/home/goose/Projects/HellForge/Backports/true-first-person/work/release/True-First-Person-0.7.1-HellForge-25480438.zip) ·
[Clean-install and gameplay measurements](/home/goose/.cache/tfp-release-071-reload.BpJOgBgK/release-proof.json) ·
[Empty reload footage](/home/goose/.cache/tfp-release-071-reload.BpJOgBgK/release-held-reload.mp4) ·
[Settings and placement editor footage](/home/goose/.cache/tfp-release-071-reload.BpJOgBgK/release-menus.mp4)

### Replay aim changes around the fitted Liberator's empty reload

Riggs' Room loaded the packaged 0.7.1 DLL at SHA-256
`7b33b6cbbf0ebf6a19b7b6ea8e589cd6ed1f7e772995bf229b4b28be1c106577`.

The fitted Liberator began both 60 FPS replays with an empty chamber
and magazine. One replay released the 45° scope during reload. The
other began at the hip. In both replays the late aim press left the
camera at hip FOV. A fresh aim input after the reload returned the
camera to 45° for the first shot.

The draw trace had no frame gaps between reload and the next shot.
On those shots, the support wrist was 0.042 mm and 0.032 mm from its
measured grip. The trigger wrist traveled 340 mm during the bolt
action in both replays.

[Gameplay footage](/home/goose/.cache/tfp-liberator-aim-reentry.hNXS7Nah/liberator-reload-return-to-scope.mp4) ·
[Draw and grip measurements](/home/goose/.cache/tfp-liberator-aim-reentry.hNXS7Nah/mixed-reload-proof.json)

### Keep the moving sidearm draw continuous after a reload interruption

Riggs' Room interrupted the fitted Liberator with a sidearm swap.
The tactical take left a chambered round and an empty magazine well.
The empty take left 44 rounds in the fitted magazine and the chamber
empty. In both, turning and strafing continued as the Liberator came
back. The game then resumed the appropriate reload phase.

On the packaged 0.7.1 build, the draw to the sidearm advanced one
frame by 93.66 mm in the tactical take and 95.23 mm in the empty take.
The regular camera setter advanced about 50 mm on those transitions.
The drawn camera can see two body updates on the attachment frame,
and a short render interval can follow a body update that already
covered a full step.

The draw-entry hold now allows up to two recent steps of extra
forward travel within its existing 95 mm limit. The follow-through
uses the longer of the current draw interval and the last head-draw
interval to qualify the body step. The mode, direction, ownership,
and absolute-distance checks still apply.

In the matched 60 FPS replay with the local fix, the largest sidearm
view step fell to 74.44 mm and 74.74 mm. Neither swap lost a draw or
changed the 80° hip field of view. Both resumed reloads fired a
follow-up shot with the support wrist within 0.14 mm of the grip.
The camera fixture also exercises the faster attachment step and
short follow-up draw. Its five failing assertions on the prior
implementation pass with the fix.

[Half-speed comparison](/home/goose/.cache/tfp-regular-reload-swap-retake.ySC2Xa48/liberator-reload-swap-pacing.mp4) ·
[Paired camera measurements](/home/goose/.cache/tfp-regular-reload-swap-retake.ySC2Xa48/swap-entry-comparison.json) ·
[Reload and grip measurements](/home/goose/.cache/tfp-regular-reload-swap-retake.ySC2Xa48/regular-reload-swap-proof.json)

### Replay the interrupted reload swaps at 120 FPS

Riggs’ Room replayed the same movements with the staged 0.7.1 DLL
and the local camera fix from `5b5a222`. Both runs used the fitted
Liberator and matched the tactical and empty reload interruption
phases. The game draw trace had median intervals of 8.42–8.44 ms.
The comparison footage was recorded at 60 FPS.

| Peak camera travel per draw | Staged 0.7.1 | Local camera fix |
| --- | ---: | ---: |
| Tactical reload to sidearm | 32.90 mm | 33.03 mm |
| Empty reload to sidearm | 33.10 mm | 33.10 mm |
| Tactical return to Liberator | 34.74 mm | 34.78 mm |
| Empty return to Liberator | 34.42 mm | 34.76 mm |

The local fix’s peak differed from the staged build by at most
0.35 mm across these four windows. All four reloads resumed, both
builds held 80° through both swaps, and each follow-up shot fired.
The camera trace had consecutive draws and the support wrist was
within 0.30 mm of the fitted grip on every follow-up shot. Together
with the 60 FPS comparison, the measurements show lower peaks
at 60 FPS and comparable camera pacing at 120 FPS.

[Paired camera measurements](/home/goose/.cache/tfp-reload-swap-120-candidate.CLFdM8TA/swap-entry-comparison.json) ·
[Draw cadence](/home/goose/.cache/tfp-reload-swap-120-candidate.CLFdM8TA/120-draw-cadence.json) ·
[Half-speed comparison](/home/goose/.cache/tfp-reload-swap-120-candidate.CLFdM8TA/liberator-reload-swap-pacing.mp4)

### Qualify the 0.7.1 camera-fix ZIP

HellForge's installer accepted all three manifests from
`True-First-Person-0.7.1-HellForge-25480438-Camera-RC.zip` into an
empty mods folder. All 53 installed files matched the archived
contents. On a fresh start, the game loaded the packaged True First
Person, NEST, and DBF-MCM DLLs at their recorded SHA-256 checksums.

At 60 FPS in Riggs' Room, the Liberator with the Vertical Grip held
both grips across 352 default-carry draws while turning and strafing.
The support wrist seated 116 ms after the tactical reload ended and
was 0.022 mm from the fitted grip on the follow-up shot. In the empty
reload with aim held, the support hand seated 952 ms before the
reload ended and the follow-up shot left it 0.066 mm from the grip.
The scoped sidearm swap returned from 45° to 80° without a missed
draw. The view toggle, F10 settings and Page Up placement editor
worked on the fitted Liberator. The test quit cleanly and restored
the original mods, settings, and profile to the ship.

[Qualified camera-fix ZIP](/home/goose/Projects/HellForge/Backports/true-first-person/work/release/True-First-Person-0.7.1-HellForge-25480438-Camera-RC.zip) ·
[Clean-install and in-game receipt](/home/goose/.cache/tfp-release-071-camera.Eqcl5Z9I/release-proof.json) ·
[Settings screenshot](/home/goose/.cache/tfp-release-071-camera.Eqcl5Z9I/clean-settings.jpg) ·
[Placement editor screenshot](/home/goose/.cache/tfp-release-071-camera.Eqcl5Z9I/clean-editor.jpg)

### Check the fitted Punisher Plasma through a reload interruption

The 0.7.1 camera-fix preview ran in Riggs' Room at 120 FPS with the
Punisher Plasma and Vertical Grip. In the uninterrupted control,
the support hand followed 140 mm of foregrip travel. All 298 reload
draws had a fitted target and the peak wrist error was 2.34 mm.

Turning and strafing continued as the Plasma returned from a swap
to the equipped sidearm. Three replays interrupted the reload,
including one in the pump phase after 140 mm of foregrip travel.
The ammo check showed zero rounds after each interrupted swap.
All three reloaded to ten rounds and fired a follow-up shot.
Every reload draw in those replays had a fitted target. The wrist
stayed within 2.85 mm of it during pump travel and within 0.05 mm
at the shot.

| Return to the fitted Plasma | First wrist distance to grip | Time to stay within 2 mm |
| --- | ---: | ---: |
| Ordinary sidearm swap | 61.56 mm | 235 ms |
| After the magazine came out | 61.59 mm | 230 ms |
| Just before the pump moved | 61.92 mm | 234 ms |
| During the pump phase | 61.78 mm | 234 ms |

Each swap held 80° FOV with consecutive draws. The test left the
regular rig's draw animation in place. An attempted mid-pump
take never started a reload after repeated reload tests.
A fresh spawn with the same fitting supplied ammo for
the mid-pump measurement above.

[Mid-pump footage](/home/goose/.cache/tfp-plasma-reload-swap.VTVOPZ3w/plasma-pump-active-retake.mp4) ·
[Ordinary swap footage](/home/goose/.cache/tfp-plasma-reload-swap.VTVOPZ3w/plasma-ordinary-swap.mp4) ·
[Camera, grip, and ammo measurements](/home/goose/.cache/tfp-plasma-reload-swap.VTVOPZ3w/plasma-proof.json)

### Inspect the cloth flash during the Plasma draw

The 120 FPS camera trace continued while the weapon lowered and
the incoming rig attached. Between the last outgoing rig write and
the first incoming write, the ordinary swap had 43 intervening
camera draws to the sidearm and 55 back to the fitted Plasma.
The pump interruption had the same counts. These intervals describe
rig writes. The video shows the weapons lowering and rising across
that handoff.

The aligned video frames show dark cloth or armor crossing the
lower view during the return. The ordinary swap showed four
obstructed frames in two bursts. The interrupted reload showed one
obstructed frame at the timing of the later burst. This is distinct
from the support hand's regrip after the weapon comes back into view.

A second ordinary swap used the same 0.7.1 camera-fix DLL and
the existing `head_draw_hide.txt` experiment. The render preparation
hid all 29 visible tracked armor meshes on the first head-camera
draw. The immediate draw check reported zero visible and zero
refused among the watched meshes. The recording still showed three
obstructed frames in two bursts. The two swaps both took 235 ms
to settle the support hand on return, with 80° FOV and consecutive
camera draws.

The experiment leaves the obstructing mesh unidentified. Mesh
ownership evidence at the flash is needed before extending the
draw-time armor mask to ordinary swaps.

[Quarter-speed comparison](/home/goose/.cache/tfp-regular-swap-visibility.4JXTaqHO/plasma-return-visibility.mp4) ·
[Video and rig timeline](/home/goose/.cache/tfp-regular-swap-visibility.4JXTaqHO/visibility-timeline.json) ·
[Render preparation and draw trace](/home/goose/.cache/tfp-regular-swap-hide.Z6ZL4QVi/plasma-ordinary-swap-trace.log)

### Isolate the rig sleeves during the Plasma swap

The same 0.7.1 DLL ran repeated sidearm-to-Plasma returns at 120 FPS
in Riggs' Room. An isolated profile let the harness use the engine's
whole-unit visibility setter on the local appearance units named
by the live slot trace. The starting position and swap inputs were
matched. Each take had 55 camera draws between the last sidearm
rig write and the first Plasma rig write.

| Local appearance units hidden during the test | Obstructed video frames on return | Timing |
| --- | ---: | --- |
| Control | 3 | Both bursts |
| Cape | 7 | Both bursts |
| Cape set visible again | 5 | Both bursts |
| Hip and leg pieces | 2 | Later burst |
| Hip pieces | 2 | Later burst |
| Base first-person rig | 3 | Both bursts |
| Four rig-linked sleeve units in slots 6 and 7 | 0 | Clear view through the handoff |

The cape's pass bits changed during the swap even after the
whole-unit call. The cape take therefore leaves open whether
it contributed to specific frames. The fact that suppressing
the four sleeves cleared both bursts in one matched take makes
them the first units to test in a handoff-only fix. The left
and right sleeves were hidden together, so their individual
contributions remain unknown. Whole-unit hiding affected the
ordinary visible arms, too. A narrower trial needs to preserve
the incoming gun and sleeves and restore the camera pass at rig
attachment.

[Quarter-speed control and sleeve comparison](/home/goose/.cache/tfp-plasma-cape-isolation.eoNTRB1L/plasma-sleeve-isolation.mp4) ·
[Per-frame visibility measurements](/home/goose/.cache/tfp-plasma-cape-isolation.eoNTRB1L/visibility-timeline.json) ·
[Live sleeve identities](/home/goose/.cache/tfp-plasma-cape-isolation.eoNTRB1L/plasma-arms-hidden-visibility.json)

### Hide the reparented sleeves only for the swap draw

A frame-by-frame read of the four live sleeve units showed what the
armor watch missed. All four moved from the first-person rig to the
local body with the camera passes enabled while changing weapons.
They linked back to the rig when the incoming gun attached. The
rig-only predicate in the initial experiment therefore made no
writes, and the flash still appeared.

The `swap_sleeves_test.txt` experiment now qualifies the live
appearance slots against the held local player's body and rig. It
takes only the camera bit of the sleeves for the verified
head-camera swap draw. Restoration checks the same generation,
mesh location, and recorded mask. The harness fixture covers the
reparent to the body, return to the rig, a shared slot, a foreign
parent, and a pass changed by the game during the draw.

Two ordinary turning swaps and one interrupted pump reload at
120 FPS showed no sleeve flash on the fitted Plasma's return.
The final log counted 6,840 temporary mask rows across the session
and the same number restored. Every replay held 80° FOV with
consecutive camera draws. All three follow-up shots fired and the
support wrist was within 0.19 mm of the fitted grip. The two
ordinary regrips settled in 235 and 260 ms. In the third take,
the foregrip traveled 140 mm before the swap interrupted the
reload. The support grip settled 227 ms after the Plasma drew,
and the game completed the resumed reload. The side-by-side
footage shows the sleeves visible on the incoming draw.

[Quarter-speed comparison](/home/goose/.cache/tfp-plasma-sleeve-handoff.eJUx2SL7/plasma-sleeve-handoff-comparison.mp4) ·
[Scoped mask and gameplay measurements](/home/goose/.cache/tfp-plasma-sleeve-handoff.eJUx2SL7/scoped-mask-proof.json) ·
[Live parenting witness](/home/goose/.cache/tfp-plasma-sleeve-draw.wHABKYSW/swap-live-layout-witness.json)

### Qualify the sleeve mask with both arm settings

At 120 FPS in Riggs' Room, the fitted Liberator ran an ordinary
hip swap, a tactical reload interrupted after the magazine came
out, and a swap from the 45° scope. Each route was run once with
Animated Arms on and once with it off. The 0.7.1 preview footage
shows the cloth obstruction during the same tactical swap.

All six replays cleared the obstruction and restored each
temporarily masked pass. The primary draw trace had no gaps.
Median draw intervals ranged from 8.41 to 8.45 ms. The scope
replays passed through the preview's 90° transition FOV
and ended at the configured 80° hip FOV. All six follow-up
shots fired with the support wrist within 0.43 mm of the
fitted target. Toggling first person off and on after the
replays produced no sleeve mask writes.

The development build enables the mask at startup. The preparation
hook still comes in after the primary draw hook when it is needed
only for swaps. The primary draw delays cleanup only when a sleeve
mask is pending. `swap_sleeves_off.txt` restores the previous
swap visibility for comparison, and per-draw mask logs require
the existing hand trace.

A fresh launch of DLL `623ac2cc643f5610ae6df8fde23cccc4de9f5c2cb141d533b7c1543f4b5f5688`
verified that the mask runs with both test markers absent. The hip
swap with Animated Arms on and the tactical and scope swaps with
it off showed no cloth obstruction. Every pass restored. The three
follow-up shots fired, the support wrist was within 0.30 mm of its
target, and the next first-person toggle recorded zero mask writes.

[Liberator tactical comparison](/home/goose/.cache/tfp-liberator-sleeve-handoff.V6pPUZ2P/liberator-sleeve-comparison.mp4) ·
[Six-replay measurements](/home/goose/.cache/tfp-liberator-sleeve-handoff.V6pPUZ2P/liberator-mask-proof.json) ·
[Frame visibility measurements](/home/goose/.cache/tfp-liberator-sleeve-handoff.V6pPUZ2P/visibility-timeline.json) ·
[Default-start gameplay measurements](/home/goose/.cache/tfp-liberator-sleeves-default.KS7Jmbl2/liberator-mask-proof.json) ·
[Installed DLL and test marker check](/home/goose/.cache/tfp-liberator-sleeves-default.KS7Jmbl2/runtime-marker-check.json)

### Keep the hip field of view on an unzoomed sidearm

The outgoing Liberator already eased from 45° to the 80° hip setting.
With aim held, the incoming pistol then requested the game's neutral
90° lens and the field-of-view lock treated it as magnification. In both
recordings, the camera spent about 445 ms within half a degree of 90°.
The lock now uses the configured hip lens when the game requests its
neutral lens under the game's zoom setting.

The fitted Liberator's 120 FPS scoped swaps with Animated Arms on and
off each stayed within 45–80° and reached within 0.5° of the hip lens in
350–352 ms. Ordinary scope release also stayed in that range. The hip
swap and interrupted tactical reload held 80°. The reload resumed from
one chambered round to 46 rounds, and all four follow-up shots fired.
Every temporary sleeve mask was cleared and the view toggle recorded
zero mask writes.

[Field-of-view measurements](/home/goose/.cache/tfp-liberator-swap-fov.KJUsfE1i/fov-proof.json) ·
[Scoped swap footage](/home/goose/.cache/tfp-liberator-swap-fov.KJUsfE1i/liberator-scoped-swap-comparison.mp4) ·
[Grip and reload measurements](/home/goose/.cache/tfp-liberator-swap-fov.KJUsfE1i/liberator-mask-proof.json)

### Check the fitted Punisher Plasma on 0.7.1 RC2

The DLL from the clean RC2 install ran at 120 FPS in Riggs' Room with
the Punisher Plasma and Vertical Grip. Two moving swaps interrupted a
reload after 140 mm of pump travel. Both left the weapon empty, resumed
the reload to ten rounds and fired a follow-up shot. With Animated Arms
on the wrist returned within 2 mm of the grip in 235 ms. With it off
this took 226 ms. Every reload draw had a fitted target.

The standing and prone swaps also fired after returning to the Plasma.
The prone regrip settled in 302 ms. Its camera moved at most 12.1 mm
between consecutive draws around the outgoing handoff and 13.6 mm
around the return. The five replays held 80°, drew consecutively and
fired with the support wrist within 0.20 mm of its fitted target. Each
temporary sleeve mask was restored.

The wide-FOV crouch is a separate visibility issue. At 120° FOV
and about 25° down, a dark silhouette rose beside the receiver.
Temporarily hiding the 11 camera mesh flags on the two left-leg
appearance units removed most of the silhouette. The right leg and
hips had much smaller effects. Restoring the flags brought back the
silhouette. The Discord screenshot leaves the original posture and
FOV open. This test confirms the source of the shape in Riggs' Room.

[Reload and swap measurements](/home/goose/.cache/tfp-rc2-plasma.DbsZ7w6t/rc2-plasma-proof.json) ·
[Animated Arms on and off](/home/goose/.cache/tfp-rc2-plasma.DbsZ7w6t/plasma-pump-comparison.mp4) ·
[Prone swap footage](/home/goose/.cache/tfp-rc2-plasma.DbsZ7w6t/plasma-prone-swap.mp4) ·
[Wide crouch comparison](/home/goose/.cache/tfp-rc2-plasma.DbsZ7w6t/crouch-visibility-comparison.png) ·
[Mesh visibility measurements](/home/goose/.cache/tfp-rc2-plasma.DbsZ7w6t/rc2-plasma-crouch-proof.json)

#### Measure how far the crouched knee enters the view

The same RC2 package and fitted Plasma ran a 17-pose sweep in Riggs'
Room. At each pose the camera captured the left leg visible, its
camera pass temporarily hidden, and the original flags restored.
The same 11 camera flags changed in each comparison.

When crouched and looking down about 25°, the largest changed
region was about 11,000 pixels at 100° and 120° FOV in the 1280×720
recording. At 120°, its upper edge reached row 520 beside the
support hand. At 80°, the changed region was 32 pixels at the
bottom edge. Standing at 120° and looking down by the same amount
produced no measurable change in the paired frames.

The same pass also shows much more of the leg when looking down
around 55°. Hiding the whole left leg during a crouch removes that
body view too. A separate recording held 120° FOV with a 20 cm
near clip confirmed by the runtime and still showed the knee beside
the rifle. A targeted fix should preserve the downward body view
through the pitch change.

[Matched field-of-view comparison](/home/goose/.cache/tfp-knee-view.Lfw1GFtB/plasma-crouch-fov-comparison.jpg) ·
[Pitch sweep and clip receipt](/home/goose/.cache/tfp-knee-view.Lfw1GFtB/wide-crouch-proof.json) ·
[20 cm near-clip frame](/home/goose/.cache/tfp-knee-view.Lfw1GFtB/clip-middle.jpg)

#### Test whether one mesh accounts for the crouched silhouette

RC2 ran at 120° FOV in Riggs' Room with the Punisher Plasma and
Vertical Grip. The camera captured the two left-leg appearance units
at −24.5° and −55.3° pitch. The harness tested each of the 11 mesh
flags individually, each layer together, and both layers together.
It read back the camera flags after every change and restored them
between comparisons.

At −24.5°, hiding the largest individual contributor changed a
2,096-pixel region, compared with 11,744 pixels when both layers
were hidden. The individual mask left the top of the knee visible
beside the rifle and opened a hole lower in the leg. At −55.3°, the
same mask exposed a gap beneath the armor. The combined mask removed
the intended body view. Leave the leg flags visible in the release
candidate.

The eye moved about 29 cm forward and 21 cm down as the crouched
pitch changed from −25° to −55°. The mesh bounds from the SDK stayed
identical across standing and crouched samples. They describe the
rest geometry and cannot locate the posed knee. Use the rendered
silhouette or the posed knee joint to evaluate a camera or pose
adjustment. Check the look-down body view and sight alignment in the
same capture.

[Single-mesh comparison](/home/goose/.cache/tfp-knee-mesh.jMUrl20V/leg-mesh-comparison.jpg) ·
[Mesh flag and pixel measurements](/home/goose/.cache/tfp-knee-mesh.jMUrl20V/leg-mesh-proof.json) ·
[Camera and mesh positions](/home/goose/.cache/tfp-knee-mesh.jMUrl20V/leg-geometry.json)

#### Separate the draw-time camera node from the rendered view

An isolated RC2-based probe used the fitted Punisher Plasma at 120°
FOV. It translated the evaluated camera node up or forward by up to
20 cm and right by 8 cm during the draw. Pairs from the same frame
confirmed the requested translations within 1.1 mm. During the
−25° crouch, the recorded knee edge stayed within four pixels of
its original screen row and the barrel moved at most two pixels.
These captures establish that the late node edit missed the render
view consumed by the scene.

The same run identified the left thigh, knee, and foot on the local
107-node diver body as nodes 17, 18, and 19 in the engine's one-based
index. Between −25° and −55° in the stationary crouch, the knee moved
1.2 mm in world space while the eye moved about 33 cm. This establishes
the posed knee as a reference for testing camera changes.

[Draw-time footage frames](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/paired/pitch--25-comparison.jpg) ·
[Same-frame camera and knee measurements](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/paired/camera-position-proof.json) ·
[Barrel position](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/paired/barrel-track.json) ·
[Posed thigh, knee, and foot](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/paired/knee-joint-proof.json)

#### Shift the camera before the scene evaluates it

A second probe forwarded the translation through the existing
camera setter on steady native hip frames, including frames where
the continuity filter had no correction. The camera helper suite
passed 839 checks, including the 6 cm shift at rest and the ordinary
eye in full aim. The visual sweep repeated the fitted Plasma at
120° FOV. Lifting the eye by up to 20 cm left the knee beside the
rifle. Moving the eye forward by 20 cm reduced the visible left-leg
region from about 12,500 to 336 pixels at −25°, and from about
36,200 to 1,264 pixels at −55°. It also visibly changed the rifle
framing and largely removed the look-down view of that leg.

Keep the existing camera placement for crouch. The measured thigh
and ankle positions give a pivot for an outward knee adjustment.
A 10° swivel around their axis moves the measured crouched knee
about 65 mm left and 13 mm down while holding the hip, foot and
both limb lengths fixed. These are geometry calculations. The body
pose, armor skinning and transitions still need in-game checks.

[Shallow crouch frames](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/native/pitch--25-comparison.jpg) ·
[Looking down frames](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/native/pitch--55-comparison.jpg) ·
[Camera and pixel measurements](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/native/camera-position-proof.json) ·
[Knee swivel calculation](/home/goose/.cache/tfp-crouch-eye.VhsHgFCj/native/crouch-knee-swivel.json)

#### Render the posed knee with both appearance units

The headless RC2 harness applied the swivel in Riggs' Room using the
fitted Punisher Plasma at 120° FOV. It turned the thigh around the axis
through the hip and foot, kept the foot's world pose, and refreshed the
diver body and both verified left-leg appearance units. Each game
update began by restoring the two local transforms. All 2,484 writes
were restored. The stationary readbacks put the hip and foot within
0.13 mm of their original positions.

Refreshing the body alone moved the knee joint without a perceptible
change in the recorded leg. Refreshing both appearance units made the
swivel visible. At −25° pitch, a 15° swivel shifted the edge nearest
the rifle about 16 pixels left and moved the top of the knee down by
16–24 pixels. At −55°, the leg remained visible when looking down. The
recipe left camera and rifle placement under the regular controller.
The Lua wrapper is a harness probe for a native implementation.

[Shallow crouch swivel](/home/goose/.cache/tfp-knee-swivel.poEE0VF2/swivel--25-comparison.jpg) ·
[Look-down swivel](/home/goose/.cache/tfp-knee-swivel.poEE0VF2/swivel--55-comparison.jpg) ·
[Joint and pixel measurements](/home/goose/.cache/tfp-knee-swivel.poEE0VF2/swivel-proof.json) ·
[Diagnostic pose driver](/home/goose/.cache/tfp-knee-swivel.poEE0VF2/knee-swivel.lua)

#### Pan and strafe with a blended 15° swivel

The fitted Plasma repeated the same pan and crouched strafe with and
without the hip-to-foot swivel. The blend took about 151 ms to reach
15°. The hip and foot stayed within 0.19 mm of the live animation
positions across 569 adjusted draws. All 569 draws had a matching
restore. The two 291-draw movement windows had median spacing of
8.40 and 8.43 ms. The largest support wrist distance from its solved
grip target was 6.88 mm in baseline and 7.94 mm with the swivel.

Firing brought the fitted Plasma from ten rounds to nine. It then
reloaded to ten and fired back to nine. The diver had already gone
prone by reload start, so this verifies the weapon cycle and leaves
reload with the crouch pose engaged to qualify. The harness stood
the diver up before ending the trial. Use the fitted Liberator for
the next reload pass.

An earlier Gamescope capture exited in the NVIDIA driver. The
isolated run and restored profile were reconciled using the loader's
run ID and the original file hashes. The retry's recorded pictures
were recovered to MP4 after the standing check ended the recorder
before it wrote the timestamp sidecar.

[Crouched movement and weapon cycle](/home/goose/.cache/tfp-knee-motion.XUsUYzNy/swivel-strafe-reload.mp4) ·
[Movement and grip measurements](/home/goose/.cache/tfp-knee-motion.XUsUYzNy/motion-results.json) ·
[Ammunition readings](/home/goose/.cache/tfp-knee-motion.XUsUYzNy/swivel-ammo.json)

#### Verify the native C crouch adjustment on RC3

The C drive refreshes the posed body and its left-leg appearance
units before render preparation. At draw return it restores the
original thigh and foot locals that it still owns. The avatar and
rig prove the engine render world through their units. The player
snapshot's gameplay registry is a separate object.

The Liberator used its Vertical Grip and extended magazine in Riggs'
Room. At 120° FOV, the 15° adjustment cleared space between the knee
and the left forearm and kept the leg visible on the deeper look.
All 233 crouched-reload draws held 15°. The loaded count went from
46 to 43, returned to 46 including the chambered round, then fell to
44 on the follow-up burst. During the preceding crouched pan and
strafe the wrist stayed within 0.12 mm of its solved grip target in
225 sampled draws.

At 80° FOV the crouched pose stayed neutral. At 120° the pose eased
out in full aim, returned at the hip and eased out when standing.
The loader identified the same DLL packaged in RC3. Across the two
captures and the subsequent aim checks, 3,450 adjusted poses had
3,450 restorations and zero pose refusals.

[RC3 bundle](/home/goose/Projects/HellForge/Backports/true-first-person/work/release/True-First-Person-0.7.1-HellForge-25480438-RC3.zip) ·
[Liberator crouch and reload footage](/home/goose/.cache/tfp-crouch-c.zAA0cu2a/native-crouch-reload.mp4) ·
[Matched pose comparison](/home/goose/.cache/tfp-crouch-c.zAA0cu2a/native-crouch-comparison.jpg) ·
[Reload and grip measurements](/home/goose/.cache/tfp-crouch-c.zAA0cu2a/native-crouch-proof.json) ·
[Field-of-view and full-aim checks](/home/goose/.cache/tfp-crouch-c.zAA0cu2a/native-guards.json)

#### Compare standing carry placement on RC4

The fitted Liberator's rendered wrists stayed within 0.23 mm of their
previous position relative to the weapon socket during turns and strafes
in both Animated Arms modes. The weapon socket moved up to 12.02 mm
between sampled poses relative to the camera. Rotation of the native
placement node that carries the weapon and arms accounted for the
largest steps.

Replaying a 60 ms filter with a 0.8° correction limit reduced the larger
steps during straight strafes. With Animated Arms on, the worst
camera-relative socket step went from 12.02 mm to 12.22 mm across the
combined turns and strafes. The filter was dropped from the working
build.

An offline carry pose anchored to rest, with a 2.5° correction limit,
reduced the worst socket steps from 10.82 mm to 8.86 mm with Animated
Arms off and from 12.02 mm to 8.52 mm with Animated Arms on. Giving that
correction back in one update could move the socket up to 12.65 mm.
An anchored carry trial needs a verified handoff through aim, fire,
reload and weapon swaps before it can be considered for release.

[RC4 placement trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/rc4-native-placement.7RcdvJ2a/attributed-placement.json) ·
[Carry replay and handoff measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-rotation/anchor-comparison.log)

#### Measure room for a reload handoff

In two recorded fitted Liberator reloads, the flag and the first drawn
support-hand movement arrived on the same sampled update. The left
wrist had moved 14.03 mm with Animated Arms off and 4.15 mm with it on
by that update. On the following update it had moved about 61 mm in
both modes. The reload flag gives a carry controller no advance frame
to finish returning the placement to native.

Releasing the anchored correction at 196 different points in the RC4
carry recordings modeled up to 12.61 mm of added socket motion for an
instant release and 3.80 mm for a 167 ms fade. A fade of that length
can overlap native actions. It needs to affect the rendered assembly
only, with a separate check for the first muzzle flash and casing
after fire starts. The replay uses carry samples as its background
motion and establishes the size of the correction alone.

[Rendered reload timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/archive-timing.json) ·
[Carry release replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/release-replay.json)

#### Exercise render-only carry copies

The C prototype applies the same eased transform around the native
placement origin to copies of the rig, gun and attachment palettes.
The rig's view node keeps its original matrix. A new rig or weapon
starts with zero correction. The reload uses its current native pose
from the first update and releases the last carry correction over
167 ms. The test currently consumes complete palettes because the
engine's skin messages can cover different subsets of the nodes.

On 1,218 sampled draws from the fitted Liberator recordings, the C
output matched the modeled weapon socket to within 0.001 mm and kept
both wrists within 0.001 mm of their original offsets from the socket.
The currently equipped fitted Adjudicator exposed CPU render
palettes for the rig, receiver and all four attached units on each
of 36 coherent reads. This establishes where to obtain the full
native palettes. The live draw still needs a verified consumer for
the assembled copies and a check of the first shot after carry.

[C render replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/c-render-replay.json) ·
[Fitted Adjudicator palette inventory](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/render-graph-5fecab819f96a3e8.json)

#### Identify the native skinning upload

On build 25480438 the completed scene graph palettes at offsets
+0x18 and +0x30 feed the current and previous pose arguments of
the skinning upload at exe+0x512b80. The function selects the default
graph from the draw object or accepts an explicit graph. With the
default graph it also records the resulting buffer offset on the draw
object. Reusing the explicit graph path for a default draw would skip
that store. The prototype now prepares the two palette copies with the
corrections from their respective draws and rejects missing or changed
graph topology before it publishes a pair.

Read-only registration snapshots identified the fitted Adjudicator
rig in the default upload list and the receiver and one attachment
in the explicit graph list. Three attached units had assembled CPU
palettes without a match in those lists during the stationary capture.
Their draw path needs attribution before the visual correction can be
applied to the whole assembly. The upload instructions match the
running build byte for byte. The running mod has no upload hook for
this trial.

[Upload instruction checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/byte-witness.json) ·
[Passive skinning registrations](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/registered-5fecab819f96a3e8.json)

#### Trace the fitted weapon's rigid draw objects

Forty coherent reads on RC4 found native draw objects for the
Adjudicator's rig, receiver and four attachments. Both graph fields
on each object referenced the corresponding CPU render graph. The
three attachments missing from the skinning lists had four draw
objects apiece with null skin bindings. The verified skinning upload
returns before reading any matrices from those objects. Their draw
objects keep a graph and node index for the rigid geometry. Carry
correction needs to reach the rigid transform consumer as well as
the skinning upload or those parts can move away from the receiver.

The graph update at exe+0x1e86fc passes the current palette to the
instance updater at exe+0x58e9e0. All three rigid attachments had
registrations there, with seven instance rows in total. Those rows
use the matrix column writer at exe+0x567d10. All 444 stable reads of
those rows matched their source graph node's position and rotation.
The instance updater runs during the graph update, before the
separate skinning upload. A carry trial needs both consumers to use
the same correction for the current frame and needs the skinning
upload to retain the appropriate correction for the previous frame.

[Adjudicator draw objects and verified instruction spans](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/rigid-attachments.json)

#### Prepare one carry pose for both render consumers

The prototype prepares the whole assembly before giving either
consumer a graph view. The instance notifier gets the current
corrected palette and the dirty bits for all nodes that carry owns.
This also covers the frame when the carry correction reaches
identity and the engine may have sent no update for a stationary
attachment. The skinning leaf reads the current and previous
palettes with their respective node counts. It chooses the current
bone array for previous-pose remapping when those counts differ.
The prototype rejects changed topology before either consumer
receives a view. Forty read-only snapshots of the fitted Adjudicator
found matching counts and distinct current and previous palettes
for all six graphs.

In a standalone fixture with the archived game instructions, both
branches of the native instance notifier used the corrected matrix
and skipped the protected view node. The matrix-column branch also
updated the instance bounds. The exact skinning leaf uploaded
different current and previous poses, and its default call recorded
the upload offset. An explicit graph argument skipped that store.
The instructions matched the running game. The fixture only invokes
local copies of the native functions.

[Live palette history shape](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/history-shape.json) ·
[Native renderer fixture](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/native-view-replay.log) ·
[Verified instruction spans](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/native-view-instructions.json)

#### Measure the overlap between graph updates and skinning

The render queue return sets scene +0x494. The skinning scheduler
claims that same bit at pool +0x17c, clears it, and starts worker
uploads. Both queue-return sites and the scheduler matched the
running game instructions. The ready bit allows work to start. It
does not give the scheduler exclusive access to the palettes.

On RC4, read-only sampling covered 551 scene frames with the fitted
Adjudicator. Eight sampled frames had started allocating upload
space while the receiver still held an intermediate current
palette. Its current matrix signature changed before upload
completion. Its previous matrix signature and its scene frame
number held across those changes. The upload counter is shared
across the scene, so this observation cannot identify which
submesh had already uploaded.

Reject the queue-return site as the sole place to publish the
corrected assembly. A scene frame number and stable native
addresses cannot prove that the consumer sees complete palettes.
The next binding needs to carry the correction with the producer's
draw generation or use an engine boundary that holds all of its
source palettes stable. This also protects the first fire and reload
poses when the native animation starts during carry release.

[Queue and skinning timeline](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/scene-ready-graph.tsv) ·
[Frame examples and live instruction checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/scene-ready-proof.json)

#### Follow the fitted weapon into the outgoing pool

RC4 passed the old world pool to the renderer in the command
posted by exe+0x108780. Read-only inspection of that command found
297 distinct pools with fitted Adjudicator graph updates. Every
tracked message in those captures was in the same kind-3 queue.
In 233 pools the receiver had a two-node update followed later by
a full 37-node update and all four attachment updates. The other
64 pools carried just the receiver's two-node update and the rig's
46-node update. The rig has 63 nodes. Those captures were taken
at rest, so they establish the route for that assembly and leave
movement, reload and other weapons to qualify.

The producer prototype builds private game-side graph views with
full world matrices and the native metadata. The archived full
producer at exe+0x4f1ff0 accepted all six views in a standalone
fixture and posted all 158 matrices as native type-2 messages.
The test checked every node index and matrix, the metadata and
the queue order. Both the camera node and the original game
world arrays kept their original values.

A live binding needs to work before the outgoing pool is released.
Both receiver writes need the correction, and the full graph
updates need to cover attachments absent from the sparse pools.
The live trace does not prove that the fitted assembly always
shares one queue during movement or a reload. The producer
prototype is still exercised offline.

[Outgoing pool measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/outgoing-graph-summary.json) ·
[Native full-graph producer replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/native-producer-replay.log) ·
[Verified producer instructions](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/native-producer-instructions.json)

#### Prepare existing and missing updates as one queue

The carry mask follows the rig's placement branch. In the captured
regular rig, its 46 nodes include the arms and weapon socket. The
view, camera eye, and their other branches stay outside the mask.
The planner checks the fitted graphs across the owned pool before
changing any queued matrices. It refuses a packet whose indices
do not fit its graph. It leaves unrelated packets and protected
nodes intact.

The offline replay used the exact node lists of the two captured
Adjudicator queue shapes. Each existing packet used the corrected
snapshot for its selected nodes, including both writes to the
receiver in the fuller pool. In the sparse pool the 46 rig nodes
were already present. The receiver needed 35 additional matrices
and the four attachments needed 58. The archived indexed writer
produced the five additional messages in a detached queue, before
the fixture updated and joined the original chain. The fuller pool
needed no additional messages.

The running indexed writer has a jump at its entry and its body
matches the archived instructions. A live binding needs to use
the existing original-call route if the skin hook is active. It
also needs to hold the native pool from planning through the join
and release. The fixture models that ownership and the live game
still needs to verify it through moving, firing, and reloading.

[Exact indexed queue replays and live byte checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/native-queue-plan-proof.json)

#### Apply one carry pose across the native worker queues

The pre-transfer probe found the fitted Adjudicator in 22 stable
generations of the game's current pool before the queue reader
advanced. Nine of those pools carried the rig in one worker queue
and the receiver and attachments in another. One captured split
had the rig in queue 14 and the weapon assembly in queue 15.
The pools observed after transfer in the earlier capture used a
single queue, so they did not expose this layout.

The bridge scans the entire held pool and gives every matching
message the same corrected graph snapshot. It allocates any
missing packets on detached lists. After all packets are ready,
it rechecks the pool generation, queue membership, and readers and
tails before updating the matrices and joining the lists. If a
second queue advances or the outgoing pool changes, the original
packets and links remain untouched. The caller must hold the pool
exclusively until the game takes it.

The offline fixture used the original indexed writer to replay the
sparse, full, and split pools through the bridge. The sparse pool
needed five additional packets. The full and split pools needed
none. Tests also exercised allocation failure before the join and
a pool generation change. The live build still needs the callback
that proves producer ownership on the current draw.

[Pre-transfer queue samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/producer-before-transfer.tsv) ·
[Native queue bridge replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-handoff/consumer/native-queue-bridge-replay.log)

#### Build the carry pool candidate

The Windows candidate attaches to the native world pool transfer
at exe+0x108780 with the launch marker `carry_pool_trial.txt`.
It starts before the engine posts the outgoing pool, checks the
game thread and active render manager, and requires matching
messages for the local rig and receiver. It uses the original
indexed writer when the existing skin hook is present. The
experiment logs the number of accepted and refused updates.

The first eligible hip frame establishes the camera-relative
carry angle. Subsequent frames cap the rotation correction at
2.5°. Aim, fire, reload, sprint and other supported actions
release the correction over 167 ms and keep using the current
native animation for the source pose. The producer includes the
verified rig branch, gun tree and directly linked appearance
pieces. The camera branch and game-side world matrices keep the
game's values.

The integrated host fixture uses recorded rig matrices and the
exact producer entry, with the rig and weapon in different
queues. It verifies that the receiver packet changes, the eye
packet keeps its native matrix, and the code issues no native
unit setter or update. The candidate is staged separately from
the running RC4. In-game qualification still needs the candidate
to show accepted updates through standing carry, strafing, aim
and reload, and to verify that fire still follows the displayed
weapon when carry releases.

#### Replay the compiled carry anchor

The exact C anchor replay used the fitted Liberator's recorded
camera and placement matrices for standing carry. Starting at
the beginning of the idle settle, the largest adjacent socket
step dropped from 10.82 to 9.39 mm with Animated Arms off and
from 12.02 to 9.97 mm with it on. Starting the anchor at six
points in the same idle settle put the candidate peaks between
9.30 and 9.39 mm off and 9.97 and 10.07 mm on.

The replay also initiated the release on 287 recorded carry
draws. It retained the prior correction on the first action
draw, contributed at most 3.83 mm to any adjacent socket step
and cleared the correction by 167 ms. The test feeds captured
carry poses through synthetic action boundaries. The actual
reload and regrip still need visual verification.

For the same world, rig, and weapon, a frame gap now sends one
identity update to the assembly before the new anchor takes
over. The regression reproduces a corrected receiver packet
remaining in the queue across the gap and verifies that the
reset restores its native matrices. A change of weapon discards
the old correction with the old binding.

[Exact carry replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-candidate-replay/gap-release-motion.json) ·
[Action boundary replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-candidate-replay/gap-release-action-interruptions.json)

#### Trace moving casing ejection with Animated Arms off

The RC4 fitted Liberator strafe capture measured gaps between the
queued casing origin and the drawn ejection port in both arm modes.
With Animated Arms off, the largest sampled gap was 137.17 mm at
the hip and 66.94 mm in full aim. With Animated Arms on, the largest
sampled gap at the hip was 59.15 mm in the matching burst sequence.
The queued origin tracked the weapon pose from before the render
placement advanced. The staged correction updates the origin of a
verified local ejection when the renderer drains the queue.

The C replay corrected four of the twelve recorded casings and
preserved eight whose origins already agreed with the port. The
staged DLL still needs the matching in-game comparison on both arm
settings. This staging receipt covered the BR-14 at the hip and the
AR-23 at the hip and in full aim.

[RC4 hip and aimed bursts](/home/goose/.cache/tfp-live-desync.MmHsDDDb/queue-analysis/renderer/alignment-trial/rc4-bursts-sENHU8/report.json) ·
[Casing replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-ads/replay.log)

#### Keep the carry anchor through secondary-world preparation

The game prepares two worlds through the same engine function.
Both calls reach the pool transfer at exe+0x108780 through
exe+0x31813e. The old trial entered the carry controller on both
calls. The secondary world's ownership check failed and cleared
the primary carry anchor before the next frame could use it.

The trial now accepts the call from render preparation and checks
the active primary world before touching the anchor. A read-only
check on build 25480438 matched the primary-world pointer to the
local body, first-person rig, and fitted receiver. The host test
inserts secondary-world calls after establishment and after a
corrected draw. The next primary draw keeps the anchor, and a
later frame gap still clears the retained receiver pose.

The same build's main-world update drains casing moves and emits
at exe+0x2f1df0. The scene update then runs the particle renderer
through its slot +0x148 at exe+0x1b12de, waits for its simulation
jobs and clears the emit list. The first-person rig update and
carry pool transfer follow this work. The native emitter samples
its local socket earlier in the frame than the carry correction,
so a cached transform from the preceding submission cannot make
the current shot use the current draw's port. The casing trial
still needs a standalone in-game comparison. A combined trial
needs proof that the first casing follows the shooter through the
carry release.

[Live build and call order checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/primary-carry/active-frame-order.log) ·
[Local world binding](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/primary-carry/active-world.log)

#### Keep the solved grip pose when submitting the carry assembly

In the moving Liberator control, the native support wrist came
within 17.18 mm of its planted position, then moved back to
91.20 mm away before settling. All 59 reload intervals came
from the scene workers. In the fitted-grip assistance captures,
the wrist stayed within 20 mm once it first returned to that
neighborhood in either Animated Arms mode. The measurements
are relative to the preceding planted wrist position.

The carry trial copied the rig and appearance units from their
native world matrices. The existing reach can prepare its grip
for the renderer while those matrices still hold the game's
pose. The outgoing pool now starts from the pose prepared during
that same primary render call. It applies the assembly rotation
to the solved wrist, the linked glove, and the verified sleeve
remounted from the body. Unmapped appearance bones and the
camera branch retain their own matrices.

The host fixture puts the rig and the appearance meshes in
different queues and verifies that the solved wrist and both
pieces reach the same pose after the rotation. It also exercises
a mismatched weapon binding and a protected camera node. The
current candidate still needs the moving reload and first-shot
checks in Riggs' Room.

[Rendered wrist return](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-prepared-skin/rendered-reload-contact.json)

#### Give native movement and melee the carry pose on the first draw

The carry trial now reads the native posture in the same snapshot
that proves the weapon and local rig. A crouch, slide, prone pose
or dive starts the action handoff even if the previous motion tick
still describes standing. The verified vault request can release an
existing correction over 167 ms while the same first-person rig and
weapon are present. A native firearm melee cue also releases the
correction, and a vault or melee pose already written for that draw
keeps the handoff active.

The host test runs all four postures with Animated Arms on and off.
It also verifies that vault entry retains the preceding correction
on its first draw, that the final release restores the native
receiver matrices, and that the carry anchor returns after the
native melee cue ends. The fitted-weapon swap fixture gives its
second receiver a grip parented to the diver's body but linked to
the receiver's matrices. The receiver and grip share the new
correction, and the previous receiver keeps its native pose.

The build 25480438 catalogue lists 148 attachment assets. All fit
the carry pool's per-graph node limit, with a maximum of 48 nodes.
Prior live traces give the Punisher, Scythe, Laser Cannon and
Recoilless Rifle distinct movement and reload witnesses. These
traces identify cases to repeat alongside the fitted Liberator in
the current build.

[Weapon and attachment coverage evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carry-native-actions/coverage.json)

#### Trace and qualify the fitted Adjudicator in full aim

The fitted BR-14 fired on the installed RC4 in Riggs' Room with
Animated Arms off and on. The observer matched 20 casing records
across four runs. The hip gap reached 137.08 mm with Animated
Arms off and 130.15 mm with it on. In full aim the peaks were
66.74 mm off and 66.63 mm on. The aim log and local caster
binding confirmed the first-person aim state and receiver.

Each of the eight aimed shots in the move-ordering pass had
its casing move immediately before the matching emit. The
renderer recorded the move's origin within 0.006 mm. The
trial now admits full aim on the same verified BR-14 casing
socket and still rechecks the aim state, weapon generation,
particle slot and adjacent emit at the drain. The C replay
aligned the eight displaced aimed events and preserved the
eight already on the port across the two passes.

RC4 stayed installed for the trace. The game focus returned
and both temporary arm settings were restored. The observer
had no verified video source for this session. The updated
casing trial still needs a live retake on the same rifle.

An earlier RC4 window recording shows the same fitted BR-14
ejecting while strafing with Animated Arms off. The matched
left-strafe shot had 135.16 mm between the render event's
origin and the ejection port. The casing is visible beside the
receiver about 0.6 seconds into the trimmed clip.

[Animated Arms off clip](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-ads/window-capture/rc4-casing-strafe-arms-off.mp4) ·
[Shot and video timestamps](/home/goose/.cache/tfp-live-desync.MmHsDDDb/queue-analysis/renderer/rc4-burst-video-sync/casing-video-sync.json)

#### Match the queued and emitted casing origins across arm modes

The paired RC4 controls match 24 casing events from the fitted
Liberator and Adjudicator. The sampled queue origin coincided with
the port at enqueue, and the renderer consumed that same origin
to within the trace's 0.01 mm resolution. By the renderer sample,
ten casings were more than 10 mm from the port. Each of those ten
lagged in the direction of travel. With Animated Arms off, the
largest gaps were 137.17 mm at the hip and 66.94 mm in full aim.
The casing trial addresses this shared path by updating the
verified local shot's origin at the renderer drain.

[Matched origin audit](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-arm-mode-origin-audit.json)

#### Verify the hip-fire queue on the fitted Adjudicator

Eight more RC4 hip-fire rounds exercised the same fitted BR-14.
With Animated Arms off, the gap reached 134.06 mm while moving
left and 136.09 mm while moving right. With it on, it reached
132.69 mm. Four shots originated on the port already. Each move
was immediately ahead of its own emit for particle 74596, at
queue slot 5 or 9. The recorded move positions agreed with the
renderer to within 0.008 mm.

The arm-drive suite replays all eight measured records using
their queue indices. It checks both outcomes and the full
output matrix. The four displaced moves acquire the port's
translation. The four on the port leave the output untouched.

[Initial hip-fire trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-ads/hip-provenance/report.json) ·
[Animated Arms off retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-ads/hip-provenance-retake/report.json)

#### Measure the first-shot cost at the rendered ejection port

An RC4 trace read the fitted BR-14's ejection port from its
rendered receiver palette and checked it alongside the local rig
during turns and strafes. The capture kept the same rifle,
attachments and ammunition in both Animated Arms modes.

The replay inserted a fire cue at 286 measured carry draws.
With the staged carry fade, the rendered port remained up to
14.41 mm from the native port on the first modeled shot. In
each arm mode, 35 of the 143 starting draws exceeded 10 mm.
Dropping the carry correction in one update added up to
14.41 mm of port movement. The fade limited its largest added
step to 4.41 mm and ended by 167 ms. The replay uses recorded
carry and a modeled cue. It excludes recoil and particle
simulation.

Keep the casing alignment trial separate for its live comparison.
The combined path needs the first emit to use the receiver pose
that is actually submitted for that draw, while the carry fade
preserves continuity through the native action.

[RC4 capture scope](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/rc4-br14-carry-port/scope.json) ·
[First-shot carry replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/rc4-br14-carry-port/first-shot-replay.json)

#### Qualify the fitted Liberator comparison before the next launch

The comparison runner pins the installed RC4 and staged casing
DLL hashes, checks both renderer fingerprints and reuses the
sealed RC4 Liberator control. The capture checks all four
mounted parts before firing, then records the matched hip and
full-aim strafes with both Animated Arms settings. The scorer
rebuilds the shot matches from the raw trace, checks the
renderer counters and reports video coverage for visual review.

The read-only preflight passed against the live RC4 process.
Its exact X11 client supplied 180 timestamped gameplay frames
at 1280 × 720. A synthetic retake rehearsed the scoring path
and exercised rejection of a wrong build, changed attachments,
unconfirmed counters, mismatched trace data and residual drift.
The temporary launch and RC4 restoration still need the live
comparison.

[Comparison preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/3bf1504/comparison/preflight.log) ·
[Sealed control measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/3bf1504/comparison/liberator-control.json) ·
[Gameplay capture](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/3bf1504/comparison/rc4-clean-source.mkv)

#### Add the fitted Adjudicator control to the same comparison

The runner also accepts the measured BR-14 control. It uses
two shots per burst for hip right, full aim left and full aim
right. The Liberator remains the default. Both profiles use
the same raw-trace verifier, with the expected socket and route
sequence taken from the selected rifle's control.

The current RC4 BR-14 matched the control's four mounted
parts, including the flashlight vertical grip. An archived
BR-14 spawn used a different grip and muzzle. The candidate
capture checks the observed fit before firing and reports a
mismatch if the newly launched profile has a different rifle.
Both profiles passed the synthetic scoring rehearsal. The
live casing correction and BR-14 fit after relaunch remain
to be verified.

[Adjudicator control](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/3bf1504/comparison/adjudicator-control.json) ·
[Live fitted rifle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/3bf1504/comparison/adjudicator-fit-preflight.json) ·
[Scoring rehearsal](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/3bf1504/comparison/cli-rehearsal.log)

#### Check the lifetime of the corrected casing pose

The running 25480438 renderer reads the move matrix in four
16-byte loads and copies it to the particle's owned record
before returning. The emit handler reads the translation from
that record. The verified move call supplies the queue matrix
in the third Windows x64 argument. The temporary corrected
matrix can therefore be consumed by this call.

The casing-only trial now checks the complete renderer copy
and return, the move call and its argument setup, and the
emit handler's position read. It reads the live entry
directly to detect an existing detour. A replay accepted the
captured instructions and rejected a change at each of the
104 checked bytes as well as unreadable sites. The Windows
candidate built successfully and still needs its isolated
in-game comparison.

[Native move snapshot](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-pose-lifetime/move.asm) ·
[Pose lifetime checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-pose-lifetime/guard.log)

#### Retest both fittings in one staged session

The casing comparison accepts a fresh RC4 session with the
verified loader digest and Riggs' Room state. The paired mode
starts with the Adjudicator while its launch fitting is available.
It records the Liberator next and uses the tested spawn recipe if
the current rifle differs from its RC4 control. The runner verifies
all four mounted parts before equipping a freshly spawned
Liberator. A failure on either rifle is recorded separately.

An in-place rehearsal on RC4 spawned the exact four-part
Liberator, drew it, and returned the original fitted Adjudicator
to the hand without firing. The unused test Liberator remained
in the room after the game refused its removal. A simulated
paired run restored RC4 after success, an attachment mismatch
and an exited trial process. The casing correction still needs
its filmed in-game trial.

[Current RC4 preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/20ec331/comparison/both-preflight.log) ·
[In-game fitting rehearsal](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/20ec331/comparison/fitted-liberator-rc4-rehearsal.json) ·
[Rollback rehearsal](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/20ec331/comparison/transaction-rehearsal.log)

#### Measure casing position and first visibility separately

The 24 matched RC4 events on the two fitted rifles were sampled
0.56 to 1.16 ms apart between the queued command and the renderer
event. The comparison now reports that interval for each burst
alongside the origin gap. It measures observation times and
does not measure the time from firing to enqueue.

For the filmed 135.16 mm left-strafe Adjudicator shot, the casing
first appears clearly in frame 248, about 22 ms after the
renderer event was sampled. The preceding frame was sampled
about 5 to 6 ms after the same event. Video presentation and
weapon occlusion can affect when a casing becomes visible.
The staged correction changes the origin and preserves the
game's event timing. A passive follow-up had zero casing events
and its game-window recording lost its surface before finishing.

[Timing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-palette-phase/timing-report.json) ·
[Matched video frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-palette-phase/visible/wide-moving.png)

#### Match the shot to the next rendered ejection port

The read-only witness brackets each decrement in the owned
Adjudicator's loaded rounds. It matches the same shot to its
queued casing, renderer event and next receiver palette. Six
RC4 shots each with Animated Arms on and off produced twelve
matches with the same mounting. Two shots per mode were
stationary and four were fired while strafing.

The renderer event was sampled within 1.81 ms of the ammo
decrement in every case. In the eight moving shots, the
event origin matched the previous receiver palette within
0.01 mm and missed the next drawn port by up to 50.13 mm.
The receiver port read at the renderer event was within
1.99 mm of the next palette. This places the observed mismatch
between the early shot origin and the rifle's next rendered
pose. The timing measures ammo and renderer state and excludes
the display's presentation time.

A focused replay used the production casing translation code
with the captured origins and ports. It corrected all eight
moving shots, preserved the four stationary shots and reduced
the maximum error against the measured palette from 50.13 mm
to 1.99 mm. The live comparison still needs to verify the
installed candidate and its visible results. The RC4 session
ended with 18 loaded rounds, six reserve magazines and the
temporary arm setting cleared.

[Matched twelve-shot comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-palette-phase/shot-witness-comparison.json) ·
[Casing replay against the rendered port](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-palette-phase/shot-replay.log)

#### Qualify the fitted Breaker's casing origin

The build 25480438 asset catalogue identifies 38 firearms with
one automatic casing node and no belt effect, plus 13 with
explicit ejection events and four with separate belt effects.
The authored data identifies the receiver and casing assets.
The renderer path still needs runtime proof for each route.

On RC4 the fitted SG-225 Breaker consumed four rounds and
produced four matching casing moves, each immediately before
its own emit. The first shot populated the previously empty
particle slot. The queue origin matched the previous rendered
port on all four. The gap to the next rendered port reached
49.20 mm in a right strafe, and the port read at the renderer
event was within 0.01 mm of the next palette.

The casing trial now accepts the verified SG-225 resource
and its unique ejector socket. Its regression replays the
four known queue indices and checks the resulting origin
against the measured next palette. It corrects the two
displaced shots, preserves the two already on the port and
keeps all four within 0.15 mm. The original Adjudicator was
returned to hand in the RC4 session. The expanded trial still
needs its in-game retake.

[Weapon casing asset audit](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-coverage/asset-audit.json) ·
[Breaker queue and rendered-port measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-coverage/breaker/alignment.json)

Two-shot hip and full-aim runs on RC4 matched all twelve rounds to
the fitted Breaker's own casing effect and next receiver palette.
The first hip casings started 136.5–136.9 mm from the port. The second
started 50.6–52.6 mm away after the player's strafe slowed under fire.
The full-aim offsets were 66.0–66.9 mm. Ejection followed the
ammunition edge within 1.3 ms, and the draw copy held each shell
another 1.6–2.6 ms later.

The new scene regression reuses the observed emitter in two
successive draws. It checks the distinct queue positions and the
renderer reusing its event list from index zero on the second draw.
Each shell moves to its own port and the surrounding record bytes
and emission velocity stay intact. The comparison restored the
original fitted Adjudicator and saved settings. The window recorder
had no mapped game surface for these passes.

[Breaker draw births](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/breaker-draw.ljiPvxbw/rc4/draw-report.json)

#### Follow the Punisher's pump-driven casing to the next draw

The SG-8 defines an explicit casing animation event. In two
RC4 passes the fitted Punisher spent eight rounds and the
observer caught seven casing renderer events. The four
fully observed queue pairs placed the owned casing move
immediately ahead of its matching emit, using the same
particle slot convention as the fitted Breaker.

All seven measured casing events appeared 499–502 ms after
the loaded shell count decreased. The origin coincided
with the live ejector at the renderer drain and matched
the previous palette. The next rendered receiver pose
moved the port by up to 54.64 mm. The existing correction
would classify these cases as aligned because the live
socket had yet to advance. A full-frame prediction using
the emitted horizontal and vertical velocity still missed
the next port by 38–42 mm in these samples.

Leave the Punisher's stock pump timing intact. Its origin
needs the receiver pose for the draw that presents the
shell, including the native pump motion. The first
stationary shot spent a round without a captured casing
record. The retake captured all four renderer events.
The original fitted Adjudicator was returned to hand
after both passes.

[Punisher ammo, casing and palette comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-coverage/punisher-comparison.json)

#### Recompose the Punisher casing using the submitted receiver root

The live renderer's ID and effect maps resolve the observed
Adjudicator, Breaker and Punisher casing IDs to their authored
effects and emitter records. All three records use the same
renderer group type. The emit path copies each origin into
the event vector. The scene dispatch passes that vector to
particle jobs, waits for them and clears it before the
receiver's later render preparation.

A further RC4 pass matched the Punisher's root matrices
and ejection port on four shots. At each emit, the native
receiver root still matched the previous palette. Reusing
that root left the origin up to 54.46 mm off. The new
palette was first sampled 3.39–4.07 ms after the renderer
event. Recomposing the previous port in the new root with
the production rigid-pose routines reduced the peak replay
error to 0.061 mm. The port's local position accounts for
the observed pump cycle once it follows the submitted root.

The pose can be calculated from the draw. A correction still
needs an individually identified particle submission after
the root is ready. The emitter matrix and early event vector
by themselves cannot revise that submitted casing.

[Live casing records](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-render-submission/particle-records.json) ·
[Matched receiver-root samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-render-submission/root-comparison.json) ·
[Native rigid-pose replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-render-submission/root-replay.log)

#### Track the individual shell in the draw buffer

Two moving passes with the fitted Punisher on RC4 resolved
the shell from the ejection event to its own simulation slot
and the separate copy consumed by the renderer. In the second
pass both draw copies received the new shell about 3.5 ms
after the ejection event. The first position change appeared
about 36.7 ms after the event. The shell moved 188 mm and
76 mm, respectively, on that first step. Those timings refer
to renderer data. They do not measure the first visible pixel.

The right and left strafe shots started 52.29 mm and 54.65 mm
from the receiver port carried by the next palette. An offline
replay applied that palette's translation to the new slot in
both buffers and brought each origin within 0.001 mm of the
port. The second shot used slot 1 while the previous shell
remained in slot 0. The replay preserved every byte outside
the new shell's three position components.

The type-0 group submits subtype 10 through the scene queue.
The render side takes ownership of that stage buffer and
rotates the copies. A live correction needs proof of exclusive
access before the pool transfers, with the new receiver matrix
and birth slot matched in that pool. The RC4 measurements
confirmed the draw buffer after transfer. The original fitted
Adjudicator was returned to hand after each test.

[Simulation slot comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-render-submission/shell-storage-comparison.json) ·
[Draw copy and origin replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-render-submission/shell-draw-comparison.json)

#### Align the pump casing before the simulation starts

Six further moving SG-8 shots on RC4 found the updated
weapon's native port 1.47–2.57 ms after the ejection event.
Each updated port matched the next applied receiver palette
within 0.001 mm and appeared 1.04–1.30 ms before the first
sample containing the new shell. The queued origin was
52.38–54.70 mm away. The engine's main-world scene update
waits for the pose work before calling the particle update.

The opt-in casing trial uses that particle update to replace
the position in the local Punisher's owned emit record. It
records the expected index and source position from the
adjacent move and emit in the verified drain. Before the
simulation consumes the record, it rechecks the weapon, view,
renderer, event identity and source position. Only the three
translation floats change. The event order and flags,
orientation, velocity, pump timing and earlier cases remain
as authored. The automatic casing route still corrects the
move for the fitted Liberator, Adjudicator and Breaker.

Host regression tests replay both strafe origins and check
the intended three floats and the surrounding records. They
also check a missing event, another particle, a mismatched
position, a disabled trial, a duplicate capture and a
different renderer. The Windows build is staged offline.
Riggs’ Room still needs a restarted comparison, including
Animated Arms on and off.

[Matched pre-spawn port measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-render-submission/pre-spawn-port-comparison.json)

#### Capture the RC4 comparison in both Animated Arms modes

The fitted SG-8 completed one stationary shot and one strafe
in each direction per arm setting in Riggs’ Room. The observer
matched the ownership and ammunition edge, the ejection
event, the shell slot in the simulation and drawn copies,
and the receiver port in the next palette. Across six
shots the pump dispatched after 498.9–501.1 ms, and the
draw copy received the shell 3.1–3.7 ms later. The largest
moving offset was 54.70 mm with Animated Arms off and
53.02 mm with them on. The user's fitted Adjudicator
and saved settings were restored after the control.

The comparison scorer requires a reproduced moving offset
in each control mode. It checks all candidate shots against
the drawn port and checks pump and draw-copy timings against
the matched control. Its rejection cases include the
original moving offset, a displaced stationary shell, changed
pump timing and delayed draw submission. The rollback runner
was rehearsed in a local fixture for success, score failure,
a game exit during capture, and a failure before startup.
The active RC4 profile passed the read-only checks. The
current window has no verified video source, so the RC4
comparison measures the draw buffer without video frames.

[RC4 comparison measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/aceee1b/comparison/control.40wTVCFm/control-score.json) ·
[Staged comparison runner](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/aceee1b/comparison/run.sh)

The restarted comparison loaded `aceee1b` and activated both
casing hooks. The fitted Punisher spent one round per test route
and queued each ejection at 499–501 ms. The hook refused all six
measured shots. The next receiver palette was as much as 55 mm
from the unchanged event origin. Both Punisher videos finished.
The draw observer saw the emitter but produced no draw samples.
The Adjudicator observer recorded one event in the first burst.
The hook acknowledged none, so the comparison stopped early.
The rollback confirmed RC4 and the three saved settings files.

The next candidate admits the same local receiver attached to
the player body during the handoff to the viewmodel. It requires
the original owner, scene and camera proof. It also keeps a
pending Punisher emit across an unrelated move of its pooled
emitter and reports which identity or position check refused a
paired event. A second matched emit still cancels the pending
correction. These changes need an in-game retake.

The restored RC4 session reproduced the same geometry with
the exact fitted Punisher. Its six native events followed
the ammunition edge by 498–502 ms. Moving event origins
missed the next receiver palette by up to 54.43 mm with
Animated Arms off and 55.21 mm with them on.

That session had an unallocated second particle stage. The
draw observer now accepts an empty stage, flushes its first useful
snapshot before firing, and still requires a birth position in
both the simulation and draw copy to score a shell. In the
restored session it found no birth match at the event origin.
The first increases in the sampled particle count arrived
271–506 ms after the event, 0.84–2.73 m from the event origin.
Those increases cannot time a shell's first appearance. The
comparison now saves the owned event timing and next receiver
palette separately, including failed trials, so those results
remain available when draw-copy scoring fails.

The same fitted Punisher then fired while stationary and
strafing in both views on RC4. The read-only observer matched
the same owned weapon unit and emitter in both views. Its
three third-person events followed the ammunition edge by
499.57–501.20 ms and its three first-person events by
499.33–499.69 ms. The pump delay is shared by both views.
The event measurement does not time the casing's appearance
on screen. The original fitted Adjudicator and first-person
view were restored.

In those six shots the event position was within 0.01 mm of
the previous receiver palette in both views. The next palette
was 44.87–51.73 mm from the event while strafing in third
person and 52.59–55.25 mm while strafing in first person.
The native receiver's port moved 1.44–2.57 ms after the event
and the palette matched it at 2.83–4.12 ms. These are sample
times for the receiver and event, independent of how long
the finished casing took to become visible. The correction
can preserve the pump timing while using the updated port.

The retake runner verifies video against the window belonging
to the trial process. A hidden RC4 window before restart can
still provide the reference traces from the sealed control.
If video is unavailable during the trial, the measurements
and the missing capture are recorded. The rifle scorer now
passes a failure back to the runner so rollback cannot make a
misaligned candidate look like a successful comparison.

The fitted Liberator spent six rounds in a separate RC4
control. Its casing events were sampled within 2.43 ms of
the ammunition edges. The moving event origins were within
0.01 mm of the preceding receiver palette and 134.30–136.94 mm
from the next one. With Animated Arms off, the native port
was still at the old position when the event first appeared.
It advanced by the next sample, about 0.6 ms later. With
Animated Arms on, the native port had already advanced when
the event first appeared. The first stationary round bound a
new emitter and lacked the earlier queue sample.

The candidate now records the owned automatic casing events
alongside the pump events and adjusts their origins after the
scene pose is available. The scene update accepts a short
burst only when each queue move and appended renderer event
has a distinct ordered position in its own buffer. Reused
records fail closed. The regression holds the Liberator's port
at the recorded old position through the drain, advances it
before the scene update, and checks that only the translations
of two matched events change. Timing, velocity, orientation and
other particles remain as authored. The new phase still needs
live retesting with the fitted weapons.

A read-only RC4 replay of the production planner accepted all four
moving Liberator events across both Animated Arms modes and placed
their proposed origins within 0.314 mm of the settled receiver palette.
It accepted three Punisher events with Animated Arms off and one moving
event with it on, with proposed origins within 0.328 mm. The other
Animated Arms on samples expired while the external process read the
renderer vector. The replay made no writes to the game.

On the Punisher, the draw counter can advance 0.2–0.4 ms before the
receiver palette is copied. The comparison uses the last sample in the
next draw within 20 ms of the event where the native port and drawn
receiver palette agree within 2 mm.

[Liberator planner replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/live-shadow.eOC0MlgM/result.json) ·
[Punisher planner replay with Animated Arms off](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/pump-shadow.WRmRctSA/result.json) ·
[Punisher planner replay with Animated Arms on](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/pump-shadow-retry.n9T9Ew3v/result.json)

#### Keep each pending casing with its renderer

The next Riggs’ Room trial recorded 12 Adjudicator and 12 Liberator
corrections with no refusals across both Animated Arms modes. The
external observer caught six events before and after their in-place
origin changes. The changes were 61–134 mm and brought those events
to the sampled ejector, with the same velocity. The strict rifle
comparison was incomplete because two recordings missed queue or
renderer samples. The window capture could not establish the first
visible shell position consistently.

All six scored Punisher shots hit the scene callback for a different
renderer and lost their pending corrections. The four moving shells
retained event origins 52.76–54.27 mm from the next drawn port. They
kept the stock pump timing, with events 496–501 ms after the reported
ammunition edge.

The revised hook keeps a fresh event queued for its owning renderer.
The existing 24 ms window still bounds the wait, and the matching
update must still prove the event and receiver before writing. A
regression case runs an unrelated update between queueing a Punisher
casing and reaching the owning renderer. RC4 was restored after the
trial. The revised build still needs a live comparison.

[Rifle renderer observations](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/retake.d7fY5uDq/rifle-renderer-followup.json) ·
[Punisher event and draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/retake.d7fY5uDq/punisher/event-report.json) ·
[Punisher comparison footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/retake.d7fY5uDq/punisher-strafe.mp4)

#### Confirm the gun is mounted before comparing the view

The Adjudicator trial entered camera kind 6 within a second of the
range's mission flag changing. The receiver briefly joined the native
rig, then returned to the body by the next diagnostic interval. The
camera stayed on the rig eye, and the equipped entity and four mounted
attachments matched the intended rifle. The receiver stayed on the
body throughout the two rifle recordings. Its port was 502–508 mm
below the camera in the hip strafe, compared with 150–151 mm in the
matched RC4 strafe. The logs recorded zero driven joints through the
affected candidate intervals before and during fire.

The earlier `aceee1b` trial showed the same sequence. In both trials
first person was requested roughly 1 second after the range changed
its mission flag and roughly 3 seconds before its loadout settled. In
three restored RC4 runs that entered after loadout settlement, the
receiver stayed on the rig through the initial carry. The two startup
sequences point to a range initialization window worth testing directly.

The next harness run waits for Riggs’ Room to finish the initial
loadout setup. Before each capture it requires two fresh diagnostics
confirming that the camera and the exact held receiver share the native
rig. If a rifle remains on the body, the harness can reseat it with one
ordinary slot cycle and verifies the same receiver and fittings before
trying again. The check rejects the archived candidate sequence and
accepts the archived RC4 sequence. The restored RC4 session also passed
the mount check. Whether the early room transition caused the detachment
still needs a controlled fresh-launch comparison.

[Camera-relative port measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/retake.d7fY5uDq/adjudicator-camera-relative-port.json)

#### Observe shell birth independently of the secondary particle stage

In the earlier trial, the first paired shell samples arrived 305–506 ms
after the event. Each new slot had already advanced by 9–15 horizontal
simulation steps. The next sampled steps had the same displacement and
back-projecting to the event origin at the measured 30 Hz cadence put
the simulated start 4.3–6.2 ms after the event. This reconstruction
estimates simulation timing. The first presented frame remains unmeasured.

Two fresh controls used the same fitted Punisher and emitter on the
restored RC4 session. The original two-stage collector reported 5,582
simulation read assertions across both modes. Sampling only the stage
that stores shell positions reduced that number to zero. The collector
can also retain a simulation sample when a paired draw read is unavailable.
The comparison still requires an owned new slot in the draw copy to pass.

The revised collector matched all six controlled rounds to their
simulation and draw births. The pump dispatched after 499.2–500.1 ms,
and the draw copy first held the shell 2.9–3.9 ms after dispatch. The
moving shell origins were 52.3–54.9 mm from the next port in the renderer
palette. One run missed a transient queue move. That shot still has
ammo, emitter, receiver palette and paired shell evidence, and the
strict comparison reports the missing queue observation. The launcher
could not provide a verified game-window surface for the control, so
the measurements do not establish the first visible frame. The
Adjudicator and the saved arm settings were restored after both controls.

[Earlier shell trajectory reconstruction](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/e48553f/comparison/retake.d7fY5uDq/punisher/draw-gap-trajectory.json) ·
[Live RC4 shell birth evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/control-shell-only.rIlqoDOL/birth-evidence.json)

#### Recover the capture and time the shell on screen

The running game reported focus in KWin and Wine while its X11 window
remained hidden. KWin's active-window capture came back blank. A normal
focus retake and a KWin minimize-and-restore left the window hidden to
the recorder. Refreshing the focused game's visibility in Wine restored
the same X11 surface at the same position and size. A three-second check
recorded 180 verified frames without restarting the game. The comparison
now attempts this refresh once when it has no verified X11 or headless
capture source. The helper requires the focused HellForge executable
and checks the placement before accepting the refresh.

The next fitted Punisher control recorded both arm settings on the same
RC4 session. In the right-strafe captures, the new shell reached the draw
buffer 3.7–4.2 ms after the pump event. The first visible fragments entered
the edge of the game frame at about 110 ms with Animated Arms off and
123 ms with it on. The shell was clearly visible at 144 and 156 ms.
By first visibility its last sampled draw position was 0.51–0.61 m from
birth. The two actual birth origins were both about 53 mm from the next
drawn port. These observations give the retest separate birth-position
and on-screen timing checks. RC4 and the original fitted Adjudicator
remained active after the control.

[Half-speed right-strafe recording](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/control-visible.Ev9RvtS2/punisher-ejection-half-speed.mp4) ·
[Matched visibility and draw times](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/control-visible.Ev9RvtS2/visibility-timing.json)

#### Locate the first-person casing origin relative to the lens

The camera witness now retains poses even when the weapon port lies
behind the camera. It confirms the same camera state and draw counter
across the read. The fitted Punisher fired six filmed control shots on
RC4. At dispatch their origins were 2–14 mm behind the native camera
and 234–254 mm below it. At the next drawn receiver pose the corrected
origins were still 20–33 mm behind the eye and 236–255 mm below it. Both
positions lie outside the view with the sampled 90° vertical field of
view. The sampled video shows where the shell enters after traveling
forward. The replay projects the shell center, so its frame-entry
estimate has a different threshold from the first visible fragment.

Applying the moved port translation to the early recorded trajectory
put the shell on its actual port at discharge. The first projected
center entered on the same sampled draw in both right-strafe cases.
The retest scores the birth's distance from the rendered port and
records first on-screen visibility separately. This control includes
all six queued moves, renderer events and paired shell births. Both
video receipts and the strict control result are sealed together.

[Camera-relative casing positions](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/control-camera.kf6CyeU2/camera-relative-ejection.json) ·
[Sealed filmed control](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/control-camera.kf6CyeU2/verified-control.sha256)

#### Match the drain and scene update to the same particle renderer

The running RC4 range registered 12 scene worlds. Ten had distinct
renderer objects using the same particle update method. For the main
world, the renderer used by the casing command drain was also the
renderer selected by the scene-update slot. The read-only probe
confirmed both pointers and the same update method at the actual
Punisher event in each arm setting. The two matched shells reached
the draw buffer 3.4 and 4.8 ms after their events. The scene slots and
emitter identity therefore give the revised hook an exact owner to
wait for. The hook's corrections still need to be exercised in the
restarted candidate.

The first one-direction rehearsal crossed the firing bay limit with
the inherited camera heading and interrupted automatic equipment
restore. Returning to the bay restored the exact Adjudicator. The
harness now centers and faces the firing lane even when reusing the
same fitted weapon, and can recenter after a short boundary excursion.
The centered two-mode rehearsal restored the same Adjudicator and
saved arm settings through its normal exit.

[Renderer ownership and matched shell samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/control-scene-owner-centered.SCT8wqst/scene-owner-proof.json)

#### Require the scene callback before enabling casing alignment

The verified ejection origin comes from the scene update. The old
startup path could activate only the drain hook when the scene hook
was refused. It then used the early receiver pose, which is the
stale position reproduced in the strafe controls.

Startup now checks both native sites and installs the scene hook
first. If either hook is unavailable, the trial leaves casings on
their stock path. A scene hook already installed when the drain is
refused stays passive and keeps the module in the session. The
fault-injection test covers missing pins and each of the two hook
refusals, successful startup and disabling first person.

The live RC4 renderer inventory found two dispatch tables across
twelve scene worlds. Ten worlds, including the firing area, shared
the two callback addresses used by the trial. Both slots were on
read-only pages. The existing writable dispatch-slot replacement
cannot attach there. Keep casing alignment opt-in while the code
hooks still require a restart for removal and the remaining weapon
retakes are pending.

[Read-only renderer dispatch inventory](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-startup.kosOc5t5/slot-protection.json)

#### Retest the owning renderer in Riggs’ Room

The restarted `a365165` build corrected all six scored Punisher emits.
The fitted shotgun fired stationary and in both strafe directions with
Animated Arms off and on. RC4 drew the moving shells 52.7–54.4 mm from
the next submitted port. The candidate drew every shell within 0.38 mm.
The pump delivered the emits 498.6–501.5 ms after the rounds were spent.
Each shell entered the draw copy 3.3–4.1 ms after its emit, in the same
range as RC4. The comparison matched the original event, the corrected
event and the new shell in simulation and in the draw copy.

The fitted Adjudicator logged 12 corrections across its hip and
full-aim bursts. All four sampled hip events agreed with the socket,
although the second shot in each hip burst was slower than the control.
Four full-aim snapshots still showed the queued origin about 65–66 mm
from the later socket. Those records caught only one stage of the event.
Two other full-aim shots showed the event change to the new socket about
1.1 ms after the initial sample. Use the paired draw and shell observer
for the next full-aim retake before attributing the remaining gap to the
renderer. The game window was unavailable to the recorder on this
launch, so the retake provides measured draw births for the Punisher
with visual confirmation still pending. The comparison put the fitted
Adjudicator back in hand before quitting the candidate. The next
HellForge launch verified the RC4 hash and the original saved settings.

[Punisher shell origins and timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.q7MlMXIk/punisher/comparison.json) ·
[Adjudicator qualification](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.q7MlMXIk/adjudicator/qualification.json)

#### Follow the Punisher casing when the pump overlaps a reload

In Riggs’ Room, the fitted Punisher's casing still entered the owning
renderer 499–500 ms after firing when a moving reload began during the
pump cycle. The reload flag was already active for 33–67 ms. With either
Animated Arms setting, the casing reached the draw copy 3.4–3.6 ms after
the emit and started 24–26 mm from the next drawn port. Reloading after
the pump gave a 53 mm gap. No matched emitter event appeared when the
reload began about 233 ms after firing.

The Punisher can now qualify for the opt-in correction during the
overlap. The active receiver and casing still have to pass the same
ownership and queue-order checks. The regression replays both observed
overlap events and checks that only the matched origin changes. It also
checks that the Adjudicator still refuses correction during a reload.
The Windows build still needs an in-game retake of this overlap.

The retake checks the same fitted parts, both arm settings, comparable
strafe speeds, the reload flag at emit, and the shell's first position in
simulation and in the draw copy. It checks both a shot whose pump
overlaps the reload and one whose pump finishes before reloading. The
earliest reload can still be scored as unobserved. The read-only preflight
verified the running RC4 and the staged build. Offline transaction checks
restored RC4 when the candidate passed and when the scorer rejected it.

[Fitted Punisher reload and casing evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/punisher-reload-ejection.mf6a3Vwr/rc4/reload-ejection.json)
· [Retake preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/punisher-reload-ejection.mf6a3Vwr/retake-preflight.log)
· [Comparison runner](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/run.sh)

#### Match the Adjudicator casing to the draw copy in full aim

The paired observer verifies the fitted BR-14's own casing effect,
scene renderer, ammunition edge and next receiver palette. It follows
each shot through the simulation and the first matching draw record.
The RC4 control covers right strafing at hip and both directions in full
aim with Animated Arms off and on. Six case births came from the queued
origin. In full aim they missed the next drawn port by 66.2–66.4 mm.
At hip they missed by 136.5–137.0 mm. The draw copy received them
1.6–1.9 ms after the emitter appeared.

In the right-strafe full-aim control, one early renderer snapshot
showed identical event and socket positions. The first draw copy still
showed the shell 66.4 mm from the port. That confirms the earlier
renderer-only witness cannot establish success. The retake waits for
Riggs’ Room to finish the loadout and checks the same four mounted parts
before firing.

The `a365165` retake matched all six shots with lateral speeds within
0.02 m/s of the control. All four full-aim shells arrived within
0.45 mm of the drawn port. Both hip shots were within 0.95 mm.
The hook logged six corrections and zero refusals for the scored shots.
The recorded draw lag moved by at most 0.55 ms. The first captured
renderer row still showed the old origin in both full-aim directions
with Animated Arms off, while the new simulation and draw records both
held the corrected origin. The run could not record the game window.

[BR-14 RC4 draw comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-draw.5h222WTc/rc4/draw-report.json) ·
[BR-14 matched candidate comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-draw.5h222WTc/comparison.json)

#### Qualify the fitted Liberator Penetrator's casing path

The fitted AR-23P's gameplay descriptor identifies the Penetrator.
Its cooked receiver comes from the Penetrator model, while the native
unit resource field used by the casing proof contains the Liberator
family identifier. Requiring that field to equal the gameplay
descriptor prevented the observer from binding. The corrected
observer matched the distinct IDs to the same owned receiver unit,
its unique `ejector_socket` at node 40 and the native scene renderer.
The mounted vertical grip, optic, magazine and muzzle parts matched
the fitted reference.

Six RC4 casing events matched an ammunition decrement and an adjacent
move. The ejection event followed the ammunition edge by 1.18–1.22 ms.
Moving origins were 92–136 mm off the next drawn port with Animated Arms
on and off. The stationary sample after the emitter was initialized
was within 0.43 mm. The test returned the fitted Adjudicator to hand and
restored the saved arm settings.

The casing correction now accepts the proven Penetrator descriptor and
Liberator receiver family pairing. Its regression rejects a mismatched
receiver and replays the measured 136 mm strafe through the production
scene path. This extends the automatic correction to one verified
variant. The other variants in the asset audit still need their runtime
receiver identities and ejection paths checked. The Punisher retest
build is still pinned independently.

[Fitted Penetrator casing and ownership evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-coverage/penetrator-family.R7SDAbr7/casing-qualification.json)

#### Film the AR-23 and AR-23P casing controls

The fitted Liberator and Penetrator each fired one hip strafe and two
full-aim strafes in each arm setting on RC4. The draw observer matched
all twelve ammunition edges to the owned emitter, shell simulation,
draw copy and next receiver palette. The two rifles share the verified
casing effect and node 40. The receiver proof still distinguishes the
Penetrator's cooked model and gameplay resource from the common
runtime receiver family.

The Liberator's two hip casings started 138.0 mm from the drawn port.
The Penetrator's started 136.8–137.9 mm away. Full-aim casings on the two
rifles were 66.2–66.5 mm off the port. The renderer observed their
events 1.17–1.80 ms after the ammunition edges and the draw copy held
each shell within another 2.0–3.7 ms. The recorded Liberator right
strafe with Animated Arms off showed the shell clearly beside the
rifle about 111 ms after the event. The draw copy and window recording
sample different stages of the same shot.

All four controls recorded the verified X11 game surface during the
shots. The original fitted Adjudicator and its arm settings were
restored after each rifle comparison. The dual-rifle runner keeps the
sealed RC4 controls and rolls back the exact staged build when either
comparison ends, even if the first rifle capture fails.

[Liberator draw births](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-draw.qdeO0PYr/rc4/draw-report.json) ·
[Penetrator draw births](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-draw.qdeO0PYr/penetrator/rc4/draw-report.json) ·
[Liberator casing footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-draw.qdeO0PYr/liberator-rc4-ejection.mp4)

#### Qualify the Pummeler's shared casing effect

The SMG-37 Defender's package could not be loaded by the HellForge
catalogue in this session. The SMG-72 Pummeler uses the same authored
casing effect. The fitted Pummeler mounted the reflex sight plus three
other verified parts and fired in Riggs’ Room on RC4.

All six shots matched the Pummeler's ammunition edge, its own casing
emitter, and the first simulation and draw records. On hip strafes the
drawn shell started 135.3–137.0 mm from the port. In full aim the gap was
66.2–66.8 mm. The shell reached the draw copy 1.9–2.5 ms after the emit.
The window recording showed a casing to the right of the receiver in
both arm settings. The original Adjudicator and saved settings were
restored.

The cooked Pummeler model has its own unique ejector at node 16, while
the live receiver reports the Defender family resource. The correction
now accepts that exact receiver and Pummeler gameplay descriptor pair.
The regression replays the six owned moves and scene emits against the
next palette. It also refuses the pairing with a Defender descriptor
or a mismatched receiver. The staged build needs an in-game retake.

[Pummeler draw births](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/pummeler-draw.1yGCQAPK/rc4/draw-report.json) ·
[Hip strafe footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/pummeler-draw.1yGCQAPK/pummeler-rc4-hip-ejection.mp4) ·
[Defender and Pummeler package results](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/defender-draw.IrUaIku1/alternate-packages.json)

#### Resolve automatic ejectors from the loaded weapon record

HellForge returned the owned projectile component for all 38 weapons
in the asset audit's automatic single-node group. Each live effect and
socket hash matched its cooked definition. The P-34 Breacher also
declares one automatic casing node, although the cooked receiver lacks
that node. The correction requires one matching node on the owned
receiver before arming it. An explicit ejection event, multiple sockets,
a belt effect, or ejection disabled on fire takes another path.

On RC4 the fitted Liberator Carbine emitted two rounds in each short
strafe burst. The observer matched all twelve shots to their owned moves,
emits, simulation records, first draw copies and next receiver palettes.
Hip ejection started 118–138 mm from the drawn port. Full-aim ejection
started 66–67 mm away. The particle in the live renderer map matched
the effect from the loaded Carbine record and the ejector on node 26.
Both arm settings were recorded, and the original Adjudicator and saved
settings were restored.

The opt-in trial can now use the authored automatic route for weapons
outside the existing set. It resolves the owned component on the game
tick and checks its fields again before writing a scene event. It
requires the owned queue move and emit, the same held receiver and view,
the correct renderer particle effect, and the current port. The known
weapon routes and the Punisher's pump transition keep their existing
binding. In the RC4 lookup timing sample, the resolver averaged
0.45–1.01 microseconds per call across nine batches. The scene
regression rejects changes to the effect, invalid particle-map links,
and absent or ambiguous ejector nodes. The new branch still needs a
restarted in-game retake.

[Live weapon component audit](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/authored-casing.2NgvKgf9/live-components.json) ·
[Carbine renderer binding](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/authored-casing.2NgvKgf9/carbine-renderer-proof.json) ·
[Carbine draw births](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carbine-draw.6bqbCMcQ/rc4/draw-report.json) ·
[Component lookup timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/authored-casing.2NgvKgf9/resolver-timing.json)

#### Bind the first automatic eject to the held receiver

Two newly fitted Liberator Carbines entered first person with their
casing slots empty. In each Animated Arms setting, the slot acquired
its particle during the first ammunition decrement. Both fresh
weapons drew the first casing 137 mm from the next port and their
second casing 119–121 mm away. The regular move and emit were present
on the first shot in both captures.

The live projectile manager showed that the Carbines, Liberator and
Penetrator all used particle ID 4036 in the same renderer. Across 34
captured automatic casing moves from these rifles and the Pummeler,
the queued origin was within 0.01 mm of the held receiver's earlier
port. The automatic trial now requires the move origin to match the port
observed on the game tick or still present at the drain within 1 mm.
The scene update still uses the current port for the correction.

The new regression rejects a nearby move with the same particle and
event when its origin differs from the held receiver. It also retains
the cold-slot and successive-shot checks. Both recordings restored the
original Adjudicator and saved settings. The new guard needs an in-game
retake on the candidate build.

The Carbine retake preflight verified the staged DLL and the sealed RC4
control. The offline transaction test restored RC4 after a passing
comparison, a failed score, and a failed capture.

[First-shot draw records](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carbine-cold-casing.o5iKeH9I/cold-report.json) ·
[Shared particle IDs](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carbine-cold-casing.o5iKeH9I/particle-slot-ownership.json) ·
[Queued origin against the previous port](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carbine-cold-casing.o5iKeH9I/queue-port-proximity.json) ·
[Carbine retake preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/carbine-cold-casing.o5iKeH9I/retake-preflight.log)

#### Track the Deadeye's authored ejection cue

The SG-8S Slugger and other pump variants attempted for this comparison
had no loadable package in the running session. The R-6 Deadeye loaded
with its mounted scope and let the trial measure a second delayed
ejection path in Riggs’ Room.

All six RC4 shots matched the Deadeye's ammunition edge, queued move,
owned renderer event and first draw copy. The lever cycle emitted each
casing 432–433 ms after the round was spent in either arm setting. The
first drawn casing was 49.6–51.5 mm from the port moving in either
direction and about 6.3 mm from it while stationary. The event reached
the draw copy 3.4–4.4 ms after emit. The queued origin matched the held
receiver's earlier port within 0.01 mm. The fitted Adjudicator and the
saved arm setting were restored after the comparison.

The opt-in authored route now accepts the exact animation cue observed
on the Deadeye. Thirteen live projectile records declared that cue with
one casing node and no belt effect. The scene correction still requires
the same held receiver, unique ejector, queued origin, particle effect
and matching renderer event. The first Deadeye fixture replays the
measured right-strafe sample and rejects any other cue. The Punisher
keeps its separate, previously measured reload
overlap. The Deadeye fix and the other weapons that declare the cue
still need in-game retakes on the candidate.

[Deadeye draw births](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-casing.EURw24gb/draw-report.json) ·
[Previous port and ejection state](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-casing.EURw24gb/origin-proof.json) ·
[Half-speed window recording](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-casing.EURw24gb/deadeye-rc4-ejection.mp4) ·
[Pump weapon package results](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/slugger-reload-casing.nKPS06KZ/package-options.json)

#### Keep the Deadeye casing aligned during the lever and reload overlap

The fitted Deadeye still emitted its fired casing about 433 ms after
the round was spent when a reload began during the lever cycle. In the
early-reload strafe, the reload flag had been set for 133–167 ms at
the emit. In both Animated Arms modes, the casing reached the draw
copy about 3.9 ms after emit and started about 53 mm from the next
visible port. Its queued origin matched the earlier held receiver.
The reload near the end of the lever cycle straddled the flag edge
between arm modes. The post-cycle control had no reload flag at emit.

The staged correction now accepts the fitted Deadeye's owned casing
during a reload when the live projectile record still declares the
verified lever cue. It retains the normal receiver, queue and renderer
checks. The regression changes the measured case position and preserves
its velocity. It rejects a Deadeye record without the cue and another
receiver with the same cue while reloading. The RC4 test restored the
fitted Adjudicator and saved settings. The reload correction still
needs a live retest.

[Deadeye reload overlap measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-reload-casing.gHcqjndm/reload-report.json) ·
[Reload overlap footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-reload-casing.gHcqjndm/deadeye-reload-overlap.mp4) ·
[Casing regression](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-reload-casing.gHcqjndm/test-current.log) ·
[Staged DLL receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-deadeye-reload-trial/072fb81/receipt.json) ·
[Read-only retake preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-reload-casing.gHcqjndm/retake-preflight.log) ·
[Rollback checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/deadeye-reload-casing.gHcqjndm/transaction-checks.log)

#### Retest the three ejection paths in one launch

The combined runner pins the 7de2632 DLL and the recorded RC4 controls
for the Carbine's first shots, the Punisher's reload overlap and the
Deadeye's lever cycle. It checks draw origins and timing in both arm
settings. Before each capture and after it returns, the runner checks
the candidate session, the original equipped weapon and the saved
settings. A capture or scoring failure can leave usable results from
the later cases. A change in the verified game state stops the sequence.
The existing restart transaction restores RC4 at the end.

The live preflight passed with RC4 still running. Offline tests exercised
the passing suite, capture and scoring failures, a changed weapon, a
rejected preflight, and rollback after the candidate returned an error.
This runner is prepared for a separate approved launch. The individual
Carbine retake remains pinned to 504c9db.

[Combined preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-suite.GEEXhjW6/retake-preflight.log) ·
[Sequencing checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-suite.GEEXhjW6/sequencing-checks.log) ·
[Rollback checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-suite.GEEXhjW6/transaction-checks.log) ·
[Comparison runner](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/run.sh)

#### Match a belt-fed casing independently of its belt link

The fitted MG-43 was temporarily assigned to the primary slot for the
RC4 comparison in Riggs’ Room. The optic, magazine and remaining mounted
part matched the reference fitting. Each of six ammunition decrements
produced a casing move and a separate belt-link move. Both renderer
events used the same eject hash. The casing used particle 61391 in the
weapon's +0x90 slot. The link used particle 66282 in the adjacent +0x94
slot and had its own effect asset.

The paired simulation and draw samples put stationary casings within
0.56 mm of the port. In either strafe direction, moving casings started
130–134 mm from it with Animated Arms on or off. The original fitted
Adjudicator was restored immediately after the comparison.

The trial can now qualify a belt-fed weapon whose authored casing and
belt effects differ. It checks that the live particle slots remain
distinct and uses the existing effect and receiver proofs before
correcting the casing event. The MG-43 fixture replays the adjacent
events and checks the bytes of the belt-link event after the casing
write. It also rejects an ambiguous effect or reused slot. The new
route needs an in-game retake.

[MG-43 casing and link evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-casing.JzVT3gEf/belt-report.json) ·
[Half-speed RC4 strafe footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-casing.JzVT3gEf/mg43-rc4-casing-and-belt.mp4)

The same fitted MG-43 reproduced the fault in the normal support slot.
Both stationary shots started within 0.27 mm of the port. The four
strafe shots started 129–134 mm away across both arm modes. The matched
queue events reached the drawn particle in 2.13–3.04 ms, with the
casing and belt link still using separate particles. The comparison
returned the Adjudicator to hand, emptied the support slot through
the in-game inventory wheel and verified the saved settings.

[Support-slot measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/belt-report.json) ·
[Loadout receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/rc4/session.json) ·
[Half-speed support-slot footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/mg43-support-rc4-strafe.mp4)

A newly spawned MG-43 with the same three mounted parts repeated the
support-slot comparison. The player strafed at 4.05–4.12 m/s. The four
moving casings started 130–133 mm from the port, and all six belt
links reached the renderer at their queued positions. In all four
strafe shots, the queued casing origin matched the earlier receiver
pose to the recorded precision. The capture runner again restored
the original equipment and saved settings.

The staged retake verifies the DLL, baseline recordings and both
renderer hooks before firing the same routes. It requires three
acknowledged casing emits per arm mode, visible casing births within
8 mm of the port, comparable movement and timing, and no displacement
of the paired belt link. Offline exercises verified that a capture or
scoring failure restores RC4, and that the scorer rejects stale
origins, added delay, unmatched movement and moved belt links.

[Fresh support-slot measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/fresh-support-report.json) ·
[Receiver pose comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/stale-origin-phase-report.json) ·
[Read-only retake preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/retake-preflight.log) ·
[Scoring checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/scorer-checks.log) ·
[Rollback checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/belt-support.7ohpjbFg/transaction-checks.log)

The fitted M-105 Stalwart reproduced the offset in the normal support
slot. All four strafe births were 134–136 mm from the visible port,
and both stationary births were within 0.17 mm. The Stalwart used
its own `ejector_port` socket and shared casing particle 4036 with
the Carbine. Its separate belt-link effect used particle 69189 in
the adjacent weapon slot. All six pairs reached the same renderer
event type, and the links kept their queued positions.

The Stalwart's recorded position and event slots now feed the native
casing regression. It verifies that the casing correction leaves the
paired link untouched while using the Stalwart's own socket despite
the shared casing effect. The fit, original equipment and saved
settings were verified in the RC4 capture. The staged correction
still needs a live comparison on the Stalwart.

[Stalwart measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/stalwart-casing.ULsULq4k/belt-report.json) ·
[Stalwart support-slot footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/stalwart-casing.ULsULq4k/stalwart-rc4-strafe.mp4) ·
[Native fixture result](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/stalwart-casing.ULsULq4k/test-current.log)

The fitted MG-206 Heavy Machine Gun also reproduced the support-slot
offset. The four moving casing births started 128–130 mm from the
port. Both stationary births were within 0.44 mm. Its ejector socket
hash equals the renderer event hash, and the casing used particle
69742. The belt link shared particle 66282 with the MG-43. All six
links kept their queued positions. The native fixture uses the
recorded socket, queue indices and effect pair to check that the
write changes only the casing. The older implementation fails
this fixture at binding and the staged implementation passes.

The M-1000 Maxigun spawned with an empty customization record and
no physically mounted attachments. It was left unequipped. The
RC4 loadout and saved settings were preserved.

[Heavy Machine Gun measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/hmg-casing.cCll4Uwk/belt-report.json) ·
[Heavy Machine Gun support-slot footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/hmg-casing.cCll4Uwk/hmg-rc4-strafe.mp4) ·
[Native casing regression](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/hmg-casing.cCll4Uwk/test-current.log) ·
[Maxigun fit receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/maxigun-fit.iGfD7zC5/fit.json)

#### Measure Liberator casing ejection while turning in place

The same fitted AR-23 fired stationary, turning at the hip, and
turning in both directions in full aim. The two filmed RC4 runs
used mouse movement during the shot and no strafe input. Stationary
births stayed within 0.31 mm of the visible port across both arm
modes. At about 52° per second, the hip-fire gap was 9.6–10.7 mm.
At about 146–153° per second, it grew to 28.8–31.6 mm. The fast
full-aim turns produced gaps of 6.7–12.3 mm.

The queued positions of all six fast turning shots matched an
earlier receiver pose to the recorded precision. The renderer
events reached their first draw in 1.6–2.6 ms. The native fixture
now replays a fast hip turn that needs correction and a slow
full-aim turn within the existing tolerance. It verifies that
the correction preserves the emitted velocity and other event
bytes. The two live captures restored the fitted Adjudicator
and saved settings. The correction during a turn still needs a
live retest.

[Moderate-turn measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-pan-casing.nWghRh2D/pan-report.json) ·
[Fast-turn measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-pan-casing.nWghRh2D/fast-pan-report.json) ·
[Fast-turn footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-pan-casing.nWghRh2D/liberator-fast-turn.mp4) ·
[Native casing regression](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-pan-casing.nWghRh2D/test-current.log)

#### Separate the visible casing appearance from the emitter timing

In the filmed fast hip turn, the Liberator emitted 0.6–1.2 ms after
the round was spent. Its first draw record appeared another 2.2–2.3 ms
later, 29–32 mm from the submitted port. The recorded camera projects
the shell's initial center below the bottom of the view in both arm
modes. The submitted port also projects below that edge.

The next shell step came 31–33 ms after its draw record first appeared
and carried it 135–142 mm into view. The first clearly identifiable
shell in the recording appeared two 60 FPS capture frames after
the first muzzle illumination, about one 30 FPS game draw. The
recording establishes that frame separation. It has no exact
display scan-out timestamp.

The live retake should check the new draw origin and preserve the
authored event timing. The footage can then show how the on-screen
appearance changes at the same camera placement and draw rate.

[Renderer and camera timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-visibility.FCALzXs2/visibility-report.json) ·
[Slow-motion casing appearance](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-visibility.FCALzXs2/casing-visibility-slow-motion.mp4)

#### Replay casing ejection while strafing and turning together

The same fitted AR-23 fired one stationary shot and four shots while
strafing and turning in each Animated Arms mode on RC4. The moving
takes measured 2.66–4.78 m/s laterally and 142–153 degrees per second
of yaw. The birth matched an earlier port in all eight moving takes.
The offset from the submitted port was 106–162 mm at hip and
73–78 mm in full aim. The stationary shots stayed within 0.32 mm.
The moving shells reached the draw copy about 2.8–3.5 ms after the
ammunition edge.

In the two largest hip gaps, the native port was still at the old
point at the emitter sample with Animated Arms off. It had advanced
162 mm at the first sample with Animated Arms on. The native fixture
exercises each ordering against the correction and checks that the
emitter velocity and other bytes stay intact. The fitted Adjudicator
and saved settings were restored after the ten scored rounds and one
warm-up shot from the test Liberator.

[Combined-movement casing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-strafe-turn-casing.0zCB3dbk/strafe-turn-report.json) ·
[Combined-movement footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-strafe-turn-casing.0zCB3dbk/liberator-strafe-turn-slow-motion.mp4)

#### Keep the casing with its receiver across an aim edge

Eight fitted Liberator strafe shots on RC4 sampled the native aim bit
alongside the casing. Five ejections landed on the same game draw as
the full-aim flag falling. Those shells started 66.0–66.3 mm from
the submitted port while the receiver and casing slot remained bound.
The two Animated Arms modes both reproduced it.

The scene correction had treated the full-aim bit as part of casing
ownership. Keep the same scene casing across that bit changing.
The queue, renderer, receiver, descriptor, emitter effect, socket,
and original event position still have to match their proofs.

The filmed release supplied the recorded positions and velocity for
the tests. One test flips the aim bit before capture of the queued
move and the other flips it after capture. The old correction refused
the first test. The new correction passes both and changes only the
event position. The live capture covers aim release. A simultaneous
aim-entry input in the initial capture failed to enter full aim.

[Aim-bit and shell capture](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-aim-edge-casing.Y9NhX0wm/aim-edge-report.json) ·
[Focused correction replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-aim-edge-casing.Y9NhX0wm/fixed-regression.log)

The fitted Liberator repeated eight moving aim-release shots on RC4.
A read-only process ran the `8f650a4` casing planner on the sampled
game state. It proposed a position within 0.29 mm of the settled
port on five shots whose RC4 casing births were 66.0–97.2 mm away.
Three of the five crossed the native full-aim flag between the watch
and queued move, with both Animated Arms settings represented.
RC4's measured renderer-to-draw birth was 1.6–2.7 ms across all eight
shots.

On the other three shots the planner lost receiver proof in one sample,
captured renderer event index 0 before the owned event appeared at
index 1 in another, and missed its queue capture once. The observer
confirmed all eight native events and casing births. The external
planner samples the queue and renderer independently, so those three
results do not establish how the candidate's game-thread hooks would
behave. The replay left the running build and saved settings in place
and restored the original fitted Adjudicator. Candidate draw and
on-screen timing remain unverified.

[Read-only casing replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-aim-shadow.U68MKj4H/read-only-replay.json)

The same aim-release capture repeated on the user's BR-14
Adjudicator with its four attachments. Eight RC4 births were
65.5–93.8 mm off the moving port and reached the draw buffer
2.8–4.0 ms after the ammunition edge. The read-only planner
proposed six positions within 1.04 mm of the settled port.
Three of those shots crossed the native aim flag between
the watch and the move, including both Animated Arms settings.
The session retained the fitted weapon and saved settings.

Both rifles had a shot where the read-only planner captured index
0 and the owned event appeared at index 1. The in-game hook
records the count during the move callback in the queue drain.
The offline scene-casing fixtures cover an unrelated event
already present at index 0 and the associated casing at index 1.
They verify that the correction preserves the other record.
The candidate still needs a paired live draw capture at the edge.

[Fitted Adjudicator aim-release replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-aim-shadow.juitwuuH/read-only-replay.json)

#### Compare shell visibility with the moving port

The first recorded casing positions and the settled ports were
projected through the camera sampled at birth. Seven of eight
Adjudicator aim-release shots had both centers inside the viewport.
One had both below it. In that clip the shell was clearly visible
two capture frames after the strong muzzle illumination, about one
30 FPS game draw. The eight Liberator aim-release shots placed both
centers behind the sampled camera at birth.

In both right-turn hip shots the Liberator's initial casing and
the settled port projected below the viewport. The casing center
first projected inside after roughly 33 ms. The first clearly
identifiable casing in the Animated Arms off footage was four
60 FPS capture frames after the first shot illumination. Camera
projection does not account for occlusion or display scan-out.
In the left-turn takes the old casing started inside the viewport
while the settled port projected below it.

Require the ejection position to follow the drawn port and preserve
the native emit timing. Review when the casing becomes visible in
matched footage because fixing the position can leave the corrected
origin outside the viewport. The comparison tool reads the two
existing casing captures after the staged run.

[Viewport measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-viewport.3go6RUq7/visibility.json) ·
[Adjudicator frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-viewport.3go6RUq7/adjudicator-full-viewport.png) ·
[Liberator frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-viewport.3go6RUq7/liberator-full-viewport.png)

The fitted Adjudicator fired stationary and strafing each way in
stock third person and RC4 first person. The six shots shared
the same receiver, socket, particle and casing effect. Shot-to-draw
time bounded by the ammunition observations was 2.6–3.4 ms in
stock third person and 3.2–4.1 ms in RC4 first person.

The right strafe matched receiver lateral speed within 11%.
Both views drew the case at the old point, 144 mm from the new
port in stock and 137 mm in RC4. From the sampled camera,
those displacements projected to about 17 and 125 pixels,
respectively. The shell was visible on the first illuminated
TFPV frame. It could not be identified separately in the
stock frames. The left strafe missed the speed-matching
range, so it only contributes to the timing bounds.

Stock view stopped the mod's draw ordinal. The stock proof
used the first changed palette that matched the native port
and the independent simulation and draw records. It did not
infer a stock frame number from the mod's counter. These
controls show where positional correction matters and leave
native ejection timing as the candidate's reference.
First person and the fitted Adjudicator were restored.

[Stock and TFPV comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-stock-timing.Ks4PQDHp/comparison.json) ·
[Right-strafe frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-stock-timing.Ks4PQDHp/right-strafe-frames.png)

#### Retake the fitted Adjudicator and Punisher together

The fitted casing suite pins the same `8f650a4` DLL as the
five-case comparison. It uses the filmed RC4 Adjudicator
aim-release shots and Punisher moving pump reload as controls.
The candidate run records casing position and timing in both
Animated Arms settings. A fresh launch initializes the current
harness kernel before running the two comparisons. The outer
transaction restores RC4 and verifies its settings even if a
capture or score fails.

Both sealed controls and the game-window source passed live
preflight. Simulated transactions verified preflight refusal,
restoration after a pass or a failed score, and continued
Punisher capture after an Adjudicator score failure. The
fitted candidate run itself is pending.

Use `run.sh --fitted-casings-preflight` for the read-only check.
An approved live run uses `run.sh --fitted-casings`.

[Fitted suite runner](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/run.sh) ·
[Preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-aim-edge-trial/8f650a4/combined/fitted-preflight.log) ·
[Rollback checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-aim-edge-trial/8f650a4/combined/fitted-transaction.log)

The first launch reached Riggs’ Room at its hub spawn. The
loadout check requires the firing area, so that run restored
RC4 before taking a shot. The startup sequence now waits for
the room and walks to the firing area before reading the
fitted primary. The cold-arrival fixture exercises that order.

The next launch loaded `8f650a4` and activated both casing hooks.
All eight Adjudicator casings were born within 0.92 mm of the
rendered port, compared with 65.5–93.8 mm in the RC4 control.
Each arm mode captured a shot on the same draw as aim release.
The release routes met the matched strafe and emission timing
checks. The Adjudicator's native hook reported eight corrections
and zero refusals for those shots.

The initial Adjudicator score lacked a recent pre-emit sample
for one shot because the recorder saves state changes only.
A sample 0.078 ms after emit still showed identical draw and
simulation lanes. The rescored run identifies the next new slot
from that unchanged state. The regression requires both the
prior state and the fresh unchanged witness when the normal
pre-emit sample is missing.

All four matched Punisher pump casings were born within
0.48 mm of the rendered port, compared with 23.5–52.7 mm
on RC4. Pump timing remained about 499 ms from the shot.
The additional early-reload route had no observed ejection
to score. Camera projection still put some newly aligned
Adjudicator casings below the viewport at birth, so their
geometry can delay visibility by one draw.

The rollback confirmed the exact RC4 binary and all three
settings files. A final check in the firing area found native
first person active and the Adjudicator equipped with the same
four mounted attachments.

[Adjudicator score](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.aFG1xyvn/adjudicator-aim-release-rescored.json) ·
[Punisher score](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.aFG1xyvn/punisher-pump-reload-rescored.json) ·
[Restored rifle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.aFG1xyvn/rc4-restored-fit.json)

#### Retest the seven measured casing cases on one candidate

The repeatable comparison pins build `072fb81` and seven fitted RC4
controls. The routes cover the Carbine's first two casing births,
the Punisher and Deadeye moving reloads, the Liberator's fast turns,
and the MG-43, Stalwart and Heavy Machine Gun in their support slots.
All seven control scores passed, with a game-window recording in
each arm mode. A fresh Punisher capture reproduced the moving reload
overlap with a 23.5–26.0 mm gap.

The runner verifies the live candidate, loadout and saved settings
between cases. An isolated capture or scoring failure can be recorded
without discarding the remaining cases. A changed loadout stops the
comparison. Offline exercises verified these paths and the outer
transaction's RC4 restoration. The live candidate run remains pending.

[Matrix preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.guTpODI8/preflight-report.json) ·
[Matrix sequencing checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.guTpODI8/matrix-checks.log) ·
[Rollback checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.guTpODI8/transaction-checks.log) ·
[Fresh Punisher footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.guTpODI8/punisher-reload-overlap.mp4)

#### Time the fitted Adjudicator's moving regrip on RC4

One filmed strafe reload in each Animated Arms mode captured
55 stable reload samples from the rendered forearms and the
mounted flashlight grip. At reload flag exit, the support
wrist was 90.5 mm from its pre-reload contact with Animated
Arms off and 83.2 mm with it on. In both modes, the support
wrist came back within 20 mm of its pre-reload contact about
99 ms after flag exit. It remained within that distance for
the next 110 ms. Distances are measured in the fitted grip's frame.

The comparison aligns the video by the sampled reload flag
exit at 2.05 s. The successful runs consumed a magazine in
each mode. The Animated Arms on capture used an 80 ms reload
tap after the longer presses failed to start reload. The
session ended with 31 loaded rounds, two reserve magazines,
and the temporary arm setting cleared.

[Moving reload comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-rendered-regrip/adjudicator-moving-reload-comparison.mp4) ·
[Rendered wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-rendered-regrip/rendered-regrip.json) ·
[Video timestamps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-rendered-regrip/video-match.json)

A separate filmed RC4 reload with Animated Arms off captured the
fitted reach taking over 66.82 ms before the reload flag cleared.
The rendered wrist was 157.64 mm from its planted position at
takeover, 74.09 mm away when the flag cleared, and 6.04 mm away
100.48 ms later. The distance decreased at each of the six
sampled draws from takeover to the first draw within 20 mm.
Keep the current reach timing until a separate capture shows a
delay in taking over or a loss of contact after the wrist returns.

[Gate and rendered hand measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-regrip-gate/verified-summary.json) ·
[Matched reload recording](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-regrip-gate/arms-off-full-witness/reload.mkv)

#### Keep the Adjudicator's empty reload through the bolt cycle

The fitted BR-14 empty reload took about three seconds in
both Animated Arms modes on RC4. The return gate opened about
1.17 seconds before the reload flag cleared. About 0.67 seconds
before flag exit, the reach pulled the support wrist roughly
35 mm closer to the planted grip than the control with fitted
return assistance disabled. It then moved approximately 40 mm
away again. The control stayed about 118 mm from the grip
through that part of the bolt cycle. When the final return
completed, neither arm setting lost contact again during
roughly 1.2 seconds of sampled draw poses.

In two more runs, the magazine seated around 1.37 seconds
before flag exit and the chamber updated around 0.84 seconds
before it. The native wrist stayed roughly 50 mm from its
learned carry position through the early pull. It moved back
toward carry near the end of the bolt cycle. The fitted BR-14
hip return now waits for a chambered round and a wrist moving
within 40 mm of that learned position when the reload started
empty. Ammunition is read from the owned weapon's descriptor
and feed; the grip change only affects the arm's return.

Replaying the observed cue moved acquisition from about
1.17 seconds to about 0.10 seconds before flag exit in each
arm setting, using the settled pre-reload wrist to recover
the carry height. The native fixture checks the missed
first pass and the final reach. It fails against the prior
source. The Windows build still requires an in-game retake.
The fitted Adjudicator remained equipped, and its reserve
returned to six magazines after the RC4 captures.

[Empty-reload control and gate](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-empty-return/first/draw-return.json) ·
[Assist-disabled measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-empty-return/native-control/draw-return.json) ·
[Chamber witness](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-empty-return/cue-inputs.json)

#### Preserve the Penetrator's empty-reload bolt cycle

Two filmed RC4 Penetrator reloads reproduced an early reach on the same
fitted Vertical Grip. The assist opened 1.20 seconds before the reload
flag cleared in both arm modes. The wrist approached within 48 mm of
its prior grip contact, then moved back to 135–137 mm about 100 ms
later. With Animated Arms off it settled about 48 mm from its prior
contact for the remainder of the recording. With Animated Arms on
it returned within 20 mm about 65 ms after flag exit.

Turning the early reach off for the same fitted Penetrator removed
the extra approach and retreat. The wrist stayed about 80 mm from
its prior contact through most of the remaining bolt cycle and then
regained sustained contact within 20 mm about 198 ms after flag exit.
The chamber filled about 467 ms before flag exit, well after the old
assist opened. The receiver and all four fittings matched across the
captures. Both capture sequences returned the original Adjudicator to
hand, and the Penetrator finished with 45 loaded rounds.

The empty-reload gate now recognizes the Penetrator by its own
gameplay descriptor alongside its Liberator-family receiver. It uses
the same chamber and native-carry cues as the Adjudicator. A replay
aligned the separately measured chamber edge to the sampled wrist
poses by reload exit. With either arm setting, the first eligible
draw was about 35 ms before the flag cleared. The new fixture fails
against the previous source on the Penetrator's early reach. The base
Liberator initially kept its existing return until it could be measured
on its own. The Windows build needs a live retake of the new Penetrator
handoff.

[Penetrator RC4 wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/penetrator-empty-return.WvCezNuz/draw-return.json) ·
[Assist-disabled comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/penetrator-native-return.eDbuHusm/draw-return.json) ·
[Chamber and wrist replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/penetrator-native-return.eDbuHusm/gate-replay.log) ·
[Filmed regrip comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/penetrator-empty-return.WvCezNuz/penetrator-regrip-comparison.mp4)

#### Keep the base Liberator through its empty-reload bolt cycle

In Riggs’ Room, the fitted AR-23 opened the guided reach 1.20–1.21 seconds
before its empty reload cleared. The support wrist moved within 47–48 mm
of its prior grip position and retreated to 137–138 mm in the two arm
settings. With Animated Arms off it stayed about 48 mm away for the
rest of the sample. With Animated Arms on it reached sustained contact
within 20 mm about 94 ms after the flag cleared.

On the same receiver and Vertical Grip, disabling the early reach
removed the approach and retreat. The wrist regained sustained contact
about 197–199 ms after flag exit in both arm settings and stayed within
13 mm for the roughly one second left in the samples. The original
Adjudicator was returned to hand, and the Liberator finished with 45
rounds and two reserve magazines. The game window was unavailable to
the recorder.

The base Liberator now uses the same chamber and native carry cue as
the Penetrator. The stock chamber filled about 486–487 ms before the
drawn reload exit. Replaying the measured wrist and chamber data opened
the guarded reach about 33 ms before exit. The regression fails against
the previous source at the empty reload's early reach. The tactical
reload fixture checks that a round already chambered at the start keeps
the existing return. The new timing needs an in-game retake.

[RC4 wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-empty-return.TJlhhLAC/draw-return.json) ·
[Assist-disabled comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-native-return.F9NYC79D/draw-return.json) ·
[Chamber and wrist replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-empty-return.TJlhhLAC/gate-replay.log)

#### Check the fitted Liberator during a moving tactical reload

The same fitted AR-23 began each filmed RC4 reload with 26 rounds
and a round chambered. Both runs consumed one reserve magazine.
Before and after the action, the largest adjacent wrist steps were
0.21 mm for the support wrist relative to the mounted Vertical Grip
and 0.17 mm for the trigger wrist relative to the rig's weapon
socket. The camera moved more than two meters in each strafe.

The support wrist made a 208 mm step about 0.8 seconds before reload
exit in both Animated Arms modes. The guided regrip was inactive at
that step. By the first sampled draw after the reload flag cleared,
the wrist was within 17.2 mm of its standing placement and it stayed
within that distance during the resumed strafes. This gives the
empty-reload fix a tactical control with measured settled contact.
Both filmings restored the original Adjudicator and saved settings.

[Rendered wrist and movement measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-tactical-grip.uavhfDm2/grip-report.json) ·
[Matched tactical reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-tactical-grip.uavhfDm2/liberator-tactical-regrip.mp4)

#### Separate rifle lowering from wrist placement after full aim

The fitted AR-23 sprinted into full aim and returned to hip carry
on RC4. The sight mode was confirmed by the native aim event.
Separate exits resumed strafing or stayed standing. At about
170 ms after aim exit, the visible ejector moved 84–86 mm relative
to the camera across one draw in both arm modes. The standing
camera moved less than 0.43 mm in world space across the same draw,
and the field of view was already at 90 degrees. Both standing
runs produced the same 85 mm rifle movement in world space.

The trigger wrist moved at most 0.15 mm relative to the socket
during lowering. With Animated Arms off, the support wrist stayed
within 0.16 mm of its carry placement through the exit. With
Animated Arms on, the full-aim wrist held about 52 mm from its
hip carry placement in grip space. It came back within 20 mm of
the hip placement after 438 ms while strafing and 471 ms while
standing. This measures the return to the hip pose as well as
the separate rifle lowering step.

Full-aim samples came from the same rendered rig, grip and weapon
graph checks as hip samples. The action used no ammunition and
restored the fitted Adjudicator and saved settings.

[Moving exit](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-sprint-aim.itUqGl9o/transition-report.json) ·
[Standing exit](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-sprint-aim.itUqGl9o/stationary-report.json) ·
[Camera and weapon step](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-sprint-aim.itUqGl9o/exit-peak.json) ·
[Matched aim-exit footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-sprint-aim.itUqGl9o/liberator-aim-exit-comparison.mp4)

#### Ease the added hip placement after aim exit

A second standing capture paired the live game's rig setter input
with the local transform actually written on the same draw. The visible
port stepped 82.3 mm with Animated Arms off and 83.6 mm with it on.
The native setter input moved 0.005 and 0.036 mm on those draws.
The added placement moved 83.4 and 84.6 mm, respectively.

The feel build now gives a large translation more time when the rig
leaves full aim. The offset begins at the drawn weight and returns to
the existing hip pose. Smaller translations use the shared phase.
A new aim takes over at the weight already drawn. The sight seat
continues to follow the same weight as the hip translation.

Replaying the captured transforms through the C curve, with either
of the first two zero-weight draws as the handoff, took 299–317 ms.
The peak hip-translation step fell from 82.7–82.9 mm to 47.0–56.3 mm.
Those figures measure the added translation in offline replay.
The candidate still needs a moving and standing comparison in Riggs' Room.

[RC4 setter trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-aim-placement.71Oh5UXw/placement-report.json) ·
[C curve replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-aim-placement.71Oh5UXw/replay-weights.json)

#### Verify palm contact during the aimed wrist turn

Compare the handle point defined in `grip_fingers.h` in the submitted
hand matrix with the same point in the submitted vertical-grip matrix.
RC4 kept those points within 0.15 mm during raise, held aim, lowering,
and carry on the fitted Liberator. This held with Animated Arms on and
off in the three comparisons, including an exit into strafe and a
standing aim with no preceding sprint. With Animated Arms on, the
aimed wrist moved about 52 mm and the hand turned about 36 degrees
around the palm contact. Keep the contact and wrist turn together.

The support elbow's later carry return has its own timing. With
Animated Arms on, it accelerated from 9 mm to 14 mm per draw near
the end of the return, then settled. Its largest step landed about
1.17 seconds after releasing aim in all three runs. The palm stayed
seated across those draws. The fitted Adjudicator, saved settings, and
test rifle's ammunition were verified after each comparison.

[Grip-relative draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-palm-contact.gB2JjI3r/contact-report.json) ·
[Standing aim comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-palm-contact.gB2JjI3r/aim-only/liberator-fitted-palm-comparison.mp4) ·
[Strafing exit comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-palm-contact.gB2JjI3r/liberator-fitted-palm-comparison.mp4)

#### Limit the solved support-elbow step as the arm straightens

The RC4 guide trace for stationary aim showed repeated shoulder steps
of 7.8 mm as the arm straightened. The solved elbow reached 14.4 mm
in one draw near 97 percent extension, while the wrist moved 0.047 mm.
The arm solve amplifies the guide motion near full extension.

During a fixed fitted-grip carry return, limit the elbow displacement
caused by the guide step around the current wrist target. Use the
actual draw interval up to 40 ms for that return. The solve still
targets the same wrist and the return settles at the original guides.

With the measured bone lengths, wrist and late-return guides held
for replay, the peak elbow step at a 33 ms interval fell from
14.4 to 9.9 mm. The same segment took 528 ms at 33 ms intervals
and 512 ms at 16 and 8 ms intervals. Previously that segment took
561, 336 and 328 ms, respectively. The fixed-wrist replay isolates
the movement caused by the guides. The complete aim exit needs an
in-game comparison with the candidate at both frame rates.

[RC4 shoulder guides and drawn joints](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-elbow-guide.JLTPRP6H/guide-report.json) ·
[C guide replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-elbow-guide.JLTPRP6H/replay-report.json)

#### Match the live aim comparison to the loaded build and draw rate

The comparison runner has separate palette readers for RC4 and the
combined rifle and elbow candidate. It checks the live module code
against its build, pairs recorded draws with the native aim event,
and scores port, camera, palm and elbow motion. Comparisons require
the same fitted parts, route and measured draw rate.

The new runner completed both standing and strafing baselines with
both arm settings on RC4. At a median draw interval of 33.3 ms, the
largest visible port step by velocity was 84.4–84.9 mm standing and
80.8–82.7 mm strafing. The palm point stayed within 0.17 mm of the
grip. Both runs restored the Adjudicator and settings and consumed
no ammunition. Candidate verification correctly rejected the active
RC4 session. The 120 FPS comparison still needs live measurements.

[Comparison runner](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/aim-elbow-trial/0820c89/comparison/run.sh) ·
[Standing RC4 scores](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-acceptance.JZqMacbU/standing-score.json) ·
[Strafing RC4 scores](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-acceptance.JZqMacbU/moving-score.json)

#### Test the casing and aim fixes in one Riggs' Room launch

The shared rollback runner now has a combined mode pinned to `8f650a4`.
It runs the fitted Liberator strafe and turn, casing at aim release,
standing and strafing rifle lowering, and the Punisher pump during a
moving reload. Each case uses both Animated Arms settings. The 30 FPS
comparison measures casing position and timing, the visible port and
rifle translation on lowering, and support palm and elbow motion.

The live preflight matched RC4's current window and verified all five
control recordings and the two palette reader binaries. Offline
transaction tests exercised preflight refusal, a passing comparison,
and a rejected comparison. The wrapper restored the original build
after both trial outcomes. The case runner retains measurements from
completed cases and stops if the inventory or settings change.

The live candidate passed both arm modes for Liberator aim-release
casing ejection, Punisher pump ejection during the moving reload,
standing aim lowering and moving aim lowering. The Liberator's eight
aim-release casings were within 0.33 mm of the port. The four scored
Punisher casings were within 0.38 mm of the port and retained the
native pump timing.

At 30 FPS, the peak visible port step during lowering fell from
84.4–84.9 mm to 56.8–58.2 mm standing and from 80.8–82.7 mm to
55.6–57.0 mm moving. With Animated Arms enabled, the standing support
elbow peak fell from 15.6 mm to 10.6 mm and settled 234 ms sooner.
The moving elbow peak fell from 14.1 mm to 10.7 mm. The largest
candidate palm gap stayed below 0.17 mm in both cases.

The first strafe-and-turn capture was rejected after extra shots
during the Animated Arms off passes. Six individually comparable
routes still passed the casing and timing limits. The retake adds
explicit trigger releases after the pan and checks the ammunition
count after each route. This prevents the harness from continuing
after extra shots. The retake stopped at the first two-shot route
with Animated Arms on. The two launches together supplied a
single-shot, motion-matched capture for every route in both arms
modes. In the eight moving routes, casing birth error fell from
73–162 mm to 0–6.22 mm. The time from emission to the draw record
stayed within 2.68 ms.

The scene event sometimes appends a shell before the receiver
finishes its next palette, so its birth can be several millimetres
from both sampled origins. The rifle scorer now accepts a uniquely
appended lane for an already verified owned shot and requires the
same lane in simulation and draw. It scores the resulting distance
to the settled port. It still rejects a reused or ambiguous slot
when there is no position match. The wider weapon check remains
separate.

[Combined live scores](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.WyYUOjft/matched-validation.json) ·
[Standing lowering](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.WyYUOjft/rifle-lowering-standing-score.json) ·
[Moving lowering](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.WyYUOjft/rifle-lowering-moving-score.json) ·
[Before and after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.WyYUOjft/liberator-aim-lowering-comparison.mp4)

[Accepted turn routes from both launches](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.WyYUOjft/turn-routes-both-runs.json) ·
[Restored Adjudicator](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.WyYUOjft/rc4-restored-fit.json)

[Combined preflight](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-aim-edge-trial/8f650a4/combined/live-preflight.log) ·
[Rollback checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-aim-edge-trial/8f650a4/combined/transaction-checks.log) ·
[Case sequencing checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-aim-edge-trial/8f650a4/combined/orchestration-checks.log)

[Hip and full-aim control](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-ads/report.json) ·
[Full-aim move ordering](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-ads/provenance/move-ordering.json) ·
[C replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/adjudicator-ads/replay.log)

#### Fitted Liberator aim release at 116–118 draws per second

Riggs’ Room ran the same fitted Liberator and the same standing and
strafing aim-release routes on RC4 and candidate 8f650a4. The harness
applied a temporary 120 FPS cap to both builds and recorded the game
window at 60 FPS. Peak steps and settling times come from the submitted
pose samples. Two setup attempts stopped before the matched comparison.
The retake kept the verified RC4 captures and used shorter inputs to
reach the same firing mark on the candidate.

During strafing, the largest visible port step fell from 20.8–23.0 mm
to 11.7–13.5 mm. The support elbow step with Animated Arms enabled
fell from 5.8 mm to 2.7 mm. Both Animated Arms settings passed.
During standing aim release, the visible port step fell from
21.7–23.3 mm to 14.3–14.7 mm and the Animated Arms elbow step fell
from 6.4 mm to 3.1 mm. The candidate's largest support palm gap was
0.158 mm across all four cases.

The standing elbow settled in 925 ms on the candidate and 708 ms on
RC4. The 217 ms difference exceeds the 160 ms allowance. At 800 ms the
candidate elbow was still 39 mm from its settled position. Its motion
stayed gradual through this interval. Shortening the return while
preserving the peak speed and palm contact remains an acceptance gate.
The candidate remains staged while the standing elbow return is
adjusted.

[Standing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-high-rate.2wmOmD4L/standing_exit-score.json) ·
[Moving measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-high-rate.2wmOmD4L/moving_exit-score.json) ·
[Elbow trajectories and verdicts](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-high-rate.2wmOmD4L/high-rate-verdict.json) ·
[Moving aim release footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-high-rate.2wmOmD4L/liberator-moving-aim-release.mp4)

The fixed-wrist C replay of the measured extension shortened the
8 ms segment from 512 ms at a 0.30 m/s guide limit to 456 ms at
0.335 m/s and 440 ms at 0.35 m/s. The live elbow already reached
0.373 m/s with the current limit because the guide replay isolates
one part of the rendered motion. The replay measures potential
time saved. The full pose still needs a test that bounds the
visible elbow step as well as the return time.

[Fixed-wrist guide speed sweep](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/aim-high-rate.2wmOmD4L/replay-limits.json)

#### Casing coverage on the same candidate

The fitted Deadeye passed six moving shots across the early reload
and lever-cycle routes in Riggs’ Room. The casing birth was within
0.60 mm of the drawn port across both Animated Arms settings. The matched RC4
error ranged from 48.2 to 53.2 mm. The fitted Stalwart and Heavy
Machine Gun passed their stationary and both strafe routes in both
settings. All eight strafing casing origins matched the port at the
recorded precision. The twelve separate belt-link origins matched
their queued position. The Stalwart and Heavy Machine Gun
emission-to-draw times ranged from 2.07 to 2.83 ms.

The initial cold Carbine observer saw a particle ID with an empty
emitter owner during first-shot initialization. The MG-43 capture
spent two rounds in the Animated Arms right-strafe route. The
retake observer waits for the particle, owner and effect records to
agree. The MG-43 retake uses a shorter trigger hold, an explicit
release, and verifies one round spent on each route before moving on.

In the retake the Carbine published two owned cold shots per arm
mode. All four casings appeared at the port at the recorded
precision. The original scorer required a pre-emission sample even
when the emitter had no particle ID before the shot. The cold-first
check accepts a 0-to-ID assignment for the same weapon and an exact
match between the only simulation lane, the draw lane and the owned
scene event within 6 ms. Later shots and cases with pre-emission
samples use the original check. Replaying the RC4 control gives the
same scores. Late, ambiguous, mismatched and wrong-owner samples
are rejected.

The MG-43 retake spent one round per route. Both arm settings
passed the stationary and strafe checks. All four strafing casings
matched the port, and the separate belt links matched their queued
position. Across the five fitted weapons the 28 scored casings were
within 0.63 mm of the port. The slowest event-to-draw sample was
5.14 ms.

[Initial five-case report](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.1cD0Fb3j/casing-matrix-result.json) ·
[Deadeye](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.1cD0Fb3j/deadeye-reload-comparison.json) ·
[Stalwart](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.1cD0Fb3j/stalwart-support-comparison.json) ·
[Heavy Machine Gun](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.1cD0Fb3j/hmg-support-comparison.json) ·
[Carbine retake scores](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.anSKKzOk/carbine-cold-rescored.json) ·
[MG-43 retake scores](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.anSKKzOk/mg43-support-comparison.json) ·
[Five-weapon evidence summary](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/casing-alignment-trial/a365165/comparison/retake.anSKKzOk/weapon-coverage.json)

#### Time the fitted support return at the pose write

Two standing retakes of the previous candidate settled at 917 ms
after aim release. The read-only trace paired the submitted
elbow with the previous draw's guide state. The reconstructed elbow
matched the palette to 0.019 mm at the median during the return.
The guide advanced in whole-millisecond update intervals of 7–10 ms
while the sampled draw interval had a median of 8.34 ms. One
step used a 9 ms update interval with 6.54 ms between the corresponding
palette samples.

The first trial used the monotonic pose-write clock and a
0.345 m/s limit for the continuous fixed-grip return. Standing
settle time fell to 826 ms. The sampled elbow speeds reached
0.404 m/s standing and 0.473 m/s strafing, above the 0.38 m/s
allowance.

The next trial limits the full solved elbow step using the previous
wrist position and the new wrist target. This includes the
movement due to the change in the wrist before advancing the
shoulder and elbow guides. The timed limit is 0.335 m/s. The
existing update clock and 0.30 m/s limit cover the first draw and
a missing or discontinuous draw clock. The wrist target and the
final planted pose follow the same grip.

In the near-extension regression fixture, moving the wrist by
1 mm could take the elbow 11.35 mm in a 10 mm step allowance.
Accounting for both wrist positions limits that combined step
to 10 mm while preserving the new wrist target.

[Standing retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-high-guide.XWloME8X/standing_exit-score.json) ·
[Guide and submitted elbow trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-high-guide.XWloME8X/guide-profile.json) ·
[Pose-write clock trial](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-draw-clock.j7Vgpgdt/verdict.json) ·
[Combined wrist and guide source](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-wrist-budget.8wKc8JEJ/staged/source.patch)

With the wrist included, the standing elbow settled in 832 ms
at about 116 draws per second. The largest observed support palm
gap was 0.148 mm standing and 0.144 mm while strafing. The original
polling-based score found peaks of 0.388 and 0.392 m/s. Those two
steps measured 0.339 and 0.345 m/s against their corresponding
pose-write intervals. Across the 98 samples with a matched
pose-write interval, the largest speeds were 0.348 m/s standing
and 0.346 m/s while strafing.

The high-rate verdict stays open pending a matched primary-render
clock comparison. The new observer reads the pinned renderer
clock on both RC4 and the candidate alongside the submitted pose.
The active Wine process reported a 10 MHz counter rate.

[High-rate polling verdict](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-wrist-budget.75sEvgq4/verdict.json) ·
[Matched pose-write intervals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-wrist-budget.75sEvgq4/clock-evidence.json) ·
[High-rate moving comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-wrist-budget.75sEvgq4/liberator-moving-aim-release.mp4) ·
[Pinned primary-render observers](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-render-clock.MVSUr3VU/prepared.json)

At the normal 30 FPS cap the renderer-clock comparison passed
standing and strafing with both Animated Arms settings. The
standing support elbow settled in 837 ms, down from 1,172 ms on
RC4. The peak elbow speed with Animated Arms enabled fell from
0.419 to 0.341 m/s standing and from 0.423 to 0.375 m/s strafing.
The largest support palm gap was 0.207 mm, and the visible
rifle-port step was 55.7–57.2 mm across all four candidate cases.
The original polling scorer also passed these four cases.

[30 FPS renderer-clock verdict](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-draw-clock-30.iwJnzHFx/render-clock-verdict.json) ·
[30 FPS polling verdict](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-draw-clock-30.iwJnzHFx/verdict.json)

The matched high-rate retake used the same primary-render clock on
RC4 and the candidate. At roughly 118 draws per second, the
standing route passed. With Animated Arms enabled, the peak elbow
speed declined from 0.793 to 0.378 m/s and the elbow settled at
831 ms, within the 160 ms allowance relative to the 723 ms RC4
control.

The moving route reduced the largest elbow step from 7.20 to
3.15 mm. At the measured draw interval, that was 0.388 m/s and
still exceeded the 0.38 m/s allowance. The largest support palm
gap was 0.209 mm across both routes and arm settings. The regular
candidate remains staged while the moving return is investigated.

[High-rate primary-render verdict](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-render-clock.MVSUr3VU/render-clock-verdict.json)

The next moving retake matched the pose-write and primary-render
clocks on 49 pairs of consecutive submitted frames. The two steps above
the 0.38 m/s allowance each arrived sooner at the renderer than
the pose writer budgeted. The larger step was 3.286 mm in 7.387 ms
at the renderer and 9.340 ms at the pose writer, yielding 0.445
and 0.352 m/s respectively. The palm moved 0.151 mm on that step.

The follow-up candidate limits each fixed-grip return step using
the shorter of the last two completed primary-draw intervals, with
five percent headroom for the upcoming draw. The pose-write
interval still applies when it is shorter or the renderer has
no recent, valid pair of intervals.

[Matched pose and render intervals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-double-clock.cEzfr8Wd/dual-clock-report.json) ·
[Staged source and build receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-render-budget.AyXsDk5K/staged/receipt.json)

The first renderer cap brought the standing peak below the
limit at 0.364 m/s. It took 934 ms to settle, above the standing
allowance of 883 ms. The subsequent strafe capture lost the
verified desktop video surface before recording. The transaction
restored RC4 and verified the original fitted Adjudicator.

The revised cap preserves steady intervals and progressively
reduces the return budget only when the pose-write interval runs
five to ten percent longer than the recent renderer interval.

[Standing retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-render-budget.AyXsDk5K/render-clock-verdict.json) ·
[Revised source and build receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-cadence-guard.gdjZGHU3/staged/receipt.json)

The isolated game-window retake recorded both arm settings on
both routes at roughly 118 primary draws per second. With Animated
Arms enabled, the standing elbow peaked at 0.357 m/s and settled
after 900 ms. The settling limit was 883 ms. Strafing reduced the
largest measured step from 7.20 mm on RC4 to 2.96 mm, but the peak
speed was 0.390 m/s against the 0.380 m/s limit. The largest
support palm gap was 0.193 mm across the two routes with Animated
Arms enabled.

The two remaining strafe peaks arrived on shorter renderer
intervals than either interval in the cap's history. Pose writes
had been steady before both peaks. The tested renderer history
therefore did not predict those shorter draws. Keep the revised
cap staged while both release checks remain open.

[Renderer-timed verdict](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-cadence-guard.gdjZGHU3/render-clock-verdict.json) ·
[Strafe clock pairs](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-cadence-guard.gdjZGHU3/dual-clock-report.json) ·
[Half-speed strafe comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-cadence-guard.gdjZGHU3/liberator-moving-aim-release.mp4)

#### Correct the primary stamp used for the submitted pose

The renderer observer reads the live primary-entry stamp for the
skin counter. The recorded palette labelled F carries the pose
prepared and drawn under F−1. The speed calculations above used
the interval one draw later. The rig solver reconstructs the
recorded elbow to within 0.022 mm at the median from the F−1
guides on three routes. The median error exceeds 2.58 mm with
the F guides. The matching primary stamp follows preparation by
0.14–0.16 ms at the median.

With matched stamps, build `9374f14` passed both Liberator
aim-release routes with both Animated Arms settings at the
30 FPS cap and at roughly 118 primary draws per second.
The high-rate peak was 0.347 m/s standing and 0.353 m/s strafing.
Another moving retake also peaked at 0.353 m/s. The later pace
caps still settled slower in the standing test, so the regular
candidate returns to the `9374f14` runtime source. The harness
now checks the frame pairing before using these intervals.

[Pose reconstruction](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-submitted-clock.eosjnFhW/elbow-phase-proof.json) ·
[Corrected verdicts](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-submitted-clock.eosjnFhW/submitted-clock-verdicts.json) ·
[Frame pairing regression](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/tests/test_harness_render_clock.py) ·
[Half-speed qualified aim-release comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-submitted-clock.eosjnFhW/liberator-moving-aim-release.mp4)

The same DLL passed the 30 FPS fitted Punisher moving-reload
and Liberator turn cases in both Animated Arms settings. The
four tracked pump casings started within 0.471 mm of the port,
with native pump timing of 498–502 ms. The eight Liberator
casings were within 5.106 mm of the port through stationary,
hip-turn and full-aim routes.

The Deadeye recorded all six moving reload casings with a
largest port gap of 1.465 mm. In one early reload the first
scene event still carried the old origin. The captured current
receiver port and the unique new slot shared by simulation
and draw matched exactly, 4.542 ms after the owned event. The
replay kept the existing ownership, timing and port checks.

The fitted Carbine and belt-fed cases still need retakes. The
Carbine emitter observer sampled before the owner initialized.
The Stalwart and Heavy Machine Gun observers started before
the warm-up had registered an emitter. The MG-43 recorded both
arm settings, but the old route set did not match the scorer.
The retake uses the existing cold-binding and one-round
observers and a longer unmeasured warm-up for the two belt-fed
fixtures.

[Matrix run](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.kaLp1Rfo/casing-matrix-result.json) ·
[Punisher comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.kaLp1Rfo/punisher-reload-comparison.json) ·
[Liberator comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.kaLp1Rfo/liberator-turn-comparison.json) ·
[Deadeye comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.kaLp1Rfo/deadeye-reload-rescored.json) ·
[Prepared retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.pla3008p/matrix.py)

The follow-up qualified the Carbine cold starts, MG-43 and
Stalwart on the same DLL. A final HMG retake used a 70 ms
trigger pulse so the stationary route registered a shot
with Animated Arms enabled. Each route still required
exactly one ammo decrement and a casing owned by that weapon.

The seven fitted cases account for 40 matched casings in both
Animated Arms settings. The largest port gap was 5.106 mm on
a Liberator turn. The HMG's largest gap was 0.447 mm. The
regular build also passed 452 Python tests and 99 shell
checks. The opt-in test artifact remains staged.

[Combined casing evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-submitted-clock.eosjnFhW/casing-coverage.json) ·
[HMG retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-matrix.LfE2yyzs/hmg-support-comparison.json) ·
[Offline shell checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-submitted-clock.eosjnFhW/shell-suite/results.tsv)

### Default activation on the verified HellForge build

The casing correction now starts with first person on the supported
HellForge build. The previous marker file is no longer required. The
existing executable and signature checks still gate installation.
On a clean launch, the fitted Adjudicator fired one round in third
person without changing the correction counters. Re-entering first
person reused the same renderer registration.

On the fresh build, all eight Adjudicator aim-release casings were
within 1.233 mm of the displayed port and drew within 3.917 ms of
emission. One Animated Arms run fell short of the minimum 0.8 speed
ratio against RC4, reaching 0.790. The matched-motion comparison
passed on an independent run of the same DLL. A different
Animated Arms off route fell outside the speed match on that repeat.
The two captures provide a fully matched comparison for each
Animated Arms setting. Across both runs all 16 casings stayed within
1.233 mm of the displayed port.

The fitted Punisher passed its comparison in both arm settings. The
four matched pump casings
drew within 0.456 mm of the port and 4.325 ms of emission, with
the pump emitting roughly 500 ms after the shot.

[Clean launch](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-normal-launch.HqS3Xv1O/clean-launch.json) ·
[Adjudicator measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-normal-launch.HqS3Xv1O/adjudicator-score.json) ·
[Punisher measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-normal-launch.HqS3Xv1O/punisher-score.json) ·
[Adjudicator recording](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-normal-launch.HqS3Xv1O/adjudicator-aim-release.mp4) ·
[Punisher recording](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-normal-launch.HqS3Xv1O/punisher-pump-reload.mp4)

[Matched Adjudicator comparisons for both arm settings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/casing-aim-default-retake.ztcGa9qG/adjudicator-qualified.json)

### Fitted Liberator empty reload while strafing

With Animated Arms enabled, the previous build displaced the support wrist by a median
of 113.81 mm during magazine insertion. The empty reload now hands the underlying arm
back to the native animation when the fitted foregrip releases. The existing planted
pose handles the initial blend, and the fitted reach resumes on the chambered return.

In Riggs’ Room the support wrist followed the native wrist to the trace's 0.01 mm
resolution on all 17 insertion samples with Animated Arms on and off. The replacement
magazine stayed in the support hand in the recording. Both empty reloads loaded 45
rounds and spent one spare. With Animated Arms on, the hand returned within 5 mm of
its pre-reload position 166 ms after the last reload sample. It stayed within 0.18 mm
of that position over the following 59 strafing samples. This capture covers hip fire
on the Liberator with four verified attachments.

[Before and after recording](../../../work/tests/empty-magazine-release.vG14KVvl/empty-reload-before-after.mp4) ·
[Pose measurements](../../../work/tests/empty-magazine-release.vG14KVvl/comparison.json)

### Adjudicator trigger hand on the empty-reload bolt

With Animated Arms enabled, a strafing empty reload moved the native trigger wrist
78.29 mm in one frame when the hand left for the bolt. The planted wrist moved
22.76 mm. Its largest displacement from the native pose during release was 66.97 mm.

The trigger wrist now carries its last seated correction with the moving native wrist
and fades that correction over the existing release. On the same fitted Adjudicator,
the native wrist moved 78.39 mm on the first release frame and the displayed wrist
moved 81.16 mm. The gap fell from 3.78 mm to zero over four consecutive frames.
The support wrist stayed within 0.08 mm of its native position across 17 magazine
insertion samples. Both arm settings loaded 30 rounds from empty and spent one spare.

[Before and after at quarter speed](../../../work/tests/bolt-trigger-release.9PuVOTab/bolt-slow.mp4) ·
[Release frames](../../../work/tests/bolt-trigger-release.9PuVOTab/bolt-comparison.json) ·
[Hand return while strafing](../../../work/tests/bolt-trigger-release.9PuVOTab/regrip.json)

### Penetrator empty-reload retest on the regular rig

The fitted Penetrator used the same candidate DLL as the Adjudicator bolt test
and the same four attachments as the earlier RC4 Penetrator recording. Each mode
started with an empty chamber and magazine. Each loaded 45 rounds and spent one spare.
The ammo observer recorded magazine insertion, chambering and reload completion
in the same take as the hand trace and video.

| Animated Arms | Chambered before reload ended | Fitted reach began before reload ended | Sustained grip after reload ended | Largest wrist drift in following strafe |
| --- | ---: | ---: | ---: | ---: |
| Off | 468 ms | 71 ms | 68 ms | 0.127 mm |
| On | 475 ms | 33 ms | 67 ms | 0.112 mm |

Both reaches began after chambering. The earlier RC4 reach began about 1.20 s
before the reload ended in both modes. With Animated Arms off, that recording
ended without a sustained regrip. The candidate held contact through both
subsequent strafes. Contact here requires at least 120 ms within 20 mm of
the standing wrist position. Frame intervals during reload were at most 40 ms.

[On/off recording](../../../work/tests/penetrator-bolt-handoff.Hlm4pTV8/penetrator-empty-reload.mp4) ·
[Comparison with RC4](../../../work/tests/penetrator-bolt-handoff.Hlm4pTV8/comparison.json) ·
[Chamber and reach timings](../../../work/tests/penetrator-bolt-handoff.Hlm4pTV8/chamber-handoff.json)

### Diligence empty reload on the regular rig

The R-63 Diligence uses the ordinary wrist-return logic. In Riggs’ Room the
test verified the vertical grip, combat scope, extended magazine and muzzle
on the equipped rifle. The player strafed through an empty hip-fire reload
with Animated Arms off and on. Each reload filled 25 rounds and used one spare.

| Animated Arms | First fitted reach after chambering | Wrist drift during the following strafe |
| --- | ---: | ---: |
| Off | 105 ms | 0.417 mm maximum |
| On | 105 ms | 0.078 mm maximum |

The ammo and wrist observers ran alongside each recording. Reload frame
intervals reached 39 ms off and 37 ms on, so the 105 ms values are approximate.
Both hands completed the reload. In both takes the support wrist reached
sustained contact by the first frame after reload exit and stayed in contact
for at least 2.9 seconds. Keep the ordinary return for this rifle. These
takes cover the fitted R-63 with an empty chamber at hip fire.

[Side-by-side recording](../../../work/tests/diligence-empty-reload.7ngi_loj/diligence-empty-reload.mp4) ·
[Chamber timing](../../../work/tests/diligence-empty-reload.7ngi_loj/chamber-handoff.json) ·
[Wrist contact](../../../work/tests/diligence-empty-reload.7ngi_loj/regrip.json)

### Fitted Eruptor casing during the bolt cycle

Eight strafing shots in Riggs’ Room covered an uninterrupted bolt cycle and
three reload-input timings with Animated Arms off and on. The scope,
muzzle, magazine and vertical grip matched the reference fitting. The live
receiver identified itself as `80f1a156d9fa1e36` and the projectile weapon
descriptor as `b6aff2195568767f`. Its casing effect had one render stage.

Six casings emitted 966–969 ms after ammunition decreased, during the
rifle's bolt animation. At emission the camera was moving laterally at
2.83–4.14 m/s. Every casing reached its first draw copy within 4.85 ms
of emission and within 1.05 mm of the displayed port. One leftward shot
queued its casing at the previous port, 139.74 mm from the displayed
port. Its first drawn casing missed the displayed port by 0.95 mm.
Both early reloads used a spare magazine and produced no observed
ejection during their capture. All six observed emissions occurred with
the reload flag clear. This comparison gives no reason to add an Eruptor
exception to the reload logic.

The arm-drive fixture replays the leftward shot with the separate receiver
and projectile descriptor IDs. The scorer also replays the six RC4 and six
candidate Deadeye casings against their saved positions and draw times.

[On/off footage at half speed](../../../work/tests/eruptor-moving-repeat.kobn51ng/eruptor-moving-casings.mp4) ·
[Per-shot results](../../../work/tests/eruptor-moving-repeat.kobn51ng/measurements.json) ·
[Deadeye scoring control](../../../work/tests/eruptor-moving-repeat.kobn51ng/deadeye-scoring-replay.json)

### Fitted Eruptor ejection on the aim-release draw

Eight scoped shots in Riggs’ Room placed the bolt ejection before, on, or
after the draw where the player released aim while strafing. The two
casings emitted on the aim-release draw started 65.975 mm and 66.280 mm
from the displayed port with Animated Arms off and on, respectively.
On the 1280 × 720 capture, those birth positions project 95.5 and
96.2 pixels left of the receiver port. All eight casing centers project
inside the viewport on their first draw. The camera samples used for
these projections are within 4 ms of the corresponding particle samples.
The other six started within 2.015 mm. The first draw copy arrived within
4.45 ms for all eight. The observable fault on this route is where the
casing starts. The shot-to-ejection interval includes the bolt cycle.

The staged RC6 build still has this defect. The harness restored RC4
and verified the fitted primary and ammunition in Riggs’ Room.

[Moving aim-release footage](../../../work/tests/eruptor-aim-bolt.wtypq92b/eruptor-moving-casings.mp4) ·
[Draw and port measurements](../../../work/tests/eruptor-aim-bolt.wtypq92b/measurements.json) ·
[First-draw viewport projection](../../../work/tests/eruptor-aim-bolt.wtypq92b/birth-projection.json) ·
[RC4 rollback](../../../work/tests/eruptor-aim-bolt.wtypq92b/restored-ready.json)

A diagnostic build joined the move callback to the independently sampled
draw number and particle ID on eight more shots. For both same-draw
releases, the game reported shoulder aim after the last scoped tick.
The queued casing matched the current receiver port at the callback,
but the shoulder-aim check discarded the emit before the scene could
update its position. The measured misses were 65.941 mm and 66.316 mm.
The other six callbacks accepted their emits.

The scene path now admits this transition only when the previous watch
saw the scope controller active and the player aiming. It still checks
the local view, receiver, attachment, emitter and queued port. A fresh
watch cannot start in shoulder aim. The Eruptor fixture reproduced the
dropped emit on the prior code and exercises both scope exit and entry
from the hip.

[Callback and draw correlation](../../../work/tests/eruptor-bolt-trace.1QVVIX8E/joined.json)

Build `46d752d` repeated all eight routes on the fitted Eruptor. Both
same-draw releases passed. With Animated Arms off the casing started
1.257 mm from the displayed port, previously 65.975 mm. With Animated
Arms on the casing and port coincided to measurement precision,
previously 66.280 mm apart. The four matched runs strafed at
1.994–2.022 m/s between distinct camera position updates. Measuring
across repeated polls of a stationary matrix had underestimated speed
in the earlier arms-on control. All eight candidate casings started
within 1.605 mm of the displayed port.

The simulation can append the new particle before the renderer copies
its position. In that case the scorer follows the same appended slot
for at most 5 ms and requires its simulation coordinates to stay fixed
until the draw copy agrees. Replaying the twelve independent Deadeye
controls preserved their measured birth positions and draw times.

[Same-draw comparison](../../../work/tests/eruptor-scope-release.ErQagPjB/comparison.json) ·
[Before and after footage](../../../work/tests/eruptor-scope-release.ErQagPjB/eruptor-before-after.mp4) ·
[All eight candidate shots](../../../work/tests/eruptor-scope-release.ErQagPjB/measurements.json)

### RC6 Liberator strafe, scope release and empty reload

A fresh launch in Riggs’ Room verified the RC6 DLL and the same fitted
Liberator as the RC4 control. Each arm setting fired four rounds while
strafing through scope release. Four casings emitted on the release draw
and started within 0.38 mm of the displayed port. Seven of the eight
casings met the position check. With Animated Arms enabled, the shot one
draw before release started 71.89 mm from the port and reached its draw
slot 2.126 ms after emission. The native aim flag was still set, and
the engine had queued the casing at the previous displayed port. The
miss prevents this run from qualifying RC6 across the full timing range.

Both empty reloads loaded 45 rounds and spent one spare magazine.
The support wrist followed the native pose during magazine insertion
in all 17 sampled draws per setting to 0.01 mm measurement precision.
After the last reload sample it returned within 5 mm of its standing
position in 166 ms with Animated Arms off and 169 ms with it on.
The following 60 strafing draws in each setting stayed within 0.15 mm
of that standing wrist position.

[Casing measurements](../../../work/tests/liberator-rc6-scope.qDoj457E/casing-score.json) ·
[Scope-release footage](../../../work/tests/liberator-rc6-scope.qDoj457E/liberator-strafe-release.mp4) ·
[Reload comparison](../../../work/tests/liberator-rc6-scope.qDoj457E/reload/comparison.json) ·
[Empty reload footage](../../../work/tests/liberator-rc6-scope.qDoj457E/reload/liberator-empty-reload.mp4)

On an instrumented RC6 run, the same rifle missed by 65.559 mm at draw
2047, one draw ahead of the native aim flag clearing. The move callback
found the owned particle, but the mod had already cleared its watch on
that draw because the scope controller briefly reported shoulder aim.
Seven other casings in the run started within 0.312 mm of the port.
This is a different event order from the Eruptor case. The watch itself
saw the shoulder flag before the casing entered the queue drain.

The revised watch can carry the same scoped receiver and emitter through
one shoulder refresh. It re-reads the ejector and checks the owner during
the refresh. A second shoulder refresh clears it. The Liberator regression
reproduces RC6 dropping the watch and checks scene correction, expiry
and rejection of an emitter slot replacement with the same particle ID.

[Move callback matched to first-draw casing](../../../work/tests/liberator-pre-release-trace.OBm32JYN/joined.json)

Build `5ec09b5` captured 40 fitted Liberator shots across four comparisons
with Animated Arms off and on. Eighteen casings emitted on the release
draw and twelve on the preceding draw. The largest birth-to-port gap
was 0.408 mm. A read-only observer sampled the candidate's held receiver,
slot and scope-exit flag on the same draw clock as the particle observer.
In the timing sweep, samples immediately before and after five emissions
confirmed the refreshed watch was in use while the native aim flag still
had one draw to go. The three arms-off gaps measured 0.085–0.252 mm and
the two arms-on gaps measured 0.126 and 0.313 mm.

[All forty shots](../../../work/tests/liberator-scope-watch.gfmCRsK1/release-window-summary.json) ·
[Matched callback timing](../../../work/tests/liberator-watch-phase.KSwhWfuM/bracketed-watch.json) ·
[RC6 and corrected footage](../../../work/tests/liberator-scope-watch.gfmCRsK1/liberator-watched-release.mp4)

#### Fitted Eruptor regression on the Liberator casing fix

Build `5ec09b5` recorded 16 Eruptor casings over two complete passes in Riggs’ Room. Each appeared within 1.496 mm of the displayed port. On the matched right strafe at 2.0 m/s, the bolt ejected on the same submitted draw as aim release. The older control missed by 65.975 mm with Animated Arms off and 66.280 mm with it on. The candidate measured 0.340 mm and 0.000 mm respectively. The bolt ejected about 967 ms after the shot in each mode. The first casing draw followed emission by 4.44 ms and 4.21 ms.

An intermediate pass reached the firing area's lateral boundary after consecutive right strafes. The harness rolled that attempt back. The final pass returned toward the firing mark between shots.

[Matched Eruptor measurements](../../../work/tests/eruptor-watch-retest.6xOs74CH/comparison.json) ·
[Eruptor before and after](../../../work/tests/eruptor-watch-retest.6xOs74CH/eruptor-before-after.mp4)

#### Support hand through the RC7 Liberator scope exit

The 40 strafing shots above also captured 600 consecutive hand samples in 40 separate 15-draw windows. Each window spans five draws before the native aim release through nine draws after. The hand trace reports wrist orientation as a rotation vector in receiver space. Applying that rotation to the shipped hand-local handle point and subtracting the fitted grip node position gives its motion relative to the grip. Its largest displacement from the first draw was 0.200 mm with Animated Arms off and 0.195 mm with it on. With arms on the largest individual wrist step was 5.495 mm, while the handle point shifted at most 0.220 mm in one draw. These traces support retaining the wrist rotation as the elbow returns. They cover the fitted Liberator at roughly 30 draws/s.

[Pose intervals](../../../work/tests/liberator-rc7-hand-contact.KyeRHJRl/pose-intervals.json) · [Measurement](../../../work/tests/liberator-rc7-hand-contact.KyeRHJRl/measure.py)

#### Eruptor empty reload on the regular rig

In Riggs’ Room the fitted Eruptor's trigger hand changed the magazine and worked the bolt while the support wrist moved toward the rifle's factory hold. RC7 released its vertical grip. An independent reader of the rendered rig and attachment measured a median palm offset of 139 mm during the bolt work and a peak of 231 mm at the end of the reload. After the reload flag cleared, another 351–352 ms passed before the palm stayed within 5 mm of the handle.

Build `384fb28` recognizes the Eruptor’s gameplay descriptor paired with its actual receiver and follows the settled support pose through the empty hip reload. The support wrist can move along the segment from native carry toward the forward grip. Leaving that segment gives the hand back to the native action. The held-grip check also requires continuous ownership of the fitting. The previous experiment at `292a0bf` still produced a 231 mm gap because its magazine observer did not recognize this receiver/descriptor pair.

The updated run used the same four attachments and one spare magazine per reload, finishing with five rounds chambered and in the magazine combined. Each setting yielded 140 consecutive submitted reload draws. Peak palm error was 0.16 mm with Animated Arms off and 0.13 mm with it on. The trigger wrist traveled 582 mm from its initial pose in both modes. Reload duration was 4.672 and 4.676 seconds. These measurements cover a moving empty hip reload.

[Matched comparison](../../../work/tests/eruptor-braced-ammo.e78qjw1x/brace-comparison.json) · [Rendered contact](../../../work/tests/eruptor-braced-ammo.e78qjw1x/palette-contact.json) · [Before and after](../../../work/tests/eruptor-braced-ammo.e78qjw1x/eruptor-before-after.mp4)

#### Fitted Eruptor with a chambered round

RC8 let the support palm leave the Eruptor's forward grip on a moving partial reload. The measured peak error was 230.88 mm in each arm setting. The magazine started with two rounds plus one chambered, and the game spent one spare and finished with six rounds total. The chamber remained occupied throughout.

Build `2bc34a8` recognizes a chambered start for the forward-grip hold. An unrecognized receiver or a partially resumed magazine with an empty chamber keeps the previous handling. The native reload lasted 2.77 seconds, and the trigger wrist traveled 449 mm. Across 83 consecutive submitted reload draws in each mode, the fitted palm stayed within 0.107 mm with Animated Arms off and 0.149 mm with it on. The replay includes the loaded Eruptor and rejects a mismatched descriptor on the same receiver.

In the same session the fitted Liberator released the support wrist during the magazine change and returned to its fitted hold, in both arm settings. In each pass the wrist followed the native arm without an assisted reach for 53 of 59 reload draws. Each reload spent one spare and ended with 46 rounds total.

[RC8 contact](../../../work/tests/eruptor-tactical-rc8.uurr4bdw/contact.json) · [Updated contact](../../../work/tests/eruptor-chambered-brace.u5yvk7k9/contact.json) · [Fitted Liberator check](../../../work/tests/eruptor-chambered-brace.u5yvk7k9/liberator-regression.json) · [Before-and-after video](../../../work/tests/eruptor-chambered-brace.u5yvk7k9/eruptor-before-after.mp4)

#### Trigger hand leaving the Eruptor during a chambered reload

On RC9 with Animated Arms on, the game moved the Eruptor's trigger wrist 34 mm on the third reload draw. The planted wrist moved 12 mm. Two draws later it moved 11.22 mm farther than the native wrist in a single draw. The maximum separation between the incoming and written wrist was 30.56 mm. These measurements use each pose relative to its receiver and refer to the right wrist. The support palm stayed seated.

Build `f3f5d19` carries the last seated trigger offset into the native reach while the plant fades on recognized chambered reloads, using the existing empty-reload handoff. In the moving Eruptor retest the largest extra step was 5.74 mm and the largest offset was 19.90 mm. With Animated Arms off the largest extra step was 0.09 mm on both builds. The updated build retained support contact within 0.21 mm across 83 reload draws per setting. The fitted Liberator released its support wrist for 53 of 59 reload draws in both settings, regripped, and ended both reloads with 46 rounds. Its trigger wrist took at most 0.16 mm of extra movement in a single draw on the updated build.

[RC9 trigger trace](../../../work/tests/eruptor-chambered-brace.u5yvk7k9/trigger-review.json) · [Updated trigger trace](../../../work/tests/eruptor-trigger-reach.KVYP2vOX/trigger-review.json) · [Moving reload comparison](../../../work/tests/eruptor-trigger-reach.KVYP2vOX/trigger-reach-comparison.mp4) · [Liberator control](../../../work/tests/eruptor-trigger-reach.KVYP2vOX/liberator-trigger.json)

#### First trigger movement during a braced magazine swap

Build `4cbc53b` keeps slight motion at the planted trigger and lets the wrist follow the native reach sooner when the support hand retains a forward fitting during a chambered hip reload. One fixture holds 3 mm of drift before a 16 mm departure. Another sees the departure on the first reload draw. The RC10 fixture failed to release on the 16 mm movement.

The moving fitted Eruptor produced 83 consecutive reload draws per arm setting at about 30 draws/s. The independently read right-wrist palette matched the written wrist to within 0.001 mm on every draw after accounting for the sampler counter advancing once between the hook and its visible palette. The first three native steps with Animated Arms on were 15.90, 11.39 and 34.18 mm. The rendered steps were 15.89, 11.40 and 34.10 mm. Maximum rendered wrist error fell from 19.90 to 0.12 mm versus RC10. The largest extra step during the reload fell from 5.74 to 0.11 mm. The support palm stayed within 0.16 mm of the handle in both modes.

The first session ended during the Liberator recording. The isolated retake loaded the identical DLL and completed both Liberator reloads. In each, the support wrist followed the native animation for 53 of 59 draws, regripped and finished with 46 rounds. The largest extra trigger-wrist step was below 0.07 mm in both settings.

[Rendered trigger comparison](../../../work/tests/eruptor-braced-departure.5PMYcyF1/rendered-trigger.json) · [Eruptor video](../../../work/tests/eruptor-braced-departure.5PMYcyF1/trigger-reach-comparison.mp4) · [Liberator retake](../../../work/tests/liberator-braced-regression.pivbf5pq/liberator-regression.json)

### RC12 moving casing origin and first travel in Riggs’ Room

Run `98cbde66655149529f3174cca88101cc` loaded the packaged RC12 DLL
(`d05cfa0b`) without a casing trial marker. The fitted Adjudicator passed
eight strafing shots at the transition out of aim, four per Animated Arms mode.
The first rendered casing center was within 1.338 mm of the newly settled port
in every shot. In the recorded zero-offset aim-release route, the projected
casing and port overlapped on the receiver in the first captured frame after
birth. The next captured frame showed the casing outside the receiver in both
modes. These are screen projections and do not establish depth occlusion.
[RC12 frames](../../../work/tests/rc12-casing-travel.U2aTu0yM/rc12-projection.png)

For the fitted Punisher, the two mid-pump and two post-pump strafing reloads
emitted 498.9–501.0 ms after the shot. The initial rendered center was within
0.503 mm of the port. The paired simulation and draw samples agreed on both
slot and position. For one event the observer missed the corrected emitter
position; its single newly appended lane identified the casing independently.
Neither early reload produced an observed ejection. [Paired witnesses](../../../work/tests/rc12-casing-travel.U2aTu0yM/pump-witness.json)

The first subsequent movement of at least 1 mm appeared 25.9–34.2 ms after
birth on the Adjudicator and 32.8–33.9 ms on the Punisher. In the archived
stock third-person Adjudicator control the first and subsequent movements
occurred about every 33 ms while stationary and strafing. Preserve the
native timing when evaluating how the casing clears the visible receiver.
[Stock cadence](../../../work/tests/rc12-casing-travel.U2aTu0yM/stock-comparison.json)

### RC12 fitted Liberator with packaged defaults

In Riggs’ Room run `05ab2434e12d4862af78b60d6f4379ff`, RC12 loaded the
settings shipped beside its DLL, with no saved TFP placement or locked-view
preferences present at startup. Both RC12 archives match the tested DLL and
settings. The saved test profile had a per-action Liberator reload placement,
90° Bodycam, wrapped thumb and visible torso. The clean run used the packaged
placement and showed the 80° view with the straight-thumb setting.

The four-attachment AR-23 fired two rounds during the strafe (45 to 43).
Reloading while moving returned it to 46 with one fewer spare magazine.
The support hand was back at the vertical grip in the settled footage.
The reload trace shows one scene where the previous carry pose could not be
reused. It provides no frame-specific measurement of hand contact at that
transition. The filming setup was corrected after the first attempt mistook
a wait-only input for a missing input acknowledgement.
[Full-speed capture](../../../work/tests/rc12-default-liberator-retake.vxb1k07V/liberator-default.mp4)
and [settings and input receipt](../../../work/tests/rc12-default-liberator-retake.vxb1k07V/default-result.json).

### Fresh-profile Liberator tactical reload returns late on RC12

A repeat on the same fitted AR-23 used packaged defaults and the existing
per-draw hand trace. The support wrist moved away on the second reload draw
to work the magazine. The discrepancy occurred at the other end of the
animation. On the final flagged draw (465), the written wrist was 43.2 mm
from its standing offset relative to the grip. At draws 466–468 it backed
away to 46.7, 53.0 and 59.1 mm. The first of three consecutive draws within
10 mm was draw 477, 367 ms after the flag cleared. This sequence used the
same attachment and weapon throughout. The native wrist was already within
0.1 mm of its learned carry at draw 465.

Use this trace to check a handoff change against the actual retreat.
Preserve the magazine reach and the standing hold. A trace sample at the
arm write point measures wrist placement; it does not establish individual
finger contact. [Per-draw measurements](../../../work/tests/rc12-liberator-grip-transition.JzK0ZaYJ/written-contact.json)
and [repeat capture](../../../work/tests/rc12-liberator-grip-transition.JzK0ZaYJ/liberator-default.mp4).

### Fitted Liberator keeps its return through the last tactical reload draw

On the RC12 recording the native wrist on draw 465 was 174.52 mm from the
preceding drawn grip target and 0.084 mm from its learned carry position.
The moving target crossed the 170 mm release threshold. A chambered hip
reload now keeps an already active return while the native wrist is within
10 mm of its learned carry on the same fitting. This rule cannot initiate
a return or acquire a new grip.

The clean-profile retest in Riggs’ Room used the same fitted AR-23, packaged
settings and strafe sequence. Both runs left the grip on draw 408, fired two
rounds and completed the tactical reload with 46. The candidate kept its
target on draw 465. The written wrist was still 59.3 mm from settled carry
there, versus 43.2 mm on RC12. On draws 466–469 it closed to 35.5, 18.2,
6.3 and 0.6 mm. Sustained contact within 10 mm took 67 ms after reload
cleared, compared with 367 ms on RC12. This is one matched moving reload.
[Wrist measurements](../../../work/tests/liberator-tactical-carry.yZ6pnFGa/written-contact.json)
and [in-game recording](../../../work/tests/liberator-tactical-carry.yZ6pnFGa/liberator-default.mp4).

A second clean-profile run of the same binary disabled Animated Arms and
repeated the fitted Liberator route. All written samples in each take
reported the intended arm mode. The wrist returned within 10 mm for three
consecutive draws starting 68 ms after reload cleared with arms off and
67 ms with arms on. Each take fired two rounds on the strafe and ended at
46 after the reload.

Across 45 written strafe draws per setting, the support wrist's grip-relative
offset varied from its standing median by at most 0.128 mm with arms off
and 0.109 mm with arms on. The trigger wrist's receiver-relative offsets
were 1.226 mm and 0.081 mm respectively. Those measurements include firing
during the strafe and cover positions only. [Both traces](../../../work/tests/liberator-tactical-arms-off.YstUnSZF/arms-comparison.json)
and [arms-off recording](../../../work/tests/liberator-tactical-arms-off.YstUnSZF/liberator-default.mp4).

### RC13 fitted Adjudicator moving tactical reload

Two fresh Riggs’ Room sessions loaded the packaged RC13 DLL. Both used the
same four fittings and input sequence, fired from 29 to 28 rounds and
reloaded to 31 using one spare. An earlier arms-on attempt began at 31,
fired to 30 and produced no reload event. It is excluded from the comparison.

The written support wrist reached three consecutive draws within 10 mm of
its standing grip offset starting 101 ms after reload cleared with Animated
Arms off and 132 ms with it on. Both closed continuously after reload. The
target first appeared three draws before the flag cleared with arms off and
two draws before with arms on. Three draws before the flag cleared, the native
wrist was 54.8 mm from learned carry in both recordings. The different first
target draw is a measurable lead for the remaining delay. The timing of the
two traces alone does not identify which condition selected the target.

Across 45 submitted strafe draws the support wrist stayed within 0.130 mm
of its standing offset in both settings. [Both modes](../../../work/tests/rc13-adjudicator-tactical-on.2gNV3ujg/adjudicator-comparison.json),
[return cue](../../../work/tests/rc13-adjudicator-tactical-on.2gNV3ujg/grip-return-cue.json)
and [arms-on footage](../../../work/tests/rc13-adjudicator-tactical-on.2gNV3ujg/arms-on/adjudicator-tactical.mp4).

### Adjudicator acquires the grip one draw earlier during a tactical reload

Three draws before reload cleared, both native wrists were 156.6 mm from
the attachment node and 54.8 mm from their learned carry position. The
RC13 extended threshold used the standing distance to the corrected hand
target. It was 154.3 mm with Animated Arms on and 157.6 mm with arms off.
When the measured distances to the node and hand target agree within 0.5 mm,
a chambered hip reload now also considers the standing distance to the node.
This applies within 60 mm of learned carry, uses 2 mm of clearance and
retains the 160 mm cap. The existing sustained departure and decreasing
distance tests still govern acquisition.

The fitted arms-on Adjudicator retake used the same input sequence, fired
from 29 to 28 rounds and reloaded to 31. Its grip target appeared three draws
before reload cleared. The written wrist stayed within 10 mm starting 100 ms
after reload cleared, versus 132 ms on RC13. On the first clear draw it was
64.2 mm from its standing offset, versus 91.2 mm. The 45 strafe draws stayed
within 0.11 mm of the standing support-wrist offset. The candidate still
needs a live regression on the fitted Liberator. [Timing and grip measurements](../../../work/tests/adjudicator-node-return.9bFTKUIe/comparison.json)
and [captured reload](../../../work/tests/adjudicator-node-return.9bFTKUIe/arms-on/adjudicator-tactical.mp4).

The fitted Liberator regression on this DLL ran both Animated Arms settings
in the same clean-profile Riggs’ Room session. Each take began with 45 rounds,
fired to 43 on the strafe, then reloaded to 46 and used one spare. In each
mode the third draw at or after reload exit started three consecutive wrist
samples within 10 mm of standing carry, 66 ms after exit. On RC13 the same
measure was 67 ms with arms on and 68 ms with arms off. Across 45 strafe
draws per mode, the largest support-wrist offset from standing was 0.123 mm
on and 0.148 mm off. On the first clear draw the wrist was still 42.0 mm
from standing with arms on and 35.2 mm with arms off. This check covers one
moving tactical reload each. [Both measurements](../../../work/tests/node-return-liberator.kvjDXqtf/arms-comparison.json)
and [arms-on footage](../../../work/tests/node-return-liberator.kvjDXqtf/arms-on/liberator-default.mp4).

### RC14 casing position during uninterrupted hip-fire strafes

The packaged RC14 DLL ran in Riggs’ Room with the four-part Adjudicator.
Four shots kept hip fire through the entire route, one each while strafing
left and right per Animated Arms setting. The camera moved laterally at
4.06–4.41 m/s at emission. In each case, the first drawn casing center was
134.5–138.0 mm from the preceding seated port position and within 0.88 mm
of the new position. The first buffer movement of at least 1 mm followed
32.6–33.3 ms later. In the original video crops the new casing overlaps
the receiver on the first captured frame and is visible beside it on the
next. The two video samples were about 33 ms apart. The native stock
third-person control also moved its casing about once every 33 ms.
[Prior and current port distances](../../../work/tests/rc14-casing-travel.j2WE1EHl/hip-prior.json),
[original and annotated frames](../../../work/tests/rc14-casing-travel.j2WE1EHl/hip-projection.png)
and [quarter-speed left strafe](../../../work/tests/rc14-casing-travel.j2WE1EHl/adjudicator-hip-fire.mp4).

Eight additional shots during moving aim release were within 0.913 mm of
the new Adjudicator port. Four emitted fitted Punisher shells were within
0.432 mm of the new port, 499.4–500.5 ms after their shots. The two early
reload attempts produced no observed ejection. This evidence covers these
weapons and timings, not every casing effect.
[Adjudicator](../../../work/tests/rc14-casing-travel.j2WE1EHl/adjudicator-travel.json)
and [Punisher](../../../work/tests/rc14-casing-travel.j2WE1EHl/pump-witness.json).

### Fitted support hand leaving for a chambered magazine change

On the regular Liberator rig with Animated Arms enabled, RC14 submitted a
support wrist up to 279 mm from the game's incoming wrist after the planted
hold had faded and before the fitted grip became a target again. The fitted
IK release was still contributing to the base pose. Clearing that correction
at handoff restored the magazine path, but spent an interval on the very draw
that captured the outgoing hold. That version slipped 33.8 mm before the
native wrist moved. The revised handoff starts the fade on the following
draw of a released, fully planted chambered grip.

In Riggs’ Room the revised support wrist moved 0.047 mm on the first reload
draw. From the fifth draw through the free magazine reach, the submitted
wrist stayed within 0.150 mm of the native wrist in receiver space. The fitted
target returned on draw 54 of 59. With Animated Arms off the support wrist
reached the native path on draw eight, as on RC14. Both settings regained
standing contact within 10 mm at 67 ms after reload exit. Each run consumed
one spare. The arms-on firing input spent one round before the reload and
the arms-off input spent two. These are pose-submission measurements on a
moving fitted Liberator. The side-by-side recording is aligned to the start
of the input sequence. A fake-rig regression exercises the stationary
handoff and moving magazine reach on the Adjudicator and Liberator fixtures.

[Pose measurements](../../../work/tests/liberator-magazine-handoff.Kz7R1TkL/liberator-magazine-handoff.Kz7R1TkL-departure.json),
[carry contact](../../../work/tests/liberator-magazine-handoff.Kz7R1TkL/arms-comparison.json)
and [half-speed comparison](../../../work/tests/liberator-magazine-handoff.Kz7R1TkL/liberator-moving-reload-half-speed.mp4).

The four-attachment Adjudicator repeated the moving chambered reload in
Riggs’ Room on 2253d02. With Animated Arms enabled, the support wrist
moved 0.069 mm on the first reload draw versus 6.671 mm on RC14. Once the
plant faded, the largest difference from the native magazine path was
0.116 mm versus 86.122 mm on RC14. The grip became a target again on draw
53 of 55 in both takes. The three-draw return within 10 mm of standing
started 102 ms after reload exit versus 100 ms on RC14. With Animated Arms
off, the first submitted wrist step was 20.879 mm while the game's wrist
moved 0.008 mm. That separate release still warrants work. Each take used
one spare. The local RC15 TFP-only archive passed the HellForge Add Mods
upgrade from 0.7.0, including checks of the four NEST and 43 DBF-MCM files.
RC4 was restored on the live game after capture.
[Both modes](../../../work/tests/adjudicator-magazine-handoff.t2uahaaD/arms-comparison.json),
[half-speed footage](../../../work/tests/adjudicator-magazine-handoff.t2uahaaD/adjudicator-moving-reload-half-speed.mp4)
and [import receipt](../../../work/tests/adjudicator-magazine-handoff.t2uahaaD/import-result.json).

### Opening draw with Animated Arms disabled

A chambered reload can signal the fitted support hand to release while the
native wrist is still at its learned carry location. The regular arms-off
reach formerly used the preceding draw interval to unwind the grip at that
sample. The first release now spends zero elapsed time when the chambered
hip reload starts from a settled grip within 10 mm of native carry. The
following draw resumes the usual reach solver. A fake-rig case exercised a
stationary first sample and failed on RC15. A separate control moved the
native wrist 120 mm before the first sample and produced the same 119.21 mm
displayed wrist movement on both builds.

Two moving, fitted Adjudicator reloads with Animated Arms disabled measured
0.002 and 0.033 mm of first-draw wrist movement versus 20.879 mm on RC15.
The first attempt's arms-on control fired only one round from 31 and the
reload input consumed no spare. The retake fired two bursts and consumed one
spare in each mode. The arms-off wrist reached the native magazine path within
1 mm on draw eight versus draw seven on RC15. The returning grip target
appeared on draw 53 of 55 in both modes. After reload exit, the arms-off
wrist settled within 10 mm of standing in 101 ms and the arms-on wrist in
100 ms. The opening-draw change leaves a measurable difference later in the
reach. On the sixth draw the arms-off wrist moved 74.6 mm against 40.2 mm
of native wrist travel.
[Per-draw trace](../../../work/tests/adjudicator-seated-retake.FOlbiqPw/adjudicator-seated-retake.FOlbiqPw-departure.json)
and [half-speed comparison](../../../work/tests/adjudicator-seated-retake.FOlbiqPw/adjudicator-moving-reload-half-speed.mp4).

The fitted Liberator repeated the two-burst strafe in both modes. Each take
spent four rounds before the moving reload and consumed one spare. With
arms off, the first-draw wrist step fell from 15.076 mm on RC15 to 0.051 mm.
The submitted wrist reached the native path within 1 mm on draw nine versus
draw eight on RC15. The grip target returned on draw 54 of 59 in both
modes. Standing contact returned 66 ms after reload exit with arms off and
67 ms with arms on. In the arms-on take the largest gap during free magazine
work was 0.141 mm. The arms-off take still shows a faster wrist through part
of magazine travel, including 114.7 mm on draw six versus 68.0 mm of native
travel. [Liberator measurements](../../../work/tests/liberator-seated-release.47BhZtMp/liberator-seated-release.47BhZtMp-departure.json)
and [arms-off comparison](../../../work/tests/liberator-seated-release.47BhZtMp/liberator-moving-reload-half-speed.mp4).

### Follow the native shoulder turn while releasing a fitted hand

The arms-off reach previously unwound toward a solved local rotation from
the last grip frame. During a magazine change the native shoulder and elbow
can already be turning. Applying the current correction to the new joint
while keeping the old rotational target did little for the fitted Liberator.
Peak wrist travel perpendicular to the native wrist step increased from
65.6 to 71.2 mm on that intermediate build. Moving the last full grip solve
onto the current native joint before calculating the fade reduced that peak
to 24.2 mm. The model-arm regression rotates a shoulder throughout the
release and compares wrist endpoints to a rotated stationary control on
every draw. It fails on the previous solver and passes on the revised one.

The fitted Liberator and Adjudicator repeated the strafe, fire, chambered
reload and regrip in one Riggs’ Room launch, once per Animated Arms setting.
Across the first eight moving draws with arms off, the Liberator’s RMS
perpendicular wrist travel fell from 40.0 to 17.1 mm per draw. The largest
step in excess of native travel fell from 46.7 to 34.7 mm. Its initial
140 mm grip offset then declined on every draw until it reached the native
path. Total wrist travel over those draws rose from 594 to 600 mm. For the
Adjudicator the largest excess fell from 39.0 to 28.9 mm, and total travel
fell from 299 to 287 mm. Its wrist reached the native path within 1 mm one
draw later. Arms-off standing contact returned 65 ms after reload exit on
the Liberator and 99 ms on the Adjudicator. Both arms-on upper bounds
during free magazine work were below 0.11 mm. The measurements are
receiver-relative wrist positions for these fitted tactical reloads.
[Directional measurements](../../../work/tests/reload-wrist-path.nUZ1pOuF/trajectory.json),
[Liberator comparison](../../../work/tests/liberator-carried-release.A8O3QIN3/liberator-moving-reload-half-speed.mp4)
and [Adjudicator comparison](../../../work/tests/adjudicator-carried-release.LB7HvMhV/adjudicator-moving-reload-half-speed.mp4).

### Empty-magazine handoff in the regular rig

The RC16 Liberator opened a moving empty reload with 14.217 mm of support
wrist movement with Animated Arms off and 34.840 mm with it on. The native
wrist moved under 0.04 mm in both cases. The fitted hand now keeps its
opening sample when the native wrist is within 10 mm of learned carry.
The arms-off solver fades the grip correction with the moving native
joints through magazine work. The empty-reload return still waits for the
chamber and native carry cues.

With the same four fitted parts the revised opening steps were 0.013 mm
off and 0.025 mm on. Both reloads lasted 90 draws, ejected the empty
magazine, loaded 45 rounds and spent one spare. The support wrist matched
native position on all 17 insertion samples per setting. The fitted target
returned on draw 90 in both builds. The revised arms-off wrist reached the
native path within 1 mm on draw nine and regained standing contact 101 ms
after reload exit. Arms-on contact returned in 100 ms.
[Before and after measurements](../../../work/tests/liberator-empty-handoff.Fn8GjwUQ/empty-score.json)
and [half-speed comparison](../../../work/tests/liberator-empty-handoff.Fn8GjwUQ/liberator-empty-reload-half-speed.mp4).

On the four-attachment Adjudicator, the RC17 opening step was 0.017 mm
with Animated Arms off and 0.033 mm with it on. The maximum support-wrist
offset during insertion was 0.132 mm. Both takes loaded 30 rounds from
an empty chamber and used one spare. The fitted target returned on draw
88 of 90, and standing contact returned 100–101 ms after reload exit.
[Adjudicator measurements](../../../work/tests/adjudicator-empty-support.AtSVUOzK/arms-comparison.json).

### Chambered reload during a strafe reversal, 2026-12-04

Build `b7a6e6e` adds the fitted regrip change directly to RC17. Riggs’ Room
loaded DLL `1e753cd4e5d9640c9b5b4d9744dbc6581a7767f23f3de7665a27498d77b28010`
in session `0e34eee89e7249a8b12d2094142d52cf`. Each rifle had four mounted
attachments. All four reloads used one spare. Contact below means a
receiver-relative wrist distance under 1 mm from the solved grip target.
Frame counts begin on the first draw after the reload flag cleared.

| Rifle | Animated Arms | First contact | Wrist error when carry blending began |
| --- | --- | ---: | ---: |
| R-63 Diligence | On | Frame 6 | 0.022 mm |
| R-63 Diligence | Off | Frame 8 | Carry blending disabled |
| AR-23 Liberator, first take | On | Frame 2 | 0.023 mm |
| AR-23 Liberator, second take | On | Frame 2 | 0.012 mm |

After the Liberator reached full carry weight, the wrist moved at most
0.135 mm and 0.285 mm relative to the fitted grip node over 18 and 20
draws, respectively. The fitted target can move as the elbow turns, so
target error alone cannot measure drift from an already seated hold.
The Diligence recording ended before full carry weight.

### Sidearm interruption on the fitted Adjudicator

In Riggs’ Room session `e897cf9e608d4ea4b957652d3c545ad5`, the same
isolated build switched from the four-attachment Adjudicator to the
sidearm during an early chambered reload while strafing. The reload flag
was present on five draws with Animated Arms on and four with it off.
The sidearm appeared on 22 recorded draws in each pass.

On returning to the rifle, the chamber, round count and spare count
matched their values before the interrupted reload in both passes.
The support wrist came within 1 mm of the fitted target on the ninth
recorded rifle draw in each. A second reload input completed a 55-draw
reload, spent one spare and brought the rifle to 31 rounds including
the chamber. The wrist regained contact five draws after completion
with Animated Arms on and four with it off. These runs cover interruption
before the magazine change.

Session `22dab4761e6046a4a3f62750d9876388` repeated the sidearm swap
later in the chambered reload with the same build and fittings. Both
Animated Arms modes showed 23 reload draws at the earlier timing and
42 at the later timing before interruption. All four returned with
one chambered round and their original spare count. Pressing reload
again took 33 draws, loaded 31 rounds including the chamber and used
one spare. The support wrist came within 1 mm of the fitted target on
draw 8 or 9 after re-equipping and draw 7 after the resumed reload.
Both timings exercised the magazine-out stage. During the resumed
animation, the wrist came within 1 mm of the native pose on the fifth
reload draw with Animated Arms on and the ninth with it off.

### Aiming during a moving tactical reload

Riggs’ Room session `8e4a9fc8cad34a96b44664fde0ac749b` tested the
four-attachment Adjudicator on build `b7a6e6e`. All four chambered
reloads ended with 31 rounds and consumed one spare. Releasing aim
during reload brought the support wrist within 1 mm of its target in
about 200 ms after the last reload draw in both Animated Arms modes.
Entering aim during reload took 201 ms with Animated Arms off and
335 ms with it on.

The latter pass shows two motions. Between draws 365 and 379 the
computed wrist target moved 33.6 mm relative to the grip node as the
rifle rose. On draws 369 and 370 the wrist itself went from 41.2 to
46.6 mm away from where it eventually landed, then closed the remaining
distance. Once both arms reached full carry weight, the span of the
wrist offset from the grip node was 0.21 mm or less over 28 draws.

Session `7179af723a0c403abfcb223037a472b2` reproduced the aim-entry
result on three passes with Animated Arms enabled. On the first attempt,
a repeat, and a repeat after aiming for 1.2 seconds back in hip carry
before the reload, contact took 335–336 ms. Target travel relative
to the fitting was 33.8–34.0 mm in the first 15 post-reload draws.

Candidate `1198f45` uses the learned fitted carry landing when aim
starts during reload before the planted arm has an aimed hold.
Session `9e9ee1dcd32048198f0a146aa7e98839` repeated the same four
Adjudicator passes. Entering aim with Animated Arms on took 202 ms.
On the six draws after the reload cleared, the wrist closed from
116.4 through 88.0, 56.5, 27.1 and 6.4 mm to contact. The target
moved at most 0.1 mm in the fitting's frame over the first 15 draws.
The other three passes took 201 ms. These measurements cover the
Adjudicator's chambered reload with the recorded attachments.

### Empty Liberator magazine work across an aim change

The same spawned four-attachment AR-23 with the Vertical Grip was fired
empty, then reloaded while strafing. Four passes crossed aim entry and
release with Animated Arms on and off. Every pass took 90 reload draws,
chambered a round, filled to 45 and spent one spare. The displayed
support wrist was measured in the receiver frame against the native
wrist before the mod wrote that draw. Draws 10 through 54 cover
magazine work after initial release and before the guided return.

| Build | Animated Arms | Aim input | Mean wrist difference, draws 10–54 | Peak |
| --- | --- | --- | ---: | ---: |
| b7a6e6e | On | Enter | 0.0 mm | 0.0 mm |
| 1198f45 | On | Enter | 0.0 mm | 0.0 mm |
| b7a6e6e | On | Release | 0.6 mm | 24.7 mm |
| 1198f45 | On | Release | 135.1 mm | 286.8 mm |
| b7a6e6e | Off | Enter / release | 134.1 / 137.1 mm | 286.4 / 280.7 mm |
| 1198f45 | Off | Enter / release | 134.0 / 135.0 mm | 286.9 / 285.8 mm |

With `1198f45`, the guided reach opened on draw 55 and the wrist
came within 1 mm of its eventual landing on draw 62 in all four passes.
The planted landing improved aim entry, but the release during the
following reload regressed. A good landing alone does not establish
that the support hand followed the magazine.

In session `dd208d90cbb5474da5c722d9da507b82`, candidate `ddcd555`
sampled the magazine state on an aimed reload and released the previous
absolute grip correction onto the moving native arm. In all four
Liberator passes, written and native wrist positions matched to the
trace precision on draws 10–54. The first draw within 1 mm was draw
5 or 8 with Animated Arms on and draw 9 with it off. Each reach began
on draw 55 and landed on draw 62. The wrist stayed within 1 mm of its
eventual position on the fitting through 15 draws after the reload.
Each pass filled the empty rifle to 45 and consumed one magazine.

Session `899c74a738f949c8b58a9beb824b6038` repeated the four chambered Adjudicator passes
on the same candidate. The support wrist reached the fitting 199–201 ms
after reload exit and the target moved at most 0.1 mm relative to the
fitting in the first 15 post-reload draws. On the 44 magazine draws
measured after initial release and before the guided return, the peak
difference from the native wrist was 0.09 mm across all four passes.
Each reload consumed one spare and left the rifle with 31 rounds.

### Holding the fitted Eruptor through an aim change

On `ddcd555`, entering aim during a moving empty reload released the
support hand after 16 of the 140 reload draws. Starting the reload in
aim and then releasing aim lost the grip on the first draw. The
trigger hand was already performing the magazine and bolt animation.
This occurred in both arm modes in session `8ddb74f2611b478cae058935afd5f944`.

Build `e6fc8fa` kept checking the native wrist's path to the fitting
through aim entry. The render sampler still measured palm errors of
19.9, 26.3 and 15.4 mm on three consecutive draws while the carry
blend faded. Build `9b5a9cb` keeps the blended support arm on the
solved wrist for the duration of that transition.

Session `4cc5384f5c164013bd24e9316fc736a7` used the four-attachment Eruptor.
The table measures the submitted palm in the Vertical Grip's frame
against the expected contact point. All four empty reloads spent one
spare and finished with five rounds.

| Aim input and arm setting | Consecutive reload draws | Median palm error | Peak palm error |
| --- | ---: | ---: | ---: |
| arms-off-enter | 140 | 0.043 mm | 0.190 mm |
| arms-off-leave | 140 | 0.046 mm | 0.132 mm |
| arms-on-enter | 140 | 0.041 mm | 0.140 mm |
| arms-on-leave | 140 | 0.043 mm | 0.164 mm |

The fitted Liberator repeated the same four empty reload passes on
`9b5a9cb` in session `6a58548ec8914f6d95267c0ca959bfb0`.
The support wrist followed the native magazine animation through draws
10–54 in each pass, with a peak difference below 0.01 mm. It landed
on the fitted grip on draw 62 of 90. Each pass used one spare and
finished with 45 rounds.

### RC18 package verification

Riggs’ Room session `85638bc14f8245b6bebb857f29c2d162` verified the
packaged build on the fitted Adjudicator. Entering or releasing aim
during a moving tactical reload brought the wrist back to the fitting
in six draws (199–201 ms) with Animated Arms on and off. All four
reloads spent one spare and finished with 31 rounds including the chamber.

The full bundle and the TFP-only archive contain the tested DLL with
SHA-256 `8b70489f953ed93c901253f04e433f78313ce1f9917f3dacede62cd42e90d9e4`. HellForge’s Add Mods importer replaced an RC17
installation in a temporary profile and preserved its four NEST files
and 43 DBF-MCM files.

### RC18 Adjudicator casing during a steady strafe at 30 and 60 FPS

Riggs’ Room runs `8e879a9f57774031b6e5d7495bcc8209` and
`19ae0728724f43c2a78e88c87b6fdd6b` used the published RC18 DLL and
the same four-part Adjudicator. Each run fired one hip shot to the left
and one to the right in each Animated Arms mode. The third-person control
spent one round with the first-person correction counters unchanged.

| Harness FPS cap | Shots | First casing center to current port | First casing center to previous port | Time until first movement of at least 1 mm |
| --- | ---: | ---: | ---: | ---: |
| 30 | 4 | 0–0.478 mm | 134.6–138.5 mm | 31.6–33.2 ms |
| 60 | 4 | 0–0.388 mm | 67.3–69.0 mm | 14.7–18.2 ms |

Match the seated port to the timestamp of the first drawn casing. The old
scorer looked up the last settled pose within 20 ms of emission under the
same draw counter. At 60 FPS the following palette can already be visible
before the counter increments. That lookup reported a spurious 65–66 mm
error on both rightward shots. The time-matched samples were within
0.57 ms of the first draw in all eight shots.

The 30 FPS footage shows the casing overlapping the receiver on the first
captured frame and clearing it on the next. At 60 FPS, the first measured
movement happens sooner, but the casing can still be hard to distinguish
against the receiver. PipeWire timestamps measure delivery. They do not
establish the physical display latency. Keep the current port correction
for this case. Turning, reversals, and reload interruptions remain separate
reproduction cases.

### RC18 casing while reversing a strafe and turning

In Riggs’ Room run `56a981af13d748a58cacec536c4372ed`, each shot with the
four-part Adjudicator crossed a measured strafe reversal during a camera
turn. The test used the 60 FPS cap. The submitted casing center had a
repeatable error with Animated Arms off.

| Animated Arms | Turn | Camera yaw at emission | Distance to current port | Distance to previous port |
| --- | --- | ---: | ---: | ---: |
| Off | Left | −198°/s | 16.042 mm | 6.067 mm |
| Off | Right | +197°/s | 16.006 mm | 8.755 mm |
| On | Left | −149°/s | 0.000 mm | 5.206 mm |
| On | Right | +203°/s | 0.000 mm | 13.980 mm |

With Animated Arms off the casing matched the intermediate native socket
sample within the trace precision. The next native and palette samples
agreed with each other at the new location. The change was nearly
horizontal and reversed direction with the turn. The steady-strafe
results above therefore cannot establish alignment when turning.

To compare a new capture, run
`python tools/harness/casing_port.py CAPTURE_DIR SCORE_JSON`.
The measurement rejects missing or conflicting settled poses near the
first draw, and checks both the game session and the weapon identity.

The independent repeat (`5c3fd840568e43efa63eded7f916f2a4`) measured
16.247 and 16.042 mm with Animated Arms off and 0.000 mm on both shots
with it on. Rebuilding the port from the live parent socket, receiver
mount local, and port-to-root transform gave the same error at emission.

The existing mod trace identifies the later change. In all four arms-off
shots across both runs, the ejection port at entry to
`tfp_arm_drive_render` matched the newborn casing within 0.006 mm. On
return, it matched the submitted port within 0.007 mm, 16.0–16.3 mm
from entry. Entry and return coincided within the trace precision on
the four arms-on shots. The remaining discrepancy is inside the
arms-off render path. Its individual calls still need to be isolated.

### RC19 fitted hip fire and moving Liberator reload

Riggs’ Room session `59e3f4256c5a4fca90937325fd70889e` fired the fitted
Adjudicator while reversing a strafe and turning. At the first submitted
casing, the measured casing center and current port coincided on both shots
in each Animated Arms mode. The previous arms-off runs missed by 16 mm.
The rendered support palm stayed within 0.17 mm of the grip with arms off.

Session `e53514cb7f25435c8c10bb7d516be0eb` reloaded the fitted Liberator
while reversing a strafe. Each mode spent one spare and finished with 46 rounds
including the chamber. Using the median submitted palm position per draw,
the palm returned within 0.5 mm of its pre-reload position four draws after
the reload flag cleared with arms off and two draws after with arms on.
This covers a chambered reload in hip fire. Other interruption timings
remain open.

The full and TFP-only RC19 archives contain the tested DLL
`76e288e0bccabf44f636a7e600cd9df2fc777e61cfcc88317361daee1153af00`. The HellForge Add Mods core importer replaced an RC18
install and preserved all four NEST files and 43 DBF-MCM files.

### Fitted Liberator holster during a strafe

Two Riggs’ Room sessions ran the same sequence on RC19, with the camera
aimed 4.5° below horizontal. The first used the normal visibility behavior.
The second enabled the existing early armor hide diagnostic. Each session
recorded the Liberator-to-sidearm holster both during a reload and without
a reload. The table gives the percentage of the sampled left side that
darkened relative to both neighboring video frames, at the largest
transient in each holster window.

| Holster | Regular RC19 | Early armor hide |
| --- | ---: | ---: |
| Animated Arms off, ordinary | 39.29% | 1.66% |
| Animated Arms off, interrupted reload | 0.93% | 1.15% |
| Animated Arms on, ordinary | 70.20% | 1.24% |
| Animated Arms on, interrupted reload | 35.97% | 1.19% |

Each of the three baseline spikes lasted one captured frame. The diagnostic
had zero spikes above 10%. On the first head-camera draw, the baseline
showed 29 tracked meshes in all four cases, including the visually clear
one. With the diagnostic, preparation hid all 29 and the draw observed
zero visible. The camera pitch at the last rifle draw for ordinary swaps
with Animated Arms on was −5.96° and −5.90° respectively.

This gives a reproducible test for a holster-specific visibility change.
Individual mesh ownership of the flash remains open. The earlier Plasma
test measured the opposite swap direction. These runs cover one session
per condition and a single fitted rifle.

[Quarter-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-swap-head-mask.054LPtSK/mask-comparison.mp4) ·
[Per-holster draw and video measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-swap-head-mask.054LPtSK/compared.json)

### RC20 regular-rig holster

Session `454e43e127284e60b9610e36a78c1c03` in Riggs’ Room tested the
held-swap armor change in `4ce9b77` without the experimental armor hide
switch. The camera check used the local held body, a current equip
transition and the active head-visibility ownership checks. It hid 29
reappearing meshes before the first head-camera draw in each of eight
holsters. The draw observed zero visible tracked meshes in all eight.

Each fitted rifle ran an ordinary and interrupted moving holster in both
Animated Arms modes. None showed the one-frame left-side obstruction.
The largest measured one-frame darkening across the eight was 1.32% of
the sampled area. RC19 showed the obstruction in three of four matched
Liberator holsters. Both Liberator interruptions returned to 46 rounds,
and the submitted palm came back within 0.5 mm of its pre-reload position
in two draws with Animated Arms off and four with it on. Both Adjudicator
interruptions occurred before magazine removal and ended at 31 rounds.
The pose sampler used the Liberator resource filter during the interrupted
Adjudicator takes, so those captures establish the video and ammo results
only. A later Adjudicator take used the correct receiver filter.

The RC20 full and TFP-only archives contain the tested DLL
`28376c02ba1be4d82584bd5e62b1647182f0a6767e59190db45e07b95e32b1ea`.
HellForge’s core importer replaced an isolated RC19 installation with
the TFP-only archive and preserved four NEST and 43 DBF-MCM files.

### RC20 Adjudicator reload interruption before and after magazine removal

Session `c4a68cf7a002469ebdaa5bc08f64f04e` recorded the fitted Adjudicator
during a strafe in Riggs’ Room at the devnew profile's 30 FPS limit. The
early holster retained the magazine. The later holster followed a live
readback of one chambered round. Each take reselected the same rifle and
resumed the reload. All four finished with 31 rounds and consumed one spare.

The observer checked the Adjudicator receiver and mounted grip. The table
measures the submitted support palm relative to its pre-reload position
on that grip. Contact required a gap under 0.5 mm for at least three
consecutive draws and every remaining draw in the 0.6 s observation window.

| Sidearm interruption | Animated Arms | First post-reload gap | Sustained return |
| --- | --- | ---: | ---: |
| Before magazine removal | Off | 51.0 mm | 5 draws / 167 ms |
| Before magazine removal | On | 50.1 mm | 5 draws / 168 ms |
| After magazine removal | Off | 144.3 mm | 8 draws / 268 ms |
| After magazine removal | On | 140.9 mm | 8 draws / 266 ms |

The rig entry trace explains the three-draw difference. At the last reload
draw in the early interruption, the game's support wrist had already returned
within 1 mm of its learned carry position. After magazine removal it took
three more draws to reach that position. In both cases the written wrist then
took five draws to settle on the fitted target. This identifies the portion
of the reach to compare when testing a quicker landing. Preserve the game's
remaining wrist travel after the reload flag clears.

A separate check of RC20's ordinary strafe before holstering sampled 20
consecutive draws per take. The largest palm departure from its idle position
relative to the fitting was 0.115 mm on the Liberator with Animated Arms off,
0.124 mm with them on, and 0.133 mm on the Adjudicator with them on. The
largest draw-to-draw right-wrist step relative to the weapon socket across
those takes was 0.102 mm. These measurements cover lateral movement in hip fire.

### Which fitted reach owns the Adjudicator return

The RC20 diagnostic sampled the solver state on the same weapon and draw
as the written wrist. After an early interruption the IK reach was
already active before reload exit. The next draw switched to the timed
forward hip return and its progress reached 1 on the fifth draw. After
a magazine-out interruption the native animation continued past the
reload flag and ordinary IK brought the wrist back. Its ease reached
1 on the seventh draw and the submitted palm settled on the eighth.
Both Animated Arms settings took the same paths.

Candidate `b304697` shortened the minimum forward hip return and allowed
ordinary IK a larger share of its joint turn budget once the native
wrist reached carry. A logged-arm fixture reached contact in six draws
instead of eight, within its 24° per-draw limit. On screen the candidate
still took five and eight draws in the four fitted Adjudicator takes.
The new timing check was being reset when the hand released the grip.
The existing rig, weapon, grip and node identity check remains valid
during this part of the reload. The revised experimental branch uses
that check to retain timing across release. RC20 remains the baseline.

### Fitted Adjudicator return after retaining reload timing

On build 25480438 in Riggs’ Room, candidate `1b56e5b` kept the same
receiver and four attachments through each primary–sidearm–primary
sequence. The early holster retained the magazine. The late holster occurred
with one chambered round. Each resumed reload spent one spare and ended
at 31 rounds. The table measures return to within 0.5 mm of the submitted
pre-reload palm position, sustained for the rest of the capture window.

| Magazine at interruption | Animated Arms | RC20 diagnostic | Candidate | Largest palm turn per draw after native wrist reached carry |
| --- | --- | --- | --- | --- |
| Retained | Off | 167 ms (5 draws) | 134 ms (4 draws) | 5.07° → 5.51° |
| Retained | On | 168 ms (5 draws) | 133 ms (4 draws) | 5.23° → 5.58° |
| Removed | Off | 267 ms (8 draws) | 268 ms (8 draws) | 10.21° → 14.99° |
| Removed | On | 267 ms (8 draws) | 267 ms (8 draws) | 10.47° → 15.55° |

The revised forward reach shaved a draw in both early takes. Increasing
the ordinary IK easing budget produced larger turns in both late takes
without advancing contact. Trial `9448e78` retains the shorter forward
reach and restores the original IK budget. These captures included a
strafe at the start of each reload. Movement through the final regrip
requires a separate take with position samples spanning the landing.

The follow-up build `9448e78` repeated all four Adjudicator cases on the
regular rig. With the magazine retained, the submitted palm settled in
133 ms (four draws) in each arm-motion mode. With the magazine removed,
it settled in 268 ms with steadier arms off and 265 ms with them on
(eight draws each). After the native wrist reached carry, the largest
palm turn in either late case was 10.0° per draw. RC20 measured
10.2–10.5° and the rejected larger IK budget measured 15.0–15.6°.
Each resumed reload spent one spare and finished at 31 rounds.

A separate sustained-strafe take released the movement key between the
reload command and position sampling. The character advanced only
about 6 cm. That take cannot establish grip behavior during continuous
lateral travel. Use the input helper's explicit key retention across
commands and verify the character and camera samples through regrip.

### Fitted Adjudicator casing during a turning strafe reversal

Riggs’ Room session `f0675f7970b44feea1dbd9d191b921d2` ran `5a088f1` at
30 FPS. Each shot reversed the strafe direction during camera yaw. The
first submitted casing center matched the current port to the resolution
of the capture in all four shots.

| Steady arms while moving | Strafe after reversal | Distance from previous port | First travel of at least 1 mm |
| --- | --- | ---: | ---: |
| Off | Left | 10.6 mm | 33.9 ms |
| Off | Right | 16.9 mm | 33.9 ms |
| On | Left | 20.1 mm | 36.4 ms |
| On | Right | 40.6 mm | 34.3 ms |

In each recording the first post-birth sample projected the casing onto the
receiver. The second sample projected it clear of the port. The recorded
frames were 30–40 ms apart. The stock third-person Adjudicator traces in
`adjudicator-stock-timing.Ks4PQDHp` gave first travel at 32.8 ms standing,
33.5 ms strafing right and 31.4 ms strafing left. Those stock routes used
a steady heading. They establish the usual draw cadence; they do not
measure a stock turn and reversal.

### Matched turning shots and interrupted reloads

Riggs’ Room session `3aa9c7a71f8f417ebcd163ba754a7c8d` ran `15955a9`
at 30 FPS with the same fitted Adjudicator in both views. Each route
requested a strafe reversal and turn before firing. The delay from the
renderer event to the first submitted casing was 2.2–2.6 ms.

| View | Turn input | First casing travel over 1 mm after birth | Distance from prior port at birth |
| --- | --- | ---: | ---: |
| Stock third person | Left | 33.29 ms | — |
| Stock third person | Right | 33.34 ms | — |
| First person, steady arms off | Left | 33.07 ms | 21.84 mm |
| First person, steady arms off | Right | 32.93 ms | 24.13 mm |

Both first-person casings were centered on the current port at birth.
The right-turn stock shot had a 202 ms gap in camera sampling around
the shot. Its casing draw and travel were measurable, but its turn speed
and strafe reversal could not be confirmed from camera motion.

With continuous strafing in first person, an interrupted reload that
retained the magazine regained grip contact in four draws (133 ms with
steady arms off, 135 ms on). Interrupting during the chamber-only stage
took seven draws (234 ms off, 235 ms on). The camera traveled at least
136 mm per draw through all four returns. Compare future shoulder changes
at the same reload stage and measure peak palm displacement as well as
time to regain contact.

### Gradual shoulder return on the fitted rifles

Session `940520a4337342a3a1a01c625eb64fe2` compared `9d799d9`
against `15955a9` in the same 30 FPS setup. The gradual shoulder
acceleration started once the native wrist was back in carry and the
grip blend had finished. Times below count from the last submitted
reload pose to sustained contact within 0.5 mm of the pre-reload grip.

| Interrupted return | Steady arms | Previous | Gradual |
| --- | --- | ---: | ---: |
| Diligence, chamber only | Off / on | 11 / 13 draws | 13 / 13 draws |
| Liberator | Off / on | 3 / 3 draws | 3 / 3 draws |
| Moving Adjudicator, magazine retained | Off / on | 4 / 4 draws | 4 / 4 draws |
| Moving Adjudicator, chamber only | Off / on | 7 / 7 draws | 8 / 8 draws |

The late Adjudicator peak palm step after the native wrist returned fell
from 20.2 to 17.2 mm with steady arms off and from 19.5 to 16.2 mm with
it on. Both late returns took one additional draw. The wrist solver
and submitted palm reached contact on the same draw in all four
Adjudicator captures. Continuous movement through each return was
confirmed from the camera positions.

On the Diligence the largest late palm step measured 36.2 and 35.4 mm.
The shoulder traveled 36.0 and 35.1 mm on that draw. On draw 12 the
solver and written wrist were at the grip in both modes, but the
submitted palm remained 5.8 and 6.0 mm short until draw 13.
These captures distinguish the earlier shoulder movement from the
single late draw of presentation delay. Keep this timing change
experimental. Trial `fa2686d` starts the extra shoulder travel in
the second half of the grip blend and limits the shoulder to 0.95 m/s.

For ordinary Liberator swap captures, run
`python tools/harness/strafe_hands.py <capture-directory>` to compare
both strafes. The support palm is relative to the fitted grip, the
trigger wrist to the weapon socket, and the ejection port to the camera.
In the four measured strafes of the gradual-shoulder run, the camera
traveled 1.07–1.51 m. The largest single-draw displacement was 0.23 mm
for the support palm, 0.14 mm for the trigger wrist and 3.65 mm for
the port in camera space (values rounded up). Wrist measurements here
cover translation only.

### Earlier shoulder return and mirrored rifle swaps

Session `9632956669c1473090eeac9deeee9d03` tested `fa2686d` at
30 FPS. Starting the shoulder earlier in the settled return brought
the late fitted Diligence from 13 to 11 draws with steady arms both
off and on. Its largest palm step after native carry fell from
36.2 to 27.5 mm (off) and 35.4 to 26.1 mm (on). The solved and
submitted wrists reached contact on draw 11 in both captures.
The fitted Liberator held at three draws in both modes. During a
continuous Adjudicator strafe, early returns took four draws and late
returns took eight draws in both modes. These comparisons use the
preceding gradual-shoulder candidate.

The ordinary fitted Liberator swap was repeated with the strafe
directions reversed. In each order the first strafe took place before
the switch to the sidearm and the second after re-equipping the rifle.
With steady arms on, the support wrist turned 0.900 degrees on one
post-swap draw going left and 0.896 going right. Both pre-swap peaks
and the trigger wrist's peak on all four legs rounded to zero degrees
at 0.001-degree resolution. A separate post-swap recording with no
strafe input had a peak of 0.021 degrees and 6.4 mm of camera travel
in the same interval. That recording has pose and camera samples,
but the input helper rejected a wait-only command before completing
the normal receipt. The follow-up uses a timed wait on the host.

Experimental change `bb7667c` preserves the seated fitted wrist's angle
relative to its grip during camera-anchored planted hip carry. Moving
the fitting 60 mm without rotating it reproduced the wrist turn in the
native fixture. The corrected fixture requires the hand to follow that
translation while keeping each reported wrist angle within 0.1 degree
and the final wrist within 1 mm of its target.

Session `97dbf34124264734adad6a754428f99b` repeated both ordinary
fitted Liberator swap routes with `bb7667c`. With steady arms on,
the peak wrist turn relative to the foregrip after the swap fell from
0.900 to 0.000 degrees on the left strafe and from 0.896 to 0.000 on
the right, rounded to 0.001 degree. The support palm remained within
0.155 mm of its pre-swap hold throughout both measured windows. The
trigger wrist peak rounded to 0.000 degrees on both builds. The separate
interrupted Liberator reload took three draws per arm mode on each build.

The published RC21 DLL and candidate `bb7667c` ran the fitted Diligence
late-interruption sequence in separate Riggs' Room launches. At 30 FPS,
both arm settings went from 14 submitted draws to grip contact on RC21
to 11 on the candidate. After the native wrist reached carry, the largest
draw-to-draw palm step with Steady arms off was 25.2 mm on RC21 and
25.3 mm on the candidate. With Steady arms on it went from 24.9 to
28.8 mm. The shorter regrip still has a visible-motion tradeoff to assess.

After switching from a sidearm back to the fitted Liberator with Steady
arms on, the largest draw-to-draw change in support wrist angle relative
to the grip on RC21 was 0.903° strafing left and 0.877° strafing right.
Candidate `bb7667c` measured 0.000° in both directions at 0.001° reporting
precision. In the stationary control, 100–750 ms into the corresponding
input window, RC21 measured 0.027° and the candidate 0.000°. The camera
traveled 7.9 and 8.1 mm respectively in that window.

The fitted Adjudicator crossed the grip-contact threshold one draw
earlier after an early reload interruption while strafing. RC21 took
167 ms with Steady arms off and 166 ms with it on. Candidate
`bb7667c` took 134 ms in each mode. After a late interruption, both
builds took eight draws (266–268 ms). The camera advanced at least
135 mm per sampled step through contact in all eight recordings.

On the fitted Punisher, the archived RC4 and published RC21 captures
matched the observed strafe speed, reload phase and ejection timing in
both arm settings. RC4 submitted the casing at the prior port on all
four observed ejections, 23.7–53.4 mm behind the current port. At the
first submitted draw RC21 was within 0.045 mm of the current port,
25.9–53.6 mm from the prior port. The current port was sampled within
0.22 ms of that draw. The casing first traveled more than a millimetre
33.0–34.3 ms after its initial draw on RC21 at 30 FPS. The earliest
reload interruption had no matching renderer event in either arm setting.

RC22 repeated the fitted Punisher comparison on HellForge build 25480438,
30 FPS, with Steady arms on and off. On both mid-pump and post-pump
reloads the first submitted casing was within 0.25 mm of the port sampled
at its draw. The preceding port was 24.1–53.3 mm away. The pump emitted
497.5–500.2 ms after firing, the draw followed in 3.9–6.1 ms, and the
first measured motion beyond 1 mm followed 33.5–34.9 ms after that draw.
The early interruption yielded no matching renderer event in either mode.
Both the TFP-only and bundled prerelease ZIPs contain the tested DLL,
SHA-256 `e1d9f8baf143acfe59fea17503c2cd5f00c008daa5419976a0f9467092824365`.

#### Diligence shoulder speed follow-up

The 0.75 m/s shoulder cap in trial `4d3a4ad` took 13 draws to regain
contact on all four late reload interruptions. Both Steady arms settings
were tested twice, in reverse order on the second pass. RC22 took 11
draws under the same input sequence. After the native wrist returned
to carry, the largest palm step with Steady arms on fell from 28.8 mm
to 25.6 and 25.7 mm. With it off, the peak was 25.3 mm on RC22 and
25.4 and 25.6 mm on the trial. Keep RC22. Capping the whole shoulder
return spends two more draws even in the mode where palm motion did
not improve. In the RC22 Steady arms on take, the 28.8 mm step occurred
on draw nine, when the wrist turned only 0.17 degrees relative to the grip.

The slower shoulder trial's two extra draws were split between the solve
and presentation. In all four Diligence returns the solver reached the
target on draw 12. The submitted palm settled on draw 13. In three cases
every observed palm sample on draw 12 held the preceding gap (7.8–9.1
mm), then every sample on draw 13 was within 0.1 mm. The fourth case
had both positions on draw 12. RC22 solved and presented the settled
grip on draw 11 in both recorded modes. Score both points separately
when comparing changes near the end of this animation.

Trial `2e5a819` applies the lower shoulder speed only at full blend
once all three joints turn at most 30 degrees per second. The four
fitted Diligence late reloads solved and presented grip contact on draw
11 (367–368 ms). With Steady arms on, peak palm travel after native
carry was 25.3 and 26.2 mm versus 28.8 mm in the recorded RC22 control.
With Steady arms off, it was 26.0 and 25.6 mm versus 25.3 mm.
These figures compare two trial repetitions with one release take per
mode. Fitted Liberator and Adjudicator comparisons remain outstanding.

The fitted Liberator returned to its foregrip three submitted draws after
an interrupted reload in both settings. RC22 took 102 ms with Steady
arms off and 100 ms with it on. Trial `2e5a819` took 101 ms in each.
The final palm steps into contact were 3.58 and 3.88 mm on RC22,
4.17 and 3.88 mm on the trial.

An ordinary sidearm swap has two distinct parts. In the four post-swap
strafe windows per build (both directions, both settings), neither wrist
turned relative to its mount at 0.001-degree precision. The support palm
moved at most 0.21 mm between draws on RC22 and 0.19 mm on the trial.
Immediately before that strafe, while raising the rifle, the submitted
palm moved 352–387 mm relative to the grip in one draw on RC22 and
385–554 mm on the trial. The ejection port moved only 0.010–0.093 mm
relative to the grip at those steps, while traveling 124–218 mm relative
to the camera. The two rifle landmarks therefore moved together. In the
trial Steady arms on recording the largest step landed about 985 ms after
rifle selection while the receiver was still entering the lower edge of
the picture. The measurement alone cannot establish a visible hand snap.
Before changing equip behavior, locate the glove on the first visible
draws and compare the unmodified game's raise on the same fitted rifle.

The moving fitted Adjudicator completed all four matched interrupted
reloads on `2e5a819`. The camera kept moving through contact, with
character travel averaging 4.07–4.16 m/s. Early interruptions returned
to grip contact on draw four (133–135 ms) and late ones on draw eight
(267–268 ms). RC22 took four and eight draws respectively. The final
step into contact grew by 0.29–0.53 mm in three cases and shrank by
0.69 mm in the late interruption with Steady arms on. Keep RC22 and
set aside the conditional shoulder speed change. Its smaller peak on
the Diligence with Steady arms on did not translate into a consistent
improvement across the other measured weapons.

Four RC22 captures then sampled the support palm and fitted foregrip in
camera space using the lens from the same draw. The scope mount provided
an independent landmark on the footage. Both ends of the largest
grip-relative palm step (355–397 mm) projected below the lower screen
edge on all four swaps, in both strafe directions and both Steady arms
settings. The palm center first entered the viewport 1.046–1.067 seconds
after rifle selection. During the remaining raise, the largest change in
projected palm-to-grip separation on consecutive fully in-frame samples
was 78–91 pixels in the 3840×2160 recordings (29–33 mm of grip-relative
palm travel). These markers locate points on the rig; mesh occlusion can
still hide a point that projects into the picture. The four takes had
grip alignment enabled. The attempted menu click did not change the
saved option, so this session supplies no alignment-disabled control.

A second RC22 session toggled Align left hand to grip using the F10
checkbox and verified the saved value after each click. Both captures
used the same equipped Liberator, sidearm and four mounted parts. With
alignment off, the palm stayed about 149.7 mm from the guided carry
position in both Steady arms modes. With alignment on, it started
85 mm away when it first entered the picture and reached the guided
seat in about 200 ms in each mode. The menu setting was restored.

Those two guided returns approached the grip continuously. The four
earlier guided returns approached it, moved 14–26 mm away, then seated
in 267–302 ms. The second session's camera was at most 24–25 mm from
the rig eye in the first ten measured rifle draws; the earlier four
were 182–224 mm apart. During the retreat, the native wrist moved at
most 0.11 mm relative to the receiver, and the solved shoulder was
translation-limited on all observed steps. Compare the camera-to-eye
distance as well as the input route before attributing a smoother take
to a new build.

The rig-eye shoulder trial (2efa467) reached the same fitted Liberator
in both strafe directions on build 25480438. Each take started with the
projected palm in frame and the camera still 98–111 mm from the rig eye.
The table measures the worst retreat from the hand's closest approach
to its pre-swap seated position, then the time to sustained contact
within 0.5 mm. Pixel distances project that same seated position into
each 3840×2160 draw using the measured grip, port and palm transforms.

| Steady arms | Return strafe | RC22 retreat / contact | Trial retreat / contact | Trial projected retreat |
|---|---|---|---|---|
| Off | Left | 14.3 mm / 267 ms | 0.0 mm / 202 ms | 19 px |
| Off | Right | 25.4 mm / 301 ms | 0.0 mm / 201 ms | 18 px |
| On | Left | 14.3 mm / 267 ms | 16.3 mm / 267 ms | 82 px |
| On | Right | 26.3 mm / 301 ms | 12.2 mm / 266 ms | 78 px |

These are four matched input routes across two launches. Camera offsets
varied between launches. The off-mode result warrants a repeat, and the
on-mode footage still shows the reversal. RC22 remains the prerelease.

Trial 7d32dae observed the sidearm before testing whether the weapon had
a fitted grip. The earlier planted trial (da6a6ad) missed that transition.
Its new shoulder limit ran when the Liberator was first equipped, then
ran on zero measured draws in all four returns to the same rifle. A
native regression replayed that sequence. The shoulder limit ran on nine
draws on first equip and zero on reselect before the change, and nine on
each equip after it.

On the corrected build, the planted shoulder was limited on four draws
before the palm first entered the viewport and seven draws afterward in
both directions. The camera was still 112–131 mm from the rig eye when
the palm entered. The fitted Liberator took 100 ms to reach sustained
contact in both planted takes, compared with 267 and 301 ms in the
matching RC22 routes. The palm reversed by at most 0.3 pixels at 4K
(82.5 and 86.1 pixels on RC22). The largest receiver-relative elbow
step across those visible draws fell from 37–38 mm to 27 mm.

With Steady arms off, contact took 201–202 ms. The mirrored take still
retreated 2.5 mm in grip space and 27.8 pixels in projection; the other
take showed no measurable three-dimensional retreat and 19.7 pixels
in projection. Each build contributed one take per route and setting.

RC23 regression run on the packaged DLL `8db4e0345b1b284c03607e603b0fd1afc2978928643eef154339cebf44087562` in Riggs’ Room: four fitted Diligence late reload interruptions regained grip in 11 draws each, matching RC22 with either arm setting. Four fitted Punisher ejections during strafing had measured port error of 0–0.449 mm and first motion at 31.9–34.1 ms. These measurements cover the tested pump phases and movement routes.

### Fitted Liberator raise with steady arms off

In Riggs’ Room, the experimental DLL `e678c670b2cb73dd0f59053357eed2cfa6e30830a910e3a9658b66135d27d36f` used the shoulder position reachable on the current draw when bringing the support hand back to the fitted rifle. With grip alignment on and steady arms off, the ordinary and mirrored sidearm-to-rifle runs each reached the grip three draws after the palm entered the frame (about 0.10 s at 30 FPS). The same two routes on RC23 took about 0.20 s. The largest increase in projected palm-to-seat distance fell from 19.7 and 27.8 pixels to 0.1 pixel in both 3840 × 2160 captures. These figures describe the Liberator raise and do not assess reloads or pump ejection.

With steady arms on, both builds held the palm within 1 mm of its seat after three draws (100–101 ms). At the tighter 0.5 mm threshold both experimental takes required a fourth draw (134 ms, versus 100 ms on RC23). The third-draw residual was 0.7 mm on the experimental build. Maximum backward movement on screen was 0.1–0.3 pixels in these two takes. Across all four raises the trigger wrist remained within 0.13 mm of its socket-relative starting region. The four takes used matching inputs and fittings; camera-to-eye distances at first visibility differed between runs.

The maintainer reviewed the both-modes trial footage and liked the motion. Keep that fitted Liberator raise as the visual reference for subsequent rifle and reload comparisons. This feedback covers the footage reviewed.

In the fitted Adjudicator moving reload test, all four experimental takes matched RC23 on the frame the palm settled. At 4.05–4.06 m/s the early interruptions retained the magazine and regained contact in four draws (135 ms). Late interruptions removed the magazine and regained contact in eight draws (267–268 ms). On each draw after the reload ended the palm moved closer to its measured grip position. The raise-specific shoulder correction was inactive on all 266 sampled reload draws.

Matched fitted Adjudicator swap recordings used the same sidearm, four attachments and equip/strafe inputs on RC23 and the candidate. With steady arms off, input-to-stable-contact measured 1,243 versus 1,335 ms on the ordinary route and 1,233 versus 1,250 ms on the mirrored route (candidate versus RC23). With steady arms on, those pairs measured 1,238 versus 1,302 ms and 1,237 versus 1,231 ms. Camera timing relative to the input varied between takes. Fully visible consecutive draws showed up to 1.3 pixels of retreat on the candidate and 3.2 pixels on RC23 at 3840 × 2160. Some takes recorded an isolated in-frame palm projection before the rifle entered from below. The visible-only comparison splits the trajectory when the palm leaves the frame. Submitted forearm length stayed within 0.02 mm of its pre-swap length in all four candidate runs.

### RC24 interrupted reload and moving ejection checks

Using the DLL from both RC24 archives in Riggs’ Room, the fitted Diligence regained support-hand contact on draw 11 (368 ms) in four late reload interruptions. Each setting of Steady arms was tested twice. RC23 reached contact on draw 11 in both reference takes. Once the native wrist returned to carry, the largest single-draw palm displacement in grip space was 25.4–26.8 mm on RC24 and 26.5–26.8 mm on RC23.

Four fitted Punisher rounds ejected while strafing, with reload input during or after the pump and Steady arms on or off. At first submission the casing was within 0.25 mm of the current port on all four. The preceding draw’s port was 24.1–53.6 mm away. First submission occurred 4.8–5.3 ms after the pump’s casing event. The first measurable millimetre of simulated travel appeared 32.9–33.7 ms after the particle was created. The submitted particle also started moving at about 33–34 ms and took the same first step as the simulation in each capture. Archived RC4 simulation samples showed a similar 33.2–35.1 ms interval. These comparisons cover four ejections on this shotgun. The early reload route produced no matched casing event in either mode.

The fitted Liberator comparison covered five single shots per arm setting. At 30 FPS the two stationary RC24 casings appeared within 0.14 mm of the current port. All four hip-fire shots taken while turning and strafing appeared within 0.001 mm. Full aim left a 5.50–5.58 mm gap on the leftward route and a 0.21–0.31 mm gap on the rightward route. The archived RC4 moving shots were 73.0–161.9 mm from the current port. Nine of ten routes also matched the baseline turn-speed, strafe and timing criteria. The hip-right turn with Steady arms off was slower on RC24 (76 versus 152 degrees/s).

Seven RC24 Liberator shots preserved the same particle count and allocation through their first movement. These first simulated steps occurred 32.3–33.4 ms after creation. Three aimed shots changed particle count or allocation before both timing measurements could be verified. A separate review of archived RC18 fitted Adjudicator recordings found first simulation movement at 31.9–33.2 ms with a 30 FPS cap and 16.0–17.7 ms with a 60 FPS cap. Together these observations support a frame-dependent first step. The residual leftward Liberator port offset remains a separate alignment issue.

A second RC24 Liberator run reversed the order of the two aimed shots with the same four attachments. With Steady arms off, right then left gave 0.10 and 5.72 mm of port error. With Steady arms on, right then left gave 5.24 and 0.19 mm. The 5.24 mm rightward take turned more slowly than its RC4 control. Across the two runs, all eight aimed casings first matched an intermediate receiver port position within 0.01 mm. The receiver then moved another 0.10–5.72 mm before its pose settled for display. The residual occurs in either direction and on either aimed shot.

Seven of the eight aimed births had a camera sample on the corresponding draw within 2 ms. In all seven, both the port and casing center were behind the camera. All eight moving hip-fire births were aligned with the port below the viewport. While strafing, their centers first projected inside the viewport 31.4–33.4 ms after birth. These measurements describe the projected particle center and do not measure occlusion.

### Diligence support hand on the return to carry

With RC24 and the fitted vertical grip, four late reload interruptions reached the resting palm position 367 ms after the last reload draw. Each run recorded the drawn palm and grip transform together with the camera pose and vertical field of view. Draw 4 was the first draw after the reload with both projected points inside the viewport in every sample. The projected gap decreased on every subsequent consecutive fully in-frame draw in both Steady arms settings. The largest single-draw closure was 71.3–75.9 pixels at 3840 × 2160, on draw 9 in each take. Reprojecting the prior palm into the current grip and camera put 71.4–76.1 pixels of closure on the hand movement itself. The camera and grip movement contributed less than 0.3 pixel on that draw. These measurements establish when the hand catches up in the corrected rig. They do not establish the timing of the underlying game animation with grip alignment off.

Repeating those four interrupted reloads on RC24 with Align left hand to grip off placed the resting palm 152.78–152.79 mm from its aligned position on the same fitted Diligence. It reached its own resting pose in three draws with Steady arms off (100–101 ms), and four with Steady arms on (133–135 ms). At draw 11 it was still 152.78–152.79 mm away. With alignment on, the palm was within 0.04–0.09 mm of its fitted resting position at draw 11. Distances are measured in the mounted grip’s local coordinates with matching attachments, reload phases and ammunition outcomes.

Experimental build `f7859fd` paced the presented wrist turn in grip space once the native wrist settled during a hip reload. Across four matched fitted Diligence interruptions, the largest single-draw closure fell to 50.3–53.5 pixels at 3840 × 2160. The palm kept approaching on every fully visible draw and reached the grip on draw 11 in all four takes (367–368 ms). The limit engaged on draws 4–9 or 4–10, after the reload flag cleared. The earlier experiment at `126ac76` never engaged during these returns because it required a settled grip on the preceding draw. The comparison covers both Steady arms settings on this rifle.

### Wrist timing on shorter reload returns

In Riggs’ Room, RC24 and experiment `f7859fd` used the same four mounted parts per rifle and the same sidearm interruptions. The player kept strafing through the return. Each row shows the number of rendered frames after the last reload frame until the palm stayed within 0.5 mm of its pre-reload position in grip space.

| Fitted rifle | Interruption | Steady arms | RC24 | Paced wrist |
| --- | --- | --- | ---: | ---: |
| Adjudicator | Before magazine removal | Either | 4 | 4 |
| Adjudicator | After magazine removal | Either | 8 | 9 |
| Liberator | Before or after magazine removal | Off | 3 | 3 |
| Liberator | Before or after magazine removal | On | 2 | 3 |

On the late Adjudicator return with Steady arms on, the wrist was within 0.17 mm of its settled position on frame 8, with 4.78 degrees of wrist rotation left. The palm was still 4.27 mm away. All eight Liberator takes completed with 46 rounds and used one spare magazine. These recordings are the controls for checking whether easing out the angular limit over the last 30 mm of wrist travel preserves both the short returns and the Diligence improvement.

RC25 eases out the wrist turn limit over the final 30 mm. In the matched game run with build `83fff566`, all four Diligence takes reached the fitted grip on draw 11 (367–368 ms). The largest single-draw closure at 3840 × 2160 fell from 71.3–75.9 pixels on RC24 to 51.0–53.1 pixels, with no reversal during the fully visible approach. The Adjudicator matched RC24 on draw 4 before magazine removal and draw 8 after removal in both settings while strafing at 4.06–4.10 m/s. The fitted Liberator settled on draw 2 in all four cases. RC24 took two draws with Steady arms on and three with it off. Each Liberator reload finished at 46 rounds with one spare spent. These results cover the moving rifle setups tested in Riggs’ Room.

### Regular Liberator carry after the hand seats

RC25 recorded the fitted Liberator with the Bodycam camera style. Each of four reload interruptions was repeated with only **Weapon movement** switched off. The comparison starts 650 ms after sustained palm contact and ends before strafe release. Each moving sample window has at least 40 consecutive render frames at approximately 4.1 m/s. A second window covers standing still after release.

During the moving windows, across both weapon movement settings, the support palm spanned 0.18–0.27 mm relative to the mounted grip. At the projected forearm midpoint, the 95th percentile of per-frame travel at 4K was 16.4–20.6 pixels with Weapon movement on and 12.8–19.5 pixels with it off. Reprojecting the preceding forearm point with the current grip and camera transforms isolates the part due to motion within the rig. That component was 0.46–1.36 pixels with Weapon movement on and 0.23–0.60 pixels with it off. While standing, the same component stayed at or below 0.38 pixels. This measures the projected point, which can move with the rifle and view even while the hand stays seated.

With **Weapon movement** on, four matched RC25 Liberator tests switched the saved camera style from Bodycam to Stable. Once the palm had settled, the 95th percentile of forearm midpoint travel at 4K fell from 2.92–4.27 to 1.70–2.40 pixels per draw while standing. During the sustained strafe the ranges were 16.42–20.56 pixels with Bodycam and 13.60–17.74 with Stable. In 12 moving windows spanning the camera and weapon-movement comparisons, the largest frequency component of the projected midpoint was 1.3–2.0 Hz over 1.4–1.5 seconds. This describes straight strafing at the 30 FPS cap. Rapid changes of heading need a separate test.

Two further Bodycam takes switched styles in the same game session. The fully visible steps after the late interruption had 95th-percentile forearm motion within the grip of 0.24–0.29 pixels. The change in the world-space grip-to-eye separation contributed 14.27–19.51 pixels and camera rotation plus field of view contributed 7.11–8.65 pixels. In the Stable take with the same world-space trace and Steady arms off, the corresponding figures were 0.30, 18.65 and 1.41 pixels. Contributions were averaged over all transform-update orders and recombined as vectors per draw. Their separately reported magnitudes and percentiles are not additive.

### Rapid turns with the fitted Liberator

In Riggs’ Room, RC25 run `4f743aab43c44457a5c83a445934c9dc` recorded four Bodycam takes with Weapon movement enabled. Steady arms was tested both on and off, standing and strafing. Each take alternated four signed turns. The largest reversals spanned 48–56 degrees, with peak speeds of 335–347 degrees per second. The strafe takes covered 5.52 and 5.64 metres. All four retained the same fitted rifle and ammo.

The 259 sampled draws were consecutive within each take. Across takes, the support palm’s largest displacement from its pre-turn position on the grip was 0.11–0.14 mm using the median sample of each draw. The trigger wrist moved at most 0.10 mm relative to the weapon socket. A single observer reading with Steady arms off placed the palm 199 mm from its carry position. It was the last reading of draw 2102: the left wrist, right wrist and socket already had draw 2103’s transforms. The next reading 0.94 ms later put the palm back on the grip. Six surrounding recorded frames showed the hand on the rifle. This is consistent with reading the arm and grip during an update. These takes cover hip carry with the Liberator.

### Shoulder aim and reload during rapid turns

The RC25 fitted Liberator entered and left shoulder aim during rapid yaw reversals in run `16982c8ff28544d6b26bbeb2e4b8d73f`. The four standing and strafing takes each covered about 58 degrees while aimed. With Steady arms off, the support palm stayed within 0.15 mm of its hip reference throughout. With Steady arms on, entry peaked at 2.42 mm standing and 1.71 mm strafing, and returned within 0.5 mm in three and two draws respectively. Reprojecting the palm and its seated location through the same grip and camera gives peak differences of 4.27 and 2.37 pixels at 4K during the first four aimed draws. All those projections were in frame.

Run `a8a7722770b842218d1e6cbc8f51e338` repeated a chambered reload with two sequences of yaw reversals, standing and strafing with both arm settings. The turn spanned 56–57 degrees during each reload, and both strafe takes covered 14.24 metres across the input sequence. Each take ended with 46 rounds and spent one spare magazine. In all four takes the support palm reached sustained contact three draws after the reload flag cleared. Once seated it stayed within 0.21 mm of its pre-reload position. This measures the return to the foregrip. Magazine handling during the reload is a separate observation.

### RC26 shoulder-aim contact

Four standing repeats on each build held the camera nearly still through entry into shoulder aim and then turned while aimed. Three RC25 repeats showed palm displacement of 1.69–1.74 mm. The first repeat after equipping the rifle showed only 0.09 mm. Correcting the entire wrist transform reduced the displacement, but the three repeat entries turned the wrist about 23 degrees in one draw, compared with 6.6–6.8 degrees on RC25.

RC26 applies the small positional correction at the upper arm while its carry pose fades. The correction uses the fitted handle point in the current hand pose. The wrist angle and elbow bend continue through their existing animation. On the fitted Liberator, the four RC26 repeats kept the palm within 0.15 mm of its settled contact at aim entry. The largest wrist turn was 5.0–6.6 degrees per draw and the largest elbow step was 29.0–29.6 mm, within the RC25 range of 27.5–29.8 mm. At a visible point 30% of the way from wrist to elbow, the part of motion attributable to the arm relative to the grip peaked at 13.4–15.0 pixels at 4K, compared with 15.9–17.2 pixels on RC25.

Four further RC26 takes turned during aim entry. With Steady arms on, peak entry displacement fell from 2.42 to 0.16 mm standing and from 1.71 to 0.16 mm strafing. Steady arms off remained below 0.1 mm in both entry windows. These eight takes recorded 787 draws without a missing draw within a take. The RC26 run was `40922a49e998435fb0b1ab633c79a7ae`, build `6abae379`. Full install and TFP-only upgrade both loaded that binary through HellForge’s mod installer.

On the fitted Adjudicator, run `71b828a311184a6c8faab95ba0e45394` repeated the same eight aim-entry takes. With Steady arms on, the peak palm displacement during a rapid turn fell from 1.82 to 0.11 mm standing and from 1.53 to 0.20 mm strafing. The wrist still turned up to 10.05 degrees per draw in the standing turn. With Steady arms off, both RC26 takes stayed within 0.11 mm at aim entry.

A separate strafe test entered shoulder aim during a chambered reload, then released aim after the palm had returned to the foregrip. With Steady arms off, the return took five draws on both builds. On lowering the rifle, the palm briefly moved away again for five draws, peaking at 2.68 mm on RC25 and 2.64 mm on RC26. This reproduces a second displacement after the original return to contact.

### RC27 lowering the Adjudicator after an aimed reload

Riggs’ Room run `2fcc1e3eca8d4015860555a32db0e6e1` used the same rifle, four attachments, inputs and starting ammunition as the RC26 comparison. The candidate DLL was `6a5ba333`. With Steady arms off, the palm re-established contact five draws after the last reload draw in both runs. On the fourth draw after releasing aim, the displacement fell from 2.640 to 0.010 mm. Both points projected inside the frame throughout that draw. Their projected separation fell from 5.08 to 0.02 pixels at 3840 × 2160.

Across all four moving reload takes, the hand returned in five or six draws, matching RC26 in each case. Its subsequent displacement stayed below 0.20 mm. Each tactical reload ended at 31 rounds and spent one spare. Compared at equal fractions of the active reload, the median difference from the RC26 palm path was 0.36–0.56 mm across the four takes. Eight separate aim-entry takes stayed within 0.15 mm on this build.

The correction applies when both endpoint poses already hold the fitted handle. It lets the wrist turn around the palm contact point. A regression replays the captured arm poses through 51 blend positions, with separate controls for an offset grip and travel to and from a free-hand action.

### Moving bursts on the fitted RC27 Liberator

Run `dd6857a90b814888aea686d850a4ac25` compared a right strafe with and without a six-shot burst, with Steady arms on and off. Each take used the same four attachments. Shoulder aim stayed off in the observed windows. Peak palm displacement in the grip frame was 0.118 mm firing versus 0.116 mm in the dry control with Steady arms on, and 0.128 versus 0.133 mm with it off. Recoil still moved the rifle and trigger wrist.

The renderer and ammo traces matched all 12 spent rounds to individual casings. At their first submitted draw, all 12 matched the current port at the precision of the trace. The previous draw’s port was 49–138 mm away. Elapsed time from the observed ammo change to the particle draw was 3.2–4.4 ms. The camera’s lateral velocity at those draws was 1.52–4.32 m/s.

All 12 casing centers started below the viewport. Nine first projected inside 32.5–67.3 ms later. The other three traces ended without a confirmed in-frame sample. These timings measure the particle center’s projection. The cropped game footage does not establish the first frame of visible brass against the weapon.

The 115° locked field of view brought the Liberator’s ejection port on screen in run `bf92bec4f21b40d9baaa779db91657ab`. Both six-shot bursts again matched all casing births to the current port. The previous draw’s port was 49–138 mm away. All 12 casing centers projected inside the frame on their first sample. For the first shot of each burst, the capture about 10 ms after the particle draw shows illumination on the rifle. The next capture, at 43 ms with Steady arms on and 44 ms with it off, shows a distinct casing to the right of the receiver and the bright muzzle flash. The 30 FPS capture cannot resolve when the casing first cleared the receiver between those images.

At the same 115° field of view, run `324e9e6448a64011bd2d64692a0d866b` repeated both six-shot strafing bursts at 59.68–60.23 measured FPS. All 12 casing centers again started in frame at the current port. The previous draw's port was 25–69 mm away. The first measured casing displacement was 7.5–12.9 cm at 60 FPS versus 15.1–25.6 cm at 30 FPS. Both rates placed the casing correctly during a sustained right strafe. These runs do not cover a direction change while firing.

In RC27 session `e35362ed2fd242b6a62fe670b0b4e51e`, each fitted Liberator burst fired eight rounds while the player reversed strafe and turned. Camera velocity changed sign mid-burst in all four takes (both directions, Steady arms on and off). Of 32 casing births, 30 matched the current port. The fourth shot in two takes matched the previous port instead. Its error was 2.750 mm turning right with Steady arms off and 1.127 mm turning left with it on. The measured palm displacement relative to the fitted grip stayed below 0.15 mm in all four takes. The owned particle events reached their first draw 2.43–4.71 ms after the observed ammo changes.

The RC28 candidate repeated the four eight-shot bursts in session `364985d76f3344f69f7e25669af8c19c` at 59.65–59.82 measured FPS. All 32 births matched the current port to the trace's 0.001 mm reporting precision. On the right-to-left reversal with Steady arms on, the port moved 1.907 mm across the fourth shot, inside RC27's 5 mm tolerance. The candidate corrected it. Its largest support-palm displacement across the four bursts was 0.161 mm. This tests turning through a direction change with the fitted Liberator at 115° FOV.

### Interrupted shoulder aim on the fitted RC30 Liberator

Riggs’ Room run `37db5e9f933b43098f8e802de867923d` recorded a stationary Liberator with four attachments, Steady arms on, a 90° field of view and a 30 FPS cap. Each input began at hip level. The game registered all four presses as shoulder aim. The receiver landmark was the ejection port measured relative to the camera, using the median sample for each draw. Every draw in the four measurement windows was present.

| Aim input | Observed aim state | Maximum displacement from hip |
| --- | --- | --- |
| 80 ms | 99 ms | 39.3 mm |
| 130 ms | 133 ms | 72.9 mm |
| 200 ms | 201 ms | 124.7 mm |
| 800 ms | 802 ms | 126.0 mm |

On both short holds the rifle turned back from its partial raise. Six draws after the game cleared shoulder aim, the port was within 2.3 mm of its starting position. The normal-speed footage and consecutive draw samples support keeping the current timing for this setup.

Reviewing the forearm separately revealed a one-frame loss of the armored sleeve on entry in all four RC30 takes. The separate hand observer also caught one sample 149.7 mm from the planted palm reference, although the per-draw median hid it. The first shoulder scene had already rejected the planted skin pose before the evaluated arm reached the renderer.

Candidate run `6be76a7a5c3f4ecd8ae60e4399a0e27b` repeated the four holds with the same Liberator fittings. The sleeve stayed visible across the entry frames. Every sampled palm position stayed within 2.1 mm of its pre-entry reference. Short releases still reversed partway through the raise. The range was darker on the candidate run. Each clip was also checked with a contrast curve held fixed across its frames.

### Fitted Adjudicator shoulder entry with both arm settings

RC31 session `b52827fa26eb478aa139cb1c39115111` reproduced the one-frame forearm flash with Steady arms off on the 80 ms tap. The corresponding footage with Steady arms on held the sleeve in place. The support-hand-only path still rejected its last fitted hip pose on entering shoulder aim.

Session `e866d5751e8047658182db7867d65529` repeated the 80, 130, 200 and 800 ms inputs in each mode with the same four mounted parts. The sleeve stayed visible across all eight entries. The largest sampled displacement of the palm contact point relative to its pre-entry position on the foregrip was 0.233 mm with Steady arms on and 0.173 mm with it off. Each scored window included consecutive draws. The range lighting differed between sessions. Comparisons used adjacent frames within each recording.

### Releasing shoulder aim during the Adjudicator’s regrip

RC32 run `6e9b33718f3e4c0d953d3ece1fa56cad` compared two strafing tactical reloads on the fitted Adjudicator in both Steady arms modes. Pressing Aim about 67 ms into the reload and releasing it during the hand’s return restarted the reach about 25 mm from the grip. The palm regained sustained contact 433–435 ms after the last reload draw. Releasing Aim earlier, while the hand was away on the reload, gave a 200–201 ms return.

In run `2ff11a2fccae4062ae2df2eac745175f`, the returning hand finished the reach before rotating between holds that meet at the same contact point. The late-release takes regained contact in 199 ms with each arm setting. The early-release controls took 200–202 ms. All four reloads reached 31 rounds, used one spare magazine, and moved the palm about 570 mm from the grip during the reload. Contact means four consecutive draws within 0.5 mm of the observed pre-reload contact point.

### Releasing shoulder aim during the fitted Liberator’s regrip

RC33 Riggs’ Room runs `7e4b1b03c8024fb19e00fc4715377bc6` and `e1e0d89565674e66b5884f8b95b0be1b` recorded eight strafing tactical reloads at 30 FPS with the same four mounted attachments. Each run tested Steady arms on and off. The first run released Aim after contact or early in the reload. For the second run the late input moved 130 ms earlier. On the first draw with Aim released, the palm was still 4.3 mm from its pre-reload contact point with Steady arms on and 4.9 mm away with it off. Both reaches finished on the next draw.

Across all eight takes, sustained contact began 66–68 ms after the last reload draw. Each reload finished with 46 rounds and consumed one spare. In both takes that released Aim during the reach, the palm stayed within 0.2 mm of its original contact point for the remainder of the action window.

### Pressing Aim again during a seated wrist turn

Riggs’ Room runs `27403f394f29419b913151d2ba0c6d6e` (RC33) and `f7764eb63ae241d49aedc023151e2d04` (candidate) recorded the fitted Adjudicator at 30 FPS in both Steady arms settings. After a strafing tactical reload the player released shoulder aim, then pressed Aim again four draws later. Separate controls kept Aim released. The reference was the settled pre-reload wrist orientation relative to the foregrip. Every draw in each reversal window was captured.

With Steady arms on, RC33 continued turning toward hip from 11.77° to 19.61° after the second press. With it off, the angle grew from 12.84° to 20.60°. On the candidate the angle to the shoulder pose decreased on the next draw in both takes, from 7.44° to 7.01° and from 8.35° to 7.85° respectively. The palm stayed within 0.11 mm of the fitted handle from the second press through the next ten draws. When Aim remained released, both builds completed the turn toward hip. The recordings used different range lighting.

### Fitted Liberator wrist reversal while strafing at 60 FPS

RC34 run `8ed4641707434d6b90711f5dfd91cd2e` kept the strafe input down through the reload, Aim release and second press. All four takes used the same four mounted attachments in Riggs’ Room. The measured draw rate was 59.70–59.99 FPS. Across each scored window the camera advanced along the strafe direction on every draw, at a minimum of 1.90 m/s. Every reload finished with 46 rounds and used one spare magazine.

The second press registered eight draws after Aim release in both modes. On the next draw the wrist angle to its pre-reload shoulder orientation decreased from 11.42° to 11.25° with Steady arms on and from 12.82° to 12.62° with it off. It continued decreasing over the next nine draws. The palm stayed within 0.15 mm of the fitted handle throughout those eleven draws. When Aim stayed released, the wrist continued toward hip in both controls.

A separate screen-space review tracked the rear optic in 109 captured frames across the four Liberator takes, from approximately 90 ms before Aim release to 420 ms after. The tracker followed the same patch forward and backward within one pixel at 960×540. The optic remained visible in all four windows. Three windows contained gaps of about 32–33 ms between captured frames even though the native trace contained consecutive draws. Four individual camera reads reported a height near 1040 m amid readings near 522 m. The closest captured images and their neighbors showed the firing lane throughout. These reads alone cannot establish a visible camera jump.

### Fitted Punisher pump ejection at 60 FPS

RC34 session `6fc9d0f6bb5946caba115f5c60c904bb` tested reload input at three points after firing while strafing in Riggs’ Room. The fitted Punisher carried the same two attachments in both Steady arms modes. The median native draw interval corresponded to 59.41–59.69 FPS. All six shots spent a round. The early reload in each mode had no matching casing event. The remaining four shells were within 0.185 mm of the current port at their first submitted draw. The preceding port was 12.6–27.3 mm away. The first draw followed the pump event by 4.46–5.42 ms. The first measured shell travel beyond one millimetre followed that draw by 15.2–18.2 ms.

With Steady arms off the mid-pump reload state began 49.2 ms before the shell event. With it on, reload was active at the event and both state changes shared a sampled timestamp, so their ordering is unresolved. The post-pump controls entered reload 272–285 ms later. These measurements locate the shell in the renderer. They do not time the first visible pixel of brass.

### Casing origin during sustained shoulder aim

RC34 session `88187d4410b2446287c72133b98aa289` repeated the fitted Punisher strafe with shoulder aim held. All four observed mid- and post-pump shells first appeared at the previous draw’s port, 19.3–34.5 mm from the current one. The same session recorded six shots from a fitted Liberator in each Steady arms mode. All twelve casings also started at the previous port, 33.1–33.8 mm behind the current one.

In Punisher candidate session `0ed2739f97254d30a18626d7d84929d6`, the first drawn shell was within 0.21 mm of the current port in all four matched cases. The earliest reload in each mode produced no observed emission on either build.

Session `62e89fefaf854fe99e6a91ea9e1aa158` tested the combined socket correction with the same attachments and strafes. All twelve Liberator rounds and all four observed Punisher shells started within 0.25 mm of the current port on the first draw. Steady arms off and on each accounted for six rifle rounds and two shotgun shells. Other receivers were outside this live comparison.

In the RC35 Liberator burst recording, all twelve casing centers were below the 3840×2160 frame at birth. The first submitted particle position at least 1 mm from its origin followed 15.7–17.9 ms later. Ten casing centers entered the camera rectangle after 33–69 ms. Two stayed outside it until their particle slots could no longer be followed. In crops of the first shot in each arm mode, the visible end of the casing crossed the lower-right area around 52–55 ms after birth. The time for the shell to enter the picture accounts for the apparent delay on these takes.

The fitted BR-14 Adjudicator repeated the sustained right strafe in sessions `e28fbc92282649a89af4894eac59ec5a` (RC34) and `07230e05d9eb410d857ab345fc8bafc4` (RC35). Each session recorded five rounds per Steady arms setting with the same four attachments. All ten RC34 shells started at the previous port, 32.8–33.9 mm behind the current port. All ten RC35 shells started within 0.62 mm of the current port, inside the camera rectangle, and moved at least 1 mm within 15.0–17.4 ms of the first draw. Across 35 consecutive draws per RC35 burst, support-palm drift from its pre-shot foregrip position peaked at 0.11 mm. The firing wrist moved up to 1.20 mm relative to the weapon socket.

### Deadeye lever ejection during sustained shoulder aim

RC35 run `945c49bc345c4f65a229fbe0904efed9` and RC36 run `e919042578314d64aa1475be6a4430b9` used a fitted Deadeye in Riggs’ Room at 60 FPS. Each Steady arms setting had a stationary shot and one shot in each strafe direction. The native shoulder flag was held through lever ejection in all twelve takes. On RC35 the shell first appeared at the previous port, 4.3 mm behind the stationary port and 30.8–35.7 mm behind the strafing port. On RC36 all six births matched the current port to the measurement precision (0.001 mm). The shot-to-ejection intervals were 381–384 ms on RC35 and 383–387 ms on RC36. The game’s lever animation still determines when the shell ejects.

The shoulder watch also replays the existing authored-socket fixtures for the Carbine, Eruptor, MG-43, Stalwart and heavy machine gun. In those offline cases the casing and belt-link particles retain separate identities. The live result above covers the Deadeye.

### Fitted Stalwart case and belt-link ejection

RC35 session `25f63127f6ca48a9b2ed9440c36f7c0a` and RC36 session `8bf22b25135c45d38236b0109ac914a1` repeated stationary, left and right shoulder-aim shots with the same four Stalwart attachments in both Steady arms settings. All four strafing RC35 casings started about 33 mm behind their port. The four RC36 casings matched the current casing port (node 38) to the measured precision. Their separate belt links still started 33.2–35.6 mm behind the current link port (node 39). The first submitted link position matched its queued origin and the previous position of node 39 on all six shots. The recorded link effect and slot were distinct from the casing effect and slot.

RC37 session `8c77f4c1c5464bfab0f0aa54d393eb0f` repeated the six shots. On both strafes in each mode, the first submitted casing and first submitted link matched their respective current sockets to the measurement precision (0.001 mm). Across all six shots, including the stationary controls, the maximum casing error was 0.108 mm and the maximum link error was 0.098 mm. Simulated and submitted link positions agreed to within 0.05 mm for every shot. The original support-slot inventory and settings were restored.

### MG-43 shoulder ejection

RC37 session `9da299cb6e5e4301a5a0c3dc68d85f78` tested a three-attachment MG-43 with Steady arms on and off. Both particles matched their respective current nodes (casing 18, belt link 29) during all four strafing shots. Including the stationary controls, the largest first-draw errors were 0.247 mm for casings and 0.246 mm for links. In the Steady arms off right strafe, the simulation held the corrected positions around 1.5 ms after the event. The link and casing appeared in the sampled draw buffers around 20.0 and 20.3 ms after the event, both during game frame 846. The 65.8 ms gap between captured video frames across this shot limits visual timing conclusions.

### MG-206 shoulder ejection

RC37 session `0db059ecf2e64f5e97d0e3649303a5d8` tested a fitted heavy machine gun in Riggs’ Room. With Steady arms on and off, the first submitted casing matched node 18 and the first submitted belt link matched node 16 to the observer’s 0.001 mm reporting precision. This held for the stationary shot and both strafe directions in each mode. During the four strafing shots the previous ports were 32.1–35.3 mm away. The harness restored RC4 and verified the saved settings after capture.

### Fitted Liberator reload through rapid turns on RC37

Session `27d04fcb7a6340a0ba0112a77741edf5` repeated the RC25 tactical-reload route in Riggs’ Room. Four mounted attachments stayed on the Liberator. Each reload included a 56–58° yaw sweep, standing or strafing, with Steady arms on or off. The palm measurement uses the submitted support hand relative to the fitted foregrip and its own pre-reload position.

All four takes returned to the grip three draws after the final reload draw, matching RC25. Across takes the gap narrowed from 38–41 mm on the final reload draw to 16–18 mm, then 4–5 mm, then below 0.1 mm. All draws in the scored windows were observed. After seating, per-draw median displacement stayed below 0.18 mm. One individual sample reached 21.95 mm on the Steady arms off strafe, 38 draws after seating. It was the last of 34 samples on that draw. The nearest captured frames bracketed it by −21.4 and +15.5 ms and showed the hand still on the grip. The recording cannot resolve the intervening instant.

The outlying sample paired the same left-wrist matrix fingerprint as the sample 0.96 ms earlier with the updated grip-to-camera transform seen 1.15 ms later. On that next sample the wrist fingerprint had changed and contact was restored. This locates the discrepancy between the grip and arm palette updates. Whether a displayed frame used the intermediate pair remains unresolved.

Camera projection at the outlying sample put the palm 40.9 pixels left and 7.3 pixels above its seated reference at 3840 × 2160. Template tracking on the original video located the glove cuff and foregrip tip in nine successive frames from 118 ms before to 148 ms after the sample. Between the two bracketing frames, the change in cuff position relative to the grip tip was 4.5 pixels. A synthetic translation of 41 pixels left and 7 pixels up in the same image was recovered exactly for both patches. The cuff is a visible landmark adjacent to the palm. The 37 ms interval between those two captured frames still leaves the intermediate pose unobserved.

### RC37 Liberator empty reload with the standard magazine

Riggs’ Room session `0004a2113d8a4e3e932ae6ca461d35f5` used the same standard 30-round magazine and vertical foregrip as the private-rig comparison. Each standing hip reload started with an empty chamber and ended with 30 rounds and one reserve magazine spent. The original and replacement magazine units were identified separately from the rifle’s mounted parts before and after the reload.

With Steady arms off and on, the renderer’s median root position on each of the 13 draws around release and eight draws from insertion matched the evaluated position to the observer’s 0.01 mm reporting precision. On the first detached draw, the outgoing root moved 231 and 251 mm respectively in both measurements. The next draw moved 152 mm in both takes. The replacement’s first measured step was 11 mm in both takes. The captures showed the original box leaving the open hand.

Across those windows, 49 individual reads differed by more than 1 mm. Each still held the preceding evaluated pose, and the new pose appeared in the submitted palette within 3.94 ms of that read. That ordering limits what any single palette read proves about display timing. These two reloads provide no evidence of the extra magazine displacement found in the earlier private handoff.

In the same session, both settings showed the support hand bringing the replacement up to the magazine well, seating it and moving on to the charging action. For the first 55 consecutive draws from the replacement’s appearance in each take, the logged left wrist, left elbow and right wrist positions relative to the receiver were identical before and after the arm update. This tests the insertion and the start of the hand’s departure. The view partly obscures the fingertips during seating.

### RC37 support-hand pose after a strafing shoulder reload

In Riggs’ Room, the fitted AR-23 Liberator with the standard 30-round magazine and Vertical Grip reloaded from empty while traveling 7.62 m in each take. The run was `d280edad546648ff9df1d80585a17e46`. The submitted arm palette and the fitted grip palette shared a verified draw counter. The observer checked the name hashes for IK_left and for the third thumb, index and middle joints. It recorded 147 shoulder-aim reload draws with Steady arms off and 150 with it on.

In the quarter second before the reload and from 320 to 520 ms after the last reload draw, the median distance from the thumb’s distal joint to the index finger’s distal joint was 43.3 mm in all four windows. Both settings brought the glove back to the same visible hold. These measurements use joint centers. The rifle obscures the thumb pad in shoulder aim, so the footage cannot verify its clearance from the grip surface. The local comparison is `work/tests/rc37-liberator-grip-control.T1qciUZT/regular-shoulder-regrip.mp4` in the regular aim worktree.

The saved setting for this run was Wrapped. To resolve the clearance hidden by the rifle, I compared the captured joints with the highest-detail standard Vertical Grip mesh from the HellForge game bundles. The exported unit has the same asset ID and named IK_left bind transform as the attachment used by the observer. In IK_left coordinates the mesh has 658 triangles. Welding coincident vertices leaves 987 edges, each shared by two triangles. For each draw I measured the closest triangle and evaluated the winding number at the joint.

In both Steady arms settings the thumb’s third joint was a median 6.5 mm inside the grip before and after the reload. A point 25 mm along its final bone was about 3.5 mm outside. This is a bone crossing the grip mesh. The point along the bone estimates the tip and does not locate the glove’s skin. The comparison does not cover the Straight setting. The analysis and cross-section are in `grip-surface.py`, `grip-surface.json` and `wrapped-thumb-grip-section.png` beside the comparison video.

### RC38 wrapped thumb on the fitted AR-23 Liberator

In Riggs’ Room session `5fd5c4078439496d9df549a4d5e86331`, each take used the original AR-23, standard magazine, Vertical Grip and Wrapped thumb. Both takes kept shoulder aim through a 7.62 m strafe and a 0-to-30 reload. The fitted attachment reported a zero raw resource field. The treatment identifies the equipped weapon descriptor and the named root and mesh of the mounted grip.

Using the submitted wrist and thumb transforms, we reconstructed the undergarment skin against the closed grip mesh. We checked the 189 triangles whose three vertices receive most of their weight from the thumb. With Steady arms on, none crossed the grip on any of the 150 reload draws. With Steady arms off, two triangles crossed on one of 149 draws, 16 ms after the reload began. The deepest sampled point was 0.14 mm inside. Across both takes, all 38 return draws and 24 settled draws cleared. The minimum settled surface gap was 0.37 mm. The wider 201-triangle region includes the web of the hand, where palm-dominated vertices still overlap the grip by about 2.5 mm when settled. These measures describe the fitted standard Liberator.

The same RC38 recordings also captured the 30-round magazine exchange. In both arm settings the replacement magazine reached its seated position on the 28th draw after it first appeared and stayed within 0.09 mm of that position for the rest of the reload. The mod’s entry and exit measurements of the left wrist relative to the receiver agreed through insertion at the trace’s reporting precision. The first wrist edit over 1 mm came 368 ms after seating with Steady arms off and 335 ms after seating with it on, during the hand’s return. Median submitted and evaluated magazine root positions agreed to 0.01 mm across the release and insertion windows in both takes.

### RC38 extended Liberator and Adjudicator reload controls

Riggs’ Room session `b7a7dc20841f46198cc1360f0cc95f37` repeated the moving shoulder reload with the 45-round magazine. The fitted original Liberator went from empty to 45 and spent one spare in each take. The 189 thumb-dominated skin triangles cleared the Vertical Grip throughout all 179 reload draws with Steady arms off and 180 with it on. They also cleared on all 38 sampled return draws. The minimum settled gap was 0.366 mm across the two takes.

The first wrist correction over 1 mm occurred 416 ms after magazine seating with Steady arms off and 434 ms after seating with it on. On the next draw, palm travel relative to the grip fell from 20.35 to 2.05 mm and from 20.43 to 1.88 mm, respectively. The hand finished seating 216–218 ms after correction began. This reproduces the slowdown with the extended magazine.

The fitted Adjudicator entered or left shoulder aim during a tactical reload in each Steady arms setting. The Steady arms on aim-entry take loaded 28 to 31. The other takes loaded 29 to 31. Every take kept a chambered round and spent one spare. The observer captured every reload draw. After the reload the hand returned to contact in nine draws (150–152 ms) and remained within 0.16 mm of the seated reference in the scored window.

### RC39 support-hand return after shoulder reload

Riggs’ Room session `25f56a84d9864fcd9fac38cae8256106` tested the regular rig with the original AR-23, Vertical Grip, and standard magazine. Both strafing shoulder-aim reloads went from empty to 30 with one reserve magazine spent. The incoming wrist moved 24.3–24.6 mm on the first corrected draw. On the following draw the RC39 wrist traveled 8.8 mm with Steady arms off and 9.5 mm with it on. RC38 traveled 2.2 and 2.0 mm at the equivalent point. The hand still reached its fitted position in 217 ms. The first correction came 335–337 ms after magazine seating. All 300 reload draws and 38 return draws cleared the grip across the 189 thumb-dominated triangles. This trial covered a 30-round reload on RC39. The 45-round measurement above used RC38.

On the fitted chambered Adjudicator, changing from hip to shoulder aim during reload seated the palm in eight draws after reload (133–134 ms) in both Steady arms settings. On leaving shoulder aim the palm seated in nine draws (149–151 ms). All four tests captured 110 consecutive reload draws. The palm remained within 0.5 mm of its pre-reload reference after contact.

RC39 session `1688aef22be24da2afeeba05d61a0b9a` repeated the strafing shoulder reload with the fitted 45-round Liberator. With Steady arms off the first wrist step after the handoff grew from 2.2 mm on RC38 to 16.2 mm on RC39. With Steady arms on it grew from 2.0 to 14.9 mm. The next wrist steps were 14.6 and 15.1 mm. Both reloads consumed one spare and ended at 45 rounds. The support palm reached the grip 217 ms after the return began in each take. Across 358 reload draws, two thumb-dominated triangles crossed the grip on one draw, 17 ms into the Steady arms off reload. All 38 return draws cleared. This crossing occurred during the animated departure, before the change to return speed took effect.

### Shoulder return trial on the Liberator and Adjudicator

Riggs’ Room session `5cac8b6136864d5780deb83845d3a1a1` used the fitted 30-round Liberator while strafing. On the first two moving draws of its return, RC39 advanced the wrist 8.8 then 17.8 mm with Steady arms off and 9.5 then 17.9 mm with it on. The trial advanced 17.0 then 17.2 mm and 17.3 then 16.0 mm in the same two settings. The palm reached the hold in 217 ms in both takes. The arm solver now keeps the furthest tested position that satisfies its existing joint-turn and elbow-speed limits. An offline replay of the captured chain reproduced the short first step and checked both limits at 30, 40, 60, 90, 120 and 144 updates per second.

The fitted Adjudicator kept its grip after all four mid-reload Aim changes. On entering shoulder aim, the eighth draw after the reload put the palm 0.53–0.62 mm from its seated reference, compared with 0.45–0.49 mm on RC39. The ninth draw brought it within 0.09 mm in both settings. On leaving shoulder aim, both builds crossed the 0.5 mm threshold on the ninth draw. All four trial takes captured 110 consecutive reload draws. The largest displacement after crossing the threshold was 0.20 mm.

### Wrapped thumb during release and on the Penetrator

Session `b915193c69774d70b566df6c86efdaf5` tested the moving shoulder return with up to one additional degree of thumb swing while the hand opens and closes. The 189 thumb-dominated skin triangles stayed clear of the fitted Vertical Grip on all 299 standard-magazine and 360 extended-magazine reload draws of the original Liberator, across both Steady arms settings. About 16 ms into the Steady arms off reloads, the measured gaps were 1.11 mm (standard) and 0.91 mm (extended). Removing only the extra swing from those recorded poses in a mesh replay reduced those gaps to 0.31 and 0.14 mm.

The fitted 45-round AR-23P revealed a separate issue. Its distinct gameplay descriptor prevented the same thumb correction from engaging on the same Vertical Grip. In both settings, the measured thumb skin crossed the grip in every sampled held and settled draw and in 143 of 360 reload draws. Replaying the original Liberator's 24-degree fitted swing plus the transient adjustment cleared all scored Penetrator draws in the two recordings. The smallest predicted gaps were 0.038 mm off and 0.379 mm on. These are offline results for the proposed Penetrator pose.

Two Penetrator casing captures matched each ammunition edge to the owned emission and first drawn case, which landed within 0.19 mm of the fitted port. Window and position measurements showed the character had stopped at the shot (at most 0.001 m/s horizontal camera travel). Those takes serve as stationary controls. The moving retake holds Aim, strafe and trigger in a single input sequence and measures speed across each ammunition edge.

### Wrapped thumb at a 120 FPS cap

On the moving standard Liberator, the trial drew at 118–120 FPS and seated the wrist in 211–213 ms. One of 586 reload draws crossed the grip lip with Steady arms off. All seven samples of that draw showed the intersection. On the fitted Penetrator, recognizing the attachment cleared every sampled held and settled draw in both settings. One of 714 reload draws still clipped. Replaying a transient swing that peaks closer to the held pose cleared the early departure samples on both rifles. The new swing still needs a live comparison.

The fitted Diligence needs less swing. An offline sweep in one-degree increments found that its settled thumb cleared the grip without extra rotation. With Steady arms off before reload, three degrees provided at least 0.25 mm clearance on all 35 draws. Applying the Liberator’s full correction would leave about 15 mm of clearance after settling. During each moving Diligence reload, the thumb also crossed the grip for six draws around 1.9 seconds after the reload began, while finger closure was already zero. This part of the hand path needs separate investigation.

Two fitted Penetrator shots were recorded during continuous shoulder-aim strafes at 1.98 and 2.01 m/s. With Steady arms off and on respectively, the first drawn casing was 0.123 and 0.061 mm from the current port and about 17 mm from its prior position. The owned emission followed each observed ammunition decrement by 1.18 ms.

### Contact on the equipped glove

The 60 FPS Riggs’ Room run `556a7c91ec334d3e9520b04f72cb0552` used the standard fitted AR-23, Vertical Grip and Steady arms off. The local player's applied and pending customization records agreed on armor `61b31723` and left sleeve/glove `f6d665ef313b5a3c`. The 38 node names on the attached appearance piece matched the exported asset in order. The measurements skin the garment with that piece’s recorded render matrices in the grip frame.

Of 309 thumb-dominant glove triangles, at least one crossed the handle on all 107 observed shoulder-aim draws outside reload and on five of 149 reload draws. In the 120 FPS capture, the reference avatar thumb cleared all 583 standard Liberator reload draws across both arm settings. The two meshes give different answers near the web of the thumb, where the equipped glove blends the hand, index and thumb joints. A reference-avatar clearance alone cannot validate this grip.

On the 120 FPS seated Liberator pose, translating the whole hand 12 mm along the outward normal at the deepest palm point reduced the glove palm overlap from 9.7 to 2.9 mm in offline replay. It also pushed the middle and ring fingers about 6 and 7.5 mm into the handle. This rules out that uniform displacement as a fix. The palm position and the finger wrap need to be evaluated together.

### Reload after the strafe has started

In RC39 Riggs’ Room run `a72f63ebf61c4f02a10755398835422f`, both arm settings were enabled. The fitted Liberator was fired first, then reloaded at the hip while stationary or after 850 ms of steady right strafe. Camera translation measured 4.06 m/s before the partial reload and 4.08 m/s before the empty reload. Both stationary controls measured 0 m/s. The observer captured all 98 partial-reload draws and all 150 empty-reload draws in each pair.

The new magazine reached its seated position on draw 68 of each partial take and draw 69 of each empty take, numbering the first reload draw zero. Seating was measured against the magazine's settled position in the attachment frame, with five consecutive draws inside 2 mm. The replacement first appeared on the receiver graph well before seating, on draws 41 and 40 respectively.

During partial insertion, the moving take briefly repeated the prior magazine pose. At draw 59 the magazine was 36.23 mm away from its standing counterpart in left-wrist space. Matching the actual magazine position on the rifle to standing draw 58 reduced the wrist-relative difference to 0.38 mm. For the observable insertion interval, starting two draws after the replacement appeared, the largest wrist-relative difference after matching magazine positions within two draws was 1.30 mm for the partial take and 1.55 mm for the empty take. These comparisons cover the replacement's visible insertion. They do not establish contact with the loose magazine before it appeared on the receiver or validate the full arm return.

### Trigger elbow on a partial Liberator reload

RC39 held the trigger elbow in carry even as the rifle rolled for a partial magazine swap. In the standing and strafing takes from run `a72f63ebf61c4f02a10755398835422f`, the game moved the elbow as much as 286 mm from carry in receiver space. The rendered wrist stayed close to the trigger, which kept the planted elbow from yielding. Empty reloads on this rifle already allowed the elbow to move.

Trial `a72c5a5` uses a large elbow departure on a verified chambered reload to start the existing articulation blend. The wrist solve continues to hold the trigger. On the fitted Liberator in run `397c7b881ee14319a492637f7ca67993`, the median distance between the game's elbow and the arm drive's written elbow fell from 257.96 to 0.33 mm while strafing and from 257.65 to 0.30 mm standing. This measures draws at least 230 ms into the reload with the native elbow over 150 mm from its carry position. The largest elbow error in those candidate windows was 0.97 mm. The trigger wrist stayed within 1.52 mm of its native position. These limits concern the active elbow movement. Wrist error peaked near 14 mm elsewhere in the reload on both builds.

The support palm reached sustained contact within 2 mm of its settled grip 84 ms after reload end in both candidate tactical takes. The RC39 controls took 50 ms moving and 67 ms standing. Its maximum subsequent excursion was 0.18 mm across the four takes. The reload fixture bends the elbow while keeping trigger position and orientation fixed. RC39 fails the elbow-follow assertion and the trial passes it.

### Adjudicator during continuous strafe on the restored RC4 profile

Run `14c986c60d5549f1b366614b1367e538` captured standing and moving partial and empty reloads at 30 FPS with both arm settings enabled. The fitted Adjudicator detached the original magazine and introduced the replacement at matching draw offsets in each pair. The support wrist followed substantially different paths relative to the magazine. On draw 40 of the partial reload the wrist positions were 212 mm apart in magazine space between the two takes. On draw 34 of the empty reload they were 223 mm apart. This compares two wrist positions, not skin penetration or distance from a contact surface. The partial-reload footage shows the standing hand below the incoming magazine while the moving hand reaches it. Release-candidate comparisons must use the same Adjudicator fitting and verify arm options explicitly.

### Repeated Adjudicator reloads with both arm options enabled

RC39 run `94dbcc0bfd554659a2fb415b81d28b04` recorded four partial reloads in moving, standing, standing, moving order, then one empty reload in each condition. Moving takes reached 4.07–4.09 m/s before the reload. The fitted receiver, vertical grip and magazine matched the earlier RC4 trial. For each draw from the first observed replacement magazine through seating, compare the left wrist expressed in magazine coordinates. Match the magazine origin in grip space within 3 mm and two draws. Each comparison yielded 18 matched draws.

On RC4 the largest wrist differences between conditions were 212 mm during a partial reload and 223 mm during an empty reload. On RC39 the largest difference across the four partial moving-versus-standing comparisons was 1.66 mm. Comparing the two standing takes gave 1.99 mm. The empty pair differed by at most 0.10 mm. In the first twelve observed replacement draws of each RC39 take, the arm drive displaced the support wrist at most 0.15 mm from its incoming position. These measurements cover the visible replacement magazine through seating. The hand's contact with a loose magazine before it appears under the receiver remains unmeasured.

RC40 run `bd144c22c2984944aa9dc4557a54dd48` repeated the six Adjudicator takes. In all four partial reloads the median trigger-elbow error where the native elbow moved more than 150 mm after 230 ms fell from about 188 mm to 1.75–1.76 mm. In the moving comparison the peak error during this interval fell from 225 to 54 mm. The largest difference in the support wrist relative to the replacement magazine between standing and moving takes was 1.62 mm for partial reloads and 0.15 mm for the empty reload. The support palm settled at the foregrip 131–135 ms after partial reloads and 166–167 ms after empty reloads. In both builds the trigger elbow still differed from its authored pose by a median of about 243 mm during the measured empty Adjudicator reload interval.

### Vertical Grip contact in the worn glove

A wrist translation fitted on the Liberator left 93–117 glove triangles intersecting the Diligence's Vertical Grip at the four sampled held and settled poses. Aligning the wrist to the same grip-relative basis still let the Diligence thumb enter the handle by up to 9.1 mm. The thumb's articulation as well as the palm's position affects contact.

A forward-kinematics replay placed the wrist in the fitted Liberator grasp and used the same fifteen parent-relative finger rotations on the Liberator, Penetrator and Diligence. Each recording supplied its own joint translations. Across 275 shoulder-aim draws immediately before reload or after the hand settled, none of the 1,807 evaluated hand triangles crossed the grip mesh. Closest fingertip distances ranged from 0.71 to 2.90 mm when only the thumb pose was transferred and the other fingers kept their native articulation with curl corrections. With all fifteen local rotations transferred, the range narrowed to 0.78–1.40 mm. Both Steady arms settings were sampled. These offline results cover the mounted Vertical Grip and worn glove. Reload release, return, the sleeve and the wrist-to-elbow transition need a live trial before adopting the pose.

### Empty Adjudicator elbow

Trial `9393111` extends the large elbow-departure cue to a verified empty reload. On the fitted Adjudicator in run `e3566ba3553343feafef9fd35b37ac25`, the moving empty reload's median trigger-elbow error during the measured 47 draws fell from 242.78 mm on RC40 to 1.86 mm. The peak fell from 273.80 mm to 20.42 mm. The standing take's median was 1.85 mm. The trigger wrist moved 0.04 mm across the end of the standing reload. The support wrist differed by at most 0.14 mm across 18 matched replacement-magazine positions between standing and strafing. The palm settled on the foregrip 164–166 ms after reload end. The four partial reload controls retained median elbow errors of 1.75–1.77 mm.

The fitted Liberator control, run `bb55764a4a894d7dbc45d831ed945e9a`, repeated standing and already-strafing partial and empty reloads at 60 FPS, plus an empty reload in shoulder aim. The empty takes each produced 150 reload draws on both builds. The support hand settled 168 ms after the empty reload on the candidate (166 ms on RC40). Its position relative to the replacement magazine differed by at most 0.82 mm between standing and strafing across 29 matched draws, compared to 0.75 mm on RC40. On the partial reload, the candidate took 1.658 s while strafing versus 1.622 s on RC40. The corresponding hand paths stayed within 0.89 mm of one another between standing and strafing on the candidate. In shoulder aim the palm reached the foregrip about 0.79 s before the reload flag cleared on both builds.

### Shared Vertical Grip grasp in Riggs’ Room

Trial `809a44c`, run `fbed2d5ab4ae4fb780163a1ee46f09c7`, tested the same 13-node Vertical Grip on the Liberator, Liberator Penetrator and Diligence. Each rifle was already strafing in shoulder aim before an empty reload, once with Steady arms on and once with it off. The worn glove matched the local player's equipped recipe and all 38 render-palette nodes. In the 273 measured draws before reload and after the hand settled, none of its 1,807 hand triangles crossed the grip. The fingertips sat 0.79–1.39 mm outside the grip and the settled wrist moved at most 0.131 mm between consecutive captured draws in grip space.

The transitions remain unresolved. On the Liberator with Steady arms off, the glove intersected the handle on eight draws in the first 61 ms of release. The middle finger reached 13.7 mm inside at 35 ms. On return the longest contiguous series of intersections covered 25 draws from 1.625 to 1.825 s, with the ring finger reaching 13.69 mm inside. An offline trial that kept the recorded wrist trajectory and opened the held finger pose as the wrist moved away reduced initial crossings from eight draws to two on this Liberator. On the Diligence with Steady arms on it increased them from eight to eleven. That finger-opening rule was withheld.

### Published RC41 compared with the Vertical Grip trial

The matching RC41 control was run `1db7f8ab49834457b1c233bbeba86efb`. The local armor, glove, attachment identities and reload input matched the trial. All 186 RC41 pre-reload samples and all 63 available settled samples showed hand triangles crossing the handle. The trial had zero crossings in 185 pre-reload and 88 settled samples. The RC41 Diligence take with Steady arms off released aim 254 ms after reload end, before the settled window began at 320 ms, so that take has no settled measurement.

Reload motion varied by rifle. With Steady arms on the Liberator had crossings on 120 of 260 captured draws between 300 ms and reload end on RC41, and 25 of 262 on the trial. The corresponding Diligence counts were 48 and 46. Remaining crossings involve several fingers. In offline replay, a single outward wrist route reduced some crossing counts but displaced the Diligence wrist up to 87 mm from the recorded reload. It was rejected. Keeping the wrist origin fixed and adjusting finger curl and wrist orientation could clear individual deeply intersecting poses on both rifles. A smoothed sequence still clipped on the Diligence return, so no additional correction was enabled in-game.

In shoulder aim with Steady arms enabled, the wrist followed the replacement magazine through insertion on all three fitted rifles. Matching the magazine origin in grip space to RC41 within 2.5 mm gave median wrist differences of 0.17 mm on the Liberator (55 matched draws), 0.08 mm on the Penetrator (65) and 0.29 mm on the Diligence (82). This measures the wrist relative to the magazine origin. Finger contact and magazine orientation require separate measurements.

In hip view, run `22d084e062d346e4a31b12f7c5f7bf81` repeated the fitted Liberator empty reload while already strafing at 3.81 m/s with Steady arms enabled. The RC41 control was moving at 4.06 m/s. Of 55 trial insertion draws, 53 matched RC41's magazine path. The median wrist difference was 0.49 mm. The largest cross-build difference was 11.09 mm at 722 ms. Within the trial, the wrist at that draw was 2.03 mm from interpolation between the neighboring draws and continued moving in the same direction. The capture supports a continuous wrist trajectory at this instant. A visual check of the fingers on the magazine throughout the reload is still needed.

The hip-view run completed all six moving empty reloads across the same three rifles with Steady arms on and off. Two samples showed the worn glove intersecting the handle outside the active reload. In Liberator draw 4210 with Steady arms off, its wrist was 33.83 mm from the rig wrist and the glove reached 12.01 mm inside the handle. In Penetrator draw 21423 with Steady arms on, the corresponding distances were 35.20 mm and 11.53 mm. Each pair of wrist origins coincided to 0.01 mm on both neighboring draws. Across the six takes, 185 of 186 pre-reload samples and 141 of 142 settled samples had no crossings. The collector records the first valid glove pose per draw, so these samples do not establish how long the mismatch persisted or whether it appeared in a presented frame.

In RC42 run `9d87ec09f4cd4cfcb84a92cbd8bc6a07`, the fitted Liberator was already strafing at 3.71 m/s (Steady off) and 3.79 m/s (Steady on) at reload entry. The observer captured the worn glove and all 18 replacement-magazine node transforms at the same sample time. The magazine body has 496 triangles rigidly bound to its root. Across 216 matched reload draws with Steady off and 205 with it on, fingers visibly carried the magazine in the recording and their measured surfaces intersected the magazine during insertion. The magazine reached its seated position 1.145 s and 1.261 s into the respective takes. The glove last intersected it at 1.332 s and 1.448 s, about 187 ms after seating in both modes. This gives two reproducible points to compare with the game's original hand pose.

The repeated wrist samples also distinguished transient disagreement between the rig and the worn glove from lasting separation. Across 1,070 draws with Steady off and 1,046 with it on, every disagreement over 2 mm (52 and 54 respectively) occupied one sample between aligned samples. The longest interval between those aligned neighbors was 3.27 ms and 4.25 ms respectively. The independent reads cannot identify which pose the compositor presented.

The matching RC41 hip-view control was run `591cb3d3ad414671b4f0516937544fe4`. We compared replacement-magazine positions and orientations using four points on the magazine body in grip space, within 4 mm RMS and 60 ms relative to seating. With Steady off, 16 of 47 RC42 draws matched and median thumb penetration was 12.71 mm on RC41 and 12.70 mm on RC42. With Steady on, 10 of 38 matched and the medians were 12.65 and 12.66 mm. Depth used the closed 496-triangle magazine body and the worn glove's thumb vertices and triangle centers. The last observed glove crossing was 159 ms after seating on RC41 with Steady off and 197 ms with it on. Both builds have deep thumb clipping during insertion.

An offline thumb-base rotation kept the recorded wrist trajectory, finger animation and bone lengths. It used 11 samples from the Steady-off RC42 insertion. Replaying the full garment on all 53 matched RC42 draws from 800 to 1,100 ms reduced thumb crossings from 53 draws to 27. The worst remaining thumb penetration was 4.78 mm. On the independently captured RC41 reloads the worst remaining depth was 3.96 mm. This experiment has no runtime changes. The standing and strafe-reversal controls will distinguish the shared insertion pose from separation specifically caused by movement.

RC42 run `aafe83197e65474d80d49620836a9cf5` compared standing and reversing a strafe during a fitted Liberator empty reload with Steady on. Camera displacement confirmed 3.81 m/s at reload entry. Opposite movement exceeded 0.5 m/s at 0.920 s and reached 4.70 m/s. The magazine seated at 1.144 s in that take and 1.259 s standing. At matched magazine poses within 60 ms either side of the reversal, the wrist relative to the magazine differed from standing by at most 0.71 mm across 14 draws. An apparent 29 mm difference earlier in insertion resulted from matching by time before seating. The first six replacement-magazine draws instead had nearly identical wrist positions when paired from first magazine appearance, and first glove contact occurred at 0.697 s in both takes. The support wrist settled within 3 mm and 4 degrees of its original grip 172 ms after reload end when reversing versus 176 ms standing. These two empty reloads did not reproduce sustained movement-specific hand separation.

A second offline thumb trial adapted the rotation to magazine proximity and limited angular speed. On those independent standing and reversing takes, it reduced intersecting draws from 64 to 14 and from 74 to 16 respectively, but the thumb still penetrated more than 12 mm early in both insertions. The runtime retains the original magazine animation.

RC42 partial Liberator reload, run `aa764202000f43ee8843dcca106dbff0`, with Steady on and a fitted standard magazine. The moving take entered reload at 3.80 m/s and reversed at 0.700 s. On the outgoing magazine, hand contact ended at 0.307 s moving and 0.308 s standing, before the magazine detached at 0.338 s and 0.341 s respectively. The support wrist settled back on the foregrip 85 ms after the reload flag cleared moving and 84 ms standing.

The replacement magazine and glove separated during the lift. In the reversal take, the magazine first projected inside the camera frame at 0.877 s and the glove at 0.935 s. The glove was still 32.5 mm clear of the magazine at that draw and intersected it at 0.953 s. Standing, their corresponding entry times were 0.890 s and 0.955 s, with intersection at 0.971 s. Cropped video frames show the rising replacement magazine before the glove reaches it. The much larger separations at first magazine appearance in the palette are outside the camera frame. The draw hook's own entry and written support-wrist coordinates relative to the receiver differed by at most 0.050 mm across eight matched moving draws and 0.095 mm across seven standing draws in the magazine-to-hand entry interval. This narrows investigation to the relation between the animated wrist and magazine presented in first person. A direction change alone does not explain the visible gap.

RC42 run `84dbe51f87af48a39b919c31d5bfe05c` repeated the three-round partial reload while strafing, once with 2.3 degrees of total camera yaw range and once with an 11.6-degree turn. On the straight strafe the replacement magazine entered the camera frame 66 ms before the glove. During the turn it led by 58 ms. The hand returned to the grip 77 and 76 ms after the respective reload flags cleared.

An offline replay translated the replacement magazine during its lift while preserving its recorded rotation and the native hand and arm pose. A wrist position in magazine space was sampled from six standing insertion draws, then reused on the reversal, straight-strafe and turning captures. The original magazine's position before reload predicted the replacement's final seated position within 0.084 mm in all four partial-reload takes. Using that pre-reload position to fade out the correction, the magazine and glove first projected into frame on the same sampled draw in all four takes. The magazine's final seating position was unchanged. During the visible lift on the standing take, however, the corrected origin traveled 139 mm between two samples 15.7 ms apart, compared with 73 mm on the recorded path. This replay has no runtime or released changes. A genuine mode difference is present before either magazine enters the picture. Around 0.74 s, partial and empty reloads place the magazine origins within 3 mm in grip space but put the support wrists over 380 mm apart in both standing and reversing captures.

At the 15.7 ms standing interval above, the recorded glove wrist itself traveled 138.31 mm in grip space. The translated magazine origin traveled 139.07 mm in a direction 10.26 degrees from the wrist displacement. The straight-strafe peaks were 135.71 and 136.16 mm over 15.6 ms. The increased magazine speed is consistent with the native wrist lift. Origin speed alone cannot establish how smoothly the magazine sits between the fingers.

The opt-in runtime trial on branch `trial/magazine-lift`, commit `49eaa1c`, adjusts the queued visual pose of the incoming standard magazine on a fitted Liberator partial reload. In Riggs’ Room run `4a1f3d98dca94bcaaa657fb68a43c014`, the turning take placed both magazine and glove inside the camera frame on the same sampled draw at 0.937 s, with mesh contact. RC42 showed the magazine 58 ms earlier than the glove in the corresponding take. On the straight strafe, first sampled magazine entry led glove entry by 17 ms versus 66 ms on RC42. The first magazine-visible sample on the trial still had a 139 mm gap. On that draw the first sampled difference between submitted and evaluated magazine origins was 0.3 mm, rising to 179 mm on the next read. A repeat recording samples the glove throughout each draw to test the duration of this discrepancy. The trial returned to the foregrip 79–81 ms after reload end versus 76–77 ms for RC42. Neither the straight-strafe observation nor the pool transfer counters establish which intermediate pose was presented.

The AR-23P Liberator Penetrator with the vertical grip and extended magazine reproduced the incoming-magazine separation in hip view with Steady Arms enabled. In Riggs’ Room control run `307d04a1f4024a18ad6c4e4aebf5c737`, the player started strafing before the partial reload. The magazine first entered view about 76 ms before the support glove. Its 584-triangle rigid body and the worn glove separated by up to 48.05 mm across the pickup. The extended magazine uses body joint 6. The standard AR-23 magazine uses joint 9.

Run `8018981e95794c48a7c089f0aa186792` repeated the same input and loadout on trial `7a669cf`. The incoming magazine and support glove first appeared together at 1.126 s. Their surfaces touched on all 28 sampled draws from first appearance through seating. The replacement seated at 1.356 s, compared with 1.355 s on the control. The last measured glove contact was 254 ms after seating in both recordings. These measurements use one synchronized glove and magazine pose per draw. They establish surface contact for this reload, while finger penetration depth remains unmeasured on the extended model.

### Fitted Liberator partial reload while already strafing

Riggs’ Room run `cca2ee49517e46ebb8faf8d26a52da15` tested trial `09e0fe6` in hip view. With Steady arms off, the incoming magazine first entered the view 36.01 mm from the worn glove. Both appeared together in contact 78 ms later. Across 38 observed incoming draws from 0.67 to 1.00 s, the submitted and evaluated magazine positions coincided. The render queue reported one successful update and 172 passes without a matching local graph over the off take. With Steady arms on, the median submitted offset was 211.63 mm across 37 draws in that window. The glove touched the magazine at its first observed appearance, one draw after the magazine came into view.

The final seated transform was within 0.023 mm of the original fitted magazine in both takes. With Steady arms off, the four-point seat measurement crossed the 3 mm threshold between 1.125 and 1.132 s, with glove contact until 1.332 s. With it on, the crossing fell between 1.128 and 1.137 s, with contact until 1.315 s. These times are relative to the observed reload flag in each take.

Run `f1a82fe1aa7b4cfba086821bdf791cd6` repeated the moving reload on the same trial with detailed arm tracing disabled. During pickup the first recording had intervals as long as 71.3 ms with Steady arms on. Repeating with it off and then on gave median intervals of 16.7 ms and maxima of 17.9 and 17.8 ms. The off recording still showed the magazine entering ahead of the glove. Compare repeated, warmed takes for visual timing.

The fitted R-63 Diligence kept its stock replacement-magazine pickup in run `dc499e0d82dd44f98a83e0d0e5d04307`. The character was already strafing in hip view with Steady arms on and 22 rounds chambered and loaded in total. The extended magazine and glove entered the frame together at 1.358 s. Across 50 sampled draws through seating, the greatest distance between their surfaces was 1.49 mm. Four reference points on the magazine body reached the seated pose between 1.766 and 1.774 s. The glove last touched it at 1.834 s. The final fitted pose was within 0.008 mm of the original, and the rifle held 26 rounds after consuming one spare. The mesh has ten open edges after welding, so these measurements use unsigned surface distances.

Trial `86a926b` used the same native worker allocation path as the game's scene update when the local magazine had no pending skin update. In Liberator run `5c6cb84a3aee4efda3008b4a26447d8d`, the largest glove-to-magazine gap from first appearance through seating went from 97.31 mm to zero while strafing straight and from 97.70 mm to zero while strafing and turning, with Steady arms off. Each corrected interval contained 24 sampled draws. The two Steady arms on takes also maintained contact.

Fitted Penetrator run `b2f2f27ff17c4bb2933925953337cb47` used the standard Vertical Grip and extended magazine. With Steady arms off, the loaded magazine and glove first appeared together at 1.124 s. Their surfaces touched on all 27 sampled draws through seating at 1.354 s. With Steady arms on, the corresponding times were 1.266 and 1.503 s, with contact on all 28 draws. The glove last touched the seated magazine 252 and 253 ms after seating, respectively.

Clean-launch session `b4005ebb701447fd9d5292b3948d000b` loaded RC43 DLL `5dbd1e7d94646e12e3203c1888927569b5ba4278b5818eb038687c90e52865b3` with the magazine, carry, hand and draw diagnostic files absent. The fitted standard Liberator completed three moving partial reloads, with Steady arms on, off and on again, each ending at 31 rounds and consuming one spare. Firing the last round immediately before reloading ended at 30. The warmed Steady arms off recording showed the support glove carrying the magazine into view. The largest captured frame interval during that pickup was 17.3 ms. Fresh and upgrade imports in the launcher installed the same DLL hash.

In Riggs’ Room run `af824d73a2234045a585b48b312fe28e`, the fitted standard Liberator used build `38a6e4c`. The partial reload began after strafing had started. The table reports the deepest glove penetration into the incoming magazine from first appearance through seating. Rotations are peak magazine orientation changes over 1/60 second, interpolated between recorded draws.

| Take | RC43 depth (mm) | Candidate depth (mm) | RC43 rotation (°) | Candidate rotation (°) |
|---|---:|---:|---:|---:|
| steady-on-first | 10.85 | 6.88 | 10.41 | 8.49 |
| steady-off-straight | 11.06 | 6.56 | 8.96 | 8.66 |
| steady-off-turn | 11.90 | 6.50 | 8.64 | 8.61 |
| steady-on-straight | 11.86 | 6.89 | 8.66 | 8.66 |

The surfaces touched on all 91 sampled candidate draws through seating. Final socket error was at most 0.026 mm. The fit applies to the standard magazine and standard Vertical Grip in hip view.

Clean-launch run `4e9124871f064a9ea09b3aa3874549fe` loaded RC44 DLL `27eff0b6edf47d0bfefc46585a9e1f90aa1cfb32716d30c493d72dc099532f34`. Three already-strafing partial reloads finished with 31 rounds and the last-shot reload finished with 30. Each consumed one spare. Both the full install and the TFP-only upgrade imported the same DLL.

RC44 session `f949ddbd94be43648ffd0e47940aeae3` tested changing shoulder aim during a fitted standard Liberator partial reload. The player was strafing before pressing reload in all four takes. The table uses the median surface separation among repeat samples of each draw, then takes the maximum over draws where the incoming magazine projects into the viewport before seating.

| Shoulder aim input | Steady arms | Aim change after reload onset (s) | Draws with magazine in view | Peak glove gap (mm) |
|---|---|---:|---:|---:|
| Raise | Off | 0.906 | 27 | 96.16 |
| Release | Off | 0.907 | 31 | 96.10 |
| Raise | On | 0.925 | 22 | 103.56 |
| Release | On | 0.907 | 31 | 97.74 |

At peak separation, the replacement magazine had entered the bottom of the view and the whole support glove was still below the viewport in each take. Each reload finished at 31 rounds and consumed one spare. The RC44 render path discarded the original magazine reference and its grip-relative seat on an aim frame. The new fixture exercises both directions of shoulder-aim change, sustained hip and shoulder aim, empty and partial reloads, the two supported magazine bodies, and a native scope taking over mid-reload.

Trial `1321adb` in Riggs’ Room session `658f8a52307a462cab7a7da7e4e9ec22` repeated the four RC44 moving Liberator reloads. Glove and magazine surfaces touched on the median sample of every visible magazine draw through seating in the matched takes. This also held on two sustained shoulder-aim takes and two later aim changes at 1.05–1.06 s. The final magazine pose was within 0.023 mm of the original seat across all eight takes. All eight reloads consumed one spare and ended with 31 rounds.

The RC44 film shows the replacement magazine entering ahead of the glove on both raise and release. The matching candidate footage shows the glove entering with the magazine. In the cold Steady-on raise recording, adjacent captured frames around pickup are up to 70 ms apart. The render worker can change a palette within one draw counter interval. Individual candidate reads still contain short separations, including a 137.74 mm read on Steady-off raise between two intervals whose median samples keep the magazine below the viewport. A zero per-draw median establishes contact at the sampled pose and cannot establish continuous contact in every submitted frame.

Counting consecutive reads with a visible magazine and more than 2 mm of separation gives a second comparison. Across the four matched RC44 Liberator takes, the longest observed run in each take lasted 42–155 ms. Every such event in the eight candidate takes occupied a single read. The preceding and following reads bracketed each event within 3.6 ms in the four matched takes and within 11.1 ms across all eight. A neighboring read can end an event because the magazine moved offscreen. These intervals describe the probe observations, not how long a frame remained on the display.

Four matched fitted Liberator Penetrator moving partial reloads compared RC44 session `9b8f5e20ef7a4cd18c7401a05d7127b2` and trial session `480e78f9036b490ba1c91162a521a906`. All ended with 46 rounds and consumed one spare. On RC44 the incoming magazine appeared 75–79 ms before visible glove contact and reached 47.16–48.68 mm of separation. The trial recorded 0–12 ms to visible contact and zero surface gap on the median sample of every visible draw. All above-2 mm trial observations were isolated reads bracketed within 5.2 ms. The four original-frame comparisons show the RC44 magazine entering alone and the candidate glove arriving with the magazine. The cold Steady-on raise capture skips frames around pickup.

Clean session `d887e3464840450e97f6e76b8f6d8f99` loaded the RC45 package DLL and recorded eight already-moving Liberator reloads. Seven partial reloads ended with 31 rounds. Firing the last round immediately before reload produced 30. Each consumed one spare. Original frames from the four warmed shoulder transitions show the support glove and magazine rising together. The longest pickup capture interval among those four takes was 18.4 ms. The full archive and TFP-only launcher upgrade imported the same tested DLL.

### Vertical Grip contact after the reload

In RC45 session `658f8a52307a462cab7a7da7e4e9ec22`, the support wrist reached a peak step of 41.9–42.8 mm as the glove returned from the seated magazine. Adjacent draws show the hand accelerating and decelerating over several draws. RC44 shows the same motion. Wrist displacement alone does not establish whether the glove leaves the grip.

The worn left glove and the fitted Vertical Grip were reconstructed in the grip's frame from their build-25480438 assets and the recorded glove palettes. From 50 ms before reload exit through 550 ms after exit, no sampled RC45 draw had more than 0.25 mm clearance between their triangle surfaces in the eight Liberator takes. Contact can still place parts of the glove inside the grip. The deepest measured vertex at the end of the reload was 13.0–13.9 mm inside the grip. In both sustained shoulder-aim takes, the thumb reached 12.3–12.5 mm inside after reload exit. More than 5 mm of penetration persisted or recurred until about 260 ms after exit. At 400–550 ms none of the measured vertices was inside. The same timed inputs release strafe and shoulder aim together during this interval. Their independent contributions require separate input runs.

Swapping only the finger configuration in the recorded glove separates two failures. At the worst later draw of each sustained shoulder-aim take, the wrist was within 0.08 mm of its settled grip position. Using the settled fingers on that wrist cleared the ~12 mm thumb overlap. Moving the animated fingers to the settled wrist left the overlap. On the Steady-off take that first raised aim during reload, the wrist was 52 mm from its final position at the worst later draw. Moving those fingers to the settled wrist cleared the overlap, whereas changing the fingers alone left it. On the Penetrator, raising aim with Steady arms off also produced 13.52 mm of overlap 41 ms after reload exit. The candidate only corrects the fitted grip's palm reference in the seated aim handoff. Separate wrist travel remains under investigation.

RC45 control session `48ce9ce8f24a487daaccfad27fa16c17` repeated the moving Liberator reload after warmup while releasing aim, releasing strafe, releasing both, or maintaining both. Releasing only aim produced 12.13 mm and 12.15 mm of glove penetration in the 120–300 ms following reload exit, with Steady arms on and off respectively. Releasing only strafe gave 0 mm in both cases. Releasing both produced 12.39 mm and 12.34 mm. During the earlier 360–860 ms of magazine handling, the written support wrist followed the native wrist within 0.17 mm across all eleven recordings.

The first unplanted aim entry in the earlier RC45 session followed a different path from these warmed repetitions. The drive trace showed the ordinary reach in every sampled draw after reload exit and up to 66 mm of target error. A fixture with a learned hip hold, first shoulder aim while the magazine is out, and Steady arms off reproduced the missing guided return. Trial `9665901` uses the already learned grip-relative carry pose for that return. The fixture also checks that magazine work keeps the support hand free and that the returning wrist reaches its target.

Candidate `10cec62` in Riggs’ Room session `da03a4d4443245058d5806f0f1312d6a` repeated all eleven RC45 takes. From 120–300 ms after reload exit, no measured glove vertex was inside the Vertical Grip in any take. The greatest measured surface separation was 0.242 mm. On the matched RC45 input that released only aim, the deepest vertex was 12.13–12.15 mm inside. Earlier regrip still reached 13.71 mm of overlap, before the hand had settled. All eleven candidate reloads ended with 31 rounds and spent one spare. The peak per-draw median gap between glove and incoming magazine before seating was zero. The native and written support wrists stayed within 0.131 mm during the 360–860 ms magazine interval. This comparison covers the standard fitted Liberator only.

Extending the same eleven captures to 420 ms before reload exit locates the first crossing during the game's return from the magazine. In the Steady-on take that released aim, the index finger first measured 7.98 mm inside at 208 ms before exit. At 190 ms it reached 13.21 mm while the wrist was still following the native return. The middle finger and then the palm crossed the fitting as the wrist approached its final position.

Offline replays kept the recorded wrist and tried five finger-closing schedules. Each still reached about 13–14 mm of overlap. A grip-relative wrist route fitted to the Steady-on aim-release capture reduced its peak overlap from 13.70 to 3.90 mm. On the other ten recordings it reduced peaks of 13.50–13.75 mm to 4.03–5.13 mm. This required up to 69 mm of extra wrist displacement. These measurements use the worn glove and mounted Vertical Grip. The alternate route has only been evaluated on recorded geometry. It has no in-game visual or magazine-clearance verification.

In session `b54f91eb92784714bcb8b90cb6cd2589`, trial `9665901` took the guided path on the first shoulder aim during a moving Liberator partial reload with Steady arms off. The wrist reached within 1 mm of its target 53 ms after reload exit, compared with 214 ms on RC45 using the same input. Both last-round tests fired immediately before reloading, finished with 30 rounds and spent one spare. In the monitored magazine phase, the written wrist matched the native wrist to the precision of the trace in both empty reloads. The maximum difference in the corresponding interval across the thirteen partial reloads was 0.143 mm.

An offline experiment adjusted wrist position, wrist angle and finger curl together. The fit used one previous Liberator take. On the thirteen newly recorded takes, sampling the worn glove vertices, edge midpoints and triangle centers put the deepest sampled point 0.77–3.70 mm inside the grip with the adjustment. The actual candidate poses measured 13.69–14.04 mm. This approach adjustment is absent from the candidate DLL.

The earlier Penetrator recordings used the RC45 source. On first shoulder aim with Steady arms off, interpolating the two RC45 rifles at 75 mm of remaining wrist travel put their wrists only 1.35 mm and 0.59 degrees apart in fitting space. The RC45 and trial **standard Liberator** wrists at that same distance differed by 52.40 mm and 37.52 degrees. On RC45, both rifles were still outside 45 mm 40 ms after reload exit. The older Penetrator recordings therefore mix a receiver change with a return-path change when compared with the current standard rifle. The same candidate and fitted Penetrator are needed to isolate the receiver.

Published `v0.7.1-rc.46` from `9665901`. Clean session `481e6742fa7346ceac9142f72656d504` loaded the released DLL with the trial flags absent. The two launcher import paths produced the same DLL. The eight recorded moving Liberator reloads completed in Riggs’ Room, including one last-round empty reload. In the published game-speed comparison with Steady arms off, shoulder aim started 0.915 s into the RC45 reload and 0.904 s into RC46. The longest video interval around the wrist return was 18.11 ms and 17.42 ms respectively. The separate instrumented captures recorded a 51–53 ms return to within 1 mm on the first aim entry and zero late glove penetration across eleven matched repetitions. The earlier finger crossing remains under investigation.

### Fitted Vertical Grip return in the RC47 candidate

Source `be03912` on HellForge build 25480438 kept the support hand on the replacement magazine through seating. The return then follows separate paths for partial and empty reloads. The wrapped grasp seats before the trigger hand operates the bolt. The four finger pads clear the grip using their recorded skin weights.

In the fitted Liberator session `9ad9b39627134850becb9407dc85822a`, four partial and two last-round reloads completed during a strafe with Steady arms on and off. On the last-round takes, the deepest sampled glove overlap went from 13.9 to 3.0 mm with Steady arms off and from 13.7 to 1.4 mm with it on. No pre-seat glove-to-magazine gap was measured.

In the fitted Liberator Penetrator session `ba478e01187e437d991d0d88ad46500b`, all eight moving partial reloads ended with a round chambered and 46 rounds. Camera displacement over the 200 ms before reload ranged from 0.38 to 0.80 m. The deepest sampled glove overlap went from 14.2 to 2.9 mm. The written wrist stayed within 0.11 mm of its grip target 120–300 ms after reload exit.

The Penetrator observer initially treated two isolated post-seat displacement samples as a new seating time, counting intentional hand departure as a 240–249 mm insertion gap. The replacement magazine was already within 3 mm of the original mount for at least four successive draws before those samples. One outlier was absent on a subsequent read within the same draw. The other paired an advanced magazine palette with the previous grip pose, confirmed by earlier and later relative samples. The verifier now records the sustained first seat and preserves the later observations separately.

Published [RC47](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.47) from the tested source `be0391272819d7d7a94b90e597e1bed831c6b181`. Both archive imports produced the DLL loaded in clean session `74a26944670b411fb724ba1c9cb500a2`. Eleven fitted Liberator moving reloads completed, including an 11.12-degree turn followed by a 10.76-degree return during the reload. The two combined preview videos use game-speed footage. The saved arm settings were both enabled at launch and verified after restoration.

The arm-drive suite passed 3,604,603 recorded-pose checks. All 470 Python tests passed after the casing startup fixture was limited to the casing functions. The native suite's external retail camera differential reported the same eight divergent cases on RC46 and RC47.

### R-63 Diligence pickup during a shoulder-aim change

Riggs’ Room runs `6fb1f747884c4c508a8e0898bf0034d8` and `1aeee64b9c3941e788c01192f6a925a9` compared RC46 and RC47 on the R-63 Diligence with the standard Vertical Grip, combat scope and extended magazine from the same fitted recipe. Four reloads per build started in a verified strafe. Partial reloads ended with 26 rounds and empty reloads with 25. Every take consumed one spare and chambered a round.

| Moving Diligence reload | RC46 peak visible magazine-to-glove gap | RC47 peak visible magazine-to-glove gap |
|---|---:|---:|
| Partial, Steady arms on, raise shoulder aim | 1.59 mm | 1.57 mm |
| Partial, Steady arms off, release shoulder aim | 120.23 mm | 118.82 mm |
| Empty, Steady arms on, raise shoulder aim | 75.66 mm | 75.32 mm |
| Empty, Steady arms off, release shoulder aim | 5.35 mm | 5.27 mm |

The RC47 film shows the incoming replacement magazine at the bottom of the view before the support glove reaches it, about 1.27 s into the partial reload with Steady arms off. At the two large RC47 gaps, the written wrist had moved 178.54 and 84.87 mm from the wrist read at the start of the draw. The planted-arm share was zero at both samples. RC47's measured glove overlap with the grip during regrip remains near 14 mm on this rifle.

A replay held the RC47 magazine and camera poses fixed and put the worn glove at the before-write wrist pose. It checked the logged written wrist against the rendered glove wrist in the grip frame before comparing contact. Across 30 coherent draws around the larger gap and 29 around the smaller gap, the reposed glove touched the magazine on every measured draw. A fresh RC47 run with grip alignment temporarily disabled will test the same handoff directly.

### Straight thumb returning to the standard Vertical Grip

The fitted Liberator compared RC47 run `3166128fa0cd4370aefdbe61385a0c56` with candidate `c52dcb4` run `f5f330ffcc5a4dc8949ae25eeeb12a32`. The same six moving reloads ran with the straight thumb, including a partial reload starting aimed or entering aim after the reload began, and a last-round reload with each arm-motion setting. The observed thumb crossed the fitted grip by as much as 14.25 mm on RC47. On the candidate the closest sampled thumb surface during the return was 14.43 mm outside the grip. The magazine stayed in contact through seating in both last-round takes.

The thumb correction reuses the last stable straight-thumb pose on this fitting and only blends its rotations as the wrist approaches. In the six recorded candidate trajectories the wrist entered the correction window 353–379 ms after the replacement magazine settled. The arm-drive suite passed 3,604,603 recorded-pose checks.

The straight option still uses a different stationary palm pose. The dominant palm vertices crossed the handle by about 12.3 mm in the held, chambering and settled samples. Swapping the four fingers' poses alone retained that crossing. Reusing the wrapped option's fitted palm and four fingers cleared the grip in the six sampled poses while the straight thumb stayed outside it. Candidate `20ef1d4` tests that shared grasp in the game.

Both [RC48](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.48) package imports produced the exact `c52dcb4` DLL loaded in clean Riggs’ Room session `d4c2b1b6b331475c8d88cd5557ca9aab`. Six already-moving, fitted Liberator reloads completed with the straight thumb. The takes include raising and releasing shoulder aim, empty reloads with both Steady arms settings, and an 11.07-degree turn followed by a 10.71-degree return during the reload. Both arm settings were enabled at launch and restored afterward. The release includes the game-speed last-round comparison.

Shared-grasp trial `20ef1d4` repeated the six fitted Liberator takes in run `6c8702bdcba540db9fccecbae514b8e9`. On coherent draws the deepest palm overlap during chambering and return fell from 13.7 mm to 0.49 mm. The held and settled palm cleared the grip by at least 0.63 mm, and the straight thumb cleared it by at least 20.01 mm. In the two last-round takes the corrective blend began 360–362 ms after the supported magazine seated. An integrated candidate is staged for the Diligence with both thumb options and the magazine-lift trial file absent.

### R-63 Diligence chamber-cue follow-up

The RC47 control run `acac7489b4304e1c82b51405a26ef3a1` used the same fitted rifle and motion sequence with grip alignment temporarily disabled. Peak visible magazine separation fell from 118.82 to 1.54 mm in the partial release and from 75.32 to 6.67 mm in the empty raise. The partial raise control stayed near 1.6 mm. The player was already moving in all three takes, the magazine seated, and the settings were restored. The Diligence's verified receiver and descriptor pair was absent from the chamber-cue check. Trial `013ffc1` adds that pair so the fitted reach can follow the observed magazine reload.

The chamber-cue trial `013ffc1` repeated the four fitted Diligence takes with grip alignment enabled in run `60dcba743bc94e1ba1954d8cd9a49df3`. The partial release gap fell from 118.82 to 1.58 mm, and the empty raise gap from 75.32 to 6.25 mm. The two control takes measured 1.41 and 5.83 mm. All four reloads chambered a round and consumed one spare. The ordinary launcher and both arm settings were restored afterward.

The Diligence still needs work during the return to the grip. Peak sampled glove overlap remained about 14 mm. The Steady-on partial raise exited shoulder aim before the reload flag cleared on the trial, as on the earlier RC46 control. Its late overlap was 7.75 mm compared with 7.41 mm on that control. The corresponding RC47 take released aim after the reload and measured 3.70 mm. The release timing therefore needs to be matched when evaluating changes to the return itself.

An offline replay tried translating the wrist after sustained departure from the magazine, with a 24 mm displacement limit. All four takes reached the limit. Peak overlap remained 13.2–13.7 mm, within 0.6 mm of the captured poses. Blending the wrist and finger rotations towards their captured settled orientations still left roughly 14 mm of peak overlap. The worst contacting part varied between palm, thumb and little finger as the hand returned.

Integrated source `1af5977` ran the same four Diligence takes with the wrapped thumb in session `5920fb4d34be43c698104fd05509fa90` and with the straight thumb in `ec95694bfa2144cba42f187e1e90fc08`. Both sessions loaded the same DLL and ran without the magazine-lift trial flag. Eight reloads consumed one spare each, chambered a round, and finished at 25 rounds when empty or 26 when partial. Visible magazine pickup gaps were 1.45–1.49 mm in the partial takes and 5.15–7.53 mm in the empty takes. The return to the fitted grip still showed up to 13.73 mm of overlap. Both arm controls were verified after each session restored the normal launcher.

A 41 mm lift in grip space was fitted to the chambered return, starting inside 180 mm of the settled wrist and tapering into the calibrated hold. In all four wrapped partial-reload traces used for fitting or validation, the wrist stayed more than 267 mm from the hold through magazine seating. The fitted lift reduced peak glove overlap from 11.3–13.7 mm to 1.8–6.1 mm in the offline replay. It introduced zero new static receiver intersections in those samples. The receiver mount was reconstructed from its attachment bone and validated against the rendered ejector at about 0.045 mm median error. The empty reload takes use a different path. Trial `c8f77ea` applies the lift only to the fitted R-63's chambered return.

With the wrapped thumb in Riggs’ Room session `23e187dc104c4af68913f6d5aba9fdc3`, the new path reduced support glove overlap during partial reloads from 12.09 to 0.50 mm with Steady arms on and from 13.73 to 2.37 mm with Steady arms off. In the clean, imported package session `910eb347a4fb43e0be0612e07c833c10` with the straight thumb, the corresponding measurements were 2.52 and 2.30 mm. All four partial reloads seated the magazine with a measured pickup gap of 1.43–1.56 mm. The game-speed capture shows the wrapped return next to the combined control.

In both wrapped control runs, the empty-reload wrist reached within 2 mm of the fitted hold for 9–20 consecutive draws before the reload flag cleared. It then moved 78–101 mm away and settled again 109–139 ms after the reload ended. A staged read-only observer samples the fitted receiver's chamber feed and rendered bolt handle beside both wrists so the earlier contact can be compared with the end of chambering.

Published [RC49](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.49) from `c8f77ea`. Both launcher imports produced the DLL loaded in the four clean Diligence takes and six clean Liberator takes. The fitted Liberator completed a 10.96-degree turn and 10.67-degree return during its moving partial reload. The release includes the matched Diligence grip-return footage. The normal Riggs’ Room session was restored with both arm options enabled, and the live render log recorded 68 joints and 18 arm pieces refreshed.

### Keep the Diligence grip seated after chambering

The same-draw RC49 observer in Riggs’ Room run `e63002c1cf4d4b2c9fa9192580714072` measured two moving empty reloads. The rendered bolt closed 357–369 ms before the first fitted grip contact, and the chamber was loaded 289–305 ms before contact. The support wrist then moved 74.95–80.74 mm away, with the largest departure 22–23 ms after the reload flag cleared. At one departure, the game’s wrist was within 0.15 mm of its ordinary carry reference while the fitted reach was solving a different shoulder position.

Trial `c6b1be7` keeps the captured support arm in grip space after sustained fitted contact with a chambered round. It blends into ordinary carry after that pose has settled. Across the four empty takes with Wrapped and Straight thumb, in runs `26c6a1bc67604e70b57ebbb6898831ed` and `d27f6ab5ce7a4600bc7ccf29390dc7f3`, the wrist stayed within 1.95 mm of the fitted hold after first contact. From contact through 420 ms after the reload ended, the largest adjacent-draw wrist step fell from 46.12–61.63 mm on RC49 to 0.72–1.23 mm on the trial. The worn glove reached at most 0.21 mm of overlap in that interval. All four takes used the native bolt and magazine action and ended with 25 rounds, including the one in the chamber.

Published [RC50](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.50) from `c6b1be7`. Both launcher imports produced the DLL that ran the four clean fitted Diligence takes in session `d73b5619dd424297bb79615083301cd1`. In the two last-round takes, the wrist remained within 1.27 mm of the grip from first contact through the carry handoff. The greatest adjacent-draw wrist step was 0.89 mm and the worn-glove samples cleared the grip. The normal Riggs’ Room session `5aee03edad7e41d9b5403908fabd9122` was restored with both arm settings enabled and live joint writes confirmed.

The earlier approach after chambering still crosses the grip. In the four wrapped and straight captures, the thumb's peak overlap occurred 76–131 mm from the fitted wrist target and the palm's peak occurred 31–47 mm from it. An offline one-direction lift left 9–14 mm of overlap in the paired captures. Separate thumb curl trials reduced the straight thumb's peak overlap to 3.13 mm and left 11.75–12.06 mm on the wrapped thumb. These measurements place the remaining approach problem before the seated handoff.

### Guide the Diligence hand around the grip after chambering

Trial `0849099` guides the wrist around the standard Vertical Grip between chambering and first fitted contact. It changes the wrist position and rotation in the grip's frame and turns the thumb at its metacarpal. The correction fades to zero at the seated pose. The fitted R-63 Diligence used its combat scope and extended magazine throughout.

The read-only replay used two takes to fit the correction and four held-out takes to check it. Across all six, sampled glove overlap fell from approximately 14 mm to 3.6 mm or less. The 230 matched draws also cleared the fitted extended magazine. In live runs with Wrapped and Straight thumb (`dfaedc88050b40a3a1082dd26cd6b1d7`, `f59a174b5f824b8183f21758cde46cd9`), peak post-chamber overlap was 3.20 mm. The hand stayed within 1.40 mm of its seated pose after first contact in all four empty reloads. In the partial-reload controls, peak wrist-to-magazine gap was 1.56 mm and all four completed with 26 rounds.

A separate earlier thumb overlap occurs on the reach from the seated magazine toward the bolt, before the bolt opens. In the four instrumented takes it reached 6.32–8.47 mm. An offline replay rotated only the thumb around its local Y axis, peaking at 21 degrees in the relevant part of that reach. All four replays and both held-out packaged takes had zero sampled grip overlap and no new receiver or extended-magazine intersections. The extended magazine cleared the glove by at least 13.70 mm, the largest added step in the first four takes was 7.21 degrees between measured draws, and the correction reached zero at least 23 draws before the bolt appeared open. This earlier phase still needs a live test.

Published [RC51](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.51) from `0849099`. Both launcher imports produced the DLL that ran the four uninstrumented fitted Diligence takes in session `85e34b34340341128dd55d7b1638103b`. Peak post-chamber glove overlap was 3.96 mm and the greatest wrist departure after first contact was 1.97 mm. The normal Riggs’ Room session `d6500ba1db22442f8bec50ce6102a6e5` returned with both arm settings enabled. The live rig refreshed 394 joints and 90 arm pieces after handback.


### Clear the Diligence thumb on the reach toward the bolt

Trial `9ba103d` rotates the thumb about its metacarpal after a verified empty reload has a loaded magazine and an empty chamber. The movement is keyed to the wrist's position relative to the standard Vertical Grip. Across six RC51 control takes the spatial window closed at least 267 ms before the bolt opened, and the same window stayed closed through the rest of the bolt action. The correction moves only the thumb. The game continues to drive the wrist, magazine and bolt.

In moving reload runs `abc31efe1e1049ed8640a796630f0fe0` and `063213563cec4ad9b88ade696f7ec8d0`, the fitted R-63 Diligence used Wrapped and Straight thumb with Steady Arms while moving enabled and disabled. The sampled overlap before bolt opening fell from 6.32–8.47 mm to zero in the four empty takes. The receiver and magazine were clear in the corrected window, with the glove at least 19.48 mm from the extended magazine. The bolt and chamber advanced in order and each empty take ended with 25 rounds and one spare magazine spent. Four partial reload controls also completed.

Published [RC52](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.52) from `9ba103d`. Both launcher imports produced the DLL that ran the four packaged Diligence takes in session `aa45cbe1448d4ee9b9a4bfa483948982`. Neither empty take showed sampled grip overlap before the bolt opened. After chambering, maximum overlap was 3.13 mm and the wrist stayed within 1.01 mm of its seated pose after first contact. The normal Riggs’ Room session `7e7e395376cb4775936edee20f30704f` returned with both arm settings enabled. The live rig refreshed 454 joints and 99 arm pieces after handback.

### Fitted Liberator reloads with a late shoulder-aim change

The packaged RC52 build ran ten reloads in Riggs’ Room sessions `c1d809f408034cfbb0e7f6af2bfcf860` and `1287c915a9c94e3f9f1316b4298235c4`. The AR-23 Liberator kept its standard 30-round box, Vertical Grip, optic and compensator, with the Wrapped thumb. The character was already strafing before every reload, and each take chambered a round and consumed one spare magazine. Both Steady arms settings were tested.

The four empty takes showed a fast receiver turn roughly 150 ms before the reload flag cleared. With Aim released and pressed again, the receiver turned up to 5.12–5.28 degrees between consecutive draws in camera space. With Aim held through the reload and early return, the same phase reached 5.22–5.28 degrees. The rendered support wrist moved less than 0.19 mm relative to the fitted grip during the turn in all four takes. The trigger wrist moved 22.6–22.9 mm between draws relative to its socket around the same phase in both input sequences. The matched footage aligns the four captures to the last reload draw.

In the six partial takes, Aim was released between 260 ms before and 92 ms after the final reload draw. All six returned the support palm to within 5 mm of its settled pose by 31 ms after the reload, including the Steady-off take that released Aim on the last reload draw and pressed it again 158 ms later. This is a repeatable result for the tested fitting and inputs. The early motion during reload and behavior with other weapons and attachments remain separate checks.

### Fitted Adjudicator loses its grip at the end of an empty reload

The packaged RC52 build ran two empty reloads in Riggs’ Room session `b09ff1a2c2ca4c859ebf4e57055b45ae`. The BR-14 Adjudicator kept its 30-round magazine, flashlight Vertical Grip, optic and muzzle fitting. The character was already strafing left when each reload started and held shoulder aim through the handoff. The reloads each finished with 30 rounds and spent one spare magazine.

With Steady arms enabled and disabled, the support palm was within 5 mm of its settled position on 42 draws before the reload ended. It then moved 118–119 mm from that position, peaking 31 ms after the last reload draw. The rendered glove wrist moved 62–70 mm relative to the fitted grip in one draw. The palm settled again after 224–225 ms. The same kind of late departure was measured on the Diligence before its fitted grip hold fix, so the next test should verify the Adjudicator’s chamber timing before applying that hold to this fitting.

The partial-reload comparisons were stopped before capture. The normal Riggs’ Room session `a85574d0adbe4dd7b39a164204e887ed` was restored with both arm settings enabled. The live rig refreshed 68 joints and 18 arm pieces after handback.

### Keep the Adjudicator seated through the end of an empty reload

The RC52 feed trace in session `a36a65ec5ac44f00a1e2a792205b36bb` recorded new magazine feed before the chamber loaded. The chamber loaded 814–822 ms before the last reload draw. The support wrist matched its pre-reload hold at that point and stayed within 4 mm through 32–39 ms before the reload ended. It then moved 94–109 mm from the pre-reload position. This fitting has a different grip model and resting wrist position from the standard Vertical Grip on the Diligence.

Build `5d6bbcf` uses the settled shoulder-aim wrist position learned on the fitted Adjudicator. After the chamber loads and the hand reaches that position, it keeps the displayed arm and fingers in the grip’s frame. The arm blends back once ordinary carry reaches the grip. The empty-reload condition excludes reloads that began with a chambered round.

In Riggs’ Room trial `145ab7a604534fa1b0ea21351d9aa254`, the character was already strafing left or right before reloading and held shoulder aim through the handoff. With both arm settings enabled, the greatest wrist departure during the first 250 ms after the reload fell to 1.02 mm left and 0.13 mm right. The greatest adjacent-draw wrist step near the handoff fell to 0.17 mm. Both empty reloads completed with 30 rounds. The chambered control retained its normal magazine feed sequence, completed with 31 rounds and settled within 106 ms. Both installer paths reproduced the DLL loaded for the trial. The normal Riggs’ Room session `9758b134d02345c3ad797314a953c5f5` returned with both arm settings enabled.

### Vary shoulder aim during the moving Adjudicator reload

The published RC53 package ran four reloads on the same flashlight Vertical Grip fitting in Riggs’ Room session `e634e1247b134d23b6c482aab0e6f890`, with both arm settings enabled. In all four takes the character was already strafing when reload began and kept moving through the handoff. The empty takes released and pressed Aim during magazine work, released after chambering and pressed again 14 ms after the last reload draw, or kept Aim released through the finish. After the first regrip, the wrist stayed within 1.04 mm of the seated position through 280 ms after reload exit. The take that kept Aim released then blended roughly 29 mm into the ordinary hip grip, with a maximum step of 3.18 mm per draw through 600 ms after reload exit.

The partial reload kept a chambered round while the magazines changed and finished with 31 rounds. The hand reached the hip hold before the observed re-aim at 207 ms after the last reload draw, then moved into the aimed hold without reversing back toward the magazine. The source DLL came directly from the published TFP-only upgrade and matched the digest of the binary recorded by the live loader.

### Repeat the aim change with the standard Vertical Grip

Riggs’ Room session `6947adbdef9a481bb105a112de8aa9f5` ran the same RC53 binary on a second BR-14. Before equipping it, the harness verified that the optic, muzzle and 30-round magazine matched the original and that the standard Vertical Grip had its full 13-node model. Both arm settings stayed enabled. The Aim-held reload kept the wrist within 0.12 mm of the settled grip after recontact. In the other reload, Aim went up 548 ms before the end and came back 31 ms after. The wrist left the grip before the aim press and reached a 117.01 mm departure 6 ms after the last reload draw. The largest adjacent-draw wrist step was 32.32 mm.

Trial `a9fd15f` also learns the standard Adjudicator fitting’s seated position and retains the hand after chambering. It keeps the Diligence empty-reload thumb and approach corrections tied to the Diligence. In session `df6e2d4707d04ccf801b2826681aa5fc` the Aim-held control stayed within 0.17 mm after recontact. With the same release-and-repress input, the greatest departure fell to 5.94 mm and the largest adjacent-draw step fell to 1.51 mm. The remaining 5.94 mm movement peaked 108 ms after the last reload draw. Native re-aim arrived 175 ms after the last reload draw in this trial. The candidate remains on the trial branch pending a comparison with closer native re-aim timing.

### Match the Adjudicator inputs to the observed reload

A read-only observer of the equipped Adjudicator signaled when the replacement magazine fed the chamber and when the native reload cleared. The input helper stayed open across both signals. These gates made Aim release relative to chambering and re-aim relative to reload end comparable between RC53 session `2d97b1139d8c4e588aec18cfdccfeeb5` and trial session `51f6fc537df34a96957872c98e541dd9`.

In the early pair the game registered re-aim at 39.52 and 40.26 ms after the last reload draw. In the delayed pair it registered re-aim at 173.46 and 176.50 ms. The observed release times differed by at most 7 ms. RC53 kept its wrist within 0.16 mm after recontact in both cases. The trial applied the captured hold throughout the handoff and measured 4.53 mm and 7.11 mm of wrist departure. All four reloads chambered in the expected feed order while the character kept strafing. Their chamber-to-end intervals were about 0.82 seconds. In the earlier 117 mm departure, that interval was about 0.95 seconds.

The earlier failing capture contained 13 adjacent native draw intervals greater than 12 ms between chambering and reload end. The longest intervals reached 60.15 and 56.23 ms. The first measured departure above 5 mm appeared on the draw at the end of the 60.15 ms interval. The matched pairs had no adjacent draw intervals greater than 12 ms in the same phase. This associates the original failure with uneven draw timing. A paced or intermittent low-frame-rate comparison is needed to test its effect independently of Aim timing.

Build `ca513ee` uses the captured standard-grip pose when the incoming wrist leaves its seated position. It lets the incoming arm pose through while the wrist remains seated. A C replay used the recorded submitted arm transforms as inputs to the hold function. On the steady-cadence trace, the earlier trial produced 6.98 mm of departure in replay, near the 7.11 mm measured in the full live path. The revised hold passed all the seated wrist draws through unchanged at 0.15 mm maximum departure. On the uneven-cadence trace, the input wrist departed 116.98 mm and the revised hold kept the replay within 0.16 mm through 250 ms after reload end. This replay exercises the hold with observed poses and draw intervals.

Four moving Aim-release and re-aim pairs with the standard Vertical Grip matched within 11 ms in Riggs’ Room sessions `618306a4a9064ee684df9015ebcd2e91` and `f357bfbab44341f6b109c250943d3695`. The revision stayed within 0.61 mm of the grip after recontact, including the delayed re-aim take. The RC53 controls stayed within 0.22 mm. An additional Aim-held reload stayed within 0.14 mm on each build. Both arm settings remained enabled. These live pairs exercised steady draw timing and confirm the revision avoids the larger motion the earlier trial introduced there.

Session `c7874ae66f664bbcb5ff1d3704f1f658` ran the published RC53 binary with a sustained 30 fps game cap. The median native draw intervals were 33.37 ms with Aim held and 33.49 ms with Aim released and pressed again. The maximum interval was 34.89 ms. Both moving empty reloads stayed within 0.16 mm after recontact and finished with 30 rounds. The original intermittent interval pattern remains the condition to reproduce live.

### Compare the Adjudicator hold through measured draw gaps

Brief pauses in the isolated Riggs’ Room session produced measured native draw gaps near 60 ms during moving empty reloads with the standard Vertical Grip. Both arm settings stayed enabled. RC53 session `5284f4a1658a4e90b8ab709e8f345033` and the revised hold in session `a6a2e28042a340e7bb43695209979514` used the chamber and reload gates above. In the delayed re-aim pair, the gap reached 62.16 ms on RC53 and 58.62 ms on the revision. Re-aim timing differed by 5.61 ms and release after chambering by 2.03 ms. The greatest wrist departure was 7.53 mm on RC53 and 0.17 mm on the revision. The early pair reached 59.50 and 59.95 ms and stayed within 0.32 mm on both builds.

A separate pair used consecutive long draws. RC53 session `495ad45eb9424b91993bfcfa974b32ad` recorded 56.96 and 59.13 ms gaps. The revision recorded 53.62 and 59.20 ms gaps. The measured re-aim times were 39.08 and 38.37 ms after the last reload draw. The wrist stayed within 0.15 mm on RC53 and 1.35 mm on the revision. The original 117 mm departure remains covered by the C replay of that capture. The largest RC53 departure in these live pause runs was 7.53 mm.

Fresh and upgrade imports reproduced the `ca513ee` DLL used for the revised live takes.

Published [RC54](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.54) from the tested source, with the verified full and upgrade archives, SHA-256 checksums, and the delayed re-aim comparison footage.

### Verify RC54 on the standard fitted Liberator

Riggs’ Room session `a388e6014d4748be927f8509060414fc` loaded the exact DLL extracted from the published RC54 upgrade archive. The AR-23 Liberator carried the standard 30-round box, 13-node Vertical Grip, optic and muzzle fitting. The harness verified all four parts after each take. Align left hand to grip stayed enabled with the Wrapped thumb. The six shoulder-aim runs tested Steady arms on and off, partial reload with Aim released, partial reload with Aim pressed again, and empty reload with Aim pressed again. The character had already moved 0.38 m in the 200 ms before each reload. Each reload chambered a round and spent one spare magazine.

In the four partial takes, the support palm reached within 5 mm of the settled pose for four consecutive draws by 14.28–23.30 ms after the last reload draw, and stayed within 4.81 mm through 300 ms. The two empty shoulder re-entry takes reached that window within 6.17 ms and stayed within 0.13 mm. The former observed fast turn approximately 150 ms before reload end also appeared in both Aim-held controls. Their receiver turned 5.13–5.31° and their firing wrist moved 22.77–23.07 mm in its socket frame at peak adjacent draws. Their support wrist stayed within 0.19 mm per step relative to the grip during that tail.

The two Aim-held empty reloads then switched to the scope 166.70–167.64 ms after the last reload draw. Both fired one scoped follow-up, ended with 29 rounds and switched back to shoulder aim during the strafe. In each of the four scope entry and exit windows, the visible support wrist stayed within 0.17 mm per draw relative to the grip. The aligned scope footage uses the first native scope draw in each take. This comparison covers the standard fitting at the measured steady draw cadence.

The capture receipts, motion scores and films are under `work/tests/rc54-liberator-aim-matrix.SyRvulwG` in the regular aim worktree.

### Locate the Liberator’s late empty-reload receiver turn

The previous clean RC54 captures show about 34° of accumulated rotation relative to the rig root across roughly 110 ms. The largest adjacent-draw turn fell 142–151 ms before reload end. At that peak the camera rotated 0.03° and the rig root rotated at most 0.07°. The turn accelerates and decelerates across consecutive draws, so the peak is part of a fast receiver movement.

A repeat in Riggs’ Room session `3e287a31ee734e7a8058329df4f2838e` enabled the existing hand trace with the same RC54 DLL and standard Liberator fitting. The visible renderer samples were paired with the arm trace by draw number and checked against the observed grip-angle steps through the swing. The largest paired steps landed 149–150 ms before reload end at 7.63–8.32 ms per draw.

In the Steady-on take the incoming receiver turned 5.204° relative to the camera. The written pose turned 5.216° and the submitted grip turned 5.216°. In the Steady-off take the three values were 5.272°, 5.265° and 5.274° respectively. The incoming rig socket rotated 5.22–5.31° relative to its root. The receiver’s rotation relative to the socket stayed within trace precision. The firing wrist moved about 22.9 mm relative to the receiver before the arm writes and changed by at most 0.01 mm after them. The support wrist moved at most 0.075 mm relative to the fitted grip on the peak draw.

The visible swing follows the incoming reload socket animation. The camera and arm drive preserve it. Both takes also fired a scoped follow-up and finished with 29 rounds. Capture receipts, entry and written samples, and peak-aligned half-speed footage are under `work/tests/rc54-liberator-mount-attribution.nkOV5okT` in the regular aim worktree.

### Verify RC54 on the extended Liberator Penetrator

Riggs’ Room session `793e8ad765b8431381dde4a8558b921d` ran the published RC54 DLL with the fitted AR-23P, 4× Combat Scope, 13-node Vertical Grip, stock muzzle and 45-round extended magazine. All four parts were verified before the rifle was equipped and again after each take. The gameplay descriptor identifies the Penetrator while its native scene receiver is shared with the original Liberator. Both Steady arms settings were tested with grip alignment enabled and the Wrapped thumb.

In both partial reloads the character reversed direction while raising shoulder aim. The rendered support palm returned within 6.26 ms of the last reload draw and stayed within 0.52 mm of the settled grip until Aim was released. The reconstructed glove and extended-magazine rigid body had zero median surface separation on all 55 evaluated insertion draws from first visibility through sustained seating. Both takes finished at 46 rounds and spent one spare.

Both moving empty reloads that released Aim returned to shoulder aim at 156.78–157.22 ms after the last reload draw. The support palm stayed within 0.11 mm of the settled grip from that first shoulder draw through the measured return window. The other two empty reloads held shoulder aim through completion, entered the scope 165.12–165.44 ms later, fired one scoped shot, and switched back to shoulder aim. They finished with 44 rounds. Peak adjacent-draw support-wrist motion relative to the grip was 0.22 mm across the measured scope transitions.

Gamescope exited when the first capture started. The verified retry retained the 120 fps game preset while recording at 30 fps. The measurements use the submitted poses; the footage uses the recorder cadence. Captures and renderer receipts are in `work/tests/rc54-penetrator-aim-retake.GdK2EwHs` in the regular aim worktree.

### Verify RC54 Punisher ejection through Aim and reload timing

Riggs’ Room sessions `12b009a7faae454892f9607018c6dde6` and `3120cca7e9b74497950031aba124bc94` used the published RC54 DLL with both Steady arms settings. The same fitted SG-8 Punisher and its two attachments were verified before equipping. The scopes and particle logs tied each pump event to the held receiver, the owned shell slot, and the first submitted shell. The game used the 60 fps preset. The independent recording used 30 fps.

The first session captured eight shells while holding shoulder aim, releasing it during a continuous strafe, reversing direction as Aim went up, and asking for a reload after releasing Aim. Every first submitted shell was within 0.10 mm of the current port. The previous draw’s port was 9.37–34.75 mm away. The two reload inputs took effect 49.89–66.87 ms after the observed pump events.

The second session ran six more shots. Two released shoulder aim 15.08–16.25 ms before ejection, with lateral movement at 1.70–1.97 m/s. Two entered reload 50.30–64.75 ms before ejection, with lateral movement at 1.39–1.47 m/s. The other two observed the reload flag within 1 ms of the initial pump event. All six shells were within 0.19 mm of the current port. The previous port was 11.25–33.08 mm away.

Across both sessions the pump event followed the shell count decrement by 449.67–469.30 ms. The first submitted shell followed the pump by 2.96–5.20 ms. At the first observed movement, all 14 render positions matched the contemporaneous simulation position. Four of those samples contained two observed simulation updates before that draw. At the tested camera placement, 12 shell centers started just behind the camera plane and the two reload-overlap centers projected below and to the right of the frame. The side-by-side films mark the first submission from the timestamps.

The measurements and half-speed footage are under `work/tests/rc54-punisher-pump-aim.pMfJsjUa` and `work/tests/rc54-punisher-pump-overlap.eTESrrQl` in the regular aim worktree.

### Check the regular Liberator rig during diagonal movement

The reported input was diagonal movement before pressing reload. In
session `382754bb746d4bafb7cf3c79cf08d316` the published RC54 ran eight fitted AR-23 takes:
forward-right and forward-left, chambered and empty, each with Steady
Arms enabled and disabled. The rifle stayed in hip view with Wrapped
thumb and grip alignment. Both movement axes were already active for
200 ms before reload and were still active at the end. Each take
chambered a round and spent one spare magazine. The game used the
120 fps preset and the harness ran in a 1280×720 window.

The matching worn-glove skin and the standard magazine's rigid body
met when the replacement magazine first projected into view. The
largest sampled median separation through seating was zero for all
eight takes. After four consecutive draws within 5 mm of the settled
grip, the palm stayed within 4.16 mm through the first 380 ms after
reload. That first sustained contact began 46.83–80.24 ms after reload
end on partial reloads and 157.22–163.53 ms after empty reloads.

[Diagonal motion and ammo receipts](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-liberator-diagonal-reload.jQGf4pT9/diagonal-reload-score.json) ·
[Magazine and glove geometry](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-liberator-diagonal-reload.jQGf4pT9/diagonal-visible-magazine-seat.json)

The installed RC4 reproduced the reported partial reload in session
`717164ad97654d9ead754471e7c69c91` at a measured 30 fps. With forward and right held
before and through reload, the magazine entered view about 100 ms
before the glove touched it with Steady Arms on. The observed surface
gap reached 97.87 mm. With Steady Arms off, the gap reached 114.63 mm
and none of the visible samples through seating registered contact.

The same inputs and fittings on RC54 session `abff3c4d92fd4e0fa3df711ae82b0b82` measured
33.32–33.42 ms per draw. The glove met the magazine on its first
visible sample and remained in contact on all seven sampled draws
through seating in both settings. The support palm settled on the
grip at 86.17–86.64 ms after the reload flag cleared and stayed within
0.12 mm of that pose after initial contact. The installed RC54 DLL
matched the tested release digest. The standard RC4 DLL was backed up,
and both arm options and the Wrapped thumb stayed enabled. KWin
reported the 1280×720 harness window on HDMI-A-1. The game presented
HDR10 and the Gamescope relative cursor capture remained enabled.

[RC4 reproduction](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc4-liberator-diagonal-control.iwTkBBLG/diagonal-visible-magazine-seat.json) ·
[RC54 at the same cadence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-liberator-diagonal-light.BUkTPqeB/diagonal-visible-magazine-seat.json) ·
[Matched diagonal reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-liberator-diagonal-light.BUkTPqeB/diagonal-reload-comparison.mp4)

### Verify the fitted Adjudicator during the same diagonal reload

The running RC54 session `abff3c4d92fd4e0fa3df711ae82b0b82` used a duplicate
of the fitted BR-14, with the flashlight Vertical Grip, 30-round
magazine, Tube Red Dot and 8 mm Flash Hider. The game measured
33.30–33.51 ms per draw. Each Steady Arms setting ran a partial
reload moving forward-right and an empty reload moving forward-left
in hip view. Camera motion confirmed both axes before and through
reload. The four takes chambered and spent one magazine each.

The reconstructed glove touched the magazine when it first came
into view and through seating on all 11 sampled insertion draws
per partial take and 13 per empty take. The support palm reached
sustained foregrip contact 85.17–85.32 ms after the partial reload
and 151.23–153.20 ms after the empty reload. From that contact
through the measured return, the palm stayed within 4.50 mm of
its settled pose. The original rifle returned with its original
ammunition. Both arm settings stayed enabled after the test and
the session continued on the verified RC54 DLL.

[Diagonal grip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-adjudicator-diagonal-light.g70ux7cV/diagonal-reload-score.json) ·
[Same-draw magazine contact](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-adjudicator-diagonal-light.g70ux7cV/diagonal-visible-magazine-seat.json) ·
[Forward-left empty reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc54-adjudicator-diagonal-light.g70ux7cV/adjudicator-diagonal-empty-reload.mp4)

### Retest diagonal reloads on RC55

Riggs’ Room session `4d8cc063215a4dad926e200e09104f39` loaded the published
RC55 DLL at SHA-256
`33562d15c4f8bd01b56684d1f656797a47e83e76db23a8168cc7746a93161071`.
The fitted AR-23 Liberator and BR-14 Adjudicator used 30-round magazines
and their verified vertical foregrips. The eight hip-view takes spanned
forward-right and forward-left movement, backward-right movement
and a reversal from forward-left to forward-right while reloading.
They included chambered and empty reloads, with Steady Arms on for
both rifles and an additional Steady Arms off take on the Liberator.
Median draw intervals were 33.30–33.55 ms. Camera displacement
confirmed both movement axes before and through reload in every take.

The worn glove met the new magazine on its first visible draw and
through seating in all eight takes, covering 59 sampled visible draws.
In the Liberator takes the glove also stayed in contact with the old
magazine on each visible draw between first grasp and first detachment.
The support palm entered the 5 mm grip threshold 85–154 ms after the
last reload draw and stayed within 2.38 mm of its settled pose through
the measured return. Each take spent one spare magazine and chambered
a round. The original Adjudicator returned with 30 rounds and eight
spare magazines. Both arm options remained enabled.

The earlier RC4 control showed an approximately 115 mm gap in the
matched forward-right Liberator partial reload with Steady Arms off.
The RC55 clip uses that same input and fitting. The Adjudicator clip
shows the backward and diagonal-reversal takes.

[RC4 and RC55 Liberator footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-diagonal-reload.LyjVp2y6/diagonal-reload-comparison.mp4) ·
[RC55 Adjudicator directions footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-adjudicator-diagonal.BuhGl1wn/adjudicator-diagonal-directions.mp4) ·
[Liberator measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-diagonal-reload.LyjVp2y6/diagonal-reload-score.json) ·
[Adjudicator measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-adjudicator-diagonal.BuhGl1wn/diagonal-reload-score.json)

### Repeat reloads with both diagonal movement keys held

Riggs’ Room session `f6420c09ed5c4e5a88a868c9ef1ec0b6` ran eight
regular-rig takes on the published RC55 DLL. The fitted AR-23 Liberator
used the standard magazine and Vertical Grip. Tests began with both
movement inputs held for 800 ms. The movement samples confirmed both
axes before reload and through the last reload draw. The takes covered
all four diagonal directions, one direction reversal during reload,
two shoulder-aim reloads with Steady Arms on and off, and an empty
reload. Align left hand to grip remained enabled.

The median draw intervals were 33.19–33.61 ms. The worn glove met the
replacement magazine on its first visible draw and stayed in contact
through seating across all 42 visible draws. The support palm
returned within 5 mm of its settled grip pose 83–152 ms after the
last reload draw and stayed within 2.23 mm through the measured return.
The harness ended on the original Adjudicator with 30 rounds and eight
spare magazines. The RC55 DLL and saved settings passed byte checks.

[Four diagonal directions at half speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-diagonal-user-repro.NSblEw5q/liberator-diagonal-reload.mp4) ·
[Movement and foregrip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-diagonal-user-repro.NSblEw5q/diagonal-reload-score.json) ·
[Magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-diagonal-user-repro.NSblEw5q/diagonal-visible-magazine-seat.json)

### Track RC55 Liberator ejection during diagonal reversals

The same RC55 Riggs’ Room session used the fitted AR-23 with the
standard 30-round magazine, Vertical Grip, optic and muzzle fitting.
Four ten-shot automatic bursts started during diagonal movement.
Forward input stayed held, and the strafe direction and view turned
mid-burst. Camera measurements confirmed a lateral direction reversal
before the last shot in all four takes. Both directions were tested
with Steady Arms on and off. Median game draw intervals were
33.27–33.37 ms at the saved 90° field of view.

All 40 ammunition changes matched an owned particle event and its
first submitted casing. Each birth matched the current port at the
trace’s 0.001 mm reporting precision. The previous port was 39.7–125.7
mm away. The first particle draw was 2.98–4.50 ms after the observed
ammo change. In the 38 tracked first movements, the case traveled
87–249 mm by the next draw, 31.82–34.68 ms after birth.

Every casing center projected below the image at birth. Of the 40,
31 entered the viewport 31.97–67.35 ms later within the recorded
particle tracks. The other nine tracks ended without a confirmed
in-frame center. Projection measures the particle center and the
footage shows the visible brass during the bursts. The original
Adjudicator and its ammunition were restored and both arm settings
were verified enabled.

[Quarter-speed footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-casing-diagonal-retake.ueHs6jXH/diagonal-casing-reversal.mp4) ·
[Owned casing, port, movement and projection measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-casing-diagonal-retake.ueHs6jXH/diagonal-casing-motion.json)

### RC78 Adjudicator shoulder aim and Liberator magazine reach

Riggs’ Room session `b1b23ea5dc1948ec867b803c21e5ca5e` repeated shoulder-aim
entry and release on the fitted Adjudicator with Steady Arms on and off,
and with the skin palette route disabled. It also repeated fast aim taps
after a diagonal reload and a Steady Arms toggle. Across 1,831 written
wrist samples at 30 FPS the largest distance from the fitted wrist
target was 0.142 mm. The earlier 28 mm offset remains unexplained.
[Steady Arms comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/adjudicator-aim-grip-contact/work/tests/aim-contact/rc78-summary.json)
and [reload and aim repeats](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/adjudicator-aim-grip-contact/work/tests/aim-contact/rc78-history-summary.json).

The first Liberator trial in session `d45b9d05ef424c57bbd06030f1cfe0c9`
reduced the largest wrist step in the first nine reload draws from
228 to 159 mm with Steady Arms on, and from 206 to 167 mm with it off.
All four live RC78 and trial takes loaded the same fitted rifle to 31
rounds and spent one spare. The before and after recordings face
different directions in the range. [Opening comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/adjudicator-aim-grip-contact/work/tests/aim-contact/liberator-opening-comparison.mp4)
and [measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/adjudicator-aim-grip-contact/work/tests/aim-contact/opening-comparison.json).

The later candidate uses more lift and less wrist rotation. The compiled
C replay applied its arm solve to 11 captured takes at 30 and 120 FPS.
The largest opening wrist step fell in each take, and the reconstructed
glove had zero foregrip triangle crossings on the corrected draws.
The highest added peak turn was 3.67 degrees at 120 FPS. These are
replay results for the later candidate. RC78 was restored and verified
in first person in the firing area.
[Compiled replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/replay-opening-low-turn.json).

### Verify the settled Liberator hold at 120 FPS

Published RC78 in Riggs’ Room session `e174c30fc9204fbbb48fa82c1293cb4a`
and the low-rotation trial in session `eb85aa652bf14c78bd11c2baedcfdff4`
ran the same fitted Liberator. The arm trace reported a median 8 ms
between reload draws in both sessions. In the settled carry samples,
which include a diagonal strafe before firing and a second hold after
reload, both wrists and both elbows stayed within 0.174 mm of their
respective starting positions in the receiver’s frame. This covers
1,609 written draws with Steady Arms on and off. The held pose can ride
with the rifle without animating the fingers and limbs during this move.

All four chambered reloads started after diagonal movement and finished
with 31 rounds and one spare spent. With Steady Arms on, the largest
wrist step in the first 270 ms fell from 59.08 to 54.74 mm. With Steady
Arms off it grew from 57.01 to 84.56 mm. The latter step was 9 ms after
reload first showed on the trace. The equivalent first release step on
RC78 was 33.60 mm. On the first release frame, the new clearance path
adds translation at the same time the existing handoff takes the hand
off the grip. The native wrist at entry matched within 0.2 mm on these
draws. Keep this candidate in the test worktree until its release step
is smooth in both regular-rig settings.
[Measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/hold-and-reload-live/comparison.json) ·
[Game-speed video](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/hold-and-reload-live/liberator-hold-and-reload.mp4)

### Verify a direction-sensitive Liberator release

The full clearance offset added motion in the same direction as the
native wrist when it crossed the handle. The revised path reduces that
part of the offset as the wrist crosses the side of the handle. It still
lifts the glove on the other path and rejoins the native animation
before magazine contact. The installed trial DLL had SHA-256
`2dc6b9689527c8dd611c022210c9f20fb2aeb170d605d78c2f55af3c5cc3c822`.
The compiled C replay had zero glove triangle crossings on the corrected
draws from 11 prior captures. The check for the first unseated Steady
Arms off wrist fails against the earlier trial and passes on this build.

Riggs’ Room session `60d916cde2b74e2dae9011b325565d8d` used the same fitted
Liberator and moving chambered reload as the RC78 120 FPS control. With
Steady Arms off, the largest wrist step over the first 270 ms was
54.58 mm, down from 84.56 mm in the earlier clearance trial and
57.01 mm in RC78. With Steady Arms on it was 56.18 mm, compared with
59.08 mm in RC78. The first release step still increased from 15.32
to 52.83 mm with Steady Arms on and from 33.60 to 46.57 mm with it
off. The match at the magazine and the look of that first step both
matter for a native-looking release.

At 30 FPS, session `2eedd3f176af401a930ed6c4c314965a` measured peak
steps of 172.46 and 160.13 mm with Steady Arms on and off. The earlier
RC78 takes with the same fitting and reload input measured 228.00
and 206.15 mm. All four trial reloads finished with 31 rounds and one
spare spent. The written wrists and elbows stayed within 0.19 mm of
their initial receiver-relative positions in the sampled settled holds.
A read-only palette trace reconstructed the worn glove and measured
zero foregrip triangle crossings in 28 opening draws across both
rates. Keep this candidate local while smoothing the first release draw.
[Measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/release-curve-live/comparison.json) ·
[Rendered glove clearance](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/release-curve-live/palette-clearance.json) ·
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/release-curve-live/liberator-hold-and-reload.mp4)

### Let the fingers release before lifting the wrist

The 120 FPS glove palette showed which part of the hand crosses the
vertical foregrip at the start of the Liberator’s chambered reload.
Reprojecting the worn glove onto the native wrist showed 7–14 mm of
overlap at the four fingers in the first release draws. The palm and
thumb had clearance in those reconstructed poses. The next trial
uncurls the four fingers during departure and reduces the wrist lift.
It uses the fitted hold until the reload actually releases the hand,
then restores the native digits before the old magazine.

Riggs’ Room sessions `d0e3c35d7903441d91c00b7f7fc29434` and
`82ef085c08214fa48d74db8ee5071146` tested the trial at 120 FPS and
30 FPS respectively. The 120 FPS Steady Arms on first release step
fell from 52.83 to 17.60 mm in the matched forward-right test. The
forward-left take measured 10.99 mm. With Steady Arms off, the first
steps were 48.73 and 54.36 mm. The 30 FPS peak steps were 176.07 mm
with Steady Arms on and 160.97 mm with it off, compared with the
earlier RC78 228.00 and 206.15 mm takes. Every reload chambered a round
and spent a spare magazine. The rendered glove cleared the foregrip
in 48 of 49 sampled opening draws across both rates. The remaining
120 FPS draw had 0.80 mm of wrapped-thumb overlap, with the four
fingers clear.
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/digit-release-live/liberator-hold-and-reload.mp4) ·
[Glove palette measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/digit-release-live/palette-clearance.json)

A small wrist offset in the grip’s frame cleared the thumb without
changing any thumb joints. The 120 FPS retest in session
`17c6bd80de4d479babb7209bdbb1f358` measured peak wrist steps of 57.37
and 55.56 mm with Steady Arms on, and 52.97 and 52.59 mm with it off,
in the two directions respectively. The published RC78 controls for
those four inputs measured 59.08, 59.04, 57.01 and 57.28 mm. The
opposite-direction RC78 controls were taken in session
`3a07d34be6eb41fc95a479d5934273b6`. The retest cleared the wrapped thumb
in all four takes. The first forward-left draw with Steady Arms on
still had 0.57 mm of fingertip overlap. The next change opens the
fingers slightly more when the native wrist is low on departure.
[Directional controls and trial](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/digit-thumb-live/comparison.json)

Session `4c5b9e3823084bd883c219d2cf5f5869` ran the updated DLL with
SHA-256 `a6ebfc3740f8d47bc66e90bf612e48af065c7db6f4793e61a3aff5ae5ac47bf1`.
The same four moving chambered reloads at 120 FPS had zero foregrip
crossings in 44 resolved glove-palette samples. The smallest sampled
clearance was 1.20 mm. The first Steady Arms on wrist steps were 17.24
and 10.34 mm. The largest steps in the first 270 ms across the four
takes were 54.97, 54.40, 54.37 and 59.08 mm. The latter was 1.79 mm
above its opposite-direction RC78 control. All four reloads finished
at 31 rounds with one spare spent. The sampled settled wrists and
elbows stayed within 0.20 mm of their starting positions in receiver
space. The final offset passed the C replay on eleven previously
captured 30 and 120 FPS takes. This concludes the live verification
of the chambered diagonal hold and release at 120 FPS.
[Measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/digit-final-live/comparison.json) ·
[Rendered glove clearance](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/digit-final-live/palette-clearance.json) ·
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/digit-final-live/liberator-hold-and-reload.mp4)

### Raise and release shoulder aim during a moving reload

Riggs’ Room sessions `abb560a33076442ca596975b9599366a` and
`e1e0ac9ea0c7442299f95661936277ac` compared published RC78 with the finger-release
trial at 120 FPS. Both Steady Arms settings ran a chambered reload
starting at the hip and entering shoulder aim, a chambered reload
starting in shoulder aim and releasing it, and an empty reload from
the hip. The pose trace verified that the character was moving for
at least 300 mm over the sampled pre-reload interval. The game’s aim
mode changed about 340 ms into the raise and about 410 ms into the
release. All takes consumed one spare magazine and finished with
31 rounds for a chambered reload or 30 for an empty one.

When raising aim, the opening overlap fell from 13.73 to 0.36 mm
with Steady Arms on, and from 12.46 to 6.99 mm with it off. The
empty reloads had one shallow intersection between triangles with
Steady Arms on and zero with it off. Both empty reloads returned
the support wrist about 100 ms before the reload flag cleared.
The reloads that started already aimed held about 12–14 mm of
opening overlap. The code skipped the chambered clearance path
when aim was held as the hand began to release.
[Input and pose measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/aim-and-empty-release-r2/comparison.json) ·
[Empty reload video](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/aim-and-empty-release-r2/liberator-off-empty-release-comparison.mp4)

The next revision allows the chambered clearance path when the reload
starts in shoulder aim. It adds a little wrist travel around the
handle when the native wrist rises before moving back toward the
magazine. The thumb joints keep their existing pose. The compiled
C analysis found no foregrip triangle crossings during the opening
of the six freshly captured routes or the eleven prior hip-reload
routes when replayed with the revision. The focused test also catches
the earlier aimed-start exclusion.

The revised DLL (SHA-256 `80bba4d71091cc9844866b13f6f4f5fd77bd8518dd7fbe379dd9e99ef273888e`)
ran in Riggs’ Room session `164471570feb4585ae8f1b8539ae6b41`.
All four chambered cases at 120 FPS cleared the foregrip during
the opening reach, with 32 samples across both aim changes and
both Steady Arms settings. The reported wrist steps across the aim
changes were comparable to RC78. A separate contact remained during
the return after Aim was released with Steady Arms on. The index
finger crossed the handle by up to 3.99 mm about 67 ms before the
reload ended. The middle finger also crossed in later draws. The
palm and thumb had clearance during that contact. The support wrist
settled on the fitted grip about 76 ms after the reload ended.
The corresponding RC78 take had a 0.28 mm overlap on the return.
The existing fingertip clearance solver reduced some of the overlap
in replay, but all nine crossing draws retained at least one
intersecting triangle. Opening the index and middle finger joints
by four degrees cleared the worn glove in those captured draws.
A return correction still needs a smooth blend and an in-game
comparison with matched aim timing.
[Paired pose measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/aimed-start-clearance-live/comparison.json) ·
[Opening video](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/aimed-start-clearance-live/liberator-on-exit-aim-release-comparison.mp4) ·
[Return video](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/aimed-start-clearance-live/liberator-on-exit-aim-return-comparison.mp4)

### Keep the seated grasp and clear the return from the magazine

The regular rig uses the seated foregrip pose during ordinary carry
and aim. During the Liberator's guided return from the magazine, the
middle and index fingers open by up to four degrees at each joint.
The adjustment follows wrist position relative to the fitting and
ends before the hand seats. A regression fixture checks the two
fingers during the approach and all five fingers at the settled
grip. The fixture fails against the previous source.

Riggs’ Room run `3f77aacf75184d25ae15d615664fa190` tested the DLL with
SHA-256 `cd89d4eae465d3216627f0a8d7fa7c3de6766e0e6eb1d36efeaf892e785a72cc`.
The fitted Liberator ran four chambered reloads at 120 FPS, covering
both forward diagonals with Steady Arms on and off. Aim was released
410–416 ms into the reload. The rendered support wrist stayed within
0.15 mm of its median grip-relative position during the sampled
diagonal approach and after the grip settled. Post-reload fingertip
joint drift stayed within 0.17 mm. Each reload chambered a round and
spent one reserve magazine.

The return showed no crossings in all four takes. The matched
Steady Arms on take on the previous trial had nine crossing draws.
In the new takes, the return seated 75–83 ms after the reload flag
cleared. The two Steady Arms on opening reaches each had one draw
with a foregrip triangle intersection while the sampled glove
vertices stayed outside the handle.
[Pose measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-only-live/comparison.json) ·
[Held poses and recorded glove replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-only-live/hold-and-return-replay.json) ·
[Game-speed return comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-only-live/liberator-on-exit-aim-return-comparison.mp4)

### Keep the seated curl until the hand lifts

Including the nearly seated draws showed the wrapped thumb crossing
the grip by up to 0.92 mm before the wrist moved, as well as a shallow
ring-finger intersection as the hand lifted. A further repeat caught
the index and middle fingers on the return despite the earlier
four-degree clearance. The opening now uses the fitted grasp while
the wrist is still seated. The ring finger uncurls slightly as the
hand leaves. On the return from the magazine, the two approaching
fingers open farther and close into the same seated grasp.

In Riggs’ Room run `9a93f217b60048168ea4836673bc362a`, DLL SHA-256
`6d2f358d3b866900c0eac71a4140989e5d075fa57c01fcb292a9b4de4eebc187`
completed six chambered reloads with the fitted Liberator at 120 FPS.
Both arm settings and both forward diagonals were covered. Five takes
released shoulder aim during the reload, including a repeat in the
direction that had caught on return. One raised aim during reload.
The 349 scored draws included the nearly seated opening, the release
and the return. No glove triangle crossed the foregrip. The wrist
seated 68–85 ms after reload and then stayed within 0.15 mm of its
median grip-relative position. The compiled C replay also cleared
the previous eleven hip-reload opening traces at 30 and 120 FPS.

At 30 FPS, session `9ac943c75f2d4c25882f3f0d29762610` repeated the
shoulder-aim release with each arm setting. Both returns cleared the
grip. With Steady Arms on, the first sampled wrist had already moved
14 mm from its seat, mostly sideways. The wrapped thumb crossed the
grip by up to 1.40 mm on that draw. The Steady Arms off take cleared
the grip throughout. Moving the affected captured wrist 3 mm toward
the magazine cleared the glove in replay without changing the thumb
joints.
[Pose comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/seated-release-margin/comparison.json) ·
[Seated finger measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/seated-release-margin/seated-release-poses.json) ·
[Opening video](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/seated-release-margin/liberator-off-exit-aim-release-comparison.mp4) ·
[Return video](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/seated-release-margin/liberator-on-exit-aim-return-comparison.mp4)

### Clear the shallow sideways release

The Liberator's guided wrist moves up to 3 mm toward the magazine
only during the shallow sideways part of the chambered release.
The compiled offset cleared the recorded 30 FPS thumb contact with
1.19 mm of mesh clearance in replay. It shifted the earlier 120 FPS
release samples by at most 0.09 mm and added no intersections.

DLL SHA-256 `cb319f9ff60f098a392d521cfc21e7b4a49490d3859e6b0ded0fcf1240df0af2`
ran at 30 FPS in session `b3037a20975b4d28896b6b775e8fdf03` and at
120 FPS in session `748251b9a3f8433d97f5c4ff5bc9160a`. The seven
chambered moving reloads included both Steady Arms settings, both
forward diagonals, and entering or leaving shoulder aim. The
rendered glove showed no foregrip crossings across 191 scored
draws. The wrist settled 84–101 ms after the reload flag cleared.

The empty hip control at 30 FPS showed a different opening sample.
The wrist was still seated within 0.08 mm of the fit, and the thumb
crossed the grip by up to 4.30 mm. The return cleared the grip and
was already seated 401 ms before reload ended.
[Pose measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/shallow-release-live/comparison.json) ·
[30 FPS comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/shallow-release-live/liberator-on-exit-aim-release-comparison.mp4)

### Keep the fitted grasp at the start of an empty reload

The opening now also uses the fitted grasp for a guided empty reload
while the wrist remains seated. The same regression fixture checks
empty and chambered reloads, including the first frame with wrist
travel. The empty case fails against the previous source.

DLL SHA-256 `fcada274f5d55c4531544f415bba6182b188c112de852d9d58dfd60d22dbcaa4`
ran the two forward diagonals at 30 FPS in
`817b2400507f4a65a82da2c6f808cca8` and at 120 FPS in
`1171aaf58c094880bb5993b4a3402a5c`. Both Steady Arms settings
completed one empty reload at each rate. All four opening reaches
cleared the grip in the sampled draws. The sustained fitted wrist
contact began 337–580 ms before the reload flag cleared. In the
30 FPS controls, the seated wrist drift after reload stayed within
0.11 mm. The observer refreshed the original magazine reference
before each take and captured both replacements at each frame rate.

Two 120 FPS later samples needed a phase check. At 343 ms before the
reload end with Steady Arms off, the first glove sample intersected
the grip. Later captures of the same draw cleared it and matched
the written wrist to 0.003 mm. At 244 ms after the reload with Steady
Arms on, the sole glove sample had a 0.22 mm palm overlap and its
wrist distance from the grip differed from the written pose by
1.34 mm. The final worn-glove pose on that draw remains unverified.
[Opening comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/empty-seated-release-live/liberator-off-empty-release-comparison.mp4) ·
[Pose measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/empty-seated-release-live/comparison.json) ·
[Later sample audit](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/empty-seated-release-live/late-empty-capture-audit.json)

### Check the fitted Adjudicator after a moving reload

The regular-rig candidate with DLL SHA-256
`fcada274f5d55c4531544f415bba6182b188c112de852d9d58dfd60d22dbcaa4`
also ran on the fitted Adjudicator at 120 FPS. Sessions
`32cc3ac815aa4a10bd7680e9af0032ef` and
`81bb4a67a36144c4a76b1d43daa56192` covered Steady Arms off and on.
Each verified a chambered reload after diagonal movement began.
The following arm capture included turns, short Aim taps and a
longer shoulder-aim release while moving. The support wrist stayed
within 0.126 mm of the fitted target across 2,916 written draws in
the two modes. The camera remained in native first person in all
2,720 view samples.

An earlier attempt to start the Steady Arms on reload did not
register in the game. The completed repeat starts from a fresh
session with a longer reload key press. Both verified reloads
chambered a round, loaded 31 rounds in total and spent one spare.
[In-game comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix-retry/adjudicator-aim-comparison.mp4) ·
[Arm and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix-retry/regular-rig-results.json)

### Check the Laser Cannon through firing and swaps

The same candidate ran the LAS-98 at 120 FPS in session
`e75c1cadb96842e8a2bb0da29d21b4c7`. Both Steady Arms settings
included diagonal movement, mouse turns, shoulder aim, firing,
and swaps back to the fitted Adjudicator. The beam is visible in
the recording. All 1,526 camera samples taken while the Laser
Cannon was equipped outside a swap were native first person.
The arm trace recorded 148 firing-input draws in each take,
and the camera helper reported no pose-transition refusals.

The observer also saw the native transition camera during the
weapon swaps. Those spans lasted about 0.44–0.54 seconds. The
recorded FOV did not jump during them. When equipping the Laser
Cannon with Steady Arms off, geometry briefly crossed the lens
before the normal weapon pose returned. An in-game visibility comparison suppressed the nine meshes of
the local Laser Cannon and removed the obstruction. Restoring
the meshes brought it back. The swap now masks their camera
passes only while first person holds the head camera through
the weapon transition. A 120 FPS run verified equip, firing and
return to the fitted rifle with both Steady Arms settings.
[Firing and swap comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-laser/laser-camera-comparison.mp4) ·
[Camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-laser/regular-rig-results.json) ·
[Equip frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-laser/laser-off-entry-grid.png)

The integrated regular-rig build repeated the Laser Cannon firing and
swap routes in session `7120d17c7cf54619a73e8ea2f6bf4057`. The field
of view held during firing. Returning from the Laser Cannon in the
Steady Arms on take moved the drawn eye 38.45 mm in one draw at the
handoff to the head camera. The head-clearance push accounted for the
step while the eye before clearance remained steady.

The standing hip handoff now uses the existing clearance ease when the
eye starts above and ahead of the head and the draw verifies body
coverage. The 120 FPS comparison in session
`10808305462649ed8b0f3eb48eed9270` measured the largest step
within 50 ms before and 150 ms after the handoff. With Steady Arms on,
it fell from 43.78 to 6.50 mm. With Steady Arms off, it fell from 36.99
to 6.81 mm. All four takes held the 90° field of view through the
handoff. The reviewed return frames show a clear view before the
fitted Adjudicator comes back up.
[Return swap measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-raised-swap-120/return-swap-results.json) ·
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-raised-swap-120/laser-return-swap-comparison.mp4)

At 120 FPS in Riggs’ Room, returning from the Laser Cannon to the
fitted Adjudicator while crouched produced first-draw eye steps of
28.91 mm with Steady Arms on and 38.19 mm with it off. The setter's
eye held within 0.1 mm before the head-clearance push. The crouched
head was about 1.08 m above the body root. The held eye was about
0.18 m above the head and 0.06–0.07 m ahead along the view.

The draw now eases the clearance when a crouched eye starts above
and ahead of the head. It still requires the draw to verify armor
coverage. A follow-up with a 21 mm push exposed the old 25 mm
trigger, so a hip handoff can now ease pushes of at least 15 mm.
The fixture covers the measured 21 and 39 mm crouched pushes,
including the armor-coverage and feature-switch checks.

Session `f0be057751ad43fdb6e0810bf2b3bb70` repeated the crouched
returns at 120 FPS with the body turned about 29° from the view.
It used the same DLL and toggled clearance easing for each pair.
The largest steps around the handoff fell from 34.11 to 5.02 mm
with Steady Arms on and from 37.79 to 3.92 mm with it off. The
eased draws handled setter pushes of 32.32 and 23.26 mm. The
full returns peaked at 11.39 and 10.33 mm with easing enabled.
All four takes held the 90° field of view.
[Game-speed crouched return comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-matched-120/laser-crouch-before-after.mp4) ·
[Crouched handoff measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-matched-120/crouch-comparison.json)

The integrated build repeated the prone routes during session
`4e2d8edc2f2c43bfbef5f8b6dde231cb`. The largest eye steps at the
start of the return were 10.43 and 9.94 mm with Steady Arms on
and off. The full returns peaked at 13.66 and 14.02 mm. While
holding shoulder aim and firing from either low stance, the largest
step was 0.98 mm and the field of view held at 90°.
[Low-stance view measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-hip-clearance-120/laser-low-stance-results.json)

Riggs’ Room session `32b617fdb1cd4d38b332a93a736dd837` repeated the
crouched returns at the 30 FPS harness cap. With Steady Arms on,
clearance pushes of 31.99 and 31.47 mm produced peak handoff steps
of 31.90 mm with easing off and 15.68 mm with easing on. The first
eased draw stepped 0.10 mm. With Steady Arms off, the control's
push was 9.89 mm, below the easing trigger. The eased take spread
a 20.70 mm push over several draws and peaked at 10.85 mm.
The field of view held at 90° throughout all four returns.

Later in the returns, the held eye moved 156–174 mm toward the
incoming weapon. The full drawn path peaked at 47.88–52.72 mm per
draw. The live held-eye trajectory matched the ordinary glide
replayed at the measured draw intervals within 0.11 mm. A separate
replay using 9 m/s² reduced the predicted held-eye peak from
49.14–52.59 mm to 39.37–43.30 mm and reached the recorded target
50–60 ms before the last held sample. That replay covered the
held offset.
[30 FPS return footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-matched-30-retry/laser-crouch-before-after.mp4) ·
[Draw and setter measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-matched-30-retry/crouch-30fps-cadence.json) ·
[Slower glide replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-matched-30-retry/held-swap-slower-replay.json)

The crouched hip swap now starts short held-eye glides at 9 m/s²
within the existing 250 ms limit. The 30 FPS comparison in session
`2be3b133e162456c907678bfafef5d95` toggled the rate in the same DLL.
Measured draw steps during the glide fell from 44.96 to 36.22 mm
with Steady Arms on and from 38.94 to 31.59 mm with it off. Both
slower takes settled within 1 mm of the final held offset, 67 and
101 ms before the incoming rig took over. Replaying both rates at
each take's actual distance and timing matched the active rate to
the live held offsets within 0.12 mm.

The full returns still reached 48.54 and 50.00 mm per draw, about
70 ms after the incoming rig took over. The field of view held
at 90° in all four takes.
[30 FPS glide comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-slower-glide-30/laser-crouch-glide-comparison.mp4) ·
[Glide and rig timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-slower-glide-30/held-glide-results.json) ·
[Same-travel replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-slower-glide-30/same-travel-glide-replay.json)

The later step came from the rig moving between the camera setter
and the draw. Across the four recorded returns, the rig's advance
accounted for the difference between the eye requested by the setter
and the eye drawn on screen within 0.09 mm. For a crouched hip swap
the primary draw now preserves the setter's eye and any body
translation for the first 100 ms of the rig attachment, then fades
the correction out by 215 ms. Each draw restores the engine pose.

Session `9190ed69a1f64edda298e90ac7d59e09` compared the change in
the same DLL at 30 FPS. On the Laser Cannon to fitted Adjudicator
return, the largest step after attachment fell from 51.21 to
32.19 mm with Steady Arms on and from 50.42 to 32.20 mm with it
off. The whole returns peaked at 33.56 and 32.20 mm with the
correction. The FOV held at 90° and every temporary draw write
restored successfully.
[30 FPS rig attachment comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-rig-attach-30/laser-crouch-rig-attach-comparison.mp4) ·
[Draw step measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-rig-attach-30/rig-attach-results.json)

The same comparison repeated at the 120 FPS cap in session
`9f0efcb4c5914bac8218064c45f00e90`. Median draw intervals were
8.35–8.47 ms. Over the first 215 ms after attachment, the peak
fell from 10.68 to 9.29 mm with Steady Arms on and from 9.35 to
9.04 mm with it off. Shoulder fire moved the eye by at most
0.55 mm per draw across the four takes. FOV held at 90° and each
temporary camera position was restored.
[120 FPS draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-rig-attach-120/rig-attach-results.json)

At 30 FPS, the continuity curve still advanced about 32 mm on
the draw where the incoming rig re-seated. Slowing the whole
curve in a replay reduced that peak and increased the largest
change between consecutive camera steps. The draw now damps
the rebased position at intervals of 26–50 ms, with an additional
offset capped at 25 mm and faded out by the end of the existing
215 ms window.

Session `0206a58dad834d7cb5b26b50139914c5` compared damping on and
off in the same DLL. The peak after attachment fell from 30.94 to
23.88 mm with Steady Arms on and from 32.54 to 23.55 mm with it
off. The largest change between consecutive camera steps fell
from 20.70 to 11.17 mm and from 24.07 to 11.53 mm respectively.
The earlier held glide still accounts for the largest steps in
the whole return, at 32.68 and 35.48 mm. FOV held at 90° in all
four takes. The camera helper test also exercised damping at
33.3 ms and confirmed the ordinary rebase at 8.3 ms.
[30 FPS damping comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-attach-damping-30/laser-crouch-damping-comparison.mp4) ·
[Camera step measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-attach-damping-30/damping-results.json)

During a continuous forward-right crouch walk, the first attached
draw moved 132.55–133.28 mm while the body advanced about 67.6 mm
per draw. The game applied two body updates between adjacent draws.
The handoff now uses the previous displayed pace for crouched hip
swaps through a 42 ms draw interval, then releases the offset over
four recent draws. The rebase also carries a body translation when
it matches the stride sampled by the setter.

The matched 30 FPS route in Riggs’ Room, recorded in sessions
`0770039d62e84f279b1b3a69326815d7` and
`13bffe95440f4c3eb9223986f6b927c8`, reduced the first attached
step to 65.47 mm with Steady Arms on and 66.56 mm with it off.
The peaks later in the handoff were 87.34 and 88.15 mm. The largest
changes between consecutive steps after the native setter took
over fell from 87.65 to 14.75 mm and from 90.29 to 15.27 mm.
The Adjudicator's support wrist reached five consecutive draws
within 3 mm of the fitted grip target at about 233 ms in both
builds. FOV stayed at 90° and every temporary draw write restored.
[30 FPS diagonal swap comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-paced-diagonal-30/laser-crouch-paced-diagonal-comparison.mp4) ·
[Control measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-diagonal-30/diagonal-results.json) ·
[Paced draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-crouch-paced-diagonal-30/diagonal-results.json)


### Preserve the seated grip through the empty Liberator handoff

Four 120 FPS reloads kept one forward and one strafe input held
through reload completion in Riggs’ Room. Both directions were
tested with Steady Arms on and off. In three takes, the ordinary
support solve was still up to 2.04 mm short of the grip when the
guided return stopped. Matching the worn-glove palette to the
completed draw showed one momentary intersection in each take.

The handoff now waits until the ordinary solve is within 0.25 mm
and 0.3 degrees of the seated pose. A regression fixture reproduces
the 2.04 mm drop with the earlier code. The revised build repeated
all four reloads. Across 860 matched opening, return and settled
draws, no glove triangle crossed the grip. The settled wrist stayed
within 0.20 mm of the fitted pose. Each reload loaded 30 rounds
and spent one spare magazine.

### Keep the hold on the grip through movement

During a settled hold, the wrist and fingers keep their pose in the
grip’s frame. The weapon can still move with the view, and a moving
contact like the Punisher’s pump carries the hand with it. Reload and
other reaches can release the hold and take the hand back.

In the fitted Adjudicator’s 120 FPS diagonal carry, both wrists stayed
within 0.24 mm of their opening positions relative to the rifle in
both Steady Arms settings. The support elbow moved 6.42 mm with Steady
Arms off and 0.14 mm with it on over the moving hip segment. Separate
chambered reloads in both settings consumed one spare magazine and
returned the support wrist within 0.09 mm of its fitted target.
[Holding comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/hold-action-rc78/adjudicator-holding.mp4) ·
[Reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/hold-action-rc78-retry/hold-action-results.json)

The integrated candidate at `6f94314` ran six fitted Punisher takes at
120 FPS in Riggs’ Room session `547d82bc76ee447c8ae1dc9f69bbf789`.
Each Steady Arms setting covered a shot while releasing shoulder aim
and two strafing reloads that began on opposite sides of the pump event.
The support wrist stayed within 0.13 mm of its moving grip target
before the reload. All six first shell positions matched the receiver’s
port within 0.13 mm, 2.49–3.94 ms after the pump event. The shell
centers started just behind the camera plane in this placement. Three
centers later entered the camera frame, 66–236 ms after their first
submission. The other centers stayed outside the frame while their
trajectories could be tracked. The mount and particle measurements
locate the shell center, and the recording shows the arm action.
[Moving pump and reload comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-punisher-measured/punisher-moving-pump-and-reload.mp4) ·
[Port and pose measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-punisher-measured/punisher-aim-casing-score.json) ·
[Shell projections](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-punisher-measured/pump-viewport.json)

The casing check now keeps the first-draw port measurement when the
earlier sampling window has no usable sample. Replaying the same
Punisher traces recovered current-port measurements for three shells
with that sampling gap. All six measurements were at most 0.125 mm
from the verified port on the first draw.
[Rechecked port measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-punisher-measured/verified-current-port-with-short-sampling.json)

The integrated `ff6c0a2` build repeated those three Punisher routes
with forward and lateral movement at 60 FPS. Riggs’ Room session
`36360868c21e4337b972ef10be0d64d8` captured six emissions. Each
first submission was within 0.312 mm of the current port and
12.78–23.39 mm from the previous port. The render submissions followed
pump emission by 2.78–4.32 ms. Travel of at least 1 mm first appeared
15.50–17.40 ms after submission. The shell centers started behind
the camera plane and stayed outside the frame while their trajectories
could be tracked from this placement.

The support wrist was within 0.115 mm of its moving grip before the
reload. In the four overlapping reloads, the first draw after
the reload flag cleared put it 22–26 mm from the fitted target. The
wrist then moved 167–196 mm away and took about 618 ms to settle back
on the grip. At the farthest point, the game's uncorrected wrist was
64–67 mm from the same fitted target. The drawn wrist and the ordinary
solver's result matched within 0.10 mm there, and the grip target moved
less than 8 mm relative to the grip node. The detour occurred in both
Steady Arms settings.
[Shell timing and port measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-diagonal-60/punisher-aim-casing-score.json) ·
[Regrip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-diagonal-60/punisher-return-source-review.json) ·
[Game-speed diagonal reloads](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-diagonal-60/punisher-diagonal-reload.mp4)

The fitted Punisher now continues the reach from the previously drawn
arm in the pump grip's frame when the reload flag clears. The return
finishes at the seated grip pose. In session
`4166ac6146a64f2cab19418fa9ced6c1` at 60 FPS, the first return draw
had the largest wrist gap in all four moving reloads, 154–188 mm.
The wrist entered a sustained hold within 1 mm in 250–317 ms, down
from 617–618 ms, and finished within 0.05 mm. Before the reload, the
held wrist stayed within 0.12 mm of the grip. All six shell positions
started within 0.27 mm of the current port. The first draw followed
the pump event within 4.4 ms. Both Steady Arms settings were tested.
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-regrip-60/punisher-regrip-comparison.mp4) ·
[Regrip and shell comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-regrip-60/punisher-regrip-comparison.json)

Session `864d60fa3e3742b4b178cd0c618fc441` loaded the same DLL at
120 FPS and held both movement inputs past the regrip. Both Steady
Arms settings ran forward-left and forward-right reloads. At first
sustained contact, forward speed was 2.37–2.55 m/s and lateral speed
was 2.48–2.67 m/s. The hand moved toward the grip on each return draw
until it seated within 1 mm after 251–278 ms. The settled wrist was
within 0.07 mm. All six shell positions began within 0.13 mm of the
current port, with the first draw within 3.65 ms of the pump event.
[Continuous movement regrips](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-regrip-moving-120/punisher-regrip-moving-120.mp4) ·
[Contact and shell measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/punisher-regrip-moving-120/moving-regrip-results.json)

The `ff6c0a2` build ran four fitted Liberator bursts at 120 FPS in
session `f8008d0b900e4488b6ce533c99724712`. Each burst moved forward while
reversing strafe and turning. Both directions ran with Steady Arms on
and off. All 40 first casing submissions matched the current port to
the reporting precision. The previous port was 9.38–31.29 mm away.
Submissions followed the emission event by 0.96–2.01 ms.

For one shot, the receiver palette advanced twice while the observer
reported the same draw number. The first submitted casing and the
settled port sampled at that draw occupied the same point. The later
palette arrived 8.88 ms after the first submission and its position
belongs to subsequent motion.
[Burst and movement measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-casing-current-120-final/diagonal-casing-motion.json) ·
[Slow-motion strafe reversals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-casing-current-120-final/diagonal-casing-reversal.mp4)

Riggs’ Room session `7bc3157faf5a47ed9514e7aac1b53854` extended the
120 FPS burst check to the fitted SG-225 Breaker. The regular rig
held a 90° field of view through four bursts, with both strafe
reversals and Steady Arms settings covered. Forward motion continued
through every shot. All 24 first submissions matched the receiver’s
current port to the reporting precision. The previous port was
8.74–31.52 mm away, and the first draw followed emission by
1.22–2.27 ms.

Every shell center started below the frame in this placement. The
centers entered the frame 6.94–16.63 ms after the first submission.
The game-speed recording shows shells crossing the right edge of
the view during all four bursts.
[Game-speed Breaker bursts](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/breaker-current-port-120-retry/breaker-strafe-reversals.mp4) ·
[Port, timing and motion measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/breaker-current-port-120-retry/diagonal-casing-motion.json)

The same fitted Breaker ran four 120 FPS diagonal reloads in session
`203ae81fd73547d6b6d4c06f1853a100`. Both chamber conditions covered
hip and shoulder aim, with one take in each Steady Arms setting.
Both movement inputs stayed held through the reload and return.
Each reload spent one spare and finished with 17 rounds after
a partial reload or 16 rounds from empty.

The support wrist entered a sustained hold within 1 mm of its
receiver-relative carry pose 75–92 ms after the reload flag cleared.
It stayed within 0.13 mm until the next aim transition. Across the
observed shoulder entries and exits, the wrist moved at most
0.15 mm relative to the receiver between draws. The first-person
camera stayed active. The two empty takes moved the receiver 33.25
and 33.34 mm in the reload's final handoff draw. The receiver had
already moved the same amount before the mod wrote the pose.
[Game-speed reload and aim captures](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/breaker-moving-reload-120/breaker-reload-comparison.mp4) ·
[Reload and wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/breaker-moving-reload-120/breaker-reload-summary.json)

### Smooth the fitted Liberator’s empty reload at 30 FPS

Two published RC78 controls and four integrated candidate takes held
both diagonal movement inputs until the reload ended in Riggs’ Room.
RC78 had four matched draws where the glove crossed the vertical grip
on departure. The candidate had zero crossings across 212 matched
opening, return and settled draws. After the regrip, its wrist stayed
within 0.24 mm of the fitted pose. The candidate’s Steady Arms off
takes still showed 176–183 mm of wrist travel in one draw
about 100 ms after the reload began.

The next revision advances part of that reach after the wrist clears
the grip. The offset follows the displayed wrist in the grip’s frame
and fades before magazine contact. It applies to the wrapped hold on
the fitted AR-23 when the reload starts empty and Steady Arms is off.
The existing pose drives wrist rotation and finger movement. The
focused test checks that the early wrist advances and the later
reach returns to its usual position.
[30 FPS baseline and initial candidate measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-30fps/full-diagonal-rc78-30-candidate-30.json) ·
[Recorded-pose replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-30fps/release-lead-replay.json)

Riggs’ Room session `ea6d87fe256e47d3bc9a10c0ba28ffa2` loaded the revised
DLL with SHA-256 `af25648c96cb3777f118d15b460c593ee08ad039ae635b03c6a3ff6f13279056`.
With Steady Arms off at 30 FPS, the largest wrist step in the first
270 ms fell from 176.39 to 140.74 mm on the forward-right route and
from 182.94 to 146.67 mm on the forward-left route. The Steady Arms on
control measured 128.11 mm, compared with 128.12 mm before the change.
The arm and magazine palettes confirmed contact at the start of old
magazine movement and on the first draw where the replacement projected
inside the camera frame. The three reloads finished with 30 rounds and
one spare magazine spent each. Across 160 matched opening, return and
settled draws the glove cleared the grip. The seated wrist stayed
within 0.15 mm of the fitted pose.
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-release-lead/liberator-empty-diagonal-comparison.mp4) ·
[Wrist and grip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-release-lead/full-diagonal-candidate-30.json) ·
[Magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-release-lead/magazine-contact-results.json)


Riggs’ Room session `e0a694eecfeb45e5b5fe41cea6143b3f` loaded the
same DLL at 120 FPS. Both diagonals ran with Steady Arms on and off.
With Steady Arms off, the largest wrist step in the first 270 ms fell
from 62.05 to 52.95 mm moving forward-right and 55.31 to 52.58 mm
moving forward-left. With it on, the peaks stayed within 0.90 mm of the
previous candidate. The glove cleared the grip in all 860 matched
opening, return and settled draws. The settled wrist stayed within
0.16 mm of its fitted pose.

The glove touched the old magazine on the first measured draw of
magazine travel and the new magazine on the first draw where the new
magazine projected inside the camera frame in all four takes. Each
reload finished with 30 rounds and spent one spare.
[120 FPS measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-release-lead-120/full-diagonal-candidate-120.json) ·
[Magazine measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-release-lead-120/magazine-contact-results.json) ·
[Game-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-liberator-release-lead-120/liberator-empty-diagonal-comparison.mp4)

The integrated regular-rig build also repeated two fitted Liberator
diagonal empty reloads at 120 FPS. The glove cleared the foregrip in
all 429 matched opening, return and settled draws. Both reloads kept
contact as the old magazine moved and reached the replacement on its
first visible draw. In the moving shoulder-aim releases after those
reloads, the support wrist stayed within 0.062 mm of the grip in each
Steady Arms mode, and the native first-person camera held through both
releases.
[Diagonals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-integration-120/full-diagonal-candidate-120.json) ·
[Shoulder release](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-integration-120/rig-integration-camera.json) ·
[Magazine contact](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-integration-120/magazine-contact-results.json)

### Pace the fitted Liberator’s chambered reload reach at 30 FPS

Four tactical reloads in Riggs’ Room held forward and strafe
through the action. The direction and Steady Arms setting were
varied independently. In the control, the fitted release produced
161–178 mm wrist steps before the hand reached the old magazine.
The later 303 mm step appeared at the native arm entry and the
written arm on the same draw as the replacement magazine entered
the view, already in contact with the glove.

The early correction caps the largest free-reach step on 26–45 ms
draws, after the hand clears the handle and before magazine contact.
Paired runs in sessions `7a739e3340f54058a37639eaeaca9915` and
`5ef962ab15e745a9921b4230eaa4817f` reduced the opening peaks to
140–145 mm. Initial contact, removal, and the first visible
replacement each stayed within 2 ms of the control. The glove
cleared the handle over 137 matched opening, return and settled
draws. The first of five continuous draws within 10 mm of the
carry offset arrived 132–134 ms after the last reload draw.
[Game-speed footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/paced-liberator-tactical-diagonal-30/liberator-paced-tactical-comparison.mp4) ·
[Paired reach and contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/paced-liberator-tactical-diagonal-30/before-after-tactical.json)

### Change shoulder aim as the replacement magazine appears

The fitted Liberator repeated six chambered reloads at 30 FPS
with diagonal movement already held. Session
`2d781eb195bd456a8ee84a067bb40a6f` covered raising and releasing
shoulder aim in both Steady Arms settings. The game changed aim
mode 669–702 ms into those reloads. In session
`154244d11d9d49cbbcde8fdb77ccc352`, Steady Arms was on and both
aim changes landed on the first visible replacement-magazine
draw, at 767 and 769 ms.

The glove touched the replacement on its first visible draw and
all matched insertion draws through seating at 900–902 ms. One
insertion draw lacked a matched pose sample. The first five-draw
regrip began 133–135 ms after the final reload draw, and FOV
stayed at 90° around all six aim changes. Two early glove samples
crossed the foregrip before the aim change. The deepest sampled
vertex was 0.008 mm inside.

The strict pose match skipped the first old-magazine movement in
both Steady Arms on release takes. The removal samples with a
wrist match within 2.2 mm showed contact on that draw. The next
strictly matched sample was already on the magazine's way out.
[Both arm settings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-magazine-aim-edge-30/liberator-magazine-aim-comparison.mp4) ·
[Aim change on pickup](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-magazine-aim-pickup-30/liberator-magazine-aim-pickup-comparison.mp4) ·
[Aim and regrip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-magazine-aim-edge-30/magazine-aim-edge-results.json) ·
[Matched pickup measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-magazine-aim-pickup-30/magazine-aim-edge-results.json)

### Interrupt a standing diagonal reload with a weapon swap

Riggs’ Room sessions `5e321e8e7e294f71af0cda4a4584916b` and
`c607c99cb53b47468bf0d0867d8d8a1f` compared the preceding build and
the stride correction at 30 FPS. The player swapped to the sidearm
with the fitted Liberator’s magazine out, returned with one chambered
round, resumed reload and fired. Each completed reload filled to 31
rounds, spent one spare and left 30 rounds after the shot. On the paced
build the support wrist regripped within 98–102 ms of the last reload
draw and was within 0.025 mm of its fitted offset at the shot.

The camera evaluated a further 123 mm body step after a setter during
the moving swap. The draw handoff now accepts the larger step when it
matches the most recent body stride and the two draw intervals are
between 26 and 42 ms. It paces the first attached draw from the last
displayed speed and releases the offset over the next four intervals.
The fixture also exercises a sideways mismatch at the same cadence.

| Swap | Steady Arms | Previous peak | Paced peak |
| --- | --- | ---: | ---: |
| Back to Liberator, right strafe | Off | 207.24 mm | 155.94 mm |
| Back to Liberator, left strafe | On | 192.81 mm | 150.98 mm |
| Into sidearm, left strafe | On | 263.73 mm | 212.39 mm |

FOV stayed at 90° in both takes. The candidate’s right strafe stayed on
the head camera while holding the sidearm, so it only measures the
Liberator attachment. The sidearm still showed a larger step after the
brief correction ended in the left strafe. The candidate completed both
captures before the test’s final weapon reset check failed. The harness
quit cleanly and restored RC78 on a fresh launch.
[Game-speed footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-interruption-paced.YQASal/liberator-interruption-30-fps-comparison.mp4) ·
[Previous build measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-interruption-baseline.6JlBtx/interruption-results.json) ·
[Paced build measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-interruption-paced.YQASal/interruption-results.json)

Session `51a8c55074d2472984608797e73ada31` repeated the diagonal
interruption with 430 ms more time on the sidearm. The diagnostic
build recorded the draw decision with the same camera math. Native
view entered on both weapons in both directions. The sidearm peaks
were 155.51 mm going right with Steady Arms off and 151.85 mm going
left with it on. The corresponding returns to the Liberator peaked
at 154.93 and 159.23 mm. The position correction ran through the
expected fade on all four attachments. The fitted support wrist
returned to its grip 100–101 ms after the resumed reload ended,
and both shots fired. The restored Adjudicator kept its original ammo.
[Both weapon attachments at game speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-follow.F5ODYG/standing-attachments-30-fps.mp4) ·
[Longer-hold measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-follow.F5ODYG/interruption-results.json)

Session `b0d8be147b694810b331978369e093c8` repeated the original
quicker swap. In both takes where the sidearm reached the native
camera, control mask `2` returned at 65–67 ms into the draw
correction. The camera, weapon and lock were still current. Blocking
the follow on this frame dropped the rest of the offset and produced
a 213–219 mm step. The follow now accepts this swap flag for the
same incoming weapon during an active long-stride correction. It
still verifies the fresh control and aim state, ownership, on-foot
state and camera pose before writing. The regression also checks a
different weapon and an unrelated action.
[Quick-swap measurements before the fix](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-quick-follow.GlrLEn/interruption-results.json)

In session `1a6431e525624cf1beb84ceb7ac3c824`, the patched diagnostic
build kept the correction through mask `2` on all three quick sidearm
attachments. Peak steps fell from 218.53 to 155.56 mm going right with
Steady Arms off and from 213.06 to 152.63 mm on the matched leftward
repeat with Steady Arms on. The additional leftward take peaked at
151.93 mm. Return steps stayed at 150–155 mm and FOV stayed at 90°.
Each reload consumed one spare and fired its follow-up shot. Regrip
began at 100–134 ms after reload, one draw later in the two matched
takes. The shot wrist remained within 0.08 mm of the fitted offset.
The earlier take that stayed on the head camera throughout the sidearm
interval remains a separate attachment-timing case. After all three
captures finished and the Adjudicator was restored, the diagnostic
session hit `helldivers2.exe+0x630132` while quitting. Sessions
`b1a511bee2c142e38f878c873286950b` and `76ecfb0a440c420a8f36a13c851e52b2`
recorded the same fault address, read address and top stack entries on
earlier builds.
[Quick-swap comparison at game speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-action-carry.EJ0zr4/quick-swap-camera-comparison.mp4) ·
[Quick-swap measurements with the fix](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-action-carry.EJ0zr4/interruption-results.json)

At the 120 FPS cap, session `c4e24c08224b42eeaac13483f8d91187`
ran the production build from `1159be0`. All three quick swaps
entered native view on both weapons and completed the resumed reload
and follow-up shot. The preceding strafe moved the eye 30–38 mm per
draw. The six handoffs peaked at 37–46 mm, at most 14.18 mm above
the preceding pace after accounting for draw interval. The support
wrist regripped 92–93 ms after the resumed reload ended. The session
quit cleanly and restored RC78 and the original preferences.

The rendered glove touched the old magazine as it began to move.
During the resumed reload, the replacement first projected into
the frame at 293–295 ms, 40.86–42.28 mm from the glove. The gap
reached 96.62–97.32 mm around 320 ms and closed at 352–354 ms.
During the preceding swap, the carry state cleared its seated
magazine sample. Returning with only a chambered round left no
magazine on the rifle to sample again before the next reload.
[120 FPS camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-120.ope2bD/stride-cadence-results.json) ·
[120 FPS magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-sidearm-120.ope2bD/magazine-contact-results.json)

The carry now retains the seated reference across the camera handoff.
It reuses that reference after an idle draw verifies the same world,
rig, receiver and grip, with no magazine attached and a round in the
chamber. A full carry reset clears the stored seat. The offline
fixture covers both standard and extended magazines, including the
empty chamber and reset cases.

Session `db8874f906bc4e3c849fdabd7b91d04f` repeated the three fitted
Liberator interruptions at 120 FPS. The replacement first projected
at 345 ms in all three takes and was already touching the glove.
Contact held on all 17 matched draws per take until the magazine was
within 12 mm of its seated position at 478–480 ms. The old magazine
still met the glove on its first measured removal draw. All three
reloads spent one spare and fired the follow-up. The support wrist
regripped after 71–92 ms. The session quit cleanly.
[Half-speed pickup comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-resumed-seat-120.JdVmgV/quick-reload-magazine-pickup-comparison.mp4) ·
[Resumed pickup measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-resumed-seat-120.JdVmgV/magazine-contact-results.json)

The exact same DLL ran three interrupted AR-23P Liberator Penetrator
reloads at 120 FPS in session `e581d290fec14a749e35226fc16b090b`.
The rifle had its 4× Combat Scope, Vertical Grip and 45-round extended
magazine. The old magazine touched the glove at the start of removal.
The replacement first projected at 395–404 ms after the resumed reload
started. It touched the glove on the first matched draw and on all
20–22 matched draws through reaching within 12 mm of the seat. Each
reload spent one spare, filled to 46 rounds and fired its follow-up.
Regrip began 40–43 ms after reload. The session quit cleanly.
[120 FPS Penetrator footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-resumed-seat-120.ExhZah/penetrator-interrupted-reload-120.mp4) ·
[Extended magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-resumed-seat-120.ExhZah/magazine-contact-results.json)

At 30 FPS, session `3d67ce23c3784e6aa45117b7aa7692d7` repeated
the fitted Penetrator reload while strafing in both directions.
The replacement touched the glove from its first matched projection
at 432–434 ms through all six matched draws approaching the seat.
Both reloads spent one spare and fired. Regrip began at 66–67 ms.

The Penetrator return still peaked at 255–259 mm on one draw in each
direction. Its displayed eye was 172.42–172.61 mm from the preceding
setter, above the 160 mm follow bound. The body advanced 122.6 mm
and the remaining camera shift was about 62 mm along the room’s
forward axis. The camera had applied the correction for the two
previous draws. The short rightward take stayed in the head camera
through its interval on the sidearm.
[30 FPS Penetrator footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-resumed-seat-30.MPJJ4J/penetrator-interrupted-reload-30.mp4) ·
[30 FPS magazine contact](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-resumed-seat-30.MPJJ4J/magazine-contact-results.json) ·
[30 FPS camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-resumed-seat-30.MPJJ4J/stride-cadence-results.json)

During the standing return, the draw now checks that the updated rig
evaluated the native setter's local camera position. It keeps the
measured body step in the rendered eye and eases in the remaining
rig shift as the temporary correction ends. The first live candidate
lowered the rightward peak to 151 mm. The leftward attempt exposed
a 341 mm peak when 43.963 ms and 21.098 ms head draws arrived back to
back and the correction failed to begin. The slow-stride check now
averages both intervals when the last one falls outside the slow-draw
range and the body repeats its measured step. The offline regression
reproduces the uneven draw timing.
[Uneven head-draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-follow-rebase-30.JQHuZt/rifle-return-intervals.json)

Session `e41db6b8135c4083899e4aa67ba45b9c` repeated the standing return
at 30 FPS. The peaks were 152.36 and 153.51 mm in two leftward takes
with Steady Arms on and 165.58 mm moving right with it off. The
preceding head steps were 121–129 mm. All three retests had regular
head-draw intervals of 33–34 ms. The first leftward take stayed in the
head camera while the sidearm was briefly selected, and the other two
entered its first-person view before switching back. The replacement
magazine touched the glove on all six matched draws per take, from its
first projection through approaching within 12 mm of its seat. Each
resumed reload filled to 46 rounds and fired the follow-up. The
candidate quit cleanly and the harness restored RC78.
[30 FPS before-and-after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-return-cadence-30.o3vHxH/penetrator-return-at-30-fps.mp4) ·
[Patched camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-return-cadence-30.o3vHxH/stride-cadence-results.json) ·
[Patched magazine contact](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-return-cadence-30.o3vHxH/magazine-contact-results.json)

The 120 FPS right strafe also exposed a shorter version of the
swap-flag camera step. The sidearm was already in native view and
the FOV stayed at 90°. The draw holds stopped as mask `2` returned.
The next draw stepped 55.17 mm against a preceding pace of 30.41 mm
per draw. The same-weapon follow now accepts the swap flag at both
draw cadences, with the existing lock, ownership and pose checks.
[Camera measurements before the faster-draw fix](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-resumed-seat-120.ExhZah/stride-cadence-results.json)

The matched 120 FPS takes in session `a07996bed49c47c88a6cc7071800935a`
lowered the sidearm peaks from 49.90 to 38.14 mm going left with
Steady Arms on and from 55.17 to 38.68 mm going right with it off.
Both kept applying the draw correction after the swap flag returned
and restored every temporary write. The rifle return peaked at
41–42 mm. The replacement magazine still touched the glove on the
first matched projection in both takes, and both reloads completed
and fired. The new camera fixture fails on the previous helper and
passes with the faster-draw change.
[Fast swap before and after measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-fast-swap-120.Yz1BM4/swap-action-draws.json) ·
[Patched 120 FPS Penetrator footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-fast-swap-120.Yz1BM4/penetrator-interrupted-reload-120.mp4)

### Release the standing swap offset at the walking pace

Session `9e124abb368948a7898dc798f539e891` brought the Penetrator
back from the sidearm at 60 FPS during three interrupted reloads.
The body advanced about 61 mm per draw and the return peaked at
94–96 mm. The draw correction was active on each peak. The camera
held 90° FOV, both weapons entered native view, and each reload
spent one spare and fired its follow-up.

The recorded eyes after draw restoration reproduced the active
camera curve within 0.02 mm across all three rifle returns. The
curve let out 56–62 mm of offset over about 67–71 ms. Replaying
the same raw eyes against a 110 ms release put the predicted peak
at 84–86 mm. The regular standing swap now sizes the release from
the offset and the preceding walking speed when the attachment
draw confirms another step in the same stride. It keeps the
existing four-interval minimum and limits the longer release to
125 ms. The camera fixture reproduces a 61 mm body step at 60 FPS
and checks how much of the offset is released per draw.
[60 FPS camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-return-rate-matrix.ikQBvI/60/stride-cadence-results.json) ·
[Replay of the release duration](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-return-rate-matrix.ikQBvI/60/pace-release-replay.json)

Session `0ab1345cd03f4a139a1cc59b25a76f6c` lowered the rifle return
from 95.61 to 82.73 mm going left with Steady Arms on and from
94.36 to 84.57 mm going right with it off. The body still advanced
61 mm per draw and each temporary camera position restored. The
replacement magazine touched the glove through all 11–12 matched
draws between first projection and reaching within 12 mm of its
seat. Each draw sequence reloaded to 46 rounds and fired.
[60 FPS comparison footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-pace-release.INSQEy/60/penetrator-return-at-60-fps.mp4) ·
[Patched camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-pace-release.INSQEy/60/stride-cadence-results.json) ·
[Magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-pace-release.INSQEy/60/magazine-contact-results.json)

The first attachment to the sidearm stepped 91.80 mm in the leftward
patched take. The preceding head draws took 20.724 and 12.313 ms,
and the body advanced 61.39 and 61.38 mm on them. The first attachment
still uses the last head interval to infer the pace. That accounts
for 91.82 mm on the attachment draw. Using the mean of the two
intervals on the recorded steps predicts 68.44 mm. The rightward
sidearm attachment peaked at 71.79 mm, down from 80.06 mm.
[First attachment timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-pace-release.INSQEy/60/sidearm-first-draw-timing.json)

At 120 FPS the same candidate ran in session
`49b27b4e7b964128a7eb2a1ef797522d`. The paired rifle-return peaks fell
from 45.58 to 41.57 mm going left and from 43.92 to 41.32 mm going
right. Both runs held 90° FOV and restored every temporary draw write.
The magazine touched the glove on all 20–22 matched insertion draws.
The support wrist returned to the foregrip 53 ms after the reload
going left and 41 ms going right, compared with 41 ms in both
paired control takes. Both shots fired with the support wrist
within 0.07 mm of its settled offset.
[120 FPS control measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-return-rate-matrix.ikQBvI/120/stride-cadence-results.json) ·
[120 FPS patched measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-pace-release.INSQEy/120/stride-cadence-results.json)

### Keep the first swap draw in step when the frame cadence varies

The rapid standing swap now checks whether the last two head draws
and the attachment carried matching body steps. When the two head
intervals differ by more than 35% of their mean and the attachment
interval is within 25% of that mean, it uses both head intervals to
estimate the pace. The correction keeps the measured translation and
the existing camera ownership and aim checks.

The camera fixture uses the observed 20.724 ms and 12.313 ms intervals
before the 17.991 ms attachment. The preceding build fails the first
draw and release checks with repeated 61 mm body steps. The corrected
build passes, and the acceleration control keeps its shorter single
interval because its earlier body step differs.

Session `01a061ef56bd468589862f6762e840d9` ran six interrupted
Penetrator reloads at 60 FPS, covering both diagonal directions with
Steady Arms on and off. Both weapons entered native view in every
take. The sidearm handoffs peaked at 70.99–75.79 mm and the rifle
returns at 82.29–85.86 mm. All six reloads reached 46 rounds and
fired their follow-up shots. The replacement magazine touched the
glove on all 11–12 matched insertion draws in each take. The live
handoffs stayed below the threshold for using both intervals, so
the fixture covers the earlier uneven timing.
[Live draw timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/sidearm-uneven-attachment.oPSsau/60/attachment-timing.json) ·
[Camera steps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/sidearm-uneven-attachment.oPSsau/60/stride-cadence-results.json) ·
[Game-speed reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/sidearm-uneven-attachment.oPSsau/sidearm-diagonal-reload-60-fps.mp4)

### Fitted Penetrator reloads and return from the scope

Riggs’ Room session `62a8084596434ebf8f2a1f2c1aa14d58` ran the integrated
Liberator build at 120 FPS on the regular rig. The AR-23P used the 4×
Combat Scope, standard Vertical Grip and 45-round extended magazine.
The two diagonal empty reloads spent one spare magazine each and
finished with 45 rounds. During the measured seated handoff the
support wrist moved at most 0.18 mm per draw and its glove cleared the
grip. The first visible insertion draw and the rest of the measured
insertion kept magazine contact in all four reloads.

The opening reach crossed the grip on eight sampled draws with Steady
Arms off and six with it on. An offline replay of the standard
Liberator’s departure correction cleared the grip in both captures.
Its largest measured wrist step increased from 52 to 62 mm with Steady
Arms off and from 48 to 52 mm with it on. The Penetrator’s opening
remains separate from the verified return.
[Return measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-penetrator-reload-retry/chambered-foregrip-review.json) ·
[Departure replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-penetrator-reload-retry/replay-standard-departure.json)

About 53 ms after each scoped test’s reload completed, the native aim
mode entered the scope and settled at 25.77°. The return to shoulder
aim dropped magnification 18.93% on its first draw after a chambered
reload and 21.38% after an empty reload. The support wrist stayed on
the grip during both scope exits. The field-of-view lock now starts
from the displayed scope lens and uses the magnification ease already
used for a scoped reload. The ordinary glide still drives a chosen aim
field of view and an unmagnified sight.

The paced build loaded DLL SHA-256
`9fdbc506301f011144367bf316112c9ff9516e9e0f80acd516ba4651f69ac2bb`
in room session `a2395635a2e9425db037f0898bb5da74`. On the matched
120 FPS repeats, the first-draw changes fell to 0.49% and 0.00%,
respectively. Later draw peaks were 14.11% and 13.89%. Both scopes
settled at 25.77° and the support wrist stayed within 0.56 mm of the
fitted pose on entry and 0.05 mm on return to shoulder aim. Both
test reloads kept median glove contact through the visible
replacement-magazine insertion and fired one scoped follow-up.
[Scope release comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-penetrator-paced-scope/penetrator-scope-release-comparison.mp4) ·
[Scope measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-penetrator-paced-scope/scope-handoff-review.json) ·
[Magazine measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-penetrator-paced-scope/penetrator-visible-magazine-seat.json)

### Penetrator empty reload cadence at 30 FPS

Riggs’ Room session `e7bc23e6fd0147c1a52726e7858b7d16` tested four
diagonal empty reloads with the fitted Penetrator. It covered hip and
shoulder aim with Steady Arms on and off. During the early reach about
67 ms into the reload, the wrist stepped 77–101 mm, compared with
105–113 mm on `53d234b`. The largest step anywhere in the measured
opening was 113.08 mm. The native wrist peaked at about 98 mm.

The fitted support wrist drifted at most 0.14 mm before reload and
stepped at most 0.10 mm on the first reload draw. That first draw was
measured at the joint. The submitted glove cleared the foregrip on
every later sampled opening draw and stayed at least 32.13 mm from
the old magazine during the correction. It touched the replacement on
the first draw where the magazine appeared in each take.
[Wrist and contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-reach-cadence/cadence-comparison.json) ·
[Game-speed shoulder-aim comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/penetrator-reach-cadence/penetrator-30-fps-aim-reload-comparison.mp4)

### Resume a diagonal reload on the fitted R-63 Diligence

Riggs’ Room session `c9b998f0b5dd4653b0cf8c7842804099` ran `7e89200`
at 120 FPS with the Vertical Grip, 4× Combat Scope and 25-round
extended magazine. Each diagonal direction ran uninterrupted and
with a sidearm swap, keeping the same Steady Arms setting for its
pair. The interrupted takes returned to the rifle with one round
chambered and the old magazine out. All four reloads reached 26
rounds, consumed a spare and fired the follow-up shot.

The replacement magazine touched the glove when it first appeared
in each take. The largest separation over the 35–37 matched draws
through approaching within 12 mm of its seat was 0.89–1.15 mm on
the uninterrupted reloads and 0.59–1.48 mm on the resumed reloads.
The wrist drifted at most 0.10 mm relative to the fitted grip in
the 120 ms before reload.

Measured from the end of the reload flag, the support wrist had
settled back on the grip at 217–218 ms in the uninterrupted takes
and 354–369 ms in the resumed takes. The flag cleared closer to
magazine seating on the resumed action. Measured from the draw
where the magazine reached within 12 mm of its seat, the return to
the grip was 428 ms uninterrupted and 413–420 ms after a swap. The
sidearm attachments peaked at 34.63–40.57 mm and the rifle returns
at 36.70–37.08 mm. The rifle and sidearm stayed at 90° FOV
during these hip handoffs.
[Matched insertion footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/diligence-interrupted-retest.Bf2WmE/diligence-reload-comparison.mp4) ·
[Sidearm swap through the follow-up shot](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/diligence-interrupted-retest.Bf2WmE/diligence-sidearm-resumed-reload.mp4) ·
[Insertion and grip timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/diligence-interrupted-retest.Bf2WmE/diligence-reload-comparison.json) ·
[Movement and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/diligence-interrupted-retest.Bf2WmE/stride-cadence-results.json)

### Recover the fitted Eruptor support grip after a sidearm swap

Session `7c0e89d6878c40cca469b33a64cd8792` tested the fitted R-36
Eruptor at 120 FPS. The trigger hand changed the magazine and the
support palm stayed within 0.19 mm of its settled grip through both
uninterrupted diagonal reloads. Each interrupted take switched to
the sidearm with the old magazine out and a round chambered. After
returning to the rifle, the support palm stayed about 245 mm from
the grip for the 353–392 ms before reload resumed. It remained more
than 5 mm away on all 167–168 sampled resumed-reload draws.

During the raise, the reach solver limited the shoulder to one
draw’s travel. It then refused the grip from that intermediate
position, leaving the shoulder where it started. The solver now
begins the bounded reach when the intended anchor is close enough
to reach the grip. It keeps the acquisition speed limits until the
hand settles. The regression fixture reaches the grip in 317–333 ms
at 30, 60 and 120 FPS, preserves shoulder and joint speed limits,
and still refuses a target beyond the intended anchor’s reach.
[Eruptor control measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-interrupted-diagonal.sHLTLi/eruptor-palm-and-trigger.json)

The patched DLL repeated both directions and Steady Arms settings at
120 FPS in session `a24c626183ff4c969ced117547bf9db9`. After each swap
the support palm returned to within 0.12 mm of its fitted position
before reload resumed. The largest adjacent-draw palm steps during
the raise were 9.87 mm with Steady Arms off and 10.03 mm with it on.
The palm stayed within 0.15 mm on all 168 sampled resumed-reload
draws in both takes. The uninterrupted controls stayed within
0.20 mm. All four loads reached six rounds and fired the follow-up.
The rifle return during the swaps peaked at 34.95–37.04 mm, with
the FOV at 90°. The candidate quit cleanly.
[Before-and-after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-raise-retest.kdKeIh/eruptor-support-grip-comparison.mp4) ·
[Patched support and trigger measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-raise-retest.kdKeIh/eruptor-palm-and-trigger.json) ·
[Patched return camera steps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-raise-retest.kdKeIh/stride-cadence-results.json)

### Resume the Eruptor reload during the rifle raise

The faster input in session `9a1dba119e6948b5ba89ea8d37d10d2d`
resumed reload 51 ms after the Eruptor returned to first person.
The magazine was out with one round chambered. The support hand
reversed as reload began and stayed more than 5 mm away from the
fitted grip throughout both resumed reloads.

The Eruptor with the standard Vertical Grip now finishes an ongoing
reach when reload resumes with an empty magazine feed and a loaded
chamber. The native support wrist must stay on its learned carry
path. The reach keeps its shoulder and joint limits and hands over
to the fixed grip on contact. Both arm modes have a regression
fixture that also checks release when the native wrist leaves that
path.

In session `633f9e40e57c43e39437b2feb2a2f2dc`, the reload began
50–51 ms after the rifle returned. The support palm continued
toward the grip and settled 134–135 ms into the reload with Steady
Arms off and on. The largest adjacent palm step in the first
125 ms of the reload was 17.80 mm. From the first settled draw,
the palm stayed within 2.09 mm of its grip for the rest of the
reload. The trigger wrist stayed within 0.13 mm of its native
position during both resumed reloads. Both loads reached six
rounds and fired the follow-up shot.
[Before-and-after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-fast-continuity.JETL84/eruptor-support-grip-comparison.mp4) ·
[Support and trigger measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-fast-continuity.JETL84/eruptor-palm-and-trigger.json)

### Resume the Eruptor reload with an empty chamber

Session `ad43e30cda124c8a882a3b96e0609250` repeated the early
reload in both diagonal directions after firing the last round.
The original magazine detached at 628 ms, and the rifle returned
with an empty chamber and magazine feed. The support palm stayed
more than 5 mm from the grip on all 338–342 sampled draws of the
resumed reload. With Steady Arms on, it was still 245 mm from
its fitted position before the follow-up shot.

The support reach now accepts an empty chamber when the same
fitted Eruptor starts resuming with an empty magazine feed. It
uses the same native wrist path and hands off to the settled grip
on contact. The regression fixture keeps the hold as the magazine
feed fills and the chamber loads, and releases it when the native
wrist leaves the carry path.

In session `15714a5858b447a1826e2bc175e1de93`, reload began
48–51 ms after the rifle returned. The palm settled 134–136 ms
into the reload and stayed within 1.03 mm of its fitted position
through insertion, chambering and the rest of the reload. The
magazine filled at 1.01 s and the chamber loaded at 1.78 s.
The trigger wrist stayed within 0.17 mm of the native reload
position. Both arm modes loaded five rounds and fired a shot.

The rightward swap away to the sidearm contained one 61 mm eye
step. The camera setter recorded two adjacent steps of about
30 mm across that interval. The return to the rifle peaked
below 36 mm in both takes, with the FOV at 90°.
[Empty-chamber comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-empty-resume-fix.FJl9BI/eruptor-support-grip-comparison.mp4) ·
[Grip and ammunition measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-empty-resume-fix.FJl9BI/eruptor-palm-and-trigger.json) ·
[Swap camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-empty-resume-fix.FJl9BI/stride-cadence-results.json)

### Preserve walking pace on a short sidearm attachment draw

The 61 mm step above landed in a 6.699 ms draw. Its eye
displacement matched two body steps to within 0.89 mm. The
preceding head draws took 8.294 ms and 10.309 ms and carried
matching body strides. Estimating pace from the last interval
alone made the correction exceed its safety bound on the
attachment draw.

The short-interval estimator now averages both head-draw intervals
when the body repeats the same step. The attachment still has to
match the latest stride. The regression fixture replays the three
recorded intervals and checks the first draw, offset release, and
restoration of the temporary camera writes. A different preceding
body step still falls back to the last interval.

Session `6023c0f6e28b490db95dafaad37fded5` repeated the fitted
Eruptor empty reload with both diagonal directions and both
Steady Arms settings at 120 FPS. The matching rightward take
moved 29.12 mm on the first sidearm draw and peaked at 37.03 mm
during the handoff. Across all eight handoffs, the maximum was
37.50 mm and the field of view stayed at 90°. All eight first
held draws matched the two-interval prediction to within 0.10 mm,
and every temporary write was restored. Each run kept the
Eruptor support grip through chambering and fired the follow-up.
[Camera movement by draw](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/sidearm-short-draw.gi9ldM/sidearm-first-draw.png) ·
[Sidearm swap footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/sidearm-short-draw.gi9ldM/sidearm-swap-camera-comparison.mp4) ·
[Attachment timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/sidearm-short-draw.gi9ldM/attachment-timing.json)

### Resume the Eruptor bolt cycle with the new magazine seated

Session `819f9bfc83e544bcbfb6da4e516a2bd4` swapped to the sidearm
after the new magazine seated. Both diagonals returned with four
rounds in that same magazine and an empty chamber. The bolt
chambered a round about 370 ms after reload resumed. The support
palm stayed more than 5 mm from the grip on all 175 sampled
draws of each resumed reload and peaked at 236–241 mm away.

The fitted Eruptor now keeps an ongoing support reach when a
seated magazine supplies rounds for the bolt cycle. It uses the
verified native wrist path to keep the reach and gives the arm
back to the animation if the wrist leaves that path. The fixture
covers a loaded magazine and empty chamber in both arm modes.

Session `c250aa37f66b4ecfa190eaa4ad6c8a68` repeated both diagonals
and added a 9.42° view turn during the bolt cycle with Steady Arms
on. The support palm settled 135–142 ms into the reload and
stayed within 1.70 mm of the fitted grip through the bolt cycle.
The trigger wrist stayed within 0.14 mm of the native pose.
Each run chambered a round from the seated magazine and fired a
follow-up shot. One rightward reach briefly moved 2.98 mm farther
from the grip, followed by a 28.71 mm palm step as it approached.
[Bolt-cycle comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-resume-fix.ryAKvj/eruptor-support-grip-comparison.mp4) ·
[Grip and ammunition measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-resume-fix.ryAKvj/eruptor-palm-and-trigger.json) ·
[View turn](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-resume-fix.ryAKvj/bolt-reload-view-turn.json)

### Coordinate the support joints while the Eruptor finishes the reach

Session `e38fe41cdb05487bbf17c60193b3d716` recorded the input pose,
grip target, and solver state for three resumed bolt cycles.
Replaying the recorded inputs reproduced all 52 arm poses per
take exactly. The independent joint limits let different parts
of the arm advance by different fractions. On the rightward
reach this briefly sent the palm away from the grip.

During the early bolt-cycle reach, the joint with the largest
required turn now sets a common progress fraction for the three
rotations. The regression fixture verifies that each turn stays
within the normal per-draw angle budget and that the reach still
finishes at the fitted target. On identical captured inputs, the
largest palm steps fell from 27.93–29.48 mm to 24.43–25.72 mm,
and the measured approach no longer reversed.

Session `e3ce18c4bfed42e3ae3f5cf76e5fcc76` repeated the fitted
Eruptor bolt cycle diagonally in both arm settings and with a
9.63° view turn. No palm reversal was recorded in the approach.
The largest step was 25.64 mm, and the palm reached the 3 mm
contact window in 133–134 ms. From the fifth consecutive draw
in that window onward, the palm stayed within 0.17 mm of the
grip. All three runs retained their seated magazine, chambered a
round, and fired the follow-up shot.
[Recorded solver replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-coordinated-reach.P5W8Io/eruptor-bolt-approach-replay.png) ·
[Live measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-coordinated-reach.P5W8Io/coordinated-reach-comparison.json) ·
[In-game comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-coordinated-reach.P5W8Io/eruptor-support-grip-comparison.mp4)

### Keep reaching during the Eruptor’s shoulder-aim bolt cycle

In Riggs’ Room, switching away after the fitted Eruptor seated a
magazine left four rounds in the magazine and an empty chamber.
After switching back, holding shoulder aim and starting reload
before the support hand was seated left it off the grip for all
175 resumed draws in each Steady Arms setting.

The raise now continues in aim when the verified Eruptor can
resume a bolt-only cycle. The solver observes the native support
wrist before reload and finishes the reach while the wrist stays
on that path. Regression tests cover both arm settings and the
release when the native wrist moves away.

At 120 FPS, the palm settled 118–119 ms after the resumed reload
began and then stayed within 0.16 mm of the seated position.
Both trials kept the mounted magazine, chambered, and fired the
follow-up shot with the same spare count. The approach still
retreated 31–33 mm before seating. Returning to the rifle with
shoulder aim also produced a 194–215 mm camera step over one
draw, which was present in both baseline and candidate captures.
[Baseline session and restore](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-resume.dgjlnY/live.log) ·
[Candidate session and restore](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-resume-fix.eF44YE/live.log) ·
[Grip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-resume-fix.eF44YE/shoulder-reach-comparison.json) ·
[Camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-resume-fix.eF44YE/stride-cadence-results.json) ·
[In-game comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-resume-fix.eF44YE/eruptor-support-grip-comparison.mp4)

### Hold the camera on the first shoulder-aim attachment draw

The shoulder flag was already set while the Eruptor camera had
attached to its rig, several milliseconds before the first native
camera setter. The render hook refused the positional carry on
that draw, then the setter restored the eye on the next draw.
This produced a single outward and return jump in both arm modes.

The existing attachment proof now allows shoulder aim. If the
attachment needs the stride correction, it can finish while that
same rifle remains in shoulder aim. The camera regression
exercises an attach before the first setter at 120 FPS, checks
the first rendered position and the paced recovery, and checks
that full aim ends the correction.

In Riggs’ Room, the largest frame step in the return window fell
from 194–215 mm to 26–31 mm on the fitted Eruptor. Neither result
exceeded the preceding stride pace. The field of view held at
90°, and both arm modes still finished the bolt cycle while the
support palm stayed on the grip after contact.
[Before session](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-resume-fix.eF44YE/live.log) ·
[Candidate session](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-camera.jKRs46/live.log) ·
[Camera step comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-camera.jKRs46/shoulder-camera-steps.png) ·
[Measured camera and grip results](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-shoulder-camera.jKRs46/shoulder-camera-comparison.json)

### Pace the support shoulder while the Eruptor seats on the grip

The native shoulder moves under the fitted arm as the aimed
bolt cycle begins. The solver now measures its next shoulder
step from the last pose it wrote. After the palm settles on the
grip, the solver continues the bounded shoulder motion while
tracking the mounted handle. The native hand can still leave
the grip when the animation needs it.

The arm-drive regression moves the requested anchor while the
palm is seated. The solver regression moves the native shoulder
under the same pinned grip at 30, 60, and 120 FPS. Both checks
require the shoulder to advance within the translation allowance
and the wrist to stay on the target.

The fitted Eruptor retest in Riggs’ Room used both diagonal
directions and both Steady Arms settings. At 120 FPS the peak
shoulder step during the handoff fell from 87–102 mm to 6–7 mm.
The palm settled 97–101 ms after reload resumed and stayed within
0.20 mm after five settled draws. Both runs kept the same
magazine, chambered, and fired the follow-up shot.

At 60 FPS the handoff stayed within 11 mm per draw. In the
Steady Arms on take, aim released 182 ms into the reload and
the round chambered at 349 ms. The support palm stayed within
0.12 mm after its fifth settled draw.
[Before and after in-game footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-shoulder-pace.t2XvcJ/eruptor-support-grip-comparison.mp4) ·
[Rendered shoulder and palm comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-shoulder-pace.t2XvcJ/eruptor-shoulder-and-palm.png) ·
[120 FPS measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-shoulder-pace.t2XvcJ/shoulder-pace-comparison.json) ·
[60 FPS measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-bolt-shoulder-60fps.4bcMAp/verified-60fps.json)

### Retest moving reloads on the current fitted Liberator

The `15eb28f` candidate ran the fitted AR-23 at 120 FPS in
Riggs’ Room. Both diagonal directions ran with both Steady
Arms settings across two continuous and two interrupted
tactical reloads. The resumed cases switched to the sidearm
after the old magazine left and then completed the rifle’s
reload with one round still chambered.

The glove met the old magazine as it moved and the replacement
as it first appeared, then stayed in contact through insertion
for 16–17 matched draws per take. The support wrist returned
within 92–95 ms after reload. At the first successful follow-up
shot, both wrists were within 0.09 mm of their positions before
reload. One continuous take measured a 0.068 mm glove crossing
at the foregrip 15 ms into release. Both arm settings reproduced
the game's fast wrist movement during pickup within 0.11 mm on
the fastest draws.

The first Steady Arms on interruption completed the reload,
but the subsequent input produced neither a recorded firing
flag nor a change in ammunition. The matched rerun recorded
one shot on the first 52 ms press. All four completed takes
spent one spare and fired the follow-up. The sessions restored
the original equipment and RC78.

The Python suite passed 471 tests. The native suite stopped
at eight retail camera-reference discrepancies. Rebuilding
the identical comparator against RC78 produced the same
eight differences with identical values and frame numbers.
The remaining shell checks passed when run separately.
[Four in-game takes](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-diagonal.Yjorfw/liberator-diagonal-reloads.mp4) ·
[Rendered contact and recovery measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-diagonal.Yjorfw/liberator-diagonal-verification.json) ·
[Follow-up input receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-diagonal-follow-up.U3Tljm/candidate-120-liberator-on-resumed-right-shots.json) ·
[Candidate camera comparator](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-diagonal.Yjorfw/native-suite.log) ·
[RC78 camera comparator](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-diagonal.Yjorfw/rc78-camera-reference.log) ·
[Remaining shell checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-diagonal.Yjorfw/remaining-native-tests.log) ·
[Final vector group](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-diagonal.Yjorfw/native-vectors-final.log)

### Keep the camera on its path when returning from the Laser Cannon

The current build held the camera at 90° through two 5.3-second
Laser Cannon bursts at 120 FPS and again at 30 FPS in Riggs’ Room.
Both Steady Arms settings included diagonal strafing, turns, and
releasing and re-entering shoulder aim while firing.

At 30 FPS, switching back to the fitted BR-14 Adjudicator moved
the second native draw about 50 mm away from the setter’s eye.
The next draw reversed direction. The body stayed stationary.
The diagnostic run showed two regular head draws at about 33 ms
intervals, then the swap-exit hold handled the last head draw.
The last regular draw was 61–63 ms old at the first native setter.
[120 FPS beam measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-current-sustained.gDym07/laser-sustained-verification.json) ·
[30 FPS baseline](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-current-30fps.tJfoME/laser-swap-verification.json) ·
[Diagnostic capture](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-reseat-projection-trace.9BApB3/laser-on.log)

A standing swap now accepts one missed head draw when the previous
head setter is fresh and the body has stayed in place. The draw
verifies that the game applied the setter’s local offset to the
same incoming rig before correcting the eye. The correction ends
on the regular attachment curve. The regression covers hip and
shoulder aim, fast draws, stale history, a moving body, a weapon
change, and an unrelated draw pose.

At 30 FPS, the patched hip and held-shoulder-aim returns stayed
within 0.01 mm of the setter on the two affected draws. In a 200 ms
window, the largest adjacent step fell from 50.87 to 30.87 mm
from the hip and from 50.03 to 29.59 mm with aim held. Switching
to the Laser Cannon still peaked at 22.60–23.78 mm and both bursts
ran for 160 firing frames at 90°. The session exited cleanly.
[In-game comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-standing-return-30.CD0Xw1/laser-return-comparison.mp4) ·
[Per-frame camera steps and body movement](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-standing-return-30.CD0Xw1/return-draw-comparison.json) ·
[Sustained firing comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-standing-return-30.CD0Xw1/laser-sustained-comparison.mp4) ·
[Session receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-standing-return-30.CD0Xw1/live.log)

### Recheck the fitted Liberator’s moving casing origins at 60 FPS

The `72f12e8` build ran eight ten-round bursts in Riggs’ Room.
The fitted AR-23 kept its four mounted attachments throughout.
Both strafe reversals ran from the hip and with shoulder aim held,
with Steady Arms on and off. The observer confirmed forward motion
and a reversal in every take, a 90° field of view, and the selected
aim state at every shot.

All 40 hip-fire casings matched the current port to the reporting
precision. The 40 shoulder-aim casings were within 0.93 mm. The
previous port was 19.1–62.4 mm away in hip fire and 24.9–30.8 mm
away in shoulder aim. The first particle draw followed the
owned ejection event by 1.12–2.44 ms. The first measured travel
beyond one millimetre followed the draw by 14.9–18.3 ms.

Every casing center began outside the viewport. During the tracked
trajectory, 38 hip-fire casings first projected inside after
16.2–52.3 ms and 15 shoulder-aim casings first projected inside
after 31.8–51.2 ms. This measures where the center crosses the
camera frame. The slow-motion footage also shows casings crossing
the right side of the view.

The hip-fire session was `201949d72d75486d9f50e39f9af6069b`. The follow-up session
`e6fde662af4d48fb915c7a2e9255ce86` kept Aim held across the firing input.
Both sessions restored the original primary and its ammunition
before quitting the test build. The Python suite passed 471 tests.
[Verified port, timing, motion, and aim measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-casing-shoulder-60.jq7sGX/verified-60fps-casing-matrix.json) ·
[Hip-fire footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-casing-60.Pa4Ora/casing-hip-reversal.mp4) ·
[Shoulder-aim footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-current-casing-shoulder-60.jq7sGX/casing-shoulder-reversal.mp4)
