// Host-side proof for dungeon/temple chest loot.
//
// Runs the real structure generator against the same mocked flat world that
// tools/struct_test/struct_host_test.cpp uses (mock callbacks over a std::map),
// and checks the loot path that structures.cpp owns:
//
//   [1] chest blocks   -- dungeons and temples actually place BLOCK_CHEST
//   [2] determinism    -- the rolled loot is identical for the same seed
//   [3] seed-varying   -- a different world seed rolls different loot
//   [4] containment    -- no loot position ever falls outside the target chunk
//   [5] bounded        -- one chest never asks for more stacks than the cap and
//                         one chunk never records more chests than the cap
//   [6] real items     -- every rolled id is an item this port defines. The
//                         defined set is extracted from item.cpp by the build
//                         script and passed as argv[1], so a table row naming
//                         an item that item.cpp never constructs (emerald,
//                         saddle, music disc) fails here instead of putting a
//                         null stack in a survival chest.
//
// WHAT THIS CANNOT COVER: the actual ChestTileEntity fill. structuresLootApply()
// needs Level, ChestTileEntity and FillingContainer, i.e. the whole engine, so
// it cannot be linked into a host test that stubs the world. It is covered by
// psp-gcc -fsyntax-only only. Everything below it -- the tables, the roll, the
// recorded positions and their seeds -- is exercised for real.
#include "world/level/levelgen/structures.h"
#include "world/item/item.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <map>

// ---- mock flat world (same shape as struct_host_test.cpp) ------------------
struct MockWorld {
    unsigned char topId;
    int height;
    std::map<long long, unsigned char> blocks;
    std::vector<std::pair<int, std::pair<int, int> > > writes;
    int chests;
};

static unsigned char mTop(void* c, int, int)  { return ((MockWorld*)c)->topId; }
static int  mHeight(void* c, int, int)        { return ((MockWorld*)c)->height; }
static bool mReady(void* c, int, int)         { (void)c; return true; }
static unsigned char mBlock(void* c, int, int y, int) {
    MockWorld* m = (MockWorld*)c;
    return y < m->height ? m->topId : 0;
}
static void mPut(void* c, int x, int y, int z, unsigned char id, unsigned char) {
    MockWorld* m = (MockWorld*)c;
    m->writes.push_back(std::make_pair(x, std::make_pair(y, z)));
    long long key = ((long long)(x & 0xFFFF) << 32) ^ ((long long)(z & 0xFFFF) << 16) ^ (y & 0xFFFF);
    m->blocks[key] = id;
    if (id == BLOCK_CHEST) m->chests++;
}

static int fails = 0, total = 0;
static void ck(const char* n, bool c) {
    total++;
    if (!c) { fails++; printf("  FAIL %s\n", n); }
    else printf("  ok   %s\n", n);
}

static void runChunk(MockWorld& m, unsigned seed, int cx, int cz, unsigned types,
                     StructureSink* out) {
    m.writes.clear(); m.blocks.clear(); m.chests = 0;
    StructureWorld w;
    w.ctx = &m; w.put = mPut; w.height = mHeight; w.top = mTop;
    w.block = mBlock; w.ready = mReady;
    StructureSink s;
    structureSinkInit(&s, &w, cx, cz);
    structuresForChunk(s, seed, cx, cz, types);
    if (out) *out = s;
}

// The rolled contents of one chest, flattened for comparison.
struct Roll {
    std::vector<short> ids;
    std::vector<unsigned char> counts;
};

static Roll rollOf(const StructureLootPos& p) {
    Roll r;
    short ids[STRUCT_LOOT_MAX_STACKS];
    unsigned char counts[STRUCT_LOOT_MAX_STACKS];
    int n = structureLootRoll(p.seed, p.table, ids, counts, STRUCT_LOOT_MAX_STACKS);
    for (int i = 0; i < n; i++) { r.ids.push_back(ids[i]); r.counts.push_back(counts[i]); }
    return r;
}

static bool sameRoll(const Roll& a, const Roll& b) {
    return a.ids == b.ids && a.counts == b.counts;
}

int main(int argc, char** argv) {
    printf("=== [1] real chest blocks are placed ===\n");
    {
        int dungeonChunks = 0, dungeonChests = 0, templeChunks = 0, templeChests = 0;
        int craftingLeft = 0;
        for (int cx = -40; cx <= 40; cx++)
            for (int cz = -40; cz <= 40; cz++) {
                MockWorld d; d.topId = BLOCK_STONE; d.height = 70; d.chests = 0;
                StructureSink sd;
                runChunk(d, 12345u, cx, cz, STRUCT_TYPE_DUNGEON, &sd);
                if (sd.lootN) dungeonChunks++;
                dungeonChests += d.chests;

                MockWorld t; t.topId = BLOCK_SAND; t.height = 70; t.chests = 0;
                StructureSink st;
                runChunk(t, 12345u, cx, cz, STRUCT_TYPE_TEMPLE, &st);
                if (st.lootN) templeChunks++;
                templeChests += t.chests;

                for (std::map<long long, unsigned char>::iterator it = d.blocks.begin();
                     it != d.blocks.end(); ++it)
                    if (it->second == BLOCK_CRAFTING_TABLE) craftingLeft++;
                for (std::map<long long, unsigned char>::iterator it = t.blocks.begin();
                     it != t.blocks.end(); ++it)
                    if (it->second == BLOCK_CRAFTING_TABLE) craftingLeft++;
            }
        printf("     dungeons: %d chunks, %d BLOCK_CHEST blocks\n", dungeonChunks, dungeonChests);
        printf("     temples : %d chunks, %d BLOCK_CHEST blocks\n", templeChunks, templeChests);
        ck("dungeons place real chest blocks", dungeonChunks > 0 && dungeonChests > 0);
        ck("temples place real chest blocks", templeChunks > 0 && templeChests > 0);
        ck("no crafting-table stand-ins left anywhere", craftingLeft == 0);
        ck("dungeons place two chests each", dungeonChunks > 0 && dungeonChests == dungeonChunks * 2);
    }

    printf("=== [2] determinism: same seed gives the same loot ===\n");
    {
        int mismatches = 0, tested = 0;
        for (int cx = -40; cx <= 40; cx++)
            for (int cz = -40; cz <= 40; cz++) {
                MockWorld a; a.topId = BLOCK_STONE; a.height = 70; a.chests = 0;
                MockWorld b; b.topId = BLOCK_STONE; b.height = 70; b.chests = 0;
                StructureSink sa, sb;
                runChunk(a, 777u, cx, cz, STRUCT_TYPE_DUNGEON | STRUCT_TYPE_TEMPLE, &sa);
                runChunk(b, 777u, cx, cz, STRUCT_TYPE_DUNGEON | STRUCT_TYPE_TEMPLE, &sb);
                if (sa.lootN != sb.lootN) { mismatches++; continue; }
                for (int i = 0; i < (int)sa.lootN; i++) {
                    tested++;
                    if (sa.loot[i].x != sb.loot[i].x || sa.loot[i].y != sb.loot[i].y ||
                        sa.loot[i].z != sb.loot[i].z || sa.loot[i].seed != sb.loot[i].seed ||
                        sa.loot[i].table != sb.loot[i].table ||
                        !sameRoll(rollOf(sa.loot[i]), rollOf(sb.loot[i]))) mismatches++;
                }
            }
        printf("     %d chest positions re-derived, %d mismatches\n", tested, mismatches);
        ck("identical loot for the same (seed, chunk)", tested > 0 && mismatches == 0);
    }

    printf("=== [3] a different world seed rolls different loot ===\n");
    {
        // The dungeon's own position is seed-dependent, so two seeds almost
        // never place a chest in the same spot. Record the SAME position under
        // two world seeds instead: that is the case a save/reload actually
        // exercises, and it isolates the seed mixer from the layout.
        int compared = 0, different = 0;
        for (int k = 0; k < 64; k++) {
            MockWorld m; m.topId = BLOCK_STONE; m.height = 70; m.chests = 0;
            StructureSink sa;
            runChunk(m, 111u, 0, 0, 0, &sa);            // initialise the sink, no blocks
            StructureSink sb = sa;
            sb.lootN = 0;
            // Chunk (0,0) covers world 0..15, so keep the probe inside it.
            const int px = k & 15, pz = (k >> 4) & 15;
            structureLootAt(&sa, px, 30, pz, STRUCT_LOOT_DUNGEON, 111u);
            structureLootAt(&sb, px, 30, pz, STRUCT_LOOT_DUNGEON, 222u);
            if (!sa.lootN || !sb.lootN) continue;
            compared++;
            if (!sameRoll(rollOf(sa.loot[0]), rollOf(sb.loot[0]))) different++;
        }
        printf("     %d positions recorded under both seeds, %d rolled differently\n",
               compared, different);
        ck("the same chest position rolls different loot under another seed",
           compared > 0 && different == compared);

        // And the roll function itself must not ignore its seed.
        short ia[STRUCT_LOOT_MAX_STACKS], ib[STRUCT_LOOT_MAX_STACKS];
        unsigned char ca[STRUCT_LOOT_MAX_STACKS], cb[STRUCT_LOOT_MAX_STACKS];
        int na = structureLootRoll(0xA1B2C3D4u, STRUCT_LOOT_DUNGEON, ia, ca, STRUCT_LOOT_MAX_STACKS);
        int nb = structureLootRoll(0x5E6F7A8Bu, STRUCT_LOOT_DUNGEON, ib, cb, STRUCT_LOOT_MAX_STACKS);
        bool differs = (na != nb);
        for (int i = 0; i < na && i < nb && !differs; i++)
            if (ia[i] != ib[i] || ca[i] != cb[i]) differs = true;
        printf("     seed A rolls %d stacks, seed B rolls %d stacks, contents differ: %s\n",
               na, nb, differs ? "yes" : "no");
        ck("roll depends on the seed", differs);

        // Temple chests too, so both tables are covered.
        int tDiff = 0, tCmp = 0;
        for (unsigned seed = 1; seed < 200; seed += 7) {
            short x[STRUCT_LOOT_MAX_STACKS], y[STRUCT_LOOT_MAX_STACKS];
            unsigned char cx[STRUCT_LOOT_MAX_STACKS], cy[STRUCT_LOOT_MAX_STACKS];
            int nx = structureLootRoll(seed, STRUCT_LOOT_TEMPLE, x, cx, STRUCT_LOOT_MAX_STACKS);
            int ny = structureLootRoll(seed + 0x1000u, STRUCT_LOOT_TEMPLE, y, cy, STRUCT_LOOT_MAX_STACKS);
            tCmp++;
            bool d = (nx != ny);
            for (int i = 0; i < nx && i < ny && !d; i++) if (x[i] != y[i] || cx[i] != cy[i]) d = true;
            if (d) tDiff++;
        }
        printf("     temple table: %d/%d seed pairs roll differently\n", tDiff, tCmp);
        ck("temple rolls depend on the seed too", tCmp > 0 && tDiff > tCmp / 2);
    }

    printf("=== [4] containment: loot never lands outside the target chunk ===\n");
    {
        int outside = 0, recorded = 0;
        for (int cx = -40; cx <= 40; cx++)
            for (int cz = -40; cz <= 40; cz++) {
                MockWorld m; m.topId = BLOCK_SAND; m.height = 70; m.chests = 0;
                StructureSink s;
                runChunk(m, 4242u, cx, cz, STRUCT_TYPE_ALL, &s);
                int x0 = cx * 16, z0 = cz * 16;
                for (int i = 0; i < (int)s.lootN; i++) {
                    recorded++;
                    int x = s.loot[i].x, y = s.loot[i].y, z = s.loot[i].z;
                    if (x < x0 || x >= x0 + 16 || z < z0 || z >= z0 + 16 ||
                        y < 0 || y >= CHUNK_SY) outside++;
                }
            }
        printf("     %d loot positions over 6561 chunks, %d outside\n", recorded, outside);
        ck("every loot position is inside its own chunk", outside == 0);
    }

    printf("=== [5] the loot list and each chest are bounded ===\n");
    {
        unsigned maxLoot = 0;
        int overCap = 0, emptyRoll = 0;
        int maxStacks = 0;
        for (int cx = -40; cx <= 40; cx++)
            for (int cz = -40; cz <= 40; cz++) {
                // Both surfaces, so the two-chest dungeon and the one-chest
                // temple quarter are both measured.
                for (int surf = 0; surf < 2; surf++) {
                    MockWorld m; m.topId = surf ? BLOCK_SAND : BLOCK_STONE;
                    m.height = 70; m.chests = 0;
                    StructureSink s;
                    runChunk(m, 909u, cx, cz, STRUCT_TYPE_ALL, &s);
                    if (s.lootN > maxLoot) maxLoot = s.lootN;
                    if (s.lootN > STRUCT_MAX_LOOT) overCap++;
                    for (int i = 0; i < (int)s.lootN; i++) {
                        Roll r = rollOf(s.loot[i]);
                        if (r.ids.empty()) emptyRoll++;
                        if ((int)r.ids.size() > maxStacks) maxStacks = (int)r.ids.size();
                    }
                }
            }
        printf("     max loot positions in one chunk = %u (cap %d)\n", maxLoot, STRUCT_MAX_LOOT);
        printf("     max stacks rolled into one chest = %d (cap %d)\n",
               maxStacks, STRUCT_LOOT_MAX_STACKS);
        ck("loot list never exceeds STRUCT_MAX_LOOT", overCap == 0);
        ck("no chest rolls an empty table", emptyRoll == 0);
        ck("a chest never exceeds STRUCT_LOOT_MAX_STACKS", maxStacks <= STRUCT_LOOT_MAX_STACKS);
    }

    printf("=== [6] every rolled id is an item this port defines ===\n");
    {
        // Read the set of ids item.cpp really constructs. A copied 1.7 table
        // (emerald, saddle, music disc) would name ids outside it, and a chest
        // holding such an id renders and stacks as a null item.
        static int defined[4096];
        int definedN = 0;
        if (argc > 1) {
            FILE* f = fopen(argv[1], "r");
            if (f) {
                int id;
                char name[64];
                while (fscanf(f, "%d %63s", &id, name) == 2) {
                    if (id > 0 && id < 4096) { defined[id] = 1; definedN++; }
                }
                fclose(f);
            }
        }
        printf("     %d item ids known to item.cpp\n", definedN);

        int unknown = 0, badCount = 0, rolls = 0;
        for (unsigned seed = 0; seed < 4000; seed += 37) {
            for (int table = STRUCT_LOOT_DUNGEON; table <= STRUCT_LOOT_TEMPLE; table++) {
                short ids[STRUCT_LOOT_MAX_STACKS];
                unsigned char counts[STRUCT_LOOT_MAX_STACKS];
                int n = structureLootRoll(seed * 2654435761u, (unsigned char)table,
                                          ids, counts, STRUCT_LOOT_MAX_STACKS);
                for (int i = 0; i < n; i++) {
                    rolls++;
                    if (!defined[ids[i]]) {
                        unknown++;
                        if (unknown <= 5)
                            printf("     UNDEFINED item id %d from table %d\n", ids[i], table);
                    }
                    if (counts[i] == 0 || counts[i] > 64) {
                        badCount++;
                        printf("     bad count %d for item %d\n", counts[i], ids[i]);
                    }
                }
            }
        }
        printf("     %d rolled stacks, %d undefined, %d bad counts\n", rolls, unknown, badCount);
        ck("item.cpp really defines some items", definedN > 100);
        ck("no roll names an item this port does not have", unknown == 0);
        ck("every roll has a sane stack count", badCount == 0);
        ck("rolls actually happen", rolls > 0);
    }

    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total - fails, fails, total);
    return fails ? 1 : 0;
}
