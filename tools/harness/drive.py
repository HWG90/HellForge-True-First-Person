#!/usr/bin/env python3
"""Drive a HellForge game started by the Bingus Development Harness.

The game runs as a native Wayland window, so it only reads input while it really has desktop focus and
only the compositor can capture it. This module therefore:
  - brings the game window to the front through a KWin script (focus),
  - plays key, button and pointer messages into the game window from inside its Wine prefix (Input),
  - captures the game's frame (shot): gamescope's own screenshot when the game runs in gamescope, else Spectacle's
    active window, kept only when KWin's active window is the game by class and pid before and after,
  - runs Lua inside the game through the harness (lua).

While a run is going the keyboard and mouse belong to the game. Every action first checks that the game
still has focus and refuses to type into another window.

Command line:
  drive.py focus
  drive.py shot OUT.png
  drive.py run "wait 0.5; key r; hold w 0.7; click left 0.6; look 0 -40; key u"
  drive.py run "down right; wait 0.35; click middle; wait 2"    full aim (the middle button is the game's aim mode)
  drive.py run "down r; wait 0.8; wheel 1; wait 0.3; up r"      the scope's range: hold R, the wheel up one notch
  drive.py run "key f10; wait 1; tap u 20"                      F10 held 250 ms (a key the mod polls); U down for 20 ms only
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HARNESS = Path(os.environ.get("HD2H_DIR", Path.home() / "hellforge-research/tools/BingusDevelopmentHarness"))
WINDOW_CLASS = "helldivers2.exe"
STEAM_CLASS = "steam_app_553850"   # round 51: what KWin calls the game's window when Proton runs it as the Steam app


class DriveError(RuntimeError):
    pass


def lua(code, timeout=40):
    """Run Lua in the game; returns the first returned value."""
    env = dict(os.environ, HD2H_TARGET="hellforge")
    out = subprocess.run([sys.executable, "harness.py", "lua", code], cwd=HARNESS, env=env, capture_output=True,
                         text=True, timeout=timeout)
    try:
        reply = json.loads(out.stdout)
    except ValueError as error:
        raise DriveError(f"harness lua gave no JSON: {out.stdout[-300:]!r} {out.stderr[-300:]!r}") from error
    if reply.get("error"):
        raise DriveError(f"lua error: {reply['error']}")
    values = reply.get("values") or [None]
    return values[0]


def has_focus():
    return lua("return stingray.Window.has_focus()") is True


def _kwin(script):
    with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as handle:
        handle.write(script)
    name = f"tfp-drive-{os.getpid()}-{time.monotonic_ns()}"
    try:
        ident = subprocess.run(["qdbus6", "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting.loadScript",
                                handle.name, name], capture_output=True, text=True, timeout=10).stdout.strip()
        if not ident.lstrip("-").isdigit() or int(ident) < 0:
            raise DriveError(f"KWin refused the script: {ident!r}")
        subprocess.run(["qdbus6", "org.kde.KWin", f"/Scripting/Script{ident}", "org.kde.kwin.Script.run"],
                       capture_output=True, timeout=10)
        time.sleep(0.3)
        subprocess.run(["qdbus6", "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting.unloadScript", name],
                       capture_output=True, timeout=10)
    finally:
        os.unlink(handle.name)


def focus(tries=5):
    """Bring the game window to the front; true once the engine itself reports focus."""
    is_game = f"(w.resourceClass == '{WINDOW_CLASS}' || w.resourceClass == '{STEAM_CLASS}')"
    activate = ("for (const w of workspace.windowList()) { "
                f"if ({is_game}) {{ w.minimized = false; workspace.activeWindow = w; }} }}")
    # KWin can leave an active XWayland game client in the Iconic state.
    # A fresh minimize/restore resynchronizes that client without moving it.
    minimize_active_game = ("const w = workspace.activeWindow; "
                            f"if (w && {is_game} && !w.minimized) w.minimized = true;")
    for attempt in range(tries):
        if attempt == 1:
            _kwin(minimize_active_game)
        _kwin(activate)
        time.sleep(0.5)
        if has_focus():
            return True
    # The compositor can report activation even while Wine sees an iconic window.
    return tries > 0 and _focus_wine() and has_focus()


class CaptureRefused(DriveError):
    """No capture was published because it could not be proved to be the game frame."""


GAMESCOPE_CLASSES = {"gamescope"}
GAME_CLASSES = {WINDOW_CLASS, STEAM_CLASS}
GAMESCOPE_SHOT_DIR = Path("/tmp")   # gamescope saves screenshots only under /tmp (checked with gamescope 3.17)
GAMESCOPE_SHOT_WAIT_S = 5.0


def _game_process():
    """(pid, environment) of the running HellForge game, or None. The game is GAME_EXE in PREFIX."""
    for proc in Path("/proc").glob("[0-9]*"):
        try:
            if proc.stat().st_uid != os.getuid():
                continue
            env = dict(os.fsdecode(item).split("=", 1) for item in (proc / "environ").read_bytes().split(b"\0") if b"=" in item)
            if Path(env.get("WINEPREFIX", "/")).resolve() != PREFIX.resolve():
                continue
            if os.fsdecode((proc / "cmdline").read_bytes().split(b"\0", 1)[0]).casefold() == GAME_EXE.casefold():
                return int(proc.name), env
        except (OSError, ValueError):
            continue
    return None


def _parent(pid):
    try:
        stat = Path(f"/proc/{pid}/stat").read_text()
        return int(stat.rsplit(")", 1)[1].split()[1])
    except (OSError, ValueError, IndexError):
        return 0


def _ancestors(pid):
    """pid, its parent, ... up to (not including) pid 1."""
    seen = []
    while pid > 1 and pid not in seen and len(seen) < 64:
        seen.append(pid)
        pid = _parent(pid)
    return seen


def _environ(pid):
    try:
        raw = Path(f"/proc/{pid}/environ").read_bytes()
    except OSError:
        return {}
    return dict(os.fsdecode(item).split("=", 1) for item in raw.split(b"\0") if b"=" in item)


def _gamescope_display(game_pid, game_env):
    """The GAMESCOPE_WAYLAND_DISPLAY the game runs inside (its own environment or an ancestor's), or None. An absolute
    socket path is a Steam Runtime container path: it is reached through that process's /proc/PID/root (as the Bingus
    harness's gamescope_environment does)."""
    for pid, env in [(game_pid, game_env)] + [(pid, _environ(pid)) for pid in _ancestors(_parent(game_pid))]:
        display = env.get("GAMESCOPE_WAYLAND_DISPLAY")
        if display:
            return f"/proc/{pid}/root/{display.lstrip('/')}" if os.path.isabs(display) else display
    return None


def _active_window():
    """KWin's active window as {id, cls, name, caption, pid}, or None. Read through a KWin script whose print()
    goes to the user journal; nothing is focused, moved or captured."""
    tag = f"tfp-active-{os.getpid()}-{time.monotonic_ns()}"
    script = ("const w = workspace.activeWindow; "
              f"print('{tag} ' + JSON.stringify(w ? {{id: String(w.internalId), cls: String(w.resourceClass), "
              "name: String(w.resourceName), caption: String(w.caption), pid: w.pid} : null));")
    since = time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(time.time() - 2))
    with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as handle:
        handle.write(script)
    try:
        ident = subprocess.run(["qdbus6", "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting.loadScript",
                                handle.name, tag], capture_output=True, text=True, timeout=10).stdout.strip()
        if not ident.lstrip("-").isdigit() or int(ident) < 0:
            return None
        subprocess.run(["qdbus6", "org.kde.KWin", f"/Scripting/Script{ident}", "org.kde.kwin.Script.run"],
                       capture_output=True, timeout=10)
        subprocess.run(["qdbus6", "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting.unloadScript", tag],
                       capture_output=True, timeout=10)
        for _ in range(20):
            out = subprocess.run(["journalctl", "--user", "--since", since, "-o", "cat", "--no-pager", "-g", tag],
                                 capture_output=True, text=True, timeout=10).stdout
            lines = [line for line in out.splitlines() if tag + " " in line]
            if lines:
                return json.loads(lines[-1].split(tag + " ", 1)[1]) or None
            time.sleep(0.05)
    except (OSError, ValueError, subprocess.SubprocessError):
        return None
    finally:
        os.unlink(handle.name)
    return None


def game_window_reason(window, game_pid):
    """None when `window` (from _active_window) is provably the game or the gamescope it runs in; else why not.
    Proof is the class (the game's two names, or gamescope) and the pid: the game's own pid, or for gamescope an
    ancestor of the game process. The caption is reported, never trusted alone."""
    if not window:
        return "KWin reported no active window"
    what = f"{window.get('cls')!r} ({window.get('caption')!r}, pid {window.get('pid')})"
    if not game_pid:
        return f"no running game process to compare the active window {what} with"
    cls = str(window.get("cls", "")).lower()
    try:
        pid = int(window.get("pid") or 0)
    except (TypeError, ValueError):
        pid = 0
    if cls in GAME_CLASSES:
        if pid == game_pid:
            return None
        return f"the active window {what} has a game class but is not the game process {game_pid}"
    if cls in GAMESCOPE_CLASSES:
        if pid and pid in _ancestors(_parent(game_pid)):
            return None
        return f"the active window {what} is a gamescope the game process {game_pid} does not run in"
    return f"the active window is {what}, not the game"


def _uniform(image_path):
    from PIL import Image
    try:
        with Image.open(image_path) as image:
            return all(low == high for low, high in image.convert("RGB").getextrema())
    except OSError as error:
        raise CaptureRefused(f"the capture is an unreadable image: {error}") from error


def _gamescope_shot(display, game_env, image_path):
    """Ask the gamescope the game runs in for its own frame (only the game is in it). True when image_path holds it."""
    GAMESCOPE_SHOT_DIR.mkdir(exist_ok=True)
    raw = GAMESCOPE_SHOT_DIR / f"tfp-gamescope-{os.getpid()}-{time.monotonic_ns()}.png"
    env = dict(os.environ, GAMESCOPE_WAYLAND_DISPLAY=display)
    if game_env.get("XDG_RUNTIME_DIR"):
        env["XDG_RUNTIME_DIR"] = game_env["XDG_RUNTIME_DIR"]
    try:
        result = subprocess.run(["gamescopectl", "screenshot", str(raw)], env=env, capture_output=True, text=True,
                                timeout=10)
        if result.returncode:
            return False
        # gamescope writes the file after gamescopectl returns: wait until it is there and its size settles
        size, waited = -1, 0.0
        while waited < GAMESCOPE_SHOT_WAIT_S:
            if raw.is_file() and raw.stat().st_size > 0 and raw.stat().st_size == size:
                break
            size = raw.stat().st_size if raw.is_file() else -1
            time.sleep(0.1); waited += 0.1
        else:
            return False
        import shutil
        shutil.move(str(raw), str(image_path))
        return True
    except (OSError, subprocess.SubprocessError):
        return False
    finally:
        try:
            raw.unlink()
        except OSError:
            pass


def _spectacle(image_path):
    """Spectacle's active-window capture into image_path. Never a full-screen mode: -a only."""
    result = subprocess.run(["spectacle", "-b", "-n", "-a", "-e", "-S", "-o", str(image_path)],
                            capture_output=True, text=True, timeout=30)
    if result.returncode or not image_path.is_file():
        raise CaptureRefused(f"Spectacle did not capture the game window: {result.stderr.strip()}")


def shot(path):
    """Publish a capture that is provably the game's frame, or raise CaptureRefused and publish nothing.

    1. The game runs inside gamescope (a Gamescope game profile): gamescope's own screenshot of its output, which holds
       only the game. 2. Otherwise (or if gamescope gives nothing): Spectacle's active-window capture, taken only when
       KWin's active window is the game (or its gamescope) by class and pid immediately before AND after, the same
       window both times, and the engine reports focus; any other result is deleted unread. There is no full-screen
       fallback. A capture is written to a scratch folder beside `path` and moved there only once it passed."""
    if not has_focus():
        raise CaptureRefused("the game does not have focus; no screenshot was taken")
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    game = _game_process()
    if not game:
        raise CaptureRefused("no running game process was found; no screenshot was taken")
    game_pid, game_env = game
    with tempfile.TemporaryDirectory(prefix=".tfp-shot-", dir=path.parent.resolve()) as scratch:
        image_path = Path(scratch) / path.name
        display = _gamescope_display(game_pid, game_env)
        if not (display and _gamescope_shot(display, game_env, image_path)):
            before = _active_window()
            reason = game_window_reason(before, game_pid)
            if reason:
                raise CaptureRefused(f"{reason}; no screenshot was taken")
            _spectacle(image_path)
            after = _active_window()
            reason = game_window_reason(after, game_pid)
            if not reason and after.get("id") != before.get("id"):
                reason = f"the active window changed during the capture ({before.get('id')} -> {after.get('id')})"
            if reason:
                raise CaptureRefused(f"{reason}; the capture was deleted unread")   # scratch goes with it
            if not has_focus():
                raise CaptureRefused("the game lost focus during the screenshot; the capture was deleted unread")
        if _uniform(image_path):
            raise CaptureRefused("KDE captured a blank game window despite engine focus")
        image_path.replace(path)
    return path


VK = {"shift": 0x10, "ctrl": 0x11, "lctrl": 0xA2, "alt": 0x12, "space": 0x20, "tab": 0x09, "esc": 0x1B, "f9": 0x78, "f10": 0x79,
      "f11": 0x7A, "pagedown": 0x22, "pageup": 0x21, "up": 0x26, "down": 0x28, "left": 0x25, "right": 0x27, "e": 0x45,
      # "left" and "right" alone are the mouse buttons (BUTTONS wins), so the arrow keys have their own names
      "arrowup": 0x26, "arrowdown": 0x28, "arrowleft": 0x25, "arrowright": 0x27}
BUTTONS = {"left": "L", "right": "R", "middle": "M"}
# The mod's view toggle (a letter: _code gives its VK, U 0x55). U by default since round 36: HellForge 0.5's Armor LUT
# editor opens on F11, the old default. "f11" stays in VK to reach HellForge's own key on purpose.
TOGGLE = "u"
# Round 50: how long `key NAME` holds. The mod level-polls its own keys once per game update, and in three sessions
# (~/.cache/tfp-nest1, tfp-nest2, tfp-nest2b: 10 to 30 updates a second) about half the 80 ms presses of U, F10 and F11
# fell between two polls. Those keys (the toggle key, the function keys, Page Up: the placement editor) are held for
# 250 ms, at least two updates down to 8 a second; the game's own keys keep 80 ms, where a longer hold is another
# action (a tap opens the stratagem list, a hold does not). `tap NAME MS` is for the short press itself.
KEY_HOLD_S = 0.08
POLLED_HOLD_S = 0.25
POLLED = {TOGGLE, "pageup"} | {f"f{n}" for n in range(1, 13)}
TAP_MOST_MS = 1000
WHEEL_DELTA = 120     # one notch of the wheel (Windows' WHEEL_DELTA)
WHEEL_GAP_S = 0.1     # between two notches: three frames at 30 a second, so the game reads each one
WHEEL_MOST = 10       # notches in one step
PREFIX = Path.home() / ".local/share/hellforge-prefix/pfx"
GAME_EXE = r"C:\users\steamuser\Documents\HellForge\game\bin\helldivers2.exe"


def key_name(name):
    name = name.lower()
    return "esc" if name == "escape" else name


def _code(name):
    name = key_name(name)
    if name in BUTTONS:
        return BUTTONS[name]
    if name in VK:
        return str(VK[name])
    if len(name) == 1 and name.isalnum():
        return str(ord(name.upper()))
    raise DriveError(f"unknown key {name!r}")


def key_hold(name):
    """Seconds `key NAME` holds the key: POLLED_HOLD_S for a key the mod polls, KEY_HOLD_S for the rest."""
    return POLLED_HOLD_S if name.lower() in POLLED else KEY_HOLD_S


def events(script):
    """Turn 'wait S; key NAME; tap NAME MS; hold NAME S; click BUTTON [S]; down NAME; up NAME; keep NAME; look DX DY;
    wheel N' into timed lines.

    key NAME: one press, held key_hold(NAME) seconds (round 50: 0.25 for the keys the mod polls, 0.08 for the game's);
    `key NAME S` holds S seconds, as `hold NAME S` does.

    tap NAME MS: the key down for MS milliseconds (1 to TAP_MOST_MS) and up again: the short press of a quick player,
    shorter than a game update when MS is small. For tests of what the mod does with one (round 50: it takes a tap that
    began and ended between two updates as one press).

    wheel N: N notches of the mouse wheel, up (away from the player) for N > 0, down for N < 0; one helper line of
    +-120 (WHEEL_DELTA) per notch, WHEEL_GAP_S apart so each lands in its own game frame (round 30: the game's scope
    range on PC is hold R, the weapon functions menu, and the wheel up; down is the flashlight).

    keep NAME: what this script pressed with `down NAME` is left down when the helper ends (the helper otherwise lets
    go of everything it still holds). A later run's `up NAME` lets go of it; Input.close() does for what is left. Round
    26: full aim is held across runs while the log is read (tools/harness/aim.py)."""
    at, lines = 0.0, []
    def add(text):
        lines.append(f"{int(at * 1000)} {text}")
    for step in filter(None, (part.strip() for part in script.split(";"))):
        word, *rest = step.split()
        if word == "wait":
            at += float(rest[0])
        elif word in ("key", "hold", "click"):
            add(f"d {_code(rest[0])}")
            at += float(rest[1]) if len(rest) > 1 else key_hold(rest[0]) if word == "key" else KEY_HOLD_S
            add(f"u {_code(rest[0])}")
            at += 0.03
        elif word == "tap":
            if len(rest) != 2 or not rest[1].isdigit() or not 1 <= int(rest[1]) <= TAP_MOST_MS:
                raise DriveError(f"tap takes a key and 1 to {TAP_MOST_MS} milliseconds: {step!r}")
            add(f"d {_code(rest[0])}")
            at += int(rest[1]) / 1000
            add(f"u {_code(rest[0])}")
            at += 0.03
        elif word == "down":
            add(f"d {_code(rest[0])}")
            at += 0.03
        elif word == "up":
            add(f"u {_code(rest[0])}")
            at += 0.03
        elif word == "keep":
            add(f"k {_code(rest[0])}")
        elif word == "point":   # point X Y: the pointer to a pixel of the game's client area (menus)
            add(f"p {int(rest[0])} {int(rest[1])}")
            at += 0.1
        elif word == "press":   # press X Y: a click message at a client pixel, for the NEST panel (stays inside the game)
            add(f"c {int(rest[0])} {int(rest[1])}")
            at += 0.25
        elif word == "wheel":
            notches = int(rest[0])
            if not notches or abs(notches) > WHEEL_MOST:
                raise DriveError(f"wheel takes 1 to {WHEEL_MOST} notches, up or down: {step!r}")
            for _ in range(abs(notches)):
                add(f"w {WHEEL_DELTA if notches > 0 else -WHEEL_DELTA}")
                at += WHEEL_GAP_S
        elif word == "look":
            dx, dy = int(rest[0]), int(rest[1])
            last_x = last_y = 0
            for step_number in range(1, 11):
                # Round the cumulative motion so small counts survive and
                # opposite pans stay symmetric.
                x = round(dx * step_number / 10)
                y = round(dy * step_number / 10)
                add(f"m {x - last_x} {y - last_y}")
                last_x, last_y = x, y
                at += 0.02
        else:
            raise DriveError(f"unknown step {step!r}")
    return lines, at


def _wine_session():
    """The running game's Wine server and environment, so the helper joins that prefix and never starts another."""
    game = server = None
    for proc in Path("/proc").glob("[0-9]*"):
        try:
            if proc.stat().st_uid != os.getuid():
                continue
            name = (proc / "comm").read_text().strip().lower()
            env = dict(os.fsdecode(item).split("=", 1) for item in (proc / "environ").read_bytes().split(b"\0") if b"=" in item)
            if Path(env.get("WINEPREFIX", "/")).resolve() != PREFIX.resolve():
                continue
            if name == "wineserver":
                server = proc
            elif os.fsdecode((proc / "cmdline").read_bytes().split(b"\0", 1)[0]).casefold() == GAME_EXE.casefold():
                game = (proc, env)
        except (OSError, ValueError):
            continue
    if not game or not server:
        raise DriveError("no running HellForge game with its Wine server was found")
    return game[1], (server / "exe").resolve(strict=True)


def _helper():
    import hashlib
    source = Path(__file__).resolve().parent / "win_input.c"
    cache = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache")) / "tfp-harness-input"
    cache.mkdir(mode=0o700, parents=True, exist_ok=True)
    executable = cache / (hashlib.sha256(source.read_bytes()).hexdigest() + ".exe")
    if not executable.is_file():
        zig = PREFIX / "drive_c/users/steamuser/Documents/HellForge/tools/zig-linux/zig"
        staging = executable.with_suffix(".tmp.exe")
        subprocess.run([zig, "cc", "-target", "x86_64-windows-gnu", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        source, "-Wl,--subsystem,windows", "-Wl,-e,mainCRTStartup", "-luser32", "-o", staging], check=True)
        staging.replace(executable)
    return executable


def _wine_input_command(executable, scratch, *arguments):
    env, server = _wine_session()
    for name in ("WINESERVERSOCKET", "WINELOADERNOEXEC", "WINEPRELOADRESERVE", "LD_PRELOAD", "WINELOADER"):
        env.pop(name, None)
    env.update(WINESERVER="/usr/bin/false", WINEPREFIX=str(PREFIX), PATH="/usr/bin:/bin", WINEDEBUG="-all")
    # Join the game's existing Wine server. Never start another server.
    command = ["bwrap", "--ro-bind", "/", "/", "--dev", "/dev", "--proc", "/proc", "--ro-bind", "/usr/bin/false",
               str(server), "--bind", scratch, scratch, "--chdir", scratch, "--", str(server.with_name("wine")),
               "Z:" + str(executable), *arguments]
    return command, env


def _focus_wine(action="--focus"):
    try:
        with tempfile.TemporaryDirectory(prefix="tfp-harness-focus-") as scratch:
            command, env = _wine_input_command(_helper(), scratch, action)
            return subprocess.run(command, env=env, capture_output=True, timeout=10).returncode == 0
    except (DriveError, OSError, subprocess.SubprocessError):
        return False


def refresh_capture_window():
    """Refresh the focused Wine window when the recorder cannot see its X11 surface."""
    return has_focus() and _focus_wine("--refresh-capture-window") and has_focus()


def held_after(script, held=()):
    """The names still down after `script` ran, given those down before: a `down` with a `keep` stays down, an `up`
    lets go; everything else the helper lets go of when it ends."""
    held, downs, kept = {key_name(name) for name in held}, set(), set()
    for step in filter(None, (part.strip() for part in script.split(";"))):
        word, *rest = step.split()
        if word == "down":
            downs.add(key_name(rest[0]))
        elif word == "keep":
            kept.add(key_name(rest[0]))
        elif word in ("up", "key", "tap", "hold", "click"):
            name = key_name(rest[0])
            held.discard(name)
            downs.discard(name)
    return held | (downs & kept)


class Input:
    """Plays input scripts as window messages posted from inside the game's Wine prefix (win_input.c)."""

    def __init__(self, check_focus=True):
        self.check_focus = check_focus
        self.executable = _helper()
        self.held = set()   # names a script left down with `keep`; close() lets go of them

    def run(self, script):
        lines, total = events(script)
        started = time.monotonic()
        if not lines:
            time.sleep(total)
            return ""
        if self.check_focus and not has_focus() and not focus():
            raise DriveError("the game does not have focus; no input was sent")
        with tempfile.TemporaryDirectory(prefix="tfp-harness-input-") as scratch:
            (Path(scratch) / "script.txt").write_text("\n".join(lines) + "\n")
            command, env = _wine_input_command(self.executable, scratch)
            report = Path(scratch) / "result.txt"
            for attempt in range(2):
                result = subprocess.run(command, env=env, capture_output=True, text=True, timeout=120)
                # win_input rejects an unfocused window with status 5 before playing any events.
                if attempt or result.returncode != 5 or not self.check_focus or not focus():
                    break
                report.unlink(missing_ok=True)
            text = report.read_text() if report.is_file() else ""
        time.sleep(max(0.0, total - (time.monotonic() - started)))  # a trailing wait is part of the script
        if result.returncode in (0, 4):   # 4: played, some events refused; what was kept may be down
            self.held = held_after(script, self.held)
        if result.returncode:
            raise DriveError(f"input helper failed ({result.returncode}): {text or result.stderr[-300:]}")
        return text

    def hold(self, name, seconds=0.08):
        return self.run(f"hold {name} {seconds}")

    def close(self):
        """Lets go of what a `keep` left down (the aim button of an aim that was interrupted)."""
        if self.held:
            names = sorted(self.held)
            try:
                self.run("; ".join(f"up {name}" for name in names))
            except DriveError as error:
                print(f"drive: could not let go of {', '.join(names)}: {error}; click them in the game", file=sys.stderr)
            self.held = set()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def main(argv):
    if len(argv) >= 2 and argv[1] == "focus":
        print(json.dumps({"focus": focus()}))
    elif len(argv) == 3 and argv[1] == "shot":
        try:
            print(json.dumps({"shot": str(shot(argv[2]))}))
        except CaptureRefused as error:
            print(json.dumps({"shot": None, "refused": str(error)}))
            return 1
    elif len(argv) == 3 and argv[1] == "run":
        with Input() as device:
            device.run(argv[2])
        print(json.dumps({"ran": argv[2]}))
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
