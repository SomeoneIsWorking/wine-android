"""The engine as a release: the stage without its test prefix, for an app that hosts Wine.

    wine-android-<Wine's version>-<revision>/
        arm64-v8a, share    as in the stage
        dxvk/x64, x32, arm64ec, revision
        LICENSES

-> build/package/<name>.tar.gz and <name>.sha512sum, which openSU looks for in a release of that name. No file is
a hard link, which an app's storage refuses, and none names the home directory it was built under.
"""

from __future__ import annotations

import gzip
import hashlib
import io
import shutil
import tarfile
from pathlib import Path

from .config import BUILD, DXVK_SRC, FEX_SRC, REPO, WINE_SRC, Toolchains
from .process import output
from .stage import DXVK_DIR, STAGE

OUT = BUILD / "package"
# Raised for a release of the same Wine with other changes; back to 1 with a new Wine.
REVISION = 3
SOURCE = "https://github.com/SomeoneIsWorking/wine-android"
LICENCES = {
    "wine-LICENSE": WINE_SRC / "LICENSE",
    "wine-COPYING.LIB": WINE_SRC / "COPYING.LIB",
    "FEX-LICENSE": FEX_SRC / "LICENSE",
    "DXVK-LICENSE": DXVK_SRC / "LICENSE",
}
LIBRARIES = """\
Beside Wine, FEX and DXVK, whose licences are here, this holds unchanged builds of
  FreeType   the FreeType License   https://freetype.org
  GnuTLS     LGPL 2.1 or later      https://gnutls.org
  Nettle     LGPL 3 or GPL 2        https://www.lysator.liu.se/~nisse/nettle
  GMP        LGPL 3 or GPL 2        https://gmplib.org
  Libtasn1   LGPL 2.1 or later      https://www.gnu.org/software/libtasn1
  Wine Mono  its own LICENSE files, in share/wine/mono
Everything was built from the sources and steps in {source}, at commit {commit}.
"""


def name() -> str:
    version = (WINE_SRC / "VERSION").read_text().split()[-1]
    return f"wine-android-{version}-{REVISION}"


def _homeless(held: bytes, home: str) -> bytes:
    """`held` with `home`, which compilers write into what they build, replaced by a path as long."""
    stand_in = "/" + "build".ljust(len(home) - 1, "_")[: len(home) - 1]
    for encoding in ("utf-8", "utf-16-le"):
        held = held.replace(home.encode(encoding), stand_in.encode(encoding))
    return held


def _plain(entry: tarfile.TarInfo) -> tarfile.TarInfo:
    entry.uid = entry.gid = 0
    entry.uname = entry.gname = ""
    return entry


def _add_tree(tar: tarfile.TarFile, tree: Path, under: str) -> None:
    for path in sorted(tree.rglob("*")):
        if path.is_dir() and not path.is_symlink():
            continue
        tar.inodes.clear()  # each file whole, though the stage links them to the build trees
        entry = _plain(tar.gettarinfo(path, f"{under}/{path.relative_to(tree).as_posix()}"))
        if entry.isreg():
            tar.addfile(entry, io.BytesIO(_homeless(path.read_bytes(), str(Path.home()))))
        else:
            tar.addfile(entry)


def build(_: Toolchains) -> None:
    if not (STAGE / "arm64-v8a/bin/wine").is_file():
        raise SystemExit(f"{STAGE} has no Wine; build stage first")
    root = name()
    commit = output(["git", "-C", REPO, "rev-parse", "HEAD"]).strip()
    OUT.mkdir(parents=True, exist_ok=True)
    licences = OUT / "LICENSES"
    licences.mkdir(exist_ok=True)
    for file, source in LICENCES.items():
        shutil.copy2(source, licences / file)
    (licences / "README").write_text(LIBRARIES.format(source=SOURCE, commit=commit))
    archive = OUT / f"{root}.tar.gz"
    with gzip.GzipFile(archive, "wb", compresslevel=9, mtime=0) as packed, tarfile.open(
        fileobj=packed, mode="w", format=tarfile.GNU_FORMAT
    ) as tar:
        for folder in ("arm64-v8a", "share"):
            _add_tree(tar, STAGE / folder, f"{root}/{folder}")
        _add_tree(tar, DXVK_DIR, f"{root}/dxvk")
        _add_tree(tar, licences, f"{root}/LICENSES")
    with archive.open("rb") as packed:
        digest = hashlib.file_digest(packed, "sha512").hexdigest()
    (OUT / f"{root}.sha512sum").write_text(f"{digest}  {archive.name}\n")
    print(f"{archive} ({archive.stat().st_size / 1e6:.0f} MB)\n{digest}")
