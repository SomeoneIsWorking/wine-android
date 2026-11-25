# DXVK on the Maleoon 910 through MaliBridge's feature emulation

DXVK refuses the Maleoon 910 because the driver has no `textureCompressionBC`, `robustness2` or
`dualSrcBlend`. [MaliBridge](https://github.com/ASEbrahim/MaliBridge) (GPL-3.0, the Mali add-on
for DroidDeck) makes up for exactly these on Mali vendor drivers:

- BC1-BC7: images are created decoded, or transcoded to ETC2/EAC/ASTC where the GPU samples them,
  and every upload becomes a compute decode (`server/server_emu_bcn.c`, `shaders/bc_decode.comp`).
- `nullDescriptor` / `robustness2`: `server/server_nulldesc.c`.
- Missing features are reported as present and stripped from `vkCreateDevice`, with wrappers in the
  device's dispatch table (`server/server_emu.c`); `layer/` runs the same code as an in-process
  Vulkan layer instead of DroidDeck's socket bridge.

Plan:

1. Pin MaliBridge as a submodule (GPL-3.0: built into the host app, never copied into this repo).
2. Build `layer/` for `aarch64-linux-android` and load it under `winevulkan` in the test host.
3. Check its probe and self-test on the Maleoon; the profiles in `host/profiles/` are keyed to Mali
   driver versions, so the Maleoon needs its own.
4. Run DXVK's D3D11 on Snakebird, then a D3D11 game that uses BC textures.

DroidDeck itself (GPL-3.0) runs a glibc Linux runtime with Turnip on Adreno 730+, which this
tablet cannot use; only the feature emulation applies here.
