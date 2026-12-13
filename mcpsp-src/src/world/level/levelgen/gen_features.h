#ifndef MCPSP_WORLD_LEVEL_LEVELGEN_GEN_FEATURES_H
#define MCPSP_WORLD_LEVEL_LEVELGEN_GEN_FEATURES_H

struct World;

enum {
    GEN_FEATURE_CAVES      = 0,
    GEN_FEATURE_VEGETATION = 1,
    GEN_FEATURE_VILLAGES   = 2,
    GEN_FEATURE_TEMPLES    = 3,
    GEN_FEATURE_DUNGEONS   = 4,
    GEN_FEATURE_COUNT      = 5
};

struct GenFeatureDef {
    const char* label;
    bool        defaultOn;
};
extern const GenFeatureDef kGenFeatures[GEN_FEATURE_COUNT];

#define GEN_FEATURES_ALL_ON (-1)

int  genFeaturesDefaultMask();
bool genFeatureEnabled(int mask, int feature);
int  genFeatureToggled(int mask, int feature);

// Structure decoration hook. Call once per chunk from the chunk decoration
// phase, after the vegetation phases (so trees do not grow through roofs) and
// before the snow cap. Honours the per-feature toggles itself, so the call site
// does not have to know which structure types exist.
void genFeaturesDecorateStructures(World* w, long worldSeed, int genMask,
                                   int chunkX, int chunkZ);

#endif
