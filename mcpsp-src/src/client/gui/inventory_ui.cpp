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
#include "world/item/armor_item.h"
#include "world/item/crafting/recipes.h"
#include "platform/audio/sound.h"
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
        if (const CreativeEntry* e = creativeEntry(g_invCursor)) if (e->id > 0) {
            const char* name = getBlockName(e->id, (unsigned char)e->aux);
            javaDrawTooltip(s.font, curX + 18.0f, curY, name, 1.0f);
        }
    }
}

// --- Survival Inventory (Pure Java 1.7.10 single-page GuiInventory 176x166) ---
static constexpr float PC_INV_S    = 1.0f;
static constexpr float PC_PITCH    = 18.0f;
static constexpr float PC_SLOT     = 16.0f;
static constexpr float PC_ARMOR_X  =  8.0f;
static constexpr float PC_ARMOR_Y0 =  8.0f;
static constexpr float PC_CRAFT_X0 = 88.0f;
static constexpr float PC_CRAFT_Y0 = 26.0f;
static constexpr float PC_RES_X    = 144.0f;
static constexpr float PC_RES_Y    = 36.0f;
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

enum {
    SURV_ZONE_GRID = 0,   // 0..35 (main 3x9 + hotbar 1x9)
    SURV_ZONE_ARMOR,      // 0..3 (helmet..boots)
    SURV_ZONE_CRAFT,      // 0..3 (2x2 grid)
    SURV_ZONE_RESULT      // 2x2 craft output
};

static int          s_survZone    = SURV_ZONE_GRID;
static int          s_survArmor   = 0;
static int          s_survCraftR  = 0;
static int          s_survCraftC  = 0;
static ItemInstance s_survCraft[4];
static ItemInstance s_survResult;
static ItemInstance s_survCarried;

static void survGiveOrDrop(const ItemInstance& it) {
    if (it.isNull() || !g_level.player) return;
    ItemInstance copy(it);
    if (!g_level.player->inventory->add(copy))
        g_level.player->drop(new ItemInstance(copy));
}

static bool survCanStack(const ItemInstance& a, const ItemInstance& b) {
    if (a.isNull() || b.isNull()) return false;
    return a.id == b.id && a.data == b.data && a.getMaxStackSize() > 1;
}

static void survRefreshCraftResult() {
    s_survResult.setNull();
    Recipes* rs = Recipes::getInstance();
    if (!rs) return;
    const std::vector<Recipe*>& list = rs->getRecipes();
    for (unsigned int i = 0; i < list.size(); i++) {
        Recipe* r = list[i];
        if (!r) continue;
        if (r->getCraftingSize() > Recipe::SIZE_2X2) continue;
        if (r->matchesGrid(s_survCraft, 2)) {
            s_survResult = r->getResultItem();
            return;
        }
    }
}

static void survConsumeCraftOnce() {
    for (int i = 0; i < 4; i++) {
        if (s_survCraft[i].isNull()) continue;
        s_survCraft[i].count--;
        if (s_survCraft[i].count <= 0) s_survCraft[i].setNull();
    }
    survRefreshCraftResult();
}

static ItemInstance* survGridPtr(int idx) {
    if (!g_level.player || idx < 0 || idx >= Inventory::SURVIVAL_SLOTS) return nullptr;
    return g_level.player->inventory->gridItem(idx);
}

static void survSetGridSlot(int idx, const ItemInstance& val) {
    if (!g_level.player || idx < 0 || idx >= Inventory::SURVIVAL_SLOTS) return;
    int realSlot = idx + g_level.player->inventory->firstGridSlot();
    if (val.isNull() || val.count <= 0)
        g_level.player->inventory->clearSlot(realSlot);
    else
        g_level.player->inventory->setItem(realSlot, new ItemInstance(val));
}

static bool survArmorAccepts(int armorSlot, const ItemInstance& it) {
    if (it.isNull()) return false;
    Item* item = it.getItem();
    if (!item || !item->isArmor()) return false;
    return ((ArmorItem*)item)->getSlot() == armorSlot;
}

static void survClickGrid(int idx, bool rightClick) {
    ItemInstance cur;
    if (ItemInstance* p = survGridPtr(idx)) if (!p->isNull()) cur = *p;

    if (s_survCarried.isNull()) {
        if (cur.isNull()) return;
        if (!rightClick) {
            s_survCarried = cur;
            cur.setNull();
        } else {
            int half = (cur.count + 1) / 2;
            s_survCarried = ItemInstance(cur.id, (short)half, cur.data);
            cur.count -= (short)half;
            if (cur.count <= 0) cur.setNull();
        }
    } else {
        if (cur.isNull()) {
            if (!rightClick) {
                cur = s_survCarried;
                s_survCarried.setNull();
            } else {
                cur = ItemInstance(s_survCarried.id, 1, s_survCarried.data);
                s_survCarried.count--;
                if (s_survCarried.count <= 0) s_survCarried.setNull();
            }
        } else if (survCanStack(cur, s_survCarried)) {
            int space = cur.getMaxStackSize() - cur.count;
            if (space > 0) {
                int move = rightClick ? 1 : (s_survCarried.count < space ? s_survCarried.count : space);
                cur.count += (short)move;
                s_survCarried.count -= (short)move;
                if (s_survCarried.count <= 0) s_survCarried.setNull();
            }
        } else {
            ItemInstance tmp = cur;
            cur = s_survCarried;
            s_survCarried = tmp;
        }
    }
    survSetGridSlot(idx, cur);
    soundPlay("random.click", 1.0f, 1.0f);
}

static void survClickCraft(int idx, bool rightClick) {
    ItemInstance cur = s_survCraft[idx];
    if (s_survCarried.isNull()) {
        if (cur.isNull()) return;
        if (!rightClick) {
            s_survCarried = cur;
            cur.setNull();
        } else {
            int half = (cur.count + 1) / 2;
            s_survCarried = ItemInstance(cur.id, (short)half, cur.data);
            cur.count -= (short)half;
            if (cur.count <= 0) cur.setNull();
        }
    } else {
        if (cur.isNull()) {
            if (!rightClick) {
                cur = s_survCarried;
                s_survCarried.setNull();
            } else {
                cur = ItemInstance(s_survCarried.id, 1, s_survCarried.data);
                s_survCarried.count--;
                if (s_survCarried.count <= 0) s_survCarried.setNull();
            }
        } else if (survCanStack(cur, s_survCarried)) {
            int space = cur.getMaxStackSize() - cur.count;
            if (space > 0) {
                int move = rightClick ? 1 : (s_survCarried.count < space ? s_survCarried.count : space);
                cur.count += (short)move;
                s_survCarried.count -= (short)move;
                if (s_survCarried.count <= 0) s_survCarried.setNull();
            }
        } else {
            ItemInstance tmp = cur;
            cur = s_survCarried;
            s_survCarried = tmp;
        }
    }
    s_survCraft[idx] = cur;
    survRefreshCraftResult();
    soundPlay("random.click", 1.0f, 1.0f);
}

static void survClickArmor(int armorSlot) {
    if (!g_level.player) return;
    ItemInstance* worn = g_level.player->getArmor(armorSlot);
    ItemInstance cur = (worn && !worn->isNull()) ? *worn : ItemInstance();

    if (s_survCarried.isNull()) {
        if (cur.isNull()) return;
        s_survCarried = cur;
        g_level.player->setArmor(armorSlot, nullptr);
        soundPlay("random.click", 1.0f, 1.0f);
        return;
    }

    if (!survArmorAccepts(armorSlot, s_survCarried)) return;
    ItemInstance put = s_survCarried;
    if (cur.isNull()) s_survCarried.setNull();
    else              s_survCarried = cur;
    g_level.player->setArmor(armorSlot, &put);
    soundPlay("random.click", 1.0f, 1.0f);
}

static void survCraftOutput(bool craftAll) {
    survRefreshCraftResult();
    if (s_survResult.isNull()) return;
    if (craftAll) {
        for (int loops = 0; loops < 64 && !s_survResult.isNull(); loops++) {
            ItemInstance out(s_survResult);
            if (!g_level.player->inventory->add(out)) break;
            survConsumeCraftOnce();
        }
        soundPlay("random.pop2", 1.0f, 0.3f, SND_CAT_UI);
        return;
    }

    if (s_survCarried.isNull()) {
        s_survCarried = s_survResult;
        survConsumeCraftOnce();
        soundPlay("random.pop2", 1.0f, 0.3f, SND_CAT_UI);
    } else if (survCanStack(s_survCarried, s_survResult)) {
        if (s_survCarried.count + s_survResult.count <= s_survCarried.getMaxStackSize()) {
            s_survCarried.count += s_survResult.count;
            survConsumeCraftOnce();
            soundPlay("random.pop2", 1.0f, 0.3f, SND_CAT_UI);
        }
    }
}

static void survQuickMoveGrid(int idx) {
    if (!g_level.player) return;
    ItemInstance* p = survGridPtr(idx);
    if (!p || p->isNull()) return;
    ItemInstance cur(*p);

    // Quick-equip armor pieces straight into their worn slot
    Item* item = cur.getItem();
    if (item && item->isArmor()) {
        int slot = ((ArmorItem*)item)->getSlot();
        ItemInstance* worn = g_level.player->getArmor(slot);
        if (!worn || worn->isNull()) {
            g_level.player->setArmor(slot, &cur);
            survSetGridSlot(idx, ItemInstance());
            soundPlay("random.click", 1.0f, 1.0f);
            return;
        }
    }

    // Move between hotbar (27..35) and main grid (0..26)
    int start = (idx >= Inventory::HOTBAR_FIRST) ? 0 : Inventory::HOTBAR_FIRST;
    int end   = (idx >= Inventory::HOTBAR_FIRST) ? Inventory::MAIN_SLOTS : Inventory::SURVIVAL_SLOTS;
    for (int i = start; i < end && !cur.isNull(); i++) {
        ItemInstance* dst = survGridPtr(i);
        if (!dst || dst->isNull()) continue;
        if (survCanStack(*dst, cur)) {
            int space = dst->getMaxStackSize() - dst->count;
            if (space > 0) {
                int move = cur.count < space ? cur.count : space;
                ItemInstance next(*dst);
                next.count += (short)move;
                survSetGridSlot(i, next);
                cur.count -= (short)move;
                if (cur.count <= 0) cur.setNull();
            }
        }
    }
    for (int i = start; i < end && !cur.isNull(); i++) {
        ItemInstance* dst = survGridPtr(i);
        if (!dst || dst->isNull()) {
            survSetGridSlot(i, cur);
            cur.setNull();
            break;
        }
    }
    survSetGridSlot(idx, cur);
    soundPlay("random.click", 1.0f, 1.0f);
}

void inventorySurvivalOpen(bool focusCraft) {
    g_invHeaderSel = -1;
    s_survCarried.setNull();
    for (int i = 0; i < 4; i++) s_survCraft[i].setNull();
    s_survResult.setNull();
    if (focusCraft) {
        s_survZone = SURV_ZONE_CRAFT;
        s_survCraftR = 0;
        s_survCraftC = 0;
    } else {
        s_survZone = SURV_ZONE_GRID;
        if (g_level.player) {
            int tgt = g_level.player->inventory->selected;
            if (tgt < 0 || tgt >= Inventory::HOTBAR) tgt = 0;
            g_invCursor = Inventory::HOTBAR_FIRST + tgt;
        } else {
            g_invCursor = Inventory::HOTBAR_FIRST;
        }
    }
    g_invOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}

void inventorySurvivalClose(bool returnItems) {
    if (returnItems && g_level.player) {
        if (!s_survCarried.isNull()) {
            survGiveOrDrop(s_survCarried);
            s_survCarried.setNull();
        }
        for (int i = 0; i < 4; i++) {
            if (!s_survCraft[i].isNull()) {
                survGiveOrDrop(s_survCraft[i]);
                s_survCraft[i].setNull();
            }
        }
    } else {
        s_survCarried.setNull();
        for (int i = 0; i < 4; i++) s_survCraft[i].setNull();
    }
    s_survResult.setNull();
    g_invHeaderSel = -1;
    g_invOpen = false;
}

bool inventorySurvivalHasCarried() {
    return !s_survCarried.isNull();
}

static int s_survLastCol = 0;

void inventorySurvivalMove(int mvx, int mvy) {
    int prevSig = s_survZone * 1000 + s_survArmor * 100 + s_survCraftR * 20 + s_survCraftC * 10 + g_invCursor;
    if (s_survZone == SURV_ZONE_GRID) {
        if (!invnav::inRange(g_invCursor)) g_invCursor = 0;
        const int col = invnav::colOf(g_invCursor);
        const int row = invnav::rowOf(g_invCursor);
        if (mvx < 0 && col > 0) {
            g_invCursor--;
        } else if (mvx > 0 && col < invnav::COLS - 1) {
            g_invCursor++;
        } else if (mvy) {
            if (invnav::leavesGridUpwards(g_invCursor, mvy)) {
                s_survLastCol = col;
                if (col <= 2) {
                    s_survZone  = SURV_ZONE_ARMOR;
                    s_survArmor = 3;
                } else if (col <= 6) {
                    s_survZone   = SURV_ZONE_CRAFT;
                    s_survCraftR = 1;
                    s_survCraftC = (col <= 4) ? 0 : 1;
                } else {
                    s_survZone = SURV_ZONE_RESULT;
                }
            } else if (mvy < 0 && row > 0) {
                g_invCursor = invnav::move(g_invCursor, 0, -1);
            } else if (mvy > 0 && row < invnav::MAIN_ROWS) {
                g_invCursor = invnav::move(g_invCursor, 0, 1);
            }
        }
    } else if (s_survZone == SURV_ZONE_ARMOR) {
        if (mvy < 0 && s_survArmor > 0) s_survArmor--;
        else if (mvy > 0) {
            if (s_survArmor < 3) s_survArmor++;
            else {
                s_survZone  = SURV_ZONE_GRID;
                g_invCursor = (s_survLastCol <= 2) ? s_survLastCol : 0;
            }
        } else if (mvx > 0) {
            s_survZone   = SURV_ZONE_CRAFT;
            s_survCraftR = (s_survArmor <= 1) ? 0 : 1;
            s_survCraftC = 0;
        }
        // Left at Armor stays clamped on Armor (never teleports to Result on far right)
    } else if (s_survZone == SURV_ZONE_CRAFT) {
        if (mvx < 0) {
            if (s_survCraftC > 0) s_survCraftC--;
            else {
                s_survZone  = SURV_ZONE_ARMOR;
                s_survArmor = (s_survCraftR == 0) ? 1 : 2;
            }
        } else if (mvx > 0) {
            if (s_survCraftC == 0) s_survCraftC++;
            else s_survZone = SURV_ZONE_RESULT;
        } else if (mvy < 0 && s_survCraftR > 0) {
            s_survCraftR--;
        } else if (mvy > 0) {
            if (s_survCraftR == 0) s_survCraftR++;
            else {
                s_survZone  = SURV_ZONE_GRID;
                g_invCursor = (s_survCraftC == 0) ? 4 : 5;
            }
        }
    } else { // SURV_ZONE_RESULT
        if (mvx < 0) {
            s_survZone   = SURV_ZONE_CRAFT;
            s_survCraftR = 0;
            s_survCraftC = 1;
        } else if (mvy > 0) {
            s_survZone  = SURV_ZONE_GRID;
            g_invCursor = (s_survLastCol >= 7 && s_survLastCol <= 8) ? s_survLastCol : 7;
        }
        // Right at Result stays clamped on Result (never teleports to Armor on far left)
    }
    int nextSig = s_survZone * 1000 + s_survArmor * 100 + s_survCraftR * 20 + s_survCraftC * 10 + g_invCursor;
    if (nextSig != prevSig) soundPlay("random.click", 1.0f, 1.0f);
}

void inventorySurvivalHandleInput(unsigned int pressed) {
    if (!g_level.player) { inventorySurvivalClose(false); return; }

    if (pressed & PSP_CTRL_CROSS) {
        if (s_survZone == SURV_ZONE_GRID)        survClickGrid(g_invCursor, false);
        else if (s_survZone == SURV_ZONE_ARMOR)  survClickArmor(s_survArmor);
        else if (s_survZone == SURV_ZONE_CRAFT)  survClickCraft(s_survCraftR * 2 + s_survCraftC, false);
        else                                     survCraftOutput(false);
    } else if (pressed & PSP_CTRL_SQUARE) {
        if (s_survZone == SURV_ZONE_GRID)        survClickGrid(g_invCursor, true);
        else if (s_survZone == SURV_ZONE_ARMOR)  survClickArmor(s_survArmor);
        else if (s_survZone == SURV_ZONE_CRAFT)  survClickCraft(s_survCraftR * 2 + s_survCraftC, true);
        else                                     survCraftOutput(false);
    } else if (pressed & PSP_CTRL_TRIANGLE) {
        if (s_survZone == SURV_ZONE_GRID) {
            survQuickMoveGrid(g_invCursor);
        } else if (s_survZone == SURV_ZONE_ARMOR) {
            ItemInstance* worn = g_level.player->getArmor(s_survArmor);
            if (worn && !worn->isNull()) {
                ItemInstance copy(*worn);
                if (g_level.player->inventory->add(copy)) {
                    g_level.player->setArmor(s_survArmor, nullptr);
                    soundPlay("random.click", 1.0f, 1.0f);
                }
            }
        } else if (s_survZone == SURV_ZONE_CRAFT) {
            int ci = s_survCraftR * 2 + s_survCraftC;
            if (!s_survCraft[ci].isNull()) {
                ItemInstance copy(s_survCraft[ci]);
                if (g_level.player->inventory->add(copy)) s_survCraft[ci].setNull();
                else                                    s_survCraft[ci] = copy;
                survRefreshCraftResult();
                soundPlay("random.click", 1.0f, 1.0f);
            }
        } else {
            survCraftOutput(true);
        }
    }

    if (pressed & PSP_CTRL_CIRCLE) {
        inventorySurvivalClose(true);
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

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

    // 2x2 Crafting grid slots + result slot
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < 2; c++) {
            const int ci = r * 2 + c;
            if (s_survCraft[ci].isNull()) continue;
            textureBind(&s.guiAtlas);
            drawGuiItem(s.font, s_survCraft[ci],
                        px + (PC_CRAFT_X0 + (float)c * PC_PITCH) * S,
                        py + (PC_CRAFT_Y0 + (float)r * PC_PITCH) * S,
                        PC_SLOT * S, WHITE, true);
        }
    }
    if (!s_survResult.isNull()) {
        textureBind(&s.guiAtlas);
        drawGuiItem(s.font, s_survResult,
                    px + PC_RES_X * S, py + PC_RES_Y * S,
                    PC_SLOT * S, WHITE, true);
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

    // Cursor position + hovered item lookup across all 4 zones on the single page
    float curX = px + PC_GRID_X * S;
    float curY = py + PC_GRID_Y0 * S;
    const ItemInstance* hovered = nullptr;

    if (s_survZone == SURV_ZONE_ARMOR) {
        curX = px + PC_ARMOR_X * S;
        curY = py + (PC_ARMOR_Y0 + (float)s_survArmor * PC_PITCH) * S;
        ItemInstance* w = pl->getArmor(s_survArmor);
        if (w && !w->isNull()) hovered = w;
    } else if (s_survZone == SURV_ZONE_CRAFT) {
        curX = px + (PC_CRAFT_X0 + (float)s_survCraftC * PC_PITCH) * S;
        curY = py + (PC_CRAFT_Y0 + (float)s_survCraftR * PC_PITCH) * S;
        int ci = s_survCraftR * 2 + s_survCraftC;
        if (!s_survCraft[ci].isNull()) hovered = &s_survCraft[ci];
    } else if (s_survZone == SURV_ZONE_RESULT) {
        curX = px + PC_RES_X * S;
        curY = py + PC_RES_Y * S;
        if (!s_survResult.isNull()) hovered = &s_survResult;
    } else if (invnav::inRange(g_invCursor)) {
        float rx, ry;
        invnav::recessOrigin(g_invCursor, rx, ry);
        curX = px + (rx + 1.0f) * S;
        curY = py + (ry + 1.0f) * S;
        ItemInstance* it = inv->gridItem(g_invCursor);
        if (it && !it->isNull()) hovered = it;
    }

    javaDrawSlotHighlight(curX, curY, PC_SLOT * S);

    if (!s_survCarried.isNull()) {
        textureBind(&s.guiAtlas);
        drawGuiItem(s.font, s_survCarried, curX + 4.0f, curY - 4.0f, PC_SLOT * S, WHITE, s.haveFont);
    } else if (hovered && s.haveFont) {
        javaDrawItemTooltip(s.font, curX + 18.0f, curY, hovered,
                            getBlockName(hovered->id, (unsigned char)hovered->data), 1.0f);
    }
}

void inventoryDraw(MenuState& s) {
    if (!g_level.player) return;
    if (g_level.player->inventory->isCreative()) { creativeInventoryDraw(s); return; }
    inventoryDrawPc(s);
}
