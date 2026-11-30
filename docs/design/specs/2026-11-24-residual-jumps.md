# The single jumps left in 0.6.0-feel.48

Written 2026-11-24 (branch `round10`), after one game session on feel.48: the Stable soak with seed 14, the
35-phase matrix, and the Bodycam soak with seed 15. The log is `~/.cache/tfp-soak-24.modlog` (`--logged 0319809`);
the four diagnoses are under `~/.cache/tfp-round10/` on the machine that ran it.

**This round changes nothing the player sees.** It changes how a jump is measured, and it makes the log say four
things it could not say. No rule of the filter and no number of the eye damping was touched. Each class below says
why, and what was tried.

Nothing here was run in the game.

## What was flagged

24 actions and phases: 13 of the Stable soak, 2 of the matrix, 9 of the Bodycam soak, some with two frames over the
limit. By cause, from the diagnoses (the number of actions in brackets):

| Class | What it is | Whose | Done |
|---|---|---|---|
| Jump-vault (4) | The body climbs: the root rises 1.2 m in eight frames, and the rig eye is the root a frame late | the body's own | the judge |
| W: backwards dive (1) | The root turns 156 degrees under a still view; 0.6 m carried goes round with it | the filter's | left; the log now has the view |
| L: prone out of an emote (1, two frames) | The Stable eye falls at the head's whole speed, the native view comes in, the lent speed is dropped | the damping's limit, then the filter's | left; the log now has the damping |
| Crouch out of an emote (1) | The same limit coming into force | the damping's limit | left, a mend tried on paper |
| Dive out of an emote, head camera (2) | The pose is cut from the emote to the dive in two frames; nothing is looked for | the game's, unfiltered | left; the log now says off foot |
| Stratagem menu, Bodycam (1) | The rig is thrown 170 ms before jumps are looked for | the game's, unfiltered | left |
| The entry's dead stop (3) | Every native entry throws the rig eye 0.33 m and brings it back, stopping dead | the eye's own | left; not explained |
| R2, T, C (8) | The documented cases of the filter, at new places | the filter's | left |
| A landing shown as it is (2), a rig eye that freezes (1), a root hop (in one of the R2 actions) | Nothing carried, no rule acted | the eye's own | the judge names them |

## 1. The judge (changed)

`tools/harness/matrix.py` `measure`, `judge`; `tools/harness/trace.py` `frames`; `tools/harness/soak.py`.

The judge took the difference of two steps' **lengths**, between frames of one Trace window, and printed the
largest. Three things were wrong with that, each shown by a diagnosis.

**It counted the body.** The session has four holds under mask 0x20 (a climb), and they are the four flagged
jump-vaults; feel.47's log has one, also flagged. Five of five. The root's step in one of them: 0.008, 0.031, 0.039,
0.133, 0.288, 0.376, 0.305, 0.260, 0.146, 0.022 m. The rig eye makes the same steps one frame later, to the
millimetre in x and y. With the filter not looking at all, every one of them would still be flagged (0.115 to
0.154 m). What the filter added, as a vector beyond the root's own change, is 0.006 to 0.050 m.

So: where the root's own step changes by `POP_M` (0.06 m) or more, in this frame or the one before, **and** the
wanted eye makes that change too within a frame either side (to 0.03 m, or half of it), that vector is taken off
the shown one. What is left is judged against the same 0.06 m. The root's own change is printed beside the figure
("body 0.158"), and so is the old figure ("by lengths 0.135").

Two conditions keep it narrow:

- A root's change under 0.06 m takes nothing off. Without this the rule shaved a dozen marginal steps (0.061 to
  0.090 m, among them C at 08:16:06.4 and R2 at 08:16:08.5) to under the limit with two or three centimetres of
  root. That would have been making numbers pass.
- A root's change the wanted eye does not make takes nothing off. A head-camera frame of a body checked in a dive
  (the root stops, the head goes on, the shown eye slowed with the root) stays the filter's.

**It did not see a change of direction.** 0.04 m forwards and 0.04 m back is 0.08 m of change and counted as 0.
The arc of the backwards dive (class W below) is eight frames of 0.07 to 0.10 m as vectors and read as one 0.100.
The judge now takes the vector, as `replay.py` has since 2026-11-22. This makes it stricter everywhere else.

**It did not look at all the frames.** A State line ended a window, so three frames with a State line between them
were never measured against each other (0.120 m at the landing of 08:18:55.525). A soak cut the log per action and
dropped the frames before a stretch's first State line (08:31:09.150 at 0.072 m and 08:32:05.640 at 0.061 m were
over the limit and not flagged). Now every traced frame of a stretch is judged against its neighbours in time
(`tick=`, the helper's clock), and a soak judges the whole log once more at its end for what lies across two
actions.

Every frame at or over the limit is printed with its time, kind, whether jumps were looked for, what was taken and
carried, and whose it is: `the filter's`, `the eye's own (nothing carried)` (the wanted eye makes 0.8 of the change
and under 0.03 m is carried: still a failure), or `the body's own, not counted`. An action without a traced frame
prints `no frames traced`, not `pop 0.000`.

The same log, judged both ways (frames at 0.06 m or more; the old judge would also have missed those across a State
line):

| Stretch | By lengths, every frame | The old judge as it ran | By vector: the filter's | the eye's own | the body's (not counted) | By lengths that are now the body's |
|---|---|---|---|---|---|---|
| feel.48 Stable soak and matrix (4439 frames) | 31 | 28 | 28 | 12 | 17 | 12 |
| feel.48 Bodycam soak to 08:46:24 (3284) | 21 | 19 | 20 | 12 | 12 | 6 |
| feel.47 Stable soak, `tfp-soak-22` (4755) | 24 | 20 | 24 | 19 | 9 | 5 |

"By lengths, every frame" is the old measure over every three frames next to each other in time: more than the old
judge ever saw. As it ran it flagged 28, 19 and 20 (corrected in round 11; the first writing of this table gave the
31, 21 and 24 as the old judge's): it did not measure across a State line, and in the Bodycam soak two frames lay
across an action's cut.

So a soak now fails on more frames than before (40 for 28, 32 for 19), not fewer. **Figures from this
judge are not comparable with those written down before round 10.** The "by lengths" figure is printed for that.
The three columns of the vector judge are round 10's; round 11 changed the rule for the body's own, and its
figures are in "Round 11" below.

**What can now slip through:**

- A step the filter makes that happens to equal, within 0.06 m, a lunge of 0.06 m or more that the root made in
  that frame or the one before.
- R2's second frame. The root's change is set aside in its own frame and the eye is given it whole in the next.
  That reads as the body's, a frame late. In this log: 08:34:07.181 (a landing inside a swap, 0.099 m shown, the
  root's 0.099 m of the frame before, 0.551 m carried; 0.092 m is what the old judge read by the lengths) and
  08:37:14.177. The eye does no more than the body did, but a diagnosis called the first one the filter's, and the
  judge no longer flags it. **Closed in round 11 for the first: see below.**
- The body itself. A climb's 0.15 m is felt, and is no longer a failure. It is printed.

Also listed as the body's in this log, outside the climbs: 08:10:44.575, 08:15:21.651, 08:28:15.384, 08:35:53.884
and the root's hop of 08:37:13.8 (0.142 m up in one frame at the end of a sprint, the head camera riding it).

### Round 11: the body's lunge once, in the frame it reaches the eye

Written 2026-11-24 (branch `round11`), after the review of round 10. Harness only; nothing was run in the game.

The review found four holes in the rule above, and they are closed:

1. **One lunge was excused twice.** The root's change was taken off the eye's change in its own frame and again in
   the next. A made-up scene: the body sets off at 0.15 m a frame, the eye takes that, lurches a further 0.15 m a
   frame in the next frame and eases back, ending 0.30 m ahead of the body. The lengths read 0.150 m; round 10 read
   0.050 m and passed it, at 8, 16.7, 33.3 and 50 ms a frame. Now one change of the root is taken off in one frame.
2. **An eye given the root's change late read as the body's.** 08:34:07.181: the head camera, a landing inside a
   swap. The root brakes by 0.099 m a frame at .148 and the head by 0.321 m; the shown eye stands (0.317 m taken
   up) and makes the 0.099 m in the next frame, in which the wanted eye does something else (0.180 m, 0.081 m off
   the root's change). Round 10 found a wanted eye for it in the frame after that.
3. **The wanted eye was looked for a frame either side of the frame judged**, whichever frame the root's change was
   from: up to two frames after the root.
4. **A frame was named by the stamp of its line.** The frames from before an edge are written with the edge, six or
   so under one stamp; a soak dropped a frame over the limit that lay across two actions when another frame under
   the same stamp was listed. A frame is now named by its `tick=`, and its line gives its own time, with the stamp
   beside it where that is another (`08:10:44.540 (written 08:10:44.575)`).

**The rule now.** The root's change of step (0.06 m or more) is taken off the shown eye's change in the frame in
which the body's lunge reaches the eye, which is one of two:

- the root's own frame, where the wanted eye makes that change (to 0.03 m or half of it) in that frame or the next:
  the shown eye went with the root;
- the frame after the root's, where the wanted eye makes that change in that same frame: the shown eye went with
  the rig eye.

Once: only frames over the limit ask for a change of the root, a frame whose own wanted eye makes it comes before
one whose wanted eye makes it a frame later, then the better fit, and of two alike the root's own frame.

**"The same frame as the root" cannot be the whole rule, and the notes above say why.** In a native frame the rig
eye makes the root's steps one frame later, to the millimetre: that is the game. 17 of the 21 climb frames are the
shown eye making the root's change with the rig eye, a frame after the root. A rule that fails every eye a frame
after the root fails the climbs again, with the filter not looking at all. So "late" is measured against the wanted
eye: an eye that makes the body's lunge in a frame in which the wanted eye does not make it has nothing taken off.
What this cannot tell apart from a climb, and still reads as the body's: 08:37:14.177 (a native frame, the root's
0.081 m of the frame before, the rig eye 0.074 m and the shown eye 0.063 m in the same frame, 0.224 m carried),
08:10:44.575 and 08:15:21.651 (nothing carried; the shown eye is the wanted one). The old judge did not flag any of
the three (0.002, 0.046 and 0.077 m by the lengths, the last across a State line).

The same three stretches (the Bodycam soak read to 08:46:24.999: 3284 frames):

| Stretch | The old judge as it ran | Round 10: the filter's / the eye's own / the body's | Now: the filter's / the eye's own / the body's |
|---|---|---|---|
| feel.48 Stable soak and matrix (4439 frames) | 28 | 28 / 12 / 17 | 28 / 13 / 16 |
| feel.48 Bodycam soak (3284) | 19 | 20 / 12 / 12 | 23 / 12 / 9 |
| feel.47 Stable soak (4755) | 20 | 24 / 19 / 9 | 24 / 19 / 9 |

Four frames changed hands, all towards a failure:

- 08:34:07.181, the body's to the filter's at 0.099 m (hole 2).
- 08:06:31.271 (the frame of that time itself; five more are written under its stamp), a climb, the body's to the eye's own at 0.106 m. Nothing is
  carried and the shown eye is the rig eye. The rig eye's change is 0.045 m off the root's 0.081 m of the frame
  before, over the 0.040 m that counts as making it; round 10 had it by a wanted eye of a neighbouring frame.
- 08:28:14.483, a climb, the body's to the filter's at 0.098 m. The shown eye makes the root's 0.087 m of the frame
  before to 0.013 m; the rig eye makes only its level part (0.050 m, 0.054 m off). Round 10 had it by the wanted
  eye of the frame after.
- 08:28:14.550, the same climb, the body's to the filter's at 0.068 m. The root's 0.060 m of that frame was taken
  off here and again at .584, where the rig eye makes it (hole 1, in the game).

So of the 21 climb frames 18 still read as the body's, and two of the four climbs of feel.48 are flagged again
(08:06:31 and 08:28:14); 08:07:04 and 08:17:16 pass, and feel.47's.

Every frame the old judge flagged that is the body's now (19), with what makes it so. "With the rig eye": the
root's change is of the frame before, and the wanted eye and the shown eye make it in this one.

| Frame | The lengths | The root's change | The wanted eye's | Shown | Left | Carried | How |
|---|---|---|---|---|---|---|---|
| 08:06:31.236 (written under 08:06:31.271), climb | 0.091 | 0.110 | 0.111 | 0.111 | 0.006 | 0.000 | with the rig eye; the shown eye is the rig eye |
| 08:06:31.403, climb | 0.081 | 0.112 | 0.123 | 0.100 | 0.017 | 0.251 | with the rig eye |
| 08:07:04.590, climb | 0.107 | 0.122 | 0.089 | 0.128 | 0.006 | 0.092 | with the rig eye |
| 08:07:04.622, climb | 0.135 | 0.158 | 0.158 | 0.137 | 0.021 | 0.103 | with the rig eye |
| 08:07:04.689, climb | 0.075 | 0.072 | 0.072 | 0.078 | 0.008 | 0.049 | with the rig eye |
| 08:07:04.723, climb | 0.109 | 0.113 | 0.046, and 0.113 in the next frame | 0.110 | 0.012 | 0.049 | with the root, in the root's own frame; in the next the shown eye does 0.022 m |
| 08:07:04.790, climb | 0.112 | 0.124 | 0.124 | 0.173 | 0.050 | 0.020 | with the rig eye; 0.050 m of it is not the body's, under the limit |
| 08:17:16.133, climb | 0.109 | 0.118 | 0.079 | 0.119 | 0.006 | 0.035 | with the rig eye |
| 08:17:16.166, climb | 0.140 | 0.153 | 0.150 | 0.142 | 0.017 | 0.070 | with the rig eye |
| 08:17:16.299, climb | 0.126 | 0.115 | 0.106 | 0.126 | 0.012 | 0.081 | with the rig eye |
| 08:17:16.333, climb | 0.101 | 0.125 | 0.126 | 0.158 | 0.032 | 0.097 | with the rig eye |
| 08:28:14.517, climb | 0.089 | 0.123 | 0.123 | 0.106 | 0.028 | 0.104 | with the rig eye |
| 08:28:14.651, climb (the landing) | 0.169 | 0.205 | 0.205 | 0.225 | 0.021 | 0.118 | with the rig eye |
| 08:28:15.384, after that climb | 0.114 | 0.117 | 0.115 | 0.122 | 0.006 | 0.029 | with the rig eye: the root rises 0.108 m a frame more at .352 |
| 08:37:13.810 (the frame of that time itself), head camera | 0.077 | 0.102 | 0.096 | 0.083 | 0.021 | 0.000 | root, head and shown eye in one frame: the root's hop at the end of a sprint coming down |
| 05:22:12.982, feel.47's climb | 0.148 | 0.185 | 0.176 | 0.167 | 0.020 | 0.103 | with the rig eye |
| 05:22:13.148, the same | 0.073 | 0.080 | 0.080 | 0.084 | 0.021 | 0.070 | with the rig eye |
| 05:22:20.059, feel.47, head camera | 0.098 | 0.099 | 0.118 | 0.101 | 0.004 | 0.376 | root, head and shown eye in one frame: the body is thrown up 0.099 m a frame; what is carried goes from 0.381 to 0.376 m in it |
| 05:29:01.778, feel.47 | 0.158 | 0.195 | 0.190 | 0.187 | 0.016 | 0.000 | with the rig eye; nothing carried |

The review listed 05:22:20.059 with the frames that should fail. It is not an eye given the root's change late:
the root, the head and the shown eye make it in the same frame, to 0.004 m. It stays the body's.

What can still slip through: a step the filter makes in the very frame the body's lunge reaches the eye, of that
lunge's size and way (within 0.06 m), once. And in a native frame, a lunge of the root that the filter set aside
and the rig eye then makes: the shown eye making it with the rig eye is the body's whatever was carried
(08:37:14.177).

Tests: `Measure` has seven more cases (the scene of hole 1 at four frame times, two lunges each taken off, an eye
a frame after the wanted eye, a frame before it, the wanted eye two frames after the root, an eye with the root a
frame before the rig eye, a frame's own time and tick); `SeenInTheGame` has the landing
(`tests/reference/trace-landing-late.log`); `SoakWholeLog` has two frames under one stamp. Three were written as guards and did not fail
first: the two lunges, the eye a frame before the wanted eye, and the eye with the root (the climb cut from the
log failed for that one before the rule had its first case).

Tests of round 10: `tests/test_harness_trace.py` `Measure` (twelve made-up cases) and `SeenInTheGame` (a climb and a braking cut
from the log: `tests/reference/trace-climb.log` reads 0.135 m by lengths and 0.050 m now, "body 0.158";
`trace-braking.log`, R2 at 08:13:20.3, is still the filter's at 0.119 m). `tests/test_harness_soak.py`
`SoakWholeLog`.

## 2. What the log now says (changed; nothing shown changes)

`src/camera_helper.c`, `src/camera_helper.h`, `src/mod_view.c`, `src/trace_edges.h`. Each `Trace:` line ends with
four new fields after `tick=`:

- `off_foot=1`: a head-camera frame of a body that was not on foot. Its eye is not damped and jumps in it are not
  looked for. The question is asked only in a head-camera frame; a native frame always says 0.
- `damped=1`: the eye damping ran in this frame.
- `damp=(x y z)`: what the damping added to the true eye, in the world. `wanted - damp` is the head camera's own
  eye. With `damped=0` it is a lag being let go.
- `view=(x y z)`: which way the view pointed. The head camera's forward; in a native frame the forward axis of the
  rig eye the camera hangs on.

Nothing reads these four yet: not the judge, not `trace.py`, not `replay.py`. They are in the log for a diagnosis
to use.

And a window of Trace lines is opened when the body's action changes (idle, sprint, crouch, prone, dive), not only
at a lease or a hold. An action begun and ended inside the native view left no traced frame: 23 of 32 dives in the
Stable soak and 28 of 36 in the Bodycam soak were never looked at. The continuity is **not** told of the action:
looking for jumps in a dive would change what is shown. Such a window has no State line before it and `t=` starts
again in it; the harness readers already allowed for that. The motion runtime samples the action only while there
is a lease, so the head camera gets no window from this.

The next soak will therefore judge many more frames. Expect more flags from that alone.

Tests: `tests/camera_smooth_test.cpp` scenarios 21 and 22; `tests/trace_edges_test.c` (`tests/run-trace-edges.sh`,
the 51st script); `tests/test_harness_replay.py` `NewFields` (the readers take the longer line; this one was written
as a guard and did not fail first).

## 3. The classes left alone

### W: what is carried goes round with a root that turns under a still view

Stable 211, a backwards dive, 08:12:09.5. From .543 the root's axes yaw by 0.303 rad a frame for nine frames. The
rig eye barely goes round. What is carried (0.41 to 0.64 m) is kept against the root and rides the axes: the shown
eye goes 0.259, 0.237, 0.226, 0.211, 0.195, 0.168, 0.177, 0.155, 0.139 m a frame on an arc where the wanted eye
goes 0.269, 0.244, 0.083, 0.072, 0.065, 0.060, 0.056, 0.055, 0.052. About 0.8 m of path that is not the eye's, over
300 ms. Of everything left in Stable this is what a player would see most.

It is W of the soak-19 analysis, never this large. Four variants were tried by the diagnosis on scratch copies:

| Variant | Result on this log | Tests |
|---|---|---|
| What is carried keeps its direction in the world wherever the root's turn would sweep it by half the measure | 48 to 41 of the filter's steps | 40 of 3,094 checks fail (the re-seat in a fast even turn, soak 6's turn, three pins) |
| The same, only on the filter's own evidence that the eye does not ride | no effect: the evidence is never reached in the dive | 0 fail |
| The same with weaker evidence | 48 to 43 | 2 fail, both pinned "not mended" cases |

The filter cannot tell a root that turns under a still view (this dive) from a body that turns with its view (the
mouse), and the second is where carrying against the root is right. The helper knows the view. That is why `view=`
is now in the Trace rows: with it, "the root turned and the view did not" can be tried on a log before it is tried
in the filter. Not done this round because no log has the view yet.

### L and its first frame: prone out of an emote (Stable)

Stable 308, 08:15:46.9 to 47.1. Two frames over the limit; the soak printed only the larger.

- **F1**, head camera, not looked at, nothing carried: the eye sets off downwards at 0.021, 0.123, 0.248 m a frame
  (0.133 m of change).
- **F2**, the third native frame: the eye has gone on at the lent speed for two frames (0.222, 0.174 m) and the rest
  of it, 5.2 m/s, drops in one frame: 0.179 m. The view dips to 0.335 m above the ground, 0.26 m under where it
  rests, and rises again over half a second. This is L as documented; feel.47 has the same (0.144).

New this round, by arithmetic: **F1 is the damping's limit coming into force**, and the lent speed of F2 is the
head's whole speed for the same reason. Stable low-passes the head at 350 ms and never lets the eye be more than
0.25 m behind. A head that falls 0.13 m and then 0.26 m a frame gives, through `tfp_eye_damp_follow` at 33.3 ms:
0.012, 0.128, 0.260 m. Seen: 0.021, 0.123, 0.248. The second frame is the limit reached part of the way through.
The diagnosis could not say whether the damping ran in those frames; the shape says it did, and `damped=` and
`damp=` will say so outright.

Nothing within a 0.25 m limit mends it. A head at 7.7 m/s uses the whole 0.25 m in one frame at 30 frames a second;
after that the eye has the head's speed whatever the curve. To keep the eye's step from changing by more than
0.06 m a frame it needs 4.3 frames to reach that speed and falls about 0.5 m behind meanwhile. That is a different
camera: the eye half a metre above a falling head for 150 ms, looking down on the body's own back. It may well be
the better one (a base-game camera lowers over 0.3 to 0.5 s and does not ride a bone), but whether the picture is
right is not a thing a number says. It needs the game and an eye.

For F2 alone, earlier rounds rejected eight variants; the diagnosis adds one sign the filter has in the edge's
own frame (the rig eye is already behind along the lent way: -0.111 m here, -0.144 m in feel.47, -0.059, -0.167 and
-0.100 m in soak 19's three) and shows it is not enough alone: other edges have it while the body travels.

### A crouch out of an emote (Stable): the same limit

Stable 166, 08:10:15.7, 0.067 m (feel.47: 0.065). Head camera, steps 0.015, 0.020, 0.087, 0.109, 0.113. A 350 ms
low-pass alone cannot change its step by 0.067 m in a frame. A head going 0.12 m a frame gives 0.011, 0.021, 0.078,
0.120 through the damping: the limit reached in the third frame.

A mend was tried on paper and **not made**: above a knee the lag is let go on a shorter time, solved exactly per
frame so it does not depend on the frame time; below the knee nothing differs by a bit, and the 0.25 m stays the
most. Largest change of the eye's step, old to new, for made-up heads (knee at 0.6 of the limit, a sixth of the
time above it):

| Head | 8 ms | 16.7 ms | 33.3 ms | 50 ms |
|---|---|---|---|---|
| Crouch, 0.5 m at 3.3 m/s, 100 ms to speed | 0.021 to 0.010 | 0.043 to 0.023 | 0.087 to 0.040 | 0.131 to 0.080 |
| Crouch, 0.5 m at 3.3 m/s at once | 0.019 to 0.009 | 0.043 to 0.023 | 0.059 to 0.033 | 0.131 to 0.080 |
| Prone, 0.9 m at 7.7 m/s | 0.040 to 0.036 | 0.070 to 0.077 | 0.194 to 0.173 | 0.289 to 0.251 |
| A landing, 0.3 m at 4 m/s | 0.008 to 0.004 | 0.009 to 0.013 | 0.011 to 0.044 | 0.010 to 0.044 |
| A step down, 0.15 m at 2 m/s | the same | the same | the same | the same |
| Head bob, 0.04 m at 2 Hz | the same | the same | the same | the same |

It halves the crouch and does nothing for prone. It also makes the eye's step change four times as much in a move
of 0.15 to 0.25 m (the landing row), where today's low-pass is at its smoothest. That is trading one frame of
0.067 m, once in a soak, for a little more of the head in every landing: Stable's whole point is that the head's
jerks do not reach the view. Not worth it unseen. The script is `~/.cache/tfp-round10/work/knee.py`. With `damp=`
in the log the head's true path can be had from the next soak, and this or a longer leash tried on it.

### A dive out of an emote, in the head camera (Bodycam 279 and 289)

08:37:59.950: 0.489 m as a vector, the largest single figure of the session. The view had been in the head camera
for an emote; the frames are the six before the native view came back. The head goes 0.538, 0.245, 0.033 m a
frame, its height above the root 1.15, 0.66, 0.37 m, and the root's up axis is tilted in the first frame and
upright after. Inferred: the game cuts the pose from the emote to the dive in two frames, and the head camera sits
on the head. The filter did nothing, by design: nothing is looked for in a head-camera frame off foot (it left the
eye behind the head of a thrown body for half a second, once). 08:38:26.692 is the same before another entry, after
frames the lock missed (`helper error 15`, ragdoll flag 1, in an emote), which is a fault of its own.

Left. To take up a jump of the head off foot is the thing that was taken out. The rows now say `off_foot=`.

### The stratagem menu (Bodycam 226): thrown before looking

08:36:05.4. For five frames before `State: holding` the rig eye goes 0.170, 0.023, 0.088, 0.033, 0.039 m and is
shown whole (0.149 m). Looking begins when the control mask changes, 170 ms after the rig first moved. Nothing in
the log leads the rig's move: no Motion line, no State line. The Gate line of that second counts the avatar bit
changing five times, but per second, not per frame. Left; a signal that leads has to be found first.

### The entry's dead stop (matrix quick-swaps and stratagem-menu, Bodycam 162)

Every native entry throws the rig eye about 0.33 m in its second frame (taken up) and brings it back over 300 ms:
slowly at first, then 0.06 to 0.077 m a frame for three frames, then a dead stop about 358 ms after `Pose: begin`.
31 such stops in this log with the body standing. In 23 some of the fast frames were taken up and the stop shows
0.000 to 0.037 m. In 8 all three were followed, the first being a hair under the measure, and the stop shows 0.035
to 0.072 m. A let-down at a followed stop would hide it, and is the coasting past a stop that rounds 1 and 7 decided against.

What throws the eye is not known. Looked at this round:

- The mod's own draw animation (`src/pose_helper.c`, `entry_animation`: the rig starts 0.35 m down and 0.06 m back,
  0.355 m together, and rises over 220 ms on an ease-out) is the right size. The eye's excursion from where it
  comes to rest is 0.31 to 0.33 m in the three flagged entries.
- It is the wrong shape (an ease-out is fast first and ends softly; this is slow first and ends dead) and the wrong
  length (220 ms; this takes 300).
- By the source it cannot reach the eye: the offset is on node 5 and "the camera is a sibling of node 5".

So the size may be a coincidence, or the game may blend the rig from the pose written at arming in its own time.
One run settles it and nothing offline does: the draw animation off (`tfp_pose_set_entry_animation(0, ...)`; no
option reaches it today), and see whether the 0.33 m goes. If it does, the mend is in the pose helper and every
entry gets quieter. Left.

### R2, T and C at new places

All documented and not mended; rounds 1 to 7 tried each. What this session adds is frames:

- R2 at a braking: 08:13:20.3, a sprint ending 330 ms after the entry, 0.119 m for a wanted 0.053 m (feel.47, the
  same action: 0.158). Now `tests/reference/trace-braking.log`.
- R2 at a dive's launch (08:16:08.5) and a landing (08:34:07.1), and with a root turning 3.2 degrees a frame
  (08:37:14.2).
- T at a turn's end: 08:37:21.6, 0.068 m sideways two frames after the turn stopped. That it is the turn's kept
  speed is inferred.
- C as a brake: 08:18:55.9 and 08:34:07.4. The native view comes in while a catch-up runs at 3 m/s; the new curve
  keeps that speed and gets its length from the distance alone (105 and 137 ms), and one frame later it is at
  0.6 m/s. Larger than the 0.028 m written down for C. A curve that allows for its start speed was tried: 6 checks
  fail, 8 probes are worse, and carries cut off go from 14 to 18.
- C on retail's glide: 08:16:06.4, the fourth frame at the curve's steepest.

### The eye's own, with nothing carried

A landing in the native view shown as the game's own first-person eye has it (08:13:13.044, 0.078 m), and a rig eye
that slides and freezes when a hold begins (08:14:41.8, 0.061 m). No rule acted. They stay failures and are now
printed as `the eye's own`.

## The earlier logs through the filter

The filter was not changed, so every log replays as it did. Run before the first commit and after the last, with
`replay.py LOG --logged REV`, "the present filter, replayed, there":

| Soak | Build | The filter's steps (beyond the root's own) | Metre-frames |
|---|---|---|---|
| 8 | 9a3470b | 9 (8) | 179.5 |
| 9 | 9a3470b | 16 (15) | 312.9 |
| 10 | 66ee111 | 4 (4) | 117.8 |
| 11 | 66ee111 | 7 (6) | 209.5 |
| 13 | f557194 | 7 (3) | 115.6 |
| 14 | f557194 | 7 (3) | 95.6 |
| 15 | b486193 | 10 (3) | 110.1 |
| 17 | ebe3c1f | 10 (4) | 126.6 |
| 18 | ebe3c1f | 26 (12) | 268.4 |
| 19 | ebe3c1f | 17 (15) | 256.8 |
| 20 | b8a591b | 17 (15) | 334.0 |
| 21 | e1b57fd | 14 (7) | 222.9 |
| 22 | 06f72dd | 21 (12) | 354.9 |
| 23 | 0319809 | 25 (14) | 264.4 |
| 24 | 0319809 | 48 (26) | 510.8 |

The same before and after, to the digit.

What a replay cannot show of this round: nothing was changed that a replay runs. The new Trace fields and the new
windows only appear in a log a new build writes.

## What only the game can show

1. That the build still runs and the Trace lines come out with the four new fields, and how many more frames a
   soak judges with a window at every change of action.
2. Whether `damped=1` and a `damp` of 0.25 m long stand in the frames of a prone or a crouch out of an emote, as the
   arithmetic says.
3. Whether a player reads a climb as a pop. The numbers say the eye moves with the body and no more.
4. Whether the 0.33 m at every entry goes with the mod's draw animation off.
5. Whether, in a backwards dive, `view=` stays while the root's axes go round. That is the evidence W needs.
6. Whether a longer leash for the Stable eye in a fall looks right. The picture, not the figure.

## Round 13: the game always finds its own weapon socket

Written 2026-11-24 (branch `round13-arms`), after round 12's read-only plan and its challenge
(`~/.cache/tfp-round12/PLAN.md`, `CHALLENGE.md`) and one game session on feel.49 with a test switch. **This round
changes what the player sees**: where the camera sits against the drawn arms and gun whenever the body's hands are
not where the rig's own are. The filter is not touched.

Nothing of this branch was run in the game. The proof run below was feel.49 with `arms_live_restore.txt`, which does
what this branch now does by default.

### The finding

The game's kind-6 evaluator seats the first-person eye by the rig's weapon socket: node `0x4fdd3337`, rig node 8,
joint 41 of the 42 the arm drive writes (`~/.cache/tfp-round9/eval.txt`, game+0x1287423 to 0x1287785). It puts the rig
so that the socket is at depth D before the eye. The arm drive wrote that socket and left it in the rig until the
next frame, so the evaluator read the mod's socket: every move of the drawn arms along the view moved the camera the
other way. A melee 0.7 m in a frame, a backward dive, the aim fade, the alignment's 150 ms ease, the first frame of
every hold (where the drive did put the game's values back, and the eye went the socket's whole offset at once).

### The proof run

Stable, soak seed 15, twice: the build as it is, and the same build with `arms_live_restore.txt` (the game's joint
values put back after every primary draw). The first is the second half of `~/.cache/tfp-soak-25.modlog`, from the
`Camera style: Stable` line at 10:19:44.878; its output is `~/.cache/tfp-feel49/soak-bodycam-15.out`, **named the
wrong way round** (the panel was switched the other way than the file names say). The second is
`~/.cache/tfp-soak-26.modlog`, output `~/.cache/tfp-feel49r/soak-seed15.out`. No crash in either.

| | As it is (soak 25, Stable) | Put-back (soak 26) |
|---|---|---|
| Actions, flagged | 434, 74 | 337, 30 |
| Frames over the limit | 270: 260 the eye's own (251 along the view), 10 the filter's | 42: 32 the eye's own (21 along the view), 10 the filter's |
| Largest | 0.753 m (a melee) | 0.164 m (the filter's, a sprint into a native entry) |
| Holds whose first 150 ms had a jump taken up | 39 of 60, up to 0.54 m | 0 of 56 |
| Entries with a jump taken up 0.1 to 0.7 s after | 43 of 60 | 11 of 57 |
| Kind-6 seconds with `eye_jump` of 0.15 / 0.30 / 0.60 m or more (every second, traced or not) | 49 / 14 / 11 of 887 | 2 / 0 / 0 of 664, after the second the view was switched on |
| Frames not held in first person | 0 | 2 (quick-swaps, head camera, helper error 15) |

The same seed gives the same action at the same place in the list, so the first 337 actions can be set side by side:

- flagged 57 against 30; 16 in both, 41 only as it is, 14 only with put-back;
- these left the list: pistol-aim (7 of 10 flagged before, none now; largest 0.144 against 0.009 m), aim+swap (5),
  aim-fire (3), prone+stim (3), aim-walk (2), crouch (2), and ammo-check, stim, pistol-reload and melee (1 each).
  Plain aim was not flagged in these 337 in either run (largest 0.059 against 0.026 m);
- the melee: 12 of the 16 have no traced frame in either run. The four that have: largest 0.753 m against 0.025 m.
  The untraced ones are covered by the `View:` line of each second: none over 0.30 m with put-back.

The challenger's pass marks, all met: no jump taken up at a hold's edge; counted frames from 270 to 42 (it expected
about 60 for both styles together); no melee second over 0.3 m.

### What changed

1. **Put-back is the rule** (`src/arm_drive.c`, `src/arm_drive.h`, `src/mod_view.c`). While the arm drive is on, the
   game's joint values are put back after every primary draw. The rig holds the mod's values from the draw's write
   to the end of that draw and no longer. No logic of the drive changed: the path was there for holds
   (`restore_after`), and the binder now asks for it always (`tfp_arm_drive_put_back`).
   - `arms_live_keep.txt` beside the DLL: the written values stay until the next frame, as before. For the
     comparison in the game only. It is not in `docs/guides/TEST-BUILD.md` yet (that file was not to be changed in
     this round).
   - `arms_live_restore.txt` is still read and changes nothing; with both files, keep wins and the line says so.
   - The start line says which runs: `Arms: the rig's own joint values are put back after every primary draw ...`
     or `Test: arms_live_keep.txt: ...`.
2. **The Trace row** ends with three more fields:
   - `sock=%.5f`: the weapon socket as the arm drive drew it in this frame less the game's own, along the view, in
     metres (positive: drawn further out). Under put-back it is the gun's depth error on screen. With `arms=2` it is
     how far the eye was thrown, and `eye + sock * view` is the eye the game would have had: put-back can be tried on
     any such log without the game.
   - `arms=%u`: 0 not driven (off, another camera, refused) or not known for the frame, 1 driven and put back, 2
     driven and left written, 3 driven in a hold or with the gun away.
   - `eye_edge=%d`: 1 where the presented eye's step changed by 0.15 m or more in this frame. The camera helper
     then opens a Trace window itself, with the six frames before, or keeps the open one open (`src/trace_edges.h`).
     A melee has no State line and no change of action; this is what gets it traced.
   - How `sock` gets there: the drive works it out at the draw from the two socket records it has (`base` and what
     it writes), through the rig root's axes onto the rig eye's forward axis. The draw comes after the frame's
     camera call, so the binder hands the figure to the helper at the next tick for the newest frame presented
     (`tfp_camera_trace_draw`), before it reads the rows. Where the game sets the camera twice in a frame, the
     earlier row says `arms=0`; the readers keep the later one.
   - 0.15 m is at 30 frames a second. A faster game spreads a move over more frames and each changes the step by
     less.
3. **The harness** (`tools/harness/matrix.py`, `soak.py`, `trace.py`).
   - The camera style is read from the log's `Camera style:` lines: printed at the top, where it changes, and in
     the summary (`camera style: Stable throughout`, or `... NOT ONE STYLE, judge the stretches apart`). Each matrix
     phase's result carries it. No argument and no file name says it.
   - `soak.py --log LOG` judges a log that is there, one line for each style it ran in. That is where the figures
     of the table above come from.
   - Each frame at or over the limit is printed with what is judged split along `view=` and across it, and "the
     eye's own" reads "the eye's own, along the view" where 0.06 m or more lies along it and less across. The
     summary counts them. **Nothing is excused**: `POP_M`, the counts and whose of every frame in soaks 22 to 26
     are what they were (checked frame for frame against `main`).
   - `trace.py` reads `view=`, `sock=`, `arms=`, `eye_edge=`; `replay.py` takes the longer line as it is.

### Who read the written joints, and what changes for each

| Reader | What it read | Now |
|---|---|---|
| The game's evaluator (the eye) | the written socket | the game's own socket. This is the change |
| The drive's own next frame (`tfp_graft_underlying`) | the written record, and recovered the game's value from what it had saved | the game's own record itself. The same values; one comparison instead of a recovery |
| The rest alignment and the `Rest:` line | the game's own socket (`base`), recovered | the same value, read directly. What is measured and kept does not change. What the line calls "socket X m off the rig's own" is now seen on screen as the gun's depth, where before the camera hid it by moving |
| The alignment's 150 ms ease, the aim fade (120 ms), a provisional alignment taken again | moved the written socket, and so the eye | move the drawn arms and gun only |
| The hold's put-back | the game's values went back in a hold and with the gun away; the hold's first frame re-seated the eye by the whole offset | unchanged path, and no edge: the frame before a hold was put back too. `sock=` says 3 in a hold |
| The gun's units (the weapon tree) | refreshed against the written socket and left there for the game's update | refreshed for the draw, and again against the game's socket after it. The game's update (flash, tracers, casings) has the gun where the rig's own arms hold it, `sock` away from where it is drawn |
| Sleeve and glove units on the rig | refreshed after the write | refreshed after the write and after the put-back |
| The head camera's held eye (`src/camera_helper.c`, the native eye remembered for a weapon when the view leaves) | the rig eye as the written socket seated it | the rig eye as the game's socket seats it: steadier, and elsewhere by `sock` where the view left mid-action. The watch that sets a moved eye aside for 200 ms (5 cm in a frame) fires less |
| The `Hold:` line's rig eye, the entry trace | the same rig eye | likewise |
| Hand grips and sleeves (`src/grip_hand.c`, `src/arm_pieces.c`) | the rig's world poses in the tick | **refused on this build** (held back since feel.18). Forced on with `arms_on.txt` they would now read the rig's own arms in the tick, not the drawn ones. Not tested |
| The pose helper (node 5, the depth pair) | does not read the socket | unchanged, bit for bit (`tests/run-diff-pose.sh`) |

One more write of up to 42 joints and one more refresh a frame. What that costs was not measured: the `Cost:` line
times the write before the draw only (56 us mean in both runs), not the put-back after it (`src/render_slot.c`).

### Tests

- `tests/arm_drive_test.c`: `test_game_sees_its_own_socket` (a melee 0.8 m along the view in 100 ms, at 8, 16.7, 33.3
  and 50 ms a frame: after every frame the rig's 63 records are the game's own bits and a model of the evaluator,
  D less the socket the rig holds, does not move; with the values left the same scene throws it by `sock` and the
  drawn joints are the same bits), `test_fade_and_ease_under_put_back`, and the challenger's
  `test_hold_begins_under_put_back` (the socket 0.2 m off along the view, a hold begins: no change across the edge;
  with the values left, the whole 0.2 m in the hold's first frame). 75 031 checks.
- `tests/camera_smooth_test.cpp` scenarios 23 (the eye opens a window) and 24 (`sock`, `arms` in the rows);
  `tests/trace_edges_test.c`.
- `tests/test_harness_trace.py` `AlongTheView`, `CameraStyle`; `tests/test_harness_replay.py` (the longer row).
  69 harness tests, 58 before.
- The tests of the leave-written path stay and ask for it by name.
- Watched failing first: all of the above. One caveat: the drive's put-back path existed, so the three drive tests
  failed for want of the new figures (`stats.draw`), and were then checked by taking the put-back out of the test's
  frame (they fail at the first frame).

### What is left under put-back, and whose it is

42 frames over the limit in 30 actions of soak 26; and 10 the body's own, not counted.

| Class | Actions | Frames, size | Whose | In soak 25 at the same place |
|---|---|---|---|---|
| A. A dive's launch (and one sprint's stop): the root's step grows over two frames by under 0.06 m each, the rig eye makes it in one, a frame late. 65 to 68 ms after the action became dive | dive 4, 8, 64, 148, 265, 331; dive-back 38, 142, 286; w+dive+swap 179, 199, 293; sprint+swap 202 | 13; 0.069 to 0.107, twelve of them 0.069 to 0.085 | the body's (the game's own lag; the judge takes nothing off a root change under 0.06 m) | flagged there too where traced, at 0.12 to 0.51 m: the written socket on top of it |
| B. Inside a dive, across the view: 300 ms in, and at a landing | dive 4, 148 | 2; 0.074, 0.088 | the eye's own | hidden under the larger frames |
| C. A reload's step: the eye goes 0.06 to 0.15 m back along the view when the action becomes reload (two frames, the first 0.084 to 0.096), stands there for the whole reload, and returns when it ends (in the one traced to its end, to within a millimetre of where it stood). Body still, nothing looked for, nothing carried | reload 11, 12, 36; dive-back 38 (landing in a reload) | 8; 0.072 to 0.116, all along the view | the eye's own; most likely the game's | not traced there (all 12 reloads). The `View:` lines of the same two seconds read 0.080 and 0.079 m, with no change of the mod's placement: the step is not put-back's |
| D. Back to idle: standing up from prone, a vault's end. The eye starts a glide of 0.04 m a frame along the view, 66 ms after the action became idle. Body root still | jump-vault 68, 149 (two), 240, 316; prone 229, 297 | 7; 0.061 to 0.070 | the eye's own | vault 68 was 0.105 m; three vaults and one prone were not traced; prone 229 was 0.052 m |
| E. A native entry with 0.06 to 0.66 m carried, 67 to 270 ms in | sprint 178 (three frames, 0.164 the largest); back 141 (two); grenade+swap 248; w+dive+swap 179 | 7; 0.064 to 0.164 | the filter's | back 141: 0.149 m. The others had no flagged frame there or were not traced |
| F. The head camera within 270 ms of a swap, something carried | w+dive+swap 128; back 141; sprint+swap 221 | 3; 0.061 to 0.072 | the filter's | 128 and 221 had the filter's frames too (0.079, 0.076) |
| G. The head camera's own in the frame of a swap's State line, inside a dive | w+dive+swap 147, 293 | 2; 0.067, 0.075, mostly across the view | the eye's own | 147: 0.065 m, the filter's |
| H. One frame not held in first person (head camera, helper error 15: the case of `tests/camera_smooth_test.cpp` scenario 19); the jump is under the limit | quick-swaps 99, 125 | none | the lock's | none missed in soak 25; soak 22 had two of the same |

By whose: the body's 13 frames, the eye's own 19 (B, C, D, G), the filter's 10 (E, F). The judge prints class A as
"the eye's own" like the other 19 (32 in its count): that it is the body's is this reading of the rows, not a rule. By action: dive 6, w+dive+swap
5, jump-vault 4, reload 3, dive-back 3, prone 2, quick-swaps 2, sprint+swap 2, sprint 1, back 1, grenade+swap 1.

**Did put-back make anything worse?** Not that the two logs show.

- Where both runs have a figure for the same action (147 of the 337): 51 were over the limit and shrank by more than
  0.01 m; 35 of them came under 0.06 m and 16 are still over it. 3 went over the limit from under it: w+dive+swap 179 (0.038 to 0.074: classes A and E), prone 229 (0.052 to
  0.070: D), grenade+swap 248 (0.051 to 0.069: E). All three are classes both runs have, at 0.06 to 0.07 m.
- Of the 14 actions flagged only with put-back, 9 had no traced frame in soak 25 (reload 3, jump-vault 3, sprint,
  dive, prone), so nothing was judged there; for the reloads the `View:` lines show the same step. 2 are the missed
  frame (H). 3 are the ones above.
- The two missed frames are the one thing new in kind. They are head-camera frames, where the drive does nothing,
  and soak 22 had the same; that put-back has no part in them is likely and not shown.

What the classes say for the next round:

- A is honest motion at 0.07 m, flagged because the root's own change is spread over two frames at under 0.06 each.
  It was hidden under M1's larger frames. No rule is added for it here.
- C is the largest thing left that a player would see standing still. Not settled whether it is the game's own
  (its rig's reload pose) or the mod's per-action placement on rig node 5, which sits above the socket and which the
  evaluator therefore sees like any move of the socket. For the game's own: soak 25 has the step with no `Motion:`
  line in those seconds, and the same placement change gives 0.060 m prone and 0.149 m standing. Against: one frame
  of 0.09 m is not how an animation blends. `sock=` will not tell the two apart (both move the drawn and the game's
  socket alike). A reload with the reload placement set equal to the idle one would.
- E and F are the filter's old cases at entries and swaps. Its input is another eye now; they are to be judged again
  on a soak of this build before anything is mended.

### What the picture shows

Twelve poses each, one frame a pose, taken by hand: `~/.cache/tfp-feel49r/sheet.jpg` (put-back) against
`~/.cache/tfp-feel49b/sheet.jpg` (the build as it is; another mission and light, and two more frames).

- With put-back the gun and hands are in view in 10 of the 12: hip, looking down, pistol, prone, prone looking down,
  melee, reload, aim, sprint, crouch. The other two have none in either build: the frame in the middle of a swap
  (the head camera, with the back of the helmet filling the middle of the picture) and the stim (no gun in the
  hands).
- The build as it is shows no gun in the prone frame and none in the melee frame; put-back shows the pistol in both
  prone frames and the rifle in the melee frame.
- No frame shows the gun behind the lens or cut off by the near plane, as far as a thumbnail 600 pixels wide shows.
- Resting poses look the same in both, as they should: at rest the alignment makes `sock` zero.

The challenge expected worse from the hold edges of soak 25: the eye going towards the drawn arms by 0.11 m or more
in 16 of 149 holds, by 0.20 m or more in 8. Twelve stills do not rule that out; they are single frames.

### What only the game can still show

1. That this branch runs: the start line, `sock=`, `arms=1` and `eye_edge=` in the Trace rows, a window at every
   melee, the style at the top of a soak's output.
2. **The gun just after a swap, before its first rest.** A provisional alignment was hidden by the camera until now
   (four holds of soak 25 at 0.47 to 0.50 m, a weapon with "no rest alignment kept for it yet"). It would show as a
   gun out of place, or out of view, until the first rest. `sock=` in those rows says how far.
3. **Prone with the view pitched**, and **standing, looking 25 degrees down**: whether the gun stays in view and
   clear of the near plane (prone with one weapon read -0.16 to -0.20 m in nine holds: a steady offset).
4. Hip fire: muzzle flash, tracers and casings come from where the game has the gun, `sock` away from where it is
   drawn. Zero at rest; in a moving burst it is whatever the row says.
5. A pass drawn after the primary one (the arms' shadow, a scope picture) with the rig's own arms.
6. Whether the reload's step (C) is the game's: a reload with the reload placement equal to the idle one.
7. Whether the two missed frames come again, and without the arm drive.
8. A soak in each style on this build, the styles read from the log, and the same with `arms_live_keep.txt` for the
   comparison.

### Not proven

- That every one of soak 25's 251 along-the-view frames was the socket. 21 of soak 26's 32 own frames still lie
  along the view (classes A, C, D): dives go along the view, and so does whatever C is.
- The cause of C and of D.
- Anything about Bodycam under put-back: the proof run was Stable only.
- `sock=`, the eye's own windows and the style reading have run in tests and on old logs, not in the game. The
  binder's hand-over of `sock` to the right frame rests on the order tick, camera call, draw in every frame; where
  that does not hold, a row carries the neighbouring frame's figure.
- The filter's replays are the same as on `main` for soaks 20 to 26 (run and compared); soaks 8 to 19 were not run
  again. None of the filter's files changed.

## Round 19: a move straight out of an emote (THE CUT)

Written 2026-11-24 (branch `round19-emote-move`), from the logs of feel.50 and feel.51 (`~/.cache/tfp-soak-27` to
`-30.modlog`). Nothing here was run in the game.

### What the rows say

Sprint, dive or dive-back straight out of an emote, the head camera (kind 4) holding the view and the gun out of
the hands (`Hold: ... why=the gun has left the hands`, phase=waiting). Soak 30 at 16:33:39.703 (emote 174, then
sprint 178), as the Trace rows have it, with the head = wanted - damp taken against the root:

| | before (5 frames) | the frame | after |
|---|---|---|---|
| root's step | 0.003 to 0.011 m, then 0.050 | **0.163 m**, yaw +3.6 degrees | 0.054, 0.024 |
| head against the root | 0.002 to 0.010 m | **0.340 m** | 0.043, 0.036 |
| damp (Stable, 0.25 m most) | 0.18 to 0.25 m, falling | 0.250 (the limit) | 0.19, 0.14 |
| eye shown | 0.020 to 0.052 m | **0.355 m** | 0.064 |
| looked, taken, correction | 0, -, 0 | 0, -, 0 | 0, -, 0 |

The other cases are the same frame: the head 0.34 to 0.61 m against the root in one frame, from under 0.4 m/s, the
root lunging 0.08 m or snapping 0.16 m, a dive-back's yaw flipping 157 to 180 degrees. Every one in soaks 27 to 30:
27 at 12:52:57.770 (the cut takes two frames there, 0.39 and 0.32 m: 0.401 then 0.619 m of step change shown),
13:04:44.367, 13:05:17.921; 28 at 16:03:34.909, 16:04:02.153; 29 at 16:16:30.771, 16:17:04.358; 30 at 16:33:39.703,
16:37:34.709, 16:38:01.952. Soak 25 (feel.49) has none that nothing looked at: its head jumps of 0.27 to 0.36 m all
fell in a looked-at window and were taken up.

### Why the continuity took none of it

Not looked for. `smooth_detect` looks for jumps for `SMOOTH_EVENT_MS` (600 ms) after a change of the control mask,
the request's kind or weapon, the binder's weapon key, or a word from the binder. The gun left the hands 0.9 to 1 s
before (the `Hold:` line), and moving out of an emote changes none of those: every row says looked=0. Within the
head camera only a change of camera is taken up otherwise.

Not the damping, and not the head camera's own path: the damping did what it is for. Stable took 0.25 m of the
head's 0.34 to 0.54 m (its limit, reached in that frame), Bodycam 0.10 m; the rest went through. `off_foot` is 0 in
all these rows (a dive is "on foot" to the layer it reads, round 14), so the head-camera exclusion for a thrown body
did not apply either. `orphan_head` is not involved: these are kind 4 rows with source=head.

### What changed

The smallest place is the continuity: a frame that is no event and is not looked at, where the game re-seats the
head as it re-seats a rig.

- `src/camera_continuity.h`, THE CUT: `tfp_continuity_step_cut` takes the head the eye is built on, before the eye
  damping, in the root's frame (NULL where it is not given; `tfp_continuity_step_in` is that call with NULL). A frame
  in which nothing is looked for and the head moves `TFP_CONTINUITY_CUT_M` (0.25 m) or more against the root, or
  `TFP_CONTINUITY_CUT_ACCEL` (150 m/s^2) times the frame's time squared where that is more, from under
  `TFP_CONTINUITY_CUT_REST` (1 m/s) the frame before, is taken up as a change of camera: whole, on the curve, the
  speed lent from before (none). The frame after one cut can be a cut too (soak 27), a third cannot. The root's
  course is kept through a cut frame and nothing is tried from it: believed, a dive-back's yaw flip was the course of
  the frame after, the root read as re-seated off it, and what was carried swung round by as much again (0.376 m of
  step change at 16:16:30.838 of soak 29, found by the replay).
- `src/camera_helper.c` `smooth_present` gives the head in a head-camera frame (kind 4, source head) of a body that
  is on foot and not down, not in full aim or its gap. The trace row says `taken=cut`
  (`TFP_CAMERA_TRACE_CUT`), and the `Smooth:` line counts the cuts apart from the changes of camera.
- `tools/harness/replay.py` reads `off_foot=` and `damp=`, gives the filter the head where the helper would
  (`head_given`: kind 4, source head, not off foot, not full aim; a line before feel.48 does not say off_foot and is
  taken as on foot), and writes HeadFrame rows (`--emit-head`) for tests.

What is not a cut stays as it was: the dive's own arc (the head moving 0.1 to 0.2 m a frame against the root after
the first frame: never from rest), a body off foot (thrown, ragdoll: the head is not given; soak 28's throw is no cut
even with it given, the head going 2.7 m/s the frame before), the held eye let go in an emote (0.15 to 0.18 m, round
14's M), prone out of an emote (the head from rest at 120 m/s^2: 0.13 m in a frame at 33 ms, 0.30 m at 50 ms, under
the bound at every frame time), every native frame, and every frame something is looked for.

Two damping scenarios of `tests/camera_smooth_test.cpp` (17 and 20) dropped the head 0.5 m in one frame from rest to
fill the damping's lag. That is a cut now; they drop it in two frames (0.24 and 0.26 m) and test the damping as before.

### Tests

- `tests/camera_continuity_test.c`: the real rows of soaks 27, 29 and 30 (`tests/reference/soak-30-cut.h`: sprint,
  dive-back twice, dive, the two-frame cut): the cut's step change against the root's place under the measure
  (0.001 to 0.013 m, the log 0.20 to 0.55 m), the frame after and the arc after it no more than the eye's own and the
  curve (under 0.03 m), no frame of the arc taken up. Soak 28's throw and soak 30's held eye: no cut, nothing carried.
  Made up at 8, 16.7, 33.3 and 50 ms: a 0.4 m cut, then the dive's arc at 30 m/s^2 against a root lunging at 5 m/s
  (nothing shown in the cut's frame, 0.002 to 0.041 m beyond the arc's own after it, under 0.01 m carried after 288 to 301 ms); the head from
  rest at 60 and 120 m/s^2 is no cut.
- `tests/camera_smooth_test.cpp` scenario 25: the same through the helper, Bodycam and Stable, on foot and thrown.
- `tests/test_harness_replay.py`: reading the fields, where the head is given, the rows for a test.

### The logs through the filter

`replay.py LOG --logged REV`, the present filter where the replay is exact, before (main, 383ddb1) and after:

| Soak | Build | The filter's steps, before | after | Metre-frames, before | after |
|---|---|---|---|---|---|
| 8 to 26 | | the same to the digit | | the same | |
| 27 | b70333e (feel.50) | 18 | 25 | 244.6 | 251.3 |
| 28 | cc0a95f (feel.51) | 13 | 17 | 122.0 | 126.3 |
| 29 | cc0a95f | 21 | 26 | 160.5 | 164.8 |
| 30 | cc0a95f | 12 | 17 | 89.4 | 93.2 |

The cut frames themselves, the log's step change against the present filter's (shown in the world, so the root's
own lunge of 0.08 m stays in it):

| Soak, frame | log | present | the root's own change |
|---|---|---|---|
| 27 12:52:57.770 / .804 | 0.402 / 0.619 | 0.084 / 0.071 | 0.083 / 0.082 |
| 27 13:04:44.367, 13:05:17.921 | 0.291, 0.481 | 0.083, 0.077 | 0.083, 0.082 |
| 28 16:03:34.909, 16:04:02.153 | 0.292, 0.486 | 0.083, 0.079 | 0.082, 0.082 |
| 29 16:16:30.771, 16:17:04.358 | 0.306, 0.456 | 0.082, 0.080 | 0.081, 0.082 |
| 30 16:33:39.703 (sprint) | 0.348 | 0.162 | 0.155 |
| 30 16:37:34.709, 16:38:01.952 | 0.272, 0.324 | 0.083, 0.080 | 0.082, 0.082 |

Every step added to the filter's count lies in these dives, 70 to 300 ms after the cut, on the dive's own arc: the
shown change is the wanted eye's own within 0.003 to 0.014 m (for example 16:37:34.909 of soak 30: 0.087 for a
wanted 0.085). The judge calls them the filter's only because the cut is still being let out there (0.03 m or more
carried), where it called the same frames the game's own before. The game's own count falls by as many or more (soak
30: 82 to 71). Nothing outside these actions changed.

### What only the game can show

1. That a dive or a sprint out of an emote now reads as one motion: the view stays and is eased onto the head over
   about 300 ms, and is not left behind it long enough to see the body from outside or the inside of the helmet
   (the eye is 0.3 to 0.4 m off the head at the cut). `taken=cut` in the row and the `Smooth:` line say it ran.
2. The sprint out of an emote keeps the root's own snap (0.16 m in one frame in soak 30): the root is shown, as
   everywhere. Whether a player sees it.
3. Whether a cut ever fires where it should not: a head-camera frame of a body on foot that moves 0.25 m against
   the root from rest for a reason of its own (an animation not seen in these soaks).
4. That a throw out of an emote still sets `off_foot` in its first moving frame, as soak 28's did.

### After the review of round 19

The review held the cause and the fix for the emote cases and found:

1. **A flick of the mouse was a cut.** The head handed to the filter was the head camera's eye less the damping,
   0.18 m ahead of the head node along the level view. In kind 4 the root does not turn with the view, so a turn of
   about 88 degrees or more in one frame after a calm frame moved that eye a chord of up to 0.36 m: flicks of 95 and
   180 degrees at 8, 16.7 and 33.3 ms were cuts, the eye 0.265 / 0.360 m off (0.18 m behind the head node) for about
   300 ms. Now the helper gives the head node itself (`smoothed`, the point `lock_damp_eye` damps), which does not
   move on a view turn: no cut, the eye on the head camera's eye in every frame, as main. The node moves 0.255 to
   0.553 m against the root in the eleven real cut frames (soak 27 12:52:57.770 is the least, against the 0.25 m bound).
2. **The root moving alone was a cut.** The root alone 0.5 m, the head and the eye still in the world: cut, the eye
   0.500 m off. A cut now also needs the head to jump as far in the world (the real cuts: 0.330 to 0.578 m); the
   root alone is read as before (Bodycam 0.060 m, Stable 0.310 m off at most, as main).
3. **The ease's end.** Soak 30 16:37:35.009, 300 ms after a cut, the step change went 0.009 -> 0.029 m where the
   cubic ended (it brakes hardest in its last frame). A cut is now eased on the quartic (1-s)^3 (d (1+3s) + v T s),
   at rest at its end with no acceleration, its length reckoned for its start (12 d / T^2 at ease_accel, up to
   max_ms times the square root of 2). Over the ten cuts, the 15 frames after each against main: the most a frame's
   step change is beyond main's 0.020 -> 0.008 m, summed 0.260 -> 0.141 m. (The quintic, at rest at both ends,
   brakes in its middle as hard as the cubic at its end: 0.021 and 0.429 m.)
4. **Exclusions not pinned.** Tests now pin each: a third cut in a row, a frame looked at, full aim, a change of
   camera, the frame after a start and after a restart, a head without the world, kind 5, a body that is down, and
   the first frame out of full aim. The ADS gap stays unpinned on purpose: it starts with a change of camera and
   lasts under 250 ms, inside the 600 ms in which jumps are looked for after one, so it cannot be told apart.
5. Scenario 17 drops the head 0.5 m in one frame again: with the smooth eye on that is a cut (the trace says so,
   the damping still runs at its 0.10 m, the eye is not moved in that frame), and the native view after it starts
   from where the eye is. Scenario 20 drops in one frame with the smooth eye off, in two with it on.

The node is smoothed by the head camera's own 0.06 m lag, so a made-up 0.4 m cut moves it 0.34 m: under the bound at
50 ms a frame (0.375 m, prone's 0.30 m in such a frame from rest stays shown), and shown as before there; at 50 ms a
0.55 m cut is a cut. The replay rebuilds the node from `damp=` and `view=` (feel.48 on); older lines are replayed
without the head. Soaks 8 to 30 replayed against main: soaks 8 to 26 the same to the digit; 27 to 30 eleven cut frames
(the ten cuts), 21 frames better by more than 0.02 m of step change, none worse (before: one, 16:37:35.009).

## Round 24: clambers and pick-ups

The report (feel.51, mostly Stable): "Camera has jerks and unintended movement when picking up things like backpacks,
equipment, or clambering." The log is ~/.cache/tfp-soak-31-user.modlog (2026-11-24, 20:14 to 20:36); the diagnosis
with its verifiers' corrections is ~/.cache/tfp-round24/pickup-clamber-diagnosis.md.

### What the rows say

**A. High clambers (proven, the main cause).** Three climbs on mask 0x22 (gun stowed, head camera), 20:27:42,
20:27:50, 20:28:13, all Stable. The root rises 1.8 m in about 0.3 s. The window in which jumps are looked for
(`smooth_detect`, 600 ms) was opened at the hand-off to the head camera and again at every change of mask
(0 -> 0x22 -> 0x20), and it looks at head-camera frames too. The head's crouch onto the ledge against the rising root
is a step change of about 0.1 m a frame in the root's frame: four frames were taken up as jumps (Trace 20:27:42.860 to
.917), the run's speed (the head going up with the root) was handed to the ease-out, and the shown eye went on rising
after the head stopped: 0.646 m carried, the shown eye 0.885 m from the head camera's own eye, then a sink of 0.4 to
0.7 m over 0.3 s at 0.04 to 0.09 m a frame. Stable's eye damping (350 ms, 0.25 m) lagged on top, and again in the
stand-up after the third clamber, which runs on mask 2 (the gun drawn) and held the eye 0.25 m under the rising head.
The replay of the logged filter matches the log to the digit in all three windows.

**B. Backpacks (real; the mechanism not proven).** 20:27:07, 20:32:10, 20:34:19: the native view leaves for "Native
camera request or firearm changed" and comes back 0.6 s later; the rig eye is 0.22 to 0.25 m under the head camera's
and re-seats itself against the root for about 300 ms (forward 0.32 -> 0 m, up 1.53 -> 1.76 m) while the body turns
0.1 rad a frame. After the change of camera and two or three re-seats were taken up, what was carried grew again with
nothing taken up: 0.068 -> 0.235 m at 20:32:10 (the window's figure: 0.154 m). Which part of the filter grows it is
not proven; zeroing from_speed trimmed it a quarter.

**Smaller.** Low vaults held in the native view (0x20): the game's own rig dip of about 0.3 m, about halved by the
filter, part of it a frame late; not changed here. Every native return eases a 0.17 to 0.24 m offset (class E): not
changed except after a backpack. Support-weapon pick-ups run on mask 2 through the swap path (other rounds).
`TFP_ACTION_PICKUP_MASK` (0x22) was a clamber all along: renamed `TFP_ACTION_CLAMBER_MASK`.

### What changed

- `src/camera_traversal.h` (new; the helper and `tools/harness/replay_filter.c` both use it): mask bit 0x20 is a
  traversal. A head-camera frame under it while the root moves (0.5 m/s, lingering 300 ms) is not looked at for jumps;
  a change of mask into, out of or within the traversal masks opens no window (weapon, request, camera and the
  binder's events still do); the head camera's eye damping is let go (40 ms, as at full aim) in a traversal and for
  600 ms after the mask leaves the bit (the stand-up).
- `src/camera_continuity.h` THE SETTLE, a test switch, OFF by default (settle_on.txt beside the DLL;
  `tfp_camera_set_settle`; replay.py `--settle`). With the file absent the filter is main's frame for frame. On: after the binder's `tfp_camera_settle_arm` (mod_view.c, on a leave of the
  native view for "Native camera request or firearm changed"), the next change of camera into the native view on mask
  0 within 2 s, of 0.10 m or more, holds the shown eye fixed against the root until the rig's step against the root is
  no jump against the one before for 3 frames (or 350 ms), then eases once, the curve starting against the rig's own
  even motion. It lets go with the frame's own answer if the rig goes 0.10 m further from the held eye than at the
  start. Tried and left: allowed at every entry on mask 0 (soaks 8-31: 554 frames worse, floats up to 1.05 m);
  "steady" as under 0.5 m/s (the climb at 20:32:10 never was; the one ease was 0.28 m); an ease from rest at the
  release (at 50 ms a frame a step change of 0.074 m for the rig's own 0.046 m); ending the hold with that ease when
  the rig goes away (soak 14 04:02:13.232, a first step of 0.196 m). Why it is off (the round-24 review): on, it makes
  frames in soaks 14, 19, 21, 24, 25, 27, 30 and 31 worse by up to 0.05 m of step change, holds the eye fixed for 170 ms
  while the rig moves 0.9 m (soak 14, 04:02:13; float 0.271 -> 0.375 m), is armed by every weapon swap (4 to 33 times
  a soak), and buys only the regrowth at 20:32:10 (0.154 -> 0.045 m), whose mechanism is still not proven.
- THE CLIMB (a run of jumps ending in a clamber's head-camera frame handing no speed to the curve) was tried and
  removed: switched off, the replay windows and soaks 8-31 came out frame for frame the same; the detect-off rule in
  camera_traversal.h already covers it.
- In camera_helper.c only `smooth_detect`, `smooth_present` (the settle switch and arm) and `lock_damp_eye`
  change; the eye-return and hold code that round19-hold-release works on is not touched.
- Log: the Trace line ends with `turn=(x y z)`, the direction the frame is shown with (the forward axis of the
  rotation handed to the game, in the world), and says `settle` in taken= while THE SETTLE holds; the Head line says
  "hiding was let go for N ms with the view on" when hiding comes back.
- Harness: replay.py reads the control mask, the camera style, the window opened only by a traversal mask and the
  settle arm from the log, and replay_filter.c makes the helper's decisions again (detect, the damping from the
  logged state on, the filter's hints). --from/--to prints each filter's offset from the raw target (the wanted eye
  less the damping), the same once the root stopped, the float, and the regrowth. trace.py `held_offsets`: the float,
  the least offset from the raw target over 300 ms; matrix.py fails a phase on a float over 0.26 m (Stable's damping
  holds 0.25 m by design) and has the phases clamber-low and clamber-high.

### Tests

- camera_smooth_test scenario 28: a high clamber in the head camera through the helper (0x22 then 0x20, a stand-up
  on mask 2, native view after), Stable and Bodycam, 8 / 16.7 / 33.3 / 50 ms a frame. Written first: the shown eye was
  0.69 to 1.0 m from the head camera's eye (0.37 to 0.74 m once the root stopped). Now 0.083 m at most and 0.060 m once
  the root stopped (the head camera's own smoothing). It also checks the head-camera rows' `turn`.
- camera_traversal_test: the rules, the root's motion and the linger at the four frame times.
- camera_smooth_test scenario 29: in the helper, a change of mask 0x20 -> 0x22 in the head camera (root still, no
  event for 1.3 s) opens no window (0 of 5 frames looked at); 2 -> 0 still does (5 of 5). The old rule put back
  (any change of mask opens the window) fails it.
- camera_smooth_test scenario 30: THE SETTLE's switch and gate in the helper. A native entry 0.3 m off after the
  binder's arm is held only with the switch on, the arm given and mask 0 (3 of 4 frames say +settle); switch off,
  mask 2 or no arm: none.
- camera_continuity_test: THE SETTLE (a made-up backpack return at the four frame times: no regrowth either way, the step change
  0.006 / 0.015 / 0.016 / 0.040 m against 0.007 / 0.013 / 0.025 / 0.046 m without, let go 100 to 300 ms later); its
  time limit and exit at the four frame times: a rig that stands is held exactly 3 frames, one that re-seats every
  frame is let go at 350 ms, one that goes 0.15 m further away is let go in that frame, and none is held where the
  caller does not allow it. Mutants of the 3 frames, the 350 ms (3500), the exit, the mask-0 gate, the switch and
  the arm are all caught.
- test_harness_round24: the float and the context readers, the matrix's float, and the replay windows of the user's
  log (skipped without it): with THE SETTLE off the backpack windows are main's (0bfdc37) frame for frame; with it on
  the regrowth is at most 0.10 m.
- Not tested beyond the replay: THE SETTLE during real motion in the hold (a fall, a dive, a throw); it is off.

### The replay windows (the user's log; current main 0bfdc37 -> this branch, THE SETTLE off; in brackets with it on)

| window | offset from the raw target | once the root stopped | float (300 ms) | regrowth |
|---|---|---|---|---|
| 20:27:42.7-43.4 clamber | 0.885 -> 0.218 m | 0.577 -> 0.000 m | 0.373 -> 0.000 m | 0.193 -> 0.000 m |
| 20:27:50.4-51.1 clamber | 0.860 -> 0.249 m | 0.513 -> 0.000 m | 0.376 -> 0.000 m | 0.177 -> 0.000 m |
| 20:28:13.1-14.8 clamber | 0.720 -> 0.240 m | 0.467 -> 0.052 m | 0.367 -> 0.000 m | 0.089 -> 0.000 m |
| 20:32:10.2-10.8 backpack | 0.449 -> 0.449 m (0.479) | - | 0.068 -> 0.068 m (0.055) | 0.154 -> 0.154 m (0.045) |
| 20:27:07.0-07.7 backpack | 0.258 -> 0.258 m (0.258) | - | 0.076 -> 0.076 m (0.115) | 0 -> 0 (0) |
| 20:34:19.6-20.4 backpack | 0.508 -> 0.508 m (0.508) | - | 0.093 -> 0.093 m (0.166) | 0 -> 0 (0) |

The offset at the clambers is the change of camera at the hand-off (0.218 m) or the native return. With THE SETTLE
off the backpack windows are main's to the digit: the drift at 20:32:10 (0.154 m) is not fixed by this round.

### The soaks through the filter (8 to 31, current main's filter 0bfdc37 -> this branch's, with its rules)

THE SETTLE off (the default): soaks 8 to 30 are main's frame for frame (every presented eye identical). Soak 31:
23 -> 18 steps, 94.4 -> 68.4 metre-frames, float 0.376 -> 0.181 m, 5 frames worse by more than 0.02 m of step change,
18 better. The worse ones are Part A's real motion now shown: 20:28:14.010 (0.005 -> 0.089 m, the stand-up's own
0.19 m root drop that Stable's damping had absorbed), and the head's bob in the climbs no longer smoothed
(20:27:50.776 +0.043, 20:28:13.189 +0.034, 20:27:42.798 +0.029, 20:27:50.680 +0.024 m). All soaks: 405 -> 400 steps,
5009.3 -> 4983.3 metre-frames, 5 worse, 18 better.

THE SETTLE on (settle_on.txt): 20 worse, 31 better; the 15 more worse frames are all mask-0 native entries in soaks 14,
19, 21, 24, 25, 27, 30 and 31 (up to +0.050 m, soak 30 16:38:33.635); soak 14's float 0.271 -> 0.375 m.

### What only the game can show

- Whether the clamber now reads as the body climbing: the shown eye follows the head with no float, and Stable no
  longer smooths the head's bob in a climb or the 600 ms after it (the stand-up's 0.19 m drop is now seen).
- Backpacks: the drift after the return is as in main. With settle_on.txt: whether the return looks better held and
  eased once than drifting, and how it looks with the arms drawn at a rig up to 0.48 m from the shown eye for up to
  350 ms.
- The clamber-low / clamber-high matrix phases have not been run (they need the body facing a ledge), nor in Bodycam:
  the user's log has no Bodycam clamber.
- Whether the direction snaps at the head-camera hand-off (now logged as `turn=`), and whether the helmet is seen in
  the 200 to 240 ms head hiding lets go at a backpack's attach (now timed on the Head line). Both unproven.

## Round 30: the head camera's eye through a whip of the body root

feel.53's Bodycam soak (`~/.cache/tfp-soak-36.modlog`, action 12, "w + dive + swap") has the soak's largest frame of
the eye's own, 0.682 m, in the plain head camera (kind 4, `phase=waiting` for 15 s after the gun left the hands, no
veil, nothing carried by the continuity). It is class W of round 11, now with `view=` to see it by.

### What the rows say (07:03:00.972 to 07:03:01.206)

- The body root's heading (its right axis) goes 17, 20, 54, 98, 84, 73, 64 degrees, a frame each: 34 and 43 degrees in
  two frames, then 13, 11, 9 back. The view's heading stays at 103.0 to 103.8 degrees.
- The head, as the head camera's own smoothing and the damping leave it, holds its place against the root:
  (-0.01, 0.68, 0.39) to (-0.03, 0.67, 0.41) m in the root's axes. So it swings round the root with the heading, 0.79 m
  out: the eye steps 0.075, 0.427, 0.541, 0.152, 0.157, 0.122 m. The judge reads 0.381, 0.329 and 0.682 m (0.138 at
  .206).
- `lock_damp_eye` low-passes the head in the root's frame, where it does not move, so the damping (and its 0.10 m lag
  limit in Bodycam) lets the whole arc through.

### Tried and dropped: the whip (`tfp_eye_whip_step`, commits 2b68644 and 7e98994, reverted)

Round 30 carried the part of the eye's move that was the root's turn alone (the root turning at 9 rad/s or more and
swinging the head at 5 m/s or more under a view held within 1.5 rad/s, the head riding the root) and let it out from
rest to rest over at least 250 ms, up to 1.0 m carried. On the logged eyes of the b70333e build it took soak 36's three
frames to 0.066, 0.020 and 0.038 m. The review replayed it through main's own continuity (`replay.py` with the whip's
carry added to the wanted eye, judged with `matrix.measure`), and it does not hold:

- **It fights the continuity's cut.** Soak 27, 12:52:57.770: the body stands in a kind-4 wait with mask 0, the root
  flips about 200 degrees in one frame under a view held pitched down 0.78, and the head rides the root. Main's
  continuity takes the cut there (0.473 m carried). With the whip the continuity sees no cut while the whip carries
  0.47 m sideways: 12:52:57.804 goes 0.071 to 0.146 m and .838 0.030 to 0.102 m, both the eye's own and over 0.06.
  (The engineer's 0.084 to 0.001 m at that frame was the old build's logged eyes, not main's continuity.)
- **It glides after the move.** Soak 36, 07:03:01.206 to .507: the root ends 43 degrees from where it started, so the
  let-out carries 0.48 m when the whip ends, and the eye slides 0.48 m sideways over 10 frames (0.045 to 0.078 m a
  frame, up to about 2.3 m/s) with the body and the view still. On main the eye is at rest there (0.031 to 0.001 m).
  The judge reads it as small (0.025 at most) because it measures changes of step, not a slide.
- **It carries too far.** During the whip the eye is up to 0.84 m off the head.

So the whip is out, and soak 36's 0.381, 0.329 and 0.682 m frames are main's again.

### What a future whip must satisfy

- **Never fight the continuity's cut.** No whip where the continuity takes (or would take) a cut: replay with the
  continuity re-run, never on logged eyes. A root turning more than about 1.5 rad in one frame, or a head at rest
  before the turn, is the cut's, not the whip's.
- **Never carry more than about 0.25 m.** What is held off the head's arc is capped there; past it the arc shows.
- **Catch up during the move, not after.** The held part is let out while the root is still turning; once the body
  and the view are still, the eye is on the head within a frame or two, with no slide under a still view.
- **Proof.** `~/.cache/tfp-verify41-camera/probe_whip.py` on soaks 27 and 36 (and 8 to 36 for no frame worse by more
  than 5 mm), with the judge extended to count a slide (steps over 0.03 m a frame with the body and view still).

### What only the game can show

- Whether such a flick happens with the view on the native camera too (soak 36's was in the 15 s head-camera wait after
  a stratagem or grenade, which round 29's sceptic left open).

## Round 39: the reload's step (class C, open item 6 of round 13)

Written 2026-11-25 (branch `round39-reload-eye`), from the user's report on 0.6.0-feel.56: "on some weapons, the
weapon moves forward and then jerks back on reloads", the screencast of 13:46:55 local time and the log of session
597931bd.

**What it is.** The game's, not the placement's. While request+0x8d is set, the kind-6 evaluator blends the rig's
whole seating vector v (rig eye, socket term, optic depth D) to a constant vector C of its data as request+0x8f
changes, over the weight at +0x88 (game+0x1287af6..0x1287b71), holds it at C while +0x8f stays set
(0x1287ba2..0x1287bb4), and adds C a second time (0x1287bbf..0x1287beb). The eye hangs on the root, so it goes
v - C back along the view in about 75 ms and forward again at the end: 0.233 m in the user's reload of 18:47:03
(lines 6985-7100 of the log, kept as `tests/reference/reload/feel56-L6985-7100.log`), every one of the 8 reloads of the
session 0.21 to 0.26 m. The drawn gun is the body's and stays, so on screen it goes forward and jerks back. The
screencast's tan rifle with a scope is that weapon: its reload is at 8.6 s of it, 18:47:03.6 UTC, the AR-23 Liberator
of the log (`request_weapon=472`).

**What is done.** `src/reload_hold.h`: the rig's own forward value of the last frame with none of C in it (with what
the held depth added there) is put back in the share r of C, r (held - C), on node 5 and the root, the held depth's
pair; the eye then stands at (1-r) v + r held + C, never at C. Weighted by the hip share: full aim keeps the game's own
reload, which takes the eye off the sight on purpose (the drawn gun there is the game's aim pose). C is read from the
evaluator's code: 460 bytes checked, the nine instructions that name it must name the same three floats, which are read
from the game's memory (the file image has zeros there: a data section the game fills). Logged once a reload:
"Reload: eye held through the reload (would have slid X m)", or why it was not.

**Tests.** `tests/run-reload-hold.sh` (the rule; made-up reloads at four frame times through a model of the evaluator:
the Liberator, a vector 0.08 m longer with a C that is not zero, a reload cancelled half way both ways the game could
turn its blend, a weapon swapped in the reload, the hip share eased in it, the held depth's own term; and a replay of
the user's window: the eye's offset from the root along the level view 0.233 to 0.235 m held, 0.001 to 0.234 m as the
game had it). `tests/run-wire-pose.sh` (the real helper on fake game memory: held to 2e-6 m at the hip at 9, 16 and 33
ms frames, the game's own in full aim, main's slide where the evaluator is not the pinned one; frames without a reload
the same bits with and without it). `tests/test_harness_reload.py`: the matrix's reload phases now fail on the user's
window as written (slide 0.233 m) and pass on its replay.

### What only the game can show

1. That C read in the game is what the log implies (the eye in the reload sits about on the root: C near 0), and the
   "Reload:" line at every reload.
2. The eye still at a hip reload, and the gun with it, on the Liberator and on a weapon with another optic depth.
3. A reload begun or ended in full aim, and an aim begun in a reload: the game's own pull off the sight, eased in.
4. The 2 cm rise of the eye at the Liberator's reload (C's upward part) is left as the game has it.
5. A reload right after firing: the vector held is the last frame's before the reload, recoil and all.

## Round 40: the reload's edges the game scales

Written 2026-11-25 (branch `round40-reload-edges`), from the feel.58 harness run (HellForge 0.5, Stable style): the
matrix's "reload" phase failed round 39's summed-slide judge, "the eye slid 0.185 m along the view with the root still
(to 23:05:34.321)", with jumps of 0.145 to 0.206 m at 23:05:31.78-31.92 (the reload's start) and 23:05:34.05-34.15 (its
end). The mod's own line said why: "Reload: eye held through the reload (would have slid 0.202 m), but not in 5 of its
70 frames: the game scaled the rig by main row +0x11ac" (and 6 of 71 at 23:08:48, 6 of 40 at 23:05:56). The window is
kept as `tests/reference/reload/feel58-L4150-4266.log`.

**What it is.** The evaluator (`~/.cache/tfp-round9/eval.txt`, game+0x1287aa4..0x1287b9b) steps the weight at +0x88 by
dt / 0.075 s (the divisor at 0x23c6718 is 0.075) and, in every frame it does so (the weight under 1 at the frame's
start) with the avatar's bit set ([rsp+0x44]) and the byte after it clear ([rsp+0x45], 0x1287b81), multiplies the
blended vector v' (xmm7, xmm15, xmm8) by the float at [rsi+r13+0x53ea5c], the avatar's main row +0x11ac, before C is
added the second time. So request+0x4c = s v' + C in exactly the edge frames. The "Gate:" lines of those seconds read
+0x11ac at 0.0034 to 0.2895 and 0.0000 to 0.3103: the eye went most of the way onto the root for two or three frames
and back. Round 39 refused those frames (TFP_RELOAD_SCALED), so the slide it took away from the reload's middle was
left at its edges.

**What is done.** `src/reload_hold.h`, `tfp_reload_scaled`: a frame the game scales is held too, in the hip share, two
ways:

- in the scaled space, where s is read (main row +0x11ac, one guarded read in such a frame only, from the pose helper)
  and is at least 0.02: v' = (request+0x4c - C) / s is the frame's own unscaled vector, and the eye goes where it would
  stand unscaled with the hold, (1-r) v + r held + C. A weapon swapped in the reload still eases in over the blend
  back. The vector so worked out must be within (1-r) 0.3 m of what the hold expects of it (only that share of it is
  the frame's own), else the read s is not trusted;
- by the eye's offset otherwise (s not read, under 0.02, or not trusted; the game's s is often 0, and then
  request+0x4c is C and says nothing of v): the eye is kept at held + C, the rig's own vector of the last frame
  without C. At the start that is the frame before; at the end it is the vector from before the reload, so a weapon
  swapped in the reload steps by the difference at the first frame after the blend (and not more).

The held depth's own term goes into such a frame as it would unscaled (tfp_steady_carry's, by the share): the held
depth itself still passes it. What goes out is the same pair as every other frame (node 5 forward, the root back);
no state of the game is written that the steady path did not write already. [rsp+0x45] set now counts as not scaled,
in the held depth too (`tfp_steady_gain`), as the evaluator has it. Full aim is the game's (share 0): its scaling
and reload as before. A frame the game does not scale is the same as round 39's to the bit. The "Reload:" line adds
"; N frames the game scaled by main row +0x11ac held, M of them by the eye's offset" where there were any, and its
"would have slid" counts the scaled frames too.

**Tests.** `tests/run-reload-hold.sh`: the share in scaled frames (r still given; [rsp+0x45] skips the scaling; the
held depth's gain agrees on 20000 random frames); made-up reloads with both edges scaled at s 0, 0.0034, 0.02, 0.1,
0.2895, 0.5, 1 and 1.25, read and not read, at 8, 16.7, 33.3 and 50 ms frames, the Liberator and a longer vector with a
C that is not 0: held to 2e-6 m at the hip, the game's own in full aim, every edge frame counted (by the offset where s
is not read or under 0.02); a weapon swapped in the reload (eased with s read; one step of the difference with s 0 or
not read); a read s that is not the game's (0.02 where the game's is 0.2895: refused, held by the offset; 0.5: used,
the eye 0.135 to 0.233 m, off by what the two disagree); the held depth's own term through scaled edges; what cannot
be held (a lease begun in a reload with s not read, a value that is no number) and the line; 5000 frames with no
reload, any bit, byte and scale: nothing added. And the replay of the feel.58 window (`--edges`): the round 39 hold's
settled frames taken as written, C 0 (the settled reload's argument is 0.0000 m), V 0.2024 m from the Reload: line, the
root's place along the view taken between the neighbours of each edge (it moved 0.006 m: the harness looks down), s the
second's largest +0x11ac and r solved from each scaled frame's eye; the five scaled frames held at the rest within the
game's own motion after the reload (largest step 0.0129 m, the game's own), with s read and not read.
`tests/test_harness_reload.py`: the window as written fails the matrix judge (slide 0.185 m, jump 0.206 m), and with its
edges held passes (slide 0.025 m, the game's own motion after the reload; jump 0.009 m; only the five scaled rows
changed). `tests/run-wire-pose.sh`: the real helper with the avatar's bit set through the reload, s 0.2895 (read), s 0
(offset) and [rsp+0x45] set, at 9, 16 and 33 ms frames: held to 2e-6 m at the hip, the line as above, the game's own in
full aim; the calm frames the same bits as without the bit; the weight is now fed to the helper as the game has it,
before its step while the lens is read and after it at the writes.

The replay cannot tell s and r apart: the log has one number per frame (the eye) for two unknowns, and the 75 ms ramp
of 33 ms frames with the Gate: line's s does not reproduce the logged eye (its third frame would be at r = 1, the eye on
the root, where the log has it 0.03 m off). So the reconstruction takes s and solves r; the result does not depend on
the split, since in both ways of holding a frame the rig's own vector is what it was before the reload.

### What only the game can show

1. That the "Reload:" lines of a hip reload say every frame was held, with "N frames the game scaled by main row
   +0x11ac held", and the matrix's reload phase passes (no slide at 23:05:31-like edges).
2. How often s is under 0.02 at the edges (then "M of them by the eye's offset"), and that the read s is the game's:
   the line counts the frames held by the offset, so a run of offsets where s was read says it was not trusted.
3. A weapon swapped during a reload whose edges are scaled with s 0: the one step at its end.
4. The other two reasons a scaled frame could be the game's and not this model's: a write of main row +0x11ac between
   the evaluator's read (game+0x1287b88) and the helper's, on another thread; and [rsp+0x45] meaning something else
   in another state (the avatar dead, in a vehicle).

## Round 49: the direction at a change of camera, the orphan's eye, the veil's dropped move

From the round 48 diagnosis of the matrix and the two soaks of 2026-11-27 (feel.59 with rounds 40 and 43; soak 60
Stable, soak 62 Bodycam). Reference rows: `tests/reference/turn`.

### The judge (changed)

`tools/harness/matrix.py` read the eye only. Two judges are added, both on the Trace rows.

- **The turn** (`turn_snaps`): the angle between the directions two consecutive frames were shown with (`turn=`). A
  frame whose camera kind differs from the frame before and that turns more than 10 degrees (`TURN_DEG`) fails the
  phase, unless the phase's own script moved the mouse. Soak 60: 29.0 (6 to 4), 39.5 (4 to 6), 28.6, 28.7, 28.6, 40.7,
  13.7 and 14.5. Soak 62: 10.2, 72.7 and 26.4. None was seen before.
- **The veil's bound** (`veil_faults`): any frame the veil moved was "the veil's" and not counted. Now the opening
  frame's move is printed and capped at 0.40 m (`VEIL_OPEN_M`: the most the veil is built to move), and after it the
  move may change by 0.05 m a frame (`VEIL_STEP_M`), or by the steepest frame of its own let-out where that is more
  (1.5 times the veil's largest move over 300 ms: the LAS-5 Scythe's 0.32 m is let out at 0.053 m a frame at 30 frames
  a second, which is the let-out and no flick). A veil that falls to nothing in one frame fails ("step"), and so does
  one the native view cuts ("cut"). Soak 60: 0.248 then 0 (19:38:37.415), a cut of 0.087 (19:38:42.705), a growth of
  0.076 (19:34:57.250). Soak 62: 0.115 and a cut of 0.081 (#13 melee, which had passed), 0.065 (19:45:10.494).
  The veil's frames stay out of the step judge.

### 1. THE CARRY (`src/camera_turn.h`, `lock_rotation`)

At a change between the native view (kind 6) and the ordinary camera (kind 4) the game's direction can be 26 to 73
degrees off the one shown the frame before, with no mouse input, and it stays there: after the matrix's dive-swap the
view stayed 22 degrees left and 30 up for the rest of the run. `lock_rotation` showed the game's rotation as given.

**The cause is not known.** The diagnosis's first reading was the third-person camera's parallax (the game keeping
the aimed-at point while its camera moves right of and above the head): that fits the always-left drift of 0.3 to 1.9
degrees on foot and the large turns near geometry, and it does not fit 72.7 degrees prone on open ground, where the
game's direction lands 80 degrees off the body's heading. So this round does not correct the aim. It takes the cut
out of the picture, and writes what a cause can be read from.

- The difference between the direction last shown and the game's new one is carried, as a rotation in the view's own
  frame, and eased out from rest to rest: 200 degrees a second at the steepest (`TFP_TURN_RATE_DEG_S`), 120 ms at
  least. 29 degrees take 218 ms, 73 take 548.
- The native frame's direction is the rig eye's axes times the game's rotation argument, the product `turn=` is
  written from. Not `lock_view` (the camera node's world matrix less the kick): in orphaned frames that was 36 to 117
  degrees off the frames either side.
- Under 0.5 degrees nothing is carried and the rotation handed on is main's, bit for bit. Over 120 is another view.
- The carry sits on top of each frame's own rotation, so the mouse and recoil go through whole during the ease.
- A second change while a carry is under way starts from what is shown then.
- **The player's own turn is not part of the difference.** Out of the native view both calls usually come in one game
  frame (0 to 1 ms apart), but the second check found 15 of about 660 logged 6 → 4 changes 5 to 34 ms apart, three a
  whole 33.6 ms frame (session 20261125-045337 L2523, L14177, L19521), where the first build still froze a pan; the
  advance is now taken in both directions, and scales with the time since the last frame, so a 0-1 ms change moves
  by almost nothing (0.02 degrees at most on every logged change). Into it the frame before is a whole frame earlier (32 to 35 ms), so the
  game's new direction is off the one last shown by one frame of mouse turn as well. The first build carried that:
  any pan over 30 degrees a second at 60 frames a second stood still for the frame of the change and caught up after
  (100 degrees a second at 16.7 ms: 1.67, 0.00, 1.76, 1.90, 1.98, 2.02 degrees a frame, where main turns 1.67 in each;
  found by the round's check). Now, at a change either way, the direction last shown is first advanced by
  the turn the game's own direction made over the ordinary camera's last frame (about the world's axes, in proportion
  to the time since, four frames at most; a second call within 4 ms is the same frame), the difference is taken from
  there and the 0.5 degrees apply to what is left. A pan through agreeing cameras carries nothing and is main's bit
  for bit at 30 to 600 degrees a second (`tests/camera_turn_test.c`, `tests/camera_turn_helper_test.cpp` 8); with the
  cameras 29 degrees apart the frame of the change is shown where the pan would have taken the last one and the 29
  degrees ease out under the pan (helper 9).
  **What cannot be told apart** is a turn that changes speed in that very frame: the change of speed times the frame
  is left over, and is carried where it is over 0.5 degrees. A pan that stops dead in that frame leaves one frame of
  itself (as much as the first build carried in every pan), shown as one more frame of the pan and eased back. A
  mouse that is uneven by a tenth at 300 degrees a second leaves 0.5 to 1 degree, eased out in 120 ms.
- Nothing is carried in a frame of full aim: the sights stay on the eye, as the damping and the continuity leave them.
  A carry under way when full aim begins ends there in one frame (at most what main turned at the change itself).
- **Cost.** During the ease the picture points off the game's aim by what is still carried (`turn_carry=` on the `Turn:` line);
  a shot in that time lands where the game aims, not at the centre of the picture. And the turn itself remains.
- **Left as it is.** The head camera's eye is still built 0.18 m along the game's own level direction, so at the
  change it stands up to 0.09 m (29 degrees) to 0.21 m (73) off the direction shown; the continuity takes that up as
  the change of camera it is. The veil also pushes along the game's direction.

**The probe** (the log only). A `Turn:` line straight after the Trace row of every frame something is carried in,
with that row's `t=`, `tick=` and `kind=` and `turn_carry=`. On the frame a carry begins it also has `turn_edge=`
(degrees), `game_turn=` (the game's own direction, what `turn=` would have been), `game_cam=` (where the game put its
ordinary camera: the kind 4 position argument, of this frame at a leave, of the last ordinary frame at an entry) and
`heading=` (the body root's forward as a compass angle). With the eye and the root on the row before it these say
whether the game's camera, the eye and one point in the world are in line (parallax) or not.

**Not on the Trace row, and why.** The first build wrote these on the row itself, and `hold=` and `dive=1` (below)
after them. A line of the log holds 699 characters and cuts the rest without a word; the edge row of a dive + swap
came to 701 (soak 60 L6779) and 706 (soak 62 L1993), so `dive=1` and part of `hold=` were lost on the very row they
were added for (found by the round's check). The row has no room to give: the longest of the six last sessions is 603
characters before any of this round's fields, and the same shape with a lease at 1 km from the origin is 634. So the
row is main's, character for character, and the round's fields are on `Turn:` and `Held:` lines (`src/trace_row.h`).
`tests/trace_row_test.c` holds a session's widest row under 640 and the widest row there can be (every mark at once,
10 km out: 689) under the line.

### 3. The orphan's eye (`orphan_head`)

An orphaned native frame (the game keeps its first-person request with the gun off the rig) is shown with the head
camera's eye, 0.18 m in front of the head along the level view. The level view was taken from `lock_view`, which in
those frames is not the view: 117 degrees off in soak 62 #13, so the eye stood 0.10 m behind the head node, the first
head-camera frame wanted a point 0.307 m away (taken as a jump, 0.312 carried) and the veil saw the head in front of
the eye and pushed (0.196, 0.081 m, cut by the native view). All six orphan runs of the two soaks were off (36, 90,
117 degrees). Now the direction is THE DIRECTION of the frame (the rig eye's axes times the argument), and the rows
carry `turn=`. It rests on the rig eye's axes being true in orphaned frames; they are on the native rows either side.

### 5. The veil's dropped move

A veiled frame wrote its own move over `veil_out_move`, also when it moved nothing or less than the frame before.

- Soak 60, 19:38:37.383: the first veiled frame moved the eye 0.248 m and the second nothing ("too far to move": the
  view it works from had pitched 13.7 degrees). The move was dropped whole in one frame, the body still.
- Soak 62, 19:45:10.494: 0.120 m, then 0.055 with the head below the view: 0.065 m dropped in one frame.

Now a veiled frame whose own move is less than what is left of the move kept (its let-out, counted from its frame)
keeps that move and its time and shows what is left, as a frame after the veil does. What the eye itself has gained on
the head since the kept frame is taken off first: a held eye being let go under the veil needs less of the move, and
there the veil's own move stands, as before. Not covered: a move the native view cuts (soak 60, 19:38:42.705); the
let-out runs in head-camera frames only.

### 6. In a dive: the log, and Stable's damping

A dive is "on foot" to the layer `lock_off_foot` reads, so the Stable style's eye damping ran through it. With the
continuity's carry on top, the eye stood 0.36 to 0.38 m above the rig eye when the native view came back and floated
down after the landing (0.355 m in soak 60's dive + swap on open ground; 0.403 m in the matrix's, checked by an
obstacle).

- **On.** The binder says each tick whether the body is in a dive (`tfp_camera_set_dive`, from `TFP_ACT_DIVE`). While
  it is, in the Stable style, the head camera's eye is not damped and a lag carried is let go on 40 ms, as in a
  clamber. Bodycam is as before.
- **The evidence** (`tests/test_harness_turn.py` Dive: the logged rows with the damping taken off the dive's
  head-camera frames, through this tree's continuity). Open ground: the float 0.355 m to 0.142 (limit 0.26). It is not
  all gain: the two head-camera frames over the step limit go (0.065 and 0.054 m to 0.035 and 0.030) and the second
  native frame of the entry comes in their place, larger (0.043 to 0.083 m). Against the obstacle: 0.403 to 0.335, still
  a float (a real 0.58 m between the two poses; it closes only with eye memory kept per posture). Bodycam, replayed
  the same way, gained nothing that matters (0.106 to 0.051 m, never a float) and its largest step grew (0.063 to
  0.082), which is why Bodycam is left alone.
- **Kept, as the owner decided, with its price.** The rule takes the float from 0.355 m to 0.144 m (the check's own
  replay; 0.142 here) and puts one native frame at 0.083 m where it was 0.043: over the judge's 0.06 m step limit,
  where main's worst frame in the same window was 0.065. One frame over the limit either way; the float is worth it.
  The replay is an approximation (the logged damping subtracted, not the game). To go back: the dive rule in
  `lock_damp_eye`; the log lines stay.
- **The log.** A `Held:` line straight after the Trace row it belongs to (with that row's `t=`, `tick=`, `kind=`):
  `hold=` for a head-camera row whose eye a swap holds, the held difference in the root's frame; `dive=1` for the rows
  of a dive.
- **Not built: no glide to the incoming weapon's eye in a dive, and round 44's push let go in a dive.** Both rest on
  inference. That the glide (begun one frame after the weapon's identity changes, to an eye remembered standing) makes
  the jump the continuity then carries is read from timing and size alone; the held delta was never logged, and no
  replay can stand in for it. Round 44's push in a dive has not been run in the game at all. `hold=` and `dive=1` now
  say both in one dive + swap: the delta's course across the frame the identity changes, and `clear=` beside it.

### The phases (changed)

- "dive" and "dive-back": the body is stood up first (`dive.stand_up`, before the phase's stretch of the log), and
  the phase fails where its stretch has no `Motion: action=dive`. The feel.59 matrix's "dive-back" never dived: "dive"
  landed prone and the dive key stood the body up.
- New: "prone-swap", "aim-swap", "stand-up-supine", "stand-up-prone-head". Each fails where its stretch does not show
  what it is about (`NEEDS`: prone, a dive, full aim, a head-camera frame). The scripts are written from the soak's
  own inputs and have not been run in the game. The log does not tell lying on the back from lying prone.

### What only the game can show

1. That the picture no longer cuts at a dive + swap and at the primary coming back prone, in both styles, and what
   the 220 to 550 ms of turning look like while the body lands.
2. The probe's rows: whether `game_cam`, the eye and a point along `game_turn` line up.
3. Whether the aim being off the picture's centre during the ease is felt when firing straight out of a swap.
4. The orphan's eye in a melee and a stim from prone: no `veil=` on the leave after an `Orphan:` line.
5. A swap from prone under the veil's bound.
6. A dive + swap in Stable on open ground: the float gone, and what the entry's second frame does (0.083 m in the
   replay); and the `hold=` rows of that dive, for the glide.
7. The four new phases' scripts: that each plays what it is named for.

## Round 55: THE CATCH (the head camera's eye where the damping snaps)

Branch `round55d-eye-follower-dive-hold` (55d, then 55e's rules from the soak regressions). `src/camera_damp.h`
`tfp_eye_catch_step_guarded`, wired in `src/camera_helper.c` (`lock_damp_eye`, `lock_catch_eye`, `smooth_present`) and
run again by `tools/harness/replay_filter.c` "event". The eye damping runs as on main; where its own step would change
by more than 0.10 m in a frame (a get-up from lying on the back, a dive in the head camera) the catch has the eye: it
follows the head itself, its step in the world changing by at most `min(60 dt^2 x knee, 0.058 m)` and never held back
from the root's own change of step, and hands back to the damping from rest to rest.

### The rules (55e)

- Engage over 0.10 m of the damping's step change (55d: 0.06; the 0.06 to 0.09 m engages took nothing out).
- Not where jumps are looked for, nor while the continuity carries a correction (`may = !(detect || smooth.active)`).
- Not where the damping's lag was at 95 % of its limit or more the frame before (THE FULL DAMPING).
- No hand-back to a damping step that would be pulled along at its limit.
- The bound is on the eye's step in the world; the root's own change passes (a 6 m/s launch at 60 fps).
- THE FLOAT GUARD: the damping alone is run beside the catch (`lock_eye_alone`); where the eye's least offset over
  300 ms is 0.025 m over it, the step may change by as much as the damping alone's, less 4 mm.
- THE CUT's frame is the damping's whatever the catch had; a Stable dive holds the catch on (no hand-back).
- Added in review: damping again inside the let-go of a lag the catch carried over the limit (back on foot within
  it) brings that lag down at `TFP_EYE_DAMP_LIMIT_M_S`, as a lowered limit does; the clamp put 0.31 m to 0.10 m in one
  frame (0.20 m of step change). No soak frame reaches it: all 49 soak replays are identical to b1a0909's.

### The evidence (check of b1a0909 against main a57f916, all 49 `~/.cache/tfp-soak-*.modlog`)

| Window | Step change, main -> branch (beyond the root) | Float, main -> branch |
|---|---|---|
| A126 | 0.240 -> 0.058 | 0.208 -> 0.004 |
| A208 | 0.260 -> 0.058 | 0.200 -> 0.006 |
| C231 | 0.309 -> 0.058 | 0.100 -> 0.012 |
| C45 / C95 / C114 | -> 0.058 each | -> 0.002 / 0.007 / 0.005 |
| C8 | 0.151 -> 0.100 (0.058; main's own landing frame) | 0.033 -> 0.010 |
| C51 | 0.279 -> 0.101 (0.052; the root's own step) | 0.100 -> 0.059 |
| C117 | 0.177 -> 0.060 (0.052) | 0.033 -> 0.031 |
| A228 | 0.199 -> 0.066 (0.052) | 0.250 -> 0.024 |

Over the soaks: frames with a step change of 0.06 m or more 3,252 -> 3,042; 271 frames better by over 5 mm, 461 worse
by over 5 mm, 9 of those at 0.06 m or more and every one of them the root's own step (-0.008 to +0.002 m beyond it:
38 10:16:04.197; 52-C 23:35:26.850, 23:37:01.064; 67-A 11:24:51.599; 68-C 11:27:50.722, 11:28:09.017, 11:28:18.432,
11:29:13.619, 11:31:23.791); 0 frames worse beyond the root. Float episodes over 0.26 m: 94 -> 94, none new over
FLOAT_M.

### Accepted exceptions (the owner's ruling, 2026-11-28)

The brief's end state was no float frame worse than main by more than 0.03 m. Two remain, and are accepted as named
exceptions for the size of the improvement above (the get-ups' 0.24 to 0.31 m to 0.058 m, the floats down, the big
steps 3,252 -> 3,042, no frame worse beyond the root):

1. **Soak 30, 16:25:53.730: 0.005 -> 0.049 m (0.044 over main).** A native-view frame (kind 6), across a 167 ms gap
   between trace windows. The catch held the eye 0.38 m from main's at 16:25:53.564 and carried it into the native
   view; the eye entered it 0.153 m from main's at .597. The log has no rows for those 167 ms.
2. **Soak 52-C, 23:36:22.036: 0.027 -> 0.067 m (0.040 over main; 0.010 over the allowance).** A Bodycam dive: the
   catch's 0.058 m bound leaves the eye 0.27 m from main's for about 100 ms.

### Tests

`tests/camera_catch_helper_test.cpp` (`tests/run-camera-catch-helper.sh`) runs the catch through the helper on the
fake game memory, and the same scenes, logged with the catch off, through `replay_filter.c` "event": the replay's eye
is the helper's within 0.2 mm in every frame (so the soak numbers above rest on code a test ties to the helper).
`tests/camera_damp_test.c` adds the knee's pace, the guard's 4 mm and the let-go resumption. Every rule is killed by
at least one test when removed (the mutation table is in the commit); the one survivor, `lock_eye_alone` not reset in
another frame, is equivalent (it is set from the damping in every damped frame before the catch can have the eye).

### What only the game can show

1. That the get-ups and head-camera dives no longer snap, in both styles.
2. Soak 30 16:25:53 and 52-C 23:36:22 above: whether either is seen as a float.

## Round 61: a root that snaps by itself under a dive, and the dive + swap's float

Branch `round61-root-jump`, from main 2e06e40 (0.6.0-feel.64 with round 60). From the harness soaks of 2026-11-28:
Stable `~/.cache/tfp-soak-69-A.modlog` (with the matrix, `~/.cache/tfp-feel64/matrix.out`) and
`~/.cache/tfp-soak-71-A.modlog` (`~/.cache/tfp-feel64b/soak-A-stable.out`), Bodycam `~/.cache/tfp-soak-72-C.modlog`
(`~/.cache/tfp-feel64b/soak-bodycam.out`). Nothing was run in the game.

### A. Bodycam #8 dive-swap, 23:41:33.554: "jump 0.930 m (body 0.763)" (fixed)

**What the rows say.** A dive down a slope, Bodycam with the camera damping on, the head camera (kind 4, nothing looked
for). Head and root go on together at about 6.5 m/s, the root 0.35 m under the eye. In one frame (tick 583997746.860)
the root drops 1.005 m (z 10.517 -> 9.512, 31 m/s) and stays there: from that frame on it is 1.0 m under the eye, as it
goes on at its old speed (0.229, 0.233, 0.233 m a frame). The head does not: its z step is -0.163 m against -0.124 the
frame before (from `head_shown`), its step in the world 0.29 m against 0.22 m. **The root moved alone; the body did
not.** (One second later, 23:41:34.555, is a different thing: root and head go up 0.76 m together, the root then stands
still and the head comes back down over 230 ms. That is the game moving the whole body, see "What is left".)

**Why the eye went with it.** Two things, in this order.

1. THE CUT (`tfp_continuity_cut_at`) took the frame for a pose cut: the head 0.69 m further from the root, from a head at
   rest against the root, and moving 0.29 m in the world, over the 0.25 m bound. That last test was meant to keep the
   root alone out ("the head still in the world"), but it counted the head's world move from rest, and a diving head
   goes 0.22 m a frame. Taken as a cut, the step was taken up whole against the root (`taken=cut`, 0.689 m carried) and
   the eye kept its place against a root that had fallen 1.0 m: 1.037 m shown in one frame, then eased back over 400 ms.
   The judge's "taken root" is the next frame, where the root's re-seat reading took over with 0.675 m still carried.
2. The eye damping low-passes the head against the root, so to it the head jumped 0.86 m up: its lag went from nothing
   to its 0.10 m limit in that frame (`damp=(... -0.10000)`), and the wanted eye itself moved 0.400 m for the head's
   0.29 m. With the cut fixed alone this is what is left: 0.17 m of step change (the helper test below).

**What changed.**

- THE CUT counts the head's move in the world from rest and from the head's own course there (`head_course`, its speed
  in the world over the frame before; a cut's frame keeps the course from before it, so a cut in two frames is still two
  cuts, and a cut's frame with no course before it leaves the course unknown). The head is still in the world, and the
  frame no cut, where EITHER of the two moves is under the bound; a cut moves the head over the bound both from rest and
  off its course. Out of an emote the head stands in the world, so every cut seen is as far off its course as from rest:
  the ten logged cuts (`tests/reference/soak-30-cut.h`) are cuts as before, to the same figures.
- THE ROOT ALONE in the damping (`src/camera_damp.h` `tfp_root_alone_step`, `tfp_eye_damp_reseat`; `lock_damp_eye`).
  The root's course and the head's (their speeds in the world over the last frame) are kept; a frame in which the root
  is off its course by 0.15 m or more (`TFP_EYE_DAMP_ROOT_ALONE_M`, the catch's own root-alone figure) while the head is
  off its own by under half as much, and the root's move is more than two of its course's own steps
  (`TFP_EYE_DAMP_ROOT_ALONE_COURSES`), moves the damping's point with the root's jump, so the lag is what it was; the
  root's course is then not known and is measured again over the next frame, in which nothing is asked. A stop, a turn
  or a reversal is off the course by at most two of its steps; 72-C's snap was off it by 0.865 m in a frame in which the
  course went 0.219 m (3.9 steps). A body moved whole is not this (23:41:34.555:
  the head with the root), nor is anything else: every other frame is damped as before, to the bit. `replay_filter.c`
  runs the same rule (the run parts from the log at such a row).

**The replay** (`tools/harness/replay.py ~/.cache/tfp-soak-72-C.modlog --logged 2e06e40 --event`, 23:41:33.4 to 34.5,
step change as a vector):

| | 23:41:33.554 | 23:41:33.588 | the eye's step at the snap | float (300 ms) |
|---|---|---|---|---|
| main 2e06e40 (the log) | 0.871 | 0.930 | 1.037 m | 0.161 m |
| this branch | 0.027 | 0.031 | 0.245 m (the frame before 0.219) | 0.030 m |

The landing 400 ms later (23:41:33.955 and .988, the root's own change 0.070 and 0.183 m) moves by +0.006 and +0.012 m
(0.096 -> 0.102, 0.164 -> 0.176): the damping comes to the landing without the 0.10 m lag it had carried there.

**Over all 53 soak logs** (`~/.cache/tfp-soak-*.modlog`, each replayed with `--event` through main's headers and this
tree's, frame for frame): frames with a step change of 0.06 m or more 3,238 -> 3,231; 17 frames better by over 5 mm,
18 worse by over 5 mm, two of them at 0.06 m or more (the landing above, both the root's own); float frames over 0.26 m
310 -> 310, two frames' float worse by over 0.03 m (72-C 23:41:35.491 and .524: 0.000 -> 0.034 m). THE CUT decides
otherwise in two frames of all the logs (40 -> 38 rows taken as cuts): this one, and Bodycam 52-C 23:36:03.340, a dive's
launch (the head dropping into the dive, 0.18 m off its course, the root gathering way), which main took up as a cut
carrying 0.22 m and which is now followed as the head's own. 15 of the 18 worse frames are there (23:36:03.340 to
04.374): main's cut eased the launch out at 0.014 to 0.041 m of step change a frame, THE CATCH now has it at its own
bound, 0.058 m a frame (`TFP_EYE_CATCH_STEP_M`, under the soak's 0.06 m), for about ten frames, twice; the float there
0.085 -> 0.038 m and 0.100 -> 0.003 m. The other three are 72-C's landing (above) and 23:41:35.591 (0.007 -> 0.013 m).
Figures re-run after the review fixes below (the same 53 logs, the same driver): to the frame the same, so THE ROOT
ALONE takes one frame in all the logs, 72-C 23:41:33.554, before and after the review.

**Tests.** `tests/camera_continuity_test.c`: the logged rows (`tests/reference/soak-72-root-snap.h`, from
`--emit-head`) through the filter, measured in the world: no cut, the eye's step 1.0372 -> 0.4001 m (the wanted eye's,
the logged damping in it), nothing carried. `tests/camera_damp_test.c`: the same snap made up, the damping's step change
beyond the head's 0.1105 -> 0.0000 m, and a body moved whole damped to the bit as before.
`tests/camera_catch_helper_test.cpp`: the snap through the helper on the fake game memory (Bodycam 300 ms, the smooth eye
and the catch on, 30 frames a second): the drawn eye's step change at most 0.884 m on main, 0.171 m with THE CUT's fix
alone, 0.006 m with both; and `replay_filter.c` "event" is the helper's within 0.06 mm there, so the soak figures above
rest on code a test ties to the helper.

**Review (round 61), three blockers, fixed.** An independent check of the branch blocked the merge on these:

1. *A root that stops was a root alone, and stuck there.* `tfp_root_alone_step` kept the root's old course after a
   firing. A root that really stops a frame before the head (running 6.5 m/s at 30 fps, the root dead still, the head
   easing to a stop over 4 frames) is off its course by its whole step (0.22 m) and the head by under half: taken for
   the root alone, the old course kept, and every later frame of the root standing was off that course again: the rule
   fired 120 times in 150 frames and held the eye 0.10 m (Bodycam) or 0.25 m (Stable) off the head for 3.6 s, where
   main stays within 0.037 m (also at 50 ms 6.5 m/s and 16.7 ms 9 m/s). Fixed: the root alone needs the root more than
   two course steps off (a stop is at most one), and after a firing the course is measured again before anything is
   asked. `tests/camera_damp_test.c`: the stop at 16.7, 33.3 and 50 ms, 6.5 and 9 m/s, both styles: never taken, the
   eye off the head exactly as main has it (Bodycam 0.0641, 0.0411, 0.0264 m; Stable at 9 m/s 0.0716, 0.0423,
   0.0174 m); a snap and then a stop is one firing, the course unknown in the snap's frame and known the frame after.
   `tests/camera_continuity_test.c`: 72-C's logged rows through `tfp_root_alone_step`: one firing, row 6, 0.8657 m.
2. *THE CUT misfired at low frame rates.* Counted off the head's course alone, a head that stops in the world while the
   root runs on was a cut carrying 0.50 to 0.87 m (40 ms 6.5 m/s, 33.3 ms 9 m/s, 50 ms 9 m/s), where main makes none;
   main had the mirror (counted from rest: a root that stops under a head that runs on, 0.50 to 0.87 m at the same
   rates). Fixed by the EITHER rule above. `tests/camera_continuity_test.c`: both, at 8, 16.7, 33.3, 40 and 50 ms,
   6.5 and 9 m/s: no cut, nothing carried (main fails the mirror rows); 72-C no cut; the ten logged cuts the same
   figures as main's to the digit.
3. *A cut's frame with no course before it took its own move as the course*: now it leaves the course unknown. Test: a
   cut in two frames after a head placed one frame without a course is two cuts (it was one: the second frame was on
   the first's "course").

**Check (round 61), one risk, fixed.** A second check of 19260e2 found *a hard start taken for the root alone* at low
frame rates. A standing root has a course of 0, so a root that goes from standing to a run in one frame while the head
eases in over 4 frames is off its course by its whole step, more than two of the course's steps (none), and the head
under half as far: the rule fired once, moved the damping's point by the step, and the worst step change, the frame
after, was bigger than main's (30 fps 9 m/s 0.175 -> 0.283 m, 30 fps 6.5 m/s 0.154 -> 0.204 m, 20 fps 9 m/s
0.10 -> 0.29 m). How far the root is off its course in a frame, over the frame's time, is how much its speed changed;
a start from standing changes it by no more than the body runs (a sprint start is under 10 m/s), a snap by far more (72-C:
0.865 m in 33.4 ms, 26 m/s). So the root alone also needs that over `TFP_EYE_DAMP_ROOT_ALONE_SPEED`, 15 m/s
(`src/camera_damp.h`, beside `TFP_EYE_DAMP_ROOT_ALONE_COURSES`). (Corrected in round 62: this is no bound on a body's own
change of speed, which soak 34 shows at 14.5 to 18.6 m/s in one frame, and the courses hold a turn back only when it
comes out no faster than it went in; see Round 62, D.)
At 144 fps nothing changes (a 9 m/s start is 0.06 m in a frame, under the 0.15 m); the cost is that a snap slower than
15 m/s (under 0.50 m in a 33 ms frame, 0.75 m in 50 ms) is damped as before.
`tests/camera_damp_test.c`: hard starts at 50, 33.3, 16.7 and 6.94 ms a frame, 6.5 and 9 m/s, both styles: never taken,
the eye's worst step change exactly main's (Bodycam 0.1813, 0.2125 m at 50 ms; 0.1541, 0.1749 m at 33.3 ms; 0.1041,
0.1376 m at 16.7 ms; 0.0443, 0.0614 m at 6.94 ms; on the branch before the fix 0.2981, 0.4030, 0.2045, 0.2831 m and
0.1461 m at 16.7 ms 9 m/s, fired once each); the snap made up still taken (0.1105 -> 0.0000 m) and 72-C's logged rows
one firing, row 6, 0.8657 m (`tests/camera_continuity_test.c`); the stop at 0 firings, as main. `replay_filter.c`
"event" now names on stderr each row THE ROOT ALONE takes ("root alone tick T D m", and the count). The 53 logs
replayed again (`replay.py --event`, main's headers against this tree's): THE ROOT ALONE takes one row in all of them,
72-C 23:41:33.554 (0.8651 m), and every figure above is the same to the frame (0.06 m frames 3,238 -> 3,231, 17 better,
18 worse, floats 310 -> 310, cuts 40 -> 38).

### B. The dive + swap's float, 0.24 to 0.29 m (diagnosed; not changed)

Matrix dive-swap (69-A 23:06:32.283, 0.241 m), Stable soak 71-A #18 (23:26:22.251, 0.263 m), #176 (23:35:23.663,
0.236 m), #191 (23:36:10.769, 0.266 m), and the Bodycam soak's #8 (72-C 23:41:42.903, 0.285 m). Every one is a swap
0.1 to 0.2 s into a dive (`dive=1` on every row), and every one is the same course of frames:

1. Native view (kind 6) in the dive, nothing carried. The gun leaves the hands and the head camera has the view for
   about ten frames (31.883 to 32.218 in the matrix; 23:26:21.918 to 22.251).
2. The swap holds the eye where the rig eye was (`hold=` -0.055 -0.575 0.216 and alike: 0.62 to 0.63 m from the head
   camera's own eye). **In a dive the rig eye is 0.33 to 0.41 m behind the head node and 0.24 to 0.33 m under it**
   (`veil_head` on the leave's row: 0.408 -0.268, 0.394 -0.256, 0.381 -0.243, 0.332 -0.328): the held eye is inside the
   helmet. Round 44's floor (`clear=` 0.432 to 0.495 m on the soaks' leave rows) or, in the matrix (`clear=0`), the veil
   (0.39 m) moves it to in front of the head.
3. The continuity takes that up: where the floor moved the wanted eye, as the change of camera itself (`taken=edge`,
   0.432 to 0.494 m carried); where the veil did (after the filter), the eye stands, and the hold's glide (0.63 m is over
   `TFP_EYE_GLIDE_FAR_M`, so retail's 70 ms: 0.17, 0.10, 0.07 m in its first frames) is taken up as three jumps,
   jumps being looked for after the swap (0.202, 0.327, 0.370 m carried).
4. About 330 ms later the native view comes back, the rig eye 0.4 m back again, and that change is taken up too
   (0.340 to 0.475 m carried), then let out over 300 to 400 ms.

So for 600 to 700 ms the eye shown is between two places 0.4 to 0.5 m apart, eased towards one and then the other, and
its least offset from either camera's eye over 300 ms is 0.24 to 0.29 m. Neither the body nor a misread: two eyes that
stand 0.4 to 0.5 m apart in a dive, each where it is built to be, and the eye shown goes from one to the other twice in
a third of a second. Nothing of this round changes it: replayed with `--event`, the five windows' floats are the same
through main's headers and this tree's (0.202, 0.259, 0.226, 0.264 and 0.285 m; the replay of Stable's dive rows runs
the catch again and is off the logs' 0.241, 0.263, 0.236, 0.266 and 0.285 by up to 0.04 m).

**Why not changed.** Each way of closing it changes what every dive + swap shows, and none can be judged from the
log:

- keep the rig eye's place through the swap (no floor, no veil): the eye inside the helmet for ten frames, which is
  what the floor and the veil are there to prevent;
- put the native view's eye where the head camera's is during a dive: moves the arms and the gun in the picture of
  every dive, by 0.4 m;
- remember the head camera's eye against the rig eye per posture (round 49's "eye memory kept per posture") and glide
  to it before the native view comes back: about 300 ms of head camera to do it in, with the rig eye moving 0.2 m a
  frame against the head in the dive's own arc; not built.

**What a fix has to satisfy.** Over these five windows, replayed through `replay.py --event`: the float under 0.26 m
without a step change of 0.06 m or more anywhere in the swap's 700 ms, and the eye never behind the head node in a
head-camera frame (`veil_head`, `head_shown`).

### What is left

1. **The whole-body lift of 72-C 23:41:34.555** (after the landing of A): the root goes up 0.763 m in one frame and stays
   there, the head with it (0.756 m), and the next frame the head drops 0.43 m back against the standing root, then
   0.07 to 0.18 m a frame to where it was in the world; the eye shows the 0.756 m up in one frame and THE CATCH eases
   the way down (0.067, 0.123, 0.180, 0.180, 0.122, 0.065 m). The judge calls it the body's own (it is: root and head
   move together), and nothing here hides it. A frame that moves the whole body 0.76 m (23 m/s) against its course
   could be eased like a cut, but in its frame it cannot be told from a body thrown by an explosion, which the camera
   must follow. Left.
2. B above.
3. Only the game can show: that the dive down a slope no longer drops the view with the root, in both styles; and that
   the dive's launch of 52-C 23:36:03.340, now followed as the head's own, reads as the dive and not as a dip.

## Round 62: the smoothing frame (tried, not shipped), and THE FULL DAMPING in a dive (tried, dropped)

Branch `round62-smoothing-frame`, from main fa682c9 (round 61 merged; 0.6.0-feel.65). In the end the round changes no
camera behaviour: the one change made (C, a dive letting THE CATCH past THE FULL DAMPING) was blocked by two checks
and dropped (F); what is kept is the diagnoses, two corrected texts (D) and a judge of the eye shown past the head
(E, F). From the harness runs of
2026-11-28: the Bodycam soak `~/.cache/tfp-soak-74-C.modlog` (`~/.cache/tfp-feel65/soak-bodycam.out`) and the Stable
matrix `~/.cache/tfp-soak-73-A.modlog` (`~/.cache/tfp-feel65/matrix.out`). Nothing was run in the game. Every figure
over "all logs" is the 55 `~/.cache/tfp-soak-*.modlog` replayed with `tools/harness/replay.py`'s `replay(..., ["event"])`
(THE CATCH as the helper runs it) through two header folders, frame for frame (round 61's comparison driver,
generalised to take the flags of each side); a step change is the judge's vector measure, a float frame is one whose
300 ms float is over `trace.FLOAT_M` (0.26 m).

### A. The three flagged frames

**Bodycam #51 dive-back, 03:10:28.768: "jump 0.228 m" (and 0.219 m at .835). The head's own landing under a damping at
its limit (a change tried, C, and dropped, F: left as on main).** In the launch frame (.444 on the log's clock, written at .467) the root's heading flips 180
degrees (-35.9 to 144.4) and THE CUT takes the frame (0.239 m carried, let out by .669); from there the root's heading
does not move again. The head goes back and aside 0.67 m against the root over 300 ms and the eye damping's lag sits
at its 0.10 m limit (`damp=` 0.100 in every row from .444 to .801). At .768 the head node drops 0.26 m against the
root (0.65 -> 0.38 m above it), at .801 0.24 m more, and at .835 it stops dead: its step in the world 0.034, 0.260,
0.242, 0.032 m. Nothing is carried (`correction=0`), the eye is the wanted eye, and the step changes by 0.228 and
0.219 m: the head's own move, shown whole because the damping is at its limit and THE CATCH does not take a snap of a
full damping (round 55e, THE FULL DAMPING). Not class W: the root does not turn under the view after the launch, and
the lag the flip swung round was 0.011 m. (Before round 61, THE CUT took .768 as a cut, 0.071 m there and 0.2015 m at
.835; round 61's EITHER rule left it to the damping: the head is off its own course by 0.226 m, under the 0.25 m bound.)

**Bodycam #8 dive-swap, 03:08:06.782: "jump 0.251 m". The body's own, a whole-body lurch in a fall (left).** The body
falls from 11.8 m (the root going down 0.36 to 0.41 m a frame, 11 to 12 m/s; the Body line says ragdoll flag 1, off
foot 0; kind 4, no dive told). In one frame (tick 596390859.6, written at .748) root and head go 0.653 and 0.629 m (the
root's heading 91 -> 179 degrees), and in the next they are back on the fall's course (0.408 and 0.399 m, the heading
92). The eye is the wanted eye, nothing carried, the damping 0.001 to 0.016 m: its step changes by 0.230 and 0.251 m
where the root's changes by 0.248 and 0.250 m. The judge (`matrix.py`, the body's lunge) pairs an eye's change with the
root's only where the two are within half the root's (0.125 m); here they are 0.090 and 0.143 m apart (the head moved
against the root by 0.09 m and back), so .782 is called the eye's own. It is the same kind as round 61's "left 1"
(a body moved whole), in one frame and back the next: nothing here can tell it from a body thrown.

**Stable matrix sprint FAIL, 02:48:11.032: "jump 0.104 m (body 0.101)". A low vault in the native view: the filter's
(left).** The sprint ran into a ledge: mask 0x20 from 02:48:10.396 ("holding the native view through an action") to
10.898, the root rising 0.32 -> 0.80 m. After the hold ended (the State edge at 10.898 opens the window, jumps looked
for) the root slows to a stop and the rig eye stands up against it (the head node 1.15 -> 1.46 m above the root over
300 ms); the filter takes four of those frames as jumps (10.964, 11.032, 11.065, 11.099), carries 0.04 -> 0.155 m and
eases it out: the eye's step changes by 0.104 m where the wanted eye's changes by 0.071 m (and 0.078 against 0.052 at
11.132). This is round 24's "low vaults held in the native view", the rig's own dip and rise halved by the filter,
which was left then. The earlier matrices' sprints (feel46 to feel64) measured 0.000 to 0.081 m.

### B. The smoothing frame (tried; not shipped)

The idea: the eye damping keeps its lag against the body root in the root's axes, so a root that spins under a still
view swings the lag round with it; keep it in a frame that does not turn with the root, and a spin under a still view
moves nothing. Four frames were tried on scratch copies of main's headers, all through `replay_filter.c`'s "dampframe"
(the damping run again in `tfp_damp_frame_step`'s frame from the first row where that frame is not the root's):

| | frame |
|---|---|
| F1 | round 49's `tfp_damp_frame_step` as it is (level; turns with the root only as far as the view turns the same way; goes with a heading that jumps over 90 degrees) |
| F2 | the same without that re-seat |
| F3 | the world's axes |
| F4 | the view's heading (level) |

Each is compared with the same rows run again in the root's axes ("rootframe"), because running the damping again
itself moves frames (main's headers, the log's damping against the same rows run again in the root's axes: 2,061 frames
better and 862 worse by over 5 mm before any frame is changed).

| over all logs | frames with a step change of 0.06 m or more | better / worse by over 5 mm | of those at 0.06 m or more | float frames | float worse / better by over 0.03 m |
|---|---|---|---|---|---|
| F1 | 3,392 -> 3,379 | 552 / 288 | 73 / 60 | 305 -> 319 | 305 / 119 |
| F2 | 3,392 -> 3,376 | 569 / 308 | 81 / 71 | 305 -> 319 | 315 / 125 |
| F3 | 3,388 -> 3,372 | 602 / 319 | 89 / 71 | 310 -> 320 | 315 / 111 |
| F4 | 3,388 -> 3,375 | 769 / 980 | 88 / 74 | 310 -> 328 | 491 / 153 |

THE CUT decides the same in every log (40 rows) in all four.

**Class W in the damping** (the 463 head-camera rows of all logs where the damping ran and the root's heading turned by
0.1 rad or more in a frame, not over 90 degrees, under a view that turned under 0.02 rad; the frames of the 100 ms
after each): F1 200 frames better (5.18 m of step change in all) and 58 worse (1.28 m), at 0.06 m or more 30 better and
29 worse; F2 201 / 56 (30 / 27); F3 232 / 69, 6.54 / 1.41 m (44 / 31); F4 233 / 70 (44 / 31). It helps there on the
whole, but as many big frames get worse as get better.

**The flagged frames.** The dive-back's 0.228 and 0.219 m are the same in every frame (the root does not turn after
the launch; the frame is a fixed turn of the root's axes there); two frames of the dive before them are better (0.156
-> 0.121 m, 0.093 -> 0.034 m). The dive-swap's 0.251 m is the same; its frame before, 0.230 -> 0.243 m, worse. The
spec's own class W (Stable 211, soak 24 08:12:09.5): no frame differs in any variant. What goes round there is the
continuity's carry (0.41 to 0.64 m, `src/camera_continuity.h`), not the damping's lag.

**What gets worse** (F1 unless said): THE CATCH's get-up of 60-A 19:34:00.9 (the root turning 4 to 6 degrees a frame
under a still view while the head rises, class W itself) float 0.077 -> 0.474 m; Bodycam 52-C 23:36:49.979 0.058 ->
0.191 m; 71-A 23:37:06.623 (native) 0.011 -> 0.123 m; the 74-C dive + swap's float (03:08:15.630, class B of round 61)
0.224 -> 0.296 m, and that log's float frames 2 -> 8; 74-C 03:08:06.849 0.053 -> 0.136 m. Without the re-seat (F2)
round 49's dive-back cut is taken the wrong way round again: 29 16:16:30.805 0.089 -> 0.257 m, 28 16:03:34.943 0.091 ->
0.231 m, 27 13:04:44.401 0.081 -> 0.214 m.

So it does not help the dive-back (nothing turns there) and makes judged classes worse (THE CATCH's get-ups, the dive +
swap's float, the change of camera at a dive-back): **not shipped**; `damp_frame_on.txt` stays a test switch, off.

### C. THE FULL DAMPING in a dive (tried; dropped, F)

(What was tried, 7fb755c and f9357d5; none of it is in the tree now.) `src/camera_damp.h` `tfp_eye_catch_step_dived`
(`TFP_EYE_CATCH_DIVE`): THE CATCH is told the frame is in a dive, and
there THE FULL DAMPING does not keep it off. `tfp_eye_catch_step_guarded` is that with no dive, to the bit.
`src/camera_helper.c` `lock_damp_eye` gives it the binder's dive (`dive_on`, `tfp_camera_set_dive`) in both styles
(Stable's dive already held the catch on, `forced`, so only Bodycam's dives change); `tools/harness/replay_filter.c`
"event" gives it the row's dive (the log's `Held: ... dive=1`). Round 55e kept the catch off a full damping because of
an emote and a melee (Bodycam 27 13:08:22.449, 29 16:20:09.050: the eye 0.45 m behind for 300 ms where the damping held
0.10 m); those are no dives and stay as they were.

(As first committed, 7fb755c; the check below changed it, and its figures are under E.) **All logs, main fa682c9
against 7fb755c** (both with "event"): frames with a step change of 0.06 m or more 3,398 ->
3,398; 17 frames move, all in the dive-back's landing (74-C 03:10:28.768 to 29.170): 2 better (0.228 -> 0.075 m,
0.219 -> 0.032 m), 7 worse by over 5 mm (03:10:28.801 0.060 -> 0.087 m, the rest 0.001 to 0.016 -> 0.008 to 0.058 m:
the catch at its bound easing the eye down); float frames 326 -> 326, none worse by 0.03 m, two better (28.902 and .935:
0.040 -> 0.009 m); THE CUT 40 -> 40 rows. The Bodycam soaks that tell the dive are 68-C, 70-C, 72-C and 74-C: in all of
them this landing is the only change. The older Bodycam logs do not tell the dive in their rows, so for them the
replay cannot show it: with THE FULL DAMPING off everywhere (a bound on what a dive there could do), their dive frames
come down (36 07:03:27.2, a dive: 0.125 and 0.171 -> 0.058 m; 52-C 23:37:00.6, a dive + swap: 0.157 and 0.170 -> 0.058
m, its float 0.028 -> 0.076 m at 23:37:01.329; 74-C 03:08:05.714, before the dive is told: 0.177 -> 0.058 m), and what
it makes worse is no dive (27, 29 above: float 0.10 -> 0.21 m; 70-C 23:21:34.399 and .499, whose rows say dive=0:
0.068 -> 0.215 and 0.044 -> 0.231 m).

**Tests.** `tests/camera_damp_test.c`: the logged dive-back (`tests/reference/soak-74-dive-back.h`, rows 2 to 24 told a
dive) through the damping, the catch and the continuity: 0.228 -> 0.090 m, float 0.108 -> 0.051 m (it fails on main's
rule: 0.228 m); a dive's landing made up (the head 2 m/s against the root for 400 ms, then 0.5 m down at 7.5 m/s and a
dead stop, Bodycam 180 ms): 20 fps 0.292 -> 0.058 m, 30 fps 0.238 -> 0.058 m, 60 fps 0.120 -> 0.063 m, 144 fps 0.043 m
both (under the trigger, every frame as before to the bit); the float 0.100 m both, at the end within 2 mm of the
head; the eye at most 0.33 to 0.34 m from the head for a frame or two in the drop at 20 to 60 fps (the catch's 0.058 m
bound), where the damping holds 0.10 m; not told, every frame `tfp_eye_catch_step`'s to the bit.
`tests/camera_catch_helper_test.cpp`: the same landing through the helper on the fake game memory, 30 fps: 0.231 m,
with the dive told 0.058 m, 0.003 m from the head's eye at the end, and `replay_filter.c` "event" is the helper's within
0.07 mm.

### D. The sprint and the dive-swap (not changed), and two texts

The sprint's vault: not looking for jumps in the native view in a traversal, or for 600 ms after one, while the root
moves (three variants of `tfp_traversal_detect` on scratch headers) takes the sprint's 0.104 m to 0.072 m (the wanted
eye's own) but lets the native view's own rig jumps after vaults through: frames with a step change of 0.06 m or more
3,398 -> 3,452 / 3,551 / 3,493, worse at 0.06 m or more 172 / 306 / 140 frames, up to 0.52 m (24 08:28:15.152 0.028 ->
0.521 m, 25 10:13:52.479 0.025 -> 0.450 m). Not changed. The dive-swap's lurch is the body's (A): not changed.

Texts. The comment of `TFP_EYE_DAMP_ROOT_ALONE_SPEED` (and round 61's sentence above) said a body's own start, stop or
turn changes its speed by no more than it runs (under 10 m/s) and that the courses hold a turn back. Neither is so: in
soak 34 the root's speed changes by 18.4 m/s in one head-camera frame on foot (02:17:55.002, 15.1 -> 5.0 m/s and
turning, the head 0.29 m off its own course; held by the courses) and by 14.5 and 18.6 m/s in frames of a body thrown
(02:23:10.327, 0.5 -> 15.0 m/s; 02:22:00.651, 0.6 -> 19.2 m/s; off foot, where nothing is damped); and the courses hold
a stop or a turn back at the speed it came (2 v dt), not one that comes out faster (from v to -w the root is (v+w) dt
off, more than two steps when w > v). The 15 m/s keeps out the hard start from standing; a body's own change is kept out
by the head going with it or by the courses. Corrected; nothing changed in the rule. The weapon cant's tip said "never
past about 10" degrees; the slider scales the limit (`TFP_CANT_LIMIT_DEG` tanh times the strength), about 19 at 200 %:
corrected (`src/wire_menu.c`).

### E. The first check: THE CATCH carried the eye past the head (NOT PAST THE HEAD tried; dropped, F)

An independent check of 7fb755c (its scenario harness `fz4.c`, scenes through the root alone, the Bodycam damping, its
shadow and THE CATCH as `lock_catch_eye` runs them) blocked it:

1. **Past a stopped head.** Where the head stops dead after a fast drop, the trigger fires the frame after the stop;
   the catch takes the damping's speed over (7 to 10 m/s, at its limit) and its bound (60 m/s^2, 0.058 m a frame) kept
   the eye going on past the head: 0.32 m below the stopped head for 7 frames at 60 frames a second (round 62's own
   made-up landing), 0.30 m for 9 frames (0.5 m at 7.5 m/s, the head's run ending at the drop), 0.54 m for 12 frames at
   10 m/s. Main never goes past the head. A prone head is 0.3 to 0.4 m off the ground: the camera in the floor. No
   judge saw it: each frame's step changed by under the step judge's 0.06 m, the float (300 ms) missed a 120 to 150 ms
   excursion, and the round's own test asked only that the eye stay within 0.35 m of the head.
2. **A runaway in a dive.** A root snapping alone in a dive, the head going with it over 70 ms (72-C's kind): the dive
   let the catch past THE FULL DAMPING in the frames after the root alone, and it ran the eye away: 20 frames a second
   0.10 -> 3.44 m from the head (float 3.1 m), 30 frames a second jittered 0.10 -> 3.0 m. THE FULL DAMPING had kept
   the catch off there. (Main runs away too in one variant, 30 frames a second steady, 2.13 m, a catch no dive let in:
   the trigger fires off a damping not at its limit. Left as it is; see What is left.)

The fix tried in f9357d5 (`src/camera_damp.h`; dropped with the rest, F), only for a catch that a dive let past THE FULL DAMPING (`dived`: the damping was at its
limit when it took the eye; every other catch is as before, to the bit):

- **NOT PAST THE HEAD.** `went`: the head's move against the root lately (a decaying sum, `TFP_EYE_CATCH_WENT_MS`
  100 ms; not over the root alone's frame); where it has gone more than `TFP_EYE_CATCH_WENT_M` (0.05 m), its way.
  That way: THE APPROACH, an eye behind the head by `gap` comes no nearer in a frame than it could still stop from
  in what is left, braking `TFP_EYE_CATCH_STEP_M` a frame (c with c (c/m+1)/2 = gap-c: c = (-3m+sqrt(9m^2+8m gap))/2),
  so it slows as it comes up to the head instead of meeting it at speed; THE STOP, it never goes further ahead of the
  head than it was (never from behind to ahead), and where the step would it stops there and its speed that way is
  the head's (what it carried is dropped). THE STOP alone (tried first) took the logged landing to 0.075 m but put a
  0.072 m frame after it (one more frame at 0.06 m or more) and the made-up landing at 20 frames a second to 0.126 m:
  the eye met the head at speed and stopped dead. A margin past the head (1 to 5 cm) made the logged scene worse
  (0.127 to 0.168 m), a brake that only lets the bound grow did nothing at 30 frames a second, and THE STOP for every
  catch (not only `dived`) broke five tests of main's own catch (the Stable get-ups, the dive's launch) and took main's
  snap at 30 frames a second from 0.532 to 0.930 m of step change: not taken.
- **Not after THE ROOT ALONE.** For `TFP_EYE_CATCH_DIVE_ALONE_MS` (200 ms) after a frame the catch reads as the root
  alone, a dive does not let it past THE FULL DAMPING: the frames after a snap alone are the damping's, as on main.
  (100 ms already did it in the scenes; 200 to 300 ms the same.)

**Scenes** (`tests/camera_damp_test.c` `past_run`: landings at 7.5 and 10 m/s, with the head's run ending at the stop
or at the drop, and the snap alone; 20, 30, 60 and 144 frames a second, steady and jittered; main is
`tfp_eye_catch_step_guarded`, every frame of it main's to the bit): told a dive, the eye is never more than 1.5 cm more
past the head than main's (which is never past it) and in no more frames (most: 0.010 m, 10 m/s at 60 frames a second,
0 frames over 1.5 cm; 7fb755c: 0.10 to 0.54 m for 4 to 25 frames); in a landing never 0.5 m from the head (behind it,
above, while the head drops: 0.45 m at 10 m/s and 20 frames a second, where the head drops 0.5 m in a frame); in the
snap never further than main's farthest (now main's own in every variant: 0.100 m, and main's 2.128 m at 30 frames a
second); back on the head at the end. The landing's step change, main -> fixed: 20 frames a second 0.292 -> 0.066 m,
30 frames a second 0.238 -> 0.060 m, 60 frames a second 0.120 -> 0.076 m (7fb755c 0.063 m, past the head), 144
frames a second 0.043 m both (under the trigger); 10 m/s 0.414 -> 0.066, 0.250 -> 0.060, 0.160 -> 0.115 m. Round 62's
own checks hold: the logged dive-back (`soak-74-dive-back.h`) 0.228 -> 0.090 m, its float 0.108 -> 0.108 m;
`tests/camera_catch_helper_test.cpp` (the helper on the fake game memory) 0.231 -> 0.066 m (7fb755c 0.058 m).
The check's own harness (`fz4.c`, 15 scenes x 4 rates x jitter x a NaN, told a dive against not): what it still
flags is a lag over its 0.35 m in two 20 frames a second jittered scenes (as at 7fb755c), main's own landing and snap
runaway (the same on both sides), and a float 0.100 -> 0.142 m in a get-up and an emote told a dive at 20 frames a
second (no dive in the game; THE APPROACH slows the catch there; under `trace.FLOAT_M`).

**All logs, main fa682c9 against f9357d5** (55 `tfp-soak-*.modlog`, "event" both, frame for frame): frames with a step
change of 0.06 m or more 3,398 -> 3,398; float frames 326 -> 326; THE CUT 40 -> 40 rows; the root alone 1 -> 1. 17
frames move, all in the dive-back's landing (74-C 03:10:28.768 to 29.170): 2 better (0.228 -> 0.075 m, 0.219 -> 0.047
m), 8 worse by over 5 mm (03:10:28.801 0.060 -> 0.075 m, the rest 0.001 to 0.016 -> 0.007 to 0.058 m), the 300 ms float
there 0.040 -> 0.081 and 0.076 m (two frames over 0.03 m worse; 7fb755c had it 0.009 m, with the eye 3.4 cm below the
head at .935). The eye never goes below the head there now (lowest -0.001 m, main -0.007 m); at its highest it is
0.316 m above it for a frame (.801), as at 7fb755c (0.304 m). Nothing else in any log changes.

**The judge as first written** (f9357d5; F has it as it is now) (`tools/harness/trace.py` `past_head`, in `matrix.judge`: the phase fails, its note says how far and
how long; a toggle phase only notes it): the eye ahead of the raw target (the head camera's own eye) the way the target
has gone against the body root over `PAST_WAY_MS` (150 ms, where it went `PAST_WAY_M`, 0.10 m, or more), and having
gone further that way than the head over the span by as much (a lag left from a head that turned back or aside is
ahead of it by its offset alone: Stable 50-A 23:06:04.334, the damping), in frames where the continuity carries no
more than `PAST_CARRIED_M` (0.01 m: a carry keeps the eye where the camera was, anywhere against a target that
jumped); more than `PAST_FRAMES` (3) consecutive frames over `PAST_M` (0.05 m) is a fault. The logged eye of all 55
logs: none (read in the world, 7 runs, the damping's lag against a falling body; against the root but by the offset
alone, 1, 50-A's). The replays of 74-C through main, 7fb755c and f9357d5: none (7fb755c's 3.4 cm there is under it).
`tests/test_harness_round62_past_head.py`: the check's 60 frames a second landing, recorded through main, 7fb755c and
the fix (`tests/reference/round62-past-head.json`): 7fb755c flagged (one run, over 0.25 m, the step judge and the float
passing), main and the fix not; the turn-aside lag, a carried correction and replay.py's rows (`new_eye`) as said.

### F. The second check, and the change dropped

A second independent check of f9357d5 (the same scenario harness, `fz4.c`, with the fix against main) still blocked
it: NOT PAST THE HEAD measures past the head along the way the head went, and a pass to the side of it got through: up
to 0.095 m sideways past the stopped head, where main is 0. The first judge did not see that either: it measured along
the head's whole way only (down 0.5 m and aside 0.15 m, a 0.095 m pass to the side is 0.027 m of it) and asked for
more than three frames inside its 150 ms window, which at 20 to 30 frames a second is three frames at most, so it could
not see an overshoot there at all.

**Dropped** (the owner's decision, 2026-11-29). Two checks blocked the change (the eye past a stopped head by up to
0.54 m, then, after the fix, still 0.095 m to the side of it where main is 0), and what it gained was one logged
Bodycam landing (74-C 03:10:28.768, 0.228 -> 0.075 m). `src/camera_damp.h`, `src/camera_helper.c`,
`tools/harness/replay_filter.c` and the C tests are main's again (`tfp_eye_catch_step_dived`, `TFP_EYE_CATCH_DIVE`,
NOT PAST THE HEAD, the 200 ms after THE ROOT ALONE, their tests and `tests/reference/soak-74-dive-back.h` gone); kept
are D's two texts (the comment of `TFP_EYE_DAMP_ROOT_ALONE_SPEED`, the weapon cant's tip) and the judge, improved:

**The judge** (`tools/harness/trace.py` `past_runs` / `past_head`, in `matrix.judge` as before: the phase fails, its
note says how far, along what and how long; a toggle phase only notes it). It reads from the head's stop: a frame in
which the raw target (the head camera's own eye) moves against the body root slower than `PAST_STILL_MPS` (1 m/s)
after one in which it moved faster, having gone `PAST_WAY_M` (0.10 m) or more over the `PAST_WAY_MS` (150 ms) before;
the head's way is from where it was then to where it stopped. From the stop, for `PAST_HOLD_MS` (300 ms) and while the
head stays still, every frame is read: the time since the stop, not a count of frames in a window, so 20 and 30 frames
a second are read as 60 is. Past the head: along the whole way and along each axis of the move (against the root, the
world's axes) on which the head went `PAST_AXIS_M` (0.05 m) or more, the most of those; each the least of how far the
eye is past the head that way, past where the head stopped (a head drifting back after its stop leaves a lag between
it and the stop: Stable 50-A 23:12:38.921, 0.056 m past the head for 4 frames, not past the stop) and how much further
the eye went that way than the head since the move began. A head still moving is not read (a lag on a curve or after a
jump of the rig is ahead of the head along some axis by its offset alone: 67-A 11:24:06.494 to .762, 0.197 m along y
for 9 frames with the head going on at 1.5 m/s, read as a fault by every axis without the stop). A carry over
`PAST_CARRIED_M` (0.01 m) is not read, as before. A fault: consecutive frames over `PAST_M` (0.05 m), at least
`PAST_FRAMES` (2) of them, shown `PAST_RUN_MS` (48 ms: 50 less a frame time's rounding) or more, from the frame before
the run to its last (three frames at 60 frames a second, two at 20 or 30).

Tests (`tests/test_harness_round62_past_head.py`, 13): the recorded 60 frames a second landing as before (7fb755c one
run, 0.33 m, 14 frames, 233 ms; main and f9357d5's fix none); a pass to the side (0.5 m down, 0.15 m aside, the eye
0.095 m further aside for 100 ms: flagged along y, 0.095 m; the first judge: nothing); an overshoot at 20 frames a
second (the eye 0.20 m below the stopped head for three frames and 0.10 m for one: flagged, 4 frames, 200 ms; the first
judge: nothing; one such frame alone: no fault); the two logged kinds above, made up (a head still moving, a head
drifting back): nothing read; the turn-aside lag, a carried correction, replay.py's rows and `matrix.judge` as before.

The logged eye of all 55 `~/.cache/tfp-soak-*.modlog`: no fault, and no frame over 0.05 m at all (12,411 stretches of
frames read after stops). The closest: 43-user 13:38:14.170 to .407, 0.044 m along the way for 28 frames; 27
12:55:46.474, 0.043 m for 7; 36 07:03:30.417, 0.040 m along x for 2; 31-user 20:36:09.464, 0.039 m along x for 6; 37
10:00:22.592, 0.038 m along y for 4. The first judge's own near miss, 67-A 11:24:06.662 (0.099 m for 3 frames, one
short of its fault), is a head still moving and not read now. How close the bounds are: with `PAST_STILL_MPS` at 1.5
m/s two runs are faults (52-C 23:37:09.609 0.061 m along x for 3 frames, 27 12:52:57.870 0.052 m along y for 2), at 2
m/s three (67-A 11:24:06.662 0.110 m, 67-A 11:08:55.306 0.109 m, 27 12:52:57.838 0.090 m); at 0.5 m/s none (closest
0.042 m). And keeping a
stop through a bounce of the head (a frame or two at speed within 0.10 m of it, as a landing bounces: 74-C's dive-back
does, 1.4 and 2.0 m/s at 03:10:28.869 and .902, so its landing is read only to the bounce) reads one run of the logged
eye: Bodycam 72-C 23:41:34.689, 0.148 m below the head for 9 frames after the root snapped 0.77 m up at .555 and the
head bounced at 1.95 m/s at .757. Not kept, so that the logged eye is clean; that run may be a real excursion of the
eye of its time and is in What is left.

### What is left

1. Class W where it is the continuity's carry (Stable 211, soak 24): untouched. The damping's frame helps the damping's
   W rows on the whole but costs THE CATCH's get-ups and the dive + swap's float; a frame for the carry would have to be
   tried in `src/camera_continuity.h` (round 10's variants failed 40 of 3,094 checks).
2. The vault stand-up in the native view (the sprint's 0.104 m): it needs the rig's stand-up after a vault told from a
   rig jump; looking for no jumps there lets 0.45 to 0.52 m jumps through.
3. Whole-body lurches in a fall (74-C 03:08:06.748 and .782) and round 61's whole-body lift: the body's own; the judge
   calls .782 the eye's own (its lunge pairing allows half the root's change).
4. Main's own catch can still run away after a snap alone that the damping, not at its limit, lets through (the
   check's snap at 30 frames a second steady: 2.13 m from the head, 1.9 m past it; the same before round 62): a catch
   no dive let in; giving it NOT PAST THE HEAD cost main's tested get-ups and launches (E). Its own round.
5. The dive-back's landing (74-C 03:10:28.768, 0.228 m and 0.219 m) stays as on main: the head's own drop shown whole
   under a damping at its limit. A change for it must keep the eye from going past the stopped head on every axis, at
   20 to 144 frames a second (the judge, F, sees both now).
6. The judge reads a stop only while the head stays still, so a landing that bounces is read only up to the bounce;
   read through bounces it finds 72-C 23:41:34.689 (0.148 m below the head for 9 frames, after a root snap): to look at
   before the judge is widened.
7. Only the game can show: round 61's dive + swap float (B) as before. (Round 65 below: tried, not shipped.)

## Round 65: the dive + swap's float (tried; not shipped)

Branch `round65-dive-swap` from main b2d07ef. **Nothing the player sees changed**: one way was built in replay, it
meets two of the three parts of round 61's "What a fix has to satisfy" and not the third, so the camera is main's.

### Where the float of the head-camera stretch comes from

Round 61 B has the course of frames. Read again against the `Held:` lines, the float has two halves, and they have
different causes:

1. **The head-camera stretch (the first 330 ms).** The swap holds the eye at the rig eye (`hold=` the leave's delta
   D, -0.06 -0.59 +0.23 m in the root's axes in 69-A), and from the second frame glides it to the *incoming weapon's
   remembered eye* (`eye_memory`, -0.07 -0.15 +0.05 m: learned standing). The way is 0.45 to 0.6 m, over
   `TFP_EYE_GLIDE_FAR_M`, so it is retail's 70 ms glide: 0.17, 0.10 and 0.07 m in its first three frames (69-A
   23:06:31.950 to .015). The continuity takes those as jumps (`taken=jump`, 0.20 to 0.37 m carried) and lets them
   out over 350 ms, so the eye shown lags the eye wanted by 0.2 to 0.5 m for the whole stretch (the eye shown, eye +
   `veil=`, against the wanted eye: 0 at the leave, 0.26 to 0.52 m at 200 to 330 ms in all five windows; the floor
   holds the eye in front of the head along the view, but the glide's 0.18 m down is not along the view). And the
   standing eye is not where the native view comes back in a dive.
2. **The way back into the native view.** The rig eye comes back 0.33 to 0.41 m behind the head node and 0.24 to 0.33 m
   above it; the eye of a head-camera frame is at least `TFP_CAMERA_CLEAR_M` (0.10 m) in front (the floor) or should
   be. So the change of camera there is 0.42 to 0.56 m whatever the head-camera stretch does, unless the head-camera
   eye goes behind the head or the native eye is moved (round 61's first two ways). The continuity lets it out over
   330 to 400 ms, and the rig's own jumps in its first frames (`taken=jump`, 0.17 to 0.32 m steps of the wanted eye,
   71-A 23:36:10.836 to .903) and the root's (`taken=root`) are taken up inside that let-out.

So the most a change of the swap's hold can do is the first half. Round 49's "eye memory kept per posture" comes to
this: in a dive the posture's own eye is D itself. Held at D through the stretch, the rig eye comes back within
0.12 m of where it was held (69-A, where nothing pushes it: the native change of camera 0.203 m on main, 0.120 m held
at D), so a remembered dive eye would be no better than the leave's own.

### The way tried: THE DIVE HOLD

In a swap that leaves the native view in a dive (`dive=1`): the hold is kept at D (no glide to the incoming weapon's
eye) until the native view comes back; the push and the floor (round 44) keep it `TFP_CAMERA_CLEAR_M` in front of the
head along the level view; and the push is not refused for a run that begins more than `TFP_CAMERA_CLEAR_FAR_M` behind
the head (69-A 23:06:31.883, 74-C 03:19:37.822, 73-A 03:02:58.811, 69-A 23:10:57.029: 0.408 to 0.52 m, where main's
eye stays behind the head node through the stretch: 69-A 0.05 to 0.19 m after the veil's own frames, the veil moving it
clear and letting it out back behind). The leave's frame takes the whole move, as every soak leave of 0.43 to 0.49 m already does.

Prototype (scratch, not in the tree): the logged wanted eye of each held head-camera row of a dive leave rewritten
(wanted less the logged `hold=` plus D, in the row's root axes; the push made again from `head_shown=` and the shown
eye as `max(0, 0.10 - ahead)`, caught), replayed through this tree's filter with `--event`, and the eye shown modelled
after it (the floor; the veil and its let-out where no push ran). What it cannot see: the damping is the logged one
(0 in these rows), the push is taken as caught, THE ENTRY (round 55, the native frame handed the eye shown) is not
replayed (as on main), and the veil's field-of-view limit is not modelled.

### The figures

The five windows (replayed eye, as round 61 measured; in brackets the eye shown, modelled):

| Window | float main | float THE DIVE HOLD | filter's steps of 0.06 m or more in 700 ms, main -> tried | least ahead of the head, main -> tried |
|---|---|---|---|---|
| 69-A 23:06:31.883 | 0.202 | 0.101 | none -> 0.099 (300 ms: the root's own 0.089 change while the push's let-out runs) | -0.43 -> +0.10 |
| 71-A #18 23:26:21.918 | 0.259 | 0.012 | none -> none (0.121 -> 0.136 at the native change, reduced: the wanted 0.51 m) | +0.10 -> +0.10 |
| 71-A #176 23:35:23.329 | 0.226 | 0.219 | 0.068, 0.065 -> 0.062, 0.064 | +0.10 -> +0.10 |
| 71-A #191 23:36:10.435 | 0.264 | 0.238 | 0.074 -> 0.071 (567 ms, `taken=root`) | +0.10 -> +0.10 |
| 72-C 23:41:42.569 | 0.285 (0.285) | 0.110 (0.094) | none -> none (0.070 -> 0.087 reduced, the wanted 0.124) | +0.10 -> +0.10 |

(The leave frame itself, the native eye to the last digit with the body still hidden, is left out of "ahead": main's
-0.43 in 69-A is the stretch after it.) The native change of camera: main 0.20 to 0.52 m, tried 0.42 to 0.56 m.

All 16 dive leaves of the 55 soak logs (with 73-A and 74-C): the float under 0.26 m in 14 (main 8), over it in 72-C
23:53:05.035 (0.330 -> 0.306) and 74-C 03:19:37.822 (0.301 -> 0.281); worse but under 0.26 in 69-A 23:10:57.029 (0.246
-> 0.251), 72-C 23:44:41.148 (0.010 -> 0.141) and 74-C 03:18:31.085 (0.207 -> 0.250); never behind the head (main: four
leaves, 0.43 to 0.52 m); the filter's steps of 0.06 m or more in the 700 ms 12 -> 11. Over all 250,110 frames: steps of
0.06 m or more 3,398 -> 3,393 (6 frames worse: 69-A 23:06:32.183 0.066 -> 0.099, 71-A 23:26:22.285 0.121 -> 0.136, 72-C
23:41:42.701 0.070 -> 0.087 and .802 0.020 -> 0.063, 73-A 02:48:43.883 0.046 -> 0.064, 03:02:59.078 0.061 -> 0.097, each
with the wanted eye's own change as large: 0.07 to 0.51 m; 13 better), frames floating over 0.26 m 326 -> 300 (one
episode worse: 74-C 03:19:38.157 to .390, up to 0.281 m, where main's own float of 0.301 m is 30 ms earlier), cuts 40
-> 40, past_head faults 4 -> 4 (the same four). 344 frames moved.

### Why not shipped

The float is under 0.26 m in all five windows and the eye is never behind the head, but the third part is not met:
steps of 0.06 m or more that are the filter's remain in three of the five (71-A #176 0.062 and 0.064, #191 0.071, and
69-A's 0.099), and those of #176 and #191 are main's own, unchanged within 0.006 m: the continuity taking up the rig's jumps and
the root's re-seat inside the let-out of the native change of camera, which no hold in the head camera reaches. The
check of all logs is also not clean (six frames over 0.06 m worse, one float worse), and made-up input at 20 to 144
frames a second was not run for it, there being nothing to ship. So the camera is main's.

### What a fix has to do now

1. The head-camera half is solved in replay by THE DIVE HOLD (above); it can be built when the other half is.
2. The native half: the change of camera back is 0.42 to 0.56 m by construction (the floor in front of the head, the
   rig eye 0.33 to 0.41 m behind it) and its let-out must take the rig's own jumps (0.17 to 0.32 m a frame in its first
   four frames) and the root's re-seats without a step change of 0.06 m: a rule in `src/camera_continuity.h` for jumps
   taken inside a running let-out (they begin the curve again from its value and speed), to be tried on its own.
3. Only the game can show whether the dive's held eye at rig height, 0.10 m in front of the head, reads well.

## Round 86 low-vault recovery

On build 25480438, difficulty 1 Automaton city operations give the harness low obstacles it can reach. Planet 114,
mission 185, region tag 3 gave two mask `0x20` holds with the native view in Bodycam at 90° and about 30 fps.
The session was `2191354c98c5400bbbc1cd4a58b95294` on the integrated `5124184` DLL. The sprint through street
rubble ended its hold at `12:38:28.551`. The concrete barrier by the wrecked car ended its hold at `12:40:04.869`.
For the car, face the barrier, hold forward for 350 ms, press Space while holding forward and continue for 2.1 s.
Confirm the hold from the log. The earlier region-tag-1 shoreline run produced only sprint and idle entries.

After a rising low vault, the native rig's horizontal step closely matches the prior frame's body-root step. The
filter can carry too much of the rig's modest vertical recovery as the eye follows that path. The test branch gives
new jump corrections 35% weight while it sees that relationship, for up to 340 ms after the observed low-vault
hold. Source or weapon change, full aim, loss of the continuous frame history, sharp rig movement and rapid body
descent end that treatment. The ordinary jump detector stays active. `taken=jump+vault` identifies frames that
took a counted correction at reduced weight.

| Recorded frame | Game's wanted eye step change | Integrated filter | Candidate replay |
| --- | ---: | ---: | ---: |
| Stable soak 73-A at `02:48:11.032` | 0.071 m | 0.104 m | 0.077 m |
| Bodycam street rubble at `12:38:28.683` | 0.055 m | 0.102 m | 0.072 m |
| Bodycam street rubble at `12:38:28.918` | 0.173 m | 0.080 m | 0.081 m |
| Bodycam car barrier at `12:40:05.234` | 0.172 m | 0.169 m | 0.167 m |

The compiled comparison covered 239,825 trace rows from 49 logs with usable root axes, including the city
baseline. Of step changes reaching 0.06 m in either run, 12 improved and zero worsened by more than 0.005 m.
Peak carry after the hold went from 0.155 to 0.060 m in soak 73-A, 0.145 to 0.095 m at the street rubble, and
0.157 to 0.056 m at the car barrier. The two older large rig jumps in soaks 24 and 25 were identical. Skipping
correction entirely and shifting the measurement root both made other recorded vaults visibly worse in replay.

The candidate was then loaded into the same operation type, session `17de6ce55f914f5e9e7bfe8e408e9ef9`, still
Bodycam at 90° and about 30 fps. A running vault ending at `12:47:23.709` had an abrupt native eye movement and
received the integrated filter's full correction. A concrete ledge vault ending at `12:47:43.641` counted three
reduced corrections. On that exact game input the logged eye matched the candidate replay to trace precision and
peak carry was 0.077 m. The integrated filter replay carried 0.139 m. The largest change in the eye's step after
the hold was 0.069 m in both versions. The immediate first correction went from a 0.035 m step change in the
integrated replay to 0.006 m in the live trace. Rifle-pistol-rifle swaps and sprint also retained the camera lock.

Stable at the same FOV and frame rate was tested in session `f2bb1bd8ba9b4f90b86642197e40fbda`. Two running
vaults ended their holds at `12:51:54.800` and `12:51:56.770`. The first used full corrections and its peak carry
matched the integrated replay at 0.247 m. The second took three reduced corrections and matched the candidate
replay to trace precision. Its peak carry fell from 0.141 m in the integrated replay to 0.055 m live. The largest
step change after the hold went from 0.075 m to 0.067 m. The first affected frame went from 0.075 m to 0.052 m.
The rifle also fired and reloaded after traversal. Both live candidate sessions used DLL SHA-256
`292dd5e16b5930e8ed20ef4960caea10806cece3b064878ddf8f6d4c3e6e6c8c`.

## Round 87 hard landings after vaults

The first Stable vault from round 86 had two different changes. The root dropped 0.229 m at `12:51:54.834`.
The native eye followed one frame later, with a 0.199 m change in its step. The integrated filter reduced that
to 0.111 m, mostly a forward stop. As the body started moving again at `12:51:54.967`, a second 0.111 m change
started a run of corrections that raised the eye up to 0.247 m above the rig target while the body was settling.

The candidate uses the root's current horizontal step as a preview only after the rig has followed the preceding
root step for at least 60 ms and a large downward root movement follows a native vault. It adds a bounded
horizontal correction of up to 0.034 m for up to 220 ms and backs out that correction if the paths separate. It
retains the first vertical impact and uses the reduced correction from round 86 once the rig's vertical motion
and the body's descent have eased. The native source, action mask and weapon checks still apply. Trace rows
with a landing adjustment use `taken=land` or an added `+land` alongside the existing reasons.

On the recorded hard landing, the same input produced peak step changes of 0.111 m on the integrated filter and
0.056 m in the candidate. Peak offset fell from 0.247 m to 0.123 m. The following ordinary vault matched round 86.
The compiled replay covered 240,302 rows from 51 logs with usable axes. Six rows improved by more than 0.005 m
among step changes that reached 0.06 m in either run. No rows in that group worsened by more than 0.005 m. The
large rig jumps in soaks 24 and 25 kept the same peak step changes. Applying the prediction before the continuity
filter, or using a stronger initial blend, introduced other large step changes and was dropped.

The candidate loaded in Stable at 90° and about 30 fps in session `fcfb951b362a495880e1b7592c90263e`. Two
native vaults were confirmed from the action mask. The first reproduced the previous low-vault correction to
trace precision on the tested input. Neither had the downward root step required to exercise the new landing
path. The test DLL and camera settings were restored byte for byte afterwards.

Bodycam session `ff981758bf234629a2b62fb8f4561d18` hit that path after the vault hold ended at `13:15:43.896`.
The trace showed seven landing adjustments and matched the candidate replay to trace precision. On the same
game input, the integrated filter's peak step change was 0.167 m and the candidate showed 0.186 m. The root
dropped 0.206 m and rebounded 0.031 m in the next frame. The earlier Stable example dropped 0.229 m and
continued down another 0.109 m. Both looked similar before the bottom of the drop. The early prediction was
held back from main because it adds motion to a vault the integrated filter already handles better. The test
installation and original settings were restored.

The revised candidate waits for the next root sample to confirm continued descent. An immediate rebound or a
break from the rig's delayed horizontal path cancels recovery for that vault. The existing continuity filter
keeps ownership of the first impact. The gentler corrections apply only after the vertical motion begins
settling. On the original Stable input, peak offset falls from 0.247 m to 0.122 m and the second jolt falls
from 0.111 m to 0.080 m. The first jolt remains 0.111 m. The live Bodycam counterexample replays exactly as it
did on main. Position limiters that reacted to the first jolt also moved part of the jolt into later frames.

The revised build passed the traversal, continuity and trace-format tests. In the compiled replay of 240,455
rows from 52 logs, one step in the 0.06 m group improved by more than 0.005 m, and none worsened by more than
0.005 m. Nineteen rows changed. Round 86 stayed installed while the revised build awaited a live run that
confirmed sustained descent and reduced corrections.

The revised Stable build ran with the stock AR-23 Liberator at 90° and about 30 fps in session
`c7aec0295b294167bda77d170f70e383`. Its DLL SHA-256 was
`130054c0cb3fd9799ef5bba99b60617243ffe5b36791f2390d2b4d7ce036c4d4`. The vault over a railing into uphill
rubble kept the native view at mask `0x20` and released at `14:09:10.501`. It did not meet the sustained-descent
criteria. Both filters replayed this vault to trace precision. Peak change in the eye step was 0.089 m,
and peak correction was 0.294 m as the wanted eye rose. The opposite crossing ran down the rubble without a vault hold.

During the uphill rise, the rig stayed within 0.1 mm of the body's prior horizontal step. For five updates
its vertical step also matched the prior root step plus a nearly constant 0.0534 m. The continuity filter
lagged that legitimate stand-up motion. A scratch replay reduced peak correction to 0.154 m by allowing
recovery on the repeated vertical relationship. One 0.010 m step change then became 0.090 m. Other gains
and speed limits reduced carry while still adding a local jolt. The climb experiments stayed offline.
The harness exited cleanly and the installed DLL and user camera settings were restored byte-for-byte.
[Stable replay](/home/goose/.cache/tfp-round87-stable.HgYGnR/replay-compare.txt)

The revised DLL also ran in Bodycam with the stock Liberator at 90° and about 30 fps in session
`ebd9b17cd5d84e0c8768cd27ef5326db`. After the street railing vault released its mask at `14:29:07.504`,
the body root dropped 0.247 m in one update and continued down. The live trace used three landing adjustments
and matched the revised replay to trace precision over this qualifying event. Round 86 on the same recorded
input carried 0.270 m. The revised DLL carried 0.123 m. The recovery step change at `14:29:07.670` fell
from 0.074 m to 0.040 m. The initial peak step change remained 0.212 m. The earlier concrete-barrier vault
used the existing low-vault path. Its replay had a larger fit error, so the comparison above uses only
the railing vault.
[Bodycam replay](/home/goose/.cache/tfp-round87-bodycam.zWB650/replay-compare.txt)

The stationary swaps to the Senator and back to the Liberator remained in first person. All 10 and 13
draws in the respective 335 and 434 ms gaps used the head camera (kind 4). Both gaps began when the
outgoing weapon left the hands. The largest timing-adjusted eye step change across either swap and
its return was 0.023 m. The production view trace verifies camera ownership. Measuring arm and weapon
presentation through the stow and draw requires a separate render capture.

The verified Round 87 DLL is installed locally. Fresh harness session `cd69b287673b` loaded
the mod and reached the ship on the secondary display `DP-1`. The promotion preserved the
Round 86 DLL and both checksums.
[Promotion receipt](/home/goose/.cache/tfp-round87-replay/round87-promotion.txt)

An offline acceleration-limited response reduced the largest uphill step change from 0.089 m to 0.064 m
and the largest vertical error from 0.289 m to 0.139 m in the one recorded uphill input. The scratch model
used a fixed activation frame from that recording. It needs a runtime gate and validation across other
vaults before consideration for the installed build.
[Uphill prototype output](/home/goose/.cache/tfp-uphill-ramp.fwGNfP/controller-out.txt)

A runtime-shaped uphill gate was checked offline on 251,447 presented rows from 60 recordings.
Five low vaults qualified. The controller reduced the largest step change in three of them, including
0.090 m to 0.056 m on the Liberator uphill recording. It added 0.065 m of peak vertical error in one
other case. The prototype remains offline while the cause of that error is investigated.
[Five-vault replay](/home/goose/.cache/tfp-uphill-ramp.fwGNfP/response.txt)

The next offline replay bounded an additive vertical correction against the
baseline's per-frame acceleration. It reduced peak vertical lag in all five
climb recordings. On the Liberator uphill input it reduced measured lag from
0.290 m to 0.150 m and the peak step change from 0.090 m to 0.084 m. Across
the five clips, step changes of 0.060 m or more increased by at most 0.001 m.
Two clips ended before the correction settled. The Liberator clip still
differed from baseline by 0.083 m on its last sample, 334 ms after the gate.

The diagnostics build accepts `trace_long.txt` beside the DLL to record
1.5 seconds after a camera trace event. The longer window covers the
remaining settle interval and helps verify whether an additive correction
can return to baseline without a late lurch.
[Bounded replay](/home/goose/.cache/tfp-swap-handoff.5HMTVrtP/uphill-bounded-offset.log) ·
[Trace tails](/home/goose/.cache/tfp-swap-handoff.5HMTVrtP/uphill-tail.log)

### Full recovery in the city railing test

The long trace ran in Stable with the stock Liberator at 90° on build
25480438. The run recorded eight traversal exits and 1.47–1.57 seconds
of recovery per exit. The tall climb gained 2.24 m before release.
One low-vault landing produced a 0.165 m timing-adjusted change of eye
step. Its root dropped 0.204 m and immediately rebounded, distinct from
the sustained uphill cases.

Two low vaults had the sustained uphill gait used by the earlier replay.
The first started rising from the railing into rubble at `18:30:10.378`,
and a second crossing qualified at `18:30:50.341`. The compiled baseline
matched the live height to within 0.14 mm. Applying the already-selected
bounded correction to these newly recorded inputs gave these results:

| Crossing | Peak vertical lag, baseline → trial | Peak change of eye step, baseline → trial |
| --- | ---: | ---: |
| First | 378.5 → 192.9 mm | 95.6 → 94.5 mm |
| Repeat | 221.8 → 116.4 mm | 74.6 → 74.8 mm |

Both replays measured more than 1.06 seconds from uphill qualification.
By 750 ms the remaining trial offset was within 0.002 mm of baseline.
The largest trial offset during recovery was 186 mm. A runtime candidate
must carry that offset smoothly into an interrupted state, such as a
weapon draw or aim, and account for multiple camera calls in a render
frame. The recovery correction ran offline; the live DLL recorded the
long trace with the existing camera filter.

This run used planet 114, region tag 3, mission 185. The qualifying
approach started at approximately `(-3.84, -9.60, 0.10)` facing 184°.
The input held forward, waited 0.59 s, held climb for 0.27 s, waited
0.30 s, held climb for 0.27 s, and released forward after 0.62 s.
The route yielded two sustained rises in three attempts; use the
recorded controller mask and pose to qualify each crossing.

[Live trace](/home/goose/.cache/tfp-vault-full.QYPjE80k/full-vault-trace.log) ·
[Traversal releases](/home/goose/.cache/tfp-vault-full.QYPjE80k/vaults.json) ·
[Offline comparison](/home/goose/.cache/tfp-vault-full.QYPjE80k/recovery-comparison.json)

### Stable uphill recovery in the live controller

The trial uses `vault_uphill_on.txt` with Stable and camera continuity
enabled. It qualifies a sustained low vault from the action mask and
requires upward root motion and a predominantly vertical eye catch-up
after release. It applies a world-Z offset after the continuity filter.
The filter's baseline history sees no additive offset. An interrupted
recovery targets zero while retaining its offset and velocity. Setter
calls within 4 ms reuse the prior offset. The test switch defaults off.
The compiled replay matches the two offline comparisons above within
0.2 mm and rejects the separate drop-and-rebound case.

A new instance of mission 185 placed the railing elsewhere. The crossing
that qualified ran from approximately `(-3.574, -15.204, 0.10)` at 39°
with the stock AR-23 Liberator at 90°. The input held forward, waited
0.65 s, then held climb three times for 0.25 s with 0.23 s gaps. Forward
stayed down for 0.69 s after the final climb press ended.

| Live crossing | Peak vertical lag, baseline → trial | Peak change of eye step, baseline → trial |
| --- | ---: | ---: |
| Uninterrupted | 197.2 → 104.9 mm | 168.9 → 169.6 mm |
| Early draw into the P-4 Senator | 172.6 → 116.1 mm | 149.1 → 149.1 mm |
| Early raise into Liberator full aim | 167.5 → 115.6 mm | 116.9 → 117.7 mm |

The live baseline in the table is the logged presented eye with the
additive offset removed. The early draw stopped pursuit 134 ms after
qualification with 81 mm still carried. The offset fell below 1 mm at
367 ms. The first head-camera frame carried 0.01 mm at 469 ms, and the
Senator then appeared in hand. The aim raise stopped pursuit at 166 ms
with 93 mm carried. The offset fell below 1 mm at 367 ms and was zero
at the first traced full-aim frame at 600 ms.

The largest remaining change in the uninterrupted crossing was an
upward 169 mm timing-adjusted change one frame after qualification. At
that frame the native wanted eye accelerated upward while the root was
decelerating. This trial reduced lag through follow-through. The
catch-up frame still needs a smoother trajectory.

[Compiled replay](/home/goose/.cache/tfp-uphill-live.oOhTrexO/compiled-replay.log) ·
[Live comparison](/home/goose/.cache/tfp-uphill-live.oOhTrexO/ads-early-events.jsonl) ·
[Live trace](/home/goose/.cache/tfp-uphill-live.oOhTrexO/candidate-live.log)

### Spreading the uphill catch-up across frames

Across the new railing runs, the root and native eye began rising
together one sample before the existing catch-up detector activated.
Waiting for activation and then capping the next vertical change
reduced the peak step change but gave back much of the lag improvement.
The current opt-in version adds at most 18 mm on the earlier sample.
The existing detector still has to confirm the catch-up before the
controller uses the faster ascent and tighter vertical step limit.
The lead uses the relative root and eye speeds. Loss of hip eligibility
retains the presented offset and drains it toward zero.

The earlier signal appeared 14 times in 65 qualifying low-vault
releases across 255,296 recorded frames. The native catch-up followed
in 12. The two other readings carried up to 18.0 and 14.2 mm and
returned to zero. Their largest three-dimensional step changes over
the measured windows were 46.7 and 69.8 mm, versus 53.9 and 69.8 mm
with the previous controller.

| Recorded approach, compiled replay | Peak step change, previous → trial | Peak vertical lag, previous → trial |
| --- | ---: | ---: |
| City railing, uninterrupted | 169.6 → 61.3 mm | 104.9 → 79.5 mm |
| City railing, later Senator draw | 158.6 → 61.8 mm | 98.9 → 67.2 mm |
| City railing, early Senator draw | 149.1 → 149.1 mm | 116.1 → 91.0 mm |
| City railing, early Liberator raise | 117.7 → 70.2 mm | 115.6 → 103.3 mm |

In the earlier Senator draw the upward component fell from 112.2 to
54.8 mm. The larger three-dimensional change was horizontal. At
`18:45:47.907` the first head-camera frame matched the outgoing
native eye before head clearance. The final clearance moved it forward
132 mm to 0.10 m in front of the head. The next frame at
`18:45:47.940` had a timing-adjusted change of approximately
`(-93, -116, -10)` mm.
The replay of the Liberator raise had reached zero offset at the
first full-aim sample. In another crossing with substantial lateral
motion, the peak three-dimensional step change increased from
153.5 to 156.2 mm even as the upward component fell from 60.7 to
54.0 mm. The experimental flag remains off by default.

[Early-signal scan](/home/goose/.cache/tfp-vault-catch.ha7INNqQ/prime-gate.log) ·
[Compiled comparison](/home/goose/.cache/tfp-vault-catch.ha7INNqQ/compiled-comparison.json)

The live Stable/90° Liberator trial used a new city layout. Five
railing vaults ended in level travel or a drop and rebound. The early
phase stayed inactive on all five. In the largest rebound the root
fell 251 mm on the frame after release.

The crossing over the wrecked car at `19:01:49.362` qualified.
It started near `(14.581, -8.696, 0.023)` facing 88°. Forward was
held throughout two 0.25 s climb presses, separated by 0.23 s, and
for 0.50 s after the second press. The early sample carried 18.0 mm
and the full correction began 33.6 ms later.

| Wrecked-car crossing | Baseline | Previous correction replay | Live trial |
| --- | ---: | ---: | ---: |
| Peak vertical lag | 211.2 mm | 122.2 mm | 83.4 mm |
| Peak vertical upward step change in the first 140 ms | 79.0 mm | 58.0 mm | 54.8 mm |
| Peak three-dimensional step change | 103.1 mm | 103.9 mm | 103.9 mm |

The last row was a diagonal downward change 199 ms after the
catch-up began. The live offset returned to zero within the
1.07 s capture. A repeat from the same area qualified for the
older catch-up only. That confirms the fallback on live input,
and a single earlier-signal crossing leaves the large city jolt
reduction replay-verified. The experiment stays opt-in.

[Live crossing](/home/goose/.cache/tfp-vault-catch-live.f9ItcAib/live-comparison.jsonl) ·
[Live trace](/home/goose/.cache/tfp-vault-catch-live.f9ItcAib/candidate-live.log)

### Approaching head clearance before a native draw ends

The first head-camera frame can start at the outgoing native eye and
then move forward in the same frame to clear the head. In the early
Senator draw above, the 132 mm came from this post-continuity move.
The current test asks whether the native camera can take up some of
that distance during the preceding holster animation, while head
clearance remains in force on the actual handoff.

The read-only `swap_clear_trace.txt` probe reads the third-person
head node from the same world matrix array as the native eye's sampled
body root. It joins each sample to the actual camera direction in
the trace. In mission 100 on planet 114, Stable at 90°, the AR-23
Liberator, P-4 Senator and MG-43 drew through fourteen measured
handoffs. The native draw phase supplied 7–10 presented samples
per handoff. In the standing MG-43-to-Liberator draw the last native
eye was 134.2 mm behind the head, and the first head-camera frame
moved it forward 233.7 mm. The prone equivalent started even further
behind the head and moved 396.2 mm.

The optional `swap_clear_lead_on.txt` experiment uses the measured
head/eye gap after 50 ms of a native hip draw, while Stable and head
visibility are active and the animation state is on foot. The native
offset is limited to 165 mm and follows the level view. Large gaps or
height differences, seat states and aimed draws cannot start the
movement. A draw that stays native can drain the same offset on
cancellation. The first head-camera frame still gets the normal
clearance path, and the native correction history continues to use
the unmodified native eye.

| Recorded draw, offline preview | Peak horizontal step change at handoff |
| --- | ---: |
| Standing MG-43 to Liberator | 233.7 → 68.8 mm |
| Walking Liberator to Senator | 85.2 → 22.9 mm |
| Crouch-walking Liberator to Senator | 143.8 → 7.1 mm |
| Prone Liberator to MG-43 | 123.9 → 17.9 mm |
| Prone MG-43 to Liberator | 396.2 → 396.2 mm |

[Read-only capture](/home/goose/.cache/tfp-swap-clear.ovwjEc8K/diagnostic-live.log) ·
[Prospective clearance by draw](/home/goose/.cache/tfp-swap-clear.ovwjEc8K/episodes.json) ·
[Preview results](/home/goose/.cache/tfp-swap-clear.ovwjEc8K/audition.log)

The live candidate ran the same draw sequence at 90° in Stable on
mission 13, with all fifteen requested weapon outcomes verified.
Fourteen native hip handoffs had both the outgoing measurements
and the first head-camera frame. The baseline column removes the
controller's logged native offset on the same recorded path.

| Draw | Peak horizontal handoff step change, baseline → live trial |
| --- | ---: |
| Standing MG-43 to Liberator | 232.3 → 67.3 mm |
| Walking Liberator to Senator | 94.7 → 27.9 mm |
| Strafing Senator to Liberator | 47.9 → 22.2 mm |
| Crouch-walking Liberator to Senator | 141.9 → 14.8 mm |
| Prone Liberator to MG-43 | 122.3 → 21.3 mm |
| Prone MG-43 to Liberator | 404.1 → 404.1 mm |

The first head-camera eye was at least 100 mm ahead of the head
on all fourteen draws. The largest measured horizontal step change
while the added motion was operating in the native view was 22.5 mm.
All 24 traced native full-aim samples had zero added shift. Two
sampled stills caught the outgoing MG-43 and its hands on screen
during the holster. Continuous arm and weapon presentation needs
frame-aligned video. The 404 mm prone return remains outside the
tested range, and the experiment stays opt-in.

At the prone return at `19:17:20.155`, the held eye was 423 mm
above the head node and 304 mm behind it. At the recorded pitch
and the live 90° FOV, the existing head-box projection gives
223 mm of forward movement to put the head below the view,
versus 404 mm to reach the current floor. That projection covers
the head box. The full outfit and weapon still need visual
verification before a tighter clearance can be used here.

[Live comparison](/home/goose/.cache/tfp-swap-lead-live.Gj40AyN0/live-comparison.json) ·
[Candidate trace](/home/goose/.cache/tfp-swap-lead-live.Gj40AyN0/candidate-live.log) ·
[MG-43 holster still](/home/goose/.cache/tfp-swap-lead-live.Gj40AyN0/mg43-holster-2.png)

### Projected clearance on a raised prone draw

With `swap_clear_project_on.txt` alongside the native lead, a
qualifying raised prone draw uses the projected head-box clearance
with a further 20 mm of forward margin. Unknown FOV, steep pitch, a
small eye-to-head height gap and other draw states retain the normal
clearance. The recorded 404 mm handoff replayed at an estimated
78 mm with both experiments.

On mission 28, both experiments ran with the standard game rig,
Stable and a 90° FOV. The baseline estimate applies the normal
clearance and removes the native lead on the same measured path.

| Prone MG-43 to Liberator | Estimated standard step | Measured trial step |
| --- | ---: | ---: |
| Drop-pod platform, −17.8° pitch | 427.5 mm | 194.1 mm |
| Open ground, −5.7° pitch | 482.7 mm | 232.6 mm |

Both used the full 165 mm native lead, and the projected floor was
held over the 14 logged head-camera samples in each case. Eight
game-window frames around the open-ground handoff show the outgoing
weapon and no obscuring head, cape or outfit. The platform's rim
entered the lower frame on the first pass. The open-ground repeat
stopped when the next expected switch failed to draw the MG-43.
Several hundred millimetres of camera motion remain in the live
trial. The experiment stays opt-in.

[Projection results](/home/goose/.cache/tfp-prone-clear.GgolrJJv/projection-results.json) ·
[Open-ground game frames](/home/goose/.cache/tfp-prone-clear.GgolrJJv/open-liberator-level-contact.png)

#### 120° prone draw with planted arms

Mission 28 reproduced the long camera move at a measured 120° hip
FOV and about 7° of downward pitch with the planted carry test
active. The native lead and projected clearance were off. The
same alternating AR-23 Liberator and MG-43 swaps reached their
expected weapons in Stable and Bodycam. The table shows the
first head-camera eye step after each native holster.

| Direction | Stable | Bodycam |
| --- | ---: | ---: |
| Liberator to MG-43 | 121, 118 mm | 115, 116 mm |
| MG-43 to Liberator | 403, 402 mm | 389, 394 mm |

The four longer handoffs began 367–368 ms after the controller
logged the native hold. The camera trace attributes the step to
the clearance at the native-to-head edge. The frame samples show
the outgoing MG-43, then the terrain and foliage shift as the
head-camera frame begins. This is a remaining camera discontinuity
even with the arm pose held steady during normal movement.

[120° handoff measurements](/home/goose/.cache/tfp-planted-wide.ZvefVHHf/wide-handoffs.json) ·
[Frames around the longest handoffs](/home/goose/.cache/tfp-planted-wide.ZvefVHHf/wide-prone-return-frames.jpg)

#### Earlier movement on raised draws at 120°

The raised-draw trial now accepts 120° for the head-box calculation
and uses the raised path in both camera styles. The bottom edge must
still be in the useful range for the projection. The raised approach
can carry up to 255 mm during the native holster, with the same speed
and acceleration limits. It drains under those limits when a draw
is cancelled. The earlier 165 mm cap remains in the ordinary Stable
path.

In the first 120° replay, mission 52, three prone MG-43-to-Liberator
returns reached a first head-camera step of 65–85 mm. The approach
had carried 226–248 mm before those edges. The visible game frames
show the outgoing MG-43 through the sampled holster frames and
unobstructed terrain at the projected handoffs. A fourth return in
Stable produced 420 mm with no approach. Its last native eye was
about 374 mm above the head, pitched down about 10°. The projection
saved about 34 mm at that angle, so the 40 mm saving threshold blocked
the entire approach.

The revision accepts a projection with at least 5 mm of savings.
The helper fixture includes the recorded shallow-margin geometry
and checks the first head-camera frame, the next frame and a
cancelled raised draw. Unknown FOV retains the ordinary clearance.

[First wide trial trace](/home/goose/.cache/tfp-wide-relief.5p2N7BD8/relief-summary.json) ·
[Stable captures](/home/goose/.cache/tfp-wide-relief.5p2N7BD8/wide-stable-prone-swaps-relief-frames.jpg) ·
[Bodycam captures](/home/goose/.cache/tfp-wide-relief.5p2N7BD8/wide-bodycam-prone-swaps-relief-frames.jpg)

The next replay confirmed three projected returns at 76–94 mm,
with 253–254 mm carried in the native draw. The fourth, in Stable,
moved 291 mm. Its eye was about 430 mm above the head and 191 mm
behind it. The outgoing view pitched down about 27°, where the
bottom edge of the 120° view passes vertical. At that pitch the
body's head cannot be cleared below the frame by the projection.

The next trial separates the approach from the projection.
A raised on-foot draw with a known FOV can start toward the full
clearance while the weapon owns the native view. The head camera
still uses the full floor when the projection cannot clear the
head below the frame. The fixture replays the recorded steep
geometry and retains 100 mm of clearance.

[Small-margin replay and steep fallback](/home/goose/.cache/tfp-wide-relief-gate.82rJzAcx/relief-summary.json)

Mission 135 verified eight consecutive swaps at the measured 120°
hip FOV. Each pass started prone with the view pitched down about
27°. The first Stable return still needed the full 100 mm of
head clearance. Its first head-camera step was 57 mm after 250 mm
of native approach. The measured geometry gives an estimated
307 mm with the full clearance and the approach removed. The
later returns used the projected floor as the view changed.

| MG-43 to fitted Liberator | Measured first step | Estimated strict floor without native lead |
| --- | ---: | ---: |
| Stable, full clearance | 57 mm | 307 mm |
| Stable, projected clearance | 101 mm | 396 mm |
| Bodycam, first projected return | 89 mm | 360 mm |
| Bodycam, second projected return | 88 mm | 383 mm |

The largest native approach step was 42 mm and the largest change
in its per-frame step was 21 mm. Sampled frames show the MG-43
during the native holster and the terrain clear of the head
after the camera switch. A separate Bodycam pass turned the view
quickly during each return. The two first steps were 130 and 78 mm,
with peak changes of step of 126 and 106 mm in the following half
second. The turn case still limits how far the trial can be
promoted. Both draw switches remain opt-in.

[Steep draw video](/home/goose/.cache/tfp-wide-fullfloor.74uLG7tl/steep-prone-swap-test.mp4) ·
[Wide draw traces](/home/goose/.cache/tfp-wide-fullfloor.74uLG7tl/relief-summary.json) ·
[Frames during the panning draws](/home/goose/.cache/tfp-wide-fullfloor.74uLG7tl/wide-bodycam-pan-during-draw-relief-frames.jpg)

#### Raised draws on sloped terrain

The 130 mm handoff during the first quick turn moved 124 mm along
the new heading. The raised-draw trial increased the native approach
cap from 255 to 325 mm and its maximum speed from 1.25 to 1.45 m/s.
On mission 11, a 39° turn during the MG-43 holster moved 55.5 mm at
the handoff after 303 mm of approach. The largest change in the
camera's step over the next 500 ms was 60 mm. The MG-43 remained
visible in the sampled holster frames.

The reverse 39° turn moved 395.7 mm with no approach. Its native
eye was 294–299 mm above the head during the holster, below the
300 mm eligibility threshold. Two steep stationary returns also
missed the approach. Their outgoing eye was about 129–150 mm
behind the head, inside the earlier 160 mm threshold. The other
two stationary returns moved 7.5 and 13.6 mm on the same slope.

Mission 37 extended the raised geometry to include those misses.
Three stationary returns moved 1.4–5.8 mm. The remaining Bodycam
return moved 205 mm. Its outgoing eye crossed the revised 120 mm
distance threshold during the holster, so the approach repeatedly
started and drained even though the eye still needed clearance.

The revised trial accepts a raised eye between 280 and 600 mm
above the head and within 400 mm behind it. The existing view
ownership and head-clearance checks still apply. The approach
requires a deficit of at least 45 mm from the selected clearance
plane. Helper cases replay the lower eye and both near-head cases.

Mission 79 verified two Stable returns at 120° with the revised
gate. The jumps were 2.1 and 6.1 mm, with 266 and 325 mm of
approach. The first kept the full 100 mm head clearance. The
Bodycam stationary run stopped when the terrain limited the
requested pitch. The test then toggled prone while already prone.
The Bodycam turn captures show the standing camera, confirmed by
the 1.54 m head height above the root, so they cannot verify the
prone gate. The standing Bodycam returns still showed steps of
212–255 mm in the shallower turn pass. For the next prone run,
require a fresh `Feel` sample with `action=prone` before recording
and check the trace at the handoff. The trial remains opt-in.

[Slope trial traces](/home/goose/.cache/tfp-raised-long.4iEq433e/relief-summary.json) ·
[Second slope trial traces](/home/goose/.cache/tfp-raised-geometry.1iWj5E1e/relief-summary.json) ·
[Revised Stable trial and standing turn traces](/home/goose/.cache/tfp-raised-near.ofzQIe7W/relief-summary.json) ·
[Fast-turn frame samples](/home/goose/.cache/tfp-raised-long.4iEq433e/wide-bodycam-pan-during-draw-relief-frames.jpg)

#### Bodycam replay with stance verified

The replay required a measured 120° first-person view and fresh
`Feel` samples reporting `action=prone` before and after each clip.
The native head and root from the trace independently confirm the
stance at each handoff. The game reported the expected equipped
weapon after every switch between the MG-43 and the fitted Liberator.

| MG-43 to Liberator | First steps | Turns across the handoff |
| --- | ---: | ---: |
| Bodycam, started at −12° pitch | 65 and 43 mm | −34° and +46° |
| Bodycam, started at −26° pitch | 156 and 18 mm | −21° and +45° |
| Bodycam, no mouse input during draw | 4 and 0 mm | +12° and +18° |

At the 156 mm handoff the outgoing eye was about 295 mm above the
head and 6–9 mm ahead of it for much of the holster. At this pitch
the head camera needs the full 100 mm of forward clearance. The
previous gate started the approach when the turn put the eye behind
the head, about 68 ms before the handoff. The final native argument
carried 20 mm in the same game frame as the head-camera argument.
The previous presented frame still had zero lead.

The next candidate admits a raised eye up to the full clearance
plane and lets the existing 45 mm deficit check decide whether to
advance. A helper case uses the measured 295 mm height and 6 mm
of forward placement. It starts the approach and preserves the
full head clearance. The updated gate still needs a live replay.

[Stance-verified trace](/home/goose/.cache/tfp-bodycam-prone.rA8ycIfs/confirmed-summary.json) ·
[Bodycam fast turns](/home/goose/.cache/tfp-bodycam-prone.rA8ycIfs/wide-bodycam-pan-during-draw.mp4) ·
[Steep Bodycam turns](/home/goose/.cache/tfp-bodycam-prone.rA8ycIfs/wide-bodycam-steep-pan-during-draw.mp4)

#### Live replay of the earlier clearance start

The first launch with the updated gate stood up on the first
switch at the landing point. Mission 0 repeated the sequence 3.5 m
away from the landing point. The game confirmed prone stance
after every switch and the head height confirmed it at all 16
native-to-head edges. All four passes used 120° Bodycam, planted
arms and the fitted Liberator.

| MG-43 to Liberator | First steps | Turns across the handoff |
| --- | ---: | ---: |
| Started at −27° pitch | 52 and 35 mm | −23° and +40° |
| Started at −12° pitch | 40 and 43 mm | −38° and +40° |
| Started at −32° pitch | 55 and 89 mm | −46° and +48° |
| No mouse input during draw | 1.2 and 1.1 mm | −4° and −2° |

The first deep turn and the first draw without mouse input
exercised the updated gate. In each, the lead began 269 ms before
the handoff, with the unshifted eye already 36 and 3 mm ahead of
the head, respectively. A replay of those same measured native
positions and directions with the previous gate gave an estimated
126 and 101 mm first step, with zero native lead. On screen the
steps were 55 and 1.2 mm. The sampled holsters show the outgoing
MG-43 before the camera switches, with the view clear of the head.

The 89 mm step on the deeper reverse turn was mostly backward
along the new heading. The last presented native eye carried
282 mm of approach, and the first head-camera eye retained the
full 100 mm floor. The turn reduced the advance required by that
floor quickly enough that the handoff dropped the extra forward
position in one frame. The later release of that position is a
separate continuity issue. The camera trial remains opt-in.

[Stance-verified trace](/home/goose/.cache/tfp-clearance-route.Dc3mFWUo/confirmed-summary.json) ·
[Measured lead from ahead of the head](/home/goose/.cache/tfp-clearance-route.Dc3mFWUo/early-start.json) ·
[Steep fast-turn footage](/home/goose/.cache/tfp-clearance-route.Dc3mFWUo/wide-bodycam-deep-pan-during-draw.mp4)

#### Letting the remaining advance out at the handoff

The raised draw moves the native eye after the continuity filter.
On an on-foot hip handoff with verified head clearance, the filter
now receives that last forward offset in the previous root basis.
It releases the offset on its existing correction curve. The
head-camera floor still applies after continuity and the veil.

The helper fixture holds the native eye in world space and turns the
view toward it just before the handoff. The previous build jumped
132 mm as it discarded its surplus advance. The revised build
preserves the eye across the handoff at log precision, then releases
the advance in steps up to 34 mm and settles at the full 100 mm
floor. The helper, turn, throw-eye and smooth suites passed.

Mission 110 verified twelve switches at 120° Bodycam with prone
samples after every switch, planted arms and the fitted Liberator.
The four fast-turn MG-43-to-Liberator handoffs moved 40–59 mm with
34–52° of turn in the measurement window. Their largest backward
component along the new heading was 11 mm. The two returns without
mouse input moved 12 and 2.5 mm. The fast turns were on a different
slope from the earlier 89 mm backward step, so the controlled helper
fixture supplies the paired comparison.

Excess ahead of the selected clearance plane reached 58 mm during
the release. Across the 72 sampled head-camera frames with a known
floor, the largest shortfall was 0.04 mm at trace precision. The
sampled holsters showed the MG-43 and no head clipping. One fast
turn still changed its per-frame step by 77 mm within the first
half second after the handoff. The trial remains opt-in.

[Stance-verified measurements](/home/goose/.cache/tfp-surplus-release.ntFY7nKG/confirmed-summary.json) ·
[Release and head clearance](/home/goose/.cache/tfp-surplus-release.ntFY7nKG/release-clearance.json) ·
[Fast-turn footage](/home/goose/.cache/tfp-surplus-release.ntFY7nKG/wide-bodycam-deep-pan-during-draw.mp4)

#### Standing Bodycam approach

The previously rejected prone capture contained a valid standing
repro. The head was about 1.54 m above the body root and the outgoing
eye was 153–159 mm above the head, too low for the raised approach.
The existing ordinary approach applied in Stable. The two standing
Bodycam turns therefore reached the first head-camera frame with
the full 212–255 mm still to move.

The Bodycam trial now allows an approach up to 235 mm for a proven
on-foot hip draw with a known FOV and an eye near head height. It
uses the full 100 mm head clearance and carries forward any surplus
on the continuity curve. The controlled Bodycam fixture at this
height retains the 100 mm floor and changes the first step from
254 to 19 mm. The helper, turn, throw-eye and smooth suites passed.

Mission 150 verified the fitted Liberator and MG-43 at 120° Bodycam.
The stance receipts report standing idle around every switch and
the head is 1.51–1.54 m above the root at the six measured returns.

| MG-43 to Liberator | First steps | Turns across the handoff |
| --- | ---: | ---: |
| Bodycam, started at −12° pitch | 35 and 33 mm | −39° and +40° |
| Bodycam, started at −26° pitch | 43 and 25 mm | −36° and +43° |
| Bodycam, no mouse input during draw | 4.0 and 2.6 mm | +1° and +2° |

The 79 sampled head-camera frames with a known floor met their
clearance. The largest change of step after the fast turns was
50 mm. The outgoing weapon remains visible through the holster.
The standing footage still shows armor flashing at the right edge
during a handoff. The earlier standing capture shows the same
flash. At the two −12° returns the visibility log found 29 body
meshes redrawn at the following tick, five tagged as head meshes.
The camera approach addresses translation and the visibility update
still needs to cover that draw. The trial remains opt-in.

[Standing trace](/home/goose/.cache/tfp-standing-clearance.uChjDxnO/confirmed-summary.json) ·
[Standing head clearance](/home/goose/.cache/tfp-standing-clearance.uChjDxnO/release-clearance.json) ·
[Standing fast-turn footage](/home/goose/.cache/tfp-standing-clearance.uChjDxnO/wide-bodycam-standing-pan-during-draw.mp4)
