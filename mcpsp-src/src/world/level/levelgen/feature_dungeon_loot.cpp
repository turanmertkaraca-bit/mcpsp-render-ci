#include "world/level/levelgen/structures.h"
#include "world/level/world.h"
#include "world/level/level.h"
#include "world/level/chunk/chunk.h"
#include "world/item/item_instance.h"
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/inventory/filling_container.h"
#include "world/level/levelgen/Random.h"

// ---------------------------------------------------------------------------
// Chest loot: the one place in the loot path that talks to Level.
//
// WHY THE FILL IS DEFERRED, AND WHERE. The decoration phase has no Level, so it
// cannot create or fill a TileEntity. But it CAN put the chest block down, and
// BLOCK_CHEST is an entity tile, so worldSetBlockAndData() -> Tile::onPlace ->
// g_level.setTileEntity() has already created the real ChestTileEntity by the
// time the structure block pass returns. The only thing missing is the contents.
// So the block pass writes the chest blocks and records "table N at (x,y,z)"
// plus a roll seed; genFeaturesDecorateStructures() then calls the fill below as
// a second step, once every block is down -- still inside the decoration phase,
// but at a point where the chunk is resident and Level can hand out its tile
// entities. The tables and the roll itself live in structures.cpp, which stays
// free of World/Level so the host test can link it.
//
// IDEMPOTENCE. The guard is "the real FillingContainer is still empty". That
// distinguishes a fresh chest from a looted one without a marker field: a player
// who empties a chest does not get a refill, because the chest still carries a
// TileEntity whose (empty) contents were saved and reloaded. Re-running the pass
// on a chest that already has loot is a no-op.
// ---------------------------------------------------------------------------

int structuresLootApply(World* w, const StructureSink& s) {
    if (!w || !s.lootN) return 0;
    // Level owns the tile entities and Level::getTile() reads through its own
    // world pointer, so refuse rather than fill chests in a different world.
    // There is exactly one world in this port; the check is here so a future
    // second World cannot get its chests filled in the wrong chunk store.
    if (g_level.w != w) return 0;
    if (!worldChunkReady(w, s.chunkX, s.chunkZ)) return 0;

    int filled = 0;
    for (int i = 0; i < (int)s.lootN; i++) {
        const StructureLootPos& p = s.loot[i];

        // A chest that something else has since replaced gets no loot: the
        // recorded position is a hint, the block in the world is the truth.
        if (worldBlock(w, p.x, p.y, p.z) != BLOCK_CHEST) continue;

        TileEntity* te = g_level.getTileEntity(p.x, p.y, p.z);
        if (!te || te->type != TE_CHEST) continue;
        ChestTileEntity* chest = (ChestTileEntity*)te;

        bool empty = true;
        for (int slot = 0; slot < ChestTileEntity::CONTAINER_SIZE; slot++) {
            ItemInstance* it = chest->container.getItem(slot);
            if (it && !it->isNull()) { empty = false; break; }
        }
        if (!empty) continue;

        short ids[STRUCT_LOOT_MAX_STACKS];
        unsigned char counts[STRUCT_LOOT_MAX_STACKS];
        int n = structureLootRoll(p.seed, p.table, ids, counts, STRUCT_LOOT_MAX_STACKS);
        if (n <= 0) continue;

        // Scatter rolled stacks into random distinct slots across all 27
        // chest slots (Java 1.7.10 WeightedRandomChestContent behavior).
        int slots[ChestTileEntity::CONTAINER_SIZE];
        for (int sIdx = 0; sIdx < ChestTileEntity::CONTAINER_SIZE; sIdx++) slots[sIdx] = sIdx;
        Random rng((long)(p.seed ^ 0x51A7F00Du));
        for (int sIdx = ChestTileEntity::CONTAINER_SIZE - 1; sIdx > 0; sIdx--) {
            int j = rng.nextInt(sIdx + 1);
            int tmp = slots[sIdx];
            slots[sIdx] = slots[j];
            slots[j] = tmp;
        }
        FillingContainer& c = chest->container;
        for (int k = 0; k < n && k < ChestTileEntity::CONTAINER_SIZE; k++) {
            ItemInstance stack;
            stack.id    = ids[k];
            stack.count = (short)counts[k];
            stack.data  = 0;
            c.setItem(slots[k], &stack);
        }
        filled++;
    }
    return filled;
}

