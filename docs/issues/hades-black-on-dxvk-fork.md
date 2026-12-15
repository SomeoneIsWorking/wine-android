# Hades draws black frames through the DXVK fork on the Maleoon 910

Hades' D3D11 build (`x64\Hades.exe`, Steam 1145360) on the MatePad through the fork
(`tools/wine_android launch hades dxvk-fork`) loads, logs `Launch took 12 s` and creates its swap
chain (R8G8B8A8, 2800x1840, FIFO), and DXVK presents into the window's client view (the
`+android` trace shows about 120 queued buffers a second, all of the view's generation). The
screen stays black for minutes. Snakebird (D3D9) draws its menu through the same presenter.

Ruled out:

- The window surface over the client view, and the view blending a zero alpha away (fixed in the
  Wine fork, `project-state.md`).
- SPIR-V 1.6 built-in shaders and opaque composite alpha, which the device does not take (fixed in
  the DXVK fork; the Khronos validation layer no longer names them).

DXVK's HUD (`DXVK_HUD=fps`) draws nothing on the device in Hades or Snakebird, so it cannot tell
whether a frame reaches the screen. The validation layer, chained through `WINE_VULKAN_LAYER` with
`debug.vvl.forcelayerlog=1`, still names built-in shaders that write storage images without a
format (`VUID-RuntimeSpirv-apiVersion-07954`), and the fork still binds raw and structured views
at offsets below the device's 256-byte texel buffer alignment. Next: the frame's draws on a desktop
driver with the device's missing features hidden, to see which pass goes black.
