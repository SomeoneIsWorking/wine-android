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

Not started.
