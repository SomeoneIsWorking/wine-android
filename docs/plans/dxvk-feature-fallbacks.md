# DXVK translates what a phone GPU lacks

A fork of DXVK (zlib) whose translation covers the Vulkan features Android drivers often lack, so
D3D9/10/11 games run without MaliBridge's layer. Each fallback is chosen from the features the
driver reports, never from the GPU's name, so one build serves Mali, PowerVR, Xclipse, Adreno
vendor drivers and the Maleoon.

## Base: DXVK 1.10.3

DXVK 3.1 requires Vulkan 1.3 with `maintenance5`/`6`, dynamic rendering, `robustness2`,
`bufferDeviceAddress`, `shaderInt64`, a 256-byte-plus push data budget and more; the Maleoon 910
(`tests/vkcaps` on the MatePad: Vulkan 1.2.231, 65 extensions) has none of the 1.3 extensions but
`synchronization2` and `inline_uniform_block`. 1.10.3 runs on Vulkan 1.1, asks only for what each
Direct3D feature level needs (`checkFeatureSupport`), and binds dummy resources where
`nullDescriptor` is missing.

## Fallbacks, one commit each

1. `textureCompressionBC` missing: BC images are created as the sampled format the device has and
   uploads decode on the GPU in DXVK's own upload path: transcoded to ASTC or ETC2/EAC where the
   device samples them (a fraction of the memory of RGBA8), decoded to RGBA8/RG8/R8/RGBA16F
   otherwise. Copies between BC and block-compatible uncompressed images follow the same mapping.
2. `multiViewport` missing: feature level 10+ is offered with one viewport; a draw with more uses
   the first, logged once.
3. `dualSrcBlend` missing: open. D3D10+ requires it; the options are approximating SRC1 factors in
   the blend state, or rejecting only the blend states that use them.

MaliBridge (GPL-3.0) is evidence for what the drivers lack and which mappings work; no code from
it enters the fork.

## Proof

Snakebird's menu (D3D9, DXT textures) and a D3D11 game that uses BC textures draw the same frames
as through MaliBridge's layer on the MatePad, at a per-frame cost no higher (`perf-units`), and
again on the HONOR 600's Adreno vendor driver. The layer and `WINE_VULKAN_LAYER` are then removed.
