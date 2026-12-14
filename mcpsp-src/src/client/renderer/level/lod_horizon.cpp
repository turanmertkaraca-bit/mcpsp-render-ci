#include "client/renderer/level/lod_horizon.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/levelgen/Random.h"
#include "world/level/levelgen/PerlinNoise.h"
#include "world/level/levelgen/biome.h"
#include "world/level/levelgen/level_source.h"
#include "world/level/levelgen/mcpegen_internal.h"
#include "platform/dcache.h"
#include "gpu/gu.h"

#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <malloc.h>
#include <math.h>
#include <string.h>
#include <new>

// Default: 16 chunks (256 blocks) on 64MB PSP; options can raise to 24 chunks (384 blocks)
int g_lodMode = 2;

extern int g_lowMemPsp;
extern int g_skyDarken;
extern float g_brightGamma;
extern float g_relBaseX, g_relBaseY, g_relBaseZ;

static const float kLodDistTable[4] = { 0.0f, 192.0f, 256.0f, 384.0f };

float lodHorizonDistance() {
    int m = g_lodMode;
    if (m <= 0) return 0.0f;
    if (m > 3) m = 3;
    if (g_lowMemPsp && m > 1) m = 1;
    if (activeLevelSource().floatingIslands()) return 0.0f;
    return kLodDistTable[m];
}

// 16-byte hardware vertex: matches GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D
struct LodVertex {
    unsigned int color;
    float x, y, z;
};

static inline unsigned int lodAbgr(int r, int g, int b) {
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return 0xFF000000u | ((unsigned int)b << 16) | ((unsigned int)g << 8) | (unsigned int)r;
}

// Dedicated thread-safe terrain sampler mirroring McpeGen's exact seed & noise sequence.
// Runs solely on the main thread so it NEVER races with the background chunk_gen worker.
struct LodSampler {
    Random random;
    Random rndTemp, rndDownfall, rndNoise;
    PerlinNoise lperlinNoise1, lperlinNoise2, perlinNoise1, perlinNoise2, perlinNoise3,
                scaleNoise, depthNoise, forestNoise;
    PerlinNoise temperatureMap, downfallMap, noiseMap;
    long seed;

    // Reusable scratch buffers for an (N+2)x(N+2) tile grid (max 10x10 = 100 columns)
    enum { MAX_G = 10, Y_MIN = 5, Y_COUNT = 10 }; // Y_MIN..Y_MIN+Y_COUNT-1 -> y=40..112
    float sr[MAX_G * MAX_G];
    float dr[MAX_G * MAX_G];
    float hTemp[MAX_G * MAX_G];
    float hDown[MAX_G * MAX_G];
    float hNoise[MAX_G * MAX_G];
    float sandBuf[MAX_G * MAX_G];
    float pnr[MAX_G * MAX_G * Y_COUNT];
    float ar[MAX_G * MAX_G * Y_COUNT];
    float br[MAX_G * MAX_G * Y_COUNT];

    LodSampler(long s)
      : random(s),
        rndTemp((long)((unsigned int)s * 9871u)),
        rndDownfall((long)((unsigned int)s * 39811u)),
        rndNoise((long)((unsigned int)s * 543321u)),
        lperlinNoise1(&random, 16), lperlinNoise2(&random, 16), perlinNoise1(&random, 8),
        perlinNoise2(&random, 4), perlinNoise3(&random, 4),
        scaleNoise(&random, 10), depthNoise(&random, 16), forestNoise(&random, 8),
        temperatureMap(&rndTemp, 4), downfallMap(&rndDownfall, 4), noiseMap(&rndNoise, 2),
        seed(s)
    {}

    // Evaluates an (8+2)x(8+2) grid covering tile (tx*64, tz*64) with 8-block cells + 1-cell skirt halo.
    void sampleTile8(int tx, int tz, unsigned char outH[10][10], unsigned int outCol[10][10]) {
        const int G = 10;
        const int STEP = 8; // 2 NCELL_W units per cell
        const int x0 = tx * 64 - STEP;
        const int z0 = tz * 64 - STEP;

        // In McpeGen::getHeights, noise grid step is NCELL_W=4 blocks.
        // At STEP=8 blocks, noise grid x starts at x0/4 with 2x horizontal scale.
        const int nx0 = x0 / 4;
        const int nz0 = z0 / 4;
        const float horizMul = 2.0f;
        const float s  = 684.412f * horizMul;
        const float hs = 684.412f;

        scaleNoise.getRegion(sr, nx0, nz0, G, G, 1.121f * horizMul, 1.121f * horizMul, 0.5f);
        depthNoise.getRegion(dr, nx0, nz0, G, G, 200.0f * horizMul, 200.0f * horizMul, 0.5f);

        temperatureMap.getRegion(hTemp, nx0, nz0, G, G, BIOME_TEMP_SCALE  * STEP, BIOME_TEMP_SCALE  * STEP, 0.25f);
        downfallMap.getRegion(hDown,    nx0, nz0, G, G, BIOME_DOWN_SCALE  * STEP, BIOME_DOWN_SCALE  * STEP, 0.3333f);
        noiseMap.getRegion(hNoise,      nx0, nz0, G, G, BIOME_NOISE_SCALE * STEP, BIOME_NOISE_SCALE * STEP, 0.588f);

        perlinNoise2.getRegion(sandBuf, (float)x0, (float)z0, 0.0f, G, G, 1, (1.0f / 32.0f) * STEP, (1.0f / 32.0f) * STEP, 1.0f);

        perlinNoise1.getRegion(pnr, (float)nx0, (float)Y_MIN, (float)nz0, G, Y_COUNT, G, s / 80.0f, hs / 160.0f, s / 80.0f);
        lperlinNoise1.getRegion(ar, (float)nx0, (float)Y_MIN, (float)nz0, G, Y_COUNT, G, s, hs, s);
        lperlinNoise2.getRegion(br, (float)nx0, (float)Y_MIN, (float)nz0, G, Y_COUNT, G, s, hs, s);

        const int ySize = 17; // 128/8 + 1
        int pp = 0;
        for (int xx = 0; xx < G; xx++) {
            for (int zz = 0; zz < G; zz++) {
                float noise = (hNoise[pp] * 1.1f + 0.5f);
                float temperature = (hTemp[pp] * 0.15f + 0.7f) * 0.99f + noise * 0.01f;
                float rawDf = (hDown[pp] * 0.15f + 0.5f) * 0.998f + noise * 0.002f;
                temperature = 1.0f - ((1.0f - temperature) * (1.0f - temperature));
                if (temperature < 0.0f) temperature = 0.0f; else if (temperature > 1.0f) temperature = 1.0f;
                if (rawDf < 0.0f) rawDf = 0.0f; else if (rawDf > 1.0f) rawDf = 1.0f;

                BiomeId b = classifyBiome(temperature, rawDf);
                float downfall = rawDf * temperature;
                float dd = 1.0f - downfall;
                dd = dd * dd; dd = dd * dd; dd = 1.0f - dd;

                float scale = ((sr[pp] + 256.0f) / 512.0f) * dd;
                if (scale > 1.0f) scale = 1.0f;

                float depth = (dr[pp] / 8000.0f);
                if (depth < 0.0f) depth = -depth * 0.3f;
                depth = depth * 3.0f - 2.0f;
                if (depth < 0.0f) {
                    depth = depth * 0.5f;
                    if (depth < -1.0f) depth = -1.0f;
                    depth = depth / 1.4f;
                    depth *= 0.5f;
                    scale *= 0.25f;
                } else {
                    if (depth > 1.0f) depth = 1.0f;
                    depth = depth * 0.16f;
                }

                if (b == B_PLAINS || b == B_SAVANNA) {
                    scale *= 0.55f;
                    if (depth > 0.0f) depth *= 0.75f;
                } else if (b == B_DESERT) {
                    scale *= 0.65f;
                    if (depth > 0.0f) depth += 0.04f;
                } else if (b == B_FOREST || b == B_TAIGA || b == B_SEASONAL || b == B_RAIN) {
                    scale *= 1.15f;
                    if (depth > 0.02f) depth *= 1.35f;
                }

                if (scale < 0.0f) scale = 0.0f;
                scale = scale + 0.45f;
                depth = depth * ySize / 16.0f;
                float yCenter = ySize * 0.5f + depth * 4.2f;
                if (yCenter < 6.2f) yCenter = 6.2f;
                if (yCenter > 11.4f) yCenter = 11.4f;

                // Evaluate 3D density column from top down to find exact surface zero-crossing
                float vals[Y_COUNT];
                int baseP = pp * Y_COUNT;
                for (int yi = 0; yi < Y_COUNT; yi++) {
                    int yy = Y_MIN + yi;
                    float yOffs = (yy - yCenter) * 12.0f / scale;
                    if (yOffs < 0.0f) yOffs *= 4.0f;
                    float bb = ar[baseP + yi] / 512.0f;
                    float cc = br[baseP + yi] / 512.0f;
                    float v = (pnr[baseP + yi] / 10.0f + 1.0f) * 0.5f;
                    float val = (v < 0.0f) ? bb : (v > 1.0f) ? cc : (bb + (cc - bb) * v);
                    val -= yOffs;
                    if (yy > ySize - 4) {
                        float slide = (yy - (ySize - 4)) / 3.0f;
                        val = val * (1.0f - slide) - 10.0f * slide;
                    }
                    vals[yi] = val;
                }

                int surfY = 48;
                for (int yi = Y_COUNT - 2; yi >= 0; yi--) {
                    if (vals[yi] > 0.0f) {
                        float yTop = (float)(Y_MIN + yi) * 8.0f;
                        float dv = vals[yi] - vals[yi + 1];
                        if (vals[yi + 1] <= 0.0f && dv > 0.001f) {
                            float frac = vals[yi] / dv;
                            if (frac < 0.0f) frac = 0.0f; else if (frac > 1.0f) frac = 1.0f;
                            yTop += frac * 8.0f;
                        }
                        surfY = (int)(yTop + 0.5f);
                        break;
                    }
                }
                if (surfY < 40) surfY = 40;
                if (surfY > 120) surfY = 120;

                // Determine authentic Minecraft Java surface albedo color
                const int wx = x0 + xx * STEP;
                const int wz = z0 + zz * STEP;
                unsigned int hash = ((unsigned int)wx * 73856093u) ^ ((unsigned int)wz * 19349663u);
                hash ^= hash >> 13;
                int jitter = (int)(hash & 15u) - 7;

                bool isWater = (surfY < 64);
                unsigned int col;
                if (isWater) {
                    surfY = 64;
                    if (temperature < 0.5f) {
                        // Frozen ocean / ice sheet
                        col = lodAbgr(156 + jitter / 2, 186 + jitter / 2, 232);
                    } else {
                        // Crisp Java ocean blue
                        col = lodAbgr(38 + jitter / 3, 66 + jitter / 2, 178 + jitter / 2);
                    }
                } else if (b == B_DESERT) {
                    col = lodAbgr(214 + jitter, 204 + jitter, 152 + jitter / 2);
                } else if (b == B_TUNDRA || (b == B_TAIGA && temperature < 0.35f) || surfY >= 96) {
                    col = lodAbgr(232 + jitter / 2, 238 + jitter / 2, 242);
                } else if (surfY <= 65 && sandBuf[pp] > 0.0f) {
                    // Sand beach
                    col = lodAbgr(216 + jitter / 2, 206 + jitter / 2, 154 + jitter / 2);
                } else if (surfY >= 86) {
                    // High mountain stone ridge
                    col = lodAbgr(126 + jitter, 126 + jitter, 128 + jitter);
                } else {
                    // Lush Java biome grass + subtle tree canopy pockets in forested biomes
                    bool treePatch = ((b == B_FOREST || b == B_RAIN || b == B_SEASONAL || b == B_TAIGA)
                                      && ((hash >> 8) & 3u) == 0);
                    if (treePatch) {
                        if (b == B_TAIGA) col = lodAbgr(54 + jitter / 2, 86 + jitter / 2, 62 + jitter / 2);
                        else              col = lodAbgr(64 + jitter, 114 + jitter, 46 + jitter / 2);
                    } else if (b == B_SWAMP) {
                        col = lodAbgr(92 + jitter, 110 + jitter, 64 + jitter / 2);
                    } else if (b == B_SAVANNA) {
                        col = lodAbgr(146 + jitter, 156 + jitter, 76 + jitter / 2);
                    } else if (b == B_TAIGA) {
                        col = lodAbgr(96 + jitter, 134 + jitter, 98 + jitter / 2);
                    } else {
                        // Plains / Forest lush Java green
                        col = lodAbgr(112 + jitter, 168 + jitter, 74 + jitter / 2);
                    }
                }

                outH[xx][zz] = (unsigned char)surfY;
                outCol[xx][zz] = col;
                pp++;
            }
        }
    }
};

static LodSampler* s_sampler = 0;

struct LodTile {
    bool used;
    int tx, tz;
    unsigned int lastFrame;
    int vertCount;
    LodVertex* verts;
    unsigned int* unlitColors;
    int litSkyDarken;
    float litGamma;
};

static const int LOD_POOL_N = 128;
static LodTile s_pool[LOD_POOL_N];
static unsigned int s_frameTick = 1;
static long s_builtSeed = 0;
static bool s_builtFlat = false;

static void freeTile(LodTile* t) {
    if (t->verts)       { guDeferFree(t->verts); t->verts = 0; }
    if (t->unlitColors) { free(t->unlitColors);  t->unlitColors = 0; }
    t->vertCount = 0;
    t->used = false;
}

void lodHorizonReset() {
    for (int i = 0; i < LOD_POOL_N; i++) freeTile(&s_pool[i]);
    delete s_sampler;
    s_sampler = 0;
    s_builtSeed = 0;
    s_frameTick = 1;
}

static inline unsigned int lodShade(unsigned int abgr, unsigned int shade) {
    return mulColor(abgr, shade);
}

static void relightTile(LodTile* t) {
    if (!t->verts || !t->unlitColors || t->vertCount <= 0) return;
    const unsigned int skyCol = g_lightmapColor[0xF0u];
    for (int i = 0; i < t->vertCount; i++) {
        t->verts[i].color = mulColor(t->unlitColors[i], skyCol);
    }
    dcacheFlush(t->verts, (size_t)t->vertCount * sizeof(LodVertex));
    t->litSkyDarken = g_skyDarken;
    t->litGamma = g_brightGamma;
}

// Temporary build staging buffer (max 64 cells * (1 top + 4 skirts) * 6 verts = 1920 verts)
static const int MAX_TILE_VERTS = 2400;
static LodVertex    s_tmpVerts[MAX_TILE_VERTS];
static unsigned int s_tmpUnlit[MAX_TILE_VERTS];

static inline void emitLodQuad(int& n, unsigned int unlitCol, unsigned int litCol,
                               float x0, float y0, float z0,
                               float x1, float y1, float z1,
                               float x2, float y2, float z2,
                               float x3, float y3, float z3) {
    if (n + 6 > MAX_TILE_VERTS) return;
    s_tmpVerts[n] = { litCol, x0, y0, z0 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { litCol, x1, y1, z1 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { litCol, x2, y2, z2 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { litCol, x2, y2, z2 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { litCol, x3, y3, z3 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { litCol, x0, y0, z0 }; s_tmpUnlit[n] = unlitCol; n++;
}

static void buildTile(LodTile* t, int tx, int tz, bool isFlat) {
    freeTile(t);
    t->tx = tx;
    t->tz = tz;
    t->used = true;
    t->lastFrame = s_frameTick;
    t->litSkyDarken = g_skyDarken;
    t->litGamma = g_brightGamma;

    const unsigned int skyCol = g_lightmapColor[0xF0u];
    int n = 0;

    if (isFlat) {
        // Superflat world: single crisp green meadow quad (6 verts)
        const unsigned int col = lodAbgr(112, 168, 74);
        const unsigned int lit = mulColor(col, skyCol);
        emitLodQuad(n, col, lit,
                    0.0f, 4.0f, 64.0f,
                    64.0f, 4.0f, 64.0f,
                    64.0f, 4.0f, 0.0f,
                    0.0f, 4.0f, 0.0f);
    } else {
        if (!s_sampler) return;
        unsigned char H[10][10];
        unsigned int  C[10][10];
        s_sampler->sampleTile8(tx, tz, H, C);

        const float STEP = 8.0f;

        // 1. Greedy X-merged top faces (huge vertex savings on oceans & plains!)
        for (int gz = 1; gz <= 8; gz++) {
            int gx = 1;
            while (gx <= 8) {
                unsigned char h = H[gx][gz];
                unsigned int  c = C[gx][gz];
                int runEnd = gx + 1;
                while (runEnd <= 8 && H[runEnd][gz] == h && C[runEnd][gz] == c) {
                    runEnd++;
                }
                float x0 = (float)(gx - 1) * STEP;
                float x1 = (float)(runEnd - 1) * STEP;
                float z0 = (float)(gz - 1) * STEP;
                float z1 = z0 + STEP;
                float y  = (float)h;
                unsigned int lit = mulColor(c, skyCol);
                // F_TOP (+Y) CCW: (x0,y,z1) -> (x1,y,z1) -> (x1,y,z0) -> (x0,y,z0)
                emitLodQuad(n, c, lit,
                            x0, y, z1,
                            x1, y, z1,
                            x1, y, z0,
                            x0, y, z0);
                gx = runEnd;
            }
        }

        // 2. Vertical cliff skirts wherever height drops to a lower neighbor
        // Shade cliffs slightly with stone/dirt tint on big drops for authentic voxel look
        for (int gx = 1; gx <= 8; gx++) {
            for (int gz = 1; gz <= 8; gz++) {
                int h = (int)H[gx][gz];
                float x0 = (float)(gx - 1) * STEP, x1 = x0 + STEP;
                float z0 = (float)(gz - 1) * STEP, z1 = z0 + STEP;
                float y1 = (float)h;
                unsigned int baseC = C[gx][gz];

                // -X side (F_LEFT: 0xFF999999)
                if (h > (int)H[gx - 1][gz]) {
                    int nh = (int)H[gx - 1][gz];
                    unsigned int sc = lodShade((h - nh >= 5) ? lodAbgr(124, 124, 126) : baseC, 0xFF999999u);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x0, (float)nh, z1,
                                x0, y1,        z1,
                                x0, y1,        z0,
                                x0, (float)nh, z0);
                }
                // +X side (F_RIGHT: 0xFF999999)
                if (h > (int)H[gx + 1][gz]) {
                    int nh = (int)H[gx + 1][gz];
                    unsigned int sc = lodShade((h - nh >= 5) ? lodAbgr(124, 124, 126) : baseC, 0xFF999999u);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x1, (float)nh, z0,
                                x1, y1,        z0,
                                x1, y1,        z1,
                                x1, (float)nh, z1);
                }
                // -Z side (F_BACK: 0xFFCCCCCC)
                if (h > (int)H[gx][gz - 1]) {
                    int nh = (int)H[gx][gz - 1];
                    unsigned int sc = lodShade((h - nh >= 5) ? lodAbgr(124, 124, 126) : baseC, 0xFFCCCCCCu);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x0, y1,        z0,
                                x1, y1,        z0,
                                x1, (float)nh, z0,
                                x0, (float)nh, z0);
                }
                // +Z side (F_FORWARD: 0xFFCCCCCC)
                if (h > (int)H[gx][gz + 1]) {
                    int nh = (int)H[gx][gz + 1];
                    unsigned int sc = lodShade((h - nh >= 5) ? lodAbgr(124, 124, 126) : baseC, 0xFFCCCCCCu);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x0, (float)nh, z1,
                                x1, (float)nh, z1,
                                x1, y1,        z1,
                                x0, y1,        z1);
                }
            }
        }
    }

    if (n <= 0) return;
    t->verts = (LodVertex*)memalign(64, (size_t)n * sizeof(LodVertex));
    t->unlitColors = (unsigned int*)malloc((size_t)n * sizeof(unsigned int));
    if (!t->verts || !t->unlitColors) {
        freeTile(t);
        return;
    }
    memcpy(t->verts, s_tmpVerts, (size_t)n * sizeof(LodVertex));
    memcpy(t->unlitColors, s_tmpUnlit, (size_t)n * sizeof(unsigned int));
    dcacheFlush(t->verts, (size_t)n * sizeof(LodVertex));
    t->vertCount = n;
}

static LodTile* findTile(int tx, int tz) {
    for (int i = 0; i < LOD_POOL_N; i++) {
        if (s_pool[i].used && s_pool[i].tx == tx && s_pool[i].tz == tz)
            return &s_pool[i];
    }
    return 0;
}

static LodTile* allocTileSlot() {
    int oldest = 0;
    unsigned int oldestTick = 0xFFFFFFFFu;
    for (int i = 0; i < LOD_POOL_N; i++) {
        if (!s_pool[i].used) return &s_pool[i];
        if (s_pool[i].lastFrame < oldestTick) {
            oldestTick = s_pool[i].lastFrame;
            oldest = i;
        }
    }
    return &s_pool[oldest];
}

void lodHorizonDraw(const World* w, float camX, float camY, float camZ,
                    float fwdX, float fwdZ, float fovDeg,
                    float realViewDist, float lodFarDist) {
    (void)w;
    (void)camY;
    if (lodFarDist <= realViewDist + 16.0f) return;

    const bool isFlat = !activeLevelSource().supportsGenFeatures() && !activeLevelSource().floatingIslands();
    const long seed = worldSeed();
    if (!s_sampler || s_builtSeed != seed || s_builtFlat != isFlat) {
        lodHorizonReset();
        s_builtSeed = seed;
        s_builtFlat = isFlat;
        if (!isFlat) {
            s_sampler = new (std::nothrow) LodSampler(seed);
            if (!s_sampler) return;
        }
    }

    s_frameTick++;

    const int ptx = (int)floorf(camX / 64.0f);
    const int ptz = (int)floorf(camZ / 64.0f);
    const int radTiles = (int)ceilf(lodFarDist / 64.0f);
    const float maxD2 = (lodFarDist + 48.0f) * (lodFarDist + 48.0f);
    // Skip tiles completely inside the real-chunk disc (keep a generous overlap behind
    // outer real chunks so real chunks always overdraw with zero gap/cracks)
    const float innerSkip = (realViewDist > 48.0f) ? (realViewDist - 40.0f) : 0.0f;
    const float innerSkip2 = innerSkip * innerSkip;

    // Horizontal forward vector for fast frustum cone cull
    float fLen = sqrtf(fwdX * fwdX + fwdZ * fwdZ);
    bool doCone = (fLen > 0.25f);
    float nfx = doCone ? (fwdX / fLen) : 0.0f;
    float nfz = doCone ? (fwdZ / fLen) : 1.0f;
    // Generous horizontal half-cone cos (covers 16:9 horizontal FOV + pitch tilt)
    float hHalfRad = (fovDeg * 0.5f * 1.95f) * (3.14159265f / 180.0f);
    if (hHalfRad > 1.48f) hHalfRad = 1.48f;
    const float minCos = cosf(hHalfRad);

    // Pick closest missing visible tile to build (amortized: 1 tile per frame, zero stutter!)
    int bestBuildTx = 0, bestBuildTz = 0;
    float bestBuildD2 = 1e30f;
    bool haveBuild = false;

    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_FALSE);
    sceGuEnable(GU_CULL_FACE);
    sceGuFrontFace(GU_CCW);

    int relightBudget = 2;
    const unsigned int fmt = GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D;

    for (int dz = -radTiles; dz <= radTiles; dz++) {
        for (int dx = -radTiles; dx <= radTiles; dx++) {
            const int tx = ptx + dx;
            const int tz = ptz + dz;
            const float cx = (float)tx * 64.0f + 32.0f;
            const float cz = (float)tz * 64.0f + 32.0f;
            const float rx = cx - camX;
            const float rz = cz - camZ;
            const float d2 = rx * rx + rz * rz;
            if (d2 > maxD2) continue;
            if (innerSkip2 > 0.0f && d2 < innerSkip2) continue;

            LodTile* t = findTile(tx, tz);
            if (!t) {
                // Prioritize missing tiles in front of the camera
                float score = d2;
                if (doCone) {
                    float dot = rx * nfx + rz * nfz;
                    if (dot < -32.0f) score *= 4.0f;
                }
                if (score < bestBuildD2) {
                    bestBuildD2 = score;
                    bestBuildTx = tx;
                    bestBuildTz = tz;
                    haveBuild = true;
                }
                continue;
            }

            t->lastFrame = s_frameTick;

            // Fast horizontal cone cull (radius of a 64x64 tile is 45.3 blocks)
            if (doCone && d2 > 64.0f * 64.0f) {
                float dist = sqrtf(d2);
                float dot = (rx * nfx + rz * nfz) + 52.0f;
                if (dot < dist * minCos) continue;
            }

            if ((t->litSkyDarken != g_skyDarken || t->litGamma != g_brightGamma) && relightBudget > 0) {
                relightTile(t);
                relightBudget--;
            }

            if (t->vertCount <= 0 || !t->verts) continue;

            ScePspFMatrix4 m;
            m.x.x = 1.0f; m.x.y = 0.0f; m.x.z = 0.0f; m.x.w = 0.0f;
            m.y.x = 0.0f; m.y.y = 1.0f; m.y.z = 0.0f; m.y.w = 0.0f;
            m.z.x = 0.0f; m.z.y = 0.0f; m.z.z = 1.0f; m.z.w = 0.0f;
            m.w.x = (float)(tx * 64) - g_relBaseX;
            m.w.y = -0.35f - g_relBaseY;
            m.w.z = (float)(tz * 64) - g_relBaseZ;
            m.w.w = 1.0f;
            sceGumMatrixMode(GU_MODEL);
            sceGumLoadMatrix(&m);
            sceGumDrawArray(GU_TRIANGLES, fmt, t->vertCount, 0, t->verts);
        }
    }

    // Stream-build 1 new LOD tile only when real chunk streaming/meshing did not saturate the frame
    extern unsigned int g_lastRebuildUs;
    extern bool worldStreamBusy();
    if (haveBuild && g_lastRebuildUs < 2000u && !worldStreamBusy()) {
        LodTile* slot = allocTileSlot();
        buildTile(slot, bestBuildTx, bestBuildTz, isFlat);
    }

    sceGuEnable(GU_TEXTURE_2D);
}
