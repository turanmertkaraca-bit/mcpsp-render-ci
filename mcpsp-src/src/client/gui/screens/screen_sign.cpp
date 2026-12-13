
#include <pspctrl.h>
#include <pspgu.h>
#include <cstdio>
#include <cstring>

#include "client/gui/screens/menu.h"
#include "client/gui/screens/screen.h"
#include "client/renderer/tileentity/tile_entity_renderer.h"
#include "gpu/sprite.h"
#include "platform/audio/sound.h"
#include "world/level/tile/entity/sign_tile_entity.h"
#include "world/level/level.h"

SignTileEntity* g_signEditing = 0;

static int s_signX = 0, s_signY = 0, s_signZ = 0;

void signEditRemember(int x, int y, int z) { s_signX = x; s_signY = y; s_signZ = z; }

SignTileEntity* signEditLive() {
    if (!g_signEditing) return 0;
    TileEntity* te = g_level.getTileEntity(s_signX, s_signY, s_signZ);
    if (te && te->type == TE_SIGN) return (SignTileEntity*)te;
    signStopEdit();
    return 0;
}

void signStopEdit() {
    g_signEditing = 0;
    signOskForget();
}
struct SignScreen : Screen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

void SignScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int ) {
    (void)s;
    SignTileEntity* ste = signEditLive();
    if (!ste) return;

    int sel = ste->selectedLine;
    if ((pressed & PSP_CTRL_UP) && sel > 0) {
        ste->selectedLine = sel - 1;
        soundPlay("random.click", 1.0f, 1.0f);
    }
    if ((pressed & PSP_CTRL_DOWN) && sel < SignTileEntity::NUM_LINES - 1) {
        ste->selectedLine = sel + 1;
        soundPlay("random.click", 1.0f, 1.0f);
    }
    if (pressed & PSP_CTRL_CROSS) signEditLine(ste->selectedLine);
    if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) {
        ste->selectedLine = -1;
        signStopEdit();
    }
}

// ---------------------------------------------------------------------------
// Sign editor geometry.
//
// The board is the sign.png face stretched to 64x32 * SCALE. The four text lines
// are then drawn at fontSnapScale(SCALE * 8/11) -- the 8/11 being the ratio of a
// glyph cell to the 11-texel line pitch in the art.
//
// That snap used to give scale 3 at SCALE 3.825, i.e. 24px per glyph cell. A full
// 15 character line (SignTileEntity::MAX_LINE_LENGTH) is 90 raw font units, so it
// came out 270px wide -- wider than the 244.8px board, spilling 13px past BOTH
// edges onto the world behind it. A selected line adds the "> " / " <" marker,
// making it 288px. fontDrawText() has no clipping, and the board is the only thing
// on screen, so the control here is width, not the hint row.
//
// The fix keeps the integer rule and adds a fit test per line: start at
// SIGN_TEXT_MAX_S and step down by 1.0 until the measured line fits the board
// with SIGN_TEXT_MARGIN either side. Scale therefore stays an integer, and a line
// can only ever shrink -- a typical 15 character line fits at 2 (180px of the
// 244.8px board); only a pathological string of the widest glyphs drops to 1.
// ---------------------------------------------------------------------------
static constexpr float SIGN_SCALE   = ((272.0f / 2.0f) / 32.0f) * 0.9f;   // 3.825
static constexpr float SIGN_BOARD_W = 64.0f * SIGN_SCALE;                  // 244.8px
static constexpr float SIGN_TEXT_MAX_S  = 2.0f;
static constexpr float SIGN_TEXT_MARGIN = 4.0f;
// Widest glyph advance in the shipped font is 7 for printable ASCII ('@', '~');
// use it for the bound so the assert does not depend on the current text.
static constexpr float SIGN_MAX_ADVANCE = 7.0f;
// Longest legal string: MAX_LINE_LENGTH glyphs plus the "> " and " <" markers.
static constexpr float SIGN_WIDEST_RAW =
    SIGN_MAX_ADVANCE * (float)(SignTileEntity::MAX_LINE_LENGTH + 4);
// The floor of the fit loop is scale 1.0; that has to fit, or the line is clipped.
static_assert(SIGN_WIDEST_RAW * 1.0f + 2.0f * SIGN_TEXT_MARGIN <= SIGN_BOARD_W,
              "sign: a full-length sign line could not be made to fit the board");
// A plain MAX_LINE_LENGTH line (no "> "/" <" markers) must fit at the nominal
// scale -- the fit loop is the safety net for pathological strings, not something
// a normal sign should ever trip. This is the assert that catches raising
// SIGN_TEXT_MAX_S back to 3, the value that shipped the 270px-wide line.
static constexpr float SIGN_PLAIN_WIDEST_RAW =
    SIGN_MAX_ADVANCE * (float)SignTileEntity::MAX_LINE_LENGTH;
static_assert(SIGN_PLAIN_WIDEST_RAW * SIGN_TEXT_MAX_S + 2.0f * SIGN_TEXT_MARGIN
                  <= SIGN_BOARD_W,
              "sign: a full-length sign line would not fit the board at the nominal scale");
// Four lines at the original pitch, at the maximum scale, must stay on the face.
static_assert(SIGN_SCALE * (2.0f + (8.0f / 11.0f) * 10.0f * 3.0f)
                  + 8.0f * SIGN_TEXT_MAX_S <= 32.0f * SIGN_SCALE,
              "sign: the fourth line would run off the bottom of the board");
// The board is vertically CENTRED, so its bottom edge is a function of SIGN_SCALE
// and nothing above pins it: the width asserts measure against the board, and the
// "fourth line on the face" assert measures against the board too. Raising
// SIGN_SCALE therefore keeps every one of them happy while pushing the whole
// editor down into the hint row. These are the frame-relative bounds.
static constexpr float SIGN_BOARD_H = 32.0f * SIGN_SCALE;
static constexpr float SIGN_BOARD_Y = (272.0f - SIGN_BOARD_H) / 2.0f;
// fontDrawText() (not ...Shadow) is used for the lines, so a line inks 8*scale
// rows with no shadow offset to add.
static constexpr float SIGN_LAST_LINE_BOT =
    SIGN_BOARD_Y + SIGN_SCALE * 2.0f + SIGN_SCALE * (8.0f / 11.0f) * 10.0f * 3.0f
    + 8.0f * SIGN_TEXT_MAX_S;
static_assert(SIGN_BOARD_Y + SIGN_BOARD_H <= UI_HINTS_Y,
              "sign: the board would overlap the button-hint row");
static_assert(SIGN_LAST_LINE_BOT <= UI_HINTS_Y,
              "sign: the fourth line would overlap the button-hint row");
static_assert(SIGN_BOARD_Y >= 0.0f, "sign: the board would be off the top of the frame");

void SignScreen::renderContent(MenuState& s) {
    SignTileEntity* ste = signEditLive();
    if (!ste) return;

    sceGuDisable(GU_DEPTH_TEST);

    const float scale = SIGN_SCALE;
    const float bx = 480.0f / 2.0f - 32.0f * scale;

    const float by = (272.0f - 32.0f * scale) / 2.0f;
    Texture* tex = signBoardTexture();
    if (tex) {
        textureBind(tex);
        spriteDraw(tex, bx, by, 64.0f * scale, 32.0f * scale,
                   2.0f, 2.0f, 23.0f, 12.0f, WHITE);
    }

    if (s.haveFont) {

        const float lineStep = scale * (8.0f / 11.0f) * 10.0f;
        for (int i = 0; i < SignTileEntity::NUM_LINES; i++) {
            const std::string& msg = ste->messages[i];
            char buf[40];

            if (i == ste->selectedLine && msg.length() < 14)
                snprintf(buf, sizeof(buf), "> %s <", msg.c_str());
            else {
                strncpy(buf, msg.c_str(), sizeof(buf) - 1);
                buf[sizeof(buf) - 1] = 0;
            }
            // Integer scale only: shrink by whole steps until the line fits the
            // board. SIGN_TEXT_MAX_S and the floor of 1.0 are pinned by the
            // static_asserts above.
            const float maxW = SIGN_BOARD_W - 2.0f * SIGN_TEXT_MARGIN;
            float ts = SIGN_TEXT_MAX_S;
            while (ts > 1.0f && fontTextWidth(&s.font, buf) * ts > maxW)
                ts -= 1.0f;

            float x = 480.0f / 2.0f - fontTextWidth(&s.font, buf) * ts / 2.0f;
            if (x < bx + SIGN_TEXT_MARGIN) x = bx + SIGN_TEXT_MARGIN;
            float y = by + scale * 2.0f + lineStep * (float)i;
            fontDrawText(&s.font, x, y, buf, 0xFF000000u, ts);
        }
    }

    ButtonHint h[4];
    int n = 0;
    h[n++] = menuFaceHint(true, "Write");
    h[n++] = menuFaceHint(false, "Exit");
    int sel = ste->selectedLine;
    bool canUp   = sel > 0;
    bool canDown = sel >= 0 && sel < SignTileEntity::NUM_LINES - 1;
    if (canUp)   h[n++] = (ButtonHint){ BTN_ICON_UP,   PSP_CTRL_UP,   canDown ? "" : "Move row" };
    if (canDown) h[n++] = (ButtonHint){ BTN_ICON_DOWN, PSP_CTRL_DOWN, "Move row" };

    buttonHintsDraw(s, h, n, UI_HINTS_Y);

    sceGuEnable(GU_DEPTH_TEST);
}

static SignScreen s_signScreen;
Screen& signScreen() { return s_signScreen; }
