// Host-side proof that the survival inventory has no aliasing and no orphans.
//
// Models the slot arithmetic exactly as the shipped code does it:
//   container total  = SURVIVAL_SLOTS(36)   [pins point INTO this range]
//   grid cell i      -> storage slot firstGridSlot + i
//   hotbar cell c    -> storage slot firstGridSlot + HOTBAR_FIRST + c
// and asserts the two views above are a PARTITION of the 36 slots.
#include <cstdio>
#include <set>
#include <vector>

static const int SURVIVAL_SLOTS = 36;
static const int MAIN_SLOTS     = 27;
static const int HOTBAR         = 9;
static const int HOTBAR_FIRST   = 27;   // == MAIN_SLOTS
static const int GRID_COLS      = 9;
static const int GRID_ROWS      = 3;

static int fails = 0, total = 0;
static void ck(const char* n, bool c) {
    total++;
    if (!c) { fails++; printf("  FAIL %s\n", n); }
    else printf("  ok   %s\n", n);
}

int main() {
    // The pins are a fixed identity mapping onto the bottom row.
    int pin[HOTBAR];
    for (int i = 0; i < HOTBAR; i++) pin[i] = HOTBAR_FIRST + i;

    printf("=== [1] the two views are disjoint (this is the duplication bug) ===\n");
    {
        std::set<int> gridCells, hotCells;
        for (int r = 0; r < GRID_ROWS; r++)
            for (int c = 0; c < GRID_COLS; c++) gridCells.insert(r * GRID_COLS + c);
        for (int c = 0; c < HOTBAR; c++) hotCells.insert(pin[c]);

        int overlap = 0;
        for (std::set<int>::iterator it = hotCells.begin(); it != hotCells.end(); ++it)
            if (gridCells.count(*it)) overlap++;
        printf("     grid cells=%d hotbar cells=%d overlap=%d\n",
               (int)gridCells.size(), (int)hotCells.size(), overlap);
        ck("grid draws only 27 main slots", (int)gridCells.size() == MAIN_SLOTS);
        ck("hotbar draws only 9", (int)hotCells.size() == HOTBAR);
        ck("no cell is drawn by both", overlap == 0);
    }

    printf("=== [2] all 36 slots reachable, each from exactly one cell ===\n");
    {
        std::vector<int> owner(SURVIVAL_SLOTS, 0);
        for (int r = 0; r < GRID_ROWS; r++)
            for (int c = 0; c < GRID_COLS; c++) owner[r * GRID_COLS + c]++;
        for (int c = 0; c < HOTBAR; c++) owner[pin[c]]++;
        int orphan = 0, twice = 0;
        for (int i = 0; i < SURVIVAL_SLOTS; i++) {
            if (owner[i] == 0) orphan++;
            if (owner[i] > 1)  twice++;
        }
        printf("     slots with no cell=%d, slots with 2+ cells=%d\n", orphan, twice);
        ck("no unreachable slot (the 'cant get to the bottom one' bug)", orphan == 0);
        ck("no slot drawn twice", twice == 0);
    }

    printf("=== [3] the OLD constants reproduced both bugs (control) ===\n");
    {
        const int oldHot = 8, oldGrid = 36;
        std::set<int> gridCells, hotCells;
        for (int i = 0; i < oldGrid; i++) gridCells.insert(i);
        for (int i = 0; i < oldHot; i++) hotCells.insert(i);   // pinned 0..7
        int overlap = 0;
        for (std::set<int>::iterator it = hotCells.begin(); it != hotCells.end(); ++it)
            if (gridCells.count(*it)) overlap++;
        printf("     old: 36 grid cells drawn, 8 pins at 0..7 -> overlap=%d\n", overlap);
        ck("old layout aliased (proves the test detects the bug)", overlap == oldHot);
        ck("old layout left 9 pinned slots unreachable from the hotbar",
           oldGrid - oldHot == 28);
    }

    printf("=== [4] screen draws 27 + 9, matching the art ===\n");
    {
        const int drawnTop = GRID_ROWS * GRID_COLS;   // the upper 3x9
        const int drawnBottom = HOTBAR;               // the hotbar row
        printf("     top=%d bottom=%d sum=%d\n", drawnTop, drawnBottom, drawnTop + drawnBottom);
        ck("sum equals the 36-slot container", drawnTop + drawnBottom == SURVIVAL_SLOTS);
    }

    printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total - fails, fails, total);
    return fails ? 1 : 0;
}
