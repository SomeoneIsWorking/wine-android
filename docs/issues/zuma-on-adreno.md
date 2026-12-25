---
id: "0024"
title: "Zuma's Revenge crashes, then shows white and stutters on an Adreno phone"
status: investigating
created: 2026-12-25
---

# Zuma's Revenge on an Adreno phone

Seen on 2026-12-25 on the HONOR 600 (Adreno 722, driver 800.80), Wine for Android 11.22-3. Three causes, each
shown by a small program on the phone without Wine.

- Crash at start ("Failed to create global buffer"): win32u created every buffer of a 32-bit program as one an
  Android hardware buffer can back. Adreno binds such a buffer to imported memory alone; plain buffers bind to
  both, and copies through them come back without a wrong word (`tests/buffer-memory`). win32u now creates plain
  ones on Qualcomm's driver.
- White screen: Adreno's compiler refuses a pipeline whose shader has `OpCopyObject` of a specialization
  constant, which DXVK's fixed-function shaders got (`tests/pipeline`, reduced with spirv-reduce). The DXVK fork
  writes `x & x` there; `tests/dxvk-native/d3d9_fixed` went from 5 failures to 5 passes.
- Stutter: the phone's mixer takes up to 1920 frames every 40 ms and DirectSound kept 1536 queued, three times the
  latency the driver reported. `tests/audio-queue`: 1536 kept runs dry 99 times and plays 80%, 1920 and up never
  does. `aaudio_get_latency` now reports a third of the device's buffer.

The first two are seen fixed in the game: its loading screen and its name box are drawn. The sound is not yet heard
with the new driver.
Published in 11.22-5 on 2026-12-25.
The tablet was rerun with the three on 2026-12-25 (11.22-5): Zuma's Revenge, LIMBO and Lara Croft start there.
