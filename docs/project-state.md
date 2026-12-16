# Project state

Current focus: Steam games through fumarole's steamclient on the MatePad. Snakebird signs in to Steam and plays a level with touch and keys; Hades (x64, Vulkan) draws frames, then crashes when its swapchain goes out of date as its window's view gets a surface (`docs/issues/swapchain-out-of-date-on-surface-switch.md`).

| Capability | State |
|---|---|
| FEX `libarm64ecfex.dll` and `libwow64fex.dll` (llvm-mingw 20261117, FEX-2611.1) | verified: build with FEX CI's flags (LTO off) |
| FEX UnixLib on Android | missing: `shm_open` does not exist in bionic; FEX runs without it |
| Wine 11.22 for `aarch64-linux-android` with `arm64ec,aarch64,i386` PE | verified on the tablet: `wine cmd /c echo hi` makes the prefix, runs wineboot and prints `hi` |
| x86-64 console program under Wine + FEX on the tablet | verified: `tests/probe` built x86-64 prints `sizeof(void*)=8 vendor=GenuineIntel arch=9 cpus=8` through `libarm64ecfex.dll` |
| x86 (WoW64) console program | verified on the tablet: `tests/probe` built x86 prints `sizeof(void*)=4 vendor=GenuineIntel arch=9 cpus=8` through `libwow64fex.dll`; `wineboot -u` fills `syswow64` (888 files) |
| Display through `wineandroid.drv` in Wine's `WineActivity` | verified on the MatePad: the desktop fills the screen, takes touches, and Notepad draws with its fonts (again on 2026-12-15 from the tool-built stack, `tools/wine_android`). Needs FreeType and the staged fonts; without them the caption and menu heights come out as garbage and windows are millions of pixels wide |
| New prefix | verified: made by the activity, which skips the Mono and Gecko dialogs; `wine.inf` sets FEX for x86 and x86-64, so `syswow64` fills (856 files). A prefix made by `wineboot` from a shell has no display driver and gets broken window metrics (CaptionHeight 128) |
| Vulkan surfaces (`wineandroid.drv/vulkan.c`) | verified: wined3d's Vulkan renderer creates its D3D9 device and swapchain on the Maleoon 910 |
| D3D10/11 through wined3d | blocked: no `multiViewport`, so wined3d caps the adapter at feature level 9_3 |
| D3D9 draws through wined3d's Vulkan renderer | verified on the MatePad, 32- and 64-bit: a probe's fixed-function, textured, dynamic-buffer, render-target and shader draws read back the same pixels as desktop Wine; `tests/d3d9-reset` presents through a `Reset()`, with depth/stencil, 4x MSAA and a child window, 32- and 64-bit; Snakebird's menu draws at about 36 fps |
| Display inside openSU's activity | missing |
| DXVK on the Maleoon 910 | verified for D3D9: DXVK 1.10.3 (the driver is Vulkan 1.2; DXVK 2.x needs 1.3) draws Snakebird's menu, DXT textures included, at about 30 fps, through MaliBridge's layer, which decodes or transcodes BC textures and offers `VK_EXT_robustness2` (again on 2026-12-15 from the tool-built stack, signed in through fumarole). blocked for D3D11: with the layer, DXVK 1.10.3 refuses feature levels 10_0 to 11_1 (`Requested feature level not supported`) and Hades' D3D11 build stops on "No GPU Found"; D3D11 games need the fork |
| Current DXVK (fork `SomeoneIsWorking/dxvk`) on the Maleoon 910 | partial: DXVK accepts the device; `tests/dxvk-native` clears and draws on the tablet with one failing check (buffer views below the 256-byte offset alignment); BC6H/BC7 are not decoded yet; built-in shaders still write storage images without a format, which the device does not offer (`docs/plans/dxvk-feature-fallbacks.md`) |
| The fork's DXVK in Wine | partial: built as PE DLLs (x86, x64, llvm-mingw) and installed beside 1.10.3 in `C:\dxvk`; a game picks one per launch (`tools/wine_android/games.py`). On 2026-12-15 Snakebird (D3D9, x86) draws its menu through the fork with no layer; Hades' D3D11 build draws its main menu through the fork on the tablet since 2026-12-16, after the fork stopped naming shader variables (the Maleoon's compiler linked a vertex input to the output of the same name, `docs/issues/hades-black-on-dxvk-fork.md`); DXVK's HUD draws nothing in either. On the HONOR 600 (Adreno 722, Android 17) Hades renders its loading screen into the back buffer and gets a Vulkan surface, and since the Wine fork answers the Android 17 loader's new window operations Hades shows and plays there (2026-12-15), without sound (`docs/issues/hades-phone-no-sound.md`) and at about 53 fps with the phone near its memory limit (`docs/issues/hades-phone-lag.md`) |
| Host Vulkan layer (`win32u/vulkan_layer.c`) | verified: `WINE_VULKAN_LAYER` names a layer library that win32u chains between Wine and the host loader; `WineActivity` sets it to `libVkLayer_malibridge_compat.so` in `files/arm64-v8a/lib` when that is installed. win32u reads it from the process's Windows environment, so a launch script clears it for one game: Snakebird on the fork runs without the layer while explorer keeps it |
| Input | partial: a touch is the mouse and the arrow keys reach the game (Snakebird moves its snake); no pads |
| Sound | partial: the Wine fork's AAudio driver (`wineaaudio.drv`) plays Hades' stream on the HONOR 600 (AudioFlinger's track active and advancing, 2026-12-16); not yet confirmed by ear (`docs/issues/hades-phone-no-sound.md`) |
| Networking | partial: Wine's `nsi` cannot bind its netlink socket (errno 13, SELinux) and there is no libresolv; TCP and DNS work for programs |
| TLS (Schannel through GnuTLS) | verified on the MatePad: fumarole's steamclient connects to a Steam CM over TLS and signs in; root certificates come from `/etc/security/cacerts` |
| Steam games through fumarole's `steamclient.dll` | verified for `SteamClient017`+: Snakebird (x86) signs in, reads 447 licences and its stats and reaches its menu; `SteamClient015` and older (Guacamelee STCE, Lara Croft GoL, Borderlands 2) are not served by fumarole yet |
| Repeatable benchmark (`bench/d3d11`) | partial: the D3D11 bench runs through the tool on the tablet; on 2026-12-16 the fork draws its 1800 frames at p50 9.8 ms, p99 14.7 ms (99.5 fps) with `dxvk-cs` at 99% of a core; not yet run on the phone or the PC (`docs/plans/benchmarks.md`) |
| Wine Mono | verified: 11.3.0 arm64 (`wine-mono-11.3.0-arm64.msi`, the SHA-256 `appwiz.cpl` pins) unpacked into `files/share/wine/mono/wine-mono-11.3.0`; Hades' .NET bug reporter runs on it. Without it the activity disables `mscoree` and a game with a mixed-mode DLL fails to load |

## Wine changes (`SomeoneIsWorking/wine`, branch `android`)

- `configure: Link the 64-bit Android preloader as a static PIE.` The Android branch linked every
  architecture's preloader at `0x7d400000`, inside the low 8G a 64-bit preloader reserves with
  `MAP_FIXED`, so it unmapped its own code and crashed.
- `ntdll: Read PE images into anonymous memory on Android.` SELinux denies `execmod`: a private file
  mapping that was written (relocations, ARM64EC patches) cannot be made executable, on any target
  SDK. Anonymous memory can.
- `wineandroid: Fill the screen and size the desktop to the window.` Since Wine 8 a named desktop is
  a virtual one of the size explorer is given, and the activity's empty size gave its 800x600 default;
  the activity now hides the system bars and passes its window's size.
- `ntdll: Keep an image's mapped address when it is mapped elsewhere.` wineserver places 64-bit
  executables at `0x7ff600000000`; the Kirin tablet's kernel has a 39-bit address space, so the
  image lands elsewhere, and its entry point had kept the server's address.

- `loader: Run x86 and x86-64 code through FEX in ARM64 prefixes.` The 32-bit half of a new prefix
  is installed by an x86 `rundll32`, which needs FEX before any start script could set it.
- `wineandroid: Skip the Mono and Gecko install dialogs when the build has neither.`
- `wineandroid: Add a Vulkan surface driver.` Android's swapchain uses native window operations from
  Android 8 on (64-bit usage, dataspace, consumer usage, ...), which the ioctl window now forwards. Window
  creation reaches the UI thread later, and never while a window is hidden, so a client window's
  buffers go to an `AImageReader` nobody shows until its view has a surface.
- `wined3d: Accept RGBA-only surfaces and inherited composite alpha.` Android offers neither BGRA
  swapchains nor opaque composite alpha.
- `win32u: Read WINE_VULKAN_LAYER from the process environment.` The activity names MaliBridge's
  layer for every process; a game on the DXVK fork must see the driver's own features.
- `wineandroid: Hide a window surface whose clip region is empty.` A window whose client surface
  covers it gets an empty clip region, which the driver took as no clip, so the opaque window surface
  hid the client view of a fullscreen game.
- `wineandroid: Draw client views opaque.` A Windows client surface is opaque; Android swapchains
  only offer inherited alpha, so a back buffer with zero alpha was blended away.
- `wineandroid: Forward the connect-with-listener perform op of the Android 17 loader.` Android 17's
  Vulkan loader connects a window with perform operation 57 instead of `API_CONNECT`; unanswered, it
  made every Vulkan surface fail with `VK_ERROR_NATIVE_WINDOW_IN_USE_KHR`.
- `wineandroid: Forward the present-mode perform op of the Android 17 loader.` Unanswered, every
  swap chain failed with `VK_ERROR_SURFACE_LOST_KHR`.
- `wineandroid: Keep the screen on while the activity is shown.` A game played with a controller
  gives no touch input, so the screen timed out and the hidden surface stopped presenting.

## Building

`uv run --frozen python -m tools.wine_android build all` builds everything from the pinned
submodules (`--help` lists the steps and the toolchain variables): Wine's native tools, Wine for
`aarch64-linux-android31` (NDK clang) with `--enable-archs=arm64ec,aarch64,i386` through
llvm-mingw, FEX's two DLLs, MaliBridge's layer (NDK CMake, Khronos Vulkan-Headers v1.4.341 on the
include path, since the fork does not carry them), the DXVK fork as PE DLLs, the stage, and the
host app. Wine's own Gradle package is skipped (`make -o`); the host app is built with the SDK's
javac, d8, aapt2 and apksigner instead. The DXVK fork is built from a snapshot of its checked-out
commit, never its working tree. DXVK 1.10.3 and Wine Mono 11.3.0 (arm64 shared install) are
release downloads pinned by SHA-256 in `tools/wine_android/assets.py`.

FreeType comes from vcpkg with `triplets/arm64-android-dynamic.cmake`. GnuTLS is built from the
signed GNU and GnuTLS release tarballs (gmp 6.3.0, libtasn1 4.21.0, nettle 3.10.2, GnuTLS 3.8.14;
vcpkg's gmp needs `autoconf-archive`) with the NDK's `aarch64-linux-android31-clang`,
`--host=aarch64-linux-android --disable-static --enable-shared` into the same prefix; GnuTLS adds
`--with-included-unistring --without-p11-kit --without-idn --without-tpm --without-tpm2
--without-brotli --without-zstd --without-zlib --without-leancrypto --disable-tests --disable-doc
--disable-tools --disable-cxx --disable-nls`. That prefix is `WINE_ANDROID_DEPS`.

A Wine tree configured before the static-PIE commit keeps an `EXEC` preloader that crashes every
run with SIGSEGV before any output; the build deletes it so make links it again (`readelf -h`
reads `DYN`).

## Running it on the tablet

The host app (`tests/host/AndroidManifest.xml`, package `io.github.someoneisworking.winehost`)
is Wine's `WineActivity` in a debuggable package, which gives `run-as` an app context, where
wineserver may bind its socket; the adb shell's context may not (Huawei's SELinux).
`python -m tools.wine_android install` installs it and pushes the stage's changed files into its
`files/` through `run-as`: `arm64-v8a` (Wine, FEX, FreeType, GnuTLS, MaliBridge's layer),
`share` (Wine's data, Wine Mono) and the DXVK sets in `C:\dxvk\1.10.3` and `C:\dxvk\fork`.
`fumarole` stages fumarole's Windows binaries and the host's account in `C:\fumarole`; `put`
copies a game folder into the prefix.

`launch GAME RENDERER` (`tools/wine_android/games.py`) writes `C:\winestart.cmd` (CRLF), which
the activity runs at start, and `--winedebug` writes `files/winedebug`. The renderer is chosen
per launch: `wined3d`, `dxvk-1.10.3` (through MaliBridge's layer, which the activity names in
`WINE_VULKAN_LAYER`) or `dxvk-fork` (the script clears `WINE_VULKAN_LAYER` for the game, so the
fork sees the driver's own features). A DXVK set is copied beside the game and its DLLs load
`n,b`; `wined3d` loads them `b`, so one path never breaks the other. DXVK logs go to
`C:\logs`; `collect` saves them with a screenshot under `scratch/`.

`bench BENCH RENDERER LABEL` (`tools/wine_android/bench.py`) wakes the device, runs a benchmark
program from `bench/` (staged in `C:\bench`), samples each of its threads' CPU time from `/proc`
over its measured frames and saves its frame-time result, `cpu.txt` and SurfaceFlinger's timestats
under `scratch/<bench>/`, then stops the app and puts the device to sleep.

Test devices: Huawei MatePad (BKY-W09), Kirin T90A, Mali-class `hvgr` Vulkan, Android 12, 12 GB,
39-bit address space; HONOR 600 (VKJ-NX9), Snapdragon 7 Gen 4 (SM7750, Adreno), Android 17, 8 GB.

Baseline: the same game on Wine + FEX on desktop ARM64 Linux.
- `win32u: Map WoW64 host-visible memory through Android hardware buffers.` The Maleoon driver has
  neither placed maps nor host pointer imports, so a 32-bit process could not reach GPU memory.
  Host-visible memory is a BLOB `AHardwareBuffer` whose dma-buf win32u maps below 4GB: uncached for
  coherent types (zero mismatches either way in a 4 MB GPU copy and fill probe, CPU writes as fast as
  the driver's own mapping), cached with `DMA_BUF_IOCTL_SYNC` on flush and invalidate otherwise.
  Images get a device-only twin of each host-visible type, since a BLOB buffer cannot back them.
- `wined3d: Reselect the SM1-3 vertex shader variant when the pixel shader changes.` A variant writes
  only the varyings the bound pixel shader reads; changing only the pixel shader kept the old one.
- `vkd3d-shader/spirv: Avoid OpCopyMemory and nested access chains for Huawei Maleoon.` Its shader
  compiler aborts (`Cannot select: intrinsic %llvm.hivoyager.ld.attr.sec`) on `OpCopyMemory` from an
  Input, and reads `c16.x` through a chain on `c16`'s chain as `c0.x`, so every fixed-function
  vertex shader's matrix read garbage and its draws vanished. Moves load and store; component reads
  load the vector and extract.
- `wined3d: Create the implicit views after reinitialising 3D in wined3d_device_reset().` The back
  buffer and auto depth/stencil views were created before the reset unloaded every resource, so their
  Vulkan image views outlived the images; the first draw after any D3D9 `Reset()` lost the device on
  the Maleoon (desktop drivers tolerate it).
- `wined3d: Resolve a multisampled back buffer before the Vulkan present blit.` `vkCmdBlitImage`
  takes single-sampled sources only; the Maleoon wrote nothing for a 4x back buffer, so Snakebird's
  frames were black. The resolve goes through a per-present image the context frees once retired.
