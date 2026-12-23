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

from . import reg_link
from .config import HOST_PACKAGE, REPO, Toolchains

if TYPE_CHECKING:
    from .device import Device  # device imports the stage, which imports this module

RENDERERS = ("wined3d", "dxvk")
ACTIVITY = f"{HOST_PACKAGE}/org.winehq.wine.WineActivity"
PREFIX = "files/prefix"
COMPAT_LAYERS = r"Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers"


@dataclass(frozen=True)
class Game:
    exe: str
    folder: str = ""  # under C:\; empty for a program on Wine's PATH
    arch: str = "x64"  # DXVK set folder: x64 or x32
    dlls: tuple[str, ...] = ()  # the Direct3D DLLs the game loads
    appid: int = 0  # a Steam app, started through fumarole
    args: tuple[str, ...] = field(default=())
    host_app: str = ""  # its folder under fumarole's apps on this machine, for game-host
    process_dir: str = ""  # under C:\, the folder its game process runs from when a wrapper copies it there
    # HKCU keys made registry links before a start, (key, target): a bug of the game's own splits its settings
    reg_links: tuple[tuple[str, str], ...] = ()
    # (exe, "vendor:device"): the PCI id win32u reports to a process whose own checks want a known vendor
    reported_gpu: tuple[str, str] | None = None
    # (exe, layer): a Windows compatibility layer, such as HIGHDPIAWARE
    compat_layer: tuple[str, str] | None = None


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
        dlls=("ddraw", "d3d8", "d3d9"),
        appid=3620,
        # PopCap's Steam wrapper otherwise relaunches with a -changedir the game rejects
        args=("-changedir",),
        host_app="Zuma's Revenge",
        process_dir=r"ProgramData\PopCap Games\ZumasRevenge",
        # start-up reads Hi-Res from the first key, before partner.xml moves its settings to the second
        reg_links=((r"Software\PopCap\ZumasRevenge", r"Software\SteamPopCap\ZumasRevenge"),),
        # compat.cfg offers Hi-Res only on an NVIDIA or ATI vendor id; the id DXVK's d3d9 reports too
        reported_gpu=("popcapgame1.exe", "1002:73df"),
        # and only on a screen 1000 pixels high, which the device's DPI scales down for an unaware process
        compat_layer=("popcapgame1.exe", "~ HIGHDPIAWARE"),
    ),
    "zuma-deluxe": Game(
        exe="Zuma.exe",
        folder="ZumaDeluxe",
        arch="x32",
        dlls=("ddraw", "d3d8", "d3d9"),
        appid=3330,
        args=("-changedir",),
        host_app="Zuma Deluxe",
        process_dir=r"ProgramData\PopCap Games\Zuma",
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
    # tests/x87: hashes of x87 results, to compare with a run on real hardware (x87-compare)
    "x87": Game(
        exe="x87.exe",
        folder="x87",
        arch="x32",
        args=("C:\\logs\\x87.txt",),
    ),
    # bench/x87: ns per x87 instruction at each precision
    "x87-bench": Game(
        exe="x87_bench.exe",
        folder="x87",
        arch="x32",
        args=("C:\\logs\\x87-bench.txt",),
    ),
    "hades": Game(
        exe="Hades.exe",
        folder="Hades\\x64",
        dlls=("d3d11", "dxgi"),
        appid=1145360,
    ),
    # its own Vulkan build: no Direct3D, so either renderer is the same launch
    "hades-vk": Game(
        exe="Hades.exe",
        folder="Hades\\x64Vk",
        appid=1145360,
    ),
    "d3d11-bench": Game(
        exe="d3d11_bench.exe",
        folder="bench",
        dlls=("d3d11", "dxgi"),
        args=("C:\\logs\\d3d11_bench.txt",),
    ),
    "swapchain-bench": Game(
        exe="swapchain_bench.exe",
        folder="bench",
        args=("C:\\logs\\swapchain_bench.txt",),
    ),
}


def steam_env(game: Game, offline: bool = False) -> dict[str, str]:
    """What fumarole's steamclient reads for a Steam game; empty for other programs. Offline points it at
    a folder that holds no account, so it signs in nowhere."""
    if not game.appid:
        return {}
    return {
        "SteamAppId": str(game.appid),
        "FUMAROLE_CONFIG_DIR": "C:\\fumarole\\" + ("no-account" if offline else "config"),
        "FUMAROLE_DATA_DIR": "C:\\fumarole\\data",
        "FUMAROLE_LOG_FILE": "C:\\logs\\steamclient.log",
    }


def launch_command(game: Game) -> list[str]:
    """The program and arguments that start the game, through fumarole-launch for a Steam game."""
    if not game.appid:
        return [game.exe, *game.args]
    return ["C:\\fumarole\\fumarole-launch.exe", f"C:\\{game.folder}\\{game.exe}", *game.args]


def winestart(game: Game, renderer: str, env: dict[str, str], reg: list[list[str]], offline: bool) -> str:
    lines = ["@echo off", "mkdir C:\\logs 2>nul"]
    lines += [f"set {name}={value}" for name, value in env.items()]
    lines.append('reg add "HKCU\\Software\\Wine\\Direct3D" /v renderer /d vulkan /f >nul')
    lines += [f'C:\\{reg_link.FOLDER}\\{reg_link.EXE} "{key}" "{target}"' for key, target in game.reg_links]
    if game.reported_gpu:
        exe, gpu = game.reported_gpu
        lines.append(f'reg add "HKCU\\Software\\Wine\\AppDefaults\\{exe}\\X11 Driver" /v ReportedGpu /d {gpu} /f >nul')
    if game.compat_layer:
        exe, layer = game.compat_layer
        lines.append(f'reg add "HKCU\\{COMPAT_LAYERS}" /v {exe} /d "{layer}" /f >nul')
    lines += [f'reg add "HKCU\\{key}" /v {value} /t REG_DWORD /d {data} /f >nul' for key, value, data in reg]
    overrides = ",".join(game.dlls)
    if renderer == "wined3d":
        if overrides:
            lines.append(f"set WINEDLLOVERRIDES=%WINEDLLOVERRIDES%;{overrides}=b")
    else:
        # The ARM64EC build runs natively inside an x64 game
        folder = "arm64ec" if game.arch == "x64" else game.arch
        # beside the program that loads them, which a wrapper may have copied elsewhere
        target = game.process_dir or game.folder
        lines.append(f'mkdir "C:\\{target}" 2>nul')
        for dll in game.dlls:
            lines.append(f'copy /y C:\\dxvk\\{folder}\\{dll}.dll "C:\\{target}\\" >nul')
        lines.append(f"set WINEDLLOVERRIDES=%WINEDLLOVERRIDES%;{overrides}=n,b")
        lines.append("set DXVK_LOG_PATH=C:\\logs")
    if game.folder:
        lines.append(f"cd /d C:\\{game.folder}")
    lines += [f"set {name}={value}" for name, value in steam_env(game, offline).items()]
    command = launch_command(game)
    # Started detached so cmd and its console window (a screen-sized bitmap in conhost) exit
    lines.append('start "" ' + " ".join(command))
    return "\r\n".join(lines) + "\r\n"


# fumarole's Windows binaries and their names under C:\fumarole; Steam2-era games load the 32-bit
# steamclient as steam.dll (fumarole docs/steamclient.md)
FUMAROLE_FILES = (
    ("fumarole-launch.exe", "fumarole-launch.exe"),
    ("steamclient.dll", "fumarole-steamclient.dll"),
    ("steamclient64.dll", "fumarole-steamclient64.dll"),
    ("steamclient.dll", "steam.dll"),
)


def stage_fumarole(tc: Toolchains, device: Device) -> None:
    """fumarole's Windows binaries under their staged names, and the host's stored account."""
    device.run_as(f"mkdir -p {PREFIX}/drive_c/fumarole/config {PREFIX}/drive_c/fumarole/data")
    for source, name in FUMAROLE_FILES:
        device.write_file(f"{PREFIX}/drive_c/fumarole/{name}", (tc.fumarole_windows / source).read_bytes())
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


def launch(device: Device, name: str, renderer: str, winedebug: str | None,
           env: dict[str, str], reg: list[list[str]], offline: bool = False,
           display: int | None = None, desktop: str | None = None,
           refresh: int | None = None) -> None:
    """Starts a game, on the device's screen or on another display (one scrcpy --new-display made), with
    the Windows desktop at the display's size or at a given one, and the display at a refresh rate."""
    game = GAMES[name]
    device.occupancy.check()
    device.shell(f"am force-stop {HOST_PACKAGE}")
    device.write_file(f"{PREFIX}/drive_c/winestart.cmd", winestart(game, renderer, env, reg, offline).encode())
    if winedebug:
        device.write_file("files/winedebug", winedebug.encode() + b"\n")
    else:
        device.run_as("rm -f files/winedebug")
    device.run_as(f"rm -rf {PREFIX}/drive_c/logs files/log")
    options = f"-n {ACTIVITY}"
    if desktop:
        options += f" --es desktop_size {desktop}"
    if refresh:
        options += f" --ei refresh_rate {refresh}"
    if display is None:
        device.wake()
    else:
        options += f" --display {display}"
    device.act(f"am start {options}")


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

