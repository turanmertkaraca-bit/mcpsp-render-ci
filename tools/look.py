#!/usr/bin/env python3
"""
look.py -- render an ASCII/structural description of a PSP frame so a change can
be judged by LOOKING at it, not by counting colours.

Why this exists
---------------
A previous session verified UI work with colour histograms and bounding boxes.
Those confirmed "a panel exists" while the panel's text was mush and a grey box
was painted over an item list. Statistics cannot see clipping, overlap, smeared
glyphs or a missing label. This tool rasterises the frame into a coarse ASCII map
plus per-region reports so a human (or an agent) can read the layout.

Usage:
    python3 tools/look.py out/f_180s.png            # description to stdout
    python3 tools/look.py out/f_180s.png --save     # also write a 2x crop set
    python3 tools/look.py out/*.png --summary       # one line each, find screens

Exit code is 0 always: this is an inspection tool, not a gate.
"""
import sys, os, glob

try:
    from PIL import Image
except ImportError:
    print("PIL required"); sys.exit(0)

# Coarse map: each cell covers CELLX x CELLY pixels of the 480x272 frame.
COLS, ROWS = 60, 34

# Characters by luminance bucket. Deliberately ordered dark -> light.
RAMP = " .:-=+*#%@"


def luminance(r, g, b):
    return 0.299 * r + 0.587 * g + 0.114 * b


def cell_char(px, x0, y0, x1, y1):
    """Average colour of a cell, mapped to a ramp char, tagged by hue class."""
    n = 0
    rs = gs = bs = 0
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            r, g, b = px[x, y]
            rs += r; gs += g; bs += b; n += 1
    if not n:
        return " "
    r, g, b = rs / n, gs / n, bs / n
    lum = luminance(r, g, b)
    idx = int(lum / 256.0 * len(RAMP))
    idx = max(0, min(len(RAMP) - 1, idx))
    return RAMP[idx]


def classify(px, x, y, w, h):
    """Rough semantic label for a rectangle, from its dominant colours."""
    from collections import Counter
    c = Counter()
    for yy in range(y, min(y + h, 272), 2):
        for xx in range(x, min(x + w, 480), 2):
            c[px[xx, yy]] += 1
    if not c:
        return "empty"
    total = sum(c.values())
    top, topn = c.most_common(1)[0]
    frac = topn / total
    r, g, b = top
    lum = luminance(r, g, b)

    # GUI greys used by the 1.7.10 panels
    if abs(r - g) < 8 and abs(g - b) < 8:
        if 125 <= r <= 145:
            return "GUI panel grey (136)"
        if 195 <= r <= 215:
            return "GUI panel light (204)"
        if r < 40:
            return "black"
        if r > 240:
            return "white"
    if b > r + 40 and b > g + 20:
        return "sky/water blue"
    if g > r + 30 and g > b + 20:
        return "foliage green"
    if frac > 0.5:
        return "flat dominant rgb(%d,%d,%d)" % (r, g, b)
    return "mixed (%d distinct)" % len(c)


def describe(path, save=False):
    im = Image.open(path).convert("RGB")
    W, H = im.size
    px = im.load()

    print("=" * 74)
    print(" %s   %dx%d" % (os.path.basename(path), W, H))
    print("=" * 74)

    # --- coarse structural map ---
    cw, ch = W // COLS, H // ROWS
    print("\n-- layout map (%dx%d cells, each %dx%d px) --" % (COLS, ROWS, cw, ch))
    for row in range(ROWS):
        y0, y1 = row * ch, min((row + 1) * ch, H)
        line = []
        for col in range(COLS):
            x0, x1 = col * cw, min((col + 1) * cw, W)
            line.append(cell_char(px, x0, y0, x1, y1))
        print("  %2d |%s|" % (row, "".join(line)))

    # --- column ruler ---
    print("     |" + "".join(str((c // 10) % 10) for c in range(COLS)) + "|")
    print("      cell = %dpx wide, %dpx tall" % (cw, ch))

    # --- semantic regions ---
    print("\n-- regions --")
    bands = [
        ("top status", 0, 0, 480, 36),
        ("upper panel", 0, 36, 480, 120),
        ("middle", 0, 120, 480, 200),
        ("lower panel", 0, 200, 480, 254),
        ("hint row", 0, 254, 480, 272),
    ]
    for name, x, y, w, h in bands:
        print("  %-12s y=%3d..%-3d : %s" % (name, y, y + h, classify(px, x, y, w, h)))

    # --- specific defect probes ---
    print("\n-- defect probes --")

    # 1. Is the bottom hint row covered by panel art? (the shipped bug)
    hint_grey = 0
    for y in range(256, 272):
        for x in range(0, 480, 2):
            r, g, b = px[x, y]
            if 125 <= r <= 145 and abs(r - g) < 8 and abs(g - b) < 8:
                hint_grey += 1
    print("  hint-row panel-grey pixels: %d %s"
          % (hint_grey, "<-- PANEL DRAWN OVER HINTS" if hint_grey > 200 else "(clear)"))

    # 2. Vertical text smear probe: count luminance transitions per row in the
    #    middle band. Sharply drawn 1:1 text alternates hard; interpolated text
    #    produces long runs of intermediate values.
    mid = [luminance(*px[x, 100]) for x in range(0, 480)]
    hard = sum(1 for i in range(1, len(mid)) if abs(mid[i] - mid[i - 1]) > 60)
    print("  row-100 hard luminance edges: %d %s"
          % (hard, "(text present and crisp)" if hard > 20 else
             "(few edges: blank or smeared)"))

    # 3. Interpolation / smear probe.
    #
    #    Counting distinct luminance buckets does NOT detect smear: a UI that is
    #    deliberately a 9-colour palette (panel grey, bevel, white, yellow,
    #    green...) trips any "too many buckets" threshold while being perfectly
    #    crisp. What actually distinguishes smeared text is the presence of
    #    colours that lie BETWEEN the image's own dominant colours -- a 1.5x
    #    resample manufactures exactly those intermediates along every glyph
    #    stroke, and a nearest-neighbour draw never does.
    #
    #    So: take the most common colours as the "palette", then count how many
    #    pixels are close to the palette but not on it.
    from collections import Counter
    patch = [px[x, y] for y in range(96, 112) for x in range(120, 360)]
    common = Counter(patch)
    palette = [c for c, n in common.most_common(12) if n >= 8]

    def near_any(c, tol=24):
        return any(max(abs(c[0] - p[0]), abs(c[1] - p[1]), abs(c[2] - p[2])) <= tol
                   for p in palette)

    def exactly_any(c):
        return c in palette

    # A patch with no text in it (sky, flat panel, gradient) is not evidence of
    # anything. Real glyphs give a wide luminance range; a smooth gradient gives
    # a narrow one with a continuum of near-identical colours, and would
    # otherwise be reported as "smear" purely because it is antialiased by
    # nature. Only judge patches that actually contain high-contrast strokes.
    pl = [luminance(*c) for c in patch]
    contrast = max(pl) - min(pl)
    if contrast < 120:
        print("  text-patch contrast: %.0f (no high-contrast text here; "
              "smear probe skipped)" % contrast)
    else:
        between = sum(1 for c in patch if near_any(c) and not exactly_any(c))
        pct = 100.0 * between / max(1, len(patch))
        print("  interpolated (between-palette) pixels: %.1f%% of text patch %s"
              % (pct, "(crisp: pure palette)" if pct < 1.0 else
                 "(SMEAR: colours between palette entries)"))


    if save:
        base = os.path.splitext(os.path.basename(path))[0]
        outdir = "/tmp/look"
        os.makedirs(outdir, exist_ok=True)
        im.resize((W * 2, H * 2), Image.NEAREST).save(
            os.path.join(outdir, base + "_2x.png"))
        # The centre 60% where panels live
        im.crop((int(W * .2), int(H * .05), int(W * .8), int(H * .95))).resize(
            (int(W * .6) * 3, int(H * .9) * 3), Image.NEAREST).save(
            os.path.join(outdir, base + "_centre3x.png"))
        print("\n  wrote %s/%s_2x.png and _centre3x.png" % (outdir, base))

    print()
    return im


def summary(path):
    im = Image.open(path).convert("RGB")
    px = im.load()
    from collections import Counter
    c = Counter(im.getdata())
    top, n = c.most_common(1)[0]
    grey = sum(1 for y in range(0, 272, 4) for x in range(0, 480, 4)
               if abs(px[x, y][0] - 136) < 8 and abs(px[x, y][0] - px[x, y][1]) < 8)
    sky = sum(1 for y in range(0, 272, 4) for x in range(0, 480, 4)
              if px[x, y][2] > px[x, y][0] + 40)
    kind = "GUI panel" if grey > 400 else ("world/sky" if sky > 400 else "other")
    print("  %-14s %-10s dominant=%s distinct=%d"
          % (os.path.basename(path), kind, top, len(c)))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    save = "--save" in sys.argv
    summ = "--summary" in sys.argv
    if not args:
        print(__doc__)
        return
    files = []
    for a in args:
        files.extend(sorted(glob.glob(a),
                            key=lambda p: int("".join(ch for ch in os.path.basename(p)
                                                      if ch.isdigit()) or 0)))
    if summ:
        print("-- screen summary --")
        for f in files:
            summary(f)
        return
    for f in files:
        describe(f, save=save)


if __name__ == "__main__":
    main()
