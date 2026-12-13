
#include "world/level/chunk/chunk.h"
#include "world/level/tile/tiles.h"

#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <malloc.h>

unsigned int g_brightColor[16];
float g_brightRamp[16];
unsigned int g_lightmapColor[256];
float g_lightmapR[256];
float g_lightmapG[256];
float g_lightmapB[256];

float g_brightGamma = 0.5f;
extern int g_skyDarken;

void chunkInitBrightRamp(void) {
    /* Authentic Minecraft Java 1.7.10 EntityRenderer.updateLightmap():
     * 16x16 2D RGB lightmap indexed by (sky << 4) | block.
     * Cool blue moonlit night sky + warm amber-orange torch/fire block light
     * + Java soft lift (0.96*c + 0.03) + gamma curve. */
    float base[16];
    for (int i = 0; i <= 15; i++) {
        float v = 1.0f - i / 15.0f;
        float b = (1.0f - v) / (v * 3.0f + 1.0f);
        if (b < 0.0f) b = 0.0f;
        if (b > 1.0f) b = 1.0f;
        base[i] = b;

        float bg = brightGammaApply(b * 0.96f + 0.03f, g_brightGamma) * 0.96f + 0.03f;
        if (bg > 1.0f) bg = 1.0f;
        unsigned int c = (unsigned int)(bg * 255.0f + 0.5f);
        g_brightColor[i] = 0xFF000000u | (c << 16) | (c << 8) | c;
        g_brightRamp[i] = bg;
    }

    int sd = g_skyDarken;
    if (sd < 0) sd = 0;
    if (sd > 11) sd = 11;
    /* sun: 1.0 at noon -> 0.22 at full night */
    float sun = 1.0f - ((float)sd / 11.0f) * 0.78f;
    float skyScale = sun * 0.95f + 0.05f;
    float skyTintRG = sun * 0.65f + 0.35f;

    for (int sky = 0; sky < 16; sky++) {
        float sl = base[sky] * skyScale;
        float sR = sl * skyTintRG;
        float sG = sl * skyTintRG;
        float sB = sl;
        for (int blk = 0; blk < 16; blk++) {
            float bl = base[blk];
            /* Java warm torch curve */
            float bR = bl * 1.05f;
            float bG = bl * ((bl * 0.6f + 0.4f) * 0.6f + 0.4f);
            float bB = bl * (bl * bl * 0.6f + 0.4f);

            float r = sR + bR;
            float g = sG + bG;
            float b = sB + bB;
            if (r > 1.0f) r = 1.0f;
            if (g > 1.0f) g = 1.0f;
            if (b > 1.0f) b = 1.0f;

            r = r * 0.96f + 0.03f;
            g = g * 0.96f + 0.03f;
            b = b * 0.96f + 0.03f;

            r = brightGammaApply(r, g_brightGamma) * 0.96f + 0.03f;
            g = brightGammaApply(g, g_brightGamma) * 0.96f + 0.03f;
            b = brightGammaApply(b, g_brightGamma) * 0.96f + 0.03f;
            if (r > 1.0f) r = 1.0f;
            if (g > 1.0f) g = 1.0f;
            if (b > 1.0f) b = 1.0f;

            int idx = (sky << 4) | blk;
            g_lightmapR[idx] = r;
            g_lightmapG[idx] = g;
            g_lightmapB[idx] = b;
            unsigned int cr = (unsigned int)(r * 255.0f + 0.5f);
            unsigned int cg = (unsigned int)(g * 255.0f + 0.5f);
            unsigned int cb = (unsigned int)(b * 255.0f + 0.5f);
            g_lightmapColor[idx] = 0xFF000000u | (cb << 16) | (cg << 8) | cr;
        }
    }
}

const signed char kFaceNeighbor[6][3] = {
    {-1,0,0}, {1,0,0}, {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1},
};

const unsigned int kFaceShade[6] = {
    0xFF999999u,
    0xFF999999u,
    0xFF7F7F7Fu,
    0xFFFFFFFFu,
    0xFFCCCCCCu,
    0xFFCCCCCCu,
};

void tileForBlock(unsigned char id, unsigned char data, int f, int* col, int* row, unsigned int* tint) {
    Tile::tiles[id]->getTexture(data, f, col, row, tint);
}
