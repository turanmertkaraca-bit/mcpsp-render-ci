#include "world/level/levelgen/structures.h"
#include "world/level/levelgen/Random.h"
#include "world/level/chunk/chunk.h"

// ---------------------------------------------------------------------------
// Village.
//
// LAYOUT
//   A village is a 3x3 group of chunks. The centre chunk holds a 4x4 cobble
//   well (fence posts and a stair/slab cupola) on the crossing of two 2-wide
//   gravel/dirt paths that run out to all four of that chunk's edges at local
//   x/z 7..8. Those crossings are at fixed positions, so two neighbouring
//   village chunks' paths meet exactly on the chunk seam without any
//   coordination, and the village is walkable.
//
//   Each of the eight surrounding chunks holds one plot: the whole 7x7
//   quadrant between the two road arms (local 0..6 / 9..15). A house body is
//   4..5 wide and deep and its roof overhangs the walls by one block on all
//   four sides, so body plus eaves is exactly 5..7 blocks and always lies
//   inside its own quadrant: a roof can never be cut into a stub by a chunk
//   edge, and no write ever has to be dropped.
//
//   Which plot holds a house, a farm or nothing comes from a plan derived only
//   from (worldSeed, cellX, cellZ); the house's size, roof axis and materials
//   come from a second per-plot seed. That plan is identical no matter which
//   chunk of the 3x3 is generating, and every chunk's part is derived from its
//   OWN terrain (all reads are clamped into the chunk), so re-deriving a chunk
//   always yields the same blocks and no neighbour chunk is ever touched.
//
// HOUSE (a 1.7.10 village house; the simplifications are listed in the report)
//   - cobblestone plinth course, wall material, LOG posts at all four corners
//     running the full wall height
//   - glass pane windows on the middle course(s) of every wall, two flanking
//     the door
//   - a gabled roof of plank STAIRS: one row per step, each row one block
//     higher than the last and each stair's high half facing the ridge, with a
//     1-block eave overhang all round and a plank ridge cap
//   - the triangular gable ends are filled in under the roof, and a solid deck
//     caps the walls (plank ceiling inside)
//   - a door in the road-facing wall (two halves, correct facing, bit 3 on the
//     top half), torches inside the four corners and on the two front posts
//   - a gravel path from the door out to the village road
//   - a cobblestone foundation under every floor column (structureFoundation)
//     so nothing floats on a slope. The floor is flush with the ground.
// ---------------------------------------------------------------------------

namespace {

// A village chunk's quadrant plot: 7x7, between the road arms at local 7..8.
struct Plot { int x0, z0, w, d; };

Plot plotFor(const StructureSink& s, int qx, int qz) {
    Plot p;
    p.x0 = s.ox + (qx ? 9 : 0);
    p.z0 = s.oz + (qz ? 9 : 0);
    p.w  = 7;
    p.d  = 7;
    return p;
}

// A village chunk must be dry, above the sea, on grass or dirt (so not desert
// and not a beach) and flat enough that the foundations stay under the cap.
// Village biomes in 1.7 are plains / forest / savanna / seasonal, all of which
// biomeSurface() gives grass+dirt; desert gives sand and is therefore excluded,
// as are tundra/taiga (snow layer on top) and swamp (usually wet).
bool chunkSiteOk(const StructureSink& s) {
    if (!structureSiteOk(s, s.ox, s.oz, CHUNK_SX, CHUNK_SZ, SURF_GRASSY, 6)) return false;
    for (int z = s.oz; z < s.oz + CHUNK_SZ; z++)
    for (int x = s.ox; x < s.ox + CHUNK_SX; x++) {
        int h = structureHeight(s, x, z);
        if (h > 0 && structureBlock(s, x, h, z) == BLOCK_TOPSNOW) return false;
    }
    return true;
}

// Replace the surface block of a column with a path block, flush with the
// terrain so the path follows slopes with no foundation work at all. Columns
// that are wet, sandy or snowy keep their own surface: the path just stops.
void pathColumn(StructureSink* s, int x, int z, unsigned char id) {
    if (x < s->ox || x >= s->ox + CHUNK_SX || z < s->oz || z >= s->oz + CHUNK_SZ) return;
    int h = structureHeight(*s, x, z);
    if (h <= 0 || h - 1 <= STRUCT_SEA_LEVEL) return;
    unsigned char top = structureTop(*s, x, z);
    if (top != BLOCK_GRASS && top != BLOCK_DIRT) return;
    if (structureBlock(*s, x, h, z) == BLOCK_TOPSNOW) return;
    structurePut(s, x, h - 1, z, id, 0);
}

// The 2-wide cross every village chunk carries. Both arms sit at local x/z
// 7..8, so adjacent chunks' arms line up across the seam exactly.
void villagePaths(StructureSink* s) {
    for (int k = 0; k < CHUNK_SX; k++) {
        for (int w = 7; w <= 8; w++) {
            // Alternate gravel/dirt per world column so the path reads as a
            // path; the pattern is a pure function of the column, so seamless.
            unsigned char a = (((s->ox + k) + (s->oz + w)) & 1) ? BLOCK_GRAVEL : BLOCK_DIRT;
            unsigned char b = (((s->ox + w) + (s->oz + k)) & 1) ? BLOCK_GRAVEL : BLOCK_DIRT;
            pathColumn(s, s->ox + k, s->oz + w, a);
            pathColumn(s, s->ox + w, s->oz + k, b);
        }
    }
}

// The village well: a 4x4 cobblestone kerb straddling the path crossing (local
// 6..9) with a 2x2 water hole one block below the rim, four fence posts at the
// kerb corners and a stair/slab cupola over them, with a torch on the kerb.
void villageWell(StructureSink* s) {
    const int x0 = s->ox + 6, z0 = s->oz + 6;
    const int w = 4, d = 4;
    int base = structureFootprintFloor(*s, x0, z0, w, d);
    if (base < 0) return;
    const int kerbY = base + 1;                 // rim one block above the ground
    const int roofY = kerbY + 4;                // top of the four fence posts
    if (roofY + 2 >= CHUNK_SY - 1) return;

    for (int dz = 0; dz < d; dz++)
    for (int dx = 0; dx < w; dx++) {
        const int x = x0 + dx, z = z0 + dz;
        const bool rim = (dx == 0 || dx == w - 1 || dz == 0 || dz == d - 1);
        // underY = kerbY: the kerb course itself is written at kerbY-1 = base,
        // so the lowest block of the column is at ground level and nothing
        // floats (the host test checks exactly that).
        structureFoundation(s, x, z, kerbY, BLOCK_COBBLESTONE);
        if (rim) {
            structurePut(s, x, base, z, BLOCK_COBBLESTONE, 0);
            structurePut(s, x, kerbY, z, BLOCK_COBBLESTONE, 0);
        } else {
            structurePut(s, x, base, z, BLOCK_CALM_WATER, 0);       // 2x2 hole
            if (structureBlock(*s, x, kerbY, z) != BLOCK_AIR)
                structurePut(s, x, kerbY, z, BLOCK_AIR, 0);
        }
    }

    // Four fence posts, then a shallow cupola: a ring of stairs whose high
    // halves face the middle so the roof reads as sloping inwards, a plank
    // centre and a wood-slab cap.
    static const int kpx[4] = { 0, 3, 0, 3 };
    static const int kpz[4] = { 0, 0, 3, 3 };
    for (int i = 0; i < 4; i++)
        for (int y = kerbY + 1; y < roofY; y++)
            structurePut(s, x0 + kpx[i], y, z0 + kpz[i], BLOCK_FENCE, 0);

    for (int dz = 0; dz < d; dz++)
    for (int dx = 0; dx < w; dx++) {
        const bool rim = (dx == 0 || dx == w - 1 || dz == 0 || dz == d - 1);
        const int x = x0 + dx, z = z0 + dz;
        if (!rim) { structurePut(s, x, roofY, z, BLOCK_PLANKS, PLANK_OAK); continue; }
        // Stair data: the low 2 bits name the HIGH half, so a stair whose high
        // half faces the middle of the well slopes the roof inwards.
        unsigned char dir;
        if (dx == 0)          dir = STAIR_DIR_EAST;    // high side +x
        else if (dx == w - 1) dir = STAIR_DIR_WEST;    // high side -x
        else if (dz == 0)     dir = STAIR_DIR_SOUTH;   // high side +z
        else                  dir = STAIR_DIR_NORTH;   // high side -z
        structurePut(s, x, roofY, z, BLOCK_STAIRS_PLANKS, dir);
    }
    for (int dz = 1; dz < d - 1; dz++)
    for (int dx = 1; dx < w - 1; dx++)
        structurePut(s, x0 + dx, roofY + 1, z0 + dz, BLOCK_WOOD_SLAB, PLANK_OAK);

    structurePut(s, x0 + 1, kerbY, z0, BLOCK_TORCH, 5);   // standing on the kerb
}

// ---- house ------------------------------------------------------------------

// Everything about a house that the per-plot seed decides. A stepped gable
// roof needs the extent it slopes over to be odd so the ridge is exactly one
// block wide, so the two smaller body sizes constrain the roof axis.
struct HouseSpec {
    int bw, bd;          // body footprint, walls included
    int wallH;           // wall courses, floor to wall top
    bool ridgeX;         // ridge line runs along x (the roof slopes over z)
    int style;           // 0 plain, 1 framed, 2 stone brick, 3 mossy plinth
    unsigned char plank; // plank variant for walls / ceiling / ridge
    unsigned char stair; // the matching plank stair for the roof
};

unsigned char stairForPlank(int plank) {
    switch (plank & PLANK_TYPE_MASK) {
        case PLANK_SPRUCE: return BLOCK_STAIRS_SPRUCE;
        case PLANK_BIRCH:  return BLOCK_STAIRS_BIRCH;
        case PLANK_JUNGLE: return BLOCK_STAIRS_JUNGLE;
        default:           return BLOCK_STAIRS_PLANKS;
    }
}

void houseSpecFor(HouseSpec* h, unsigned int seed) {
    Random rng((long)seed);
    const int shape = rng.nextInt(3);
    h->bw = 5; h->bd = 5;
    if (shape == 1)      { h->bw = 4; h->ridgeX = true;  }   // narrow, long roof
    else if (shape == 2) { h->bd = 4; h->ridgeX = false; }   // shallow, roof to the sides
    else                   h->ridgeX = rng.nextInt(2) == 0;
    h->wallH  = 3 + (rng.nextInt(4) == 0 ? 1 : 0);
    h->style  = rng.nextInt(4);
    h->plank  = (unsigned char)(rng.nextInt(3) & PLANK_TYPE_MASK);  // oak/spruce/birch
    h->stair  = stairForPlank(h->plank);
}

unsigned char housePlinth(int style) { return (style == 3) ? BLOCK_MOSSY_COBBLE : BLOCK_COBBLESTONE; }
unsigned char houseMid(int style)    { return (style == 2) ? BLOCK_STONE_BRICKS : BLOCK_PLANKS; }
unsigned char houseCap(int style) {
    if (style == 1) return BLOCK_COBBLESTONE;
    if (style == 2) return BLOCK_STONE_BRICKS;
    return BLOCK_PLANKS;
}
unsigned char houseFloor(int style)  { return (style == 2) ? BLOCK_STONE_BRICKS : BLOCK_PLANKS; }

// One village house. `doorSide`: 0 = -z wall, 1 = +x wall, 2 = +z wall,
// 3 = -x wall. The caller always picks the wall that faces the road.
void villageHouse(StructureSink* s, const Plot& p, unsigned int seed, int doorSide) {
    HouseSpec h;
    houseSpecFor(&h, seed);

    const int bw = h.bw, bd = h.bd;
    const int bx0 = p.x0 + 1, bz0 = p.z0 + 1;   // body origin (the roof overhangs it)
    int base = structureFootprintFloor(*s, bx0, bz0, bw, bd);
    if (base < 0) return;

    const int floorY  = base + 1;               // first course above the floor
    const int wallTop = floorY + h.wallH - 1;   // last wall course
    const int plateY  = wallTop + 1;            // solid deck: ceiling + wall plate
    const int rx0 = bx0 - 1, rz0 = bz0 - 1;     // roof footprint = body + 1 all round
    const int rw = bw + 2, rd = bd + 2;
    const int span = h.ridgeX ? rd : rw;        // the axis the roof slopes over
    const int maxLevel = (span - 1) / 2;
    if (plateY + maxLevel + 1 >= CHUNK_SY - 1) return;

    const unsigned char plank  = h.plank;
    const unsigned char plinth = housePlinth(h.style);
    const unsigned char mid    = houseMid(h.style);
    const unsigned char cap    = houseCap(h.style);
    const unsigned char floorB = houseFloor(h.style);
    const unsigned char midData  = (mid    == BLOCK_PLANKS) ? plank : (unsigned char)0;
    const unsigned char capData  = (cap    == BLOCK_PLANKS) ? plank : (unsigned char)0;
    const unsigned char floorData = (floorB == BLOCK_PLANKS) ? plank : (unsigned char)0;

    // ---- stone footing, floor and foundation --------------------------------
    // The floor slab covers the whole roof footprint, not just the body: the
    // one-block ring outside the walls is a stone footing, which is what the
    // eave overhang sits above. It also means every roof column is welded to
    // the ground, so nothing can float.
    for (int dz = 0; dz < rd; dz++)
    for (int dx = 0; dx < rw; dx++) {
        const int x = rx0 + dx, z = rz0 + dz;
        const bool ring = (dx == 0 || dx == rw - 1 || dz == 0 || dz == rd - 1);
        const unsigned char id   = ring ? plinth : floorB;
        const unsigned char data = ring ? (unsigned char)0 : floorData;
        // Weld the column to its own ground: a hillside house gets a cobble
        // plinth and nothing floats. underY = floorY-1, so the fill is strictly
        // the gap between the floor block and the terrain surface.
        structureFoundation(s, x, z, floorY - 1, BLOCK_COBBLESTONE);
        structurePut(s, x, floorY - 1, z, id, data);
    }

    // ---- walls --------------------------------------------------------------
    // The door is always in an x-facing wall (the one the road is on), so its
    // position along that wall is a z offset.
    const int doorAlong = bd / 2;
    for (int dz = 0; dz < bd; dz++)
    for (int dx = 0; dx < bw; dx++) {
        const bool edgeX = (dx == 0 || dx == bw - 1);
        const bool edgeZ = (dz == 0 || dz == bd - 1);
        if (!edgeX && !edgeZ) continue;

        const int x = bx0 + dx, z = bz0 + dz;
        const bool corner = edgeX && edgeZ;

        int wall, along, wallLen;
        if (edgeZ) { wall = (dz == 0) ? 0 : 2;      along = dx; wallLen = bw; }
        else       { wall = (dx == bw - 1) ? 1 : 3; along = dz; wallLen = bd; }

        const bool isDoor = (!corner && wall == doorSide && along == doorAlong);
        bool isWindow = false;
        if (!corner && !isDoor && along > 0 && along < wallLen - 1) {
            if (wall == doorSide) isWindow = (along == doorAlong - 1 || along == doorAlong + 1);
            else                  isWindow = (along == wallLen / 2);
        }

        for (int y = floorY; y <= wallTop; y++) {
            const int course = y - floorY;
            unsigned char id = mid, data = midData;
            if (corner) {
                id = BLOCK_LOG;                     // 1.7 log posts at the corners
                data = LOG_OAK;
            } else if (isDoor && course <= 1) {
                // Door data: the low 2 bits are the direction, and they are NOT
                // the same enum as `wall`.
                //
                // tile_shapes.cpp builds the shut panel from dir by this table:
                //   dir 0 -> shapeDir 3, panel spans x 0..r    (thin in X)
                //   dir 1 -> shapeDir 0, panel spans z 0..r    (thin in Z)
                //   dir 2 -> shapeDir 1, panel spans x 1-r..1  (thin in X)
                //   dir 3 -> shapeDir 2, panel spans z 1-r..1  (thin in Z)
                // A shut door has to be thin along the axis the player WALKS
                // ALONG to cross it, otherwise the panel lies parallel to the
                // passage: the closed door leaks, and (worse) opening it swings
                // the panel across the doorway and seals the house.
                //
                // `wall` counts the two z-facing walls (0,2) and the two
                // x-facing walls (1,3), so the mapping is a swap of each pair:
                //   wall 0,2 (cross along z) -> dir 3,1
                //   wall 1,3 (cross along x) -> dir 2,0
                // Writing `data = wall` here, as this used to, put every door
                // 90 degrees out: all four walls were wrong, in both the shut
                // and open positions. tools/village_access_test.cpp measures the
                // engine's own collision box and catches it.
                id = BLOCK_DOOR_WOOD;
                const unsigned char doorDir = (unsigned char)(3 - wall);
                data = (course == 0) ? doorDir
                                     : (unsigned char)(doorDir | 8);
            } else if (isWindow && course >= 1 && course <= h.wallH - 2) {
                id = BLOCK_GLASS_PANE;
                data = 0;
            } else if (course == 0) {
                id = plinth;
                data = 0;
            } else if (course == h.wallH - 1) {
                id = cap;
                data = capData;
            }
            structurePut(s, x, y, z, id, data);
        }
    }

    // ---- interior: clear plants, lay the ceiling and the wall plate --------
    for (int dz = 0; dz < bd; dz++)
    for (int dx = 0; dx < bw; dx++) {
        const int x = bx0 + dx, z = bz0 + dz;
        const bool edge = (dx == 0 || dx == bw - 1 || dz == 0 || dz == bd - 1);
        if (!edge) {
            for (int y = floorY; y < plateY; y++)
                if (structureBlock(*s, x, y, z) != BLOCK_AIR)
                    structurePut(s, x, y, z, BLOCK_AIR, 0);
        }
        // Solid deck over the whole footprint: it is the inside ceiling and it
        // carries the first roof row, so the stepped roof is not see-through.
        structurePut(s, x, plateY, z, edge ? cap : BLOCK_PLANKS,
                     edge ? capData : plank);
    }

    // ---- gabled roof --------------------------------------------------------
    // Row `a` of the roof sits `level` blocks above the plate, one row per
    // step, each row made of a stair whose high half faces the ridge. Level 0
    // is the eave overhang, level with the wall plate, so the profile from the
    // eave to the ridge is a continuous staircase.
    for (int dz = 0; dz < rd; dz++)
    for (int dx = 0; dx < rw; dx++) {
        const int a   = h.ridgeX ? dz : dx;
        const int lim = (h.ridgeX ? rd : rw) - 1;
        const int level = (a < lim - a) ? a : (lim - a);
        const int y = plateY + level;
        if (level == maxLevel) {
            structurePut(s, rx0 + dx, y, rz0 + dz, BLOCK_PLANKS, plank);     // ridge cap
        } else {
            unsigned char dir;
            if (h.ridgeX) dir = (a < lim - a) ? STAIR_DIR_SOUTH : STAIR_DIR_NORTH;
            else          dir = (a < lim - a) ? STAIR_DIR_EAST  : STAIR_DIR_WEST;
            structurePut(s, rx0 + dx, y, rz0 + dz, h.stair, dir);
        }
    }

    // Close the triangular gable ends under the roof so the ridge does not look
    // like it is floating over the wall.
    if (h.ridgeX) {
        for (int dz = 2; dz < rd - 2; dz++) {          // rows that rise above the walls
            const int a = dz, lim = rd - 1;
            const int level = (a < lim - a) ? a : (lim - a);
            for (int y = plateY + 1; y < plateY + level; y++) {
                structurePut(s, bx0,         y, rz0 + dz, mid, midData);
                structurePut(s, bx0 + bw - 1, y, rz0 + dz, mid, midData);
            }
        }
    } else {
        for (int dx = 2; dx < rw - 2; dx++) {
            const int a = dx, lim = rw - 1;
            const int level = (a < lim - a) ? a : (lim - a);
            for (int y = plateY + 1; y < plateY + level; y++) {
                structurePut(s, rx0 + dx, y, bz0,         mid, midData);
                structurePut(s, rx0 + dx, y, bz0 + bd - 1, mid, midData);
            }
        }
    }

    // ---- lighting -----------------------------------------------------------
    const int ix0 = bx0 + 1, ix1 = bx0 + bw - 2;
    const int iz0 = bz0 + 1, iz1 = bz0 + bd - 2;
    structurePut(s, ix0, floorY, iz0, BLOCK_TORCH, 5);
    structurePut(s, ix1, floorY, iz0, BLOCK_TORCH, 5);
    structurePut(s, ix0, floorY, iz1, BLOCK_TORCH, 5);
    structurePut(s, ix1, floorY, iz1, BLOCK_TORCH, 5);

    // Two torches on the front wall, flanking the door: torch data 1 is fixed
    // to the block at -x, data 2 to the block at +x (see supportCanSurvive).
    const int outX = (doorSide == 1) ? bx0 + bw : bx0 - 1;
    const unsigned char tdata = (doorSide == 1) ? 1 : 2;
    structurePut(s, outX, floorY + 2, bz0,         BLOCK_TORCH, tdata);
    structurePut(s, outX, floorY + 2, bz0 + bd - 1, BLOCK_TORCH, tdata);

    // ---- path from the door out to the village road -------------------------
    const int doorX = (doorSide == 1) ? bx0 + bw - 1 : bx0;
    const int doorZ = bz0 + doorAlong;
    int px0, px1;
    if (doorSide == 1) { px0 = doorX + 1;   px1 = s->ox + 8; }   // west plot: road at +x
    else               { px0 = s->ox + 7;   px1 = doorX - 1; }   // east plot: road at -x
    for (int x = px0; x <= px1; x++) pathColumn(s, x, doorZ, BLOCK_GRAVEL);
    pathColumn(s, px0, doorZ - 1, BLOCK_GRAVEL);                 // little apron
    pathColumn(s, px0, doorZ + 1, BLOCK_GRAVEL);
}

// A farm plot: a cobble kerb with fence posts at the corners, farmland rows, a
// water channel down the middle and wheat on alternate rows.
void villageFarm(StructureSink* s, const Plot& p) {
    const int x0 = p.x0, z0 = p.z0, w = p.w, d = p.d;
    int base = structureFootprintFloor(*s, x0, z0, w, d);
    if (base < 0) return;
    const int y = base + 1;
    const int channel = d / 2;

    for (int z = z0; z < z0 + d; z++)
    for (int x = x0; x < x0 + w; x++) {
        const int lz = z - z0;
        const bool border = (x == x0 || x == x0 + w - 1 || z == z0 || z == z0 + d - 1);
        structureFoundation(s, x, z, y, BLOCK_COBBLESTONE);
        if (border) {
            structurePut(s, x, y - 1, z, BLOCK_COBBLESTONE, 0);
        } else if (lz == channel) {
            structurePut(s, x, y - 1, z, BLOCK_CALM_WATER, 0);
        } else {
            structurePut(s, x, y - 1, z, BLOCK_FARMLAND, 1);          // 1 = wet
            if (((lz + 1) & 1) == 0 && lz != channel - 1 && lz != channel + 1)
                structurePut(s, x, y, z, BLOCK_WHEAT, 7);             // fully grown
        }
    }

    // Fence posts on the kerb corners, the way a 1.7 farm is fenced off.
    structurePut(s, x0,         y, z0,         BLOCK_FENCE, 0);
    structurePut(s, x0 + w - 1, y, z0,         BLOCK_FENCE, 0);
    structurePut(s, x0,         y, z0 + d - 1, BLOCK_FENCE, 0);
    structurePut(s, x0 + w - 1, y, z0 + d - 1, BLOCK_FENCE, 0);
}

// ---- plan -------------------------------------------------------------------

struct VillagePlan {
    int buildings;     // 3..6
    int farmUnit;      // 0..7
    int role[8];       // 0 empty, 1 house, 2 farm
};

void buildPlan(VillagePlan* p, unsigned int worldSeed, int cellX, int cellZ) {
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_PLAN, cellX, cellZ));
    p->buildings = 3 + rng.nextInt(4);          // 3..6, matching 1.7's spread
    p->farmUnit  = rng.nextInt(8);
    for (int i = 0; i < 8; i++) p->role[i] = 0;
    p->role[p->farmUnit] = 2;
    for (int i = 0; i < 8 && i < p->buildings + 1; i++) {
        if (i == p->farmUnit) continue;
        p->role[i] = 1;
    }
}

bool villageExists(unsigned int worldSeed, int cellX, int cellZ) {
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE, cellX, cellZ));
    return rng.nextInt(100) < 55;               // roughly half of all cells
}

} // namespace

void structureVillagePart(StructureSink& s, unsigned int worldSeed, int cellX, int cellZ) {
    if (!villageExists(worldSeed, cellX, cellZ)) { g_structureSkipped++; return; }

    const int baseX = cellX * VILLAGE_CELL_CHUNKS;
    const int baseZ = cellZ * VILLAGE_CELL_CHUNKS;
    const int dcx = s.chunkX - baseX, dcz = s.chunkZ - baseZ;
    if (dcx < 0 || dcx > 2 || dcz < 0 || dcz > 2) return;

    // Whole-chunk site gate: a chunk that is ocean, beach or desert carries no
    // village unit, so a village stops cleanly at the shore instead of hanging
    // over water.
    if (!chunkSiteOk(s)) { g_structureSkipped++; return; }

    // Paths first so everything else sits on top of them.
    villagePaths(&s);

    if (dcx == 1 && dcz == 1) { villageWell(&s); return; }

    // Map the eight ring chunks onto plan slots 0..7 row-major.
    int unit = -1;
    {
        int ring = 0;
        for (int z = 0; z < 3; z++)
        for (int x = 0; x < 3; x++) {
            if (x == 1 && z == 1) continue;
            if (x == dcx && z == dcz) unit = ring;
            ring++;
        }
    }
    if (unit < 0 || unit > 7) return;

    VillagePlan plan;
    buildPlan(&plan, worldSeed, cellX, cellZ);
    const int role = plan.role[unit];
    if (role == 0) return;

    // Per-unit jitter: quadrant and door side. Derived from the cell seed and
    // the unit index only, never from the terrain.
    Random rng((long)structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_CELL,
                                      cellX * 131 + cellZ, unit));
    const int q = rng.nextInt(4);
    const int qx = q & 1, qz = (q >> 1) & 1;
    const Plot p = plotFor(s, qx, qz);

    // The door faces the path cross: onto the +x arm for a west plot, onto the
    // -x arm for an east plot.
    const int doorSide = qx ? 3 : 1;

    if (role == 1) {
        // House style seed: a pure function of (cell, unit), so it is stable for
        // every chunk of the cell and differs per plot.
        const unsigned int houseSeed =
            structureMixSeed(worldSeed, STRUCT_KIND_VILLAGE_CELL,
                             cellX * 977 + unit * 31 + 7, cellZ * 613 + unit);
        villageHouse(&s, p, houseSeed, doorSide);
    } else {
        villageFarm(&s, p);
    }
}
