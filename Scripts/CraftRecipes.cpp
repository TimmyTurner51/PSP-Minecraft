#include "CraftRecipes.h"
#include "Blocks.h"
#include "Items.h"
#include "CraftWorld2.h"

static bool IsPlank(int id)
{
    return id == OakPlanks::getID() || id == SprucePlanks::getID() || id == BirchPlanks::getID();
}

static bool IsWool(int id)
{
    return id >= BlackWoolBlock::getID() && id <= WhiteWoolBlock::getID();
}

static int StainedGlassForDye(int dye)
{
    if(dye == DandelionYellow::getID()) return YellowGlassBlock::getID();
    if(dye == CactusGreen::getID()) return GreenGlassBlock::getID();
    if(dye == PinkDye::getID()) return PinkGlassBlock::getID();
    if(dye == PurpleDye::getID()) return PurpleGlassBlock::getID();
    if(dye == RoseRed::getID()) return RedGlassBlock::getID();
    if(dye == InkSac::getID()) return BlackGlassBlock::getID();
    if(dye == LapisLazuli::getID()) return BlueGlassBlock::getID();
    return -1;
}

static int PaneItemForGlass(int glass)
{
    if(glass == YellowGlassBlock::getID()) return YellowGlassBlockPannelItem::getID();
    if(glass == GreenGlassBlock::getID()) return GreenGlassBlockPannelItem::getID();
    if(glass == PinkGlassBlock::getID()) return PinkGlassBlockPannelItem::getID();
    if(glass == PurpleGlassBlock::getID()) return PurpleGlassBlockPannelItem::getID();
    if(glass == RedGlassBlock::getID()) return RedGlassBlockPannelItem::getID();
    if(glass == BlackGlassBlock::getID()) return BlackGlassBlockPannelItem::getID();
    if(glass == BlueGlassBlock::getID()) return BlueGlassBlockPannelItem::getID();
    return -1;
}

static int PowderForDye(int dye)
{
    if(dye == BoneMeal::getID()) return white_concrete_powder::getID();
    if(dye == DandelionYellow::getID()) return yellow_concrete_powder::getID();
    if(dye == PinkDye::getID()) return pink_concrete_powder::getID();
    if(dye == GrayDye::getID()) return gray_concrete_powder::getID();
    if(dye == PurpleDye::getID()) return purple_concrete_powder::getID();
    if(dye == LapisLazuli::getID()) return blue_concrete_powder::getID();
    if(dye == CactusGreen::getID()) return green_concrete_powder::getID();
    if(dye == RoseRed::getID()) return red_concrete_powder::getID();
    if(dye == InkSac::getID()) return black_concrete_powder::getID();
    return -1;
}

static bool AllGlass(const short* s, int a, int b)
{
    const int glass = GlassBlock::getID();
    for(int i = a; i <= b; i++)
    {
        if(s[i] != glass)
            return false;
    }
    return true;
}

static bool SameAnd(const short* s, int a, int b, int id)
{
    for(int i = a; i <= b; i++)
    {
        if(s[i] != id)
            return false;
    }
    return true;
}

static bool EmptyRange(const short* s, int a, int b)
{
    for(int i = a; i <= b; i++)
    {
        if(s[i] != -1)
            return false;
    }
    return true;
}

// Every index in `idx` holds `id`, and every other cell of the grid is empty.
static bool OnlyThese(const short* s, int n, const int* idx, int count, int id)
{
    for(int i = 0; i < n; i++)
    {
        bool wanted = false;
        for(int k = 0; k < count; k++)
        {
            if(idx[k] == i)
                wanted = true;
        }
        if(wanted)
        {
            if(s[i] != id)
                return false;
        }
        else if(s[i] != -1)
            return false;
    }
    return true;
}

bool MatchSurvivalRecipe(const short* slots, int slotCount, int* outId, int* outAmount, int* outStacked)
{
    *outStacked = 1;
    *outAmount = 1;

    int filled = 0;
    int only = -1;
    for(int i = 0; i < slotCount; i++)
    {
        if(slots[i] != -1)
        {
            filled++;
            only = slots[i];
        }
    }

    // A wooden button is one plank. A stone button is one stone. Either grid, any cell.
    if(filled == 1)
    {
        if(IsPlank(only))
        {
            *outId = ButtonWood::getID();
            return true;
        }
        if(only == RockBlock::getID())
        {
            *outId = ButtonStone::getID();
            return true;
        }
        return false;
    }

    // Nether quartz. The 2x2 grid is
    //   0 1
    //   2 3
    // and a pillar is one of those columns. Four quartz in the square is one block.
    const int quartz = NetherQuartz::getID();
    const int quartzBlock = BlockofQuartz::getID();
    if(slotCount == 4)
    {
        const int all4[4] = {0, 1, 2, 3};
        if(OnlyThese(slots, 4, all4, 4, quartz))
        {
            *outId = quartzBlock;
            return true;
        }
        const int left[2] = {0, 2};
        const int right[2] = {1, 3};
        if(OnlyThese(slots, 4, left, 2, quartzBlock) || OnlyThese(slots, 4, right, 2, quartzBlock))
        {
            *outId = PillarQuartzBlock::getID();
            *outAmount = 2;
            return true;
        }
        const int slab = QuartzSlab::getID();
        if(OnlyThese(slots, 4, left, 2, slab) || OnlyThese(slots, 4, right, 2, slab))
        {
            *outId = ChiseledQuartzBlock::getID();
            return true;
        }
        return false;
    }

    if(slotCount != 9)
        return false;

    // Sign: six planks over a stick, any wood, mixed or not. Yields three.
    if(IsPlank(slots[0]) && IsPlank(slots[1]) && IsPlank(slots[2]) &&
       IsPlank(slots[3]) && IsPlank(slots[4]) && IsPlank(slots[5]) &&
       slots[6] == -1 && slots[7] == Stick::getID() && slots[8] == -1)
    {
        *outId = Sign::getID();
        *outAmount = 3;
        return true;
    }

    // Flower pot: three bricks in a V. The shape is two rows, so it also sits one row down.
    const int brick = Brick::getID();
    if((slots[0] == brick && slots[1] == -1 && slots[2] == brick &&
        slots[3] == -1 && slots[4] == brick && slots[5] == -1 &&
        slots[6] == -1 && slots[7] == -1 && slots[8] == -1) ||
       (slots[0] == -1 && slots[1] == -1 && slots[2] == -1 &&
        slots[3] == brick && slots[4] == -1 && slots[5] == brick &&
        slots[6] == -1 && slots[7] == brick && slots[8] == -1))
    {
        *outId = FlowerPotItem::getID();
        return true;
    }

    // Painting: eight sticks around any wool.
    if(IsWool(slots[4]) &&
       slots[0] == Stick::getID() && slots[1] == Stick::getID() && slots[2] == Stick::getID() &&
       slots[3] == Stick::getID() && slots[5] == Stick::getID() &&
       slots[6] == Stick::getID() && slots[7] == Stick::getID() && slots[8] == Stick::getID())
    {
        *outId = PaintningItem::getID();
        return true;
    }

    // Stained glass: eight glass around a dye. Yields eight. Glass still breaks to nothing.
    if(AllGlass(slots, 0, 3) && AllGlass(slots, 5, 8))
    {
        const int glass = StainedGlassForDye(slots[4]);
        if(glass != -1)
        {
            *outId = glass;
            *outAmount = 8;
            return true;
        }
    }

    // Stained pane: six stained glass in two rows. Yields sixteen. The rows can sit at the top
    // or the bottom of the table.
    if(EmptyRange(slots, 6, 8) && slots[0] != -1 && SameAnd(slots, 0, 5, slots[0]))
    {
        const int pane = PaneItemForGlass(slots[0]);
        if(pane != -1)
        {
            *outId = pane;
            *outAmount = 16;
            return true;
        }
    }
    if(EmptyRange(slots, 0, 2) && slots[3] != -1 && SameAnd(slots, 3, 8, slots[3]))
    {
        const int pane = PaneItemForGlass(slots[3]);
        if(pane != -1)
        {
            *outId = pane;
            *outAmount = 16;
            return true;
        }
    }

    // Concrete powder: sand and gravel around a dye.
    //   S G S
    //   G D G
    //   S G S
    // Yields eight, and the block drops itself.
    const int sand = SandBlock::getID();
    const int gravel = Gravel::getID();
    if(slots[0] == sand && slots[1] == gravel && slots[2] == sand &&
       slots[3] == gravel && slots[5] == gravel &&
       slots[6] == sand && slots[7] == gravel && slots[8] == sand)
    {
        const int powder = PowderForDye(slots[4]);
        if(powder != -1)
        {
            *outId = powder;
            *outAmount = 8;
            return true;
        }
    }

    // The same two quartz recipes, shifted around the 3x3. A square of four quartz is one block.
    // Two quartz blocks in a column are two pillars.
    {
        const int squares[4][4] = {
            {0, 1, 3, 4}, {1, 2, 4, 5}, {3, 4, 6, 7}, {4, 5, 7, 8}
        };
        for(int i = 0; i < 4; i++)
        {
            if(OnlyThese(slots, 9, squares[i], 4, quartz))
            {
                *outId = quartzBlock;
                return true;
            }
        }
        const int columns[6][2] = {
            {0, 3}, {1, 4}, {2, 5}, {3, 6}, {4, 7}, {5, 8}
        };
        for(int i = 0; i < 6; i++)
        {
            if(OnlyThese(slots, 9, columns[i], 2, quartzBlock))
            {
                *outId = PillarQuartzBlock::getID();
                *outAmount = 2;
                return true;
            }
        }
        const int slab = QuartzSlab::getID();
        const int rows[3][3] = {
            {0, 1, 2}, {3, 4, 5}, {6, 7, 8}
        };
        for(int i = 0; i < 3; i++)
        {
            if(OnlyThese(slots, 9, rows[i], 3, quartzBlock))
            {
                *outId = slab;
                *outAmount = 6;
                return true;
            }
        }
        for(int i = 0; i < 6; i++)
        {
            if(OnlyThese(slots, 9, columns[i], 2, slab))
            {
                *outId = ChiseledQuartzBlock::getID();
                return true;
            }
        }
        const int stairL[6] = {0, 1, 2, 3, 4, 6};
        const int stairR[6] = {0, 1, 2, 4, 5, 8};
        if(OnlyThese(slots, 9, stairL, 6, quartzBlock) || OnlyThese(slots, 9, stairR, 6, quartzBlock))
        {
            *outId = QuartzStair1::getID();
            *outAmount = 4;
            return true;
        }
    }

    return false;
}

void DropRandomMusicDisc(CraftWorld* world, float x, float y, float z)
{
    if(world == NULL)
        return;
    const int discs[12] = {
        Disk1::getID(), Disk2::getID(), Disk3::getID(), Disk4::getID(),
        Disk5::getID(), Disk6::getID(), Disk7::getID(), Disk8::getID(),
        Disk9::getID(), Disk10::getID(), Disk11::getID(), Disk12::getID()
    };
    world->DropThis(discs[rand() % 12], 1, false, Vector3(x, y, z));
}
