#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/mcpegen.h"
#include "world/level/levelgen/biome.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"

namespace {

int genHeightAt(void* ctx, int x, int z) {
    World* w = (World*)ctx;
    if (!worldChunkReady(w, x >> 4, z >> 4)) return -1;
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
    worldSetBlockAndData(w, x, y, z, id, data);
}

int genExactHeight(void* ctx, int x, int z) {
    (void)ctx;
    return worldGenSampleHeight(x, z);
}

int genExactSurfKind(void* ctx, int x, int z) {
    (void)ctx;
    BiomeId b = biomeAtWorld(worldSeed(), x, z);
    if (biomeIsDesert(b)) return SURF_SANDY;
    if (b == B_JUNGLE)    return SURF_JUNGLE;
    if (b == B_SWAMP)     return SURF_SWAMP;
    return SURF_GRASSY;
}

} // namespace

bool structuresGenerateChunk(World* w, long worldSeed, int chunkX, int chunkZ,
                             unsigned int types, StructureSink* out) {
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
    sink.exactHeight   = genExactHeight;
    sink.exactSurfKind = genExactSurfKind;
    if (out) *out = sink;
    if (!types) return true;

    structuresForChunk(sink, (unsigned int)worldSeed, chunkX, chunkZ, types);
    if (sink.writes) worldRecalcChunkHeightmap(w, chunkX, chunkZ);
    if (out) *out = sink;
    return true;
}
