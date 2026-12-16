# Zuma's Revenge runs on the tablet without a visible window

Seen on 2026-12-16 on the MatePad (BKY-W09) after the `bass.dll` fix (`docs/issues/zuma-petite-smc.md`),
with `launch zumas-revenge dxvk` and FEX's default settings (`scratch/zumas-revenge/fexfix-170520`).

Observed: after 100 s the screen shows only the `c:\winestart.cmd` console on the desktop.
`popcapgame1.exe` is alive with 24 threads; its main thread uses one core (103%), `wined3d_cs`
18%, and two `wine_dsound_mix` threads run. fumarole's log shows it signed in, served
`SteamClient008`, and answered `RequestCurrentStats` 9 s after load.

Expected: the title screen ("Click to continue"), as on Fedora under wine-staging 11.23.

Not traced yet. The `wined3d_cs` thread says the game draws through wined3d rather than the DXVK
fork's `d3d9`, which fits PopCap's framework drawing through DirectDraw 7; the busy main thread may
be its normal frame loop drawing into a window the wineandroid driver does not show. Next: one run
with `WINEDEBUG=+ddraw,+win` (to see which API it draws through and whether its top-level window is
created, shown and sized) before any change.
