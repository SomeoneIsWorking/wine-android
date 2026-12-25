---
id: "0029"
title: 'A game minimised by another program stays a small still picture'
status: open
created: 2026-12-25
---

# A game minimised by another program stays a small still picture

Seen on the MatePad (BKY-W09) on 2026-12-25 with Wine for Android 11.22-5 and LIMBO (Direct3D 9, full screen).

- Input: start LIMBO, wait for its title, then start a second Windows program on the same desktop that opens a window
  (openSU's `tests/file_requests/windows`, `browse-w`) and let it end.
- Expected: LIMBO's title fills the screen again.
- Observed: from the moment the program's window opens, LIMBO is a picture about 120 pixels wide in the top left corner. It
  was still so 10 s after the program ended. Three pictures were identical, while the title moves when nothing disturbs it.

A program that asks from its own window was not tried: the game then stays the active program.

Cause, from the code and not yet confirmed by a trace: a full-screen Direct3D 9 game minimises itself when another program becomes
active. When that one ends, `win32u/window.c:activate_other_window` passes over minimised windows, so nothing becomes active.
On Windows the player restores the game from the taskbar; Android has none.

Next: a small full-screen Direct3D 9 program and a second one that opens and closes a window, then a fix where the last
minimised window is restored when no other can be activated. `ANDROID_ShowWindow` means to keep minimised windows off the
screen, so why the picture shows at all is to be found as well.

Fix (2026-12-25): `wineandroid.drv` remembers the window minimised last, and restores it once the window shown over it is gone
and nothing else is shown (`minimized.h`, checked by `check minimized-windows`). A minimised window's small picture is no
longer drawn. Not yet seen on a device.
