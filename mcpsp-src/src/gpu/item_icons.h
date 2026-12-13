
#ifndef MCPSP_GPU_ITEM_ICONS_H
#define MCPSP_GPU_ITEM_ICONS_H

#define II_BOW_PULL_0          58
#define II_BOW_PULL_1          59
#define II_BOW_PULL_2          60
#define II_BUCKET_EMPTY       144
#define II_BUCKET_LAVA        146
#define II_BUCKET_MILK        147
#define II_BUCKET_WATER       145
#define II_SPAWN_EGG_BASE     148
#define II_SPAWN_EGG_OVERLAY  149

#define II_TILE_BED           153
#define II_TILE_DEAD_SHRUB     84
#define II_TILE_DOOR_WOOD     152
#define II_TILE_FERN           83
#define II_TILE_FLOWER         85
#define II_TILE_GLASS_PANE    155
#define II_TILE_GOLDEN_RAIL   157
#define II_TILE_IRON_BARS     158
#define II_TILE_MUSHROOM_BROWN  87
#define II_TILE_MUSHROOM_RED   88
#define II_TILE_RAIL          156
#define II_TILE_REEDS          80
#define II_TILE_ROSE           86
#define II_TILE_SAPLING_BIRCH  91
#define II_TILE_SAPLING_JUNGLE  92
#define II_TILE_SAPLING_OAK    89
#define II_TILE_SAPLING_SPRUCE  90
#define II_TILE_TALL_GRASS     82

static const short kItemIcon[256] = {
      43,   44,   45,   63,   64,   57,   61,   -1,
     100,   98,   99,   42,   32,   33,   34,   35,
      37,   38,   39,   40,   52,   53,   54,   55,
     116,   67,   66,   47,   48,   49,   50,  106,
     105,  103,   36,   41,   46,   56,   51,   78,
      77,   65,    0,    1,    2,    3,    4,    5,
       6,    7,    8,    9,   10,   11,   12,   13,
      14,   15,   16,   17,   18,   19,  104,   68,
      69,  154,   -1,  151,  152,   -1,   -1,   -1,
     117,   -1,   -1,  101,  115,   -1,  107,   -1,
     110,  109,   80,  113,  114,   -1,   -1,   -1,
      76,   -1,   -1,   -1,  102,   -1,   -1,   -1,
     108,   81,   75,  153,   -1,   -1,   -1,   62,
      74,  122,   79,   70,   71,   72,   73,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,  118,
     119,  120,   -1,   -1,   -1,   -1,   -1,   -1,
     121,   -1,   -1,   -1,   -1,  111,  112,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
     150,  123,  124,  125,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
      -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
};

static const short kItemIconCoal[16] = { 96, 97, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
static const short kItemIconDye[16] = { 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143 };

// ---------------------------------------------------------------------------
// What a -1 in kItemIcon[] means, and what may be drawn in its place.
//
// The table is indexed by (id - 256) and leaves 156 of its 256 slots at -1.
// Most of those are ids this port never registers (Item::initItems() creates 108
// of the 256 possible item ids), so they cannot be reached at all. Exactly eight
// registered items do sit on a -1:
//
//   coal, bonemeal, bucket, spawn egg -- harmless. itemFlatIcon() answers these
//     from kItemIconCoal[]/kItemIconDye[] and the bucket/egg switches before it
//     ever indexes kItemIcon[], so their -1 entry is dead data.
//   clock, compass -- deliberate. They carry no static cell because they are
//     drawn from their own animated atlases (data/images/item/watch-atlas.png,
//     data/images/item/compass.png) through itemAnimIcon(). Reaching the table
//     at all means that atlas failed to load, and before this change the item
//     then drew as an empty cell.
//   iron door, slimeball -- holes. No art for either exists anywhere under
//     data/images, so these two were blank on every frame, not just on failure.
//
// -1 must therefore never reach the screen. drawFlatIcon() used to return early
// on it, so a real stack in a hotbar or container slot drew nothing and the slot
// read as empty. II_MISSING is the substitute cell: the spawn-egg base sprite,
// the only plain silhouette in the sheet (solid, no internal detail) and so the
// one that recolours cleanly under a modulate tint. It is drawn magenta because
// modulate can only darken the source art, which means no real sprite can ever
// be mistaken for the placeholder, and the saturated hue stays readable over
// both the dark hotbar strip and the light #C6C6C6 container panel. Drawing a
// plausible-but-wrong shape for iron door and slimeball was rejected: no such
// art exists, and an invisible defect is exactly what this change removes.
//
// The flat-icon sheet is 32 cells x 5 rows of 16x16 beginning at y=432, so any
// index at or above II_FLAT_CELLS addresses past the last row (an empty cell,
// i.e. the same invisible bug by another route).
#define II_MISSING       148
#define II_MISSING_TINT  0xFFFF00FFu
#define II_FLAT_CELLS    160

#endif
