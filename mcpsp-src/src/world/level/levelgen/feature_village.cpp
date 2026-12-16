#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Village — direct 1:1 port of Minecraft Java 1.7.10 StructureVillagePieces
// (avq..awf + awd desert sandstone substitution).
//
// Pieces ported directly from 1.7.10 bytecode:
//   - awf: Well          (6x6 cobblestone shaft, gravel apron, fence canopy)
//   - avt: Torch         (3x1 fence post + black wool + 4 wall torches)
//   - avx: WoodHut       (4x5 oak/log hut + optional table)
//   - avw: House4Garden  (5x5 cobble/plank cottage + optional roof terrace & ladder)
//   - avq: Library       (cobblestone/plank library, bookshelves, crafting table, benches)
//   - avv: Butcher/Hall  (shop + slab counter + dining table + fenced rear pasture)
//   - avz: Blacksmith    (10x7 forge, lava behind iron bars, furnaces, anvil & chest)
//   - avy: Church        (two-tier cobblestone bell tower, nave, altar & ladder)
//   - awc: House3        (L-shaped cross-gabled cobblestone/plank house)
//   - avr: Field1        (13x9 double-channel log-framed farm, wheat/carrots/potatoes)
//   - avs: Field2        (7x9 single-channel log-framed farm, wheat/carrots/potatoes)
//
// Single-chunk pinwheel layout: every enclosed room lies strictly inside a
// non-road quadrant (0..6 or 9..15) so terrain relief never splits a foundation
// across chunks and every doorway connects cleanly to the gravel road network.
// ---------------------------------------------------------------------------

namespace {

bool chunkSurfaceKind(const StructureSink& s, bool* isDesert) {
    if (structureSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ, SURF_GRASSY, 6)) {
        for (int z = s.oz; z < s.oz + CHUNK_SZ; z++)
        for (int x = s.ox; x < s.ox + CHUNK_SX; x++) {
            int h = structureHeight(s, x, z);
            if (h > 0 && structureBlock(s, x, h, z) == BLOCK_TOPSNOW) return false;
        }
        *isDesert = false;
        return true;
    }
    if (structureSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ, SURF_SANDY, 6)) {
        *isDesert = true;
        return true;
    }
    return false;
}

void pathColumn(StructureSink* s, int x, int z, bool isDesert) {
    if (x < s->ox || x >= s->ox + CHUNK_SX || z < s->oz || z >= s->oz + CHUNK_SZ) return;
    int h = structureHeight(*s, x, z);
    if (h <= 0 || h - 1 <= STRUCT_SEA_LEVEL) return;
    unsigned char top = structureTop(*s, x, z);
    if (isDesert) {
        if (top != BLOCK_SAND && top != BLOCK_SANDSTONE) return;
        structurePut(s, x, h - 1, z, BLOCK_SANDSTONE, SS_DEFAULT);
    } else {
        if (top != BLOCK_GRASS && top != BLOCK_DIRT) return;
        if (structureBlock(*s, x, h, z) == BLOCK_TOPSNOW) return;
        structurePut(s, x, h - 1, z, BLOCK_GRAVEL, 0);
    }
}

void groundColumn(StructureSink* s, int x, int z, int underY, bool isDesert) {
    if (x < s->ox || x >= s->ox + CHUNK_SX || z < s->oz || z >= s->oz + CHUNK_SZ) return;
    int h = structureHeight(*s, x, z);
    if (h <= 0) return;
    if (underY <= h) {
        pathColumn(s, x, z, isDesert);
    } else {
        structureFoundation(s, x, z, underY,
                            isDesert ? BLOCK_SANDSTONE : BLOCK_COBBLESTONE, 0);
    }
}

void linkGravelSpan(StructureSink* s, int x0, int z0, int x1, int z1, bool isDesert) {
    int xa = x0 < x1 ? x0 : x1, xb = x0 < x1 ? x1 : x0;
    int za = z0 < z1 ? z0 : z1, zb = z0 < z1 ? z1 : z0;
    for (int z = za; z <= zb; z++)
    for (int x = xa; x <= xb; x++)
        pathColumn(s, s->ox + x, s->oz + z, isDesert);
}

void villagePaths(StructureSink* s, int dcx, int dcz, bool isDesert) {
    if (dcx == 1 && dcz == 1) {
        for (int k = 0; k < CHUNK_SX; k++)
            for (int w = 7; w <= 8; w++) {
                pathColumn(s, s->ox + k, s->oz + w, isDesert);
                pathColumn(s, s->ox + w, s->oz + k, isDesert);
            }
    } else if (dcx == 1 && dcz == 0) {
        for (int z = 0; z < 16; z++) for (int x = 7; x <= 8; x++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
        for (int x = 9; x < 16; x++) for (int z = 7; z <= 8; z++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 2 && dcz == 1) {
        for (int x = 0; x < 16; x++) for (int z = 7; z <= 8; z++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
        for (int z = 9; z < 16; z++) for (int x = 7; x <= 8; x++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 1 && dcz == 2) {
        for (int z = 0; z < 16; z++) for (int x = 7; x <= 8; x++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
        for (int x = 0; x <= 6; x++) for (int z = 7; z <= 8; z++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 0 && dcz == 1) {
        for (int x = 0; x < 16; x++) for (int z = 7; z <= 8; z++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
        for (int z = 0; z <= 6; z++) for (int x = 7; x <= 8; x++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 2 && dcz == 0) {
        for (int x = 0; x <= 3; x++) for (int z = 7; z <= 8; z++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 2 && dcz == 2) {
        for (int z = 0; z <= 3; z++) for (int x = 7; x <= 8; x++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 0 && dcz == 2) {
        for (int x = 12; x <= 15; x++) for (int z = 7; z <= 8; z++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    } else if (dcx == 0 && dcz == 0) {
        for (int z = 12; z <= 15; z++) for (int x = 7; x <= 8; x++) pathColumn(s, s->ox + x, s->oz + z, isDesert);
    }
}

struct VillageComp {
    StructureSink* s;
    int minX, minY, minZ;
    int maxX, maxZ;
    int coordBaseMode;
    bool isDesert;

    void init(StructureSink* sink, int localX, int localZ, int locW, int locD,
              int mode, bool desert, int yOffset = 0) {
        s = sink;
        coordBaseMode = mode;
        isDesert = desert;
        const int wx = sink->ox + localX;
        const int wz = sink->oz + localZ;
        const int worldW = (mode == 1 || mode == 3) ? locD : locW;
        const int worldD = (mode == 1 || mode == 3) ? locW : locD;
        minX = wx;
        minZ = wz;
        maxX = wx + worldW - 1;
        maxZ = wz + worldD - 1;
        int base = structureFootprintFloor(*sink, minX, minZ, worldW, worldD);
        minY = (base < 0) ? -1 : (base + 1 + yOffset);
    }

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

    int worldY(int ly) const { return minY + ly; }

    // 1.7.10 awd.b & awd.c desert sandstone substitution
    void subBlock(unsigned char& id, unsigned char& data) const {
        if (!isDesert) return;
        if (id == BLOCK_LOG) {
            id = BLOCK_SANDSTONE;
            data = SS_DEFAULT;
        } else if (id == BLOCK_COBBLESTONE) {
            id = BLOCK_SANDSTONE;
            data = SS_DEFAULT;
        } else if (id == BLOCK_PLANKS) {
            id = BLOCK_SANDSTONE;
            data = SS_SMOOTH;
        } else if (id == BLOCK_STAIRS_PLANKS || id == BLOCK_STAIRS_COBBLESTONE) {
            id = BLOCK_STAIRS_SANDSTONE;
        } else if (id == BLOCK_GRAVEL) {
            id = BLOCK_SANDSTONE;
            data = SS_DEFAULT;
        }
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

    unsigned char rotDir25(unsigned char meta) const {
        if (coordBaseMode == 0) {
            if (meta == 2) return 3;
            if (meta == 3) return 2;
        } else if (coordBaseMode == 1) {
            if (meta == 2) return 4;
            if (meta == 3) return 5;
            if (meta == 4) return 2;
            if (meta == 5) return 3;
        } else if (coordBaseMode == 3) {
            if (meta == 2) return 5;
            if (meta == 3) return 4;
            if (meta == 4) return 2;
            if (meta == 5) return 3;
        }
        return meta;
    }

    unsigned char doorMeta() const {
        switch (coordBaseMode) {
            case 0:  return 1; // N (-Z)
            case 1:  return 2; // E (+X)
            case 2:  return 3; // S (+Z)
            default: return 0; // W (-X)
        }
    }

    unsigned char torchFacing(int lx, int lz, int wallLx, int wallLz) const {
        int dx = worldX(lx, lz) - worldX(wallLx, wallLz);
        int dz = worldZ(lx, lz) - worldZ(wallLx, wallLz);
        if (dx > 0) return 1;
        if (dx < 0) return 2;
        if (dz > 0) return 3;
        if (dz < 0) return 4;
        return 5;
    }

    void place(unsigned char id, unsigned char data, int lx, int ly, int lz) const {
        subBlock(id, data);
        structurePut(s, worldX(lx, lz), worldY(ly), worldZ(lx, lz), id, data);
    }

    void placeRaw(unsigned char id, unsigned char data, int lx, int ly, int lz) const {
        structurePut(s, worldX(lx, lz), worldY(ly), worldZ(lx, lz), id, data);
    }

    void fillSolid(int x0, int y0, int z0, int x1, int y1, int z1,
                   unsigned char id, unsigned char data = 0) const {
        for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++)
            place(id, data, x, y, z);
    }

    void placeDoor(int lx, int ly, int lz) const {
        const unsigned char dir = doorMeta();
        placeRaw(BLOCK_DOOR_WOOD, dir, lx, ly, lz);
        placeRaw(BLOCK_DOOR_WOOD, (unsigned char)(8 | (dir & 3)), lx, ly + 1, lz);
    }

    void fillDown(unsigned char id, unsigned char data, int lx, int ly, int lz) const {
        subBlock(id, data);
        const int wx = worldX(lx, lz);
        const int wz = worldZ(lx, lz);
        const int wy = worldY(ly);
        structureFoundation(s, wx, wz, wy, id, data);
        structurePut(s, wx, wy, wz, id, data);
    }

    void groundFootprint(int w, int d, unsigned char id, unsigned char data = 0) const {
        for (int lz = 0; lz < d; lz++)
        for (int lx = 0; lx < w; lx++)
            fillDown(id, data, lx, -1, lz);
    }

    void groundExtra(int lx, int lz) const {
        groundColumn(s, worldX(lx, lz), worldZ(lx, lz), minY, isDesert);
    }
};

// ---------------------------------------------------------------------------
// 1.7.10 Well (awf) — 6x6 footprint at local 5..10 in center chunk (1,1).
// ---------------------------------------------------------------------------
void buildWell(StructureSink* s, bool isDesert) {
    VillageComp v;
    v.init(s, 5, 5, 6, 6, 0, isDesert, -11);
    int base = structureFootprintFloor(*s, s->ox + 5, s->oz + 5, 6, 6);
    if (base < 0 || base + 5 >= CHUNK_SY - 1) return;
    int shaftBottom = base - 10;
    if (shaftBottom < 3) shaftBottom = 3;
    v.minY = base - 11;

    for (int lz = 0; lz <= 5; lz++)
    for (int lx = 0; lx <= 5; lx++) {
        if (lx == 0 || lx == 5 || lz == 0 || lz == 5) {
            v.groundExtra(lx, lz);
            v.place(BLOCK_GRAVEL, 0, lx, 11, lz);
            v.place(BLOCK_AIR, 0, lx, 12, lz);
            v.place(BLOCK_AIR, 0, lx, 13, lz);
        }
    }

    for (int lz = 1; lz <= 4; lz++)
    for (int lx = 1; lx <= 4; lx++) {
        const int wx = v.worldX(lx, lz), wz = v.worldZ(lx, lz);
        const bool rim = (lx == 1 || lx == 4 || lz == 1 || lz == 4);
        structureFoundation(s, wx, wz, base + 1, isDesert ? BLOCK_SANDSTONE : BLOCK_COBBLESTONE, 0);
        if (rim) {
            for (int y = shaftBottom; y <= base + 1; y++)
                structurePut(s, wx, y, wz, isDesert ? BLOCK_SANDSTONE : BLOCK_COBBLESTONE, 0);
        } else {
            structurePut(s, wx, shaftBottom - 1, wz, isDesert ? BLOCK_SANDSTONE : BLOCK_COBBLESTONE, 0);
            for (int y = shaftBottom; y <= base; y++)
                structurePut(s, wx, y, wz, BLOCK_CALM_WATER, 0);
            for (int y = base + 1; y <= base + 3; y++)
                structurePut(s, wx, y, wz, BLOCK_AIR, 0);
        }
    }

    v.place(BLOCK_FENCE, 0, 1, 13, 1); v.place(BLOCK_FENCE, 0, 1, 14, 1);
    v.place(BLOCK_FENCE, 0, 4, 13, 1); v.place(BLOCK_FENCE, 0, 4, 14, 1);
    v.place(BLOCK_FENCE, 0, 1, 13, 4); v.place(BLOCK_FENCE, 0, 1, 14, 4);
    v.place(BLOCK_FENCE, 0, 4, 13, 4); v.place(BLOCK_FENCE, 0, 4, 14, 4);
    v.fillSolid(1, 15, 1, 4, 15, 4, BLOCK_COBBLESTONE, 0);
    structureVillagerAt(s, s->ox + 4, v.worldY(12), s->oz + 8, 0);
}

// ---------------------------------------------------------------------------
// 1.7.10 Torch / Lamp Post (avt) — 3x1
// ---------------------------------------------------------------------------
void buildTorch(StructureSink* s, int localX, int localZ, int mode, bool isDesert) {
    VillageComp v;
    v.init(s, localX, localZ, 3, 1, mode, isDesert);
    if (v.minY <= STRUCT_SEA_LEVEL || v.minY + 5 >= CHUNK_SY) return;
    v.groundExtra(0, 0); v.groundExtra(1, 0); v.groundExtra(2, 0);
    v.groundExtra(1, 1); v.groundExtra(1, -1);
    v.place(BLOCK_COBBLESTONE, 0, 1, -1, 0);
    v.place(BLOCK_FENCE, 0, 1, 0, 0);
    v.place(BLOCK_FENCE, 0, 1, 1, 0);
    v.place(BLOCK_FENCE, 0, 1, 2, 0);
    v.placeRaw(BLOCK_WOOL, 15, 1, 3, 0);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(0, 0, 1, 0), 0, 3, 0);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(2, 0, 1, 0), 2, 3, 0);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(1, 1, 1, 0), 1, 3, 1);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(1, -1, 1, 0), 1, 3, -1);
}

// ---------------------------------------------------------------------------
// 1.7.10 WoodHut (avx) — 4x5
// ---------------------------------------------------------------------------
void buildWoodHut(StructureSink* s, int localX, int localZ, int mode,
                  bool isDesert, Random& rng) {
    VillageComp v;
    v.init(s, localX, localZ, 4, 5, mode, isDesert);
    if (v.minY < 0 || v.minY + 7 >= CHUNK_SY) return;

    const bool isTall = rng.nextBoolean();
    const int tableX = rng.nextInt(3);

    v.fillSolid(1, 1, 1, 2, 4, 3, BLOCK_AIR, 0);
    v.fillSolid(0, 0, 0, 3, 0, 4, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 0, 1, 2, 0, 3, BLOCK_DIRT, 0);
    if (isTall) v.fillSolid(1, 4, 1, 2, 4, 3, BLOCK_LOG, LOG_OAK);
    else        v.fillSolid(1, 5, 1, 2, 5, 3, BLOCK_LOG, LOG_OAK);

    v.place(BLOCK_LOG, LOG_OAK, 1, 4, 0); v.place(BLOCK_LOG, LOG_OAK, 2, 4, 0);
    v.place(BLOCK_LOG, LOG_OAK, 1, 4, 4); v.place(BLOCK_LOG, LOG_OAK, 2, 4, 4);
    v.place(BLOCK_LOG, LOG_OAK, 0, 4, 1); v.place(BLOCK_LOG, LOG_OAK, 0, 4, 2); v.place(BLOCK_LOG, LOG_OAK, 0, 4, 3);
    v.place(BLOCK_LOG, LOG_OAK, 3, 4, 1); v.place(BLOCK_LOG, LOG_OAK, 3, 4, 2); v.place(BLOCK_LOG, LOG_OAK, 3, 4, 3);

    v.fillSolid(0, 1, 0, 0, 3, 0, BLOCK_LOG, LOG_OAK);
    v.fillSolid(3, 1, 0, 3, 3, 0, BLOCK_LOG, LOG_OAK);
    v.fillSolid(0, 1, 4, 0, 3, 4, BLOCK_LOG, LOG_OAK);
    v.fillSolid(3, 1, 4, 3, 3, 4, BLOCK_LOG, LOG_OAK);

    v.fillSolid(0, 1, 1, 0, 3, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(3, 1, 1, 3, 3, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 1, 0, 2, 3, 0, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 1, 4, 2, 3, 4, BLOCK_PLANKS, PLANK_OAK);
    v.place(BLOCK_GLASS_PANE, 0, 0, 2, 2);
    v.place(BLOCK_GLASS_PANE, 0, 3, 2, 2);

    if (tableX > 0) {
        v.place(BLOCK_FENCE, 0, tableX, 1, 3);
        v.placeRaw(BLOCK_CARPET, 12, tableX, 2, 3);
    }

    v.place(BLOCK_AIR, 0, 1, 1, 0);
    v.place(BLOCK_AIR, 0, 1, 2, 0);
    v.placeDoor(1, 1, 0);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 1, 0, -1);
    v.place(BLOCK_STAIRS_PLANKS, v.rotStair(3), 1, 4, -1);

    v.groundFootprint(4, 5, BLOCK_COBBLESTONE);
    v.groundExtra(1, -1);
    structureVillagerAt(s, v.worldX(2, 2), v.worldY(1), v.worldZ(2, 2), 0);
}

// ---------------------------------------------------------------------------
// 1.7.10 House4Garden (avw) — 5x5
// ---------------------------------------------------------------------------
void buildHouse4Garden(StructureSink* s, int localX, int localZ, int mode,
                       bool isDesert, Random& rng) {
    VillageComp v;
    v.init(s, localX, localZ, 5, 5, mode, isDesert);
    if (v.minY < 0 || v.minY + 7 >= CHUNK_SY) return;

    const bool hasTerrace = rng.nextBoolean();

    v.fillSolid(0, 0, 0, 4, 0, 4, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 4, 0, 4, 4, 4, BLOCK_LOG, LOG_OAK);
    v.fillSolid(1, 4, 1, 3, 4, 3, BLOCK_PLANKS, PLANK_OAK);

    for (int y = 1; y <= 3; y++) {
        v.place(BLOCK_COBBLESTONE, 0, 0, y, 0);
        v.place(BLOCK_COBBLESTONE, 0, 4, y, 0);
        v.place(BLOCK_COBBLESTONE, 0, 0, y, 4);
        v.place(BLOCK_COBBLESTONE, 0, 4, y, 4);
    }
    v.fillSolid(0, 1, 1, 0, 3, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(4, 1, 1, 4, 3, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 1, 4, 3, 3, 4, BLOCK_PLANKS, PLANK_OAK);

    v.place(BLOCK_GLASS_PANE, 0, 0, 2, 2);
    v.place(BLOCK_GLASS_PANE, 0, 2, 2, 4);
    v.place(BLOCK_GLASS_PANE, 0, 4, 2, 2);

    v.place(BLOCK_PLANKS, PLANK_OAK, 1, 1, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 1, 2, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 1, 3, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 2, 3, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 3, 3, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 3, 2, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 3, 1, 0);
    v.place(BLOCK_AIR, 0, 2, 1, 0);
    v.place(BLOCK_AIR, 0, 2, 2, 0);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 2, 0, -1);

    v.fillSolid(1, 1, 1, 3, 3, 3, BLOCK_AIR, 0);
    if (hasTerrace) {
        for (int lx = 0; lx <= 4; lx++) {
            v.place(BLOCK_FENCE, 0, lx, 5, 0);
            v.place(BLOCK_FENCE, 0, lx, 5, 4);
        }
        for (int lz = 1; lz <= 3; lz++) {
            v.place(BLOCK_FENCE, 0, 0, 5, lz);
            v.place(BLOCK_FENCE, 0, 4, 5, lz);
        }
        const unsigned char lad = v.rotDir25(3);
        for (int y = 1; y <= 4; y++) v.placeRaw(BLOCK_LADDER, lad, 3, y, 3);
    }

    v.placeRaw(BLOCK_TORCH, v.torchFacing(2, 1, 2, 0), 2, 3, 1);

    v.groundFootprint(5, 5, BLOCK_COBBLESTONE);
    v.groundExtra(2, -1);
    structureVillagerAt(s, v.worldX(2, 2), v.worldY(1), v.worldZ(2, 2), 0);
}

// ---------------------------------------------------------------------------
// 1.7.10 Library / House1 (avq) — 7x6 quadrant-safe footprint
// ---------------------------------------------------------------------------
void buildLibrary(StructureSink* s, int localX, int localZ, int mode, bool isDesert) {
    VillageComp v;
    v.init(s, localX, localZ, 7, 6, mode, isDesert);
    if (v.minY < 0 || v.minY + 9 >= CHUNK_SY) return;

    v.fillSolid(1, 1, 1, 5, 5, 4, BLOCK_AIR, 0);
    v.fillSolid(0, 0, 0, 6, 0, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 5, 0, 6, 5, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 6, 1, 6, 6, 4, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 7, 2, 6, 7, 3, BLOCK_COBBLESTONE, 0);

    const unsigned char stF = v.rotStair(3);
    const unsigned char stB = v.rotStair(2);
    for (int y = -1; y <= 2; y++)
    for (int x = 0; x <= 6; x++) {
        v.place(BLOCK_STAIRS_PLANKS, stF, x, 6 + y, y);
        v.place(BLOCK_STAIRS_PLANKS, stB, x, 6 + y, 5 - y);
    }

    v.fillSolid(0, 1, 0, 0, 1, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 1, 5, 6, 1, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(6, 1, 0, 6, 1, 4, BLOCK_COBBLESTONE, 0);
    v.fillSolid(2, 1, 0, 5, 1, 0, BLOCK_COBBLESTONE, 0);

    v.fillSolid(0, 2, 0, 0, 4, 0, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 2, 5, 0, 4, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(6, 2, 5, 6, 4, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(6, 2, 0, 6, 4, 0, BLOCK_COBBLESTONE, 0);

    v.fillSolid(0, 2, 1, 0, 4, 4, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 2, 5, 5, 4, 5, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(6, 2, 1, 6, 4, 4, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 2, 0, 5, 4, 0, BLOCK_PLANKS, PLANK_OAK);

    for (int x = 3; x <= 4; x++) { v.place(BLOCK_GLASS_PANE, 0, x, 2, 0); v.place(BLOCK_GLASS_PANE, 0, x, 3, 0); }
    for (int z = 2; z <= 3; z++) {
        v.place(BLOCK_GLASS_PANE, 0, 0, 2, z); v.place(BLOCK_GLASS_PANE, 0, 0, 3, z);
        v.place(BLOCK_GLASS_PANE, 0, 6, 2, z); v.place(BLOCK_GLASS_PANE, 0, 6, 3, z);
    }
    v.place(BLOCK_GLASS_PANE, 0, 2, 2, 5);
    v.place(BLOCK_GLASS_PANE, 0, 4, 2, 5);

    v.fillSolid(1, 4, 1, 5, 4, 1, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 4, 4, 5, 4, 4, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 3, 4, 5, 3, 4, BLOCK_BOOKSHELF, 0);
    v.place(BLOCK_PLANKS, PLANK_OAK, 5, 1, 4);
    v.place(BLOCK_STAIRS_PLANKS, v.rotStair(0), 5, 1, 3);
    const unsigned char benchSt = v.rotStair(3);
    for (int x = 2; x <= 4; x++) v.place(BLOCK_STAIRS_PLANKS, benchSt, x, 1, 4);

    v.place(BLOCK_FENCE, 0, 3, 1, 3); v.placeRaw(BLOCK_CARPET, 12, 3, 2, 3);
    v.place(BLOCK_CRAFTING_TABLE, 0, 5, 1, 1);

    v.place(BLOCK_AIR, 0, 1, 1, 0);
    v.place(BLOCK_AIR, 0, 1, 2, 0);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(2, 3, 2, 5), 2, 3, 4);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(4, 3, 4, 5), 4, 3, 4);
    v.placeDoor(1, 1, 0);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 1, 0, -1);

    v.groundFootprint(7, 6, BLOCK_COBBLESTONE);
    for (int x = 0; x <= 6; x++) {
        v.groundExtra(x, -1);
        v.groundExtra(x, 6);
    }
    structureVillagerAt(s, v.worldX(2, 2), v.worldY(1), v.worldZ(2, 2), 1);
}

// ---------------------------------------------------------------------------
// 1.7.10 Butcher / Hall (avv) — 7x11 (7x6 shop + 5x5 fenced rear pasture)
// ---------------------------------------------------------------------------
void buildButcher(StructureSink* s, int localX, int localZ, int mode, bool isDesert) {
    VillageComp v;
    v.init(s, localX, localZ, 7, 11, mode, isDesert);
    if (v.minY < 0 || v.minY + 9 >= CHUNK_SY) return;

    v.fillSolid(1, 1, 1, 5, 5, 4, BLOCK_AIR, 0);
    v.fillSolid(1, 1, 6, 6, 4, 10, BLOCK_AIR, 0);
    v.fillSolid(1, 0, 6, 6, 0, 10, BLOCK_DIRT, 0);
    v.place(BLOCK_COBBLESTONE, 0, 5, 0, 6);

    // Fenced rear pasture with 1-wide gate gap at (5, 1..2, 10) for road exit
    v.fillSolid(1, 1, 6, 1, 1, 10, BLOCK_FENCE, 0);
    v.fillSolid(6, 1, 6, 6, 1, 10, BLOCK_FENCE, 0);
    v.fillSolid(2, 1, 10, 4, 1, 10, BLOCK_FENCE, 0);
    v.place(BLOCK_COBBLESTONE, 0, 5, 0, 10);

    v.fillSolid(1, 0, 1, 5, 0, 4, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 0, 0, 0, 4, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(6, 0, 0, 6, 4, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 0, 0, 5, 1, 0, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 0, 5, 5, 1, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 2, 0, 5, 4, 0, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 2, 5, 5, 4, 5, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 2, 1, 0, 4, 4, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(6, 2, 1, 6, 4, 4, BLOCK_PLANKS, PLANK_OAK);

    v.fillSolid(0, 5, 1, 6, 5, 1, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 5, 4, 6, 5, 4, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 6, 2, 6, 6, 3, BLOCK_PLANKS, PLANK_OAK);
    v.place(BLOCK_PLANKS, PLANK_OAK, 0, 5, 2); v.place(BLOCK_PLANKS, PLANK_OAK, 0, 5, 3);
    v.place(BLOCK_PLANKS, PLANK_OAK, 6, 5, 2); v.place(BLOCK_PLANKS, PLANK_OAK, 6, 5, 3);

    const unsigned char stF = v.rotStair(3);
    const unsigned char stB = v.rotStair(2);
    for (int y = -1; y <= 2; y++)
    for (int x = 0; x <= 6; x++) {
        v.place(BLOCK_STAIRS_PLANKS, stF, x, 5 + y, y);
        v.place(BLOCK_STAIRS_PLANKS, stB, x, 5 + y, 5 - y);
    }

    v.place(BLOCK_LOG, LOG_OAK, 0, 2, 1); v.place(BLOCK_LOG, LOG_OAK, 0, 2, 4);
    v.place(BLOCK_LOG, LOG_OAK, 6, 2, 1); v.place(BLOCK_LOG, LOG_OAK, 6, 2, 4);
    v.place(BLOCK_GLASS_PANE, 0, 0, 2, 2); v.place(BLOCK_GLASS_PANE, 0, 0, 2, 3);
    v.place(BLOCK_GLASS_PANE, 0, 6, 2, 2); v.place(BLOCK_GLASS_PANE, 0, 6, 2, 3);
    v.place(BLOCK_GLASS_PANE, 0, 2, 2, 5); v.place(BLOCK_GLASS_PANE, 0, 3, 2, 5);
    v.place(BLOCK_GLASS_PANE, 0, 4, 2, 0);

    v.place(BLOCK_FENCE, 0, 2, 1, 3); v.placeRaw(BLOCK_CARPET, 12, 2, 2, 3);
    v.place(BLOCK_PLANKS, PLANK_OAK, 1, 1, 4);
    v.place(BLOCK_STAIRS_PLANKS, v.rotStair(3), 2, 1, 4);
    v.place(BLOCK_STAIRS_PLANKS, v.rotStair(1), 1, 1, 3);

    v.fillSolid(4, 0, 1, 5, 0, 3, BLOCK_DOUBLE_SLAB, DSLAB_STONE);
    v.place(BLOCK_DOUBLE_SLAB, DSLAB_STONE, 5, 1, 1);
    v.place(BLOCK_DOUBLE_SLAB, DSLAB_STONE, 5, 1, 2);

    // Front door (2,1,0) & rear door (5,1,5)
    v.place(BLOCK_AIR, 0, 2, 1, 0);
    v.place(BLOCK_AIR, 0, 2, 2, 0);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(2, 3, 2, 0), 2, 3, 1);
    v.placeDoor(2, 1, 0);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 2, 0, -1);

    v.place(BLOCK_AIR, 0, 5, 1, 5);
    v.place(BLOCK_AIR, 0, 5, 2, 5);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(5, 3, 5, 5), 5, 3, 4);
    v.placeDoor(5, 1, 5);

    for (int z = 0; z <= 5; z++)
    for (int x = 0; x <= 6; x++)
        v.fillDown(BLOCK_COBBLESTONE, 0, x, -1, z);
    for (int z = 6; z <= 10; z++)
    for (int x = 1; x <= 6; x++)
        v.fillDown(BLOCK_DIRT, 0, x, -1, z);
    for (int x = 0; x <= 6; x++) {
        v.groundExtra(x, -1);
        v.groundExtra(x, 6);
    }
    structureVillagerAt(s, v.worldX(3, 2), v.worldY(1), v.worldZ(3, 2), 4);
}

// ---------------------------------------------------------------------------
// 1.7.10 Blacksmith / House2 (avz) — 10x7 (exact 1:1 1.7.10)
// ---------------------------------------------------------------------------
void buildBlacksmith(StructureSink* s, int localX, int localZ, int mode,
                     bool isDesert, unsigned int worldSeed) {
    VillageComp v;
    v.init(s, localX, localZ, 10, 7, mode, isDesert);
    if (v.minY < 0 || v.minY + 7 >= CHUNK_SY) return;

    v.fillSolid(0, 1, 0, 9, 4, 6, BLOCK_AIR, 0);
    v.fillSolid(0, 0, 0, 9, 0, 6, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 4, 0, 9, 4, 6, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 5, 0, 9, 5, 6, BLOCK_SLAB, isDesert ? DSLAB_SAND : DSLAB_STONE);
    v.fillSolid(1, 5, 1, 8, 5, 5, BLOCK_AIR, 0);

    v.fillSolid(1, 1, 0, 2, 3, 0, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 1, 0, 0, 4, 0, BLOCK_LOG, LOG_OAK);
    v.fillSolid(3, 1, 0, 3, 4, 0, BLOCK_LOG, LOG_OAK);
    v.fillSolid(0, 1, 6, 0, 4, 6, BLOCK_LOG, LOG_OAK);
    v.place(BLOCK_PLANKS, PLANK_OAK, 3, 3, 1);
    v.fillSolid(3, 1, 2, 3, 3, 2, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(4, 1, 3, 5, 3, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 1, 1, 0, 3, 5, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 1, 6, 5, 3, 6, BLOCK_PLANKS, PLANK_OAK);

    v.fillSolid(5, 1, 0, 5, 3, 0, BLOCK_FENCE, 0);
    v.fillSolid(9, 1, 0, 9, 3, 0, BLOCK_FENCE, 0);

    v.fillSolid(6, 1, 4, 9, 4, 6, BLOCK_COBBLESTONE, 0);
    v.placeRaw(BLOCK_CALM_LAVA, 0, 7, 1, 5);
    v.placeRaw(BLOCK_CALM_LAVA, 0, 8, 1, 5);
    v.place(BLOCK_IRON_BARS, 0, 9, 2, 5);
    v.place(BLOCK_IRON_BARS, 0, 9, 2, 4);
    v.fillSolid(7, 2, 4, 8, 2, 5, BLOCK_AIR, 0);

    v.place(BLOCK_COBBLESTONE, 0, 6, 1, 3);
    const unsigned char fDir = v.rotDir25(3);
    v.placeRaw(BLOCK_FURNACE, fDir, 6, 2, 3);
    v.placeRaw(BLOCK_FURNACE, fDir, 6, 3, 3);
    v.placeRaw(BLOCK_DOUBLE_SLAB, DSLAB_STONE, 8, 1, 1);

    v.place(BLOCK_GLASS_PANE, 0, 0, 2, 2);
    v.place(BLOCK_GLASS_PANE, 0, 0, 2, 4);
    v.place(BLOCK_GLASS_PANE, 0, 2, 2, 6);
    v.place(BLOCK_GLASS_PANE, 0, 4, 2, 6);

    v.place(BLOCK_FENCE, 0, 2, 1, 4);
    v.placeRaw(BLOCK_CARPET, 12, 2, 2, 4);
    v.place(BLOCK_PLANKS, PLANK_OAK, 1, 1, 5);
    v.place(BLOCK_STAIRS_PLANKS, v.rotStair(3), 2, 1, 5);
    v.place(BLOCK_STAIRS_PLANKS, v.rotStair(1), 1, 1, 4);

    for (int x = 6; x <= 8; x++) {
        v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), x, 0, -1);
        v.groundExtra(x, -1);
    }

    {
        const int cx = v.worldX(5, 5), cy = v.worldY(1), cz = v.worldZ(5, 5);
        structurePut(s, cx, cy, cz, BLOCK_CHEST, v.rotDir25(3));
        structureLootAt(s, cx, cy, cz, STRUCT_LOOT_BLACKSMITH, worldSeed);
    }

    v.placeRaw(BLOCK_TORCH, v.torchFacing(1, 3, 0, 3), 1, 3, 3);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(7, 3, 7, 4), 7, 3, 3);

    v.groundFootprint(10, 7, BLOCK_COBBLESTONE);
    structureVillagerAt(s, v.worldX(6, 2), v.worldY(1), v.worldZ(6, 2), 3);
}

// ---------------------------------------------------------------------------
// 1.7.10 Church (avy) — 5x7 quadrant-safe bell tower + nave
// ---------------------------------------------------------------------------
void buildChurch(StructureSink* s, int localX, int localZ, int mode, bool isDesert) {
    VillageComp v;
    v.init(s, localX, localZ, 5, 7, mode, isDesert);
    if (v.minY < 0 || v.minY + 13 >= CHUNK_SY) return;

    v.fillSolid(1, 1, 1, 3, 3, 5, BLOCK_AIR, 0);
    v.fillSolid(1, 5, 1, 3, 9, 2, BLOCK_AIR, 0);

    v.fillSolid(1, 0, 0, 3, 0, 6, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 1, 0, 3, 10, 0, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 1, 1, 0, 10, 2, BLOCK_COBBLESTONE, 0);
    v.fillSolid(4, 1, 1, 4, 10, 2, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 0, 3, 0, 4, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(4, 0, 3, 4, 4, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 1, 6, 3, 4, 6, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 5, 3, 3, 10, 3, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 5, 4, 3, 5, 5, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 9, 0, 4, 9, 3, BLOCK_COBBLESTONE, 0);
    v.fillSolid(0, 4, 0, 4, 4, 3, BLOCK_COBBLESTONE, 0);

    v.place(BLOCK_COBBLESTONE, 0, 0, 11, 1);
    v.place(BLOCK_COBBLESTONE, 0, 4, 11, 1);
    v.place(BLOCK_COBBLESTONE, 0, 2, 11, 0);
    v.place(BLOCK_COBBLESTONE, 0, 2, 11, 3);

    // Stepped cobblestone altar inside nave
    v.place(BLOCK_COBBLESTONE, 0, 1, 1, 5);
    v.place(BLOCK_COBBLESTONE, 0, 2, 1, 5);
    v.place(BLOCK_COBBLESTONE, 0, 3, 1, 5);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 1, 1, 4);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 2, 1, 4);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 3, 1, 4);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(1), 1, 2, 5);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(0), 3, 2, 5);

    // Windows
    v.place(BLOCK_GLASS_PANE, 0, 0, 2, 2); v.place(BLOCK_GLASS_PANE, 0, 0, 3, 2);
    v.place(BLOCK_GLASS_PANE, 0, 4, 2, 2); v.place(BLOCK_GLASS_PANE, 0, 4, 3, 2);
    v.place(BLOCK_GLASS_PANE, 0, 0, 6, 1); v.place(BLOCK_GLASS_PANE, 0, 0, 7, 1);
    v.place(BLOCK_GLASS_PANE, 0, 4, 6, 1); v.place(BLOCK_GLASS_PANE, 0, 4, 7, 1);
    v.place(BLOCK_GLASS_PANE, 0, 2, 6, 0); v.place(BLOCK_GLASS_PANE, 0, 2, 7, 0);
    v.place(BLOCK_GLASS_PANE, 0, 2, 6, 3); v.place(BLOCK_GLASS_PANE, 0, 2, 7, 3);
    v.place(BLOCK_GLASS_PANE, 0, 0, 3, 4);
    v.place(BLOCK_GLASS_PANE, 0, 4, 3, 4);
    v.place(BLOCK_GLASS_PANE, 0, 2, 3, 6);

    v.placeRaw(BLOCK_TORCH, v.torchFacing(2, 5, 2, 6), 2, 4, 5);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(1, 4, 0, 4), 1, 4, 4);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(3, 4, 4, 4), 3, 4, 4);

    const unsigned char lad = v.rotDir25(4);
    for (int y = 1; y <= 8; y++) v.placeRaw(BLOCK_LADDER, lad, 3, y, 2);

    v.place(BLOCK_AIR, 0, 2, 1, 0);
    v.place(BLOCK_AIR, 0, 2, 2, 0);
    v.placeDoor(2, 1, 0);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 2, 0, -1);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 2, 4, -1);

    v.groundFootprint(5, 7, BLOCK_COBBLESTONE);
    v.groundExtra(2, -1);
    structureVillagerAt(s, v.worldX(2, 3), v.worldY(1), v.worldZ(2, 3), 2);
}

// ---------------------------------------------------------------------------
// 1.7.10 House3 (awc) — 7x7 L-shaped cross-gabled cobblestone/plank house
// ---------------------------------------------------------------------------
void buildHouse3(StructureSink* s, int localX, int localZ, int mode, bool isDesert) {
    VillageComp v;
    v.init(s, localX, localZ, 7, 7, mode, isDesert);
    if (v.minY < 0 || v.minY + 9 >= CHUNK_SY) return;

    // L-shaped interior: front wing (1..5, 1..3) + rear wing (3..5, 4..5)
    v.fillSolid(1, 1, 1, 5, 5, 3, BLOCK_AIR, 0);
    v.fillSolid(3, 1, 4, 5, 5, 5, BLOCK_AIR, 0);
    v.fillSolid(1, 0, 1, 5, 0, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(3, 0, 3, 5, 0, 5, BLOCK_PLANKS, PLANK_OAK);

    v.fillSolid(0, 0, 0, 0, 4, 4, BLOCK_COBBLESTONE, 0);
    v.fillSolid(6, 0, 0, 6, 4, 6, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 0, 0, 5, 2, 0, BLOCK_COBBLESTONE, 0);
    v.fillSolid(1, 0, 4, 2, 2, 4, BLOCK_COBBLESTONE, 0);
    v.fillSolid(2, 0, 5, 2, 4, 6, BLOCK_COBBLESTONE, 0);
    v.fillSolid(3, 0, 6, 5, 4, 6, BLOCK_COBBLESTONE, 0);

    v.fillSolid(1, 2, 0, 5, 4, 0, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(1, 2, 4, 2, 4, 4, BLOCK_PLANKS, PLANK_OAK);

    // Front gable deck & stairs
    v.fillSolid(0, 5, 1, 6, 5, 1, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 5, 3, 2, 5, 3, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(0, 6, 2, 6, 6, 2, BLOCK_PLANKS, PLANK_OAK);
    v.place(BLOCK_PLANKS, PLANK_OAK, 0, 5, 2);
    v.place(BLOCK_PLANKS, PLANK_OAK, 6, 5, 2);
    v.place(BLOCK_PLANKS, PLANK_OAK, 6, 5, 3);

    const unsigned char stF = v.rotStair(3);
    const unsigned char stB = v.rotStair(2);
    for (int y = -1; y <= 1; y++)
    for (int x = 0; x <= 6; x++) {
        v.place(BLOCK_STAIRS_PLANKS, stF, x, 5 + y, y);
        if ((y > -1 || x <= 1) && (y > 0 || x <= 2))
            v.place(BLOCK_STAIRS_PLANKS, stB, x, 5 + y, 4 - y);
    }
    for (int x = 0; x <= 2; x++) v.place(BLOCK_PLANKS, PLANK_OAK, x, 6, 2);

    // Rear cross-gable wing (x=2..6, z=3..6)
    v.fillSolid(3, 5, 4, 3, 5, 6, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(5, 5, 4, 5, 5, 6, BLOCK_PLANKS, PLANK_OAK);
    v.fillSolid(4, 6, 3, 4, 6, 6, BLOCK_PLANKS, PLANK_OAK);
    v.place(BLOCK_PLANKS, PLANK_OAK, 4, 5, 6);

    const unsigned char stL = v.rotStair(0);
    const unsigned char stR = v.rotStair(1);
    for (int z = 4; z <= 6; z++) {
        v.place(BLOCK_STAIRS_PLANKS, stL, 2, 5, z);
        v.place(BLOCK_STAIRS_PLANKS, stL, 3, 6, z);
        v.place(BLOCK_STAIRS_PLANKS, stR, 6, 5, z);
        v.place(BLOCK_STAIRS_PLANKS, stR, 5, 6, z);
    }
    v.place(BLOCK_PLANKS, PLANK_OAK, 4, 7, 2);
    v.place(BLOCK_STAIRS_PLANKS, stR, 5, 6, 3);
    v.place(BLOCK_STAIRS_PLANKS, stL, 3, 6, 3);

    // Log posts & glass pane windows
    v.place(BLOCK_LOG, LOG_OAK, 0, 2, 1); v.place(BLOCK_GLASS_PANE, 0, 0, 2, 2); v.place(BLOCK_LOG, LOG_OAK, 0, 2, 3);
    v.place(BLOCK_LOG, LOG_OAK, 3, 2, 0); v.place(BLOCK_GLASS_PANE, 0, 4, 2, 0); v.place(BLOCK_LOG, LOG_OAK, 5, 2, 0);
    v.place(BLOCK_LOG, LOG_OAK, 6, 2, 1); v.place(BLOCK_GLASS_PANE, 0, 6, 2, 2); v.place(BLOCK_LOG, LOG_OAK, 6, 2, 3);
    v.place(BLOCK_GLASS_PANE, 0, 6, 2, 5);
    v.place(BLOCK_GLASS_PANE, 0, 2, 2, 5);
    v.place(BLOCK_GLASS_PANE, 0, 4, 3, 6);

    v.place(BLOCK_AIR, 0, 2, 1, 0);
    v.place(BLOCK_AIR, 0, 2, 2, 0);
    v.placeRaw(BLOCK_TORCH, v.torchFacing(2, 3, 2, 0), 2, 3, 1);
    v.placeDoor(2, 1, 0);
    v.place(BLOCK_STAIRS_COBBLESTONE, v.rotStair(3), 2, 0, -1);

    for (int z = 0; z <= 4; z++)
    for (int x = 0; x <= 6; x++)
        v.fillDown(BLOCK_COBBLESTONE, 0, x, -1, z);
    for (int z = 4; z <= 6; z++)
    for (int x = 2; x <= 6; x++)
        v.fillDown(BLOCK_COBBLESTONE, 0, x, -1, z);
    for (int x = 0; x <= 6; x++) v.groundExtra(x, -1);
    v.groundExtra(0, 5);
    v.groundExtra(1, 5);
    structureVillagerAt(s, v.worldX(3, 2), v.worldY(1), v.worldZ(3, 2), 0);
}

// ---------------------------------------------------------------------------
// 1.7.10 Field1 (avr, 13x9) & Field2 (avs, 7x9)
// ---------------------------------------------------------------------------
unsigned char pickCrop1710(Random& rng) {
    int r = rng.nextInt(5);
    if (r == 0) return BLOCK_CARROTS;
    if (r == 1) return BLOCK_POTATOES;
    return BLOCK_WHEAT;
}

void buildField1(StructureSink* s, int localX, int localZ, int mode,
                 bool isDesert, Random& rng) {
    VillageComp v;
    v.init(s, localX, localZ, 13, 9, mode, isDesert);
    if (v.minY <= STRUCT_SEA_LEVEL || v.minY + 4 >= CHUNK_SY) return;

    const unsigned char cropA = pickCrop1710(rng);
    const unsigned char cropB = pickCrop1710(rng);
    const unsigned char cropC = pickCrop1710(rng);
    const unsigned char cropD = pickCrop1710(rng);

    v.fillSolid(0, 1, 0, 12, 4, 8, BLOCK_AIR, 0);
    v.fillSolid(1, 0, 1, 2, 0, 7, BLOCK_FARMLAND, 7);
    v.fillSolid(4, 0, 1, 5, 0, 7, BLOCK_FARMLAND, 7);
    v.fillSolid(7, 0, 1, 8, 0, 7, BLOCK_FARMLAND, 7);
    v.fillSolid(10, 0, 1, 11, 0, 7, BLOCK_FARMLAND, 7);

    v.fillSolid(0, 0, 0, 0, 0, 8, BLOCK_LOG, LOG_OAK);
    v.fillSolid(6, 0, 0, 6, 0, 8, BLOCK_LOG, LOG_OAK);
    v.fillSolid(12, 0, 0, 12, 0, 8, BLOCK_LOG, LOG_OAK);
    v.fillSolid(1, 0, 0, 11, 0, 0, BLOCK_LOG, LOG_OAK);
    v.fillSolid(1, 0, 8, 11, 0, 8, BLOCK_LOG, LOG_OAK);

    v.fillSolid(3, 0, 1, 3, 0, 7, BLOCK_CALM_WATER, 0);
    v.fillSolid(9, 0, 1, 9, 0, 7, BLOCK_CALM_WATER, 0);

    for (int z = 1; z <= 7; z++) {
        v.placeRaw(cropA, (unsigned char)(2 + rng.nextInt(6)), 1,  1, z);
        v.placeRaw(cropA, (unsigned char)(2 + rng.nextInt(6)), 2,  1, z);
        v.placeRaw(cropB, (unsigned char)(2 + rng.nextInt(6)), 4,  1, z);
        v.placeRaw(cropB, (unsigned char)(2 + rng.nextInt(6)), 5,  1, z);
        v.placeRaw(cropC, (unsigned char)(2 + rng.nextInt(6)), 7,  1, z);
        v.placeRaw(cropC, (unsigned char)(2 + rng.nextInt(6)), 8,  1, z);
        v.placeRaw(cropD, (unsigned char)(2 + rng.nextInt(6)), 10, 1, z);
        v.placeRaw(cropD, (unsigned char)(2 + rng.nextInt(6)), 11, 1, z);
    }

    v.groundFootprint(13, 9, BLOCK_DIRT);
}

void buildField2(StructureSink* s, int localX, int localZ, int mode,
                 bool isDesert, Random& rng) {
    VillageComp v;
    v.init(s, localX, localZ, 7, 9, mode, isDesert);
    if (v.minY <= STRUCT_SEA_LEVEL || v.minY + 4 >= CHUNK_SY) return;

    const unsigned char cropA = pickCrop1710(rng);
    const unsigned char cropB = pickCrop1710(rng);

    v.fillSolid(0, 1, 0, 6, 4, 8, BLOCK_AIR, 0);
    v.fillSolid(1, 0, 1, 2, 0, 7, BLOCK_FARMLAND, 7);
    v.fillSolid(4, 0, 1, 5, 0, 7, BLOCK_FARMLAND, 7);

    v.fillSolid(0, 0, 0, 0, 0, 8, BLOCK_LOG, LOG_OAK);
    v.fillSolid(6, 0, 0, 6, 0, 8, BLOCK_LOG, LOG_OAK);
    v.fillSolid(1, 0, 0, 5, 0, 0, BLOCK_LOG, LOG_OAK);
    v.fillSolid(1, 0, 8, 5, 0, 8, BLOCK_LOG, LOG_OAK);

    v.fillSolid(3, 0, 1, 3, 0, 7, BLOCK_CALM_WATER, 0);

    for (int z = 1; z <= 7; z++) {
        v.placeRaw(cropA, (unsigned char)(2 + rng.nextInt(6)), 1, 1, z);
        v.placeRaw(cropA, (unsigned char)(2 + rng.nextInt(6)), 2, 1, z);
        v.placeRaw(cropB, (unsigned char)(2 + rng.nextInt(6)), 4, 1, z);
        v.placeRaw(cropB, (unsigned char)(2 + rng.nextInt(6)), 5, 1, z);
    }

    v.groundFootprint(7, 9, BLOCK_DIRT);
}

// ---------------------------------------------------------------------------
// Helper to place any 7x7-quadrant piece (Church, Library, House3, House4Garden, WoodHut)
// strictly inside [qX..qX+6] x [qZ..qZ+6] with automatic gravel link to road.
// ---------------------------------------------------------------------------
void placeQuadPiece(StructureSink* s, int qx, int qz, int mode, int kind,
                    bool isDesert, Random& rng) {
    const int bx = qx ? 9 : 0;
    const int bz = qz ? 9 : 0;
    int px = bx, pz = bz, stepX = 0, stepZ = 0;

    if (kind == 0) { // Library 7x6
        if (mode == 1)      { px = bx + 1; pz = bz;     stepX = bx + 7; stepZ = bz + 1; }
        else if (mode == 3) { px = bx;     pz = bz;     stepX = bx - 1; stepZ = bz + 1; }
        else if (mode == 2) { px = bx;     pz = bz + 1; stepX = bx + 1; stepZ = bz + 7; }
        else                { px = bx;     pz = bz;     stepX = bx + 1; stepZ = bz - 1; }
        buildLibrary(s, px, pz, mode, isDesert);
    } else if (kind == 1) { // Church 5x7
        if (mode == 1)      { px = bx; pz = bz + 1; stepX = bx + 7; stepZ = bz + 3; }
        else if (mode == 3) { px = bx; pz = bz + 1; stepX = bx - 1; stepZ = bz + 3; }
        else if (mode == 2) { px = bx + 1; pz = bz; stepX = bx + 3; stepZ = bz + 7; }
        else                { px = bx + 1; pz = bz; stepX = bx + 3; stepZ = bz - 1; }
        buildChurch(s, px, pz, mode, isDesert);
    } else if (kind == 2) { // House3 7x7
        if (mode == 1)      { stepX = bx + 7; stepZ = bz + 2; }
        else if (mode == 3) { stepX = bx - 1; stepZ = bz + 2; }
        else if (mode == 2) { stepX = bx + 2; stepZ = bz + 7; }
        else                { stepX = bx + 2; stepZ = bz - 1; }
        buildHouse3(s, bx, bz, mode, isDesert);
    } else if (kind == 3) { // House4Garden 5x5
        px = bx + 1; pz = bz + 1;
        if (mode == 1)      { stepX = bx + 6; stepZ = bz + 3; }
        else if (mode == 3) { stepX = bx;     stepZ = bz + 3; }
        else if (mode == 2) { stepX = bx + 3; stepZ = bz + 6; }
        else                { stepX = bx + 3; stepZ = bz; }
        buildHouse4Garden(s, px, pz, mode, isDesert, rng);
    } else { // WoodHut 4x5
        px = bx + 1; pz = bz + 1;
        if (mode == 1)      { stepX = bx + 6; stepZ = bz + 2; }
        else if (mode == 3) { stepX = bx;     stepZ = bz + 2; }
        else if (mode == 2) { stepX = bx + 2; stepZ = bz + 6; }
        else                { stepX = bx + 2; stepZ = bz; }
        buildWoodHut(s, px, pz, mode, isDesert, rng);
    }

    // Connect step column to the chunk road (7..8)
    if (mode == 1)      linkGravelSpan(s, stepX, stepZ, 7, stepZ, isDesert);
    else if (mode == 3) linkGravelSpan(s, 8, stepZ, stepX, stepZ, isDesert);
    else if (mode == 2) linkGravelSpan(s, stepX, stepZ, stepX, 7, isDesert);
    else                linkGravelSpan(s, stepX, 8, stepX, stepZ, isDesert);
}

// ---------------------------------------------------------------------------
// Pinwheel Village Chunk Population
// ---------------------------------------------------------------------------
enum {
    V_ARM_BLACKSMITH = 0,
    V_ARM_LIBRARY    = 1,
    V_ARM_CHURCH     = 2,
    V_ARM_FIELD2     = 3
};

enum {
    V_COR_HOUSE3     = 0,
    V_COR_BUTCHER    = 1,
    V_COR_FIELD1     = 2,
    V_COR_BLACKSMITH = 3,
    V_COR_CHURCH     = 4
};

void populateArmChunk(StructureSink* s, int dcx, int dcz, int armIdx,
                      unsigned int worldSeed, unsigned int unitSeed,
                      bool isDesert, int bigKind, bool forceBothQuads) {
    Random rng((long)unitSeed);

    if (dcx == 1 && dcz == 0) {
        if (bigKind == V_ARM_BLACKSMITH) {
            buildBlacksmith(s, 0, 3, 1, isDesert, worldSeed);
        } else if (bigKind == V_ARM_FIELD2) {
            buildField2(s, 0, 3, 0, isDesert, rng);
        } else if (bigKind == V_ARM_LIBRARY) {
            placeQuadPiece(s, 0, 0, 1, 0, isDesert, rng);
            placeQuadPiece(s, 0, 1, 1, 2, isDesert, rng);
        } else {
            placeQuadPiece(s, 0, 0, 1, 1, isDesert, rng);
            placeQuadPiece(s, 0, 1, 1, 3, isDesert, rng);
        }
        if (forceBothQuads || rng.nextInt(3) != 0)
            placeQuadPiece(s, 1, 0, 3, rng.nextInt(2) ? 3 : 4, isDesert, rng);
        else
            buildTorch(s, 10, 4, 0, isDesert);
        if (rng.nextInt(2) == 0)
            placeQuadPiece(s, 1, 1, 3, rng.nextInt(2) ? 4 : 3, isDesert, rng);
        else
            buildTorch(s, 10, 10, 0, isDesert);
    } else if (dcx == 2 && dcz == 1) {
        if (bigKind == V_ARM_BLACKSMITH) {
            buildBlacksmith(s, 3, 0, 2, isDesert, worldSeed);
        } else if (bigKind == V_ARM_FIELD2) {
            buildField2(s, 3, 0, 1, isDesert, rng);
        } else if (bigKind == V_ARM_LIBRARY) {
            placeQuadPiece(s, 0, 0, 2, 0, isDesert, rng);
            placeQuadPiece(s, 1, 0, 2, 2, isDesert, rng);
        } else {
            placeQuadPiece(s, 0, 0, 2, 1, isDesert, rng);
            placeQuadPiece(s, 1, 0, 2, 3, isDesert, rng);
        }
        if (forceBothQuads || rng.nextInt(3) != 0)
            placeQuadPiece(s, 0, 1, 0, rng.nextInt(2) ? 3 : 4, isDesert, rng);
        else
            buildTorch(s, 3, 10, 0, isDesert);
        if (rng.nextInt(2) == 0)
            placeQuadPiece(s, 1, 1, 0, rng.nextInt(2) ? 4 : 3, isDesert, rng);
        else
            buildTorch(s, 10, 10, 0, isDesert);
    } else if (dcx == 1 && dcz == 2) {
        if (bigKind == V_ARM_BLACKSMITH) {
            buildBlacksmith(s, 9, 3, 3, isDesert, worldSeed);
        } else if (bigKind == V_ARM_FIELD2) {
            buildField2(s, 9, 3, 0, isDesert, rng);
        } else if (bigKind == V_ARM_LIBRARY) {
            placeQuadPiece(s, 1, 0, 3, 0, isDesert, rng);
            placeQuadPiece(s, 1, 1, 3, 2, isDesert, rng);
        } else {
            placeQuadPiece(s, 1, 0, 3, 1, isDesert, rng);
            placeQuadPiece(s, 1, 1, 3, 3, isDesert, rng);
        }
        if (forceBothQuads || rng.nextInt(3) != 0)
            placeQuadPiece(s, 0, 0, 1, rng.nextInt(2) ? 3 : 4, isDesert, rng);
        else
            buildTorch(s, 3, 4, 0, isDesert);
        if (rng.nextInt(2) == 0)
            placeQuadPiece(s, 0, 1, 1, rng.nextInt(2) ? 4 : 3, isDesert, rng);
        else
            buildTorch(s, 3, 10, 0, isDesert);
    } else if (dcx == 0 && dcz == 1) {
        if (bigKind == V_ARM_BLACKSMITH) {
            buildBlacksmith(s, 3, 9, 0, isDesert, worldSeed);
        } else if (bigKind == V_ARM_FIELD2) {
            buildField2(s, 3, 9, 1, isDesert, rng);
        } else if (bigKind == V_ARM_LIBRARY) {
            placeQuadPiece(s, 0, 1, 0, 0, isDesert, rng);
            placeQuadPiece(s, 1, 1, 0, 2, isDesert, rng);
        } else {
            placeQuadPiece(s, 0, 1, 0, 1, isDesert, rng);
            placeQuadPiece(s, 1, 1, 0, 3, isDesert, rng);
        }
        if (forceBothQuads || rng.nextInt(3) != 0)
            placeQuadPiece(s, 0, 0, 2, rng.nextInt(2) ? 3 : 4, isDesert, rng);
        else
            buildTorch(s, 3, 4, 0, isDesert);
        if (rng.nextInt(2) == 0)
            placeQuadPiece(s, 1, 0, 2, rng.nextInt(2) ? 4 : 3, isDesert, rng);
        else
            buildTorch(s, 10, 4, 0, isDesert);
    }
    (void)armIdx;
}

void populateCornerChunk(StructureSink* s, int dcx, int dcz,
                         unsigned int worldSeed, unsigned int unitSeed,
                         bool isDesert, int corKind) {
    Random rng((long)unitSeed);

    if (dcx == 2 && dcz == 0) {
        if (corKind == V_COR_HOUSE3) {
            placeQuadPiece(s, 1, 0, 3, 2, isDesert, rng);
            linkGravelSpan(s, 3, 7, 8, 7, isDesert);
            linkGravelSpan(s, 8, 2, 8, 7, isDesert);
        } else if (corKind == V_COR_BUTCHER) {
            // Shop at x=9..15, z=1..6 (inside 9..15 x 0..6), pasture x=9..15, z=7..11
            buildButcher(s, 9, 1, 3, isDesert);
            linkGravelSpan(s, 8, 3, 8, 7, isDesert);
            linkGravelSpan(s, 3, 7, 8, 7, isDesert);
            // Back gate at (14, 11) -> gravel around back to road
            linkGravelSpan(s, 14, 11, 14, 13, isDesert);
            linkGravelSpan(s, 3, 13, 14, 13, isDesert);
            linkGravelSpan(s, 3, 8, 3, 13, isDesert);
        } else if (corKind == V_COR_FIELD1) {
            buildField1(s, 5, 2, 1, isDesert, rng);
        } else if (corKind == V_COR_BLACKSMITH) {
            buildBlacksmith(s, 5, 3, 3, isDesert, worldSeed);
            linkGravelSpan(s, 3, 7, 4, 11, isDesert);
        } else {
            placeQuadPiece(s, 1, 0, 3, 1, isDesert, rng);
            linkGravelSpan(s, 3, 7, 8, 7, isDesert);
            linkGravelSpan(s, 8, 4, 8, 7, isDesert);
        }
    } else if (dcx == 2 && dcz == 2) {
        if (corKind == V_COR_HOUSE3) {
            placeQuadPiece(s, 1, 1, 0, 2, isDesert, rng);
            linkGravelSpan(s, 7, 3, 7, 8, isDesert);
            linkGravelSpan(s, 7, 8, 11, 8, isDesert);
        } else if (corKind == V_COR_BUTCHER) {
            // Shop at x=9..14, z=9..15 (mode=1: lz=0 at x=14), pasture x=4..8, z=9..15
            buildButcher(s, 4, 9, 1, isDesert);
            linkGravelSpan(s, 15, 11, 15, 11, isDesert);
            linkGravelSpan(s, 8, 3, 15, 3, isDesert);
            linkGravelSpan(s, 15, 3, 15, 11, isDesert);
            linkGravelSpan(s, 3, 14, 3, 3, isDesert);
            linkGravelSpan(s, 3, 3, 7, 3, isDesert);
        } else if (corKind == V_COR_FIELD1) {
            buildField1(s, 1, 5, 0, isDesert, rng);
        } else if (corKind == V_COR_BLACKSMITH) {
            buildBlacksmith(s, 3, 5, 0, isDesert, worldSeed);
            linkGravelSpan(s, 7, 3, 11, 4, isDesert);
        } else {
            placeQuadPiece(s, 1, 1, 0, 1, isDesert, rng);
            linkGravelSpan(s, 7, 3, 7, 8, isDesert);
            linkGravelSpan(s, 7, 8, 12, 8, isDesert);
        }
    } else if (dcx == 0 && dcz == 2) {
        if (corKind == V_COR_HOUSE3) {
            placeQuadPiece(s, 0, 1, 1, 2, isDesert, rng);
            linkGravelSpan(s, 7, 7, 12, 7, isDesert);
            linkGravelSpan(s, 7, 7, 7, 11, isDesert);
        } else if (corKind == V_COR_BUTCHER) {
            // Shop at x=1..6, z=9..15 (mode=3: door at x=1), pasture x=7..11, z=9..15
            buildButcher(s, 1, 9, 3, isDesert);
            linkGravelSpan(s, 0, 11, 0, 15, isDesert);
            linkGravelSpan(s, 0, 7, 12, 7, isDesert);
            linkGravelSpan(s, 0, 7, 0, 11, isDesert);
            linkGravelSpan(s, 12, 8, 12, 14, isDesert);
        } else if (corKind == V_COR_FIELD1) {
            buildField1(s, 2, 2, 1, isDesert, rng);
        } else if (corKind == V_COR_BLACKSMITH) {
            buildBlacksmith(s, 4, 3, 1, isDesert, worldSeed);
            linkGravelSpan(s, 11, 7, 12, 11, isDesert);
        } else {
            placeQuadPiece(s, 0, 1, 1, 1, isDesert, rng);
            linkGravelSpan(s, 7, 7, 12, 7, isDesert);
            linkGravelSpan(s, 7, 7, 7, 12, isDesert);
        }
    } else if (dcx == 0 && dcz == 0) {
        if (corKind == V_COR_HOUSE3) {
            placeQuadPiece(s, 0, 0, 2, 2, isDesert, rng);
            linkGravelSpan(s, 7, 7, 7, 12, isDesert);
            linkGravelSpan(s, 2, 7, 7, 7, isDesert);
        } else if (corKind == V_COR_BUTCHER) {
            // Shop at x=0..6, z=1..6 (mode=0: door at z=1), pasture x=0..6, z=7..11
            buildButcher(s, 0, 1, 0, isDesert);
            linkGravelSpan(s, 2, 0, 7, 0, isDesert);
            linkGravelSpan(s, 7, 0, 7, 12, isDesert);
            linkGravelSpan(s, 5, 12, 7, 12, isDesert);
        } else if (corKind == V_COR_FIELD1) {
            buildField1(s, 1, 2, 0, isDesert, rng);
        } else if (corKind == V_COR_BLACKSMITH) {
            buildBlacksmith(s, 3, 4, 2, isDesert, worldSeed);
            linkGravelSpan(s, 7, 11, 11, 12, isDesert);
        } else {
            placeQuadPiece(s, 0, 0, 2, 1, isDesert, rng);
            linkGravelSpan(s, 7, 7, 7, 12, isDesert);
            linkGravelSpan(s, 3, 7, 7, 7, isDesert);
        }
    }
}

struct VillagePlan {
    int armKind[4];
    int corKind[4];
    bool corEnabled[4];
};

void buildPlan(VillagePlan* p, unsigned int worldSeed, int cellX, int cellZ) {
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_PLAN, cellX, cellZ));
    int arms[4] = { V_ARM_BLACKSMITH, V_ARM_LIBRARY, V_ARM_CHURCH, V_ARM_FIELD2 };
    for (int i = 3; i > 0; i--) {
        int j = rng.nextInt(i + 1);
        int t = arms[i]; arms[i] = arms[j]; arms[j] = t;
    }
    for (int i = 0; i < 4; i++) p->armKind[i] = arms[i];

    int cors[4] = { V_COR_HOUSE3, V_COR_BUTCHER, V_COR_FIELD1,
                    (rng.nextInt(2) == 0 ? V_COR_HOUSE3 : V_COR_BUTCHER) };
    for (int i = 3; i > 0; i--) {
        int j = rng.nextInt(i + 1);
        int t = cors[i]; cors[i] = cors[j]; cors[j] = t;
    }
    for (int i = 0; i < 4; i++) {
        p->corKind[i] = cors[i];
        p->corEnabled[i] = (i < 3) || (rng.nextInt(3) != 0);
    }
}

} // namespace

void structureVillageCellOrigin(unsigned int worldSeed, int cellX, int cellZ,
                                int* outChunkX, int* outChunkZ) {
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE, cellX, cellZ));
    const int span = VILLAGE_CELL_CHUNKS - VILLAGE_MIN_DIST; // 32 - 8 = 24
    const int ox = rng.nextInt(span > 0 ? span : 1);
    const int oz = rng.nextInt(span > 0 ? span : 1);
    if (outChunkX) *outChunkX = cellX * VILLAGE_CELL_CHUNKS + ox;
    if (outChunkZ) *outChunkZ = cellZ * VILLAGE_CELL_CHUNKS + oz;
}

void structureVillagePart(StructureSink& s, unsigned int worldSeed, int cellX, int chunkZCell) {
    int baseX = 0, baseZ = 0;
    structureVillageCellOrigin(worldSeed, cellX, chunkZCell, &baseX, &baseZ);
    const int dcx = s.chunkX - baseX, dcz = s.chunkZ - baseZ;
    if (dcx < 0 || dcx > 2 || dcz < 0 || dcz > 2) return;

    bool isDesert = false;
    if (!chunkSurfaceKind(s, &isDesert)) { g_structureSkipped++; return; }

    villagePaths(&s, dcx, dcz, isDesert);
    if (dcx == 1 && dcz == 1) {
        buildWell(&s, isDesert);
        return;
    }

    VillagePlan plan;
    buildPlan(&plan, worldSeed, cellX, chunkZCell);

    int armIdx = -1;
    if      (dcx == 1 && dcz == 0) armIdx = 0;
    else if (dcx == 2 && dcz == 1) armIdx = 1;
    else if (dcx == 1 && dcz == 2) armIdx = 2;
    else if (dcx == 0 && dcz == 1) armIdx = 3;

    if (armIdx >= 0) {
        const unsigned int unitSeed =
            structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_CELL,
                             cellX * 977 + armIdx * 31 + 7, chunkZCell * 613 + armIdx);
        populateArmChunk(&s, dcx, dcz, armIdx, worldSeed, unitSeed,
                         isDesert, plan.armKind[armIdx], armIdx < 2);
        return;
    }

    int corIdx = -1;
    if      (dcx == 2 && dcz == 0) corIdx = 0;
    else if (dcx == 2 && dcz == 2) corIdx = 1;
    else if (dcx == 0 && dcz == 2) corIdx = 2;
    else if (dcx == 0 && dcz == 0) corIdx = 3;

    if (corIdx >= 0 && plan.corEnabled[corIdx]) {
        const unsigned int unitSeed =
            structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_CELL,
                             cellX * 977 + (corIdx + 4) * 31 + 7, chunkZCell * 613 + corIdx + 4);
        populateCornerChunk(&s, dcx, dcz, worldSeed, unitSeed,
                            isDesert, plan.corKind[corIdx]);
    }
}
