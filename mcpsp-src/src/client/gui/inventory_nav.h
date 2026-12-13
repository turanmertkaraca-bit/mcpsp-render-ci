// Inventory cursor geometry and navigation.
//
// This exists as a separate, dependency-free header for one reason: the cursor
// was unreachable on the hotbar row for a long time, and that class of bug --
// "the logic says slot 30 but the screen only ever moves to 26" -- is pure
// arithmetic. It needs no GPU, no emulator and no Level, so it is testable on
// the host in milliseconds (tools/inv_nav_test). Both the renderer and the input
// handler call these same functions, so a test passing here means the shipped
// hit-test and the shipped nav agree, not that a copy of them does.
//
// COORDINATES. Everything here is in GUI units, the same space as the
// constants in inventory_ui.cpp and the panel art. The panel is 176x166; the
// caller adds the panel origin (px,py) and multiplies by the GUI scale S.
//
// WHY THE CURSOR IS A SINGLE 0..35 INDEX. The container is 36 slots and the
// screen draws all 36 of them: slots 0..26 as the 3x9 main grid and slots
// 27..35 as the hotbar row. Navigation is therefore one index over one
// contiguous run of slots, and row 3 is simply the fourth row -- which is what
// makes "down from the bottom grid row lands on the hotbar" fall out for free
// instead of needing a special case that can be forgotten.

#ifndef MCPSP_CLIENT_GUI_INVENTORY_NAV_H
#define MCPSP_CLIENT_GUI_INVENTORY_NAV_H

namespace invnav {

// Mirrors Inventory::SURVIVAL_SLOTS / MAIN_SLOTS / HOTBAR_FIRST and
// player.h's INV_COLS / INV_GRID_ROWS. Kept as literals so this header pulls in
// no engine state; inv_nav_test asserts they still agree with those sources.
static const int COLS          = 9;
static const int MAIN_ROWS     = 3;
static const int MAIN_SLOTS    = COLS * MAIN_ROWS;   // 27
static const int HOTBAR_N      = 9;   // size of the hotbar row (bar cells)
static const int TOTAL_SLOTS   = MAIN_SLOTS + HOTBAR_N;      // 36
static const int HOTBAR_FIRST  = MAIN_SLOTS;                 // 27

// --- panel geometry (GUI units, from the 176x166 inventory panel art) -------
static const float GRID_X    =   8.0f;   // interior x of column 0
static const float GRID_Y0   =  84.0f;   // interior y of main-grid row 0
static const float HOTBAR_Y  = 142.0f;   // interior y of the hotbar row
static const float PITCH     =  18.0f;   // slot-to-slot step (16px + 2px gutter)
static const float SLOT      =  16.0f;   // drawable interior
static const float RECESS    =  18.0f;   // the art's 18x18 recess
static const float PANEL_W   = 176.0f;
static const float PANEL_H   = 166.0f;

static inline bool inRange(int idx) { return idx >= 0 && idx < TOTAL_SLOTS; }

// Which row of the screen a slot index occupies: 0..2 for the main grid and 3
// for the hotbar row.
static inline int rowOf(int idx) { return idx / COLS; }

static inline int colOf(int idx) { return idx % COLS; }

static inline bool isHotbarRow(int idx) { return rowOf(idx) >= MAIN_ROWS; }

// The 16x16 icon origin for a slot, relative to the panel origin. The hotbar
// row is not on the main grid's 18px pitch: the panel art puts it lower, so
// this is a genuine lookup and not `GRID_Y0 + row * PITCH`.
static inline void iconOrigin(int idx, float& x, float& y) {
    x = GRID_X + colOf(idx) * PITCH;
    y = isHotbarRow(idx) ? HOTBAR_Y : (GRID_Y0 + rowOf(idx) * PITCH);
}

// The 18x18 recess for a slot. The recess is one GUI unit above/left of the
// icon, which is where the cursor frame and the hit-test both want to be.
static inline void recessOrigin(int idx, float& x, float& y) {
    float ix, iy;
    iconOrigin(idx, ix, iy);
    x = ix - 1.0f;
    y = iy - 1.0f;
}

// --- hit-testing -----------------------------------------------------------
// Which slot is under a point in panel space, or -1 for the panel face / the
// gutters between recesses. Point-in-rect, so the 2px gutter between slots
// belongs to no slot: a tap in a gutter must not silently pick a neighbour.
static inline int slotAt(float px, float py) {
    for (int i = 0; i < TOTAL_SLOTS; i++) {
        float rx, ry;
        recessOrigin(i, rx, ry);
        if (px >= rx && px < rx + RECESS && py >= ry && py < ry + RECESS) return i;
    }
    return -1;
}

// --- navigation ------------------------------------------------------------
// Move the cursor by one step. Returns a valid index in 0..35 always.
//
// Vertical movement walks the four screen rows (3 grid rows + the hotbar row),
// so pressing down on the bottom grid row moves into the hotbar -- the fix for
// "the selection box won't go into the bar". Horizontal movement wraps within
// the row it started on rather than walking off the end of the grid, because
// the screen is a 9-wide box and running off it just loses the cursor.
static inline int move(int cursor, int dx, int dy) {
    if (!inRange(cursor)) cursor = 0;

    if (dx) {
        const int row = rowOf(cursor);
        int c = colOf(cursor) + (dx > 0 ? 1 : -1);
        // Wrap inside this row only. The hotbar row is handled by the same
        // code because it is just another row of 9.
        if (c < 0) c = COLS - 1;
        if (c > COLS - 1) c = 0;
        const int n = row * COLS + c;
        // Row 3 has only 9 slots so `n` is always < 36; the guard keeps this
        // function total if COLS ever changes without the row count.
        return inRange(n) ? n : cursor;
    }

    if (dy) {
        const int row = rowOf(cursor) + (dy > 0 ? 1 : -1);
        if (row < 0 || row > MAIN_ROWS) return cursor;   // 0..3 are the real rows
        return row * COLS + colOf(cursor);
    }

    return cursor;
}

// Result of a vertical move that leaves the grid entirely (up from the top
// row), which the input handler routes to the header buttons instead of the
// cursor. Exposed so the handler and the test agree on the boundary.
static inline bool leavesGridUpwards(int cursor, int dy) {
    return dy < 0 && rowOf(cursor) == 0;
}

// --- the shoulder squeeze ---------------------------------------------------
// L is use and R is attack, so "both shoulders are down" cannot mean "open the
// inventory": holding one and tapping the other is the most common input in the
// game. A squeeze only counts if the SECOND shoulder goes down within `window`
// of the FIRST, measured from the first press -- not from "both are down",
// which would fire after any long hold.
//
// Same reasoning as the cursor above: this is a handful of booleans and a
// subtraction, so it lives here where a host test can drive it frame by frame
// instead of needing the emulator. The engine's controlSchemeCombos() is a thin
// wrapper over Squeeze.
struct Squeeze {
    float window;      // seconds allowed between the two presses
    bool  armed;       // a shoulder is down and armedAt is meaningful
    float armedAt;     // when the FIRST shoulder of this gesture went down
    bool  fired;       // this gesture already triggered

    void reset() { armed = false; armedAt = 0.0f; fired = false; }

    // Call once per frame with the combined shoulder bitmask's down state.
    // Returns true on the single frame the squeeze completes.
    bool update(bool anyDown, bool allDown, float now) {
        if (!anyDown) { reset(); return false; }
        if (!armed) { armed = true; armedAt = now; }
        if (fired) return false;
        if (!allDown) return false;
        if (now - armedAt > window) { fired = true; return false; }
        fired = true;
        return true;
    }
};

}  // namespace invnav

#endif
