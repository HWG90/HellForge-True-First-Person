# Round 82 (2026-11-29): a private arms rig, prototyped (branch `round82-arms-rig`)

The scoping report asked whether Codex/Astra's "private arm rig" idea (a separate arms-only Unit with its own skinning,
`~/Projects/HellForge/Backports/true-first-person-rig`, 0.5.1 to 0.6.74) would fix what testers see: (a) an armour collar in
view at the hip, (b) a helmet and shoulders at weapon swaps, (c) the left hand flickering off a fitted grip (rounds 71-75: 38-56%
of frames under load show the game's own arm). This round builds the smallest version of it in the C mod, behind a test file,
and measures it in the harness. Nothing changes by default.

## What the prototype is

`private_arms.txt` beside `locked_view.json` (the user's folder), read once a second: no file, empty, or text starting with `off`
is off; anything else on. Feel build only. Off, nothing of it runs.

- **The unit** (`src/mod_view.c` `private_arms_tick`, game thread, through the engine's Lua): `World.spawn_unit` of the
  first-person rig's own resource (`0xd0cf4d493ca08bed`, an IdString64) in the main world, linked to nothing. Its animation state
  machine is switched off (`Unit.disable_animation_state_machine`), its two shoulder pads (`g_l_shoulderpad`,
  `g_r_shoulderpad`, by name hash) hidden, every mesh's `shadow_caster` pass off. No content build: Codex's trimmed copy
  (`content/build.py`, HellForge CLI and Filediver) is not needed, because the stock unit with its state machine off is the
  same skeleton and nothing in the game poses a unit it did not spawn. Destroyed when the file goes off; spawned again when its
  world goes (a new mission).
- **The pose** (`src/arm_drive.c` `tfp_arm_drive_private_frame`, called by `src/render_slot.c` `ops_render` right after the arm
  drive at its write point, so after the reach): its local records are set so that its world matrices are the game rig's
  (`src/private_arms.h` `tfp_private_arms_locals`: each node's record is the rig's world matrix in its parent's, the parent from
  the private unit's own link words; a root's is its world matrix), only the records that differ, through the engine's setter
  (UnitAPI +0x60), then `World.update_unit` on it alone. So it is whatever the rig holds then: the game's animation, and the
  reach on a fitted grip with `visible_hand_on.txt`. Every unit is proven first: the local player's rig from the snapshot, both
  units of the rig's resource with 63 nodes, both in the world being rendered, the private unit linked to nothing. A readback
  compares its world matrices with the rig's after the update.
- **Hiding** (the tick): while it is shown, every mesh of the game's rig and of the four arm units bound to it (the avatar's
  sleeves, gloves, gauntlets: `tfp_arm_drive_private_source`) is out of the camera's pass (`Unit.set_mesh_visibility` ... `"default"`;
  shadows stay); a mesh that reads visible again is hidden again (counted); what this hid is put back when it stops showing.
  The gun stays the game's, on the game's rig.
- **Shown** (`tfp_private_arms_shown`): in the native first-person view (camera kind 6), and, from session 2 on, also while the
  view holds a lease or an action hold whatever the camera kind (session 1 below), with the unit alive and posed on the last frame.
- **The `Private arms:` line**, once a second: frames posed of calls, records set, the readback gap, why a call did not pose it,
  game meshes hidden, re-hides, visibility calls, spawns, errors. With the skin hook in (`arm_points.txt`), the private unit's
  skin messages are recorded (not refilled: `tfp_render_slot_set_skin_patch`) and the `Skin:` line says how many the workers
  and the game thread made for it.
- **Engine bridge**: a light userdata argument (`l`, `src/engine.c`; `lua_pushlightuserdata` resolved optionally) for Unit
  handles as `World.units` makes them (reference x 4 + 1).

## What the game showed

Harness sessions on HellForge 0.5.0-beta, build 25480438, solo difficulty 1, the user's own armour and settings; the Liberator
with the standard Vertical Grip by `levers.py loadout primary "AR-23 Liberator" --grip` after its package was made resident
first (round 75's recipe: no crash), moved into view (round 69's placement); `visible_hand_on.txt`, `arm_points.txt`,
`arms_off.txt`, `arm_write_point.txt` = `prepare` (the reach before the render preparation, rounds 70-75). The user's files were
put back byte for byte after each session and every test file removed (`~/.cache/tfp-arms82/restore.sh`: `RESTORED-IDENTICAL`).

### (c) The left hand on the fitted grip: no flicker

Session 1, alternating blocks of 50 captures, private arms on then off, 8 busy loops on the 16 CPUs (`ab82.sh` under
`load.sh 8`), counted by `tools/harness/flicker.py count` (off blocks: the reach drawn against the game's own arm, both templates
from block 1; on blocks: the private arm against the off blocks' game arm) and checked by eye on every capture
(`~/.cache/tfp-arms82/sheet-on.png`, `sheet-off.png`):

| block | private arms off (the reach on the game's rig) | private arms on |
|---|---|---|
| 1 | 22 / 34 | 0 / 50 |
| 2 | 36 / 49 | 0 / 49 |
| 3 | 18 / 25 | 0 / 25 |
| **total** | **76 / 108 (70%)** | **0 / 124** |

(Spectacle timed out on some captures under the load; the counts are of the captures taken.) `img/round82-private-arms-ab.jpg`:
top row off (the reach and the game's sleeve alternate), bottom row on.

Why, from the log (544 seconds of `Skin:` and `Private arms:` lines): the private unit's skin messages were **0 by the workers,
29-31 a second by the game thread, every second** (543 of 543 lines). update_scene's copy jobs never make a message for it,
because nothing dirties it between this mod's `World.update_unit` calls; so the drawn arm has one message per frame, this mod's,
and nothing to race (round 74's two queues). Its world matrices read back within **8 micrometres** of the rig's (most seconds
2 micrometres, 0.000-0.001 degrees); 30 of 30 calls a second posed it, none refused or faulted; 63 records set a frame (the rig
moves every frame).

In motion (strafing both ways and turning, `mv1`, 36 captures, no load) the private left hand stays wrapped on the grip in every
capture (`sheet-mv1-hand.png`); the gun is still drawn from the game's rig's messages, and no capture shows the hand off it.

### (a) The collar at the hip: not the first-person rig

At the hip, standing still, the grey armour surface at the right edge of the view (x 1220-1355, y 170-420 of the capture) is
the same with the private arms on and off (`img/round82-private-arms-onoff.jpg`: left off, right on; the game's rig and its four
arm units hidden in the right one). So the piece in view is not the first-person rig's undergarment or sleeves, nor the four
arm units bound to it. Round 80 (merged) found it is not the cape slot either: the game hides the cape itself in its first-person
view. What draws it is still open (another body piece, or an arm piece this test did not hide); a private rig alone does nothing
about it.

### (b) Helmet and shoulders at swaps: not seen; the prototype's own gap

Session 1: 12 timed captures (0.35/0.6/0.9 s after the key) and a burst of 41 over 8 swaps (rifle and pistol): no helmet and no
shoulders in any (as in round 76, the tester's case does not reproduce here). But 2 of the 41 burst captures, and the sprint
stretch below, showed the **game's armoured arm**: with the first gate (camera kind 6 only) the hiding let go in the swap's
head-camera stretch and in a sprint, where the game still draws its rig. Session 2 gates on the view's lease and hold too.

Session 2 (the user's own placement, not moved; the second gate: kind 6, or the view's lease or hold): a burst of 63 over 6 swaps
and 2 sprints. The private arms let go only four times, 0.33-0.44 s each, in the first four swaps' head-camera stretches; the
captures in those stretches show empty hands and nothing of the game's arm, the helmet or the shoulders (`sheet-sw3z.png`). In the
later swaps and both sprints they stayed shown throughout (one tick's let-go at a sprint's start). No helmet or shoulders in any
capture. The skin line again read 0 worker messages for the private unit in all 75 seconds; the readback stayed within 3
micrometres; no errors.

So (b) is not fixed by the private rig: what shows at a swap in the tester's report is the body (rounds 76, 80), which this does
not touch. The private rig only has to avoid making it worse, which the second gate does here.

### What breaks or changes

- **The user's armour at the hip** (session 2): with the stock unit the bare arm's base mesh (undergarment with its gauntlet panel,
  elbow pads) looks close to some armours' sleeves in a dark scene; session 1's lighter scene shows plainly that it is grey-white.
  Session 2's hip comparison is not used: the unit was spawned in the same tick its "off" capture was taken.
- **The look**: bare arms. The stock unit draws the base undergarment and elbow pads, untextured grey-white: no armour sleeves,
  gloves or gauntlets, no player tone, no Match Your Colors, no wounds. Making it look right is Codex's garment cook (a private
  garment unit per armour, re-cooked for every new armour and game update, mostly never checked on screen) or linking the
  avatar's own arm units to the private unit (`World.link_unit` node to node, as the sleeves are linked to the rig today), which
  would put their meshes back into update_scene's copies (they would be written by the link) and needs measuring again.
- **Reload, melee, sprint**: the private arms follow all of them, because they copy the rig's pose (reload with the magazine,
  melee swing, the sprint's lowered gun: `sheet-act1z.png`, `sheet-act2.png`). In session 1 the sprint's and the swap's stretches
  in another camera kind showed the game's armoured arms (the gate, above).
- **Edges**: shown and hidden are switched by the tick, so a change lags it by up to a tick (one frame at 30).
- **Cost**: the pose is 63 records and one update a frame on the game thread; the `Cost:` line's arm drive in the draw read 180 us
  mean with it on (the drive's reach included) in session 1.
- **Not done**: the mod stopping mid-session leaves the unit and the hidden meshes as they are (no put-back off the game thread);
  the third-person body is untouched; the gun is the game's (its own two messages, round 73's keep-together, are unchanged).

## Sessions and the user's files

Two harness sessions (5 allowed). The game was started only after no game process had run for 3 minutes and the KWin active
window had not changed for 60 s. Focus was checked before every input and capture and never taken. Some captures under the
busy loops timed out in Spectacle.

Session 2's first launch attempt (23:33) collided with round 80b's: 80b's game had started within the same second, so this
round's `session.sh up` refused, and this round's restore then ran over 80b's freshly installed files. 80b's build and mod-list
edit were put back at once, and the main session was told. The second attempt (23:41) started 4 s after an `up` of 80b's, so
this round's backup held 80b's DLL and this round's test files. After the session, the user's real originals were put back from
`~/.cache/tfp-fire78b/backup`, the same bytes as the clean backups of rounds 76, 78, 80b and 81, and verified byte for byte
(`~/.cache/tfp-arms82/now-true.sha`). Every test file is gone.

## Recommendation

**Pursue, as the reach's carrier, not yet as the default.** It removes the flicker at its cause: one skin message a frame for
the drawn arm. 0 of 124 captures against 70% under the same load, 0 worker messages in 619 seconds, readback within 8
micrometres. It does not touch (a) or (b); those are the body's (rounds 76 and 80). Before it can be the default:

1. **The armour on the arms** (the big cost). Two options. One: link the avatar's own sleeve, glove and gauntlet units to the
   private unit instead of the rig (`World.link_unit` node to node, as the sleeves hang on the rig today), and measure again,
   because their messages then come from the link's evaluation. Two: Codex's per-armour garment cook, which has to be
   re-cooked for every armour and game update. The first is about a round with a session. The second is open-ended. Player
   tone, Match Your Colors and wounds come with option one and are lost with option two.
2. **Visibility edges**: switched by the tick, so up to one frame late at each change. Move it into the render hook (the same
   gate per frame), with the game's own rig visibility read there if the game hides the rig at the unit level.
3. **Stopping**: put the hidden meshes back and destroy the unit when the mod stops or the view turns off mid-frame.
4. **The gun**: still drawn from the game's rig. Its two messages (round 73's keep-together) did not show here (the hand stayed
   on the grip in strafes and turns), but under load the gun alone could still alternate by a frame of motion. Measure it with
   the same loaded A/B while moving.
5. Then the default: Animated arms off with the reach on the private unit, the game's rig never written. The reach's put-back
   and the round 13 put-back of the eye go away, because nothing of the game's rig is written any more.

Cost to the default: about 3 rounds (1, 2+3, 4 with a check of the default), plus the armour question's answer from the user.
