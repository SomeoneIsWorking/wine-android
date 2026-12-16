# Zuma's Revenge gets the pointer at the wrong place on the tablet

Reported by the user on 2026-12-16, on the MatePad (BKY-W09): in Zuma's Revenge the mouse
position is wrong.

Likely the same cause as `zuma-small-window.md`: touch and pointer positions must go through the
same scale and offset as the picture. Not traced yet.
