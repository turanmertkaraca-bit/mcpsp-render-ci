#!/usr/bin/env python3
"""
Crash / leak / hang verdict for the MCPSP PPSSPP render harness.

Reads the game's own telemetry (diag.txt, written by src/util/diag.cpp next to
the EBOOT), the captured frames (f_<n>s.png), and PPSSPP's exit status, and
prints a PASS/FAIL block with peak memory, leak slope in bytes/minute, minimum
free memory and a crash/hang verdict.

Plain python3 + stdlib. PIL is optional (only used for an extra pixel-diff).

Usage:
  python3 tools/report.py --diag out/diag.txt --shots out \
      --exit-status 143 --killed-by-us --expect-frames 45

  python3 tools/report.py --selftest       # synthetic, no CI artifacts needed

Exit code: 0 = PASS (warnings allowed), 1 = FAIL, 2 = no data at all.
"""
import argparse
import glob
import hashlib
import os
import re
import sys

# ---------------------------------------------------------------------------
# thresholds -- one place to tune the verdict
# ---------------------------------------------------------------------------
LEAK_FAIL_BYTES_PER_MIN = 512 * 1024      # > 0.5 MB/min sustained = leaking
LEAK_WARN_BYTES_PER_MIN = 128 * 1024
LEAK_FAIL_TOTAL_BYTES   = 8 * 1024 * 1024 # > 8 MB over the whole run
FREE_WARN_KB            = 4096            # low-water warning only, not a fail
# Absolute free memory is a platform property, not a build defect (PPSSPP reads
# ~764 KB at the title screen and stays flat). Drain over the run is the signal.
SYSFREE_DRAIN_FAIL_KB   = 1024            # > 1 MB lost during the run = trouble
SYSFREE_DRAIN_WARN_KB   = 384
PEAK_HEAP_FAIL_BYTES    = 30 * 1024 * 1024
HANG_MIN_FRAMES         = 6               # identical trailing captures (>=120s)
HANG_FRAME_STALL        = 60              # ...and fewer than 60 game frames in that window

FIELD_RE = re.compile(r"(\w+)=([^\s]+)")


# ---------------------------------------------------------------------------
# parsing
# ---------------------------------------------------------------------------
class Row(dict):
    """One diag row. Fields come in as strings; numeric ones are converted."""
    pass


NUMERIC = {"t", "frame", "heap", "arena", "peak", "world", "block", "data",
           "light", "sysfree", "sysmin", "ents", "gs", "frozen", "fps",
           "oom", "stall"}


def parse_diag(path):
    rows, header_lines, bad = [], [], 0
    with open(path, "r", errors="replace") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line.strip():
                continue
            if line.lstrip().startswith("#"):
                header_lines.append(line)
                continue
            d = Row()
            for k, v in FIELD_RE.findall(line):
                if k in NUMERIC:
                    try:
                        d[k] = int(v)
                    except ValueError:
                        d[k] = v
                else:
                    d[k] = v
            if "t" in d and "state" in d:
                rows.append(d)
            else:
                bad += 1
    return rows, header_lines, bad


def parse_shots(shot_dir):
    """[(seconds, path)] ordered by capture time."""
    out = []
    for p in glob.glob(os.path.join(shot_dir, "*.png")):
        m = re.search(r"f_(\d+)s\.png$", os.path.basename(p))
        if m:
            out.append((int(m.group(1)), p))
    out.sort()
    return out


def md5_of(path):
    """Pixel hash: PNG -> raw RGB -> md5.

    Hashes pixels, not the PNG container: ppsspp/X11 screenshots embed creation
    metadata that differs between two visually identical frames, which would
    make every frame look unique and silently disable the hang gate. Falls back
    to a container md5 if the pixel path is unavailable (no PIL / not a PNG).
    """
    try:
        from PIL import Image
        with Image.open(path) as im:
            raw = im.convert("RGB").tobytes()
        h = hashlib.md5()
        h.update(raw)
        return "px:" + h.hexdigest()
    except Exception:
        pass
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return "file:" + h.hexdigest()


def read_pixelhash(path):
    """[(seconds, hash)] from the capture loop's `convert | md5sum` output."""
    out = []
    try:
        with open(path) as f:
            for line in f:
                bits = line.split()
                if len(bits) == 2 and bits[0].isdigit():
                    out.append((int(bits[0]), "px:" + bits[1]))
    except OSError:
        return []
    out.sort()
    return out


# ---------------------------------------------------------------------------
# analysis
# ---------------------------------------------------------------------------
def linear_slope(points):
    """Least squares slope of y vs x. Returns 0.0 for < 2 points."""
    n = len(points)
    if n < 2:
        return 0.0
    sx = sum(p[0] for p in points)
    sy = sum(p[1] for p in points)
    sxx = sum(p[0] * p[0] for p in points)
    sxy = sum(p[0] * p[1] for p in points)
    den = n * sxx - sx * sx
    if den == 0:
        return 0.0
    return (n * sxy - sx * sy) / den


def analyse(rows, shots, exit_status, killed_by_us, expect_frames,
            hang_frames):
    res = {"fail": [], "warn": [], "info": []}

    if not rows:
        res["fail"].append("diag.txt has no data rows (telemetry never armed: "
                           "is data/autotest.txt next to the EBOOT?)")
        res["rows"] = 0
        return res

    res["rows"] = len(rows)
    t0, t1 = rows[0]["t"], rows[-1]["t"]
    res["duration_s"] = t1 - t0
    res["frames_first"] = rows[0].get("frame", 0)
    res["frames_last"] = rows[-1].get("frame", 0)

    # --- crash gate -------------------------------------------------------
    ok_codes = {0, 143, -15, 15}
    if killed_by_us:
        res["info"].append("PPSSPP was stopped by the harness after the capture "
                           "window (exit status %s) -- expected, not a crash"
                           % exit_status)
    elif exit_status is None:
        res["warn"].append("PPSSPP exit status was not recorded")
    elif exit_status not in ok_codes:
        res["fail"].append("PPSSPP exited unexpectedly with status %s -- "
                           "possible crash" % exit_status)
    last_ev = rows[-1].get("event", "?")
    res["last_event"] = last_ev
    if last_ev == "clean_exit":
        res["info"].append("game reached a clean exit path (event=clean_exit)")

    # a mid-run telemetry gap means the main loop stopped running
    ticks = [r for r in rows if r.get("event") == "tick"]
    res["ticks"] = len(ticks)

    # --- memory -----------------------------------------------------------
    heaps = [r["heap"] for r in rows if isinstance(r.get("heap"), int)]
    peaks = [r["peak"] for r in rows if isinstance(r.get("peak"), int)]
    sysmin = [r["sysmin"] for r in rows if isinstance(r.get("sysmin"), int)]
    res["peak_heap"] = max(peaks + heaps) if (peaks or heaps) else 0
    res["final_heap"] = heaps[-1] if heaps else 0
    res["min_sysfree_kb"] = min(sysmin) if sysmin else None
    res["final_sysfree_kb"] = rows[-1].get("sysfree")

    if res["peak_heap"] > PEAK_HEAP_FAIL_BYTES:
        res["fail"].append("peak heap %.1f MB exceeds %.0f MB"
                           % (res["peak_heap"] / 1048576.0,
                              PEAK_HEAP_FAIL_BYTES / 1048576.0))
    if res["min_sysfree_kb"] is not None:
        # Absolute free memory is NOT a pass/fail criterion by itself. The size
        # of the pool is a property of the platform/emulator, not of the build:
        # under PPSSPP this reads ~764 KB at the TITLE screen before any world
        # even exists, and stays flat for the whole run. Failing on the absolute
        # number would fail every run forever.
        #
        # What actually indicates trouble is the TREND: free memory draining as
        # the run proceeds. Compare the first post-load sample with the last.
        sysfb = [(r.get("t"), r.get("sysfree")) for r in rows
                 if isinstance(r.get("t"), int) and isinstance(r.get("sysfree"), int)]
        drain_kb = 0
        if len(sysfb) >= 2:
            after_load = [v for t, v in sysfb if t >= sysfb[0][0] + 30] or [sysfb[0][1]]
            drain_kb = after_load[0] - sysfb[-1][1]
        res["sysfree_drain_kb"] = drain_kb
        if drain_kb >= SYSFREE_DRAIN_FAIL_KB:
            res["fail"].append(
                "system free memory drained %d KB during the run (%d KB -> %d KB)"
                % (drain_kb, sysfb[0][1] if sysfb else 0, sysfb[-1][1] if sysfb else 0))
        elif drain_kb >= SYSFREE_DRAIN_WARN_KB:
            res["warn"].append("system free memory drained %d KB during the run"
                               % drain_kb)
        if res["min_sysfree_kb"] < FREE_WARN_KB:
            res["warn"].append(
                "free system memory is only %d KB at its low-water mark "
                "(flat, so this is the pool size, not a leak -- watch for "
                "allocation failures)" % res["min_sysfree_kb"])

    # leak slope: bytes per minute of wall time, on the sampled rows only
    pts = [(r["t"], r["heap"]) for r in rows
           if isinstance(r.get("t"), int) and isinstance(r.get("heap"), int)]
    # drop the first 60s (world gen + texture loads are one-off, not a leak)
    nz = [p for p in pts if p[0] >= pts[0][0] + 60] if len(pts) > 3 else pts
    slope_s = linear_slope(nz)
    res["slope_bytes_min"] = slope_s * 60.0
    res["slope_bytes_total"] = slope_s * max(0, nz[-1][0] - nz[0][0]) if nz else 0.0
    res["slope_points"] = len(nz)
    sb = res["slope_bytes_min"]
    if sb > LEAK_FAIL_BYTES_PER_MIN or res["slope_bytes_total"] > LEAK_FAIL_TOTAL_BYTES:
        res["fail"].append("heap grows %.0f bytes/min (%.2f MB over the run) "
                           "-- leak"
                           % (sb, res["slope_bytes_total"] / 1048576.0))
    elif sb > LEAK_WARN_BYTES_PER_MIN:
        res["warn"].append("heap grows %.0f bytes/min -- watch" % sb)

    world = [r for r in rows if isinstance(r.get("world"), int) and r.get("world")]
    if world:
        res["world_bytes_first"] = world[0]["world"]
        res["world_bytes_last"] = world[-1]["world"]
        res["world_growth_bytes"] = world[-1]["world"] - world[0]["world"]

    ooms = [r.get("oom", 0) for r in rows if isinstance(r.get("oom"), int)]
    res["oom"] = max(ooms) if ooms else 0
    if res["oom"]:
        res["fail"].append("world block store hit OOM drops (%d)" % res["oom"])

    stalls = [r.get("stall", 0) for r in rows if isinstance(r.get("stall"), int)]
    res["stalls"] = max(stalls) if stalls else 0
    if res["stalls"] > 3:
        res["warn"].append("%d main-loop iterations took > 2s" % res["stalls"])

    # state timeline (collapsed)
    seq = []
    for r in rows:
        if r.get("event") != "state":
            continue
        st = r.get("state", "?")
        if not seq or seq[-1][0] != st:
            seq.append((st, r["t"]))
    res["states"] = seq

    # --- hang gate --------------------------------------------------------
    # Independent of pixels: does the main loop still iterate at the end? A
    # frozen counter is the one unambiguous hang signal, and it catches the case
    # pixel comparison misses (a live-looking screen that is not advancing).
    tail_rows = [r for r in rows
                 if isinstance(r.get("t"), int) and isinstance(r.get("frame"), int)
                 and r["t"] >= rows[-1]["t"] - 90]
    if len(tail_rows) >= 2:
        d_frames = tail_rows[-1]["frame"] - tail_rows[0]["frame"]
        d_secs = tail_rows[-1]["t"] - tail_rows[0]["t"]
        res["tail_loop_delta"] = d_frames
        res["tail_loop_seconds"] = d_secs
        if d_secs >= 30 and d_frames <= 0:
            res["fail"].append(
                "main loop stopped iterating: frame counter advanced %d over the "
                "final %ds (it was at %d)" % (d_frames, d_secs, tail_rows[-1]["frame"]))
            res["loop_frozen"] = True
    else:
        res["tail_loop_delta"] = None

    res["shots"] = len(shots)
    if not shots:
        # No frames means no visual evidence at all: the X server or the
        # screenshot tool died. That is a harness failure, not a game bug, but it
        # must not be reported as PASS.
        res["fail"].append("no captured frames -- the capture pipeline produced "
                           "nothing (Xvfb/import failed), so the render could not "
                           "be verified")
        res["hang"] = "unknown"
        return res

    # Coverage: how long did telemetry run, in GUEST time?
    #
    # IMPORTANT: the `t=` values come from sceKernelGetSystemTimeLow(), which is
    # the EMULATED (guest) clock. The 900s capture window is HOST wall clock, and
    # under llvmpipe PPSSPP only advances guest time at roughly 1/9 of host time
    # (measured: 5917 frames = 100 guest seconds across a 900s host window, i.e.
    # ~59 guest fps). Comparing the two directly produces a guaranteed false
    # "hard hang" on every run, so we do not. Guest time is only ever compared
    # against itself; liveness is established from the pixel hashes and from the
    # frame counter, both of which are guest-domain and self-consistent.
    window = max(s for s, _ in shots)
    res["capture_window_s"] = window
    res["guest_seconds"] = res["duration_s"]
    if window and res["duration_s"]:
        res["guest_per_host"] = res["duration_s"] / float(window)
    res["loop_stopped"] = False

    # Prefer the pixel hashes the capture loop already computed: those are
    # guaranteed to be pixel-space and cost nothing to read.
    digests = read_pixelhash(os.path.join(os.path.dirname(shots[0][1]),
                                          "pixelhash.txt"))
    if len(digests) < 2:
        digests = [(s, md5_of(p)) for s, p in shots]
    res["distinct_frames"] = len(set(d for _, d in digests))
    res["hash_source"] = "pixel" if digests and digests[0][1].startswith("px:") \
        else "file"
    if res["distinct_frames"] <= 1 and len(digests) >= 4:
        res["warn"].append("every captured frame hashes the same -- either a "
                           "perfectly static screen or a frozen window; the "
                           "frame counter above is what decides")
    run = 1
    for i in range(len(digests) - 1, 0, -1):
        if digests[i][1] == digests[i - 1][1]:
            run += 1
        else:
            break
    res["identical_tail"] = run
    tail_from = digests[-run][0] if run else digests[-1][0]
    res["identical_tail_seconds"] = digests[-1][0] - tail_from

    # frame counter progression over the identical tail window
    win = [r for r in rows if isinstance(r.get("t"), int) and r["t"] >= tail_from]
    if len(win) >= 2:
        frame_delta = win[-1].get("frame", 0) - win[0].get("frame", 0)
    else:
        frame_delta = -1
    res["tail_frame_delta"] = frame_delta

    if run >= hang_frames:
        if frame_delta >= 0 and frame_delta < HANG_FRAME_STALL:
            res["hang"] = "HUNG"
            res["fail"].append(
                "last %d frames byte-identical AND the game frame counter only "
                "advanced %d in %ds -- the render loop is stuck"
                % (run, frame_delta, res["identical_tail_seconds"]))
        else:
            res["hang"] = "STAGNANT_BUT_ALIVE"
            res["info"].append(
                "last %d frames byte-identical, but the frame counter advanced "
                "%d in %ds -- a legitimately static screen, not a hang"
                % (run, frame_delta, res["identical_tail_seconds"]))
    else:
        res["hang"] = "OK"

    if frame_delta == 0 and run >= 3 and res["hang"] != "HUNG":
        # frames differ but the main loop is not iterating at all
        res["fail"].append("game frame counter did not advance over the final "
                           "%ds -- the render loop is stuck"
                           % res["identical_tail_seconds"])

    # capture coverage
    if expect_frames and len(shots) < expect_frames:
        res["warn"].append("only %d/%d frames captured (PPSSPP may have exited "
                           "early)" % (len(shots), expect_frames))
    return res


# ---------------------------------------------------------------------------
# rendering
# ---------------------------------------------------------------------------
def mb(v):
    return "%.2f MB" % (v / 1048576.0)


def render(res):
    fails, warns = res["fail"], res["warn"]
    verdict = "FAIL" if fails else "PASS"

    print("=" * 72)
    print(" MCPSP PSP RENDER HARNESS -- %s" % verdict)
    print("=" * 72)
    print(" telemetry rows     : %s" % res.get("rows", 0))
    if res.get("duration_s") is not None:
        print(" run duration       : %ds of game time" % res["duration_s"])
        print(" game frames        : %d -> %d (%d steps)"
              % (res["frames_first"], res["frames_last"],
                 res["frames_last"] - res["frames_first"]))
    print(" screens seen       : %s"
          % (" -> ".join("%s@%ds" % (s, t) for s, t in res.get("states", []))
             or "none"))
    print(" peak heap          : %s" % mb(res.get("peak_heap", 0)))
    print(" final heap         : %s" % mb(res.get("final_heap", 0)))
    slope = res.get("slope_bytes_min")
    if slope is not None:
        print(" leak slope         : %+.0f bytes/min  (%+.2f MB over the run, "
              "%d samples)" % (slope, res.get("slope_bytes_total", 0.0) / 1048576.0,
                               res.get("slope_points", 0)))
    if res.get("world_bytes_last") is not None:
        print(" world store        : %s -> %s (%+d bytes)"
              % (mb(res["world_bytes_first"]), mb(res["world_bytes_last"]),
                 res.get("world_growth_bytes", 0)))
    if res.get("min_sysfree_kb") is not None:
        print(" min free system mem: %d KB (final %s KB)"
              % (res["min_sysfree_kb"], res.get("final_sysfree_kb")))
    if res.get("oom"):
        print(" block-store OOM    : %d" % res["oom"])
    print(" captured frames    : %d (%s hash), %d distinct"
          % (res.get("shots", 0), res.get("hash_source", "?"),
             res.get("distinct_frames", 0)))
    print(" identical tail     : %d frames / %ds"
          % (res.get("identical_tail", 0), res.get("identical_tail_seconds", 0)))
    print(" tail frame delta   : %s (over the final %ss of the run: %s)"
          % (res.get("tail_frame_delta"), res.get("tail_loop_seconds"),
             res.get("tail_loop_delta")))
    print(" hang verdict       : %s" % res.get("hang", "unknown"))
    print(" last event         : %s" % res.get("last_event", "?"))
    print("-" * 72)
    for w in warns:
        print(" WARN  %s" % w)
    for f in fails:
        print(" FAIL  %s" % f)
    for i in res.get("info", []):
        print(" note  %s" % i)
    print("-" * 72)
    print(" RESULT: %s" % verdict)
    print("=" * 72)
    return verdict


def write_summary(path, res, verdict_text):
    if not path:
        return
    lines = ["## MCPSP render harness: %s" % verdict_text, ""]
    lines.append("| metric | value |")
    lines.append("| --- | --- |")
    lines.append("| telemetry rows | %s |" % res.get("rows", 0))
    if res.get("duration_s") is not None:
        lines.append("| run duration | %ds |" % res["duration_s"])
        lines.append("| game frames | %d -> %d |"
                     % (res["frames_first"], res["frames_last"]))
    lines.append("| peak heap | %s |" % mb(res.get("peak_heap", 0)))
    if res.get("slope_bytes_min") is not None:
        lines.append("| leak slope | %+.0f bytes/min |" % res["slope_bytes_min"])
    if res.get("min_sysfree_kb") is not None:
        lines.append("| min free system mem | %d KB |" % res["min_sysfree_kb"])
    lines.append("| hang verdict | %s |" % res.get("hang", "unknown"))
    lines.append("| captured frames | %d (%d distinct) |"
                 % (res.get("shots", 0), res.get("distinct_frames", 0)))
    lines.append("| identical tail | %d frames |" % res.get("identical_tail", 0))
    lines.append("")
    for f in res["fail"]:
        lines.append("- FAIL: %s" % f)
    for w in res["warn"]:
        lines.append("- WARN: %s" % w)
    for i in res.get("info", []):
        lines.append("- note: %s" % i)
    lines.append("")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


# ---------------------------------------------------------------------------
# selftest -- synthetic telemetry so the parser/verdict logic can be exercised
# with no CI artifacts.
# ---------------------------------------------------------------------------
def _synthetic(kind):
    rows = []

    def row(t, frame, state, heap, ev="tick"):
        rows.append(Row({"t": t, "frame": frame, "state": state, "heap": heap,
                         "arena": heap + 4096, "peak": heap, "world": 8 << 20,
                         "block": 6 << 20, "data": 1 << 20, "light": 1 << 20,
                         "sysfree": 12000, "sysmin": 9000, "ents": 40, "gs": t,
                         "frozen": 0, "fps": 30, "oom": 0, "stall": 0,
                         "event": ev}))

    row(0, 100, "title", 5 << 20, "state")
    row(2, 300, "worlds", 5 << 20, "state")
    row(3, 400, "create", 5 << 20, "state")
    row(60, 9000, "game", 12 << 20, "state")
    t = 90
    heap = 12 << 20
    frame = 9000
    while t <= 900:
        if kind == "leak":
            heap += 12000 * 30         # 12 KB/s = 720 KB/min, over the fail line
        elif kind == "leak_small":
            heap += 200 * 30           # ~12 KB/min, under warn
        frame += 900 if kind != "hang" else 0
        st = "game.inv" if 300 <= t < 360 else "game"
        row(t, frame, st, heap)
        t += 30
    if kind == "hang":
        for r in rows[-3:]:
            r["frame"] = rows[0]["frame"]
        rows[-1]["event"] = "stall"
    rows[-1]["peak"] = heap
    return rows


def selftest():
    ok = True
    cases = [
        ("clean", "leak_small", "PASS"),
        ("leak", "leak", "FAIL"),
    ]
    print("### selftest: parsing + verdict")
    import tempfile
    for name, kind, want in cases:
        rows = _synthetic(kind)
        with tempfile.TemporaryDirectory() as td:
            # 5 frames, all visually different -> no stagnant tail
            for i in range(1, 6):
                with open(os.path.join(td, "f_%ds.png" % (20 * i)), "wb") as f:
                    f.write(b"F%d" % i)
            res = analyse(rows, parse_shots(td), 143, True, 5, HANG_MIN_FRAMES)
        v = "FAIL" if res["fail"] else "PASS"
        status = "ok" if v == want else "MISMATCH"
        if v != want:
            ok = False
            for f in res["fail"]:
                print("     fail: %s" % f)
        print("  %-10s slope=%+.0f B/min peak=%s -> %s (%s)"
              % (name, res["slope_bytes_min"], mb(res["peak_heap"]), v, status))

    # hang detection needs real files, so exercise md5 on the selftest itself
    with tempfile.TemporaryDirectory() as td:
        for i in range(8):
            with open(os.path.join(td, "f_%ds.png" % (20 * (i + 1))), "wb") as f:
                f.write(b"SAME" if i >= 2 else b"DIFF%d" % i)
        rows = _synthetic("hang")
        for r in rows[-4:]:
            r["frame"] = rows[-5]["frame"]
        res = analyse(rows, parse_shots(td), 143, True, 8, HANG_MIN_FRAMES)
        want = "HUNG"
        status = "ok" if res["hang"] == want else "MISMATCH"
        if res["hang"] != want:
            ok = False
        print("  %-10s identical_tail=%d frame_delta=%d -> %s (%s)"
              % ("hang", res["identical_tail"], res["tail_frame_delta"],
                 res["hang"], status))

    with tempfile.TemporaryDirectory() as td:
        for i in range(8):
            with open(os.path.join(td, "f_%ds.png" % (20 * (i + 1))), "wb") as f:
                f.write(b"SAME" if i >= 2 else b"DIFF%d" % i)
        rows = _synthetic("clean")
        res = analyse(rows, parse_shots(td), 143, True, 8, HANG_MIN_FRAMES)
        want = "STAGNANT_BUT_ALIVE"
        status = "ok" if res["hang"] == want else "MISMATCH"
        if res["hang"] != want:
            ok = False
        print("  %-10s identical_tail=%d frame_delta=%d -> %s (%s)"
              % ("static-menu", res["identical_tail"], res["tail_frame_delta"],
                 res["hang"], status))

    with tempfile.TemporaryDirectory() as td:
        for i in range(45):
            with open(os.path.join(td, "f_%ds.png" % (20 * (i + 1))), "wb") as f:
                f.write(b"F%d" % i)
        # Telemetry ending early in GUEST time must NOT be reported as a hang:
        # the emulator advances guest time far slower than the host capture
        # window, so the two are incomparable. Post-fix expectation is
        # loop_stopped=False and no hang verdict from the time comparison alone.
        rows = [r for r in _synthetic("clean") if r["t"] <= 300]
        res = analyse(rows, parse_shots(td), 143, True, 45, HANG_MIN_FRAMES)
        ok_case = (res.get("loop_stopped") is False)
        if not ok_case:
            ok = False
        print("  %-11s guest t=%ds vs host window %ds -> loop_stopped=%s (%s)"
              % ("guest-clock", res.get("duration_s"), res.get("capture_window_s"),
                 res.get("loop_stopped"), "ok" if ok_case else "MISMATCH"))

    with tempfile.TemporaryDirectory() as td:
        for i in range(45):
            with open(os.path.join(td, "f_%ds.png" % (20 * (i + 1))), "wb") as f:
                f.write(b"F%d" % i)
        # A genuine freeze: the frame counter stops advancing while telemetry
        # keeps being written. This is what actually proves a hang.
        rows = _synthetic("clean")
        frozen = [dict(r) for r in rows]
        for r in frozen[len(frozen) // 2:]:
            r["frame"] = frozen[len(frozen) // 2 - 1]["frame"]
        res = analyse(frozen, parse_shots(td), 143, True, 45, HANG_MIN_FRAMES)
        ok_case = (res.get("loop_frozen") is True)
        if not ok_case:
            ok = False
        print("  %-11s frame counter stalls while telemetry continues -> loop_frozen=%s (%s)"
              % ("frozen-loop", res.get("loop_frozen"), "ok" if ok_case else "MISMATCH"))

    print("### selftest: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


# ---------------------------------------------------------------------------
def main(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--diag", default="out/diag.txt")
    ap.add_argument("--shots", default="out")
    ap.add_argument("--exit-status", type=int, default=None)
    ap.add_argument("--killed-by-us", action="store_true")
    ap.add_argument("--expect-frames", type=int, default=0)
    ap.add_argument("--hang-frames", type=int, default=HANG_MIN_FRAMES)
    ap.add_argument("--summary", default="", help="write a markdown summary here")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv)

    if args.selftest:
        return selftest()

    if not os.path.exists(args.diag):
        print("=" * 72)
        print(" MCPSP PSP RENDER HARNESS -- FAIL")
        print("=" * 72)
        print(" FAIL  no telemetry file at %s" % args.diag)
        print("       The game only writes diag.txt when data/autotest.txt is")
        print("       next to the EBOOT. Without it there is no leak or hang data.")
        print("=" * 72)
        return 2

    rows, header, bad = parse_diag(args.diag)
    if bad:
        print("note: %d unparsable diag lines ignored" % bad)
    shots = parse_shots(args.shots)
    res = analyse(rows, shots, args.exit_status, args.killed_by_us,
                  args.expect_frames, args.hang_frames)
    verdict = render(res)
    write_summary(args.summary, res, verdict)
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
