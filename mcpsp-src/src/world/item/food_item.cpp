
#include "world/item/food_item.h"
#include "world/entity/player.h"
#include "world/level/level.h"
#include "client/gamemode/gamemode.h"
#include <stdlib.h>

extern Level g_level;

// 1.7.10 ItemFood.onItemRightClick():  if (player.canEat(this.alwaysEdible))
//                                          player.setItemInUse(...)
//
// Note there is NO "health < maxHealth" test in 1.7.10 -- that was the bug in
// this port, which made eating impossible at full health even when starving.
// canEat() gates on foodLevel < 20 (or alwaysEdible) plus not-creative.
void FoodItem::use(ItemInstance* item, Player* player, World*) {
    (void)item;
    if (!player) return;
    if (g_gameMode && g_gameMode->isCreative()) return;
    if (!player->canEat(alwaysEdible)) return;
    player->startUsingItem(*item, getMaxUseDuration());
}

// 1.7.10 ItemFood.onItemUseFinish():
//   --stack.stackSize;
//   player.getFoodStats().addStats(this, stack);
//   world.playSoundAtEntity(player, "random.burp", 0.5F, rand*0.1F + 0.9F);
//
// Raw chicken's 30% Hunger I proc is skipped: this port has no potion/effect
// system at all (no PotionEffect class, no active-effect list on Mob), so
// there is nothing to apply it to. Flagged in the report rather than faked.
void FoodItem::useTimeDepleted(ItemInstance* item, Player* player) {
    if (!player) return;
    --item->count;
    player->getFoodStats().addStats(nutrition, saturationModifier);
    g_level.playSound(player, "random.burp", 0.5f, (rand() / (float)RAND_MAX) * 0.1f + 0.9f);
}

void BowlFoodItem::useTimeDepleted(ItemInstance* item, Player* player) {
    FoodItem::useTimeDepleted(item, player);
    // 1.7.10 ItemSoup.onItemUseFinish() returns a bowl stack.
    *item = ItemInstance(ITEM_BOWL, 1, 0);
}
