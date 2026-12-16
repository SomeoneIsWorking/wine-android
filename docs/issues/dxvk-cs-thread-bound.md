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

## Trace of the rename (2026-12-16, PC)

`D3D11ImmediateContext::MapBuffer` (`WRITE_DISCARD`) takes a `DxvkResourceAllocation` from the
context's `DxvkLocalAllocationCache` through `D3D11Buffer::DiscardSlice` and
`DxvkBuffer::allocateStorage` on the application thread: it pops the object (`m_nextCached`),
takes a reference (`m_useCount`) and reads `m_mapPtr`. The CS command then runs
`DxvkContext::invalidateBuffer`, whose `DxvkBuffer::assignStorage` stores the resource cookie into
the new object and reads its buffer info (`m_size` to `m_bufferAddress`); nothing else on the CS
thread touches the new object until the next rename hands it to the command list as the old one.

Measured as `dxvk-cs` user cycles per frame over five or six runs each (`perf record -c 200000`,
1860 frames with warm-up, x64 build tree `build/dxvk-perf`, patches in `scratch/cs-profile`):

| Variant | `dxvk-cs` cycles/frame |
|---|---|
| fork as pinned | 3.58M-3.92M |
| buffer info handed over in the CS command | 3.65M-3.76M |
| CS chunk prefetched 256 and 512 bytes ahead | 3.47M-3.76M |
| allocation objects cache-line aligned, rename fields in the first line | 3.50M-3.82M |

None moves the cost beyond the run-to-run spread. With the info handed over, the same stall moves to
the first read of the command's own data, a line the application thread also just wrote. Fill
counters (`ls_dmnd_fills_from_sys.*`) give `assignStorage` about one fill from another core's
cache and 2.5 from its own L2 per rename, too few to explain the ~900 cycles per rename the
cycle samples put there, so the samples likely gather on the first load after a stall whose cause
these counters do not show. AMD's IBS would show it but needs system-wide perf
(`kernel.perf_event_paranoid` at 0 or below), which an agent cannot set.

The aligned layout does remove the DRAM fills the rename took in the slow runs (2754 to about 50
per frame): about one run in four on the PC runs at 170-750 fps with the application thread in
`DxvkMemoryAllocator::allocateDeviceMemory` and `allocateMemory`, the allocation cache
refilling from new device memory. That mode is a separate problem.

## Next

- With `perf_event_paranoid` lowered (the user's decision: `sudo sysctl kernel.perf_event_paranoid=0`
  until the next boot), take IBS op samples of `dxvk-cs` to see what the rename waits on.
- Profile the tablet with simpleperf on the debuggable app, since FEX and ARM64EC may change the
  split; blocked by the tablet's cover popup as of 2026-12-16.
- Trace the slow mode: why the allocation cache keeps taking new device memory in some runs.
