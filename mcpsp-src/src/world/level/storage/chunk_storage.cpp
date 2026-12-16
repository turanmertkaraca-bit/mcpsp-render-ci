#include "world/level/storage/chunk_storage.h"
#include "platform/power.h"
#include "world/level/storage/region_file.h"
#include "world/level/storage/tile_entity_storage.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/level.h"
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/tile_entity_factory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <pspkernel.h>
#include <dirent.h>
#include <pspthreadman.h>

#define STORAGE_LOG 0
#if STORAGE_LOG
#define LOGI printf
#else
#define LOGI(...) ((void)0)
#endif

static const int CH_BLOCKS = 16 * 16 * 128;
static const int CH_NIBBLE = CH_BLOCKS / 2;
static const int CH_COLS   = 256;
static const int CH_PAYLOAD = CH_BLOCKS + CH_NIBBLE * 3 + CH_COLS;
static const int OFF_DATA = CH_BLOCKS;
static const int OFF_SKY  = OFF_DATA + CH_NIBBLE;
static const int OFF_BLK  = OFF_SKY  + CH_NIBBLE;
static const int OFF_UPD  = OFF_BLK  + CH_NIBBLE;

static const char CH_MAGIC[4] = { 'M', 'P', 'S', 'P' };
static const int CH_TR_FLAGS = CH_PAYLOAD + 4;
static const int CH_TR_CRC   = CH_PAYLOAD + 8;
static const int CH_TRAILER  = 12;
static const int CH_RECORD   = CH_PAYLOAD + CH_TRAILER;
static const unsigned char CH_TR_UNPOPULATED = 0x01;

static unsigned int s_crcTab[256];
struct CrcTabInit {
    CrcTabInit() {
        for (unsigned int i = 0; i < 256; i++) {
            unsigned int c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
            s_crcTab[i] = c;
        }
    }
};
static CrcTabInit s_crcTabInit;

static unsigned int crc32(const unsigned char* p, int n) {
    unsigned int c = 0xFFFFFFFFu;
    for (int i = 0; i < n; i++)
        c = s_crcTab[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return ~c;
}

static const char CH_COMP_MAGIC[4] = { 'M', 'P', 'C', '1' };
static const int CH_COMP_SCRATCH = CH_RECORD + 1024;

// Fast PackBits RLE: compresses typical ~82 KB chunk records to ~6-12 KB.
// Header: 4-byte "MPC1", followed by tokens:
//   0x00..0x7F: (tok + 1) literal bytes
//   0x80..0xFF: (tok - 128 + 3) copies of the following byte (3..130 copies)
static int compressChunkRle(const unsigned char* src, int srcLen, unsigned char* dst, int dstCap) {
    if (dstCap < 4) return -1;
    memcpy(dst, CH_COMP_MAGIC, 4);
    int out = 4;
    int i = 0;
    while (i < srcLen) {
        if (i + 2 < srcLen && src[i] == src[i + 1] && src[i] == src[i + 2]) {
            int run = 3;
            unsigned char v = src[i];
            while (i + run < srcLen && run < 130 && src[i + run] == v) run++;
            if (out + 2 > dstCap) return -1;
            dst[out++] = (unsigned char)(128 + run - 3);
            dst[out++] = v;
            i += run;
        } else {
            int start = i;
            int lit = 0;
            while (i < srcLen && lit < 128) {
                if (i + 2 < srcLen && src[i] == src[i + 1] && src[i] == src[i + 2]) break;
                i++;
                lit++;
            }
            if (out + 1 + lit > dstCap) return -1;
            dst[out++] = (unsigned char)(lit - 1);
            memcpy(dst + out, src + start, lit);
            out += lit;
        }
    }
    return out;
}

static int decompressChunkRle(const unsigned char* src, int srcLen, unsigned char* dst, int dstCap) {
    if (srcLen < 4 || memcmp(src, CH_COMP_MAGIC, 4) != 0) return -1;
    int i = 4;
    int out = 0;
    while (i < srcLen) {
        unsigned char tok = src[i++];
        if ((tok & 0x80u) == 0) {
            int count = (int)tok + 1;
            if (i + count > srcLen || out + count > dstCap) return -1;
            memcpy(dst + out, src + i, count);
            i += count;
            out += count;
        } else {
            int count = (int)(tok & 0x7Fu) + 3;
            if (i >= srcLen || out + count > dstCap) return -1;
            unsigned char v = src[i++];
            memset(dst + out, v, count);
            out += count;
        }
    }
    return out;
}

static bool trailerOk(const unsigned char* buf, int len) {
    return len >= CH_RECORD && memcmp(buf + CH_PAYLOAD, CH_MAGIC, 4) == 0;
}

static inline int chunkIdx(int lx, int lz, int y) { return (lx << 11) | (lz << 7) | y; }
static inline void nibSet(unsigned char* base, int idx, int v) {
    unsigned char& b = base[idx >> 1];
    if (idx & 1) b = (b & 0x0F) | ((v & 0x0F) << 4);
    else         b = (b & 0xF0) | (v & 0x0F);
}
static inline int nibGet(const unsigned char* base, int idx) {
    unsigned char b = base[idx >> 1];
    return (idx & 1) ? (b >> 4) & 0x0F : b & 0x0F;
}

unsigned int g_chunkCrcFails = 0;

#define REGION_CACHE 4

struct OpenRegion {
    RegionFile* rf;
    int rx, rz;
    bool valid;
};
static OpenRegion s_cache[REGION_CACHE];
static int  s_next = 0;
static char s_dir[256];
static bool s_haveDir = false;

static unsigned char* s_payload = 0;
static unsigned char* s_ioScratch = 0;

static inline int regionOf(int c) { return c >> 5; }

static void regionPath(char* out, size_t n, int rx, int rz) {

    if (rx == 0 && rz == 0) snprintf(out, n, "%s/chunks.dat", s_dir);
    else                    snprintf(out, n, "%s/r.%d.%d.dat", s_dir, rx, rz);
}

struct MissingRegion { int rx, rz; bool valid; };
static const int MISSING_REG_CAP = 32;
static MissingRegion s_missingRegions[MISSING_REG_CAP];
static int s_missingRegNext = 0;

static bool isRegionMissing(int rx, int rz) {
    for (int i = 0; i < MISSING_REG_CAP; i++)
        if (s_missingRegions[i].valid && s_missingRegions[i].rx == rx && s_missingRegions[i].rz == rz)
            return true;
    return false;
}
static void markRegionMissing(int rx, int rz) {
    for (int i = 0; i < MISSING_REG_CAP; i++)
        if (s_missingRegions[i].valid && s_missingRegions[i].rx == rx && s_missingRegions[i].rz == rz)
            return;
    s_missingRegions[s_missingRegNext].rx = rx;
    s_missingRegions[s_missingRegNext].rz = rz;
    s_missingRegions[s_missingRegNext].valid = true;
    s_missingRegNext = (s_missingRegNext + 1) % MISSING_REG_CAP;
}
static void clearRegionMissing(int rx, int rz) {
    for (int i = 0; i < MISSING_REG_CAP; i++)
        if (s_missingRegions[i].valid && s_missingRegions[i].rx == rx && s_missingRegions[i].rz == rz)
            s_missingRegions[i].valid = false;
}
static void resetMissingRegions() {
    for (int i = 0; i < MISSING_REG_CAP; i++) s_missingRegions[i].valid = false;
    s_missingRegNext = 0;
}

static bool s_unreachable = false;
static unsigned int s_probedAt = 0;

bool chunkStorageUnreachable() { return s_unreachable; }
bool chunkStorageReady() { return s_haveDir && !s_unreachable; }

static void probeStick() {
    unsigned int now = sceKernelGetSystemTimeLow();
    if (s_probedAt && (unsigned int)(now - s_probedAt) < 500000u) return;
    s_probedAt = now ? now : 1;

    char root[320];
    snprintf(root, sizeof(root), "%s", s_dir);
    size_t n = strlen(root);
    while (n > 1 && (root[n - 1] == '/' || root[n - 1] == '\\')) root[--n] = 0;
    while (n > 1 && root[n - 1] != '/' && root[n - 1] != '\\') root[--n] = 0;
    if (n == 0) return;

    DIR* d = opendir(root);
    if (d) { closedir(d); s_unreachable = false; }
    else    s_unreachable = true;
}

static RegionFile* regionFor(int cx, int cz, bool create) {
    if (!s_haveDir) return 0;
    int rx = regionOf(cx), rz = regionOf(cz);
    for (int i = 0; i < REGION_CACHE; i++)
        if (s_cache[i].valid && s_cache[i].rx == rx && s_cache[i].rz == rz)
            return s_cache[i].rf;

    if (!create && isRegionMissing(rx, rz)) return 0;

    char path[320];
    regionPath(path, sizeof(path), rx, rz);
    if (!create) {
        FILE* f = fopen(path, "rb");

        if (!f) { markRegionMissing(rx, rz); probeStick(); return 0; }
        fclose(f);
    } else {
        clearRegionMissing(rx, rz);
    }

    OpenRegion* slot = &s_cache[s_next];
    s_next = (s_next + 1) % REGION_CACHE;
    if (slot->valid) { delete slot->rf; slot->rf = 0; slot->valid = false; }

    RegionFile* rf = new (std::nothrow) RegionFile(path);
    if (!rf) return 0;
    if (!rf->open()) { delete rf; return 0; }
    slot->rf = rf; slot->rx = rx; slot->rz = rz; slot->valid = true;
    s_unreachable = false;
    return rf;
}

static SceUID s_lock = -1;
static void storageLock() {
    if (s_lock < 0) s_lock = sceKernelCreateSema("mcChunkStore", 0, 1, 1, NULL);
    if (s_lock >= 0) sceKernelWaitSema(s_lock, 1, NULL);
}
static void storageUnlock() {
    if (s_lock >= 0) sceKernelSignalSema(s_lock, 1);
}

namespace { struct StorageGuard {
    StorageGuard()  { storageLock(); }
    ~StorageGuard() { storageUnlock(); }
    PowerHold hold;
}; }

void chunkStorageInit(const char* absDir) {
    chunkStorageShutdown();
    snprintf(s_dir, sizeof(s_dir), "%s", absDir);
    s_haveDir = true;
    // Tile entities live in their own side file (t.<rx>.<rz>.dat) beside the
    // chunk regions. Same directory, same lifetime.
    TileEntityStorage::init(absDir);
}

void chunkStorageShutdown() {
    StorageGuard guard;
    for (int i = 0; i < REGION_CACHE; i++) {
        if (s_cache[i].valid) delete s_cache[i].rf;
        s_cache[i].rf = 0; s_cache[i].valid = false;
    }
    s_next = 0;
    s_haveDir = false;
    resetMissingRegions();
    free(s_payload); s_payload = 0;
    free(s_ioScratch); s_ioScratch = 0;
    TileEntityStorage::shutdown();
}

void chunkStorageDropOpenFiles() {
    StorageGuard guard;
    for (int i = 0; i < REGION_CACHE; i++) {
        if (s_cache[i].valid) delete s_cache[i].rf;
        s_cache[i].rf = 0; s_cache[i].valid = false;
    }
    s_next = 0;
    resetMissingRegions();
    TileEntityStorage::dropOpenFiles();
}

bool chunkStorageHasSave(const char* absDir) {

    char path[320];
    snprintf(path, sizeof(path), "%s/chunks.dat", absDir);
    FILE* f = fopen(path, "rb");
    if (f) { fclose(f); return true; }
    return false;
}

static unsigned char* payload() {
    if (!s_payload) s_payload = (unsigned char*)malloc(CH_RECORD);
    return s_payload;
}
static unsigned char* ioScratch() {
    if (!s_ioScratch) s_ioScratch = (unsigned char*)malloc(CH_COMP_SCRATCH);
    return s_ioScratch;
}

// Bridge between tile_entity_storage.cpp and Level::tileEntities. Kept here
// (rather than in the storage module) so that module stays free of World/Level
// and the PSP headers, and so this file owns all the "what is a tile entity in
// this engine" knowledge.
namespace {

const int TE_QUERY_CAP = 128;      // matches MAX_TES_PER_CHUNK in the writer

struct LevelTeEnv : public TileEntityEnv {
    // Scan cache: chunkTeCount() is followed by chunkTeAt(0..n-1) for the same
    // chunk, so one linear scan of the TE list serves the whole chunk instead
    // of one scan per entity. 128 pointers = 512 bytes, static, no heap.
    //
    // It caches raw TileEntity* pointers out of a vector that frees them, so it
    // is only valid for the duration of one save: invalidate() is called at the
    // top of every chunkStorageSave(), which is the only place that reads it.
    // Without that, a chest destroyed between two saves of the same chunk would
    // be a dangling pointer here.
    int cacheCx, cacheCz;
    int cacheN;
    TileEntity* cache[TE_QUERY_CAP];

    LevelTeEnv() : cacheCx(0x7FFFFFFF), cacheCz(0x7FFFFFFF), cacheN(0) {}

    void invalidate() { cacheCx = cacheCz = 0x7FFFFFFF; cacheN = 0; }

    void refill(int cx, int cz) {
        if (cacheCx == cx && cacheCz == cz) return;
        cacheCx = cx; cacheCz = cz; cacheN = 0;
        std::vector<TileEntity*>& list = g_level.tileEntities;
        for (size_t i = 0; i < list.size() && cacheN < TE_QUERY_CAP; i++) {
            TileEntity* te = list[i];
            if (!te) continue;
            if (!inChunk16(te->x, cx) || !inChunk16(te->z, cz)) continue;
            cache[cacheN++] = te;
        }
    }

    static bool inChunk16(int v, int c) { return v >= c * 16 && v < c * 16 + 16; }

    virtual int blockAt(int x, int y, int z) {
        if (y < 0 || y >= CHUNK_SY) return BLOCK_AIR;
        return g_level.getTile(x, y, z);
    }

    virtual int chunkTeCount(int cx, int cz) { refill(cx, cz); return cacheN; }

    virtual TileEntity* chunkTeAt(int cx, int cz, int i) {
        refill(cx, cz);
        return (i >= 0 && i < cacheN) ? cache[i] : 0;
    }

    virtual TileEntity* makeTeAt(int x, int y, int z) {
        // Reuse a tile entity that is already at this position instead of
        // stacking a second one on it. findTileEntity() skips removed entries,
        // so a returned entity is always live. This is what makes loading the
        // same chunk twice idempotent rather than doubling the TE list.
        if (TileEntity* found = g_level.findTileEntity(x, y, z)) return found;
        int id = g_level.getTile(x, y, z);
        if (id <= 0 || !Tile::isEntityTile[id]) return 0;
        TileEntity* made = TileEntityFactory::createTileEntity(Tile::tiles[id]->getTileEntityType());
        if (!made) return 0;
        g_level.setTileEntity(x, y, z, made);
        return made;
    }
};

LevelTeEnv s_teEnv;

}

int chunkStorageRecordBytes() { return CH_RECORD; }
int chunkStorageLightNibbleBytes() { return CH_NIBBLE * 2; }

bool chunkStorageLoadTerrain(World* w, int cx, int cz, bool* outGotLight, bool* outPopulated,
                             unsigned char* outLightNibbles, bool* outHasRedstoneTicks) {
    if (outGotLight) *outGotLight = false;
    if (outPopulated) *outPopulated = true;
    if (outHasRedstoneTicks) *outHasRedstoneTicks = false;

    StorageGuard guard;
    RegionFile* rf = regionFor(cx, cz, false);
    if (!rf) return false;

    unsigned char* rawIn = ioScratch();
    if (!rawIn) return false;
    int len = 0;
    if (!rf->readChunkInto(cx & 31, cz & 31, rawIn, CH_COMP_SCRATCH, &len)) return false;

    unsigned char* buf = rawIn;
    if (len >= 4 && len < CH_RECORD && memcmp(rawIn, CH_COMP_MAGIC, 4) == 0) {
        unsigned char* decomp = payload();
        if (!decomp) return false;
        int decLen = decompressChunkRle(rawIn, len, decomp, CH_RECORD);
        if (decLen != CH_RECORD) {
            TileEntityStorage::discardChunk(cx, cz);
            return false;
        }
        buf = decomp;
        len = decLen;
    }

    if (len < OFF_DATA + CH_NIBBLE) {
        TileEntityStorage::discardChunk(cx, cz);
        return false;
    }

    bool haveTrailer = trailerOk(buf, len);
    unsigned int stored = 0;
    if (haveTrailer)
        for (int i = 0; i < 4; i++) stored |= (unsigned int)buf[CH_TR_CRC + i] << (i * 8);
    if (stored) {
        if (stored != crc32(buf, CH_PAYLOAD)) {
            LOGI("chunkStorage: chunk %d,%d fails its checksum -- regenerating\n", cx, cz);
            g_chunkCrcFails++;
            TileEntityStorage::discardChunk(cx, cz);
            return false;
        }
    }

    bool hasLight = (len >= OFF_UPD);
    if (outGotLight) *outGotLight = hasLight;
    if (outPopulated && haveTrailer && (buf[CH_TR_FLAGS] & CH_TR_UNPOPULATED))
        *outPopulated = false;

    if (worldSlot(w, cx, cz)->isAt(cx, cz))
        blockCommitChunk(w, worldSlotIndex(w, cx, cz), buf);
    for (int lx = 0; lx < 16; lx++) {
        for (int lz = 0; lz < 16; lz++) {
            int gx = cx * 16 + lx, gz = cz * 16 + lz;
            int dstBase = chunkIdx(lx, lz, 0);
            worldDataColumnPut(w, gx, gz, buf + OFF_DATA + (dstBase >> 1));
        }
    }
    bool hasRed = (memchr(buf, BLOCK_ORE_REDSTONE_LIT, CH_BLOCKS) != NULL);
    if (outHasRedstoneTicks) *outHasRedstoneTicks = hasRed;

    if (hasLight && outLightNibbles)
        memcpy(outLightNibbles, buf + OFF_SKY, CH_NIBBLE * 2);

    return true;
}

void chunkStorageFinishLoad(World* w, int cx, int cz, bool hasRedstoneTicks) {
    if (hasRedstoneTicks) {
        unsigned char col[128];
        for (int lx = 0; lx < 16; lx++) {
            for (int lz = 0; lz < 16; lz++) {
                int gx = cx * 16 + lx, gz = cz * 16 + lz;
                blockColumnGet(w, gx, gz, col);
                for (int y = 0; y < 128; y++) {
                    if (col[y] == BLOCK_ORE_REDSTONE_LIT)
                        worldScheduleTick(w, gx, y, gz, BLOCK_ORE_REDSTONE_LIT, 30);
                }
            }
        }
    }
    StorageGuard guard;
    TileEntityStorage::loadChunk(cx, cz, s_teEnv);
}

bool chunkStorageLoad(World* w, int cx, int cz, bool* outGotLight, bool* outPopulated) {
    bool hasRed = false;
    bool gotLight = false;
    unsigned char* lightTmp = (unsigned char*)malloc(CH_NIBBLE * 2);
    if (!chunkStorageLoadTerrain(w, cx, cz, &gotLight, outPopulated, lightTmp, &hasRed)) {
        free(lightTmp);
        if (outGotLight) *outGotLight = true;
        return false;
    }
    if (outGotLight) *outGotLight = gotLight;
    chunkStorageFinishLoad(w, cx, cz, hasRed);
    if (gotLight && lightTmp) {
        worldRecalcChunkHeightmap(w, cx, cz);
        lightLoadChunk(w, cx, cz, lightTmp, lightTmp + CH_NIBBLE);
    }
    free(lightTmp);
    return true;
}

static void captureChunkRecord(World* w, int cx, int cz, unsigned char* buf) {
    memset(buf, 0, CH_RECORD);
    for (int lx = 0; lx < 16; lx++) {
        for (int lz = 0; lz < 16; lz++) {
            int gx = cx * 16 + lx, gz = cz * 16 + lz;
            int dstBase = chunkIdx(lx, lz, 0);

            blockColumnGet(w, gx, gz, buf + dstBase);
            worldDataColumnGet(w, gx, gz, buf + OFF_DATA + (dstBase >> 1));
        }
    }

    for (int y = 0; y < 128; y++) {
        bool skyDark = lightPlaneAllDark(w, 0, cx * 16, y, cz * 16);
        bool blkDark = lightPlaneAllDark(w, 1, cx * 16, y, cz * 16);
        if (skyDark && blkDark) continue;
        for (int lx = 0; lx < 16; lx++) {
            for (int lz = 0; lz < 16; lz++) {
                int gx = cx * 16 + lx, gz = cz * 16 + lz;
                int idx = chunkIdx(lx, lz, y);
                if (!skyDark) nibSet(buf + OFF_SKY, idx, lightSkyGet(w, gx, y, gz));
                if (!blkDark) nibSet(buf + OFF_BLK, idx, lightBlockGet(w, gx, y, gz));
            }
        }
    }
    memcpy(buf + CH_PAYLOAD, CH_MAGIC, 4);
    if (!worldSlot(w, cx, cz)->terrainPopulated) buf[CH_TR_FLAGS] = CH_TR_UNPOPULATED;
}

bool chunkStorageCaptureRecord(World* w, int cx, int cz, unsigned char* outRec) {
    if (!outRec) return false;
    captureChunkRecord(w, cx, cz, outRec);
    {
        StorageGuard guard;
        s_teEnv.invalidate();
        if (!TileEntityStorage::saveChunk(cx, cz, s_teEnv))
            LOGI("chunkStorage: chunk %d,%d tile entities not written (%u so far)\n",
                 cx, cz, TileEntityStorage::saveFails());
    }
    worldSlot(w, cx, cz)->unsaved = false;
    return true;
}

static bool writeRecordCompressed(RegionFile* rf, int lx, int lz, const unsigned char* rec) {
    unsigned char* scratch = ioScratch();
    if (scratch) {
        int clen = compressChunkRle(rec, CH_RECORD, scratch, CH_RECORD - 1);
        if (clen > 0 && clen < CH_RECORD)
            return rf->writeChunk(lx, lz, scratch, clen);
    }
    return rf->writeChunk(lx, lz, rec, CH_RECORD);
}

bool chunkStorageWriteRecord(int cx, int cz, unsigned char* rec) {
    if (!rec) return false;
    unsigned int crc = crc32(rec, CH_PAYLOAD);
    for (int i = 0; i < 4; i++) rec[CH_TR_CRC + i] = (unsigned char)(crc >> (i * 8));
    StorageGuard guard;
    RegionFile* rf = regionFor(cx, cz, true);
    if (!rf) return false;
    return writeRecordCompressed(rf, cx & 31, cz & 31, rec);
}

bool chunkStorageSave(World* w, int cx, int cz) {
    StorageGuard guard;
    s_teEnv.invalidate();          // see LevelTeEnv: the pointer cache is per-save
    RegionFile* rf = regionFor(cx, cz, true);
    if (!rf) return false;
    unsigned char* buf = payload();
    if (!buf) { LOGI("chunkStorage: no room for the save buffer\n"); return false; }

    captureChunkRecord(w, cx, cz, buf);
    unsigned int crc = crc32(buf, CH_PAYLOAD);
    for (int i = 0; i < 4; i++) buf[CH_TR_CRC + i] = (unsigned char)(crc >> (i * 8));
    if (!writeRecordCompressed(rf, cx & 31, cz & 31, buf)) return false;

    if (!TileEntityStorage::saveChunk(cx, cz, s_teEnv))
        LOGI("chunkStorage: chunk %d,%d tile entities not written (%u so far)\n",
             cx, cz, TileEntityStorage::saveFails());

    worldSlot(w, cx, cz)->unsaved = false;
    return true;
}

bool chunkStorageSaveChunkTileEntities(int cx, int cz) {
    if (!s_haveDir || s_unreachable) return false;
    StorageGuard guard;
    s_teEnv.invalidate();
    return TileEntityStorage::saveChunk(cx, cz, s_teEnv);
}
