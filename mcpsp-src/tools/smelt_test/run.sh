#!/bin/sh
# Build + run the MCPSP smelting parity test on the HOST (g++, not PSP).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
# tools/smelt_test -> tools -> mcpsp (the project), so src is two levels up.
ROOT=$(cd "$HERE/../.." && pwd)
SRC="$ROOT/src"
[ -d "$SRC" ] || SRC="$ROOT/mcpsp/src"

g++ -std=c++11 -O1 -g -Wall -Wno-unused-parameter \
    -I"$SRC" \
    -o "$HERE/smelt_parity_test" \
    "$HERE/smelt_parity_test.cpp" \
    "$SRC/world/level/tile/entity/furnace_tile_entity.cpp" \
    "$SRC/world/level/tile/entity/tile_entity.cpp" \
    "$SRC/world/level/tile/material.cpp" \
    "$SRC/world/item/item_instance.cpp"

cd "$ROOT"
exec "$HERE/smelt_parity_test"
