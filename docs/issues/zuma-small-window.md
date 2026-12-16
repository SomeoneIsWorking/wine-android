# Zuma's Revenge shows small in a corner of the tablet's screen

Reported by the user on 2026-12-16, looking at the MatePad (BKY-W09): Zuma's Revenge shows, but
small.

Observed in `scratch/zumas-revenge/fills-182421`: the game's 800x600 windowed DirectDraw output
sits at the top-left of the 2800x1840 screen; the rest is the desktop's grey.

Expected: the game fills the screen with its aspect ratio kept, as a game whose window is the
size of the display mode should look on the tablet.

Owner: not traced yet.
