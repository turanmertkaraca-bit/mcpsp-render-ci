#include "world/level/levelgen/gen_features.h"
#include "world/level/levelgen/structures.h"

const GenFeatureDef kGenFeatures[GEN_FEATURE_COUNT] = {

    { "Generate Caves", false },

    { "Extra Vegetation", false },

    // Structures exist in 1.7 by default, so these default on. They are only
    // reachable on world types that support gen features at all (Old and Sky;
    // Flat opts out via LevelSource::supportsGenFeatures()).
    { "Villages", true },

    { "Desert Temples", true },

    { "Dungeons", true },
};

int genFeaturesDefaultMask() {
    int mask = 0;
    for (int i = 0; i < GEN_FEATURE_COUNT; i++)
        if (kGenFeatures[i].defaultOn) mask |= 1 << i;
    return mask;
}

bool genFeatureEnabled(int mask, int feature) {
    return (mask & (1 << feature)) != 0;
}

int genFeatureToggled(int mask, int feature) {
    return mask ^ (1 << feature);
}

void genFeaturesDecorateStructures(World* w, long worldSeed, int genMask,
                                   int chunkX, int chunkZ) {
    unsigned int types = 0;
    if (genFeatureEnabled(genMask, GEN_FEATURE_VILLAGES)) types |= STRUCT_TYPE_VILLAGE;
    if (genFeatureEnabled(genMask, GEN_FEATURE_TEMPLES))  types |= STRUCT_TYPE_TEMPLE;
    if (genFeatureEnabled(genMask, GEN_FEATURE_DUNGEONS)) types |= STRUCT_TYPE_DUNGEON;
    if (!types) return;

    // Two steps, in this order. The block pass writes the chest blocks; the
    // loot pass then fills them. They cannot be one step, because the chest
    // contents must not exist until the block is actually in the chunk: the
    // chunk store is what turns BLOCK_CHEST into a ChestTileEntity (it is an
    // entity tile, so worldSetBlockAndData -> Tile::onPlace creates it), and a
    // chest filled before its block exists would be a container with no block.
    //
    // This hook is the chunk's post-decoration point: chunk_cache.cpp calls it
    // at ST_LIGHT, after all four decoration phases and before the light
    // initialisation, with the chunk resident. Nothing here needs the light
    // data, and doing it before the light pass means a stocked chest is never
    // rendered with stale light.
    StructureSink sink;
    if (!structuresGenerateChunk(w, worldSeed, chunkX, chunkZ, types, &sink)) return;
    if (sink.lootN) g_structureChests += (unsigned int)structuresLootApply(w, sink);
}
