"""A stand-in for adb: answers what the device tools ask from a folder of canned answers, and writes
down every command. FAKE_DEVICE names the folder: `power`, `stacks`, `events` (followed as it grows)
and any file named for the command it answers; `commands` is the record."""

from __future__ import annotations

import os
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
    command = " ".join(sys.argv[1:]).removeprefix("shell ")
    if command == "getevent -l":
        follow(folder / "events")
        return
    if command == "dumpsys power":
        print((folder / "power").read_text())
        return
    if command == "am stack list":
        print((folder / "stacks").read_text())
        return
    with (folder / "commands").open("a") as record:
        record.write(command + "\n")
    if command.endswith("--get"):
        print("[V] volume is 5 in range [0..15]")


if __name__ == "__main__":
    main()
