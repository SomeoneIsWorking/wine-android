"""Whether a person uses the device, asked before anything that wakes it, starts an app or sends input.

The device keeps the time of the last user activity, but input sent over adb by any tool moves it, and so does
an app that lets the screen go. A recent one that is not this tool's own step is therefore only a question: the
device's own input devices, which adb never passes through, are listened to, and a touch or key there is a person.
"""

from __future__ import annotations

import json
import os
import re
import signal
import subprocess
import threading
import time
from collections.abc import Callable
from pathlib import Path
from types import FrameType

from . import sound
from .config import HOST_PACKAGE

RECENT_MS = 10 * 60 * 1000
LISTEN_S = 15
# openSU keeps the screen on, so it stays shown long after the player has gone
IDLE_FRONT = ("com.huawei.android.launcher", "com.android.systemui", HOST_PACKAGE,
              "io.github.someoneisworking.opensu")
# A touch, key or cover switch; other axes may be sensors
TOUCHED = re.compile(r"EV_KEY|EV_SW|ABS_MT_")

Query = Callable[[str], str]


class InUse(SystemExit):
    """Somebody uses the device; the message says how that shows."""


def last_activity(power: str) -> tuple[int, int]:
    """The last user activity in `dumpsys power`: its uptime, and how long ago it was, in ms."""
    found = re.search(r"\blastUserActivityTime=(\d+) \((?:(\d+) ms ago|now)\)", power)
    if not found:
        raise InUse("the device is left alone: dumpsys power does not say when it was last used")
    return int(found[1]), int(found[2] or 0)


def front_app(stacks: str) -> str:
    """The package shown on the device's own screen, from `am stack list`; empty for none."""
    on_screen = False
    for line in stacks.splitlines():
        if "RootTask id=" in line:
            on_screen = "displayId=0" in line
        elif on_screen and "visible=true" in line:
            found = re.search(r"topActivity=ComponentInfo\{([^/}]+)/", line)
            if found:
                return found[1]
    return ""


class Occupancy:
    def __init__(self, query: Query, mark: Path) -> None:
        self.query = query
        self.mark = mark
        self.own_apps: set[str] = set(IDLE_FRONT)
        self.lock = threading.RLock()  # held over a step of its own and the note of its time

    def _own_time(self) -> int:
        return json.loads(self.mark.read_text()) if self.mark.exists() else -1

    def own_step_done(self) -> None:
        self.mark.parent.mkdir(parents=True, exist_ok=True)
        self.mark.write_text(json.dumps(last_activity(self.query("dumpsys power"))[0]))

    def check_front(self, power: str) -> None:
        if "mWakefulness=Awake" not in power:
            return
        app = front_app(self.query("am stack list"))
        if app and app not in self.own_apps:
            raise InUse(f"the device is in use: {app} is on its screen")

    def _listen(self) -> None:
        """Ends the program if a touch or key comes from the device's own input devices in LISTEN_S seconds."""
        heard = self.query(f"timeout {LISTEN_S} getevent -l 2>&1; true")
        if "add device" not in heard:
            raise InUse("the device is left alone: its own input cannot be listened to")
        for line in heard.splitlines():
            if line.startswith("/dev/input/") and TOUCHED.search(line):
                raise InUse(f"the device is in use: someone touches it ({' '.join(line.split())})")

    def check(self) -> None:
        """Ends the program if somebody uses the device or its sound cannot be put off."""
        with self.lock:
            power = self.query("dumpsys power")
            at, ago = last_activity(power)
            self.check_front(power)
            # After a restart the uptime begins again, below the kept one
            if ago < RECENT_MS and not at <= self._own_time() <= at + ago:
                self._listen()
                self.own_step_done()
            if sound.mute(self.query):
                self.own_step_done()

    def wait_until_free(self, seconds: float) -> None:
        """Returns once nobody uses the device; ends the program if somebody still does after `seconds`."""
        end = time.monotonic() + seconds
        while True:
            try:
                return self.check()
            except InUse:
                if time.monotonic() >= end:
                    raise
            time.sleep(1)


class Watch:
    """Follows the device's own input devices and its screen, and ends the run wherever it is, with
    InUse in the main thread, once somebody uses the device. What adb injects never passes through
    those devices."""

    def __init__(self, adb: list[str], occupancy: Occupancy, own_device: str) -> None:
        self.occupancy = occupancy
        self.own_device = own_device
        self.reason = ""
        self._ended = threading.Event()
        self._previous = signal.signal(signal.SIGINT, self._interrupted)
        self._events = subprocess.Popen([*adb, "shell", "getevent", "-l"], text=True, errors="replace",
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self._threads = [threading.Thread(target=target, daemon=True)
                         for target in (self._follow_input, self._follow_screen)]
        for thread in self._threads:
            thread.start()

    def _interrupted(self, _signal: int, _frame: FrameType | None) -> None:
        raise InUse(self.reason) if self.reason else KeyboardInterrupt

    def _stop(self, reason: str) -> None:
        if not self._ended.is_set():
            self._ended.set()
            self.reason = reason
            os.kill(os.getpid(), signal.SIGINT)

    def _follow_input(self) -> None:
        path, own = "", set()
        assert self._events.stdout
        for line in self._events.stdout:
            if found := re.match(r"add device \d+: (\S+)", line):
                path = found[1]
                own.discard(path)
            elif found := re.match(r'\s+name:\s+"(.*)"', line):
                if found[1] == self.own_device:
                    own.add(path)
            elif TOUCHED.search(line) and line.split(":")[0] not in own:
                self._stop(f"the device is in use: someone touched it ({' '.join(line.split())})")
        self._stop("the device's own input can no longer be followed")

    def _follow_screen(self) -> None:
        while not self._ended.wait(2):
            try:
                self.occupancy.check_front(self.occupancy.query("dumpsys power"))
            except InUse as in_use:
                self._stop(str(in_use))
            except subprocess.SubprocessError as error:
                self._stop(f"the device does not answer: {error}")

    def close(self) -> None:
        self._ended.set()
        self._events.terminate()
        self._events.wait()
        for thread in self._threads:
            thread.join()
        assert self._events.stdout
        self._events.stdout.close()
        signal.signal(signal.SIGINT, self._previous)
