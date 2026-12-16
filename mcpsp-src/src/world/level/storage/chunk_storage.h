#ifndef MCPSP_WORLD_STORAGE_CHUNK_STORAGE_H
#define MCPSP_WORLD_STORAGE_CHUNK_STORAGE_H

struct World;

void chunkStorageInit(const char* absDir);
void chunkStorageShutdown();

void chunkStorageDropOpenFiles();

bool chunkStorageHasSave(const char* absDir);

bool chunkStorageUnreachable();
bool chunkStorageReady();
bool chunkStorageSaveChunkTileEntities(int cx, int cz);

int chunkStorageRecordBytes();
int chunkStorageLightNibbleBytes();

bool chunkStorageLoad(World* w, int cx, int cz, bool* outGotLight, bool* outPopulated = 0);
bool chunkStorageLoadTerrain(World* w, int cx, int cz, bool* outGotLight, bool* outPopulated,
                             unsigned char* outLightNibbles, bool* outHasRedstoneTicks);
void chunkStorageFinishLoad(World* w, int cx, int cz, bool hasRedstoneTicks);

extern unsigned int g_chunkCrcFails;

bool chunkStorageSave(World* w, int cx, int cz);
bool chunkStorageCaptureRecord(World* w, int cx, int cz, unsigned char* outRec);
bool chunkStorageWriteRecord(int cx, int cz, unsigned char* rec);

#endif
