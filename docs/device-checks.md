# Device checks

What runs on a device without a person, and what needs one.

## Nobody is using it

`tools/wine_android/occupancy.py` decides whether somebody uses the device. `Device.act`, the one way the tool wakes
a device, starts an app or sends input, asks it first and stops with a message when

- the screen is on with an app in front that is not the launcher, the lock screen, openSU or the tool's own;
- a touch, a key or a cover switch comes from the device's own input devices (`getevent`) within 15 seconds;
- the device does not say when it was last used, or its input cannot be listened to.

It listens only when Android's last user activity is under ten minutes old and not the tool's last step
(`build/own-step-<serial>.json`). That time alone names nobody: seen on the MatePad on 2026-12-25, input another agent
sent over adb moves it, and so does a game's window letting the screen go, with nothing from the input devices.

`act COMMAND` runs a shell command under the same rule. `free --wait S` returns once nobody uses the device.

The same question mutes the device (`sound.py`): it presses the mute key when the media volume does not read 0, reads
it again, and stops with a message if it still is not. The device stays muted; only a session puts the volume back.

A session also follows the device while it runs (`Watch`): a touch, a key or a cover switch from the
device's own input devices (`getevent`, which adb's input never passes through), or another app in front, ends
the run at once, wherever it is. What it changed is put back, except what would close or open an app in front of the
person; the result names those.

`tests/session` checks this against a stand-in for adb:
`uv run --frozen python -m unittest tests/session/test_session.py`.

## The session

`session LABEL` (`tools/wine_android/session`) runs these in order, about fifteen minutes, and
writes `scratch/session/LABEL-<time>/result.txt`: a line for each check with pass, fail, look (a person judges the
named pictures) or not run, then what was put back. `--only STEP` runs one step.

| Step | What it does | Passes when |
|---|---|---|
| `host` | installs the host app and what changed in the stage | |
| `hades` | Hades at 1920x1080 driven to its first room on a hidden display, moved to the panel, 20 s standing and 20 s striking and dashing | at most one frame interval in 200 is longer than 25 ms |
| (in `hades`) | a 5 s system trace of the standing room, read by `timeline.py`: what each of the game's threads runs and waits for in a frame, `hades-timeline.txt`; the trace opens in ui.perfetto.dev | to look at |
| `frame-cost` | what each render pass of that room costs the GPU, 24 batches of 60 frames, with the clocks, the heat and the caps its heat management sets, each second, in `hades-frame-condition.csv` | the run was fetched and read |
| `threads` | what Hades' main thread spends its time on in that room, 20 s (`profile.py`); the file holds every thread's samples | to look at |
| `textures` | `tests/vkcaps`: which of BC1 to BC5 and ASTC 4x4 the chip samples right, whatever its driver reports | ASTC 4x4 reads right, to which DXVK encodes BC7, the format of Hades' art |
| `generator` | openSU's `flow` on 12 frames at 1080p and 720p, its GPU time | under 8.3 ms a real frame |
| `panel` | `swapchain-bench` with the panel asked for 120 Hz | the panel is at 120 Hz and p50 is under 9 ms |
| `opensu` | the release-signed openSU build installed in place, then openSU's records 57 (a ROM lying loose in a ROM folder the player already allowed; the check never answers Android's access question), 56 (crt-1tap-bloom), 61 (a virtual pad hides the touch controls), 59 (embedded runner) and, with `--stream-game ID`, 58 (a 90 s stream) | each in its line |

Put back at the end: Hades' window size to 2800x1840, the timing layer and its runs removed, openSU's ROM folders, runner and shader settings, the
debuggable openSU build replaced by the plain one, the pushed files, the volume, and the screen off.

It needs scrcpy, `opensu-framegen-pairs` for arm64 with its libraries, the PNG frames, `tests/vkcaps` built with the NDK's
clang (`-lvulkan`), the two openSU APKs of
one version and a ROM free to copy (`session --help`).

## What a frame costs the GPU

`session LABEL --only frame-cost` measures with re-harness's `frame_cost.py` (its `docs/frame-cost.md`; found through
`WINE_ANDROID_FRAME_COST`, by default the checkout beside this one). **Not yet run on a device**, and it needs an
installed Wine with `dlls/win32u/vulkan_layer.c`: `build wine stage`, then the step `host`. Without that it fails
with "the layer timed nothing".

- Before the device is touched it builds the layer with the NDK. The layer and its settings go into the app's
  `files/frame-cost`, and `winestart.cmd` names it in `WINE_VULKAN_LAYER`. Wine executes the game's process itself, so
  Android's own way of enabling layers does not reach it. A library named `libvulkan.so` in Wine's folder would not do
  either: `libhwui.so`, which uses the system's one, is in that process too (`maps.txt` of a `profile` run), and the
  linker takes whichever of that name came first.
- The layer lies below win32u's merging of render passes and times the passes the driver gets.
- An app may not read the GPU's clock, adb's shell may: the step reads it each second beside the run and puts its mean
  into the run's `readings.json`.
- Kept in the session's folder: the runs `hades-frame` and `hades-timing`, with their reports in the `.txt` of the same
  name. Read again with `frame_cost.py hotspots scratch/session/LABEL-<time>/hades-frame --last 24`.
- A pass's figure means something else on a tile-based chip than on a desktop's: re-harness `docs/frame-cost.md`,
  Tile-based chips. `hades-timing` says how much the timestamps slow the frame; if that is more than the difference
  looked for, the figures only rank the passes.

`check vulkan-layer` runs the way the layer is loaded on this machine: win32u's code, the layer beside its settings, and
Mesa's processor driver.

## By a person

- openSU 153: a swipe from the left edge, against the system's Back.
- openSU 61 with a real controller, where the session says it could not do it.
- Hades' picture in the hand: black bars, sharpness, touch where the finger is.
- Zuma's Revenge and Hades heard through the speaker.
- Anything that needs the cover open: the lock screen covers the panel while it is closed.
