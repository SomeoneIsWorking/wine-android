"""The benchmark programs (bench/, docs/plans/benchmarks.md): their build and a measured run.

A run starts a bench through games.launch, samples the CPU time of each of its threads from
/proc from the bench's <result>.measuring marker until it exits, and saves the bench's frame-time result with the CPU table and
SurfaceFlinger's timestats under scratch/<bench>/<label>-<time>/. The device is woken for the
run and put back to sleep after it.
"""

from __future__ import annotations

import time
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from . import games
from .games import PREFIX
from .config import BUILD, HOST_PACKAGE, REPO, Toolchains
from .process import run

if TYPE_CHECKING:
    from .device import Device  # device imports the stage, which imports this module

SOURCE = REPO / "bench"
OUTPUT = BUILD / "bench"

# Program per bench: its source folder under bench/ and the exe it builds
PROGRAMS = {"d3d11-bench": ("d3d11", "d3d11_bench.exe")}

CLOCK_TICKS = 100  # USER_HZ on Android's arm64 kernels
START_TIMEOUT_S = 60
RUN_TIMEOUT_S = 300


def build(tc: Toolchains) -> None:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    compiler = tc.llvm_mingw / "bin/x86_64-w64-mingw32-clang++"
    for folder, exe in PROGRAMS.values():
        run([compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-static",
             "-o", OUTPUT / exe, SOURCE / folder / "bench.cpp", "-ld3d11", "-ldxgi"])


def programs() -> list[Path]:
    return [OUTPUT / exe for _, exe in PROGRAMS.values()]


@dataclass(frozen=True)
class ThreadSample:
    name: str
    ticks: int


def _pid(device: Device, exe: str) -> str:
    # A process may end between the glob and the read, hence exit 0
    text = device.run_as('grep -H "" /proc/[0-9]*/comm 2>/dev/null; exit 0')
    for line in text.splitlines():
        path, _, comm = line.partition(":")
        # Wine names the process after its exe; the kernel keeps 15 characters
        if comm == exe[:15]:
            return path.split("/")[2]
    return ""


def _threads(device: Device, pid: str) -> dict[str, ThreadSample]:
    """utime + stime of each thread, by tid; empty once the process has gone."""
    # A thread may end between the glob and the read, hence exit 0
    text = device.run_as(f"cat /proc/{pid}/task/*/stat 2>/dev/null; exit 0")
    samples = {}
    for line in text.splitlines():
        if ")" not in line:
            continue
        head, _, tail = line.rpartition(")")
        tid, _, name = head.partition(" (")
        fields = tail.split()
        samples[tid] = ThreadSample(name, int(fields[11]) + int(fields[12]))
    return samples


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


def measure(device: Device, name: str, renderer: str, label: str) -> Path:
    """Runs a bench once and saves its result; returns the result folder."""
    exe = PROGRAMS[name][1]
    result = games.GAMES[name].args[0]  # C:\logs\<name>.txt
    marker = f"{PREFIX}/drive_c/{result[3:].replace(chr(92), '/')}.measuring"
    device.wake()
    device.shell("dumpsys SurfaceFlinger --timestats -disable -clear -enable")
    try:
        games.launch(device, name, renderer, None)
        deadline = time.monotonic() + START_TIMEOUT_S
        pid = ""
        while not pid:
            if time.monotonic() > deadline:
                raise SystemExit(f"{exe} did not start within {START_TIMEOUT_S} s")
            time.sleep(0.5)
            pid = _pid(device, exe)
        deadline = time.monotonic() + RUN_TIMEOUT_S
        while "yes" not in device.run_as(f"if [ -f {marker} ]; then echo yes; fi"):
            if time.monotonic() > deadline:
                raise SystemExit(f"{exe} did not start measuring")
            time.sleep(0.5)
        first, start = _threads(device, pid), time.monotonic()
        last, end = first, start
        deadline = start + RUN_TIMEOUT_S
        while time.monotonic() < deadline:
            time.sleep(1)
            sample = _threads(device, pid)
            if not sample:
                break
            last, end = sample, time.monotonic()
        else:
            raise SystemExit(f"{exe} still running after {RUN_TIMEOUT_S} s")
        timestats = device.query("dumpsys SurfaceFlinger --timestats -dump")
        out = games.collect(device, name, label)
    finally:
        device.shell("dumpsys SurfaceFlinger --timestats -disable -clear")
        device.shell(f"am force-stop {HOST_PACKAGE}")
        device.sleep()
    (out / "cpu.txt").write_text(_cpu_table(first, last, end - start))
    (out / "timestats.txt").write_text(timestats)
    return out
