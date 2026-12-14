#pragma once

#include "client/gui/screens/menu.h"

void inventoryDraw(MenuState& s);
void inventoryDrawPc(MenuState& s);

// Unified Java 1.7.10 single-page survival inventory controls (4 armor + 2x2 craft + 3x9 + 1x9)
void inventorySurvivalOpen(bool focusCraft = false);
void inventorySurvivalClose(bool returnItems = true);
void inventorySurvivalMove(int mvx, int mvy);
void inventorySurvivalHandleInput(unsigned int pressed);
bool inventorySurvivalHasCarried();

enum { INV_BTN_BACK = 0, INV_BTN_CRAFT, INV_BTN_ARMOR, INV_BTN_COUNT };
bool invHeaderButton(MenuState& s, int i, float* x = 0, float* w = 0);

#include "world/item/creative_items.h"

enum { CREATIVE_COLS = 9 };

void creativeRebuild();
int  creativeCount();
const CreativeEntry* creativeEntry(int i);
bool creativeLocate(short id, short aux, int* tab, int* idx);

extern int  g_creativeTab;
