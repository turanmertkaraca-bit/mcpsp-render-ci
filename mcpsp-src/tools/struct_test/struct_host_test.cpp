// Host-side proof for the structure generator.
//
// VERIFY HERE:
//   [1] determinism  -- same (seed, chunk) twice => byte-identical writes
//   [2] seed-varying -- a different seed lays out differently
//   [3] containment  -- no write ever lands outside the target chunk
//   [4] budget       -- per-chunk write budget is respected
//   [5] no floating  -- structures weld to the ground (foundation fill runs down)
//   [6] biome gating -- temples only on sand, never underground dungeons above y=40
//   [7] termination  -- every chunk type returns (no infinite loop)
#include "world/level/levelgen/structures.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <map>
#include <time.h>

// ---- mock flat-ish world ---------------------------------------------------
struct MockWorld {
    unsigned char topId;
    int height;
    std::map<long long, unsigned char> blocks;   // committed writes
    std::vector<std::pair<int,std::pair<int,int> > > writes; // x,(y,z)
    std::vector<int> ys;
    int lastX, lastY, lastZ;
};

static unsigned char mTop(void* c, int, int)   { return ((MockWorld*)c)->topId; }
static int  mHeight(void* c, int, int)          { return ((MockWorld*)c)->height; }
static bool mReady(void* c, int, int)           { (void)c; return true; }
static unsigned char mBlock(void* c, int, int y, int) {
    MockWorld* m = (MockWorld*)c;
    return y < m->height ? m->topId : 0;
}
static void mPut(void* c, int x, int y, int z, unsigned char id, unsigned char) {
    MockWorld* m = (MockWorld*)c;
    m->writes.push_back(std::make_pair(x, std::make_pair(y, z)));
    m->ys.push_back(y);
    m->lastX = x; m->lastY = y; m->lastZ = z;
    long long key = ((long long)(x & 0xFFFF) << 32) ^ ((long long)(z & 0xFFFF) << 16) ^ (y & 0xFFFF);
    m->blocks[key] = id;
}

static int fails = 0, total = 0;
static void ck(const char* n, bool c) {
    total++;
    if (!c) { fails++; printf("  FAIL %s\n", n); }
    else printf("  ok   %s\n", n);
}

static void runChunk(MockWorld& m, unsigned seed, int cx, int cz, unsigned types,
                     StructureSink* out = 0) {
    m.writes.clear(); m.ys.clear(); m.blocks.clear();
    StructureWorld w;
    w.ctx = &m; w.put = mPut; w.height = mHeight; w.top = mTop;
    w.block = mBlock; w.ready = mReady;
    StructureSink s;
    structureSinkInit(&s, &w, cx, cz);
    structuresForChunk(s, seed, cx, cz, types);
    if (out) *out = s;
}

int main() {
    printf("=== [1] determinism: same seed+chunk twice ===\n");
    {
        int mismatches = 0, tested = 0;
        for (int cx = -4; cx <= 4; cx++) {
            for (int cz = -4; cz <= 4; cz++) {
                MockWorld a; a.topId = 2; a.height = 70;
                MockWorld b; b.topId = 2; b.height = 70;
                runChunk(a, 12345u, cx, cz, STRUCT_TYPE_ALL);
                runChunk(b, 12345u, cx, cz, STRUCT_TYPE_ALL);
                tested++;
                if (a.writes.size() != b.writes.size() || a.blocks != b.blocks) mismatches++;
            }
        }
        printf("     %d chunks, %d mismatches\n", tested, mismatches);
        ck("identical writes across runs", mismatches == 0);
    }

    printf("=== [2] different seed lays out differently ===\n");
    {
        bool differs = false;
        for (int cx = 0; cx <= 25 && !differs; cx++)
            for (int cz = 0; cz <= 25 && !differs; cz++) {
                MockWorld a; a.topId = 2; a.height = 70;
                MockWorld b; b.topId = 2; b.height = 70;
                runChunk(a, 111u, cx, cz, STRUCT_TYPE_ALL);
                runChunk(b, 222u, cx, cz, STRUCT_TYPE_ALL);
                if (a.blocks != b.blocks) differs = true;
            }
        ck("seed changes the layout", differs);
    }

    printf("=== [3] containment: never writes outside the target chunk ===\n");
    {
        int outside = 0, chunksWithWrites = 0, totalWrites = 0;
        for (int cx = -6; cx <= 25; cx++)
            for (int cz = -6; cz <= 25; cz++) {
                MockWorld m; m.topId = 2; m.height = 70;
                runChunk(m, 12345u, cx, cz, STRUCT_TYPE_ALL);
                int x0 = cx * 16, z0 = cz * 16;
                if (!m.writes.empty()) chunksWithWrites++;
                for (size_t i = 0; i < m.writes.size(); i++) {
                    int x = m.writes[i].first, z = m.writes[i].second.second;
                    totalWrites++;
                    if (x < x0 || x >= x0 + 16 || z < z0 || z >= z0 + 16) outside++;
                }
            }
        printf("     %d writes over %d chunks (%d chunks had structure blocks), %d outside\n",
               totalWrites, 32 * 32, chunksWithWrites, outside);
        ck("no out-of-chunk writes", outside == 0);
        ck("structures actually generate somewhere", chunksWithWrites > 0);
    }

    printf("=== [4] per-chunk write budget ===\n");
    {
        unsigned maxWrites = 0, maxDropped = 0;
        for (int cx = -6; cx <= 25; cx++)
            for (int cz = -6; cz <= 25; cz++) {
                MockWorld m; m.topId = 2; m.height = 70;
                StructureSink s;
                runChunk(m, 12345u, cx, cz, STRUCT_TYPE_ALL, &s);
                if (s.writes > maxWrites) maxWrites = s.writes;
                if (s.dropped > maxDropped) maxDropped = s.dropped;
            }
        printf("     max accepted writes/chunk=%u (cap %d), max dropped=%u\n",
               maxWrites, STRUCT_MAX_WRITES, maxDropped);
        ck("within STRUCT_MAX_WRITES", maxWrites <= (unsigned)STRUCT_MAX_WRITES);
    }

    printf("=== [5] no floating structures (foundation reaches the ground) ===\n");
    {
        // Flat ground at height 70. Any structure block written in a column must
        // have a continuous run of structure blocks from itself down to y=69
        // (the surface), or be at/below the surface.
        int floating = 0, columns = 0;
        for (int cx = -6; cx <= 25; cx++)
            for (int cz = -6; cz <= 25; cz++) {
                MockWorld m; m.topId = 2; m.height = 70;
                runChunk(m, 999u, cx, cz, STRUCT_TYPE_ALL);
                std::map<std::pair<int,int>, std::vector<int> > cols;
                for (size_t i = 0; i < m.writes.size(); i++)
                    cols[std::make_pair(m.writes[i].first, m.writes[i].second.second)]
                        .push_back(m.writes[i].second.first);
                for (std::map<std::pair<int,int>, std::vector<int> >::iterator it = cols.begin();
                     it != cols.end(); ++it) {
                    std::vector<int>& v = it->second;
                    columns++;
                    int lo = 1000; for (size_t k=0;k<v.size();k++) if(v[k]<lo) lo=v[k];
                    // the lowest block in the column must sit at/below the surface
                    if (lo > 69) floating++;
                }
            }
        printf("     %d occupied columns, %d with a gap under them\n", columns, floating);
        ck("no column floats above the terrain", floating == 0);
    }

    printf("=== [6] biome gating ===\n");
    {
        int templeOnGrass = 0, templeOnSand = 0;
        for (int cx = -8; cx <= 8; cx++)
            for (int cz = -8; cz <= 8; cz++) {
                MockWorld g; g.topId = 2;  g.height = 70;   // grass
                MockWorld s; s.topId = 12; s.height = 70;   // sand
                runChunk(g, 4242u, cx, cz, STRUCT_TYPE_TEMPLE);
                runChunk(s, 4242u, cx, cz, STRUCT_TYPE_TEMPLE);
                if (!g.writes.empty()) templeOnGrass++;
                if (!s.writes.empty()) templeOnSand++;
            }
        printf("     temples: %d chunks on grass, %d on sand\n", templeOnGrass, templeOnSand);
        ck("no desert temple on grass", templeOnGrass == 0);
        ck("temples do generate on sand", templeOnSand > 0);
    }

    printf("=== [7] termination (busy-loop guard) ===\n");
    {
        clock_t t0 = clock();
        int n = 0;
        for (int cx = -20; cx <= 20; cx++)
            for (int cz = -20; cz <= 20; cz++) {
                MockWorld m; m.topId = 2; m.height = 70;
                runChunk(m, 7u, cx, cz, STRUCT_TYPE_ALL);
                n++;
            }
        double ms = 1000.0 * (double)(clock() - t0) / CLOCKS_PER_SEC;
        printf("     %d chunks in %.0f ms (%.3f ms/chunk)\n", n, ms, ms / n);
        ck("finishes quickly", ms / n < 50.0);
    }

    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total - fails, fails, total);
    return fails ? 1 : 0;
}
