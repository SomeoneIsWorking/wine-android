# DirectDraw colour fills are lost on wined3d's Vulkan renderer

Seen on 2026-12-16 on Fedora (RADV, RX 6700 XT) with `tests/ddraw-front` under `d3d-host`
(`renderer=vulkan`), with both the fork's wined3d and the host's upstream wine-staging 11.23.

Observed: after `Blt(DDBLT_COLORFILL)` of red into the left half of a 320x240 off-screen surface,
locking the surface reads 0 there, and the window shows that half black. The right half,
written through a lock, reads back and shows blue. Under `renderer=gl` both halves are right.
x86 and x64 builds behave the same.

Expected: the fill colour, as under GL and on Windows.

Trace (`WINEDEBUG=+d3d`): the fill reaches `vk_blitter_clear_rendertargets` as an immediate clear of
one attachment (a render pass with a clear load op over the rect) and no error is logged; the
lock then downloads the texture and gets zeros.

Related: d3d9 `visual`'s `fp_special_test` fails a different set of checks from run to run, each
reading the colour of another of its draws, with and without the front-buffer change.

Not traced further. Next step: one run with `VK_LAYER_KHRONOS_validation` on `ddraw_front.exe`.
