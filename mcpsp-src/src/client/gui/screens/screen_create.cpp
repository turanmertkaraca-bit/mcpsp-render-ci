#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/gui/java_ui.h"
#include "world/level/levelgen/level_source.h"
#include "world/level/levelgen/gen_features.h"
#include "world/level/storage/worldlist.h"

namespace {
bool s_moreOptions = false;

enum {
    // Basic page items:
    B_NAME = 0,
    B_MODE = 1,
    B_MORE = 2,
    B_CREATE = 3,
    B_CANCEL = 4,
    // More World Options page items:
    M_SEED = 10,
    M_TYPE = 11,
    M_FEAT0 = 12 // M_FEAT0 .. M_FEAT0 + GEN_FEATURE_COUNT - 1
};

const int kWorldTypes[3] = { WORLD_TYPE_OLD, WORLD_TYPE_SKY, WORLD_TYPE_FLAT };
const char* worldTypeName(int wt) {
    if (wt == WORLD_TYPE_SKY)  return "Sky";
    if (wt == WORLD_TYPE_FLAT) return "Superflat";
    return "Default";
}
int worldTypeIndex(int wt) {
    for (int i = 0; i < 3; i++) if (kWorldTypes[i] == wt) return i;
    return 0;
}

bool genFeaturesUsable(const MenuState& s) {
    return levelSourceFor(s.newWorldType).supportsGenFeatures();
}
bool genFeatureUsable(const MenuState& s, int feature) {
    return genFeaturesUsable(s) && levelSourceFor(s.newWorldType).genFeatureAllowed(feature);
}

int effectiveGameMode(const MenuState& s) {
    int forced = levelSourceFor(s.newWorldType).forcedGameType();
    return (forced >= 0) ? forced : s.newWorldGamemode;
}

void triggerCreate(MenuState& s) {
    if (s.newWorldName[0] == '\0') snprintf(s.newWorldName, sizeof(s.newWorldName), "New World");
    char created[64];
    long seed = worldSeedFromString(s.newWorldSeed);
    if (worldListCreate(&s.worlds, s.newWorldName, created,
                        effectiveGameMode(s), seed, s.newWorldType,
                        s.newWorldGenMask)) {
        snprintf(s.statusMsg, sizeof(s.statusMsg), "Loading: %s", created);
        s.worldSelected = s.worlds.count - 1;
        s.screen = SCREEN_GAME;
    } else {
        s.screen = SCREEN_WORLDS;
    }
    s.uiRow = 1;
}
} // namespace

void createFormReset(MenuState& s) {
    s_moreOptions = false;
    s.createSelected = B_NAME;
    snprintf(s.newWorldName, sizeof(s.newWorldName), "New World");
    s.newWorldSeed[0] = '\0';
    s.newWorldGamemode = 0;
    s.newWorldType = WORLD_TYPE_OLD;
    s.newWorldGenMask = genFeaturesDefaultMask();
    s.createScroll = 0.0f;
}

struct CreateScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void CreateScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    if (s.haveBg) drawDirtBackground(s, 0.0f, 272.0f, 0.0f, JAVA_RGB(64, 64, 64));
    else          guiFill(0.0f, 0.0f, 480.0f, 272.0f, JAVA_RGB(32, 24, 18));
    sceGuEnable(GU_DEPTH_TEST);
}

void CreateScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    int& sel = s.createSelected;

    if (pressed & PSP_CTRL_TRIANGLE) {
        s_moreOptions = !s_moreOptions;
        sel = s_moreOptions ? M_SEED : B_NAME;
        return;
    }

    if (pressed & PSP_CTRL_CIRCLE) {
        if (s_moreOptions) {
            s_moreOptions = false;
            sel = B_MORE;
        } else {
            s.screen = SCREEN_WORLDS;
        }
        return;
    }

    if (!s_moreOptions) {
        if (sel < B_NAME || sel > B_CANCEL) sel = B_NAME;
        if (pressed & PSP_CTRL_UP) {
            if (sel == B_MODE) sel = B_NAME;
            else if (sel == B_MORE) sel = B_MODE;
            else if (sel == B_CREATE || sel == B_CANCEL) sel = B_MORE;
        }
        if (pressed & PSP_CTRL_DOWN) {
            if (sel == B_NAME) sel = B_MODE;
            else if (sel == B_MODE) sel = B_MORE;
            else if (sel == B_MORE) sel = B_CREATE;
        }
        if (pressed & PSP_CTRL_LEFT)  { if (sel == B_CANCEL) sel = B_CREATE; }
        if (pressed & PSP_CTRL_RIGHT) { if (sel == B_CREATE) sel = B_CANCEL; }
        if (pressed & PSP_CTRL_CROSS) {
            switch (sel) {
                case B_NAME:
                    startOsk(OSK_TARGET_WORLD_NAME, "Enter World Name:", s.newWorldName, 31);
                    break;
                case B_MODE:
                    s.newWorldGamemode = (s.newWorldGamemode == 0) ? 1 : 0;
                    break;
                case B_MORE:
                    s_moreOptions = true;
                    sel = M_SEED;
                    break;
                case B_CREATE:
                    triggerCreate(s);
                    break;
                case B_CANCEL:
                    s.screen = SCREEN_WORLDS;
                    break;
            }
        }
    } else {
        const int M_DONE   = M_FEAT0 + GEN_FEATURE_COUNT;
        const int M_CREATE = M_DONE + 1;
        const int M_CANCEL = M_DONE + 2;
        if (sel < M_SEED || sel > M_CANCEL) sel = M_SEED;

        if (pressed & PSP_CTRL_UP) {
            if (sel == M_TYPE) sel = M_SEED;
            else if (sel >= M_FEAT0 && sel < M_DONE) {
                int idx = sel - M_FEAT0;
                if (idx >= 2) sel -= 2;
                else          sel = M_TYPE;
            } else if (sel == M_DONE) {
                sel = (GEN_FEATURE_COUNT > 0) ? (M_FEAT0 + GEN_FEATURE_COUNT - 1) : M_TYPE;
            } else if (sel == M_CREATE || sel == M_CANCEL) {
                sel = M_DONE;
            }
        }
        if (pressed & PSP_CTRL_DOWN) {
            if (sel == M_SEED) sel = M_TYPE;
            else if (sel == M_TYPE) sel = (GEN_FEATURE_COUNT > 0) ? M_FEAT0 : M_DONE;
            else if (sel >= M_FEAT0 && sel < M_DONE) {
                int next = sel + 2;
                sel = (next < M_DONE) ? next : M_DONE;
            } else if (sel == M_DONE) {
                sel = M_CREATE;
            }
        }
        if (pressed & PSP_CTRL_LEFT) {
            if (sel == M_CANCEL) sel = M_CREATE;
            else if (sel >= M_FEAT0 && sel < M_DONE && ((sel - M_FEAT0) % 2 == 1)) sel--;
        }
        if (pressed & PSP_CTRL_RIGHT) {
            if (sel == M_CREATE) sel = M_CANCEL;
            else if (sel >= M_FEAT0 && sel < M_DONE && ((sel - M_FEAT0) % 2 == 0) && sel + 1 < M_DONE) sel++;
        }
        if (pressed & PSP_CTRL_CROSS) {
            if (sel == M_SEED) {
                startOsk(OSK_TARGET_WORLD_SEED, "Enter World Seed:", s.newWorldSeed, 31);
            } else if (sel == M_TYPE) {
                int idx = (worldTypeIndex(s.newWorldType) + 1) % 3;
                s.newWorldType = kWorldTypes[idx];
            } else if (sel >= M_FEAT0 && sel < M_DONE) {
                int f = sel - M_FEAT0;
                if (genFeatureUsable(s, f))
                    s.newWorldGenMask = genFeatureToggled(s.newWorldGenMask, f);
            } else if (sel == M_DONE) {
                s_moreOptions = false;
                sel = B_MORE;
            } else if (sel == M_CREATE) {
                triggerCreate(s);
            } else if (sel == M_CANCEL) {
                s.screen = SCREEN_WORLDS;
            }
        }
    }
}

void CreateScreen::renderContent(MenuState& s) {
    Font& font = s.font;
    if (!s.haveFont) return;
    sceGuDisable(GU_DEPTH_TEST);

    const char* title = "Create New World";
    float tw = (float)fontTextWidth(&font, title);
    fontDrawTextShadow(&font, floorf((480.0f - tw) * 0.5f), 14.0f, title, JAVA_COL_WHITE, 1.0f);

    const float bw = 150.0f, bh = 20.0f, gap = 12.0f;
    const float botX0 = (480.0f - (bw * 2.0f + gap)) * 0.5f;
    const float botY  = 226.0f;

    if (!s_moreOptions) {
        const float fw = 200.0f;
        const float fx = (480.0f - fw) * 0.5f;

        fontDrawTextShadow(&font, fx, 40.0f, "World Name", JAVA_COL_LABEL, 1.0f);
        javaDrawTextField(font, fx, 52.0f, fw, 20.0f, s.newWorldName, "New World",
                          s.createSelected == B_NAME, 1.0f);

        char saveHint[96];
        snprintf(saveHint, sizeof(saveHint), "Will be saved in: %s",
                 s.newWorldName[0] ? s.newWorldName : "New World");
        fontDrawTextClipped(&font, fx, 76.0f, saveHint, JAVA_COL_LABEL, 1.0f, fw);

        // Game Mode button
        const float mx = (480.0f - bw) * 0.5f;
        const char* modeLbl = (s.newWorldGamemode == 1)
                            ? "Game Mode: Creative" : "Game Mode: Survival";
        javaDrawButton(mx, 98.0f, bw, bh, s.createSelected == B_MODE);
        javaDrawButtonLabel(font, mx, 98.0f, bw, bh, modeLbl, s.createSelected == B_MODE);

        const char* d1 = (s.newWorldGamemode == 1)
                       ? "Unlimited resources, free flying and"
                       : "Search for resources, crafting, gain";
        const char* d2 = (s.newWorldGamemode == 1)
                       ? "destroy blocks instantly"
                       : "levels, health and hunger";
        fontDrawTextShadow(&font, mx, 123.0f, d1, JAVA_COL_LABEL, 1.0f);
        fontDrawTextShadow(&font, mx, 134.0f, d2, JAVA_COL_LABEL, 1.0f);

        // More World Options...
        javaDrawButton(mx, 158.0f, bw, bh, s.createSelected == B_MORE);
        javaDrawButtonLabel(font, mx, 158.0f, bw, bh, "More World Options...",
                            s.createSelected == B_MORE);

        // Create New World | Cancel
        javaDrawButton(botX0, botY, bw, bh, s.createSelected == B_CREATE);
        javaDrawButtonLabel(font, botX0, botY, bw, bh, "Create New World",
                            s.createSelected == B_CREATE);

        javaDrawButton(botX0 + bw + gap, botY, bw, bh, s.createSelected == B_CANCEL);
        javaDrawButtonLabel(font, botX0 + bw + gap, botY, bw, bh, "Cancel",
                            s.createSelected == B_CANCEL);
    } else {
        const int M_DONE   = M_FEAT0 + GEN_FEATURE_COUNT;
        const int M_CREATE = M_DONE + 1;
        const int M_CANCEL = M_DONE + 2;

        const float fw = 200.0f;
        const float fx = (480.0f - fw) * 0.5f;
        fontDrawTextShadow(&font, fx, 32.0f, "Seed for the World Generator", JAVA_COL_LABEL, 1.0f);
        javaDrawTextField(font, fx, 43.0f, fw, 18.0f, s.newWorldSeed, "",
                          s.createSelected == M_SEED, 1.0f);
        fontDrawTextShadow(&font, fx, 64.0f, "Leave blank for a random seed", JAVA_COL_LABEL, 1.0f);

        // World Type
        char wtBuf[48];
        snprintf(wtBuf, sizeof(wtBuf), "World Type: %s", worldTypeName(s.newWorldType));
        javaDrawButton(fx, 78.0f, fw, 18.0f, s.createSelected == M_TYPE);
        javaDrawButtonLabel(font, fx, 78.0f, fw, 18.0f, wtBuf, s.createSelected == M_TYPE);

        // 2-column structure/feature buttons (pure Java "Feature: ON/OFF" buttons)
        const float twW = 150.0f, twH = 18.0f, twGap = 12.0f;
        const float tx0 = (480.0f - (twW * 2.0f + twGap)) * 0.5f;
        const float ty0 = 102.0f;
        for (int f = 0; f < GEN_FEATURE_COUNT; f++) {
            int col = f % 2;
            int row = f / 2;
            float bx = tx0 + (float)col * (twW + twGap);
            float by = ty0 + (float)row * 22.0f;
            bool usable = genFeatureUsable(s, f);
            bool on = usable && genFeatureEnabled(s.newWorldGenMask, f);
            char lbl[48];
            snprintf(lbl, sizeof(lbl), "%s: %s", kGenFeatures[f].label, on ? "ON" : "OFF");
            bool hov = (s.createSelected == M_FEAT0 + f);
            javaDrawButton(bx, by, twW, twH, hov, usable);
            javaDrawButtonLabel(font, bx, by, twW, twH, lbl, hov, usable);
        }

        // Done
        const float mx = (480.0f - bw) * 0.5f;
        javaDrawButton(mx, 198.0f, bw, 18.0f, s.createSelected == M_DONE);
        javaDrawButtonLabel(font, mx, 198.0f, bw, 18.0f, "Done", s.createSelected == M_DONE);

        // Create New World | Cancel
        javaDrawButton(botX0, botY, bw, bh, s.createSelected == M_CREATE);
        javaDrawButtonLabel(font, botX0, botY, bw, bh, "Create New World",
                            s.createSelected == M_CREATE);

        javaDrawButton(botX0 + bw + gap, botY, bw, bh, s.createSelected == M_CANCEL);
        javaDrawButtonLabel(font, botX0 + bw + gap, botY, bw, bh, "Cancel",
                            s.createSelected == M_CANCEL);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static CreateScreen s_createScreen;
Screen& createScreen() { return s_createScreen; }
