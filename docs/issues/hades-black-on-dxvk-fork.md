---
id: "0003"
title: "Hades shows no frame through the DXVK fork on the Maleoon 910"
status: resolved
created: 2026-12-15
---

# Hades shows no frame through the DXVK fork on the Maleoon 910

Hades' D3D11 build (`x64\Hades.exe`, Steam 1145360) through the fork
(`tools/wine_android launch hades dxvk-fork`) shows nothing on either device, for different
reasons on each.

On 2026-12-15 the user asked for the work to move to the HONOR 600 phone (VKJ-NX9, Adreno 722,
Android 17) and for Hades to be made to play there, rather than simulating the tablet's missing
features on the PC; the Maleoon fallbacks stay, gated on the features the driver reports. The
user also reported that the phone lagged during a Hades run.

## Frame structure (desktop, RADV)

Under Fedora's Wine with the fork on RADV (gamescope headless), Hades draws its main menu. A
menu frame is about 26 draws: the scene goes into `B8G8R8A8_TYPELESS` targets through UNORM
views, and the last draw samples one of them into the back buffer (R8G8B8A8, one buffer,
`DISCARD`).

## MatePad (BKY-W09, Maleoon 910)

Hades loads, logs `Launch took 12 s`, creates its swap chain (R8G8B8A8, 2800x1840, FIFO) and
presents into the window's client view about 120 times a second; the screen stays black.
A back-buffer readback in `D3D11SwapChain::Present` reads `0x00000000` (alpha included) at five
points in every frame, while the same check clearing a 4x4 render target reads the cleared
colour back. The game's final draw targets the back buffer and samples its offscreen target, so
the black comes from the device's rendering, not from presentation.

Cause (2026-12-16): the Maleoon's shader compiler links a vertex shader's input to the output
that carries the same `OpName`. dxbc-spirv names I/O variables by semantic, and Hades' sprite and
copy vertex shaders (`Default2D.vert`) pass `COLOR` and `TEXCOORD` through, so those inputs read
zero or another attribute's data on the tablet; the positions came out degenerate and every
textured draw and the final copy into the back buffer wrote nothing. Per-draw readbacks showed
the untextured draws writing and the copies not; replaying Hades' copy shaders natively on the
tablet with known inputs reproduced it, and probes that check an input through the position
found every input correct in a vertex shader with no outputs and `COLOR` wrong as soon as the
shader had a `COLOR` output. Fixed in the DXVK fork: shaders are emitted without debug names
(`getDeviceSpirvOptions`). `d3d11_draw`'s sprite test (Hades' layout and vertex shader) fails
both checks on the tablet before the fix and passes after; RADV passes either way.

On 2026-12-16 Hades draws on the tablet through the fork with no layer: its main menu and the
Play screen's save slots, full screen (`tools/wine_android launch hades dxvk-fork`, screenshot
after 60 s).

Ruled out on the tablet:

- The window surface over the client view, and the view blending a zero alpha away (fixed in the
  Wine fork, `project-state.md`).
- SPIR-V 1.6 built-in shaders and opaque composite alpha (fixed in the DXVK fork).
- A null `vkCmdCopyBufferToImage2` and mismatched stage interface sizes, which the validation layer
  named (fixed in the DXVK fork, `docs/plans/dxvk-feature-fallbacks.md`).

The validation layer still names built-in shaders that write storage images without a format,
which the Maleoon does not offer, and the fork still binds raw and structured views at offsets
below the device's 256-byte texel buffer alignment. DXVK's HUD draws nothing on the device
(`docs/issues/dxvk-hud-blank.md`).

## HONOR 600 (VKJ-NX9, Adreno 722)

The back buffer holds the right picture: a readback of frame 2400 shows the loading screen. What
failed was presentation:

- `vkCreateAndroidSurfaceKHR` returned `VK_ERROR_NATIVE_WINDOW_IN_USE_KHR`. Android 17's Vulkan
  loader connects a window with a new perform operation, 57
  (`native_window_api_connect_with_listener`: api and three flags, read from the phone's
  `libvulkan.so` and `libgui.so`), which `wineandroid.drv` answered with `-ENOENT`. Fixed in the
  Wine fork: the ioctl window forwards it like `API_CONNECT`. Hades then gets its surface.
- The lag: with no swap chain nothing waited for the display, so Hades ran unthrottled under FEX
  and DXVK retried and logged the failure on every present (8390 lines). Fixed in the DXVK
  fork: presents without a swap chain wait for the frame rate limit or 60 Hz, and a window that
  refuses its surface or swap chain is retried when it changes or once a second, with one log line.
- `vkCreateSwapchainKHR` returned `VK_ERROR_SURFACE_LOST_KHR`: the loader also sets the present
  mode with perform operation 53 (`native_window_set_present_mode`, 1 for FIFO), which
  `wineandroid.drv` answered with `-ENOENT` (`+android` trace: `unsupported perform ... op 53`).
  Fixed in the Wine fork: forwarded like the other single-value operations.

On 2026-12-15 Hades shows on the phone: its House of Hades scene with Zagreus, full screen
(`collect hades` screenshot). The user saw it running there, with no sound and heavy lag
(`docs/issues/hades-phone-no-sound.md`, `docs/issues/hades-phone-lag.md`).
