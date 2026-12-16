---
id: "0002"
title: "A swapchain made before its window's view has a surface goes out of date"
status: open
created: 2026-11-25
---

# A swapchain made before its window's view has a surface goes out of date

Hades (1145360, `x64Vk`, The Forge on Vulkan) crashes on the MatePad on its first frames.

Reproduce: Hades' `x64Vk/Hades.exe` through `fumarole-launch.exe` in the test host, `WINEDEBUG`
`trace+seh,trace+vulkan,+android`.

What happens:

1. SDL shows and sizes the game window (`0x10098`, 2800x1840) and Hades calls
   `vkCreateSwapchainKHR` at once. The window's view has no surface yet, so its client window's
   parent is the offscreen `AImageReader` (`device.c:create_offscreen_parent`); the swapchain is
   made on it (`MIN_UNDEQUEUED_BUFFERS` 5, `SET_BUFFER_COUNT` 7).
2. The UI thread's surface arrives (`SURFACE_CHANGED 0x10098 client size 2800x1840`) and
   `register_native_window` makes it the parent. The swapchain's next dequeue gets buffers it does
   not know, so `vkAcquireNextImageKHR` returns `VK_ERROR_OUT_OF_DATE_KHR`.
3. Hades does not expect that on Windows: `EngineWin64sv.dll+0x230a93` compares the result with
   `0xC4653214` and stores image index `0xFFFFFFFF`, and `+0x230f68` reads its per-image table with
   that index (`c0000005` reading `0xFFFFFFFFFFFFFFFF`).

In another run the swapchain was made while the client window had no parent at all and
`vkCreateSwapchainKHR` returned `VK_ERROR_SURFACE_LOST_KHR`.

A Windows driver never takes a shown window's buffers away without a resize, so games do not
recreate their swapchain here. The fix belongs in `wineandroid.drv`: the producer a swapchain
connects to must stay the same for the swapchain's life, for example by keeping the offscreen
reader as the client window's queue and handing its buffers to the view's `SurfaceControl`
(`ASurfaceTransaction_setBuffer`, API 29) once the view exists, instead of switching the parent.
