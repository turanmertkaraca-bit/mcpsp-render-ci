
#include <pspctrl.h>
#include <pspgu.h>
#include "gpu/gu.h"
#include <cstdio>
#include <cstring>
#include <cmath>

#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "world/level/levelgen/level_source.h"
#include "gpu/sprite.h"
#include "client/gui/screens/world_icons.h"

// ---------------------------------------------------------------------------
// Layout invariants for the world list.
//
// The delete (Trash) touch button is the lowest thing this screen draws, and it
// used to be bottom-pinned to the frame: y = VH*UI_SCALE - 52 - 2 = 218..270.
// The button-hint row starts at UI_HINTS_Y = 255, so 15px of the button were
// painted UNDER the hints -- the same class of failure the crafting tabs had.
//
// It is now pinned to the hint row instead, and drawn at 1:1 rather than 2x.
//
// Why 1:1 and not "keep 2x, just move it up": the vertical band between the last
// line of the card text (y=216) and the hint row (y=255) is 39px, and the 2x
// button is 52px tall. There is no position at which a 2x button fits that band,
// and moving it sideways would put it over the neighbouring card. touchgui.png's
// delete cell is natively 26x26, so 1:1 is also the only scale that does not
// resample the art at all (the old 2x was a nearest-neighbour blow-up).
//
// The key numbers: a 26px cell, 2px above the hints, occupies 227..253 -- 11px
// below the card text and 2px above the hint row.
// ---------------------------------------------------------------------------
static constexpr float WORLDS_DEL_CELL  = 26.0f;   // one touchgui.png cell
static constexpr float WORLDS_DEL_GAP   =  2.0f;   // clearance above the hint row
static constexpr float WORLDS_DEL_Y     = UI_HINTS_Y - WORLDS_DEL_CELL - WORLDS_DEL_GAP;

static_assert(WORLDS_DEL_Y + WORLDS_DEL_CELL <= UI_HINTS_Y,
              "worlds: the delete button would overlap the button-hint row");
static_assert(WORLDS_DEL_Y >= 0.0f, "worlds: the delete button would be off the top");

// The list text is four stacked lines starting at TEXT_Y0 = 139px. Each line is
// 8*listText + floor(listText) tall, plus a gap. The stack must end above the
// delete button, or the "Survival"/"Creative" mode line sits in the button.
static constexpr float WORLDS_LIST_TEXT_S = 2.0f;
static constexpr float WORLDS_TEXT_Y0     = 139.0f;
static constexpr float WORLDS_LINE_GAP    = 2.0f;
static constexpr float worldsLineH() {
    // 8px glyph cell + the shadow offset (floorf(scale), at least 1) + a gap.
    return 8.0f * WORLDS_LIST_TEXT_S + (float)(int)WORLDS_LIST_TEXT_S + WORLDS_LINE_GAP;
}
// Four lines: name, date, folder, game mode.
static_assert(WORLDS_TEXT_Y0 + 4.0f * worldsLineH() <= WORLDS_DEL_Y,
              "worlds: the world-list text would run into the delete button");

// The card column's own bounds. rowY is the vertical anchor every card element is
// measured from, so it is a file-scope constant now rather than a literal inside
// renderContent(). The text-stack assert above only covers the four world-list
// lines, which are anchored at TEXT_Y0; these two elements are measured from rowY
// instead and would otherwise be free to move into the hint row.
static constexpr float WORLDS_ROW_Y     = 36.0f;
static constexpr float WORLDS_LIST_SCALE = 0.88f;
static constexpr float WORLDS_CARD_ICON  = 54.0f * WORLDS_LIST_TEXT_S;   // iconPx
static constexpr float WORLDS_CN_ICON_Y  = (WORLDS_ROW_Y + 4.0f * WORLDS_LIST_SCALE) * UI_SCALE;
static constexpr float WORLDS_CN_LABEL_Y = WORLDS_CN_ICON_Y + WORLDS_CARD_ICON + 4.0f;
// The "Create new" label is drawn with fontDrawTextShadow() at WORLDS_LIST_TEXT_S.
static_assert(WORLDS_CN_LABEL_Y + 8.0f * WORLDS_LIST_TEXT_S + WORLDS_LIST_TEXT_S
                  <= UI_HINTS_Y,
              "worlds: the 'Create new' card label would overlap the button-hint row");
// The selected card's frame is the tallest card element: it starts 16*scale above
// rowY and runs 92*scale below it, drawn as a 1px border.
static constexpr float WORLDS_CARD_BOT =
    (WORLDS_ROW_Y + 92.0f * WORLDS_LIST_SCALE) * UI_SCALE;
static_assert(WORLDS_CARD_BOT <= UI_HINTS_Y,
              "worlds: the selected world card would overlap the button-hint row");

struct WorldsScreen : Screen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void WorldsScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int ) {
    WorldList& worlds = s.worlds;
    int& worldSelected = s.worldSelected;
    int& uiRow = s.uiRow;
    int& topSelected = s.topSelected;
    int& deleteSelected = s.deleteSelected;
    char (&statusMsg)[128] = s.statusMsg;
    AppScreen& screen = s.screen;

    int numEntries = worlds.count + 1;

    if (pressed & PSP_CTRL_DOWN) {
        if (uiRow == 0) uiRow = 1;
        else if (uiRow == 1 && worldSelected < worlds.count) uiRow = 2;
    }
    if (pressed & PSP_CTRL_UP) {
        if (uiRow == 2) uiRow = 1;
        else if (uiRow == 1) uiRow = 0;
    }
    if (pressed & PSP_CTRL_RIGHT) {
        if (uiRow == 0) topSelected = 1;
        else if (uiRow == 1) {
            if (worldSelected < numEntries - 1) worldSelected++;
        }
    }
    if (pressed & PSP_CTRL_LEFT) {
        if (uiRow == 0) topSelected = 0;
        else if (uiRow == 1) {
            if (worldSelected > 0) worldSelected--;
        }
    }

    if (pressed & PSP_CTRL_CIRCLE)
        screen = SCREEN_TITLE;

    if (pressed & PSP_CTRL_CROSS) {
        if (uiRow == 0) {
            if (topSelected == 0) screen = SCREEN_TITLE;
            else {
                createFormReset(s);
                screen = SCREEN_CREATE;
            }
        } else if (uiRow == 1) {
            if (worldSelected < worlds.count) {
                snprintf(statusMsg, sizeof(statusMsg), "Loading: %s", worlds.names[worldSelected]);
                screen = SCREEN_GAME;
            } else {
                createFormReset(s);
                screen = SCREEN_CREATE;
            }
        } else if (uiRow == 2) {
            screen = SCREEN_DELETE;
            deleteSelected = 1;
        }
    }
}

void WorldsScreen::renderContent(MenuState& s) {
    Font& font = s.font; bool haveFont = s.haveFont;
    bool haveGui = s.haveGui;
    bool haveBg = s.haveBg;
    Texture& touchGui = s.touchGui; bool haveTouch = s.haveTouch;
    Texture& defaultWorld = s.defaultWorld; bool haveDefaultWorld = s.haveDefaultWorld;
    WorldList& worlds = s.worlds;
    int& worldSelected = s.worldSelected;
    int& uiRow = s.uiRow;
    int& topSelected = s.topSelected;
    float& listScrollX = s.listScrollX;

    if (haveGui && haveTouch && haveFont && haveDefaultWorld && haveBg) {
        sceGuDisable(GU_DEPTH_TEST);

        const float listScale = WORLDS_LIST_SCALE;

        const float listText = 2.0f;
        const float itemWidthV = 120.0f * listScale;
        float targetScrollX = worldSelected * itemWidthV;

        listScrollX += (targetScrollX - listScrollX) * (1.0f - powf(0.7f, (float)guFrameSteps()));
        if (listScrollX > targetScrollX - 0.5f && listScrollX < targetScrollX + 0.5f) {
            listScrollX = targetScrollX;
        }

        int numEntries = worlds.count + 1;

        float rowY = WORLDS_ROW_Y;

        for (int i = 0; i < numEntries; i++) {
            float xOffsetV = (i * itemWidthV) - listScrollX;
            float xCenterV = VW / 2.0f + xOffsetV;
            float xV = xCenterV - itemWidthV / 2.0f;

            float dist = (xCenterV > VW / 2.0f) ? (xCenterV - VW / 2.0f) : (VW / 2.0f - xCenterV);
            float a0 = 1.1f - dist * 0.0055f;
            if (a0 > 1.0f) a0 = 1.0f;
            if (a0 < 0.2f) a0 = 0.2f;

            bool isSelected = (i == worldSelected);
            bool isListActive = (uiRow == 1);
            bool isHovered = (isSelected && isListActive);

            unsigned int alpha = (unsigned int)(255.0f * a0);
            unsigned int colWhite = (alpha << 24) | 0xFFFFFFu;
            unsigned int colGrey  = (alpha << 24) | 0xA0A0A0u;
            unsigned int colTitle = (alpha << 24) | (isHovered ? 0xA0FFFFu : 0xFFFFFFu);

            if (isSelected) {
                float y0V = rowY - 16.0f * listScale;
                float y1V = rowY + 92.0f * listScale;
                unsigned int borderRGB = isHovered ? 0xFFFFFFu : 0x808080u;
                unsigned int borderColor = (alpha << 24) | borderRGB;

                const unsigned int ROW_FILL_ALPHA = 0xC8;
                unsigned int bgColor = ((alpha * ROW_FILL_ALPHA / 255) << 24) | 0x2D2D2Du;

                const float bw = 1.0f;
                const float cx = xV - bw, cy = y0V;
                const float cw = itemWidthV + bw * 2.0f, ch = y1V - y0V;
                drawRect(cx * UI_SCALE, cy * UI_SCALE, cw * UI_SCALE, bw * UI_SCALE, borderColor);
                drawRect(cx * UI_SCALE, (cy + ch - bw) * UI_SCALE, cw * UI_SCALE, bw * UI_SCALE, borderColor);
                drawRect(cx * UI_SCALE, cy * UI_SCALE, bw * UI_SCALE, ch * UI_SCALE, borderColor);
                drawRect((cx + cw - bw) * UI_SCALE, cy * UI_SCALE, bw * UI_SCALE, ch * UI_SCALE, borderColor);

                drawRect(xV * UI_SCALE, (y0V + bw) * UI_SCALE, itemWidthV * UI_SCALE,
                         (ch - bw * 2.0f) * UI_SCALE, bgColor);
            }

            if (i < worlds.count) {

                int iconDist = i > worldSelected ? i - worldSelected : worldSelected - i;
                Texture* img = iconDist <= 1 ? worldIcon(worlds.names[i]) : 0;
                if (!img) img = &defaultWorld;
                textureBind(img);

                float imgW = 64.0f * listScale, imgH = 45.0f * listScale;
                float imgX = xCenterV - imgW / 2.0f;
                float imgY = rowY - 8.0f * listScale;

                float srcX = 0.0f, srcY = 0.0f;
                float srcW = (float)img->realW, srcH = (float)img->realH;
                const float wantAspect = imgW / imgH;
                if (srcW > srcH * wantAspect) {
                    float w = srcH * wantAspect;
                    srcX = (srcW - w) * 0.5f; srcW = w;
                } else {
                    float h = srcW / wantAspect;
                    srcY = (srcH - h) * 0.5f; srcH = h;
                }

                spriteDraw(img, imgX * UI_SCALE, imgY * UI_SCALE, imgW * UI_SCALE, imgH * UI_SCALE,
                           srcX, srcY, srcW, srcH, colWhite);

                float xText = xCenterV - 55.0f * listScale;

                const float rowTextMaxW = (120.0f - 10.0f) * listScale * UI_SCALE / listText;

                const float TEXT_Y0    = 139.0f;
                const float SHADOW     = 2.0f;
                const float GAP_NAME   = 3.0f;
                const float GAP_DATE   = 2.0f;
                const float GAP_FOLDER = 2.0f;

                #define LINE_BOTTOM(y, str) ((y) + fontTextInkRows(&font, (str)) * listText + SHADOW)
                const char* t0 = worlds.displayNames[i];
                const char* t1 = worlds.dates[i];
                const char* t2 = worlds.names[i];
                const char* t3 = worlds.gameModes[i] == 1 ? "Creative" : "Survival";
                const float TEXT_Y1 = LINE_BOTTOM(TEXT_Y0, t0) + GAP_NAME;
                const float TEXT_Y2 = LINE_BOTTOM(TEXT_Y1, t1) + GAP_DATE;
                const float TEXT_Y3 = LINE_BOTTOM(TEXT_Y2, t2) + GAP_FOLDER;
                #undef LINE_BOTTOM

                fontDrawTextClipped(&font, xText * UI_SCALE, TEXT_Y0, t0, colTitle, listText, rowTextMaxW);

                fontDrawTextClipped(&font, xText * UI_SCALE, TEXT_Y1, t1, colGrey, listText, rowTextMaxW);

                fontDrawTextClipped(&font, xText * UI_SCALE, TEXT_Y2, t2, colGrey, listText, rowTextMaxW);

                fontDrawTextShadow(&font, xText * UI_SCALE, TEXT_Y3, t3, colGrey, listText);
            } else {

                textureBind(&touchGui);

                const float iconPx = 54.0f * listText;
                float iconX = xCenterV * UI_SCALE - iconPx / 2.0f;
                float iconY = (rowY + 4.0f * listScale) * UI_SCALE;
                float iconV = isHovered ? 86.0f : 32.0f;
                spriteDraw(&touchGui, iconX, iconY, iconPx, iconPx,
                           168.0f, iconV, 54.0f, 54.0f, colWhite);

                const char* cn = "Create new";

                float cnw = fontTextWidth(&font, cn) * listText;

                fontDrawTextShadow(&font, xCenterV * UI_SCALE - cnw / 2.0f,
                                   iconY + iconPx + 4.0f, cn, colTitle, listText);
            }
        }

        if (worlds.count > 0 && worldSelected < worlds.count) {
            bool delHovered = (uiRow == 2);
            textureBind(&touchGui);

            // 1:1 cell, pinned above the hint row. See WORLDS_DEL_* at the top.
            const float X_CELL = WORLDS_DEL_CELL;
            const float X_ZOOM = 1.0f;
            const float btnPx  = X_CELL * X_ZOOM;
            const float btnX   = floorf((VW * UI_SCALE - btnPx) / 2.0f);

            const float btnY   = WORLDS_DEL_Y;

            const float INSET  = delHovered ? 2.0f : 0.0f;

            textureBind(&touchGui);
            spriteDraw(&touchGui, btnX + INSET, btnY + INSET,
                       btnPx - INSET * 2.0f, btnPx - INSET * 2.0f,
                       delHovered ? 158.0f : 132.0f, 0.0f, X_CELL, X_CELL, WHITE);
        }

        {

            float lb = 4.0f * MENU_PX + menuBarButtonW(s, "Back");
            float rb = VW - 4.0f * MENU_PX - menuBarButtonW(s, "Create new");
            // Java 1.7.10 selectWorld.title = "Select World".
            drawMenuHeader(s, "Select World", 0.0f, VW, MENU_BAR_H, MENU_BAR_TEXT, lb, rb - lb);
        }
        {
            float bw = menuBarButtonW(s, "Back");
            menuBarButton(s, 4.0f * MENU_PX, bw, "Back", uiRow == 0 && topSelected == 0);
            float cw = menuBarButtonW(s, "Create new");
            menuBarButton(s, VW - cw - 4.0f * MENU_PX, cw, "Create new",
                          uiRow == 0 && topSelected == 1);
        }

        sceGuEnable(GU_DEPTH_TEST);
    }
}

static WorldsScreen s_worldsScreen;
Screen& worldsScreen() { return s_worldsScreen; }
