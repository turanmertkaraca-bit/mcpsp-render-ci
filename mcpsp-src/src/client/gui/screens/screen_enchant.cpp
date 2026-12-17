#include "client/gui/screens/screen.h"
#include "client/gui/screens/menu.h"
#include "client/gui/java_ui.h"
#include "client/gui/hud.h"
#include "client/gamemode/gamemode.h"
#include "world/level/level.h"
#include "world/level/chunk/chunk.h"
#include "world/level/tile/tile_gui_hooks.h"
#include "world/entity/local_player.h"
#include "world/inventory/inventory.h"
#include "world/item/item_instance.h"
#include "world/item/enchant.h"
#include "platform/audio/sound.h"
#include <pspctrl.h>
#include <pspgu.h>
#include <cmath>
#include <cstdio>

extern World g_world;

bool g_enchantOpen = false;

static ItemInstance s_slotItem;
static int s_bookshelves = 0;
static unsigned int s_tableSeed = 0x5EED1710u;
struct EnchOptSlot { bool valid; int levelCost; unsigned short ench; };
static EnchOptSlot s_opts[3];
static int s_zone = 1;    // 0 = top (0 = item slot, 1..3 = tier 0..2), 1 = player inv (0..35)
static int s_topSel = 0;
static int s_invIdx = 0;

static int invSlotFromVisual(int vis) {
    if (vis < 27) return Inventory::HOTBAR + vis;
    return vis - 27;
}

static ItemInstance* playerSlotPtr(int vis) {
    if (!g_level.player || !g_level.player->inventory) return 0;
    return g_level.player->inventory->getItem(invSlotFromVisual(vis));
}

static int countBookshelves(int bx, int by, int bz) {
    int count = 0;
    for (int dz = -2; dz <= 2; dz++) {
        for (int dx = -2; dx <= 2; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int adz = dz < 0 ? -dz : dz;
            if (adx != 2 && adz != 2) continue;
            int gx = bx + (dx > 0 ? 1 : (dx < 0 ? -1 : 0));
            int gz = bz + (dz > 0 ? 1 : (dz < 0 ? -1 : 0));
            for (int dy = 0; dy <= 1; dy++) {
                if (worldBlock(&g_world, bx + dx, by + dy, bz + dz) == BLOCK_BOOKSHELF &&
                    worldBlock(&g_world, gx, by + dy, gz) == BLOCK_AIR) {
                    count++;
                    if (count >= 15) return 15;
                }
            }
        }
    }
    return count;
}

static void rollEnchantOptions() {
    for (int t = 0; t < 3; t++) {
        if (!s_slotItem.isNull() && !s_slotItem.isEnchanted()) {
            unsigned int seed = s_tableSeed ^ ((unsigned int)s_slotItem.id * 2654435761u);
            s_opts[t].valid = enchRollOption(s_slotItem.id, t, s_bookshelves, seed, &s_opts[t].levelCost, &s_opts[t].ench);
        } else {
            s_opts[t].valid = false;
            s_opts[t].ench = 0;
            s_opts[t].levelCost = 0;
        }
    }
}

static void returnSlotItemToPlayer() {
    if (s_slotItem.isNull()) return;
    if (g_level.player && g_level.player->inventory) {
        if (!g_level.player->inventory->add(s_slotItem)) {
            g_level.player->drop(&s_slotItem, false);
        }
    }
    s_slotItem = ItemInstance();
}

void enchantOpen(int bx, int by, int bz) {
    if (!g_level.player) return;
    s_bookshelves = countBookshelves(bx, by, bz);
    s_slotItem = ItemInstance();
    s_zone = 1;
    s_topSel = 0;
    s_invIdx = 27;
    s_tableSeed ^= ((unsigned int)(bx * 73856093) ^ (unsigned int)(bz * 19349663) ^ (unsigned int)(by * 83492791));
    if (s_tableSeed == 0) s_tableSeed = 0x5EED1710u;
    rollEnchantOptions();
    g_enchantOpen = true;
}

void enchantClose() {
    if (!g_enchantOpen && s_slotItem.isNull()) return;
    returnSlotItemToPlayer();
    g_enchantOpen = false;
}

void guiOpenEnchant(int bx, int by, int bz) {
    enchantOpen(bx, by, bz);
}

struct EnchantScreen : ContainerScreen {
    void renderContent(MenuState& s);
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held);
};

static void tryApplyEnchant(int tier) {
    if (tier < 0 || tier > 2) return;
    if (s_slotItem.isNull() || s_slotItem.isEnchanted()) return;
    if (!s_opts[tier].valid) return;
    Player* p = g_level.player;
    if (!p) return;
    const bool creative = (g_gameMode && g_gameMode->isCreative());
    if (!creative && p->xpLevel < s_opts[tier].levelCost) return;

    if (!creative) {
        p->xpLevel -= s_opts[tier].levelCost;
        if (p->xpLevel < 0) p->xpLevel = 0;
    }
    s_slotItem.ench = s_opts[tier].ench;
    s_tableSeed = s_tableSeed * 1664525u + 1013904223u;
    rollEnchantOptions();
    soundPlay("random.levelup", 0.75f, 1.0f);
    s_zone = 0;
    s_topSel = 0;
}

void EnchantScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int) {
    (void)s;
    if (!g_level.player || !g_level.player->inventory) {
        enchantClose();
        return;
    }

    if ((pressed & PSP_CTRL_CIRCLE) || (pressed & PSP_CTRL_START)) {
        enchantClose();
        return;
    }

    if (s_zone == 0) {
        if (pressed & PSP_CTRL_LEFT) {
            if (s_topSel > 0) s_topSel = 0;
        } else if (pressed & PSP_CTRL_RIGHT) {
            if (s_topSel == 0) s_topSel = 1;
        } else if (pressed & PSP_CTRL_UP) {
            if (s_topSel > 1) s_topSel--;
        } else if (pressed & PSP_CTRL_DOWN) {
            if (s_topSel == 0) {
                s_zone = 1;
                s_invIdx = 1;
            } else if (s_topSel < 3) {
                s_topSel++;
            } else {
                s_zone = 1;
                s_invIdx = 5;
            }
        }
    } else {
        int r = s_invIdx / 9;
        int c = s_invIdx % 9;
        if (pressed & PSP_CTRL_LEFT)       c = (c + 8) % 9;
        else if (pressed & PSP_CTRL_RIGHT) c = (c + 1) % 9;
        else if (pressed & PSP_CTRL_UP) {
            if (r == 0) {
                s_zone = 0;
                s_topSel = (c <= 2) ? 0 : 3;
            } else {
                r--;
            }
        } else if (pressed & PSP_CTRL_DOWN) {
            if (r < 3) r++;
        }
        if (s_zone == 1) s_invIdx = r * 9 + c;
    }

    if (pressed & PSP_CTRL_TRIANGLE) {
        if (s_zone == 0 && s_topSel == 0 && !s_slotItem.isNull()) {
            returnSlotItemToPlayer();
            rollEnchantOptions();
            soundPlay("random.click", 0.5f, 1.0f);
        } else if (s_zone == 1) {
            ItemInstance* pit = playerSlotPtr(s_invIdx);
            if (pit && !pit->isNull() && enchCategoryForItem(pit->id) != ECAT_NONE) {
                if (s_slotItem.isNull()) {
                    s_slotItem = *pit;
                    *pit = ItemInstance();
                    rollEnchantOptions();
                    s_zone = 0;
                    s_topSel = 1;
                    soundPlay("random.click", 0.5f, 1.0f);
                } else {
                    ItemInstance tmp = s_slotItem;
                    s_slotItem = *pit;
                    *pit = tmp;
                    rollEnchantOptions();
                    soundPlay("random.click", 0.5f, 1.0f);
                }
            }
        }
        return;
    }

    if ((pressed & PSP_CTRL_CROSS)) {
        if (s_zone == 0) {
            if (s_topSel == 0) {
                if (!s_slotItem.isNull()) {
                    returnSlotItemToPlayer();
                    rollEnchantOptions();
                    soundPlay("random.click", 0.5f, 1.0f);
                }
            } else {
                tryApplyEnchant(s_topSel - 1);
            }
        } else {
            ItemInstance* pit = playerSlotPtr(s_invIdx);
            if (!pit) return;
            if (pit->isNull()) {
                if (!s_slotItem.isNull()) {
                    *pit = s_slotItem;
                    s_slotItem = ItemInstance();
                    rollEnchantOptions();
                    soundPlay("random.click", 0.5f, 1.0f);
                }
            } else if (enchCategoryForItem(pit->id) != ECAT_NONE) {
                ItemInstance tmp = s_slotItem;
                s_slotItem = *pit;
                *pit = tmp;
                rollEnchantOptions();
                if (!s_slotItem.isEnchanted()) {
                    s_zone = 0;
                    s_topSel = 1;
                }
                soundPlay("random.click", 0.5f, 1.0f);
            }
        }
    }
}

void EnchantScreen::renderContent(MenuState& s) {
    if (!g_level.player) return;
    Font& font = s.font;
    sceGuDisable(GU_DEPTH_TEST);

    const unsigned int WHITE = 0xFFFFFFFFu;
    const float pw = 176.0f, ph = 166.0f;
    const float px = floorf((480.0f - pw) * 0.5f);
    const float py = floorf((UI_HINTS_Y - ph) * 0.5f);
    const float PITCH = 18.0f;
    const float SLOT = 16.0f;

    javaDrawPanel(px, py, pw, ph);

    if (s.haveFont) {
        fontDrawText(&font, px + 8.0f, py + 6.0f, "Enchant", JAVA_COL_DARK_TEXT, 1.0f);
        char info[40];
        std::snprintf(info, sizeof(info), "Lv %d  Books %d", g_level.player->xpLevel, s_bookshelves);
        float iw = (float)fontTextWidth(&font, info) * 0.75f;
        fontDrawText(&font, px + pw - 8.0f - iw, py + 7.0f, info, JAVA_RGB(70, 95, 65), 0.75f);
        fontDrawText(&font, px + 8.0f, py + 72.0f, "Inventory", JAVA_COL_DARK_TEXT, 1.0f);
    }

    const float slotX = px + 15.0f, slotY = py + 47.0f;
    guiFill(px + 14.0f, py + 22.0f, 18.0f, 18.0f, JAVA_RGB(48, 28, 64));
    guiFill(px + 16.0f, py + 24.0f, 14.0f, 14.0f, JAVA_RGB(150, 32, 48));
    guiFill(px + 19.0f, py + 27.0f, 8.0f, 8.0f, JAVA_RGB(230, 215, 160));
    javaDrawSlot(slotX - 1.0f, slotY - 1.0f);
    if (!s_slotItem.isNull())
        drawGuiItem(font, s_slotItem, slotX, slotY, SLOT, WHITE, s.haveFont);

    const bool creative = (g_gameMode && g_gameMode->isCreative());
    const float optX = px + 60.0f, optW = 108.0f, optH = 19.0f;
    for (int t = 0; t < 3; t++) {
        float oy = py + 15.0f + (float)t * optH;
        const bool sel = (s_zone == 0 && s_topSel == t + 1);
        const bool valid = s_opts[t].valid && !s_slotItem.isNull() && !s_slotItem.isEnchanted();
        const bool afford = valid && (creative || g_level.player->xpLevel >= s_opts[t].levelCost);

        unsigned int bg = JAVA_RGB(95, 86, 74);
        if (valid) {
            if (afford) bg = sel ? JAVA_RGB(145, 130, 180) : JAVA_RGB(118, 106, 92);
            else        bg = sel ? JAVA_RGB(98, 76, 82)    : JAVA_RGB(78, 68, 64);
        } else if (sel) {
            bg = JAVA_RGB(108, 100, 92);
        }
        guiFill(optX, oy, optW, optH - 1.0f, bg);
        guiFill(optX, oy, optW, 1.0f, valid ? JAVA_RGB(165, 152, 136) : JAVA_COL_SLOT_DARK);
        guiFill(optX, oy + optH - 2.0f, optW, 1.0f, JAVA_COL_SLOT_DARK);
        if (sel) {
            guiFill(optX - 1.0f, oy - 1.0f, optW + 2.0f, 1.0f, JAVA_COL_WHITE);
            guiFill(optX - 1.0f, oy + optH - 1.0f, optW + 2.0f, 1.0f, JAVA_COL_WHITE);
            guiFill(optX - 1.0f, oy - 1.0f, 1.0f, optH + 1.0f, JAVA_COL_WHITE);
            guiFill(optX + optW, oy - 1.0f, 1.0f, optH + 1.0f, JAVA_COL_WHITE);
        }

        if (s.haveFont) {
            if (valid) {
                char ename[40];
                enchFormatTooltip(s_opts[t].ench, ename, (int)sizeof(ename));
                unsigned int nameCol = afford ? (sel ? JAVA_COL_BTN_HOVER : JAVA_RGB(240, 230, 195))
                                              : JAVA_RGB(145, 128, 118);
                fontDrawTextShadow(&font, optX + 4.0f, oy + 5.0f, ename, nameCol, 0.8f);

                char costBuf[12];
                std::snprintf(costBuf, sizeof(costBuf), "%d", s_opts[t].levelCost);
                float cw = (float)fontTextWidth(&font, costBuf) * 0.9f;
                unsigned int costCol = afford ? JAVA_RGB(128, 255, 32) : JAVA_RGB(175, 70, 70);
                fontDrawTextShadow(&font, optX + optW - 4.0f - cw, oy + 5.0f, costBuf, costCol, 0.9f);
            } else if (t == 1) {
                const char* msg = s_slotItem.isNull() ? "Select gear below" :
                                  (s_slotItem.isEnchanted() ? "Already enchanted" : "Cannot enchant");
                fontDrawText(&font, optX + 6.0f, oy + 5.0f, msg, JAVA_RGB(70, 62, 56), 0.8f);
            }
        }
    }

    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 9; c++)
            javaDrawSlot(px + 7.0f + (float)c * PITCH, py + 83.0f + (float)r * PITCH);
    for (int c = 0; c < 9; c++)
        javaDrawSlot(px + 7.0f + (float)c * PITCH, py + 141.0f);

    for (int i = 0; i < Inventory::SURVIVAL_SLOTS; i++) {
        ItemInstance* it = playerSlotPtr(i);
        if (!it || it->isNull()) continue;
        int r = i / 9, c = i % 9;
        float ix = px + 8.0f + (float)c * PITCH;
        float iy = (r < 3) ? (py + 84.0f + (float)r * PITCH) : (py + 142.0f);
        drawGuiItem(font, *it, ix, iy, SLOT, WHITE, s.haveFont);
    }

    const ItemInstance* hovered = 0;
    float curX = slotX, curY = slotY;
    if (s_zone == 0) {
        if (s_topSel == 0) {
            javaDrawSlotHighlight(slotX, slotY, SLOT);
            if (!s_slotItem.isNull()) hovered = &s_slotItem;
        }
    } else {
        int r = s_invIdx / 9, c = s_invIdx % 9;
        curX = px + 8.0f + (float)c * PITCH;
        curY = (r < 3) ? (py + 84.0f + (float)r * PITCH) : (py + 142.0f);
        javaDrawSlotHighlight(curX, curY, SLOT);
        ItemInstance* it = playerSlotPtr(s_invIdx);
        if (it && !it->isNull()) hovered = it;
    }

    if (hovered && s.haveFont) {
        javaDrawItemTooltip(font, curX + 18.0f, curY, hovered,
                            getBlockName(hovered->id, (unsigned char)hovered->data), 1.0f);
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static EnchantScreen s_enchantScreen;
Screen& enchantScreen() { return s_enchantScreen; }
