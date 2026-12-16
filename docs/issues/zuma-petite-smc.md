---
id: "0009"
title: 'Zuma''s Revenge stopped at "Can''t find bass.dll." on the tablet'
status: resolved
created: 2026-12-16
---

# Zuma's Revenge stopped at "Can't find bass.dll." on the tablet (fixed)

On 2026-12-16 the coordinator passed on the user's request to run Zuma's Revenge (Steam 3620) on
the MatePad (BKY-W09), locally under Wine + FEX with fumarole's steamclient. It reaches its title
screen on Fedora under wine-staging 11.23 with the same fumarole build (44bbffc).

Observed: fumarole-launch starts `ZumasRevenge.exe -changedir`, PopCap's wrapper unpacks and starts
`C:\ProgramData\PopCap Games\ZumasRevenge\popcapgame1.exe`, which showed "Can't find bass.dll." and
stopped before it loaded the steamclient (`scratch/zumas-revenge/tablet-2-162125`).

`bass.dll` is Petite-packed. Its stub unpacks into its own image under 1-byte
`VirtualProtect(PAGE_EXECUTE_READWRITE)` windows, and two faults broke it under FEX WoW64:

- `third_party/wine` `dlls/wow64/virtual.c:wow64_NtProtectVirtualMemory` passed the guest's
  old-protection pointer to the Unix side. When it pointed into a page FEX had write-protected to
  track code changes, the store faulted in Unix code, where FEX cannot unprotect the page, and
  `VirtualProtect` failed with `ERROR_NOACCESS`. Fixed by storing it from wow64.
- `third_party/fex` `FEXCore/Source/Interface/Core/OpcodeDispatcher.h:StoreDF` kept the direction
  flag only in the JIT's register cache until block end. A write to the block's own page is handled
  inline by rebuilding state mid-block and single-stepping; the rebuilt state had a stale DF, so the
  stub's `std; ...; rep stosb; cld` filled forward and corrupted the unpacked code (privileged
  instruction, or `GetProcAddress(kernel32, "")` from `DllMain`). Fixed by writing DF through to
  the context. `FEX_MAXINST=1` and `2` hid the fault, `4` showed it.

`FEX_SMCCHECKS=full` also loaded the DLL, because it validates every block before running it; it
is not the fix.

Checks, both x86 and run with FEX's default settings (`put` the program's build dir, then
`launch <name> wined3d`; the result is in `C:\logs`):

- `tests/rwx-protect` (`i686-w64-mingw32-clang -O2 -Wall -Wextra -Werror -static -mwindows -o
  build/rwx-protect/rwx_protect.exe tests/rwx-protect/rwx_protect.c`): before, `VirtualProtect
  failed: error 998` and `rep stosb with DF set filled the wrong bytes: 00 00 00 aa | aa aa aa 00`;
  after, `VirtualProtect succeeded: error 0, old 0x4` and `filled backwards: aa aa aa aa | 00 00 00 00`.
- `tests/dll-load` (same flags, `tests/dll-load/dll_load.c`, after `put`ting the game): before,
  `LoadLibrary C:\ZumasRevenge\bass.dll failed: 3221225622`; after, `loaded
  C:\ZumasRevenge\bass.dll at 01160000, BASS_GetVersion at 01180578`.

In the game (`launch zumas-revenge dxvk`, `scratch/zumas-revenge/fexfix-170520`) `bass.dll` loads,
fumarole serves `SteamClient008` and nine other interfaces, signs in and posts the user's stats.
No game window shows yet: `docs/issues/zuma-no-window.md`.
