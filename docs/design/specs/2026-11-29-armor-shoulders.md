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

## In the game

See the section below (filled in after the live run).
