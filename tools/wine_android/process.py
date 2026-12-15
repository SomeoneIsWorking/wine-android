"""Runs build commands, echoing each one."""

from __future__ import annotations

import os
import shlex
import subprocess
from collections.abc import Mapping, Sequence
from pathlib import Path


def run(
    cmd: Sequence[str | Path],
    cwd: Path | None = None,
    env: Mapping[str, str] | None = None,
) -> None:
    args = [str(part) for part in cmd]
    print(f"+ {shlex.join(args)}", flush=True)
    merged = dict(os.environ)
    if env:
        merged.update(env)
    subprocess.run(args, cwd=cwd, env=merged, check=True)


def output(cmd: Sequence[str | Path], cwd: Path | None = None) -> str:
    args = [str(part) for part in cmd]
    return subprocess.run(args, cwd=cwd, check=True, capture_output=True, text=True).stdout
