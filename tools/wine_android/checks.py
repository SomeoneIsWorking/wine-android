"""Host checks of Wine-fork code that runs on Android, built from the fork's own sources."""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from .config import BUILD, REPO, WINE_SRC
from .process import run

OUTPUT = BUILD / "checks"


@dataclass(frozen=True)
class Check:
    source: Path
    fork_sources: tuple[Path, ...]
    flags: tuple[str, ...]


WIN32U = WINE_SRC / "dlls/win32u"
CHECKS = {
    "buffer-cache": Check(
        REPO / "tests/buffer-cache/buffer_cache_test.c",
        (),
        ("-Wall", "-Wextra", "-Werror", f"-I{WINE_SRC / 'dlls/wineandroid.drv'}"),
    ),
    # Needs a built Wine for its config.h; Wine's own headers do not pass -Wextra.
    "render-passes": Check(
        REPO / "tests/render-passes/render_passes_test.c",
        (WIN32U / "vulkan_passes.c",),
        (
            "-D__WINESRC__", "-DWINE_UNIX_LIB", "-DWINE_NO_TRACE_MSGS", "-DWINE_NO_DEBUG_MSGS",
            "-D_FILE_OFFSET_BITS=64", f"-I{BUILD / 'wine-android/include'}",
            f"-I{WINE_SRC / 'include'}", f"-I{WIN32U}",
        ),
    ),
}


def check(name: str) -> None:
    """Builds the check with the host's clang and runs it; a failing check exits non-zero."""
    chosen = CHECKS[name]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    program = OUTPUT / chosen.source.stem
    run(["clang", "-O1", *chosen.flags, "-o", program, chosen.source, *chosen.fork_sources])
    run([program])
