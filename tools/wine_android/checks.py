"""Host checks of Wine-fork code that runs on Android, built from the fork's own sources."""

from __future__ import annotations

from .config import BUILD, REPO, WINE_SRC
from .process import run

OUTPUT = BUILD / "checks"

# Check name: its source under tests/ and the fork folder it includes
CHECKS = {
    "buffer-cache": (REPO / "tests/buffer-cache/buffer_cache_test.c", WINE_SRC / "dlls/wineandroid.drv"),
}


def check(name: str) -> None:
    """Builds the check with the host's clang and runs it; a failing check exits non-zero."""
    source, include = CHECKS[name]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    program = OUTPUT / source.stem
    run(["clang", "-O1", "-Wall", "-Wextra", "-Werror", f"-I{include}", "-o", program, source])
    run([program])
