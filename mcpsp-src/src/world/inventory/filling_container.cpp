#include "world/inventory/filling_container.h"
#include "world/inventory/inventory.h"
#include "world/item/item.h"
#include "world/item/crafting/recipe.h"

FillingContainer::FillingContainer(int numTotalSlots, int numLinkedSlots, int containerType, bool isCreative)
    : Container(containerType),
      numTotalSlots(numTotalSlots),
      numLinkedSlots(numLinkedSlots),
      _isCreative(isCreative) {
    items.assign(numTotalSlots, nullptr);
    linkedSlots = new LinkedSlot[numLinkedSlots];
}

FillingContainer::~FillingContainer() {
    clearInventory();
    delete[] linkedSlots;
}

ItemInstance* FillingContainer::getItem(int slot) {
    if (slot < 0 || slot >= (int)items.size()) return nullptr;
    return items[slot];
}

void FillingContainer::setItem(int slot, ItemInstance* item) {
    if (slot < 0 || slot >= (int)items.size()) return;
    delete items[slot];
    items[slot] = item ? new ItemInstance(*item) : 0;
}

ItemInstance FillingContainer::removeItem(int slot, int count) {
    ItemInstance* it = getItem(slot);
    if (!it) return ItemInstance();
    ItemInstance out = it->remove(count);
    if (it->isNull()) clearSlot(slot);
    return out;
}

void FillingContainer::clearSlot(int slot) {
    if (slot < 0) return;
    const bool fixedHotbar =
        (this->containerType == ContainerType::INVENTORY && numLinkedSlots == Inventory::HOTBAR);

    if (slot < numLinkedSlots) {
        int invSlot = linkedSlots[slot].inventorySlot;
        if (invSlot >= 0 && invSlot < (int)items.size()) {
            delete items[invSlot];
            items[invSlot] = nullptr;
        }
        if (fixedHotbar) return;
        linkedSlots[slot].inventorySlot = -1;
    } else {
        if (slot >= (int)items.size()) return;
        delete items[slot];
        items[slot] = nullptr;
    }
    if (fixedHotbar) return;
    compressLinkedSlotList(slot);
}

bool FillingContainer::linkEmptySlot(int inventorySlot) {

    // The survival inventory's pins are a FIXED identity mapping onto the bottom
    // row of the grid (see Inventory::HOTBAR_FIRST). Re-pointing a pin at an
    // arbitrary grid slot -- which is what this used to do on every pickup --
    // made the hotbar render a cell the main grid already draws, so one stack
    // appeared twice and could be copied through both views.
    if (_isCreative) return false;
    if (this->containerType == ContainerType::INVENTORY && numLinkedSlots == 9)
        return true;
    for (int i = 0; i < numLinkedSlots; ++i)
        if (linkedSlots[i].inventorySlot == inventorySlot) return true;
    for (int i = 0; i < numLinkedSlots; ++i)
        if (!getLinked(i)) { linkedSlots[i].inventorySlot = inventorySlot; return true; }
    return false;
}

void FillingContainer::compressLinkedSlotList(int slot) {
    if (_isCreative) return;
    if (this->containerType == ContainerType::INVENTORY && numLinkedSlots == Inventory::HOTBAR) return;
    int i = slot - 1, j = 0;
    while (++i < numLinkedSlots) {
        linkedSlots[i - j] = linkedSlots[i];
        if (!getLinked(i)) ++j;
    }
    for (int k = i - j; k < i; ++k)
        linkedSlots[k].inventorySlot = -1;
}

void FillingContainer::clearInventory() {
    for (int i = 0; i < (int)items.size(); i++) {
        delete items[i];
        items[i] = nullptr;
    }
}

int FillingContainer::getFreeSlot() const {
    // 1.7.10 fills the hotbar row before the main grid, so a picked-up item
    // lands somewhere the player can see and use immediately.
    if (this->containerType == ContainerType::INVENTORY && numLinkedSlots == 9) {
        const int hotFirst = numLinkedSlots + Inventory::HOTBAR_FIRST;
        const int hotEnd   = hotFirst + Inventory::HOTBAR;
        for (int i = hotFirst; i < hotEnd && i < (int)items.size(); i++)
            if (!items[i] || items[i]->isNull()) return i;
        for (int i = numLinkedSlots; i < hotFirst && i < (int)items.size(); i++)
            if (!items[i] || items[i]->isNull()) return i;
        for (int i = hotEnd; i < (int)items.size(); i++)
            if (!items[i] || items[i]->isNull()) return i;
        return -1;
    }
    for (int i = numLinkedSlots; i < (int)items.size(); i++)
        if (!items[i] || items[i]->isNull()) return i;
    return -1;
}

void FillingContainer::reconfigure(int newTotalSlots, bool creative) {
    clearInventory();
    items.assign(newTotalSlots, nullptr);
    numTotalSlots = newTotalSlots;
    _isCreative   = creative;
    for (int i = 0; i < numLinkedSlots; i++) linkedSlots[i].inventorySlot = -1;
}

int FillingContainer::addItem(ItemInstance& item) {
    int slot = getFreeSlot();
    if (slot < 0) return -1;
    setItem(slot, &item);
    return slot;
}

int FillingContainer::addResource(ItemInstance* item) {
    int max = item->getMaxStackSize();
    if (max < 1) max = 1;
    for (int i = numLinkedSlots; i < (int)items.size() && item->count > 0; i++) {
        ItemInstance* pile = items[i];
        if (pile && pile->matches(item) && pile->count < max) {
            int space = max - pile->count;
            int moved = item->count < space ? item->count : space;
            pile->count += moved;
            item->count -= moved;
            linkEmptySlot(i);
        }
    }
    return item->count;
}

bool FillingContainer::add(ItemInstance& item) {
    if (item.isNull()) return true;
    if (_isCreative) return true;

    if (item.isStackable()) addResource(&item);

    while (item.count > 0) {
        int slot = getFreeSlot();
        if (slot < 0) return false;
        int max = item.getMaxStackSize();
        if (max < 1) max = 1;
        int moved = item.count < max ? item.count : max;
        delete items[slot];
        items[slot] = new ItemInstance(item.id, (short)moved, item.data);
        linkEmptySlot(slot);
        item.count -= moved;
    }
    return true;
}

int FillingContainer::removeResource(const ItemInstance& item, bool requireExactAux) {
    if (_isCreative) return 0;

    bool anyAux = !requireExactAux &&
                  (Recipe::isAnyAuxValue(&item) || item.data == Recipe::ANY_AUX_VALUE);
    int count = item.count;
    while (count > 0) {

        int slot = -1;
        for (int i = numLinkedSlots; i < (int)items.size(); i++) {
            ItemInstance* it = items[i];
            if (it && it->id == item.id && it->count > 0 &&
                (anyAux || it->data == item.data)) { slot = i; break; }
        }
        if (slot < 0) return count;

        ItemInstance* slotItem = items[slot];
        int toRemove = count < slotItem->count ? count : slotItem->count;
        slotItem->count -= toRemove;
        count -= toRemove;
        if (slotItem->count <= 0) clearSlot(slot);
    }
    return 0;
}

bool FillingContainer::linkSlot(int selectionSlot, int inventorySlot, bool propagate) {
    if (selectionSlot < 0 || selectionSlot >= numLinkedSlots) return false;

    if (propagate) {
        int i = 0;
        for (; i < numLinkedSlots - 1; ++i)
            if (linkedSlots[i].inventorySlot == inventorySlot) break;
        for (; i > selectionSlot; --i)
            linkedSlots[i].inventorySlot = linkedSlots[i - 1].inventorySlot;
    }
    linkedSlots[selectionSlot].inventorySlot = inventorySlot;
    return true;
}

int FillingContainer::getLinkedSlot(int selectionSlot) const {
    if (selectionSlot < 0 || selectionSlot >= numLinkedSlots) return -1;
    return linkedSlots[selectionSlot].inventorySlot;
}
ItemInstance* FillingContainer::getLinked(int selectionSlot) {
    if (selectionSlot < 0 || selectionSlot >= numLinkedSlots) return nullptr;
    return getItem(linkedSlots[selectionSlot].inventorySlot);
}
