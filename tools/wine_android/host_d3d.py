"""The fork's x86 ddraw, d3d9 and wined3d with their Wine tests, run under this machine's Wine.

The build configures a host tree from the pinned Wine and makes only these PE modules. A run loads
them as native DLLs from the tests' folder, in a prefix of its own whose windows open in a Wine
virtual desktop, with wined3d's renderer chosen by WINE_D3D_CONFIG, and saves each test's summary and a
screenshot taken during tests/ddraw-front under scratch/d3d-host/<label>-<time>/.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import time
from pathlib import Path

from .config import BUILD, REPO, WINE_SRC, Toolchains
from .process import run
from .wine import TOOLS_DIR

HOST_DIR = BUILD / "wine-host-d3d"
PREFIX = HOST_DIR / "prefix"
WORK = HOST_DIR / "work"
FRONT_SRC = REPO / "tests/ddraw-front/ddraw_front.c"
FRONT_EXE = BUILD / "ddraw-front/ddraw_front.exe"

MODULES = {
    "ddraw.dll": "dlls/ddraw/i386-windows/ddraw.dll",
    "d3d9.dll": "dlls/d3d9/i386-windows/d3d9.dll",
    "wined3d.dll": "dlls/wined3d/i386-windows/wined3d.dll",
}
TEST_PROGRAMS = {
    "ddraw_test.exe": "dlls/ddraw/tests/i386-windows/ddraw_test.exe",
    "d3d9_test.exe": "dlls/d3d9/tests/i386-windows/d3d9_test.exe",
}
# Test units that draw to or read from a swapchain's front buffer
TESTS = (
    ("ddraw_test.exe", "ddraw1"),
    ("ddraw_test.exe", "ddraw2"),
    ("ddraw_test.exe", "ddraw4"),
    ("ddraw_test.exe", "ddraw7"),
    ("d3d9_test.exe", "device"),
    ("d3d9_test.exe", "visual"),
)
# Wine maps its own module for a file carrying this mark, whatever folder the file is in
BUILTIN_MARK = b"Wine builtin DLL"
BUILTIN_MARK_OFFSET = 0x40
DESKTOP = ("d3dhost", "1024x768")
TEST_TIMEOUT_S = 600
FRONT_SETTLE_S = 4


def build(tc: Toolchains) -> None:
    HOST_DIR.mkdir(parents=True, exist_ok=True)
    env = {"PATH": tc.path_with_mingw()}
    if not (HOST_DIR / "Makefile").exists():
        run(
            [
                WINE_SRC / "configure",
                f"--with-wine-tools={TOOLS_DIR}",
                "--enable-archs=i386,x86_64",
                "--without-x",
                "--without-wayland",
                "--without-freetype",
                "--without-gnutls",
                "CC=clang",
                "CXX=clang++",
            ],
            cwd=HOST_DIR,
            env=env,
        )
    run(["make", f"-j{tc.jobs}", *MODULES.values(), *TEST_PROGRAMS.values()], cwd=HOST_DIR, env=env)
    FRONT_EXE.parent.mkdir(parents=True, exist_ok=True)
    run([tc.llvm_mingw / "bin/i686-w64-mingw32-clang", "-O2", "-Wall", "-Wextra", "-Werror", "-static",
         "-o", FRONT_EXE, FRONT_SRC, "-lddraw", "-ldxguid"])


def _env(renderer: str) -> dict[str, str]:
    return dict(os.environ, WINEPREFIX=str(PREFIX), WINEDEBUG="-all",
                WINEDLLOVERRIDES="ddraw,d3d9,wined3d=n", WINE_D3D_CONFIG=f"renderer={renderer}")


def _stage() -> None:
    WORK.mkdir(parents=True, exist_ok=True)
    for name, path in {**MODULES, **TEST_PROGRAMS}.items():
        image = bytearray((HOST_DIR / path).read_bytes())
        if name in MODULES:
            end = BUILTIN_MARK_OFFSET + len(BUILTIN_MARK)
            if image[BUILTIN_MARK_OFFSET:end] != BUILTIN_MARK:
                raise RuntimeError(f"{name} has no builtin mark at {BUILTIN_MARK_OFFSET:#x}")
            image[BUILTIN_MARK_OFFSET:end] = bytes(len(BUILTIN_MARK))
        (WORK / name).unlink(missing_ok=True)
        (WORK / name).write_bytes(image)
    shutil.copyfile(FRONT_EXE, WORK / FRONT_EXE.name)


def _summary(text: str) -> str:
    lines = [line for line in text.splitlines() if "tests executed" in line]
    return lines[-1] if lines else "no summary (crashed or timed out)"


def test(label: str, renderer: str) -> Path:
    """Runs tests/ddraw-front with a screenshot, then the Wine test units in TESTS."""
    out = REPO / "scratch" / "d3d-host" / f"{label}-{time.strftime('%H%M%S')}"
    out.mkdir(parents=True)
    _stage()
    env = _env(renderer)
    if not (PREFIX / "system.reg").exists():
        subprocess.run(["wine", "wineboot", "--init"], env=env, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        name, size = DESKTOP
        for key, value, data in ((r"HKCU\Software\Wine\Explorer", "Desktop", name),
                                 (r"HKCU\Software\Wine\Explorer\Desktops", name, size)):
            subprocess.run(["wine", "reg", "add", key, "/v", value, "/d", data, "/f"], env=env, check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    result = out / "ddraw-front.txt"
    with subprocess.Popen(["wine", FRONT_EXE.name, f"Z:{result}"], cwd=WORK, env=env,
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as front:
        time.sleep(FRONT_SETTLE_S)
        subprocess.run(["spectacle", "-b", "-n", "-f", "-o", out / "ddraw-front.png"], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        front.wait(timeout=TEST_TIMEOUT_S)

    summaries = []
    for program, unit in TESTS:
        log = out / f"{unit}.txt"
        with log.open("w") as handle:
            subprocess.run(["wine", program, unit], cwd=WORK, env=env,
                           stdout=handle, stderr=subprocess.STDOUT, timeout=TEST_TIMEOUT_S, check=False)
        summaries.append(f"{unit}: {_summary(log.read_text(errors='replace'))}")
    (out / "summary.txt").write_text("\n".join(summaries) + "\n")
    print(out)
    return out
