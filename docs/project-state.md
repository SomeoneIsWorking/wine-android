# Project state

Current focus: a display inside openSU's activity.

| Capability | State |
|---|---|
| FEX `libarm64ecfex.dll` and `libwow64fex.dll` (llvm-mingw 20261117, FEX-2611.1) | verified: build with FEX CI's flags (LTO off) |
| FEX UnixLib on Android | missing: `shm_open` does not exist in bionic; FEX runs without it |
| Wine 11.22 for `aarch64-linux-android` with `arm64ec,aarch64,i386` PE | verified on the tablet: `wine cmd /c echo hi` makes the prefix, runs wineboot and prints `hi` |
| x86-64 console program under Wine + FEX on the tablet | verified: `tests/probe` built x86-64 prints `sizeof(void*)=8 vendor=GenuineIntel arch=9 cpus=8` through `libarm64ecfex.dll` |
| x86 (WoW64) console program | verified on the tablet: `tests/probe` built x86 prints `sizeof(void*)=4 vendor=GenuineIntel arch=9 cpus=8` through `libwow64fex.dll`; `wineboot -u` fills `syswow64` (888 files) |
| Display through `wineandroid.drv` in Wine's `WineActivity` | partial: the desktop and taskbar fill the tablet's screen and take touches; top-level program windows (Notepad, Minesweeper) get a rectangle about 23.8 million pixels wide from `NtUserCreateWindowEx` (a 1748x1311 request) and are not seen. The virtual desktop's mapping between its own and the Android display's coordinates is the suspect |
| Display inside openSU's activity | missing |
| Vulkan (DXVK) on the device driver | missing |
| Sound, input | missing |
| Networking | partial: Wine's `nsi` cannot bind its netlink socket (errno 13, SELinux) and there is no libresolv |

## Wine changes (`SomeoneIsWorking/wine`, branch `android`)

- `configure: Link the 64-bit Android preloader as a static PIE.` The Android branch linked every
  architecture's preloader at `0x7d400000`, inside the low 8G a 64-bit preloader reserves with
  `MAP_FIXED`, so it unmapped its own code and crashed.
- `ntdll: Read PE images into anonymous memory on Android.` SELinux denies `execmod`: a private file
  mapping that was written (relocations, ARM64EC patches) cannot be made executable, on any target
  SDK. Anonymous memory can.
- `wineandroid: Fill the screen and size the desktop to the window.` Since Wine 8 a named desktop is
  a virtual one of the size explorer is given, and the activity's empty size gave its 800x600 default;
  the activity now hides the system bars and passes its window's size.
- `ntdll: Keep an image's mapped address when it is mapped elsewhere.` wineserver places 64-bit
  executables at `0x7ff600000000`; the Kirin tablet's kernel has a 39-bit address space, so the
  image lands elsewhere, and its entry point had kept the server's address.

## Building

`--enable-archs=arm64ec,aarch64,i386` with llvm-mingw's `arm64ec`, `aarch64` and `i686` targets and
the NDK's `aarch64-linux-android31-clang`. Changing the preloader's flags does not relink it: a tree
configured before the static-PIE commit keeps an `EXEC` preloader that crashes every run with
SIGSEGV before any output, until `loader/wine-preloader` is deleted and made again
(`readelf -h` reads `DYN`).

## Running it on the tablet

The test host app (`tests/host/AndroidManifest.xml`, package
`io.github.someoneisworking.winehost`) gives `run-as` an app context, where wineserver may bind its
socket; the adb shell's context may not (Huawei's SELinux). The staged tree goes into its
`files/arm64-v8a` and `files/share`, where `WineActivity` looks for it, and FEX is chosen per guest architecture in the registry:

    wine reg add "HKLM\Software\Microsoft\Wow64\amd64" /ve /d libarm64ecfex.dll /f
    wine reg add "HKLM\Software\Microsoft\Wow64\x86" /ve /d libwow64fex.dll /f

Test devices: Huawei MatePad (BKY-W09), Kirin T90A, Mali-class `hvgr` Vulkan, Android 12, 12 GB,
39-bit address space; HONOR 600 (VKJ-NX9), Snapdragon 7 Gen 4 (SM7750, Adreno), Android 17, 8 GB.

Baseline: the same game on Wine + FEX on desktop ARM64 Linux.
