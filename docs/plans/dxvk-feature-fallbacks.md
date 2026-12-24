---
id: "0001"
title: DXVK translates what a phone GPU lacks
status: in-progress
created: 2026-11-25
---

# DXVK translates what a phone GPU lacks

A fork of current DXVK (zlib, tracking upstream releases, v3.1.1 today) whose translation covers
the Vulkan features Android drivers lack, so D3D9/10/11 games run without MaliBridge's layer.
Each fallback is chosen from the features the driver reports, never from the GPU's name, so one
build serves Mali, PowerVR, Xclipse, Adreno vendor drivers and the Maleoon.

The player, 2026-12-15 (Fedora): the aim is the latest DXVK playing Windows games on the tablet
(BKY-W09, Maleoon 910), end to end through Wine, not only the device qualifying.

The player, the same day: no separate bridge layer. What the tablet's driver lacks is handled inside
the latest DXVK (the fork, rebased on upstream), not by MaliBridge's Vulkan
layer beside it. Once the fork runs games on the tablet, MaliBridge's layer, Wine's
`WINE_VULKAN_LAYER` hook and the DXVK 1.10.3 route are removed, leaving one DXVK. Done on
2026-12-16: the fork is the only DXVK in the stage (`dxvk` in `tools/wine_android/games.py`).

On 2026-12-16 the fork's `android` branch moved from v3.2.1, upstream's newest release, to
upstream master `882df465` (v3.2.1 and 9 commits: the memory budget and residency changes, and
the fix for the HUD on the composition path). Every fork commit applied unchanged. The pre-rebase
head stays reachable as the fork's tag `android-on-v3.2.1`, which the older pins in this
repository need. On master: `d3d11_draw` passes on RADV with and without the Maleoon-like mask
under the validation layer and on the tablet (235 checks, the viewport index skipped);
`tests/vk-interface` passes on both; the PC bench under the mask runs 964 and 997 fps with
`dxvk-cs` at 96%, the fast mode in `docs/plans/benchmarks.md`. The tablet bench needs the screen.

The validation layer cannot be checked on the tablet in a Wine game since `WINE_VULKAN_LAYER` was
removed: Android's GPU debug layer settings (`enable_gpu_debug_layers`, `gpu_debug_app`) reach the
app's Java process, but Wine's game processes are started with exec and the loader there gets no
layer path. A Hades run with those settings logged no layer message, which proves nothing
(2026-12-16). The native tests (`tests/dxvk-native`, `tests/vk-interface`) remain the device-side
check.

## What current drivers lack

DXVK 3.1's required core features and extensions against the Mali driver profiles players'
logs produced (MaliBridge's `host/profiles`, `SomeoneIsWorking/MaliBridge`) and `tests/vkcaps` on
the MatePad:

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

MaliBridge (GPL-3.0) is evidence for what drivers lack and which mappings work; no code from it
enters the fork.

## The Maleoon 910 track

On 2026-12-15 the user made the MatePad (BKY-W09, Maleoon 910) available for this work, so the
fork is brought up on its driver first; the order above still holds for Vulkan 1.3 drivers.

Decided from `tests/vkcaps` and the fork's own device check on the tablet: fallbacks 1, 2 and 4
and depth clamp/clip are not gaps there (the driver has clip and cull distances,
`fillModeNonSolid`, `multiDrawIndirect`, `depthClamp`, `VK_EXT_depth_clip_enable`). The first
plan fallback that is useful on it is `textureCompressionBC`, but DXVK refuses the device long
before any image exists: its Vulkan 1.3 baseline is more than the version number. With the fork's
first two steps, DXVK on the tablet names what is still missing:

    dualSrcBlend, multiViewport, shaderInt64, textureCompressionBC, computeFullSubgroups,
    dynamicRendering, maintenance4, shaderDemoteToHelperInvocation,
    shaderZeroInitializeWorkgroupMemory, subgroupSizeControl, extendedDynamicState,
    extendedDynamicState2, robustBufferAccess2, nullDescriptor, khrLoadStoreOpNone,
    maintenance5, maintenance6

Order on the Maleoon, one fork commit each:

1. Done: DXVK names every required feature a device lacks, not only the first.
2. Done: a Vulkan 1.2 device qualifies when it offers the 1.3 features through their promoted
   extensions (`VK_KHR_synchronization2` and `VK_EXT_inline_uniform_block` on the Maleoon); it
   must then also offer extended dynamic state 1 and 2, which 1.3 has without a feature bit, and
   device commands resolve under their KHR or EXT names.
3. Vulkan 1.3 core the driver lacks, cheapest first, one fork commit each. Several are the
   fallback upstream DXVK had before it hard-required the feature.
   - Done: `subgroupSizeControl` and `computeFullSubgroups` are not required; nothing uses them.
   - Done: without `VK_KHR_load_store_op_none`, untouched attachments load and depth and stencil
     are accessed together (as before upstream `a26f90e2`).
   - Done: without `shaderZeroInitializeWorkgroupMemory`, shared memory has no initializer, which
     is what D3D specifies (dxbc-spirv option, our fork `SomeoneIsWorking/dxbc-spirv`).
   - Done: without `maintenance4`, memory requirements come from temporary objects (as before
     `29fa15f1`), and compute shaders declare their workgroup size with literals.
   - Done: without `maintenance6`, legacy bind and push calls, and a zero dummy index buffer for a
     null one.
   - Done: without `maintenance5`, every pipeline is created through `DxvkDevice`, which moves the
     create flags to the legacy field and makes real shader modules from the inline ones; index
     buffers bind through `vkCmdBindIndexBuffer`, buffer views take the buffer's usage, and shaders
     write point size, which has no default there.
   - Done: SPIR-V 1.5 for Vulkan 1.2 devices (DXBC shaders take the version the device reports;
     built-in GLSL targets Vulkan 1.2 everywhere). DXVK's feature check does not name this gap.
   - Done: without demote, discard is `OpKill` in a selection of its own (dxbc-spirv), which ends
     derivatives in the quad as DXVK 1.x did.
   - Done: without extended dynamic state 2, the depth bias enable is pipeline state.
   - Done: without extended dynamic state 1, the viewport count, cull mode and front face, the
     depth and stencil tests and ops, the depth bounds test enable and the vertex strides are
     pipeline state, and vertex buffers bind through `vkCmdBindVertexBuffers`. The context
     derives the depth-stencil state in one place and sends it to the command buffer or the
     pipeline key; stencil masks and reference and the depth bounds stay dynamic. Graphics
     pipeline libraries need both features. A core 1.3 device records both as supported in
     their extension feature structs, so `dxvk.hideFeatures` can hide them on RADV, and the
     device leaves their commands unloaded when they are off, so a missed call fails at once.
   - Done: without dynamic rendering, `DxvkRenderPassCache` (owned by the device) turns each
     `DxvkCommandList::cmdBeginRendering` into `vkCmdBeginRenderPass2` with a cached single-subpass
     render pass and a framebuffer the command list destroys when it is reset. Rendering info
     carries only view handles, so the image view map registers each attachment view's format
     and sample count. `DxvkDevice::createGraphicsPipeline` swaps a pipeline's
     `VkPipelineRenderingCreateInfo` for a render pass compatible with its formats and samples
     (rasterizer-discard pipelines keep their attachment formats for this), and secondary command
     buffers inherit one the same way. Store op `NONE` becomes `STORE` without
     `load_store_op_none`. Graphics pipeline libraries, mixed attachment samples, unused
     attachments and local read stay off, and the rendering commands are unloaded. Not yet
     covered by a test: a read-only depth attachment sampled in the same pass, where `STORE`
     is a write that DXVK's barriers do not see.
4. The device fallbacks: `textureCompressionBC` (3 above), `robustness2`, `dualSrcBlend` (6), and
   `shaderInt64`, which only the Maleoon lacks.
   - Done: without `multiViewport` (5), a draw with more viewports uses the first, logged once per
     context; shaders drop viewport index outputs and read zero for its input.
   - Done: without `shaderInt64`, constant buffers and UAV counters stay descriptors rather than
     64-bit addresses in push data (`DxvkShaderCompileFlag::SupportsInt64`), dxbc-spirv counts
     LDS versions in 32 bits, and the blit reads its sample map as two 32-bit halves. RADV checks
     it with the legacy binding model (`descriptorHeap` and `descriptorBuffer` hidden too), where
     constant buffers otherwise become addresses; no test reaches UAV counters (vkd3d's HLSL
     compiler has no counter methods) or the multisampled blit.
   - Done: without `nullDescriptor`, `DxvkUnboundResources::legacyDescriptor` gives an unbound
     binding views of zeroed dummy resources: RGBA32 sampled images and uniform texel buffers so
     every component reads zero, R32 storage images and storage texel buffers for typed UAV loads,
     one per view type and per sampled type (float, unsigned, signed, which shader bindings now
     record), a 4x RGBA8 image for multisampled reads, and the zeroed dummy buffer for buffers
     and vertex buffers. They are made and cleared on first use with a one-off submission.
     Descriptor heaps and buffers stay off, since their null descriptors come from the driver.
     `d3d11_draw` reads zero from an unbound float and uint texture, typed buffer and storage
     image in compute.
   - Done: without `robustBufferAccess2`, dxbc-spirv's `BufferBoundsPass` (run right after the
     buffer kinds are final, `DxvkShaderCompileFlag::SupportsRobustBufferAccess2` unset) compares
     the array index of each raw and structured SRV and UAV access with `BufferQuerySize`: loads
     stay unconditional (core robustness keeps them inside the bound range) and select zero,
     stores and atomics sit in a selection of their own and an atomic's result is zero when it is
     skipped. A vector access counts as out of bounds as a whole when its last element is.
     Typed buffers keep core texel buffer robustness, constant buffers and vertex fetch keep core
     robustness, which returns values from inside the bound range. `d3d11_draw` reads and writes
     past views that end inside a larger buffer.
   - Done: without `dualSrcBlend`, the fragment shader folds its second output into the first
     (dxbc-spirv `LowerIoPass::lowerDualSourceBlend`) and render target 0 takes a single-source
     blend state, both from `lowerDualSourceBlend` (`dxvk_dual_source_blend.cpp`): output 0
     color is the source term premultiplied in the shader, or the destination factor itself when
     there is no source term, and a destination factor that reads the shader moves to output 0
     alpha. That is exact for scalar destination factors and for a lone color factor; with four
     components for five values, a per-component destination factor next to a source term
     becomes its average and an alpha source term beside it is dropped, logged per shader
     variant. `d3d11_draw` blends with a dual-source alpha factor and a color factor.
   - Done (2026-12-16): buffer view offsets. The Maleoon's texel and storage buffer offset
     alignment is 256 bytes (`tests/vkcaps`), so raw buffers become texel buffers and a view at
     a smaller offset read from the aligned-down start (`d3d11_draw`: a raw load inside a view at
     byte 128 read dword 4). Where `minTexelBufferOffsetAlignment` exceeds a dword, D3D11 buffer
     SRVs and UAVs (`DxvkBufferViewKey::shaderOffset`) start at the aligned offset below their
     own, `DxvkDevice::getTexelBufferElementOffset` gives the elements in between, the context
     writes that count as a 16-bit push data word per binding, and shaders add it to each texel
     buffer address and subtract it from the size query (`rewriteTexelBufferOffsets`, sharing the
     sampler indices' push word tables); the clear shader adds it to its offset. A stage whose
     push data cannot hold the words logs it and reads from the aligned start. DXVK's own copy
     shaders still create texel buffer views at the copy's offset. `dxvk.bufferOffsetAlignment`
     reports a coarser alignment: on RADV with 256 and the descriptor heap and buffer hidden,
     `d3d11_draw` passes under the validation layer and fails the view checks when the context
     writes zero instead; on the tablet it passes every check.
   - Done (2026-12-16): without `textureCompressionBC`, BC images hold decoded texels
     (`getBcDecodedFormat`: RGBA8, R8 or RG8, UNORM, SNORM or sRGB as the BC format is, and
     RGBA16F for BC6H) and keep
     the BC format as `DxvkImageCreateInfo::dataFormat`. The adapter decides it
     (`DxvkAdapter::getDecodedImageFormat`) and answers format queries for the decoded format,
     limited to sampling and copies; `DxvkDevice::createImage` makes the image, and views of
     BC formats take the decoded format. Uploads of BC data are not buffer-copy compatible with
     a decoded image, so they take the framebuffer copy, whose pixel shader reads the block for
     its texel and decodes it (`DxvkBcDecoder`). Reading a decoded image back to a buffer is
     refused with an error. The BC6H and BC7 partition, anchor and mode tables come from
     bcdec (Unlicense). `d3d11_draw` reads a BC1 four-color and transparent block, a BC3
     alpha block, a BC4 block, a random block of every BC7 mode and of every BC6H mode
     (unsigned and signed, plus a reserved mode) back as texels against bcdec's decode; on
     RADV with the feature and with it hidden, and on the tablet, every block matches, and
     reading BC6H as signed when it is unsigned fails every BC6H check.
   - Done (2026-12-24): the Maleoon 910 samples BC1, BC2 and BC3 right though its driver reports none
     (`tests/vkcaps`), so those images are used as they are. `DxvkAdapter::getUnreportedFormatPeer` names the
     device and the ETC2 format whose features and limits stand in for the driver's missing answer.
   - Done (2026-12-24): without BC but with `textureCompressionASTC_LDR`, a 2D BC7 image is an ASTC 4x4 image
     (`getBcAstcFormat`), which takes the memory of BC7 instead of four times that. An upload runs a compute
     shader (`DxvkMetaBcToAstcCopy`, `DxvkContext::copyBufferToImageAstc`) whose workgroups of 64 encode sixteen blocks
     each, so that they fill a subgroup. The four invocations of a block each decode four texels (`DxvkBcDecoder`) and try
     one of four encodings (`DxvkAstcEncoder`: one line, two partitions or two weight planes). Which four depends on
     whether the block has alpha or a partition, and the partition and the second plane are those of the BC7 block. All
     four then pack the one with the least error into a buffer that is copied into the image. Blocks of one color are exact.
     Eight encodings that are the same for all blocks gained 0.4 dB for twice the work.
     The shader has loops (`DxvkBuiltInShader::emitLoop`): written out it had 8500 instructions, which the Maleoon's
     compiler took 10 to 18 s for at every start and ran 17 times slower than the loops.
     Zero is not a valid ASTC block, so a new image is filled with transparent void extents. 3D images and the other BC
     formats are still decoded, and reading back is still refused.
     `d3d11_bc7` checks uploads, mips below 4x4, partial updates, copies and sRGB views, and prints the PSNR for a file of
     blocks. Over 150 Hades textures it is 46.3 dB (38.9 dB for the worst one, 40.9 dB for blocks with alpha and 43.6 dB
     for opaque ones without those of one color; a BC3-class encoder gets 37.0 dB and 35.0 dB on the same blocks).
     On the tablet the pixels are the same, all checks pass, 134,912 blocks that are not of one color take 57 to 152 ms
     of GPU time as its clock changes, and the first upload with its compile 0.3 to 1.2 s. Hades' menu, which ended openSU when it loaded
     (available memory went from 6.5 GB to 0.8 GB in ten seconds), loads and leaves 3.5 GB available at its lowest
     (2026-12-25). A room in the game is not tried yet.
     To run it on a desktop: RADV offers ASTC with `vk_require_astc=true`, and `dxvk.hideFeatures =
     textureCompressionBC` hides BC. RADV emulates ASTC and ignores the format of an sRGB view of a UNORM image, so that
     one check fails there.
   - Done (2026-12-24): typeless BC textures without BC support take sRGB views (they were refused), and a copy from an
     uncompressed texture into a BC one decodes or encodes the blocks (they were copied as texels). Uploads that decode in a
     pixel shader read texel buffers at the 256-byte alignment the Maleoon needs, which
     small mips got wrong (`d3d11_bc7` with ASTC hidden passes on the tablet).

On 2026-12-15, after these steps, DXVK on the tablet names what is still missing:

    dualSrcBlend, shaderInt64, textureCompressionBC, dynamicRendering, extendedDynamicState,
    extendedDynamicState2, robustBufferAccess2, nullDescriptor

Extended dynamic state 1 and 2, dynamic rendering, `shaderInt64`, `nullDescriptor`,
`robustBufferAccess2`, `dualSrcBlend` and BC1 to BC7 have since been done (above). On
2026-12-15 DXVK accepts the Maleoon: `d3d11_clear` clears and reads back on the tablet, and
`d3d11_draw` passes there except one check (the buffer view offset, done since), and skips the viewport index test, which D3D11 refuses
on a device without the feature. Left for this step:

- Storage image writes without a format: the device has neither
  `shaderStorageImageWriteWithoutFormat` nor `VK_KHR_format_feature_flags2`, and built-in shaders
  write storage images declared without one (validation layer, `VUID-RuntimeSpirv-apiVersion-07954`).
  The fork enables both features where a device has them (the Adreno 722 does). On 2026-12-16
  `d3d11_draw` stores to an RGBA8 image and typed buffer from a shader that declares no format,
  clears the image as a UAV and runs `GenerateMips`, and the tablet writes every texel right, so
  no picture shows this gap yet; it stays a validation error. A fallback needs the format in
  each shader: game shaders compiled per bound UAV format (a pipeline variant whenever a format
  changes), built-in shaders with the formats they know, and another path where SPIR-V has no
  storage format, such as BGRA8. Not started; a defect that shows on the device decides it.
- Hades (D3D11) through Wine with the fork: it draws its menu on the tablet since 2026-12-16
  (`docs/issues/hades-black-on-dxvk-fork.md`), and the MaliBridge layer, the Wine
  `WINE_VULKAN_LAYER` hook and the DXVK 1.10.3 route are gone since.

Done since: built-in shaders take the device's SPIR-V version (1.5 on Vulkan 1.2), demote and
shared memory zeroing like game shaders (`getDeviceSpirvOptions`), and the presenter picks
inherited composite alpha where opaque is not offered. Snakebird (D3D9) draws its menu through the
fork on the tablet with no layer (2026-12-15). Also on 2026-12-15: devices without
`VK_KHR_copy_commands2` (Vulkan 1.2) get Vulkan 1.0 copy, blit and resolve commands (Hades crashed
on a null `vkCmdCopyBufferToImage2`), and without `maintenance4` a pixel shader's inputs are widened
to the vertex outputs' vector sizes (`VUID-RuntimeSpirv-maintenance4-06817` in Hades;
`d3d11_draw`'s interface check passes on RADV with `maintenance4` hidden and shown). On
2026-12-16: shaders carry no debug names, since the Maleoon's compiler links a vertex input to the
output of the same name (`d3d11_draw`'s sprite test, Hades' vertex layout and shader). Without
`nullDescriptor` the presenter binds the unbound resources' zeroed views for an absent gamma ramp,
HUD or cursor (`VUID-vkCmdDraw-None-08114`), those views are described in the layout their images
stay in, and the unbound buffer takes transform feedback usage only with the extension; a Hades run
on the tablet under the validation layer leaves only the `VK_FORMAT_A8_UNORM` format query and
`vkQueueSubmit2-semaphore-03868`. Both are addressed since: without swapchain present fences the
presenter takes each present semaphore by swap image, which is free again once that image is
re-acquired, and formats that need `maintenance5` report no features without it, so DXGI maps
`A8_UNORM` to `R8_UNORM` without querying it. The PC bench under Wine with the validation layer
and `swapchainMaintenance1` hidden logs no message; the tablet check waits for its screen.

The tablet refuses the device until every step is in, so a step in 3 or 4 cannot draw there on
its own: each is first proven drawing on a desktop driver (RADV here) with the feature it replaces
hidden by `dxvk.hideFeatures` (a comma list of the names DXVK logs), the fallback still chosen
from the reported features, then on the tablet once the device qualifies. On RADV each step runs
`tests/dxvk-native/d3d11_draw.cpp` with and without the feature hidden (with the features that
depend on it, such as `graphicsPipelineLibrary`, hidden too while the step is half done), under the Khronos
validation layer with synchronization validation and `dxvk.numCompilerThreads = 1`, and must pass
with no validation message; on the tablet DXVK's list of missing features must get shorter. The
validation layer (Fedora's) crashes now and then inside its SPIR-V parsing while DXVK compiles
pipelines on several threads; the same run passes when repeated, with or without the step.

`tests/dxvk-native/d3d11_clear.cpp` checks each step on the tablet without Wine: the fork built
as DXVK native for `aarch64-linux-android31` with the NDK (meson cross file with
`system = 'android'`, `-Dnative_wayland=enabled` and the other WSIs disabled; the Wayland WSI is
header-only and makes the factory), run from `/data/local/tmp` with `DXVK_WSI_DRIVER=Wayland`.
It clears a render target and reads one pixel back, and DXVK logs why a device is refused (set
`HOME` to a writable directory; DXVK keeps its shader cache under it). `d3d11_draw.cpp` draws
known scenes and checks pixels; the scenes are listed at the top of the file. Its shaders are DXBC compiled from `d3d11_draw.hlsl` and
`d3d11_compute.hlsl` by `gen_shaders.py` (vkd3d-compiler from the `mingw64-vkd3d` package, run
through Wine); set `DXVK_LOG_PATH=none` or DXVK writes its logs into the working directory.
`tests/vk-interface/vk_interface.cpp` draws with plain Vulkan and no DXVK (built with
`-lvulkan`, for Android with `-static-libstdc++`); its GLSL stages go through the same
`gen_shaders.py`, which writes each stage named and stripped of debug names.

## Proof

A D3D11 game with BC textures draws the same frames as DXVK on a desktop driver at a per-frame
cost no higher (`perf-units`), on a Vulkan 1.3 Android device (the HONOR 600's Adreno vendor
driver), then on each driver a fallback targets.
