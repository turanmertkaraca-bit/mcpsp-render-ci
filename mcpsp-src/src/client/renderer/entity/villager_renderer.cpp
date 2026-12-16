#include "client/renderer/entity/villager_renderer.h"
#include "platform/dcache.h"
#include "client/renderer/entity/mob_model.h"
#include "world/entity/mob.h"
#include <math.h>
#include <pspgu.h>

static const float DEG2RAD = 3.14159265f / 180.0f;
static const float PIF     = 3.14159265f;

enum {
    V_HEAD, V_NOSE, V_BODY, V_COAT,
    V_ARML, V_ARMR, V_ARMM,
    V_LEG0, V_LEG1,
    V_COUNT
};

static MobPart g_vparts[V_COUNT];
static bool    g_vbuilt = false;

static void buildVillagerModel() {
    if (g_vbuilt) return;
    mobBuildBox(g_vparts[V_HEAD].base, -4,-10,-4,  4, 0, 4,  0,  0, 8,10,8, false, 0.0f, 64.0f, 64.0f);
    g_vparts[V_HEAD].px = 0;  g_vparts[V_HEAD].py = 0;  g_vparts[V_HEAD].pz = 0;
    g_vparts[V_HEAD].head = true;

    mobBuildBox(g_vparts[V_NOSE].base, -1, -3,-6,  1, 1,-4, 24,  0, 2, 4,2, false, 0.0f, 64.0f, 64.0f);
    g_vparts[V_NOSE].px = 0;  g_vparts[V_NOSE].py = 0;  g_vparts[V_NOSE].pz = 0;
    g_vparts[V_NOSE].head = true;

    mobBuildBox(g_vparts[V_BODY].base, -4,  0,-3,  4,12, 3, 16, 20, 8,12,6, false, 0.0f, 64.0f, 64.0f);
    g_vparts[V_BODY].px = 0;  g_vparts[V_BODY].py = 0;  g_vparts[V_BODY].pz = 0;

    mobBuildBox(g_vparts[V_COAT].base, -4,  0,-3,  4,18, 3,  0, 38, 8,18,6, false, 0.5f, 64.0f, 64.0f);
    g_vparts[V_COAT].px = 0;  g_vparts[V_COAT].py = 0;  g_vparts[V_COAT].pz = 0;

    mobBuildBox(g_vparts[V_ARML].base, -8, -2,-2, -4, 6, 2, 44, 22, 4, 8,4, false, 0.0f, 64.0f, 64.0f);
    g_vparts[V_ARML].px = 0;  g_vparts[V_ARML].py = 2;  g_vparts[V_ARML].pz = 0;

    mobBuildBox(g_vparts[V_ARMR].base,  4, -2,-2,  8, 6, 2, 44, 22, 4, 8,4, true,  0.0f, 64.0f, 64.0f);
    g_vparts[V_ARMR].px = 0;  g_vparts[V_ARMR].py = 2;  g_vparts[V_ARMR].pz = 0;

    mobBuildBox(g_vparts[V_ARMM].base, -4,  2,-2,  4, 6, 2, 40, 38, 8, 4,4, false, 0.0f, 64.0f, 64.0f);
    g_vparts[V_ARMM].px = 0;  g_vparts[V_ARMM].py = 2;  g_vparts[V_ARMM].pz = 0;

    mobBuildBox(g_vparts[V_LEG0].base, -2,  0,-2,  2,12, 2,  0, 22, 4,12,4, false, 0.0f, 64.0f, 64.0f);
    g_vparts[V_LEG0].px = -2; g_vparts[V_LEG0].py = 12; g_vparts[V_LEG0].pz = 0;

    mobBuildBox(g_vparts[V_LEG1].base, -2,  0,-2,  2,12, 2,  0, 22, 4,12,4, true,  0.0f, 64.0f, 64.0f);
    g_vparts[V_LEG1].px =  2; g_vparts[V_LEG1].py = 12; g_vparts[V_LEG1].pz = 0;

    dcacheFlush(g_vparts, sizeof(g_vparts));
    g_vbuilt = true;
}

VillagerRenderer::VillagerRenderer() : haveTex(false) {
    shadowRadius = 0.5f;
    shadowStrength = 1.0f;
}

void VillagerRenderer::render(Entity* e, float x, float y, float z, float rot, float a) {
    if (!haveTex) {
        haveTex = textureLoad16("data/images/mob/villager.png", &tex, GU_PSM_5551);
        if (!haveTex) return;
    }
    buildVillagerModel();

    Mob* mob = (Mob*)e;
    MobAnim m = mobAnimSetup(mob, rot, a);
    float ibody = m.bodyRot, dHead = m.headYaw, ipitch = m.pitch;
    float ws = m.speed, wp = m.pos;
    float t = wp * 0.6662f;

    float headX = -ipitch * DEG2RAD;
    float headY = dHead * DEG2RAD;
    g_vparts[V_HEAD].xRot = headX; g_vparts[V_HEAD].yRot = headY; g_vparts[V_HEAD].zRot = 0;
    g_vparts[V_NOSE].xRot = headX; g_vparts[V_NOSE].yRot = headY; g_vparts[V_NOSE].zRot = 0;

    g_vparts[V_BODY].xRot = g_vparts[V_BODY].yRot = g_vparts[V_BODY].zRot = 0;
    g_vparts[V_COAT].xRot = g_vparts[V_COAT].yRot = g_vparts[V_COAT].zRot = 0;

    g_vparts[V_ARML].xRot = -0.75f; g_vparts[V_ARML].yRot = 0; g_vparts[V_ARML].zRot = 0;
    g_vparts[V_ARMR].xRot = -0.75f; g_vparts[V_ARMR].yRot = 0; g_vparts[V_ARMR].zRot = 0;
    g_vparts[V_ARMM].xRot = -0.75f; g_vparts[V_ARMM].yRot = 0; g_vparts[V_ARMM].zRot = 0;

    g_vparts[V_LEG0].xRot = cosf(t) * 1.4f * ws * 0.5f;
    g_vparts[V_LEG0].yRot = g_vparts[V_LEG0].zRot = 0;
    g_vparts[V_LEG1].xRot = cosf(t + PIF) * 1.4f * ws * 0.5f;
    g_vparts[V_LEG1].yRot = g_vparts[V_LEG1].zRot = 0;

    mobRenderParts(mob, g_vparts, V_COUNT, &tex, x, y, z, ibody, a,
                   0xFFFFFFFFu, 8.0f, 4.0f, 0.9375f, 0.0f, -1, -1.0f, 0);
}
