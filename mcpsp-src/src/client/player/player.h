
#ifndef MCPSP_CLIENT_PLAYER_H
#define MCPSP_CLIENT_PLAYER_H

#include "client/gui/screens/menu.h"
#include <pspctrl.h>

void gameUpdate(MenuState& s, unsigned int pressed, const SceCtrlData& pad);

void playerSpawnAt(float eyeY);

void playerSpawnEnsure();

/* 1.7.10 has a nine-slot hotbar. This used to be 8, which not only left the
 * ninth slot unusable but also made the survival inventory's pin list the wrong
 * length, so a pinned slot could alias a main-grid cell and render twice. */
#define HOTBAR_SLOTS 9
/* Columns in the PC survival inventory grid.  Java's GuiInventory draws 3 rows
 * x 9 columns of the 36-slot survivor grid; the cursor must stride by the same
 * 9 or it can move onto slots that are never drawn. */
#define INV_COLS     9
#define INV_GRID_ROWS 3
#include "world/item/item.h"
#include "world/inventory/inventory.h"

extern bool g_invOpen;
extern int  g_invCursor;
extern int  g_invHeaderSel;
extern float g_flashSlotStartTime;
extern int   g_flashSlotIndex;
extern int g_invFlashCursor;
extern int g_invFlashTicks;

extern bool g_paused;
extern int  g_pauseSel;
extern int  g_thirdPerson;
extern bool g_optionsOpen;
extern bool g_quitConfirm;
extern int  g_quitConfirmSel;

extern bool g_saveRequested;
extern bool g_isoMapRequested;

extern bool g_quitAfterSave;

void playerRespawn();

void releaseWorldAndPlayer();
void quitToMenuNoSave(MenuState& s);

#endif
