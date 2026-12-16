"""A Wine prefix of this machine's Wine, optionally with its windows in a named virtual desktop."""

from __future__ import annotations

import subprocess
from pathlib import Path


def ensure(prefix: Path, env: dict[str, str], desktop: tuple[str, str] | None) -> None:
    """Initialises `prefix` once, with explorer's virtual desktop `desktop` (name, WIDTHxHEIGHT) if given."""
    if (prefix / "system.reg").exists():
        return
    prefix.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["wine", "wineboot", "--init"], env=env, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if desktop is None:
        return
    name, size = desktop
    for key, value, data in ((r"HKCU\Software\Wine\Explorer", "Desktop", name),
                             (r"HKCU\Software\Wine\Explorer\Desktops", name, size)):
        subprocess.run(["wine", "reg", "add", key, "/v", value, "/d", data, "/f"], env=env, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
