"""The media sound of a borrowed device: off before anything runs on it."""

from __future__ import annotations

import re
import time
from collections.abc import Callable

VOLUME = "cmd media_session volume --stream 3"
MUTE = "input keyevent 164"  # a toggle; --set does nothing on Huawei's tablet

Query = Callable[[str], str]


def volume(query: Query) -> int:
    """The media volume, 0 while it is muted."""
    said = re.search(r"volume is (\d+)", query(f"{VOLUME} --get"))
    if not said:
        raise SystemExit("the device does not tell its volume, so nothing runs on it")
    return int(said[1])


def mute(query: Query) -> bool:
    """Mutes the device and makes sure of it, or ends the program; returns whether it had to."""
    if volume(query) == 0:
        return False
    query(MUTE)
    deadline = time.monotonic() + 3
    while volume(query) != 0:
        if time.monotonic() > deadline:
            raise SystemExit("the device's sound does not go off, so nothing runs on it")
        time.sleep(0.2)
    return True
