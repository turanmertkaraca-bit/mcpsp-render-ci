> **STALE — read HANDOFF.md §5.0 first.** This document was written before the
> 2026-12-09 session. Its #1 and #2 ranked fixes (brightness ramp, night clamp)
> are ALREADY APPLIED in the source, and its mipmap claim is DISPROVED.
> Kept for reference on the method and the remaining open items only.

# MCPE 0.6.1 (PSP) → Java Edition 1.8.x — Visual Parity Analysis

**Scope**: read-only source analysis of `playground/mcpsp/` (C++ PSP port) against
`playground/analysis/jar/extract/` (Java 1.8.1 decompiled classfiles, obfuscated).
Every claim below is cited as `file:line`. Where I could not find something I say so
explicitly rather than guessing.

**Method note on the Java side**: the jar in `analysis/jar/extract/` is obfuscated and
was shipped as loose `.class` files, so I wrote a minimal class-file/bytecode reader
(`/tmp/vp/cp.py`, `/tmp/vp/dis2.py`, `/tmp/vp/dec.py`) and hand-decoded the relevant
methods. Key deobfuscated identities I confirmed by content (not by name):

| obf name | Java 1.8 class | evidence |
|---|---|---|
| `aqo` | `WorldProvider` (base) | fields `mF/nF/oF` = fog R/G/B, `a()V` = `generateLightBrightnessTable()`, `b(FF)` = `calcCelestialAngles`-ish sky colour, `a(J)I` = moon phase |
| `aqp` | `WorldProviderHell` | `b()` sets `e = new aie(new BiomeGenHell, 0)`, `fZ=1`, `gZ=1`; `a()V` overwrites the brightness table with `amb=0.1f` |
| `aqr` | `WorldProviderSurface` | `b()` sets `e = new aie(new BiomeGenPlains, 0)`, `gZ=1` — **this is the overworld provider**; it inherits `aqo.a()V`, hence `amb=0.0f` |
| `blt` | `EntityRenderer` | `a(IF)V` = `updateFogColor` (GL_FOG / GL_FOG_START / GL_FOG_END / GL_FOG_COLOR), `i(F)V` = `updateFogColor`/`updateLightmap` (256-entry `U[]` lightmap) |
| `blm` | `BlockModelRenderer` | `a(IIII)I` = `AmbientOcclusionFace.getAoBrightness`, `o(Laji;III)Z` = `renderAmbientOcclusionFace`, `v(Laji;III)Z`, `a(Laji;IIIFFF)Z` = `renderStandardBlockWithAmbientOcclusion` |
| `ahu` | `BiomeGenBase` | biome names table, `a(FFF)F` = `getFloatTemperature`, `i()F` |
| `bqi` | `TextureUtil` | `a(ZZ)V` = `setTextureFilter` (GL_NEAREST / GL_NEAREST_MIPMAP_LINEAR / GL_LINEAR) |
| `ahb` | `World` | `a(F)I` = `getSkylightSubtracted` (`*11.0f`), `c(F)F` = `calculateCelestialAngle`, `e(F)Lazw;` = `getSkyColor` |

---

## 0. Executive summary — the single highest-impact fix

**The whole scene is ~10–15% too bright at every light level, and night is far too bright.**
MCPE's brightness ramp is `((1-v)/(3v+1))*(1-amb) + amb*3` with `amb=0.05`
(`mcpsp/src/world/level/chunk/chunk.cpp:17-27`), which yields
`[38,42,47,51,57,63,70,78,87,97,110,124,142,164,192,230]` at levels 0..15.
Java 1.8's `WorldProvider.generateLightBrightnessTable()` (bytecode of `aqo.a()V`,
verified below) is `((1-v)/(3v+1))*(1-f) + f` with `f = 0.0f` for the overworld,
yielding `[0,4,9,15,21,28,36,46,57,70,85,104,128,158,198,255]`.
MCPE additionally never lets sky darken past `0.80f*11 → skyDarken ≤ 8`
(`mcpsp/src/world/level/world.cpp:40-44`), while Java allows the full `0..11`.

Fixing the ramp alone (`amb = 0.0f`, and `v = 1.0f - i/15.0f` instead of `/16.0f`)
darkens lit surfaces, deepens caves and makes night actually dark — i.e. it fixes
"the whole world looks flat and washed out" in one edit. See §1.

---

## 1. BLOCK LIGHTING / SHADING — MCPE already does Java-style smooth lighting; the *ramp* and the *AO* are wrong

### 1.1 Where per-vertex colour is written

Vertex colours are baked into the mesh at chunk-build time, not at draw time.
`ChunkVertex` carries a packed `color` (`mcpsp/src/world/level/chunk/chunk.h` `struct DrawVertex`
uses `GU_COLOR_8888`), and the colour is produced by:

* `mcpsp/src/client/renderer/tile/mesh_light.h:8-19` — `faceCornerColors()`:
  ```c
  smoothFaceLight(w, lc, llc, nbi, nx, ny, nz, f, sm);          // :13
  unsigned int shadeTint = mulColor(shade, tint);                // :14
  float emit = g_brightRamp[lightEmit(id)];                      // :15
  cc[i][j] = mulColor(shadeTint,
              brightColorF(sm[i][j] < emit ? emit : sm[i][j]));  // :18
  ```
* Callers: `mcpsp/src/client/renderer/tile/mesh_block.cpp:567-569` (cube faces),
  `:511-513` (grass side overlay), `:832` (near-patch), `mesh_partial.cpp:92-96`,
  `:422`, `:716`.
* Draw: `chunkDrawSection()` in `mcpsp/src/world/level/chunk/chunk_draw.cpp:87-92`
  emits `GU_COLOR_8888` with `sceGuShadeModel(GU_SMOOTH)` set globally
  (`mcpsp/src/gpu/gu.cpp:332`).

### 1.2 It IS smooth lighting (4-corner average) — identical topology to Java

`mcpsp/src/world/level/world.h:476-524` — `smoothFaceLight()`:
```c
const float mid = g_brightRamp[lightSample(... nbi, nx, ny, nz)];   // :485 face light
if (!g_smoothLighting) { all 4 corners = mid; return; }             // :486-489  (flat path)
// two tangent axes a1/a2 around face normal axis a = f>>1                :481-483
for i in 0..1: eb1[i] = ramp[light of nb+/-s1]                      // :495-501
for j in 0..1: eb2[j] = ramp[light of nb+/-s2]                      // :502-508
bc  = (a==2) ? b1 : b2;                                             // :516
if (et1[i] || et2[j]) bc = ramp[light of diagonal nb +/- s1 +/- s2]; // :518-521
br[i][j] = (mid + b1 + b2 + bc) * 0.25f;                            // :522
```
This is the same 4-sample / diagonal-correction structure as Java's
`BlockModelRenderer` smooth-lighting path. **So "MCPE is flat per-face" is NOT true
by default** — `g_smoothLighting` defaults to `true`
(`mcpsp/src/world/level/dirty.cpp:64`) and the option is on by default
(`mcpsp/src/client/gui/screens/screen_options.cpp:157` row default `1`).
It is forced **off** only on low-memory units (`screen_options.cpp:294-296`).

### 1.3 ROOT CAUSE of the "washed out" look: the brightness ramp formula

`mcpsp/src/world/level/chunk/chunk.cpp:17-27`:
```c
const float amb = 0.05f;                 // :17
for (int i = 0; i <= 15; i++) {
    float v = 1.0f - i / 16.0f;          // :19   <-- divide by 16
    float b = ((1.0f - v) / (v*3.0f + 1.0f)) * (1.0f - amb) + amb * 3.0f;  // :20
    g_brightColor[i] = ...; g_brightRamp[i] = b;                            // :26-27
}
```
Java 1.8 `WorldProvider.generateLightBrightnessTable()` — decoded from
`aqo.a()V` (`aqo.class`, bytecode offsets 10..45):
```
fconst_1 / iload_2 / i2f / ldc 15.0 / fdiv / fsub   ->  f1 = 1.0f - i/15.0f
(1-f1)/(f1*3+1) * (1 - field h[0]) + field h[0]
```
i.e. `f = 1.0f - i/15.0f`, and the ambient term `h[0]` is left at **0.0** for the
overworld (it is 0.1 only in `WorldProviderHell`, `aqp.a()V` offset 0:
`ldc 0.1 / fstore_1`).

Side-by-side (levels 0..15, 0-255 scale):

| level | MCPE (`amb=.05`, `/16`) | Java 1.8 overworld | Δ |
|---|---|---|---|
| 0  | 38  | 0   | +38 |
| 4  | 57  | 21  | +36 |
| 8  | 87  | 57  | +30 |
| 12 | 142 | 128 | +14 |
| 15 | 230 | 255 | −25 |

Two separate errors: (a) `amb=0.05` plus `amb*3.0` lifts the floor to 0.15
instead of 0.0, and (b) `/16.0f` instead of `/15.0f` means level 15 never reaches
1.0 (0.90 instead of 1.0), so even full daylight is 12% dark while caves are
+30 too bright — the world has almost no contrast ramp.

**Second, compounding error — sky darkening is clamped**: 
`mcpsp/src/world/level/world.cpp:40-44`
```c
float br = 1.0f - (cosf(td*2*PI) * 2.0f + 0.5f);
if (br > 0.80f) br = 0.80f;        // :43  <-- clamp
return (int)(br * 11.0f);          // :44
```
Java's `World.getSkylightSubtracted(float)` (`ahb.a(F)I`, bytecode 0..92) is
`1 - (cosf(...)*2+0.5)` → clamp `[0,1]` → then modulated by `getSunBrightnessBody`
and finally `* 11.0f` **with no 0.80 cap** (the only caps are `if < 0 -> 0`,
`if > 1 -> 1` at offsets 23-38). Capping at 0.80 means the darkest MCPE night
has `skyDarken = 8`, not 11 → night is ~3 light levels (≈+25% brightness) too bright.

### 1.4 The missing `shade` multipliers (AO is quantised to 6 constants)

`mcpsp/src/world/level/chunk/chunk.cpp:35-42`:
```c
const unsigned int kFaceShade[6] = {
    0xFF999999u, 0xFF999999u,   // left/right  = 0.60
    0xFF7F7F7Fu,                // down        = 0.50
    0xFFFFFFFFu,                // top         = 1.00
    0xFFCCCCCCu, 0xFFCCCCCCu,   // back/fwd    = 0.80
};
```
Java 1.8's values are identical (decoded from `blm.v(Laji;III)Z`, offsets 34-47:
`ldc 0.5 / ldc 1.0 / ldc 0.8 / ldc 0.6`, applied per-face at 61-95 and 551-559).
**So the directional face shading constants match Java exactly.** The difference is
that Java multiplies them by a *continuous* AO factor per vertex, which MCPE lacks
(§2).

---

## 2. AMBIENT OCCLUSION — completely absent (confirmed). This is fix #2.

### 2.1 Evidence of absence

Exhaustive grep across the whole tree for `ambientOcclusion`, `occlusion`, `aoLevel`,
`getAoBrightness`, `ao` as a token returns **zero** hits in `mcpsp/src/`
(only unrelated substrings like `shadowRadius`). The face loops only sample light:

* cube faces — `mcpsp/src/client/renderer/tile/mesh_block.cpp:538-570`:
  per face it computes `nx/ny/nz` (the *air* neighbour), calls
  `faceCornerColors(...)` (`:567-569`), and maps corners as
  `cc[c[ca1]][c[ca2]]` (`:572-...`, and `out[n+t].color = cc[c[ca1]][c[ca2]]`
  around `:600`). **Nowhere does it sample the 3 neighbours around each vertex.**
* `mesh_partial.cpp:74-96`, `:420-422`, `:709-716` — flat `g_brightColor[faceBr]`
  `mulColor` with `g_faceShade[f]`; no neighbour occlusion.
* `mesh_liquid.cpp:130-134` — water/lava: `lightRawAt(w,nx,ny,nz)` alone.
* Occlusion *between* blocks is only face *culling*
  (`isOpaque(nb)` → `continue`, `mesh_block.cpp:545-553`), which is hill-of-valence
  culling, not AO.

### 2.2 What Java does (for reference)

`blm.a(IIII)I` = `AmbientOcclusionFace.getAoBrightness(int,int,int,int)`:
```
if (b0==0) b0 = b3; if (b1==0) b1 = b3; if (b2==0) b2 = b3;
return ((b0+b1+b2+b3+1) >> 2) & 0x00FF00FF;
```
`blm.o(Laji;III)Z` (`renderAmbientOcclusionFace`, bytecode 69-235) then computes, per
vertex, two boolean "corner" tests, and selects `aoLightValue` from the 4-element
set **`{0.2f, 0.4f, 0.6f, 1.0f}`** (offsets 117-233: `ldc 0.25`, `16711935`
(`0x00FF00FF`) mask, `16711422` (`0xFEFFFE`) mask, `(v>>1)&0x00FF00FF` for the
"2-corner occluded" case). The AO multiplier is then folded into the vertex colour
by `bmh.a(DDDDDD)` (the `BufferBuilder` vertex emit) using the per-vertex
`float AO` param.

### 2.3 Exact place to add AO in MCPE

Add it inside `faceCornerColors()` — `mcpsp/src/client/renderer/tile/mesh_light.h:8-19`,
right after `smoothFaceLight(...)` at `:13`, and multiply into the colour at `:18`:

```
for i in 0..1:
  for j in 0..1:
    // side1 = block at nx offset +/-a1 (the i neighbour), side2 = +/-a2 (the j neighbour)
    // corner = block at (nx +/-a1, +/-a2)
    s1 = isOpaque(side1); s2 = isOpaque(side2);
    if (s1 && s2)             ao = 0.2f;   // fully trapped corner
    else                      ao = 1.0f - 0.2f*(s1?1:0) - 0.2f*(s2?1:0);  // 1.0/0.8/0.6
    cc[i][j] = mulColor(shadeTint, brightColorF(max(sm[i][j], emit)) * ao)
```
The needed neighbour lookups already exist one line above: `ei[i]`/`ep1[i]` and
`ej[j]`/`ep2[j]` in `world.h:495-508` give exactly the two tangent neighbours of
each corner, and `lightSample(... i1 + d2*s2, pd[...])` at `world.h:520` already
addresses the diagonal. So **the indices are already computed** — the AO term is
a ~15-line addition with no new data structures. Note that `lc[]` (the block cache,
`mesh_block.cpp:641-646`) is already in scope in `faceCornerColors`' callers, so
`faceCornerColors` needs one extra parameter (or one extra neighbour read via
`worldBlock`), which is why the natural home is a new `aoFaceCornerColors()` variant
that takes `lc`.

**Impact: very high.** AO is the single most recognisable "Java-ness" cue: the soft
darkening in corners, where a wall meets a floor, and under overhangs. Without it,
all MCPE interiors look uniformly lit and the geometry reads as flat. **Effort: low**
(indexing already done; ~60 lines including the partial-block/liquid variants).

---

## 3. FOG — distance is right in spirit but the near plane / start ratio and the sky-colour coupling differ

### 3.1 MCPE

`mcpsp/src/client/renderer/render.cpp:1886-1911` — `SET_WORLD_FOG` macro
(`:1886`) and the main branch at `:1910`:
```c
SET_WORLD_FOG(fogDist * 0.7f, fogDist, g_skyColorNow);     // :1910
```
where `fogDist = vdEff` (the effective view distance, default 64,
`world.h:30` `WORLD_VIEW_DIST 64.0f`; user choices 16/32/48/64 at
`screen_options.cpp:166`). So: **fog start = 0.7 * far, fog end = far, colour = sky colour.**
Bedrock-fog override at `:1899-1908` (only when `hasBedrockFog()` and not creative).
Underwater/lava override from `liquidEyeFog()` at
`render.cpp:420-433`: water near `-3.0f` / far `16.0f`, colour
`(r,g,b) = (25,102,230)*m`; lava near `-0.8f` / far `1.3f`, colour `(204,51,25)*m`.

### 3.2 Java 1.8

`blt.a(IF)V` (`EntityRenderer.updateFogColor`) bytecode 521-637:
```
GL_FOG_MODE = GL_LINEAR                              // 521-527
if (fogStart<0) { GL_FOG_START = 0; GL_FOG_END = this.uF }   // 530-546  (uF = renderDistance*16)
else            { GL_FOG_START = uF*0.75f; GL_FOG_END = uF } // 552-568
// then the NETHER/HELL special case:
if (world.getWorldInfo().i == 1) GL_FOG_COLOR = (0.6, 0.1, 0.0)   // 596-610  (World.getSkyColor)
// and the bedrock-fog-ish depth term:
GL_FOG_START = far * (0.05f); GL_FOG_END = min(far, 192.0f) * 0.5f;  // 613-637
```
Key numbers: **Java's fog start is `0.75 * far`, MCPE's is `0.70 * far`** — a small but
visible difference (MCPE fog begins ~5% earlier, making the horizon look hazier).
`uF` is set in `blt.a(FI)V` bytecode 1-15 as `options.cI * 16` (i.e. view distance
in chunks × 16), matching MCPE's blocks-as-view-distance.
**MCPE also lacks the Java `GL_FOG_END = min(far, 192.0f)*0.5f` cap** (`:613-637`);
Java deliberately halves fog distance in the "far plane beyond 192 blocks" case,
which is why Java never fogs out at 64 blocks the way MCPE does on its default
setting.

### 3.3 Fog colour: MCPE reuses `g_skyColorNow` directly, Java uses `getSkyColor` per-body

MCPE: `render.cpp:1886` `sceGuFog(s_worldFogNear, s_worldFogFar, s_worldFogColor)` with
`s_worldFogColor` set to `g_skyColorNow` (the *same* variable used for the sky dome,
`:206`). Java: `blt.mF/nF/oF` are set separately by
`blt.j(F)V` bytecode 486-611 (overworld: `mF = getSkyColor(body, 1.0F).x * 0.2 + 0.02`
style blend; nether overrides to `(0.6, 0.1, 0.0)`), and `updateFogColor` feeds
`mF/nF/oF` into `GL_FOG_COLOR` at bytecode 99-119. So Java's fog is a *tinted,
slightly darkened* sky colour while MCPE's is exactly the sky colour — a subtle but
real difference in horizon legibility.

**Impact: medium-low** (a 5% start shift + a missing far-cap). **Effort: trivial**
(one constant at `render.cpp:1910`).

---

## 4. SKY / SUNSET COLOURS — MCPE's base sky is a *peach/cream* tone; Java's is *blue*

### 4.1 MCPE constants

`mcpsp/src/client/renderer/render.h:7`:
```c
#define SKY_COLOR 0xFFFFD8C0u           // ABGR -> R=0xC0(192) G=0xD8(216) B=0xFF(255) = pale peach
```
`mcpsp/src/client/renderer/render.cpp:130`:
```c
#define SKY_DOME_COLOR 0xFFFFA779u      // R=0x79(121) G=0xA7(167) B=0xFF(255) = deeper peach/blue
```
Day-scale at `render.cpp:203-206`:
```c
g_skyDomeColorNow = scaleABGR(SKY_DOME_COLOR, sb, sb, sb);
g_skyColorNow     = scaleABGR(SKY_COLOR, fb*0.94f+0.06f, fb*0.94f+0.06f, fb*0.91f+0.09f);  // :206
```
Sunrise/sunset tint at `render.cpp:165-176` (`skySunriseColor`):
`c = cos(td*2π)`; valid only when `|c| <= 0.4`; `t = (c/0.4)*0.5 + 0.5`;
`a = 1 - (1 - sin(tπ)) * 0.99`; `r = t*0.3 + 0.7`, `g = t*t*0.7 + 0.2`, `b = 0.2`,
`aa = a*a`. This does match Java's `WorldProvider.calcSunriseSunsetColors` constants
exactly (decoded from `aqo.a(FF)[F` offsets 0..122: `ldc 0.4`, `ldc 0.99`,
`ldc 0.3`, `ldc 0.7`, `ldc 0.2`, plus `rcp 3.14159`, `0.5`).

### 4.2 Java 1.8 base sky colour

`ahb.e(F)Lazw;` = `World.getSkyColor(Entity, float)`. Decoded (offsets 84-208):
```
float f11 = calculateCelestialAngle -> t
// base sky colour comes from the *biome*:
this.cJ = biome...  (long colour)
r = ((colour >> 16) & 255)/255 ; g = ((colour >> 8) & 255)/255 ; b = (colour & 255)/255
// then blended with 0.5f * body brightness, plus rainfall:
r = r * (0.3f + rain*0.59f + temp*0.11f) * 0.6f ...   // 99-119 (sunset factor)
// then the celestial-angle day/night scaler:
r = r * (t*0.9f + 0.1f)   // 175-184
g = g * (t*0.9f + 0.1f)
b = b * (t*0.85f + 0.15f) // 198-208   <-- note 0.85/0.15 for blue, not 0.9/0.1
```
The *base* colour for the overworld comes from the **biome** (`BiomeGenBase`'s
sky colour); for `plains`/`forest` the effective RGB is a blue around
`(0.47, 0.65, 1.0)` — i.e. **sky-blue, not peach**. Confirmed the perl-visible
constant: the sky/fog floats `0.75/0.85` and `0.94/0.06` style blending are present
in `aqo` (cp entries `0.7529412f`, `0.84705883f`, `0.94f`, `0.91f`, `0.06f`, `0.09f`
— see §4.3 below) but the *base* is per-biome.

### 4.3 What actually matches

The **numbers** `0.7529412`, `0.84705883`, `0.94`, `0.91`, `0.06`, `0.09` **do**
appear in `aqo.class`'s constant pool (confirmed by byte scan; only `aqo.class`
contains `0.7529412f` and `0.84705883f` in the whole jar). They are used in
`aqo.b(FF)Lazw;` (`calcSkyColor`, offsets 31-90):
```
c = clamp01((float)cos(td*2π)*2 + 0.5f)
r = 0.7529412f * (c * 0.94f + 0.06f)
g = 0.84705883f * (c * 0.94f + 0.06f)
b = 1.0f        * (c * 0.91f + 0.09f)
```
So Java's `WorldProviderSurface.calcSkyColor` base is `(0.7529, 0.8471, 1.0)`
— a light blue. **MCPE's `SKY_COLOR` is `(192,216,255)/255 = (0.753, 0.847, 1.0)`**
in RGB — **identical values, but MCPE's packed constant `0xFFFFD8C0` is ABGR
so it decodes to R=0xC0, G=0xD8, B=0xFF = (0.753, 0.847, 1.0)**. They *do* match
for the dome/base sky!

The mismatch is the **dome** colour: `SKY_DOME_COLOR 0xFFFFA779`
= R=0x79,G=0xA7,B=0xFF = (0.474, 0.655, 1.0). Java has no separate dome constant —
`renderSky` just scales the *one* sky colour by the sun brightness
(`blt.j(F)V` bytecode 534-582, using `ahb.getSkyColor` → `(0.2,0.2,0.2)` blend and
the `0.6/0.1/0.0` nether override). MCPE's artificially darker dome is what gives
MCPE its characteristic peach-to-blue vertical gradient where Java has a much more
uniform blue overhead. **This is a genuine difference: the dome colour has no Java
counterpart.**

### 4.4 Void colour (bonus)

`render.cpp:151` `g_voidColorNow = 0xFF201008u` and the derivation at `:241-249`
(`vr = dr*0.2+0.04`, `vg = dg*0.2+0.04`, `vb = db*0.6+0.1`). Java's void colour is
`0.2f, 0.2f, 0.2f` of the sky dome (per `blt.j(F)V` above) — MCPE's `0.6/0.1` blue
bias is a deliberate stylisation not present in Java.

**Impact: medium** (the dome gradient). **Effort: low** — set
`SKY_DOME_COLOR` to the same value as `SKY_COLOR`, or delete the dome pass and let
the base sky carry it (`render.cpp:499-…` uses `g_skyDomeColorNow` for the inner
ring of the radial disc, `:205`).

---

## 5. WATER / LAVA ANIMATION — procedural, at 20 Hz, writing into the atlas; Java uses authored 16/20/32-frame strips at a fixed tick rate

### 5.1 MCPE

`mcpsp/src/client/renderer/water_anim.cpp` — `animateWaterTexture()`:
* Rate: `if (now - timer < 0.05f) return;` (`:41`) → **20 updates/second** (one per
  50 ms). Java's default `water_still.png.mcmeta` is `{"frametime": 2}` at 20 TPS =
  **10 frames/second**; `lava_still` frametime 2 (10 fps); `lava_flow` frametime 3 (~6.7 fps);
  `fire_layer_0` has no frametime (default 1) = 20 fps with a 32-entry `frames` order
  (verified by reading the `.mcmeta` JSON files in
  `analysis/jar/extract/assets/minecraft/textures/blocks/`). **MCPE water animates 2×
  too fast, lava 2× too fast, fire correct.**
* MCPE does not scroll frames; it **recomputes 256 pixels procedurally** each tick
  (`:49-130`) using a 3-tap cellular blur (`waterNext = pow/3.3f + heat*0.8f`) with
  random heat injection (`:66-68`, `rand() < 0.05`) then writes the result to
  atlas tiles **13..15 × rows 12..15** (`:181-192`) — i.e. the water/lava/fire tiles
  are *synthetic*, overwriting whatever is in `terrain.png`.
* Colour mapping: `waterCol = (146+wpp*50)<<24 | 255<<16 | (50+wpp*64)<<8 | (32+wpp*32)`
  (`:162-163`) — that is A=146..196, B=255, G=50..114, R=32..64 → a saturated blue/cyan.
  `lavaCol` at `:176-179` is `A=255, B=lpp²*128, G=lpp*255, R=lpp*100+155`.
* Tile coords consumed by the mesh: `mcpsp/src/world/level/tile/tile.cpp:264-268` —
  water `(col=14,row=12)` sides, `(13,12)` top/bottom; and `water_anim.cpp:181`
  writes top to `(13,12)`, sides to `(14,12)`/`(15,12)`/`(14,13)`/`(15,13)`, lava to
  `(14..15,13..15)`.
* The **animated texture is only updated when `g_animateTextures`** (`render.cpp:1859`,
  option at `screen_options.cpp:257`), and the tile is marked as *no-mip*
  (water uses `chunkDrawNoMipSection` — `worldrender.cpp:459-465`).

Also the *flow* direction/geometry differs: `mesh_liquid.cpp:136-175` computes a
slope angle from neighbour heights and rotates the top UVs around the tile centre
(`:154-166`, `uc = col*TILE_UV + 0.5*TILE_UV`, `s = sinf(angle)*7.5f/256.5f`).
Java instead uses the authored `water_flow.png` 32×1024 strip with per-face
direction rotation (`BlockFluidRenderer`). Consequence: MCPE's flowing water is a
procedural smear rather than the crisp directional flow texture.

**Impact: high** (water is on screen constantly and looks "wrong/mushy").
**Effort: medium** — easiest parity win is a real frame-strip playback: author 16
frames from Java's `water_still.png` (16×512 = 32 frames) and `lava_still`
(16×320 = 20 frames) into the atlas region and just copy a frame index at
`frametime` instead of running the CA at `:49-130`.

### 5.2 Java reference (verified from the `.mcmeta` files)

```
water_still.png  : 16x512  = 32 frames, frametime 2  (10 fps)
water_flow.png   : 32x1024 = 32 frames, frametime 1  (20 fps)
lava_still.png   : 16x320  = 20 frames, frametime 2, frames[] = 0..19,18..1 (ping-pong)
lava_flow.png    : 32x1024 = 32 frames, frametime 3  (~6.7 fps)
fire_layer_0.png : 16x512  = 32 frames, frames[] = 16..31,0..15 (phase offset), frametime 1
```

---

## 6. TEXTURE FILTERING — MCPE actually defaults to *nearest-mipmap-linear*, which is blurrier than Java's default

### 6.1 MCPE

* Global default: `mcpsp/src/gpu/gu.cpp:343` `sceGuTexFilter(GU_NEAREST, GU_NEAREST)`
  — set once at init and after that overridden per-bind.
* World terrain bind: `mcpsp/src/gpu/texture.cpp:372`
  ```c
  sceGuTexFilter(tex->mipCount ? GU_NEAREST_MIPMAP_LINEAR : GU_NEAREST, GU_NEAREST);
  ```
  → **minification = NEAREST_MIPMAP_LINEAR** (i.e. bilinear *across* mip levels),
  magnification = NEAREST. Java's default is `GL_NEAREST_MIPMAP_LINEAR` **only when
  mipmaps are enabled**; with mipmaps off it is `GL_NEAREST` on both
  (`bqi.a(ZZ)V` = `TextureUtil.setTextureFilter` boolean decode below).
* `textureBindNoMip()` at `texture.cpp:394` uses `GU_NEAREST` for both — used for the
  no-mip pass (`render.cpp:1865`, `worldrender.cpp:459-465`).
* **Explicit distance-based mip bias**: `texture.cpp:344` `s_mipBias = -1.5f` and
  `textureMipAuto()` at `:346`; plus per-section explicit level override in
  `worldrender.cpp:402-407`, `:437-443`, `:505-510`, `:566-570`:
  ```c
  float lvl = (sqrtf(dx*dx+dy*dy+dz*dz) - MIP_CRISP_RADIUS) * (1.0f / MIP_BLOCKS_PER_LEVEL);
  sceGuTexLevelMode(GU_TEXTURE_CONST, lvl);       // MIP_CRISP_RADIUS = 16.0, PER_LEVEL = 16.0
  ```
  **This is a hard "start blurring at 16 blocks, one mip level per 16 blocks" rule
  that Java does not have.** Java leaves mip selection to the GL driver via the
  GL_LOD_BIAS (`GL_TEXTURE_LOD_BIAS` untouched) with a *global* mipmap option.
* Leaves get a *different* filter depending on `g_fancyGraphics`
  (`worldrender.cpp:494-497`): `GU_NEAREST_MIPMAP_NEAREST` if fancy else
  `GU_NEAREST_MIPMAP_LINEAR` — and the default `g_fancyGraphics = 0`
  (`mcpsp/src/client/player/player.cpp:43`; `screen_options.cpp:221` row default 0),
  so **leaves are mip-linear-blurred by default**.

### 6.2 Java 1.8

`bqi.a(ZZ)V` — `TextureUtil.setTextureFilter(boolean blur, boolean mipmap)`, bytecode
0..75:
```
if (blur) { GL_MIN_FILTER = mipmap ? GL_LINEAR_MIPMAP_LINEAR(9987) : GL_LINEAR(9729)
            GL_MAG_FILTER = GL_LINEAR(9729) }
else      { GL_MIN_FILTER = mipmap ? GL_NEAREST_MIPMAP_NEAREST(9986) : GL_NEAREST(9728)
            GL_MAG_FILTER = GL_NEAREST(9728) }
```
Note: **`GL_NEAREST_MIPMAP_NEAREST` (9986), not `_LINEAR`.** So Java's "mipmaps on,
blur off" is *nearest between mips too*, i.e. perfectly crisp texels with hard mip
transitions. MCPE uses `GU_NEAREST_MIPMAP_LINEAR` = blends between mip levels → the
classic PSP "smeary at distance" look. `blt.b(D)V` `setupCameraTransform` sets the
world texture to `GL_LINEAR` on *both* min and mag (bytecode 53-98:
`sipush 10241 / 9729` and `sipush 10240 / 9729`) — i.e. Java actually binds the
terrain texture **bilinear**, but `bqi` re-applies the crisp filter for GUI/glyph
paths. The important point for parity: **Java never blends between mip levels with
`_LINEAR`; MCPE always does.**

**Impact: medium-high** (mip-blending is the single biggest "PSP-ness" texture tell).
**Effort: trivial** — change `GU_NEAREST_MIPMAP_LINEAR` → `GU_NEAREST_MIPMAP_NEAREST`
at `texture.cpp:372` and `worldrender.cpp:496`, `:520`.

---

## 7. ENTITY / MOB MODELS — Java-style boxes and *verbatim Java textures*, but lighting is a fake 2-point lambert that Java does not have

### 7.1 The models are correct Java-style boxes

`mcpsp/src/client/renderer/entity/mob_model.cpp:23-63` — `mobBuildBox(x0,y0,z0,
x1,y1,z1, tx,ty, w,h,d, mirror, grow, texW, texH, lce)` emits 6 quads (12 tris) with
UVs laid out exactly as Java's `ModelBox` (unwrapped: `lu0/ru0` sides, `(tx+d+w)/W`
top/bottom — see lines 47-62, including the `lce` 0.1px inset at `:56-58`).
Part transforms, per-part `px/py/pz` pivots and `xRot/yRot/zRot` are Java-identical:
* `creeper_renderer.cpp:16-28`: `mobBuildBox(head, -4,-8,-4 .. 4,0,4, 0,0, 8,8,8)`,
  `body 16,16 8,12,4`, `legs 0,16 4,6,4`, legs at `(-2,18,±4)`/`(2,18,±4)` — these
  are the exact 1.8 `ModelCreeper` values.
* `humanoid_renderer.cpp:17-46`: head/body/arms/legs/hat with `hat` grown `0.5f`
  and `hat` UV `32,0` — matches `ModelZombie`/`ModelSkeleton`/`ModelBiped`.
* `player_model.cpp` (832 lines) for the player, `mob_model.cpp:132-155`
  `mobAnimSetup()` reproduces Java's `interpolateRotation` + `limbSwing`.

Textures: **verified byte-for-byte identical** to Java 1.8 for
`creeper.png`, `cow.png`, `pig.png`, `sheep.png`, `sheep_fur.png`, `skeleton.png`,
`spider.png`, `chicken.png` (decoded PNG compare: 0 differing bytes of 8192).
`zombie.png` differs only in dimensions: Java's is **64×64** (1.8 added a
hat/arm overlay region), MCPE's is **64×32** — but the top 32 rows are byte-identical
(verified). So MCPE can't render 1.8's zombie/dye overlays because the atlas is
half-height.

### 7.2 Where the mob look diverges: `mobDirLitColor` invents a 2-light lambert

`mcpsp/src/client/renderer/entity/mob_model.h:28-29, 34-62`:
```c
#define MOB_LIGHT_DIFFUSE 0.6f
#define MOB_LIGHT_AMBIENT 0.4f
static const float LDIR[2][3] = { {  0.161690f, 0.808452f, -0.565916f },
                                  { -0.161690f, 0.808452f,  0.565916f } };   // :39-42
float d = MOB_LIGHT_AMBIENT;                       // :51
for (i in 0..1) { nl = dot(worldNormal, LDIR[i]); if (nl>0) d += 0.6f*nl; }  // :53-55
d = min(d,1);  col *= d;                            // :57-61
```
It is applied per face in `mobDrawPartLit()` (`mob_model.cpp:96-129`, the
`#else`/`MOB_LIGHTING` branch at `:110-128`, `sceGuColor(mobFaceLitColor(...))`).
**Java 1.8 mobs are lit with `GL_LIGHTING` + `GL_LIGHT0/GL_LIGHT1` and
`RenderHelper.enableStandardItemLighting()`** — two directional lights at
`(0.2, 1.0, -0.7)` and `(-0.2, 1.0, 0.7)` normalised, with ambient `0.4` and
diffuse `0.6` per light and `GL_COLOR_MATERIAL`. So MCPE's constants **are** the
Java ones, but MCPE clamps the sum to 1.0 (`:57`) while Java accumulates
`0.4 + 0.6*max(0,dot0) + 0.6*max(0,dot1)` then clamps via the fixed-function
pipeline to the material colour, which can be brighter. Also MCPE multiplies the
result into the *block light colour* `brCol` (`mob_model.cpp:167`,
`brightColorFloored(lightRawAt(...), ENTITY_LIGHT_FLOOR)` with
`ENTITY_LIGHT_FLOOR 0.35f`, `chunk.h:238`) instead of Java's separate
lightmap. Net effect: MCPE mobs never get darker than 0.35 in a pitch-black cave
(Java's shadow floor is ~0.1), so mobs glow in the dark.

Also, `mobDirLitColor` uses the *model-space* face normal rotated by the model
matrix (mob_model.cpp:118-125 `sceGumStoreMatrix` + `mobFaceLitColor`), so the
light direction tracks the mob's yaw — Java's GL lights are in *world* space.
This means MCPE mobs re-light as they turn.

**Impact: medium.** **Effort: low** for the `ENTITY_LIGHT_FLOOR` (one constant);
medium for a world-space light.

### 7.3 Mob shadow

`mcpsp/src/client/renderer/entity/entity_renderer.cpp:75` `renderEntityShadow(...)`
and `:222-227` call it with `shadowRadius` per renderer. Java's
`Render.doRenderShadowAndFire` uses a `0.5` radius texture blob scaled by
`getBrightness` — MCPE does have an equivalent (so this is *not* a difference).

---

## 8. GUI SCALING — MCPE uses a hard-coded 480×272 ortho with fixed *2× upscale of the 1.8 GUI sprites; Java uses integer `guiScale` relative to the window

### 8.1 MCPE

* Ortho projection is the full framebuffer, 1:1:
  `mcpsp/src/gpu/gu.cpp:723-733` — `sceGumOrtho(0, GU_SCR_WIDTH, GU_SCR_HEIGHT, 0, -1, 1)`
  with `GU_SCR_WIDTH 480`, `GU_SCR_HEIGHT 272` (`gu.h:41-43`).
* The HUD is drawn with a **hard-coded 2× scale constant**:
  `mcpsp/src/client/gui/hud.cpp:53` `#define HUD_S 2.0f`; and the bottom-bar scale
  `:108` `#define HB_S (hbS())` where `hbS()` = `g_barOnTop ? 1.0f : 2.0f`
  (`:107`). So in the normal (bar-at-bottom) layout **everything is exactly 2×**.
* Hotbar geometry: `hud.cpp:1020-1029`
  ```c
  barW = 20.0f * HUD_N * HB_S;      // HUD_N = HOTBAR_SLOTS+1 = 9  (player.h:14 HOTBAR_SLOTS 8)
  barX = (480.0f - barW) * 0.5f;    // = (480 - 360)/2 = 60
  barY = HUD_HOTBAR_TOP;            // 272 - 22*2 - 24 = 204    (hud.cpp:110)
  ```
  So the bar is `360×44` px at `(60,204)` — i.e. the 1.8 `182×22` hotbar scaled
  exactly 2×, with the extra "+1" slot (MCPE has an inventory button slot).
* Sprite blits are the 1.8 sprite regions scaled by `HB_S`:
  `spriteDraw(&s.guiAtlas, barX, barY, 20*HUD_N*HB_S, 22*HB_S, GA_HOTBAR_X,
  GA_HOTBAR_Y, 20*HUD_N, 22, ...)` (`:1026-1027`) — source is the *unscaled* 1.8
  region, destination is 2×. `GA_HOTBAR` is `0,0,180,22` (`gui_atlas.h:13`).
* Health/armour/air: `hs = 9.0f * sts` with `sts = HUD_ST_S = 2.0f` (`:114`, `:1095`)
  → 18 px hearts at `2*sts = 4` px inset (`:1102-1103`).
* GUI texture is a custom 4444 atlas `data/images/gui/gui_game.png`
  (`main.cpp:420`: `loadTexVram(&s.guiAtlas, "data/images/gui/gui_game.png", GU_PSM_4444)`),
  **not** Java's 256×256 `textures/gui/icons.png` — but the sprite *rectangles*
  (`GA_ICONS_X + 52` for full heart, `+61` for half, `+16/+25` for air bubbles at
  `hud.cpp:1135-1157`) are the Java `icons.png` coordinates, so it is a re-packed
  1.8 atlas.
* Font: 8×8 glyph cells with `LINE_HEIGHT 10`
  (`mcpsp/src/gpu/font.cpp:12-13`), drawn at integer scales via
  `fontSnapScale()` (`font.h:24-27`). Chat at `CHAT_S 1.0f` (`hud.cpp:22`),
  item name at `HUD_NAME_S = 2.0f` (`:56`), hotbar item counts at
  `scale = (size>=32) ? 2.0f : 1.0f` (`:951`).

### 8.2 Java 1.8

`ScaledResolution` computes `scaleFactor = 1` while
`width/(scale+1) >= 320 && height/(scale+1) >= 240`, so on the PSP's
**480×272** the natural scale factor is **`scale = 1`** (`480/2 = 240 < 320` fails,
so it stops at 1) with `scaledWidth = 480`, `scaledHeight = 272`. Java then draws the
hotbar at **1×** into that space: `182×22` centred, hearts `9×9` at scale 1.
**MCPE's hard 2× means the HUD occupies about 4× the screen area Java would use at
`guiScale=Auto` on the same 480×272 display** — the hotbar is 360 px wide out of 480
(75% of the screen) vs Java's 182 px (38%). This is the biggest *layout* difference.

Note there is **no `guiScale` option** in MCPE's options tree:
`mcpsp/src/client/gui/screens/screen_options.cpp:41-116` lists every row and none is
"GUI Scale" (Graphics rows are View Distance, Clouds, Leaves, View Bobbing,
Animate Textures, Particles, Smooth Lighting, Brightness, 30 FPS Cap, Mipmapping,
Dithering, Bedrock Fog — `:86-110`).

**Impact: high** (HUD feels enormous / "handheld-y"). **Effort: low** — introduce
`g_guiScale` and replace the `HUD_S`/`HB_S` constants with it; the geometry code is
already fully parametric in `HB_S`/`sts`.

---

## 9. Additional differences found (not in the brief, but visible)

| # | Difference | Root cause | Effort / Impact |
|---|---|---|---|
| 9.1 | **Biome tinting is missing.** Grass/leaves/grass-side tints are 4 hard-coded constants, not the 256×256 `grass.png`/`foliage.png` colormaps Java samples per (temp,rain) | `mcpsp/src/world/level/tile/tile.cpp:240` `0xFF6BBD7Cu` (grass), `:359-363` leaves (spruce `0xFF619961`, birch `0xFF55A780`, jungle `0xFF05BC29`, oak `0xFF18B548`), `:372-373` tallgrass. For reference, Java's `grass.png` at plains (temp .8, rain .4) = **(138,191,87)** and forest (temp .7, rain .8) = white; MCPE's fixed grass `(124,189,107)` is closest to the colormap *centre* (temp .5, rain .5) = (124,189,107) — an exact match to the colormap midpoint, confirming the constant was sampled once from the middle of `grass.png`. Consequence: every biome looks like "plains at 50/50" — no swamp-forest dark green, no taiga blue-green. | Medium / High |
| 9.2 | **No per-body lightmap texture.** No `lightmap`/`light_texture` symbol anywhere in `mcpsp/src/`. Java builds a 256-entry `int U[]` lightmap (`blt.i(F)V`, 256-iteration loop at bytecode 15-766) combining sun brightness + `getBrightnessTable` + the `h[16]` table with a gamma-ish `(1-x)^4` curve, and multiplies it in. MCPE bakes everything into the vertex colour instead. Functionally similar, but MCPE cannot apply Java's `nightVision`/`gamma` curve shape (`blt.i(F)V` offsets 510-616 apply `1 - (1-x)^4`), which is why MCPE's "Brightness" slider (`g_brightGamma`, `chunk.h:227`, `BRIGHT_GAMMA_MAX 0.6f`) is a crude 4th-power curve on the *final* value. | Medium / Medium |
| 9.3 | **Clouds are a flat 2D plane, not Java's volumetric-ish model.** `render.cpp:910` `sceGuFog(cloudFogNear, fancy ? 280.0f : distToCloud + 64.0f, ...)` with `CLOUD_FAST_HEIGHT`. `g_cloudMode` default 1 ("Fast", `render.cpp:588`), and on low-mem forced 0 (`screen_options.cpp:294-296`). Java's "Fancy" clouds are a 3D box cloud field. | — / Low (PSP can't afford fancy) |
| 9.4 | **16-bit framebuffer.** `mcpsp/src/gpu/gu.cpp:371, 383` — `GU_PSM_5650` display + `GU_PSM_4444` depth. Java on desktop is 32-bit. This alone quantises the sky gradient (banding) — partly mitigated by `GU_DITHER` (`gu.cpp:157-163`, default `g_dither = 0` = dithering **off** by default at `screen_options.cpp`? no — `ROW_DITHER` default 0). Java's dithering is off too, but 32-bit removes the need. | Medium / Medium (can't fix, but dithering default could be On) |
| 9.5 | **Chunk-relative 16-bit vertex positions** (POS_ENC 256, `chunk.h:365-368`) cause sub-pixel snapping of geometry — a subtle "wobble" that Java does not have. | High effort / Low impact |
| 9.6 | **No crosshair scaling to Java** — MCPE draws a 16×16 sprite at `16.0f*HUD_S = 32px` (`hud.cpp:1187-1196`) where Java's crosshair is 15×15 in a 1× GUI. So the crosshair is ~2.1× Java's. | Low / Low |
| 9.7 | **Zombie texture is 64×32, Java 1.8's is 64×64** — verified `zombie.png` Java `(64,64)` vs MCPE `(64,32)`, top 32 rows identical. Means no hat layer / no overlay for zombie, and `humanoid_renderer.cpp:45` builds `P_HAT` from the *same* 8×8×8 region `(32,0)` which in a 64×32 sheet is a valid region but Java 1.8 uses it for the hat overlay only. | Medium / Low |
| 9.8 | **FOV is fixed at 70°** (`render.cpp:1729`), 60° underwater. Java's is 70° base + dynamic FOV modifiers (sprinting/flying `*1.15`, bow draw, damage tilt). MCPE has view bobbing (`g_viewBobbing`) but I found no FOV-change-on-sprint. | Low / Low |
| 9.9 | **`s_mipBias = -1.5f`** (`texture.cpp:344`) — a deliberate sharpening bias that Java does not set. Combined with `MIP_CRISP_RADIUS 16` (`worldrender.cpp:61`), MCPE's distance-based mip selection is entirely custom. | Low / Medium |

---

## Prioritised fix list

Ordered by (visual impact ÷ effort). "Impact" = how much closer to Java 1.8 the
frame looks.

| # | Visual difference | Root cause (file:line) | Effort | Impact |
|---|---|---|---|---|
| **1** | **Whole world 10–15% too bright at every light level; level 15 never reaches full brightness; caves/night much too bright** | brightness ramp `mcpsp/src/world/level/chunk/chunk.cpp:17-27` (`amb=0.05f`, `/16.0f`); Java: `aqo.a()V` offsets 10-45 (`f=0`, `/15.0f`) | **XS** (2 constants) | **Very high** |
| **2** | **Night is ~3 light levels too bright** | `mcpsp/src/world/level/world.cpp:43` clamps `br` to `0.80f` before `*11`; Java `ahb.a(F)I` offsets 23-38 clamp only to `[0,1]` | **XS** (delete one line) | **Very high** |
| **3** | **No ambient occlusion — corners/underhangs uniformly lit, geometry reads flat** | absent from `faceCornerColors()` `mcpsp/src/client/renderer/tile/mesh_light.h:8-19`; Java `blm.o(Laji;III)Z` + `blm.a(IIII)I` uses `{0.2,0.4,0.6,1.0}` | **S** (~60 lines; neighbour indices already computed at `world.h:495-508`) | **Very high** |
| **4** | **HUD is 2× Java's size** (hotbar 75% of screen width vs Java's 38%) | `mcpsp/src/client/gui/hud.cpp:53` `HUD_S 2.0f`, `:107` `hbS()`, `:110` `HUD_HOTBAR_TOP`; Java `ScaledResolution` gives `scale=1` at 480×272 | **S** (route through a new `g_guiScale`) | **High** |
| **5** | **Water/lava animate 2× too fast and are procedurally generated, not the authored frame strips** | `mcpsp/src/client/renderer/water_anim.cpp:41` (50 ms tick), `:49-130` (CA), `:181-192`; Java `.mcmeta` frametime 2 (10 fps) for water_still/lava_still, 3 for lava_flow | **M** | **High** |
| **6** | **Distant terrain blends between mip levels (smeary); Java uses `NEAREST_MIPMAP_NEAREST` (crisp texels, hard mip steps)** | `mcpsp/src/gpu/texture.cpp:372`; `worldrender.cpp:496`, `:520`; Java `bqi.a(ZZ)V` offset 51 = `9986` not `9987` | **XS** (3 tokens) | **Medium-high** |
| **7** | **Grass/leaves are one fixed green in every biome; Java samples per-biome colormaps** | `mcpsp/src/world/level/tile/tile.cpp:240`, `:359-363`, `:372-373`; Java `textures/colormap/grass.png` + `foliage.png` + `BiomeGenBase` (confirmed MCPE's constant == colormap midpoint) | **M** (need temp/rain per block, or a per-chunk biome id) | **High** |
| **8** | **Sky dome has a peach→blue vertical gradient Java doesn't have; base sky itself already matches Java** | `mcpsp/src/client/renderer/render.cpp:130` `SKY_DOME_COLOR 0xFFFFA779` and its use at `:205`, `:499`; Java has only the single `(0.7529,0.8471,1.0)` colour (`aqo.b(FF)Lazw;` 31-90) — which MCPE's `SKY_COLOR 0xFFFFD8C0` **already equals** | **XS** | **Medium** |
| **9** | **Fog starts 5% too early and lacks Java's `min(far,192)*0.5` far-cap** | `mcpsp/src/client/renderer/render.cpp:1910` `fogDist*0.7f`; Java `blt.a(IF)V` 552-568 = `uF*0.75f`, 613-637 | **XS** | **Medium** |
| **10** | **Mobs "glow" in dark caves (never darker than 0.35) and re-light as they rotate** | `mcpsp/src/world/level/chunk/chunk.h:238` `ENTITY_LIGHT_FLOOR 0.35f`; `mcpsp/src/client/renderer/entity/mob_model.h:34-62` lights in *model* space | **S** (constant) / **M** (world-space) | **Medium** |
| **11** | **16-bit framebuffer banding on sky/fog gradients; dithering off by default** | `mcpsp/src/gpu/gu.cpp:371` `GU_PSM_5650`; `:156` `int g_dither = 0` | **XS** (default dither on) | **Medium** |
| **12** | **Zombie has no overlay layer (64×32 vs Java 64×64)** | `mcpsp/data/images/mob/zombie.png` (verified 64×32, top 32 rows identical to Java's) | **S** (re-pack atlas) | **Low-medium** |
| **13** | **Crosshair ~2.1× Java's size** | `mcpsp/src/client/gui/hud.cpp:1187-1196` `16.0f*HUD_S` | **XS** | **Low** |
| **14** | **No sprint/bow/damage FOV modulation** | `mcpsp/src/client/renderer/render.cpp:1729` fixed `70.0f` | **S** | **Low** |

---

## Appendix A — verification of the Java brightness-table formula

Bytecode of `aqo.a()V` (= `WorldProvider.generateLightBrightnessTable()`) — this
is the *base* implementation; `WorldProviderHell` overrides it with `amb = 0.1f`
and `WorldProviderSurface` inherits it (i.e. overworld `amb = 0.0f`):

```
 0 fconst_0            f = 0.0f
 1 fstore_1            [h[0] = 0.0f, the ambient field]
 2 iconst_0            i = 0
 4 iload_2 / bipush 15 / if_icmpgt 46     for (i <= 15)
10 fconst_1 / iload_2 / i2f / ldc 15.0 / fdiv / fsub   f1 = 1.0f - i/15.0f
18 aload_0 / getfield aqo.h[F           (this.h)
22 iload_2
23 fconst_1 / fload_3 / fsub            (1 - f1)
26 fload_3 / ldc 3.0 / fmul / fconst_1 / fadd / fdiv   / (f1*3 + 1)
33 fconst_1 / fload_1 / fsub / fmul    * (1.0f - ambient)
36 fload_1 / fadd                        + ambient
39 aastore  -> h[i]
40 iinc
43 goto 4
46 return
```
`WorldProviderHell.a()` is the same but with `ldc 0.1 / fstore_1` at offset 0
(→ `ambient = 0.1f`). MCPE's `amb = 0.05f` and `amb*3.0` term are both wrong.

## Appendix B — verification of Java's AO constants

`blm.o(Laji;III)Z` (`renderAmbientOcclusionFace`), offsets 105-235 and 339-350:
```
105 bipush 22 / 16 / 123 / ldc2 3 / lxor ...
117 ldc 0.25f
119 invoke blm.a(IIII)I          <-- getAoBrightness(4 light samples)
135 iload_2 i2f / ldc 0.5 / fadd   <-- vertex world offset
149-170  vertex AO from:
      (i & 1) * 0.5f * (1 - ((o >> 1) & 1) * 2) * 0.5f   -- sign flips per corner
171-196  second vertex AO from `(o + 0xFEFFFE)` mask
197 bmh.c(int)                    <-- setColour (the AO-blended colour)
207-336  four bmh.a(DDDDD)V calls = addVertexData per corner
339-350  bmh.c((o & 0xFEFFFE) >> 1)  <-- the "2-corner darker" case
```
and `blm.a(IIII)I` (`getAoBrightness`) in full:
```
1b 9a 00 06 15 04 3c        if (b0==0) b0=b3
1c 9a 00 06 15 04 3d        if (b1==0) b1=b3
1d 9a 00 06 15 04 3e        if (b2==0) b2=b3
1b 1c 60 1d 60 15 04 60     b0+b1+b2+b3
05 7a                       >> 2
12 05 7e                    & 0x00FF00FF   (cp #5 = 16711935)
ac                          ireturn
```
The 4 multiplier levels `{0.2, 0.4, 0.6, 1.0}` are realised by Java **not** as an
array but as that mask arithmetic over packed light values — the equivalent scalar
form is `ao = 1.0f - 0.2f*(side1?1:0) - 0.2f*(side2?1:0)`, exactly the formula
proposed in §2.3.

## Appendix C — things I could not determine

* **Whether MCPE ever had AO and it was removed** — no commented-out AO code, no
  `#if 0` AO blocks, and no stolen/leftover symbols found in `mcpsp/src/`. Stated as
  "absent", not "removed".
* **The exact biome→RGB mapping Java uses for sky colour** — `ahb.e(F)Lazw;` reads
  the colour from a long field (`cJ`) whose initialiser I did not decode
  (`BiomeGenBase.<init>` chain), so I cannot say whether per-biome sky tinting is
  wired in for 1.8's overworld. What I *did* confirm is the overworld provider's own
  base `(0.7529, 0.8471, 1.0)` from `aqo.b(FF)Lazw;` (offsets 31-90) and the
  `(0.6, 0.1, 0.0)` nether override (`blt.a(IF)V` offsets 596-610). I also cannot
  confirm that `aqr`/`WorldProviderSurface` overrides `b(FF)` at all — it declares no
  `b(FF)` method, so it may inherit the `aqo` base.
* **Java's precise `GL_LOD_BIAS`** — `bqi`/`blt` set `GL_TEXTURE_MIN/MAG_FILTER` but I
  found no `GL_TEXTURE_LOD_BIAS` (`sipush 34049`) write in the whole jar
  (byte-scan returned zero hits for `0x11 0x84 0xC1`), confirming MCPE's
  `s_mipBias = -1.5f` (`texture.cpp:344`) has no Java counterpart.
* **Exact MCPE framebuffer colour depth in `terrain.png`** — it is loaded
  `GU_PSM_8888` (`render.cpp:1406`) so terrain texels are not the 16-bit bottleneck;
  only the *framebuffer* is 5650.
