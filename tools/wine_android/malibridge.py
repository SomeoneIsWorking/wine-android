"""MaliBridge's in-process Vulkan layer (GPL-3.0, built from its pinned fork, never copied)."""

from __future__ import annotations

from pathlib import Path

from .config import ANDROID_API, BUILD, MALIBRIDGE_SRC, Toolchains
from .process import run

BUILD_DIR = BUILD / "malibridge"
LAYER = "libVkLayer_malibridge_compat.so"


def layer() -> Path:
    return BUILD_DIR / LAYER


def build(tc: Toolchains) -> None:
    if not (BUILD_DIR / "build.ninja").exists():
        include = f"-I{tc.vulkan_headers / 'include'}"
        run(
            [
                "cmake",
                "-S", MALIBRIDGE_SRC,
                "-B", BUILD_DIR,
                "-G", "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
                f"-DCMAKE_TOOLCHAIN_FILE={tc.ndk / 'build/cmake/android.toolchain.cmake'}",
                "-DANDROID_ABI=arm64-v8a",
                f"-DANDROID_PLATFORM={ANDROID_API}",
                "-DANDROID_STL=c++_static",
                f"-DCMAKE_C_FLAGS={include}",
                f"-DCMAKE_CXX_FLAGS={include}",
            ]
        )
    run(["cmake", "--build", BUILD_DIR, "--target", "VkLayer_malibridge_compat", "-j", str(tc.jobs)])
