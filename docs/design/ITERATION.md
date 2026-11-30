# True First Person development workflow

The development goal is a first-person view that feels native across normal play. Keep one reproducible player-facing problem at the centre of each round. Use the [harness guide](HARNESS.md) for the game controls and the relevant design spec for previous results.

## Intake and priorities

- TFPV Discord Bug Reports is scheduled to check the [HellForge showcase thread](https://discord.com/channels/1555635878775361606/1574781605258469456) every 30 minutes. It needs a signed-in Discord surface. When access fails, keep the last successfully read message as the cursor. Development reads `~/.local/state/true-first-person/discord-bugs.md` for new reports and updates. Keep Discord intake read-only and reporter details out of the repository.
- Start with the installed DLL, active settings, exact game build and newest useful session log. Confirm that a report applies to the development build before changing it. Prioritize startup failures, camera or weapon discontinuities, and broken actions over placement tuning.
- Write down what should happen on screen and how to recognize that the action actually ran. Preserve the original report and any uncertainty about the cause.

## Build and verify a round

1. Start an isolated worktree from the current integrated `main`. Read the earlier spec and reproduce the symptom on the baseline. Save the exact scenario, logs and captures with the tested revision.
2. Replay recorded inputs for changes to deterministic math. Use the solo HellForge harness to confirm visible behaviour, compare both Stable and Bodycam where they are affected, and include the relevant weapons, FOVs and frame rates. An input sequence without evidence the game performed the intended action is an inconclusive trial.
3. Serialize access to the game with `~/.cache/tfp-harness.lock`. Verify which session is running, back up the files the round changes and restore those files after the test. If the game loses focus, use the harness to retake it and rerun the interrupted phase. Capture only the game window.
4. Review the diff and evidence independently of the implementation. Check the original symptom, adjacent actions and cleanup. Run targeted regression tests and a build after edits. Run the full shell and Python suites before promoting a broad runtime change.
5. Integrate a verified round into local `main`. Install the exact tested artifact with a backup while the game is closed and check its checksum. Record the verdict in the relevant spec, including cases that could not be reproduced. Publication uses a separate release pass.

## Decisions that affect the player

- Keep intentional animation and camera motion unless the evidence shows a discontinuity, loss of control or obstructed view. Judge the camera against the body and the game’s own trajectory to distinguish those cases.
- Keep a behaviour behind a test option if it improves one scenario and clearly worsens another. Make it a default only after the expected gain and the nearby regressions have both been tested.
- Keep personal camera and placement preferences intact. Escalate when the choice would change the experience for everyone and the evidence leaves a real tradeoff, such as removing a visible animation to improve sight-picture stability.
