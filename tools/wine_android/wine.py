"""Wine for aarch64-linux-android, with arm64ec, aarch64 and i386 PE DLLs."""

from __future__ import annotations

from pathlib import Path

from .config import BUILD, WINE_SRC, Toolchains
from .process import run

TOOLS_DIR = BUILD / "wine-tools"
ANDROID_DIR = BUILD / "wine-android"
INSTALL_DIR = ANDROID_DIR / "install"

# Wine's own Gradle package; the host app (host_apk.py) carries WineActivity instead.
_APK_TARGET = "dlls/wineandroid.drv/wine-debug.apk"


def build_tools(tc: Toolchains) -> None:
    """Native winebuild, winegcc, widl, wrc and the rest that the cross build runs."""
    TOOLS_DIR.mkdir(parents=True, exist_ok=True)
    # Clang's ELF target lacks -mabi=ms; with llvm-mingw on PATH configure takes the PE side.
    env = {"PATH": tc.path_with_mingw()}
    if not (TOOLS_DIR / "Makefile").exists():
        run(
            [
                WINE_SRC / "configure",
                "CC=clang",
                "CXX=clang++",
                "--enable-win64",
                "--without-x",
                "--without-gnutls",
                "--without-wayland",
                "--disable-tests",
            ],
            cwd=TOOLS_DIR,
            env=env,
        )
    # wrc reads locale.nls from the tools tree; sfnt2fon needs the host FreeType for the fonts.
    run(["make", f"-j{tc.jobs}", "__tooldeps__", "nls/locale.nls"], cwd=TOOLS_DIR, env=env)


def _preloader_is_pie(build_dir: Path) -> bool:
    preloader = build_dir / "loader/wine-preloader"
    if not preloader.exists():
        return True
    with preloader.open("rb") as image:
        header = image.read(18)
    return header[16] == 3  # ET_DYN


def build_android(tc: Toolchains) -> None:
    ANDROID_DIR.mkdir(parents=True, exist_ok=True)
    env = {"PATH": tc.path_with_mingw()}
    deps = tc.deps
    if not (ANDROID_DIR / "Makefile").exists():
        run(
            [
                WINE_SRC / "configure",
                "--host=aarch64-linux-android",
                f"--with-wine-tools={TOOLS_DIR}",
                "--enable-archs=arm64ec,aarch64,i386",
                f"--prefix={INSTALL_DIR}",
                "--without-x",
                "--without-wayland",
                "--disable-tests",
                # Never run: the Gradle package is skipped with make -o below.
                "GRADLE=/bin/false",
                f"CC={tc.android_cc}",
                f"CXX={tc.android_cc}++",
                f"FREETYPE_CFLAGS=-I{deps / 'include'} -I{deps / 'include/freetype'}",
                f"FREETYPE_LIBS=-L{deps / 'lib'} -lfreetype",
                f"GNUTLS_CFLAGS=-I{deps / 'include'}",
                f"GNUTLS_LIBS=-L{deps / 'lib'} -lgnutls",
            ],
            cwd=ANDROID_DIR,
            env=env,
        )
    if not _preloader_is_pie(ANDROID_DIR):
        # Linked before the static-PIE configure change; make does not relink it.
        (ANDROID_DIR / "loader/wine-preloader").unlink()
    run(["make", f"-j{tc.jobs}", "-o", _APK_TARGET], cwd=ANDROID_DIR, env=env)
    # Unstripped PE DLLs carry their DWARF into every process's private memory.
    run(
        [
            "make", "install-lib", "-o", _APK_TARGET,
            "INSTALL_PROGRAM_FLAGS=-s", f"STRIP={tc.ndk_bin / 'llvm-strip'}",
        ],
        cwd=ANDROID_DIR,
        env=env,
    )
