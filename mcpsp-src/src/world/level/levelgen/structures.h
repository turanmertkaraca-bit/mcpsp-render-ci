#ifndef MCPSP_WORLD_LEVEL_LEVELGEN_STRUCTURES_H
#define MCPSP_WORLD_LEVEL_LEVELGEN_STRUCTURES_H

// ---------------------------------------------------------------------------
// Structure generation (villages, desert temples, dungeons).
//
// DETERMINISM AND CHUNK SAFETY
//   Every structure is planned in WORLD space from (worldSeed, structure cell)
//   only -- never from the chunk that happens to be generating -- so the same
//   world seed always produces the same layout, and a chunk gets exactly the
//   same blocks whether it was generated first or re-derived later.
//
//   Nothing here may touch the chunk store of a chunk other than the one being
//   generated, and nothing here may pull a non-resident neighbour in (that is
//   how the PSP heap deadlocks). Every read goes through the StructureWorld
//   callbacks below, every write through structurePut(), which drops anything
//   that falls outside the target chunk. A village cell therefore has a fixed
//   footprint: a 3x3 group of chunks whose centre chunk owns the well, and
//   roads that meet exactly on the chunk seams.
//
//   structures_world.cpp is deliberately the ONLY file that includes world.h,
//   so this whole layer compiles and can be exercised on the host.
// ---------------------------------------------------------------------------

struct World;
struct StructureSink;      // defined below; the loot API below needs it early

// Salt values for the deterministic seed mixer.
enum {
    STRUCT_KIND_VILLAGE      = 1,   // does a village exist in this cell
    STRUCT_KIND_VILLAGE_PLAN = 2,   // which cell holds what
    STRUCT_KIND_VILLAGE_CELL = 3,   // per-cell jitter
    STRUCT_KIND_TEMPLE       = 4,
    STRUCT_KIND_DUNGEON      = 5,
    STRUCT_KIND_JUNGLE       = 6,
    STRUCT_KIND_WITCH_HUT    = 7
};

enum {
    // Java 1.7.10 MapGenVillage spacing: 1 candidate per 32x32 chunks, minDistance=8
    // (random origin inside 0..23 of each 32x32 region), 3x3 chunk village footprint.
    VILLAGE_CELL_CHUNKS   = 14,
    VILLAGE_MIN_DIST      = 4,
    VILLAGE_RADIUS_CHUNKS = 1,

    STRUCT_SEA_LEVEL      = 63,     // nothing is sited at or below this
    STRUCT_MAX_WRITES     = 4096,   // hard per-chunk write budget
    STRUCT_FOUNDATION_CAP = 8       // deepest foundation fill under one column
};

// ---------------------------------------------------------------------------
// Chest loot.
//
// The decoration phase has no Level, so it can neither create a ChestTileEntity
// nor fill one. It can, however, write the chest BLOCK: BLOCK_CHEST is an
// entity tile, so worldSetBlockAndData() gives it a TileEntity through the
// normal onPlace path the moment the block goes down. What the structure layer
// therefore does is only *record* "table N belongs at (x,y,z)"; the contents are
// rolled and put into the real ChestTileEntity/FillingContainer later, by
// structuresLootApply(), from the Level side (see feature_dungeon_loot.cpp).
// That keeps this layer free of World/Level, exactly like the rest of it.
//
// The list is small and hard-capped. A dungeon is one chunk and records two
// chests; a temple straddles four chunks and records one per chunk (its four
// treasure chests sit in the four corners of the chamber, one per quadrant), so
// two is the worst case and the rest of the cap is slack. The roll seed is
// derived from (worldSeed, table, position), so the same world always opens the
// same chest and two chests never share a roll.
// ---------------------------------------------------------------------------

enum { STRUCT_LOOT_DUNGEON    = 0,   // 1-3 weighted rolls
       STRUCT_LOOT_TEMPLE     = 1,   // 2-4 weighted rolls
       STRUCT_LOOT_JUNGLE     = 2,   // 2-5 weighted rolls
       STRUCT_LOOT_BLACKSMITH = 3 }; // 3-8 weighted rolls

enum { STRUCT_MAX_LOOT        = 8,    // chests recordable per chunk
       STRUCT_LOOT_MAX_STACKS = 8,    // distinct stacks one roll pass can produce
       STRUCT_MAX_VILLAGERS   = 4 };  // villagers recordable per chunk

// One weighted row of a loot table. Ids are ITEM_* from world/item/item.h;
// nothing here may name an item this port does not define.
struct StructureLootEntry {
    short item;
    unsigned char weight;
    unsigned char minCount, maxCount;
};

struct StructureLootPos {
    int x, y, z;
    unsigned int seed;              // derived from (worldSeed, table, x, y, z)
    unsigned char table;            // STRUCT_LOOT_*
};

struct StructureVillagerPos {
    int x, y, z;
    unsigned char profession;
};

// Rolls one chest's contents from (seed, table): at most `maxStacks` (item id,
// count) pairs, returning how many were written. Duplicate rows for the same
// item are merged, so a chest never shows two half stacks of the same thing.
// Pure and integer-only, so it is identical on the PSP's 32-bit long and on a
// 64-bit host.
int structureLootRoll(unsigned int seed, unsigned char table,
                      short* ids, unsigned char* counts, int maxStacks);

// Fills the chests a finished structure pass recorded in `s`. Must run after the
// block pass (the chest blocks have to be in the chunk) and only for a resident
// chunk. BLOCK_CHEST is an entity tile, so the block write has already made the
// real ChestTileEntity through Tile::onPlace; this only adds the rolled stacks
// to that chest's own FillingContainer. Guarded on "the container is still
// empty", so running it twice cannot duplicate loot. Returns how many chests it
// filled. Defined in feature_dungeon_loot.cpp: it is the only part of the loot
// path that needs Level.
int structuresLootApply(World* w, const StructureSink& s);
int structuresVillagersApply(World* w, const StructureSink& s);

// Terrain access. Read-only callbacks, all of them purely positional.
struct StructureWorld {
    void* ctx;
    void (*put)(void* ctx, int x, int y, int z, unsigned char id, unsigned char data);
    int  (*height)(void* ctx, int x, int z);             // first air y above the surface
    unsigned char (*top)(void* ctx, int x, int z);       // block id of the surface itself
    unsigned char (*block)(void* ctx, int x, int y, int z);
    bool (*ready)(void* ctx, int x, int z);              // the column's chunk is resident
};

struct StructureSink {
    StructureWorld world;
    int chunkX, chunkZ;
    int ox, oz;                 // world origin of the target chunk
    unsigned int writes;        // accepted block writes
    unsigned int dropped;       // dropped: outside the target chunk
    unsigned int clipped;       // dropped: budget exhausted
    unsigned char lootN;        // loot positions recorded (<= STRUCT_MAX_LOOT)
    StructureLootPos loot[STRUCT_MAX_LOOT];
    unsigned char villagerN;    // villager spawn positions recorded (<= STRUCT_MAX_VILLAGERS)
    StructureVillagerPos villagers[STRUCT_MAX_VILLAGERS];
    // Optional deterministic world-wide height & biome samplers (null in host mocks).
    int (*exactHeight)(void* ctx, int x, int z);
    int (*exactSurfKind)(void* ctx, int x, int z);
};

void structureSinkInit(StructureSink* s, const StructureWorld* world, int chunkX, int chunkZ);

// Writes. Out-of-chunk and out-of-world writes are counted and dropped.
bool structurePut(StructureSink* s, int x, int y, int z, unsigned char id, unsigned char data = 0);
bool structurePutIfAir(StructureSink* s, int x, int y, int z, unsigned char id, unsigned char data = 0);
void structureClear(StructureSink* s, int x, int y, int z);

// Record a chest position for the deferred loot pass. Positions outside the
// target chunk are dropped exactly like structurePut() drops writes, so a
// chest can never be registered in a chunk other than the one generating.
// The (x,y,z) block itself is not touched here.
bool structureLootAt(StructureSink* s, int x, int y, int z, unsigned char table,
                     unsigned int worldSeed);
bool structureVillagerAt(StructureSink* s, int x, int y, int z, unsigned char profession);

// Terrain reads. All return safe defaults for non-resident columns.
int  structureHeight(const StructureSink& s, int x, int z);
unsigned char structureTop(const StructureSink& s, int x, int z);
unsigned char structureBlock(const StructureSink& s, int x, int y, int z);
bool structureReady(const StructureSink& s, int x, int z);

// Seed mixer: pure, integer-only, identical on PSP (32-bit long) and on a
// 64-bit host because only the low 32 bits ever reach the Mersenne Twister.
unsigned int structureMixSeed(unsigned int worldSeed, unsigned int kind, int a, int b);

// Site test shared by every structure: all sampled columns resident, above sea
// level, dry, surface of the wanted kind, and not too steep.
enum { SURF_GRASSY = 0, SURF_SANDY = 1, SURF_JUNGLE = 2, SURF_SWAMP = 3 };
bool structureSiteOk(const StructureSink& s, int x0, int z0, int w, int d,
                     int surfKind, int maxRelief);

// Welds one column to the ground with `id` (at most STRUCT_FOUNDATION_CAP
// blocks). Every structure uses this so nothing ever floats.
// `underY` is the y of the structure's lowest block in that column; the fill
// runs from underY-1 down to (but not including) the terrain surface block.
void structureFoundation(StructureSink* s, int x, int z, int underY,
                         unsigned char id, unsigned char data = 0);

// Highest surface y under a footprint (the y of a surface block); -1 when no
// column is usable. That is the floor a structure has to clear.
int structureFootprintFloor(const StructureSink& s, int x0, int z0, int w, int d);

// Clamp a world coordinate into the sink's chunk. Structure bodies use these so
// a footprint that pokes over a chunk edge still reads *this* chunk's ground.
int structureClampX(const StructureSink& s, int x);
int structureClampZ(const StructureSink& s, int z);

// Structure type bits, ORed into structuresForChunk's `types`.
enum { STRUCT_TYPE_VILLAGE = 1, STRUCT_TYPE_TEMPLE = 2, STRUCT_TYPE_DUNGEON = 4,
       STRUCT_TYPE_ALL = 7 };

// Entry point used by the chunk generator: writes the parts of any enabled
// structure that fall inside chunk (chunkX, chunkZ). The result depends only on
// (worldSeed, chunkX, chunkZ, types), which is what makes re-deriving a chunk
// give identical blocks.
void structuresForChunk(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ,
                        unsigned int types = STRUCT_TYPE_ALL);

// Structure bodies. They assume the sink is already clipped to the chunk.
void structureVillageCellOrigin(unsigned int worldSeed, int cellX, int cellZ,
                                int* outChunkX, int* outChunkZ);
void structureVillagePart(StructureSink& s, unsigned int worldSeed, int cellX, int cellZ);
void structureDesertTemple(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ);
void structureJungleTemple(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ);
void structureWitchHut(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ);
void structureDungeon(StructureSink& s, unsigned int worldSeed, int chunkX, int chunkZ);

// World adapter: generates the structure parts for one chunk, for the given
// STRUCT_TYPE_* bits. Called from the chunk decoration phase. When `out` is
// given it receives the sink, so the caller can run the chest-loot step
// (structuresLootApply) as a separate pass once every block is down -- that is
// what genFeaturesDecorateStructures() does.
bool structuresGenerateChunk(World* w, long worldSeed, int chunkX, int chunkZ,
                             unsigned int types = STRUCT_TYPE_ALL,
                             StructureSink* out = 0);

extern unsigned int g_structureWrites;
extern unsigned int g_structureChunks;
extern unsigned int g_structureSkipped;
extern unsigned int g_structureChests;   // chests whose loot was actually applied

#endif
