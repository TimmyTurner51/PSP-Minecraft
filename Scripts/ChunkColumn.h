#ifndef CHUNKCOLUMN_H
#define CHUNKCOLUMN_H

#include "BaseBlock.h"

inline int ChunkFloorDiv(int a, int b)
{
    if(b <= 0)
        return 0;
    int q = a / b;
    int r = a % b;
    if(r != 0 && a < 0)
        --q;
    return q;
}

// Terrain generation version. 1 is every generator before the climate/biome rework (and every
// column file written by one: the LHC2 format carries no version, so 1 is assumed). The current
// generator stamps 7. A newly generated column next to a resident older-version column blends
// its heights toward that column's edge, so old terrain meets new without a wall.
const int kTerrainGenVersion = 7;

// One 16x16x16 sub-section of a ChunkColumn (12 KB).
// Indexing is lx | (ly << 4) | (lz << 8) so:
//   * Zero multiplies (pure shifts/masks on MIPS).
//   * Each (lz, section) slice of 256 cells (ly=0..15, lx=0..15) is contiguous and matches
//     the exact LHC2/LHC3 on-disk column layout (lx + y*16 + lz*16*height).
//   * A NULL ChunkSection* in ChunkColumn::sections[sy] represents 4,096 cells of air (block=0)
//     with full skylight (settings=0), saving 12 KB per empty section and enabling O(1) skips.
struct ChunkSection
{
    block_t blocks[4096];
    block_settings_t settings[4096];
};

class ChunkColumn
{
public:
    static const int kMaxSections = 16;
    static const int kSectionCells = 4096;

    int cx;
    int cz;
    // Which generator produced this terrain: kTerrainGenVersion once generated here, the file's
    // version when read from the card, 0 while unknown.
    int fileGenVersion;
    int height;
    int chunkSize;
    int sectionCount;
    bool generated;
    // Terrain (and the water on it) exists. Caves and trees may still be running. The mesher may build
    // the surface sections from here; it leaves the deeper ones until `generated`.
    bool surfaceReady;
    // DecorateColumn has run (trees, grass, village pieces). Set at surface so a parked
    // cave job cannot leave a bare dirt column forever.
    bool decorated;
    // The ground's band: surfaceY is the y of the column's highest ground cell, surfaceMinY of its
    // lowest. Set by the generator when the terrain rows land, or scanned from the blocks for a
    // column read from a file (CraftWorld::EnsureSurfaceBand). surfaceKnown says which has happened.
    int surfaceY;
    int surfaceMinY;
    bool surfaceKnown;
    enum SectionMeshState
    {
        kSecMeshUnbuilt = 0,
        kSecMeshClean = 1,
        kSecMeshDirty = 2
    };

    ChunkColumn* hashNext;
    int meshId[16];
    unsigned char meshState[16];
    ChunkSection* sections[kMaxSections];

    ChunkColumn(int createCx, int createCz, int createChunkSize, int createHeight);
    ~ChunkColumn();

    static inline int SectionIndex(int lx, int ly, int lz)
    {
        return lx | (ly << 4) | (lz << 8);
    }

    ChunkSection* EnsureSection(int sy);
    void EnsureAllSections();
    void CompactEmptySections();
    int AllocatedBytes() const;

    inline block_t GetBlock(int lx, int y, int lz) const
    {
        const int sy = y >> 4;
        if((unsigned)sy >= (unsigned)sectionCount)
            return 0;
        const ChunkSection* s = sections[sy];
        return s ? s->blocks[SectionIndex(lx, y & 15, lz)] : 0;
    }

    inline block_settings_t GetSettings(int lx, int y, int lz) const
    {
        const int sy = y >> 4;
        if((unsigned)sy >= (unsigned)sectionCount)
            return 0;
        const ChunkSection* s = sections[sy];
        return s ? s->settings[SectionIndex(lx, y & 15, lz)] : 0;
    }

    inline void SetBlock(int lx, int y, int lz, block_t b)
    {
        const int sy = y >> 4;
        if((unsigned)sy >= (unsigned)sectionCount)
            return;
        ChunkSection* s = sections[sy];
        if(!s)
        {
            if(b == 0)
                return;
            s = EnsureSection(sy);
            if(!s)
                return;
        }
        s->blocks[SectionIndex(lx, y & 15, lz)] = b;
    }

    inline void SetSettings(int lx, int y, int lz, block_settings_t val)
    {
        const int sy = y >> 4;
        if((unsigned)sy >= (unsigned)sectionCount)
            return;
        ChunkSection* s = sections[sy];
        if(!s)
        {
            if(val == 0)
                return;
            s = EnsureSection(sy);
            if(!s)
                return;
        }
        s->settings[SectionIndex(lx, y & 15, lz)] = val;
    }

    inline block_t& BlockRef(int lx, int y, int lz)
    {
        ChunkSection* s = EnsureSection(y >> 4);
        return s->blocks[SectionIndex(lx, y & 15, lz)];
    }

    inline block_settings_t& SettingsRef(int lx, int y, int lz)
    {
        ChunkSection* s = EnsureSection(y >> 4);
        return s->settings[SectionIndex(lx, y & 15, lz)];
    }

    int Volume() const;

    /// Frees recycled sections until at most `keep` remain; returns the bytes given back to the heap.
    static int TrimPool(int keep);
};

#endif
