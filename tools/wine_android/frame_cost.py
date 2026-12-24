"""re-harness's frame_cost in a game on the device: what each render pass costs the GPU.

Wine forks and executes a game's process itself, so Android's Vulkan loader, which learns of layers from
the app framework, enables none in it. The fork's win32u puts the layer WINE_VULKAN_LAYER names in front of
the loader (dlls/win32u/vulkan_layer.c), below its merging of render passes: the layer times the passes
the driver gets. It finds its settings beside itself and writes the run there (re-harness docs/frame-cost.md).
"""

from __future__ import annotations

import io
import subprocess
import sys
import tarfile
import time
from collections.abc import Mapping
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .config import HOST_PACKAGE
from .process import output

if TYPE_CHECKING:
    from .device import (
        Device,  # device imports the stage, which imports the checks' modules
    )

FOLDER = "files/frame-cost"  # in the app's data directory
LAYER = "libframe_cost.so"
BATCHES = "batches.jsonl"


@dataclass(frozen=True)
class Tool:
    program: Path  # re-harness tools/frame_cost.py
    ndk: Path

    def layer(self) -> Path:
        """The layer for the device, built where it changed."""
        return self._library("build", "--ndk", str(self.ndk))

    def host_layer(self) -> Path:
        """The layer for this machine."""
        return self._library("build")

    def _library(self, *command: str) -> Path:
        return Path(self._run(*command).strip().splitlines()[-1]) / LAYER

    def report(self, step: str, run: Path, last: int) -> str:
        """`hotspots` or `switched` over the run's last batches."""
        return self._run(step, str(run), "--last", str(last))

    def _run(self, *command: str) -> str:
        return output([sys.executable, self.program, *command])


def settings(program: str, options: Mapping[str, str]) -> str:
    lines = {"program": program} | dict(options)
    return "".join(f"{name}={value}\n" for name, value in lines.items())


def prepare(device: Device, layer: Path, program: str, options: Mapping[str, str]) -> dict[str, str]:
    """Puts the layer and its settings into an empty folder of the app; the environment that loads it."""
    remove(device)
    device.run_as(f"mkdir -p {FOLDER}")
    device.write_file(f"{FOLDER}/{LAYER}", layer.read_bytes())
    # The swapchain stays as the game asks for it; screencap takes the pictures here
    device.write_file(f"{FOLDER}/settings", settings(program, {"pictures": "0", **options}).encode())
    return {"WINE_VULKAN_LAYER": f"{device.run_as('pwd').strip()}/{FOLDER}/{LAYER}"}


def remove(device: Device) -> None:
    device.run_as(f"rm -rf {FOLDER}")


def _count(device: Device) -> int:
    return int(device.run_as(f"if [ -f {FOLDER}/{BATCHES} ]; then wc -l < {FOLDER}/{BATCHES}; else echo 0; fi"))


def wait_for(device: Device, more: int, timeout: float) -> None:
    """Waits until the running game wrote this many more batches."""
    refused = device.run_as(f"if [ -f {FOLDER}/refused ]; then cat {FOLDER}/refused; fi").strip()
    if refused:
        raise RuntimeError(f"the layer refused to measure: {refused}")
    first = _count(device)
    if not first:
        raise RuntimeError("the layer timed nothing: the installed Wine may lack win32u's vulkan_layer.c, "
                           "or the game draws nothing")
    deadline = time.monotonic() + timeout
    while _count(device) < first + more:
        if time.monotonic() > deadline:
            raise RuntimeError(f"the game drew no {more} batches in {timeout:.0f} s")
        time.sleep(1)


def fetch(device: Device, run: Path) -> None:
    """Copies the run, without the layer, into a new folder of this machine."""
    packed = subprocess.run(
        [*device.adb, "exec-out", "run-as", HOST_PACKAGE, "sh", "-c", f"cd {FOLDER} && tar -cf - ."],
        check=True, capture_output=True).stdout
    run.mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(packed)) as tar:
        members = [member for member in tar if Path(member.name).name != LAYER]
        tar.extractall(run, members=members, filter="data")
    # The game may have been writing its next batch
    batches = run / BATCHES
    whole, _, _ = batches.read_text().rpartition("\n")
    batches.write_text(whole + "\n")
