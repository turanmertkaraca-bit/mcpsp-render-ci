#!/bin/sh
# Hard world-limit & regression stress test (host g++, zero PSP stubs).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
SRC="$ROOT/src"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

CXX=${CXX:-g++}
FLAGS="-std=c++11 -O1 -Wall -Wno-unused-parameter -ffunction-sections -fdata-sections -Wl,--gc-sections -I$SRC"

$CXX $FLAGS -o "$TMP/world_limits_test" \
    "$HERE/world_limits_test.cpp" \
    "$HERE/host_stubs.cpp" \
    "$SRC/world/level/block_store.cpp" \
    "$SRC/world/level/light_store.cpp" \
    "$SRC/client/renderer/tile/mesh_block.cpp" \
    "$SRC/world/level/levelgen/structures.cpp" \
    "$SRC/world/level/levelgen/feature_village.cpp" \
    "$SRC/world/level/levelgen/feature_temple.cpp" \
    "$SRC/world/level/levelgen/feature_dungeon.cpp" \
    "$SRC/world/level/storage/tile_entity_storage.cpp" \
    "$SRC/world/level/tile/entity/tile_entity.cpp" \
    "$SRC/world/level/tile/entity/chest_tile_entity.cpp" \
    "$SRC/world/level/tile/entity/furnace_tile_entity.cpp" \
    "$SRC/world/level/tile/entity/sign_tile_entity.cpp" \
    "$SRC/nbt/tag.cpp" \
    "$SRC/util/data_io.cpp" \
    "$SRC/world/item/item_instance.cpp" \
    "$SRC/world/inventory/filling_container.cpp" \
    "$SRC/world/level/tile/material.cpp"

"$TMP/world_limits_test"

# Regression guard: PSP_HEAP_SIZE_KB(-1024) leaves <1MB in sceKernelTotalFreeMemSize(),
# so chunk_build.cpp & lod_horizon.cpp MUST NEVER use sceKernelTotalFreeMemSize() to gate meshes!
if grep -h "sceKernelTotalFreeMemSize" "$SRC/world/level/chunk/chunk_build.cpp" "$SRC/client/renderer/level/lod_horizon.cpp" | grep -qv "^[[:space:]]*//"; then
    echo "  FAIL sceKernelTotalFreeMemSize() must not gate chunk/LOD meshing on PSP!"
    exit 1
fi
echo "  ok   chunk_build.cpp & lod_horizon.cpp do not gate meshes on sceKernelTotalFreeMemSize()"
