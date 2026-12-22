#include <pspctrl.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstring>
#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/gui/screens/skin_page.h"
#include "client/gui/java_ui.h"
#include "gpu/sprite.h"
#include "platform/path.h"

static char s_splash[128] = "Java Edition on PSP!";
static bool s_splashPicked = false;

static void pickSplash(unsigned seed) {
    s_splashPicked = true;
    FILE* f = fopen(assetPath("data/splashes.txt"), "r");
    if (!f) return;
    char line[128];
    unsigned n = 0;
    while (fgets(line, sizeof(line), f)) {
        char* e = line + strlen(line);
        while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = '\0';
        if (line[0] == '\0' || line[0] == '#') continue;
        seed = seed * 1664525u + 1013904223u;
        if (seed % ++n == 0) strcpy(s_splash, line);
    }
    fclose(f);
}

// Pure Java 1.7.10 GuiMainMenu layout (480x272 screen pixels):
//   Row 0: Singleplayer         (200x20, centered)
//   Row 1: Multiplayer          (200x20, centered)
//   Row 2: Player Skins         (200x20, centered)
//   Row 3: Options... (98x20) | Quit Game (98x20)
enum {
    BTN_SINGLEPLAYER = 0,
    BTN_MULTIPLAYER  = 1,
    BTN_SKINS        = 2,
    BTN_OPTIONS      = 3,
    BTN_QUIT         = 4
};

static constexpr float JBTN_W    = 200.0f;
static constexpr float JBTN_H    =  20.0f;
static constexpr float JBTN_HALF =  98.0f;
static constexpr float JBTN_GAP  =   4.0f;
static constexpr float JBTN_X    = (480.0f - JBTN_W) * 0.5f;
static constexpr float JBTN_Y0   = 112.0f;
static constexpr float JBTN_STEP =  24.0f;

static_assert(JBTN_Y0 + 3.0f * JBTN_STEP + 6.0f + JBTN_H <= UI_HINTS_Y,
              "title: Java main menu buttons would overlap the bottom hint row");

struct TitleScreen : Screen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void TitleScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    if (skinPageIsOpen()) { skinPageInput(s, pressed); return; }

    int& selected = s.selected;
    if (selected < 0 || selected > BTN_QUIT) selected = BTN_SINGLEPLAYER;

    if (pressed & PSP_CTRL_UP) {
        if (selected == BTN_MULTIPLAYER) selected = BTN_SINGLEPLAYER;
        else if (selected == BTN_SKINS)  selected = BTN_MULTIPLAYER;
        else if (selected == BTN_OPTIONS || selected == BTN_QUIT) selected = BTN_SKINS;
    }
    if (pressed & PSP_CTRL_DOWN) {
        if (selected == BTN_SINGLEPLAYER)     selected = BTN_MULTIPLAYER;
        else if (selected == BTN_MULTIPLAYER) selected = BTN_SKINS;
        else if (selected == BTN_SKINS)       selected = BTN_OPTIONS;
    }
    if (pressed & PSP_CTRL_LEFT) {
        if (selected == BTN_QUIT) selected = BTN_OPTIONS;
    }
    if (pressed & PSP_CTRL_RIGHT) {
        if (selected == BTN_OPTIONS) selected = BTN_QUIT;
    }

    if (pressed & PSP_CTRL_CROSS) {
        s.statusMsg[0] = '\0';
        switch (selected) {
            case BTN_SINGLEPLAYER:
                s.uiRow = (s.worlds.count > 0) ? 0 : 1;
                s.topSelected = (s.worlds.count > 0) ? 0 : 1;
                s.screen = SCREEN_WORLDS;
                break;
            case BTN_MULTIPLAYER:
                s.screen = SCREEN_JOIN;
                break;
            case BTN_SKINS:
                skinPageOpen();
                break;
            case BTN_OPTIONS:
                s.optFocus = 1;
                s.optTabHighlight = s.optCategory;
                s.optItemHighlight = 0;
                s.screen = SCREEN_OPTIONS;
                break;
            case BTN_QUIT:
                sceKernelExitGame();
                break;
        }
    }
}

void TitleScreen::renderContent(MenuState& s) {
    if (skinPageIsOpen()) { skinPageRender(s); return; }

    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);

    // Centered 1:1 pixel-crisp Java 1.7.10 Minecraft logo
    // (panoramaRender() already draws the Java top-to-bottom vignette)
    float logoW = 274.0f, logoH = 44.0f;
    if (s.haveLogo && s.logo.realW > 0 && s.logo.realH > 0) {
        float scale = 1.0f;
        if ((float)s.logo.realW > 300.0f) scale = 274.0f / (float)s.logo.realW;
        logoW = floorf((float)s.logo.realW * scale + 0.5f);
        logoH = floorf((float)s.logo.realH * scale + 0.5f);
        float lx = floorf((480.0f - logoW) * 0.5f);
        float ly = 26.0f;
        textureBind(&s.logo);
        spriteDraw(&s.logo, lx, ly, logoW, logoH,
                   0, 0, (float)s.logo.realW, (float)s.logo.realH, WHITE);

        // Classic Java bouncing yellow splash text (-20 deg) anchored to logo corner
        if (s.haveFont) {
            if (!s_splashPicked)
                pickSplash((unsigned)time(0) * 2654435761u + sceKernelGetSystemTimeLow());
            float t = (float)sceKernelGetSystemTimeLow() * 1e-6f;
            float pulse = 1.25f - fabsf(sinf(t * 3.14159265f * 2.0f) * 0.08f);
            float rawLen = (float)fontTextWidth(&font, s_splash);
            float fit = (rawLen > 0.0f) ? (134.0f / (rawLen * pulse)) : 1.0f;
            if (fit > 1.0f) fit = 1.0f;
            fontDrawTransformed(&font, lx + logoW - 28.0f, ly + logoH - 2.0f,
                                s_splash, JAVA_RGB(255, 255, 0),
                                -20.0f, pulse * fit, true);
        }
    }

    // Java 1.7.10 stone buttons
    if (s.haveFont) {
        const float y0 = JBTN_Y0;
        const float y1 = JBTN_Y0 + JBTN_STEP;
        const float y2 = JBTN_Y0 + JBTN_STEP * 2.0f;
        const float y3 = JBTN_Y0 + JBTN_STEP * 3.0f + 6.0f;

        javaDrawButton(JBTN_X, y0, JBTN_W, JBTN_H, s.selected == BTN_SINGLEPLAYER);
        javaDrawButtonLabel(font, JBTN_X, y0, JBTN_W, JBTN_H, "Singleplayer",
                            s.selected == BTN_SINGLEPLAYER);

        javaDrawButton(JBTN_X, y1, JBTN_W, JBTN_H, s.selected == BTN_MULTIPLAYER);
        javaDrawButtonLabel(font, JBTN_X, y1, JBTN_W, JBTN_H, "Multiplayer",
                            s.selected == BTN_MULTIPLAYER);

        javaDrawButton(JBTN_X, y2, JBTN_W, JBTN_H, s.selected == BTN_SKINS);
        javaDrawButtonLabel(font, JBTN_X, y2, JBTN_W, JBTN_H, "Player Skins",
                            s.selected == BTN_SKINS);

        javaDrawButton(JBTN_X, y3, JBTN_HALF, JBTN_H, s.selected == BTN_OPTIONS);
        javaDrawButtonLabel(font, JBTN_X, y3, JBTN_HALF, JBTN_H, "Options...",
                            s.selected == BTN_OPTIONS);

        const float qx = JBTN_X + JBTN_HALF + JBTN_GAP;
        javaDrawButton(qx, y3, JBTN_HALF, JBTN_H, s.selected == BTN_QUIT);
        javaDrawButtonLabel(font, qx, y3, JBTN_HALF, JBTN_H, "Quit Game",
                            s.selected == BTN_QUIT);

        // Java 1.7.10 bottom-left version & bottom-right copyright (above hints row)
        const char* ver = "Minecraft 1.7.10 (PSP)";
        fontDrawTextShadow(&font, 4.0f, UI_HINTS_Y - 12.0f, ver, JAVA_COL_WHITE, 1.0f);

        const char* copy = "Copyright Mojang AB. Do not distribute!";
        float cw = (float)fontTextWidth(&font, copy);
        fontDrawTextShadow(&font, 476.0f - cw, UI_HINTS_Y - 12.0f, copy, JAVA_COL_WHITE, 1.0f);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static TitleScreen s_titleScreen;
Screen& titleScreen() { return s_titleScreen; }
