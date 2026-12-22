---
id: "0016"
title: 'DirectDraw and Direct3D 7 in the DXVK fork'
status: in-progress
created: 2026-12-16
---

# DirectDraw and Direct3D 7 in the DXVK fork

Asked by the user on 2026-12-16 (relayed by the coordinator, tablet MatePad BKY-W09 in view): add
DirectDraw and Direct3D 7 to the DXVK fork itself as a DXVK front end, so DirectDraw games such as
Zuma's Revenge run on DXVK instead of wined3d. Zuma reports 3-D acceleration and Hi-Res as
unsupported on the tablet (`docs/issues/zuma-no-3d-acceleration.md`).

## Design

`ddraw.dll` in the fork (`SomeoneIsWorking/dxvk`, branch `android`, zlib) implements `IDirectDraw`
to `IDirectDraw7`, its surfaces, palette and clipper, `IDirect3D7`, `IDirect3DDevice7` and
`IDirect3DVertexBuffer7` over DXVK's d3d9, the way DXVK's d3d8 sits on d3d9: it creates an
`IDirect3D9` and an `IDirect3DDevice9` and draws through them, with a private bridge interface
only where the public d3d9 API cannot express a DirectDraw operation.

Sources, in this order:

1. The DXMT fork's `src/ddraw` (`SomeoneIsWorking/dxmt`, branch `d3d9`). It is this project's own
   code, about 5100 lines, already implementing `IDirectDraw7`, `IDirect3DDevice7` and the clipper
   over a d3d9. Its headers say its behaviour follows Wine's LGPL ddraw. A line comparison against
   `dlls/ddraw` in the Wine fork found 2 matching lines of 5135, both single caps assignments, so it
   is not a copy. It is ported onto DXVK's d3d9: its uses of DXMT's internal d3d9 classes
   (`MTLD3D9Interface`, `MTLD3D9Device`, `MTLD3D9Surface`, `MTLD3D9SwapChain`) become d3d9 COM
   calls or the bridge.
2. d7vk and dxwrapper's Dd7to9: only where (1) lacks something, only under a permissive licence,
   with attribution.

PopCap's requirements (openSU issue 273 on the Mac):
- Test3D uses Direct3D 8, so the game's `d3d8.dll` is DXVK's.
- The Hi-Res check (`popcapgame1.exe` 0x5bc280) wants the adapter's `Driver` to be a file in
  System32 dated 2002 or later, or a description holding "nvidia", "radeon" or "ati ". DXVK's d3d9
  adapter, which d3d8 and ddraw read, reports `vulkan-1.dll`.

The game runs as `C:\ProgramData\PopCap Games\ZumasRevenge\popcapgame1.exe`, a copy PopCap's
wrapper makes, so DXVK's DLLs beside `C:\ZumasRevenge` are not in its search path; the launcher has
to place them where that process loads them.

Before the tablet run, check whether the 32-bit Wine PE, wined3d and DXVK builds use x87 maths
(mingw's i686 default). On the Mac, building them with SSE cut Zuma's Hi-Res loading under Rosetta
from 285 s to 63 s, and FEX emulates x87 slowly too.
Checked on 2026-12-16 with `llvm-objdump`: they already use SSE2. wined3d (i386) has 210 x87
instructions against 7628 SSE, ddraw 142 against 998 and DXVK's x32 d3d9 687 against 17507; the x87
left is the i386 ABI returning floats on the x87 stack. No build flag change is needed.

The user decided on 2026-12-16 (Fedora, relayed): games whose own checks want an NVIDIA or ATI
card get one reported through a list, so Zuma's Revenge stops asking about Hi-Res on the tablet.
Redirected on 2026-12-16 (relayed): the list lives in Wine's display device on Android, as a per-app
setting under Wine's `AppDefaults` registry, read where win32u fills `DeviceID`
(`dlls/win32u/sysparams.c`, from the GPU's PCI id); no hardcoded table, and only built if the
question still appears with 3-D on. The start-up check needs it with 3-D on as well: it reads
the vendor from `EnumDisplayDevices` before Direct3D is up.

Built on 2026-12-22: win32u reads the string value `ReportedGpu` ("vendor:device" in hexadecimal) from
`HKCU\Software\Wine\AppDefaults\<exe>\X11 Driver`, as its other per-app settings, and
`NtUserEnumDisplayDevices` returns that id and its name. `reported_gpu` in a game's entry in `games.py`
sets it before a start. On the tablet the game now chooses Hi-Res by itself
(`docs/issues/zuma-no-3d-acceleration.md`).

## Proof

1. On Fedora: Zuma's Revenge or a DirectDraw/Direct3D 7 test with the fork's ddraw. Done on
   2026-12-16: `tests/ddraw-front` passes, and Zuma passes Test3D, runs in Hi-Res and rolls its
   balls in level 1 (`docs/issues/zuma-no-3d-acceleration.md`).
2. One tablet run: 3-D Acceleration and Hi-Res on in the game's options, a frame, and the loading
   measurement of `docs/issues/zuma-lag.md` in the same run.

The user, 2026-12-16 (relayed): ideally no OpenGL anywhere in the path, as decided for the Mac. The
target is DirectDraw, Direct3D 7 and Direct3D 8 through DXVK on Vulkan, with OpenGL used nowhere,
tests included; comparisons on Fedora run wined3d on Vulkan, and the "3-D on" reference is this
front end once it runs.
