#include "world/entity/xp_orb.h"
#include "world/entity/player.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "platform/audio/sound.h"
#include "gpu/gu.h"

#include <pspgu.h>
#include <pspgum.h>
#include <cmath>
#include <cstdlib>

struct XpOrb {
    bool  active;
    float x, y, z;
    float xo, yo, zo;
    float xd, yd, zd;
    int   value;
    int   age;
};

static const int MAX_XP_ORBS = 48;
static XpOrb s_orbs[MAX_XP_ORBS];
static int   s_pickupCooldown = 0;

void xpOrbsReset() {
    for (int i = 0; i < MAX_XP_ORBS; i++) s_orbs[i].active = false;
    s_pickupCooldown = 0;
}

int xpOrbsActiveCount() {
    int n = 0;
    for (int i = 0; i < MAX_XP_ORBS; i++) if (s_orbs[i].active) n++;
    return n;
}

static void spawnSingleOrb(float x, float y, float z, int val) {
    int freeIdx = -1;
    int oldestIdx = 0;
    int oldestAge = -1;
    for (int i = 0; i < MAX_XP_ORBS; i++) {
        if (!s_orbs[i].active) {
            if (freeIdx < 0) freeIdx = i;
            continue;
        }
        float dx = s_orbs[i].x - x, dy = s_orbs[i].y - y, dz = s_orbs[i].z - z;
        if (dx * dx + dy * dy + dz * dz < 1.25f * 1.25f && s_orbs[i].value + val <= 20) {
            s_orbs[i].value += val;
            s_orbs[i].age = 0;
            return;
        }
        if (s_orbs[i].age > oldestAge) { oldestAge = s_orbs[i].age; oldestIdx = i; }
    }
    int slot = (freeIdx >= 0) ? freeIdx : oldestIdx;
    XpOrb& o = s_orbs[slot];
    o.active = true;
    o.x = o.xo = x;
    o.y = o.yo = y;
    o.z = o.zo = z;
    o.xd = (((float)(rand() % 100) * 0.01f) - 0.5f) * 0.24f;
    o.yd = 0.16f + ((float)(rand() % 100) * 0.01f) * 0.12f;
    o.zd = (((float)(rand() % 100) * 0.01f) - 0.5f) * 0.24f;
    o.value = val;
    o.age = 0;
}

void xpOrbsSpawn(float x, float y, float z, int xpValue) {
    while (xpValue > 0) {
        int chunk = (xpValue >= 7) ? 7 : (xpValue >= 3) ? 3 : xpValue;
        spawnSingleOrb(x, y, z, chunk);
        xpValue -= chunk;
    }
}

void xpOrbsTick(World* w, Player* player) {
    if (s_pickupCooldown > 0) s_pickupCooldown--;

    for (int i = 0; i < MAX_XP_ORBS; i++) {
        XpOrb& o = s_orbs[i];
        if (!o.active) continue;
        o.xo = o.x; o.yo = o.y; o.zo = o.z;
        o.age++;
        if (o.age > 20 * 180) { o.active = false; continue; }

        if (player && player->isAlive()) {
            float tx = player->x;
            float ty = player->y - player->heightOffset * 0.5f;
            float tz = player->z;
            float dx = tx - o.x;
            float dy = ty - o.y;
            float dz = tz - o.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < 1.25f * 1.25f && o.age >= 4) {
                player->addExperience(o.value);
                if (s_pickupCooldown <= 0) {
                    float pitch = 0.72f + ((float)(rand() % 56) * 0.01f);
                    soundPlay("random.orb", 0.35f, pitch, SND_CAT_PLAYER);
                    s_pickupCooldown = 2;
                }
                o.active = false;
                continue;
            }
            if (d2 < 7.5f * 7.5f && d2 > 0.001f) {
                float d = sqrtf(d2);
                float pull = 1.0f - d / 7.5f;
                float accel = pull * pull * 0.14f;
                o.xd += (dx / d) * accel;
                o.yd += (dy / d) * accel;
                o.zd += (dz / d) * accel;
            }
        }

        o.yd -= 0.03f;
        float nx = o.x + o.xd;
        float ny = o.y + o.yd;
        float nz = o.z + o.zd;

        if (w && worldReady(w, (int)floorf(nx), (int)floorf(nz))) {
            int bx = (int)floorf(nx), by = (int)floorf(ny - 0.12f), bz = (int)floorf(nz);
            if (by >= 0 && by < WORLD_H && isSolidPhys(worldBlock(w, bx, by, bz))) {
                ny = (float)(by + 1) + 0.12f;
                if (o.yd < -0.05f) o.yd = -o.yd * 0.35f;
                else o.yd = 0.0f;
                o.xd *= 0.80f;
                o.zd *= 0.80f;
            }
        }
        o.x = nx; o.y = ny; o.z = nz;
        o.xd *= 0.96f;
        o.yd *= 0.96f;
        o.zd *= 0.96f;
    }
}

void xpOrbsRender(float yawDeg, float pitchDeg, float alpha) {
    struct OrbVtx { unsigned int color; float x, y, z; };

    int count = 0;
    for (int i = 0; i < MAX_XP_ORBS; i++) if (s_orbs[i].active) count++;
    if (count == 0) return;

    OrbVtx* verts = (OrbVtx*)guFrameAlloc((size_t)(count * 12) * sizeof(OrbVtx));
    if (!verts) return;

    const float D2R = 3.14159265f / 180.0f;
    float yr = yawDeg * D2R, pr = pitchDeg * D2R;
    float cy = cosf(yr), sy = sinf(yr);
    float cp = cosf(pr), sp = sinf(pr);
    float rx = cy, ry = 0.0f, rz = sy;
    float ux = -sy * sp, uy = cp, uz = cy * sp;

    int nv = 0;
    for (int i = 0; i < MAX_XP_ORBS; i++) {
        const XpOrb& o = s_orbs[i];
        if (!o.active) continue;

        float ox = o.xo + (o.x - o.xo) * alpha;
        float oy = o.yo + (o.y - o.yo) * alpha + 0.12f + sinf(((float)o.age + alpha) * 0.22f) * 0.06f;
        float oz = o.zo + (o.z - o.zo) * alpha;

        float pulse = (sinf(((float)o.age + alpha) * 0.35f + (float)i) + 1.0f) * 0.5f;
        unsigned int rCol = (unsigned int)(95.0f + pulse * 145.0f);
        unsigned int gCol = 255u;
        unsigned int bCol = (unsigned int)(24.0f + (1.0f - pulse) * 32.0f);
        unsigned int cOuter = (0x98u << 24) | (bCol << 16) | (gCol << 8) | rCol;
        unsigned int cCore  = 0xF060FFE8u;

        float sz = (o.value >= 7) ? 0.20f : (o.value >= 3) ? 0.16f : 0.13f;
        float sizes[2] = { sz, sz * 0.52f };
        unsigned int cols[2] = { cOuter, cCore };

        for (int layer = 0; layer < 2; layer++) {
            float s = sizes[layer];
            unsigned int col = cols[layer];
            float dxr = rx * s, dyr = ry * s, dzr = rz * s;
            float dxu = ux * s, dyu = uy * s, dzu = uz * s;

            OrbVtx top = { col, ox + dxu, oy + dyu, oz + dzu };
            OrbVtx bot = { col, ox - dxu, oy - dyu, oz - dzu };
            OrbVtx lft = { col, ox - dxr, oy - dyr, oz - dzr };
            OrbVtx rgt = { col, ox + dxr, oy + dyr, oz + dzr };
            verts[nv++] = top; verts[nv++] = rgt; verts[nv++] = bot;
            verts[nv++] = bot; verts[nv++] = lft; verts[nv++] = top;
        }
    }

    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDepthMask(GU_TRUE);

    sceGumMatrixMode(GU_MODEL);
    sceGumPushMatrix();
    sceGumLoadIdentity();
    extern float g_relBaseX, g_relBaseY, g_relBaseZ;
    ScePspFVector3 tr = { -g_relBaseX, -g_relBaseY, -g_relBaseZ };
    sceGumTranslate(&tr);
    sceGumDrawArray(GU_TRIANGLES,
                    GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                    nv, 0, verts);
    sceGumPopMatrix();

    sceGuDepthMask(GU_FALSE);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuEnable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);
}
