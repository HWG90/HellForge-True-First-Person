# Round 60: motion feel (idle sway, weapon cant, landing dip)

Three additions to the weapon motion model (`src/motion_math.c`), each its own strength, 0 .. 200 % (0 off, 100 the
default), stored in `locked_view.json` (`idle_sway_strength`, `weapon_cant_strength`, `landing_dip_strength`) and shown
on the **Bob and sway** page. The model takes them as `TfpMotionOptions.feel[]` (0 .. 2); a model given none (every
retail vector) answers as retail's `motion.lua`, bit for bit. Constants: `src/motion_math.h` (`TFP_IDLE_SWAY_*`,
`TFP_CANT_*`, `TFP_LANDING_*`).

- **Idle sway.** Standing still: x 1.1 mm, y 0.6 mm, z 1.3 mm, pitch 0.14 deg, on sums of sines at 0.19 Hz times 1,
  the golden ratio, its inverse, sqrt 3 and 1/sqrt 2: no two 3 s windows within 200 s come closer than 0.19 of its rms
  (rational ratios: 0.01). Its clock is the sum of the update's dt. Weight (1 - amplitude), eased over 0.35 s; 15 % in
  full aim, half in normal aim. Camera: none.
- **Cant.** Roll towards a sideways move (1 deg per m/s of the eased right speed) and a turn (3 deg per 90 deg/s),
  10 * tanh(x / 10) deg, eased over 0.12 s, weighted by the stance (none in full aim), half in normal aim. Roll only;
  added to the sprint's own roll. Sign: positive roll is the top to the right; not yet checked in the game.
- **Landing dip.** No landing event exists in the mod, so the model makes one from the samples it already takes (no
  new read): a fall of 2.5 m/s or more lasting 0.12 s or longer that stops (under 40 % of its speed). One-frame drops
  (the game's vault end) and stairs are none. Depth 0.8 cm per m/s above 2 m/s, critically damped (omega 14, deepest
  after 71 ms, back within ~0.4 s), close landings add up, never past 4 cm (the bound is enforced at each kick). The
  camera's share (35 %, at most 1.4 cm) is in the model's `camera_dz`.

**Camera judges.** The feel build hands none of the model's `camera_*` answers to the camera, so the presented eye does
not dip yet (left for a later round). Where it is wired, it goes after the continuity filter and is written on the
Trace line as `dip=`; `tools/harness/trace.py` takes it off the eye (downward only, at most the cap times the share)
before any judge reads it. `tests/test_harness_round60_landing_dip.py`: the 67-A #216 fall landing with the hardest
dip labelled is judged exactly as without it, unlabelled it is seen, a labelled 0.20 m snap still fails.
`tests/motion_feel_test.c`: the camera's dip changes its step by under half the continuity's measure, and
`tfp_continuity_step` looking for jumps every frame carries nothing of it at 30, 60 and 144 fps.
