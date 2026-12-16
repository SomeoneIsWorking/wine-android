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

Not yet run on the phone or the PC; D3D9 and D3D12 benches and the downloaded set are not started.
