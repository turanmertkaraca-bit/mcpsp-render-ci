#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Desert Temple — direct 1:1 port of Minecraft Java 1.7.10
// ComponentScatteredFeaturePieces.DesertPyramid (aub.class).
//
// Dimensions: 21 x 15 x 21 (local x = 0..20, z = 0..20, y = -14..10).
// Supports all 4 orientations (coordBaseMode 0..3) and straddles the 4 chunks
// around (centreX, centreZ) while preserving structurePut() chunk clipping
// and structureFoundation() grounding invariants.
// ---------------------------------------------------------------------------

namespace {

const int TEMPLE_W     = 21;
const int TEMPLE_D     = 21;
const int TEMPLE_HALF  = 10;

inline int clampX(const StructureSink& s, int x) {
    return x < s.ox ? s.ox : (x > s.ox + CHUNK_SX - 1 ? s.ox + CHUNK_SX - 1 : x);
}

inline int clampZ(const StructureSink& s, int z) {
    return z < s.oz ? s.oz : (z > s.oz + CHUNK_SZ - 1 ? s.oz + CHUNK_SZ - 1 : z);
}

int surfaceAt(const StructureSink& s, int x, int z) {
    int h = structureHeight(s, clampX(s, x), clampZ(s, z));
    return (h <= 0) ? -1 : h - 1;
}

bool templeSiteOk(const StructureSink& s, int x0, int z0, int w, int d) {
    return structureSiteOk(s, x0, z0, w, d, SURF_SANDY, 4);
}

struct TempleComp {
    StructureSink* s;
    int minX, minY, minZ;
    int maxX, maxZ;
    int coordBaseMode;

    int worldX(int lx, int lz) const {
        switch (coordBaseMode) {
            case 0:  return minX + lx;
            case 1:  return maxX - lz;
            case 2:  return minX + lx;
            default: return minX + lz;
        }
    }

    int worldZ(int lx, int lz) const {
        switch (coordBaseMode) {
            case 0:  return minZ + lz;
            case 1:  return minZ + lx;
            case 2:  return maxZ - lz;
            default: return minZ + lx;
        }
    }

    int worldY(int ly) const {
        return minY + ly;
    }

    unsigned char rotStair(unsigned char meta) const {
        if (coordBaseMode == 0) {
            if (meta == 2) return 3;
            if (meta == 3) return 2;
        } else if (coordBaseMode == 1) {
            if (meta == 0) return 2;
            if (meta == 1) return 3;
            if (meta == 2) return 0;
            if (meta == 3) return 1;
        } else if (coordBaseMode == 3) {
            if (meta == 0) return 2;
            if (meta == 1) return 3;
            if (meta == 2) return 1;
            if (meta == 3) return 0;
        }
        return meta;
    }

    void place(unsigned char id, unsigned char data, int lx, int ly, int lz) const {
        structurePut(s, worldX(lx, lz), worldY(ly), worldZ(lx, lz), id, data);
    }

    void fill(int x0, int y0, int z0, int x1, int y1, int z1,
              unsigned char edgeId, unsigned char edgeData,
              unsigned char fillId, unsigned char fillData) const {
        for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++) {
            bool edge = (x == x0 || x == x1 || y == y0 || y == y1 || z == z0 || z == z1);
            place(edge ? edgeId : fillId, edge ? edgeData : fillData, x, y, z);
        }
    }

    void fillDown(unsigned char id, unsigned char data, int lx, int ly, int lz) const {
        const int wx = worldX(lx, lz);
        const int wz = worldZ(lx, lz);
        const int wy = worldY(ly);
        structureFoundation(s, wx, wz, wy + 1, id, data);
    }

    unsigned char inwardFacing(int lx, int lz, int targetLx, int targetLz) const {
        int dx = worldX(targetLx, targetLz) - worldX(lx, lz);
        int dz = worldZ(targetLx, targetLz) - worldZ(lx, lz);
        if (dx > 0) return 5;
        if (dx < 0) return 4;
        if (dz > 0) return 3;
        return 2;
    }
};

} // namespace

void structureDesertTemple(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ) {
    // One candidate per 6x6 chunks, centred on the middle corner.
    const int cellX = (chunkX >= 0 ? chunkX / 6 : -(((-chunkX) + 5) / 6));
    const int cellZ = (chunkZ >= 0 ? chunkZ / 6 : -(((-chunkZ) + 5) / 6));
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_TEMPLE, cellX, cellZ));
    if (rng.nextInt(3) != 0) { g_structureSkipped++; return; }

    const int cx0 = cellX * 6 + 3;
    const int cz0 = cellZ * 6 + 3;
    const int centreX = cx0 * CHUNK_SX;
    const int centreZ = cz0 * CHUNK_SZ;

    if (chunkX != centreX / CHUNK_SX - 1 && chunkX != centreX / CHUNK_SX) return;
    if (chunkZ != centreZ / CHUNK_SZ - 1 && chunkZ != centreZ / CHUNK_SZ) return;

    const int x0 = centreX - TEMPLE_HALF, z0 = centreZ - TEMPLE_HALF;
    if (!templeSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ)) { g_structureSkipped++; return; }

    int base = -1;
    for (int z = z0; z < z0 + TEMPLE_D; z++)
    for (int x = x0; x < x0 + TEMPLE_W; x++) {
        int y = surfaceAt(s, x, z);
        if (y < 0) continue;
        if (base < 0 || y < base) base = y;
    }
    if (base < 0) return;
    base += 1;
    if (base - 14 < 2 || base + 11 >= CHUNK_SY) return;

    TempleComp t;
    t.s             = &s;
    t.minX          = x0;
    t.minY          = base;
    t.minZ          = z0;
    t.maxX          = x0 + TEMPLE_W - 1;
    t.maxZ          = z0 + TEMPLE_D - 1;
    t.coordBaseMode = rng.nextInt(4);

    const int a = TEMPLE_W;
    const int c = TEMPLE_D;

    // 1. Substructure (-4..0) and stepped sandstone pyramid (1..9)
    t.fill(0, -4, 0, a - 1, 0, c - 1, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    for (int step = 1; step <= 9; step++) {
        t.fill(step, step, step, a - 1 - step, step, c - 1 - step,
               BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
        t.fill(step + 1, step, step + 1, a - 2 - step, step, c - 2 - step,
               BLOCK_AIR, 0, BLOCK_AIR, 0);
    }

    // Foundation fill down from y = -5 across the 21x21 base
    for (int lx = 0; lx < a; lx++)
    for (int lz = 0; lz < c; lz++) {
        t.fillDown(BLOCK_SANDSTONE, SS_DEFAULT, lx, -5, lz);
    }

    const unsigned char stN = t.rotStair(3);
    const unsigned char stS = t.rotStair(2);
    const unsigned char stW = t.rotStair(0);
    const unsigned char stE = t.rotStair(1);
    const unsigned char WOOL_ORANGE = 1;
    const unsigned char WOOL_BLUE   = 11;

    // 2. Twin 5x10x5 front towers (0..4 and a-5..a-1, z=0..4)
    t.fill(0, 0, 0, 4, 9, 4, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_AIR, 0);
    t.fill(1, 10, 1, 3, 10, 3, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.place(BLOCK_STAIRS_SANDSTONE, stN, 2, 10, 0);
    t.place(BLOCK_STAIRS_SANDSTONE, stS, 2, 10, 4);
    t.place(BLOCK_STAIRS_SANDSTONE, stW, 0, 10, 2);
    t.place(BLOCK_STAIRS_SANDSTONE, stE, 4, 10, 2);

    t.fill(a - 5, 0, 0, a - 1, 9, 4, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_AIR, 0);
    t.fill(a - 4, 10, 1, a - 2, 10, 3, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.place(BLOCK_STAIRS_SANDSTONE, stN, a - 3, 10, 0);
    t.place(BLOCK_STAIRS_SANDSTONE, stS, a - 3, 10, 4);
    t.place(BLOCK_STAIRS_SANDSTONE, stW, a - 5, 10, 2);
    t.place(BLOCK_STAIRS_SANDSTONE, stE, a - 1, 10, 2);

    // 3. Central entrance portal + inner smooth sandstone arch (z = 0..4)
    t.fill(8, 0, 0, 12, 4, 4, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_AIR, 0);
    t.fill(9, 1, 0, 11, 3, 4, BLOCK_AIR, 0, BLOCK_AIR, 0);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 9, 1, 1);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 9, 2, 1);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 9, 3, 1);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 10, 3, 1);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 11, 3, 1);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 11, 2, 1);
    t.place(BLOCK_SANDSTONE, SS_SMOOTH, 11, 1, 1);

    // Side corridors connecting towers to entrance
    t.fill(4, 1, 1, 8, 3, 3, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_AIR, 0);
    t.fill(4, 1, 2, 8, 2, 2, BLOCK_AIR, 0, BLOCK_AIR, 0);
    t.fill(12, 1, 1, 16, 3, 3, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_AIR, 0);
    t.fill(12, 1, 2, 16, 2, 2, BLOCK_AIR, 0, BLOCK_AIR, 0);

    // 4. Upper balcony (y=4) with 3x3 hole + 4 smooth sandstone pillars
    t.fill(5, 4, 5, a - 6, 4, c - 6, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(9, 4, 9, 11, 4, 11, BLOCK_AIR, 0, BLOCK_AIR, 0);
    t.fill(8, 1, 8, 8, 3, 8, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);
    t.fill(12, 1, 8, 12, 3, 8, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);
    t.fill(8, 1, 12, 8, 3, 12, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);
    t.fill(12, 1, 12, 12, 3, 12, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);

    // 5. Side gallery blocks & upper wing doorways
    t.fill(1, 1, 5, 4, 4, 11, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(a - 5, 1, 5, a - 2, 4, 11, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(6, 7, 9, 6, 7, 11, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(a - 7, 7, 9, a - 7, 7, 11, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(5, 5, 9, 5, 7, 11, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);
    t.fill(a - 6, 5, 9, a - 6, 7, 11, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);
    t.place(BLOCK_AIR, 0, 5, 5, 10);
    t.place(BLOCK_AIR, 0, 5, 6, 10);
    t.place(BLOCK_AIR, 0, 6, 6, 10);
    t.place(BLOCK_AIR, 0, a - 6, 5, 10);
    t.place(BLOCK_AIR, 0, a - 6, 6, 10);
    t.place(BLOCK_AIR, 0, a - 7, 6, 10);

    // 6. Tower rear exits & interior stairways
    t.fill(2, 4, 4, 2, 6, 4, BLOCK_AIR, 0, BLOCK_AIR, 0);
    t.fill(a - 3, 4, 4, a - 3, 6, 4, BLOCK_AIR, 0, BLOCK_AIR, 0);
    t.place(BLOCK_STAIRS_SANDSTONE, stN, 2, 4, 5);
    t.place(BLOCK_STAIRS_SANDSTONE, stN, 2, 3, 4);
    t.place(BLOCK_STAIRS_SANDSTONE, stN, a - 3, 4, 5);
    t.place(BLOCK_STAIRS_SANDSTONE, stN, a - 3, 3, 4);

    t.fill(1, 1, 3, 2, 2, 3, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(a - 3, 1, 3, a - 2, 2, 3, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.place(BLOCK_STAIRS_SANDSTONE, 0, 1, 1, 2);
    t.place(BLOCK_STAIRS_SANDSTONE, 0, a - 2, 1, 2);
    t.place(BLOCK_SLAB, DSLAB_SAND, 1, 2, 2);
    t.place(BLOCK_SLAB, DSLAB_SAND, a - 2, 2, 2);
    t.place(BLOCK_STAIRS_SANDSTONE, stE, 2, 1, 2);
    t.place(BLOCK_STAIRS_SANDSTONE, stW, a - 3, 1, 2);

    // 7. Side colonnades (z = 5..17)
    t.fill(4, 3, 5, 4, 3, 18, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(a - 5, 3, 5, a - 5, 3, 17, BLOCK_SANDSTONE, SS_DEFAULT, BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(3, 1, 5, 4, 2, 16, BLOCK_AIR, 0, BLOCK_AIR, 0);
    t.fill(a - 6, 1, 5, a - 5, 2, 16, BLOCK_AIR, 0, BLOCK_AIR, 0);
    for (int z = 5; z <= 17; z += 2) {
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   4, 1, z);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, 4, 2, z);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   a - 5, 1, z);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, a - 5, 2, z);
    }

    // 8. Central wool star pattern at y = 0
    t.place(BLOCK_WOOL, WOOL_ORANGE, 10, 0, 7);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 10, 0, 8);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 9,  0, 9);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 11, 0, 9);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 8,  0, 10);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 12, 0, 10);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 7,  0, 10);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 13, 0, 10);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 9,  0, 11);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 11, 0, 11);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 10, 0, 12);
    t.place(BLOCK_WOOL, WOOL_ORANGE, 10, 0, 13);
    t.place(BLOCK_WOOL, WOOL_BLUE,   10, 0, 10);

    // 9. Tower side murals (x = 0 and x = a - 1, z = 1..3, y = 2..8)
    for (int x = 0; x <= a - 1; x += a - 1) {
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 2, 1);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 2, 2);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 2, 3);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 3, 1);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 3, 2);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 3, 3);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 4, 1);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, x, 4, 2);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 4, 3);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 5, 1);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 5, 2);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 5, 3);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 6, 1);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, x, 6, 2);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 6, 3);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 7, 1);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 7, 2);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x, 7, 3);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 8, 1);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 8, 2);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x, 8, 3);
    }

    // 10. Tower front murals (x = 2 and x = a - 3, z = 0, y = 2..8)
    for (int x = 2; x <= a - 3; x += (a - 3) - 2) {
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x - 1, 2, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x,     2, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x + 1, 2, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x - 1, 3, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x,     3, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x + 1, 3, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x - 1, 4, 0);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, x,     4, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x + 1, 4, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x - 1, 5, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x,     5, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x + 1, 5, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x - 1, 6, 0);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, x,     6, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x + 1, 6, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x - 1, 7, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x,     7, 0);
        t.place(BLOCK_WOOL,      WOOL_ORANGE, x + 1, 7, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x - 1, 8, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x,     8, 0);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   x + 1, 8, 0);
    }

    // 11. Central front facade crest (8..12, 4..6, 0)
    t.fill(8, 4, 0, 12, 6, 0, BLOCK_SANDSTONE, SS_SMOOTH, BLOCK_SANDSTONE, SS_SMOOTH);
    t.place(BLOCK_AIR, 0, 8, 6, 0);
    t.place(BLOCK_AIR, 0, 12, 6, 0);
    t.place(BLOCK_WOOL,      WOOL_ORANGE, 9,  5, 0);
    t.place(BLOCK_SANDSTONE, SS_CHISELED, 10, 5, 0);
    t.place(BLOCK_WOOL,      WOOL_ORANGE, 11, 5, 0);

    // 12. Subterranean treasure chamber (-14..-1), TNT trap & 4 loot chests
    t.fill(8, -14, 8, 12, -11, 12, BLOCK_SANDSTONE, SS_SMOOTH,   BLOCK_SANDSTONE, SS_SMOOTH);
    t.fill(8, -10, 8, 12, -10, 12, BLOCK_SANDSTONE, SS_CHISELED, BLOCK_SANDSTONE, SS_CHISELED);
    t.fill(8,  -9, 8, 12,  -9, 12, BLOCK_SANDSTONE, SS_SMOOTH,   BLOCK_SANDSTONE, SS_SMOOTH);
    t.fill(8,  -8, 8, 12,  -1, 12, BLOCK_SANDSTONE, SS_DEFAULT,  BLOCK_SANDSTONE, SS_DEFAULT);
    t.fill(9, -11, 9, 11,  -1, 11, BLOCK_AIR, 0, BLOCK_AIR, 0);

    // Center trigger slab (stands in for stone pressure plate) & 3x3 TNT trap
    t.place(BLOCK_SLAB, DSLAB_STONE, 10, -11, 10);
    t.fill(9, -13, 9, 11, -13, 11, BLOCK_TNT, 0, BLOCK_TNT, 0);

    // Cardinal chest alcoves (2-high air + smooth/chiseled backing)
    static const int ADX[4] = {  0, -1,  0,  1 };
    static const int ADZ[4] = {  1,  0, -1,  0 };
    for (int k = 0; k < 4; k++) {
        const int cx = 10 + ADX[k] * 2;
        const int cz = 10 + ADZ[k] * 2;
        const int bx = 10 + ADX[k] * 3;
        const int bz = 10 + ADZ[k] * 3;
        t.place(BLOCK_AIR, 0, cx, -11, cz);
        t.place(BLOCK_AIR, 0, cx, -10, cz);
        t.place(BLOCK_SANDSTONE, SS_CHISELED, bx, -10, bz);
        t.place(BLOCK_SANDSTONE, SS_SMOOTH,   bx, -11, bz);

        const int wx = t.worldX(cx, cz);
        const int wy = t.worldY(-11);
        const int wz = t.worldZ(cx, cz);
        structurePut(&s, wx, wy, wz, BLOCK_CHEST, t.inwardFacing(cx, cz, 10, 10));
        structureLootAt(&s, wx, wy, wz, STRUCT_LOOT_TEMPLE, worldSeed);
    }
}
