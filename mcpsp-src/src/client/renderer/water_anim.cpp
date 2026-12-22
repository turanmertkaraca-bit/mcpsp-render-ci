#include "client/renderer/water_anim.h"
#include "platform/time.h"
#include "gpu/texture.h"
#include "platform/dcache.h"
#include <pspgu.h>
#include <stdlib.h>
#include <math.h>

extern Texture g_terrain;
extern bool g_haveTerrain;

static float waterCurrent[256];
static float waterNext[256];
static float waterHeat[256];
static float waterHeata[256];

static float lavaCurrent[256];
static float lavaNext[256];
static float lavaHeat[256];
static float lavaHeata[256];

static float sideCurrent[256];
static float sideNext[256];
static float sideHeat[256];
static float sideHeata[256];
static int   sideTickCount = 0;

static float fireBufA[2][16 * 20];
static float fireBufB[2][16 * 20];
static float* fireCurrent[2] = { fireBufA[0], fireBufA[1] };
static float* fireNext[2]    = { fireBufB[0], fireBufB[1] };

static float mthRandom() {
    return (float)rand() / (float)RAND_MAX;
}

static void stepFluidAndFire() {
    for (int x = 0; x < 16; x++) {
        for (int y = 0; y < 16; y++) {
            float pow = 0;
            for (int xx = x - 1; xx <= x + 1; xx++) {
                int xi = (xx) & 15;
                int yi = (y) & 15;
                pow += waterCurrent[xi + yi * 16];
            }
            waterNext[x + y * 16] = pow / 3.3f + waterHeat[x + y * 16] * 0.8f;
        }
    }

    for (int x = 0; x < 16; x++) {
        for (int y = 0; y < 16; y++) {
            waterHeat[x + y * 16] += waterHeata[x + y * 16] * 0.05f;
            if (waterHeat[x + y * 16] < 0) waterHeat[x + y * 16] = 0;
            waterHeata[x + y * 16] -= 0.1f;
            if (mthRandom() < 0.05f) {
                waterHeata[x + y * 16] = 0.5f;
            }
        }
    }

    for (int i = 0; i < 256; i++) {
        float tmp = waterNext[i];
        waterNext[i] = waterCurrent[i];
        waterCurrent[i] = tmp;
    }

    sideTickCount++;
    for (int x = 0; x < 16; x++) {
        for (int y = 0; y < 16; y++) {
            float pow = 0;
            for (int xx = y - 2; xx <= y; xx++) {
                pow += sideCurrent[(x & 15) + (xx & 15) * 16];
            }
            sideNext[x + y * 16] = pow / 3.2f + sideHeat[x + y * 16] * 0.8f;
        }
    }
    for (int x = 0; x < 16; x++) {
        for (int y = 0; y < 16; y++) {
            sideHeat[x + y * 16] += sideHeata[x + y * 16] * 0.05f;
            if (sideHeat[x + y * 16] < 0) sideHeat[x + y * 16] = 0;
            sideHeata[x + y * 16] -= 0.3f;
            if (mthRandom() < 0.2f) sideHeata[x + y * 16] = 0.5f;
        }
    }
    for (int i = 0; i < 256; i++) {
        float tmp = sideNext[i];
        sideNext[i] = sideCurrent[i];
        sideCurrent[i] = tmp;
    }

    for (int x = 0; x < 16; x++) {
        for (int y = 0; y < 16; y++) {
            float pow = 0;
            int xxo = (int)(sinf((float)(y) * (float)(M_PI) * 2.0f / 16.0f) * 1.2f);
            int yyo = (int)(sinf((float)(x) * (float)(M_PI) * 2.0f / 16.0f) * 1.2f);
            for (int xx = x - 1; xx <= x + 1; xx++) {
                for (int yy = y - 1; yy <= y + 1; yy++) {
                    int xi = (xx + xxo) & 15;
                    int yi = (yy + yyo) & 15;
                    pow += lavaCurrent[xi + yi * 16];
                }
            }
            lavaNext[x + y * 16] = pow / 10.0f + (lavaHeat[((x + 0) & 15) + ((y + 0) & 15) * 16] + lavaHeat[((x + 1) & 15) + ((y + 0) & 15) * 16] + lavaHeat[((x + 1) & 15) + ((y + 1) & 15) * 16] + lavaHeat[((x + 0) & 15) + ((y + 1) & 15) * 16]) / 4.0f * 0.8f;
            lavaHeat[x + y * 16] = lavaHeat[x + y * 16] + lavaHeata[x + y * 16] * 0.01f;
            if (lavaHeat[x + y * 16] < 0.0f) {
                lavaHeat[x + y * 16] = 0.0f;
            }
            lavaHeata[x + y * 16] = lavaHeata[x + y * 16] - 0.06f;
            if (mthRandom() < 0.005) {
                lavaHeata[x + y * 16] = 1.5f;
            }
        }
    }

    for (int i = 0; i < 256; i++) {
        float tmp = lavaNext[i];
        lavaNext[i] = lavaCurrent[i];
        lavaCurrent[i] = tmp;
    }

    for (int f = 0; f < 2; f++) {
        float* cur = fireCurrent[f];
        float* nxt = fireNext[f];
        for (int x = 0; x < 16; x++) {
            for (int y = 0; y < 20; y++) {
                int count = 18;
                float pow = cur[x + (y + 1) % 20 * 16] * (float)count;
                for (int xx = x - 1; xx <= x + 1; xx++) {
                    for (int yy = y; yy <= y + 1; yy++) {
                        if (xx >= 0 && yy >= 0 && xx < 16 && yy < 20) pow += cur[xx + yy * 16];
                        count++;
                    }
                }
                nxt[x + y * 16] = pow / ((float)count * 1.06f);
                if (y >= 19)
                    nxt[x + y * 16] = (float)(mthRandom() * mthRandom() * mthRandom() * 4.0 +
                                              mthRandom() * 0.1f + 0.2f);
            }
        }
        float* tmp = fireNext[f]; fireNext[f] = fireCurrent[f]; fireCurrent[f] = tmp;
    }
}

static inline int swizIdx32(int x, int y, int w) {
    return (((y >> 3) * (w >> 2) + (x >> 2)) << 5) + ((y & 7) << 2) + (x & 3);
}

static void downsampleTileRect(const unsigned int* src, int srcW,
                               unsigned int* dst, int dstW,
                               int dstX0, int dstY0, int rectW, int rectH,
                               bool swizzled) {
    for (int y = 0; y < rectH; y++) {
        int dy = dstY0 + y;
        int sy = dy * 2;
        for (int x = 0; x < rectW; x++) {
            int dx = dstX0 + x;
            int sx = dx * 2;
            unsigned int p00, p01, p10, p11;
            if (swizzled) {
                p00 = src[swizIdx32(sx,     sy,     srcW)];
                p01 = src[swizIdx32(sx + 1, sy,     srcW)];
                p10 = src[swizIdx32(sx,     sy + 1, srcW)];
                p11 = src[swizIdx32(sx + 1, sy + 1, srcW)];
            } else {
                p00 = src[sy * srcW + sx];
                p01 = src[sy * srcW + sx + 1];
                p10 = src[(sy + 1) * srcW + sx];
                p11 = src[(sy + 1) * srcW + sx + 1];
            }
            unsigned int r = (((p00 & 0xFFu) + (p01 & 0xFFu) + (p10 & 0xFFu) + (p11 & 0xFFu)) >> 2) & 0xFFu;
            unsigned int g = ((((p00 >> 8) & 0xFFu) + ((p01 >> 8) & 0xFFu) + ((p10 >> 8) & 0xFFu) + ((p11 >> 8) & 0xFFu)) >> 2) & 0xFFu;
            unsigned int b = ((((p00 >> 16) & 0xFFu) + ((p01 >> 16) & 0xFFu) + ((p10 >> 16) & 0xFFu) + ((p11 >> 16) & 0xFFu)) >> 2) & 0xFFu;
            unsigned int a = ((((p00 >> 24) & 0xFFu) + ((p01 >> 24) & 0xFFu) + ((p10 >> 24) & 0xFFu) + ((p11 >> 24) & 0xFFu)) >> 2) & 0xFFu;
            unsigned int out = (a << 24) | (b << 16) | (g << 8) | r;
            if (swizzled) dst[swizIdx32(dx, dy, dstW)] = out;
            else          dst[dy * dstW + dx] = out;
        }
    }
}

void animateWaterTexture() {
    static float timer = 0.0f;
    static bool  s_warmed = false;

    if (!g_haveTerrain || !g_terrain.data) return;

    float now = gameSeconds();
    if (s_warmed && (now - timer < 0.10f)) return;
    timer = now;

    if (!s_warmed) {
        for (int k = 0; k < 31; k++) stepFluidAndFire();
        s_warmed = true;
    }
    stepFluidAndFire();

    unsigned int* texPixels = (unsigned int*)g_terrain.data;
    const int texW = g_terrain.texW;
    const bool swiz = g_terrain.swizzled;

    auto putBase = [&](int px, int py, unsigned int col) {
        if (swiz) texPixels[swizIdx32(px, py, texW)] = col;
        else      texPixels[py * texW + px] = col;
    };

    for (int i = 0; i < 256; i++) {
        int x = i & 15;
        int y = i >> 4;

        float wpow = waterCurrent[i];
        if (wpow > 1) wpow = 1;
        if (wpow < 0) wpow = 0;
        float wpp = wpow * wpow;
        unsigned int waterCol = ((unsigned)(138 + wpp * 46) << 24) |
                                ((unsigned)(214 + wpp * 38) << 16) |
                                ((unsigned)(72  + wpp * 66) << 8)  |
                                 (unsigned)(36  + wpp * 34);

        float spow = sideCurrent[(i - sideTickCount * 16) & 255];
        if (spow > 1) spow = 1;
        if (spow < 0) spow = 0;
        float spp = spow * spow;
        unsigned int sideCol = ((unsigned)(138 + spp * 46) << 24) |
                               ((unsigned)(214 + spp * 38) << 16) |
                               ((unsigned)(72  + spp * 66) << 8)  |
                                (unsigned)(36  + spp * 34);

        float lpow = lavaCurrent[i] * 2.0f;
        if (lpow > 1) lpow = 1;
        if (lpow < 0) lpow = 0;
        float lpp = lpow * lpow;
        int lr = (int)(lpow * 100.0f + 155.0f);
        int lg = (int)(lpp * 255.0f);
        int lb = (int)(lpp * lpp * 128.0f);
        unsigned int lavaCol = (255u << 24) | (lb << 16) | (lg << 8) | lr;

        putBase(13 * 16 + x, 12 * 16 + y, waterCol);

        putBase(14 * 16 + x, 12 * 16 + y, sideCol);
        putBase(15 * 16 + x, 12 * 16 + y, sideCol);
        putBase(14 * 16 + x, 13 * 16 + y, sideCol);
        putBase(15 * 16 + x, 13 * 16 + y, sideCol);
        putBase(13 * 16 + x, 14 * 16 + y, lavaCol);

        putBase(14 * 16 + x, 14 * 16 + y, lavaCol);
        putBase(15 * 16 + x, 14 * 16 + y, lavaCol);
        putBase(14 * 16 + x, 15 * 16 + y, lavaCol);
        putBase(15 * 16 + x, 15 * 16 + y, lavaCol);
    }

    for (int f = 0; f < 2; f++) {
        float* cur = fireCurrent[f];
        for (int i = 0; i < 256; i++) {
            int x = i & 15, y = i >> 4;
            float fpow = cur[i] * 1.8f;
            if (fpow > 1.0f) fpow = 1.0f;
            if (fpow < 0.0f) fpow = 0.0f;
            int fr = (int)(fpow * 155.0f + 100.0f);
            int fg = (int)(fpow * fpow * 255.0f);
            int fb = (int)(fpow * fpow * fpow * fpow * fpow * fpow * fpow * fpow * fpow * fpow * 255.0f);
            int fa = (fpow < 0.5f) ? 0 : 255;
            unsigned int fireCol = ((unsigned)fa << 24) | ((unsigned)fb << 16) | ((unsigned)fg << 8) | (unsigned)fr;
            putBase(15 * 16 + x, (1 + f) * 16 + y, fireCol);
        }
    }

    // Both 16..47 and 192..255 are exact multiples of 8 rows, so band byte offsets
    // are identical in linear and swizzled 32-bit layouts.
    dcacheFlush(&texPixels[16 * texW], 32 * texW * sizeof(unsigned int));
    dcacheFlush(&texPixels[192 * texW], (256 - 192) * texW * sizeof(unsigned int));

    if (g_terrain.mipCount > 0) {
        const unsigned int* srcPixels = texPixels;
        int srcW = texW;
        for (int m = 0; m < g_terrain.mipCount; m++) {
            unsigned int* dstPixels = (unsigned int*)g_terrain.mip[m];
            int dstW = texW >> (m + 1);
            int dstH = g_terrain.texH >> (m + 1);
            int tileSz = 16 >> (m + 1);
            if (!dstPixels || dstW <= 0 || tileSz < 1) break;

            /* Fire tiles: col 15, rows 1..2 */
            downsampleTileRect(srcPixels, srcW, dstPixels, dstW,
                               15 * tileSz, 1 * tileSz, tileSz, 2 * tileSz, swiz);
            /* Water + Lava tiles: cols 13..15, rows 12..15 */
            downsampleTileRect(srcPixels, srcW, dstPixels, dstW,
                               13 * tileSz, 12 * tileSz, 3 * tileSz, 4 * tileSz, swiz);

            if (swiz) {
                dcacheFlush(dstPixels, (size_t)dstW * dstH * sizeof(unsigned int));
            } else {
                dcacheFlush(&dstPixels[(1 * tileSz) * dstW], (size_t)(2 * tileSz) * dstW * sizeof(unsigned int));
                dcacheFlush(&dstPixels[(12 * tileSz) * dstW], (size_t)(4 * tileSz) * dstW * sizeof(unsigned int));
            }

            srcPixels = dstPixels;
            srcW = dstW;
        }
    }

    sceGuTexFlush();
}
