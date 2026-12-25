#include "Zombie2.h"
#include <Aurora/Graphics/TextureManager.h>

#define PI 3.14159f
#define DEG_TO_RAD (PI / 180.0f)
#define PIXEL 1.0f / 16.0f
#define GRAVITY -6.8f
#define JUMPVELOCITY 4.6f
#include "CraftWorld2.h"

Zombie::Zombie(Vector3 position1, int number1) : LameMob(position1, number1)
{
    ApplyProfile(MobProfiles::Zombie);
    debugName = "Zombie";
    breaksDoors = true;

    legs = Vector3(0,PIXEL*-6,0);

    SetCollideBox(Vector3(PIXEL*4,PIXEL*18,PIXEL*4),Vector3(PIXEL*4,PIXEL*12,PIXEL*4));
    bBox = BoundingBox(Vector3(0,0,0),Vector3(0,0,0));

    rHandAngle = PI / 2 + PI;
    lHandAngle = PI / 2 + PI;

    animHandAngle = 0.0f;
    animHandAngleT = 0.0f;

    animLegAngle = 0.0f;
    animLegAngleT = 0.0f;

    rLegAngle = PI;
    lLegAngle = PI;

    helmetId = -1;
    chestplateId = -1;
    leggingsId = -1;
    bootsId = -1;

    bool armored = false;
    if(rand() % 100 <= 4) // 5 %
    {
        armored = true;
    }
    if(armored)
    {
        int armorChance = rand() % 100;
        if(armorChance < 37)
        {
            helmetId = LeatherHelmet::getID();
        }
        else if (armorChance >= 37 && armorChance < 65)
        {
            helmetId = GoldenHelmet::getID();
        }
        else if (armorChance >= 65 && armorChance < 98)
        {
            helmetId = ChainmailHelmet::getID();
        }
        else if (armorChance >= 95)
        {
            helmetId = IronHelmet::getID();
        }

        if(rand() % 100 >= 10)
        {
            armorChance = rand() % 100;
            if(armorChance < 37)
            {
                chestplateId = LeatherChestplate::getID();
            }
            else if (armorChance >= 37 && armorChance < 65)
            {
                chestplateId = GoldenChestplate::getID();
            }
            else if (armorChance >= 65 && armorChance < 98)
            {
                chestplateId = ChainmailChestplate::getID();
            }
            else if (armorChance >= 95)
            {
                chestplateId = IronChestplate::getID();
            }
        }

        if(rand() % 100 >= 10)
        {
            armorChance = rand() % 100;
            if(armorChance < 37)
            {
                leggingsId = LeatherLeggings::getID();
            }
            else if (armorChance >= 37 && armorChance < 65)
            {
                leggingsId = GoldenLeggings::getID();
            }
            else if (armorChance >= 65 && armorChance < 98)
            {
                leggingsId = ChainmailLeggings::getID();
            }
            else if (armorChance >= 95)
            {
                leggingsId = IronLeggings::getID();
            }
        }

        if(rand() % 100 >= 10)
        {
            armorChance = rand() % 100;
            if(armorChance < 37)
            {
                bootsId = LeatherBoots::getID();
            }
            else if (armorChance >= 37 && armorChance < 65)
            {
                bootsId = GoldenBoots::getID();
            }
            else if (armorChance >= 65 && armorChance < 95)
            {
                bootsId = ChainmailBoots::getID();
            }
            else if (armorChance >= 95)
            {
                bootsId = IronBoots::getID();
            }
        }
    }
    UpdateBBox();

    mainTexture = TextureHelper::Instance()->GetTexture(TextureHelper::zombieTexture);

    headAngleY = 0.0f;
    headAngleZ = 0.0f;
    villagerKickTimer = 0.0f;
    doorBreakTimer = 0.0f;
    doorBreakX = -1;
    doorBreakY = -1;
    doorBreakZ = -1;
    UpdateBBox();
    myLight = 1.0f;
}

// The target task has no sight check (the `false`), so a villager behind a wall still draws it.
// Range is the hunt radius the village pass keeps loaded around a village, not Java's 40 follow
// range, which would pull every zombie in the ring toward the nearest village.
static const float kVillagerHuntRange = 16.0f;
static const float kVillagerHitRange = 1.6f;

bool Zombie::UpdateHuntVillager(float dt)
{
    if(killed || kicked || world == NULL)
        return false;
    // The player target wins whenever the normal AI would engage.
    if(world->gameModeWorld != 1 && world->HP > 0 && fastDistanceToPlayer < profile.aggroRange)
        return false;

    Villager* prey = NULL;
    float bestD = kVillagerHuntRange * kVillagerHuntRange;
    for(unsigned int i = 0; i < world->mVillagers.size(); i++)
    {
        Villager* v = world->mVillagers[i];
        if(v == NULL || v->killed || v->toDestroy)
            continue;
        const float dx = v->position.x - position.x;
        const float dz = v->position.z - position.z;
        const float d = dx*dx + dz*dz;
        if(d < bestD && fabsf(v->position.y - position.y) < 4.0f)
        {
            bestD = d;
            prey = v;
        }
    }
    if(prey == NULL)
    {
        villagerKickTimer = 0.0f;
        return false;
    }

    haunting = false;
    hauntingTimer = 0.0f;
    hauntingPos = Vector3(0, 0, 0);
    angred = false;

    const float dist = sqrtf(bestD);
    headAngleY = 0.0f;
    headAngleZ = 0.0f;
    if(dist > 0.9f)
    {
        NavigateTo(prey->position.x, prey->position.y + prey->foot.y, prey->position.z, SPD * dt, dt);
    }
    else
    {
        moving = false;
    }

    // Java gives the door-break task (EntityAIDoorBreak) to zombies on Normal and Hard, which is
    // why besieging a village house is dangerous there: the zombie does not push on the door
    // forever, it takes the door down. The path treats a door as a gap on those difficulties
    // (see breaksDoors), so the hunt walks the zombie up to the door; this is the part that
    // then removes it. A blank wall is still a wall, and the path goes around it.
    if(world->mainOptions.difficult >= 2)
    {
        const int feetY = (int)floorf(position.y - PIXEL*18 + 0.05f);
        const int fx = (int)floorf(position.x + sinf(mainAngle) * 0.9f);
        const int fz = (int)floorf(position.z + cosf(mainAngle) * 0.9f);
        int doorY = -1;
        for(int dy = 0; dy <= 1 && doorY == -1; dy++)
        {
            const int id = world->GetBlock(fx, feetY + dy, fz);
            if(id >= Door1::getID() && id <= Door9::getID())
                doorY = feetY + dy;
        }
        if(doorY != -1)
        {
            if(fx != doorBreakX || doorY != doorBreakY || fz != doorBreakZ)
            {
                doorBreakX = fx;
                doorBreakY = doorY;
                doorBreakZ = fz;
                doorBreakTimer = 0.0f;
            }
            doorBreakTimer += dt;
            const float breakTime = (world->mainOptions.difficult >= 3) ? 3.5f : 6.0f;
            if(doorBreakTimer >= breakTime)
            {
                // Both halves go and the door drops as an item, as when a player breaks it.
                world->GetBlock(fx, doorY, fz) = 0;
                const int otherId = world->GetBlock(fx, doorY + 1, fz);
                if(otherId >= Door1::getID() && otherId <= Door9::getID())
                    world->GetBlock(fx, doorY + 1, fz) = 0;
                const int belowId = world->GetBlock(fx, doorY - 1, fz);
                if(belowId >= Door1::getID() && belowId <= Door9::getID())
                    world->GetBlock(fx, doorY - 1, fz) = 0;
                world->DropThis(DoorItem::getID(), Vector3(fx, doorY, fz));
                world->RebuildTransparentMeshChunk(world->getChunkId(Vector3(fx, doorY, fz)));
                doorBreakTimer = 0.0f;
                doorBreakX = -1;
            }
        }
        else
        {
            doorBreakTimer = 0.0f;
            doorBreakX = -1;
        }
    }

    villagerKickTimer += dt;
    if(dist < kVillagerHitRange && fabsf(prey->position.y - position.y) < 1.5f && villagerKickTimer >= profile.attackCooldown)
    {
        prey->TakeDamageFromPointExplosion(profile.attackDamage, 0.3f, dt, position);
        villagerKickTimer = 0.0f;
    }
    return true;
}

Zombie::~Zombie()
{

}

void Zombie::BoxCollision()
{
    for(int x = 0; x < (int)world->mZombies.size(); x++)
    {
        Zombie *Other = world->mZombies[x];
        if(Other->number != number && (Other->position.x != position.x || Other->position.z != position.z || Other->position.y != position.y))
        {
            if(Other->bBox.intersect(bBox))
            {
                float angle1 = ATAN2_fast(position.x-Other->position.x,position.z-Other->position.z);
                TryToMove(Vector3(sinf(angle1),0.0f,cosf(angle1)),SPD*0.05f);
            }
        }
    }
}

void Zombie::TakeDamage(float damage, float power, float dt)
{
    float AP = 2.0f + world->FetchArmorPoints(bootsId, leggingsId, chestplateId, helmetId);
    ApplyKickDamage(damage*(1.0f-(AP/25.0f)), power, dt, 1, &animLegAngleT);
}

void Zombie::TakeDamageFromPointExplosion(float damage, float power, float dt, Vector3 point)
{
    explosionPos = point;
    float AP = 2.0f + world->FetchArmorPoints(bootsId, leggingsId, chestplateId, helmetId);
    ApplyKickDamage(damage*(1.0f-(AP/25.0f)), power, dt, 2, NULL);
}

void Zombie::Update(CraftWorld *myWorld, Vector3 playerPos, float dt)
{
    if(!BeginMobUpdate(myWorld, playerPos, dt))
        return;

    UpdateDeathPose(dt);

    if(toDestroy == false)
    {
        BoundingBox playerHitBox = BoundingBox(Vector3(playerPos.x - 0.73f,playerPos.y - 1.65f,playerPos.z - 0.73f),Vector3(playerPos.x + 0.73f,playerPos.y + 0.2f,playerPos.z + 0.73f));

        if(fastDistanceToPlayer < world->mainOptions.horizontalViewDistance*14)
        {
            freezedTimer = 0.0f;
            if(CheckJustKilled())
            {
                SetCollideBox(Vector3(PIXEL*4,PIXEL*5,PIXEL*4),Vector3(PIXEL*4,PIXEL*12,PIXEL*4));
                return;
            }

            UpdateBBox();
            UpdateMobTimers(dt, playerHitBox);

            bool wantAttack = false;
            if(UpdateHuntVillager(dt) == false)
                UpdateHostileAI(dt, &wantAttack);

            // Melee kick (survival only; UpdateHostileAI already gated creative).
            if(wantAttack && killed == false)
            {
                if(nearToPlayer == false)
                    kickTimer = 0.95f;
                nearToPlayer = true;
                kickTimer += dt;
                if(kickTimer >= profile.attackCooldown)
                {
                    Vector3 checkPos = (playerPos-position)*0.5f;
                    Vector3 checkPos2 = (playerPos-position)*0.75f;
                    Vector3 checkPos3 = (playerPos-position)*0.25f;
                    if(world->BlockSolid(position.x+checkPos.x,position.y+checkPos.y,position.z+checkPos.z) == false &&
                       world->BlockSolid(position.x+checkPos2.x,position.y+checkPos2.y,position.z+checkPos2.z) == false &&
                       world->BlockSolid(position.x+checkPos3.x,position.y+checkPos3.y,position.z+checkPos3.z) == false)
                    {
                        world->kickedStart = true;
                        world->kickedAngle = ATAN2_fast(position.x-myWorld->playerPos.x,position.z-myWorld->playerPos.z);
                        world->kickedBy = 1;
                        world->kickedDamage = (int)profile.attackDamage;
                        kickTimer = 0.0f;
                    }
                }
            }

            // Look at player while chasing.
            if(angred == true && kicked == false)
            {
                float playerAngle = ATAN2_fast(position.x-relPlayerPos.x,position.z-relPlayerPos.z)+PI;
                headAngleY = playerAngle-mainAngle;
                headAngleZ = (relPlayerPos.y-position.y-0.315f)*0.25f;
                if(headAngleZ > PI/4.0f) headAngleZ = PI/4.0f;
                if(headAngleZ < -PI/4.0f) headAngleZ = -PI/4.0f;
            }
            else if(kicked == false)
            {
                headAngleY = 0.0f;
                headAngleZ = 0.0f;
            }

            UpdateKnockbackMove(dt);

            // Hand idle anim (zombie-specific).
            if(killed == false)
            {
                animHandAngleT += PI*dt*0.75f;
                if(animHandAngleT >= PI*2) animHandAngleT = 0.0f;
                animHandAngle = sinf(animHandAngleT) * 0.09f;
            }
            UpdateLegAnim(dt, &animLegAngleT, &animLegAngle);
            UpdateMobPhysics(dt);
        }
        else
        {
            UpdateOutOfRangeFreeze(dt);
        }
    }
}

void Zombie::Render(Frustum &camFrustum, float dt)
{
    if(toDestroy == false)
    {
        if(fastDistanceToPlayer < world->mainOptions.horizontalViewDistance*14 && camFrustum.BoxInFrustum(bBox) == Frustum::Intersects)
        {
            sceGumPushMatrix();

            ScePspFVector3 loc22 = {position.x,position.y,position.z};
            sceGumTranslate(&loc22);

            sceGumRotateZ(0.0f);
            sceGumRotateY(mainAngle-PI/2);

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
                myLight = world->BlockFinalLight(position.x,position.y+1,position.z);
            }

            if((damaged == true && damagedTimer > 0.25f) || killed == true)
            {
                sceGuColor(GU_COLOR(0.8f,0.1,0.1,1.0f));
            }
            else
            {
                sceGuColor(GU_COLOR(myLight,myLight,myLight,1.0f));
            }

            TextureManager::Instance()->SetTextureModeulate(mainTexture);

            sceGuEnable(GU_TEXTURE_2D);
            sceGuEnable(GU_DEPTH_TEST);
            sceGuDisable(GU_ALPHA_TEST);
            sceGuEnable(GU_BLEND);;


            sceGumPushMatrix();
            ScePspFVector3 loc = {0,0,0};
            sceGumTranslate(&loc);

            sceGumRotateX(0.0f);
            sceGumRotateY(0.0f);
            sceGumRotateZ(0.0f);

            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->bodyVertices);
            sceGumPopMatrix();



            sceGumPushMatrix();
            ScePspFVector3 loc2 = {0,PIXEL*10,0};
            sceGumTranslate(&loc2);

            sceGumRotateX(0.0f);
            sceGumRotateY(headAngleY);
            sceGumRotateZ(headAngleZ);

            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->headVertices);
            sceGumPopMatrix();




            sceGumPushMatrix();
            ScePspFVector3 loc3 = {0,PIXEL*4,PIXEL*6};
            sceGumTranslate(&loc3);

            sceGumRotateX(0.0f);
            sceGumRotateY(0.0f);
            sceGumRotateZ(rHandAngle-animHandAngle);

            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->handVertices);
            sceGumPopMatrix();




            sceGumPushMatrix();
            ScePspFVector3 loc4 = {0,PIXEL*4,-PIXEL*6};
            sceGumTranslate(&loc4);

            sceGumRotateX(0.0f);
            sceGumRotateY(0.0f);
            sceGumRotateZ(lHandAngle+animHandAngle);

            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->handVertices);
            sceGumPopMatrix();



            sceGumPushMatrix();
            ScePspFVector3 loc5 = {0,-PIXEL*8,PIXEL*2};
            sceGumTranslate(&loc5);

            sceGumRotateX(0.0f);
            sceGumRotateY(0.0f);
            sceGumRotateZ(rLegAngle+animLegAngle);

            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->legVertices);
            sceGumPopMatrix();




            sceGumPushMatrix();
            ScePspFVector3 loc6 = {0,-PIXEL*8,-PIXEL*2};
            sceGumTranslate(&loc6);

            sceGumRotateX(0.0f);
            sceGumRotateY(0.0f);
            sceGumRotateZ(lLegAngle-animLegAngle);

            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->legVertices);
            sceGumPopMatrix();


            // boot
            if(bootsId != -1)
            {
                sceGumPushMatrix();
                ScePspFVector3 loc11 = {0,-PIXEL*8.1f,PIXEL*2};
                sceGumTranslate(&loc11);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(rLegAngle+animLegAngle);

                world->drawArmor(bootsId,myLight);
                sceGumPopMatrix();
            }


            // boot
            if(bootsId != -1)
            {
                sceGumPushMatrix();
                ScePspFVector3 loc12 = {0,-PIXEL*8.1f,-PIXEL*2};
                sceGumTranslate(&loc12);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(lLegAngle-animLegAngle);

                world->drawArmor(bootsId,myLight);
                sceGumPopMatrix();
            }


            // legging
            if(leggingsId != -1)
            {
                sceGumPushMatrix();
                ScePspFVector3 loc9 = {0,-PIXEL*7.9,PIXEL*2};
                sceGumTranslate(&loc9);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(rLegAngle+animLegAngle);

                world->drawArmor(leggingsId,myLight);
                sceGumPopMatrix();
            }


            // legging
            if(leggingsId != -1)
            {
                sceGumPushMatrix();
                ScePspFVector3 loc10 = {0,-PIXEL*7.9,-PIXEL*2};
                sceGumTranslate(&loc10);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(lLegAngle-animLegAngle);

                world->drawArmor(leggingsId,myLight);
                sceGumPopMatrix();
            }

            // helmet
            if(helmetId != -1)
            {
                sceGumPushMatrix();
                ScePspFVector3 loc7 = {0,PIXEL*10,0};
                sceGumTranslate(&loc7);

                sceGumRotateX(0.0f);
                sceGumRotateY(headAngleY);
                sceGumRotateZ(headAngleZ);

                world->drawArmor(helmetId,myLight);
                sceGumPopMatrix();
            }


            // chestplate
            if(chestplateId != -1)
            {
                sceGumPushMatrix();
                ScePspFVector3 loc8 = {0,0,0};
                sceGumTranslate(&loc8);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(0.0f);

                world->drawArmor(chestplateId,myLight);
                sceGumPopMatrix();

                // right shoulder
                sceGumPushMatrix();
                ScePspFVector3 loc3 = {0,PIXEL*4,PIXEL*6};
                sceGumTranslate(&loc3);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(rHandAngle-animHandAngle);
                world->drawShoulder(chestplateId,myLight);
                sceGumPopMatrix();

                // left shoulder
                sceGumPushMatrix();
                ScePspFVector3 loc4 = {0,PIXEL*4,-PIXEL*6};
                sceGumTranslate(&loc4);

                sceGumRotateX(0.0f);
                sceGumRotateY(0.0f);
                sceGumRotateZ(lHandAngle+animHandAngle);
                world->drawShoulder(chestplateId,myLight);
                sceGumPopMatrix();
            }

            DrawSetCulling(false);

            sceGuDisable(GU_BLEND);
            //sceGuDisable(GU_ALPHA_TEST);
            sceGuDisable(GU_DEPTH_TEST);
            sceGuDisable(GU_TEXTURE_2D);
            sceGuColor(0xFFFFFFFF);

            sceGumPopMatrix();

            RenderFire();
        }
    }
}

