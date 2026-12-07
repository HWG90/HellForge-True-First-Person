# Aim test (round 20c)

One game run that answers what both round 20 aiming fixes were guessing at: whether the unzoom gate flips in full
aim, what each scope zoom level does to the sight distance and the depth, and whether the field-of-view value the mod
is handed lags the lens. Everything is read from the `Aim:` lines in the mod's log. The design and what each answer
decides: `docs/design/specs/2026-11-22-locked-view-design.md` "Round 20c".

What this build changes by default: nothing you can see in full aim. Aim field of view is the game's zoom and Sight
distance in aim is 0, so full aim looks as it did on feel.51, a saved ADS placement included: the near clip follows
the gun only while Sight distance in aim is above 0 or the placement editor is open on its ADS action. The placement
editor now works while aiming.

## Before you start

- Settings: Field of view lock on, Aim field of view "The game's zoom", Sight distance in aim 0. Keep the rest as you
  play.
- Weapons: a scoped rifle with a scope range setting (the R-4 Hyena if you have it, else another one with 25 / 50 /
  100 m ranges), the LAS-5 Scythe (iron sights), and a pistol.
- Write down roughly the time you start each part. The log is
  `logs/sessions/<newest folder>/mod-goose.true-first-person.log` in the HellForge folder.
- Quit the game between the passes below: test files are read only when the game starts.

## Pass A: without `zoom_steady.txt` (the default)

Make sure there is no `zoom_steady.txt` beside the DLL. Sight distance in aim stays 0.

1. **Scoped rifle, in the open** (nothing within 5 m in front of you). For each scope range, 25 m, then 50 m, then
   100 m:
   - aim and hold still for 5 seconds, then let go;
   - aim, and while aiming change the range once up and once down, holding 2 seconds after each change.
2. **Scoped rifle, at a ledge or a wall.** Stand within a metre of a rock edge or wall, facing it. At 50 m and at 100 m:
   aim for 5 seconds; then aim at open ground and slowly turn until the wall is right in front of the scope, and back.
3. **Aim taps.** With the scoped rifle at 100 m: ten quick aims, each well under half a second.
4. **Scythe and pistol.** Aim each for 5 seconds.
5. **The editor in aim.** With the scoped rifle, aim and keep holding aim, press Page Up. Drag the weapon left and
   right, scroll the wheel both ways. Note whether the aim stays while the editor is open. Save. Close the editor, let
   go of aim, aim again: is the change still there? Then open it in aim again, move it, and cancel: it should go back.
   (If you do not want to keep the saved change, move it back in the editor and save again.)

## Pass B: with `zoom_steady.txt`

Quit, put an empty file named `zoom_steady.txt` beside the DLL, start the game. The log says
`Test: zoom_steady.txt: ...` at the start. Repeat steps 1 to 3 of pass A. Say whether the view in the scope looks
steadier, the same, or worse than in pass A, and whether anything pops when you change the range or come up to the
wall. Then quit and delete `zoom_steady.txt`.

## Pass C: Sight distance in aim

Without `zoom_steady.txt`. In the menu set Sight distance in aim to 15. Repeat step 1 (all three ranges, with range
changes while aiming) and step 4. Say whether the scope comes closer, whether anything jumps when the range changes,
whether part of the sight or scope is cut away, and whether arms or body come into view. Set it back to 0 afterwards
(or keep the value you liked, and say which).

## Send

The mod log of each pass (the session folder of each start), `locked_view.json`, and what you noticed with the times.

## What the `Aim:` lines should read

Find them with `grep -n "Aim:" mod-goose.true-first-person.log`. Each aim gives an `in` line once it has settled, a
`changed` line when the range, the sight, the editor or a setting changed, a `second` line every second, and an `out`
line at the end. A quick tap gives only `Aim: out after 0.x s (a tap: not settled)`.

Before the `|`, what is on screen now; after it, the frames since the previous `Aim:` line. In pass A:

| Field | Expect | What it tells |
| --- | --- | --- |
| `fov X shown Y` | X changes with each range; Y equal to X (with Aim field of view the game's zoom) | the game's zoom per range |
| `sight S m (near clip)` | one value per range, e.g. 0.22 / 0.35 for two ranges; the Scythe about 0.173; the pistol "not known" | the game's sight distance per range |
| `wanted 0.000: pull 0.000, closer 0.000` | all 0 in passes A and B | the sight distance is off |
| `depth D m` | one value per range | the game's own gun depth |
| `editor closed` / `open on "ads"` | `open on "ads"` during step 5 | the editor works in aim |
| `aim-in T ms` (round 42) | 180 unless Aim-in time was changed | the Aim-in time the view used (0: in aim in one frame) |
| `gate set N of M noted, changed K times` | **the main question.** In the open: N and K 0 means the gate does not flip in full aim. At the wall: N close to M (a long set stretch, the game's own unzoom), K small | whether the shake is the gate |
| `optic target A-B deg (xP-xQ of T)` | one value per range (A = B), magnification P = Q, e.g. x3 / x6 / x12 | the optic's zoom levels |
| `game/lens xF-xG` | F = G to 3 or 4 places, even at aim-in and range changes | the value is this frame's (no lag); a spread that comes with gate changes means it lags a frame |
| `corrected C` | 0 in pass A and C; above 0 in pass B only while the gate flips | the zoom-shake hold acted |
| `step S %` | small while holding still; larger at range changes | how much the zoom jumped between two frames |
| `rig depth L-H m (n), step s m` | L = H and s near 0 while holding still | whether the eye moved along the view |

The `out` line lists each range seen: `zoom levels (game fov: sight m, depth m, optic): 30.8: sight 0.220, depth
0.270, optic 30.00 deg x3.00; ...`. That per-range sight and depth is what the Sight distance in aim needs. A wide
entry with no optic, seen after standing at the wall, is the game's own unzoom, not a range. The `out` line files each
range under the game's field of view as sampled once a tick, so while the gate flips a range can land under the gate's
wide value (x6 filed as 24.0 instead of 15.0); its sight and depth are still that range's. Which ranges there are,
read from the `second` lines' `optic target`.

In pass C, per range: `wanted 0.150`, `closer` = sight - 0.15 (at most 0.25), `near clip` about 0.15 (never under
0.05). During a range change the `second` lines' `closer` should change smoothly, with `depth`, not in one jump.

In pass B: `corrected` above 0 only in seconds where `changed K times` is large; `step` lower than pass A's at the same
range if the gate flips. If the gate never flips, pass B looks like pass A and that is the answer.

## The harness (round 26)

The harness now runs the aim test itself, without a player. Until round 26 it never reached full aim: its right
button gave the game's shoulder aim only. In the 26 harness soak logs 8 to 34 there are 1,332 `Motion: action=aim`
lines and 538 `shoulder=1`, but 1 `State: aim in`, 1 `View:` second with `ads=1` and 0 `Aim:` lines. The user's own
log 31 has 13 `State: aim in`. Full aim (the sights on the eye) is the game's other aim mode. On PC you switch to it
with the middle mouse button while holding aim: the game's "switch aim mode" binding, which the mod's aim watch
calls the aim-mode button (`src/wire_action.h`). No harness script pressed it. The right button did reach the game;
the shoulder aim shows that. Holding it longer would not have helped either: the phases held it 0.7 to 1.5 s.

How a full aim is played now (`tools/harness/aim.py`, `full_aim()`):

1. `down right; keep right; wait 0.35`: raise the aim. `keep` leaves the button down when the input helper ends.
   Before, each helper let go of everything it held, so an aim could not last across two runs.
2. `click middle`: switch the aim mode.
3. Read the mod's log for up to 1.5 s until it says `State: aim in`. If it does not, press the middle button once
   more: if the game remembered first person for this weapon, the first press took the aim out of it. Two presses
   without it means the phase fails with "the game did not go into full aim".
4. The phase's action in full aim (a shot for aim-fire, a walk for aim-walk, the zoom for aim-scope-zoom), then the
   hold: 2 s for aim-full.
5. `up right`. The button is let go even if the action or the input fails, and `Input.close()` lets go of anything
   still kept.

Phases (`tools/harness/matrix.py OUT_DIR PHASE ...`):

| Phase | What it does | Passes when |
| --- | --- | --- |
| `aim-full` | full aim, then 2 s | the camera judge passes, `State: aim in` came, no `State: aim out` before the harness let go, an `Aim: in` line, an `Aim: out after` at least 2.0 s |
| `aim-scope-zoom` | round 30: full aim, then the scope's range the game's way on PC: hold R (the weapon functions menu), the mouse wheel up one notch, let go of R (`aim.ZOOM_STEP`); each range, the last too, held 2 s in full aim after R is let go (the menu shut), up to 4 steps or until the field of view comes round to the first. Where no step changed it, the same steps before aiming, each followed by a full aim of 2 s | as aim-full (2 s), at least two zoom levels in the `Aim:` lines, and every step where the zoom changed (in aim, or before aiming) held in full aim; a loss of full aim in the in-aim steps does not fail the fallback |
| `dive-swap` | round 30, timing round 32: the primary up, the body stood up (z from prone, c from a crouch, until the log's `Motion: action=` is a standing one), the game's view, then a dive forward with a swap to the secondary D s after the dive key went down, D = 0.1, 0.15, 0.2, 0.3, 0.4 in turn until the log says `State: left the native view` with `Motion: action=dive` the last action before it; the primary back after each try and the body stood up after the last (`tools/harness/dive.py`) | the camera judge passes, a try left the game's view in the dive, and that leave's veiled `Trace:` rows carry `veil_head` |
| `aim`, `aim-fire`, `aim-walk`, `pistol-aim` | as before, but in full aim | as before, and as aim-full with their own hold |

The phase line prints `full aim after T s (N aim-mode presses)` or `NO full aim`, the `Aim:` lines counted by kind
and the zoom levels seen; aim-scope-zoom adds `range steps N: the zoom changed in aim` (or `before aim`, or `never
changed`) and the field of view after each step, `*` where it changed. `matrix.json` has all of it under `aim`, with
each step's sight and depth and its capture (`OUT/aim-scope-zoom-N.png`). The soak (`soak.py`) plays its aim actions
the same way, prints the same line for each, and its summary counts how many reached full aim. It leaves out
aim-scope-zoom. dive-swap prints `dive + swap: left the game's view with the swap D s into the dive (try N); K veiled
frames, the head lowest X m from the eye` and is under `dive` in `matrix.json`; the soak plays it too and its summary
gives the lowest head of all of them.

`python3 tools/harness/aim.py full` and `aim.py zoom` play one aim outside the matrix; `aim.py --log LOG` counts what
a log says of aiming (the numbers above). `dive.py` plays one dive + swap; `dive.py --log LOG` gives a log's veiled
rows and the lowest head (soak 36: 112 rows, lowest -0.223 m, a crouch; no dive among them), then every leave in a
dive with its own lowest head. Round 32: feel.54's soaks already have the head in a dive, from the soak's overlap
`down w; wait 0.2; key alt; wait 0.3; key 2` (the swap 0.41 s after the dive key; the view left 0.77 s after the
dive's line): -0.626 m (Stable, `tfp-soak-37.modlog` 10:04:58.182, 0.340 ahead) and -0.690 m (Bodycam, -38
10:24:38.160, 0.459 ahead). The soaks' dive-swap leaves came 1.1 to 1.5 s after the dive's line, near the
landing: -0.003 to -0.361 m.

Before aim-scope-zoom: have a scoped rifle with ranges as the primary (the R-4 Hyena, or another with 25 / 50 / 100
m) and the view on. With iron sights it fails with "one zoom level seen".

### What the next game run must show

Run `matrix.py OUT aim-full aim-scope-zoom aim aim-fire pistol-aim dive-swap` with a scoped rifle as the primary
(dive-swap ends with the primary in hand).

- aim-full: `full aim after` about 0.4 to 1.0 s with **1** aim-mode press. In the log, after `State: aim in`: View
  lines with `ads=1`, `Motion: action=ads`, one `Aim: in`, one or two `Aim: second`, `Aim: out after 2.x s`, and no
  `Aim: release not kept`. If it always takes **2** presses, the game remembers the aim mode per weapon (the profile's
  `remember_aim_mode`): say so here and start with the second press's state. **NO full aim** after both presses means
  the middle button is not the aim-mode binding in this profile, or the game does not hear it. Then check that
  `drive.py run "click middle"` pings or marks anything in the game.
- aim-scope-zoom (round 30; round 26's arrow keys never changed the zoom): `the zoom changed in aim` or `before
  aim`. Write down which here. Expect one field of view per range (two or three) and the `Aim: out` line listing each
  with its sight and depth, and look at the step captures: the reticle or the range shown should change with each
  step. Then the gate's `changed K times` at each range confirms or kills the testers' "zoom shake at 50/100 m".
  - `full aim was lost while the scope's range was stepped` means holding R ends full aim; the before-aim steps
    then show whether the range is set outside the sights. Where they change the zoom the phase passes and that
    note is under `in_aim_notes`.
  - `the zoom never changed` with `seat_moved` steps (the sight or depth moved) means the range changed and this
    weapon's field of view does not follow it: a zeroing, not a zoom. Try a scope that really magnifies.
  - `the zoom never changed` and nothing moved, with captures that look the same: the wheel did not reach the menu.
    To see the menu: `drive.py run "down r; keep r; wait 1"`, `drive.py shot menu.png`, then
    `drive.py run "wheel 1; wait 0.5"`, `drive.py shot menu2.png`, `drive.py run "up r"`. If the game's aim is on
    tap, not hold, set it to hold and run again.
- dive-swap: `left the game's view` and the head's lowest point. Round 26 estimated 0.55 m below the eye in a dive;
  feel.54's soaks measured -0.626 and -0.690 m at 0.77 s into a dive (above). Write the matrix's number here, and
  which delay left. The phase line lists each try: `D s dive L s left at T s` (the dive's length and the leave, both
  from the dive's `Motion:` line) or `D s no dive`.
  - `no dive in the try` means the dive key was not heard as a dive: look at each try's `stood` in `matrix.json`.
    feel.54's tries 2 and 4 began prone and their dive key stood the body up instead (round 32's cause).
    `the body could not be stood up` means neither z, c nor the dive key brought a standing `Motion:` line.
  - `the view was left after the dive, not in it` with `left at` past the dive's length means the game held the swap
    until the landing (feel.54: 1.0 and 1.3 s, the gun leaving the hands 0.53 s after `action=prone`).
  - `the game's view never left` after five tries means the swap is held through at every delay; try it after a
    sprint, or swap to the support weapon (`key 3`).
- The aim phases pass with the view in first person the whole time (`+0 missed`). This is the first harness run of
  the Aim field of view and of the near clip in full aim, so judge their captures too.

Not done by the harness: the editor in aim (step 5 of pass A; it needs the placement editor's mouse drags), passes
B and C (a test file and a menu change, each needing a restart of the game).

## Saved Normal aim on the Liberator

Mission 37 used the briefing's AR-23 Liberator at 90° Bodycam and 60 FPS.
Before launch, a temporary copy of its saved Normal aim placement set
the right offset to 20.75 cm and the vertical offset to −7.50 cm.
Holding the default Aim input selected that exact weapon-specific
placement and the rifle visibly shifted outward. At the aim-mode
switch 1.472 seconds later, the game entered full aim and selected its
ADS placement. Releasing aim returned to Idle and its saved placement.
This run exercised reading and applying an existing saved placement.

[Aim transition footage](/home/goose/.cache/tfp-quasar-aim-retry.6nhuwtbl/liberator-normal-to-full-aim.mp4) ·
[Selected placement and action log](/home/goose/.cache/tfp-quasar-aim-retry.6nhuwtbl/aim-receipt.json)

### Editing Normal aim in the game

The editor previously opened on Idle when requested during shoulder aim.
In the first trial, opening Normal aim immediately and releasing the aim
button inside the editor left shoulder aim active. Now Page Up queues
Normal aim and the editor waits for the game to register the end of
shoulder aim before taking input.

Mission 428 used the briefing's Liberator at 90° Bodycam and 60 FPS.
The harness held shoulder aim, pressed Page Up, confirmed that the
editor was still waiting, and released aim. The Normal aim preview
then opened. Holding the right arrow moved the preview's right
offset from 7.59 cm to 20.38 cm. Enter saved that action for the
Liberator. The draft only reached the settings file when saved.
After the editor closed, the game settled at hip. A second aim cycle
applied the saved Normal aim offset and used the same ADS and Idle
placements as the original cycle.

[Before and after aim footage](/home/goose/.cache/tfp-normal-aim-release-edit.zp7snzqk/normal-aim-editor-comparison.mp4) ·
[Preview screenshot](/home/goose/.cache/tfp-normal-aim-release-edit.zp7snzqk/editor-normal-aim-preview.png) ·
[Editor and action receipt](/home/goose/.cache/tfp-normal-aim-release-edit.zp7snzqk/verified-editor-aim.json)

### Weapon round trip before aim release

RC54 session `abff3c4d92fd4e0fa3df711ae82b0b82` kept the queued edit
after a Page Up request in shoulder aim, a switch to the sidearm, and
a switch back to the same fitted Liberator. Native samples showed
shoulder aim held with the sidearm equipped. The old request opened
on Aim release.

The candidate in session `7b1195c623d44fc99f0b8ed5bfd78ebb`
cancelled when the sidearm became the first-person target. The
cancellation landed within one observer sample of that handoff in
each Steady Arms setting. Returning to the Liberator and releasing
Aim left the editor closed. A fresh Page Up request opened after
Aim release in both takes, and Escape dismissed it without saving.

[RC54 input receipts](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/editor-roundtrip-rc54-control.h0sxpp6T/liberator/steady-on-roundtrip/events.json) ·
[Native aim and editor timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/editor-observed-swap-live.jqmr18U5/editor-roundtrip-comparison.json) ·
[Matched weapon-swap footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/editor-observed-swap-live.jqmr18U5/shoulder-editor-roundtrip-comparison.mp4)

### Return to Normal aim while Aim stays held

In Riggs’ Room, the regular rig at 90° Bodycam used an AR-23 Liberator
with a verified Vertical Grip. Page Up queued the Normal aim editor
until the game registered the aim release. Saving moved the weapon’s
Normal aim right offset from 7.59 to 17.91 cm. The exact saved
placement appeared on the next shoulder aim hold.

With Aim still held, the first aim-mode press selected ADS. The
second returned to the same saved Normal aim within that hold.
The sequence also selected the correct placements while entering
and leaving shoulder aim in a turning strafe. In the standing
comparison, the drawn receiver moved 104.1 mm to the right before
scope entry and 102.5 mm after returning to shoulder aim. The
settled scoped draw differed by 0.1 mm on that axis. Releasing Aim
returned to the same saved Idle placement in both cases.

[Side-by-side comparison](/home/goose/.cache/tfp-riggs-regular-aim.NzPnUQ3O/fitted-liberator-normal-aim.mp4) ·
[Editor and draw measurements](/home/goose/.cache/tfp-riggs-regular-aim.NzPnUQ3O/verified-fitted-aim.json)

The tested build was installed locally. A fresh HellForge launch loaded
the verified DLL and reached the ship with focus on DP-1. The original
placement and camera configuration passed their checksum checks.

[Loader receipt](/home/goose/.cache/tfp-normal-aim-release-edit.zp7snzqk/promotion/promoted-loader.log) ·
[Installed checksums](/home/goose/.cache/tfp-normal-aim-release-edit.zp7snzqk/promotion/promoted.sha256)

### Weapon swap before releasing Aim

In Riggs’ Room session `5caedd85f7984844b339ba1fddbe625a`, Page Up queued Normal aim on a fitted Liberator. Switching to the sidearm before releasing Aim cancelled that request. Returning to the same Liberator and repeating Page Up followed by aim release opened its placement editor. The recording shows the editor on the second take. The harness used an unrecognized key name for its final Escape command, so that run verifies cancellation on swap and reopening on the rifle. Manual dismissal was outside the verified sequence.

Session `4cdbe871fc1447138746edb597b7ee88` exercised Escape on the published RC29 DLL. In the fitted Liberator's Normal aim editor, holding the right arrow moved the displayed right offset from about 7.6 cm to 18.1 cm. Escape closed the editor. Reopening it on the same rifle showed the original offset again. Escape closed it a second time. The settings file matched its initial bytes after each dismissal and the game retained focus.

### RC55 release from shoulder aim at 30 FPS

Riggs’ Room session `4d8cc063215a4dad926e200e09104f39` loaded the
published RC55 DLL and used the fitted Liberator at the saved 90°
field of view. Both Steady Arms modes ran a standing Aim release,
a release while moving diagonally, and a release after switching to
the sidearm and back with Aim held. A fresh Page Up request also
opened after Aim release and Escape dismissed it without saving.

The same rifle stayed the first-person target during each measured
release. The foregrip moved 0.03–0.80 mm in the first draw after
normal Aim release. The largest subsequent draw steps were
31.49–33.07 mm, about 133 ms into the lowering motion. The measured
palm step relative to the foregrip stayed below 0.18 mm. Opening the
queued editor kept consecutive grip steps below 2.18 mm. An earlier
moving take produced a 152 mm change when the camera and rig
samples fell in different update phases. The recorded optic moved
23 pixels at that moment, in the same range as the other lowering
takes. The repeated capture agreed with the video.

The original RC29 clip used a different order. It released Aim on
the sidearm before switching back to the Liberator. RC55 repeated
that order with both Steady Arms settings. The queued editor
cancelled on the sidearm handoff, Aim released on that weapon, and
the Liberator returned to hip view. A large support-palm reposition
occurred at the start of the rifle draw. The reconstructed glove
was below the 720-pixel viewport on both affected draws at 90°.
Reprojecting the same poses at 115° put part of the glove inside
the viewport. That FOV was evaluated from the capture and still
needs a live comparison. The original weapon, ammo and settings
were restored.

[Shoulder release footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-shoulder-rc29-order.DZZ3MNp8/shoulder-release-comparison.mp4) ·
[Standing, moving and editor draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-shoulder-snap-retake.8HINTOqr/shoulder-return.json) ·
[RC29-order input and draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-shoulder-rc29-order.DZZ3MNp8/rc29-order.json) ·
[Glove visibility measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-shoulder-rc29-order.DZZ3MNp8/glove-visibility.json)

### RC55 rifle redraw at 115° FOV

The same Riggs’ Room session repeated the RC29 input order with a
temporary live override for 115° FOV. The native camera samples
confirmed 115° on both measured redraws. At 90° the reconstructed
glove remained below the frame at this handoff. At 115° the glove
entered the bottom of the picture, and its upper edge rose
90–95 pixels across one measured draw. The firearm was still in
its draw animation. The queued editor cancelled on the sidearm
handoff in both modes.

The early palm step persisted when the fitted-hand skin correction
was disabled. In an independent repeat, the paired first-person
rig and renderer samples showed a 22.3 mm game-evaluated palm step
and a 531.8 mm submitted palm step in the same rifle-grip frame
with Steady Arms off. The two shapes agreed on the latter draw.
With Steady Arms on, the evaluated palm did not move at the
measured handoff and the submitted palm moved 398.6 mm. The first
draw in that take straddled the camera transition.

The control disabled both Steady Arms and Align left hand to grip
while retaining the first-person camera. Its game-evaluated palm
again held position across the measured pair. The submitted palm
moved 402.1 mm and matched the evaluated pose on the latter draw.
The first draw included samples at both camera FOVs. These
comparisons reproduce the difference with the grip correction
disabled and identify the first submitted rig pose as the next
place to instrument. The live FOV override was removed. The saved
90° FOV and both enabled arm options passed byte checks, and the
original Adjudicator and its ammunition were restored.

[Quarter-speed redraw comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-shoulder-wide-fov.NMJrZXwR/wide-fov-redraw-comparison.mp4) ·
[Live glove projection](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-shoulder-wide-fov.NMJrZXwR/glove-visibility.json) ·
[Fitted-hand skin control](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-wide-fov-skin-control.fPZVQstN/rc29-order.json) ·
[Paired evaluated and submitted palms](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-wide-redraw-attribution.ddvsWuYv/attribution.json) ·
[Both arm options off](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-wide-native-control.5m2pRj67/attribution.json)

### Primary draw timing during the wide-FOV rifle redraw

The RC55 session repeated the original sidearm-release order at
115° with the same fitted Liberator. The observer used the
published DLL's matching symbols for the primary draw counter and
entry and return clocks. It paired the game-evaluated palm and
the CPU-side renderer palette in the same rifle-grip frame,
retaining samples only when the counter and clocks agreed on
both reads. The capture clock was bounded against observed
entry changes to within 0.10 ms in both baseline takes.

In both Steady Arms modes the first wide-FOV redraw still held an
earlier support-hand pose after the primary render call returned.
The renderer palette differed from the evaluated palm by
521.7–525.0 mm in the first samples, captured 0.34–0.56 ms after
the return. The evaluated palm moved about 22.4 mm across the
pair. The next primary return, 33.51–33.71 ms later, had the
current pose. This establishes that the mismatch survived a
primary render call. The exact skin message responsible has
yet to be traced.

The existing late skin refill test setting did not clear the issue
in both modes. With Steady Arms off at 115°, the palette still
differed by 529.7 mm just after one primary return and agreed on
the next. In the Steady Arms on take the stale sample occurred
before the wider FOV engaged, so the two late-refill takes do not
establish a consistent correction. The temporary test settings
were removed, and the original weapon, ammo and saved preferences
were verified after the run.

[Baseline primary-return timings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-render-boundary.QbEvOT23/primary-return-summary.json) ·
[Baseline paired pose samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-render-boundary.QbEvOT23/render-boundary.json) ·
[Late skin refill timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-late-refill.sf71HHw8/primary-return-summary.json)

### Skin worker packets during the RC55 rifle redraw

A read-only observer followed the fitted Liberator's rig and
foregrip graph IDs in the active scene pool at 115°. The scene
and pool checks bracketed each sample. Reading the active pool
captured rig wrist packets later in the draw animation. The
pool histories also retained packets in detached generations
while they passed to the renderer. The first stale draw
provided no matched wrist packet in these captures.

The queue-to-palette comparison used the rig's left wrist,
transformed into world space from the recorded grip and camera
matrices. In the first history capture, a worker packet sampled
on draw 86543 differed from that draw's rendered wrist by
146.759 mm. It matched all 56 sampled positions on draw 86544
to the trace's reporting precision. In the Steady Arms off take,
a packet sampled on draw 87337 matched all 58 positions on
draw 87338. Cueing the observation before the rifle-switch input
repeated the next-draw match in both arm modes. Across the two
history captures, eight distinct worker packets showed a clear
next-draw match.

The confirmed packet-to-palette delay occurs during the raise
and continues beyond the first wide-FOV discrepancy. A targeted
correction needs to account for that handoff before the renderer
consumes the first wide draw. These captures identify when the
observed worker packets became visible in the palette. They leave
the source of the first stale pose open. Original ammo, weapon,
arm options and FOV were restored.

[Active producer-pool samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-skin-messages.9P7WOwTN/skin-messages.json) ·
[Detached worker packet to palette matches](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-pool-history.kfgJ3tqV/worker-palette-timing.json) ·
[Pre-switch cue repeat](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-pool-handoff.bOKooLEc/worker-palette-timing.json)

### Producer-side wrist refresh trial

A trial updated the fitted Liberator's queued support-arm pose on
rifle redraw using the game-evaluated joints. In each of the two
115° takes, the first two attempts found no eligible graph update.
The third applied in both takes. The first completed wide draw
matched the evaluated wrist to the precision of the trace, with
Steady Arms enabled and disabled. The stock RC55 captures at the
same boundary measured a 522–525 mm gap.

The largest submitted palm step still measured 395–402 mm across
the earlier field-of-view transition. Glove projection at the
actual FOV moved from below the frame to y=708–709 on a 720-line
frame. The tested intervention therefore resolves the first wide
palette mismatch in those two takes. Further validation of the
visible entry and other rifle fittings is needed before release.
The published RC55 DLL and all saved settings passed byte checks
after restoring the Riggs’ Room harness.

[Paired palette timings and queue results](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-producer-trial.RENB1nKx/redraw-comparison.json) ·
[Trial glove projection](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-producer-trial.RENB1nKx/glove-visibility.json)

The first wide draw on RC55 also separated the worn glove wrist from
the submitted rig wrist by 520–524 mm, using 63 stable samples per arm
mode. The producer trial matched the wrists in all 63–64 samples per
mode. Across the following draw, the trial's shared visible glove
vertices still moved a median 88–95 pixels at 720p. The foregrip moved
124–140 mm and the ejection port moved 114–117 mm in the same camera
frame. Both draws sampled the evaluated wrist and the worn palette in
agreement. The rise continues with the rifle after the queue correction.
These results support refreshing the stale skin pose while preserving
the timing of the game's raise.

[Worn and rig wrist comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-producer-trial.RENB1nKx/worn-sync-comparison.json) ·
[Visible glove vertex motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-producer-trial.RENB1nKx/redraw-visibility-comparison.json) ·
[Foregrip and ejection port motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-producer-trial.RENB1nKx/redraw-mount-comparison.json)

### Repeat the refresh with a worn-piece producer

The first receiver-independent trial matched the wrists on the first
wide Liberator draw with Steady Arms off. With Steady Arms on, the
first producer pass found an arm piece packet before the rig packet.
The refresh waited for the rig packet and landed on the next draw,
leaving a 520 mm worn-to-rig gap on the first wide draw. Stock RC55
already matched on the first wide draw in two fitted Adjudicator
controls. Use the Adjudicator to check for a regression.

The revised trial uses the existing skin worker for the worn piece to
stage the missing support-arm nodes in the same producer generation.
Its queue fixture checks the previous refusal, a failed append leaving
the queue and palette unchanged, and a successful append containing
only the masked rig nodes. The native suite passed 867 checks.

[Receiver-independent Liberator trial](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-regular-redraw-matrix.YpUVCLPc/worn-sync-matrix.json) ·
[Stock Adjudicator controls](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-adjudicator-redraw-control.mzZKpYtV/worn-sync.json)

Trial `7789e42` ran four fitted weapon round trips in session
`923fba8784524fe0bc6a728a9642b616`. On the first completed 115° draw,
the evaluated rig, submitted rig and worn wrist agreed to trace
precision in both Steady Arms modes on the Liberator and Adjudicator.
The editor cancelled on the sidearm handoff and reopened after a new
request on the rifle in all four takes. The Liberator's next draw
moved the shared visible glove vertices by a median 80–87 pixels while
the rifle continued its raise. The broader native suite reported the
same eight retail camera comparison differences on the trial and its
baseline source, with byte-identical logs.

The harness returned to RC55 in Riggs’ Room on the original fitted
Adjudicator. The installed DLL and saved settings passed byte checks,
and the restored session sampled the native first-person camera with
both arm options enabled.

[Four-way wrist comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-missing-rig.OU1GZ1XW/worn-sync-matrix.json) ·
[Liberator redraw footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-missing-rig.OU1GZ1XW/liberator-redraw-comparison.mp4) ·
[Exact staged source patch](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-missing-rig.OU1GZ1XW/staged/source.patch)

### Moving reloads on the redraw trial

The same `7789e42` DLL ran seven Liberator and five Adjudicator reloads
at the saved 90° FOV in Riggs’ Room. Both movement axes were already
active before reload and continued through its end. The fitted rifles
covered partial and empty reloads, a direction reversal, held shoulder
aim on the Liberator, and a diagonal reload after a sidearm round
trip on each rifle. Both post-swap takes used Steady Arms off.

The glove met the replacement magazine on its first visible draw in
all 12 takes and held contact through seating across 83 visible draws.
Once the palm reached the foregrip, the greatest departure was 2.21 mm.
Nine matched takes returned within 3.4 ms of RC55. The Liberator
direction-reversal take returned 35.4 ms later, about one draw at
30 fps. The queue log recorded successful redraw refreshes before
both post-swap reloads. The active reload intervals had no refresh
attempts.

The cleaned release candidate `41ea322` retains the queue refresh
and its 867-check native queue suite. The full archive's three
unpacked mods imported into an isolated HellForge install, and the
TFP-only archive replaced RC55 in a separate install. Both paths
produced the same candidate DLL. This receipt covers the archive and
launcher import checks. The packaged DLL awaits the same live checks.

[Matched reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-reload-retake.ePg6vPUO/reload-regression.json) ·
[Liberator and Adjudicator footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc55-redraw-reload-retake.ePg6vPUO/moving-reload-comparison.mp4) ·
[Candidate package receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc56-redraw-release-candidate.xv3qM8JN/staged/receipt.json)

### RC56 packaged gameplay verification

[RC56](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.56)
was published as a prerelease from `41ea322`. The DLL imported
from the TFP-only archive loaded in Riggs’ Room session
`62395d0c491d43b08ef480f885bcb95a`. It kept the worn glove and
rig aligned on the first completed 115° redraw on the fitted
Liberator and Adjudicator, with Steady Arms enabled and disabled.
The four Normal aim placement requests cancelled on the confirmed
sidearm handoffs. A fresh request opened after each rifle returned.

At the saved 90° FOV, the same session ran four diagonal reloads.
Each rifle ran one ordinary reload and one reload after returning
from a sidearm. The glove met the replacement magazine on its first
visible draw and stayed with it through seating across all 28
visible draws. Maximum departure after foregrip contact was 2.13 mm.

Session `f163f18dd94f460cae1b1e3d279a30a8` used the same archived
DLL for the fitted Liberator casing check. In two diagonal bursts
with a direction reversal, all 20 casings matched the current port
at the observer's precision on their first submitted draw. Those
draws occurred 2.89–4.37 ms after the corresponding observed ammo
changes. The two bursts covered both Steady Arms settings.

Both published archives were downloaded again and matched their
staged checksums. The release tag resolves to the tested source
commit. The harness returned to RC55 in Riggs’ Room with the saved
settings and both arm options enabled. The restored first-person
session verified the fitted Adjudicator.

[Packaged gameplay evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc56-release-gameplay-check.5aNkzRrq/verified-release-gameplay.json) ·
[Casing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc56-release-casing-verification.o6TpPh7L/casing-score.json) ·
[Downloaded release record](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc56-release-gameplay-check.5aNkzRrq/published-release.json)

### RC56 diagonal reload retest

The DLL extracted from the published RC56 TFP-only archive ran nine fitted
Liberator and six fitted Adjudicator reloads in Riggs’ Room at 90° and
30 FPS. Movement began 650–800 ms before pressing Reload. The camera
samples confirmed both movement axes at the start and end of each
reload. The takes covered backward diagonals, empty magazines, a return
from the sidearm and Steady Arms on and off. The Liberator also tested
shoulder aim and two strafe reversals during one reload. The second
session used a fresh fitted Liberator after the ammo helper declined a
refill at the backward route's starting point.

The glove reached the replacement magazine on its first visible draw
and maintained contact through seating across all 105 sampled visible
draws. Once the palm returned to the foregrip, its greatest departure
was 2.61 mm. The RC4 comparison uses the same rifle fittings and
forward-right movement, with a 650 ms lead before Reload on RC4 and
800 ms on RC56. The RC4 control had about 98 mm of separation between
the glove and replacement magazine with Steady Arms enabled.

[Combined measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc56-diagonal-reload-matrix.mzrCJJPU/matrix.json) ·
[RC4 and RC56 footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc56-diagonal-reload-matrix.mzrCJJPU/diagonal-reload-comparison.mp4)

### Scope zoom at reload onset

The fitted Penetrator used its native 25.7° scope and a 120° hip view.
At 120 FPS in Riggs’ Room, RC56 stayed near 31° 100 ms into a reload
initiated from full aim. The rifle was already moving off the sight
line. With Aim held, RC56 crossed 80° after 563 ms. Releasing Aim after
pressing Reload brought that to 292 ms. Both loaded 46 rounds and spent
one spare. The ordinary aim-release control spent no spare.

Trial `b3f5feb` starts widening at the confirmed reload, using the
previously shown lens and a 225 ms ease in magnification. With the same
rig, the two trials crossed 80° after 151 and 142 ms. Peak coverage of
the visible orange receiver in the first 240 ms fell about 42–44% in
the matched footage. With Aim held after reloading, the scope settled
back to about 26° within 0.5 s on both builds. The ordinary aim-release
control reached about 96° at 100 ms on both builds.

The trial DLL repeated the actions at 30 FPS. Both reloads completed,
and the lens crossed 80° after 200 and 172 ms. Peak sampled magnification
change in the first 240 ms was about 36% between draws in both takes.
The trial stays out of the release while the zoom speed at that draw
rate is evaluated. The fixtures cover the scope exit, re-aim during
reload, and the disabled FOV lock.

The live trial’s extra request read also ran with the FOV lock disabled,
producing six differences in the retail differential test. Guarded
source `b9b99fb` passed all 639 helper checks and matched the RC56 FOV
differential output byte for byte. Its rebuilt DLL is staged for in-game
verification. The broader native suite stopped on the same eight
camera comparisons as RC56.

[Matched measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-lens-trial.twOqwlL5/reload-comparison.json) ·
[Receiver coverage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-lens-trial.twOqwlL5/orange-receiver-coverage.json) ·
[30 FPS trial measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-30fps.yaOZCnk0/reload-comparison.json) ·
[Half-speed 120 FPS comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-lens-trial.twOqwlL5/scoped-reload-comparison.mp4) ·
[Guarded build receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-lens-trial.twOqwlL5/guarded-staged/receipt.json)

### Pace the scope opening by magnification

Source `b3d6f1a` varies the ease duration with the magnification it has
to remove. The tested DLL used the same timings at either frame rate.
In matched 30 FPS Penetrator captures with a 120° hip FOV, the paced
build reached 80° in 234–235 ms. RC56 took 301 ms when Aim was released
and 568 ms when it was held. The 225 ms trial had about 36% peak
magnification change between sampled draws. The paced build measured
26% in each take. The separate aim-release control reached 80° within
3 ms of the matched RC56 control. Each completed rifle reload chambered
a round and consumed one spare. The fitted Liberator also completed
both reloads at 90°.

At 120 FPS, the same DLL reached 80° roughly 210 ms into either scoped
reload. The additional diagonal take verified movement on both axes at
the start and end of the reload. The support palm reached the fitted
foregrip 44 ms after the last reload draw and stayed within 4.46 mm.
Both cadence checks switched to the sidearm during a reload and
returned to the rifle with one chambered round and the other three
attachments still fitted. The 30 FPS comparison shows different
lighting on the paced take, so receiver color coverage was excluded
from the paced comparison.

The FOV helper and arithmetic suites passed 649 and 179 checks. The
FOV differential output matched RC56 byte for byte. The broader native
suite stopped on the same eight camera comparisons as RC56. The DLL
tested in both sessions was
`4938970a6427373b72be0b683601b5ef5e2dd54d121490209271e5e513817f3b`.

[Matched 30 FPS measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-paced.aEmS82VU/reload-comparison.json) ·
[Three-build comparison at 30 FPS](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-paced.aEmS82VU/scoped-reload-30fps-comparison.mp4) ·
[120 FPS scoped diagonal measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/scope-reload-paced-120fps.xBe2J1os/scoped-diagonal.json)

### RC57 package and gameplay verification

[RC57](https://github.com/HWG90/HellForge-True-First-Person/releases/tag/v0.7.1-rc.57)
was published as a prerelease from `13ff105` for HellForge build
25480438. Separate HellForge imports accepted the full bundle and the
TFP-only upgrade. Both resolved to the same tested DLL. The upgrade
replaced RC56 and preserved the installed NEST and DBF-MCM files.

Riggs’ Room session `723d48cea3b94bb8a626cec7e51914f3` loaded the DLL
from that upgrade. The fitted Penetrator’s two scoped reloads reached
80° in about 233 ms at 30 FPS, with the largest sampled opening step
about 26%. Both chambered a round and spent one magazine. An ordinary
scope release ran as the control. At 90°, the fitted Liberator also
completed a moving reload and a moving reload after a sidearm swap.
In both takes the glove reached the replacement magazine on its first
visible draw and the palm stayed within 2.22 mm of the grip after it
settled. The two takes covered both Steady Arms settings.

The published tag resolves to the tested source commit. All four
downloaded assets matched their staged bytes, and both ZIPs passed the
published checksum list.

[Archive import and gameplay evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc57-scoped-reload-release.dWswMcf8/verified-gameplay.json) ·
[Published asset record](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/rc57-scoped-reload-release.dWswMcf8/published-release.json)

### RC58 diagonal empty reload

With the fitted AR-23 Liberator at 90° in Riggs’ Room, hold both
diagonal movement inputs for 800 ms before firing the last round and
starting the reload. Keep both inputs held through the return to the
Vertical Grip. On RC57 at 120 FPS the support palm approached the
grip, then moved 32.4 mm farther away in one game draw about 132 ms
after the last reload draw.

The fitted return now retains the empty-reload state after the
game clears its reload flag. Its pose correction covers the remaining
approach and has a gradual fade if the arm takes longer to settle.
At 120 FPS the three empty reloads covered forward-right, forward-left
and Steady Arms off. The largest outward step after the first 50 ms
of recovery was 0.67 mm. The glove held contact from the replacement
magazine's first visible draw through seating. The partial reload
control also maintained magazine contact.

The same DLL ran two empty diagonal reloads at 30 FPS with Steady
Arms on and off. The palm settled within 152.3 ms of the last reload
draw and the largest outward step after the first 50 ms of recovery
was 0.12 mm. Both reloads used one spare magazine and chambered a
round. The full and TFP-only archives resolve to the tested DLL in
separate HellForge installs. The upgrade preserved both companion
mods and their 47 installed files.

[120 FPS before and after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-empty-return-retained.0x9GN1Eo/steady-on-empty-diagonal-d-comparison.mp4) ·
[RC57 palm measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-empty-return.plb1s4NN/before-return-steps.json) ·
[120 FPS palm measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-empty-return-retained.0x9GN1Eo/return-steps.json) ·
[30 FPS palm measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/liberator-empty-return-30fps.42ymdBaW/return-steps.json)

### Diagonal reload report on the installed RC55

The fitted AR-23 Liberator reproduced a support-hand snap at 120 FPS
in Riggs’ Room. Hold Forward and Right for 800 ms with one round
left, fire it, reload, and keep both movement keys held. After the
game cleared the reload flag, the palm approached its settled grip
pose and then moved 32.82 mm farther away in one draw at 122.43 ms.
The replacement magazine stayed in contact with the glove from its
first visible draw through seating. The snap occurred during the
return to the foregrip.

With a round still chambered, the straight and Forward–Right controls
had outward steps of at most 0.12 mm over the same part of the return.
At 30 FPS the Forward–Right reload from empty also had an outward
step below 0.12 mm. The diagonal takes verified both movement axes
before and through reload.

The published RC58 DLL ran the same three takes at 120 FPS with the
same fittings and arm settings. Its largest outward step after the
first 50 ms of the empty reload return was 0.28 mm. The straight and
diagonal partial reloads settled within 90 ms of the final reload
draw. Both builds maintained glove contact across all 61 sampled
visible replacement-magazine draws per build. The measurements cover
this fitted Liberator in hip view.

[RC55 120 FPS palm trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/reported-diagonal-rc55-120.eLdt6uMI/return-steps.json) ·
[RC55 30 FPS grip trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/reported-diagonal-rc55.evTYm4gS/return-steps.json) ·
[Matched 120 FPS measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/reported-diagonal-rc58.Ah79Mq0M/matched-reloads.json) ·
[RC55 and RC58 footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/reported-diagonal-rc58.Ah79Mq0M/steady-on-empty-diagonal-d-comparison.mp4)

### RC59 diagonal reload verification

The published RC59 DLL repeated the same fitted Liberator route in
Riggs’ Room at 90° FOV with both arm options enabled. The test held
Forward–Right or Forward–Left for 800 ms before firing the last round
and reloading. Camera samples verified motion on both axes through
reload. The straight-movement and Forward–Right partial reloads
served as controls. The same four routes ran at 30 and 120 FPS.

At 120 FPS the largest outward step during the support hand’s return
was 0.22 mm on the Forward–Right empty reload and 0.21 mm on
Forward–Left. The matched RC55 Forward–Right recording still measured
32.82 mm. On the RC59 straight partial reload the rig trace briefly
showed a 31.37 mm departure. The submitted glove showed a 0.07 mm
step at the same draw, and the next rig sample agreed with the glove.
The comparison uses the submitted glove in grip space for both builds.
At 120 FPS the support glove kept contact with the incoming magazine
across all 87 sampled visible insertion draws through seating.

[Matched rendered-glove measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/reported-diagonal-rc59-120.VEGefc0F/matched-reloads.json) ·
[RC55 and RC59 footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/regular-aim-reentry/work/tests/reported-diagonal-rc59-120.VEGefc0F/steady-on-empty-diagonal-d-comparison.mp4)

### Trigger-hand contact during the fitted Liberator’s chambered reload

RC62 and the trigger-grasp trial used the same fitted Liberator in Riggs’
Room at 90° FOV and 30 FPS. With Steady Arms off, the chambered reloads
included straight walking, a forward-right diagonal, and a reversal from
forward-left to forward-right. The median gap from the receiver to the
same points on the pinky pad rose as high as 12.8 mm on RC62. Between
the start of reload and 50 ms after its end, the trial kept that gap
within 1.4 mm and the trigger wrist within 0.1 mm of its carry pose.
The submitted glove and the receiver came from the same draw.

The empty reloads still reached the bolt with either arm setting. The
largest wrist departure in those takes was about 338 mm, within 0.1 mm
of the respective RC62 take. The solve follows the native elbow bend
and keeps the trigger finger and thumb animated.

At 120 FPS, the diagonal chambered reload kept the measured pinky-pad
gap under 2 mm. Entering shoulder aim midway through the reload kept the
same grip. The largest measured pinky-pad step within 48 ms of the
aim change fell from 8.79 mm in the first trial to 0.05 mm in the
revised trial. Releasing Aim during a reload that started in shoulder
aim also ran in the regular rig.

### Trigger-hand contact during a diagonal Penetrator reload

The fitted Liberator Penetrator ran the same forward-left and forward-right
reloads at 30 FPS in Riggs’ Room with Steady Arms off. Both movement axes
were active before reload and stayed active through it. With a round
chambered, the largest median gap between the rendered pinky pad and
receiver fell from 22.22 mm on RC63 to 1.38 mm. The wrist stayed within
0.11 mm of its carry pose relative to the rifle. The support glove held
the replacement magazine through all 12 sampled visible insertion draws.
When reloading from empty, the trigger hand still reached the bolt and
its peak travel stayed within 0.01 mm of the RC63 control.

At 120 FPS, the largest measured pinky-pad gap was 2.0 mm across
both forward diagonals. The forward-right runs also covered Steady
Arms on, raising shoulder aim during a reload and reloading from
empty. Entering shoulder aim midway through the reload produced a
0.04 mm pinky-pad step relative to the receiver.

### Trigger-hand contact during a diagonal Adjudicator reload

The fitted Adjudicator ran forward-left and forward-right chambered
reloads in Riggs’ Room at 30 FPS with Steady Arms off. Both movement
axes stayed active through reload. The largest trigger-wrist departure
from its carry pose fell from 14.24 mm on RC64 to 0.14 mm. The nearest
point on the rendered pinky pad stayed within 5.85 mm of the receiver,
compared with a peak gap of 15.17 mm on RC64. The thumb and index
finger still followed the stock animation.

The support glove held the replacement magazine through all 28 sampled
visible insertion draws, including the forward-left empty reload with
Steady Arms on. The trigger hand performed its bolt reach on that reload.

At 120 FPS the forward-right chambered reload kept the trigger wrist
within 1.57 mm of its carry pose. Raising shoulder aim during the same
reload kept it within 1.72 mm. The nearest pinky-pad distance changed
by at most 0.02 mm between consecutive draws around the aim change.
The glove and magazine surfaces stayed in contact across all 100 sampled
insertion draws. On both chambered takes, the glove was below the viewport
in the first frame that showed the incoming magazine.

### Trigger-hand contact during a diagonal Diligence reload

The fitted Diligence ran forward-left and forward-right chambered
reloads in Riggs’ Room at 30 FPS with Steady Arms off. The largest
trigger-wrist departure during reload fell from 22.27 mm on RC65 to
0.41 mm. The median gap at the middle-finger pad stayed within 1.75 mm,
down from 28.94 mm. The thumb stayed within 1.65 mm of the rifle and
the index finger still followed the game’s animation.

During the forward-right empty reload, the support glove reached within
0.42 mm of the bolt handle and bolt travel measured 141.33 mm. Both
matched the RC65 control within 0.01 mm in these takes.

At 120 FPS the trigger wrist stayed within 3.07 mm of its carry pose
on the forward-right chambered takes, including raising shoulder aim
mid-reload. The trigger thumb stayed within 1.69 mm of the receiver.

### Support-hand handoff after a diagonal Diligence reload

The fitted Diligence ran both forward diagonals with Steady Arms off.
On RC66, the support-hand clearance correction expired about 210 ms
after reload while the wrist was still approaching the grip. The next
draw moved the palm up to 32.43 mm farther away at 30 FPS. Carrying the
correction through that part of the reach let the palm keep approaching
on both diagonals between 150 and 270 ms after reload. The sampled wrist
settled within 5 mm of carry after 306–339 ms.

At 120 FPS the forward-right hip reload’s largest outward palm step
over the same late interval fell from 7.67 mm to 3.51 mm. The support
wrist settled within 5 mm of carry at 263 ms, compared with 264 ms on RC66.

### Support-hand clearance through a diagonal Diligence reload

The fitted Diligence used the vertical grip and wrapped thumb with
**Steady arms while moving** off. At the 120 FPS cap in Riggs’ Room,
neither empty forward diagonal put the glove through the grip after the
reload flag cleared. The guided reach started 3–5 ms after the last
sample with the reload flag active. The empty reload still had about
142 mm of bolt travel.

Raising shoulder aim 61 ms after a chambered reload kept the reach
active as the rifle rotated. From 25 ms before to 210 ms after that
input, the peak support-wrist step fell from 69 mm to 6 mm against the
earlier candidate. The glove cleared the grip throughout the sampled return.

At the 30 FPS cap, the same build also cleared the grip after both
empty forward diagonals and a chambered forward-left reload. The
support wrist came within 5 mm of the settled grip in 238–273 ms.

### Support hand after the empty Diligence bolt cycle

On RC68 the support glove could overlap the fitted vertical grip by
about 14 mm after the bolt closed. The glove crosses that area before
the reload flag drops and before the final regrip begins.

At the 120 FPS cap in Riggs’ Room, the fitted Diligence with a wrapped
thumb showed at most 1.40 mm of overlap on that pass. The test covered
a forward-left reload with **Steady arms while moving** off and a
forward-right reload with it on. Bolt travel was about 142 mm. The
largest wrist step around the late shoulder-aim input was 6 mm.

At the 30 FPS cap, the forward-right reload with Steady Arms off and
the forward-left reload with Steady Arms on each showed less than
0.30 mm of overlap after the bolt closed.

### Grip release and final regrip with Steady Arms

The fitted Diligence now uses the same final regrip through the steady
carry blend. At the 120 FPS cap the support glove cleared the vertical
grip after both empty diagonals with **Steady arms while moving** on.
It also cleared the grip after a chambered reload while raising shoulder
aim. The largest wrist step around that aim input was about 6 mm.

The initial empty-reload release follows a grip-relative path for each
arm mode. Across the three empty takes at the 120 FPS cap, the glove
overlapped the grip by at most 1.4 mm on departure and after the bolt
closed. On the forward-right take with Steady Arms off, the largest
departure turn fell from 16.1° in the first candidate to 7.5° in the
revised build.

At the 30 FPS cap, the glove cleared its final approach on the empty
forward-right reload with Steady Arms off and the empty forward-left
reload with it on. The initial overlap peaked at 1.8 mm on the first
take, and post-bolt overlap stayed below 0.3 mm on both takes.

### The post-bolt swing and an aim input during the swing

In the 30 FPS forward-right empty reload with Steady Arms on, the
largest wrist step as the support hand crossed back toward the
foregrip was about 137 mm in RC70. The paced swing has more time to
play out before the last reach. The bolt still travels through the
game’s reload and the support hand rejoins its native pause before
the last reach when the player keeps the rifle at the hip.

Raising shoulder aim about 200 ms before the reload flag cleared
originally caused the paced hand to snap back to the live pose.
The hand now takes a continuous route from the drawn wrist into
the fitted return. At 30 FPS that cut the largest step around the
aim input from 149 to 60 mm between the two candidates. The glove
overlapped the vertical grip by about 0.9 mm during that swing,
and the last reach cleared the grip. At the 120 FPS cap, the
largest wrist step around the aim input was about 15 mm, and
the sampled glove cleared the grip through the swing and return.

An outgoing Steady Arms take briefly brushed the side of the
foregrip before the magazine reach. Keeping lateral clearance
on that part of the release cleared the same pass on both 120 FPS
diagonal retakes.

### Foregrip release before the old magazine moves

The fitted Diligence keeps the initial opening of the fingers,
then paces the wrist along the recorded sweep in grip space.
The hand rejoins the game’s animation before the old magazine
starts moving out of the receiver.

Raising shoulder aim at about 100 ms and releasing it during
the magazine reach previously kept the aimed path active for
the rest of the reload. In a matched 30 FPS take, the largest
wrist step on departure fell from 136 to 82 mm and the hand
cleared the vertical grip on the last reach after the bolt closed.

### Empty Diligence reload with shoulder aim held

The forward-left and forward-right takes began with shoulder aim held
and kept both movement keys and Aim down through the reload. The two
Steady Arms settings were tested with a fitted vertical grip and the
wrapped thumb in Riggs’ Room.

At 120 FPS, the support glove cleared the foregrip on the magazine
reach and on the full return after the bolt closed. The largest measured
post-bolt wrist step was 12.4 mm. Raising Aim during the post-bolt swing
also used the clear return from the wrist already on screen.

At 30 FPS, the largest post-bolt wrist step across the two held-Aim
takes fell from 137.5 mm on RC72 to 44.1 mm. The first visible draw of
the replacement magazine still showed it in the glove. With Steady
Arms off, the initial release still showed up to 1.7 mm of overlap
with the foregrip.

The next candidate turned the wrapped thumb clear during the opening
draw, while the wrist was still seated. With Steady Arms off, both
30 FPS diagonals and the 120 FPS forward-right check showed no measured
overlap. The 30 FPS Steady Arms control also cleared the grip.

### Liberator support hand after the old magazine drops

At 30 FPS, the fitted Liberator could take a large visible step after
letting go of the old magazine during an empty diagonal reload. The
trial follows the drawn arm through that swing and rejoins the game’s
pose before the hand leaves the viewport for the replacement.

Compared with RC73, the largest measured wrist step in that swing
fell from 259.6 to 94.5 mm in hip view and from 189.1 to 87.6 mm with
shoulder aim held. The old magazine started moving with the glove in
contact in both cases. The glove met the replacement on its first
visible draw, and seating time changed by less than 1.3 ms. The
forward-right chambered control used the game’s reach through this
part of the reload.


### Current regular-rig redraw after releasing Aim on the sidearm

The `72f12e8` build repeated the RC29 input order at 30 FPS in
Riggs’ Room session `0dfd191ac1c94737bc685115d9e83e36`. Both fitted rifles ran at a temporary
115° field of view with Steady Arms on and off. The editor cancelled
on the sidearm handoff in all four takes. A fresh request opened
after the rifle returned and Escape closed it without saving.

Both Liberator takes and the Steady Arms on Adjudicator take had
matching evaluated, submitted and worn wrist positions on the
first completed wide draw. The Steady Arms off Adjudicator sample
held a 414.9 mm difference between its evaluated and submitted
support hand across 69 samples of the first completed wide draw.
The submitted rig and worn glove differed by 413.1 mm. Both
positions matched on the next draw.

The recording shows the disconnected glove briefly entering
the lower left of the view on the affected draw, then returning
to the rifle’s raise. At 720p, the projected upper glove edge
dropped from y=560 to y=615 on the next draw as the poses agreed.
[First completed wide draws](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/current-wide-shoulder-redraw.h0d9YH/verified-wide-redraw.json) ·
[Affected Adjudicator frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/current-wide-shoulder-redraw.h0d9YH/adjudicator-steady-off-roundtrip-return-frames.png) ·
[Liberator comparison with RC55](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/current-wide-shoulder-redraw.h0d9YH/liberator-redraw-comparison.mp4)

The diagnostic retake in session `b95d81fa78d543e8930449e34dc65915`
ran three more Adjudicator redraws with Steady Arms off and
one with it on. On each off take, two refresh attempts found
no matching graph on the preceding draw. The third found the
graph and refreshed the first completed wide draw. The on take
also reached that draw. All four had matching rig and glove
positions across 68–73 samples. These takes show how early
attempts can use the refresh budget but leave the trigger
for the intermittent stale draw unconfirmed.
[Traced refresh results](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-wide-redraw-trace.DEvL3z/first-wide-draw-probes.txt) ·
[Diagnostic wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-wide-redraw-trace.DEvL3z/verified-wide-redraw.json)


### One-draw delivery of the support-wrist refresh

A trial kept the redraw refresh eligible for 100 ms when a complete
scan found no packet for the incoming rig. Its queue fixture
presented four empty scans followed by the first matching worn
piece packet. Counting those empty scans exhausted the previous
budget. The trial staged the masked rig nodes when the packet
arrived. All 881 skin and carry checks and 471 Python tests passed.

The 30 FPS trial still showed a stale first wide draw in two of
seven round trips, both with Steady Arms off. The Liberator
evaluated-to-rendered gap was 523.3 mm. The Adjudicator gap was
399.9 mm. The trial source and DLL were kept with the capture.
[Retry trial measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/current-redraw-queue-retry.2MtqtX/verified-wide-redraw.json)

The lightweight producer trace in session `b38daad7933f4aad8b38a3d7b78f4ea5`
reproduced the stale draw on three Adjudicator returns and one
Liberator return, all with Steady Arms off. The producer
successfully refreshed the support wrist at the first wide draw’s
counter. In all four affected takes, that wrist matched the
completed render on the following draw to the trace’s precision.
The submitted wrist on the first draw was 282–407 mm from the
queued wrist. The other four returns showed the same one-draw
delivery on their measurable packets and had aligned wrists
on the first wide draw.

The empty-scan retry leaves this presentation gap open. The
trace localizes it to which pose reaches the first completed
rifle draw despite a successful producer update. The development
worktree and build output were returned to the previous source
and binary.
[Producer-to-render timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-redraw-ring-trace.bHUst8/producer-to-render-delivery.json) ·
[Affected draws](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-redraw-ring-trace.bHUst8/affected-delivery.json) ·
[Producer decisions](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-redraw-ring-trace.bHUst8/redraw-producer-comparison.json)


### Staging the support pose before the first rifle redraw

On a local weapon change that keeps the same avatar and rig, the
first complete scan with no matching skin packet can stage the
evaluated support arm and worn pieces in the current skin queue.
The game’s ordinary packets still drive the reload and aim poses.
The native fixture covers both a populated queue and a new worker,
verifies the node masks, and checks that a failed second copy leaves
the queue untouched. All 915 native checks and 471 Python tests passed.

At 30 FPS in Riggs’ Room, the first completed 115° rifle draw had
matching evaluated, submitted and worn wrist positions in all eight
takes. The fitted Liberator and Adjudicator each ran once with Steady
Arms on and three times with it off. Each first draw had 62–72 paired
samples. The editor cancelled on every sidearm switch and reopened
on request when the rifle returned.
[30 FPS frame measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/early-support-redraw-prime.kN0uLc/verified-wide-redraw.json) ·
[Recorded before and after comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/early-support-redraw-prime.kN0uLc/early-support-redraw.mp4)

The same DLL ran four more swaps at 60 FPS. Each rifle returned
while moving forward-left with Steady Arms on and forward-right
with it off. Movement started 0.42–0.70 m before the swap input.
All four first wide draws matched at the recorded precision across
30–34 paired samples per draw. The swaps preserved the fitted parts
and ammunition and passed the same placement editor checks.
[Moving 60 FPS frame measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/moving-early-support-redraw-60.BYPita/verified-moving-redraw.json)

### Reported arm flash at the normal field of view

RC78 reproduced the flash at 90° and 30 FPS in Riggs’ Room. The
fitted Liberator and Adjudicator each returned from a sidearm at
the hip and during diagonal movement after releasing shoulder aim.
Both Steady Arms settings showed the same issue. The worn support
glove differed from the submitted wrist by 381–785 mm on the first
completed rifle draw in the eight swaps. The footage shows a strip
of the Adjudicator’s sleeve entering along the bottom edge for one
frame, then dropping out as the rifle rises.

The earlier support pose removed the sustained mismatch on all
eight matched returns. The first completed draws contained 23–74
paired observations each. One Adjudicator hip return had a stale
sample at the start of that interval, followed by 69 aligned
samples. The corresponding video showed the sleeve rise with the
rifle. The other seven first draws were aligned across every paired
sample. Each capture also exercised four stationary and four moving
aim taps. Both sessions preserved the fittings and ammunition.
[Quarter-speed Adjudicator comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/early-support-arm-flash-normal.w8jnTu/adjudicator-arm-flash-comparison.mp4) ·
[Matched draws on RC78 and the candidate](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/early-support-arm-flash-normal.w8jnTu/arm-flash-comparison.json)

The integrated build replayed eight fitted Adjudicator and Liberator
returns at 90° and 120 FPS, with Steady Arms on and off. Median draw
intervals were 8.38–8.47 ms. The first completed draw stayed within
1.8 mm of wrist agreement on seven returns. The moving Liberator return
with Steady Arms on matched on 12 of its first 13 samples.

Across 57 completed draws around the returns, five draws had a single
worn-wrist difference above 10 mm, from 24.2 to 53.8 mm. Each reading was
the last sample of its draw, within 0.73 ms of the next draw's first
sample. The first return frames checked in the Adjudicator hip swap and
the moving Liberator take showed the rifle rising continuously. All
32 stationary and strafing aim taps registered, with no repeated
worn-wrist mismatch above 10 mm in their sampled draws.
[Adjudicator slow motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-arm-flash-120.jKJM4e/adjudicator-arm-flash-slow-motion.mp4) ·
[Moving Liberator slow motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-arm-flash-120.jKJM4e/liberator/steady-on/moving-liberator-return.mp4) ·
[Measurements around the draw boundary](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-arm-flash-120.jKJM4e/pose-boundary-audit.json)

#### Holding aim and cancelling a sidearm draw

A separate 120 FPS replay found two more stale glove poses on the
fitted Adjudicator. With Steady Arms off, holding shoulder aim through
the return displaced the glove by 803 mm. Selecting the rifle again
before the sidearm finished drawing displaced it by 422 mm. The first
completed rifle draw showed the mismatch in all 15 and all 12 paired
samples, respectively.

The support-arm refresh now uses the evaluated pose during aim. It
also remembers an interrupted weapon transition on the same local rig
so that returning to the same weapon can refresh the worn pieces.
Reloads retain their own skin writes. The native fixture covers the
interrupted swap, aimed returns, expiry, and rig ownership.

The patched build replayed five return sequences with each Steady
Arms setting at 90°. Nine first completed draws matched at the
recorded precision, including both previously mismatched returns.
On the tenth, pressing Aim again as the rifle returned, one sample
at the end of the draw measured 9.7 mm while the median was 0 mm.
Across 119 completed draws, eight observations above 10 mm fell at
the first or last sample of a draw. Each affected draw had a median
wrist difference of 0 mm. All 16 stationary and strafing aim taps
registered. The fittings and ammunition were verified after both
replays.
[Matched return measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-support-return-fix.o1WY9p/return-comparison.json) ·
[Patched shoulder-aim return](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-support-return-fix.o1WY9p/adjudicator/steady-off/held-aim-through-swap-slow-motion.mp4)

### Camera carry through a late draw on the rifle return

The Adjudicator camera trace sampled the active eye just before
and after the engine’s draw call. On the stationary 30 FPS return,
the large post-draw reading came from the camera object after the
temporary correction had been restored. The corresponding pair of
pre-draw eyes moved 1.3 mm. The renderer trace below explains the
brief scene shift in the game-window footage.
[Stationary eye measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/first-rifle-draw-camera.sVs85r/eye-at-draw-vs-after.png) ·
[Game-window footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/first-rifle-draw-camera.sVs85r/stationary-camera-return.mp4)

On the moving return, a 42.8 ms frame ended the standing carry
while the body continued its 123 mm stride. The eye advanced
238 mm on that draw, and the native setter was still fresh.
The camera now uses the same 50 ms tolerance for continuing a
verified standing stride that it uses to recognize uneven stride
cadence. Continuation requires a fresh setter and a matching pose
and body.

A regression reproduced the drop at 42.8 ms and verified that the
hold still expires at 50.5 ms. The camera smooth and veil suites
passed 1,289 and 2,283 checks. The ordinary 30 FPS patched retakes
covered both Steady Arms settings and peaked at 33–49 mm of eye
movement beyond the body step. Their measured draw intervals stayed
below the late-frame threshold.
[Unmodified camera trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rifle-camera-before-after-retry.lRBYIL/draw-boundaries.json) ·
[Ordinary patched retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rifle-draw-late-standing.ytVeO7/late-standing-comparison.json)

A matched live comparison delayed one eligible moving draw to
44.2–44.8 ms in each build. The body advanced 123 mm in all four
takes. The prior build dropped the carry and advanced the eye
252–255 mm. The patched build held the carry and advanced the eye
170–173 mm. Both Steady Arms settings reproduced the change.
[Controlled frame measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-carry-controlled-delay.SmzJdg/controlled-delay-result.json)
 ·
[Quarter-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/standing-carry-controlled-delay.SmzJdg/standing-rifle-return-late-frame.mp4)

### Camera position used to render the rifle return

Floor and background measurements at 90° and 30 FPS put the backward
step at 241–257 mm on stationary Adjudicator returns in both Steady
Arms settings. The camera passed to world submission remained near
its prior position.

Keeping the correction through the next primary draw still left a
jump. In the Steady Arms off capture, the active camera and world
submission held the same corrected position as the render camera
updated roughly 2 ms later. The render camera took the earlier
evaluated position exactly, 281 mm behind that submission in
three-dimensional distance. The stationary footage showed a 284 mm
backward step. Retaining the correction through the mod update also
left the jump in both modes. Both restore-timing trials were set aside.
[Render camera handoff](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/camera-through-next-draw.06xSr0/render-camera-handoff.json) ·
[Game-window motion measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/camera-through-next-draw.06xSr0/image-motion.json)

Sampling the same camera on both sides of world update and render
preparation identified its renderer-side graph node as the source of the
jump. The renderer reads the node as three rows of four floats. The
graph ID and camera ID were matched to the active world.

On all four fitted Adjudicator returns, the host camera had already
advanced to the incoming rig at entry to the final world update. At
that point the packed graph still held the previous draw's pose. By the
first draw the original rig eye had reached the packed graph on three
of the four takes. The remaining take acquired it after submission.
The first-draw offset between the packed and corrected eyes was
241–286 mm where the packet had arrived at submission.
[Matched host and packed graph samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/camera-graph-handoff.jpiM67/handoff-phases.json)

A separate trial moved the host correction to entry to the final
world update. All four returns held the corrected host position
through render preparation and world submission. The packed graph
still acquired the original position. On the stationary take with
Steady Arms off, the original position was already in the packed
graph by preparation, 285 mm from the corrected host position that
was still in effect. The take with Steady Arms on still showed the
backward step on screen. The early-write trial stayed out of the build.
[Earlier correction trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/camera-before-world-end.RTG6bn/handoff-phases.json)

Tracing the active graph's packed node located two producers for the
original position. The worker emitted it 0.34–0.37 ms before entry
to the final world update, with identical game-thread packets
following roughly 0.03 ms before that entry. Each packet targeted the
active camera's graph ID. The shared renderer camera update composes
the graph row matrix with its native camera transform. That composition
matched 2,663 sampled render poses within 0.031 mm, including 216 poses
with native translation in the camera transform.
[Packet origins and timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/camera-packet-origin.uatQRh/packet-origin.json) ·
[Camera composition check](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/camera-packet-origin.uatQRh/camera-local-translation-model.json)

### Carrying the corrected position into the renderer

The trial applies the position difference during the renderer's own
camera update, once the packed pose matches the native position from
the same submitted frame. It composes that difference with the camera's
native local transform and restores the local values after the update.

At 90° and 30 FPS, the fitted Adjudicator matched the submitted eye
on the first rendered draw of all four stationary and diagonal rifle
returns, with Steady Arms on and off. The control's rendered eye was
241–286 mm from the submitted eye on those draws. The largest stationary
fore-aft step estimated from the game window fell from 259–270 mm to 18 mm or
less. All four first support-arm draws had zero sampled wrist mismatch.
The renderer applied and restored all 32 offered corrections.
[Quarter-speed comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/render-camera-continuity.clLuwR/camera-return-comparison.mp4) ·
[Render measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/render-camera-continuity.clLuwR/renderer-comparison.txt)

At 60 FPS, the fitted Adjudicator and Liberator were each tested at
the hip and during diagonal movement, with Steady Arms on and off.
All 31 matched rendered corrections agreed with their submitted
eye positions at the recorded precision. The largest stationary
fore-aft step estimated from the four clips was 15 mm. The renderer applied
and restored 69 corrections during the session. One of 35 wrist
samples on the Adjudicator's moving return with Steady Arms on
measured 10.7 mm of mismatch, and the other 34 stayed within 10 mm.
Each of the seven other first draws stayed within 10 mm.
[60 FPS camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/render-camera-continuity-60.80jsfK/camera-summary.json) ·
[First support-arm draws](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/render-camera-continuity-60.80jsfK/first-arm-draw.json)

The regular build also loaded the renderer correction at startup
with diagnostic flags off. On the four fitted Adjudicator returns
at 30 FPS, independent reads saw the renderer update to the submitted
eye while the packed graph still held a position 245–284 mm away.
The wrist capture found no completed return draw with three or more
samples above 10 mm of mismatch.
[Regular-build comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/render-camera-continuity-regular.8QRdkA/standalone-camera-comparison.mp4) ·
[Independent camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/render-camera-continuity-regular.8QRdkA/regular-camera-results.json)

### Diagonal reload check after the renderer change

Build `082645d` replayed six fitted Liberator reloads in Riggs' Room.
The test covered empty reloads in both forward diagonals and chambered
reloads forward-right, with Steady Arms on and off. The player moved
356–384 mm before the reload began within the measured stride window.
The median draw interval was 8.39–8.45 ms.

The sampled glove contacted the old magazine as it began moving and
the replacement on its first visible draw in all six takes. All 1,217
sampled reload draws had a rendered wrist matching the submitted pose
within 0.5 mm in at least one sample. After the hand settled on the
foregrip, measured wrist drift stayed below 0.16 mm. One opening draw
in the chambered right diagonal with Steady Arms off had a 0.10 mm
mesh overlap. The four empty reloads cleared the grip on the sampled
opening and return draws.
[Empty reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-diagonal-reload.G6qXg5/liberator-diagonal-empty-comparison.mp4) ·
[Chambered reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-diagonal-reload.G6qXg5/liberator-diagonal-chambered-comparison.mp4) ·
[Rendered-wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-diagonal-reload.G6qXg5/reload-series-review.json) ·
[Magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-diagonal-reload.G6qXg5/magazine-contact-results.json)

The same build also interrupted a forward-diagonal reload by switching
to the sidearm. It returned to the fitted Liberator, resumed the reload
with one round chambered, and fired the first follow-up shot while
still moving. The test ran forward-right with Steady Arms on and
forward-left with it off. Both takes finished with 31 rounds and
spent one spare magazine before firing.

The glove contacted the replacement magazine on its first visible
draw, 345 ms after the resumed reload started in both takes. The
wrist returned to within 3 mm of the settled foregrip position for
five consecutive draws starting 92–94 ms after the reload ended.
The first shot's wrist position matched the settled grip within
0.01 mm in both captures. The largest rendered camera step near
the rifle return was 38.1 mm right and 44.1 mm left, with preceding
median steps of 28.9 and 40.8 mm while moving.
[Interrupted reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-interrupted-reload.QXfVdD/liberator-interrupted-diagonal-reload.mp4) ·
[Reload and first-shot measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-interrupted-reload.QXfVdD/interruption-results.json) ·
[Rendered camera movement](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-interrupted-reload.QXfVdD/rendered-interruption-results.json)

### Eruptor bolt reload on the integrated renderer build

At 120 FPS in Riggs’ Room, the fitted Eruptor began an empty
reload while moving forward-right with Steady Arms off and
forward-left with it on. Both takes switched to the sidearm with
four rounds in the newly seated magazine and the chamber empty.
They returned to the rifle and resumed in shoulder aim.

The support palm settled on the grip 101 ms after reload resumed
in each take. After five settled draws it stayed within 0.17 mm
of the seated pose. Peak support shoulder steps during that
handoff were 5.4 mm and 6.6 mm. Both takes kept the same magazine,
chambered after about 370 ms and fired the follow-up shot.

On both rifle returns the renderer matched the submitted eye while
the packed graph still held a position 179–195 mm away. After
accounting for draw duration, the rendered eye steps around rifle
attachment stayed at or below the median pace of the preceding stride.
[Interrupted reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-eruptor-bolt.6MIUWR/eruptor-interrupted-diagonal-reload.mp4) ·
[Grip and chamber measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-eruptor-bolt.6MIUWR/eruptor-palm-and-trigger.json) ·
[Rendered camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-eruptor-bolt.6MIUWR/rendered-interruption-results.json)

### Eruptor reload and first rifle draw at 30 FPS

In Riggs’ Room, the four-attachment Eruptor began an empty reload
while moving forward-right with Steady Arms off and forward-left
with it on. Each take switched to the sidearm after seating the
magazine, then returned to the rifle in shoulder aim.

The packaged build could show two body steps on the first rifle
draw. The last head-camera setter had already advanced the eye
since the preceding draw, and rifle attachment added another body
step. The regular rig now carries the measured draw pace through
a short standing stride at low frame rates. It also carries that
pace when the stride shortens along the same heading on attachment.

The first rendered camera step fell from 151.2 to 109.0 mm with
Steady Arms off and from 166.6 to 102.2 mm with it on. That changed
the first draw from 33% and 54% above the preceding stride speed
to 11% and 12% below it. The next 110 ms showed no faster draw.
The renderer applied and restored all 26 camera corrections.

Both sleeves and gloves matched their wrists on all 20 measured
return draws. The support palm returned to the grip 100–101 ms
after reload resumed. Both takes chambered from the seated magazine
and fired without spending another spare.
[Before and after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-decelerating-attachment.xX82Yy/eruptor-attachment-pacing-comparison.mp4) ·
[Camera, wrist and reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-decelerating-attachment.xX82Yy/attachment-comparison.json)

#### Install checks for the updated candidate

Both ZIPs contain the DLL from `e754081`, byte for byte. HellForge
imported the full bundle into a clean test install and replaced
RC79 in a second test install using the TFP-only ZIP. Both paths
produced the same six-file TFP mod hash. The upgrade preserved the
NEST and DBF-MCM files and the saved TFP settings and placement.
[TFP-only upgrade](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-eruptor-crouch-return.t6wd0O/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-e754081-TFP-Only.zip) ·
[Full bundle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-eruptor-crouch-return.t6wd0O/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-e754081.zip) ·
[Package checksums](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-eruptor-crouch-return.t6wd0O/package-receipt.json)

#### Crouched return with shoulder aim held

The DLL extracted from the TFP-only ZIP repeated the moving Eruptor
reload at 30 FPS while crouched. The first camera draw on the return
advanced 76.3 mm with Steady Arms off and 95.5 mm with it on, 25% and
51% faster than the preceding stride. Both reloads resumed from the
seated magazine, and all four worn pieces matched their wrists on the
20 measured return draws. [Packaged baseline measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-eruptor-crouch-return.t6wd0O/crouch-return-results.json)

Shoulder aim was already active on those first draws. The previous
crouch pacing path required hip fire. The new path verifies the body's
stride and the crouched view height, then limits the extra travel along
the preceding stride. It preserves the transverse camera motion made
by shoulder aim. The native fixture reproduces the double step and
checks that the transverse movement survives the correction.

The patched run brought the first step down to 63.8 mm with Steady
Arms off and 54.4 mm with it on. The first draw was 13% and 3% faster
than the preceding stride. The following draws through 110 ms stayed
below the preceding stride speed. Both sleeves and gloves matched
their wrists on all 20 measured return draws. The support palm returned
to the grip 100–101 ms after reload resumed. The renderer applied and
restored all 28 corrections. [Before and after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouched-shoulder-paced.xp7NI8/eruptor-crouched-shoulder-comparison.mp4) ·
[Matched camera and reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouched-shoulder-paced.xp7NI8/attachment-comparison.json)

Both candidate ZIPs now carry the replayed DLL from `0efe6f5`.
The full bundle had a clean three-mod import. The TFP-only ZIP
replaced RC79 and preserved all 49 checked files across NEST,
DBF-MCM, and the saved TFP settings. Both imports reported the same
six-file TFP hash. [TFP-only upgrade](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouched-shoulder-paced.xp7NI8/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-0efe6f5-TFP-Only.zip) ·
[Full bundle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouched-shoulder-paced.xp7NI8/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-0efe6f5.zip) ·
[Package receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouched-shoulder-paced.xp7NI8/package-receipt.json)

The next trace showed that the shoulder-aim shift changed the last
camera step's direction. Pacing along that step applied a 15.9 mm
sideways correction in the rightward take and dropped the correction
after one draw. The latest pass paces against the player's body stride
and uses that same direction to verify the following draws.

In the matched replay, the transverse correction was at most 0.001 mm
and the correction continued for three more draws in both directions.
The rightward first draw moved at 1.76 m/s against a preceding pace of
1.61 m/s, down from 13% above the preceding pace to 9%. The rightward
follow-up peak fell from 1.56 to 1.13 m/s. The leftward first draw
was 2% below the preceding pace. The renderer applied and restored
all 32 corrections.

The closest sleeve and glove reads, within 0.44 ms of all 20 sampled
return draws, matched the rig wrists. Later samples on the first draw
showed brief discrepancies about 31 ms after the renderer sample.
Both reloads resumed with the seated magazine and fired the next shot.
[Before and after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouch-stride-direction.rqQlUz/eruptor-stride-direction-comparison.mp4) ·
[Body direction and carry measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouch-stride-direction.rqQlUz/stride-direction-results.json) ·
[Render-aligned wrist samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/eruptor-crouch-stride-direction.rqQlUz/render-aligned-cuff-reads.json)

### Stalwart belt-box reload during diagonal movement

The `bccf16f` TFP-only build reloaded the four-attachment Stalwart in
its support slot at 30 FPS in Riggs’ Room. The two chambered reloads
began after diagonal movement was underway. The player reversed the
strafe during each reload and stayed in motion through completion,
covering 11.4 m of net travel in each take. Both spent one spare and
finished at 251 rounds, including the chamber. The first shot from
the new box brought the count to 250.

Each reload lasted 4.41 s across 133 submitted draws. The named
`top_cover` joint opened to 113.0°. The original box detached at
1.40 s and the replacement mounted at 1.97 s in both takes. The
cover closed within 0.04° of its starting angle. The drawn cover
matched the evaluated joint within 0.056°, and the receiver's box
mount position matched at trace precision.

The support wrist traveled about 516 mm relative to the receiver
in both takes. With Steady Arms on, its position stayed within
0.15 mm of the incoming animation. The trigger wrist stayed within
0.11 mm of its starting hold with Steady Arms on and moved 15.9 mm
with it off. The planted trigger elbow's largest single-draw step
was 29.7 mm, near the native take's 29.5 mm. The 79.3 mm largest
elbow pose adjustment occurred around 201 ms into the reload, where
the written elbow moved 15.0 mm from the preceding draw.
[Side-by-side footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-stalwart-diagonal-reload.c35Fhh/stalwart-diagonal-belt-reload.mp4) ·
[Cover, belt exchange, and wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-stalwart-diagonal-reload.c35Fhh/stalwart-moving-belt-results.json) ·
[Trigger elbow timing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-stalwart-diagonal-reload.c35Fhh/trigger-elbow-reload-timing.json)

#### Switching to the sidearm after the Stalwart box mounts

At 30 FPS, the fitted Stalwart accepted a chambered reload while
moving diagonally in both Steady Arms settings. The replacement box
mounted at 1.97 s. The player switched to the sidearm about half a
second later, reversed the diagonal, drew the Stalwart again, and
resumed Reload. Both the stowed gun and the returned gun still held
one chambered round. The spare count changed only when the reload
finished at 251 rounds. Both takes fired the next shot.

The first resumed draw showed the cover closed. The native animation
reopened it over six draws, mounted a fresh box object, and completed
the reload in 2.77 s. The submitted cover followed the evaluated
cover through both phases within 0.067°. The support wrist held within
0.10 mm of the incoming animation with Steady Arms on.
[Interrupted reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-stalwart-interrupted-belt.MT05Ow/stalwart-interrupted-belt-reload.mp4) ·
[Cover, box and ammunition measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-stalwart-interrupted-belt.MT05Ow/stalwart-interrupted-results.json)

The game advanced the body about 122.6 mm per draw through the return.
The displayed camera advanced up to 153.9–156.4 mm on the following
draws as the renderer released the carried offset. The standing-stride
release now accounts for both offset size and measured draw speed at
slow frame rates. The native fixture repeats the full 123 mm carry and
checks the release against the preceding stride and the parent pose.

In the matched replay, the 118–121 mm offsets eased out over 213–228 ms
and appeared on six following draws in both takes. Peak early camera
speed fell from 4.55 to 4.23 m/s with Steady Arms off and from 4.64 to
4.15 m/s with it on. The peaks were still 12% and 22% above the preceding
camera pace. The release had cleared by the seventh following draw,
with no faster step through the ninth. Ammunition and cover sequencing
matched the earlier takes. The renderer's cover difference stayed
within 0.061° of the native pose.
[Slowed camera return comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/stalwart-interrupt-paced-release.BzkJLX/stalwart-swap-camera-pacing.mp4) ·
[Per-draw camera speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/stalwart-interrupt-paced-release.BzkJLX/paced-return-comparison.json) ·
[Patched reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/stalwart-interrupt-paced-release.BzkJLX/stalwart-interrupted-results.json)

#### Shoulder aim during a standing weapon return

In a 30 FPS Stalwart replay, the harness requested Aim 90 ms after
the native camera returned. The game first reported shoulder aim at
502 ms with Steady Arms off and 468 ms with it on. The 214–232 ms
position carry had already ended. The command timestamp preceded
Wine input-helper startup, so it did not establish when Aim went down.
[Stalwart timing and draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/stalwart-early-shoulder-return.QXeKCJ/stalwart-early-aim-results.json)

The fitted Liberator test held diagonal movement at 30 FPS and drew
the rifle from the sidearm. In each Steady Arms setting, Aim was
already held before the switch or pressed 320 or 440 ms after the
slot key in the same input script. The game reported shoulder aim on
the first native rifle draw in all six takes. The camera carried
57–70 mm of along-stride offset, with a scheduled release of
132–138 ms. The carry was applied on three to four following draws.
All four attachments and the rifle's ammunition were verified before
and after the takes.

Camera rotation changed by at most 0.56° per draw at attachment and
0.42° around Aim release. In the queued cases, Aim release coincided
with the last part of the carry, and the camera's per-draw travel
differed from the body's by at most 9.9 mm across the release draw and
the next three. In the four later releases that difference stayed
within 1.1 mm. The draw-hook positions were matched to the renderer
by pose because the readback could publish one counter increment
later. Matching positions agreed within 0.01 mm.

[Six-take shoulder aim comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-early-shoulder-return.xcUPcw/liberator-shoulder-return-comparison.mp4) ·
[Native aim timing and renderer measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-early-shoulder-return.xcUPcw/liberator-early-aim-results.json)

#### Entering shoulder aim after the first rifle draw

A second matrix pressed Aim 690, 750 or 850 ms after the Liberator
slot key during the same diagonal movement. At the 750 ms input
timing, shoulder aim took effect two draws after attachment in
both Steady Arms settings. The camera released its position carry
on that draw. Its step reached 223 mm with Steady Arms off and 241 mm
with it on, while the body advanced about 123 mm in either take.

The camera now finishes releasing a proven standing-stride offset
when the same weapon enters shoulder aim. The fixture checks
continued carry through the shoulder-aim draw, plus rejection on a
different rifle or entry into full aim. On the 750 ms replay, the
camera held the carry through Aim and advanced 135 mm with Steady
Arms off and 131 mm with it on.

All five replay takes with Aim entering during the carry kept the
offset active on the Aim draw. The sixth take was already in
shoulder aim at attachment. All six preserved four fittings and
ammunition. Across 158 sampled completed draws, the largest median
sleeve or glove position difference from its rig wrist was
0.061 mm. That sample covers these returns and Aim transitions.
[Matched renderer draw comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-shoulder-carry-replay.65fIZ4/carry-comparison.json) ·
[Before and after at one-third speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-shoulder-carry-replay.65fIZ4/liberator-aim-before-and-after.mp4) ·
[Worn sleeve and glove measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-shoulder-carry-replay.65fIZ4/worn-arm-review.json)

### Moving Liberator ejection on the integrated renderer build

The fitted AR-23 fired eight ten-round bursts in Riggs’ Room with
the 120 FPS cap. The test covered both diagonal reversals in hip fire
and shoulder aim, with Steady Arms on and off. The weapon kept its
four attachments and every shot matched the expected aim state.

All 80 first casing draws matched the current port within 0.39 mm.
The previous port was 9.7–31.3 mm away. The owned ejection event
followed the ammunition change by 0.58–1.34 ms and the first draw
followed that event by 1.00–2.89 ms. Of the 79 casings with a
measured first millimetre of travel, that threshold was observed
6.66–9.49 ms after the first draw.

At 90° FOV all casing centers projected below the bottom edge at
birth. During the tracked trajectories, 58 centers entered the frame
after 14.7–169.7 ms. The slow-motion footage shows casings crossing
the right side of the frame. The original primary and ammunition
were restored before the candidate exited.
[Hip-fire footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-casing-matrix-120.h3pPjO/casing-hip-reversal.mp4) ·
[Shoulder-aim footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-casing-matrix-120.h3pPjO/casing-shoulder-reversal.mp4) ·
[Position, timing and aim measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-casing-matrix-120.h3pPjO/casing-matrix-summary.json)

### Moving Punisher pump ejection and regrip

The fitted Punisher ran six 120 FPS shots in Riggs’ Room on the
integrated build. All shots began in shoulder aim during diagonal
movement. In each Steady Arms setting, ejection occurred once while
still aiming, once after releasing aim with a reload underway, and
once after releasing aim just before the reload began.

The pump ejected 427–428 ms after firing, rounded to the nearest
millisecond. The first shell draws arrived 3.0–4.3 ms after ejection
and were within 0.19 mm of the current port. All six centers started
just behind the camera in this placement. Two centers crossed into
view during tracking, 92 and 177 ms after their first draw.

Both diagonal movement inputs stayed held through each of the four
reloads. The support wrist closed its gap without stepping outward
and entered a sustained hold within 1 mm after 251–286 ms. The
final wrist gaps were within 0.05 mm. The player was still moving
at 2.37–2.55 m/s forward and 2.47–2.67 m/s sideways at contact.
[Moving reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-punisher-120.6qbtzB/punisher-regrip-moving-120.mp4) ·
[Pump timing and grip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-punisher-120.6qbtzB/moving-regrip-results.json)


#### Casing retest from the packaged candidate

The DLL extracted from the local TFP-only ZIP ran two fresh
120 FPS sessions in Riggs’ Room. The fitted Liberator fired
eight bursts while turning and reversing diagonal movement.
The hip and shoulder-aim takes each covered both Steady Arms
settings. All 80 first casing draws were within 0.29 mm of
the current port. The prior port was 9.63–31.43 mm from those
draws. The renderer drew each casing 0.99–2.29 ms after
its ejection event.

All 80 casing centers began outside the 90° view. Of the
55 tracked centers that entered the frame, the first
in-frame sample came 15.79–51.69 ms after the first draw.

The fitted Punisher fired six moving shots in shoulder aim,
then released aim before the pump ejected. Two ejections
occurred during a reload. The pump ejected after
427.03–428.47 ms. The renderer drew each shell 3.06–3.63 ms
later, within 0.08 mm of the current port. Both Steady Arms
settings gave the same sequence.
[Package and casing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-rig-casing.B47dMF/packaged-casing-review.json) ·
[Liberator hip-fire reversals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-rig-casing.B47dMF/casing-hip-reversal.mp4) ·
[Liberator shoulder-aim reversals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-rig-casing.B47dMF/casing-shoulder-reversal.mp4) ·
[Punisher moving reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-punisher-pump.I6jlyq/punisher-moving-pump.mp4)



#### Fitted Punisher at both frame caps

The DLL from `9097f60` ran the same six fitted Punisher
shots at both 120 and 30 FPS. The pump emitted the six
shells 426–429 ms after firing at 120 FPS and 499–500 ms
after firing at 30 FPS. An earlier RC4 control measured
499–501 ms with a 33.4 ms median draw interval. The
scene correction positions a shell after the pump emits
it. The first draw followed emission by 3.0–3.8 ms at
120 FPS and 3.9–4.6 ms at 30 FPS. The largest first-draw
distance to the current port was 0.08 mm and 0.98 mm
respectively.

At 120 FPS, the earlier reload overlapped ejection in
both Steady Arms settings. At 30 FPS, both reload inputs
overlapped it. On all eight moving reloads, the support
hand began returning on the draw that cleared Reload
and approached the pump on each sampled draw until
contact. It reached sustained contact in 251–285 ms
at 120 FPS and 199–234 ms at 30 FPS, measured from the
reload flag. The last measured gap was at most 0.05 mm.

The 30 FPS run crossed the reused 120 FPS emission
timing bound. One 30 FPS take also reached a 0.272 mm
gap before reload, 0.022 mm above the prior trace
check. Three shells entered the viewport during
120 FPS tracking, 102–167 ms after their first draw.
All six 30 FPS tracks stayed outside the view in this
placement.
[Pump timing at both frame caps and the RC4 control](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-punisher-regrip-30.gseEzO/pump-frame-rate-review.json) ·
[Measured grip paths](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-punisher-regrip-30.gseEzO/punisher-regrip-by-frame-cap.png) ·
[120 FPS footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-punisher-regrip.5DkzXm/punisher-regrip-moving-120.mp4) ·
[30 FPS footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-punisher-regrip-30.gseEzO/punisher-regrip-moving-30.mp4)

#### Moving rifle ejection on the current package

The TFP-only ZIP from `9097f60` ran eight fitted Liberator
bursts and four fitted Adjudicator sequences in Riggs’
Room at 120 FPS. Both rifles turned while reversing
diagonal movement with Steady Arms on and off, in hip
fire and shoulder aim. Every case matched the intended
Aim state and every shot had a matched first draw.

All 100 first casing draws were within 0.29 mm of the
current port. The previous port was 9.32–31.48 mm away.
The first draw followed the ammo change by 1.75–3.05 ms
on the Liberator and 2.13–3.00 ms on the Adjudicator.

At 90° FOV, all 20 Adjudicator casing centers were in
view on the first draw. The 80 Liberator centers started
below the viewport. Of those, 55 entered the view during
tracking, 13–66 ms after their first draw.
[Port and render timing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-rifle-casings.EBpwqj/packaged-rifle-casing-review.json) ·
[Adjudicator shoulder-aim reversals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-rifle-casings.EBpwqj/reports/adjudicator/casing-shoulder-reversal.mp4) ·
[Liberator hip-fire reversals](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-rifle-casings.EBpwqj/reports/liberator/casing-hip-reversal.mp4)

### Fitted Liberator vault and aim continuity

The integrated build crossed the Riggs’ Room obstacle at 120 FPS
with the four-attachment Liberator. The route covered sprint vaults
with Steady Arms off and on and a walking vault with it on.
All three retained the same rifle and native first-person camera.

The sprint vaults rose 1.00–1.06 m. Around vault release, the
largest receiver rotation steps at draw entry were 24.1–24.4°.
The corrected steps were 1.75–1.94°, with 15 correction draws in
each take. The walking vault used zero mount correction draws and
its largest receiver rotation step was 0.66°.

The independently observed render camera rotated at most 0.21°
per draw around the three releases. Both sprint takes entered and
released shoulder aim after landing. The largest rendered camera
step around those aim changes was 2.63 mm and 0.08°. The traversal
suite passed all 809 offline checks.
[Vault and aim footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-fitted-traversal.3cOZOq/fitted-traversal-comparison.mp4) ·
[Receiver and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-fitted-traversal.3cOZOq/fitted-traversal-verification.json)

### Laser Cannon sustained fire and rifle return

At 90° and 30 FPS, the regular build held native first person throughout
both 5.31-second Laser Cannon bursts. Each take included diagonal
movement, turning, and two releases of shoulder aim while firing.
The field of view remained at 90°. During the stationary portion of
each burst, the rendered eye moved at most 1.23 mm per draw and
rotated at most 0.33° per draw.

The first rendered eye on return to the fitted Adjudicator matched
the submitted eye in both Steady Arms settings. The packed graph
still held positions 238 and 251 mm away on those draws. The largest
rendered steps within the rifle-return windows were 29.3 and 30.5 mm.
[Sustained-fire footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-laser-cannon.sSoJm5/laser-sustained-comparison.mp4) ·
[Rendered eye measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-laser-cannon.sSoJm5/rendered-laser-verification.json)

At 120 FPS in the current Bodycam setting, each Steady Arms setting
recorded 635 firing draws over 5.33 seconds. Both shoulder-aim releases
and the turn during each burst preserved the 90° projection. The rendered eye moved
at most 0.13 mm per sample in the stationary opening. On both
Adjudicator returns the renderer matched the submitted position
while the packed graph still held a position 281–283 mm away.
The largest rendered position step around the returns was 9.1 mm.

About half a second into each burst, the renderer's local pitch
fell by 0.49° in one draw.
The submitted view rotated by about 0.04° on those draws.
The renderer composed the local rotation into the camera and
produced a 0.46° step. The 30 FPS recordings contain the same
transition at 0.32–0.34° of rendered movement per draw.
[120 FPS sustained-fire footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-laser-cannon-120.NNOuoy/laser-sustained-comparison.mp4) ·
[120 FPS render measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-laser-cannon-120.NNOuoy/rendered-laser-verification.json) ·
[Pitch at the draw boundary](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-laser-cannon-120.NNOuoy/quiet-beam-rotation.txt)

A separate 120 FPS replay held shoulder aim in all three takes.
Starting the beam while stationary produced a 0.45° rendered pitch step
after 522 ms. With movement delayed, the same step happened at 510 ms
and the first sustained camera translation began at 1,921 ms. The
strafe without firing kept the renderer's local pitch at zero. At
both firing steps the submitted pitch changed by less than 0.04°.
[Stationary, delayed strafe and dry strafe measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-renderer-local-pitch.sx8z2t/local-pitch-results.json)

Matched stationary bursts at 120 FPS reproduced the local pitch reset
after about 510 ms in both Bodycam and Stable. The local transform fell
by 0.49° in each take. The submitted camera's pitch changed by less than
0.01° on those draws.

With True First Person toggled off, a separate stationary burst at the
same rate used native camera kind 4 throughout the firing window. Its
renderer local pitch also fell by 0.49°, about half a second after the
trigger press. The submitted pitch stayed steady on that draw. The
comparison preserves the game's firing motion and keeps the position
correction for the rifle handoff.
[Bodycam, Stable and native third-person footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-pitch-native-control.e9ADRM/laser-camera-styles.mp4) ·
[Matched pitch measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-pitch-native-control.e9ADRM/camera-style-comparison.json)

### Full scope to sidearm

With the fitted Liberator Penetrator in Riggs’ Room at 120 FPS,
the renderer settled at 25.715° in full aim. Releasing Aim at rest
or during a strafe opened the lens to 90°. Swapping to the sidearm
from full aim moved the rendered eye by 190–195 mm on the first
stationary holster draw. While strafing with Aim held, the first
step was 99–103 mm. The camera setter’s continuity had already
matched the previous eye before head clearance moved it forward.

Scoped holsters can now ease the clearance when camera continuity
has the native eye and the renderer verifies the local armor is
hidden. The scope-specific limit covers the measured stationary
push. Camera submissions use a short lock independent of the
renderer’s update so the previous draw cannot cause the next
correction to be dropped. The intermediate moving replay recorded
one such skipped offer and a 91 mm step.

With Steady Arms off and on, the largest stationary holster step
fell to 33.0 and 32.7 mm. The two strafing takes peaked at 37.7
and 38.1 mm. All 49 measured draw corrections reached the renderer
and restored their temporary positions. Holding Aim through the
swap returned to full scope on the rifle. Releasing Aim on the
sidearm returned the rifle at the hip. The first completed rifle
draws kept the worn wrist within 8.5 mm of its submitted pose.

The camera veil, continuity, smoothing, and zoom suites passed.
One baseline release during a strafe also showed an 86 mm camera
step without a swap. The matched retakes peaked at 31 mm. This
change targets weapon transitions.
[Side-by-side footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-scoped-handoff.er1Xp6/penetrator-scope-swap-comparison.mp4) ·
[Measured camera steps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-scoped-handoff.er1Xp6/scope-exit-comparison.json) ·
[Renderer corrections and restores](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-scoped-handoff.er1Xp6/scope-clearance-proof.json)

### Releasing full scope during a strafe

One 120 FPS Penetrator replay briefly passed through the head
camera when Aim was released during a strafe. Two head-camera
evaluations preceded the return to the rifle. The rendered eye
stepped 86.4 mm, with 78.9 mm along the previous view direction.
Clearance moved the eye before continuity and the veil added a
second push after continuity. The native rig inherited the
combined displacement.

During the brief, on-foot release with no weapon transition,
the veil now applies the clearance once. The native regression
replays two head-camera evaluations during a left strafe and
checks the first native eye on return. It failed both position
checks before the change. The patched veil, smoothing, and
continuity suites passed 2,329, 1,289, and 3,394 checks.

Two patched sessions on the fitted Penetrator covered 32
strafing releases and four standing controls at 120 FPS, with
Steady Arms off and on. The second session ran a scoped sidearm
swap before the release sequence in each setting. The scope
projection was 25.7° and the hip projection was 90°. The largest
measured forward step was 9.7 mm, and the largest step in any
direction was 36.4 mm. The ordinary releases in both sessions
stayed on the native rig. The native regression exercises the
brief head-camera handoff.
[Strafing release measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-strafe-scope-release.BYVjle/strafe-scope-release-review.json) ·
[Repeated release summary](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-strafe-scope-replay.5tZRi3/replay-summary.json) ·
[Scope release footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-renderer-strafe-scope-release.BYVjle/strafe-scope-release-comparison.mp4)

### Grip contact while moving and changing stance

The fitted Adjudicator ran matching 120 FPS sequences in Riggs’
Room with Steady Arms off and on. Each sequence covered standing
and crouched strafe reversals, shoulder aim, crouch entry and
standing up while aiming, and turning and aiming while prone.
Native snapshots confirmed the stances and shoulder aim. The
camera draw trace verified movement in both strafe directions.
Both runs preserved the four attachments and ammunition.

Across 5,732 sampled draws the support palm stayed within
0.22 mm of the fitted grip target. Its wrist moved at most
0.31 mm per draw relative to the grip and turned at most 0.18°.
The trigger wrist moved at most 0.20 mm per draw relative to the
weapon socket. The median draw interval was 8.44 ms in both runs.

The worn glove matched the rig wrist at the median sample for
every measured draw. Seventy individual measurements exceeded
10 mm. Each was within one sample of the start or end of its
draw, with at most one such reading per draw. The side-by-side
crouch footage shows the support hand follow the rifle through
each reversal in both settings.
[Crouched strafe footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-grip-replay.36h1EG/adjudicator-crouch-hip-reversal.mp4) ·
[Standing up with Aim held](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-grip-replay.36h1EG/adjudicator-stand-up-while-aiming.mp4) ·
[Grip measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-grip-replay.36h1EG/grip-movement-review.json)

### Diagonal reloads through stance changes

The fitted Adjudicator completed six tactical reloads at 120 FPS
in Riggs’ Room. Each run started with diagonal movement before
Reload and kept it through completion. With each Steady Arms
setting, the runs stayed standing, crouched during the reload,
or stood up during the reload. The stance changes occurred
about 0.59 s into the reload. Native first person stayed active.
Each reload consumed one spare and left 31 rounds. A follow-up
shot left 30. All four attachments remained fitted.

Across 1,005 sampled reload draws, the worn support glove matched
the submitted wrist at the median sample, and 1,467 observations
of the departing or replacement magazine matched its evaluated
position to the recorded precision. Around a stance change, the
support wrist moved by at most 6.72 mm between successive sampled
draws. The palm settled within 2 mm of the grip target 103–132 ms
after the native reload ended, then stayed within 0.14 mm in the
final measured draws.

The raw wrist reads also caught brief disagreements. The largest
was 153.1 mm on the last sample of a draw during the crouched
run-up, before Reload. The preceding nine samples agreed, and
the next sample agreed 0.62 ms later. The footage around that
read shows a continuous arm pose. This is a narrower check
than the reproduced sleeve flash on rifle returns above.
[Stance transition footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-stance-reload.JTdpuE/adjudicator-stance-reload-comparison.mp4) ·
[Reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-stance-reload.JTdpuE/stance-reload-review.json) ·
[Individual wrist reads](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-stance-reload.JTdpuE/stance-reload-wrist-audit.json)

### Sprint stops and rifle returns

The fitted Adjudicator ran six 90° takes in Riggs’ Room at
120 FPS. In each Steady Arms setting the player stopped a sprint
with the rifle out, drew the sidearm during a sprint before
returning to the rifle, and selected the rifle from a sprint
with the sidearm out. The camera advanced at 4.89–4.97 m/s
before the swap inputs. Native weapon reads confirmed the
sidearm and rifle draws. All four fittings and ammunition
were verified after each take.

The worn support glove and rig wrist agreed at the median
sample of all 1,211 completed rifle draws, including 55
around the four returns. Three first draws agreed within
1.68 mm on every sampled read. The Steady Arms on return
from the sidearm sprint had one divergent read at the
start of its first completed draw. The rig palette still
held the previous wrist fingerprint while the evaluated
palm was already in the new pose. The next read agreed
0.74 ms later. The recorded frames around the handoff
showed the rifle rising without the sleeve flash seen
in the RC78 comparison.
[Sprint return footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-sprint-replay.dUy29B/adjudicator-sprint-return.mp4) ·
[Sprint and weapon state measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-sprint-replay.dUy29B/sprint-review.json) ·
[First draw wrist reads](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-adjudicator-sprint-replay.dUy29B/first-return-wrist-order.json)

### Local regular rig candidate packages

An ordinary `build.sh --feel` rebuild matched the DLL used in the
Adjudicator movement and Penetrator scope sessions byte for byte.
The renderer traces in those sessions recorded 104 camera
corrections, all consumed and restored, with zero mismatched
packets, faults, or busy updates. Eleven offline suites passed
across camera continuity, field of view, grip, skin, head
logging, the placement editor, and casing measurements.

HellForge imported all three mods from the unpacked full bundle
into a clean test installation. In a second installation, the
TFP-only ZIP replaced RC78. NEST, DBF-MCM, and the saved TFP
settings retained their checksums. Both import paths contained
the same six TFP files and reported the same mod hash.
[Package receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-candidate-package.KM6tLT/candidate-package-receipt.json) ·
[TFP-only upgrade](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-candidate-package.KM6tLT/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-TFP-Only.zip) ·
[Full bundle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-candidate-package.KM6tLT/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate.zip)

### Camera roll on return from the Laser Cannon

The DLL extracted from the TFP-only upgrade ran two 5.33 s
Laser Cannon bursts at 120 FPS in Riggs’ Room. Both held a 90°
first-person projection through a diagonal strafe, a turn, and
two releases of shoulder aim. The rifle return exposed a
one-draw roll reset before the native camera setter took over.
With Steady Arms on, the displayed roll went from −2.16° to
zero and back to −2.10° in three successive draws. The same
reset appeared with Steady Arms off.

The first attached draw now carries the previous view's rotation
with the position. It uses the existing turn preview and the
latest head kick. If the renderer still holds the raw packed
camera, its matching update receives the rotation in the same
temporary local transform as the position correction. The
native regression starts with a rolled attachment pose and
checks the shown pose and the subsequent restore.

Matched 120 FPS replays reduced the largest rendered turn in
the rifle-return window from 2.17° to 0.41° with Steady Arms
on, and from 1.02° to 0.33° with it off. The packed node still
reported zero roll on the first patched draw. The rendered roll
continued from −0.98° to −0.99° and from −0.87° to −0.90°
respectively. The first-person firing duration and 90°
projection matched the packaged run, and the native beam
pitch step stayed around 0.45°. The fitted Adjudicator kept
all four parts and its ammunition through both swaps.
[Slow-motion rifle returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-rifle-rotation-trial.Fqqg5N/laser-rifle-rotation-comparison.mp4) ·
[Packaged baseline](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-laser-cannon-smoke.bUPVry/return-rotation-review.json) ·
[Patched return measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-rifle-rotation-trial.Fqqg5N/return-rotation-review.json)


#### Combined build after sustained Laser Cannon fire

The combined build from `00b7e33` ran six 5.33 s bursts at
120 FPS in Riggs’ Room. Each burst used diagonal movement
and two releases of shoulder aim. The first-person
projection stayed at 90°. The paired control takes still
showed the roughly 0.45° beam pitch step about 508 ms after
firing began.

On the six returns to the four-attachment Adjudicator, the
largest rendered orientation step in the return window
was 0.44°. The hip and aim-held returns matched both rig
wrists on all 250 sampled sleeve and glove draws. The
renderer applied and restored all 42 camera corrections
across the two sessions. The small scripted turn inputs
did not produce sustained yaw across rifle attachment,
so these takes verify the return after firing and the
aim-held switch. The final rollback reached the firing area
on RC79 with the original fittings, 30 rounds and eight spares.
[Camera and wrists on the first four returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/combined-laser-rifle-matrix.q1JoCx/combined-matrix-review.json) ·
[Follow-up timing measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/combined-laser-paced-turn.lMVWhG/combined-matrix-review.json) ·
[Slow-motion rifle returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/combined-laser-rifle-matrix.q1JoCx/combined-laser-rifle-returns.mp4)


The next replay used stronger turn input across the switch itself.
Both 120 FPS takes kept turning in the input direction through
attachment, including the take with Aim held. The largest rendered
step around the return was 0.745°. With Steady Arms on, the new
heading anchor advanced by 0.170° on the first rifle draw. All four
sleeves and gloves matched their rig wrists on that same draw and
on the other 83 sampled return draws. All 32 camera corrections
were consumed and restored. The 90° projection held through both
5.33 s bursts.
[Turning rifle-return footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-attaching-during-pan.xbNZCy/combined-laser-rifle-returns.mp4) ·
[Camera and wrist measurements on the first rifle draw](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/laser-attaching-during-pan.xbNZCy/combined-matrix-review.json)

The two local candidate archives contain the same tested DLL.
HellForge imported the full bundle into an empty test installation.
The TFP-only ZIP replaced RC79 in a separate installation and
preserved the checksums of NEST, DBF-MCM and the saved TFP
settings. Both import paths returned the same mod hash.
[Candidate package receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/combined-regular-rig-package.o5NX3e/package-receipt.json) ·
[RC79 upgrade receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/combined-regular-rig-package.o5NX3e/import-upgrade.json)


#### Laser Cannon retest from the packaged regular rig

The TFP-only ZIP from `9097f60` ran four 5.33-second
bursts at a 120 FPS cap in Riggs’ Room. Each Steady Arms
setting covered a turning hip return and an Aim-held
return to the fitted Adjudicator. Native samples
confirmed the intended Aim state on every first rifle
draw. Both diagonal strafing and two Aim releases during
each beam kept the 90° projection.

The renderer's local pitch moved 0.488–0.489° about
501–508 ms into each burst. The submitted camera moved
at most 0.041° on those draws. The same 0.490° local
pitch step appeared at 506 ms in the native third-person
control. No other local pitch step in the measured
wind-up window exceeded 0.16°. At the Aim transitions
during the beam, the largest rendered turn was 0.218°.

All four rifle returns kept turning in the input
direction across attachment. The largest orientation
step was 0.746° and the largest roll step was 0.034°.
All four sleeves and gloves matched their rig wrists
at median trace precision on 167 completed draws.
The renderer consumed and restored all 49 camera
corrections. Every take preserved the rifle's four
attachments and ammunition. The return clips sampled
104–115 FPS with occasional 17 ms gaps.
[Beam pitch, projection and Aim state](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-laser-turns.mInlq3/laser-pitch-and-video-review.json) ·
[Turning return and wrist measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-laser-turns.mInlq3/combined-matrix-review.json) ·
[Beam opening in slow motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-laser-turns.mInlq3/laser-beam-opening.mp4) ·
[Hip and Aim-held rifle returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-laser-turns.mInlq3/combined-laser-rifle-returns.mp4)

### Turning while returning to the fitted Liberator

Eight sidearm-to-Liberator returns ran at 120 FPS in Riggs’
Room with the Vertical Grip, standard magazine, and mounted
optic and muzzle attachment. Each Steady Arms setting covered
a stationary hip turn to the right and a diagonal walk with
shoulder aim held and the view turning left. Both routes ran
with a gentle and a faster input sweep. First-person FOV
stayed at 90° through the measured returns. The largest
rendered roll step was 0.046°. All 115 sampled rifle draws
around the returns had a median wrist difference of zero.
The camera moved during the shoulder-aim returns, and the
subsequent aim releases had rendered turn steps up to 0.25°.

The gentle hip turns still had a first draw that moved
0.11–0.12° against the look input. On those draws, the
raw packed camera was already moving in the commanded
direction. In one faster moving shoulder return, the
raw packed camera and rendered eye both moved 0.19°
against the look input. The other faster moving shoulder
return advanced 1.17° in one draw in the commanded
direction. The raw packed camera stepped 0.04° in the
opposite direction on that draw. A nearby input pulse
advanced 0.74°.
Look input kept advancing over the larger handoff
window in both faster cases. Frame-to-frame yaw
pacing remains open.
[Faster turns in slow motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-moderate-turn-returns.0SsA2w/liberator-turning-rifle-returns.mp4) ·
[Gentle turn measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-turning-rifle-return.gVCUOc/turning-return-review.json) ·
[Faster turn measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-moderate-turn-returns.0SsA2w/turning-return-review.json) ·
[Gentle return camera comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-turning-rifle-return.gVCUOc/yaw-reversal-audit.json) ·
[Faster return camera comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-moderate-turn-returns.0SsA2w/yaw-reversal-audit.json)

#### Pacing the first draw during a turn

The ordinary camera now estimates turn speed over recent
samples spanning up to 42 ms. That keeps a single mouse pulse
from setting the speed for the handoff. A recent reversal
takes precedence over the earlier motion. When the incoming
rig would move briefly against an ongoing turn, the carry can
correct it below the stationary angular threshold. The draw
preview and setter use the same estimate. Six native assertions
reproduced the pulse timing and direction errors on the
previous code and passed with the change.

The eight matched fitted Liberator returns ran at 120 FPS,
with both Steady Arms settings. In the gentle hip turns the
largest wrong-way draw fell from 0.124° to below 0.001°.
The faster moving shoulder returns lost the 0.19° wrong-way
draw and the 1.17° forward jump. Their biggest yaw steps
around attachment were 0.74°, the size of a nearby input
pulse. One faster hip return advanced 0.95° on attachment.
That route still has a brief acceleration to investigate.

All eight returns held 90° and the largest roll step was
0.043°. The median glove position agreed with the rig wrist
across all 116 sampled rifle draws. The four later shoulder
releases had individual rendered turn steps of at most 0.31°.
The renderer applied and restored all 42 camera corrections.
[Fast shoulder return comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-yaw-pacing-trial.MNCw0P/liberator-turn-pacing-comparison.mp4) ·
[Matched turn measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-yaw-pacing-trial.MNCw0P/yaw-pacing-comparison.json) ·
[Faster first-draw camera reads](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-yaw-pacing-trial.MNCw0P/faster-yaw-edge.json)

#### Starting the turn from the rendered heading

On the RC79 fast hip return, one mouse pulse reached the head
setter before it reached the renderer. The first rifle draw
advanced from that queued heading and added the turn estimate,
stepping 0.947°. The first attached draw now reads the matching
renderer camera and removes a queued yaw lead when it fits the
latest pulse and follows the pan. The next native setter starts
its usual ease from the same heading.

Eight fitted Liberator returns replayed the original gentle
and fast turns with both Steady Arms settings. The two fast
hip returns advanced 0.093° and 0.248° on their first attached
draws. Their largest steps around attachment were 0.745°,
the size of one mouse pulse. The renderer trace confirmed the
new anchor during the moving shoulder return with Steady Arms
off. The setter was 0.74° ahead of the previous view and the
first attached draw advanced 0.44°. A subsequent 23.2 ms draw
advanced 1.15° as that take briefly slowed.

The eight returns held 90°. Across 105 sampled rifle draws,
the median worn wrist matched its rig pose. The renderer
applied and restored all 43 corrections. The synthetic
turn replay checks the queued pulse, the following native
setter and the guards against a stale or opposing heading.
[Fast hip-return comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-rendered-yaw-anchor.vxE8dA/liberator-rendered-turn-comparison.mp4) ·
[Renderer anchor trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-rendered-yaw-anchor.vxE8dA/rendered-anchor-use.json) ·
[Faster return measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-rendered-yaw-anchor.vxE8dA/turning-return-faster.json)

The fast hip replay then ran six timings with each Steady Arms
setting. The sidearm wait varied by 0–37 ms while the mouse sweep
stayed the same. Four of the twelve returns caught a queued
0.745° pulse, two in each setting. Their first rendered rifle
steps were 0.170–0.203°. Their next steps were 0.498–0.595°
over 8.0–8.6 ms. Across all twelve returns the largest step
around attachment was 0.745°, and none moved against the turn.
The renderer applied and restored all 26 camera corrections.
[Fast hip phase measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-fast-hip-phases.fU3OVA/phase-review.json) ·
[RC79 and the matched queued-pulse retake](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-fast-hip-phases.fU3OVA/liberator-rendered-turn-comparison.mp4)

### Trigger-side sleeve and glove on RC79

A new report described an occasional one-frame arm flash. The
RC79 replay ran the fitted Liberator at 90° and 30 FPS and
sampled the sleeve and glove on each wrist. On two fast hip
returns with Steady Arms off, the right sleeve and glove held
a wrist 533.3 mm out of place for a completed draw. The left
garments matched their rig wrist on both draws. The head and
body visibility probe reported zero visible watched meshes
at the primary draw.

The redraw refresh now updates both named arm branches. Their
worn pieces use the same evaluated pose for the matching
skin update. The arm mask leaves the weapon socket and camera
out of the update. The fixture checks both wrist branches and
rejects an invalid wrist or camera link.

The arm-only build on RC79 replayed the three hip timings and
the shoulder-aim return with Steady Arms off. All 110
completed swap draws matched both rig wrists across the four
worn pieces, including the two timings with the RC79 gap.
The moving reload in that pass chambered a round and spent
one spare. Brief between-draw cuff offsets still appeared in
the raw samples. These readings settled before the completed
draws in the matched return windows.
[Matched cuff measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rc79-both-arms-redraw.lADvwG/paired-cuff-review-early.json) ·
[Right sleeve first-draw comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rc79-both-arms-redraw.lADvwG/right-sleeve-frame-offset.png)

With Steady Arms on, the same arm-only DLL repeated the four
swaps. Both sleeves and gloves agreed with the rig wrists on
all 112 completed swap draws at the precision of the trace.
[Steady Arms on replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rc79-trigger-arm-steady-on.VFU42l/arm-replay-review.json)

### Combined camera and sleeve fixes

One build from `00b7e33` ran both fixes at 90° and 120 FPS in
Riggs’ Room. Eight fitted Liberator hip returns covered four
swap timings with each Steady Arms setting. The largest yaw
step near the return was 0.745°, the size of one mouse pulse.
The renderer used the new heading anchor on two returns.
On those same draws, yaw advanced by 0.151° and 0.178° and
all four worn pieces matched their rig wrists. The renderer
applied and restored all 19 camera corrections.

The same session ran four fitted Adjudicator chambered reloads.
The player started walking diagonally before reloading and
either crouched or stood up during the reload. Both Steady
Arms settings stayed in native first person. Each reload
spent one spare, ended at 31 rounds and kept all four fittings.
The median sleeve and glove offsets were zero on both sides
in the completed draws of the sampled swap and reload windows.
[Camera and worn wrists on the same draws](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rc79-integrated-regular-rig.oM7Any/same-draw-camera-and-arm-examples.json) ·
[Moving reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rc79-integrated-regular-rig.oM7Any/stance-reload-review.json) ·
[Moving reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/rc79-integrated-regular-rig.oM7Any/adjudicator-stance-reload-comparison.mp4)

#### Packaged regular-rig wear at normal draw cadence

The TFP-only ZIP from `6bb35e5` ran twelve fitted Liberator returns
at roughly 119 FPS. Each Steady Arms setting covered four hip
turn timings, a moving return with shoulder aim held, and a return
early enough to interrupt the sidearm draw. Both sleeves and gloves
had zero median offset at the trace precision on all 194 sampled
completed draws. Three draws contained one late cuff reading above
10 mm. The next draw's first paired sample was aligned within
0.65 ms of each reading. The head and body visibility probe found
zero visible watched meshes on 36 sampled draws during the swaps.

The fitted Adjudicator ran four diagonal reloads at the same cadence,
with a stance change during each reload. All four retained native first
person, spent one spare and finished with a new magazine and 31 rounds
including the chambered round. Both sleeves and gloves showed zero
median offset on 677 sampled completed reload draws. The support
palm settled within 2 mm of its fitted grip 102–107 ms after Reload
ended.

The first recording stream delivered 60 FPS while the game drew at
119 FPS. The completed-draw palette measurements cover the sampled
draws independently of the video.
[Worn sleeve and glove measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-arm-presentation-120.kYkgQb/arm-presentation-review.json) ·
[Diagonal reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-arm-presentation-120.kYkgQb/stance-reload-review.json) ·
[Sidearm returns and moving reloads](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-arm-presentation-120.kYkgQb/regular-arm-presentation-review.mp4)

The windowed replay used Gamescope's `--nested-refresh 120` only
for the candidate launch. Its six rifle-return windows delivered
112–120 FPS on average and its two reload windows delivered
114–115 FPS. Some capture gaps reached 17 ms. The draw trace
covered 438 completed draws with zero median sleeve and glove
offset. Both moving reloads retained native first person and the
support palm settled within 2 mm of the fitted grip in about
108 ms. The individually inspected quick and held-Aim returns
showed the rifle rise without the previously reproduced sleeve
flash.
[Higher-rate footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-arm-video-120.nRFVq5/regular-arm-presentation-review.mp4) ·
[Capture cadence and completed draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-arm-video-120.nRFVq5/arm-presentation-review.json)

#### Aim and fire during the Adjudicator's moving regrip

On six uninterrupted diagonal reloads, the evaluated palm and the
renderer submitted the same grip-relative position near the end of
reload. In both Steady Arms settings, the palm settled within 2 mm
of its final position on the same draw, 102–108 ms after the reload
flag cleared.
[Paired palm trajectories](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-regrip-timing.yw2ryx/paired-adjudicator-regrips.json)

The fitted Adjudicator then kept moving diagonally through six tests
with late Aim, an early shot, or both. The magazine filled 126–139 ms
before the reload flag cleared. With the early shot alone, the game
cleared the flag and consumed the round in the same sampled update.
The palm was 82–94 mm from the fitted grip on that shot, and reached
stable contact at 240–242 ms. With Aim held from the last 265–278 ms
of reload, stable contact took 279–291 ms. Adding the shot to those
aimed reloads fired 20–27 ms after the flag cleared with the palm
64–68 mm from the grip. The tests retained native first person and
used one spare each.

The trace reported the shoulder shift limit during most of the late-Aim
return. The renderer and evaluated positions agreed near the end of the
reload. The long return is visible in grip space even when those two
poses agree.
[Late Aim and early-shot measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-regrip-interrupts.7UUHjw/regrip-review.json) ·
[Grip solver trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-regrip-interrupts.7UUHjw/regrip-limiters.json) ·
[Moving regrip footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-regrip-interrupts.7UUHjw/adjudicator-regrip-inputs.mp4)

The same DLL replayed the six sequences with the temporary
`fitted_reload=adaptive` arm capture enabled. Stable contact changed
by at most 9.5 ms across the matched takes. Late Aim still included
20–22 mm of outward hand travel before contact, or 25–26 mm
when the player also fired early. The shoulder shift limit was
active on 39–40 measured draws in each late-Aim return with either
setting. The standard return remains the default.
[Matched standard and captured-arm timings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-captured-regrip.V3CF1Z/captured-regrip-comparison.json) ·
[Grip-relative palm trajectories](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-captured-regrip.V3CF1Z/captured-regrip-trajectories.png)


A follow-up starts the grip-relative return once the native reload
has confirmed the support hand's departure and approach. This cue
applies to the chambered Adjudicator with its vertical grip when
Aim is active. The other branch still uses the original departure
threshold.

All four diagonal late-Aim takes, including the two with an early
shot, reached stable contact in 137–142 ms with Steady Arms on
and off. The previous build took 279–291 ms in the matched takes.
The palm closed the distance on every sampled draw from reload
exit through stable contact. The previous build moved 20–26 mm
away mid-reach. During the new returns, the grip-relative path was
active for 25 sampled draws in each take. The shoulder shift limit
did not activate in those draws.

Firing without Aim used the ordinary return. The palm was still
85–94 mm from the grip when the round fired and stable contact
took 245–268 ms, compared with 240–242 ms in the two baseline
takes. Both paths spent one spare and retained the fitted weapon
through each reload.
[Matched timings and grip distances](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-regrip-candidate.tAt8oJ/guided-regrip-comparison.json) ·
[Moving grip trajectories](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-regrip-candidate.tAt8oJ/guided-regrip-trajectories.png) ·
[Late-Aim comparison footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-regrip-candidate.tAt8oJ/adjudicator-late-aim-before-after.mp4) ·
[Grip solver trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-regrip-candidate.tAt8oJ/regrip-limiters.json)


The next build also keeps an owned hip reach active when fire
coincides with the end of a chambered Adjudicator reload. It
starts from the last displayed joints and finishes against the
moving grip. In both Steady Arms settings, repeat hip shots
stayed within one sampled update of reload exit. The palm was
82–93 mm off the grip on the shot. It then closed the distance
on every sampled draw and settled in 124–132 ms. The preceding
build took 245–268 ms with a brief 7–12 mm outward movement.

Four late-Aim replays on the same build settled in 139–152 ms
with no outward movement after reload exit. One Aim-and-fire
take fired as the reload flag cleared, about 26 ms earlier than
its preceding take. That take also had a 32 mm grip-relative
palm step 56 ms before reload exit as the grip-relative return
began. Repeat that Aim timing to check the handoff. Each test
used one spare, retained the four fittings and stayed in native
first person.
[Hip-shot and late-Aim replays](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-regrip.YnNZYB/guided-regrip-comparison.json) ·
[Hip-shot comparison footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-regrip.YnNZYB/adjudicator-hip-shot-before-after.mp4) ·
[Grip solver trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-regrip.YnNZYB/regrip-limiters.json)


A further pass started the late-Aim reach from the preceding
displayed chain in grip space. The sampled native approach
provides the initial speed. The fitted Adjudicator's first
guided draw moved the palm 11–13 mm in four diagonal Aim
replays with Steady Arms on and off. The preceding build
moved 22–32 mm on that draw. In the closest replay, Aim
became active 292 ms before reload exit and the shot shared
the sampled exit update. The step fell from 31.6 to 11.4 mm
and stable contact came 133 ms after the flag cleared.

All six reloads spent one spare and stayed in native first
person. The hip-shot controls settled in 126–134 ms. On
1,342 paired completed draws through the six reloads, all
four sleeve and glove offsets had zero median difference
from their rig wrists at trace precision. The raw reads
included 18 samples above 10 mm.
[First guided draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-handoff.zLv6xc/guide-entry-comparison.json) ·
[Before and after footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-handoff.zLv6xc/adjudicator-aim-handoff-before-after.mp4) ·
[Paired sleeve and glove measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-aim-handoff.zLv6xc/aim-handoff-cuff-review.json)


### Packaged regular-rig regression replay

The TFP-only ZIP from `9097f60` ran all six fitted Liberator
shoulder returns at 30 FPS, with three Aim timings and
both Steady Arms settings. One take entered shoulder Aim
on the first attached draw. The other five started Aim
while the camera was releasing its standing stride offset.
All five retained the offset on the first Aim draw. At
the 750 ms input timing, both takes entered Aim about
66 ms after the rifle returned. The camera advanced
131–133 mm on that draw, with the player's body advancing
123 mm. The earlier drop had moved the view 223–241 mm.

The lens held at 90° through all six Aim releases. In the
five-draw windows around those releases, rotation reached
at most 0.495° per draw and camera displacement differed
from the body's by at most 8.6 mm. Both sleeves and both
gloves agreed with their wrists at median trace precision
on 158 measured draws. Each take retained all four fittings
and ammunition.
[Packaged Liberator camera and sleeve measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-liberator-shoulder.7NtpJC/packaged-shoulder-review.json) ·
[Six shoulder returns in slow motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-liberator-shoulder.7NtpJC/liberator-shoulder-return-comparison.mp4)


The same DLL ran at a 120 FPS cap. The fitted Liberator
returned while turning, with Aim held, and before the
sidearm finished drawing in each Steady Arms setting.
The sleeve and glove trace also covered the subsequent
Aim release. All four pieces matched their wrists at
median trace precision on all 134 sampled draws.

The fitted Adjudicator crouched during a diagonal reload
with each Steady Arms setting. Both reloads spent one
spare, replaced the magazine, retained native first
person and ended at 31 rounds. Stable grip contact
returned 102–106 ms after the reload flag cleared. The
sleeve and glove offsets had a zero median on all 338
sampled completed draws in the two reload windows.

The recorder delivered 104–120 FPS across the measured
windows. The palette trace also captured 20 individual
offset samples above 10 mm. Each was followed by an
aligned paired sample within 2.025 ms.
[High-rate swaps and Aim releases](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-arms-120-retry.8xTOWr/arm-presentation-review.json) ·
[Stance-change reload measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-arms-120-retry.8xTOWr/stance-reload-review.json) ·
[Offsets and subsequent aligned samples](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-arms-120-retry.8xTOWr/worn-cuff-transients.json) ·
[Fast swaps and moving reloads in slow motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-regular-arms-120-retry.8xTOWr/regular-arm-presentation-review.mp4)

### Wide Bodycam scope returns and moving reloads

The combined build from `00b7e33` ran the four-attachment
Liberator Penetrator at 30 FPS in Riggs’ Room. The rendered
projection settled at 25.7° in scope and returned to the
120° Bodycam setting after a sidearm round trip, a stationary
release, four strafe releases and a diagonal reload in each
Steady Arms setting. The reloads began in scope with movement
already underway. The rendered lens passed through nine
intermediate projections and reached 120° about 0.38 seconds
after reload began.

Both reloads retained native first person, spent one spare
and ended with 46 rounds and all four attachments. Both
sleeves and gloves matched their rig wrists at the median
of all 92 sampled reload draws and 61 return draws. No
watched head or body mesh was visible on the 33 sampled
primary draws. The support palm returned within 2 mm of its
settled grip position about 54–59 ms after reload ended.
[First-pass wrist and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-wide-scope-reloads.jGSvg8/wide-scope-review.json) ·
[Projection through reload](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/integrated-wide-scope-reloads.jGSvg8/reload-projection-draws.json)

The first pass measured magazine contact with Steady Arms
off. The second take still used the original magazine
reference. A repeat on the same DLL reacquired the mounted
magazine before each take and traced both replacements.

In the repeat, the support glove touched the replacement
magazine on its first measured visible draw and maintained
contact through the 14 sampled insertion draws in each
setting. The magazine seated about 1.09 s after reload
began. All four worn pieces matched their rig wrists across
92 reload draws and 60 rifle-return draws. Each reload
chambered a round and preserved the four fittings.

[Side-by-side reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/pen-wide-magazine-replay.3HCNmv/wide-penetrator-moving-reloads.mp4) ·
[Visible magazine contact in both modes](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/pen-wide-magazine-replay.3HCNmv/penetrator-visible-magazine-seat.json) ·
[Repeat wrist and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/pen-wide-magazine-replay.3HCNmv/wide-scope-review.json)

The packaged `9097f60` build repeated this sequence on the
same fitted rifle at the 30 FPS cap. With Aim still held
after the sidearm swap, the first completed rifle draw
already reported full Aim in both Steady Arms settings.
The rendered lens eased to 27.2° before input released Aim
about 0.37 s later. Full uninterrupted scope reached 25.7°.
All stationary and strafing releases reached 120°. Both
moving reloads returned to 120° through nine intermediate
projections in 368–370 ms.

The support glove contacted the replacement magazine on
its first visible sampled draw and stayed in contact across
14 sampled insertion draws per setting. Grip contact
settled 55–57 ms after reload cleared. The median offsets
of both sleeves and both gloves were zero on 92 sampled
reload draws and 60 rifle-return draws. None of the watched
head or body meshes was visible on the 34 sampled primary
draws. Both reloads ended at 46 rounds with one spare spent
and all four attachments retained.

[Packaged scope transitions](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-scope-regrip.T90zgm/scope-edge-review.json) ·
[Wrist and visibility measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-scope-regrip.T90zgm/wide-scope-review.json) ·
[Magazine contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-scope-regrip.T90zgm/penetrator-visible-magazine-seat.json) ·
[Moving reload footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-scope-regrip.T90zgm/wide-penetrator-moving-reloads.mp4)

#### Right-edge flash on a scoped holster

On `9097f60`, the fitted Liberator Penetrator switched to
the sidearm from full scope at 120° Bodycam and a 120 FPS
cap. When standing with Aim held, both Steady Arms settings
showed a dark rounded mesh at the far-right edge for two
captured frames, 13–22 ms after the native transition began.
The standing take that later released Aim on the sidearm
showed it for three captured frames with Steady Arms on.
The inspected strafing take kept the rounded mesh out of
view. The rear sight or receiver of the lowered gun also
crossed this part of the frame. The rounded mesh has no
confirmed identity.

At those times, the primary draw logged zero visible meshes
among the 34 watched head, torso, and shoulder meshes. The
swap mask logged 20 sleeve mesh writes and 20 restores per
draw. A second read-only trace followed both wrist pairs
through the head-camera transition. On the first sampled
Steady Arms-on standing holster draw, both trigger-side
worn pieces were 293 mm from the first-person rig wrist.
That comparison spans the head-camera interval, when the
game re-parents the pieces to the body. The video is the
evidence of visibility. Both wrist pairs agreed at the median
trace precision after the native sidearm camera resumed.

At the 120 FPS cap, the peak eye steps were 32–34 mm while
standing and 37–38 mm while strafing, with the lens reaching
120° on every measured holster. The preceding stationary
30 FPS replay peaked at 106–108 mm in both settings, close
to the 107–109 mm control on `00b7e33`. The fast capture
expired before the last strafing holster with Steady Arms off,
and before its rifle return with Steady Arms on.

[Standing swap footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-holster-120.8IAeYz/standing-held.mp4) ·
[Frames of the flash with Steady Arms off](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-holster-120.8IAeYz/edge-standing-held-steady-off.png) ·
[Frames of the flash with Steady Arms on](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-holster-120.8IAeYz/standing-held-first-holster-edge.png) ·
[Capture timestamps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-holster-120.8IAeYz/edge-flash-frames.json) ·
[Wrist trace across holster](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-holster-120.8IAeYz/transition-cuff-review.json) ·
[120 FPS camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-holster-120.8IAeYz/holster-review.json) ·
[30 FPS camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-wide-scope-regrip.T90zgm/holster-review.json)

The same packaged DLL ran nine standing holsters at the
120 FPS cap with Steady Arms on and Aim held. The fitted
Penetrator used the 4× Combat Scope, then the 2× Tube Red
Dot, then the 4× again. Each fitting ran three swaps and
kept the same three other attachments. Each rifle returned
directly to full Aim after the sidearm. The view started at
25.7° on the 4× and 30.0° on the 2×. Both reached 120°
during the swap. Peak camera steps were 31–34 mm on the
4× and 28–30 mm on the 2×.

The rounded right-edge mesh appeared in all nine takes.
It showed a wider rim with visible raised details on the
4× and a slimmer rim on the 2×. Projecting the exact
mounted optic from its sampled world nodes aligned with
the optic during steady Aim. During holster, the computed
silhouette covered only part of the visible flash in some
frames and missed it in others. Testing a closer projection
plane did not change those bounds. The visual changes
point to the optic. A draw-time isolation of the attachment
is still needed to confirm which mesh causes the flash.

[All nine right-edge frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-holster-optic-pair.tS53ki/optic-holster-edge-comparison.png) ·
[4× projection and footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-holster-optic-pair.tS53ki/combat-before-holster-swap-standing-held-1-projection.png) ·
[2× projection and footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-holster-optic-pair.tS53ki/tube-holster-swap-standing-held-1-projection.png) ·
[Camera and attachment measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-holster-optic-pair.tS53ki/holster-review.json)

An in-game isolation on the same fitted 4× rifle confirmed
the optic caused this flash. The diagnostic hid only the
optic's four camera mesh rows during the local head-camera
swap. It left the receiver available to draw and restored
the optic's camera visibility after each draw. The rounded
mesh appeared in both original takes, disappeared in both
masked takes, and returned in both takes after turning the
mask off. All six swaps returned to full Aim with the same
rifle and attachments.

[Optic visible, hidden, and visible again](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/optic-only-holster-control.N5GkFR/optic-isolation-comparison.png) ·
[Visibility writes and captured frame times](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/optic-only-holster-control.N5GkFR/optic-isolation-review.json)

The fix finds the optic on the equipped local receiver
during a scoped swap and uses the existing camera-pass
restore. The 120 FPS candidate replayed three standing
holsters per optic. The 4× ran with Steady Arms off and
the 2× ran with it on. All six masked the optic in the
first part of the holster and recorded the corresponding
restores. None showed the rounded flash in the inspected
frames. The receiver remained visible where it crossed
the frame, and all six returned to full Aim with the
optic visible and the four fittings unchanged.

Peak eye steps were 32–34 mm on the 4× and 29–31 mm on
the 2×. Both lenses reached 120°. Direct Aim release and
hip swaps produced zero optic-mask writes on both fittings.
The head visibility, camera veil, smoothing, continuity,
and engine binder tests passed. This candidate was run at
the 120 FPS cap.

[Frames from all six fixed holsters](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-optic-mask-candidate.YANmWK/automatic-optic-mask-frames.png) ·
[Mask, restore, and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-optic-mask-candidate.YANmWK/automatic-optic-mask-review.json)

The same `7f14b07` DLL repeated the swap at the 30 FPS cap
with the 120° Bodycam setting. Each optic ran three standing
swaps and one strafing swap. The 4× ran with Steady Arms off
and the 2× ran with it on. On all eight first head-camera
draws, the render log recorded all four optic rows masked and
restored. The rounded flash stayed out of the captured
frames. Every rifle returned to full Aim with the optic
visible and all four fittings present. Direct Aim release
and the hip swap produced zero optic-mask writes on both
fittings.

The standing eye steps peaked at 104–110 mm on the 4× and
86–91 mm on the 2×. Each strafing take peaked at about
115 mm. The capture stream had gaps of up to 50 ms. The
first-draw mask and restore records cover the holster edge
independently of those gaps.

[First frames of all eight holsters](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-optic-mask-30.6Q50L4/optic-mask-30-first-draws.png) ·
[Strafing swaps at 30 FPS](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-optic-mask-30.6Q50L4/scoped-strafe-swap-30.mp4) ·
[First-draw mask and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-optic-mask-30.6Q50L4/optic-mask-30-review.json)

#### Pacing the forward move at 30 FPS

During a standing scoped holster, the head clearance
could move the eye forward by about 220 mm in 100 ms.
The renderer now gives larger scoped corrections more
time to ease in. The fixed-cadence fixture measured a
93 mm peak step before the change and 72 mm after it.
The camera veil, smoothing, and continuity suites passed
2,366, 1,415, and 3,394 checks.

At the 30 FPS cap and 120° Bodycam, the fitted 4× Combat
Scope replayed three standing holsters with Steady Arms
off. Peak forward steps fell from 102–108 mm to 73–74 mm.
The eye reached within 8 mm of its final observed clearance
in 132–134 ms, about one draw later. On the fitted 2× Tube
Red Dot with Steady Arms on, peak forward steps fell from
82–88 mm to 75 mm. During the strafing replays, the peak
forward steps were about 45 mm on the 4× and 22 mm on the 2×.

All eight scoped replays masked and restored the optic on
the first holster draw, opened to 120° on the sidearm, and
returned the rifle to full Aim. The captured holster frames
showed no optic flash. Ordinary Aim release and hip swaps
recorded zero optic masks on both fittings.

[Standing holster before and after](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate.1UFjkd/scope-clearance-30-before-after.mp4) ·
[Consecutive primary draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate.1UFjkd/clearance-draw-comparison.json) ·
[First-draw optic measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate.1UFjkd/optic-mask-30-review.json)

The exact paced DLL repeated the swaps at the 120 FPS
cap. Across three matched standing holsters per optic,
peak forward steps fell from 28.5–28.8 mm to 20.1–20.3 mm
on the 4× and from 24.2–25.4 mm to 20.3–20.8 mm on the 2×.
The 4× reached within 8 mm of its final observed clearance
in 126–127 ms. The measured forward steps during the two
strafe replays peaked at 12.6 mm on the 4× and 7.8 mm on
the 2×.

All eight first holster draws masked and restored the
optic. The rounded flash stayed out of the captured
frames, and the rifle returned to full Aim in every take.
The direct Aim-release controls kept the lens opening
toward 120°. They reached it in 320–343 ms, with zero
optic-mask writes on either direct release or hip swap.

[120 FPS standing holster before and after](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate-120.bapZoo/scope-clearance-120-before-after.mp4) ·
[Consecutive draw measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate-120.bapZoo/clearance-fast-comparison.json) ·
[First-draw optic records](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate-120.bapZoo/first-optic-draws.json) ·
[Rendered lens on direct Aim release](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/scoped-clearance-rate-120.bapZoo/direct-lens-review.json)

### Starting a reload while moving diagonally

The DLL extracted from the `11847f2` TFP-only package
ran eight reloads at the 30 FPS cap on the four-fitted
Adjudicator in Riggs’ Room. Each Steady Arms setting ran
a straight diagonal reload, late shoulder Aim, first
chambered hip shot, and a change of strafe direction with
late Aim and an early shot. Player positions confirmed
movement along both axes before Reload and during the
return to the grip in all eight takes.

The worn glove touched the replacement magazine on its
first visible draw in every take. The median visible
surface gap stayed at 0 mm through seating at 1.220–1.223 s.
The four sleeve and glove pairs had zero median separation
on each take. For the straight, late-Aim, and reversing
takes, the palm settled within 2 mm of the foregrip
148–155 ms after Reload cleared. The maximum subsequent
gap across all eight takes was 0.154 mm.

In the two hip takes that fired the instant Reload cleared,
the hand was still 126–159 mm from the foregrip at the shot
and settled after 183–187 ms. Its largest measured steps
near the end of those reloads were 47–60 mm. The reversing
late-Aim takes fired around 40 ms after Reload cleared, with
51–52 mm left to the grip. The Steady Arms off hip take
also held almost the same palm position over the 33 ms
interval spanning the shot. The earlier 120 FPS hip takes
used different native reload timings, so comparing those
shots directly leaves the effect of frame rate unresolved.

[Straight diagonal reload, slowed to half speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/adjudicator-hip-30.mp4) ·
[Diagonal reversal with late Aim and early shot](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/adjudicator-reversing-late-aim-early-shot-30.mp4) ·
[First available hip shot](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/adjudicator-early-shot-30.mp4) ·
[Visible magazine contact](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/diagonal-visible-magazine-seat.json) ·
[Movement](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/regrip-movement.json) ·
[Return to the grip](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/regrip-review.json) ·
[Sleeve and glove continuity](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-adjudicator-moving-reloads-30.2RfDER/aim-handoff-cuff-review.json)

#### First hip shot while the support hand is still returning

At 30 FPS, firing can clear a chambered Adjudicator reload
on the first draw that enters the normal return window.
The arm then redraws its saved pose for a second time
before advancing toward the foregrip. The fix gives the
existing curve the elapsed draw time when the native wrist
is approaching after a sustained departure and the saved
pose came from the preceding draw.

Riggs’ Room reproduced that transition on the fitted rifle
with both Steady Arms settings. The native wrist entered
the shot draw with a 159 mm grip gap and a 25 mm carry gap,
matching the original pause. The packaged build moved the
mod's wrist by 0.08 mm over that draw interval. The revised
build moved it 21.6 mm toward the grip in each setting.
The palm settled 148–154 ms after reload clear, compared
with 183 ms in the original pause. The game could still
fire as the hand returned.

The other four early-fire takes crossed the reload boundary
after the grip solver already owned the reach. All six
takes confirmed diagonal movement and maintained magazine
contact from the first visible draw through seating. A replay
using the original recorded arm chain and draw cadence
also moved the palm on the first firing draw and reached
the same hold one draw earlier.

After the six takes, the game window closed but the
crash-handler process held the session open. HellForge
ended it after 30 seconds. The run produced no dump.

[Matched hip-shot footage at half speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-elapsed.D4Jnfp/adjudicator-matched-hip-shot-30.mp4) ·
[First firing draw and settled contact measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-elapsed.D4Jnfp/hip-shot-draw-comparison.json) ·
[Visible magazine contact](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-elapsed.D4Jnfp/diagonal-visible-magazine-seat.json) ·
[Packaged solver replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-elapsed.D4Jnfp/replay-baseline.csv) ·
[Revised solver replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-elapsed.D4Jnfp/replay-verified-source.csv)

#### 120 FPS checks and preview archives

The same `4bbc919` DLL ran eight diagonal reloads at the
120 FPS cap on the four-fitted Adjudicator. The median
draw interval was 8.37–8.42 ms. Six replays matched the
previous late-Aim, early hip shot, and combined inputs
with Steady Arms on and off. Their palms settled within
2 mm of the foregrip 120–136 ms after Reload cleared,
within 12 ms of the corresponding earlier takes. The
two direction reversals settled in 128–133 ms.

The glove and replacement magazine touched on their
first jointly visible draw in all eight takes. The
magazine draw preceded glove visibility by 8–18 ms,
while the measured median surface gap was zero through
seating. On 1,795 paired sleeve and glove draws, the
median wrist offsets were zero. Each of the 24 readings
above 10 mm occurred once within its render stamp.
Other readings from those same stamps showed alignment.

The candidate quit with exit code zero. RC79 was then
restored in Riggs’ Room with the same four fittings,
30 rounds and eight spare magazines.

[Diagonal reversal footage at half speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/adjudicator-reversing-late-aim-early-shot-120.mp4) ·
[Matched timing and movement measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/high-cadence-review.json) ·
[Magazine visibility and seating](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/diagonal-visible-magazine-seat.json) ·
[Brief cuff readings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/brief-cuff-samples.json)

Both local preview ZIPs contain the exact DLL loaded in
the 30 and 120 FPS runs. A clean install from the extracted
full bundle imported True First Person, NEST and DBF-MCM.
A direct TFP-only import over the previous preview kept
the companion files and saved settings byte-for-byte.

[TFP-only upgrade ZIP](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-4bbc919-TFP-Only.zip) ·
[Full bundle ZIP](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-4bbc919.zip) ·
[Archive receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/package-receipt.json) ·
[Clean import](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/import-clean.json) ·
[Upgrade import](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/adjudicator-hip-shot-120.vfNFxw/import-upgrade.json)

### Fitted Liberator returns after stance and reload interruptions

The `4bbc919` TFP-only ZIP ran eight fitted Liberator
returns at the 120 FPS cap. Each Steady Arms setting
ran a quick hip return, a sprint into a crouched Aim
return, a quick crouched Aim return, and a sidearm draw
that interrupted a moving reload. Both interrupted
reloads put the rifle back in shoulder Aim with one
round chambered and the magazine removed. Resuming
reload spent one spare and restored all four fittings
and 31 rounds.

The median sleeve and glove offsets were zero across
250 paired completed draws spanning the returns and
Aim releases. Six draws contained a brief larger raw
reading. The first measured draw in each of the eight
returns was within 6.4 ms of the native return state.
The recording delivered 104–121 FPS across the
measured windows, with gaps up to 17 ms.

The support palm settled within 2 mm of its fitted hold
189 ms after the hip return with Steady Arms off and
277 ms with it on. The six aimed returns entered
shoulder Aim on the first native rifle draw and seated
the hand 383–396 ms later. Their grip traces flagged
the shoulder translation limit on 43–45 writes each
before contact. At 220–300 ms the median palm gap was
74–85 mm. This leaves a repeatable delay to investigate
in the aimed rifle raise.

[The four returns in both Steady Arms settings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-liberator-interrupted-reload.gtZRCm/liberator-chained-returns-120.mp4) ·
[Completed sleeve and glove draws](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-liberator-interrupted-reload.gtZRCm/arm-presentation-review.json) ·
[Grip-relative palm paths](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-liberator-interrupted-reload.gtZRCm/liberator-return-grip-contact.json) ·
[Shoulder limit measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/packaged-liberator-interrupted-reload.gtZRCm/liberator-return-limiter-review.json)

#### Solving the aimed return from the shoulder's current position

Aim cleared the ordinary fitted-weapon raise state before
the support arm could finish its reach. The fitted
Liberator now retains that state in Aim and solves from
the shoulder position available on the current draw.
A sidearm draw interrupted before completion uses the
existing local redraw cue to start the same reach when
the rifle returns.

At the 120 FPS cap, the six aimed returns reached the
foregrip in 184–191 ms, compared with 383–396 ms on
the previous build. The peak grip-relative palm step
across these aimed reaches was 10.9 mm. The two hip
controls settled within 3 ms of their earlier takes.
Both interrupted reloads preserved the chambered round
and resumed with the four fitted parts and 31 rounds.
The sleeve and glove medians were zero on all 250 paired
draws around the returns and Aim releases.

[Magazine-out return before and after](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/liberator-aimed-return-steady-off-before-after.mp4) ·
[Matched timings and frame-to-frame movement](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/fitted-raise-comparison.json) ·
[Sleeve and glove measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/arm-presentation-review.json)

The same `e7e7a59` DLL ran the eight routes at the
30 FPS cap. The six aimed returns settled in 213–217 ms.
Peak grip-relative palm motion reached 38.4 mm on the
crouched fast return at a median interval of 33.4 ms.
The two hip controls settled in 284 and 317 ms. All 64
paired sleeve and glove draws in the return and release
windows had zero median offset. Both interrupted reloads
retained one chambered round with the magazine out and finished
at 31 rounds and four fittings when resumed.

Both sessions quit with exit code zero. RC79 was restored
in Riggs’ Room with the fitted Adjudicator, 30 rounds and
eight spare magazines. Both preview ZIPs contain the DLL
tested at 30 and 120 FPS. The extracted full bundle
passed a clean import and the TFP-only ZIP updated the
previous preview with its companion files and saved
settings intact.

[30 FPS return footage](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw-30.Qcp6kY/liberator-chained-returns-30.mp4) ·
[30 FPS grip motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw-30.Qcp6kY/liberator-return-kinematics.json) ·
[TFP-only ZIP](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-e7e7a59-TFP-Only.zip) ·
[Full bundle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-e7e7a59.zip) ·
[Package receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/package-receipt.json) ·
[Import checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-aimed-interrupted-redraw.Nvoxwm/import-upgrade.json)

#### Quick hip return before the sidearm finishes drawing

The same-rifle redraw cue now starts the fitted Liberator's
bounded reach at the hip. At 30 FPS the native sidearm
transition had begun in both matched quick returns. The
rifle came back before the sidearm finished drawing.
The support palm settled in about 215 ms with either
Steady Arms setting. The previous build took 284 ms
with Steady Arms off and 317 ms with it on. The
shoulder translation limit flagged one write per take,
down from seven and eight. Peak grip-relative palm
steps on the matched hip returns were about 32 mm.

The later hip returns also settled in 214–216 ms.
All six aimed controls remained within 7 ms of their
previous takes. The sleeve and glove medians were zero
on 74 paired completed return and Aim-release draws.
Both magazine-out returns still resumed to 31 rounds
and all four fitted parts.

[Matched 30 FPS hip return at half speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue.62ZmVl/liberator-hip-return-steady-on-before-after.mp4) ·
[Timing, palm motion, and native switch states](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue.62ZmVl/hip-redraw-comparison.json)

At the 120 FPS cap, the matched Steady Arms quick hip
return settled in 194 ms, down from 278 ms. With
Steady Arms off it remained within 4 ms of the
previous take. Both later hip returns began during
diagonal movement, with regrip in 187–191 ms and peak
palm steps under 10 mm. The six aimed controls stayed
within 7 ms of the previous takes, including both
magazine-out returns. All 285 paired completed return
and Aim-release draws had zero median sleeve and
glove offsets. The recording had gaps up to 17.3 ms.

Both runs exited cleanly and restored RC79 in Riggs’
Room with the fitted Adjudicator, 30 rounds, a chambered
round and eight spare magazines. Both preview archives
contain the same tested DLL from `b4aad8b`. HellForge
imported the extracted full bundle into a clean profile
and applied the TFP-only ZIP over the previous preview
with saved settings intact.

[Matched 120 FPS hip return at half speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/liberator-hip-return-steady-on-before-after.mp4) ·
[120 FPS return and movement measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/arm-presentation-review.json) ·
[120 FPS grip comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/hip-redraw-comparison.json) ·
[TFP-only ZIP](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-b4aad8b-TFP-Only.zip) ·
[Full bundle](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/packages/True-First-Person-0.7.1-HellForge-25480438-Candidate-b4aad8b.zip) ·
[Package receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/package-receipt.json) ·
[Clean import](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/import-clean.json) ·
[Upgrade import](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/import-upgrade.json)

#### Cloth at the right edge after a moving reload interruption

With the fitted Liberator, walk forward-left and reload.
Select the sidearm while the magazine is out. Keep moving
and hold shoulder Aim as the rifle returns. In Riggs’ Room
at 90°, this sequence exposed a dark textured mesh at the
right edge with both Steady Arms settings.

At the 30 FPS cap, the largest intrusion appeared 75 ms
after the first confirmed native shoulder-Aim state with
Steady Arms on and 108 ms after it with Steady Arms off.
The earlier `e7e7a59` build showed the same intrusion
with Steady Arms on. The 120 FPS footage of `b4aad8b`
shows the mesh on eight consecutive captured frames in
each setting. All 37 paired completed cuff draws in the
two 120 FPS return windows had zero median separation
between the worn pieces and their rig wrists. The two
30 FPS windows showed the same wrist agreement across
ten paired draws. The obstructing mesh is unidentified.

[30 FPS cloth intrusion at quarter speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/arm-frame-review.KISXvP/reload-return-cloth-quarter-speed.mp4) ·
[120 FPS edge frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/arm-frame-review.KISXvP/reload-return-cloth-120-detail.jpg) ·
[30 FPS cuff measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue.62ZmVl/arm-presentation-review.json) ·
[120 FPS cuff measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/liberator-hip-redraw-cue-120.jMlCKn/arm-presentation-review.json)

The exact same DLL replayed the sequence twice in each
Steady Arms setting at 30 FPS with the render-time camera
carry disabled. The right edge stayed clear in all four
recorded return windows. Each interrupted reload retained
one chambered round and resumed to 31 rounds with all four
attachments. The largest rendered camera step increased
from 75–76 mm to 154–160 mm. Disabling carry exposed a
camera snap. A production fix needs to preserve the smoother camera
move while clearing the right edge.

The alternate session had darker lighting. The comparison
crops brighten those frames for inspection. The full
recordings and camera measurements retain their original
values.

[30 FPS camera-carry comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/arm-flash-entry-control.hvxNvU/carry-ab-30.jpg) ·
[Carry on camera steps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/arm-frame-review.KISXvP/camera-motion-30.json) ·
[Carry off camera steps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/arm-flash-entry-control.hvxNvU/camera-motion-30.json)

The 120 FPS visibility test kept the same camera carry on
all five fitted Liberator returns with Steady Arms on. The
unmasked take, the avatar-mesh mask, and the base rig mask
all showed the right-edge intrusion. The avatar replay
masked and restored 37 camera rows on 23 logged draws. The
base rig replay did the same for three to five rows on each
of 23 logged draws.

Masking the four worn arm pieces attached to the
first-person rig cleared the edge across all 34 captured
return-window frames. The mask restored all 20 camera rows
on each of 24 logged draws. The final unmasked replay
showed a smaller intruding strip on frame 338. The peak
rendered camera step was 17.2–17.6 mm across the five
replays. Each reload kept one chambered round through the
interruption and finished with 31 rounds and all four
attachments. These observations cover the diagnostic masks.

[Matched right-edge frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-mesh-replay.MPzh8l/visibility-groups-120.jpg) ·
[Complete final unmasked return](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-mesh-replay.MPzh8l/liberator/faster/control-last/all-frames-120.jpg) ·
[Complete return with worn arm pieces masked](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-mesh-replay.MPzh8l/liberator/faster/rig-worn/all-frames-120.jpg) ·
[Masked rows, restores, and camera steps](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-mesh-replay.MPzh8l/mask-review.json)

The individual right-arm masks identified the inner sleeve
at appearance layer 1, slot 7. The first unmasked take
showed the flash. The right edge stayed clear on both
takes with that piece masked, and the unmasked take
between them reproduced the flash. The mask restored
five camera rows of the same rig-linked renderer, unit
2180, on each of 47 logged draws.

Masking the outer right arm piece at layer 0, slot 7,
left the flash visible. Its five rows restored on all
23 logged draws. The final unmasked take also reproduced
the intrusion. All six takes kept the camera carry, with
a peak rendered eye step of 17.1–17.9 mm. Each resumed
reload ended with 31 rounds and all four fittings. The
inner mask establishes the source and also hides the
visible sleeve. A pose correction still needs to preserve
the garment through the return.

[Inner sleeve comparison at one-eighth speed](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-right-sleeve.hsqRLw/control-first-and-right-inner.mp4) ·
[All six comparison rows](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-right-sleeve.hsqRLw/visibility-groups-120.jpg) ·
[Draw masks, identities, restores and camera motion](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-right-sleeve.hsqRLw/mask-review.json) ·
[Capture identity and fitting checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/return-visibility-right-sleeve.hsqRLw/capture-verification.json)

#### Moving the right inner sleeve's collar during the return

A diagnostic build lowered the right inner sleeve at its
two named collar links during the incoming shoulder-Aim
carry. It used the existing collar pose writer and eased
the links back to their native positions. The sleeve
kept its usual camera visibility.

The fitted Liberator ran five returns at the 120 FPS cap.
Both unmodified takes showed the flash. The 70 mm and
140 mm collar adjustments cleared it in Steady Arms-on
takes. A 140 mm take with Steady Arms off also cleared
it. The trace showed two held collar nodes throughout
the 26 logged correction draws of each adjusted take.
The five peak rendered camera steps were 17.4–17.6 mm.
The arm-drive suite and collar fixture passed.

[Unmodified return and 70 mm collar replay side by side](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-pose.9Ck8H8/control-first-and-drop-seven.mp4) ·
[Five capture comparisons](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-pose.9Ck8H8/visibility-groups-120.jpg) ·
[Collar and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-pose.9Ck8H8/collar-review.json) ·
[Capture identity and fitting checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-pose.9Ck8H8/capture-verification.json)

The same DLL ran the completed 30 FPS Steady Arms-on
control and both collar offsets. The control showed
the right inner sleeve on several captured frames.
At 70 mm and 140 mm, a strip still appeared on the
first captured return frame. The next frames were
clear with either offset. Peak camera steps for
those three takes were 74.5–76.2 mm. The unmodified
Steady Arms-off take peaked at 75.8 mm. The added
uninterrupted reload then crossed the firing-area
guard and ended the session during the first
adjusted Steady Arms-off leg. RC79 restored cleanly.

[30 FPS unmodified control](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-30.i9FgRq/liberator/faster/control-first/visibility-30.jpg) ·
[70 mm return](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-30.i9FgRq/liberator/faster/drop-seven/visibility-30.jpg) ·
[140 mm return](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-30.i9FgRq/liberator/faster/drop-fourteen/visibility-30.jpg)

Applying the same collar pose before the scene update
cleared the first 30 FPS return frame. The unmodified
Steady Arms-off control showed the sleeve at the edge.
The 70 mm early replay with Steady Arms off and the two
140 mm early replays, one in each setting, stayed clear
in the inspected return frames with the sleeve visible.
Both collar links were held in the scene stage on each
of the six recorded correction draws per adjusted take.
The 70 mm take’s first scene write preceded the next
preparation sample by 33 ms. The four peak camera steps
were 74.4–75.8 mm. All interrupted reloads finished at
31 rounds with the four fittings intact.

An ordinary shoulder Aim release and an uninterrupted
diagonal reload triggered zero collar corrections.
The reload covered both movement axes, spent one spare
magazine, and finished with 31 rounds. The collar
fixture and all 77 write-point checks passed. The
scene-stage code is a diagnostic build.

[30 FPS control and early 70 mm replay](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-scene.BJJTYj/control-off-and-early-seven-off.mp4) ·
[All four right-edge comparisons](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-scene.BJJTYj/visibility-groups-30.jpg) ·
[Scene-stage collar and camera trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-scene.BJJTYj/collar-review.json) ·
[Ordinary reload and Aim-release controls](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-scene.BJJTYj/no-swap-review.json) ·
[Capture identity and fitting checks](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-collar-scene.BJJTYj/capture-verification.json)


#### Regular-rig collar fix at 30 and 120 FPS

Commit `e1ce84f` applies the 140 mm correction to the right inner
sleeve’s two collar links before the engine queues the scene’s skin
matrices. It follows the correction through preparation and blends
back to the native pose. The trigger requires a recent local weapon
swap out of the head camera and a return to the same player's native
shoulder aim in the same render world. The existing camera carry
continues through the return.

At 90° in Riggs’ Room, all 80 captured frames around the four fitted
Liberator returns stayed clear of the right-edge sleeve flash. The
same default DLL ran at both frame caps with Steady Arms on and off.
The 120 FPS Steady Arms-on capture had gaps up to 16.7 ms. The trace
held two collar links on six scene samples per return at 30 FPS and
on 26 scene samples per return at 120 FPS. Peak rendered eye steps
were 74.85–75.78 mm at 30 FPS and 17.24–17.31 mm at 120 FPS. Each
resumed reload finished at 31 rounds with its four attachments
fitted.

At both caps, a forward-right uninterrupted reload spent one spare
magazine and finished at 31 rounds. It and an ordinary shoulder-aim
release triggered zero collar corrections. The Feel build and
arm-drive, arm-piece, write-point and engine binder fixtures passed.
Wider FOV and other outfits still need a live check on this DLL.

[30 FPS slow-motion comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-30.cqmxuum1/liberator-return-comparison.mp4) ·
[30 FPS collar and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-30.cqmxuum1/collar-review.json) ·
[120 FPS collar and camera measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-120.wjnxud35/collar-review.json) ·
[120 FPS Steady Arms on](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-120.wjnxud35/liberator/faster/steady-on/all-return-frames.jpg) ·
[120 FPS Steady Arms off](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-120.wjnxud35/liberator/faster/steady-off/all-return-frames.jpg) ·
[120 FPS reload and ordinary aim release](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-120.wjnxud35/normal-reload-and-aim-release.jpg)

Both candidate sessions exited cleanly and restored RC79 in Riggs’
Room. The final loadout check verified the fitted Adjudicator with
30 rounds, a chambered round and eight spare magazines.

[Restored RC79 session](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-120.wjnxud35/restored-ready.json) ·
[Restored fitted loadout](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/right-sleeve-regular-120.wjnxud35/restored-loadout.json)


#### Wide-view Adjudicator and an early Aim release

At 120° hip FOV, the arm-drive fixture found that the shoulder
return could bring the normal hip collar offset into the native
arm path while Steady Arms was off. This moved the left inner
sleeve during a right-sleeve correction. Commit `262d4a3`
limits that path to the right inner sleeve. The fixture now
checks that the left sleeve stays on its game pose and that the
right sleeve returns to its game pose when the correction ends.
The fixture failed before the change. The Feel build and the arm
drive suite passed after it.

The same fitted Adjudicator ran four 30 FPS returns in Riggs’
Room on each build. The revised build ran a held Aim return and
a release about 165 ms after native shoulder Aim in both Steady
Arms settings. The render trace verified the 120° hip projection.
The right edge stayed clear in all 33 recorded return frames.
Peak rendered eye steps were 69.23–71.60 mm. Each interrupted
reload returned to 31 rounds with all four attachments. The
uninterrupted diagonal reload also finished at 31 rounds and
used one spare magazine. It and the ordinary Aim release
triggered zero right-sleeve return corrections.

[Quick Aim release with both Steady Arms settings](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-isolated-collar.repj0_jo/adjudicator-quick-return-120-degree.mp4) ·
[All four return frame sets](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-isolated-collar.repj0_jo/all-four-wide-returns.jpg) ·
[Revised build measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-isolated-collar.repj0_jo/wide-review.json) ·
[Earlier build measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-candidate._pt79si6/wide-review.json) ·
[Fixture failure before the fix](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-candidate._pt79si6/arm-drive-before.log) ·
[Passing arm drive suite](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-candidate._pt79si6/arm-drive-after.log)

Both sessions quit cleanly. The final session restored RC79, the
usual 90° settings, and the fitted Adjudicator with 30 rounds and
eight spare magazines. [Verified live restore](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/wide-adjudicator-isolated-collar.repj0_jo/restored-loadout.json)


#### Roadblock rifle return and settled sidearm at 120 FPS

The `262d4a3` DLL ran in Riggs’ Room with SR-18 Roadblock on an
isolated profile. The Adjudicator used the verified Vertical Grip,
mounted scope, muzzle and standard magazine. The launcher enabled
the 120 Hz HDR capture path for the cloned profile. The rendered hip
field of view measured 120°.

All four interrupted Adjudicator reloads finished with 31 rounds and
the same four fittings. The right-edge return flash did not appear
in 129 inspected frames. The quick releases came 100–112 ms after
native shoulder aim. Rendered eye steps peaked at 20.20–20.91 mm.
The longest capture gap in a return was 16.84 ms.

With the same outfit and sidearm at the hip, a lower-left cloth block
stayed in the settled view with Steady Arms off. The view was clear
with Steady Arms on. Both modes spent more than a second in the
native sidearm state at 120°. A fixture reproduced the missing hip
collar adjustment with native arms and grip alignment off. This
steady hip clipping was still present in that build.

The isolated session restored the starting Cinderblock outfit and
closed cleanly. The harness restored RC79, the 90° configuration and
the user’s fitted Adjudicator with 30 rounds and eight spare magazines.

[Quick rifle returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-wide-120-capture._7r_os40/roadblock-reload-return.mp4) ·
[Rifle return measurements](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-wide-120-capture._7r_os40/wide-review.json) ·
[Settled sidearm comparison](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-wide-120-capture._7r_os40/roadblock-sidearm-hip.jpg) ·
[Sidearm and field-of-view evidence](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-wide-120-capture._7r_os40/sidearm-hip-review.json) ·
[Reproducing arm-drive fixture](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-wide-120-capture._7r_os40/native-wide-hip-fixture.patch) ·
[Live restore](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-wide-120-capture._7r_os40/restored-loadout.json)


#### Sidearm collar clearance with native arms

Commit `e412069` applies the existing wide-field collar offset
before the scene queues skin matrices for a local native sidearm
held at the hip. It releases the collar as that case ends and
keeps the existing two-link shoulder-return correction through
preparation when grip alignment is disabled.

The SR-18 Roadblock sidearm view stayed clear with both Steady
Arms settings at 120° FOV and 120 FPS. Grip alignment was disabled
for this session through the startup test switch. The native hip
trace held three collar nodes on 99 updates during the matched
settled comparison. The facing and weapon remained stable.

All four fitted Adjudicator interruptions completed with 31
rounds and four mounted attachments. The two Steady Arms-off
returns reported two right collar nodes at preparation on all
38 sampled updates during the correction. The right-edge sleeve
flash did not appear in 134 inspected return frames. The largest
capture gap was 16.70 ms. The uninterrupted diagonal reload
and ordinary Aim release triggered no shoulder-return correction.

The Feel build, the 123-check collar fixture, and the arm-drive
suite passed. The fixture covers the native sidearm and shoulder
return with grip alignment enabled and disabled.

[Sidearm before and after](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-collar-revised.9mt1xxla/sidearm-hip-before-and-after.mp4) ·
[Settled sidearm frames](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-collar-revised.9mt1xxla/roadblock-sidearm-hip.jpg) ·
[Native hip collar trace](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-collar-revised.9mt1xxla/native-hip-correction.json) ·
[Rifle returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-collar-revised.9mt1xxla/revised-rifle-return-frames.jpg) ·
[Return timing and state](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-collar-revised.9mt1xxla/wide-review.json) ·
[Arm-drive suite](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-hip-fix.mrjgrf0y/revised-arm-drive.log)

The revised test exited cleanly, removed both temporary switches and
restored RC79 at 90° on the original profile. The fitted Adjudicator
had 30 rounds and eight spare magazines. [Verified restore](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/roadblock-native-collar-revised.9mt1xxla/restored-loadout.json)

#### Weapon matrix and mission transitions on e26496d

The e26496d DLL (898dc800, byte-identical to the e412069 build) ran the
handoff's moving reload, sidearm and shoulder-Aim return with six fitted or
default weapons: the fitted Adjudicator and Liberator, the fitted SG-8
Punisher (pump fore-end), the loadout sidearm, the LAS-5 Scythe and an
M-105 Stalwart picked up from the ground. Each ran at 90° and 120°, with
Steady Arms on and off, at the 30 and 120 FPS caps: 48 takes.

Every return reached native shoulder Aim on the returning weapon. No dark
cloth appeared at the right edge in the 962 return frames (contact sheets plus a
right-edge strip measurement); the strip darkened only where the weapon passed. The two right
collar links held on every logged scene and preparation sample. Rifle
reloads resumed to 31 rounds after the interruption. The largest rendered eye
steps were 70–76 mm at 30 FPS and 16–22 mm at 120 FPS. One 30 FPS
Adjudicator take at 120° with Steady Arms on showed a 113 mm step on the
first return frame. The draw caught up one tick early, and the other 23 takes
at 30 FPS did not show it.

A solo drop, a death with the automatic reinforcement, and an abandon back to
the ship all stayed in first person. Each re-entry was clean, the death view
matched the earlier death notes, and all sessions quit cleanly without dumps.
After a hellpod landing in first person, the view and rifle stayed pitched
steeply upward in both e26496d drops and in a matched RC79 drop. A
third-person landing then entering first person was level. This is a
pre-existing landing issue, not a regression. Extraction was not exercised
because the harness does not support it.

[Matrix summary](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/matrix-summary.json) ·
[120 FPS Liberator returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/s120/fps120/liberator-right-edge-returns-bright.jpg) ·
[30 FPS Punisher returns](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/s30b/fps30/punisher-right-edge-returns.jpg) ·
[First-person landing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/smission-fp-drop2/landing-sheet.jpg) ·
[RC79 landing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/smission-rc79-fp-drop/landing-sheet.jpg) ·
[Third-person landing](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/smission-native-drop/landing-sheet.jpg) ·
[Death and reinforcement](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/smission/death-respawn-00-sheet.jpg) ·
[Local RC80 candidate receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/liberator-reload-opening-rc78/work/tests/regular-rig-matrix.h1lGBtW5/packages/package-receipt.json)

#### Level view after a first-person hellpod landing

On the first drop from the ship, the avatar appears with a normal camera for
one frame, and True First Person enters native first person on it. On the
next frame the hellpod camera (kind 10) goes on top. The lease ends without
the game's first-person exit, and that exit is the only code that unlinks the
camera unit from the first-person rig's eye (node 50). The camera stays a
child of a rig left at the staging altitude, so the drop is viewed from
above the clouds. At landing, the new first-person request seeds its look
from that composed camera matrix, so the view and rifle start pitched 66–79°
up. A reinforcement pod has no such frame, so it was always level.

The fix: when another camera request replaces the lease's request without
the game's exit, and the camera is still linked to the rig's eye, the mod
makes the same unlink call the game's exit makes (camera context +0x180,
unit +8). It then checks that the parent cleared and logs
`Camera: unlinked from the first-person rig's eye after kind N replaced the
native request without the game's exit`. The hold probe line now ends with
`camera_pitch`.

Two first-person drops on the a684295a build both showed the normal hellpod
camera on the way down. The camera was unlinked when the pod request took
over, and the landing entry started at -12° and -8° pitch (it had been +66°).
In the same runs, a death with the automatic reinforcement landed level, an
abandon back to the ship stayed in first person and level, and a sidearm swap
and return to the rifle after landing drew both weapons normally. RC79 was
restored afterwards with the fitted Adjudicator (30 + 1, 8 spares).

[Drop 1 descent](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/landing-pitch/work/tests/landing-pitch-live/fixed-full/sheet-drop-00.jpg) ·
[Drop 1 landing to death](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/landing-pitch/work/tests/landing-pitch-live/fixed-full/sheet-death-respawn-00.jpg) ·
[Reinforcement](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/landing-pitch/work/tests/landing-pitch-live/fixed-full/sheet-death-respawn-01.jpg) ·
[Ship return](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/landing-pitch/work/tests/landing-pitch-live/fixed-full/sheet-leave-00.jpg) ·
[Drop 2 landing and swap](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/landing-pitch/work/tests/landing-pitch-live/fixed-drop2/sheet-landing-swap.jpg) ·
[RC79 restore receipt](/home/goose/Projects/HellForge/Backports/true-first-person/.worktrees/landing-pitch/work/tests/landing-pitch-live/fixed-drop2/restored-loadout.json)
