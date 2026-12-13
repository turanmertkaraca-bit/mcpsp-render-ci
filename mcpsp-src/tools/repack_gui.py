#!/usr/bin/env python3
"""
Repack MCPE's gui_blocks.png HUD regions with authentic Java Edition 1.8 sprites,
at the SAME atlas coordinates the engine already uses (src/gpu/gui_atlas.h).

Why this works: mcpsp's HUD icon layout is a direct copy of Java 1.8's icons.png
offsets (heart container @16, full @52, half @61, food @16/52/61 y=27, etc), so
Java art drops into the existing coordinates with no code change.

Usage:
    python3 repack_gui.py            # writes data/images/gui/gui_blocks_new.png
    python3 repack_gui.py --apply    # backs up and replaces in place
"""
import sys, os, shutil
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUI  = os.path.join(ROOT, "data/images/gui/gui_blocks.png")
JAR  = os.path.join(ROOT, "../analysis/jar/extract/assets/minecraft/textures/gui")

# (atlas_x, atlas_y, w, h, jar_file, src_x, src_y)
# coords from src/gpu/gui_atlas.h
REGIONS = [
    # GA_HOTBAR (0,0,180,22)  <- Java widgets.png (0,0) 182x22 (we take 180)
    ("hotbar",       0,   0, 180, 22, "widgets.png",   0,   0),
    # GA_SEL_FRAME (91,24,24,24) <- Java selector (0,22) 24x24
    ("sel_frame",   91,  24,  24, 24, "widgets.png",   0,  22),
    # GA_ICONS (0,50,88,27) <- Java icons.png (0,0) 88x27
    #   covers heart / food / armour / air containers at identical offsets
    ("icons",        0,  50,  88, 27, "icons.png",     0,   0),
]


def main():
    apply = "--apply" in sys.argv
    if not os.path.exists(GUI):
        sys.exit(f"missing {GUI}")

    base = Image.open(GUI).convert("RGBA")
    changed = []

    for name, ax, ay, w, h, jar, sx, sy in REGIONS:
        src_path = os.path.join(JAR, jar)
        if not os.path.exists(src_path):
            print(f"  SKIP {name}: {jar} not found")
            continue
        src = Image.open(src_path).convert("RGBA")
        piece = src.crop((sx, sy, sx + w, sy + h))
        if piece.size != (w, h):
            print(f"  SKIP {name}: crop gave {piece.size}, need {(w, h)}")
            continue
        # measure how much actually changes
        old = base.crop((ax, ay, ax + w, ay + h))
        diff = sum(1 for a, b in zip(old.getdata(), piece.getdata()) if a != b)
        base.paste(piece, (ax, ay))
        changed.append((name, diff, w * h))
        print(f"  {name:11s} {w:3d}x{h:<3d} @({ax},{ay})  {diff}/{w*h} px replaced")

    out = GUI.replace(".png", "_new.png")
    base.save(out)
    print(f"\nwrote {out}  ({base.size[0]}x{base.size[1]})")

    if apply:
        bak = GUI + ".orig"
        if not os.path.exists(bak):
            shutil.copy2(GUI, bak)
            print(f"backed up -> {bak}")
        shutil.copy2(out, GUI.replace("_new.png", ".png"))
        print(f"applied -> {GUI}")


if __name__ == "__main__":
    main()
