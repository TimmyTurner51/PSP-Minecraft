#include "ChunkColumn.h"
#include <string.h>
#include <pspthreadman.h>

namespace
{
    // Recycling pool for 12 KB ChunkSections.
    // Instead of flat 84 KB column allocations that fragmented the PSP heap into unusable holes,
    // every section is a uniform 12 KB slab. Keeping a small pool avoids malloc churn during
    // streaming while still returning memory to HeapFreeKB when TrimPool() runs under pressure.
    const int kPoolMax = 8;
    ChunkSection* gPool[kPoolMax];
    int gPoolCount = 0;
    SceUID gPoolSema = -1;

    void PoolLock()
    {
        if(gPoolSema < 0)
            gPoolSema = sceKernelCreateSema("secpool", 0, 1, 1, 0);
        if(gPoolSema >= 0)
            sceKernelWaitSema(gPoolSema, 1, 0);
    }

    void PoolUnlock()
    {
        if(gPoolSema >= 0)
            sceKernelSignalSema(gPoolSema, 1);
    }

    ChunkSection* AllocSection()
    {
        ChunkSection* s = 0;
        PoolLock();
        if(gPoolCount > 0)
            s = gPool[--gPoolCount];
        PoolUnlock();
        if(!s)
            s = new ChunkSection();
        memset(s, 0, sizeof(ChunkSection));
        return s;
    }

    void FreeSection(ChunkSection* s)
    {
        if(!s)
            return;
        bool pooled = false;
        PoolLock();
        if(gPoolCount < kPoolMax)
        {
            gPool[gPoolCount++] = s;
            pooled = true;
        }
        PoolUnlock();
        if(!pooled)
            delete s;
    }

    bool SectionIsAllZero(const ChunkSection* s)
    {
        const unsigned int* p = (const unsigned int*)s;
        const unsigned int words = (unsigned int)(sizeof(ChunkSection) / sizeof(unsigned int));
        for(unsigned int i = 0; i < words; i++)
        {
            if(p[i] != 0u)
                return false;
        }
        return true;
    }
}

ChunkColumn::ChunkColumn(int createCx, int createCz, int createChunkSize, int createHeight)
{
    cx = createCx;
    cz = createCz;
    chunkSize = createChunkSize;
    height = createHeight;
    sectionCount = (height + 15) >> 4;
    if(sectionCount > kMaxSections)
        sectionCount = kMaxSections;
    if(sectionCount < 0)
        sectionCount = 0;
    generated = false;
    fileGenVersion = 0;
    surfaceReady = false;
    decorated = false;
    surfaceY = 0;
    surfaceMinY = 0;
    surfaceKnown = false;
    hashNext = 0;

    for(int i = 0; i < kMaxSections; i++)
    {
        meshId[i] = -1;
        meshState[i] = kSecMeshUnbuilt;
        sections[i] = 0;
    }
}

ChunkColumn::~ChunkColumn()
{
    for(int i = 0; i < kMaxSections; i++)
    {
        if(sections[i])
        {
            FreeSection(sections[i]);
            sections[i] = 0;
        }
    }
}

ChunkSection* ChunkColumn::EnsureSection(int sy)
{
    if((unsigned)sy >= (unsigned)sectionCount)
        return 0;
    if(!sections[sy])
    {
        sections[sy] = AllocSection();
        meshState[sy] = kSecMeshUnbuilt;
    }
    return sections[sy];
}

void ChunkColumn::EnsureAllSections()
{
    for(int sy = 0; sy < sectionCount; sy++)
    {
        if(!sections[sy])
            sections[sy] = AllocSection();
    }
}

void ChunkColumn::CompactEmptySections()
{
    for(int sy = 0; sy < sectionCount; sy++)
    {
        if(sections[sy] && SectionIsAllZero(sections[sy]))
        {
            FreeSection(sections[sy]);
            sections[sy] = 0;
        }
    }
}

int ChunkColumn::AllocatedBytes() const
{
    int bytes = 0;
    for(int sy = 0; sy < sectionCount; sy++)
    {
        if(sections[sy])
            bytes += (int)sizeof(ChunkSection);
    }
    return bytes;
}

int ChunkColumn::TrimPool(int keep)
{
    if(keep < 0)
        keep = 0;
    int freed = 0;
    PoolLock();
    while(gPoolCount > keep)
    {
        gPoolCount--;
        delete gPool[gPoolCount];
        gPool[gPoolCount] = 0;
        freed += (int)sizeof(ChunkSection);
    }
    PoolUnlock();
    return freed;
}

int ChunkColumn::Volume() const
{
    return chunkSize * height * chunkSize;
}
