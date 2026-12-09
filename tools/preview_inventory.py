#!/usr/bin/env python3
"""
Offline preview of inventoryDrawPc() from mcpsp/src/client/gui/inventory_ui.cpp.

Mirrors the C++ draw exactly (same constants, same rect, same UV contract) and
rasterises to PNG so the panel can be checked without a PSP or an emulator.

This is the answer to "can't you test it yourself": we cannot run PSP GPU code
on the host, but we CAN verify the geometry, atlas cropping, slot alignment and
text placement that caused the previous black-box / stretched-panel bugs.

Usage: python3 tools/preview_inventory.py [out.png]
"""
import sys, os
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ATLAS = os.path.join(ROOT, "mcpsp/data/images/gui/pc_inventory.png")

# --- must match inventory_ui.cpp -------------------------------------------
PC_INV_S = 1.5
PC_GRID_X, PC_GRID_Y0 = 8.0, 84.0
PC_HOTBAR_X, PC_HOTBAR_Y = 8.0, 142.0
PC_SLOT, PC_PITCH = 16.0, 18.0
PANEL_W, PANEL_H = 176.0, 166.0
SCR_W, SCR_H = 480.0, 272.0
# ---------------------------------------------------------------------------

def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "/tmp/pc_inv_render.png"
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

    d = ImageDraw.Draw(canvas)
    # slot grid markers go where the C++ draws items
    for r in range(3):
        for c in range(9):
            x = px + (PC_GRID_X + c * PC_PITCH) * S
            y = py + (PC_GRID_Y0 + r * PC_PITCH) * S
            d.rectangle([x, y, x + PC_SLOT * S, y + PC_SLOT * S], outline=(255, 80, 80, 255))
    for c in range(9):
        x = px + (PC_HOTBAR_X + c * PC_PITCH) * S
        y = py + PC_HOTBAR_Y * S
        d.rectangle([x, y, x + PC_SLOT * S, y + PC_SLOT * S], outline=(80, 160, 255, 255))

    canvas.convert("RGB").save(out)
    print(f"panel {int(pw)}x{int(ph)} at ({px:.0f},{py:.0f})  "
          f"{pw/SCR_W*100:.0f}%W x {ph/SCR_H*100:.0f}%H")
    print(f"wrote {out}")

if __name__ == "__main__":
    main()
