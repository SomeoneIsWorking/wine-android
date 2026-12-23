# Device checks

What runs on a device without a person, and what needs one.

## Nobody is using it

`tools/wine_android/occupancy.py` decides whether somebody uses the device. `Device.act`, the one way the tool wakes
a device, starts an app or sends input, asks it first and stops with a message when

- the device was used in the last five minutes. Android counts input sent over adb as a use, so the tool
  keeps the time of its last step (`build/own-step-<serial>.json`) and only a later use is a person's;
- the screen is on with an app in front that is not the launcher, the lock screen or the tool's own;
- the device does not say when it was last used.

`act COMMAND` runs a shell command under the same rule.

A session also follows the device while it runs (`Watch`): a touch, a key or a cover switch from the
device's own input devices (`getevent`, which adb's input never passes through), or another app in front, ends
the run at once, wherever it is. What it changed is put back, except what would close or open an app in front of the
person; the result names those.

`tests/session` checks this against a stand-in for adb:
`uv run --frozen python -m unittest tests/session/test_session.py`.

## The session

`session LABEL` (`tools/wine_android/session`) runs these in order, about ten minutes, with the media volume at 0, and
writes `scratch/session/LABEL-<time>/result.txt`: a line for each check with pass, fail, look (a person judges the
named pictures) or not run, then what was put back. `--only STEP` runs one step.

| Step | What it does | Passes when |
|---|---|---|
| `host` | installs the host app and what changed in the stage | |
| `hades` | Hades at 1920x1080 driven to its first room on a hidden display, moved to the panel, 20 s standing and 20 s striking and dashing | at most one frame interval in 200 is longer than 25 ms |
| `textures` | `tests/vkcaps`: what a BC3 texture, the format of all of Hades' art, takes in memory | BC3 takes 8 bits a texel, so the driver does not decode it |
| `generator` | openSU's `flow` on 12 frames at 1080p and 720p, its GPU time | under 8.3 ms a real frame |
| `panel` | `swapchain-bench` with the panel asked for 120 Hz | the panel is at 120 Hz and p50 is under 9 ms |
| `opensu` | the release-signed openSU build installed in place, then openSU's records 57 (a folder with one loose ROM), 56 (crt-1tap-bloom), 61 (a virtual pad hides the touch controls), 59 (embedded runner) and, with `--stream-game ID`, 58 (a 90 s stream) | each in its line |

Put back at the end: Hades' window size to 2800x1840, openSU's ROM folders, runner and shader settings, the
debuggable openSU build replaced by the plain one, the pushed files, the volume, and the screen off.

It needs scrcpy, `opensu-framegen-pairs` for arm64 with its libraries, the PNG frames, `tests/vkcaps` built with the NDK's
clang (`-lvulkan`), the two openSU APKs of
one version and a ROM free to copy (`session --help`).

## By a person

- openSU 153: a swipe from the left edge, against the system's Back.
- openSU 61 with a real controller, and 57's folder picker, where the session says it could not do them.
- Hades' picture in the hand: black bars, sharpness, touch where the finger is.
- Zuma's Revenge and Hades heard through the speaker.
- Anything that needs the cover open: the lock screen covers the panel while it is closed.
