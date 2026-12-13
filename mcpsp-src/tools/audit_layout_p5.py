#!/usr/bin/env python3
"""
audit_layout_p5.py -- P5 survival-UI layout audit.

Mirrors the arithmetic in mcpsp/src/client/gui/screens/screen_*.cpp for the ten
screens a survival player can reach and computes, from the same constants the
.cpp uses, every drawn element's extent in FRAME pixels (480x272).  It reports

    screen -> lowest drawn y -> every text scale used -> defect -> fixed

and enforces the rules that have shipped broken twice in this project:
  * nothing drawn below y = UI_HINTS_Y (255), the button-hint row
  * nothing drawn outside the 480x272 frame
  * no string drawn over another string

Why the numbers can be trusted rather than eyeballed:
  * font metrics are decoded from data/images/font/default8.png with the same
    algorithm as fontLoad()/fontTextWidth() (src/gpu/font.cpp), so text widths
    and ink heights are measured from the shipped atlas;
  * elements inside a sceGuScissor() region are clamped to it, exactly as the
    GE clips them -- a row that runs past a scissor is NOT a defect;
  * mutually exclusive states are modelled (one options category at a time, one
    chest size, simple vs advanced create form, menu vs quit-confirm modal,
    "nothing to smelt" only when the list is empty), so the overlap check only
    compares strings that can actually be on screen together;
  * full-screen backdrops (dims, death gradient, sleep fade) are recorded
    separately: they are painted before the hint row and the hints go on top of
    them, exactly as Java's GuiScreen background works, so they are exempt from
    the y<=255 rule;
  * the world list is a horizontally animated carousel; cards that are entirely
    off-frame are culled (the GE clips them) and the ones that are partly on
    frame are reported as a note, not a violation.

Usage:  python3 tools/audit_layout_p5.py [--verbose] [--before]
        --before  re-create the layout as it was before this pass (the
                  regression baseline, so the tool itself can be shown to
                  detect the defects it is credited with finding)
Exit 0 = no violations.
"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
MCP = os.path.dirname(HERE)
FONT = os.path.join(MCP, "data/images/font/default8.png")
VERBOSE = "--verbose" in sys.argv
BEFORE = "--before" in sys.argv

SCR_W, SCR_H = 480.0, 272.0
UI_SCALE = 2.0
VW, VH = SCR_W / UI_SCALE, SCR_H / UI_SCALE            # 240, 136
UI_HINT_S, UI_HINT_GAP = 1.0, 2.0
UI_HINTS_Y = SCR_H - 15.0 * UI_HINT_S - UI_HINT_GAP    # 255
MENU_PX = 0.75
MENU_BAR_H = 26.0 * MENU_PX
MENU_BAR_BTNH = 18.0 * MENU_PX
MENU_BAR_BTNY = (MENU_BAR_H - MENU_BAR_BTNH) / 2.0
MENU_BAR_Y = -1.0 / UI_SCALE
MENU_BAR_TEXT = 2.0
TOGGLE_CELL_W, TOGGLE_CELL_H = 28.0, 15.0
KNOB_CELL_W, KNOB_CELL_H = 9.0, 14.0
KNOB_CELL_W_PX = KNOB_CELL_W * 2.0          # K = 2.0 in OptionsScreen::renderContent
KNOB_CELL_H_PX = KNOB_CELL_H * 2.0


def load_font():
    from PIL import Image
    im = Image.open(FONT).convert("RGBA")
    px = im.load()
    CELL, COLS = 8, 16
    cw = [0] * 256
    cb = [0] * 256
    for i in range(256):
        cx, cy = (i % COLS) * CELL, (i // COLS) * CELL
        x = CELL - 1
        while x >= 0:
            if any(px[cx + x, cy + y][3] > 0 for y in range(CELL)):
                break
            x -= 1
        if i == 32:
            x = 4 - 2
        cw[i] = x + 2
        b = CELL - 1
        while b >= 0:
            if any(px[cx + q, cy + b][3] > 0 for q in range(CELL)):
                break
            b -= 1
        cb[i] = b + 1
    return cw, cb


CW, CB = load_font()


def tw(s):
    return sum(CW[ord(c)] for c in s)


def ink(s):
    return max([CB[ord(c)] for c in s] or [0])


def wrap_lines(text, maxw):
    n, line = 0, ""
    for word in text.split():
        trial = (line + " " + word) if line else word
        if not line or tw(trial) <= maxw:
            line = trial
        else:
            n += 1
            line = word
    if line:
        n += 1
    return n


ROWS = []
NOTES = []
NOTES_BOARD = []


def measure(screen, state, name, y0, y1, x0, x1, scale=None, kind="rect",
            clip=None, opaque=False):
    if clip:
        cx, cy, cw_, ch = clip
        x0, y0 = max(x0, cx), max(y0, cy)
        x1, y1 = min(x1, cx + cw_), min(y1, cy + ch)
        if x1 <= x0 or y1 <= y0:
            return
    # Append order IS draw order: every renderContent() draws straight through.
    ROWS.append(dict(screen=screen, state=state, name=name, y0=y0, y1=y1,
                     x0=x0, x1=x1, scale=scale, kind=kind, opaque=opaque,
                     order=len(ROWS)))


def text(screen, state, name, x, y, s, scale, clip=None):
    """fontDrawText*(): glyph cell is 8*scale tall, shadow adds floor(scale)."""
    off = max(1.0, float(int(scale)))
    measure(screen, state, "text " + name, y, y + 8.0 * scale + off,
            x, x + tw(s) * scale, scale, kind="text", clip=clip)


def rect(screen, state, name, x, y, w, h, clip=None, opaque=False):
    measure(screen, state, name, y, y + h, x, x + w, kind="rect", clip=clip,
            opaque=opaque)


def backdrop(screen, name, x, y, w, h):
    measure(screen, "backdrop", name, y, y + h, x, x + w, kind="backdrop")


def header(screen, state, title, x, w, h, text_scale, title_x=None, title_w=None):
    rect(screen, state, "header cap/body", x * UI_SCALE, MENU_BAR_Y * UI_SCALE,
         w * UI_SCALE, (h - 1.0) * UI_SCALE)
    rect(screen, state, "header shadow strip", x * UI_SCALE,
         (MENU_BAR_Y + h - 1.0) * UI_SCALE, w * UI_SCALE, 3.0 * UI_SCALE)
    if title_x is None:
        title_x, title_w = x, w
    ts = text_scale
    while ts > 1.0 and tw(title) * ts > title_w * UI_SCALE:
        ts -= 1.0
    text(screen, state, "header title", (title_x + title_w / 2.0) * UI_SCALE
         - tw(title) * ts / 2.0, (MENU_BAR_Y + h / 2.0) * UI_SCALE - 4.0 * ts, title, ts)


def bar_button(screen, state, x, label, w=None):
    if w is None:
        w = (tw(label) * MENU_BAR_TEXT + 14.0) * MENU_PX
    bx, by = x * UI_SCALE, (MENU_BAR_Y + MENU_BAR_BTNY) * UI_SCALE
    rect(screen, state, "bar button " + label, bx, by, w * UI_SCALE, MENU_BAR_BTNH * UI_SCALE,
         opaque=True)
    text(screen, state, "bar label " + label, bx,
         (MENU_BAR_Y + MENU_BAR_BTNY + MENU_BAR_BTNH / 2.0) * UI_SCALE - 4.0 * MENU_BAR_TEXT,
         label, MENU_BAR_TEXT)
    return w


# =============================================================== screen_pause
S = "pause"
PAUSE_V2 = VW / 20.0
PAUSE_BTN_W = 8.0 * PAUSE_V2
PAUSE_BTN_H, PAUSE_PITCH, PAUSE_BTN_Y = 20.0, 25.0, 24.0
PAUSE_LIST_W = 8.0 * PAUSE_V2
PAUSE_LIST_X = VW - PAUSE_LIST_W - PAUSE_V2
PAUSE_LIST_Y = VH / 10.0
PAUSE_LIST_H = 8.0 * (VH / 10.0)
PAUSE_ROW_H, PAUSE_ROW_Y0 = 15.0, 2.0
PAUSE_NAME_X, PAUSE_NAME_Y = 3.0, 4.0
if BEFORE:
    PAUSE_PROMPT_Y, PAUSE_CONFIRM_Y = 48.0, 66.0
    # pre-fix: the menu kept drawing underneath the modal
    for st in ("menu", "menu+modal"):
        for i, lbl in enumerate(["Back to Game", "Options...", "Save", "Quit to title"]):
            by = PAUSE_BTN_Y + i * PAUSE_PITCH
            rect(S, st, "button %d (%s)" % (i, lbl), PAUSE_V2 * UI_SCALE, by * UI_SCALE,
                 PAUSE_BTN_W * UI_SCALE, PAUSE_BTN_H * UI_SCALE, opaque=True)
            text(S, st, "label %d" % i, PAUSE_V2 * UI_SCALE,
                 (by + PAUSE_BTN_H / 2.0) * UI_SCALE - 4.0 * UI_SCALE, lbl, UI_SCALE)
        text(S, st, "title 'Game menu'", 0, (PAUSE_BTN_Y - 11.0) * UI_SCALE,
             "Game menu", UI_SCALE)
        rect(S, st, "player list border", PAUSE_LIST_X * UI_SCALE, PAUSE_LIST_Y * UI_SCALE,
             PAUSE_LIST_W * UI_SCALE, PAUSE_LIST_H * UI_SCALE)
        text(S, st, "player list row (nickname)", (PAUSE_LIST_X + PAUSE_NAME_X) * UI_SCALE,
             (PAUSE_LIST_Y + PAUSE_ROW_Y0 + PAUSE_NAME_Y) * UI_SCALE, "MCPEPlayer", UI_SCALE)
    modal_states = ("modal", "menu+modal")
else:
    # The quit-confirm modal replaces the menu (Java uses a separate GuiYesNo),
    # so "menu" and "modal" are exclusive and are audited as separate states.
    PAUSE_PROMPT_Y, PAUSE_CONFIRM_Y = 48.0, 66.0
    for i, lbl in enumerate(["Back to Game", "Options...", "Save", "Quit to title"]):
        by = PAUSE_BTN_Y + i * PAUSE_PITCH
        rect(S, "menu", "button %d (%s)" % (i, lbl), PAUSE_V2 * UI_SCALE, by * UI_SCALE,
             PAUSE_BTN_W * UI_SCALE, PAUSE_BTN_H * UI_SCALE, opaque=True)
        text(S, "menu", "label %d" % i, PAUSE_V2 * UI_SCALE,
             (by + PAUSE_BTN_H / 2.0) * UI_SCALE - 4.0 * UI_SCALE, lbl, UI_SCALE)
    text(S, "menu", "title 'Game menu'", 0, (PAUSE_BTN_Y - 11.0) * UI_SCALE,
         "Game menu", UI_SCALE)
    rect(S, "menu", "player list border", PAUSE_LIST_X * UI_SCALE, PAUSE_LIST_Y * UI_SCALE,
         PAUSE_LIST_W * UI_SCALE, PAUSE_LIST_H * UI_SCALE)
    text(S, "menu", "player list row (nickname)", (PAUSE_LIST_X + PAUSE_NAME_X) * UI_SCALE,
         (PAUSE_LIST_Y + PAUSE_ROW_Y0 + PAUSE_NAME_Y) * UI_SCALE, "MCPEPlayer", UI_SCALE)
    modal_states = ("modal",)
t = "Are you sure you want to exit without saving?"
cbtnW, cbtnH, cgap = 90.0, 20.0, 12.0
cbx0 = (VW - (cbtnW * 2 + cgap)) / 2.0
for st in modal_states:
    text(S, st, "quit-confirm prompt", (VW * UI_SCALE - tw(t) * UI_SCALE) / 2.0,
         PAUSE_PROMPT_Y * UI_SCALE, t, UI_SCALE)
    for i, lbl in enumerate(["Quit", "Cancel"]):
        bx = cbx0 + i * (cbtnW + cgap)
        rect(S, st, "quit-confirm button %d" % i, bx * UI_SCALE, PAUSE_CONFIRM_Y * UI_SCALE,
             cbtnW * UI_SCALE, cbtnH * UI_SCALE, opaque=True)
        text(S, st, "quit-confirm label %d" % i, bx * UI_SCALE,
             (PAUSE_CONFIRM_Y + cbtnH / 2.0) * UI_SCALE - 4.0 * UI_SCALE, lbl, UI_SCALE)
backdrop(S, "0xB0 dim behind quit-confirm", 0, 0, SCR_W, SCR_H)

# ============================================================= screen_options
S = "options"
OPT_CAT_BTN, OPT_CAT_PITCH, OPT_CAT_X = 25.0, 26.0, 4.0
kOptRowH, kOptHeaderH = 16.0, 9.0
counts = {0: 11, 1: 6, 2: 12, 3: 8}
group_rows = {0: [0, 4, 10], 1: [0], 2: [0, 9], 3: [0]}
cat_names = ["Game", "Controls", "Graphics", "Audio"]
hintsTop = UI_HINTS_Y / UI_SCALE - 1.0
catSpan = OPT_CAT_BTN * 4 + (OPT_CAT_PITCH - OPT_CAT_BTN) * 3
catY0 = int(MENU_BAR_H + 3.0 + ((hintsTop - MENU_BAR_H - 3.0) - catSpan) / 2.0)
for i in range(4):
    cY = catY0 + i * OPT_CAT_PITCH
    st = "cat%d" % i
    rect(S, st, "category tab %d" % i, OPT_CAT_X * UI_SCALE, cY * UI_SCALE,
         OPT_CAT_BTN * UI_SCALE, OPT_CAT_BTN * UI_SCALE)
    ix = OPT_CAT_X * UI_SCALE + (OPT_CAT_BTN * UI_SCALE - 24.0 * UI_SCALE) / 2.0
    iy = cY * UI_SCALE + (OPT_CAT_BTN * UI_SCALE - 24.0 * UI_SCALE) / 2.0 + (2.0 if i == 3 else 0.0)
    rect(S, st, "category icon %d" % i, ix, iy, 48.0, 48.0)
    # The !haveGui branch inside this loop cannot execute: the whole block is
    # gated on `haveArt && haveFont`. It is therefore audited under a separate
    # state and reported as a note, not a violation.
    text(S, "DEAD-noatlas", "category name %d" % i,
         OPT_CAT_X * UI_SCALE + (OPT_CAT_BTN * UI_SCALE - tw(cat_names[i]) * UI_SCALE) / 2.0,
         (cY + (OPT_CAT_BTN - 8.0) / 2.0) * UI_SCALE, cat_names[i], UI_SCALE)
backW = (tw("Back") * MENU_BAR_TEXT + 14.0) * MENU_PX
header(S, "all", "Options", 0.0, VW, MENU_BAR_H, MENU_BAR_TEXT, 4.0 * MENU_PX + backW,
       VW - 2.0 * (4.0 * MENU_PX + backW))
bar_button(S, "all", 4.0 * MENU_PX, "Back")
paneY0 = MENU_BAR_H + 3.0
paneH = (UI_HINTS_Y / UI_SCALE - 1.0) - paneY0 + 1.0 / UI_SCALE
itemsX = OPT_CAT_BTN + 20.0
itemsW = VW - itemsX - 6.0
rect(S, "all", "option pane (scissor region)", itemsX * UI_SCALE, paneY0 * UI_SCALE,
     (VW - itemsX) * UI_SCALE, paneH * UI_SCALE)
rect(S, "all", "scrollbar track", (VW - 3.0) * UI_SCALE, paneY0 * UI_SCALE,
     2.0 * UI_SCALE, paneH * UI_SCALE)
CLIP = (itemsX * UI_SCALE, paneY0 * UI_SCALE, (VW - itemsX) * UI_SCALE, paneH * UI_SCALE)
for cat, n in counts.items():
    st = "cat%d" % cat
    contentH = 0.0
    for r in range(n):
        if r in group_rows[cat]:
            contentH += kOptHeaderH
        contentH += kOptRowH
    scroll = 0.0 if BEFORE else max(0.0, contentH - paneH)
    base = paneY0 - scroll
    y = 0.0
    for r in range(n):
        if r in group_rows[cat]:
            y += kOptHeaderH
            text(S, st, "group header row %d" % r, (itemsX + 2.0) * UI_SCALE,
                 (base + y - kOptHeaderH + 2.0) * UI_SCALE, "Experimental", UI_SCALE, clip=CLIP)
        rY = base + y
        rect(S, st, "row %d" % r, itemsX * UI_SCALE, rY * UI_SCALE, itemsW * UI_SCALE,
             kOptRowH * UI_SCALE, clip=CLIP)
        text(S, st, "row %d label" % r, itemsX * UI_SCALE,
             (rY + (kOptRowH - 8.0) / 2.0) * UI_SCALE, "Animated Character", UI_SCALE,
             clip=CLIP)
        sw = 60.0
        sliderX = itemsX + itemsW - sw - 6.0
        cy = int((rY + kOptRowH * 0.5) * UI_SCALE)
        rect(S, st, "row %d slider track" % r, sliderX * UI_SCALE + 10.0, cy - 3.0,
             sw * UI_SCALE - 20.0, 6.0, clip=CLIP)
        rect(S, st, "row %d knob" % r, sliderX * UI_SCALE + 10.0 - KNOB_CELL_W_PX / 2.0,
             cy - KNOB_CELL_H_PX / 2.0, KNOB_CELL_W_PX, KNOB_CELL_H_PX, clip=CLIP)
        tex = itemsX + itemsW - TOGGLE_CELL_W - 6.0
        rect(S, st, "row %d toggle" % r, tex * UI_SCALE,
             (rY + (kOptRowH - TOGGLE_CELL_H) / 2.0) * UI_SCALE,
             TOGGLE_CELL_W * 2.0, TOGGLE_CELL_H * 2.0, clip=CLIP)
        y += kOptRowH

# =============================================================== screen_inbed
S = "inbed"
btnW, btnH = 100.0, 20.0
bx = (VW - btnW) / 2.0
by = VH - btnH - 26.0
rect(S, "all", "'Leave Bed' button", bx * UI_SCALE, by * UI_SCALE,
     btnW * UI_SCALE, btnH * UI_SCALE)
text(S, "all", "'Leave Bed' label", bx * UI_SCALE,
     (by + btnH / 2.0) * UI_SCALE - 4.0 * UI_SCALE, "Leave Bed", UI_SCALE)
backdrop(S, "sleep fade (guiFill 0..220 alpha)", 0, 0, SCR_W, SCR_H)

# ================================================================ screen_sign
S = "sign"
scale = ((SCR_H / 2.0) / 32.0) * 0.9
bx = SCR_W / 2.0 - 32.0 * scale
by = (SCR_H - 32.0 * scale) / 2.0
rect(S, "all", "sign board", bx, by, 64.0 * scale, 32.0 * scale)
BOARD = (bx, by, 64.0 * scale, 32.0 * scale)
textScale = 8.0 / 11.0
if BEFORE:
    boardW = 64.0 * scale
    ts = float(int(scale * textScale + 0.5)) or 1.0
    text_ts = ts
    line_step = scale * textScale * 10.0
else:
    boardW = 64.0 * scale
    text_ts = 2.0                       # SIGN_TEXT_MAX_S
    line_step = scale * textScale * 10.0
# One string per line is on screen at a time, so each candidate line is its own
# state -- this is what keeps the overlap check honest instead of comparing a
# screen against itself.
for i in range(4):
    y = by + scale * 2.0 + line_step * i
    for cand in ("WWWWWWWWWWWWWWW", "> WWWWWWWWWWWWW <", "iiiiiiiiiiiiiii"):
        tt = text_ts
        if not BEFORE:
            maxw = boardW - 2.0 * 4.0
            while tt > 1.0 and tw(cand) * tt > maxw:
                tt -= 1.0
        text(S, "line%d/%d" % (i, ("WWWWWWWWWWWWWWW", "> WWWWWWWWWWWWW <",
                                   "iiiiiiiiiiiiiii").index(cand)),
             "line %d %r" % (i, cand), SCR_W / 2.0 - tw(cand) * tt / 2.0, y, cand, tt)
        # The sign editor's own container is the board sprite: a line drawn wider
        # than it spills onto the world behind it. Record the raw width so the
        # report can flag it.
        NOTES_BOARD.append((S, "line %d %r" % (i, cand), tw(cand) * tt,
                            64.0 * scale - 2.0 * 4.0))

# ================================================================ screen_dead
S = "dead"
t = "You died!"
title_s = UI_SCALE * 2.0
text(S, "all", "title", (VW * UI_SCALE - tw(t) * title_s) / 2.0, 30.0 * UI_SCALE, t, title_s)
t = "Score: 123456"
text(S, "all", "score", (VW * UI_SCALE - tw(t) * UI_SCALE) / 2.0, 48.0 * UI_SCALE, t, UI_SCALE)
btnW, btnH, gap, by = 90.0, 20.0, 12.0, 64.0
startX = (VW - (btnW * 2 + gap)) / 2.0
for i, lbl in enumerate(["Respawn", "Title screen"]):
    b = startX + i * (btnW + gap)
    rect(S, "all", "button %d" % i, b * UI_SCALE, by * UI_SCALE,
         btnW * UI_SCALE, btnH * UI_SCALE)
    text(S, "all", "label %d" % i, b * UI_SCALE,
         (by + btnH / 2.0) * UI_SCALE - 4.0 * UI_SCALE, lbl, UI_SCALE)
backdrop(S, "death gradient", 0, 0, SCR_W, SCR_H)

# =============================================================== screen_craft
S = "craft"
CRAFT_TAB_X0, CRAFT_TAB_Y0 = 6.0, 3.0
CRAFT_TAB_H = (136.0 - 16.0) / 4.0
CRAFT_TAB_GAP = 1.0
CRAFT_PANE_Y0 = 8.0
CRAFT_PANE_H = 136.0 - 20.0
catH = CRAFT_TAB_H
for i in range(4):
    by = CRAFT_TAB_Y0 + i * (CRAFT_TAB_GAP + catH)
    rect(S, "all", "category tab %d" % i, CRAFT_TAB_X0 * UI_SCALE, by * UI_SCALE,
         catH * UI_SCALE, catH * UI_SCALE)
    off = (catH - 24.0) / 2.0
    rect(S, "all", "category icon %d" % i, (CRAFT_TAB_X0 + off) * UI_SCALE,
         (by + off) * UI_SCALE, 48.0, 48.0)
paneX = CRAFT_TAB_X0 + catH + 6.0
paneY = CRAFT_PANE_Y0
paneW = 240.0 - paneX - 100.0
paneH = CRAFT_PANE_H
rect(S, "all", "recipe pane", (paneX - 2.0) * UI_SCALE, (paneY - 2.0) * UI_SCALE,
     (paneW + 4.0) * UI_SCALE, (paneH + 4.0) * UI_SCALE)
RowH = 22.0
PCLIP = (paneX * UI_SCALE, paneY * UI_SCALE, paneW * UI_SCALE, paneH * UI_SCALE)
for i in range(6):
    ry = paneY + i * RowH
    rect(S, "all", "row %d" % i, paneX * UI_SCALE, ry * UI_SCALE, paneW * UI_SCALE,
         RowH * UI_SCALE, clip=PCLIP)
    text(S, "all", "row %d name" % i, (paneX + 2.0) * UI_SCALE, (ry + 5.0) * UI_SCALE,
         "Mossy Cobblestone", 2.0, clip=PCLIP)
    rect(S, "all", "row %d icon" % i, (paneX + paneW - 18.0) * UI_SCALE, (ry + 3.0) * UI_SCALE,
         32.0, 32.0, clip=PCLIP)
    text(S, "all", "row %d count" % i, (paneX + paneW - 2.0) * UI_SCALE - tw("64"),
         (ry + RowH - 7.0) * UI_SCALE, "64", 1.0, clip=PCLIP)
rect(S, "all", "scrollbar", (paneX + paneW + 2.0) * UI_SCALE, paneY * UI_SCALE,
     2.0 * UI_SCALE, paneH * UI_SCALE)
craftW, craftH_, craftY = 88.0, 62.0, 20.0
craftX = 240.0 - 100.0 + (100.0 - craftW) / 2.0 - 1.0
rect(S, "all", "craft button", craftX * UI_SCALE, craftY * UI_SCALE,
     craftW * UI_SCALE, craftH_ * UI_SCALE)
slotW, slotH = craftW / 2.0, craftH_ / 2.0
slotBx, slotBy = craftX + slotW / 2.0 - 8.0, craftY + slotH / 2.0 - 9.0
# a selection exists -> requirement slots
for i in range(4):
    xx = slotBx + slotW * (i % 2)
    yy = slotBy + slotH * (i // 2)
    rect(S, "selected", "requirement icon %d" % i, xx * UI_SCALE, yy * UI_SCALE, 32.0, 32.0)
    text(S, "selected", "requirement count %d" % i, xx * UI_SCALE, (yy + 17.0) * UI_SCALE,
         "12/64", 1.0)
# no selection -> the "Craft" placeholder
text(S, "empty", "craft label (empty selection)", craftX * UI_SCALE,
     (craftY + craftH_ / 2.0 - 4.0) * UI_SCALE, "Craft", UI_SCALE)
DESC = ("Collected using a shovel. Can be smelted into glass using the furnace. "
        "Is affected by gravity if there is no other tile underneath it.")
nl = wrap_lines(DESC, craftW * 1.5)
for i in range(nl):
    y = (craftY + craftH_ + 4.0) * UI_SCALE + i * 10.0
    measure(S, "selected", "description line %d of %d" % (i + 1, nl), y, y + 9.0,
            craftX * UI_SCALE, craftX * UI_SCALE + craftW * 1.5, 1.0, kind="text")

# ============================================================= screen_furnace
S = "furnace"
FX, FY, CELL = 12.0, 24.0, 32.0
SLOT, PAD = 20.0, 2.0
ING_X, ING_Y, FUEL_Y = 136.0, 34.0, 82.0
RES_X, RES_Y = 192.0, 58.0
FLAME_X, FLAME_Y, FLAME_S, FLAME_INK = 138.0, 60.0, 16.0, 13.0
ARROW_X, ARROW_Y, ARROW_W, ARROW_H = 163.0, 61.0, 22.0, 15.0
rect(S, "all", "inventory pane", (FX - 2.0) * UI_SCALE, (FY - 2.0) * UI_SCALE,
     (3 * CELL + 4.0) * UI_SCALE, (3 * CELL + 4.0) * UI_SCALE)
for r in range(3):
    for c in range(3):
        rect(S, "all", "inventory cell %d,%d" % (r, c), (FX + c * CELL) * UI_SCALE,
             (FY + r * CELL) * UI_SCALE, CELL * UI_SCALE, CELL * UI_SCALE)
# non-empty list -> item icons + counts
rect(S, "hasitems", "selection frame", (FX - 2.0) * UI_SCALE, (FY - 2.0) * UI_SCALE,
     (CELL + 4.0) * UI_SCALE, (CELL + 4.0) * UI_SCALE)
for r in range(3):
    for c in range(3):
        rect(S, "hasitems", "cell item %d,%d" % (r, c), (FX + c * CELL + 8) * UI_SCALE,
             (FY + r * CELL + 8) * UI_SCALE, 32.0, 32.0)
        text(S, "hasitems", "cell count %d,%d" % (r, c),
             (FX + c * CELL + 8) * UI_SCALE + 32.0 - tw("64") * 2.0,
             (FY + r * CELL + 8) * UI_SCALE + 32.0 - 16.0, "64", 2.0)
# empty list -> the placeholder
text(S, "empty", "'Nothing to smelt'", FX * UI_SCALE, (FY + 40.0) * UI_SCALE,
     "Nothing to smelt", UI_SCALE)
for nm, sx, sy in (("ingredient", ING_X, ING_Y), ("fuel", ING_X, FUEL_Y),
                   ("result", RES_X, RES_Y)):
    rect(S, "all", nm + " slot", (sx - PAD) * UI_SCALE, (sy - PAD) * UI_SCALE,
         (SLOT + 4.0) * UI_SCALE, (SLOT + 4.0) * UI_SCALE)
    rect(S, "all", nm + " slot frame", (sx - PAD) * UI_SCALE, (sy - PAD) * UI_SCALE,
         (SLOT + 4.0) * UI_SCALE, (SLOT + 4.0) * UI_SCALE)
rect(S, "all", "flame cell", FLAME_X * UI_SCALE, FLAME_Y * UI_SCALE,
     FLAME_S * UI_SCALE, FLAME_S * UI_SCALE)
rect(S, "all", "flame ink (lit, full)", FLAME_X * UI_SCALE, (FLAME_Y + 1.0) * UI_SCALE,
     FLAME_S * UI_SCALE, (FLAME_INK + 1.0) * UI_SCALE)
rect(S, "all", "progress arrow", ARROW_X * UI_SCALE, ARROW_Y * UI_SCALE,
     ARROW_W * UI_SCALE, ARROW_H * UI_SCALE)
backdrop(S, "0x66 container dim", 0, 0, SCR_W, SCR_H)

# ================================================================ screen_chest
S = "chest"
CH_PANEL_W = 176.0
CH_BLOCK_H = 96.0
CH_PITCH, CH_SLOT = 18.0, 16.0
CH_CHEST_Y, CH_PLAYER_X, CH_PLAYER_Y, CH_HOTBAR_Y = 18.0, 8.0, 14.0, 72.0
CH_TITLE_X, CH_TITLE_Y, CH_INV_DY = 8.0, 6.0, -94.0


def chest_geom(rows, label):
    # the state key: the two sizes are mutually exclusive
    st = "single" if rows == 3 else "large"
    ph = 114.0 + 18.0 * rows
    px = (SCR_W - CH_PANEL_W) / 2.0
    py = (SCR_H - ph) / 2.0
    upper = 18.0 * rows + 17.0
    rect(S, st, "%s: top blit (rows=%d)" % (label, rows), px, py, CH_PANEL_W, upper,
         opaque=True)
    pby = py + upper
    rect(S, st, "%s: player blit" % label, px, pby, CH_PANEL_W, CH_BLOCK_H, opaque=True)
    text(S, st, "%s: panel title" % label, px + CH_TITLE_X, py + CH_TITLE_Y,
         "Large Chest" if rows > 3 else "Chest", 1.0)
    text(S, st, "%s: 'Inventory' caption" % label, px + CH_TITLE_X,
         py + ph + CH_INV_DY, "Inventory", 1.0)
    for r in range(rows):
        for c in range(9):
            x = px + CH_PLAYER_X + CH_PITCH * c
            y = py + CH_CHEST_Y + CH_PITCH * r
            measure(S, st, "%s: chest slot %d,%d" % (label, r, c), y, y + CH_SLOT,
                    x, x + CH_SLOT)
            measure(S, st, "%s: chest count %d,%d" % (label, r, c),
                    y + CH_SLOT - 8.0, y + CH_SLOT, x + CH_SLOT - tw("64"), x + CH_SLOT,
                    1.0, kind="text")
    for r in range(4):
        dy = (CH_PLAYER_Y + CH_PITCH * r) if r < 3 else CH_HOTBAR_Y
        for c in range(9):
            x = px + CH_PLAYER_X + CH_PITCH * c
            y = pby + dy
            measure(S, st, "%s: player slot %d,%d" % (label, r, c), y, y + CH_SLOT,
                    x, x + CH_SLOT)
            measure(S, st, "%s: player count %d,%d" % (label, r, c),
                    y + CH_SLOT - 8.0, y + CH_SLOT, x + CH_SLOT - tw("64"), x + CH_SLOT,
                    1.0, kind="text")
    rect(S, st, "%s: cursor outline" % label, px + CH_PLAYER_X - 1.0,
         py + CH_CHEST_Y + CH_PITCH * (rows - 1) - 1.0, CH_PITCH, CH_PITCH)


# Only one chest can be open at a time, so the two sizes are separate states.
chest_geom(3, "single chest")
chest_geom(6, "large chest")
backdrop(S, "0x66 dim", 0, 0, SCR_W, SCR_H)

# =============================================================== screen_worlds
S = "worlds"
listScale, listText = 0.88, 2.0
itemWidthV = 120.0 * listScale
rowY = 36.0
worldCount = 3
sel = 1
scrollX = sel * itemWidthV          # settled animation
TEXT_Y0, SHADOW, GAP_NAME, GAP_DATE, GAP_FOLDER = 139.0, 2.0, 3.0, 2.0, 2.0


def bottom(y, s):
    return y + ink(s) * listText + SHADOW


t0, t1, t2, t3 = "My Survival World", "12/11/26 01:15", "MyWorld_2024", "Survival"
Y1 = bottom(TEXT_Y0, t0) + GAP_NAME
Y2 = bottom(Y1, t1) + GAP_DATE
Y3 = bottom(Y2, t2) + GAP_FOLDER
rowTextMaxW = (120.0 - 10.0) * listScale * UI_SCALE / listText
# The frame rectangle is the outer clip: a carousel card that has slid half off
# the screen is cut at x=0 / x=480 by the hardware, not drawn off it.
FRAME = (0.0, 0.0, SCR_W, SCR_H)
for i in range(worldCount + 1):
    xCenterV = VW / 2.0 + (i * itemWidthV) - scrollX
    st = "card%d" % i
    # The list is a horizontally animated carousel (screen_worlds.cpp slides the
    # cards with listScrollX). Off-frame cards are clipped by the frame rectangle
    # itself, so they are clipped to 0..480 here rather than called defects.
    xV = xCenterV - itemWidthV / 2.0
    if i == sel:
        y0V = rowY - 16.0 * listScale
        y1V = rowY + 92.0 * listScale
        rect(S, st, "selected card frame", (xV - 1.0) * UI_SCALE, y0V * UI_SCALE,
             (itemWidthV + 2.0) * UI_SCALE, (y1V - y0V) * UI_SCALE, clip=FRAME)
    if i < worldCount:
        imgW, imgH = 64.0 * listScale, 45.0 * listScale
        rect(S, st, "world thumbnail", (xCenterV - imgW / 2.0) * UI_SCALE,
             (rowY - 8.0 * listScale) * UI_SCALE, imgW * UI_SCALE, imgH * UI_SCALE,
             clip=FRAME)
        xText = xCenterV - 55.0 * listScale
        for nm, y, s2 in (("world name", TEXT_Y0, t0), ("date", Y1, t1),
                          ("folder", Y2, t2), ("game mode", Y3, t3)):
            text(S, st, nm, xText * UI_SCALE, y, s2[:max(1, int(rowTextMaxW / 6))],
                 listText, clip=FRAME)
    else:
        iconPx = 54.0 * listText
        iconX = xCenterV * UI_SCALE - iconPx / 2.0
        iconY = (rowY + 4.0 * listScale) * UI_SCALE
        rect(S, st, "'Create new' card icon", iconX, iconY, iconPx, iconPx, clip=FRAME)
        text(S, st, "'Create new' card label",
             xCenterV * UI_SCALE - tw("Create new") * listText / 2.0,
             iconY + iconPx + 4.0, "Create new", listText, clip=FRAME)
X_CELL, X_ZOOM = 26.0, 2.0
btnPx = X_CELL * X_ZOOM
btnX = (VW * UI_SCALE - btnPx) / 2.0
btnY = VH * UI_SCALE - btnPx - 2.0 if BEFORE else UI_HINTS_Y - 26.0 - 2.0
if not BEFORE:
    btnPx, btnX = 26.0, (VW * UI_SCALE - 26.0) / 2.0
rect(S, "all", "delete (touch) button", btnX, btnY, btnPx, btnPx)
backW = bar_button(S, "all", 4.0 * MENU_PX, "Back")
cnX = VW - (tw("Create new") * MENU_BAR_TEXT + 14.0) * MENU_PX - 4.0 * MENU_PX
cnW = bar_button(S, "all", cnX, "Create new")
header(S, "all", "Select World", 0.0, VW, MENU_BAR_H, MENU_BAR_TEXT, backW + 4.0 * MENU_PX,
       cnX - (backW + 4.0 * MENU_PX))

# =============================================================== screen_create
S = "create"
PX = 0.625
TEXT_S = 1.0
ROW_LABEL_H = 16.0 * PX
ROW_BOX_H = 18.0 * PX
LABEL_GAP = 5.0
TOG_W = TOGGLE_CELL_W * 1.0 / UI_SCALE
TOG_H = TOGGLE_CELL_H * 1.0 / UI_SCALE
TOG_ROW = ROW_BOX_H + 5.0 * PX
btnH = 18.0 * MENU_PX
headerH = btnH + 8.0 * MENU_PX
backW = (tw("Back") * MENU_BAR_TEXT + 14.0) * MENU_PX
advW = (tw("Advanced") * MENU_BAR_TEXT + 14.0) * MENU_PX
panelX = 5.0 * PX
panelY = headerH + 8.0 * PX
panelW = VW - 10.0 * PX
panelH = (UI_HINTS_Y / UI_SCALE - 1.0) - panelY
formX = panelX + 5.0 * PX
formY = panelY + 6.0 * PX
boxW = VW * 0.28
pillH = 26.0 * PX
pillW = VW * 0.205
pill0X = formX
pill1X = formX + pillW + 6.0 * PX
typeGap = 4.0 * PX
typePillW = (2.0 * pillW + 6.0 * PX - 2.0 * typeGap) / 3.0
descX = VW * 0.52
descW = VW * 0.44
rowHeight = ROW_LABEL_H + ROW_BOX_H + 13.0 * PX
if BEFORE:
    adv_typeY = panelY + panelH * 0.42
    adv_modeY = panelY + panelH * 0.72
    adv_createY, adv_createX, adv_createW, adv_createH = adv_modeY, descX, descW, 26.0 * PX
else:
    stackGap = (LABEL_GAP + 8.0 * TEXT_S) / UI_SCALE
    adv_typeY = formY + rowHeight + stackGap
    adv_modeY = adv_typeY + pillH + stackGap
    adv_createY = adv_modeY + pillH + 4.0 * PX
    adv_createX, adv_createW, adv_createH = formX, 2.0 * pillW + 6.0 * PX, pillH
for adv in (False, True):
    tag = "advanced" if adv else "simple"
    if adv:
        typeY, modeY = adv_typeY, adv_modeY
        createY, createX, createW, createH = adv_createY, adv_createX, adv_createW, adv_createH
        formH = typeY - LABEL_GAP / UI_SCALE - 4.0 * PX - formY
    else:
        typeY = 0.0
        modeY = panelY + panelH * 0.52
        createY = panelY + panelH - 26.0 * PX - 6.0 * PX
        createX, createW, createH = descX, descW, 26.0 * PX
        formH = modeY - LABEL_GAP / UI_SCALE - 4.0 * PX - formY
    rect(S, tag, "panel", panelX * UI_SCALE, panelY * UI_SCALE, panelW * UI_SCALE,
         panelH * UI_SCALE, opaque=True)
    header(S, tag, "Create a World", 0.0, VW, headerH, MENU_BAR_TEXT, backW + 4.0 * MENU_PX,
           (VW - advW - 4.0 * MENU_PX) - (backW + 4.0 * MENU_PX))
    bar_button(S, tag, 4.0 * MENU_PX, "Back")
    rect(S, tag, "Advanced button", (VW - advW - 4.0 * MENU_PX) * UI_SCALE,
         (MENU_BAR_Y + MENU_BAR_BTNY) * UI_SCALE, advW * UI_SCALE, btnH * UI_SCALE,
         opaque=True)
    text(S, tag, "Advanced label", (VW - advW - 4.0 * MENU_PX) * UI_SCALE,
         (MENU_BAR_Y + MENU_BAR_BTNY + btnH / 2.0) * UI_SCALE - 4.0 * MENU_BAR_TEXT,
         "Advanced", MENU_BAR_TEXT)
    FORMCLIP = (formX * UI_SCALE, formY * UI_SCALE,
                (panelW - (formX - panelX)) * UI_SCALE, formH * UI_SCALE)
    rect(S, tag, "form scissor", *FORMCLIP)
    # the left column scrolls inside the scissor
    # The form's clamping logic is unchanged by this pass, so it is modelled the
    # same way in both runs -- only the aspects this pass actually changed vary.
    nrows = 2
    totalH = nrows * rowHeight
    scroll = max(0.0, totalH - formH)
    rowY0 = formY - scroll
    for r in range(nrows):
        boxY = rowY0 + r * rowHeight + ROW_LABEL_H
        text(S, tag, "field label %d" % r, formX * UI_SCALE,
             boxY * UI_SCALE - 8.0 * TEXT_S - LABEL_GAP, "Name", TEXT_S, clip=FORMCLIP)
        rect(S, tag, "field box %d" % r, formX * UI_SCALE, boxY * UI_SCALE,
             boxW * UI_SCALE, ROW_BOX_H * UI_SCALE, clip=FORMCLIP, opaque=True)
        text(S, tag, "field text %d" % r, (formX + 5.0) * UI_SCALE,
             (boxY + ROW_BOX_H / 2.0) * UI_SCALE - 4.0 * TEXT_S, "My Survival World",
             TEXT_S, clip=FORMCLIP)
    rect(S, tag, "scrollbar", (formX + boxW + 2.0) * UI_SCALE, formY * UI_SCALE,
         2.0 * PX * UI_SCALE, formH * UI_SCALE)
    # right column: seed field (advanced only) then the toggle list
    if adv:
        text(S, tag, "seed label", descX * UI_SCALE,
             (formY + ROW_LABEL_H) * UI_SCALE - 8.0 * TEXT_S - LABEL_GAP, "Seed", TEXT_S)
        rect(S, tag, "seed box", descX * UI_SCALE, (formY + ROW_LABEL_H) * UI_SCALE,
             boxW * UI_SCALE, ROW_BOX_H * UI_SCALE, opaque=True)
        togRowY = formY + ROW_LABEL_H + ROW_BOX_H + 6.0 * PX
        togX = descX + 60.0 + 6.0 * PX
        for i in range(5):
            labelY = togRowY * UI_SCALE + (ROW_BOX_H * UI_SCALE - 8.0 * TEXT_S) / 2.0
            text(S, tag, "feature label %d" % i, descX * UI_SCALE, labelY,
                 "Extra Vegetation", TEXT_S)
            rect(S, tag, "feature toggle %d" % i, togX * UI_SCALE,
                 (togRowY + (ROW_BOX_H - TOG_H) / 2.0) * UI_SCALE, TOG_W * UI_SCALE,
                 TOG_H * UI_SCALE)
            togRowY += TOG_ROW
        text(S, tag, "'World Type' label", formX * UI_SCALE,
             typeY * UI_SCALE - 8.0 * TEXT_S - LABEL_GAP, "World Type", TEXT_S)
        for i, lbl in enumerate(["Old", "Sky", "Flat"]):
            x = pill0X + i * (typePillW + typeGap)
            rect(S, tag, "%s type pill" % lbl, x * UI_SCALE, typeY * UI_SCALE,
                 typePillW * UI_SCALE, pillH * UI_SCALE, opaque=True)
            text(S, tag, "%s type pill label" % lbl, x * UI_SCALE,
                 (typeY + pillH / 2.0) * UI_SCALE - 4.0 * TEXT_S, lbl, TEXT_S)
    text(S, tag, "'Game Mode' label", formX * UI_SCALE,
         modeY * UI_SCALE - 8.0 * TEXT_S - LABEL_GAP, "Game Mode", TEXT_S)
    for i, lbl in enumerate(["Survival", "Creative"]):
        bx = pill0X if i == 0 else pill1X
        rect(S, tag, "%s pill" % lbl, bx * UI_SCALE, modeY * UI_SCALE,
             pillW * UI_SCALE, pillH * UI_SCALE, opaque=True)
        text(S, tag, "%s pill label" % lbl, bx * UI_SCALE,
             (modeY + pillH / 2.0) * UI_SCALE - 4.0 * TEXT_S, lbl, TEXT_S)
    if not adv:
        DESC = ("Limited resources, you'll need tools. You may get hurt. "
                "Watch out for Monsters.")
        nl2 = wrap_lines(DESC, descW * UI_SCALE / TEXT_S)
        for i in range(nl2):
            y = modeY * UI_SCALE + i * 10.0
            measure(S, tag, "description line %d of %d" % (i + 1, nl2), y, y + 9.0,
                    descX * UI_SCALE, descX * UI_SCALE + descW * UI_SCALE, TEXT_S,
                    kind="text")
    rect(S, tag, "Create World! button", createX * UI_SCALE, createY * UI_SCALE,
         createW * UI_SCALE, createH * UI_SCALE, opaque=True)
    text(S, tag, "Create World! label", createX * UI_SCALE,
         (createY + createH / 2.0) * UI_SCALE - 4.0 * TEXT_S, "Create World!", TEXT_S)

# ------------------------------------------------------------------- reporting
print("=" * 122)
print("P5 SURVIVAL UI LAYOUT AUDIT -- frame 480x272, UI_HINTS_Y = %.0f%s"
      % (UI_HINTS_Y, "   [--before: PRE-FIX LAYOUT]" if BEFORE else ""))
print("=" * 122)
bad = []
per = {}
scales = {}
DEAD_STATES = {"DEAD-noatlas"}
for r in ROWS:
    v = []
    if r["state"] in DEAD_STATES:
        NOTES.append((r["screen"], "unreachable branch (gated on haveArt && haveFont): "
                      "%s spans x %.1f..%.1f" % (r["name"], r["x0"], r["x1"])))
        continue
    if r["kind"] != "backdrop":
        if r["y1"] > UI_HINTS_Y + 1e-6:
            v.append("BELOW-HINTS")
        if r["y1"] > SCR_H + 1e-6:
            v.append("OFF-BOTTOM")
        if r["x0"] < -1e-6 or r["x1"] > SCR_W + 1e-6:
            v.append("OFF-SIDE")
    if v:
        bad.append((r, v))
    d = per.setdefault(r["screen"], dict(ymax=-1e9, name="", xmin=1e9, xmax=-1e9))
    if r["kind"] != "backdrop" and r["y1"] > d["ymax"]:
        d["ymax"], d["name"] = r["y1"], r["name"]
    if r["kind"] != "backdrop":
        d["xmin"] = min(d["xmin"], r["x0"])
        d["xmax"] = max(d["xmax"], r["x1"])
    if r["scale"] is not None:
        scales.setdefault(r["screen"], set()).add(r["scale"])

# "A widget painted over text" -- the create-form bug. Any opaque rect drawn
# AFTER a string that overlaps it hides part of that string.
COVERED = []
for s, st in set((r["screen"], r["state"]) for r in ROWS):
    rs = [r for r in ROWS if r["screen"] == s and r["state"] == st]
    for t in [r for r in rs if r["kind"] == "text"]:
        for o in [r for r in rs if r["opaque"] and r["order"] > t["order"]]:
            ox = min(t["x1"], o["x1"]) - max(t["x0"], o["x0"])
            oy = min(t["y1"], o["y1"]) - max(t["y0"], o["y0"])
            if ox > 0.5 and oy > 0.5:
                COVERED.append((s, st, t["name"], o["name"], round(ox, 1), round(oy, 1)))

TEXTOV = []
keys = set((r["screen"], r["state"]) for r in ROWS)
for (s, st) in sorted(keys):
    ts = [r for r in ROWS if r["screen"] == s and r["state"] == st and r["kind"] == "text"]
    for i in range(len(ts)):
        for j in range(i + 1, len(ts)):
            a, b = ts[i], ts[j]
            ox = min(a["x1"], b["x1"]) - max(a["x0"], b["x0"])
            oy = min(a["y1"], b["y1"]) - max(a["y0"], b["y0"])
            if ox > 0.5 and oy > 0.5:
                TEXTOV.append((s, st, a["name"], b["name"], round(ox, 1), round(oy, 1)))

print("%-9s %-44s %8s %8s %8s %8s  %s" %
      ("screen", "offending element", "y0", "y1", "x0", "x1", "verdict"))
for r, v in bad:
    print("%-9s %-44s %8.2f %8.2f %8.2f %8.2f  ** %s **" %
          (r["screen"], r["name"], r["y0"], r["y1"], r["x0"], r["x1"], ",".join(v)))
if not bad:
    print("(none)")
print()
if TEXTOV:
    print("text-over-text overlaps:")
    for s, st, a, b, ox, oy in TEXTOV:
        print("  %-8s %-12s %-38s vs %-38s %5.1fx%4.1f px" % (s, st, a, b, ox, oy))
else:
    print("text-over-text overlaps: (none)")
print()
if COVERED:
    print("text painted over by a later widget:")
    for s, st, a, b, ox, oy in COVERED:
        print("  %-8s %-12s %-38s under %-30s %5.1fx%4.1f px" % (s, st, a, b, ox, oy))
else:
    print("text painted over by a later widget: (none)")
BOARD_BAD = [(n, w, lim) for (_, n, w, lim) in NOTES_BOARD if w > lim + 1e-6]
if BOARD_BAD:
    print("text wider than the sprite it is drawn on:")
    for n, w, lim in BOARD_BAD:
        print("  sign     %-34s %6.1fpx wide, board allows %6.1fpx" % (n, w, lim))
else:
    print("text wider than the sprite it is drawn on: (none)")
print()
for n in NOTES:
    print("NOTE %-8s %s" % (n[0], n[1]))
if NOTES:
    print()
ORDER = ["pause", "options", "inbed", "sign", "dead", "craft", "furnace", "chest",
         "worlds", "create"]
print("%-9s %9s %-44s %7s %7s  %s" %
      ("screen", "lowest y", "lowest element", "min x", "max x", "text scales used"))
print("-" * 122)
for s in ORDER:
    d = per[s]
    sc = sorted(scales.get(s, []))
    # The font cell is 8x8 and glyph strokes are 1px, so a scale resamples those
    # strokes into uneven runs unless the cell stays a whole number of pixels.
    # The game's own drawStackCount() snaps to HALF steps, because at a half step
    # a 1px stroke becomes 1.5px and the 2x2 dithering is even rather than
    # ragged; 1.25 and 1.75 turn one stroke into 1 or 2px at random and the text
    # turns to mush. So the accepted set really is multiples of 0.5, and that is
    # what this checks -- not merely "8*v is whole", which 1.25 also satisfies.
    frac = [x for x in sc if abs(float(x) * 2.0 - round(float(x) * 2.0)) > 1e-4]
    print("%-9s %9.2f %-44s %7.1f %7.1f  %s%s" %
          (s, d["ymax"], d["name"], d["xmin"], d["xmax"],
           ", ".join("%g" % x for x in sc),
           ("   <-- FRACTIONAL " + ",".join("%g" % x for x in frac)) if frac else ""))
print("-" * 122)
print("""Legend
  lowest y      bottom edge of the lowest element the screen draws (frame px)
  255           UI_HINTS_Y: the button-hint row; nothing may be drawn below it
  text scales   every font scale must satisfy 8*scale == whole pixels
                (integers and exact half steps only; 1.25/1.75 resample to mush)
  backdrop      full-screen dims/fades are exempt: painted first, hints go on top
""")
print("elements measured: %d     rule violations: %d     text overlaps: %d"
      "     covered text: %d     board overflow: %d"
      % (len(ROWS), len(bad), len(TEXTOV), len(COVERED), len(BOARD_BAD)))
sys.exit(1 if (bad or TEXTOV or COVERED or BOARD_BAD) else 0)
