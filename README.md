# wine-android

Wine built for Android (bionic, ARM64), with FEX's ARM64EC and WoW64 DLLs translating a Windows
game's x86-64 and x86 code. It is the runtime openSU downloads to run GOG, Epic and Steam
(through fumarole) Windows games on Android; it is never shipped inside openSU's APK.

Status: first proof. See `docs/project-state.md`.

Built with AI assistance (Claude and other LLMs).

## Layout

- `third_party/wine`: our Wine fork (`SomeoneIsWorking/wine`, branch `android`): 11.22 with the Android fixes in `docs/project-state.md`.
- `third_party/fex`: upstream FEX-Emu, pinned by tag.
- `third_party/malibridge`: our fork of MaliBridge (`SomeoneIsWorking/MaliBridge`, branch `opensu`,
  GPL-3.0), whose in-process Vulkan layer emulates the features DXVK needs that the GPU's driver
  lacks. It is built and installed beside Wine, never copied into this repository.
- `third_party/dxvk`: our fork of current DXVK (`SomeoneIsWorking/dxvk`, branch `android`, zlib),
  which translates the Vulkan features phone drivers lack (`docs/plans/dxvk-feature-fallbacks.md`).
- `tools/wine_android`: builds Wine, FEX's DLLs, MaliBridge's layer, the DXVK fork's PE DLLs and the
  host app, installs them on a device and starts games there (`uv run --frozen python -m
  tools.wine_android --help`).
- `bench`: benchmark programs that draw a fixed scene for a fixed number of frames and write
  frame-time percentiles (`docs/plans/benchmarks.md`).
- `tests/probe`: an x86 console program that proves translated code ran.
- `tests/dxvk-native`: a D3D11 program for DXVK native built for Android, which checks the fork on
  a device's Vulkan driver without Wine.
