# Zuma's Revenge is laggy on the tablet

Reported by the user on 2026-12-16, looking at the MatePad (BKY-W09): Zuma's Revenge runs, but
lags.

Not measured yet. Suspect to check first: the front-buffer path (`zuma-no-window.md`) presents
the swap chain on every write to the front buffer, with swap interval 0.
