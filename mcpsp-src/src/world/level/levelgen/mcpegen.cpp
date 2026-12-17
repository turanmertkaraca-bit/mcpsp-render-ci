#include "world/level/levelgen/mcpegen.h"
#include "world/level/chunk/chunk_cache.h"
#include "world/level/levelgen/features.h"
#include "world/level/levelgen/caves.h"
#include "world/level/levelgen/gen_features.h"
#include "world/level/levelgen/PerlinNoise.h"
#include "world/level/world.h"

#include <stdlib.h>
#include <math.h>
#include <pspkernel.h>
#include <pspthreadman.h>

#include "world/level/levelgen/mcpegen_internal.h"
#include "world/level/levelgen/biome.h"

#define MCPE_DEPTH    128
#define NCELL_W       4
#define NCELL_H       8

McpeGen::McpeGen(long seed)
  : random(seed),
    rndTemp((long)((unsigned int)seed * 9871u)),
    rndDownfall((long)((unsigned int)seed * 39811u)),
    rndNoise((long)((unsigned int)seed * 543321u)),
    lperlinNoise1(&random, 16), lperlinNoise2(&random, 16), perlinNoise1(&random, 8),
    perlinNoise2(&random, 4), perlinNoise3(&random, 4),
    scaleNoise(&random, 10), depthNoise(&random, 16), forestNoise(&random, 8),
    temperatureMap(&rndTemp, 4), downfallMap(&rndDownfall, 4), noiseMap(&rndNoise, 2),
    rndSky((long)((unsigned int)seed * 7919u)), skyBottom0(&rndSky, 8), skyBottom1(&rndSky, 8),
    mSky(false),
    buffer(0), pnr(0), ar(0), br(0), sr(0), dr(0),
    rawTemp(0), rawDownfall(0), rawNoise(0), hTemp(0), hDown(0), hNoise(0), worldSeed(seed)
{
    buffer = new float[1024];
}

McpeGen::~McpeGen() {
    delete[] buffer; delete[] pnr; delete[] ar; delete[] br; delete[] sr; delete[] dr;
    delete[] rawTemp; delete[] rawDownfall; delete[] rawNoise;
    delete[] hTemp; delete[] hDown; delete[] hNoise;
}

static inline void computeColumnDensity(
    long seed, int wx, int wz, int ySize,
    float pnrVal, float arVal, float brVal, float drVal,
    int yy, float* outVal, float* cachedYCenter, float* cachedVar, bool initNode)
{
    (void)pnrVal; (void)arVal; (void)brVal; (void)drVal; (void)yy; (void)outVal;
    (void)seed; (void)wx; (void)wz; (void)ySize; (void)cachedYCenter; (void)cachedVar; (void)initNode;
}

static void evalNodeTerrainParams(long seed, int wx, int wz, float drVal, int ySize,
                                  float* outYCenter, float* outScale)
{
    float avgRoot = 0.0f, avgVar = 0.1f;
    terrainBiomeParabolic(seed, wx, wz, &avgRoot, &avgVar);

    float d = drVal / 8000.0f;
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

    *outYCenter = yCenter;
    *outScale = sc;
}

float* McpeGen::getHeights(int x, int y, int z, int xSize, int ySize, int zSize) {
    float s = 1 * 684.412f;
    float hs = 1 * 684.412f;

    dr  = depthNoise.getRegion(dr, x, z, xSize, zSize, 200.0f, 200.0f, 0.5f);
    pnr = perlinNoise1.getRegion(pnr, (float)x, (float)y, (float)z, xSize, ySize, zSize, s / 80.0f, hs / 160.0f, s / 80.0f);
    ar  = lperlinNoise1.getRegion(ar, (float)x, (float)y, (float)z, xSize, ySize, zSize, s, hs, s);
    br  = lperlinNoise2.getRegion(br, (float)x, (float)y, (float)z, xSize, ySize, zSize, s, hs, s);

    int p = 0;
    int pp = 0;

    for (int xx = 0; xx < xSize; xx++) {
        for (int zz = 0; zz < zSize; zz++) {
            float yCenter = 8.5f, scale = 0.45f;
            if (mSky) {
                yCenter = ySize * 0.5f;
                scale = 0.65f;
            } else {
                const int wx = (x + xx) * NCELL_W;
                const int wz = (z + zz) * NCELL_W;
                evalNodeTerrainParams(worldSeed, wx, wz, dr[pp], ySize, &yCenter, &scale);
            }
            pp++;

            for (int yy = 0; yy < ySize; yy++) {
                float val = 0;
                float yOffs = (yy - yCenter) * 12.0f / scale;
                if (yOffs < 0) yOffs *= 4.0f;

                float bb = ar[p] / 512.0f;
                float cc = br[p] / 512.0f;
                float v = (pnr[p] / 10.0f + 1.0f) * 0.5f;
                if (v < 0) val = bb;
                else if (v > 1) val = cc;
                else val = bb + (cc - bb) * v;
                val -= yOffs;

                if (yy > ySize - 4) {
                    float slide = (yy - (ySize - 4)) / (4.0f - 1.0f);
                    val = val * (1.0f - slide) + -10.0f * slide;
                }

                buffer[p] = val;
                p++;
            }
        }
    }
    return buffer;
}

int McpeGen::sampleHeightAt(int wx, int wz) {
    const int cx4 = (wx >= 0) ? (wx >> 2) : -(((-wx) + 3) >> 2);
    const int cz4 = (wz >= 0) ? (wz >> 2) : -(((-wz) + 3) >> 2);
    const int lx = wx - (cx4 << 2);
    const int lz = wz - (cz4 << 2);
    const int xSize = 2, ySize = 128 / NCELL_H + 1, zSize = 2;

    float dBuf[4];
    float pnrBuf[4 * 17], arBuf[4 * 17], brBuf[4 * 17];
    float s = 684.412f;
    depthNoise.getRegion(dBuf, cx4, cz4, xSize, zSize, 200.0f, 200.0f, 0.5f);
    perlinNoise1.getRegion(pnrBuf, (float)cx4, 0.0f, (float)cz4, xSize, ySize, zSize, s / 80.0f, s / 160.0f, s / 80.0f);
    lperlinNoise1.getRegion(arBuf, (float)cx4, 0.0f, (float)cz4, xSize, ySize, zSize, s, s, s);
    lperlinNoise2.getRegion(brBuf, (float)cx4, 0.0f, (float)cz4, xSize, ySize, zSize, s, s, s);

    float colDens[4][17];
    int p = 0, pp = 0;
    for (int xx = 0; xx < 2; xx++) {
        for (int zz = 0; zz < 2; zz++) {
            float yc = 8.5f, sc = 0.45f;
            evalNodeTerrainParams(worldSeed, (cx4 + xx) * NCELL_W, (cz4 + zz) * NCELL_W, dBuf[pp], ySize, &yc, &sc);
            pp++;
            for (int yy = 0; yy < ySize; yy++) {
                float yOffs = (yy - yc) * 12.0f / sc;
                if (yOffs < 0) yOffs *= 4.0f;
                float bb = arBuf[p] / 512.0f;
                float cc = brBuf[p] / 512.0f;
                float v = (pnrBuf[p] / 10.0f + 1.0f) * 0.5f;
                float val = (v < 0.0f) ? bb : (v > 1.0f) ? cc : (bb + (cc - bb) * v);
                val -= yOffs;
                if (yy > ySize - 4) {
                    float slide = (yy - (ySize - 4)) / 3.0f;
                    val = val * (1.0f - slide) - 10.0f * slide;
                }
                colDens[xx * 2 + zz][yy] = val;
                p++;
            }
        }
    }

    const float fx = (float)lx * 0.25f;
    const float fz = (float)lz * 0.25f;
    int topSolid = 1;
    for (int yc = 15; yc >= 0; yc--) {
        float yStep = 1.0f / (float)NCELL_H;
        float s0 = colDens[0][yc], s1 = colDens[1][yc], s2 = colDens[2][yc], s3 = colDens[3][yc];
        float s0a = (colDens[0][yc + 1] - s0) * yStep;
        float s1a = (colDens[1][yc + 1] - s1) * yStep;
        float s2a = (colDens[2][yc + 1] - s2) * yStep;
        float s3a = (colDens[3][yc + 1] - s3) * yStep;
        for (int y = NCELL_H - 1; y >= 0; y--) {
            float v00 = s0 + s0a * y;
            float v01 = s1 + s1a * y;
            float v10 = s2 + s2a * y;
            float v11 = s3 + s3a * y;
            float v0 = v00 + (v10 - v00) * fx;
            float v1 = v01 + (v11 - v01) * fx;
            if (v0 + (v1 - v0) * fz > 0.0f) {
                topSolid = yc * NCELL_H + y;
                return topSolid + 1;
            }
        }
    }
    return 64;
}

void McpeGen::prepareChunk(World* w, int chunkX, int chunkZ) {
    (void)w;
    int xChunks = 16 / NCELL_W;
    int xSize = xChunks + 1;
    int ySize = 128 / NCELL_H + 1;
    int zSize = xChunks + 1;

    getHeights(chunkX * xChunks, 0, chunkZ * xChunks, xSize, ySize, zSize);
    if (mSky) { prepareSkyChunk(w, chunkX, chunkZ); return; }

    for (int xc = 0; xc < xChunks; xc++) {
        for (int zc = 0; zc < xChunks; zc++) {
            for (int yc = 0; yc < 128 / NCELL_H; yc++) {
                float yStep = 1 / (float) NCELL_H;
                float s0 = buffer[((xc + 0) * zSize + (zc + 0)) * ySize + (yc + 0)];
                float s1 = buffer[((xc + 0) * zSize + (zc + 1)) * ySize + (yc + 0)];
                float s2 = buffer[((xc + 1) * zSize + (zc + 0)) * ySize + (yc + 0)];
                float s3 = buffer[((xc + 1) * zSize + (zc + 1)) * ySize + (yc + 0)];

                float s0a = (buffer[((xc + 0) * zSize + (zc + 0)) * ySize + (yc + 1)] - s0) * yStep;
                float s1a = (buffer[((xc + 0) * zSize + (zc + 1)) * ySize + (yc + 1)] - s1) * yStep;
                float s2a = (buffer[((xc + 1) * zSize + (zc + 0)) * ySize + (yc + 1)] - s2) * yStep;
                float s3a = (buffer[((xc + 1) * zSize + (zc + 1)) * ySize + (yc + 1)] - s3) * yStep;

                for (int y = 0; y < NCELL_H; y++) {
                    float xStep = 1 / (float) NCELL_W;
                    float _s0 = s0;
                    float _s1 = s1;
                    float _s0a = (s2 - s0) * xStep;
                    float _s1a = (s3 - s1) * xStep;

                    for (int x = 0; x < NCELL_W; x++) {
                        float zStep = 1 / (float) NCELL_W;
                        float val = _s0;
                        float vala = (_s1 - _s0) * zStep;

                        for (int z = 0; z < NCELL_W; z++) {
                            int lx = xc * NCELL_W + x;
                            int lz = zc * NCELL_W + z;
                            int gy = yc * NCELL_H + y;

                            float temp = mTemp[lx * 16 + lz];
                            unsigned char id;
                            if (val > 0)        id = BLOCK_STONE;
                            else if (gy < 64)   id = (temp <= 0.15f && gy >= 63) ? BLOCK_ICE : BLOCK_CALM_WATER;
                            else                id = BLOCK_AIR;

                            rawChunk[(lx << 11) | (lz << 7) | gy] = id;
                            val += vala;
                        }
                        _s0 += _s0a;
                        _s1 += _s1a;
                    }
                    s0 += s0a; s1 += s1a; s2 += s2a; s3 += s3a;
                }
            }
        }
    }
}

static const int kSkySea[2]   = { 96, 48 };
static const int kSkyShift[2] = { 32, -16 };
static const float SKY_BOTTOM_DEPTH = 20.0f;
static const int SKY_ORE_DEPTH = 24;

static inline float skyDensity(const float* buffer, int lx, int yy, int lz) {
    if (yy < 0) return 1.0f;
    if (yy >= MCPE_DEPTH) return -1.0f;
    const int ySize = MCPE_DEPTH / NCELL_H + 1, zSize = 16 / NCELL_W + 1;
    const int xc = lx / NCELL_W, zc = lz / NCELL_W, yc = yy / NCELL_H;
    const float fx = (float)(lx % NCELL_W) / NCELL_W;
    const float fz = (float)(lz % NCELL_W) / NCELL_W;
    const float fy = (float)(yy % NCELL_H) / NCELL_H;
    #define SKY_AT(X, Z, Y) buffer[((xc + (X)) * zSize + (zc + (Z))) * ySize + (yc + (Y))]
    const float c00 = SKY_AT(0, 0, 0) + (SKY_AT(0, 0, 1) - SKY_AT(0, 0, 0)) * fy;
    const float c01 = SKY_AT(0, 1, 0) + (SKY_AT(0, 1, 1) - SKY_AT(0, 1, 0)) * fy;
    const float c10 = SKY_AT(1, 0, 0) + (SKY_AT(1, 0, 1) - SKY_AT(1, 0, 0)) * fy;
    const float c11 = SKY_AT(1, 1, 0) + (SKY_AT(1, 1, 1) - SKY_AT(1, 1, 0)) * fy;
    #undef SKY_AT
    const float c0 = c00 + (c10 - c00) * fx;
    const float c1 = c01 + (c11 - c01) * fx;
    return c0 + (c1 - c0) * fz;
}

void McpeGen::prepareSkyChunk(World* w, int chunkX, int chunkZ) {
    (void)w;
    for (int lx = 0; lx < 16; lx++)
    for (int lz = 0; lz < 16; lz++) {
        const int gx = chunkX * 16 + lx, gz = chunkZ * 16 + lz;
        unsigned char* col = rawChunk + ((lx << 11) | (lz << 7));
        for (int y = 0; y < WORLD_H; y++) col[y] = BLOCK_AIR;
        for (int L = 0; L < 2; L++) {
            float bot = (L == 0 ? skyBottom0 : skyBottom1).getValue(gx * 0.0625f, gz * 0.0625f);
            const int yMin = kSkySea[L] - (int)(SKY_BOTTOM_DEPTH + bot * 6.0f);
            for (int y = yMin; y < WORLD_H; y++) {
                if (y < kSkySea[L]) col[y] = BLOCK_CALM_WATER;
                if (skyDensity(buffer, lx, y - kSkyShift[L], lz) > 0.0f) col[y] = BLOCK_STONE;
            }
        }
    }
}

static const int SKY_LAVA_ODDS = 12;
static int g_skyLavaLakes = 0;
static int g_skyWaterLakes = 0;

static bool skyLiquidIn(World* w, int x, int z, bool lava) {
    for (int xx = x - 8; xx < x + 8; xx++)
    for (int zz = z - 8; zz < z + 8; zz++)
    for (int y = 0; y < WORLD_H; y++) {
        const unsigned char b = worldBlock(w, xx, y, zz);
        if (lava ? isLavaId(b) : isWaterId(b)) return true;
    }
    return false;
}

void McpeGen::buildSurfacesChunk(World* w, int chunkX, int chunkZ) {
    (void)w;
    const int waterHeight = 64;
    int xOffs = chunkX, zOffs = chunkZ;
    random.setSeed((long)(xOffs * 341872712l + zOffs * 132899541l));
    float s = 1 / 32.0f;
    perlinNoise2.getRegion(sandBuffer,   (float)(xOffs * 16), (float)(zOffs * 16), 0, 16, 16, 1, s,     s,     1);
    perlinNoise2.getRegion(gravelBuffer, (float)(xOffs * 16), 109.01340f, (float)(zOffs * 16), 16, 1, 16, s,     1,     s);
    perlinNoise3.getRegion(depthBuffer,  (float)(xOffs * 16), (float)(zOffs * 16), 0, 16, 16, 1, s * 2, s * 2, s * 2);

    for (int x = 0; x < 16; x++) {
        for (int z = 0; z < 16; z++) {
            const int bIdx = x * 16 + z;
            BiomeId biome = (BiomeId)mBiome[bIdx];
            unsigned char bTop, bMat;
            biomeSurface(biome, &bTop, &bMat);

            bool sand   = (sandBuffer[z + x * 16]   + random.nextFloat() * 0.2f) > 0.0f;
            bool gravel = (gravelBuffer[z + x * 16] + random.nextFloat() * 0.2f) > 3.2f;
            int  runDepth = (int)(depthBuffer[z + x * 16] / 3.0f + 3.0f + random.nextFloat() * 0.25f);
            if (runDepth < 2) runDepth = 2;

            int run = -1;
            unsigned char top = bTop;
            unsigned char material = bMat;
            unsigned char* col = rawChunk + ((x << 11) | (z << 7));

            if (!mSky) {
                for (int y = waterHeight - 1; y <= waterHeight + 1; y++) {
                    if (col[y] == BLOCK_STONE &&
                        (col[y - 1] == BLOCK_CALM_WATER || col[y - 1] == BLOCK_AIR) &&
                        col[y + 1] == BLOCK_AIR) {
                        col[y] = (y < waterHeight) ? BLOCK_CALM_WATER : BLOCK_AIR;
                    }
                }
            }

            for (int y = 127; y >= 0; y--) {
                unsigned char* cell = &col[y];

                if (y <= random.nextInt(5) && !mSky) {
                    *cell = BLOCK_BEDROCK;
                } else {
                    unsigned char old = *cell;
                    if (old == BLOCK_AIR || old == BLOCK_CALM_WATER || old == BLOCK_ICE) {
                        run = -1;
                    } else if (old == BLOCK_STONE) {
                        if (run == -1) {
                            top = bTop;
                            material = bMat;
                            const bool waterAbove = (!mSky && y < 127 && (col[y + 1] == BLOCK_CALM_WATER || col[y + 1] == BLOCK_ICE));
                            if (!mSky && biome == B_EXTREME_HILLS && y > 92) {
                                top = BLOCK_STONE;
                                material = BLOCK_STONE;
                            } else if (!mSky && biome == B_MESA && y >= waterHeight) {
                                top = (y > 74) ? BLOCK_SANDSTONE : BLOCK_SAND;
                                material = BLOCK_SANDSTONE;
                            } else if (!mSky && (biome == B_BEACH || biome == B_RIVER || biome == B_OCEAN || biome == B_DEEP_OCEAN) &&
                                       y >= waterHeight - 4 && y <= waterHeight + 2) {
                                if (gravel && biome != B_BEACH) {
                                    top = BLOCK_GRAVEL;
                                    material = BLOCK_GRAVEL;
                                } else if (sand || biome == B_BEACH) {
                                    top = BLOCK_SAND;
                                    material = BLOCK_SAND;
                                }
                            }
                            run = runDepth;
                            if (mSky || !waterAbove) {
                                *cell = top;
                            } else {
                                *cell = (top == BLOCK_GRASS) ? BLOCK_DIRT : top;
                            }
                        } else if (run > 0) {
                            run--;
                            *cell = material;
                            if (run == 0 && material == BLOCK_SAND) {
                                run = random.nextInt(4) + 1;
                                material = BLOCK_SANDSTONE;
                            }
                        }
                    }
                }
            }
        }
    }
}

static int g_genMask = 0;

static void treeSavanna(World* w, Random& random, int x, int y, int z) {
    int h = 4 + random.nextInt(3);
    int b = worldBlock(w, x, y - 1, z);
    if (b != BLOCK_GRASS && b != BLOCK_DIRT) return;
    setBlock(w, x, y - 1, z, BLOCK_DIRT);
    int leanDx = random.nextInt(3) - 1;
    int leanDz = random.nextInt(3) - 1;
    if (leanDx == 0 && leanDz == 0) leanDx = 1;
    int tx = x, tz = z;
    for (int i = 0; i < h; i++) {
        if (i >= h - 2) { tx += leanDx; tz += leanDz; }
        if (!isSolidGen(worldBlock(w, tx, y + i, tz)))
            setBlock(w, tx, y + i, tz, BLOCK_LOG, LOG_JUNGLE);
    }
    int topY = y + h - 1;
    for (int dx = -2; dx <= 2; dx++) {
        for (int dz = -2; dz <= 2; dz++) {
            if (abs(dx) == 2 && abs(dz) == 2) continue;
            if (!isSolidGen(worldBlock(w, tx + dx, topY, tz + dz)))
                setBlock(w, tx + dx, topY, tz + dz, BLOCK_LEAVES, LEAF_JUNGLE);
        }
    }
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            if (!isSolidGen(worldBlock(w, tx + dx, topY + 1, tz + dz)))
                setBlock(w, tx + dx, topY + 1, tz + dz, BLOCK_LEAVES, LEAF_JUNGLE);
        }
    }
}

static void treeDarkOak(World* w, Random& random, int x, int y, int z) {
    int h = 5 + random.nextInt(3);
    int b = worldBlock(w, x, y - 1, z);
    if (b != BLOCK_GRASS && b != BLOCK_DIRT) return;
    setBlock(w, x, y - 1, z, BLOCK_DIRT);
    for (int yy = 0; yy < h; yy++) {
        for (int dx = 0; dx <= 1; dx++)
        for (int dz = 0; dz <= 1; dz++) {
            if (!isSolidGen(worldBlock(w, x + dx, y + yy, z + dz)))
                setBlock(w, x + dx, y + yy, z + dz, BLOCK_LOG, LOG_OAK);
        }
    }
    for (int yy = y + h - 2; yy <= y + h + 1; yy++) {
        int rad = (yy == y + h + 1) ? 1 : (yy == y + h) ? 2 : 3;
        for (int dx = -rad; dx <= rad + 1; dx++)
        for (int dz = -rad; dz <= rad + 1; dz++) {
            if (abs(dx) >= rad + 1 && abs(dz) >= rad + 1) continue;
            if (!isSolidGen(worldBlock(w, x + dx, yy, z + dz)))
                setBlock(w, x + dx, yy, z + dz, BLOCK_LEAVES, LEAF_OAK);
        }
    }
}

bool McpeGen::postProcessPhase(World* w, int chunkX, int chunkZ, int phase) {
    int xo = chunkX * 16, zo = chunkZ * 16;
    switch (phase) {
    case 0: {
    computeBiome(chunkX, chunkZ);
    mPhaseBiome = (int)mBiome[8 * 16 + 8];

    random.setSeed(worldSeed);
    int xScale = random.nextInt() / 2 * 2 + 1;
    int zScale = random.nextInt() / 2 * 2 + 1;
    unsigned int h = (unsigned int)chunkX * (unsigned int)xScale + (unsigned int)chunkZ * (unsigned int)zScale;
    random.setSeed((long)(int)(h ^ (unsigned int)worldSeed));

    if (mSky && random.nextInt(4) == 0) {
        int x = xo+random.nextInt(16)+8, y = random.nextInt(128), z = zo+random.nextInt(16)+8;
        lakeFeature(w, random, x, y, z, BLOCK_CALM_WATER);
        if (skyLiquidIn(w, x, z, false)) g_skyWaterLakes++;
    }

    if (mSky && random.nextInt(SKY_LAVA_ODDS) == 0) {
        int x = xo+random.nextInt(16)+8, y = random.nextInt(128), z = zo+random.nextInt(16)+8;
        lakeFeature(w, random, x, y, z, BLOCK_CALM_LAVA);
        if (skyLiquidIn(w, x, z, true)) g_skyLavaLakes++;
    }

    for (int i = 0; i < 8; i++) {
        int x = xo + random.nextInt(16), y = random.nextInt(128), z = zo + random.nextInt(16);
        clayFeature(w, random, x, y, z);
    }
    return false; }

    case 1: {
    auto oreY = [&](int y) -> int {
        if (!mSky) return y;
        const int layer = random.nextInt(2);
        return kSkySea[layer] - SKY_ORE_DEPTH + y * SKY_ORE_DEPTH / 64;
    };
    for (int i = 0; i < 20; i++) { int x = xo + random.nextInt(16), y = oreY(random.nextInt(128)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_DIRT, 32); }
    for (int i = 0; i < 10; i++) { int x = xo + random.nextInt(16), y = oreY(random.nextInt(128)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_GRAVEL, 32); }
    for (int i = 0; i < 24; i++) { int x = xo + random.nextInt(16), y = oreY(random.nextInt(128)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_ORE_COAL, 16); }
    for (int i = 0; i < 26; i++) { int x = xo + random.nextInt(16), y = oreY(random.nextInt(64)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_ORE_IRON, 8); }
    for (int i = 0; i < 4; i++)  { int x = xo + random.nextInt(16), y = oreY(random.nextInt(32)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_ORE_GOLD, 8); }
    for (int i = 0; i < 10; i++) { int x = xo + random.nextInt(16), y = oreY(random.nextInt(16)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_ORE_REDSTONE, 7); }
    for (int i = 0; i < 2; i++)  { int x = xo + random.nextInt(16), y = oreY(random.nextInt(16)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_ORE_DIAMOND, 7); }
    for (int i = 0; i < 2; i++)  { int x = xo + random.nextInt(16), y = oreY(random.nextInt(16) + random.nextInt(16)), z = zo + random.nextInt(16); oreFeature(w, random, x, y, z, BLOCK_ORE_LAPIS, 6); }
    return false; }

    case 2: {
    BiomeId biome = (BiomeId)mPhaseBiome;
    float fss = 0.5f;
    int oFor = (int)((forestNoise.getValue(xo * fss, zo * fss) / 8 + random.nextFloat() * 4 + 4) / 3);
    int forests = 0;
    if (random.nextInt(10) == 0) forests += 1;
    switch (biome) {
        case B_FOREST: case B_FOREST_HILLS: forests += oFor + 4; break;
        case B_BIRCH_FOREST:                forests += oFor + 4; break;
        case B_ROOFED_FOREST:               forests += oFor + 6; break;
        case B_JUNGLE:                      forests += oFor + 8; break;
        case B_TAIGA: case B_COLD_TAIGA:    forests += oFor + 3; break;
        case B_SWAMP:                       forests += 2; break;
        case B_SAVANNA:                     forests = (random.nextInt(3) == 0) ? 1 : 0; break;
        case B_EXTREME_HILLS:               forests += (random.nextInt(3) == 0) ? 1 : 0; break;
        case B_PLAINS:                      forests = (random.nextInt(14) == 0) ? 1 : 0; break;
        case B_DESERT: case B_DESERT_HILLS: case B_MESA: case B_BEACH:
        case B_ICE_PLAINS: case B_OCEAN: case B_DEEP_OCEAN:
            forests = -20; break;
        default: break;
    }
    for (int i = 0; i < forests; i++) {
        int tx = xo + random.nextInt(16) + 8, tz = zo + random.nextInt(16) + 8;
        int ty = heightmapAt(w, tx, tz);
        if (ty <= 63) continue;

        if (biome == B_TAIGA || biome == B_COLD_TAIGA) {
            if (random.nextInt(3) == 0) treePine(w, random, tx, ty, tz);
            else                        treeSpruce(w, random, tx, ty, tz);
        } else if (biome == B_BIRCH_FOREST) {
            treeBirch(w, random, tx, ty, tz);
        } else if (biome == B_ROOFED_FOREST) {
            if (random.nextInt(3) != 0) treeDarkOak(w, random, tx, ty, tz);
            else                        treeOak(w, random, tx, ty, tz);
        } else if (biome == B_JUNGLE) {
            treeJungle(w, random, tx, ty, tz);
        } else if (biome == B_SAVANNA) {
            treeSavanna(w, random, tx, ty, tz);
        } else if (biome == B_FOREST || biome == B_FOREST_HILLS) {
            if (random.nextInt(5) == 0) treeBirch(w, random, tx, ty, tz);
            else                        treeOak(w, random, tx, ty, tz);
        } else {
            treeOak(w, random, tx, ty, tz);
        }
    }
    return false; }

    case 3: {
    BiomeId biome = (BiomeId)mPhaseBiome;
    if (!biomeIsDesert(biome) && !biomeIsWatery(biome)) {
        int flCount = (biome == B_PLAINS || biome == B_FOREST || biome == B_BIRCH_FOREST) ? 3 : 2;
        for (int i = 0; i < flCount; i++) { int x = xo + random.nextInt(16) + 8, y = 120, z = zo + random.nextInt(16) + 8; flowerFeature(w, random, x, y, z, BLOCK_FLOWER); }
        int roseCount = (biome == B_PLAINS || biome == B_FOREST || biome == B_ROOFED_FOREST) ? 2 : 1;
        for (int i = 0; i < roseCount; i++) { if (random.nextInt(2) == 0) { int x = xo + random.nextInt(16) + 8, y = 120, z = zo + random.nextInt(16) + 8; flowerFeature(w, random, x, y, z, BLOCK_ROSE); } }
    }

    const bool extraVeg = genFeatureEnabled(g_genMask, GEN_FEATURE_VEGETATION);
    int grasses = 0;
    if (extraVeg && !biomeIsDesert(biome) && !biomeIsWatery(biome) && !biomeIsSnowy(biome)) {
        grasses = (biome == B_PLAINS || biome == B_SAVANNA) ? 12
                : (biome == B_JUNGLE) ? 16
                : (biome == B_FOREST || biome == B_BIRCH_FOREST || biome == B_ROOFED_FOREST) ? 6
                : (biome == B_TAIGA) ? 5 : 4;
    }
    for (int i = 0; i < grasses; i++) {
        int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8;
        unsigned char tg = (biome == B_JUNGLE || ((biome == B_TAIGA) && random.nextInt(2) == 0)) ? TG_FERN : TG_TALL_GRASS;
        tallGrassFeature(w, random, x, y, z, tg);
    }

    int deadBushes = extraVeg ? (biomeIsDesert(biome) ? 2 : (biome == B_SWAMP) ? 1 : 0) : 0;
    for (int i = 0; i < deadBushes; i++) { int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8; deadBushFeature(w, random, x, y, z); }

    int mushOdds = (biome == B_SWAMP || biome == B_ROOFED_FOREST) ? 1 : 4;
    if (random.nextInt(mushOdds) == 0) { int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8; mushroomFeature(w, random, x, y, z, BLOCK_MUSHROOM_BROWN); }
    if (random.nextInt(mushOdds * 2) == 0) { int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8; mushroomFeature(w, random, x, y, z, BLOCK_MUSHROOM_RED); }

    for (int i = 0; i < 10; i++) { int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8; reedsFeature(w, random, x, y, z); }

    #define PUMPKIN_PATCH_ODDS 96
    if (extraVeg && !biomeIsDesert(biome) && random.nextInt(PUMPKIN_PATCH_ODDS) == 0) {
        int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8;
        pumpkinFeature(w, random, x, y, z);
    }

    int cacti = (biome == B_DESERT || biome == B_DESERT_HILLS) ? 8 : (biome == B_MESA) ? 4 : 0;
    for (int i = 0; i < cacti; i++) { int x = xo + random.nextInt(16) + 8, y = random.nextInt(128), z = zo + random.nextInt(16) + 8; cactusFeature(w, random, x, y, z); }
    return false; }

    case 4: {
    if (mSky) return false;
    #define SPRING_WATER_TRIES 50
    #define SPRING_LAVA_TRIES  20
    for (int i = 0; i < SPRING_WATER_TRIES; i++) {
        int x = xo + random.nextInt(16) + 8, y = random.nextInt(random.nextInt(120) + 8), z = zo + random.nextInt(16) + 8;
        springFeature(w, x, y, z, BLOCK_WATER);
    }
    for (int i = 0; i < SPRING_LAVA_TRIES; i++) {
        int x = xo + random.nextInt(16) + 8, y = random.nextInt(random.nextInt(random.nextInt(112) + 8) + 8), z = zo + random.nextInt(16) + 8;
        springFeature(w, x, y, z, BLOCK_LAVA);
    }
    return false; }

    default: {
    snowCap(w, chunkX, chunkZ, mTemp);
    return true; }
    }
}

static McpeGen* g_gen = 0;
static long     g_genSeed = 0;

int worldGenSampleHeight(int wx, int wz) {
    if (g_gen) return g_gen->sampleHeightAt(wx, wz);
    return 64;
}

static void skyGuaranteeLake(World* w, Random& rnd, bool lava) {
    for (int attempt = 0; attempt < 256; attempt++) {
        const int r = 8 + attempt;
        const int x = WORLD_W / 2 + rnd.nextInt(2 * r + 1) - r;
        const int z = WORLD_D / 2 + rnd.nextInt(2 * r + 1) - r;
        if (x < 8 || z < 8 || x >= WORLD_W - 8 || z >= WORLD_D - 8) continue;
        int top = WORLD_H - 1;
        while (top > 0 && worldBlock(w, x, top, z) == BLOCK_AIR) top--;
        if (top <= 4 || !isSolidGen(worldBlock(w, x, top, z))) continue;
        lakeFeature(w, rnd, x, top + 1, z, lava ? BLOCK_CALM_LAVA : BLOCK_CALM_WATER);
        if (skyLiquidIn(w, x, z, lava)) return;
    }
}

void worldGuaranteeSkyLiquids(World* w, long seed) {
    Random rnd((long)((unsigned int)seed * 31337u));
    if (g_skyWaterLakes == 0) skyGuaranteeLake(w, rnd, false);
    if (g_skyLavaLakes == 0)  skyGuaranteeLake(w, rnd, true);
}

void worldGenInit(long seed, int genMask) {
    g_skyLavaLakes = 0;
    g_skyWaterLakes = 0;
    if (g_gen && g_genSeed == seed) { g_genMask = genMask; return; }
    worldGenFree();
    biomeCacheClear();
    g_gen = new (std::nothrow) McpeGen(seed);
    g_genSeed = seed;
    g_genMask = genMask;
}

void worldGenFree() {
    delete g_gen; g_gen = 0;
}

void chunkGenerateTerrain(World* w, int cx, int cz) {
    if (!g_gen) return;

    g_gen->random.setSeed((long)(int)((unsigned int)cx * 341872712u + (unsigned int)cz * 132899541u));
    g_gen->mSky = activeLevelSource().floatingIslands();
    g_gen->computeBiome(cx, cz);
    g_gen->prepareChunk(w, cx, cz);
    g_gen->buildSurfacesChunk(w, cx, cz);

    if (genFeatureEnabled(g_genMask, GEN_FEATURE_CAVES) &&
        activeLevelSource().genFeatureAllowed(GEN_FEATURE_CAVES)) {
        caveFeatureRaw(g_gen->rawChunk, g_genSeed, cx, cz);
        ravineFeatureRaw(g_gen->rawChunk, g_genSeed, cx, cz);
    }
    blockCommitChunk(w, worldSlotIndex(w, cx, cz), g_gen->rawChunk);
}

bool chunkPostProcessPhase(World* w, int cx, int cz, int phase) {
    if (!g_gen) return true;
    g_gen->mSky = activeLevelSource().floatingIslands();
    return g_gen->postProcessPhase(w, cx, cz, phase);
}

void worldGenerateMCPE(World* w, long seed, int genMask) {
    worldGenInit(seed, genMask);
    worldGenerateWindow(w);
}

void worldGenerateWindow(World* w) {
    unsigned int lastYield = sceKernelGetSystemTimeLow();
    if (worldFitsInWindow(w)) {
        const int side = WORLD_SIZE_CHUNKS;
        const int totalChunks = side * side;
        int doneChunks = 0;
        for (int cz = 0; cz < side; cz++)
        for (int cx = 0; cx < side; cx++) {
            worldGetChunk(w, cx, cz);
            doneChunks++;
            g_terrainProgress = (doneChunks * 50) / totalChunks;
            unsigned int now = sceKernelGetSystemTimeLow();
            if ((unsigned int)(now - lastYield) >= 16000u) {
                sceKernelDelayThread(100);
                lastYield = sceKernelGetSystemTimeLow();
            }
        }
        return;
    }

    // Center initial chunk generation around world origin (0, 0) where
    // worldFindSpawn() places the player, so the full visible + streaming ring
    // in all 4 directions is ready before gameplay begins (zero startup storm).
    extern int worldStreamRadius(const World* w);
    int r = worldStreamRadius(w);
    if (r < 5) r = 5;
    if (r > 7) r = 7;
    const int side = 2 * r + 1;
    const int totalChunks = side * side;
    int doneChunks = 0;
    for (int ring = 0; ring <= r; ring++) {
        for (int dz = -ring; dz <= ring; dz++) {
            for (int dx = -ring; dx <= ring; dx++) {
                if (ring > 0 && dx > -ring && dx < ring && dz > -ring && dz < ring) continue;
                worldGetChunk(w, dx, dz);
                doneChunks++;
                g_terrainProgress = (doneChunks * 50) / totalChunks;
                unsigned int now = sceKernelGetSystemTimeLow();
                if ((unsigned int)(now - lastYield) >= 16000u) {
                    sceKernelDelayThread(100);
                    lastYield = sceKernelGetSystemTimeLow();
                }
            }
        }
    }
}
