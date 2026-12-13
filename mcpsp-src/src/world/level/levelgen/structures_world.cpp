#include "world/level/levelgen/structures.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// World adapter: the only file in the structure system that knows about World.
//
// The decoration phase runs with w->lightReady == false, so worldSetBlockAndData
// is the right call -- it writes the block, writes the metadata nibble and marks
// the section dirty for the mesh, but skips the light update (light is
// initialised for the chunk right after decoration anyway, and touching the
// light store here would be wasted work).
//
// READS ARE LOCAL. heightAt()/topAt()/blockAt() only ever look at this chunk's
// columns, because worldBlock() on a non-resident neighbour returns the edge
// column rather than pulling the chunk in (see world.h) -- but heightAt() would
// have to walk the neighbour to be correct, so it is clamped to the chunk by
// the structure layer via structureClampX/Z instead. This is the property that
// makes a village seam line up.
// ---------------------------------------------------------------------------

namespace {

int genHeightAt(void* ctx, int x, int z) {
    World* w = (World*)ctx;
    if (!worldChunkReady(w, x >> 4, z >> 4)) return -1;
    // First air y above the surface. Matches heightmapAt() in
    // features_common.cpp: the surface is the topmost grass/dirt/sand/stone-ish
    // block, not the topmost leaf or snow layer.
    for (int y = WORLD_H - 1; y >= 0; y--) {
        unsigned char b = worldBlock(w, x, y, z);
        if (b == BLOCK_GRASS || b == BLOCK_DIRT || b == BLOCK_SAND ||
            b == BLOCK_STONE || b == BLOCK_GRAVEL || b == BLOCK_SANDSTONE ||
            b == BLOCK_CLAY  || b == BLOCK_BEDROCK)
            return y + 1;
    }
    return -1;
}

unsigned char genTopAt(void* ctx, int x, int z) {
    World* w = (World*)ctx;
    int h = genHeightAt(ctx, x, z);
    if (h <= 0) return BLOCK_AIR;
    return worldBlock(w, x, h - 1, z);
}

unsigned char genBlockAt(void* ctx, int x, int y, int z) {
    return worldBlock((World*)ctx, x, y, z);
}

bool genReadyAt(void* ctx, int x, int z) {
    return worldChunkReady((World*)ctx, x >> 4, z >> 4);
}

void genPut(void* ctx, int x, int y, int z, unsigned char id, unsigned char data) {
    World* w = (World*)ctx;
    // worldSetBlockAndData() is the API the existing features use through
    // setBlock() in features_common.cpp; go through the same call so the chunk
    // store, the metadata nibble and the dirty flags all stay consistent.
    worldSetBlockAndData(w, x, y, z, id, data);
}

} // namespace

bool structuresGenerateChunk(World* w, long worldSeed, int chunkX, int chunkZ,
                             unsigned int types, StructureSink* out) {
    // Clear the caller's loot list FIRST: the early returns below leave no
    // structure work behind, and the caller must not read an uninitialised one.
    if (out) out->lootN = 0;
    if (!w) return true;
    if (!worldChunkReady(w, chunkX, chunkZ)) return true;

    StructureWorld sw;
    sw.ctx    = w;
    sw.put    = genPut;
    sw.height = genHeightAt;
    sw.top    = genTopAt;
    sw.block  = genBlockAt;
    sw.ready  = genReadyAt;

    StructureSink sink;
    structureSinkInit(&sink, &sw, chunkX, chunkZ);
    if (out) *out = sink;       // lootN == 0 until structuresForChunk() runs
    if (!types) return true;
    structuresForChunk(sink, (unsigned int)worldSeed, chunkX, chunkZ, types);

    // Structures only ever write inside this chunk, so the heightmap for the
    // chunk has to be recomputed before the light pass runs over it.
    if (sink.writes) worldRecalcChunkHeightmap(w, chunkX, chunkZ);

    // The chest blocks are down but their loot is not: that is a separate pass
    // (structuresLootApply) so the block writes and the container contents stay
    // two distinct steps. Hand the sink back and let the caller run it.
    if (out) *out = sink;   // lootN/x/y/z/seed for the caller's loot pass
    return true;
}
