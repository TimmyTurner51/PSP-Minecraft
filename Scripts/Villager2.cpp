#include "Villager2.h"
#include "DebugConfig.h"
#include "TextureHelper.h"
#include "Items.h"
#include <Aurora/Graphics/TextureManager.h>
#include <Aurora/Graphics/Effects/Drop.h>
#include <pspkernel.h>
#include <stdio.h>

#define PI 3.14159f
#define PIXEL 1.0f / 16.0f

// The mesh is authored at the neck (java 0,0,0). Feet hang 24 px below that, the head top sits
// 10 px above. Raising the neck 6 px puts the feet on the same 18 px collider the zombie uses.
#define VILLAGER_NECK PIXEL*6

// EntityAIAvoidEntity(this, EntityZombie, 8.0F, 0.6, 0.6).
static const float kAvoidZombieRange = 8.0f;
// EntityAIWatchClosest2(this, EntityPlayer, 3.0F, 1.0F): inside 3 blocks it always stops and stares.
static const float kStareRange = 3.0f;
// EntityVillager: timeUntilReset = 40 ticks after the newest offer is used.
static const float kOfferRefreshDelay = 2.0f;
// EntityAIHarvestFarmland (1.8) searches 16 out and one block up or down.
static const int kFarmRange = 16;

Villager::Villager(Vector3 position1, int number1) : LameMob(position1, number1)
{
    ApplyProfile(MobProfiles::Villager);
    debugName = "Villager";

    legs = Vector3(0,PIXEL*-6,0);

    SetCollideBox(Vector3(PIXEL*4,PIXEL*18,PIXEL*4),Vector3(PIXEL*4,PIXEL*12,PIXEL*4));
    bBox = BoundingBox(Vector3(0,0,0),Vector3(0,0,0));

    animLegAngle = 0.0f;
    animLegAngleT = 0.0f;

    headAngleY = 0.0f;
    headAngleX = 0.0f;

    // Legs hang down from their pivot already, so they need no PI flip.
    rLegAngle = 0.0f;
    lLegAngle = 0.0f;

    mainAngle = (rand()%360)/180.0f*PI;
    deathAngle = 0.0f;

    rotate1 = false;
    handItemId = -1;
    breedItemId = -1;

    wealth = 0;
    refreshTimer = 0.0f;
    needsRefresh = false;
    trading = false;

    seedWheat = 0;
    seedPotato = 0;
    seedCarrot = 0;
    foodWheat = 0;
    foodBread = 0;
    willing = false;
    shareTimer = (rand() % 40) / 10.0f;

    fleeTimer = 0.0f;
    fleeAngle = 0.0f;

    farmHasTarget = false;
    farmX = farmY = farmZ = 0;
    farmSearchTimer = (rand() % 30) / 10.0f;
    farmWalkTimer = 0.0f;
    wallTurnCooldown = 0.0f;

    profession = rand() % 5;
    BindProfessionTexture();

    UpdateBBox();
    myLight = 1.0f;

    lastCommand = 0;
    freezedTimerMax = 500.0f;
}

Villager::~Villager()
{
}

void Villager::SetProfession(int next)
{
    if(next < 0)
        next = 0;
    if(next > 4)
        next = 4;
    profession = next;
    BindProfessionTexture();
    offers.clear();
}

const char* Villager::ProfessionName() const
{
    if(profession == 1)
        return "Librarian";
    if(profession == 2)
        return "Priest";
    if(profession == 3)
        return "Smith";
    if(profession == 4)
        return "Butcher";
    return "Farmer";
}

// ---------------------------------------------------------------------------------------------
// Trading: EntityVillager.addDefaultEquipmentAndRecipies and its two price tables.
// ---------------------------------------------------------------------------------------------

struct PriceRange
{
    int id;
    int lo;
    int hi;
};

static float RandUnit()
{
    return (rand() % 10000) / 10000.0f;
}

// java: min >= max ? min : min + rand.nextInt(max - min). The top is exclusive.
static int RollRange(int lo, int hi)
{
    if(lo >= hi)
        return lo;
    return lo + rand() % (hi - lo);
}

// villagerStockList: how many of an item the villager wants for one emerald.
static bool StockRange(int id, int* lo, int* hi)
{
    static const PriceRange table[] = {
        { Coal::getID(),          16, 24 },
        { IronBar::getID(),        8, 10 },
        { GoldenBar::getID(),      8, 10 },
        { DiamondItem::getID(),    4,  6 },
        { Paper::getID(),         24, 36 },
        { Book::getID(),          11, 13 },
        { RawPorkchop::getID(),   14, 18 },
        { RawBeef::getID(),       14, 18 },
        { RawChicken::getID(),    14, 18 },
        { WheatSeeds::getID(),    34, 48 },
        { MelonSeeds::getID(),    30, 38 },
        { PumpkinSeeds::getID(),  30, 38 },
        { Wheat::getID(),         18, 22 },
        { WhiteWoolBlock::getID(),14, 22 },
        { RottenFlesh::getID(),   36, 64 },
    };
    for(unsigned int i = 0; i < sizeof(table) / sizeof(table[0]); i++)
    {
        if(table[i].id == id)
        {
            *lo = table[i].lo;
            *hi = table[i].hi;
            return true;
        }
    }
    return false;
}

// blacksmithSellingList: positive = emeralds for one item, negative = items for one emerald.
static bool SellRange(int id, int* lo, int* hi)
{
    static const PriceRange table[] = {
        { FlintAndSteel::getID(),         3,   4 },
        { Scissors::getID(),              3,   4 },
        { IronSword::getID(),             7,  11 },
        { DiamondSword::getID(),         12,  14 },
        { IronAxe::getID(),               6,   8 },
        { DiamondAxe::getID(),            9,  12 },
        { IronPickaxe::getID(),           7,   9 },
        { DiamondPickaxe::getID(),       10,  12 },
        { IronShovel::getID(),            4,   6 },
        { DiamondShovel::getID(),         7,   8 },
        { IronHoe::getID(),               4,   6 },
        { DiamondHoe::getID(),            7,   8 },
        { IronBoots::getID(),             4,   6 },
        { DiamondBoots::getID(),          7,   8 },
        { IronHelmet::getID(),            4,   6 },
        { DiamondHelmet::getID(),         7,   8 },
        { IronChestplate::getID(),       10,  14 },
        { DiamondChestplate::getID(),    16,  19 },
        { IronLeggings::getID(),          8,  10 },
        { DiamondLeggings::getID(),      11,  14 },
        { ChainmailBoots::getID(),        5,   7 },
        { ChainmailHelmet::getID(),       5,   7 },
        { ChainmailChestplate::getID(),  11,  15 },
        { ChainmailLeggings::getID(),     9,  11 },
        { WhiteBread::getID(),           -4,  -2 },
        { MelonItem::getID(),            -8,  -4 },
        { Apple::getID(),                -8,  -4 },
        { Cookie::getID(),              -10,  -7 },
        { GlassBlock::getID(),           -5,  -3 },
        { ShelfBlock::getID(),            3,   4 },
        { LeatherChestplate::getID(),     4,   5 },
        { LeatherBoots::getID(),          2,   4 },
        { LeatherHelmet::getID(),         2,   4 },
        { LeatherLeggings::getID(),       2,   4 },
        { Saddle::getID(),                6,   8 },
        { Redstone::getID(),             -4,  -1 },
        { Compass::getID(),              10,  12 },
        { Clock::getID(),                10,  12 },
        { GlowstoneBlock::getID(),       -3,  -1 },
        { CookedPorkchop::getID(),       -7,  -5 },
        { Steak::getID(),                -7,  -5 },
        { CookedChicken::getID(),        -8,  -6 },
        { Arrow::getID(),               -12,  -8 },
    };
    for(unsigned int i = 0; i < sizeof(table) / sizeof(table[0]); i++)
    {
        if(table[i].id == id)
        {
            *lo = table[i].lo;
            *hi = table[i].hi;
            return true;
        }
    }
    return false;
}

static VillageOffer MakeOffer(int buyId, int buyCount, int buy2Id, int buy2Count, int sellId, int sellCount)
{
    VillageOffer o;
    o.buyId = buyId;
    o.buyCount = buyCount;
    o.buy2Id = buy2Id;
    o.buy2Count = (buy2Id >= 0) ? buy2Count : 0;
    o.sellId = sellId;
    o.sellCount = sellCount;
    o.uses = 0;
    o.maxUses = 7;
    return o;
}

// func_146091_a: the villager buys a stack of `id` for one emerald.
static void AddBuyOffer(std::vector<VillageOffer>& list, int id, float chance)
{
    if(RandUnit() >= chance)
        return;
    int lo = 1, hi = 1;
    int count = StockRange(id, &lo, &hi) ? RollRange(lo, hi) : 1;
    list.push_back(MakeOffer(id, count, -1, 0, Emerald::getID(), 1));
}

// func_146089_b: the villager sells `id`.
static void AddSellOffer(std::vector<VillageOffer>& list, int id, float chance)
{
    if(RandUnit() >= chance)
        return;
    int lo = 1, hi = 1;
    int price = SellRange(id, &lo, &hi) ? RollRange(lo, hi) : 1;
    if(price < 0)
        list.push_back(MakeOffer(Emerald::getID(), 1, -1, 0, id, -price));
    else
        list.push_back(MakeOffer(Emerald::getID(), price, -1, 0, id, 1));
}

static bool SameIds(const VillageOffer& a, const VillageOffer& b)
{
    return a.buyId == b.buyId && a.sellId == b.sellId && a.buy2Id == b.buy2Id;
}

// MerchantRecipeList.addToListWithCheck: an offer for the same items is not added twice, but a
// cheaper roll replaces the old one (hasSameItemsAs compares the input counts).
static void AddWithCheck(std::vector<VillageOffer>& offers, const VillageOffer& o)
{
    for(unsigned int i = 0; i < offers.size(); i++)
    {
        if(SameIds(offers[i], o))
        {
            if(o.buyCount < offers[i].buyCount || (o.buy2Id >= 0 && o.buy2Count < offers[i].buy2Count))
                offers[i] = o;
            return;
        }
    }
    offers.push_back(o);
}

void Villager::AddRecipes(int count)
{
    // func_82188_j_: every offer already owned makes the next roll likelier, capped at 0.9 and
    // folded back above it.
    const float bonus = offers.empty() ? 0.0f : sqrtf((float)offers.size()) * 0.2f;
#define ADJ(p) ((p) + bonus > 0.9f ? 0.9f - ((p) + bonus - 0.9f) : (p) + bonus)

    std::vector<VillageOffer> list;
    switch(profession)
    {
    case 0: // Farmer
        AddBuyOffer(list, Wheat::getID(), ADJ(0.9f));
        AddBuyOffer(list, WhiteWoolBlock::getID(), ADJ(0.5f));
        AddBuyOffer(list, RawChicken::getID(), ADJ(0.5f));
        AddSellOffer(list, WhiteBread::getID(), ADJ(0.9f));
        AddSellOffer(list, MelonItem::getID(), ADJ(0.3f));
        AddSellOffer(list, Apple::getID(), ADJ(0.3f));
        AddSellOffer(list, Cookie::getID(), ADJ(0.3f));
        AddSellOffer(list, Scissors::getID(), ADJ(0.3f));
        AddSellOffer(list, FlintAndSteel::getID(), ADJ(0.3f));
        AddSellOffer(list, CookedChicken::getID(), ADJ(0.3f));
        AddSellOffer(list, Arrow::getID(), ADJ(0.5f));
        if(RandUnit() < ADJ(0.5f))
            list.push_back(MakeOffer(Gravel::getID(), 10, Emerald::getID(), 1, Flint::getID(), 4 + rand() % 2));
        break;
    case 1: // Librarian
        AddBuyOffer(list, Paper::getID(), ADJ(0.8f));
        AddBuyOffer(list, Book::getID(), ADJ(0.8f));
        AddSellOffer(list, ShelfBlock::getID(), ADJ(0.8f));
        AddSellOffer(list, GlassBlock::getID(), ADJ(0.2f));
        AddSellOffer(list, Compass::getID(), ADJ(0.2f));
        AddSellOffer(list, Clock::getID(), ADJ(0.2f));
        break;
    case 2: // Priest
        AddSellOffer(list, Redstone::getID(), ADJ(0.4f));
        AddSellOffer(list, GlowstoneBlock::getID(), ADJ(0.3f));
        break;
    case 3: // Smith
        AddBuyOffer(list, Coal::getID(), ADJ(0.7f));
        AddBuyOffer(list, IronBar::getID(), ADJ(0.5f));
        AddBuyOffer(list, GoldenBar::getID(), ADJ(0.5f));
        AddBuyOffer(list, DiamondItem::getID(), ADJ(0.5f));
        AddSellOffer(list, IronSword::getID(), ADJ(0.5f));
        AddSellOffer(list, DiamondSword::getID(), ADJ(0.5f));
        AddSellOffer(list, IronAxe::getID(), ADJ(0.3f));
        AddSellOffer(list, DiamondAxe::getID(), ADJ(0.3f));
        AddSellOffer(list, IronPickaxe::getID(), ADJ(0.5f));
        AddSellOffer(list, DiamondPickaxe::getID(), ADJ(0.5f));
        AddSellOffer(list, IronShovel::getID(), ADJ(0.2f));
        AddSellOffer(list, DiamondShovel::getID(), ADJ(0.2f));
        AddSellOffer(list, IronHoe::getID(), ADJ(0.2f));
        AddSellOffer(list, DiamondHoe::getID(), ADJ(0.2f));
        AddSellOffer(list, IronBoots::getID(), ADJ(0.2f));
        AddSellOffer(list, DiamondBoots::getID(), ADJ(0.2f));
        AddSellOffer(list, IronHelmet::getID(), ADJ(0.2f));
        AddSellOffer(list, DiamondHelmet::getID(), ADJ(0.2f));
        AddSellOffer(list, IronChestplate::getID(), ADJ(0.2f));
        AddSellOffer(list, DiamondChestplate::getID(), ADJ(0.2f));
        AddSellOffer(list, IronLeggings::getID(), ADJ(0.2f));
        AddSellOffer(list, DiamondLeggings::getID(), ADJ(0.2f));
        AddSellOffer(list, ChainmailBoots::getID(), ADJ(0.1f));
        AddSellOffer(list, ChainmailHelmet::getID(), ADJ(0.1f));
        AddSellOffer(list, ChainmailChestplate::getID(), ADJ(0.1f));
        AddSellOffer(list, ChainmailLeggings::getID(), ADJ(0.1f));
        break;
    default: // Butcher
        AddBuyOffer(list, Coal::getID(), ADJ(0.7f));
        AddBuyOffer(list, RawPorkchop::getID(), ADJ(0.5f));
        AddBuyOffer(list, RawBeef::getID(), ADJ(0.5f));
        AddSellOffer(list, Saddle::getID(), ADJ(0.1f));
        AddSellOffer(list, LeatherChestplate::getID(), ADJ(0.3f));
        AddSellOffer(list, LeatherBoots::getID(), ADJ(0.3f));
        AddSellOffer(list, LeatherHelmet::getID(), ADJ(0.3f));
        AddSellOffer(list, LeatherLeggings::getID(), ADJ(0.3f));
        AddSellOffer(list, CookedPorkchop::getID(), ADJ(0.3f));
        AddSellOffer(list, Steak::getID(), ADJ(0.3f));
        break;
    }
#undef ADJ

    if(list.empty())
        AddBuyOffer(list, GoldenBar::getID(), 1.0f);

    for(int i = (int)list.size() - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        VillageOffer t = list[i];
        list[i] = list[j];
        list[j] = t;
    }

    for(int i = 0; i < count && i < (int)list.size(); i++)
        AddWithCheck(offers, list[i]);
}

void Villager::EnsureOffers()
{
    if(offers.empty())
        AddRecipes(1);
}

const VillageOffer* Villager::GetOffer(int index) const
{
    if(index < 0 || index >= (int)offers.size())
        return NULL;
    return &offers[index];
}

bool Villager::CanTrade() const
{
    return killed == false && toDestroy == false && IsBaby() == false;
}

void Villager::SetTrading(bool on)
{
    trading = on;
    if(on)
    {
        hauntingPos = Vector3(0, 0, 0);
        hauntingTimer = 0.0f;
        farmHasTarget = false;
    }
}

int Villager::TryTrade(CraftWorld* world, int index)
{
    if(world == NULL || index < 0 || index >= (int)offers.size())
        return TradeSoldOut;
    VillageOffer& offer = offers[index];
    if(offer.uses >= offer.maxUses)
        return TradeSoldOut;
    if(world->CountItemInInventory(offer.buyId) < offer.buyCount)
        return TradeCannotAfford;
    if(offer.buy2Id >= 0 && world->CountItemInInventory(offer.buy2Id) < offer.buy2Count)
        return TradeCannotAfford;
    // Creative stacks are infinite: paying leaves them at 999, and an item already held needs no room.
    const bool creative = (world->gameModeWorld == 1);
    const bool alreadyInfinite = creative && world->CountItemInInventory(offer.sellId) > 0;
    if(alreadyInfinite == false && world->InventoryRoomFor(offer.sellId) < offer.sellCount)
        return TradeNoRoom;

    if(creative == false)
    {
        world->ConsumeItemsFromInventory(offer.buyId, offer.buyCount);
        if(offer.buy2Id >= 0)
            world->ConsumeItemsFromInventory(offer.buy2Id, offer.buy2Count);
    }
    world->GiveAnyToPlayer(offer.sellId, offer.sellCount);

    // EntityVillager.useRecipe.
    offer.uses += 1;
    if(index == (int)offers.size() - 1)
    {
        refreshTimer = kOfferRefreshDelay;
        needsRefresh = true;
    }
    if(offer.buyId == Emerald::getID())
        wealth += offer.buyCount;
    return TradeDone;
}

void Villager::UpdateOfferRefresh(float dt)
{
    // EntityVillager.updateAITasks: only counts down while nobody is trading.
    if(trading || refreshTimer <= 0.0f)
        return;
    refreshTimer -= dt;
    if(refreshTimer > 0.0f)
        return;
    refreshTimer = 0.0f;
    if(needsRefresh == false)
        return;

    for(unsigned int i = 0; i < offers.size(); i++)
    {
        if(offers[i].uses >= offers[i].maxUses)
            offers[i].maxUses += rand() % 6 + rand() % 6 + 2;
    }
    AddRecipes(1);
    needsRefresh = false;
}

// ---------------------------------------------------------------------------------------------
// AI
// ---------------------------------------------------------------------------------------------

static float WrapAngle(float a)
{
    while(a > PI)  a -= 2.0f * PI;
    while(a < -PI) a += 2.0f * PI;
    return a;
}

static float StepAngle(float current, float target, float rate)
{
    float diff = WrapAngle(target - current);
    if(diff > rate)  diff = rate;
    if(diff < -rate) diff = -rate;
    return current + diff;
}

static int VillagerFeetY(const Villager* v)
{
    return (int)floorf(v->position.y - (1.0f / 16.0f) * 18.0f + 0.05f);
}

// Java villagers open a wooden door instead of walking into it. Closed lowers are 49-52;
// opening adds 4, and the upper half goes from Door9 to Door10.
static bool OpenDoorInFront(Villager* v)
{
    const float reach = 0.8f;
    const int x = (int)floorf(v->position.x + sinf(v->mainAngle) * reach);
    const int z = (int)floorf(v->position.z + cosf(v->mainAngle) * reach);
    const int y = VillagerFeetY(v);
    int lowerY = -1;
    for(int dy = 0; dy <= 1; dy++)
    {
        const int id = v->world->GetBlock(x, y + dy, z);
        if(id >= Door1::getID() && id <= Door4::getID())
            lowerY = y + dy;
    }
    if(lowerY < 0)
        return false;
    v->world->GetBlock(x, lowerY, z) = v->world->GetBlock(x, lowerY, z) + 4;
    if(v->world->GetBlock(x, lowerY + 1, z) == Door9::getID())
        v->world->GetBlock(x, lowerY + 1, z) = Door10::getID();
    v->world->RebuildTransparentMeshChunk(v->world->getChunkId(Vector3((float)x, (float)lowerY, (float)z)));
    return true;
}

static bool WallInFront(const Villager* v)
{
    const float reach = 0.7f;
    const int x = (int)floorf(v->position.x + sinf(v->mainAngle) * reach);
    const int z = (int)floorf(v->position.z + cosf(v->mainAngle) * reach);
    const int y = VillagerFeetY(v);
    return v->world->BlockSolid(x, y, z) && v->world->BlockSolid(x, y + 1, z);
}

// One step along mainAngle. A door is opened. A solid wall turns the villager aside
// and drops the goal, instead of playing the walk cycle into the blocks.
bool Villager::WalkAhead(float dt, float mul)
{
    const Vector3 before = position;
    TryToMove(Vector3(sinf(mainAngle), 0.0f, cosf(mainAngle)), SPD * mul * dt);
    // Sliding along a wall still changes position. Only motion along the facing counts.
    const float moved = (position.x - before.x) * sinf(mainAngle) + (position.z - before.z) * cosf(mainAngle);
    if(moved >= SPD * mul * dt * 0.25f)
    {
        moving = true;
        wanderStuck = 0.0f;
        return true;
    }
    if(OpenDoorInFront(this))
    {
        moving = false;
        return false;
    }
    if(WallInFront(this))
    {
        // One turn, then a short hold, so a task that keeps aiming at the same
        // spot does not spin the villager a fresh right-angle every frame.
        if(wallTurnCooldown <= 0.0f)
        {
            mainAngle += ((rand() & 1) ? 1.6f : -1.6f);
            fleeAngle = mainAngle;
            wallTurnCooldown = 0.45f;
        }
        hauntingPos = Vector3(0, 0, 0);
        hauntingTimer = hauntingTimerMax;
        farmHasTarget = false;
        farmSearchTimer = 1.0f;
        moving = false;
        return false;
    }
    moving = false;
    return false;
}

bool Villager::TakeWanderStep(float dt)
{
    if(hauntingPos.x == 0.0f && hauntingPos.z == 0.0f)
        return true;

    // The step used to walk mainAngle as it already was, so a villager facing down a
    // road marched the whole wander in a straight line and never turned toward the point.
    const float dx = hauntingPos.x - position.x;
    const float dz = hauntingPos.z - position.z;
    const float want = ATAN2_fast(-dx, -dz) + PI;
    const float step = 2.8f * dt;
    mainAngle = StepAngle(mainAngle, want, step > 0.0f ? step : 0.0f);

    if(!WalkAhead(dt, 1.0f))
    {
        wanderStuck += dt;
        if(wanderStuck > 0.55f)
        {
            hauntingPos = Vector3(0, 0, 0);
            wanderStuck = 0.0f;
            hauntingTimer = hauntingTimerMax;
        }
    }
    return true;
}

bool Villager::UpdateAvoidZombies(float dt)
{
    if(fleeTimer > 0.0f)
        fleeTimer -= dt;

    Zombie* nearest = NULL;
    float bestD = kAvoidZombieRange * kAvoidZombieRange;
    for(unsigned int i = 0; i < world->mZombies.size(); i++)
    {
        Zombie* z = world->mZombies[i];
        if(z == NULL || z->killed || z->toDestroy)
            continue;
        const float dx = z->position.x - position.x;
        const float dz = z->position.z - position.z;
        const float d = dx*dx + dz*dz;
        if(d < bestD && fabsf(z->position.y - position.y) < 4.0f)
        {
            bestD = d;
            nearest = z;
        }
    }

    if(nearest == NULL)
    {
        fleeTimer = 0.0f;
        return false;
    }

    // Away from the zombie, re-aimed every 1-2 s like the random flee target Java picks.
    if(fleeTimer <= 0.0f || wanderStuck > 0.55f)
    {
        const float away = ATAN2_fast(nearest->position.x - position.x, nearest->position.z - position.z) + PI;
        fleeAngle = away + ((rand() % 61) - 30) / 180.0f * PI;
        fleeTimer = 1.0f + (rand() % 10) / 10.0f;
        wanderStuck = 0.0f;
    }

    hauntingPos = Vector3(0, 0, 0);
    hauntingTimer = 0.0f;
    farmHasTarget = false;

    mainAngle = StepAngle(mainAngle, fleeAngle, 0.2f);
    WalkAhead(dt, 1.0f);
    return true;
}

bool Villager::FarmSpotWanted(int x, int y, int z)
{
    const int below = world->GetBlock(x, y, z);
    if(below != Soil::getID() && below != WateredSoil::getID())
        return false;
    const int crop = world->GetBlock(x, y + 1, z);
    if(crop == WheatBlock6::getID() || crop == PotatoPlant4::getID() || crop == CarrotPlant4::getID())
        return true;
    return crop == 0 && (seedWheat + seedPotato + seedCarrot) > 0;
}

void Villager::WorkFarmSpot()
{
    const int crop = world->GetBlock(farmX, farmY + 1, farmZ);
    bool changed = false;
    if(crop == WheatBlock6::getID())
    {
        world->GetBlock(farmX, farmY + 1, farmZ) = 0;
        seedWheat += 1 + rand() % 2;
        changed = true;
    }
    else if(crop == PotatoPlant4::getID())
    {
        world->GetBlock(farmX, farmY + 1, farmZ) = 0;
        seedPotato += 1 + rand() % 4;
        changed = true;
    }
    else if(crop == CarrotPlant4::getID())
    {
        world->GetBlock(farmX, farmY + 1, farmZ) = 0;
        seedCarrot += 1 + rand() % 4;
        changed = true;
    }
    else if(crop == 0)
    {
        // Plant whatever it holds the most of.
        if(seedWheat > 0 && seedWheat >= seedPotato && seedWheat >= seedCarrot)
        {
            world->GetBlock(farmX, farmY + 1, farmZ) = WheatBlock1::getID();
            seedWheat--;
            changed = true;
        }
        else if(seedPotato > 0 && seedPotato >= seedCarrot)
        {
            world->GetBlock(farmX, farmY + 1, farmZ) = PotatoPlant1::getID();
            seedPotato--;
            changed = true;
        }
        else if(seedCarrot > 0)
        {
            world->GetBlock(farmX, farmY + 1, farmZ) = CarrotPlant1::getID();
            seedCarrot--;
            changed = true;
        }
    }

    if(seedWheat > 64)  seedWheat = 64;
    if(seedPotato > 64) seedPotato = 64;
    if(seedCarrot > 64) seedCarrot = 64;

    if(changed)
    if(foodWheat > 64)  foodWheat = 64;
        world->RebuildTransparentMeshChunk(world->getChunkId(Vector3(farmX, farmY + 1, farmZ)));
}

bool Villager::UpdateFarming(float dt)
{
    if(profession != 0 || IsBaby() || kicked)
        return false;
    // 1.8 villagers are indoors at night (EntityAIMoveIndoors outranks the harvest task).
    if(world->worldDayTime <= 6 || world->worldDayTime >= 21)
    {
        farmHasTarget = false;
        return false;
    }

    if(farmHasTarget == false)
    {
        farmSearchTimer -= dt;
        if(farmSearchTimer > 0.0f)
            return false;
        farmSearchTimer = 3.0f + (rand() % 20) / 10.0f;

        const int cx = (int)position.x;
        const int cz = (int)position.z;
        const int feet = (int)floorf(position.y - PIXEL*18 + 0.05f);
        int bestD = 1 << 30;
        for(int y = feet - 1; y <= feet + 1; y++)
        {
            if(y < 1 || y >= world->WORLD_HEIGHT - 1)
                continue;
            for(int x = cx - kFarmRange; x <= cx + kFarmRange; x++)
            {
                if(x < 1 || x >= world->worldLimit - 1)
                    continue;
                for(int z = cz - kFarmRange; z <= cz + kFarmRange; z++)
                {
                    if(z < 1 || z >= world->worldLimit - 1)
                        continue;
                    const int d = (x - cx)*(x - cx) + (z - cz)*(z - cz);
                    if(d >= bestD || FarmSpotWanted(x, y, z) == false)
                        continue;
                    bestD = d;
                    farmX = x;
                    farmY = y;
                    farmZ = z;
                    farmHasTarget = true;
                }
            }
        }
        if(farmHasTarget == false)
            return false;
        farmWalkTimer = 0.0f;
    }

    if(FarmSpotWanted(farmX, farmY, farmZ) == false)
    {
        farmHasTarget = false;
        farmSearchTimer = 0.5f;
        return false;
    }

    const float tx = farmX + 0.5f;
    const float tz = farmZ + 0.5f;
    const float dx = tx - position.x;
    const float dz = tz - position.z;
    const float dist = sqrtf(dx*dx + dz*dz);

    hauntingPos = Vector3(0, 0, 0);
    hauntingTimer = 0.0f;

    if(dist <= 1.0f)
    {
        WorkFarmSpot();
        farmHasTarget = false;
        farmSearchTimer = 0.5f;
        moving = false;
        return true;
    }

    farmWalkTimer += dt;
    if(farmWalkTimer > 8.0f)
    {
        farmHasTarget = false;
        return false;
    }

    const float want = ATAN2_fast(-dx, -dz) + PI;
    mainAngle = StepAngle(mainAngle, want, 0.15f);
    WalkAhead(dt, 1.0f);
    return true;
}

// ---------------------------------------------------------------------------------------------
// Breeding. A villager becomes willing after eating 3 bread, 12 carrots or 12 potatoes.
// Farmers craft the bread and throw the surplus to a neighbour who has less. Two willing
// adults then mate, while the village has fewer people than valid doors (one villager per
// door). Nothing here reads a player click. Thrown food is picked up in TakeDroppedFood.
// ---------------------------------------------------------------------------------------------

static const float kBreedCooldown = 300.0f;
static const float kBabyAge = -1200.0f;
static const int kVillageRange = 32;
static const int kShareRange = 8;

static bool ColumnOpenToSky(CraftWorld* w, int x, int y, int z)
{
    int top = y + 40;
    if(top > w->WORLD_HEIGHT)
        top = w->WORLD_HEIGHT;
    for(int yy = y; yy < top; yy++)
    {
        block_t b = w->_GetBlockNoCheck(x, yy, z);
        if(b != 0 && (int)b < (int)w->blockTypes.size() && w->blockTypes[b].solid)
            return false;
    }
    return true;
}

// Closed lower doors are 49-52 (Door1 +Z, Door2 -Z, Door3 +X, Door4 -X). Opening adds 4.
// A door counts when one face sees more sky than the other, which is Java's inside/outside test.
static bool ValidVillageDoor(CraftWorld* w, int x, int y, int z, int id)
{
    if(id >= 53 && id <= 56)
        id -= 4;
    int dx = 0;
    int dz = 0;
    if(id == 49)       dz = 1;
    else if(id == 50)  dz = -1;
    else if(id == 51)  dx = 1;
    else if(id == 52)  dx = -1;
    else return false;

    int front = 0;
    int back = 0;
    for(int i = 1; i <= 5; i++)
    {
        if(ColumnOpenToSky(w, x + dx * i, y, z + dz * i))
            front++;
        if(ColumnOpenToSky(w, x - dx * i, y, z - dz * i))
            back++;
    }
    return front != back;
}

void Villager::AdvanceAge(float dt)
{
    // Babies are aged in MoveForBreeding. Doing it here as well would count the frame twice
    // on the path that also falls through to UpdatePassiveAI.
    if(IsBaby())
        return;
    if(age > 0.0f)
    {
        age -= dt;
        if(age < 0.0f)
            age = 0.0f;
    }
}

static void TakeDroppedFood(Villager* v)
{
    // Thrown bread, wheat, carrots, potatoes and seeds. The player still wins when the
    // item is closer to them, which is a drop at their own feet rather than a throw.
    for(unsigned int i = 0; i < v->world->mDrops.size(); i++)
    {
        Drop* d = v->world->mDrops[i];
        if(d == NULL || d->toDestroy || d->getMe || d->amount <= 0)
            continue;
        int* slot = NULL;
        const int id = d->GetId();
        if(id == Wheat::getID())            slot = &v->foodWheat;
        else if(id == WhiteBread::getID())  slot = &v->foodBread;
        else if(id == Carrot::getID())      slot = &v->seedCarrot;
        else if(id == Potato::getID())      slot = &v->seedPotato;
        else if(id == WheatSeeds::getID())  slot = &v->seedWheat;
        if(slot == NULL || *slot >= 64)
            continue;

        const float dx = d->position.x - v->position.x;
        const float dz = d->position.z - v->position.z;
        if(dx * dx + dz * dz > 2.25f)
            continue;
        if(fabsf(d->position.y - (v->position.y - 1.0f)) > 2.0f)
            continue;
        const float pdx = d->position.x - v->relPlayerPos.x;
        const float pdz = d->position.z - v->relPlayerPos.z;
        if(pdx * pdx + pdz * pdz < dx * dx + dz * dz)
            continue;

        int room = 64 - *slot;
        int take = d->amount < room ? d->amount : room;
        *slot += take;
        d->amount -= take;
        if(d->amount <= 0)
            d->toDestroy = true;
    }
}

void Villager::AdvanceFood(float dt)
{
    if(IsBaby() || killed)
        return;

    TakeDroppedFood(this);

    // 3 wheat -> 1 bread. Farmers are the ones who harvest the wheat.
    if(foodWheat >= 3 && foodBread < 64)
    {
        foodWheat -= 3;
        foodBread++;
    }

    // One meal, once. A later frame must not eat another while they are already willing.
    if(willing == false && age <= 0.0f)
    {
        if(foodBread >= 3)
        {
            foodBread -= 3;
            willing = true;
            SpawnHearts(5);
        }
        else if(seedCarrot >= 12)
        {
            seedCarrot -= 12;
            willing = true;
            SpawnHearts(5);
        }
        else if(seedPotato >= 12)
        {
            seedPotato -= 12;
            willing = true;
            SpawnHearts(5);
        }
    }

    shareTimer -= dt;
    if(shareTimer > 0.0f)
        return;
    shareTimer = 4.0f;

    // Keep a mating portion. Only the extra is handed to a neighbour who is still short.
    int giveBread = foodBread > 3 ? foodBread - 3 : 0;
    int giveCarrot = seedCarrot > 12 ? seedCarrot - 12 : 0;
    int givePotato = seedPotato > 12 ? seedPotato - 12 : 0;
    if(giveBread > 4)  giveBread = 4;
    if(giveCarrot > 8) giveCarrot = 8;
    if(givePotato > 8) givePotato = 8;
    if(giveBread == 0 && giveCarrot == 0 && givePotato == 0)
        return;

    Villager* best = NULL;
    float bestD = (float)(kShareRange * kShareRange);
    for(unsigned int i = 0; i < world->mVillagers.size(); i++)
    {
        Villager* o = world->mVillagers[i];
        if(o == NULL || o == this || o->killed || o->toDestroy || o->IsBaby() || o->willing)
            continue;
        bool wants = false;
        if(giveBread > 0 && o->foodBread < 3)
            wants = true;
        if(giveCarrot > 0 && o->seedCarrot < 12)
            wants = true;
        if(givePotato > 0 && o->seedPotato < 12)
            wants = true;
        if(wants == false)
            continue;
        float dx = o->position.x - position.x;
        float dz = o->position.z - position.z;
        float d = dx * dx + dz * dz;
        if(d < bestD && fabsf(o->position.y - position.y) < 4.0f)
        {
            bestD = d;
            best = o;
        }
    }
    if(best == NULL)
        return;

    if(giveBread > 0 && best->foodBread < 3)
    {
        int n = giveBread;
        if(best->foodBread + n > 64)
            n = 64 - best->foodBread;
        if(n > 0)
        {
            foodBread -= n;
            best->foodBread += n;
        }
    }
    else if(giveCarrot > 0 && best->seedCarrot < 12)
    {
        int n = giveCarrot;
        if(best->seedCarrot + n > 64)
            n = 64 - best->seedCarrot;
        if(n > 0)
        {
            seedCarrot -= n;
            best->seedCarrot += n;
        }
    }
    else if(givePotato > 0 && best->seedPotato < 12)
    {
        int n = givePotato;
        if(best->seedPotato + n > 64)
            n = 64 - best->seedPotato;
        if(n > 0)
        {
            seedPotato -= n;
            best->seedPotato += n;
        }
    }
}

void Villager::CountVillageRoom(CraftWorld* world, float x, float y, float z, int* doors, int* people, int* cap)
{
    int doorCount = 0;
    int pop = 0;
    if(world != NULL)
    {
        const int cx = (int)x;
        const int cz = (int)z;
        const int feet = (int)floorf(y - 1.0f);
        for(int yy = feet - 2; yy <= feet + 3; yy++)
        {
            if(yy < 1 || yy >= world->WORLD_HEIGHT - 1)
                continue;
            for(int xx = cx - kVillageRange; xx <= cx + kVillageRange; xx++)
            {
                if(xx < 1 || xx >= world->worldLimit - 1)
                    continue;
                for(int zz = cz - kVillageRange; zz <= cz + kVillageRange; zz++)
                {
                    if(zz < 1 || zz >= world->worldLimit - 1)
                        continue;
                    const int id = world->_GetBlockNoCheck(xx, yy, zz);
                    if(id < 49 || id > 56)
                        continue;
                    if(ValidVillageDoor(world, xx, yy, zz, id))
                        doorCount++;
                }
            }
        }
        for(unsigned int i = 0; i < world->mVillagers.size(); i++)
        {
            Villager* o = world->mVillagers[i];
            if(o == NULL || o->killed || o->toDestroy)
                continue;
            float dx = o->position.x - x;
            float dz = o->position.z - z;
            if(dx * dx + dz * dz <= (float)(kVillageRange * kVillageRange) && fabsf(o->position.y - y) < 8.0f)
                pop++;
        }
    }
    if(doors)  *doors = doorCount;
    if(people) *people = pop;
    // One villager per valid door. floor(doors * 0.35) is full on every generated
    // village here (more residents than a third of the doors), so a fed pair never
    // got past the willing puff of hearts.
    if(cap)    *cap = doorCount;
}

bool Villager::VillageHasRoom()
{
    // One scan serves every villager standing in the same square, refreshed every few seconds.
    // Doing it per villager per frame would walk the same doors dozens of times.
    static unsigned int cachedUs = 0;
    static int cachedX = 0;
    static int cachedZ = 0;
    static int cachedDoors = 0;
    static int cachedPeople = 0;
    static int cachedCap = 0;
    static CraftWorld* cachedWorld = NULL;

    const int cx = (int)position.x;
    const int cz = (int)position.z;
    const unsigned int nowUs = sceKernelGetSystemTimeLow();
    const bool fresh = cachedWorld == world && (unsigned int)(nowUs - cachedUs) < 5000000u &&
                       (cx - cachedX) * (cx - cachedX) + (cz - cachedZ) * (cz - cachedZ) < 16 * 16;
    if(fresh == false)
    {
        cachedWorld = world;
        cachedUs = nowUs;
        cachedX = cx;
        cachedZ = cz;
        CountVillageRoom(world, position.x, position.y, position.z, &cachedDoors, &cachedPeople, &cachedCap);
#if MC_DEBUG_MODE
        static bool logged = false;
        if(logged == false)
        {
            logged = true;
            int prof[5] = { 0, 0, 0, 0, 0 };
            for(unsigned int i = 0; i < world->mVillagers.size(); i++)
            {
                Villager* o = world->mVillagers[i];
                if(o == NULL || o->killed || o->toDestroy)
                    continue;
                int p = o->GetProfession();
                if(p < 0) p = 0;
                if(p > 4) p = 4;
                prof[p]++;
            }
            MC_DEBUG_LOG("village room live doors=%d cap=%d people=%d room=%s alive farmer=%d librarian=%d priest=%d smith=%d butcher=%d\n",
                         cachedDoors, cachedCap, cachedPeople, (cachedPeople < cachedCap) ? "yes" : "no",
                         prof[0], prof[1], prof[2], prof[3], prof[4]);
        }
#endif
    }
    return cachedPeople < cachedCap;
}

Villager* Villager::NearestAdult(float range, bool willingOnly)
{
    Villager* best = NULL;
    float bestD = range * range;
    for(unsigned int i = 0; i < world->mVillagers.size(); i++)
    {
        Villager* o = world->mVillagers[i];
        if(o == NULL || o == this || o->killed || o->toDestroy || o->IsBaby())
            continue;
        if(willingOnly && o->willing == false)
            continue;
        float dx = o->position.x - position.x;
        float dz = o->position.z - position.z;
        float d = dx * dx + dz * dz;
        if(d < bestD && fabsf(o->position.y - position.y) < 3.0f)
        {
            bestD = d;
            best = o;
        }
    }
    return best;
}

bool Villager::MoveForBreeding(float dt)
{
    if(IsBaby())
    {
        float a = age + dt;
        SetAge(a >= 0.0f ? 0.0f : a);
        Villager* parent = NearestAdult(8.0f, false);
        if(parent == NULL)
        {
            UpdateWander(dt);
            return true;
        }
        const float dx = parent->position.x - position.x;
        const float dz = parent->position.z - position.z;
        const float dist = sqrtf(dx * dx + dz * dz);
        if(dist > 3.0f)
        {
            hauntingPos = Vector3(0, 0, 0);
            hauntingTimer = 0.0f;
            const float want = ATAN2_fast(-dx, -dz) + PI;
            mainAngle = StepAngle(mainAngle, want, 0.12f);
            WalkAhead(dt, 1.1f);
        }
        else
            moving = false;
        return true;
    }

    if(willing == false || age > 0.0f)
    {
        breedTimer = 0.0f;
        return false;
    }

    // Willing, but the houses are full: keep the meal and go back to whatever they were doing.
    if(VillageHasRoom() == false)
    {
        breedTimer = 0.0f;
        return false;
    }

    // Across the village, not only an arm's length away. A willing neighbour on the
    // next road still counts, and the hearts stay up for the whole walk over.
    Villager* mate = NearestAdult((float)kVillageRange, true);
    if(mate == NULL)
    {
        breedTimer = 0.0f;
        return false;
    }

    const float dx = mate->position.x - position.x;
    const float dz = mate->position.z - position.z;
    const float dist = sqrtf(dx * dx + dz * dz);
    hauntingPos = Vector3(0, 0, 0);
    hauntingTimer = 0.0f;
    const float want = ATAN2_fast(-dx, -dz) + PI;
    mainAngle = StepAngle(mainAngle, want, 0.1f);
    if(dist > 1.2f)
        WalkAhead(dt, 1.0f);
    else
        moving = false;

    heartTimer -= dt;
    if(heartTimer <= 0.0f)
    {
        SpawnHearts(1);
        heartTimer = 0.6f;
    }

    if(dist < 3.0f)
    {
        breedTimer += dt;
        if(breedTimer >= 3.0f)
        {
            breedTimer = 0.0f;
            mate->breedTimer = 0.0f;
            if(world->CanSpawnPassive() && VillageHasRoom())
            {
                const float bx = (position.x + mate->position.x) * 0.5f;
                const float bz = (position.z + mate->position.z) * 0.5f;
                world->SpawnVillager(bx, position.y + 0.3f, bz);
                if(world->mVillagers.empty() == false)
                    world->mVillagers.back()->SetAge(kBabyAge);
#if MC_DEBUG_MODE
                MC_DEBUG_LOG("village baby at %.0f,%.0f,%.0f villagers=%d\n",
                             bx, position.y + 0.3f, bz, (int)world->mVillagers.size());
#endif
                willing = false;
                mate->willing = false;
                age = kBreedCooldown;
                mate->age = kBreedCooldown;
                SpawnHearts(7);
                mate->SpawnHearts(7);
            }
#if MC_DEBUG_MODE
            else
            {
                static int blocked = 0;
                if(blocked < 4)
                {
                    blocked++;
                    MC_DEBUG_LOG("village breed blocked passive=%d room=%d\n",
                                 world->CanSpawnPassive() ? 1 : 0, VillageHasRoom() ? 1 : 0);
                }
            }
#endif
        }
    }
    return true;
}

void Villager::BindProfessionTexture()
{
    int slot = TextureHelper::villagerFarmerTexture;
    if(profession == 1)
        slot = TextureHelper::villagerLibrarianTexture;
    else if(profession == 2)
        slot = TextureHelper::villagerPriestTexture;
    else if(profession == 3)
        slot = TextureHelper::villagerSmithTexture;
    else if(profession == 4)
        slot = TextureHelper::villagerButcherTexture;
    mainTexture = TextureHelper::Instance()->GetTexture(slot);
}

void Villager::BoxCollision()
{
    for(int x = 0; x < (int)world->mVillagers.size(); x++)
    {
        Villager *Other = world->mVillagers[x];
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

void Villager::TakeDamage(float damage, float power, float dt)
{
    ApplyKickDamage(damage, power, dt, 1, &animLegAngleT);
}

void Villager::TakeDamageFromPointExplosion(float damage, float power, float dt, Vector3 point)
{
    explosionPos = point;
    ApplyKickDamage(damage, power, dt, 2, NULL);
}

void Villager::Update(CraftWorld *myWorld, Vector3 playerPos, float dt)
{
    if(!BeginMobUpdate(myWorld, playerPos, dt))
        return;

    UpdateDeathPose(dt);

    if(toDestroy == false)
    {
        BoundingBox playerHitBox = BoundingBox(Vector3(playerPos.x - 0.35f,playerPos.y - 1.65f,playerPos.z - 0.35f),Vector3(playerPos.x + 0.35f,playerPos.y + 0.2f,playerPos.z + 0.35f));

        if(fastDistanceToPlayer < world->mainOptions.horizontalViewDistance*14+5)
        {
            freezedTimer = 0.0f;
            if(CheckJustKilled())
            {
                trading = false;
                SetCollideBox(Vector3(PIXEL*4,PIXEL*12,PIXEL*4),Vector3(PIXEL*4,PIXEL*12,PIXEL*4));
                return;
            }

            UpdateBBox();
            UpdateMobTimers(dt, playerHitBox);
            UpdateOfferRefresh(dt);

            // 1.7.3 task order: trade (1) and avoid zombies (1), then the 1.8 harvest task, then
            AdvanceAge(dt);
            if(killed == false && trading == false)
                AdvanceFood(dt);

            // 1.7.3 task order: trade (1) and avoid zombies (1), then mating (1.8, above the
            // harvest), then the harvest, then WatchClosest2 at 3 blocks, then wander. Nothing
            // here panics: EntityVillager has no EntityAIPanic in 1.7.3.
            if(wallTurnCooldown > 0.0f)
                wallTurnCooldown -= dt;

            bool staring = false;
            if(killed || kicked || poseLock)
            {
                moving = false;
            }
            else if(trading)
            {
                moving = false;
                hauntingPos = Vector3(0, 0, 0);
                staring = true;
            }
            else if(UpdateAvoidZombies(dt))
            {
            }
            else if(MoveForBreeding(dt))
            {
            }
            else if(UpdateFarming(dt))
            {
            }
            else if(world->HP > 0 && distanceToPlayer < kStareRange)
            {
                moving = false;
                hauntingPos = Vector3(0, 0, 0);
                hauntingTimer = 0.0f;
                staring = true;
            }
            else
            {
                UpdatePassiveAI(dt, handItemId, (Villager*)NULL, (Villager*)NULL, NULL);
            }

            // Stare keeps the watch timer topped up; otherwise WatchClosest(EntityLiving, 8) glances.
            if(staring)
                watchLookTimer = 1.0f;
            UpdateWatchPlayer(dt, &headAngleY, &headAngleX, staring ? 16.0f : 8.0f);

            if(kicked == true || moving == true)
            {
                checkCollisionTimer += dt;
                if(checkCollisionTimer >= 0.1f)
                {
                    BoxCollision();
                    checkCollisionTimer = 0.0f;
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

void Villager::Render(Frustum &camFrustum, float dt)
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
                sceGumRotateX(deathAngle);
            else
                sceGumRotateX(0.0f);

            if(IsBaby())
            {
                // BabyVillagerModel is already the small rig. Its feet sit at -24px in model
                // space, and that point has to land on the collider bottom.
                ScePspFVector3 lift = {0, 24.0f * PIXEL - colliderD.y, 0};
                sceGumTranslate(&lift);
            }
            else
            {
                ScePspFVector3 neck = {0, VILLAGER_NECK, 0};
                sceGumTranslate(&neck);
            }

            updateLightTimer += dt;
            if(updateLightTimer > 0.25f)
            {
                updateLightTimer = 0.0f;
                myLight = world->BlockFinalLight(position.x,position.y+1,position.z);
            }

            if((damaged == true && damagedTimer > 0.25f) || killed == true)
                sceGuColor(GU_COLOR(0.8f,0.1,0.1,1.0f));
            else
                sceGuColor(GU_COLOR(myLight,myLight,myLight,1.0f));

            int skin = mainTexture;
            if(IsBaby())
                skin = TextureHelper::Instance()->GetTexture(TextureHelper::villagerBabyTexture);
            TextureManager::Instance()->SetTextureModeulate(skin);

            // The robe overlay's top face is mostly transparent so the neck shows through it. Same
            // state as Skeleton2::Render: alpha test at 0 discards those texels instead of drawing
            // them black, and culling off lets the far faces show through the gaps.
            sceGuEnable(GU_TEXTURE_2D);
            sceGuEnable(GU_DEPTH_TEST);
            sceGuAlphaFunc(GU_GREATER, 0.0f, 0xff);
            sceGuEnable(GU_ALPHA_TEST);
            sceGuDisable(GU_BLEND);
            sceGuDisable(GU_CULL_FACE);

            if(IsBaby())
            {
                // Body and the folded arms are in model space. The head turns about its own pivot,
                // which is 16px below the model origin (java y = 16, mesh y up).
                sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 72, 0, world->villagerBabyBodyVertices);
                sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 108, 0, world->villagerBabyArmsVertices);

                sceGumPushMatrix();
                {
                    ScePspFVector3 headPivot = {0, -16.0f * PIXEL, 0};
                    sceGumTranslate(&headPivot);
                }
                sceGumRotateY(headAngleY);
                sceGumRotateZ(headAngleX);
                sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 144, 0, world->villagerBabyHeadVertices);
                sceGumPopMatrix();

                const float legY = -21.5f * PIXEL;
                ScePspFVector3 pivots[2] = {{0, legY, -PIXEL}, {0, legY, PIXEL}};
                TexturesPSPVertex* legs[2] = {world->villagerBabyLegRVertices, world->villagerBabyLegLVertices};
                for(int side = 0; side < 2; side++)
                {
                    sceGumPushMatrix();
                    sceGumTranslate(&pivots[side]);
                    sceGumRotateZ(side == 0 ? (rLegAngle - animLegAngle) : (lLegAngle + animLegAngle));
                    sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, legs[side]);
                    sceGumPopMatrix();
                }
            }
            else
            {
            sceGumPushMatrix();
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 72, 0, world->villagerBodyVertices);
            sceGumPopMatrix();

            sceGumPushMatrix();
            sceGumRotateY(headAngleY);
            sceGumRotateZ(headAngleX);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 72, 0, world->villagerHeadVertices);
            sceGumPopMatrix();

            // 1.7.3 bjf.setRotationAngles: arms.rotationPoint = (0, 3, -1), rotateAngleX = -0.75.
            // That is the clasped-in-front rest pose. mesh = (-z, -y, x), and vanilla X maps to
            // -RotateZ (same remap Spider2 documents), so the point is (1, -3, 0) and the fold is +0.75.
            sceGumPushMatrix();
            {
                ScePspFVector3 locArms = {PIXEL*1, -PIXEL*3, 0};
                sceGumTranslate(&locArms);
            }
            sceGumRotateZ(0.75f);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 108, 0, world->villagerArmsVertices);
            sceGumPopMatrix();

            for(int side = 0; side < 2; side++)
            {
                ScePspFVector3 locLeg = {0,-PIXEL*12, side == 0 ? -PIXEL*2 : PIXEL*2};
                sceGumPushMatrix();
                sceGumTranslate(&locLeg);
                sceGumRotateZ(side == 0 ? (rLegAngle - animLegAngle) : (lLegAngle + animLegAngle));
                sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 36, 0, world->villagerLegVertices);
                sceGumPopMatrix();
            }
            }

            sceGuDisable(GU_DEPTH_TEST);
            sceGuDisable(GU_TEXTURE_2D);
            sceGuDisable(GU_ALPHA_TEST);
            sceGuEnable(GU_CULL_FACE);
            sceGuColor(0xFFFFFFFF);

            sceGumPopMatrix();

            RenderFire();
        }
    }
}
