---
id: "0027"
title: Lara Croft's title movie is white on the MatePad
status: resolved
symptom: "Lara Croft and the Guardian of Light: the movie before the menu is white where it is not black"
created: 2026-12-25
updated: 2026-12-25
---

Seen on the MatePad on 2026-12-25 (openSU 0.7.2-876, Wine for Android 11.22-3 with b58ded96937's files). The movie behind
the title shows every pixel white that is not black, without colour. The publisher screen, the seizure warning and the
menu before and after it are right, at 60 fps. The same game on Fedora (RADV) draws it right.

- Not the decoder: `tests/bink` decodes `intro.bik` and `intro_lp.bik` with the game's own `binkw32.dll` to the same
  pixels, 60 frames each, on both machines.
- Not the drawing: the game's calls recorded on the tablet with apitrace replay to the right frame on both machines.
- `tests/screen-alpha` shows it without the game: a full-screen Direct3D 9 window cleared to 0x604020 is right on the
  screen with alpha 1 and white with alpha 0.

Cause: a Bink movie is drawn with alpha writes off, so the frame's alpha stays 0, which Windows never shows. Two things
made it visible. `Presenter::pickFormat` wants B8G8R8A8; Android lists only R8G8B8A8, and the fallback takes the next
format after the wanted one, A2B10G10R10, so every Direct3D 9 game was presented in 10 bits. And the MatePad's compositor
uses the alpha of a 10-bit image although the driver marks the window opaque: it divides the colour by it. With 8-bit
images it does not (`bench/swapchain`, `still` and `still-bgra`).

Fix (DXVK fork 10c3de54, e2e0a937): R8G8B8A8 stands in for a B8G8R8A8 the surface does not list, and every presented image
has alpha 1. A Vulkan game that itself presents 10-bit images with alpha 0 would still show it.

Seen on the MatePad on 2026-12-25 with these DLLs: `screen-alpha` right in both cases, and the title movie in its colours.
