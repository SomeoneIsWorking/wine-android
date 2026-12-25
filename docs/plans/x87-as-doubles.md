---
id: "0025"
title: "x87 values kept as doubles in FEX"
status: in-progress
created: 2026-12-25
---

# x87 values kept as doubles in FEX

The compatibility layer is to cost as little as it can for every game (the user, 2026-12-25). On Arm's own cores
x86's memory order is free (issue 0014), and x87 is the largest cost FEX adds: every value is an 80-bit pair and every
operation a call into the dispatcher. `bench/x87` on the tablet: 26.7 ns for load, multiply, add and store of a float,
0.9 ns with reduced precision, which is the unchecked ceiling and is wrong for some games. The results here stay bit for bit
those of an x87.

## Design

Inside a block an x87 value is one FPR holding a float or a double that equals it. A value the host's format cannot hold
is a *tag*: a NaN whose low bits name one of 16 slots of the thread's state, where the 80-bit value is without its sign; the tag's sign bit is
the value's, so `fchs` and `fabs` need no check. A value just read from a guest float or double is as memory had it: it can
be denormal or a real NaN, and the pass knows which kind each value is. No block needs an exit in its middle and no
host float crosses a block. The formats are in `Interface/Core/X87Values.h`, the inline code in `JIT/X87Ops.cpp`, the
out-of-line code in `Dispatcher/X87Handlers.cpp`.

- The control word's precision when a block is translated chooses the block's format: floats at 24 bits, doubles at 53, today's
  80-bit arithmetic at 64. It is a hint, kept correct by a mask (`X87Modes`) computed once per block and again after
  `fldcw`, `ldmxcsr` or a call out of the block: the exponent bits a result may have, or none when precision, x87 rounding or
  the host's rounding is not what the code assumes. The host's is read from FPCR, since native ARM64EC code can change it.
- An operation is the host's, then `fmov`, `lsr`, `add`, `and` with the mask, `cbz`; NZCV has the guest's flags and is left alone. An
  exponent of 2^-768 (double) or 2^-95 (float) and more passes. That is far above the denormals, so an operand that FPCR.FZ
  or FIZ read as zero cannot have changed a result that passes; only a sum in double of a float's denormal
  can, and there `X87MayFlush` is checked. Zeros, tags, infinities and NaNs fail by themselves.
- 24 bits with a double operand: the operation in double, then rounded to float. That is wrong only when the double is exactly half
  way between two floats, which goes out of line.
- The out-of-line code first repeats the operation in doubles with the modes there are now, which answers exact zeros and a precision
  the block was not translated for. In a block of floats that runs at 53 bits, the slot has the double and the tag says so.
  The rest widens both operands and calls the 80-bit routine there was before.
- Slots are allocated by what is on the stack, eight values at most, so a block cannot run out of them.
- Loads of 16 and 32-bit integers are host conversions. Stores, compares and conversions to integers are host operations at every
  precision, also at 64 bits when the operand came from a float or a double.
- `fnstsw` no longer writes the stack back and `fldcw` no longer ends the fast path of a block.
- At a block's end, and before anything that reads the registers from the context (`fxsave`, `fnsave`, MMX, a call out), values
  are widened to 80 bits. A value from the context is narrowed at its first use.

## Where a result differs from before

- The invalid flag: arithmetic whose result nothing uses sets it now, as a processor does; it was dropped with the dead code. That is
  about one program in 180 of `sequences`, and all 572 places in 121 of them have the flag of a Ryzen 5700X.
- `fxsave` can show other bits in registers it marks empty.
- As before: the other exception flags are not kept, and an exception in the middle of a block shows the x87 registers of the
  block's start.

## Results

`tests/x87/sequences.c`, random x87 programs of 12 runs each over all precisions, roundings, MXCSR modes and special
values, on FEX for Linux under qemu, with and without AFP, and with blocks of 1, 3, 5 and 12 instructions: the same
values, status words but for the invalid flag, and registers saved by `fnsave` and `fxsave` in every one of 420000
programs, and in 20000 more on each of the A720 and the HiSilicon cores. `tests/x87/x87.c` gives the same in its 24960
blocks of 12000 cases, translated first at 24, 53 and 64 bits. FEX's own x87 and MMX tests pass in three block modes
(1569 runs).

`bench/x87`, ns per instruction, best of three runs before / after:

| | A720 | HiSilicon 0xd02 | HiSilicon 0xd42 |
|---|---|---|---|
| 24 bits: add/sub | 12.31 / 2.26 | 13.82 / 2.45 | 17.73 / 3.22 |
| 24 bits: mul | 9.71 / 2.59 | 10.86 / 2.81 | 14.22 / 3.68 |
| 24 bits: div | 17.29 / 4.97 | 17.67 / 4.38 | 22.90 / 5.68 |
| 24 bits: compare | 4.93 / 2.41 | 4.43 / 2.74 | 5.86 / 3.56 |
| 24 bits: store f32 | 2.75 / 0.84 | 3.25 / 0.54 | 4.15 / 0.82 |
| 24 bits: store i32 | 3.91 / 1.00 | 3.62 / 1.03 | 4.84 / 1.35 |
| 24 bits: load, mul, add, store f32 | 26.88 / 1.80 | 26.54 / 1.68 | 35.89 / 2.22 |
| 53 bits: add/sub | 12.26 / 2.25 | 13.83 / 2.46 | 17.73 / 3.20 |
| 53 bits: mul | 11.23 / 2.62 | 10.88 / 2.81 | 14.21 / 3.66 |
| 53 bits: div | 19.84 / 6.54 | 17.70 / 5.60 | 22.95 / 7.23 |
| 53 bits: compare | 5.00 / 2.40 | 4.45 / 2.75 | 5.88 / 3.56 |
| 53 bits: store f32 | 2.75 / 1.17 | 3.28 / 1.04 | 4.15 / 1.43 |
| 53 bits: store i32 | 4.00 / 1.00 | 3.65 / 1.04 | 4.84 / 1.34 |
| 53 bits: load, mul, add, store f32 | 30.10 / 2.78 | 26.57 / 2.23 | 35.89 / 3.30 |
| 64 bits: mul | 56.48 / 56.87 | 22.89 / 23.07 | 29.93 / 29.93 |
| 64 bits: load, mul, add, store f32 | 130.02 / 132.62 | 60.59 / 60.41 | 88.41 / 80.48 |
| 24 in code of 53 bits: add/sub | 12.23 / 6.21 | 13.83 / 6.18 | 17.73 / 8.73 |
| 24 in code of 53 bits: mul | 9.76 / 6.72 | 10.89 / 6.57 | 14.22 / 9.22 |
| 24 in code of 53 bits: div | 16.91 / 10.18 | 17.70 / 9.78 | 22.95 / 13.97 |
| 24 in code of 53 bits: load, mul, add, store f32 | 26.81 / 13.97 | 26.56 / 16.92 | 35.90 / 21.81 |
| 53 in code of 24 bits: add/sub | 13.23 / 6.77 | 13.84 / 6.54 | 17.72 / 9.15 |
| 53 in code of 24 bits: mul | 10.35 / 14.84 | 10.89 / 16.75 | 14.21 / 21.56 |
| 53 in code of 24 bits: div | 17.01 / 18.68 | 17.70 / 19.65 | 22.94 / 25.28 |
| 53 in code of 24 bits: load, mul, add, store f32 | 26.83 / 20.38 | 26.56 / 18.59 | 35.90 / 28.56 |

Slow still: 64-bit precision (unchanged), results that are inexact beyond the block's format, sines and the like, and
code translated at one precision and run at another: still faster than before on these cores except chains of
multiplications and divisions at 53 bits in code of 24, and slower than before on the phone's A520 (one noisy run, 43
to 64 ns an addition). Code that ran before Direct3D set 24 bits is such code. Translating a block again when that
happens would end it.

## Phases

1. Done: the IR ops, the pass and the JIT for both FEX builds, no setting.
2. Done: `tests/x87` with sequences.
3. Done: `bench/x87` on the A720 and the HiSilicon cores.
4. Zuma's Hi-Res load on the MatePad: done on 2026-12-25, below. Left: Snakebird, and one x86-64 program.
5. If block ends dominate, values carried across a block's own back edge. In `bench/x87` a value that crosses a block's end costs
   about as much as ten operations.

## Zuma's Hi-Res load, 2026-12-25

On the MatePad inside openSU, 11.22-3's FEX against this one, nothing else changed, in the order old, new, old. The thread
that decodes the images, processor seconds from its start to its end:

| | old | new | old |
|---|---|---|---|
| decoding thread | 66.0 | 63.5 | 65.0 |

So the load is 3 % shorter, not the 18 s expected from the reduced-precision figure of 2026-12-22. That figure was taken when
the same load needed 87 s; the thread needs 66 now with the same FEX, and x87 is a small part of what is left. Where the
new code spends it, 3000 stops of the thread 3 to 6 ms apart: 94 % translated code, 5.6 % the dispatcher with its x87
handlers, FEX, Wine and libc under 1 %. The hottest translated code is the 16-bit wavelet pass and holds no x87 instruction; the samples
sit on `stlurh` and the ordered load after it (`docs/issues/zuma-lag.md`).

That also settles the block translated at another precision here: its handlers can hold at most those 5.6 %.
