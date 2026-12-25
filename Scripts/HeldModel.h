#pragma once
#include <pspgum.h>
#include "Blocks.h"
#include "Items.h"

// Rendering aliases only. Inventory slots and placement always keep the original ID.
namespace HeldModel
{
    inline int displayId(int id)
    {
        if(id < 0 || IsItemId(id)) return id;
        if(id == Torch::getID()) return TorchItem::getID();
        if(id == RedstoneTorch::getID()) return RedstoneTorchItem::getID();
        if(id == RepeaterOff::getID() || id == RepeaterOn::getID()) return RepeaterItem::getID();
        if(id == Redstoneoff::getID()) return Redstone::getID();
        if(id == LadderBlock::getID() || (id >= Ladder1::getID() && id <= Ladder4::getID())) return LadderItem::getID();
        if(id == CaneBlock::getID()) return CaneItem::getID();
        if(id == Flower1::getID()) return Flower1Item::getID();
        if(id == Flower2::getID()) return Flower2Item::getID();
        if(id == OakSapling::getID()) return OakSaplingItem::getID();
        if(id == BirchSapling::getID()) return BirchSaplingItem::getID();
        if(id == SpruceSapling::getID()) return SpruceSaplingItem::getID();
        return id;
    }

    // Thin block meshes are built on the cell floor. Recenter only
    // in the held pass, leaving inventory, dropped and world meshes alone.
    inline void centerBlock(int id, int model)
    {
        float dy = 0.0f;
        if(model == 1) dy = 4.0f;
        else if(id >= BlackWoolCarpet::getID() && id <= WhiteWoolCarpet::getID()) dy = 7.5f;
        else if(id == Snow2::getID()) dy = 7.0f;
        else if(id == TrapdoorClosed1::getID()) dy = 6.5f;
        else if(id == ChestBlock3::getID()) dy = 1.0f;
        if(dy)
        {
            ScePspFVector3 offset = {0,dy/16.0f,0};
            sceGumTranslate(&offset);
        }
    }

    inline bool chest(int id)
    {
        return id==ChestBlock1::getID() || id==ChestBlock2::getID() ||
               id==ChestBlock3::getID() || id==ChestBlock4::getID();
    }

    inline bool thinSwitch(int id)
    {
        return id == Lever::getID() || id == ButtonStone::getID() || id == ButtonWood::getID();
    }

    inline bool tool(int id)
    {
        return (id >= WoodenPickaxe::getID() && id <= GoldenHoe::getID()) ||
               id == Stick::getID() || id == DebugStick::getID() ||
               id == Bone::getID() || id == BlazeRod::getID();
    }
}
