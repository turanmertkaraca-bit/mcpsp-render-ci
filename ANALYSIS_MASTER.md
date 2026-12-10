> **STALE — read HANDOFF.md §5.0 first.** This document was written before the
> 2026-12-09 session. Its #1 and #2 ranked fixes (brightness ramp, night clamp)
> are ALREADY APPLIED in the source, and its mipmap claim is DISPROVED.
> Kept for reference on the method and the remaining open items only.

# MCPE-PSP × Java 1.8 — Analysis Master Summary

Date: 2026-12-07 · Status: **analysis complete, nothing deployed**

## 0. Corrections to earlier assumptions (important)

| Claim | Reality | Evidence |
|---|---|---|
| `client.jar.zip` is **Beta 1.8.1** | It is **Java Edition 1.8.x** — `net/minecraft/client/main/Main.class`, `Realms*` classes, horses, enderdragon, slime/armor-stand absent | jar MANIFEST `Main-Class: net.minecraft.client.Main` |
| The jar has **sounds** | **Zero audio.** 0 × `.ogg`, no `sounds/` dir. Only 954 textures, 80 shaders, 1 lang, 1 font | `unzip -l` grouped by dir |
| The jar has `terrain.png` | **No atlas** — 356 individual block PNGs at `textures/blocks/*.png` | atlas must be rebuilt |
| 1.8.1's 3-frame mesh ring is a big win | mcpsp **already has** a 2-buffer deferred-free ring (`gu.cpp:45-70`); `sceGuSync` is a *safety valve* only on ring-full. Marginal gain | `gu.cpp:45-70` |
| Vertex format is the perf gap | **No gap** — 1.8.1 uses `0x011E` for most geometry; mcpsp uses `0x011E` for terrain (`li a1,286`). Same 14 B/vertex | disasm histogram, 52 call sites |

## 1. What exists and what it is

- **`mcpsp/`** — Minecraft Pocket Edition 0.6.1 PSP port, **full C++ source**, builds clean
  → `EBOOT.PBP` 2.2 MB. Confirmed source-for-binary: all v1.9.9 diagnostic strings present
  verbatim (`GE-LIST %uK/512K OVERRUN`, `GU-GLOBALS STOMPED`, `mcChunkStore`, `DRAW-LIVE`).
  **This is our base — it is stable and modifiable.**
- **`analysis/181/mc181.elf`** — Beta 1.8.1 PSP port, **no source**, closed. Runs well; a
  reference for *techniques only*, not a codebase we can edit.
- Toolchain: `/opt/pspold/pspdev-aarch64`. Required **4 SDK patches** to build:
  `SceCtrlData.Rx/.Ry`, `PSP_CTRL_{L1,R1,L3,R3}`, `GU_ONE_MINUS_OTHER_COLOR`,
  `psputility_savedata.h` missing `pspkerneltypes.h`.

## 2. Verified visual gaps (the actual reason it doesn't look like Java 1.8)

### #1 Brightness ramp is wrong — *biggest visual win*
`src/world/level/chunk/chunk.cpp:17-19` uses `amb = 0.05f`, `v = 1.0f - i/16.0f`.
Java 1.8 `WorldProvider.generateLightBrightnessTable()` uses `f = 0.0f`, `f1 = 1.0f - i/15.0f`.

```
 lvl     MCPE  x255     JAVA  x255   delta
   0   0.1500    38   0.0000     0     +38
   8   0.3400    87   0.2222    57     +30
  15   0.9000   230   1.0000   255     -25
```

→ whole world **10–15 % too bright, with no black point and no contrast ramp.**
Fix: `amb = 0.0f` and `1.0f - i/15.0f`. One-line change, huge payoff.

### #2 No ambient occlusion at all
Exhaustive grep: no `occlusion`/`ao_` anywhere. Java uses per-corner AO `{0.2, 0.4, 0.6, 1.0}`.
Neighbour sampling helpers already exist (`world.h:495-508`), so AO is addable in ~60 lines.
This is the single biggest *smoothness* difference — Java's blocky terrain reads as solid,
ours reads as flat.

### #3 Night is too bright
`src/world/level/world.cpp:43` clamps `br > 0.80f → 0.80f` before `*11`. Java clamps only to
`[0,1]`. Night is ~3 light levels too bright.

### #4 Water/lava animate 2× too fast
`src/client/renderer/water_anim.cpp:41` uses 50 ms/frame; Java's `.mcmeta` frametimes give
~100 ms. Also ours are procedurally generated, not real 16/20/32-frame strips.

### #5 Mipmap filtering mismatch
`texture.cpp:372` uses `GU_NEAREST_MIPMAP_LINEAR`; Java uses `NEAREST_MIPMAP_NEAREST`.
Ours blurs distance; Java keeps it crunchy.

### #6 HUD is hard-coded 2× (not a bug, a choice)
`hud.cpp:53` `HUD_S 2.0f`. Java at 480×272 would use 1×.

## 3. Atlas: already 1.8-derived — only 16 tiles change

The shipped `terrain.png` was **already built from Java 1.8 art**: 228/256 tiles were
pixel-identical before any work. Rebuild changes **16/256** (verified independently):

| idx | block | change |
|---|---|---|
| 12 | rose | old fatter art → Java's slimmer `flower_rose` (most visible) |
| 144 | lapis_block | brighter/bluer Java art |
| 205,206,207,222,223 | water | 3-colour flat placeholder → Java `water_still` frame 0 (51 colours) |
| 237,238,239,254,255 | lava | 5-colour flat → Java `lava_still` frame 0 (100 colours) |
| 31,47,189,190 | fire, rails | transparent-texel RGB only; visually identical |

Output written to `mcpsp/data/images/terrain_new.png` (+ `…Level2_new`, `…Level3_new`),
**originals verified pristine** (md5 vs shipped archive). Not yet activated.

Two traps handled: ice (67) is alpha-159 in Java but mcpsp alpha-tests with blending off →
composited over white to match; and grass/leaves are **not** tinted because Java multiplies
colour at draw time (baking would double-tint).

## 4. Asset pipeline facts

- **Textures:** libpng (`src/platform/png_loader.cpp`), RGBA forced, interlaced rejected,
  auto-padded to powers of two. Per-asset PSM: terrain `8888`, mobs/gui `5551`,
  gui_game `4444`, paintings `5650`. Swizzle helper exists but **is never called**.
  Terrain occupies **1 MB EDRAM** of a 2 MB cap — a *larger* atlas silently falls to main RAM.
- **Hard constraints:** terrain must be a **16×16 grid** (`TILE_UV 1/16`, `chunk.h:302`);
  font must be **128×128, 8×8 cells** (`font.cpp:10-12`).
- **Font:** Java 1.8 `ascii.png` is **glyph-for-glyph identical** to mcpsp `default8.png`
  (95/95 ASCII masks equal) → drop-in. `data/fonts/minecraft.ttf` and `lang/en_US.lang` are
  **never read**; all UI strings are hard-coded C literals.
- **Audio container, fully reversed** (`sound.cpp:21-28,117-120,439`):

```
0   u32 magic   'MCSG' (sounds/caves)  'MMU4' (music)
4   u32 count
8   u32 pcmBytes
12  u32 rate    (music must be 44100)
16  Entry[count] { char name[24]; u32 offset; u32 frames; }   // 32 B each
16+32*count  payload: SIGNED 8-BIT MONO PCM
```

  `sounds.bin` 111 @22050, `sounds_lo.bin` 111 @11025 (chosen by `g_lowMemPsp`),
  `caves.bin` 13 @11025, `music.bin` 22 × MP3 128 kbps 44.1 k stereo via `sceMp3`.
  **Custom audio IS packable** (~30-line Python script, round-trip validated) — the mixer
  pitch-shifts (`step`, `sound.cpp:833`), so sample rate is flexible for SFX.
- **No tools exist in the repo.** `terrain_*.h` / `terrain.pvr*` are dead leftovers, never referenced.

## 5. Techniques worth taking from 1.8.1 (the closed-source one)

Full detail: `analysis/181/analysis_report_181_techniques.md`.

1. **Single worker thread, 3 semaphores** — `"worldgen"` prio 48, **32 KB stack**;
   `genlock`/`meshlock`/`worldlock`. The lock is held **only for list mutation**, released
   around all generation/meshing (12 × `SignalSema`). ← the core reason it never hitches.
2. **EXIT/idle backpressure** — `DelayThread(4000)` when idle, `DelayThread(100)` after one
   chunk. Prevents the worker from starving the main thread.
3. **289-chunk preload** (17×17) before play starts.
4. **Memory ladder** — `malloc` → free reserve → retry `memalign` → sticky low flag + log →
   plain `malloc` → only then `FATAL` + exit. Never a mid-frame abort.
5. **Corrupt-chunk tolerance** — on size/CRC mismatch it **zero-fills and continues**
   (`"thaw: corrupt chunk"`), instead of crashing. ← directly relevant to your crash concerns.
6. **Hot/cold chunk cache** — evict only if untouched ≥3 frames, never below **13 hot chunks**.
   Chunks compress 0x8000 → ≤0x14000 with zlib when sent cold.
7. **Retired-mesh ring, 8192 entries, 3-frame grace** — replaces `sceGuSync` (mcpsp already
   approximates this with its 2-buffer ring).

## 6. Recommendation (ranked by payoff ÷ effort)

| # | Action | Effort | Payoff |
|---|---|---|---|
| 1 | Fix brightness ramp `chunk.cpp:17-19` | **1 line** | High — whole world contrast |
| 2 | Fix night clamp `world.cpp:43` | **1 line** | Medium |
| 3 | Add ambient occlusion | ~60 lines | **High** — closes the biggest "feel" gap |
| 4 | Activate rebuilt atlas (16 tiles) | swap file | Medium (rose, water, lava) |
| 5 | Fix water/lava animation speed | ~5 lines | Medium |
| 6 | Port corrupt-thaw zero-fill + memory ladder | ~80 lines | **High** — crash reduction |
| 7 | Port hot/cold eviction policy | ~120 lines | Medium — memory headroom |
| 8 | Repack audio (needs source WAV/OGG) | script ready | Low until we have audio |
| ~~9~~ | ~~Vertex format repack~~ | — | **Not applicable** — already optimal |
| ~~10~~ | ~~3-frame mesh ring~~ | — | Marginal — 2-buffer ring exists |

## 7. Honest caveats

- **Nothing here has been tested on hardware.** All findings are static/source analysis.
- No Java audio exists, so sound cannot be taken from the jar.
- 11 atlas slots have no Java equivalent (nether reactor, stonecutter, glowing obsidian, beetroot).
- `.pvr` / `terrain_*.h` assets are stale; if a build path used them the new art wouldn't show.
- The `mc181.elf` function-start map used by the RE toolkit was faulty (`jal`-based); the
  transcript's prologue-based rebuild (2158 funcs) is more accurate. Some 1.8.1 addresses
  in the techniques report are mid-function offsets as a result — treat those as *leads*.
