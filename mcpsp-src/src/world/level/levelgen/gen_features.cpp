#include "world/level/levelgen/gen_features.h"
#include "world/level/levelgen/structures.h"

const GenFeatureDef kGenFeatures[GEN_FEATURE_COUNT] = {
    { "Generate Caves", true },
    { "Extra Vegetation", true },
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

    StructureSink sink;
    if (!structuresGenerateChunk(w, worldSeed, chunkX, chunkZ, types, &sink)) return;
    if (sink.lootN) g_structureChests += (unsigned int)structuresLootApply(w, sink);
}
