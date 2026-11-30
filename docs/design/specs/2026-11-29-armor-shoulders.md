# Armour collars and shoulder cloth in the view (2026-11-29, round 80)

## The report

DigsBeard on 0.7.0 (shooting range, armour SR-18 Roadblock; clip and frames in the side-session notes
`digsbeard-mg-armor/`): "shoulders and neck mesh in some armors clip on screen even with them hidden".

- At the hip a dark quilted block stays in the bottom-left corner of the view (20.4-21.3 s, 22, 26, 29-31, 35.5, 37 s).
  It is gone while aiming.
- At weapon swaps and pick-ups the shoulder gear fills the view: the camera inside dark cloth (21.53 s), shoulder plates
  across the bottom (21.65-21.8 s), cream shoulder cloth (25.27-25.4 s, 36.27-36.4 s), the red crest (28.4 s).

## The cause

Head visibility (`src/head_visibility.c`, retail `head_visibility.lua`) hides by appearance slot. The 120 bytes at
`avatar_owner + appearance + index*0x1B8 + 0xDC` are three layers (armour, undergarment, accessory) of ten slots, each a
unit reference. The slots are the game's customization kit slots (filediver `datalibrary/armor_sets.go`):

| Slot | Kit slot | Retail |
|---|---|---|
| 0 | helmet | hidden (head) |
| 1 | cape | **never read** |
| 2 | torso | hidden (torso; drawn with Show torso) |
| 3 | hips | kept |
| 4, 5 | legs | kept |
| 6, 7 | arms | kept |
| 8, 9 | left and right shoulder | hidden (shoulders) |

Every armour of build 25480438 names a cape-slot piece of its own, the shape the player's cape is hung on (filediver's
armour-set dump of the HellForge game data: 138 armour kits, each with `content/fac_helldivers/capes/medium_cape` or
`content/fac_helldivers/capes/shock_trooper_cape`; the cape kits only paint it). The SR-18 Roadblock's is
`shock_trooper_cape`, as are those of 31 other armour names (FS-55 Devastator, CE-27 Ground Breaker, FS-61 Dreadnought,
B-27 Fortified Commando, AF-52 Lockdown, SR-64 Cinderblock, CW-9 White Wolf, ...); 92 names use `medium_cape`. In the
armoury picture of the clip (3.5 s) the Roadblock wears cream cloth over both shoulders and a raised collar: that is the
piece the clip shows.

Retail never reads slot 1, so the mantle and collar stay in the camera's sight in the first-person view:

- **at the hip** the left half of the collar sits in the bottom-left of the view, below and beside the eye. In full aim
  the eye goes forward to the sight and it leaves the view.
- **at swaps and pick-ups** the camera holds the native view's eye through the hand-over (`docs/design/specs/2026-11-24-helmet-in-view.md`):
  0.1 to 0.3 m behind the head node for six or seven head-camera frames. From there the whole mantle is in front of the
  eye: the dark lining around the camera (21.53 s), the cream cloth filling the view (25.33, 36.3 s).

The shoulder plates and the red crest (21.65-21.8 s, 28.4 s) are the shoulder slots (8 and 9), which head visibility does
hide. Those show for the reason of the helmet at swaps: the game switches the body's camera passes back on when its
native view ends, and the module hides them again on its next tick (`Head:` lines of soak 74-C: `kind=4 ... 26 again (5
of the head) ... switched off 26` at every hand-over). That half is round 76's (branch `round76-helmet-swap`).

## The fix

`src/head_visibility.c`, beyond retail: on foot the cape slot of every layer is hidden as the shoulders are, camera pass
only, its shadow kept (`resolve`, after retail's selection). It is optional, the way the rig and the exosuit are:

- a renderer another slot already names, the backpack, the body or the rig is left alone;
- a renderer a kept limb (slots 3 to 7) shares is left drawn (retail would fail the whole module with "Selected
  customization renderer is shared with kept clothing");
- a cape renderer that cannot be collected (not hung on the body, no engine handle yet) gives no rows and retries
  after half a second; the rest is hidden as before.

Not in full body (the game's own full-body first person), as the shoulders are not. Show torso does not bring it back:
it is the shoulders' and the collar's, not the torso's. In a seat the cape was already hidden with the rest of the diver
(round 38). The third-person view and other players are untouched: every row is given back on a stop, as all of head
visibility's are, and the pass bits are the local renderer's.

`tfp_head_set_parts` has a fourth bit, 8 for the cape; 15 is the default, 7 is retail (`head_parts.txt` takes a hex digit).
The vectors replay with 7 and still match retail call for call.

The log says what was decided, once per change (at most 24 a run):

```
FPV head visibility: cape slot: layer 0 0x400fe2 hidden (3 rows owned, 0 drawn); layer 1 none; layer 2 none
```

`left drawn: ...` names why a layer was not taken. The rows count in the `Head:` line's `shoulders`.

## Tests

`tests/head_visibility_test.c` `cape_cases` (run "gates", retail layout): a cape unit hung on the body in slot 1 loses
its camera pass on all three meshes (mask 254) and nothing is written again while held; the same unit in a second
layer is one renderer; Show torso steady draws the torso and keeps the cape hidden; a stop gives it back (255, clean)
and the next update hides it again; parts 7 leaves it drawn; shared with the hips it is left drawn and no check fails;
hung elsewhere it is left drawn and no check fails; full body leaves it drawn; a final stop restores everything.

## In the game (2026-11-29, feel build, four harness sessions, Bodycam)

The armour could not be changed: `levers.py armor` is not built (the armour is the customization manager's, set when
the Helldiver is made), and the only in-game routes (DiverKit's Armory apply, the ship's armoury) save the loadout to the
account. So the user's own armour was used: a light set whose cape-slot piece (`0x4000db`, 4 meshes) is not in the view
from the eye. The Roadblock's frames are the tester's.

Session 1 (`head_parts.txt` 7: retail's parts, round 76 in): swaps hid head, torso and shoulders at every hand-over
(`26 again ... switched off 26, left drawn 0`); the cape slot untouched.

Session 2 (the first fix: the cape hidden like the shoulders) showed the second half of the cause. Every head camera of a
swap or a pick-up (6 of 6):

```
Head: kind=4 ... found drawn 0 new, 29 again (5 of the head), 0 still; switched off 26, left drawn 3
FPV head visibility: cape slot: layer 0 0x40013e hidden (4 rows owned, 3 drawn)
```

The game shows the cape's meshes at the head camera's first tick (the module hides them: retail's one native reset per
pass and epoch) and again at its second; retail's rule counts the second as a foreign change and leaves it drawn until
the next epoch: 0.13 to 0.40 s, the whole head camera (`kind=6 ... 3 still; switched off 3` when the native view comes
back). That is the stretch in which the eye sits behind the head: the camera inside the cloth (21.53 s), the cream mantle
filling the view (25.33, 36.3 s). The native view hides the cape itself (masks 2, then 0: camera and shadow off).

Fix 2: the cape's camera pass is taken back whenever it is found drawn (`native_reset`: a cape row's camera pass is never
a foreign change). Test `cape_cases` 3c (the two shows, and one past the 0.25 s window) failed before it.

Session 3 was ended before input: the user was at the desktop (another window active after the launch).

Session 4 (fix 2): 7 swaps and a pick-up, 6 head cameras: `29 again ... switched off 29, left drawn 0` every time; no
cape line with a mesh drawn in the whole session. Frames: `~/.cache/tfp-r80/s4-swaps-sheet.png`,
`s4-pickup-sheet.png` (no regression with this armour; nothing of it was in view before either). The slots dump in the
native view (kind 6):

```
slots (kind 6): layer 0 slot 1 (cape) on the body, 4 meshes: 2 2 2 2
slots (kind 6): layer 0 slot 6 (left arm) on the rig, 5 meshes: 253 253 253 253 253
slots (kind 6): layer 0 slot 8 (left shoulder) on the body, 5 meshes: 254 254 254 254 254
slots (kind 6): the rig, 5 meshes: 253 253 253 252 252
```

Every piece is one mesh per level of detail (5; the cape 4): no piece has a separate shoulder or collar mesh.

## What is left

- **The dark block at the hip (20.4-37 s) is not proven to be the cape.** In the native view, where the hip is, the game
  hides the cape itself (masks 2 then 0) and the shoulders (8, 9) are hidden; what it draws round the eye is the rig and
  the arm pieces (slots 6 and 7, both layers, hung on the rig). The block is most likely the top of the Roadblock's left
  arm piece (its sleeve's quilted shoulder; the left arm hangs in the one-handed pistol pose, reach off). That cannot be
  taken out by mesh visibility (one mesh per level of detail holds the whole arm). Ways open: the engine's per-region
  visibility masks (filediver `datalibrary/visibility_mask.go`, the exosuit's `walker_*_front_whole`; no call known), or
  the near clip slider (5-40 cm, already in the menu). Needs the Roadblock in the view with the slots line, which a
  tester's log now gives (`FPV head visibility: slots (kind 6)`).
- In session 4's head cameras a smooth grey round piece was seen at the right edge in two frames (f0047, f0068 of
  `s4-swaps`); the log has nothing of the hidden set drawn there, so it is something kept (an arm piece on the rig, from
  an eye behind the head). Pre-existing (session 2 has a similar piece, f0009).
- The Stable camera style was not run: the style is read from the menu at start and the four sessions were used.
- The SR-18 Roadblock itself was never in a session (no armour lever).
