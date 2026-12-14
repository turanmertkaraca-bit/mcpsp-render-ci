#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Village — Minecraft Java 1.7.10 style buildings, well, lamp posts & farms.
//
// LAYOUT
//   A village spans a 3x3 chunk block:
//     - Centre chunk (1,1): 4x4 deep cobblestone well (ViW) on the 2-wide gravel
//       road crossing (local 7..8).
//     - Eight ring chunks: 7x7 quadrant plots between the road arms, holding
//       authentic 1.7.10 village pieces:
//         * Small House (ViPH): oak planks, oak log corners, table post + carpet
//         * Butcher Hut (ViBH): cobblestone + oak walls, stone slab counter
//         * Library (ViSH): oak/cobble, bookshelves, crafting table & benches
//         * Blacksmith (ViS): cobblestone forge, lava behind iron bars, furnaces,
//           double-slab anvil & loot chest (STRUCT_LOOT_DUNGEON)
//         * Church (ViST): tall 2-tier cobblestone tower & sealed lower hall
//         * Farm (ViF): oak-log kerb, water trench & mixed wheat/carrots/potatoes
//         * Lamp posts (ViL): fence post + black wool + 4 torches along empty plots
// ---------------------------------------------------------------------------

namespace {

struct Plot { int x0, z0, w, d; };

Plot plotFor(const StructureSink& s, int qx, int qz) {
    Plot p;
    p.x0 = s.ox + (qx ? 9 : 0);
    p.z0 = s.oz + (qz ? 9 : 0);
    p.w  = 7;
    p.d  = 7;
    return p;
}

bool chunkSiteOk(const StructureSink& s) {
    if (!structureSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ, SURF_GRASSY, 6)) return false;
    for (int z = s.oz; z < s.oz + CHUNK_SZ; z++)
    for (int x = s.ox; x < s.ox + CHUNK_SX; x++) {
        int h = structureHeight(s, x, z);
        if (h > 0 && structureBlock(s, x, h, z) == BLOCK_TOPSNOW) return false;
    }
    return true;
}

void pathColumn(StructureSink* s, int x, int z, unsigned char id) {
    if (x < s->ox || x >= s->ox + CHUNK_SX || z < s->oz || z >= s->oz + CHUNK_SZ) return;
    int h = structureHeight(*s, x, z);
    if (h <= 0 || h - 1 <= STRUCT_SEA_LEVEL) return;
    unsigned char top = structureTop(*s, x, z);
    if (top != BLOCK_GRASS && top != BLOCK_DIRT) return;
    if (structureBlock(*s, x, h, z) == BLOCK_TOPSNOW) return;
    structurePut(s, x, h - 1, z, id, 0);
}

// 1.7.10 gravel village paths at local 7..8 so adjacent chunks align cleanly.
void villagePaths(StructureSink* s) {
    for (int k = 0; k < CHUNK_SX; k++) {
        for (int w = 7; w <= 8; w++) {
            pathColumn(s, s->ox + k, s->oz + w, BLOCK_GRAVEL);
            pathColumn(s, s->ox + w, s->oz + k, BLOCK_GRAVEL);
        }
    }
}

// 1.7.10 Village Well (ViW): 4x4 cobblestone kerb straddling local 6..9, deep
// 2x2 cobblestone-lined water shaft, fence pillars, cobblestone roof & torches.
void villageWell(StructureSink* s) {
    const int x0 = s->ox + 6, z0 = s->oz + 6;
    const int w = 4, d = 4;
    int base = structureFootprintFloor(*s, x0, z0, w, d);
    if (base < 0) return;
    const int kerbY = base + 1;
    const int roofY = kerbY + 4;
    if (roofY + 1 >= CHUNK_SY - 1) return;
    int shaftBottom = base - 8;
    if (shaftBottom < 4) shaftBottom = 4;

    // Gravel apron (6x6 at local 5..10) around the well rim
    for (int dz = -1; dz <= d; dz++)
    for (int dx = -1; dx <= w; dx++) {
        if (dx >= 0 && dx < w && dz >= 0 && dz < d) continue;
        pathColumn(s, x0 + dx, z0 + dz, BLOCK_GRAVEL);
    }

    for (int dz = 0; dz < d; dz++)
    for (int dx = 0; dx < w; dx++) {
        const int x = x0 + dx, z = z0 + dz;
        const bool rim = (dx == 0 || dx == w - 1 || dz == 0 || dz == d - 1);
        structureFoundation(s, x, z, kerbY, BLOCK_COBBLESTONE);
        if (rim) {
            for (int y = shaftBottom; y <= kerbY; y++)
                structurePut(s, x, y, z, BLOCK_COBBLESTONE, 0);
        } else {
            structurePut(s, x, shaftBottom - 1, z, BLOCK_COBBLESTONE, 0);
            for (int y = shaftBottom; y <= base; y++)
                structurePut(s, x, y, z, BLOCK_CALM_WATER, 0);
            for (int y = kerbY; y < roofY; y++)
                if (structureBlock(*s, x, y, z) != BLOCK_AIR)
                    structurePut(s, x, y, z, BLOCK_AIR, 0);
        }
    }

    static const int kpx[4] = { 0, 3, 0, 3 };
    static const int kpz[4] = { 0, 0, 3, 3 };
    for (int i = 0; i < 4; i++)
        for (int y = kerbY + 1; y < roofY; y++)
            structurePut(s, x0 + kpx[i], y, z0 + kpz[i], BLOCK_FENCE, 0);

    // 1.7.10 ViW flat 4x4 cobblestone roof cap at roofY
    for (int dz = 0; dz < d; dz++)
    for (int dx = 0; dx < w; dx++)
        structurePut(s, x0 + dx, roofY, z0 + dz, BLOCK_COBBLESTONE, 0);

    structurePut(s, x0 + 1, kerbY + 1, z0,     BLOCK_TORCH, 5);
    structurePut(s, x0 + 2, kerbY + 1, z0 + 3, BLOCK_TORCH, 5);
}

// 1.7.10 Lamp Post (ViL): fence post 3 high, black wool (15), 4 torches on sides.
void villageLampPost(StructureSink* s, int x, int z) {
    if (x <= s->ox || x >= s->ox + CHUNK_SX - 1 ||
        z <= s->oz || z >= s->oz + CHUNK_SZ - 1) return;
    int base = structureFootprintFloor(*s, x, z, 1, 1);
    if (base <= STRUCT_SEA_LEVEL || base + 5 >= CHUNK_SY) return;
    const int y0 = base + 1;
    structureFoundation(s, x, z, y0, BLOCK_COBBLESTONE);
    structurePut(s, x, y0 - 1, z, BLOCK_COBBLESTONE, 0);
    structurePut(s, x, y0 + 0, z, BLOCK_FENCE, 0);
    structurePut(s, x, y0 + 1, z, BLOCK_FENCE, 0);
    structurePut(s, x, y0 + 2, z, BLOCK_FENCE, 0);
    structurePut(s, x, y0 + 3, z, BLOCK_WOOL, 15);      // Black Wool
    pathColumn(s, x + 1, z, BLOCK_GRAVEL);
    pathColumn(s, x - 1, z, BLOCK_GRAVEL);
    pathColumn(s, x, z + 1, BLOCK_GRAVEL);
    pathColumn(s, x, z - 1, BLOCK_GRAVEL);
    structurePut(s, x + 1, y0 + 3, z, BLOCK_TORCH, 1);
    structurePut(s, x - 1, y0 + 3, z, BLOCK_TORCH, 2);
    structurePut(s, x, y0 + 3, z + 1, BLOCK_TORCH, 3);
    structurePut(s, x, y0 + 3, z - 1, BLOCK_TORCH, 4);
}

// ---- buildings --------------------------------------------------------------
// 1.7.10 building archetypes fitting the 7x7 plot (5x5 or 4x5 body + 1-block eave):
enum {
    B_SMALL_HOUSE = 0,  // ViPH: oak planks, log corners, fence+carpet table
    B_BUTCHER_HUT = 1,  // ViBH: cobble lower + oak upper, stone slab counter
    B_LIBRARY     = 2,  // ViSH: bookshelves, crafting table & reading bench
    B_BLACKSMITH  = 3,  // ViS : cobble forge, lava+iron bars, furnaces, anvil & chest
    B_CHURCH      = 4   // ViST: tall 2-tier cobblestone tower & cobble hall
};

struct HouseSpec {
    int type;            // B_*
    int bw, bd;          // body footprint
    int wallH;           // main wall courses (floor to plate - 1)
    bool ridgeX;
};

void houseSpecFor(HouseSpec* h, unsigned int seed, int forcedType) {
    Random rng((long)seed);
    if (forcedType >= 0) h->type = forcedType;
    else {
        int r = rng.nextInt(10);
        if (r < 4)      h->type = B_SMALL_HOUSE;
        else if (r < 6) h->type = B_BUTCHER_HUT;
        else if (r < 8) h->type = B_LIBRARY;
        else if (r == 8) h->type = B_BLACKSMITH;
        else            h->type = B_CHURCH;
    }

    h->bw = 5;
    h->bd = 5;
    if (h->type == B_SMALL_HOUSE && rng.nextInt(3) == 0) {
        h->bw = 4;
        h->ridgeX = true;
    } else {
        h->ridgeX = (rng.nextInt(2) == 0);
    }

    if (h->type == B_CHURCH || h->type == B_LIBRARY || h->type == B_BLACKSMITH)
        h->wallH = 4;
    else
        h->wallH = 3 + (rng.nextInt(3) == 0 ? 1 : 0);
}

void villageHouse(StructureSink* s, const Plot& p, unsigned int seed,
                  unsigned int worldSeed, int doorSide, int forcedType) {
    HouseSpec h;
    houseSpecFor(&h, seed, forcedType);

    const int bw = h.bw, bd = h.bd;
    const int bx0 = p.x0 + 1, bz0 = p.z0 + 1;
    int base = structureFootprintFloor(*s, bx0, bz0, bw, bd);
    if (base < 0) return;

    const int floorY  = base + 1;
    const int wallTop = floorY + h.wallH - 1;
    const int plateY  = wallTop + 1;
    const int rx0 = bx0 - 1, rz0 = bz0 - 1;
    const int rw = bw + 2, rd = bd + 2;
    const int span = h.ridgeX ? rd : rw;
    const int maxLevel = (span - 1) / 2;
    const int extraTower = (h.type == B_CHURCH) ? 4 : 0;
    if (plateY + maxLevel + extraTower + 1 >= CHUNK_SY - 1) return;

    const bool isStoneShell = (h.type == B_BLACKSMITH || h.type == B_CHURCH);
    const unsigned char plinth = BLOCK_COBBLESTONE;
    const unsigned char mid    = isStoneShell ? BLOCK_COBBLESTONE : BLOCK_PLANKS;
    const unsigned char midD   = (mid == BLOCK_PLANKS) ? PLANK_OAK : (unsigned char)0;
    const unsigned char cap    = isStoneShell ? BLOCK_COBBLESTONE : BLOCK_PLANKS;
    const unsigned char capD   = (cap == BLOCK_PLANKS) ? PLANK_OAK : (unsigned char)0;
    const unsigned char floorB = isStoneShell ? BLOCK_COBBLESTONE : BLOCK_PLANKS;
    const unsigned char floorD = (floorB == BLOCK_PLANKS) ? PLANK_OAK : (unsigned char)0;
    const unsigned char roofStair = isStoneShell ? BLOCK_STAIRS_COBBLESTONE : BLOCK_STAIRS_PLANKS;
    const unsigned char ridgeBlock = isStoneShell ? BLOCK_COBBLESTONE : BLOCK_PLANKS;
    const unsigned char ridgeData  = (ridgeBlock == BLOCK_PLANKS) ? PLANK_OAK : (unsigned char)0;

    // ---- 1. Foundation & cobblestone plinth ring --------------------------
    for (int dz = 0; dz < rd; dz++)
    for (int dx = 0; dx < rw; dx++) {
        const int x = rx0 + dx, z = rz0 + dz;
        const bool ring = (dx == 0 || dx == rw - 1 || dz == 0 || dz == rd - 1);
        const unsigned char id   = ring ? plinth : floorB;
        const unsigned char data = ring ? (unsigned char)0 : floorD;
        structureFoundation(s, x, z, floorY - 1, BLOCK_COBBLESTONE);
        structurePut(s, x, floorY - 1, z, id, data);
    }

    // ---- 2. Walls, log corners, glazed windows & door -----------------------
    const int doorAlong = bd / 2;
    for (int dz = 0; dz < bd; dz++)
    for (int dx = 0; dx < bw; dx++) {
        const bool edgeX = (dx == 0 || dx == bw - 1);
        const bool edgeZ = (dz == 0 || dz == bd - 1);
        if (!edgeX && !edgeZ) continue;

        const int x = bx0 + dx, z = bz0 + dz;
        const bool corner = edgeX && edgeZ;

        int wall, along, wallLen;
        if (edgeZ) { wall = (dz == 0) ? 0 : 2;      along = dx; wallLen = bw; }
        else       { wall = (dx == bw - 1) ? 1 : 3; along = dz; wallLen = bd; }

        const bool isDoor = (!corner && wall == doorSide && along == doorAlong);
        bool isWindow = false;
        if (!corner && !isDoor && along > 0 && along < wallLen - 1) {
            if (wall == doorSide) isWindow = (along == doorAlong - 1 || along == doorAlong + 1);
            else                  isWindow = (along == wallLen / 2);
        }

        for (int y = floorY; y <= wallTop; y++) {
            const int course = y - floorY;
            unsigned char id = mid, data = midD;
            if (corner) {
                id   = isStoneShell ? BLOCK_COBBLESTONE : BLOCK_LOG;
                data = isStoneShell ? 0 : LOG_OAK;
            } else if (isDoor && course <= 1) {
                id = BLOCK_DOOR_WOOD;
                const unsigned char doorDir = (unsigned char)(3 - wall);
                data = (course == 0) ? doorDir : (unsigned char)(doorDir | 8);
            } else if (isWindow && course >= 1 && course <= h.wallH - 2) {
                id = BLOCK_GLASS_PANE;
                data = 0;
            } else if (course == 0) {
                id = plinth;
                data = 0;
            } else if (h.type == B_BUTCHER_HUT && course == 1) {
                id = BLOCK_COBBLESTONE;
                data = 0;
            } else if (course == h.wallH - 1) {
                id = cap;
                data = capD;
            }
            structurePut(s, x, y, z, id, data);
        }
    }

    // ---- 3. Clear interior & build solid ceiling deck at plateY -------------
    for (int dz = 0; dz < bd; dz++)
    for (int dx = 0; dx < bw; dx++) {
        const int x = bx0 + dx, z = bz0 + dz;
        const bool edge = (dx == 0 || dx == bw - 1 || dz == 0 || dz == bd - 1);
        if (!edge) {
            for (int y = floorY; y < plateY; y++)
                if (structureBlock(*s, x, y, z) != BLOCK_AIR)
                    structurePut(s, x, y, z, BLOCK_AIR, 0);
        }
        structurePut(s, x, plateY, z,
                     edge ? cap : ridgeBlock,
                     edge ? capD : ridgeData);
    }

    // ---- 4. Roof (Gabled 1.7.10 stair roof or Church 2-tier bell tower) -----
    if (h.type == B_CHURCH) {
        // 1-block cobblestone stair eave around plateY (ensures 1-block eave over door)
        for (int dz = 0; dz < rd; dz++)
        for (int dx = 0; dx < rw; dx++) {
            const bool outer = (dx == 0 || dx == rw - 1 || dz == 0 || dz == rd - 1);
            if (!outer) continue;
            unsigned char dir = STAIR_DIR_NORTH;
            if (dx == 0)          dir = STAIR_DIR_EAST;
            else if (dx == rw - 1) dir = STAIR_DIR_WEST;
            else if (dz == 0)     dir = STAIR_DIR_SOUTH;
            structurePut(s, rx0 + dx, plateY, rz0 + dz, BLOCK_STAIRS_COBBLESTONE, dir);
        }
        // Second-tier cobblestone bell tower strictly over the 5x5 body (never over door eave)
        for (int ty = 1; ty <= 4; ty++) {
            const int y = plateY + ty;
            for (int dz = 0; dz < bd; dz++)
            for (int dx = 0; dx < bw; dx++) {
                const bool wall = (dx == 0 || dx == bw - 1 || dz == 0 || dz == bd - 1);
                const bool corner = (dx == 0 || dx == bw - 1) && (dz == 0 || dz == bd - 1);
                if (!wall) {
                    structurePut(s, bx0 + dx, y, bz0 + dz,
                                 (ty == 4) ? BLOCK_COBBLESTONE : BLOCK_AIR, 0);
                } else if (ty == 4) {
                    // Crenellated tower top
                    const bool midEdge = (!corner && (dx == bw / 2 || dz == bd / 2));
                    if (!midEdge)
                        structurePut(s, bx0 + dx, y, bz0 + dz, BLOCK_COBBLESTONE, 0);
                } else if ((ty == 1 || ty == 2) && !corner && (dx == bw / 2 || dz == bd / 2)) {
                    structurePut(s, bx0 + dx, y, bz0 + dz, BLOCK_GLASS_PANE, 0);
                } else {
                    structurePut(s, bx0 + dx, y, bz0 + dz, BLOCK_COBBLESTONE, 0);
                }
            }
        }
        structurePut(s, bx0 + bw / 2, plateY + 1, bz0 + bd / 2, BLOCK_TORCH, 5);
    } else {
        for (int dz = 0; dz < rd; dz++)
        for (int dx = 0; dx < rw; dx++) {
            const int a   = h.ridgeX ? dz : dx;
            const int lim = (h.ridgeX ? rd : rw) - 1;
            const int level = (a < lim - a) ? a : (lim - a);
            const int y = plateY + level;
            if (level == maxLevel) {
                structurePut(s, rx0 + dx, y, rz0 + dz, ridgeBlock, ridgeData);
            } else {
                unsigned char dir;
                if (h.ridgeX) dir = (a < lim - a) ? STAIR_DIR_SOUTH : STAIR_DIR_NORTH;
                else          dir = (a < lim - a) ? STAIR_DIR_EAST  : STAIR_DIR_WEST;
                structurePut(s, rx0 + dx, y, rz0 + dz, roofStair, dir);
            }
        }

        if (h.ridgeX) {
            for (int dz = 2; dz < rd - 2; dz++) {
                const int a = dz, lim = rd - 1;
                const int level = (a < lim - a) ? a : (lim - a);
                for (int y = plateY + 1; y < plateY + level; y++) {
                    structurePut(s, bx0,          y, rz0 + dz, mid, midD);
                    structurePut(s, bx0 + bw - 1, y, rz0 + dz, mid, midD);
                }
            }
        } else {
            for (int dx = 2; dx < rw - 2; dx++) {
                const int a = dx, lim = rw - 1;
                const int level = (a < lim - a) ? a : (lim - a);
                for (int y = plateY + 1; y < plateY + level; y++) {
                    structurePut(s, rx0 + dx, y, bz0,          mid, midD);
                    structurePut(s, rx0 + dx, y, bz0 + bd - 1, mid, midD);
                }
            }
        }
    }

    // ---- 5. 1.7.10 authentic interiors (preserving >= 5 walkable floor cells) -
    const int ix0 = bx0 + 1, ix1 = bx0 + bw - 2;
    const int iz0 = bz0 + 1, iz1 = bz0 + bd - 2;
    const int ibackX = (doorSide == 1) ? ix0 : ix1;
    const unsigned char faceRoom = (doorSide == 1) ? (unsigned char)5 : (unsigned char)4;
    const int towardDoor = (doorSide == 1) ? 1 : -1;

    if (h.type == B_BLACKSMITH) {
        // Forge lava behind iron bars + furnace + chest + double-slab anvil
        structurePut(s, ibackX, floorY,     iz0,     BLOCK_CALM_LAVA, 0);
        structurePut(s, ibackX, floorY + 1, iz0,     BLOCK_IRON_BARS, 0);
        structurePut(s, ibackX, floorY,     iz0 + 1, BLOCK_FURNACE, faceRoom);
        structurePut(s, ibackX, floorY + 1, iz0 + 1, BLOCK_COBBLESTONE, 0);
        structurePut(s, ibackX, floorY,     iz1,     BLOCK_CHEST, faceRoom);
        structureLootAt(s, ibackX, floorY,  iz1,     STRUCT_LOOT_DUNGEON, worldSeed);
        structurePut(s, ibackX + towardDoor, floorY, iz0, BLOCK_DOUBLE_SLAB, DSLAB_STONE);
        structurePut(s, ix1, floorY + 2, iz1, BLOCK_TORCH, 5);
        structurePut(s, ix0, floorY + 2, iz1, BLOCK_TORCH, 5);
    } else if (h.type == B_LIBRARY) {
        // 1.7.10 Library: bookshelves on back wall, crafting table & reading bench
        for (int z = iz0; z <= iz1; z++) {
            structurePut(s, ibackX, floorY,     z, BLOCK_BOOKSHELF, 0);
            structurePut(s, ibackX, floorY + 1, z, BLOCK_BOOKSHELF, 0);
        }
        structurePut(s, ibackX + towardDoor, floorY, iz0, BLOCK_CRAFTING_TABLE, 0);
        structurePut(s, ibackX + towardDoor, floorY, iz1, BLOCK_WOOD_SLAB, PLANK_OAK);
        structurePut(s, ix0, floorY + 2, iz0, BLOCK_TORCH, 5);
        structurePut(s, ix1, floorY + 2, iz1, BLOCK_TORCH, 5);
    } else if (h.type == B_BUTCHER_HUT) {
        // 1.7.10 Butcher: stone slab counter & double-slab block
        structurePut(s, ibackX, floorY, iz0,     BLOCK_SLAB, DSLAB_STONE);
        structurePut(s, ibackX, floorY, iz0 + 1, BLOCK_SLAB, DSLAB_STONE);
        structurePut(s, ibackX, floorY, iz1,     BLOCK_DOUBLE_SLAB, DSLAB_STONE);
        structurePut(s, ix0, floorY + 2, iz0, BLOCK_TORCH, 5);
        structurePut(s, ix1, floorY + 2, iz1, BLOCK_TORCH, 5);
    } else if (h.type == B_CHURCH) {
        // 1.7.10 Church: cobblestone altar step against back wall
        structurePut(s, ibackX, floorY, iz0 + 1, BLOCK_STAIRS_COBBLESTONE,
                     (doorSide == 1) ? STAIR_DIR_EAST : STAIR_DIR_WEST);
        structurePut(s, ibackX, floorY, iz0,     BLOCK_COBBLESTONE, 0);
        structurePut(s, ibackX, floorY, iz1,     BLOCK_COBBLESTONE, 0);
        structurePut(s, ibackX, floorY + 1, iz0, BLOCK_TORCH, 5);
        structurePut(s, ibackX, floorY + 1, iz1, BLOCK_TORCH, 5);
    } else {
        // 1.7.10 Small House: fence post + carpet table in back corner
        structurePut(s, ibackX, floorY,     iz0, BLOCK_FENCE, 0);
        structurePut(s, ibackX, floorY + 1, iz0, BLOCK_CARPET, 12);   // brown carpet
        structurePut(s, ix0, floorY + 2, iz0, BLOCK_TORCH, 5);
        structurePut(s, ix1, floorY + 2, iz1, BLOCK_TORCH, 5);
    }

    // ---- 6. Exterior front torches & gravel path to road --------------------
    const int outX = (doorSide == 1) ? bx0 + bw : bx0 - 1;
    const unsigned char tdata = (doorSide == 1) ? 1 : 2;
    structurePut(s, outX, floorY + 2, bz0,          BLOCK_TORCH, tdata);
    structurePut(s, outX, floorY + 2, bz0 + bd - 1, BLOCK_TORCH, tdata);

    const int doorX = (doorSide == 1) ? bx0 + bw - 1 : bx0;
    const int doorZ = bz0 + doorAlong;
    int px0, px1;
    if (doorSide == 1) { px0 = doorX + 1; px1 = s->ox + 8; }
    else               { px0 = s->ox + 7; px1 = doorX - 1; }
    for (int x = px0; x <= px1; x++) pathColumn(s, x, doorZ, BLOCK_GRAVEL);
    pathColumn(s, px0, doorZ - 1, BLOCK_GRAVEL);
    pathColumn(s, px0, doorZ + 1, BLOCK_GRAVEL);
}

// 1.7.10 Village Farm (ViF): oak-log border, water trench, hydrated farmland,
// mixed wheat / carrots / potatoes.
void villageFarm(StructureSink* s, const Plot& p, unsigned int seed) {
    const int x0 = p.x0, z0 = p.z0, w = p.w, d = p.d;
    int base = structureFootprintFloor(*s, x0, z0, w, d);
    if (base < 0) return;
    const int y = base + 1;
    const int channel = d / 2;

    Random rng((long)seed);
    static const unsigned char CROPS[3] = { BLOCK_WHEAT, BLOCK_CARROTS, BLOCK_POTATOES };
    const unsigned char cropNorth = CROPS[rng.nextInt(3)];
    const unsigned char cropSouth = CROPS[rng.nextInt(3)];

    for (int z = z0; z < z0 + d; z++)
    for (int x = x0; x < x0 + w; x++) {
        const int lz = z - z0;
        const bool border = (x == x0 || x == x0 + w - 1 || z == z0 || z == z0 + d - 1);
        structureFoundation(s, x, z, y, BLOCK_DIRT);
        if (border) {
            const unsigned char axis = (z == z0 || z == z0 + d - 1) ? LOG_AXIS_X : LOG_AXIS_Z;
            structurePut(s, x, y - 1, z, BLOCK_LOG, (unsigned char)(LOG_OAK | axis));
        } else if (lz == channel) {
            structurePut(s, x, y - 1, z, BLOCK_CALM_WATER, 0);
        } else {
            structurePut(s, x, y - 1, z, BLOCK_FARMLAND, 7);
            const unsigned char crop = (lz < channel) ? cropNorth : cropSouth;
            structurePut(s, x, y, z, crop, 7);
        }
    }

    // Fence posts on the oak-log corners
    structurePut(s, x0,         y, z0,         BLOCK_FENCE, 0);
    structurePut(s, x0 + w - 1, y, z0,         BLOCK_FENCE, 0);
    structurePut(s, x0,         y, z0 + d - 1, BLOCK_FENCE, 0);
    structurePut(s, x0 + w - 1, y, z0 + d - 1, BLOCK_FENCE, 0);
}

// ---- plan -------------------------------------------------------------------

struct VillagePlan {
    int buildings;     // 4..6
    int farmUnit;
    int smithUnit;
    int churchUnit;
    int role[8];       // 0 lamp/empty, 1 house, 2 farm
};

void buildPlan(VillagePlan* p, unsigned int worldSeed, int cellX, int cellZ) {
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_PLAN, cellX, cellZ));
    p->buildings  = 4 + rng.nextInt(3);        // 4..6
    p->farmUnit   = rng.nextInt(8);
    p->smithUnit  = -1;
    p->churchUnit = -1;
    for (int i = 0; i < 8; i++) p->role[i] = 0;
    p->role[p->farmUnit] = 2;
    int placed = 0;
    for (int i = 0; i < 8 && placed < p->buildings; i++) {
        if (i == p->farmUnit) continue;
        p->role[i] = 1;
        if (p->smithUnit < 0)       p->smithUnit = i;
        else if (p->churchUnit < 0) p->churchUnit = i;
        placed++;
    }
}

bool villageExists(unsigned int worldSeed, int cellX, int cellZ) {
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE, cellX, cellZ));
    return rng.nextInt(100) < 55;
}

} // namespace

void structureVillagePart(StructureSink& s, unsigned int worldSeed, int cellX, int cellZ) {
    if (!villageExists(worldSeed, cellX, cellZ)) { g_structureSkipped++; return; }

    const int baseX = cellX * VILLAGE_CELL_CHUNKS;
    const int baseZ = cellZ * VILLAGE_CELL_CHUNKS;
    const int dcx = s.chunkX - baseX, dcz = s.chunkZ - baseZ;
    if (dcx < 0 || dcx > 2 || dcz < 0 || dcz > 2) return;

    if (!chunkSiteOk(s)) { g_structureSkipped++; return; }

    villagePaths(&s);

    if (dcx == 1 && dcz == 1) { villageWell(&s); return; }

    int unit = -1;
    {
        int ring = 0;
        for (int z = 0; z < 3; z++)
        for (int x = 0; x < 3; x++) {
            if (x == 1 && z == 1) continue;
            if (x == dcx && z == dcz) unit = ring;
            ring++;
        }
    }
    if (unit < 0 || unit > 7) return;

    VillagePlan plan;
    buildPlan(&plan, worldSeed, cellX, cellZ);
    const int role = plan.role[unit];

    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_CELL,
                                      cellX * 131 + cellZ, unit));
    const int q = rng.nextInt(4);
    const int qx = q & 1, qz = (q >> 1) & 1;
    const Plot p = plotFor(s, qx, qz);
    const int doorSide = qx ? 3 : 1;

    const unsigned int unitSeed =
        structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_CELL,
                         cellX * 977 + unit * 31 + 7, cellZ * 613 + unit);

    if (role == 1) {
        int forcedType = -1;
        if (unit == plan.smithUnit)       forcedType = B_BLACKSMITH;
        else if (unit == plan.churchUnit) forcedType = B_CHURCH;
        villageHouse(&s, p, unitSeed, worldSeed, doorSide, forcedType);
    } else if (role == 2) {
        villageFarm(&s, p, unitSeed);
    } else {
        // Place a 1.7.10 street lamp post near the road corner of empty plots
        const int lx = qx ? (s.ox + 10) : (s.ox + 5);
        const int lz = qz ? (s.oz + 10) : (s.oz + 5);
        villageLampPost(&s, lx, lz);
    }
}
