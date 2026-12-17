
#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>

#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "platform/time.h"
#include "gpu/gui_atlas.h"
#include "client/gui/hud.h"
#include "client/gui/inventory_ui.h"

bool g_deadScreen = false;
static int   s_deadSel  = 0;
static float s_openTime = 0.0f;

static constexpr float DEAD_WAIT = 1.5f;

// ---------------------------------------------------------------------------
// Death screen geometry, all of it compile-time.
//
// Java 1.7.10's GuiGameOver pushes glScalef(2,2,2), draws the title centred at
// logical y=30 (60 real px) and a scale-2 "Score" line, then GuiGameOver's two
// buttons. Every one of these is a fixed number, so the stacking can be pinned
// at compile time -- the whole failure mode here is "two strings on the same
// baseline", which the title's 4x drop shadow had already caused once (at 44 the
// score's first four ink rows were painted inside the title's shadow).
//
// Rows a string inks: the font cell is 8px and fontDrawTextShadow() pushes the
// shadow by floor(scale), so a line drawn at scale s covers 8*s + floor(s) rows.
// ---------------------------------------------------------------------------
static constexpr float DEAD_TITLE_Y  = 30.0f;    // logical; *UI_SCALE at draw time
static constexpr float DEAD_TITLE_S  = UI_SCALE * 2.0f;
static constexpr float DEAD_SCORE_Y  = 48.0f;
static constexpr float DEAD_BTN_Y    = 64.0f;
static constexpr float DEAD_BTN_W    = 90.0f;
static constexpr float DEAD_BTN_H    = 20.0f;
static constexpr float DEAD_BTN_GAP  = 12.0f;

static constexpr float deadTextInk(float s) {
    return 8.0f * s + (s < 1.0f ? 1.0f : (float)(int)s);
}
// The score line must clear the title's shadow: this is the exact bug the 44 -> 48
// comment in renderContent() records.
static_assert(DEAD_TITLE_Y * UI_SCALE + deadTextInk(DEAD_TITLE_S)
                  <= DEAD_SCORE_Y * UI_SCALE,
              "dead: the score line would be drawn inside the title's drop shadow");
// The buttons must clear the score line.
static_assert(DEAD_SCORE_Y * UI_SCALE + deadTextInk(UI_SCALE) <= DEAD_BTN_Y * UI_SCALE,
              "dead: the buttons would be drawn over the score line");
// The two buttons must fit the screen and clear the hint row.
static_assert((DEAD_BTN_W * 2.0f + DEAD_BTN_GAP) <= 480.0f / UI_SCALE,
              "dead: the Respawn / Title screen buttons do not fit the screen");
static_assert((DEAD_BTN_Y + DEAD_BTN_H) * UI_SCALE <= UI_HINTS_Y,
              "dead: the buttons would overlap the button-hint row");

void deadScreenOpen() {

    extern bool g_invOpen, g_craftOpen, g_armorOpen, g_furnaceOpen;
    if (g_chestOpen) chestClose();
    if (g_enchantOpen) enchantClose();
    inventorySurvivalClose(false);
    g_craftOpen = g_armorOpen = g_furnaceOpen = false;
    chestClose();
    g_deadScreen = true;
    s_deadSel = 0;
    s_openTime = nowSeconds();
}
struct DeadScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void DeadScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int ) {
    int before = s_deadSel;
    if (pressed & PSP_CTRL_LEFT)  s_deadSel = 0;
    if (pressed & PSP_CTRL_RIGHT) s_deadSel = 1;
    if (s_deadSel != before) soundPlay("random.click", 1.0f, 1.0f);

    if (nowSeconds() - s_openTime < DEAD_WAIT) return;

    if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) {
        soundPlay("random.click", 1.0f, 1.0f);
        if (s_deadSel == 0) {
            playerRespawn();
            g_deadScreen = false;
        } else {
            g_saveRequested = true;
            g_quitAfterSave = true;
            g_deadScreen = false;
        }
    }
    (void)s;
}

void DeadScreen::renderBackground(MenuState& s) {
    (void)s;
    sceGuDisable(GU_DEPTH_TEST);
    guiFillGradient(0.0f, 0.0f, 480.0f, 272.0f, 0x60000050u, 0xA0303080u);
}

void DeadScreen::renderContent(MenuState& s) {
    Font& font = s.font; bool haveFont = s.haveFont;
    bool haveTouch = s.haveGui;

    sceGuDisable(GU_DEPTH_TEST);

    if (haveFont) {
        // Java 1.7.10's GuiGameOver.drawScreen() pushes glScalef(2,2,2) and then
        // drawCenteredString(..., width / 2 / 2, 30, 0xFFFFFF) -- i.e. a 2x title
        // centred on the logical screen at logical y = 30 (60 real px), which is
        // what these units are.  (20.0f here put it 20px too high.)
        const char* title = "You died!";
        float tw = fontTextWidth(&font, title) * DEAD_TITLE_S;
        fontDrawTextShadow(&font, (VW * UI_SCALE - tw) / 2.0f, DEAD_TITLE_Y * UI_SCALE,
                           title, 0xFFFFFFFFu, DEAD_TITLE_S);

        // 44 put the score's first glyph row (real y=88) on the last row of the
        // title's drop shadow (the 4x title sits at y=60 and its shadow runs to
        // y=91), so the top four rows of "Score:" were painted inside the
        // title's shadow.  48 leaves four clear rows and still clears the
        // Respawn / Title screen buttons at y=128.
        char line[32];
        int sc = g_level.player ? g_level.player->getScore() : 0;
        snprintf(line, sizeof(line), "Score: %d", sc);
        float sw = fontTextWidth(&font, line) * UI_SCALE;
        fontDrawTextShadow(&font, (VW * UI_SCALE - sw) / 2.0f, DEAD_SCORE_Y * UI_SCALE,
                           line, 0xFF55FFFFu, UI_SCALE);
    }

    if (haveTouch && haveFont) {
        bool active = (nowSeconds() - s_openTime >= DEAD_WAIT);
        const float btnW = DEAD_BTN_W, btnH = DEAD_BTN_H, gap = DEAD_BTN_GAP;
        const float totalW = btnW * 2 + gap;
        const float startX = (VW - totalW) / 2.0f;
        const float by = DEAD_BTN_Y;
        // Java 1.7.10 deathScreen.* (= "Respawn" / "Title screen").
        const char* labels[2] = { "Respawn", "Title screen" };

        for (int i = 0; i < 2; ++i) {
            bool hover = active && (s_deadSel == i);
            float bx = startX + i * (btnW + gap);

            guiTButton(s, bx, by, btnW, btnH, hover);
            guiTButtonLabel(s, bx, by, btnW, btnH, labels[i], hover, active);
        }
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static DeadScreen s_deadScreen;
Screen& deadScreen() { return s_deadScreen; }
