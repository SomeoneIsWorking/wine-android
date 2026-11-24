# Snakebird's frames are black on the MatePad

Snakebird (Unity 4.6, D3D9, 32-bit) loads its scenes and presents at about 35 fps through wined3d's
Vulkan renderer, but every pixel of its 1280x800 window is black. No Wine error is logged.

- `tests/d3d9-reset/reset.c` clears and presents through a `Reset()` on the same device, 32- and
  64-bit, so the reset, the swapchain and the present blit are not the cause.
- Fixed on the way: any `Reset()` lost the Vulkan device (`wined3d_device_reset` created its implicit
  views before unloading the resources), which held Snakebird at about 2 fps of black.

Next: trace one Snakebird frame's D3D9 calls (`+d3d9` for a few frames) to find what it draws into
and how it reaches the back buffer, then reproduce that step in a probe.
