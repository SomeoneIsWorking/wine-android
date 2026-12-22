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

`stlur` forbids all of them. The sequence would be right only with a `dmb ishld` after an unordered load
that no ordered store has followed, across blocks too, and a `dmb ish` before each `casal`. No FEX change
is built on it.
