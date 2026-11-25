# DXVK translates what a phone GPU lacks

A fork of current DXVK (zlib, tracking upstream releases, v3.1.1 today) whose translation covers
the Vulkan features Android drivers lack, so D3D9/10/11 games run without MaliBridge's layer.
Each fallback is chosen from the features the driver reports, never from the GPU's name, so one
build serves Mali, PowerVR, Xclipse, Adreno vendor drivers and the Maleoon.

## What current drivers lack

DXVK 3.1's required core features and extensions against the Mali driver profiles players'
logs produced (`third_party/malibridge/host/profiles`) and `tests/vkcaps` on the MatePad:

| Driver | Vulkan | Missing |
|---|---|---|
| Mali r56 (G2-Ultra) | 1.4 | `fillModeNonSolid`, `shaderClipDistance`, `shaderCullDistance` |
| Mali r54 (G1-Ultra, G715, G57/G78 on Android 16) | 1.3/1.4 | those, `multiDrawIndirect`, `multiViewport`, `textureCompressionBC` |
| Mali r49 (G925, G720) | 1.3 | those, `depthClamp`, `VK_EXT_depth_clip_enable`, `VK_EXT_robustness2` |
| Mali r44 (G615, G720) | 1.3 | those, `dualSrcBlend`, `maintenance5`/`6`, `load_store_op_none` |
| Mali r18-r40 | 1.1 | Vulkan 1.3 and its features |
| Maleoon 910 | 1.2 | Vulkan 1.3, `dualSrcBlend`, `multiViewport`, `shaderInt64`, `textureCompressionBC`, `robustness2`, `maintenance5`/`6` |

Drivers converge on DXVK's needs release by release; the gap that stays is a short list of
features DXVK can translate itself. Forking the old 1.10 line (Vulkan 1.1) would cover the oldest
drivers but leave every game on four-year-old DXVK.

## Fallbacks, one commit each, newest drivers first

1. `shaderClipDistance`/`shaderCullDistance`: clip distances become a fragment discard on the
   interpolated distance, cull distances a per-primitive test where a geometry stage exists.
2. `fillModeNonSolid`: wireframe draws as lines from the same index data.
3. `textureCompressionBC`: BC images are created in a format the device samples and DXVK's upload
   path transcodes on the GPU to ASTC or ETC2/EAC where the device samples them, decodes to
   RGBA8/RG8/R8/RGBA16F otherwise.
4. `multiDrawIndirect`: one indirect draw per command.
5. `multiViewport`: one viewport; a draw with more uses the first, logged once.
6. `depthClamp`/`depth_clip_enable`, `robustness2` (null descriptors become dummy resources),
   `dualSrcBlend`: after the above, each with its own design.

Drivers below Vulkan 1.3 (older Mali, the Maleoon) keep DXVK 1.10.3 with MaliBridge's layer until
the fork's fallbacks reach them; that is the only place the layer stays.

MaliBridge (GPL-3.0) is evidence for what drivers lack and which mappings work; no code from it
enters the fork.

## Proof

A D3D11 game with BC textures draws the same frames as through MaliBridge's layer at a per-frame
cost no higher (`perf-units`), on a Vulkan 1.3 Android device (the HONOR 600's Adreno vendor
driver), then on each driver a fallback targets.
