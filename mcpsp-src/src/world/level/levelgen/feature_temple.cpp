#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Desert temple — Minecraft Java 1.7.10 layout (21x21 sandstone pyramid).
//
// Matches ComponentScatteredFeaturePieces.DesertPyramid (1.7.10):
//   - 21x21 stepped sandstone pyramid (dy = 0..9, 1x1 skylight apex)
//   - Twin 5x5x10 front towers with crenellated sandstone caps and exact
//     Orange Wool + Chiseled/Smooth Sandstone ankh murals
//   - Central 3x3 portal with Smooth/Chiseled Sandstone frame + Orange Wool
//   - Interior cross hall, 4 Smooth Sandstone pillars, upper balcony (dy = 4),
//     and Blue/Orange Wool star pattern on the centre floor
//   - Buried 3x3 sandstone shaft & treasure chamber beneath the blue wool:
//     4 BLOCK_CHESTs (STRUCT_LOOT_TEMPLE) in the cardinal alcoves, 3x3
//     BLOCK_TNT trap beneath the floor, and stone slab trigger pad.
//
// Still straddles the 4 chunks around (centreX, centreZ) and respects
// structurePut() chunk clipping + structureFoundation() grounding rules.
// ---------------------------------------------------------------------------

namespace {

const int TEMPLE_HALF  = 10;        // half-extent of the 21x21 base
const int TEMPLE_STEPS = 9;         // dy = 0..9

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

void putBox(StructureSink* s, int x0, int y0, int z0, int x1, int y1, int z1,
            unsigned char id, unsigned char data = 0) {
    for (int y = y0; y <= y1; y++)
    for (int z = z0; z <= z1; z++)
    for (int x = x0; x <= x1; x++)
        structurePut(s, x, y, z, id, data);
}

void buildTower(StructureSink* s, int tx0, int base, int tz0) {
    // 5x5 tower footprint (tx0..tx0+4, tz0..tz0+4), base..base+9.
    // Outer shell sandstone, hollow 3x3 inside.
    for (int dy = 0; dy <= 9; dy++) {
        for (int lz = 0; lz < 5; lz++)
        for (int lx = 0; lx < 5; lx++) {
            const bool wall = (lx == 0 || lx == 4 || lz == 0 || lz == 4);
            if (dy == 0 || wall)
                structurePut(s, tx0 + lx, base + dy, tz0 + lz, BLOCK_SANDSTONE, SS_DEFAULT);
            else
                structurePut(s, tx0 + lx, base + dy, tz0 + lz, BLOCK_AIR, 0);
        }
    }

    // Tower roof (dy = 10): 3x3 sandstone cap + crenellated stairs & corner blocks.
    putBox(s, tx0 + 1, base + 10, tz0 + 1, tx0 + 3, base + 10, tz0 + 3, BLOCK_SANDSTONE, SS_DEFAULT);
    structurePut(s, tx0 + 0, base + 10, tz0 + 0, BLOCK_SANDSTONE, SS_DEFAULT);
    structurePut(s, tx0 + 4, base + 10, tz0 + 0, BLOCK_SANDSTONE, SS_DEFAULT);
    structurePut(s, tx0 + 0, base + 10, tz0 + 4, BLOCK_SANDSTONE, SS_DEFAULT);
    structurePut(s, tx0 + 4, base + 10, tz0 + 4, BLOCK_SANDSTONE, SS_DEFAULT);
    structurePut(s, tx0 + 2, base + 10, tz0 + 0, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_SOUTH);
    structurePut(s, tx0 + 2, base + 10, tz0 + 4, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_NORTH);
    structurePut(s, tx0 + 0, base + 10, tz0 + 2, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_EAST);
    structurePut(s, tx0 + 4, base + 10, tz0 + 2, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_WEST);

    // Exact 1.7.10 front facade mural (tz0, lx = 1..3, dy = 2..8):
    // Orange wool (1) ankh with Chiseled Sandstone (1) center & Smooth Sandstone (2) frame.
    const unsigned char WOOL_ORANGE = 1;
    const int fz = tz0;
    structurePut(s, tx0 + 1, base + 2, fz, BLOCK_SANDSTONE, SS_SMOOTH);
    structurePut(s, tx0 + 2, base + 2, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 3, base + 2, fz, BLOCK_SANDSTONE, SS_SMOOTH);

    structurePut(s, tx0 + 1, base + 3, fz, BLOCK_SANDSTONE, SS_SMOOTH);
    structurePut(s, tx0 + 2, base + 3, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 3, base + 3, fz, BLOCK_SANDSTONE, SS_SMOOTH);

    structurePut(s, tx0 + 1, base + 4, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 2, base + 4, fz, BLOCK_SANDSTONE, SS_CHISELED);
    structurePut(s, tx0 + 3, base + 4, fz, BLOCK_WOOL,      WOOL_ORANGE);

    structurePut(s, tx0 + 1, base + 5, fz, BLOCK_SANDSTONE, SS_SMOOTH);
    structurePut(s, tx0 + 2, base + 5, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 3, base + 5, fz, BLOCK_SANDSTONE, SS_SMOOTH);

    structurePut(s, tx0 + 1, base + 6, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 2, base + 6, fz, BLOCK_SANDSTONE, SS_CHISELED);
    structurePut(s, tx0 + 3, base + 6, fz, BLOCK_WOOL,      WOOL_ORANGE);

    structurePut(s, tx0 + 1, base + 7, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 2, base + 7, fz, BLOCK_WOOL,      WOOL_ORANGE);
    structurePut(s, tx0 + 3, base + 7, fz, BLOCK_WOOL,      WOOL_ORANGE);

    structurePut(s, tx0 + 1, base + 8, fz, BLOCK_SANDSTONE, SS_SMOOTH);
    structurePut(s, tx0 + 2, base + 8, fz, BLOCK_SANDSTONE, SS_SMOOTH);
    structurePut(s, tx0 + 3, base + 8, fz, BLOCK_SANDSTONE, SS_SMOOTH);

    // Rear tower passage into the pyramid (tz0 + 4, lx = 2, dy = 1..3 & upper exit dy = 5..6)
    putBox(s, tx0 + 2, base + 1, tz0 + 4, tx0 + 2, base + 3, tz0 + 4, BLOCK_AIR, 0);
    putBox(s, tx0 + 2, base + 5, tz0 + 4, tx0 + 2, base + 6, tz0 + 4, BLOCK_AIR, 0);
    // Floor at dy = 5 inside tower so player can step out onto the upper terrace
    putBox(s, tx0 + 1, base + 4, tz0 + 1, tx0 + 3, base + 4, tz0 + 3, BLOCK_SANDSTONE, SS_DEFAULT);
    // Staircase from ground (dy=1) up to dy=4 floor inside the tower
    structurePut(s, tx0 + 1, base + 1, tz0 + 1, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_EAST);
    structurePut(s, tx0 + 2, base + 2, tz0 + 1, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_EAST);
    structurePut(s, tx0 + 3, base + 3, tz0 + 1, BLOCK_STAIRS_SANDSTONE, STAIR_DIR_SOUTH);
    structurePut(s, tx0 + 3, base + 4, tz0 + 2, BLOCK_AIR, 0);
    structurePut(s, tx0 + 3, base + 4, tz0 + 1, BLOCK_AIR, 0);
    structurePut(s, tx0 + 2, base + 4, tz0 + 1, BLOCK_AIR, 0);
}

} // namespace

void structureDesertTemple(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ) {
    // One candidate per 6x6 chunks, centered on the middle corner.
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
    const int w = TEMPLE_HALF * 2 + 1, d = TEMPLE_HALF * 2 + 1;

    if (!templeSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ)) { g_structureSkipped++; return; }

    int base = -1;
    for (int z = z0; z < z0 + d; z++)
    for (int x = x0; x < x0 + w; x++) {
        int y = surfaceAt(s, x, z);
        if (y < 0) continue;
        if (base < 0 || y < base) base = y;
    }
    if (base < 0) return;
    base += 1;

    const int chamberFloor = base - 11;         // 1.7.10 pit depth (y = -11 below base)
    if (chamberFloor < 5) return;

    // --- 1. Foundation & base slab (-4..0 relative to base) ----------------
    for (int dz = -TEMPLE_HALF; dz <= TEMPLE_HALF; dz++)
    for (int dx = -TEMPLE_HALF; dx <= TEMPLE_HALF; dx++) {
        const int x = centreX + dx, z = centreZ + dz;
        structureFoundation(&s, x, z, base, BLOCK_SANDSTONE);
        for (int dy = -3; dy <= 0; dy++)
            structurePut(&s, x, base + dy, z, BLOCK_SANDSTONE, SS_DEFAULT);
    }

    // --- 2. Stepped 21x21 sandstone pyramid (dy = 1..9) ---------------------
    for (int step = 1; step <= TEMPLE_STEPS; step++) {
        const int half = TEMPLE_HALF - step;
        const int y = base + step;
        for (int dz = -half; dz <= half; dz++)
        for (int dx = -half; dx <= half; dx++) {
            const int x = centreX + dx, z = centreZ + dz;
            const bool edge = (dx == -half || dx == half || dz == -half || dz == half);
            if (step == TEMPLE_STEPS && dx == 0 && dz == 0) {
                structurePut(&s, x, y, z, BLOCK_AIR, 0);   // 1x1 apex skylight
            } else if (edge) {
                structurePut(&s, x, y, z, BLOCK_SANDSTONE, SS_DEFAULT);
            } else {
                structurePut(&s, x, y, z, BLOCK_AIR, 0);
            }
        }
    }

    // --- 3. Upper inner balcony & 4 smooth sandstone pillars ----------------
    // At dy = 4: floor over dx,dz in -5..5 with 3x3 central opening (-1..1)
    for (int dz = -5; dz <= 5; dz++)
    for (int dx = -5; dx <= 5; dx++) {
        if (dx >= -1 && dx <= 1 && dz >= -1 && dz <= 1) continue;
        structurePut(&s, centreX + dx, base + 4, centreZ + dz, BLOCK_SANDSTONE, SS_DEFAULT);
    }
    // 4 smooth sandstone pillars at (+/-2, dy=1..3, +/-2)
    static const int PX[4] = { -2, 2, -2, 2 };
    static const int PZ[4] = { -2, -2, 2, 2 };
    for (int i = 0; i < 4; i++) {
        for (int dy = 1; dy <= 3; dy++)
            structurePut(&s, centreX + PX[i], base + dy, centreZ + PZ[i], BLOCK_SANDSTONE, SS_SMOOTH);
    }

    // --- 4. Twin 5x5x10 front towers (-Z side, dz = -10..-6) ----------------
    buildTower(&s, centreX - 10, base, centreZ - 10);
    buildTower(&s, centreX + 6,  base, centreZ - 10);

    // Side doorways from each tower inward toward the front courtyard
    putBox(&s, centreX - 6, base + 1, centreZ - 8, centreX - 6, base + 2, centreZ - 8, BLOCK_AIR, 0);
    putBox(&s, centreX + 6, base + 1, centreZ - 8, centreX + 6, base + 2, centreZ - 8, BLOCK_AIR, 0);

    // --- 5. Central 3x3 front portal & facade (dx = -2..2, dz = -10..-6) ----
    putBox(&s, centreX - 2, base + 0, centreZ - 10, centreX + 2, base + 4, centreZ - 6, BLOCK_SANDSTONE, SS_DEFAULT);
    putBox(&s, centreX - 1, base + 1, centreZ - 10, centreX + 1, base + 3, centreZ - 6, BLOCK_AIR, 0);
    // Arch frame & crest on dz = -10
    for (int dy = 1; dy <= 5; dy++) {
        structurePut(&s, centreX - 2, base + dy, centreZ - 10, BLOCK_SANDSTONE, SS_SMOOTH);
        structurePut(&s, centreX + 2, base + dy, centreZ - 10, BLOCK_SANDSTONE, SS_SMOOTH);
    }
    putBox(&s, centreX - 1, base + 4, centreZ - 10, centreX + 1, base + 4, centreZ - 10, BLOCK_SANDSTONE, SS_SMOOTH);
    structurePut(&s, centreX - 1, base + 5, centreZ - 10, BLOCK_WOOL,      1);           // Orange
    structurePut(&s, centreX + 0, base + 5, centreZ - 10, BLOCK_SANDSTONE, SS_CHISELED);
    structurePut(&s, centreX + 1, base + 5, centreZ - 10, BLOCK_WOOL,      1);           // Orange
    structurePut(&s, centreX - 2, base + 6, centreZ - 10, BLOCK_AIR,       0);
    structurePut(&s, centreX + 2, base + 6, centreZ - 10, BLOCK_AIR,       0);
    // Floor inside entrance
    putBox(&s, centreX - 1, base + 0, centreZ - 10, centreX + 1, base + 0, centreZ - 6, BLOCK_SANDSTONE, SS_DEFAULT);

    // Side wing clearances so towers connect cleanly into the ground hall
    putBox(&s, centreX - 8, base + 1, centreZ - 5, centreX - 6, base + 3, centreZ - 4, BLOCK_AIR, 0);
    putBox(&s, centreX + 6, base + 1, centreZ - 5, centreX + 8, base + 3, centreZ - 4, BLOCK_AIR, 0);
    // Smooth sandstone side door jambs
    for (int dy = 1; dy <= 3; dy++) {
        structurePut(&s, centreX - 9, base + dy, centreZ - 5, BLOCK_SANDSTONE, SS_SMOOTH);
        structurePut(&s, centreX + 9, base + dy, centreZ - 5, BLOCK_SANDSTONE, SS_SMOOTH);
    }

    // --- 6. Exact 1.7.10 wool floor pattern at y = base ----------------------
    const unsigned char WOOL_ORANGE = 1;
    const unsigned char WOOL_BLUE   = 11;
    static const int OW_DX[12] = {  0,  0, -1,  1, -3, -2,  2,  3, -1,  1,  0,  0 };
    static const int OW_DZ[12] = { -3, -2, -1, -1,  0,  0,  0,  0,  1,  1,  2,  3 };
    for (int i = 0; i < 12; i++)
        structurePut(&s, centreX + OW_DX[i], base, centreZ + OW_DZ[i], BLOCK_WOOL, WOOL_ORANGE);
    structurePut(&s, centreX, base, centreZ, BLOCK_WOOL, WOOL_BLUE);

    // --- 7. Buried 3x3 pit, 4 alcove chests & 3x3 TNT trap ------------------
    // Subfloor & walls: dx,dz in -2..2, y = chamberFloor - 3 .. base - 1
    for (int dz = -2; dz <= 2; dz++)
    for (int dx = -2; dx <= 2; dx++) {
        const int x = centreX + dx, z = centreZ + dz;
        const bool wall = (dx == -2 || dx == 2 || dz == -2 || dz == 2);
        // Bottom 3 courses (chamberFloor - 3 .. chamberFloor - 1) smooth sandstone
        for (int y = chamberFloor - 3; y <= chamberFloor - 1; y++)
            structurePut(&s, x, y, z, BLOCK_SANDSTONE, SS_SMOOTH);
        for (int y = chamberFloor; y <= base - 1; y++) {
            if (wall) {
                unsigned char wdata = SS_DEFAULT;
                if (y == chamberFloor + 1) wdata = SS_CHISELED;
                else if (y == chamberFloor + 2) wdata = SS_SMOOTH;
                structurePut(&s, x, y, z, BLOCK_SANDSTONE, wdata);
            } else {
                structurePut(&s, x, y, z, BLOCK_AIR, 0);
            }
        }
    }

    // 3x3 TNT layer directly underneath the Smooth Sandstone floor (chamberFloor - 2)
    putBox(&s, centreX - 1, chamberFloor - 2, centreZ - 1,
               centreX + 1, chamberFloor - 2, centreZ + 1, BLOCK_TNT, 0);

    // Center slab marker at (0, chamberFloor, 0) (replaces stone pressure plate)
    structurePut(&s, centreX, chamberFloor, centreZ, BLOCK_SLAB, DSLAB_STONE);

    // Four cardinal chest alcoves (1.7.10 exact positions & decorated backs)
    struct Alcove { int cdx, cdz, bdx, bdz; unsigned char facing; };
    static const Alcove ALCOVES[4] = {
        { -2,  0, -3,  0, 5 },   // West chest facing East
        {  2,  0,  3,  0, 4 },   // East chest facing West
        {  0, -2,  0, -3, 3 },   // North chest facing South
        {  0,  2,  0,  3, 2 }    // South chest facing North
    };
    for (int k = 0; k < 4; k++) {
        const int cx = centreX + ALCOVES[k].cdx, cz = centreZ + ALCOVES[k].cdz;
        const int bx = centreX + ALCOVES[k].bdx, bz = centreZ + ALCOVES[k].bdz;
        structurePut(&s, bx, chamberFloor,     bz, BLOCK_SANDSTONE, SS_SMOOTH);
        structurePut(&s, bx, chamberFloor + 1, bz, BLOCK_SANDSTONE, SS_CHISELED);
        structurePut(&s, cx, chamberFloor + 1, cz, BLOCK_AIR, 0);
        structurePut(&s, cx, chamberFloor,     cz, BLOCK_CHEST, ALCOVES[k].facing);
        structureLootAt(&s, cx, chamberFloor, cz, STRUCT_LOOT_TEMPLE, worldSeed);
    }
}
