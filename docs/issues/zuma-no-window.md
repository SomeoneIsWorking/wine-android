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

Also seen there: the loader dequeues 7 buffers while `NB_CACHED_BUFFERS` is 4, so buffer ids repeat
within one generation and the client cannot find the evicted ones when it cancels them.

## Second cause: wined3d's Vulkan renderer never shows the front buffer (open)

In `queuefix-171247` the game creates its swap chain, switches the display to 800x600 and draws,
but the window stays invisible. The command-stream thread logs `wined3d_texture_vk_prepare_location
Unhandled location WINED3D_LOCATION_DRAWABLE` 1515 times in 100 s. Windowed ddraw `Blt`s to the
primary surface go to the swap chain's front buffer (`dlls/ddraw/surface.c:ddraw_surface_update_frontbuffer`
with swap interval 0); the front buffer's draw binding is `WINED3D_LOCATION_DRAWABLE`
(`dlls/wined3d/resource.c:wined3d_resource_update_draw_binding`), and `swapchain_vk_ops` uses the
GL `swapchain_frontbuffer_updated`, which loads that location. The Vulkan texture code has no
drawable location, so front-buffer updates are dropped. Upstream Wine has the same code.

Proper fix (not done): front-buffer presentation for the Vulkan swap chain in the Wine fork. The
front buffer binds to `WINED3D_LOCATION_TEXTURE_RGB` under Vulkan, and a
`swapchain_vk_frontbuffer_updated` blits it to an acquired swap-chain image and presents it
(`wined3d_swapchain_vk_blit` taking its source texture instead of `back_buffers[0]`), with the
front buffer's contents after a normal present kept defined for later reads of the primary.
