#define ITEM_APPLE 260
#define ITEM_ARROW 262
#define ITEM_BED_ITEM 355
#define ITEM_BEEF_COOKED 364
#define ITEM_BEEF_RAW 363
#define ITEM_BEETROOT 457
#define ITEM_BEETROOT_SOUP 459
#define ITEM_BONE 352
#define ITEM_BONEMEAL 351
#define ITEM_BOOK 340
#define ITEM_BOOTS_CHAIN 305
#define ITEM_BOOTS_CLOTH 301
#define ITEM_BOOTS_DIAMOND 313
#define ITEM_BOOTS_GOLD 317
#define ITEM_BOOTS_IRON 309
#define ITEM_BOW 261
#define ITEM_BOWL 281
#define ITEM_BREAD 297
#define ITEM_BRICK 336
#define ITEM_BUCKET 325
#define ITEM_CAKE 354
#define ITEM_CAMERA 456
#define ITEM_CARROT 391
#define ITEM_CHESTPLATE_CHAIN 303
#define ITEM_CHESTPLATE_CLOTH 299
#define ITEM_CHESTPLATE_DIAMOND 311
#define ITEM_CHESTPLATE_GOLD 315
#define ITEM_CHESTPLATE_IRON 307
#define ITEM_CHICKEN_COOKED 366
#define ITEM_CHICKEN_RAW 365
#define ITEM_CLAY 337
#define ITEM_CLOCK 347
#define ITEM_COAL 263
#define ITEM_COMPASS 345
#define ITEM_COOKIE 357
#define ITEM_DIAMOND 264
#define ITEM_DOOR_IRON_ITEM 330
#define ITEM_DOOR_WOOD_ITEM 324
#define ITEM_EGG 344
#define ITEM_EMERALD 388
#define ITEM_FEATHER 288
#define ITEM_FLINT 318
#define ITEM_FLINT_AND_STEEL 259
#define ITEM_GLOWSTONE_DUST 348
#define ITEM_GOLDEN_APPLE 322
#define ITEM_GOLD_INGOT 266
#define ITEM_GOLD_NUGGET 371
#define ITEM_GUNPOWDER 289
#define ITEM_HATCHET_DIAMOND 279
#define ITEM_HATCHET_GOLD 286
#define ITEM_HATCHET_IRON 258
#define ITEM_HATCHET_STONE 275
#define ITEM_HATCHET_WOOD 271
#define ITEM_HELMET_CHAIN 302
#define ITEM_HELMET_CLOTH 298
#define ITEM_HELMET_DIAMOND 310
#define ITEM_HELMET_GOLD 314
#define ITEM_HELMET_IRON 306
#define ITEM_HOE_DIAMOND 293
#define ITEM_HOE_GOLD 294
#define ITEM_HOE_IRON 292
#define ITEM_HOE_STONE 291
#define ITEM_HOE_WOOD 290
#define ITEM_IRON_INGOT 265
#define ITEM_LEATHER 334
#define ITEM_LEGGINGS_CHAIN 304
#define ITEM_LEGGINGS_CLOTH 300
#define ITEM_LEGGINGS_DIAMOND 312
#define ITEM_LEGGINGS_GOLD 316
#define ITEM_LEGGINGS_IRON 308
#define ITEM_MELON 360
#define ITEM_MINECART 328
#define ITEM_MUSHROOM_STEW 282
#define ITEM_NETHER_BRICK 405
#define ITEM_NETHER_QUARTZ 406
#define ITEM_PAINTING 321
#define ITEM_PAPER 339
#define ITEM_PICKAXE_DIAMOND 278
#define ITEM_PICKAXE_GOLD 285
#define ITEM_PICKAXE_IRON 257
#define ITEM_PICKAXE_STONE 274
#define ITEM_PICKAXE_WOOD 270
#define ITEM_PORKCHOP_COOKED 320
#define ITEM_PORKCHOP_RAW 319
#define ITEM_POTATO 392
#define ITEM_POTATO_BAKED 393
#define ITEM_PUMPKIN_PIE 400
#define ITEM_REDSTONE 331
#define ITEM_REEDS 338
#define ITEM_ROTTEN_FLESH 367
#define ITEM_SEEDS_BEETROOT 458
#define ITEM_SEEDS_MELON 362
#define ITEM_SEEDS_PUMPKIN 361
#define ITEM_SEEDS_WHEAT 295
#define ITEM_SHEARS 359
#define ITEM_SHOVEL_DIAMOND 277
#define ITEM_SHOVEL_GOLD 284
#define ITEM_SHOVEL_IRON 256
#define ITEM_SHOVEL_STONE 273
#define ITEM_SHOVEL_WOOD 269
#define ITEM_SIGN 323
#define ITEM_SLIMEBALL 341
#define ITEM_SNOWBALL 332
#define ITEM_SPAWN_EGG 383
#define ITEM_SPIDER_EYE 375
#define ITEM_STICK 280
#define ITEM_STRING 287
#define ITEM_SUGAR 353
#define ITEM_SWORD_DIAMOND 276
#define ITEM_SWORD_GOLD 283
#define ITEM_SWORD_IRON 267
#define ITEM_SWORD_STONE 272
#define ITEM_SWORD_WOOD 268
#define ITEM_WHEAT 296
#include <cstdio>
#include <cmath>

class Player;
class CompoundTag;
struct World;
struct ItemInstance;
struct Inventory;
class Entity;
class Item;

// ---- engine shape only ----------------------------------------------------
// Difficulty mirrors world/difficulty.h, which only adds `extern int g_difficulty`.
struct Difficulty { static const int PEACEFUL=0,EASY=1,NORMAL=2,HARD=3; };

// Only getDifficulty() and the sound calls are reachable from the code under
// test; audio is deliberately not modelled.
struct Level {
    int difficulty;
    bool isClientSide = false;
    int getDifficulty() const { return difficulty; }
    void playSound(::Entity*, const char*, float, float) const {}
    void playSound(float, float, float, const char*, float, float) const {}
};

// Same fields and predicates as world/item/item_instance.h for the members
// FoodItem/completeUsingItem touch.
// `Item*` cannot be forward-declared usefully before Item exists, so
// getItem() is defined after the Item/ITEMS block below; the struct only
// declares it here.
struct ItemInstance {
    short id, count, data;
    ItemInstance() : id(0), count(0), data(0) {}
    ItemInstance(short i, short c, short d) : id(i), count(c), data(d) {}
    bool isNull() const { return id == 0 || count <= 0; }
    void setNull() { id = 0; count = 0; data = 0; }
    bool matches(const ItemInstance* o) const { return o && id == o->id && data == o->data; }
    Item* getItem() const;                 // world/item/item_instance.cpp
};

struct GameMode {
    bool creative;
    GameMode() : creative(false) {}
    bool isCreative() { return creative; }
};
static const float EXHAUSTION_DAMAGE = 0.30f;  // Player::EXHAUSTION_DAMAGE

static GameMode* g_gameMode = 0;
static Level g_level;


// Entity is only a knockback source / score recipient / sound anchor here.
// Only the three EntityTypes values Player::hurt() compares against; the
// numbers are substituted from world/entity/entity_types.h by the generator.
struct EntityTypes {
    enum { BaseEnemy = 1, IdArrow = 80 };
};

class Entity {
public:
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int entityId = 0;
    int tickCount = 0;                    // Entity::tickCount
    virtual ~Entity() {}
    virtual bool isMob() { return false; }
    virtual int  getCreatureBaseType() const { return 0; }
    bool isEntityType(int type) { return getEntityTypeId() == type; }
    virtual int  getEntityTypeId() const { return 0; }
    virtual void awardKillScore(Entity*, int) {}
};

// 1.7.10's Mob uses this to turn atan2's radians into degrees.
static const float MOB_RADDEG = 180.0f / 3.14159265f;

// The real Mob's RNG; only nextFloat()/nextInt() are reached.
struct Random {
    unsigned int seed;
    Random() : seed(12345u) {}
    void setSeed(unsigned int s) { seed = s; }
    int nextInt(int n) { next(); return n > 0 ? (int)(seed % (unsigned)n) : 0; }
    float nextFloat() { next(); return (seed & 0xFFFFFF) / (float)0x1000000; }
    void next() { seed = seed * 1103515245u + 12345u; }
};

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

// ---------------------------------------------------------------------------
// Mob: the fields and the *cosmetic* helpers the shipped Mob::hurt() calls.
// hurt/actuallyHurt/getDamageAfterArmorAbsorb/heal/isAlive below are the real
// bodies, so the damage arithmetic under test is the shipped arithmetic.
// ---------------------------------------------------------------------------
class Mob : public Entity {
public:
    static Random sharedRandom;
    Level* level = 0;
    int health = 20, lastHealth = 20, lastHurt = 0;
    int hurtTime = 0, hurtDuration = 0, deathTime = 0, attackTime = 0;
    int invulnerableDuration = 20, invulnerableTime = 0;
    int dmgSpill = 0, noActionTime = 0, airSupply = 300, onFire = 0;
    float hurtDir = 0.0f, walkAnimSpeed = 0.0f, yRot = 0.0f;
    bool removed = false;
    int armorPoints = 0;
    int armorHurtCalls = 0;
    int deathCalls = 0;

    virtual int  getMaxHealth() { return 20; }
    virtual int  getArmorValue() { return armorPoints; }
    virtual void hurtArmor(int) { armorHurtCalls++; }
    virtual bool isBaby() { return false; }
    virtual int  getDeathLoot() { return 0; }
    virtual void dropDeathLoot() {}
    virtual void spawnAtLocation(int, int) {}

    // AI/audio/knockback side effects of Mob::hurt(); all cosmetic, none of them
    // observable in the assertions.
    void setLastHurtByMob(Mob*) {}
    void markHurt() {}
    void knockback(Entity*, int, float, float) {}
    const char* getHurtSound()  { return "random.hurt"; }
    const char* getDeathSound() { return "random.hurt"; }
    float getSoundVolume() { return 1.0f; }
    float getVoicePitch()  { return 1.0f; }
    void die(Entity*)      { deathCalls++; }

    // Incremented by Mob::hurt() when a hit lands, so the harness can tell the
    // 80-tick cadence apart from the damage value.
    // Bumped by the wrapper emitted below around the shipped Mob::hurt(), so
    // the harness can count landed hits without editing the extracted body.
    int hitCount = 0;

    bool hurtImpl(Entity* source, int dmg);   // the shipped Mob::hurt() body
    virtual bool hurt(Entity* source, int dmg);
    virtual void actuallyHurt(int dmg);
    int  getDamageAfterArmorAbsorb(int damage);
    void heal(int amount);
    bool isAlive();
};
Random Mob::sharedRandom;

class Item {
public:
    const short id;
    int maxStackSize;
    Item(short i) : id(i), maxStackSize(64) {}
    virtual ~Item() {}
    virtual bool isFood() const { return false; }
    virtual int  getIcon(short) const { return 0; }
    virtual void use(ItemInstance*, Player*, World*) {}
    virtual int  getMaxUseDuration() const { return 0; }
    virtual void useTimeDepleted(ItemInstance*, Player*) {}
    virtual int  getUseAnimation() const { return 0; }
};

class FoodItem : public Item {
public:

    static const int EAT_TICKS = 32;

    FoodItem(short id, int nutrition, float saturationModifier, bool isMeat, int icon)
        : Item(id), nutrition(nutrition), saturationModifier(saturationModifier),
          icon(icon), meat(isMeat), alwaysEdible(false) {}
    virtual bool isFood() const { return true; }
    virtual int  getIcon(short data) const { return icon; }

    virtual void use(ItemInstance* item, Player* player, World* world);
    virtual int  getMaxUseDuration() const { return EAT_TICKS; }
    virtual void useTimeDepleted(ItemInstance* item, Player* player);
    virtual int  getUseAnimation() const { return 1; }

    int   getNutrition() const          { return nutrition; }
    float getSaturationModifier() const { return saturationModifier; }
    bool  isMeat() const                { return meat; }

    // 1.7.10 ItemFood.setAlwaysEdible(): golden apples and chorus fruit can be
    // eaten at full hunger. Kept so the flag exists even though only the
    // golden apple in this port's item set uses it.
    FoodItem* setAlwaysEdible() { alwaysEdible = true; return this; }
    bool isAlwaysEdible() const { return alwaysEdible; }

protected:
    int   nutrition;
    float saturationModifier;
    int   icon;
    bool  meat;
    bool  alwaysEdible;
};
class BowlFoodItem : public FoodItem {
public:
    BowlFoodItem(short id, int nutrition, float saturationModifier, int icon)
        : FoodItem(id, nutrition, saturationModifier, false, icon) {
        maxStackSize = 1;
    }
    virtual void useTimeDepleted(ItemInstance* item, Player* player);
};

// A recording model of the three Inventory operations completeUsingItem()
// chooses between, with world/inventory/inventory.cpp's semantics for each:
// this is what distinguishes "the stack lost one item" from "the slot emptied".
struct Inventory {
    ItemInstance sel;
    int consumeCalls, replaceCalls;
    short replacedId;
    Inventory() : consumeCalls(0), replaceCalls(0), replacedId(0) {}
    ItemInstance* getSelected() { return &sel; }
    // world/inventory/inventory.cpp: --count, and clearSlot() when it hits 0.
    void consumeSelected() { consumeCalls++; if (--sel.count <= 0) sel.setNull(); }
    bool replaceSelected(short id, unsigned char data) {
        replaceCalls++; replacedId = id;
        sel = ItemInstance(id, 1, (short)data);
        return true;
    }
};

// The shipped food rows, rebuilt as real FoodItem objects so test [8] reads
// their nutrition/saturation back through the public accessors.
static Item* ITEMS[4096];
static int FOOD_ROW_COUNT = 0;
static const int EXPECTED_FOOD_ROWS = 20;
static inline void buildFoodTable() {
    { Item* f = new FoodItem(260, 4, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(322, 4, 1.2f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(297, 5, 0.6f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(357, 2, 0.1f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new BowlFoodItem(282, 6, 0.6f, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(319, 3, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(320, 8, 0.8f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(360, 2, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(363, 3, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(364, 8, 0.8f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(365, 2, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(366, 6, 0.6f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(367, 4, 0.1f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(375, 2, 0.8f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(391, 3, 0.6f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(392, 1, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(393, 5, 0.6f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(400, 8, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new FoodItem(457, 1, 0.3f, false, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
    { Item* f = new BowlFoodItem(459, 6, 0.6f, 0); ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }
}

// world/item/item_instance.cpp: Item::items[id], bounds-checked.
inline Item* ItemInstance::getItem() const {
    return (id >= 0 && id < 4096) ? ITEMS[id] : 0;
}

// ---------------------------------------------------------------------------
// Player: the real food/damage code needs these members to exist. heal() counts
// calls so "eating healed instantly" is detectable; hurt() counts starvation
// ticks reaching the player. Everything else is a test knob.
// ---------------------------------------------------------------------------
class Player : public Mob {
public:
    FoodStats foodStats;
    ItemInstance item;
    int useItemDuration = 0;
    Inventory* inventory = 0;
    int healCalls = 0, hurtCalls = 0;
    bool sleeping = false;
    bool piercingArmor = false;

    FoodStats& getFoodStats() { return foodStats; }
    bool isUsingItem() const { return !item.isNull(); }
    int  getMaxHealth() { return 20; }
    bool isSleeping() const { return sleeping; }
    void stopSleepInBed(bool, bool) {}
    void spawnEatParticles(const ItemInstance*, int) {}   // renderer + audio only

    void heal(int n) { healCalls++; Mob::heal(n); }
    // The real Player::hurt() is spliced in below; starveHits is bumped from
    // Mob::hurt's own exit so the 80-tick cadence is observable.

    bool canEat(bool ignoreHunger) const;
    void startUsingItem(const ItemInstance& used, int duration);
    void stopUsingItem();
    void completeUsingItem();
    void resetFoodStats();
    void addExhaustion(float e);
    virtual bool hurt(Entity* source, int dmg);
    bool starve(int dmg);
    void actuallyHurt(int dmg);

    // The real LocalPlayer::aiStep() Peaceful block, extracted verbatim by the
    // generator; `tickCount` and `foodStats` are the two members it touches.
    void peacefulTick();
};

void Player::peacefulTick() {
    if (!isAlive()) return;
    foodStats.onUpdate(this);
        tickCount++;
        if (level->getDifficulty() == Difficulty::PEACEFUL &&
            foodStats.needFood() && (tickCount % 10) == 0)
            foodStats.setFoodLevel(foodStats.getFoodLevel() + 1);
}



bool Mob::hurtImpl(Entity* source, int dmg) {
    if (level->isClientSide) return false;
    noActionTime = 0;
    if (health <= 0) return false;
    walkAnimSpeed = 1.5f;

    if (source && source != this && source->isMob()) setLastHurtByMob((Mob*)source);

    bool sound = true;
    if (invulnerableTime > invulnerableDuration / 2) {
        if (dmg <= lastHurt) return false;
        actuallyHurt(dmg - lastHurt);
        lastHurt = dmg;
        sound = false;
    } else {
        lastHurt = dmg;
        lastHealth = health;
        invulnerableTime = invulnerableDuration;
        actuallyHurt(dmg);
        hurtTime = hurtDuration = 10;
    }

    hurtDir = 0;
    if (sound) {
        markHurt();
        if (source != 0) {
            float sxd = source->x - x, szd = source->z - z;
            while (sxd * sxd + szd * szd < 0.0001f) {
                sxd = (sharedRandom.nextFloat() - sharedRandom.nextFloat()) * 0.01f;
                szd = (sharedRandom.nextFloat() - sharedRandom.nextFloat()) * 0.01f;
            }
            hurtDir = atan2f(szd, sxd) * MOB_RADDEG - yRot;
            knockback(source, dmg, sxd, szd);
        } else {
            hurtDir = (float)((int)(sharedRandom.nextFloat() * 2.0f) * 180);
        }
    }

    if (health <= 0) {
        if (sound) level->playSound(this, getDeathSound(), getSoundVolume(), getVoicePitch());
        die(source);
    } else {
        if (sound) level->playSound(this, getHurtSound(), getSoundVolume(), getVoicePitch());
    }
    return true;
}

void Mob::actuallyHurt(int dmg) {
    dmg = getDamageAfterArmorAbsorb(dmg);
    health -= dmg;
}

int Mob::getDamageAfterArmorAbsorb(int damage) {
    int absorb = 25 - getArmorValue();
    int v = damage * absorb + dmgSpill;
    hurtArmor(damage);
    damage = v / 25;
    dmgSpill = v % 25;
    return damage;
}

void Mob::heal(int amount) {
    if (health <= 0) return;
    health += amount;
    if (health > getMaxHealth()) health = getMaxHealth();
}

bool Mob::isAlive() { return !removed && health > 0; }

bool Mob::hurt(Entity* source, int dmg) {
    bool hit = hurtImpl(source, dmg);
    if (hit) hitCount++;
    return hit;
}


const float FoodStats::MAX_EXHAUSTION   = 4.0f;   // 1.7.10: exhaustion caps at 4.0
const float FoodStats::REGEN_EXHAUSTION = 3.0f;   // 1.7.10: charged per 1 HP healed

// 1.7.10 EntityPlayer exhaustion constants. See player.h for the provenance of
// each value; the ones tagged [1.7.10] are literal in the 1.7.10 source.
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


void FoodStats::setFoodLevel(int v) {
    foodLevel = (v < 0) ? 0 : (v > MAX_FOOD_LEVEL ? MAX_FOOD_LEVEL : v);
    if (saturation > (float)foodLevel) saturation = (float)foodLevel;
}
void FoodStats::setSaturationLevel(float v) {
    saturation = (v < 0.0f) ? 0.0f : v;
    if (saturation > (float)foodLevel) saturation = (float)foodLevel;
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

bool Player::canEat(bool ignoreHunger) const {
    if (g_gameMode && g_gameMode->isCreative()) return false;
    return ignoreHunger || foodStats.needFood();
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

void Player::resetFoodStats() {
    // Constructor defaults, not "whatever the corpse had": 1.7.10 clones a fresh
    // EntityPlayer on respawn so foodLevel/saturation/exhaustion/foodTickTimer
    // all come back from FoodStats' own initialisers (20 / 5.0 / 0 / 0).
    // Assigning a default-constructed FoodStats states that once instead of
    // duplicating the four numbers here, where they could drift.
    foodStats = FoodStats();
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

void Player::actuallyHurt(int dmg) {
    // 1.7.10 setDamageBypassesArmor() sources skip applyArmorCalculations()
    // entirely: no damage reduction and no hurtArmor(). Everything else keeps
    // Mob's behaviour, which is why this only diverges under the flag.
    if (piercingArmor) {
        health -= dmg;
        return;
    }
    Mob::actuallyHurt(dmg);
}

void Player::addExhaustion(float e) {
    // 1.7.10 EntityPlayer.addExhaustion() no-ops in creative
    // (capabilities.disableDamage) and on the client.
    if (g_gameMode && g_gameMode->isCreative()) return;
    if (level && level->isClientSide) return;
    foodStats.addExhaustion(e);
}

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

void FoodItem::use(ItemInstance* item, Player* player, World*) {
    (void)item;
    if (!player) return;
    if (g_gameMode && g_gameMode->isCreative()) return;
    if (!player->canEat(alwaysEdible)) return;
    player->startUsingItem(*item, getMaxUseDuration());
}

void FoodItem::useTimeDepleted(ItemInstance* item, Player* player) {
    if (!player) return;
    --item->count;
    player->getFoodStats().addStats(nutrition, saturationModifier);
    g_level.playSound(player, "random.burp", 0.5f, (rand() / (float)RAND_MAX) * 0.1f + 0.9f);
}

void BowlFoodItem::useTimeDepleted(ItemInstance* item, Player* player) {
    FoodItem::useTimeDepleted(item, player);
    // 1.7.10 ItemSoup.onItemUseFinish() returns a bowl stack.
    *item = ItemInstance(ITEM_BOWL, 1, 0);
}

static int fails=0, total=0;
static void ck(const char* n, bool c) {
  total++; if(!c){ fails++; printf("  FAIL %s\n", n); } else printf("  ok   %s\n", n);
}

// The pairs below are the literal 1.7.10 Item.java / ItemFood constructor
// arguments, written independently of item.cpp, so a transposed row in the
// shipped table shows up as a MISMATCH instead of passing.
struct FoodRow { const char* name; int id; int nut; float sat; };
static const FoodRow VANILLA_FOOD[] = {
  { "ITEM_APPLE",           ITEM_APPLE,           4, 0.3f },
  { "ITEM_BREAD",           ITEM_BREAD,           5, 0.6f },
  { "ITEM_MUSHROOM_STEW",   ITEM_MUSHROOM_STEW,   6, 0.6f },
  { "ITEM_PORKCHOP_COOKED", ITEM_PORKCHOP_COOKED, 8, 0.8f },
  { "ITEM_PORKCHOP_RAW",    ITEM_PORKCHOP_RAW,    3, 0.3f },
  { "ITEM_BEEF_COOKED",     ITEM_BEEF_COOKED,     8, 0.8f },
  { "ITEM_BEEF_RAW",        ITEM_BEEF_RAW,        3, 0.3f },
  { "ITEM_CHICKEN_COOKED",  ITEM_CHICKEN_COOKED,  6, 0.6f },
  { "ITEM_CHICKEN_RAW",     ITEM_CHICKEN_RAW,     2, 0.3f },
  { "ITEM_POTATO_BAKED",    ITEM_POTATO_BAKED,    5, 0.6f },
  { "ITEM_CARROT",          ITEM_CARROT,          3, 0.6f },
  { "ITEM_BEETROOT",        ITEM_BEETROOT,        1, 0.3f },
  { "ITEM_BEETROOT_SOUP",   ITEM_BEETROOT_SOUP,   6, 0.6f },
  { "ITEM_MELON",           ITEM_MELON,           2, 0.3f },
  { "ITEM_PUMPKIN_PIE",     ITEM_PUMPKIN_PIE,     8, 0.3f },
};
static const int N_VANILLA_FOOD = (int)(sizeof(VANILLA_FOOD)/sizeof(VANILLA_FOOD[0]));

// A plain Player, i.e. one whose level knows its difficulty and whose armour
// value the test sets directly.
static void mk(Player& p, Level& lvl, Inventory& inv, int difficulty) {
  p.level = &lvl; lvl.difficulty = difficulty;
  p.inventory = &inv;
}

int main() {
  buildFoodTable();

  printf("=== [1] exhaustion drains saturation BEFORE foodLevel ===\n");
  { FoodStats f; f.setFoodLevel(20); f.setSaturationLevel(5.0f);
     int before=f.getFoodLevel(); float sb=f.getSaturationLevel();
     f.addExhaustion(4.5f);   // 1.7.10 drains only when exhaustion > 4.0
     f.tick(Difficulty::NORMAL, 20, 20);
     printf("     food %d->%d  sat %.2f->%.2f\n", before, f.getFoodLevel(), sb, f.getSaturationLevel());
     ck("saturation spent, food unchanged", f.getFoodLevel()==before && f.getSaturationLevel()<sb);
  }
  printf("=== [2] once saturation is empty, foodLevel drops ===\n");
  { FoodStats f; f.setFoodLevel(20); f.setSaturationLevel(0.0f);
     f.addExhaustion(4.5f);
     f.tick(Difficulty::NORMAL, 20, 20);
     printf("     food -> %d\n", f.getFoodLevel());
     ck("foodLevel dropped by exactly 1", f.getFoodLevel()==19);
  }
  printf("=== [2b] exactly 4.0 exhaustion must NOT drain (vanilla uses > 4.0) ===\n");
  { FoodStats f; f.setFoodLevel(20); f.setSaturationLevel(5.0f);
    f.addExhaustion(4.0f); f.tick(Difficulty::NORMAL,20,20);
    ck("exactly 4.0 banks, no drain", f.getFoodLevel()==20 && f.getSaturationLevel()==5.0f);
    f.addExhaustion(0.01f); f.tick(Difficulty::NORMAL,20,20);
    ck("crossing 4.0 then drains", f.getSaturationLevel()<5.0f); }
  printf("=== [3] natural regen is gated at foodLevel >= 18 ===\n");
  {
     FoodStats a; a.setFoodLevel(17); a.setSaturationLevel(5.0f);
     int healed=0; for(int i=0;i<400;i++) if(a.tick(Difficulty::NORMAL,10,20)==FoodStats::ACT_HEAL) healed++;
     printf("     food=17 healed %d times in 400 ticks\n", healed);
     ck("no regen below 18", healed==0);
     FoodStats b; b.setFoodLevel(20); b.setSaturationLevel(20.0f);
     int h2=0; for(int i=0;i<400;i++) if(b.tick(Difficulty::NORMAL,10,20)==FoodStats::ACT_HEAL) h2++;
     printf("     food=20 healed %d times in 400 ticks\n", h2);
     ck("regen above 18 (expect 5 at 80-tick interval)", h2==5);
  }
  printf("=== [4] starvation: difficulty gate at foodLevel 0 ===\n");
  {
     struct { int d; int hp; bool want; const char* n; } cases[] = {
       {Difficulty::PEACEFUL, 5, false, "peaceful never starves"},
       {Difficulty::EASY,     20,true,  "easy starves above 10hp"},
       {Difficulty::EASY,     10,false, "easy stops at 10hp"},
       {Difficulty::NORMAL,   20,true,  "normal starves above 1hp"},
       {Difficulty::NORMAL,   1, false, "normal stops at 1hp"},
       {Difficulty::HARD,     1, true,  "hard starves to death"},
     };
     for(int i=0;i<6;i++) {
       FoodStats f; f.setFoodLevel(0); f.setSaturationLevel(0.0f);
       bool got=false;
       for(int t=0;t<200;t++) if(f.tick(cases[i].d, cases[i].hp, 20)==FoodStats::ACT_STARVE) {got=true;break;}
       printf("     %-26s want=%-5s got=%-5s\n", cases[i].n, cases[i].want?"yes":"no", got?"yes":"no");
       ck(cases[i].n, got==cases[i].want);
     }
  }
  printf("=== [5] addStats: food and saturation bookkeeping ===\n");
  { FoodStats f; f.setFoodLevel(10); f.setSaturationLevel(0.0f);
     f.addStats(8, 0.8f);
     printf("     after beef(8,0.8): food=%d sat=%.2f\n", f.getFoodLevel(), f.getSaturationLevel());
     ck("food = 18", f.getFoodLevel()==18);
     ck("sat = min(8*0.8*2, food) = 12.8", fabsf(f.getSaturationLevel()-12.8f)<0.01f);
     f.addStats(8,0.8f);
     printf("     after second beef: food=%d sat=%.2f\n", f.getFoodLevel(), f.getSaturationLevel());
     ck("food clamps at 20", f.getFoodLevel()==20);
     ck("sat clamps to foodLevel", f.getSaturationLevel()<=20.0f);
  }

  printf("=== [6] eating: one item, nutrition, saturation, NO free heal ===\n");
  {
     // Real Player::completeUsingItem -> real FoodItem::useTimeDepleted ->
     // real FoodStats::addStats. Half hunger AND hurt, so the old
     // heal(nutrition) bug in useTimeDepleted() would be unmissable.
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL); p.health = 5;
     p.foodStats.setFoodLevel(10); p.foodStats.setSaturationLevel(0.0f);

     inv.sel = ItemInstance(ITEM_BEEF_COOKED, 3, 0);
     p.item  = inv.sel;                       // the stack the Player is "using"
     p.completeUsingItem();

     printf("     beef from a stack of 3: food=%d sat=%.2f stack=%d healCalls=%d\n",
            p.foodStats.getFoodLevel(), p.foodStats.getSaturationLevel(),
            (int)inv.sel.count, p.healCalls);
     ck("foodLevel 10 + 8 = 18", p.foodStats.getFoodLevel()==18);
     ck("saturation = 8*0.8*2 = 12.8", fabsf(p.foodStats.getSaturationLevel()-12.8f)<0.01f);
     ck("exactly one item left the stack", inv.sel.count==2 && inv.sel.id==ITEM_BEEF_COOKED);
     ck("no slot operation fired while the stack survived",
        inv.consumeCalls==0 && inv.replaceCalls==0);
     ck("eating did NOT heal instantly", p.healCalls==0 && p.health==5);

     // Eat the last one of the stack: now the slot itself must be consumed.
     inv.sel = ItemInstance(ITEM_BEEF_COOKED, 1, 0);
     p.item  = inv.sel;
     p.completeUsingItem();
     printf("     last beef: stack isNull=%s consumeSelected calls=%d food=%d\n",
            inv.sel.isNull() ? "yes" : "no", inv.consumeCalls, p.foodStats.getFoodLevel());
     ck("emptied stack goes through consumeSelected exactly once",
        inv.consumeCalls==1 && inv.sel.isNull());
     ck("food clamps at 20, never above", p.foodStats.getFoodLevel()==20);
     ck("still no instant heal", p.healCalls==0);

     // 1.7.10 ItemSoup.onItemUseFinish(): the bowl comes back.
     inv.sel = ItemInstance(ITEM_MUSHROOM_STEW, 1, 0);
     p.item  = inv.sel;
     p.foodStats.setFoodLevel(4); p.foodStats.setSaturationLevel(0.0f);
     p.completeUsingItem();
     printf("     stew: replaced with id=%d (bowl=%d) calls=%d food=%d sat=%.2f\n",
            (int)inv.replacedId, (int)ITEM_BOWL, inv.replaceCalls,
            p.foodStats.getFoodLevel(), p.foodStats.getSaturationLevel());
     ck("stew returns a bowl via replaceSelected",
        inv.replaceCalls==1 && inv.replacedId==ITEM_BOWL);
     ck("stew adds 6 food", p.foodStats.getFoodLevel()==10);
     ck("stew adds 6*0.6*2 = 7.2 saturation",
        fabsf(p.foodStats.getSaturationLevel()-7.2f)<0.01f);
  }

  printf("=== [7] the can-eat gate is 1.7.10's (foodLevel < 20, not health) ===\n");
  {
     // "started eating" is observed through the real observable: the port sets
     // Player::useItemDuration from getMaxUseDuration() only when the gate lets
     // the use through. A hand-kept call counter would be a fake assertion.
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL);
     FoodItem apple(ITEM_APPLE, 4, 0.3f, false, 0);
     FoodItem gapple(ITEM_APPLE, 4, 0.3f, false, 0);
     gapple.setAlwaysEdible();

     // The classic 1.7.10 case: full hunger but badly hurt -> still refuses.
     p.foodStats.setFoodLevel(20); p.foodStats.setSaturationLevel(20.0f);
     p.health = 3;
     inv.sel = ItemInstance(ITEM_APPLE, 1, 0);
     p.stopUsingItem();
     apple.use(&inv.sel, &p, 0);
     printf("     food=20 health=3: useItemDuration=%d\n", p.useItemDuration);
     ck("1.7.10 refuses to eat at foodLevel 20 even when damaged",
        p.useItemDuration==0 && !p.isUsingItem());

     gapple.use(&inv.sel, &p, 0);
     printf("     food=20 alwaysEdible: useItemDuration=%d\n", p.useItemDuration);
     ck("alwaysEdible bypasses the full-hunger gate", p.useItemDuration==FoodItem::EAT_TICKS);
     ck("eating takes FoodItem::EAT_TICKS = 32 ticks", p.useItemDuration==32);
     ck("the Player is now using the stack", p.isUsingItem());

     // Re-pressing use on the same stack must not restart the 32-tick timer.
     p.useItemDuration = 10;
     apple.use(&inv.sel, &p, 0);
     printf("     re-use mid-bite: duration=%d\n", p.useItemDuration);
     ck("re-pressing use does not reset the eat timer", p.useItemDuration==10);

     // One point short of full: allowed, from a clean state.
     p.stopUsingItem();
     p.foodStats.setFoodLevel(19); p.foodStats.setSaturationLevel(0.0f);
     apple.use(&inv.sel, &p, 0);
     printf("     food=19: useItemDuration=%d\n", p.useItemDuration);
     ck("foodLevel 19 may eat", p.useItemDuration==FoodItem::EAT_TICKS);

     // Full hunger AND full health: 1.7.10 still refuses (no health test).
     p.stopUsingItem();
     p.foodStats.setFoodLevel(20); p.health = 20;
     apple.use(&inv.sel, &p, 0);
     ck("full hunger + full health refuses too", p.useItemDuration==0);

     // Creative. 1.7.10 EntityPlayer.canEat() is
     //   ignoreHunger || capabilities.allowEdit && foodStats.needFood()
     // and ItemInWorldManager.setGameType() clears allowEdit for CREATIVE, so a
     // creative player cannot eat even at foodLevel 0 -- the port's explicit
     // isCreative() check lands on the same answer.
     GameMode creative; creative.creative = true; g_gameMode = &creative;
     p.stopUsingItem();
     p.foodStats.setFoodLevel(5); p.foodStats.setSaturationLevel(0.0f);
     apple.use(&inv.sel, &p, 0);
     printf("     creative at food=5: duration=%d\n", p.useItemDuration);
     ck("creative cannot eat, matching 1.7.10's cleared allowEdit",
        p.useItemDuration==0);
     g_gameMode = 0;
  }

  printf("=== [8] the shipped nutrition/saturation table ===\n");
  {
     bool allOk = true;
     for (int i = 0; i < N_VANILLA_FOOD; ++i) {
        Item* it = ITEMS[VANILLA_FOOD[i].id];
        FoodItem* f = (it && it->isFood()) ? (FoodItem*)it : 0;
        if (!f) {
            printf("     %-20s MISSING from the food table\n", VANILLA_FOOD[i].name);
            allOk = false; continue;
        }
        bool ok = f->getNutrition()==VANILLA_FOOD[i].nut &&
                  fabsf(f->getSaturationModifier()-VANILLA_FOOD[i].sat)<0.001f;
        printf("     %-20s ship %d/%.2f  want %d/%.2f  %s\n",
               VANILLA_FOOD[i].name, f->getNutrition(), f->getSaturationModifier(),
               VANILLA_FOOD[i].nut, VANILLA_FOOD[i].sat, ok?"ok":"MISMATCH");
        if (!ok) allOk = false;
     }
     ck("every sampled food matches the 1.7.10 Item.java pair", allOk);
     printf("     shipped food rows: %d (Item::initItems declares %d)\n",
            FOOD_ROW_COUNT, EXPECTED_FOOD_ROWS);
     ck("every food row in Item::initItems() was reached",
        FOOD_ROW_COUNT==EXPECTED_FOOD_ROWS);
  }

  printf("=== [9] starvation reaches the PLAYER on the 1.7.10 cadence ===\n");
  {
     // Real FoodStats::onUpdate -> real Player::starve -> real Player::hurt ->
     // real Mob::hurt -> real Player::actuallyHurt. 80 ticks == 1 HP per 4 s.
     Level lvl; Inventory inv;
     struct Case { int d; int hp0; int ticks; int hits; int hp; int first; const char* n; };
     const Case cases[] = {
       { Difficulty::NORMAL,   20, 400,  5, 15,  80, "normal 20hp: 1 HP per 80 ticks" },
       { Difficulty::NORMAL,   20,  79,  0, 20,  -1, "normal: nothing before tick 80" },
       { Difficulty::NORMAL,   20,  80,  1, 19,  80, "normal: exactly at tick 80" },
       { Difficulty::PEACEFUL, 20, 400,  0, 20,  -1, "peaceful: never starves" },
       { Difficulty::EASY,     20, 900, 10, 10,  80, "easy floors at 10 HP" },
       { Difficulty::HARD,      3, 400,  3,  0,  80, "hard starves to 0 HP (death)" },
     };
     const int N = (int)(sizeof(cases)/sizeof(cases[0]));
     for (int i = 0; i < N; ++i) {
        Player p; mk(p, lvl, inv, cases[i].d); p.health = cases[i].hp0;
        p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
        int first = -1;
        for (int t = 1; t <= cases[i].ticks; ++t) {
            if (!p.isAlive()) break;
            // LocalPlayer::aiStep() runs these three decrements before the
            // hunger tick, which is what lets the 20-tick invulnerability
            // window close long before the next 80-tick starvation tick.
            if (p.attackTime > 0)       p.attackTime--;
            if (p.hurtTime > 0)         p.hurtTime--;
            if (p.invulnerableTime > 0) p.invulnerableTime--;
            int before = p.hitCount;
            p.foodStats.onUpdate(&p);
            if (p.hitCount != before && first < 0) first = t;
        }
        printf("     %-34s hits=%-2d hp=%-2d firstTick=%d\n",
               cases[i].n, p.hitCount, p.health, first);
        char buf[160];
        snprintf(buf, sizeof(buf), "%s [hits]", cases[i].n);
        ck(buf, p.hitCount == cases[i].hits);
        snprintf(buf, sizeof(buf), "%s [hp]", cases[i].n);
        ck(buf, p.health == cases[i].hp);
        snprintf(buf, sizeof(buf), "%s [first tick]", cases[i].n);
        ck(buf, first == cases[i].first);
     }
  }

  printf("=== [9b] hunger reaching 0 through the drain then starves ===\n");
  {
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL); p.health = 20;
     p.foodStats.setFoodLevel(1); p.foodStats.setSaturationLevel(0.0f);
     p.foodStats.addExhaustion(4.5f);
     p.foodStats.onUpdate(&p);
     printf("     food 1 with 4.5 exhaustion -> %d\n", p.foodStats.getFoodLevel());
     ck("food hit 0 on its own", p.foodStats.getFoodLevel()==0);
     ck("no damage on the transition tick", p.hitCount==0);
     for (int t = 0; t < 80; ++t) p.foodStats.onUpdate(&p);
     printf("     after 80 more ticks: hits=%d hp=%d\n", p.hitCount, p.health);
     ck("starvation fires 80 ticks after the bar emptied",
        p.hitCount==1 && p.health==19);
  }

  printf("=== [9c] starvation bypasses armour, like DamageSource.starve ===\n");
  {
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL); p.health = 20;
     p.armorPoints = 20;                  // full diamond: 25-20 = 5/25 soak
     p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
     for (int t = 0; t < 80; ++t) p.foodStats.onUpdate(&p);
     printf("     armour=20 first starve tick: hp=%d (raw damage 1)\n", p.health);
     ck("20 armour points still take a full 1 HP", p.health==19);
     ck("armour takes no durability from starvation", p.armorHurtCalls==0);

     // Control: the identical mob-scale hit going through Mob::hurt() normally
     // must still be reduced by armour, otherwise the assertion above proves
     // nothing about the bypass.
     Player q; mk(q, lvl, inv, Difficulty::NORMAL); q.health = 20;
     q.armorPoints = 20;
     q.hurt(0, 4);
     printf("     control (same hit through hurt()): hp=%d armorHurtCalls=%d\n",
            q.health, q.armorHurtCalls);
     ck("normal damage IS still soaked and wears armour",
        q.health==20 && q.armorHurtCalls==1);

     // And the flag must not leak: a hit after a starve tick is soaked again.
     Player r; mk(r, lvl, inv, Difficulty::NORMAL); r.health = 20;
     r.armorPoints = 20;
     r.foodStats.setFoodLevel(0); r.foodStats.setSaturationLevel(0.0f);
     for (int t = 1; t <= 80; ++t) {
        if (r.invulnerableTime > 0) r.invulnerableTime--;
        r.foodStats.onUpdate(&r);
     }
     int hpAfterStarve = r.health;        // 19: the bypass did land
     r.armorHurtCalls = 0;
     r.invulnerableTime = 0;              // a fresh hit, not the same window
     r.hurt(0, 4);
     printf("     after a starve tick (%d hp), a 4-damage hit: hp=%d armorHurtCalls=%d\n",
            hpAfterStarve, r.health, r.armorHurtCalls);
     ck("piercingArmor does not leak into the next hit",
        hpAfterStarve==19 && r.health==hpAfterStarve && r.armorHurtCalls==1);
  }

  printf("=== [9d] Peaceful refills hunger 1 point per 10 ticks ===\n");
  {
     // peacefulTick() is the shipped LocalPlayer::aiStep() block, extracted
     // verbatim by the generator. With tickCount frozen (this port never puts
     // the player into Level::entities, so Entity::baseTick() never ran and the
     // counter sat at 0) the gate is `0 % 10` and the bar refills every tick:
     // 0 -> 20 in 20 ticks instead of 200.
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::PEACEFUL);
     p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
     int ticks = 0;
     while (p.foodStats.getFoodLevel() < 20) {
        p.peacefulTick();
        ticks++;
        if (ticks > 5000) break;
     }
     printf("     peaceful 0 -> 20 food in %d ticks\n", ticks);
     ck("Peaceful refill takes 200 ticks (20 points x 10 ticks)", ticks==200);
  }

  printf("=== [9e] starvation must not charge hunger exhaustion ===\n");
  {
     // 1.7.10 DamageSource.starve zeroes hungerDamage, so the starvation tick
     // must not bank exhaustion -- charging it leaves the first meal after a
     // famine paying off a debt the famine created.
     Level lvl; Inventory inv;

     Player a; mk(a, lvl, inv, Difficulty::NORMAL); a.health = 20;
     a.foodStats.setFoodLevel(0); a.foodStats.setSaturationLevel(0.0f);
     for (int t = 1; t <= 800; ++t) {       // ten starve ticks
        if (a.invulnerableTime > 0) a.invulnerableTime--;
        a.foodStats.onUpdate(&a);
     }
     printf("     800 starve ticks: exh=%.2f (10 hits x 0.3 would be 3.00)\n",
            a.foodStats.getExhaustionLevel());
     ck("starvation banks no exhaustion", a.foodStats.getExhaustionLevel()==0.0f);
     ck("but it did land ten hits", a.hitCount==10);

     // Control: ordinary damage still charges 0.3, otherwise the assertion
     // above would hold even if the charge were deleted outright.
     Player b; mk(b, lvl, inv, Difficulty::NORMAL); b.health = 20;
     b.hurt(0, 4);
     printf("     ordinary 4-damage hit: exh=%.2f\n", b.foodStats.getExhaustionLevel());
     ck("ordinary damage still charges 0.3 exhaustion",
        fabsf(b.foodStats.getExhaustionLevel()-0.3f)<0.001f);
  }

  printf("=== [10] death -> respawn reset of the hunger state ===\n");
  {
     // 1.7.10 respawns you as a brand-new EntityPlayer, so hunger/saturation
     // come back at the FoodStats constructor defaults. This port reuses the
     // same LocalPlayer across a death, so Player::resetFoodStats() does it --
     // otherwise a player who starved respawns at 0 food and walks straight
     // back to the Normal 1 HP starvation floor with an empty inventory.
     Player p;
     p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
     p.foodStats.addExhaustion(4.0f);
     p.resetFoodStats();
     printf("     respawn stats: food=%d sat=%.2f exh=%.2f\n",
            p.foodStats.getFoodLevel(), p.foodStats.getSaturationLevel(),
            p.foodStats.getExhaustionLevel());
     ck("food back to 20", p.foodStats.getFoodLevel()==20);
     ck("saturation back to the 1.7.10 default 5.0",
        p.foodStats.getSaturationLevel()==5.0f);
     ck("exhaustion cleared", p.foodStats.getExhaustionLevel()==0.0f);
     ck("no starvation damage right after respawn",
        p.foodStats.tick(Difficulty::NORMAL, 20, 20)==FoodStats::ACT_NONE);
     // A partial food level must not leak into the next life either.
     p.foodStats.setFoodLevel(3); p.foodStats.setSaturationLevel(1.0f);
     p.resetFoodStats();
     ck("reset works from any prior state, not just 0",
        p.foodStats.getFoodLevel()==20 && p.foodStats.getSaturationLevel()==5.0f);
  }

  printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total-fails, fails, total);
  return fails?1:0;
}
