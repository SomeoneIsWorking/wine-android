# Hades plays without sound on Android

On 2026-12-15 the user reported that Hades on the HONOR 600 (VKJ-NX9, Android 17) runs without
sound.

Cause: the Wine build for Android has no audio driver. Upstream Wine removed
`wineandroid.drv`'s OpenSL ES `mmdevapi` driver in 2022 (`9fe38ff57fa wineandroid: Remove audio
driver.`), so in the game's process `mmdevapi` logs
`No driver from L"pulse,alsa,oss,coreaudio" could be initialized` and FMOD gets no endpoint.

Fix at the owner: an `mmdevapi` driver for Android in the Wine fork, on AAudio (Android 8+,
the NDK's low-latency path), offered first in the driver list on Android. It is a new driver of
about the size of the removed one, so the decision to build it is recorded here first.
