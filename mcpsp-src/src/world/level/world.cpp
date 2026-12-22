
#include "world/level/world.h"
#include "client/renderer/level/lod_horizon.h"
#include "client/renderer/level/stream_cull.h"
#include "world/level/storage/chunk_storage.h"
#include "world/level/chunk/chunk_cache.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "world/level/levelgen/PerlinNoise.h"
#include "world/level/levelgen/mcpegen.h"
#include "world/level/levelgen/Random.h"

#include <stdlib.h>
#include <string.h>

#define WORLDGEN_PROFILE 0
#if WORLDGEN_PROFILE
#include <stdio.h>
#include <time.h>
#endif
#include <math.h>
#include <pspkernel.h>

static int g_meshBuildCursor = 0;
static long g_worldSeed = 0;

long worldSeed(void) { return g_worldSeed; }

int g_skyDarken = 0;

float worldTimeOfDay(long dayTime, float a) {
    int dayStep = (int)(dayTime % TICKS_PER_DAY);
    float td = (dayStep + a) / (float)TICKS_PER_DAY - 0.25f;
    if (td < 0.0f) td += 1.0f;
    if (td > 1.0f) td -= 1.0f;
    float tdo = td;
    td = 1.0f - (cosf(td * 3.14159265f) + 1.0f) * 0.5f;
    return tdo + (td - tdo) / 3.0f;
}

static int calcSkyDarken(long dayTime) {
    float td = worldTimeOfDay(dayTime, 1.0f);
    float br = 1.0f - (cosf(td * 2.0f * 3.14159265f) * 2.0f + 0.5f);
    /* Java clamps only to [0,1]; the old 0.80 cap kept night ~3 light
     * levels too bright and killed the day/night contrast. */
    if (br < 0.0f) br = 0.0f;
    if (br > 1.0f) br = 1.0f;
    return (int)(br * 11.0f);
}

static const long MIDDLE_OF_NIGHT_TIME = 12000;
static bool g_nightMode = false;
void worldSetNightMode(World* w, bool night) { (void)w; g_nightMode = night; }

bool worldNightModeTick(World* w) {
    if (!g_nightMode) return false;
    long curTime = w->dayTime;
    if (curTime % TICKS_PER_DAY != MIDDLE_OF_NIGHT_TIME) {
        if (curTime % TICKS_PER_DAY < MIDDLE_OF_NIGHT_TIME && (curTime + 20) % TICKS_PER_DAY > MIDDLE_OF_NIGHT_TIME)
            curTime = MIDDLE_OF_NIGHT_TIME;
        else
            curTime += 20;
        w->dayTime = curTime % TICKS_PER_DAY;
    }
    return true;
}

void worldUpdateSkyDarken(World* w) {
    int nd = calcSkyDarken(w->dayTime);
    if (nd == g_skyDarken) return;
    g_skyDarken = nd;
    chunkInitBrightRamp();
    for (int ci = 0; ci < WORLD_SLOT_N; ci++)
        for (int si = 0; si < N_SECTIONS; si++)
            if (w->chunks[ci].sec[si].skyLit)
                w->chunks[ci].sec[si].dirty = true;
}

volatile int g_terrainProgress = 0;
volatile bool g_terrainThreadDone = false;

bool worldAllocArrays(World* w) {

    worldSetWindow(w, WORLD_SLOT_BITS);
    memset(w->chunks, 0, sizeof(w->chunks));

    chunkStorageShutdown();

    memset(w->slots, 0, sizeof(w->slots));
    worldSlotsReset(w);

    blockAlloc(w);

    w->dataCol = (unsigned char**)calloc((size_t)WORLD_COL_N, sizeof(unsigned char*));
    w->dataPages = 0;

    bool lightOk = lightAlloc(w);
    w->heightmap = (unsigned char*)malloc((size_t)WORLD_COL_N);
    if (!w->dataCol || !lightOk || !w->heightmap) {

        worldFree(w);
        return false;
    }
    memset(w->heightmap, 0, (size_t)WORLD_COL_N);

    w->time = 0;
    w->dayTime = 0;
    g_skyDarken = 0;

    g_nightMode = false;
    w->tickNextTickList.clear();
    w->tickSet.clear();
    w->lightQueue.clear();
    lightQueuesReserve(w);
    w->preservedTileEntities.clear();
    w->lightReady = false;
    g_caveVisDirty = 1;
    chunkInitBrightRamp();
    g_meshBuildCursor = 0;
    return true;
}

bool g_initialWorldGen = false;

bool worldInitTerrain(World* w, long seed, int worldType) {
    g_terrainProgress = 0;
    g_terrainThreadDone = false;
    if (!worldAllocArrays(w)) return false;

    g_worldSeed = seed;
#if WORLDGEN_PROFILE
    clock_t t0 = clock();
#endif

    g_initialWorldGen = true;
    levelSourceFor(worldType).buildTerrain(w, seed);
    g_initialWorldGen = false;

    g_terrainProgress = 60;
    worldInitLight(w);
    g_terrainProgress = 90;

    w->lightReady = true;

    worldPlaceMushrooms(w);
    worldPlaceFlowers(w);

    g_terrainProgress = 100;
#if WORLDGEN_PROFILE
    printf("[WORLDGEN] noise gen: %d ms\n", (int)((clock() - t0) * 1000 / CLOCKS_PER_SEC));
#endif

    g_meshBuildCursor = 0;
    return true;
}

static int spawnChunkMinSurfaceY(const World* w, int slot) {
    if (!w->heightmap) return 0;
    const unsigned char* hm = w->heightmap + (slot << 8);
    int minY = WORLD_H;
    for (int i = 0; i < 256; i++) {
        int h = (int)hm[i];
        if (h < minY) minY = h;
    }
    return minY;
}

static int spawnNbrMinSurfaceY(const World* w, int slot, int cx, int cz) {
    int m = spawnChunkMinSurfaceY(w, slot);
    static const int kD[4][2] = { {-1,0}, {1,0}, {0,-1}, {0,1} };
    for (int k = 0; k < 4; k++) {
        int nx = cx + kD[k][0], nz = cz + kD[k][1];
        const LevelChunk* nsl = worldSlot(w, nx, nz);
        if (!nsl->isAt(nx, nz) || worldSlotBusy(nsl)) return 0;
        int nm = spawnChunkMinSurfaceY(w, worldSlotIndex(w, nx, nz));
        if (nm < m) m = nm;
    }
    return m;
}

int worldBuildMeshesStep(World* w, int maxChunks) {

    extern float g_viewDist;
    const float buildR = g_viewDist + 16.0f;
    const float maxD2 = buildR * buildR;
    const float px = g_level.player ? g_level.player->x : 0.0f;
    const float py = g_level.player ? g_level.player->y : 64.0f;
    const float pz = g_level.player ? g_level.player->z : 0.0f;
    const int total = w->slotN * w->slotN;

    const int pbx = (int)floorf(px);
    int pby = (int)floorf(py);
    const int pbz = (int)floorf(pz);
    if (pby < 0) pby = 0;
    if (pby >= WORLD_H) pby = WORLD_H - 1;
    int pSurfY = 64, pSky = 15;
    if (worldChunkReady(w, pbx >> 4, pbz >> 4)) {
        if (w->heightmap) pSurfY = (int)w->heightmap[worldColumn(w, pbx, pbz)];
        pSky = lightSkyGet(w, pbx, pby, pbz);
    }
    const bool spawnOutdoors = (py >= (float)(pSurfY - CAVE_UNDERGROUND_DEPTH)) &&
                               (pSky >= CAVE_UNDERGROUND_SKYLIGHT);

    int budget = maxChunks;
    while (g_meshBuildCursor < total && budget > 0) {
        int slotIdx = g_meshBuildCursor;
        LevelChunk* lc = &w->slots[slotIdx];
        ChunkMesh* c = &w->chunks[slotIdx];
        g_meshBuildCursor++;
        if (!lc->resident) continue;
        int ox = lc->x * CHUNK_SX, oz = lc->z * CHUNK_SZ;
        float dx = (ox + CHUNK_SX * 0.5f) - px, dz = (oz + CHUNK_SZ * 0.5f) - pz;
        float d2 = dx * dx + dz * dz;

        if (d2 <= maxD2) {
            if (spawnOutdoors && d2 > CAVE_SAFE_RADIUS_D2) {
                chunkInitLazy(c, ox, oz);
                chunkMeshHeapProbe();
                int nbrMinY = spawnNbrMinSurfaceY(w, slotIdx, lc->x, lc->z);
                for (int si = 0; si < N_SECTIONS; si++) {
                    int y0 = si * SECTION_SY;
                    int y1 = y0 + SECTION_SY;
                    if (nbrMinY > 0 && y1 <= nbrMinY - CAVE_SMART_MARGIN) {
                        int sy0 = (y0 > 0) ? (y0 - 1) : 0;
                        int sy1 = (y1 < WORLD_H) ? y1 : (WORLD_H - 1);
                        bool skyLit = false;
                        for (int yy = sy0; yy <= sy1; yy++) {
                            if (!lightPlaneAllDark(w, 0, ox, yy, oz)) { skyLit = true; break; }
                        }
                        if (!skyLit) {
                            c->sec[si].caveVis = false;
                            c->sec[si].dirty = true;
                            continue;
                        }
                    }
                    chunkBuildSection(c, w, si);
                }
            } else {
                chunkBuildMesh(c, w, ox, oz);
            }
            budget--;
        } else {
            chunkInitLazy(c, ox, oz);
        }
    }
    return g_meshBuildCursor;
}

static unsigned char columnTop(World* w, int x, int z, int* outY) {
    for (int y = WORLD_H - 1; y >= 0; y--) {
        unsigned char id = worldBlock(w, x, y, z);
        if (id != BLOCK_AIR) { *outY = y; return id; }
    }
    *outY = 0; return BLOCK_AIR;
}

static bool isValidSpawn(World* w, int x, int z) {

    if (!worldChunkSettled(w, x >> 4, z >> 4)) return false;
    int ty; unsigned char top = columnTop(w, x, z, &ty);
    return isSolidPhys(top) && top != BLOCK_LEAVES;
}

#define SPAWN_SEARCH_CHUNKS 2

static void clampToArea(int cx0, int cz0, int* x, int* z, int step) {
    const int lo = 4, hi = (SPAWN_SEARCH_CHUNKS * 2 + 1) * 16 - 4;
    int ox = (cx0 - SPAWN_SEARCH_CHUNKS) * 16, oz = (cz0 - SPAWN_SEARCH_CHUNKS) * 16;
    if (*x < ox + lo) *x += step;
    if (*x >= ox + hi) *x -= step;
    if (*z < oz + lo) *z += step;
    if (*z >= oz + hi) *z -= step;
}

static bool nearestValidSpawn(World* w, int* x, int* z) {
    // Bound by the loaded ring, not by the slot pool: slotN is now 1024, so
    // slotN*16 would scan ~67 million positions and hang the load.
    const int maxR = worldStreamRadius(w) * 16;
    for (int r = 0; r <= maxR; r += 2)
        for (int dx = -r; dx <= r; dx += 2)
            for (int dz = -r; dz <= r; dz += 2) {
                if (dx != -r && dx != r && dz != -r && dz != r) continue;
                if (isValidSpawn(w, *x + dx, *z + dz)) { *x += dx; *z += dz; return true; }
            }
    return false;
}

static void spawnSearchArea(World* w, int x, int z) {
    worldEnsureArea(w, x >> 4, z >> 4, SPAWN_SEARCH_CHUNKS);
}

void worldValidateSpawn(World* w, int* x, int* y, int* z) {
    if (*y <= 0) *y = 64;

    spawnSearchArea(w, *x, *z);
    const int cx0 = *x >> 4, cz0 = *z >> 4;
    Random random(g_worldSeed);
    int xs = *x, zs = *z;
    int guard = 0;
    while (!isValidSpawn(w, xs, zs) && guard++ < 10000) {
        xs += random.nextInt(8) - random.nextInt(8);
        zs += random.nextInt(8) - random.nextInt(8);
        clampToArea(cx0, cz0, &xs, &zs, 8);
    }
    if (!isValidSpawn(w, xs, zs)) nearestValidSpawn(w, &xs, &zs);

    const bool standing = isSolidPhys(worldBlock(w, xs, *y - 2, zs)) &&
                          !isSolidPhys(worldBlock(w, xs, *y - 1, zs)) &&
                          !isSolidPhys(worldBlock(w, xs, *y, zs));
    if (xs != *x || zs != *z || !standing) {
        int ty; columnTop(w, xs, zs, &ty);
        *y = ty + 2;
    }
    *x = xs; *z = zs;
}

void worldFindSpawn(World* w, int* outX, int* outZ, int* outFeetY) {
    Random random(g_worldSeed);

    int wox, woz; worldWindowOrigin(w, &wox, &woz);
    // With a streaming pool, slot 0 is arbitrary (slots get recycled), so
    // worldWindowOrigin() is not a meaningful anchor. Spawn at the world
    // origin, which is where generation is deterministic and always valid.
    (void)wox; (void)woz;
    int xSpawn = 0, zSpawn = 0;

    spawnSearchArea(w, xSpawn, zSpawn);
    const int cx0 = xSpawn >> 4, cz0 = zSpawn >> 4;

    int guard = 0;
    while (!isValidSpawn(w, xSpawn, zSpawn) && guard++ < 10000) {
        xSpawn += random.nextInt(32) - random.nextInt(32);
        zSpawn += random.nextInt(32) - random.nextInt(32);
        clampToArea(cx0, cz0, &xSpawn, &zSpawn, 32);
    }

    guard = 0;
    while (!isValidSpawn(w, xSpawn, zSpawn) && guard++ < 10000) {
        xSpawn += random.nextInt(8) - random.nextInt(8);
        zSpawn += random.nextInt(8) - random.nextInt(8);
        clampToArea(cx0, cz0, &xSpawn, &zSpawn, 8);
    }

    if (!isValidSpawn(w, xSpawn, zSpawn)) nearestValidSpawn(w, &xSpawn, &zSpawn);
    int ty; columnTop(w, xSpawn, zSpawn, &ty);

    if (!isValidSpawn(w, xSpawn, zSpawn)) ty = 63;
    *outX = xSpawn; *outZ = zSpawn; *outFeetY = ty + 1;
}

void worldFree(World* w) {

    worldGenWorkerStop();

    chunkStorageShutdown();
    worldGenFree();
    lodHorizonReset();
    for (int i = 0; i < WORLD_SLOT_N; i++)
        chunkFreeMesh(&w->chunks[i]);
    blockFree(w);
    if (w->dataCol) {

        for (int i = 0; i < WORLD_COL_N; i++)
            if (w->dataCol[i]) free(w->dataCol[i]);
        free(w->dataCol); w->dataCol = 0; w->dataPages = 0;
    }
    lightFree(w);
    if (w->heightmap) { free(w->heightmap); w->heightmap = 0; }
    w->tickNextTickList.clear();
    w->tickSet.clear();
    w->lightQueue.clear();

    w->preservedTileEntities.clear();
}
