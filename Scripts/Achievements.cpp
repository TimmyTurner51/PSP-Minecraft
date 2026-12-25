#include "Achievements.h"

#include <stdio.h>
#include <string.h>
#include "Blocks.h"
#include "Items.h"

namespace Achievements
{

static const char* kFilePath = "Save/achievements.dat";
static const unsigned int kMagic = 0x41434856; // 'ACHV'
static const unsigned int kVersion = 1;

static unsigned int sUnlocked = 0;
static bool sLoaded = false;

static const int kToastMax = 6;
static int sToastQueue[kToastMax];
static int sToastCount = 0;

static const Entry kEntries[Count] =
{
	{ "Taking Inventory", "Press L + R to open your inventory.", true },
	{ "Getting Wood", "Attack a tree until a block of wood pops out.", true },
	{ "Benchmarking", "Craft a workbench with four blocks of planks.", true },
	{ "Hot Topic", "Construct a furnace out of eight cobblestone blocks.", true },
	{ "Time to Farm!", "Use a hoe on dirt or grass until it becomes farmland.", true },
	{ "Bake Bread", "Craft bread from wheat, then eat it.", true },
	{ "Getting an Upgrade", "Construct a better pickaxe.", true },
	{ "Delicious Fish", "Catch and cook a fish, then eat it.", false },
	{ "When Pigs Fly", "Fly a pig off a cliff (or take a hard fall yourself).", true },
	{ "Adventuring Time", "Discover and explore enough of the world.", true },
	{ "Local Brewery", "Brew a potion.", false },
	{ "On A Rail", "Travel by minecart for a long distance.", false },
};

// title/achievement_icons.png is generated in entry order by tools/make-achievement-icons.py
// (8 cells per row, 32x32 each), so an achievement's icon cell is simply its id.
//
// The PS3 sheet this used to sample (tools/_ref_ps3_lce/achievement/icons.png) is a smooth
// gradient rather than an icon grid, which is why the menu showed rainbow noise next to every
// entry. The replacement is built from real art we already ship: isometric cubes off
// terrain.png for the block achievements, the item's own sprite off items.png for the rest,
// and hand-authored sprites for fish, potion and minecart, none of which exist in this build.
static const int kIconIndex[Count] =
{
	0,  // Taking Inventory   - chest
	1,  // Getting Wood       - oak log
	2,  // Benchmarking       - crafting table
	3,  // Hot Topic          - furnace
	4,  // Time to Farm       - hoe
	5,  // Bake Bread         - bread
	6,  // Getting an Upgrade - stone pickaxe
	7,  // Delicious Fish     - fish
	8,  // When Pigs Fly      - saddle
	9,  // Adventuring Time   - compass
	10, // Local Brewery      - potion
	11, // On A Rail          - minecart
};

static unsigned int ComputeUnlocks(const Stats& s)
{
	unsigned int mask = 0;

	// Taking Inventory — any real play session.
	if(s.minutesPlayed >= 1 || s.blocksWalked >= 1 || s.jumps >= 1)
		mask |= (1u << TakingInventory);


	if(s.soilPlowed >= 1)
		mask |= (1u << TimeToFarm);

	// Benchmarking, Hot Topic, Getting an Upgrade and Bake Bread are awarded by Award()/OnCrafted()
	// when they actually happen. They used to be inferred here from "crafted anything", "smelted
	// anything" and "ate anything", so crafting a single stick unlocked Benchmarking, and the
	// smelt counter was never incremented so Hot Topic could not be earned at all.
	// Delicious Fish needs fishing, which this build does not have.
	if(s.badlyFalls >= 1)
		mask |= (1u << WhenPigsFly);

	if(s.daysInGame >= 3 || s.minutesPlayed >= 30 || s.blocksWalked >= 500)
		mask |= (1u << AdventuringTime);

	return mask;
}

void Load()
{
	sLoaded = true;
	sUnlocked = 0;

	FILE* f = fopen(kFilePath, "rb");
	if(f == NULL)
		return;

	unsigned int magic = 0;
	unsigned int version = 0;
	unsigned int mask = 0;
	if(fread(&magic, sizeof(magic), 1, f) == 1 &&
	   fread(&version, sizeof(version), 1, f) == 1 &&
	   fread(&mask, sizeof(mask), 1, f) == 1 &&
	   magic == kMagic && version == kVersion)
	{
		sUnlocked = mask;
	}
	fclose(f);
}

void Save()
{
	if(!sLoaded)
		Load();

	FILE* f = fopen(kFilePath, "wb");
	if(f == NULL)
		return;

	fwrite(&kMagic, sizeof(kMagic), 1, f);
	fwrite(&kVersion, sizeof(kVersion), 1, f);
	fwrite(&sUnlocked, sizeof(sUnlocked), 1, f);
	fclose(f);
}

void UpdateFromStatistics(const Stats& stats)
{
	if(!sLoaded)
		Load();

	unsigned int next = sUnlocked | ComputeUnlocks(stats);
	if(next != sUnlocked)
	{
		sUnlocked = next;
		Save();
	}
}

int EntryCount()
{
	return (int)Count;
}

const Entry& GetEntry(int id)
{
	if(id < 0 || id >= Count)
		return kEntries[0];
	return kEntries[id];
}

void Award(int id)
{
	if(id < 0 || id >= Count || !kEntries[id].trackable)
		return;
	if(!sLoaded)
		Load();
	const unsigned int bit = (1u << id);
	if((sUnlocked & bit) != 0)
		return;
	sUnlocked |= bit;
	Save();
	if(sToastCount < kToastMax)
		sToastQueue[sToastCount++] = id;
}

bool TakeToast(int& id)
{
	if(sToastCount <= 0)
		return false;
	id = sToastQueue[0];
	for(int i = 1; i < sToastCount; i++)
		sToastQueue[i - 1] = sToastQueue[i];
	sToastCount--;
	return true;
}

void CheckLive(const Stats& s)
{
	if(s.soilPlowed >= 1)
		Award(TimeToFarm);
	if(s.badlyFalls >= 1)
		Award(WhenPigsFly);
	if(s.daysInGame >= 3 || s.minutesPlayed >= 30 || s.blocksWalked >= 500)
		Award(AdventuringTime);
}

void OnCrafted(int id)
{
	if(id < 0)
		return;
	if(id == CraftingTable::getID())
		Award(Benchmarking);
	else if(id == FurnaceOff::getID())
		Award(HotTopic);
	else if(id == StonePickaxe::getID() || id == IronPickaxe::getID() || id == DiamondPickaxe::getID())
		Award(GettingAnUpgrade);
}
bool IsUnlocked(int id)
{
	if(!sLoaded)
		Load();
	if(id < 0 || id >= Count)
		return false;
	if(!kEntries[id].trackable)
		return false;
	return (sUnlocked & (1u << id)) != 0;
}

unsigned int UnlockedMask()
{
	if(!sLoaded)
		Load();
	return sUnlocked;
}

int IconIndex(int id)
{
	if(id < 0 || id >= Count)
		return 0;
	return kIconIndex[id];
}

} // namespace Achievements
