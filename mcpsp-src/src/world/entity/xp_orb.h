#ifndef MCPSP_WORLD_ENTITY_XP_ORB_H
#define MCPSP_WORLD_ENTITY_XP_ORB_H

struct World;
class Player;

void xpOrbsReset();
void xpOrbsSpawn(float x, float y, float z, int xpValue);
void xpOrbsTick(World* w, Player* player);
void xpOrbsRender(float yawDeg, float pitchDeg, float alpha);
int  xpOrbsActiveCount();

#endif
