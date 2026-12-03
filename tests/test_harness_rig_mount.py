"""Reject a body-held rifle even when its first-person camera stays active."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "harness"))

from rig_mount import settled_mount


def hold(stamp, parent="rig", request=252, wielded=252):
    return (f"{stamp} Hold: mask=00000000 active=0 byte5=0 kind=6 record_ours=1 "
            f"request_weapon={request} wielded={wielded} gun_parent={parent} camera_parent_is_rig_eye=1 "
            "pose_armed=1 pose_error=0 node5_calls=+30 eye=- rig_eye=- holding=0 why=-")


class RigMountTests(unittest.TestCase):
    def test_stays_on_the_same_regular_rig(self):
        first = hold("17:26:14.795")
        second = hold("17:26:15.796")
        self.assertEqual(settled_mount([first, "17:26:15.700 State: aim in", second], 252), [first, second])

    def test_drops_to_the_body_with_camera_still_active(self):
        first = hold("20:38:34.114")
        body = hold("20:38:35.118", parent="body")
        earliest_return = hold("20:38:36.148")
        self.assertIsNone(settled_mount([first, body], 252))
        self.assertIsNone(settled_mount([first, body, earliest_return], 252))

    def test_wrong_weapon_or_rapid_entry_remains_unqualified(self):
        first = hold("20:38:33.817")
        self.assertIsNone(settled_mount([first, hold("20:38:33.850")], 252))
        self.assertIsNone(settled_mount([first, hold("20:38:34.817", request=254)], 252))
        self.assertIsNone(settled_mount([first, hold("20:38:34.817", wielded=254)], 252))

    def test_camera_exit_invalidates_previous_mount_samples(self):
        lines = [hold("20:38:33.817"), hold("20:38:34.817"), "20:38:35.118 State: left the native view"]
        self.assertIsNone(settled_mount(lines, 252))


if __name__ == "__main__":
    unittest.main()
