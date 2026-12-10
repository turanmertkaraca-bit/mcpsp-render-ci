# MCPSP — Handoff for next session

Minecraft Pocket Edition port for PSP, built from scratch in C++ (not the
2.1 / 1.9.9 zips in `/shared`, those are unrelated reference builds). Goal is
visual + gameplay parity with **1.7-style PC Java** (`/shared/client.jar.zip`).

Read this before touching anything. It exists because a previous session burned
many hours re-deriving the same facts.

---

## 1. Directory map (everything lives on the device, not in a repo root)

Working dir: `/data/user/0/com.aistudio.spindle.mkrvxp/files/projects/playground`

```
mcpsp/          THE SOURCE. 439 .cpp/.h files, ~44k lines. Builds to mcpsp/EBOOT.PBP
pspgame/        CI feed: only EBOOT.PBP + data/ (no audio). CI watches ONLY this.
mcpsp/data/     assets (96 files, 88 MB) — gui, skins, lang, sound, fonts
shared/         bind-mounted view of the PSP card (/shared on device)
tools/          preview_inventory.py — offline inventory layout renderer
out/            CI commits frames + logs here (f_15s.png … f_900s.png, ppsspp.log)
work/           jar decompile scratch, optf reverse-engineering, EVIDENCE_INDEX.md
ref/            optf/ (reference PSP build) + pc_art/
backup/         tarballs of mcpsp/src, take one before big refactors
.github/workflows/psp-render.yml   the render harness
```

**`mcpsp/` is in `.gitignore`.** Only `pspgame/`, `ci/`, `out/` and the workflow
are tracked. To publish a new build you must `cp mcpsp/EBOOT.PBP pspgame/EBOOT.PBP`
and commit *that*. Easy to forget and wastes a CI run.

---

## 2. Build

```sh
export PSPDEV=/opt/pspold/pspdev-aarch64
export PATH=$PSPDEV/bin:$PATH
cd .../playground/mcpsp && make -j4
```

psp-gcc 11.2.0, aarch64-hosted. `TARGET = mcpsp-menu`,
`PSP_EBOOT_TITLE = Minecraft Pocket-Edition`. Output `mcpsp/EBOOT.PBP` (~2.2 MB).

Full build from cold is roughly 6–9 minutes at `-j4`. Always grep the output:

```sh
make -j4 2>&1 | grep -E 'error|Error'
```

Warnings are numerous and pre-existing; ignore them, but do not add new ones.

---

## 3. Testing — the CI render harness

There is **no local GL stack and no PSP**. Verification happens on GitHub
Actions: PPSSPP under Xvfb + Mesa llvmpipe, screenshots committed back to `out/`.

Repo: `turanmertkaraca-bit/mcpsp-render-ci` (remote `origin`).
Trigger: push to `pspgame/**`, `ci/**`, or the workflow file itself.

### Cycle cost — this is the thing that eats sessions

**Each run is ~10–12 minutes wall clock.** It captures f_15s … f_900s (50 frames,
15-minute run). The previous session wasted hours launching one run per
hypothesis. Do not do that. Rules:

1. Batch *all* independent changes into one push.
2. Prefer reading source over probing with runs.
3. If you must instrument, dump **everything you need in one build** — never one
   variable per run.
4. Poll with `git fetch` + `git log origin/main -1`, roughly every 5 min. Do not
   spin tightly; the run tool will flag a doom loop if you repeat a call
   identically (it counts *identical args*, so vary it or just `sleep`).

### Getting data back out of CI

CI commits only `out/`. The game's `printf` **does not** appear in
`out/ppsspp.log` (it is PPSSPP's own log). To get game-side truth, write a file
and add a copy step to the workflow. Pattern that worked:

```cpp
FILE* f = fopen(savePath("inv_diag.txt"), "a");   // savePath = next to EBOOT
fprintf(f, "...\n"); fclose(f);
```

```yaml
# in the "Commit results to out/" step
find "$HOME/.config/ppsspp" -name 'inv_diag.txt' -exec cp -f {} out/ \; 2>/dev/null || true
```

**Remember to remove both the instrumentation and the copy step afterwards.**
The last session shipped a magenta debug rect into a delivery build by accident.

### Reading frames

Frames are 480×272 PNG. Analyse with PIL, not by eye:

```python
from PIL import Image; from collections import Counter
im = Image.open('out/f_900s.png').convert('RGB'); px = im.load()
c = Counter(px[x,y] for y in range(272) for x in range(480))
print(c.most_common(6))
```

Watch out: a frame that *looks* unchanged may be the **previous** commit's
`out/` — verify `git log origin/main` actually advanced, and that the pushed
`pspgame/EBOOT.PBP` md5 matches your local build.

**Better than histograms: decode the glyphs.** Colour statistics answered "is
there a panel" (yes) while the panel's text was unreadable and an item list was
covered by a grey box. To read text off a frame, threshold and print the grid:

```python
for y in range(y0, y0+8):            # 8px glyph cell
    print(''.join('#' if px[x,y][0] < 90 else '.' for x in range(x0, x0+60)))
```

That is how the "Inventory" caption was located at screen (160,59) = texel
(8,6) — the *old* position, which also dated the frame: the `out/` PNGs were
from the pre-fix build even though CI on the newer commit had already gone
green. Always confirm a frame post-dates the change you are checking, e.g. by
sampling a texel whose colour must differ (the asset has recess grey at
(88,26) and panel face at (98,18); the fixed build draws a slot at the former).

### Scripted input (autotest)

`mcpsp/src/main.cpp` has a hidden driver, active only if `data/autotest.txt`
exists next to the EBOOT:

```
wait <frames>
press <BUTTON>
hold <BUTTON> <n>
```

BUTTON ∈ CROSS, CIRCLE, SQUARE, TRIANGLE, UP, DOWN, LEFT, RIGHT, START, SELECT,
LTRIGGER, RTRIGGER (no `PSP_CTRL_` prefix). This is how you drive the UI in CI —
it is the correct tool for reaching screenshots of menus/inventory.
`pspgame/data/autotest.txt` must NOT be present in a delivery build.

---

## 4. Delivery

User wants builds pushed **to the PSP over FTP** at
`psp/game/<game name>/`. Here `/shared` *is* the FTP-mounted card (bind mount),
so writing to `/shared/PSP/GAME/<name>/` is the delivery. No FTP client needed.

Current delivery:

```
/shared/PSP/GAME/Minecraft Pocket-Edition/
    EBOOT.PBP          (title: Minecraft Pocket-Edition)
    data/              (all runtime assets, minus autotest.txt)
```

Ship the **whole folder** (EBOOT + data), not just the EBOOT. Older folders
`PSP/GAME/MCPSP/` and `PSP/GAME/MCPSP_INF/` exist from earlier sessions — leave
them alone.

---

## 5. Known issues / priorities

### 5.0 STATUS UPDATE — several of the below are now FIXED (session of 2026-12-09)

Read this before acting on 5.1 / 5.3; the text underneath is the original
diagnosis and is kept only for context.

**FIXED this session:**
- **5.1 inventory unreachable — FIXED.** `kComboInv` is now
  `{ true, true, true, false }` (layouts 1–3 have the L+R combo) and the HUD hint
  draws the shoulder pair via `controlSchemeInventoryIsCombo()` instead of
  silently rendering nothing. Layout 4 keeps its Triangle binding.
- **Survival inventory cursor — FIXED.** `inventoryDrawPc()` never drew a cursor
  (the only cursor draw was dead code after an unconditional `return` in
  `inventoryDraw()`). Now draws a selection frame. `INV_COLS` was 6 while the PC
  grid is 9 wide, so navigation could reach 27–35 which are never rendered;
  now `INV_COLS 9` + cursor capped to the 27 drawn slots.
- **UI scale — INTEGER ONLY (corrected 2026-12-10; the 1.5f below was a bug).**
  A previous pass "unified" everything onto `g_guiScale = 1.5f`, which is what
  produced the smeared text and the Crafting/Armour overlap. 1.5 is not an
  integer and the bitmap font is an 8x8 cell with 1px strokes, so a 1.5x
  resample turns every stroke into an uneven 1/2px run. Meanwhile `menu.h`
  `UI_SCALE` was still 2.0, so menus stayed sharp while the inventory was mush.
  And a 249px panel centred at 480x272 has its bottom edge at y=260, while the
  button-hint row starts at `UI_HINTS_Y = 255` — hence hints painted over the
  panel. Now: `UI_SCALE 2.0f`, `g_guiScale 2.0f`, `PC_INV_S 1.0f` (176x166 at
  scale 1 is the authentic 1.7.10 layout, crisp, bottom edge 219, clears the
  hints). `menu.h` has `PANEL_FITS_ABOVE_HINTS` static_asserts so this cannot
  regress silently. Verified the assert fails on the old 249px panel.
- **Ambient occlusion — ADDED.** Java-style per-vertex AO in
  `faceCornerColors()` (`mesh_light.h`), cube + partial faces, multipliers
  1.0/0.8/0.6/0.4 from 0.2-per-opaque-neighbour. Skipped on the flat path and on
  emissive blocks; liquids skipped (Java does not AO water).
- **Fog start** 0.70 → 0.75 (`render.cpp`).
- **CI harness is now a real test.** `util/diag.*` telemetry (heap via
  `mallinfo`, world mem, free system mem, frame counter, leak slope), crash gate,
  hang gate that distinguishes a static menu from a frozen frame, EBOOT
  staleness guard, `tools/report.py` verdict. Autotest scripts live in `ci/`.

**ALREADY APPLIED before this session (do NOT "fix" these again — the old
analysis docs are stale on them):**
- `chunk.cpp` brightness ramp is already `amb = 0.0f`, `/15.0f`.
- `world.cpp` sky darken is already clamped to `[0,1]` (no 0.80 cap).
- `water_anim.cpp` already ticks at 0.10 s.

**DISPROVED (do not "fix"):**
- Mip filter. The claim that Java uses `NEAREST_MIPMAP_NEAREST` is **wrong**:
  Java's `TextureMap` uploads the block atlas via
  `uploadTextureMipmap(..., false, false)` → `GL_NEAREST_MIPMAP_LINEAR`, which is
  exactly what `texture.cpp:372` already does. Leave it alone.

**VERIFICATION STATUS as of 2026-12-10 end of session (read this first):**

| screen | code fixed | verified how | real GPU frame? |
|---|---|---|---|
| PC survival inventory | yes | decoded glyphs off a CI frame + 45-recess flood fill | **yes — confirmed** |
| crafting tabs | yes | static_assert + offline raster | no |
| furnace | yes | offline raster + warm-pixel counts | no |
| chest | yes | 63/63 + 90/90 slot rects vs flood-filled art | no |
| creative inventory | yes | decoded caption glyphs + probes on a real frame | **yes — confirmed** |
| options / dead / pause / title / sign / bed / create | options+dead fixed, rest clean | offline raster + glyph decode | options/dead: no |

Evidence for the inventory row above, from run `191de09` (f_400s.png), which
post-dates the slot fix. Sampling the panel at its draw origin (152,53):
recess grey (136) at the NEW coords (88,26), (144,36), (8,8), (8,142) -- and
bare panel face (204) at the OLD result coord (154,28). The "Inventory"
caption decodes at texel (88,16) in glyph cells, i.e. where the fix put it, not
the old (8,6). That is the fix confirmed on the real GPU, not offline.

The gap that mattered — now CLOSED for creative too. Run `d4bbfe4` used
`ci/autotest/screens/creative.txt` (temporarily made the push default, then
reverted). diag marks confirm it reached and stayed in the screen:
`in_game` -> `creative_open` -> `tab_next` -> `tab_next_2` -> `scrolled` ->
`settled`, all `state=game.inv`, verdict PASS, full 900 s window, no stalls.
Verified on the frame: the panel occupies the left 2/3 with the icon tab strip
down the left edge, and the selected-tab caption decodes as "Tools" at 2x in a
region of exactly three colours (51/63/254) -- i.e. crisp, and proof that the
TRIANGLE tab switch actually changed tabs rather than doing nothing.

 Every existing autotest builds a SURVIVAL world, so
`inventoryDraw()` always took the `inventoryDrawPc()` branch. Four layout fixes
are sitting in that function verified only by an offline mirror of the draw
path. `ci/autotest/screens/creative.txt` is now written to reach it (Game Mode
pill -> RIGHT -> Creative), but the workflow only selects a non-default script
via `workflow_dispatch`, and a plain push always falls back to
`ci/autotest_inventory_direct.txt` (see the `AUTOTEST="${AUTOTEST:-...}"` line
in `psp-render.yml`). To actually capture it, either dispatch the workflow by
hand with `autotest=ci/autotest/screens/creative.txt`, or temporarily change
that workflow default. **Do not treat the creative screen as verified until
that run exists.**

Two other known-unverified items: item icons `ITEM_CLOCK`/`ITEM_COMPASS` are
`-1` in `kItemIcon` and there is no clock/compass art in `gui_blocks.png`, so
they render as blank cells on the hotbar too -- pre-existing asset gap, not
introduced here.

**Session 2026-12-10 (UI parity pass, cont.):**
- **Furnace gauge — FIXED.** `getLitProgress(16)` was anchored to source row 40
  of a sprite cell whose rows 38-39 are transparent, so at progress 1 and 2 the
  overlay drew a fully transparent quad (a burning furnace showed a *dark*
  gauge) and the top three steps were identical because the ink stops at row
  37. The flame cell is 13x13 ink inside a 16x16 cell; the arrow is a full
  22x15. That asymmetry was the bug. Measured warm-pixel counts now rise
  monotonically 0 -> 20 -> 28 -> ... -> 244.
- **Chest screen — REWRITTEN.** It never loaded `generic_54.png`; it drew two
  invented nine-patch panes with a 3-wide scrolling grid. Now blits the real
  art. `data/images/gui/chest.png` is `generic_54.png` cropped to 176x222 (the
  exact region `GuiChest` samples), drawn as the two blits vanilla does
  (`(0,0,176,rows*18+17)` then `(0,126,176,96)`). Panel is 176x168 single /
  176x222 large, `ySize = 114 + 18*rows`. Verified all 63 single / 90 large
  slot interiors land exactly on a measured 16x16 recess, 0 misses.
  NOTE the asset had to be copied into **both** `mcpsp/data/` and
  `pspgame/data/` -- they are separate directories, and a missing runtime asset
  silently degrades to flat rects rather than failing loudly.
- **Trap worth repeating:** for `chest.png` the shared player block sits at
  y=140/158/176/hotbar 198, NOT the 84/142 you get from `inventory.png`. Each
  container sheet pastes that block at a different offset; always measure the
  sheet you are actually drawing.

**Session 2026-12-10 (UI parity pass):**
- **PC inventory slot grid — FIXED.** The 2x2 craft slots were drawn at
  (98,18)/(116,18)/(98,36)/(116,36) and the result at (154,28). Those are
  Java's `ContainerPlayer` slot `xDisplayPosition` values, i.e. *model*
  coordinates, not texture coordinates. The 1.7.10 art paints the recesses 10
  texels left and 8 down, so items were floating in the gaps BETWEEN the drawn
  slots. Cost me a detour: I "measured" (87,25) first because I took the 1px
  bevel as the origin; the 16x16 interior is (88,26). Method that actually
  works: flood-fill every 16x16 `(139,139,139)` region in
  `data/images/gui/pc_inventory.png` — it returns exactly 45 recesses and
  settles every coordinate:
  armour (8,8) pitch 18; 2x2 (88,26)/(106,26)/(88,44)/(106,44); result
  (144,36); main 3x9 (8,84); hotbar (8,142). Armour column had never been
  drawn at all. Beware: the asset face is `(198,198,198)` but it renders as
  `(204,204,204)` through PSM4444, so exact-colour scans of a *screenshot*
  silently miss recesses — compare against the asset, not the frame.
- **Crafting category tabs — FIXED.** Fourth tab ended at y=258 vs
  `UI_HINTS_Y=255`, so 3px of tab art sat under the button hints. Column now
  starts at 3 units (ends 252) with the inter-tab gap preserved.
- **`tools/look.py` smear probe — REWRITTEN, and the first version was wrong.**
  It counted distinct luminance buckets, which does not measure smear at all: a
  deliberate 9-colour palette tripped it while being pixel-crisp, and a sky
  gradient tripped it at 52% on a frame containing no text. It now measures
  pixels that fall *between* the image's own palette entries (the actual
  signature of a fractional resample) and skips patches whose luminance
  contrast is below 120. Validated: crisp 0.0%, 1.5x-smeared 5.5%, sky
  skipped. Lesson: a probe that fires on everything proves nothing — always
  check it against a case that should pass.

**STILL OPEN:** biome colour tinting (grass/leaves use hard-coded constants
instead of the 1.7.10 colormaps; needs per-column temp/rain + a save-format
bump, ~1.5–2 days), the §5.2 villages subsystem, and the §5.3 black preview box.

### 5.1 Inventory is unreachable on the default control scheme — WAS a CONFIRMED BUG (now fixed)

This is why the user "has no controls for inventory". Root cause found:

- `g_controlScheme` defaults to **0** (`screen_controls.cpp:21`).
- `ACT_INVENTORY` (`0x08000000`) is only ever produced by
  `controlSchemeCombos()`, which is gated on `kComboInv[scheme]`.
- `kComboInv = { false, true, true, false }` → **scheme 0 has the combo off.**
- `controlSchemeRemap()` early-returns untouched for scheme 0, and scheme 0's
  `kPhys[0]` entries for all four `ACT_*` slots are `0`.
- Therefore on the default scheme `ACT_INVENTORY` can never be set.

The only surviving path is an obscure one in `player.cpp:491`:

```cpp
if (((pressed & PSP_CTRL_LTRIGGER) && inventory->selected == HOTBAR_SLOTS)
    || (pressed & ACT_INVENTORY))
```

i.e. press LEFT until the selection wraps past slot 0 to the sentinel
`HOTBAR_SLOTS`, *then* press LTRIGGER. Nobody discovers this. Note LTRIGGER is
also `USE`, so it is doubly confusing.

**Fix direction:** give the inventory a real, discoverable binding on all four
schemes (e.g. `SELECT`, or START long-press), and surface it in the HUD hint row
(`hud.cpp:1411` already calls `hudHint(&h[n], ACT_INVENTORY, "Inventory")` —
so the hint is *advertised* while being unreachable). Verify with the autotest
driver, not by hand.

Secondary: check the in-screen inventory navigation once reachable.
`player.cpp:277+` handles both creative and survival paths; survival uses
`g_invCursor` + `invHeaderButton()` and was never exercised.

### 5.2 No villages / structures — CONFIRMED ABSENT

`grep -ri village src/` returns **nothing**. Worldgen has no structure system:

- `src/world/level/levelgen/`: `mcpegen.*` (terrain), `biome.*`, `gen_features.*`
- `gen_features.h` exposes exactly two feature types:
  `GEN_FEATURE_CAVES`, `GEN_FEATURE_VEGETATION`, both default **off**
  ("Generate Caves" = false, "Extra Vegetation" = false).

So the world the user ran around for half an hour is bare terrain by design.
Villages/structures are a **new subsystem**, not a bug fix. Scope it explicitly
(1.7 villages: 5×5 well, buildings, roads, villagers, doors, farms). Reference
implementation is `/shared/client.jar.zip` (Java 1.7, obfuscated; `work/jar*`
holds decompile scratch — `Village`, `VillageDoor`, `VillageWell`, `ComponentVillage*`).

### 5.3 Inventory player-model preview box renders black — COSMETIC, STOPPED

The PC inventory panel art (`data/images/gui/pc_inventory.png`) has a black rect
at art-space (26..74, 8..70) where Java draws the player. `inventoryDrawPc()`
calls `playerModelRenderPreview()` there. Proven:

- the call **is** reached and `skinTexture()` is **non-null** (confirmed via the
  CI diag file: `skinTex=0x8c72278`);
- a magenta `guiFill` rect at the same coords rendered perfectly, so geometry,
  scissor, depth and the 3D transform are all fine;
- the 3D `sceGumDrawArray` still emits nothing.

Suspicion for whoever picks it up: something in the GU state left by the GUI path
before `drawPlayerBody()` — check `GU_TEXTURE_2D` / blend / `sceGuTexScale` and
compare against `screen_armor.cpp`, where `playerModelRenderPreview()` is known to
work. **User has explicitly deprioritised this. Do not spend CI cycles on it.**

---

## 6. Landmines

- `mcpsp/` is gitignored — copying to `pspgame/` is a manual step.
- Game `printf` never reaches `out/ppsspp.log`.
- Stale `out/` frames masquerade as new results. Check md5 + log advance.
- Remove diagnostics before delivery (a magenta rect nearly shipped).
- `data/autotest.txt` in a delivery build would drive the player's inputs. It was
  TRACKED in git until 2026-12-09; it is now gitignored and CI injects it from
  `ci/autotest*`, so a delivery build cannot ship one.
- **PPSSPP cannot render locally on this host.** The aarch64 AppImage needs
  glibc 2.38 but the box is Debian 12 / glibc 2.36; GL context creation fails
  (`glx: failed to create drisw screen`) and Vulkan/lavapipe segfaults. A window
  opens at 480x272 and stays black. There is no docker/podman to bridge it.
  Do not claim local visual verification — CI is the only renderer.
- **Parity reference is `shared/client.jar.zip`, which IS 1.7.10** (64x32
  steve.png, no granite/diorite/andesite, no blockstates/models JSON, 356
  per-block textures). `ref/optf/client.jar` is a DIFFERENT, much older jar
  (flat gui/gui.png + terrain.png + mob/char.png, 881 classes) — never use it as
  a 1.7.10 reference.
- `.o`/`.d` files sit next to sources in `mcpsp/src/`; don't commit them.
- Paths: `assetPath()` prepends the EBOOT's dir; bare relative paths only work
  when launched from the game folder. Prefer `assetPath()`.
- Skins: `skin_option` is empty until `options.txt` exists, so a fresh profile
  falls back to `data/images/skins/skin.png`. `textureLoad16` with `GU_PSM_5551`
  preserves alpha correctly.

---

## 7. Suggestions for a subagent-heavy session

Good split (these are genuinely independent, run them in parallel):

1. **Inventory controls** — fix `ACT_INVENTORY` binding across all schemes, add
   HUD hint correctness, exercise survival + creative navigation. Touches
   `screen_controls.cpp`, `player.cpp`, `hud.cpp`. Add an autotest script proving
   it opens.
2. **Structures/villages** — research `client.jar.zip` for 1.7 village layout,
   then implement a structure system in `levelgen/`. Large; give it its own
   session. Touches `world/level/levelgen/` only, so low conflict with (1).
3. **Inventory preview model** — low priority, only if idle. Needs a PPSSPP GU
   state expert; one CI run with batched instrumentation.

Keep each subagent's write scope disjoint (the three above barely overlap). Have
them report file lists rather than dumping diffs, and batch all CI pushes — each
push is 10+ minutes.

Before any refactor, snapshot:

```sh
tar czf backup/mcpsp_src_$(date +%Y%m%d_%H%M%S).tar.gz -C mcpsp src data
```
