#include "world/entity/animal/villager.h"
#include "world/entity/entity_types.h"
#include "world/entity/player.h"
#include "world/entity/ai/goals/float_goal.h"
#include "world/entity/ai/goals/panic_goal.h"
#include "world/entity/ai/goals/random_stroll_goal.h"
#include "world/entity/ai/goals/look_at_player_goal.h"
#include "world/entity/ai/goals/random_look_around_goal.h"
#include "world/level/pathfinder/path_navigation.h"
#include "world/level/level.h"
#include "world/item/item.h"
#include "world/item/item_instance.h"
#include "world/inventory/inventory.h"
#include "nbt/compound_tag.h"

Villager::Villager(Level* level)
    : PathfinderMob(level), profession(0), tradeCooldown(0) {
    setSize(0.6f, 1.8f);
    heightOffset = 0.0f;
    runSpeed = 0.25f;
    getNavigation()->setAvoidWater(true);
    entityRendererId = ER_VILLAGER_RENDERER;
    health = getMaxHealth();

    goalSelector.addGoal(0, new FloatGoal(this));
    goalSelector.addGoal(1, new PanicGoal(this, 0.36f));
    goalSelector.addGoal(2, new RandomStrollGoal(this, 0.25f));
    goalSelector.addGoal(3, new LookAtPlayerGoal(this, 8.0f));
    goalSelector.addGoal(4, new RandomLookAroundGoal(this));
}

int Villager::getEntityTypeId() const { return EntityTypes::IdVillager; }

bool Villager::removeWhenFarAway() {
    if (!level || !level->player) return false;
    return distanceToSqr((Entity*)level->player) > 224.0f * 224.0f;
}

void Villager::aiStep() {
    PathfinderMob::aiStep();
    if (tradeCooldown > 0) --tradeCooldown;
}

bool Villager::playerInteract() {
    if (tradeCooldown > 0) return false;
    Player* p = (Player*)g_level.player;
    if (!p || !p->inventory) return false;
    tradeCooldown = 20;

    ItemInstance* sel = p->inventory->getSelected();
    if (sel && sel->id == ITEM_EMERALD && sel->count > 0) {
        int outId = ITEM_BREAD;
        int outCount = 3;
        switch (profession) {
            case PROF_FARMER:     outId = ITEM_BREAD;           outCount = 3; break;
            case PROF_LIBRARIAN:  outId = ITEM_BOOK;            outCount = 2; break;
            case PROF_PRIEST:     outId = ITEM_GLOWSTONE_DUST;  outCount = 3; break;
            case PROF_BLACKSMITH: outId = ITEM_IRON_INGOT;      outCount = 2; break;
            case PROF_BUTCHER:    outId = ITEM_PORKCHOP_COOKED; outCount = 3; break;
            default: break;
        }
        ItemInstance reward(outId, outCount, 0);
        if (p->inventory->add(reward)) {
            p->inventory->ensureHotbar(outId, 0);
            if (!p->inventory->isCreative()) {
                if (--sel->count <= 0) sel->setNull();
            }
            playAmbientSound();
            return true;
        }
    }
    playAmbientSound();
    return true;
}

void Villager::addAdditonalSaveData(CompoundTag* tag) {
    PathfinderMob::addAdditonalSaveData(tag);
    tag->putInt("Profession", profession);
}

void Villager::readAdditionalSaveData(CompoundTag* tag) {
    PathfinderMob::readAdditionalSaveData(tag);
    if (tag->contains("Profession")) setProfession(tag->getInt("Profession"));
}
