#pragma once
#include "client/gui/screens/menu.h"
#include "world/item/item_instance.h"

void hotbarDraw(MenuState& s);
void guiFill(float x, float y, float w, float h, unsigned int color);
void guiFillGradient(float x, float y, float w, float h, unsigned int topColor, unsigned int botColor);

// The one uniform GUI scale, used by every in-game HUD element.
//
// INTEGER ONLY. Font glyph strokes are 1px in an 8x8 cell, so any fractional
// scale resamples them unevenly and the text smears. All GUI scales here are
// integers: HUD 2, PC inventory 1.
//
// Java Edition 1.7.10 authors its GUI in a 320x240 logical space; on a 480x272
// window ScaledResolution yields guiScale = 1 and the GUI is drawn 1:1. The HUD
// is drawn at 2x for legibility on a PSP screen (hotbar 182x22 -> 364x44). The
// PC inventory panel stays 1:1 because 176x166 at 1x is the authentic PC layout
// and clears the button-hint row; 2x would be 332px tall and overflow the 272px
// screen entirely.
extern float g_guiScale;

// The "bar on top" layout packs the status rows above the hotbar and has always
// been drawn one step smaller than the normal HUD; that relationship is kept
// relative to g_guiScale instead of a hard-coded 1.0/2.0 pair.
#define HUD_SMALL_SCALE_FRAC (2.0f / 3.0f)

#define GUI_SCROLL_MIN_OVERFLOW 3.0f

void guiScrollbar(float x, float y, float w, float h, float contentH, float scroll,
                  unsigned int alpha = 255);
void drawBlockIcon(short id, unsigned char data, float x, float y, float sizePx, unsigned int colorTint = 0xFFFFFFFFu);
void drawStackCount(Font& font, int count, float slotX, float slotY, float size);

void drawDurabilityBar(short id, short data, float x, float y, float sizePx);

void drawGuiItem(Font& font, const ItemInstance& item, float x, float y, float sizePx,
                 unsigned int tint = 0xFFFFFFFFu, bool showCount = true);
int getGuiBlockIcon(short id, unsigned char data);
const char* getBlockName(short id, unsigned char data);
const char* getBlockDescription(short id, unsigned char data);

int  itemFlatIcon(short id, unsigned char data);
unsigned int itemFlatTint(short id, unsigned char data);
void drawFlatIcon(int icon, float x, float y, float sizePx, unsigned int tint);

void hudChatMessage(const char* msg);
void hudChatClear(void);
