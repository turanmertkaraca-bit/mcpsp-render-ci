#ifndef CAVES_H__
#define CAVES_H__

struct World;
void caveFeature(World* w, long worldSeed, int chunkX, int chunkZ);
void ravineFeature(World* w, long worldSeed, int chunkX, int chunkZ);
void caveFeatureRaw(unsigned char* raw, long worldSeed, int chunkX, int chunkZ);
void ravineFeatureRaw(unsigned char* raw, long worldSeed, int chunkX, int chunkZ);

#endif
