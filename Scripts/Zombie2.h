#ifndef ZOMBIE_H_
#define ZOMBIE_H_

#include <Aurora/Graphics/Vertex.h>
#include <Aurora/Graphics/RenderManager.h>
#include <pspmath.h>
#include <psptypes.h>
#include <Aurora/Math/Frustum.h>

#include <Aurora/Math/BoundingBox.h>
#include <Aurora/Math/Frustum.h>
#include "LameMob.h"

class CraftWorld;

class Zombie : public LameMob
{
public:

    Zombie(Vector3 position1, int number1);
    ~Zombie();

    void BoxCollision();
    void Update(CraftWorld *myWorld, Vector3 playerPos, float dt);
    void Render(Frustum &camFrustum, float dt);
    void TakeDamage(float damage, float power, float dt);
    void TakeDamageFromPointExplosion(float damage, float power, float dt, Vector3 point);

    // Nonzero only for the specialised Nether encounters sharing this
    // combat list. Ordinary zombies retain their existing AI and drops.
    enum { PigGuard=1, FireSpirit=2, LavaCube=3, SkyWraith=4, TinyCube=5, LargeCube=6 };
    int netherType=0;
    void DropNetherLoot();
    static bool Deflect(CraftWorld* w,Vector3 eye,Vector3 aim,float reach);
    static void PrepareDrops(int atlas);
    int helmetId, chestplateId, leggingsId, bootsId;

private:

    float rHandAngle;
    float lHandAngle;
    float rLegAngle;
    float lLegAngle;

    float headAngleZ;
    float headAngleY;

    float animHandAngle;
    float animHandAngleT;

    float animLegAngle;
    float animLegAngleT;

    float villagerKickTimer;

    // Door breaking (see UpdateHuntVillager): how long this zombie has been
    // pushing on the door cell it records here, (-1 = not pushing on one).
    float doorBreakTimer;
    int doorBreakX;
    int doorBreakY;
    int doorBreakZ;

    // EntityAINearestAttackableTarget(EntityVillager, 0, false) + EntityAIAttackOnCollide.
    // Returns true while it is chasing a villager (the player AI is skipped that frame).
    bool UpdateHuntVillager(float dt);
};

#endif

