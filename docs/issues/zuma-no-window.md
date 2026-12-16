---
id: "0010"
title: 'Zuma''s Revenge runs on the tablet without a visible window'
status: resolved
created: 2026-12-16
---

# Zuma's Revenge runs on the tablet without a visible window

Seen on 2026-12-16 on the MatePad (BKY-W09) after the `bass.dll` fix (`docs/issues/zuma-petite-smc.md`),
with `launch zumas-revenge dxvk` and FEX's default settings (`scratch/zumas-revenge/fexfix-170520`).

Observed: after 100 s the screen shows only the `c:\winestart.cmd` console on the desktop.
`popcapgame1.exe` is alive; its main thread uses one core, and fumarole's log shows it signed in
and served `SteamClient008`.

Expected: the title screen ("Click to continue"), as on Fedora under wine-staging 11.23 (whose
wined3d renders through OpenGL there).

The game draws through DirectDraw 7 in windowed mode (`DDSCL_NORMAL`) on wined3d's Vulkan
renderer, the only one that works on Android here (EGL lacks `EGL_KHR_client_get_all_proc_addresses`).

## First cause: swap chain lost while the view's surface arrives (fixed)

Trace `scratch/zumas-revenge/nowin-170819` (`WINEDEBUG=+ddraw,+win,+android,+d3d_init,+d3d`):
`SetCooperativeLevel` on `MainWindow` failed with `VK_ERROR_SURFACE_LOST_KHR`. Android's loader set
7 buffers and dequeued them all while creating the swap chain; after the third, the window's view
got its surface and `third_party/wine` `dlls/wineandroid.drv/device.c:register_native_window`
replaced the offscreen reader with it. `set_native_window_parent` carried over only the API,
format and swap interval, so the surface kept its default buffer count and the loader's next
dequeues failed.

Fix: the window keeps the buffer-queue settings the client made (buffer count, dimensions, usage,
dataspace, transform, scaling mode) and `set_native_window_parent` applies them to a new parent.
In the run after it (`scratch/zumas-revenge/queuefix-171247`) every swap chain was created, but the
surface arrived after the first creation finished, so that run did not repeat the race.

Also seen there: the loader dequeues 7 buffers while `NB_CACHED_BUFFERS` was 4, so buffer ids
repeated within one generation and the client could not find the evicted ones when it cancelled
them. Fixed in the fork (`wineandroid: Cache as many buffers as a BufferQueue has slots.`): the
cache in `dlls/wineandroid.drv/buffer_cache.h` has a BufferQueue's 64 slots. `check buffer-cache`
gives 7 distinct ids with no eviction (the old size-4 cache fails it with 10 failures).

## Second cause: wined3d's Vulkan renderer never shows the front buffer (fixed)

In `queuefix-171247` the game creates its swap chain, switches the display to 800x600 and draws,
but the window stays invisible. The command-stream thread logs `wined3d_texture_vk_prepare_location
Unhandled location WINED3D_LOCATION_DRAWABLE` 1515 times in 100 s. Windowed ddraw `Blt`s to the
primary surface go to the swap chain's front buffer (`dlls/ddraw/surface.c:ddraw_surface_update_frontbuffer`
with swap interval 0); the front buffer's draw binding was `WINED3D_LOCATION_DRAWABLE`
(`dlls/wined3d/resource.c:wined3d_resource_update_draw_binding`), and `swapchain_vk_ops` used the
GL `swapchain_frontbuffer_updated`, which loads that location. The Vulkan texture code has no
drawable location, so front-buffer updates were dropped. Upstream Wine has the same code.

Fix in the fork (`wined3d: Show the front buffer through the Vulkan swap chain.`): under Vulkan the
front buffer is a single-sampled `TEXTURE_RGB` texture (`offscreen_front_buffer` in the swap chain
ops). After a blit to it, `swapchain_vk_frontbuffer_updated` presents the window's part of it,
which is in screen coordinates as a drawable's was, through `wined3d_swapchain_vk_blit`, which now
takes its source texture. `swapchain_vk_present` copies the back buffer into it where it was shown,
so the primary and `GetFrontBufferData()` read what is on screen.

Shown on Fedora with `d3d-host after-vk` (`tests/ddraw-front`, i386, `renderer=vulkan`, RADV):
the lock-written half of the image is blue in the window. Under the host's upstream wined3d the
same program leaves the window black although the primary reads back blue. Wine's tests, five runs of
d3d9 `visual` per build: `test_multisample_get_front_buffer_data` fails 2 checks in every run
before and none after, and total failures are 829-851 after against 831-853 before. `fp_special_test`
fails 3-6 checks per run after against 2-4 before, reading another draw's colour in both builds
(`wined3d-vk-lost-fill.md`). d3d9 `device` fails the same 547 checks before and after. ddraw1/2/4/7 stop at
the same check in both builds with the same failures (`Failed to create IDirectDraw instance, hr 0x80070005`).
On the tablet on 2026-12-16 (`scratch/zumas-revenge/fills-182421`) Zuma draws its map screen.

## Third: colour fills lost on the Vulkan renderer (fixed)

A DirectDraw colour fill of an off-screen surface under wined3d's Vulkan renderer was dropped
(`wined3d-vk-lost-fill.md`). With the fix, Zuma's fills show on the tablet (`fills-182421`).
