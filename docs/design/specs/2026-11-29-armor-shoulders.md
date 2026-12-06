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

## Round 80b: the Roadblock, the armour lever and the block at the hip (2026-11-30)

### The armour lever

`tools/harness/levers.py armor NAME|KIT` changes the armour of the running mission only (docs/design/HARNESS.md "armor"): the
game's own SetArmorKit on the local Helldiver's customization record, then the game's customization frame dresses the
body. It never touches the backend or the armoury's loadout; it refuses while the account's files (the testament save,
the backend `profile.json`) are younger than 20 s, and around every change it compares both files' size, time and
SHA-256 and raises `SAVED` if any differ (session 3 caught the game's mission-start save that way and stopped). Every
session put the SR-18 Roadblock on (`d63ffdd3`) and `armor restore` put the B-01 Tactical back; after the last restore
the save's loadout bytes, the backend's customization and inventory sections and every user file were as before.

### Five sessions (feel build, FOV 120 via `locked_view.json`, the user's file put back after each)

1. Bodycam. The block is there with the Roadblock and a handgun at the hip (`~/.cache/tfp-r80b/s1-pistol-a.png`), not with
   the rifle. Mesh by mesh with the engine's own mesh setter (camera pass off, put back after each capture): the block
   goes with **layer 1 slot 7** (the undergarment's right arm piece on the rig, `0x4000f8`) and with nothing else
   (`s1-bis-sheet*.png`: I took it away, J, H and the legs, hips, torso, rig and the other arm pieces did not); hiding
   the piece also takes the sleeve round the gun's hand. Every piece is one mesh per level of detail: nothing smaller to
   hide (option 1, per-region masks: the engine's Lua has `Unit.set_visibility` groups of whole meshes only; no call to
   the material masks of filediver's `visibility_mask.go` is known).
2. The near clip at the hip 0 to 60 cm (`s2-pistol-near-sheet*.png`): the block stays at every value; the
   gun is cut at 50 and 60 cm. Option 2 does not do it (the block is not near the eye).
3. and 4. The rig lowered (it carries the eye: the block stays where it is on screen), then the copy's shoulder joints
   lowered 0 to 18 cm (`s4-drop-sheet.png`: nothing moved at all, not even the arm: the drive's writes there were not what
   is drawn). Session 2 was also overrun by round 82's restore (both collisions are in `COLLISION-NOTE-READ-ME.txt`);
   from session 5 on the flock on `~/.cache/tfp-harness.lock` was held from the prep to the restore.
5. Stable (style switched to Bodycam and back live with `shake_try.txt`), FOV 120, the field of view 90 shown live with a
   new lever (`piece_drop_try.txt fov=90`). The piece's nodes and their links (`~/.cache/tfp-r80b/links.lua`,
   `s5-links-*.json`): the Roadblock's right sleeve (layer 1 slot 7, 38 nodes) has two **collar nodes, 8 and 9, linked
   to the rig's nodes 59 and 60** (names `37ef0820`, `b2bcd839`): two chest nodes 15 and 13 cm left of the eye and 19 cm
   under it, axes the eye's, which the first-person animation does not move. The Roadblock's left sleeves (slot 6, both
   layers) hang one node on 59, 24 cm under the eye; its armour-layer right sleeve has 59 and 60 as well. Then:
   - a record changed at the draw and put back at once (the first form of the fix, `drop_pieces` with a restore): nothing
     moved, with the skin messages refilled or not (`s5-sheet-a.png`, `s5-sheet-b.png`);
   - the same record **left written** (the engine's own setter, exe+0x1fcad0, from the harness): nodes 8 and 9 15 cm
     down along their z (the eye's up) take the block away, the arm and the gun stay (`s5-sheet-c.png`); so do rig nodes
     59 and 60. Steps (`s5-sheet-d.png`): 3 cm leaves a sliver, **5 cm takes it away**, 7 and 10 the same;
   - at 90 degrees (the user's own) there is no block at all, with or without the drop; Bodycam at 120 has it and 7 cm
     takes it away; the rifle at the hip has none (`s5-sheet-e.png`);
   - a weapon swap writes the game's record back (read after a swap: 0, the drop gone; 3, 6 and 9 s without input: still
     written), and the block was back on the pistol after it (`s5-swap-detail.png`, left). The fix therefore keeps it;
   - 4 swaps and an MG-43 pick-up with the 7 cm written (`s5-swaps-sheet-s.png`, `s5-pickup-sheet-s.png`); in the head
     camera of a swap at 120 a large dark shoulder piece fills the right third (`s5-swap-detail.png`, right): the
     hand-over's eye behind the head (round 76/80's half, pre-existing, seen before at 90 as the "smooth grey round
     piece").

Before and after, FOV 120: `~/.cache/tfp-r80b/s5-before-after.png` (Stable before / 7 cm, Bodycam before / 7 cm, 90
degrees before / 7 cm).

### The fix (option 3: the arm pieces' upper part shifted down at a wide field of view)

`src/piece_drop.h`, `src/arm_drive.c` `drop_pieces`/`drop_release`, `src/mod_view.c`: while the arm drive drives (Animated
arms) and the lock's field of view is over 90 degrees, not aiming, the undergarment layer's arm pieces' nodes hung on the
two chest nodes (by name) are kept `tfp_piece_drop_m(fov)` lower along the eye's down: 0 up to 90 degrees, 7 cm at 120,
in proportion to tan(f/2) - 1 between. The node's local record (its position in the chest node's axes) is written through
the engine's setter and left; each driven draw compares the record with the one written and writes again only when the
game put its own back (a swap; no event tells of it); the game's record (its newest) goes back when the drop ends (aim,
a narrower view), when the view is left, and on release (`tfp_arm_drive_held` names it until then). The sleeve along
the arm, the hand, the gun, the rig, the camera and the armour layer are not touched. Log: `Arms: wide view: ...`.

Tests: `tests/piece_drop_test.c` (`run-piece-drop.sh`: the local change gives exactly the world delta through a turned,
tilted, scaled node; folded or NaN refused; the amount by field of view; which pieces and which rig node names) and
`tests/arm_drive_test.c` `test_piece_drop` (written on the first draw and the piece evaluated; held without writing;
written again after the game's own record; the game's newest back when the drop ends, when the view is left; a record the
game changed is not written over on release; the other layer and the arm node untouched; the lever's index choice).
Written before the code; `test_piece_drop` fails with the call taken out.

**Not run in the game in this form**: the five sessions were used; the captures above were made with the engine's setter
called from the harness on the same record with the same value and direction (local z, which is the eye's down there),
and the swap reset was seen there. The build's own path (the drive writing at its draw on the game thread, the compare
and rewrite after a swap, the give-back on aim and on leaving the view) is proven by the tests only. The next session
should look at a Roadblock pistol at FOV 120 through swaps and aim with the `Arms: wide view` lines.

## What is left

- **The dark block at the hip** (round 80b, above: the undergarment sleeve's collar on the rig's chest nodes, fixed by
  lowering it at wide fields of view; not yet run in the game in the build's own form). Round 80 wrote: the block is not
  proven to be the cape. In the native view, where the hip is, the game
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
- Stable was run in round 80b (session 5): the block the same as in Bodycam.
- The Roadblock was in every session of round 80b (the armour lever).
- At FOV 120 the head camera of a swap shows a large dark shoulder piece on the right (round 80b session 5): the
  hand-over's eye behind the head (round 76's half); not touched here.
- Other heavy armours were not tried: the rule takes any undergarment arm piece's nodes on the two chest nodes.

## Round 83's live check (2026-11-30): the build's own path, FOV 120

Sessions 2 and 3 of round 83 (`~/.cache/tfp-r83`), FOV 120 (`fov.sh`, put back after), Animated arms on, uncapped. The
SR-18 Roadblock by the armour lever (`s2-armor.json`, `s3-armor.json`: account unchanged; `armor restore` before the
end each time, the save and the backend profile the same as before the session).

- At the hip with the P-4 Senator: `Arms: wide view: the arm pieces' collar nodes ... 7.0 cm lower (field of view 120
  degrees)` and `3 held now`; the block is gone. The lever's `drop=0` live gives it back on the same frame of view and the
  rule takes it away again (`s2-dropcmp.png`).
- Swaps: three Adjudicator/Senator swaps, each `3 written on 1 draws (the game had put its own back)`, no block after any
  (`s2-swaps-aim.png`).
- Aim: `0.0 cm lower (field of view 120 degrees, aiming: none)`, `3 given back`; the block is there while aiming and gone
  again after (`s2-aim-pair.png`).
- FOV 90 (`piece_drop_try.txt fov=90`): `0.0 cm lower`, `3 given back`, no block with or without the drop (`s2-f90-pair.png`).
- **Found and fixed (round 83)**: an armour change under the same binding (the lever mid-mission; the ship's armoury with
  the view on would do the same) left the bound arm list naming the old pieces until the next rebind (a weapon swap): every draw refused both pieces (`294
  pieces refused` a second) and their records were never given back. `src/arm_drive.c` now reads the avatar's arm rows on
  every driven draw (`arm_rows`, shared with the bind); a change gives the old pieces' collar records back (those the
  game freed are forgotten), takes the new ones and says `Arms: the body was re-dressed under the same rig`
  (`tests/arm_drive_test.c` `test_piece_drop_redress`, written first and failing on main). In the game (session 3) the
  line came at the change (`Arms: the body was re-dressed under the same rig 1 time(s)`, 09:06:05), but nothing was
  given back: the next line says `0 held now ... 0 given back, 216 pieces refused`. The game had freed the old pieces,
  so their records were dropped as gone (forgotten), not written back. And the refusals went on: about 300 pieces a
  second (`308`, `300`, `310` ...) until the weapon swap at 09:06:22, because the game hangs the new arm pieces on the
  rig only at the next swap (until then no arm is drawn at all and the drop refuses them). After the swap `3 written`,
  `0 refused` and no block (`s3-redress-sheet.png`). Back to the B-01 the same (09:06:41: re-dressed, `0 given back`,
  284 to 296 refused a second until the swap). So the fix ends the stale arm list at the change, and the pieces are
  held again at the swap as before; what it does not do is stop the refusals in between, which are the game's (no
  pieces on the rig yet).

## Lower-body silhouette with fitted plasma weapons

Riggs’ Room reproduced a dark shape rising beside the left forearm
with the fitted SG-8P Punisher Plasma while crouched at 120° FOV and
about 25° downward pitch. The appearance receipt identified the
two left-leg units on the player’s body. Turning off their camera
passes removed the shape. The right-leg and hip comparisons left
the knee visible. Restoring the original flags brought it back.

The PLAS-1 Scorcher, PLAS-101 Purifier and AR-23 Liberator showed
the same left-knee silhouette at the matched view. Each weapon was
spawned with the verified Vertical Grip. The camera-pass comparison
kept the rifle and both arms visible. The Punisher Plasma was also
recorded in standing, crouch, prone, reload, weapon swap, full aim
and sprint replays. The geometry identified by the masking test
is part of the normal lower-body presentation.

The December 1 Discord report remains open. The reporter’s
screenshot requires a signed-in session, so the controlled
reproduction still needs to be matched to their image and setup.

[Four-weapon comparison](/home/goose/.cache/tfp-riggs-plasma-geometry.Eh7LagGm/plasma-crouch-comparison.png) ·
[Punisher Plasma mask sequence](/home/goose/.cache/tfp-riggs-plasma-geometry.Eh7LagGm/crouch-mask.mkv) ·
[Visibility receipts](/home/goose/.cache/tfp-riggs-plasma-geometry.Eh7LagGm/plasma-geometry-measurements.json) ·
[Discord report](https://discord.com/channels/1555635878775361606/1574781605258469456/1577364418017103976)

## RC3 in-room armor change with a fitted Adjudicator

Riggs' Room, 120° hip FOV, regular rig and Animated Arms on. The
BR-14 Adjudicator used the Vertical Grip. The same diver changed from
B-01 Tactical to SR-18 Roadblock while crouched and holding the rifle,
then changed back. Both kit changes were applied in-game. The isolated
profile's save and backend profile were byte-identical across each
change. The normal devnew profile was byte-identical throughout the
isolated gameplay check.

The 15° crouch adjustment persisted on both sides of each kit change
and across all 219 driven draws of a full crouched reload. An
interrupted reload followed by a sidearm swap and return left the
Adjudicator at 28 loaded, then the full reload brought it to 31.
The next burst took it to 29. The fitted-grip wrist reached within
1 mm of its solved target about 360 ms after the final logged reload
exit. During the next crouched pan and strafe, 240 driven draws had a
median target gap of 4.35 mm and a maximum of 9.28 mm.

The new shoulder geometry is visible before the first weapon swap.
It fills the lower-left of the view, with the hand and rifle still
visible. The same obstruction appears on return to B-01 and clears
after the next swap in both directions. This corrects the Round 83
interpretation that the game draws no arm during that interval. The
appearance rows changed immediately, and the collar pass refused
their replacement pieces until a swap. The existing trace does not
identify which ownership check refused them. Reproduce the ordinary
ship armory flow and inspect the replacement pieces' parent and
external pose matrices before changing the collar pass.

[Recording](/home/goose/.cache/tfp-rc3-armor.fODulp3r/rc3-armor-reload.mp4) ·
[Armor transition frames](/home/goose/.cache/tfp-rc3-armor.fODulp3r/rc3-armor-comparison.jpg) ·
[Timeline, ammunition and grip measurements](/home/goose/.cache/tfp-rc3-armor.fODulp3r/armor-timeline.json)

### Ship armory, then ordinary deployment

The cloned devnew profile equipped FS-05 Marksman from the normal
ship armory. The test profile's saved armor changed and the normal
profile's files matched their pre-test witnesses. With TFPV already
requested, the ship kept the third-person view while the weapon
was holstered. The deployed diver wore Marksman (kit `58dbdacd`) and
still held the primary from the loadout.

On the first armed gameplay frame, the log placed both undergarment
arm units on the first-person rig. It recorded three collar writes
with no refused pieces, before any weapon swap or test loadout call.
The obstruction from the in-room armor change did not appear in that
initial view. The two paths exercise different rig lifetimes. The
ship equips before the armed rig is attached, while the room test
replaces pieces on an already active rig.

The follow-up crouch and reload are unqualified in this mission. The
harness's call to resolve the Liberator's customization stopped before
a test rifle was spawned. The dump records an access violation at
`helldivers2.exe+0x66d646`. The exact cause is unclassified. For the
next mission pass, equip the weapon and attachments in the armory
before deploying. The transaction restored the original mod files
and returned the normal profile to the ship on 0.7.0.

[Armory equip](/home/goose/.cache/tfp-rc3-ship.7RASg9QP/marksman-ship-armory.mp4) ·
[First armed deployment](/home/goose/.cache/tfp-rc3-ship.7RASg9QP/marksman-first-deployment.mp4) ·
[Applied kit and original loadout](/home/goose/.cache/tfp-rc3-ship.7RASg9QP/mission-armor-proof.json)

### Fitted Liberator in a regular mission

A fresh RC3 session fitted the Vertical Foregrip in the ship armory,
equipped FS-05 Marksman, and deployed into a solo Trivial terminid
mission. The diver kept the active 2× tube red dot and extended
magazine. A read-only unit check after deployment matched the
13-node grip and 18-node magazine to the Liberator held by the local
diver. Both attachment units used the rifle's pose matrices. The
test used the armory loadout throughout.

At 120° FOV, the 15° crouch pose stayed in effect through all 233
driven draws of a full tactical reload. A sidearm swap interrupted
the first attempt and the Liberator still held 42 rounds when it
came back. The full reload restored 46 including the chamber and
the follow-up burst left 44. After the last logged reload exit the
left wrist reached within 2 mm of its target with both arms fully
planted in 344 ms, for at least ten consecutive draws.

Both arms were planted on all 238 sampled draws in the pre-reload
pan and strafe and all 247 draws in the post-reload pan and strafe.
The support wrist's maximum target gap was 3.80 mm before reload
and 5.86 mm afterward. Full aim held the neutral knee pose. The
adjustment returned at the hip and eased to neutral when standing.

There was no visible shoulder obstruction in this mission sequence.
The deliberate mid-rig armor change remains a separate repro.
Use the normal armory route to qualify deployed weapon fittings
while the live harness customization crash remains unclassified.

[Mission recording](/home/goose/.cache/tfp-rc3-mission.2lwguS92/liberator-mission-reload.mp4) ·
[Mission frames](/home/goose/.cache/tfp-rc3-mission.2lwguS92/mission-contact-sheet.jpg) ·
[Armed units and measurements](/home/goose/.cache/tfp-rc3-mission.2lwguS92/mission-armor-proof.json)

### Live redress changes the sleeve links

With RC3 and the fitted Adjudicator at 120° FOV, applying Roadblock
changed all four sleeve references while the avatar, first-person
rig and held rifle stayed the same. The new units were children of
the body and used its pose matrices. The game kept them there until
the next weapon swap, then moved those same units to the rig and
its matrices. The reverse change to B-01 showed the same sequence.

Both poses use the same collar joint names. On the body, the
collar sockets are 28 and 65. On the rig, they are 59 and 60.
Across both kits, every external link retained by the rig matched
the body joint name. Each sleeve lost two external links when the
game moved it to the rig. They were the two spine links at body
sockets 21 and 26. A read of the mounted B-01 sleeves proved those
nodes switched to mode 0 with world-space pose records.

An isolated build lowered the three undergarment collar joints by
7 cm in body space with zero refused pieces. The shoulder was still
in view. A second build also lowered the four body-mounted spine
anchors. At 7, 15 and 30 cm, all seven local displacements matched
the requested distance, and the shoulder still obstructed the
lower-left. The same sleeves cleared the view after their native
rig attachment. These experiments were removed from the release
branch. The result points to the sleeve's whole attachment pose.
A replacement needs to match the native rig attachment, including
the two spine nodes, while preserving the visible hand and the
game's ownership of the armor.

[RC3 attachment trace](/home/goose/.cache/tfp-rc3-sleeves.x0j7AAO2/sleeve-ownership.json) ·
[Collar-only comparison](/home/goose/.cache/tfp-body-sleeves.Tz4KMnGh/body-collar-comparison.jpg) ·
[Collar and spine comparison](/home/goose/.cache/tfp-spine-sleeves.ovHmabZW/body-spine-comparison.jpg) ·
[Displacement measurements](/home/goose/.cache/tfp-spine-sleeves.ovHmabZW/spine-proof.json) ·
[Native B-01 spine link state](/home/goose/.cache/tfp-spine-sleeves.ovHmabZW/ordinary-rig-spine-links.json)

### Isolate the obstructing sleeve before the weapon swap

In Riggs' Room, RC3 applied Roadblock while crouched at 120° FOV
with the fitted Adjudicator held. Each group was hidden separately
in the camera pass and then restored. The comparison used the
same held rifle, rig and armor throughout. The left undergarment
sleeve at appearance layer 1, slot 6, removed the foreground
obstruction on its own. Its default meshes all came back on
restoration, along with the obstruction. Hiding the right sleeve
or the outer arm shells left the obstruction in place. The torso
and shoulder passes were already hidden during this check.

The left sleeve also carries the visible cloth between the hand
and the elbow. With it hidden, the hand and forearm shell looked
disconnected. The ordinary weapon swap reattached that same
sleeve and produced a continuous forearm in the view. A whole-unit
mask is unsuitable for the period after a live armor change. The
existing short mask for the weapon swap covers a different
transition.

A draw-only sleeve pose can use the verified name mapping from
the body joints to the rig. It needs to reproduce the native
attachment pose, including the case where the rig has no link for
a body's spine joint. It also needs to recheck sleeve identity
before using a previous frame's skin palette, since a redress
changes the appearance units without changing the rig or weapon.

[Layer comparison](/home/goose/.cache/tfp-sleeve-layers.MnUXm15l/armor-layer-comparison.jpg) ·
[Recorded mask sequence](/home/goose/.cache/tfp-sleeve-layers.MnUXm15l/armor-layer-sequence.mp4) ·
[Camera and mask readback](/home/goose/.cache/tfp-sleeve-layers.MnUXm15l/armor-layer-phases.json)

### Draw-only pose for the body-mounted sleeves

The experimental `redress_skin=on` switch in `shake_try.txt`
uses the existing skin palette submission for planted arms. It
matches each replacement sleeve's named body anchors to the rig,
keeps each bone's native offset and scale, and uses the rig's
drawn pose. The two spine links lack a matching rig joint and keep
their native pose. The normal collar spacing still applies to
the undergarment layer. The test changes the worker's skin
matrices and leaves the game-owned scene graph alone.

Before reusing the palette, the scene rechecks the local body,
the current appearance slots, the sleeve generation and world,
the parent and external matrices, and the links and node count.
A normal weapon swap moves the same sleeve to the rig. From then
on it uses the existing rig path. Body-mounted meshes keep the
ordinary camera pass and are not hidden.

In Riggs' Room, RC3 with the prototype loaded wore Roadblock and
held the fitted Adjudicator at 120° FOV. At a matched pitch and
with the camera positions within 5.5 mm, the obstruction was
present with the switch off, cleared with it on, and returned
when switched off again. The sleeve, bracer and support hand were
visible in the corrected frame. The same four references were
still parented to the body before the swap. The session logged
3,172 worker messages refilled for body-mounted sleeves. The clip
also records a short turn and strafe with the switch enabled,
followed by the native weapon-swap attachment. Of the 75 matched
external links across the four sleeves, 72 retained their local
position within 0.01 mm. The three collar links moved about 70 mm,
matching the existing wide-FOV correction on the rig.

The switch is opt-in. This proves the ready hip pose on the
regular rig. Aim, reload and other paths outside planted carry
still need their own qualification before enabling it by default.

[On/off gameplay comparison](/home/goose/.cache/tfp-remounted-sleeves.y8LYwjpU/sleeve-render-trial.mp4) ·
[Matched frames and native swap reference](/home/goose/.cache/tfp-remounted-sleeves.y8LYwjpU/sleeve-render-comparison.jpg) ·
[Unit ownership and camera positions](/home/goose/.cache/tfp-remounted-sleeves.y8LYwjpU/sleeve-ownership.json)

[Offsets before and after native reattachment](/home/goose/.cache/tfp-remounted-sleeves.y8LYwjpU/matched-joint-native-offsets.json)

### Aim and reload with sleeves still attached to the body

The experimental remount now also publishes a sleeve-only palette
from the normally evaluated first-person arm pose. It uses the
same worker refill as planted carry. The worker can use the sleeve
palette during aim and reload when the scene proves the same local
rig, ready weapon, world, pose arrays and sleeve ownership. The
planted rig palette keeps its stricter ready-carry gate.

In Riggs' Room, the BR-14 Adjudicator with a verified Vertical
Grip kept the same rifle and first-person rig while Roadblock
was equipped at 120° FOV. The same four sleeves stayed attached
to the body through hip, shoulder aim, full ADS with a short pan,
and a tactical reload. The recording shows the lower-left shoulder
obstruction with the switch off and the clear, continuous sleeve
with it on. Frames around ADS exit and the magazine exchange show
the arm following the action without the shoulder obstruction
returning. A weapon swap then moved the four same sleeves to
their native rig attachment.

The rifle went from 30 rounds chamber-inclusive to 26 after the
burst and 31 after the reload. The reload flag was present in 218
driven draws. The trace measured ten consecutive fully planted
draws within 2 mm of the grip, beginning 376 ms after the last
reload-flagged draw. The first fully planted pose measured 0.43 mm
from the target. During sustained action the worker reported
476–480 sleeve refills per one-second reporting window. This
experiment still uses the opt-in switch. Before making it the
default, exercise it with a second armor and verify the packaged
build after a fresh launch.

[Gameplay recording](/home/goose/.cache/tfp-remount-actions.moyGUdFZ/sleeve-actions.mp4) ·
[Aim and reload comparison](/home/goose/.cache/tfp-remount-actions.moyGUdFZ/sleeve-actions.jpg) ·
[Reload and ADS exit frames](/home/goose/.cache/tfp-remount-actions.moyGUdFZ/sleeve-regrip.jpg) ·
[Timing and refill receipt](/home/goose/.cache/tfp-remount-actions.moyGUdFZ/action-draw-proof.json) ·
[Sleeve ownership trace](/home/goose/.cache/tfp-remount-actions.moyGUdFZ/sleeve-ownership.json)

### RC4 ships the remount enabled by default

The body-mounted sleeve path now checks for a matching body pose
array before reading the evaluated rig pose. A regular rig whose
sleeves are attached normally skips that read in the aim and
reload path. The diagnostic switch can still disable the remount
temporarily for a comparison.

A fresh launch of the packaged RC4 DLL reproduced the reverse
armor change with the same fitted Adjudicator at 120° FOV in
Riggs' Room. The test first wore Roadblock with its sleeves attached
to the rig, then equipped B-01 Tactical without a weapon swap.
Before any comparison override was written, the four B-01 sleeves
were attached to the body and drew in the corrected pose. Turning
off the remount reproduced the lower-left shoulder obstruction.
Removing the override cleared the view again. The same four
body-attached sleeves remained clear through shoulder aim, full ADS
and the left hand's reload motion. A subsequent weapon swap moved
those same sleeves onto the rig.

The tactical reload went from 26 to 31 chamber-inclusive rounds
after a four-round burst. The first of ten fully planted draws
within 2 mm of the grip was 336 ms after the last reload-flagged
draw. The first fully planted frame measured 0.38 mm from the
grip. The arm-drive suite passed 2,812,649 checks and the replay
suite passed 2,818,538 checks on all 120 recorded frames.

[RC4 bundle](/home/goose/Projects/HellForge/Backports/true-first-person/work/release/True-First-Person-0.7.1-HellForge-25480438-RC4.zip) ·
[Fresh-launch loader receipt](/home/goose/.cache/tfp-rc4-b01.Dp7DlAIq/bundle-loader.json) ·
[B-01 gameplay recording](/home/goose/.cache/tfp-rc4-b01.Dp7DlAIq/sleeve-actions.mp4) ·
[Comparison frames](/home/goose/.cache/tfp-rc4-b01.Dp7DlAIq/sleeve-actions.jpg) ·
[Reload and ADS exit frames](/home/goose/.cache/tfp-rc4-b01.Dp7DlAIq/sleeve-regrip.jpg) ·
[Timing and refill receipt](/home/goose/.cache/tfp-rc4-b01.Dp7DlAIq/action-draw-proof.json)

### RC4 regular mission qualification

A fresh HellForge session loaded the exact RC4 bundle and deployed
from the normal ship into a solo Trivial Terminid mission. Riggs'
Room was absent in this session. The 120° field of view came from
the regular locked-view setting. The ship armory fitted the AR-23
Liberator with the Vertical Foregrip, 2× tube red dot and extended
magazine, and equipped FS-05 Marksman. The unit graph confirmed
the foregrip and magazine belonged to the equipped rifle and used
its pose matrices after deployment.

Both arms stayed planted on all 237 sampled draws while panning
and strafing before the reload and all 247 sampled draws after it.
Swapping to the sidearm interrupted the first reload and preserved
the 42 rounds in the Liberator. The completed reload restored 46
chamber-inclusive rounds, and follow-up fire left 44. The 15°
crouch adjustment held across all 233 driven reload draws. Full
aim held the neutral knee pose, and the crouch adjustment returned
on exiting aim and eased to neutral on standing.

The 60 FPS recording shows the support hand releasing for the
magazine exchange, returning to the grip and staying planted
during the short pan and strafe. The first of ten consecutive
fully planted draws within 2 mm of the grip was 294 ms after
reload exit. There was no visible shoulder obstruction in the
recorded transitions. The normal mission and the isolated
Roadblock/B-01 redress tests qualify the regular rig for 0.7.1 on
HellForge build 25480438.

[RC4 loader receipt](/home/goose/.cache/tfp-rc4-mission.ARs9hxci/bundle-loader.json) ·
[Mission footage](/home/goose/.cache/tfp-rc4-mission.ARs9hxci/liberator-mission-reload.mp4) ·
[Regrip frames](/home/goose/.cache/tfp-rc4-mission.ARs9hxci/liberator-regrip-frames.jpg) ·
[Loadout and draw measurements](/home/goose/.cache/tfp-rc4-mission.ARs9hxci/mission-armor-proof.json)

### RC58 stim and crouch check

Riggs’ Room loaded the DLL extracted from the published RC58
upgrade archive. The regular rig used the fitted Adjudicator in
the SR-64 Cinderblock kit, with Steady Arms and grip alignment enabled. A sprint
preceded both stims. The first take started at the hip at 90° FOV
and the second started in shoulder aim at 120°. Both asserted native
stim mask `0x40`. The rifle returned to the first-person rig about
935 ms after the mask first appeared. The handoff trace showed a
34 ms interval in camera kind 4 before returning to kind 6 in each
take. The recorded return showed the rifle and hands drawing together.

Looking down about 25° while crouched at 120° showed a dark shape left
of the forearm. A fresh RC58 session masked the two left-leg appearance
units and the shape disappeared. Masking the right leg or hips kept
the shape visible. All seven original body-mesh visibility records
were restored and checked. The ordinary crouch clip at the same field
of view logged 77 adjusted draws and 77 restores.

The reported combat pose remains open. The original screenshot
requires Discord sign-in and its build, fittings and exact action
are unknown. The local mesh test identifies the low crouch silhouette.

[90° stim handoff frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc58-combat-geometry.TcOjUeCZ/stim-90/handoff-frames.jpg) ·
[120° stim handoff frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc58-combat-geometry.TcOjUeCZ/aim-stim-120/handoff-frames.jpg) ·
[Crouch mesh comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc58-crouch-mesh-retake.kGyzVtZi/mask-comparison.jpg) ·
[Visibility receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc58-crouch-mesh-retake.kGyzVtZi/mesh-mask-receipt.json) ·
[Combat report](https://discord.com/channels/1555635878775361606/1574781605258469456/1578860015870152887)
