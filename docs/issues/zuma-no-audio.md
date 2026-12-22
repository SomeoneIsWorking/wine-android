---
id: "0017"
title: 'Zuma''s Revenge plays no sound on the tablet'
status: investigating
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

## Cause, 2026-12-22

`dumpsys media.audio_flinger` during a run (use `grep -a`, the dump has binary bytes): both tracks
hold 1536 of 5772 frames, `Server` is 0, and AudioFlinger took them off the mixer half a second after
their start. Android starts a track only once its buffer is full.

`dlls/wineaaudio.drv/aaudio.c:aaudio_write_data` hands the device only what the client queued, and
the client's padding falls only as the device plays. DirectSound queues three times
`GetStreamLatency` (`dsound/primary.c:DSOUND_ReopenDevice`), 1536 frames, so the device never fills,
never plays, and DirectSound never adds more. Hades queues enough to fill it.

Fix: the driver fills the rest of the device's buffer with silence ahead of the client's frames
when the device has not started, and again when its read position has stood still for a buffer's
length, which is a track Android disabled after an underrun.
