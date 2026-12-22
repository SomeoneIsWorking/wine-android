---
id: "0019"
title: 'x87 results on special values and status flags differ from a processor'
status: open
created: 2026-12-22
---

# x87 results on special values and status flags differ from a processor

`tests/x87` on the MatePad under FEX against the same program on a Ryzen 5700X, compared with `x87-compare`: 24960 blocks
of an operation, a class of operands, a control word and an MXCSR, 12000 cases each. The same with and without the
dispatcher's x87 routines.

- Values: 2580 blocks differ. Operands with a missing leading bit (unnormals, pseudo-infinities, pseudo-NaNs) differ in
  20 operations; denormals only in add and subtract; the class `special` mixes these in. Zeros, infinities, NaNs of any
  payload and every ordinary class agree.
- Invalid-operation flag: 4440 blocks differ: loads of floats and doubles made of random bits in nearly every class,
  compares of NaNs, 16-bit integer stores in the class `ties`, and the operands with a missing leading bit.
- Status word as a whole: 19385 blocks differ. FEX keeps only the invalid flag of the exceptions; a
  processor also reports inexact, underflow, overflow, denormal and the rounding direction in C1.

No program is known to suffer. Left: the cause of each of the four kinds (`x87.exe OUT OP CLASS CW MXCSR` prints every
case). Programs do not make operands with a missing leading bit by arithmetic, so the denormal sums and the flags
come first.
