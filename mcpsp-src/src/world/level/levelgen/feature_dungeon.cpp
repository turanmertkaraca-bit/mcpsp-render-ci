#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Dungeon.
//
// Simplified vs 1.7: a single 7x7x4 mossy-cobblestone room carved out of solid
// stone below y=40, with a spawner placeholder in the middle and two treasure
// chests. 1.7 dungeons are 7x7x4 too and are sealed (no entrance), so that
// part is faithful; what is missing is the random floor/wall block mix, the
// cobble stair-and-air bubble that the room carves out, and the actual
// MobSpawner tile entity -- this port has no spawner block id or spawner
// TileEntity, so BLOCK_COBWEB still marks the spot (reported).
//
// The chests are real BLOCK_CHESTs with real loot. The decoration phase has no
// Level, but it does not need one: BLOCK_CHEST is an entity tile, so writing
// the block creates its ChestTileEntity, and the contents are rolled and added
// afterwards by structuresLootApply() from the same pass.
//
// Whole room inside one chunk on purpose: 1.7 dungeons are 1-chunk structures
// and keeping them that way means the room can never half-generate on a chunk
// boundary and can never need a neighbour chunk to be resident.
// ---------------------------------------------------------------------------

namespace {

const int DUNGEON_HALF   = 3;        // 7x7
const int DUNGEON_HEIGHT = 4;        // 4 tall interior
const int DUNGEON_MAX_Y  = 40;       // generated strictly below y=40

} // namespace

void structureDungeon(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ) {
    // One candidate per 9x9 chunks; must be wholly inside this chunk.
    const int cellX = (chunkX >= 0) ? (chunkX / 9) : -(((-chunkX) + 8) / 9);
    const int cellZ = (chunkZ >= 0) ? (chunkZ / 9) : -(((-chunkZ) + 8) / 9);

    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_DUNGEON, cellX, cellZ));
    if (rng.nextInt(3) != 0) { g_structureSkipped++; return; }

    // The candidate chunk is the cell's north-west chunk; the room is entirely
    // inside it, so the other 80 chunks of the cell do nothing.
    if (chunkX != cellX * 9 || chunkZ != cellZ * 9) return;

    const int hx = s.ox + 4 + rng.nextInt(8);   // local 4..11, room 7 wide fits
    const int hz = s.oz + 4 + rng.nextInt(8);
    const int hy = 12 + rng.nextInt(DUNGEON_MAX_Y - 12 - DUNGEON_HEIGHT - 2);

    if (hy + DUNGEON_HEIGHT + 2 >= DUNGEON_MAX_Y) return;

    // The room must be cut out of solid stone. If the column above the centre
    // is not stone all the way through the room's height there is a cave, a
    // ravine or a lava lake there and a dungeon would spill into it.
    for (int y = hy; y <= hy + DUNGEON_HEIGHT; y++) {
        for (int dz = -DUNGEON_HALF; dz <= DUNGEON_HALF; dz++)
        for (int dx = -DUNGEON_HALF; dx <= DUNGEON_HALF; dx++) {
            unsigned char b = structureBlock(s, hx + dx, y, hz + dz);
            if (b != BLOCK_STONE && b != BLOCK_DIRT && b != BLOCK_GRAVEL) return;
        }
    }

    // Shell: mossy cobble floor, mossy cobble walls, a plain cobble ceiling.
    for (int dz = -DUNGEON_HALF; dz <= DUNGEON_HALF; dz++)
    for (int dx = -DUNGEON_HALF; dx <= DUNGEON_HALF; dx++) {
        const int x = hx + dx, z = hz + dz;
        const bool wall = (dx == -DUNGEON_HALF || dx == DUNGEON_HALF ||
                           dz == -DUNGEON_HALF || dz == DUNGEON_HALF);
        for (int y = hy; y < hy + DUNGEON_HEIGHT; y++)
            structurePut(&s, x, y, z, wall ? BLOCK_MOSSY_COBBLE : BLOCK_AIR, 0);
        structurePut(&s, x, hy - 1, z, BLOCK_MOSSY_COBBLE, 0);
        structurePut(&s, x, hy + DUNGEON_HEIGHT, z, BLOCK_COBBLESTONE, 0);
    }

    // Spawner marker: 1.7 puts a Monster Spawner here. This port has no
    // spawner block id (nothing in chunk.h, no TE type, no renderer) and
    // inventing one would produce a block with no tile entity, no mesh and no
    // spawn behaviour, so the cobweb stays as the marker -- reported.
    structurePut(&s, hx, hy, hz, BLOCK_COBWEB, 0);

    // Two treasure chests in opposite corners, with real loot. The chest BLOCK
    // can be written here even though the decoration phase has no Level:
    // BLOCK_CHEST is an entity tile, so worldSetBlockAndData() creates the
    // ChestTileEntity through Tile::onPlace. Only the contents are deferred, so
    // the position and its loot table are recorded on the sink and filled by
    // structuresLootApply() at the end of the structure pass.
    structurePut(&s, hx - DUNGEON_HALF + 1, hy, hz - DUNGEON_HALF + 1, BLOCK_CHEST, 3);
    structureLootAt(&s, hx - DUNGEON_HALF + 1, hy, hz - DUNGEON_HALF + 1,
                    STRUCT_LOOT_DUNGEON, worldSeed);
    structurePut(&s, hx + DUNGEON_HALF - 1, hy, hz + DUNGEON_HALF - 1, BLOCK_CHEST, 2);
    structureLootAt(&s, hx + DUNGEON_HALF - 1, hy, hz + DUNGEON_HALF - 1,
                    STRUCT_LOOT_DUNGEON, worldSeed);

    // 1.7 dungeons are sealed; do not carve an entrance. A single torch keeps
    // the room from being pitch black if the player digs in from above.
    structurePut(&s, hx + DUNGEON_HALF - 1, hy, hz - DUNGEON_HALF + 1, BLOCK_TORCH, 5);
}
