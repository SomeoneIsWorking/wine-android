---
id: "0013"
title: 'Zuma''s Revenge gets the pointer at the wrong place on the tablet'
status: resolved
created: 2026-12-16
---

# Zuma's Revenge gets the pointer at the wrong place on the tablet (fixed)

Reported by the user on 2026-12-16, on the MatePad (BKY-W09): in Zuma's Revenge the mouse
position is wrong.

Cause: the system DPI is the tablet's 360. The game is DPI-unaware, so in its 800x600 mode win32u
gave it a 213x160 desktop and divided every pointer position by 3.75, while the game draws its
800x600 swap chain over the whole window. In `fills-182421` a touch at (510,450) drew the game's
cursor at about (136,124).

Fix in the fork (`win32u: Run an application-set virtual desktop mode at 100% scale.`):
`add_virtual_source` gives the virtual source 96 dpi while its mode differs from the desktop's
initial size, as Windows offers only 100% at such modes. The game's window is now 800x600 in its
own coordinates, and the scale to the screen is the one View transform of `zuma-small-window.md`.

Shown on 2026-12-16 (`scratch/zumas-revenge/tap-183913`): `input tap 2100 460` reached Wine as
`pos 628,150`, which is (2100-173.3)/3.0667 and 460/3.0667. The frame shows the game's cursor at
the tapped spot. The user confirmed the mouse on the tablet.

Replaced on 2026-12-25: the desktop itself now runs at 96 dpi (`wineandroid: Run a desktop of its own size at 100%
scale.`), so a mode needs no scale of its own. The earlier fix gave DPI-aware LIMBO a 7200x4050 screen, which it asked
for as its mode and crashed. `tests/desktop-scale` on the MatePad: every awareness sees the mode's size, at 1920x1080
and at 800x600.
