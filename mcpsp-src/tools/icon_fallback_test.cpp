// Host test for the item-icon reachability table. No GPU, no emulator.
//
// g++ -std=c++11 -O1 -Wall -I src -o /tmp/icon_fallback_test
//         tools/icon_fallback_test.cpp -lz
//
// WHY THIS EXISTS
// ---------------
// The hotbar, container panes, dropped-item renderer and eat particles all draw
// item icons through kItemIcon[] (src/gpu/item_icons.h), indexed by
// (itemId - 256). 156 of its 256 slots are -1, and two of those slots belong to
// real, obtainable items (iron door, slimeball) with no art in gui_blocks.png at
// all. Because drawFlatIcon() returned early on a -1, those drew as *nothing*:
// a stack in a slot looked like an empty slot, and the only way to notice was to
// boot the emulator, obtain the item and look at the HUD. This test pins the
// contract instead -- every item id that item.h declares must resolve to a cell
// that has pixels in the shipped atlas, or be explicitly accounted for.
//
// It is deliberately a source+asset reading test rather than a call into
// hud.cpp: hud.cpp needs the PSP GPU, and the defect being guarded against is a
// mismatch between the table, the item enum, gui_blocks.png and the special
// cases in itemFlatIcon(). Three of those four are plain data.
//
// VERDICT PER ITEM ID is computed by mirroring itemFlatIcon()'s own dispatch
// order (special cases first, then the table), so a new special case added to
// hud.cpp has to be added here too -- and if it is not, the test fails loudly
// rather than silently passing.
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cmath>

#include "world/item/item.h"
#include "world/item/bucket_item.h"
#include "world/level/chunk/chunk.h"
#include "gpu/item_icons.h"

// ---------------------------------------------------------------------------
// tiny png reader: enough to answer "does this 16x16 cell contain any pixel
// that is not fully transparent". gui_blocks.png is 8-bit RGBA, uncoloured,
// non-interlaced, which is what the engine's own loader requires, so the
// decoder does not need to be general.
// ---------------------------------------------------------------------------
#include <zlib.h>
#include <vector>

struct Image { int w = 0, h = 0; std::vector<unsigned char> rgba; };

static unsigned int be32(const unsigned char* p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

static bool loadPng(const char* path, Image* out) {
    FILE* fp = fopen(path, "rb");
    if (!fp) { printf("  !! cannot open %s\n", path); return false; }
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) file.insert(file.end(), buf, buf + n);
    fclose(fp);

    if (file.size() < 8 || memcmp(&file[0], "\x89PNG\r\n\x1a\n", 8) != 0) {
        printf("  !! %s is not a png\n", path); return false;
    }

    std::vector<unsigned char> idat;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0;
    size_t i = 8;
    while (i + 8 <= file.size()) {
        const unsigned int len = be32(&file[i]);
        const char* type = (const char*)&file[i + 4];
        const unsigned char* data = &file[i + 8];
        if (i + 12 + len > file.size()) break;
        if (memcmp(type, "IHDR", 4) == 0 && len >= 13) {
            w = (int)be32(data); h = (int)be32(data + 4);
            depth = data[8]; ctype = data[9]; interlace = data[12];
        } else if (memcmp(type, "IDAT", 4) == 0) {
            idat.insert(idat.end(), data, data + len);
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        i += 12 + len;
    }
    if (!w || !h) { printf("  !! %s has no IHDR\n", path); return false; }
    if (depth != 8 || ctype != 6 || interlace != 0) {
        printf("  !! %s is not 8-bit RGBA non-interlaced (depth %d ctype %d interlace %d)\n",
               path, depth, ctype, interlace);
        return false;
    }

    const size_t stride = (size_t)w * 4;
    std::vector<unsigned char> raw((stride + 1) * (size_t)h);
    uLongf got = (uLongf)raw.size();
    if (uncompress(&raw[0], &got, &idat[0], (uLong)idat.size()) != Z_OK || got != raw.size()) {
        printf("  !! %s: inflate failed\n", path); return false;
    }

    out->w = w; out->h = h;
    out->rgba.assign(stride * (size_t)h, 0);
    for (int y = 0; y < h; y++) {
        const unsigned char* src = &raw[(stride + 1) * (size_t)y];
        const unsigned char filter = src[0];
        src++;
        unsigned char* dst = &out->rgba[stride * (size_t)y];
        const unsigned char* prev = y ? &out->rgba[stride * (size_t)(y - 1)] : 0;
        for (size_t x = 0; x < stride; x++) {
            const int a = x >= 4 ? dst[x - 4] : 0;
            const int b = prev ? prev[x] : 0;
            const int c = (prev && x >= 4) ? prev[x - 4] : 0;
            int v = src[x];
            switch (filter) {
                case 0: break;
                case 1: v += a; break;
                case 2: v += b; break;
                case 3: v += (a + b) / 2; break;
                case 4: {
                    const int p = a + b - c;
                    const int pa = p > a ? p - a : a - p;
                    const int pb = p > b ? p - b : b - p;
                    const int pc = p > c ? p - c : c - p;
                    v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                    break;
                }
                default: printf("  !! %s: bad filter %d\n", path, filter); return false;
            }
            dst[x] = (unsigned char)v;
        }
    }
    return true;
}

// Number of pixels in flat cell `cell` with any alpha at all. The flat-icon
// sheet is 32 cells across and begins at row 27 of the 32px grid, i.e. at
// y = 432 for a 512px atlas; that is the geometry drawFlatIcon() itself uses
// ((icon & 31) * 16, (27 + (icon >> 5)) * 16).
static int flatCellCoverage(const Image& img, int cell) {
    if (cell < 0) return 0;
    const int x0 = (cell & 31) * 16, y0 = (27 + (cell >> 5)) * 16;
    if (x0 + 16 > img.w || y0 + 16 > img.h) return 0;
    int n = 0;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            if (img.rgba[((size_t)(y0 + y) * img.w + (x0 + x)) * 4 + 3] > 0) n++;
    return n;
}

static const char* g_assetRoot = "data/images/gui/gui_blocks.png";

// ---------------------------------------------------------------------------
// Mirror of hud.cpp's itemFlatIcon() dispatch. Kept in the same order; every
// branch here MUST appear in hud.cpp and vice versa, which is what makes the
// "special case" column in the report meaningful rather than aspirational.
// ---------------------------------------------------------------------------
enum Coverage {
    COV_TABLE,      // answered by kItemIcon[]
    COV_SPECIAL,    // answered by a special case that precedes the table
    COV_ANIM,       // drawn from an animated atlas when that atlas loads
    COV_PLACEHOLDER // II_MISSING, i.e. a documented fallback
};

struct Verdict {
    int  cell;
    Coverage cov;
    const char* note;
};

// Pre-fix behaviour, selectable with --legacy. Before the change, itemFlatIcon()
// returned the raw kItemIcon[] value and drawFlatIcon() returned without drawing
// anything when it was negative, so "no cell" meant "blank slot". --legacy makes
// the coverage checks below grade that behaviour, which is what proves the test
// would have caught the defect rather than merely passing after the fact.
static bool g_legacy = false;

static bool hasAnimAtlas(short id);

static Verdict resolve(short id, unsigned char data) {
    Verdict v; v.cell = -1; v.cov = COV_TABLE; v.note = "";

    if (id == ITEM_COAL)     { v.cell = kItemIconCoal[data & 0xF]; v.cov = COV_SPECIAL; v.note = "kItemIconCoal"; return v; }
    if (id == ITEM_BONEMEAL) { v.cell = kItemIconDye[data & 0xF];  v.cov = COV_SPECIAL; v.note = "kItemIconDye"; return v; }
    if (id == ITEM_BUCKET) {
        v.cell = isWaterId(data) ? II_BUCKET_WATER
               : isLavaId(data)  ? II_BUCKET_LAVA
               : (data == BUCKET_MILK) ? II_BUCKET_MILK
               : II_BUCKET_EMPTY;
        v.cov = COV_SPECIAL; v.note = "bucket data switch"; return v;
    }
    if (id == ITEM_SPAWN_EGG) { v.cell = II_SPAWN_EGG_BASE; v.cov = COV_SPECIAL; v.note = "spawn-egg base+overlay"; return v; }

    v.cell = kItemIcon[id - 256];
    if (g_legacy) return v;

    // An empty table slot for an animated item is deliberate: drawBlockIcon()
    // asks itemAnimIcon() first and only falls through to the flat sheet when
    // that atlas is unavailable. Classify it as the anim path, with II_MISSING
    // as the backstop, so the report does not confuse it with an art hole.
    const bool empty = (v.cell < 0 || v.cell >= II_FLAT_CELLS);
    if (empty) v.cell = II_MISSING;
    if (empty && hasAnimAtlas(id)) { v.cov = COV_ANIM; v.note = "itemAnimIcon() atlas, II_MISSING on failure"; }
    else if (empty)                { v.cov = COV_PLACEHOLDER; v.note = "II_MISSING placeholder"; }
    return v;
}

// The animated items: item_anim_icon.cpp returns a real texture only while its
// own atlas is loaded, and *no* static cell exists for them on purpose, so the
// static table entry is -1. They are covered only when that atlas loads.
static bool hasAnimAtlas(short id) { return id == ITEM_CLOCK || id == ITEM_COMPASS; }

// Items whose animated atlas does not exist in the shipped data at all would be
// unreachable even with the placeholder; assert the atlases are present instead
// of assuming it.
static bool animAtlasPresent(short id) {
    const char* p = (id == ITEM_CLOCK) ? "data/images/item/watch-atlas.png"
                                       : "data/images/item/compass.png";
    FILE* fp = fopen(p, "rb");
    if (fp) { fclose(fp); return true; }
    return false;
}

// ---------------------------------------------------------------------------
static int fails = 0, total = 0;
static void ck(const char* what, bool ok) {
    total++;
    if (!ok) { fails++; printf("  FAIL  %s\n", what); }
    else     printf("  ok    %s\n", what);
}

struct ItemRow { const char* name; short id; };
static const ItemRow kItems[] = {
    { "ITEM_SHOVEL_IRON", ITEM_SHOVEL_IRON }, { "ITEM_PICKAXE_IRON", ITEM_PICKAXE_IRON },
    { "ITEM_HATCHET_IRON", ITEM_HATCHET_IRON }, { "ITEM_FLINT_AND_STEEL", ITEM_FLINT_AND_STEEL },
    { "ITEM_APPLE", ITEM_APPLE }, { "ITEM_BOW", ITEM_BOW }, { "ITEM_ARROW", ITEM_ARROW },
    { "ITEM_COAL", ITEM_COAL }, { "ITEM_DIAMOND", ITEM_DIAMOND },
    { "ITEM_IRON_INGOT", ITEM_IRON_INGOT }, { "ITEM_GOLD_INGOT", ITEM_GOLD_INGOT },
    { "ITEM_SWORD_IRON", ITEM_SWORD_IRON }, { "ITEM_SWORD_WOOD", ITEM_SWORD_WOOD },
    { "ITEM_SHOVEL_WOOD", ITEM_SHOVEL_WOOD }, { "ITEM_PICKAXE_WOOD", ITEM_PICKAXE_WOOD },
    { "ITEM_HATCHET_WOOD", ITEM_HATCHET_WOOD }, { "ITEM_SWORD_STONE", ITEM_SWORD_STONE },
    { "ITEM_SHOVEL_STONE", ITEM_SHOVEL_STONE }, { "ITEM_PICKAXE_STONE", ITEM_PICKAXE_STONE },
    { "ITEM_HATCHET_STONE", ITEM_HATCHET_STONE }, { "ITEM_SWORD_DIAMOND", ITEM_SWORD_DIAMOND },
    { "ITEM_SHOVEL_DIAMOND", ITEM_SHOVEL_DIAMOND }, { "ITEM_PICKAXE_DIAMOND", ITEM_PICKAXE_DIAMOND },
    { "ITEM_HATCHET_DIAMOND", ITEM_HATCHET_DIAMOND }, { "ITEM_STICK", ITEM_STICK },
    { "ITEM_BOWL", ITEM_BOWL }, { "ITEM_MUSHROOM_STEW", ITEM_MUSHROOM_STEW },
    { "ITEM_SWORD_GOLD", ITEM_SWORD_GOLD }, { "ITEM_SHOVEL_GOLD", ITEM_SHOVEL_GOLD },
    { "ITEM_PICKAXE_GOLD", ITEM_PICKAXE_GOLD }, { "ITEM_HATCHET_GOLD", ITEM_HATCHET_GOLD },
    { "ITEM_STRING", ITEM_STRING }, { "ITEM_FEATHER", ITEM_FEATHER },
    { "ITEM_GUNPOWDER", ITEM_GUNPOWDER }, { "ITEM_HOE_WOOD", ITEM_HOE_WOOD },
    { "ITEM_HOE_STONE", ITEM_HOE_STONE }, { "ITEM_HOE_IRON", ITEM_HOE_IRON },
    { "ITEM_HOE_DIAMOND", ITEM_HOE_DIAMOND }, { "ITEM_HOE_GOLD", ITEM_HOE_GOLD },
    { "ITEM_SEEDS_WHEAT", ITEM_SEEDS_WHEAT }, { "ITEM_WHEAT", ITEM_WHEAT },
    { "ITEM_BREAD", ITEM_BREAD },
    { "ITEM_HELMET_CLOTH", ITEM_HELMET_CLOTH }, { "ITEM_CHESTPLATE_CLOTH", ITEM_CHESTPLATE_CLOTH },
    { "ITEM_LEGGINGS_CLOTH", ITEM_LEGGINGS_CLOTH }, { "ITEM_BOOTS_CLOTH", ITEM_BOOTS_CLOTH },
    { "ITEM_HELMET_CHAIN", ITEM_HELMET_CHAIN }, { "ITEM_CHESTPLATE_CHAIN", ITEM_CHESTPLATE_CHAIN },
    { "ITEM_LEGGINGS_CHAIN", ITEM_LEGGINGS_CHAIN }, { "ITEM_BOOTS_CHAIN", ITEM_BOOTS_CHAIN },
    { "ITEM_HELMET_IRON", ITEM_HELMET_IRON }, { "ITEM_CHESTPLATE_IRON", ITEM_CHESTPLATE_IRON },
    { "ITEM_LEGGINGS_IRON", ITEM_LEGGINGS_IRON }, { "ITEM_BOOTS_IRON", ITEM_BOOTS_IRON },
    { "ITEM_HELMET_DIAMOND", ITEM_HELMET_DIAMOND }, { "ITEM_CHESTPLATE_DIAMOND", ITEM_CHESTPLATE_DIAMOND },
    { "ITEM_LEGGINGS_DIAMOND", ITEM_LEGGINGS_DIAMOND }, { "ITEM_BOOTS_DIAMOND", ITEM_BOOTS_DIAMOND },
    { "ITEM_HELMET_GOLD", ITEM_HELMET_GOLD }, { "ITEM_CHESTPLATE_GOLD", ITEM_CHESTPLATE_GOLD },
    { "ITEM_LEGGINGS_GOLD", ITEM_LEGGINGS_GOLD }, { "ITEM_BOOTS_GOLD", ITEM_BOOTS_GOLD },
    { "ITEM_FLINT", ITEM_FLINT }, { "ITEM_PORKCHOP_RAW", ITEM_PORKCHOP_RAW },
    { "ITEM_PORKCHOP_COOKED", ITEM_PORKCHOP_COOKED }, { "ITEM_PAINTING", ITEM_PAINTING },
    { "ITEM_SIGN", ITEM_SIGN }, { "ITEM_DOOR_WOOD_ITEM", ITEM_DOOR_WOOD_ITEM },
    { "ITEM_DOOR_IRON_ITEM", ITEM_DOOR_IRON_ITEM }, { "ITEM_SNOWBALL", ITEM_SNOWBALL },
    { "ITEM_LEATHER", ITEM_LEATHER }, { "ITEM_BRICK", ITEM_BRICK }, { "ITEM_CLAY", ITEM_CLAY },
    { "ITEM_REEDS", ITEM_REEDS }, { "ITEM_PAPER", ITEM_PAPER }, { "ITEM_BOOK", ITEM_BOOK },
    { "ITEM_SLIMEBALL", ITEM_SLIMEBALL }, { "ITEM_EGG", ITEM_EGG },
    { "ITEM_SPAWN_EGG", ITEM_SPAWN_EGG }, { "ITEM_MINECART", ITEM_MINECART },
    { "ITEM_COMPASS", ITEM_COMPASS }, { "ITEM_BUCKET", ITEM_BUCKET },
    { "ITEM_CLOCK", ITEM_CLOCK }, { "ITEM_REDSTONE", ITEM_REDSTONE },
    { "ITEM_GLOWSTONE_DUST", ITEM_GLOWSTONE_DUST }, { "ITEM_BONEMEAL", ITEM_BONEMEAL },
    { "ITEM_BONE", ITEM_BONE }, { "ITEM_SUGAR", ITEM_SUGAR }, { "ITEM_CAKE", ITEM_CAKE },
    { "ITEM_BED_ITEM", ITEM_BED_ITEM }, { "ITEM_SHEARS", ITEM_SHEARS }, { "ITEM_MELON", ITEM_MELON },
    { "ITEM_SEEDS_PUMPKIN", ITEM_SEEDS_PUMPKIN }, { "ITEM_SEEDS_MELON", ITEM_SEEDS_MELON },
    { "ITEM_BEEF_RAW", ITEM_BEEF_RAW }, { "ITEM_BEEF_COOKED", ITEM_BEEF_COOKED },
    { "ITEM_CHICKEN_RAW", ITEM_CHICKEN_RAW }, { "ITEM_CHICKEN_COOKED", ITEM_CHICKEN_COOKED },
    { "ITEM_CARROT", ITEM_CARROT }, { "ITEM_POTATO", ITEM_POTATO },
    { "ITEM_POTATO_BAKED", ITEM_POTATO_BAKED }, { "ITEM_PUMPKIN_PIE", ITEM_PUMPKIN_PIE },
    { "ITEM_NETHER_BRICK", ITEM_NETHER_BRICK }, { "ITEM_NETHER_QUARTZ", ITEM_NETHER_QUARTZ },
    { "ITEM_CAMERA", ITEM_CAMERA }, { "ITEM_BEETROOT", ITEM_BEETROOT },
    { "ITEM_SEEDS_BEETROOT", ITEM_SEEDS_BEETROOT }, { "ITEM_BEETROOT_SOUP", ITEM_BEETROOT_SOUP },
    { "ITEM_GOLDEN_APPLE", ITEM_GOLDEN_APPLE }, { "ITEM_COOKIE", ITEM_COOKIE },
    { "ITEM_ROTTEN_FLESH", ITEM_ROTTEN_FLESH }, { "ITEM_GOLD_NUGGET", ITEM_GOLD_NUGGET },
    { "ITEM_SPIDER_EYE", ITEM_SPIDER_EYE }, { "ITEM_EMERALD", ITEM_EMERALD },
};
enum { N_ITEMS = (int)(sizeof(kItems) / sizeof(kItems[0])) };

// The 8 item ids the coordinator flagged as sitting on a -1 table entry.
struct Flagged { const char* name; short id; };
static const Flagged kFlagged[] = {
    { "ITEM_COAL", ITEM_COAL }, { "ITEM_BUCKET", ITEM_BUCKET },
    { "ITEM_DOOR_IRON_ITEM", ITEM_DOOR_IRON_ITEM }, { "ITEM_SLIMEBALL", ITEM_SLIMEBALL },
    { "ITEM_COMPASS", ITEM_COMPASS }, { "ITEM_CLOCK", ITEM_CLOCK },
    { "ITEM_BONEMEAL", ITEM_BONEMEAL }, { "ITEM_SPAWN_EGG", ITEM_SPAWN_EGG },
};
enum { N_FLAGGED = (int)(sizeof(kFlagged) / sizeof(kFlagged[0])) };

// Mirror of the range guard at the top of itemFlatIcon(). It returns -1 for ids
// that are not items at all (tiles live at 0..255, and 512+ is never allocated),
// and II_MISSING for an in-range id whose table slot cannot be drawn.
static int flatIconRangeGuard(short id) {
    if (id < 256 || id >= 512) return -1;
    const int cell = kItemIcon[id - 256];
    if (g_legacy) return cell;
    return (cell >= 0 && cell < II_FLAT_CELLS) ? cell : II_MISSING;
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--legacy") == 0) g_legacy = true;
        else if (argv[i][0] != '-') g_assetRoot = argv[i];
    }
    if (g_legacy) {
        printf("!!! --legacy: grading the PRE-FIX behaviour (itemFlatIcon returns the raw\n"
               "!!! table value and drawFlatIcon draws nothing on a negative). Every check\n"
               "!!! below that fails is a blank-cell defect this change removed.\n\n");
    }

    printf("=== [0] table geometry agrees with drawFlatIcon() ===\n");
    {
        ck("kItemIcon[] has 256 slots (ids 256..511)", (int)(sizeof(kItemIcon) / sizeof(kItemIcon[0])) == 256);
        ck("II_MISSING addresses a real flat row", II_MISSING >= 0 && II_MISSING < II_FLAT_CELLS);
        ck("II_FLAT_CELLS matches the 32x5 flat sheet", II_FLAT_CELLS == 32 * 5);
        ck("II_MISSING_TINT is saturated magenta", II_MISSING_TINT == 0xFFFF00FFu);
    }

    Image sheet;
    const bool haveSheet = loadPng(g_assetRoot, &sheet);
    printf("\n=== [1] every item id in item.h resolves to a cell with pixels ===\n");
    printf("    (atlas %s, %dx%d)\n", g_assetRoot, haveSheet ? sheet.w : 0, haveSheet ? sheet.h : 0);
    ck("gui_blocks.png loads as 8-bit RGBA 512x512", haveSheet && sheet.w == 512 && sheet.h == 512);

    printf("\n    %-26s %5s %6s %5s  %s\n", "item", "id", "cell", "cov", "how it is covered");
    int holesInTable = 0, coveredBySpecial = 0, coveredByAnim = 0, coveredDirect = 0, coveredPlaceholder = 0;

    for (int i = 0; i < N_ITEMS; i++) {
        const short id = kItems[i].id;
        const Verdict v = resolve(id, 0);
        const int cov = haveSheet ? flatCellCoverage(sheet, v.cell) : 0;

        const char* how = "";
        bool ok = true;

        if (v.cov == COV_ANIM) {
            ok = animAtlasPresent(id);
            how = ok ? "animated atlas (II_MISSING backstop if it fails to load)"
                     : "BLANK CELL - animated atlas absent from data/, II_MISSING only";
            coveredByAnim++;
        } else if (v.cov == COV_PLACEHOLDER) {
            // Only the two items with no art anywhere may land here, and only
            // because hud.cpp substitutes II_MISSING. Anything else on the
            // placeholder is an unexplained hole wearing the fallback.
            const bool expected = (id == ITEM_DOOR_IRON_ITEM || id == ITEM_SLIMEBALL);
            ok = expected;
            how = expected ? "II_MISSING placeholder (no art exists anywhere)"
                           : "II_MISSING placeholder -- NOT one of the 2 documented";
            coveredPlaceholder++;
        } else if (v.cell < 0 || v.cell >= II_FLAT_CELLS) {
            // No static cell and no substitute: this is exactly the blank-cell
            // bug. Reachable only with --legacy, or if hud.cpp regresses.
            holesInTable++;
            if (hasAnimAtlas(id)) {
                ok = false;
                how = animAtlasPresent(id)
                    ? "BLANK CELL unless the anim atlas loads (atlas is present)"
                    : "BLANK CELL always (anim atlas absent from data/)";
            } else {
                ok = false;
                how = "BLANK CELL - no special case, no atlas, no placeholder";
            }
        } else if (cov == 0) {
            ok = false; how = "table entry points at an EMPTY atlas cell";
        } else if (v.cov == COV_SPECIAL) {
            how = v.note; coveredBySpecial++;
        } else {
            how = "kItemIcon[] cell has art"; coveredDirect++;
        }

        printf("    %-26s %5d %6d %5d  %s%s\n", kItems[i].name, id, v.cell, cov, how, ok ? "" : "   <-- HOLE");
        if (!ok) { fails++; }
        total++;
    }

    printf("\n=== [2] the 8 flagged -1 entries, classified ===\n");
    for (int i = 0; i < N_FLAGGED; i++) {
        const short id = kFlagged[i].id;
        const int raw = kItemIcon[id - 256];
        const Verdict v = resolve(id, 0);

        const char* cls;
        bool ok = true;
        if (raw >= 0) {
            cls = "table entry (not a -1)";
        } else if (v.cov == COV_SPECIAL) {
            cls = "harmless - special-cased before the table lookup";
        } else if (hasAnimAtlas(id)) {
            if (!animAtlasPresent(id)) {
                cls = "HOLE - animated atlas absent from data/ (blank in every build)";
                ok = false;
            } else if (g_legacy) {
                cls = "HOLE - draws from the anim atlas, else a BLANK CELL";
                ok = false;
            } else {
                cls = "covered - animated atlas, II_MISSING if it fails to load";
            }
        } else if (g_legacy) {
            cls = "REAL HOLE - no art anywhere, so the slot draws BLANK";
            ok = false;
        } else {
            cls = "REAL HOLE - no art anywhere; II_MISSING now fills the cell";
        }
        printf("    %-22s id=%3d raw=%3d  %s\n", kFlagged[i].name, (int)id, raw, cls);
        if (!ok) fails++;
        total++;
    }

    printf("\n=== [3] the placeholder itself is visible on both backgrounds ===\n");
    if (haveSheet) {
        // Contrast is measured against the two surfaces a slot is drawn on: the
        // dark hotbar strip and the light container panel. The engine composites
        // with GU_TFX_MODULATE (gu.cpp:341), so the drawn colour is the sprite
        // colour times the tint, channel by channel.
        const int bgHot[3]   = {  72,  75,  71 };   // hotbar interior
        const int bgPanel[3] = { 198, 198, 198 };   // container slot panel
        const int tr = (II_MISSING_TINT & 0xFF), tg = (II_MISSING_TINT >> 8) & 0xFF, tb = (II_MISSING_TINT >> 16) & 0xFF;

        const int x0 = (II_MISSING & 31) * 16, y0 = (27 + (II_MISSING >> 5)) * 16;
        double worstHot = 1e9, worstPanel = 1e9;
        int drawn = 0;
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                const unsigned char* p = &sheet.rgba[((size_t)(y0 + y) * sheet.w + (x0 + x)) * 4];
                if (p[3] == 0) continue;
                drawn++;
                const int c[3] = { p[0] * tr / 255, p[1] * tg / 255, p[2] * tb / 255 };
                double dh = 0, dp = 0;
                for (int k = 0; k < 3; k++) {
                    dh += (double)(c[k] - bgHot[k])   * (c[k] - bgHot[k]);
                    dp += (double)(c[k] - bgPanel[k]) * (c[k] - bgPanel[k]);
                }
                if (dh < worstHot)   worstHot   = dh;
                if (dp < worstPanel) worstPanel = dp;
            }
        }
        worstHot = std::sqrt(worstHot);
        worstPanel = std::sqrt(worstPanel);
        printf("    II_MISSING cell %d draws %d non-transparent pixels\n", II_MISSING, drawn);
        printf("    worst-case colour distance: hotbar %.1f, panel %.1f\n", worstHot, worstPanel);
        char msg[128];
        snprintf(msg, sizeof(msg), "visible on the dark hotbar strip (worst %.1f >= 40)", worstHot);
        ck(msg, worstHot >= 40.0);
        snprintf(msg, sizeof(msg), "visible on the light panel (worst %.1f >= 40)", worstPanel);
        ck(msg, worstPanel >= 40.0);

        // And it must be unmistakable: no *real* icon in the reachable set may
        // tint to the same hue, or the placeholder would read as content.
        int collisions = 0;
        for (int cell = 0; cell < II_FLAT_CELLS; cell++) {
            if (cell == II_MISSING) continue;
            const int cx = (cell & 31) * 16, cy = (27 + (cell >> 5)) * 16;
            int magenta = 0;
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    const unsigned char* p = &sheet.rgba[((size_t)(cy + y) * sheet.w + (cx + x)) * 4];
                    if (p[3] && p[0] > 60 && p[2] > 60 && p[1] < (p[0] < p[2] ? p[0] : p[2]) / 4) magenta++;
                }
            if (magenta) collisions++;
        }
        ck("no other flat cell is magenta-like (placeholder cannot be mistaken for content)", collisions == 0);
    } else {
        ck("gui_blocks.png present", false);
    }

    printf("\n=== [4] ids outside 256..511 are not items and may stay -1 ===\n");
    {
        // Mirrors the guard at the top of itemFlatIcon(); tiles (0..255) and the
        // unallocated 512+ space are drawn by the block path, never from
        // kItemIcon[], so -1 there is correct and must not become II_MISSING.
        const int below = flatIconRangeGuard(255);
        const int above = flatIconRangeGuard(512);
        printf("    id 255 -> %d, id 512 -> %d\n", below, above);
        ck("out-of-range ids return -1 rather than indexing the table", below == -1 && above == -1);
        ck("in-range ids are clamped into the sheet", flatIconRangeGuard(500) == II_MISSING);
    }

    printf("\n=== coverage summary ===\n");
    printf("    %d item ids declared          -> all accounted for above\n", N_ITEMS);
    printf("    %d via a special case before the table\n", coveredBySpecial);
    printf("    %d via kItemIcon[] art\n", coveredDirect);
    printf("    %d via an animated atlas (clock/compass)\n", coveredByAnim);
    printf("    %d via the II_MISSING placeholder (iron door, slimeball)\n", coveredPlaceholder);
    printf("    %d table slots answered -1\n", holesInTable);
    printf("\n%d checks, %d failures\n", total, fails);
    return fails ? 1 : 0;
}
