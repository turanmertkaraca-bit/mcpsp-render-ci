#include "client/gui/inventory_ui.h"
#include "client/gui/inventory_nav.h"
#include "client/gui/hud.h"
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

// All GUI scale comes from the single global in hud.cpp (see hud.h).
#define HUD_S   g_guiScale

static void drawItemFrame(float x, float y, float w, float h) {
    const float BORDER_PX = 2.0f * HUD_S;
    const float b1 = BORDER_PX * 0.5f;
    const float b2 = BORDER_PX;
    const float b3 = BORDER_PX * 1.5f;

    const unsigned int BLACK  = 0xFF000000u;
    const unsigned int TOP2   = 0xFF6B7077u, BOT2  = 0xFF2A2729u;
    const unsigned int L2_T   = 0xFF434249u, L2_B  = 0xFF605E69u;
    const unsigned int R2_T   = 0xFF353136u, R2_B  = 0xFF4C464Eu;
    const unsigned int MID_T  = 0xFF51545Du, MID_B = 0xFF747885u;
    const unsigned int SHADOW = 0x4029211Eu;

    guiFill(x, y, w, b1, BLACK);
    guiFill(x, y + h - b1, w, b1, BLACK);
    guiFill(x, y, b1, h, BLACK);
    guiFill(x + w - b1, y, b1, h, BLACK);

    float o = b1;
    guiFill(x + o, y + o, w - 2 * o, b2, TOP2);
    guiFill(x + o, y + h - o - b2, w - 2 * o, b2, BOT2);
    guiFillGradient(x + o, y + o, b2, h - 2 * o, L2_T, L2_B);
    guiFillGradient(x + w - o - b2, y + o, b2, h - 2 * o, R2_T, R2_B);

    o = b1 + b2;
    guiFill(x + o, y + o, w - 2 * o, b3, MID_T);
    guiFill(x + o, y + h - o - b3, w - 2 * o, b3, MID_B);
    guiFillGradient(x + o, y + o, b3, h - 2 * o, MID_T, MID_B);
    guiFillGradient(x + w - o - b3, y + o, b3, h - 2 * o, MID_T, MID_B);

    o = b1 + b2 + b3;
    guiFill(x + o, y + o, w - 2 * o, b1, BLACK);
    guiFill(x + o, y + h - o - b1, w - 2 * o, b1, BLACK);
    guiFill(x + o, y + o, b1, h - 2 * o, BLACK);
    guiFill(x + w - o - b1, y + o, b1, h - 2 * o, BLACK);
    guiFill(x + o + b1, y + o + b1, w - 2 * (o + b1), b1, SHADOW);
}

static const float INV_BTN_H = 15.0f;
static const float INV_BTN_Y = (HEADER_H - INV_BTN_H) / 2.0f;

static const char* invHeaderLabel(int i) {
    return i == INV_BTN_BACK ? "Back" : i == INV_BTN_CRAFT ? "Craft" : "Armor";
}

bool invHeaderButton(MenuState& s, int i, float* x, float* w) {
    if (i < 0 || i >= INV_BTN_COUNT) return false;
    if (!g_level.player) return false;

    if (i != INV_BTN_BACK && g_level.player->inventory->isCreative()) return false;
    if (!x) return true;

    float bw[INV_BTN_COUNT];
    for (int k = 0; k < INV_BTN_COUNT; k++) {
        float tw = s.haveFont ? fontTextWidth(&s.font, invHeaderLabel(k)) + 8.0f : 30.0f;
        bw[k] = tw < 30.0f ? 30.0f : tw;
    }
    float armorX = VW - bw[INV_BTN_ARMOR] - 4.0f;
    *x = i == INV_BTN_BACK  ? 4.0f
       : i == INV_BTN_ARMOR ? armorX
                            : armorX - bw[INV_BTN_CRAFT] - 4.0f;
    if (w) *w = bw[i];
    return true;
}

static void invHeaderTitleGap(MenuState& s, float* gx, float* gw) {
    float x, w, left = 0.0f, right = VW;
    if (invHeaderButton(s, INV_BTN_BACK, &x, &w)) left = x + w;
    if (invHeaderButton(s, INV_BTN_CRAFT, &x, &w) ||
        invHeaderButton(s, INV_BTN_ARMOR, &x, &w)) right = x;
    *gx = left + 2.0f;
    *gw = right - left - 4.0f;
}

// Creative inventory layout (GUI units; UI_SCALE pixels each).  This is the
// Pocket-Edition-shaped panel, not Java's 195x136 GuiContainerCreative, so the
// tab column is on the LEFT instead of the right and the grid is 7 columns
// wide.  What matters is that it is internally consistent:
//
//    +----+---------------------------------+
//    |    |                                 |
//    | ta |        item grid (7 x 3)       | S   S = scrollbar, in the right
//    | bs |                                 |     gutter, only when it scrolls
//    +----+---------------------------------+
//         |  <name of the selected tab>     |   caption row
//         +---------------------------------+
//
// The tab strip is 3 units wider than the gap it leaves: unselected tabs are
// drawn BEFORE the panel so their inner edge tucks behind it, and the selected
// tab is drawn LAST so it sits in front -- that difference, plus the tint, is
// what marks the current tab.
static constexpr float CB       = 22.0f;
static constexpr float CPAD     = 2.0f;
static constexpr float CPANEL_X = CB + 2.0f;
static constexpr float CPANEL_W = 240.0f - 4.0f - CB;
static constexpr float CPANEL_Y = 2.0f;
// Centred in the space ABOVE the button-hint row (UI_HINTS_Y = 255px), not
// pinned to the very top.  At y=2 with the old 111-unit height the panel spanned
// 4..226px and left a 33px dead band under it while sitting 4px off the top,
// which reads as a panel that failed to centre.  This height gives CPANE_TOP
// margin above the grid, four whole rows, then the same margin below the
// caption: 4 + 4*26 + 3 + 8 + 4 = 123 units = 246px, i.e. 4..250.
static constexpr float CTAB_X   = CPANEL_X - CB + 3.0f;

static constexpr float CCELL    = 26.0f;
static constexpr float CPANE_W  = CCELL * CREATIVE_COLS;
static constexpr float CGUT     = ((CPANEL_W - 14.0f) - CPANE_W) / 2.0f;

// The pane must show WHOLE rows.  CPANE_H used to be CPANEL_H - 16 = 95, which
// is 3.65 cells: the fourth row was drawn 65% tall and the scissor cut its
// icons in half, so the bottom edge of the grid looked torn.  Snap to whole
// rows, then lay grid + caption out with equal margins top and bottom.
static constexpr float CPANE_TOP = 4.0f;
static constexpr float CCELL_GAP = 3.0f;   // grid bottom -> caption top
static constexpr int   CVIS_ROWS = 4;
static constexpr float CPANE_H   = CVIS_ROWS * CCELL;
static constexpr float CPANEL_H  = CPANE_TOP + CPANE_H + CCELL_GAP + 8.0f + CPANE_TOP;

static constexpr float CPANE_X  = CGUT + CPANEL_X + 7.0f;
static constexpr float CPANE_Y  = CPANEL_Y + CPANE_TOP;

// Caption top, in GUI units.  An 8px glyph cell drawn at UI_SCALE is 8 GUI
// units tall, so the caption occupies [CTITLE_Y, CTITLE_Y + 8).
static constexpr float CTITLE_Y  = CPANE_Y + CPANE_H + CCELL_GAP;

static constexpr float CINSET   = (CCELL - 16.0f) / 2.0f;

// Matches every other scrollbar in the port (2.0 GUI units = 4 whole pixels);
// 2.3333 left the right edge between pixel centres.
static constexpr float CSCROLL_W = 2.0f;

static_assert(CGUT >= 0.0f, "CREATIVE_COLS columns of 26 do not fit the panel");
static_assert(CPANE_X + CPANE_W + CGUT <= CPANEL_X + CPANEL_W, "creative grid overflows the panel");
static_assert(CVIS_ROWS >= 1, "the creative grid shows no whole row");
static_assert(CPANE_Y + CPANE_H <= CPANEL_Y + CPANEL_H, "the creative grid overflows the panel");
static_assert((CPANEL_Y + CPANEL_H) * UI_SCALE <= UI_HINTS_Y,
              "the creative panel would be drawn over the button-hint row");
static_assert(CPANE_TOP == (CPANEL_Y + CPANEL_H) - (CTITLE_Y + 8.0f),
              "the creative content is not vertically centred in its panel");
static_assert(CTITLE_Y + 8.0f <= CPANEL_Y + CPANEL_H - 3.0f,
              "the tab caption would run into the panel's bottom border");
static_assert(CPANE_X + CPANE_W + 1.0f + CSCROLL_W <= CPANEL_X + CPANEL_W,
              "the creative scrollbar sticks out of the panel");
static_assert(CINSET == (float)(int)CINSET, "the item inset is off the pixel grid");

// Tab strip: 4 buttons of CB, CPAD apart, centred vertically on the panel and
// snapped to whole GUI units so each 16px icon lands on an even pixel.
static constexpr float CTAB_RUN = CREATIVE_TABS * CB + (CREATIVE_TABS - 1) * CPAD;
static constexpr float CTAB_TOP = CPANEL_Y + (float)(int)((CPANEL_H - CTAB_RUN) / 2.0f);
static_assert(CTAB_RUN <= CPANEL_H, "the 4 tabs do not fit in the panel's height");
static_assert(CTAB_TOP == (float)(int)CTAB_TOP, "the tab strip is off the pixel grid");

static_assert(CTAB_RUN + 2.0f * CPAD <= CPANEL_H,
              "the tab stack has no clear margin against the panel's top and bottom");
static_assert(CTAB_TOP + CTAB_RUN <= CPANEL_Y + CPANEL_H,
              "the bottom tab overflows the panel");

static float ctabY(int i) {
    return CTAB_TOP + (CREATIVE_TABS - 1 - i) * (CB + CPAD);
}

static constexpr float CICON    = 16.0f;

static constexpr float CICON_OFF = (CB - CICON) / 2.0f;

static_assert(CTAB_X + CICON_OFF + CICON <= CPANEL_X,
              "the tab icon runs under the panel -- an unselected tab would show it clipped");

int  g_creativeTab = 0;
static float s_cScrollY = 0.0f;

static inline float alignPx(float guiUnits) {
    return std::floor(guiUnits * UI_SCALE) / UI_SCALE;
}

void creativeRebuild() { CreativeItems::populate(); }
int  creativeCount()   { return CreativeItems::tabCount(g_creativeTab); }

const CreativeEntry* creativeEntry(int i) { return CreativeItems::at(g_creativeTab, i); }

bool creativeLocate(short id, short aux, int* tab, int* idx) {
    for (int t = 0; t < CREATIVE_TABS; t++)
        for (int k = 0; k < CreativeItems::tabCount(t); k++) {
            const CreativeEntry* e = CreativeItems::at(t, k);
            if (e && e->id == id && e->aux == aux) { *tab = t; *idx = k; return true; }
        }
    return false;
}

static ItemInstance creativeTabIcon(int tab) {
    // g_creativeTab is 0-based, and CreativeItems assigns (item.cpp's kTab table):
    //   index 0 = tab 1, building blocks      index 2 = tab 3, tools & combat
    //   index 1 = tab 2, decoration/utility   index 3 = tab 4, food & farming
    // GuiContainerCreative draws no text on its tabs, so an icon-only tab is
    // correct; creativeTabName() below supplies the caption.
    // Every icon is a real, non-blank cell of the gui_blocks atlas (verified by
    // cropping the cell and counting opaque pixels: bricks=6, bookshelf=60,
    // iron sword=42, wheat seeds=78 -- 434..672 opaque pixels each).
    switch (tab) {
        case 1:  return ItemInstance(BLOCK_BOOKSHELF, 1, 0);
        case 2:  return ItemInstance(ITEM_SWORD_IRON, 1, 0);
        case 3:  return ItemInstance(ITEM_SEEDS_WHEAT, 1, 0);
        default: return ItemInstance(BLOCK_BRICKS, 1, 0);
    }
}

// The four tabs are icon-only (as in Java), so the caption under the grid names
// whichever one is selected.  Without it nothing on screen tells a new player
// that L/R (or Square/Triangle) even changes what the grid contains.
static const char* creativeTabName(int tab) {
    switch (tab) {
        case 1:  return "Decoration";
        case 2:  return "Tools";
        case 3:  return "Food";
        default: return "Building Blocks";
    }
}

static void creativeTabButton(MenuState& s, int i, bool sel) {
    const float by = ctabY(i);
    drawNinePatch(s, GA_SS_TABBTN, 3, CTAB_X, by, CB, CB, 3, sel ? 0xFFFFFFFFu : 0xFFBFBFBFu);
    ItemInstance icon = creativeTabIcon(i);
    drawGuiItem(s.font, icon, G(CTAB_X + CICON_OFF), G(by + CICON_OFF),
                G(CICON), sel ? 0xFFFFFFFFu : 0xFFB3B3B3u, false);
}

static void creativeInventoryDraw(MenuState& s) {
    CreativeItems::populate();

    const int n       = creativeCount();
    const int rows    = (n + CREATIVE_COLS - 1) / CREATIVE_COLS;
    // CPANE_H is an exact multiple of CCELL by construction, so this is the
    // number of rows the grid can actually show without clipping one.
    const int visRows = CVIS_ROWS;

    if (g_invCursor >= n) g_invCursor = n > 0 ? n - 1 : 0;

    {
        int maxScroll = rows - visRows; if (maxScroll < 0) maxScroll = 0;
        int scrollRow = g_invCursor / CREATIVE_COLS - visRows / 2; if (scrollRow < 0) scrollRow = 0;
        if (scrollRow > maxScroll) scrollRow = maxScroll;
        const float target = scrollRow * CCELL;
        s_cScrollY += (target - s_cScrollY) * 0.35f;
        if (std::fabs(target - s_cScrollY) < 0.3f) s_cScrollY = target;
        // Hard clamp.  The smoothing above can leave s_cScrollY a fraction past
        // the end for a frame or two (and a tab change can leave it far past
        // the new tab's end), which exposed blank cells below the last row.
        const float maxScrollY = (float)maxScroll * CCELL;
        if (s_cScrollY < 0.0f)          s_cScrollY = 0.0f;
        if (s_cScrollY > maxScrollY)    s_cScrollY = maxScrollY;
    }

    guiFill(0, 0, 480, 272, 0x66000000u);

    // Unselected tabs first: the panel covers their inner 3 units, so the tab
    // that is drawn last (the selected one, below) visibly protrudes further
    // than the rest.  That, plus the brighter tint, is the selected marker.
    for (int i = 0; i < CREATIVE_TABS; i++)
        if (i != g_creativeTab) creativeTabButton(s, i, false);

    drawNinePatch(s, GA_SS_PANEL, 3, CPANEL_X, CPANEL_Y, CPANEL_W, CPANEL_H, 3);

    // Recessed well behind the item grid.  Its rect is derived from the panel's
    // own inner face (3 units of border) so it can never paint over the border:
    // it runs the full inner width and from the top border to the panel bottom,
    // giving the grid and the caption one dark plate instead of a floating band.
    guiFill(G(CPANEL_X + 3.0f), G(CPANEL_Y + 3.0f),
            G(CPANEL_W - 6.0f), G(CPANEL_H - 6.0f), 0xFF333333u);

    const int firstRow = (int)(s_cScrollY / CCELL) - 1 < 0 ? 0 : (int)(s_cScrollY / CCELL) - 1;
    const int lastRow  = (int)((s_cScrollY + CPANE_H) / CCELL) + 1;
    int iStart = firstRow * CREATIVE_COLS, iEnd = (lastRow + 1) * CREATIVE_COLS;
    if (iEnd > n) iEnd = n;

    sceGuScissor((int)G(CPANE_X), (int)G(CPANE_Y), (int)G(CPANE_W), (int)G(CPANE_H) + 1);
    textureBind(&s.guiAtlas);
    for (int i = iStart; i < iEnd; i++)
        spriteDraw(&s.guiAtlas, G(CPANE_X + (i % CREATIVE_COLS) * CCELL),
                   G(CPANE_Y + (i / CREATIVE_COLS) * CCELL - s_cScrollY),
                   G(CCELL), G(CCELL), GA_SLOT_BG, 0xFFFFFFFFu);
    for (int i = iStart; i < iEnd; i++) {
        const CreativeEntry* e = creativeEntry(i);
        if (!e) continue;
        const float cx = CPANE_X + (i % CREATIVE_COLS) * CCELL;
        const float cy = CPANE_Y + (i / CREATIVE_COLS) * CCELL - s_cScrollY;
        unsigned int tint = 0xFFFFFFFFu;
        if (g_invFlashTicks > 0 && i == g_invFlashCursor) {
            int gv = 255 - g_invFlashTicks * 15; if (gv < 0) gv = 0;
            tint = 0xFF000000u | (gv << 16) | (gv << 8) | gv;
        }
        // Creative entries are single items: no stack count is drawn (Java's
        // GuiContainerCreative does not draw one either).  drawGuiItem's
        // durability bar is inert here because every creative entry carries
        // aux 0 or a block variant, never item damage.
        ItemInstance it(e->id, e->count, e->aux);
        drawGuiItem(s.font, it, G(alignPx(cx + CINSET)), G(alignPx(cy + CINSET)),
                    G(16), tint, false);
    }
    sceGuScissor(0, 0, 480, 272);

    // Cursor: a 1-GUI-unit (2px) white outline on the cell, the same mark the
    // PC/survival screen now uses.  GA_SEL_FRAME is a 24x24 sprite with a 4px
    // border; stretched to a 26-unit cell (x2.5) that border becomes a 10px
    // bright ring that reads as a heavy greenish box rather than a cursor, and
    // its upscaling is not on the pixel grid.  Four guiFill edges are exact.
    if (s.haveGui && n > 0) {
        const float fx = CPANE_X + (g_invCursor % CREATIVE_COLS) * CCELL;
        const float fy = CPANE_Y + (g_invCursor / CREATIVE_COLS) * CCELL - s_cScrollY;
        const float fw = CCELL, fh = CCELL, FT = 1.0f;   // 1 GUI unit = 2px
        const unsigned int FRAME = 0xFFFFFFFFu;
        sceGuScissor((int)G(CPANE_X), (int)G(CPANE_Y), (int)G(CPANE_W), (int)G(CPANE_H) + 1);
        guiFill(G(fx),           G(fy),           G(fw), G(FT),  FRAME);  // top
        guiFill(G(fx),           G(fy + fh - FT), G(fw), G(FT),  FRAME);  // bottom
        guiFill(G(fx),           G(fy),           G(FT), G(fh),  FRAME);  // left
        guiFill(G(fx + fw - FT), G(fy),           G(FT), G(fh),  FRAME);  // right
        sceGuScissor(0, 0, 480, 272);
        textureBind(&s.guiAtlas);
    }

    // Scrollbar.  guiScrollbar() works in PIXELS: its 'scroll' is divided by
    // (contentH - h), so both the content height and the scroll offset must be
    // pixels.  Every argument below therefore goes through G(); feeding it a
    // raw GUI-unit offset would leave the thumb stuck at half track whenever the
    // list was fully scrolled.
    if (rows > visRows)
        guiScrollbar(G(CPANE_X + CPANE_W + 1.0f), G(CPANE_Y), G(CSCROLL_W), G(CPANE_H),
                     G(rows * CCELL), G(s_cScrollY));

    creativeTabButton(s, g_creativeTab, true);

    // Caption: the tabs are icon-only, so name the selected one under the grid.
    if (s.haveFont) {
        const char* name = creativeTabName(g_creativeTab);
        const float tw = (float)fontTextWidth(&s.font, name) * UI_SCALE;
        const float cx = G(CPANEL_X) + (G(CPANEL_W) - tw) * 0.5f;
        fontDrawTextShadow(&s.font, std::floor(cx), G(CTITLE_Y),
                           name, 0xFFFFFFFFu, UI_SCALE);
    }

}

void inventoryDrawPc(MenuState& s);

void inventoryDraw(MenuState& s) {
    if (!g_level.player) return;
    if (g_level.player->inventory->isCreative()) { creativeInventoryDraw(s); return; }
    inventoryDrawPc(s);
    return;

    const int   cols   = INV_COLS;
    const int   By = 6, ItemSize = 32, BlockBorder = 4, clipBottom = 0;
    const int   rows   = 1 + (g_level.player->inventory->gridSize() - 1) / cols;
    const float realW  = (float)(cols * ItemSize);
    const float realBx = (240.0f - realW) * 0.5f;
    const float paneX = realBx, paneY = 24.0f + By;
    const float paneW = realW,  paneH = 136.0f - By - By - 20.0f - 24.0f;

    const int visRows = (int)(paneH - clipBottom) / ItemSize;
    int curRow = g_invCursor / cols;
    int maxScroll = rows - visRows; if (maxScroll < 0) maxScroll = 0;
    int scrollRow = curRow - visRows / 2; if (scrollRow < 0) scrollRow = 0;
    if (scrollRow > maxScroll) scrollRow = maxScroll;

    const float targetScrollY = (float)(scrollRow * ItemSize);
    static float scrollY = 0.0f;
    scrollY += (targetScrollY - scrollY) * 0.35f;
    if (fabsf(targetScrollY - scrollY) < 0.3f) scrollY = targetScrollY;

    guiFill(0, 0, 480, 272, 0x66000000u);

    guiFill(G(paneX - realBx - 1), G(paneY - 4), G(paneW + 2 * realBx + 2),
            G(paneH + 8), 0xFF333333u);

    drawHeaderBar(s, true);

    sceGuScissor((int)G(paneX), (int)G(paneY), (int)G(paneW), (int)G(paneH - clipBottom) + 1);

    int firstRow = (int)floorf(scrollY / (float)ItemSize) - 1; if (firstRow < 0) firstRow = 0;
    int lastRow  = (int)floorf((scrollY + paneH) / (float)ItemSize) + 1;
    int iStart = firstRow * cols;
    int iEnd   = (lastRow + 1) * cols; if (iEnd > g_level.player->inventory->gridSize()) iEnd = g_level.player->inventory->gridSize();

    textureBind(&s.guiAtlas);
    for (int i = iStart; i < iEnd; i++) {
        float cx = paneX + (i % cols) * ItemSize;
        float cy = paneY + (i / cols) * ItemSize - scrollY;
        spriteDraw(&s.guiAtlas, G(cx), G(cy), G(ItemSize), G(ItemSize), GA_SLOT_BG, 0xFFFFFFFFu);
    }
    for (int i = iStart; i < iEnd; i++) {
        ItemInstance* it = g_level.player->inventory->gridItem(i);
        if (!it) continue;
        float cx = paneX + (i % cols) * ItemSize;
        float cy = paneY + (i / cols) * ItemSize - scrollY;
        unsigned int iconTint = 0xFFFFFFFFu;
        if (g_invFlashTicks > 0 && i == g_invFlashCursor) {
            int gv = 255 - g_invFlashTicks * 15;
            if (gv < 0) gv = 0;
            iconTint = 0xFF000000u | (gv << 16) | (gv << 8) | gv;
        }
        drawGuiItem(s.font, *it, G(cx + BlockBorder + 4), G(cy + BlockBorder + 4), G(16),
                    iconTint, !g_level.player->inventory->isCreative());
    }
    sceGuScissor(0, 0, 480, 272);

    if (s.haveGui && g_invHeaderSel < 0) {
        float cx = paneX + (g_invCursor % cols) * ItemSize;
        float cy = paneY + (g_invCursor / cols) * ItemSize - scrollY;
        textureBind(&s.guiAtlas);
        sceGuScissor(0, (int)G(paneY) - 2, 480, (int)G(paneH) + 7);
        spriteDraw(&s.guiAtlas, G(cx - 2), G(cy - 2), G(ItemSize + 4), G(ItemSize + 5), GA_SEL_FRAME, 0xFFFFFFFFu);
        sceGuScissor(0, 0, 480, 272);
    }

    {
        const float gx = G(paneX - realBx - 1), gw = G(paneW + 2 * realBx + 2), fade = G(16);

        guiFillGradient(gx, G(paneY) - 2.0f, gw, fade + 2.0f, 0x99000000u, 0x00000000u);
        guiFillGradient(gx, G(paneY + paneH) - fade, gw, fade + 2.0f, 0x00000000u, 0x99000000u);
    }

    if (rows > visRows) {
        static int fadeTimer = 0;
        static float scrollAlpha = 0.0f;
        if (fabsf(targetScrollY - scrollY) > 0.01f) {
            fadeTimer = 45;
            scrollAlpha += 0.33f;
            if (scrollAlpha > 1.0f) scrollAlpha = 1.0f;
        } else {
            if (fadeTimer > 0) fadeTimer--;
            else if (scrollAlpha > 0.0f) {
                scrollAlpha -= 0.10f;
                if (scrollAlpha < 0.0f) scrollAlpha = 0.0f;
            }
        }

        guiScrollbar(G(paneX + paneW) + G(2.0f), G(paneY), G(2.0f), G(paneH - clipBottom),
                     G(rows * ItemSize), G(scrollY),
                     (unsigned int)(scrollAlpha * 255.0f));
    }

    drawItemFrame(0, G(paneY - By), 480, G(paneH + 2 * By));

    float gapX, gapW;
    invHeaderTitleGap(s, &gapX, &gapW);
    drawHeaderTitle(s, "Select blocks", 0xFFFFFFFFu, gapX, gapW);

    for (int i = 0; i < INV_BTN_COUNT; i++) {
        float bx, bw;
        if (!invHeaderButton(s, i, &bx, &bw)) continue;
        bool sel = (g_invHeaderSel == i);
        guiTButton(s, bx, INV_BTN_Y, bw, INV_BTN_H, sel, MENU_BEVEL);
        guiTButtonLabel(s, bx, INV_BTN_Y, bw, INV_BTN_H, invHeaderLabel(i), sel, true);
    }
}

// ---------------------------------------------------------------------------
// PC (Java Edition) style player inventory.
//
// Draws the real Java textures/gui/container/inventory.png panel (cropped to its
// native 176x166) at 1.7.10's own slot layout.  These are the coordinates
// ContainerPlayer hands to its Slot objects, and they are confirmed against the
// art itself: flood-filling the 16x16 (139,139,139) slot interiors in
// data/images/gui/pc_inventory.png -- which is pixel-identical to the jar's
// inventory.png crop -- returns exactly
//   armour  (8,8) (8,26) (8,44) (8,62)        2x2 craft (88,26) (106,26) (88,44) (106,44)
//   result  (144,36)                          main 3x9 (8,84) pitch 18, hotbar (8,142)
// so every item is rendered on its recess.  (The old constants said 98,18 /
// 154,28 -- that is the 1.12+ panel layout, which does not match this art.)
//
// Scale: Java draws this panel 1:1 at 480x272 (ScaledResolution gives guiScale 1),
// so 1.0 is the authentic PC layout and it is what this uses.
//
// It must NOT follow g_guiScale. Two hard constraints force 1.0:
//   * height: 166 * 2 = 332px, which does not fit the 272px screen at all;
//   * the button-hint row starts at UI_HINTS_Y = 255, and 166 tall centred puts
//     the panel bottom at 219, clear of it. At 1.5x the bottom was 260 and the
//     "Crafting"/"Armour" hints were drawn underneath the panel.
// 1.0 is also an integer, so the font stays crisp.
#define PC_INV_S 1.0f

static constexpr float PC_CRAFT_X[2] = {  88.0f, 106.0f };
static constexpr float PC_CRAFT_Y[2] = {  26.0f,  44.0f };
static constexpr float PC_CRAFT_RESULT_X = 144.0f;
static constexpr float PC_CRAFT_RESULT_Y =  36.0f;
static constexpr float PC_ARMOR_X    =   8.0f;
static constexpr float PC_ARMOR_Y0   =   8.0f;
static constexpr float PC_GRID_X     =   8.0f;
static constexpr float PC_GRID_Y0    =  84.0f;
static constexpr float PC_GRID_COLS  =   9.0f;
static constexpr float PC_GRID_ROWS  =   3.0f;
static constexpr float PC_HOTBAR_X   =   8.0f;
static constexpr float PC_HOTBAR_Y   = 142.0f;
static constexpr float PC_SLOT       =  16.0f;
static constexpr float PC_PITCH      =  18.0f;

// The recesses in the art are 18x18 with a 16x16 interior, i.e. a 2px gutter.
static_assert(PC_PITCH - PC_SLOT == 2.0f, "PC slot gutter must stay the art's 2px");
static_assert(PC_ARMOR_Y0 + 3 * PC_PITCH + PC_SLOT < PC_GRID_Y0,
              "the armour column would run into the main inventory grid");
static_assert(PC_CRAFT_X[1] + PC_SLOT < PC_CRAFT_RESULT_X,
              "the 2x2 craft grid would run into the result slot");
static_assert(PC_GRID_X + (PC_GRID_COLS - 1) * PC_PITCH + PC_SLOT <= 176.0f,
              "the main inventory grid overflows the 176 wide panel");
static_assert(PC_HOTBAR_Y + PC_SLOT <= 166.0f,
              "the hotbar row overflows the 166 tall panel");

// Player-preview geometry in panel texels, straight out of Java's GuiInventory:
//   drawEntityOnScreen(guiLeft + 51, guiTop + 75, 30, 0, 0, thePlayer)
// i.e. the feet sit on panel texel (51,75) and the entity is drawn at 30 px per
// block, with the player renderer's own 0.9375 scale on top.  One model unit is
// 1/16 block, so 30/16 * 0.9375 = 1.7578 panel texels per unit and the figure
// spans exactly 32 units (hat top .. feet) = 56.25 texels, which lands inside
// the panel art's black preview rect at (26,8)-(78,78).
static constexpr float PC_MODEL_CX    =  51.0f;
static constexpr float PC_MODEL_FEET  =  75.0f;
static constexpr float PC_MODEL_UNITS =  32.0f;   // model units, hat-top .. feet
static constexpr float PC_MODEL_TEX_PER_UNIT = (30.0f / 16.0f) * 0.9375f;
// The black rect in the panel art that Java stands the player in (verified by
// flood fill: 52 x 70 starting at texel (26,8)).
static constexpr float PC_MODEL_BOX_X0 =  26.0f, PC_MODEL_BOX_X1 =  78.0f;
static constexpr float PC_MODEL_BOX_Y0 =   8.0f, PC_MODEL_BOX_Y1 =  78.0f;

// "Inventory" caption, in panel texels.  1.7.10 cannot put it at the top-left
// corner -- the helmet recess owns (7,7)-(24,24) and the black preview rect owns
// (26,8)-(78,78) -- so it goes in the empty band above the 2x2 craft grid, whose
// recesses begin at y=25.  A 8px glyph cell at y=16 inks rows 16..23: clear.
static constexpr float PC_TITLE_X = 88.0f;
static constexpr float PC_TITLE_Y = 16.0f;
static_assert(PC_TITLE_Y >= 7.0f + 8.0f && PC_TITLE_Y + 8.0f <= 25.0f,
              "the inventory caption would collide with a slot recess");
static_assert(PC_TITLE_X > PC_MODEL_BOX_X1,
              "the inventory caption would be drawn over the model preview box");
// Arms reach +-5 model units, the hat top is 8 units above the torso origin.
static_assert(PC_MODEL_CX - 5.0f * PC_MODEL_TEX_PER_UNIT > PC_MODEL_BOX_X0 &&
              PC_MODEL_CX + 5.0f * PC_MODEL_TEX_PER_UNIT < PC_MODEL_BOX_X1,
              "the player model is wider than the panel's preview box");
static_assert(PC_MODEL_FEET - PC_MODEL_UNITS * PC_MODEL_TEX_PER_UNIT > PC_MODEL_BOX_Y0 &&
              PC_MODEL_FEET < PC_MODEL_BOX_Y1,
              "the player model pokes out of the panel's preview box");

// Armour placeholder icons, in the same order as the four armour slots (top to
// bottom: helmet, chestplate, leggings, boots).  Same ghost art the armour
// screen uses, so the two screens match.
static const struct { float x, y, w, h; } PC_ARMOR_GHOST[4] = {
    { GA_SLOT_HELMET }, { GA_SLOT_CHESTPLATE },
    { GA_SLOT_LEGGINGS }, { GA_SLOT_BOOTS },
};

void inventoryDrawPc(MenuState& s) {
    if (!g_level.player || !s.havePcInv) { return; }
    Inventory* inv = g_level.player->inventory;
    LocalPlayer* pl = g_level.player;

    const float S  = PC_INV_S;
    const float pw = 176.0f * S, ph = 166.0f * S;
    const float px = (480.0f - pw) * 0.5f;
    const float py = (272.0f - ph) * 0.5f;

    guiFill(0, 0, 480, 272, 0x66000000u);

    textureBind(&s.pcInv);
    spriteDraw(&s.pcInv, px, py, pw, ph, GA_PC_INV, 0xFFFFFFFFu);

    // Player model, drawn BEFORE any item so nothing the model emits can land on
    // a slot (Java paints the entity in the background layer for that reason).
    //
    // playerModelRenderPreview(sx, sy, scale) puts the model's origin (top of the
    // torso) at (sx, sy), uses 'scale' pixels per model unit and spans model
    // y = -8 (hat) .. +24 (feet).  With Java's 30 px/block that is 1.7578 texels
    // per unit, so feet-on-(51,75) puts the hat top at texel y=18.75 -- inside the
    // art's black preview rect (26,8)-(78,78) on both axes.  See the asserts above.
    {
        const float scale = PC_MODEL_TEX_PER_UNIT * S;      // px per model unit
        playerModelRenderPreview(px + PC_MODEL_CX   * S,
                                 py + PC_MODEL_FEET * S - 24.0f * scale,
                                 scale);
    }

    // ---- armour column -----------------------------------------------------
    // Screen slot i (top to bottom) is Player::armor[i]: the port indexes 0=HEAD,
    // 1=TORSO, 2=LEGS, 3=FEET, which is the order the art stacks them in.
    // Nothing was ever drawn here before, so all four recesses stayed empty even
    // with armour equipped.  Empty slots get the same ghost icon the armour
    // screen uses, which is what 1.7.10 does.
    for (int i = 0; i < 4; i++) {
        const float ax = px + PC_ARMOR_X * S;
        const float ay = py + (PC_ARMOR_Y0 + i * PC_PITCH) * S;
        ItemInstance* worn = pl->getArmor(i);
        textureBind(&s.guiAtlas);
        if (worn && !worn->isNull())
            drawGuiItem(s.font, *worn, ax, ay, PC_SLOT * S, 0xFFFFFFFFu, true);
        else if (s.haveGui)
            spriteDraw(&s.guiAtlas, ax, ay, PC_SLOT * S, PC_SLOT * S,
                       PC_ARMOR_GHOST[i].x, PC_ARMOR_GHOST[i].y,
                       PC_ARMOR_GHOST[i].w, PC_ARMOR_GHOST[i].h, 0xFFFFFFFFu);
    }

    // ---- survival cursor ---------------------------------------------------
    // One white frame on the hovered slot's 18x18 recess, drawn before the
    // items so the icon, its stack count and its durability bar stay fully
    // readable on top of it.
    //
    // Geometry, and why it is drawn by hand instead of from the atlas:
    //  * the slots are 18px apart and each recess is 18x18, so the only outline
    //    that cannot spill into a neighbouring cell is exactly this one.  The
    //    atlas highlight (GA_SEL_FRAME) is a 24x24 sprite with a 4px border and
    //    a 16px hole; 1:1 it overhangs the cell by 3px a side (the "frame on the
    //    wrong slot" defect), and squeezed to 18px its hole shrinks to 12px and
    //    bites 2px out of the item icon.
    //  * it replaces drawItemFrame(), whose 2px-per-GUI-unit bevel became 4px
    //    black bands plus a black inset at g_guiScale 2.0 -- it buried the item.
    //  * the panel face is 198 grey and the recess 139 grey, so a 255 white
    //    line reads clearly on both, unlike GA_SEL_FRAME's greenish border.
    // S is 1.0, so every edge below lands on a whole pixel.
    if (g_invHeaderSel < 0 && invnav::inRange(g_invCursor)) {
        {
            // Geometry comes from inventory_nav.h so the frame, the hit-test and
            // the headless test all read the same numbers. In particular this
            // no longer clamps to PC_GRID_ROWS: the cursor is allowed onto the
            // hotbar row (slots 27..35), which is where the bar is drawn.
            float rx, ry;
            invnav::recessOrigin(g_invCursor, rx, ry);
            const float fx = px + rx * S;
            const float fy = py + ry * S;
            const float fw = invnav::RECESS * S, fh = invnav::RECESS * S;
            const unsigned int FRAME = 0xFFFFFFFFu;
            guiFill(fx,           fy,           fw, 1.0f * S,     FRAME);  // top
            guiFill(fx,           fy + fh - 1.0f * S, fw, 1.0f * S, FRAME); // bottom
            guiFill(fx,           fy,           1.0f * S, fh,      FRAME);  // left
            guiFill(fx + fw - 1.0f * S, fy,     1.0f * S, fh,      FRAME);  // right
            textureBind(&s.guiAtlas);
        }
    }

    // ---- main inventory: PC's 3 rows x 9 columns, row-major from the grid ----
    // The panel art already draws the 18x18 recesses; each 16x16 interior starts
    // exactly at (PC_GRID_X, PC_GRID_Y0) + pitch, which is where Java draws the
    // item, count and durability bar.
    //
    // The grid holds all 36 slots. Slots 0..26 are the three upper rows and
    // 27..35 are the bottom (hotbar) row, so the two loops below partition the
    // 36 slots between them: every slot is drawn exactly once, in the cell that
    // matches its index. This is what fixes the duplication -- the old code
    // drew all 36 in the grid AND then re-drew the nine pinned slots in the
    // hotbar row, so any pinned slot rendered twice and could be copied
    // through either view.
    for (int r = 0; r < (int)PC_GRID_ROWS; r++)
        for (int c = 0; c < (int)PC_GRID_COLS; c++) {
            const int idx = r * (int)PC_GRID_COLS + c;
            if (idx >= Inventory::MAIN_SLOTS) continue;
            ItemInstance* it = inv->gridItem(idx);
            if (!it || it->isNull()) continue;
            textureBind(&s.guiAtlas);
            drawGuiItem(s.font, *it,
                        px + (PC_GRID_X + c * PC_PITCH) * S,
                        py + (PC_GRID_Y0 + r * PC_PITCH) * S,
                        PC_SLOT * S, 0xFFFFFFFFu, true);
        }

    // ---- hotbar row: grid slots 27..35, drawn where the art puts the hotbar ---
    for (int c = 0; c < (int)PC_GRID_COLS; c++) {
        const int idx = Inventory::HOTBAR_FIRST + c;
        if (idx >= inv->gridSize()) continue;
        ItemInstance* it = inv->gridItem(idx);
        if (!it || it->isNull()) continue;
        textureBind(&s.guiAtlas);
        drawGuiItem(s.font, *it,
                    px + (PC_HOTBAR_X + c * PC_PITCH) * S,
                    py + PC_HOTBAR_Y * S,
                    PC_SLOT * S, 0xFFFFFFFFu, true);
    }

    // ---- title -------------------------------------------------------------
    // NOT at the panel's top-left corner.  (8,6) is occupied: the helmet
    // recess border is at y=7 and its 16x16 interior starts at (8,8), so an 8px
    // glyph cell anchored at (8,6) inks rows 6..13 straight over the armour slot
    // -- and immediately to its right sits the black preview rect (26,8)-(78,78).
    // Panel rows 0..6 are only 7px tall, too short for even one text line.
    //
    // 1.7.10 has the same crowding, so its GuiInventory label is not at the
    // corner either: the visible "Inventory" caption for this container is drawn
    // in the free band above the 2x2 craft grid.  That band is clear of every
    // recess (craft borders start at y=25, result slot at (143,35)) and of the
    // preview rect, so the caption lands on plain panel face.  Colour 4210752
    // (0x404040) is the vanilla caption grey.
    // S is 1.0, so the glyphs are drawn at an integer scale and stay crisp.
    textureBind(&s.guiAtlas);
    fontDrawTextShadow(&s.font, px + PC_TITLE_X * S, py + PC_TITLE_Y * S,
                       "Inventory", 0xFF404040u, S);
}
