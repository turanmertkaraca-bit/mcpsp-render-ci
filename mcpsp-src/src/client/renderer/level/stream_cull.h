#ifndef MCPSP_STREAM_CULL_H
#define MCPSP_STREAM_CULL_H

#include <math.h>

// Proximity + Depth Band Culling constants.
// Replaces the fragile 6-face BFS flood-fill so breaking blocks never
// unloads/reloads nearby chunks and underground caves around corners never
// stay hidden until a block is mined.
static const float CAVE_PROX_RADIUS_M = 48.0f;
static const float CAVE_PROX_RADIUS_D2 = CAVE_PROX_RADIUS_M * CAVE_PROX_RADIUS_M;
static const int   CAVE_DEEP_CULL_MARGIN = 14;
static const int   CAVE_UNDERGROUND_DEPTH = 4;
static const int   CAVE_UNDERGROUND_SKYLIGHT = 12;

// Determines whether a 16-block-tall chunk section should be considered visible
// for meshing and drawing.
//  - Always visible within CAVE_PROX_RADIUS_M (48m) horizontally.
//  - Always visible when the player is underground or inside/near a cave
//    (camY < camSurfaceY - 4 OR camSkyLight < 12).
//  - When outdoors on the surface beyond 48m, culls only deeply buried
//    sections whose top (secTopY) sits strictly below chunkMinSurfaceY - 14.
static inline bool sectionCaveProximityVisible(
    float horizDist2,
    int sectionIndex,
    int sectionSy,
    int chunkMinSurfaceY,
    float camY,
    int camSurfaceY,
    int camSkyLight)
{
    if (horizDist2 <= CAVE_PROX_RADIUS_D2) return true;
    if (camY < (float)(camSurfaceY - CAVE_UNDERGROUND_DEPTH) ||
        camSkyLight < CAVE_UNDERGROUND_SKYLIGHT) {
        return true;
    }
    int secTopY = (sectionIndex + 1) * sectionSy;
    return secTopY >= (chunkMinSurfaceY - CAVE_DEEP_CULL_MARGIN);
}

// Hybrid zero-glitch cave occlusion constants:
//  - 24m safety bubble (~5x block reach) ensures breaking/placing blocks near
//    the player can NEVER hide geometry behind them.
//  - Exact 256-column min surface across the chunk + 4 cardinal neighbors with
//    8-block margin + !secSkyLit lets Short (48m) view distance cull deeply
//    buried dark caves in the 24m..48m outer ring without culling ravines or
//    cave mouths.
//  - Provable 6-face neighbor-opaque seal culls completely buried underground
//    sections at any distance (both surface and underground) and unseals on the
//    very same frame any neighbor face is marked dirty or broken.
static const float CAVE_SAFE_RADIUS_M  = 24.0f;
static const float CAVE_SAFE_RADIUS_D2 = CAVE_SAFE_RADIUS_M * CAVE_SAFE_RADIUS_M;
static const int   CAVE_SMART_MARGIN   = 8;

// Returns true iff all 6 adjacent neighbor sections exist, are non-dirty, and
// each presents a 100% opaque boundary face facing this section.
// neighborOpaqueMasks[f] is the opaqueFaceMask of the neighbor in direction f
// (F_LEFT=0, F_RIGHT=1, F_DOWN=2, F_TOP=3, F_BACK=4, F_FORWARD=5);
// pass 0 for any unloaded/busy/dirty neighbor so it never falsely seals.
// For sectionIndex == 0 (bedrock floor), F_DOWN is inherently sealed.
static inline bool sectionAllSixNeighborsSealed(
    int sectionIndex,
    const unsigned char neighborOpaqueMasks[6])
{
    for (int f = 0; f < 6; f++) {
        if (f == 2 && sectionIndex == 0) continue; // bedrock bottom
        unsigned char oppBit = (unsigned char)(1u << (f ^ 1));
        if ((neighborOpaqueMasks[f] & oppBit) == 0) return false;
    }
    return true;
}

static inline bool sectionCaveSmartVisible(
    float horizDist2,
    int sectionIndex,
    int sectionSy,
    int nbrMinSurfaceY,
    float camY,
    int camSurfaceY,
    int camSkyLight,
    bool secSkyLit,
    bool sealed6,
    bool isCamSection)
{
    if (isCamSection) return true;
    if (sealed6) return false;
    if (horizDist2 <= CAVE_SAFE_RADIUS_D2) return true;
    if (camY < (float)(camSurfaceY - CAVE_UNDERGROUND_DEPTH) ||
        camSkyLight < CAVE_UNDERGROUND_SKYLIGHT) {
        return true;
    }
    if (secSkyLit) return true;
    int secTopY = (sectionIndex + 1) * sectionSy;
    return secTopY > (nbrMinSurfaceY - CAVE_SMART_MARGIN);
}

// Look-ahead directional priority scorer for chunk streaming & section meshing.
// Lower score = higher priority.
//  - Safety ring (d2 <= innerRingD2): isotropic distance so immediate chunks
//    around the player always load/mesh first.
//  - Outside safety ring: forward-cone candidates (in front of camera yaw)
//    receive a 2.5x priority boost (0.40x score), while rear candidates are
//    deprioritized up to 1.49x so travel streaming stays ahead of the player.
static inline float streamForwardScore(
    float dx, float dz,
    float fwdX, float fwdZ,
    float innerRingD2)
{
    float d2 = dx * dx + dz * dz;
    if (d2 <= innerRingD2) return d2;
    float fLen2 = fwdX * fwdX + fwdZ * fwdZ;
    if (fLen2 < 1e-4f) return d2;
    float invDist = 1.0f / sqrtf(d2);
    float invFwd  = 1.0f / sqrtf(fLen2);
    float cosA = (dx * fwdX + dz * fwdZ) * invDist * invFwd;
    float weight;
    if (cosA >= 0.25f) {
        weight = 0.40f;
    } else if (cosA > -0.25f) {
        // Smooth blend from 1.0 at cosA=-0.25 to 0.40 at cosA=+0.25
        float t = (cosA + 0.25f) * 2.0f;
        weight = 1.0f - 0.60f * t;
    } else {
        weight = 1.0f + 0.65f * (-cosA - 0.25f);
    }
    return d2 * weight;
}

// Compute smart eviction hysteresis radius (in chunks) safely below the
// resident slot pool half-width so chunks never hash-collide.
static inline int streamEvictRadius(int activeR, int slotSide) {
    int e = activeR + 3;
    int maxSafe = slotSide / 2 - 1;
    if (e > maxSafe) e = maxSafe;
    if (e < activeR + 1) e = activeR + 1;
    return e;
}

#endif
