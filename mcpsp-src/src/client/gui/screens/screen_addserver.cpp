#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/gui/java_ui.h"

struct AddServerScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void addServerFormReset(MenuState& s) {
    s.addSelected = 0;
    s.addName[0] = '\0';
    snprintf(s.addAddr, sizeof(s.addAddr), "127.0.0.1");
    snprintf(s.addPort, sizeof(s.addPort), "19132");
}

static bool formValid(const MenuState& s) {
    return s.addName[0] && s.addAddr[0] && strtol(s.addPort, 0, 0) > 0;
}

void AddServerScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    if (s.haveBg) drawDirtBackground(s, 0.0f, 272.0f, 0.0f, JAVA_RGB(64, 64, 64));
    else          guiFill(0.0f, 0.0f, 480.0f, 272.0f, JAVA_RGB(32, 24, 18));
    sceGuEnable(GU_DEPTH_TEST);
}

void AddServerScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    int& sel = s.addSelected;
    if (sel < 0 || sel > 4) sel = 0;
    if (pressed & PSP_CTRL_UP) {
        if (sel == 4) sel = 2;
        else if (sel > 0) sel--;
    }
    if (pressed & PSP_CTRL_DOWN) {
        if (sel < 3) sel++;
    }
    if (pressed & PSP_CTRL_LEFT)  { if (sel == 4) sel = 3; }
    if (pressed & PSP_CTRL_RIGHT) { if (sel == 3) sel = 4; }
    if (pressed & PSP_CTRL_CIRCLE) s.screen = SCREEN_JOIN;
    if (pressed & PSP_CTRL_CROSS) {
        switch (sel) {
            case 0: startOsk(OSK_TARGET_SRV_NAME, "Server Name:", s.addName, 16); break;
            case 1: startOsk(OSK_TARGET_SRV_ADDR, "Server Address:", s.addAddr, 63); break;
            case 2: startOsk(OSK_TARGET_SRV_PORT, "Server Port:", s.addPort, 6); break;
            case 3:
                if (formValid(s)) {
                    externalServersAdd(&s.servers, s.addName, s.addAddr, (int)strtol(s.addPort, 0, 0));
                    s.joinRow = s.servers.count - 1;
                    if (s.joinRow < 0) s.joinRow = 0;
                    s.screen = SCREEN_JOIN;
                }
                break;
            case 4:
                s.screen = SCREEN_JOIN;
                break;
        }
    }
}

void AddServerScreen::renderContent(MenuState& s) {
    Font& font = s.font;
    if (!s.haveFont) return;
    sceGuDisable(GU_DEPTH_TEST);

    const char* title = "Edit Server Info";
    float tw = (float)fontTextWidth(&font, title);
    fontDrawTextShadow(&font, floorf((480.0f - tw) * 0.5f), 16.0f, title, JAVA_COL_WHITE, 1.0f);

    const float fw = 200.0f, fx = (480.0f - fw) * 0.5f;
    const char* labels[3] = { "Server Name", "Server Address", "Server Port" };
    const char* vals[3]   = { s.addName, s.addAddr, s.addPort };
    for (int i = 0; i < 3; i++) {
        float ly = 44.0f + (float)i * 42.0f;
        fontDrawTextShadow(&font, fx, ly, labels[i], JAVA_COL_LABEL, 1.0f);
        javaDrawTextField(font, fx, ly + 12.0f, fw, 20.0f, vals[i], labels[i], s.addSelected == i);
    }

    const float bw = 98.0f, bh = 20.0f, gap = 4.0f;
    const bool valid = formValid(s);
    javaDrawButton(fx, 186.0f, bw, bh, s.addSelected == 3, valid);
    javaDrawButtonLabel(font, fx, 186.0f, bw, bh, "Done", s.addSelected == 3, valid);

    javaDrawButton(fx + bw + gap, 186.0f, bw, bh, s.addSelected == 4, true);
    javaDrawButtonLabel(font, fx + bw + gap, 186.0f, bw, bh, "Cancel", s.addSelected == 4, true);

    sceGuEnable(GU_DEPTH_TEST);
}

static AddServerScreen s_addServerScreen;
Screen& addServerScreen() { return s_addServerScreen; }
