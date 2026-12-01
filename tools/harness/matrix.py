#!/usr/bin/env python3
"""The test matrix: play every action the harness can produce with the view on and judge each from the mod's log.

Needs a harness session standing in a mission with player control (session.sh up). Takes the keyboard and mouse.

  matrix.py OUT_DIR [phase ...]      phases default to all, in order; see PHASES

A phase passes when the mod logged no frame of the view that was not first person ("+0 missed" on every Lock line
of the phase), the largest camera jump it logged is under LIMIT_M, and nothing was refused. The result is printed
and written to OUT_DIR/matrix.json; one capture per phase goes beside it. A pass says the camera stayed first
person and did not jump; it does not say the picture looks right: look at the captures.

Round 24: a phase also fails on a float, the presented eye held more than trace.FLOAT_M off the raw target (the wanted
eye less the damping) for trace.FLOAT_MS (trace.held_offsets): the step judge does not see an eye that drifts 0.6 m off
and back at 0.04 m a frame, which is how the clambers of the user's log of 2026-11-24 floated while "jump-vault" passed.
The phases clamber-low and clamber-high need the body standing facing a ledge (a low wall for the first, one at
head height or more for the second, about 1.5 m ahead: tools/harness/walk.py to it first); the input is the same, the
ledge decides which the game does, and the result says which mask the log shows (0x20 a vault held in the native view,
0x22 a clamber in the head camera). Run them once in each camera style: the style is the log's, not a phase's.
The stim phase needs missing health or stamina. It checks for HellForge's native stim mask (0x40) in its own log.

Round 26: the aim phases reach full aim. The right button alone is the game's shoulder aim; full aim (the sights on the
eye, the log's "State: aim in") is the game's other aim mode, switched with the middle button while aiming. The phases
in AIMED are played by aim.full_aim(): hold the aim, press the aim-mode button, read the log until it says full aim
(a second press where it does not), play the phase's action in full aim, hold, let go. Such a phase also fails where
full aim was not reached or the "Aim:" lines are missing (aim.verdict). aim-full holds full aim 2 s; aim-scope-zoom
steps the scope's range (round 30: hold R and the mouse wheel up, the game's PC input; in full aim first, then before
aiming, each range held 2 s in full aim: aim.scope_zoom) and needs a scoped rifle with ranges in hand; a capture of
each range goes beside the phase's. docs/guides/AIM-TEST.md "The harness".

Round 30: dive-swap is a dive and a swap that leave the game's view, to measure the head of a diving body through the
veil (veil_head on the Trace rows): played by dive.dive_swap(), which brings the primary up, waits for the game's view,
and tries the swap at several delays into the dive until the log says the view was left. It also fails where no try
left the view or no veiled row was written (dive.verdict).

The camera style the run was in (Bodycam or Stable) is read from the log's own "Camera style:" lines and printed at
the top, where it changes, and in the summary; each phase's result carries it. It is never taken from an argument or a
file name: the two feel.49 soaks of 2026-11-24 were named the wrong way round.

Round 44: the throw phases (THROWS: grenade, grenade-held, stratagem-menu) also fail where a head-camera frame of a
body on foot showed the eye less than FRONT_M in front of the head node along the level view (behind_head): the
feel.58 matrix's "grenade" passed while every throw's held eye stood 0.18 to 0.31 m behind the head (the cape and
the back in view), because the veil's frames were left out of the step judge and the eye was never measured against
the head. A build from round 44 on writes the head on every head-camera row (head_shown=); on an older log the head is
taken where the leave's veiled row put it (veil_head=), carried in the body root's frame (estimated).

Round 39: the reload phases (RELOADS) are judged on the traced eye only (a phase with no Trace rows fails), and also
fail on a slide: the eye's offset from the body root along the level view changing by more than SLIDE_M within
SLIDE_MS while the root stays within ROOT_STILL_M (reload_slide). The feel.44 matrix's "reload" passed while every
reload slid the eye 0.21 to 0.26 m back and forward again over 75 ms: five frames of 0.045 m, none of them a jump.

Round 49: two more judges, both on the Trace rows.
The turn (turn_snaps): the angle between the directions two consecutive frames were shown with (turn=). A frame whose
camera kind differs from the frame before and that turns more than TURN_DEG fails the phase, unless the phase's own
script moved the mouse (a "look"): the feel.59 matrix passed "dive-swap" while the view turned 29.0 and then 39.5
degrees in one frame each at the two changes of camera, and the Bodycam soak 72.7 (nothing read turn=).
The veil's bound (veil_faults): until round 49 any frame the veil moved was "the veil's" and not counted, whatever it
did. Now the frame the veil opens in may move the eye VEIL_OPEN_M at most (printed), and from one frame to the next
the veil's move (the let-out after it too) may change by VEIL_STEP_M at most, or by its own let-out's steepest frame
where that is more; a veil that falls to nothing in one frame, or that the native view cuts, fails (soak 60: 0.248 m
then 0; soak 62 #13 melee: 0.196, 0.081, native). The veil's frames are still left out of the step judge.

Round 49g: the vault phases (VAULTS: jump-vault, clamber-low, clamber-high) are also judged at the landing, on the raw
vertical step the eye shows in one frame (landings). After a low vault the game drops the body root about 0.27 m in
one frame and brings it back up; the rig eye is given the drop a frame late, and the filter takes it up and eases it.
A rule that showed it raw (round49d: 0.26 m down in a frame and 0.16 m up in the next, soak 51-B 23:23:20.781) passed
the step judge, which names a change of the eye that fits the root's "the body's own" and does not count it. So in
the two frames after such a drop the eye shown may not go further in a frame than the root itself goes in that frame,
or against it, by more than LAND_M; the steps are printed either way. The drop frame itself is judged too, on the eye's
raw vertical step alone, which may not be over LAND_STEP_M: an eye that went down with the root in the same frame
(0.272 m at 51-B 23:23:20.749 with the eye made to follow the root with no lag) is no less beyond the body's own for
fitting it. The builds of feel.48 on show at most 0.089 m there (soak 25 10:13:52.579, a step off a ledge with the
root going on down; at most 0.044 m from feel.50 on).

Round 55C: more honest classes, from the feel.63 run of 2026-11-28 (tfp-soak-67-A, Stable; tfp-soak-68-C, Bodycam).
No limit was raised; tests/test_harness_round55c_judges.py and _played.py have every case.
  Context. A phase's or an action's stretch of the log is judged with the traced frames of the CONTEXT_MS before it
  (context_rows): its first frames are measured against them, and nothing of them is judged or listed itself. Until
  now a stretch's first two frames were measured against nothing, and a root's change of step a frame before the
  stretch was not seen (68-C #20, crouch: 0.117 m "the eye's own" at 11:29:46.404 is the rig eye a frame after the
  root's change of 0.119 m, the body's own; 68-C #83: its first veiled frame read as an opening of 0.40021 m, while
  the leave was two frames before it, in #82's stretch).
  Veil. A step or a cut of the veil's bound is judged on the eye shown too: where the eye shown moved no more than the
  bound against the body in that frame, the eye before the veil made the veil's change up (THE PUSH) and the frame is
  said, not failed (68-C #196: the veil 0.053 and 0.054 m a frame, the eye shown 0.003 and 0.006 m).
  Dive launch (whose "launch", dive.launch): the game's own eye one or two frames after the root leaves its run at a
  dive, an untouched native frame (kind 6, nothing looked for, taken or carried, the wanted eye shown, source native),
  the root's own change under POP_M: printed and not counted, as the stance ramp's (0.069 to 0.090 m in both styles,
  the matrix's "dive" 0.073).
  Fall landing (whose "body", with fall and held): one to two frames after the root went FALL_M or more down in one
  native frame, where the game's eye less the body's lunge is under POP_M and the eye shown has no more beyond the body
  than the filter's hold of that frame, and under FALL_HELD_M (67-A #216: the root 1.109 m down, a hold's end opened
  the window, the filter took up 0.060 m and the frame read as "the filter's" 0.929; the only fall landing in all 49
  soak logs, so the bound is that hold with a third for margin: a filter snap of 0.10 m in the same frames fails).
  Played. The clambers need a traversal mask (0x20) in their stretch, as the dives need a dive line (NEEDS); the
  feel.63 matrix's clamber-low and clamber-high passed with mask 0 only. A phase whose body could not be stood up
  first is a harness failure (judge_stood), counted apart from the camera's failures; dive.stand_up reads no stance
  from a Motion: line written before the view left the game's own, and lets a stand-up settle (dive.STAND_SETTLE_S).
  Bound. A measure printed beside its bound has the places that tell it from the bound (over): "0.4002 (over 0.40)".
"""
import bisect
import json
import math
import re
import sys
import time
from pathlib import Path

import aim
import dive
import drive

HF = Path.home() / ".local/share/hellforge-prefix/pfx/drive_c/users/steamuser/Documents/HellForge"
LIMIT_M = 0.05
# name -> (input script, seconds the action needs after the input, capture at this second or None for the end)
PHASES = {
    "idle": ("wait 2", 0),
    "walk": ("hold w 1.5", 0.5),
    "back": ("hold s 1.5", 0.5),
    "strafe": ("hold a 0.8; hold d 0.8", 0.5),
    "sprint": ("down shift; hold w 2.0; up shift", 0.8),
    "look": ("look 400 0; look -800 0; look 400 0; look 0 -300; look 0 600; look 0 -300", 0.5),
    "crouch": ("key c; wait 1.0; hold w 0.8; key c", 1.0),
    "prone": ("key z; wait 1.5; hold w 0.8; key z", 1.8),
    "dive": ("down w; wait 0.3; key alt; wait 0.6; up w", 2.5),
    "dive-back": ("down s; wait 0.3; key alt; wait 0.6; up s", 2.5),
    "dive-swap": (dive.script(dive.SWAP_AFTER_S[0]), 2.0),   # played by dive.dive_swap() (DIVES): this is one of its tries
    # Round 49. The body is stood up before these and before the two dives (STAND_FIRST), and each fails where its
    # stretch of the log does not say it was played (NEEDS). Not yet run in the game.
    "prone-swap": ("key z; wait 1.5; key 2; wait 2.0; key 1; wait 2.0; key z", 1.8),   # both swaps lying prone: the primary back turned the view 72.7 degrees (soak 62)
    "aim-swap": ("down right; wait 0.35; click middle; wait 0.8; key 2; wait 1.0; up right; wait 1.0; key 1", 2.0),   # a swap out of full aim, and back
    # a dive backwards lands on the back; the gun out of the hands (the stratagem list and a throw: the head camera); up again there; the primary back (soak 60 #56)
    "stand-up-supine": ("down s; wait 0.3; key alt; wait 0.6; up s; wait 2.0; key ctrl; wait 0.6; key g; wait 1.0; key z; wait 2.5; key 1", 2.0),
    "stand-up-prone-head": ("key z; wait 1.5; key ctrl; wait 0.6; key g; wait 1.0; key z; wait 2.5; key 1", 2.0),   # the same from lying prone
    "stand-up": ("key c; wait 0.2; key c", 1.5),
    "fire": ("click left 0.6", 1.0),
    # The aim phases are played by aim.full_aim() (AIMED below); the scripts are what a plain run of them sends.
    "aim": ("down right; wait 0.35; click middle; wait 1.5; up right", 1.0),
    "aim-fire": ("down right; wait 0.35; click middle; wait 0.7; click left 0.5; wait 0.4; up right", 1.0),
    "aim-walk": ("down right; wait 0.35; click middle; wait 0.5; hold w 1.0; up right", 1.0),
    "aim-full": ("down right; wait 0.35; click middle; wait 2.5; up right", 1.0),
    "aim-scope-zoom": ("down right; wait 0.35; click middle; wait 1.0; down r; wait 0.8; wheel 1; wait 0.3; up r; wait 2.0; up right", 1.0),
    "reload": ("click left 0.3; wait 0.3; key r", 4.0),
    "ammo-check": ("hold r 0.8", 2.5),
    "swap-secondary": ("key 2", 2.0),
    "pistol-fire": ("click left 0.3", 1.0),
    "pistol-aim": ("down right; wait 0.35; click middle; wait 1.5; up right", 1.0),
    "pistol-reload": ("key r", 3.5),
    "swap-support": ("key 3", 2.5),
    "swap-primary": ("key 1", 2.0),
    "quick-swaps": ("key 2; wait 0.25; key 1; wait 0.25; key 2; wait 0.25; key 1", 3.0),
    "grenade": ("key g", 3.5),
    "grenade-held": ("hold g 1.5", 3.5),
    "stim": ("key v", 3.5),
    "melee": ("key f", 2.0),
    "stratagem-menu": ("key ctrl; wait 1.5; key ctrl", 3.0),   # a tap opens the list and a second tap closes it; holding does neither
    "emote": ("key b", 4.0),
    "jump-vault": ("hold w 0.4; key space; wait 0.2; hold w 0.6", 2.5),
    "clamber-low": ("down w; wait 0.4; key space; wait 1.0; up w", 2.5),    # facing a low wall: a vault, mask 0x20 (round 24)
    "clamber-high": ("down w; wait 0.4; key space; wait 1.4; up w", 3.0),   # facing a ledge at head height: a clamber, mask 0x22 then 0x20
    "toggle-off-on": ("key u; wait 1.0; key u", 1.5),   # U: the mod's toggle key (drive.TOGGLE)
    "toggle-fast": ("key u; wait 0.08; key u; wait 0.08; key u; wait 0.08; key u", 2.0),   # the key is polled once a frame: 0.11 s up, so no press falls between two polls at 30 frames a second
    "ragdoll": ("look 0 900; wait 0.2; key g; wait 0.4; look 0 -900; hold s 0.4", 6.0),
    "death": ("look 0 900; wait 0.2; key g; wait 0.6; key g; wait 0.4; look 0 -900", 9.0),   # the view is put back level for what runs after
}
# Round 26: phases played in full aim by aim.full_aim(): name -> (what is played once the log says full aim: an input
# script, "zoom" for aim.scope_zoom, or None; seconds held after it). aim.verdict() judges the aim with that hold.
AIMED = {
    "aim": (None, 1.5),
    "aim-fire": ("click left 0.5; wait 0.4", 0.3),
    "aim-walk": ("hold w 1.0", 0.3),
    "aim-full": (None, aim.HOLD_S),
    "aim-scope-zoom": ("zoom", aim.ZOOM_HOLD_S),
    "pistol-aim": (None, 1.5),
}
# Round 30: phases played by dive.dive_swap(), judged by dive.verdict().
DIVES = {"dive-swap"}
DRIVEN = set(AIMED) | DIVES   # the phases play() hands to a function that reads the log as it goes
# Round 49: the body is brought to its feet before these (dive.stand_up, before the phase's stretch of the log begins).
# The feel.59 matrix's "dive" landed prone and the dive key of "dive-back" stood the body up: no dive was played, and
# the phase passed on a stand-up.
STAND_FIRST = {"dive", "dive-back", "prone-swap", "stand-up-supine", "stand-up-prone-head"}
# What a phase's own stretch of the log has to say for it to have been played: (a pattern, what its absence means).
_DIVED = (re.compile(r" Motion: action=dive\b"), "no dive in the log (no \"Motion: action=dive\"): the phase did not dive")
_PRONE = (re.compile(r" Motion: action=prone\b"), "the body never lay down (no \"Motion: action=prone\")")
_HEAD = (re.compile(r" Trace: t=\S+ kind=4 "), "no head-camera frame was traced: the view never left the native view")
_FULL_AIM = (re.compile(r" State: aim in\b"), "full aim was not reached (no \"State: aim in\")")
_RELOADED = (re.compile(r" Motion: action=reload\b"), "no native reload began (no \"Motion: action=reload\")")


class _MaskBit:
    """A pattern for NEEDS that a Hold/Return/Drop/Wait line matches where its control mask has `bit`."""
    def __init__(self, bit):
        self.bit = bit

    def search(self, line):
        m = MASK.search(line)
        return bool(m and int(m[1], 16) & self.bit)


# Round 55C: a clamber is played where the log's control mask says a traversal (0x20). Soak 67-A #212 "clamber-high"
# never had it (a drop of 0.6 m off an edge and the game's own landing), and the feel.63 matrix's clamber-low and
# clamber-high passed with mask 0 only: no ledge was walked to first, and nothing was climbed.
_TRAVERSED = (_MaskBit(0x20), "no traversal in the log (no control mask with 0x20): nothing was vaulted or climbed")
_STIMMED = (_MaskBit(0x40), "no stim in the log (no control mask with 0x40)")
NEEDS = {"dive": [_DIVED], "dive-back": [_DIVED], "prone-swap": [_PRONE, _HEAD], "aim-swap": [_FULL_AIM, _HEAD],
         "stand-up-supine": [_DIVED, _PRONE, _HEAD], "stand-up-prone-head": [_PRONE, _HEAD],
         "clamber-low": [_TRAVERSED], "clamber-high": [_TRAVERSED], "stim": [_STIMMED],
         "reload": [_RELOADED], "pistol-reload": [_RELOADED]}
# Round 39: phases judged on the traced eye and its slide along the view (reload_slide).
RELOADS = {"reload", "pistol-reload"}
SLIDE_M = 0.05      # the eye's offset from the root along the level view may change by this much ...
SLIDE_MS = 500.0    # ... within this (a reload's edge is 75 ms; the user's slowest, R2, 0.4 s) ...
ROOT_STILL_M = 0.02 # ... where the root moved less than this in the same time
# Round 44: phases judged on the eye against the head node too (behind_head).
THROWS = {"grenade", "grenade-held", "stratagem-menu"}
FRONT_M = 0.05      # the least in front of the head node an eye shown on foot may be, along the level view
# Round 49g: phases judged at the landing too (landings).
VAULTS = {"jump-vault", "clamber-low", "clamber-high"}
STATIONARY_SWAPS = {"swap-secondary", "swap-support", "swap-primary", "quick-swaps"}
TRAVERSAL = 0x20       # the control mask's bit of a vault or a clamber (replay.py TRAVERSAL)
LAND_DROP_M = 0.15     # a landing: the root this far down in one native frame (seen: 0.18 to 0.29) ...
LAND_AFTER_MS = 250.0  # ... no longer after the last frame under a traversal mask than this (seen: 66 to 101 ms)
LAND_FRAMES = 2        # its frames: the one in which the drop reaches the rig eye, and the next
LAND_M = 0.05          # the eye shown may go this much further than the root in such a frame, or against it
LAND_STEP_M = 0.10     # and in the drop frame itself, its raw vertical step may be this much at most (logged: 0.089)
MASK_AT = re.compile(r"^(\d+):(\d+):(\d+)\.(\d+) (?:Hold|Return|Drop|Wait): .*?\bmask=([0-9a-fA-F]+)")
LOCK = re.compile(r"Lock: \+(\d+) frames held \(\+(\d+) in another camera, kind now (\d+)\), \+(\d+) missed \(kind (\d+), helper error (\d+)\), largest kick ([\d.]+)")
CUT = re.compile(r"Cut: largest camera jump ([\d.]+) m")
MASK = re.compile(r" (?:Hold|Return|Drop|Wait): .*?\bmask=([0-9a-fA-F]+)")
STYLE = re.compile(r"^(\d+:\d+:\d+\.\d+) Camera style: (\w+)")
POP_M = 0.06   # the presented eye's step may change by this much between two frames (30 a second in the harness)
# Round 49
TURN_DEG = 10.0      # a frame of another camera kind than the one before may turn the view this much, without the mouse
VEIL_STEP_M = 0.05   # the veil's move may change by this much from one frame to the next, after the frame it opens in ...
VEIL_OUT_MS = 300.0  # ... or by the steepest frame of its own let-out where that is more: 1.5 times the veil's largest move
                     # over this time (src/camera_helper.h TFP_CAMERA_VEIL_LET_OUT_MS, rest to rest). The LAS-5 Scythe's
                     # 0.32 m is let out at 0.053 m a frame at 30 frames a second; that is the let-out, not a flick
VEIL_OPEN_M = 0.40   # the most the veil may move the eye in the frame it opens in: the most it is built to move at all
                     # (src/camera_helper.h TFP_CAMERA_VEIL_MOST)
# Round 55C
CONTEXT_MS = 500.0     # an action's stretch is judged with the traced frames of this long before it, as context only
CONTEXT_LINES = 600    # of the log before the stretch, the lines read for them (a trace window is 0.5 s)
CONTEXT_BYTES = 1 << 18
FALL_M = 1.0           # a fall: the root this far down in one native frame (soak 67-A #216: 1.109 m at 11:24:25.191)
FALL_HELD_M = 0.08     # ... and the most the eye shown may have beyond the body in its landing frame and still be the
                       # body's: the largest honest hold in the logs is 0.0603 m (67-A #216 at 11:24:25.257, the only
                       # fall landing in all 49 soak logs), with a third for margin. A filter snap past this fails


def over(m, bound):
    """Round 55C: a measure as printed beside its bound: three places, or as many more (to six) as it takes to tell it
    from the bound, so that what is over is not printed at the bound (soak 68-C #83: "opened 0.400 m (over 0.40)" was
    0.40021). The judges compare the unrounded measures; only the print is at issue."""
    for places in range(3, 7):
        text = f"{m:.{places}f}"
        if text != f"{bound:.{places}f}":
            return text
    return text


def context_rows(before, rows):
    """Round 55C: the traced frames of the log lines `before` a stretch (the stretch's own frames: `rows`) that it is
    judged with: those of the CONTEXT_MS before its first frame, each marked "context". They are never judged
    themselves (no frame of them is listed or fails anything); they are what the stretch's first frames are measured
    against. Until round 55 a stretch's first two frames were measured against nothing, and a root's change of step a
    frame before the stretch was not seen: soak 68-C #20 (crouch) read 0.117 m at 11:29:46.404 as the eye's own, a
    frame after the root's change of 0.119 m, which is the body's own with that frame."""
    if not before or not rows:
        return []
    import trace as trace_reader
    first = min(r["tick"] for r in rows)
    out = [r for r in trace_reader.frames(list(before)[-CONTEXT_LINES:]) if first - CONTEXT_MS <= r["tick"] < first]
    for r in out:
        r["context"] = True
    return out


def lines_before(path, offset, size=CONTEXT_BYTES):
    """The whole lines of the log `path` in the `size` bytes before `offset` (where a stretch begins): its context."""
    try:
        with open(path, "rb") as handle:
            start = max(0, offset - size)
            handle.seek(start)
            text = handle.read(offset - start).decode(errors="replace").splitlines()
    except OSError:
        return []
    return text[1:] if start else text


def log_path():
    sessions = sorted((HF / "logs/sessions").iterdir(), key=lambda p: p.stat().st_mtime)
    return sessions[-1] / "mod-goose.true-first-person.log"


GAP_MS = 80   # two traced frames further apart than this are not consecutive (30 frames a second in the harness)
OWN_M = 0.03  # under this carried in both frames, and the wanted eye making 0.8 of the change itself: the eye's own


def _sub(a, b):
    return [x - y for x, y in zip(a, b)]


def _length(v):
    return sum(x * x for x in v) ** 0.5


def camera_styles(lines):
    """Every "Camera style:" line of `lines`: (its stamp, the style). The mod writes one at the start and at every change."""
    return [(m[1], m[2]) for m in map(STYLE.match, lines) if m]


def style_in_force(lines):
    """The style after the last of `lines`, or None where they say none."""
    found = camera_styles(lines)
    return found[-1][1] if found else None


def style_header(lines):
    """The first line of a run's output, from the log up to where the run begins."""
    found = camera_styles(lines)
    if not found:
        return "camera style: not in the log (a build before the camera styles, or the log's start is missing)"
    return f"camera style: {found[-1][1]} (the log's line of {found[-1][0]})"


def style_changes(lines):
    """One line for every "Camera style:" line inside a stretch of a run."""
    return [f"camera style from here: {style} (the log's line of {stamp})" for stamp, style in camera_styles(lines)]


def style_summary(start, lines):
    """The summary's line: the style at the run's start (None: not known) and every other style its log has."""
    names = [(None, start)] if start else []
    for stamp, style in camera_styles(lines):
        if not names or names[-1][1] != style:
            names.append((stamp, style))
    if not names:
        return "camera style: not in the log"
    if len(names) == 1:
        return f"camera style: {names[0][1]} throughout" if names[0][0] is None else f"camera style: {names[0][1]} from {names[0][0]} (not in the log before)"
    text = ", then ".join(style if stamp is None else f"{style} from {stamp}" for stamp, style in names)
    return f"camera style: {text}: NOT ONE STYLE, judge the stretches apart"


def whose_counts(pops):
    """How many of the listed frames are whose: own, filter, body, veil (round 19); along: those of the eye's own that
    lie along the view."""
    counts = {"own": 0, "filter": 0, "body": 0, "veil": 0, "stance": 0, "launch": 0, "along": 0}
    for p in pops:
        counts[p["whose"]] += 1
        counts["along"] += _along_named(p)
    return counts


def _along_named(p):
    """The eye's own, at or over POP_M along the view and under it across: what the arm drive's written socket did to
    the eye until round 13 (the game seats the eye by the socket, and the socket moved along the view)."""
    return p["whose"] == "own" and p.get("along") is not None and p["along"] >= POP_M and p["across"] < POP_M


def _shown(row):
    """The eye shown in a frame: the row's eye plus the helmet veil's move of it (round 19; trace.frames "veil")."""
    veil = row.get("veil")
    return [e + v for e, v in zip(row["eye"], veil)] if veil else row["eye"]


def _veil(row):
    return _length(row["veil"]) if row.get("veil") else 0.0


def measure(rows, stance=True, launch=None):
    """One dict for every three consecutive frames of `rows` (trace.frames), named for the third:
      shown    how much the presented eye's step changed, as a vector: |(c-b) - (b-a)|. The presented eye is the eye
               shown: the row's eye plus veil= where the line has it (round 19: the helmet veil moved the eye handed
               to the game up to 0.32 m forward for a frame or two at a leave of the native view, after the row was
               written, and no judge saw it)
      lengths  the same by the lengths of the two steps, ||c-b| - |b-a||: the measure until round 10 (2026-11-24).
               It does not see a change of direction: 0.04 m forwards and then 0.04 m back is 0.08 m and counted 0;
               the arc of 08:12:09.5 in the Stable soak of that day, eight frames of 0.07 to 0.10 m, read as one 0.100.
      wanted   the same vector change of the wanted eye; root: of the body root
      body     what was taken off for the body's own change of step (0: nothing)
      after    how many frames after the root's that is: 0 (with the root), 1 (with the rig eye), None (nothing)
      beyond   shown less that: what is judged against POP_M
      whose    "body" (shown is POP_M or more and beyond is not), "veil" (one of the three frames was moved by the
               veil, and the same measure of the eye before it is under POP_M: the veil's alone), "own" (the wanted eye
               makes 0.8 of it, of the eye before the veil where the veil moved one of the frames, and under OWN_M is carried: the eye's own start or stop, the filter did nothing),
               "filter" (anything else), or None under POP_M
      veil     the largest move of the veil in the three frames (m; 0: none)
      bare     the eye's own measure: beyond, of the eye before the veil (the same as beyond where the veil moved none
               of the three frames). The eye's largest is taken from it, the veil's from the beyond of its own frames.
      along, across  the vector that is judged (the shown eye's change, less the body's where that is taken off) split
               along the third frame's view= and across it; None where the line has no view=. Printed, and "the eye's
               own" is named "along the view" where that is where it lies. Nothing is excused or counted otherwise
               for it (round 13).
    The body's own: a climb lifts the root 1.2 m in eight frames, its step 0.03, 0.13, 0.29, 0.38, 0.30, 0.15, 0.02 m
    (the vaults of that soak, 5 of 5 flagged at 0.09 to 0.17 m), and the rig eye is the root a frame late: the game's
    own lag, in every native frame. The eye moves with the body and no more; a camera fixed to a body shows it
    whatever the mod does. So where the root's own step changes by POP_M or more, that vector is taken off the shown
    eye's change in the frame in which the body's lunge reaches the eye, which is one of two (round 11):
      the root's own frame, where the wanted eye makes that change (to 0.03 m or half of it) in that frame (the head
      camera) or the next (the rig eye): the shown eye went with the root;
      the frame after the root's, where the wanted eye makes that change in that same frame: the shown eye went with
      the rig eye.
    One change of the root is taken off in one frame only, and only frames over POP_M ask for one. A frame whose
    own wanted eye makes the change comes before one whose wanted eye makes it a frame later; then the better fit;
    of two that fit alike the root's own frame. Round 10 looked for the wanted eye a
    frame either side of the frame judged, whichever frame the root's change was from, and let both frames have the
    one change: an eye that took the body's lunge and lurched as far again in the next frame read as 0.05 m, and an
    eye given the root's change a frame after the wanted eye had made it (R2: 08:34:07.181 in the Bodycam soak, 0.55 m
    carried) read as the body's. That eye has nothing taken off now, nor one that moves a frame before the root does.
    Not where the root's change is under POP_M: a marginal step is not argued down by a few centimetres of the
    root. And not where the wanted eye does not make it (the head camera of a body checked in a dive: the root
    stops, the head goes on, and an eye slowed with the root is the filter's doing). Rows without "root=" (before
    0.6.0-feel.38) have nothing taken off.
    What this lets through: a step the filter makes in the very frame the body's lunge reaches the eye, of that
    lunge's size and way (within POP_M), and no other that frame or the next. And the body itself: in a native frame
    the rig eye is given the root's change a frame after the root, by the game; where the shown eye makes it with the
    rig eye that is the body's, whatever was carried. What the body did stays in view as "body" in every line.
    Round 49, whose "stance" (with `stance`; tools/harness/stance.py): a frame that is the eye's own, in which the
    filter did nothing, and which is the first of the game's stance ramp (prone to standing or back: the eye against
    the root at 1.6 m/s from its first frame) with the root's own change of step of the frame before, under POP_M,
    on top. That change is taken off as the body's is (body, after 1), what is left (beyond, bare) is under POP_M,
    and the frame is printed and not counted. matrix.judge leaves the class out of a reload phase.
    Round 55C, whose "launch" (with `launch`, dive.launch_marks of the log; tools/harness/dive.py launch): a frame that
    is the eye's own and the game's dive launch, an untouched native frame one or two frames after the root leaves its
    run (the dive's Motion line), the root's own change under POP_M. Printed and not counted; the class is left out
    wherever the stance class is (a reload).
    Round 55C, a fall landing: a frame that would be the filter's or the eye's own, one to two frames after the root
    went FALL_M or more down in one native frame, where the body's lunge was taken off, the wanted eye less that lunge
    is under POP_M (the game's own eye went with the body) and what the eye shown has beyond the body is no more than
    the filter's hold of that frame (carried) and under FALL_HELD_M: whose "body", fall the drop, held what the filter
    held. Soak 67-A #216:
    the root 1.109 m down at 11:24:25.191, a hold's end opened the window at 11:24:25.257 and the frame read as the
    filter's 0.929 m, 0.060 beyond the body with 0.060 carried and the wanted eye 0.022.
    Round 55C: untouched says the frame and the two it is measured across are untouched native frames (stance._untouched:
    kind 6, nothing looked for, taken up but "root" or carried, the wanted eye the eye shown, no veil): the mod had no
    part in them (soak.moved).
    Rows marked "context" (context_rows) are measured against and never judged themselves.
    Each dict also has at (the frame's own time), written (the stamp of its line) and tick (the helper's clock: what
    tells two frames apart; frames from before an edge are all written with it, under one stamp)."""
    import dive as dive_launch
    import stance as stance_ramp
    changes = {}
    for i in range(2, len(rows)):
        a, b, c = rows[i - 2:i + 1]
        if not (0 < b["tick"] - a["tick"] <= GAP_MS and 0 < c["tick"] - b["tick"] <= GAP_MS):
            continue
        one, two = _sub(_shown(b), _shown(a)), _sub(_shown(c), _shown(b))
        change = {"eye": _sub(two, one), "lengths": abs(_length(two) - _length(one)), "wanted": None, "root": None,
                  "bare": _sub(_sub(c["eye"], b["eye"]), _sub(b["eye"], a["eye"])), "veil": max(_veil(a), _veil(b), _veil(c))}
        for key in ("wanted", "root"):
            if a[key] and b[key] and c[key]:
                change[key] = _sub(_sub(c[key], b[key]), _sub(b[key], a[key]))
        changes[i] = change
    fits = []
    for i, change in changes.items():
        if _length(change["eye"]) < POP_M:
            continue
        for j, k in ((i, i), (i - 1, i), (i, i + 1)):   # the root's change of frame j with the wanted eye's of frame k
            root = changes.get(j, {}).get("root")
            wanted = changes.get(k, {}).get("wanted")
            if not root or not wanted or _length(root) < POP_M:
                continue
            off = _length(_sub(wanted, root))
            if off <= max(0.03, 0.5 * _length(root)):
                fits.append((k - i, round(off, 3), i - j, i, j))
    lunge, given = {}, set()   # frame -> the frame of the root's change that is its body's lunge; each given once
    for _, _, _, i, j in sorted(fits):
        if i not in lunge and j not in given:
            lunge[i] = j
            given.add(j)
    found = []
    for i, change in changes.items():
        c, b = rows[i], rows[i - 1]
        if c.get("context"):
            continue
        shown = _length(change["eye"])
        beyond, body, after, judged = shown, 0.0, None, change["eye"]
        bare = _length(change["bare"])   # the same measure of the eye before the veil
        if i in lunge:
            root = changes[lunge[i]]["root"]
            left = _length(_sub(change["eye"], root))
            if left < beyond:
                beyond, body, after, judged = left, _length(root), i - lunge[i], _sub(change["eye"], root)
                bare = min(bare, _length(_sub(change["bare"], root)))
        along = across = None
        view = c.get("view")
        if view and _length(view) > 0.5:
            along = abs(sum(x * y for x, y in zip(judged, view))) / _length(view)
            across = max(0.0, beyond * beyond - along * along) ** 0.5
        wanted = _length(change["wanted"]) if change["wanted"] else None
        whose = None
        if shown >= POP_M:
            if beyond < POP_M:
                whose = "body"
            elif change["veil"] > 0 and bare < POP_M:
                whose = "veil"
            elif wanted is not None and wanted >= 0.8 * (bare if change["veil"] > 0 else shown) and b["carried"] < OWN_M and c["carried"] < OWN_M:
                whose = "own"
            else:
                whose = "filter"
        if whose == "own" and stance:   # round 49: the game's stance ramp with the root's small change of step on top
            ramp = stance_ramp.ramp(rows, i, shown, POP_M)
            if ramp:
                whose, beyond, body, after, bare = "stance", ramp[0], ramp[1], 1, min(bare, ramp[0])
                along = across = None   # they were split from the whole change, not from what is left
        if whose == "own" and stance and launch and dive_launch.launch(rows, i, shown, change["root"] and _length(change["root"]), launch, POP_M):
            whose = "launch"   # round 55C: the game's dive launch, an untouched native frame
        fall = held = None
        if whose in ("filter", "own") and after is not None and change["wanted"]:
            drop = _fall(rows, i)
            game = _length(_sub(change["wanted"], changes[lunge[i]]["root"]))
            if drop is not None and game < POP_M and beyond <= c["carried"] + stance_ramp.NOTHING_M and beyond < FALL_HELD_M:
                whose, fall, held, beyond, bare = "body", drop, beyond, game, game   # round 55C: a fall landing
        found.append({"at": c["at"], "written": c["written"], "tick": c["tick"], "kind": c["kind"], "looked": c["looked"], "taken": c["taken"], "carried": c["carried"], "shown": shown,
                      "lengths": change["lengths"], "wanted": wanted, "root": _length(change["root"]) if change["root"] else None,
                      "body": body, "after": after, "beyond": beyond, "whose": whose, "along": along, "across": across,
                      "veil": change["veil"], "bare": bare, **({"fall": fall, "held": held} if fall is not None else {}),
                      "untouched": all(stance_ramp._untouched(r) for r in rows[i - 2:i + 1])})   # round 55C: soak.moved
    return found


def _fall(rows, i):
    """Round 55C: the root's drop (m, signed) where it went FALL_M or more down in one native frame, in frame i or one
    or two frames before it (the drop, the rig eye a frame late, the stop); None otherwise."""
    for d in range(max(1, i - 2), i + 1):
        a, b = rows[d - 1], rows[d]
        if a["kind"] == 6 and b["kind"] == 6 and a.get("root") and b.get("root") and 0 < b["tick"] - a["tick"] <= GAP_MS:
            if b["root"][2] - a["root"][2] <= -FALL_M:
                return b["root"][2] - a["root"][2]
    return None


def mask_lines(lines):
    """[(ms of the day, mask)] of every Hold, Return, Drop and Wait line of `lines`, in their order."""
    out = []
    for line in lines:
        m = MASK_AT.match(line)
        if m:
            out.append((((int(m[1]) * 60 + int(m[2])) * 60 + int(m[3])) * 1000 + int(m[4]), int(m[5], 16)))
    return out


def _at_ms(at):
    h, m, sec = at.split(":")
    return (int(h) * 60 + int(m)) * 60000 + round(float(sec) * 1000)


def beyond_body(shown, body):
    """How far a step of the eye shown lies outside what the body itself did in that frame, both signed and along one
    axis: 0 anywhere between standing still and the body's own step, otherwise what it goes further than the body, or
    against it."""
    return max(0.0, shown - max(0.0, body), min(0.0, body) - shown)


def landings(rows, masks):
    """Round 49g: the landings in `rows` (trace.frames) and what the eye showed at each. A landing is a native frame
    (kind 6, and the frame before it) in which the body root goes LAND_DROP_M or more down, with the control mask
    known and no longer a traversal's (`masks`: mask_lines) and a traversal mask no more than LAND_AFTER_MS before.
    Its frames are the LAND_FRAMES after it that are consecutive native frames: the rig eye is the root a frame late,
    so the drop reaches the eye in the first, and the root is on its way back up by then. For each: shown, the raw
    vertical step of the eye shown (the row's eye plus the veil's move) from the frame before, signed; body, the
    root's in the same frame; beyond, beyond_body of the two. Not the change of step, and nothing taken off for the
    body: an eye that goes down 0.26 m in the frame in which the root comes up 0.11 m is 0.26 m beyond the body's,
    whoever made it. The drop frame itself is measured too (dropped: {at, tick, shown, body}): there the eye is not
    given the drop yet, so its raw vertical step is judged alone, against LAND_STEP_M, not against the root's (an eye
    that follows the root with no lag is beyond_body 0 in every frame). Returns [{at, tick, drop, dropped, frames:
    [{at, tick, shown, body, beyond}]}]; a landing whose frames were not traced has none."""
    times = [t for t, _ in masks]
    out = []
    for i in range(1, len(rows)):
        a, c = rows[i - 1], rows[i]
        if c.get("context") or a["kind"] != 6 or c["kind"] != 6 or not a.get("root") or not c.get("root") or not 0 < c["tick"] - a["tick"] <= GAP_MS:
            continue   # (round 55C: a drop in the context frames is the stretch before's)
        drop = c["root"][2] - a["root"][2]
        if drop > -LAND_DROP_M:
            continue
        at = _at_ms(c["at"])
        n = bisect.bisect_right(times, at + 2)   # a frame's Hold line is written a millisecond before or after its Trace line
        if not n or masks[n - 1][1] & TRAVERSAL or at - times[n - 1] > LAND_AFTER_MS:
            continue
        if not any(mask & TRAVERSAL for _, mask in masks[bisect.bisect_left(times, at - LAND_AFTER_MS):n]):
            continue
        frames = []
        for k in range(i + 1, min(i + 1 + LAND_FRAMES, len(rows))):
            p, r = rows[k - 1], rows[k]
            if r["kind"] != 6 or not r.get("root") or not 0 < r["tick"] - p["tick"] <= GAP_MS:
                break
            shown, body = _shown(r)[2] - _shown(p)[2], r["root"][2] - p["root"][2]
            frames.append({"at": r["at"], "tick": r["tick"], "shown": shown, "body": body, "beyond": beyond_body(shown, body)})
        dropped = {"at": c["at"], "tick": c["tick"], "shown": _shown(c)[2] - _shown(a)[2], "body": drop}
        out.append({"at": c["at"], "tick": c["tick"], "drop": drop, "dropped": dropped, "frames": frames})
    return out


def landing_lines(found):
    """One line for every landing of `found` (landings): the drop and the eye's raw vertical step in the drop frame
    (over LAND_STEP_M: a snap), the raw vertical step shown in each of its frames beside the body's own, the largest
    beyond it, and whether that is over LAND_M."""
    out = []
    for landing in found:
        text = f"landing {landing['at']} (the root {landing['drop']:+.3f} m in one frame"
        dropped = landing.get("dropped")
        if dropped:
            text += f", the eye shown {dropped['shown']:+.3f}"
            if abs(dropped["shown"]) > LAND_STEP_M:
                text += f", over {LAND_STEP_M:.2f}: a snap of the view in the drop frame"
        text += "): "
        if not landing["frames"]:
            out.append(text + "not measured (no native frame traced after it)")
            continue
        worst = max(landing["frames"], key=lambda f: f["beyond"])
        text += "; ".join(f"{f['at']} shown {f['shown']:+.3f} m, the body's own {f['body']:+.3f}" for f in landing["frames"])
        text += f": {worst['beyond']:.3f} m beyond the body's own"
        out.append(text + (f", over {LAND_M:.2f}: a snap of the view at the landing" if worst["beyond"] > LAND_M else ""))
    return out


def _degrees(u, v):
    """The angle between two directions, degrees. From the cross product too: the rows carry four places, and the arc
    cosine of a dot product of two such vectors reads 0.8 degrees between a direction and itself."""
    cross = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
    return math.degrees(math.atan2(_length(cross), sum(x * y for x, y in zip(u, v))))


def turn_snaps(rows):
    """Round 49: every frame of `rows` (trace.frames) whose kind differs from the frame before it (GAP_MS apart at
    most), where both say which way they were shown (turn=): [{at, tick, kind, before, degrees}], whatever the angle.
    The judge fails those over TURN_DEG."""
    out = []
    for a, b in zip(rows, rows[1:]):
        if b.get("context") or a["kind"] == b["kind"] or not (0 < b["tick"] - a["tick"] <= GAP_MS) or not a.get("turn") or not b.get("turn"):
            continue
        out.append({"at": b["at"], "tick": b["tick"], "kind": b["kind"], "before": a["kind"], "degrees": _degrees(a["turn"], b["turn"])})
    return out


def veil_faults(rows, excused=None):
    """Round 49, the veil's bound: (the largest move of an opening frame, its row or None, [fault]). A fault is
    {at, tick, what, m, shown}: what "opening" (the first veiled frame moved the eye more than VEIL_OPEN_M), "step"
    (the veil's move changed by more than the bound from the frame before, after the opening frame: the let-out too,
    and a veil that fell to nothing in one frame) or "cut" (the same where the frame is a native one: the native view
    cut a move that was not let out). The bound: VEIL_STEP_M, or the steepest frame of the let-out of the largest move
    the veil has had since it opened (1.5 times it over VEIL_OUT_MS, for the time between the two frames) where that
    is more. Frames more than GAP_MS apart are not neighbours: the first veiled frame after a pause is an opening.
    Round 55C: a step or a cut is judged on the eye shown too (shown: how far the eye shown moved against the body root
    in that frame, its step less the root's). The veil's change of move is what it adds to that, so where the eye
    shown moved no more than the bound against the body, the eye before the veil made the change up: no fault, it goes
    to `excused` (a list, where given) instead. Soak 68-C #196: the veil let out 0.053 and 0.054 m a frame while THE
    PUSH (clear= 0.316 to 0.319) brought the eye forward as much; the root stood still and the eye shown moved 0.003 and
    0.006 m. Where a row has no root the veil's change alone is judged, as before. Rows marked "context"
    (context_rows) are followed and never judged."""
    largest, where, faults = 0.0, None, []
    zero = [0.0, 0.0, 0.0]
    before, peak = None, 0.0
    for row in rows:
        near = before is not None and 0 < row["tick"] - before["tick"] <= GAP_MS
        was = (before.get("veil") or zero) if near else zero
        now = row.get("veil") or zero
        judged = not row.get("context")
        if _length(now) > 0 and _length(was) == 0:
            peak = _length(now)
            if judged and peak > largest:
                largest, where = peak, row
            if judged and peak > VEIL_OPEN_M:
                faults.append({"at": row["at"], "tick": row["tick"], "what": "opening", "m": peak, "shown": None})
        elif _length(was) > 0:
            change = _length(_sub(now, was))
            bound = max(VEIL_STEP_M, 1.5 * peak * (row["tick"] - before["tick"]) / VEIL_OUT_MS)
            if judged and change > bound + 1e-6:   # (the rows carry five places)
                shown = None
                if row.get("root") and before.get("root"):
                    shown = _length(_sub(_sub(_shown(row), _shown(before)), _sub(row["root"], before["root"])))
                fault = {"at": row["at"], "tick": row["tick"], "what": "cut" if row["kind"] == 6 else "step", "m": change, "shown": shown}
                if shown is not None and shown <= bound + 1e-6:
                    if excused is not None:
                        excused.append({**fault, "bound": bound})
                else:
                    faults.append(fault)
            peak = max(peak, _length(now))
        before = row
    return largest, where, faults


def describe(result):
    """What a soak or matrix line says of the jump: the figure judged, the body's own beside it, the old figure."""
    if not result.get("from_trace"):
        return "not traced" if not result.get("judged") else f"jump {result['largest_jump_m']:.3f} m"
    if not result["judged"]:
        return "no frames traced"
    text = f"jump {over(result['largest_jump_m'], POP_M)} m"
    if result["body_m"] >= POP_M:
        text += f" (body {result['body_m']:.3f})"
    if result.get("largest_veil_m"):
        text += f" (veil {result['largest_veil_m']:.3f} not counted)"
    if result.get("stance_frames"):
        text += f" (stance ramp {result['stance_frames']}, largest {result['largest_stance_m']:.3f} shown, not counted)"
    if result.get("launch_frames"):   # round 55C
        text += f" (dive launch {result['launch_frames']}, largest {result['largest_launch_m']:.3f} shown, not counted)"
    text += f" [by lengths {result['by_lengths_m']:.3f}]"
    if result.get("largest_float_m"):
        text += f" float {result['largest_float_m']:.3f} m ({result['float_at']})"
    if "slide_m" in result:
        text += f" slide {result['slide_m']:.3f} m"
    if result.get("turn_deg"):
        text += f" turn {result['turn_deg']:.1f} deg at a change of camera ({result['turn_at']})"
    if result.get("veil_open_m"):
        text += f" veil opened {result['veil_open_m']:.3f} m"
    if result.get("landings"):
        text += f" landing {result['landing_step_m']:+.3f} m shown in a frame, {result['landing_m']:.3f} beyond the body's"
        text += f" ({result.get('landing_drop_m', 0.0):.3f} in the drop frame)"
    return text


def pop_lines(result, indent="       "):
    """One line for every frame at or over POP_M: when (the frame's own time, and the stamp of its line where that
    is another: frames from before an edge are written with it), what the eye did, how much of what is judged lies
    along the view and across it (where the line says which way the view pointed), whose it is."""
    out = []
    for p in result.get("pops", []):
        body = "the body's own" + {0: "", 1: " a frame after the root, with the wanted eye"}.get(p.get("after"), "") + ", not counted"
        if p.get("fall") is not None:   # round 55C
            body = (f"the body's own: a fall landing (the root {p['fall']:+.3f} m in one frame; the game's eye went with it, the filter "
                    f"held {p['held']:.3f} of it), not counted")
        who = {"body": body, "own": "the eye's own, along the view" if _along_named(p) else "the eye's own (nothing carried)", "filter": "the filter's",
               "veil": "the veil's (the eye moved in front of the head at a leave of the native view)",
               "stance": "the game's stance ramp begun on the root's own change of step, not counted",
               "launch": "the game's dive launch (an untouched native frame), not counted"}[p["whose"]]
        split = "" if p.get("along") is None else f" (along the view {p['along']:.3f}, across {p['across']:.3f})"
        if p.get("veil"):
            split += f", veil {p['veil']:.3f}"
        wanted = "-" if p["wanted"] is None else f"{p['wanted']:.3f}"
        root = "-" if p["root"] is None else f"{p['root']:.3f}"
        when = p["at"] if p.get("written", p["at"]) == p["at"] else f"{p['at']} (written {p['written']})"
        out.append(f"{indent}{when} kind {p['kind']} looked {'-' if p['looked'] is None else p['looked']} taken {p['taken']}: shown {p['shown']:.3f} m "
                   f"(by lengths {p['lengths']:.3f}), wanted {wanted}, root {root}, carried {p['carried']:.3f}, beyond the body {p['beyond']:.3f}{split}: {who}")
    return out


def _level_forward(row):
    """The shown eye's offset from the root along the row's level view (the view's horizontal part as a unit); None
    without a root or a view."""
    view, root = row.get("view"), row.get("root")
    if not view or not root:
        return None
    length = (view[0] ** 2 + view[1] ** 2) ** 0.5
    if length < 0.5:
        return None
    eye = _shown(row)
    return ((eye[0] - root[0]) * view[0] + (eye[1] - root[1]) * view[1]) / length


def reload_slide(rows):
    """(the largest slide, the row it ends at): the change of the eye's offset from the root along the level view
    between two traced frames at most SLIDE_MS apart, the root within ROOT_STILL_M of where it was. Summed over the
    frames between, so a slide made of steps that are each under the jump limit is seen whole. (0.0, None) where no
    two frames have a root and a view."""
    best, where = 0.0, None
    known = [(row, _level_forward(row)) for row in rows]
    known = [(row, f) for row, f in known if f is not None]
    for j, (b, fb) in enumerate(known):
        for i in range(j - 1, -1, -1):
            a, fa = known[i]
            if b["tick"] - a["tick"] > SLIDE_MS:
                break
            if _length(_sub(b["root"], a["root"])) >= ROOT_STILL_M:
                continue
            if abs(fb - fa) > best:
                best, where = abs(fb - fa), b
    return best, where


_ROW = re.compile(r"^(\d+):(\d+):(\d+)\.(\d+) Trace: .*? kind=(\d+) eye_world=\(([-\d. ]+)\).*? source=(\w+) root=\(([-\d. ]+)\) axes=\(([-\d. ]+)\)")
_TICK = re.compile(r" tick=([\d.]+)")
_OFF_FOOT = re.compile(r" off_foot=(\d)")
_VIEW = re.compile(r" view=\(([-\d. ]+)\)")
_VEIL = re.compile(r" veil=\(([-\d. ]+)\)")
_VEIL_HEAD = re.compile(r" veil_head=\((-?[\d.]+) (-?[\d.]+)\)")
_HEAD_SHOWN = re.compile(r" head_shown=\((-?[\d.]+) (-?[\d.]+)\)")


def behind_head(lines):
    """Round 44: every head-camera frame (kind 4, source head) of a body on foot (off_foot=0) measured against the head
    node: how far the eye shown (eye_world + veil) was in front of it along the level view. head_shown= says it for
    the frame; without it the head is where the last veiled row (veil_head=, the head from the eye before the veil) put
    it, carried in the body root's frame until the next native frame (estimated); a frame with neither is not measured.
    Rows are taken once each, in the order of their tick. Returns {frames, measured, estimated, behind, least_m,
    least_at}: behind, the frames under FRONT_M; least_m, the least in front (None where nothing was measured)."""
    rows, seen = [], set()
    for line in lines:
        m = _ROW.match(line)
        tick = _TICK.search(line)
        if not m or not tick or tick[1] in seen:
            continue
        seen.add(tick[1])
        nums = lambda text: [float(x) for x in text.split()]
        off, view, veil = _OFF_FOOT.search(line), _VIEW.search(line), _VEIL.search(line)
        vh, hs = _VEIL_HEAD.search(line), _HEAD_SHOWN.search(line)
        rows.append({"tick": float(tick[1]), "at": line[:12], "kind": int(m[5]), "head": m[7] == "head", "eye": nums(m[6]), "root": nums(m[8]),
                     "axes": nums(m[9]), "off_foot": int(off[1]) if off else 0, "view": nums(view[1]) if view else None,
                     "veil": nums(veil[1]) if veil else [0.0, 0.0, 0.0], "veil_head": (float(vh[1]), float(vh[2])) if vh else None,
                     "head_shown": (float(hs[1]), float(hs[2])) if hs else None})
    rows.sort(key=lambda r: r["tick"])
    out = {"frames": 0, "measured": 0, "estimated": 0, "behind": 0, "least_m": None, "least_at": None}
    local = None   # the head in the root's frame, from the last veiled row
    for r in rows:
        if r["kind"] != 4 or not r["head"]:
            local = None
            continue
        if r["off_foot"] or not r["view"] or len(r["axes"]) != 9:
            continue
        n = (r["view"][0] ** 2 + r["view"][1] ** 2) ** 0.5
        if n < 1e-3:
            continue
        h = (r["view"][0] / n, r["view"][1] / n)
        shown = [e + v for e, v in zip(r["eye"], r["veil"])]
        out["frames"] += 1
        a = r["axes"]
        if r["veil_head"] is not None:
            ahead, up = r["veil_head"]
            head = [r["eye"][0] + h[0] * ahead, r["eye"][1] + h[1] * ahead, r["eye"][2] + up]
            d = _sub(head, r["root"])
            local = [sum(d[c] * a[k * 3 + c] for c in range(3)) for k in range(3)]
        if r["head_shown"] is not None:
            front = -r["head_shown"][0]
        elif local is not None:
            head = [r["root"][c] + sum(local[k] * a[k * 3 + c] for k in range(3)) for c in range(3)]
            front = (shown[0] - head[0]) * h[0] + (shown[1] - head[1]) * h[1]
            out["estimated"] += r["veil_head"] is None   # the veiled row's own head is the row's
        else:
            continue
        out["measured"] += 1
        if front < FRONT_M:
            out["behind"] += 1
        if out["least_m"] is None or front < out["least_m"]:
            out["least_m"], out["least_at"] = front, r["at"]
    return out


def reloading(name, script):
    """Whether an action is judged without the stance class (tools/harness/stance.py): a phase of RELOADS, or any
    script that presses the reload key (the ammo check, aim-scope-zoom, the lever phases that end on a reload and the
    soak's overlaps with a reload in them). Every caller asks this (phase_judge, soak.judged, phases_levers.py), so a
    phase is never judged with the class while its script holds the reload key."""
    return name in RELOADS or bool(re.search(r"\b(?:key|hold|down) r\b", script))


def phase_judge(name, script, lines, before=()):
    """judge() of one matrix phase's stretch of the log, as main() judges it: the toggle phases as toggles, the reload
    phases' slide (RELOADS), the throws' head (THROWS), the turns of a phase that moves the mouse let off, the stance
    class left out wherever the script presses the reload key (reloading), and the vault phases at their landing.
    `before`: the log before the stretch, its context (round 55C)."""
    result = judge(lines, name.startswith("toggle"), reload=name in RELOADS, throw=name in THROWS, mouse="look" in script,
                   stance=not reloading(name, script), landing=name in VAULTS, before=before)
    draw = result.get("draw_view")
    if name in STATIONARY_SWAPS and draw and draw["eye_jump_m"] > POP_M:
        result["pass"] = False
        result["notes"].insert(0, f"primary draw eye jump {over(draw['eye_jump_m'], POP_M)} m at {draw['eye_jump_at']}")
    return result


def judge(lines, toggles=False, reload=False, throw=False, mouse=False, stance=True, landing=False, before=()):
    """`mouse`: the phase's own script moved the mouse (a "look"): its turns at a change of camera are printed and not
    failed (round 49). `stance`: the stance class may name a frame (round 49g: matrix.reloading says when not), and
    so may the dive launch class (round 55C); `landing`: a vault phase, judged at its landing too. `before`: the log's
    lines before the stretch (round 55C: its traced frames of the CONTEXT_MS before the stretch are what its first
    frames are measured against: context_rows; nothing of them is judged or counted)."""
    held = other = missed = 0
    masks = set()
    kick = jump = 0.0
    kinds, notes = set(), []
    for line in lines:
        m = LOCK.search(line)
        if m:
            held += int(m[1]); other += int(m[2]); kinds.add(int(m[3])); kick = max(kick, float(m[7]))
            if int(m[4]):
                missed += int(m[4]); notes.append(f"missed in kind {m[5]} (helper error {m[6]})")
        m = CUT.search(line)
        if m:
            jump = max(jump, float(m[1]))
        m = MASK.search(line)
        if m:
            masks.add(int(m[1], 16))
        if "Refused" in line or "State: left" in line or "waiting:" in line:
            notes.append(line.split(" ", 1)[-1].strip()[:140])
    refused = any("Refused" in n for n in notes)
    # The Trace lines let the judge use the eye forwarded by the camera helper. The Cut line measures at update,
    # when the camera can still move before the draw. The trace stops half a second after an edge
    # and starts again at the next: frames on either side of such a pause are not neighbours (a dive begun inside one
    # window and over before the next read as 0.12 m), and measure() takes none of them together.
    import dive as dive_launch
    import trace as trace_reader
    rows = trace_reader.frames(lines)
    traced = bool(rows)
    context = list(before)[-CONTEXT_LINES:]
    judged_rows = sorted(context_rows(context, rows) + rows, key=lambda r: r["tick"])   # round 55C
    natives = stance and not reload   # round 49: a reload's eye is never the stance ramp's (tools/harness/stance.py), nor a dive launch's
    marks = dive_launch.launch_marks(context + list(lines)) if natives else None
    if marks:
        for row in judged_rows:
            row["source"] = marks["sources"].get(row["tick"])
    found = measure(judged_rows, stance=natives, launch=marks)
    stances = [f["shown"] for f in found if f["whose"] == "stance"]
    launches = [f["shown"] for f in found if f["whose"] == "launch"]
    veil_m = max([0.0] + [f["beyond"] for f in found if f["whose"] == "veil"])
    if traced:
        # Round 19: the eye's own largest, without the veil's move; the veil's frames have their own largest and do
        # not fail a phase (a soak has some 70 leaves, each with a frame or two the veil moved up to 0.32 m). Round 55C:
        # nor do the game's dive launches.
        jump = max([0.0] + [f["bare"] for f in found if f["whose"] != "launch"])
    floated, float_row = trace_reader.largest_float(rows) if traced else (0.0, None)   # round 24
    ok = held > 0 and missed == 0 and (jump < (POP_M if traced else LIMIT_M) or toggles) and not refused and (floated <= trace_reader.FLOAT_M or toggles)   # the toggle itself is a cut by design
    extra, first = {}, []
    draw_view = trace_reader.draw_view_summary(lines)
    if draw_view["frames"]:
        extra["draw_view"] = draw_view
    # Round 62 check: the eye carried on past the head (trace.past_head: THE CATCH's speed past a head that stopped dead).
    passed = trace_reader.past_head(rows) if traced else []
    extra.update({"past_head": passed, "past_head_m": max([0.0] + [p["most"] for p in passed])})
    for p in passed:
        along = "along the head's way" if p["axis"] == "way" else f"along {p['axis']}"
        first.append(f"the eye went on {p['most']:.3f} m past the head, stopped ({along}, the way the head had gone) for {p['frames']} frames, "
                     f"{p['ms']:.0f} ms ({p['at']} to {p['until']}): over {trace_reader.PAST_M:.2f} m for {trace_reader.PAST_FRAMES} frames and "
                     f"{trace_reader.PAST_RUN_MS:.0f} ms or more" + (": the phase switched the view, not counted" if toggles else ""))
        if not toggles:
            ok = False
    # Round 49: the turn at a change of camera, and the veil's bound.
    snaps = [t for t in turn_snaps(judged_rows) if t["degrees"] > TURN_DEG]
    worst = max(turn_snaps(judged_rows), key=lambda t: t["degrees"], default=None)
    extra.update({"turn_deg": worst["degrees"] if worst else 0.0, "turn_at": worst["at"] if worst else None, "turn_snaps": snaps})
    for t in snaps:
        text = f"the view turned {t['degrees']:.1f} degrees in one frame at the change of camera kind {t['before']} to {t['kind']} ({t['at']})"
        if mouse or toggles:
            first.append(text + ": the phase moved the mouse or switched the view, not counted")
        else:
            ok = False
            first.append(text + f": over {TURN_DEG:.0f} without the mouse")
    excused = []
    opened, opened_row, faults = veil_faults(judged_rows, excused)
    extra.update({"veil_open_m": opened, "veil_open_at": opened_row["at"] if opened_row else None, "veil_faults": faults,
                  "veil_excused": excused})
    for f in faults:
        what = {"opening": f"the veil opened with a move of {over(f['m'], VEIL_OPEN_M)} m (over {VEIL_OPEN_M:.2f})",
                "step": f"the veil's move changed by {over(f['m'], VEIL_STEP_M)} m in one frame (a flick, or a move not let out: over {VEIL_STEP_M:.2f} and over its let-out's steepest)",
                "cut": f"the native view cut a veil move of {over(f['m'], VEIL_STEP_M)} m that was not let out"}[f["what"]]
        if f.get("shown") is not None:
            what += f", the eye shown {f['shown']:.3f} m against the body"
        first.append(f"{what} ({f['at']})")
        if not toggles:
            ok = False
    for f in excused:   # round 55C
        first.append(f"the veil's move changed by {f['m']:.3f} m in one frame and the eye shown moved {f['shown']:.3f} m against the body: "
                     f"the eye before the veil made up the difference (the push), not counted ({f['at']})")
    extra["said"] = list(first)   # the lines of these two judges, for soak.py
    if reload:   # round 39: on the traced eye only, and its slide along the view across the reload's edges
        slide, slide_row = reload_slide(rows)
        extra.update({"slide_m": slide, "slide_at": slide_row["at"] if slide_row else None})   # beside the turn's and the veil's
        if not traced:
            ok = False
            first.append("not traced: a reload phase is judged on the traced eye only")
        elif slide > SLIDE_M:
            ok = False
            first.append(f"the eye slid {slide:.3f} m along the view with the root still (to {slide_row['at']}): a reload's step, summed over its frames")
    if throw:   # round 44: the eye against the head node in the head camera
        head = behind_head(lines)
        extra.update({"head_measured": head["measured"], "head_estimated": head["estimated"], "behind_frames": head["behind"],
                      "front_least_m": head["least_m"], "front_least_at": head["least_at"]})
        if head["behind"]:
            ok = False
            first.append(f"the eye was less than {FRONT_M:.2f} m in front of the head in {head['behind']} of {head['measured']} head-camera frames on foot"
                         f" (least {head['least_m']:+.3f} m, {head['least_at']}): the cape and the back in view")
        elif head["frames"] and not head["measured"]:
            first.append("the head was not measured in the head camera (no head_shown or veil_head on the rows)")
    if landing:   # round 49g: the raw vertical step shown in the frames of a landing, against the body's own
        landed = landings(judged_rows, mask_lines(context + list(lines)))
        frames = [f for one in landed for f in one["frames"]]
        worst = max(frames, key=lambda f: f["beyond"], default=None)
        drops = [one["dropped"] for one in landed if one.get("dropped")]
        dropped = max(drops, key=lambda f: abs(f["shown"]), default=None)
        step = max(frames + drops, key=lambda f: abs(f["shown"]), default=None)
        extra.update({"landings": len(landed), "landing_frames": len(frames), "landing_m": worst["beyond"] if worst else 0.0,
                      "landing_at": worst["at"] if worst else None, "landing_step_m": step["shown"] if step else 0.0,
                      "landing_step_at": step["at"] if step else None, "landing_drop_m": abs(dropped["shown"]) if dropped else 0.0,
                      "landing_drop_at": dropped["at"] if dropped else None, "landed": landed})
        if (worst and worst["beyond"] > LAND_M) or (dropped and abs(dropped["shown"]) > LAND_STEP_M):
            ok = False
        first.extend(landing_lines(landed))
    return {**extra, "pass": ok, "frames": held, "other_camera_frames": other, "missed": missed, "kinds": sorted(kinds),
            "largest_jump_m": jump, "largest_veil_m": veil_m, "stance_frames": len(stances), "largest_stance_m": max([0.0] + stances),
            "launch_frames": len(launches), "largest_launch_m": max([0.0] + launches),
            "from_trace": traced, "judged": len(found),
            "by_lengths_m": max([0.0] + [f["lengths"] for f in found]), "body_m": max([0.0] + [f["body"] for f in found]),
            "pops": [f for f in found if f["whose"]], "largest_kick_deg": kick, "notes": first + sorted(set(notes))[:6],
            "largest_float_m": floated, "float_at": float_row["at"] if float_row else None, "masks": sorted(masks)}


def unplayed(name, lines):
    """Round 49: why the phase `name` was not played, from its own stretch of the log: one note for each thing NEEDS
    says the log has to show and does not. Empty: played, or the phase needs nothing."""
    return [f"NOT PLAYED: {text}" for pattern, text in NEEDS.get(name, []) if not any(pattern.search(line) for line in lines)]


def judge_played(name, lines, judged):
    """Adds unplayed() to a phase's verdict `judged` (in place): a phase that was not played fails, and (round 55C) is
    a harness failure, not a camera result (harness True)."""
    notes = unplayed(name, lines)
    if notes:
        judged["pass"] = False
        judged["notes"] = notes + judged["notes"]
    judged["played"] = not notes
    if notes:
        judged["harness"] = True   # (a played phase's verdict keeps its keys as they were)
    return judged


def judge_stood(name, stood, judged):
    """Round 55C: a phase whose body could not be brought to its feet first (stand_first: `stood`) was not set up, so
    whatever its stretch of the log shows is no camera result: it fails as a harness failure (harness True, played
    False, the reason first in its notes; the camera's lines stay below it for reading). `judged` is changed in place."""
    failed = bool(stood) and not stood["standing"]
    judged["harness"] = failed or judged.get("harness", False)
    if failed:
        why = stood.get("why") or f"the log said {stood['before']} -> {stood['after']} after {stood['presses']}"
        judged["pass"] = False
        judged["played"] = False
        judged["notes"] = [f"HARNESS FAILURE: the body could not be stood up first ({why}): not a camera result"] + judged["notes"]
    return judged


def result_summary(results):
    """The run's last line: how many passed, which failed, and apart from them the harness failures: the phases not
    played (judge_played) or not set up (judge_stood)."""
    failed = [n for n, r in results.items() if not r["pass"] and not r.get("harness")]
    harness = [n for n, r in results.items() if r.get("harness")]
    text = f"{len(results) - len(failed) - len(harness)} of {len(results)} passed"
    if failed:
        text += f"; failed: {', '.join(failed)}"
    if harness:
        text += f"; harness failures, not camera results: {', '.join(harness)}"
    return text


def stand_first(device, name, log):
    """Round 49: brings the body to its feet before a phase of STAND_FIRST (dive.stand_up); what it did, or None."""
    if name not in STAND_FIRST:
        return None
    return dive.stand_up(device, aim.LogTail(log))


def play(device, name, log, out=None):
    """Plays phase `name`: its script, or for a phase of AIMED full aim read from the log `log` (aim.full_aim). Returns
    the aim's result, or None for a plain phase. With `out`, the zoom captures each range there. A phase of DIVES is
    played by dive.dive_swap() and returns its result."""
    if name in DIVES:
        return dive.dive_swap(device, aim.LogTail(log))
    if name not in AIMED:
        device.run(PHASES[name][0])
        return None
    during, hold = AIMED[name]
    if during == "zoom":
        return aim.scope_zoom(device, aim.LogTail(log), capture=_capture(out, name))
    return aim.full_aim(device, aim.LogTail(log), hold, aim.during_script(during) if during else None)


def _capture(out, name):
    """A capture of the game for each step of a phase, OUT/NAME-N.png; None without `out`."""
    if out is None:
        return None
    return lambda step: drive.shot(Path(out) / f"{name}-{step}.png")


def judge_aim(name, result, lines, judged):
    """Adds the aim's verdict to a phase's camera verdict `judged` (in place)."""
    if result is None:
        return judged
    if name in DIVES:
        v = dive.verdict(result)
        judged["dive"] = result
        judged["pass"] = judged["pass"] and v["pass"]
        judged["notes"] = judged["notes"] + v["notes"]
        return judged
    hold = AIMED[name][1]
    v = aim.verdict(result, lines, hold, zoom=name == "aim-scope-zoom")
    judged["aim"] = {**result, **aim.counts(lines)}
    judged["pass"] = judged["pass"] and v["pass"]
    judged["notes"] = judged["notes"] + v["notes"]
    return judged


def aim_text(result):
    """One line for an aim phase: whether full aim was reached, how fast, and the field of view of each range step
    (* where it changed)."""
    if not result:
        return ""
    if "attempts" in result:   # a dive + swap (DIVES)
        return dive.text(result)
    text = (f"full aim after {result['to_full_s']:.2f} s ({result['switches']} aim-mode press{'es' if result['switches'] > 1 else ''})"
            if result["reached"] else f"NO full aim ({result['switches']} aim-mode presses)")
    if "zoom_steps" in result:
        steps = result["zoom_steps"]
        text += (f", range steps {len(steps)}: the zoom changed {result['zoom_where']}" if result["zoom_where"] else
                 f", range steps {len(steps)}: the zoom never changed")
        text += " (fov " + " ".join(f"{z['fov_after']}" + ("*" if z["zoomed"] else "") for z in steps) + ")"
    if "aim_lines" in result:
        text += f"; Aim: lines {result['aim_lines']}, zoom levels {result['zoom_levels']}"
    return text


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    out = Path(argv[1]); out.mkdir(parents=True, exist_ok=True)
    names = argv[2:] or list(PHASES)
    import phases_levers                                   # round 51: phases that set their scene with the levers
    PHASES.update({n: phases_levers.PHASES[n] for n in names if n in phases_levers.PHASES})
    if not drive.focus():
        print("the game window could not be focused"); return 1
    log = log_path(); results = {}
    with drive.Input() as device:
        if "frames held" not in log.read_text(errors="replace")[-4000:]:
            device.run(f"key {drive.TOGGLE}; wait 2.5")   # the view on
        begun = log.stat().st_size
        before = log.read_text(errors="replace").splitlines()
        style = style_in_force(before)
        print(style_header(before), flush=True)
        for name in names:
            script, settle = PHASES[name]
            phases_levers.prepare(name)                    # nothing for a phase of this file's own
            stood = stand_first(device, name, log)   # before the phase's stretch of the log begins
            start = log.stat().st_size
            aimed = play(device, name, log, out)
            time.sleep(min(settle, 1.0))
            try:
                drive.shot(out / f"{name}.png")
            except drive.DriveError as error:
                print(f"  (no capture: {error})")
            time.sleep(max(0.0, settle - 1.0) + 1.2)   # the Lock line is written once a second
            with open(log, errors="replace") as handle:
                handle.seek(start); lines = handle.read().splitlines()
            context = lines_before(log, start)   # round 55C: the frames before the stretch, as context
            results[name] = judge_stood(name, stood, judge_played(name, lines, judge_aim(name, aimed, lines, phase_judge(name, script, lines, context))))
            r = results[name]
            for text in style_changes(lines):
                print(text)
            style = style_in_force(lines) or style
            r["camera_style"] = style
            print(f"{'pass' if r['pass'] else 'HARN' if r.get('harness') else 'FAIL':4} {name:16} frames {r['frames']:4} other-camera {r['other_camera_frames']:4} missed {r['missed']:3} "
                  f"{describe(r)} kick {r['largest_kick_deg']:.1f} deg kinds {r['kinds']}")
            if aimed is not None:
                print(f"       {aim_text(r['dive'] if name in DIVES else r['aim'])}")
            for note in r["notes"] + pop_lines(r, ""):
                print(f"       {note}")
    (out / "matrix.json").write_text(json.dumps(results, indent=1))
    failed = [n for n, r in results.items() if not r["pass"]]
    with open(log, errors="replace") as handle:
        handle.seek(begun); run = handle.read().splitlines()
    print(style_summary(style_in_force(before), run))
    print(result_summary(results))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
