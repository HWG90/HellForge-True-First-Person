# Round 60: motion feel (idle sway, weapon cant, landing dip)

Three additions to the weapon motion model (`src/motion_math.c`), each its own strength, 0 .. 200 % (0 off, 100 the
default), stored in `locked_view.json` (`idle_sway_strength`, `weapon_cant_strength`, `landing_dip_strength`) and shown
on the **Bob and sway** page. The model takes them as `TfpMotionOptions.feel[]` (0 .. 2); a model given none (every
retail vector) answers as retail's `motion.lua`, bit for bit. Constants: `src/motion_math.h` (`TFP_IDLE_SWAY_*`,
`TFP_CANT_*`, `TFP_LANDING_*`).

None of the three in full aim (retail has no motion in full aim: the model's stance weight, exactly 0); half in normal
aim (the shoulder aim).

- **Idle sway.** Standing still: x 1.1 mm, y 0.6 mm, z 1.3 mm, pitch 0.14 deg, on sums of sines at 0.19 Hz times 1,
  the golden ratio, its inverse, sqrt 3 and 1/sqrt 2: no two 3 s windows within 200 s come closer than 0.19 of its rms
  (rational ratios: 0.01). Its clock is the sum of the update's dt. Weight (1 - amplitude), eased over 0.35 s. Camera:
  none.
- **Cant.** Roll towards a sideways move (1 deg per m/s of the eased right speed) and a turn (3 deg per 90 deg/s),
  10 * tanh(x / 10) deg, eased over 0.12 s, weighted by the stance. Roll only; added to the sprint's own roll. Sign:
  positive roll is the top to the right (derived from the code in **Log** below; the harness checks it in game).
- The idle sway's and the cant's strengths reach the weapon eased over 0.15 s (`TFP_FEEL_EASE_S`): a slider moved from
  200 % to 0 at once rolls the weapon by under half of what the runtime's turn guard lets through in any frame.
- **Landing detector.** No landing event exists in the mod, so the model makes one from the samples it already takes
  (no new read). The vertical speed is filtered (time constant 25 ms) and a slower trend of it kept (120 ms); a fall is
  watched from 1 m/s down. It lands when the filtered speed drops under 40 % of the fall's fastest and stays there
  15 ms, if the fall was 2.5 m/s or more, 0.12 s or longer, and a free fall: at its fastest it was still speeding up
  downwards by 4 m/s^2 or more (the filtered speed against its trend: a filter lags a steady acceleration a by
  a * its time constant). Then none for 0.35 s. So: one-frame drops (the game's vault end), stairs and a short hop at a
  steady speed are none; running down a slope at 3 m/s and reaching flat ground is none (no acceleration); samples
  that alternate from frame to frame during a fall (-6 and -2 m/s) are one fall, at most one landing (30 to 240 fps);
  the 1 m and 2 m falls land (1.7 and 3.2 cm).
- **Landing dip.** Depth 0.8 cm per m/s of the (filtered) fall above 2 m/s, times the strength at that landing, capped
  at 4 cm (enforced at each kick, close landings add up). The curve is the impulse answer of three equal lags
  (omega 12): it starts from rest, is deepest after 2/omega (167 ms), at its fastest 0.85 * depth * omega (0.41 m/s at
  the cap) and back under a millimetre within ~0.7 s. The camera's share (35 %, at most 1.4 cm) is in the model's
  `camera_dz`.
- **The weapon jump guard.** The motion runtime softens any step of the weapon's modifier faster than 1 m/s (never
  under 2 mm a frame) over 0.12 s and counts it in `softened` (`src/motion_runtime.c` soften). The first dip was a
  kick of a critically damped curve: its onset speed depth * e * omega, 1.52 m/s at the cap, so at 60 fps and above a
  landing from about 2 m was softened (blended away, 1 frame over at 60, 2-3 at 144-240). The fix shapes the dip
  instead of exempting it: a curve that starts from rest and whose fastest is under half the guard is no jump at any
  frame rate, needs no change to the guard, keeps the guard on everything (the dip included: a dip gone wrong would
  still be caught), and is a gentler, more natural settle. The other way (the dip added after the guard) would need
  the guard to keep a second "shown" without the dip, the ADS handoff's mixes to carry it, and the conversion to the
  rig parent done twice. `tests/motion_feel_runtime_test.c` runs the dip through the real runtime: falls of 1 to
  30 m, 100 and 200 %, 30/60/144/240 fps, softened 0 and the dip reaches the weapon; a 4 cm jump of the weapon in one
  frame with no dip still softened.
- **Moving the landing dip slider** changes the next landing, not the one under way: what the three keep
  (`TfpMotionFeelState`) outlives `tfp_motion_math_configure` (as shoulder and aim do, unless the editor freeze is
  on), and the runtime hands a change of the three strengths alone to the model with `tfp_motion_math_set_feel`,
  without retail's reconfigure (which resets the model and the clock: the next step would be taken as 1/60 s at any
  frame rate). The slider to 0 on the way down, at the deepest or on the way back: softened 0.

**Camera judges.** The feel build hands none of the model's `camera_*` answers to the camera, so the presented eye does
not dip yet (left for a later round). Where it is wired, it goes after the continuity filter and is written on the
Trace line as `dip=`; `tools/harness/trace.py` takes it off the eye (downward only, at most the cap times the share)
before any judge reads it. `tests/test_harness_round60_landing_dip.py`: the 67-A #216 fall landing with the hardest
dip labelled is judged exactly as without it, unlabelled it is seen, a labelled 0.20 m snap still fails.
`tests/motion_feel_test.c`: the camera's dip changes its step by under half the continuity's measure, and
`tfp_continuity_step` looking for jumps every frame carries nothing of it at 30, 60, 144 and 240 fps.

## Log (round 66)

Nothing of the three reached the mod log before, so no harness run could check them in game. Now (log volume
unchanged except the event line):

- **The Feel line** (once a second while the view is on, `src/wire_feel.c`) ends, after every older field in its old
  order, with the motion binder's feel fragment (`src/wire_motion.c` `tfp_wire_motion_feel_second`):
  `cant=-2.50 sway=0.85 dip=1.70 landings=1`.
  - `cant=`: degrees, signed, the largest-magnitude cant the model added to the weapon's roll in that second, with its
    sign. **Positive is the top of the weapon toward the right of the screen.**
  - `sway=`: millimetres, the largest idle sway offset (the length of its x, y, z) that second.
  - `dip=`: centimetres, the deepest weapon landing dip that second, as a positive depth (the dip as the weapon gets
    it: weighted by the motion scale and the stance, so half in normal aim).
  - `landings=`: the landings the model detected that second.
  All four are the model's answers (`TfpMotionOutput.cant`, `idle_offset`, `dip`, `landed`), handed on through the
  motion runtime's state (`TfpMotionRuntimeState.feel_*`, `landings`), before the runtime's weapon jump guard and the
  ADS handoff. They are sampled once a tick, as the motion fragment's `move=` and `turn=` are.
- **The landing event**: on the tick the runtime's landing counter moves, one line
  `Motion: landing fall=<m/s> depth=<cm>`: the fall's (filtered) speed and the kick's depth at that landing (the
  formula above, times the strength then; at the hip the dip's deepest equals it, since the three lags' impulse answer
  peaks at exactly the kick). Event-triggered: once per landing, never per frame (refractory 0.35 s in the model).
- **Reader**: `tools/harness/trace.py` `feel_rows()` and `landing_events()`; `tools/harness/feel_check.py` judges a
  session log (`tests/test_harness_feel_check.py`).

**The cant's sign, from the code and the axes the placement uses.**

1. The sample (`src/locomotion.c`): the camera basis's rows are its axes, row 1 forward; `yaw = atan2(-forward.x,
   forward.y)`, so yaw grows turning left (counter-clockwise seen from above, z up). The model's
   `right = (wx cos yaw + wy sin yaw) / dt` is the body's speed along `(cos yaw, sin yaw)` = forward x up = camera
   row 0, the screen's right (the basis is checked right-handed, `handed() > .95`).
2. The model (`src/motion_math.c`): `lean = 1 deg * right_speed - 3 deg * turn_rate / (90 deg/s)`. Strafing right:
   `right_speed > 0`, cant > 0. Turning right: yaw falls, `turn_rate < 0`, cant > 0. Strafing or turning left: < 0.
3. The placement (`tfp_locomotion_rotation_to_parent`): `out.roll` (the cant added) is a rotation by +roll about camera
   axis 1, the forward axis, as the quaternion `(v sin(roll/2), cos(roll/2))`. A right-handed rotation by +theta about
   forward (y) takes up (z) toward +x (`z -> x sin theta + z cos theta`): the weapon's top goes toward camera row 0,
   the screen's right.

So strafing right gives `cant=+`, strafing left `cant=-`, a turn right `+`, a turn left `-`.

**The design's intent** ("the weapon rolls towards a sideways move ... and towards a turn"): the gun leans into the
move like banking, its top toward the side it moves to: strafing right, top to the right, `+`. **The code matches the
intent** by the derivation above. What the derivation cannot see is the pose helper's own convention for the modifier
quaternion it is handed (if the engine applied its inverse, the screen would show the opposite of the logged sign);
the logged sign is the model's, so the in-game check is the user's eye on the screen in the same windows the harness
reads (`feel_check.py --right ... --left ...`): `+` in the strafe-right window and the top of the gun visibly to the
right.

