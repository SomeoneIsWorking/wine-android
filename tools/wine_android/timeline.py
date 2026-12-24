"""What a game's threads run and wait for in each frame, from Android's own system tracer.

`record` takes a Perfetto trace of a few seconds on the device; `report` reads it on this machine with the
pinned trace processor. Every figure is for one presented frame:

  calls     the driver calls that submit, acquire and present, by thread
  threads   time on a core, time ready without one, and the sleeps of a millisecond or more, each with the
            thread that ended it: a render thread that sleeps until an upload thread wakes it waits for the
            GPU to get to that upload
  frames    how far apart the compositor took the game's frames

The trace itself opens in https://ui.perfetto.dev.
"""

from __future__ import annotations

import csv
import io
import itertools
import subprocess
from collections import Counter, defaultdict
from pathlib import Path
from typing import TYPE_CHECKING

from .assets import PERFETTO
from .process import output

if TYPE_CHECKING:
    from .device import Device

ON_DEVICE = "/data/misc/perfetto-traces/wine-android"
CONFIG = """
buffers {{ size_kb: 131072 fill_policy: DISCARD }}
data_sources {{ config {{ name: "linux.ftrace" ftrace_config {{
  ftrace_events: "sched/sched_switch"
  ftrace_events: "sched/sched_waking"
  ftrace_events: "power/cpu_frequency"
  atrace_categories: "gfx"
  buffer_size_kb: 16384
  drain_period_ms: 250
}} }} }}
data_sources {{ config {{ name: "linux.process_stats" process_stats_config {{ scan_all_processes_on_start: true }} }} }}
duration_ms: {ms}
"""
CALLS = ("QueueSubmit", "AcquireNextImageKHR", "QueuePresentKHR")
LONG_SLEEP_NS = 1_000_000
SHOWN_THREADS = 8


def record(device: Device, seconds: int, target: Path) -> Path:
    said = subprocess.run([*device.adb, "shell", f"perfetto --txt -c - -o {ON_DEVICE} 2>&1"],
                          input=CONFIG.format(ms=seconds * 1000), capture_output=True, text=True, check=False)
    if said.returncode:
        raise RuntimeError(f"perfetto on the device: {said.stdout.strip()[-300:]}")
    output([*device.adb, "pull", ON_DEVICE, target])
    device.shell(f"rm -f {ON_DEVICE}")
    return target


def _rows(trace: Path, query: str) -> list[dict[str, str]]:
    program = PERFETTO.fetch() / "linux-amd64/trace_processor_shell"
    program.chmod(0o755)
    said = subprocess.run([program, "query", "--quiet", "--format", "csv", trace, query], check=True, capture_output=True, text=True)
    return list(csv.DictReader(io.StringIO(said.stdout)))


def _intervals(times: list[int]) -> str:
    gaps = sorted((b - a) / 1e6 for a, b in itertools.pairwise(times))
    if not gaps:
        return "no frames"
    counted = Counter(round(gap) for gap in gaps)
    return (f"{len(gaps)} intervals, middle {gaps[len(gaps) // 2]:.1f} ms, mean {sum(gaps) / len(gaps):.1f} ms: "
            + " ".join(f"{ms}ms={count}" for ms, count in sorted(counted.items())))


def report(trace: Path, program: str) -> str:
    """`program` as the end of the game's process name, such as Hades.exe."""
    ours = f"p.name like '%{program}'"
    calls = _rows(trace, f"""select s.name call, t.tid, count(*) n, sum(s.dur) dur from slice s
        join thread_track k on k.id = s.track_id join thread t using(utid) join process p using(upid)
        where {ours} and s.name in {CALLS} group by 1, 2 order by 1, 3 desc""")
    frames = sum(int(row["n"]) for row in calls if row["call"] == "QueuePresentKHR")
    if not frames:
        raise RuntimeError(f"{trace.name}: {program} presented nothing")
    states = _rows(trace, f"""select t.tid, s.state, s.dur, w.tid woken_by,
        lead(s.waker_utid) over (partition by s.utid order by s.ts) waker
        from thread_state s join thread t using(utid) join process p using(upid)
        left join thread w on w.utid = s.waker_utid where {ours} and s.dur > 0 order by t.tid, s.ts""")
    names = {row["utid"]: row["tid"] for row in _rows(trace, "select utid, tid from thread")}
    running: dict[str, int] = defaultdict(int)
    ready: dict[str, int] = defaultdict(int)
    sleeps: dict[str, dict[str, list[int]]] = defaultdict(lambda: defaultdict(list))
    for row in states:
        tid, duration = row["tid"], int(row["dur"])
        if row["state"] == "Running":
            running[tid] += duration
        elif row["state"].startswith("R"):
            ready[tid] += duration
        elif duration >= LONG_SLEEP_NS:
            sleeps[tid][names.get(row["waker"], "the kernel")].append(duration)
    shown = _rows(trace, """select c.ts from counter c join counter_track k on k.id = c.track_id
        where k.name like 'BufferTX - wine client window%' and c.value = 0 order by 1""")

    lines = [f"{program}: {frames} frames", f"  taken by the compositor: {_intervals([int(row['ts']) for row in shown])}",
             "  driver calls a frame:"]
    lines += [f"    {row['call']:20} thread {row['tid']:>6}  {int(row['n']) / frames:5.2f} times, "
              f"{int(row['dur']) / frames / 1e6:6.3f} ms" for row in calls]
    lines.append("  threads, ms a frame:")
    calling = {row["tid"] for row in calls}
    busiest = sorted(running, key=lambda tid: (tid not in calling, -running[tid]))[:SHOWN_THREADS]
    for tid in busiest:
        lines.append(f"    {tid:>6}  on a core {running[tid] / frames / 1e6:6.2f}, ready without one "
                     f"{ready[tid] / frames / 1e6:5.2f}{', calls the driver' if tid in calling else ''}")
        wakers = sorted(sleeps[tid].items(), key=lambda item: -sum(item[1]))[:3]
        lines += [f"            sleeps {sum(times) / frames / 1e6:6.2f}, {len(times) / frames:.2f} times, until {waker} wakes it"
                  for waker, times in wakers]
    return "\n".join(lines) + "\n"
