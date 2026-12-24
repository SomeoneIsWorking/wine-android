---
id: "0015"
title: 'Zuma''s Revenge says 3-D acceleration and Hi-Res are not supported on the tablet'
status: resolved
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

`game-host zumas-revenge LABEL --renderer vulkan --d3d wined3d-fork` on Fedora (RX 6700 XT), with the fork's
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

The user confirmed on 2026-12-16 (relayed) that the frog turns on the tablet too, so the tablet matches
Fedora's software path and nothing tablet-specific is left to trace.

## DXVK's DirectDraw on Fedora

With the DXVK fork's ddraw, d3d8 and d3d9 (`game-host zumas-revenge LABEL --renderer vulkan --d3d
dxvk`, RX 6700 XT), on 2026-12-16:

- Test3D passes: `FailureReason` and `Warning` are empty, and the options show 3-D Acceleration on.
- Hi-Res set on starts in 1920x1200 and stays on (`scratch/game-host/dxvk-hires6-200640`).
- Level 1 of Adventure in Hi-Res (`scratch/game-host/dxvk-roll-200756`, frames 4 s apart): the
  chain advances and the balls roll, their faces turning as they move, which the software path never
  shows.

What decides Hi-Res, from `popcapgame1.exe` and the game's `compat.cfg`:

- 0x5bc280 accepts the card when the adapter's `Driver`, looked up in System32, is dated 2002 or
  later, or when the description holds "nvidia", "radeon" or "ati ". DXVK named vendor DLLs
  (`aticfx32.dll` and others) that do not exist there; the fork now reports `vulkan-1.dll`, the
  loader DXVK runs on. A Mali description holds none of those words, so the tablet needs the file.
- The options' "Hi-Res mode is not recommended" question comes from `compat.cfg`
  `GetAppDefaultRes`: 1200 only for an NVIDIA or ATI vendor ID, 768 MB of RAM, a screen 1000 pixels
  high and 92 MB of video memory. The tablet's ARM vendor ID makes the game ask; answering yes turns
  Hi-Res on.
- The question on Fedora came from the host harness, not from DXVK: the game-host prefix carried a
  leftover 1024x768 virtual desktop, and the registry writes before a run started the prefix's
  session on this machine's display. `game-host` now ends that session before starting Gamescope.

## First tablet run on DXVK

2026-12-16, MatePad (BKY-W09), `scratch/zumas-revenge/dxvk-201506`: the game loads through DXVK's
ddraw (DirectDraw compatibility mode, an 800x600 swapchain), but the screen stays black 90 s
in. DXVK failed two fixed-function pipelines with `VK_ERROR_OUT_OF_HOST_MEMORY` on the Maleoon 910.

Cause: DXVK's fixed-function vertex shader (`src/d3d9/shaders/d3d9_fixed_function_vert.vert`)
declares 18 inputs, locations 0 to 17. `D3D9DeviceEx::BindInputLayout` feeds the ones the
declaration lacks from a null binding at index 16 (`NullStreamIdx`). The Maleoon reports
`maxVertexInputAttributes` 16 and `maxVertexInputBindings` 16 (`cmd gpu vkjson`), the Vulkan
minimums, so every fixed-function pipeline breaks both limits. Desktop GPUs allow 29 or more.

DXVK already reports the Maleoon (vendor 0x19e5) as an AMD Radeon RX 6700 XT (0x1002, 0x73df):
upstream hides vendors other than AMD, NVIDIA and Intel. The game's start-up `compat.cfg` check
still logs `isHiResHardware = false`, because at that point the vendor comes from Wine's
`EnumDisplayDevicesA` device ID, not from Direct3D.

## DXVK fork on the tablet, 2026-12-16

The fork's d3d9 fixed-function path needed 18 vertex attributes and a 17th binding for absent
inputs; the Maleoon 910 has 16 of each, so every fixed-function pipeline failed. DXVK fork 6d71a46f
moves the two tweening inputs last, drops them (and `D3DVTXPCAPS_TWEENING`) on devices with 16
attributes, and leaves absent inputs to the pipeline compile, which reads them as zero; the null
stream stays only where pipeline libraries need it. On the tablet no pipeline errors remain. Fedora
is unchanged: Hi-Res level 1 rolls its balls (`scratch/game-host/ff16-roll-202441`), and with
pipeline libraries off the title screen draws (`sw-nogpl-204852`).

The game's window landed at 213x160 under DXVK (DPI-aware process, 360 system DPI); Wine fork
cb9aa51c4d6 runs an application-set mode at the setter's DPI, and the window is now 800x600 and
fills the screen. The screen still shows white during and after the load.

## 3-D mode on the tablet, 2026-12-22

`launch zumas-revenge dxvk --reg 'Software\SteamPopCap\ZumasRevenge' Is3D 1` on the MatePad
(BKY-W09), Wine fork cb9aa51c4d6, DXVK fork 6d71a46f: the game takes a 2800x1840 swapchain, and the
title, main menu, map and level 1 of Adventure draw right. The black and white screens belonged to
the software path under DXVK. In level 1 SurfaceFlinger counted 914 frames in 15 s, 911 of 914 at
16 ms, none missed; the main thread used 70 % of a core.

Left: Hi-Res (`isHiResHardware` is still false; the Hi-Res question was not opened), and a new
prefix choosing 3-D by itself, since this one had `Is3D` 0 saved from the wined3d runs.

## Hi-Res does not stay on, 2026-12-22

Reported by the user on the MatePad, in 3-D mode: turning Hi-Res on is undone by the game, and it
should work. Read from the tablet straight after, the game still running (pid 7370, no relaunch):
the registry holds `HiRes` 1, `PreHiRes` 0, `Pre3D` 1, `NeedsConfirmation` 1 and `PreferredWidth` -1,
while the options screen shows 3-D Acceleration on and Hi-Res off. DXVK made a second 2800x1840
swapchain with no pipeline errors. The start-up log line is `isHiResHardware = false`. On Fedora
Hi-Res stays on.

### Cause and fix, 2026-12-22

`popcapgame1.exe` keeps Hi-Res in two registry keys. Its start-up (0x47a860) reads and saves `HiRes`
under the key it is built with, `Software\PopCap\ZumasRevenge`, and falls back to `compat.cfg`
`GetAppDefaultRes` when the value is missing. `properties/partner.xml`, read later, moves its settings
to `Software\SteamPopCap\ZumasRevenge`, and the options screen (0x487710) writes `HiRes` there. The
options then restart the game inside the same process, and that start reads the first key again. So
the choice in the options is never read. It is a bug of the game's Steam edition, not of the tablet:
on Fedora, where the first key held 1, turning Hi-Res off came back on
(`scratch/game-host/hires-toggle-155640`). `NeedsConfirmation` plays no part: the game writes it and
never reads it.

Since 2026-12-24 fumarole's launcher makes this link (`src/launcher`, from the game's `partner.xml`), and `wine.inf` in the
Wine fork has the id and the layer below, so `reg_links`, `reported_gpu`, `compat_layer` and `src/reg-link` are gone from
here. What follows is how they were found and shown.

Fix, in the game's own entry as decided by the coordinator on 2026-12-22: `reg_links` in
`tools/wine_android/games.py` lists HKCU keys that become registry links (`REG_LINK`) before a start,
and `src/reg-link` makes them. A plain key is merged into the target first and the target's values
win. For Zuma, `Software\PopCap\ZumasRevenge` links to `Software\SteamPopCap\ZumasRevenge`.

Shown on Fedora (`scratch/game-host/hires-link2-161230`): from Hi-Res off, turning it on in the
options restarts the game with Hi-Res on, and turning it off restarts it with Hi-Res off.

On the tablet Hi-Res itself works: with `HiRes` 1 in the first key the game loaded in Hi-Res and its
options show Hi-Res and 3-D Acceleration on (`scratch/hires-tablet`, 16:05). That run set the value,
not the link.

The link on the tablet, 2026-12-22: turning Hi-Res off in the options restarted the game without it, and
it stayed off after a fresh start. Turning it on restarted the game in Hi-Res, and after quitting from the
game's menu a fresh start came up in Hi-Res, with Hi-Res and 3-D Acceleration lit in the options
(`scratch/tablet2`). It was left on.

With `ReportedGpu` 1002:73df for `popcapgame1.exe` (plan 0016) the game's start-up logs
`isHiResHardware = true` on the tablet; it was false before. Its options still asked whether to turn on
Hi-Res although it is not recommended.

### A new prefix, 2026-12-22

The rest of `GetAppDefaultRes` wants a screen 1000 pixels high, read with `GetSystemMetrics` (0x679b06). The
game is not DPI-aware, so at the tablet's 360 DPI it is told 746x490, as Windows would tell it. Windows'
own override fixes that: the compatibility layer `~ HIGHDPIAWARE` for `popcapgame1.exe`, set by
`compat_layer` in the game's entry in `games.py`.

Shown on the tablet with all of `Software\SteamPopCap` set aside, as a new prefix has it: the game's
Direct3D test passes and it chooses 3-D by itself; without the layer it chose 800x600, with it Hi-Res, both
lit in its options, which no longer ask before turning Hi-Res on. That first Hi-Res load took 146838 ms. The user's settings were put back afterwards.
