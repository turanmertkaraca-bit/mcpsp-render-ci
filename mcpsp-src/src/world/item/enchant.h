#ifndef MCPSP_WORLD_ITEM_ENCHANT_H
#define MCPSP_WORLD_ITEM_ENCHANT_H

#include <cstdio>

enum EnchantId {
    ENCH_NONE         = 0,
    ENCH_PROTECTION   = 1, // Armor (max IV)
    ENCH_FEATHER_FALL = 2, // Boots (max IV)
    ENCH_SHARPNESS    = 3, // Swords/Axes (max V)
    ENCH_KNOCKBACK    = 4, // Swords (max II)
    ENCH_EFFICIENCY   = 5, // Pickaxe/Shovel/Axe (max V)
    ENCH_UNBREAKING   = 6, // Tools/Weapons/Armor/Bow (max III)
    ENCH_FORTUNE      = 7, // Pickaxe (max III)
    ENCH_POWER        = 8, // Bow (max V)
    ENCH_COUNT        = 9
};

enum EnchantCat {
    ECAT_NONE = 0,
    ECAT_SWORD,
    ECAT_PICKAXE,
    ECAT_DIGGER,   // Shovel / Axe
    ECAT_BOW,
    ECAT_ARMOR,
    ECAT_BOOTS
};

// Packed 16-bit enchantment payload (up to 2 enchantments per ItemInstance):
//   bits  0..3 : primary EnchantId
//   bits  4..7 : primary level (1..5)
//   bits  8..11: secondary EnchantId
//   bits 12..15: secondary level (1..5)
static inline int enchGetPrimaryId(unsigned short e)   { return (int)(e & 0x0Fu); }
static inline int enchGetPrimaryLvl(unsigned short e)  { return (int)((e >> 4) & 0x0Fu); }
static inline int enchGetSecondaryId(unsigned short e) { return (int)((e >> 8) & 0x0Fu); }
static inline int enchGetSecondaryLvl(unsigned short e){ return (int)((e >> 12) & 0x0Fu); }

static inline int enchGetLevel(unsigned short ench, int enchId) {
    if (!ench || enchId <= 0) return 0;
    int best = 0;
    if (enchGetPrimaryId(ench) == enchId) {
        int l = enchGetPrimaryLvl(ench);
        if (l > best) best = l;
    }
    if (enchGetSecondaryId(ench) == enchId) {
        int l = enchGetSecondaryLvl(ench);
        if (l > best) best = l;
    }
    return best;
}

static inline unsigned short enchPack(int id1, int lvl1, int id2 = 0, int lvl2 = 0) {
    if (id1 <= 0 || lvl1 <= 0) { id1 = 0; lvl1 = 0; }
    if (id2 <= 0 || lvl2 <= 0 || id2 == id1) { id2 = 0; lvl2 = 0; }
    if (lvl1 > 5) lvl1 = 5;
    if (lvl2 > 5) lvl2 = 5;
    return (unsigned short)((id1 & 0xF) | ((lvl1 & 0xF) << 4) |
                            ((id2 & 0xF) << 8) | ((lvl2 & 0xF) << 12));
}

static inline const char* enchName(int enchId) {
    switch (enchId) {
        case ENCH_PROTECTION:   return "Protection";
        case ENCH_FEATHER_FALL: return "Feather Falling";
        case ENCH_SHARPNESS:    return "Sharpness";
        case ENCH_KNOCKBACK:    return "Knockback";
        case ENCH_EFFICIENCY:   return "Efficiency";
        case ENCH_UNBREAKING:   return "Unbreaking";
        case ENCH_FORTUNE:      return "Fortune";
        case ENCH_POWER:        return "Power";
        default:                return "";
    }
}

static inline const char* enchRoman(int lvl) {
    switch (lvl) {
        case 1: return "I";
        case 2: return "II";
        case 3: return "III";
        case 4: return "IV";
        case 5: return "V";
        default: return "";
    }
}

static inline void enchFormatTooltip(unsigned short ench, char* out, int outSz) {
    if (!out || outSz <= 0) return;
    out[0] = 0;
    int id1 = enchGetPrimaryId(ench), l1 = enchGetPrimaryLvl(ench);
    int id2 = enchGetSecondaryId(ench), l2 = enchGetSecondaryLvl(ench);
    if (id1 > 0 && l1 > 0) {
        if (id2 > 0 && l2 > 0)
            snprintf(out, (size_t)outSz, "%s %s, %s %s", enchName(id1), enchRoman(l1), enchName(id2), enchRoman(l2));
        else
            snprintf(out, (size_t)outSz, "%s %s", enchName(id1), enchRoman(l1));
    }
}

static inline int enchCategoryForItem(int itemId) {
    switch (itemId) {
        case 267: case 268: case 272: case 276: case 283: // Swords
            return ECAT_SWORD;
        case 257: case 270: case 274: case 278: case 285: // Pickaxes
            return ECAT_PICKAXE;
        case 256: case 258: case 269: case 271: case 273: case 275:
        case 277: case 279: case 284: case 286:           // Shovels & Axes
            return ECAT_DIGGER;
        case 261:                                         // Bow
            return ECAT_BOW;
        case 301: case 305: case 309: case 313: case 317: // Boots
            return ECAT_BOOTS;
        case 298: case 299: case 300:
        case 302: case 303: case 304:
        case 306: case 307: case 308:
        case 310: case 311: case 312:
        case 314: case 315: case 316:                     // Helmets / Chest / Legs
            return ECAT_ARMOR;
        default:
            return ECAT_NONE;
    }
}

// Roll one of 3 enchantment tiers (tier 0 = low, 1 = mid, 2 = high) for an item.
// bookshelves in [0..15] scales the cost and power just like Java 1.7.10.
static inline bool enchRollOption(
    int itemId, int tier, int bookshelves, unsigned int tableSeed,
    int* outCost, unsigned short* outEnch)
{
    int cat = enchCategoryForItem(itemId);
    if (cat == ECAT_NONE) return false;
    if (bookshelves < 0) bookshelves = 0;
    if (bookshelves > 15) bookshelves = 15;

    unsigned int h = tableSeed ^ (unsigned int)(itemId * 2654435761u) ^ (unsigned int)((tier + 1) * 2246822519u);
    h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13;

    int base = 1 + (int)(h % 6u) + (bookshelves >> 1) + (bookshelves > 0 ? (int)((h >> 4) % (unsigned int)(bookshelves + 1)) : 0);
    int cost;
    if (tier == 0)      cost = (base / 3) > 1 ? (base / 3) : 1;
    else if (tier == 1) cost = (base * 2) / 3 + 1;
    else                cost = (base > bookshelves * 2) ? base : (bookshelves * 2);
    if (cost < 1) cost = 1;
    if (cost > 30) cost = 30;
    if (tier == 1 && cost < 4) cost = 4;
    if (tier == 2 && cost < 8) cost = 8;

    int id1 = ENCH_UNBREAKING, lvl1 = 1, id2 = 0, lvl2 = 0;
    int sel = (int)((h >> 8) % 100u);
    int pwr = (cost >= 24) ? 4 : (cost >= 16) ? 3 : (cost >= 9) ? 2 : 1;

    switch (cat) {
        case ECAT_SWORD:
            if (sel < 55)      { id1 = ENCH_SHARPNESS; lvl1 = (cost >= 28) ? 5 : pwr; }
            else if (sel < 80) { id1 = ENCH_KNOCKBACK; lvl1 = (cost >= 15) ? 2 : 1; }
            else               { id1 = ENCH_UNBREAKING; lvl1 = (pwr > 3) ? 3 : pwr; }
            if (cost >= 18 && ((h >> 16) % 3u) == 0) {
                id2 = (id1 == ENCH_UNBREAKING) ? ENCH_SHARPNESS : ENCH_UNBREAKING;
                lvl2 = (cost >= 26) ? 3 : 2;
            }
            break;
        case ECAT_PICKAXE:
            if (sel < 45)      { id1 = ENCH_EFFICIENCY; lvl1 = (cost >= 28) ? 5 : pwr; }
            else if (sel < 78) { id1 = ENCH_FORTUNE;    lvl1 = (pwr > 3) ? 3 : pwr; }
            else               { id1 = ENCH_UNBREAKING; lvl1 = (pwr > 3) ? 3 : pwr; }
            if (cost >= 16 && ((h >> 16) % 3u) != 2) {
                id2 = (id1 == ENCH_UNBREAKING) ? ENCH_EFFICIENCY : ENCH_UNBREAKING;
                lvl2 = (cost >= 24) ? 3 : 2;
            }
            break;
        case ECAT_DIGGER:
            if (sel < 65)      { id1 = ENCH_EFFICIENCY; lvl1 = (cost >= 28) ? 5 : pwr; }
            else               { id1 = ENCH_UNBREAKING; lvl1 = (pwr > 3) ? 3 : pwr; }
            if (cost >= 18 && ((h >> 16) % 2u) == 0) {
                id2 = (id1 == ENCH_UNBREAKING) ? ENCH_EFFICIENCY : ENCH_UNBREAKING;
                lvl2 = (cost >= 24) ? 3 : 2;
            }
            break;
        case ECAT_BOW:
            if (sel < 72)      { id1 = ENCH_POWER;      lvl1 = (cost >= 28) ? 5 : pwr; }
            else               { id1 = ENCH_UNBREAKING; lvl1 = (pwr > 3) ? 3 : pwr; }
            if (cost >= 18 && ((h >> 16) % 2u) == 0) {
                id2 = (id1 == ENCH_UNBREAKING) ? ENCH_POWER : ENCH_UNBREAKING;
                lvl2 = (cost >= 24) ? 3 : 2;
            }
            break;
        case ECAT_BOOTS:
            if (sel < 48)      { id1 = ENCH_FEATHER_FALL; lvl1 = (pwr > 4) ? 4 : pwr; }
            else if (sel < 82) { id1 = ENCH_PROTECTION;   lvl1 = (pwr > 4) ? 4 : pwr; }
            else               { id1 = ENCH_UNBREAKING;   lvl1 = (pwr > 3) ? 3 : pwr; }
            if (cost >= 18 && ((h >> 16) % 2u) == 0) {
                id2 = (id1 == ENCH_PROTECTION) ? ENCH_FEATHER_FALL : ENCH_PROTECTION;
                lvl2 = (pwr > 3) ? 3 : pwr;
            }
            break;
        case ECAT_ARMOR:
            if (sel < 72)      { id1 = ENCH_PROTECTION; lvl1 = (pwr > 4) ? 4 : pwr; }
            else               { id1 = ENCH_UNBREAKING; lvl1 = (pwr > 3) ? 3 : pwr; }
            if (cost >= 18 && ((h >> 16) % 2u) == 0) {
                id2 = (id1 == ENCH_UNBREAKING) ? ENCH_PROTECTION : ENCH_UNBREAKING;
                lvl2 = (cost >= 25) ? 3 : 2;
            }
            break;
    }

    if (outCost) *outCost = cost;
    if (outEnch) *outEnch = enchPack(id1, lvl1, id2, lvl2);
    return true;
}

// Java 1.7.10 exact EntityPlayer.xpBarCap()
static inline int xpBarCapForLevel(int level) {
    if (level >= 30) return 62 + (level - 30) * 7;
    if (level >= 15) return 17 + (level - 15) * 3;
    return 17;
}

// Adds experience points using exact Java 1.7.10 curve.
// Returns true if a 5-level milestone was crossed (level-up fanfare).
static inline bool xpAddAmount(int& level, float& progress, int& totalXp, int amount) {
    if (amount <= 0) return false;
    int prevLevel = level;
    totalXp += amount;
    int cap = xpBarCapForLevel(level);
    progress += (float)amount / (float)cap;
    while (progress >= 1.0f) {
        progress = (progress - 1.0f) * (float)cap;
        level++;
        cap = xpBarCapForLevel(level);
        progress /= (float)cap;
    }
    if (progress < 0.0f) progress = 0.0f;
    return (level / 5) > (prevLevel / 5);
}

// Ore mining XP (Java 1.7.10 BlockOre.dropBlockAsItemWithChance)
static inline int xpForMinedOre(unsigned char blockId, unsigned int rngVal) {
    switch (blockId) {
        case 16: return 1 + (int)(rngVal % 2u); // Coal Ore: 1-2
        case 73: case 74: return 2 + (int)(rngVal % 4u); // Redstone Ore: 2-5
        case 21: return 3 + (int)(rngVal % 3u); // Lapis Ore: 3-5
        case 56: return 4 + (int)(rngVal % 4u); // Diamond Ore: 4-7
        default: return 0;
    }
}

#endif
