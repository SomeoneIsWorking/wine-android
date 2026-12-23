---
id: "0021"
title: "DirectDraw games drawn by the GPU, in Hi-Res, at the tablet's resolution"
status: planned
created: 2026-12-23
---

# DirectDraw games drawn by the GPU, in Hi-Res, at the tablet's resolution

Goal set by the user on 2026-12-23, for the MatePad BKY-W09, next after Hades
(`docs/plans/hades-1080p120.md`): games of the DirectDraw era, such as Zuma Deluxe and Zuma's
Revenge, render in hardware, with their high-resolution graphics, and reach the screen at a high
output resolution.

## To show for each game, on the tablet

- It draws through the GPU (ddraw, d3d8 or d3d9 over Vulkan), not GDI or a software path.
- Its own 3-D acceleration and Hi-Res choices, where it has them, hold in a prefix made fresh.
- Its picture fills the panel cleanly.

| Game | On the GPU | 3-D and Hi-Res in a fresh prefix | Fills the panel |
|---|---|---|---|
| Zuma's Revenge | seen 2026-12-22, to check again | seen 2026-12-22, to check again | to check |
| Zuma Deluxe | to check | to check | to check |

Part of this: `docs/issues/wined3d-vk-test3d-alpha-blend.md`, `docs/issues/zuma-no-audio.md`.
