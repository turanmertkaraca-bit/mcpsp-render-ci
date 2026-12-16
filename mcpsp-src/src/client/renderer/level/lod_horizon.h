#ifndef MCPSP_CLIENT_RENDERER_LEVEL_LOD_HORIZON_H
#define MCPSP_CLIENT_RENDERER_LEVEL_LOD_HORIZON_H

struct World;

// Distant Horizons LOD mode:
// 0 = Off, 1 = 12 Chunks (192m), 2 = 16 Chunks (256m), 3 = 24 Chunks (384m)
extern int g_lodMode;

// Returns the active Distant Horizons far distance in blocks (0 if disabled
// or unsupported for the current world type, e.g. Sky Islands).
float lodHorizonDistance();

// Free all cached LOD tiles and noise sampler (call on world unload / switch).
void lodHorizonReset();
void lodHorizonTrim(int maxTiles);

// Stream-build up to 1-2 LOD tiles per frame and draw Distant Horizons terrain
// beyond realViewDist out to lodHorizonDistance().
// Caller must set up the far projection matrix, camera-relative view matrix,
// and horizon fog before calling, and clear GU_DEPTH_BUFFER_BIT afterward so
// full-detail chunks render cleanly on top with zero z-fighting or seams.
void lodHorizonDraw(const World* w, float camX, float camY, float camZ,
                    float fwdX, float fwdZ, float fovDeg,
                    float realViewDist, float lodFarDist);

#endif
