# A D3D9 Reset() loses the device on the Maleoon 910

Snakebird's window stays black on the MatePad: Unity resets its D3D9 device as it starts, and
after that nothing presents.

- Reproduced by `tests/d3d9-reset/reset.c`: red clears present, then at frame 120 the reset;
  the 4th queue submit after the reset's `adapter_vk_init_3d` returns `VK_ERROR_DEVICE_LOST`,
  submits 1 to 3 succeed. Presents then come in bursts at about 2 fps and show black.
- Same for the 32- and 64-bit builds, and for any back buffer: 1280x800, 320x200, the client area.
- A window resize without a reset presents fine (`-DNO_RESET`).
- Desktop Wine 11.21 on an RX 6700 runs the same probe with the Vulkan renderer and the
  validation layer on Wine only: no reset-specific errors.

Ruled out: the WoW64 memory mapping (64-bit fails too), the present's scaling blit (the reset to
the client size fails too).

Next: instrument wined3d's reset path (`wined3d_device_reset`, the context and swapchain rebuild
in `context_vk.c` and `swapchain.c`) in the Android build and log every command buffer the rebuilt
context submits, to find which one faults: a resource freed before its submit retires, a
semaphore reused across the old and new swapchain, or the null views recreated.
