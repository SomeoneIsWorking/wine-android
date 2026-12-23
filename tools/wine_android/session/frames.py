"""Reads the frame intervals in SurfaceFlinger's timestats and the panel's mode."""

from __future__ import annotations

import re
from dataclasses import dataclass

REFRESH_60_MS = 1000 / 60


@dataclass(frozen=True)
class Intervals:
    """How many frames a layer showed after each interval, in whole ms as timestats counts them."""

    counts: dict[int, int]

    @property
    def total(self) -> int:
        return sum(self.counts.values())

    @property
    def rate(self) -> float:
        spent = sum(ms * count for ms, count in self.counts.items())
        # A 16.67 ms refresh is counted as 16
        return min(60.0, 1000 * self.total / spent) if spent else 0.0

    @property
    def late(self) -> int:
        return sum(count for ms, count in self.counts.items() if ms > 1.5 * REFRESH_60_MS)

    def steady_60(self) -> bool:
        """At most one interval in 200 is longer than a refresh and a half."""
        return self.total > 0 and self.late * 200 <= self.total

    def __str__(self) -> str:
        shown = " ".join(f"{ms}ms={count}" for ms, count in sorted(self.counts.items()) if count)
        return f"{self.rate:.1f} fps, {self.late} of {self.total} frames late ({shown})"


def intervals(timestats: str, layer: str) -> Intervals:
    """The present-to-present intervals of the layer with this name that showed the most frames."""
    best = Intervals({})
    for block in timestats.split("layerName = ")[1:]:
        if not block.startswith(layer):
            continue
        found = re.search(r"present2present histogram is as below:\s*\n([^\n]*)", block)
        if found:
            counts = {int(ms): int(n) for ms, n in re.findall(r"(\d+)ms=(\d+)", found[1])}
            best = max(best, Intervals(counts), key=lambda one: one.total)
    if not best.total:
        raise RuntimeError(f"timestats has no frames of a layer named {layer}")
    return best


def panel_rate(display: str) -> int:
    """The refresh rate of the device's own screen now, from `dumpsys display`."""
    active = re.search(r"mActiveModeId=(\d+)", display)
    if not active:
        raise RuntimeError("dumpsys display names no active mode")
    mode = re.search(rf"DisplayMode\{{id={active[1]},[^}}]*refreshRate=([\d.]+)", display)
    if not mode:
        raise RuntimeError(f"dumpsys display does not describe mode {active[1]}")
    return round(float(mode[1]))
