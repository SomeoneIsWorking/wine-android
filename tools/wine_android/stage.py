"""The tree the host app runs from, laid out as its files/ directory.

    arm64-v8a/bin, arm64-v8a/lib   Wine, FEX's DLLs, FreeType, GnuTLS
    share/wine                     Wine's data, Wine Mono
    prefix/drive_c/dxvk/x64, x32, arm64ec
                                   the DXVK fork's DLLs, copied beside a game (games.py)
    prefix/drive_c/bench           the benchmark programs (bench.py)
    prefix/drive_c/wine-android    reg_link.exe (reg_link.py)
"""

from __future__ import annotations

import os
import shutil
from pathlib import Path

from . import assets, bench, dxvk, fex, reg_link, wine
from .config import BUILD, Toolchains

STAGE = BUILD / "stage"
DXVK_DIR = STAGE / "prefix/drive_c/dxvk"

# FreeType and GnuTLS with its libraries, by soname (README).
DEPS = ("libfreetype.so", "libgnutls.so", "libhogweed.so.6", "libnettle.so.8", "libgmp.so",
        "libtasn1.so")


def _link_tree(src: Path, dest: Path) -> None:
    shutil.copytree(src, dest, copy_function=os.link, dirs_exist_ok=True, symlinks=True)


def _link(src: Path, dest_dir: Path) -> None:
    dest_dir.mkdir(parents=True, exist_ok=True)
    os.link(src, dest_dir / src.name)


def build(tc: Toolchains) -> None:
    if STAGE.exists():
        shutil.rmtree(STAGE)
    abi = STAGE / "arm64-v8a"
    _link_tree(wine.INSTALL_DIR / "arm64-v8a", abi)  # Wine's Android install names the ABI
    _link_tree(wine.INSTALL_DIR / "share/wine", STAGE / "share/wine")
    for dll in fex.dlls():
        _link(dll, abi / "lib/wine/aarch64-windows")
    for lib in DEPS:
        _link(tc.deps / "lib" / lib, abi / "lib")
    _link_tree(assets.WINE_MONO.fetch(), STAGE / "share/wine/mono")
    for folder in dxvk.ARCHES:
        for dll in sorted((dxvk.INSTALL / folder).glob("*.dll")):
            _link(dll, DXVK_DIR / folder)
    _link(dxvk.INSTALL / "revision", DXVK_DIR)
    for program in bench.programs():
        _link(program, STAGE / "prefix/drive_c/bench")
    _link(reg_link.program(reg_link.DEVICE_ARCH), STAGE / "prefix/drive_c" / reg_link.FOLDER)
