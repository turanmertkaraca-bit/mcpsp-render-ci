#include "world/level/levelgen/biome.h"
#include "world/level/levelgen/mcpegen_internal.h"
#include "world/level/world.h"
#include <math.h>
#include <string.h>

static inline unsigned int abgr(unsigned char r, unsigned char g, unsigned char b) {
    return 0xFF000000u | ((unsigned int)b << 16) | ((unsigned int)g << 8) | (unsigned int)r;
}

// Colors sampled directly from official Minecraft Java 1.7.10 grass.png & foliage.png
// (Swampland & Roofed Forest apply 1.7.10's biome color overrides).
static const BiomeProps kBiomeProps[B_COUNT] = {
    // B_OCEAN
    { -1.000f, 0.100f,  0.50f, 0.50f, abgr(142,185,113), abgr(113,167, 77), abgr(255,255,255), abgr(124,169,255), BLOCK_SAND,  BLOCK_DIRT, 1.0f / (-1.000f + 2.0f) },
    // B_DEEP_OCEAN
    { -1.800f, 0.100f,  0.50f, 0.50f, abgr(142,185,113), abgr(113,167, 77), abgr(255,255,255), abgr(124,169,255), BLOCK_GRAVEL, BLOCK_GRAVEL, 1.0f / (-1.800f + 2.0f) },
    // B_PLAINS
    {  0.125f, 0.050f,  0.80f, 0.40f, abgr(145,189, 89), abgr(119,171, 47), abgr(255,255,255), abgr(120,167,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.125f + 2.0f) },
    // B_DESERT
    {  0.125f, 0.050f,  2.00f, 0.00f, abgr(191,183, 85), abgr(174,164, 42), abgr(255,255,255), abgr(110,161,255), BLOCK_SAND,  BLOCK_SAND, 1.0f / (0.125f + 2.0f) },
    // B_DESERT_HILLS
    {  0.450f, 0.300f,  2.00f, 0.00f, abgr(191,183, 85), abgr(174,164, 42), abgr(255,255,255), abgr(110,161,255), BLOCK_SAND,  BLOCK_SAND, 1.0f / (0.450f + 2.0f) },
    // B_EXTREME_HILLS
    {  1.000f, 0.500f,  0.20f, 0.30f, abgr(138,182,137), abgr(109,163,107), abgr(255,255,255), abgr(130,173,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (1.000f + 2.0f) },
    // B_FOREST
    {  0.100f, 0.200f,  0.70f, 0.80f, abgr(121,192, 90), abgr( 89,174, 48), abgr(255,255,255), abgr(121,168,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.100f + 2.0f) },
    // B_FOREST_HILLS
    {  0.450f, 0.300f,  0.70f, 0.80f, abgr(121,192, 90), abgr( 89,174, 48), abgr(255,255,255), abgr(121,168,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.450f + 2.0f) },
    // B_BIRCH_FOREST
    {  0.100f, 0.200f,  0.60f, 0.60f, abgr(136,187,103), abgr(107,169, 65), abgr(255,255,255), abgr(123,169,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.100f + 2.0f) },
    // B_ROOFED_FOREST (0x28340A dark forest average)
    {  0.100f, 0.200f,  0.70f, 0.80f, abgr( 80,122, 50), abgr( 89,174, 48), abgr(255,255,255), abgr(121,168,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.100f + 2.0f) },
    // B_TAIGA
    {  0.200f, 0.200f,  0.25f, 0.80f, abgr(134,183,131), abgr(104,164,100), abgr(255,255,255), abgr(129,173,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.200f + 2.0f) },
    // B_COLD_TAIGA
    {  0.200f, 0.200f, -0.50f, 0.40f, abgr(128,180,151), abgr( 96,161,123), abgr(255,255,255), abgr(134,177,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.200f + 2.0f) },
    // B_ICE_PLAINS
    {  0.125f, 0.050f,  0.00f, 0.50f, abgr(128,180,151), abgr( 96,161,123), abgr(255,255,255), abgr(134,177,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.125f + 2.0f) },
    // B_SWAMP (1.7.10 BiomeGenSwamp: grass 0x4C763C, foliage 0x6A7039, water 0xE0FFAE)
    { -0.200f, 0.100f,  0.80f, 0.90f, abgr( 76,118, 60), abgr(106,112, 57), abgr(224,255,174), abgr(120,167,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (-0.200f + 2.0f) },
    // B_RIVER
    { -0.500f, 0.000f,  0.50f, 0.50f, abgr(142,185,113), abgr(113,167, 77), abgr(255,255,255), abgr(124,169,255), BLOCK_SAND,  BLOCK_DIRT, 1.0f / (-0.500f + 2.0f) },
    // B_FROZEN_RIVER
    { -0.500f, 0.000f,  0.00f, 0.50f, abgr(128,180,151), abgr( 96,161,123), abgr(255,255,255), abgr(134,177,255), BLOCK_SAND,  BLOCK_DIRT, 1.0f / (-0.500f + 2.0f) },
    // B_BEACH
    {  0.000f, 0.025f,  0.80f, 0.40f, abgr(145,189, 89), abgr(119,171, 47), abgr(255,255,255), abgr(120,167,255), BLOCK_SAND,  BLOCK_SAND, 1.0f / (0.000f + 2.0f) },
    // B_JUNGLE
    {  0.100f, 0.200f,  0.95f, 0.90f, abgr( 89,201, 60), abgr( 48,187, 11), abgr(255,255,255), abgr(118,166,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.100f + 2.0f) },
    // B_SAVANNA
    {  0.125f, 0.050f,  1.20f, 0.00f, abgr(191,183, 85), abgr(174,164, 42), abgr(255,255,255), abgr(115,164,255), BLOCK_GRASS, BLOCK_DIRT, 1.0f / (0.125f + 2.0f) },
    // B_MESA
    {  0.150f, 0.120f,  2.00f, 0.00f, abgr(144,129, 77), abgr(158,129, 77), abgr(255,255,255), abgr(110,161,255), BLOCK_SAND,  BLOCK_SANDSTONE, 1.0f / (0.150f + 2.0f) },
};

const BiomeProps& biomeProps(BiomeId b) {
    int idx = (int)b;
    if (idx < 0 || idx >= B_COUNT) idx = B_PLAINS;
    return kBiomeProps[idx];
}

BiomeId classifyBiome(float temperature, float downfall) {
    float t = (int)(temperature * 63) / 63.0f;
    float d = (int)(downfall * 63) / 63.0f;
    d *= t;
    if (t < 0.10f) return B_ICE_PLAINS;
    if (d < 0.20f) {
        if (t < 0.50f) return B_ICE_PLAINS;
        else if (t < 0.95f) return B_SAVANNA;
        else return B_DESERT;
    }
    if (d > 0.5f && t < 0.7f) return B_SWAMP;
    if (t < 0.50f) return B_TAIGA;
    if (t < 0.97f) return (d < 0.35f) ? B_SAVANNA : B_FOREST;
    if (d < 0.45f) return B_PLAINS;
    else if (d < 0.90f) return B_FOREST;
    else return B_JUNGLE;
}

void biomeSurface(BiomeId b, unsigned char* top, unsigned char* material) {
    const BiomeProps& p = biomeProps(b);
    *top = p.topBlock;
    *material = p.fillerBlock;
}

// ---------------------------------------------------------------------------
// Fast deterministic 1.7.10-scale macro biome evaluator + 64-entry 16x16 cache
// ---------------------------------------------------------------------------
static inline unsigned int hash2i(unsigned int seed, int x, int z) {
    unsigned int h = seed ^ ((unsigned int)x * 374761393u) ^ ((unsigned int)z * 668265263u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static inline float hash2f(unsigned int seed, int x, int z) {
    return (float)(hash2i(seed, x, z) & 0xFFFFu) * (1.0f / 65535.0f);
}

static inline int fastFloor(float x) {
    int xi = (int)x;
    return (x < (float)xi) ? (xi - 1) : xi;
}

static inline float smoothValNoise(unsigned int seed, float x, float z) {
    int ix = fastFloor(x);
    int iz = fastFloor(z);
    float fx = x - (float)ix;
    float fz = z - (float)iz;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uz = fz * fz * (3.0f - 2.0f * fz);
    float a = hash2f(seed, ix,     iz);
    float b = hash2f(seed, ix + 1, iz);
    float c = hash2f(seed, ix,     iz + 1);
    float d = hash2f(seed, ix + 1, iz + 1);
    float u0 = a + (b - a) * ux;
    float u1 = c + (d - c) * ux;
    return (u0 + (u1 - u0) * uz) * 2.0f - 1.0f;
}

static inline float fbm2(unsigned int seed, float x, float z) {
    return smoothValNoise(seed, x, z) * 0.65f +
           smoothValNoise(seed ^ 0x9E3779B9u, x * 2.03f + 13.7f, z * 2.03f - 9.1f) * 0.35f;
}

struct VoronoiCellMemo {
    bool valid;
    unsigned int seed;
    int cx, cz;
    BiomeId base;
    BiomeId hill;
};

static BiomeId computeBiomeRaw(unsigned int seed, int wx, int wz, VoronoiCellMemo* memo = 0) {
    const float fx = (float)wx;
    const float fz = (float)wz;

    // Continents & oceans (~300-500 block oceans/landmasses)
    float cont = fbm2(seed ^ 0x13572468u, fx * (1.0f / 260.0f), fz * (1.0f / 260.0f));
    // Ensure spawn area near (0,0) is always solid scenic land
    float distSq0 = fx * fx + fz * fz;
    if (distSq0 < 160.0f * 160.0f) {
        float w = 1.0f - distSq0 / (160.0f * 160.0f);
        if (cont < 0.22f * w) cont = cont * (1.0f - w) + 0.22f * w;
    }

    if (cont < -0.34f) return B_DEEP_OCEAN;
    if (cont < -0.11f) return B_OCEAN;

    // Continuous winding river ridge across land (compute climateT lazily only on river/coast)
    float warpR = smoothValNoise(seed ^ 0xA1B2C3D4u, fx * (1.0f / 64.0f), fz * (1.0f / 64.0f)) * 18.0f;
    float rNoise = smoothValNoise(seed ^ 0x77119933u, (fx + warpR) * (1.0f / 190.0f), (fz - warpR) * (1.0f / 190.0f));
    float rDist = fabsf(rNoise);
    if (cont >= -0.02f && rDist < 0.036f) {
        float climateT = fbm2(seed ^ 0x2468ACE0u, fx * (1.0f / 320.0f) + 31.4f, fz * (1.0f / 320.0f) - 17.2f);
        return (climateT < -0.40f) ? B_FROZEN_RIVER : B_RIVER;
    }

    // Smooth coastal beach fringe
    if (cont < -0.035f) {
        float climateT = fbm2(seed ^ 0x2468ACE0u, fx * (1.0f / 320.0f) + 31.4f, fz * (1.0f / 320.0f) - 17.2f);
        return (climateT < -0.40f) ? B_COLD_TAIGA : B_BEACH;
    }

    // Domain-warped macro Voronoi biome cells (~176 blocks wide)
    float wpx = fx + smoothValNoise(seed ^ 0x33117755u, fx * (1.0f / 42.0f), fz * (1.0f / 42.0f)) * 26.0f;
    float wpz = fz + smoothValNoise(seed ^ 0x88442266u, fx * (1.0f / 42.0f) + 19.3f, fz * (1.0f / 42.0f) - 11.7f) * 26.0f;

    const float CELL = 176.0f;
    float gx = wpx / CELL;
    float gz = wpz / CELL;
    int ix = fastFloor(gx);
    int iz = fastFloor(gz);

    float bestD1 = 1e30f, bestD2 = 1e30f;
    int bestCx = ix, bestCz = iz;
    for (int dz = -1; dz <= 1; dz++) {
        for (int dx = -1; dx <= 1; dx++) {
            int cx = ix + dx, cz = iz + dz;
            float px = (float)cx + 0.15f + 0.70f * hash2f(seed ^ 0x1010101u, cx, cz);
            float pz = (float)cz + 0.15f + 0.70f * hash2f(seed ^ 0x2020202u, cx, cz);
            float ddx = px - gx, ddz = pz - gz;
            float d2 = ddx * ddx + ddz * ddz;
            if (d2 < bestD1) {
                bestD2 = bestD1;
                bestD1 = d2;
                bestCx = cx; bestCz = cz;
            } else if (d2 < bestD2) {
                bestD2 = d2;
            }
        }
    }

    unsigned int ch = hash2i(seed ^ 0xCAFEBABEu, bestCx, bestCz);
    bool interior = (bestD1 < bestD2 * 0.38f) && (((ch >> 8) % 3u) == 0);

    // Swamp coastal condition still depends on cont < 0.30f, so compute cell climate only on cell change
    if (memo && memo->valid && memo->seed == seed && memo->cx == bestCx && memo->cz == bestCz) {
        BiomeId bm = (interior && memo->hill != B_COUNT) ? memo->hill : memo->base;
        if (bm == B_SWAMP && cont >= 0.30f) return B_FOREST;
        return bm;
    }

    float cellT = fbm2(seed ^ 0x2468ACE0u, (bestCx + 0.5f) * (CELL / 320.0f) + 31.4f,
                                          (bestCz + 0.5f) * (CELL / 320.0f) - 17.2f);
    float cellW = fbm2(seed ^ 0x55AA33CCu, (bestCx + 0.5f) * (CELL / 300.0f) - 22.8f,
                                          (bestCz + 0.5f) * (CELL / 300.0f) + 41.9f);
    int pick = (int)(ch % 100u);

    BiomeId b = B_PLAINS;
    BiomeId swampAlt = B_PLAINS;
    bool checkSwampCont = false;
    if (cellT < -0.36f) {
        b = (pick < 60) ? B_ICE_PLAINS : B_COLD_TAIGA;
    } else if (cellT < -0.06f) {
        if (pick < 42)      b = B_TAIGA;
        else if (pick < 72) b = B_EXTREME_HILLS;
        else                b = B_PLAINS;
    } else if (cellT < 0.28f) {
        if (cellW < -0.16f) {
            b = (pick < 60) ? B_PLAINS : B_FOREST;
        } else if (cellW > 0.24f) {
            if (pick < 38)      b = B_ROOFED_FOREST;
            else if (pick < 74) { b = B_SWAMP; swampAlt = B_FOREST; checkSwampCont = true; }
            else                b = B_FOREST;
        } else {
            if (pick < 34)      b = B_FOREST;
            else if (pick < 58) b = B_BIRCH_FOREST;
            else if (pick < 84) b = B_PLAINS;
            else                b = B_EXTREME_HILLS;
        }
    } else {
        if (cellW < 0.08f) {
            if (pick < 58)      b = B_DESERT;
            else if (pick < 90) b = B_SAVANNA;
            else                b = B_MESA;
        } else {
            if (pick < 45)      b = B_JUNGLE;
            else if (pick < 78) b = B_SAVANNA;
            else                b = B_PLAINS;
        }
    }

    BiomeId hillB = (b == B_DESERT) ? B_DESERT_HILLS : (b == B_FOREST) ? B_FOREST_HILLS : B_COUNT;
    if (memo) {
        memo->valid = true;
        memo->seed = seed;
        memo->cx = bestCx;
        memo->cz = bestCz;
        memo->base = b;
        memo->hill = hillB;
    }
    if (checkSwampCont && cont >= 0.30f) b = swampAlt;
    if (interior && hillB != B_COUNT) b = hillB;
    return b;
}

// Separate lock-free caches for Main thread (128 tiles) & Background chunk_gen thread (32 tiles)
enum { BIOME_CACHE_N = 128, BIOME_WORKER_N = 32 };
struct BiomeTileCache {
    bool valid;
    long seed;
    int cx, cz;
    unsigned int stamp;
    unsigned char data[16 * 16];
};
static BiomeTileCache s_bCache[BIOME_CACHE_N];
static BiomeTileCache s_bCacheW[BIOME_WORKER_N];
static unsigned int   s_bStamp = 1, s_bStampW = 1;
static long           s_bSeed = 0, s_bSeedW = 0;

// Coarse 4x4 biome tile cache (4-block stride, matching terrainBiomeParabolic nodes)
enum { COARSE_CACHE_N = 64, COARSE_WORKER_N = 32 };
struct CoarseBiomeTile {
    bool valid;
    long seed;
    int cx, cz;
    unsigned int stamp;
    unsigned char data[4 * 4];
};
static CoarseBiomeTile s_cCache[COARSE_CACHE_N];
static CoarseBiomeTile s_cCacheW[COARSE_WORKER_N];
static unsigned int    s_cStamp = 1, s_cStampW = 1;
static long            s_cSeed = 0, s_cSeedW = 0;

static bool           (*s_isWorkerFn)() = 0;

void biomeRegisterIsWorkerFn(bool (*fn)()) { s_isWorkerFn = fn; }

void biomeCacheClear() {
    memset(s_bCache, 0, sizeof(s_bCache));
    memset(s_bCacheW, 0, sizeof(s_bCacheW));
    memset(s_cCache, 0, sizeof(s_cCache));
    memset(s_cCacheW, 0, sizeof(s_cCacheW));
    s_bStamp = 1;
    s_bStampW = 1;
    s_cStamp = 1;
    s_cStampW = 1;
}

static inline int floorDiv16(int v) { return (v >= 0) ? (v >> 4) : -(((-v) + 15) >> 4); }

BiomeId biomeAtWorld(long seed, int wx, int wz, float* outTemp, float* outRain) {
    const bool isWorker = (s_isWorkerFn && s_isWorkerFn());
    BiomeTileCache* cache = isWorker ? s_bCacheW : s_bCache;
    const unsigned int cap = isWorker ? BIOME_WORKER_N : BIOME_CACHE_N;
    long& cSeed = isWorker ? s_bSeedW : s_bSeed;
    unsigned int& cStamp = isWorker ? s_bStampW : s_bStamp;

    if (seed != cSeed) {
        memset(cache, 0, cap * sizeof(BiomeTileCache));
        cStamp = 1;
        cSeed = seed;
    }
    const int cx = floorDiv16(wx);
    const int cz = floorDiv16(wz);
    const int lx = wx - (cx << 4);
    const int lz = wz - (cz << 4);

    // Direct 2-way associative lookup
    const unsigned int idx0 = ((unsigned int)(cx * 73856093) ^ (unsigned int)(cz * 19349663)) & (cap - 1);
    const unsigned int idx1 = idx0 ^ 1u;
    BiomeTileCache* hit = 0;
    if (cache[idx0].valid && cache[idx0].seed == seed && cache[idx0].cx == cx && cache[idx0].cz == cz)
        hit = &cache[idx0];
    else if (cache[idx1].valid && cache[idx1].seed == seed && cache[idx1].cx == cx && cache[idx1].cz == cz)
        hit = &cache[idx1];

    if (!hit) {
        hit = (cache[idx0].stamp <= cache[idx1].stamp) ? &cache[idx0] : &cache[idx1];
        hit->valid = true;
        hit->seed = seed;
        hit->cx = cx;
        hit->cz = cz;
        const unsigned int useed = (unsigned int)seed;
        const int bx = cx << 4, bz = cz << 4;
        VoronoiCellMemo memo; memo.valid = false;
        for (int x = 0; x < 16; x++) {
            for (int z = 0; z < 16; z++) {
                hit->data[x * 16 + z] = (unsigned char)computeBiomeRaw(useed, bx + x, bz + z, &memo);
            }
        }
    }
    hit->stamp = ++cStamp;

    BiomeId b = (BiomeId)hit->data[lx * 16 + lz];
    if (outTemp || outRain) {
        const BiomeProps& p = biomeProps(b);
        if (outTemp) *outTemp = p.temperature;
        if (outRain) *outRain = p.rainfall;
    }
    return b;
}

// Precomputed 5x5 Java 1.7.10 parabolic kernel: 10.0f / sqrt(dx*dx + dz*dz + 0.2f)
static const float kParabolic[5][5] = {
    { 3.481553f, 4.385290f, 4.879500f, 4.385290f, 3.481553f },
    { 4.385290f, 6.741999f, 9.128709f, 6.741999f, 4.385290f },
    { 4.879500f, 9.128709f, 22.36068f, 9.128709f, 4.879500f },
    { 4.385290f, 6.741999f, 9.128709f, 6.741999f, 4.385290f },
    { 3.481553f, 4.385290f, 4.879500f, 4.385290f, 3.481553f }
};

static BiomeId coarseBiomeAtWorld(long seed, int wx, int wz) {
    if ((wx & 3) || (wz & 3)) return biomeAtWorld(seed, wx, wz);
    const bool isWorker = (s_isWorkerFn && s_isWorkerFn());
    CoarseBiomeTile* cache = isWorker ? s_cCacheW : s_cCache;
    const unsigned int cap = isWorker ? COARSE_WORKER_N : COARSE_CACHE_N;
    long& cSeed = isWorker ? s_cSeedW : s_cSeed;
    unsigned int& cStamp = isWorker ? s_cStampW : s_cStamp;
    if (seed != cSeed) {
        memset(cache, 0, cap * sizeof(CoarseBiomeTile));
        cStamp = 1;
        cSeed = seed;
    }
    const int cx = floorDiv16(wx);
    const int cz = floorDiv16(wz);
    const int lx = (wx - (cx << 4)) >> 2;
    const int lz = (wz - (cz << 4)) >> 2;
    const unsigned int idx0 = ((unsigned int)(cx * 73856093) ^ (unsigned int)(cz * 19349663)) & (cap - 1);
    const unsigned int idx1 = idx0 ^ 1u;
    CoarseBiomeTile* hit = 0;
    if (cache[idx0].valid && cache[idx0].seed == seed && cache[idx0].cx == cx && cache[idx0].cz == cz)
        hit = &cache[idx0];
    else if (cache[idx1].valid && cache[idx1].seed == seed && cache[idx1].cx == cx && cache[idx1].cz == cz)
        hit = &cache[idx1];
    if (!hit) {
        hit = (cache[idx0].stamp <= cache[idx1].stamp) ? &cache[idx0] : &cache[idx1];
        hit->valid = true;
        hit->seed = seed;
        hit->cx = cx;
        hit->cz = cz;
        const unsigned int useed = (unsigned int)seed;
        const int bx = cx << 4, bz = cz << 4;
        VoronoiCellMemo memo; memo.valid = false;
        for (int x = 0; x < 4; x++) {
            for (int z = 0; z < 4; z++) {
                hit->data[(x << 2) | z] = (unsigned char)computeBiomeRaw(useed, bx + (x << 2), bz + (z << 2), &memo);
            }
        }
    }
    hit->stamp = ++cStamp;
    return (BiomeId)hit->data[(lx << 2) | lz];
}

void terrainBiomeParabolic(long seed, int wx, int wz, float* outRoot, float* outVar) {
    const BiomeProps& cp = biomeProps(coarseBiomeAtWorld(seed, wx, wz));
    float totalVar = 0.0f;
    float totalRoot = 0.0f;
    float totalW = 0.0f;
    for (int dx = -2; dx <= 2; dx++) {
        for (int dz = -2; dz <= 2; dz++) {
            BiomeId nb = coarseBiomeAtWorld(seed, wx + dx * 4, wz + dz * 4);
            const BiomeProps& np = biomeProps(nb);
            float w = kParabolic[dx + 2][dz + 2] * np.invRootPlus2;
            if (np.rootHeight > cp.rootHeight) w *= 0.5f;
            totalVar  += np.heightVariation * w;
            totalRoot += np.rootHeight * w;
            totalW    += w;
        }
    }
    *outVar  = (totalVar / totalW) * 0.9f + 0.1f;
    *outRoot = (totalRoot / totalW) * 0.5f - 0.125f;
}

static unsigned int biomeBlendColorAt(long seed, int wx, int wz, bool foliage) {
    const BiomeId c = biomeAtWorld(seed, wx, wz);
    const BiomeId b00 = biomeAtWorld(seed, wx - 2, wz - 2);
    const BiomeId b10 = biomeAtWorld(seed, wx + 2, wz - 2);
    const BiomeId b01 = biomeAtWorld(seed, wx - 2, wz + 2);
    const BiomeId b11 = biomeAtWorld(seed, wx + 2, wz + 2);
    if (b00 == c && b10 == c && b01 == c && b11 == c) {
        const BiomeProps& cp = biomeProps(c);
        return foliage ? cp.foliageColor : cp.grassColor;
    }
    unsigned int sr = 0, sg = 0, sb = 0;
    for (int dz = -2; dz <= 2; dz += 2) {
        for (int dx = -2; dx <= 2; dx += 2) {
            const BiomeProps& p = biomeProps(biomeAtWorld(seed, wx + dx, wz + dz));
            const unsigned int col = foliage ? p.foliageColor : p.grassColor;
            sr += col & 0xFFu;
            sg += (col >> 8) & 0xFFu;
            sb += (col >> 16) & 0xFFu;
        }
    }
    return 0xFF000000u | (((sb + 4u) / 9u) << 16) | (((sg + 4u) / 9u) << 8) | ((sr + 4u) / 9u);
}

unsigned int biomeGrassColorAt(long seed, int wx, int wz) {
    return biomeBlendColorAt(seed, wx, wz, false);
}

unsigned int biomeFoliageColorAt(long seed, int wx, int wz) {
    return biomeBlendColorAt(seed, wx, wz, true);
}

unsigned int biomeWaterColorAt(long seed, int wx, int wz) {
    return biomeProps(biomeAtWorld(seed, wx, wz)).waterColor;
}

unsigned int biomeSkyTintAt(long seed, int wx, int wz) {
    return biomeProps(biomeAtWorld(seed, wx, wz)).skyTint;
}

void McpeGen::computeBiome(int chunkX, int chunkZ) {
    const int bx = chunkX * 16, bz = chunkZ * 16;
    for (int x = 0; x < 16; x++) {
        for (int z = 0; z < 16; z++) {
            float t = 0.5f, r = 0.5f;
            BiomeId b = biomeAtWorld(worldSeed, bx + x, bz + z, &t, &r);
            const int pp = x * 16 + z;
            mBiome[pp] = (unsigned char)b;
            mTemp[pp] = t;
            mDownfall[pp] = r;
        }
    }
}
