// Host test for the inventory cursor. No GPU, no emulator, no Level.
//
// g++ -std=c++11 -O1 -I src -o /tmp/inv_nav_test tools/inv_nav_test.cpp
//
// This exists because the cursor could not reach the hotbar row and nothing
// caught it: the bug was arithmetic in a file that also needed a GPU to run, so
// the only way to find it was to boot the emulator and look. These checks run
// in milliseconds and pin the behaviour that was broken.
#include "client/gui/inventory_nav.h"
#include <cstdio>

static int fails = 0, total = 0;
static void ck(const char* what, bool ok) {
    total++;
    if (!ok) { fails++; printf("  FAIL  %s\n", what); }
    else printf("  ok    %s\n", what);
}

int main() {
    using namespace invnav;

    printf("=== [1] constants agree with the shipped container ===\n");
    {
        // Kept in plain numbers so the test does not need inventory.h; the
        // point is to notice when one side changes and the other does not.
        ck("36 slots total",            TOTAL_SLOTS  == 36);
        ck("27 main-grid slots",        MAIN_SLOTS   == 27);
        ck("9 hotbar slots",            HOTBAR_N == 9);
        ck("hotbar starts at 27",       HOTBAR_FIRST == 27);
        ck("rows are 9 wide",           COLS         == 9);
    }

    printf("=== [2] down from the bottom grid row reaches the hotbar ===\n");
    {
        // THE BUG: the cursor stopped at 26. Walk down from the top-left and
        // check we land on row 3 and that it is the hotbar row.
        int c = 0;
        for (int i = 0; i < MAIN_ROWS; i++) c = move(c, 0, +1);
        printf("     start 0 -> three downs -> %d (row %d)\n", c, rowOf(c));
        ck("lands on slot 27",          c == 27);
        ck("slot 27 is the hotbar row", isHotbarRow(c));

        // And from every column of the bottom grid row, not just column 0.
        bool allColumns = true;
        for (int col = 0; col < COLS; col++) {
            const int from = (MAIN_ROWS - 1) * COLS + col;
            const int to   = move(from, 0, +1);
            if (to != HOTBAR_FIRST + col) { allColumns = false; printf("     col %d: %d -> %d\n", col, from, to); }
        }
        ck("every bottom-row column reaches its hotbar cell", allColumns);

        // And the whole hotbar row is reachable, not just its first cell.
        int reached[36] = {0};
        for (int col = 0; col < COLS; col++) reached[move((MAIN_ROWS-1)*COLS+col, 0, +1)] = 1;
        int n = 0;
        for (int i = 0; i < TOTAL_SLOTS; i++) n += reached[i];
        printf("     distinct hotbar cells reachable by one 'down': %d\n", n);
        ck("all 9 hotbar cells reachable", n == 9);
    }

    printf("=== [3] horizontal wrapping stays inside the row ===\n");
    {
        // The hotbar used to have 8 slots, so the last cell was unreachable by
        // 'right' and the wrap landed on the wrong cell. Check the wrap now
        // stays on the horizontal run the cursor is on.
        ck("right off the end of row 0 wraps to 0", move(8, +1, 0) == 0);
        ck("left off the start of row 0 wraps to 8", move(0, -1, 0) == 8);

        // Crucially: wrapping on the hotbar row must stay on the hotbar row,
        // not jump back up into the grid.
        const int lastHot = HOTBAR_FIRST + COLS - 1;   // 35
        const int wrap    = move(lastHot, +1, 0);
        printf("     right from 35 -> %d (row %d)\n", wrap, rowOf(wrap));
        ck("right from 35 wraps to 27",  wrap == HOTBAR_FIRST);
        ck("wrapped cell is still hotbar", isHotbarRow(wrap));
        ck("left from 27 wraps to 35",   move(HOTBAR_FIRST, -1, 0) == 35);
    }

    printf("=== [4] vertical movement is bounded and total ===\n");
    {
        ck("up from the top row leaves the grid", leavesGridUpwards(0, -1));
        ck("up from row 0 col 5 leaves",          leavesGridUpwards(5, -1));
        ck("up from row 1 does not leave",       !leavesGridUpwards(9, -1));
        ck("up from the hotbar does not leave",  !leavesGridUpwards(30, -1));

        // Down from the hotbar must not fall off the bottom of the screen.
        ck("down from the hotbar stays put", move(30, 0, +1) == 30);
        ck("down from 35 stays put",         move(35, 0, +1) == 35);

        // Round trip: down into the hotbar then up returns to the same column.
        bool roundTrip = true;
        for (int col = 0; col < COLS; col++) {
            const int start = 2 * COLS + col;
            if (move(move(start, 0, +1), 0, -1) != start) roundTrip = false;
        }
        ck("down then up returns to the same cell", roundTrip);

        // Every index must survive every direction without going out of range.
        bool inBounds = true;
        for (int i = 0; i < TOTAL_SLOTS; i++)
            for (int d = -1; d <= 1; d += 2) {
                if (!inRange(move(i, d, 0))) inBounds = false;
                if (!inRange(move(i, 0, d))) inBounds = false;
            }
        ck("no move ever produces an out-of-range index", inBounds);
    }

    printf("=== [5] geometry matches the panel art ===\n");
    {
        // The hotbar row is NOT on the main grid's pitch -- the art puts it at
        // y=142 while row 3 of an 18px grid would be 84+54=138. If someone
        // 'simplifies' iconOrigin() to a formula this catches it.
        float hx, hy; iconOrigin(HOTBAR_FIRST, hx, hy);
        printf("     hotbar icon origin = (%.0f, %.0f), grid row 3 would be y=%.0f\n",
               hx, hy, GRID_Y0 + 3 * PITCH);
        ck("hotbar row y is the art's 142", hy == HOTBAR_Y);
        ck("hotbar is not on the grid pitch", hy != GRID_Y0 + 3 * PITCH);

        // Every recess must be inside the panel and must not overlap another.
        bool inside = true, disjoint = true;
        for (int i = 0; i < TOTAL_SLOTS; i++) {
            float rx, ry; recessOrigin(i, rx, ry);
            if (rx < 0 || ry < 0 || rx + RECESS > PANEL_W || ry + RECESS > PANEL_H) inside = false;
            for (int j = i + 1; j < TOTAL_SLOTS; j++) {
                float sx, sy; recessOrigin(j, sx, sy);
                const bool apart = (rx + RECESS <= sx) || (sx + RECESS <= rx) ||
                                   (ry + RECESS <= sy) || (sy + RECESS <= ry);
                if (!apart) { disjoint = false; printf("     %d overlaps %d\n", i, j); }
            }
        }
        ck("all 36 recesses are inside the 176x166 panel", inside);
        ck("no two recesses overlap (no shared pixels = no shared slot)", disjoint);

        // The last column must not overflow the panel.
        float lx, ly; recessOrigin(HOTBAR_FIRST + COLS - 1, lx, ly);
        printf("     last hotbar recess right edge = %.0f (panel %.0f)\n", lx + RECESS, PANEL_W);
        ck("last column fits inside the panel", lx + RECESS <= PANEL_W);
    }

    printf("=== [6] hit-test finds the slot the cursor is drawn on ===\n");
    {
        // The strongest invariant available without a GPU: for every slot, a
        // tap in the middle of its recess must resolve to that same slot. This
        // is what makes 'the selection box' and the thing you can click agree.
        bool agrees = true;
        for (int i = 0; i < TOTAL_SLOTS; i++) {
            float rx, ry; recessOrigin(i, rx, ry);
            const int hit = slotAt(rx + RECESS * 0.5f, ry + RECESS * 0.5f);
            if (hit != i) { agrees = false; printf("     slot %d hit-tests as %d\n", i, hit); }
        }
        ck("centre of every recess hit-tests to its own slot", agrees);

        // The recesses are 18x18 on an 18px pitch, so they tile edge-to-edge:
        // the 2px gutter is INSIDE the recess, not between neighbours. That
        // makes the hit-test a partition of the grid with no dead pixels, so a
        // tap near a boundary lands on a slot instead of doing nothing.
        float ax, ay; iconOrigin(0, ax, ay);
        const int boundary = slotAt(ax + SLOT + 0.5f, ay + SLOT * 0.5f);
        printf("     tap just past slot 0's icon edge -> %d\n", boundary);
        ck("boundary tap resolves to slot 0 (recesses tile)", boundary == 0);

        // Every column boundary must resolve to the cell on its left, i.e. the
        // hit-test never leaves a hole the player can tap into.
        bool noHoles = true;
        for (int c = 0; c + 1 < COLS; c++) {
            float rx, ry; recessOrigin(c, rx, ry);
            if (slotAt(rx + RECESS - 0.5f, ry + RECESS * 0.5f) != c) noHoles = false;
        }
        ck("no dead pixel along the grid's horizontal span", noHoles);

        // Outside the grid (the panel face, the craft area above it) is -1.
        ck("panel face above the grid is no slot", slotAt(GRID_X + 2, 10) == -1);
        ck("far outside the panel is no slot",    slotAt(-5, -5) == -1);

        // The hotbar row specifically: its recesses must be hittable too, which
        // is what a pointer-based inventory would need to select the bar.
        bool hotbarHits = true;
        for (int c = 0; c < COLS; c++) {
            float rx, ry; recessOrigin(HOTBAR_FIRST + c, rx, ry);
            if (slotAt(rx + RECESS * 0.5f, ry + RECESS * 0.5f) != HOTBAR_FIRST + c)
                hotbarHits = false;
        }
        ck("all 9 hotbar recesses are hittable", hotbarHits);
    }

    printf("=== [7] shoulder squeeze: opens only on a deliberate squeeze ===\n");
    {
        // Drive Squeeze frame by frame at 60 Hz, the way controlSchemeCombos
        // sees it. `seq` is a list of (seconds, anyDown, allDown) samples.
        struct Step { float t; bool any; bool all; };

        // helper: run a gesture, return how many frames it fired on
        // no lambdas: keep this C++11-plain so the test builds anywhere
        #define RUN(steps, n, fires, fireCount)                                   \
            do {                                                                  \
                invnav::Squeeze q = { 0.15f, false, 0.0f, false };                \
                (fires) = 0;                                                      \
                for (int i_ = 0; i_ < (n); i_++)                                  \
                    if (q.update((steps)[i_].any, (steps)[i_].all, (steps)[i_].t)) \
                        (fires)++;                                                \
            } while (0)

        // 1. a real squeeze: both shoulders within one frame
        {
            Step g[] = { {0.00f,true,true}, {0.02f,true,true}, {0.50f,true,true}, {0.52f,false,false} };
            int fires = 0;
            RUN(g, 4, fires, 0);
            printf("     squeeze both-at-once -> fired %d time(s)\n", fires);
            ck("a real squeeze opens the inventory", fires == 1);
        }

        // 2. THE REGRESSION: hold L for a second, then tap R. This is "building"
        // and must never open the inventory.
        {
            Step g[70];
            for (int i = 0; i < 60; i++) { g[i].t = i * 0.016f; g[i].any = true; g[i].all = false; }
            g[60].t = 60 * 0.016f; g[60].any = true; g[60].all = true;
            g[61] = g[60]; g[62] = g[60];
            int fires = 0;
            RUN(g, 63, fires, 0);
            printf("     hold L 1s then tap R -> fired %d time(s)\n", fires);
            ck("holding one shoulder then tapping the other does NOT open it", fires == 0);
        }

        // 3. L then R inside the window (a slightly loose squeeze) fires once
        {
            Step g[] = { {0.00f,true,false}, {0.05f,true,true}, {0.10f,true,true}, {0.30f,false,false} };
            int fires = 0;
            RUN(g, 4, fires, 0);
            printf("     L then R 50ms later -> fired %d time(s)\n", fires);
            ck("a squeeze within the window fires", fires == 1);
        }

        // 4. R then L is the same gesture: order must not matter
        {
            Step g[] = { {0.00f,true,false}, {0.04f,true,true}, {0.12f,true,true}, {0.30f,false,false} };
            int fires = 0;
            RUN(g, 4, fires, 0);
            ck("the squeeze works in either order", fires == 1);
        }

        // 5. too slow: second press 300 ms after the first must not fire
        {
            Step g[] = { {0.00f,true,false}, {0.30f,true,true}, {0.34f,true,true}, {0.60f,false,false} };
            int fires = 0;
            RUN(g, 4, fires, 0);
            printf("     second shoulder 300ms late -> fired %d time(s)\n", fires);
            ck("too slow to be a squeeze does not fire", fires == 0);
        }

        // 6. a held squeeze must not re-open every frame
        {
            Step g[40];
            for (int i = 0; i < 40; i++) { g[i].t = i * 0.016f; g[i].any = true; g[i].all = true; }
            int fires = 0;
            RUN(g, 40, fires, 0);
            printf("     squeeze held 640ms -> fired %d time(s)\n", fires);
            ck("a held squeeze fires exactly once", fires == 1);
        }

        // 7. release resets, so a second squeeze works
        {
            Step g[] = { {0.00f,true,true}, {0.05f,false,false},
                         {0.20f,true,true}, {0.25f,false,false} };
            int fires = 0;
            RUN(g, 4, fires, 0);
            printf("     two separate squeezes -> fired %d time(s)\n", fires);
            ck("a second squeeze after release works", fires == 2);
        }
        #undef RUN
    }

    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total - fails, fails, total);
    return fails ? 1 : 0;
}
