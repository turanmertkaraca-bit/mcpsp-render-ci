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

    const int cx0 = cellX * 6 + 3;
    const int cz0 = cellZ * 6 + 3;
    const int centreX = cx0 * CHUNK_SX;
    const int centreZ = cz0 * CHUNK_SZ;

    if (chunkX != centreX / CHUNK_SX - 1 && chunkX != centreX / CHUNK_SX) return;
    if (chunkZ != centreZ / CHUNK_SZ - 1 && chunkZ != centreZ / CHUNK_SZ) return;

    const int x0 = centreX - TEMPLE_HALF, z0 = centreZ - TEMPLE_HALF;
    int base = -1;
    if (s.exactHeight && s.exactSurfKind) {
        if (rng.nextInt(2) != 0) { g_structureSkipped++; return; }
        if (s.exactSurfKind(s.world.ctx, centreX, centreZ) != SURF_SANDY) { g_structureSkipped++; return; }
        int h = s.exactHeight(s.world.ctx, centreX, centreZ);
        if (h - 1 <= STRUCT_SEA_LEVEL) { g_structureSkipped++; return; }
        base = h;
    } else {
        if (rng.nextInt(3) != 0) { g_structureSkipped++; return; }
        if (!templeSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ)) { g_structureSkipped++; return; }
        for (int z = z0; z < z0 + TEMPLE_D; z++)
        for (int x = x0; x < x0 + TEMPLE_W; x++) {
            int y = surfaceAt(s, x, z);
            if (y < 0) continue;
            if (base < 0 || y < base) base = y;
        }
        if (base < 0) return;
        base += 1;
    }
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


// ---------------------------------------------------------------------------
// 1.7.10 Jungle Temple (ComponentScatteredFeaturePieces.JunglePyramid: 12x10x15).
// Uses cobblestone + deterministic mossy cobblestone walls, 3-tier pyramid
// step roof, basement stairs, redstone/TNT trap corridor, chiseled puzzle
// chamber, and 2 loot chests (STRUCT_LOOT_JUNGLE).
// ---------------------------------------------------------------------------
void structureJungleTemple(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ) {
    if (!s.exactHeight || !s.exactSurfKind) return;

    const int cellX = (chunkX >= 0 ? chunkX / 6 : -(((-chunkX) + 5) / 6));
    const int cellZ = (chunkZ >= 0 ? chunkZ / 6 : -(((-chunkZ) + 5) / 6));
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_JUNGLE, cellX, cellZ));

    const int cx0 = cellX * 6 + 3;
    const int cz0 = cellZ * 6 + 3;
    const int centreX = cx0 * CHUNK_SX;
    const int centreZ = cz0 * CHUNK_SZ;

    if (chunkX != centreX / CHUNK_SX - 1 && chunkX != centreX / CHUNK_SX) return;
    if (chunkZ != centreZ / CHUNK_SZ - 1 && chunkZ != centreZ / CHUNK_SZ) return;

    if (rng.nextInt(2) != 0) { g_structureSkipped++; return; }
    if (s.exactSurfKind(s.world.ctx, centreX, centreZ) != SURF_JUNGLE) { g_structureSkipped++; return; }
    int h = s.exactHeight(s.world.ctx, centreX, centreZ);
    if (h - 1 <= STRUCT_SEA_LEVEL) { g_structureSkipped++; return; }
    if (h - 5 < 2 || h + 11 >= CHUNK_SY) return;

    const int JUNGLE_W = 12, JUNGLE_D = 15;
    TempleComp t;
    t.s             = &s;
    t.minX          = centreX - JUNGLE_W / 2;
    t.minY          = h;
    t.minZ          = centreZ - JUNGLE_D / 2;
    t.maxX          = t.minX + JUNGLE_W - 1;
    t.maxZ          = t.minZ + JUNGLE_D - 1;
    t.coordBaseMode = rng.nextInt(4);

    auto wallMat = [&](int lx, int ly, int lz) -> unsigned char {
        unsigned int m = (unsigned int)(lx * 73856093 ^ ly * 19349663 ^ lz * 83492791) ^ worldSeed;
        return ((m % 5) < 2) ? BLOCK_MOSSY_COBBLE : BLOCK_COBBLESTONE;
    };

    // 1. Hollow base & foundation (-3..4) + 3-tier pyramid step roof (4..9)
    for (int y = -3; y <= 4; y++) {
        for (int z = 0; z < JUNGLE_D; z++) {
            for (int x = 0; x < JUNGLE_W; x++) {
                bool edge = (x == 0 || x == JUNGLE_W - 1 || z == 0 || z == JUNGLE_D - 1 || y == -3 || y == 0 || y == 4);
                if (y <= 0 && !edge) {
                    // basement hollow interior on y = -2..-1
                    t.place(BLOCK_AIR, 0, x, y, z);
                } else if (edge) {
                    t.place(wallMat(x, y, z), 0, x, y, z);
                } else {
                    t.place(BLOCK_AIR, 0, x, y, z);
                }
            }
        }
    }
    for (int z = 0; z < JUNGLE_D; z++)
        for (int x = 0; x < JUNGLE_W; x++)
            t.fillDown(BLOCK_COBBLESTONE, 0, x, -3, z);

    // 2. Stepped 3-tier upper shrine roof (y = 5..9)
    for (int step = 1; step <= 3; step++) {
        int x0 = step, x1 = JUNGLE_W - 1 - step;
        int z0 = step * 2, z1 = JUNGLE_D - 1 - step * 2;
        int y0 = 3 + step * 2 - 1;
        for (int yy = y0; yy <= y0 + 1; yy++) {
            for (int z = z0; z <= z1; z++) {
                for (int x = x0; x <= x1; x++) {
                    bool shell = (x == x0 || x == x1 || z == z0 || z == z1 || yy == y0 + 1);
                    t.place(shell ? wallMat(x, yy, z) : BLOCK_AIR, 0, x, yy, z);
                }
            }
        }
    }
    // Chiseled stone brick crest & corner pillars
    for (int y = 1; y <= 3; y++) {
        t.place(BLOCK_STONE_BRICKS, 3, 2, y, 0);
        t.place(BLOCK_STONE_BRICKS, 3, JUNGLE_W - 3, y, 0);
        t.place(BLOCK_STONE_BRICKS, 3, 2, y, JUNGLE_D - 1);
        t.place(BLOCK_STONE_BRICKS, 3, JUNGLE_W - 3, y, JUNGLE_D - 1);
    }
    // Front & rear doorways (x = 5..6, y = 1..3)
    for (int y = 1; y <= 3; y++) {
        t.place(BLOCK_AIR, 0, 5, y, 0);
        t.place(BLOCK_AIR, 0, 6, y, 0);
        t.place(BLOCK_AIR, 0, 5, y, JUNGLE_D - 1);
        t.place(BLOCK_AIR, 0, 6, y, JUNGLE_D - 1);
    }

    // 3. Stairs connecting ground floor (z = 2..5) down into basement (y = -2..0)
    const unsigned char stS = t.rotStair(2);
    const unsigned char stN = t.rotStair(3);
    for (int d = 0; d < 3; d++) {
        t.place(BLOCK_AIR, 0, 8, 0, 3 + d);
        t.place(BLOCK_AIR, 0, 9, 0, 3 + d);
        t.place(BLOCK_STAIRS_COBBLESTONE, stN, 8, -d, 3 + d);
        t.place(BLOCK_STAIRS_COBBLESTONE, stN, 9, -d, 3 + d);
    }
    // Stairs up to upper altar (y = 1..4)
    for (int u = 1; u <= 4; u++) {
        t.place(BLOCK_STAIRS_COBBLESTONE, stS, 2, u, 3 + u);
        if (u == 4) {
            t.place(BLOCK_AIR, 0, 2, 4, 3 + u);
            t.place(BLOCK_AIR, 0, 2, 5, 3 + u);
        }
    }

    // 4. Basement puzzle chamber & trap corridor
    t.fill(4, -2, 8, 4, -1, 12, BLOCK_STONE_BRICKS, 3, BLOCK_STONE_BRICKS, 3);
    t.place(BLOCK_TORCH, 0, 5, -1, 9);
    t.place(BLOCK_TORCH, 0, 7, -1, 5);
    t.place(BLOCK_COBWEB, 0, 5, -1, 11);
    t.place(BLOCK_TNT, 0, 5, -3, 11);
    t.place(BLOCK_ORE_REDSTONE, 0, 4, -2, 10);

    // 5. Hidden chest + main hallway chest (STRUCT_LOOT_JUNGLE)
    {
        const int c1x = t.worldX(2, 11), c1y = t.worldY(-2), c1z = t.worldZ(2, 11);
        t.place(BLOCK_AIR, 0, 2, -1, 11);
        structurePut(&s, c1x, c1y, c1z, BLOCK_CHEST, t.inwardFacing(2, 11, 5, 11));
        structureLootAt(&s, c1x, c1y, c1z, STRUCT_LOOT_JUNGLE, worldSeed);

        const int c2x = t.worldX(9, 11), c2y = t.worldY(-2), c2z = t.worldZ(9, 11);
        t.place(BLOCK_AIR, 0, 9, -1, 11);
        structurePut(&s, c2x, c2y, c2z, BLOCK_CHEST, t.inwardFacing(9, 11, 6, 11));
        structureLootAt(&s, c2x, c2y, c2z, STRUCT_LOOT_JUNGLE, worldSeed);
    }
}

// ---------------------------------------------------------------------------
// 1.7.10 Witch Hut (ComponentScatteredFeaturePieces.SwampHut: 7x5x9).
// Elevated spruce-plank hut on 4 spruce-log corner stilts over swamp ground/water,
// fence-framed open windows, porch, crafting table, and red mushroom.
// ---------------------------------------------------------------------------
void structureWitchHut(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ) {
    if (!s.exactHeight || !s.exactSurfKind) return;

    const int cellX = (chunkX >= 0 ? chunkX / 6 : -(((-chunkX) + 5) / 6));
    const int cellZ = (chunkZ >= 0 ? chunkZ / 6 : -(((-chunkZ) + 5) / 6));
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_WITCH_HUT, cellX, cellZ));

    const int cx0 = cellX * 6 + 3;
    const int cz0 = cellZ * 6 + 3;
    const int centreX = cx0 * CHUNK_SX;
    const int centreZ = cz0 * CHUNK_SZ;

    if (chunkX != centreX / CHUNK_SX - 1 && chunkX != centreX / CHUNK_SX) return;
    if (chunkZ != centreZ / CHUNK_SZ - 1 && chunkZ != centreZ / CHUNK_SZ) return;

    if (rng.nextInt(2) != 0) { g_structureSkipped++; return; }
    if (s.exactSurfKind(s.world.ctx, centreX, centreZ) != SURF_SWAMP) { g_structureSkipped++; return; }
    int h = s.exactHeight(s.world.ctx, centreX, centreZ);
    if (h < STRUCT_SEA_LEVEL - 2) { g_structureSkipped++; return; }
    const int base = (h > STRUCT_SEA_LEVEL + 1) ? h + 1 : STRUCT_SEA_LEVEL + 2;
    if (base + 6 >= CHUNK_SY) return;

    const int HUT_W = 7, HUT_D = 9;
    const unsigned char LOG_SPRUCE = 1;
    const unsigned char PLANK_SPRUCE = 1;
    TempleComp t;
    t.s             = &s;
    t.minX          = centreX - HUT_W / 2;
    t.minY          = base;
    t.minZ          = centreZ - HUT_D / 2;
    t.maxX          = t.minX + HUT_W - 1;
    t.maxZ          = t.minZ + HUT_D - 1;
    t.coordBaseMode = rng.nextInt(4);

    // 1. Floor (y = 0) & porch (z = 0..1)
    t.fill(1, 0, 2, 5, 0, 7, BLOCK_PLANKS, PLANK_SPRUCE, BLOCK_PLANKS, PLANK_SPRUCE);
    t.fill(1, 0, 0, 5, 0, 1, BLOCK_PLANKS, PLANK_SPRUCE, BLOCK_PLANKS, PLANK_SPRUCE);
    t.fill(1, 1, 2, 5, 3, 7, BLOCK_AIR, 0, BLOCK_AIR, 0);

    // 2. Walls (y = 1..3, x = 1..5, z = 2..7)
    for (int y = 1; y <= 3; y++) {
        for (int z = 2; z <= 7; z++) {
            t.place(BLOCK_PLANKS, PLANK_SPRUCE, 1, y, z);
            t.place(BLOCK_PLANKS, PLANK_SPRUCE, 5, y, z);
        }
        for (int x = 2; x <= 4; x++) {
            t.place(BLOCK_PLANKS, PLANK_SPRUCE, x, y, 2);
            t.place(BLOCK_PLANKS, PLANK_SPRUCE, x, y, 7);
        }
    }
    // Spruce log roof overhang & ceiling (y = 4)
    t.fill(0, 4, 1, 6, 4, 8, BLOCK_LOG, LOG_SPRUCE, BLOCK_PLANKS, PLANK_SPRUCE);

    // 3. 4 corner spruce-log stilts reaching ground
    static const int STILT_X[4] = { 1, 5, 1, 5 };
    static const int STILT_Z[4] = { 2, 2, 7, 7 };
    for (int i = 0; i < 4; i++) {
        for (int y = 0; y <= 3; y++) t.place(BLOCK_LOG, LOG_SPRUCE, STILT_X[i], y, STILT_Z[i]);
        t.fillDown(BLOCK_LOG, LOG_SPRUCE, STILT_X[i], 0, STILT_Z[i]);
    }

    // 4. Doorway (x = 2, z = 2), porch fence & open windows
    t.place(BLOCK_AIR, 0, 2, 1, 2);
    t.place(BLOCK_AIR, 0, 2, 2, 2);
    t.place(BLOCK_FENCE, 0, 1, 1, 0);
    t.place(BLOCK_FENCE, 0, 5, 1, 0);
    t.place(BLOCK_FENCE, 0, 1, 2, 4);
    t.place(BLOCK_FENCE, 0, 5, 2, 4);
    t.place(BLOCK_AIR, 0, 3, 2, 7);

    // 5. Interior crafting table & flower pot substitute (spruce plank + red mushroom)
    t.place(BLOCK_CRAFTING_TABLE, 0, 4, 1, 6);
    t.place(BLOCK_PLANKS, PLANK_SPRUCE, 2, 1, 6);
    t.place(BLOCK_MUSHROOM_RED, 0, 2, 2, 6);
}
