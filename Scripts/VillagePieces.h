#ifndef VILLAGE_PIECES_H
#define VILLAGE_PIECES_H

class CraftWorld;
class WorldGenerator;

// 1.7.3 MapGenVillage + StructureVillagePieces, ported from the client jar
// (tools/vanilla-village). Local-only: strip-villagers.py drops this from public cuts.
namespace VillageGen
{
    bool ColumnTouchesVillage(CraftWorld *world, WorldGenerator *gen, int cx, int cz);
    void TryPlaceVillage(CraftWorld *world, WorldGenerator *gen, int cx, int cz);
    void ForcePlaceAt(CraftWorld *world, WorldGenerator *gen, int wx, int wz);
}

#endif
