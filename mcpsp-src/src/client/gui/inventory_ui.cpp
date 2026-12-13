#include "client/gui/inventory_ui.h"
#include "client/gui/inventory_nav.h"
#include "client/gui/hud.h"
#include "client/gui/java_ui.h"
#include "client/player/player.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "world/inventory/inventory.h"
#include "world/item/creative_items.h"
#include "world/item/item.h"
#include "client/gui/screens/menu.h"
#include "gpu/gu.h"
#include "gpu/texture.h"
#include "gpu/sprite.h"
#include "gpu/font.h"
#include <pspgu.h>
#include <cmath>
#include "gpu/gui_atlas.h"
#include "platform/path.h"
#include "client/skin/skin_pack.h"
#include <cstdio>
#include "client/renderer/entity/player_model.h"

int g_creativeTab = 0;
static float s_cScrollY = 0.0f;

void creativeRebuild() { CreativeItems::populate(); }
int  creativeCount()   { return CreativeItems::tabCount(g_creativeTab); }
const CreativeEntry* creativeEntry(int i) { return CreativeItems::at(g_creativeTab, i); }
bool creativeLocate(short id, short aux, int* tab, int* idx) {
    CreativeItems::populate();
    int fallbackTab = -1, fallbackIdx = -1;
    for (int t = 0; t < CREATIVE_TABS; t++) {
        int n = CreativeItems::tabCount(t);
        for (int i = 0; i < n; i++) {
            const CreativeEntry* e = CreativeItems::at(t, i);
            if (!e || e->id != id) continue;
            if (e->aux == aux || aux < 0) {
                if (tab) *tab = t;
                if (idx) *idx = i;
                return true;
            }
            if (fallbackTab < 0) { fallbackTab = t; fallbackIdx = i; }
        }
    }
    if (fallbackTab >= 0) {
        if (tab) *tab = fallbackTab;
        if (idx) *idx = fallbackIdx;
        return true;
    }
    return false;
}

bool invHeaderButton(MenuState& s, int i, float* x, float* w) {
    (void)s;
    if (i < 0 || i >= INV_BTN_COUNT) return false;
    if (!g_level.player) return false;
    if (i != INV_BTN_BACK && g_level.player->inventory->isCreative()) return false;
    if (x) *x = 0.0f;
    if (w) *w = 40.0f;
    return true;
}

static ItemInstance creativeTabIcon(int tab) {
    switch (tab) {
        case 1:  return ItemInstance(BLOCK_ROSE, 1, 0);
        case 2:  return ItemInstance(ITEM_SWORD_IRON, 1, 0);
        case 3:  return ItemInstance(ITEM_APPLE, 1, 0);
        default: return ItemInstance(BLOCK_BRICKS, 1, 0);
    }
}

static const char* creativeTabName(int tab) {
    switch (tab) {
        case 1:  return "Decoration Blocks";
        case 2:  return "Tools & Combat";
        case 3:  return "Foodstuffs";
        default: return "Building Blocks";
    }
}

// Pure Java 1.7.10 GuiContainerCreative (195x136 panel + 28x28 top category tabs + 9x5 grid + 9-slot hotbar)
static constexpr float JCR_W      = 195.0f;
static constexpr float JCR_H      = 136.0f;
static constexpr float JCR_TAB_W  =  28.0f;
static constexpr float JCR_TAB_H  =  28.0f;
static constexpr float JCR_PITCH  =  18.0f;
static constexpr float JCR_SLOT   =  16.0f;
static constexpr int   JCR_ROWS   =   5;

static_assert(JCR_W == 195.0f && JCR_H == 136.0f, "creative: Java GuiContainerCreative is 195x136");
static_assert(CREATIVE_COLS == 9, "creative: Java GuiContainerCreative grid is 9 columns wide");

static void creativeInventoryDraw(MenuState& s) {
    CreativeItems::populate();
    const int n = creativeCount();
    const int totalRows = (n + CREATIVE_COLS - 1) / CREATIVE_COLS;
    if (g_invCursor >= n) g_invCursor = (n > 0) ? (n - 1) : 0;
    if (g_invCursor < 0)  g_invCursor = 0;

    int maxScrollRows = totalRows - JCR_ROWS;
    if (maxScrollRows < 0) maxScrollRows = 0;
    int targetRow = (g_invCursor / CREATIVE_COLS) - (JCR_ROWS / 2);
    if (targetRow < 0) targetRow = 0;
    if (targetRow > maxScrollRows) targetRow = maxScrollRows;
    float targetY = (float)targetRow * JCR_PITCH;
    s_cScrollY += (targetY - s_cScrollY) * 0.35f;
    if (fabsf(targetY - s_cScrollY) < 0.3f) s_cScrollY = targetY;
    float maxScrollPx = (float)maxScrollRows * JCR_PITCH;
    if (s_cScrollY < 0.0f) s_cScrollY = 0.0f;
    if (s_cScrollY > maxScrollPx) s_cScrollY = maxScrollPx;

    const float px = floorf((480.0f - JCR_W) * 0.5f);
    const float py = floorf((272.0f - (JCR_H + 20.0f)) * 0.5f) + 14.0f; // 142, 72 -> top tabs 46..74, panel 72..208
    const float tabY = py - JCR_TAB_H + 4.0f;

    javaDrawWorldBackdrop();

    // 1. Draw unselected top Java tabs behind the panel
    for (int t = 0; t < CREATIVE_TABS; t++) {
        if (t == g_creativeTab) continue;
        float tx = px + (float)t * (JCR_TAB_W + 1.0f);
        javaDrawTab(tx, tabY, JCR_TAB_W, JCR_TAB_H, true, false);
        drawGuiItem(s.font, creativeTabIcon(t), tx + 6.0f, tabY + 7.0f, 16.0f, 0xFFCCCCCCu, false);
    }

    // 2. Main Java 195x136 #C6C6C6 beveled panel
    javaDrawPanel(px, py, JCR_W, JCR_H);

    // 3. Draw selected top Java tab seamlessly merged into the panel top edge
    {
        float tx = px + (float)g_creativeTab * (JCR_TAB_W + 1.0f);
        javaDrawTab(tx, tabY, JCR_TAB_W, JCR_TAB_H, true, true);
        drawGuiItem(s.font, creativeTabIcon(g_creativeTab), tx + 6.0f, tabY + 6.0f, 16.0f, WHITE, false);
    }

    // 4. Category caption in #404040 at (8, 6)
    if (s.haveFont) {
        fontDrawText(&s.font, px + 8.0f, py + 6.0f, creativeTabName(g_creativeTab), JAVA_COL_DARK_TEXT, 1.0f);
    }

    // 5. 9x5 recessed slot grid at (9, 18)
    const float gx0 = px + 9.0f;
    const float gy0 = py + 18.0f;
    const float gw  = (float)CREATIVE_COLS * JCR_PITCH;
    const float gh  = (float)JCR_ROWS * JCR_PITCH;

    for (int r = 0; r < JCR_ROWS; r++)
        for (int c = 0; c < CREATIVE_COLS; c++)
            javaDrawSlot(gx0 - 1.0f + (float)c * JCR_PITCH, gy0 - 1.0f + (float)r * JCR_PITCH);

    // Scissored scrollable items
    sceGuScissor((int)(gx0 - 1.0f), (int)(gy0 - 1.0f), (int)gw, (int)gh);
    const int firstRow = (int)(s_cScrollY / JCR_PITCH);
    const int lastRow  = firstRow + JCR_ROWS + 1;
    int iStart = firstRow * CREATIVE_COLS;
    if (iStart < 0) iStart = 0;
    int iEnd = (lastRow + 1) * CREATIVE_COLS;
    if (iEnd > n) iEnd = n;
    for (int i = iStart; i < iEnd; i++) {
        const CreativeEntry* e = creativeEntry(i);
        if (!e) continue;
        float ix = gx0 + (float)(i % CREATIVE_COLS) * JCR_PITCH;
        float iy = gy0 + (float)(i / CREATIVE_COLS) * JCR_PITCH - s_cScrollY;
        unsigned int tint = WHITE;
        if (g_invFlashTicks > 0 && i == g_invFlashCursor) {
            int gv = 255 - g_invFlashTicks * 15;
            if (gv < 0) gv = 0;
            tint = 0xFF000000u | (gv << 16) | (gv << 8) | gv;
        }
        ItemInstance it(e->id, e->count, e->aux);
        drawGuiItem(s.font, it, ix, iy, JCR_SLOT, tint, false);
    }

    // Cursor highlight inside scissored grid
    float curX = gx0, curY = gy0;
    if (n > 0) {
        curX = gx0 + (float)(g_invCursor % CREATIVE_COLS) * JCR_PITCH;
        curY = gy0 + (float)(g_invCursor / CREATIVE_COLS) * JCR_PITCH - s_cScrollY;
        javaDrawSlotHighlight(curX, curY, JCR_SLOT);
    }
    sceGuScissor(0, 0, 480, 272);

    // 6. Java scrollbar on right (175, 18), 12x90
    {
        float frac = (maxScrollPx > 0.0f) ? (s_cScrollY / maxScrollPx) : 0.0f;
        float thumbFrac = (totalRows > JCR_ROWS) ? ((float)JCR_ROWS / (float)totalRows) : 1.0f;
        javaDrawScrollbar(px + 175.0f, py + 17.0f, 12.0f, gh, frac, thumbFrac, maxScrollPx > 0.0f);
    }

    // 7. Bottom 9-slot live hotbar at (9, 112)
    Inventory* inv = g_level.player->inventory;
    for (int c = 0; c < 9; c++) {
        float hx = px + 9.0f + (float)c * JCR_PITCH;
        float hy = py + 112.0f;
        javaDrawSlot(hx - 1.0f, hy - 1.0f);
        ItemInstance* hi = inv->getLinked(c);
        if (hi && !hi->isNull()) {
            drawGuiItem(s.font, *hi, hx, hy, JCR_SLOT, WHITE, false);
        }
        if (c == inv->selected) {
            // Subtle marker on active hotbar slot
            guiFill(hx - 1.0f, hy + JCR_SLOT, JCR_PITCH, 1.0f, JAVA_COL_BTN_HOVER);
        }
    }

    // 8. Hovered creative item Java tooltip
    if (n > 0 && s.haveFont) {
        if (const CreativeEntry* e = creativeEntry(g_invCursor)) {
            const char* name = getBlockName(e->id, (unsigned char)e->aux);
            javaDrawTooltip(s.font, curX + 18.0f, curY, name, 1.0f);
        }
    }
}

// --- Survival Inventory (Java 1.7.10 176x166 pc_inventory.png) ---
static constexpr float PC_INV_S    = 1.0f;
static constexpr float PC_PITCH    = 18.0f;
static constexpr float PC_SLOT     = 16.0f;
static constexpr float PC_ARMOR_X  =  8.0f;
static constexpr float PC_ARMOR_Y0 =  8.0f;
static constexpr float PC_GRID_X   =  8.0f;
static constexpr float PC_GRID_Y0  = 84.0f;
static constexpr float PC_GRID_COLS = 9.0f;
static constexpr float PC_GRID_ROWS = 3.0f;
static constexpr float PC_HOTBAR_X =  8.0f;
static constexpr float PC_HOTBAR_Y = 142.0f;
static constexpr float PC_TITLE_X  = 86.0f;
static constexpr float PC_TITLE_Y  = 16.0f;

static constexpr float PC_MODEL_CX = 51.0f;
static constexpr float PC_MODEL_FEET = 75.0f;
static constexpr float PC_MODEL_TEX_PER_UNIT = 30.0f / 16.0f;

static const struct { float x, y, w, h; } PC_ARMOR_GHOST[4] = {
    { GA_SLOT_HELMET }, { GA_SLOT_CHESTPLATE },
    { GA_SLOT_LEGGINGS }, { GA_SLOT_BOOTS },
};

void inventoryDrawPc(MenuState& s) {
    if (!g_level.player || !s.havePcInv) return;
    Inventory* inv = g_level.player->inventory;
    LocalPlayer* pl = g_level.player;
    const float S  = PC_INV_S;
    const float pw = 176.0f * S, ph = 166.0f * S;
    const float px = floorf((480.0f - pw) * 0.5f);
    const float py = floorf((272.0f - ph) * 0.5f);

    javaDrawWorldBackdrop();
    textureBind(&s.pcInv);
    spriteDraw(&s.pcInv, px, py, pw, ph, GA_PC_INV, WHITE);

    // Player 3D preview inside black preview box
    {
        const float scale = PC_MODEL_TEX_PER_UNIT * S;
        playerModelRenderPreview(px + PC_MODEL_CX * S,
                                 py + PC_MODEL_FEET * S - 24.0f * scale,
                                 scale);
    }

    // 4 armor slots
    for (int i = 0; i < 4; i++) {
        const float ax = px + PC_ARMOR_X * S;
        const float ay = py + (PC_ARMOR_Y0 + (float)i * PC_PITCH) * S;
        ItemInstance* worn = pl->getArmor(i);
        textureBind(&s.guiAtlas);
        if (worn && !worn->isNull())
            drawGuiItem(s.font, *worn, ax, ay, PC_SLOT * S, WHITE, true);
        else if (s.haveGui)
            spriteDraw(&s.guiAtlas, ax, ay, PC_SLOT * S, PC_SLOT * S,
                       PC_ARMOR_GHOST[i].x, PC_ARMOR_GHOST[i].y,
                       PC_ARMOR_GHOST[i].w, PC_ARMOR_GHOST[i].h, WHITE);
    }

    // Main 3x9 inventory
    for (int r = 0; r < (int)PC_GRID_ROWS; r++)
        for (int c = 0; c < (int)PC_GRID_COLS; c++) {
            const int idx = r * (int)PC_GRID_COLS + c;
            if (idx >= Inventory::MAIN_SLOTS) continue;
            ItemInstance* it = inv->gridItem(idx);
            if (!it || it->isNull()) continue;
            textureBind(&s.guiAtlas);
            drawGuiItem(s.font, *it,
                        px + (PC_GRID_X + (float)c * PC_PITCH) * S,
                        py + (PC_GRID_Y0 + (float)r * PC_PITCH) * S,
                        PC_SLOT * S, WHITE, true);
        }

    // Hotbar 1x9 row
    for (int c = 0; c < (int)PC_GRID_COLS; c++) {
        const int idx = Inventory::HOTBAR_FIRST + c;
        if (idx >= inv->gridSize()) continue;
        ItemInstance* it = inv->gridItem(idx);
        if (!it || it->isNull()) continue;
        textureBind(&s.guiAtlas);
        drawGuiItem(s.font, *it,
                    px + (PC_HOTBAR_X + (float)c * PC_PITCH) * S,
                    py + PC_HOTBAR_Y * S,
                    PC_SLOT * S, WHITE, true);
    }

    // "Crafting" caption above 2x2 grid in Java #404040
    if (s.haveFont) {
        fontDrawText(&s.font, px + PC_TITLE_X * S, py + PC_TITLE_Y * S,
                     "Crafting", JAVA_COL_DARK_TEXT, S);
    }

    // Cursor highlight + Java dark purple item tooltip
    if (invnav::inRange(g_invCursor)) {
        float rx, ry;
        invnav::recessOrigin(g_invCursor, rx, ry);
        float itemX = px + (rx + 1.0f) * S;
        float itemY = py + (ry + 1.0f) * S;
        javaDrawSlotHighlight(itemX, itemY, PC_SLOT * S);
        if (s.haveFont) {
            ItemInstance* it = inv->gridItem(g_invCursor);
            if (it && !it->isNull()) {
                javaDrawTooltip(s.font, itemX + 18.0f, itemY,
                                getBlockName(it->id, (unsigned char)it->data), 1.0f);
            }
        }
    }

    // Quick-access Java buttons below or hint for 2x2 Crafting / Armor
    if (g_invHeaderSel >= 0 && s.haveFont) {
        const char* labels[3] = { "Back", "2x2 Craft", "Armor" };
        for (int i = 0; i < 3; i++) {
            float bx = px + (float)i * 60.0f;
            float by = py - 22.0f;
            bool hov = (g_invHeaderSel == i);
            javaDrawButton(bx, by, 56.0f, 18.0f, hov);
            javaDrawButtonLabel(s.font, bx, by, 56.0f, 18.0f, labels[i], hov);
        }
    }
}

void inventoryDraw(MenuState& s) {
    if (!g_level.player) return;
    if (g_level.player->inventory->isCreative()) { creativeInventoryDraw(s); return; }
    inventoryDrawPc(s);
}
