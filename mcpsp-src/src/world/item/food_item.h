#ifndef MCPSP_WORLD_ITEM_FOOD_ITEM_H
#define MCPSP_WORLD_ITEM_FOOD_ITEM_H

#include "world/item/item.h"

// 1.7.10 net.minecraft.item.ItemFood.
//
// `nutrition` is the 1.7.10 healAmount (hunger points restored) and
// `saturationModifier` is the literal second constructor argument. The actual
// saturation added is nutrition * saturationModifier * 2 (FoodStats.addStats),
// which is why cooked porkchop (8 / 0.8) yields 12.8 saturation, not 6.4.
class FoodItem : public Item {
public:

    static const int EAT_TICKS = 32;

    FoodItem(short id, int nutrition, float saturationModifier, bool isMeat, int icon)
        : Item(id), nutrition(nutrition), saturationModifier(saturationModifier),
          icon(icon), meat(isMeat), alwaysEdible(false) {}
    virtual bool isFood() const { return true; }
    virtual int  getIcon(short data) const { return icon; }

    virtual void use(ItemInstance* item, Player* player, World* world);
    virtual int  getMaxUseDuration() const { return EAT_TICKS; }
    virtual void useTimeDepleted(ItemInstance* item, Player* player);
    virtual int  getUseAnimation() const { return 1; }

    int   getNutrition() const          { return nutrition; }
    float getSaturationModifier() const { return saturationModifier; }
    bool  isMeat() const                { return meat; }

    // 1.7.10 ItemFood.setAlwaysEdible(): golden apples and chorus fruit can be
    // eaten at full hunger. Kept so the flag exists even though only the
    // golden apple in this port's item set uses it.
    FoodItem* setAlwaysEdible() { alwaysEdible = true; return this; }
    bool isAlwaysEdible() const { return alwaysEdible; }

protected:
    int   nutrition;
    float saturationModifier;
    int   icon;
    bool  meat;
    bool  alwaysEdible;
};

class BowlFoodItem : public FoodItem {
public:
    BowlFoodItem(short id, int nutrition, float saturationModifier, int icon)
        : FoodItem(id, nutrition, saturationModifier, false, icon) {
        maxStackSize = 1;
    }
    virtual void useTimeDepleted(ItemInstance* item, Player* player);
};

class SeedFoodItem : public FoodItem {
public:
    short plantTile;

    SeedFoodItem(short id, int nutrition, float saturationModifier, short plantTile, int icon)
        : FoodItem(id, nutrition, saturationModifier, false, icon), plantTile(plantTile) {}
    virtual bool useOn(ItemInstance* item, Player* player, World* world, int x, int y, int z, int face, float, float, float);

    virtual bool placesTile() const { return true; }
    virtual short plantedTileId() const { return plantTile; }
};

#endif
