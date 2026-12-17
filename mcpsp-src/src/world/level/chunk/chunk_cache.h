#ifndef MCPSP_WORLD_CHUNK_CACHE_H
#define MCPSP_WORLD_CHUNK_CACHE_H

struct World;

void worldGetChunk(World* w, int cx, int cz);

void worldEnsureArea(World* w, int cx, int cz, int r);

int worldStream(World* w, float px, float pz, int budgetMs);
void worldSetStreamForward(float fx, float fz);

// Radius (in chunks) the streaming system keeps resident around the player.
// Shared by the render loop and the initial preload so both agree.
int worldStreamRadius(const World* w);

bool worldStreamBusy();

void worldSaveResident(World* w);

void worldGenWorkerStart(World* w);
void worldGenWorkerFlushSave();
void worldGenWorkerStop();

extern unsigned int g_streamIn, g_streamOut;

#endif
