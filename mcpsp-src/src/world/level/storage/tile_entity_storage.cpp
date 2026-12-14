// Tile-entity persistence, kept deliberately OUT of the chunk record.
//
// Before this file existed there was no save/load path over
// Level::tileEntities at all: chunkStorageSave() wrote blocks, metadata, the
// three light nibbles, the heightmap and a CRC, and nothing else. Chest
// contents, furnace contents/cook state and sign text were lost on quit.
//
// WHY A SIDE FILE AND NOT A CHUNK-FORMAT CHANGE
// CH_RECORD is a fixed size and chunkStorageLoad() rejects anything shorter
// than CH_RECORD, so growing the record would make every existing saved world
// unreadable (and the record is CRC'd, so half-growing it is worse still). A
// side file leaves r.<rx>.<rz>.dat byte-identical to what the previous build
// wrote.
//
// WHY ONE FILE PER 32x32-CHUNK REGION
//   * Per chunk (t.<cx>.<cz>.dat) would be up to 1024 tiny files per region and
//     tens of thousands for a streamed world. FAT on a Memory Stick charges a
//     directory entry and a whole cluster for each: 4KB burned for a 300-byte
//     record, plus a directory that every scan has to walk file by file. That
//     is the one shape that actively hurts.
//   * One file for the whole world is worse for a different reason: saves here
//     are per chunk and happen on every eviction (chunk_cache.cpp evict() /
//     worldSaveResident()), so a single world file would have to be rewritten
//     or patched per chunk -- O(world) I/O for an O(chunk) event. Avoiding that
//     means holding the whole thing in RAM, which is exactly the allocation
//     32MB cannot spare.
//   * A region file mirrors the chunk store sitting next to it: same 32x32
//     addressing, same region coords, same "only regions that actually have
//     tile entities ever get a file", same lifetime (deleted with the world
//     directory). A chunk save touches an 8KB index plus one small record.
//
// RAM: unlike the chunk store's REGION_CACHE (4 x ~40KB of RegionFile state)
// this module holds no buffer and no handle between calls. A save builds one
// record in a local MemWriter bounded by MAX_CHUNK_BYTES and drops it; a load
// allocates exactly one record and frees it. The file is opened and closed
// inside the call. Callers already hold the chunk store's semaphore
// (StorageGuard in chunk_storage.cpp), so no lock lives here.
//
// A missing side file is not an error. It means "no tile entities", which is
// what every world written by an older build looks like.
//
// FILE FORMAT  (little-endian throughout)
//   header   16 bytes : "MPTE" | u32 version(1) | u32 regionSlots(1024) | u32 reserved
//   index    1024 x 8 : u32 recordOffset, u32 recordLength   (0,0 = empty slot)
//   records  N        : <recordLength bytes of NBT> | u32 crc32 of those bytes
// The index is written last and is the commit point, so a power loss mid-save
// can only lose the newest record, never the file. Every offset and length is
// range-checked against the real file size on read; a record that fails its
// CRC or its NBT preflight is dropped, which reads as "no tile entities" -- the
// block record still loads normally.
//
// The record body is ordinary NBT:  { TileEntities: [ {id,x,y,z,...}, ... ] }
// with exactly the same field names and the same class save()/load() methods
// that level_storage.cpp's entities.dat already uses, so a tile entity read
// from either file is identical.

#include "world/level/storage/tile_entity_storage.h"
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/level/tile/entity/sign_tile_entity.h"
#include "world/level/chunk/chunk.h"

#include "nbt/compound_tag.h"
#include "nbt/list_tag.h"
#include "nbt/byte_array_tag.h"
#include "nbt/string_tag.h"
#include "nbt/nbt_io.h"
#include "util/data_io.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifndef STORAGE_LOG
#define STORAGE_LOG 0
#endif
#if STORAGE_LOG
#define LOGI printf
#else
#define LOGI(...) ((void)0)
#endif

static const int  REGION_SIDE  = 32;
static const int  REGION_SLOTS = REGION_SIDE * REGION_SIDE;

static const char MPTE_MAGIC[4] = { 'M', 'P', 'T', 'E' };
static const int  MPTE_VERSION = 1;
static const int  HDR_BYTES    = 16;
static const int  SLOT_BYTES   = 8;
static const int  DATA_START   = HDR_BYTES + REGION_SLOTS * SLOT_BYTES;
static const int  CRC_BYTES    = 4;

// Hard limits. A real chunk cannot come close; they exist so that a corrupt or
// duplicated record can never turn into an unbounded allocation or an
// unbounded file.
static const int  MAX_TES_PER_CHUNK = 128;
static const int  MAX_CHUNK_BYTES   = 64 * 1024;
static const int  MAX_LIST_ELEMS    = 512;   // chest saves 27, furnace 3

static char s_dir[256];
static bool s_haveDir = false;
static unsigned int s_crcFails = 0;
static unsigned int s_saveFails = 0;

struct MissingTeRegion { int rx, rz; bool valid; };
static const int TE_MISSING_CACHE = 32;
static MissingTeRegion s_missingTe[TE_MISSING_CACHE];
static int s_missingTeNext = 0;

static bool isTeRegionMissing(int rx, int rz) {
    for (int i = 0; i < TE_MISSING_CACHE; i++)
        if (s_missingTe[i].valid && s_missingTe[i].rx == rx && s_missingTe[i].rz == rz) return true;
    return false;
}
static void markTeRegionMissing(int rx, int rz) {
    for (int i = 0; i < TE_MISSING_CACHE; i++)
        if (s_missingTe[i].valid && s_missingTe[i].rx == rx && s_missingTe[i].rz == rz) return;
    s_missingTe[s_missingTeNext].rx = rx;
    s_missingTe[s_missingTeNext].rz = rz;
    s_missingTe[s_missingTeNext].valid = true;
    s_missingTeNext = (s_missingTeNext + 1) % TE_MISSING_CACHE;
}
static void clearTeRegionMissing(int rx, int rz) {
    for (int i = 0; i < TE_MISSING_CACHE; i++)
        if (s_missingTe[i].valid && s_missingTe[i].rx == rx && s_missingTe[i].rz == rz)
            s_missingTe[i].valid = false;
}
static void resetTeRegionMissing() {
    for (int i = 0; i < TE_MISSING_CACHE; i++) s_missingTe[i].valid = false;
    s_missingTeNext = 0;
}

unsigned int TileEntityStorage::crcFails()  { return s_crcFails; }
unsigned int TileEntityStorage::saveFails() { return s_saveFails; }

// ----------------------------------------------------------- little endian

static void putU32(unsigned char* p, unsigned int v) {
    p[0] = (unsigned char)(v      ); p[1] = (unsigned char)(v >>  8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}
static unsigned int getU32(const unsigned char* p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

// Same polynomial as chunk_storage.cpp's crc32(). Duplicated rather than
// shared so this module does not depend on the chunk record's internals, and
// so the host round-trip test can link it without pulling the PSP build in.
static unsigned int crc32(const unsigned char* p, int n) {
    unsigned int c = 0xFFFFFFFFu;
    for (int i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (unsigned int)(-(int)(c & 1)));
    }
    return ~c;
}

// ------------------------------------------------------------------- paths

static inline int regionOf(int c) { return c >> 5; }

static void regionPath(char* out, size_t n, int rx, int rz) {
    // Always t.<rx>.<rz>.dat. chunk_storage's "chunks.dat" for region 0,0 is a
    // legacy name from before region files existed; this format has no legacy.
    snprintf(out, n, "%s/t.%d.%d.dat", s_dir, rx, rz);
}

static int slotOf(int cx, int cz) { return (cz & 31) * REGION_SIDE + (cx & 31); }

// ------------------------------------------------------------ NBT preflight

// Tag's type codes are static members, not free constants; alias them so the
// scanner below reads like the format spec.
enum {
    TAG_End        = Tag::TAG_End,
    TAG_Byte       = Tag::TAG_Byte,
    TAG_Short      = Tag::TAG_Short,
    TAG_Int        = Tag::TAG_Int,
    TAG_Long       = Tag::TAG_Long,
    TAG_Float      = Tag::TAG_Float,
    TAG_Double     = Tag::TAG_Double,
    TAG_Byte_Array = Tag::TAG_Byte_Array,
    TAG_String     = Tag::TAG_String,
    TAG_List       = Tag::TAG_List,
    TAG_Compound   = Tag::TAG_Compound
};

// Walks the raw tag stream and rejects anything that cannot be a sane record
// BEFORE the real reader allocates for it. Two concrete hazards are being
// defended against, both reachable from one corrupt byte:
//   * ListTag::load() trusts its declared element count and will happily build
//     two billion tags out of a 12-byte lie. Every element occupies at least
//     one byte, so "declared count <= bytes left" bounds the work; its own cap
//     then keeps the tag count in single digits.
//   * CompoundTag uses std::map<std::string,Tag*>, so a record with millions of
//     distinct sibling names is a slow, allocation-heavy path even though each
//     tag is small. The deep payload therefore gets its own tight budget: an
//     honest record of a 128-entity chunk needs about 14 bytes per tag, so a
//     cap of 65536 tags is two orders of magnitude of headroom and still
//     bounds the walk to a few tens of milliseconds at worst.
static const int MAX_TAGS = 65536;

struct NbtScan {
    const unsigned char* p;
    int len, pos;
    int tags;
    bool ok;

    bool bump() {
        if (++tags > MAX_TAGS) { ok = false; return false; }
        return true;
    }

    bool need(int n) { if (n < 0 || pos + n > len) { ok = false; return false; } return true; }
    bool u8(int* v)  { if (!need(1) || !bump()) return false; *v = p[pos]; pos += 1; return true; }
    bool str() {
        if (!need(2)) return false;
        // writeString() emits the length as a native short (little-endian).
        int n = p[pos] | (p[pos + 1] << 8);
        pos += 2;
        if (!need(n)) return false;
        pos += n;
        return true;
    }
    bool payload(int type, int depth) {
        if (depth > 8) { ok = false; return false; }
        switch (type) {
        case TAG_Byte:       return need(1) ? (pos += 1, true) : false;
        case TAG_Short:      return need(2) ? (pos += 2, true) : false;
        case TAG_Int:
        case TAG_Float:      return need(4) ? (pos += 4, true) : false;
        case TAG_Long:
        case TAG_Double:     return need(8) ? (pos += 8, true) : false;
        case TAG_Byte_Array: {
            if (!need(4)) return false;
            int n = (int)getU32(p + pos); pos += 4;
            if (n < 0 || !need(n)) return false;
            pos += n;
            return true;
        }
        case TAG_String:     return str();
        case TAG_List: {
            if (!need(5)) return false;
            int et = p[pos]; pos += 1;
            int n = (int)getU32(p + pos); pos += 4;
            if (n < 0 || n > MAX_LIST_ELEMS || n > len - pos) { ok = false; return false; }
            for (int i = 0; i < n; i++)
                if (!payload(et, depth + 1)) return false;
            return true;
        }
        case TAG_Compound:
            for (;;) {
                int t;
                if (!u8(&t)) return false;
                if (t == TAG_End) return true;
                if (!str()) return false;
                if (!payload(t, depth + 1)) return false;
            }
        default:
            ok = false;
            return false;
        }
    }
};

static bool preflight(const unsigned char* buf, int len) {
    if (!buf || len < 3) return false;
    NbtScan s;
    s.p = buf; s.len = len; s.pos = 0; s.tags = 0; s.ok = true;
    int type;
    if (!s.u8(&type) || type != TAG_Compound) return false;
    if (!s.str()) return false;
    if (!s.payload(TAG_Compound, 0)) return false;
    return s.ok;
}

// -------------------------------------------------------------- TE id names

// Identical strings to level_storage.cpp's tileEntityName(), so a tile entity
// read from entities.dat and one read from here are indistinguishable.
static const char* teName(int type) {
    if (type == TE_SIGN)       return "Sign";
    if (type == TE_CHEST)      return "Chest";
    if (type == TE_FURNACE)    return "Furnace";
    if (type == TE_REACTOR)    return "NetherReactor";
    return "";
}

static int teTypeOfName(const std::string& id) {
    if (id == "Sign")          return TE_SIGN;
    if (id == "Chest")         return TE_CHEST;
    if (id == "Furnace")       return TE_FURNACE;
    if (id == "NetherReactor") return TE_REACTOR;
    return 0;
}

// The block ids that can still own a tile entity of this type. A saved chest
// whose block is now air/stone must not come back, and a chest replaced by a
// furnace must not come back as a chest.
static bool blockHoldsTe(int id, int type) {
    switch (type) {
    case TE_CHEST:   return id == BLOCK_CHEST;
    case TE_FURNACE: return id == BLOCK_FURNACE || id == BLOCK_FURNACE_LIT;
    case TE_SIGN:    return id == BLOCK_SIGN || id == BLOCK_WALL_SIGN;
    case TE_REACTOR: return id == BLOCK_NETHER_REACTOR;
    }
    return false;
}

static bool inChunk(int v, int c) { return v >= c * 16 && v < c * 16 + 16; }

// ------------------------------------------------------------ index helpers
//
// The region index is 1024 x (u32 offset, u32 length). It is kept in ONE static
// 8KB byte buffer and read/written in place -- on a 32MB machine the difference
// between "raw bytes" and "raw bytes plus a parsed struct" is worth having, and
// it removes the two-local-arrays version's 16KB of stack.

static const int INDEX_BYTES = REGION_SLOTS * SLOT_BYTES;
static unsigned char s_idx[INDEX_BYTES];

static void idxClear() { memset(s_idx, 0, INDEX_BYTES); }
static unsigned int idxOff(int i) { return getU32(s_idx + i * SLOT_BYTES); }
static unsigned int idxLen(int i) { return getU32(s_idx + i * SLOT_BYTES + 4); }
static void idxSet(int i, unsigned int off, unsigned int len) {
    putU32(s_idx + i * SLOT_BYTES, off);
    putU32(s_idx + i * SLOT_BYTES + 4, len);
}

// Reads the header and the index. Every offset/length is range-checked against
// the real file size; anything that points outside the file is treated as an
// empty slot rather than followed.
static bool readIndex(FILE* f, long* outSize) {
    idxClear();
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (outSize) *outSize = sz;
    if (sz < DATA_START) return false;

    fseek(f, 0, SEEK_SET);
    unsigned char hdr[HDR_BYTES];
    if (fread(hdr, 1, HDR_BYTES, f) != (size_t)HDR_BYTES) return false;
    if (memcmp(hdr, MPTE_MAGIC, 4) != 0) return false;
    if ((int)getU32(hdr + 4) != MPTE_VERSION) return false;

    if (fread(s_idx, 1, INDEX_BYTES, f) != (size_t)INDEX_BYTES) return false;
    for (int i = 0; i < REGION_SLOTS; i++) {
        const unsigned int off = idxOff(i), len = idxLen(i);
        if (!off) continue;
        if ((long)off + (long)len + CRC_BYTES > sz) idxSet(i, 0, 0);
    }
    return true;
}

// Writes header + index and rewinds to 0. This is the commit point of a save:
// payload bytes are written and flushed first, the index admits them last.
static bool writeIndex(FILE* f) {
    unsigned char hdr[HDR_BYTES];
    memcpy(hdr, MPTE_MAGIC, 4);
    putU32(hdr + 4, MPTE_VERSION);
    putU32(hdr + 8, REGION_SLOTS);
    putU32(hdr + 12, 0);
    if (fseek(f, 0, SEEK_SET) != 0) return false;
    if (fwrite(hdr, 1, HDR_BYTES, f) != (size_t)HDR_BYTES) return false;
    return fwrite(s_idx, 1, INDEX_BYTES, f) == (size_t)INDEX_BYTES;
}

// Rewrites header+index into an empty (or truncated) region file and pads the
// file out to DATA_START. The padding matters: without it the first record
// would be written past EOF, which relies on the FAT driver turning a seek
// beyond the end into a zero-filled hole. Writing the zeros explicitly costs one
// 4KB write, once, and removes the assumption.
static bool createEmpty(FILE* f, long haveBytes) {
    idxClear();
    if (!writeIndex(f)) return false;
    if (haveBytes < DATA_START) {
        static const unsigned char zero[512] = { 0 };
        if (fseek(f, haveBytes > 0 ? haveBytes : 0, SEEK_SET) != 0) return false;
        long left = DATA_START - (haveBytes > 0 ? haveBytes : 0);
        while (left > 0) {
            long n = left < (long)sizeof(zero) ? left : (long)sizeof(zero);
            if (fwrite(zero, 1, (size_t)n, f) != (size_t)n) return false;
            left -= n;
        }
    }
    return fflush(f) == 0;
}

// Rewrite the region with only its live records. Append-only records mean a
// chest that is saved over and over leaves dead bytes behind; without this the
// file would grow without bound on a Memory Stick.
static bool compactRegion(const char* path) {
    FILE* src = fopen(path, "r+b");
    if (!src) return true;                  // nothing to compact

    long sz = 0;
    if (!readIndex(src, &sz)) { fclose(src); return true; }

    char tmp[336], bak[336];
    snprintf(tmp, sizeof(tmp), "%s_new", path);
    snprintf(bak, sizeof(bak), "%s_old", path);

    FILE* dst = fopen(tmp, "wb");
    if (!dst) { fclose(src); return false; }
    bool ok = writeIndex(dst);

    static unsigned char page[512];
    for (int i = 0; ok && i < REGION_SLOTS; i++) {
        const unsigned int off = idxOff(i), len = idxLen(i);
        if (!off) continue;
        long want = (long)len + CRC_BYTES;
        long newOff = ftell(dst);
        if (fseek(src, (long)off, SEEK_SET) != 0) { ok = false; break; }
        for (long done = 0; ok && done < want; ) {
            long n = (want - done < (long)sizeof(page)) ? want - done : (long)sizeof(page);
            if (fread(page, 1, (size_t)n, src) != (size_t)n) { ok = false; break; }
            if (fwrite(page, 1, (size_t)n, dst) != (size_t)n) { ok = false; break; }
            done += n;
        }
        if (newOff < 0) ok = false;
        idxSet(i, (unsigned int)newOff, len);
    }
    if (ok) ok = writeIndex(dst);
    if (ok) ok = fflush(dst) == 0;
    if (fclose(dst) != 0) ok = false;
    fclose(src);

    if (!ok) { remove(tmp); return false; }

    // Rename in the same style as level_storage.cpp's writeDatFile(): this
    // platform's rename does not reliably replace an existing file.
    remove(bak);
    if (rename(path, bak) != 0) { remove(tmp); return false; }
    if (rename(tmp, path) != 0) { rename(bak, path); remove(tmp); return false; }
    remove(bak);
    LOGI("tileEntityStorage: compacted %s\n", path);
    return true;
}

// Serialized size of a tag body, plus 3 bytes for the type+name-length a
// compound child carries. Exact for every tag type this format writes (the
// delta is only ever used to stay under a budget that has 256 bytes of slack).
static int nbtBodyBytes(Tag* t) {
    switch (t->getId()) {
    case Tag::TAG_Byte:   return 1;
    case Tag::TAG_Short:  return 2;
    case Tag::TAG_Int:
    case Tag::TAG_Float:  return 4;
    case Tag::TAG_Long:
    case Tag::TAG_Double: return 8;
    case Tag::TAG_Byte_Array: {
        ByteArrayTag* b = (ByteArrayTag*)t;
        return 4 + b->data.len;
    }
    case Tag::TAG_String: return 2 + (int)((StringTag*)t)->data.length();
    case Tag::TAG_List: {
        ListTag* l = (ListTag*)t;
        int n = 5;                                   // type byte + count
        for (int i = 0; i < l->size(); i++) n += nbtBodyBytes(l->get(i));
        return n;
    }
    case Tag::TAG_Compound: {
        CompoundTag* c = (CompoundTag*)t;
        std::vector<Tag*> kids;
        c->getAllTags(kids);
        int n = 1;                                   // TAG_End
        for (size_t i = 0; i < kids.size(); i++)
            n += 3 + (int)kids[i]->getName().length() + nbtBodyBytes(kids[i]);
        return n;
    }
    }
    return 8;
}

// ---------------------------------------------------------------- public API

void TileEntityStorage::init(const char* absDir) {
    shutdown();
    snprintf(s_dir, sizeof(s_dir), "%s", absDir ? absDir : "");
    s_haveDir = (s_dir[0] != 0);
}

void TileEntityStorage::shutdown() {
    // Nothing is held open between calls; this only forgets the directory.
    s_dir[0] = 0;
    s_haveDir = false;
    resetTeRegionMissing();
}

void TileEntityStorage::dropOpenFiles() {
    resetTeRegionMissing();
}

void TileEntityStorage::discardChunk(int cx, int cz) {
    if (!s_haveDir) return;
    char path[320];
    regionPath(path, sizeof(path), regionOf(cx), regionOf(cz));
    FILE* f = fopen(path, "r+b");
    if (!f) return;                                   // no side file at all
    long sz = 0;
    if (!readIndex(f, &sz)) { fclose(f); return; }
    const int s = slotOf(cx, cz);
    if (!idxOff(s)) { fclose(f); return; }
    idxSet(s, 0, 0);
    bool ok = writeIndex(f) && fflush(f) == 0;
    fclose(f);
    LOGI("tileEntityStorage: dropped stale record for chunk %d,%d (%s)\n",
         cx, cz, ok ? "ok" : "write failed");
    (void)ok;
}

bool TileEntityStorage::saveChunk(int cx, int cz, TileEntityEnv& env) {
    if (!s_haveDir) return false;

    // Collect the eligible entities first: "this chunk has no tile entities"
    // must cost nothing on disk.
    //
    // MAX_TES_PER_CHUNK and MAX_CHUNK_BYTES are both hard stops, and they
    // degrade instead of failing: a chunk with more entities (or fatter ones)
    // than the budget still saves as many as fit. Refusing the whole chunk
    // would be a data-loss path, and a chunk of 16x16x128 cannot legitimately
    // hold anything near either limit (a full chest is ~1.7KB and there are
    // only 256 columns, so 128 entities is already unreachable in play).
    ListTag* list = 0;
    int budget = MAX_CHUNK_BYTES - 256;          // headroom for the list header
    int dropped = 0;
    int n = env.chunkTeCount(cx, cz);
    if (n > MAX_TES_PER_CHUNK) { dropped += n - MAX_TES_PER_CHUNK; n = MAX_TES_PER_CHUNK; }
    for (int i = 0; i < n; i++) {
        TileEntity* te = env.chunkTeAt(cx, cz, i);
        if (!te) continue;
        if (te->removed) continue;                     // broken this frame
        if (!te->shouldSave()) continue;               // e.g. empty cold furnace
        if (!inChunk(te->x, cx) || !inChunk(te->z, cz)) continue;
        if (te->y < 0 || te->y >= CHUNK_SY) continue;
        // The block may have been broken and replaced since: do not resurrect.
        if (!blockHoldsTe(env.blockAt(te->x, te->y, te->z), te->type)) continue;
        const char* nm = teName(te->type);
        if (!nm[0]) continue;                          // unknown type: skip

        CompoundTag* c = new CompoundTag();
        if (!te->save(c)) { delete c; continue; }
        c->putString("id", nm);

        // Price the entity before committing to it, so the record can never
        // exceed what the reader will accept. Measured on the tag tree rather
        // than by serializing twice: a second full write of the same entity
        // would be pointless work on a PSP.
        const int cost = nbtBodyBytes(c) + 8;
        if (cost > budget) { delete c; dropped++; continue; }
        budget -= cost;

        if (!list) list = new ListTag("TileEntities");
        list->add(c);
    }
    if (dropped) {
        LOGI("tileEntityStorage: chunk %d,%d: %d tile entities over the cap, not written\n",
             cx, cz, dropped);
        s_saveFails++;
    }

    char path[320];
    regionPath(path, sizeof(path), regionOf(cx), regionOf(cz));
    int s = slotOf(cx, cz);

    const int rx = regionOf(cx), rz = regionOf(cz);
    if (!list) {
        if (isTeRegionMissing(rx, rz)) return true;
        // No tile entities now. If the region file does not exist there is
        // nothing to do at all; otherwise clear this chunk's slot so a chest
        // that was emptied and broken does not come back.
        FILE* f = fopen(path, "r+b");
        if (!f) { markTeRegionMissing(rx, rz); return true; }
        long sz = 0;
        bool ok = readIndex(f, &sz);
        if (ok && idxOff(s)) {
            idxSet(s, 0, 0);
            ok = writeIndex(f) && fflush(f) == 0;
        }
        fclose(f);
        if (ok) return true;
        s_saveFails++;
        return false;
    }

    CompoundTag root;
    root.put("TileEntities", list);                    // takes ownership
    MemWriter mw;
    NbtIo::write(&root, &mw);
    root.deleteChildren();

    const int payload = (int)mw.buf.size();
    if (payload <= 0 || payload > MAX_CHUNK_BYTES) {
        LOGI("tileEntityStorage: chunk %d,%d needs %d bytes, refusing\n", cx, cz, payload);
        s_saveFails++;
        return false;
    }

    clearTeRegionMissing(rx, rz);
    FILE* f = fopen(path, "r+b");
    if (!f) f = fopen(path, "w+b");
    if (!f) {
        LOGI("tileEntityStorage: cannot open %s\n", path);
        s_saveFails++;
        return false;
    }

    long sz = 0;
    if (!readIndex(f, &sz)) {
        if (sz >= DATA_START) {
            // A header we do not understand (a newer version?). Leave it alone
            // rather than overwrite somebody else's format.
            LOGI("tileEntityStorage: %s is not version %d, not touching it\n",
                 path, MPTE_VERSION);
            fclose(f);
            s_saveFails++;
            return false;
        }
        // Empty or truncated: rebuild from scratch. Nothing in a partial header
        // is salvageable.
        if (!createEmpty(f, sz)) { fclose(f); s_saveFails++; return false; }
        sz = DATA_START;
    }
    if (sz < DATA_START) sz = DATA_START;

    // Reuse the existing record's space when the new one is no bigger (the
    // common case: same chest, different contents), else append. Payload first,
    // index last -- the index is the commit point.
    long writeOff = (idxOff(s) && idxLen(s) >= (unsigned int)payload)
                  ? (long)idxOff(s) : sz;

    unsigned char tail[CRC_BYTES];
    putU32(tail, crc32(&mw.buf[0], payload));
    bool ok = fseek(f, writeOff, SEEK_SET) == 0
           && fwrite(&mw.buf[0], 1, payload, f) == (size_t)payload
           && fwrite(tail, 1, CRC_BYTES, f) == (size_t)CRC_BYTES;

    idxSet(s, (unsigned int)writeOff, (unsigned int)payload);
    if (ok) ok = writeIndex(f);
    if (ok) ok = fflush(f) == 0;
    fclose(f);
    if (!ok) { s_saveFails++; return false; }

    // Housekeeping: if dead bytes now outnumber live ones by more than 2:1,
    // rewrite the file with only the live records.
    {
        long dataBytes = (long)sz + (writeOff == sz ? (long)payload + CRC_BYTES : 0)
                       - DATA_START;
        long liveBytes = 0;
        for (int i = 0; i < REGION_SLOTS; i++)
            if (idxOff(i)) liveBytes += (long)idxLen(i) + CRC_BYTES;
        if (dataBytes > 2 * liveBytes + 4096) {
            if (!compactRegion(path)) {
                // Fragmentation is housekeeping, not data loss: the record is
                // already safely on disk.
                LOGI("tileEntityStorage: compaction of %s failed\n", path);
            }
        }
    }
    return true;
}

void TileEntityStorage::loadChunk(int cx, int cz, TileEntityEnv& env) {
    if (!s_haveDir) return;

    const int rx = regionOf(cx), rz = regionOf(cz);
    if (isTeRegionMissing(rx, rz)) return;

    char path[320];
    regionPath(path, sizeof(path), rx, rz);
    FILE* f = fopen(path, "rb");
    if (!f) { markTeRegionMissing(rx, rz); return; }   // no side file: no TEs

    long sz = 0;
    if (!readIndex(f, &sz)) { fclose(f); return; }
    const int s = slotOf(cx, cz);
    const unsigned int refOff = idxOff(s), refLen = idxLen(s);
    if (!refOff || !refLen) { fclose(f); return; }
    if ((int)refLen > MAX_CHUNK_BYTES) {
        LOGI("tileEntityStorage: chunk %d,%d record is %u bytes, ignoring\n", cx, cz, refLen);
        fclose(f);
        return;
    }

    // Exactly one allocation per loaded chunk, freed before this returns.
    unsigned char* buf = (unsigned char*)malloc(refLen + CRC_BYTES);
    if (!buf) { fclose(f); return; }
    bool ok = fseek(f, (long)refOff, SEEK_SET) == 0 &&
              fread(buf, 1, refLen + CRC_BYTES, f) == refLen + CRC_BYTES;
    fclose(f);
    if (!ok) { free(buf); return; }

    if (crc32(buf, (int)refLen) != getU32(buf + refLen)) {
        LOGI("tileEntityStorage: chunk %d,%d fails its checksum, dropping\n", cx, cz);
        s_crcFails++;
        free(buf);
        return;
    }
    if (!preflight(buf, (int)refLen)) {
        LOGI("tileEntityStorage: chunk %d,%d record is malformed, dropping\n", cx, cz);
        s_crcFails++;
        free(buf);
        return;
    }

    MemReader mr(buf, (int)refLen);
    CompoundTag* root = NbtIo::read(&mr);
    const bool truncated = mr.failed();
    free(buf);
    if (!root) return;
    if (truncated) { root->deleteChildren(); delete root; return; }

    if (root->contains("TileEntities", Tag::TAG_List)) {
        ListTag* list = root->getList("TileEntities");
        int n = list->size();
        if (n > MAX_TES_PER_CHUNK) n = MAX_TES_PER_CHUNK;
        for (int i = 0; i < n; i++) {
            Tag* t = list->get(i);
            if (!t || t->getId() != Tag::TAG_Compound) continue;
            CompoundTag* c = (CompoundTag*)t;

            const int type = teTypeOfName(c->getString("id"));
            if (!type) continue;

            const int x = c->getInt("x"), y = c->getInt("y"), z = c->getInt("z");
            if (!inChunk(x, cx) || !inChunk(z, cz)) continue;   // not this chunk
            if (y < 0 || y >= CHUNK_SY) continue;

            // The block decides whether the record still belongs here. A chest
            // broken before the save simply has no chest block any more.
            if (!blockHoldsTe(env.blockAt(x, y, z), type)) continue;

            TileEntity* te = env.makeTeAt(x, y, z);
            if (!te) continue;
            if (te->type != type) continue;   // block changed type: keep the new one
            te->load(c);
        }
    }
    root->deleteChildren();
    delete root;
}
