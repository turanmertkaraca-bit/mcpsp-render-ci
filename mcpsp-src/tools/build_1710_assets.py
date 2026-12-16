#!/usr/bin/env python3
"""Generate/patch deterministic pixel-art PNG assets for MCPSP Java Edition.
Pure Python (struct + zlib only, zero external dependencies):
  - Redraws the Emerald icon at cell (10, 11) in data/images/gui/items.png
    to a crisp faceted 1.7.10 emerald gem.
  - Generates the 64x64 classic Villager mob texture at data/images/mob/villager.png.
"""
import os, sys, struct, zlib


def read_png_rgba(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"Invalid PNG signature: {path}")
    pos = 8
    idat = bytearray()
    w = h = bd = ct = 0
    while pos < len(data):
        ln, tag = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if tag == b"IHDR":
            w, h, bd, ct = struct.unpack(">IIBB", chunk[:10])
        elif tag == b"IDAT":
            idat.extend(chunk)
        elif tag == b"IEND":
            break
    if bd != 8 or ct != 6:
        raise ValueError(f"Expected 8-bit RGBA PNG in {path}, got bd={bd}, ct={ct}")
    raw = zlib.decompress(bytes(idat))
    bpp = 4
    stride = w * bpp
    out = []
    prev = bytearray(stride)
    idx = 0
    for _ in range(h):
        ft = raw[idx]; idx += 1
        row = bytearray(raw[idx:idx + stride]); idx += stride
        if ft == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 255
        elif ft == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 255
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
        out.append([(row[i], row[i + 1], row[i + 2], row[i + 3]) for i in range(0, stride, 4)])
    return w, h, out


def write_png_rgba(path, pixels):
    h = len(pixels)
    w = len(pixels[0])
    raw = bytearray()
    for row in pixels:
        raw.append(0)
        for r, g, b, a in row:
            raw.extend((r, g, b, a))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), 9)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)


def patch_emerald_icon(data_dir):
    items_path = os.path.join(data_dir, "images", "gui", "items.png")
    if not os.path.exists(items_path):
        print(f"Skipping items.png (not found at {items_path})")
        return
    w, h, px = read_png_rgba(items_path)
    if w != 256 or h != 256:
        raise ValueError(f"Expected 256x256 items.png, got {w}x{h}")

    # Authentic Minecraft 1.7.10 faceted emerald gem (16x16) at cell (col=10, row=11)
    pal = {
        ".": (0, 0, 0, 0),
        "O": (0, 62, 24, 255),       # deep emerald outline
        "D": (0, 114, 42, 255),      # dark bevel shadow
        "M": (12, 168, 68, 255),     # mid emerald body
        "B": (44, 214, 102, 255),    # bright emerald facet
        "H": (118, 244, 152, 255),   # light highlight facet
        "W": (222, 255, 232, 255),   # crisp specular gleam
        "G": (18, 138, 56, 255),     # lower-right shaded facet
    }
    sprite = [
        "................",
        "......OOOO......",
        ".....OHHHBO.....",
        "....OHWWBBMO....",
        "...OHWBBBBGMO...",
        "...OHBBBBMGGO...",
        "...OBBMBBMGDO...",
        "...OBBMBBMGDO...",
        "...OBBMBBMGDO...",
        "...OBBMMMGDD0...".replace("0", "O"),
        "...OMMMGGGDDO...",
        "...OMMGGGDDDO...",
        "....OMGGDDDO....",
        ".....OGDDDO.....",
        "......OOOO......",
        "................",
    ]
    ox, oy = 10 * 16, 11 * 16
    for sy, row in enumerate(sprite):
        for sx, ch in enumerate(row):
            px[oy + sy][ox + sx] = pal[ch]
    write_png_rgba(items_path, px)
    print(f"Updated Emerald icon in {items_path}")


def generate_villager_texture(data_dir):
    W, H = 64, 64
    img = [[(0, 0, 0, 0) for _ in range(W)] for _ in range(H)]

    def px(x, y, col):
        if 0 <= x < W and 0 <= y < H:
            img[y][x] = col

    def shade(col, d):
        return (max(0, min(255, col[0] + d)),
                max(0, min(255, col[1] + d)),
                max(0, min(255, col[2] + d)),
                col[3])

    def textured_rect(x0, y0, w, h, base, amp=7, seed=13):
        for y in range(y0, y0 + h):
            for x in range(x0, x0 + w):
                hval = ((x * 374761393 + y * 668265263 + seed * 1442695041) >> 13) & 15
                d = (hval - 8) * amp // 8
                px(x, y, shade(base, d))

    SKIN      = (196, 148, 118, 255)
    SKIN_DARK = (164, 116, 88, 255)
    BROW      = (72, 46, 30, 255)
    EYE_W     = (244, 244, 240, 255)
    EYE_G     = (64, 146, 54, 255)
    MOUTH     = (122, 74, 54, 255)
    ROBE      = (124, 82, 48, 255)
    ROBE_DARK = (92, 58, 34, 255)
    ROBE_TRIM = (156, 112, 70, 255)
    BELT      = (76, 48, 28, 255)
    BELT_BUCK = (182, 166, 118, 255)
    PANTS     = (86, 62, 42, 255)
    BOOT      = (54, 38, 26, 255)

    # HEAD (0,0, 8x10x8)
    textured_rect(8, 0, 8, 8, SKIN, 6, 1)
    textured_rect(16, 0, 8, 8, SKIN_DARK, 5, 2)
    textured_rect(0, 8, 8, 10, SKIN, 6, 3)
    textured_rect(8, 8, 8, 10, SKIN, 5, 4)
    textured_rect(16, 8, 8, 10, SKIN, 6, 5)
    textured_rect(24, 8, 8, 10, SKIN, 6, 6)
    for x in range(8, 16):
        px(x, 8, shade(SKIN, -10))
        px(x, 17, SKIN_DARK)
    for x in range(9, 15):
        px(x, 11, BROW)
    px(9, 12, EYE_W);  px(10, 12, EYE_G)
    px(13, 12, EYE_G); px(14, 12, EYE_W)
    for x in range(10, 14):
        px(x, 15, MOUTH)

    # NOSE (24,0, 2x4x2)
    textured_rect(26, 0, 4, 2, SKIN, 4, 7)
    textured_rect(24, 2, 8, 4, SKIN, 5, 8)
    px(28, 0, SKIN_DARK); px(29, 0, SKIN_DARK)
    px(26, 5, SKIN_DARK); px(27, 5, SKIN_DARK)

    # BODY (16,20, 8x12x6)
    textured_rect(22, 20, 16, 6, ROBE_DARK, 5, 9)
    textured_rect(16, 26, 28, 12, ROBE, 7, 10)
    for x in range(23, 29):
        px(x, 26, ROBE_TRIM)
        px(x, 27, ROBE_DARK)
    for x in range(16, 44):
        px(x, 34, BELT)
    px(25, 34, BELT_BUCK); px(26, 34, BELT_BUCK)

    # COAT (0,38, 8x18x6)
    textured_rect(6, 38, 16, 6, ROBE, 5, 11)
    textured_rect(0, 44, 28, 18, ROBE, 8, 12)
    px(9, 44, SKIN_DARK); px(10, 44, SKIN_DARK)
    px(8, 44, ROBE_TRIM); px(11, 44, ROBE_TRIM)
    px(9, 45, ROBE_TRIM); px(10, 45, ROBE_TRIM)
    for x in range(0, 28):
        px(x, 53, BELT)
        px(x, 60, ROBE_DARK)
        px(x, 61, ROBE_TRIM)
    px(9, 53, BELT_BUCK); px(10, 53, BELT_BUCK)

    # ARMS SIDE (44,22, 4x8x4)
    textured_rect(48, 22, 8, 4, ROBE, 6, 13)
    textured_rect(44, 26, 16, 8, ROBE, 7, 14)
    for x in range(44, 60):
        px(x, 33, ROBE_DARK)

    # ARMS MIDDLE (40,38, 8x4x4)
    textured_rect(44, 38, 16, 4, ROBE, 6, 15)
    textured_rect(40, 42, 24, 4, ROBE, 7, 16)
    for y in range(42, 46):
        px(47, y, ROBE_DARK); px(48, y, ROBE_DARK)

    # LEGS (0,22, 4x12x4)
    textured_rect(4, 22, 8, 4, PANTS, 5, 17)
    textured_rect(0, 26, 16, 9, PANTS, 6, 18)
    textured_rect(0, 35, 16, 3, BOOT, 4, 19)

    out_path = os.path.join(data_dir, "images", "mob", "villager.png")
    write_png_rgba(out_path, img)
    print(f"Generated {out_path} ({os.path.getsize(out_path)} bytes)")


def main():
    data_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")
    patch_emerald_icon(data_dir)
    generate_villager_texture(data_dir)


if __name__ == "__main__":
    main()
