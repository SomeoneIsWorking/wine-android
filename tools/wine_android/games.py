"""Starts a program or game in the host app with a chosen Direct3D path.

A game is started by the prefix's C:\\winestart.cmd, which WineActivity runs. The renderer is the
game's choice for that launch:
  wined3d       Wine's own Direct3D on its Vulkan renderer
  dxvk          the DXVK fork (third_party/dxvk), which picks its own fallbacks for the driver
DXVK's DLLs are copied beside the game and loaded native-first for the DLLs the game uses; wined3d
loads Wine's builtins whatever lies beside the game. DXVK logs go to C:\\logs.
Steam games start through fumarole's fumarole-launch.exe and steamclient, signed in with the
host's fumarole account.
"""

from __future__ import annotations

import io
import subprocess
import tarfile
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING

from .config import HOST_PACKAGE, REPO, Toolchains

if TYPE_CHECKING:
    from .device import Device  # device imports the stage, which imports this module

RENDERERS = ("wined3d", "dxvk")
ACTIVITY = f"{HOST_PACKAGE}/org.winehq.wine.WineActivity"
PREFIX = "files/prefix"


@dataclass(frozen=True)
class Game:
    exe: str
    folder: str = ""  # under C:\; empty for a program on Wine's PATH
    arch: str = "x64"  # DXVK set folder: x64 or x32
    dlls: tuple[str, ...] = ()  # the Direct3D DLLs the game loads
    appid: int = 0  # a Steam app, started through fumarole
    args: tuple[str, ...] = field(default=())


GAMES = {
    "notepad": Game(exe="notepad.exe"),
    "snakebird": Game(
        exe="Snakebird.exe",
        folder="Snakebird",
        arch="x32",
        dlls=("d3d9",),
        appid=357300,
        args=("-screen-fullscreen", "0", "-screen-width", "1280", "-screen-height", "800",
              "-logFile", "C:\\logs\\snakebird.log"),
    ),
    "zumas-revenge": Game(
        exe="ZumasRevenge.exe",
        folder="ZumasRevenge",
        arch="x32",
        dlls=("d3d9",),
        appid=3620,
        # PopCap's Steam wrapper otherwise relaunches with a -changedir the game rejects
        args=("-changedir",),
    ),
    # tests/dll-load against Zuma's Revenge's Petite-packed bass.dll; needs that game put first
    "dll-load": Game(
        exe="dll_load.exe",
        folder="dll-load",
        arch="x32",
        args=("C:\\ZumasRevenge\\bass.dll", "BASS_GetVersion", "C:\\logs\\dll-load.txt"),
    ),
    "rwx-protect": Game(
        exe="rwx_protect.exe",
        folder="rwx-protect",
        arch="x32",
        args=("C:\\logs\\rwx-protect.txt",),
    ),
    "hades": Game(
        exe="Hades.exe",
        folder="Hades\\x64",
        dlls=("d3d11", "dxgi"),
        appid=1145360,
    ),
    "d3d11-bench": Game(
        exe="d3d11_bench.exe",
        folder="bench",
        dlls=("d3d11", "dxgi"),
        args=("C:\\logs\\d3d11_bench.txt",),
    ),
}


def winestart(game: Game, renderer: str) -> str:
    lines = ["@echo off", "mkdir C:\\logs 2>nul"]
    lines.append('reg add "HKCU\\Software\\Wine\\Direct3D" /v renderer /d vulkan /f >nul')
    overrides = ",".join(game.dlls)
    if renderer == "wined3d":
        if overrides:
            lines.append(f"set WINEDLLOVERRIDES=%WINEDLLOVERRIDES%;{overrides}=b")
    else:
        # The ARM64EC build runs natively inside an x64 game
        folder = "arm64ec" if game.arch == "x64" else game.arch
        for dll in game.dlls:
            lines.append(f"copy /y C:\\dxvk\\{folder}\\{dll}.dll C:\\{game.folder}\\ >nul")
        lines.append(f"set WINEDLLOVERRIDES=%WINEDLLOVERRIDES%;{overrides}=n,b")
        lines.append("set DXVK_LOG_PATH=C:\\logs")
    if game.folder:
        lines.append(f"cd /d C:\\{game.folder}")
    command = [game.exe, *game.args]
    if game.appid:
        lines += [
            f"set SteamAppId={game.appid}",
            "set FUMAROLE_CONFIG_DIR=C:\\fumarole\\config",
            "set FUMAROLE_DATA_DIR=C:\\fumarole\\data",
            "set FUMAROLE_LOG_FILE=C:\\logs\\steamclient.log",
        ]
        command = ["C:\\fumarole\\fumarole-launch.exe", f"C:\\{game.folder}\\{game.exe}",
                   *game.args]
    # Started detached so cmd and its console window (a screen-sized bitmap in conhost) exit
    lines.append('start "" ' + " ".join(command))
    return "\r\n".join(lines) + "\r\n"


def stage_fumarole(tc: Toolchains, device: Device) -> None:
    """fumarole's Windows binaries under their staged names, and the host's stored account."""
    names = {
        "fumarole-launch.exe": "fumarole-launch.exe",
        "steamclient.dll": "fumarole-steamclient.dll",
        "steamclient64.dll": "fumarole-steamclient64.dll",
    }
    device.run_as(f"mkdir -p {PREFIX}/drive_c/fumarole/config {PREFIX}/drive_c/fumarole/data")
    for source, name in names.items():
        device.write_file(f"{PREFIX}/drive_c/fumarole/{name}", (tc.fumarole_windows / source).read_bytes())
    # Steam2-era games load the 32-bit steamclient as steam.dll (fumarole docs/steamclient.md).
    device.write_file(
        f"{PREFIX}/drive_c/fumarole/steam.dll", (tc.fumarole_windows / "steamclient.dll").read_bytes()
    )
    device.write_file(
        f"{PREFIX}/drive_c/fumarole/config/account", (tc.fumarole_config / "account").read_bytes()
    )
    device.run_as(f"chmod 600 {PREFIX}/drive_c/fumarole/config/account")


def put(device: Device, source: Path, folder: str) -> None:
    """Copies a host directory to C:\\<folder> in the prefix."""
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w", format=tarfile.GNU_FORMAT) as tar:
        tar.add(source, arcname=f"prefix/drive_c/{folder.replace(chr(92), '/')}")
    device.extract(buffer.getvalue())


def launch(device: Device, name: str, renderer: str, winedebug: str | None) -> None:
    game = GAMES[name]
    device.shell(f"am force-stop {HOST_PACKAGE}")
    device.write_file(f"{PREFIX}/drive_c/winestart.cmd", winestart(game, renderer).encode())
    if winedebug:
        device.write_file("files/winedebug", winedebug.encode() + b"\n")
    else:
        device.run_as("rm -f files/winedebug")
    device.run_as(f"rm -rf {PREFIX}/drive_c/logs files/log")
    device.wake()
    device.shell(f"am start -n {ACTIVITY}")


def collect(device: Device, name: str, label: str) -> Path:
    """Saves a screenshot and the run's logs under scratch/<game>/<label>-<time>/."""
    out = REPO / "scratch" / name / f"{label}-{time.strftime('%H%M%S')}"
    out.mkdir(parents=True, exist_ok=True)
    shot = subprocess.run([*device.adb, "exec-out", "screencap", "-p"], check=True,
                          capture_output=True).stdout
    (out / "screen.png").write_bytes(shot)
    for path in device.run_as(f"if [ -d {PREFIX}/drive_c/logs ]; then ls {PREFIX}/drive_c/logs; fi").split():
        (out / path).write_text(device.run_as(f"cat {PREFIX}/drive_c/logs/{path}"))
    log = device.run_as("if [ -f files/log ]; then cat files/log; fi")
    if log:
        (out / "wine.log").write_text(log)
    print(out)
    return out

