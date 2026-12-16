// Host-side proof that a generated village can actually be WALKED.
//
// The existing structure test (tools/struct_test/struct_host_test.cpp) proves
// determinism, in-chunk containment, the write budget and "nothing floats".
// None of that says a player can get off the road and into a house. This test
// generates real villages on a mocked terrain and answers that geometry question
// exactly, on the host:
//
//   [a] door        -- one wooden door, both halves, the top half flagged (bit 3)
//                      and carrying the same facing, the facing in 0..3, and the
//                      lower half standing on a solid block with its own upper
//                      half above it (DoorTile::canSurvive; otherwise the door is
//                      removed on the next block update).
//   [b] outside     -- the cell outside the door is standable: feet and head
//                      clear, solid floor under the feet.
//   [c] road        -- a bounded flood fill of standable cells from that outside
//                      cell reaches the village road (the 2-wide gravel/dirt
//                      cross at local x/z 7..8 of every village chunk).
//   [d] interior    -- the same fill, crossing the doorway, reaches the house
//                      floor inside the walls; and with the door treated as an
//                      obstruction the interior is NOT reachable from outside, so
//                      the walls, ceiling and roof really are tight and the
//                      doorway is the only opening.
//   [e] not buried  -- the cells above the outside door cell are clear (neither
//                      the wall plate nor the eave seals it) and the roof
//                      overhang stops after one block.
//   [f] door works  -- the door's own collision box, taken from the ENGINE's
//                      tile_shapes.cpp (this test links it, it is not mirrored),
//                      has to behave like a door: OPEN it must let a 0.6-wide
//                      player past, SHUT it must cover the opening. This is what
//                      separates "a door block exists" from "the door works".
//
// HOW THE PASSAGE IS FOUND. Nothing is assumed about which wall the generator
// believes it used. From the door cell the test looks at its four feet-level
// neighbours, flood fills each with the door as an obstruction, and classifies
// them: the neighbour whose region reaches the road is OUTSIDE, the neighbour
// whose region is small and enclosed is the ROOM. The passage axis is then the
// door -> outside direction, and the room has to lie exactly opposite; otherwise
// there is no straight doorway at all (a door in a corner, or an unclosed wall).
//
// WHAT THE MOCK IS. One merged block map per village cell, filled chunk by chunk
// through structuresForChunk() exactly the way the chunk decoration phase does
// it, over flat (or deterministically rippled) grass terrain. Every write is
// visible to later reads, so the blocks checked here are the blocks the engine
// would hold.
//
// WHAT THE MOCK IS NOT. It does not link the real Tile table (that would pull in
// World/Level and the whole engine), so the solidity predicates are mirrored from
// tile.cpp's rawSolidPhys()/rawCube() and the shape boxes in tile_shapes.cpp:
// cross-shaped plants, torches, ladders, rails, signs, carpet and fire have no
// full-cube box and are walked through; liquids are not walkable. The DOOR box,
// which is the part that actually decides the answer, is NOT mirrored -- it comes
// from the engine's own tileShapeBoxes() (see doorBox() below).
#include "world/level/levelgen/structures.h"
#include "world/level/chunk/chunk.h"
// The engine's real collision shapes, so the door box is measured, not guessed.
// Linking tile_shapes.cpp needs a few symbols; this test defines them, and none
// of them is reached by the door branch (see the run script).
#include "world/level/world.h"
#include "world/level/tile/tile.h"
#include "world/level/tile/tile_shapes.h"
#include "world/level/tile/fire.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>
#include <string>

bool fireCanBurn(const World*, int, int, int) { return false; }
void chestShapeBox(const World*, int, int, int, float out[6]) {
    for (int i = 0; i < 6; i++) out[i] = 0.0f;
}
Tile* Tile::tiles[256];
const unsigned char* g_edgeColumn = 0;
int g_edgeSkyFromY = 0;

// ---------------------------------------------------------------------------
// Mock terrain + generator writes.
// ---------------------------------------------------------------------------
struct Voxel { unsigned char id, data; };

struct MockWorld {
    int baseHeight;     // first air y above flat ground
    int relief;         // 0 = flat; n = a 0..n block ripple (the site gate allows 6)
    std::map<long long, Voxel> writes;
};

static long long enc(int x, int y, int z) {
    return ((long long)((x + (1 << 20)) & 0x1FFFFF) << 29)
         | ((long long)((z + (1 << 20)) & 0x1FFFFF) << 8)
         |  (long long)(y & 0xFF);
}
static int decX(long long k) { return (int)((k >> 29) & 0x1FFFFF) - (1 << 20); }
static int decZ(long long k) { return (int)((k >> 8) & 0x1FFFFF) - (1 << 20); }
static int decY(long long k) { return (int)(k & 0xFF); }

static int terrainHeight(const MockWorld& m, int x, int z) {
    if (m.relief <= 0) return m.baseHeight;
    const int s = m.relief + 1;
    return m.baseHeight + ((x * 7 + z * 13) % s + s) % s;
}
static unsigned char terrainId(const MockWorld& m, int x, int y, int z) {
    const int h = terrainHeight(m, x, z);
    if (y >= h) return BLOCK_AIR;
    if (y == h - 1) return BLOCK_GRASS;
    return BLOCK_STONE;
}
static Voxel worldAt(const MockWorld& m, int x, int y, int z) {
    Voxel v; v.id = BLOCK_AIR; v.data = 0;
    if (y < 0 || y >= CHUNK_SY) return v;
    std::map<long long, Voxel>::const_iterator it = m.writes.find(enc(x, y, z));
    if (it != m.writes.end()) return it->second;
    v.id = terrainId(m, x, y, z);
    return v;
}

static int  cbHeight(void* c, int x, int z) { return terrainHeight(*(MockWorld*)c, x, z); }
static unsigned char cbTop(void*, int, int) { return BLOCK_GRASS; }
static unsigned char cbBlock(void* c, int x, int y, int z) {
    return worldAt(*(MockWorld*)c, x, y, z).id;
}
static bool cbReady(void*, int, int) { return true; }
static void cbPut(void* c, int x, int y, int z, unsigned char id, unsigned char data) {
    Voxel v; v.id = id; v.data = data;
    (*(MockWorld*)c).writes[enc(x, y, z)] = v;
}

static void genVillage(MockWorld& m, unsigned seed, int cellX, int cellZ) {
    StructureWorld w;
    w.ctx = &m; w.put = cbPut; w.height = cbHeight; w.top = cbTop;
    w.block = cbBlock; w.ready = cbReady;
    int bx = 0, bz = 0;
    structureVillageCellOrigin(seed, cellX, cellZ, &bx, &bz);
    for (int dz = 0; dz < 3; dz++)
    for (int dx = 0; dx < 3; dx++) {
        StructureSink s;
        structureSinkInit(&s, &w, bx + dx, bz + dz);
        structuresForChunk(s, seed, bx + dx, bz + dz, STRUCT_TYPE_VILLAGE);
    }
}

// ---------------------------------------------------------------------------
// The door's real collision box, straight from the engine's tile_shapes.cpp.
//
// A door's box depends on its own data (dir, open bit) and on the hinge bit of
// the other half; the village writes no hinge bit, so the box is a pure function
// of (dir, open). The World handed in has no resident chunk, which makes
// worldData() return 0 -- exactly the "the other half carries no hinge bit" case.
// Values are cell-local.
// ---------------------------------------------------------------------------
struct Box { float x0, y0, z0, x1, y1, z1; };

static const World* scratchWorld() {
    static World* w = 0;
    if (!w) {
        w = (World*)calloc(1, sizeof(World));   // calloc: no slot is resident
        if (!w) { printf("out of memory\n"); exit(2); }
        w->slotBits = WORLD_SLOT_BITS;
        w->slotMask = (1 << WORLD_SLOT_BITS) - 1;
        w->slotN    = WORLD_SLOT_N;
    }
    return w;
}

static bool doorBox(int dir, bool open, Box* out) {
    float b[3][6];
    const unsigned char data = (unsigned char)((dir & 3) | (open ? 4 : 0));
    if (tileShapeBoxes(scratchWorld(), 0, 0, 0, BLOCK_DOOR_WOOD, data, b) <= 0)
        return false;
    out->x0 = b[0][0]; out->y0 = b[0][1]; out->z0 = b[0][2];
    out->x1 = b[0][3]; out->y1 = b[0][4]; out->z1 = b[0][5];
    return true;
}

// PLAYER_W from client/player/player_state.h; entity.cpp setSize() makes the
// AABB this wide in both x and z, centred on the entity position.
static const float kHalfW = 0.6f * 0.5f;

// Does this box block a player walking straight through the door cell?
//
// The doorway is one cell wide and walled on both sides, so across the passage
// the player's centre can only sit in [kHalfW, 1-kHalfW]; along the passage it
// sweeps the whole cell. On the perpendicular axis the player covers
// [c-kHalfW, c+kHalfW] for some c in that range, and gets past a panel [a,e]
// only if some such interval misses it: c+kHalfW <= a at the largest c, or
// c-kHalfW >= e at the smallest. With kHalfW = 0.3 those are a >= 0.6 and
// e <= 0.4, so the panel blocks exactly when a < 0.6 and e > 0.4.
static bool boxBlocksPassage(const Box& b, char axis) {
    const float a = (axis == 'x') ? b.z0 : b.x0;   // extent across the passage
    const float e = (axis == 'x') ? b.z1 : b.x1;
    return a < 1.0f - kHalfW && e > kHalfW;
}
static bool boxAllowsPassage(const Box& b, char axis) {
    return !boxBlocksPassage(b, axis);
}

// The dirs whose shut panel is thin along `passageAxis`, i.e. coplanar with a
// wall the player walks through. Thin in x is dir 0/2, thin in z is dir 1/3.
// Only used to make a failure actionable.
static void legalDirsFor(char passageAxis, int* a, int* b) {
    if (passageAxis == 'x') { *a = 0; *b = 2; }
    else                    { *a = 1; *b = 3; }
}

// ---------------------------------------------------------------------------
// Walkability, mirrored from the engine (see the header). Door cells are not
// decided here: they come from the doorAllow map, which holds the engine's own
// verdict for each door cell.
// ---------------------------------------------------------------------------
static bool isLiquid(unsigned char id) {
    return id == BLOCK_WATER || id == BLOCK_CALM_WATER ||
           id == BLOCK_LAVA  || id == BLOCK_CALM_LAVA;
}
static bool passOver(unsigned char id) {
    if (id == BLOCK_AIR) return true;
    switch (id) {
        case BLOCK_TORCH: case BLOCK_LADDER: case BLOCK_RAIL:
        case BLOCK_GOLDEN_RAIL: case BLOCK_SIGN: case BLOCK_WALL_SIGN:
        case BLOCK_CARPET: case BLOCK_FIRE: case BLOCK_INVISIBLE_BEDROCK:
        case BLOCK_TALLGRASS: case BLOCK_REEDS:
            return true;
        default: return isCrossShaped(id);
    }
}

// "false" while the door is being treated as an obstruction, so the outside and
// the room can be told apart without relying on the door at all.
struct DoorTable {
    std::map<long long, bool> clear;   // door cell -> walkable
    bool usable;                       // consult `clear`, or block every door
};

static bool cellClear(const MockWorld& m, int x, int y, int z, const DoorTable& dt) {
    const unsigned char id = worldAt(m, x, y, z).id;
    if (isLiquid(id)) return false;
    if (isDoor(id)) {
        if (!dt.usable) return false;
        std::map<long long, bool>::const_iterator it = dt.clear.find(enc(x, y, z));
        return it != dt.clear.end() && it->second;
    }
    return passOver(id);
}
static bool floorSolid(const MockWorld& m, int x, int y, int z) {
    const unsigned char id = worldAt(m, x, y, z).id;
    if (id == BLOCK_AIR || isLiquid(id)) return false;
    return !passOver(id);
}
static bool standable(const MockWorld& m, int x, int y, int z, const DoorTable& dt) {
    if (y < 1 || y + 1 >= CHUNK_SY) return false;
    if (!cellClear(m, x, y, z, dt)) return false;       // feet
    if (!cellClear(m, x, y + 1, z, dt)) return false;   // head
    if (!floorSolid(m, x, y - 1, z)) return false;
    return true;
}

static bool onRoad(int x, int z) {
    const int mx = x & 15, mz = z & 15;     // 16 is a power of two
    return (mx == 7 || mx == 8 || mz == 7 || mz == 8);
}

// Bounded flood fill over standable cells. The window is the village cell plus a
// margin and the cell cap stops a runaway fill; both are reported when hit so a
// capped run can never be read as a pass.
struct Fill {
    int  cells, roadSteps;
    bool capped;
    std::set<long long> visited;
};

static Fill flood(const MockWorld& m, int sx, int sy, int sz, const DoorTable& dt,
                  int x0, int x1, int z0, int z1, int cap) {
    Fill f; f.cells = 0; f.roadSteps = -1; f.capped = false;
    if (!standable(m, sx, sy, sz, dt)) return f;
    std::map<long long, int> dist;
    std::vector<int> qx, qy, qz;
    dist[enc(sx, sy, sz)] = 0;
    qx.push_back(sx); qy.push_back(sy); qz.push_back(sz);
    f.visited.insert(enc(sx, sy, sz));
    static const int dx[4] = { 1, -1, 0, 0 };
    static const int dz[4] = { 0, 0, 1, -1 };
    for (size_t head = 0; head < qx.size(); head++) {
        const int cx = qx[head], cy = qy[head], cz = qz[head];
        const int d = dist[enc(cx, cy, cz)];
        if (f.roadSteps < 0 && onRoad(cx, cz)) f.roadSteps = d;
        if ((int)qx.size() >= cap) { f.capped = true; break; }
        for (int i = 0; i < 4; i++)
        for (int dy = 1; dy >= -4; dy--) {          // one up, up to four down
            const int nx = cx + dx[i], ny = cy + dy, nz = cz + dz[i];
            if (nx < x0 || nx > x1 || nz < z0 || nz > z1) continue;
            const long long k = enc(nx, ny, nz);
            if (dist.find(k) != dist.end()) continue;
            if (!standable(m, nx, ny, nz, dt)) continue;
            dist[k] = d + 1;
            f.visited.insert(k);
            qx.push_back(nx); qy.push_back(ny); qz.push_back(nz);
        }
    }
    f.cells = (int)qx.size();
    return f;
}

// ---------------------------------------------------------------------------
// One house door.
// ---------------------------------------------------------------------------
struct Report {
    int  doorX, doorY, doorZ, dir;
    int  outX, outZ, roomX, roomZ;
    int  outSteps, roomCells, roomReached;
    char passageAxis;
    bool okDoor, okOutside, okRoad, okInside, okSealed, okBuried, okEave;
    bool okAxis, openPasses, shutBlocks, okDoorWorks;
    char why[768];
};

static void why(Report& r, const char* s) {
    const size_t n = strlen(r.why);
    if (n && n + 2 < sizeof(r.why)) { r.why[n] = ';'; r.why[n + 1] = ' '; r.why[n + 2] = 0; }
    if (strlen(r.why) + 1 < sizeof(r.why))
        strncat(r.why, s, sizeof(r.why) - strlen(r.why) - 1);
}
static void whyi(Report& r, const char* fmt, int a, int b) {
    char buf[240];
    snprintf(buf, sizeof(buf), fmt, a, b);
    why(r, buf);
}

static Report checkDoor(const MockWorld& m, int x, int y, int z,
                        int x0, int x1, int z0, int z1) {
    static const int nx[4] = { 1, -1, 0, 0 };
    static const int nz[4] = { 0, 0, 1, -1 };

    Report r;
    memset(&r, 0, sizeof(r));
    r.doorX = x; r.doorY = y; r.doorZ = z;
    r.outSteps = -1;
    r.passageAxis = '?';
    r.why[0] = 0;

    // ---- [a] the door block itself -----------------------------------------
    const Voxel lo = worldAt(m, x, y, z);
    const Voxel up = worldAt(m, x, y + 1, z);
    r.dir = lo.data & 3;
    const bool bothHalves = (lo.id == BLOCK_DOOR_WOOD) && (up.id == BLOCK_DOOR_WOOD);
    const bool topFlagged = bothHalves && ((up.data & 8) != 0);
    const bool sameFacing = bothHalves && ((up.data & 3) == r.dir);
    const bool footed = floorSolid(m, x, y - 1, z);      // canSurvive, lower half
    r.okDoor = bothHalves && topFlagged && sameFacing && footed;
    if (!bothHalves) why(r, "no wooden door with both halves at the door cell");
    if (!topFlagged) why(r, "top half has no bit-3 flag (not an upper door half)");
    if (!sameFacing) why(r, "top half facing differs from the lower half");
    if (!footed)     why(r, "no solid block under the door: it would pop off");

    // ---- which way does the doorway run? ------------------------------------
    // Classify the four neighbours with the door as an obstruction, so the split
    // does not depend on the door at all.
    DoorTable blocked; blocked.usable = false;
    Fill nf[4];
    bool seekable[4];
    for (int i = 0; i < 4; i++) {
        const int ax = x + nx[i], az = z + nz[i];
        seekable[i] = standable(m, ax, y, az, blocked);
        nf[i] = seekable[i] ? flood(m, ax, y, az, blocked, x0, x1, z0, z1, 8000) : Fill();
        if (!seekable[i]) { nf[i].cells = 0; nf[i].roadSteps = -1; nf[i].capped = false; }
    }

    int out = -1, room = -1;
    for (int i = 0; i < 4; i++)
        if (nf[i].roadSteps >= 0 && nf[i].cells > 24) { out = i; break; }
    if (out < 0) {
        for (int i = 0; i < 4; i++)
            if (seekable[i] && (out < 0 || nf[i].cells > nf[out].cells)) out = i;
        why(r, "no side of the door reaches the village road");
    }
    if (out >= 0)
        for (int i = 0; i < 4; i++) {
            if (i == out || !seekable[i]) continue;
            if (nf[i].roadSteps >= 0) continue;                  // another road side
            if (nf[i].cells < 4 || nf[i].cells > 64) continue;   // not a room
            room = i;
            break;
        }

    const bool opposite = (out >= 0 && room >= 0 &&
                           nx[out] == -nx[room] && nz[out] == -nz[room]);
    r.okAxis = opposite;
    if (out < 0 || room < 0)
        why(r, "could not identify both an outside and an enclosed room at the door");
    else if (!opposite)
        why(r, "the room is not opposite the outside: there is no straight doorway");
    else
        r.passageAxis = (nx[out] != 0) ? 'x' : 'z';

    if (out >= 0) { r.outX = x + nx[out]; r.outZ = z + nz[out]; }
    if (room >= 0) { r.roomX = x + nx[room]; r.roomZ = z + nz[room]; }

    // ---- [f] does the door actually work? (engine box) ---------------------
    // A door has two states and both have to behave. The generated door is SHUT
    // (bit 4 clear), but the player can toggle it, so the doorway is usable if
    // either state lets a player through -- and the door is *correct* only if the
    // open state lets the player through and the shut state does not.
    Box shutBox, openBox;
    const bool haveBoxes = doorBox(r.dir, false, &shutBox) && doorBox(r.dir, true, &openBox);
    r.openPasses = r.shutBlocks = r.okDoorWorks = false;
    bool shutPasses = true;
    if (!haveBoxes) {
        why(r, "tileShapeBoxes() gave no box for the door");
    } else if (r.passageAxis != '?') {
        r.openPasses = boxAllowsPassage(openBox, r.passageAxis);
        shutPasses   = boxAllowsPassage(shutBox,  r.passageAxis);
        r.shutBlocks = !shutPasses;
        r.okDoorWorks = r.openPasses && r.shutBlocks;
        const char crossAxis = (r.passageAxis == 'x') ? 'z' : 'x';
        int legal0 = 0, legal1 = 0;
        legalDirsFor(r.passageAxis, &legal0, &legal1);
        const float openA = (crossAxis == 'z') ? openBox.z0 : openBox.x0;
        const float openE = (crossAxis == 'z') ? openBox.z1 : openBox.x1;
        const float shutA = (crossAxis == 'z') ? shutBox.z0 : shutBox.x0;
        const float shutE = (crossAxis == 'z') ? shutBox.z1 : shutBox.x1;
        if (!r.openPasses) {
            char buf[300];
            snprintf(buf, sizeof(buf),
                     "dir %d swings the OPEN panel to a %c-crossing slab %.3f..%.3f, "
                     "sealing a passage that runs along %c (needs dir %d or %d)",
                     r.dir, crossAxis, openA, openE, r.passageAxis, legal0, legal1);
            why(r, buf);
        }
        if (!r.shutBlocks) {
            char buf[300];
            snprintf(buf, sizeof(buf),
                     "dir %d leaves the SHUT panel %c-thin at %.3f..%.3f, i.e. "
                     "parallel to a passage that runs along %c, so the house "
                     "cannot be closed (needs dir %d or %d)",
                     r.dir, crossAxis, shutA, shutE, r.passageAxis, legal0, legal1);
            why(r, buf);
        }
    }

    // ---- walkable fills, using the door's own box --------------------------
    if (out >= 0) {
        // The generated door is shut; the player can also open it. The doorway is
        // usable if either state lets a player through, so take the union.
        DoorTable usable;
        usable.usable = true;
        const bool passHere = r.openPasses || shutPasses;
        usable.clear[enc(x, y, z)]     = passHere;
        usable.clear[enc(x, y + 1, z)] = passHere;

        // ---- [b] the outside cell is standable ------------------------------
        r.okOutside = standable(m, r.outX, y, r.outZ, usable);
        if (!r.okOutside) why(r, "the cell outside the door is not standable");

        // ---- [c] a bounded walk reaches the road, [d] and the interior ------
        const Fill walk = flood(m, r.outX, y, r.outZ, usable, x0, x1, z0, z1, 8000);
        r.outSteps = walk.roadSteps;
        r.okRoad = walk.roadSteps >= 0 && walk.roadSteps <= 48 && !walk.capped;
        if (walk.roadSteps < 0)
            why(r, "no path of standable cells from the door to the village road");
        else if (walk.roadSteps > 48)
            whyi(r, "the road is %d steps away (bound 48)", walk.roadSteps, 0);
        if (walk.capped) why(r, "the walk flood fill hit the cell cap");

        if (room >= 0) {
            const Fill& rs = nf[room];
            r.roomCells = rs.cells;
            r.roomReached = 0;
            for (std::set<long long>::const_iterator it = rs.visited.begin();
                 it != rs.visited.end(); ++it)
                if (walk.visited.find(*it) != walk.visited.end()) r.roomReached++;
            const bool enters = (walk.visited.find(enc(r.roomX, y, r.roomZ)) != walk.visited.end());
            r.okInside = enters && r.roomReached >= rs.cells;
            if (!enters) why(r, "the doorway does not open into the room");
            else if (r.roomReached < rs.cells)
                whyi(r, "only %d of the room's cells are reachable through the door",
                     r.roomReached, rs.cells);
        } else {
            r.okInside = false;
        }

        // [d2] with the door as an obstruction the room must be sealed off from
        // outside: that is what proves the walls, ceiling and roof are tight.
        int leaked = 0;
        if (room >= 0)
            for (std::set<long long>::const_iterator it = nf[room].visited.begin();
                 it != nf[room].visited.end(); ++it)
                if (nf[out].visited.find(*it) != nf[out].visited.end()) leaked++;
        r.okSealed = (room >= 0) && leaked == 0;
        if (leaked)
            whyi(r, "%d room cells are reachable from outside with the door shut "
                    "(wall/ceiling/roof leak)", leaked, 0);

        // ---- [e] not buried, and the eave stops after one block -------------
        const bool head1 = !floorSolid(m, r.outX, y + 1, r.outZ);
        const bool head2 = !floorSolid(m, r.outX, y + 2, r.outZ);
        r.okBuried = head1 && head2;
        if (!head1) why(r, "the cell above the outside door cell is solid (doorway buried)");
        if (!head2) why(r, "the second cell above the outside door cell is solid");

        int eaveY = -1;
        for (int yy = y + 3; yy <= y + 12; yy++)
            if (floorSolid(m, r.outX, yy, r.outZ)) { eaveY = yy; break; }
        r.okEave = false;
        if (eaveY < 0) {
            why(r, "no roof over the door approach at all");
        } else {
            const int ox = nx[out], oz = nz[out];
            const bool further = floorSolid(m, r.outX + ox, eaveY, r.outZ + oz);
            r.okEave = r.okBuried && !further;
            if (further)
                whyi(r, "the roof overhangs further than one block (solid at y=%d one "
                        "cell out from the doorway)", eaveY, 0);
        }
    }
    return r;
}

// ---------------------------------------------------------------------------
// Driver.
// ---------------------------------------------------------------------------
static int checks = 0, bad = 0;
static void ck(const char* n, bool c) {
    checks++;
    if (!c) { bad++; printf("  FAIL %s\n", n); }
    else printf("  ok   %s\n", n);
}

struct Tally {
    int villages, doors, doorBad, walkBad, sealBad, worksBad;
    // Failure signatures, so 190 identical defects print as one line with a count
    // and a sample coordinate instead of 190 copies.
    std::map<std::string, std::pair<int, std::string> > sigs;
    std::map<std::string, int> shown;   // worked examples printed per signature
};

static Tally collect(const char* label, const unsigned* seeds, int seedN,
                     int relief, int cellMax) {
    Tally t;
    t.villages = t.doors = t.doorBad = t.walkBad = t.sealBad = t.worksBad = 0;
    printf("%s\n", label);
    for (int si = 0; si < seedN; si++)
    for (int cellX = 0; cellX <= cellMax; cellX++)
    for (int cellZ = 0; cellZ <= cellMax; cellZ++) {
        MockWorld m; m.baseHeight = 70; m.relief = relief;
        genVillage(m, seeds[si], cellX, cellZ);
        if (m.writes.empty()) continue;
        t.villages++;
        int vbx = 0, vbz = 0;
        structureVillageCellOrigin(seeds[si], cellX, cellZ, &vbx, &vbz);
        const int x0 = vbx * CHUNK_SX - 4;
        const int z0 = vbz * CHUNK_SZ - 4;
        const int x1 = x0 + 3 * CHUNK_SX + 8;
        const int z1 = z0 + 3 * CHUNK_SZ + 8;
        std::vector<long long> keys;      // door lower halves, in a stable order
        for (std::map<long long, Voxel>::const_iterator it = m.writes.begin();
             it != m.writes.end(); ++it)
            if (it->second.id == BLOCK_DOOR_WOOD && !(it->second.data & 8))
                keys.push_back(it->first);
        // Full per-door detail for the first village cell; after that only the
        // doors that fail plus a signature-keyed defect list, so the output stays
        // readable while every defect is still listed with its coordinates.
        const bool detail = (t.villages == 1);
        for (size_t i = 0; i < keys.size(); i++) {
            const Report r = checkDoor(m, decX(keys[i]), decY(keys[i]), decZ(keys[i]),
                                       x0, x1, z0, z1);
            t.doors++;
            const bool walkOk = r.okOutside && r.okRoad && r.okInside && r.okBuried && r.okEave;
            const bool doorOk = r.okAxis && r.okDoorWorks;
            if (!r.okDoor) t.doorBad++;
            if (!walkOk) t.walkBad++;
            if (!r.okSealed) t.sealBad++;
            if (!doorOk) t.worksBad++;
            // "walk" is whether the player can get in at all (the shut door can
            // leak, so this alone does not make the door good); "door" is whether
            // the door behaves like a door in both of its states.
            // Print the first village cell in full, then at most two examples of
            // each distinct failure, and count the rest: 377 identical defects must
            // not bury the summary.
            const bool noisy = !walkOk || !r.okDoor || !r.okSealed || !doorOk;
            const bool interesting = detail || noisy;
            // Two worked examples per failure signature, then just the counter:
            // the same door defect repeats on every house in every village.
            std::string sigKey;
            if (noisy && !detail) {
                char k[96];
                snprintf(k, sizeof(k), "dir%c%c%s%s", '0' + r.dir,
                         (r.passageAxis == '?' ? '?' : r.passageAxis),
                         r.openPasses ? "" : "-openBlocks",
                         r.shutBlocks ? "" : "-shutLeaks");
                sigKey = k;
            }
            const bool showThis = detail || (noisy && t.shown[sigKey] < 1);
            if (showThis && noisy && !detail) t.shown[sigKey]++;
            if (interesting && showThis) {
                printf("  [%2zu/%d] seed=%-7u cell=(%d,%d) door(%4d,%3d,%4d) dir=%d "
                       "passage=%c room=%2d/%2d road=%2d | "
                       "a=%s b=%s c=%s d=%s e=%s | walk=%s door=%s (open %s, shut %s)\n",
                       i + 1, (int)keys.size(), seeds[si], cellX, cellZ,
                       r.doorX, r.doorY, r.doorZ, r.dir, r.passageAxis,
                       r.roomReached, r.roomCells, r.outSteps,
                       r.okDoor ? "ok" : "FAIL", r.okOutside ? "ok" : "FAIL",
                       r.okRoad ? "ok" : "FAIL", r.okInside ? "ok" : "FAIL",
                       (r.okBuried && r.okEave) ? "ok" : "FAIL",
                       walkOk ? "ok" : "FAIL", doorOk ? "ok" : "FAIL",
                       r.openPasses ? "passes" : "BLOCKS",
                       r.shutBlocks ? "covers" : "LEAKS");
                if (r.why[0]) printf("        why: %s\n", r.why);
            }
            if (!doorOk) {
                // One signature per distinct failure shape, carrying a sample.
                char sig[128];
                snprintf(sig, sizeof(sig), "dir%c%c%s%s", '0' + r.dir,
                         (r.passageAxis == '?' ? '?' : r.passageAxis),
                         r.openPasses ? "" : "-openBlocks",
                         r.shutBlocks ? "" : "-shutLeaks");
                std::map<std::string, std::pair<int, std::string> >::iterator it =
                    t.sigs.find(sig);
                if (it == t.sigs.end()) {
                    char where[160];
                    snprintf(where, sizeof(where),
                             "seed=%u cell=(%d,%d) door(%d,%d,%d)", seeds[si], cellX,
                             cellZ, r.doorX, r.doorY, r.doorZ);
                    t.sigs[sig] = std::make_pair(1, std::string(where));
                } else {
                    it->second.first++;
                }
            }
        }
    }
    printf("  -> %d village cells, %d doors: %d door-block, %d walk, %d seal, "
           "%d door-works defects\n", t.villages, t.doors, t.doorBad, t.walkBad,
           t.sealBad, t.worksBad);
    for (std::map<std::string, std::pair<int, std::string> >::const_iterator it =
             t.sigs.begin(); it != t.sigs.end(); ++it)
        printf("  DEFECT %-28s x%-4d first at %s\n", it->first.c_str(),
               it->second.first, it->second.second.c_str());
    printf("\n");
    return t;
}

int main() {
    // Pin the engine's door-box convention first: if tile_shapes.cpp ever changes,
    // this fails loudly instead of silently re-basing every verdict below.
    printf("=== [0] engine door-box self-check (tileShapeBoxes) ===\n");
    {
        for (int d = 0; d < 4; d++) {
            Box c, o;
            if (!doorBox(d, false, &c) || !doorBox(d, true, &o)) {
                printf("  no box for dir %d\n", d);
                checks++; bad++;
                continue;
            }
            printf("  dir %d  shut: x %.4f..%.4f z %.4f..%.4f   open: x %.4f..%.4f "
                   "z %.4f..%.4f\n", d, c.x0, c.x1, c.z0, c.z1, o.x0, o.x1, o.z0, o.z1);
        }
        Box c0, o0, c1, o1;
        doorBox(0, false, &c0); doorBox(0, true, &o0);
        doorBox(1, false, &c1); doorBox(1, true, &o1);
        ck("engine: shut dir 0 is a thin plate in x", c0.x1 - c0.x0 < 0.5f && c0.z1 - c0.z0 > 0.9f);
        ck("engine: open dir 0 is a thin plate in z", o0.z1 - o0.z0 < 0.5f && o0.x1 - o0.x0 > 0.9f);
        ck("engine: shut dir 1 is a thin plate in z", c1.z1 - c1.z0 < 0.5f && c1.x1 - c1.x0 > 0.9f);
        ck("engine: open dir 1 is a thin plate in x", o1.x1 - o1.x0 < 0.5f && o1.z1 - o1.z0 > 0.9f);
        // The pair that decides the village: for a passage the player crosses
        // along x, dir 0/2 gives a shut panel thin in x (a real closed door) and
        // an open panel swung out of the way. dir 1/3 is the 90-degree case, where
        // shut LEAKS (the panel lies parallel to the passage) and open BLOCKS.
        ck("engine: dir 0 shut covers an x-running passage", boxBlocksPassage(c0, 'x'));
        ck("engine: dir 0 open lets a player through x",      boxAllowsPassage(o0, 'x'));
        ck("engine: dir 1 shut leaks an x-running passage",   boxAllowsPassage(c1, 'x'));
        ck("engine: dir 1 open blocks an x-running passage",  boxBlocksPassage(o1, 'x'));
    }

    const unsigned seedsA[] = { 12345u, 7u, 99u, 4242u };
    const unsigned seedsB[] = { 12345u, 7u, 99u };

    printf("\n=== [1] flat ground: road -> doorway -> interior ===\n");
    const Tally flat = collect("  4 seeds x 4x4 village cells, flat grass at y=70",
                               seedsA, 4, 0, 3);
    if (flat.walkBad == 0 && flat.worksBad > 0)
        printf("  NOTE: the doorway is walkable ONLY because the shut door leaks.\n"
               "        The houses are enterable, but the door itself is unusable:\n"
               "        it cannot be shut (the panel lies along the wall, not across\n"
               "        the opening) and it cannot be opened (opening it swings the\n"
               "        panel ACROSS the doorway, sealing it).\n\n");
    ck("villages generate", flat.villages > 0);
    ck("houses with a door were found", flat.doors > 0);
    ck("[a] every door has both halves, a bit-3 top half and a solid footing",
       flat.doorBad == 0);
    ck("[b,c,d,e] every doorway is standable outside, reaches the road within the "
       "step bound, opens into its room, is unburied and has a 1-block eave",
       flat.walkBad == 0);
    ck("[d] every room is sealed when the door is treated as an obstruction",
       flat.sealBad == 0);
    ck("[f] every door's own collision box works: open lets a player through, "
       "shut covers the opening", flat.worksBad == 0);

    printf("=== [2] sloped ground (1..3 block ripple) ===\n");
    const Tally sloped = collect("  3 seeds x 4x4 village cells, ripple 0..3",
                                 seedsB, 3, 3, 3);
    if (sloped.walkBad == 0 && sloped.doorBad == 0)
        ck("sloped ground keeps every doorway walkable", true);
    else
        printf("  NOTE: %d of %d doors on sloped ground are not walkable "
               "(reported; the flat case is the required proof)\n",
               sloped.walkBad, sloped.doors);

    printf("=== SUMMARY ===\n");
    printf("  villages %d + %d, doors %d + %d\n", flat.villages, sloped.villages,
           flat.doors, sloped.doors);
    printf("  [a]   door blocks                  : %s\n",
           (flat.doorBad + sloped.doorBad) ? "DEFECTS" : "ok");
    printf("  [b-e] walking road -> house        : %s\n",
           (flat.walkBad + sloped.walkBad) ? "DEFECTS" : "ok");
    printf("  [d]   room sealed (door as wall)   : %s\n",
           (flat.sealBad + sloped.sealBad) ? "DEFECTS" : "ok");
    printf("  [f]   door collision box correct   : %s\n",
           (flat.worksBad + sloped.worksBad) ? "DEFECTS" : "ok");
    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", checks - bad, bad, checks);
    return bad ? 1 : 0;
}
