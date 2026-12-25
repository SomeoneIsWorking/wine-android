---
id: "0027"
title: Lara Croft's title movie is white on the MatePad
status: investigating
symptom: "Lara Croft and the Guardian of Light: the movie before the menu is white where it is not black"
created: 2026-12-25
updated: 2026-12-25
---

Seen on the MatePad on 2026-12-25 (openSU 0.7.2-876, Wine for Android 11.22-3 with b58ded96937's files). The movie behind
the title shows every pixel white that is not black, without colour. The publisher screen, the seizure warning and the
menu before and after it are right, at 60 fps. The same game on Fedora (RADV) draws it right.

- Not the decoder: `tests/bink` decodes `intro.bik` and `intro_lp.bik` with the game's own `binkw32.dll` to the same
  pixels, 60 frames each, on both machines.
- Next: the game's D3D9 calls recorded on the PC with apitrace, replayed on both.
