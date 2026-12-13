#!/bin/sh
# Host build (g++, not PSP) for the village walkability proof.
#
# Links the real structure generator (structures.cpp + the feature files, the
# same set tools/struct_test/build_and_run.sh uses) behind a mocked terrain, plus
# the engine's REAL tile_shapes.cpp so the door collision box is measured from
# project code rather than reimplemented. No World/Level, no PSP SDK.
#
# tile_shapes.cpp needs three symbols that nothing on this path reaches:
# fireCanBurn(), chestShapeBox(), Tile::tiles[] and g_edgeColumn -- the test
# defines them itself (see the top of village_access_test.cpp).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
SRC="$ROOT/src"; [ -d "$SRC" ] || SRC="$ROOT/mcpsp/src"
CXX=${CXX:-g++}
FLAGS="-std=c++11 -O2 -Wall -Wno-unused-parameter -I$SRC -I$ROOT"

$CXX $FLAGS -o "$HERE/village_access_test" \
    "$HERE/village_access_test.cpp" \
    "$SRC/world/level/tile/tile_shapes.cpp" \
    "$SRC/world/level/levelgen/structures.cpp" \
    "$SRC/world/level/levelgen/feature_village.cpp" \
    "$SRC/world/level/levelgen/feature_temple.cpp" \
    "$SRC/world/level/levelgen/feature_dungeon.cpp"

# `|| status=$?` matters: with `set -e`, a bare failing command would abort the
# script before the binary was cleaned up.
status=0
"$HERE/village_access_test" || status=$?
rm -f "$HERE/village_access_test"
exit $status
