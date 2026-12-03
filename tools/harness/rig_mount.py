"""Confirm that the held receiver and camera share the native first-person rig."""

import re

from aim import LogTail, STAMP, wait_for
from trace import stamp_s


SAMPLE = re.compile(STAMP + r"(?:Hold: (?:mask=|player not proven)|State: left the native view\b)")
MOUNT = re.compile(
    r"\bkind=6 record_ours=1 request_weapon=(\d+) wielded=(\d+) "
    r"gun_parent=rig camera_parent_is_rig_eye=1 pose_armed=1 pose_error=0\b.* \bholding=0\b"
)


def settled_mount(lines, entity):
    """Return the last two matching samples across one settled diagnostic interval."""
    samples = [(match[1], line) for line in lines if (match := SAMPLE.match(line))]
    if len(samples) < 2:
        return None
    previous, current = samples[-2:]
    elapsed = (stamp_s(current[0]) - stamp_s(previous[0])) % 86400
    if not 0.75 <= elapsed <= 2.5:
        return None
    expected = (str(entity), str(entity))
    if all((mount := MOUNT.search(line)) and mount.groups() == expected for _, line in (previous, current)):
        return [previous[1], current[1]]
    return None


def wait_mounted(log, entity, timeout=3.5):
    tail = LogTail(log)
    if wait_for(tail, lambda lines: settled_mount(lines, entity), timeout):
        return settled_mount(tail.lines, entity)
    return None
