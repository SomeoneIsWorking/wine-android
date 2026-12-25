---
id: "0026"
title: "Wine's server costs a game's frame little"
status: in-progress
created: 2026-12-25
---

# Wine's server costs a game's frame little

The compatibility layer is to cost as little as it can for every game (the user, 2026-12-25). Zuma's Revenge on the
MatePad showed where Wine itself costs: its main thread makes about 280 calls a second to Wine's server and waits 0.17 to
0.35 ms for each, about 40 % of the thread's awake time while it loads and about 8 % in a level (60 fps, steady), where two
thirds of its on-CPU time are the kernel, Wine and FEX, not the game. (The loading screen's 20 frames a second are the
game's own rule and not this cost: openSU's issue 548.)

`bench/user-calls` times the calls of a game's loop without a screen. On the MatePad, microseconds, paced p50:

| call | today | both processes kept on the fast cores |
|---|---|---|
| `SetEvent`, `WaitForSingleObject` on a signalled event | 264, 269 | 103, 110 |
| `WindowFromPoint` | 285 | 112 |
| `SetCursor` with the cursor that is set | 264 | 106 |
| `GetForegroundWindow` | 258 | 103 |
| post, two `PeekMessage`, dispatch | 542 | 226 |

## Elements

1. Calls that need no server: `SetCursor` with the cursor already set, the process's idle event once it is signalled,
   `GetForegroundWindow`, `WindowFromPoint` while no window changed and the point is the same.
2. `PeekMessage` with nothing there makes `getrusage` twice around its yield for a result nobody reads.
3. The server runs on the fast cores, so a call does not wait for a slow core to wake and work.
4. Events, semaphores, mutexes and waits on them in shared memory with a futex, as ntsync does in the kernel where there is
   one; Android has none. Every program with threads gains; the server stays the owner of handles and of what cannot be
   done without it.

## Shared-memory objects

- The contract is `include/wine/shm_sync.h` in the Wine fork. `server/inproc_sync.c` opens `/dev/ntsync` and, without one,
  makes a memfd of 64-byte objects; `dlls/ntdll/unix/sync.c` maps it and takes, signals and waits there. Where ntsync
  exists nothing changes.
- The server creates and frees objects and hands a client the index of one, with a reference the client drops when it lets
  go of the handle.
- A thread that waits for one object sleeps on that object's state. One that waits for several sleeps on its own alert
  object, whose index it leaves in each object; a fifth such thread on one object sleeps on a word that all share.
- A wait for all locks its objects in index order for a few instructions, with signals blocked.
- Limits: a process that is killed keeps its references, so its objects (64 bytes each, a million fit) stay until the
  server ends. `SIGKILL` of one process alone inside a wait for all's lock would leave the objects locked.

`tests/sync-stress` hands objects between threads and counts that none is taken twice and no wake is lost.

## Landed on 2026-12-25 (Wine fork b58ded96937)

Element 4, element 3 and `SetCursor` of element 1. On the MatePad, microseconds, paced p50:

| call | before | after |
|---|---|---|
| `SetEvent` | 264 | 17 |
| `WaitForSingleObject`, signalled | 269 | 13 |
| `SetCursor` with the cursor that is set | 264 | 17 |
| post, two `PeekMessage`, dispatch | 542 | 284 |
| `WindowFromPoint`, `GetForegroundWindow` and others that still ask the server | 258 to 285 | 143 to 148 |

Checked on a PC build with `/dev/ntsync` hidden and with it: `tests/sync-stress` (x86, x86-64) has no failure, and Wine's
`ntdll` sync, om, pipe, `kernel32` sync, thread and process tests fail in the same places both ways. `user32` cursoricon has none; msg and
input fail as they do without the change. Zuma's Revenge starts, loads and shows its title on the MatePad with it.

`WindowFromPoint` (Wine fork 08b3617592e): the desktop's shared memory counts every change of a window's place, order,
shape or visibility, and a thread that asks for the same point again while the count stands answers from its last list. In a
PC build with Wine's null display a repeated call takes 5.9 µs against 23.1 for a point that moves. Wine's `user32` win
and dce tests ran with it: dce has no failure, win one of 68324, in a test of a window destroyed from another thread that
has not been compared with a build without the change.

Element 2 is dropped: the two `getrusage` calls are about 1 µs of a `PeekMessage`.

Left: `WindowFromPoint` timed on the MatePad. `GetForegroundWindow` needs nothing: it already reads shared
memory once some window is in front, which the bench has none of. The idle event is one of element 4's now.

Each is shown with `bench/user-calls`, then once in a game. What is not Android's alone is written so that it can go upstream.
