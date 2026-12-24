"""Holds the device for a session: its steps, what they found, and what puts the device back."""

from __future__ import annotations

import base64
import re
import subprocess
import threading
import time
from collections.abc import Callable, Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path

from ..config import REPO
from ..device import Device
from ..occupancy import InUse, Watch

PAD_NAME = "wine-android session pad"


@dataclass(frozen=True)
class Finding:
    check: str
    verdict: str  # pass, fail, look (a person judges the picture), not run
    figures: str


@dataclass(frozen=True)
class Restore:
    what: str
    action: Callable[[], object]
    disturbs: bool  # may close or start an app a person has in front


class Session:
    def __init__(self, device: Device, label: str) -> None:
        self.device = device
        self.out = REPO / "scratch" / "session" / f"{label}-{time.strftime('%H%M%S')}"
        self.out.mkdir(parents=True)
        self._findings: list[Finding] = []
        self._restores: list[Restore] = []
        self._restored: list[str] = []

    def found(self, check: str, verdict: str, figures: str) -> None:
        self._findings.append(Finding(check, verdict, figures))
        print(f"{check}: {verdict}: {figures}", flush=True)
        self._write()

    def on_end(self, what: str, action: Callable[[], object], disturbs: bool = False) -> None:
        """Puts `what` back when the session ends, once however many steps ask for it."""
        if all(kept.what != what for kept in self._restores):
            self._restores.append(Restore(what, action, disturbs))

    def shot(self, name: str) -> Path:
        path = self.out / f"{name}.png"
        path.write_bytes(subprocess.run([*self.device.adb, "exec-out", "screencap", "-p"],
                                        check=True, capture_output=True).stdout)
        return path

    def as_app(self, package: str, script: str) -> str:
        """Runs a shell script as a debuggable app in its data directory; returns its output."""
        packed = base64.b64encode(script.encode()).decode()
        return self.device.query(f"run-as {package} sh -c 'echo {packed} | base64 -d | sh'")

    def _silence(self) -> None:
        """No sound from here on; without that the session does not start."""
        volume = "cmd media_session volume --stream 3"
        loud = re.search(r"volume is (\d+)", self.device.query(f"{volume} --get"))
        if not loud:
            raise InUse("the device does not tell its volume, so its sound cannot be put off")
        self.on_end(f"the media volume, {loud[1]}", lambda: self.device.shell(f"{volume} --set {loud[1]}"))
        self.device.shell(f"{volume} --set 0")

    def run(self, steps: dict[str, Callable[[Session], None]]) -> bool:
        """Runs the steps in order; a failing one does not keep the next from running, a person does.
        Returns whether every step ran."""
        stopped = ""
        left = list(steps)
        watch = None
        try:
            self.device.occupancy.check()
            watch = Watch(self.device.adb, self.device.occupancy, PAD_NAME)
            self.on_end("the screen off", self.device.sleep, disturbs=True)
            self._silence()
            for name, step in steps.items():
                print(f"== {name}", flush=True)
                try:
                    step(self)
                except InUse:
                    raise
                except (Exception, SystemExit) as error:
                    self.found(name, "fail", f"the check broke off: {_reason(error)}")
                left.remove(name)
        except (InUse, KeyboardInterrupt) as error:
            stopped = str(error) or "stopped by hand"
        finally:
            if watch:
                watch.close()
        for name in left:
            self.found(name, "not run", stopped)
        self._put_back(in_use=bool(stopped))
        self._write()
        print((self.out / "result.txt").read_text())
        return not left

    def _put_back(self, in_use: bool) -> None:
        for restore in reversed(self._restores):
            if in_use and restore.disturbs:
                self._restored.append(f"LEFT, someone may use the device: {restore.what}")
                continue
            try:
                restore.action()
                self._restored.append(f"done: {restore.what}")
            except (Exception, SystemExit) as error:
                self._restored.append(f"FAILED: {restore.what}: {_reason(error)}")

    def _write(self) -> None:
        width = max((len(finding.check) for finding in self._findings), default=0)
        lines = [f"{f.check:<{width}}  {f.verdict:<7}  {f.figures}" for f in self._findings]
        if self._restored:
            lines += ["", "Put back:", *(f"  {line}" for line in self._restored)]
        (self.out / "result.txt").write_text("\n".join(lines) + "\n")


def _reason(error: BaseException) -> str:
    detail = getattr(error, "stderr", None)
    text = f"{error} {detail or ''}".strip() or type(error).__name__
    return " ".join(text.split())[:300]


@contextmanager
def background(command: list[str], log: Path) -> Iterator[None]:
    """A helper program that runs during a step, its output in a file."""
    with log.open("wb") as output:
        program = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=output,
                                   stderr=subprocess.STDOUT)
        try:
            yield
        finally:
            program.terminate()
            program.wait()


class Repeated:
    """Runs a step again and again beside the main one, until left; what broke it is in `error`."""

    def __init__(self, step: Callable[[], object], every: float) -> None:
        self.error: BaseException | None = None
        self._step = step
        self._every = every
        self._ended = threading.Event()
        self._thread = threading.Thread(target=self._loop, daemon=True)

    def _loop(self) -> None:
        while not self._ended.is_set():
            try:
                self._step()
            except (Exception, SystemExit) as error:
                self.error = error
                return
            self._ended.wait(self._every)

    def __enter__(self) -> Repeated:
        self._thread.start()
        return self

    def __exit__(self, *_: object) -> None:
        self._ended.set()
        self._thread.join()
