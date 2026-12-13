#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cmath>
#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/gui/java_ui.h"

struct DeleteScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void DeleteScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    if (s.haveBg) drawDirtBackground(s, 0.0f, 272.0f, 0.0f, JAVA_RGB(64, 64, 64));
    else          guiFill(0.0f, 0.0f, 480.0f, 272.0f, JAVA_RGB(32, 24, 18));
    sceGuEnable(GU_DEPTH_TEST);
}

void DeleteScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    if (pressed & PSP_CTRL_RIGHT) s.deleteSelected = 1;
    if (pressed & PSP_CTRL_LEFT)  s.deleteSelected = 0;
    if (pressed & PSP_CTRL_CIRCLE) s.screen = SCREEN_WORLDS;
    if (pressed & PSP_CTRL_CROSS) {
        if (s.deleteSelected == 0) {
            if (s.worlds.count > 0 && s.worldSelected < s.worlds.count) {
                snprintf(s.statusMsg, sizeof(s.statusMsg), "Deleted: %s", s.worlds.names[s.worldSelected]);
                worldListDelete(&s.worlds, s.worldSelected);
                if (s.worldSelected >= s.worlds.count && s.worldSelected > 0) s.worldSelected--;
            }
            s.screen = SCREEN_WORLDS;
            s.uiRow = 0;
        } else {
            s.screen = SCREEN_WORLDS;
        }
    }
}

void DeleteScreen::renderContent(MenuState& s) {
    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);
    if (s.haveFont) {
        const char* t1 = "Are you sure you want to delete this world?";
        char t2[160];
        const char* wname = (s.worldSelected >= 0 && s.worldSelected < s.worlds.count)
                          ? s.worlds.names[s.worldSelected] : "World";
        snprintf(t2, sizeof(t2), "'%s' will be lost forever! (A long time!)", wname);
        float w1 = (float)fontTextWidth(&font, t1);
        float w2 = (float)fontTextWidth(&font, t2);
        fontDrawTextShadow(&font, floorf((480.0f - w1) * 0.5f), 74.0f, t1, JAVA_COL_WHITE, 1.0f);
        fontDrawTextShadow(&font, floorf((480.0f - w2) * 0.5f), 94.0f, t2, JAVA_COL_LABEL, 1.0f);

        const float bw = 150.0f, bh = 20.0f, gap = 12.0f;
        const float x0 = (480.0f - (bw * 2.0f + gap)) * 0.5f;
        const float by = 140.0f;
        const char* labels[2] = { "Delete", "Cancel" };
        for (int i = 0; i < 2; i++) {
            bool hov = (s.deleteSelected == i);
            float bx = x0 + (float)i * (bw + gap);
            javaDrawButton(bx, by, bw, bh, hov);
            javaDrawButtonLabel(font, bx, by, bw, bh, labels[i], hov);
        }
    }
    sceGuEnable(GU_DEPTH_TEST);
}

static DeleteScreen s_deleteScreen;
Screen& deleteScreen() { return s_deleteScreen; }
