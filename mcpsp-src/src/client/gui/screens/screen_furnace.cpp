
#include <pspctrl.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <cstdio>
#include <vector>

#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "client/gui/hud.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "world/item/item.h"
#include "world/level/level.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/entity/item_entity.h"
#include "world/entity/local_player.h"
#include "gpu/gui_atlas.h"

extern Level g_level;

bool g_furnaceOpen = false;
static FurnaceTileEntity* s_furnace = nullptr;

static std::vector<int> s_list;
static int s_cursor = 0;
static int s_slotSel = 0;
static int s_focus = 0;

static HoldCharge  s_charge;

static void updateItems() {
    s_list.clear();

    for (int i = g_level.player->inventory->firstGridSlot();
         i < g_level.player->inventory->getContainerSize(); ++i) {
        ItemInstance* it = g_level.player->inventory->getItem(i);
        if (!it || it->isNull()) continue;
        if (FurnaceTileEntity::isFuel(*it) || FurnaceTileEntity::isFurnaceItem(*it))
            s_list.push_back(i);
    }
    if (s_cursor >= (int)s_list.size()) s_cursor = (int)s_list.size() - 1;
    if (s_cursor < 0) s_cursor = 0;
}

static bool allowedInSlot(const ItemInstance& it, int slot) {
    if (slot == FurnaceTileEntity::SLOT_FUEL)
        return FurnaceTileEntity::isFuel(it);
    if (slot == FurnaceTileEntity::SLOT_INGREDIENT)
        return FurnaceTileEntity::isFurnaceItem(it);
    return false;
}

static void moveToFurnace(int invSlot, int n) {
    ItemInstance* src = g_level.player->inventory->getItem(invSlot);
    if (!src || src->isNull() || !s_furnace) return;

    int slot = s_slotSel;
    if (!allowedInSlot(*src, slot)) {
        slot = (slot == FurnaceTileEntity::SLOT_FUEL) ? FurnaceTileEntity::SLOT_INGREDIENT
                                                      : FurnaceTileEntity::SLOT_FUEL;
        if (!allowedInSlot(*src, slot)) return;
    }

    ItemInstance& dst = s_furnace->items[slot];
    if (n > src->count) n = src->count;
    int moved = 0;
    if (dst.isNull()) {
        dst = ItemInstance(src->id, (short)n, src->data);
        moved = n;
    } else if (dst.id == src->id && dst.data == src->data) {
        int space = dst.getMaxStackSize() - dst.count;
        moved = n < space ? n : space;
        dst.count += moved;
    }
    if (moved <= 0) return;
    src->count -= moved;
    if (src->count <= 0) g_level.player->inventory->clearSlot(invSlot);
    soundPlay("random.click", 1.0f, 1.0f);
    updateItems();
}

static void takeSlot(int slot, int n = 0) {
    if (!s_furnace) return;
    ItemInstance& it = s_furnace->items[slot];
    if (it.isNull()) return;
    if (n <= 0 || n > it.count) n = it.count;
    ItemInstance copy(it);
    copy.count = n;

    if (!g_level.player->inventory->add(copy)) g_level.player->drop(new ItemInstance(copy));
    it.count -= n;
    if (it.count <= 0) it.setNull();
    soundPlay("random.click", 1.0f, 1.0f);
    updateItems();
}

int furnaceTargetSlotForCursor() {
    if (s_focus != 0 || s_list.empty()) return -1;
    ItemInstance* src = g_level.player->inventory->getItem(s_list[s_cursor]);
    if (!src || src->isNull()) return -1;
    if (allowedInSlot(*src, s_slotSel)) return s_slotSel;
    int other = (s_slotSel == FurnaceTileEntity::SLOT_FUEL)
              ? FurnaceTileEntity::SLOT_INGREDIENT : FurnaceTileEntity::SLOT_FUEL;
    return allowedInSlot(*src, other) ? other : -1;
}
bool furnaceFocusIsSlots() { return s_focus != 0; }

static int s_fx, s_fy, s_fz;
static bool furnaceGone() { return g_level.getTileEntity(s_fx, s_fy, s_fz) != s_furnace; }

void furnaceOpen(FurnaceTileEntity* fe) {
    s_furnace = fe;
    s_fx = fe->x; s_fy = fe->y; s_fz = fe->z;
    updateItems();
    s_cursor = 0; s_slotSel = FurnaceTileEntity::SLOT_INGREDIENT;
    s_focus = s_list.empty() ? 1 : 0;
    g_furnaceOpen = true;
    soundPlay("random.click", 1.0f, 1.0f);
}
struct FurnaceScreen : ContainerScreen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void FurnaceScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int held) {
    (void)s;
    if (!s_furnace || !g_level.player) { g_furnaceOpen = false; return; }

    if (furnaceGone()) { s_furnace = nullptr; g_furnaceOpen = false; return; }

    if (!s_furnace->stillValid(g_level.player)) {
        s_furnace = nullptr; g_furnaceOpen = false; return;
    }
    const int cols = 3;
    const int n = (int)s_list.size();
    int before = s_focus * 1000 + s_cursor + s_slotSel * 100;

    if (s_focus == 0) {
        if ((pressed & PSP_CTRL_LEFT) && s_cursor % cols > 0) s_cursor--;
        if (pressed & PSP_CTRL_RIGHT) {
            if (s_cursor % cols < cols - 1 && s_cursor + 1 < n) s_cursor++;
            else s_focus = 1;
        }
        if ((pressed & PSP_CTRL_UP)   && s_cursor >= cols)    s_cursor -= cols;
        if ((pressed & PSP_CTRL_DOWN) && s_cursor + cols < n) s_cursor += cols;

        ItemInstance* src = (n > 0) ? g_level.player->inventory->getItem(s_list[s_cursor]) : nullptr;
        int count = (src && !src->isNull()) ? src->count : 0;
        if (g_level.player->inventory->isCreative()) {

            if ((pressed & PSP_CTRL_CROSS) && n > 0) moveToFurnace(s_list[s_cursor], 1);
        } else if (int move = holdChargeUpdate(s_charge, s_cursor, count,
                                               (held & PSP_CTRL_CROSS) != 0)) {
            moveToFurnace(s_list[s_cursor], move);
        }

        if (n > 0 && count > 0) {
            if (pressed & PSP_CTRL_TRIANGLE) {
                moveToFurnace(s_list[s_cursor], count);
                s_charge.reset();
            } else if (pressed & PSP_CTRL_SQUARE) {
                moveToFurnace(s_list[s_cursor], (count + 1) / 2);
                s_charge.reset();
            }
        }
    } else {
        s_charge.reset();

        if (pressed & PSP_CTRL_UP) {
            if (s_slotSel == FurnaceTileEntity::SLOT_FUEL) s_slotSel = FurnaceTileEntity::SLOT_INGREDIENT;
        }
        if (pressed & PSP_CTRL_DOWN) {
            if (s_slotSel == FurnaceTileEntity::SLOT_INGREDIENT) s_slotSel = FurnaceTileEntity::SLOT_FUEL;
        }
        if (pressed & PSP_CTRL_RIGHT) s_slotSel = FurnaceTileEntity::SLOT_RESULT;
        if (pressed & PSP_CTRL_LEFT) {
            if (s_slotSel == FurnaceTileEntity::SLOT_RESULT) s_slotSel = FurnaceTileEntity::SLOT_INGREDIENT;
            else if (!s_list.empty()) s_focus = 0;
        }
        if (pressed & PSP_CTRL_CROSS)    takeSlot(s_slotSel, 1);
        if (pressed & PSP_CTRL_TRIANGLE) takeSlot(s_slotSel);
        if (pressed & PSP_CTRL_SQUARE) {
            int c = s_furnace ? s_furnace->items[s_slotSel].count : 0;
            if (c > 0) takeSlot(s_slotSel, (c + 1) / 2);
        }
    }

    if (before != s_focus * 1000 + s_cursor + s_slotSel * 100)
        soundPlay("random.click", 1.0f, 1.0f);

    if (pressed & PSP_CTRL_CIRCLE) {
        g_furnaceOpen = false;
        s_furnace = nullptr;
        soundPlay("random.click", 1.0f, 1.0f);
    }
}

// ---------------------------------------------------------------------------
// Geometry, measured from the real 1.7.10 art.
//
// assets/minecraft/textures/gui/container/furnace.png is a 176x166 panel with
// two extra sprite cells to its right.  Flood-filling the 16x16 (139,139,139)
// recesses -- 4-connected, seeded from a pixel known to be inside each one --
// returns exactly
//     ingredient (56,17) 16x16   fuel (56,53) 16x16   result (112,31) 24x24
//     main 3x9   (8,84)  16x16 pitch 18,     hotbar (8,142) 16x16 pitch 18
// so the figures in the brief are right for this file.  Each 1px bevel is one
// texel up and left of its interior -- (55,16), (55,52), (111,30) are 55,55,55
// -- which is exactly the trap that produced a 10-texel error on another panel:
// the bevel is not the origin, the interior is.
//
// The two sprite cells are on the same 1:1 texel grid:
//     flame ink 13x13 at (118,25) empty/grey, at (134,25) lit/colour
//     arrow ink 22x15 at (158,24) empty/grey, at (158,40) cooked/white
// The arrow fills its cell edge to edge, the flame does not: its cells are
// 16x16 with a 1px transparent margin, i.e. 13x13 of actual flame.  That is why
// the fill below steps over 13 rows and not 16.
//
// This screen does not blit furnace.png itself: like screen_chest.cpp and
// screen_craft.cpp it composes the container from the shared gui_game.png
// nine-patches at UI_SCALE, because MenuState carries no furnace texture.  The
// measurements above are what the slot, flame and arrow rects are checked
// against, and they are what a future "draw the real panel" change needs.
// ---------------------------------------------------------------------------
static constexpr float FURNACE_PANE_X   = 12.0f;
static constexpr float FURNACE_PANE_Y   = 24.0f;
static constexpr float FURNACE_CELL     = 32.0f;
static constexpr float FURNACE_SLOT     = 20.0f;   // slot nine-patch, in units
static constexpr float FURNACE_SLOT_PAD =  2.0f;
static constexpr float FURNACE_ING_X    = 136.0f;
static constexpr float FURNACE_ING_Y    =  34.0f;
static constexpr float FURNACE_FUEL_Y   =  82.0f;
static constexpr float FURNACE_RES_X    = 192.0f;
static constexpr float FURNACE_RES_Y    =  58.0f;
static constexpr float FURNACE_FLAME_X  = 138.0f;
static constexpr float FURNACE_FLAME_Y  =  60.0f;
static constexpr float FURNACE_FLAME_S  =  16.0f;  // drawn box, in units
static constexpr float FURNACE_FLAME_INK = 13.0f;  // ink inside that box, texels
static constexpr float FURNACE_ARROW_X  = 163.0f;
static constexpr float FURNACE_ARROW_Y  =  61.0f;
static constexpr float FURNACE_ARROW_W  =  22.0f;
static constexpr float FURNACE_ARROW_H  =  15.0f;

// The "Nothing to smelt" placeholder is drawn only when the filtered item list is
// empty, and in that state the 3x3 pane holds no cell contents at all -- so no
// other string can be on the same baseline. Its offset is (96 - 16) / 2 = 40
// units into the 96-unit pane, i.e. vertically centred for the 16px it inks at
// UI_SCALE. It is named here only so the static_assert below can prove it stays
// inside the pane it labels; the drawn value is unchanged.
static constexpr float FURNACE_EMPTY_LABEL_PAD = 40.0f;

// The same compile-time guarantee menu.h makes for the 176x166 inventory panel:
// nothing this screen draws may reach the button-hint row.  The pane's outer
// edge (border included) ends at 244px and the fuel slot's 24-unit box at 208px,
// so both clear UI_HINTS_Y = 255 with room to spare.
static_assert((FURNACE_PANE_Y - 2.0f + 3.0f * FURNACE_CELL + 4.0f) * UI_SCALE <= UI_HINTS_Y,
              "furnace inventory pane would overlap the button-hint row");
// The fuel slot is the lowest of the three, and what is DRAWN for it is the
// FURNACE_SLOT nine-patch inset by FURNACE_SLOT_PAD and grown by 4 units of
// border -- 24 units, not the 20 the slot is named for. This assert used to test
// FURNACE_FUEL_Y + FURNACE_SLOT and so understated the real bottom edge by 4px.
static constexpr float FURNACE_SLOT_BOX = FURNACE_SLOT + 4.0f;
static_assert((FURNACE_FUEL_Y - FURNACE_SLOT_PAD + FURNACE_SLOT_BOX) * UI_SCALE <= UI_HINTS_Y,
              "furnace fuel slot would overlap the button-hint row");
static_assert(FURNACE_FLAME_INK < FURNACE_FLAME_S,
              "the flame ink must stay inside the box it is drawn in");
// Item icons are 16 units at UI_SCALE 2, so drawStackCount() picks scale 2.0 --
// an integer, which is the only scale the 8x8 bitmap font is allowed to use.
static_assert(UI_SCALE == (float)(int)UI_SCALE, "furnace text must stay at an integer scale");

// The pane's own bottom edge: the nine-patch is drawn at paneY-2 with paneH+4,
// so the art ends at (FURNACE_PANE_Y + 3*FURNACE_CELL + 2) units.
static constexpr float FURNACE_PANE_BOT = FURNACE_PANE_Y - 2.0f + 3.0f * FURNACE_CELL + 4.0f;
static_assert(FURNACE_PANE_BOT * UI_SCALE <= UI_HINTS_Y,
              "furnace: the inventory pane art would overlap the button-hint row");
// The selection frame is drawn on the pane cells at cy - 2 and is FURNACE_SLOT_BOX
// tall, so on the bottom row it reaches 2 units past the pane's own last cell --
// the same 244px as the pane border above, but by a different route, so it is
// worth pinning separately: the two would diverge if the frame's inset changed.
static_assert((FURNACE_PANE_Y + 2.0f * FURNACE_CELL - FURNACE_SLOT_PAD
                   + FURNACE_SLOT_BOX) * UI_SCALE <= UI_HINTS_Y,
              "furnace: the selection frame on the bottom row would overlap the button-hint row");
// The placeholder must stay inside the pane it labels, on both axes. Its width is
// 79 font units ("Nothing to smelt"), i.e. 158px at UI_SCALE, against a 96-unit
// (192px) pane.
static constexpr float FURNACE_EMPTY_LABEL_TOP = FURNACE_PANE_Y + FURNACE_EMPTY_LABEL_PAD;
static_assert(FURNACE_EMPTY_LABEL_TOP + 8.0f * UI_SCALE <= FURNACE_PANE_BOT,
              "furnace: the 'Nothing to smelt' placeholder would leave the pane");
static_assert(FURNACE_EMPTY_LABEL_TOP >= FURNACE_PANE_Y,
              "furnace: the 'Nothing to smelt' placeholder would be above the pane");
// 79 is the measured raw width of "Nothing to smelt" in default8.png. It has to
// fit the 96-unit pane at the integer scale it is drawn with.
static constexpr float FURNACE_EMPTY_LABEL_RAW_W = 79.0f;
static_assert(FURNACE_EMPTY_LABEL_RAW_W * UI_SCALE <= 3.0f * FURNACE_CELL * UI_SCALE,
              "furnace: the 'Nothing to smelt' placeholder is wider than the pane");

static void drawFurnaceSlot(MenuState& s, int slot, float gx, float gy) {
    drawNinePatch(s, GA_SS_SLOT_X, GA_SS_SLOT_Y, 8, 8, 2,
                  gx, gy, FURNACE_SLOT, FURNACE_SLOT);
    ItemInstance& it = s_furnace->items[slot];
    if (!it.isNull()) {
        // FURNACE_SLOT_PAD of 2 units centres a 16-unit icon inside the 20-unit
        // slot, which is the same 2-texel gutter the real 18x18 recesses have.
        drawGuiItem(s.font, it, G(gx + FURNACE_SLOT_PAD), G(gy + FURNACE_SLOT_PAD),
                    G(16), 0xFFFFFFFFu, s.haveFont);
    }
}

void FurnaceScreen::renderContent(MenuState& s) {
    Font& font = s.font; bool haveFont = s.haveFont;
    if (!s_furnace || !g_level.player || furnaceGone()) return;

    sceGuDisable(GU_DEPTH_TEST);

    drawHeaderTitle(s, "Furnace");

    // 24 units = 48px, just under the 46px header bar, so the inventory pane
    // (96 units plus its 2-unit border) ends at 244px and clears the
    // button-hint row at y=255 (at 32 it ran to 260 and sat under the hints).
    const float paneX = FURNACE_PANE_X, paneY = FURNACE_PANE_Y;
    const float ItemSize = FURNACE_CELL;
    const int   cols = 3;
    const float paneW = cols * ItemSize, paneH = 3 * ItemSize;
    drawNinePatch(s, GA_SS_PANE_X, GA_SS_PANE_Y, 8, 8, 2, paneX - 2, paneY - 2, paneW + 4, paneH + 4);

    const int n = (int)s_list.size();
    int firstRow = s_cursor / cols - 1; if (firstRow < 0) firstRow = 0;
    sceGuScissor((int)G(paneX), (int)G(paneY), (int)G(paneW), (int)G(paneH));
    for (int i = 0; i < n; ++i) {
        int row = i / cols - firstRow;
        if (row < 0 || row > 2) continue;
        float cx = paneX + (i % cols) * ItemSize;
        float cy = paneY + row * ItemSize;
        if (s.haveGui) {
            textureBind(&s.guiAtlas);
            spriteDraw(&s.guiAtlas, G(cx), G(cy), G(ItemSize), G(ItemSize), GA_SLOT_BG, WHITE);
        }
        ItemInstance* it = g_level.player->inventory->getItem(s_list[i]);
        if (it && !it->isNull()) {
            drawGuiItem(font, *it, G(cx + 8), G(cy + 8), G(16), WHITE, haveFont);
        }
    }
    sceGuScissor(0, 0, 480, 272);
    if (s.haveGui && n > 0) {
        float cx = paneX + (s_cursor % cols) * ItemSize;
        float cy = paneY + (s_cursor / cols - firstRow) * ItemSize;
        unsigned int tint = (s_focus == 0) ? WHITE : 0xFF808080u;
        textureBind(&s.guiAtlas);
        // Square, like GA_SEL_FRAME's own 24x24 cell: the old +4/+5 made the
        // bottom bezel one unit thicker than the other three.
        spriteDraw(&s.guiAtlas, G(cx - 2), G(cy - 2), G(ItemSize + 4), G(ItemSize + 4), GA_SEL_FRAME, tint);

        if (s_focus == 0 && s_charge.share > 0.0f) {
            float bw = ItemSize - 8.0f;
            guiFill(G(cx + 4), G(cy + ItemSize - 7), G(bw),              G(4), 0xFF404040u);
            guiFill(G(cx + 4), G(cy + ItemSize - 7), G(bw * s_charge.share), G(4), 0xFF00FF00u);
        }
    }
    if (n == 0 && haveFont) {
        // Drawn only when the filtered list is empty, in which case the pane holds
        // no cell contents at all, so nothing else can be at this y. (An earlier
        // audit pass flagged this as text-over-text; that was the checker
        // comparing the empty state against the populated one.) The vertical
        // placement is FURNACE_EMPTY_LABEL_TOP, pinned inside the pane by the
        // static_asserts above.
        fontDrawTextShadow(&font, G(paneX), G(FURNACE_EMPTY_LABEL_TOP),
                           "Nothing to smelt", 0xFFB0B0B0u, UI_SCALE);
    }

    const float sx = FURNACE_ING_X;
    const float ingY = FURNACE_ING_Y, fuelY = FURNACE_FUEL_Y;
    const float resX = FURNACE_RES_X, resY = FURNACE_RES_Y;
    drawFurnaceSlot(s, FurnaceTileEntity::SLOT_INGREDIENT, sx, ingY);
    drawFurnaceSlot(s, FurnaceTileEntity::SLOT_FUEL,       sx, fuelY);
    drawFurnaceSlot(s, FurnaceTileEntity::SLOT_RESULT,     resX, resY);

    if (s.haveGui) {
        textureBind(&s.guiAtlas);

        // Flame.  The atlas cells are 16x16, but only a 13x13 block of each is
        // ink: it sits at cell offset (1,1)..(13,13), and the lit cell at
        // (133,24) has the same silhouette as the grey cell at (117,24) (its
        // pixels are a strict superset -- the lit art is one row fatter, which
        // is glow, not a shift).  Drawing is one texel per unit, so the ink
        // spans the 13 units starting at fy+1.
        //
        // The old code asked getLitProgress() for 0..16 and anchored the overlay
        // to src row 24+16=40.  Cell rows 38 and 39 are transparent, so at
        // progress 1 and 2 the overlay emitted a fully transparent quad -- a
        // furnace that was burning showed an entirely dark gauge -- and because
        // the ink stops at row 37 the flame never rose past 13 of its 16 steps,
        // leaving the top three visually identical.  Sizing the gauge to the
        // measured ink makes one step one row of real flame, and keeps the lit
        // flame exactly on the outline it fills.
        const float fx = FURNACE_FLAME_X, fy = FURNACE_FLAME_Y;
        const float fw = FURNACE_FLAME_S;
        const float inkH  = FURNACE_FLAME_INK;
        const float inkTop = fy + 1.0f;                       // dest unit of first ink row
        const float srcInk = GA_SS_FLAME_Y + 1.0f;            // atlas row 25

        spriteDraw(&s.guiAtlas, G(fx), G(fy), G(fw), G(fw),
                   GA_SS_FLAME_X, GA_SS_FLAME_Y, fw, fw, WHITE);

        const int lit = s_furnace->getLitProgress((int)inkH);
        if (lit > 0) {
            spriteDraw(&s.guiAtlas, G(fx), G(inkTop + inkH - lit), G(fw), G((float)lit),
                       GA_SS_FLAME_X + 16.0f, srcInk + inkH - lit,
                       fw, (float)lit, WHITE);
        }

        // Cook-progress arrow.  The arrow cells really are full 22x15 blocks of
        // ink at (158,24) and (158,40), so this one needs no adjustment -- it
        // just has to stay in step with the 22 steps getBurnProgress() asks for.
        const float ax = FURNACE_ARROW_X, ay = FURNACE_ARROW_Y;
        const float aw = FURNACE_ARROW_W, ah = FURNACE_ARROW_H;

        spriteDraw(&s.guiAtlas, G(ax), G(ay), G(aw), G(ah),
                   GA_SS_ARROW_X, GA_SS_ARROW_Y, aw, ah, WHITE);

        const int cook = s_furnace->getBurnProgress((int)aw);
        if (cook > 0)
            // The two arrow cells are 16 atlas rows apart (y=24 and y=40), not
            // 15 -- the second cell starts one row after the first one's ink
            // ends.  Using the cell pitch, not the ink height, is what keeps the
            // cooked portion on the outline.
            spriteDraw(&s.guiAtlas, G(ax), G(ay), G((float)cook), G(ah),
                       GA_SS_ARROW_X, GA_SS_ARROW_Y + 16.0f, (float)cook, ah, WHITE);
    }

    if (s.haveGui) {
        float bx = (s_slotSel == FurnaceTileEntity::SLOT_RESULT) ? resX : sx;
        float by = (s_slotSel == FurnaceTileEntity::SLOT_RESULT) ? resY
                 : (s_slotSel == FurnaceTileEntity::SLOT_FUEL)   ? fuelY : ingY;
        unsigned int tint = (s_focus == 1) ? WHITE : 0xFF808080u;
        textureBind(&s.guiAtlas);
        // 24x24, not 24x25: a square frame around the 20-unit slot (which is
        // itself square).  The extra row only made the bottom edge thicker.
        spriteDraw(&s.guiAtlas, G(bx - FURNACE_SLOT_PAD), G(by - FURNACE_SLOT_PAD),
                   G(FURNACE_SLOT + 4.0f), G(FURNACE_SLOT + 4.0f), GA_SEL_FRAME, tint);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static FurnaceScreen s_furnaceScreen;
Screen& furnaceScreen() { return s_furnaceScreen; }
