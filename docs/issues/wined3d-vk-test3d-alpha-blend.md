---
id: "0018"
title: "PopCap's Test3D fails with 'Alpha blend Not Supported' on wined3d's Vulkan renderer"
status: wontfix
created: 2026-12-16
---

# PopCap's Test3D fails with "Alpha blend Not Supported" on wined3d's Vulkan renderer

Seen on 2026-12-16 with Zuma's Revenge: its startup Direct3D 7 test writes `FailureReason` "Alpha
blend Not Supported" to `HKCU\Software\SteamPopCap\ZumasRevenge\Test3D`, and the game then runs its
software DirectDraw path.

- Tablet (BKY-W09, Maleoon 910): fails, the fork's wined3d on Vulkan.
- Fedora (RX 6700 XT), `game-host --renderer vulkan`: fails with this Wine's own wined3d (11.23
  Staging) and with the fork's (`--d3d wined3d-fork`).
- Fedora with wined3d on OpenGL: passes (empty `FailureReason`).

So it follows wined3d's Vulkan renderer, not the GPU. Not traced: which caps or readback the test's
alpha-blend check reads (in `popcapgame1.exe`).

Closed on 2026-12-23: DirectDraw games are started with the DXVK fork's `ddraw`, `d3d8` and `d3d9`
(`docs/plans/dxvk-ddraw.md`), where the test passes and 3-D Acceleration is on
(`docs/issues/zuma-no-3d-acceleration.md`). wined3d stays the other choice of `launch`; a game that needs it
and fails this test opens this again.
