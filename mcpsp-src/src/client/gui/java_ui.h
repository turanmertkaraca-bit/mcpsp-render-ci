#ifndef MCPSP_CLIENT_GUI_JAVA_UI_H
#define MCPSP_CLIENT_GUI_JAVA_UI_H

#include <cmath>
#include "world/item/item_instance.h"
#include "world/item/enchant.h"
#include <cstring>
#include <pspkernel.h>
#include <pspgu.h>
#include "client/gui/screens/menu.h"
#include "client/gui/hud.h"
#include "gpu/font.h"

// PSP GU uses ABGR byte order (0xAABBGGRR). Always build colors through these
// macros so Java hex colors (#RRGGBB) never get red/blue swapped.
#define JAVA_RGBA(r, g, b, a)     ((((unsigned int)(a) & 0xFFu) << 24) |      (((unsigned int)(b) & 0xFFu) << 16) |      (((unsigned int)(g) & 0xFFu) <<  8) |       ((unsigned int)(r) & 0xFFu))
#define JAVA_RGB(r, g, b) JAVA_RGBA(r, g, b, 255)

// Java 1.7.10 canonical palette (ABGR)
static constexpr unsigned int JAVA_COL_WHITE      = JAVA_RGB(255, 255, 255);
static constexpr unsigned int JAVA_COL_BTN_TEXT   = JAVA_RGB(224, 224, 224);
static constexpr unsigned int JAVA_COL_BTN_HOVER  = JAVA_RGB(255, 255, 160); // #FFFFA0
static constexpr unsigned int JAVA_COL_BTN_DIS    = JAVA_RGB(160, 160, 160);
static constexpr unsigned int JAVA_COL_LABEL      = JAVA_RGB(160, 160, 160);
static constexpr unsigned int JAVA_COL_DARK_TEXT  = JAVA_RGB(64,  64,  64);  // #404040
static constexpr unsigned int JAVA_COL_PANEL_BG   = JAVA_RGB(198, 198, 198); // #C6C6C6
static constexpr unsigned int JAVA_COL_PANEL_HI   = JAVA_RGB(255, 255, 255);
static constexpr unsigned int JAVA_COL_PANEL_SH   = JAVA_RGB(85,  85,  85);  // #555555
static constexpr unsigned int JAVA_COL_SLOT_BG    = JAVA_RGB(139, 139, 139); // #8B8B8B
static constexpr unsigned int JAVA_COL_SLOT_DARK  = JAVA_RGB(55,  55,  55);  // #373737
static constexpr unsigned int JAVA_COL_SLOT_HI    = JAVA_RGB(255, 255, 255);
static constexpr unsigned int JAVA_COL_BLACK      = JAVA_RGB(0,   0,   0);

// Exact Java 1.7.10 GuiScreen.drawWorldBackground() translucent dark gradient
static inline void javaDrawWorldBackdrop() {
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    guiFillGradient(0.0f, 0.0f, 480.0f, 272.0f,
                    JAVA_RGBA(16, 16, 16, 108), JAVA_RGBA(16, 16, 16, 132));
}

// Java 1.7.10 GuiSlot darkened dirt scroll well + header/footer dirt bands +
// signature 4px top/bottom black-to-transparent drop shadows.
static inline void javaDrawDirtList(MenuState& s, float topH, float botH) {
    float listH = 272.0f - topH - botH;
    if (listH < 0.0f) listH = 0.0f;
    if (s.haveBg) {
        // Dark middle well (tint 32/255 = 0x20)
        drawDirtBackground(s, topH, listH, 0.0f, JAVA_RGB(32, 32, 32));
        // Header & footer dirt (tint 64/255 = 0x40)
        drawDirtBackground(s, 0.0f, topH, 0.0f, JAVA_RGB(64, 64, 64));
        drawDirtBackground(s, 272.0f - botH, botH, 0.0f, JAVA_RGB(64, 64, 64));
    } else {
        guiFill(0.0f, topH, 480.0f, listH, JAVA_RGB(20, 16, 12));
        guiFill(0.0f, 0.0f, 480.0f, topH, JAVA_RGB(42, 32, 24));
        guiFill(0.0f, 272.0f - botH, 480.0f, botH, JAVA_RGB(42, 32, 24));
    }
    // 4px drop shadows into the scroll well
    guiFillGradient(0.0f, topH, 480.0f, 4.0f, JAVA_RGBA(0, 0, 0, 255), JAVA_RGBA(0, 0, 0, 0));
    guiFillGradient(0.0f, 272.0f - botH - 4.0f, 480.0f, 4.0f,
                    JAVA_RGBA(0, 0, 0, 0), JAVA_RGBA(0, 0, 0, 255));
}

// Pixel-accurate Java 1.7.10 widgets.png stone button in screen pixels.
static inline void javaDrawButton(float px, float py, float pw, float ph,
                                  bool hovered, bool active = true) {
    px = floorf(px + 0.5f);
    py = floorf(py + 0.5f);
    pw = floorf(pw + 0.5f);
    ph = floorf(ph + 0.5f);
    if (pw < 4.0f || ph < 4.0f) return;

    // 1px solid black outer frame
    guiFill(px, py, pw, ph, JAVA_COL_BLACK);

    if (!active) {
        guiFill(px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, JAVA_RGB(46, 46, 46));
        return;
    }

    const unsigned int faceTop = hovered ? JAVA_RGB(130, 141, 198) : JAVA_RGB(116, 116, 116);
    const unsigned int faceBot = hovered ? JAVA_RGB(115, 125, 179) : JAVA_RGB(102, 102, 102);
    const unsigned int hiCol   = hovered ? JAVA_RGB(186, 198, 255) : JAVA_RGB(170, 170, 170);
    const unsigned int shCol   = hovered ? JAVA_RGB(78,  86,  134) : JAVA_RGB(84,  84,  84);
    const unsigned int grain   = hovered ? JAVA_RGB(139, 150, 208) : JAVA_RGB(124, 124, 124);

    // Main stone face with subtle vertical shading
    guiFillGradient(px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, faceTop, faceBot);

    // Subtle stone texture bands (authentic widgets.png feel without noisy scaling)
    if (ph >= 12.0f) {
        guiFill(px + 2.0f, py + 3.0f, pw - 4.0f, 1.0f, grain);
        guiFill(px + 2.0f, py + floorf(ph * 0.5f), pw - 4.0f, 1.0f, grain);
    }

    // Top & left 1px highlight bevel
    guiFill(px + 1.0f, py + 1.0f, pw - 2.0f, 1.0f, hiCol);
    guiFill(px + 1.0f, py + 1.0f, 1.0f, ph - 3.0f, hiCol);

    // Bottom 2px & right 1px shadow bevel
    guiFill(px + 1.0f, py + ph - 3.0f, pw - 2.0f, 2.0f, shCol);
    guiFill(px + pw - 2.0f, py + 1.0f, 1.0f, ph - 2.0f, shCol);
}

static inline void javaDrawButtonLabel(const Font& font, float px, float py, float pw, float ph,
                                       const char* label, bool hovered, bool active = true,
                                       float scale = 1.0f) {
    if (!label || !label[0]) return;
    const unsigned int col = !active ? JAVA_COL_BTN_DIS
                           : hovered ? JAVA_COL_BTN_HOVER
                                     : JAVA_COL_BTN_TEXT;
    float tw = (float)fontTextWidth(&font, label) * scale;
    float tx = floorf(px + (pw - tw) * 0.5f);
    float ty = floorf(py + (ph - 8.0f * scale) * 0.5f);
    fontDrawTextShadow(&font, tx, ty, label, col, scale);
}

// Java 1.7.10 GuiOptionSlider in screen pixels
static inline void javaDrawSlider(const Font& font, float px, float py, float pw, float ph,
                                  const char* label, float frac, bool hovered,
                                  bool active = true, float scale = 1.0f) {
    px = floorf(px + 0.5f);
    py = floorf(py + 0.5f);
    pw = floorf(pw + 0.5f);
    ph = floorf(ph + 0.5f);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;

    // Recessed disabled-button track
    guiFill(px, py, pw, ph, JAVA_COL_BLACK);
    guiFill(px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, JAVA_RGB(48, 48, 48));
    guiFill(px + 1.0f, py + 1.0f, pw - 2.0f, 1.0f, JAVA_RGB(34, 34, 34));

    // 8px raised Java stone thumb
    const float knobW = 8.0f;
    float kx = floorf(px + frac * (pw - knobW));
    javaDrawButton(kx, py, knobW, ph, hovered, active);

    // Centered label over track
    javaDrawButtonLabel(font, px, py, pw, ph, label, hovered, active, scale);
}

// Java 1.7.10 GuiTextField in screen pixels
static inline void javaDrawTextField(const Font& font, float px, float py, float pw, float ph,
                                     const char* text, const char* placeholder,
                                     bool focused, float scale = 1.0f) {
    px = floorf(px + 0.5f);
    py = floorf(py + 0.5f);
    pw = floorf(pw + 0.5f);
    ph = floorf(ph + 0.5f);
    const unsigned int border = focused ? JAVA_COL_WHITE : JAVA_RGB(160, 160, 160);
    guiFill(px, py, pw, ph, border);
    guiFill(px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, JAVA_COL_BLACK);

    const bool empty = (!text || !text[0]);
    const char* shown = empty ? (placeholder ? placeholder : "") : text;
    float ty = floorf(py + (ph - 8.0f * scale) * 0.5f);
    float tx = px + 4.0f;
    if (shown[0]) {
        fontDrawTextClipped(&font, tx, ty, shown,
                            empty ? JAVA_RGB(112, 112, 112) : JAVA_RGB(224, 224, 224),
                            scale, (pw - 12.0f) / scale);
    }
    if (focused) {
        unsigned int blink = (sceKernelGetSystemTimeLow() / 400000u) & 1u;
        if (blink == 0) {
            float curW = empty ? 0.0f : (float)fontTextWidth(&font, text) * scale;
            if (curW > pw - 14.0f) curW = pw - 14.0f;
            fontDrawTextShadow(&font, tx + curW, ty, "_", JAVA_COL_WHITE, scale);
        }
    }
}

// Pixel-exact Java 1.7.10 #C6C6C6 beveled container panel (matches pc_inventory.png)
static inline void javaDrawPanel(float px, float py, float pw, float ph) {
    px = floorf(px); py = floorf(py); pw = floorf(pw); ph = floorf(ph);
    // Clipped-corner 1px black outer frame
    guiFill(px + 2.0f, py,        pw - 4.0f, 1.0f, JAVA_COL_BLACK);
    guiFill(px + 2.0f, py + ph - 1.0f, pw - 4.0f, 1.0f, JAVA_COL_BLACK);
    guiFill(px,        py + 2.0f, 1.0f, ph - 4.0f, JAVA_COL_BLACK);
    guiFill(px + pw - 1.0f, py + 2.0f, 1.0f, ph - 4.0f, JAVA_COL_BLACK);
    // Diagonal corner pixels
    guiFill(px + 1.0f, py + 1.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
    guiFill(px + pw - 2.0f, py + 1.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
    guiFill(px + 1.0f, py + ph - 2.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
    guiFill(px + pw - 2.0f, py + ph - 2.0f, 1.0f, 1.0f, JAVA_COL_BLACK);

    // Panel body #C6C6C6
    guiFill(px + 1.0f, py + 2.0f, pw - 2.0f, ph - 4.0f, JAVA_COL_PANEL_BG);
    guiFill(px + 2.0f, py + 1.0f, pw - 4.0f, ph - 2.0f, JAVA_COL_PANEL_BG);

    // 2px white top/left highlight bevel
    guiFill(px + 2.0f, py + 1.0f, pw - 5.0f, 2.0f, JAVA_COL_PANEL_HI);
    guiFill(px + 1.0f, py + 2.0f, 2.0f, ph - 5.0f, JAVA_COL_PANEL_HI);

    // 2px dark #555555 bottom/right shadow bevel
    guiFill(px + 3.0f, py + ph - 3.0f, pw - 5.0f, 2.0f, JAVA_COL_PANEL_SH);
    guiFill(px + pw - 3.0f, py + 3.0f, 2.0f, ph - 5.0f, JAVA_COL_PANEL_SH);
}

// Java 1.7.10 18x18 recessed item slot (interior 16x16 starts at px+1, py+1)
static inline void javaDrawSlot(float px, float py, float size = 18.0f) {
    px = floorf(px); py = floorf(py);
    guiFill(px, py, size, size, JAVA_COL_SLOT_BG);
    // Top & left 1px dark #373737
    guiFill(px, py, size - 1.0f, 1.0f, JAVA_COL_SLOT_DARK);
    guiFill(px, py, 1.0f, size - 1.0f, JAVA_COL_SLOT_DARK);
    // Bottom & right 1px white #FFFFFF
    guiFill(px + 1.0f, py + size - 1.0f, size - 1.0f, 1.0f, JAVA_COL_SLOT_HI);
    guiFill(px + size - 1.0f, py + 1.0f, 1.0f, size - 1.0f, JAVA_COL_SLOT_HI);
}

// Java 1.7.10 26x26 output slot (interior 16x16 item centered at px+5, py+5)
static inline void javaDrawBigSlot(float px, float py) {
    javaDrawSlot(px, py, 26.0f);
}

// Java 1.7.10 Creative top/bottom tab
static inline void javaDrawTab(float px, float py, float pw, float ph, bool top, bool selected) {
    px = floorf(px); py = floorf(py); pw = floorf(pw); ph = floorf(ph);
    const unsigned int bg = selected ? JAVA_COL_PANEL_BG : JAVA_COL_SLOT_BG;
    const unsigned int hi = selected ? JAVA_COL_PANEL_HI : JAVA_RGB(175, 175, 175);
    const unsigned int sh = selected ? JAVA_COL_PANEL_SH : JAVA_COL_SLOT_DARK;

    if (top) {
        guiFill(px + 2.0f, py, pw - 4.0f, 1.0f, JAVA_COL_BLACK);
        guiFill(px + 1.0f, py + 1.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
        guiFill(px + pw - 2.0f, py + 1.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
        guiFill(px, py + 2.0f, 1.0f, ph - 2.0f, JAVA_COL_BLACK);
        guiFill(px + pw - 1.0f, py + 2.0f, 1.0f, ph - 2.0f, JAVA_COL_BLACK);
        guiFill(px + 1.0f, py + 2.0f, pw - 2.0f, ph - 2.0f, bg);
        guiFill(px + 2.0f, py + 1.0f, pw - 4.0f, 1.0f, hi);
        guiFill(px + 1.0f, py + 2.0f, 2.0f, ph - 2.0f, hi);
        guiFill(px + pw - 3.0f, py + 2.0f, 2.0f, ph - 2.0f, sh);
        if (selected) {
            // Seamlessly merge into top border of panel
            guiFill(px + 1.0f, py + ph - 1.0f, pw - 2.0f, 4.0f, JAVA_COL_PANEL_BG);
            guiFill(px + 1.0f, py + ph - 1.0f, 2.0f, 4.0f, JAVA_COL_PANEL_HI);
            guiFill(px + pw - 3.0f, py + ph - 1.0f, 2.0f, 4.0f, JAVA_COL_PANEL_SH);
        }
    } else {
        guiFill(px + 2.0f, py + ph - 1.0f, pw - 4.0f, 1.0f, JAVA_COL_BLACK);
        guiFill(px + 1.0f, py + ph - 2.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
        guiFill(px + pw - 2.0f, py + ph - 2.0f, 1.0f, 1.0f, JAVA_COL_BLACK);
        guiFill(px, py, 1.0f, ph - 2.0f, JAVA_COL_BLACK);
        guiFill(px + pw - 1.0f, py, 1.0f, ph - 2.0f, JAVA_COL_BLACK);
        guiFill(px + 1.0f, py, pw - 2.0f, ph - 2.0f, bg);
        guiFill(px + 1.0f, py, 2.0f, ph - 2.0f, hi);
        guiFill(px + pw - 3.0f, py, 2.0f, ph - 2.0f, sh);
        guiFill(px + 2.0f, py + ph - 3.0f, pw - 4.0f, 2.0f, sh);
    }
}

// Java 1.7.10 slot hover highlight + crisp 1px PSP cursor frame
static inline void javaDrawSlotHighlight(float itemX, float itemY, float itemSize = 16.0f) {
    guiFill(itemX, itemY, itemSize, itemSize, JAVA_RGBA(255, 255, 255, 110));
    guiFill(itemX - 1.0f, itemY - 1.0f, itemSize + 2.0f, 1.0f, JAVA_COL_WHITE);
    guiFill(itemX - 1.0f, itemY + itemSize, itemSize + 2.0f, 1.0f, JAVA_COL_WHITE);
    guiFill(itemX - 1.0f, itemY - 1.0f, 1.0f, itemSize + 2.0f, JAVA_COL_WHITE);
    guiFill(itemX + itemSize, itemY - 1.0f, 1.0f, itemSize + 2.0f, JAVA_COL_WHITE);
}

// Java 1.7.10 dark purple-bordered item tooltip, clamped cleanly above hints
static inline void javaDrawTooltip(const Font& font, float anchorX, float anchorY,
                                   const char* text, float scale = 1.0f) {
    if (!text || !text[0]) return;
    float tw = (float)fontTextWidth(&font, text) * scale;
    float bw = tw + 8.0f;
    float bh = 8.0f * scale + 6.0f;
    float bx = floorf(anchorX);
    float by = floorf(anchorY - bh - 4.0f);
    if (bx + bw > 476.0f) bx = 476.0f - bw;
    if (bx < 4.0f) bx = 4.0f;
    if (by < 4.0f) by = anchorY + 20.0f;
    if (by + bh > UI_HINTS_Y - 2.0f) by = UI_HINTS_Y - 2.0f - bh;

    const unsigned int bg  = JAVA_RGBA(16, 0, 16, 240);
    const unsigned int bHi = JAVA_RGBA(80, 0, 255, 180);
    const unsigned int bLo = JAVA_RGBA(40, 0, 127, 180);

    // Outer 1px clipped frame
    guiFill(bx + 1.0f, by,        bw - 2.0f, bh,        bg);
    guiFill(bx,        by + 1.0f, bw,        bh - 2.0f, bg);
    // Inner purple gradient border
    guiFill(bx + 1.0f, by + 1.0f, bw - 2.0f, 1.0f, bHi);
    guiFill(bx + 1.0f, by + bh - 2.0f, bw - 2.0f, 1.0f, bLo);
    guiFillGradient(bx + 1.0f, by + 1.0f, 1.0f, bh - 2.0f, bHi, bLo);
    guiFillGradient(bx + bw - 2.0f, by + 1.0f, 1.0f, bh - 2.0f, bHi, bLo);

    fontDrawTextShadow(&font, bx + 4.0f, by + 3.0f, text, JAVA_COL_WHITE, scale);
}

static inline void javaDrawItemTooltip(const Font& font, float anchorX, float anchorY,
                                       const ItemInstance* item, const char* name,
                                       float scale = 1.0f) {
    if (!name || !name[0]) return;
    if (!item || !item->isEnchanted()) {
        javaDrawTooltip(font, anchorX, anchorY, name, scale);
        return;
    }
    char ebuf[48];
    enchFormatTooltip(item->ench, ebuf, (int)sizeof(ebuf));
    if (!ebuf[0]) {
        javaDrawTooltip(font, anchorX, anchorY, name, scale);
        return;
    }
    float tw1 = (float)fontTextWidth(&font, name) * scale;
    float tw2 = (float)fontTextWidth(&font, ebuf) * scale;
    float tw = tw1 > tw2 ? tw1 : tw2;
    float lineH = 8.0f * scale + 2.0f;
    float bw = tw + 8.0f;
    float bh = lineH * 2.0f + 5.0f;
    float bx = floorf(anchorX);
    float by = floorf(anchorY - bh - 4.0f);
    if (bx + bw > 476.0f) bx = 476.0f - bw;
    if (bx < 4.0f) bx = 4.0f;
    if (by < 4.0f) by = anchorY + 20.0f;
    if (by + bh > UI_HINTS_Y - 2.0f) by = UI_HINTS_Y - 2.0f - bh;
    const unsigned int bg  = JAVA_RGBA(16, 0, 16, 240);
    const unsigned int bHi = JAVA_RGBA(120, 40, 255, 210);
    const unsigned int bLo = JAVA_RGBA(55, 0, 145, 200);
    guiFill(bx + 1.0f, by,        bw - 2.0f, bh,        bg);
    guiFill(bx,        by + 1.0f, bw,        bh - 2.0f, bg);
    guiFill(bx + 1.0f, by + 1.0f, bw - 2.0f, 1.0f, bHi);
    guiFill(bx + 1.0f, by + bh - 2.0f, bw - 2.0f, 1.0f, bLo);
    guiFillGradient(bx + 1.0f, by + 1.0f, 1.0f, bh - 2.0f, bHi, bLo);
    guiFillGradient(bx + bw - 2.0f, by + 1.0f, 1.0f, bh - 2.0f, bHi, bLo);
    fontDrawTextShadow(&font, bx + 4.0f, by + 3.0f, name, JAVA_RGB(85, 255, 255), scale);
    fontDrawTextShadow(&font, bx + 4.0f, by + 3.0f + lineH, ebuf, JAVA_RGB(190, 145, 255), scale);
}

// Java 1.7.10 container scrollbar (Creative inventory)
static inline void javaDrawScrollbar(float px, float py, float pw, float ph,
                                     float frac, float thumbFrac, bool enabled) {
    guiFill(px, py, pw, ph, JAVA_COL_SLOT_BG);
    guiFill(px, py, pw - 1.0f, 1.0f, JAVA_COL_SLOT_DARK);
    guiFill(px, py, 1.0f, ph - 1.0f, JAVA_COL_SLOT_DARK);
    guiFill(px + 1.0f, py + ph - 1.0f, pw - 1.0f, 1.0f, JAVA_COL_SLOT_HI);
    guiFill(px + pw - 1.0f, py + 1.0f, 1.0f, ph - 1.0f, JAVA_COL_SLOT_HI);

    float th = floorf((ph - 2.0f) * thumbFrac);
    if (th < 15.0f) th = 15.0f;
    if (th > ph - 2.0f) th = ph - 2.0f;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    float ty = floorf(py + 1.0f + frac * (ph - 2.0f - th));
    unsigned int body = enabled ? JAVA_COL_PANEL_BG : JAVA_RGB(115, 115, 115);
    guiFill(px + 1.0f, ty, pw - 2.0f, th, body);
    if (enabled) {
        guiFill(px + 1.0f, ty, pw - 3.0f, 1.0f, JAVA_COL_PANEL_HI);
        guiFill(px + 1.0f, ty, 1.0f, th - 1.0f, JAVA_COL_PANEL_HI);
        guiFill(px + 1.0f, ty + th - 1.0f, pw - 2.0f, 1.0f, JAVA_COL_PANEL_SH);
        guiFill(px + pw - 2.0f, ty + 1.0f, 1.0f, th - 1.0f, JAVA_COL_PANEL_SH);
    }
}

// Crisp Java 1.7.10 22x15 crafting arrow
static inline void javaDrawCraftArrow(float px, float py, float fillCols = 0.0f) {
    px = floorf(px); py = floorf(py);
    const unsigned int bg = JAVA_COL_SLOT_BG;
    const unsigned int hi = JAVA_COL_WHITE;
    // Arrow shaft (14x5 at y+5) + head (8px wide triangle)
    guiFill(px, py + 5.0f, 15.0f, 5.0f, bg);
    for (int i = 0; i < 8; i++) {
        float h = (float)(15 - i * 2);
        if (h < 1.0f) h = 1.0f;
        guiFill(px + 14.0f + (float)i, py + (float)i, 1.0f, h, bg);
    }
    if (fillCols > 0.0f) {
        int fc = (int)fillCols;
        if (fc > 22) fc = 22;
        int shaft = fc < 15 ? fc : 15;
        if (shaft > 0) guiFill(px, py + 5.0f, (float)shaft, 5.0f, hi);
        for (int i = 0; i < 8; i++) {
            if (14 + i < fc) {
                float h = (float)(15 - i * 2);
                if (h < 1.0f) h = 1.0f;
                guiFill(px + 14.0f + (float)i, py + (float)i, 1.0f, h, hi);
            }
        }
    }
}

#endif
