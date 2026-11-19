# wine-android

Wine built for Android (bionic, ARM64), with FEX's ARM64EC and WoW64 DLLs translating a Windows
game's x86-64 and x86 code. It is the runtime openSU downloads to run GOG, Epic and Steam
(through fumarole) Windows games on Android; it is never shipped inside openSU's APK.

Status: first proof. See `docs/project-state.md`.

Built with AI assistance (Claude and other LLMs).

## Layout

- `third_party/wine`: our Wine fork (`SomeoneIsWorking/wine`, branch `android`): 11.22 with the Android fixes in `docs/project-state.md`.
- `third_party/fex`: upstream FEX-Emu, pinned by tag.
- `tests/probe`: an x86 console program that proves translated code ran.
