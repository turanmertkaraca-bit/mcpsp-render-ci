#include "gpu/font.h"
#include <cmath>

#include "gpu/sprite.h"
#include "gpu/gu.h"

#include <cstring>

namespace {
const int CELL = 8;
const int COLS = 16;
const int LINE_HEIGHT = 10;
}

bool fontLoad(const char* path, Font* out) {
    if (!textureLoad(path, &out->tex))
        return false;
    out->lineHeight = LINE_HEIGHT;

    const unsigned char* px = (const unsigned char*)out->tex.data;
    const int stride = out->tex.texW;

    for (int i = 0; i < 256; i++) {
        int xt = i % COLS;
        int yt = i / COLS;
        int cellX = xt * CELL;
        int cellY = yt * CELL;

        int x = CELL - 1;
        for (; x >= 0; x--) {
            bool emptyColumn = true;
            for (int y = 0; y < CELL && emptyColumn; y++) {
                int px_x = cellX + x;
                int px_y = cellY + y;
                unsigned char alpha = px[((size_t)px_y * stride + px_x) * 4 + 3];
                if (alpha > 0)
                    emptyColumn = false;
            }
            if (!emptyColumn)
                break;
        }

        if (i == ' ')
            x = 4 - 2;
        out->charWidth[i] = (unsigned char)(x + 2);

        int b = CELL - 1;
        for (; b >= 0; b--) {
            bool emptyRow = true;
            for (int q = 0; q < CELL && emptyRow; q++) {
                unsigned char a = px[((size_t)(cellY + b) * stride + (cellX + q)) * 4 + 3];
                if (a > 0) emptyRow = false;
            }
            if (!emptyRow) break;
        }
        out->charBottom[i] = (unsigned char)(b + 1);
    }
    textureSwizzle(&out->tex);
    return true;
}

int fontTextInkRows(const Font* f, const char* text) {
    int rows = 0;
    for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
        const int b = f->charBottom[*p];
        if (b > rows) rows = b;
    }
    return rows;
}

void fontFree(Font* f) {
    textureFree(&f->tex);
    memset(f, 0, sizeof(*f));
}

namespace {
struct FontSpriteVertex {
    float u, v;
    unsigned int color;
    float x, y, z;
};
}

static void drawGlyphsBatched(const Font* f, float x, float y, const char* text,
                              unsigned int color, float scale, bool withShadow) {
    if (!text || !text[0]) return;
    int nGlyphs = 0;
    for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
        if (*p != '\n' && *p != ' ') nGlyphs++;
    }
    if (nGlyphs == 0) return;

    const int passes = withShadow ? 2 : 1;
    FontSpriteVertex* v = (FontSpriteVertex*)guFrameAllocPriority(
        (size_t)(nGlyphs * 2 * passes) * sizeof(FontSpriteVertex));
    if (!v) return;

    const int ditherPrev = guDitherWanted();
    guSetDither(0);
    textureBind(&f->tex);

    const float gw = CELL * scale;
    const float gh = CELL * scale;
    const float off = withShadow ? (floorf(scale) < 1.0f ? 1.0f : floorf(scale)) : 0.0f;
    const unsigned int fgCol = uiAlphaApply(color);
    const unsigned int shRaw = ((color & 0x00FCFCFCu) >> 2) | (color & 0xFF000000u);
    const unsigned int shCol = uiAlphaApply(shRaw);

    int nv = 0;
    for (int pass = 0; pass < passes; pass++) {
        const bool isSh = withShadow && (pass == 0);
        const float ox = isSh ? off : 0.0f;
        const float oy = isSh ? off : 0.0f;
        const unsigned int c = isSh ? shCol : fgCol;
        float cursorX = x + ox, cursorY = y + oy;
        for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
            unsigned char ch = *p;
            if (ch == '\n') {
                cursorX = x + ox;
                cursorY += f->lineHeight * scale;
                continue;
            }
            if (ch != ' ') {
                const float sx = (float)((ch & 15) * CELL);
                const float sy = (float)((ch >> 4) * CELL);
                const float dx = floorf(cursorX + 0.5f);
                const float dy = floorf(cursorY + 0.5f);
                v[nv].u = sx + 0.015625f;         v[nv].v = sy + 0.015625f;
                v[nv].color = c; v[nv].x = dx;      v[nv].y = dy;      v[nv].z = 0.0f; nv++;
                v[nv].u = sx + CELL - 0.015625f;  v[nv].v = sy + CELL - 0.015625f;
                v[nv].color = c; v[nv].x = dx + gw; v[nv].y = dy + gh; v[nv].z = 0.0f; nv++;
            }
            cursorX += f->charWidth[ch] * scale;
        }
    }

    if (nv > 0) {
        sceGuDrawArray(GU_SPRITES,
                       GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                       nv, 0, v);
    }
    guSetDither(ditherPrev);
}

void fontDrawText(const Font* f, float x, float y, const char* text, unsigned int color, float scale) {
    drawGlyphsBatched(f, x, y, text, color, scale, false);
}

void fontDrawTextShadow(const Font* f, float x, float y, const char* text, unsigned int color, float scale) {
    drawGlyphsBatched(f, x, y, text, color, scale, true);
}

void fontDrawTransformed(const Font* f, float x, float y, const char* text,
                         unsigned int color, float rotDeg, float scale,
                         bool centered) {
    float len = (float)fontTextWidth(f, text);
    const float a  = rotDeg * 3.14159265f / 180.0f;
    const float cs = cosf(a) * scale, sn = sinf(a) * scale;
    const float startX = centered ? -len * 0.5f : 0.0f;

    unsigned int shadow = ((color & 0x00FCFCFCu) >> 2) | (color & 0xFF000000u);
    textureBind(&f->tex);
    for (int pass = 0; pass < 2; pass++) {

        const float off = (pass == 0) ? 1.0f : 0.0f;
        const unsigned int col = (pass == 0) ? shadow : color;
        float cursorX = startX;
        for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
            unsigned char ch = *p;
            spriteDrawRot(&f->tex, x, y, cs, sn,
                          cursorX + off, off, (float)CELL, (float)CELL,
                          (float)((ch % COLS) * CELL), (float)((ch / COLS) * CELL),
                          (float)CELL, (float)CELL, col);
            cursorX += f->charWidth[ch];
        }
    }
}

int fontTextWidth(const Font* f, const char* text) {
    int maxLen = 0, len = 0;
    for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
        if (*p == '\n') {
            if (len > maxLen) maxLen = len;
            len = 0;
        } else {
            len += f->charWidth[*p];
        }
    }
    return len > maxLen ? len : maxLen;
}
