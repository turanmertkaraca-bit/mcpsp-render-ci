#!/bin/sh
# Host builds (g++, not PSP) for the dungeon/temple chest loot.
#
# Two binaries, because the loot path has two halves that need different things:
#
#   struct_loot_host_test  the tables, the roll, the recorded positions and the
#                          seeds. links only structures.cpp + the feature files,
#                          against mocked terrain -- no World, no Level.
#   struct_loot_fill_test  the deferred fill itself. links the REAL
#                          feature_dungeon_loot.cpp, ChestTileEntity and
#                          FillingContainer against a real heap World, stubbing
#                          only the Level methods (same trick as
#                          tools/te_roundtrip_run.sh).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
SRC="$ROOT/src"; [ -d "$SRC" ] || SRC="$ROOT/mcpsp/src"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
CXX=${CXX:-g++}
FLAGS="-std=c++11 -O1 -Wall -Wno-unused-parameter -I$SRC -I$ROOT"

# The item-existence check reads the ids item.cpp really constructs, extracted
# from the source at build time rather than hard-coded, so it cannot drift.
grep -oE 'new[[:space:]]*[A-Za-z0-9_]*Item[[:space:]]*\([[:space:]]*ITEM_[A-Z0-9_]+' \
    "$SRC/world/item/item.cpp" \
  | sed -E 's/.*\((ITEM_[A-Z0-9_]+).*/\1/' | sort -u > "$TMP/names.txt"
{
    echo '#include "world/item/item.h"'
    echo '#include <cstdio>'
    echo 'int main() {'
    while read -r n; do
        printf '    printf("%%d %s\\n", (int)%s);\n' "$n" "$n"
    done < "$TMP/names.txt"
    echo '    return 0;'
    echo '}'
} > "$TMP/gen_ids.cpp"
$CXX -std=c++11 -O0 -I"$SRC" -I"$ROOT" -o "$TMP/gen_ids" "$TMP/gen_ids.cpp"
"$TMP/gen_ids" > "$TMP/ids.txt"

echo "generated item id list: $(wc -l < "$TMP/ids.txt") ids from item.cpp"
$CXX $FLAGS -o "$TMP/loot_host_test" \
    "$HERE/struct_loot_test.cpp" \
    "$SRC/world/level/levelgen/structures.cpp" \
    "$SRC/world/level/levelgen/feature_village.cpp" \
    "$SRC/world/level/levelgen/feature_temple.cpp" \
    "$SRC/world/level/levelgen/feature_dungeon.cpp"
"$TMP/loot_host_test" "$TMP/ids.txt"

echo
$CXX $FLAGS -o "$TMP/loot_fill_test" \
    "$HERE/struct_loot_fill_test.cpp" \
    "$SRC/world/level/levelgen/structures.cpp" \
    "$SRC/world/level/levelgen/feature_village.cpp" \
    "$SRC/world/level/levelgen/feature_temple.cpp" \
    "$SRC/world/level/levelgen/feature_dungeon.cpp" \
    "$SRC/world/level/levelgen/feature_dungeon_loot.cpp" \
    "$SRC/world/level/tile/entity/tile_entity.cpp" \
    "$SRC/world/level/tile/entity/chest_tile_entity.cpp" \
    "$SRC/world/level/tile/entity/furnace_tile_entity.cpp" \
    "$SRC/world/level/tile/entity/sign_tile_entity.cpp" \
    "$SRC/nbt/tag.cpp" "$SRC/util/data_io.cpp" \
    "$SRC/world/item/item_instance.cpp" \
    "$SRC/world/inventory/filling_container.cpp" \
    "$SRC/world/level/tile/material.cpp"
"$TMP/loot_fill_test"
