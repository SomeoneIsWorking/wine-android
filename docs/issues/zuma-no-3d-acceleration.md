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
The Mac runner showed the same reason under wined3d (openSU issues 254 and 273). The fix is
planned as DirectDraw and Direct3D 7 in the DXVK fork (`docs/plans/dxvk-ddraw.md`).

The user, 2026-12-16, same tablet and game: the ball animations do not play; balls do not roll and
nothing rotates. Likely the same root: with Test3D failed the game draws with PopCap's software
DirectDraw path. To check in the proof run with 3-D on: balls rolling and the frog turning. If they
are still missing with 3-D on, it is traced as its own issue.
