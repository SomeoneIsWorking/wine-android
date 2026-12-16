"""Installs the host app and the stage on a device over adb.

The stage goes into the app's files/ through run-as (adb's own context may not write there), as
a tar stream of the files that changed since the last push to that device.
"""

from __future__ import annotations

import io
import json
import subprocess
import tarfile
import time
from pathlib import Path

from . import host_apk, stage
from .config import BUILD, HOST_PACKAGE, Toolchains
from .process import output, run


class Device:
    def __init__(self, serial: str | None) -> None:
        self.adb = ["adb", *(["-s", serial] if serial else [])]
        self.serial = serial or "default"

    def shell(self, command: str) -> None:
        run([*self.adb, "shell", command])

    def query(self, command: str) -> str:
        """Runs a shell command as adb's user; returns its output."""
        return output([*self.adb, "shell", command])

    def wake(self) -> None:
        """Turns the screen on with the keyguard dismissed; a hidden surface never presents."""
        self.shell("input keyevent KEYCODE_WAKEUP")
        self.shell("wm dismiss-keyguard")
        for _ in range(20):
            awake = "mWakefulness=Awake" in self.query("dumpsys power")
            if awake and "isKeyguardShowing=false" in self.query("dumpsys window"):
                return
            time.sleep(0.5)
        raise SystemExit("the screen stays off or locked; unlock the device and run again")

    def sleep(self) -> None:
        self.shell("input keyevent KEYCODE_HOME")
        self.shell("input keyevent KEYCODE_SLEEP")

    def run_as(self, command: str) -> str:
        """Runs a shell command in the app's data directory as the app; returns its output."""
        return subprocess.run(
            [*self.adb, "shell", f"run-as {HOST_PACKAGE} sh -c '{command}'"],
            check=True, capture_output=True, text=True,
        ).stdout

    def write_file(self, path: str, data: bytes) -> None:
        """Writes a file under the app's data directory."""
        subprocess.run(
            [*self.adb, "exec-in", "run-as", HOST_PACKAGE, "sh", "-c", f"cat > {path}"],
            input=data, check=True,
        )

    def extract(self, archive: bytes) -> None:
        subprocess.run(
            [*self.adb, "exec-in", "run-as", HOST_PACKAGE, "sh", "-c",
             "cd files && tar -xf -"],
            input=archive, check=True,
        )


def _changed(record: Path) -> tuple[list[Path], dict[str, list[int]]]:
    pushed = json.loads(record.read_text()) if record.exists() else {}
    current: dict[str, list[int]] = {}
    changed = []
    for path in sorted(stage.STAGE.rglob("*")):
        if path.is_dir():
            continue
        info = path.lstat()
        rel = path.relative_to(stage.STAGE).as_posix()
        current[rel] = [info.st_size, info.st_mtime_ns]
        if pushed.get(rel) != current[rel]:
            changed.append(path)
    return changed, current


def push_stage(device: Device) -> None:
    record = BUILD / f"stage-pushed-{device.serial}.json"
    if "yes" not in device.run_as("if [ -x files/arm64-v8a/bin/wineserver ]; then echo yes; fi"):
        record.unlink(missing_ok=True)  # a fresh install: push everything
    changed, current = _changed(record)
    print(f"pushing {len(changed)} changed files", flush=True)
    batch: list[Path] = []
    size = 0
    for path in [*changed, None]:
        if path is not None:
            batch.append(path)
            size += path.lstat().st_size
        if batch and (path is None or size > 256 << 20):
            buffer = io.BytesIO()
            with tarfile.open(fileobj=buffer, mode="w", format=tarfile.GNU_FORMAT) as tar:
                for item in batch:
                    tar.add(item, arcname=item.relative_to(stage.STAGE).as_posix())
            device.extract(buffer.getvalue())
            batch, size = [], 0
    record.write_text(json.dumps(current))


def install(tc: Toolchains, serial: str | None) -> None:
    device = Device(serial)
    run([*device.adb, "install", "-r", host_apk.APK])
    push_stage(device)
