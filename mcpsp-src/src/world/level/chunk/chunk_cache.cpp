#include "world/level/chunk/chunk_cache.h"
#include "client/renderer/level/stream_cull.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/levelgen/mcpegen.h"
#include "world/level/levelgen/biome.h"
#include "world/level/levelgen/level_source.h"
#include "world/level/levelgen/gen_features.h"
#include "world/level/storage/chunk_storage.h"
#include "world/level/level.h"
#include "world/level/storage/level_storage.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pspkernel.h>
#include "util/prof.h"

unsigned int g_streamIn = 0, g_streamOut = 0;

struct GenScope {
    World* w; bool saved;
    GenScope(World* world) : w(world), saved(world->lightReady) { w->lightReady = false; }
    ~GenScope() { w->lightReady = saved; }
};

enum { ST_DONE = 0, ST_DECOR0 = 1, ST_STRUCT = 5, ST_LIGHT = 6, ST_MISC = 7 };

static volatile bool g_jobPending = false, g_jobDone = false, g_workerQuit = false;
static volatile int  g_jobX = 0, g_jobZ = 0;
static volatile bool g_jobFromDisk = false, g_jobGotLight = false;
static volatile bool g_jobPopulated = true, g_jobHasRedstone = false;

static volatile bool g_savePending = false;
static volatile int  g_saveCx = 0, g_saveCz = 0;
static unsigned char* s_saveBuf = 0;
static unsigned char* s_workerLightBuf = 0;
static unsigned char* s_pendLightBuf = 0;

static int s_workerThid = -1;
static SceUID s_workerSema = -1;
static World* volatile s_genWorld = 0;

void worldGenWorkerFlushSave() {
    while (s_workerThid >= 0 && g_savePending) {
        sceKernelDelayThread(500);
    }
}

static void evict(World* w, int slotIdx) {
    LevelChunk* c = &w->slots[slotIdx];
    if (!c->resident) return;
    profBegin(PROF_SEVICT);

    if (c->unsaved && !worldSlotBusy(c)) {
        if (s_workerThid >= 0 && s_saveBuf) {
            while (g_savePending) sceKernelDelayThread(500);
            if (chunkStorageCaptureRecord(w, c->x, c->z, s_saveBuf)) {
                g_saveCx = c->x;
                g_saveCz = c->z;
                g_savePending = true;
                if (s_workerSema >= 0) sceKernelSignalSema(s_workerSema, 1);
            } else {
                chunkStorageSave(w, c->x, c->z);
            }
        } else {
            chunkStorageSave(w, c->x, c->z);
        }
    } else if (!worldSlotBusy(c) && chunkStorageReady() && g_level.hasTileEntityInChunk(c->x, c->z, true)) {
        chunkStorageSaveChunkTileEntities(c->x, c->z);
    }
    if (chunkStorageReady()) g_level.removeChunkTileEntities(c->x, c->z);
    c->resident = false;

    worldEditQueueDropSlot(slotIdx);
    blockSlotRecycle(w, slotIdx);
    lightSlotRelease(w, slotIdx);

    for (int i = 0; i < 256; i++) {
        unsigned char** pg = &w->dataCol[(slotIdx << 8) | i];
        if (*pg) { free(*pg); *pg = 0; w->dataPages--; }
    }
    memset(&w->heightmap[slotIdx << 8], 0, 256);

    chunkFreeMesh(&w->chunks[slotIdx]);
    g_streamOut++;
    profEnd(PROF_SEVICT);
}

static bool postProcessPhase(World* w, int cx, int cz, int phase) {
    LevelChunk* c = worldSlot(w, cx, cz);
    if (!c->isAt(cx, cz)) return true;

    if (phase > 0) return chunkPostProcessPhase(w, cx, cz, phase);
    if (c->terrainPopulated) return true;

    if (!activeLevelSource().supportsGenFeatures()) { c->terrainPopulated = true; return true; }

    if (!worldNeighbourSettled(w, cx + 1, cz) || !worldNeighbourSettled(w, cx, cz + 1) ||
        !worldNeighbourSettled(w, cx + 1, cz + 1)) return true;
    c->terrainPopulated = true;

    for (int dz = 0; dz <= 1; dz++)
        for (int dx = 0; dx <= 1; dx++)
            if (worldChunkReady(w, cx + dx, cz + dz))
                worldSlot(w, cx + dx, cz + dz)->unsaved = true;
    return chunkPostProcessPhase(w, cx, cz, 0);
}

static void claim(World* w, int cx, int cz) {
    int slot = worldSlotIndex(w, cx, cz);
    evict(w, slot);

    lightSlotRelease(w, slot);
    LevelChunk* c = &w->slots[slot];
    c->x = cx; c->z = cz;
    c->unsaved = false;
    c->terrainPopulated = false;
    c->stage = ST_DONE;

    c->resident = true;
    chunkInitLazy(&w->chunks[slot], cx * 16, cz * 16);
}

static bool s_pend = false;
static int  s_pendX = 0, s_pendZ = 0;
static bool s_pendFresh = false;
static bool s_pendNeedTe = false;
static bool s_pendGotLight = false;
static bool s_pendSkipLight = false;
static bool s_pendHasRedstone = false;
static int  s_decorPhase = 0;

static void finishBegin(World* w, int cx, int cz) {
    LevelChunk* c = worldSlot(w, cx, cz);

    c->generating = false;
    c->stage = ST_DECOR0;
    s_decorPhase = 0;
    s_pend = true; s_pendX = cx; s_pendZ = cz;
}

bool worldStreamBusy() { return s_pend; }

static bool finishStep(World* w) {
    if (!s_pend) return false;
    const int cx = s_pendX, cz = s_pendZ;
    LevelChunk* c = worldSlot(w, cx, cz);

    if (!c->isAt(cx, cz)) {
        c->generating = false; c->stage = ST_DONE;
        s_pend = false; s_pendNeedTe = false; s_pendGotLight = false; s_pendSkipLight = false;
        return false;
    }

    GenScope gen(w);
    switch (c->stage) {

    case 1: case 2: case 3: case 4: {
        static const int kDx[4] = { 0, -1,  0, -1 };
        static const int kDz[4] = { 0,  0, -1, -1 };
        int i = c->stage - ST_DECOR0;
        profBegin(PROF_SDECOR);

        const unsigned int DECOR_BUDGET_US = 1100;
        unsigned int t0 = sceKernelGetSystemTimeLow();
        bool decorDone;
        do {
            decorDone = postProcessPhase(w, cx + kDx[i], cz + kDz[i], s_decorPhase);
            s_decorPhase++;
        } while (!decorDone &&
                 (unsigned int)(sceKernelGetSystemTimeLow() - t0) < DECOR_BUDGET_US);
        profEnd(PROF_SDECOR);
        if (!decorDone) return true;
        s_decorPhase = 0;
        break;
    }

    case ST_STRUCT:
        if (s_pendNeedTe) {
            profBegin(PROF_SDISK);
            chunkStorageFinishLoad(w, cx, cz, s_pendHasRedstone);
            profEnd(PROF_SDISK);
            s_pendNeedTe = false;
        }
        if (s_pendFresh) {
            profBegin(PROF_SDECOR);
            genFeaturesDecorateStructures(w, worldSeed(), LevelStorage::getActiveGenMask(), cx, cz);
            profEnd(PROF_SDECOR);
        }
        break;

    case ST_LIGHT:
        profBegin(PROF_SLIGHT);
        if (s_pendGotLight && s_pendLightBuf) {
            worldRecalcChunkHeightmap(w, cx, cz);
            lightLoadChunk(w, cx, cz, s_pendLightBuf,
                           s_pendLightBuf + (chunkStorageLightNibbleBytes() / 2));
            s_pendGotLight = false;
        } else if (!s_pendSkipLight) {
            worldInitChunkLight(w, cx, cz);
        }
        s_pendSkipLight = false;
        profEnd(PROF_SLIGHT);
        break;

    case ST_MISC:
    default:
        profBegin(PROF_SMISC);
        if (s_pendFresh) {
            worldPlaceMushrooms(w);
            worldPlaceFlowers(w);
        }
        worldScheduleChunkTicks(w, cx, cz);
        profEnd(PROF_SMISC);
        c->stage = ST_DONE;
        worldMesh(w, cx, cz)->minSurfValid = false;
        g_caveVisDirty = 1;
        s_pend = false;
        g_streamIn++;
        return true;
    }
    c->stage++;
    return true;
}

void worldGetChunk(World* w, int cx, int cz) {

    if (!worldChunkInBounds(cx, cz)) return;
    if (worldChunkReady(w, cx, cz)) return;

    if (!g_initialWorldGen && chunkStorageUnreachable()) return;
    claim(w, cx, cz);
    bool fromDisk = false, gotLight = false, populated = true;
    {
        GenScope gen(w);
        if (!g_initialWorldGen) {
            profBegin(PROF_SDISK);
            fromDisk = chunkStorageLoad(w, cx, cz, &gotLight, &populated);
            profEnd(PROF_SDISK);
        }
        if (fromDisk) {
            worldSlot(w, cx, cz)->terrainPopulated = populated;
        } else {
            profBegin(PROF_SGEN);
            activeLevelSource().buildChunk(w, cx, cz);
            profEnd(PROF_SGEN);
        }
        s_pendFresh = !fromDisk;
        s_pendNeedTe = false;
        s_pendGotLight = false;
        s_pendSkipLight = g_initialWorldGen || (fromDisk && gotLight);
    }

    finishBegin(w, cx, cz);
    while (finishStep(w)) {}
}

void worldEnsureArea(World* w, int cx, int cz, int r) {
    for (int dz = -r; dz <= r; dz++)
        for (int dx = -r; dx <= r; dx++)
            worldGetChunk(w, cx + dx, cz + dz);
}

static int genWorker(SceSize, void*) {
    while (!g_workerQuit || g_savePending) {
        if (g_savePending) {
            chunkStorageWriteRecord(g_saveCx, g_saveCz, s_saveBuf);
            g_savePending = false;
            continue;
        }
        if (g_workerQuit) break;
        if (!g_jobPending) {
            if (s_workerSema >= 0) {
                SceUInt timeout = 50000;
                sceKernelWaitSema(s_workerSema, 1, &timeout);
            } else {
                sceKernelDelayThread(2000);
            }
            continue;
        }

        bool gotLight = false, populated = true, hasRedstone = false;
        bool onDisk = chunkStorageLoadTerrain(s_genWorld, g_jobX, g_jobZ,
                                              &gotLight, &populated,
                                              s_workerLightBuf, &hasRedstone);
        if (onDisk) {
            g_jobFromDisk = true;
            g_jobGotLight = gotLight;
            g_jobPopulated = populated;
            g_jobHasRedstone = hasRedstone;
        } else {
            activeLevelSource().buildChunk(s_genWorld, g_jobX, g_jobZ);
            g_jobFromDisk = false;
            g_jobGotLight = false;
            g_jobPopulated = false;
            g_jobHasRedstone = false;
        }
        g_jobPending = false;
        g_jobDone = true;
    }
    return 0;
}

static bool isGenWorkerThread() {
    return s_workerThid >= 0 && sceKernelGetThreadId() == s_workerThid;
}

void worldGenWorkerStart(World* w) {
    if (s_workerThid >= 0) return;

    if (worldFitsInWindow(w)) return;
    g_workerQuit = false; g_jobPending = false; g_jobDone = false;
    g_savePending = false;
    s_pend = false; s_pendNeedTe = false; s_pendGotLight = false; s_pendSkipLight = false;

    if (!s_saveBuf) s_saveBuf = (unsigned char*)malloc(chunkStorageRecordBytes());
    if (!s_workerLightBuf) s_workerLightBuf = (unsigned char*)malloc(chunkStorageLightNibbleBytes());
    if (!s_pendLightBuf) s_pendLightBuf = (unsigned char*)malloc(chunkStorageLightNibbleBytes());
    if (s_workerSema < 0) s_workerSema = sceKernelCreateSema("chunk_gen_sema", 0, 0, 1, NULL);

    s_workerThid = sceKernelCreateThread("chunk_gen", genWorker, 0x24, 0x10000, 0, 0);
    if (s_workerThid >= 0) {
        biomeRegisterIsWorkerFn(isGenWorkerThread);
        sceKernelStartThread(s_workerThid, 0, 0);
    }
}

void worldGenWorkerStop() {
    if (s_workerThid < 0) return;
    g_workerQuit = true;
    if (s_workerSema >= 0) sceKernelSignalSema(s_workerSema, 1);

    sceKernelWaitThreadEnd(s_workerThid, 0);
    biomeRegisterIsWorkerFn(0);
    sceKernelDeleteThread(s_workerThid);
    s_workerThid = -1;
    if (s_workerSema >= 0) { sceKernelDeleteSema(s_workerSema); s_workerSema = -1; }

    g_jobPending = false; g_jobDone = false; g_savePending = false;
    s_pend = false; s_pendNeedTe = false; s_pendGotLight = false; s_pendSkipLight = false;
    free(s_saveBuf); s_saveBuf = 0;
    free(s_workerLightBuf); s_workerLightBuf = 0;
    free(s_pendLightBuf); s_pendLightBuf = 0;
}

int worldStreamRadius(const World* w) {
    extern float g_viewDistEff, g_viewDist;
    float d = (g_viewDistEff > 0.0f) ? g_viewDistEff : (g_viewDist > 0.0f ? g_viewDist : WORLD_VIEW_DIST);
    int r = (int)(d / 16.0f) + 2;

    if (r < 4) r = 4;
    int cap = w->slotN / 2 - 1;
    return r > cap ? cap : r;
}

static float s_streamFwdX = 0.0f;
static float s_streamFwdZ = 1.0f;

void worldSetStreamForward(float fx, float fz) {
    float l2 = fx * fx + fz * fz;
    if (l2 > 1e-4f) {
        float inv = 1.0f / sqrtf(l2);
        s_streamFwdX = fx * inv;
        s_streamFwdZ = fz * inv;
    }
}

int worldStream(World* w, float px, float pz, int budgetMs) {

    if (worldFitsInWindow(w)) return 0;
    const int pcx = (int)floorf(px) >> 4, pcz = (int)floorf(pz) >> 4;
    const int R = worldStreamRadius(w);
    const int E = streamEvictRadius(R, w->slotN);
    const unsigned int tStart = sceKernelGetSystemTimeLow();
    const unsigned int budgetUs = (unsigned int)(budgetMs > 0 ? budgetMs : 1) * 1000u;
    int brought = 0;

    const unsigned int EVICT_BUDGET_US = 600;
    int dirtySaved = 0;
    for (int i = 0; i < w->slotN * w->slotN; i++) {
        LevelChunk* c = &w->slots[i];
        if (!c->resident) continue;
        if (c->x >= pcx - E && c->x <= pcx + E && c->z >= pcz - E && c->z <= pcz + E) continue;
        if (worldSlotBusy(c)) continue;
        if (c->unsaved && s_workerThid >= 0 && (g_savePending || dirtySaved > 0)) continue;
        if (c->unsaved) dirtySaved++;
        evict(w, i);
        if ((unsigned int)(sceKernelGetSystemTimeLow() - tStart) > EVICT_BUDGET_US) break;
    }

    if (g_jobDone && !s_pend) {
        g_jobDone = false;
        LevelChunk* c = worldSlot(w, g_jobX, g_jobZ);

        if (c->x == g_jobX && c->z == g_jobZ && c->resident) {
            unsigned char* tmp = s_pendLightBuf;
            s_pendLightBuf = s_workerLightBuf;
            s_workerLightBuf = tmp;
            s_pendFresh = !g_jobFromDisk;
            s_pendNeedTe = g_jobFromDisk;
            s_pendGotLight = g_jobFromDisk && g_jobGotLight;
            s_pendSkipLight = false;
            s_pendHasRedstone = g_jobFromDisk && g_jobHasRedstone;
            if (g_jobFromDisk) c->terrainPopulated = g_jobPopulated;
            finishBegin(w, g_jobX, g_jobZ);
        }
        else c->generating = false;
    }

    // Drain multiple quick finalization stages within the frame budget so
    // chunks become meshable in 1-2 frames without hitching.
    bool stepped = false;
    for (int sub = 0; sub < 3 && s_pend; sub++) {
        if (!finishStep(w)) break;
        stepped = true;
        if (!s_pend) { brought++; break; }
        if ((unsigned int)(sceKernelGetSystemTimeLow() - tStart) >= budgetUs) break;
    }
    if (s_workerThid < 0 && stepped) return brought;
    if (g_jobPending || g_jobDone) return brought;

    {
        if ((unsigned int)(sceKernelGetSystemTimeLow() - tStart) > budgetUs)
            return brought;
        int bestX = 0, bestZ = 0;
        float bestScore = 1e30f;
        for (int dz = -R; dz <= R; dz++)
            for (int dx = -R; dx <= R; dx++) {
                int cx = pcx + dx, cz = pcz + dz;
                if (s_pend) {
                    int adx = cx - s_pendX; if (adx < 0) adx = -adx;
                    int adz = cz - s_pendZ; if (adz < 0) adz = -adz;
                    if (adx <= 1 && adz <= 1) continue;
                }
                if (!worldChunkInBounds(cx, cz)) continue;
                if (worldChunkReady(w, cx, cz)) continue;
                // Keep 2-chunk safety ring (d2 <= 4.5) isotropic, then favor forward cone
                float score = streamForwardScore((float)dx, (float)dz, s_streamFwdX, s_streamFwdZ, 4.5f);
                if (score < bestScore) { bestScore = score; bestX = cx; bestZ = cz; }
            }
        if (bestScore >= 1e29f) return brought;

        if (chunkStorageUnreachable()) return brought;
        claim(w, bestX, bestZ);

        if (s_workerThid < 0) {
            GenScope gen(w);
            bool gotLight = false, populated = true;
            profBegin(PROF_SDISK);
            bool onDisk = chunkStorageLoad(w, bestX, bestZ, &gotLight, &populated);
            profEnd(PROF_SDISK);
            if (onDisk) {
                worldSlot(w, bestX, bestZ)->terrainPopulated = populated;
            } else {
                profBegin(PROF_SGEN);
                activeLevelSource().buildChunk(w, bestX, bestZ);
                profEnd(PROF_SGEN);
            }
            s_pendFresh = !onDisk;
            s_pendNeedTe = false;
            s_pendGotLight = false;
            s_pendSkipLight = (onDisk && gotLight);
            finishBegin(w, bestX, bestZ);
            return brought;
        }

        worldSlot(w, bestX, bestZ)->generating = true;
        s_genWorld = w;
        g_jobX = bestX; g_jobZ = bestZ;
        g_jobPending = true;
        if (s_workerSema >= 0) sceKernelSignalSema(s_workerSema, 1);
    }
    return brought;
}

void worldSaveResident(World* w) {
    worldGenWorkerFlushSave();
    for (int i = 0; i < w->slotN * w->slotN; i++) {
        LevelChunk* c = &w->slots[i];

        if (c->resident && c->unsaved && !worldSlotBusy(c)) chunkStorageSave(w, c->x, c->z);
    }
}
