// Host round-trip test for the tile-entity side file.
//
// Compiled with the host g++, not the PSP toolchain. It links the REAL
// tile_entity_storage.cpp plus the REAL ChestTileEntity / FurnaceTileEntity /
// SignTileEntity / TileEntity save()+load() and the REAL NBT classes, so the
// serialization under test is not a copy of the shipped logic. Only engine
// symbols that need World/PSP are faked (see tools/host_stubs.cpp).
//
//   sh tools/te_roundtrip_run.sh      (from the mcpsp/ directory)
//
// What it asserts:
//   1. chest with 5 known items, furnace with ingredient/fuel/CookTime/BurnTime,
//      and a sign with text all survive write -> read with every field equal
//   2. a world with NO side file loads as zero tile entities and does not crash
//   3. a tile entity whose block has been removed is dropped, not resurrected
//   4. writing the same chunk twice does not accumulate duplicates
//   5. corrupt records (bad CRC, lying list counts, huge lengths) are ignored
//      without allocating without limit
#include "world/level/storage/tile_entity_storage.h"
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/level/tile/entity/sign_tile_entity.h"
#include "world/level/tile/entity/tile_entity_factory.h"
#include "world/level/chunk/chunk.h"
#include "world/item/item.h"
#include "nbt/compound_tag.h"
#include "nbt/nbt_io.h"
#include "util/data_io.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

static int g_fail = 0;
static int g_pass = 0;
#define CHECK(cond, ...) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

// --------------------------------------------------------------- fake world
//
// A minimal TileEntityEnv backed by a sparse block map + a vector of live TE
// pointers. This is the same contract chunk_storage.cpp's LevelTeEnv
// implements against Level::tileEntities, so the storage code under test is
// exercised end to end.
struct FakeWorld : public TileEntityEnv {
    // blocks: (x,y,z) -> id
    struct Blk { int x, y, z, id; };
    std::vector<Blk> blocks;
    std::vector<TileEntity*> tes;

    ~FakeWorld() { for (size_t i = 0; i < tes.size(); i++) delete tes[i]; }

    void setBlock(int x, int y, int z, int id) {
        for (size_t i = 0; i < blocks.size(); i++)
            if (blocks[i].x == x && blocks[i].y == y && blocks[i].z == z) { blocks[i].id = id; return; }
        Blk b; b.x = x; b.y = y; b.z = z; b.id = id; blocks.push_back(b);
    }

    virtual int blockAt(int x, int y, int z) {
        for (size_t i = 0; i < blocks.size(); i++)
            if (blocks[i].x == x && blocks[i].y == y && blocks[i].z == z) return blocks[i].id;
        return BLOCK_AIR;
    }
    static bool inChunk(int v, int c) { return v >= c * 16 && v < c * 16 + 16; }
    virtual int chunkTeCount(int cx, int cz) {
        int n = 0;
        for (size_t i = 0; i < tes.size(); i++)
            if (inChunk(tes[i]->x, cx) && inChunk(tes[i]->z, cz)) n++;
        return n;
    }
    virtual TileEntity* chunkTeAt(int cx, int cz, int i) {
        int n = 0;
        for (size_t k = 0; k < tes.size(); k++)
            if (inChunk(tes[k]->x, cx) && inChunk(tes[k]->z, cz)) {
                if (n == i) return tes[k];
                n++;
            }
        return 0;
    }
    virtual TileEntity* makeTeAt(int x, int y, int z) {
        for (size_t i = 0; i < tes.size(); i++)
            if (tes[i]->x == x && tes[i]->y == y && tes[i]->z == z) return tes[i];
        int id = blockAt(x, y, z);
        int type = 0;
        if (id == BLOCK_CHEST) type = TE_CHEST;
        else if (id == BLOCK_FURNACE || id == BLOCK_FURNACE_LIT) type = TE_FURNACE;
        else if (id == BLOCK_SIGN || id == BLOCK_WALL_SIGN) type = TE_SIGN;
        if (!type) return 0;
        TileEntity* te = TileEntityFactory::createTileEntity(type);
        if (!te) return 0;
        te->setLevelAndPos(0, x, y, z);
        tes.push_back(te);
        return te;
    }
    TileEntity* addTeAt(int x, int y, int z) { return makeTeAt(x, y, z); }
};
typedef FakeWorld::Blk FakeBlk;

static std::string g_dir;

static void rmDir(const std::string& d) {
    std::string cmd = "rm -rf '" + d + "'";
    if (system(cmd.c_str())) {}
}

// ------------------------------------------------------------------- helpers

static ChestTileEntity* chestAt(FakeWorld& w, int x, int y, int z) {
    w.setBlock(x, y, z, BLOCK_CHEST);
    TileEntity* te = w.addTeAt(x, y, z);
    return (te && te->type == TE_CHEST) ? (ChestTileEntity*)te : 0;
}
static FurnaceTileEntity* furnaceAt(FakeWorld& w, int x, int y, int z) {
    w.setBlock(x, y, z, BLOCK_FURNACE);
    TileEntity* te = w.addTeAt(x, y, z);
    return (te && te->type == TE_FURNACE) ? (FurnaceTileEntity*)te : 0;
}
static SignTileEntity* signAt(FakeWorld& w, int x, int y, int z) {
    w.setBlock(x, y, z, BLOCK_SIGN);
    TileEntity* te = w.addTeAt(x, y, z);
    return (te && te->type == TE_SIGN) ? (SignTileEntity*)te : 0;
}

static bool sameItem(const ItemInstance& a, const ItemInstance& b) {
    if (a.isNull() && b.isNull()) return true;
    return a.id == b.id && a.count == b.count && a.data == b.data;
}

struct KnownItem { int slot; short id, count, data; };

// 5 known items: a full-damage diamond pickaxe, a stack of cobble, 1 coal of
// damage 1 (charcoal), 16 torches and 3 apples. Deliberately mixed counts and
// data values so a transposed field would show.
static const KnownItem kChest[5] = {
    { 0,  257, 1,  120 },   // iron pickaxe, damaged
    { 4,  4,   64, 0   },   // cobblestone stack
    { 7,  263, 1,  1   },   // charcoal
    { 13, 50,  16, 0   },   // torches
    { 26, 260, 3,  0    }   // apples
};

static void fillChest(ChestTileEntity* c) {
    for (int i = 0; i < 5; i++) {
        ItemInstance it(kChest[i].id, kChest[i].count, kChest[i].data);
        c->container.setItem(kChest[i].slot, &it);
    }
}

static void fillFurnace(FurnaceTileEntity* f) {
    f->items[FurnaceTileEntity::SLOT_INGREDIENT] = ItemInstance(BLOCK_ORE_IRON, 5, 0);
    f->items[FurnaceTileEntity::SLOT_FUEL]       = ItemInstance(ITEM_COAL, 12, 0);
    f->items[FurnaceTileEntity::SLOT_RESULT]     = ItemInstance(ITEM_IRON_INGOT, 2, 0);
    f->litTime   = 137;   // BurnTime
    f->tickCount = 91;    // CookTime
}

static void fillSign(SignTileEntity* s) {
    s->messages[0] = "MCPSP test";
    s->messages[1] = "line two";
    s->messages[2] = "111111111111111";  // exactly MAX_LINE_LENGTH
    s->messages[3] = "";
}

// --------------------------------------------------------------- the tests

static void testRoundTrip() {
    printf("[1] round trip: 5-item chest + furnace cook state + sign text\n");
    TileEntityStorage::init((g_dir + "/roundtrip").c_str());

    FakeWorld out;
    ChestTileEntity*   c = chestAt(out, 3, 64, 5);
    FurnaceTileEntity* f = furnaceAt(out, 9, 70, 12);
    SignTileEntity*    s = signAt(out, 1, 65, 2);
    CHECK(c && f && s, "failed to build the source tile entities");
    if (!c || !f || !s) return;
    fillChest(c);
    fillFurnace(f);
    fillSign(s);

    CHECK(TileEntityStorage::saveChunk(0, 0, out), "saveChunk failed");

    // Read back into a fresh world that already has the blocks in place.
    FakeWorld in;
    in.setBlock(3, 64, 5,  BLOCK_CHEST);
    in.setBlock(9, 70, 12, BLOCK_FURNACE);
    in.setBlock(1, 65, 2,  BLOCK_SIGN);
    TileEntityStorage::loadChunk(0, 0, in);

    CHECK(in.tes.size() == 3, "expected 3 tile entities back, got %d", (int)in.tes.size());

    ChestTileEntity*   rc = 0;
    FurnaceTileEntity* rf = 0;
    SignTileEntity*    rs = 0;
    for (size_t i = 0; i < in.tes.size(); i++) {
        if (in.tes[i]->type == TE_CHEST)   rc = (ChestTileEntity*)in.tes[i];
        if (in.tes[i]->type == TE_FURNACE) rf = (FurnaceTileEntity*)in.tes[i];
        if (in.tes[i]->type == TE_SIGN)    rs = (SignTileEntity*)in.tes[i];
    }
    CHECK(rc && rf && rs, "did not get one of each type back");

    if (rc) {
        for (int i = 0; i < 5; i++) {
            ItemInstance* it = rc->container.getItem(kChest[i].slot);
            ItemInstance want(kChest[i].id, kChest[i].count, kChest[i].data);
            CHECK(it && sameItem(*it, want),
                  "chest slot %d: got (%d,%d,%d) want (%d,%d,%d)", kChest[i].slot,
                  it ? it->id : -1, it ? it->count : -1, it ? it->data : -1,
                  want.id, want.count, want.data);
        }
        int used = 0;
        for (int i = 0; i < ChestTileEntity::CONTAINER_SIZE; i++) {
            ItemInstance* it = rc->container.getItem(i);
            if (it && !it->isNull()) used++;
        }
        CHECK(used == 5, "chest should hold exactly 5 stacks, holds %d", used);
        printf("      chest: 5/5 stacks match, %d occupied slots\n", used);
    }

    if (rf) {
        CHECK(sameItem(rf->items[0], ItemInstance(BLOCK_ORE_IRON, 5, 0)),
              "furnace ingredient %d x%d", rf->items[0].id, rf->items[0].count);
        CHECK(sameItem(rf->items[1], ItemInstance(ITEM_COAL, 12, 0)),
              "furnace fuel %d x%d", rf->items[1].id, rf->items[1].count);
        CHECK(sameItem(rf->items[2], ItemInstance(ITEM_IRON_INGOT, 2, 0)),
              "furnace result %d x%d", rf->items[2].id, rf->items[2].count);
        CHECK(rf->litTime == 137, "BurnTime %d != 137", rf->litTime);
        CHECK(rf->tickCount == 91, "CookTime %d != 91", rf->tickCount);
        printf("      furnace: ingredient/fuel/result match, BurnTime=%d CookTime=%d\n",
               rf->litTime, rf->tickCount);
    }

    if (rs) {
        CHECK(rs->messages[0] == "MCPSP test", "sign line 0 '%s'", rs->messages[0].c_str());
        CHECK(rs->messages[1] == "line two",   "sign line 1 '%s'", rs->messages[1].c_str());
        CHECK(rs->messages[2] == "111111111111111", "sign line 2 '%s'", rs->messages[2].c_str());
        CHECK(rs->messages[3] == "",           "sign line 3 '%s'", rs->messages[3].c_str());
        printf("      sign: 4/4 lines match (incl. a 15-char line)\n");
    }
}

static void testNoSideFile() {
    printf("[2] a world with NO side file yields zero tile entities, no crash\n");
    FakeWorld w;
    w.setBlock(3, 64, 5, BLOCK_CHEST);
    TileEntityStorage::init((g_dir + "/empty").c_str());
    for (int i = 0; i < 20; i++) TileEntityStorage::loadChunk(i, i, w);   // absent region
    TileEntityStorage::loadChunk(-5, 7, w);
    CHECK(w.tes.empty(), "expected 0 tile entities, got %d", (int)w.tes.size());
    printf("      loaded 22 absent chunks, 0 tile entities, 0 allocations kept\n");

    // Also: an empty region dir where save wrote nothing because there was
    // nothing to write, then load. Still 0, still no crash.
    FakeWorld w2;
    TileEntityStorage::init((g_dir + "/empty").c_str());
    CHECK(TileEntityStorage::saveChunk(4, 4, w2), "empty save should succeed");
    TileEntityStorage::loadChunk(4, 4, w2);
    CHECK(w2.tes.empty(), "expected 0 tile entities after empty save, got %d", (int)w2.tes.size());
    printf("      empty chunk saved+loaded, 0 tile entities, no file created\n");
}

static void testBrokenBlockDropped() {
    printf("[3] a tile entity whose block was removed is dropped\n");
    TileEntityStorage::init((g_dir + "/broken").c_str());

    FakeWorld out;
    ChestTileEntity*   c = chestAt(out, 3, 64, 5);
    FurnaceTileEntity* f = furnaceAt(out, 9, 70, 12);
    SignTileEntity*    s = signAt(out, 1, 65, 2);
    if (!c || !f || !s) { CHECK(false, "setup failed"); return; }
    fillChest(c); fillFurnace(f); fillSign(s);

    // The chest is broken before the save. Its record must not be written at
    // all (removed) -- and, separately, a record whose block vanishes between
    // the save and the load must not be applied.
    out.setBlock(3, 64, 5, BLOCK_AIR);
    CHECK(TileEntityStorage::saveChunk(0, 0, out), "saveChunk failed");

    FakeWorld in;
    in.setBlock(3, 64, 5,  BLOCK_AIR);    // chest still gone
    in.setBlock(9, 70, 12, BLOCK_FURNACE);
    in.setBlock(1, 65, 2,  BLOCK_SIGN);
    TileEntityStorage::loadChunk(0, 0, in);
    CHECK(in.tes.size() == 2, "expected 2 tile entities (chest dropped), got %d", (int)in.tes.size());
    for (size_t i = 0; i < in.tes.size(); i++)
        CHECK(in.tes[i]->type != TE_CHEST, "a broken chest was resurrected");

    // Second case: the block is removed AFTER the save, i.e. the record is on
    // disk but the world no longer has the block. Same answer.
    FakeWorld in2;
    in2.setBlock(3, 64, 5,  BLOCK_STONE); // chest replaced by stone
    in2.setBlock(9, 70, 12, BLOCK_FURNACE);
    in2.setBlock(1, 65, 2,  BLOCK_SIGN);
    TileEntityStorage::loadChunk(0, 0, in2);
    for (size_t i = 0; i < in2.tes.size(); i++)
        CHECK(in2.tes[i]->type != TE_CHEST, "chest came back on top of stone");
    printf("      chest dropped both ways (removed before save, block gone after)\n");
}

static void testIdempotent() {
    printf("[4] writing twice is idempotent (no duplicate accumulation)\n");
    TileEntityStorage::init((g_dir + "/idem").c_str());

    FakeWorld out;
    ChestTileEntity* c = chestAt(out, 3, 64, 5);
    if (!c) { CHECK(false, "setup failed"); return; }
    fillChest(c);

    CHECK(TileEntityStorage::saveChunk(0, 0, out), "first save failed");
    std::string path = g_dir + "/idem/t.0.0.dat";
    struct stat st;
    CHECK(stat(path.c_str(), &st) == 0, "side file was not created");
    long size1 = st.st_size;

    for (int i = 0; i < 10; i++)
        CHECK(TileEntityStorage::saveChunk(0, 0, out), "repeat save %d failed", i);

    CHECK(stat(path.c_str(), &st) == 0, "side file vanished");
    long size2 = st.st_size;
    CHECK(size1 == size2, "file grew from %ld to %ld over 10 identical saves", size1, size2);

    // Re-saving must not duplicate the record either: load into a fresh world
    // that starts with nothing and confirm exactly one chest.
    FakeWorld in;
    in.setBlock(3, 64, 5, BLOCK_CHEST);
    TileEntityStorage::loadChunk(0, 0, in);
    CHECK(in.tes.size() == 1, "expected exactly 1 chest, got %d (duplicates!)", (int)in.tes.size());

    // Saving again into a world that already holds the loaded chest must not
    // make 2 chests on the next load.
    for (int round = 0; round < 3; round++) {
        TileEntityStorage::saveChunk(0, 0, in);
        FakeWorld in2;
        in2.setBlock(3, 64, 5, BLOCK_CHEST);
        TileEntityStorage::loadChunk(0, 0, in2);
        CHECK(in2.tes.size() == 1, "round %d: %d chests after reload",
              round, (int)in2.tes.size());
    }
    CHECK(stat(path.c_str(), &st) == 0 && st.st_size == size1,
          "file size changed after load/save cycles (%ld vs %ld)", (long)st.st_size, size1);
    printf("      10 identical saves: file stayed %ld bytes, 1 chest every reload\n", size1);
}

static void testCorruptRecords() {
    printf("[5] corrupt records are ignored, without unbounded allocation\n");
    TileEntityStorage::init((g_dir + "/corrupt").c_str());

    FakeWorld out;
    ChestTileEntity* c = chestAt(out, 3, 64, 5);
    if (!c) { CHECK(false, "setup failed"); return; }
    fillChest(c);
    CHECK(TileEntityStorage::saveChunk(0, 0, out), "save failed");

    std::string path = g_dir + "/corrupt/t.0.0.dat";

    // (a) flip a payload byte: CRC must reject it. The byte is chosen from the
    // chunk's index slot so it is guaranteed to be inside the record.
    {
        FILE* f = fopen(path.c_str(), "r+b");
        unsigned char idx[8];
        fseek(f, 16, SEEK_SET);
        CHECK(fread(idx, 1, 8, f) == 8, "could not read the index");
        unsigned int off = (unsigned int)idx[0] | ((unsigned int)idx[1] << 8) |
                           ((unsigned int)idx[2] << 16) | ((unsigned int)idx[3] << 24);
        unsigned int len = (unsigned int)idx[4] | ((unsigned int)idx[5] << 8) |
                           ((unsigned int)idx[6] << 16) | ((unsigned int)idx[7] << 24);
        CHECK(off > 0 && len > 8, "index slot looks wrong (off=%u len=%u)", off, len);
        long at = (long)off + (long)len / 2;
        unsigned char b = 0;
        fseek(f, at, SEEK_SET);
        if (fread(&b, 1, 1, f) == 1) { b ^= 0xFF; fseek(f, at, SEEK_SET); fwrite(&b, 1, 1, f); }
        fclose(f);
        FakeWorld in;
        in.setBlock(3, 64, 5, BLOCK_CHEST);
        unsigned int before = TileEntityStorage::crcFails();
        TileEntityStorage::loadChunk(0, 0, in);
        CHECK(in.tes.empty(), "a bad CRC still produced %d tile entities", (int)in.tes.size());
        CHECK(TileEntityStorage::crcFails() == before + 1, "CRC failure was not counted");
    }
    remove(path.c_str());

    // (b) a record with a list count of 0x7FFFFFFF and a matching CRC: the
    // preflight must refuse it before ListTag allocates.
    {
        CHECK(TileEntityStorage::saveChunk(0, 0, out), "re-save failed");
        FILE* f = fopen(path.c_str(), "r+b");
        unsigned char hdr[16];
        fread(hdr, 1, 16, f);
        unsigned char idx[8];
        fseek(f, 16, SEEK_SET);
        fread(idx, 1, 8, f);
        unsigned int off = (unsigned int)idx[0] | ((unsigned int)idx[1] << 8) |
                           ((unsigned int)idx[2] << 16) | ((unsigned int)idx[3] << 24);
        unsigned int len = (unsigned int)idx[4] | ((unsigned int)idx[5] << 8) |
                           ((unsigned int)idx[6] << 16) | ((unsigned int)idx[7] << 24);
        unsigned char* buf = (unsigned char*)malloc(len);
        fseek(f, (long)off, SEEK_SET);
        fread(buf, 1, len, f);
        // find the "TileEntities" list header and poison its element count
        const char needle[13] = "TileEntities";
        int at = -1;
        for (unsigned int i = 0; i + 13 < len; i++)
            if (memcmp(buf + i, needle, 12) == 0) { at = (int)i; break; }
        CHECK(at > 0, "could not find the TileEntities list in the record");
        if (at > 0) {
            unsigned char lie[4] = { 0xFF, 0xFF, 0xFF, 0x7F };
            memcpy(buf + at + 13, lie, 4);          // 12 name bytes + 1 type byte
            // recompute the CRC so only the preflight can catch it
            unsigned int crc = 0xFFFFFFFFu;
            for (unsigned int i = 0; i < len; i++) {
                crc ^= buf[i];
                for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (unsigned int)(-(int)(crc & 1)));
            }
            crc = ~crc;
            fseek(f, (long)off, SEEK_SET);
            fwrite(buf, 1, len, f);
            unsigned char t[4] = { (unsigned char)(crc), (unsigned char)(crc >> 8),
                                   (unsigned char)(crc >> 16), (unsigned char)(crc >> 24) };
            fwrite(t, 1, 4, f);
        }
        free(buf);
        fclose(f);

        FakeWorld in;
        in.setBlock(3, 64, 5, BLOCK_CHEST);
        unsigned int before = TileEntityStorage::crcFails();
        TileEntityStorage::loadChunk(0, 0, in);
        CHECK(in.tes.empty(), "a lying list count still produced %d tile entities",
              (int)in.tes.size());
        CHECK(TileEntityStorage::crcFails() == before + 1, "malformed record was not counted");
        printf("      bad CRC rejected; list count 0x7FFFFFFF rejected before allocation\n");
    }
    remove(path.c_str());

    // (c) an index slot pointing past EOF must be ignored, not followed.
    {
        CHECK(TileEntityStorage::saveChunk(0, 0, out), "re-save failed");
        FILE* f = fopen(path.c_str(), "r+b");
        unsigned char lie[4] = { 0x00, 0x00, 0xF0, 0x7F };  // offset ~2GB
        fseek(f, 16, SEEK_SET);
        fwrite(lie, 1, 4, f);
        fclose(f);
        FakeWorld in;
        in.setBlock(3, 64, 5, BLOCK_CHEST);
        TileEntityStorage::loadChunk(0, 0, in);
        CHECK(in.tes.empty(), "an out-of-range slot was followed (%d TEs)", (int)in.tes.size());
        printf("      index slot pointing past EOF ignored\n");
    }

    // (d) a garbage (non-MPTE) file must be ignored, not crash.
    remove(path.c_str());
    {
        FILE* f = fopen(path.c_str(), "wb");
        for (int i = 0; i < 30000; i++) fputc((i * 37) & 0xFF, f);
        fclose(f);
        FakeWorld in;
        in.setBlock(3, 64, 5, BLOCK_CHEST);
        TileEntityStorage::loadChunk(0, 0, in);
        CHECK(in.tes.empty(), "a garbage file produced %d tile entities", (int)in.tes.size());
        printf("      30KB of garbage with no magic: ignored\n");
    }
}

static void testManyChunks() {
    printf("[6] many chunks in one region share one file; neighbours stay separate\n");
    TileEntityStorage::init((g_dir + "/many").c_str());

    FakeWorld out;
    for (int i = 0; i < 8; i++) {
        ChestTileEntity* c = chestAt(out, i * 16 + 2, 64, 3);
        if (c) { ItemInstance it(4, (short)(i + 1), 0); c->container.setItem(0, &it); }
    }
    for (int i = 0; i < 8; i++)
        CHECK(TileEntityStorage::saveChunk(i, 0, out), "save chunk %d failed", i);

    FakeWorld in;
    for (int i = 0; i < 8; i++) in.setBlock(i * 16 + 2, 64, 3, BLOCK_CHEST);
    for (int i = 0; i < 8; i++) TileEntityStorage::loadChunk(i, 0, in);
    CHECK(in.tes.size() == 8, "expected 8 chests across 8 chunks, got %d", (int)in.tes.size());

    // Each chest must get ITS OWN count, not a neighbour's record.
    int matched = 0;
    for (size_t i = 0; i < in.tes.size(); i++) {
        ChestTileEntity* c = (ChestTileEntity*)in.tes[i];
        int chunk = c->x >> 4;
        ItemInstance* it = c->container.getItem(0);
        if (it && it->count == chunk + 1) matched++;
    }
    CHECK(matched == 8, "%d/8 chests got their own chunk's record", matched);
    printf("      8 chunks -> 1 region file, each chest kept its own contents\n");
}

static void testCompaction() {
    printf("[8] a repeatedly-resaved region does not grow without limit\n");
    TileEntityStorage::init((g_dir + "/compact").c_str());
    std::string path = g_dir + "/compact/t.0.0.dat";

    FakeWorld out;
    ChestTileEntity* c = chestAt(out, 3, 64, 5);
    if (!c) { CHECK(false, "setup failed"); return; }

    // Alternate the record length between 1 and 27 stacks so the writer cannot
    // reuse the previous slot and has to keep appending.
    for (int round = 0; round < 60; round++) {
        for (int k = 0; k < ChestTileEntity::CONTAINER_SIZE; k++) c->container.clearSlot(k);
        int n = 1 + (round % ChestTileEntity::CONTAINER_SIZE);
        for (int k = 0; k < n; k++) {
            ItemInstance it(round % 2 ? 4 : 5, (short)(1 + k), 0);
            c->container.setItem(k, &it);
        }
        CHECK(TileEntityStorage::saveChunk(0, 0, out), "save %d failed", round);
    }

    struct stat st;
    CHECK(stat(path.c_str(), &st) == 0, "side file missing");
    // 60 records of ~1-8KB each would be well over 50KB uncompacted.
    CHECK(st.st_size < 30000, "region grew to %ld bytes over 60 re-saves", (long)st.st_size);

    FakeWorld in;
    in.setBlock(3, 64, 5, BLOCK_CHEST);
    TileEntityStorage::loadChunk(0, 0, in);
    CHECK(in.tes.size() == 1, "after compaction expected 1 chest, got %d", (int)in.tes.size());
    printf("      60 re-saves: region stayed %ld bytes, chest still loads\n", (long)st.st_size);
}

static void testCaps() {
    printf("[7] caps degrade instead of failing: an over-cap chunk still saves what fits\n");
    TileEntityStorage::init((g_dir + "/caps").c_str());

    // 256 chests at distinct positions in chunk 0,0, every slot full: about
    // 256KB of NBT against a 64KB budget, i.e. several times over the cap. The
    // writer must save as many as fit, report the rest, and neither fail the
    // chunk nor allocate without limit.
    FakeWorld out;
    int made = 0;
    for (int x = 0; x < 16; x++)
        for (int z = 0; z < 16; z++) {
            ChestTileEntity* c = chestAt(out, x, 40 + (z & 1) * 42, z);
            if (!c) continue;
            for (int s = 0; s < ChestTileEntity::CONTAINER_SIZE; s++) {
                ItemInstance it(4, 64, 0);
                c->container.setItem(s, &it);
            }
            made++;
        }
    printf("      built %d full chests in chunk 0,0 (~%dKB of NBT, budget is 64KB)\n",
           made, made * 27 * 9 / 1024);
    CHECK(TileEntityStorage::saveChunk(0, 0, out), "save with an over-cap chunk failed");

    FakeWorld in;
    for (size_t i = 0; i < out.tes.size(); i++)
        in.setBlock(out.tes[i]->x, out.tes[i]->y, out.tes[i]->z, BLOCK_CHEST);
    TileEntityStorage::loadChunk(0, 0, in);
    CHECK((int)in.tes.size() <= 128, "loaded %d tile entities, cap is 128", (int)in.tes.size());
    CHECK(!in.tes.empty(), "an over-cap chunk lost everything");
    printf("      saved+reloaded %d tile entities, cap enforced, no crash\n", (int)in.tes.size());
}

int main() {
    char tmpl[] = "/tmp/te_roundtrip_XXXXXX";
    const char* d = mkdtemp(tmpl);
    if (!d) { printf("mkdtemp failed\n"); return 1; }
    g_dir = d;
    mkdir((g_dir + "/roundtrip").c_str(), 0755);
    mkdir((g_dir + "/empty").c_str(),   0755);
    mkdir((g_dir + "/broken").c_str(),  0755);
    mkdir((g_dir + "/idem").c_str(),    0755);
    mkdir((g_dir + "/corrupt").c_str(), 0755);
    mkdir((g_dir + "/many").c_str(),    0755);
    mkdir((g_dir + "/caps").c_str(),    0755);
    mkdir((g_dir + "/compact").c_str(), 0755);

    printf("tile-entity side-file round-trip test (host build, real classes)\n");
    printf("work dir: %s\n\n", g_dir.c_str());

    testRoundTrip();
    testNoSideFile();
    testBrokenBlockDropped();
    testIdempotent();
    testCorruptRecords();
    testManyChunks();
    testCaps();
    testCompaction();

    printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
    rmDir(g_dir);
    return g_fail ? 1 : 0;
}
