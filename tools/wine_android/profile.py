"""Where one thread of a running Windows program spends its time on the device.

`profile EXE LABEL` waits for EXE to start and, over the next S seconds, takes its main thread's
on-CPU samples with the device's simpleperf (cpu-clock, 1 ms, kernel included, frame-pointer
call chains), counts the process's instructions retired (user and kernel), and reads its scheduler state
and wait channel every 20 ms. It splits the samples by owner:

  fex-jit       x86 code FEX translated (anonymous executable memory)
  fex           FEX itself (libwow64fex.dll), by function, from the DLL's own symbol table
  wine-pe       Wine's ARM64 PE modules (ntdll.dll, wow64*.dll, ...)
  wine-unix     Wine's Unix libraries (ntdll.so, win32u.so, ...)
  native        other native libraries (libc, the Vulkan driver, ...)
  kernel        system calls and faults, also split by the owner of the code that entered it

Wine maps a PE module's file at its RVAs, so a sample's address in the file is its RVA.
Output -> scratch/profile/LABEL-<time>/: perf.data, stat.txt (instructions, CPU time),
schedstat.txt (run and wait ns, I/O), states.txt, maps.txt and summary.txt.
"""

from __future__ import annotations

import bisect
import subprocess
import time
from collections import Counter
from pathlib import Path
from typing import TYPE_CHECKING

from .bench import DeviceProbe, _pid
from .config import BUILD, HOST_PACKAGE, REPO, Toolchains

if TYPE_CHECKING:
    from .device import Device

START_TIMEOUT_S = 120
SAMPLE_PERIOD_NS = 1_000_000
STATE_INTERVAL_S = 0.02
DEVICE_DIR = "/data/local/tmp"  # simpleperf --app records as the shell and writes here
KERNEL = "[kernel.kallsyms]"
FEX_DLL = BUILD / "stage/arm64-v8a/lib/wine/aarch64-windows/libwow64fex.dll"
PE_IMAGE_BASE = 0x180000000  # llvm-mingw's default for an ARM64 DLL


def _owner(file: str) -> str:
    if file == KERNEL:
        return "kernel"
    if file.endswith("/libwow64fex.dll"):
        return "fex"
    if "/aarch64-windows/" in file:
        return "wine-pe"
    if "/aarch64-unix/" in file:
        return "wine-unix"
    if file.startswith("/") and not file.startswith("/memfd"):
        return "native"
    return "fex-jit"


class FexSymbols:
    """libwow64fex.dll's functions by RVA, demangled, from its COFF symbol table."""

    def __init__(self, tc: Toolchains) -> None:
        lines = subprocess.run([tc.llvm_mingw / "bin/llvm-nm", "--defined-only", "-C", FEX_DLL],
                               check=True, capture_output=True, text=True).stdout.splitlines()
        syms = []
        for line in lines:
            addr, kind, name = (line.split(" ", 2) + ["", ""])[:3]
            if kind in ("t", "T") and addr:
                syms.append((int(addr, 16) - PE_IMAGE_BASE, name))
        syms.sort()
        self.rvas = [rva for rva, _ in syms]
        self.names = [name for _, name in syms]

    def name(self, rva: int) -> str:
        i = bisect.bisect_right(self.rvas, rva) - 1
        return self.names[i] if i >= 0 else "?"


def _samples(tc: Toolchains, data: Path, tid: str) -> list[list[tuple[str, int]]]:
    """Each of thread tid's samples' frames, innermost first, as (file, address in file).

    The device's simpleperf records every thread of an --app process whatever -t names."""
    text = subprocess.run(
        [tc.ndk / "simpleperf/bin/linux/x86_64/simpleperf", "report-sample", "--show-callchain",
         "-i", data], check=True, capture_output=True, text=True).stdout
    samples: list[list[tuple[str, int]]] = []
    addr = None
    keep = False
    for line in text.splitlines():
        line = line.strip()
        if line == "sample:":
            keep = False
        elif line.startswith("thread_id:"):
            keep = line.split()[1] == tid
            if keep:
                samples.append([])
        elif not keep:
            continue
        elif line.startswith("vaddr_in_file:"):
            addr = int(line.split()[1], 16)
        elif line.startswith("file:") and addr is not None:
            samples[-1].append((line.partition(" ")[2], addr))
            addr = None
    return [frames for frames in samples if frames]


def _split(samples: list[list[tuple[str, int]]], fex: FexSymbols) -> dict[str, Counter]:
    tables = {"owners": Counter(), "kernel callers": Counter(), "fex functions": Counter(),
              "modules": Counter()}
    for frames in samples:
        file, addr = frames[0]
        owner = _owner(file)
        tables["owners"][owner] += 1
        if owner == "kernel":
            # libc's syscall wrappers are not the caller that owns the call
            caller = next((f for f, _ in frames if f != KERNEL and "/bionic/" not in f), "")
            tables["kernel callers"][_owner(caller) if caller else "unknown"] += 1
        elif owner == "fex":
            tables["fex functions"][fex.name(addr)] += 1
        if owner in ("wine-pe", "wine-unix", "native"):
            tables["modules"][file.rsplit("/", 1)[-1]] += 1
    return tables


def _states(text: str) -> tuple[Counter, Counter]:
    states, waits = Counter(), Counter()
    for line in text.splitlines():
        stat, _, wchan = line.partition("|")
        if ")" not in stat:
            continue
        state = stat.rpartition(")")[2].split()[0]
        states[state] += 1
        if state != "R":
            waits[f"{state} {wchan or '-'}"] += 1
    return states, waits


def _table(title: str, counts: Counter, limit: int = 25) -> list[str]:
    total = max(sum(counts.values()), 1)
    lines = [f"{title} (of {total})"]
    for name, n in counts.most_common(limit):
        lines.append(f"  {100 * n / total:5.1f}%  {n:6d}  {name}")
    return lines


def profile(device: Device, tc: Toolchains, exe: str, label: str, seconds: float) -> Path:
    probe = DeviceProbe(device, "")
    deadline = time.monotonic() + START_TIMEOUT_S
    pid = ""
    while not pid:
        if time.monotonic() > deadline:
            raise SystemExit(f"{exe} did not start within {START_TIMEOUT_S} s")
        time.sleep(0.2)
        pid = _pid(probe, exe)
    out = REPO / "scratch" / "profile" / f"{label}-{time.strftime('%H%M%S')}"
    out.mkdir(parents=True)
    task = f"/proc/{pid}/task/{pid}"
    count = int(seconds / STATE_INTERVAL_S)
    sampler = (f"i=0; while [ $i -lt {count} ]; do read -r s < {task}/stat || break; "
               f"read -r w < {task}/wchan; echo \"$s|$w\"; i=$((i+1)); sleep {STATE_INTERVAL_S}; done")
    common = ["--app", HOST_PACKAGE, "-t", pid, "--duration", str(seconds)]
    data = f"{DEVICE_DIR}/profile.data"
    record = subprocess.Popen(
        [*device.adb, "shell", "simpleperf", "record", *common, "-e", "cpu-clock",
         "-c", str(SAMPLE_PERIOD_NS), "--call-graph", "fp", "-o", data],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    stat = subprocess.Popen(
        [*device.adb, "shell", "simpleperf", "stat", *common,
         "-e", "instructions:u,instructions:k,task-clock"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    states = subprocess.Popen(
        [*device.adb, "shell", f"run-as {HOST_PACKAGE} sh -c '{sampler}'"],
        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    schedstat_start = device.run_as(f"cat {task}/schedstat {task}/io")
    stat_out = stat.communicate()[0]
    schedstat_end = device.run_as(f"cat {task}/schedstat {task}/io; exit 0")
    maps = device.run_as(f"cat /proc/{pid}/maps; exit 0")
    states_out = states.communicate()[0]
    record_out = record.communicate()[0]
    subprocess.run([*device.adb, "pull", data, out / "perf.data"], check=True, capture_output=True)
    (out / "stat.txt").write_text(stat_out + record_out)
    (out / "states.txt").write_text(states_out)
    (out / "maps.txt").write_text(maps)
    (out / "schedstat.txt").write_text(f"start\n{schedstat_start}end\n{schedstat_end}")

    tables = _split(_samples(tc, out / "perf.data", pid), FexSymbols(tc))
    state_counts, waits = _states(states_out)
    summary = [f"exe {exe} pid {pid} window_s {seconds}",
               *_table("on-CPU samples by owner, 1 ms each", tables["owners"]),
               *_table("kernel samples by the owner that entered the kernel", tables["kernel callers"]),
               *_table("libwow64fex.dll functions", tables["fex functions"], 40),
               *_table("Wine and native modules", tables["modules"]),
               *_table("thread state every 20 ms", state_counts),
               *_table("off-CPU waits", waits)]
    (out / "summary.txt").write_text("\n".join(summary) + "\n")
    print(out)
    return out
