"""A stand-in for adb: answers what the device tools ask from a folder of canned answers, and writes
down every command. FAKE_DEVICE names the folder: `power`, `stacks`, `volume` (which the mute key turns to 0), `events` (followed as it grows),
`clock` (the GPU's) and `app`, the app's data directory, where what it is asked to do as the app is
really done; `commands` is the record of the rest."""

from __future__ import annotations

import os
import shlex
import subprocess
import sys
import time
from pathlib import Path


def follow(path: Path) -> None:
    with path.open() as events:
        while path.exists():
            line = events.readline()
            if line:
                print(line, end="", flush=True)
            else:
                time.sleep(0.02)


def main() -> None:
    folder = Path(os.environ["FAKE_DEVICE"])
    # adb joins a shell command's arguments, and keeps those of exec-in and exec-out apart
    kind, *arguments = sys.argv[1:]
    asked = shlex.split(" ".join(arguments)) if kind == "shell" and "run-as" in arguments[0] else arguments
    if asked[:1] == ["run-as"]:
        sys.exit(subprocess.run(asked[2:], cwd=folder / "app").returncode)
    command = " ".join(sys.argv[1:]).removeprefix("shell ")
    if command == "getevent -l":
        follow(folder / "events")
        return
    if command.startswith("timeout ") and "getevent -l" in command:
        print((folder / "events").read_text())
        return
    if command == "dumpsys power":
        print((folder / "power").read_text())
        return
    if command == "am stack list":
        print((folder / "stacks").read_text())
        return
    if command == "cmd media_session volume --stream 3 --get":
        print(f"[V] volume is {(folder / 'volume').read_text()} in range [0..15]")
        return
    if command.startswith("cat /sys/"):
        for file in command.split()[1:]:
            print((folder / "clock").read_text().strip() if file.endswith("/cur_freq") else "0")
        return
    with (folder / "commands").open("a") as record:
        record.write(command + "\n")
    if command == "input keyevent 164" and not (folder / "no-mute").exists():
        (folder / "volume").write_text("0")


if __name__ == "__main__":
    main()
