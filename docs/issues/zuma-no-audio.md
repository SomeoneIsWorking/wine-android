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

That alone left AudioFlinger's underrun counter climbing (4608 to 6144 frames between two dumps).
DirectSound keeps 1536 frames queued and the mixer takes 960 every 20 ms, so 576 are left. The
driver's 10 ms timer pass that saw the drop only woke DirectSound, and the refill waited for the pass
after it. Fix: `aaudio_release_render_buffer` hands the client's frames to the device at once. It adds
no latency: the standing queue stays the client's 1536 frames.

## Shown on the tablet, 2026-12-22

MatePad (BKY-W09), Wine fork 27b98c07f69, level 1 of Adventure, nine dumps over 33 s of play: both
tracks stay active, their server positions advance and their underrun counters stand still at 3264 and
6150 frames. The second had moved from 5188 to 6150 while the level loaded, one mixer period, so a
stall longer than the 32 ms queue can still be heard as a gap there.

The speaker's media volume was 0, which silences the mixer's own signal history, so the signal was read
from the track's shared buffer: -26.8, -29.2 and -37.1 dB RMS in three reads on one track. The other was
silent at that moment.

Left: the gap while a level loads (5188 to 6150 frames), and the user's ear with the volume up.
