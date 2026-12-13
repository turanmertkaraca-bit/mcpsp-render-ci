#include "world/item/item.h"
#include "world/item/crafting/recipe.h"
#include "world/level/chunk/chunk.h"

void ItemPack::add(int id, int count) {
    Map::iterator it = items.find(id);
    if (it == items.end()) items.insert(std::make_pair(id, count));
    else                   it->second += count;
}

int ItemPack::getCount(int id) const {
    Map::const_iterator it = items.find(id);
    if (it == items.end()) return 0;
    return it->second;
}

static inline bool isAnyAuxKey(int key) { return ((key + 256) & 511) == 255; }

int ItemPack::getMaxMultipliesOf(const ItemPack& v) const {
    if (v.items.empty()) return 0;
    int minCount = 99;
    Map::const_iterator it = v.items.begin();
    while (it != v.items.end()) {
        if (it->first <= 0) { ++it; continue; }
        int have;
        if (isAnyAuxKey(it->first)) {
            const int id = (it->first + 256) / 512;
            have = getCount(it->first);
            for (int aux = 0; aux < 16; aux++) have += getCount(id * 512 + aux);
        } else {
            Map::const_iterator jt = items.find(it->first);
            if (jt == items.end()) return 0;
            have = jt->second;
        }
        if (have == 0)         return 0;
        if (it->second == 0)   return 0;
        int count = have / it->second;
        if (count == 0) return 0;
        if (count < minCount) minCount = count;
        ++it;
    }
    return minCount;
}

std::vector<ItemInstance> ItemPack::getItemInstances() const {
    std::vector<ItemInstance> out;
    Map::const_iterator it = items.begin();
    while (it != items.end()) {
        ItemInstance item = getItemInstanceForId(it->first);
        item.count = (short)it->second;
        out.push_back(item);
        ++it;
    }
    return out;
}

int ItemPack::getIdForItemInstance(const ItemInstance* ii) {
    if (Recipe::isAnyAuxValue(ii)) return ii->id * 512 - 1;
    Item* it = Item::items[ii->id];
    if (it && it->isTool()) return ii->id * 512 - 1;
    return ii->id * 512 + ii->data;
}

ItemInstance ItemPack::getItemInstanceForId(int id) {
    id += 256;
    return ItemInstance((short)(id / 512), 1, (short)((id & 511) - 256));
}

bool Recipe::isAnyAuxValue(int id) {
    bool isTile = id < 256;
    if (!isTile) return false;
    if (id == BLOCK_WOOL || id == BLOCK_CARPET || id == BLOCK_SLAB || id == BLOCK_SANDSTONE ||
        id == BLOCK_COBBLE_WALL ||
        id == BLOCK_QUARTZ_BLOCK ||
        id == BLOCK_LOG || id == BLOCK_PLANKS)
        return false;
    return true;
}

bool Recipe::ingredientMatches(const ItemInstance& slot, const ItemInstance& req) {
    if (req.isNull()) return slot.isNull();
    if (slot.isNull()) return false;
    if (slot.id != req.id) return false;
    if (req.data == ANY_AUX_VALUE || isAnyAuxValue(req.id)) return true;
    Item* it = Item::items[req.id];
    if (it && it->isTool()) return true;
    return slot.data == req.data;
}

bool ShapedRecipe::matchesAt(const ItemInstance* grid, int gridW, int ox, int oy, bool mirror) const {
    for (int y = 0; y < gridW; y++) {
        for (int x = 0; x < gridW; x++) {
            int rx = x - ox;
            int ry = y - oy;
            ItemInstance expected;
            if (rx >= 0 && ry >= 0 && rx < width && ry < height) {
                int sx = mirror ? (width - 1 - rx) : rx;
                expected = recipeItems[sx + ry * width];
            }
            if (!Recipe::ingredientMatches(grid[x + y * gridW], expected))
                return false;
        }
    }
    return true;
}

bool ShapedRecipe::matchesGrid(const ItemInstance* grid, int gridW) const {
    if (width > gridW || height > gridW) return false;
    for (int ox = 0; ox <= gridW - width; ox++) {
        for (int oy = 0; oy <= gridW - height; oy++) {
            if (matchesAt(grid, gridW, ox, oy, false)) return true;
            if (matchesAt(grid, gridW, ox, oy, true))  return true;
        }
    }
    return false;
}

bool ShapedRecipe::fillTemplateGrid(ItemInstance* out, int gridW) const {
    if (width > gridW || height > gridW) return false;
    for (int i = 0; i < gridW * gridW; i++) out[i].setNull();
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            out[x + y * gridW] = recipeItems[x + y * width];
    return true;
}

bool ShapelessRecipe::matchesGrid(const ItemInstance* grid, int gridW) const {
    bool used[9] = { false };
    int reqCount = 0;
    for (unsigned int i = 0; i < ingredients.size(); i++)
        if (!ingredients[i].isNull()) reqCount++;

    int presentCount = 0;
    for (int i = 0; i < gridW * gridW; i++)
        if (!grid[i].isNull()) presentCount++;
    if (presentCount != reqCount) return false;

    for (unsigned int r = 0; r < ingredients.size(); r++) {
        if (ingredients[r].isNull()) continue;
        bool matched = false;
        for (int i = 0; i < gridW * gridW; i++) {
            if (used[i] || grid[i].isNull()) continue;
            if (Recipe::ingredientMatches(grid[i], ingredients[r])) {
                used[i] = true;
                matched = true;
                break;
            }
        }
        if (!matched) return false;
    }
    return true;
}

bool ShapelessRecipe::fillTemplateGrid(ItemInstance* out, int gridW) const {
    if ((int)ingredients.size() > gridW * gridW) return false;
    for (int i = 0; i < gridW * gridW; i++) out[i].setNull();
    int idx = 0;
    for (unsigned int i = 0; i < ingredients.size(); i++)
        if (!ingredients[i].isNull() && idx < gridW * gridW)
            out[idx++] = ingredients[i];
    return true;
}
