
#ifndef MCPSP_CLIENT_RENDERER_TILE_MESH_LIGHT_H
#define MCPSP_CLIENT_RENDERER_TILE_MESH_LIGHT_H

#include "world/level/chunk/chunk.h"
#include "world/level/world.h"

static inline unsigned int colorLumaSum(unsigned int c) {
    return (c & 0xFFu) + ((c >> 8) & 0xFFu) + ((c >> 16) & 0xFFu);
}

static const int kFaceTriFlat[6] = { 0, 1, 2, 2, 3, 0 };

// Java 1.7.10 AO quad triangulation flip: pick the diagonal connecting the
// brighter pair of opposite corners so dark AO corners never crease across a
// bright face. Both orders preserve CCW winding.
static inline const int* faceQuadTri(unsigned int c0, unsigned int c1,
                                     unsigned int c2, unsigned int c3) {
    static const int kTriFlip[6] = { 1, 2, 3, 3, 0, 1 };
    return (colorLumaSum(c0) + colorLumaSum(c2) < colorLumaSum(c1) + colorLumaSum(c3))
         ? kTriFlip : kFaceTriFlat;
}

static inline void faceCornerColors(const World* w, const unsigned char* lc,
                                    unsigned char* llc, int nbi, int nx, int ny, int nz,
                                    int f, unsigned char id, unsigned int tint,
                                    unsigned int shade, unsigned int cc[2][2]) {
    const unsigned int shadeTint = mulColor(shade, tint);
    const int emLvl = lightEmit(id);

    if (!g_smoothLighting) {
        const unsigned char mpk = lightPackEmit(lightPackedSample(w, llc, nbi, nx, ny, nz), emLvl);
        const unsigned int col = mulColor(shadeTint, g_lightmapColor[mpk]);
        cc[0][0] = col; cc[0][1] = col; cc[1][0] = col; cc[1][1] = col;
        return;
    }

    // Combined single-pass integer smooth lighting + Java 1.7.10 ambient occlusion.
    // Avoids all per-corner float math and reads each neighbor block once for
    // both light translucency and AO occlusion.
    static const int kStride[3] = { 18 * 18, 1, 18 };
    // Exact 8.8 fixed-point multipliers for 0..4 opaque cells: 1.0, 0.8, 0.6, 0.4, 0.2
    static const unsigned int kAoMul[5] = { 256u, 205u, 154u, 102u, 51u };

    const int a  = f >> 1;
    const int a1 = (a + 1) % 3, a2 = (a + 2) % 3;
    const int s1 = kStride[a1], s2 = kStride[a2];
    const int p0[3] = { nx, ny, nz };

    const unsigned char mpk = lightPackedSample(w, llc, nbi, nx, ny, nz);
    const unsigned int mc = g_lightmapColor[mpk];
    const unsigned int mr = mc & 0xFFu, mg = (mc >> 8) & 0xFFu, mb = (mc >> 16) & 0xFFu;

    const unsigned char bSelf = lc ? lc[nbi] : worldBlock(w, nx, ny, nz);
    const int selfOcc = isOpaque(bSelf) ? 1 : 0;

    int ei[2];
    int ep1[2][3];
    unsigned int c1[2], c2[2];
    unsigned int r1[2], g1[2], b1[2];
    unsigned int r2[2], g2[2], b2[2];
    bool et1[2], et2[2];
    int  o1[2],  o2[2];

    for (int i = 0; i < 2; i++) {
        const int d1 = i ? 1 : -1;
        ei[i] = nbi + d1 * s1;
        ep1[i][0] = p0[0]; ep1[i][1] = p0[1]; ep1[i][2] = p0[2]; ep1[i][a1] += d1;
        const unsigned char blk = lc ? lc[ei[i]] : worldBlock(w, ep1[i][0], ep1[i][1], ep1[i][2]);
        et1[i] = !Tile::tiles[blk]->blocksLight;
        o1[i]  = isOpaque(blk) ? 1 : 0;
        const unsigned int col = g_lightmapColor[lightPackedSample(w, llc, ei[i], ep1[i][0], ep1[i][1], ep1[i][2])];
        c1[i] = col;
        r1[i] = col & 0xFFu; g1[i] = (col >> 8) & 0xFFu; b1[i] = (col >> 16) & 0xFFu;
    }
    for (int j = 0; j < 2; j++) {
        const int d2 = j ? 1 : -1;
        const int idx2 = nbi + d2 * s2;
        int q2[3] = { p0[0], p0[1], p0[2] }; q2[a2] += d2;
        const unsigned char blk = lc ? lc[idx2] : worldBlock(w, q2[0], q2[1], q2[2]);
        et2[j] = !Tile::tiles[blk]->blocksLight;
        o2[j]  = isOpaque(blk) ? 1 : 0;
        const unsigned int col = g_lightmapColor[lightPackedSample(w, llc, idx2, q2[0], q2[1], q2[2])];
        c2[j] = col;
        r2[j] = col & 0xFFu; g2[j] = (col >> 8) & 0xFFu; b2[j] = (col >> 16) & 0xFFu;
    }

    const unsigned int stR = shadeTint & 0xFFu;
    const unsigned int stG = (shadeTint >> 8) & 0xFFu;
    const unsigned int stB = (shadeTint >> 16) & 0xFFu;
    const unsigned int emc = (emLvl > 0) ? g_lightmapColor[emLvl] : 0u;
    const unsigned int emR = emc & 0xFFu, emG = (emc >> 8) & 0xFFu, emB = (emc >> 16) & 0xFFu;

    for (int i = 0; i < 2; i++) {
        const int i1 = ei[i];
        const int* p1 = ep1[i];
        for (int j = 0; j < 2; j++) {
            const int d2 = j ? 1 : -1;
            const int idxd = i1 + d2 * s2;
            unsigned int cd;
            int od;
            if (o1[i] && o2[j]) {
                // Closed corner: both tangent blocks are opaque, so diagonal is occluded
                // and cannot leak light across the corner (matches Java 1.7.10 RenderBlocks).
                od = 1;
                cd = (a == 2) ? c1[i] : c2[j];
            } else {
                int pd[3] = { p1[0], p1[1], p1[2] }; pd[a2] += d2;
                const unsigned char bd = lc ? lc[idxd] : worldBlock(w, pd[0], pd[1], pd[2]);
                od = isOpaque(bd) ? 1 : 0;
                if (et1[i] || et2[j])
                    cd = g_lightmapColor[lightPackedSample(w, llc, idxd, pd[0], pd[1], pd[2])];
                else
                    cd = (a == 2) ? c1[i] : c2[j];
            }

            unsigned int r = (mr + r1[i] + r2[j] + (cd & 0xFFu) + 2u) >> 2;
            unsigned int g = (mg + g1[i] + g2[j] + ((cd >> 8) & 0xFFu) + 2u) >> 2;
            unsigned int b = (mb + b1[i] + b2[j] + ((cd >> 16) & 0xFFu) + 2u) >> 2;

            if (emLvl == 0) {
                const unsigned int ao = kAoMul[selfOcc + o1[i] + o2[j] + od];
                r = (r * ao + 128u) >> 8;
                g = (g * ao + 128u) >> 8;
                b = (b * ao + 128u) >> 8;
            } else {
                if (r < emR) r = emR;
                if (g < emG) g = emG;
                if (b < emB) b = emB;
            }

            r = div255(r * stR);
            g = div255(g * stG);
            b = div255(b * stB);
            cc[i][j] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }
}

static inline unsigned int tileHash81(int x, int y, int z) {
    unsigned int v = (unsigned int)y
                   ^ (3129871u   * (unsigned int)x)
                   ^ (116129781u * (unsigned int)z);
    return 11u * v + 42317861u * v * v;
}

static const unsigned char kMcpeFaceBit[6] = { 4, 5, 0, 1, 2, 3 };

static inline int faceRotation(unsigned char mask, int f, int x, int y, int z) {
    if (!((mask >> kMcpeFaceBit[f]) & 1)) return 0;
    return (int)((tileHash81(x, y, z) >> 24) & 3u);
}

static inline int pillarFaceRotation(unsigned char id, unsigned char data, int f) {
    if (id != BLOCK_LOG && id != BLOCK_HAY_BLOCK) return 0;
    switch (data & LOG_AXIS_MASK) {
        case LOG_AXIS_X:
            return (f == F_DOWN || f == F_TOP || f == F_BACK || f == F_FORWARD) ? 1 : 0;
        case LOG_AXIS_Z:
            return (f == F_LEFT || f == F_RIGHT) ? 1 : 0;
        default:
            return 0;
    }
}

static inline void applyFaceRot(int r, int f, float* su, float* sv) {
    static const unsigned char kBranchAIsRot1[6] = { 1, 0, 0, 1, 0, 1 };
    static const unsigned char kMirrored[6]      = { 0, 1, 0, 0, 1, 0 };
    const float u = *su, v = *sv;
    if (r == 3) { *su = 1.0f - u; *sv = 1.0f - v; return; }
    const bool branchA = ((r == 1) == (kBranchAIsRot1[f] != 0));
    if (kMirrored[f]) {
        if (branchA) { *su = v;        *sv = u;        }
        else         { *su = 1.0f - v; *sv = 1.0f - u; }
    } else {
        if (branchA) { *su = v;        *sv = 1.0f - u; }
        else         { *su = 1.0f - v; *sv = u;        }
    }
}

static inline void crossJitter81(unsigned char id, int x, int y, int z, float* dx, float* dy, float* dz) {
    *dx = *dy = *dz = 0.0f;
    if (id != BLOCK_TALLGRASS && id != BLOCK_FLOWER && id != BLOCK_ROSE) return;
    const unsigned int h = tileHash81(x, y, z);
    *dx = ((float)((h >> 16) & 0xFu) / 15.0f - 0.5f) * 0.35f;
    *dy = ((float)((h >> 20) & 0xFu) / 15.0f - 1.0f) * 0.1f;
    *dz = ((float)((h >> 24) & 0xFu) / 15.0f - 0.5f) * 0.35f;
}

#endif
