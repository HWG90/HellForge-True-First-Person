"""2026-12-07: drive.shot publishes a capture only when it is provably the game's frame (fakes only; never a game).

With Gamescope game profiles the engine reported focus while KDE's active window was another app, and Spectacle's
active-window capture saved that app 13 times. The guard: gamescope's own screenshot when the game runs in gamescope;
otherwise KWin's active window must be the game (class and pid) before and after Spectacle, the same window both
times, or the capture is deleted unread. Never a full-screen capture."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "harness"))
import drive  # noqa: E402

GAME_PID = 4242
GAMESCOPE_PID = 4000
GAME = {"id": "{game}", "cls": drive.WINDOW_CLASS, "caption": "HELLDIVERS 2", "pid": GAME_PID}
STEAM_GAME = {"id": "{game}", "cls": drive.STEAM_CLASS, "caption": "HELLDIVERS 2", "pid": GAME_PID}
GAMESCOPE = {"id": "{scope}", "cls": "gamescope", "caption": "gamescope", "pid": GAMESCOPE_PID}
CLAUDE = {"id": "{claude}", "cls": "com.anthropic.Claude", "caption": "Claude", "pid": 777}
# A window that claims the game's class or caption but is another process.
IMPOSTOR = {"id": "{other}", "cls": drive.WINDOW_CLASS, "caption": "HELLDIVERS 2", "pid": 778}
CAPTION_ONLY = {"id": "{other}", "cls": "com.anthropic.Claude", "caption": "HELLDIVERS 2", "pid": 779}
PARENTS = {GAME_PID: 4100, 4100: GAMESCOPE_PID + 1, GAMESCOPE_PID + 1: GAMESCOPE_PID, GAMESCOPE_PID: 900, 900: 1}


def picture(path, blank=False):
    image = Image.new("RGB", (32, 32), "black")
    if not blank:
        image.putpixel((16, 16), (255, 0, 0))
    image.save(path)


class Reason(unittest.TestCase):
    def setUp(self):
        patcher = patch.object(drive, "_parent", side_effect=lambda pid: PARENTS.get(pid, 1))
        patcher.start(); self.addCleanup(patcher.stop)

    def test_the_game_window_by_class_and_pid(self):
        self.assertIsNone(drive.game_window_reason(GAME, GAME_PID))
        self.assertIsNone(drive.game_window_reason(STEAM_GAME, GAME_PID))

    def test_the_gamescope_the_game_runs_in(self):
        self.assertIsNone(drive.game_window_reason(GAMESCOPE, GAME_PID))

    def test_another_gamescope_is_not_the_game(self):
        self.assertIn("does not run in", drive.game_window_reason(dict(GAMESCOPE, pid=5555), GAME_PID))

    def test_another_app_is_refused(self):
        self.assertIn("not the game", drive.game_window_reason(CLAUDE, GAME_PID))

    def test_class_or_caption_alone_is_no_proof(self):
        self.assertIn("not the game process", drive.game_window_reason(IMPOSTOR, GAME_PID))
        self.assertIn("not the game", drive.game_window_reason(CAPTION_ONLY, GAME_PID))

    def test_nothing_known_is_refused(self):
        self.assertIn("no active window", drive.game_window_reason(None, GAME_PID))
        self.assertIn("no running game", drive.game_window_reason(GAME, None))
        self.assertIn("not the game process", drive.game_window_reason(dict(GAME, pid=None), GAME_PID))


class Shot(unittest.TestCase):
    """drive.shot with the desktop faked: the engine focus, the game process, gamescope, KWin's active window and the
    capture tools."""

    def setUp(self):
        self.folder = Path(tempfile.mkdtemp(prefix="tfp-guard-test-"))
        self.addCleanup(lambda: __import__("shutil").rmtree(self.folder, ignore_errors=True))
        self.path = self.folder / "game.png"
        self.commands = []
        self.focus = [True]
        self.windows = [GAME, GAME]
        self.display = None
        self.gamescope_ok = True
        fakes = {
            "has_focus": lambda: self.focus.pop(0) if len(self.focus) > 1 else self.focus[0],
            "_game_process": lambda: (GAME_PID, {}),
            "_gamescope_display": lambda pid, env: self.display,
            "_active_window": lambda: self.windows.pop(0) if self.windows else None,
            "_parent": lambda pid: PARENTS.get(pid, 1),
        }
        for name, fake in fakes.items():
            patcher = patch.object(drive, name, side_effect=fake)
            patcher.start(); self.addCleanup(patcher.stop)
        patcher = patch.object(drive.subprocess, "run", side_effect=self.run_tool)
        patcher.start(); self.addCleanup(patcher.stop)
        self.shot_dir = Path(tempfile.mkdtemp(prefix="tfp-guard-scope-"))
        self.addCleanup(lambda: __import__("shutil").rmtree(self.shot_dir, ignore_errors=True))
        patcher = patch.object(drive, "GAMESCOPE_SHOT_DIR", self.shot_dir)
        patcher.start(); self.addCleanup(patcher.stop)
        patcher = patch.object(drive.time, "sleep")
        patcher.start(); self.addCleanup(patcher.stop)

    def run_tool(self, command, **kwargs):
        self.commands.append(list(command))
        if command[0] == "spectacle":
            picture(command[command.index("-o") + 1])
        elif command[0] == "gamescopectl":
            if not self.gamescope_ok:
                return subprocess.CompletedProcess(command, 1, "", "Failed to open GAMESCOPE_WAYLAND_DISPLAY.")
            self.gamescope_env = kwargs.get("env", {})
            picture(command[2])
        else:
            raise AssertionError(f"unexpected tool {command}")
        return subprocess.CompletedProcess(command, 0, "", "")

    def tools(self):
        return [command[0] for command in self.commands]

    def left(self):
        return sorted(p.name for p in self.folder.rglob("*"))

    def test_the_game_window_before_and_after_is_published(self):
        self.assertEqual(drive.shot(self.path), self.path)
        self.assertEqual(self.tools(), ["spectacle"])
        self.assertEqual(self.left(), ["game.png"])

    def test_spectacle_is_only_ever_asked_for_the_active_window(self):
        drive.shot(self.path)
        spectacle = self.commands[0]
        self.assertIn("-a", spectacle)
        for full_screen in ("-f", "--fullscreen", "-m", "--current", "-r", "--region", "-u"):
            self.assertNotIn(full_screen, spectacle)

    def test_another_app_active_before_takes_no_capture(self):
        # the 2026-12-07 case: the engine says focused, KDE's active window is the Claude desktop app
        self.windows = [CLAUDE, CLAUDE]
        with self.assertRaisesRegex(drive.CaptureRefused, "not the game; no screenshot was taken"):
            drive.shot(self.path)
        self.assertEqual(self.tools(), [])
        self.assertEqual(self.left(), [])

    def test_another_app_active_after_deletes_the_capture_unread(self):
        self.windows = [GAME, CLAUDE]
        with self.assertRaisesRegex(drive.CaptureRefused, "deleted unread"):
            drive.shot(self.path)
        self.assertEqual(self.tools(), ["spectacle"])
        self.assertEqual(self.left(), [])

    def test_a_window_change_during_the_capture_deletes_it(self):
        # both look like the game, but they are two windows: something else was active in between
        self.windows = [GAME, dict(GAME, id="{game-2}")]
        with self.assertRaisesRegex(drive.CaptureRefused, "changed during the capture"):
            drive.shot(self.path)
        self.assertEqual(self.left(), [])

    def test_an_unknown_active_window_takes_no_capture(self):
        self.windows = []
        with self.assertRaisesRegex(drive.CaptureRefused, "no active window"):
            drive.shot(self.path)
        self.assertEqual(self.tools(), [])

    def test_an_impostor_window_takes_no_capture(self):
        self.windows = [IMPOSTOR, IMPOSTOR]
        with self.assertRaises(drive.CaptureRefused):
            drive.shot(self.path)
        self.assertEqual(self.tools(), [])

    def test_engine_focus_lost_after_deletes_the_capture(self):
        self.focus = [True, False]
        with self.assertRaisesRegex(drive.CaptureRefused, "lost focus"):
            drive.shot(self.path)
        self.assertEqual(self.left(), [])

    def test_no_engine_focus_takes_nothing(self):
        self.focus = [False]
        with self.assertRaises(drive.CaptureRefused):
            drive.shot(self.path)
        self.assertEqual(self.commands, [])

    def test_no_game_process_takes_nothing(self):
        with patch.object(drive, "_game_process", return_value=None):
            with self.assertRaisesRegex(drive.CaptureRefused, "no running game process"):
                drive.shot(self.path)
        self.assertEqual(self.commands, [])

    def test_a_refusal_keeps_the_prior_capture(self):
        self.path.write_bytes(b"prior shot")
        self.windows = [GAME, CLAUDE]
        with self.assertRaises(drive.CaptureRefused):
            drive.shot(self.path)
        self.assertEqual(self.path.read_bytes(), b"prior shot")
        self.assertEqual(self.left(), ["game.png"])

    def test_the_game_in_gamescope_is_captured_from_gamescope(self):
        self.display = "gamescope-0"
        self.windows = [CLAUDE, CLAUDE]       # KWin's active window does not matter for gamescope's own frame
        self.assertEqual(drive.shot(self.path), self.path)
        self.assertEqual(self.tools(), ["gamescopectl"])
        self.assertEqual(self.commands[0][:2], ["gamescopectl", "screenshot"])
        self.assertEqual(self.gamescope_env["GAMESCOPE_WAYLAND_DISPLAY"], "gamescope-0")
        self.assertEqual(self.left(), ["game.png"])
        self.assertEqual(list(self.shot_dir.iterdir()), [])

    def test_gamescope_failing_falls_back_to_the_guarded_window_capture(self):
        self.display = "gamescope-0"
        self.gamescope_ok = False
        self.windows = [GAMESCOPE, GAMESCOPE]
        self.assertEqual(drive.shot(self.path), self.path)
        self.assertEqual(self.tools(), ["gamescopectl", "spectacle"])

    def test_gamescope_failing_with_another_app_active_takes_nothing(self):
        self.display = "gamescope-0"
        self.gamescope_ok = False
        self.windows = [CLAUDE, CLAUDE]
        with self.assertRaises(drive.CaptureRefused):
            drive.shot(self.path)
        self.assertEqual(self.tools(), ["gamescopectl"])
        self.assertEqual(self.left(), [])

    def test_a_refusal_is_a_drive_error_for_the_callers(self):
        # burst.py, matrix.py, probe_rig.py, phases_levers.py, death_watch.py and aim.py catch DriveError
        self.assertTrue(issubclass(drive.CaptureRefused, drive.DriveError))


class GamescopeDisplay(unittest.TestCase):
    def test_from_the_game_environment(self):
        self.assertEqual(drive._gamescope_display(GAME_PID, {"GAMESCOPE_WAYLAND_DISPLAY": "gamescope-1"}), "gamescope-1")

    def test_from_an_ancestor(self):
        envs = {4100: {}, GAMESCOPE_PID + 1: {"GAMESCOPE_WAYLAND_DISPLAY": "gamescope-0"}}
        with patch.object(drive, "_parent", side_effect=lambda pid: PARENTS.get(pid, 1)), \
             patch.object(drive, "_environ", side_effect=lambda pid: envs.get(pid, {})):
            self.assertEqual(drive._gamescope_display(GAME_PID, {}), "gamescope-0")

    def test_a_container_socket_path_goes_through_the_process_root(self):
        self.assertEqual(drive._gamescope_display(GAME_PID, {"GAMESCOPE_WAYLAND_DISPLAY": "/run/pressure-vessel/gs-0"}),
                         f"/proc/{GAME_PID}/root/run/pressure-vessel/gs-0")

    def test_none_outside_gamescope(self):
        with patch.object(drive, "_parent", side_effect=lambda pid: PARENTS.get(pid, 1)), \
             patch.object(drive, "_environ", return_value={}):
            self.assertIsNone(drive._gamescope_display(GAME_PID, {}))


class ActiveWindow(unittest.TestCase):
    def test_reads_the_tagged_journal_line(self):
        calls = []

        def run(command, **_):
            calls.append(command)
            if command[0] == "qdbus6" and command[-2:-1] and command[3] == "org.kde.kwin.Scripting.loadScript":
                self.tag = command[5]
                return subprocess.CompletedProcess(command, 0, "7\n", "")
            if command[0] == "journalctl":
                return subprocess.CompletedProcess(command, 0, f"noise\n{self.tag} " + '{"id":"{g}","cls":"gamescope",'
                                                   '"name":"gamescope","caption":"x","pid":12}\n', "")
            return subprocess.CompletedProcess(command, 0, "", "")

        with patch.object(drive.subprocess, "run", side_effect=run), patch.object(drive.time, "sleep"):
            window = drive._active_window()
        self.assertEqual(window["cls"], "gamescope")
        self.assertEqual(window["pid"], 12)
        self.assertTrue(any(c[0] == "journalctl" for c in calls))

    def test_kwin_refusing_the_script_is_no_window(self):
        with patch.object(drive.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, "-1\n", "")):
            self.assertIsNone(drive._active_window())


if __name__ == "__main__":
    unittest.main()
