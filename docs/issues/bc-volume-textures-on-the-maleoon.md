---
id: "0023"
title: "A block compressed volume texture stops DXVK on the Maleoon 910"
status: open
created: 2026-12-24
---

# A block compressed volume texture stops DXVK on the Maleoon 910

An upload into a BC4, BC5, BC6H or BC7 volume texture (or one in any BC format that the chip cannot sample) decodes the
blocks in a pixel shader that a vertex shader sends to a slice (`DxvkContext::copyBufferToImageFb`). The driver does not
make that pipeline: "Failed to create built-in graphics pipeline: VK_ERROR_OUT_OF_HOST_MEMORY", and DXVK's command
thread ends with it.

Shown on 2026-12-24 by `d3d11_draw` with its BC7 block in a texture with two slices. 2D textures and arrays are fine, and
no game that does this is known. Next: find whether the vertex shader's slice output or the pixel shader's size makes the
driver give up, by building each alone.
