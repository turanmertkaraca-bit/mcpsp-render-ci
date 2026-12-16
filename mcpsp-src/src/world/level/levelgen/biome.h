#ifndef BIOME_H__
#define BIOME_H__

enum BiomeId {
    B_OCEAN = 0,
    B_DEEP_OCEAN,
    B_PLAINS,
    B_DESERT,
    B_DESERT_HILLS,
    B_EXTREME_HILLS,
    B_FOREST,
    B_FOREST_HILLS,
    B_BIRCH_FOREST,
    B_ROOFED_FOREST,
    B_TAIGA,
    B_COLD_TAIGA,
    B_ICE_PLAINS,
    B_SWAMP,
    B_RIVER,
    B_FROZEN_RIVER,
    B_BEACH,
    B_JUNGLE,
    B_SAVANNA,
    B_MESA,
    B_COUNT,
    // Legacy aliases preserved for compatibility
    B_TUNDRA   = B_ICE_PLAINS,
    B_SHRUB    = B_SAVANNA,
    B_SEASONAL = B_FOREST,
    B_RAIN     = B_JUNGLE
};

struct BiomeProps {
    float rootHeight;
    float heightVariation;
    float temperature;
    float rainfall;
    unsigned int grassColor;    // PSP ABGR (0xFFBBGGRR)
    unsigned int foliageColor;  // PSP ABGR (0xFFBBGGRR)
    unsigned int waterColor;    // PSP ABGR (0xFFBBGGRR)
    unsigned int skyTint;       // PSP ABGR (0xFFBBGGRR)
    unsigned char topBlock;
    unsigned char fillerBlock;
    float invRootPlus2;
};

const BiomeProps& biomeProps(BiomeId b);
BiomeId classifyBiome(float temperature, float downfall);
void biomeSurface(BiomeId b, unsigned char* top, unsigned char* material);

// Deterministic Java 1.7.10-scale macro biome + climate lookup with LRU 16x16 cache.
void biomeCacheClear();
void biomeRegisterIsWorkerFn(bool (*fn)());
BiomeId biomeAtWorld(long seed, int wx, int wz, float* outTemp = 0, float* outRain = 0);

// 5x5 parabolic height/variation smoothing across 4-block biome nodes (Java 1.7.10).
void terrainBiomeParabolic(long seed, int wx, int wz, float* outRoot, float* outVar);

// Fast per-world-coordinate biome tints (matching 1.7.10 grass.png / foliage.png).
unsigned int biomeGrassColorAt(long seed, int wx, int wz);
unsigned int biomeFoliageColorAt(long seed, int wx, int wz);
unsigned int biomeWaterColorAt(long seed, int wx, int wz);
unsigned int biomeSkyTintAt(long seed, int wx, int wz);

static inline bool biomeIsDesert(BiomeId b) {
    return b == B_DESERT || b == B_DESERT_HILLS || b == B_MESA;
}
static inline bool biomeIsSnowy(BiomeId b) {
    return b == B_ICE_PLAINS || b == B_COLD_TAIGA || b == B_FROZEN_RIVER;
}
static inline bool biomeIsWatery(BiomeId b) {
    return b == B_OCEAN || b == B_DEEP_OCEAN || b == B_RIVER || b == B_FROZEN_RIVER;
}
#endif
