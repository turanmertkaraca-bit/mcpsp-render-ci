#!/bin/sh
# Host build (g++, not PSP): stations the structure generator behind mocked terrain.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
SRC="$ROOT/src"; [ -d "$SRC" ] || SRC="$ROOT/mcpsp/src"
g++ -std=c++11 -O2 -Wall -Wno-unused-parameter -I"$SRC" -I"$ROOT" \
    -o "$HERE/struct_host_test" \
    "$HERE/struct_host_test.cpp" \
    "$SRC/world/level/levelgen/structures.cpp" \
    "$SRC/world/level/levelgen/feature_village.cpp" \
    "$SRC/world/level/levelgen/feature_temple.cpp" \
    "$SRC/world/level/levelgen/feature_dungeon.cpp"
exec "$HERE/struct_host_test"
