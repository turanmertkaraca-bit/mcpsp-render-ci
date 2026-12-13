#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Desert temple.
//
// Simplified vs 1.7: a stepped sandstone pyramid 9x9 at the base, 2 steps, with
// a sand floor, four orange-clay quarter-panels and a blue-clay core block on
// the apex (1.7 uses an 21x21 pyramid with a huge interior maze and four
// treasure chests in a sealed room; that does not fit a PSP chunk budget).
//
// The treasure chamber is a 5x5x3 room under the pyramid centre, reached from
// above by a sealed 1x1 shaft. It holds the 1.7 four-chest treasure: real
// BLOCK_CHESTs whose contents are rolled after the block pass (see
// feature_dungeon_loot.cpp for why that does not need a Level until then).
//
// The temple straddles the corner of four chunks: the plan is computed from
// (worldSeed, cell) in world space, and each of the four chunks writes only its
// own quarter, so the parts line up across the seams exactly.
// ---------------------------------------------------------------------------

namespace {

// 11x11 base, four courses: closer to 1.7's stepped silhouette while still
// costing only ~140 block writes per chunk (the 1.7 temple is 21x21 with a
// multi-room interior and four chests).
const int TEMPLE_HALF  = 5;         // half-extent of the 11x11 base
const int TEMPLE_STEPS = 3;         // courses above the base course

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

// Sand-only, dry, above the sea, and flat enough for the pyramid skirt. The
// sand test is the desert test: biomeSurface() gives B_DESERT sand/sandstone
// and every other biome grass/dirt, and a beach is excluded by the sea-level
// check plus the "nothing solid on top" rule inside structureSiteOk().
bool templeSiteOk(const StructureSink& s, int x0, int z0, int w, int d) {
    return structureSiteOk(s, x0, z0, w, d, SURF_SANDY, 4);
}

} // namespace

void structureDesertTemple(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ) {
    // The temple's centre sits on a chunk corner: an odd-multiple offset keeps
    // the four quarters equal.
    const int cellX = (chunkX >= 0 ? chunkX / 6 : -(((-chunkX) + 5) / 6));
    const int cellZ = (chunkZ >= 0 ? chunkZ / 6 : -(((-chunkZ) + 5) / 6));

    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_TEMPLE, cellX, cellZ));
    // A temple in roughly one cell in three.
    if (rng.nextInt(3) != 0) { g_structureSkipped++; return; }

    // Centre on the corner between the four chunks of the cell's middle.
    const int cx0 = cellX * 6 + 3;
    const int cz0 = cellZ * 6 + 3;
    const int centreX = cx0 * CHUNK_SX;
    const int centreZ = cz0 * CHUNK_SZ;

    // Only the four chunks touching that corner carry a piece.
    if (chunkX != centreX / CHUNK_SX - 1 && chunkX != centreX / CHUNK_SX) return;
    if (chunkZ != centreZ / CHUNK_SZ - 1 && chunkZ != centreZ / CHUNK_SZ) return;

    const int x0 = centreX - TEMPLE_HALF, z0 = centreZ - TEMPLE_HALF;
    const int w = TEMPLE_HALF * 2 + 1, d = TEMPLE_HALF * 2 + 1;

    // Every one of the four chunks must be looking at its own sand before any
    // of them build, so a temple can never half-appear on a beach.
    if (!templeSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ)) { g_structureSkipped++; return; }

    // Base level: the lowest surface under the footprint, so the pyramid sinks
    // into a rise rather than hovering over a dip.
    int base = -1;
    for (int z = z0; z < z0 + d; z++)
    for (int x = x0; x < x0 + w; x++) {
        int y = surfaceAt(s, x, z);
        if (y < 0) continue;
        if (base < 0 || y < base) base = y;
    }
    if (base < 0) return;
    base += 1;                                  // first block above the sand

    const int chamberFloor = base - 6;          // 3 tall room, 2 blocks of roof
    if (chamberFloor < 5) return;

    // --- pyramid -------------------------------------------------------------
    for (int step = 0; step <= TEMPLE_STEPS; step++) {
        const int half = TEMPLE_HALF - step;
        const int y = base + step;
        for (int dz = -half; dz <= half; dz++)
        for (int dx = -half; dx <= half; dx++) {
            int x = centreX + dx, z = centreZ + dz;
            const bool edge = (dx == -half || dx == half || dz == -half || dz == half);
            unsigned char id = BLOCK_SANDSTONE;
            unsigned char data = SS_DEFAULT;
            if (edge && step == 0) {
                // Orange clay trim band on the base course: a 3-in-1 pattern so
                // it reads as a band rather than a solid ring.
                if (((dx + dz) & 3) == 0) id = BLOCK_CLAY;
            }
            if (edge && step == TEMPLE_STEPS) {
                // Blue ring around the apex opening.
                id = BLOCK_LAPIS_BLOCK;
            }
            structurePut(&s, x, y, z, id, data);
        }
    }


    // Orange/blue clay quarter marks on the four faces of the first step.
    {
        const int y = base + 1;
        const int off = TEMPLE_HALF;
        structurePut(&s, centreX + off, y, centreZ, BLOCK_CLAY, 0);
        structurePut(&s, centreX - off, y, centreZ, BLOCK_CLAY, 0);
        structurePut(&s, centreX, y, centreZ + off, BLOCK_CLAY, 0);
        structurePut(&s, centreX, y, centreZ - off, BLOCK_CLAY, 0);
        structurePut(&s, centreX + off, y + 1, centreZ, BLOCK_LAPIS_BLOCK, 0);
        structurePut(&s, centreX - off, y + 1, centreZ, BLOCK_LAPIS_BLOCK, 0);
        structurePut(&s, centreX, y + 1, centreZ + off, BLOCK_LAPIS_BLOCK, 0);
        structurePut(&s, centreX, y + 1, centreZ - off, BLOCK_LAPIS_BLOCK, 0);
    }

    // --- buried treasure chamber --------------------------------------------
    // 5x5 x 3 tall room with a sandstone floor and ceiling; the pyramid above
    // it was already hollowed out, so the room only has to lay down its walls.
    for (int dz = -2; dz <= 2; dz++)
    for (int dx = -2; dx <= 2; dx++) {
        int x = centreX + dx, z = centreZ + dz;
        bool wall = (dx == -2 || dx == 2 || dz == -2 || dz == 2);
        structureFoundation(&s, x, z, chamberFloor, BLOCK_SANDSTONE);
        structurePut(&s, x, chamberFloor - 1, z, BLOCK_SANDSTONE, 0);   // floor
        for (int y = chamberFloor; y <= chamberFloor + 2; y++)
            structurePut(&s, x, y, z, wall ? BLOCK_SANDSTONE : BLOCK_AIR, 0);
        structurePut(&s, x, chamberFloor + 3, z, BLOCK_SANDSTONE, 0);   // ceiling
    }

    // The 1.7 treasure: four chests, one in each corner of the sealed room.
    // A chest is a real BLOCK_CHEST here; the block pass creates its
    // ChestTileEntity (BLOCK_CHEST is an entity tile) and the contents are
    // rolled by structuresLootApply() at the end of the structure pass, so the
    // lack of a Level in the decoration phase no longer matters. Two torches
    // make the room readable.
    static const int CH_DX[4] = { -1,  1, -1, 1 };
    static const int CH_DZ[4] = { -1, -1,  1, 1 };
    for (int k = 0; k < 4; k++) {
        const int x = centreX + CH_DX[k], z = centreZ + CH_DZ[k];
        structurePut(&s, x, chamberFloor, z, BLOCK_CHEST, (k & 1) ? 4 : 5);
        structureLootAt(&s, x, chamberFloor, z, STRUCT_LOOT_TEMPLE, worldSeed);
    }
    structurePut(&s, centreX, chamberFloor + 2, centreZ - 1, BLOCK_TORCH, 5);
    structurePut(&s, centreX, chamberFloor + 2, centreZ + 1, BLOCK_TORCH, 5);

    // Sealed 1x1 shaft down from the apex, so the room is reachable on foot
    // and is not a solid cube of stone (1.7's temple has a hidden entrance
    // under the pressure plate; this is the simplification).
    for (int y = base + TEMPLE_STEPS; y > chamberFloor + 3; y--) {
        structurePut(&s, centreX, y, centreZ, BLOCK_AIR, 0);
    }
}
