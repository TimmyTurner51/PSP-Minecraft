#ifndef CRAFT_RECIPES_H_
#define CRAFT_RECIPES_H_

class CraftWorld;

// Shape recipes the crafting switch cannot express, because that switch keys on the sum of the
// grid. `slots` is 4 (the inventory grid) or 9 (the table), row-major, and an empty cell is -1.
// Returns false when this grid is not one of those recipes, so the existing switch still runs.
bool MatchSurvivalRecipe(const short* slots, int slotCount, int* outId, int* outAmount, int* outStacked);

// One of the twelve discs, chosen the way a skeleton's arrow does when it kills a creeper.
void DropRandomMusicDisc(CraftWorld* world, float x, float y, float z);

#endif
