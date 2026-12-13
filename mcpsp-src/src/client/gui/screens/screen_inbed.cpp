
#include <pspctrl.h>
#include <pspgu.h>

#include "client/player/player.h"
#include "client/gui/screens/screen.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "gpu/sprite.h"
#include "client/gui/hud.h"
#include "platform/audio/sound.h"
#include "gpu/gui_atlas.h"
// ---------------------------------------------------------------------------
// The sleep overlay draws exactly one widget: the "Leave Bed" button. Java does
// not draw a button at all (it wakes on any key), so this is a port addition and
// its position is ours to choose. It used to sit at VH - btnH - 26 = 90 logical
// units, i.e. y 180..220px, which is fine -- but nothing stopped a future edit from
// pushing it into the hint row ("Wake Up" is drawn there by gameHintsDraw), so the
// position is now a named constant with the edge asserted.
// ---------------------------------------------------------------------------
static constexpr float INBED_BTN_W = 100.0f;
static constexpr float INBED_BTN_H =  20.0f;
static constexpr float INBED_BTN_Y = 272.0f / UI_SCALE - INBED_BTN_H - 26.0f;

static_assert((INBED_BTN_Y + INBED_BTN_H) * UI_SCALE <= UI_HINTS_Y,
              "inbed: the Leave Bed button would overlap the button-hint row");
static_assert(INBED_BTN_Y > 0.0f, "inbed: the Leave Bed button would be off the top");
static_assert(INBED_BTN_W <= 480.0f / UI_SCALE,
              "inbed: the Leave Bed button is wider than the screen");

struct InBedScreen : Screen {
    void renderBackground(MenuState& s) {}
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void InBedScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int ) {
    (void)s;

    if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE | PSP_CTRL_LTRIGGER)) {
        soundPlay("random.click", 1.0f, 1.0f);

        g_level.player->stopSleepInBed(true, true);
    }
}

void inBedRenderFade(MenuState& s) {
    (void)s;
    LocalPlayer* p = g_level.player;
    if (!p) return;

    float share = (float)p->sleepCounter / (float)Player::SLEEP_DURATION;
    if (share < 0.0f) share = 0.0f;
    if (share > 1.0f) share = 1.0f;
    unsigned int a = (unsigned int)(share * 220.0f);
    guiFill(0.0f, 0.0f, 480.0f, 272.0f, (a << 24));
}

void InBedScreen::renderContent(MenuState& s) {
    bool haveTouch = s.haveGui;
    bool haveFont  = s.haveFont;
    LocalPlayer* p = g_level.player;
    if (!p) return;

    sceGuDisable(GU_DEPTH_TEST);

    if (haveTouch && haveFont) {
        const char* label = "Leave Bed";
        const float btnW = INBED_BTN_W, btnH = INBED_BTN_H;

        const float bx = (VW - btnW) / 2.0f, by = INBED_BTN_Y;

        guiTButton(s, bx, by, btnW, btnH, true);
        guiTButtonLabel(s, bx, by, btnW, btnH, label, true, true);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static InBedScreen s_inBedScreen;
Screen& inBedScreen() { return s_inBedScreen; }
