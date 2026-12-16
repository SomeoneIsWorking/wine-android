---
id: "0004"
title: "Hades lags on the HONOR 600"
status: open
created: 2026-12-15
---

# Hades lags on the HONOR 600

On 2026-12-16 (HONOR 600, through the coordinator), with the sound now working, the user said Hades
still performs very badly on the phone.

The user, the same day (through the coordinator), after Hades was relaunched several times for
measurements: no more Hades runs. Performance is worked from the data already taken and from
benchmark programs (`bench/d3d11` through the tool's `bench`, or a proper D3D11 benchmark fetched
or built): read, reason, build and measure on the bench. A game is run again only to show a
finished fix, and only when the user asks for it.

On 2026-12-15 the user reported Hades on the HONOR 600 (VKJ-NX9, Snapdragon SM7750, 8 GB,
Android 17) running very laggy; earlier the same day the whole phone looked hung during a run.

Measured on 2026-12-15 in the House of Hades (`scratch/hades/phone-perf`):

- Frames: SurfaceFlinger timestats over 8 s give the activity layer 197 frames, average 32.7 fps.
- CPU per thread (top, 5 s): the game's main thread 79%, `dxvk-cs` 64%, a game worker 63%, six
  workers about 11% each, `dxvk-queue` 15%; no thread is pinned at 100%. DXVK is a PE build, so
  its threads run through FEX like the game. The system as a whole: 300% user, 370% system,
  `kswapd0` 80%.
- Memory: with Hades running, MemAvailable is about 50 MB and 5.3 GB of zram swap is in use. Hades
  has 280 MB resident and 1.85 GB swapped out (`VmSwap`), and takes about 4,000 major and 22,000
  minor page faults a second. After the app stops, MemAvailable is 3.2 GB and swap use drops to
  1.6 GB.

The biggest cost is memory: the run needs more than the 3.2 GB the phone has free, so the game's
working set lives in zram and every thread stalls on decompressing page faults; the kernel's
reclaim takes most of the system CPU. GPU busy could not be read (`kgsl` sysfs is not readable
without root).

Split on 2026-12-15 (`scratch/hades/mem-split`), per process as resident plus swapped:

- Every Wine process (14 in a Hades run) held 45 to 80 MB of private, read-only anonymous
  mappings the size of its PE DLLs: the tool installed Wine's PE DLLs unstripped, and their DWARF
  sections were loaded into each process (user32.dll 9.9 MB, of which 7.5 MB debug).
- `conhost.exe` held a 150 MB allocation: the console window of `C:\winestart.cmd` draws its whole
  screen buffer into a bitmap at the device's font size, and `cmd.exe` stayed alive while the game
  ran.
- Hades itself: about 1.85 GB of anonymous memory and 176 to 210 MB of `kgsl` (GPU) mappings.

Cut: `tools/wine_android/wine.py` installs Wine stripped (`INSTALL_PROGRAM_FLAGS=-s`), and
`winestart.cmd` starts the game with `start ""`, so `cmd` and its console exit. Measured again in
the same scene:

| | before | after |
|---|---|---|
| Hades resident + swapped | 2.11 GB | 1.85 GB |
| Wine helper processes, swapped | about 1.1 GB | about 0.37 GB |
| `conhost` + `cmd` | 335 MB | gone |
| Hades major page faults | 4,000/s | 640/s |
| activity frame rate (timestats, 8 s) | 32.7 fps | 52.9 fps |
| system CPU | 370% | 200% |

MemAvailable while Hades runs is still about 170 MB, so the phone is still at its limit. What is
left is Hades' own 1.85 GB of anonymous memory (the game's heap, FEX's code cache and guest
mappings, and DXVK's host-side allocations, not yet told apart).

Also measured: DXVK runs as an x64 PE through FEX, and its `dxvk-cs` thread takes 42 to 64% of a
core. Wine here is built with ARM64EC (`--enable-archs=arm64ec,aarch64,i386`) and DXVK upstream
already carries ARM64EC guards (`util_bit.h`, `util_hotpatch.h`), so an ARM64EC build of the fork
(llvm-mingw's `arm64ec-w64-mingw32`, as FEX's DLL is built) would run DXVK natively inside the x64
game, with Wine's entry thunks on each call from game code.

ARM64EC DXVK (2026-12-16): `tools/wine_android/dxvk.py` builds the fork for `arm64ec` as well, and
`games.py` gives an x64 game the fork's ARM64EC DLLs; Hades' `C:\Hades\x64\d3d11.dll` matched the
ARM64EC build on the phone and the game drew its main menu with it. Measured at the main menu, not
in the House, so not yet a like-for-like comparison with the table above (`scratch/hades/listen1`,
before the sound fix): `dxvk-cs` 28%, `dxvk-submit` 15%, `dxvk-queue` 12%, the main thread 94%,
468 frames in 8 s (58 fps), 39 major faults a second. With sound playing (`scratch/hades/listen2`)
the menu showed 281 frames in 8 s, the main thread at 98% and DXVK's threads near idle. Still open:
the same measurement in the House.

The menu reading of 281 frames in 8 s was taken seconds after a tap on Play, in the menu's
transition. Profiled again at the menu with sound playing (2026-12-16, `scratch/hades/menuprof1`):
479 frames in 8 s (60 fps, the game's cap). The game's main thread takes 32% of the process's
samples, a third of that in the frame limiter's spin (`NtYieldExecution`: `sched_yield` and
`getrusage`, with `clock_gettime`); `dxvk-cs` 15%, two game workers 13% each, `dxvk-queue` 4%. No
audio work runs on the main thread. The earlier "House" readings were the menu's opening pan over
the House, not gameplay: the phone's Hades has no save. A same-scene comparison waits for the
benchmark set (`docs/plans/benchmarks.md`). `adb shell input tap` is too short for the game, which
reads the mouse button per frame; a held touch (`input swipe x y x y 150`) opens Play.

Measured on 2026-12-16 at the menu, with the fork on upstream master and sound playing:

- Pacing (SurfaceFlinger timestats, all layers, one window): 2014 frames; present-to-present 1691
  at 16 ms, 147 at 8 ms, 119 at 33 ms, 14 missed, and about 30 frames between 150 ms and 1 s. The
  long tail is the stutter; the average frame rate hides it.
- Memory: MemAvailable 88 MB and about 5 GB of zram swap in use while Hades runs, 3.2 GB free after
  it stops.
- CPU (simpleperf, 8 s, `scratch/hades/perf-menu-1120`): Hades' own threads 77% of samples (main
  thread 28%, one worker 21%, six workers about 3% each), `dxvk-cs` 17% (half of it in the Adreno
  driver), `dxvk-queue` 4%, `dxvk-submit` 2%. 63% of all samples fall in code simpleperf cannot
  name (FEX's JIT output and PE code), and call graphs are empty because frame-pointer unwinding
  does not get through it. `syscall` in libc is 13%, half of it on the main thread.
- The D3D11 bench on the phone (`scratch/d3d11-bench/phone-master-*`): p50 5.05 ms, p99 6.68 ms,
  worst 9.1 ms, 196 fps, `dxvk-cs` 98% of a core. DXVK's D3D11 path on the Adreno driver is fast
  and steady, so it is not what makes Hades stutter.

The biggest cost is still memory: Hades' 1.63 GB of anonymous memory (2026-12-15 split: 267 MB
resident, 1.37 GB swapped) against the phone's free memory. FEX's JIT code is at most 128 MB
(`SharedCodeBufferManager.cpp`, `MAX_CODE_SIZE`) and GPU memory is counted apart (176 MB of
`kgsl`), so most of it is the game's own heap and Wine's mappings. Telling those apart needs
`smaps` with Wine's view of the process (its `VirtualQuery` regions) from a Hades run, which waits
for the user.

Split through the D3D11 bench instead (2026-12-16, `scratch/bench-mem`): the bench is a Wine, FEX
and DXVK process on the same driver with no game in it. Mid-run its smaps hold about 105 MB of
anonymous memory (39 MB read-write, 23 MB scudo heap, 22 MB executable FEX code, 21 MB read-only PE
images) and 28 MB of `kgsl`. Taking that as the fixed cost per process, about 1.5 GB of Hades'
1.63 GB is the game's own heap. The game dominates, so the fix is the device's memory budget (zram,
the low-memory killer, background apps), not this code.

Beside the game, the run's other processes cost about 0.4 GB together, resident plus swapped: two
`explorer.exe` (the `/desktop=shell` one 136 MB resident in the bench run, about 98 MB in Hades'
run), two `winedevice.exe` (30 and 37 MB), `services`, `plugplay`, `svchost`, `rpcss` and
`start.exe` (17 to 34 MB each), and the host app's Java process (173 MB resident). The bench is a
console program, so its runs also carry a `conhost.exe` of 266 MB resident that a game launch no
longer has. Bench results on the phone therefore run under more memory pressure than a game.

Per-process overhead cut (2026-12-16). The helpers' anonymous memory was almost all private copies
of Wine's PE DLLs: the Wine fork read every image into anonymous memory on Android, because SELinux
denies execute on a private file mapping once it was written (execmod). Each process paid 15 to 30
MB for its own copy. The fork now maps every section from the file and reads into anonymous memory
only an executable section that relocations or ARM64X fixups write
(`dlls/ntdll/unix/virtual.c`, `exec_section_written`). Tablet, D3D11 bench run, smaps mid-run, no
SELinux denial logged:

| | before | after |
|---|---|---|
| Wine processes, PSS (bench included) | 416 MB | 254 MB |
| helpers, PSS (bench excluded) | 278 MB | 129 MB |
| Wine processes, anonymous | 385 MB | 183 MB |
| a small helper (`rpcss`, `svchost`), anonymous | 17 MB | 3 MB |
| the bench process, anonymous | 124 MB | 95 MB |
| bench p50 | 10.9 ms | 11.0 ms |

What each remaining helper is for, read from Wine: `start.exe /exec` is the parent of a process
started from Unix and holds a job object, so killing it ends the child; `explorer.exe
/desktop=shell` owns the Android desktop (71 MB PSS, the largest); `services.exe` runs the
services below; the two `winedevice.exe` host the drivers (mountmgr for drives, nsiproxy for the
network, winebus for input); `plugplay.exe` sends device notifications; `rpcss.exe` serves COM;
`svchost.exe -k LocalServiceNetworkRestricted` is the Event Log. Each of these is 4 to 10 MB PSS
now. A game needs drives, input, network (fumarole) and COM, and only the Event Log is optional,
at about 4 MB, so none is cut. A second `explorer.exe /desktop` appears only in the run where
wineboot updates the prefix.

On the HONOR 600, one bench run each, smaps mid-run (2026-12-16; before: the console bench on the
old Wine, after: the GUI bench on Wine fork `891441d0d89`):

| | before | after |
|---|---|---|
| Wine processes, PSS | 640 MB | 279 MB |
| `conhost.exe`, PSS | 215 MB | gone |
| helpers, PSS | 266 MB | 133 MB (113 MB without the prefix update's `explorer.exe /desktop`) |
| Wine processes, anonymous | 567 MB | 175 MB |
| the bench process, PSS | 158 MB | 146 MB |
| bench p50 / p99 / fps | 5.05 / 6.68 ms / 196 | 3.64 / 5.13 ms / 270 |

The frame times come from single runs and are not yet weighed against the spread between runs.

