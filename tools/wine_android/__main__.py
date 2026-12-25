"""Builds Wine for Android and the host app, installs them on a device and starts games there.

Build steps (`build all` runs them in order, all but package and host-d3d):
  wine-tools   native Wine build tools                        -> build/wine-tools
  wine         Wine for aarch64-linux-android                 -> build/wine-android/install
  fex          FEX's libarm64ecfex.dll and libwow64fex.dll     -> build/fex-*/install
  dxvk         the DXVK fork as Wine PE DLLs                    -> build/dxvk-pe/install
  bench        the benchmark programs (bench/)                 -> build/bench
  stage        the tree WineActivity runs from                 -> build/stage
  apk          the host app (WineActivity, debuggable)         -> build/host-apk/winehost.apk
  package      the stage as openSU downloads it (package.py)  -> build/package
  host-d3d     the fork's x86 ddraw, d3d9, wined3d, their tests and tests/ddraw-front for this
               machine's Wine                                  -> build/wine-host-d3d

Device commands (adb; --serial picks the device):
  install                 installs the apk and pushes what changed in the stage
  fumarole                stages fumarole's Windows binaries and the host's fumarole account
  put SOURCE FOLDER       copies a host directory to C:\\FOLDER in the prefix
  launch GAME RENDERER    writes C:\\winestart.cmd for GAME and starts the app (games.py)
  collect GAME LABEL      screenshot and logs -> scratch/GAME/LABEL-<time>/
  bench BENCH RENDERER LABEL
                          runs a bench, with CPU per thread and SurfaceFlinger timestats
                          -> scratch/BENCH/LABEL-<time>/
  bench-host BENCH LABEL  the same under this machine's Wine with the fork's x64 DLLs, hidden
  sample EXE LABEL [--seconds S]
                          CPU per thread of a running EXE and SurfaceFlinger's timestats over S
                          seconds, without relaunching -> scratch/sample/LABEL-<time>/
  profile EXE LABEL [--seconds S]
                          waits for EXE, then splits its main thread's time over S seconds into
                          FEX's translated code, FEX, Wine and the kernel, with its off-CPU waits
                          (profile.py) -> scratch/profile/LABEL-<time>/
  act COMMAND             a shell command that wakes the device, starts an app or sends input
  free [--wait S]         exits 0 once nobody uses the device, looking again for up to S seconds
  session LABEL           the open device checks in one unattended run (docs/device-checks.md)
                          -> scratch/session/LABEL-<time>/result.txt

A command that wakes the device, starts an app or sends input first checks that nobody uses the device
(another app on its screen, or a touch or key on the device itself; occupancy.py) and stops if so.

Host commands:
  d3d-host LABEL [--renderer R]
                          tests/ddraw-front with a screenshot, then Wine's ddraw and d3d9 tests,
                          under this machine's Wine with the host-d3d modules, in a virtual
                          desktop window -> scratch/d3d-host/LABEL-<time>/
  x87-compare REFERENCE OTHER
                          names the operations whose results differ between two outputs of tests/x87
  game-host GAME LABEL [--renderer R] [--reg KEY VALUE DWORD]... [--seconds S] [--interval I]
            [--winedebug D] [--click T X Y]... [--key T NAME]... [--d3d D] [--offline]
                          a Steam game from fumarole's apps under this machine's Wine, in its own
                          prefix and headless Gamescope: frames every I seconds, clicks and keys
                          at the times given, and the game's PopCap registry keys
                          -> scratch/game-host/LABEL-<time>/
  check NAME              builds and runs a host check of fork code (checks.py)

Toolchains: WINE_ANDROID_NDK, ANDROID_HOME, WINE_ANDROID_LLVM_MINGW, WINE_ANDROID_DEPS (FreeType
and GnuTLS for Android, README), WINE_ANDROID_FUMAROLE_WINDOWS, XDG_DATA_HOME (fumarole's apps),
WINE_ANDROID_FRAME_COST (re-harness tools/frame_cost.py), WINE_ANDROID_JOBS.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from . import (
    bench,
    checks,
    device,
    dxvk,
    fex,
    frame_cost,
    games,
    host_apk,
    host_d3d,
    host_game,
    package,
    profile,
    session,
    stage,
    wine,
    x87,
)
from .config import Toolchains

BUILD_STEPS = {
    "wine-tools": wine.build_tools,
    "wine": wine.build_android,
    "fex": fex.build,
    "dxvk": dxvk.build,
    "bench": bench.build,
    "stage": stage.build,
    "apk": host_apk.build,
}
HOST_BUILD_STEPS = {"host-d3d": host_d3d.build, "package": package.build}


def main() -> None:
    parser = argparse.ArgumentParser(
        prog="python -m tools.wine_android",
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--serial", help="adb serial of the device")
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("build", help="run build steps")
    build.add_argument("steps", nargs="+", choices=[*BUILD_STEPS, *HOST_BUILD_STEPS, "all"])
    commands.add_parser("install", help="install the apk and push the stage")
    commands.add_parser("fumarole", help="stage fumarole and the account")
    put = commands.add_parser("put", help="copy a host directory into the prefix")
    put.add_argument("source", type=Path)
    put.add_argument("folder")
    launch = commands.add_parser("launch", help="start a game")
    launch.add_argument("game", choices=games.GAMES)
    launch.add_argument("renderer", choices=games.RENDERERS)
    launch.add_argument("--winedebug", help="WINEDEBUG for the run (logs to files/log)")
    launch.add_argument("--env", action="append", default=[], metavar="NAME=VALUE",
                        help="an environment variable winestart.cmd sets for the game, such as FEX_TSOENABLED=0")
    launch.add_argument("--reg", nargs=3, action="append", default=[], metavar=("KEY", "VALUE", "DWORD"),
                        help="a REG_DWORD under HKCU that winestart.cmd sets before the game")
    launch.add_argument("--offline", action="store_true",
                        help="start a Steam game without the account, so measuring runs sign in nowhere")
    launch.add_argument("--display", type=int, metavar="ID",
                        help="another display to start on, such as one scrcpy --new-display made; the screen stays as it is")
    launch.add_argument("--desktop", metavar="WxH", default=games.DESKTOP,
                        help="the Windows desktop's size, scaled to the display (default: %(default)s)")
    launch.add_argument("--refresh", type=int, metavar="HZ",
                        help="the display's refresh rate while the game is shown (default: the system's, 60)")
    launch.add_argument("--embedded", action="store_true",
                        help="Wine in a service, its desktop shown in the host app's own window")
    collect = commands.add_parser("collect", help="save a screenshot and the logs")
    collect.add_argument("game", choices=games.GAMES)
    collect.add_argument("label")
    measure = commands.add_parser("bench", help="run a bench and save its result")
    measure.add_argument("bench", choices=bench.PROGRAMS)
    measure.add_argument("renderer", choices=games.RENDERERS)
    measure.add_argument("label")
    measure.add_argument("--refresh", type=int, metavar="HZ", help="the display's refresh rate during the run")
    measure.add_argument("--embedded", action="store_true", help="as launch's")
    host_bench = commands.add_parser("bench-host", help="run a bench under this machine's Wine")
    host_bench.add_argument("bench", choices=bench.PROGRAMS)
    host_bench.add_argument("label")
    running = commands.add_parser("sample", help="sample a running exe's CPU and frame stats")
    running.add_argument("exe")
    running.add_argument("label")
    running.add_argument("--seconds", type=float, default=10.0)
    profiled = commands.add_parser("profile", help="split an exe's main-thread time by owner")
    profiled.add_argument("exe")
    profiled.add_argument("label")
    profiled.add_argument("--seconds", type=float, default=40.0)
    d3d_host = commands.add_parser("d3d-host", help="run the d3d tests under this machine's Wine")
    d3d_host.add_argument("label")
    d3d_host.add_argument("--renderer", default="vulkan", choices=("vulkan", "gl"))
    game_host = commands.add_parser("game-host", help="run a fumarole game under this machine's Wine")
    game_host.add_argument("game", choices=games.GAMES)
    game_host.add_argument("label")
    game_host.add_argument("--renderer", default="gl", choices=("vulkan", "gl", "no3d"))
    game_host.add_argument("--reg", nargs=3, action="append", default=[], metavar=("KEY", "VALUE", "DWORD"),
                           help="a REG_DWORD under HKCU to set before the start")
    game_host.add_argument("--seconds", type=float, default=60.0)
    game_host.add_argument("--interval", type=float, default=5.0)
    game_host.add_argument("--winedebug", default="-all", help="WINEDEBUG for the run (in wine.log)")
    game_host.add_argument("--click", nargs=3, action="append", default=[], metavar=("T", "X", "Y"),
                           help="a left click at X,Y of Gamescope's 1920x1200 screen T seconds in")
    game_host.add_argument("--d3d", default="wine", choices=host_game.D3D_CHOICES,
                           help="who draws: this Wine, the fork's wined3d (build host-d3d) or DXVK (build dxvk)")
    game_host.add_argument("--key", nargs=2, action="append", default=[], metavar=("T", "NAME"),
                           help="an xdotool key name pressed T seconds in")
    game_host.add_argument("--offline", action="store_true", help="start without the Steam account")
    acting = commands.add_parser("act", help="run a device shell command that wakes it, starts an app or sends input")
    acting.add_argument("shell_command", metavar="COMMAND")
    free = commands.add_parser("free", help="exit 0 once nobody uses the device")
    free.add_argument("--wait", type=float, default=0.0, metavar="S", help="look again for up to S seconds (default: once)")
    unattended = commands.add_parser("session", help="run the open device checks in one go")
    unattended.add_argument("label")
    unattended.add_argument("--only", action="append", choices=session.STEPS, metavar="STEP",
                            help=f"just this step, may be repeated: {', '.join(session.STEPS)}")
    unattended.add_argument("--scrcpy", default="scrcpy", help="the scrcpy program (default: on PATH)")
    unattended.add_argument("--generator", type=Path, required=True,
                            help="a folder with opensu-framegen-pairs for arm64 and its libraries")
    unattended.add_argument("--frames", type=Path, required=True,
                            help="a folder with 1080 and 720, each holding PNG frames of that height")
    unattended.add_argument("--vkcaps", type=Path, required=True, help="tests/vkcaps built for arm64")
    unattended.add_argument("--apk", type=Path, required=True, help="openSU's release-signed APK")
    unattended.add_argument("--debuggable-apk", type=Path, required=True, help="the same build, debuggable")
    unattended.add_argument("--rom", type=Path, required=True, help="a cartridge ROM free to copy, such as a .gbc")
    unattended.add_argument("--stream-game", metavar="ID",
                            help="a paired openSU's game to stream for 90 s (default: no stream)")
    x87_files = commands.add_parser("x87-compare", help="compare two outputs of tests/x87")
    x87_files.add_argument("reference", type=Path, help="the output on real hardware")
    x87_files.add_argument("other", type=Path, help="the emulator's output")
    host_check = commands.add_parser("check", help="build and run a host check of fork code")
    host_check.add_argument("name", choices=checks.CHECKS)
    args = parser.parse_args()

    tc = Toolchains.from_env()
    target = device.Device(args.serial)
    if args.command == "build":
        tc.require()
        named = BUILD_STEPS | HOST_BUILD_STEPS
        steps = BUILD_STEPS.values() if "all" in args.steps else [named[s] for s in args.steps]
        for step in steps:
            step(tc)
    elif args.command == "install":
        device.install(target)
    elif args.command == "fumarole":
        games.stage_fumarole(tc, target)
    elif args.command == "put":
        games.put(target, args.source, args.folder)
    elif args.command == "launch":
        games.launch(target, args.game, args.renderer, args.winedebug,
                     dict(item.split("=", 1) for item in args.env), args.reg, args.offline, args.display, args.desktop,
                     args.refresh, args.embedded)
    elif args.command == "collect":
        games.collect(target, args.game, args.label)
    elif args.command == "bench":
        bench.measure(target, args.bench, args.renderer, args.label, args.refresh, args.embedded)
    elif args.command == "bench-host":
        bench.measure_host(args.bench, args.label)
    elif args.command == "sample":
        bench.sample(target, args.exe, args.label, args.seconds)
    elif args.command == "profile":
        profile.profile(target, tc, args.exe, args.label, args.seconds)
    elif args.command == "act":
        target.act(args.shell_command)
    elif args.command == "free":
        target.occupancy.wait_until_free(args.wait)
    elif args.command == "session":
        tools = session.Tools(args.scrcpy, args.generator, args.frames, args.vkcaps,
                              frame_cost.Tool(tc.frame_cost, tc.ndk))
        apks = session.Apks(args.apk, args.debuggable_apk)
        if not session.unattended(target, args.label, args.only, tools, apks, args.rom, args.stream_game, tc):
            sys.exit(1)
    elif args.command == "x87-compare":
        if not x87.compare(args.reference, args.other):
            sys.exit(1)
    elif args.command == "check":
        checks.check(args.name, tc)
    elif args.command == "game-host":
        host_game.run(tc, args.game, args.label, args.renderer, args.reg, args.seconds, args.interval,
                     args.winedebug, host_game.actions(args.click, args.key), args.d3d, args.offline)
    elif args.command == "d3d-host":
        host_d3d.test(args.label, args.renderer)


if __name__ == "__main__":
    main()
