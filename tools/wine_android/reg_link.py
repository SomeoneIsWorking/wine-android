"""src/reg-link: the program that makes one HKCU key a registry link to another (a game's reg_links)."""

from __future__ import annotations

from pathlib import Path

from .config import BUILD, REPO, Toolchains
from .process import run

SOURCE = REPO / "src/reg-link/reg_link.c"
OUTPUT = BUILD / "reg-link"
EXE = "reg_link.exe"
FOLDER = "wine-android"  # under C:\, where the stage and a host prefix carry it
DEVICE_ARCH = "aarch64"
HOST_ARCH = "x86_64"


def program(arch: str) -> Path:
    return OUTPUT / arch / EXE


def build(tc: Toolchains) -> None:
    for arch in (DEVICE_ARCH, HOST_ARCH):
        program(arch).parent.mkdir(parents=True, exist_ok=True)
        run([tc.llvm_mingw / f"bin/{arch}-w64-mingw32-clang", "-std=c17", "-O2", "-Wall", "-Wextra", "-Werror",
             "-municode", "-s", "-o", program(arch), SOURCE, "-ladvapi32", "-lntdll"])
