
#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <algorithm>

#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "client/gui/hud.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "world/item/crafting/recipes.h"
#include "world/level/tile/material.h"
#include "world/item/item.h"
#include "world/item/bucket_item.h"
#include "world/level/level.h"
#include "world/entity/item_entity.h"
#include "world/entity/local_player.h"
#include "gpu/gui_atlas.h"

extern Level g_level;

bool g_craftOpen = false;
bool g_uiParentIsInventory = false;

// ---------------------------------------------------------------------------
// Layout invariants for the crafting screen. (The shared panel/hint rules are
// the PANEL_* asserts in menu.h; these are this screen's own edges.)
//
// What this screen is: a RECIPE BROWSER, not Java's GuiCrafting container. It
// lists every craftable result grouped by category, and CROSS crafts the
// selected one straight out of the player's inventory. It draws no 3x3 or 2x2
// grid, no result slot, and no player inventory/hotbar -- it never loads
// textures/gui/container/crafting_table.png at all. The Java reference numbers
// are recorded at the bottom of this comment for whoever converts it into a
// real container screen, but they are not what the code below draws.
//
// The bug that was here: the four category tabs were laid out at
//     by = 6 + i * (1 + catH)                     // catH = 30 units
// so the fourth tab ended at 6 + 3*31 + 30 = 129 units = 258px. The button-hint
// row starts at UI_HINTS_Y = 255, so 3px of tab art were painted UNDER the
// hints -- the same class of failure menu.h's PANEL_FITS_ABOVE_HINTS guards
// against for the inventory panel. The column now starts at 3 instead of 6, so
// it ends at 126 units = 252px: the 1-unit inter-tab gap is preserved and the
// whole column clears the hint row by 3px.
// ---------------------------------------------------------------------------
static constexpr float CRAFT_TAB_X0  = 6.0f;
static constexpr float CRAFT_TAB_Y0  = 3.0f;
static constexpr float CRAFT_TAB_H   = (136.0f - 16.0f) / 4.0f;         // 30 units
static constexpr float CRAFT_TAB_GAP = 1.0f;
static constexpr float CRAFT_TAB_END =
    (CRAFT_TAB_Y0 + 3.0f * (CRAFT_TAB_GAP + CRAFT_TAB_H) + CRAFT_TAB_H) * UI_SCALE;
static_assert(CRAFT_TAB_END <= UI_HINTS_Y,
              "crafting category tabs would overlap the button-hint row");

// Recipe pane: 116 units tall at y=8, drawn with a 2-unit nine-patch border, so
// its bottom edge lands at 126 units = 252px -- also clear of the hint row.
static constexpr float CRAFT_PANE_Y0  = 8.0f;
static constexpr float CRAFT_PANE_H   = 136.0f - 20.0f;                 // 116 units
static constexpr float CRAFT_PANE_END =
    (CRAFT_PANE_Y0 - 2.0f + CRAFT_PANE_H + 4.0f) * UI_SCALE;
static_assert(CRAFT_PANE_END <= UI_HINTS_Y,
              "crafting recipe pane would overlap the button-hint row");

// The recipe pane's geometry is derived from the tab column:
//     paneX = CRAFT_TAB_X0 + CRAFT_TAB_H + 6      (one tab width plus a gap)
//     paneW = 240 - paneX - 100                   (reserve the right-hand column)
// so a change to either tab constant silently resizes the pane. Pin the two
// properties that matter: the pane has to stay right of the tab column, and it has
// to stay on the 480px screen.
static constexpr float CRAFT_PANE_X = CRAFT_TAB_X0 + CRAFT_TAB_H + 6.0f;
static constexpr float CRAFT_PANE_W = 240.0f - CRAFT_PANE_X - 100.0f;
static_assert(CRAFT_PANE_X > CRAFT_TAB_X0 + CRAFT_TAB_H,
              "crafting: the recipe pane would overlap the category tab column");
static_assert(CRAFT_PANE_W >= 40.0f,
              "crafting: the recipe pane is too narrow to show a name and an icon");
static_assert((CRAFT_PANE_X + CRAFT_PANE_W) * UI_SCALE <= 480.0f,
              "crafting: the recipe pane would run off the right of the screen");
// The row pitch must leave room for the 8-unit name cell plus its shadow.
static constexpr float CRAFT_ROW_H = 22.0f;
static_assert(CRAFT_ROW_H >= 8.0f * 2.0f + 2.0f,
              "crafting: a recipe row is too short for the name it draws");

// The right-hand column: the Craft button, and the item description wrapped
// underneath it.  Both used to be literals inside renderContent(), which left the
// column's bottom edge unconstrained -- the category tab and pane asserts above
// say nothing about it.  They are file-scope now so the bound below reads the
// same definition the renderer draws with (the screen_create.cpp pattern).
static constexpr float CRAFT_BTN_X = 240.0f - 100.0f + (100.0f - 88.0f) / 2.0f - 1.0f;
static constexpr float CRAFT_BTN_Y = 20.0f;
static constexpr float CRAFT_BTN_W = 88.0f;
static constexpr float CRAFT_BTN_H = 62.0f;
static constexpr float CRAFT_DESC_GAP = 4.0f;
static constexpr float CRAFT_DESC_X = CRAFT_BTN_X;
// Top of the description block, in frame pixels.
static constexpr float CRAFT_DESC_TOP = (CRAFT_BTN_Y + CRAFT_BTN_H + CRAFT_DESC_GAP) * UI_SCALE;
// fontDrawTextWrapped() steps by font->lineHeight * scale, and the font's
// lineHeight is 10 (src/gpu/font.cpp), drawn here at scale 1.0.
static constexpr float CRAFT_DESC_LINE_H = 10.0f;
// A description line inks 8*scale rows plus the shadow's floor(scale).
static constexpr float CRAFT_DESC_INK = 8.0f + 1.0f;
// The description is drawn with fontDrawTextWrapped(), which does NOT clip, so
// nothing else bounds it.  Measured over every string getBlockDescription() can
// return (125 of them), the longest wraps to 6 lines at craftW * 1.5 = 132 raw
// units; this pins the room the column needs for that worst case, so moving the
// button down or growing it fails the build instead of putting the last line
// under the button-hint row.
static constexpr int CRAFT_DESC_WORST_LINES = 6;
static_assert(CRAFT_DESC_TOP
                  + (CRAFT_DESC_WORST_LINES - 1) * CRAFT_DESC_LINE_H + CRAFT_DESC_INK
                  <= UI_HINTS_Y,
              "crafting: the item description would overlap the button-hint row");
// The description column must stay on the right of the recipe pane and on screen:
// it is drawn unclipped at craftW * 1.5 raw units wide.
static_assert(CRAFT_DESC_X * UI_SCALE + CRAFT_BTN_W * 1.5f <= 480.0f,
              "crafting: the item description would run off the right of the screen");

// Reference geometry, measured pixel by pixel from the real 1.7.10 art in
// shared/client.jar.zip. Two figures that get copied around are wrong, so both
// the quoted value and the measured one are recorded here.
//   textures/gui/container/crafting_table.png -- 176x166, and the task brief's
//   figures are right:
//     3x3 grid   slot interiors (16x16) at (30,17) (48,17) (66,17), pitch 18
//     result     recess interior (26x26) at (119,30); Java's item origin for it
//                is (124,35), i.e. the 16x16 item sits centred in the recess
//     inventory  3 rows x 9 at (8,84), pitch 18
//     hotbar     9 slots at (8,142), pitch 18
//   textures/gui/container/inventory.png -- 256x256 canvas, 176x166 of content,
//   and its top-left 176x166 is byte-identical to data/images/gui/pc_inventory.png
//   (the crop the game actually loads):
//     2x2 craft  recess interiors measured at (88,26) (106,26) (88,44) (106,44)
//                -- (87,25) is the 1px bevel; the 16x16 interior starts at 88,26,
//                and an item drawn at the bevel origin lands 1 texel up-left.
//     result     recess interior (26x26) at (131,23); item origin (144,36).
// The (98,18)/(154,28) pair usually quoted for the 2x2 are Java's
// ContainerPlayer slot xDisplayPosition values, not texture coordinates. The
// 1.7.10 art paints those recesses 10 texels to the left and 8 down from them,
// so inventory_ui.cpp now draws the 2x2 at (88,26)/(106,26)/(88,44)/(106,44)
// and the result at (144,36), which is what the recesses actually measure.
// ---------------------------------------------------------------------------

static const unsigned int rgbActive         = 0xFFF0F0F0u;
static const unsigned int rgbInactive       = 0xC0635558u;
static const unsigned int rgbInactiveShadow = 0xC0AAAAAAu;

struct ReqItem {
    ItemInstance item;
    int has;
    bool enough() const { return has >= item.count; }
};

struct CraftItem {
    ItemInstance item;
    Recipe*      recipe;
    std::string  sortText;
    int          inventoryCount;
    ReqItem      needed[4];
    int          nNeeded;
    bool         canCraft;
};

static std::vector<CraftItem> s_items;
static std::vector<int>       s_cat[4];
static int  s_curCat = 0;
static int  s_cursor = 0;
static int  s_focus  = 1;
static float s_scrollY = 0.0f;
static int  s_pressAnim = 0;

static const int kCatBits[4] = { ItemCategory::Structures, ItemCategory::Tools,
                                 ItemCategory::FoodArmor,  ItemCategory::Decorations };

static bool isStonecutterItem(const ItemInstance& ins) {
    if (ins.id <= 0 || ins.id >= 256) return false;

    if (ins.id == BLOCK_LAPIS_BLOCK || ins.id == BLOCK_FURNACE ||
        ins.id == BLOCK_STONECUTTER) return false;
    if (ins.id == BLOCK_SLAB && ins.data == 2 ) return false;
    const Material& m = materialOf((unsigned char)ins.id);
    return &m == &Material::stone || &m == &Material::sand;
}

static const char* stonecutterGroup(const ItemInstance& r) {
    int mat = (r.id == BLOCK_SLAB || r.id == BLOCK_DOUBLE_SLAB)
            ? (r.data & DSLAB_MAT_MASK) : -1;
    switch (r.id) {
        case BLOCK_STONE: case BLOCK_STONE_BRICKS: case BLOCK_STAIRS_STONE_BRICK:
            return "1 ";

        case BLOCK_COBBLESTONE: case BLOCK_MOSSY_COBBLE: case BLOCK_STAIRS_COBBLESTONE:
        case BLOCK_COBBLE_WALL:
            return "2 ";
        case BLOCK_SANDSTONE: case BLOCK_STAIRS_SANDSTONE:
            return "3 ";
        case BLOCK_QUARTZ_BLOCK: case BLOCK_STAIRS_QUARTZ:
            return "4 ";
        case BLOCK_BRICKS: case BLOCK_STAIRS_BRICK:
            return "5 ";
        case BLOCK_NETHER_BRICK: case BLOCK_STAIRS_NETHER_BRICK:
            return "6 ";
        default: break;
    }
    switch (mat) {
        case DSLAB_STONE: case DSLAB_SMOOTHBRICK: return "1 ";
        case DSLAB_COBBLE:                        return "2 ";
        case DSLAB_SAND:                          return "3 ";
        case DSLAB_QUARTZ:                        return "4 ";
        case DSLAB_BRICK:                         return "5 ";
        default:                                  return "9 ";
    }
}

static const char* workbenchGroup(const ItemInstance& r) {
    if (r.id == ITEM_BONEMEAL) return "ZDye ";

    if (r.id >= 256) return "";
    const unsigned char id = (unsigned char)r.id;

    if (isCarpet(id))       return "Carpet ";
    if (id == BLOCK_WOOL)   return "Wool ";
    if (isStairs(id))       return "Stairs ";
    if (isSlab(id))         return "Slab ";
    if (id == BLOCK_PLANKS) return "Planks ";
    return "";
}

static CraftItem* currentItem() {
    if (s_cursor < 0 || s_cursor >= (int)s_cat[s_curCat].size()) return nullptr;
    return &s_items[s_cat[s_curCat][s_cursor]];
}

static int selectedRecipe() {
    return (s_cursor >= 0 && s_cursor < (int)s_cat[s_curCat].size())
         ? s_cat[s_curCat][s_cursor] : -1;
}

static void resortRecipes() {
    int selected = selectedRecipe();
    for (int c = 0; c < 4; ++c) {
        std::vector<int>& v = s_cat[c];
        std::stable_sort(v.begin(), v.end(), [](int a, int b) {
            const CraftItem& x = s_items[a];
            const CraftItem& y = s_items[b];
            if (x.canCraft != y.canCraft) return x.canCraft;
            return x.sortText < y.sortText;
        });
    }
    if (selected >= 0)
        for (unsigned int i = 0; i < s_cat[s_curCat].size(); ++i)
            if (s_cat[s_curCat][i] == selected) { s_cursor = (int)i; break; }
}

static void recheckRecipes() {
    ItemPack ip;
    for (int i = g_level.player->inventory->firstGridSlot();
         i < g_level.player->inventory->getContainerSize(); ++i) {
        ItemInstance* it = g_level.player->inventory->getItem(i);
        if (it && !it->isNull())
            ip.add(ItemPack::getIdForItemInstance(it), it->count);
    }

    for (unsigned int c = 0; c < s_items.size(); ++c) {
        CraftItem& ci = s_items[c];
        ci.nNeeded = 0;
        ci.canCraft = true;
        ci.inventoryCount = ip.getCount(ItemPack::getIdForItemInstance(&ci.item));

        std::vector<ItemInstance> pack = ci.recipe->getItemPack().getItemInstances();
        for (unsigned int j = 0; j < pack.size() && ci.nNeeded < 4; ++j) {
            ItemInstance& jtem = pack[j];
            int has;
            if (!Recipe::isAnyAuxValue(&jtem) && jtem.data == Recipe::ANY_AUX_VALUE) {

                has = 0;
                for (short aux = 0; aux < 16; ++aux) {
                    ItemInstance t(jtem.id, 1, aux);
                    has += ip.getCount(ItemPack::getIdForItemInstance(&t));
                }
            } else {
                has = ip.getCount(ItemPack::getIdForItemInstance(&jtem));
            }
            ReqItem& req = ci.needed[ci.nNeeded++];
            req.item = jtem;
            req.has  = has;
            if (!req.enough()) ci.canCraft = false;
        }
    }
    resortRecipes();
}

static void craftSelectedItem() {
    CraftItem* ci = currentItem();
    if (!ci || !ci->canCraft) return;

    ItemInstance result = ci->item;
    for (int i = 0; i < ci->nNeeded; ++i) {
        ItemInstance toRemove = ci->needed[i].item;
        if (toRemove.id == BLOCK_SANDSTONE && toRemove.data == Recipe::ANY_AUX_VALUE) {
            toRemove.data = 0;
            toRemove.count = (short)g_level.player->inventory->removeResource(toRemove, true);
            toRemove.data = Recipe::ANY_AUX_VALUE;
        }
        if (toRemove.count > 0) g_level.player->inventory->removeResource(toRemove);

        if (toRemove.id == ITEM_BUCKET && toRemove.data != BUCKET_EMPTY && toRemove.count > 0)
        {   ItemInstance back(ITEM_BUCKET, toRemove.count, BUCKET_EMPTY);
            if (!g_level.player->inventory->add(back)) g_level.player->drop(new ItemInstance(back)); }
    }

    ItemInstance res(result.id, result.count, result.data);

    if (!g_level.player->inventory->add(res)) g_level.player->drop(new ItemInstance(res));
    soundPlay("random.click", 1.0f, 1.0f);
    s_pressAnim = 8;
    recheckRecipes();
}

static int s_craftSize   = Recipe::SIZE_2X2;
static int s_filterMode  = CRAFT_WORKBENCH;
static int numCategories() { return (s_filterMode == CRAFT_STONECUTTER) ? 1 : 4; }

bool craftHasCategories() { return numCategories() > 1; }

void craftOpen(int craftingSize, int filterMode) {
    s_craftSize = craftingSize;
    s_filterMode = filterMode;
    s_items.clear();
    for (int i = 0; i < 4; ++i) s_cat[i].clear();

    const std::vector<Recipe*>& rs = Recipes::getInstance()->getRecipes();
    for (unsigned int i = 0; i < rs.size(); ++i) {
        Recipe* r = rs[i];
        if (r->getCraftingSize() > s_craftSize) continue;
        ItemInstance res = r->getResultItem();
        if (s_filterMode == CRAFT_STONECUTTER ? !isStonecutterItem(res)
                                              :  isStonecutterItem(res)) continue;
        Item* item = res.getItem();
        if (!item || item->category < 0) continue;

        CraftItem ci;
        ci.item = res;
        ci.recipe = r;
        ci.inventoryCount = 0;
        ci.nNeeded = 0;
        ci.canCraft = false;

        const char* name = getBlockName(res.id, (unsigned char)res.data);
        ci.sortText = std::string(s_filterMode == CRAFT_STONECUTTER
                                  ? stonecutterGroup(res) : workbenchGroup(res)) + name;

        s_items.push_back(ci);
        int idx = (int)s_items.size() - 1;
        for (int c = 0; c < 4; ++c)
            if (item->category & kCatBits[c]) s_cat[c].push_back(idx);
    }

    s_curCat = 0; s_cursor = -1;
    recheckRecipes();
    s_cursor = 0; s_focus = 1; s_scrollY = 0.0f;
    g_craftOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}
struct CraftScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void CraftScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int ) {
    (void)s;

    if (!g_level.player) { g_craftOpen = false; g_uiParentIsInventory = false; return; }

    if (g_level.player->hurtTime > 0) { g_craftOpen = false; g_uiParentIsInventory = false; return; }

    const int beforeSel   = selectedRecipe();
    const int beforeFocus = s_focus;
    const int beforeCat   = s_curCat;

    s_focus = 1;

    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        int n = numCategories();
        s_curCat += (pressed & PSP_CTRL_LTRIGGER) ? -1 : 1;
        if (s_curCat < 0) s_curCat = n - 1; else if (s_curCat >= n) s_curCat = 0;
        s_cursor = 0; s_scrollY = 0;
    }
    const int rows = (int)s_cat[s_curCat].size();
    if ((pressed & PSP_CTRL_UP)   && s_cursor > 0)        s_cursor--;
    if ((pressed & PSP_CTRL_DOWN) && s_cursor + 1 < rows) s_cursor++;
    if (pressed & PSP_CTRL_CROSS) craftSelectedItem();

    if (beforeFocus != s_focus || beforeCat != s_curCat || beforeSel != selectedRecipe())
        soundPlay("random.click", 1.0f, 1.0f);

    if (pressed & PSP_CTRL_CIRCLE) {
        g_craftOpen = false;

        if (g_uiParentIsInventory) { g_uiParentIsInventory = false; g_invOpen = true; }
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

void CraftScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    drawNinePatch(s, GA_SS_WINDOW_X, GA_SS_WINDOW_Y, 16, 16, 4, 0, 0, VW, VH);
}

void CraftScreen::renderContent(MenuState& s) {
    Font& font = s.font; bool haveFont = s.haveFont;
    if (!g_level.player) return;

    sceGuDisable(GU_DEPTH_TEST);

    // Category tabs down the left edge. The 1-unit inter-tab gap is kept, and
    // the column starts 3 units higher so the fourth tab ends at 252px instead
    // of 258px and stops running under the button-hint row at y=255. See the
    // static_asserts at the top of this file.
    const float catH = CRAFT_TAB_H;
    for (int i = 0; i < numCategories(); ++i) {
        float bx = CRAFT_TAB_X0, by = CRAFT_TAB_Y0 + i * (CRAFT_TAB_GAP + catH);
        bool sel = (s_curCat == i);
        int icon = (s_filterMode == CRAFT_STONECUTTER) ? 5 : i;

        drawNinePatch(s, GA_SS_SLOT_X + (sel ? 0.0f : 8.0f), GA_SS_SLOT_Y, 8, 8, 2, bx, by, catH, catH);

        if (s.haveGui) {
            unsigned int tint = WHITE;
            const float sz = 24.0f, off = (catH - sz) / 2.0f;
            textureBind(&s.guiAtlas);
            spriteDraw(&s.guiAtlas, G(bx + off), G(by + off), G(sz), G(sz),
                       GA_SS_CRAFTICONS_X + 24.0f * (icon / 2), GA_SS_CRAFTICONS_Y + (icon & 1) * 24.0f, 24, 24, tint);
        }
    }

    // Pane sits one tab-width plus a gap to the right of the tab column; with
    // the border it ends at 252px, clear of the hint row at 255.
    const float paneX = CRAFT_PANE_X;
    const float paneY = CRAFT_PANE_Y0;
    const float paneW = CRAFT_PANE_W;
    const float paneH = CRAFT_PANE_H;
    drawNinePatch(s, GA_SS_PANE_X, GA_SS_PANE_Y, 8, 8, 2, paneX - 2, paneY - 2, paneW + 4, paneH + 4);

    const float RowH = CRAFT_ROW_H;
    const int   n = (int)s_cat[s_curCat].size();
    const int   visRows = (int)(paneH / RowH);

    {
        int maxScroll = n - visRows; if (maxScroll < 0) maxScroll = 0;
        int scrollRow = s_cursor - visRows / 2; if (scrollRow < 0) scrollRow = 0;
        if (scrollRow > maxScroll) scrollRow = maxScroll;
        float target = scrollRow * RowH;
        s_scrollY += (target - s_scrollY) * 0.35f;
        if (s_scrollY < 0.3f && target == 0.0f) s_scrollY = 0.0f;
    }

    sceGuScissor((int)G(paneX), (int)G(paneY), (int)G(paneW), (int)G(paneH));
    for (int i = 0; i < n; ++i) {
        float ry = paneY + i * RowH - s_scrollY;
        if (ry < paneY - RowH || ry > paneY + paneH) continue;
        CraftItem& ci = s_items[s_cat[s_curCat][i]];
        bool sel = (i == s_cursor);

        drawNinePatch(s, GA_SS_ROW_X + (sel ? 8.0f : 0.0f), GA_SS_ROW_Y, 8, 8, 2, paneX, ry, paneW, RowH);

        if (haveFont) {
            const char* name = getBlockName(ci.item.id, (unsigned char)(ci.item.data < 0 ? 0 : ci.item.data));

            const float ns = 2.0f;
            const float nw = G(paneW - 22.0f) / ns;

            fontDrawTextClipped(&font, G(paneX + 2), G(ry + 5), name,
                                ci.canCraft ? rgbActive : rgbInactive, ns, nw);
        }

        short aux = ci.item.data < 0 ? 0 : ci.item.data;
        unsigned int tint = ci.canCraft ? WHITE : 0xFF808080u;
        drawBlockIcon(ci.item.id, (unsigned char)aux, G(paneX + paneW - 18.0f), G(ry + 3), G(16), tint);

        if (haveFont) {
            char buf[16];
            snprintf(buf, sizeof(buf), "%d", ci.inventoryCount);

            const float ts = 1.0f;
            float tw = fontTextWidth(&font, buf) * ts;
            fontDrawTextShadow(&font, G(paneX + paneW - 2.0f) - tw, G(ry + RowH - 7.0f), buf,
                               ci.canCraft ? rgbActive : rgbInactive, ts);
        }
    }

    guiFillGradient(G(paneX), G(paneY), G(paneW), G(14), 0xBB000000u, 0x00000000u);
    guiFillGradient(G(paneX), G(paneY + paneH - 14.0f), G(paneW), G(14), 0x00000000u, 0xBB000000u);
    sceGuScissor(0, 0, 480, 272);

    guiScrollbar(G(paneX + paneW + 2.0f), G(paneY), G(2.0f), G(paneH),
                 G(n * RowH), G(s_scrollY));

    const float craftW = CRAFT_BTN_W, craftH = CRAFT_BTN_H;
    const float craftX = CRAFT_BTN_X;
    const float craftY = CRAFT_BTN_Y;
    CraftItem* cur = currentItem();

    drawNinePatch(s, GA_SS_CRAFTBTN_X + (s_pressAnim > 0 ? 8.0f : 0.0f), GA_SS_CRAFTBTN_Y, 8, 67, 2, craftX, craftY, craftW, craftH);
    if (s_pressAnim > 0) s_pressAnim--;

    if (cur && haveFont) {

        const float slotW = craftW / 2.0f, slotH = craftH / 2.0f;
        const float slotBx = craftX + slotW / 2.0f - 8.0f;
        const float slotBy = craftY + slotH / 2.0f - 9.0f;
        for (int i = 0; i < cur->nNeeded; ++i) {
            ReqItem& req = cur->needed[i];
            float xx = slotBx + slotW * (i % 2);
            float yy = slotBy + slotH * (i / 2);
            short aux = req.item.data < 0 ? 0 : req.item.data;
            drawBlockIcon(req.item.id, (unsigned char)aux, G(xx), G(yy), G(16),
                          req.enough() ? WHITE : 0xFF707070u);
            char buf[16];
            snprintf(buf, sizeof(buf), "%d/%d", req.has, (int)req.item.count);

            const float ts = 1.0f;
            fontDrawTextShadow(&font, G(xx), G(yy + 17), buf,
                               req.enough() ? rgbActive : rgbInactive, ts);
        }

        const char* desc = getBlockDescription(cur->item.id, (unsigned char)(cur->item.data < 0 ? 0 : cur->item.data));

        const float descScale = 1.0f;
        fontDrawTextWrapped(&font, G(craftX), G(craftY + craftH + CRAFT_DESC_GAP), desc,
                            rgbActive, descScale, craftW * 1.5f);
        (void)rgbInactiveShadow;
    }

    if (!cur && haveFont) {
        const char* lbl = "Craft";
        float lw = fontTextWidth(&font, lbl) * UI_SCALE;
        fontDrawTextShadow(&font, G(craftX) + (G(craftW) - lw) / 2.0f,
                           G(craftY + craftH / 2.0f - 4.0f), lbl, rgbInactive, UI_SCALE);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static CraftScreen s_craftScreen;
Screen& craftScreen() { return s_craftScreen; }
