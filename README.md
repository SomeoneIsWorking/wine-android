# wine-android

Wine built for Android (bionic, ARM64), with FEX's ARM64EC and WoW64 DLLs translating a Windows
game's x86-64 and x86 code. It is the runtime openSU downloads to run GOG, Epic and Steam
(through fumarole) Windows games on Android; it is never shipped inside openSU's APK.

Status: first proof. See `docs/project-state.md`.

Built with AI assistance (Claude and other LLMs).

## Layout

- `third_party/wine`: the Wine fork (`SomeoneIsWorking/wine`, branch `android`): 11.22 with the Android fixes in `docs/project-state.md`.
- `third_party/fex`: the FEX fork (`SomeoneIsWorking/FEX`, branch `android`), FEX-2611.1 with the fixes in
  `docs/project-state.md`.
- `third_party/dxvk`: a fork of current DXVK (`SomeoneIsWorking/dxvk`, branch `android`, zlib),
  which translates the Vulkan features phone drivers lack (`docs/plans/dxvk-feature-fallbacks.md`).
- `tools/wine_android`: builds Wine, FEX's DLLs, the DXVK fork's PE DLLs and the
  host app, installs them on a device and starts games there (`uv run --frozen python -m
  tools.wine_android --help`).
- `bench`: benchmark programs that draw a fixed scene for a fixed number of frames and write
  frame-time percentiles (`docs/plans/benchmarks.md`).
- `tests/probe`: an x86 console program that proves translated code ran.
- `tests/dll-load`: an x86 program that loads one DLL and looks up one export, for packed DLLs
  whose own loader stub must run under FEX.
- `tests/desktop-scale`: a Windows program that compares the screen's size with the display mode for each DPI awareness,
  before and after a mode change (`launch desktop-scale wined3d`).
- `tests/rwx-protect`: an x86 program that checks `VirtualProtect` and a backward `rep stosb` in
  code that writes its own page, the two FEX and wow64 paths Petite's unpacker needs.
- `tests/x87`: an x86 program that hashes x87 results for every precision and rounding mode over
  ordinary and awkward operands, with SSE's rounding modes set beside it. Run it under this machine's Wine and on the device (`put`, `launch
  x87`), then `x87-compare` names each operation that is not bit for bit the processor's. `sequences.c` there
  runs random x87 code instead, for what an emulator keeps between instructions.
- `tests/ddraw-front`: a windowed DirectDraw program that blits an image to the primary surface,
  its left half colour-filled and its right half written through a lock, reads both back and
  prints PASS or FAIL; `d3d-host` runs it with a screenshot under this machine's Wine, with the
  fork's wined3d.
- `game-host`: runs a game from fumarole's apps on this machine in its own prefix and headless
  Gamescope, with clicks and keys at set times, frames from Gamescope's PipeWire stream, and the
  fork's wined3d (`--d3d wined3d-fork`) or DXVK (`--d3d dxvk`) loaded as native DLLs.
- `profile EXE LABEL`: records one process's main thread on the tablet with simpleperf (samples with
  call chains, instructions retired, thread state and off-CPU waits) and splits its time by owner:
  translated code, FEX, Wine PE and Unix sides, native libraries and the kernel, with the kernel
  time charged to its caller (`scratch/profile/LABEL-<time>/summary.txt`). `launch --env NAME=VALUE`
  sets an environment variable for the game, such as a FEX option.
- `session LABEL`: the open device checks in one unattended run, which stops when somebody uses the device
  (`docs/device-checks.md`).
- `tests/buffer-cache`: a host check of `wineandroid.drv`'s buffer cache (`check buffer-cache`).
- `tests/render-passes`: a host check of win32u's render pass merger (`check render-passes`).
- `tests/swapchain-images`: a host check of the swapchain image Wine adds unseen (`check swapchain-images`).
- `tests/copy-queue`: a host check of the queue family for copies Wine offers (`check copy-queue`).
- `tests/queue-overlap`: how long a small copy takes while a queue draws, on a device (build line in its source).
- `tests/vulkan-layer`: a host check of win32u's loading of a Vulkan layer, with frame_cost's layer
  (`check vulkan-layer`).
- `tests/dxvk-native`: a D3D11 program for DXVK native built for Android, which checks the fork on
  a device's Vulkan driver without Wine.
- `tests/vk-interface`: a plain Vulkan program that checks stage interfaces and `gl_DrawID` on a
  device's driver, as DXVK's built-in GLSL shaders use them.

## Licence

The code in this repository is under the [MIT licence](LICENSE). Wine (LGPL-2.1-or-later), FEX (MIT) and DXVK (zlib)
are submodules under their own licences.
