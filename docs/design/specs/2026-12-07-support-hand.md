# The support hand's offset: per weapon and per action, apart from the weapon's placement

Written 2026-12-07 (branch `support-hand-offset`, from `trial/laser-swap-camera-pass` at 1c54cd2).

## What was asked

- Shnail (earlier): a per-weapon offset for the support (left) hand, for modded weapon models. On a custom model the
  hand lands where the game's model has its grip, which is not where the custom model's is.
- Mr.House (December 2): when can hand placement be adjusted independently of the weapon.

## Where the left hand comes from (build 25480438, HellForge 0.5)

All the hand placement paths end on one target:

| Path | What places the drawn left hand | Source |
|---|---|---|
| Game IK, both arm modes | The first-person rig's left-hand IK chain (0C92A44D) solves the hand onto the gun's own `IK_left` node | `src/game_ik.h` |
| Fitted grip (round 42b / 63) | This mod moves the gun's `IK_left` onto the fitted grip's node, so the game's IK puts the hand there | `src/arm_drive.c` `gik_frame` |
| Animated arms off, visible hand (round 81) | The drive's reach of rig nodes 10, 12, 13 onto the same fitted grip node | `src/arm_drive.c` (the reach after `world_of(d.vis.grip, ...)`) |
| Animated arms on | The drive's copy of the body's arm; round 68 showed the drawn hand is still the game IK's | `src/arm_drive.c` |
| Steady Arms | Steadies the rig against look and strafe; the hand target above is unchanged | `src/arm_drive.c` |

So the offset is applied to that target: the fitted grip's node when a grip is fitted, the gun's own `IK_left`
(where the game keeps it) otherwise, and to the visible-hand reach's grip matrix so the two agree.

## Design

- **Frame.** x right, y forward, z up along the gun root's axes (the gun's +Y is its forward, +Z its up), metres;
  yaw about the gun's up, pitch about its right, roll about its forward, degrees, about the hand's own place
  (`src/support_hand_pose.h` `tfp_sh_apply`). The same placement whatever frame the target is given in.
- **Limits.** 15 cm and 45 degrees on each axis (`TFP_SH_MOVE_M`, `TFP_SH_TURN_DEG`): further than that the hand no
  longer holds the gun.
- **Which offset.** The weapon's own for the action; else the weapon's own idle (one offset for the whole weapon is
  saved on idle); else the same two saved for all weapons (`__all`, Save all); else zero (`tfp_sh_resolve`). The action
  is the motion runtime's (`tfp_wire_motion_action_now`), the same action the weapon placement follows.
- **When.** While "Align left hand to grip" holds the hand: the IK target runs (both arm modes), the gun is in both hands,
  and the game's own action (a reload it flags, a hold) does not have the hand. In a reload the offset eases out with the
  IK target's own ease and comes back after.
- **Easing.** A change of offset (another action, another weapon, a save) glides in 0.15 s at a steady rate
  (`tfp_sh_ease`); the editor's preview is taken at once so a drag moves the hand live.
- **Zero is today.** `tfp_sh_apply` gives a zero offset's target back bit for bit, and `gik_frame` takes the exact
  pre-feature branch (`TFP_GIK_GUN_OWN`: nothing written) when the offset is zero and no grip is fitted.

## Saving and compatibility

- **`support_hand.json`** beside `settings.json` in `%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson\`:

  ```json
  {
   "format": "true-first-person-support-hand",
   "version": 1,
   "weapons": {
    "5fecab819f96a3e8": {
     "idle": {"pitch": 0, "roll": 0, "x": 0.012, "y": -0.02, "yaw": 0, "z": 0.005}
    }
   }
  }
  ```

  Written the way `locked_view.json` is: once per change, a temporary file renamed over it, a refused or unopened file
  copied aside first (`support_hand.json.refused`, `.unread`). A later build's members and actions are skipped with a
  `Note:` line; an offset beyond the limits refuses the file (the hand then stays where the game puts it).
- **`settings.json` is unchanged.** Every build up to 0.7.2 refuses a `settings.json` with a member it does not know and
  then writes its defaults over it, so the offsets cannot go there. `tests/run-support-hand.sh` has the loader of 1c54cd2
  read the `settings.json` this build writes with offsets saved.
- **Old files load.** No `support_hand.json`: no offsets. An export without `support_hand`: the offsets stay as they are.
- **New files in the old build.** An export now carries `"support_hand": {action: offset}` per weapon (and lists a weapon
  that has only offsets, with `"actions": {}`). The importer of 1c54cd2 reads only `key`, `name`, `actions` and `older` of a
  weapon, so it skips the member: `tests/run-support-hand.sh` has that importer read and apply this build's export.
  The old build never opens `support_hand.json`.

## The editor

The hardened editor (0.7.2) gains a fourth button on its second row, **Edit: weapon** / **Edit: hand**
(`TfpEdLook.support_hand`; retail's editor never shows or asks it). In the hand's mode the same mouse, wheel and arrows
move the hand's draft instead of the weapon's, a quarter as far (a wheel notch 2.5 mm, arrows 3.75 cm a second) and
turning half as fast; Ctrl and Shift still make steps coarse and fine. The panel's number lines read `Hand: Right ...`
and the "Editing:" line ends `(support hand)` in the accent colour.

- **Save weapon / Save all / Enter:** the hand's offset is saved first when it was changed (for this weapon, or for all
  weapons), then the weapon's placement as before. Save all keeps its confirmation and its backup.
- **Cancel / Esc / Page Up:** both drafts are dropped; the preview is taken back, so what is saved shows again. With
  edits made it asks first, as before.
- **Reset** in the hand's mode previews no offset (the weapon untouched); it asks first, Ctrl+Z undoes it.
- **Reset all** also takes out every support-hand offset; its backup and its undo cover them.
- **Undo:** every hand edit, the target switch and an action switch are steps, as for the weapon.
- **Export / Import:** the offsets travel with the placements; Shift+Export takes the weapon in hands' offsets too.
- **Action switch:** the hand's draft becomes that action's offset in force.

Colours are the panel's existing roles (`ov->theme()` tokens in `src/mod_editor.c`, HD2-UI-Style DESIGN.md): the
button a control, its text the accent while the hand is edited.

## Log

- `Hand: support-hand offset for weapon <key>, action <action> (<source>): right ... cm forward ... up ... yaw ... pitch
  ... roll ... deg; ...` when the offset in force, its weapon or its action changes (never per frame); `Hand: no
  support-hand offset ...` when it goes back to none.
- `Placement editor: support-hand offset saved for <name> (<key>), <action>: ...` on a save.
- The `Grip:` IK line says `the gun's own IK_left, no grip fitted) moved by the support hand's offset` or appends
  `with the support hand's offset: N frames`.
- `Ready: support-hand offsets read from ...: N offsets of M weapons` at the start.

## Tests

- `tests/run-support-hand.sh`: the maths (zero bit for bit; moves and turns along the gun's axes; frame independence),
  the choice, the ease, `support_hand.json`, the export and import, and the build before reading this build's files.
- `tests/run-editor-safety.sh`: the editor's hand mode, its preview, limits, undo, reset, save order, cancel, and that
  retail's editor never asks.
- `tests/run-wire-feel.sh`: the binder's get, preview, save, export and the undo of a Reset all with the real store.
- `tests/run-wire-settings.sh`: `support_hand.json` written once per change, read at the next start, a refused one kept.
- `tests/run-arm-drive.sh`: `test_support_hand_offset`, both arm modes: the gun's own `IK_left` moved by the offset with
  no grip fitted, the fitted grip's node plus the offset, turned within 0.01 degrees, back on the game's record bit for
  bit at zero and in a reload.

## Not covered

- With "Align left hand to grip" off nothing of the hand is this mod's, so the offset does nothing.
- A handgun held in one hand: the IK target is not run.
- The Animated arms on drive's own copy of the left arm (rig nodes 10, 12, 13) aims at the unmoved gun's own node when
  no grip is fitted; round 68 found the drawn hand is the game IK's, so the drawn hand follows the offset.
- The visible-hand reach with an offset is covered by the arm drive's maths, not by its own offline fixture.
