# Zuma's Revenge stops at "Can't find bass.dll." on the tablet

On 2026-12-16 the coordinator passed on the user's request to run Zuma's Revenge (Steam 3620) on
the MatePad (BKY-W09), locally under Wine + FEX with fumarole's steamclient. It reaches its title
screen on Fedora under wine-staging 11.23 with the same fumarole build (44bbffc).

Observed: fumarole-launch starts `ZumasRevenge.exe -changedir`, PopCap's wrapper unpacks and starts
`C:\ProgramData\PopCap Games\ZumasRevenge\popcapgame1.exe`, which shows "Can't find bass.dll." and
stops before it loads the steamclient (`scratch/zumas-revenge/tablet-2-162125`).

Cause: FEX-2611.1's page-tracking self-modifying-code detection (`SMCChecks=mtrack`, the default)
runs stale translated code from `bass.dll`'s Petite packer stub. The file is intact on the device.
The stub patches its own code with `VirtualProtect(addr, 1, PAGE_EXECUTE_READWRITE)`, a write, then
`VirtualProtect(page, PAGE_EXECUTE_READ)`, inside a module that turns DEP off. After that the
stub's `DllMain` calls `GetProcAddress(kernel32, "")` and returns FALSE in the game, or raises
`EXCEPTION_PRIV_INSTRUCTION` at `bass.dll+26011` when relocated. Wine's own image mapping is not
involved: the patched section starts at file offset 0x1200, so it is read into anonymous memory
as it was before the fork's file-mapping change.

Reproduction without the game: `tests/dll-load` (x86) loads `C:\ZumasRevenge\bass.dll` and looks up
`BASS_GetVersion`. Build it with llvm-mingw's `i686-w64-mingw32-clang -O2 -static -mwindows -o
build/dll-load/dll_load.exe tests/dll-load/dll_load.c`, stage it with `put build/dll-load dll-load`
after `put`ting the game, and run `launch dll-load wined3d`; the result is `C:\logs\dll-load.txt`.

- default FEX settings: `LoadLibrary C:\ZumasRevenge\bass.dll failed: 3221225622` (privileged
  instruction);
- `FEX_SMCCHECKS=full`: `loaded C:\ZumasRevenge\bass.dll at 01CC0000, BASS_GetVersion at 01CE0578`.

With `FEX_SMCCHECKS=full` the game gets past `bass.dll`, but `popcapgame1.exe` then runs one
thread at 100% for over two minutes without a window or a steamclient line
(`scratch/zumas-revenge/smc-full-2-163328`). Full checking validates every block before it runs,
so it is no fix.

Proper fix: find the write that FEX's `InvalidationTracker` (`Source/Windows/Common/InvalidationTracker.cpp`)
misses in this sequence (a WoW64 module with DEP off, 1-byte `VirtualProtect` RWX windows on
image pages) and fix it in a FEX fork pinned here, with `tests/dll-load` as its check. Not done
in this pass.
