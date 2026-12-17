
#include "world/entity/local_player.h"
#include "world/level/level.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/tile/tile_shapes.h"
#include "world/difficulty.h"
#include "client/gamemode/gamemode.h"
#include "client/player/player_state.h"
#include "client/renderer/item_hand.h"
#include "client/renderer/particle.h"
#include "world/inventory/inventory.h"
#include "world/level/tile/redstone_ore.h"
#include "world/entity/sprint_math.h"
#include <cmath>
#include <cstdlib>
#include <pspctrl.h>

extern World g_world;

int   g_autoJump = 1;
int   g_autoSprint = 0;

int g_fineAim = 1;
float g_sensitivity = 1.0f;

float g_analogDeadzone = 0.20f;
int   g_southpaw = 0;
int   g_invertY = 0;

LocalPlayer::LocalPlayer(Level* level) : Player(level) {
    setSize(PLAYER_W, PLAYER_H);
    heightOffset = PLAYER_EYE;
    entityRendererId = ER_DEFAULT_RENDERER;
}

void LocalPlayer::aiStep(unsigned int btn, unsigned char lx, unsigned char ly,
                         unsigned char rx, unsigned char ry) {
    const float LOOK = 7.5f * g_sensitivity;

    const bool onMount = riding && !riding->removed;
    if (riding && riding->removed) riding = 0;

    sleepTick();
    if (sleeping) {
        xo = x; yo = y; zo = z;
        yRotO = yRot; xRotO = xRot;
        walkDistO = walkDist;
        oBob = bob; oTilt = tilt;
        xBobO = xBob; yBobO = yBob;
        yBodyRotO = yBodyRot; walkAnimSpeedO = walkAnimSpeed; walkAnimPosO = walkAnimPos;
        xd = yd = zd = 0.0f;
        return;
    }

    xo = x; yo = y; zo = z;
    yRotO = yRot; xRotO = xRot;

    if (attackTime > 0)       attackTime--;
    if (hurtTime > 0)         hurtTime--;
    if (invulnerableTime > 0) invulnerableTime--;

    // Respawn transition. playerRespawn() lives in client/player/player.cpp and
    // this file may not touch it, so the reset is detected here instead: it is
    // the first tick that sees health come back from <= 0. 1.7.10 builds a
    // brand-new EntityPlayer on respawn and therefore gets a fresh FoodStats for
    // free; this port keeps the same LocalPlayer, so without this a player who
    // starved to death would respawn at foodLevel 0 and immediately walk back to
    // the Normal 1 HP starvation floor with nothing left in the inventory.
    if (health > 0 && wasDead) resetFoodStats();
    wasDead = health <= 0;

    if (health <= 0 && deathTime < 20) {
        deathTime++;
        if (deathTime == 20)
            particlesMobDeath(x, y - heightOffset, z, bbWidth, bbHeight);
    }

    {
        int efx = (int)floorf(x), efz = (int)floorf(z);
        int efy = (int)floorf(y - PLAYER_EYE);
        unsigned char feet = worldBlock(&g_world, efx, efy, efz);
        if (isWaterId(feet) || isLavaId(feet)) fallDistance = 0.0f;
        if (isLavaId(feet)) lavaHurt();

        if (onFire > 0) { if (onFire % 20 == 0) hurt(0, 1); onFire--; }

        if (onFire > 1 && g_gameMode && g_gameMode->isCreative()) onFire = 1;

        if (isAlive() && isInWall()) hurt(0, 1);

        if (isAlive() && y < -64.0f) outOfWorld();

    }

    // Hunger. 1.7.10 runs FoodStats.onUpdate() from EntityPlayer.onLivingUpdate()
    // every player tick; it owns natural regeneration, starvation, and the
    // exhaustion -> saturation -> foodLevel drain.  The unconditional
    // `heal(1)` every 12 s that used to live here has been deleted: it healed
    // regardless of food, which is precisely what made hunger pointless.
    if (isAlive()) {
        foodStats.onUpdate(this);

        // 1.7.10 EntityPlayer.onLivingUpdate(), Peaceful block:
        //   if (foodStats.needFood() && ticksExisted % 10 == 0)
        //       foodStats.setFoodLevel(foodStats.getFoodLevel() + 1);
        // The heuristic 1-in-20 heal that used to sit here is gone as well --
        // the Peaceful heal is already covered by FoodStats::onUpdate(), which
        // regenerates at foodLevel >= 18 and Peaceful refills to 18+ here.
        //
        // `tickCount` is Entity::baseTick()'s counter, and this port never
        // inserts the player into Level::entities, so nothing ever calls the
        // entity tick on it -- the value sat at 0 and this branch fired every
        // single tick, refilling a Peaceful player from 0 to 20 in 20 ticks
        // instead of 200. Advancing the counter here is the local equivalent of
        // EntityLivingBase.onUpdate(), which is what increments it in 1.7.10.
        tickCount++;
        if (level->getDifficulty() == Difficulty::PEACEFUL &&
            foodStats.needFood() && (tickCount % 10) == 0)
            foodStats.setFoodLevel(foodStats.getFoodLevel() + 1);
    }

    const float dz = g_analogDeadzone;
    float aH = ((int)lx - 128) / 127.0f, aV = (128 - (int)ly) / 127.0f;
    if (aH > -dz && aH < dz) aH = 0.0f;
    if (aV > -dz && aV < dz) aV = 0.0f;

    static const float LOOK_TAP_FRAC   = 0.30f;
    static const int   LOOK_RAMP_TICKS = 6;
    const unsigned int yawBtn   = btn & (PSP_CTRL_SQUARE | PSP_CTRL_CIRCLE);
    const unsigned int pitchBtn = btn & (PSP_CTRL_TRIANGLE | PSP_CTRL_CROSS);
    static unsigned int s_lastLookBtn[2] = {0, 0};
    static int          s_lookHeld[2]    = {0, 0};
    float lookRamp[2];
    const unsigned int axisBtn[2] = { yawBtn, pitchBtn };
    for (int a = 0; a < 2; a++) {
        if (axisBtn[a] != s_lastLookBtn[a]) { s_lastLookBtn[a] = axisBtn[a]; s_lookHeld[a] = 0; }
        else if (axisBtn[a] && s_lookHeld[a] < LOOK_RAMP_TICKS) s_lookHeld[a]++;
        lookRamp[a] = (axisBtn[a] && g_fineAim)
            ? LOOK_TAP_FRAC + (1.0f - LOOK_TAP_FRAC) * (float)s_lookHeld[a] / LOOK_RAMP_TICKS
            : 1.0f;
    }

    float bBtnH = 0.0f, bBtnV = 0.0f;
    if (btn & PSP_CTRL_CIRCLE)   bBtnH += 1.0f;
    if (btn & PSP_CTRL_SQUARE)   bBtnH -= 1.0f;
    if (btn & PSP_CTRL_TRIANGLE) bBtnV += 1.0f;
    if (btn & PSP_CTRL_CROSS)    bBtnV -= 1.0f;

    float bStkH = 0.0f, bStkV = 0.0f;
    if (rx || ry) {
        bStkH = ((int)rx - 128) / 127.0f;
        bStkV = (128 - (int)ry) / 127.0f;
        if (bStkH > -dz && bStkH < dz) bStkH = 0.0f;
        if (bStkV > -dz && bStkV < dz) bStkV = 0.0f;
    }

    float lookH, lookV, moveH, moveV;
    if (g_southpaw) {
        lookH = aH;
        lookV = aV;
        moveH = bBtnH + bStkH;
        moveV = bBtnV + bStkV;
    } else {
        lookH = bBtnH * lookRamp[0] + bStkH;
        lookV = bBtnV * lookRamp[1] + bStkV;
        moveH = aH;
        moveV = aV;
    }
    if (moveH >  1.0f) moveH =  1.0f; else if (moveH < -1.0f) moveH = -1.0f;
    if (moveV >  1.0f) moveV =  1.0f; else if (moveV < -1.0f) moveV = -1.0f;

    yRot += LOOK * lookH;
    xRot += (g_invertY ? -LOOK : LOOK) * lookV;
    if (xRot >  89.0f) xRot =  89.0f;
    if (xRot < -89.0f) xRot = -89.0f;

    float xs = -moveH;
    float yf =  moveV;

    bool jumping = (btn & PSP_CTRL_START) != 0 || autoJumpTime > 0;

    const bool inWater = isInWater();
    if (inWater && yf > 0.0f) jumping = true;

    const bool inLiquid = inWater || isInLava();

    flySlowdown = 1.0f;
    makeStepSound = !flying;
    if (flying) {

        float ax = xs < 0.0f ? -xs : xs, af = yf < 0.0f ? -yf : yf;
        if (ax > af) af = ax;
        if (af < 0.01f) flySlowdown = 0.75f;

        if (btn & PSP_CTRL_START) yd += 0.15f;
        if (btn & PSP_CTRL_DOWN)  yd -= 0.15f;
    }

    static bool s_jumpEatenByDismount = false;
    if (!(btn & PSP_CTRL_START)) s_jumpEatenByDismount = false;

    bool downNow = (btn & PSP_CTRL_DOWN) != 0;

    if (flying) sneaking = false;
    else if (downNow && !prevSneakBtn) sneaking = !sneaking;
    prevSneakBtn = downNow;

    if (riding && sneaking) { ride(0); sneaking = false; }

    static SprintInputState s_sprintInput;
    const bool creativeMode = (g_gameMode && g_gameMode->isCreative());
    sprinting = sprintUpdateTick(
        s_sprintInput, sprinting, moveV,
        sneaking, isUsingItem(), onMount, inLiquid,
        horizontalCollision, foodStats.getFoodLevel(),
        creativeMode, g_autoSprint != 0);

    if (jumping && onMount) {
        ride(0);
        s_jumpEatenByDismount = true;
    } else if (jumping) {
        if (inLiquid)                            yd += 0.04f;
        else if (onGround && !s_jumpEatenByDismount) {
            yd = 0.42f;
            if (sprinting) {
                float rad = yRot * (3.14159265f / 180.0f);
                xd -= sinf(rad) * 0.2f;
                zd += cosf(rad) * 0.2f;
                addExhaustion(EXHAUSTION_SPRINTJUMP);
            } else {
                // 1.7.10 EntityPlayer.jump(): 0.2 per jump, 0.8 when sprint-jumping.
                addExhaustion(EXHAUSTION_JUMP);
            }
        }
    }

    xs *= 0.98f; yf *= 0.98f;

    if (sneaking) { xs *= 0.3f; yf *= 0.3f; sprinting = false; }

    if (isUsingItem()) { xs *= 0.35f; yf *= 0.35f; sprinting = false; }

    walkDistO = walkDist;

    xxa = xs; yya = yf;

    const float cw = 0.6f * 0.35f;
    float py = bb.y0 + 0.5f;
    checkInTile(x - cw, py, z + cw);
    checkInTile(x - cw, py, z - cw);
    checkInTile(x + cw, py, z - cw);
    checkInTile(x + cw, py, z + cw);
    float wx0 = x, wz0 = z;
    if (onMount) {

        xd = yd = zd = 0.0f;
        onGround = true;
        fallDistance = 0.0f;
    } else {
        travel(xs, yf);
    }

    float wdx = x - wx0, wdz = z - wz0;
    float distSq = wdx * wdx + wdz * wdz;

    // 1.7.10 EntityPlayer.addMovementStat(): exhaustion is charged per block of
    // ground distance actually covered this tick, using the same 0.01/block
    // (walk) and 0.015/block (swim) rates. The port has no sprint input, so
    // EXHAUSTION_SPRINT is only reachable through the fight/jump constants --
    // noted in the report rather than silently pretending sprint exists.
    if (!onMount && distSq > 0.0f) {
        float dist = sqrtf(distSq);
        float rate = isInWater() ? EXHAUSTION_SWIM
                   : (sprinting ? EXHAUSTION_SPRINT : EXHAUSTION_WALK);
        addExhaustion(rate * dist);
    }

    {
        static std::vector<Entity*> nearby;
        level->getEntities(this, bb.grow(0.2f, 0.0f, 0.2f), nearby);
        for (unsigned int i = 0; i < nearby.size(); i++)
            if (nearby[i] && nearby[i]->isPushable()) nearby[i]->push(this);
    }

    yBodyRotO = yBodyRot; walkAnimSpeedO = walkAnimSpeed;

    float limbTgt = sqrtf(distSq) * 4.0f;
    if (limbTgt > 1.0f) limbTgt = 1.0f;
    walkAnimSpeed += (limbTgt - walkAnimSpeed) * 0.4f;
    walkAnimPosO = walkAnimPos;
    walkAnimPos += walkAnimSpeed;

    const float RADDEG = 180.0f / 3.14159265f;
    float bxd = x - xo, bzd = z - zo;
    float sideDist = sqrtf(bxd * bxd + bzd * bzd);
    float yBodyRotT = yBodyRot;
    if (sideDist > 0.05f) yBodyRotT = atan2f(-bxd, bzd) * RADDEG;
    extern float g_attackAnim;
    if (g_attackAnim > 0.0f) yBodyRotT = yRot;
    float yBodyRotD = yBodyRotT - yBodyRot;
    while (yBodyRotD < -180.0f) yBodyRotD += 360.0f;
    while (yBodyRotD >= 180.0f) yBodyRotD -= 360.0f;
    yBodyRot += yBodyRotD * 0.3f;
    float headDiff = yRot - yBodyRot;
    while (headDiff < -180.0f) headDiff += 360.0f;
    while (headDiff >= 180.0f) headDiff -= 360.0f;
    if (headDiff < -75.0f) headDiff = -75.0f;
    if (headDiff >= 75.0f) headDiff = 75.0f;
    yBodyRot = yRot - headDiff;
    if (headDiff * headDiff > 50.0f * 50.0f) yBodyRot += headDiff * 0.2f;

    oBob = bob; oTilt = tilt;
    float tBob = xd * xd + zd * zd;
    float maxBob = sprinting ? 0.125f : 0.1f;
    if (tBob > 0.00001f) { tBob = sqrtf(tBob); if (tBob > maxBob) tBob = maxBob; }
    else                 { tBob = 0.0f; }
    if (!onGround) tBob = 0.0f;
    float tTilt = atanf(-yd * 0.2f) * 15.0f;
    if (onGround) tTilt = 0.0f;
    bob  += (tBob  - bob)  * 0.4f;
    tilt += (tTilt - tilt) * 0.8f;

    xCloakO = xCloak; yCloakO = yCloak; zCloakO = zCloak;
    {
        float xca = x - xCloak, yca = y - yCloak, zca = z - zCloak;
        const float m = 10.0f;
        if (xca > m || xca < -m) xCloakO = xCloak = x;
        if (zca > m || zca < -m) zCloakO = zCloak = z;
        if (yca > m || yca < -m) yCloakO = yCloak = y;
        xCloak += xca * 0.25f;
        zCloak += zca * 0.25f;
        yCloak += yca * 0.25f;
    }

    xBobO = xBob; yBobO = yBob;
    xBob += (xRot - xBob) * 0.5f;
    yBob += (yRot - yBob) * 0.5f;

    itemHandTick();

    if (onGround) {
        int fx = (int)floorf(x);
        int fy = (int)floorf(y - PLAYER_EYE - 0.2f);
        int fz = (int)floorf(z);

        unsigned char under = worldBlock(&g_world, fx, fy, fz);
        if (under == BLOCK_ORE_REDSTONE || under == BLOCK_ORE_REDSTONE_LIT)
            redstoneOreInteract(&g_world, fx, fy, fz);
        if (sprinting && under != BLOCK_AIR && !isLiquidId(under) && (tickCount % 2) == 0)
            particlesSprintDust(&g_world, x, y - PLAYER_EYE, z, under, worldData(&g_world, fx, fy, fz));
    }

    // Mining exhaustion. 1.7.10 Java charges nothing for breaking blocks (this
    // is an MCPE/LCE behaviour), so the cost is charged here, in the tick, from
    // the break-progress delta: a fully mined block therefore costs exactly
    // Player::EXHAUSTION_MINE and a half-dug one costs half of it. Charging by
    // progress rather than on the break event also means a block the player
    // gives up on still costs the effort already spent.
    {
        static bool  s_wasMining = false;
        static float s_mineCharged = 0.0f;
        static int   s_mineX = 0, s_mineY = 0, s_mineZ = 0;

        if (g_mining.active) {
            if (!s_wasMining ||
                g_mining.x != s_mineX || g_mining.y != s_mineY || g_mining.z != s_mineZ) {
                s_mineCharged = 0.0f;           // new block: progress restarts
                s_mineX = g_mining.x; s_mineY = g_mining.y; s_mineZ = g_mining.z;
            }
            if (g_mining.progress > s_mineCharged) {
                addExhaustion(EXHAUSTION_MINE * (g_mining.progress - s_mineCharged));
                s_mineCharged = g_mining.progress;
            }
            s_wasMining = true;
        } else {
            s_wasMining = false;
            s_mineCharged = 0.0f;
        }
    }

    if (isWaterId(worldBlock(&g_world, (int)floorf(x), (int)floorf(y), (int)floorf(z)))) {
        if ((tickCount % 7) == 0) {
            float bx = x + ((float)(rand() % 100) * 0.01f - 0.5f) * 0.9f;
            float bz = z + ((float)(rand() % 100) * 0.01f - 0.5f) * 0.9f;
            particlesBubble(bx, y - 0.35f, bz, xd * 0.2f, 0.08f, zd * 0.2f);
        }
        if (--airSupply == -20) {
            airSupply = 0;
            for (int i = 0; i < 8; i++) {
                float ox = (float)rand() / RAND_MAX - (float)rand() / RAND_MAX;
                float oy = (float)rand() / RAND_MAX - (float)rand() / RAND_MAX;
                float oz = (float)rand() / RAND_MAX - (float)rand() / RAND_MAX;
                particlesBubble(x + ox, y + oy, z + oz, xd, yd, zd);
            }
            hurt(0, 2);
        }
    } else {
        airSupply = 300;
    }

    static bool s_wasInWater = false;
    bool splashWet = false;
    {
        int bx0 = (int)floorf(bb.x0), bx1 = (int)floorf(bb.x1);
        int bz0 = (int)floorf(bb.z0), bz1 = (int)floorf(bb.z1);
        int by0 = (int)floorf(bb.y0 + 0.4f), by1 = (int)floorf(bb.y1 - 0.4f);
        for (int bx = bx0; bx <= bx1 && !splashWet; ++bx)
            for (int by = by0; by <= by1 && !splashWet; ++by)
                for (int bz = bz0; bz <= bz1 && !splashWet; ++bz)
                    if (isWaterId(worldBlock(&g_world, bx, by, bz))) splashWet = true;
    }
    if (splashWet && !s_wasInWater) doWaterSplashEffect();
    s_wasInWater = splashWet;

    if (isUsingItem()) {
        ItemInstance* sel = inventory->getSelected();
        if (sel && item.matches(sel)) {
            --useItemDuration;

            if (useItemDuration <= 25 && (useItemDuration & 3) == 0)
                spawnEatParticles(sel, 5);
            if (useItemDuration == 0) completeUsingItem();
        } else {
            stopUsingItem();
        }
    }
}

void LocalPlayer::move(float xa, float ya, float za) {

    if (autoJumpTime > 0) autoJumpTime--;

    const float prevX = x, prevZ = z;
    Entity::move(xa, ya, za);

    extern int g_autoJump;

    if (autoJumpTime > 0 || !g_autoJump || sneaking || flying || !onGround) return;

    if ((int)floorf(prevX * 2.0f) == (int)floorf(x * 2.0f) &&
        (int)floorf(prevZ * 2.0f) == (int)floorf(z * 2.0f)) return;

    const float dist = sqrtf(xa * xa + za * za);
    if (dist < 0.0001f) return;
    const float px = x + xa / dist, pz = z + za / dist;
    const int ax = (int)floorf(px);
    const int az = (int)floorf(pz);

    const int stepY = (int)floorf(y - 1.0f);
    const unsigned char step = worldBlock(&g_world, ax, stepY, az);
    const unsigned char stepData = worldData(&g_world, ax, stepY, az);

    if (!isSolidPhys(step)) return;
    if (isSolidPhys(worldBlock(&g_world, ax, (int)floorf(y), az)) ||
        isSolidPhys(worldBlock(&g_world, ax, (int)floorf(y + 1.0f), az))) return;
    if (!autoJumpable(step, stepData)) return;

    const float halfW = bbWidth * 0.5f;
    BlockAABB cb[3];
    const int nBox = Tile::tiles[step]->getAABB(&g_world, ax, stepY, az, cb);
    bool inTheWay = false;
    for (int i = 0; i < nBox && !inTheWay; i++)
        inTheWay = px >= cb[i].x0 - halfW && px <= cb[i].x1 + halfW &&
                   pz >= cb[i].z0 - halfW && pz <= cb[i].z1 + halfW;
    if (!inTheWay) return;

    autoJumpTime = 1;
}

void LocalPlayer::doWaterSplashEffect() {
    Entity::doWaterSplashEffect();

    float surf = floorf(bb.y0) + 1.0f;
    int n = 1 + (int)(bbWidth * 20.0f);
    for (int i = 0; i < n; i++) {
        float xo = (sharedRandom.nextFloat() * 2.0f - 1.0f) * bbWidth;
        float zo = (sharedRandom.nextFloat() * 2.0f - 1.0f) * bbWidth;
        particlesSplash(x + xo, surf, z + zo, xd, 0.0f, zd);
    }
}

#include "world/entity/item_entity.h"
#include "util/mth.h"

void LocalPlayer::die(Entity* source) {

    stopSleepInBed(true, false);

    stopUsingItem();

    auto dropOnDeath = [this](const ItemInstance& it) { drop(new ItemInstance(it), true); };
    if (!inventory->isCreative()) {

        for (int i = inventory->firstGridSlot(); i < inventory->getContainerSize(); ++i) {
            ItemInstance* it = inventory->getItem(i);
            if (it && !it->isNull()) dropOnDeath(*it);
            inventory->clearSlot(i);
        }
        for (int i = 0; i < Inventory::HOTBAR; ++i)
            inventory->linkSlot(i, Inventory::HOTBAR_FIRST + i + inventory->firstGridSlot());

        for (int i = 0; i < NUM_ARMOR; ++i) {
            ItemInstance* it = getArmor(i);
            if (!it) continue;
            dropOnDeath(*it);
            setArmor(i, nullptr);
        }
    }

    yd = 0.1f;
    if (source) {
        xd = -cosf((hurtDir + yRot) * Mth::PI / 180.0f) * 0.1f;
        zd = -sinf((hurtDir + yRot) * Mth::PI / 180.0f) * 0.1f;
    } else {
        xd = zd = 0.0f;
    }
    Mob::die(source);
}

void LocalPlayer::checkInTile(float px, float py, float pz) {
    int xt = Mth::floor(px), yt = Mth::floor(py), zt = Mth::floor(pz);

    if (!level->hasChunksAt(xt - 1, yt, zt - 1, xt + 1, yt + 1, zt + 1)) return;
    float xf = px - xt, zf = pz - zt;
    if (!level->isSolidBlockingTile(xt, yt, zt) && !level->isSolidBlockingTile(xt, yt + 1, zt)) return;
    bool west  = !level->isSolidBlockingTile(xt - 1, yt, zt) && !level->isSolidBlockingTile(xt - 1, yt + 1, zt);
    bool east  = !level->isSolidBlockingTile(xt + 1, yt, zt) && !level->isSolidBlockingTile(xt + 1, yt + 1, zt);
    bool north = !level->isSolidBlockingTile(xt, yt, zt - 1) && !level->isSolidBlockingTile(xt, yt + 1, zt - 1);
    bool south = !level->isSolidBlockingTile(xt, yt, zt + 1) && !level->isSolidBlockingTile(xt, yt + 1, zt + 1);
    int dir = -1;
    float closest = 9999.0f;
    if (west  && xf < closest)        { closest = xf;        dir = 0; }
    if (east  && 1 - xf < closest)    { closest = 1 - xf;    dir = 1; }
    if (north && zf < closest)        { closest = zf;        dir = 4; }
    if (south && 1 - zf < closest)    { closest = 1 - zf;    dir = 5; }
    const float speed = 0.1f;
    if (dir == 0) xd = -speed;
    if (dir == 1) xd = +speed;
    if (dir == 4) zd = -speed;
    if (dir == 5) zd = +speed;
}
