"""A Steam game from fumarole's apps on this machine, run under this machine's Wine.

The prefix is its own (build/wine-host-game/prefix), with fumarole's launcher, steamclient and
account staged as on the device. The game runs in its own headless Gamescope, so no screen is
needed, and has no audio driver: the run makes the game's registry links, sets the registry values asked for, starts the
game, clicks and presses keys at the times given, grabs a frame from Gamescope's PipeWire stream
every `interval` seconds, then saves the game's PopCap registry keys and ends its Gamescope and the
prefix's wineserver. The d3d choice says who draws: "wine" leaves it to this machine's Wine,
"wined3d-fork" puts the fork's ddraw, d3d9 and wined3d (build host-d3d) and "dxvk" the DXVK fork's
ddraw, d3d8 and d3d9 (build dxvk) as native DLLs in the folder the game process runs from. Output,
DXVK's logs included, goes to
scratch/game-host/<label>-<time>/.
"""

from __future__ import annotations

import json
import os
import shutil
import signal
import subprocess
import time
from dataclasses import dataclass
from pathlib import Path

from . import dxvk, host_d3d, host_prefix, reg_link
from .config import BUILD, REPO, Toolchains
from .games import FUMAROLE_FILES, GAMES, launch_command, steam_env

HOST_DIR = BUILD / "wine-host-game"
PREFIX = HOST_DIR / "prefix"
SIZE = ("1920", "1200")  # 16:10 as the tablet, and room for the game's Hi-Res mode
FRAME_TIMEOUT_S = 10
REGISTRY_EXPORTS = (r"HKCU\Software\SteamPopCap", r"HKCU\Software\PopCap")


@dataclass(frozen=True)
class Action:
    at: float
    xdotool: tuple[str, ...]


def actions(clicks: list[list[str]], keys: list[list[str]]) -> list[Action]:
    """--click T X Y and --key T NAME as xdotool commands, in time order."""
    found = [Action(float(t), ("mousemove", x, y, "click", "1")) for t, x, y in clicks]
    found += [Action(float(t), ("key", name)) for t, name in keys]
    return sorted(found, key=lambda action: action.at)


DXVK_MODULES = ("ddraw.dll", "d3d8.dll", "d3d9.dll")
D3D_CHOICES = ("wine", "wined3d-fork", "dxvk")


def _modules(d3d: str) -> tuple[str, ...]:
    return {"wine": (), "wined3d-fork": tuple(host_d3d.MODULES), "dxvk": DXVK_MODULES}[d3d]


def _env(renderer: str, winedebug: str, d3d: str, out: Path) -> dict[str, str]:
    env = dict(os.environ, WINEPREFIX=str(PREFIX), WINEDEBUG=winedebug, WINE_D3D_CONFIG=f"renderer={renderer}",
               DXVK_LOG_PATH=f"Z:{out}")
    if modules := _modules(d3d):
        env["WINEDLLOVERRIDES"] = ",".join(name.removesuffix(".dll") for name in modules) + "=n,b"
    # Gamescope takes an empty WAYLAND_DISPLAY as a socket name and exits
    env.pop("WAYLAND_DISPLAY", None)
    return env


def _stage_d3d(process_dir: str, arch: str, d3d: str) -> None:
    folder = PREFIX / "drive_c" / Path(process_dir.replace("\\", "/"))
    for name in {*host_d3d.MODULES, *DXVK_MODULES}:
        (folder / name).unlink(missing_ok=True)
    if d3d == "wined3d-fork":
        host_d3d.stage_modules(folder)
    elif d3d == "dxvk":
        folder.mkdir(parents=True, exist_ok=True)
        for name in DXVK_MODULES:
            shutil.copyfile(dxvk.INSTALL / arch / name, folder / name)


def _stage(tc: Toolchains, folder: str, app: Path) -> None:
    drive = PREFIX / "drive_c"
    fumarole = drive / "fumarole"
    (fumarole / "config").mkdir(parents=True, exist_ok=True)
    (fumarole / "data").mkdir(exist_ok=True)
    (drive / "logs").mkdir(exist_ok=True)
    for source, name in FUMAROLE_FILES:
        shutil.copyfile(tc.fumarole_windows / source, fumarole / name)
    shutil.copyfile(tc.fumarole_config / "account", fumarole / "config/account")
    (fumarole / "config/account").chmod(0o600)
    link = drive / folder
    if not link.is_symlink():
        link.symlink_to(app)


def _node(gamescope: int) -> str | None:
    """The PipeWire video node of the Gamescope with this PID."""
    dump = json.loads(subprocess.run(["pw-dump"], capture_output=True, text=True, check=True).stdout)
    clients = {entry["id"] for entry in dump
               if entry.get("type") == "PipeWire:Interface:Client"
               and str(entry.get("info", {}).get("props", {}).get("application.process.id")) == str(gamescope)}
    for entry in dump:
        props = entry.get("info", {}).get("props", {})
        if (entry.get("type") == "PipeWire:Interface:Node" and props.get("node.name") == "gamescope"
                and props.get("client.id") in clients):
            return str(props["object.serial"])
    return None


def _frame(gamescope: int, path: Path) -> None:
    node = _node(gamescope)
    if node is None:
        print(f"no Gamescope PipeWire node for {path.name}")
        return
    try:
        subprocess.run(["gst-launch-1.0", "-q", "pipewiresrc", f"target-object={node}", "num-buffers=1", "!",
                        "videoconvert", "!", "pngenc", "!", "filesink", f"location={path}"],
                       check=False, timeout=FRAME_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        # Gamescope sends no buffer while nothing on its screen changes
        print(f"no new frame for {path.name} in {FRAME_TIMEOUT_S} s")


def _display(gamescope: int) -> str:
    """The X display Gamescope gave its child, never the desktop's."""
    desktop = {os.environ.get("DISPLAY"), os.environ.get("WAYLAND_DISPLAY")} - {None, ""}
    for entry in Path("/proc").iterdir():
        if not entry.name.isdigit():
            continue
        try:
            parent = int((entry / "stat").read_text().rsplit(")", 1)[1].split()[1])
            environ = (entry / "environ").read_bytes().split(b"\0")
        except OSError:
            continue
        if parent != gamescope:
            continue
        for item in environ:
            if item.startswith(b"DISPLAY="):
                display = item.split(b"=", 1)[1].decode()
                if display and display not in desktop:
                    return display
    raise SystemExit("no Gamescope display found; refusing to send input to the desktop")


def run(tc: Toolchains, name: str, label: str, renderer: str, values: list[list[str]], seconds: float,
        interval: float, winedebug: str, steps: list[Action], d3d: str, offline: bool) -> Path:
    game = GAMES[name]
    if not game.host_app:
        raise SystemExit(f"{name} has no host_app in games.py")
    if d3d != "wine" and not game.process_dir:
        raise SystemExit(f"{name} has no process_dir in games.py")
    app = tc.fumarole_apps / game.host_app
    if not app.is_dir():
        raise SystemExit(f"missing {app}: install the game through fumarole on this machine")
    out = REPO / "scratch" / "game-host" / f"{label}-{time.strftime('%H%M%S')}"
    out.mkdir(parents=True)
    env = _env(renderer, winedebug, d3d, out)
    host_prefix.ensure(PREFIX, env, None)
    _stage(tc, game.folder, app)
    if game.process_dir:
        _stage_d3d(game.process_dir, game.arch, d3d)
    for key, target in game.reg_links:
        subprocess.run(["wine", reg_link.program(reg_link.HOST_ARCH), key, target], env=env, check=True)
    for key, value, data in values:
        subprocess.run(["wine", "reg", "add", f"HKCU\\{key}", "/v", value, "/t", "REG_DWORD", "/d", data, "/f"],
                       env=env, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    # no audio driver: these runs are silent
    subprocess.run(["wine", "reg", "add", r"HKCU\Software\Wine\Drivers", "/v", "Audio", "/d", "", "/f"],
                   env=env, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    # the game's session, explorer included, has to start inside Gamescope, not on this machine's display
    subprocess.run(["wineserver", "-w"], env=env, check=True)

    command = ["gamescope", "--backend", "headless", "-W", SIZE[0], "-H", SIZE[1], "--",
               "env", "WAYLAND_DISPLAY=", "wine", *launch_command(game)]
    with (out / "wine.log").open("w") as log:
        gamescope = subprocess.Popen(command, cwd=PREFIX / "drive_c" / game.folder, env=dict(env, **steam_env(game, offline)),
                                     stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    start = time.monotonic()
    next_frame = interval
    pending = list(steps)
    try:
        while (elapsed := time.monotonic() - start) < seconds and gamescope.poll() is None:
            while pending and pending[0].at <= elapsed:
                step = pending.pop(0)
                subprocess.run(["xdotool", *step.xdotool], env=dict(os.environ, DISPLAY=_display(gamescope.pid)),
                               check=True)
                print(f"{elapsed:6.1f} s: xdotool {' '.join(step.xdotool)}")
            if elapsed >= next_frame:
                _frame(gamescope.pid, out / f"frame-{int(next_frame):04d}.png")
                next_frame += interval
            time.sleep(0.2)
        for index, key in enumerate(REGISTRY_EXPORTS):
            subprocess.run(["wine", "reg", "export", key, f"Z:{out / f'registry-{index}.reg'}", "/y"], env=env,
                           check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    finally:
        if gamescope.poll() is None:
            os.killpg(gamescope.pid, signal.SIGTERM)
            gamescope.wait(timeout=30)
        subprocess.run(["wineserver", "-k"], env=env, check=False)
    print(out)
    return out
