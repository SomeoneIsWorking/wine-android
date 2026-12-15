"""Release downloads the stage needs, pinned by SHA-256, kept in env-assets/."""

from __future__ import annotations

import hashlib
import tarfile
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
        with tarfile.open(archive) as tar:
            tar.extractall(unpacked, filter="data")
        return unpacked


DXVK_1_10_3 = Download(
    "dxvk-1.10.3",
    "https://github.com/doitsujin/dxvk/releases/download/v1.10.3/dxvk-1.10.3.tar.gz",
    "8d1a3c912761b450c879f98478ae64f6f6639e40ce6848170a0f6b8596fd53c6",
)

# The version and architecture Wine's appwiz.cpl asks for, as a shared install.
WINE_MONO = Download(
    "wine-mono-11.3.0",
    "https://github.com/wine-mono/wine-mono/releases/download/wine-mono-11.3.0/"
    "wine-mono-11.3.0-arm64.tar.xz",
    "227cbeef943c71d9bbcbd9d00ea026decbc4ecfb758346f13d2a34a7fd8ecfcf",
)
