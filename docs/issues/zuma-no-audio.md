---
id: "0017"
title: 'Zuma''s Revenge plays no sound on the tablet'
status: open
created: 2026-12-16
---

# Zuma's Revenge plays no sound on the tablet

Reported by the user on 2026-12-16, on the MatePad (BKY-W09): Zuma's Revenge has no audio. Hades
plays sound through the same AAudio driver (`dlls/wineaaudio.drv`).

Seen on the running game the same day (pid 1648, no relaunch):
- the game opened its AAudio streams through the driver: three format probes, then streams of
  48000 Hz, 2 channels, float, shared, started without error (`AAudioStream_requestStart` returned
  0, state 4, started);
- `dumpsys audio` lists two players of uid 10273, pid 1648, `state:started`, usage game, on the
  speaker; the music stream is at volume 15 of 15 and not muted.

So Android has started streams from the game. Whether they carry samples or silence is not known
yet; the next tablet run takes `+dsound,+mmdevapi` and the driver's channel to see what DirectSound
mixes and what the driver writes. bass.dll may also choose its output differently from Hades.
Owner not traced.
