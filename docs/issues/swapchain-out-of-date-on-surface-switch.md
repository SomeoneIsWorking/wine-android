---
id: "0002"
title: "A swapchain made before its window's view has a surface goes out of date"
status: resolved
created: 2026-11-25
updated: 2026-12-23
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

## Cause and fix (2026-12-23)

Two faults, each enough to crash the game:

- The client window's buffer queue changed under a live swapchain, as above and again whenever the
  window was hidden and shown. The Wine fork (`1a265211dd0`) gives a client window one queue for its
  whole life (`WineActivity.createWindow`).
- Android's Vulkan loader makes more images than were asked for (4 for 3), and Hades reads its own
  three-entry image array by the index it is given (`EngineWin64sv.dll+0x230f68` again, image 3).
  Windows drivers make as many as were asked for, and now so does `wineandroid.drv` (`f15aaed8fdc`).

`bench/swapchain` reproduces both without a game: it draws 1200 frames, hides its window at frame
600 and shows it at 630. Before: `VK_ERROR_OUT_OF_DATE_KHR` at frame 631, then "asked for 3
images, got 4". After: PASS on the tablet. Hades' Vulkan build reaches its menu, starts a game
and runs its first room on the tablet, offline.
