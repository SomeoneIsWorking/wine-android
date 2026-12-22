---
id: "0019"
title: 'x87 results on special values and status flags differ from a processor'
status: open
created: 2026-12-22
---

# x87 results on special values and status flags differ from a processor

`tests/x87` on the MatePad under FEX (fork `51fd25d3f`) against the same program on a Ryzen 5700X, 3120 blocks of
an operation, a class of operands and a control word, 2000 cases each, compared with `x87-compare`:

- Values: 240 blocks differ, 20 operations at all 12 control words, all in the class `special`, which mixes
  NaNs, infinities, denormals, pseudo-denormals, unnormals and pseudo-NaNs. Every other class agrees.
- Invalid-operation flag: 408 blocks differ: `special`, loads of floats and doubles made of random bits, and
  16-bit integer stores in the class `ties`.
- Status word as a whole: 2292 blocks differ. FEX keeps only the invalid flag of the exceptions; a
  processor also reports inexact, underflow, overflow, denormal and the rounding direction in C1.

No program is known to suffer. Left: split the `special` blocks by kind of operand (`x87.exe OUT OP CLASS CW` prints
every case) and look at the 16-bit stores.
