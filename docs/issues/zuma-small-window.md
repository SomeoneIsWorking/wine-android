---
id: "0012"
title: 'Zuma''s Revenge shows small in a corner of the tablet''s screen'
status: resolved
created: 2026-12-16
---

# Zuma's Revenge shows small in a corner of the tablet's screen (fixed)

Reported by the user on 2026-12-16, looking at the MatePad (BKY-W09): Zuma's Revenge shows, but
small.

Observed in `scratch/zumas-revenge/fills-182421`: the game's 800x600 picture sat at the top-left of
the 2800x1840 screen; the rest was the desktop's grey.

Cause: the game sets an 800x600 display mode. The activity runs explorer as a virtual desktop
(`/desktop=shell,WxH,android`), and win32u applies a mode change on a virtual desktop by resizing
the desktop window (`dlls/win32u/sysparams.c:add_virtual_source` exposes its modes as physical
ones). The Android screen cannot resize, so `WineActivity` showed the 800x600 desktop 1:1 in the
corner of its 2800x1840 view.

Fix in the fork (`wineandroid: Fit a desktop resized by a mode change to the screen.`):
`WineActivity.TopView.fit_desktop` scales the desktop view to fit, centred, with a View transform,
whenever the desktop or the screen changes size. Android dispatches touch and pointer events
through the same transform (`zuma-pointer-offset.md`).

Shown on 2026-12-16 (`scratch/zumas-revenge/fit-183846`): the log says `desktop 800x600 fit to
2800x1840 scale 3.0667`, and the frame shows the game filling the height with bars left and right.
The user confirmed the screen on the tablet.
