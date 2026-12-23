---
id: "0021"
title: "DirectDraw games drawn by the GPU, in Hi-Res, at the tablet's resolution"
status: in-progress
created: 2026-12-23
---

# DirectDraw games drawn by the GPU, in Hi-Res, at the tablet's resolution

Goal set by the user on 2026-12-23, for the MatePad BKY-W09, next after Hades
(`docs/plans/hades-1080p60.md`): games of the DirectDraw era, such as Zuma Deluxe and Zuma's
Revenge, render in hardware, with their high-resolution graphics, and reach the screen at a high
output resolution.

## To show for each game, on the tablet

- It draws through the GPU (ddraw, d3d8 or d3d9 over Vulkan), not GDI or a software path.
- Its own 3-D acceleration and Hi-Res choices, where it has them, hold in a prefix made fresh.
- Its picture fills the panel cleanly.

| Game | On the GPU | 3-D and Hi-Res in a fresh prefix | Fills the panel |
|---|---|---|---|
| Zuma's Revenge | seen 2026-12-22, to check again | seen 2026-12-22, to check again | to check |
| Zuma Deluxe | on a PC; tablet to check | no Hi-Res mode; 3-D on a PC, tablet to check | to check |

Part of this: `docs/issues/wined3d-vk-test3d-alpha-blend.md`, `docs/issues/zuma-no-audio.md`.

## Zuma Deluxe

Seen on a PC on 2026-12-23 (`game-host zuma-deluxe --d3d dxvk`, a new settings folder for the game, RX 6700 XT): the
wrapper runs the game from `C:\ProgramData\PopCap Games\Zuma`, it makes a Direct3D 7 device through the DXVK fork's
`ddraw.dll`, and its title screen is drawn whole and centred at the screen's full height. Its options show Fullscreen and 3-D Hardware
Acceleration on by themselves, and level 1-1 plays with every ball, shadow and effect drawn. Its graphics are made for 640x480 and it
has no Hi-Res mode, so on the tablet they are enlarged 3.8 times; how it scales there is still to be seen.
Without an account (`--offline`) it stays at its trial window.
