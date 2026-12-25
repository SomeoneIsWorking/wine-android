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

Every x87 value inside a block is one FPR holding a double. A value a double cannot hold is a *tag*: a NaN with a payload
no x86 value can have, naming a slot of the thread's state where the 80-bit value is. So no value needs a kind known
ahead, no block needs an exit in its middle and no value crosses a block.

- An operation is one IR op: the host's double operation, then a check of the result's exponent. Zero, denormal,
  infinity and NaN go to an out-of-line path; a tag operand gives a NaN and lands there by itself. The check leaves NZCV
  alone, since guest flags live there: `fmov`, `lsr #52`, `add #1`, `and #0x7fe`, `cbz`.
- The out-of-line path first accepts a zero that is exact (add and subtract, or an operand that is zero), then widens
  both operands (a tag from its slot), calls the 80-bit routine there is today and narrows its result: a double when that is exact, else
  the operation's own slot and its tag.
- Slots are numbered by the pass, one per operation of a block that can need one. A block with more operations than slots keeps
  today's form for the rest.
- Precision and rounding. The control word at translation time is a hint for which form to emit, never an assumption: the code
  checks it once per block, and again after anything in the block that writes it. When the check fails, or the host's rounding (which carries
  MXCSR's) is not to nearest, every operation of the block takes the out-of-line path. At 53 bits the double
  operation is the answer. At 24 bits the double result is rounded to a float's significand, which is
  right for add, subtract, multiply, divide and square root when both operands have 24 bits (known from where they came
  from: a float, a 16-bit integer, a 24-bit result), and the range checked is a float's. Other operands and 64 bits take today's routines.
- Loads of floats, doubles and 32-bit integers are host conversions; a signalling NaN or denormal operand goes
  out of line where x87 would raise a flag or the conversion would not be exact. Stores to float and double, compares, `fchs`, `fabs`, `fxch` work on doubles, with the tag
  checked. The status word's flags stay what they are today.
- At a block's end values are widened to the context, and a value taken from the context is narrowed at its first use.

## Phases

1. The IR ops, the pass and the JIT for both FEX builds (wow64 and arm64ec), behind nothing: no setting.
2. `tests/x87` with sequences of operations across every precision, rounding, special value, tag and block boundary,
   equal to a real x87 bit for bit where today's build is.
3. `bench/x87` on the A720 and the HiSilicon cores, before and after.
4. Zuma's Hi-Res load and Snakebird on a device, before and after; one x86-64 program starts.
5. If block ends dominate, values carried across a block's own back edge.
