# Hades plays without sound on Android

On 2026-12-15 the user reported that Hades on the HONOR 600 (VKJ-NX9, Android 17) runs without
sound.

Cause: the Wine build for Android has no audio driver. Upstream Wine removed
`wineandroid.drv`'s OpenSL ES `mmdevapi` driver in 2022 (`9fe38ff57fa wineandroid: Remove audio
driver.`), so in the game's process `mmdevapi` logs
`No driver from L"pulse,alsa,oss,coreaudio" could be initialized` and FMOD gets no endpoint.

Other Wine-on-Android projects, read on 2026-12-15 as evidence only (GameNative is GPL-3.0,
Winlator LGPL-2.1; no code taken): GameNative runs a bundled PulseAudio server as its own process,
with a `module-aaudio-sink`, and Wine plays through `winepulse`; its other path is an ALSA plugin
talking over a unix socket to a Java server that plays through AAudio. They need the hop because
their Wine is glibc Wine in an image filesystem and cannot call bionic's AAudio. This build's Wine
is built for bionic, so it calls AAudio in its own process.

Fix at the owner: `wineaaudio.drv` in the Wine fork, an `mmdevapi` driver (unixlib only) on an
AAudio shared output stream with usage GAME. It follows the OSS driver's shape: a period timer
moves the game's frames from the local ring buffer into the stream, at most three periods ahead;
PCM 16/24/32 and float 32 are taken as they come, AAudio converts rate and channels; the mix format
is the device's own rate in float stereo; a stream lost to a route change is reopened. Recording is
not offered (the host app does not ask for `RECORD_AUDIO`). `mmdevapi`'s default driver list ends
with `aaudio`. Chosen over an in-app PulseAudio for memory (no server process, no `libpulse` in each
Wine process), latency (no socket hop or second mixer) and moving parts.

Built on 2026-12-15; not yet heard on the phone, which left adb before the proof run. Proof: the
driver's `opened <rate> Hz, <channels> channels` line under `WINEDEBUG=+aaudio`, and the user
hearing Hades.
