#!/usr/bin/env python3
"""Round 72: count the frames whose left arm is the game's own pose instead of the reach on the grip (the grip flicker,
docs/design/specs/2026-11-29-foregrip-direct.md "Round 72").

  flicker.py burst OUT_DIR N        N captures of the game window, nothing played (about 2.7 a second)
  flicker.py count DIR GOOD BAD [BOX]  classify DIR's captures against two of them: GOOD (the reach drawn) and BAD (the
                                     game's own arm); BOX x0,y0,x1,y1 in the capture (default: right of the gauntlet,
                                     where the game's sleeve rises to the trigger guard with the gun moved into view)

burst never takes the focus: before every capture it asks the engine whether the game window has it and waits (up to 20 s)
while it has not, then stops. drive.shot keeps a capture only when it is provably the game's frame (gamescope's own
screenshot, or KWin's active window is the game by class and pid before and after; 2026-12-07) and refuses otherwise; a
refused capture is skipped, and a kept one of another size than the game window is still deleted unread. count normalises the box (contrast and light taken out), puts each capture with the nearer of two templates
by correlation and refines the templates as their classes' means (k-means, 2 classes), per window of 100 captures so a slow
change of the scene is followed. It writes DIR/class.txt (name, 1 for the game's arm, margin) and prints the count.
"""
import datetime
import os
import sys
import time
from pathlib import Path

import numpy as np

GAME_SIZE = (1430, 871)          # the game window (with its decoration) as Spectacle captures it in the harness
BOX = (700, 430, 940, 780)
WINDOW = 100
ROUNDS = 6


def normalised(values):
    values = np.asarray(values, np.float32).ravel()
    values = values - values.mean()
    return values / (np.linalg.norm(values) + 1e-6)


def classify(rows, good, bad, window=WINDOW, rounds=ROUNDS):
    """rows: normalised vectors; good, bad: normalised templates. Returns (labels 0/1, margins bad - good)."""
    rows = np.asarray(rows, np.float32)
    labels = np.zeros(len(rows), int)
    margins = np.zeros(len(rows))
    for start in range(0, len(rows), window):
        part = rows[start:start + window]
        g, b = np.array(good, np.float32), np.array(bad, np.float32)
        for _ in range(rounds):
            to_good, to_bad = part @ g, part @ b
            lab = (to_bad > to_good).astype(int)
            if lab.any(): b = normalised(part[lab == 1].mean(0))
            if (1 - lab).any(): g = normalised(part[lab == 0].mean(0))
        labels[start:start + window] = lab
        margins[start:start + window] = to_bad - to_good
    return labels, margins


def load(path, box=BOX):
    from PIL import Image
    image = Image.open(path).convert("L").crop(box)
    return normalised(image.resize(((box[2] - box[0]) // 4, (box[3] - box[1]) // 4)))


def count(directory, good, bad, box=BOX):
    directory = Path(directory)
    files = sorted(directory.glob("f[0-9][0-9][0-9][0-9].png"))
    if not files:
        print(f"{directory}: no captures"); return 0, 0
    labels, margins = classify([load(f, box) for f in files], load(good, box), load(bad, box))
    (directory / "class.txt").write_text("".join(f"{f.name} {l} {m:+.3f}\n" for f, l, m in zip(files, labels, margins)))
    close = int((np.abs(margins) < 0.05).sum())
    print(f"{directory.name}: {len(files)} captures, the game's own arm in {labels.sum()} ({100 * labels.mean():.1f}%), "
          f"close calls (|margin| < 0.05) {close}")
    return int(labels.sum()), len(files)


def burst(out, n, has_focus=None, shot=None, size_of=None, sleep=time.sleep, wait_s=20.0):
    """Returns the captures kept. has_focus/shot/size_of default to the harness's (drive.py) and PIL."""
    if has_focus is None or shot is None:
        import drive
        has_focus = has_focus or drive.has_focus
        shot = shot or drive.shot
    if size_of is None:
        from PIL import Image
        size_of = lambda p: Image.open(p).size  # noqa: E731
    out = Path(out); out.mkdir(parents=True, exist_ok=True)

    def focused():
        waited = 0.0
        while True:
            try:
                if has_focus(): return True
            except Exception:
                pass
            if waited >= wait_s: return False
            sleep(1.0); waited += 1.0

    kept, stamps = 0, []
    for k in range(n):
        if not focused():
            print(f"the game has not had the focus for {wait_s:.0f} s: stopped at {k}"); break
        stamp = datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]
        try:
            path = shot(out / f"f{k:04d}.png")
        except RuntimeError as error:   # drive.CaptureRefused: not provably the game frame, nothing was written
            print(f"capture {k} refused: {error}"); continue
        if tuple(size_of(path)) != GAME_SIZE:
            os.remove(path); print(f"capture {k} was not the game window: deleted unread"); continue
        kept += 1; stamps.append(f"{k} {stamp}\n")
    (out / "stamps.txt").write_text("".join(stamps))
    return kept


def main(argv):
    if len(argv) >= 4 and argv[1] == "burst":
        print(burst(argv[2], int(argv[3])), "captures kept"); return 0
    if len(argv) >= 5 and argv[1] == "count":
        box = tuple(int(v) for v in argv[5].split(",")) if len(argv) > 5 else BOX
        count(argv[2], argv[3], argv[4], box); return 0
    print(__doc__); return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
