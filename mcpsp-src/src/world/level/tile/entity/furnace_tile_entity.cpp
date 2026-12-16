
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/level/level.h"
#include "world/level/chunk/chunk.h"
#include "world/level/tile/material.h"
#include "world/item/item.h"
#include "nbt/compound_tag.h"
#include "nbt/list_tag.h"

FurnaceTileEntity::FurnaceTileEntity()
    : super(TE_FURNACE), Container(ContainerType::FURNACE),
      keepOnRemove(false), litTime(0), litDuration(0), tickCount(0) {
    rendererId = TR_NO_RENDER;
}

ItemInstance* FurnaceTileEntity::getItem(int slot) {
    if (slot < 0 || slot >= NUM_ITEMS) return 0;
    return &items[slot];
}

void FurnaceTileEntity::setItem(int slot, ItemInstance* item) {
    if (!item || slot < 0 || slot >= NUM_ITEMS) return;
    items[slot] = *item;
    if (items[slot].count > getMaxStackSize()) items[slot].count = (short)getMaxStackSize();
    teDirty = true;
}

ItemInstance FurnaceTileEntity::removeItem(int slot, int count) {
    if (slot < 0 || slot >= NUM_ITEMS) return ItemInstance();
    if (items[slot].isNull()) return ItemInstance();
    teDirty = true;
    if (items[slot].count <= count) {
        ItemInstance item = items[slot];
        items[slot].setNull();
        return item;
    }
    ItemInstance i = items[slot].remove(count);
    if (items[slot].count == 0) items[slot].setNull();
    return i;
}

// Wooden tools that 1.7.10 burns for 200 ticks (ToolMaterial WOOD).
static bool isWoodenTool(short id) {
    return id == ITEM_SHOVEL_WOOD  || id == ITEM_PICKAXE_WOOD ||
           id == ITEM_HATCHET_WOOD || id == ITEM_SWORD_WOOD   ||
           id == ITEM_HOE_WOOD;
}

// Java Edition 1.7.10 TileEntityFurnace.getItemBurnTime(ItemStack), same
// evaluation order.  Provenance: obfuscated class "apg" in a real 1.7.10
// client.jar.  That method contains exactly three `instanceof` tests
// (ItemTool / ItemSword / ItemHoe, all for material "WOOD"); notably there is
// no bow test, so a bow is NOT fuel despite what some wikis claim.
int FurnaceTileEntity::getBurnDuration(const ItemInstance& fuel) {
    if (fuel.isNull()) return 0;
    const short id = fuel.id;

    if (id > 0 && id < 256) {
        const unsigned char b = (unsigned char)id;
        if (b != BLOCK_AIR) {

            // 1.7.10 tests Blocks.woodenSlab only, so a *double* wooden slab
            // falls through to the wood-material test below and burns 300.
            if (b == BLOCK_WOOD_SLAB)                 return 150;
            if (&materialOf(b) == &Material::wood)    return 300;
            if (b == BLOCK_COAL_BLOCK)                return 16000;
        }
    }

    // 1.7.10 also checks IShearable/ItemHoe/ItemAxe/ItemPickaxe/ItemSpade
    // getMaterialName() == "WOOD"; those are exactly the wooden tools.
    if (isWoodenTool(id)) return 200;

    if (id == ITEM_STICK)  return 100;
    if (id == ITEM_COAL)   return 1600;   // coal and charcoal (data 0/1)
    if (id == ITEM_BUCKET && fuel.data == BLOCK_LAVA) return 20000;
    if (id == BLOCK_SAPLING) return 100;
    // 1.7.10: blaze rod -> 2400. This port has no blaze rod item yet.

    return 0;
}

bool FurnaceTileEntity::isFuel(const ItemInstance& item) {
    return getBurnDuration(item) > 0;
}

bool FurnaceTileEntity::isFurnaceItem(const ItemInstance& item) {
    return !item.isNull() && !furnaceResult(item.id).isNull();
}

bool FurnaceTileEntity::isSlotEmpty(int slot) const {
    return items[slot].isNull();
}

// Java Edition 1.7.10 FurnaceRecipes, ingredient -> result.
//
// Provenance: read out of a real 1.7.10 client.jar (obfuscated class "afa" =
// FurnaceRecipes, method <init>, 21 registrations).  Every entry below was
// confirmed against that bytecode, not from memory.  Ingredients that 1.7.10
// registers but whose OUTPUT TYPE does not exist in this port's id space are
// noted in place, rather than being given a wrong output.
ItemInstance FurnaceTileEntity::furnaceResult(short ingredientId) {
    switch (ingredientId) {
        // --- ores ---
        case BLOCK_ORE_IRON:      return ItemInstance(ITEM_IRON_INGOT, 1, 0);
        case BLOCK_ORE_GOLD:      return ItemInstance(ITEM_GOLD_INGOT, 1, 0);

        // 1.7.10 DOES smelt diamond ore -> diamond (FurnaceRecipes registration
        // #3). The ore blocks are also normal mineable drops, so both paths
        // exist; smelting is simply the wasteful one. Kept for parity.
        case BLOCK_ORE_DIAMOND:   return ItemInstance(ITEM_DIAMOND, 1, 0);

        // quartz ore -> nether quartz; this port has no quartz ore block.

        // --- blocks ---
        case BLOCK_SAND:          return ItemInstance(BLOCK_GLASS, 1, 0);
        case BLOCK_COBBLESTONE:   return ItemInstance(BLOCK_STONE, 1, 0);
        // clay block -> hardened clay; this port has no hardened clay block.

        // --- items ---
        case ITEM_CLAY:           return ItemInstance(ITEM_BRICK, 1, 0);

        // --- food ---
        case ITEM_PORKCHOP_RAW:   return ItemInstance(ITEM_PORKCHOP_COOKED, 1, 0);
        case ITEM_BEEF_RAW:       return ItemInstance(ITEM_BEEF_COOKED, 1, 0);
        case ITEM_CHICKEN_RAW:    return ItemInstance(ITEM_CHICKEN_COOKED, 1, 0);
        case ITEM_POTATO:         return ItemInstance(ITEM_POTATO_BAKED, 1, 0);
        // raw fish -> cooked fish; this port has no fish item.

        // --- dyes (cactus + lapis ore both yield ITEM_BONEMEAL-dye in this
        //     port; 1.7.10 yields Item.dyePowder) ---
        case BLOCK_CACTUS:        return ItemInstance(ITEM_BONEMEAL, 1, 2);  // cactus green
        case BLOCK_ORE_LAPIS:     return ItemInstance(ITEM_BONEMEAL, 1, 4);  // lapis lazuli

        // --- misc ---
        case BLOCK_LOG:           return ItemInstance(ITEM_COAL, 1, 1);      // charcoal
        case BLOCK_NETHERRACK:    return ItemInstance(ITEM_NETHER_BRICK, 1, 0);

        // --- ore blocks 1.7.10 also allows smelting ---
        case BLOCK_ORE_COAL:      return ItemInstance(ITEM_COAL, 1, 0);
        case BLOCK_ORE_REDSTONE:
        case BLOCK_ORE_REDSTONE_LIT:
                                  return ItemInstance(ITEM_REDSTONE, 1, 0);

        // Deliberately absent:
        //   BLOCK_MUSHROOM_RED -> nothing.  1.7.10 FurnaceRecipes contains no
        //   mushroom entry at all (verified: zero mushroom references in
        //   class afa), so red mushrooms must not be smeltable.
        //   BLOCK_CLAY (block) -> hardened clay exists in 1.7.10 but this port
        //   has no hardened-clay block, so there is nothing correct to return.
        default:                  return ItemInstance();
    }
}

bool FurnaceTileEntity::canBurn() const {
    if (items[SLOT_INGREDIENT].isNull()) return false;
    ItemInstance result = furnaceResult(items[SLOT_INGREDIENT].id);
    if (result.isNull()) return false;
    const ItemInstance& out = items[SLOT_RESULT];
    if (out.isNull()) return true;
    if (out.id != result.id || out.data != result.data) return false;
    return out.count + result.count <= out.getMaxStackSize();
}

void FurnaceTileEntity::burn() {
    if (!canBurn()) return;
    ItemInstance result = furnaceResult(items[SLOT_INGREDIENT].id);
    if (items[SLOT_RESULT].isNull()) items[SLOT_RESULT] = result;
    else                             items[SLOT_RESULT].count += result.count;
    if (--items[SLOT_INGREDIENT].count <= 0) items[SLOT_INGREDIENT].setNull();
    teDirty = true;
}

void FurnaceTileEntity::tick() {
    bool wasLit = litTime > 0;
    if (litTime > 0) --litTime;

    if (litTime == 0 && canBurn()) {
        litDuration = litTime = getBurnDuration(items[SLOT_FUEL]);
        if (litTime > 0) {

            items[SLOT_FUEL].useAsFuel();
        }
    }
    if (isLit() && canBurn()) {
        if (++tickCount >= BURN_INTERVAL) { tickCount = 0; burn(); }
    } else {
        tickCount = 0;
    }
    if (wasLit != (litTime > 0))
        furnaceSetLitBlock(level, x, y, z, litTime > 0);
}

bool FurnaceTileEntity::shouldSave() {
    if (litTime > 0) return true;
    for (int i = 0; i < NUM_ITEMS; ++i)
        if (!items[i].isNull()) return true;
    return false;
}

bool FurnaceTileEntity::save(CompoundTag* tag) {
    if (!super::save(tag)) return false;
    ListTag* list = new ListTag("Items");
    for (int i = 0; i < NUM_ITEMS; i++) {
        if (items[i].isNull()) continue;
        CompoundTag* c = new CompoundTag();
        c->putByte("Slot", (char)i);
        c->putShort("id", items[i].id);
        c->putByte("Count", (char)items[i].count);
        c->putShort("Damage", items[i].data);
        list->add(c);
    }
    tag->put("Items", list);
    tag->putShort("BurnTime", (short)litTime);
    tag->putShort("CookTime", (short)tickCount);
    return true;
}

void FurnaceTileEntity::load(CompoundTag* tag) {
    super::load(tag);
    for (int i = 0; i < NUM_ITEMS; i++) items[i].setNull();
    ListTag* list = tag->getList("Items");
    for (int i = 0; i < list->size(); i++) {
        CompoundTag* c = (CompoundTag*)list->get(i);
        if (!c) continue;
        int slot = (unsigned char)c->getByte("Slot");
        if (slot < 0 || slot >= NUM_ITEMS) continue;
        items[slot] = ItemInstance(c->getShort("id"),
                                   (short)(unsigned char)c->getByte("Count"),
                                   c->getShort("Damage"));
    }
    litTime = tag->getShort("BurnTime");
    tickCount = tag->getShort("CookTime");
    litDuration = getBurnDuration(items[SLOT_FUEL]);
}
