#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cmath>
#include <vector>
#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "client/gui/hud.h"
#include "client/gui/java_ui.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "world/item/item.h"
#include "world/item/crafting/recipes.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "world/entity/item_entity.h"
#include "gpu/gui_atlas.h"

extern Level g_level;
bool g_craftOpen = false;
bool g_uiParentIsInventory = false;

static int s_gridW = 3; // 3 for Crafting Table, 2 for Pocket Crafting
static ItemInstance s_grid[9];
static ItemInstance s_result;
static ItemInstance s_carried;

// Focus zones: 0 = crafting grid, 1 = output slot, 2 = player inventory (0..35: 0..26 main, 27..35 hotbar)
static int s_zone = 2;
static int s_gridRow = 0, s_gridCol = 0;
static int s_invIdx = 27; // start on hotbar slot 0
static int s_quickRecipeIdx = -1;

// Java 1.7.10 GuiCrafting 176x166 geometry
static constexpr float CR_W      = 176.0f;
static constexpr float CR_H      = 166.0f;
static constexpr float CR_PITCH  =  18.0f;
static constexpr float CR_SLOT   =  16.0f;

static_assert(PANEL_FITS_ABOVE_HINTS(CR_H),
              "craft: Java 176x166 crafting table panel would overlap the button-hint row");

static void giveOrDrop(const ItemInstance& it) {
    if (it.isNull() || !g_level.player) return;
    ItemInstance copy(it);
    if (!g_level.player->inventory->add(copy))
        g_level.player->drop(new ItemInstance(copy));
}

static void refreshCraftResult() {
    s_result.setNull();
    Recipes* rs = Recipes::getInstance();
    if (!rs) return;
    const std::vector<Recipe*>& list = rs->getRecipes();
    for (unsigned int i = 0; i < list.size(); i++) {
        Recipe* r = list[i];
        if (!r) continue;
        if (s_gridW == 2 && r->getCraftingSize() > Recipe::SIZE_2X2) continue;
        if (r->matchesGrid(s_grid, s_gridW)) {
            s_result = r->getResultItem();
            return;
        }
    }
}

static void consumeCraftGridOnce() {
    for (int i = 0; i < s_gridW * s_gridW; i++) {
        if (s_grid[i].isNull()) continue;
        s_grid[i].count--;
        if (s_grid[i].count <= 0) s_grid[i].setNull();
    }
    refreshCraftResult();
}

static void returnGridAndCarried() {
    if (!s_carried.isNull()) {
        giveOrDrop(s_carried);
        s_carried.setNull();
    }
    for (int i = 0; i < 9; i++) {
        if (!s_grid[i].isNull()) {
            giveOrDrop(s_grid[i]);
            s_grid[i].setNull();
        }
    }
    s_result.setNull();
}

static bool canStack(const ItemInstance& a, const ItemInstance& b) {
    if (a.isNull() || b.isNull()) return false;
    return a.id == b.id && a.data == b.data && a.getMaxStackSize() > 1;
}

static ItemInstance* playerSlotPtr(int idx) {
    if (!g_level.player || idx < 0 || idx >= Inventory::SURVIVAL_SLOTS) return nullptr;
    return g_level.player->inventory->gridItem(idx);
}

static void clearPlayerSlotIfEmpty(int idx) {
    if (!g_level.player) return;
    ItemInstance* p = playerSlotPtr(idx);
    if (p && (p->isNull() || p->count <= 0))
        g_level.player->inventory->clearSlot(idx + g_level.player->inventory->firstGridSlot());
}

static void setPlayerSlot(int idx, const ItemInstance& val) {
    if (!g_level.player) return;
    int realSlot = idx + g_level.player->inventory->firstGridSlot();
    if (val.isNull() || val.count <= 0) {
        g_level.player->inventory->clearSlot(realSlot);
    } else {
        g_level.player->inventory->setItem(realSlot, new ItemInstance(val));
    }
}

// Interact with a normal storage slot (grid cell or player inventory slot)
static void clickNormalSlot(bool isGrid, int idx, bool rightClick) {
    ItemInstance cur;
    if (isGrid) cur = s_grid[idx];
    else {
        ItemInstance* p = playerSlotPtr(idx);
        if (p && !p->isNull()) cur = *p;
    }

    if (s_carried.isNull()) {
        if (cur.isNull()) return;
        if (!rightClick) {
            s_carried = cur;
            cur.setNull();
        } else {
            int half = (cur.count + 1) / 2;
            s_carried = ItemInstance(cur.id, (short)half, cur.data);
            cur.count -= (short)half;
            if (cur.count <= 0) cur.setNull();
        }
    } else {
        if (cur.isNull()) {
            if (!rightClick) {
                cur = s_carried;
                s_carried.setNull();
            } else {
                cur = ItemInstance(s_carried.id, 1, s_carried.data);
                s_carried.count--;
                if (s_carried.count <= 0) s_carried.setNull();
            }
        } else if (canStack(cur, s_carried)) {
            int space = cur.getMaxStackSize() - cur.count;
            if (space > 0) {
                int move = rightClick ? 1 : (s_carried.count < space ? s_carried.count : space);
                cur.count += (short)move;
                s_carried.count -= (short)move;
                if (s_carried.count <= 0) s_carried.setNull();
            }
        } else {
            ItemInstance tmp = cur;
            cur = s_carried;
            s_carried = tmp;
        }
    }

    if (isGrid) {
        s_grid[idx] = cur;
        refreshCraftResult();
    } else {
        setPlayerSlot(idx, cur);
    }
    soundPlay("random.click", 1.0f, 1.0f);
}

// Optional PSP ergonomics: R cycles & auto-loads a craftable recipe from player inventory into the Java grid!
static void quickFillNextCraftable(int dir) {
    if (!g_level.player) return;
    // Return any current grid items back to inventory first
    for (int i = 0; i < 9; i++) {
        if (!s_grid[i].isNull()) {
            giveOrDrop(s_grid[i]);
            s_grid[i].setNull();
        }
    }
    Inventory* inv = g_level.player->inventory;
    ItemPack have;
    for (int i = 0; i < Inventory::SURVIVAL_SLOTS; i++) {
        ItemInstance* it = inv->gridItem(i);
        if (it && !it->isNull()) have.add(ItemPack::getIdForItemInstance(it), it->count);
    }
    const std::vector<Recipe*>& all = Recipes::getInstance()->getRecipes();
    std::vector<Recipe*> craftable;
    for (unsigned int i = 0; i < all.size(); i++) {
        Recipe* r = all[i];
        if (!r) continue;
        if (s_gridW == 2 && r->getCraftingSize() > Recipe::SIZE_2X2) continue;
        if (r->getMaxCraftCount(have) > 0) craftable.push_back(r);
    }
    if (craftable.empty()) {
        refreshCraftResult();
        return;
    }
    if (s_quickRecipeIdx < 0) s_quickRecipeIdx = 0;
    else s_quickRecipeIdx = (s_quickRecipeIdx + dir + (int)craftable.size()) % (int)craftable.size();

    Recipe* chosen = craftable[s_quickRecipeIdx];
    ItemInstance tmpl[9];
    if (!chosen->fillTemplateGrid(tmpl, s_gridW)) return;

    // Pull 1 of each required ingredient from inventory into s_grid
    for (int g = 0; g < s_gridW * s_gridW; g++) {
        if (tmpl[g].isNull()) continue;
        for (int i = 0; i < Inventory::SURVIVAL_SLOTS; i++) {
            ItemInstance* slot = inv->gridItem(i);
            if (!slot || slot->isNull()) continue;
            if (Recipe::ingredientMatches(*slot, tmpl[g])) {
                s_grid[g] = ItemInstance(slot->id, 1, slot->data);
                slot->count--;
                clearPlayerSlotIfEmpty(i);
                break;
            }
        }
    }
    refreshCraftResult();
    if (!s_result.isNull()) s_zone = 1; // focus output slot so Cross crafts immediately!
    soundPlay("random.click", 1.0f, 1.0f);
}

void craftOpen(int craftingSize, int filterMode) {
    (void)filterMode;
    s_gridW = (craftingSize == Recipe::SIZE_2X2) ? 2 : 3;
    for (int i = 0; i < 9; i++) s_grid[i].setNull();
    s_result.setNull();
    s_carried.setNull();
    s_zone = 2;
    s_gridRow = 0; s_gridCol = 0;
    s_invIdx = Inventory::HOTBAR_FIRST;
    s_quickRecipeIdx = -1;
    g_craftOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}

bool craftHasCategories() { return false; }

struct CraftScreen : ContainerScreen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

static int s_craftLastCol = 0;

void CraftScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    (void)s;
    if (!g_level.player) { g_craftOpen = false; g_uiParentIsInventory = false; return; }

    int before = s_zone * 1000 + s_gridRow * 100 + s_gridCol * 10 + s_invIdx;
    const int colOff = (s_gridW == 3) ? 1 : 2;

    if (s_zone == 0) {
        if (pressed & PSP_CTRL_LEFT)  { if (s_gridCol > 0) s_gridCol--; }
        else if (pressed & PSP_CTRL_RIGHT) {
            if (s_gridCol + 1 < s_gridW) s_gridCol++;
            else s_zone = 1;
        } else if (pressed & PSP_CTRL_UP) {
            if (s_gridRow > 0) s_gridRow--;
        } else if (pressed & PSP_CTRL_DOWN) {
            if (s_gridRow + 1 < s_gridW) s_gridRow++;
            else {
                s_zone = 2;
                int land = s_gridCol + colOff;
                if (land > 8) land = 8;
                s_invIdx = land;
            }
        }
    } else if (s_zone == 1) {
        if (pressed & PSP_CTRL_LEFT) {
            s_zone = 0;
            s_gridCol = s_gridW - 1;
        } else if (pressed & PSP_CTRL_DOWN) {
            s_zone = 2;
            s_invIdx = (s_craftLastCol >= 5 && s_craftLastCol <= 8) ? s_craftLastCol : 6;
        }
    } else {
        int r = s_invIdx / 9;
        int c = s_invIdx % 9;
        if (pressed & PSP_CTRL_LEFT)       { if (c > 0) c--; }
        else if (pressed & PSP_CTRL_RIGHT) { if (c < 8) c++; }
        else if (pressed & PSP_CTRL_DOWN)  { if (r < 3) r++; }
        else if (pressed & PSP_CTRL_UP) {
            if (r > 0) r--;
            else {
                s_craftLastCol = c;
                if (c >= 5) {
                    s_zone = 1;
                } else {
                    s_zone = 0;
                    s_gridRow = s_gridW - 1;
                    int gc = c - colOff;
                    if (gc < 0) gc = 0;
                    if (gc >= s_gridW) gc = s_gridW - 1;
                    s_gridCol = gc;
                }
            }
        }
        if (s_zone == 2) s_invIdx = r * 9 + c;
    }

    int after = s_zone * 1000 + s_gridRow * 100 + s_gridCol * 10 + s_invIdx;
    if (after != before) soundPlay("random.click", 1.0f, 1.0f);

    if (pressed & PSP_CTRL_RTRIGGER) {
        quickFillNextCraftable(1);
        return;
    }
    if (pressed & PSP_CTRL_LTRIGGER) {
        quickFillNextCraftable(-1);
        return;
    }

    // Cross: primary click (pick/place/craft 1)
    if (pressed & PSP_CTRL_CROSS) {
        if (s_zone == 0) {
            clickNormalSlot(true, s_gridRow * s_gridW + s_gridCol, false);
        } else if (s_zone == 2) {
            clickNormalSlot(false, s_invIdx, false);
        } else if (s_zone == 1 && !s_result.isNull()) {
            if (s_carried.isNull()) {
                s_carried = s_result;
                consumeCraftGridOnce();
                soundPlay("random.click", 1.0f, 1.0f);
            } else if (canStack(s_carried, s_result) &&
                       s_carried.count + s_result.count <= s_carried.getMaxStackSize()) {
                s_carried.count += s_result.count;
                consumeCraftGridOnce();
                soundPlay("random.click", 1.0f, 1.0f);
            }
        }
    }

    // Square: secondary click (split half / place single item)
    if (pressed & PSP_CTRL_SQUARE) {
        if (s_zone == 0)      clickNormalSlot(true, s_gridRow * s_gridW + s_gridCol, true);
        else if (s_zone == 2) clickNormalSlot(false, s_invIdx, true);
    }

    // Triangle: Shift-click quick move / craft all
    if (pressed & PSP_CTRL_TRIANGLE) {
        if (s_zone == 1 && !s_result.isNull()) {
            int crafted = 0;
            while (!s_result.isNull() && crafted < 64) {
                ItemInstance out = s_result;
                if (!g_level.player->inventory->add(out)) break;
                consumeCraftGridOnce();
                crafted++;
            }
            if (crafted > 0) soundPlay("random.click", 1.0f, 1.0f);
        } else if (s_zone == 0) {
            int gi = s_gridRow * s_gridW + s_gridCol;
            if (!s_grid[gi].isNull()) {
                giveOrDrop(s_grid[gi]);
                s_grid[gi].setNull();
                refreshCraftResult();
                soundPlay("random.click", 1.0f, 1.0f);
            }
        } else if (s_zone == 2) {
            ItemInstance* src = playerSlotPtr(s_invIdx);
            if (src && !src->isNull()) {
                // Move 1 item into first empty crafting grid slot
                for (int g = 0; g < s_gridW * s_gridW; g++) {
                    if (s_grid[g].isNull()) {
                        s_grid[g] = ItemInstance(src->id, 1, src->data);
                        src->count--;
                        clearPlayerSlotIfEmpty(s_invIdx);
                        refreshCraftResult();
                        soundPlay("random.click", 1.0f, 1.0f);
                        break;
                    }
                }
            }
        }
    }

    if (pressed & PSP_CTRL_CIRCLE) {
        returnGridAndCarried();
        g_craftOpen = false;
        if (g_uiParentIsInventory) { g_uiParentIsInventory = false; g_invOpen = true; }
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

void CraftScreen::renderContent(MenuState& s) {
    if (!g_level.player) return;
    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);

    const float px = floorf((480.0f - CR_W) * 0.5f);
    const float py = floorf((272.0f - CR_H) * 0.5f);

    // Pure Java 1.7.10 176x166 Crafting Table panel
    javaDrawPanel(px, py, CR_W, CR_H);

    // Titles in Java #404040 grey
    if (s.haveFont) {
        fontDrawText(&font, px + 28.0f, py + 6.0f, "Crafting", JAVA_COL_DARK_TEXT, 1.0f);
        fontDrawText(&font, px + 8.0f,  py + 72.0f, "Inventory", JAVA_COL_DARK_TEXT, 1.0f);
    }

    // Crafting grid slots (3x3 at (30,17) or 2x2 centered at (48,26))
    const float gx0 = px + ((s_gridW == 3) ? 30.0f : 48.0f);
    const float gy0 = py + ((s_gridW == 3) ? 17.0f : 26.0f);
    for (int r = 0; r < s_gridW; r++) {
        for (int c = 0; c < s_gridW; c++) {
            float sx = gx0 + (float)c * CR_PITCH;
            float sy = gy0 + (float)r * CR_PITCH;
            javaDrawSlot(sx - 1.0f, sy - 1.0f);
        }
    }

    // Java arrow & 26x26 output slot
    javaDrawCraftArrow(px + 90.0f, py + 35.0f, s_result.isNull() ? 0.0f : 22.0f);
    const float outX = px + 124.0f, outY = py + 35.0f;
    javaDrawBigSlot(outX - 5.0f, outY - 5.0f);

    // Player 3x9 main inventory (8, 84) + 1x9 hotbar (8, 142)
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 9; c++)
            javaDrawSlot(px + 7.0f + (float)c * CR_PITCH, py + 83.0f + (float)r * CR_PITCH);
    for (int c = 0; c < 9; c++)
        javaDrawSlot(px + 7.0f + (float)c * CR_PITCH, py + 141.0f);

    // Draw items in crafting grid
    for (int r = 0; r < s_gridW; r++) {
        for (int c = 0; c < s_gridW; c++) {
            const ItemInstance& it = s_grid[r * s_gridW + c];
            if (it.isNull()) continue;
            drawGuiItem(font, it, gx0 + (float)c * CR_PITCH, gy0 + (float)r * CR_PITCH,
                        CR_SLOT, WHITE, s.haveFont);
        }
    }

    // Draw output item
    if (!s_result.isNull()) {
        drawGuiItem(font, s_result, outX, outY, CR_SLOT, WHITE, s.haveFont);
    }

    // Draw player inventory items
    for (int i = 0; i < Inventory::SURVIVAL_SLOTS; i++) {
        ItemInstance* it = playerSlotPtr(i);
        if (!it || it->isNull()) continue;
        int r = i / 9, c = i % 9;
        float ix = px + 8.0f + (float)c * CR_PITCH;
        float iy = (r < 3) ? (py + 84.0f + (float)r * CR_PITCH) : (py + 142.0f);
        drawGuiItem(font, *it, ix, iy, CR_SLOT, WHITE, s.haveFont);
    }

    // Cursor highlight + hovered item info
    float curX = outX, curY = outY;
    const ItemInstance* hovered = nullptr;
    if (s_zone == 0) {
        curX = gx0 + (float)s_gridCol * CR_PITCH;
        curY = gy0 + (float)s_gridRow * CR_PITCH;
        const ItemInstance& g = s_grid[s_gridRow * s_gridW + s_gridCol];
        if (!g.isNull()) hovered = &g;
    } else if (s_zone == 1) {
        curX = outX; curY = outY;
        if (!s_result.isNull()) hovered = &s_result;
    } else {
        int r = s_invIdx / 9, c = s_invIdx % 9;
        curX = px + 8.0f + (float)c * CR_PITCH;
        curY = (r < 3) ? (py + 84.0f + (float)r * CR_PITCH) : (py + 142.0f);
        ItemInstance* p = playerSlotPtr(s_invIdx);
        if (p && !p->isNull()) hovered = p;
    }
    javaDrawSlotHighlight(curX, curY, CR_SLOT);

    // Carried item drawn floating slightly offset above cursor
    if (!s_carried.isNull()) {
        drawGuiItem(font, s_carried, curX + 4.0f, curY - 4.0f, CR_SLOT, WHITE, s.haveFont);
    } else if (hovered && s.haveFont) {
        const char* name = getBlockName(hovered->id, (unsigned char)hovered->data);
        javaDrawTooltip(font, curX + 18.0f, curY, name, 1.0f);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static CraftScreen s_craftScreen;
Screen& craftScreen() { return s_craftScreen; }
