#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include "gpu/gu.h"
#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/gui/screens/world_icons.h"
#include "client/gui/java_ui.h"
#include "world/level/levelgen/level_source.h"
#include "gpu/sprite.h"

// Pure Java 1.7.10 GuiSelectWorld (480x272 screen pixels)
static constexpr float W_TOP_H   =  28.0f;
static constexpr float W_BOT_H   =  66.0f; // 206..272 (buttons 210..248, hints 255..270)
static constexpr float W_LIST_Y  = W_TOP_H;
static constexpr float W_LIST_H  = 272.0f - W_TOP_H - W_BOT_H;
static constexpr float W_LIST_W  = 280.0f;
static constexpr float W_LIST_X  = (480.0f - W_LIST_W) * 0.5f;
static constexpr float W_ROW_H   =  34.0f;

static constexpr float W_BTN_W   = 150.0f;
static constexpr float W_BTN_H   =  18.0f;
static constexpr float W_BTN_GAP =   8.0f;
static constexpr float W_BTN_X0  = (480.0f - (W_BTN_W * 2.0f + W_BTN_GAP)) * 0.5f;
static constexpr float W_BTN_Y0  = 212.0f;
static constexpr float W_BTN_Y1  = 234.0f;

static_assert(W_BTN_Y1 + W_BTN_H <= UI_HINTS_Y,
              "worlds: bottom Java buttons would overlap the button-hint row");

// s.uiRow: 0 = world list, 1 = bottom buttons (s.topSelected: 0=Play, 1=Create, 2=Delete, 3=Cancel)
struct WorldsScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void WorldsScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    javaDrawDirtList(s, W_TOP_H, W_BOT_H);
    sceGuEnable(GU_DEPTH_TEST);
}

void WorldsScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    WorldList& worlds = s.worlds;
    if (worlds.count <= 0) {
        s.worldSelected = 0;
        s.uiRow = 1;
        // Never leave focus stranded on disabled Play (0) or Delete (2) when no worlds exist
        if (s.topSelected != 1 && s.topSelected != 3) s.topSelected = 1;
    } else if (s.worldSelected >= worlds.count) {
        s.worldSelected = worlds.count - 1;
    }

    if (s.uiRow != 0 && s.uiRow != 1) s.uiRow = (worlds.count > 0) ? 0 : 1;

    if (s.uiRow == 0) {
        if (pressed & PSP_CTRL_UP) {
            if (s.worldSelected > 0) s.worldSelected--;
        }
        if (pressed & PSP_CTRL_DOWN) {
            if (s.worldSelected + 1 < worlds.count) s.worldSelected++;
            else { s.uiRow = 1; s.topSelected = 0; }
        }
        if (pressed & PSP_CTRL_RIGHT) { s.uiRow = 1; s.topSelected = 1; }
        if (pressed & PSP_CTRL_CROSS) {
            if (worlds.count > 0 && s.worldSelected < worlds.count) {
                snprintf(s.statusMsg, sizeof(s.statusMsg), "Loading: %s", worlds.names[s.worldSelected]);
                s.screen = SCREEN_GAME;
            }
        }
        if (pressed & PSP_CTRL_TRIANGLE) {
            createFormReset(s);
            s.screen = SCREEN_CREATE;
        }
        if (pressed & PSP_CTRL_SQUARE && worlds.count > 0) {
            s.screen = SCREEN_DELETE;
            s.deleteSelected = 1;
        }
    } else {
        int& b = s.topSelected;
        const bool hasWorld = (worlds.count > 0 && s.worldSelected < worlds.count);
        if (b < 0 || b > 3) b = hasWorld ? 0 : 1;
        if (!hasWorld && (b == 0 || b == 2)) b = 1;
        if (pressed & PSP_CTRL_LEFT) {
            if (hasWorld) {
                if (b == 1) b = 0;
                else if (b == 3) b = 2;
            }
        }
        if (pressed & PSP_CTRL_RIGHT) {
            if (b == 0) b = 1;
            else if (b == 2) b = 3;
        }
        if (pressed & PSP_CTRL_UP) {
            if (b == 2) b = hasWorld ? 0 : 1;
            else if (b == 3) b = 1;
            else if (hasWorld) s.uiRow = 0;
        }
        if (pressed & PSP_CTRL_DOWN) {
            if (b == 0) b = hasWorld ? 2 : 3;
            else if (b == 1) b = 3;
        }
        if (pressed & PSP_CTRL_CROSS) {
            if (b == 0 && hasWorld) {
                snprintf(s.statusMsg, sizeof(s.statusMsg), "Loading: %s", worlds.names[s.worldSelected]);
                s.screen = SCREEN_GAME;
            } else if (b == 1) {
                createFormReset(s);
                s.screen = SCREEN_CREATE;
            } else if (b == 2 && hasWorld) {
                s.screen = SCREEN_DELETE;
                s.deleteSelected = 1;
            } else if (b == 3) {
                s.screen = SCREEN_TITLE;
            }
        }
    }

    if (pressed & PSP_CTRL_CIRCLE) {
        s.screen = SCREEN_TITLE;
    }
}

void WorldsScreen::renderContent(MenuState& s) {
    Font& font = s.font;
    WorldList& worlds = s.worlds;
    sceGuDisable(GU_DEPTH_TEST);

    // Ensure visual focus also snaps off disabled buttons on the very first frame
    if (worlds.count <= 0) {
        s.uiRow = 1;
        if (s.topSelected != 1 && s.topSelected != 3) s.topSelected = 1;
    }

    if (s.haveFont) {
        const char* title = "Select World";
        float tw = (float)fontTextWidth(&font, title);
        fontDrawTextShadow(&font, floorf((480.0f - tw) * 0.5f), 10.0f, title, JAVA_COL_WHITE, 1.0f);
    }

    // Vertical scrollable Java world list
    const float contentH = (float)worlds.count * W_ROW_H + 8.0f;
    float targetY = (float)s.worldSelected * W_ROW_H - (W_LIST_H - W_ROW_H) * 0.5f;
    float maxScroll = contentH - W_LIST_H;
    if (maxScroll < 0.0f) maxScroll = 0.0f;
    if (targetY < 0.0f) targetY = 0.0f;
    if (targetY > maxScroll) targetY = maxScroll;
    s.listScrollX += (targetY - s.listScrollX) * 0.35f;
    if (fabsf(targetY - s.listScrollX) < 0.5f) s.listScrollX = targetY;

    sceGuScissor(0, (int)W_LIST_Y, 480, (int)W_LIST_H);
    if (worlds.count == 0 && s.haveFont) {
        const char* empty = "No worlds yet - press X on Create New World";
        float ew = (float)fontTextWidth(&font, empty);
        fontDrawTextShadow(&font, floorf((480.0f - ew) * 0.5f),
                           W_LIST_Y + W_LIST_H * 0.5f - 4.0f, empty, JAVA_COL_LABEL, 1.0f);
    } else if (s.haveFont) {
        for (int i = 0; i < worlds.count; i++) {
            float ry = W_LIST_Y + 4.0f + (float)i * W_ROW_H - s.listScrollX;
            if (ry + W_ROW_H < W_LIST_Y || ry > W_LIST_Y + W_LIST_H) continue;
            bool sel = (i == s.worldSelected);
            if (sel) {
                unsigned int border = (s.uiRow == 0) ? JAVA_COL_WHITE : JAVA_RGB(128, 128, 128);
                guiFill(W_LIST_X - 2.0f, ry - 1.0f, W_LIST_W + 4.0f, W_ROW_H - 1.0f, border);
                guiFill(W_LIST_X - 1.0f, ry, W_LIST_W + 2.0f, W_ROW_H - 3.0f, JAVA_COL_BLACK);
            }
            float textX = W_LIST_X + 4.0f;
            float textW = W_LIST_W - 8.0f;
            Texture* icon = worldIcon(worlds.names[i]);
            if (icon && icon->data) {
                const float iconSz = 28.0f;
                const float ix = W_LIST_X + 2.0f;
                const float iy = floorf(ry + 2.0f);
                guiFill(ix - 1.0f, iy - 1.0f, iconSz + 2.0f, iconSz + 2.0f, JAVA_RGB(64, 64, 64));
                textureBind(icon);
                spriteDraw(icon, ix, iy, iconSz, iconSz,
                           0.0f, 0.0f, (float)icon->realW, (float)icon->realH, WHITE);
                textX = W_LIST_X + iconSz + 8.0f;
                textW = W_LIST_W - iconSz - 12.0f;
            }
            const char* name = worlds.displayNames[i][0] ? worlds.displayNames[i] : worlds.names[i];
            const char* folder = worlds.names[i];
            const char* date = worlds.dates[i];
            const char* mode = (worlds.gameModes[i] == 1) ? "Creative Mode" : "Survival Mode";
            fontDrawTextClipped(&font, textX, ry + 3.0f, name,
                                JAVA_COL_WHITE, 1.0f, textW);
            char sub1[160];
            if (date && date[0]) snprintf(sub1, sizeof(sub1), "%s (%s)", folder, date);
            else                 snprintf(sub1, sizeof(sub1), "%s", folder);
            fontDrawTextClipped(&font, textX, ry + 13.0f, sub1,
                                JAVA_RGB(128, 128, 128), 1.0f, textW);
            fontDrawTextClipped(&font, textX, ry + 22.0f, mode,
                                JAVA_RGB(128, 128, 128), 1.0f, textW);
        }
    }
    sceGuScissor(0, 0, 480, 272);

    if (maxScroll > 0.0f) {
        guiScrollbar(W_LIST_X + W_LIST_W + 8.0f, W_LIST_Y + 4.0f, 6.0f, W_LIST_H - 8.0f,
                     contentH, s.listScrollX);
    }

    // Bottom 2x2 Java 1.7.10 buttons
    if (s.haveFont) {
        const bool hasWorld = (worlds.count > 0 && s.worldSelected < worlds.count);
        const char* labels[4] = {
            "Play Selected World", "Create New World",
            "Delete",              "Cancel"
        };
        const bool active[4] = { hasWorld, true, hasWorld, true };
        for (int i = 0; i < 4; i++) {
            float bx = W_BTN_X0 + (float)(i % 2) * (W_BTN_W + W_BTN_GAP);
            float by = (i < 2) ? W_BTN_Y0 : W_BTN_Y1;
            bool hov = (s.uiRow == 1 && s.topSelected == i && active[i]);
            javaDrawButton(bx, by, W_BTN_W, W_BTN_H, hov, active[i]);
            javaDrawButtonLabel(font, bx, by, W_BTN_W, W_BTN_H, labels[i], hov, active[i], 1.0f);
        }
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static WorldsScreen s_worldsScreen;
Screen& worldsScreen() { return s_worldsScreen; }
