"""Compares two outputs of tests/x87: real hardware's and an emulator's, or two emulators'."""

from __future__ import annotations

from collections import Counter, defaultdict
from pathlib import Path

MODES = 60  # control words times MXCSR values


def _table(title: str, found: dict[tuple[str, str], list[str]]) -> list[str]:
    lines = [f"{title}: {sum(map(len, found.values()))} blocks differ"]
    for (op, operands), words in found.items():
        where = "every mode" if len(words) == MODES else f"{len(words)} modes, first {words[0]}"
        lines.append(f"  {op} {operands}: {where}")
    return lines


def _compare_programs(rows: list[list[list[str]]]) -> bool:
    values: list[str] = []
    flags: list[str] = []
    for (program, value, flag), theirs in zip(*rows, strict=True):
        if program != theirs[0]:
            raise ValueError(f"the files begin at different programs: {program} and {theirs[0]}")
        if value != theirs[1]:
            values.append(program)
        if flag != theirs[2]:
            flags.append(program)
    print(f"{len(rows[0])} programs")
    for title, programs in (("values", values), ("exception flags", flags)):
        print(f"{title}: {len(programs)} programs differ {' '.join(programs[:20])}")
    return not values and not flags


def compare(reference: Path, other: Path) -> bool:
    """Prints the operation, operand class and mode (control word/MXCSR) of each block that differs, or each program of
    tests/x87/sequences.c; True if none does."""
    values: dict[tuple[str, str], list[str]] = defaultdict(list)
    invalid: dict[tuple[str, str], list[str]] = defaultdict(list)
    status: dict[tuple[str, str], list[str]] = defaultdict(list)
    classes: Counter[str] = Counter()
    rows = [[line.split() for line in path.read_text().splitlines()] for path in (reference, other)]
    if len(rows[0][0]) == 3:
        return _compare_programs(rows)
    for (op, operands, control, sse, value, flag, whole), theirs in zip(*rows, strict=True):
        word = f"{control}/{sse}"
        if [op, operands, control, sse] != theirs[:4]:
            raise ValueError(f"the files were written by different versions of tests/x87: {op} {operands}")
        if value != theirs[4]:
            values[op, operands].append(word)
            classes[operands] += 1
        if flag != theirs[5]:
            invalid[op, operands].append(word)
        if whole != theirs[6]:
            status[op, operands].append(word)
    print("\n".join([f"{len(rows[0])} blocks", *_table("values", values),
                     *_table("invalid-operation flag", invalid),
                     *_table("status word", status),
                     f"operand classes with other values: {', '.join(classes) or 'none'}"]))
    return not values and not invalid and not status
