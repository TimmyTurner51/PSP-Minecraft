#ifndef INVENTORY_GUI_H
#define INVENTORY_GUI_H

#include <stdio.h>
#include <Aurora/Graphics/TextureManager.h>
#include <string.h>
#include <Aurora/Graphics/RenderManager.h>
#include "DebugConfig.h"
#include "BaseBlock.h"
#include "CraftWorld2.h"
#include "LameFunctions.h"

// ---------------------------------------------------------------------------
// The inventory module: where every slot of every container panel is, and how a stack is drawn on it.
//
// Before this the same coordinates were written out by hand in five places per panel (the icon, the
// cursor, the mouse pick, the carried item, the stack count) and they had drifted apart: the icons and
// cursor were derived from the panel sheet, the counts were pixel literals from a layout two art passes
// ago. Everything below derives from one function, InvSlotCentre, so a panel can only be wrong in one
// place.
//
// What lives here:   slot centres for all panels        InvSlotCentre
//                    the stack-count rule and drawing    InvGuiShowCount / InvGuiDrawCount
//                    the preview avatar's turn           InvAvatarTargetAngle
// What does not:     the transfer logic (take / put / split), which stays with the state that owns
//                    the item arrays.
// ---------------------------------------------------------------------------

// The panel sheets and the scale they are drawn at. Filled in once by the state that loads them.
// GUI texture pixels may be evicted between panels. Sprite geometry and
// hit tests use the image metadata, which persists across those evictions.
inline void GuiSheetSize(int id,float& w,float& h,bool personal=false)
{
    auto& images=Aurora::Graphics::TextureManager::Instance()->Images;
    auto* image=id>=0 && id<(int)images.size()?images[id]:NULL;
    w=image && image->Width>0?image->Width:176;
    h=image && image->Height>0?image->Height:(personal?138:136);
}

struct InvPanels
{
    float scale;
    float invW, invH;   // survival inventory with the 2x2 crafting grid
    float crtW, crtH;   // crafting table
    float chtW, chtH;   // chest
    float furW, furH;   // furnace
};

// Which container is open under the player's own grid. Decides which sheet the grid sits on.
enum InvContainer { kContInventory = 0, kContCraftTable, kContChest, kContFurnace };

enum InvRegion
{
    kInvGrid = 0,       // the player's 27 slots plus the hotbar row (row 3)
    kInvArmor,          // the four armour boxes beside the preview, 2x2
    kInvCraft2,         // survival 2x2 grid
    kInvCraft2Out,
    kInvCraft3,         // crafting table 3x3 grid
    kInvCraft3Out,
    kInvChest,          // 3 rows of 9
    kInvFurnace,        // row 0 input, row 1 fuel
    kInvFurnaceOut
};

// The centre of one slot, in screen pixels. `container` only matters for kInvGrid.
inline void InvSlotCentre(const InvPanels& p, int region, int container, int col, int row, float& x, float& y)
{
    const float s = p.scale;
    switch(region)
    {
    case kInvArmor:
        x = GuiSlotX(p.invW, s, 7.0f + col * 54.0f);   y = GuiSlotY(p.invH, s, 4.0f + row * 36.0f);   return;
    case kInvCraft2:
        x = GuiSlotX(p.invW, s, 97.0f + col * 18.0f);  y = GuiSlotY(p.invH, s, 14.0f + row * 18.0f);  return;
    case kInvCraft2Out:
        x = GuiSlotX(p.invW, s, 151.0f);               y = GuiSlotY(p.invH, s, 24.0f);                return;
    case kInvCraft3:
        x = GuiSlotX(p.crtW, s, 61.0f + col * 18.0f);  y = GuiSlotY(p.crtH, s, 4.0f + row * 18.0f);   return;
    case kInvCraft3Out:
        x = GuiSlotX(p.crtW, s, 133.0f);               y = GuiSlotY(p.crtH, s, 22.0f);                return;
    case kInvChest:
        x = GuiSlotX(p.chtW, s, 7.0f + col * 18.0f);   y = GuiSlotY(p.chtH, s, 4.0f + row * 18.0f);   return;
    case kInvFurnace:
        x = GuiSlotX(p.furW, s, 61.0f);                y = GuiSlotY(p.furH, s, 4.0f + row * 36.0f);   return;
    case kInvFurnaceOut:
        x = GuiSlotX(p.furW, s, 115.0f);               y = GuiSlotY(p.furH, s, 22.0f);                return;
    case kInvGrid:
    default:
        {
            float w = p.invW, h = p.invH;
            if(container == kContCraftTable)      { w = p.crtW; h = p.crtH; }
            else if(container == kContChest)      { w = p.chtW; h = p.chtH; }
            else if(container == kContFurnace)    { w = p.furW; h = p.furH; }
            x = GuiSlotX(w, s, 7.0f + col * 18.0f);
            y = GuiPlayerInvSlotY(h, s, row);
            return;
        }
    }
}

// Whether a stack gets a number. One rule for every panel: more than one of it, and not a tool -- a
// tool's "amount" is its remaining durability and is shown as the strip instead.
inline bool InvGuiShowCount(CraftWorld* world, int id, int amount)
{
    if(id == -1 || amount <= 1)
        return false;
    if(IsItemId(id) && world->DurabilityPointsItem(id) != -1)
        return false;
    return true;
}

// One number at the icon's bottom-right corner (as in Minecraft), right-aligned, with a drop shadow. It used to be two separately
// placed digits (tens at x, units at x + 12), which left a visible gap between them and put the pair
// at mid-height on the slot.
//
// (slotX, slotY) is the slot's centre -- the same point the icon is drawn at -- so the number follows
// the icon wherever the panel puts it. `half` is half the icon's size in pixels.
inline void InvGuiDrawCount(float slotX, float slotY, int amount, float half = 16.0f)
{
    char text[12];
    snprintf(text, sizeof(text), "%d", amount);

    const float kSize = 0.44f;      // was 0.5: two digits crowded a 32-px slot
    const int kTighten = 1;         // px knocked off each digit's advance
    const int kInkBias = 2;         // px to move the pair right: the last glyph's advance is wider than its ink
    // Include the one-pixel drop shadow inside the slot's bevel.
    const int x = (int)(slotX + half - 2.0f);
    const int y = (int)(slotY + half + 6.0f);

    Aurora::Graphics::RenderManager* r = Aurora::Graphics::RenderManager::InstancePtr();
    r->SetFont(0);
    // The right-align flag (0x400) is not honoured by this font build: two-digit counts came out
    // centred on the corner instead of ending at it. So align by hand: measure, then start the text
    // one text-width to the left of the corner.
    //
    // Each digit is placed on its own so the pair can be set tighter than the font's own advance
    // (which reads as a gap at this size): every digit steps by its width less kTighten.
    r->SetFontStyle(kSize, GU_COLOR(1.0f, 1.0f, 1.0f, 1.0f), 0, 0x00000000);
    int adv[12];
    int total = 0;
    const int len = (int)strlen(text);
    for(int i = 0; i < len; i++)
    {
        char one[2] = { text[i], 0 };
        int w = r->GetTextWidth(one) - kTighten;
        adv[i] = (w < 1) ? 1 : w;
        total += adv[i];
    }
    const int left = x - total + kInkBias;
    for(int pass = 0; pass < 2; pass++)
    {
        const bool shadow = (pass == 0);
        r->SetFontStyle(kSize, shadow ? GU_COLOR(0.25f, 0.25f, 0.25f, 1.0f) : GU_COLOR(1.0f, 1.0f, 1.0f, 1.0f), 0, 0x00000000);
        int cx = left;
        for(int i = 0; i < len; i++)
        {
            r->DebugPrint(cx + (shadow ? 1 : 0), y + (shadow ? 1 : 0), "%c", text[i]);
            cx += adv[i];
        }
    }
    r->SetDefaultFont();
}

// The preview avatar in the survival panel turns to look at the cursor. At the middle of the grid it
// faces the viewer and it turns up to InvAvatarTurnMax degrees either way toward the edges. `col` is the
// cursor column across the nine-wide grid.
static const float InvAvatarTurnMax = 28.0f;
static const float InvAvatarRestYaw = 0.0f;     // InventoryPlayer::mainAngle: the model's own yaw
inline float InvAvatarTargetAngle(int col)
{
    float t = (col - 4) / 4.0f;
    if(t < -1.0f) t = -1.0f;
    if(t > 1.0f)  t = 1.0f;
    return t * InvAvatarTurnMax;
}

// ---------------------------------------------------------------------------
// Test stocking (development builds only).
//
// Fills the pack so a screenshot of an inventory screen has stacks, tools and durability to look at.
// The on-screen keyboard /give needs cannot be driven from outside the game, so without this a test
// of any inventory layout is a test of an empty one.
//
// Its own switch, off unless the build was asked for it. A marker file on the memory stick used
// to stock every world a debug build opened, including one someone was actually playing.
//
//   make EXTRA_DEFS=-DMC_TEST_ITEMS=1
// ---------------------------------------------------------------------------
#if MC_TEST_ITEMS
inline void InvGuiTestStock(CraftWorld* world)
{
    // Blocks, as ids below kItemIdBase. Counts chosen to cover one digit, two digits and the cap.
    static const short blocks[]  = { 1, 2, 3, 4, 5, 12, 13, 17, 20 };
    static const short counts[]  = { 64, 32, 9, 2, 17, 64, 5, 48, 3 };
    for(int k = 0; k < 9; k++)
    {
        world->invId[27 + k] = blocks[k];
        world->invAm[27 + k] = counts[k];
        world->invSt[27 + k] = true;
    }
    for(int k = 0; k < 9; k++)
    {
        world->invId[k] = blocks[(k + 3) % 9];
        world->invAm[k] = counts[(k + 5) % 9];
        world->invSt[k] = true;
    }

    // Items go through the normal give path so stackability and durability are the real ones.
    static const char* names[] = { "stick", "coal", "apple", "wooden pickaxe", "iron sword", "bread", "arrow" };
    for(int n = 0; n < 7; n++)
    {
        const int id = world->GetItemIdByName(names[n]);
        if(id >= 0)
            world->GiveItemToPlayer(id, 7 + n * 9);
    }
}
#endif

#endif
