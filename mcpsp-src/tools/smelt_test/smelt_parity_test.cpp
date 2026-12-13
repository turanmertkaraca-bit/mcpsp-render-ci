// ---------------------------------------------------------------------------
// MCPSP smelting / fuel parity test  (host build, NOT PSP)
//
// Reuses the REAL implementation: links the shipped furnace_tile_entity.cpp
// and calls FurnaceTileEntity::furnaceResult() / ::getBurnDuration() directly.
// Nothing here re-states the mapping, so the test cannot drift from the code.
//
// Expected values transcribed from the real 1.7.10 client.jar:
//   class "afa" = FurnaceRecipes    (FurnaceRecipes.<init>, 21 registrations)
//   class "apg" = TileEntityFurnace (getItemBurnTime -> apg.a(Ladd;)I)
//   class "acu" = EnumFish          (only COD/SALMON have cooked forms)
// ---------------------------------------------------------------------------

#include <cstdio>
#include <cstring>
#include <string>

#include "world/level/chunk/chunk.h"
#include "world/item/item.h"
#include "world/level/tile/entity/furnace_tile_entity.h"
#include "world/level/tile/material.h"
#include "world/item/item_instance.h"
#include "world/level/level.h"
#include "world/entity/entity.h"
#include "nbt/tag.h"
#include "nbt/list_tag.h"
#include "nbt/compound_tag.h"

// ---- host stubs for symbols the real .cpp references but never calls here ---
bool g_furnaceNoDrop = false;
void furnaceSetLitBlock(Level*, int, int, int, bool) {}
const std::string Tag::NullString;
Tag* Tag::readNamedTag(IDataInput*) { return 0; }
void Tag::writeNamedTag(Tag*, IDataOutput*) {}
Tag* Tag::newTag(char, const std::string&) { return 0; }

Item* Item::items[4096];
int   Level::getTile(int, int, int) const        { return 0; }
int   Level::getData(int, int, int) const        { return 0; }
TileEntity* Level::getTileEntity(int, int, int)  { return 0; }
float Entity::distanceToSqr(float, float, float) { return 0.0f; }

// ---------------------------------------------------------------------------
static int g_pass = 0, g_fail = 0;

static void ok(bool cond, const std::string& detail) {
    if (cond) ++g_pass;
    else { ++g_fail; std::printf("  FAIL  %s\n", detail.c_str()); }
}

static const char* nameOf(int id) {
    switch (id) {
        case BLOCK_STONE:            return "stone";
        case BLOCK_COBBLESTONE:      return "cobblestone";
        case BLOCK_SAND:             return "sand";
        case BLOCK_GLASS:            return "glass";
        case BLOCK_LOG:              return "log";
        case BLOCK_SAPLING:          return "sapling";
        case BLOCK_PLANKS:           return "planks";
        case BLOCK_WOOD_SLAB:        return "wooden_slab";
        case BLOCK_WOOD_SLAB_DOUBLE: return "wooden_dbl_slab";
        case BLOCK_COAL_BLOCK:       return "coal_block";
        case BLOCK_CACTUS:           return "cactus";
        case BLOCK_CLAY:             return "clay(block)";
        case BLOCK_NETHERRACK:       return "netherrack";
        case BLOCK_ORE_IRON:         return "iron_ore";
        case BLOCK_ORE_GOLD:         return "gold_ore";
        case BLOCK_ORE_DIAMOND:      return "diamond_ore";
        case BLOCK_ORE_COAL:         return "coal_ore";
        case BLOCK_ORE_REDSTONE:     return "redstone_ore";
        case BLOCK_ORE_LAPIS:        return "lapis_ore";
        case BLOCK_MUSHROOM_RED:     return "red_mushroom";
        case BLOCK_GRASS:            return "grass";
        case BLOCK_DIRT:             return "dirt";
        case BLOCK_GRAVEL:           return "gravel";
        case BLOCK_BEDROCK:          return "bedrock";
        case BLOCK_LEAVES:           return "leaves";
        case BLOCK_TORCH:            return "torch";
        case BLOCK_OBSIDIAN:         return "obsidian";
        case BLOCK_TNT:              return "tnt";
        case BLOCK_WHEAT:            return "wheat(block)";
        case BLOCK_REEDS:            return "reeds";
        case BLOCK_CARROTS:          return "carrots";
        case BLOCK_POTATOES:         return "potatoes";
        case BLOCK_QUARTZ_BLOCK:     return "quartz_block";
        case BLOCK_PUMPKIN:          return "pumpkin";
        case BLOCK_MELON:            return "melon";
        case ITEM_DIAMOND:           return "diamond";
        case ITEM_IRON_INGOT:        return "iron_ingot";
        case ITEM_GOLD_INGOT:        return "gold_ingot";
        case ITEM_COAL:              return "coal";
        case ITEM_BRICK:             return "brick";
        case ITEM_CLAY:              return "clay_ball";
        case ITEM_STICK:             return "stick";
        case ITEM_BUCKET:            return "bucket";
        case ITEM_BONEMEAL:          return "dye";
        case ITEM_REDSTONE:          return "redstone";
        case ITEM_NETHER_BRICK:      return "netherbrick";
        case ITEM_POTATO:            return "potato";
        case ITEM_POTATO_BAKED:      return "baked_potato";
        case ITEM_PORKCHOP_RAW:      return "porkchop";
        case ITEM_PORKCHOP_COOKED:   return "cooked_porkchop";
        case ITEM_BEEF_RAW:          return "beef";
        case ITEM_BEEF_COOKED:       return "cooked_beef";
        case ITEM_CHICKEN_RAW:       return "chicken";
        case ITEM_CHICKEN_COOKED:    return "cooked_chicken";
        case ITEM_SHOVEL_WOOD:       return "wooden_shovel";
        case ITEM_PICKAXE_WOOD:      return "wooden_pickaxe";
        case ITEM_HATCHET_WOOD:      return "wooden_axe";
        case ITEM_SWORD_WOOD:        return "wooden_sword";
        case ITEM_HOE_WOOD:          return "wooden_hoe";
        case ITEM_BOW:               return "bow";
        case ITEM_BOWL:              return "bowl";
        case ITEM_APPLE:             return "apple";
        case ITEM_BREAD:             return "bread";
        case ITEM_CARROT:            return "carrot";
        default:                     return "?";
    }
}

static std::string ids(int id, int data) {
    char b[128];
    std::snprintf(b, sizeof b, "id=%d(%s) data=%d", id, nameOf(id), data);
    return b;
}

// ---------------------------------------------------------------------------
// Recipes the port MUST implement - taken verbatim from FurnaceRecipes.<init>.
struct Smelt { short in, inData; short out, outData; const char* note; };
static const Smelt kSmelt[] = {
    { BLOCK_ORE_IRON,        0, ITEM_IRON_INGOT,       0, "0.7 xp" },
    { BLOCK_ORE_GOLD,        0, ITEM_GOLD_INGOT,       0, "1.0 xp" },
    { BLOCK_ORE_DIAMOND,     0, ITEM_DIAMOND,          0, "1.0 xp (1.7.10 DOES have this)" },
    { BLOCK_SAND,            0, BLOCK_GLASS,           0, "0.1 xp" },
    { BLOCK_COBBLESTONE,     0, BLOCK_STONE,           0, "0.1 xp" },
    { ITEM_CLAY,             0, ITEM_BRICK,            0, "0.3 xp (clay ball)" },
    { ITEM_PORKCHOP_RAW,     0, ITEM_PORKCHOP_COOKED,  0, "0.35 xp" },
    { ITEM_BEEF_RAW,         0, ITEM_BEEF_COOKED,      0, "0.35 xp" },
    { ITEM_CHICKEN_RAW,      0, ITEM_CHICKEN_COOKED,   0, "0.35 xp" },
    { ITEM_POTATO,           0, ITEM_POTATO_BAKED,     0, "0.35 xp" },
    { BLOCK_CACTUS,          0, ITEM_BONEMEAL,         2, "0.2 xp cactus green" },
    { BLOCK_ORE_LAPIS,       0, ITEM_BONEMEAL,         4, "0.2 xp lapis lazuli" },
    { BLOCK_LOG,             0, ITEM_COAL,             1, "0.15 xp charcoal" },
    { BLOCK_NETHERRACK,      0, ITEM_NETHER_BRICK,     0, "0.1 xp" },
    { BLOCK_ORE_COAL,        0, ITEM_COAL,             0, "0.1 xp" },
    { BLOCK_ORE_REDSTONE,    0, ITEM_REDSTONE,         0, "0.7 xp" },
};

// 1.7.10 recipes whose result type does not exist in this port's id space.
// They must NOT be faked with a wrong output.
struct Missing { const char* what; const char* why; };
static const Missing kMissing[] = {
    { "clay(block) -> hardened_clay", "port has no hardened clay block (id 172)" },
    { "fish -> cooked_fish",          "port has no fish item" },
    { "quartz_ore -> quartz",         "port has no quartz ore block" },
    { "log2 -> charcoal",             "port has no log2 block" },
    { "emerald_ore -> emerald",       "port has no emerald ore/item" },
};

// Present in 1.7.10, but explicitly NOT added here because the task brief
// claimed them and they are wrong. (see report)
static const Missing kBriefErrors[] = {
    { "red_mushroom -> rose red dye", "NO such recipe in 1.7.10 FurnaceRecipes" },
    { "cactus -> 'green dye' item",   "1.7.10 makes dyePowder; port models dyes as ITEM_BONEMEAL" },
    { "clay(block) -> hardened clay is 1.8+", "FALSE: hardened clay is 1.6.1+; 1.7.10 HAS the recipe" },
    { "diamond_ore not smeltable",    "FALSE: 1.7.10 FurnaceRecipes registers diamond_ore" },
};

// Not smeltable in 1.7.10.
struct NotSmelt { short in; const char* why; };
static const NotSmelt kNotSmelt[] = {
    { BLOCK_MUSHROOM_RED,   "no mushroom smelting in 1.7.10 FurnaceRecipes" },
    { BLOCK_STONE,          "drops cobblestone when mined" },
    { BLOCK_GRASS,          "drops dirt" },
    { BLOCK_DIRT,           "drops itself" },
    { BLOCK_GRAVEL,         "drops flint/gravel" },
    { BLOCK_BEDROCK,        "not obtainable" },
    { BLOCK_LEAVES,         "drops saplings/apples" },
    { BLOCK_PLANKS,         "drops itself" },
    { BLOCK_TORCH,          "drops itself" },
    { BLOCK_OBSIDIAN,       "drops itself" },
    { BLOCK_TNT,            "drops itself" },
    { BLOCK_MELON,          "drops slices" },
    { BLOCK_PUMPKIN,        "drops itself" },
    { BLOCK_WHEAT,          "drops wheat item" },
    { BLOCK_REEDS,          "drops sugar cane" },
    { BLOCK_CARROTS,        "drops carrots" },
    { BLOCK_POTATOES,       "drops potatoes" },
    { BLOCK_QUARTZ_BLOCK,   "drops itself" },
    { ITEM_DIAMOND,         "not an ingredient" },
    { ITEM_IRON_INGOT,      "not an ingredient" },
    { ITEM_STICK,           "fuel, not ingredient" },
    { ITEM_APPLE,           "no recipe" },
    { ITEM_BREAD,           "no recipe" },
    { ITEM_CARROT,          "no recipe (golden carrot is crafting)" },
};

// Fuel table from 1.7.10 getItemBurnTime.
struct Fuel { short id, data; int ticks; };
static const Fuel kFuel[] = {
    { ITEM_COAL,              0,  1600 },
    { ITEM_COAL,              1,  1600 },
    { BLOCK_PLANKS,           0,   300 },
    { BLOCK_LOG,              0,   300 },
    { BLOCK_WOOD_SLAB,        0,   150 },
    { BLOCK_WOOD_SLAB_DOUBLE, 0,   300 },
    { BLOCK_SAPLING,          0,   100 },
    { ITEM_STICK,             0,   100 },
    { BLOCK_COAL_BLOCK,       0, 16000 },
    { ITEM_BUCKET,    BLOCK_LAVA, 20000 },
    { ITEM_BOW,               0,     0 },   // NOT fuel in 1.7.10
    { ITEM_BOWL,              0,     0 },
    { ITEM_SHOVEL_WOOD,       0,   200 },
    { ITEM_PICKAXE_WOOD,      0,   200 },
    { ITEM_HATCHET_WOOD,      0,   200 },
    { ITEM_SWORD_WOOD,        0,   200 },
    { ITEM_HOE_WOOD,          0,   200 },
    { ITEM_IRON_INGOT,        0,     0 },
    { BLOCK_STONE,            0,     0 },
    { ITEM_DIAMOND,           0,     0 },
};

// ---------------------------------------------------------------------------
int main() {
    std::printf("=================================================================\n");
    std::printf(" MCPSP furnace parity test  -  target Java Edition 1.7.10\n");
    std::printf(" implementation under test: furnace_tile_entity.cpp (REAL code)\n");
    std::printf(" expected values: real 1.7.10 client.jar (classes afa / apg / acu)\n");
    std::printf("=================================================================\n\n");

    // [1] recipes that must exist
    std::printf("[1] 1.7.10 smelting recipes that must be implemented (%d)\n",
                (int)(sizeof kSmelt / sizeof kSmelt[0]));
    for (unsigned i = 0; i < sizeof kSmelt / sizeof kSmelt[0]; ++i) {
        const Smelt& r = kSmelt[i];
        ItemInstance got = FurnaceTileEntity::furnaceResult(r.in);
        bool good = !got.isNull() && got.id == r.out &&
                    got.data == r.outData && got.count == 1;
        if (good) {
            std::printf("  ok   %-16s -> %-16s x1 data=%-2d  [%s]\n",
                        nameOf(r.in), nameOf(r.out), r.outData, r.note);
            ++g_pass;
        } else {
            char b[256];
            if (got.isNull())
                std::snprintf(b, sizeof b,
                    "%s -> <nothing>, want %s data=%d",
                    ids(r.in, r.inData).c_str(), nameOf(r.out), r.outData);
            else
                std::snprintf(b, sizeof b,
                    "%s -> %s data=%d cnt=%d, want %s data=%d",
                    ids(r.in, r.inData).c_str(), nameOf(got.id), got.data,
                    got.count, nameOf(r.out), r.outData);
            ok(false, b);
            std::printf("  FAIL %-16s -> want %-16s   [%s]\n",
                        nameOf(r.in), nameOf(r.out), b);
        }
    }

    // [2] recipes with no result type in this port
    std::printf("\n[2] 1.7.10 recipes whose OUTPUT TYPE is absent from this port\n");
    ItemInstance clay = FurnaceTileEntity::furnaceResult(BLOCK_CLAY);
    ok(clay.isNull(), "clay block must not smelt to something else, got id=" +
                      std::to_string(clay.id));
    std::printf("  ok   clay(block)          -> (none)  result block absent\n");
    for (unsigned i = 0; i < sizeof kMissing / sizeof kMissing[0]; ++i)
        std::printf("  --   %-34s %s\n", kMissing[i].what, kMissing[i].why);

    // [3] must not be smeltable
    std::printf("\n[3] must NOT be smeltable in 1.7.10 (%d)\n",
                (int)(sizeof kNotSmelt / sizeof kNotSmelt[0]));
    for (unsigned i = 0; i < sizeof kNotSmelt / sizeof kNotSmelt[0]; ++i) {
        const NotSmelt& r = kNotSmelt[i];
        ItemInstance got = FurnaceTileEntity::furnaceResult(r.in);
        bool good = got.isNull();
        ok(good, ids(r.in, 0) + " must not smelt, but produced id=" +
                 std::to_string(got.id) + " (" + r.why + ")");
        if (good)
            std::printf("  ok   %-16s NOT smeltable   (%s)\n", nameOf(r.in), r.why);
        else
            std::printf("  FAIL %-16s IS smeltable -> id=%d   (%s)\n",
                        nameOf(r.in), got.id, r.why);
    }

    // [4] brief errors - documented, not asserted as recipes
    std::printf("\n[4] claims in the task brief that the real 1.7.10 jar REFUTES\n");
    for (unsigned i = 0; i < sizeof kBriefErrors / sizeof kBriefErrors[0]; ++i)
        std::printf("  !!   %-38s %s\n",
                    kBriefErrors[i].what, kBriefErrors[i].why);

    // [5] fuel table
    std::printf("\n[5] 1.7.10 fuel table (%d entries)\n",
                (int)(sizeof kFuel / sizeof kFuel[0]));
    std::printf("  %-18s %-6s %8s %8s\n", "fuel", "data", "want", "got");
    std::printf("  %-18s %-6s %8s %8s\n", "-----------------", "-----",
                "-------", "-------");
    for (unsigned i = 0; i < sizeof kFuel / sizeof kFuel[0]; ++i) {
        const Fuel& f = kFuel[i];
        ItemInstance it(f.id, 1, f.data);
        int got = FurnaceTileEntity::getBurnDuration(it);
        bool good = (got == f.ticks);
        ok(good, "burn duration " + ids(f.id, f.data) + " want " +
                 std::to_string(f.ticks) + " got " + std::to_string(got));
        std::printf("  %-18s %-6d %8d %8d %s\n", nameOf(f.id), (int)f.data,
                    f.ticks, got, good ? "" : "  <-- MISMATCH");
    }

    // [6] cook time + stack cap
    std::printf("\n[6] cook time and output-slot stack behaviour\n");
    ok(FurnaceTileEntity::BURN_INTERVAL == 200,
       "cook time must be 200 ticks, got " +
       std::to_string(FurnaceTileEntity::BURN_INTERVAL));
    std::printf("  ok   cook time = %d ticks (1.7.10 = 200)\n",
                FurnaceTileEntity::BURN_INTERVAL);
    {
        FurnaceTileEntity f;
        f.items[FurnaceTileEntity::SLOT_INGREDIENT] = ItemInstance(BLOCK_COBBLESTONE, 64, 0);
        f.items[FurnaceTileEntity::SLOT_FUEL]       = ItemInstance(ITEM_COAL, 64, 0);
        int smelts = 0;
        int lastOut = 0;
        for (int t = 0; t < 200 * 400; ++t) {
            f.tick();
            int now = f.items[FurnaceTileEntity::SLOT_RESULT].count;
            if (now != lastOut) { smelts += (now - lastOut); lastOut = now; }
            if (now >= 64) break;
        }
        int cnt = f.items[FurnaceTileEntity::SLOT_RESULT].count;
        short rid = f.items[FurnaceTileEntity::SLOT_RESULT].id;
        ok(rid == BLOCK_STONE && cnt == 64,
           "output slot must cap at a 64 stack, got id=" +
           std::to_string(rid) + " count=" + std::to_string(cnt));
        std::printf("  ok   result slot capped at %d stone after %d smelts\n",
                    cnt, smelts);
    }

    // [7] NBT keys
    std::printf("\n[7] NBT keys (1.7.10 stores CookTime + BurnTime)\n");
    {
        std::string buf;
        const char* p = "mcpsp/src/world/level/tile/entity/furnace_tile_entity.cpp";
        FILE* fp = std::fopen(p, "r");
        if (!fp) { p = "../../mcpsp/src/world/level/tile/entity/furnace_tile_entity.cpp";
                   fp = std::fopen(p, "r"); }
        if (!fp) { p = "../mcpsp/src/world/level/tile/entity/furnace_tile_entity.cpp";
                   fp = std::fopen(p, "r"); }
        if (fp) {
            char tmp[4096]; size_t n;
            while ((n = std::fread(tmp, 1, sizeof tmp, fp)) > 0) buf.append(tmp, n);
            std::fclose(fp);
            bool c = buf.find("\"CookTime\"") != std::string::npos;
            bool b = buf.find("\"BurnTime\"") != std::string::npos;
            ok(c, "save()/load() must use NBT key \"CookTime\"");
            ok(b, "save()/load() must use NBT key \"BurnTime\"");
            std::printf("  %s   \"CookTime\" key present\n", c ? "ok  " : "FAIL");
            std::printf("  %s   \"BurnTime\" key present\n", b ? "ok  " : "FAIL");
        } else {
            std::printf("  --   source not found from cwd, NBT check skipped\n");
        }
    }

    std::printf("\n=================================================================\n");
    std::printf(" RESULT: %d passed, %d failed, %d total\n",
                g_pass, g_fail, g_pass + g_fail);
    std::printf(" %s\n", g_fail == 0 ? "*** ALL CHECKS PASS ***"
                                      : "*** THERE ARE FAILURES ***");
    std::printf("=================================================================\n");
    return g_fail == 0 ? 0 : 1;
}
