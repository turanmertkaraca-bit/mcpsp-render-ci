#include "world/level/levelgen/gen_features.h"
#include "world/level/levelgen/structures.h"
#include "world/level/world.h"
#include "world/level/level.h"
#include "world/level/chunk/chunk.h"
#include "world/entity/entity_types.h"
#include "world/entity/animal/villager.h"

const GenFeatureDef kGenFeatures[GEN_FEATURE_COUNT] = {
    { "Generate Caves", true },
    { "Extra Vegetation", true },
    { "Villages", true },
    { "Desert Temples", true },
    { "Dungeons", true },
};

int genFeaturesDefaultMask() {
    int mask = 0;
    for (int i = 0; i < GEN_FEATURE_COUNT; i++)
        if (kGenFeatures[i].defaultOn) mask |= 1 << i;
    return mask;
}

bool genFeatureEnabled(int mask, int feature) {
    return (mask & (1 << feature)) != 0;
}

int genFeatureToggled(int mask, int feature) {
    return mask ^ (1 << feature);
}

int structuresVillagersApply(World* w, const StructureSink& s) {
    if (!w || !s.villagerN) return 0;
    if (g_level.w != w) return 0;
    if (!worldChunkReady(w, s.chunkX, s.chunkZ)) return 0;

    int spawned = 0;
    for (int i = 0; i < (int)s.villagerN; i++) {
        if ((int)g_level.entities.size() >= 220) break;
        if (Entity::freeSlots() <= 24) break;
        const StructureVillagerPos& p = s.villagers[i];
        int sy = p.y;
        if (worldBlock(w, p.x, sy, p.z) != BLOCK_AIR ||
            worldBlock(w, p.x, sy + 1, p.z) != BLOCK_AIR) {
            if (sy + 2 < CHUNK_SY &&
                worldBlock(w, p.x, sy + 1, p.z) == BLOCK_AIR &&
                worldBlock(w, p.x, sy + 2, p.z) == BLOCK_AIR) {
                sy += 1;
            } else {
                continue;
            }
        }
        bool nearby = false;
        const float px = p.x + 0.5f, py = (float)sy, pz = p.z + 0.5f;
        for (size_t ei = 0; ei < g_level.entities.size(); ei++) {
            Entity* e = g_level.entities[ei];
            if (!e || e->removed || e->getEntityTypeId() != EntityTypes::IdVillager) continue;
            float dx = e->x - px, dy = e->y - py, dz = e->z - pz;
            if (dx * dx + dy * dy + dz * dz < 36.0f) { nearby = true; break; }
        }
        if (nearby) continue;

        Villager* v = new Villager(&g_level);
        if (!v) break;
        v->setProfession(p.profession);
        v->moveTo(px, py, pz, (float)((i * 97) % 360), 0.0f);
        g_level.addEntity(v);
        spawned++;
    }
    return spawned;
}

void genFeaturesDecorateStructures(World* w, long worldSeed, int genMask,
                                   int chunkX, int chunkZ) {
    unsigned int types = 0;
    if (genFeatureEnabled(genMask, GEN_FEATURE_VILLAGES)) types |= STRUCT_TYPE_VILLAGE;
    if (genFeatureEnabled(genMask, GEN_FEATURE_TEMPLES))  types |= STRUCT_TYPE_TEMPLE;
    if (genFeatureEnabled(genMask, GEN_FEATURE_DUNGEONS)) types |= STRUCT_TYPE_DUNGEON;
    if (!types) return;
    StructureSink sink;
    if (!structuresGenerateChunk(w, worldSeed, chunkX, chunkZ, types, &sink)) return;
    if (sink.lootN) g_structureChests += (unsigned int)structuresLootApply(w, sink);
    if (sink.villagerN) structuresVillagersApply(w, sink);
}
