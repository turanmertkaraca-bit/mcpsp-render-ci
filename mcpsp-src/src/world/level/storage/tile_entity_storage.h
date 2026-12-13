#ifndef MCPSP_WORLD_STORAGE_TILE_ENTITY_STORAGE_H
#define MCPSP_WORLD_STORAGE_TILE_ENTITY_STORAGE_H

class TileEntity;

// Bridge between the tile-entity side file and the live world.
//
// The record format does not need to know how a Level stores its tile
// entities, and keeping it that way is what lets the same code run on a host
// build (tools/te_roundtrip.cpp) against real ChestTileEntity /
// FurnaceTileEntity / SignTileEntity objects without dragging World, Level or
// the PSP headers in. chunk_storage.cpp supplies the one implementation that
// talks to Level::tileEntities.
class TileEntityEnv {
public:
    virtual ~TileEntityEnv() {}

    // Block id at a world position; BLOCK_AIR when the position is not loaded
    // or out of range.
    virtual int blockAt(int x, int y, int z) = 0;

    // Number of tile entities whose chunk is (cx,cz). Eligibility (removed /
    // shouldSave / block still there) is decided by the writer, not here.
    virtual int chunkTeCount(int cx, int cz) = 0;

    // The i-th of those, or NULL.
    virtual TileEntity* chunkTeAt(int cx, int cz, int i) = 0;

    // Create (or find) the tile entity that belongs at this position, register
    // it with the level and return it; NULL when the block there has no tile
    // entity. The returned entity is loaded from the record by the caller.
    virtual TileEntity* makeTeAt(int x, int y, int z) = 0;
};

// Tile entities live in a side file next to the chunk records, never inside
// CH_RECORD: the chunk record is a fixed size and chunkStorageLoad() rejects
// anything shorter, so growing it would invalidate every existing world.
// One file per 32x32-chunk region, named t.<rx>.<rz>.dat, mirroring the
// r.<rx>.<rz>.dat chunk regions (see tile_entity_storage.cpp for why a region
// file is the right shape on 32MB / FAT rather than per-chunk or per-world).
//
// A missing side file always means "no tile entities". None of these functions
// report an error just because there is nothing on disk.
namespace TileEntityStorage {

void init(const char* absDir);
void shutdown();
void dropOpenFiles();

// Write the tile entities of one chunk. Called from chunkStorageSave() for
// exactly the chunks that are being saved. Returns false only on a real I/O
// failure; "this chunk has no tile entities" is a success.
bool saveChunk(int cx, int cz, TileEntityEnv& env);

// Read the tile entities of one chunk into the world. Called from
// chunkStorageLoad() after the block columns are in place. Any problem with
// the side file is treated as "no tile entities", never as a failure.
void loadChunk(int cx, int cz, TileEntityEnv& env);

// The chunk's block record is being thrown away (failed checksum, short
// record), so its terrain is about to be regenerated from scratch. A surviving
// tile-entity record must not be re-applied to that new terrain later.
void discardChunk(int cx, int cz);

// Diagnostics only.
unsigned int crcFails();
unsigned int saveFails();

}

#endif
