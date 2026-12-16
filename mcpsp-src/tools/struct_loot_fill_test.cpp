// Host-side proof for the deferred chest fill: structuresLootApply().
//
// tools/struct_loot_test.cpp covers the loot tables and the recorded positions
// but cannot touch Level, so it stops short of the actual fill. This test goes
// the rest of the way: it links the REAL feature_dungeon_loot.cpp, the REAL
// ChestTileEntity and the REAL FillingContainer, and stubs only the parts of
// World/Level that need the PSP (the same approach tools/te_roundtrip_run.sh
// takes for the tile-entity side file).
//
//   [1] a chest at a recorded position receives the rolled loot
//   [2] running the fill a second time adds nothing (idempotence)
//   [3] a recorded position whose block is no longer a chest is skipped
//   [4] a chest that already had contents is left alone
//
// The World is not faked: worldBlock()/worldChunkReady() are the real inline
// functions from world.h, reading a real (heap-allocated) World whose sections
// are set to a uniform block id and whose chunk slot is marked resident. So the
// "is this really a chest block" check under test is the shipped one.
#include "world/level/levelgen/structures.h"
#include "world/level/level.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/inventory/filling_container.h"
#include "world/item/item.h"
#include "world/item/item_instance.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// ---- Level -----------------------------------------------------------------
// g_level is a real Level object; only the World-touching bodies are stubbed
// (identical shape to tools/host_stubs.cpp).
Level g_level(0);

Level::Level(World* world) : w(world), player(0), isClientSide(false),
                             spawnX(0), spawnY(64), spawnZ(0), caveMood(0.0f) {}

int  Level::getTile(int x, int y, int z) const { return worldBlock(w, x, y, z); }
int  Level::getData(int, int, int) const { return 0; }
void Level::playSound(float, float, float, const char*, float, float) const {}

TileEntity* Level::findTileEntity(int x, int y, int z) {
    for (size_t i = 0; i < tileEntities.size(); i++) {
        TileEntity* te = tileEntities[i];
        if (te && !te->removed && te->x == x && te->y == y && te->z == z) return te;
    }
    return 0;
}

void Level::setTileEntity(int x, int y, int z, TileEntity* te) {
    if (!te) return;
    removeTileEntity(x, y, z);
    if (findTileEntity(x, y, z)) { delete te; return; }
    te->setLevelAndPos(this, x, y, z);
    tileEntities.push_back(te);
}

void Level::removeTileEntity(int x, int y, int z) {
    for (size_t i = 0; i < tileEntities.size(); ) {
        TileEntity* te = tileEntities[i];
        if (te && te->x == x && te->y == y && te->z == z) {
            te->setRemoved();
            if (!te->isRemoved()) { i++; continue; }
            delete te;
            tileEntities[i] = tileEntities.back();
            tileEntities.pop_back();
        } else i++;
    }
}

// The one under test's counterpart: real lazy creation, as level.cpp does it.
TileEntity* Level::getTileEntity(int x, int y, int z) {
    if (TileEntity* found = findTileEntity(x, y, z)) return found;
    int id = getTile(x, y, z);
    if (id <= 0 || !Tile::isEntityTile[id]) return 0;
    if (id != BLOCK_CHEST) return 0;
    ChestTileEntity* made = new ChestTileEntity();
    setTileEntity(x, y, z, made);
    return findTileEntity(x, y, z);
}

// Tables the TE classes index; only BLOCK_CHEST is an entity tile here.
Tile* Tile::tiles[256];
bool  Tile::isEntityTile[256];
Item* Item::items[4096];

// ---- world under test ------------------------------------------------------
static World* makeWorld() {
    World* w = (World*)calloc(1, sizeof(World));
    if (!w) { printf("out of memory\n"); exit(2); }
    worldSetWindow(w, WORLD_SLOT_BITS);
    worldSlotsReset(w);
    // Every section starts as air; the test flips the ones it needs.
    for (int i = 0; i < BS_SECTIONS; i++) { w->bsec[i].page = 0; w->bsec[i].uniform = BLOCK_AIR; w->bsec[i].palN = 0; }
    for (int i = 0; i < 256; i++) { Tile::tiles[i] = 0; Tile::isEntityTile[i] = false; }
    Tile::isEntityTile[BLOCK_CHEST] = true;
    return w;
}

static void makeChunkResident(World* w, int cx, int cz) {
    LevelChunk* c = worldSlot(w, cx, cz);
    c->x = cx; c->z = cz; c->resident = true;
    c->unsaved = false; c->terrainPopulated = true; c->generating = false; c->stage = 0;
}

// Uniform block id over the whole 16-block section that contains y.
static void setSectionBlock(World* w, int x, int y, int z, unsigned char id) {
    w->bsec[bsSection(w, x, y, z)].page = 0;
    w->bsec[bsSection(w, x, y, z)].uniform = id;
    w->bsec[bsSection(w, x, y, z)].palN = 0;
}

// ---- checks ----------------------------------------------------------------
static int fails = 0, total = 0;
static void ck(const char* n, bool c) {
    total++;
    if (!c) { fails++; printf("  FAIL %s\n", n); }
    else printf("  ok   %s\n", n);
}

static int countItems(ChestTileEntity* c) {
    int n = 0;
    for (int i = 0; i < ChestTileEntity::CONTAINER_SIZE; i++) {
        ItemInstance* it = c->container.getItem(i);
        if (it && !it->isNull()) n++;
    }
    return n;
}

// Snapshot, so "the second run added nothing" is checked against contents, not
// just against the slot count.
struct Snapshot {
    std::vector<short> ids;
    std::vector<short> counts;
};

static Snapshot snap(ChestTileEntity* c) {
    Snapshot s;
    for (int i = 0; i < ChestTileEntity::CONTAINER_SIZE; i++) {
        ItemInstance* it = c->container.getItem(i);
        s.ids.push_back(it ? it->id : 0);
        s.counts.push_back(it ? it->count : 0);
    }
    return s;
}

int main() {
    World* w = makeWorld();
    makeChunkResident(w, 0, 0);
    g_level.w = w;

    // A dungeon's two chests, at y=20 and y=36 (two different sections).
    const int cx1 = 3, cz1 = 5, cy1 = 20;
    const int cx2 = 9, cz2 = 2, cy2 = 36;
    setSectionBlock(w, cx1, cy1, cz1, BLOCK_CHEST);
    setSectionBlock(w, cx2, cy2, cz2, BLOCK_CHEST);

    StructureSink sink;
    memset(&sink, 0, sizeof(sink));
    sink.chunkX = 0; sink.chunkZ = 0; sink.ox = 0; sink.oz = 0;
    structureLootAt(&sink, cx1, cy1, cz1, STRUCT_LOOT_DUNGEON, 1234u);
    structureLootAt(&sink, cx2, cy2, cz2, STRUCT_LOOT_TEMPLE,   1234u);

    printf("=== [1] a chest at a recorded position receives its loot ===\n");
    int filled = structuresLootApply(w, sink);
    {
        printf("     %d loot positions, %d chests filled\n", (int)sink.lootN, filled);
        ck("both chests were filled", filled == 2);
        ck("the chunk store really reports BLOCK_CHEST there",
           worldBlock(w, cx1, cy1, cz1) == BLOCK_CHEST);

        ChestTileEntity* a = (ChestTileEntity*)g_level.findTileEntity(cx1, cy1, cz1);
        ChestTileEntity* b = (ChestTileEntity*)g_level.findTileEntity(cx2, cy2, cz2);
        ck("a ChestTileEntity exists at each position", a && b);
        if (a && b) {
            int na = countItems(a), nb = countItems(b);
            printf("     dungeon chest holds %d stacks, temple chest holds %d\n", na, nb);
            ck("the dungeon chest is not empty", na > 0);
            ck("the temple chest is not empty", nb > 0);
            ck("a dungeon chest never holds more than 3 rolls worth of stacks",
               na <= STRUCT_LOOT_MAX_STACKS);
        }
    }

    printf("=== [2] idempotence: a second fill changes nothing ===\n");
    {
        ChestTileEntity* a = (ChestTileEntity*)g_level.findTileEntity(cx1, cy1, cz1);
        ChestTileEntity* b = (ChestTileEntity*)g_level.findTileEntity(cx2, cy2, cz2);
        Snapshot before = a ? snap(a) : Snapshot();
        Snapshot beforeB = b ? snap(b) : Snapshot();
        int again = structuresLootApply(w, sink);
        Snapshot after = a ? snap(a) : Snapshot();
        Snapshot afterB = b ? snap(b) : Snapshot();
        printf("     second pass filled %d chests\n", again);
        ck("the second pass fills nothing", again == 0);
        ck("the dungeon chest is byte-identical after the second pass",
           before.ids == after.ids && before.counts == after.counts);
        ck("the temple chest is byte-identical after the second pass",
           beforeB.ids == afterB.ids && beforeB.counts == afterB.counts);
        ck("no tile entity was duplicated",
           g_level.findTileEntity(cx1, cy1, cz1) == a &&
           g_level.findTileEntity(cx2, cy2, cz2) == b);
    }

    printf("=== [3] a position whose block is not a chest is skipped ===\n");
    {
        StructureSink s2;
        memset(&s2, 0, sizeof(s2));
        s2.chunkX = 0; s2.chunkZ = 0; s2.ox = 0; s2.oz = 0;
        // y=52 is still air in this world.
        structureLootAt(&s2, 1, 52, 1, STRUCT_LOOT_DUNGEON, 99u);
        int f = structuresLootApply(w, s2);
        printf("     air position: %d chests filled\n", f);
        ck("nothing is filled where there is no chest block", f == 0);

        StructureSink s3;
        memset(&s3, 0, sizeof(s3));
        s3.chunkX = 8; s3.chunkZ = 8; s3.ox = 128; s3.oz = 128;   // not resident
        structureLootAt(&s3, 130, 20, 130, STRUCT_LOOT_DUNGEON, 99u);
        int f3 = structuresLootApply(w, s3);
        printf("     non-resident chunk: %d chests filled\n", f3);
        ck("nothing is filled in a chunk that is not resident", f3 == 0);
    }

    printf("=== [4] a chest that already has contents is left alone ===\n");
    {
        const int cx3 = 6, cz3 = 11, cy3 = 24;
        setSectionBlock(w, cx3, cy3, cz3, BLOCK_CHEST);
        // Pretend a player already put something in it before the pass ran.
        ChestTileEntity* c = (ChestTileEntity*)g_level.getTileEntity(cx3, cy3, cz3);
        ItemInstance pre;
        pre.id = ITEM_DIAMOND; pre.count = 1; pre.data = 0;
        c->container.add(pre);

        StructureSink s4;
        memset(&s4, 0, sizeof(s4));
        s4.chunkX = 0; s4.chunkZ = 0; s4.ox = 0; s4.oz = 0;
        structureLootAt(&s4, cx3, cy3, cz3, STRUCT_LOOT_DUNGEON, 7u);
        int f = structuresLootApply(w, s4);
        printf("     pre-stocked chest: %d chests filled, %d stacks now\n", f, countItems(c));
        ck("a non-empty chest gets no loot", f == 0);
        ck("its existing stack is untouched", countItems(c) == 1);
    }

    printf("=== [5] chest loot is scattered across all 27 slots (not packed 0..N-1) ===\n");
    {
        bool sawHighSlot = false;
        for (int idx = 0; idx < 6; idx++) {
            const int sx = 2 + idx, sz = 10, sy = 28;
            setSectionBlock(w, sx, sy, sz, BLOCK_CHEST);
            StructureSink s5;
            memset(&s5, 0, sizeof(s5));
            s5.chunkX = 0; s5.chunkZ = 0; s5.ox = 0; s5.oz = 0;
            structureLootAt(&s5, sx, sy, sz, STRUCT_LOOT_BLACKSMITH, 5000u + idx * 131u);
            structuresLootApply(w, s5);
            ChestTileEntity* ch = (ChestTileEntity*)g_level.findTileEntity(sx, sy, sz);
            if (ch) {
                for (int sl = 9; sl < ChestTileEntity::CONTAINER_SIZE; sl++) {
                    ItemInstance* it = ch->container.getItem(sl);
                    if (it && !it->isNull()) { sawHighSlot = true; break; }
                }
            }
        }
        ck("loot stacks scatter beyond slots 0..8", sawHighSlot);
    }

    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total - fails, fails, total);
    return fails ? 1 : 0;
}

// ---- engine symbols the linked real code mentions but never calls here -----
// Same list tools/te_roundtrip_run.sh's host_stubs.cpp provides, narrowed to
// what this binary pulls in. None of these are on the path under test.
#include "world/entity/entity.h"
#include "world/item/crafting/recipe.h"
#include "nbt/tag.h"
#include "nbt/compound_tag.h"
#include "nbt/list_tag.h"
#include "world/level/tile/tile_gui_hooks.h"

const unsigned char* g_edgeColumn = 0;
float Entity::distanceToSqr(float, float, float) { return 1e9f; }
bool chestGuiSuppressed() { return true; }
void guiOpenChest(ChestTileEntity*) {}
bool Recipe::isAnyAuxValue(int) { return false; }
void furnaceSetLitBlock(Level*, int, int, int, bool) {}
void guiOpenFurnace(FurnaceTileEntity*) {}
void guiOpenSignEditor(SignTileEntity*) {}
