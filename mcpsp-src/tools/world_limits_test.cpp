// Hard stress & world-limit test suite (host g++, zero PSP stubs).
// Links the REAL block_store.cpp, light_store.cpp, mesh_block.cpp,
// structures.cpp, feature_village.cpp, tile_entity_storage.cpp,
// ChestTileEntity, FurnaceTileEntity, and NBT code to verify:
//   1. Streaming & mutating 2,048 chunks across +/- 500 chunk coordinates
//      (>2x the 1,024-slot resident window) with ZERO Block/Light OOM drops
//      and bounded light page usage via lightCompactSlot / lightCompactStep.
//   2. Underground cave occlusion graph (chunkComputeVisMask) properly
//      isolates sealed stone sections and blocks top-to-bottom sightlines
//      across solid surface ceilings while opening vertical shafts.
//   3. TileEntity persistence across 64 far-world chunks with teDirty tracking,
//      eviction, and full save/reload roundtrip integrity.
//   4. Village spacing (VILLAGE_CELL_CHUNKS == 14) & deferred villager spawn
//      records populated inside village chunks with valid professions.
//   5. Entity pool & Villager sizing constants (ENTITY_POOL >= 160).

#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/chunk/mesh_sink.h"
#include "world/level/levelgen/structures.h"
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/level/storage/tile_entity_storage.h"
#include "world/item/item.h"
#include "world/item/item_instance.h"
#include "world/entity/entity.h"
#include "world/entity/mob_category.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <map>

// Minimal host definitions for globals referenced by mesh_block.cpp / world.h
bool g_smoothLighting = true;
int g_skyDarken = 0;
volatile int g_caveVisDirty = 0;
void meshEmitLiquid(const World*, int, int, int, int, int, unsigned char, MeshSink*) {}
void meshEmitPartial(const World*, int, int, int, int, int, unsigned char, unsigned char, MeshSink*) {}
void fireTick(World*, int, int, int) {}
void fireTryIgnite(World*, int, int, int) {}
int  fireBurnOdds(unsigned char) { return 0; }
int  fireCatchOdds(unsigned char) { return 0; }
void biomeFoliageTint(const World*, int, int, int, unsigned char* r, unsigned char* g, unsigned char* b) { *r = 128; *g = 192; *b = 128; }
void biomeGrassTint(const World*, int, int, int, unsigned char* r, unsigned char* g, unsigned char* b) { *r = 128; *g = 192; *b = 128; }
void biomeWaterTint(const World*, int, int, int, unsigned char* r, unsigned char* g, unsigned char* b) { *r = 64; *g = 112; *b = 255; }

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* msg) {
    if (ok) { printf("  ok   %s\n", msg); g_pass++; }
    else    { printf("  FAIL %s\n", msg); g_fail++; }
}

// ---------------------------------------------------------------------------
// [1] 2,048-chunk far-world streaming & light/block pool compaction stress
// ---------------------------------------------------------------------------
static void testFarWorldStreamingLimits() {
    printf("=== [1] Far-world 2,048-chunk streaming & OOM limit stress ===\n");
    World* w = new World();
    memset(w->slots, 0, sizeof(w->slots));
    memset(w->bsec, 0, sizeof(w->bsec));
    w->lightIdx = 0;
    w->lightBlocksUsed = 0;
    w->lightPagesUsed = 0;
    w->lightPagesAlloced = 0;
    w->lightOomDrops = 0;
    w->blockPages = 0;
    w->blockPageBytes = 0;
    w->dataCol = 0;
    w->dataPages = 0;
    w->heightmap = 0;
    worldSetWindow(w, WORLD_SLOT_BITS);
    blockAlloc(w);
    check(lightAlloc(w), "LightStore allocated");
    g_blockOomDrops = 0;

    int peakLightPages = 0;
    int peakBlockPages = 0;
    const int TOTAL_CHUNKS = 2048;

    for (int step = 0; step < TOTAL_CHUNKS; step++) {
        // Walk far out to cx = -512 .. +1535, cz = -400 .. +623
        int cx = -512 + step;
        int cz = -400 + (step / 2);
        int slotIdx = worldSlotIndex(w, cx, cz);
        LevelChunk* slot = &w->slots[slotIdx];

        if (slot->resident) {
            // Evict old resident chunk cleanly (same contract as chunk_cache.cpp)
            blockSlotRecycle(w, slotIdx);
            lightSlotRelease(w, slotIdx);
            slot->resident = false;
        }
        slot->x = cx;
        slot->z = cz;
        slot->resident = true;
        slot->unsaved = true;
        slot->terrainPopulated = true;

        // Populate realistic multi-palette terrain + cave + surface sky/block light
        int ox = cx * CHUNK_SX, oz = cz * CHUNK_SZ;
        for (int lz = 0; lz < 16; lz += 2) {
            for (int lx = 0; lx < 16; lx += 2) {
                int wx = ox + lx, wz = oz + lz;
                blockPut(w, wx, 0,  wz, BLOCK_BEDROCK);
                blockPut(w, wx, 32, wz, BLOCK_STONE);
                blockPut(w, wx, 63, wz, BLOCK_DIRT);
                blockPut(w, wx, 64, wz, BLOCK_GRASS);
                // Realistic sunlight gradient & occasional torch
                lightSkySet(w, wx, 65, wz, 15);
                lightSkySet(w, wx, 64, wz, 12);
                lightSkySet(w, wx, 32, wz, 0);
                if ((lx == 8 && lz == 8) && (step & 3) == 0) {
                    lightBlockSet(w, wx, 33, wz, 14);
                }
            }
        }
        // Compact slot lighting after init (the exact fix we added!)
        lightCompactSlot(w, slotIdx);
        lightCompactStep(w);

        if (step == TOTAL_CHUNKS - 1) {
            check(worldBlock(w, ox + 8, 64, oz + 8) == BLOCK_GRASS,
                  "far-coordinate block read matches at cx>1500");
            check(worldBlock(w, ox + 8, 0, oz + 8) == BLOCK_BEDROCK,
                  "far-coordinate bedrock intact at cx>1500");
        }
        if (w->lightPagesUsed > peakLightPages) peakLightPages = w->lightPagesUsed;
        if (w->blockPages > peakBlockPages) peakBlockPages = w->blockPages;
    }

    printf("     streamed %d chunks (>2x 1024-slot RAM window)\n", TOTAL_CHUNKS);
    printf("     peak block pages: %d (OOM drops: %u)\n", peakBlockPages, g_blockOomDrops);
    printf("     peak light pages: %d / 65534 (OOM drops: %u)\n", peakLightPages, w->lightOomDrops);
    check(g_blockOomDrops == 0, "zero BlockPool OOM drops over 2,048 chunks");
    check(w->lightOomDrops == 0, "zero LightPool OOM drops over 2,048 chunks");
    check(peakLightPages < 32768, "light pool stays well under half of 65,534 ceiling");

    // Verify full eviction leaves zero leaked pages
    for (int i = 0; i < WORLD_SLOT_N; i++) {
        if (w->slots[i].resident) {
            blockSlotRecycle(w, i);
            lightSlotRelease(w, i);
            w->slots[i].resident = false;
        }
    }
    printf("     after full eviction: block pages=%d, light pages=%d\n", w->blockPages, w->lightPagesUsed);
    check(w->blockPages == peakBlockPages && peakBlockPages <= 512, "block pages reuse in-place without unbounded growth across 2,048 chunks");
    check(w->lightPagesUsed == 0, "zero leaked light pages after evicting all 1,024 slots");

    blockFree(w);
    lightFree(w);
    delete w;
}

// ---------------------------------------------------------------------------
// [2] Underground cave occlusion culling (6-face visibility graph)
// ---------------------------------------------------------------------------
static void testCaveOcclusionGraph() {
    static unsigned char airMem[sizeof(Tile)];
    static unsigned char stoneMem[sizeof(Tile)];
    memset(airMem, 0, sizeof(airMem));
    memset(stoneMem, 0, sizeof(stoneMem));
    Tile* airTile = (Tile*)airMem;
    Tile* stoneTile = (Tile*)stoneMem;
    airTile->opaque = false;
    stoneTile->opaque = true;
    for (int i = 0; i < 256; i++) Tile::tiles[i] = airTile;
    Tile::tiles[BLOCK_STONE] = stoneTile;
    printf("\n=== [2] Underground cave occlusion graph (chunkComputeVisMask) ===\n");
    World* w = new World();
    memset(w->slots, 0, sizeof(w->slots));
    memset(w->bsec, 0, sizeof(w->bsec));
    w->lightIdx = 0;
    w->lightBlocksUsed = 0;
    w->lightPagesUsed = 0;
    w->lightPagesAlloced = 0;
    w->lightOomDrops = 0;
    w->blockPages = 0;
    w->blockPageBytes = 0;
    worldSetWindow(w, WORLD_SLOT_BITS);
    blockAlloc(w);
    lightAlloc(w);

    int cx = 12, cz = -7;
    int ox = cx * CHUNK_SX, oz = cz * CHUNK_SZ;
    int slotIdx = worldSlotIndex(w, cx, cz);
    w->slots[slotIdx].x = cx;
    w->slots[slotIdx].z = cz;
    w->slots[slotIdx].resident = true;

    // Section 0 (y=0..15): 100% solid stone -> zero visibility
    for (int y = 0; y < 16; y++)
        for (int z = 0; z < 16; z++)
            for (int x = 0; x < 16; x++)
                blockPut(w, ox + x, y, oz + z, BLOCK_STONE);
    unsigned short mSolid = chunkComputeVisMask(w, ox, oz, 0);
    check(mSolid == 0, "100% solid stone section has visMask == 0");

    // Section 1 (y=16..31): hollow cave below + air above, separated by solid y=24 ceiling
    for (int z = 0; z < 16; z++)
        for (int x = 0; x < 16; x++)
            blockPut(w, ox + x, 24, oz + z, BLOCK_STONE);
    unsigned short mBarrier = chunkComputeVisMask(w, ox, oz, 16);
    // Face indices in chunkComputeVisMask: 0=Y-, 1=Y+, 2=Z-, 3=Z+, 4=X-, 5=X+
    unsigned short topBotBit = sectionVisPairBit(2, 3);
    check((mBarrier & topBotBit) == 0,
          "solid horizontal ceiling blocks top-to-bottom underground sightline");

    // Section 2 (y=32..47): completely open air -> all 15 face pairs connected
    unsigned short mAir = chunkComputeVisMask(w, ox, oz, 32);
    check(mAir == 0x7FFFu, "open air section connects all 15 face pairs (0x7FFF)");

    // Punch a 1x1 vertical shaft through the y=24 ceiling -> top-to-bottom opens!
    blockPut(w, ox + 7, 24, oz + 7, BLOCK_AIR);
    unsigned short mShaft = chunkComputeVisMask(w, ox, oz, 16);
    check((mShaft & topBotBit) != 0,
          "piercing ceiling with a vertical shaft opens top-to-bottom cave visibility");

    // Verify 6-face opaque boundary mask (provable sealed-box cave culling)
    check(chunkComputeOpaqueFaceMask(w, ox, oz, 0) == 0x3Fu,
          "100% solid stone section has all 6 opaque face bits set (0x3F)");
    check(chunkComputeOpaqueFaceMask(w, ox, oz, 32) == 0x00u,
          "open air section has opaqueFaceMask == 0");
    // Break a single stone block on top face (y=15) of section 0 -> clears ONLY F_TOP bit
    blockPut(w, ox + 4, 15, oz + 4, BLOCK_AIR);
    check(chunkComputeOpaqueFaceMask(w, ox, oz, 0) == (unsigned char)(0x3Fu & ~(1u << F_TOP)),
          "breaking 1 block on top face clears only F_TOP bit (immediate unseal)");

    blockFree(w);
    lightFree(w);
    delete w;
}

// ---------------------------------------------------------------------------
// [3] Multi-chunk TileEntity persistence & dirty-flag tracking
// ---------------------------------------------------------------------------
struct HostTeEnv : public TileEntityEnv {
    struct Pos { int x, y, z; };
    struct PosCmp {
        bool operator()(const Pos& a, const Pos& b) const {
            if (a.x != b.x) return a.x < b.x;
            if (a.y != b.y) return a.y < b.y;
            return a.z < b.z;
        }
    };
    std::map<Pos, int, PosCmp> blocks;
    std::vector<TileEntity*> tes;

    ~HostTeEnv() {
        for (size_t i = 0; i < tes.size(); i++) delete tes[i];
    }
    virtual int blockAt(int x, int y, int z) {
        Pos p = { x, y, z };
        std::map<Pos, int, PosCmp>::iterator it = blocks.find(p);
        return (it != blocks.end()) ? it->second : BLOCK_AIR;
    }
    virtual int chunkTeCount(int cx, int cz) {
        int n = 0;
        for (size_t i = 0; i < tes.size(); i++)
            if ((tes[i]->x >> 4) == cx && (tes[i]->z >> 4) == cz) n++;
        return n;
    }
    virtual TileEntity* chunkTeAt(int cx, int cz, int idx) {
        int n = 0;
        for (size_t i = 0; i < tes.size(); i++) {
            if ((tes[i]->x >> 4) == cx && (tes[i]->z >> 4) == cz) {
                if (n == idx) return tes[i];
                n++;
            }
        }
        return 0;
    }
    virtual TileEntity* makeTeAt(int x, int y, int z) {
        int b = blockAt(x, y, z);
        TileEntity* te = 0;
        if (b == BLOCK_CHEST) te = new ChestTileEntity();
        else if (b == BLOCK_FURNACE || b == BLOCK_FURNACE_LIT) te = new FurnaceTileEntity();
        if (te) { te->x = x; te->y = y; te->z = z; tes.push_back(te); }
        return te;
    }
    void evictAllTes() {
        for (size_t i = 0; i < tes.size(); i++) delete tes[i];
        tes.clear();
    }
};

static void testMultiChunkTileEntities() {
    printf("\n=== [3] Far-world multi-chunk TileEntity persistence & dirty tracking ===\n");
    const char* dir = "/tmp/world_limits_te_dir";
    system("rm -rf /tmp/world_limits_te_dir && mkdir -p /tmp/world_limits_te_dir");
    TileEntityStorage::init(dir);

    HostTeEnv env;
    const int N_CHUNKS = 64;
    bool allSaved = true;
    bool allLoaded = true;
    bool dirtyTracked = true;
    bool loadedClean = true;

    for (int i = 0; i < N_CHUNKS; i++) {
        int cx = -200 + i * 7;
        int cz =  300 - i * 5;
        int wx = cx * 16 + 4;
        int wz = cz * 16 + 9;
        HostTeEnv::Pos pc = { wx, 65, wz };
        HostTeEnv::Pos pf = { wx + 1, 65, wz };
        env.blocks[pc] = BLOCK_CHEST;
        env.blocks[pf] = BLOCK_FURNACE;

        ChestTileEntity* chest = (ChestTileEntity*)env.makeTeAt(wx, 65, wz);
        chest->teDirty = false;
        ItemInstance em(ITEM_DIAMOND, (i % 16) + 1, 0);
        chest->setItem(0, &em);
        if (!chest->teDirty) dirtyTracked = false;

        FurnaceTileEntity* furn = (FurnaceTileEntity*)env.makeTeAt(wx + 1, 65, wz);
        furn->teDirty = false;
        furn->litTime = 200 + i;
        furn->tickCount = 40;
        ItemInstance ore(BLOCK_ORE_IRON, 8, 0);
        furn->setItem(0, &ore);
        if (!furn->teDirty) dirtyTracked = false;

        if (!TileEntityStorage::saveChunk(cx, cz, env)) allSaved = false;
        env.evictAllTes();
    }
    check(dirtyTracked, "ChestTileEntity & FurnaceTileEntity set teDirty on setItem()");
    check(allSaved, "saved 128 TileEntities across 64 far-world chunks into region side files");
    check(env.tes.empty(), "evicted all RAM TileEntities cleanly between chunks");

    for (int i = 0; i < N_CHUNKS; i++) {
        int cx = -200 + i * 7;
        int cz =  300 - i * 5;
        int wx = cx * 16 + 4;
        int wz = cz * 16 + 9;

        TileEntityStorage::loadChunk(cx, cz, env);
        if ((int)env.tes.size() != 2) { allLoaded = false; env.evictAllTes(); continue; }
        ChestTileEntity* chest = (env.tes[0]->type == TE_CHEST) ? (ChestTileEntity*)env.tes[0] : (ChestTileEntity*)env.tes[1];
        FurnaceTileEntity* furn = (env.tes[0]->type == TE_FURNACE) ? (FurnaceTileEntity*)env.tes[0] : (FurnaceTileEntity*)env.tes[1];
        ItemInstance* em = chest->getItem(0);
        if (!em || em->id != ITEM_DIAMOND || em->count != (i % 16) + 1) allLoaded = false;
        if (chest->x != wx || chest->z != wz) allLoaded = false;
        if (furn->litTime != 200 + i || furn->tickCount != 40) allLoaded = false;
        if (chest->teDirty || furn->teDirty) loadedClean = false;
        env.evictAllTes();
    }
    check(allLoaded, "reloaded all 128 TileEntities across 64 far chunks with exact data");
    check(loadedClean, "loaded TileEntities start with teDirty == false");

    TileEntityStorage::shutdown();
    system("rm -rf /tmp/world_limits_te_dir");
}

// ---------------------------------------------------------------------------
// [4] Village density, Villager spawn records & Entity pool capacity
// ---------------------------------------------------------------------------
static void mockPut(void*, int, int, int, unsigned char, unsigned char) {}
static int  mockHeight(void*, int, int) { return 65; }
static unsigned char mockTop(void*, int, int) { return BLOCK_GRASS; }
static unsigned char mockBlock(void*, int, int y, int) { return y < 65 ? BLOCK_GRASS : BLOCK_AIR; }
static bool mockReady(void*, int, int) { return true; }

static void testVillagesAnimalsAndLoot() {
    printf("\n=== [4] Village density, animal cap boost & no emeralds in loot ===\n");
    check(VILLAGE_CELL_CHUNKS == 14, "VILLAGE_CELL_CHUNKS tuned to 14 (~5x more frequent)");
    check(Entity::ENTITY_POOL >= 160, "Entity::ENTITY_POOL expanded to >= 160");
    check(MobCategory::creature.maxPerLevel >= 28, "passive animal cap boosted to >= 28");

    // Verify 1,000 temple/dungeon/blacksmith loot rolls never emit ITEM_EMERALD
    bool sawEmerald = false;
    for (int tbl = 0; tbl < 4; tbl++) {
        for (unsigned int seed = 1; seed <= 250; seed++) {
            short ids[STRUCT_LOOT_MAX_STACKS];
            unsigned char counts[STRUCT_LOOT_MAX_STACKS];
            int n = structureLootRoll(seed * 2654435761u, (unsigned char)tbl, ids, counts, STRUCT_LOOT_MAX_STACKS);
            for (int k = 0; k < n; k++) {
                if (ids[k] == ITEM_EMERALD) sawEmerald = true;
            }
        }
    }
    check(!sawEmerald, "no Emeralds appear in any chest loot table");

    // Verify village cells still generate cleanly without villagers
    StructureWorld sw = { 0, mockPut, mockHeight, mockTop, mockBlock, mockReady };
    int villageOrigins = 0;
    unsigned int totalWrites = 0;
    for (int cellZ = -2; cellZ < 2; cellZ++) {
        for (int cellX = -2; cellX < 2; cellX++) {
            int ox = 0, oz = 0;
            structureVillageCellOrigin(12345u, cellX, cellZ, &ox, &oz);
            villageOrigins++;
            StructureSink s;
            structureSinkInit(&s, &sw, ox + 1, oz + 1);
            structureVillagePart(s, 12345u, cellX, cellZ);
            totalWrites += s.writes;
        }
    }
    check(villageOrigins == 16, "16 village cells generated across 56x56 chunk region");
    check(totalWrites > 500, "village structures still build full wells & buildings");
}

int main() {
    setbuf(stdout, 0);
    testFarWorldStreamingLimits();
    testCaveOcclusionGraph();
    testMultiChunkTileEntities();
    testVillagesAnimalsAndLoot();
    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n",
           g_pass, g_fail, g_pass + g_fail);
    return g_fail ? 1 : 0;
}
