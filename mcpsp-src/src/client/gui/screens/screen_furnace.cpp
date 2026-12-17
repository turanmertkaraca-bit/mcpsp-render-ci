#include <pspctrl.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <cstdio>
#include <cmath>
#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "client/gui/hud.h"
#include "client/gui/java_ui.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "world/entity/xp_orb.h"
#include "world/item/item.h"
#include "world/level/level.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/entity/item_entity.h"
#include "world/entity/local_player.h"
#include "gpu/gui_atlas.h"

extern Level g_level;
bool g_furnaceOpen = false;
static FurnaceTileEntity* s_furnace = nullptr;
static int s_fx = 0, s_fy = 0, s_fz = 0;

// Focus: s_zone 0 = furnace slots (s_fSlot: 0=ING, 1=FUEL, 2=RESULT), s_zone 1 = player inv (0..35)
static int s_zone  = 1;
static int s_fSlot = FurnaceTileEntity::SLOT_INGREDIENT;
static int s_invIdx = Inventory::HOTBAR_FIRST;
static ItemInstance s_carried;

static constexpr float FU_W     = 176.0f;
static constexpr float FU_H     = 166.0f;
static constexpr float FU_PITCH =  18.0f;
static constexpr float FU_SLOT  =  16.0f;

static_assert(PANEL_FITS_ABOVE_HINTS(FU_H),
              "furnace: Java 176x166 furnace panel would overlap the button-hint row");

static bool furnaceGone() { return g_level.getTileEntity(s_fx, s_fy, s_fz) != s_furnace; }

static void giveOrDrop(const ItemInstance& it) {
    if (it.isNull() || !g_level.player) return;
    ItemInstance copy(it);
    if (!g_level.player->inventory->add(copy))
        g_level.player->drop(new ItemInstance(copy));
}

static bool canStack(const ItemInstance& a, const ItemInstance& b) {
    if (a.isNull() || b.isNull()) return false;
    return a.id == b.id && a.data == b.data && a.getMaxStackSize() > 1;
}

static ItemInstance* playerSlotPtr(int idx) {
    if (!g_level.player || idx < 0 || idx >= Inventory::SURVIVAL_SLOTS) return nullptr;
    return g_level.player->inventory->gridItem(idx);
}

static void setPlayerSlot(int idx, const ItemInstance& val) {
    if (!g_level.player) return;
    int realSlot = idx + g_level.player->inventory->firstGridSlot();
    if (val.isNull() || val.count <= 0)
        g_level.player->inventory->clearSlot(realSlot);
    else
        g_level.player->inventory->setItem(realSlot, new ItemInstance(val));
}

static void clickPlayerSlot(int idx, bool rightClick) {
    ItemInstance cur;
    if (ItemInstance* p = playerSlotPtr(idx)) if (!p->isNull()) cur = *p;

    if (s_carried.isNull()) {
        if (cur.isNull()) return;
        if (!rightClick) { s_carried = cur; cur.setNull(); }
        else {
            int half = (cur.count + 1) / 2;
            s_carried = ItemInstance(cur.id, (short)half, cur.data);
            cur.count -= (short)half;
            if (cur.count <= 0) cur.setNull();
        }
    } else {
        if (cur.isNull()) {
            if (!rightClick) { cur = s_carried; s_carried.setNull(); }
            else {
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
            ItemInstance tmp = cur; cur = s_carried; s_carried = tmp;
        }
    }
    setPlayerSlot(idx, cur);
    soundPlay("random.click", 1.0f, 1.0f);
}

static void clickFurnaceSlot(int slot, bool rightClick) {
    if (!s_furnace) return;
    ItemInstance& cur = s_furnace->items[slot];

    if (slot == FurnaceTileEntity::SLOT_RESULT) {
        if (cur.isNull()) return;
        int taken = 0;
        if (s_carried.isNull()) {
            taken = cur.count;
            s_carried = cur;
            cur.setNull();
            soundPlay("random.click", 1.0f, 1.0f);
        } else if (canStack(s_carried, cur)) {
            int space = s_carried.getMaxStackSize() - s_carried.count;
            int move = cur.count < space ? cur.count : space;
            if (move > 0) {
                taken = move;
                s_carried.count += (short)move;
                cur.count -= (short)move;
                if (cur.count <= 0) cur.setNull();
                soundPlay("random.click", 1.0f, 1.0f);
            }
        }
        if (taken > 0 && g_level.player) {
            xpOrbsSpawn(g_level.player->x, g_level.player->y - 0.3f, g_level.player->z, taken);
        }
        return;
    }

    if (s_carried.isNull()) {
        if (cur.isNull()) return;
        if (!rightClick) { s_carried = cur; cur.setNull(); }
        else {
            int half = (cur.count + 1) / 2;
            s_carried = ItemInstance(cur.id, (short)half, cur.data);
            cur.count -= (short)half;
            if (cur.count <= 0) cur.setNull();
        }
        soundPlay("random.click", 1.0f, 1.0f);
    } else {
        if (slot == FurnaceTileEntity::SLOT_FUEL && !FurnaceTileEntity::isFuel(s_carried)) return;
        if (cur.isNull()) {
            if (!rightClick) { cur = s_carried; s_carried.setNull(); }
            else {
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
            ItemInstance tmp = cur; cur = s_carried; s_carried = tmp;
        }
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

static void quickMoveToFurnace(int invIdx) {
    if (!s_furnace) return;
    ItemInstance* src = playerSlotPtr(invIdx);
    if (!src || src->isNull()) return;
    int target = -1;
    if (FurnaceTileEntity::isFurnaceItem(*src)) target = FurnaceTileEntity::SLOT_INGREDIENT;
    else if (FurnaceTileEntity::isFuel(*src))   target = FurnaceTileEntity::SLOT_FUEL;
    if (target < 0) return;

    ItemInstance& dst = s_furnace->items[target];
    int moved = 0;
    if (dst.isNull()) {
        dst = *src;
        moved = src->count;
    } else if (canStack(dst, *src)) {
        int space = dst.getMaxStackSize() - dst.count;
        moved = src->count < space ? src->count : space;
        dst.count += (short)moved;
    }
    if (moved > 0) {
        src->count -= (short)moved;
        if (src->count <= 0) setPlayerSlot(invIdx, ItemInstance());
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

int furnaceTargetSlotForCursor() {
    if (s_zone == 0) return s_fSlot;
    ItemInstance* src = playerSlotPtr(s_invIdx);
    if (!src || src->isNull()) return -1;
    if (FurnaceTileEntity::isFurnaceItem(*src)) return FurnaceTileEntity::SLOT_INGREDIENT;
    if (FurnaceTileEntity::isFuel(*src))        return FurnaceTileEntity::SLOT_FUEL;
    return -1;
}

bool furnaceFocusIsSlots() { return s_zone == 0; }

void furnaceOpen(FurnaceTileEntity* fe) {
    s_furnace = fe;
    s_fx = fe->x; s_fy = fe->y; s_fz = fe->z;
    s_carried.setNull();
    s_fSlot = FurnaceTileEntity::SLOT_INGREDIENT;
    s_zone = 1;
    s_invIdx = Inventory::HOTBAR_FIRST;
    g_furnaceOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}

struct FurnaceScreen : ContainerScreen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void FurnaceScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    (void)s;
    if (!s_furnace || !g_level.player || furnaceGone() || !s_furnace->stillValid(g_level.player)) {
        if (!s_carried.isNull()) { giveOrDrop(s_carried); s_carried.setNull(); }
        s_furnace = nullptr;
        g_furnaceOpen = false;
        return;
    }

    static int s_lastInvCol = 3;
    int before = s_zone * 1000 + s_fSlot * 100 + s_invIdx;

    if (s_zone == 0) {
        if (pressed & PSP_CTRL_UP) {
            if (s_fSlot == FurnaceTileEntity::SLOT_FUEL) s_fSlot = FurnaceTileEntity::SLOT_INGREDIENT;
        } else if (pressed & PSP_CTRL_DOWN) {
            if (s_fSlot == FurnaceTileEntity::SLOT_INGREDIENT) {
                s_fSlot = FurnaceTileEntity::SLOT_FUEL;
            } else if (s_fSlot == FurnaceTileEntity::SLOT_RESULT) {
                s_zone = 1;
                s_invIdx = (s_lastInvCol >= 5 && s_lastInvCol <= 8) ? s_lastInvCol : 6;
            } else {
                s_zone = 1;
                s_invIdx = (s_lastInvCol >= 0 && s_lastInvCol <= 4) ? s_lastInvCol : 3;
            }
        } else if (pressed & PSP_CTRL_RIGHT) {
            s_fSlot = FurnaceTileEntity::SLOT_RESULT;
        } else if (pressed & PSP_CTRL_LEFT) {
            if (s_fSlot == FurnaceTileEntity::SLOT_RESULT) s_fSlot = FurnaceTileEntity::SLOT_INGREDIENT;
        }
    } else {
        int r = s_invIdx / 9, c = s_invIdx % 9;
        if (pressed & PSP_CTRL_LEFT)       { if (c > 0) c--; }
        else if (pressed & PSP_CTRL_RIGHT) { if (c < 8) c++; }
        else if (pressed & PSP_CTRL_DOWN)  { if (r < 3) r++; }
        else if (pressed & PSP_CTRL_UP) {
            if (r > 0) r--;
            else {
                s_lastInvCol = c;
                s_zone = 0;
                s_fSlot = (c >= 5) ? FurnaceTileEntity::SLOT_RESULT : FurnaceTileEntity::SLOT_FUEL;
            }
        }
        if (s_zone == 1) s_invIdx = r * 9 + c;
    }

    if (before != s_zone * 1000 + s_fSlot * 100 + s_invIdx)
        soundPlay("random.click", 1.0f, 1.0f);

    if (pressed & PSP_CTRL_CROSS) {
        if (s_zone == 0) clickFurnaceSlot(s_fSlot, false);
        else             clickPlayerSlot(s_invIdx, false);
    }
    if (pressed & PSP_CTRL_SQUARE) {
        if (s_zone == 0) clickFurnaceSlot(s_fSlot, true);
        else             clickPlayerSlot(s_invIdx, true);
    }
    if (pressed & PSP_CTRL_TRIANGLE) {
        if (s_zone == 0) {
            ItemInstance& it = s_furnace->items[s_fSlot];
            if (!it.isNull()) {
                giveOrDrop(it);
                it.setNull();
                soundPlay("random.click", 1.0f, 1.0f);
            }
        } else {
            quickMoveToFurnace(s_invIdx);
        }
    }
    if (pressed & PSP_CTRL_CIRCLE) {
        if (!s_carried.isNull()) { giveOrDrop(s_carried); s_carried.setNull(); }
        g_furnaceOpen = false;
        s_furnace = nullptr;
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

void FurnaceScreen::renderContent(MenuState& s) {
    if (!s_furnace || !g_level.player || furnaceGone()) return;
    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);

    const float px = floorf((480.0f - FU_W) * 0.5f);
    const float py = floorf((272.0f - FU_H) * 0.5f);

    // Pure Java 1.7.10 176x166 Furnace panel
    javaDrawPanel(px, py, FU_W, FU_H);

    if (s.haveFont) {
        const char* title = "Furnace";
        float tw = (float)fontTextWidth(&font, title);
        fontDrawText(&font, floorf(px + (FU_W - tw) * 0.5f), py + 6.0f, title, JAVA_COL_DARK_TEXT, 1.0f);
        fontDrawText(&font, px + 8.0f, py + 72.0f, "Inventory", JAVA_COL_DARK_TEXT, 1.0f);
    }

    // Exact Java 1.7.10 furnace slot positions
    const float ingX = px + 56.0f,  ingY = py + 17.0f;
    const float fuelX = px + 56.0f, fuelY = py + 53.0f;
    const float resX = px + 116.0f, resY = py + 35.0f;

    javaDrawSlot(ingX - 1.0f, ingY - 1.0f);
    javaDrawSlot(fuelX - 1.0f, fuelY - 1.0f);
    javaDrawBigSlot(resX - 5.0f, resY - 5.0f);

    // Flame gauge (16x16 at 56, 36)
    if (s.haveGui) {
        textureBind(&s.guiAtlas);
        const float fx = px + 56.0f, fy = py + 36.0f;
        spriteDraw(&s.guiAtlas, fx, fy, 16.0f, 16.0f, GA_SS_FLAME_X, GA_SS_FLAME_Y, 16.0f, 16.0f, WHITE);
        const int lit = s_furnace->getLitProgress(13);
        if (lit > 0) {
            spriteDraw(&s.guiAtlas, fx, fy + 1.0f + (float)(13 - lit), 16.0f, (float)lit,
                       GA_SS_FLAME_X + 16.0f, GA_SS_FLAME_Y + 1.0f + (float)(13 - lit),
                       16.0f, (float)lit, WHITE);
        }
    }

    // Cook progress arrow (22x15 at 79, 34)
    const int cook = s_furnace->getBurnProgress(22);
    javaDrawCraftArrow(px + 79.0f, py + 34.0f, (float)cook);

    // Player 3x9 + 1x9 slots
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 9; c++)
            javaDrawSlot(px + 7.0f + (float)c * FU_PITCH, py + 83.0f + (float)r * FU_PITCH);
    for (int c = 0; c < 9; c++)
        javaDrawSlot(px + 7.0f + (float)c * FU_PITCH, py + 141.0f);

    // Draw furnace slot items
    if (!s_furnace->items[FurnaceTileEntity::SLOT_INGREDIENT].isNull())
        drawGuiItem(font, s_furnace->items[FurnaceTileEntity::SLOT_INGREDIENT], ingX, ingY, FU_SLOT, WHITE, s.haveFont);
    if (!s_furnace->items[FurnaceTileEntity::SLOT_FUEL].isNull())
        drawGuiItem(font, s_furnace->items[FurnaceTileEntity::SLOT_FUEL], fuelX, fuelY, FU_SLOT, WHITE, s.haveFont);
    if (!s_furnace->items[FurnaceTileEntity::SLOT_RESULT].isNull())
        drawGuiItem(font, s_furnace->items[FurnaceTileEntity::SLOT_RESULT], resX, resY, FU_SLOT, WHITE, s.haveFont);

    // Draw player inventory items
    for (int i = 0; i < Inventory::SURVIVAL_SLOTS; i++) {
        ItemInstance* it = playerSlotPtr(i);
        if (!it || it->isNull()) continue;
        int r = i / 9, c = i % 9;
        float ix = px + 8.0f + (float)c * FU_PITCH;
        float iy = (r < 3) ? (py + 84.0f + (float)r * FU_PITCH) : (py + 142.0f);
        drawGuiItem(font, *it, ix, iy, FU_SLOT, WHITE, s.haveFont);
    }

    // Cursor highlight + tooltip
    float curX = ingX, curY = ingY;
    const ItemInstance* hovered = nullptr;
    if (s_zone == 0) {
        if (s_fSlot == FurnaceTileEntity::SLOT_INGREDIENT)  { curX = ingX;  curY = ingY; }
        else if (s_fSlot == FurnaceTileEntity::SLOT_FUEL)   { curX = fuelX; curY = fuelY; }
        else                                                { curX = resX;  curY = resY; }
        if (!s_furnace->items[s_fSlot].isNull()) hovered = &s_furnace->items[s_fSlot];
    } else {
        int r = s_invIdx / 9, c = s_invIdx % 9;
        curX = px + 8.0f + (float)c * FU_PITCH;
        curY = (r < 3) ? (py + 84.0f + (float)r * FU_PITCH) : (py + 142.0f);
        ItemInstance* p = playerSlotPtr(s_invIdx);
        if (p && !p->isNull()) hovered = p;
    }
    javaDrawSlotHighlight(curX, curY, FU_SLOT);

    if (!s_carried.isNull()) {
        drawGuiItem(font, s_carried, curX + 4.0f, curY - 4.0f, FU_SLOT, WHITE, s.haveFont);
    } else if (hovered && s.haveFont) {
        javaDrawItemTooltip(font, curX + 18.0f, curY, hovered,
                            getBlockName(hovered->id, (unsigned char)hovered->data), 1.0f);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static FurnaceScreen s_furnaceScreen;
Screen& furnaceScreen() { return s_furnaceScreen; }
