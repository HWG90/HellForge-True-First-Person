from pathlib import Path
import sys
import unittest
from unittest.mock import patch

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
