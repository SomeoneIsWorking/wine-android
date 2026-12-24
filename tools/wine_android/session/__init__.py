"""One unattended run of the device checks: Hades at 1080p, what its passes cost the GPU, the frame
generator's time, the panel at 120 Hz and openSU's open checks, with everything it changed put back
(docs/device-checks.md)."""

from __future__ import annotations

from collections.abc import Callable
from pathlib import Path

from ..config import Toolchains
from ..device import Device, install
from .opensu_checks import Apks, opensu
from .run import Session
from .wine_checks import (
    Tools,
    generator,
    hades,
    hades_frame_cost,
    hades_threads,
    pads,
    panel_120,
    textures,
)

STEPS = ("host", "hades", "pads", "frame-cost", "threads", "textures", "generator", "panel", "opensu")


def unattended(device: Device, label: str, only: list[str] | None, tools: Tools, apks: Apks, rom: Path,
               stream_game: str | None, toolchains: Toolchains) -> bool:
    """Runs the steps, all or those named, in their order; returns whether every one of them ran."""
    chosen = [name for name in STEPS if not only or name in only]
    for needed in (tools.generator, tools.frames, tools.vkcaps, tools.frame_cost.program, apks.plain,
                   apks.debuggable, rom):
        if not needed.exists():
            raise SystemExit(f"{needed} is missing")
    layer = tools.frame_cost.layer() if "frame-cost" in chosen else Path()
    steps: dict[str, Callable[[Session], None]] = {
        "host": lambda _: install(device),
        "hades": lambda session: hades(session, tools),
        "pads": lambda session: pads(session, tools),
        "frame-cost": lambda session: hades_frame_cost(session, tools, layer),
        "threads": lambda session: hades_threads(session, tools, toolchains),
        "textures": lambda session: textures(session, tools),
        "generator": lambda session: generator(session, tools),
        "panel": panel_120,
        "opensu": lambda session: opensu(session, apks, rom, stream_game),
    }
    return Session(device, label).run({name: steps[name] for name in chosen})
