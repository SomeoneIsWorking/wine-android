"""Builds Wine for Android and the host app, installs them on a device and starts games there.

Build steps (`build all` runs them in order):
  wine-tools   native Wine build tools                        -> build/wine-tools
  wine         Wine for aarch64-linux-android                 -> build/wine-android/install
  fex          FEX's libarm64ecfex.dll and libwow64fex.dll     -> build/fex-*/install
  dxvk         the DXVK fork as Wine PE DLLs                    -> build/dxvk-pe/install
  bench        the benchmark programs (bench/)                 -> build/bench
  stage        the tree WineActivity runs from                 -> build/stage
  apk          the host app (WineActivity, debuggable)         -> build/host-apk/winehost.apk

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

Toolchains: WINE_ANDROID_NDK, ANDROID_HOME, WINE_ANDROID_LLVM_MINGW, WINE_ANDROID_DEPS (FreeType
and GnuTLS for Android, README), WINE_ANDROID_FUMAROLE_WINDOWS, WINE_ANDROID_JOBS.
"""

from __future__ import annotations

import argparse
from pathlib import Path

from . import bench, device, dxvk, fex, games, host_apk, stage, wine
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


def main() -> None:
    parser = argparse.ArgumentParser(
        prog="python -m tools.wine_android",
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--serial", help="adb serial of the device")
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("build", help="run build steps")
    build.add_argument("steps", nargs="+", choices=[*BUILD_STEPS, "all"])
    commands.add_parser("install", help="install the apk and push the stage")
    commands.add_parser("fumarole", help="stage fumarole and the account")
    put = commands.add_parser("put", help="copy a host directory into the prefix")
    put.add_argument("source", type=Path)
    put.add_argument("folder")
    launch = commands.add_parser("launch", help="start a game")
    launch.add_argument("game", choices=games.GAMES)
    launch.add_argument("renderer", choices=games.RENDERERS)
    launch.add_argument("--winedebug", help="WINEDEBUG for the run (logs to files/log)")
    collect = commands.add_parser("collect", help="save a screenshot and the logs")
    collect.add_argument("game", choices=games.GAMES)
    collect.add_argument("label")
    measure = commands.add_parser("bench", help="run a bench and save its result")
    measure.add_argument("bench", choices=bench.PROGRAMS)
    measure.add_argument("renderer", choices=games.RENDERERS)
    measure.add_argument("label")
    host_bench = commands.add_parser("bench-host", help="run a bench under this machine's Wine")
    host_bench.add_argument("bench", choices=bench.PROGRAMS)
    host_bench.add_argument("label")
    args = parser.parse_args()

    tc = Toolchains.from_env()
    target = device.Device(args.serial)
    if args.command == "build":
        tc.require()
        steps = BUILD_STEPS.values() if "all" in args.steps else [BUILD_STEPS[s] for s in args.steps]
        for step in steps:
            step(tc)
    elif args.command == "install":
        device.install(tc, args.serial)
    elif args.command == "fumarole":
        games.stage_fumarole(tc, target)
    elif args.command == "put":
        games.put(target, args.source, args.folder)
    elif args.command == "launch":
        games.launch(target, args.game, args.renderer, args.winedebug)
    elif args.command == "collect":
        games.collect(target, args.game, args.label)
    elif args.command == "bench":
        bench.measure(target, args.bench, args.renderer, args.label)
    elif args.command == "bench-host":
        bench.measure_host(args.bench, args.label)


if __name__ == "__main__":
    main()
