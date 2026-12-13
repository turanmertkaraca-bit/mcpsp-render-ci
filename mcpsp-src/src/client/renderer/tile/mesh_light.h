
#ifndef MCPSP_CLIENT_RENDERER_TILE_MESH_LIGHT_H
#define MCPSP_CLIENT_RENDERER_TILE_MESH_LIGHT_H

#include "world/level/chunk/chunk.h"
#include "world/level/world.h"

/* Java Block.getAmbientOcclusionLightValue(): 0.2 for a normal cube,
 * 1.0 for everything else. `lc` is the caller's 18^3 block cache when it has
 * one (mesh_block / meshSectionSink); mesh_partial passes 0 and pays a
 * worldBlock() probe instead. */
static inline float aoLightValue(const World* w, const unsigned char* lc, int idx,
                                 int x, int y, int z) {
    const unsigned char b = lc ? lc[idx] : worldBlock(w, x, y, z);
    return isOpaque(b) ? 0.2f : 1.0f;
}

static inline void faceCornerColors(const World* w, const unsigned char* lc,
                                    unsigned char* llc, int nbi, int nx, int ny, int nz,
                                    int f, unsigned char id, unsigned int tint,
                                    unsigned int shade, unsigned int cc[2][2]) {
    float sr[2][2], sg[2][2], sb[2][2];
    smoothFaceLightRGB(w, lc, llc, nbi, nx, ny, nz, f, sr, sg, sb);
    unsigned int shadeTint = mulColor(shade, tint);
    int emLvl = lightEmit(id);
    float emR = (emLvl > 0) ? g_lightmapR[emLvl] : 0.0f;
    float emG = (emLvl > 0) ? g_lightmapG[emLvl] : 0.0f;
    float emB = (emLvl > 0) ? g_lightmapB[emLvl] : 0.0f;

    /* Ambient occlusion. Java 1.7.10 RenderBlocks (refactored in 1.8 as
     * AmbientOcclusionFace) averages, per face vertex, the AO light value of
     * the two tangent neighbours, the diagonal between them and the cell in
     * front of the face; the average is then multiplied into the smooth
     * light. With 0.2 per normal cube and 1.0 otherwise it lands on exactly
     * 1.0 / 0.8 / 0.6 / 0.4. AO is part of smooth lighting, so the flat
     * g_smoothLighting=false path is untouched, and Java skips AO entirely
     * for emissive blocks. */
    if (g_smoothLighting && lightEmit(id) == 0) {
        static const int kStride[3] = { 18 * 18, 1, 18 };
        const int a  = f >> 1;
        const int a1 = (a + 1) % 3, a2 = (a + 2) % 3;
        const int s1 = kStride[a1], s2 = kStride[a2];
        const int c0[3] = { nx, ny, nz };
        const float self = aoLightValue(w, lc, nbi, nx, ny, nz);
        float o1[2], o2[2];
        int   ai[2], q1[2][3];
        for (int i = 0; i < 2; i++) {
            const int d1 = i ? 1 : -1;
            ai[i] = nbi + d1 * s1;
            q1[i][0] = c0[0]; q1[i][1] = c0[1]; q1[i][2] = c0[2]; q1[i][a1] += d1;
            o1[i] = aoLightValue(w, lc, ai[i], q1[i][0], q1[i][1], q1[i][2]);
        }
        for (int j = 0; j < 2; j++) {
            const int d2 = j ? 1 : -1;
            int q2[3] = { c0[0], c0[1], c0[2] }; q2[a2] += d2;
            o2[j] = aoLightValue(w, lc, nbi + d2 * s2, q2[0], q2[1], q2[2]);
        }
        for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) {
            const int d2 = j ? 1 : -1;
            int qd[3] = { q1[i][0], q1[i][1], q1[i][2] }; qd[a2] += d2;
            const float od = aoLightValue(w, lc, ai[i] + d2 * s2, qd[0], qd[1], qd[2]);
            const float ao = (o1[i] + o2[j] + od + self) * 0.25f;
            sr[i][j] *= ao; sg[i][j] *= ao; sb[i][j] *= ao;
        }
    }

    for (int i = 0; i < 2; i++)
    for (int j = 0; j < 2; j++) {
        float r = (sr[i][j] < emR) ? emR : sr[i][j];
        float g = (sg[i][j] < emG) ? emG : sg[i][j];
        float b = (sb[i][j] < emB) ? emB : sb[i][j];
        cc[i][j] = mulColor(shadeTint, brightColorRGB(r, g, b));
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
