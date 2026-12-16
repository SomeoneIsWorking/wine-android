"""Installs the host app and the stage on a device over adb.

The stage goes into the app's files/ through run-as (adb's own context may not write there), as
a tar stream of the files that changed since the last push to that device; files the stage no
longer has are deleted there.
"""

from __future__ import annotations

import io
import json
import subprocess
import tarfile
import time
from pathlib import Path, PurePosixPath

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

    def remove(self, paths: list[str]) -> None:
        """Deletes files under the app's files/, then the folders that held only them."""
        folders = {parent.as_posix() for path in paths for parent in PurePosixPath(path).parents}
        folders.discard(".")
        deepest_first = sorted(folders, key=lambda folder: folder.count("/"), reverse=True)
        subprocess.run(
            [*self.adb, "exec-in", "run-as", HOST_PACKAGE, "sh", "-c", "cd files && xargs -0 rm -f"],
            input="\0".join(paths).encode(), check=True,
        )
        subprocess.run(
            [*self.adb, "exec-in", "run-as", HOST_PACKAGE, "sh", "-c",
             'cd files && while IFS= read -r d; do find "$d" -maxdepth 0 -type d -empty -delete; done'],
            input="\n".join(deepest_first).encode() + b"\n", check=True,
        )

    def extract(self, archive: bytes) -> None:
        subprocess.run(
            [*self.adb, "exec-in", "run-as", HOST_PACKAGE, "sh", "-c",
             "cd files && tar -xf -"],
            input=archive, check=True,
        )


def _changed(record: Path) -> tuple[list[Path], list[str], dict[str, list[int]]]:
    """Stage files changed since the last push, files pushed then but gone from the stage, and the
    stage's current record."""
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
    removed = sorted(set(pushed) - set(current))
    return changed, removed, current


def push_stage(device: Device) -> None:
    record = BUILD / f"stage-pushed-{device.serial}.json"
    if "yes" not in device.run_as("if [ -x files/arm64-v8a/bin/wineserver ]; then echo yes; fi"):
        record.unlink(missing_ok=True)  # a fresh install: push everything
    changed, removed, current = _changed(record)
    print(f"pushing {len(changed)} changed files, removing {len(removed)}", flush=True)
    if removed:
        device.remove(removed)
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
