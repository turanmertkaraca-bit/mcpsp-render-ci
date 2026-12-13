#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cmath>
#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/gui/java_ui.h"

void joinListReset(MenuState& s) {
    externalServersLoad(&s.servers);
    s.joinUiRow = (s.servers.count > 0) ? 0 : 1;
    s.joinBarSel = (s.servers.count > 0) ? 0 : 1;
    s.joinRow = 0;
    s.joinScroll = 0.0f;
    s.joinEditMode = 0;
}

struct JoinScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

static constexpr float J_TOP = 28.0f;
static constexpr float J_BOT = 64.0f;
static constexpr float J_LIST_H = 272.0f - J_TOP - J_BOT;
static constexpr float J_LIST_W = 280.0f;
static constexpr float J_LIST_X = (480.0f - J_LIST_W) * 0.5f;
static constexpr float J_ROW_H  = 32.0f;

void JoinScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    javaDrawDirtList(s, J_TOP, J_BOT);
    sceGuEnable(GU_DEPTH_TEST);
}

void JoinScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    ExternalServerList& list = s.servers;
    if (list.count <= 0) { s.joinRow = 0; s.joinUiRow = 1; }
    else if (s.joinRow >= list.count) s.joinRow = list.count - 1;

    if (s.joinUiRow == 0) {
        if (pressed & PSP_CTRL_UP && s.joinRow > 0) s.joinRow--;
        if (pressed & PSP_CTRL_DOWN) {
            if (s.joinRow + 1 < list.count) s.joinRow++;
            else { s.joinUiRow = 1; s.joinBarSel = 0; }
        }
        if (pressed & PSP_CTRL_CROSS && list.count > 0) {
            const ExternalServer& sv = list.servers[s.joinRow];
            snprintf(s.statusMsg, sizeof(s.statusMsg), "Joining: %s (%s:%d)", sv.name, sv.addr, sv.port);
            s.screen = SCREEN_TITLE;
        }
    } else {
        int& b = s.joinBarSel;
        if (b < 0 || b > 3) b = (list.count > 0) ? 0 : 1;
        if (pressed & PSP_CTRL_LEFT)  { if (b == 1) b = 0; else if (b == 3) b = 2; }
        if (pressed & PSP_CTRL_RIGHT) { if (b == 0) b = 1; else if (b == 2) b = 3; }
        if (pressed & PSP_CTRL_UP)    { if (b == 2) b = 0; else if (b == 3) b = 1; else if (list.count > 0) s.joinUiRow = 0; }
        if (pressed & PSP_CTRL_DOWN)  { if (b == 0) b = 2; else if (b == 1) b = 3; }
        if (pressed & PSP_CTRL_CROSS) {
            const bool has = (list.count > 0 && s.joinRow < list.count);
            if (b == 0 && has) {
                const ExternalServer& sv = list.servers[s.joinRow];
                snprintf(s.statusMsg, sizeof(s.statusMsg), "Joining: %s (%s:%d)", sv.name, sv.addr, sv.port);
                s.screen = SCREEN_TITLE;
            } else if (b == 1) {
                addServerFormReset(s);
                s.screen = SCREEN_ADD_SERVER;
            } else if (b == 2 && has) {
                externalServersRemove(&list, s.joinRow);
                if (s.joinRow >= list.count && s.joinRow > 0) s.joinRow--;
            } else if (b == 3) {
                s.screen = SCREEN_TITLE;
            }
        }
    }
    if (pressed & PSP_CTRL_CIRCLE) s.screen = SCREEN_TITLE;
}

void JoinScreen::renderContent(MenuState& s) {
    Font& font = s.font;
    if (!s.haveFont) return;
    ExternalServerList& list = s.servers;
    sceGuDisable(GU_DEPTH_TEST);

    const char* title = "Play Multiplayer";
    float tw = (float)fontTextWidth(&font, title);
    fontDrawTextShadow(&font, floorf((480.0f - tw) * 0.5f), 10.0f, title, JAVA_COL_WHITE, 1.0f);

    sceGuScissor(0, (int)J_TOP, 480, (int)J_LIST_H);
    if (list.count == 0) {
        const char* msg = "No servers added yet";
        float mw = (float)fontTextWidth(&font, msg);
        fontDrawTextShadow(&font, floorf((480.0f - mw) * 0.5f), J_TOP + J_LIST_H * 0.5f - 4.0f,
                           msg, JAVA_COL_LABEL, 1.0f);
    } else {
        for (int i = 0; i < list.count; i++) {
            float ry = J_TOP + 4.0f + (float)i * J_ROW_H - s.joinScroll;
            if (ry + J_ROW_H < J_TOP || ry > J_TOP + J_LIST_H) continue;
            bool sel = (i == s.joinRow);
            if (sel) {
                unsigned int border = (s.joinUiRow == 0) ? JAVA_COL_WHITE : JAVA_RGB(128, 128, 128);
                guiFill(J_LIST_X - 2.0f, ry - 1.0f, J_LIST_W + 4.0f, J_ROW_H - 1.0f, border);
                guiFill(J_LIST_X - 1.0f, ry, J_LIST_W + 2.0f, J_ROW_H - 3.0f, JAVA_COL_BLACK);
            }
            const ExternalServer& sv = list.servers[i];
            fontDrawTextClipped(&font, J_LIST_X + 4.0f, ry + 4.0f, sv.name, JAVA_COL_WHITE, 1.0f, J_LIST_W - 8.0f);
            char addr[96];
            snprintf(addr, sizeof(addr), "%s:%d", sv.addr, sv.port);
            fontDrawTextClipped(&font, J_LIST_X + 4.0f, ry + 16.0f, addr, JAVA_COL_LABEL, 1.0f, J_LIST_W - 8.0f);
        }
    }
    sceGuScissor(0, 0, 480, 272);

    const float bw = 150.0f, bh = 18.0f, gap = 8.0f;
    const float x0 = (480.0f - (bw * 2.0f + gap)) * 0.5f;
    const char* labels[4] = { "Join Server", "Add Server", "Delete", "Cancel" };
    const bool has = (list.count > 0);
    const bool active[4] = { has, true, has, true };
    for (int i = 0; i < 4; i++) {
        float bx = x0 + (float)(i % 2) * (bw + gap);
        float by = (i < 2) ? 214.0f : 235.0f;
        bool hov = (s.joinUiRow == 1 && s.joinBarSel == i);
        javaDrawButton(bx, by, bw, bh, hov, active[i]);
        javaDrawButtonLabel(font, bx, by, bw, bh, labels[i], hov, active[i]);
    }
    sceGuEnable(GU_DEPTH_TEST);
}

static JoinScreen s_joinScreen;
Screen& joinScreen() { return s_joinScreen; }
