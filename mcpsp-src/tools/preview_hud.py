#!/usr/bin/env python3
"""
preview_hud.py - render a 480x272 preview of the in-game HUD so visual changes
can be reviewed without booting the emulator.

This is NOT a game renderer. It reuses the engine's own layout constants
(src/client/gui/hud.cpp, src/gpu/gui_atlas.h) and the real atlas pixels, so it
shows exactly what the sprite layout will look like - useful for judging HUD
parity, useless for judging world rendering / lighting.

Usage:
    python3 tools/preview_hud.py                       # both variants, side by side
    python3 tools/preview_hud.py --atlas X.png --out Y.png
"""
import os, sys, argparse
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# --- constants mirrored from the C++ source -------------------------------
SCREEN_W, SCREEN_H = 480, 272          # hud.cpp / render.cpp
HOTBAR_SLOTS = 9                     # player.h:17 (was 8; 1.7.10 has 9)
HUD_N        = HOTBAR_SLOTS + 1        # hud.cpp:57
HB_BOTTOM    = 24.0                    # hud.cpp:109

# gui_atlas.h
GA_HOTBAR       = (0,   0, 180, 22)
GA_HOTBAR_CAP   = (151, 24,   2, 22)
GA_SEL_FRAME    = (91,  24,  24, 24)
GA_DOTS         = (40, 116,   4,  4)
GA_ICONS        = (0,   50,  88, 27)

# icons.png sub-offsets (identical in Java 1.8 and mcpsp)
IC_HEART_BG, IC_HEART_FULL, IC_HEART_HALF = (16, 0), (52, 0), (61, 0)
IC_FOOD_BG,  IC_FOOD_FULL,  IC_FOOD_HALF  = (16, 27), (52, 27), (61, 27)
IC_ARMOR_BG, IC_ARMOR_FULL                = (16, 9), (34, 9)
IC_AIR_FULL                               = (16, 18)


def hb_s(bar_on_top=True):
    return 1.0 if bar_on_top else 2.0


def draw_sprite(dst, atlas, ax, ay, dw, dh, dx, dy, sw=None, sh=None):
    """Blit atlas[ax:ax+w, ay:ay+h] scaled to (sw,sh) at (dx,dy)."""
    sw = dw if sw is None else sw
    sh = dh if sh is None else sh
    piece = atlas.crop((ax, ay, ax + dw, ay + dh))
    if (sw, sh) != (dw, dh):
        piece = piece.resize((int(round(sw)), int(round(sh))), Image.NEAREST)
    dst.alpha_composite(piece, (int(round(dx)), int(round(dy))))


def render(atlas_path, out_path, bar_on_top=True, health=20, max_health=20,
           food=18, armor=15, air=10, selected=0, bg=None):
    atlas = Image.open(atlas_path).convert("RGBA")

    # background: flat sky + ground band so the HUD is readable
    img = Image.new("RGBA", (SCREEN_W, SCREEN_H), (0, 0, 0, 255))
    if bg and os.path.exists(bg):
        b = Image.open(bg).convert("RGBA").resize((SCREEN_W, SCREEN_H), Image.NEAREST)
        img.alpha_composite(b)
    else:
        d = ImageDraw.Draw(img)
        for y in range(SCREEN_H):
            t = y / SCREEN_H
            d.line([(0, y), (SCREEN_W, y)],
                   fill=(int(110 + 60 * t), int(160 + 50 * t), int(235 - 20 * t), 255))
        d.rectangle([0, 175, SCREEN_W, SCREEN_H], fill=(95, 130, 70, 255))

    s = hb_s(bar_on_top)
    bar_w = 20.0 * HUD_N * s
    bar_x = (SCREEN_W - bar_w) * 0.5
    bar_y = SCREEN_H - 22.0 * s - HB_BOTTOM

    # hotbar frame
    draw_sprite(img, atlas, *GA_HOTBAR, bar_x, bar_y, 20.0 * HUD_N * s, 22.0 * s)
    draw_sprite(img, atlas, *GA_HOTBAR_CAP, bar_x + 20.0 * HUD_N * s, bar_y, 2.0 * s, 22.0 * s)

    # selection frame
    sel_x = bar_x + (20.0 * selected - 1.0) * s
    draw_sprite(img, atlas, *GA_SEL_FRAME, sel_x, bar_y - 1.0 * s, 24.0 * s, 24.0 * s)

    # slot dots
    dot, gap = 4.0 * s, 1.0 * s
    run = 3 * dot + 2 * gap
    slot_x = bar_x + (3.0 + 20.0 * HOTBAR_SLOTS) * s
    x0 = slot_x + (16.0 * s - run) * 0.5
    y0 = bar_y + 3.0 * s + (16.0 * s - dot) * 0.5
    for i in range(3):
        draw_sprite(img, atlas, *GA_DOTS, x0 + i * (dot + gap), y0, dot, dot)

    # --- status bars (drawn twice in source: normal + "bar on top" variants) --
    sts = 1.0 if bar_on_top else 2.0
    hs, step = 9.0 * sts, 8.0 * sts

    def icon(idx, dx, dy):
        draw_sprite(img, atlas, GA_ICONS[0] + idx[0], GA_ICONS[1] + idx[1],
                    9, 9, dx, dy, hs, hs)

    # hearts / armour row
    fx1 = bar_x + bar_w
    hearts = max_health // 2
    armor_w = 9.0 * step + hs
    armor_val = armor
    if armor_val > 0:
        ax0 = bar_x
        ay = bar_y - hs - (2.0 if bar_on_top else 4.0) * sts
        for i in range(10):
            icon(IC_ARMOR_BG, ax0 + i * step, ay)
        full = armor_val // 2
        for i in range(full):
            icon(IC_ARMOR_FULL, ax0 + i * step, ay)

        hx0 = bar_x + armor_w
        for i in range(hearts):
            icon(IC_HEART_BG, hx0 + i * step, ay)
        for i in range(hearts):
            if health >= (i + 1) * 2:
                icon(IC_HEART_FULL, hx0 + i * step, ay)
            elif health == i * 2 + 1:
                icon(IC_HEART_HALF, hx0 + i * step, ay)
    else:
        hx0 = bar_x
        ay = bar_y - hs - (2.0 if bar_on_top else 4.0) * sts
        for i in range(hearts):
            icon(IC_HEART_BG, hx0 + i * step, ay)
        for i in range(hearts):
            if health >= (i + 1) * 2:
                icon(IC_HEART_FULL, hx0 + i * step, ay)
            elif health == i * 2 + 1:
                icon(IC_HEART_HALF, hx0 + i * step, ay)

    # NOTE: MCPE 0.6.1 has NO hunger bar and NO XP bar - hud.cpp contains no food/
    # experience drawing code. Only hearts, armour and air exist. Drawing a food bar
    # here would misrepresent the build, so it is deliberately omitted.
    if air < 10:
        ay2 = ay - hs
        for i in range(air):
            icon(IC_AIR_FULL, fx1 - (10 - i) * step, ay2)

    img.save(out_path)
    return out_path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--atlas", default=os.path.join(ROOT, "data/images/gui/gui_blocks.png"))
    ap.add_argument("--out", default=None)
    ap.add_argument("--stack", action="store_true", help="render orig+new stacked")
    a = ap.parse_args()

    if a.stack:
        orig = os.path.join(ROOT, "data/images/gui/gui_blocks.png")
        new = os.path.join(ROOT, "data/images/gui/gui_blocks_new.png")
        imgs = []
        for tag, p in (("BEFORE (mcpsp art)", orig), ("AFTER (Java 1.8 art)", new)):
            if not os.path.exists(p):
                print(f"missing {p}"); continue
            tmp = f"/tmp/_prev_{os.path.basename(p)}"
            render(p, tmp)
            im = Image.open(tmp).convert("RGBA")
            d = ImageDraw.Draw(im)
            d.rectangle([0, 0, 300, 14], fill=(0, 0, 0, 200))
            d.text((4, 2), tag, fill=(255, 255, 0, 255))
            imgs.append(im)
        if imgs:
            W = max(i.width for i in imgs)
            H = sum(i.height for i in imgs)
            out = Image.new("RGBA", (W, H), (16, 16, 16, 255))
            y = 0
            for i in imgs:
                out.alpha_composite(i, (0, y)); y += i.height
            dst = a.out or os.path.join(ROOT, "tools/hud_preview.png")
            out.save(dst)
            print(f"wrote {dst}  ({out.width}x{out.height})")
        return

    out = a.out or os.path.join(ROOT, "tools/hud_preview.png")
    render(a.atlas, out)
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
