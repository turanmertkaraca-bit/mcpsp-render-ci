#include "world/level/levelgen/caves.h"
#include "world/level/levelgen/features.h"
#include "world/level/levelgen/Random.h"
#include "world/level/world.h"
#include <math.h>

#define MCPE_PI 3.14159265f

// Preallocated RNG slots for cave/ravine recursion depth 0..3 so chunk carving
// does zero heap allocations (Random is ~2.5 KB due to MT19937 state).
static Random s_caveRng[4];

struct ScopedCaveRng {
    Random* r;
    bool heap;
    ScopedCaveRng(long seed, int depth) : heap(depth >= 4) {
        r = heap ? new Random(seed) : &s_caveRng[depth];
        if (!heap) r->setSeed(seed);
    }
    ~ScopedCaveRng() { if (heap) delete r; }
};

static inline unsigned char caveReadBlock(World* w, const unsigned char* raw,
                                          int gx, int lx, int y, int gz, int lz) {
    return raw ? raw[(lx << 11) | (lz << 7) | y] : worldBlock(w, gx, y, gz);
}

static inline void caveWriteBlock(World* w, unsigned char* raw,
                                  int gx, int lx, int y, int gz, int lz, unsigned char id) {
    if (raw) raw[(lx << 11) | (lz << 7) | y] = id;
    else     setBlock(w, gx, y, gz, id);
}

static void caveAddTunnel(World* w, unsigned char* raw, Random& parentRandom,
                          int xOffs, int zOffs,
                          float xCave, float yCave, float zCave,
                          float thickness, float yRot, float xRot,
                          int step, int dist, float yScale, int depth) {
    float xMid = (float)(xOffs * 16 + 8);
    float zMid = (float)(zOffs * 16 + 8);
    float yRota = 0, xRota = 0;

    ScopedCaveRng hr(parentRandom.nextLong(), depth);
    Random& random = *hr.r;

    if (dist <= 0) {
        int maxDist = 8 * 16 - 16;
        dist = maxDist - random.nextInt(maxDist / 4);
    }
    bool singleStep = false;
    if (step == -1) { step = dist / 2; singleStep = true; }

    int splitPoint = random.nextInt(dist / 2) + dist / 4;
    bool steep = random.nextInt(6) == 0;

    for (; step < dist; step++) {
        float rad = 1.5f + sinf(step * MCPE_PI / dist) * thickness;
        float yRad = rad * yScale;

        float xc = cosf(xRot), xs = sinf(xRot);
        xCave += cosf(yRot) * xc;
        yCave += xs;
        zCave += sinf(yRot) * xc;

        xRot *= steep ? 0.92f : 0.7f;
        xRot += xRota * 0.1f;
        yRot += yRota * 0.1f;
        xRota *= 0.90f; yRota *= 0.75f;
        xRota += (random.nextFloat() - random.nextFloat()) * random.nextFloat() * 2;
        yRota += (random.nextFloat() - random.nextFloat()) * random.nextFloat() * 4;

        if (!singleStep && step == splitPoint && thickness > 1) {
            caveAddTunnel(w, raw, random, xOffs, zOffs, xCave, yCave, zCave,
                          random.nextFloat() * 0.5f + 0.5f, yRot - MCPE_PI / 2, xRot / 3, step, dist, 1.0f, depth + 1);
            caveAddTunnel(w, raw, random, xOffs, zOffs, xCave, yCave, zCave,
                          random.nextFloat() * 0.5f + 0.5f, yRot + MCPE_PI / 2, xRot / 3, step, dist, 1.0f, depth + 1);
            return;
        }
        if (!singleStep && random.nextInt(4) == 0) continue;

        {
            float xd = xCave - xMid, zd = zCave - zMid;
            float remaining = (float)(dist - step);
            float rr = (thickness + 2) + 16;
            if (xd * xd + zd * zd - (remaining * remaining) > rr * rr) return;
        }

        if (xCave < xMid - 16 - rad * 2 || zCave < zMid - 16 - rad * 2 ||
            xCave > xMid + 16 + rad * 2 || zCave > zMid + 16 + rad * 2) continue;

        int x0 = (int)floorf(xCave - rad) - xOffs * 16 - 1;
        int x1 = (int)floorf(xCave + rad) - xOffs * 16 + 1;
        int y0 = (int)floorf(yCave - yRad) - 1;
        int y1 = (int)floorf(yCave + yRad) + 1;
        int z0 = (int)floorf(zCave - rad) - zOffs * 16 - 1;
        int z1 = (int)floorf(zCave + rad) - zOffs * 16 + 1;

        if (x0 < 0) x0 = 0;
        if (x1 > 16) x1 = 16;
        if (y0 < 1) y0 = 1;
        if (y1 > 120) y1 = 120;
        if (z0 < 0) z0 = 0;
        if (z1 > 16) z1 = 16;

        bool detectedWater = false;
        for (int xx = x0; !detectedWater && xx < x1; xx++) {
            for (int zz = z0; !detectedWater && zz < z1; zz++) {
                for (int yy = y1 + 1; !detectedWater && yy >= y0 - 1; yy--) {
                    if (yy >= 0 && yy < WORLD_H &&
                        isWaterId(caveReadBlock(w, raw, xOffs * 16 + xx, xx, yy, zOffs * 16 + zz, zz))) {
                        detectedWater = true;
                    }
                    if (yy != y0 - 1 && xx != x0 && xx != x1 - 1 && zz != z0 && zz != z1 - 1) yy = y0;
                }
            }
        }
        if (detectedWater) continue;

        for (int xx = x0; xx < x1; xx++) {
            float xd = ((xx + xOffs * 16 + 0.5f) - xCave) / rad;
            for (int zz = z0; zz < z1; zz++) {
                float zd = ((zz + zOffs * 16 + 0.5f) - zCave) / rad;
                if (xd * xd + zd * zd >= 1) continue;
                bool hasGrass = false;
                int gx = xOffs * 16 + xx, gz = zOffs * 16 + zz;
                for (int yy = y1 - 1; yy >= y0; yy--) {
                    float yd = (yy + 0.5f - yCave) / yRad;
                    if (yd > -0.7f && xd * xd + yd * yd + zd * zd < 1) {
                        unsigned char block = caveReadBlock(w, raw, gx, xx, yy, gz, zz);
                        if (block == BLOCK_GRASS) hasGrass = true;
                        if (block == BLOCK_STONE || block == BLOCK_DIRT || block == BLOCK_GRASS) {
                            #define CAVE_LAVA_LEVEL 10
                            if (yy < CAVE_LAVA_LEVEL) {
                                caveWriteBlock(w, raw, gx, xx, yy, gz, zz, BLOCK_LAVA);
                            } else {
                                caveWriteBlock(w, raw, gx, xx, yy, gz, zz, BLOCK_AIR);
                                if (hasGrass && caveReadBlock(w, raw, gx, xx, yy - 1, gz, zz) == BLOCK_DIRT)
                                    caveWriteBlock(w, raw, gx, xx, yy - 1, gz, zz, BLOCK_GRASS);
                            }
                        }
                    }
                }
            }
        }
        if (singleStep) break;
    }
}

static void caveAddRoom(World* w, unsigned char* raw, Random& random, int xOffs, int zOffs,
                        float xRoom, float yRoom, float zRoom) {
    caveAddTunnel(w, raw, random, xOffs, zOffs, xRoom, yRoom, zRoom,
                  1 + random.nextFloat() * 6, 0, 0, -1, -1, 0.5f, 1);
}

#define CAVE_RARITY 15
static void caveAddFeature(World* w, unsigned char* raw, Random& random, int x, int z, int xOffs, int zOffs) {
    int caves = random.nextInt(random.nextInt(random.nextInt(40) + 1) + 1);
    if (random.nextInt(CAVE_RARITY) != 0) caves = 0;

    for (int cave = 0; cave < caves; cave++) {
        float xCave = (float)(x * 16 + random.nextInt(16));
        float yCave = (float)(random.nextInt(random.nextInt(120) + 8));
        float zCave = (float)(z * 16 + random.nextInt(16));

        int tunnels = 1;
        if (random.nextInt(4) == 0) {
            caveAddRoom(w, raw, random, xOffs, zOffs, xCave, yCave, zCave);
            tunnels += random.nextInt(4);
        }

        for (int i = 0; i < tunnels; i++) {
            float yRot = random.nextFloat() * MCPE_PI * 2;
            float xRot = ((random.nextFloat() - 0.5f) * 2) / 8;
            float thickness = random.nextFloat() * 2 + random.nextFloat();
            caveAddTunnel(w, raw, random, xOffs, zOffs, xCave, yCave, zCave, thickness, yRot, xRot, 0, 0, 1.0f, 1);
        }
    }
}

static void caveFeatureImpl(World* w, unsigned char* raw, long worldSeed, int chunkX, int chunkZ) {
    ScopedCaveRng hr(worldSeed, 0);
    Random& random = *hr.r;
    long xScale = random.nextLong() / 2 * 2 + 1;
    long zScale = random.nextLong() / 2 * 2 + 1;
    const int r = 8;
    for (int x = chunkX - r; x <= chunkX + r; x++) {
        for (int z = chunkZ - r; z <= chunkZ + r; z++) {
            random.setSeed((x * xScale + z * zScale) ^ worldSeed);
            caveAddFeature(w, raw, random, x, z, chunkX, chunkZ);
        }
    }
}

void caveFeature(World* w, long worldSeed, int chunkX, int chunkZ) {
    caveFeatureImpl(w, 0, worldSeed, chunkX, chunkZ);
}

void caveFeatureRaw(unsigned char* raw, long worldSeed, int chunkX, int chunkZ) {
    caveFeatureImpl(0, raw, worldSeed, chunkX, chunkZ);
}

// Java 1.7.10 MapGenRavine port
static void ravineCarve(World* w, unsigned char* raw, long seed, int xOffs, int zOffs,
                        float xRav, float yRav, float zRav,
                        float thickness, float yRot, float xRot,
                        int step, int dist, float yScale) {
    ScopedCaveRng hr(seed, 1);
    Random& random = *hr.r;
    float xMid = (float)(xOffs * 16 + 8);
    float zMid = (float)(zOffs * 16 + 8);
    float yRota = 0.0f, xRota = 0.0f;
    if (dist <= 0) {
        int maxDist = 8 * 16 - 16;
        dist = maxDist - random.nextInt(maxDist / 4);
    }
    bool singleStep = false;
    if (step == -1) { step = dist / 2; singleStep = true; }

    float ledge[128];
    float f = 1.0f;
    for (int y = 0; y < 128; y++) {
        if (y == 0 || random.nextInt(3) == 0) f = 1.0f + random.nextFloat() * random.nextFloat();
        ledge[y] = f * f;
    }

    for (; step < dist; step++) {
        float rad = 1.5f + sinf((float)step * MCPE_PI / (float)dist) * thickness;
        float yRad = rad * yScale;
        rad *= random.nextFloat() * 0.25f + 0.75f;
        yRad *= random.nextFloat() * 0.25f + 0.75f;
        float xc = cosf(xRot), xs = sinf(xRot);
        xRav += cosf(yRot) * xc;
        yRav += xs;
        zRav += sinf(yRot) * xc;
        xRot *= 0.7f;
        xRot += xRota * 0.05f;
        yRot += yRota * 0.05f;
        xRota *= 0.8f; yRota *= 0.5f;
        xRota += (random.nextFloat() - random.nextFloat()) * random.nextFloat() * 2.0f;
        yRota += (random.nextFloat() - random.nextFloat()) * random.nextFloat() * 4.0f;
        if (!singleStep && random.nextInt(4) == 0) continue;

        float xd = xRav - xMid, zd = zRav - zMid;
        float rem = (float)(dist - step);
        float rr = (thickness + 2.0f) + 16.0f;
        if (xd * xd + zd * zd - rem * rem > rr * rr) return;

        if (xRav < xMid - 16.0f - rad * 2.0f || zRav < zMid - 16.0f - rad * 2.0f ||
            xRav > xMid + 16.0f + rad * 2.0f || zRav > zMid + 16.0f + rad * 2.0f) continue;

        int x0 = (int)floorf(xRav - rad) - xOffs * 16 - 1;
        int x1 = (int)floorf(xRav + rad) - xOffs * 16 + 1;
        int y0 = (int)floorf(yRav - yRad) - 1;
        int y1 = (int)floorf(yRav + yRad) + 1;
        int z0 = (int)floorf(zRav - rad) - zOffs * 16 - 1;
        int z1 = (int)floorf(zRav + rad) - zOffs * 16 + 1;
        if (x0 < 0) x0 = 0; if (x1 > 16) x1 = 16;
        if (y0 < 1) y0 = 1; if (y1 > 120) y1 = 120;
        if (z0 < 0) z0 = 0; if (z1 > 16) z1 = 16;

        bool hitWater = false;
        for (int xx = x0; !hitWater && xx < x1; xx++) {
            for (int zz = z0; !hitWater && zz < z1; zz++) {
                for (int yy = y1 + 1; !hitWater && yy >= y0 - 1; yy--) {
                    if (yy >= 0 && yy < WORLD_H &&
                        isWaterId(caveReadBlock(w, raw, xOffs * 16 + xx, xx, yy, zOffs * 16 + zz, zz))) {
                        hitWater = true;
                    }
                    if (yy != y0 - 1 && xx != x0 && xx != x1 - 1 && zz != z0 && zz != z1 - 1) yy = y0;
                }
            }
        }
        if (hitWater) continue;

        for (int xx = x0; xx < x1; xx++) {
            float dx = ((float)(xx + xOffs * 16) + 0.5f - xRav) / rad;
            for (int zz = z0; zz < z1; zz++) {
                float dz = ((float)(zz + zOffs * 16) + 0.5f - zRav) / rad;
                if (dx * dx + dz * dz >= 1.0f) continue;
                bool hasGrass = false;
                int gx = xOffs * 16 + xx, gz = zOffs * 16 + zz;
                for (int yy = y1 - 1; yy >= y0; yy--) {
                    float dy = ((float)yy + 0.5f - yRav) / yRad;
                    if ((dx * dx + dz * dz) * ledge[yy & 127] + dy * dy / 6.0f < 1.0f) {
                        unsigned char block = caveReadBlock(w, raw, gx, xx, yy, gz, zz);
                        if (block == BLOCK_GRASS) hasGrass = true;
                        if (block == BLOCK_STONE || block == BLOCK_DIRT || block == BLOCK_GRASS) {
                            if (yy < 10) {
                                caveWriteBlock(w, raw, gx, xx, yy, gz, zz, BLOCK_LAVA);
                            } else {
                                caveWriteBlock(w, raw, gx, xx, yy, gz, zz, BLOCK_AIR);
                                if (hasGrass && caveReadBlock(w, raw, gx, xx, yy - 1, gz, zz) == BLOCK_DIRT)
                                    caveWriteBlock(w, raw, gx, xx, yy - 1, gz, zz, BLOCK_GRASS);
                            }
                        }
                    }
                }
            }
        }
        if (singleStep) break;
    }
}

static void ravineFeatureImpl(World* w, unsigned char* raw, long worldSeed, int chunkX, int chunkZ) {
    ScopedCaveRng hr(worldSeed, 0);
    Random& random = *hr.r;
    long xScale = random.nextLong() / 2 * 2 + 1;
    long zScale = random.nextLong() / 2 * 2 + 1;
    const int r = 8;
    for (int x = chunkX - r; x <= chunkX + r; x++) {
        for (int z = chunkZ - r; z <= chunkZ + r; z++) {
            random.setSeed((x * xScale + z * zScale) ^ (worldSeed ^ 0x51A7F9D3L));
            if (random.nextInt(50) == 0) {
                float xRav = (float)(x * 16 + random.nextInt(16));
                float yRav = (float)(random.nextInt(random.nextInt(40) + 8) + 20);
                float zRav = (float)(z * 16 + random.nextInt(16));
                float yRot = random.nextFloat() * MCPE_PI * 2.0f;
                float xRot = ((random.nextFloat() - 0.5f) * 2.0f) / 8.0f;
                float thickness = (random.nextFloat() * 2.0f + random.nextFloat()) * 2.0f;
                ravineCarve(w, raw, random.nextLong(), chunkX, chunkZ, xRav, yRav, zRav,
                            thickness, yRot, xRot, 0, 0, 3.0f);
            }
        }
    }
}

void ravineFeature(World* w, long worldSeed, int chunkX, int chunkZ) {
    ravineFeatureImpl(w, 0, worldSeed, chunkX, chunkZ);
}

void ravineFeatureRaw(unsigned char* raw, long worldSeed, int chunkX, int chunkZ) {
    ravineFeatureImpl(0, raw, worldSeed, chunkX, chunkZ);
}
