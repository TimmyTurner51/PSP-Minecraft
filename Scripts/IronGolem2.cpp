#include "IronGolem2.h"
#include <Aurora/Graphics/TextureManager.h>

#define PI 3.14159f
#define PIXEL 1.0f / 16.0f
#include "CraftWorld2.h"

IronGolem::IronGolem(Vector3 position1, int number1) : LameMob(position1, number1)
{
    ApplyProfile(MobProfiles::IronGolem);
    debugName = "Iron Golem";

    legs = Vector3(0, PIXEL * -6, 0);

    // 1.4 wide and 2.9 tall in Java: 22 px across, 44 px of collider.
    SetCollideBox(Vector3(PIXEL * 7, PIXEL * 18, PIXEL * 7), Vector3(PIXEL * 7, PIXEL * 26, PIXEL * 7));
    bBox = BoundingBox(Vector3(0, 0, 0), Vector3(0, 0, 0));

    playerBuilt = false;
    playThrowSound = false;
    friendly = true;

    animLegAngle = 0.0f;
    animLegAngleT = 0.0f;
    headAngleY = 0.0f;
    headAngleZ = 0.0f;
    attackTimer = 0.0f;
    attackArmTimer = 0.0f;
    playerAngerTimer = 0.0f;
    stepAccum = 0.0f;
    target = NULL;

    UpdateBBox();

    mainTexture = TextureHelper::Instance()->GetTexture(TextureHelper::ironGolemTexture);
    myLight = 1.0f;
}

IronGolem::~IronGolem()
{
}

void IronGolem::BoxCollision()
{
    for(int x = 0; x < (int)world->mIronGolems.size(); x++)
    {
        IronGolem *Other = world->mIronGolems[x];
        if(Other->number != number && (Other->position.x != position.x || Other->position.z != position.z || Other->position.y != position.y))
        {
            if(Other->bBox.intersect(bBox))
            {
                float angle1 = ATAN2_fast(position.x - Other->position.x, position.z - Other->position.z);
                TryToMove(Vector3(sinf(angle1), 0.0f, cosf(angle1)), SPD * 0.05f);
            }
        }
    }
}

void IronGolem::TakeDamage(float damage, float power, float dt)
{
    // Heavy: a hit barely moves it (Java's golem shrugs off knockback that
    // would launch a zombie).
    ApplyKickDamage(damage, power * 0.15f, dt, 1, &animLegAngleT);
    // A village golem turns on whoever is hitting it. The melee and arrow
    // paths both land here, so only anger when the player is close enough
    // to be the plausible attacker; an explosion (the other damage path)
    // never angers it. A player-built golem never retaliates at all.
    if(playerBuilt == false && fastDistanceToPlayer < 6.0f)
        playerAngerTimer = 10.0f;
}

void IronGolem::TakeDamageFromPointExplosion(float damage, float power, float dt, Vector3 point)
{
    explosionPos = point;
    ApplyKickDamage(damage, power * 0.15f, dt, 2, NULL);
}

// The hunt: hostile mobs first (that is what the golem is for), then the
// player if it has been provoked. Creepers are deliberately not hunted --
// a golem that chased them would level the village it defends.
bool IronGolem::HuntTarget(float dt)
{
    // Re-validate the hunted mob: the states delete the dead.
    if(target != NULL)
    {
        bool alive = false;
        if(target->killed == false && target->toDestroy == false)
        {
            for(unsigned int i = 0; i < world->mZombies.size() && alive == false; i++)
                alive = (world->mZombies[i] == target);
            for(unsigned int i = 0; i < world->mSkeletons.size() && alive == false; i++)
                alive = (world->mSkeletons[i] == target);
            for(unsigned int i = 0; i < world->mSpiders.size() && alive == false; i++)
                alive = (world->mSpiders[i] == target);
        }
        if(alive == false)
            target = NULL;
    }

    if(target == NULL)
    {
        float bestD = 16.0f * 16.0f;
        for(unsigned int i = 0; i < world->mZombies.size(); i++)
        {
            LameMob* m = world->mZombies[i];
            if(m == NULL || m->killed || m->toDestroy)
                continue;
            const float dx = m->position.x - position.x;
            const float dz = m->position.z - position.z;
            const float d = dx * dx + dz * dz;
            if(d < bestD && fabsf(m->position.y - position.y) < 4.0f)
            {
                bestD = d;
                target = m;
            }
        }
        for(unsigned int i = 0; i < world->mSkeletons.size(); i++)
        {
            LameMob* m = world->mSkeletons[i];
            if(m == NULL || m->killed || m->toDestroy)
                continue;
            const float dx = m->position.x - position.x;
            const float dz = m->position.z - position.z;
            const float d = dx * dx + dz * dz;
            if(d < bestD && fabsf(m->position.y - position.y) < 4.0f)
            {
                bestD = d;
                target = m;
            }
        }
        for(unsigned int i = 0; i < world->mSpiders.size(); i++)
        {
            LameMob* m = world->mSpiders[i];
            if(m == NULL || m->killed || m->toDestroy)
                continue;
            const float dx = m->position.x - position.x;
            const float dz = m->position.z - position.z;
            const float d = dx * dx + dz * dz;
            if(d < bestD && fabsf(m->position.y - position.y) < 4.0f)
            {
                bestD = d;
                target = m;
            }
        }
    }

    if(target != NULL)
    {
        const float dx = target->position.x - position.x;
        const float dz = target->position.z - position.z;
        const float dist = sqrtf(dx * dx + dz * dz);
        if(dist > 2.3f)
        {
            moving = false;
            NavigateTo(target->position.x, target->position.y + target->foot.y, target->position.z, SPD * dt, dt);
        }
        else
        {
            moving = false;
            TurnBody(ATAN2_fast(position.x - target->position.x, position.z - target->position.z) + PI, dt);
            if(attackTimer <= 0.0f)
            {
                attackTimer = profile.attackCooldown;
                attackArmTimer = 0.35f;
                playThrowSound = true;
                // Java: 7-21 damage and a launch upward (the power here is
                // the knockback the victim's explosion-path applies).
                target->TakeDamageFromPointExplosion(7.0f + (rand() % 15), 1.2f, dt, position);
            }
        }
        return true;
    }

    // Provoked by the player (village golems only; TakeDamage never sets the
    // timer on a player-built one, and creative players are not attacked).
    if(playerAngerTimer > 0.0f && world->HP > 0 && world->gameModeWorld != 1)
    {
        if(distanceToPlayer > 2.4f)
        {
            moving = false;
            NavigateTo(relPlayerPos.x, relPlayerPos.y - 1.62f, relPlayerPos.z, SPD * dt, dt);
        }
        else
        {
            moving = false;
            TurnBody(ATAN2_fast(position.x - relPlayerPos.x, position.z - relPlayerPos.z) + PI, dt);
            if(attackTimer <= 0.0f)
            {
                attackTimer = profile.attackCooldown;
                attackArmTimer = 0.35f;
                playThrowSound = true;
                world->kickedStart = true;
                world->kickedAngle = ATAN2_fast(position.x - world->playerPos.x, position.z - world->playerPos.z);
                world->kickedBy = 1;
                world->kickedDamage = 7 + rand() % 15;
                kickTimer = 0.0f;
            }
        }
        return true;
    }

    return false;
}

void IronGolem::Update(CraftWorld *myWorld, Vector3 playerPos, float dt)
{
    if(!BeginMobUpdate(myWorld, playerPos, dt))
        return;

    UpdateDeathPose(dt);

    if(toDestroy == false)
    {
        BoundingBox playerHitBox = BoundingBox(Vector3(playerPos.x - 0.73f, playerPos.y - 1.65f, playerPos.z - 0.73f), Vector3(playerPos.x + 0.73f, playerPos.y + 0.2f, playerPos.z + 0.73f));

        if(fastDistanceToPlayer < world->mainOptions.horizontalViewDistance * 14 + 5)
        {
            freezedTimer = 0.0f;
            if(CheckJustKilled())
            {
                SetCollideBox(Vector3(PIXEL * 7, PIXEL * 5, PIXEL * 7), Vector3(PIXEL * 7, PIXEL * 12, PIXEL * 7));
                return;
            }

            UpdateBBox();
            UpdateMobTimers(dt, playerHitBox);

            if(attackTimer > 0.0f)
                attackTimer -= dt;
            if(attackArmTimer > 0.0f)
                attackArmTimer -= dt;
            if(playerAngerTimer > 0.0f)
                playerAngerTimer -= dt;

            bool engaged = false;
            if(killed == false && kicked == false && poseLock == false)
                engaged = HuntTarget(dt);
            if(engaged == false && killed == false && kicked == false && poseLock == false)
                UpdateWander(dt);
            if(poseLock)
                moving = false;

            if(kicked == true || moving == true)
            {
                checkCollisionTimer += dt;
                if(checkCollisionTimer >= 0.1f)
                {
                    BoxCollision();
                    checkCollisionTimer = 0.0f;
                }
            }

            // Heavy footfalls on a distance cadence.
            if(moving && walkingOnGround)
            {
                stepAccum += SPD * dt;
                if(stepAccum > 2.0f)
                {
                    stepAccum = 0.0f;
                    playStepSound = true;
                }
            }

            UpdateKnockbackMove(dt);
            UpdateLegAnim(dt, &animLegAngleT, &animLegAngle);
            UpdateMobPhysics(dt);
        }
        else
        {
            UpdateOutOfRangeFreeze(dt);
        }
    }
}

void IronGolem::Render(Frustum &camFrustum, float dt)
{
    if(toDestroy == false)
    {
        if(fastDistanceToPlayer < world->mainOptions.horizontalViewDistance * 14 && camFrustum.BoxInFrustum(bBox) == Frustum::Intersects)
        {
            sceGumPushMatrix();

            ScePspFVector3 loc22 = {position.x, position.y, position.z};
            sceGumTranslate(&loc22);

            sceGumRotateZ(0.0f);
            sceGumRotateY(mainAngle - PI / 2);

            if(killed == true)
            {
                sceGumRotateX(deathAngle);
            }
            else
            {
                sceGumRotateX(0.0f);
            }

            updateLightTimer += dt;
            if(updateLightTimer > 0.25f)
            {
                updateLightTimer = 0.0f;
                myLight = world->BlockFinalLight(position.x, position.y + 1, position.z);
            }

            if((damaged == true && damagedTimer > 0.25f) || killed == true)
            {
                sceGuColor(GU_COLOR(0.8f, 0.1, 0.1, 1.0f));
            }
            else
            {
                sceGuColor(GU_COLOR(myLight, myLight, myLight, 1.0f));
            }

            TextureManager::Instance()->SetTextureModeulate(mainTexture);

            sceGuEnable(GU_TEXTURE_2D);
            sceGuEnable(GU_DEPTH_TEST);
            sceGuDisable(GU_ALPHA_TEST);
            sceGuEnable(GU_BLEND);

            // Attack pose: the right arm hauls up and slams through the hit.
            float armRaise = 0.0f;
            if(attackArmTimer > 0.0f)
            {
                const float phase = (0.35f - attackArmTimer) / 0.35f;
                armRaise = -2.0f * sinf(phase * PI);
            }

            sceGumPushMatrix();
            ScePspFVector3 loc = {0, 0, 0};
            sceGumTranslate(&loc);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 72, 0, world->golemBodyVertices);
            sceGumPopMatrix();

            sceGumPushMatrix();
            ScePspFVector3 locH = {0, PIXEL * 14, 0};
            sceGumTranslate(&locH);
            sceGumRotateY(headAngleY);
            sceGumRotateZ(headAngleZ);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 72, 0, world->golemHeadVertices);
            sceGumPopMatrix();

            sceGumPushMatrix();
            ScePspFVector3 locAR = {0, PIXEL * 12, PIXEL * -11};
            sceGumTranslate(&locAR);
            sceGumRotateZ(-animLegAngle * 0.8f + armRaise);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, world->golemArmRVertices);
            sceGumPopMatrix();

            sceGumPushMatrix();
            ScePspFVector3 locAL = {0, PIXEL * 12, PIXEL * 11};
            sceGumTranslate(&locAL);
            sceGumRotateZ(animLegAngle * 0.8f);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, world->golemArmLVertices);
            sceGumPopMatrix();

            sceGumPushMatrix();
            ScePspFVector3 locLR = {0, PIXEL * -2, PIXEL * -4.5};
            sceGumTranslate(&locLR);
            sceGumRotateZ(animLegAngle);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, world->golemLegRVertices);
            sceGumPopMatrix();

            sceGumPushMatrix();
            ScePspFVector3 locLL = {0, PIXEL * -2, PIXEL * 4.5};
            sceGumTranslate(&locLL);
            sceGumRotateZ(-animLegAngle);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, world->golemLegLVertices);
            sceGumPopMatrix();

            sceGumPopMatrix();

            RenderFire();
        }
    }
}
