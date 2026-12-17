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
#include "world/item/armor_item.h"
#include "world/level/level.h"
#include "world/entity/item_entity.h"
#include "world/entity/local_player.h"
#include "client/renderer/entity/player_model.h"
#include "gpu/gui_atlas.h"

extern Level g_level;
bool g_armorOpen = false;
static std::vector<int> s_list;
static int s_cursor = 0;
static int s_slotSel = 0;
static int s_focus = 0;

static void updateItems() {
    s_list.clear();
    for (int i = g_level.player->inventory->firstGridSlot();
         i < g_level.player->inventory->getContainerSize(); ++i) {
        ItemInstance* it = g_level.player->inventory->getItem(i);
        if (!it || it->isNull()) continue;
        Item* item = it->getItem();
        if (item && item->isArmor()) s_list.push_back(i);
    }
    if (s_cursor >= (int)s_list.size()) s_cursor = (int)s_list.size() - 1;
    if (s_cursor < 0) s_cursor = 0;
}

static void giveBack(const ItemInstance& item) {
    ItemInstance copy(item);
    if (!g_level.player->inventory->add(copy)) g_level.player->drop(new ItemInstance(copy));
}

static void equipSelected() {
    LocalPlayer* p = g_level.player;
    if (!p || s_cursor >= (int)s_list.size()) return;
    int slotIdx = s_list[s_cursor];
    ItemInstance* inst = g_level.player->inventory->getItem(slotIdx);
    if (!inst || inst->isNull()) { updateItems(); return; }
    Item* item = inst->getItem();
    if (!item || !item->isArmor()) return;
    int wornSlot = ((ArmorItem*)item)->getSlot();
    ItemInstance old;
    bool hadOld = false;
    if (ItemInstance* o = p->getArmor(wornSlot)) { old = *o; hadOld = true; }
    p->setArmor(wornSlot, inst);
    g_level.player->inventory->clearSlot(slotIdx);
    if (hadOld) giveBack(old);
    soundPlay("random.click", 1.0f, 1.0f);
    updateItems();
}

static void takeAndClearSlot(int slot) {
    LocalPlayer* p = g_level.player;
    if (!p) return;
    ItemInstance* item = p->getArmor(slot);
    if (!item) return;
    giveBack(*item);
    p->setArmor(slot, nullptr);
    soundPlay("random.click", 1.0f, 1.0f);
    updateItems();
}

void armorOpen() {
    updateItems();
    s_cursor = 0; s_slotSel = 0;
    s_focus = s_list.empty() ? 1 : 0;
    g_armorOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}

bool armorFocusIsWornSlot() { return s_focus != 0; }

struct ArmorScreen : ContainerScreen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void ArmorScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    (void)s;
    if (!g_level.player) { g_armorOpen = false; g_uiParentIsInventory = false; return; }
    const int cols = 9;
    const int n = (int)s_list.size();
    int before = s_focus * 1000 + s_cursor + s_slotSel * 100;
    if (s_focus == 0) {
        if ((pressed & PSP_CTRL_LEFT)  && s_cursor % cols > 0) s_cursor--;
        if ((pressed & PSP_CTRL_RIGHT) && s_cursor % cols < cols - 1 && s_cursor + 1 < n) s_cursor++;
        if (pressed & PSP_CTRL_UP) {
            if (s_cursor >= cols) s_cursor -= cols;
            else s_focus = 1;
        }
        if ((pressed & PSP_CTRL_DOWN) && s_cursor + cols < n) s_cursor += cols;
        if ((pressed & PSP_CTRL_CROSS) && n > 0) equipSelected();
    } else {
        if ((pressed & PSP_CTRL_UP)   && s_slotSel > 0) s_slotSel--;
        if (pressed & PSP_CTRL_DOWN) {
            if (s_slotSel < 3) s_slotSel++;
            else if (!s_list.empty()) s_focus = 0;
        }
        if ((pressed & PSP_CTRL_CROSS)) takeAndClearSlot(s_slotSel);
    }
    if (before != s_focus * 1000 + s_cursor + s_slotSel * 100)
        soundPlay("random.click", 1.0f, 1.0f);
    if (pressed & PSP_CTRL_CIRCLE) {
        g_armorOpen = false;
        if (g_uiParentIsInventory) { g_uiParentIsInventory = false; g_invOpen = true; }
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

void ArmorScreen::renderContent(MenuState& s) {
    LocalPlayer* p = g_level.player;
    if (!p) return;
    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);

    const float pw = 176.0f, ph = 166.0f;
    const float px = floorf((480.0f - pw) * 0.5f);
    const float py = floorf((272.0f - ph) * 0.5f);

    javaDrawPanel(px, py, pw, ph);

    // 4 Java armor slots at (8, 8) pitch 18
    static const struct { float x, y, w, h; } kGhost[4] = {
        { GA_SLOT_HELMET }, { GA_SLOT_CHESTPLATE },
        { GA_SLOT_LEGGINGS }, { GA_SLOT_BOOTS }
    };
    for (int i = 0; i < 4; i++) {
        float sx = px + 8.0f, sy = py + 8.0f + (float)i * 18.0f;
        javaDrawSlot(sx - 1.0f, sy - 1.0f);
        ItemInstance* worn = p->getArmor(i);
        if (worn && !worn->isNull()) {
            drawGuiItem(font, *worn, sx, sy, 16.0f, WHITE, true);
        } else if (s.haveGui) {
            textureBind(&s.guiAtlas);
            spriteDraw(&s.guiAtlas, sx, sy, 16.0f, 16.0f,
                       kGhost[i].x, kGhost[i].y, kGhost[i].w, kGhost[i].h, WHITE);
        }
    }

    // Black player preview box at (26, 8) 52x70
    guiFill(px + 26.0f, py + 8.0f, 52.0f, 70.0f, JAVA_COL_BLACK);
    {
        const float scale = 30.0f / 16.0f;
        playerModelRenderPreview(px + 51.0f, py + 75.0f - 24.0f * scale, scale);
    }

    if (s.haveFont) {
        fontDrawText(&font, px + 88.0f, py + 14.0f, "Equipment", JAVA_COL_DARK_TEXT, 1.0f);
        fontDrawText(&font, px + 8.0f,  py + 82.0f, "Armor in Bag", JAVA_COL_DARK_TEXT, 1.0f);
    }

    // 3x9 armor-in-bag grid at (8, 94)
    const int n = (int)s_list.size();
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 9; c++)
            javaDrawSlot(px + 7.0f + (float)c * 18.0f, py + 93.0f + (float)r * 18.0f);

    for (int i = 0; i < n && i < 27; i++) {
        ItemInstance* it = g_level.player->inventory->getItem(s_list[i]);
        if (!it || it->isNull()) continue;
        float ix = px + 8.0f + (float)(i % 9) * 18.0f;
        float iy = py + 94.0f + (float)(i / 9) * 18.0f;
        drawGuiItem(font, *it, ix, iy, 16.0f, WHITE, true);
    }
    if (n == 0 && s.haveFont) {
        fontDrawText(&font, px + 14.0f, py + 116.0f, "No armor in inventory", JAVA_COL_DARK_TEXT, 1.0f);
    }

    // Cursor highlight + tooltip
    float curX = px + 8.0f, curY = py + 8.0f + (float)s_slotSel * 18.0f;
    const ItemInstance* hovered = nullptr;
    if (s_focus == 1) {
        hovered = p->getArmor(s_slotSel);
    } else if (n > 0) {
        curX = px + 8.0f + (float)(s_cursor % 9) * 18.0f;
        curY = py + 94.0f + (float)(s_cursor / 9) * 18.0f;
        hovered = g_level.player->inventory->getItem(s_list[s_cursor]);
    }
    javaDrawSlotHighlight(curX, curY, 16.0f);
    if (hovered && !hovered->isNull() && s.haveFont) {
        javaDrawItemTooltip(font, curX + 18.0f, curY, hovered,
                            getBlockName(hovered->id, (unsigned char)hovered->data), 1.0f);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static ArmorScreen s_armorScreen;
Screen& armorScreen() { return s_armorScreen; }
