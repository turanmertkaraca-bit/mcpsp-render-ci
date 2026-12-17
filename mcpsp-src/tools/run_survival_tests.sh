#!/bin/sh
# All offline survival proofs. These run on the HOST and always regenerate their
# expectations from the real src/, so they cannot silently drift.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
rc=0
echo "=== hunger / FoodStats (1.7.10 semantics) ==="
bash "$HERE/food_test/run.sh" | tail -3 || rc=1
echo
echo "=== smelting / fuel parity (verified against the 1.7.10 client.jar) ==="
bash "$HERE/smelt_test/run.sh" | grep -E 'RESULT|ALL CHECKS' || rc=1
echo
echo "=== tile-entity persistence (chest/furnace/sign round trip) ==="
bash "$HERE/te_roundtrip_run.sh" | tail -2 || rc=1
echo
echo "=== inventory cursor + squeeze chord (no emulator needed) ==="
if g++ -std=c++11 -O1 -Wall -I "$HERE/../src" -o /tmp/inv_nav_test "$HERE/inv_nav_test.cpp" 2>/dev/null; then
    /tmp/inv_nav_test | tail -2 || rc=1
else
    echo "  (inv_nav_test failed to build)"; rc=1
fi
echo "=== inventory slot algebra (no emulator needed) ==="
if g++ -std=c++11 -O1 -Wall -o /tmp/inv_test "$HERE/inv_test/inv_test.cpp" 2>/dev/null; then
    /tmp/inv_test | tail -2 || rc=1
else
    echo "  (inv_test failed to build)"; rc=1
fi
echo
echo "=== village walkability (doors, road access, sealed interiors) ==="
if [ -x "$HERE/village_access_run.sh" ]; then bash "$HERE/village_access_run.sh" | grep -E 'RESULT' || rc=1
else echo "  (village_access_run.sh not present)"; fi
echo
echo "=== structure determinism + placement ==="
if [ -x "$HERE/struct_test/build_and_run.sh" ]; then bash "$HERE/struct_test/build_and_run.sh" | tail -3 || rc=1
else echo "  (struct_test not present)"; fi
echo "=== dungeon/temple chest loot (tables, roll, deferred chest fill) ==="
if [ -x "$HERE/struct_loot_test_run.sh" ]; then bash "$HERE/struct_loot_test_run.sh" | grep -E 'RESULT' || rc=1
else echo "  (struct_loot_test_run.sh not present)"; fi
echo "=== item icon reachability (no blank hotbar cells) ==="
if g++ -std=c++11 -O1 -Wall -I "$HERE/../src" -o /tmp/icon_fallback_test \
        "$HERE/icon_fallback_test.cpp" -lz 2>/dev/null; then
    ( cd "$HERE/.." && /tmp/icon_fallback_test | tail -3 ) || rc=1
else
    echo "  (icon_fallback_test failed to build)"; rc=1
fi
echo
echo "=== world limits, cave occlusion, far TEs & animals ==="
if [ -x "$HERE/world_limits_test_run.sh" ]; then bash "$HERE/world_limits_test_run.sh" | grep -E "RESULT|  ok|FAIL" || rc=1
else echo "  (world_limits_test_run.sh not present)"; fi

echo
echo "=== v2.0 proximity culling, streaming, sprint/FOV, weather, XP & enchanting ==="
if [ -f "$HERE/v2_polish_test_run.sh" ]; then bash "$HERE/v2_polish_test_run.sh" | grep -E "v2_polish_test|RESULT|FAIL" || rc=1
else echo "  (v2_polish_test_run.sh not present)"; fi

exit $rc
