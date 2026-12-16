---
id: "0011"
title: 'DirectDraw colour fills are lost on wined3d''s Vulkan renderer'
status: resolved
created: 2026-12-16
---

# DirectDraw colour fills are lost on wined3d's Vulkan renderer (fixed)

Seen on 2026-12-16 on Fedora (RADV, RX 6700 XT) with `tests/ddraw-front` under `d3d-host`
(`renderer=vulkan`), with both the fork's wined3d and the host's upstream wine-staging 11.23.

Observed: after `Blt(DDBLT_COLORFILL)` of red into the left half of a 320x240 off-screen surface,
locking the surface read 0 there, and the window showed that half black. The right half, written
through a lock, read back and showed blue. Under `renderer=gl` both halves were right.

Expected: the fill colour, as under GL and on Windows.

## Cause

ddraw fills every video-memory surface through a render target view
(`dlls/ddraw/surface.c:ddraw_surface_clear`). A surface without `DDSCAPS_3DDEVICE` has only the
shader-resource bind flag, so its `VkImage` has no colour-attachment usage; its view was created
with usage 0, and `dlls/wined3d/texture_vk.c:vk_blitter_clear_rendertargets` cleared it in a render
pass anyway. That is invalid Vulkan and RADV drops the clear. The validation layer reports
`VUID-VkImageViewUsageCreateInfo-usage-parameter`, `VUID-VkImageMemoryBarrier-oldLayout-01208`,
`VUID-VkFramebufferCreateInfo-pAttachments-00877` and `VUID-vkCmdBeginRenderPass-initialLayout-00895`.

## Fix

Fork commit `wined3d: Clear non-attachment render target views by upload in the Vulkan blitter.`:
`vk_blitter_clear_rendertargets` sends a view whose resource lacks `WINED3D_BIND_RENDER_TARGET` to
`vk_blitter_clear_by_upload`, which fills the clipped rect in memory with
`wined3d_resource_memory_colour_fill` and uploads it with `wined3d_texture_vk_upload_data`.
`dlls/wined3d/view.c:wined3d_render_target_view_vk_cs_init` no longer makes a usage-0 view.

`tests/ddraw-front` reads both halves back from the image and the primary and prints PASS or FAIL:
FAIL before (the image reads 0 on the left), PASS after (`0xff0000` and `0xff`), with no validation
errors. The screenshot shows the red and blue halves.

## Related: a null-buffer hazard, and `fp_special_test`

Synchronisation validation on d3d9 `visual` found 95 read-after-write hazards: wined3d's 16-byte
Vulkan null buffer is zero-filled with `vkCmdFillBuffer` at device creation and read by vertex
fetch without a barrier. Fork commit `wined3d: Make the Vulkan null buffer's zero fill visible before
it is read.` adds the barrier in `dlls/wined3d/device.c:wined3d_device_vk_create_null_resources`;
one read-after-write hazard remains (a render pass's load after a layout transition), and 77
write-after-write hazards (a render pass's clear after a layout transition).

`fp_special_test` still fails a varying set of checks: 4-6 per run in four runs after both fixes,
against 2-6 before, each reading another draw's colour. Under validation it fails only `lit`, which
fails in every run. The 77 write-after-write hazards are the remaining candidate; not traced further.

Wine's tests after both fixes (`d3d-host`): d3d9 `visual` totals 832-847 failures in four runs, d3d9
`device` the same 547, ddraw1/2/4/7 stop at the same `E_ACCESSDENIED` check as before. `ddraw2.c:1244`
(`test_coop_level_d3d_state`) fails in some runs on both the old and the new build.
