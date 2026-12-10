#!/usr/bin/env python3
"""
Offline preview of inventoryDrawPc() from mcpsp/src/client/gui/inventory_ui.cpp.

Mirrors the C++ draw exactly (same constants, same rect, same slot layout) and
rasterises to PNG so the panel can be checked without a PSP or an emulator.

This is the answer to "can't you test it yourself": we cannot run PSP GPU code
on the host, but we CAN verify the geometry, atlas cropping, slot alignment and
text placement that caused the previous black-screen / stretched-panel bugs.

Usage: python3 tools/preview_inventory.py [out.png]
"""
import sys, os
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ATLAS = os.path.join(ROOT, "mcpsp/data/images/gui/pc_inventory.png")

# --- must match inventory_ui.cpp -------------------------------------------
PC_INV_S = 1.0
PC_GRID_X, PC_GRID_Y0 = 8.0, 84.0
PC_GRID_COLS, PC_GRID_ROWS = 9, 3
PC_HOTBAR_X, PC_HOTBAR_Y = 8.0, 142.0
PC_ARMOR_X, PC_ARMOR_Y0 = 8.0, 8.0
PC_CRAFT_X = (88.0, 106.0)
PC_CRAFT_Y = (26.0, 44.0)
PC_CRAFT_RESULT = (144.0, 36.0)
PC_SLOT, PC_PITCH = 16.0, 18.0
PC_MODEL_CX, PC_MODEL_FEET = 51.0, 75.0
PC_MODEL_TEX_PER_UNIT = (30.0 / 16.0) * 0.9375
PANEL_W, PANEL_H = 176.0, 166.0
SCR_W, SCR_H = 480.0, 272.0
# ---------------------------------------------------------------------------

# The 16x16 slot interiors the art actually contains (flood-filled from
# pc_inventory.png, colour 139,139,139).  The preview asserts the constants
# reproduce this set, so a future layout edit cannot silently drift off the art.
ART_SLOTS = {
    (8, 8), (8, 26), (8, 44), (8, 62),                       # armour column
    (88, 26), (106, 26), (88, 44), (106, 44),                # 2x2 craft
    (144, 36),                                               # craft result
} | {(8 + 18 * c, 84 + 18 * r) for r in range(3) for c in range(9)} \
  | {(8 + 18 * c, 142) for c in range(9)}                    # hotbar


def expected_slots():
    s = {(PC_ARMOR_X, PC_ARMOR_Y0 + 18 * i) for i in range(4)}
    s |= {(x, y) for y in PC_CRAFT_Y for x in PC_CRAFT_X}
    s.add(PC_CRAFT_RESULT)
    s |= {(PC_GRID_X + 18 * c, PC_GRID_Y0 + 18 * r)
          for r in range(PC_GRID_ROWS) for c in range(PC_GRID_COLS)}
    s |= {(PC_HOTBAR_X + 18 * c, PC_HOTBAR_Y) for c in range(9)}
    return s


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "/tmp/pc_inv_render.png"

    exp = expected_slots()
    if exp != ART_SLOTS:
        print("MISMATCH between the constants and the panel art:")
        for p in sorted(exp - ART_SLOTS):
            print("   constant at %s has no slot recess in the art" % (p,))
        for p in sorted(ART_SLOTS - exp):
            print("   art recess at %s is never used" % (p,))
    else:
        print("slot geometry matches all %d recesses in the panel art" % len(exp))

    atlas = Image.open(ATLAS).convert("RGBA")
    if atlas.size != (int(PANEL_W), int(PANEL_H)):
        print(f"WARN: atlas is {atlas.size}, expected {(int(PANEL_W),int(PANEL_H))}")
        print("      -> spriteDraw UV rect is texel-space of the REAL size, so a")
        print("         non-176x166 atlas stretches and misplaces slots.")

    S = PC_INV_S
    pw, ph = PANEL_W * S, PANEL_H * S
    px, py = (SCR_W - pw) / 2.0, (SCR_H - ph) / 2.0

    canvas = Image.new("RGBA", (480, 272), (30, 34, 48, 255))
    canvas.paste(atlas.resize((int(pw), int(ph)), Image.NEAREST), (int(px), int(py)))

    d = ImageDraw.Draw(canvas, "RGBA")

    def rect(x, y, col, grow=0.0):
        d.rectangle([px + x * S - grow, py + y * S - grow,
                     px + x * S + PC_SLOT * S + grow, py + y * S + PC_SLOT * S + grow],
                    outline=col)

    # where the C++ actually draws items -- green means "on a recess"
    for (x, y) in sorted(expected_slots()):
        ok = (x, y) in ART_SLOTS
        rect(x, y, (0, 220, 0, 255) if ok else (255, 0, 0, 255))

    # player-model footprint: feet on (51,75), scale 1.7578 texels/unit
    s = PC_MODEL_TEX_PER_UNIT * S
    hw = 5.0 * s                                  # arm span
    top = PC_MODEL_FEET - 32.0 * s   # texels, hat top .. feet
    d.rectangle([px + (PC_MODEL_CX * S - hw), py + top,
                 px + (PC_MODEL_CX * S + hw), py + PC_MODEL_FEET * S],
                outline=(255, 255, 0, 255))
    d.line([px + 26 * S, py + 8 * S, px + 78 * S, py + 8 * S], fill=(255, 128, 0, 255))
    d.line([px + 26 * S, py + 78 * S, px + 78 * S, py + 78 * S], fill=(255, 128, 0, 255))
    d.line([px + 26 * S, py + 8 * S, px + 26 * S, py + 78 * S], fill=(255, 128, 0, 255))
    d.line([px + 78 * S, py + 8 * S, px + 78 * S, py + 78 * S], fill=(255, 128, 0, 255))

    # the survival cursor's 24x24 ring on the first main slot
    d.rectangle([px + (PC_GRID_X - 4) * S, py + (PC_GRID_Y0 - 4) * S,
                 px + (PC_GRID_X + 20) * S, py + (PC_GRID_Y0 + 20) * S],
                outline=(0, 200, 255, 255))

    canvas.convert("RGB").save(out)
    print(f"panel {int(pw)}x{int(ph)} at ({px:.0f},{py:.0f})  "
          f"{pw/SCR_W*100:.0f}%W x {ph/SCR_H*100:.0f}%H")
    print(f"model footprint y {top+py:.0f}..{py+PC_MODEL_FEET*S:.0f} "
          f"x {px+PC_MODEL_CX*S-hw:.0f}..{px+PC_MODEL_CX*S+hw:.0f}")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
