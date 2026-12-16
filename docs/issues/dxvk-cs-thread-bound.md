# DXVK's CS thread bounds the D3D11 bench

On 2026-12-16 the D3D11 bench (`bench/d3d11`, `docs/plans/benchmarks.md`) is bound by `dxvk-cs`
on every machine measured: 99% of a core on the tablet at about 99 fps, 97-99% on the PC (Wine,
RADV) at about 1100 fps. The coordinator set it as the next performance target after the
validation messages.

## Profile on the PC

`perf record -e cycles:u` over one bench run under Wine, with the build tree's unstripped x64
`d3d11.dll` (`scratch/cs-profile`; perf cannot read PE symbols, so samples are mapped to the DLL's
symbol table by RVA). Share of the CS thread's samples:

- 49% `DxvkBuffer::assignStorage`, nearly all on its first loads from the new
  `DxvkResourceAllocation`: a cache miss on an allocation the application thread created for the
  draw's `Map(WRITE_DISCARD)` moments before, on another core.
- 17% RADV, 8% `updateDescriptorHeapBindings`, 8% the CS command for `PSSetShaderResources`, 2%
  the CS command for the mapped buffer's rename.

So half the thread's time is the per-draw constant buffer rename handing a freshly written
allocation object from the application thread to the CS thread, not the work done with it.

## Next

- Profile the tablet the same way (simpleperf on the debuggable app), since FEX and ARM64EC may
  change the split; the tablet's screen is covered by a systemui overlay as of 2026-12-16.
- Then trace where the allocation object is written and read (`DxvkBuffer::allocateStorage`,
  `D3D11ImmediateContext::MapBuffer`, `DxvkContext::invalidateBuffer`) before choosing a change.
