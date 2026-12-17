
#ifndef MCPSP_WORLD_ENTITY_PLAYER_H
#define MCPSP_WORLD_ENTITY_PLAYER_H

#include "world/entity/mob.h"
#include "world/item/item_instance.h"

class Inventory;

// ---------------------------------------------------------------------------
// FoodStats -- Java Edition 1.7.10 net.minecraft.util.FoodStats, verbatim.
//
// The three hidden player values that drive hunger, plus the per-tick update
// that 1.7.10 runs from EntityPlayer.onLivingUpdate()/FoodStats.onUpdate().
//
//   foodLevel   0..20   the visible hunger bar (10 drumsticks, 2 points each)
//   saturation  0..foodLevel  invisible; eaten first, buffers foodLevel
//   exhaustion  0..4    invisible accumulator; hits 4.0 and converts to 1
//                       point of saturation (or of foodLevel when sat is 0)
//
// Everything here is integer/float arithmetic with no engine dependency, so
// the exact same expressions can be mirrored by an offline model and proven.
// See tools/foodstats_model.py for the proof table.
// ---------------------------------------------------------------------------
class FoodStats {
public:
    // Integrals keep in-class initialisers; the floats are defined in
    // player.cpp because this toolchain is C++98 (-fpermissive rejects a
    // non-integral in-class initialiser).
    static const int MAX_FOOD_LEVEL  = 20;
    static const int HEAL_INTERVAL   = 80;        // ticks per natural-regen tick
    static const int STARVE_INTERVAL = 80;        // ticks per starvation tick
    static const int REGEN_MIN_FOOD  = 18;        // regen only at foodLevel >= 18

    static const float MAX_EXHAUSTION;            // 1.7.10 clamps at 4.0
    static const float REGEN_EXHAUSTION;          // what 1.7.10 charges per heal

    FoodStats();

    // 1.7.10 FoodStats.addStats(int, float):
    //   foodLevel        = min(foodLevel + nutrition, 20)
    //   foodSaturationLevel = min(saturation + nutrition * satMod * 2, foodLevel)
    // The *2 is why cooked beef (8 / 0.8) adds 12.8 saturation from 8 hunger.
    void addStats(int nutrition, float saturationModifier);

    // 1.7.10 FoodStats.addExhaustion(float): clamped accumulation only; the
    // conversion to saturation/foodLevel happens in onUpdate().
    void addExhaustion(float e);

    // What a single FoodStats tick decided the player should receive.  The
    // arithmetic is deliberately separated from the effect so the whole hunger
    // model is a pure function of (food, sat, exh, timer, difficulty, health)
    // and can be verified offline against a C++ harness that links no engine
    // code at all (verify/run_cxx_harness.sh).
    enum ActionResult { ACT_NONE = 0, ACT_HEAL = 1, ACT_STARVE = 2 };

    // Pure 1.7.10 FoodStats.onUpdate() body: mutates only FoodStats' own
    // fields and returns the single effect the player should suffer.
    ActionResult tick(int difficulty, int health, int maxHealth);

    // 1.7.10 FoodStats.onUpdate(EntityPlayer): calls tick() and applies the
    // effect to the player (heal 1, or hurt(0, 1) for starvation).
    void onUpdate(Player* player);

    int   getFoodLevel() const      { return foodLevel; }
    int   getPrevFoodLevel() const  { return prevFoodLevel; }
    float getSaturationLevel() const{ return saturation; }
    float getExhaustionLevel() const{ return exhaustion; }
    bool  needFood() const          { return foodLevel < MAX_FOOD_LEVEL; }

    void setFoodLevel(int v);
    void setSaturationLevel(float v);

    // NBT. 1.7.10 keys are foodLevel / foodTickTimer / foodSaturationLevel /
    // foodExhaustionLevel, and readNBT bails out entirely unless "foodLevel"
    // is present -- which is exactly the "old saves start at 20/5/0" fallback.
    void readNBT(CompoundTag* tag);
    void writeNBT(CompoundTag* tag) const;

private:
    int   foodLevel;
    int   prevFoodLevel;
    float saturation;
    float exhaustion;
    int   foodTimer;
};

class Player : public Mob {
public:
    Player(Level* level);
    virtual ~Player();

    virtual float getHeadHeight() { return 0.12f; }

    void drop(ItemInstance* item);
    void drop(ItemInstance* item, bool randomly);

    void attack(Entity* target);

    Inventory* inventory;

    static const int NUM_ARMOR = 4;
    ItemInstance armor[NUM_ARMOR];

    ItemInstance* getArmor(int slot);
    void setArmor(int slot, const ItemInstance* item);
    virtual int getArmorValue();
    void hurtArmor(int dmg);

    float bob, oBob, tilt, oTilt;

    float xCloak, yCloak, zCloak, xCloakO, yCloakO, zCloakO;

    float xBob, yBob, xBobO, yBobO;

    ItemInstance item;
    int useItemDuration;

    bool isUsingItem() const        { return !item.isNull(); }
    ItemInstance* getUseItem()      { return &item; }
    int  getUseItemDuration() const { return useItemDuration; }

    int  getTicksUsingItem() const;
    void startUsingItem(const ItemInstance& used, int duration);
    void stopUsingItem();
    void releaseUsingItem();
    void completeUsingItem();

    void spawnEatParticles(const ItemInstance* used, int count);

    virtual bool isPlayer() { return true; }

    virtual float getRidingHeight() { return heightOffset - 0.5f; }

    bool sprinting;
    bool isSprinting() const { return sprinting; }
    void setSprinting(bool s) { sprinting = s; }

    virtual float getBaseSpeed() { return sprinting ? 0.13f : 0.1f; }
    virtual int  getEntityTypeId() const;
    virtual int  getMaxHealth() { return 20; }

    // 1.7.10 EntityPlayer.foodStats. Saves/loads with the player tag and is
    // updated once per player tick from LocalPlayer::aiStep().
    FoodStats foodStats;
    FoodStats& getFoodStats() { return foodStats; }

    // Convenience wrappers mirroring EntityPlayer.addExhaustion() (which skips
    // creative mode via capabilities.disableDamage) and canEat(boolean).
    void addExhaustion(float e);
    bool canEat(bool ignoreHunger) const;

    // Puts the hunger bar back to the FoodStats constructor defaults (20 food /
    // 5 saturation / 0 exhaustion / 0 timer). 1.7.10 gets this for free on every
    // respawn because it builds a brand-new EntityPlayerMP; this port keeps the
    // same LocalPlayer across a death, so the reset has to be explicit -- see
    // the respawn check in LocalPlayer::aiStep().
    void resetFoodStats();

    // The starvation tick from FoodStats::onUpdate(). 1.7.10 delivers it as
    // DamageSource.starve, which is setDamageBypassesArmor(), so
    // EntityLivingBase.damageEntity() never runs applyArmorCalculations():
    // armour neither soaks the 1 HP nor loses durability to it. Mob::hurt()
    // always runs that step, so the bypass is done here through the
    // piercingArmor flag instead of forking Mob::hurt() (which would also have
    // to re-do the hurt animation, the invulnerability timer, knockback and the
    // death dispatch).
    bool starve(int dmg);

    // Mob::actuallyHurt() unconditionally applies getDamageAfterArmorAbsorb(),
    // which also calls hurtArmor(). starve() needs the subtraction without
    // either of those.
    int getEnchantProtection() const;
    virtual void actuallyHurt(int dmg);

    // Set while starve() is inside Mob::hurt(), consumed by actuallyHurt().
    bool piercingArmor;

    // Last tick's life state, so the respawn transition (health coming back
    // from <= 0) can be detected without owning playerRespawn() or the death
    // screen. See LocalPlayer::aiStep().
    bool wasDead;

    // -----------------------------------------------------------------------
    // Exhaustion costs.  All values are per unit of the action.
    //
    // The numbers marked [1.7.10] are the literal constants in 1.7.10's
    // EntityPlayer.addMovementStat()/jump()/attackTargetEntityWithCurrentItem()
    // and DamageSource.hungerDamage.  The constants NOT present in 1.7.10 are
    // marked and exist because this port has no equivalent vanilla hook.
    //
    //   1.7.10 formula for movement is  0.01F * round(dist*100) * 0.01F,
    //   i.e. exactly 0.01 exhaustion per block walked, which is the same as
    //   this constant. Sprinting uses 0.1F in the same formula -> 0.1/block.
    //   Swimming/diving use 0.015F -> 0.015/block.
    // -----------------------------------------------------------------------
    static const float EXHAUSTION_WALK;        // [1.7.10] 0.01  per block
    static const float EXHAUSTION_SPRINT;      // [1.7.10] 0.10  per block
    static const float EXHAUSTION_SWIM;        // [1.7.10] 0.015 per block
    static const float EXHAUSTION_JUMP;        // [1.7.10] 0.20  per jump
    static const float EXHAUSTION_SPRINTJUMP;  // [1.7.10] 0.80  sprint-jump
    static const float EXHAUSTION_ATTACK;      // [1.7.10] 0.30  per hit landed
    static const float EXHAUSTION_DAMAGE;      // [1.7.10] 0.30  per hit taken
    // Not in 1.7.10 (Java never charged for block breaking). Requested for this
    // port so that mining is not free; matches the MCPE per-block cost.
    static const float EXHAUSTION_MINE;        // 0.025 per block broken

    int score;
    int getScore() const { return score; }
    virtual void awardKillScore(Entity* victim, int amount) { score += amount; }

    int   xpLevel;
    float xpProgress;
    int   xpTotal;
    void  addExperience(int amount);
    void  resetExperience() { xpLevel = 0; xpProgress = 0.0f; xpTotal = 0; }

    enum { BED_OK = 0, BED_NOT_POSSIBLE_HERE = 1, BED_NOT_POSSIBLE_NOW = 2,
           BED_TOO_FAR_AWAY = 3, BED_OTHER_PROBLEM = 4, BED_NOT_SAFE = 5 };
    static const int SLEEP_DURATION = 100;
    bool  sleeping;
    short sleepCounter;
    int   bedX, bedY, bedZ;

    int   respawnX, respawnY, respawnZ;
    bool hasRespawnPosition() const { return respawnY >= 0; }
    void setRespawnPosition(int x, int y, int z) { respawnX = x; respawnY = y; respawnZ = z; }

    bool isSleeping() const { return sleeping; }
    bool isSleepingLongEnough() const { return sleeping && sleepCounter >= SLEEP_DURATION; }
    int  startSleepInBed(int x, int y, int z);
    void stopSleepInBed(bool forcefulWakeUp, bool saveRespawnPoint);
    void sleepTick();
    bool checkBed();

    virtual bool hurt(Entity* source, int dmg);

    virtual void causeFallDamage(float dist);

    virtual void travel(float xs, float yf);

protected:
    virtual void addAdditonalSaveData(CompoundTag* tag);
    virtual void readAdditionalSaveData(CompoundTag* tag);
};

struct World;
extern const int BED_HEAD_OFF[4][2];
bool bedFindStandUpPosition(World* w, int x, int y, int z, int dir, int* ox, int* oy, int* oz);

#endif
