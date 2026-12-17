
#include <pspctrl.h>
#include <pspgu.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cmath>

#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "platform/audio/sound.h"
#include "gpu/sprite.h"
#include "client/gui/hud.h"
#include "client/renderer/level/lod_horizon.h"
#include "platform/path.h"
#include "client/skin/skin_pack.h"
#include "gpu/gui_atlas.h"
#include "client/gui/java_ui.h"
#include "world/level/world.h"
#include "client/renderer/particle.h"
#include "client/gui/screens/control_scheme.h"
#include "client/gui/screens/skin_page.h"
#include "platform/power.h"

struct OptionRowDef {

    const char* group;
    const char* label;

    const char* values[5];
    int numValues;
    int def;
    bool percent;
    int percentMin;
    int percentStep;

    bool button;
};

#define OPT_CATEGORIES 4
#define OPT_MAX_ROWS   13

static const OptionRowDef g_optionRows[OPT_CATEGORIES][OPT_MAX_ROWS] = {
    {

        { "Game", "Difficulty",   {"Peaceful", "Easy", "Normal", "Hard"}, 4, 2 },

        { 0,      "Third Person", {"Off", "Behind", "In Front", 0}, 3, 0 },

        { 0,      "Auto Save",    {"Off", "5 min", "15 min", "20 min", "30 min"}, 5, 2 },

        { 0,      "Change Skin",  {0, 0, 0, 0}, 1, 0, false, 0, 0, true },
        { "Interface", "GUI Scale", {"Small (1x)", "Normal (1.5x)", "Large (2x)", 0}, 3, 0 },
        { 0,           "Show FPS",   {"Off", "On", 0, 0}, 2, 0 },

        { 0,           "Show Coordinates", {"Off", "On", 0, 0}, 2, 0 },
        { 0,           "Block Outline",    {"Off", "On", 0, 0}, 2, 1 },

        { 0,           "Hide GUI",         {"Off", "On", 0, 0}, 2, 0 },

        { 0,           "Animated Character", {"Off", "On", 0, 0}, 2, 0 },

        { 0,           "Interface Opacity", {0, 0, 0, 0}, 11, 8, true, 0, 10 },
    },
    {

        { "Input", "Sensitivity",  {0, 0, 0, 0}, 21, 10, true, 0, 10 },

        { 0,       "Dead Zone",     {0, 0, 0, 0}, 11, 4, true, 0, 5 },
        { 0,       "Auto Jump",     {"Off", "On", 0, 0}, 2, 1 },

        { 0,       "Japanese Layout", {"Off", "On", 0, 0}, 2, 0 },

        { 0,       "Classic Item Pick", {"Off", "On", 0, 0}, 2, 0 },

        { 0,       "Control Scheme", {"Layout 1", "Layout 2", "Layout 3", "Layout 4"}, 4, 0,
          false, 0, 0, true },
        { 0,       "Auto Sprint", {"Off", "On", 0, 0}, 2, 0 },
    },
    {

        { "Graphics", "View Distance",   {"Short", "Normal", "Far", "Extreme"}, 4, 0 },
        { 0,          "Distant Horizons",{"Off", "12 Chunks", "16 Chunks", "24 Chunks"}, 4, 0 },

        { 0,          "Clouds",          {"Off", "Fast", "Fancy"}, 3, 1 },

        { 0,          "Leaves",          {"Off", "Fast", "Fancy"}, 3, 0 },
        { 0,          "View Bobbing",    {"Off", "On", 0, 0}, 2, 1 },

        { 0,          "Animate Textures",{"Off", "On", 0, 0}, 2, 1 },

        { 0,          "Particles",       {"Off", "On", 0, 0}, 2, 1 },
        { 0,          "Smooth Lighting", {"Off", "On", 0, 0}, 2, 0 },

        { 0,          "Brightness",      {0, 0, 0, 0}, 11, 5, true, 0, 10 },

        { 0,          "30 FPS Cap",      {"Off", "On", 0, 0}, 2, 0 },
        { "Experimental", "Mipmapping",  {"Off", "On", 0, 0}, 2, 1 },

        { 0,              "Dithering",   {"Off", "On", 0, 0}, 2, 0 },

        { 0,              "Bedrock Fog", {"Off", "On", 0, 0}, 2, 0 },

    },
    {

        { "Audio", "Master",        {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "Music",         {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "Blocks",        {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "Hostile Mobs",  {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "Friendly Mobs", {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "Players",       {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "Ambient",       {0, 0, 0, 0}, 11, 10, true, 0, 10 },
        { 0,       "UI",            {0, 0, 0, 0}, 11, 10, true, 0, 10 },
    },
};

static const int g_optionRowCount[OPT_CATEGORIES] = { 11, 7, 13, 8 };
static const char* g_optionCategoryNames[OPT_CATEGORIES] = { "Game", "Controls", "Video Settings", "Music & Sounds" };
static int g_optionValueIdx[OPT_CATEGORIES][OPT_MAX_ROWS];

extern float g_viewDist;
extern int   g_viewBobbing;
extern int   g_fancyGraphics;
extern int   g_fancyLeaves;
extern int   g_cloudMode;

bool g_bedrockFog = false;
extern int   g_noMipmap;
extern int   g_showFps;
extern int   g_showCoords;
extern int   g_difficulty;
extern int   g_autosave;
extern int   g_blockOutline;
extern int   g_animatedCharacter;
extern int   g_autoJump;
extern int   g_classicPick;
extern int   g_dither;
extern int   g_fpsCap30;
extern int   g_barOnTop;
extern float g_sensitivity;
extern int   g_fineAim;
extern int   g_thirdPerson;
extern int   g_invertY;
extern int   g_southpaw;
extern int   g_animateTextures;
extern int   g_hideGui;
extern float g_hudOpacity;
extern int   g_particles;
extern float g_analogDeadzone;
extern bool  g_worldBuilt;
extern bool  g_paused;
extern bool  g_optionsOpen;
extern World g_world;

#define CAT_GRAPHICS    2
#define ROW_RENDERDIST  0
#define ROW_DISTHORIZ   1
#define ROW_CLOUDS      2
#define ROW_LEAVES      3
#define ROW_BOBBING     4
#define ROW_ANIMTEX     5
#define ROW_PARTICLES   6
#define ROW_SMOOTHLIGHT 7
#define ROW_BRIGHTNESS  8
#define ROW_FPSCAP30    9
#define ROW_MIPMAP      10
#define ROW_DITHER      11
#define ROW_BEDROCKFOG  12

static const float kRenderDist[4] = { 48.0f, 64.0f, 80.0f, 96.0f };
extern int g_lowMemPsp;

static int renderDistChoices() { return g_lowMemPsp ? 2 : 4; }

#define CAT_CONTROLS     1
#define ROW_SENS         0
#define ROW_DEADZONE     1
#define ROW_AUTOJUMP     2
#define ROW_JPLAYOUT     3
#define ROW_CLASSICPICK  4
#define ROW_SCHEME       5
#define ROW_AUTOSPRINT   6

#define CAT_GAME        0
#define ROW_DIFFICULTY  0
#define ROW_THIRDPERSON 1
#define ROW_AUTOSAVE    2
#define ROW_SKIN         3
#define ROW_BARONTOP     4
#define ROW_SHOWFPS      5
#define ROW_SHOWCOORDS   6
#define ROW_BLOCKOUTLINE 7
#define ROW_HIDEGUI      8
#define ROW_ANIMCHAR     9
#define ROW_HUDOPACITY  10

#define CAT_AUDIO       3
#define ROW_SOUNDVOL    0
#define ROW_CATVOL0     1
static const int kAutosaveTicks[5] = { 0, 6000, 18000, 24000, 36000 };

static const struct { const char* label; int* value; int def; } kPageSettings[] = {
    { "Invert Look", &g_invertY,  0 },
    { "Southpaw",    &g_southpaw, 0 },
    { "Fine Aim",    &g_fineAim,  1 },
};
#define PAGE_SETTINGS (int)(sizeof(kPageSettings) / sizeof(kPageSettings[0]))

void optionsSetInvertLook(int on) { g_invertY  = on ? 1 : 0; }
void optionsSetSouthpaw(int on)   { g_southpaw = on ? 1 : 0; }
void optionsSetFineAim(int on)    { g_fineAim  = on ? 1 : 0; }

unsigned int optionsValueSig() {
    unsigned int h = 2166136261u;
    for (int c = 0; c < OPT_CATEGORIES; c++)
        for (int r = 0; r < g_optionRowCount[c]; r++)
            h = (h ^ (unsigned int)g_optionValueIdx[c][r]) * 16777619u;
    return h;
}

static float s_meshedGamma = 0.0f;

static void optionsApply() {

    int leaves = g_optionValueIdx[CAT_GRAPHICS][ROW_LEAVES];
    g_fancyGraphics = (leaves > 0);
    g_fancyLeaves   = (leaves == 2);
    g_cloudMode     = g_optionValueIdx[CAT_GRAPHICS][ROW_CLOUDS];
    g_viewBobbing = g_optionValueIdx[CAT_GRAPHICS][ROW_BOBBING];
    int rd = g_optionValueIdx[CAT_GRAPHICS][ROW_RENDERDIST];
    if (rd < 0) rd = 0; else if (rd > 3) rd = 3;

    if (rd >= renderDistChoices()) rd = 0;
    g_optionValueIdx[CAT_GRAPHICS][ROW_RENDERDIST] = rd;
    g_viewDist    = g_lowMemPsp ? (rd == 0 ? 32.0f : 48.0f) : kRenderDist[rd];
    int lm = g_optionValueIdx[CAT_GRAPHICS][ROW_DISTHORIZ];
    if (lm < 0) lm = 0; else if (lm > 3) lm = 3;
    if (g_lodMode != lm && lm == 0) {
        extern void lodHorizonReset();
        lodHorizonReset();
    }
    g_lodMode = lm;
    g_noMipmap    = (g_optionValueIdx[CAT_GRAPHICS][ROW_MIPMAP] == 1) ? 0 : 1;
    g_showFps     = g_optionValueIdx[CAT_GAME][ROW_SHOWFPS];
    g_showCoords  = g_optionValueIdx[CAT_GAME][ROW_SHOWCOORDS];
    g_barOnTop    = 1;
    { static const float kScales[3] = { 1.0f, 1.5f, 2.0f }; int gs = g_optionValueIdx[CAT_GAME][ROW_BARONTOP]; if (gs < 0 || gs > 2) gs = 0; extern float g_hotbarScale; g_hotbarScale = kScales[gs]; g_guiScale = (gs == 2) ? 2.0f : 1.0f; }
    int ai = g_optionValueIdx[CAT_GAME][ROW_AUTOSAVE];
    if (ai < 0) ai = 0; else if (ai > 4) ai = 4;
    g_autosave    = kAutosaveTicks[ai];
    g_blockOutline = g_optionValueIdx[CAT_GAME][ROW_BLOCKOUTLINE];
    g_animatedCharacter = g_optionValueIdx[CAT_GAME][ROW_ANIMCHAR];
    g_autoJump     = g_optionValueIdx[CAT_CONTROLS][ROW_AUTOJUMP];
    { extern int g_autoSprint; g_autoSprint = g_optionValueIdx[CAT_CONTROLS][ROW_AUTOSPRINT]; }
    g_japaneseLayout = g_optionValueIdx[CAT_CONTROLS][ROW_JPLAYOUT];
    g_classicPick    = g_optionValueIdx[CAT_CONTROLS][ROW_CLASSICPICK];
    g_dither       = g_optionValueIdx[CAT_GRAPHICS][ROW_DITHER];
    g_fpsCap30     = g_optionValueIdx[CAT_GRAPHICS][ROW_FPSCAP30];
    g_bedrockFog   = g_optionValueIdx[CAT_GRAPHICS][ROW_BEDROCKFOG] != 0;
    g_difficulty  = g_optionValueIdx[CAT_GAME][ROW_DIFFICULTY];
    soundSetVolume(g_optionValueIdx[CAT_AUDIO][ROW_SOUNDVOL] / 10.0f);
    for (int c = 0; c < SND_CAT_COUNT; c++)
        soundSetCategoryVolume(c, g_optionValueIdx[CAT_AUDIO][ROW_CATVOL0 + c] / 10.0f);

    g_sensitivity = g_optionValueIdx[CAT_CONTROLS][ROW_SENS] / 10.0f;
    g_controlScheme = g_optionValueIdx[CAT_CONTROLS][ROW_SCHEME];

    g_analogDeadzone = g_optionValueIdx[CAT_CONTROLS][ROW_DEADZONE] * 0.05f;
    int tp = g_optionValueIdx[CAT_GAME][ROW_THIRDPERSON];
    g_thirdPerson = (tp < 0 || tp > 2) ? 0 : tp;
    g_animateTextures= g_optionValueIdx[CAT_GRAPHICS][ROW_ANIMTEX];
    g_hideGui        = g_optionValueIdx[CAT_GAME][ROW_HIDEGUI];

    g_hudOpacity     = g_optionValueIdx[CAT_GAME][ROW_HUDOPACITY] / 10.0f;

    int wantParticles = g_optionValueIdx[CAT_GRAPHICS][ROW_PARTICLES];
    if (!wantParticles && g_particles) particlesReset();
    g_particles = wantParticles;

    bool wantSmooth = g_optionValueIdx[CAT_GRAPHICS][ROW_SMOOTHLIGHT] != 0;
    if (wantSmooth != g_smoothLighting) {
        g_smoothLighting = wantSmooth;
        if (g_worldBuilt) worldMarkAllDirty(&g_world);
    }

    float wantGamma = (g_optionValueIdx[CAT_GRAPHICS][ROW_BRIGHTNESS] / 10.0f) * BRIGHT_GAMMA_MAX;
    if (wantGamma != g_brightGamma) {
        g_brightGamma = wantGamma;
        chunkInitBrightRamp();
    }

    if (!g_worldBuilt) s_meshedGamma = g_brightGamma;
}

static void optionsBrightnessCommit() {
    if (s_meshedGamma == g_brightGamma) return;
    s_meshedGamma = g_brightGamma;
    if (g_worldBuilt) worldMarkAllDirty(&g_world);
}

static void optionsSetDefaults() {
    for (int c = 0; c < OPT_CATEGORIES; c++)
        for (int r = 0; r < g_optionRowCount[c]; r++)
            g_optionValueIdx[c][r] = g_optionRows[c][r].def;
    for (int i = 0; i < PAGE_SETTINGS; i++)
        *kPageSettings[i].value = kPageSettings[i].def;

    if (g_lowMemPsp) {
        g_optionValueIdx[CAT_GRAPHICS][ROW_CLOUDS]      = 0;
        g_optionValueIdx[CAT_GRAPHICS][ROW_SMOOTHLIGHT] = 0;
    }
}

void optionsInitDefaults() {
    optionsSetDefaults();
    optionsApply();
}

void optionsCycleCameraMode() {
    int tp = g_optionValueIdx[CAT_GAME][ROW_THIRDPERSON] + 1;
    g_optionValueIdx[CAT_GAME][ROW_THIRDPERSON] = (tp < 0 || tp > 2) ? 0 : tp;
    optionsApply();
}

void optionsSetControlScheme(int scheme) {
    if (scheme < 0 || scheme >= CONTROL_SCHEMES) return;
    g_optionValueIdx[CAT_CONTROLS][ROW_SCHEME] = scheme;
    optionsApply();
}

static const char* optionsFile() { return savePath("options.txt"); }

void optionsSave() {
    PowerHold hold;
    FILE* f = fopen(optionsFile(), "w");
    if (!f) return;
    for (int c = 0; c < OPT_CATEGORIES; c++)
        for (int r = 0; r < g_optionRowCount[c]; r++)
            fprintf(f, "%s=%d\n", g_optionRows[c][r].label, g_optionValueIdx[c][r]);

    for (int i = 0; i < PAGE_SETTINGS; i++)
        fprintf(f, "%s=%d\n", kPageSettings[i].label, *kPageSettings[i].value);
    fprintf(f, "Skin=%s\n", skinOptionGet());
    {
        char favs[SKIN_MAX_FAVORITES * 96];
        skinFavoritesOptionGet(favs, sizeof(favs));
        fprintf(f, "SkinFavorites=%s\n", favs);
    }
    fclose(f);
}

void optionsLoad() {
    optionsSetDefaults();
    FILE* f = fopen(optionsFile(), "r");

    if (f) {
        char line[1100];
        while (fgets(line, sizeof(line), f)) {
            char* eq = strrchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            if (strcmp(line, "Skin") == 0) { skinOptionSet(eq + 1); continue; }
            if (strcmp(line, "SkinFavorites") == 0) { skinFavoritesOptionSet(eq + 1); continue; }
            int val = atoi(eq + 1);
            if (strcmp(line, "Sound Volume") == 0) strcpy(line, "Master");

            if (strcmp(line, "Autosave") == 0) {
                strcpy(line, "Auto Save");
                if (val > 0) val++;
            }

            {
                bool claimed = false;
                for (int i = 0; i < PAGE_SETTINGS && !claimed; i++)
                    if (strcmp(line, kPageSettings[i].label) == 0) {
                        *kPageSettings[i].value = val ? 1 : 0;
                        claimed = true;
                    }
                if (claimed) continue;
            }
            for (int c = 0; c < OPT_CATEGORIES; c++)
                for (int r = 0; r < g_optionRowCount[c]; r++)
                    if (strcmp(line, g_optionRows[c][r].label) == 0) {
                        int nv = g_optionRows[c][r].numValues;
                        if (val < 0) val = 0; else if (val >= nv) val = nv - 1;
                        g_optionValueIdx[c][r] = val;
                    }
        }
        fclose(f);
    }
    optionsApply();
}

// The 4 category tabs must fit between the header bar and the button-hint row.
// At 26/27 the stack spans 107 units but only ~105.5 are available, so the last
// tab overlapped the first button hint; 25/26 spans 103 and fits with margin.
#define OPT_CAT_BTN    25.0f
#define OPT_CAT_PITCH  26.0f
#define OPT_CAT_X       4.0f

// The four category tabs are a vertical stack on the left edge. Each tab is
// OPT_CAT_BTN tall and the pitch is OPT_CAT_PITCH, so the last one ends at
// Y0 + 3*PITCH + BTN. Y0 is computed at runtime by centring the stack between
// the header and the hint row, which guarantees the bottom tentatively, but the
// stack itself must be short enough that a centred stack can fit at all:
//     stack = 4*BTN + 3*(PITCH-BTN)   (the inter-tab gaps)
// This is a compile-time property of the three macros, so it is asserted here.
static constexpr float OPT_CAT_STACK_H =
    OPT_CAT_BTN * 4.0f + (OPT_CAT_PITCH - OPT_CAT_BTN) * 3.0f;
// Room available: from just under the header bar to just above the hints, in
// logical units. Written out rather than using VH because VH is a plain
// `static const float` in menu.h and cannot be read by a static_assert.
static constexpr float OPT_CAT_ROOM_H =
    (UI_HINTS_Y / UI_SCALE - 1.0f) - (26.0f * 0.75f + 3.0f);   // MENU_BAR_H = 26*MENU_PX
static_assert(OPT_CAT_STACK_H <= OPT_CAT_ROOM_H,
              "options: the four category tabs cannot fit between the header and the hints");
// A tab must be at least one 8px glyph cell tall at UI_SCALE, or the icon inside
// it is clipped.
static_assert(OPT_CAT_BTN * UI_SCALE >= 8.0f * UI_SCALE,
              "options: a category tab is too short for its content");

#define OPT_CAT_ICON   24.0f
static const float kCatIconUV[OPT_CATEGORIES][2] = {
    { OPT_CAT_ICON, 0.0f }, { 0.0f, 0.0f },
    { OPT_CAT_ICON, OPT_CAT_ICON }, { 0.0f, OPT_CAT_ICON },
};

static constexpr float kOptRowH    = 16.0f;
static constexpr float kOptHeaderH = 9.0f;
// A row's label is drawn at (rowH - 8) / 2 at UI_SCALE, so the row must be at
// least one 8-unit glyph cell. A group header is additionally stacked above its
// row, and must not be able to collide with the previous row's label: the label
// inks 8 units starting 4 units into the row, so 12 of the 16 are used and the
// header needs 8 more -- i.e. the header block must be >= 8 units.
static_assert(kOptRowH >= 8.0f, "options: an option row is shorter than the font cell");
static_assert(kOptHeaderH >= 8.0f,
              "options: a group header is shorter than the font cell it draws");
static float optionRowY(int category, int row, float y0) {
    float y = y0;
    for (int r = 0; r < row; r++) {
        if (g_optionRows[category][r].group) y += kOptHeaderH;
        y += kOptRowH;
    }
    if (g_optionRows[category][row].group) y += kOptHeaderH;
    return y;
}

// The pane bottom, in logical units. menu.h's comment on this screen records the
// history: the old +3/UI_SCALE fudge put the pane bottom at y=256, one pixel into
// the hint row. It must land at or above UI_HINTS_Y in frame pixels.
static constexpr float OPT_PANE_Y0   = 26.0f * 0.75f + 3.0f;          // barBtnH + 3
static constexpr float OPT_PANE_BOT  = UI_HINTS_Y / UI_SCALE - 1.0f + 1.0f / UI_SCALE;
static_assert(OPT_PANE_BOT * UI_SCALE <= UI_HINTS_Y,
              "options: the option pane would overlap the button-hint row");
static_assert(OPT_PANE_BOT > OPT_PANE_Y0, "options: the option pane has no height");

static float optionPaneHeight(int category) {
    float h = 0.0f;
    for (int r = 0; r < g_optionRowCount[category]; r++) {
        if (g_optionRows[category][r].group) h += kOptHeaderH;
        h += kOptRowH;
    }
    return h;
}

static float optionRowTop(int category, int row) {
    float y = optionRowY(category, row, 0.0f);
    if (g_optionRows[category][row].group) y -= kOptHeaderH;
    return y;
}
static float optionRowSpan(int category, int row) {
    return kOptRowH + (g_optionRows[category][row].group ? kOptHeaderH : 0.0f);
}

static int rowValueCount(int category, int row) {
    if (category == CAT_GRAPHICS && row == ROW_RENDERDIST) return renderDistChoices();
    return g_optionRows[category][row].numValues;
}

static bool optionRowIsBoolean(const OptionRowDef& row) {
    return row.numValues == 2 && strcmp(row.values[0], "Off") == 0 && strcmp(row.values[1], "On") == 0;
}

struct OptionsScreen : Screen {
    void renderBackground(MenuState& s);
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void OptionsScreen::renderBackground(MenuState& s) {
    sceGuDisable(GU_DEPTH_TEST);
    if (g_optionsOpen) {
        javaDrawWorldBackdrop();
    } else {
        javaDrawDirtList(s, 44.0f, 44.0f);
    }
    sceGuEnable(GU_DEPTH_TEST);
}

void OptionsScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    if (controlsPageIsOpen()) { controlsPageInput(s, pressed); return; }
    if (skinPageIsOpen())     { skinPageInput(s, pressed); return; }

    int& optCategory      = s.optCategory;
    int& optItemHighlight = s.optItemHighlight;
    s.optFocus = 1;

    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        optCategory += (pressed & PSP_CTRL_LTRIGGER) ? -1 : 1;
        if (optCategory < 0) optCategory = OPT_CATEGORIES - 1;
        else if (optCategory >= OPT_CATEGORIES) optCategory = 0;
        optItemHighlight = 0;
        s.optScroll = 0.0f;
    }
    s.optTabHighlight = optCategory;

    const int rowCount = g_optionRowCount[optCategory];
    // Index rowCount represents the bottom "Done" button
    if (optItemHighlight < 0) optItemHighlight = 0;
    if (optItemHighlight > rowCount) optItemHighlight = rowCount;

    if (pressed & PSP_CTRL_UP) {
        if (optItemHighlight == rowCount) optItemHighlight = rowCount - 1;
        else if (optItemHighlight >= 2)   optItemHighlight -= 2;
    }
    if (pressed & PSP_CTRL_DOWN) {
        if (optItemHighlight < rowCount) {
            int next = optItemHighlight + 2;
            optItemHighlight = (next < rowCount) ? next : rowCount;
        }
    }
    if (pressed & PSP_CTRL_CIRCLE) {
        optionsSave();
        optionsBrightnessCommit();
        if (g_optionsOpen) { g_optionsOpen = false; g_paused = true; }
        else               s.screen = SCREEN_TITLE;
        return;
    }

    if (optItemHighlight == rowCount) {
        if (pressed & PSP_CTRL_CROSS) {
            optionsSave();
            optionsBrightnessCommit();
            if (g_optionsOpen) { g_optionsOpen = false; g_paused = true; }
            else               s.screen = SCREEN_TITLE;
        }
        return;
    }

    const OptionRowDef& row = g_optionRows[optCategory][optItemHighlight];
    int  idx  = g_optionValueIdx[optCategory][optItemHighlight];
    int  nVal = rowValueCount(optCategory, optItemHighlight);
    bool isSlider = row.percent || (!optionRowIsBoolean(row) && !row.button && nVal > 4);

    if (pressed & PSP_CTRL_LEFT) {
        if (isSlider && idx > 0) {
            g_optionValueIdx[optCategory][optItemHighlight] = idx - 1;
            optionsApply();
        } else if ((optItemHighlight % 2) == 1) {
            optItemHighlight--;
        } else if (idx > 0) {
            g_optionValueIdx[optCategory][optItemHighlight] = idx - 1;
            optionsApply();
        }
    }
    if (pressed & PSP_CTRL_RIGHT) {
        if (isSlider && idx < nVal - 1) {
            g_optionValueIdx[optCategory][optItemHighlight] = idx + 1;
            optionsApply();
        } else if ((optItemHighlight % 2) == 0 && optItemHighlight + 1 < rowCount) {
            optItemHighlight++;
        } else if (idx < nVal - 1) {
            g_optionValueIdx[optCategory][optItemHighlight] = idx + 1;
            optionsApply();
        }
    }
    if (pressed & PSP_CTRL_CROSS) {
        if (row.button) {
            if (optCategory == CAT_GAME && optItemHighlight == ROW_SKIN) skinPageOpen();
            else controlsPageOpen();
        } else if (nVal > 1) {
            g_optionValueIdx[optCategory][optItemHighlight] = (idx + 1) % nVal;
            optionsApply();
        }
    }
}

void OptionsScreen::renderContent(MenuState& s) {
    if (controlsPageIsOpen()) { controlsPageRender(s); return; }
    if (skinPageIsOpen())     { skinPageRender(s); return; }

    Font& font = s.font;
    if (!s.haveFont) return;
    sceGuDisable(GU_DEPTH_TEST);

    // Header title
    const char* title = g_optionCategoryNames[s.optCategory];
    float tw = (float)fontTextWidth(&font, title);
    fontDrawTextShadow(&font, floorf((480.0f - tw) * 0.5f), 6.0f, title, JAVA_COL_WHITE, 1.0f);

    // Horizontal Java category buttons (L/R switches)
    const float tabW = 108.0f, tabH = 18.0f, tabGap = 6.0f;
    const float tabX0 = (480.0f - (tabW * 4.0f + tabGap * 3.0f)) * 0.5f;
    for (int c = 0; c < OPT_CATEGORIES; c++) {
        float tx = tabX0 + (float)c * (tabW + tabGap);
        bool activeTab = (s.optCategory == c);
        javaDrawButton(tx, 20.0f, tabW, tabH, activeTab, true);
        javaDrawButtonLabel(font, tx, 20.0f, tabW, tabH, g_optionCategoryNames[c], activeTab, true, 1.0f);
    }

    // 2-column grid of Java stone buttons & Java stone sliders
    const int rowCount = g_optionRowCount[s.optCategory];
    const float paneY = 48.0f;
    const float paneH = 178.0f; // 48..226
    const float colW  = 212.0f;
    const float colGap = 12.0f;
    const float gridX0 = (480.0f - (colW * 2.0f + colGap)) * 0.5f;
    const float btnH   = 20.0f;
    const float rowStep = 24.0f;

    const int numGridRows = (rowCount + 1) / 2;
    const float contentH  = (float)numGridRows * rowStep + 4.0f;
    int selGridRow = (s.optItemHighlight < rowCount) ? (s.optItemHighlight / 2) : (numGridRows - 1);
    float targetScroll = (float)selGridRow * rowStep - (paneH - rowStep) * 0.5f;
    float maxScroll = contentH - paneH;
    if (maxScroll < 0.0f) maxScroll = 0.0f;
    if (targetScroll < 0.0f) targetScroll = 0.0f;
    if (targetScroll > maxScroll) targetScroll = maxScroll;
    s.optScroll += (targetScroll - s.optScroll) * 0.35f;
    if (fabsf(targetScroll - s.optScroll) < 0.5f) s.optScroll = targetScroll;

    sceGuScissor(0, (int)paneY, 480, (int)paneH);
    for (int r = 0; r < rowCount; r++) {
        const OptionRowDef& row = g_optionRows[s.optCategory][r];
        int valIdx = g_optionValueIdx[s.optCategory][r];
        int nVals  = rowValueCount(s.optCategory, r);
        int gc = r % 2;
        int gr = r / 2;
        float bx = gridX0 + (float)gc * (colW + colGap);
        float by = paneY + 2.0f + (float)gr * rowStep - s.optScroll;
        if (by + btnH < paneY || by > paneY + paneH) continue;

        bool hovered = (s.optItemHighlight == r);
        char lbl[96];
        const int nCap = (int)(sizeof(row.values) / sizeof(row.values[0]));
        const int nShown = (nVals < nCap) ? nVals : nCap;
        if (row.button) {
            if (valIdx >= 0 && valIdx < nShown && row.values[valIdx])
                snprintf(lbl, sizeof(lbl), "%s: %s", row.label, row.values[valIdx]);
            else
                snprintf(lbl, sizeof(lbl), "%s...", row.label);
            javaDrawButton(bx, by, colW, btnH, hovered);
            javaDrawButtonLabel(font, bx, by, colW, btnH, lbl, hovered);
        } else if (row.percent) {
            int pct = row.percentMin + valIdx * row.percentStep;
            if (strcmp(row.label, "Brightness") == 0) {
                if (valIdx == 0) snprintf(lbl, sizeof(lbl), "Brightness: Moody");
                else if (valIdx == nVals - 1) snprintf(lbl, sizeof(lbl), "Brightness: Bright");
                else snprintf(lbl, sizeof(lbl), "Brightness: +%d%%", pct);
            } else {
                snprintf(lbl, sizeof(lbl), "%s: %d%%", row.label, pct);
            }
            float frac = (nVals > 1) ? (float)valIdx / (float)(nVals - 1) : 0.0f;
            javaDrawSlider(font, bx, by, colW, btnH, lbl, frac, hovered);
        } else {
            const char* vtxt = (valIdx >= 0 && valIdx < nShown && row.values[valIdx]) ? row.values[valIdx] : "";
            if (strcmp(vtxt, "On") == 0) vtxt = "ON";
            else if (strcmp(vtxt, "Off") == 0) vtxt = "OFF";
            snprintf(lbl, sizeof(lbl), "%s: %s", row.label, vtxt);
            javaDrawButton(bx, by, colW, btnH, hovered);
            javaDrawButtonLabel(font, bx, by, colW, btnH, lbl, hovered);
        }
    }
    sceGuScissor(0, 0, 480, 272);

    if (maxScroll > 0.0f) {
        guiScrollbar(gridX0 + colW * 2.0f + colGap + 4.0f, paneY + 2.0f, 5.0f, paneH - 4.0f,
                     contentH, s.optScroll);
    }

    // Centered "Done" button in bottom dirt band
    const float doneW = 200.0f, doneH = 20.0f;
    const float doneX = (480.0f - doneW) * 0.5f;
    const float doneY = 232.0f;
    bool doneHov = (s.optItemHighlight == rowCount);
    javaDrawButton(doneX, doneY, doneW, doneH, doneHov);
    javaDrawButtonLabel(font, doneX, doneY, doneW, doneH, "Done", doneHov);

    sceGuEnable(GU_DEPTH_TEST);
}

static OptionsScreen s_optionsScreen;
Screen& optionsScreen() { return s_optionsScreen; }
