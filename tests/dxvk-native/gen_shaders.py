"""Compile test shaders and write a C++ header of byte arrays. HLSL goes to DXBC with
vkd3d-compiler (mingw build, run through Wine); each entry point is declared by a
`// <profile> <entry>` line. A GLSL stage (.vert, .frag, .comp) goes to SPIR-V with glslang as
`<stem>_<stage>`, plus `<stem>_<stage>_stripped` without debug names (spirv-opt --strip-debug)."""

import argparse
import os
import re
import subprocess
from pathlib import Path

DEFAULT_COMPILER = "/usr/x86_64-w64-mingw32/sys-root/mingw/bin/vkd3d-compiler.exe"
GLSL_STAGES = (".vert", ".frag", ".comp")


def entry_points(source: str) -> list[tuple[str, str]]:
    return re.findall(r"^// ([a-z]s_\d_\d) (\w+)$", source, re.MULTILINE)


def compile_entry(compiler: str, prefix: Path, source: Path, profile: str, entry: str,
                  out: Path) -> bytes:
    env = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG="-all")
    subprocess.run(["wine", compiler, "-x", "hlsl", "-b", "dxbc-tpf", "-p", profile, "-e", entry,
                    "-o", f"Z:{out}", f"Z:{source}"], env=env, check=True)
    return out.read_bytes()


def compile_glsl(source: Path, work: Path) -> dict[str, bytes]:
    name = f"{source.stem}_{source.suffix[1:]}"
    named = work / f"{name}.spv"
    stripped = work / f"{name}_stripped.spv"
    subprocess.run(["glslang", "--quiet", "--target-env", "vulkan1.1", str(source), "-o",
                    str(named)], check=True)
    subprocess.run(["spirv-opt", "--strip-debug", str(named), "-o", str(stripped)], check=True)
    return {name: named.read_bytes(), f"{name}_stripped": stripped.read_bytes()}


def header(arrays: dict[str, bytes], source_names: str) -> str:
    lines = [f"// Generated from {source_names} by gen_shaders.py.", "#pragma once", "",
             "#include <cstdint>", ""]
    for name, data in arrays.items():
        lines.append(f"inline constexpr uint8_t {name}[] = {{")
        for i in range(0, len(data), 16):
            lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 16]) + ",")
        lines.append("};")
        lines.append("")
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("header", type=Path, help="C++ header to write")
    parser.add_argument("sources", type=Path, nargs="+", help="HLSL or GLSL files")
    parser.add_argument("--work", type=Path, required=True,
                        help="scratch directory for the Wine prefix and compiled shaders")
    parser.add_argument("--compiler", default=DEFAULT_COMPILER, help="vkd3d-compiler.exe")
    args = parser.parse_args()

    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    arrays = {}
    for source in args.sources:
        source = source.resolve()
        if source.suffix in GLSL_STAGES:
            arrays.update(compile_glsl(source, work))
            continue
        for profile, entry in entry_points(source.read_text()):
            arrays[entry] = compile_entry(args.compiler, work / "wineprefix", source, profile,
                                          entry, work / f"{entry}.dxbc")
    args.header.write_text(header(arrays, ", ".join(s.name for s in args.sources)))


if __name__ == "__main__":
    main()
