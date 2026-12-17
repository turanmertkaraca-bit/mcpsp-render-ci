
#include "world/entity/local_player.h"
#include <pspctrl.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <cstdio>

#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "client/gui/hud.h"
#include "gpu/sprite.h"
#include "gpu/texture.h"
#include "platform/path.h"
#include "platform/audio/sound.h"
#include "world/item/item.h"
#include "world/level/level.h"
#include "world/level/tile/entity/chest_tile_entity.h"
#include "world/inventory/inventory.h"
#include "gpu/gui_atlas.h"
#include "client/gui/java_ui.h"

extern Level g_level;

bool g_chestOpen = false;
static ChestTileEntity* s_chest = nullptr;

static int s_pane = 1;
static int s_cursor[2] = { 0, 0 };
static ItemInstance s_carried;

// ---------------------------------------------------------------------------
// Chest container geometry: 1.7.10 GuiChest / ContainerChest, MEASURED.
//
// generic_54.png is the real art (data/images/gui/chest.png). The sheet is
// 256x256 but only its top-left 176x221 carries content, and that content is SIX
// container rows stacked on ONE shared player block. GuiChest builds a panel from
// two blits of it:
//
//   ySize = 114 + rows * 18                       // (222-108) + rows*18
//   blit (0,   0, 176, rows*18+17)  at (0, 0)
//   blit (0, 126, 176, 96)         at (0, rows*18+17)
//
// Everything below was measured off the composed panels, not assumed. Method:
// flood-fill the 16x16 recess interiors, which are the exact colour (139,139,139)
// -- the panel face is 198, the recess bevel 55 and the bevel highlight 255, so
// only the interior survives the flood fill:
//
//   interiors are 16x16; columns x = 8,26,44,...,152 (9, pitch 18)
//   single chest (rows=3, panel 176x168): container rows y 18,36,54
//                                         player 3x9 y 85,103,121, hotbar 143
//   large  chest (rows=6, panel 176x222): container rows y 18,36,54,72,90,108
//                                         player 3x9 y 139,157,175, hotbar 197
//
// Those numbers are exactly Java's slot positions: ContainerChest uses slot y =
// 18 + row*18 for the chest and 103 + l*18 + (rows-4)*18 for the player block,
// i.e. 85/103/121/143 for one chest and 139/157/175/197 for a double. So the
// 16x16 interior starts precisely where Java draws the item -- no offset needed.
//
// Do NOT reuse (8,84)/(8,142) here: those are inventory.png's standalone player
// panel, a different sheet. The chest's player block is pasted lower (2 rows for a
// single chest, 5 for a large one) and the measured values above are the ones that
// line up with the recesses in generic_54.
//
// The 1px bevel sits one texel up and left of the interior (y=17 for the first
// chest row). Reading a slot origin off the bevel is the trap that has bitten this
// screen before; every offset here is an INTERIOR origin.
//
// 1:1 SCALE ONLY. One screen pixel per art texel is what Java does at guiScale 1
// and what inventory_ui.cpp does for the same container art; it also keeps every
// font scale an integer (menu.h). It is forced besides: a large chest is 222 tall
// and 222*2 = 444 does not fit a 272px screen.
//
// Both sizes clear the button-hint row. Centred, a large chest ends at
// (272-222)/2 + 222 = 247 and a single chest at 220, both above UI_HINTS_Y=255,
// so neither panel is painted under the hints (the assert below pins the larger
// one; it is the binding case).
// ---------------------------------------------------------------------------
static constexpr float CH_PANEL_W  = 176.0f;
static constexpr float CH_BLOCK_H  =  96.0f;   // shared player block height
static constexpr float CH_PANEL_H6 = 114.0f + 18.0f * 6.0f;   // 222, large chest
static constexpr float CH_PANEL_H3 = 114.0f + 18.0f * 3.0f;   // 168, single chest
static_assert(PANEL_FITS_ABOVE_HINTS(CH_PANEL_H6),
              "a large chest panel would overlap the button-hint row");

// The two blits, not the Java ySize, are what actually lays down pixels:
//   (0,0)    176 x (18*rows + 17)   upper block   18*6+17 = 125 (large), 71 (single)
//   (0,126)  176 x 96              player block
// so the composed panel ends one texel BEFORE ySize. Both sizes are pinned here,
// because only pinning the large one would let a change to CH_BLOCK_H quietly
// push the single chest into the hint row while the assert still passed.
static constexpr float chestUpperH(int rows) { return 18.0f * (float)rows + 17.0f; }
static constexpr float chestComposedH(int rows) { return chestUpperH(rows) + CH_BLOCK_H; }
static_assert(PANEL_FITS_ABOVE_HINTS(chestComposedH(6)),
              "a large chest's composed panel would overlap the button-hint row");
static_assert(PANEL_FITS_ABOVE_HINTS(chestComposedH(3)),
              "a single chest's composed panel would overlap the button-hint row");
// Java's GuiChest reports ySize but blits one texel less; the panelH() helper has
// to keep matching ySize because the "Inventory" caption is positioned from it
// (ySize - 96 + 2). If the composed art ever changed, this would fail instead of
// silently moving the caption off the player block.
static_assert(chestComposedH(6) + 1.0f == CH_PANEL_H6,
              "a large chest: the composed art no longer matches GuiChest's ySize");
static_assert(chestComposedH(3) + 1.0f == CH_PANEL_H3,
              "a single chest: the composed art no longer matches GuiChest's ySize");

static constexpr float CH_PITCH     =  18.0f;
static constexpr float CH_SLOT      =  16.0f;   // item size == recess interior
static constexpr float CH_CHEST_Y   =  18.0f;   // first container row interior
static constexpr float CH_PLAYER_X  =   8.0f;
static constexpr float CH_PLAYER_Y  =  14.0f;   // first player row, inside its block
static constexpr float CH_HOTBAR_Y  =  72.0f;   // hotbar row, inside its block
static constexpr float CH_TITLE_X   =   8.0f;
static constexpr float CH_TITLE_Y   =   6.0f;   // GuiChest: drawString(name, 8, 6)
// GuiChest: drawString("Inventory", 8, ySize - 96 + 2). The band above the player
// block is plain face down to y=83 (single) / 137 (large), so an 8px glyph cell
// there inks over face only -- the cell cannot reach the first recess bevel.
static constexpr float CH_INV_DY    = -94.0f;

// Player rows sit at CH_PLAYER_Y + r*CH_PITCH for r = 0,1,2 (measured 14,32,50
// inside the block), then the hotbar row at 72 -- a 6px gap, so the 3x9 cannot
// touch it.
static_assert(CH_PLAYER_Y + 2.0f * CH_PITCH + CH_SLOT <= CH_HOTBAR_Y,
              "the player 3x9 would run into the hotbar row");
static_assert(CH_HOTBAR_Y + CH_SLOT <= CH_BLOCK_H,
              "the hotbar row overflows the 96 tall player block");

// CH_PITCH is the measured recess pitch in generic_54.png, not a free parameter:
// the 16x16 interiors sit at x = 8,26,44,...,152. Slot maths that used a different
// pitch would still fit the 96px block while drifting progressively off the art, so
// the pitch is pinned to the measurement itself.
static_assert(CH_PITCH == 18.0f, "chest: the slot pitch no longer matches generic_54");
static_assert(CH_SLOT == 16.0f, "chest: the slot size no longer matches the 16x16 recess");
static_assert(CH_PLAYER_X == 8.0f, "chest: the first slot column no longer matches generic_54");
static_assert(CH_CHEST_Y == 18.0f, "chest: the first chest row no longer matches generic_54");

// The panel's own bottom edge is pinned above, via PANEL_FITS_ABOVE_HINTS. The
// things this screen draws BELOW that art are not: the hotbar row, the 1px cursor
// outline that overhangs its recess by a pixel, and the "Inventory" caption, which
// is positioned from panelH at runtime. A slot-pitch or hotbar-row change would push
// the cursor outline under the hint row without tripping any of the asserts above.
static constexpr float CH_PANEL_Y(int rows) { return (272.0f - (114.0f + 18.0f * (float)rows)) * 0.5f; }
static constexpr float CH_HOTBAR_BOT(int rows) {
    return CH_PANEL_Y(rows) + chestUpperH(rows) + CH_HOTBAR_Y + CH_SLOT;
}
// The outline is drawn at fy = interior y - 1 and is CH_PITCH tall.
static constexpr float CH_CURSOR_BOT(int rows) {
    return CH_PANEL_Y(rows) + chestUpperH(rows) + CH_HOTBAR_Y - 1.0f + CH_PITCH;
}
// "Inventory" is drawn at py + panelH + CH_INV_DY at scale 1.0: 8 ink rows plus a
// 1px shadow.
static constexpr float CH_INV_CAPTION_TOP(int rows) {
    return CH_PANEL_Y(rows) + (114.0f + 18.0f * (float)rows) + CH_INV_DY;
}
static_assert(CH_HOTBAR_BOT(6) <= UI_HINTS_Y,
              "a large chest: the hotbar row would overlap the button-hint row");
static_assert(CH_CURSOR_BOT(6) <= UI_HINTS_Y,
              "a large chest: the cursor outline would overlap the button-hint row");
static_assert(CH_INV_CAPTION_TOP(6) + 8.0f + 1.0f <= UI_HINTS_Y,
              "a large chest: the 'Inventory' caption would overlap the button-hint row");
static_assert(CH_HOTBAR_BOT(3) <= UI_HINTS_Y,
              "a single chest: the hotbar row would overlap the button-hint row");
static_assert(CH_CURSOR_BOT(3) <= UI_HINTS_Y,
              "a single chest: the cursor outline would overlap the button-hint row");
static_assert(CH_INV_CAPTION_TOP(3) + 8.0f + 1.0f <= UI_HINTS_Y,
              "a single chest: the 'Inventory' caption would overlap the button-hint row");
static_assert(CH_INV_CAPTION_TOP(6) >= 0.0f,
              "a large chest: the 'Inventory' caption would be off the top of the frame");

// The four rows the art lays out below the chest rows are 4x9 = 36 cells, which
// is exactly Inventory::SURVIVAL_SLOTS. Every item the player owns is therefore
// visible at once, with no hole and no paging. (The linked/hotbar slots are not a
// separate store in this port -- they are a selection order pointing into these
// same 36 slots, see FillingContainer::linkSlot -- so drawing all 36 backpack
// slots shows the hotbar contents too.)
static_assert(Inventory::SURVIVAL_SLOTS == 4 * 9,
              "the chest's player block only has 4 rows of 9; SURVIVAL_SLOTS grew");

static int chestRows() {
    if (!s_chest) return 3;
    const int cols = 9;
    const int r = s_chest->getContainerSize() / cols;
    return r < 3 ? 3 : r;
}
static float panelH(int rows) { return 114.0f + 18.0f * (float)rows; }
static float panelY(int rows) { return (272.0f - panelH(rows)) * 0.5f; }
// Top of the pasted 96 tall player block, panel-relative-then-screened.
static float playerBlockY(float py, int rows) {
    return py + 18.0f * (float)rows + 17.0f;
}

// Interior origin of slot i, in screen pixels.
static void slotPos(int pane, int i, float px, float py, int rows,
                    float* ox, float* oy) {
    const int c = i % 9, r = i / 9;
    *ox = px + CH_PLAYER_X + CH_PITCH * (float)c;
    *oy = (pane == 1)
        ? (py + CH_CHEST_Y + CH_PITCH * (float)r)
        : (playerBlockY(py, rows) +
           (r < 3 ? CH_PLAYER_Y + CH_PITCH * (float)r : CH_HOTBAR_Y));
}

static int paneSize(int pane) {
    return pane == 0 ? g_level.player->inventory->gridSize()
                     : s_chest->getContainerSize();
}
static ItemInstance* paneItem(int pane, int i) {
    return pane == 0 ? g_level.player->inventory->gridItem(i) : s_chest->getItem(i);
}
static void paneClear(int pane, int i) {
    if (pane == 0)
        g_level.player->inventory->clearSlot(i + g_level.player->inventory->firstGridSlot());
    else
        s_chest->clearSlot(i);
}
static void paneSet(int pane, int i, const ItemInstance& val) {
    if (val.isNull() || val.count <= 0) {
        paneClear(pane, i);
        return;
    }
    if (pane == 0)
        g_level.player->inventory->setItem(i + g_level.player->inventory->firstGridSlot(),
                                           new ItemInstance(val));
    else
        s_chest->setItem(i, new ItemInstance(val));
}
static bool paneAdd(int pane, ItemInstance& it) {
    return pane == 0 ? g_level.player->inventory->add(it) : s_chest->add(it);
}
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

bool chestCursorOnChest() { return s_pane == 1; }

// Unified Java 1.7.10 cursor click: Cross picks/places/merges/swaps, Square splits half / places 1
static void clickChestSlot(int pane, int slot, bool rightClick) {
    ItemInstance cur;
    if (ItemInstance* p = paneItem(pane, slot)) if (!p->isNull()) cur = *p;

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
    paneSet(pane, slot, cur);
    soundPlay("random.click", 1.0f, 1.0f);
}

static void quickMoveAcross(int pane, int slot) {
    ItemInstance* src = paneItem(pane, slot);
    if (!src || src->isNull()) return;
    ItemInstance moving(*src);
    short before = moving.count;
    paneAdd(1 - pane, moving);
    int moved = before - moving.count;
    if (moved <= 0) return;
    src->count -= (short)moved;
    if (src->count <= 0) paneClear(pane, slot);
    soundPlay("random.click", 1.0f, 1.0f);
}

static int s_cx, s_cy, s_cz;
static bool chestGone() { return g_level.getTileEntity(s_cx, s_cy, s_cz) != s_chest; }

void chestOpen(ChestTileEntity* ce) {
    s_chest = ce;
    s_cx = ce->x; s_cy = ce->y; s_cz = ce->z;
    ce->startOpen();
    s_carried.setNull();
    s_pane = 1;
    s_cursor[0] = Inventory::HOTBAR_FIRST;
    s_cursor[1] = 0;
    g_chestOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}

void chestClose() {
    if (!s_carried.isNull()) {
        giveOrDrop(s_carried);
        s_carried.setNull();
    }
    if (s_chest) {
        s_chest->stopOpen();
        s_chest = nullptr;
    }
    g_chestOpen = false;
}
struct ChestScreen : ContainerScreen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

// No window frame and no header bar: the chest panel carries its own title band
// and its own "Inventory" caption, exactly as Java draws them, and a large chest
// starts at y=25 when centred -- under a 46px header. Java's GuiChest background
// is just a dim of the world (drawScreen's default), so that is all this draws.
void ChestScreen::renderBackground(MenuState& s) {
    (void)s;
    sceGuDisable(GU_DEPTH_TEST);
    javaDrawWorldBackdrop();
}

void ChestScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int held) {
    (void)s; (void)held;

    if (!s_chest || !g_level.player) { chestClose(); return; }
    if (chestGone()) { s_chest = nullptr; chestClose(); return; }
    if (!s_chest->stillValid(g_level.player)) { chestClose(); return; }

    const int cols = 9;
    int pane = s_pane;
    int cur  = s_cursor[pane];
    const int n = paneSize(pane);
    const int before = pane * 1000 + cur;

    // Strict single-axis D-pad navigation with clean column preservation
    const int col = cur % cols;
    bool crossed = false;
    if (pressed & PSP_CTRL_LEFT) {
        if (col > 0) cur--;
    } else if (pressed & PSP_CTRL_RIGHT) {
        if (col < cols - 1 && cur + 1 < n) cur++;
    } else if (pressed & PSP_CTRL_UP) {
        if (cur >= cols) {
            cur -= cols;
        } else if (s_pane == 0) {
            s_pane = 1;
            const int m = paneSize(1);
            int land = (chestRows() - 1) * cols + col;
            if (land >= m) land = m - 1;
            if (land < 0)  land = 0;
            s_cursor[1] = land;
            crossed = true;
        }
    } else if (pressed & PSP_CTRL_DOWN) {
        if (cur + cols < n) {
            cur += cols;
        } else if (s_pane == 1) {
            s_pane = 0;
            const int m = paneSize(0);
            int land = col;
            if (land >= m) land = m - 1;
            if (land < 0)  land = 0;
            s_cursor[0] = land;
            crossed = true;
        }
    }

    if (!crossed) {
        if (cur < 0) cur = 0;
        if (cur >= n) cur = n - 1;
        s_cursor[s_pane] = cur;
    }

    if (before != s_pane * 1000 + s_cursor[s_pane])
        soundPlay("random.click", 1.0f, 1.0f);

    if (pressed & PSP_CTRL_CROSS) {
        clickChestSlot(s_pane, s_cursor[s_pane], false);
    } else if (pressed & PSP_CTRL_SQUARE) {
        clickChestSlot(s_pane, s_cursor[s_pane], true);
    } else if (pressed & PSP_CTRL_TRIANGLE) {
        quickMoveAcross(s_pane, s_cursor[s_pane]);
    }

    if (pressed & PSP_CTRL_CIRCLE) {
        chestClose();
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

// ---------------------------------------------------------------------------
// The real container art, loaded on first use and kept: 256x256 at PSM_4444 is
// 128KB, and textureLoadVram falls back to main RAM if VRAM is short. Same format
// the other GUI sheets use, so the panel greys quantise the same way they already
// do on the inventory and HUD screens.
// ---------------------------------------------------------------------------
static Texture s_art;
static int     s_artState = 0;   // 0 = untried, 1 = loaded, 2 = missing

static bool chestArt() {
    if (s_artState == 0) {
        const char* rel = "data/images/gui/chest.png";
        s_artState = (textureLoadVram(assetPath(rel), &s_art, GU_PSM_4444) ||
                      textureLoadVram(rel, &s_art, GU_PSM_4444)) ? 1 : 2;
    }
    return s_artState == 1;
}

// No-texture fallback in the shipped art's own colours: 198 face, 55 bevel, 139
// recess. It draws nothing the real art does not draw, so a missing PNG costs
// fidelity, never the ability to see what is in the chest.
static void fallbackPanel(float px, float py, int rows, int n0, int n1) {
    guiFill(px, py, CH_PANEL_W, 18.0f * (float)rows + 17.0f, 0xFFC6C6C6u);
    guiFill(px, playerBlockY(py, rows), CH_PANEL_W, CH_BLOCK_H, 0xFFC6C6C6u);
    for (int pane = 0; pane < 2; pane++) {
        const int n = pane == 0 ? n0 : n1;
        for (int i = 0; i < n; i++) {
            float sx, sy;
            slotPos(pane, i, px, py, rows, &sx, &sy);
            guiFill(sx - 1.0f, sy - 1.0f, CH_PITCH, CH_PITCH, 0xFF373737u);
            guiFill(sx, sy, CH_SLOT, CH_SLOT, 0xFF8B8B8Bu);
        }
    }
}

void ChestScreen::renderContent(MenuState& s) {

    if (!s_chest || !g_level.player || chestGone()) return;

    sceGuDisable(GU_DEPTH_TEST);

    const int   rows   = chestRows();
    const float ph     = panelH(rows);
    const float px     = (480.0f - CH_PANEL_W) * 0.5f;
    const float py     = panelY(rows);
    const float upperH = 18.0f * (float)rows + 17.0f;
    const int   n0     = paneSize(0);
    const int   n1     = paneSize(1);

    if (chestArt()) {
        textureBind(&s_art);
        spriteDraw(&s_art, px, py, CH_PANEL_W, upperH,
                   0.0f, 0.0f, CH_PANEL_W, upperH, WHITE);
        spriteDraw(&s_art, px, playerBlockY(py, rows), CH_PANEL_W, CH_BLOCK_H,
                   0.0f, 126.0f, CH_PANEL_W, CH_BLOCK_H, WHITE);
    } else {
        fallbackPanel(px, py, rows, n0, n1);
    }

    // ---- item stacks ------------------------------------------------------
    // Cells are 16px == the recess interior at 1:1, so drawStackCount resolves to
    // scale 1.0 (integer) and puts the count in the recess's bottom-right corner:
    // inside its own 18px cell, never over the neighbouring recess or the bevel.
    for (int pane = 1; pane >= 0; pane--) {
        const int n = pane == 0 ? n0 : n1;
        for (int i = 0; i < n; i++) {
            ItemInstance* it = paneItem(pane, i);
            if (!it || it->isNull()) continue;
            float sx, sy;
            slotPos(pane, i, px, py, rows, &sx, &sy);
            drawGuiItem(s.font, *it, sx, sy, CH_SLOT, WHITE, s.haveFont);
        }
    }

    // ---- cursor -----------------------------------------------------------
    // A 1px white outline on the hovered slot's 18x18 recess, drawn by hand. The
    // atlas highlight (GA_SEL_FRAME) is a 24x24 sprite, so at 1:1 it overhangs an
    // 18px cell by 3px a side and paints over the neighbouring slot -- the "frame
    // on the wrong slot" defect inventory_ui.cpp documents. The outline sits on
    // the bevel, one pixel outside the 16x16 interior, so it never touches the
    // icon, the count or the durability bar. The pane that does not have the
    // cursor keeps a dimmed outline so both cursors stay findable.
    for (int pane = 0; pane < 2; pane++) {
        float sx, sy;
        slotPos(pane, s_cursor[pane], px, py, rows, &sx, &sy);
        const unsigned int col = (pane == s_pane) ? 0xFFFFFFFFu : 0x80909090u;
        const float fx = sx - 1.0f, fy = sy - 1.0f, fw = CH_PITCH, fh = CH_PITCH;
        guiFill(fx,             fy,             fw, 1.0f, col);
        guiFill(fx,             fy + fh - 1.0f, fw, 1.0f, col);
        guiFill(fx,             fy,             1.0f, fh, col);
        guiFill(fx + fw - 1.0f, fy,             1.0f, fh, col);
    }

    // ---- captions ---------------------------------------------------------
    // Java's caption grey is 4210752 = 0x404040, with the font's own /4 shadow.
    // Scale 1.0 == the 8px PC glyph cell: an INTEGER scale, so the strokes stay
    // 1px crisp (the same reason UI_SCALE and PC_INV_S are integers).
    if (s.haveFont) {
        fontDrawTextShadow(&s.font, px + CH_TITLE_X, py + CH_TITLE_Y,
                           rows > 3 ? "Large Chest" : "Chest",
                           0xFF404040u, 1.0f);
        fontDrawTextShadow(&s.font, px + CH_TITLE_X, py + ph + CH_INV_DY,
                           "Inventory", 0xFF404040u, 1.0f);
    }

    // ---- carried item or hovered tooltip ----------------------------------
    {
        float curX, curY;
        slotPos(s_pane, s_cursor[s_pane], px, py, rows, &curX, &curY);
        if (!s_carried.isNull()) {
            drawGuiItem(s.font, s_carried, curX + 4.0f, curY - 4.0f, CH_SLOT, WHITE, s.haveFont);
        } else if (s.haveFont) {
            ItemInstance* hovered = paneItem(s_pane, s_cursor[s_pane]);
            if (hovered && !hovered->isNull()) {
                javaDrawItemTooltip(s.font, curX + 18.0f, curY, hovered,
                                    getBlockName(hovered->id, (unsigned char)hovered->data), 1.0f);
            }
        }
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static ChestScreen s_chestScreen;
Screen& chestScreen() { return s_chestScreen; }
