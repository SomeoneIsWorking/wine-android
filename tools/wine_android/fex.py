"""FEX's ARM64EC and WoW64 DLLs, configured as FEX's CI builds its Wine artifacts (LTO off)."""

from __future__ import annotations

from pathlib import Path

from .config import BUILD, FEX_SRC, Toolchains
from .process import run

# Each target's Wine DLL: build directory name, llvm-mingw triple, DLL name.
TARGETS = (
    ("fex-arm64ec", "arm64ec-w64-mingw32", "libarm64ecfex.dll"),
    ("fex-wow64", "aarch64-w64-mingw32", "libwow64fex.dll"),
)


def dlls() -> list[Path]:
    return [BUILD / name / "install" / dll for name, _, dll in TARGETS]


def build(tc: Toolchains) -> None:
    env = {"PATH": tc.path_with_mingw()}
    for name, triple, _ in TARGETS:
        build_dir = BUILD / name
        if not (build_dir / "build.ninja").exists():
            run(
                [
                    "cmake",
                    "-S", FEX_SRC,
                    "-B", build_dir,
                    "-G", "Ninja",
                    "-DCMAKE_BUILD_TYPE=Release",
                    f"-DCMAKE_TOOLCHAIN_FILE={FEX_SRC / 'Data/CMake/toolchain_mingw.cmake'}",
                    f"-DMINGW_TRIPLE={triple}",
                    f"-DCMAKE_INSTALL_PREFIX={build_dir / 'install'}",
                    "-DCMAKE_INSTALL_LIBDIR=.",
                    # one launcher: FEX would put its own in front of the one CMake is given
                    "-DENABLE_CCACHE=False",
                    "-DCMAKE_C_COMPILER_LAUNCHER=ccache",
                    "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache",
                    "-DENABLE_LTO=False",
                    "-DENABLE_ASSERTIONS=False",
                    "-DENABLE_JEMALLOC_GLIBC_ALLOC=False",
                    "-DBUILD_TESTING=False",
                    "-DTUNE_ARCH=generic",
                    "-DTUNE_CPU=none",
                    "-DRANGES_NATIVE=OFF",
                ],
                env=env,
            )
        run(["cmake", "--build", build_dir, "-j", str(tc.jobs)], env=env)
        run(["cmake", "--install", build_dir], env=env)
