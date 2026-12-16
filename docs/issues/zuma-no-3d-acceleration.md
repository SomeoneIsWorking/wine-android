---
id: "0015"
title: 'Zuma''s Revenge says 3-D acceleration and Hi-Res are not supported on the tablet'
status: investigating
created: 2026-12-16
---

# Zuma's Revenge says 3-D acceleration and Hi-Res are not supported on the tablet

Reported by the user on 2026-12-16, on the MatePad (BKY-W09): the game says high resolution and
3D acceleration are not supported. The user wants it fixed within DXVK.

Seen in `scratch/zumas-revenge/tap-183913`: in the game's options, 3-D Acceleration and Hi-Res
(1920x1200) are off.

PopCap's framework renders through DirectDraw 7 and Direct3D 7 and runs its own Direct3D test at
startup, which sets those options. The game runs on wined3d because upstream DXVK has no D3D7.
Not traced yet: which check fails (caps, device creation or a texture format).

On the tablet `HKCU\Software\SteamPopCap\ZumasRevenge\Test3D` holds `FailureReason` "Alpha blend
Not Supported", written at 16:20 on 2026-12-16 by the first run and not rewritten by later ones.
The Mac runner showed the same reason under wined3d (openSU issues 254 and 273). The failure itself is tracked in `wined3d-vk-test3d-alpha-blend.md`. The fix is
planned as DirectDraw and Direct3D 7 in the DXVK fork (`docs/plans/dxvk-ddraw.md`).

The user, 2026-12-16, same tablet and game: the ball animations do not play; balls do not roll and
nothing rotates.

## Fedora A/B on wined3d's Vulkan renderer

`game-host zumas-revenge LABEL --renderer vulkan --fork-d3d` on Fedora (RX 6700 XT), with the fork's
ddraw, d3d9 and wined3d, reached level 1 of Adventure through clicks
(`scratch/game-host/vk-fork-roll-192212`, frames 2 s apart):

- Test3D fails here too with "Alpha blend Not Supported", so the game runs its software DirectDraw
  path as on the tablet. This Wine's own wined3d (11.23 Staging) on Vulkan fails the same way, and
  on OpenGL it passes: the failure follows wined3d's Vulkan renderer, not the tablet's GPU.
- In that software path the chain advances, shots fly and match, and the frog turns to the cursor.
  The balls never roll: every ball face stays upright wherever it is on the track. So missing ball
  rolling is the software path's design, and the fix is 3-D mode (the DXVK ddraw/D3D7 plan).
- This Wine's own wined3d on Vulkan shows nothing past the launcher (`wined3d_texture_vk_prepare_location
  Unhandled location WINED3D_LOCATION_DRAWABLE`); the fork's front-buffer fix is what makes the
  software path visible.

Open: whether the frog turns on the tablet. It does on Fedora in the same path.
