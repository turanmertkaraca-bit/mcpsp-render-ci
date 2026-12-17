#include "world/entity/player.h"
#include "world/inventory/inventory.h"
#include "world/entity/entity_types.h"
#include "world/entity/item_entity.h"
#include "world/level/level.h"
#include "world/difficulty.h"
#include "client/gamemode/gamemode.h"
#include "client/renderer/particle.h"
#include "client/gui/hud.h"
#include "world/item/item.h"
#include "world/item/enchant.h"
#include "nbt/compound_tag.h"
#include "util/mth.h"
#include <cmath>
#include <stdlib.h>

Player::Player(Level* level)
    : Mob(level), inventory(new Inventory(true)),
      bob(0), oBob(0), tilt(0), oTilt(0),
      xCloak(0), yCloak(0), zCloak(0), xCloakO(0), yCloakO(0), zCloakO(0),
      xBob(0), yBob(0), xBobO(0), yBobO(0),
      useItemDuration(0), sprinting(false), piercingArmor(false), wasDead(false),
      score(0), xpLevel(0), xpProgress(0.0f), xpTotal(0), sleeping(false), sleepCounter(0), bedX(0), bedY(0), bedZ(0),
      respawnX(0), respawnY(-1), respawnZ(0) {}

Player::~Player() { delete inventory; }

// ---------------------------------------------------------------------------
// FoodStats -- Java Edition 1.7.10 net.minecraft.util.FoodStats.
//
// Every formula below is transcribed from the 1.7.10 class of the same name so
// the behaviour is provable rather than approximated. The offline mirror in
// tools/foodstats_model.py uses the identical expressions.
// ---------------------------------------------------------------------------

// Out-of-class definitions for the float statics (C++98 has no in-class
// initialiser for non-integral static members).
const float FoodStats::MAX_EXHAUSTION   = 4.0f;   // 1.7.10: exhaustion caps at 4.0
const float FoodStats::REGEN_EXHAUSTION = 3.0f;   // 1.7.10: charged per 1 HP healed

// 1.7.10 EntityPlayer exhaustion constants. See player.h for the provenance of
// each value; the ones tagged [1.7.10] are literal in the 1.7.10 source.
const float Player::EXHAUSTION_WALK       = 0.01f;
const float Player::EXHAUSTION_SPRINT     = 0.10f;
const float Player::EXHAUSTION_SWIM       = 0.015f;
const float Player::EXHAUSTION_JUMP       = 0.20f;
const float Player::EXHAUSTION_SPRINTJUMP = 0.80f;
const float Player::EXHAUSTION_ATTACK     = 0.30f;
const float Player::EXHAUSTION_DAMAGE     = 0.30f;
const float Player::EXHAUSTION_MINE       = 0.025f;

FoodStats::FoodStats()
    : foodLevel(MAX_FOOD_LEVEL), prevFoodLevel(MAX_FOOD_LEVEL),
      saturation(5.0f), exhaustion(0.0f), foodTimer(0) {}

void FoodStats::addStats(int nutrition, float saturationModifier) {
    foodLevel = (nutrition + foodLevel < MAX_FOOD_LEVEL)
              ? nutrition + foodLevel : MAX_FOOD_LEVEL;

    // 1.7.10: min(saturation + nutrition * satMod * 2, foodLevel). Saturation
    // can never exceed foodLevel, which is why eating at low hunger wastes it.
    float gained = saturation + (float)nutrition * saturationModifier * 2.0f;
    saturation = (gained < (float)foodLevel) ? gained : (float)foodLevel;
}

void FoodStats::addExhaustion(float e) {
    // 1.7.10 clamps the accumulator at 40.0F so one huge spike can't bank more
    // than a few conversions. onUpdate() does the actual draining.
    exhaustion = (exhaustion + e < 40.0f) ? exhaustion + e : 40.0f;
}

// Pure 1.7.10 FoodStats.onUpdate() body. Returns what should happen to the
// player this tick and mutates nothing but FoodStats' own fields, so the entire
// hunger model is a function of (food, saturation, exhaustion, timer,
// difficulty, health) -- see verify/foodstats_model.py and
// verify/foodstats_cxx_harness.cpp, which link this exact function.
FoodStats::ActionResult FoodStats::tick(int difficulty, int health, int maxHealth) {
    prevFoodLevel = foodLevel;

    // --- exhaustion -> saturation -> foodLevel ------------------------------
    // 1.7.10 drains one point per 4.0 exhaustion. Saturation is spent first;
    // only when it is empty does foodLevel drop. Peaceful never starves.
    if (exhaustion > MAX_EXHAUSTION) {
        exhaustion -= MAX_EXHAUSTION;

        if (saturation > 0.0f) {
            saturation -= 1.0f;
            if (saturation < 0.0f) saturation = 0.0f;
        } else if (difficulty != Difficulty::PEACEFUL) {
            foodLevel = (foodLevel - 1 > 0) ? foodLevel - 1 : 0;
        }
    }

    // --- natural regeneration ----------------------------------------------
    // 1.7.10: only at foodLevel >= 18 AND 0 < health < maxHealth. Heals 1 HP
    // every 80 ticks and charges 3.0 exhaustion per heal, so healing is itself
    // what burns the food (and then the saturation).
    if (foodLevel >= REGEN_MIN_FOOD && health > 0 && health < maxHealth) {
        if (++foodTimer >= HEAL_INTERVAL) {
            addExhaustion(REGEN_EXHAUSTION);
            foodTimer = 0;
            return ACT_HEAL;
        }
        return ACT_NONE;
    }

    // --- starvation ---------------------------------------------------------
    // 1.7.10: only at foodLevel == 0, 1 HP per 80 ticks. The difficulty gate is
    // health > 10 on Easy / health > 1 on Normal / anything on Hard, i.e.
    //   Easy   stops at 10 HP
    //   Normal stops at  1 HP
    //   Hard   starves to   0 HP (death)
    // Peaceful takes no starvation damage at all.
    if (foodLevel == 0) {
        if (++foodTimer >= STARVE_INTERVAL) {
            foodTimer = 0;
            if (difficulty == Difficulty::PEACEFUL) return ACT_NONE;
            bool damage;
            if      (difficulty == Difficulty::HARD) damage = true;
            else if (difficulty == Difficulty::EASY) damage = health > 10;
            else                                     damage = health > 1;  // NORMAL
            return damage ? ACT_STARVE : ACT_NONE;
        }
        return ACT_NONE;
    }

    foodTimer = 0;
    return ACT_NONE;
}

void FoodStats::onUpdate(Player* player) {
    if (!player) return;
    const int difficulty = player->level ? player->level->getDifficulty()
                                         : Difficulty::NORMAL;
    switch (tick(difficulty, player->health, player->getMaxHealth())) {
        case ACT_HEAL:   player->heal(1);      break;
        // 1.7.10: hurt(DamageSource.starve, 1). starve() delivers it the way
        // DamageSource.starve does -- past the armour calculation -- instead of
        // through the plainly-blockable hurt(0, 1) path this used before, which
        // let armour divide the starvation tick and eat durability doing it.
        case ACT_STARVE: player->starve(1);    break;
        default: break;
    }
}

bool Player::starve(int dmg) {
    // The flag has to survive Mob::hurt()'s synchronous call to actuallyHurt(),
    // so it is set and cleared around the call rather than with a scoped guard.
    // hurt() can return early (already dead, or inside the invulnerability
    // window without a bigger hit), and leaving the flag set would then make the
    // NEXT melee hit ignore armour as well.
    piercingArmor = true;
    bool hit = hurt(0, dmg);
    piercingArmor = false;
    return hit;
}

void Player::addExperience(int amount) {
    if (amount <= 0) return;
    score += amount;
    bool milestone = xpAddAmount(xpLevel, xpProgress, xpTotal, amount);
    if (milestone && level) {
        level->playSound(this, "random.levelup", 0.75f, 1.0f);
    }
}

int Player::getEnchantProtection() const {
    int protTotal = 0;
    for (int i = 0; i < NUM_ARMOR; i++) {
        if (!armor[i].isNull()) protTotal += enchGetLevel(armor[i].ench, ENCH_PROTECTION);
    }
    return protTotal;
}

void Player::actuallyHurt(int dmg) {
    // 1.7.10 setDamageBypassesArmor() sources skip applyArmorCalculations()
    // entirely: no damage reduction and no hurtArmor(). Everything else keeps
    // Mob's behaviour, which is why this only diverges under the flag.
    if (piercingArmor) {
        health -= dmg;
        return;
    }
    int protTotal = getEnchantProtection();
    if (protTotal > 0 && dmg > 1) {
        if (protTotal > 16) protTotal = 16;
        int reduced = (dmg * (25 - protTotal)) / 25;
        if (reduced < 1) reduced = 1;
        dmg = reduced;
    }
    Mob::actuallyHurt(dmg);
}

void Player::resetFoodStats() {
    // Constructor defaults, not "whatever the corpse had": 1.7.10 clones a fresh
    // EntityPlayer on respawn so foodLevel/saturation/exhaustion/foodTickTimer
    // all come back from FoodStats' own initialisers (20 / 5.0 / 0 / 0).
    // Assigning a default-constructed FoodStats states that once instead of
    // duplicating the four numbers here, where they could drift.
    foodStats = FoodStats();
}

void FoodStats::setFoodLevel(int v) {
    foodLevel = (v < 0) ? 0 : (v > MAX_FOOD_LEVEL ? MAX_FOOD_LEVEL : v);
    if (saturation > (float)foodLevel) saturation = (float)foodLevel;
}

void FoodStats::setSaturationLevel(float v) {
    saturation = (v < 0.0f) ? 0.0f : v;
    if (saturation > (float)foodLevel) saturation = (float)foodLevel;
}

void FoodStats::readNBT(CompoundTag* tag) {
    // 1.7.10 readNBT bails out unless "foodLevel" exists, so a save written
    // before hunger existed keeps the constructor defaults (20 / 5 / 0) and
    // the world does not boot into immediate starvation.
    if (!tag || !tag->contains("foodLevel")) return;

    foodLevel  = tag->getInt("foodLevel");
    foodTimer  = tag->getInt("foodTickTimer");
    saturation = tag->getFloat("foodSaturationLevel");
    exhaustion = tag->getFloat("foodExhaustionLevel");

    // Defensive clamps: a hand-edited or truncated save must not put the player
    // outside the invariants every other consumer assumes.
    setFoodLevel(foodLevel);
    setSaturationLevel(saturation);
    if (exhaustion < 0.0f) exhaustion = 0.0f;
    if (exhaustion > MAX_EXHAUSTION) exhaustion = MAX_EXHAUSTION;
    prevFoodLevel = foodLevel;
}

void FoodStats::writeNBT(CompoundTag* tag) const {
    if (!tag) return;
    tag->putInt("foodLevel", foodLevel);
    tag->putInt("foodTickTimer", foodTimer);
    tag->putFloat("foodSaturationLevel", saturation);
    tag->putFloat("foodExhaustionLevel", exhaustion);
}

void Player::addExhaustion(float e) {
    // 1.7.10 EntityPlayer.addExhaustion() no-ops in creative
    // (capabilities.disableDamage) and on the client.
    if (g_gameMode && g_gameMode->isCreative()) return;
    if (level && level->isClientSide) return;
    foodStats.addExhaustion(e);
}

bool Player::canEat(bool ignoreHunger) const {
    if (g_gameMode && g_gameMode->isCreative()) return false;
    return ignoreHunger || foodStats.needFood();
}

int  Player::getEntityTypeId() const { return EntityTypes::IdLocalPlayer; }

bool Player::hurt(Entity* source, int dmg) {
    if (g_gameMode && g_gameMode->isCreative()) return false;

    if (isSleeping()) stopSleepInBed(true, true);

    if (source && (source->getCreatureBaseType() == EntityTypes::BaseEnemy ||
                   source->isEntityType(EntityTypes::IdArrow))) {
        int diff = level->getDifficulty();
        if      (diff == Difficulty::PEACEFUL) dmg = 0;
        else if (diff == Difficulty::EASY)     dmg = dmg / 3 + 1;
        else if (diff == Difficulty::HARD)     dmg = dmg * 3 / 2;

    }
    if (dmg == 0) return false;

    bool hurt_ = Mob::hurt(source, dmg);
    // 1.7.10 DamageSource carries a hungerDamage field (0.3F by default) that
    // EntityPlayer.attackEntityFrom() charges on every landed hit. DamageSource
    // .starve zeroes it, though -- starving must not cost the hunger you are
    // already out of. Charging it here used to leave a player who had been
    // starving for a while with up to 2.5 banked exhaustion, so the first meal
    // after a famine had its saturation eaten by a debt the famine created.
    if (hurt_ && !piercingArmor) addExhaustion(EXHAUSTION_DAMAGE);
    return hurt_;
}

void Player::travel(float xs, float yf) {
    if (!flying) { Mob::travel(xs, yf); return; }

    const float yd0 = yd, fly0 = flyingSpeed;
    flyingSpeed = 0.05f;
    Mob::travel(xs, yf);
    yd = yd0 * 0.6f;
    flyingSpeed = fly0;
}

void Player::causeFallDamage(float dist) {
    int dmg = (int)ceilf(dist - 3.0f);
    if (dmg <= 0) return;
    if (!armor[3].isNull()) {
        int ff = enchGetLevel(armor[3].ench, ENCH_FEATHER_FALL);
        if (ff > 0) {
            dmg = (int)ceilf((float)dmg * (1.0f - 0.12f * (float)ff));
            if (dmg <= 0) return;
        }
    }
    level->playSound(this, dmg > 4 ? "damage.fallbig" : "damage.fallsmall", 0.75f, 1.0f);
    int xt = Mth::floor(x), yt = Mth::floor(y - 0.2f - heightOffset), zt = Mth::floor(z);
    int t = level->getTile(xt, yt, zt);
    if (t > 0) level->playLandSound(this, xt, yt, zt, t);
    hurt(0, dmg);
}

void Player::drop(ItemInstance* item) { drop(item, false); }

void Player::drop(ItemInstance* item, bool randomly) {
    if (item == 0) return;
    if (item->isNull()) { delete item; return; }

    ItemEntity* thrown = new ItemEntity(level, x, y - 0.3f + getHeadHeight(), z, *item);
    delete item;
    thrown->throwTime = 20 * 2;

    if (randomly) {
        float pow = sharedRandom.nextFloat() * 0.5f;
        float dir = sharedRandom.nextFloat() * Mth::PI * 2.0f;
        thrown->xd = -sinf(dir) * pow;
        thrown->zd =  cosf(dir) * pow;
        thrown->yd = 0.2f;
    }
    level->addEntity(thrown);
}

void Player::addAdditonalSaveData(CompoundTag* ) {}
void Player::readAdditionalSaveData(CompoundTag* ) {}

#include "world/level/world.h"
#include "world/level/chunk/chunk.h"

const int BED_HEAD_OFF[4][2] = { { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 0 } };

bool bedFindStandUpPosition(World* w, int x, int y, int z, int dir, int* ox, int* oy, int* oz) {
    for (int step = 0; step <= 1; step++) {
        int bx = x - BED_HEAD_OFF[dir][0] * step;
        int bz = z - BED_HEAD_OFF[dir][1] * step;
        for (int xi = bx - 1; xi <= bx + 1; xi++)
            for (int zi = bz - 1; zi <= bz + 1; zi++)
                if (isSolidPhys(worldBlock(w, xi, y - 1, zi)) &&
                    worldBlock(w, xi, y, zi) == BLOCK_AIR &&
                    worldBlock(w, xi, y + 1, zi) == BLOCK_AIR) {
                    *ox = xi; *oy = y; *oz = zi;
                    return true;
                }
    }
    return false;
}

bool Player::checkBed() {
    return level->getTile(bedX, bedY, bedZ) == BLOCK_BED;
}

int Player::startSleepInBed(int bx, int by, int bz) {
    if (isSleeping() || !isAlive()) return BED_OTHER_PROBLEM;
    if (Mth::abs(x - (bx + 0.5f)) > 3.0f ||
        Mth::abs((y - heightOffset) - by) > 4.0f ||
        Mth::abs(z - (bz + 0.5f)) > 3.0f) return BED_TOO_FAR_AWAY;
    if (worldIsDay()) return BED_NOT_POSSIBLE_NOW;

    {
        static EntityList monsters;
        AABB region(bx + 0.5f - 8.0f, by + 0.5f - 5.0f, bz + 0.5f - 8.0f,
                    bx + 0.5f + 8.0f, by + 0.5f + 5.0f, bz + 0.5f + 8.0f);
        if (level->getEntitiesOfClass(EntityTypes::BaseEnemy, region, monsters))
            return BED_NOT_SAFE;
    }
    int data = level->getData(bx, by, bz);
    int dir = data & 3;
    float xo2 = 0.5f, zo2 = 0.5f;
    switch (dir) {
        case 0: zo2 = 0.9f; break;
        case 1: xo2 = 0.1f; break;
        case 2: zo2 = 0.1f; break;
        case 3: xo2 = 0.9f; break;
    }

    setPos(bx + xo2, by + 0.5625f + heightOffset, bz + zo2);

    sleeping = true;
    sleepCounter = 0;
    bedX = bx; bedY = by; bedZ = bz;
    xd = yd = zd = 0.0f;
    return BED_OK;
}

void Player::stopSleepInBed(bool forcefulWakeUp, bool ) {
    if (!isSleeping()) return;
    World* w = level->w;
    if (level->getTile(bedX, bedY, bedZ) == BLOCK_BED) {

        worldSetData(w, bedX, bedY, bedZ, (unsigned char)(level->getData(bedX, bedY, bedZ) & ~4));
        int dir = level->getData(bedX, bedY, bedZ) & 3;
        int sx, sy, sz;
        if (!bedFindStandUpPosition(w, bedX, bedY, bedZ, dir, &sx, &sy, &sz)) {
            sx = bedX; sy = bedY + 1; sz = bedZ;
        }
        setPos(sx + 0.5f, sy + 0.1f + heightOffset, sz + 0.5f);

        setRespawnPosition(sx, sy, sz);
    }
    sleeping = false;
    sleepCounter = forcefulWakeUp ? 0 : SLEEP_DURATION;

    if (!forcefulWakeUp) health = getMaxHealth();
}

void Player::sleepTick() {
    if (sleeping) {
        sleepCounter++;
        if (sleepCounter > SLEEP_DURATION) sleepCounter = SLEEP_DURATION;
        if (!checkBed()) { stopSleepInBed(true, false); return; }
        if (isSleepingLongEnough()) {
            World* w = level->w;
            long nt = w->dayTime + TICKS_PER_DAY;
            w->dayTime = nt - (nt % TICKS_PER_DAY);
            stopSleepInBed(false, true);
            return;
        }
        if (worldIsDay()) stopSleepInBed(false, true);
    } else if (sleepCounter > 0) {
        sleepCounter++;
        if (sleepCounter >= SLEEP_DURATION + 10) sleepCounter = 0;
    }
}

#include "world/item/armor_item.h"

ItemInstance* Player::getArmor(int slot) {
    if (slot < 0 || slot >= NUM_ARMOR) return nullptr;
    if (armor[slot].isNull()) return nullptr;
    return &armor[slot];
}

void Player::attack(Entity* target) {
    int dmg = inventory->getAttackDamage(target);
    if (dmg <= 0) return;

    ItemInstance* selEnch = inventory->getSelected();
    int sharpLvl = (selEnch && !selEnch->isNull()) ? enchGetLevel(selEnch->ench, ENCH_SHARPNESS) : 0;
    int kbEnch   = (selEnch && !selEnch->isNull()) ? enchGetLevel(selEnch->ench, ENCH_KNOCKBACK) : 0;
    if (sharpLvl > 0) dmg += (int)(1.25f * (float)sharpLvl + 0.5f);

    // Java 1.7.10 critical hit: falling, airborne, not in water/riding/sprinting
    bool isCrit = (!onGround && fallDistance > 0.0f && !isInWater() && !riding && !sprinting);
    if (isCrit) dmg += dmg / 2 + 1;

    int kbLevel = (sprinting ? 1 : 0) + kbEnch;

    bool hitOk = target->hurt(this, dmg);
    if (hitOk) {
        if (kbLevel > 0) {
            float rad = yRot * (3.14159265f / 180.0f);
            target->xd += -sinf(rad) * (float)kbLevel * 0.5f;
            target->yd += 0.12f;
            target->zd +=  cosf(rad) * (float)kbLevel * 0.5f;
            xd *= 0.6f;
            zd *= 0.6f;
            sprinting = false;
        }
        if (isCrit) {
            for (int c = 0; c < 10; c++) {
                float ox = ((float)(rand() % 100) / 100.0f - 0.5f) * target->bbWidth * 1.4f;
                float oy = ((float)(rand() % 100) / 100.0f) * target->bbHeight;
                float oz = ((float)(rand() % 100) / 100.0f - 0.5f) * target->bbWidth * 1.4f;
                particlesCrit(target->x + ox, target->y - target->heightOffset + oy, target->z + oz,
                              ox * 0.5f, 0.25f, oz * 0.5f);
            }
            level->playSound(target, "damage.hit", 0.9f, 1.35f);
        }
    }

    ItemInstance* sel = inventory->getSelected();

    if (sel && !sel->isNull() && sel->getItem() && target->isMob() &&
        !(g_gameMode && g_gameMode->isCreative()))
        sel->getItem()->hurtEnemy(sel, (Mob*)target, this);

    // 1.7.10 EntityPlayer.attackTargetEntityWithCurrentItem() charges 0.3
    // exhaustion per landed hit.
    addExhaustion(EXHAUSTION_ATTACK);
}

int Player::getTicksUsingItem() const {
    if (!isUsingItem()) return 0;
    Item* used = item.getItem();
    return used ? used->getMaxUseDuration() - useItemDuration : 0;
}

void Player::startUsingItem(const ItemInstance& used, int duration) {

    if (item.matches(&used) && item.count == used.count) return;
    item = used;
    useItemDuration = duration;
}

void Player::stopUsingItem() {
    item.setNull();
    useItemDuration = 0;

}

void Player::releaseUsingItem() {
    if (!item.isNull()) {
        Item* used = item.getItem();
        if (used) used->releaseUsing(&item, this, useItemDuration);
    }
    stopUsingItem();
}

void Player::completeUsingItem() {
    if (item.isNull()) return;
    spawnEatParticles(&item, 10);

    ItemInstance* selected = inventory->getSelected();
    bool sameStack = selected && item.matches(selected);
    Item* used = item.getItem();
    if (used) used->useTimeDepleted(&item, this);
    if (sameStack) {

        if (item.isNull())                        inventory->consumeSelected();
        else if (item.id != selected->id)         inventory->replaceSelected(item.id, (unsigned char)item.data);
        else                                      *selected = item;
    }
    stopUsingItem();
}

void Player::spawnEatParticles(const ItemInstance* used, int count) {
    if (!used || used->isNull()) return;
    Item* usedItem = used->getItem();
    int anim = usedItem ? usedItem->getUseAnimation() : 0;
    if (anim == 2) {
        level->playSound(this, "random.drink", 0.5f, (rand() / (float)RAND_MAX) * 0.1f + 0.9f);
        return;
    }
    if (anim != 1) return;
    int iconCell = itemFlatIcon(used->id, (unsigned char)used->data);

    particlesEat(x, y + getHeadHeight(), z, yRot, xRot, iconCell, count);

    float r1 = rand() / (float)RAND_MAX, r2 = rand() / (float)RAND_MAX;
    level->playSound(this, "random.eat", 0.5f + 0.5f * (rand() % 2), (r1 - r2) * 0.2f + 1.0f);
}

void Player::setArmor(int slot, const ItemInstance* item) {
    if (slot < 0 || slot >= NUM_ARMOR) return;
    if (!item) armor[slot].setNull();
    else       armor[slot] = *item;
}

static bool isArmorItem(const ItemInstance& it) {
    if (it.isNull()) return false;
    Item* item = it.getItem();
    return item && item->isArmor();
}

int Player::getArmorValue() {
    int val = 0;
    for (int i = 0; i < NUM_ARMOR; i++)
        if (isArmorItem(armor[i]))
            val += ((ArmorItem*)armor[i].getItem())->getDefense();
    return val;
}

void Player::hurtArmor(int dmg) {
    dmg = dmg / 4; if (dmg < 1) dmg = 1;
    for (int i = 0; i < NUM_ARMOR; i++) {
        if (!isArmorItem(armor[i])) continue;
        armor[i].hurt(dmg);
        if (armor[i].count == 0) armor[i].setNull();
    }
}
