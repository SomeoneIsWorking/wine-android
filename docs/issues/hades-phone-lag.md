# Hades lags on the HONOR 600

On 2026-12-15 the user reported Hades on the HONOR 600 (VKJ-NX9, Snapdragon SM7750, 8 GB,
Android 17) running very laggy; earlier the same day the whole phone looked hung during a run.

Measured on 2026-12-15 in the House of Hades (`scratch/hades/phone-perf`):

- Frames: SurfaceFlinger timestats over 8 s give the activity layer 197 frames, average 32.7 fps.
- CPU per thread (top, 5 s): the game's main thread 79%, `dxvk-cs` 64%, a game worker 63%, six
  workers about 11% each, `dxvk-queue` 15%; no thread is pinned at 100%. DXVK is a PE build, so
  its threads run through FEX like the game. The system as a whole: 300% user, 370% system,
  `kswapd0` 80%.
- Memory: with Hades running, MemAvailable is about 50 MB and 5.3 GB of zram swap is in use. Hades
  has 280 MB resident and 1.85 GB swapped out (`VmSwap`), and takes about 4,000 major and 22,000
  minor page faults a second. After the app stops, MemAvailable is 3.2 GB and swap use drops to
  1.6 GB.

The biggest cost is memory: the run needs more than the 3.2 GB the phone has free, so the game's
working set lives in zram and every thread stalls on decompressing page faults; the kernel's
reclaim takes most of the system CPU. GPU busy could not be read (`kgsl` sysfs is not readable
without root).

Next: split the run's footprint (the game's own heap, FEX's code cache and guest mappings,
DXVK's device memory and staging, Wine's processes) and remove what is not needed.
