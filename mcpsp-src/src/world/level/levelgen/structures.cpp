#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"
#include "world/item/item.h"

// ---------------------------------------------------------------------------
// Shared plumbing: the clipped write sink, the seed mixer, the terrain-local
// ground helpers every structure body uses, and the per-chunk dispatcher.
//
// Nothing in this file reads or writes anything outside the chunk named in the
// StructureSink, so a chunk's structure blocks depend only on
// (worldSeed, chunkX, chunkZ). That is what makes a boundary-spanning village
// come out identical when the neighbour chunk is generated later, and it is
// also what keeps the 32 MB heap safe: no neighbour chunk is ever touched, so
// nothing can cascade.
// ---------------------------------------------------------------------------

unsigned int g_structureWrites  = 0;
unsigned int g_structureChunks  = 0;
unsigned int g_structureSkipped = 0;
unsigned int g_structureChests  = 0;

// CHUNK_SY lives in chunk.h (which the host test can include too); mirror it
// here so this file is explicit about the vertical bound it enforces.
static const int kWorldH = CHUNK_SY;

static inline int floorDivChunk(int a, int b) {
    // Floor division: chunk coordinates are signed and go negative west/north
    // of the origin, and the cell grid must tile those too.
    return (a >= 0) ? (a / b) : -(((-a) + b - 1) / b);
}

void structureSinkInit(StructureSink* s, const StructureWorld* world, int chunkX, int chunkZ) {
    s->world    = *world;
    s->chunkX   = chunkX;
    s->chunkZ   = chunkZ;
    s->ox       = chunkX * CHUNK_SX;
    s->oz       = chunkZ * CHUNK_SZ;
    s->writes   = 0;
    s->dropped  = 0;
    s->clipped  = 0;
    s->lootN     = 0;
    s->villagerN = 0;
    s->exactHeight   = 0;
    s->exactSurfKind = 0;
}

bool structurePut(StructureSink* s, int x, int y, int z, unsigned char id, unsigned char data) {
    // The whole point of the sink: a structure is planned in world space but
    // may only ever write into the chunk that is being generated.
    if (x < s->ox || x >= s->ox + CHUNK_SX ||
        z < s->oz || z >= s->oz + CHUNK_SZ ||
        y < 0 || y >= kWorldH) {
        s->dropped++;
        return false;
    }
    if (s->writes >= STRUCT_MAX_WRITES) {
        s->clipped++;
        return false;
    }
    s->writes++;
    g_structureWrites++;
    s->world.put(s->world.ctx, x, y, z, id, data);
    return true;
}

bool structurePutIfAir(StructureSink* s, int x, int y, int z, unsigned char id, unsigned char data) {
    if (x < s->ox || x >= s->ox + CHUNK_SX ||
        z < s->oz || z >= s->oz + CHUNK_SZ ||
        y < 0 || y >= kWorldH) { s->dropped++; return false; }
    if (structureBlock(*s, x, y, z) != BLOCK_AIR) return false;
    return structurePut(s, x, y, z, id, data);
}

void structureClear(StructureSink* s, int x, int y, int z) {
    structurePut(s, x, y, z, BLOCK_AIR, 0);
}

// ---------------------------------------------------------------------------
// Chest loot positions. Same containment rule as structurePut() -- a chest
// may only be *registered* in the chunk that is generating -- because the
// deferred fill (structures_world.cpp) runs per chunk and would otherwise
// reach into a chunk whose Level tile entities do not exist yet.
// ---------------------------------------------------------------------------
bool structureLootAt(StructureSink* s, int x, int y, int z, unsigned char table,
                     unsigned int worldSeed) {
    if (x < s->ox || x >= s->ox + CHUNK_SX ||
        z < s->oz || z >= s->oz + CHUNK_SZ ||
        y < 0 || y >= kWorldH) {
        s->dropped++;
        return false;
    }
    if (s->lootN >= STRUCT_MAX_LOOT) { s->clipped++; return false; }
    StructureLootPos* p = &s->loot[s->lootN++];
    p->x = x; p->y = y; p->z = z;
    p->table = table;
    // Seed from the position, not from a running counter: the same chest keeps
    // its contents whether the chunk was generated first or re-derived later,
    // and two chests in one room never share a roll. Mixed in two passes
    // because structureMixSeed only takes two integers.
    unsigned int posSeed = structureMixSeed(worldSeed, 0x100u + table, x, z);
    p->seed = structureMixSeed(posSeed, 0x200u + table, y, table);
    return true;
}

bool structureVillagerAt(StructureSink* s, int x, int y, int z, unsigned char profession) {
    if (x < s->ox || x >= s->ox + CHUNK_SX ||
        z < s->oz || z >= s->oz + CHUNK_SZ ||
        y < 1 || y >= kWorldH - 2) {
        s->dropped++;
        return false;
    }
    if (s->villagerN >= STRUCT_MAX_VILLAGERS) { s->clipped++; return false; }
    StructureVillagerPos* p = &s->villagers[s->villagerN++];
    p->x = x; p->y = y; p->z = z;
    p->profession = profession;
    return true;
}

int structureHeight(const StructureSink& s, int x, int z) {
    if (!s.world.ready || !s.world.ready(s.world.ctx, x, z)) return -1;
    return s.world.height(s.world.ctx, x, z);
}

unsigned char structureTop(const StructureSink& s, int x, int z) {
    if (!s.world.ready || !s.world.ready(s.world.ctx, x, z)) return BLOCK_AIR;
    return s.world.top(s.world.ctx, x, z);
}

unsigned char structureBlock(const StructureSink& s, int x, int y, int z) {
    if (y < 0 || y >= kWorldH) return BLOCK_AIR;
    if (!s.world.ready || !s.world.ready(s.world.ctx, x, z)) return BLOCK_AIR;
    return s.world.block(s.world.ctx, x, y, z);
}

bool structureReady(const StructureSink& s, int x, int z) {
    return s.world.ready && s.world.ready(s.world.ctx, x, z);
}

// ---------------------------------------------------------------------------
// Seed mixer. Integer-only and truncated to 32 bits so the value fed to the
// Mersenne Twister is bit-identical on the 32-bit PSP build and on a 64-bit
// host (Random::setSeed keeps only the low 32 bits internally).
// ---------------------------------------------------------------------------
unsigned int structureMixSeed(unsigned int worldSeed, unsigned int kind, int a, int b) {
    unsigned int h = worldSeed * 0x9E3779B1u;
    h ^= (unsigned int)kind * 0x85EBCA77u;
    h ^= (unsigned int)a * 0xC2B2AE3Du;
    h ^= (unsigned int)b * 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2545F491u;
    h ^= h >> 13; h *= 0x131A7B7Du;
    h ^= h >> 16;
    return h ? h : 0xA5A5A5A5u;
}

// ---------------------------------------------------------------------------
// Terrain-local ground. Every sample is clamped into the target chunk, so the
// answer for a given (seed, chunk) never depends on a neighbour being loaded.
// ---------------------------------------------------------------------------
int structureClampX(const StructureSink& s, int x) {
    if (x < s.ox) return s.ox;
    if (x > s.ox + CHUNK_SX - 1) return s.ox + CHUNK_SX - 1;
    return x;
}
int structureClampZ(const StructureSink& s, int z) {
    if (z < s.oz) return s.oz;
    if (z > s.oz + CHUNK_SZ - 1) return s.oz + CHUNK_SZ - 1;
    return z;
}

int structureFootprintFloor(const StructureSink& s, int x0, int z0, int w, int d) {
    // The *highest* surface under the footprint: the structure floor has to
    // clear every column, and the lower ones are then filled down to their own
    // ground by structureFoundation().
    int best = -1;
    for (int z = z0; z < z0 + d; z++)
    for (int x = x0; x < x0 + w; x++) {
        int h = structureHeight(s, structureClampX(s, x), structureClampZ(s, z));
        if (h <= 0) continue;
        if (h - 1 > best) best = h - 1;
    }
    return best;
}

bool structureSiteOk(const StructureSink& s, int x0, int z0, int w, int d,
                     int surfKind, int maxRelief) {
    int lo = kWorldH, hi = -1;
    for (int z = z0; z < z0 + d; z++)
    for (int x = x0; x < x0 + w; x++) {
        int cx = structureClampX(s, x), cz = structureClampZ(s, z);
        if (!structureReady(s, cx, cz)) return false;
        int h = structureHeight(s, cx, cz);
        if (h <= 0) return false;
        // At or below sea level means a beach, a river or an ocean.
        if (h - 1 <= STRUCT_SEA_LEVEL) return false;
        // The block sitting on the ground must be air or a plant: water or lava
        // there means a lake, river or ocean, and the height function skips
        // liquids, so this is the check that keeps structures out of water.
        unsigned char above = structureBlock(s, cx, h, cz);
        if (above != BLOCK_AIR && above != BLOCK_TALLGRASS && above != BLOCK_FLOWER &&
            above != BLOCK_ROSE && above != BLOCK_CACTUS && above != BLOCK_TOPSNOW &&
            above != BLOCK_REEDS && above != BLOCK_SAPLING && above != BLOCK_TORCH)
            return false;
        unsigned char top = structureTop(s, cx, cz);
        // biomeSurface() maps B_DESERT to sand/sandstone and every other biome
        // to grass/dirt, so the surface palette is the biome test available to
        // the decoration phase (mTemp/mDownfall are private to McpeGen).
        if (surfKind == SURF_SANDY) {
            if (top != BLOCK_SAND && top != BLOCK_SANDSTONE) return false;
        } else {
            if (top != BLOCK_GRASS && top != BLOCK_DIRT) return false;
        }
        if (h < lo) lo = h;
        if (h > hi) hi = h;
    }
    return (hi - lo) <= maxRelief;
}

void structureFoundation(StructureSink* s, int x, int z, int underY,
                         unsigned char id, unsigned char data) {
    // Weld the column to the ground: fill everything strictly between the
    // structure's lowest block (underY - 1) and the terrain's own surface
    // block, so nothing can float. Capped so a cliff face cannot eat the whole
    // write budget; the caps below are generous enough that any slope the site
    // tests accept is filled completely.
    int ground = structureHeight(*s, x, z);
    if (ground <= 0) return;
    const int groundTop = ground - 1;          // y of the surface block itself
    int y = underY - 1;
    if (y <= groundTop) return;                 // already touching the ground
    const int deepest = underY - STRUCT_FOUNDATION_CAP;   // at most CAP blocks
    for (; y > groundTop && y >= deepest; y--)
        structurePut(s, x, y, z, id, data);
}

namespace {

// 1.7.10 dungeon (ChestGenHooks.DUNGEON_CHEST): 1-3 rolls.
const StructureLootEntry kDungeonTable[] = {
    { ITEM_BREAD,        10, 1, 3 },
    { ITEM_WHEAT,        10, 1, 4 },
    { ITEM_IRON_INGOT,    8, 1, 4 },
    { ITEM_BUCKET,        8, 1, 1 },
    { ITEM_REDSTONE,      6, 1, 4 },
    { ITEM_GUNPOWDER,     6, 1, 4 },
    { ITEM_STRING,        6, 1, 4 },
    { ITEM_BONE,          6, 1, 4 },
    { ITEM_GOLDEN_APPLE,  2, 1, 1 },
    { ITEM_SWORD_IRON,    2, 1, 1 },
    { ITEM_GOLD_INGOT,    2, 1, 3 }
};
const int kDungeonN     = (int)(sizeof(kDungeonTable) / sizeof(kDungeonTable[0]));
const int kDungeonRolls = 3;

// 1.7.10 desert temple (ChestGenHooks.PYRAMID_DESERT_CHEST): 2-4 rolls.
const StructureLootEntry kTempleTable[] = {
    { ITEM_DIAMOND,       3, 1, 3 },
    { ITEM_IRON_INGOT,   10, 1, 5 },
    { ITEM_GOLD_INGOT,   15, 2, 7 },
    { ITEM_EMERALD,       2, 1, 3 },
    { ITEM_BONE,         20, 4, 6 },
    { ITEM_ROTTEN_FLESH, 16, 3, 7 },
    { ITEM_GOLDEN_APPLE,  2, 1, 1 },
    { ITEM_BREAD,         4, 1, 3 }
};
const int kTempleN     = (int)(sizeof(kTempleTable) / sizeof(kTempleTable[0]));
const int kTempleRolls = 4;

// 1.7.10 jungle temple (ChestGenHooks.PYRAMID_JUNGLE_CHEST): 2-5 rolls.
const StructureLootEntry kJungleTable[] = {
    { ITEM_DIAMOND,       3, 1, 3 },
    { ITEM_IRON_INGOT,   10, 1, 5 },
    { ITEM_GOLD_INGOT,   15, 2, 7 },
    { ITEM_EMERALD,       2, 1, 3 },
    { ITEM_BONE,         20, 4, 6 },
    { ITEM_ROTTEN_FLESH, 16, 3, 7 },
    { ITEM_REDSTONE,      5, 1, 4 },
    { ITEM_BOW,           2, 1, 1 }
};
const int kJungleN     = (int)(sizeof(kJungleTable) / sizeof(kJungleTable[0]));
const int kJungleRolls = 5;

// 1.7.10 blacksmith chest (ChestGenHooks.VILLAGE_BLACKSMITH): 3-8 rolls.
const StructureLootEntry kBlacksmithTable[] = {
    { ITEM_DIAMOND,          3, 1, 3 },
    { ITEM_IRON_INGOT,      10, 1, 5 },
    { ITEM_GOLD_INGOT,       5, 1, 3 },
    { ITEM_BREAD,           15, 1, 3 },
    { ITEM_APPLE,           15, 1, 3 },
    { ITEM_PICKAXE_IRON,     5, 1, 1 },
    { ITEM_SWORD_IRON,       5, 1, 1 },
    { ITEM_CHESTPLATE_IRON,  5, 1, 1 },
    { ITEM_HELMET_IRON,      5, 1, 1 },
    { ITEM_LEGGINGS_IRON,    5, 1, 1 },
    { ITEM_BOOTS_IRON,       5, 1, 1 }
};
const int kBlacksmithN     = (int)(sizeof(kBlacksmithTable) / sizeof(kBlacksmithTable[0]));
const int kBlacksmithRolls = 8;

int weightedPick(const StructureLootEntry* table, int n, int total, Random& rng) {
    int r = rng.nextInt(total);
    for (int i = 0; i < n; i++) {
        r -= table[i].weight;
        if (r < 0) return i;
    }
    return n - 1;
}

} // namespace

int structureLootRoll(unsigned int seed, unsigned char table,
                      short* ids, unsigned char* counts, int maxStacks) {
    if (!ids || !counts || maxStacks <= 0) return 0;

    const StructureLootEntry* rows;
    int n, maxRolls;
    int minRolls = 1;
    if (table == STRUCT_LOOT_TEMPLE)          { rows = kTempleTable;     n = kTempleN;     maxRolls = kTempleRolls;     minRolls = 2; }
    else if (table == STRUCT_LOOT_JUNGLE)     { rows = kJungleTable;     n = kJungleN;     maxRolls = kJungleRolls;     minRolls = 2; }
    else if (table == STRUCT_LOOT_BLACKSMITH) { rows = kBlacksmithTable; n = kBlacksmithN; maxRolls = kBlacksmithRolls; minRolls = 3; }
    else                                      { rows = kDungeonTable;    n = kDungeonN;    maxRolls = kDungeonRolls;    minRolls = 1; }

    int total = 0;
    for (int i = 0; i < n; i++) total += rows[i].weight;

    // The roll count is part of the table's randomness, drawn from the same
    // RNG as the rows: 1-3 dungeon, 2-4 desert temple, 2-5 jungle, 3-8 blacksmith.
    Random rng((long)seed);
    int rolls = minRolls + rng.nextInt(maxRolls - minRolls + 1);

    int used = 0;
    for (int k = 0; k < rolls; k++) {
        const StructureLootEntry& e = rows[weightedPick(rows, n, total, rng)];
        int count = e.minCount;
        if (e.maxCount > e.minCount) count += rng.nextInt(e.maxCount - e.minCount + 1);
        if (count <= 0) continue;

        // Merge into an existing stack of the same item rather than spending a
        // second slot: a chest that rolled bread twice shows one bigger stack,
        // like 1.7's container does.
        int at = -1;
        for (int i = 0; i < used; i++) if (ids[i] == e.item) { at = i; break; }
        if (at >= 0) {
            int sum = counts[at] + count;
            counts[at] = (unsigned char)(sum > 64 ? 64 : sum);
            continue;
        }
        if (used >= maxStacks) break;
        ids[used] = e.item;
        counts[used] = (unsigned char)(count > 64 ? 64 : count);
        used++;
    }
    return used;
}

// ---------------------------------------------------------------------------
// Dispatcher.
// ---------------------------------------------------------------------------
void structuresForChunk(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ,
                        unsigned int types) {
    g_structureChunks++;

    // Village: Java 1.7.10 32x32 chunk region (minDistance=8), 3x3 village footprint
    // placed at the cell's deterministic candidate chunk origin.
    if (types & STRUCT_TYPE_VILLAGE) {
        const int cellX = floorDivChunk(chunkX, VILLAGE_CELL_CHUNKS);
        const int cellZ = floorDivChunk(chunkZ, VILLAGE_CELL_CHUNKS);
        int bx = 0, bz = 0;
        structureVillageCellOrigin(worldSeed, cellX, cellZ, &bx, &bz);
        if (chunkX >= bx && chunkX < bx + 3 && chunkZ >= bz && chunkZ < bz + 3)
            structureVillagePart(s, worldSeed, cellX, cellZ);
    }

    // Scattered temples / huts: gated by biome at candidate cell center.
    if (types & STRUCT_TYPE_TEMPLE) {
        structureDesertTemple(s, worldSeed, chunkX, chunkZ);
        structureJungleTemple(s, worldSeed, chunkX, chunkZ);
        structureWitchHut(s, worldSeed, chunkX, chunkZ);
    }

    // Dungeon: one candidate per 9x9 chunks, wholly inside one chunk.
    if (types & STRUCT_TYPE_DUNGEON) structureDungeon(s, worldSeed, chunkX, chunkZ);
}
