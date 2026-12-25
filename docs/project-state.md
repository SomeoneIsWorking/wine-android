# Project state

Current focus: Hades at a steady 60 fps at 1080p on the MatePad, then generated frames to 120 (`docs/plans/hades-1080p60.md`), within Steam games through fumarole's steamclient on the MatePad.

| Capability | State |
|---|---|
| FEX `libarm64ecfex.dll` and `libwow64fex.dll` (llvm-mingw 20261117, the FEX fork on FEX-2611.1) | verified: build with FEX CI's flags (LTO off) |
| FEX UnixLib on Android | missing: `shm_open` does not exist in bionic; FEX runs without it |
| Wine 11.22 for `aarch64-linux-android` with `arm64ec,aarch64,i386` PE | verified on the tablet: `wine cmd /c echo hi` makes the prefix, runs wineboot and prints `hi` |
| x86-64 console program under Wine + FEX on the tablet | verified: `tests/probe` built x86-64 prints `sizeof(void*)=8 vendor=GenuineIntel arch=9 cpus=8` through `libarm64ecfex.dll` |
| x86 (WoW64) console program | verified on the tablet: `tests/probe` built x86 prints `sizeof(void*)=4 vendor=GenuineIntel arch=9 cpus=8` through `libwow64fex.dll`; `wineboot -u` fills `syswow64` (888 files) |
| Display through `wineandroid.drv` in Wine's `WineActivity` | verified on the MatePad: the desktop fills the screen, takes touches, and Notepad draws with its fonts (again on 2026-12-15 from the tool-built stack, `tools/wine_android`). Needs FreeType and the staged fonts; without them the caption and menu heights come out as garbage and windows are millions of pixels wide |
| New prefix | verified: made by the activity, which skips the Mono and Gecko dialogs; `wine.inf` sets FEX for x86 and x86-64, so `syswow64` fills (856 files). A prefix made by `wineboot` from a shell has no display driver and gets broken window metrics (CaptionHeight 128) |
| Vulkan surfaces (`wineandroid.drv/vulkan.c`) | verified: wined3d's Vulkan renderer creates its D3D9 device and swapchain on the Maleoon 910 |
| D3D10/11 through wined3d | blocked: no `multiViewport`, so wined3d caps the adapter at feature level 9_3 |
| D3D9 draws through wined3d's Vulkan renderer | verified on the MatePad, 32- and 64-bit: a probe's fixed-function, textured, dynamic-buffer, render-target and shader draws read back the same pixels as desktop Wine; `tests/d3d9-reset` presents through a `Reset()`, with depth/stencil, 4x MSAA and a child window, 32- and 64-bit; Snakebird's menu draws at about 36 fps |
| Display inside openSU's activity | partial: `winecfg` on the Windows desktop in openSU's own process (2026-12-24); no game yet |
| Current DXVK (fork `SomeoneIsWorking/dxvk`) on the Maleoon 910 | partial: DXVK accepts the device; `tests/dxvk-native` clears and draws on the tablet and passes every check (2026-12-16), BC6H and BC7 blocks included, which DXVK decodes on the device; 2D BC7 textures are encoded to ASTC 4x4 since 2026-12-24, a quarter of the memory of decoded ones, and Hades' menu loads with them (`d3d11_bc7`); a BC volume texture ends DXVK there (`docs/issues/bc-volume-textures-on-the-maleoon.md`); shaders still write storage images without a format, which the device does not offer but writes right (`d3d11_draw`) (`docs/plans/dxvk-feature-fallbacks.md`) |
| The fork's DXVK in Wine | partial: built as PE DLLs (x86, x64, ARM64EC, llvm-mingw) into `C:\dxvk`, the only DXVK since 2026-12-16 (MaliBridge's layer and DXVK 1.10.3 are gone); a launch picks it or wined3d (`tools/wine_android/games.py`). On 2026-12-15 Snakebird (D3D9, x86) draws its menu through the fork with no layer; Hades' D3D11 build draws its main menu through the fork on the tablet since 2026-12-16, after the fork stopped naming shader variables (the Maleoon's compiler linked a vertex input to the output of the same name, `docs/issues/hades-black-on-dxvk-fork.md`); DXVK's HUD draws on the tablet since the fork's rebase on upstream master (2026-12-16, `docs/issues/dxvk-hud-blank.md`). On the HONOR 600 (Adreno 722, Android 17) Hades renders its loading screen into the back buffer and gets a Vulkan surface, and since the Wine fork answers the Android 17 loader's new window operations Hades shows and plays there (2026-12-15), without sound (`docs/issues/hades-phone-no-sound.md`) and at about 53 fps with the phone near its memory limit (`docs/issues/hades-phone-lag.md`) |
| Input | partial: a touch is the mouse and the arrow keys reach the game (Snakebird moves its snake); a controller is an Xbox 360 pad: alone it takes Hades from its menu into the first room, strikes and walks there (2026-12-24, `session --only pads`); plugged in later it works too; rumble and more than one pad not tried on real ones |
| Sound | verified: the Wine fork's AAudio driver (`wineaaudio.drv`) plays Hades' sound on the HONOR 600; the user heard it play correctly on 2026-12-16 (`docs/issues/hades-phone-no-sound.md`); DirectSound games, which queue less than the device's buffer, play since 2026-12-22: Zuma's Revenge gives a signal and no underruns in 33 s of play on the MatePad, not yet heard by the user (`docs/issues/zuma-no-audio.md`) |
| Networking | partial: Wine's `nsi` cannot bind its netlink socket (errno 13, SELinux) and there is no libresolv; TCP and DNS work for programs |
| TLS (Schannel through GnuTLS) | verified on the MatePad: fumarole's steamclient connects to a Steam CM over TLS and signs in; root certificates come from `/etc/security/cacerts` |
| Steam games through fumarole's `steamclient.dll` | verified for `SteamClient017`+: Snakebird (x86) signs in, reads 447 licences and its stats and reaches its menu; `SteamClient015` and older (Guacamelee STCE, Lara Croft GoL, Borderlands 2) are not served by fumarole yet; on 2026-12-16 with fumarole 44bbffc Snakebird still signs in (21 interfaces served, its stats read) and shows its menu; Zuma's Revenge's Petite-packed `bass.dll` loads under default FEX settings since the FEX fork keeps DF in the context and wow64 stores `VirtualProtect`'s old protection from the PE side (`docs/issues/zuma-petite-smc.md`), and the game then signs in through `SteamClient008` and reads its stats, but showed no window: wined3d's Vulkan renderer dropped windowed DirectDraw's front-buffer updates. Since 2026-12-16 the fork shows them, with its colour fills, and Zuma plays on the MatePad scaled to the screen with the pointer where it is touched (`docs/issues/zuma-no-window.md`, `zuma-small-window.md`, `zuma-pointer-offset.md`); open: low frame rate while loading (`zuma-lag.md`) and 3-D acceleration and Hi-Res reported unsupported (`zuma-no-3d-acceleration.md`): the game's Test3D fails the same way on Fedora under wined3d's Vulkan renderer, and its software path there moves the chain and turns the frog but never rolls the balls; the DXVK fork's DirectDraw and Direct3D 7 (`docs/plans/dxvk-ddraw.md`) pass Test3D on Fedora, run Hi-Res and roll the balls; on the tablet since 2026-12-22 the game plays in 3-D mode at 60 fps and in Hi-Res, its options switch for Hi-Res kept by a registry link (`reg_links`, shown on Fedora and the tablet, both ways) and a known GPU reported to its own check (`reported_gpu`); with those a start without saved settings chooses 3-D and Hi-Res by itself (2026-12-22) |
| Hades' Vulkan build (`x64Vk`) on the MatePad | partial: since 2026-12-23 it reaches its menu and runs its first room without a crash, in the right colours; 60.0 fps at 1080p there, standing (0 of 1206 frames late) and moving (1 of 1329) on 2026-12-24; later rooms and long play not measured (`docs/plans/hades-1080p60.md`); `launch --desktop 1920x1080` keeps its picture 16:9 |
| What each render pass of a game costs the GPU (`session --only frame-cost`, re-harness `frame_cost.py`) | partial: checked on a PC, from the loading in win32u to the report; not yet run on a device (`docs/device-checks.md`) |
| Repeatable benchmark (`bench/d3d11`) | partial: the D3D11 bench runs through the tool on the tablet; on 2026-12-16 the fork draws its 1800 frames at p50 9.8 ms, p99 14.7 ms (99.5 fps) with `dxvk-cs` at 99% of a core; on the PC under Wine with RADV about 1100 fps, `dxvk-cs` again at 97-99%; not yet run on the phone (`docs/plans/benchmarks.md`) |
| Wine Mono | verified: 11.3.0 arm64 (`wine-mono-11.3.0-arm64.msi`, the SHA-256 `appwiz.cpl` pins) unpacked into `files/share/wine/mono/wine-mono-11.3.0`; Hades' .NET bug reporter runs on it. Without it the activity disables `mscoree` and a game with a mixed-mode DLL fails to load |
| The engine as a download for openSU | partial: `build package` packs the stage without its test prefix as `wine-android-<version>-<revision>.tar.gz` (273 MB) with licences and its checksum (2026-12-24); not released, not yet run from openSU's folders |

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
  Android 8 on (64-bit usage, dataspace, consumer usage, ...), which the ioctl window now forwards.
- `wineandroid: Draw a client window through one surface for its whole life.` A view's surface comes
  late and goes when the window is hidden; a swap chain never recovers from its queue changing.
- `wineandroid: Make as many swap chain images as were asked for.` The loader adds the queue's
  minimum to the count, and games index arrays of the size they asked for.
- `wineandroid: Give a BGRA swap chain BGRA buffers.` The loader allocates RGBA for both, which
  showed red and blue swapped.
- `win32u: Offer Android's games a queue family for copies.` Uploads waited behind the drawing in the one
  family the driver shows (`docs/plans/hades-1080p60.md`).
- `wineandroid: Let an app host Wine as part of itself, …` An app that targets Android 10 or later may not
  execute its data files, so programs start through `/system/bin/linker64` when the system refuses; the
  activity's folders, desktop size, first program and progress are methods openSU's activity overrides. The
  host app here runs on it (2026-12-24); the refused case is still to be seen in openSU.
- `win32u: Merge render passes on the same attachments on Android.` A tile GPU loads and stores a
  pass's attachments each time, and desktop games restart passes dozens of times a frame
  (`docs/plans/hades-1080p60.md`).
- `win32u: Put a Vulkan layer named by WINE_VULKAN_LAYER in front of the loader on Android.` Android's loader
  enables no layers in a process Wine executed. The variable is read from the game's Windows environment;
  re-harness's `frame_cost.py` layer is loaded this way (`docs/device-checks.md`).
- `wined3d: Accept RGBA-only surfaces and inherited composite alpha.` Android offers neither BGRA
  swapchains nor opaque composite alpha.
- `wineandroid: Hide a window surface whose clip region is empty.` A window whose client surface
  covers it gets an empty clip region, which the driver took as no clip, so the opaque window surface
  hid the client view of a fullscreen game.
- `wineandroid: Show client windows through the system's compositor instead of a view texture.` The
  game's process owns the buffer queue (`client_window.c`); the activity's process hands each buffer
  with its fence to a surface control (`presenter.c`), so nothing waits for the GPU or copies the
  picture, and a frame is taken once per refresh. Client layers are opaque, since Android swapchains
  only offer inherited alpha.
- `wineandroid: Forward the connect-with-listener perform op of the Android 17 loader.` Android 17's
  Vulkan loader connects a window with perform operation 57 instead of `API_CONNECT`; unanswered, it
  made every Vulkan surface fail with `VK_ERROR_NATIVE_WINDOW_IN_USE_KHR`.
- `wineandroid: Forward the present-mode perform op of the Android 17 loader.` Unanswered, every
  swap chain failed with `VK_ERROR_SURFACE_LOST_KHR`.
- `wineandroid: Keep the screen on while the activity is shown.` A game played with a controller
  gives no touch input, so the screen timed out and the hidden surface stopped presenting.
- `wow64: Store NtProtectVirtualMemory's old protection from the PE side.` Stored from the Unix side,
  a write to a page FEX had write-protected to track code changes faulted where FEX cannot catch it,
  and `VirtualProtect` failed with `ERROR_NOACCESS`.
- `wined3d: Show the front buffer through the Vulkan swap chain.` The Vulkan texture code has no
  drawable location, so windowed DirectDraw's blits to the primary were dropped. The front buffer is
  a texture that a blit to it presents and a present copies the back buffer into.
- `wineandroid: Cache as many buffers as a BufferQueue has slots.` Four entries against a swap chain
  that dequeues seven buffers repeated ids within one generation.
- `wined3d: Clear non-attachment render target views by upload in the Vulkan blitter.` A DirectDraw
  surface without `DDSCAPS_3DDEVICE` has no colour-attachment usage, and RADV dropped its render-pass
  clear.
- `wined3d: Make the Vulkan null buffer's zero fill visible before it is read.` Vertex fetch read
  the buffer after `vkCmdFillBuffer` without a barrier.
- `wineandroid: Run a desktop of its own size at 100% scale.` The activity stretches such a desktop to the window, so
  the panel's density on top gave a DPI-aware program a 7200x4050 screen on a 1920x1080 desktop and a DPI-unaware one
  a 213x160 screen in its 800x600 mode. Hosts choose through `desktop_dpi`; `tests/desktop-scale` checks it.
- `wine.inf: A program that crashes ends without winedbg's window.` The app that hosts Wine tells the player; the
  backtrace goes to the log.
- `wineandroid: Fit a desktop resized by a mode change to the screen.` One View transform scales the
  picture, and Android maps input through it.

The FEX fork (`SomeoneIsWorking/FEX`, branch `android`, on FEX-2611.1) adds:

- `OpcodeDispatcher: Write DF through to the context.` State rebuilt mid-block for an inline
  self-modifying-code fault read a stale direction flag, so a backward `rep stosb` filled forward.
- `Dispatcher: x87 arithmetic on ordinary values without softfloat.` Bit for bit the same results
  (`tests/x87`); Zuma's Hi-Res load on the MatePad goes from about 108 to 87 s (`docs/issues/zuma-lag.md`).
- `x87: arithmetic, compares and conversions on host floats, 80-bit values only where those cannot answer.` The same
  values bit for bit; a load, multiply, add and store goes from 27 to 1.8 ns at 24 bits and from 30 to 2.8 ns at 53 bits on Cortex-A720
  (`docs/plans/x87-as-doubles.md`).

## Building

`uv run --frozen python -m tools.wine_android build all` builds everything from the pinned
submodules (`--help` lists the steps and the toolchain variables): Wine's native tools, Wine for
`aarch64-linux-android31` (NDK clang) with `--enable-archs=arm64ec,aarch64,i386` through
llvm-mingw, FEX's two DLLs, the DXVK fork as PE DLLs, the benchmark programs, the stage, and the
host app. Wine's own Gradle package is skipped (`make -o`); the host app is built with the SDK's
javac, d8, aapt2 and apksigner instead. The DXVK fork is built from a snapshot of its checked-out
commit, never its working tree. Wine Mono 11.3.0 (arm64 shared install) is a
release download pinned by SHA-256 in `tools/wine_android/assets.py`.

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
`files/` through `run-as`, and deletes there what the stage no longer has: `arm64-v8a` (Wine, FEX,
FreeType, GnuTLS), `share` (Wine's data, Wine Mono), the DXVK fork in `C:\dxvk` and the benchmarks
in `C:\bench`.
Its second activity (`launch --embedded`, `bench --embedded`) runs Wine in a service, `WineDesktop` without an activity,
and shows the desktop in its own window through `SurfaceControlViewHost`, under a panel of its own.
`WineDesktop.picture_changed` tells the app whether a program shows a picture: a window's first Vulkan or OpenGL frame, or
more than one colour inside a GDI window's frame. The desktop itself is never drawn. `pointer_changed` gives the app the
program's own pointer, and `text_field` where the text cursor is after a touch that leaves one showing. `launch first-picture --embedded`
and the extra `program` (a program by itself, without a taskbar) show both under a green loading page.
It has no launcher icon, and no test app here may have one: it is on devices people use, and the tools
start it with `am start -n`. A game copied into it is deleted once it has served, and the app is uninstalled when a
device's tests are done.
`fumarole` stages fumarole's Windows binaries and the host's account in `C:\fumarole`; `put`
copies a game folder into the prefix.

`launch GAME RENDERER` (`tools/wine_android/games.py`) writes `C:\winestart.cmd` (CRLF), which
the activity runs at start, and `--winedebug` writes `files/winedebug`. The renderer is chosen
per launch: `wined3d` or `dxvk` (the fork, which picks its fallbacks from the driver's features).
DXVK's DLLs are copied beside the game and load `n,b`; `wined3d` loads them `b`, so one path never breaks the other. DXVK logs go to
`C:\logs`; `collect` saves them with a screenshot under `scratch/`.

`bench BENCH RENDERER LABEL` (`tools/wine_android/bench.py`) wakes the device, runs a benchmark
program from `bench/` (staged in `C:\bench`), samples each of its threads' CPU time from `/proc`
over its measured frames and saves its frame-time result, `cpu.txt` and SurfaceFlinger's timestats
under `scratch/<bench>/`, then stops the app and puts the device to sleep. `bench-host BENCH LABEL`
runs the same bench under this machine's Wine with the fork's x64 DLLs in a hidden window
(prefix in `build/bench-host`).

`launch --offline` starts a Steam game without the account, so a measuring run never signs in;
`launch --display ID` starts it on another display, such as one `scrcpy --new-display` made;
`launch --desktop WxH` sets the size of the Windows desktop, which is then scaled to the screen with its
shape kept. The
MatePad freezes the app (`__refrigerator` in `/proc/PID/wchan`) when its screen goes off, hidden
display or not. `swapchain-bench` (`bench/swapchain`) checks a swapchain across hiding its window.

Test devices: Huawei MatePad (BKY-W09), Kirin T90A, Mali-class `hvgr` Vulkan, Android 12, 12 GB,
39-bit address space; HONOR 600 (VKJ-NX9), Snapdragon 7 Gen 4 (SM7750, Adreno), Android 17, 8 GB.

Baseline: the same game on Wine + FEX on desktop ARM64 Linux.
- `win32u: Create plain buffers for 32-bit mappings on Adreno`, whose driver binds hardware buffers only to
  imported memory, and `wineaaudio: Report a latency that covers the mixer's largest pull`, so DirectSound keeps
  enough queued (`docs/issues/zuma-on-adreno.md`).
- `wineandroid: Open the system's keyboard for a touch where the text cursor shows.` The activity gives the
  keyboard an input connection only while it is wanted, fits the desktop above it, and sends letters no key
  types as Unicode input. Hosts open it themselves through `show_screen_keyboard`. Seen open over Zuma's Revenge on the HONOR 600.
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
