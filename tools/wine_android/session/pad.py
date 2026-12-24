"""A controller of the session's own on the device, made with the system's hid tool."""

from __future__ import annotations

import json
import subprocess
import time
from collections.abc import Iterator
from contextlib import contextmanager

from ..device import Device
from .run import PAD_NAME

# A HID gamepad: 16 buttons, then two sticks of a byte an axis
PAD_DESCRIPTOR = bytes.fromhex(
    "05010905a1010509190129101500250175019510810205010930093109320935"
    "1581257f750895048102c0")

# Its buttons as a report's bits
PAD_A = 1
PAD_X = 8


class Pad:
    def __init__(self, device: Device, tool: subprocess.Popen[str]) -> None:
        self._device = device
        self._tool = tool

    def _say(self, **command: object) -> None:
        assert self._tool.stdin
        self._tool.stdin.write(json.dumps({"id": 1, **command}) + "\n")
        self._tool.stdin.flush()

    def register(self) -> None:
        self._say(command="register", name=PAD_NAME, vid=0x1209, pid=0x0001, bus="usb",
                  descriptor=list(PAD_DESCRIPTOR))
        time.sleep(3)

    def play(self, *states: tuple[int, int, int], hold: float) -> None:
        """Each state (buttons, left stick right and down, up to 127) held in turn, then all let go."""
        self._device.occupancy.check()
        with self._device.occupancy.lock:
            for buttons, x, y in (*states, (0, 0, 0)):
                self._say(command="report", report=[buttons & 0xFF, buttons >> 8, x & 0xFF, y & 0xFF, 0, 0])
                time.sleep(hold)
            self._device.occupancy.own_step_done()


@contextmanager
def controller(device: Device) -> Iterator[Pad]:
    """The controller, connected until left."""
    if "yes" not in device.query("if [ -x /system/bin/hid ]; then echo yes; fi"):
        raise RuntimeError("this system has no hid tool; do this one with a real controller")
    tool = subprocess.Popen([*device.adb, "shell", "hid", "-"], stdin=subprocess.PIPE, text=True)
    try:
        pad = Pad(device, tool)
        pad.register()
        yield pad
    finally:
        assert tool.stdin
        tool.stdin.close()
        tool.wait(timeout=10)
