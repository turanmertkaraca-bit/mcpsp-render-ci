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
// Uses STEP=4 (matching McpeGen's NCELL_W=4 grid) so every tile border evaluates bit-for-bit
// identical coordinates to McpeGen and adjacent tiles with zero cliff seams or sky slits.
struct LodSampler {
    Random random;
    Random rndTemp, rndDownfall, rndNoise;
    PerlinNoise lperlinNoise1, lperlinNoise2, perlinNoise1, perlinNoise2, perlinNoise3,
                scaleNoise, depthNoise, forestNoise;
    PerlinNoise temperatureMap, downfallMap, noiseMap;
    long seed;

    // 16x16 interior cells of 4x4 blocks (= 64x64 tile) + 1-cell border halo = 18x18 grid
    enum { TILE_CELLS = 16, CELL_STEP = 4, G = 18, Y_MIN = 4, Y_COUNT = 13 }; // y = 32..128
    float sr[G * G];
    float dr[G * G];
    float hTemp[G * G];
    float hDown[G * G];
    float hNoise[G * G];
    float sandBuf[G * G];
    float pnr[G * G * Y_COUNT];
    float ar[G * G * Y_COUNT];
    float br[G * G * Y_COUNT];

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

    // Evaluates an 18x18 grid covering tile [tx*64 .. tx*64+64) x [tz*64 .. tz*64+64)
    // with 4-block cells + 1-cell halo so neighbor tiles share identical border heights.
    void sampleTile(int tx, int tz, unsigned char outH[G][G], unsigned int outCol[G][G], unsigned char outKind[G][G]) {
        // Exactly matches McpeGen::getHeights grid spacing (NCELL_W = 4 blocks).
        // Interior cells xx=1..16 map to nx = tx*16 + (xx - 1), wx = nx * 4.
        const int nx0 = tx * TILE_CELLS - 1;
        const int nz0 = tz * TILE_CELLS - 1;
        const float s  = 684.412f;
        const float hs = 684.412f;

        scaleNoise.getRegion(sr, nx0, nz0, G, G, 1.121f, 1.121f, 0.5f);
        depthNoise.getRegion(dr, nx0, nz0, G, G, 200.0f, 200.0f, 0.5f);

        temperatureMap.getRegion(hTemp, nx0, nz0, G, G, BIOME_TEMP_SCALE  * CELL_STEP, BIOME_TEMP_SCALE  * CELL_STEP, 0.25f);
        downfallMap.getRegion(hDown,    nx0, nz0, G, G, BIOME_DOWN_SCALE  * CELL_STEP, BIOME_DOWN_SCALE  * CELL_STEP, 0.3333f);
        noiseMap.getRegion(hNoise,      nx0, nz0, G, G, BIOME_NOISE_SCALE * CELL_STEP, BIOME_NOISE_SCALE * CELL_STEP, 0.588f);

        // ImprovedNoise::add evaluates (_x + xx) * xs, so _x = nx0 and xs = (1/32)*4 samples exact wx / 32.
        perlinNoise2.getRegion(sandBuf, (float)nx0, (float)nz0, 0.0f, G, G, 1,
                               (1.0f / 32.0f) * (float)CELL_STEP,
                               (1.0f / 32.0f) * (float)CELL_STEP, 1.0f);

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

                // Evaluate 3D density column from top down matching McpeGen::getHeights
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
                        surfY = (int)floorf(yTop) + 1;
                        break;
                    }
                }
                if (surfY < 32) surfY = 32;
                if (surfY > 124) surfY = 124;

                // Surface albedo matching McpeGen::buildSurfacesChunk (no artificial stone/snow caps)
                // Coarse 16-block patch hash so flat plains/oceans greedy-merge cleanly along X
                const int px = (nx0 + xx) >> 2;
                const int pz = (nz0 + zz) >> 2;
                unsigned int hash = ((unsigned int)px * 73856093u) ^ ((unsigned int)pz * 19349663u);
                hash ^= hash >> 13;
                int jitter = (int)(hash & 7u) - 3;

                unsigned char kind = 0; // 0=grass, 1=sand, 2=snow, 3=water
                unsigned int col;
                if (surfY < 64) {
                    surfY = 64;
                    kind = 3;
                    if (temperature < 0.5f) {
                        col = lodAbgr(156, 186, 232);
                    } else {
                        col = lodAbgr(38, 66, 178);
                    }
                } else if (b == B_DESERT) {
                    kind = 1;
                    col = lodAbgr(214 + jitter, 204 + jitter, 152 + jitter / 2);
                } else if (b == B_TUNDRA || (b == B_TAIGA && temperature < 0.35f)) {
                    kind = 2;
                    col = lodAbgr(230 + jitter / 2, 236 + jitter / 2, 240);
                } else if (surfY <= 66 && sandBuf[pp] > 0.0f) {
                    kind = 1;
                    col = lodAbgr(214, 204, 152);
                } else {
                    unsigned int cHash = ((unsigned int)(nx0 + xx) * 83492791u) ^ ((unsigned int)(nz0 + zz) * 2971215073u);
                    bool treePatch = ((b == B_FOREST || b == B_RAIN || b == B_SEASONAL || b == B_TAIGA)
                                      && ((cHash >> 9) & 3u) == 0);
                    if (treePatch) {
                        if (b == B_TAIGA) col = lodAbgr(54, 86, 62);
                        else              col = lodAbgr(64, 114, 46);
                    } else if (b == B_SWAMP) {
                        col = lodAbgr(92 + jitter, 110 + jitter, 64 + jitter / 2);
                    } else if (b == B_SAVANNA) {
                        col = lodAbgr(146 + jitter, 156 + jitter, 76 + jitter / 2);
                    } else if (b == B_TAIGA) {
                        col = lodAbgr(96 + jitter, 134 + jitter, 98 + jitter / 2);
                    } else {
                        col = lodAbgr(112 + jitter, 168 + jitter, 74 + jitter / 2);
                    }
                }

                outH[xx][zz] = (unsigned char)surfY;
                outCol[xx][zz] = col;
                outKind[xx][zz] = kind;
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

static const int LOD_POOL_N = 160;
static LodTile s_pool[LOD_POOL_N];
static unsigned int s_frameTick = 1;
static bool s_builtInit = false;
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
    s_builtInit = false;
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

// Temporary build staging buffer: worst-case 16x16 top (1536) + 544 skirts (3264) = 4800 verts
static const int MAX_TILE_VERTS = 4800;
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

static inline unsigned int skirtColor(unsigned int topCol, unsigned char kind, int drop) {
    if (kind == 1) return (drop >= 6) ? lodAbgr(206, 194, 140) : topCol;
    if (drop <= 2) return topCol;
    if (drop < 10) return lodAbgr(134, 96, 67); // Minecraft dirt slope instead of giant gray wall
    return lodAbgr(124, 124, 126);              // Stone only on steep 10+ block cliffs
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
        const unsigned int col = lodAbgr(112, 168, 74);
        const unsigned int lit = mulColor(col, skyCol);
        emitLodQuad(n, col, lit,
                    0.0f, 4.0f, 64.0f,
                    64.0f, 4.0f, 64.0f,
                    64.0f, 4.0f, 0.0f,
                    0.0f, 4.0f, 0.0f);
    } else {
        if (!s_sampler) return;
        const int G = LodSampler::G;
        const int N = LodSampler::TILE_CELLS;
        const float STEP = (float)LodSampler::CELL_STEP;

        unsigned char H[G][G];
        unsigned int  C[G][G];
        unsigned char K[G][G];
        s_sampler->sampleTile(tx, tz, H, C, K);

        // 1. Greedy X-merged top faces across the 16x16 interior grid
        for (int gz = 1; gz <= N; gz++) {
            int gx = 1;
            while (gx <= N) {
                unsigned char h = H[gx][gz];
                unsigned int  c = C[gx][gz];
                int runEnd = gx + 1;
                while (runEnd <= N && H[runEnd][gz] == h && C[runEnd][gz] == c) {
                    runEnd++;
                }
                float x0 = (float)(gx - 1) * STEP;
                float x1 = (float)(runEnd - 1) * STEP;
                float z0 = (float)(gz - 1) * STEP;
                float z1 = z0 + STEP;
                float y  = (float)h;
                unsigned int lit = mulColor(c, skyCol);
                emitLodQuad(n, c, lit,
                            x0, y, z1,
                            x1, y, z1,
                            x1, y, z0,
                            x0, y, z0);
                gx = runEnd;
            }
        }

        // 2. Vertical skirts wherever height drops to a lower neighbor (including tile halo)
        for (int gx = 1; gx <= N; gx++) {
            for (int gz = 1; gz <= N; gz++) {
                int h = (int)H[gx][gz];
                float x0 = (float)(gx - 1) * STEP, x1 = x0 + STEP;
                float z0 = (float)(gz - 1) * STEP, z1 = z0 + STEP;
                float y1 = (float)h;
                unsigned int baseC = C[gx][gz];
                unsigned char kind = K[gx][gz];

                // -X side (F_LEFT: 0xFF999999)
                if (h > (int)H[gx - 1][gz]) {
                    int nh = (int)H[gx - 1][gz];
                    unsigned int sc = lodShade(skirtColor(baseC, kind, h - nh), 0xFF999999u);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x0, (float)nh, z1,
                                x0, y1,        z1,
                                x0, y1,        z0,
                                x0, (float)nh, z0);
                }
                // +X side (F_RIGHT: 0xFF999999)
                if (h > (int)H[gx + 1][gz]) {
                    int nh = (int)H[gx + 1][gz];
                    unsigned int sc = lodShade(skirtColor(baseC, kind, h - nh), 0xFF999999u);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x1, (float)nh, z0,
                                x1, y1,        z0,
                                x1, y1,        z1,
                                x1, (float)nh, z1);
                }
                // -Z side (F_BACK: 0xFFCCCCCC)
                if (h > (int)H[gx][gz - 1]) {
                    int nh = (int)H[gx][gz - 1];
                    unsigned int sc = lodShade(skirtColor(baseC, kind, h - nh), 0xFFCCCCCCu);
                    emitLodQuad(n, sc, mulColor(sc, skyCol),
                                x0, y1,        z0,
                                x1, y1,        z0,
                                x1, (float)nh, z0,
                                x0, (float)nh, z0);
                }
                // +Z side (F_FORWARD: 0xFFCCCCCC)
                if (h > (int)H[gx][gz + 1]) {
                    int nh = (int)H[gx][gz + 1];
                    unsigned int sc = lodShade(skirtColor(baseC, kind, h - nh), 0xFFCCCCCCu);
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
    if (!s_builtInit || (!isFlat && !s_sampler) || s_builtSeed != seed || s_builtFlat != isFlat) {
        lodHorizonReset();
        s_builtInit = true;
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
    // Keep any tile whose furthest corner could reach past realViewDist so the
    // real-chunk to LOD transition never leaves an exposed void.
    const float innerSkip = (realViewDist > 56.0f) ? (realViewDist - 48.0f) : 0.0f;
    const float innerSkip2 = innerSkip * innerSkip;

    float fLen = sqrtf(fwdX * fwdX + fwdZ * fwdZ);
    bool doCone = (fLen > 0.25f);
    float nfx = doCone ? (fwdX / fLen) : 0.0f;
    float nfz = doCone ? (fwdZ / fLen) : 1.0f;
    float hHalfRad = (fovDeg * 0.5f * 1.95f) * (3.14159265f / 180.0f);
    if (hHalfRad > 1.48f) hHalfRad = 1.48f;
    const float minCos = cosf(hHalfRad);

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
            m.w.y = -0.25f - g_relBaseY;
            m.w.z = (float)(tz * 64) - g_relBaseZ;
            m.w.w = 1.0f;
            sceGumMatrixMode(GU_MODEL);
            sceGumLoadMatrix(&m);
            sceGumDrawArray(GU_TRIANGLES, fmt, t->vertCount, 0, t->verts);
        }
    }

    extern unsigned int g_lastRebuildUs;
    extern bool worldStreamBusy();
    if (haveBuild && g_lastRebuildUs < 2000u && !worldStreamBusy()) {
        LodTile* slot = allocTileSlot();
        buildTile(slot, bestBuildTx, bestBuildTz, isFlat);
    }

    sceGuEnable(GU_TEXTURE_2D);
}
