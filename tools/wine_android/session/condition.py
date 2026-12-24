"""The device's clocks, heat and the caps its heat management sets, second by second, as adb's shell reads them."""

from __future__ import annotations

from dataclasses import dataclass
from statistics import fmean

from .run import Repeated, Session

GPU_CLOCK = "/sys/class/devfreq/gpufreq/cur_freq"
_POLICIES = "/sys/devices/system/cpu/cpufreq/policy"
_THERMAL = "/sys/class/thermal"
# Kirin T90A: three processor clusters, small to big; the zone the power budget is worked out from; the caps
_FILES = {
    "gpu_hz": GPU_CLOCK,
    "small_khz": f"{_POLICIES}0/scaling_cur_freq",
    "middle_khz": f"{_POLICIES}1/scaling_cur_freq",
    "big_khz": f"{_POLICIES}2/scaling_cur_freq",
    "soc_mc": f"{_THERMAL}/thermal_zone0/temp",
    "gpu_cap": f"{_THERMAL}/cooling_device0/cur_state",
    "small_cap": f"{_THERMAL}/cooling_device1/cur_state",
    "middle_cap": f"{_THERMAL}/cooling_device2/cur_state",
    "big_cap": f"{_THERMAL}/cooling_device3/cur_state",
}


@dataclass(frozen=True)
class Condition:
    """One reading, a figure for each of the files; a figure that cannot be read is an error."""

    figures: dict[str, int]


class Watch(Repeated):
    """Reads the device's condition once a second until left, then writes it to the session's folder."""

    def __init__(self, session: Session, name: str) -> None:
        super().__init__(self._read, 1)
        self.seen: list[Condition] = []
        self._session = session
        self._file = session.out / f"{name}-condition.csv"

    def _read(self) -> None:
        said = self._session.device.query(f"cat {' '.join(_FILES.values())}").split()
        self.seen.append(Condition(dict(zip(_FILES, map(int, said), strict=True))))

    def __exit__(self, *left: object) -> None:
        super().__exit__(*left)
        rows = [",".join(_FILES)] + [",".join(map(str, one.figures.values())) for one in self.seen]
        self._file.write_text("\n".join(rows) + "\n")
        if self.error:
            raise RuntimeError(f"the device's condition could not be read: {self.error}")

    def mean(self, figure: str) -> float:
        return fmean(one.figures[figure] for one in self.seen)

    def __str__(self) -> str:
        capped = sum(one.figures["gpu_cap"] > 0 for one in self.seen)
        return (f"GPU at {self.mean('gpu_hz') / 1e6:.0f} MHz, capped for heat in {capped} of {len(self.seen)} s; "
                f"big cores at {self.mean('big_khz') / 1e6:.2f} GHz; chip at {self.mean('soc_mc') / 1000:.0f} C")
