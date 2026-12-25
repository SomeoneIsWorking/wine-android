"""The benchmark programs (bench/, docs/plans/benchmarks.md): their build and a measured run.

A device run starts a bench through games.launch, samples the CPU time of each of its threads
from /proc from the bench's <result>.measuring marker until it exits, and saves the bench's
frame-time result with the CPU table and SurfaceFlinger's timestats under
scratch/<bench>/<label>-<time>/. A sleeping device is woken for the
run and put back to sleep after it.
A host run does the same under this machine's Wine with the fork's x64 DLLs, in a hidden window.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import time
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from . import dxvk, games
from .config import BUILD, DXVK_SRC, HOST_PACKAGE, REPO, Toolchains
from .games import PREFIX
from .process import run

if TYPE_CHECKING:
    from .device import Device  # device imports the stage, which imports this module

SOURCE = REPO / "bench"
OUTPUT = BUILD / "bench"
HOST_RUN = BUILD / "bench-host"
HOST_PREFIX = BUILD / "bench-host/prefix"

# Program per bench: its source folder under bench/ and the exe it builds
PROGRAMS = {
    "d3d11-bench": ("d3d11", "d3d11_bench.exe"),
    "swapchain-bench": ("swapchain", "swapchain_bench.exe"),
}

CLOCK_TICKS = 100  # USER_HZ on these Linux and Android kernels
START_TIMEOUT_S = 60
RUN_TIMEOUT_S = 300


def build(tc: Toolchains) -> None:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    compiler = tc.llvm_mingw / "bin/x86_64-w64-mingw32-clang++"
    for folder, exe in PROGRAMS.values():
        # GUI subsystem: a console program gets a conhost.exe a game launch does not have
        run([compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-static", "-mwindows",
             "-I", DXVK_SRC / "include/vulkan/include", "-o", OUTPUT / exe,
             SOURCE / folder / "bench.cpp", "-ld3d11", "-ldxgi"])


def programs() -> list[Path]:
    return [OUTPUT / exe for _, exe in PROGRAMS.values()]


@dataclass(frozen=True)
class ThreadSample:
    name: str
    ticks: int


class DeviceProbe:
    """Reads a device's /proc and the prefix as the app."""

    interval_s = 0.5  # each read is an adb round trip

    def __init__(self, device: Device, marker: str) -> None:
        self.device = device
        self.marker = marker

    def comms(self) -> str:
        # A process may end between the glob and the read, hence exit 0
        return self.device.run_as('grep -H "" /proc/[0-9]*/comm 2>/dev/null; exit 0')

    def stats(self, pid: str) -> str:
        # A thread may end between the glob and the read, hence exit 0
        return self.device.run_as(f"cat /proc/{pid}/task/*/stat 2>/dev/null; exit 0")

    def measuring(self) -> bool:
        return "yes" in self.device.run_as(f"if [ -f {self.marker} ]; then echo yes; fi")


class HostProbe:
    """Reads this machine's /proc and the run folder."""

    interval_s = 0.05

    def __init__(self, marker: Path) -> None:
        self.marker = marker

    def comms(self) -> str:
        lines = []
        for path in Path("/proc").glob("[0-9]*/comm"):
            try:
                lines.append(f"{path}:{path.read_text().strip()}")
            except OSError:  # the process ended
                continue
        return "\n".join(lines)

    def stats(self, pid: str) -> str:
        lines = []
        for path in Path(f"/proc/{pid}/task").glob("*/stat"):
            try:
                lines.append(path.read_text().strip())
            except OSError:  # the thread ended
                continue
        return "\n".join(lines)

    def measuring(self) -> bool:
        return self.marker.exists()


def _pid(probe: DeviceProbe | HostProbe, exe: str) -> str:
    for line in probe.comms().splitlines():
        path, _, comm = line.partition(":")
        # Wine names the process after its exe; the kernel keeps 15 characters
        if comm == exe[:15]:
            return path.split("/")[2]
    return ""


def _threads(probe: DeviceProbe | HostProbe, pid: str) -> dict[str, ThreadSample]:
    """utime + stime of each live thread, by tid; empty once the process has exited."""
    samples = {}
    for line in probe.stats(pid).splitlines():
        if ")" not in line:
            continue
        head, _, tail = line.rpartition(")")
        tid, _, name = head.partition(" (")
        fields = tail.split()
        if fields[0] == "Z":  # exited, not yet reaped by its parent
            continue
        samples[tid] = ThreadSample(name, int(fields[11]) + int(fields[12]))
    return samples


def _cpu(probe: DeviceProbe | HostProbe, exe: str) -> str:
    """CPU per thread from the bench's measuring marker until it exits, as a table."""
    deadline = time.monotonic() + START_TIMEOUT_S
    pid = ""
    while not pid:
        if time.monotonic() > deadline:
            raise SystemExit(f"{exe} did not start within {START_TIMEOUT_S} s")
        time.sleep(0.5)
        pid = _pid(probe, exe)
    deadline = time.monotonic() + RUN_TIMEOUT_S
    while not probe.measuring():
        if time.monotonic() > deadline:
            raise SystemExit(f"{exe} did not start measuring")
        time.sleep(probe.interval_s)
    first, start = _threads(probe, pid), time.monotonic()
    last, end = dict(first), start  # a thread that ends keeps its last sample
    deadline = start + RUN_TIMEOUT_S
    while time.monotonic() < deadline:
        time.sleep(probe.interval_s)
        sample = _threads(probe, pid)
        if not sample:
            if end == start:
                return "the bench ended before its threads were sampled twice\n"
            return _cpu_table(first, last, end - start)
        last.update(sample)
        end = time.monotonic()
    raise SystemExit(f"{exe} still running after {RUN_TIMEOUT_S} s")


def _cpu_table(first: dict[str, ThreadSample], last: dict[str, ThreadSample],
               seconds: float) -> str:
    rows = []
    for tid, end in last.items():
        start = first.get(tid, ThreadSample(end.name, 0))
        rows.append((end.ticks - start.ticks, tid, end.name))
    rows.sort(reverse=True)
    total = sum(ticks for ticks, _, _ in rows)
    lines = [f"window_s {seconds:.1f}", f"total_cpu_pct {100 * total / CLOCK_TICKS / seconds:.1f}"]
    for ticks, tid, name in rows:
        if ticks:
            lines.append(f"{100 * ticks / CLOCK_TICKS / seconds:6.1f}%  {tid:>6}  {name}")
    return "\n".join(lines) + "\n"


def measure(device: Device, name: str, renderer: str, label: str,
            refresh: int | None = None, embedded: bool = False) -> Path:
    """Runs a bench once and saves its result; returns the result folder."""
    exe = PROGRAMS[name][1]
    result = games.GAMES[name].args[0]  # C:\logs\<name>.txt
    marker = f"{PREFIX}/drive_c/{result[3:].replace(chr(92), '/')}.measuring"
    was_awake = device.awake()
    device.wake()
    device.shell("dumpsys SurfaceFlinger --timestats -disable -clear -enable")
    try:
        games.launch(device, name, renderer, None, {}, [], refresh=refresh, embedded=embedded)
        cpu = _cpu(DeviceProbe(device, marker), exe)
        timestats = device.query("dumpsys SurfaceFlinger --timestats -dump")
        out = games.collect(device, name, label)
    finally:
        device.shell("dumpsys SurfaceFlinger --timestats -disable -clear")
        device.shell(f"am force-stop {HOST_PACKAGE}")
        if not was_awake:
            device.sleep()
    (out / "cpu.txt").write_text(cpu)
    (out / "timestats.txt").write_text(timestats)
    return out


def sample(device: Device, exe: str, label: str, seconds: float) -> Path:
    """CPU per thread of a running exe and SurfaceFlinger's timestats over a window, without
    relaunching; saved under scratch/sample/<label>-<time>/."""
    probe = DeviceProbe(device, "")
    pid = _pid(probe, exe)
    if not pid:
        raise SystemExit(f"{exe} is not running")
    device.shell("dumpsys SurfaceFlinger --timestats -disable -clear -enable")
    try:
        first, start = _threads(probe, pid), time.monotonic()
        time.sleep(seconds)
        last, end = _threads(probe, pid), time.monotonic()
        timestats = device.query("dumpsys SurfaceFlinger --timestats -dump")
    finally:
        device.shell("dumpsys SurfaceFlinger --timestats -disable -clear")
    out = REPO / "scratch" / "sample" / f"{label}-{time.strftime('%H%M%S')}"
    out.mkdir(parents=True)
    (out / "cpu.txt").write_text(_cpu_table(first, last, end - start))
    (out / "timestats.txt").write_text(timestats)
    print(out)
    return out


def measure_host(name: str, label: str) -> Path:
    """Runs a bench under this machine's Wine with the fork's x64 DLLs, in a hidden window."""
    folder, exe = PROGRAMS[name]
    out = REPO / "scratch" / name / f"{label}-{time.strftime('%H%M%S')}"
    out.mkdir(parents=True)
    work = HOST_RUN / folder
    work.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(OUTPUT / exe, work / exe)
    dlls = games.GAMES[name].dlls
    for dll in dlls:
        shutil.copyfile(dxvk.INSTALL / "x64" / f"{dll}.dll", work / f"{dll}.dll")
    result = out / f"{exe.removesuffix('.exe')}.txt"
    env = dict(os.environ, WINEPREFIX=str(HOST_PREFIX), WINEDEBUG="-all",
               WINEDLLOVERRIDES=",".join(dlls) + "=n,b", DXVK_LOG_PATH=str(out))
    if not (HOST_PREFIX / "system.reg").exists():
        subprocess.run(["wine", "wineboot", "--init"], env=env, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with subprocess.Popen(["wine", work / exe, f"Z:{result}", "--hidden"], cwd=work, env=env,
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as wine:
        try:
            cpu = _cpu(HostProbe(Path(f"{result}.measuring")), exe)
        finally:
            wine.wait(timeout=RUN_TIMEOUT_S)
    (out / "cpu.txt").write_text(cpu)
    print(out)
    return out
