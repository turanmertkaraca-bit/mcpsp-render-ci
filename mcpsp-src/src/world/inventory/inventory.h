#ifndef MCPSP_WORLD_INVENTORY_INVENTORY_H
#define MCPSP_WORLD_INVENTORY_INVENTORY_H

#include "world/inventory/filling_container.h"

class Entity;

class Inventory : public FillingContainer {
public:
    // 1.7.10 InventoryPlayer: 36 slots total. The hotbar is NOT extra storage --
    // it is the selection pointer (linkedSlots) for whichever 9 of the 36 the
    // player has pinned, and the port keeps its own order for that.
    //
    // Layout used here, chosen so that every slot is visible exactly once:
    //   grid slots 0..26   -> the 3x9 main inventory the UI draws at the top
    //   grid slots 27..35  -> the 1x9 hotbar row the UI draws at the bottom
    // HOTBAR_FIRST is the default pin set (the last row). Pins are remappable,
    // which is what the survival "Change Slot" binding does.
    static const int HOTBAR   = 9;

    static const int SURVIVAL_SLOTS = 36;

    static const int MAIN_SLOTS      = 27;        // 3 rows x 9, drawn as the grid
    static const int HOTBAR_FIRST    = MAIN_SLOTS; // grid index of default hotbar slot 0

    explicit Inventory(bool creative);

    void          reinit(bool creative);

    void          setupDefault();

    void          consumeSelected();

    ItemInstance  removeSelected(int n);

    bool          replaceSelected(short id, unsigned char data);

    bool          hurtSelected(int amount);

    int           getAttackDamage(Entity* target);

    void          ensureHotbar(short id, short data);
    void          selectSlot(int slot) { selected = slot; }
    ItemInstance* getSelected() { return getLinked(selected); }

    int  getLinkedSlotForItem(int invSlot) const;

    int  survivalAddItem(int gridIndex);

    int  getLinkedSlotForItemAndAux(short id, short aux) const;

    int  creativeAddItem(short id, short count, short aux);

    int  classicSurvivalAddItem(int gridIndex);
    int  classicCreativeAddItem(short id, short count, short aux);

    int  ownableGridSlot(int h);

    int gridSize() const { return SURVIVAL_SLOTS; }

    int           firstGridSlot() const { return numLinkedSlots; }
    ItemInstance* gridItem(int gridIndex) { return getItem(gridIndex + numLinkedSlots); }

    int selected;
};

#endif
