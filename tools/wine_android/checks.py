"""Host checks of Wine-fork code that runs on Android, built from the fork's own sources."""

from __future__ import annotations

import shutil
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

from . import frame_cost
from .config import BUILD, REPO, WINE_SRC, Toolchains
from .process import run

OUTPUT = BUILD / "checks"


@dataclass(frozen=True)
class Check:
    source: Path
    fork_sources: tuple[Path, ...]
    flags: tuple[str, ...]
    start: Callable[[Path, Toolchains], None] = lambda program, _: run([program])


def _measured(program: Path, tc: Toolchains) -> None:
    """Runs the program with frame_cost's layer laid out as on the device, and reads its run."""
    tool = frame_cost.Tool(tc.frame_cost, tc.ndk)
    folder = OUTPUT / "vulkan-layer"
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir()
    layer = Path(shutil.copy(tool.host_layer(), folder))
    (folder / "settings").write_text(frame_cost.settings(program.name[:15], {"pictures": "0"}))
    # Mesa's processor driver: the check then needs no graphics chip and takes no time of it
    run([program, layer], env={"VK_LOADER_DRIVERS_SELECT": "lvp*"})
    said = tool.report("hotspots", folder, 5)
    print(said)
    for size in ("640x480", "320x240"):
        if f"pass {size}" not in said:
            raise SystemExit(f"the layer did not time the {size} pass")


WIN32U = WINE_SRC / "dlls/win32u"
# Needs a built Wine for its config.h; Wine's own headers do not pass -Wextra.
WIN32U_FLAGS = (
    "-D__WINESRC__", "-DWINE_UNIX_LIB", "-DWINE_NO_TRACE_MSGS", "-DWINE_NO_DEBUG_MSGS",
    "-D_FILE_OFFSET_BITS=64", f"-I{BUILD / 'wine-android/include'}",
    f"-I{WINE_SRC / 'include'}", f"-I{WIN32U}",
)
CHECKS = {
    "buffer-cache": Check(
        REPO / "tests/buffer-cache/buffer_cache_test.c",
        (),
        ("-Wall", "-Wextra", "-Werror", f"-I{WINE_SRC / 'dlls/wineandroid.drv'}"),
    ),
    "minimized-windows": Check(
        REPO / "tests/minimized-windows/minimized_windows_test.c",
        (),
        ("-Wall", "-Wextra", "-Werror", f"-I{WINE_SRC / 'dlls/wineandroid.drv'}"),
    ),
    "render-passes": Check(
        REPO / "tests/render-passes/render_passes_test.c",
        (WIN32U / "vulkan_passes.c",),
        WIN32U_FLAGS,
    ),
    "swapchain-images": Check(
        REPO / "tests/swapchain-images/swapchain_images_test.c",
        (WIN32U / "vulkan_images.c",),
        WIN32U_FLAGS,
    ),
    "copy-queue": Check(
        REPO / "tests/copy-queue/copy_queue_test.c",
        (WIN32U / "vulkan_queues.c",),
        WIN32U_FLAGS,
    ),
    "vulkan-layer": Check(
        REPO / "tests/vulkan-layer/vulkan_layer_test.c",
        (WIN32U / "vulkan_layer.c",),
        WIN32U_FLAGS,
        _measured,
    ),
}


def check(name: str, tc: Toolchains) -> None:
    """Builds the check with the host's clang and runs it; a failing check exits non-zero."""
    chosen = CHECKS[name]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    program = OUTPUT / chosen.source.stem
    run(["clang", "-O1", *chosen.flags, "-o", program, chosen.source, *chosen.fork_sources])
    chosen.start(program, tc)
