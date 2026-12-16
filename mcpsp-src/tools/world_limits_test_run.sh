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

# Generate/update Emerald icon & Villager 64x64 texture, then verify
python3 "$HERE/build_1710_assets.py" "$ROOT/data"
python3 - "$ROOT" <<'PYEOF'
import os, sys, struct, zlib
root = sys.argv[1]

def read_png_rgba(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"Bad PNG sig: {path}"
    pos = 8
    idat = bytearray()
    w = h = bd = ct = 0
    while pos < len(data):
        ln, tag = struct.unpack(">I4s", data[pos:pos+8])
        chunk = data[pos+8:pos+8+ln]
        pos += 12 + ln
        if tag == b"IHDR":
            w, h, bd, ct = struct.unpack(">IIBB", chunk[:10])
        elif tag == b"IDAT":
            idat.extend(chunk)
        elif tag == b"IEND":
            break
    assert bd == 8 and ct == 6, f"Expected 8-bit RGBA in {path}, got bd={bd} ct={ct}"
    raw = zlib.decompress(bytes(idat))
    bpp = 4
    stride = w * bpp
    out = []
    prev = bytearray(stride)
    idx = 0
    for y in range(h):
        ft = raw[idx]; idx += 1
        row = bytearray(raw[idx:idx+stride]); idx += stride
        if ft == 1:
            for i in range(bpp, stride): row[i] = (row[i] + row[i - bpp]) & 255
        elif ft == 2:
            for i in range(stride): row[i] = (row[i] + prev[i]) & 255
        elif ft == 3:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((a + prev[i]) >> 1)) & 255
        elif ft == 4:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 255
        prev = row
        out.append([(row[i], row[i+1], row[i+2], row[i+3]) for i in range(0, stride, 4)])
    return w, h, out

# Check Emerald icon at (col=10, row=11) in items.png
iw, ih, ipx = read_png_rgba(os.path.join(root, "data/images/gui/items.png"))
assert iw == 256 and ih == 256, f"items.png size {iw}x{ih}"
shades = set()
opaque = 0
for y in range(11*16, 12*16):
    for x in range(10*16, 11*16):
        r, g, b, a = ipx[y][x]
        if a > 128:
            opaque += 1
            shades.add((r, g, b))
assert opaque >= 80 and len(shades) >= 6, f"Emerald icon looks flat: opaque={opaque}, shades={len(shades)}"
print(f"  ok   Emerald icon (10,11): {opaque} opaque px, {len(shades)} faceted shades")

# Check Villager texture 64x64 + non-empty Head/Nose/Body/Coat/Arms/Legs UVs
vw, vh, vpx = read_png_rgba(os.path.join(root, "data/images/mob/villager.png"))
assert vw == 64 and vh == 64, f"villager.png size {vw}x{vh}"
for name, x0, y0, rw, rh in [
    ("head", 8, 8, 8, 10),
    ("nose", 26, 2, 2, 4),
    ("body", 22, 26, 8, 12),
    ("coat", 6, 44, 8, 18),
    ("arms", 48, 26, 4, 8),
    ("legs", 4, 26, 4, 12),
]:
    cnt = sum(1 for y in range(y0, y0+rh) for x in range(x0, x0+rw) if vpx[y][x][3] > 128)
    assert cnt == rw * rh, f"Villager UV {name} has transparent holes ({cnt}/{rw*rh})"
print("  ok   villager.png 64x64 RGBA valid with full Head/Nose/Body/Coat/Arms/Legs UVs")
PYEOF
