#include "world/item/item_instance.h"
#include "world/item/item.h"
#include "world/item/bucket_item.h"
#include "world/level/tile/tile.h"
#include "world/item/enchant.h"
#include <stdlib.h>

Item* ItemInstance::getItem() const {
    if (id >= 0 && id < 4096) return Item::items[id];
    return nullptr;
}

bool ItemInstance::useOn(Player* player, World* world, int x, int y, int z, int face,
                         float clickX, float clickY, float clickZ) {
    Item* it = getItem();
    return it && it->useOn(this, player, world, x, y, z, face, clickX, clickY, clickZ);
}

int ItemInstance::getMaxStackSize() const {
    Item* it = getItem();
    return it ? it->getMaxStackSize(this) : 64;
}

void ItemInstance::hurt(int amount) {
    Item* it = getItem();
    if (!it || it->maxDamage <= 0) return;
    int unb = enchGetLevel(ench, ENCH_UNBREAKING);
    if (unb > 0 && amount > 0) {
        int actual = 0;
        for (int i = 0; i < amount; i++) {
            if ((rand() % (unb + 1)) == 0) actual++;
        }
        amount = actual;
        if (amount <= 0) return;
    }
    data += amount;
    if (data > it->maxDamage) { count--; data = 0; ench = 0; }
}

ItemInstance ItemInstance::remove(int n) {
    if (n > count) n = count;
    ItemInstance out(id, (short)n, data, ench);
    count -= n;
    if (count <= 0) setNull();
    return out;
}

void ItemInstance::useAsFuel() {

    if (count == 1 && id == ITEM_BUCKET && data == BLOCK_LAVA) {
        *this = ItemInstance(ITEM_BUCKET, 1, BUCKET_EMPTY);
        return;
    }
    if (--count <= 0) setNull();
}
