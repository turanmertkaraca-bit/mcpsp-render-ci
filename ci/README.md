# The render harness: what it proves, and what it does not

`.github/workflows/psp-render.yml` boots `pspgame/EBOOT.PBP` in PPSSPP v1.20.4
(x86_64 AppImage, software GL via Xvfb + Mesa llvmpipe), drives it with a
script, screenshots every 20 s for 15 minutes, and then **returns a verdict**.

Before this, the workflow captured frames and committed them; nothing ever said
"pass" or "fail", so a crash looked exactly like a slow run.

## The three gates

| gate | how it is decided | where |
| --- | --- | --- |
| **CRASH** | PPSSPP's exit status. The loop kills PPSSPP on purpose at 900 s; that kill is recorded as `KILLED_BY_US=1` and is *not* a crash. Anything else non-zero is. | capture step → `out/exit_status.txt` → `report.py --exit-status` |
| **HANG** | pixel hash of every frame (`convert png rgb:- \| md5sum`). If the last `hang_frames` (default 6 ≈ 2 min) hash identically, the game's **frame counter** from `out/diag.txt` decides: still climbing → `STAGNANT_BUT_ALIVE` (a menu, fine); frozen → `HUNG` (fail). Separately, if the frame counter freezes at any point in the last 90 s, the main loop stopped iterating → fail, pixels irrelevant. Also, telemetry ending well before the last screenshot = hard hang. | `report.py` |
| **LEAK** | least-squares slope of `mallinfo().uordblks` against wall time over the sampled rows, in **bytes/minute** (first 60 s dropped: world gen is one-off, not a leak). Plus peak heap `< 30 MB`, `sceKernelTotalFreeMemSize()` low-water `> 1 MB`, and no block-store OOM drops. | `report.py` |

Thresholds live at the top of `tools/report.py`; change them there, not inline.

## Where the numbers come from

`mcpsp/src/util/diag.cpp` writes `diag.txt` next to the EBOOT. It emits:

* one row **every screen change** (`event=state`) — this makes the log a timeline,
  so you can see the script's actual path;
* one row **every 30 s** (`event=tick`) — the leak-detector samples;
* one row on any main-loop iteration over 2 s (`event=stall`);
* one row for each `mark` in the autotest script, and `script_end` when it runs out;
* one row on clean shutdown (`event=clean_exit`).

Fields: `t` (seconds), `frame` (main-loop iterations, monotonic), `state`
(`title`/`worlds`/`game`/`game.inv`/...), `heap`/`arena`/`peak` from `mallinfo()`,
`world`/`block`/`data`/`light` from `worldMemBytes()` and friends, `sysfree`/`sysmin`
from `sceKernelTotalFreeMemSize()`, `ents`, `gs`, `frozen`, `fps`, `oom`, `stall`.

Two guards keep it out of anything a player sees:

```
make                                 # default: DIAG_TELEMETRY=1
make EXTRA_CFLAGS=-DDIAG_TELEMETRY=0 # delivery: only no-op inlines remain
```

and at run time it only arms itself if `data/autotest.txt` exists next to the
EBOOT. Ship a build without that file and nothing is written.

## Things that will bite you

* **PPSSPP's log is not the game's log.** `printf` from the game never reaches
  `out/ppsspp.log`. That is why telemetry goes to a file next to the EBOOT via
  `savePath()`, which the workflow then copies into `out/`.
* **A stale `pspgame/EBOOT.PBP` silently produces no telemetry.** A step early in
  the workflow greps the PBP for the diag banner and fails in 30 s instead of
  12 minutes. When you build, copy `mcpsp/EBOOT.PBP` over `pspgame/EBOOT.PBP`.
* **PNG bytes are not pixels.** ImageMagick embeds metadata, so two identical
  frames give different file hashes. Hash the raw RGB instead.
* **Layout matters.** The scripts assume control layout 0 (default). On layouts
  1/2 the inventory is a LTRIGGER+RTRIGGER combo and these scripts will not open
  it — see `ci/autotest/README.md`.
* **`0xFF000000` is not a magic colour.** Do not "add a tiny debug marker" to the
  render path; a previous session shipped a magenta one.

## Running the report by hand

```
python3 tools/report.py --diag out/diag.txt --shots out \
    --exit-status 143 --killed-by-us --expect-frames 45
python3 tools/report.py --selftest      # exercises the verdict logic, no artifacts
```

Exit code: `0` PASS, `1` FAIL, `2` no telemetry at all.
