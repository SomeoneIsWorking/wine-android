"""The DXVK fork as Wine PE DLLs (x86, x64 and ARM64EC), built with llvm-mingw from the pinned commit.

The fork's working tree belongs to whoever is changing it, so the build reads a snapshot of the
fork's checked-out commit and its submodules, never uncommitted edits.
"""

from __future__ import annotations

import shutil
import subprocess
from pathlib import Path

from .config import BUILD, DXVK_SRC, Toolchains
from .process import output, run

BUILD_DIR = BUILD / "dxvk-pe"
SOURCE = BUILD_DIR / "src"
INSTALL = BUILD_DIR / "install"

# Meson cpu family and llvm-mingw triple for each Windows architecture, by install folder.
# ARM64EC DLLs load into x64 games and run natively beside the FEX-translated game code.
ARCHES = {
    "x64": ("x86_64", "x86_64-w64-mingw32"),
    "x32": ("x86", "i686-w64-mingw32"),
    "arm64ec": ("aarch64", "arm64ec-w64-mingw32"),
}



def revision() -> str:
    return output(["git", "-C", DXVK_SRC, "rev-parse", "HEAD"]).strip()


def _snapshot() -> None:
    rev = revision()
    stamp = SOURCE / ".revision"
    if stamp.exists() and stamp.read_text() == rev:
        return
    if SOURCE.exists():
        shutil.rmtree(SOURCE)
    SOURCE.mkdir(parents=True)
    submodules = output(
        ["git", "-C", DXVK_SRC, "submodule", "foreach", "--quiet", "--recursive",
         "echo $displaypath"]
    ).split()
    for path in ["", *submodules]:
        dest = SOURCE / path
        dest.mkdir(parents=True, exist_ok=True)
        archive = subprocess.run(
            ["git", "-C", DXVK_SRC / path, "archive", "HEAD"], check=True, capture_output=True
        ).stdout
        subprocess.run(["tar", "-x", "-C", dest], input=archive, check=True)
    stamp.write_text(rev)


def _cross_file(cpu_family: str, triple: str, path: Path) -> None:
    path.write_text(
        "[binaries]\n"
        f"c = '{triple}-clang'\n"
        f"cpp = '{triple}-clang++'\n"
        f"ar = '{triple}-ar'\n"
        f"strip = '{triple}-strip'\n"
        f"windres = '{triple}-windres'\n"
        "\n[properties]\nneeds_exe_wrapper = true\n"
        "\n[host_machine]\n"
        "system = 'windows'\n"
        f"cpu_family = '{cpu_family}'\n"
        f"cpu = '{cpu_family}'\n"
        "endian = 'little'\n"
    )


def build(tc: Toolchains) -> None:
    _snapshot()
    env = {"PATH": tc.path_with_mingw()}
    for folder, (cpu_family, triple) in ARCHES.items():
        build_dir = BUILD_DIR / f"build-{folder}"
        cross = BUILD_DIR / f"cross-{folder}.txt"
        _cross_file(cpu_family, triple, cross)
        if not (build_dir / "build.ninja").exists():
            run(
                [
                    "meson", "setup", build_dir, SOURCE,
                    "--cross-file", cross,
                    "--buildtype", "release",
                    "--prefix", INSTALL,
                    "--bindir", folder,
                    "--libdir", folder,
                    "--strip",
                    "-Db_ndebug=if-release",
                ],
                env=env,
            )
        run(["ninja", "-C", build_dir, "-j", str(tc.jobs), "install"], env=env)
    (INSTALL / "revision").write_text((SOURCE / ".revision").read_text() + "\n")
