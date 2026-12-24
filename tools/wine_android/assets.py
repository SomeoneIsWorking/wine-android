"""Release downloads the stage and the tools need, pinned by SHA-256, kept in env-assets/."""

from __future__ import annotations

import hashlib
import tarfile
import zipfile
from dataclasses import dataclass
from pathlib import Path

from .config import REPO
from .process import run

ASSETS = REPO / "env-assets"


@dataclass(frozen=True)
class Download:
    name: str
    url: str
    sha256: str

    @property
    def directory(self) -> Path:
        return ASSETS / self.name

    def fetch(self) -> Path:
        """Downloads once, checks the pin and unpacks; returns the unpacked directory."""
        archive = self.directory / Path(self.url).name
        unpacked = self.directory / "unpacked"
        if unpacked.exists():
            return unpacked
        self.directory.mkdir(parents=True, exist_ok=True)
        if not archive.exists():
            run(["curl", "-sSfL", "-o", archive, self.url])
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        if digest != self.sha256:
            archive.unlink()
            raise SystemExit(f"{archive.name}: SHA-256 {digest}, expected {self.sha256}")
        if archive.suffix == ".zip":
            with zipfile.ZipFile(archive) as packed:
                packed.extractall(unpacked)
        else:
            with tarfile.open(archive) as tar:
                tar.extractall(unpacked, filter="data")
        return unpacked


# The version and architecture Wine's appwiz.cpl asks for, as a shared install.
WINE_MONO = Download(
    "wine-mono-11.3.0",
    "https://github.com/wine-mono/wine-mono/releases/download/wine-mono-11.3.0/"
    "wine-mono-11.3.0-arm64.tar.xz",
    "227cbeef943c71d9bbcbd9d00ea026decbc4ecfb758346f13d2a34a7fd8ecfcf",
)

# Reads the traces of timeline.py.
PERFETTO = Download(
    "perfetto-60.0",
    "https://github.com/google/perfetto/releases/download/v60.0/linux-amd64.zip",
    "62c848fba22e66fb870e2832f697ba0a6a7ce91305b2b16454dadf20051d8e10",
)
