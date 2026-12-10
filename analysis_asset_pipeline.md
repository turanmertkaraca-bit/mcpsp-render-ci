> **STALE — read HANDOFF.md §5.0 first.** This document was written before the
> 2026-12-09 session. Its #1 and #2 ranked fixes (brightness ramp, night clamp)
> are ALREADY APPLIED in the source, and its mipmap claim is DISPROVED.
> Kept for reference on the method and the remaining open items only.

# MCPE-PSP Asset Pipeline Analysis

Recovered from subagent transcript (`ses_eb9ouf7vop4x`) — the agent exhausted its budget on
verification before writing the file. Content below is its verified findings.

## 1. Texture loading pipeline

- **Decoder:** libpng via `src/platform/png_loader.cpp` — `pngOpen` / `pngOpenAt` / `pngOpenMem`
  → `pngCreateReadStruct`; strips 16-bit, expands palette/gray/tRNS, forces RGBA,
  **rejects interlaced** (`png_loader.cpp:69-79`, `:85-89`).
- **Upload:** `textureLoadPsm()` in `src/gpu/texture.cpp:91-162`. PSM chosen per call site:

  | PSM | Used by |
  |---|---|
  | `GU_PSM_8888` | terrain, particles, sun, moon, font, shadow, sign |
  | `GU_PSM_5551` | mobs, items, skins, gui_blocks, title, clouds, tooltips |
  | `GU_PSM_4444` | gui_game only |
  | `GU_PSM_5650` | paintings, panorama, world icons |

  Conversion helper `pack16()` at `texture.cpp:64-73`.
- **Dimensions auto-padded to powers of two** (`nextPow2`, `texture.cpp:15-20`, `:109-110`).
  `realW/realH` keep the PNG size; `texW/texH` the padded size. Rows copied top-down →
  **no vertical flip**.
- **Swizzling:** `textureSwizzle()` exists (`texture.cpp:318-327`) but **is never called** —
  `tex->swizzled` always false, `sceGuTexMode(..., swizzle=0)` at `texture.cpp:360`.
- **Mipmaps:** terrain only. Mip 0 from `terrainMipMapLevel2.png` (128×128), mip 1 from
  `terrainMipMapLevel3.png` (64×64) via `textureLoadMipLevel` (`texture.cpp:203-227`,
  called at `render.cpp:1408-1409`). If either fails, `textureGenMips(&g_terrain, 16)`
  box-filters down to 16px (`texture.cpp:258-279`).
  Bind/filter: `GU_NEAREST_MIPMAP_LINEAR`, bias −1.5, `GU_TEXTURE_AUTO` except during
  cutout/crack passes (`texture.cpp:344-381`, `render.cpp:1080/1098`, `worldrender.cpp:393-521`).
- **VRAM:** `TEXTURE_USE_VRAM 1`; terrain/gui_game/gui_blocks/tooltips use `textureLoadVram`
  (EDRAM, **2 MB cap**, `gu.cpp:273-287`).

## 2. Dimension / format requirements

**No hard size checks anywhere.** Only `skin_pack.cpp:248`
(`pw == 64 && (ph == 32 || ph == 64)`), and `player_model.cpp:74` / `item_hand.cpp:650`
branch on 64×64 vs 64×32. Everything else is implicit in hard-coded UV math:

- `TILE_UV (1.0f/16.0f)` — `chunk.h:302` → **terrain must be a 16×16 grid**.
- `item_hand.cpp:273/280/286/392/401/411` hard-code 512/256 for `gui_blocks`/`terrain`.
- `particle.cpp:634-645` hard-codes 512 (items), 16 divisions (misc/terrain).
- `painting_renderer.cpp:62-83` hard-codes 256; `hud.cpp:367` hard-codes
  `(27 + icon>>5)*16` in gui_blocks.
- `font.cpp:10-12` `CELL=8, COLS=16` → font must be 128×128.
- `sprite.cpp:17-18` UV inset = 1/64 texel; `render.cpp:682` cloud `TEX_SPAN 2048`.

Mismatch → **silent mis-sample / garbage, not a crash**. `textureLoadPsm` returns false only
for open/decode/OOM (`texture.cpp:103-107,117-122,125-131,133-140`); callers fall back to
`g_have* = false` (e.g. "NO TERRAIN ATLAS" banner, `main.cpp:255`).

## 3. Audio container — fully reversed

Two magic values (`sound.cpp:21-22`), little-endian:

```
offset 0   u32 magic      'MCSG' 0x4753434D  (sounds.bin, sounds_lo.bin, caves.bin)
                          'MMU4' 0x34554D4D  (music.bin)        sound.cpp:439
offset 4   u32 count      entries                              sound.cpp:117
offset 8   u32 pcmBytes   size of payload after index          sound.cpp:118
offset 12  u32 rate       Hz; music MUST be 44100              sound.cpp:120, 440
offset 16  Entry[count], 32 bytes each                         sound.cpp:24-28
     +0    char name[24]  NUL-padded, strcmp-sorted for SFX/cave packs
     +24   u32 offset     from start of payload
     +28   u32 frames     = byte count (8-bit mono PCM)
offset 16+32*count        payload: raw SIGNED 8-BIT MONO PCM
```

- **Codec: plain PCM s8** (`frames` == bytes; mixer does `frames[frame] << 8`, `sound.cpp:175`).
  Not VAG/ATRAC/ADPCM.
- `sounds.bin` 111 entries @22050 Hz (1,829,521 B); `sounds_lo.bin` 111 @11025 (916,515 B) —
  chosen by `g_lowMemPsp` at `sound.cpp:276-277`; `caves.bin` 13 × "ambient.cave" @11025;
  `music.bin` 22 tracks @44100, **MPEG-1 Layer III 128 kbps 44.1 kHz stereo**
  (frame header `FF FB 90 C4`), streamed via `sceMp3` (`sound.cpp:508-687`).
- Offsets contiguous from 0; `sum(frames) == pcmBytes` for all four.
- **Custom audio is packable with a ~30-line Python script** (validated byte-exact round-trip
  for `sounds.bin` and `caves.bin`; `music.bin` only if the original unsorted order is kept).
  Pitch is handled by the mixer (`step`, `sound.cpp:833`), so sample rate is flexible for SFX;
  `music.bin` must stay MP3/44.1k.
- Missing names degrade silently (`findFirst` → return, `sound.cpp:810-811`).
  Referenced-but-absent: `random.break`, `random.drink` (+ `ambient.cave` from `caves.bin`).

## 4. Existing tools

**None in `mcpsp/`** — only Makefile rules. `data/images/terrain_*.h` and `terrain.pvr*` are
orphaned dev leftovers, **never referenced**. `Makefile:288` shows WAV sources were packed
offline and not shipped.

> Sibling `mc1710/tools/embed_atlas.py` + `qa_verify_assets.py` do have a correct PSP swizzle
> and 1.7.10→atlas stitching — useful reference, wrong project/format.

## 5. Font

Bitmap only: `data/images/font/default8.png`, **128×128 RGBA, 16×16 grid of 8×8 cells**,
codepage-437-style `char → cell = (ch%16, ch/16)`; per-char widths derived at load from ink
columns (`font.cpp:23-57`). `data/fonts/minecraft.ttf` and `data/lang/en_US.lang` are
**never read** (no Freetype anywhere; all UI strings are hard-coded C literals).

Java 1.8 `font/ascii.png` (128×128) is **glyph-for-glyph identical** to MCPE `default8.png`
(verified 95/95 printable ASCII masks equal; white level 254 vs 255) → **drop-in 1:1**.
`glyph_sizes.bin` cannot be consumed. Java `unicode_page_*.png` unusable (single-byte, 8×8).

## 6. Full asset surface

**Startup:**
- `main.cpp:345` `soundInit()` → `data/sound/{sounds.bin|sounds_lo.bin}`, `caves.bin`,
  `music.bin` (`sound.cpp:276-287`)
- `main.cpp:351` `guInit()`; `:362` `data/images/logo.png`
- `:418` font; `:420` `gui/gui_game.png` (4444/VRAM); `:422` `gui/tooltips.png` (VRAM);
  `:427` `gui/gui_blocks.png` (VRAM); `:428` `gui/title.png`; `:429` `gui/background.png`;
  `:430` `gui/touchgui.png`; `:431` `gui/default_world.png`; `:433` `loadCharIfNeeded()` → skins
- Panorama lazily in splash loop: `gui/background/panorama_0..5.png`
  (`panorama.cpp:33-45`, `main.cpp:405`)

**On entering a world** (`render.cpp:1406-1424`): `terrain.png` (8888 VRAM) +
`terrainMipMapLevel2/3.png`, `gui/gui_blocks.png`, `environment/clouds.png`, `sun.png`,
`moon_phases.png`, `particles.png`; then `skyBuildStars()`.

**Lazy:** mobs `mob/{zombie,skeleton,pigzombie,pig,cow,chicken,sheep,sheep_fur,creeper,spider}.png`
(`entity_render_dispatcher.cpp:45-47`); `armor/*_{1,2}.png` (`player_model.cpp:194-197`);
`item/{arrows,camera,compass,chest/*,minecart,sign,watch-atlas}.png`, `art/kz.png`,
`misc/shadow.png`, `font/default8.png` (signs), `gui/controls/{psp,go,ds3}.png`,
`data/splashes.txt`, `data/skinpacks/*.pck`, `saves/*/icon.png`, `saves/*/level.txt`.

All loaders try `assetPath(rel)` (= `ms0:/PSP/GAME/MCPSP/…`, `path.cpp:8,21-25`) then bare relative.

## 7. Swap-safety verdicts

| Asset | Verdict |
|---|---|
| `terrain.png` | **Java 1.8 art drops straight in** — matched **228/256** tiles byte-identical. |
| `particles.png` 128×128 | 92.3% pixel-identical to Java → safe |
| `font/default8.png` | glyph-for-glyph identical to Java `ascii.png` → drop-in |
| `gui_blocks.png` 512×512 | **NOT 1:1** — only ~31/160 icon cells match Java. Keep MCPE's. |
| `gui_game.png`, `tooltips.png`, `title.png`, `touchgui.png`, `default_world.png`, mob art | MCPE-specific — must come from MCPE |
| Audio | No Java audio exists (zero `.ogg`) → must repack via script |

**Risks:**
1. 3D-pipeline texcoords are floats in 0..1 handed to `sceGumDrawArray`, while pspgu documents
   16-bit coords as S16 texel units. `sceGuTexScale(2048)` set once at `gu.cpp:350` and re-armed
   through `GuDrawBufferList` in the `.o` binaries — the readable C++ source does not clearly
   re-arm it per frame. *(unverified)*
2. Terrain base texture is `GU_PSM_8888` = **1 MB of EDRAM** + two mips. A larger atlas exceeds
   the 2 MB VRAM budget (`gu.cpp:273-276`) and **silently falls back to main RAM**.
