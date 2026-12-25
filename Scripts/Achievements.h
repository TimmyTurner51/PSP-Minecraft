#ifndef ACHIEVEMENTS_H_
#define ACHIEVEMENTS_H_

// Global unlocks derived from per-world Statistics counters. Layout of Stats matches
// CraftWorld::Statistics / StateMenu::Statistics so a world save can merge without
// inventing a second counters schema.

namespace Achievements
{

enum Id
{
	TakingInventory = 0,
	GettingWood,
	Benchmarking,
	HotTopic,
	TimeToFarm,
	BakeBread,
	GettingAnUpgrade,
	DeliciousFish,
	WhenPigsFly,
	AdventuringTime,
	LocalBrewery,   // locked until tracked
	OnARail,        // locked until tracked
	Count
};

// Same field order/size as CraftWorld::Statistics.
struct Stats
{
	unsigned short blockPlaced;
	unsigned short blockDestroyed;
	unsigned short daysInGame;
	unsigned short minutesPlayed;
	unsigned short itemsCrafted;
	unsigned short itemsSmelted;
	unsigned short jumps;
	unsigned short dies;
	unsigned short foodEaten;
	unsigned short badlyFalls;
	unsigned short blocksWalked;
	unsigned short treesGrowned;
	unsigned short cropsGrowned;
	unsigned short soilPlowed;
	unsigned short timeInWater;
	unsigned short timeInAir;
	unsigned short damageRecieved;
};

struct Entry
{
	const char* name;
	const char* description;
	bool trackable; // false = always locked until a future counter exists
};

void Load();
void Save();
// ORs new unlocks from world stats and writes the file if anything changed.
void UpdateFromStatistics(const Stats& stats);

int EntryCount();
const Entry& GetEntry(int id);
bool IsUnlocked(int id);

// Unlock one achievement now and write the file. The counters in Stats can only say "something
// was crafted", not "a furnace was crafted", so the specific achievements are awarded at the
// moment the thing happens instead of being guessed from totals when a world is saved.
void Award(int id);
// Call with the id of every stack taken out of a crafting output.
void OnCrafted(int itemOrBlockId);

// Unlocks announce themselves in-game. Award() queues the id; the HUD drains the queue one entry
// at a time. Returns false when nothing is waiting.
bool TakeToast(int& id);
// Awards the counter-driven ones (Time to Farm, When Pigs Fly, Adventuring Time) the moment the
// counters cross, instead of only when a world is saved. Cheap enough to call every frame.
void CheckLive(const Stats& stats);
// Cell index into title/achievement_icons.png (26x26, 9 columns).
int IconIndex(int id);

unsigned int UnlockedMask();

} // namespace Achievements

#endif
