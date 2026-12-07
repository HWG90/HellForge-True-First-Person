from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "harness"))
import drive


class TestFocus(unittest.TestCase):
    @patch("drive.time.sleep")
    @patch("drive.has_focus", return_value=True)
    @patch("drive._kwin")
    def test_ordinary_activation_uses_no_minimize(self, kwin, has_focus, sleep):
        self.assertTrue(drive.focus())
        kwin.assert_called_once()
        self.assertIn("w.minimized = false", kwin.call_args.args[0])

    @patch("drive.time.sleep")
    @patch("drive.has_focus", side_effect=[False, True])
    @patch("drive._kwin")
    def test_retry_resynchronizes_the_active_game_window(self, kwin, has_focus, sleep):
        self.assertTrue(drive.focus())
        first, minimize, restore = [call.args[0] for call in kwin.call_args_list]
        self.assertIn("workspace.activeWindow", minimize)
        self.assertIn("w.minimized = true", minimize)
        self.assertIn(drive.STEAM_CLASS, minimize)
        self.assertIn(drive.WINDOW_CLASS, minimize)
        self.assertEqual(restore, first)

    @patch("drive.time.sleep")
    @patch("drive.has_focus", return_value=False)
    @patch("drive._kwin")
    @patch("drive._focus_wine", return_value=False)
    def test_failed_activation_repairs_once(self, wine_focus, kwin, has_focus, sleep):
        self.assertFalse(drive.focus(tries=4))
        self.assertEqual(kwin.call_count, 5)
        self.assertEqual(sum("w.minimized = true" in call.args[0] for call in kwin.call_args_list), 1)
        wine_focus.assert_called_once_with()

    @patch("drive.time.sleep")
    @patch("drive.has_focus", side_effect=[False, False, True])
    @patch("drive._kwin")
    @patch("drive._focus_wine", return_value=True)
    def test_wine_restore_waits_for_engine_focus(self, wine_focus, kwin, has_focus, sleep):
        self.assertTrue(drive.focus(tries=2))
        wine_focus.assert_called_once_with()
        self.assertEqual(has_focus.call_count, 3)

    @patch("drive.has_focus", return_value=False)
    @patch("drive._focus_wine")
    def test_capture_refresh_leaves_unfocused_game_alone(self, wine_focus, has_focus):
        self.assertFalse(drive.refresh_capture_window())
        wine_focus.assert_not_called()

    @patch("drive.has_focus", side_effect=[True, True, True, False])
    @patch("drive._focus_wine", return_value=True)
    def test_capture_refresh_checks_focus_before_and_after(self, wine_focus, has_focus):
        self.assertTrue(drive.refresh_capture_window())
        self.assertFalse(drive.refresh_capture_window())
        self.assertEqual([call.args for call in wine_focus.call_args_list], [("--refresh-capture-window",)] * 2)


class TestScreenshot(unittest.TestCase):
    def setUp(self):
        # The capture guard's view of the desktop: the game (pid 4242, not in gamescope) is KWin's active window.
        game = {"id": "{game}", "cls": drive.WINDOW_CLASS, "caption": "HELLDIVERS 2", "pid": 4242}
        for name, value in (("_game_process", (4242, {})), ("_gamescope_display", None), ("_active_window", game)):
            patcher = patch.object(drive, name, return_value=value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def render(self, command, *, blank=False):
        image = Image.new("RGB", (32, 32), "black")
        if not blank:
            image.putpixel((16, 16), (255, 0, 0))
        output = Path(command[command.index("-o") + 1])
        self.assertTrue(output.is_absolute())
        image.save(output)
        return subprocess.CompletedProcess(command, 0, "", "")

    def test_blank_window_preserves_prior_capture(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "game.png"
            path.write_bytes(b"prior shot")
            with patch.object(drive, "has_focus", return_value=True), patch.object(
                drive.subprocess, "run", side_effect=lambda command, **_: self.render(command, blank=True)
            ):
                with self.assertRaisesRegex(drive.DriveError, "blank game window"):
                    drive.shot(path)
            self.assertEqual(path.read_bytes(), b"prior shot")
            self.assertEqual(list(path.parent.iterdir()), [path])

    def test_losing_focus_discards_capture(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "game.png"
            with patch.object(drive, "has_focus", side_effect=[True, False]), patch.object(
                drive.subprocess, "run", side_effect=lambda command, **_: self.render(command)
            ):
                with self.assertRaisesRegex(drive.DriveError, "lost focus.*deleted unread"):
                    drive.shot(path)
            self.assertFalse(path.exists())

    def test_focused_game_publishes_valid_capture(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "game.png"
            with patch.object(drive, "has_focus", return_value=True), patch.object(
                drive.subprocess, "run", side_effect=lambda command, **_: self.render(command)
            ):
                self.assertEqual(drive.shot(path), path)
            with Image.open(path) as image:
                self.assertEqual(image.getpixel((16, 16)), (255, 0, 0))
