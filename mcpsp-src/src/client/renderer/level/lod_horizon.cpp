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
#include "gpu/texture.h"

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
extern Texture g_terrain;
extern bool g_haveTerrain;
extern int g_noMipmap;

static const float kLodDistTable[4] = { 0.0f, 192.0f, 256.0f, 384.0f };

float lodHorizonDistance() {
    int m = g_lodMode;
    if (m <= 0) return 0.0f;
    if (m > 3) m = 3;
    if (g_lowMemPsp && m > 1) m = 1;
    if (activeLevelSource().floatingIslands()) return 0.0f;
    return kLodDistTable[m];
}

// 16-byte packed hardware vertex matching GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D
// Supports tile-local x,z in [0..64] and y in [0..128] cleanly at 1/128-block resolution.
#define LOD_POS_ENC 128
#define LOD_MODEL_SCALE (32768.0f / LOD_POS_ENC)

struct LodVertex {
    short u, v;
    unsigned int color;
    short x, y, z, w;
};

static inline short lodPosQ(float v) {
    float e = v * (float)LOD_POS_ENC;
    return (short)(e + (e < 0.0f ? -0.5f : 0.5f));
}

static inline short lodUvQ(float t) {
    float e = t * 32767.0f;
    if (e >  32767.0f) e =  32767.0f;
    if (e < -32768.0f) e = -32768.0f;
    return (short)(e + (e < 0.0f ? -0.5f : 0.5f));
}

enum LodSurfKind {
    LS_GRASS = 0,
    LS_SAND,
    LS_SNOW,
    LS_WATER,
    LS_ICE,
    LS_STONE,
    LS_MESA,
    LS_LEAVES
};

struct LodCell {
    float h;             // surface top y (63.875f for water, integer [32..124] for solid)
    unsigned int tint;   // biome / foliage / water tint (ABGR)
    unsigned char col;   // g_terrain tile column (0..15)
    unsigned char row;   // g_terrain tile row (0..15)
    unsigned char kind;  // LodSurfKind
};

// Matches McpeGen's exact seed & noise constructor sequence + Java 1.7.10 parabolic biome terrain.
struct LodSampler {
    Random random;
    Random rndTemp, rndDownfall, rndNoise;
    PerlinNoise lperlinNoise1, lperlinNoise2, perlinNoise1;
    PerlinNoise perlinNoise2, perlinNoise3, scaleNoise, depthNoise, forestNoise;
    PerlinNoise temperatureMap, downfallMap, noiseMap;
    long seed;

    enum { TILE_CELLS = 16, CELL_STEP = 4, G = 18, Y_MIN = 4, Y_COUNT = 13 };
    float dr[G * G];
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

    void sampleTile(int tx, int tz, LodCell out[G][G]) {
        const int nx0 = tx * TILE_CELLS - 1;
        const int nz0 = tz * TILE_CELLS - 1;
        const float s  = 684.412f;
        const float hs = 684.412f;

        depthNoise.getRegion(dr, nx0, nz0, G, G, 200.0f, 200.0f, 0.5f);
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
                const int wx = (nx0 + xx) * CELL_STEP;
                const int wz = (nz0 + zz) * CELL_STEP;

                // Mirror McpeGen::evalNodeTerrainParams & terrainBiomeParabolic exactly
                float avgRoot = 0.0f, avgVar = 0.1f;
                terrainBiomeParabolic(seed, wx, wz, &avgRoot, &avgVar);

                float d = dr[pp] / 8000.0f;
                if (d < 0.0f) d = -d * 0.3f;
                d = d * 3.0f - 2.0f;
                if (d < 0.0f) {
                    d *= 0.5f;
                    if (d < -1.0f) d = -1.0f;
                    d = (d / 1.4f) * 0.5f;
                } else {
                    if (d > 1.0f) d = 1.0f;
                    d *= 0.125f;
                }

                float yCenter = (float)ySize * (8.5f / 17.0f) + (avgRoot * 0.35f + d * 0.20f) * 4.5f;
                if (yCenter < 3.5f) yCenter = 3.5f;
                if (yCenter > 13.0f) yCenter = 13.0f;

                float sc = avgVar * 0.85f + 0.35f;
                if (sc < 0.15f) sc = 0.15f;

                float vals[Y_COUNT];
                int baseP = pp * Y_COUNT;
                for (int yi = 0; yi < Y_COUNT; yi++) {
                    int yy = Y_MIN + yi;
                    float yOffs = (yy - yCenter) * 12.0f / sc;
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

                float temperature = 0.5f;
                BiomeId b = biomeAtWorld(seed, wx, wz, &temperature, 0);
                const BiomeProps& bp = biomeProps(b);

                LodCell& cell = out[xx][zz];
                if (surfY < 64) {
                    if (biomeIsSnowy(b) || temperature <= 0.15f) {
                        cell.h = 64.0f;
                        cell.kind = LS_ICE;
                        cell.col = 3; cell.row = 4;
                        cell.tint = 0xFFFFFFFFu;
                    } else {
                        cell.h = 63.875f;
                        cell.kind = LS_WATER;
                        cell.col = 13; cell.row = 12;
                        cell.tint = bp.waterColor;
                    }
                } else if (b == B_DESERT || b == B_DESERT_HILLS) {
                    cell.h = (float)surfY;
                    cell.kind = LS_SAND;
                    cell.col = 2; cell.row = 1;
                    cell.tint = 0xFFFFFFFFu;
                } else if (b == B_MESA) {
                    cell.h = (float)surfY;
                    cell.kind = LS_MESA;
                    if (surfY > 74) { cell.col = 0; cell.row = 11; }
                    else            { cell.col = 2; cell.row = 1;  }
                    cell.tint = 0xFFFFFFFFu;
                } else if (biomeIsSnowy(b)) {
                    cell.h = (float)surfY;
                    cell.kind = LS_SNOW;
                    cell.col = 2; cell.row = 4;
                    cell.tint = 0xFFFFFFFFu;
                } else if (b == B_EXTREME_HILLS && surfY > 92) {
                    cell.h = (float)surfY;
                    cell.kind = LS_STONE;
                    cell.col = 1; cell.row = 0;
                    cell.tint = 0xFFFFFFFFu;
                } else if ((b == B_BEACH || b == B_RIVER || b == B_OCEAN || b == B_DEEP_OCEAN) &&
                           surfY <= 66 && (sandBuf[pp] > 0.0f || b == B_BEACH)) {
                    cell.h = (float)surfY;
                    cell.kind = LS_SAND;
                    cell.col = 2; cell.row = 1;
                    cell.tint = 0xFFFFFFFFu;
                } else {
                    unsigned int cHash = ((unsigned int)(nx0 + xx) * 83492791u) ^
                                         ((unsigned int)(nz0 + zz) * 2971215073u) ^
                                         ((unsigned int)seed * 0x9E3779B9u);
                    cHash ^= cHash >> 13;
                    bool denseTree = (b == B_ROOFED_FOREST || b == B_JUNGLE);
                    bool forest = (b == B_FOREST || b == B_FOREST_HILLS || b == B_BIRCH_FOREST ||
                                   b == B_TAIGA || denseTree);
                    bool treePatch = forest && surfY <= 94 &&
                                     (denseTree ? ((cHash & 7u) < 3u) : ((cHash & 3u) == 0u));
                    if (treePatch) {
                        cell.h = (float)(surfY + 3);
                        cell.kind = LS_LEAVES;
                        if (b == B_TAIGA) {
                            cell.col = 5; cell.row = 8;
                            cell.tint = 0xFF619961u;
                        } else if (b == B_BIRCH_FOREST && (cHash & 8u)) {
                            cell.col = 5; cell.row = 3;
                            cell.tint = 0xFF55A780u;
                        } else if (b == B_JUNGLE) {
                            cell.col = 5; cell.row = 12;
                            cell.tint = bp.foliageColor;
                        } else {
                            cell.col = 5; cell.row = 3;
                            cell.tint = bp.foliageColor;
                        }
                    } else {
                        cell.h = (float)surfY;
                        cell.kind = LS_GRASS;
                        cell.col = 0; cell.row = 0;
                        cell.tint = bp.grassColor;
                    }
                }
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

static const int LOD_POOL_N = 144;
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

// Temporary build staging buffer (reused static buffers for zero heap fragmentation)
static const int MAX_TILE_VERTS = 6144;
static LodVertex    s_tmpVerts[MAX_TILE_VERTS];
static unsigned int s_tmpUnlit[MAX_TILE_VERTS];

static inline void emitLodQuadExplicit(int& n, unsigned int unlitCol, unsigned int litCol,
                                       short qu0, short qv0, float x0, float y0, float z0,
                                       short qu1, short qv1, float x1, float y1, float z1,
                                       short qu2, short qv2, float x2, float y2, float z2,
                                       short qu3, short qv3, float x3, float y3, float z3) {
    if (n + 6 > MAX_TILE_VERTS) return;
    const short qx0 = lodPosQ(x0), qy0 = lodPosQ(y0), qz0 = lodPosQ(z0);
    const short qx1 = lodPosQ(x1), qy1 = lodPosQ(y1), qz1 = lodPosQ(z1);
    const short qx2 = lodPosQ(x2), qy2 = lodPosQ(y2), qz2 = lodPosQ(z2);
    const short qx3 = lodPosQ(x3), qy3 = lodPosQ(y3), qz3 = lodPosQ(z3);

    s_tmpVerts[n] = { qu0, qv0, litCol, qx0, qy0, qz0, 0 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { qu1, qv1, litCol, qx1, qy1, qz1, 0 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { qu2, qv2, litCol, qx2, qy2, qz2, 0 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { qu2, qv2, litCol, qx2, qy2, qz2, 0 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { qu3, qv3, litCol, qx3, qy3, qz3, 0 }; s_tmpUnlit[n] = unlitCol; n++;
    s_tmpVerts[n] = { qu0, qv0, litCol, qx0, qy0, qz0, 0 }; s_tmpUnlit[n] = unlitCol; n++;
}

static inline void tileUvRectQ(unsigned char col, unsigned char row,
                               short* qu0, short* qv0, short* qu1, short* qv1) {
    // Half-texel inset inside 4x4 mip-level-2 cells prevents any neighbor atlas bleeding
    const float TE = TILE_UV / 12.0f;
    *qu0 = lodUvQ((float)col * TILE_UV + TE);
    *qv0 = lodUvQ((float)row * TILE_UV + TE);
    *qu1 = lodUvQ((float)(col + 1) * TILE_UV - TE);
    *qv1 = lodUvQ((float)(row + 1) * TILE_UV - TE);
}

static inline void pickSkirtTex(const LodCell& c, int drop, unsigned char* sc, unsigned char* sr, unsigned int* st) {
    if (c.kind == LS_SAND) {
        *sc = (drop >= 6) ? 0 : 2;
        *sr = (drop >= 6) ? 12 : 1;
        *st = 0xFFFFFFFFu;
    } else if (c.kind == LS_MESA) {
        *sc = 0; *sr = 12; *st = 0xFFFFFFFFu;
    } else if (c.kind == LS_STONE) {
        *sc = 1; *sr = 0; *st = 0xFFFFFFFFu;
    } else if (c.kind == LS_LEAVES) {
        if (drop <= 3) { *sc = c.col; *sr = c.row; *st = c.tint; }
        else           { *sc = 2; *sr = 0; *st = 0xFFFFFFFFu; }
    } else if (c.kind == LS_SNOW) {
        if (drop <= 1)      { *sc = 4; *sr = 4; *st = 0xFFFFFFFFu; }
        else if (drop < 10) { *sc = 2; *sr = 0; *st = 0xFFFFFFFFu; }
        else                { *sc = 1; *sr = 0; *st = 0xFFFFFFFFu; }
    } else {
        if (drop >= 10)     { *sc = 1; *sr = 0; *st = 0xFFFFFFFFu; }
        else                { *sc = 2; *sr = 0; *st = 0xFFFFFFFFu; }
    }
}

static bool evictOldestTile(int poolCap);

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
        short qu0, qv0, qu1, qv1;
        tileUvRectQ(0, 0, &qu0, &qv0, &qu1, &qv1);
        const unsigned int col = biomeGrassColorAt(worldSeed(), tx * 64, tz * 64);
        const unsigned int lit = mulColor(col, skyCol);
        emitLodQuadExplicit(n, col, lit,
                            qu0, qv1, 0.0f,  4.0f, 64.0f,
                            qu1, qv1, 64.0f, 4.0f, 64.0f,
                            qu1, qv0, 64.0f, 4.0f, 0.0f,
                            qu0, qv0, 0.0f,  4.0f, 0.0f);
    } else {
        if (!s_sampler) return;
        const int G = LodSampler::G;
        const int N = LodSampler::TILE_CELLS;
        const float STEP = (float)LodSampler::CELL_STEP;

        static LodCell C[G][G];
        s_sampler->sampleTile(tx, tz, C);

        // 1. Block-aligned greedy X-merged top surface quads (capped span preserves 1:1 mip texel scale)
        for (int gz = 1; gz <= N; gz++) {
            int gx = 1;
            while (gx <= N) {
                const LodCell& cell = C[gx][gz];
                int maxRun = (cell.kind == LS_WATER || cell.kind == LS_SAND) ? 4 : 2;
                int runEnd = gx + 1;
                while (runEnd <= N && (runEnd - gx) < maxRun &&
                       C[runEnd][gz].h    == cell.h &&
                       C[runEnd][gz].col  == cell.col &&
                       C[runEnd][gz].row  == cell.row &&
                       C[runEnd][gz].tint == cell.tint) {
                    runEnd++;
                }
                float x0 = (float)(gx - 1) * STEP;
                float x1 = (float)(runEnd - 1) * STEP;
                float z0 = (float)(gz - 1) * STEP;
                float z1 = z0 + STEP;
                float y  = cell.h;
                short qu0, qv0, qu1, qv1;
                tileUvRectQ(cell.col, cell.row, &qu0, &qv0, &qu1, &qv1);
                unsigned int lit = mulColor(cell.tint, skyCol);
                emitLodQuadExplicit(n, cell.tint, lit,
                                    qu0, qv1, x0, y, z1,
                                    qu1, qv1, x1, y, z1,
                                    qu1, qv0, x1, y, z0,
                                    qu0, qv0, x0, y, z0);
                gx = runEnd;
            }
        }

        // 2. Vertical cliff & step skirts wherever height drops to a neighbor
        for (int gx = 1; gx <= N; gx++) {
            for (int gz = 1; gz <= N; gz++) {
                const LodCell& cell = C[gx][gz];
                float h = cell.h;
                float x0 = (float)(gx - 1) * STEP, x1 = x0 + STEP;
                float z0 = (float)(gz - 1) * STEP, z1 = z0 + STEP;

                auto emitSkirt = [&](float nh, unsigned int shade,
                                     float ax, float az, float bx, float bz) {
                    if (h <= nh + 0.25f) return;
                    int drop = (int)(h - nh + 0.5f);
                    unsigned char sc, sr; unsigned int st;
                    pickSkirtTex(cell, drop, &sc, &sr, &st);
                    short qu0, qv0, qu1, qv1;
                    tileUvRectQ(sc, sr, &qu0, &qv0, &qu1, &qv1);
                    unsigned int unlit = lodShade(st, shade);
                    emitLodQuadExplicit(n, unlit, mulColor(unlit, skyCol),
                                        qu0, qv1, ax, nh, az,
                                        qu0, qv0, ax, h,  az,
                                        qu1, qv0, bx, h,  bz,
                                        qu1, qv1, bx, nh, bz);
                };

                // -X (F_LEFT: 0xFF999999)
                emitSkirt(C[gx - 1][gz].h, 0xFF999999u, x0, z1, x0, z0);
                // +X (F_RIGHT: 0xFF999999)
                emitSkirt(C[gx + 1][gz].h, 0xFF999999u, x1, z0, x1, z1);
                // -Z (F_BACK: 0xFFCCCCCC)
                emitSkirt(C[gx][gz - 1].h, 0xFFCCCCCCu, x0, z0, x1, z0);
                // +Z (F_FORWARD: 0xFFCCCCCC)
                emitSkirt(C[gx][gz + 1].h, 0xFFCCCCCCu, x1, z1, x0, z1);
            }
        }
    }

    if (n <= 0) return;
    const int poolCap = g_lowMemPsp ? 80 : LOD_POOL_N;
    t->verts = (LodVertex*)memalign(64, (size_t)n * sizeof(LodVertex));
    while (!t->verts && evictOldestTile(poolCap)) {
        t->verts = (LodVertex*)memalign(64, (size_t)n * sizeof(LodVertex));
    }
    t->unlitColors = t->verts ? (unsigned int*)malloc((size_t)n * sizeof(unsigned int)) : 0;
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

static LodTile* allocTileSlot(int poolCap) {
    int oldest = 0;
    unsigned int oldestTick = 0xFFFFFFFFu;
    for (int i = 0; i < poolCap; i++) {
        if (!s_pool[i].used) return &s_pool[i];
        if (s_pool[i].lastFrame < oldestTick) {
            oldestTick = s_pool[i].lastFrame;
            oldest = i;
        }
    }
    return &s_pool[oldest];
}

static bool evictOldestTile(int poolCap) {
    int oldest = -1;
    unsigned int oldestTick = 0xFFFFFFFFu;
    for (int i = 0; i < poolCap; i++) {
        if (!s_pool[i].used) continue;
        if (s_pool[i].lastFrame < oldestTick) {
            oldestTick = s_pool[i].lastFrame;
            oldest = i;
        }
    }
    if (oldest < 0) return false;
    freeTile(&s_pool[oldest]);
    return true;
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

    const int poolCap = g_lowMemPsp ? 80 : LOD_POOL_N;
    if (g_lowMemPsp) {
        for (int i = poolCap; i < LOD_POOL_N; i++) {
            if (s_pool[i].used) freeTile(&s_pool[i]);
        }
    }

    const int ptx = (int)floorf(camX / 64.0f);
    const int ptz = (int)floorf(camZ / 64.0f);
    const float fogClip = lodFarDist * 0.96f;
    const int radTiles = (int)ceilf(fogClip / 64.0f);
    const float maxD2 = (fogClip + 46.0f) * (fogClip + 46.0f);
    const float innerSkip = (realViewDist > 54.0f) ? (realViewDist - 50.0f) : 0.0f;
    const float innerSkip2 = innerSkip * innerSkip;

    float fLen = sqrtf(fwdX * fwdX + fwdZ * fwdZ);
    bool doCone = (fLen > 0.25f);
    float nfx = doCone ? (fwdX / fLen) : 0.0f;
    float nfz = doCone ? (fwdZ / fLen) : 1.0f;
    float hHalfRad = (fovDeg * 0.5f * 1.48f) * (3.14159265f / 180.0f);
    if (hHalfRad > 1.40f) hHalfRad = 1.40f;
    const float minCos = cosf(hHalfRad);

    int bestBuildTx = 0, bestBuildTz = 0;
    float bestBuildD2 = 1e30f;
    bool haveBuild = false;

    const bool useTex = g_haveTerrain && g_terrain.data != 0;
    const bool useMip = useTex && !g_noMipmap && g_terrain.mipCount > 0;
    if (useTex) {
        if (useMip) {
            textureBind(&g_terrain);
            sceGuTexFilter(GU_NEAREST_MIPMAP_NEAREST, GU_NEAREST);
        } else {
            textureBindNoMip(&g_terrain);
        }
    } else {
        sceGuDisable(GU_TEXTURE_2D);
    }

    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_FALSE);
    sceGuEnable(GU_CULL_FACE);
    sceGuFrontFace(GU_CCW);

    int relightBudget = 2;
    int lastMipLvl = -1;
    const float midMipD2 = (lodFarDist * 0.40f) * (lodFarDist * 0.40f);
    const unsigned int fmt = GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D;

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
                float dot = (rx * nfx + rz * nfz) + 46.0f;
                if (dot < dist * minCos) continue;
            }

            if ((t->litSkyDarken != g_skyDarken || t->litGamma != g_brightGamma) && relightBudget > 0) {
                relightTile(t);
                relightBudget--;
            }

            if (t->vertCount <= 0 || !t->verts) continue;

            if (useMip) {
                int wantMip = (d2 >= midMipD2 && g_terrain.mipCount >= 2) ? 2 : 1;
                if (wantMip > g_terrain.mipCount) wantMip = g_terrain.mipCount;
                if (wantMip != lastMipLvl) {
                    lastMipLvl = wantMip;
                    sceGuTexLevelMode(GU_TEXTURE_CONST, (float)wantMip);
                }
            }

            ScePspFMatrix4 m;
            m.x.x = LOD_MODEL_SCALE; m.x.y = 0.0f;            m.x.z = 0.0f;            m.x.w = 0.0f;
            m.y.x = 0.0f;            m.y.y = LOD_MODEL_SCALE; m.y.z = 0.0f;            m.y.w = 0.0f;
            m.z.x = 0.0f;            m.z.y = 0.0f;            m.z.z = LOD_MODEL_SCALE; m.z.w = 0.0f;
            m.w.x = (float)(tx * 64) - g_relBaseX;
            m.w.y = -g_relBaseY;
            m.w.z = (float)(tz * 64) - g_relBaseZ;
            m.w.w = 1.0f;
            sceGumMatrixMode(GU_MODEL);
            sceGumLoadMatrix(&m);
            sceGumDrawArray(GU_TRIANGLES, fmt, t->vertCount, 0, t->verts);
        }
    }

    if (useMip) textureMipAuto();

    extern unsigned int g_lastRebuildUs;
    extern bool worldStreamBusy();
    if (haveBuild && g_lastRebuildUs < 2200u && !worldStreamBusy()) {
        LodTile* slot = allocTileSlot(poolCap);
        buildTile(slot, bestBuildTx, bestBuildTz, isFlat);
    }

    sceGuEnable(GU_TEXTURE_2D);
}
