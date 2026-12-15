#ifndef MCPSP_WORLD_LEVEL_LEVELGEN_MCPEGEN_H
#define MCPSP_WORLD_LEVEL_LEVELGEN_MCPEGEN_H

struct World;

void worldGenInit(long seed, int genMask);
void worldGenFree();
void worldGuaranteeSkyLiquids(World* w, long seed);

void chunkGenerateTerrain(World* w, int cx, int cz);
bool chunkPostProcessPhase(World* w, int cx, int cz, int phase);
void worldPlaceMushrooms(World* w);
void worldPlaceFlowers(World* w);

// Deterministic surface height estimate at any world (wx, wz) matching McpeGen.
int worldGenSampleHeight(int wx, int wz);

void worldGenerateMCPE(World* w, long seed, int genMask);
void worldGenerateWindow(World* w);

#endif
