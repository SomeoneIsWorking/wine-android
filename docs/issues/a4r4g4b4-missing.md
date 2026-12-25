---
id: "0028"
title: 16-bit textures with alpha cannot be made on the MatePad
status: resolved
symptom: "D3D9: Cannot create texture: Format: D3D9Format::A4R4G4B4; CreateTexture fails with D3DERR_OUTOFVIDEOMEMORY"
created: 2026-12-25
updated: 2026-12-25
---

`CreateTexture` with `D3DFMT_A4R4G4B4` failed on the Maleoon 910; found while replaying a Direct3D 9 recording there (0027).
The Adreno 722 takes it.

Cause: `D3D9VkFormatTable` maps the format to `VK_FORMAT_A4R4G4B4_UNORM_PACK16`, which only `VK_EXT_4444_formats` brings,
and the Maleoon's driver does not have it.

Fix (DXVK fork ae34c424): without it the texture is `B4G4R4A4`, which every Vulkan device samples, read through a swizzle
that puts the channels back. It is not offered as a render target then, since attachments have no swizzle.
`tests/dxvk-native/d3d9_fixed` failed at making the texture before; its colour and alpha are right on both devices now.
