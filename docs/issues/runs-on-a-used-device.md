---
id: "0022"
title: A device run goes on while somebody uses the tablet
status: resolved
created: 2026-12-23
---

# A device run goes on while somebody uses the tablet

Seen on the MatePad on 2026-12-23 about 18:59: somebody began to play a game while a measuring run was going. The run went
on for about three minutes with wake keys, and a swipe of it may have reached the game.

Cause: `device.py:Device.wake`, `games.py:launch` and the scripts around them sent input and started apps
without looking at the device.

Fix: `Device.act` asks `occupancy.py` first, and a session stops itself when somebody starts
(`docs/device-checks.md`). Checked against a stand-in for adb (`tests/session`: used lately, an app in front, a touch
and an opened app during a run); its first run on the tablet is still to come.
