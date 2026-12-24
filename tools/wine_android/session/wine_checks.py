"""The session's checks of the Wine host app: Hades at 1080p and what its frame costs the GPU, the frame
generator, the panel at 120 Hz."""

from __future__ import annotations

import json
import re
import time
from collections.abc import Iterator, Mapping
from contextlib import contextmanager
from dataclasses import dataclass
from itertools import cycle
from pathlib import Path

from .. import bench, frame_cost, games, profile, timeline
from ..config import HOST_PACKAGE, Toolchains
from .condition import Watch
from .frames import Intervals, intervals, panel_rate
from .pad import PAD_A, PAD_X, controller
from .run import Repeated, Session, background

PANEL = (2800, 1840)
HADES_SIZE = (1920, 1080)
GAME_LAYER = "wine client window"
DEVICE_DIR = "/data/local/tmp/wine-android-session"
HADES_SAVES = "files/prefix/drive_c/users/*/Documents/Saved*/Hades"
HADES_PROFILE = f"{HADES_SAVES}/Profile1.sjson"
HADES_LOG = f"{HADES_SAVES}/Hades.log"
# What Hades logs as it reaches its menu, the save slots and the first room of a new game
HADES_MENU = "MainMenuScreen.sjson"
HADES_SLOTS = "Finishing Creating Components For RemoteProfileScreen"
HADES_ROOM = "-> RoomOpening"
# A start after a new Wine was installed sets the Windows environment up first
HADES_MENU_TIMEOUT_S = 300
HADES_STEP_TIMEOUT_S = 60
# Half a 60 Hz frame is what generation can have if the game keeps the other half
GENERATOR_BUDGET_MS = 8.3
# Batches of 60 frames in the first room, and how long they may take
MEASURED_BATCHES = 24
MEASURE_TIMEOUT_S = 180
# How long the system tracer runs in the first room
TRACED_S = 5


@dataclass(frozen=True)
class Tools:
    scrcpy: str
    generator: Path  # a folder with opensu-framegen-pairs for arm64 and its libraries
    frames: Path  # folders of PNG frames named by their height: 1080, 720
    vkcaps: Path  # tests/vkcaps for arm64
    frame_cost: frame_cost.Tool


def set_hades_size(session: Session, size: tuple[int, int]) -> None:
    width, height = size
    session.as_app(HOST_PACKAGE, (
        f"sed -i -e 's/WindowWidth = .*/WindowWidth = {width}/'"
        f" -e 's/WindowHeight = .*/WindowHeight = {height}/'"
        f" -e 's/^  X = .*/  X = {width}/' -e 's/^  Y = .*/  Y = {height}/' {HADES_PROFILE}"))
    kept = session.as_app(HOST_PACKAGE, f"cat {HADES_PROFILE}")
    if f"WindowWidth = {width}" not in kept or f"WindowHeight = {height}" not in kept:
        raise RuntimeError(f"Hades' profile did not take {width}x{height}")


def _hidden_display(session: Session) -> int:
    ids = re.findall(r"^  mDisplayId=(\d+)", session.device.query("dumpsys display"), re.MULTILINE)
    newest = max((int(found) for found in ids), default=0)
    if newest == 0:
        raise RuntimeError("scrcpy made no display")
    return newest


def _host_task(session: Session) -> int:
    task = 0
    for line in session.device.query("am stack list").splitlines():
        if found := re.search(r"RootTask id=(\d+)", line):
            task = int(found[1])
        elif HOST_PACKAGE in line and "taskId=" in line:
            return task
    raise RuntimeError("the game's window is gone")


def _press(session: Session, display: int, x: int, y: int) -> None:
    # A held swipe: Hades misses a tap shorter than its frame
    session.device.act(f"input -d {display} swipe {x} {y} {x} {y} 150")


def _wait_hades(session: Session, said: str, timeout: float) -> None:
    """Until Hades logged that; its log is a new one for each start."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if said in session.as_app(HOST_PACKAGE, f"cat {HADES_LOG} 2>/dev/null || true"):
            return
        time.sleep(1)
    raise RuntimeError(f"Hades never logged {said!r} in {timeout:.0f} s")


def _measure(session: Session, label: str) -> Intervals:
    folder = bench.sample(session.device, "Hades.exe", f"session-{label}", 20)
    timestats = (folder / "timestats.txt").read_text()
    (session.out / f"{label}-cpu.txt").write_text((folder / "cpu.txt").read_text())
    (session.out / f"{label}-timestats.txt").write_text(timestats)
    return intervals(timestats, GAME_LAYER)


def _enter_first_room(session: Session, tools: Tools, env: Mapping[str, str]) -> None:
    """Hades in its first room, driven there on a hidden display and then moved to the panel."""
    device = session.device
    screen = [tools.scrcpy, *device.adb[1:], f"--new-display={PANEL[0]}x{PANEL[1]}/360", "--no-window",
              "--no-audio", "--no-vd-system-decorations", f"--record={session.out / 'hidden.mkv'}",
              "--max-fps=2", "--video-bit-rate=1M"]
    with background(screen, session.out / "scrcpy.log"):
        time.sleep(4)
        display = _hidden_display(session)
        session.as_app(HOST_PACKAGE, f"rm -f {HADES_LOG}")
        games.launch(device, "hades-vk", "dxvk", None, dict(env), [], offline=True, display=display,
                     desktop=f"{HADES_SIZE[0]}x{HADES_SIZE[1]}")
        _wait_hades(session, HADES_MENU, HADES_MENU_TIMEOUT_S)
        time.sleep(4)  # the menu fades in
        _press(session, display, 252, 880)  # Play
        _wait_hades(session, HADES_SLOTS, HADES_STEP_TIMEOUT_S)
        time.sleep(4)
        _press(session, display, 780, 900)  # the save slot
        _wait_hades(session, HADES_ROOM, HADES_STEP_TIMEOUT_S)
        time.sleep(40)  # the opening's fall and speech
        device.act(f"am display move-stack {_host_task(session)} 0")
        time.sleep(2)
    time.sleep(6)


@contextmanager
def _hades_on_panel(session: Session) -> Iterator[None]:
    """The panel awake and Hades set to 1920x1080, closed and put back afterwards."""
    device = session.device
    session.on_end("Hades' window size, 2800x1840", lambda: set_hades_size(session, PANEL))
    session.on_end("the Wine host app closed", lambda: device.shell(f"am force-stop {HOST_PACKAGE}"))
    set_hades_size(session, HADES_SIZE)
    device.wake()
    # An app is frozen once the panel sleeps, and hidden by the lock screen, wherever the app is shown
    with Repeated(lambda: device.act("input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard"), 8):
        yield
    device.shell(f"am force-stop {HOST_PACKAGE}")


@contextmanager
def _first_room(session: Session, tools: Tools, env: Mapping[str, str] | None = None) -> Iterator[None]:
    """Hades at 1920x1080 on the panel, standing in its first room, closed afterwards."""
    with _hades_on_panel(session):
        _enter_first_room(session, tools, env or {})
        yield


def hades(session: Session, tools: Tools) -> None:
    device = session.device
    with _first_room(session, tools):
        with Watch(session, "hades-standing") as condition:
            standing = _measure(session, "hades-standing")
        session.shot("hades-standing")
        session.found("1 Hades 1080p, standing", "pass" if standing.steady_60() else "fail",
                      f"{standing}; {condition}")
        said = timeline.report(timeline.record(device, TRACED_S, session.out / "hades-standing.pftrace"), "Hades.exe")
        (session.out / "hades-timeline.txt").write_text(said)
        session.found("1 Hades' threads in a frame", "look", str(session.out / "hades-timeline.txt"))
        sides = cycle((700, 2100))

        def strike_and_dash() -> None:
            x = next(sides)
            device.act(f"input swipe {x} 900 {x} 900 60; input keyevent KEYCODE_SPACE")

        with Repeated(strike_and_dash, 0.1) as moving:
            running = _measure(session, "hades-moving")
            session.shot("hades-moving")
        if moving.error:
            raise RuntimeError(f"the moving part broke off: {moving.error}")
        session.found("1 Hades 1080p, moving", "pass" if running.steady_60() else "fail", str(running))
        session.found("1 Hades picture", "look",
                      "hades-standing.png and hades-moving.png: whole, black bars above and below, "
                      "Zagreus elsewhere in the second")


def pads(session: Session) -> None:
    """A controller alone takes Hades from its menu into the first room, strikes and walks. The game stays on the
    panel throughout: one moved there from another display gets no controller."""
    with _hades_on_panel(session), controller(session.device) as pad:
        session.as_app(HOST_PACKAGE, f"rm -f {HADES_LOG}")
        games.launch(session.device, "hades-vk", "dxvk", None, {}, [], offline=True,
                     desktop=f"{HADES_SIZE[0]}x{HADES_SIZE[1]}")
        _wait_hades(session, HADES_MENU, HADES_MENU_TIMEOUT_S)
        time.sleep(10)  # the menu fades in
        pad.play((PAD_A, 0, 0), hold=0.3)
        _wait_hades(session, HADES_SLOTS, HADES_STEP_TIMEOUT_S)
        time.sleep(4)
        pad.play((PAD_A, 0, 0), hold=0.3)
        _wait_hades(session, HADES_ROOM, HADES_STEP_TIMEOUT_S)
        time.sleep(48)  # the opening's fall and speech
        pad.play((PAD_X, 0, 0), hold=0.4)
        session.shot("pad-struck")
        pad.play((0, 127, 0), hold=1.2)
        session.shot("pad-walked")
    session.found("1 Hades with a controller", "look",
                  "pad-struck.png, pad-walked.png: Zagreus with his sword out, then further right")


def _measured_run(session: Session, tools: Tools, layer: Path, name: str, options: Mapping[str, str]) -> tuple[Path, Watch]:
    """One start of Hades with the layer in it; its run, fetched."""
    device = session.device
    env = frame_cost.prepare(device, layer, "Hades.exe", options)
    run = session.out / name
    with _first_room(session, tools, env):
        with Watch(session, name) as condition:
            frame_cost.wait_for(device, MEASURED_BATCHES, MEASURE_TIMEOUT_S)
        session.shot(name)
        frame_cost.fetch(device, run)
    (run / "readings.json").write_text(json.dumps({"coreMhz": condition.mean("gpu_hz") / 1e6}))
    return run, condition


def hades_frame_cost(session: Session, tools: Tools, layer: Path) -> None:
    """What each render pass of Hades' first room costs the GPU."""
    session.on_end("the layer and its runs removed", lambda: frame_cost.remove(session.device))
    run, condition = _measured_run(session, tools, layer, "hades-frame", {"order": "1"})
    said = tools.frame_cost.report("hotspots", run, MEASURED_BATCHES)
    (session.out / "hades-frame.txt").write_text(said)
    session.found("1 Hades' GPU frame", "pass",
                  f"{said.splitlines()[0]}; {condition}; all of it: frame_cost.py hotspots {run} --last {MEASURED_BATCHES}")


def hades_threads(session: Session, tools: Tools, toolchains: Toolchains) -> None:
    """What Hades' main thread does in its first room; the samples of its other threads are in the same file."""
    with _first_room(session, tools):
        out = profile.profile(session.device, toolchains, "Hades.exe", f"session-{session.out.name}", 20)
        session.shot("hades-threads")
    session.found("1 Hades' main thread", "look", str(out / "summary.txt"))


def textures(session: Session, tools: Tools) -> None:
    """Which texture formats the chip reads right, ASTC above all: DXVK encodes BC7 to it, the format of Hades' art."""
    device = session.device
    program = f"{DEVICE_DIR}-vkcaps"
    session.on_end("vkcaps removed", lambda: device.shell(f"rm -f {program}"))
    device.push(tools.vkcaps, program)
    said = device.query(f"chmod 755 {program}; {program}")
    (session.out / "vkcaps.txt").write_text(said)
    right = dict(re.findall(r"texture (\S+) .*reads-right (\d)", said))
    session.found("1 Hades' textures as ASTC", "pass" if right.get("ASTC4x4") == "1" else "fail",
                  "read right: " + (", ".join(name for name, reads in right.items() if reads == "1") or "none"))


def generator(session: Session, tools: Tools) -> None:
    device = session.device
    session.on_end("the frame generator's files removed", lambda: device.shell(f"rm -rf {DEVICE_DIR}"))
    device.shell(f"rm -rf {DEVICE_DIR}; mkdir -p {DEVICE_DIR}")
    device.push(tools.generator, f"{DEVICE_DIR}/bin")
    device.shell(f"chmod 755 {DEVICE_DIR}/bin/opensu-framegen-pairs")
    for height in ("1080", "720"):
        device.push(tools.frames / height, f"{DEVICE_DIR}/{height}")
        device.shell(f"mkdir {DEVICE_DIR}/out{height}; logcat -c")
        said = device.query(
            f"HOME={DEVICE_DIR} LD_LIBRARY_PATH={DEVICE_DIR}/bin {DEVICE_DIR}/bin/opensu-framegen-pairs "
            f"--generator flow --measure time --in {DEVICE_DIR}/{height} --out {DEVICE_DIR}/out{height} 2>&1")
        said += device.query("logcat -d | grep -E 'framegen|perf' || true")
        (session.out / f"generator-{height}.txt").write_text(said)
        spans = dict(re.findall(r"(ingest|generate) \d+x\d+ GPU time: p50 (\d+)", said))
        if set(spans) != {"ingest", "generate"}:
            raise RuntimeError(f"the generator gave no times at {height}p: {said[-200:]}")
        spent = {name: int(ns) / 1e6 for name, ns in spans.items()}
        both = sum(spent.values())
        session.found(f"2 generator at {height}p", "pass" if both < GENERATOR_BUDGET_MS else "fail",
                      f"{both:.2f} ms a real frame ({spent['ingest']:.2f} to take it, "
                      f"{spent['generate']:.2f} for the one between), budget {GENERATOR_BUDGET_MS}")


def panel_120(session: Session) -> None:
    device = session.device
    rates: set[int] = set()
    with Repeated(lambda: rates.add(panel_rate(device.query("dumpsys display"))), 1) as reading:
        folder = bench.measure(device, "swapchain-bench", "wined3d", "session-120", refresh=120)
    if reading.error:
        raise RuntimeError(f"the panel's rate could not be read: {reading.error}")
    said = (folder / "swapchain_bench.txt").read_text()
    (session.out / "panel-120.txt").write_text(said)
    p50 = re.search(r"p50_ms ([\d.]+)", said)
    if not p50:
        raise RuntimeError(f"the bench gave no intervals: {said[:200]}")
    reached = 120 in rates and float(p50[1]) < 9
    session.found("3 panel at 120 Hz", "pass" if reached else "fail",
                  f"panel at {sorted(rates)} Hz during the run; {' '.join(said.split())}")
