"""Where the build finds its toolchains; the one place that reads the environment."""

from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BUILD = REPO / "build"
WINE_SRC = REPO / "third_party" / "wine"
FEX_SRC = REPO / "third_party" / "fex"
DXVK_SRC = REPO / "third_party" / "dxvk"
HOST_DIR = REPO / "tests" / "host"

ANDROID_API = 31
HOST_PACKAGE = "io.github.someoneisworking.winehost"


def _path(name: str, default: Path) -> Path:
    value = os.environ.get(name)
    return Path(value) if value else default


@dataclass(frozen=True)
class Toolchains:
    ndk: Path
    android_sdk: Path
    llvm_mingw: Path
    deps: Path
    fumarole_windows: Path
    fumarole_config: Path
    fumarole_apps: Path
    frame_cost: Path
    jobs: int

    @staticmethod
    def from_env() -> Toolchains:
        home = Path.home()
        sdk = _path("ANDROID_HOME", home / ".local/share/android")
        return Toolchains(
            ndk=_path("WINE_ANDROID_NDK", sdk / "ndk/28.2.13676358"),
            android_sdk=sdk,
            llvm_mingw=_path("WINE_ANDROID_LLVM_MINGW", home / "dev/llvm-mingw-20261117"),
            deps=_path("WINE_ANDROID_DEPS", home / "dev/android-deps/arm64-android-dynamic"),
            fumarole_windows=_path(
                "WINE_ANDROID_FUMAROLE_WINDOWS", home / "repo/fumarole/build/agent/src/windows"
            ),
            fumarole_config=_path(
                "XDG_CONFIG_HOME", home / ".config"
            ) / "fumarole",
            fumarole_apps=_path("XDG_DATA_HOME", home / ".local/share") / "fumarole/apps",
            frame_cost=_path(
                "WINE_ANDROID_FRAME_COST", home / "repo/shared/re-harness/tools/frame_cost.py"
            ),
            jobs=int(os.environ.get("WINE_ANDROID_JOBS", "8")),
        )

    @property
    def ndk_bin(self) -> Path:
        return self.ndk / "toolchains/llvm/prebuilt/linux-x86_64/bin"

    @property
    def android_cc(self) -> Path:
        return self.ndk_bin / f"aarch64-linux-android{ANDROID_API}-clang"

    @property
    def build_tools(self) -> Path:
        return self.android_sdk / "build-tools/36.1.0"

    @property
    def android_jar(self) -> Path:
        return self.android_sdk / "platforms/android-36/android.jar"

    def path_with_mingw(self) -> str:
        return f"{self.llvm_mingw / 'bin'}:{os.environ['PATH']}"

    def require(self) -> None:
        for path in (self.ndk, self.llvm_mingw, self.deps, self.build_tools, self.android_jar):
            if not path.exists():
                raise SystemExit(f"missing toolchain: {path} (see tools/wine_android --help)")
