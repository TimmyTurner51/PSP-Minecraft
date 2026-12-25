#ifndef IRONGOLEM_H_
#define IRONGOLEM_H_

#include <Aurora/Graphics/Vertex.h>
#include <Aurora/Graphics/RenderManager.h>
#include <pspmath.h>
#include <psptypes.h>
#include <Aurora/Math/Frustum.h>
#include <Aurora/Math/BoundingBox.h>
#include "LameMob.h"

class CraftWorld;

// The 1.7.3 EntityIronGolem: a village's defender. Neutral by default -- it
// hunts hostile mobs near it, and only turns on the player when a village
// golem is attacked (a player-built golem never attacks its builder).
class IronGolem : public LameMob
{
public:

    IronGolem(Vector3 position1, int number1);
    ~IronGolem();

    void BoxCollision();
    void Update(CraftWorld *myWorld, Vector3 playerPos, float dt);
    void Render(Frustum &camFrustum, float dt);
    void TakeDamage(float damage, float power, float dt);
    void TakeDamageFromPointExplosion(float damage, float power, float dt, Vector3 point);

    // Built by a player out of iron blocks and a pumpkin: never retaliates.
    bool playerBuilt;
    // Read and cleared by the play states, like the other mobs' sound flags.
    bool playThrowSound;

private:

    float animLegAngle;
    float animLegAngleT;

    float headAngleY;
    float headAngleZ;

    float attackTimer;
    float attackArmTimer;
    float playerAngerTimer;
    float stepAccum;

    // The hostile being hunted, re-validated against the world's lists every
    // frame (the states delete dead mobs, so the pointer cannot be trusted).
    LameMob* target;

    bool HuntTarget(float dt);
};

#endif
