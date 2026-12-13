#include <pspctrl.h>
#include <pspgu.h>
#include <psputility.h>
#include <cstdio>
#include <cstring>
#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "client/gui/java_ui.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "gpu/gui_atlas.h"

bool g_paused         = false;
int  g_pauseSel       = 0;
int  g_thirdPerson    = 0;
bool g_quitConfirm    = false;
int  g_quitConfirmSel = 1;
bool g_optionsOpen    = false;

enum {
    PBTN_BACK   = 0,
    PBTN_OPTS   = 1,
    PBTN_SAVE   = 2,
    PBTN_QUIT   = 3
};

static constexpr float P_W    = 200.0f;
static constexpr float P_H    =  20.0f;
static constexpr float P_HALF =  98.0f;
static constexpr float P_GAP  =   4.0f;
static constexpr float P_X    = (480.0f - P_W) * 0.5f;
static constexpr float P_Y0   =  88.0f;
static constexpr float P_STEP =  26.0f;

static_assert(P_Y0 + 2.0f * P_STEP + P_H <= UI_HINTS_Y,
              "pause: Java game menu buttons would overlap the button-hint row");

const char* pausePlayerName() {
    static char s_name[64];
    static bool s_read = false;
    if (!s_read) {
        s_read = true;
        s_name[0] = '\0';
        sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME, s_name, sizeof(s_name));
        if (!s_name[0]) std::snprintf(s_name, sizeof(s_name), "Player");
    }
    return s_name;
}

int pausePlayerList(const char** outNames, bool* outIsLocal, int max) {
    if (max <= 0) return 0;
    outNames[0] = pausePlayerName();
    outIsLocal[0] = true;
    return 1;
}

// Global Java 1.7.10 stone button renderer (replaces PE spritesheet08 tile everywhere!)
void guiTButton(MenuState& s, float x, float y, float w, float h, bool pressed,
                float destCorner) {
    (void)s; (void)destCorner;
    javaDrawButton(x * UI_SCALE, y * UI_SCALE, w * UI_SCALE, h * UI_SCALE, pressed, true);
}

void guiTButtonLabel(MenuState& s, float x, float y, float w, float h,
                     const char* label, bool hovered, bool active, float scale) {
    if (!s.haveFont) return;
    javaDrawButtonLabel(s.font, x * UI_SCALE, y * UI_SCALE, w * UI_SCALE, h * UI_SCALE,
                        label, hovered, active, scale);
}

struct PauseScreen : Screen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void PauseScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    (void)s;
    const int before = g_pauseSel;
    if (g_pauseSel < 0 || g_pauseSel > PBTN_QUIT) g_pauseSel = PBTN_BACK;

    if (pressed & PSP_CTRL_UP) {
        if (g_pauseSel == PBTN_OPTS || g_pauseSel == PBTN_SAVE) g_pauseSel = PBTN_BACK;
        else if (g_pauseSel == PBTN_QUIT) g_pauseSel = PBTN_OPTS;
    }
    if (pressed & PSP_CTRL_DOWN) {
        if (g_pauseSel == PBTN_BACK) g_pauseSel = PBTN_OPTS;
        else if (g_pauseSel == PBTN_OPTS || g_pauseSel == PBTN_SAVE) g_pauseSel = PBTN_QUIT;
    }
    if (pressed & PSP_CTRL_LEFT)  { if (g_pauseSel == PBTN_SAVE) g_pauseSel = PBTN_OPTS; }
    if (pressed & PSP_CTRL_RIGHT) { if (g_pauseSel == PBTN_OPTS) g_pauseSel = PBTN_SAVE; }
    if (g_pauseSel != before) soundPlay("random.click", 1.0f, 1.0f);

    if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_SELECT)) {
        soundPlay("random.click", 1.0f, 1.0f);
        g_paused = false;
        return;
    }

    if (pressed & PSP_CTRL_CROSS) {
        soundPlay("random.click", 1.0f, 1.0f);
        switch (g_pauseSel) {
            case PBTN_BACK:
                g_paused = false;
                break;
            case PBTN_OPTS:
                g_optionsOpen = true;
                g_paused = false;
                break;
            case PBTN_SAVE:
                g_saveRequested = true;
                g_paused = false;
                break;
            case PBTN_QUIT:
                // Pure Java 1.7.10: Save and Quit to Title!
                g_saveRequested = true;
                g_quitAfterSave = true;
                g_paused = false;
                break;
        }
    }

    if (pressed & PSP_CTRL_TRIANGLE) {
        soundPlay("random.click", 1.0f, 1.0f);
        g_isoMapRequested = true;
        g_paused = false;
    }
}

void PauseScreen::renderContent(MenuState& s) {
    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);

    if (s.haveFont) {
        const char* title = "Game menu";
        float tw = (float)fontTextWidth(&font, title);
        fontDrawTextShadow(&font, floorf((480.0f - tw) * 0.5f), 56.0f, title, JAVA_COL_WHITE, 1.0f);

        // Row 0: Back to Game
        javaDrawButton(P_X, P_Y0, P_W, P_H, g_pauseSel == PBTN_BACK);
        javaDrawButtonLabel(font, P_X, P_Y0, P_W, P_H, "Back to Game", g_pauseSel == PBTN_BACK);

        // Row 1: Options... | Save World
        const float y1 = P_Y0 + P_STEP;
        javaDrawButton(P_X, y1, P_HALF, P_H, g_pauseSel == PBTN_OPTS);
        javaDrawButtonLabel(font, P_X, y1, P_HALF, P_H, "Options...", g_pauseSel == PBTN_OPTS);

        const float sx = P_X + P_HALF + P_GAP;
        javaDrawButton(sx, y1, P_HALF, P_H, g_pauseSel == PBTN_SAVE);
        javaDrawButtonLabel(font, sx, y1, P_HALF, P_H, "Save World", g_pauseSel == PBTN_SAVE);

        // Row 2: Save and Quit to Title
        const float y2 = P_Y0 + P_STEP * 2.0f;
        javaDrawButton(P_X, y2, P_W, P_H, g_pauseSel == PBTN_QUIT);
        javaDrawButtonLabel(font, P_X, y2, P_W, P_H, "Save and Quit to Title",
                            g_pauseSel == PBTN_QUIT);
    }

    ButtonHint h[3];
    int n = 0;
    h[n++] = menuFaceHint(true, "Select");
    h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Isometric Photo" };
    h[n++] = menuFaceHint(false, "Back to Game");
    buttonHintsDraw(s, h, n);

    sceGuEnable(GU_DEPTH_TEST);
}

static PauseScreen s_pauseScreen;
Screen& pauseScreen() { return s_pauseScreen; }
