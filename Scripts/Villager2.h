#ifndef VILLAGER_H_
#define VILLAGER_H_

#include <Aurora/Graphics/Vertex.h>
#include <Aurora/Graphics/RenderManager.h>
#include <pspmath.h>
#include <psptypes.h>
#include <Aurora/Math/Frustum.h>

#include <Aurora/Math/BoundingBox.h>
#include "LameMob.h"
#include "Blocks.h"
#include "CraftWorld2.h"
#include <vector>

class CraftWorld;

// One 1.7.3 MerchantRecipe. buy2Id is -1 for the single-input offers (every one except the
// farmer's gravel + emerald -> flint).
struct VillageOffer
{
    int buyId;
    int buyCount;
    int buy2Id;
    int buy2Count;
    int sellId;
    int sellCount;
    int uses;
    int maxUses;
};

class Villager : public LameMob
{
public:

    Villager(Vector3 position1, int number1);
    ~Villager();

    void BoxCollision();
    void Update(CraftWorld *myWorld, Vector3 playerPos, float dt);
    void Render(Frustum &camFrustum, float dt);
    void TakeDamage(float damage, float power, float dt);
    void TakeDamageFromPointExplosion(float damage, float power, float dt, Vector3 point);

    void SetProfession(int profession);
    int GetProfession() const { return profession; }
    const char* ProfessionName() const;

    enum TradeResult { TradeDone = 0, TradeSoldOut, TradeCannotAfford, TradeNoRoom };

    // EntityVillager.getRecipes: the first customer rolls one offer.
    void EnsureOffers();
    int OfferCount() const { return (int)offers.size(); }
    const VillageOffer* GetOffer(int index) const;
    int TryTrade(CraftWorld* world, int index);
    bool CanTrade() const;

    // Doors and living villagers within the village radius of a point. cap is one
    // villager per valid door. The old 35% limit left a generated village already
    // full (a logged one had 12 doors, a cap of 4 and 8 people), so feeding them
    // flashed hearts and never started a mating.
    static void CountVillageRoom(CraftWorld* world, float x, float y, float z, int* doors, int* people, int* cap);

    // EntityVillager.setCustomer. While set the villager stands still and watches the customer,
    // and new offers wait until it is cleared.
    void SetTrading(bool on);
    bool IsTrading() const { return trading; }

    // Save blob access. Offers are the whole trade state; wealth and the pending unlock ride along.
    std::vector<VillageOffer>& Offers() { return offers; }
    int wealth;
    float refreshTimer;
    bool needsRefresh;

    // 1.8 farmer stock (seeds come from its own harvests). Carrots and potatoes are the
    // crop and the seed, so those two counts are also the food used for breeding.
    int seedWheat;
    int seedPotato;
    int seedCarrot;
    // Wheat items and the bread a farmer crafts from them. Separate from seedWheat, which is
    // what gets planted. Breeding consumes 3 bread, or 12 carrots, or 12 potatoes.
    int foodWheat;
    int foodBread;
    // Set once the food above has been eaten. Cleared when a baby is born, then age stays
    // positive for the five-minute cooldown.
    bool willing;

    bool rotate1;
    int handItemId;

private:

    int profession;
    std::vector<VillageOffer> offers;
    bool trading;
    int lastCommand;
    float rLegAngle;
    float lLegAngle;

    float headAngleY;
    float headAngleX;

    float animLegAngle;
    float animLegAngleT;

    float fleeTimer;
    float fleeAngle;

    bool farmHasTarget;
    int farmX, farmY, farmZ;
    float farmSearchTimer;
    float farmWalkTimer;
    float wallTurnCooldown;

    void BindProfessionTexture();
    void AddRecipes(int count);
    void UpdateOfferRefresh(float dt);
    bool UpdateAvoidZombies(float dt);
    bool WalkAhead(float dt, float mul);
    bool TakeWanderStep(float dt);
    bool UpdateFarming(float dt);
    bool FarmSpotWanted(int x, int y, int z);
    void WorkFarmSpot();

    // 1.8 village breeding. Farmers share surplus, and a thrown stack of food can be picked up.
    void AdvanceAge(float dt);
    void AdvanceFood(float dt);
    bool MoveForBreeding(float dt);
    bool VillageHasRoom();
    Villager* NearestAdult(float range, bool willingOnly);

    float shareTimer;
};

#endif
