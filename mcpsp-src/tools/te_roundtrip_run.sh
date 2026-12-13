#!/bin/sh
# Host-side round-trip test for the tile-entity side file (tile_entity_storage).
#
# Runs on the HOST with g++, not the PSP toolchain: it links the real
# src/world/level/storage/tile_entity_storage.cpp and the real
# ChestTileEntity / FurnaceTileEntity / SignTileEntity / TileEntity save()+load()
# plus the real NBT classes. Only symbols that need World/Level/PSP are faked
# (tools/host_stubs.cpp), so the serialization under test is the shipped code.
#
# Usage:  sh tools/te_roundtrip_run.sh
# Exits 0 when every check passes.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
src="$root/src"
out="${TMPDIR:-/tmp}/te_roundtrip_host"
rm -rf "$out"; mkdir -p "$out"

CXX=${CXX:-g++}
FLAGS="-std=c++11 -Wall -I$src"

# -std=c++11 only because the project's own headers use nullptr/unordered_map;
# the PSP build compiles the same sources with the pspdev g++ defaults.
$CXX $FLAGS -c "$src/world/level/storage/tile_entity_storage.cpp" -o "$out/te_storage.o"
for f in world/level/tile/entity/tile_entity.cpp \
         world/level/tile/entity/chest_tile_entity.cpp \
         world/level/tile/entity/furnace_tile_entity.cpp \
         world/level/tile/entity/sign_tile_entity.cpp \
         nbt/tag.cpp util/data_io.cpp \
         world/item/item_instance.cpp world/inventory/filling_container.cpp \
         world/level/tile/material.cpp; do
    o="$out/$(echo "$f" | tr '/' '_' | sed 's/\.cpp$/.o/')"
    $CXX $FLAGS -c "$src/$f" -o "$o"
done
$CXX $FLAGS -c "$here/te_roundtrip.cpp"       -o "$out/main.o"
$CXX $FLAGS -c "$here/host_stubs.cpp"         -o "$out/stubs.o"

$CXX "$out"/*.o -o "$out/te_roundtrip"
"$out/te_roundtrip"
