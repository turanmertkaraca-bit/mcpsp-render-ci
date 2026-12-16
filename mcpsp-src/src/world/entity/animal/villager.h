#ifndef MCPSP_WORLD_ENTITY_ANIMAL_VILLAGER_H
#define MCPSP_WORLD_ENTITY_ANIMAL_VILLAGER_H

#include "world/entity/path_finder_mob.h"

class CompoundTag;

class Villager : public PathfinderMob {
public:
    enum Profession {
        PROF_FARMER     = 0,
        PROF_LIBRARIAN  = 1,
        PROF_PRIEST     = 2,
        PROF_BLACKSMITH = 3,
        PROF_BUTCHER    = 4,
        PROF_COUNT      = 5
    };

    Villager(Level* level);

    virtual int  getEntityTypeId() const;
    virtual int  getMaxHealth() { return 20; }
    virtual bool useNewAi() { return true; }
    virtual int  getCreatureBaseType() const { return 0; }
    virtual bool removeWhenFarAway();
    virtual void aiStep();
    virtual bool playerInteract();

    virtual int getAmbientSoundInterval() { return 10 * TicksPerSecond; }
    virtual const char* getAmbientSound() { return "mob.villager.idle"; }
    virtual const char* getHurtSound()    { return "mob.villager.hit"; }
    virtual const char* getDeathSound()   { return "mob.villager.death"; }

    int  getProfession() const { return profession; }
    void setProfession(int p)  { profession = (p >= 0 && p < PROF_COUNT) ? p : 0; }

protected:
    virtual void addAdditonalSaveData(CompoundTag* tag);
    virtual void readAdditionalSaveData(CompoundTag* tag);

private:
    int profession;
    int tradeCooldown;
};

#endif
