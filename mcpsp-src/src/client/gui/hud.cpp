#include "client/gui/hud.h"
#include "client/gui/java_ui.h"
#include "world/item/bucket_item.h"
#include "world/item/item.h"
#include "world/item/spawn_egg_item.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "client/player/player.h"
#include "world/level/chunk/chunk.h"
#include "gpu/gu.h"
#include "gpu/texture.h"
#include "gpu/sprite.h"
#include "gpu/button_icons.h"
#include "client/gui/screens/control_scheme.h"
#include <pspgu.h>
#include <pspkernel.h>
#include "platform/time.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include "gpu/item_icons.h"
#include "client/renderer/item_anim_icon.h"
#include "client/renderer/entity/player_model.h"
#include "gpu/spawn_egg_colors.h"
#include "util/diag.h"

#define CHAT_LINES  10
#define CHAT_S      1.0f
#define CHAT_STEP   9.0f
#define CHAT_SHOW_S 10.0f
static char  s_chat[CHAT_LINES][64];
static float s_chatTime[CHAT_LINES];

static const Font* s_chatFont = 0;

void hudChatClear(void) {
    for (int i = 0; i < CHAT_LINES; i++) { s_chat[i][0] = '\0'; s_chatTime[i] = 0.0f; }
}

static void chatPush(const char* line) {
    for (int i = 0; i < CHAT_LINES - 1; i++) {
        strcpy(s_chat[i], s_chat[i + 1]);
        s_chatTime[i] = s_chatTime[i + 1];
    }
    strncpy(s_chat[CHAT_LINES - 1], line, sizeof(s_chat[0]) - 1);
    s_chat[CHAT_LINES - 1][sizeof(s_chat[0]) - 1] = '\0';
    s_chatTime[CHAT_LINES - 1] = gameSeconds();
}

extern Texture g_terrain;
extern bool    g_haveTerrain;
extern Texture g_guiBlocks;
extern bool    g_haveGuiBlocks;
extern bool    g_deadScreen;

// The single GUI scale for the whole HUD.  See hud.h for the rationale.
//
// INTEGER ONLY. The bitmap font is an 8x8 cell and glyph strokes are 1px; a
// fractional scale (the 1.5x that shipped briefly) resamples those strokes to
// uneven 1/2px runs and the text turns to mush. Every GUI scale in this game
// must therefore be an integer -- or an exact half step, which is what the
// 8x8 glyph cell tolerates because 8 * 1.5 is a whole 12 pixels. drawStackCount
// already snaps to half steps for exactly this reason.
//
// The hotbar has its own dial rather than riding on g_guiScale. At 2.0 the bar
// is 364px wide -- 76% of a 480px screen -- which crowds the world view and was
// the main complaint about the HUD. Dropping the whole HUD to 1.0 would make the
// hearts and food unreadable, so the bar is scaled independently at 1.5:
// 273x33px (57% of the width), a clearly smaller bar, while the status rows keep
// the 2.0 they need to be legible and the 24px hotbar slot still lands the stack
// count on a crisp 1.5x half step.
float g_guiScale = 1.0f;

// Scale of the hotbar widget alone. See above: must be an integer or a half
// step that keeps 8*scale whole.
float g_hotbarScale = 1.0f;

extern int g_barOnTop;

// "Bar on top" packs the status rows above the hotbar and is drawn one step
// smaller; keep that relationship, but relative to g_guiScale.
#define HUD_SMALL_S (g_guiScale * HUD_SMALL_SCALE_FRAC)
#define HUD_S       g_guiScale
#define HUD_NAME_S  g_guiScale
#define HUD_N   HOTBAR_SLOTS

void hudChatMessage(const char* msg) {
    if (!msg || !*msg) return;

    const float MAX_W = (480.0f - 4.0f - 4.0f * CHAT_S) / CHAT_S;
    const Font* font  = s_chatFont;

    const int LCE_MAX_CHARS = 55;
    int maxC = LCE_MAX_CHARS;
    if (!font) {

        int byWidth = (int)(MAX_W / 6.0f);
        if (byWidth < maxC) maxC = byWidth;
    }
    if (maxC > (int)sizeof(s_chat[0]) - 1) maxC = (int)sizeof(s_chat[0]) - 1;
    const int MAX_C = maxC;

    char line[sizeof(s_chat[0])];
    int  n = 0;
    int  lastSpace = -1;

    for (const char* p = msg; ; p++) {
        if (*p && *p != '\n') {
            if (*p == ' ') lastSpace = n;
            if (n < MAX_C) line[n++] = *p;
            line[n] = '\0';

            if (!font || fontTextWidth(font, line) <= MAX_W) {
                if (n < MAX_C) continue;
            }

            int cut = (lastSpace > 0) ? lastSpace : n - 1;
            char keep[sizeof(s_chat[0])];
            int  k = 0;
            for (int i = (lastSpace > 0) ? cut + 1 : cut; i < n; i++) keep[k++] = line[i];
            keep[k] = '\0';
            line[cut] = '\0';
            chatPush(line);
            strcpy(line, keep);
            n = k; lastSpace = -1;
            continue;
        }
        if (n > 0) chatPush(line);
        if (!*p) break;
        n = 0; line[0] = '\0'; lastSpace = -1;
    }
}

// The bar's own scale, and the "bar on top" packed layout one step smaller
// still. Kept separate from g_guiScale so the status icons stay legible at 2.0
// while the bar itself is drawn smaller.
static inline float hbS(void) { return g_hotbarScale; }
#define HB_S       (hbS())

// Bottom margin below the hotbar.  The button hints sit below it and are drawn
// at UI_HINT_S (unscaled), so this clearance stays in real pixels: at 1.5x the
// bar is 33px tall and ends at y=248, leaving the hint row (255..270) clear.
#define HB_BOTTOM  24.0f
#define HUD_HOTBAR_TOP (272.0f - 22.0f * HB_S - HB_BOTTOM)

// Java's hotbar widget is 182x22 (180 body + 2px right cap) and the whole block
// is what Java centres.  Centring body+cap (rather than the body alone) makes
// the bar exactly symmetric on 480.  The origin is deliberately NOT floored: at
// 1.5x it is 103.5, which puts every slot interior -- barX + (3 + 20 i) * S --
// exactly on an integer pixel (108, 138, ...), so item icons stay pixel-crisp.
#define HOTBAR_ART_W  (20.0f * HUD_N)
#define HOTBAR_CAP_W  2.0f
#define HOTBAR_W      ((HOTBAR_ART_W + HOTBAR_CAP_W) * HB_S)
#define HOTBAR_X      ((480.0f - HOTBAR_W) * 0.5f)

#define HUD_HINT_S  UI_HINT_S

#define HUD_ST_S     g_hotbarScale
#define HUD_ST_BAR_S g_hotbarScale
#define HUD_HINTS_Y UI_HINTS_Y

int g_barOnTop = 1;
static const unsigned int HUD_WHITE = 0xFFFFFFFFu;

float g_hudOpacity = 0.8f;
static float s_lastSlotChange = -1.0e9f;

static unsigned char hudAlphaFor(float base) {
    float o = hudOpacityCurve(base, gameSeconds() - s_lastSlotChange);
    return (unsigned char)(o * 255.0f + 0.5f);
}
static unsigned char hudAlpha255(void) { return hudAlphaFor(g_hudOpacity); }

static const float HINT_MENU_FLOOR = 0.15f;

struct HudAlpha {
    HudAlpha(unsigned char a) { g_uiAlpha = a; }
    ~HudAlpha() { g_uiAlpha = 255; }
};

static int   s_lastSelSlot = -1;
static short s_lastId      = 255;
static unsigned char s_lastData = 255;
static float s_nameDisplayStartTime = -1.0f;

static short guiBlockIcon(short id) {
    switch (id) {
        case BLOCK_SPONGE: return 85;
        case BLOCK_HAY_BLOCK: return 86;
        case BLOCK_STONE: return 7;
        case BLOCK_GRASS: return 9;
        case BLOCK_DIRT: return 8;
        case BLOCK_COBBLESTONE: return 0;
        case BLOCK_SAND: return 14;
        case BLOCK_GRAVEL: return 15;
        case BLOCK_CLAY: return 10;
        case BLOCK_ORE_GOLD: return 40;
        case BLOCK_ORE_IRON: return 39;
        case BLOCK_ORE_COAL: return 38;
        case BLOCK_ORE_LAPIS: return 42;
        case BLOCK_LAPIS_BLOCK: return 47;
        case BLOCK_COAL_BLOCK: return 83;
        case BLOCK_ORE_REDSTONE: case BLOCK_ORE_REDSTONE_LIT: return 43;
        case BLOCK_ORE_DIAMOND: return 41;
        case BLOCK_DIAMOND_BLOCK: return 46;
        case BLOCK_GOLD_BLOCK: return 44;
        case BLOCK_IRON_BLOCK: return 45;
        case BLOCK_BRICKS: return 6;
        case BLOCK_MOSSY_COBBLE: return 4;
        case BLOCK_OBSIDIAN: return 48;
        case BLOCK_GLOWING_OBSIDIAN: return 49;
        case BLOCK_ICE: return 50;
        case BLOCK_SNOW_BLOCK: return 51;
        case BLOCK_TOPSNOW: return 52;
        case BLOCK_NETHERRACK: return 20;

        case BLOCK_BEDROCK: return 71;
        case BLOCK_GLOWSTONE: return 54;
        case BLOCK_NETHER_BRICK: return 19;
        case BLOCK_TNT: return 65;
        case BLOCK_BOOKSHELF: return 60;
        case BLOCK_GLASS: return 53;
        case BLOCK_MELON: return 67;

        case BLOCK_PUMPKIN: return 87;
        case BLOCK_PUMPKIN_LIT: return 88;
        case BLOCK_STONECUTTER: return 62;
        case BLOCK_CRAFTING_TABLE: return 61;
        case BLOCK_ENCHANTING_TABLE: return 49;
        case BLOCK_FURNACE: case BLOCK_FURNACE_LIT: return 64;
        case BLOCK_CHEST: return 63;
        case BLOCK_NETHER_REACTOR: return 55;
        case BLOCK_CACTUS: return 66;
        case BLOCK_REEDS: return 128 + II_TILE_REEDS;
        case BLOCK_FLOWER: return 128 + II_TILE_FLOWER;
        case BLOCK_ROSE: return 128 + II_TILE_ROSE;
        case BLOCK_MUSHROOM_BROWN: return 128 + II_TILE_MUSHROOM_BROWN;
        case BLOCK_MUSHROOM_RED: return 128 + II_TILE_MUSHROOM_RED;
        case BLOCK_FARMLAND: return 8;

        case BLOCK_STAIRS_COBBLESTONE: return 21;
        case BLOCK_STAIRS_PLANKS: return 22;
        case BLOCK_STAIRS_BRICK: return 23;
        case BLOCK_STAIRS_SANDSTONE: return 24;
        case BLOCK_STAIRS_STONE_BRICK: return 25;
        case BLOCK_STAIRS_NETHER_BRICK: return 26;
        case BLOCK_STAIRS_QUARTZ: return 27;
        case BLOCK_STAIRS_SPRUCE: return 75;
        case BLOCK_STAIRS_BIRCH:  return 76;
        case BLOCK_STAIRS_JUNGLE: return 77;

        case BLOCK_GLASS_PANE: return 128 + II_TILE_GLASS_PANE;
        case BLOCK_IRON_BARS:  return 128 + II_TILE_IRON_BARS;

        case BLOCK_RAIL:        return 128 + II_TILE_RAIL;
        case BLOCK_GOLDEN_RAIL: return 128 + II_TILE_GOLDEN_RAIL;
        case BLOCK_FENCE: return 58;
        case BLOCK_DOOR_WOOD: return 128 + II_TILE_DOOR_WOOD;
        case BLOCK_TRAPDOOR: return 57;
        case BLOCK_FENCE_GATE: return 59;
        case BLOCK_BED: return 128 + II_TILE_BED;
        case BLOCK_WOOD_SLAB_DOUBLE: return 30;
        default: return -1;
    }
}

static inline int logGuiIcon(unsigned char data) {
    switch (data & LOG_TYPE_MASK) {
        case LOG_SPRUCE: return 17;
        case LOG_BIRCH:  return 18;
        case LOG_JUNGLE: return 81;
        default:         return 16;
    }
}

static inline int wallGuiIcon(unsigned char data) {
    return data == WALL_MOSSY ? 90 : 89;
}

static inline int plankGuiIcon(unsigned char data) {
    switch (data & PLANK_TYPE_MASK) {
        case PLANK_SPRUCE: return 72;
        case PLANK_BIRCH:  return 73;
        case PLANK_JUNGLE: return 74;
        default:           return 5;
    }
}
static inline int sandstoneGuiIcon(unsigned char data) {
    switch (data) {
        case SS_CHISELED: return 12;
        case SS_SMOOTH:   return 13;
        default:          return 11;
    }
}
static inline int quartzGuiIcon(unsigned char data) {
    switch (data) {
        case QZ_CHISELED: return 37;
        case QZ_PILLAR:   return 36;
        default:          return 35;
    }
}
static inline int stoneBrickGuiIcon(unsigned char data) {
    switch (data) {
        case SB_MOSSY:   return 2;
        case SB_CRACKED: return 3;
        default:         return 1;
    }
}
static inline int slabGuiIcon(short id, unsigned char data) {

    if (id == BLOCK_WOOD_SLAB || id == BLOCK_WOOD_SLAB_DOUBLE)
        switch (data & PLANK_TYPE_MASK) {
            case PLANK_SPRUCE: return 78;
            case PLANK_BIRCH:  return 79;
            case PLANK_JUNGLE: return 80;
            default:           return 30;
        }
    switch (data & DSLAB_MAT_MASK) {
        case DSLAB_SAND:        return 32;
        case DSLAB_WOOD:        return 30;
        case DSLAB_COBBLE:      return 29;
        case DSLAB_BRICK:       return 31;
        case DSLAB_SMOOTHBRICK: return 33;
        case DSLAB_QUARTZ:      return 34;
        default:                return 28;
    }
}

static inline int leafGuiIcon(unsigned char data) {
    switch (data & LEAF_TYPE_MASK) {
        case LEAF_SPRUCE: return 69;
        case LEAF_BIRCH:  return 70;
        case LEAF_JUNGLE: return 82;
        default:          return 68;
    }
}

static inline int saplingGuiIcon(unsigned char data) {
    switch (data & LEAF_TYPE_MASK) {
        case LEAF_SPRUCE: return 128 + II_TILE_SAPLING_SPRUCE;
        case LEAF_BIRCH:  return 128 + II_TILE_SAPLING_BIRCH;
        case LEAF_JUNGLE: return 128 + II_TILE_SAPLING_JUNGLE;
        default:          return 128 + II_TILE_SAPLING_OAK;
    }
}

static inline int tallGrassGuiIcon(unsigned char data) {
    switch (data) {
        case TG_DEAD_SHRUB: return 128 + II_TILE_DEAD_SHRUB;
        case TG_TALL_GRASS: return 128 + II_TILE_TALL_GRASS;
        default:            return 128 + II_TILE_FERN;
    }
}

static const unsigned int kWoolTint[16] = {
    0xFFFFFFFFu,
    0xFF4890FCu,
    0xFFD95DCFu,
    0xFFE79F7Bu,
    0xFF2DBFCCu,
    0xFF41C84Cu,
    0xFFB098EFu,
    0xFF4A4A4Au,
    0xFFB9B9B2u,
    0xFF9E7F36u,
    0xFFD14792u,
    0xFFA34135u,
    0xFF243A5Bu,
    0xFF20513Du,
    0xFF383CADu,
    0xFF1A1A1Eu,
};
#define WOOL_GUI_ICON 56

#define CARPET_GUI_ICON 84

int getGuiBlockIcon(short id, unsigned char data) {
    if (id >= 256) return -2;
    return isLeaf(id) ? leafGuiIcon(data)
         : (id == BLOCK_SAPLING) ? saplingGuiIcon(data)
         : (id == BLOCK_TALLGRASS) ? tallGrassGuiIcon(data)
         : isWool(id) ? WOOL_GUI_ICON
         : isCarpet(id) ? CARPET_GUI_ICON
         : isLog(id) ? logGuiIcon(data)
         : (id == BLOCK_PLANKS) ? plankGuiIcon(data)
         : (id == BLOCK_SANDSTONE) ? sandstoneGuiIcon(data)
         : (id == BLOCK_QUARTZ_BLOCK) ? quartzGuiIcon(data)
         : (id == BLOCK_STONE_BRICKS) ? stoneBrickGuiIcon(data)
         : isWall(id) ? wallGuiIcon(data)
         : isSlab(id) ? slabGuiIcon(id, data)
         : guiBlockIcon(id);
}

// Reporting is edge-triggered on a 32-byte bitset keyed by item id. diagEvent()
// appends a row to diag.txt, so calling it per frame would be a file write per
// frame; this way a hole costs one test per icon and at most one diag row per
// distinct item id, and only when the telemetry file is armed
// (data/autotest.txt next to the EBOOT -- a normal player session has none, and
// a delivery build drops diagEvent() to an empty inline entirely).
static unsigned char s_iconMissSeen[32];

static void diagItemIconMiss(short id, unsigned char data, int icon) {
    // Checked before the bitset is touched: if the telemetry file is not armed
    // yet, a bit set now would be spent without ever producing a row, and the
    // hole would then never be reported for the rest of the session.
    if (!diagActive()) return;

    const int k = id - 256;
    if (k < 0 || k >= 256) return;
    unsigned char* slot = &s_iconMissSeen[k >> 3];
    const unsigned char bit = (unsigned char)(1u << (k & 7));
    if (*slot & bit) return;
    *slot |= bit;

    // `id` names the offender in item.h, `d` is its metadata and `c` the table
    // value. Encoded with underscores rather than `k=v` pairs on purpose:
    // tools/report.py parses every `k=v` on a diag row, so `data=` here would
    // overwrite the row's real `data=` (world store bytes).
    char name[48];
    snprintf(name, sizeof(name), "icon_miss_id%d_d%d_c%d", (int)id, (int)data, icon);
    diagEvent(name);
}

// Which items land on a -1 here, and whether that is a hole:
//
//   ITEM_COAL, ITEM_BONEMEAL, ITEM_BUCKET, ITEM_SPAWN_EGG -- intercepted above
//     by their own data-driven tables, so their -1 entry is never reached.
//   ITEM_CLOCK, ITEM_COMPASS -- normally drawn from their own animated atlases
//     (data/images/item/watch-atlas.png, compass.png) via itemAnimIcon(), which
//     every caller tries first. Reaching here means that atlas failed to load,
//     and before this change the item then drew as an empty cell.
//   ITEM_DOOR_IRON_ITEM, ITEM_SLIMEBALL -- no static art exists anywhere under
//     data/images, so these two are holes on every frame, not just on failure.
//
// The return value is therefore never -1 for an item: a hole yields II_MISSING.
// Returning -1 and leaving each caller to cope was the bug -- the callers that
// did not cope (drawFlatIcon returning early, itemBuildFlatMesh and
// itemFlatIconUV bailing) drew nothing, so a real stack looked like a free slot.
int itemFlatIcon(short id, unsigned char data) {
    if (id < 256 || id >= 512) return -1;
    if (id == ITEM_COAL)      return kItemIconCoal[data & 0xF];
    if (id == ITEM_BONEMEAL)  return kItemIconDye[data & 0xF];

    if (id == ITEM_BUCKET)
        return isWaterId((unsigned char)data) ? II_BUCKET_WATER
             : isLavaId((unsigned char)data)  ? II_BUCKET_LAVA
             : (data == BUCKET_MILK)          ? II_BUCKET_MILK
                                              : II_BUCKET_EMPTY;
    if (id == ITEM_SPAWN_EGG) return II_SPAWN_EGG_BASE;

    const int icon = kItemIcon[id - 256];
    if (icon >= 0 && icon < II_FLAT_CELLS) return icon;
    diagItemIconMiss(id, data, icon);
    return II_MISSING;
}

// A -1 icon index is a defect, not a blank slot. drawFlatIcon() used to return
// early on one, which is how iron door and slimeball ended up as empty cells.
//
// What replaces it is II_MISSING, the spawn-egg base sprite, tinted magenta. The
// base egg is the only plain solid silhouette in the sheet, so it recolours
// cleanly; magenta is chosen because modulate blending can only ever darken the
// source art, so a saturated magenta result cannot collide with any real sprite
// (the sheet contains no magenta pixels at all). It also stays legible against
// both backgrounds a slot appears on: the dark hotbar strip (rgb ~72) and the
// light container panel (#C6C6C6) -- magenta sits ~82 and ~96 colour-units from
// those, where a light or mid-grey placeholder would have been near-invisible on
// one of them. Drawing a plausible-but-wrong shape instead was rejected: no such
// art exists, and an invisible defect is the thing being removed here.
unsigned int itemFlatTint(short id, unsigned char data) {
    (void)data;
    switch (id) {
        case ITEM_GOLDEN_APPLE: return 0xFF2AD8FFu;
        case ITEM_COOKIE:       return 0xFF4499CCu;
        case ITEM_ROTTEN_FLESH: return 0xFF50AA68u;
        case ITEM_GOLD_NUGGET:  return 0xFF55EEFFu;
        case ITEM_SPIDER_EYE:   return 0xFF7722CCu;
        case ITEM_EMERALD:      return 0xFF38FF38u;
        default: return 0xFFFFFFFFu;
    }
}

void drawFlatIcon(int icon, float x, float y, float sizePx, unsigned int tint) {
    if (!g_haveGuiBlocks) return;
    if (icon < 0 || icon >= II_FLAT_CELLS) {
        icon = II_MISSING;
        tint = eggMul(II_MISSING_TINT, tint);
    }
    textureBind(&g_guiBlocks);
    spriteDraw(&g_guiBlocks, x, y, sizePx, sizePx,
               (icon & 31) * 16.0f, (27 + (icon >> 5)) * 16.0f, 16.0f, 16.0f, tint);
}

void drawBlockIcon(short id, unsigned char data, float x, float y, float sizePx, unsigned int colorTint) {
    if (id >= 256) {
        if (id == ITEM_SPAWN_EGG) {

            unsigned int base, spot;
            spawnEggColors(data, &base, &spot);
            drawFlatIcon(II_SPAWN_EGG_BASE,    x, y, sizePx, eggMul(base, colorTint));
            drawFlatIcon(II_SPAWN_EGG_OVERLAY, x, y, sizePx, eggMul(spot, colorTint));
            return;
        }

        {
            int sx, sy;
            const Texture* anim = itemAnimIcon(id, itemAnimFrame(id, g_level.player), &sx, &sy);
            if (anim) {
                textureBind(anim);
                spriteDraw(anim, x, y, sizePx, sizePx, (float)sx, (float)sy, 16.0f, 16.0f, colorTint);
                return;
            }
        }
        // itemFlatIcon() never returns a blank cell for an in-range item, so
        // there is nothing left to test here.
        drawFlatIcon(itemFlatIcon(id, data), x, y, sizePx, eggMul(itemFlatTint(id, data), colorTint));
        return;
    }
    int i = getGuiBlockIcon(id, data);
    if (i >= 0 && g_haveGuiBlocks) {

        float sx, sy, ss;
        if (i < 128) { ss = 32.0f; sx = (i % 10) * 32.0f;         sy = (i / 10) * 32.0f; }
        else { i -= 128; ss = 16.0f; sx = (i & 31) * 16.0f; sy = (27 + (i >> 5)) * 16.0f; }

        if (isWool(id) || isCarpet(id)) colorTint = eggMul(kWoolTint[data & 0xF], colorTint);
        textureBind(&g_guiBlocks);
        spriteDraw(&g_guiBlocks, x, y, sizePx, sizePx, sx, sy, ss, ss, colorTint);
    } else if (g_haveTerrain) {
        int col, row; unsigned int tint;
        tileForBlock(id, data, F_TOP, &col, &row, &tint);

        if (colorTint != HUD_WHITE) {
            int b1 = (tint >> 16) & 0xFF, g1 = (tint >> 8) & 0xFF, r1 = tint & 0xFF, a1 = (tint >> 24) & 0xFF;
            int b2 = (colorTint >> 16) & 0xFF, g2 = (colorTint >> 8) & 0xFF, r2 = colorTint & 0xFF, a2 = (colorTint >> 24) & 0xFF;
            tint = ((a1 * a2 / 255) << 24) | ((b1 * b2 / 255) << 16) | ((g1 * g2 / 255) << 8) | (r1 * r2 / 255);
        }

        textureBind(&g_terrain);
        spriteDraw(&g_terrain, x, y, sizePx, sizePx, col * 16.0f, row * 16.0f, 16.0f, 16.0f, tint);
    }
}

const char* getBlockName(short id, unsigned char data) {

    if (id >= 256) {
        switch (id) {
            case ITEM_HOE_IRON: return "Iron Hoe";
            case ITEM_SEEDS_WHEAT: return "Wheat Seeds";
            case ITEM_SEEDS_MELON: return "Melon Seeds";
            case ITEM_PAINTING: return "Painting";
            case ITEM_SIGN: return "Sign";
            case ITEM_BOW: return "Bow";

            case ITEM_SWORD_WOOD: return "Wooden Sword";
            case ITEM_SWORD_STONE: return "Stone Sword";
            case ITEM_SWORD_IRON: return "Iron Sword";
            case ITEM_SWORD_DIAMOND: return "Diamond Sword";
            case ITEM_SWORD_GOLD: return "Golden Sword";
            case ITEM_SHOVEL_WOOD: return "Wooden Shovel";
            case ITEM_SHOVEL_STONE: return "Stone Shovel";
            case ITEM_SHOVEL_IRON: return "Iron Shovel";
            case ITEM_SHOVEL_DIAMOND: return "Diamond Shovel";
            case ITEM_SHOVEL_GOLD: return "Golden Shovel";
            case ITEM_PICKAXE_WOOD: return "Wooden Pickaxe";
            case ITEM_PICKAXE_STONE: return "Stone Pickaxe";
            case ITEM_PICKAXE_IRON: return "Iron Pickaxe";
            case ITEM_PICKAXE_DIAMOND: return "Diamond Pickaxe";
            case ITEM_PICKAXE_GOLD: return "Golden Pickaxe";
            case ITEM_HATCHET_WOOD: return "Wooden Axe";
            case ITEM_HATCHET_STONE: return "Stone Axe";
            case ITEM_HATCHET_IRON: return "Iron Axe";
            case ITEM_HATCHET_DIAMOND: return "Diamond Axe";
            case ITEM_HATCHET_GOLD: return "Golden Axe";
            case ITEM_HOE_WOOD: return "Wooden Hoe";
            case ITEM_HOE_STONE: return "Stone Hoe";

            case ITEM_HOE_DIAMOND: return "Diamond Hoe";
            case ITEM_HOE_GOLD: return "Golden Hoe";
            case ITEM_FLINT_AND_STEEL: return "Flint and Steel";
            case ITEM_SHEARS: return "Shears";
            case ITEM_COMPASS: return "Compass";
            case ITEM_CLOCK: return "Clock";
            case ITEM_CAMERA: return "Camera";

            case ITEM_HELMET_CLOTH: return "Leather Cap";
            case ITEM_CHESTPLATE_CLOTH: return "Leather Tunic";
            case ITEM_LEGGINGS_CLOTH: return "Leather Pants";
            case ITEM_BOOTS_CLOTH: return "Leather Boots";
            case ITEM_HELMET_CHAIN: return "Chain Helmet";
            case ITEM_CHESTPLATE_CHAIN: return "Chain Chestplate";
            case ITEM_LEGGINGS_CHAIN: return "Chain Leggings";
            case ITEM_BOOTS_CHAIN: return "Chain Boots";
            case ITEM_HELMET_IRON: return "Iron Helmet";
            case ITEM_CHESTPLATE_IRON: return "Iron Chestplate";
            case ITEM_LEGGINGS_IRON: return "Iron Leggings";
            case ITEM_BOOTS_IRON: return "Iron Boots";
            case ITEM_HELMET_DIAMOND: return "Diamond Helmet";
            case ITEM_CHESTPLATE_DIAMOND: return "Diamond Chestplate";
            case ITEM_LEGGINGS_DIAMOND: return "Diamond Leggings";
            case ITEM_BOOTS_DIAMOND: return "Diamond Boots";
            case ITEM_HELMET_GOLD: return "Golden Helmet";
            case ITEM_CHESTPLATE_GOLD: return "Golden Chestplate";
            case ITEM_LEGGINGS_GOLD: return "Golden Leggings";
            case ITEM_BOOTS_GOLD: return "Golden Boots";

            case ITEM_APPLE: return "Apple";
            case ITEM_GOLDEN_APPLE: return "Golden Apple";
            case ITEM_BREAD: return "Bread";
            case ITEM_COOKIE: return "Cookie";
            case ITEM_MUSHROOM_STEW: return "Mushroom Stew";
            case ITEM_PORKCHOP_RAW: return "Raw Porkchop";
            case ITEM_PORKCHOP_COOKED: return "Cooked Porkchop";
            case ITEM_MELON: return "Melon";
            case ITEM_BEEF_RAW: return "Raw Beef";
            case ITEM_BEEF_COOKED: return "Steak";
            case ITEM_CHICKEN_RAW: return "Raw Chicken";
            case ITEM_CHICKEN_COOKED: return "Cooked Chicken";
            case ITEM_ROTTEN_FLESH: return "Rotten Flesh";
            case ITEM_SPIDER_EYE: return "Spider Eye";
            case ITEM_CARROT: return "Carrot";
            case ITEM_POTATO: return "Potato";
            case ITEM_POTATO_BAKED: return "Baked Potato";
            case ITEM_PUMPKIN_PIE: return "Pumpkin Pie";
            case ITEM_BEETROOT: return "Beetroot";
            case ITEM_BEETROOT_SOUP: return "Beetroot Soup";
            case ITEM_SEEDS_PUMPKIN: return "Pumpkin Seeds";
            case ITEM_SEEDS_BEETROOT: return "Beetroot Seeds";

            case ITEM_COAL: return data == 1 ? "Charcoal" : "Coal";
            case ITEM_DIAMOND: return "Diamond";
            case ITEM_IRON_INGOT: return "Iron Ingot";
            case ITEM_GOLD_INGOT: return "Gold Ingot";
            case ITEM_GOLD_NUGGET: return "Gold Nugget";
            case ITEM_EMERALD: return "Emerald";
            case ITEM_STICK: return "Stick";
            case ITEM_BOWL: return "Bowl";
            case ITEM_STRING: return "String";
            case ITEM_FEATHER: return "Feather";
            case ITEM_GUNPOWDER: return "Gunpowder";
            case ITEM_WHEAT: return "Wheat";
            case ITEM_FLINT: return "Flint";
            case ITEM_LEATHER: return "Leather";
            case ITEM_BRICK: return "Brick";
            case ITEM_CLAY: return "Clay";
            case ITEM_PAPER: return "Paper";
            case ITEM_BOOK: return "Book";
            case ITEM_SLIMEBALL: return "Slimeball";
            case ITEM_GLOWSTONE_DUST: return "Glowstone Dust";
            case ITEM_REDSTONE: return "Redstone";
            case ITEM_MINECART: return "Minecart";
            case ITEM_BONE: return "Bone";
            case ITEM_SUGAR: return "Sugar";
            case ITEM_BUCKET:

                return isWaterId((unsigned char)data) ? "Water Bucket"
                     : isLavaId((unsigned char)data)  ? "Lava Bucket"
                     : (data == BUCKET_MILK)          ? "Milk"
                                                      : "Bucket";
            case ITEM_CAKE: return "Cake";
            case ITEM_NETHER_BRICK: return "Nether Brick";
            case ITEM_NETHER_QUARTZ: return "Nether Quartz";
            case ITEM_ARROW: return "Arrow";
            case ITEM_EGG: return "Egg";
            case ITEM_SNOWBALL: return "Snowball";

            case ITEM_BONEMEAL: {
                static const char* dye[16] = {
                    "Ink Sac", "Rose Red", "Cactus Green", "Cocoa Beans", "Lapis Lazuli",
                    "Purple Dye", "Cyan Dye", "Light Gray Dye", "Gray Dye", "Pink Dye",
                    "Lime Dye", "Dandelion Yellow", "Light Blue Dye", "Magenta Dye",
                    "Orange Dye", "Bone Meal"
                };
                return dye[data & 0xF];
            }

            case ITEM_SPAWN_EGG:
                switch (data) {
                    case 12: return "Spawn Pig";
                    case 11: return "Spawn Cow";
                    case 10: return "Spawn Chicken";
                    case 13: return "Spawn Sheep";
                    case 32: return "Spawn Zombie";
                    case 33: return "Spawn Creeper";
                    case 34: return "Spawn Skeleton";
                    case 35: return "Spawn Spider";
                    case 36: return "Spawn Zombie Pigman";
                    default: return "Spawn Egg";
                }
            case ITEM_BED_ITEM: return "Bed";
            case ITEM_REEDS: return "Sugar Cane";
            case ITEM_DOOR_WOOD_ITEM: return "Wooden Door";
            case ITEM_DOOR_IRON_ITEM: return "Iron Door";
            default: return "Item";
        }
    }
    switch ((unsigned char)id) {
        case BLOCK_COBBLESTONE: return "Cobblestone";
        case BLOCK_STONE: return "Stone";
        case BLOCK_MOSSY_COBBLE: return "Moss Stone";

        case BLOCK_PLANKS:
            switch (data & PLANK_TYPE_MASK) {
                case PLANK_SPRUCE: return "Spruce Planks";
                case PLANK_BIRCH:  return "Birch Planks";
                case PLANK_JUNGLE: return "Jungle Planks";
                default:           return "Oak Planks";
            }
        case BLOCK_BRICKS: return "Bricks";
        case BLOCK_STONE_BRICKS:
            switch (data) {
                case SB_MOSSY:   return "Mossy Stone Bricks";
                case SB_CRACKED: return "Cracked Stone Bricks";
                default:         return "Stone Bricks";
            }

        case BLOCK_COBBLE_WALL:
            switch (data) {
                case WALL_MOSSY: return "Mossy Cobblestone Wall";
                default:         return "Cobblestone Wall";
            }
        case BLOCK_DIRT: return "Dirt";
        case BLOCK_GRASS: return "Grass Block";
        case BLOCK_FARMLAND: return "Farmland";

        case BLOCK_LADDER: return "Ladder";
        case BLOCK_COBWEB: return "Cobweb";
        case BLOCK_TORCH: return "Torch";
        case BLOCK_BED: return "Bed";
        case BLOCK_CAKE: return "Cake";
        case BLOCK_CLAY: return "Clay";
        case BLOCK_SANDSTONE:
            switch (data) {
                case SS_CHISELED: return "Chiseled Sandstone";
                case SS_SMOOTH:   return "Smooth Sandstone";
                default:          return "Sandstone";
            }
        case BLOCK_SAND: return "Sand";
        case BLOCK_GRAVEL: return "Gravel";
        case BLOCK_LOG:
            switch (data & LOG_TYPE_MASK) {
                case LOG_SPRUCE: return "Spruce Wood";
                case LOG_BIRCH:  return "Birch Wood";
                case LOG_JUNGLE: return "Jungle Wood";
                default:         return "Wood";
            }
        case BLOCK_NETHER_BRICK: return "Nether Bricks";

        case BLOCK_RAIL: return "Rail";
        case BLOCK_GOLDEN_RAIL: return "Powered Rail";
        case BLOCK_NETHERRACK: return "Netherrack";
        case BLOCK_STAIRS_COBBLESTONE: return "Cobblestone Stairs";
        case BLOCK_STAIRS_PLANKS: return "Oak Stairs";
        case BLOCK_STAIRS_SPRUCE: return "Spruce Stairs";
        case BLOCK_STAIRS_BIRCH:  return "Birch Stairs";
        case BLOCK_STAIRS_JUNGLE: return "Jungle Stairs";
        case BLOCK_STAIRS_BRICK: return "Brick Stairs";
        case BLOCK_STAIRS_SANDSTONE: return "Sandstone Stairs";
        case BLOCK_STAIRS_STONE_BRICK: return "Stone Brick Stairs";
        case BLOCK_STAIRS_NETHER_BRICK: return "Nether Brick Stairs";
        case BLOCK_STAIRS_QUARTZ: return "Quartz Stairs";
        case BLOCK_SLAB:
            switch (data & DSLAB_MAT_MASK) {
                case DSLAB_SAND:        return "Sandstone Slab";
                case DSLAB_WOOD:        return "Fake Wood Slab";
                case DSLAB_COBBLE:      return "Cobblestone Slab";
                case DSLAB_BRICK:       return "Brick Slab";
                case DSLAB_SMOOTHBRICK: return "Stone Brick Slab";
                case DSLAB_QUARTZ:      return "Quartz Slab";
                default:                return "Stone Slab";
            }
        case BLOCK_WOOD_SLAB: case BLOCK_WOOD_SLAB_DOUBLE:
            switch (data & PLANK_TYPE_MASK) {
                case PLANK_SPRUCE: return "Spruce Wooden Slab";
                case PLANK_BIRCH:  return "Birch Wooden Slab";
                case PLANK_JUNGLE: return "Jungle Wooden Slab";
                default:           return "Oak Wooden Slab";
            }
        case BLOCK_QUARTZ_BLOCK:
            switch (data) {
                case QZ_PILLAR:   return "Pillar Quartz Block";
                case QZ_CHISELED: return "Chiseled Quartz Block";
                default:          return "Block of Quartz";
            }
        case BLOCK_ORE_COAL: return "Coal Ore";
        case BLOCK_ORE_IRON: return "Iron Ore";
        case BLOCK_ORE_GOLD: return "Gold Ore";

        case BLOCK_ORE_DIAMOND: return "Diamond Ore";
        case BLOCK_ORE_LAPIS: return "Lapis Lazuli Ore";
        case BLOCK_ORE_REDSTONE: return "Redstone Ore";
        case BLOCK_GOLD_BLOCK: return "Block of Gold";
        case BLOCK_IRON_BLOCK: return "Block of Iron";
        case BLOCK_DIAMOND_BLOCK: return "Block of Diamond";
        case BLOCK_LAPIS_BLOCK: return "Lapis Lazuli Block";
        case BLOCK_COAL_BLOCK: return "Block of Coal";
        case BLOCK_OBSIDIAN: return "Obsidian";
        case BLOCK_GLOWING_OBSIDIAN: return "Glowing Obsidian";
        case BLOCK_TALLGRASS:
            switch (data) {
                case TG_DEAD_SHRUB: return "Dead Bush";
                case TG_TALL_GRASS: return "Tall Grass";
                default:            return "Fern";
            }

        case BLOCK_ICE: return "Ice";
        case BLOCK_TOPSNOW: return "Snow";
        case BLOCK_SNOW_BLOCK: return "Snow";
        case BLOCK_GLASS: return "Glass";
        case BLOCK_GLASS_PANE: return "Glass Pane";
        case BLOCK_IRON_BARS: return "Iron Bars";
        case BLOCK_FENCE: return "Oak Fence";
        case BLOCK_DOOR_WOOD: return "Wooden Door";
        case BLOCK_DOOR_IRON: return "Iron Door";
        case BLOCK_TRAPDOOR: return "Trapdoor";
        case BLOCK_FENCE_GATE: return "Fence Gate";

        case BLOCK_GLOWSTONE: return "Glowstone";
        case BLOCK_NETHER_REACTOR: return "Nether Reactor Core";
        case BLOCK_WOOL: {
            switch (data & 0xF) {
                case 0: return "White Wool";
                case 1: return "Orange Wool";
                case 2: return "Magenta Wool";
                case 3: return "Light Blue Wool";
                case 4: return "Yellow Wool";
                case 5: return "Lime Wool";
                case 6: return "Pink Wool";
                case 7: return "Gray Wool";
                case 8: return "Light Gray Wool";
                case 9: return "Cyan Wool";
                case 10: return "Purple Wool";
                case 11: return "Blue Wool";
                case 12: return "Brown Wool";
                case 13: return "Green Wool";
                case 14: return "Red Wool";
                case 15: return "Black Wool";
                default: return "Wool";
            }
        }

        case BLOCK_CARPET: {
            static const char* const kCarpetName[16] = {
                "White Carpet",      "Orange Carpet", "Magenta Carpet", "Light Blue Carpet",
                "Yellow Carpet",     "Lime Carpet",   "Pink Carpet",    "Gray Carpet",
                "Light Gray Carpet", "Cyan Carpet",   "Purple Carpet",  "Blue Carpet",
                "Brown Carpet",      "Green Carpet",  "Red Carpet",     "Black Carpet",
            };
            return kCarpetName[data & 0xF];
        }

        case BLOCK_SPONGE: return "Sponge";
        case BLOCK_HAY_BLOCK: return "Hay Bale";
        case BLOCK_BOOKSHELF: return "Bookshelf";
        case BLOCK_CRAFTING_TABLE: return "Crafting Table";
        case BLOCK_ENCHANTING_TABLE: return "Enchanting Table";
        case BLOCK_STONECUTTER: return "Stonecutter";
        case BLOCK_CHEST: return "Chest";
        case BLOCK_FURNACE: return "Furnace";
        case BLOCK_TNT: return "TNT";
        case BLOCK_CACTUS: return "Cactus";
        case BLOCK_MELON: return "Melon";
        case BLOCK_PUMPKIN: return "Pumpkin";
        case BLOCK_PUMPKIN_LIT: return "Jack o'Lantern";

        case BLOCK_CARROTS: return "Carrots";
        case BLOCK_POTATOES: return "Potatoes";
        case BLOCK_BEETROOT: return "Beetroot";
        case BLOCK_PUMPKIN_STEM: return "Pumpkin Stem";
        case BLOCK_MELON_STEM: return "Melon Stem";
        case BLOCK_LEAVES: {
            int t = data & LEAF_TYPE_MASK;
            if (t == LEAF_SPRUCE) return "Spruce Leaves";
            if (t == LEAF_BIRCH) return "Birch Leaves";
            if (t == LEAF_JUNGLE) return "Jungle Leaves";
            return "Leaves";
        }

        case BLOCK_FLOWER: return "Dandelion";
        case BLOCK_ROSE: return "Rose";
        case BLOCK_MUSHROOM_BROWN: return "Brown Mushroom";
        case BLOCK_MUSHROOM_RED: return "Red Mushroom";
        case BLOCK_SAPLING: {
            int t = data & LEAF_TYPE_MASK;
            if (t == LEAF_SPRUCE) return "Spruce Sapling";
            if (t == LEAF_BIRCH) return "Birch Sapling";
            if (t == LEAF_JUNGLE) return "Jungle Sapling";
            return "Sapling";
        }
        case BLOCK_REEDS: return "Sugar Cane";

        default: return "Block";
    }
}

const char* getBlockDescription(short id, unsigned char data) {
    if (id >= 256) {
        switch (id) {

            case ITEM_SWORD_WOOD: case ITEM_SWORD_STONE: case ITEM_SWORD_IRON:
            case ITEM_SWORD_DIAMOND: case ITEM_SWORD_GOLD:
                return "Deals more damage than by hand.";
            case ITEM_SHOVEL_WOOD: case ITEM_SHOVEL_STONE: case ITEM_SHOVEL_IRON:
            case ITEM_SHOVEL_DIAMOND: case ITEM_SHOVEL_GOLD:
                return "Used to dig dirt, grass, sand, gravel and snow faster than by hand.";
            case ITEM_PICKAXE_WOOD: case ITEM_PICKAXE_STONE: case ITEM_PICKAXE_IRON:
            case ITEM_PICKAXE_DIAMOND: case ITEM_PICKAXE_GOLD:
                return "Required to mine stone-related blocks and ore.";
            case ITEM_HATCHET_WOOD: case ITEM_HATCHET_STONE: case ITEM_HATCHET_IRON:
            case ITEM_HATCHET_DIAMOND: case ITEM_HATCHET_GOLD:
                return "Used to chop wood-related blocks faster than by hand.";
            case ITEM_HOE_WOOD: case ITEM_HOE_STONE: case ITEM_HOE_IRON:
            case ITEM_HOE_DIAMOND: case ITEM_HOE_GOLD:
                return "Used to till dirt and grass blocks to prepare for crops.";
            case ITEM_FLINT_AND_STEEL: return "Used to detonate TNT.";
            case ITEM_SHEARS: return "Used to obtain wool from sheep and to harvest placeable Leaf blocks.";
            case ITEM_COMPASS: return "Points to your start point.";
            case ITEM_CLOCK: return "Displays positions of the Sun and Moon.";
            case ITEM_REDSTONE: return "Mined from Redstone Ore. Used to craft Compasses and Clocks.";
            case ITEM_MINECART: return "Place it on a Rail and ride it.";
            case ITEM_BOW: return "Allows for ranged attacks by using arrows.";
            case ITEM_SIGN: return "Shows text entered by you or other players.";
            case ITEM_PAINTING: return "Used as decoration.";
            case ITEM_CAMERA: return "Place it and use Paper on it to take a picture.";

            case ITEM_HELMET_CLOTH: case ITEM_HELMET_CHAIN: case ITEM_HELMET_IRON:
            case ITEM_HELMET_DIAMOND: case ITEM_HELMET_GOLD:
                return "Gives the user 1.5 Armor when worn.";
            case ITEM_CHESTPLATE_CLOTH: case ITEM_CHESTPLATE_CHAIN: case ITEM_CHESTPLATE_IRON:
            case ITEM_CHESTPLATE_DIAMOND: case ITEM_CHESTPLATE_GOLD:
                return "Gives the user 4 Armor when worn.";
            case ITEM_LEGGINGS_CLOTH: case ITEM_LEGGINGS_CHAIN: case ITEM_LEGGINGS_IRON:
            case ITEM_LEGGINGS_DIAMOND: case ITEM_LEGGINGS_GOLD:
                return "Gives the user 3 Armor when worn.";
            case ITEM_BOOTS_CLOTH: case ITEM_BOOTS_CHAIN: case ITEM_BOOTS_IRON:
            case ITEM_BOOTS_DIAMOND: case ITEM_BOOTS_GOLD:
                return "Gives the user 1.5 Armor when worn.";

            case ITEM_APPLE: return "Restores health, and can be crafted into a golden apple.";
            case ITEM_BREAD: return "Restores 2.5 Hearts.";
            case ITEM_MUSHROOM_STEW: return "Restores 5 hearts.";
            case ITEM_PORKCHOP_RAW: return "Collected by killing a pig, and can be cooked in a furnace. Restores health.";
            case ITEM_PORKCHOP_COOKED: return "Created by cooking a porkchop in a furnace. Restores health.";
            case ITEM_MELON: return "Can be cut up and eaten.";
            case ITEM_BEEF_RAW: return "Collected by killing a cow, and can be cooked in a furnace. Restores health.";
            case ITEM_BEEF_COOKED: return "Created by cooking a beef in a furnace. Restores health.";
            case ITEM_CHICKEN_RAW: return "Collected by killing a chicken, and can be cooked in a furnace. Restores health.";
            case ITEM_CHICKEN_COOKED: return "Created by cooking a chicken in a furnace. Restores health.";
            case ITEM_CARROT: return "Can be eaten, or planted on farmland to grow more.";
            case ITEM_POTATO: return "Can be planted on farmland. Bake it in a furnace before eating it.";
            case ITEM_POTATO_BAKED: return "Created by cooking a potato in a furnace. Restores 3 hearts.";
            case ITEM_PUMPKIN_PIE: return "Crafted from a pumpkin, sugar and an egg. Restores 4 hearts.";
            case ITEM_BEETROOT: return "Can be eaten, crafted into a red dye, or made into soup.";
            case ITEM_BEETROOT_SOUP: return "Restores 4 hearts. You keep the bowl when the soup has been eaten.";
            case ITEM_SEEDS_PUMPKIN: return "Can be planted on farmland to grow a pumpkin.";
            case ITEM_SEEDS_BEETROOT: return "Can be planted on farmland to grow beetroot.";

            case ITEM_COAL: return data == 1 ? "Used as a renewable fuel in a furnace, or crafted to make a torch."
                                             : "Used as a fuel in a furnace, or crafted to make a torch.";
            case ITEM_DIAMOND: return "Use these to create very strong tools, weapons or armor";
            case ITEM_IRON_INGOT: case ITEM_GOLD_INGOT:
                return "A shiny ingot which can be used to craft tools made from this material.";
            case ITEM_STICK: return "Used to craft torches, arrows, signs, ladders, fences and as handles for tools and weapons.";
            case ITEM_BOWL: return "Used to hold mushroom stew. You keep the bowl when the stew has been eaten.";
            case ITEM_STRING: return "Collected by killing a spider, and can be crafted into a bow.";
            case ITEM_FEATHER: return "Collected by killing a chicken, and can be crafted into an arrow.";
            case ITEM_GUNPOWDER: return "Collected by killing a creeper, and can be crafted into TNT.";
            case ITEM_WHEAT: return "Harvested from crops, and can be used to craft food items.";
            case ITEM_FLINT: return "Collected by digging gravel, and can be used to craft a flint and steel.";
            case ITEM_LEATHER: return "Collected by killing a cow, and can be crafted into armor.";
            case ITEM_BRICK: return "Baked from clay in a furnace.";
            case ITEM_CLAY: return "Can be baked into bricks in a furnace.";
            case ITEM_PAPER: return "Used to create books and maps.";
            case ITEM_BOOK: return "Used to create a bookshelf.";
            case ITEM_SLIMEBALL: return "Collected by killing a slime.";
            case ITEM_GLOWSTONE_DUST: return "Collected by mining Glowstone, and can be crafted to make Glowstone blocks again.";
            case ITEM_BONE: return "Collected by killing a skeleton. Can be crafted into bone meal.";
            case ITEM_SUGAR: return "Used in the cake recipe.";
            case ITEM_BUCKET: return "Used to hold and transport water, lava and milk.";
            case ITEM_CAKE: return "Restores 1.5 Hearts. Can be used 6 times.";
            case ITEM_NETHER_BRICK: return "Used to form blocks of Nether bricks.";
            case ITEM_NETHER_QUARTZ: return "Quartz from the Nether, used to create Blocks of Quartz.";
            case ITEM_ARROW: return "Used as ammunition for bows.";
            case ITEM_EGG: return "Dropped randomly by chickens, and can be crafted into food items.";
            case ITEM_SNOWBALL: return "Collected by digging snow, and can be thrown.";
            case ITEM_BONEMEAL: {
                static const char* dye[16] = {
                    "Used as a dye to create black wool.", "Used as a dye to create red wool.",
                    "Used as a dye to create green wool.", "Used as a dye to create brown wool.",
                    "Used as dye to create Blue Wool.", "Used as a dye to create purple wool.",
                    "Used as a dye to create cyan wool.", "Used as a dye to create light gray wool.",
                    "Used as a dye to create gray wool.", "Used as a dye to create pink wool.",
                    "Used as a dye to create lime wool.", "Used as a dye to create yellow wool.",
                    "Used as a dye to create light blue wool.", "Used as a dye to create magenta wool.",
                    "Used as a dye to create orange wool.",
                    "Used to instantly grow crops and flowers. Can be used in dye recipes."
                };
                return dye[data & 0xF];
            }
            case ITEM_DOOR_WOOD_ITEM: return "Wooden doors are activated by using, hitting them or with Redstone.";
            case ITEM_DOOR_IRON_ITEM: return "Iron doors can only be opened by Redstone, buttons or switches.";
            default: return getBlockName(id, data);
        }
    }
    switch ((unsigned char)id) {
        case BLOCK_STONE: return "Can be mined with a pickaxe to collect cobblestone.";
        case BLOCK_MOSSY_COBBLE: return "Can be used for construction and decoration.";
        case BLOCK_PLANKS: return "Used as a building material and can be crafted into many things. Can be crafted from any wood.";
        case BLOCK_STONE_BRICKS: return "Used as building material.";
        case BLOCK_DIRT: return "Collected using a shovel. Can be used for construction.";
        case BLOCK_FARMLAND: return "Ground that has been prepared ready to plant seeds.";
        case BLOCK_LADDER: return "Used to climb vertically.";
        case BLOCK_TORCH: return "Used to create light. Torches also melt snow and ice.";
        case BLOCK_BED: return "Used to sleep until dawn. Changes your spawn point to the bed's position.";
        case BLOCK_CAKE: return "Restores 1.5 Hearts. Can be used 6 times.";
        case BLOCK_CLAY: return "Can be baked into bricks in a furnace.";
        case BLOCK_SANDSTONE: return "Used as a building material.";
        case BLOCK_SAND: return "Collected using a shovel. Can be smelted into glass using the furnace. Is affected by gravity if there is no other tile underneath it.";
        case BLOCK_GRAVEL: return "Collected using a shovel. Sometimes produces flint when dug up. Is affected by gravity if there is no other tile underneath it.";
        case BLOCK_LOG: return "Chopped using an axe, and can be crafted into planks or used as a fuel.";
        case BLOCK_NETHER_BRICK: return "Construction block made from Nether bricks.";
        case BLOCK_NETHERRACK: return "Is a stone material from the Nether.";
        case BLOCK_STAIRS_COBBLESTONE: case BLOCK_STAIRS_PLANKS: case BLOCK_STAIRS_BRICK:
        case BLOCK_STAIRS_SANDSTONE: case BLOCK_STAIRS_STONE_BRICK: case BLOCK_STAIRS_NETHER_BRICK:
        case BLOCK_STAIRS_QUARTZ:
        case BLOCK_STAIRS_SPRUCE: case BLOCK_STAIRS_BIRCH: case BLOCK_STAIRS_JUNGLE:
            return "Used for compact staircases.";
        case BLOCK_SLAB: return "Used for making long staircases.";
        case BLOCK_QUARTZ_BLOCK: return "Decorative block, used to create other kinds of Quartz blocks.";
        case BLOCK_ORE_COAL: return "Can be mined with a pickaxe to collect coal.";
        case BLOCK_ORE_IRON: return "Can be mined with a stone pickaxe or better, then smelted in a furnace to produce iron ingots.";
        case BLOCK_ORE_GOLD: return "Can be mined with an iron pickaxe or better, then smelted in a furnace to produce gold ingots.";
        case BLOCK_ORE_DIAMOND: return "Can be mined with an iron pickaxe or better to collect diamonds.";
        case BLOCK_ORE_LAPIS: return "Can be mined with a stone pickaxe or better to collect lapis lazuli.";
        case BLOCK_ORE_REDSTONE: return "Can be mined with an iron pickaxe or better to collect redstone dust.";
        case BLOCK_GOLD_BLOCK: case BLOCK_IRON_BLOCK: case BLOCK_DIAMOND_BLOCK: case BLOCK_LAPIS_BLOCK:
        case BLOCK_COAL_BLOCK:
            return "Used as an expensive building block or compact storage of the ore.";
        case BLOCK_OBSIDIAN: return "Can only be mined with a diamond pickaxe. Is produced by the meeting of water and still lava, and is used to build a portal.";
        case BLOCK_GLOWING_OBSIDIAN: return "Obsidion activated by external source.";
        case BLOCK_TALLGRASS: return "Sometimes produces seeds when broken.";
        case BLOCK_SNOW_BLOCK: return "A compact way to store snowballs.";
        case BLOCK_TOPSNOW: return "A thin layer of snow. Drops nothing when broken.";
        case BLOCK_ICE: return "Slippery. Melts into water near a light source, and cannot be collected without Silk Touch.";
        case BLOCK_GLASS: return "Created in a furnace by smelting sand. Will break if you try to mine it.";
        case BLOCK_GLASS_PANE: return "Will break if you try to mine it.";

        case BLOCK_IRON_BARS: return "Used as a barrier, similar to fences.";
        case BLOCK_FENCE: case BLOCK_FENCE_GATE: return "Used as a barrier that cannot be jumped over.";
        case BLOCK_DOOR_WOOD: return "Wooden doors are activated by using, hitting them or with Redstone.";
        case BLOCK_DOOR_IRON: return "Iron doors can only be opened by Redstone, buttons or switches.";
        case BLOCK_TRAPDOOR: return "Work like normal doors, but are a one by one block and lay flat on the ground.";
        case BLOCK_GLOWSTONE: return "Used to create brighter light than torches. Melts snow/ice and can be used underwater.";
        case BLOCK_NETHER_REACTOR: return "Core of the Nether Reactor";
        case BLOCK_WOOL: return "Collected from sheep, and can be colored with dyes.";
        case BLOCK_CARPET: return "A thin layer of wool. Place it on top of a block.";

        case BLOCK_SPONGE: return "Used as decoration.";

        case BLOCK_HAY_BLOCK: return "Nine wheat, packed for storage.";
        case BLOCK_BOOKSHELF: return "Used as decoration.";
        case BLOCK_CRAFTING_TABLE: return "Allows you to craft a more varied selection of items than the normal crafting.";
        case BLOCK_ENCHANTING_TABLE: return "Uses experience levels to imbue tools, weapons, bows, and armor with enchantments. Surround with bookshelves for stronger tiers.";
        case BLOCK_STONECUTTER: return "For crafting stoneblocks.";
        case BLOCK_CHEST: return "Stores blocks and items inside.";
        case BLOCK_FURNACE: return "Allows you to smelt ore, create charcoal and glass, and cook fish and porkchops.";
        case BLOCK_TNT: return "Used to cause explosions. Activated after placing by hitting, or with an electrical charge.";
        case BLOCK_CACTUS: return "Can be crafted to create a dye.";
        case BLOCK_MELON: return "Can be broken into melon slices.";
        case BLOCK_PUMPKIN: return "Can be crafted with a torch to make a Jack o'Lantern, or with sugar and an egg to make a pie.";
        case BLOCK_PUMPKIN_LIT: return "Gives off light, and faces whoever placed it.";
        case BLOCK_LEAVES: return "When broken sometimes drops a sapling which can then be replanted to grow into a tree.";
        case BLOCK_FLOWER: case BLOCK_ROSE: return "Can be crafted into a dye.";
        case BLOCK_MUSHROOM_BROWN: case BLOCK_MUSHROOM_RED: return "Can be crafted with a bowl to make stew.";
        case BLOCK_SAPLING: return "Can be planted and it will eventually grow into a tree.";
        case BLOCK_REEDS: return "Can be crafted to create sugar.";
        default: return getBlockName(id, data);
    }
}

void drawStackCount(Font& font, int count, float slotX, float slotY, float size) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", count);

    // Java draws stack counts in the GUI's own font scale.  Snap to half steps
    // so the glyphs stay crisp: 16px slot -> 1x, 24px (1.5x GUI) -> 1.5x,
    // 32px (2x GUI) -> 2x.
    float scale = floorf(size / 16.0f * 2.0f + 0.5f) * 0.5f;
    if (scale < 1.0f) scale = 1.0f;
    int tw = fontTextWidth(&font, buf);
    fontDrawTextShadow(&font, slotX + size - tw * scale, slotY + size - 8.0f * scale,
                       buf, 0xFFFFFFFFu, scale);
}

void drawDurabilityBar(short id, short data, float x, float y, float sizePx) {
    if (data <= 0) return;
    Item* itm = (id > 0 && id < 4096) ? Item::items[id] : nullptr;
    if (!itm || itm->maxDamage <= 0) return;
    float sc = sizePx / 16.0f;
    float p  = std::floor(13.5f  - (float)data * 13.0f  / (float)itm->maxDamage);
    int   cc = (int)std::floor(255.5f - (float)data * 255.0f / (float)itm->maxDamage);
    if (p < 0.0f) p = 0.0f;
    if (cc < 0) cc = 0;
    if (cc > 255) cc = 255;

    unsigned int ca = 0xFF000000u | ((unsigned)cc << 8)         | (unsigned)(255 - cc);
    unsigned int cb = 0xFF000000u | ((unsigned)(255 / 4) << 8)  | (unsigned)((255 - cc) / 4);
    float bx = x + 2.0f * sc, by = y + 13.0f * sc, bh = 1.0f * sc;
    guiFill(bx, by, 13.0f * sc, bh, 0xFF000000u);
    guiFill(bx, by, 12.0f * sc, bh, cb);
    guiFill(bx, by, p * sc,     bh, ca);
}

void drawGuiItem(Font& font, const ItemInstance& item, float x, float y, float sizePx,
                 unsigned int tint , bool showCount ) {
    if (item.isNull()) return;
    if (item.isEnchanted()) {
        // Soft violet enchantment glint framing the slot interior
        guiFill(x, y, sizePx, sizePx, 0x38D060A0u);
        guiFill(x, y, sizePx, 1.0f, 0xA0FF80C8u);
        guiFill(x, y + sizePx - 1.0f, sizePx, 1.0f, 0xA0B84098u);
    }
    drawBlockIcon(item.id, (unsigned char)(item.data < 0 ? 0 : item.data), x, y, sizePx, tint);
    if (showCount && item.count > 1) drawStackCount(font, item.count, x, y, sizePx);
    drawDurabilityBar(item.id, item.data, x, y, sizePx);
}

// ---------------------------------------------------------------------------
// Hunger bar (Java Edition 1.7.10 GuiIngame "food" pass).
//
// WHY THIS IS DRAWN FROM PIXELS AND NOT FROM THE ATLAS
// ----------------------------------------------------
// The HUD atlas (data/images/gui/gui_game.png) is a 256x128 crop that carries
// the hearts, armour, bubbles, hotbar and container panels -- but it carries
// NO drumsticks: row 27..35 at x=52/61 is transparent in this asset (the
// vanilla icons.png does have them there, and gui_game.png was cropped from a
// source that did not). I verified this by scanning every 9x9 cell of every
// shipped GUI png for the drumstick's eight distinct colours; the only hits
// were false positives in unrelated art. Rather than draw garbage or ship the
// wrong icon, the 8 colours + 51 run-length rects of the authentic 1.7.10
// icons.png drumstick (container / full / half, cells (16,27) (52,27) (61,27))
// are embedded below and filled with guiFill(). That is pixel-identical to
// what 1.7.10 blits, costs no VRAM, and needs no new asset file.
//
// LAYOUT -- right-aligned on the same baseline as the hearts on the left:
//   hearts:  x = hx0 + i * step               (left origin)
//   food:    x = hx0 + barW - (i+1)*step      (mirrored, i = 0 is rightmost)
// which is exactly Java's j1 - k6*8 - 9 for k6 in 0..9.
//
// HALF DRUMSTICKS: 1.7.10 picks (foodLevel == slot*2+1) -> the half icon. It
// also jitters the row when saturation is 0; that is stubbed out here (static
// icon, no jitter) because the brief allows it and the jitter needs Java's
// seeded Random which this HUD does not carry.
//
// SATURATION OVERLAY: deliberately NOT drawn. Vanilla 1.7.10 shows saturation
// only as the jitter, never as a bar.
// ---------------------------------------------------------------------------

namespace {

struct FoodRect { float x, y, w, h; unsigned int color; };

// The authentic 1.7.10 icons.png drumstick pixels, decomposed into horizontal
// run-rectangles. Palette index 0 = outline, 1 = container fill, 2..12 = the
// meat/bone shading. Colours are pre-converted to the GU's ABGR word order.
const unsigned int kFoodPalette[13] = {
    0xFF000000u,  // 0  rgb(  0,  0,  0)  outline
    0xFF282828u,  // 1  rgb( 40, 40, 40)  empty-slot fill
    0xFF2A2AD4u,  // 2  rgb(212, 42, 42)  meat base
    0xFF1818B2u,  // 3  rgb(178, 24, 24)  meat dark
    0xFF8FB1DFu,  // 4  rgb(223,177,143)  highlight
    0xFF5884B8u,  // 5  rgb(184,132, 88)  meat mid
    0xFF436D9Du,  // 6  rgb(157,109, 67)  meat brown
    0xFF1B3C61u,  // 7  rgb( 97, 60, 27)  bone shadow
    0xFF2D517Bu,  // 8  rgb(123, 81, 45)  bone
    0xFFAAD5E2u,  // 9  rgb(226,213,170)  bone light
    0xFFDCF7FFu,  // 10 rgb(255,247,220)  bone tip
    0xFFA4C4E8u,  // 11 rgb(232,196,164)  half highlight
    0xFF7A97D7u,  // 12 rgb(215,151,122)  half mid
};

// 9x9 sprite at cell (16,27) of vanilla icons.png -- the empty container.
const FoodRect kFoodBg[20] = {
    { 2, 0, 2, 1, 0 }, { 1, 1, 1, 1, 0 }, { 2, 1, 2, 4, 1 }, { 4, 1, 1, 1, 0 },
    { 0, 2, 1, 2, 0 }, { 1, 2, 1, 2, 1 }, { 4, 2, 1, 4, 1 }, { 5, 2, 1, 1, 0 },
    { 5, 3, 1, 3, 1 }, { 6, 3, 1, 3, 0 }, { 1, 4, 1, 1, 0 }, { 2, 5, 1, 1, 0 },
    { 3, 5, 1, 1, 1 }, { 3, 6, 3, 1, 0 }, { 6, 6, 1, 1, 1 }, { 7, 6, 2, 1, 0 },
    { 6, 7, 1, 2, 0 }, { 7, 7, 1, 1, 1 }, { 8, 7, 1, 1, 0 }, { 7, 8, 1, 1, 0 },
};

// 9x9 sprite at cell (52,27) -- a full drumstick.
const FoodRect kFoodFull[18] = {
    { 2, 1, 1, 1,  2 }, { 3, 1, 1, 1,  3 }, { 1, 2, 1, 1,  2 }, { 2, 2, 1, 1,  4 },
    { 3, 2, 1, 1,  2 }, { 4, 2, 1, 1,  5 }, { 1, 3, 1, 1,  3 }, { 2, 3, 1, 1,  2 },
    { 3, 3, 1, 1,  5 }, { 4, 3, 1, 2,  6 }, { 5, 3, 1, 1,  5 }, { 2, 4, 1, 1,  7 },
    { 3, 4, 1, 1,  8 }, { 5, 4, 1, 1,  6 }, { 3, 5, 1, 1,  7 }, { 4, 5, 2, 1,  8 },
    { 6, 6, 1, 1,  9 }, { 7, 7, 1, 1, 10 },
};

// 9x9 sprite at cell (61,27) -- a half drumstick (right half only).
const FoodRect kFoodHalf[13] = {
    { 3, 1, 1, 1,  3 }, { 2, 2, 1, 1, 11 }, { 3, 2, 1, 1,  2 }, { 4, 2, 1, 1,  3 },
    { 3, 3, 1, 1, 12 }, { 4, 3, 1, 1,  2 }, { 5, 3, 1, 1,  5 }, { 3, 4, 2, 1,  3 },
    { 5, 4, 1, 1,  6 }, { 4, 5, 1, 1,  7 }, { 5, 5, 1, 1,  8 }, { 6, 6, 1, 1,  9 },
    { 7, 7, 1, 1, 10 },
};

// Batch all 10 drumsticks (up to 380 run-rects) into a single GU_SPRITES draw call.
void foodBarDraw(int foodLevel, float foodRight, float hy, float hs, float step) {
    struct CV { unsigned int color; float x, y, z; };
    int totalRects = 0;
    for (int i = 0; i < 10; i++) {
        totalRects += (int)(sizeof(kFoodBg) / sizeof(kFoodBg[0]));
        if (foodLevel >= i * 2 + 2)
            totalRects += (int)(sizeof(kFoodFull) / sizeof(kFoodFull[0]));
        else if (foodLevel == i * 2 + 1)
            totalRects += (int)(sizeof(kFoodHalf) / sizeof(kFoodHalf[0]));
    }
    if (totalRects <= 0) return;
    CV* v = (CV*)guFrameAllocPriority((size_t)(totalRects * 2) * sizeof(CV));
    if (!v) return;
    const float u = hs / 9.0f;
    int nv = 0;
    auto pushList = [&](const FoodRect* rects, int n, float x, float y) {
        for (int k = 0; k < n; k++) {
            const FoodRect& r = rects[k];
            const unsigned int c = uiAlphaApply(kFoodPalette[r.color]);
            const float x0 = x + r.x * u, y0 = y + r.y * u;
            v[nv].color = c; v[nv].x = x0;          v[nv].y = y0;          v[nv].z = 0.0f; nv++;
            v[nv].color = c; v[nv].x = x0 + r.w * u; v[nv].y = y0 + r.h * u; v[nv].z = 0.0f; nv++;
        }
    };
    for (int i = 0; i < 10; i++) {
        const float fx = foodRight - hs - i * step;
        pushList(kFoodBg, (int)(sizeof(kFoodBg) / sizeof(kFoodBg[0])), fx, hy);
        if (foodLevel >= i * 2 + 2)
            pushList(kFoodFull, (int)(sizeof(kFoodFull) / sizeof(kFoodFull[0])), fx, hy);
        else if (foodLevel == i * 2 + 1)
            pushList(kFoodHalf, (int)(sizeof(kFoodHalf) / sizeof(kFoodHalf[0])), fx, hy);
    }
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, nv, 0, v);
    sceGuEnable(GU_TEXTURE_2D);
}

}  // namespace

void hotbarDraw(MenuState& s) {
    if (!s.haveGui) return;

    const bool sleeping = g_level.player && g_level.player->isSleeping();
    const bool hideBar  = sleeping;

    short curId = 0;
    unsigned char curData = 0;
    if (g_level.player) {
        ItemInstance* selIt = g_level.player->inventory->getSelected();
        curId = selIt ? selIt->id : 0;
        curData = selIt ? (unsigned char)selIt->data : 0;

        if (curId > 0 && curId < 4096 && Item::items[curId] && Item::items[curId]->maxDamage > 0)
            curData = 0;
        const int sel = g_level.player->inventory->selected;

        if (s_lastSelSlot >= 0 && sel != s_lastSelSlot) s_lastSlotChange = gameSeconds();
        if (sel != s_lastSelSlot || curId != s_lastId || curData != s_lastData) {
            s_lastSelSlot = sel;
            s_lastId = curId;
            s_lastData = curData;

            s_nameDisplayStartTime = (curId > 0) ? gameSeconds() : -1.0f;
        }
    }

    const bool screenUp = g_invOpen || g_chestOpen || g_furnaceOpen ||
                          g_enchantOpen || g_craftOpen || g_armorOpen || g_paused;

    if (screenUp) s_lastSlotChange = gameSeconds();

    extern float g_timerAlpha;
    playerModelRenderPaperDoll(g_timerAlpha, !screenUp && g_animatedCharacter);

    HudAlpha hudAlpha(screenUp ? (unsigned char)255 : hudAlpha255());
    const float barX = HOTBAR_X;
    const float barY = HUD_HOTBAR_TOP;

    if (!hideBar) {
    textureBind(&s.guiAtlas);
    spriteDraw(&s.guiAtlas, barX, barY, 20.0f * HUD_N * HB_S, 22.0f * HB_S,
               GA_HOTBAR_X, GA_HOTBAR_Y, 20.0f * HUD_N, 22.0f, HUD_WHITE);
    spriteDraw(&s.guiAtlas, barX + 20.0f * HUD_N * HB_S, barY, 2.0f * HB_S, 22.0f * HB_S,
               GA_HOTBAR_CAP, HUD_WHITE);

    extern float g_dropCharge;
    unsigned int selTint = (g_dropCharge >= 0.0f) ? 0xFF40FF40u : HUD_WHITE;
    int selIdx = g_level.player ? g_level.player->inventory->selected : 0;
    if (selIdx < 0) selIdx = 0;
    if (selIdx >= HOTBAR_SLOTS) selIdx = HOTBAR_SLOTS - 1;
    spriteDraw(&s.guiAtlas, barX + (20.0f * selIdx - 1.0f) * HB_S, barY - 1.0f * HB_S,
               24.0f * HB_S, 24.0f * HB_S, GA_SEL_FRAME, selTint);

    /* Pure Java 9-slot hotbar: no MCPE three-dots slot */

    extern float g_dropCharge;
    if (g_dropCharge >= 0.0f) {
        float frac = g_dropCharge; if (frac > 1.0f) frac = 1.0f;
        float slotX = barX + (3.0f + 20.0f * g_level.player->inventory->selected) * HB_S;
        float slotY = barY + 3.0f * HB_S;
        float full = 16.0f * HB_S;
        float h = full * frac;
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        guiFill(slotX, slotY + full - h, 16.0f * HB_S, h, 0x8000FF00u);
    }

    for (int i = 0; i < HOTBAR_SLOTS; i++) {
        float slotX = barX + (3.0f + 20.0f * i) * HB_S;
        float slotY = barY + 3.0f * HB_S;

        if (i == g_flashSlotIndex && g_flashSlotStartTime >= 0.0f) {
            float now = gameSeconds();
            float since = now - g_flashSlotStartTime;
            if (since > 0.2f) {
                g_flashSlotStartTime = -1.0f;
            } else {

                int alpha = (int)(0xB0 * (1.0f - since / 0.2f));
                if (alpha < 0) alpha = 0;
                if (alpha > 255) alpha = 255;
                unsigned int color = 0x00FFFFFF | (alpha << 24);
                guiFill(slotX, slotY, 16.0f * HB_S, 16.0f * HB_S, color);
            }
        }

        ItemInstance* it = g_level.player->inventory->getLinked(i);
        if (it)
            drawGuiItem(s.font, *it, slotX, slotY, 16.0f * HB_S, 0xFFFFFFFFu,
                        !g_level.player->inventory->isCreative());
    }
    }

    const bool statusHidden = g_barOnTop ? sleeping : screenUp;
    extern int g_cloudTicks;
    if (!statusHidden && !g_level.player->inventory->isCreative() && s.haveGui && g_level.player) {
        int hp = g_level.player->health; if (hp < 0) hp = 0;
        int hearts = g_level.player->getMaxHealth() / 2;

        int invT = g_level.player->invulnerableTime;
        bool flash = (invT >= 10) && ((invT / 3) % 2 == 1);
        float containerU = flash ? 25.0f : 16.0f;

        int oldHp = g_level.player->lastHealth;
        const float sts = g_barOnTop ? HUD_ST_BAR_S : HUD_ST_S;
        const float hs = 9.0f * sts, step = 8.0f * sts;

        const float armorW = 9.0f * step + hs;
        int armorVal = g_level.player->getArmorValue();
        // The hunger bar shares the hearts' baseline on the right, so the
        // armour/air cluster is pushed one row further from that baseline
        // (armour is one row above the health row in Java 1.7.10 too). Without
        // this the 10 drumsticks land straight on top of the 10 armour icons.
        float hx0, hy, armorX, armorY, airX, airY, foodRight;
        {
            const float barW = HOTBAR_W;
            const float barX = HOTBAR_X;
            const float xpH  = 5.0f * sts;
            const float xpY  = HUD_HOTBAR_TOP - xpH - 2.0f * sts;
            // Java 1.7.10 notched experience bar (182x5) directly above the hotbar
            guiFill(barX, xpY, barW, xpH, JAVA_RGB(16, 24, 8));
            guiFill(barX + 1.0f, xpY + 1.0f, barW - 2.0f, xpH - 2.0f, JAVA_RGB(42, 62, 24));
            guiFill(barX + 1.0f, xpY + 1.0f, barW - 2.0f, 1.0f, JAVA_RGB(28, 42, 16));
            const int xpLevel = g_level.player->xpLevel;
            float xpFrac = g_level.player->xpProgress;
            if (xpFrac < 0.0f) xpFrac = 0.0f;
            if (xpFrac > 1.0f) xpFrac = 1.0f;
            if (xpFrac > 0.0f) {
                float fillW = (barW - 2.0f) * xpFrac;
                guiFill(barX + 1.0f, xpY + 1.0f, fillW, xpH - 2.0f, JAVA_RGB(112, 224, 32));
                guiFill(barX + 1.0f, xpY + 1.0f, fillW, 1.0f, JAVA_RGB(164, 255, 86));
            }
            // Subtle 18-segment vertical tick marks (matches vanilla icons.png XP bar)
            {
                struct CV { unsigned int color; float x, y, z; };
                CV* tv = (CV*)guFrameAllocPriority(17 * 2 * sizeof(CV));
                if (tv) {
                    const unsigned int tickC = uiAlphaApply(JAVA_RGBA(0, 0, 0, 96));
                    int nt = 0;
                    for (int seg = 1; seg <= 17; seg++) {
                        float tx = floorf(barX + (barW * (float)seg) / 18.0f);
                        tv[nt].color = tickC; tv[nt].x = tx;        tv[nt].y = xpY + 1.0f;       tv[nt].z = 0.0f; nt++;
                        tv[nt].color = tickC; tv[nt].x = tx + 1.0f; tv[nt].y = xpY + xpH - 1.0f; tv[nt].z = 0.0f; nt++;
                    }
                    sceGuDisable(GU_TEXTURE_2D);
                    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, nt, 0, tv);
                    sceGuEnable(GU_TEXTURE_2D);
                }
            }
            if (xpLevel > 0 && s.haveFont) {
                char lvlBuf[16];
                snprintf(lvlBuf, sizeof(lvlBuf), "%d", xpLevel);
                float lvlS = (sts >= 1.75f) ? 2.0f : 1.0f;
                float lw = (float)fontTextWidth(&s.font, lvlBuf) * lvlS;
                float lx = floorf(barX + (barW - lw) * 0.5f);
                float ly = floorf(xpY - 6.0f * lvlS);
                fontDrawText(&s.font, lx - 1.0f, ly, lvlBuf, JAVA_COL_BLACK, lvlS);
                fontDrawText(&s.font, lx + 1.0f, ly, lvlBuf, JAVA_COL_BLACK, lvlS);
                fontDrawText(&s.font, lx, ly - 1.0f, lvlBuf, JAVA_COL_BLACK, lvlS);
                fontDrawText(&s.font, lx, ly + 1.0f, lvlBuf, JAVA_COL_BLACK, lvlS);
                fontDrawText(&s.font, lx, ly, lvlBuf, JAVA_RGB(128, 255, 32), lvlS);
            }
            const float gap  = 2.0f * sts;
            float row1 = xpY - hs - gap;
            float row2 = row1 - hs - gap;
            hx0       = barX;
            hy        = row1;
            armorX    = barX;                        // Java 1.7.10: armor above hearts on LEFT
            armorY    = row2;
            airX      = barX + barW - armorW;        // Java 1.7.10: air bubbles above hunger on RIGHT
            airY      = row2;
            foodRight = barX + barW;
        }
        textureBind(&s.guiAtlas);
        for (int i = 0; i < hearts; i++) {
            float hx = hx0 + i * step;

            float jit = 0.0f;
            if (hp <= 4) jit = (float)((((i * 3 + g_cloudTicks) * 1103515245) >> 16 & 1) - 1) * sts;
            float hyj = hy + jit;
            int ip2 = i + i + 1;
            spriteDraw(&s.guiAtlas, hx, hyj, hs, hs, GA_ICONS_X + containerU, 0 + GA_ICONS_Y, 9, 9, HUD_WHITE);
            if (flash) {
                if (ip2 < oldHp)       spriteDraw(&s.guiAtlas, hx, hyj, hs, hs, GA_ICONS_X + 70, 0 + GA_ICONS_Y, 9, 9, HUD_WHITE);
                else if (ip2 == oldHp) spriteDraw(&s.guiAtlas, hx, hyj, hs, hs, GA_ICONS_X + 79, 0 + GA_ICONS_Y, 9, 9, HUD_WHITE);
            }
            if (hp >= (i + 1) * 2)   spriteDraw(&s.guiAtlas, hx, hyj, hs, hs, GA_ICONS_X + 52, 0 + GA_ICONS_Y, 9, 9, HUD_WHITE);
            else if (hp == i * 2 + 1) spriteDraw(&s.guiAtlas, hx, hyj, hs, hs, GA_ICONS_X + 61, 0 + GA_ICONS_Y, 9, 9, HUD_WHITE);
        }

        {
            if (armorVal > 0) {
                for (int i = 0; i < 10; i++) {
                    int ip2 = i * 2 + 1;
                    float ax = armorX + i * step;
                    float u = (ip2 < armorVal) ? 34.0f : (ip2 == armorVal) ? 52.0f : 16.0f;
                    spriteDraw(&s.guiAtlas, ax, armorY, hs, hs, GA_ICONS_X + u, 9 + GA_ICONS_Y, 9, 9, HUD_WHITE);
                }
            }
        }

        if (g_level.player->airSupply < 300) {
            int air = g_level.player->airSupply; if (air < 0) air = 0;
            int full    = (int)ceilf((air - 2) * 10.0f / 300.0f); if (full < 0) full = 0;
            int partial = (int)ceilf(air * 10.0f / 300.0f) - full;
            for (int i = 0; i < 10; i++) {
                float ax = airX + i * step;
                if (i < full)                        spriteDraw(&s.guiAtlas, ax, airY, hs, hs, GA_ICONS_X + 16, 18 + GA_ICONS_Y, 9, 9, HUD_WHITE);
                else if (i == full && partial > 0)   spriteDraw(&s.guiAtlas, ax, airY, hs, hs, GA_ICONS_X + 25, 18 + GA_ICONS_Y, 9, 9, HUD_WHITE);
            }
        }

        // ---- hunger bar ---------------------------------------------------
        // Same baseline (`hy`) and size (`hs`) as the hearts, right-aligned to
        // the mirrored left origin. 10 drumsticks, 2 hunger points each.
        // Gated on the same !creative / !statusHidden condition as the hearts
        // (creative has no hunger in 1.7.10 either), plus riding: Java hides
        // the food bar while mounted and draws the mount's health instead.
        if (!g_level.player->riding) {
            foodBarDraw(g_level.player->foodStats.getFoodLevel(), foodRight, hy, hs, step);
        }
    }

    if (s.haveFont) s_chatFont = &s.font;
    if (!screenUp && s.haveFont) {
        float now = gameSeconds();
        float ly = HUD_HOTBAR_TOP - 14.0f;
        for (int i = CHAT_LINES - 1; i >= 0; i--) {
            if (s_chatTime[i] <= 0.0f) continue;
            float age = now - s_chatTime[i];
            if (age > CHAT_SHOW_S) { s_chatTime[i] = 0.0f; continue; }
            int alpha = 255;
            if (age > CHAT_SHOW_S - 1.0f) alpha = (int)(255.0f * (CHAT_SHOW_S - age));
            if (alpha < 0) alpha = 0;

            float tw = fontTextWidth(&s.font, s_chat[i]) * CHAT_S;

            guiFill(2.0f, ly - 1.0f * CHAT_S, tw + 4.0f * CHAT_S, CHAT_STEP * CHAT_S,
                    (unsigned int)((alpha / 2) << 24));
            fontDrawTextShadow(&s.font, 4.0f, ly, s_chat[i],
                               0x00FFFFFFu | ((unsigned int)alpha << 24), CHAT_S);
            ly -= CHAT_STEP * CHAT_S;
        }
    }

    if (!screenUp && !g_deadScreen && s.haveGui && !g_thirdPerson) {
        sceGuBlendFunc(GU_ADD, GU_ONE_MINUS_OTHER_COLOR, GU_ONE_MINUS_OTHER_COLOR, 0, 0);
        textureBind(&s.guiAtlas);
        float cx = 240.0f - 8.0f * HUD_S;
        float cy = 136.0f - 8.0f * HUD_S;

        const unsigned char passAlpha = g_uiAlpha;
        const unsigned int  cg = passAlpha;
        const unsigned int  chTint = 0xFF000000u | (cg << 16) | (cg << 8) | cg;
        g_uiAlpha = 255;
        spriteDraw(&s.guiAtlas, cx, cy, 16.0f * HUD_S, 16.0f * HUD_S, GA_ICONS_X + 0, 0 + GA_ICONS_Y, 16, 16, chTint);
        g_uiAlpha = passAlpha;
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    }

    if (s_nameDisplayStartTime >= 0.0f && !hideBar && !screenUp) {
        float now = gameSeconds();
        float since = now - s_nameDisplayStartTime;
        if (since > 2.0f) {
            s_nameDisplayStartTime = -1.0f;
        } else {
            const char* name = getBlockName(curId, curData);

            float scale = HUD_NAME_S;
            int tw = fontTextWidth(&s.font, name);
            float textX = floorf(240.0f - (tw * scale) * 0.5f);
            float textY = floorf(barY - (g_level.player && g_level.player->inventory->isCreative() ? 14.0f : 36.0f) * HB_S);
            int alpha = 255;
            if (since > 1.5f) {
                alpha = (int)(255.0f * (2.0f - since) / 0.5f);
                if (alpha < 0) alpha = 0;
                if (alpha > 255) alpha = 255;
            }
            unsigned int color = 0x00FFFFFF | (alpha << 24);
            fontDrawTextShadow(&s.font, textX, textY, name, color, scale);
        }
    }
}

void guiFill(float x, float y, float w, float h, unsigned int color) {
    struct CV { unsigned int color; float x, y, z; };
    CV* v = (CV*)guFrameAllocPriority(2 * sizeof(CV));
    if (!v) return;
    const unsigned int c = uiAlphaApply(color);
    v[0].color = c; v[0].x = x;     v[0].y = y;     v[0].z = 0.0f;
    v[1].color = c; v[1].x = x + w; v[1].y = y + h; v[1].z = 0.0f;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    sceGuEnable(GU_TEXTURE_2D);
}

void guiScrollbar(float x, float y, float w, float h, float contentH, float scroll,
                  unsigned int alpha ) {

    if (contentH - h < GUI_SCROLL_MIN_OVERFLOW || alpha == 0) return;
    float thumbH = h * (h / contentH);
    if (thumbH < 8.0f) thumbH = 8.0f;
    float overflow = contentH - h;
    float frac = overflow > 0.0f ? scroll / overflow : 0.0f;
    if (frac < 0.0f) frac = 0.0f; else if (frac > 1.0f) frac = 1.0f;
    if (alpha > 255) alpha = 255;
    guiFill(x, y, w, h, ((alpha * 0x66 / 255) << 24) | 0x00000000u);
    guiFill(x, y + frac * (h - thumbH), w, thumbH, (alpha << 24) | 0x00C0C0C0u);
}

void guiFillGradient(float x, float y, float w, float h,
                            unsigned int topColor, unsigned int botColor) {
    struct CV { unsigned int color; float x, y, z; };
    CV* v = (CV*)guFrameAllocPriority(4 * sizeof(CV));
    if (!v) return;
    const unsigned int ct = uiAlphaApply(topColor), cb = uiAlphaApply(botColor);
    v[0].color = ct; v[0].x = x;     v[0].y = y;     v[0].z = 0.0f;
    v[1].color = ct; v[1].x = x + w; v[1].y = y;     v[1].z = 0.0f;
    v[2].color = cb; v[2].x = x;     v[2].y = y + h; v[2].z = 0.0f;
    v[3].color = cb; v[3].x = x + w; v[3].y = y + h; v[3].z = 0.0f;
    sceGuDisable(GU_TEXTURE_2D);

    const int ditherPrev = guDitherWanted();
    guSetDither(1);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 4, 0, v);
    guSetDither(ditherPrev);
    sceGuEnable(GU_TEXTURE_2D);
}

static int hudHint(ButtonHint* out, unsigned int logical, const char* label) {
    static const struct { unsigned int m; ButtonIcon i; } kIcons[] = {
        { PSP_CTRL_LTRIGGER, BTN_ICON_L },        { PSP_CTRL_RTRIGGER, BTN_ICON_R },
        { PSP_CTRL_UP,       BTN_ICON_UP },       { PSP_CTRL_DOWN,     BTN_ICON_DOWN },
        { PSP_CTRL_LEFT,     BTN_ICON_LEFT },     { PSP_CTRL_RIGHT,    BTN_ICON_RIGHT },
        { PSP_CTRL_TRIANGLE, BTN_ICON_TRIANGLE }, { PSP_CTRL_CIRCLE,   BTN_ICON_CIRCLE },
        { PSP_CTRL_SQUARE,   BTN_ICON_SQUARE },   { PSP_CTRL_CROSS,    BTN_ICON_CROSS },
        { PSP_CTRL_START,    BTN_ICON_START },     { PSP_CTRL_SELECT,   BTN_ICON_SELECT },
        { PSP_CTRL_L1,       BTN_ICON_L1 },        { PSP_CTRL_R1,       BTN_ICON_R1 },
        { PSP_CTRL_L3,       BTN_ICON_L3 },        { PSP_CTRL_R3,       BTN_ICON_R3 },
    };

    const unsigned int phys = controlSchemeButtonFor(logical);

    if (controlSchemeIsPadLayout()) {
        static const struct { unsigned int m; ButtonIcon i; } kPad[] = {
            { PSP_CTRL_LTRIGGER, BTN_ICON_L2 },      { PSP_CTRL_RTRIGGER, BTN_ICON_R2 },
            { PSP_CTRL_START,    BTN_ICON_PS_START },{ PSP_CTRL_SELECT,   BTN_ICON_PS_SELECT },
        };
        for (unsigned i = 0; i < sizeof(kPad) / sizeof(kPad[0]); i++)
            if (kPad[i].m == phys) {
                out->icon = kPad[i].i; out->btn = phys; out->label = label;
                return 1;
            }
    }
    for (unsigned i = 0; i < sizeof(kIcons) / sizeof(kIcons[0]); i++)
        if (kIcons[i].m == phys) {
            out->icon = kIcons[i].i; out->btn = phys; out->label = label;
            return 1;
        }
    return 0;
}

#include "client/gamemode/gamemode.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "gpu/gui_atlas.h"

extern int g_classicPick;

struct HintDepthOff {
    HintDepthOff()  { sceGuDisable(GU_DEPTH_TEST); }
    ~HintDepthOff() { sceGuEnable(GU_DEPTH_TEST); }
};

void gameHintsDraw(MenuState& s) {
    HintDepthOff depthOff;

    extern bool g_photoPending;
    if (g_photoPending) return;
    extern bool g_paused, g_deadScreen, g_optionsOpen;
    if (g_paused || g_deadScreen || g_signEditing) return;

    if (g_optionsOpen) { menuHintsDraw(s); return; }

    ButtonHint h[8];
    int n = 0;

    float hintsY = HUD_HINTS_Y;

    float hintBase = g_hudOpacity;
    if ((g_furnaceOpen || g_chestOpen || g_enchantOpen || g_armorOpen || g_craftOpen || g_invOpen) &&
        hintBase < HINT_MENU_FLOOR)
        hintBase = HINT_MENU_FLOOR;
    HudAlpha hintAlpha(hudAlphaFor(hintBase));

    if (g_level.player && g_level.player->isSleeping()) {
        n += hudHint(&h[n], PSP_CTRL_LTRIGGER, "Wake Up");
        buttonHintsDraw(s, h, n, hintsY, HUD_HINT_S);
        return;
    }

    extern int g_hideGui;
    if (g_hideGui && !g_furnaceOpen && !g_chestOpen && !g_enchantOpen && !g_armorOpen && !g_craftOpen)
        return;

    if (g_enchantOpen) {
        h[n++] = menuFaceHint(true, "Select / Enchant");
        h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Quick Move" };
        h[n++] = menuFaceHint(false, "Exit");
    } else if (g_furnaceOpen) {
        (void)furnaceFocusIsSlots();
        (void)furnaceTargetSlotForCursor();
        h[n++] = menuFaceHint(true, "Pick / Place");
        h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   PSP_CTRL_SQUARE,   "Half / 1" };
        h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Quick Move" };
        h[n++] = menuFaceHint(false, "Exit");
    } else if (g_chestOpen) {
        (void)chestCursorOnChest();
        h[n++] = menuFaceHint(true, "Pick / Place");
        h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   PSP_CTRL_SQUARE,   "Half / 1" };
        h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Quick Move" };
        h[n++] = menuFaceHint(false, "Exit");
    } else if (g_armorOpen) {
        h[n++] = menuFaceHint(true, armorFocusIsWornSlot() ? "Take Off" : "Put On");
        h[n++] = menuFaceHint(false, "Exit");
    } else if (g_craftOpen) {
        h[n++] = menuFaceHint(true, "Pick / Craft");
        h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   PSP_CTRL_SQUARE,   "Half / 1" };
        h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Quick" };
        h[n++] = (ButtonHint){ menuShoulderIcon(true), PSP_CTRL_RTRIGGER, "Recipe" };
        h[n++] = menuFaceHint(false, "Exit");
    } else if (g_invOpen) {
        if (g_level.player->inventory->isCreative()) {
            h[n++] = menuFaceHint(true, "Take");
            h[n++] = menuFaceHint(false, "Exit");
            if (g_classicPick) {
                h[n++] = (ButtonHint){ menuShoulderIcon(false), PSP_CTRL_LTRIGGER, "" };
                h[n++] = (ButtonHint){ menuShoulderIcon(true),  PSP_CTRL_RTRIGGER, "Change Tab" };
            } else {
                h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   PSP_CTRL_SQUARE,   "" };
                h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Change Tab" };
                h[n++] = (ButtonHint){ menuShoulderIcon(false), PSP_CTRL_LTRIGGER, "" };
                h[n++] = (ButtonHint){ menuShoulderIcon(true),  PSP_CTRL_RTRIGGER, "Change Slot" };
            }
        } else {
            h[n++] = menuFaceHint(true, "Pick / Craft");
            h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   PSP_CTRL_SQUARE,   "Half / 1" };
            h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, PSP_CTRL_TRIANGLE, "Quick Move" };
            h[n++] = menuFaceHint(false, "Exit");
        }
    } else {

        CrosshairTarget t = gameModeCrosshairTarget();

        if (g_level.player->riding) n += hudHint(&h[n], PSP_CTRL_START, "Exit");
        if (g_level.player->isInWaterQuiet()) n += hudHint(&h[n], PSP_CTRL_START, "Swim Up");
        if (!g_level.player->inventory->isCreative())
            n += hudHint(&h[n], ACT_CRAFT, "Crafting");

        // On layouts 1-3 the inventory is the held L+R pair, not a single
        // button (see screen_controls.cpp), so controlSchemeButtonFor() has
        // no icon to return and this hint used to vanish silently.  Draw the
        // pair the way every other shoulder-pair hint is drawn.  Layout 4 has
        // a real Triangle binding and still goes through hudHint().
        if (controlSchemeInventoryIsCombo()) {
            h[n++] = (ButtonHint){ menuShoulderIcon(false), PSP_CTRL_LTRIGGER, "" };
            h[n++] = (ButtonHint){ menuShoulderIcon(true),  PSP_CTRL_RTRIGGER, "Inventory" };
        } else {
            n += hudHint(&h[n], ACT_INVENTORY, "Inventory");
        }

        static const char* kNextView[3] = { "Third Person", "Front View", "First Person" };
        if (false)
            n += hudHint(&h[n], PSP_CTRL_UP,
                         kNextView[(g_thirdPerson >= 0 && g_thirdPerson < 3) ? g_thirdPerson : 0]);

        if (false)
            n += hudHint(&h[n], PSP_CTRL_LTRIGGER, "Inventory");
        else if (t.useLabel) n += hudHint(&h[n], PSP_CTRL_LTRIGGER, t.useLabel);
        if (t.breakLabel)    n += hudHint(&h[n], PSP_CTRL_RTRIGGER, t.breakLabel);
    }

    if (n) buttonHintsDraw(s, h, n, hintsY, HUD_HINT_S);
}
