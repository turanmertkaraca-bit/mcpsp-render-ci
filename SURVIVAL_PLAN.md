# MCPSP — Survival 1.7.10 Release Plan

Date: 2026-12-10 · Target: **classic survival only**. Out of scope: nether,
end, and creative as a shipping feature (creative stays as a debug path but
gets no further work).

The goal is a stable survival game you can play for a long time: hunger, craft,
smelt, explore, find villages and temples.

---

## 0. Ground truth measured this session (do not re-derive)

Verified by grep/read, not from the older analysis docs (which have already
been wrong twice).

| subsystem | state | evidence |
|---|---|---|
| health | EXISTS | `player.h getMaxHealth()=20`, HUD hearts at `hud.cpp:1117,1152` |
| **hunger** | **ABSENT** | zero hits for `hunger/foodLevel/saturation/exhaustion` anywhere in `src/` |
| food | partial | `food_item.cpp` calls `player->heal(nutrition)` directly; refuses to eat at full health |
| regen | crude | `local_player.cpp:83` heals 1 HP every 240 ticks unconditionally |
| crafting | GOOD | `recipes.cpp` has ~100 shaped recipes (tools, armour, doors, redstone bits, bed, cake…) |
| smelting | partial, 2 defects | `furnace_tile_entity.cpp:72 furnaceResult()` |
| structures | **ABSENT** | zero hits for `village/structure/dungeon/temple/mineshaft` in levelgen |
| biomes | EXISTS | `biome.h` MCPE set: tundra/savanna/desert/swamp/taiga/shrub/forest/plains/seasonal/rain |
| mob spawning | EXISTS + wired | `MobSpawner::tick` called from `Level::tickEntities` (`level.cpp:339`) |
| difficulty | EXISTS | `difficulty.h`, default NORMAL (`main.cpp:326`) |
| day/night | EXISTS | `World::time` (long) |
| save/load | EXISTS | health + inventory persisted (`level_storage.cpp:175,222`) |
| UI screens | broad | 24 screens under `gui/screens/` |

### Two traps found during recon
1. **`ents=0` in a diag run does NOT mean spawning is broken.** `MobSpawner::tick`
   returns early when `player->inventory->isCreative()` (`mob_spawner.cpp:284`).
   My creative-mode capture therefore had no mobs by design. Judge spawning only
   from a SURVIVAL run.
2. **`kItemIcon[ITEM_CLOCK-256]` and `[ITEM_COMPASS-256]` are `-1`** in
   `gpu/item_icons.h`. That is harmless today because `drawBlockIcon` tries
   `itemAnimIcon()` first (`hud.cpp:409`) and both atlases exist
   (`data/images/item/watch-atlas.png`, `compass.png`). But if either atlas ever
   fails to load, those two items silently become *invisible* cells rather than
   falling back. Low priority, worth a guard.

---

## 1. Scope cut — what we are NOT doing

Explicitly dropped so the work stays finishable:

- **Creative mode**: no more work. It stays in the build as a debug convenience.
  (This cancels the creative-inventory polish that was in flight.)
- **Nether / End / portals**: out. `nether_reactor` code can stay dormant.
- **Multiplayer / external servers**: out (`screen_join`, `screen_addserver`
  stay as dead UI).
- **The black player-preview box** (handoff §5.3): still deprioritised.
- **Biome colour tinting**: deferred *unless* it turns out cheap; it needs
  per-column temp/rain + a save bump. Judged after P1–P4.

---

## 2. Work packages

Designed so each package owns a **disjoint set of files**. That is the only
thing that makes parallel agents safe here — this session already had two agents
write into the shared tree by accident.

### P1 — Hunger system  (the headline gap)
Owner files: `world/entity/player.h`, `world/entity/player.cpp`,
`world/entity/local_player.cpp`, `world/item/food_item.cpp`,
`world/item/food_item.h`, `client/gui/hud.cpp` (food bar only),
`world/level/storage/level_storage.cpp` (persist food values).

Implement 1.7.10 `FoodStats` semantics:
- `foodLevel` 0..20, `saturation` 0..foodLevel, `exhaustion` 0..4.
- Exhaustion from: walking/jumping/sprinting/attacking/mining/damage taken.
- When exhaustion ≥ 4: subtract 1 from saturation, else from foodLevel.
- Natural regen only at foodLevel ≥ 18, costing saturation/food.
- Starvation damage at foodLevel 0, on Normal/Hard, not Peaceful.
- Food items get `nutrition` **and** `saturationModifier`; remove the
  "only eat when hurt" gate and the instant `heal()`.
- HUD: 10 drumstick icons right-aligned above the hotbar, mirroring hearts.
  Saturation is not drawn (vanilla doesn't).

Acceptance: hunger drains while moving, eating restores it, regen gated at 18,
starvation kills at 0 on Normal, values survive save/load.

### P2 — Structures
Owner files: new `world/level/levelgen/structures.*` (or
`feature_village.cpp`, `feature_temple.cpp`, `feature_dungeon.cpp` +
`features_common.*` registration), and `gen_features.*` for toggles.

Additive only — must not touch existing feature files beyond registration.
- **Village**: 1.7 layout (5x5 well, planks/cobble buildings, gravel paths,
  doors, farms). Villagers may be a follow-up; a village you can find and walk
  through is the requirement.
- **Desert temple**: sandstone pyramid, hidden treasure room.
- **Dungeon**: mossy-cobble room with spawner + 2 chests, underground.
- Placement: seeded per-chunk, biome-aware, deterministic (same seed = same
  world), no cascading chunk generation.

Acceptance: seeded world produces the same structures every load; structures
generate on flat and hilly terrain without floating/buried entrances; a
find-and-photograph autotest reaches one.

### P3 — Smelting parity
Owner files: `world/level/tile/entity/furnace_tile_entity.cpp` only.

**CORRECTED — my original list here was wrong on three counts.** The agent found
a real 1.7.10 client.jar in `shared/` (md5 e6b7a531…, classes dated 2014-06-25,
zero 1.8 markers) and wrote a pure-Python class-file disassembler that fully
parsed 14,688/14,688 methods, then resolved obfuscated names by mapping
`Blocks.<clinit>` field writes to their string literals (`afa` = FurnaceRecipes,
`apg` = TileEntityFurnace, `acu` = EnumFish). Against that ground truth:

- Diamond ore **IS** smeltable in 1.7.10 (`Blocks.diamond_ore -> Items.diamond`,
  xp 1.0). I asserted the opposite from memory. It stays.
- Hardened clay **DOES** exist in 1.7.10 (`Blocks.clay -> Blocks.hardened_clay`);
  I wrongly called it 1.8+. Not added only because this port has no such block id.
- "Red mushroom -> rose red dye" **does not exist** — zero mushroom references in
  FurnaceRecipes. That line in the old code was fabricated and is removed.
- Missing and now added: coal ore, redstone ore, lapis ore (all smeltable in 1.7).
- Fuel: a **bow was incorrectly fuel** (1.7 only burns ItemTool/ItemSword/ItemHoe
  of wood material); bowl and wooden hoe were missing; wooden **double** slab
  burns 300 while single burns 150.

Lesson recorded: I handed an agent a "known defects" list written from memory and
it was ~50% wrong. The agent that verified against the actual jar was right.

Acceptance: a table-driven list of every 1.7 smeltable is covered, with a test
that every entry the pickaxe gets is not accidentally smeltable.

### P4 — Long-run stability + survival autotest
Owner files: `ci/autotest/screens/survival_soak.txt` (new),
`.github/workflows/psp-render.yml` (only if needed), and — carefully —
`world/level/chunk/chunk_cache.cpp` if a leak is proven.

Known concern: the last run shows `sysfree=700KB` and RSS climbing to 14.2 MB.
That is **not yet proven to be a leak** — it may be steady-state. The job is to
*measure first*: a long soak, tick-by-tick heap slope, then fix only what the
data proves. Do not "optimise" speculatively on a 32 MB device.

Also: a survival soak autotest that walks, mines, crafts, eats, and idles for
the full capture window, so the leak slope is measured against real gameplay
rather than a static menu.

Acceptance: heap slope over the soak is ~0 after worldgen settles, or each
growth is explained and bounded; no OOM over 900 s.

### P5 — Survival UI completeness sweep
Owner files: the screens that survival actually reaches:
`screen_pause.cpp`, `screen_options.cpp`, `screen_inbed.cpp`, `screen_sign.cpp`,
`screen_dead.cpp`, `screen_craft.cpp`, `screen_furnace.cpp`, `screen_chest.cpp`,
`screen_worlds.cpp`, `screen_create.cpp`.

Audit only — the class of bug that has bitten twice: anything drawn below
y=255 (hint row), fractional text scale, panel overlapping hints. Add
`static_assert`s where a layout constant is compile-time. No restyling.

---

## 3. Sequencing

P1, P2, P3, P5 touch disjoint files and can run **in parallel**.
P4 must run **after** P1 and P2 land, because it measures the final build.

Recommended: P1+P2+P3+P5 in parallel (4 agents), then P4, then one CI push.

### CI economy (important)
Each CI run is a 900 s capture and the queue has been serial (~15 min per run).
Do **not** push per-package. Batch: integrate all packages locally, build once,
copy the EBOOT once, push once. Use the local `make` for compile errors and
`tools/preview_*.py` + `tools/look.py` for offline layout checks; spend CI only
on things that need a real GPU.

---

## 4. Definition of done (survival release)

- [ ] Hunger: drains, restores, gates regen, starves on Normal, persists.
- [ ] Villages + desert temples + dungeons findable in a seeded world.
- [ ] Smelting matches 1.7 for every practical recipe.
- [ ] 900 s survival soak: stable heap, no OOM, no stalls, 60 fps-ish.
- [ ] Every survival-reachable screen renders in-hint, integer-scaled, unclipped.
- [ ] No creative-only feature required to complete the game loop.

---

## 5. NEWLY FOUND — survival-blocking bug worth fixing next

### 5.1 Tile entities are never persisted (data loss)
`chunkStorageSave()` writes blocks + metadata + light + a CRC and nothing else.
Grep for any save/load path over `Level::tileEntities` returns **zero hits**.

Consequence in survival, and it is exactly the loop this release is about:
- **Chest contents vanish** on quit/reload.
- **Furnace contents vanish**, and so does in-progress cook/burn state.
- **Sign text vanishes.**

All three classes already implement `save()`/`load()` against NBT
(`sign_tile_entity`, `chest_tile_entity`, `furnace_tile_entity`) — the code
exists and is simply never called. That makes this a wiring job, not new logic.

Constraint: `CH_RECORD` is a fixed size and `chunkStorageLoad()` rejects
anything shorter than it, so the chunk format has to either grow a tile-entity
section or keep it in a **separate side file**. A side file is strongly
preferred: it leaves the block record — and therefore existing saved worlds —
byte-compatible, and a missing side file just means "no tile entities".

### 5.2 Structures currently place placeholders, not loot
`feature_dungeon.cpp` and `feature_temple.cpp` substitute a **crafting table**
for a chest and a **cobweb** for the monster spawner, because there is no Level
in the decoration phase. A dungeon with no loot and no spawner is not a dungeon
for a survival player. Once 5.1 exists, chests can hold real loot.

Both need a decision on loot tables (which items, how many rolls) — vanilla's
three dungeon tables are the obvious default.

### 5.3 Soak result (survival, real GPU, 2026-12-11)

Autotest `ci/autotest/screens/survival_soak.txt` ran end to end: every mark
reached through `script_end` -- looked_around, walked, jumped, mined,
inventory open/close, craft open/scroll/close, walked_again, settled.

| metric | value |
| --- | --- |
| verdict | PASS |
| game frames | 1 -> 10381 |
| peak heap | 12.24 MB (was 14.2 MB before this work) |
| entities | 0 -> 42, `entcap=0` (the ceiling never fired) |
| fps | 60 |
| stalls | none |
| hang | OK, 45 distinct frames |

The verdict prints `leak slope = +256539 bytes/min`, but **that number is an
artifact of fitting a line across worldgen and chunk streaming.** Measured over
the settled tail only (t=114..171, 57 s) the growth is **+1,263 bytes/min**, and
the world store moves +128 bytes while entities go 39 -> 42. That is streaming,
not a leak. `tools/report.py` should ignore the pre-settle window before
reporting a slope, otherwise every run with a walking player warns.

The one thing worth attention is `sysfree=700 KB` -- flat across the whole run,
so it is the pool size rather than a leak, but it is thin headroom on a 32 MB
device.
