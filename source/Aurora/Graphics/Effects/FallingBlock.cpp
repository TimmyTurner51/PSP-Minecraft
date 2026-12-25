#include <Aurora/Graphics/Effects/FallingBlock.h>
#include "CraftWorld2.h"
#include <Aurora/Graphics/TextureManager.h>
#include "TextureHelper.h"
#include <pspmath.h>
#include <math.h>

namespace
{
    const float kGravity = 16.0f;
    const float kAirDragLn = -0.40405f;
    const float kMaxFall = 40.0f;
}

FallingBlock::FallingBlock(CraftWorld* world, Vector3 pos, int drawId2, int landId2)
{
    myWorld = world;
    position = pos;
    velocity = Vector3(0.0f, 0.0f, 0.0f);
    drawId = drawId2;
    landId = landId2;
    toDestroy = false;
}

FallingBlock::~FallingBlock()
{
}

void FallingBlock::Update(float dt)
{
    if(toDestroy || myWorld == NULL)
        return;

    velocity.y -= kGravity * dt;
    if(velocity.y < -kMaxFall)
        velocity.y = -kMaxFall;

    position.y += velocity.y * dt;
    velocity.y *= expf(kAirDragLn * dt);

    int bx = (int)floorf(position.x);
    int bz = (int)floorf(position.z);
    int cy = (int)floorf(position.y + 0.001f);

    if(cy < 1)
    {
        toDestroy = true;
        return;
    }

    // drawCubes is centered on the translate point (-0.5..0.5), so the sole is y-0.5.
    int checkY = (int)floorf(position.y - 0.5f - 0.02f);
    if(checkY < 0)
    {
        toDestroy = true;
        return;
    }

    if(!myWorld->BlockSolid(bx, checkY, bz))
        return;

    int placeY = checkY + 1;
    if(placeY < 0 || placeY >= myWorld->WORLD_HEIGHT)
    {
        toDestroy = true;
        return;
    }

    block_t dest = myWorld->_GetBlockNoCheck(bx, placeY, bz);
    if(dest == 0 || myWorld->FluidWashesAway(dest) || myWorld->BlockIsWater(dest))
    {
        myWorld->GetBlock(bx, placeY, bz) = (block_t)landId;
        // Same-frame remesh via FlushFallingBlockRemeshes -- AddChunkToUpdate left landed gravel
        // invisible (or a start-cell ghost) until some other break forced a rebuild.
        myWorld->NoteFallingBlockRemesh(bx, placeY, bz);
    }
    else
    {
        int loot = landId;
        if(landId >= 0 && landId < (int)myWorld->blockTypes.size() &&
           myWorld->blockTypes[landId].loot > 0)
            loot = myWorld->blockTypes[landId].loot;
        myWorld->DropThis(loot, Vector3(bx + 0.5f, placeY + 0.3f, bz + 0.5f));
    }
    toDestroy = true;
}

void FallingBlock::Render()
{
    if(toDestroy || myWorld == NULL)
        return;

    float myLight = myWorld->BlockFinalLight(position.x, position.y, position.z);
    if(myLight > 1.0f)
        myLight = 1.0f;

    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuEnable(GU_BLEND);

    sceGumPushMatrix();
    ScePspFVector3 loc = {position.x, position.y, position.z};
    sceGumTranslate(&loc);
    myWorld->drawCubes(drawId, myLight);
    sceGumPopMatrix();

    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_DEPTH_TEST);
}
