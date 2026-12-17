// Host-side stand-ins for the engine symbols that the real tile-entity classes
// reference but that need World/Level/PSP to build. Everything the round-trip
// test actually exercises is the genuine project code -- TileEntity::save/load,
// Chest/Furnace/Sign save/load, ListTag/CompoundTag, NbtIo, and the whole of
// tile_entity_storage.cpp -- not a reimplementation.
#include "world/level/tile/entity/tile_entity.h"
#include "world/level/tile/entity/sign_tile_entity.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/level/level.h"
#include "world/item/item.h"
#include "world/level/tile/material.h"
#include "world/level/tile/tile_gui_hooks.h"

// g_level is a real Level object (the TEs do `level->getData()`,
// `level->playSound()`); only the World-touching bodies are stubbed.
static World g_hostWorld;
Level g_level(&g_hostWorld);

int  Level::getTile(int, int, int) const { return 0; }
int  Level::getData(int, int, int) const { return 0; }
void Level::playSound(float, float, float, const char*, float, float) const {}

void guiOpenChest(ChestTileEntity*) {}
void guiOpenFurnace(FurnaceTileEntity*) {}
void guiOpenSignEditor(SignTileEntity*) {}
void guiOpenEnchant(int, int, int) {}
bool chestGuiSuppressed() { return true; }

// Tables FurnaceTileEntity::getBurnDuration() indexes into.
Item* Item::items[4096];
Tile*  Tile::tiles[256];
bool   Tile::isEntityTile[256];

// --- more engine symbols reachable from the TE classes ----------------------
// These are never called by the test; they only have to satisfy the linker
// because the real .cpp files mention them.
#include "world/item/crafting/recipe.h"
#include "world/entity/entity.h"
#include "world/level/tile/entity/tile_entity_factory.h"

Level::Level(World* world) : w(world), player(0), isClientSide(false),
                             spawnX(0), spawnY(64), spawnZ(0), caveMood(0.0f) {}
TileEntity* Level::getTileEntity(int, int, int) { return 0; }
float Entity::distanceToSqr(float, float, float) { return 1e9f; }
void furnaceSetLitBlock(Level*, int, int, int, bool) {}
bool Recipe::isAnyAuxValue(int) { return false; }

// The project's tile_entity_factory.cpp also mentions ReactorTileEntity, whose
// .cpp drags in the entity/mob/HUD world. The reactor is not part of this
// round-trip test, so the host build uses this factory (identical for
// Chest/Furnace/Sign) in place of the real one. Called out in the report.
namespace TileEntityFactory {
TileEntity* createTileEntity(int type) {
    switch (type) {
        case TE_SIGN:    return new SignTileEntity();
        case TE_CHEST:   return new ChestTileEntity();
        case TE_FURNACE: return new FurnaceTileEntity();
    }
    return 0;
}
TileEntity* loadTileEntity(CompoundTag*, Level*) { return 0; }
}
