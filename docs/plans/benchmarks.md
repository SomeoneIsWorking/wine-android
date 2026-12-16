---
id: "0008"
title: "Repeatable benchmarks"
status: in-progress
created: 2026-12-16
---

# Repeatable benchmarks

On 2026-12-16 the user (relayed by the coordinator) said a game's main menu is no measurement
either, and asked for benchmark programs, downloaded or written here, so that renderer and runtime
changes are compared on something that runs the same way every time.

## Our own set (tier 1)

Small Windows programs in this repository (MIT), built with llvm-mingw like the tests:

- Each draws a fixed scene for a fixed number of frames with no input, then exits.
- Each writes frame-time percentiles (p50, p95, p99, worst) and its frame count to a result file in
  the prefix.
- The device tool adds CPU per thread over the same run with the probes already used for Hades
  (`top -H`, `/proc/<pid>/task/*/stat`, SurfaceFlinger timestats), so one result is directly
  comparable on the phone, the tablet and the PC.
- D3D11 first; D3D9 and D3D12 follow in the same shape.
- A scene loads the things DXVK's threads pay for: many draws with state changes, constant buffer
  updates, texture uploads and render-target switches, sized so the phone is GPU- and CPU-bound in
  a known proportion.

## Downloaded set (tier 2)

Freely downloadable benchmarks are fetched at run time into `env-assets/`; they are never committed
or shipped. Unigine Heaven and Valley (D3D11, freeware) are the first candidates; their licences
are checked before the tool downloads them.

## Use

Renderer and runtime comparisons (DXVK builds, ARM64EC against x64, Wine changes) are made on the
bench first. Hades is then run once as the end-to-end check.

## State

The D3D11 bench (`bench/d3d11`) and the tool's `bench` command are in. Per frame the scene uploads
one 256x256 texture, draws 2000 sprites into a 1280x720 target (a `WRITE_DISCARD` constant buffer
map and a texture switch per draw, a blend switch every 250 draws), and filters it into the back
buffer; 60 warm-up frames, then 1800 measured. The bench creates `<result>.measuring` when the
measured frames start, and the tool takes per-thread CPU from then until the bench exits.

On the tablet (Maleoon 910, the fork, 2026-12-16): p50 9.8 ms, p95 13.7 ms, p99 14.7 ms, worst
17.4 ms, 99.5 fps; `dxvk-cs` 99% of a core, the bench's own thread 36%, `dxvk-queue` 30%,
`dxvk-submit` 9% over a 17.5 s window. The scene is CPU-bound on DXVK's CS thread there.

On the PC (`bench-host`: Fedora's Wine 11.23 with the fork's x64 DLLs, RADV, the bench's
`--hidden` window), 2026-12-16 with the machine at load average 24 from other work: runs fall in
two groups. The fast one (3 of 5 warm runs) is p50 0.8-0.9 ms, p99 1.3-2.2 ms, about 1100 fps,
with `dxvk-cs` at 97-99% of a core, the bench's thread 70%, `dxvk-descriptor` 31%, `dxvk-submit`
21%; the slow one is about 250 fps with `dxvk-cs` at 40%: the BAR heap's budget, which other
processes share, is spent and every discard falls back to uncached system memory
(`docs/issues/dxvk-cs-thread-bound.md`). PC runs compare only with the same heap 2 budget in
`vulkaninfo`. On both machines DXVK's CS thread is the bound in the fast mode.

With the fork on upstream master (2026-12-16, one run each): the tablet p50 11.2 ms, p99 18.0 ms,
92.3 fps, `dxvk-cs` 88%, `dxvk-queue` 50%; the phone (HONOR 600, Adreno 722) p50 5.05 ms, p99
6.68 ms, worst 9.1 ms, 196 fps, `dxvk-cs` 98%, `dxvk-submit` 12%, `dxvk-queue` 10%. The tablet's
spread between runs is not measured yet, so its drop from 99.5 fps is not yet a finding.

The bench links as a GUI program (`-mwindows`, 2026-12-16). As a console program it shared the
`conhost.exe` of `winestart.cmd`, which stayed alive for the whole run: 187 MB resident and 147 MB
anonymous on the tablet (266 MB resident on the phone), memory a game launch does not carry. With
the GUI build the tablet's run has no `conhost.exe`. On the phone with the GUI bench and the Wine fork's shared image
mappings (one run): p50 3.64 ms, p99 5.13 ms, worst 6.0 ms, 270 fps, `dxvk-cs` 98%. D3D9 and D3D12 benches and the
downloaded set are not started.
