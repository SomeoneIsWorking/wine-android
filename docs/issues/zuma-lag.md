---
id: "0014"
title: 'Zuma''s Revenge is laggy on the tablet'
status: investigating
created: 2026-12-16
---

# Zuma's Revenge is laggy on the tablet

Reported by the user on 2026-12-16, looking at the MatePad (BKY-W09): Zuma's Revenge runs, but
lags. After the scaling fix the user narrowed it: the frame rate is poor while the game loads,
which does not happen on a Windows PC.

Measured in play on the map screen with `sample` (`scratch/sample/zuma-lag-182519`, 10 s):

- the game's main thread uses 97% of a core and is running in user space in about 99% of 200
  state samples;
- `wined3d_cs` uses 30% and mostly waits in a futex;
- SurfaceFlinger counted 418 frames, averaging 42 fps, with no drops at 60 Hz.

The front-buffer path does not present too often. The cost is the game thread's x86 work under
FEX, including the 32-bit ddraw and wined3d it calls. Loading has not been measured yet; the plan is
one run that samples during the loading screen: frame pacing, CPU per thread, FEX's translation
time against execution, and file I/O wait.

## Loading on DXVK, 2026-12-16

On the MatePad with DXVK's ddraw (`scratch/sample/dxvk-load-201429`, 45 s from 12 s after
launch), SurfaceFlinger saw 83 frames, most of them 550 ms apart. The game's main thread used 66 %
of a core. dsound's two mixer threads used 2.7 % and 2.5 %, DXVK's threads under 1 % each, and the
other game threads under 2 %. The game reports `Resource Loading Time: 42279` ms. The main thread is
the owner; the sample does not split FEX's JIT from execution, and I/O wait was not measured.

The user, 2026-12-16 (Fedora, relayed): loading should get faster for every game, not just Zuma.
The fix goes to whatever owns the cost (FEX, Wine or the Android layer), never into a per-game
path. The main thread's time is to be split into FEX compiling, running translated code, syscalls
and I/O wait (file reads through Wine's NT layer on Android storage) and Wine-side work, counted in
load-independent units where possible. The fix is proven before and after against run-to-run spread
on Zuma and one other game or benchmark. If the proper fix is too big, it is reported with its size
instead of a stopgap.

## Main thread split, 2026-12-16

Main thread only, in the game's software mode. In 3-D mode another thread does the loading, so these
shares do not carry over; "The loading thread" below replaces them.

`profile popcapgame1.exe` on the MatePad, DXVK fork 6d71a46f, game in its software path (`Is3D` 0),
main thread only, 1 ms samples over the first 50 s:

| owner | ff16 run | dpi run |
|---|---|---|
| translated x86 code | 94.0 % | 94.8 % |
| FEX (JIT compile, dispatch, x87 softfloat) | 3.9 % | 3.3 % |
| kernel | 1.7 % | 1.5 % |
| Wine Unix and PE, native libraries | 0.4 % | 0.4 % |

The JIT compile is about a third of FEX's share (register allocation, decode, emit): about 1 % of
the main thread. File reads are 160 KB and 5000 syscalls over the load; I/O wait is not a cost. The
main thread sleeps in Wine's `NtDelayExecution` (`select`) for 18 % of the window, which is the
game's own `Sleep`. The process uses 220e9 user instructions in the window. On Fedora the same
load runs 61 % in `popcapgame1.exe` and 18 % in `j2k-codec.dll` (JPEG 2000 decoding), so the cost
is the game's own image decoding running as translated code.

`Resource Loading Time` was 43504 and 43532 ms in the two runs. One diagnostic run with
`FEX_TSOENABLED=0` read 30653 ms (instructions 238e9, about the same work): about 30 % of the load
is FEX's x86 memory-order emulation (TSO) on loads and stores. TSO off is not a fix, since it is
unsafe for multithreaded guests.

Next: the owner is FEX's TSO emulation of plain loads and stores on single-thread-owned memory.
Candidates are FEX's existing TSO options measured one at a time (`TSOAutoMigration`,
`MemcpySetTSO`, `VectorTSO`, `HalfBarrierTSO` against the device's LRCPC2), then a codegen change in
the FEX fork if none fits; each proven on Zuma and Snakebird twice per side against the spread.
The FEX fork change is likely days, not hours.

## Play in 3-D mode, 2026-12-22

With 3-D on (issue 0015) level 1 holds 60 fps at 2800x1840, against 42 fps on the map under wined3d.
Loading is what is left: `Resource Loading Time` 42663 ms.

Hi-Res on the MatePad loads in 110146 ms (one run, 2026-12-22, `scratch/hires-tablet`), against 42663
without it. Loading work is measured in both modes from here on.

None of FEX's TSO options makes this cheaper. In FEX-2611.1 `VectorTSOEnabled` and
`MemcpySetTSOEnabled` are off by default and only add ordering; `HalfBarrierTSOEnabled` is on by
default, and off makes unaligned accesses unordered; `TSOAutoMigration` does not exist. What can be
measured without a code change is `HOSTFEATURES=disablelrcpc2`, which swaps `ldapur`/`stlur` for
`ldapr`/`stlr`: FEX already does that for Arm cores whose `ldapur` is as slow as a full acquire, and
HiSilicon's cores (implementer 0x48, parts 0xd02 and 0xd42 on this tablet) are not in its list.

## Wider than the barrier, 2026-12-22

The user, on 2026-12-22 (relayed), doubts FEX as it is used here and expects a better way to load games
to exist. The loading work therefore covers more than a cheaper memory barrier, still with a general
fix and no per-game path. TSO off bounds what ordering can win at about 30 %.

### What ordering costs, instruction by instruction

`bench/memory-order` on the MatePad, ns per access for five loads and three stores mixed:

| core | plain | `ldapur`/`stlur` (FEX's) | `ldapr`/`stlr` |
|---|---|---|---|
| A510 (cpu 0) | 1.24 | 3.36 | 3.28 |
| HiSilicon (cpu 4) | 0.72 | 3.47 | 3.45 |
| HiSilicon (cpu 7) | 0.55 | 2.67 | 2.67 |

On the HiSilicon cores an ordered load alone costs the same as a plain one; the stores are the cost, about
5.7 ns each in the mix. `ldapur` and `ldapr` are equal, so `HOSTFEATURES=disablelrcpc2` has nothing to
win; one run with it loaded in 41830 ms, inside the default's 40585 to 43532.

`dmb ishst` with a plain store in place of `stlur` keeps store-store order only. Arm's own model
(`aarch64.cat` in herd7, `tests/memory-order`) says with it:

- forbidden, as on x86: message passing, 2+2W, S, WRC and IRIW, load buffering when the loads are
  `ldapr`, and store buffering across a locked exchange;
- allowed, which x86 forbids: load buffering when the load before the store is unordered, as FEX's vector
  loads are by default; and store buffering across a `lock cmpxchg` that fails, since a failed `casal`
  has no store part to order the earlier store.

Dead end: `stlur` forbids all of them. The sequence would be right only with a `dmb ishld` after an unordered load
that no ordered store has followed, across blocks too, and a `dmb ish` before each `casal`. No FEX change
is built on it.

## The loading thread in Hi-Res, 2026-12-22

`profile` of a Hi-Res start (`scratch/profile/hires-1222-170152`) and FEX's translated code read from the
running process, on the MatePad:

- One game thread decodes the images while the main thread draws the loading screen. Over 8.23 s of
  loading it ran for 8.19 s with 18 context switches: it is limited by one core and never sleeps.
- Its on-CPU samples: 80 % translated code, 17 % FEX, 3 % kernel. Almost all of FEX's part is 80-bit
  softfloat for x87 (`extF80_add`, `extF80_sub`, conversions); saving and restoring registers around
  those calls is most of another 5 %.
- 38 % of its samples in translated code are on an ordered store or the three instructions after it, 9 %
  on or right after an ordered load.

Loading time in Hi-Res, ms, fresh starts, settings through `launch --env`:

| FEX setting | runs |
|---|---|
| default | 104669 (restart in the options), 107537, 107763, 106717 |
| `HOSTFEATURES=disablelrcpc2` | 106929 |
| `TSOENABLED=0` | 68714, 68461 |
| `X87REDUCEDPRECISION=1` | 69494, 69719 |
| both of the last two | 28446 |

So of about 107 s, 37 to 38 s are x87 done in software, 38 s are memory ordering, and 28 s are the rest.
Neither switch is a fix: TSO off is unsafe for threads, and reduced precision computes in 64-bit whatever
the game asked for (FEX issue 6130, Assassin's Creed II, is a game it broke). They bound what a correct
change can win. Only Zuma is measured; a second program is still to be.

### The questions asked

1. Leaving ordering out where it is not needed. Accesses through EBP carry 0.1 % of the samples at
   ordered stores in this thread: its frames are ESP-based and already exempt, and the stores that cost go
   to image buffers. Nothing to win here. `VolatileMetadata` (on by default) reads the volatile-access table
   that Microsoft's linker can put in a PE file's load configuration, of either width; it does nothing for a
   module without one. `ExtendedVolatileMetadata` turns ordering off for modules named by hand, which is a
   per-game path.
2. Quality of the translated code. The hottest loop is the wavelet step of a JPEG 2000 decoder with 16-bit
   loads and stores. FEX makes 201 ARM instructions of one pass, 52 of them `nop` kept for back-patching,
   with one flag save and no spills. About 110 x86 instructions are behind it, estimated from the
   ARM code. The loop waits at its stores. An optimising second tier would have little to remove; it is a
   compiler project of many thousand lines.
3. The 18 % sleep is the main thread between frames of the loading screen, while the loading thread runs
   without a pause. A finer timer would not shorten the load.
4. Box64. Its default leaves ordering out (`BOX64_DYNAREC_STRONGMEM=0`) and computes x87 in float or double
   (`X87DOUBLE=0`), so its default speed is bought with the same two relaxations with which FEX loads in
   28 s. `wowbox64.dll` builds with llvm-mingw and Wine takes it as the x86 CPU through
   `HKLM\Software\Microsoft\Wow64\x86`. The fair run, with `STRONGMEM=4` and `X87DOUBLE=2`, is below.

### Why ordered stores are slow here

From `bench/memory-order` on the HiSilicon cores (cpu 7, ns per access, mixed): `ldapur` with a plain store
0.55, a plain load with `stlur` 0.94, `ldapur` with `stlur` 2.67. An ordered load is free by itself but waits
for earlier ordered stores to drain, which the architecture does not ask of `ldapr`. A sequence that keeps
x86's order without that pair is what to look for. `ldapur` with `dmb ishst` costs 2.19 and is unsound.

### x87 precision in use, and whether FEX keeps it

- FEX's softfloat follows the control word's precision and rounding. Threads start at 0x27F (53 bits), as
  on Windows. `tests/x87` on the tablet against a Ryzen 5700X: values agree in 2880 of 3120 blocks, and
  the 240 that differ all hold NaNs, infinities, denormals or invalid encodings. The invalid-operation
  flag differs in 408 (`x87-special-values.md`).
- Zuma's Hi-Res load, first 40 s, control word sampled on every thread: the decoding thread (14.2 s of CPU) is at
  0x27F (53 bits) in all 2084 samples and works on floats and doubles alike; the main thread (26.2 s) is at 0x7F
  (24 bits) in 3762 and 0x27F in 1038, nearly all floats. Direct3D 9 sets 24 bits on the thread that creates
  the device, and DXVK does the same. x87 softfloat is 16 % of the first and 18 % of the second.
- Snakebird's main thread is at 0x27F, and at 0x33F (64 bits) in 314 of 2583 samples. Of a run from its start to the menu, x87 softfloat is 7.5 % of the process and 31 %
  of one worker thread.
- So a fast path must take the precision from the control word: neither doubles nor 64 bits throughout
  gives what the game asked for.

A fast path is integer arithmetic on the 64-bit significands, rounded once at the control word's precision, with
softfloat for what is not ordinary. A later step to weigh: at 24 bits with both operands floats, the host's
single-precision operation rounds the same, so translated code could keep such values unboxed.

Landed on 2026-12-22 in FEX's dispatcher (`F80Arithmetic.cpp`). Hi-Res loads in ms, alternating, fresh starts, battery
at 29 to 30 degrees:

| | before | with the routines |
|---|---|---|
| first pair | 108616 | 87181 |
| second pair | 107208 | 86644 |
| the build that landed | | 87579 |

That is 19 to 20 % off. `bench/x87` on the tablet, ns per instruction at 53 bits, each arithmetic result feeding the next:

| | before | with the routines | reduced precision |
|---|---|---|---|
| add, subtract | 20.6 | 13.9 | 1.2 |
| multiply | 15.5 | 10.9 | 1.6 |
| divide | 25.6 | 17.7 | 4.4 |
| compare | 18.3 | 4.4 | 1.3 |
| store as float / double / 32-bit integer | 10.0 / 9.6 / 9.0 | 3.3 / 3.3 / 3.6 | 0.2 / 0.1 / 0.2 |
| load, multiply, add and store a float, for the four | 49.6 | 26.7 | 0.9 |

At 64 bits add, multiply and divide are still softfloat's, within 3 % of before; the rest gains as above.
`tests/x87` gives the same values and status words before and after, in 24960 blocks of 12000 cases, for x86 and for
x86-64. Snakebird starts, and its first level plays. What a value costs to pass between vector and integer registers
stays; "x87 values kept as doubles" below looks at leaving that out.

### x87 values kept as doubles: a study, nothing built

Today every x87 value in translated code is an 80-bit pair in a vector register, and each operation is a call into the
dispatcher that takes it apart and puts it together. Kept as a double, an operation is one host instruction and its
checks.

What it could give. Reduced precision is this without any check, so it is the ceiling: 0.9 ns against 26.7 for load,
multiply, add and store, and a Hi-Res load of 69.5 s against 87. At most 17 to 18 s of the 87, then, and less once
the checks below are paid for. No bench of a checked version exists.

When a double is right, bit for bit:

- The value is one: loaded from a float, a double, or a 16- or 32-bit integer, or the result of such an operation. A
  64-bit integer or an 80-bit load is not, and stays boxed.
- Precision is 53 bits and both roundings, x87's and the host's (which carries SSE's), are to nearest. At 24 bits
  the result also has to be rounded to a float's significand, which is right without a second error only while the
  operands have 24 bits; Zuma's main thread is there.
- The result is a normal double or an exact zero. x87 keeps a wider exponent, so overflow and anything near or below the
  smallest normal double must be caught, before the value is stored or used.
- No NaN or infinity goes in or comes out.

What it takes:

1. The control word known when code is translated. FEX compiles without it today. Either blocks are compiled per
   precision and rounding, as a part of the block's key with a check at `fldcw`, or the block tests it on entry and has two
   bodies.
2. A kind for each stack slot, boxed or double, in `x87StackOptimizationPass.cpp`. The pass already carries a slot's
   source and size for plain copies, and already emits the double operations for reduced precision; that mode is
   chosen for the whole process and would become a choice per value.
3. A way out in the middle of a block. When a check fails, the slots are boxed, the context is made whole and the
   operation is done again by the dispatcher's routine, with the rest of the block in boxed form. FEX has no such exit
   for one operation. This is the hard part: every value live at the check has to be known to the exit.
4. Boxing at block ends. The pass starts anew in each block and writes the stack to the context, so a loop that keeps
   values on the x87 stack boxes them on every turn, at about what an operation costs today. Whether the
   decoder's loops do is not known.

Size: the pass, the register allocator's view of the exits, the block key and the tests, much more than the dispatcher's
routines, and every update of the fork from FEX would have to carry it. `tests/x87` needs sequences of operations
added, since a wrong exit shows only between operations.

First step if it is taken up: count, in the decoder's translated blocks, how many x87 operations have both operands from
floats or doubles in the same block, and how many blocks box at their end. If few qualify, it ends there.

### Ordering is free on Arm's own cores, 2026-12-25

`bench/memory-order` on the HONOR 600 (Cortex-A720 and A520), ns per access, mixed:

| core | plain | `ldapur`/`stlur` (FEX's) |
|---|---|---|
| A720 (cpu 7) | 0.41 | 0.41 |
| A720 (cpu 4) | 0.47 | 0.50 |
| A520 (cpu 0) | 1.31 | 3.25 |

`misses.cpp` on cpu 7: the wavelet patterns in 64 MB are 1.47 plain against 1.69 ordered by rows, and 21.9 against 22.4
by columns. The third of a load that ordering takes on the MatePad belongs to HiSilicon's cores, so on such a phone x87
is the largest cost left in FEX.

### Other ordered sequences on these cores

`bench/memory-order`, mixed, ns per access on cpu 7 / 4 / 0: `ldapur` with `stlur` 2.68 / 3.47 / 3.40, with
`swpl` 3.65 / 4.91 / 4.20, with `stllr` 2.67 / 3.46 / 3.39; a plain load whose result the next address depends
on, with `stlur`, 1.81 / 2.01 / 3.48. Only the last is faster, on the big and middle cores.

### Ordering loads by an address dependency: sound, but a dead end

Each guest load is a plain `ldr` whose address includes `eor c, r, r` of the previous load's result; `c` is one
fixed register, the chain. Every ordered store stays `stlr`/`stlur`. The tests and verdicts are in
`tests/memory-order/address-dependency` (29 of one size, 31 of mixed sizes), run in herd7's web build with its
`aarch64.cat`.

It keeps the x86 order: message passing, load buffering, S, 2+2W, WRC, ISA2, IRIW, and store buffering across
`mfence`, a locked exchange and a failed `lock cmpxchg` are all forbidden. The same tests without the chain are
allowed, so the chain is what forbids them. With bytes against halfwords, a load over a smaller own store included, all
ten cases give the verdict `ldapr` gives today; two of the ten are allowed by both.

What the JIT would have to do, each rule with the test that breaks without it:

| place | rule | without it |
|---|---|---|
| after every load | take the chain at once, before the guest can overwrite the result | `MP+rel+po` |
| load of the thread's own store | on the chain like any other | `MP+rel+rfi-fwd` |
| next block, branch, dispatcher | the chain register stays live; a branch orders nothing | `MP+branch+unchained` |
| leaving the JIT (host helper, syscall, ARM64EC call) | `dmb ishld`, or a chained `ldapr` as the last load; an `ldapr` after the exit is too late | `MP+rel+next-acquire` |
| signal or exception handler | `dmb ishld` on entry and on return | `MP+handler-entry`, `MP+handler-return` |
| vector and other unordered loads and stores | addressed through the chain, as `ldapr` orders them behind it today; they still do not feed it | `LB+vector-store+unchained`, `MP+rel+vector-first` |
| `lock cmpxchg` | its address through the chain, since a failed one has no store part | `MP+rel+casal-fail` |

An unordered load followed by an ordered one stays unordered, as today (`MP+rel+vector-first-today`).

#### Measured, 2026-12-22

The hottest loop of the decoder is one wavelet pass, 38 % of the thread's samples in translated code. It was
replayed outside Wine from the code FEX made of it, on the MatePad, changing only its ordered loads and stores.
Median ns per pass, rows walking through 64 MB; with everything in L1 the figures are within 1 %:

| core | no ordering | `ldapur`/`stlur` (FEX's) | chain/`stlur` | gain | plain `ldr`/`stlur`, unsound | `ldapur`/plain store, unsound |
|---|---|---|---|---|---|---|
| big (cpu 7) | 16.5 | 158.6 | 155.5 | 2 % | 133.5 | 20.6 |
| middle (cpu 4) | 20.8 | 204.9 | 195.5 | 5 % | 171.8 | 24.7 |
| A510 (cpu 0) | 98.9 | 252.5 | 222.0 | 12 % | 209.1 | 122.5 |

The decoder thread ran on the big cores for 56 % of its samples and on the middle ones for the rest, never on an
A510. So its gain is 2 to 5 %, under the 10 % asked for, and no JIT design follows.

The column with plain loads is the limit of any scheme that changes the loads only: 16 % on the big and middle cores.
The loop reads back what it has just stored, and the cost is in `stlur`. Only a cheaper ordered store could
win the 38 s, and none of `stlr`, `stllr`, `swpl` or a barrier is one.

`bench/memory-order/misses.cpp` has the general cases, ns per element on cpu 7 as none / `ldapr` / chain:

| pattern | 16 KB | 64 MB |
|---|---|---|
| pointer chase | 3.2 / 3.5 / 3.1 | 118.5 / 118.7 / 118.9 |
| streaming read | 0.59 / 0.59 / 2.41 | 0.58 / 0.58 / 2.44 |
| scattered reads | 1.6 / 1.6 / 6.1 | 15.5 / 15.5 / 120.7 |
| wavelet, rows | 1.1 / 7.7 / 7.0 | 1.1 / 8.0 / 7.3 |
| wavelet, columns | 1.1 / 7.8 / 8.7 | 10.4 / 10.5 / 13.7 |

Reads without stores are free with `ldapr` on these cores, and the chain makes them 4 times slower, 8 times when they
miss: it would slow most programs to win a little in this one. The earlier estimate of 15 to 20 s came from
a mix that neither missed the cache nor read back its own stores.

### Box64 in place of FEX, 2026-12-22

One timed Hi-Res load on the MatePad with `wowbox64.dll` (Box64 v0.4.4, built from its source) as the x86 CPU, in a copy of
the prefix with the same Wine, DXVK and game files; the installed prefix kept FEX.

| CPU | settings | Hi-Res load |
|---|---|---|
| FEX, as landed | default | 88.9 s |
| Box64 | `STRONGMEM=4`, `X87DOUBLE=2` | 191.7 s |

These are the settings under which Box64 keeps x86's memory order and the game's x87 precision, as FEX does. It keeps
the order with a barrier at each load and store. Its default settings drop both and were not timed; FEX with
both dropped loaded in 28 s.

Under Box64 the game starts, signs in to Steam, turns Hi-Res on and finishes loading. Play past the loading screen
was not tried. `tests/x87` differs from the Ryzen in 14190 of 24960 blocks against FEX's 2580:

- ordinary operands differ in 3400 of 7800 blocks, FEX in none: Box64 calculates in 64-bit doubles, so 64-bit
  precision is lost, and results rounded up, down or towards zero are wrong in about half the blocks at every precision;
- the test took 254 s, FEX's x86-64 run of it 42 s.

So Box64 is not a better way: at equal guarantees it takes 2.2 times as long and is less exact.

### Ranking

| | change | can win of 107 s | size and risk |
|---|---|---|---|
| 1 | x87 fast paths in FEX (landed) | 21 s won | above |
| - | loads ordered by an address dependency | 2 to 5 % of the decoder's hottest loop, a loss elsewhere | dead end, above |
| - | Box64 as the x86 CPU | nothing: 2.2 times slower with ordering and precision on | rejected, above |
| 4 | plain stores to memory only one thread uses, ordered again when another thread touches it | up to 38 s | a new mechanism across FEX's JIT and memory tracking; high risk |
| 5 | an optimising second tier | little on this load | a compiler project |
| - | EBP accesses, volatile metadata, `disablelrcpc2`, a finer Sleep | nothing | |
