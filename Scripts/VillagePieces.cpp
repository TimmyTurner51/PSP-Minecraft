#include "VillagePieces.h"
#include "CraftWorld2.h"
#include "WorldGenerator.h"
#include "DebugConfig.h"
#include "Chest2.h"
#include "Furnace2.h"
#include "Villager2.h"

#include <vector>

// 1.7.3 StructureVillagePieces + MapGenVillage. Fill boxes, weights, and professions
// match tools/vanilla-village/*.javap.txt from the 1.7.3 client jar.

enum PieceKind
{
    PK_WELL = 0,
    PK_PATH,
    PK_TORCH,
    PK_HOUSE4,
    PK_WOODHUT,
    PK_HOUSE1,
    PK_HOUSE3,
    PK_HALL,
    PK_CHURCH,
    PK_HOUSE2,
    PK_FIELD1,
    PK_FIELD2
};

struct JavaRand
{
    unsigned long long seed;

    void setSeed(unsigned long long s)
    {
        seed = (s ^ 0x5DEECE66DLL) & ((1LL << 48) - 1);
    }

    int next(int bits)
    {
        seed = (seed * 0x5DEECE66DLL + 0xBLL) & ((1LL << 48) - 1);
        return (int)(seed >> (48 - bits));
    }

    int nextInt(int n)
    {
        if(n <= 0)
            return 0;
        if((n & -n) == n)
            return (int)(((long long)n * next(31)) >> 31);
        int bits, val;
        do
        {
            bits = next(31);
            val = bits % n;
        } while(bits - val + (n - 1) < 0);
        return val;
    }

    bool nextBool()
    {
        return next(1) != 0;
    }
};

static int RandRange(JavaRand &r, int a, int b)
{
    if(b < a)
        return a;
    return a + r.nextInt(b - a + 1);
}

struct Box
{
    int minX, minY, minZ, maxX, maxY, maxZ;

    bool Intersects(const Box &o) const
    {
        return minX <= o.maxX && maxX >= o.minX &&
               minY <= o.maxY && maxY >= o.minY &&
               minZ <= o.maxZ && maxZ >= o.minZ;
    }

    void Offset(int dx, int dy, int dz)
    {
        minX += dx; maxX += dx;
        minY += dy; maxY += dy;
        minZ += dz; maxZ += dz;
    }

    int SizeX() const { return maxX - minX + 1; }
    int SizeZ() const { return maxZ - minZ + 1; }
};

static Box AddBox(int x, int y, int z, int xOff, int yOff, int zOff, int xSize, int ySize, int zSize, int facing)
{
    Box b;
    switch(facing)
    {
    case 0:
        b.minX = x + xOff; b.minY = y + yOff; b.minZ = z + zOff;
        b.maxX = x + xSize - 1 + xOff; b.maxY = y + ySize - 1 + yOff; b.maxZ = z + zSize - 1 + zOff;
        break;
    case 1:
        b.minX = x - zSize + 1 + zOff; b.minY = y + yOff; b.minZ = z + xOff;
        b.maxX = x + zOff; b.maxY = y + ySize - 1 + yOff; b.maxZ = z + xSize - 1 + xOff;
        break;
    case 2:
        b.minX = x + xOff; b.minY = y + yOff; b.minZ = z - zSize + 1 + zOff;
        b.maxX = x + xSize - 1 + xOff; b.maxY = y + ySize - 1 + yOff; b.maxZ = z + zOff;
        break;
    default:
        b.minX = x + zOff; b.minY = y + yOff; b.minZ = z + xOff;
        b.maxX = x + zSize - 1 + zOff; b.maxY = y + ySize - 1 + yOff; b.maxZ = z + xSize - 1 + xOff;
        break;
    }
    return b;
}

struct Piece
{
    PieceKind kind;
    Box box;
    int facing;
    int groundY;
    int length;
    bool flagA;
    bool flagB;
    int extra;
    int type;
};

struct Weight
{
    PieceKind kind;
    int weight;
    int placed;
    int limit;
};

struct VillageBuild
{
    CraftWorld *world;
    WorldGenerator *gen;
    JavaRand rng;
    bool desert;
    std::vector<Piece> pieces;
    std::vector<int> pendingBuild;
    std::vector<int> pendingRoad;
    std::vector<Weight> weights;
    int lastKind;
    int terrainType;
};

static int BAir() { return 0; }
static int BCobble() { return CobbleStone::getID(); }
static int BPlanks() { return OakPlanks::getID(); }
static int BLog() { return WoodBlock::getID(); }
static int BGravel() { return Gravel::getID(); }
static int BSand() { return SandStone::getID(); }
static int BWater() { return WaterBlock::getID(); }
static int BLava() { return Lava::getID(); }
static int BGlass() { return GlassPanel::getID(); }
static int BFence() { return WoodenFence::getID(); }
static int BSoil() { return WateredSoil::getID(); }
static int BDirt() { return DirtBlock::getID(); }
static int BIron() { return IronBars::getID(); }
static int BFurnace() { return FurnaceOff::getID(); }
static int BChest() { return ChestBlock3::getID(); }
static int BBlackWool() { return BlackWoolBlock::getID(); }

// Latch toward local -Z (into the smith from the back wall).
static int ChestFacingIntoRoom(int facing)
{
    if(facing == 0) return ChestBlock3::getID();
    if(facing == 1) return ChestBlock2::getID();
    if(facing == 2) return ChestBlock4::getID();
    return ChestBlock1::getID();
}
static int BSlab() { return Slab::getID(); }
static int BDoubleSlab() { return DoubleSlab::getID(); }

static int BShelf() { return ShelfBlock::getID(); }

static int Remap(const VillageBuild &v, int id)
{
    if(!v.desert)
        return id;
    if(id == BLog() || id == BCobble() || id == BPlanks() || id == BGravel())
        return BSand();
    return id;
}

// StructureComponent.getMetadataWithOffset for stairs (1.7.3 / 1.7.10).
// Vanilla stair meta: 0 east, 1 west, 2 south, 3 north.
static int MetaStair(int facing, int meta)
{
    meta &= 3;
    if(facing == 0)
    {
        if(meta == 2) return 3;
        if(meta == 3) return 2;
    }
    else if(facing == 1)
    {
        if(meta == 0) return 2;
        if(meta == 1) return 3;
        if(meta == 2) return 0;
        if(meta == 3) return 1;
    }
    else if(facing == 3)
    {
        if(meta == 0) return 2;
        if(meta == 1) return 3;
        if(meta == 2) return 1;
        if(meta == 3) return 0;
    }
    return meta;
}

static int MetaDoor(int facing, int meta)
{
    meta &= 3;
    if(facing == 0)
    {
        if(meta == 0) return 2;
        if(meta == 2) return 0;
    }
    else if(facing == 1)
    {
        if(meta == 2) return 1;
        if(meta == 0) return 3;
    }
    else if(facing == 3)
    {
        if(meta == 1) return 3;
        if(meta == 3) return 1;
    }
    return meta;
}

// This game's Stair1 faces south, Stair2 north, Stair3 east, Stair4 west
// (same mapping the player uses when looking +Z / -Z / +X / -X).
static int StairIdFromMeta(int south, int north, int east, int west, int meta)
{
    meta &= 3;
    if(meta == 0) return east;
    if(meta == 1) return west;
    if(meta == 2) return south;
    return north;
}

static int StairWood(const VillageBuild &v, const Piece &p, int meta)
{
    meta = MetaStair(p.facing, meta);
    if(v.desert)
        return StairIdFromMeta(SandStoneStair1::getID(), SandStoneStair2::getID(),
                               SandStoneStair3::getID(), SandStoneStair4::getID(), meta);
    return StairIdFromMeta(WoodenStair1::getID(), WoodenStair2::getID(),
                           WoodenStair3::getID(), WoodenStair4::getID(), meta);
}

static int StairCobble(const VillageBuild &v, const Piece &p, int meta)
{
    meta = MetaStair(p.facing, meta);
    if(v.desert)
        return StairIdFromMeta(SandStoneStair1::getID(), SandStoneStair2::getID(),
                               SandStoneStair3::getID(), SandStoneStair4::getID(), meta);
    return StairIdFromMeta(CobbleStair1::getID(), CobbleStair2::getID(),
                           CobbleStair3::getID(), CobbleStair4::getID(), meta);
}

// Vanilla wooden door facing: 0 west, 1 north, 2 east, 3 south.
// Player looking south (+Z) places Door1, north Door2, east Door3, west Door4.
static int DoorLowerFromMeta(int meta)
{
    meta &= 3;
    if(meta == 0) return Door4::getID();
    if(meta == 1) return Door2::getID();
    if(meta == 2) return Door3::getID();
    return Door1::getID();
}

static int LadderFromMeta(int meta)
{
    // Vanilla canPlace: 2 needs solid +Z, 3 -Z, 4 +X, 5 -X.
    // Ladder4/3/2/1 are the matching wall planes in this game.
    if(meta == 2) return Ladder4::getID();
    if(meta == 3) return Ladder3::getID();
    if(meta == 4) return Ladder2::getID();
    return Ladder1::getID();
}

static int MetaLadder(int facing, int meta)
{
    // 1.7.10 StructureComponent.getMetadataWithOffset for ladder/vine/sign.
    if(facing == 0)
    {
        if(meta == 2) return 3;
        if(meta == 3) return 2;
        return meta;
    }
    if(facing == 1)
    {
        if(meta == 2) return 4;
        if(meta == 3) return 5;
        if(meta == 4) return 2;
        if(meta == 5) return 3;
        return meta;
    }
    if(facing == 3)
    {
        if(meta == 2) return 5;
        if(meta == 3) return 4;
        if(meta == 4) return 2;
        if(meta == 5) return 3;
        return meta;
    }
    return meta;
}

static bool IsPlant(int id)
{
    return id == TallGrass::getID() || id == Fern::getID() ||
           id == Flower1::getID() || id == Flower2::getID() ||
           id == Snow2::getID() || id == OakSapling::getID() ||
           id == SpruceSapling::getID() || id == BirchSapling::getID() ||
           id == DrySapling::getID() ||
           (id >= WheatBlock1::getID() && id <= WheatBlock6::getID()) ||
           (id >= CarrotPlant1::getID() && id <= CarrotPlant4::getID()) ||
           (id >= PotatoPlant1::getID() && id <= PotatoPlant4::getID());
}

static int OX(const Piece &p, int x, int z)
{
    switch(p.facing)
    {
    case 1: return p.box.maxX - z;
    case 3: return p.box.minX + z;
    default: return p.box.minX + x;
    }
}

static int OY(const Piece &p, int y)
{
    return p.box.minY + y;
}

static int OZ(const Piece &p, int x, int z)
{
    switch(p.facing)
    {
    case 0: return p.box.minZ + z;
    case 2: return p.box.maxZ - z;
    default: return p.box.minZ + x;
    }
}

static bool InWorld(CraftWorld *w, int x, int y, int z)
{
    if(!w)
        return false;
    return x >= 0 && z >= 0 && y >= 0 && x < w->worldLimit && z < w->worldLimit && y < w->WORLD_HEIGHT;
}

// A village is laid out in one go, when the first column within reach of its start is decorated,
// but it spans columns that are not built yet. A write into a missing column used to land in the
// world's throwaway sink, and one into a column still being generated was buried by its terrain
// pass, so houses were cut off along column lines. Writes to those columns are now held per column
// and replayed once the column has its terrain (ColumnArrived). Reads there see the bare terrain
// the generator will put down, plus whatever this village has already written.
struct PendingVillager
{
    float x, y, z;
    int profession;
};

struct PendingColumn
{
    int cx, cz, dim;
    bool applied;
    // lx | lz << 4 | y << 8 | id << 16
    std::vector<unsigned int> writes;
    std::vector<unsigned int> torches;
    std::vector<Chest*> chests;
    std::vector<Furnace*> furnaces;
    std::vector<PendingVillager> villagers;
};

static std::vector<PendingColumn*> sPending;
static WorldGenerator *sGen = 0;
static int sCurCX = -100000;
static int sCurCZ = -100000;
// The village was already placed in an earlier session: only columns that have never been built are
// written, so a column the player has since changed is left alone.
static bool sResume = false;

static const int kOverlayCap = 16384;
static unsigned int *sOvKey = 0;
static block_t *sOvVal = 0;
static int sOvUsed = 0;

static int ColumnSize(CraftWorld *w)
{
    return (w->CHUNK_SIZE > 0) ? w->CHUNK_SIZE : 16;
}

static int WaterLine(CraftWorld *w)
{
    int water = w->waterLevel;
    if(water < 8)
        water = 58;
    return water;
}

static bool IsCurrentColumn(int cx, int cz)
{
    return cx == sCurCX && cz == sCurCZ;
}

static bool ColumnReady(CraftWorld *w, int x, int z)
{
    int cs = ColumnSize(w);
    int cx = x / cs;
    int cz = z / cs;
    ChunkColumn *col = w->FindColumn(cx, cz);
    if(!col)
        return false;
    if(col->generated || IsCurrentColumn(cx, cz))
        return true;
    // The spawn region has all of its terrain down before any of it is decorated.
    return w->spawnGenClip && x >= w->genMinX && x < w->genMaxX && z >= w->genMinZ && z < w->genMaxZ;
}

static int sHX = -1, sHZ = -1, sHH = 0, sHDesert = 0;

static int SynthHeight(CraftWorld *w, int x, int z)
{
    if(x != sHX || z != sHZ)
    {
        sHX = x;
        sHZ = z;
        sHH = sGen ? sGen->SurfaceHeightAt(x, z, w->worldType, w->WORLD_HEIGHT) : 64;
        sHDesert = -1;
    }
    return sHH;
}

static int SynthBlock(CraftWorld *w, int x, int y, int z)
{
    int h = SynthHeight(w, x, z);
    int water = WaterLine(w);
    if(y > h)
        return (y <= water) ? WaterBlock::getID() : 0;
    if(y < 3)
        return bedrock::getID();
    if(h - y >= 4)
        return RockBlock::getID();
    if(sHDesert < 0)
        sHDesert = (sGen && sGen->BiomeAt(x, z, w->worldType) == WorldGenerator::BIOME_DESERT) ? 1 : 0;
    if(sHDesert || h < water)
        return SandBlock::getID();
    return (y == h) ? GrassBlock::getID() : DirtBlock::getID();
}

static unsigned int OverlayKey(int x, int y, int z)
{
    return (unsigned int)x | ((unsigned int)z << 12) | ((unsigned int)y << 24);
}

static void OverlayBegin()
{
    sOvKey = new unsigned int[kOverlayCap];
    sOvVal = new block_t[kOverlayCap];
    for(int i = 0; i < kOverlayCap; i++)
        sOvKey[i] = 0xFFFFFFFFu;
    sOvUsed = 0;
}

static void OverlayEnd()
{
    delete[] sOvKey;
    delete[] sOvVal;
    sOvKey = 0;
    sOvVal = 0;
    sOvUsed = 0;
}

static int OverlaySlot(unsigned int key)
{
    unsigned int h = key * 2654435761u;
    int i = (int)(h >> 18) & (kOverlayCap - 1);
    while(sOvKey[i] != 0xFFFFFFFFu && sOvKey[i] != key)
        i = (i + 1) & (kOverlayCap - 1);
    return i;
}

static bool OverlayGet(int x, int y, int z, int &id)
{
    if(!sOvKey)
        return false;
    int i = OverlaySlot(OverlayKey(x, y, z));
    if(sOvKey[i] == 0xFFFFFFFFu)
        return false;
    id = sOvVal[i];
    return true;
}

static void OverlayPut(int x, int y, int z, int id)
{
    if(!sOvKey)
        return;
    unsigned int key = OverlayKey(x, y, z);
    int i = OverlaySlot(key);
    if(sOvKey[i] == 0xFFFFFFFFu)
    {
        // Past three quarters full the probes get long; later reads fall back to bare terrain.
        if(sOvUsed >= kOverlayCap * 3 / 4)
            return;
        sOvKey[i] = key;
        sOvUsed++;
    }
    sOvVal[i] = (block_t)id;
}

static PendingColumn *PendingFor(CraftWorld *w, int cx, int cz, bool create)
{
    for(unsigned i = 0; i < sPending.size(); i++)
    {
        PendingColumn *p = sPending[i];
        if(p->cx == cx && p->cz == cz && p->dim == w->dimension)
            return p;
    }
    if(!create)
        return 0;
    PendingColumn *p = new PendingColumn();
    p->cx = cx;
    p->cz = cz;
    p->dim = w->dimension;
    p->applied = false;
    sPending.push_back(p);
    return p;
}

static void FreePending(PendingColumn *p)
{
    for(unsigned i = 0; i < p->chests.size(); i++)
        delete p->chests[i];
    for(unsigned i = 0; i < p->furnaces.size(); i++)
        delete p->furnaces[i];
    delete p;
}

static void DropAllPending()
{
    for(unsigned i = 0; i < sPending.size(); i++)
        FreePending(sPending[i]);
    sPending.clear();
    std::vector<PendingColumn*>().swap(sPending);
}

enum WriteMode { WriteNow, WriteLater, WriteSkip };

static WriteMode ModeAt(CraftWorld *w, int x, int z)
{
    int cs = ColumnSize(w);
    int cx = x / cs;
    int cz = z / cs;
    bool ready = ColumnReady(w, x, z);
    if(sResume && !IsCurrentColumn(cx, cz))
    {
        if(ready || w->ColumnFileMayExist(cx, cz))
            return WriteSkip;
    }
    return ready ? WriteNow : WriteLater;
}

static unsigned int PackWrite(CraftWorld *w, int x, int y, int z, int id)
{
    int cs = ColumnSize(w);
    return (unsigned int)(x % cs) | ((unsigned int)(z % cs) << 4) | ((unsigned int)y << 8) | ((unsigned int)id << 16);
}

static int VGet(CraftWorld *w, int x, int y, int z)
{
    if(!InWorld(w, x, y, z))
        return 0;
    if(ColumnReady(w, x, z))
        return w->GetBlock(x, y, z);
    int id;
    if(OverlayGet(x, y, z, id))
        return id;
    return SynthBlock(w, x, y, z);
}

static bool VSolid(CraftWorld *w, int x, int y, int z)
{
    if(!InWorld(w, x, y, z))
        return false;
    if(ColumnReady(w, x, z))
        return w->BlockSolid(x, y, z);
    int b = VGet(w, x, y, z);
    return b != 0 && b != WaterBlock::getID() && !w->BlockIsLava(b) && !IsPlant(b);
}

// A torch mount is a full block. Glass panes and iron bars are blockModel 10: they count as
// solid, and they are what the village windows are made of, so a torch must not use them.
static bool VTorchMount(CraftWorld *w, int x, int y, int z)
{
    int b = VGet(w, x, y, z);
    if(b <= 0 || b >= (int)w->blockTypes.size())
        return false;
    if(w->blockTypes[b].blockModel == 10)
        return false;
    if(b == GlassBlock::getID())
        return false;
    return VSolid(w, x, y, z);
}

static int TopSolid(CraftWorld *w, int x, int z)
{
    if(!w)
        return -1;
    bool ready = ColumnReady(w, x, z);
    int h = ready ? 0 : SynthHeight(w, x, z);
    for(int y = w->WORLD_HEIGHT - 1; y >= 1; y--)
    {
        if(!InWorld(w, x, y, z))
            continue;
        int b;
        if(ready)
            b = w->GetBlock(x, y, z);
        else if(!OverlayGet(x, y, z, b))
        {
            if(y > h)
                continue;
            return y;
        }
        if(b == 0 || IsPlant(b) || b == WaterBlock::getID())
            continue;
        return y;
    }
    return -1;
}

static void Set(VillageBuild &v, int x, int y, int z, int id)
{
    if(!InWorld(v.world, x, y, z))
        return;
    WriteMode m = ModeAt(v.world, x, z);
    if(m == WriteSkip)
        return;
    if(m == WriteNow)
    {
        v.world->GetBlock(x, y, z) = (block_t)id;
        return;
    }
    int cs = ColumnSize(v.world);
    PendingColumn *p = PendingFor(v.world, x / cs, z / cs, true);
    p->writes.push_back(PackWrite(v.world, x, y, z, id));
    OverlayPut(x, y, z, id);
}

static void ColumnArrivedApply(PendingColumn *p, ChunkColumn *col)
{
    for(unsigned i = 0; i < p->writes.size(); i++)
    {
        unsigned int e = p->writes[i];
        int lx = (int)(e & 15u);
        int lz = (int)((e >> 4) & 15u);
        int y = (int)((e >> 8) & 255u);
        if(y >= col->height)
            continue;
        col->SetBlock(lx, y, lz, (block_t)(e >> 16));
    }
}

static bool ChestAt(CraftWorld *w, int x, int y, int z)
{
    for(unsigned i = 0; i < w->mChests.size(); i++)
        if(w->mChests[i]->chestX == x && w->mChests[i]->chestY == y && w->mChests[i]->chestZ == z)
            return true;
    return false;
}

static bool FurnaceAt(CraftWorld *w, int x, int y, int z)
{
    for(unsigned i = 0; i < w->mFurnaces.size(); i++)
        if(w->mFurnaces[i]->furnaceX == x && w->mFurnaces[i]->furnaceY == y && w->mFurnaces[i]->furnaceZ == z)
            return true;
    return false;
}

static bool VillagerNear(CraftWorld *world, float x, float y, float z);
static void EndWorldSession();

static void ColumnArrived(CraftWorld *w, ChunkColumn *col, int stage)
{
    if(stage == CraftWorld::kWorldGone)
    {
        DropAllPending();
        EndWorldSession();
        return;
    }
    if(!w || !col)
        return;
    PendingColumn *p = PendingFor(w, col->cx, col->cz, false);
    if(!p)
        return;
    if(stage == CraftWorld::kColumnTerrain)
    {
        ColumnArrivedApply(p, col);
        p->applied = true;
        return;
    }
    if(!p->applied)
        ColumnArrivedApply(p, col);

    int cs = ColumnSize(w);
    int x0 = p->cx * cs;
    int z0 = p->cz * cs;
    for(unsigned i = 0; i < p->torches.size(); i++)
    {
        unsigned int e = p->torches[i];
        w->SetLigtSourcePosition(x0 + (int)(e & 15u), (int)((e >> 8) & 255u), z0 + (int)((e >> 4) & 15u), Torch::getID());
    }
    for(unsigned i = 0; i < p->chests.size(); i++)
    {
        Chest *c = p->chests[i];
        if(ChestAt(w, c->chestX, c->chestY, c->chestZ))
            delete c;
        else
            w->mChests.push_back(c);
    }
    p->chests.clear();
    for(unsigned i = 0; i < p->furnaces.size(); i++)
    {
        Furnace *f = p->furnaces[i];
        if(FurnaceAt(w, f->furnaceX, f->furnaceY, f->furnaceZ))
            delete f;
        else
            w->mFurnaces.push_back(f);
    }
    p->furnaces.clear();
    for(unsigned i = 0; i < p->villagers.size(); i++)
    {
        const PendingVillager &pv = p->villagers[i];
        if(VillagerNear(w, pv.x, pv.y, pv.z))
            continue;
        w->SpawnVillager(pv.x, pv.y, pv.z);
        if(!w->mVillagers.empty())
            w->mVillagers.back()->SetProfession(pv.profession);
    }

    w->DirtyColumnMeshes(col);

    for(unsigned i = 0; i < sPending.size(); i++)
    {
        if(sPending[i] == p)
        {
            sPending.erase(sPending.begin() + i);
            break;
        }
    }
    FreePending(p);
}

static void Place(VillageBuild &v, const Piece &p, int id, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    Set(v, wx, wy, wz, Remap(v, id));
}

static void PlaceRaw(VillageBuild &v, const Piece &p, int id, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    Set(v, wx, wy, wz, id);
}

static int GetAt(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    if(!InWorld(v.world, wx, wy, wz))
        return 0;
    return VGet(v.world, wx, wy, wz);
}

static void Fill(VillageBuild &v, const Piece &p, int x0, int y0, int z0, int x1, int y1, int z1, int outer, int inner)
{
    int o = Remap(v, outer);
    int i = Remap(v, inner);
    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++)
            for(int z = z0; z <= z1; z++)
            {
                bool edge = (x == x0 || x == x1 || y == y0 || y == y1 || z == z0 || z == z1);
                PlaceRaw(v, p, edge ? o : i, x, y, z);
            }
}

static void FillSolid(VillageBuild &v, const Piece &p, int x0, int y0, int z0, int x1, int y1, int z1, int id)
{
    int b = Remap(v, id);
    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++)
            for(int z = z0; z <= z1; z++)
                PlaceRaw(v, p, b, x, y, z);
}

static void FillAir(VillageBuild &v, const Piece &p, int x0, int y0, int z0, int x1, int y1, int z1)
{
    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++)
            for(int z = z0; z <= z1; z++)
                PlaceRaw(v, p, 0, x, y, z);
}

static void PlaceDoor(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    // Closed leaf on the street side of the front wall. Vanilla door meta 1
    // (north) does not line up with Door1-4 for every coordBaseMode.
    int lower = Door3::getID();
    if(p.facing == 0)
        lower = Door1::getID();
    else if(p.facing == 1)
        lower = Door4::getID();
    else if(p.facing == 2)
        lower = Door2::getID();
    PlaceRaw(v, p, lower, x, y, z);
    PlaceRaw(v, p, Door9::getID(), x, y + 1, z);
}

static void PlaceTorch(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    if(!InWorld(v.world, wx, wy, wz))
        return;
    // Panes, bars and glass report solid, and a torch will mount on the first one of those it
    // finds. The library's front window is two blocks tall, so the torch beside it was hanging
    // on the pane. A mount has to be a full block.
    int face = 0;
    if(VTorchMount(v.world, wx - 1, wy, wz))
        face = 1;
    else if(VTorchMount(v.world, wx + 1, wy, wz))
        face = 2;
    else if(VTorchMount(v.world, wx, wy, wz - 1))
        face = 3;
    else if(VTorchMount(v.world, wx, wy, wz + 1))
        face = 4;
    else if(!VTorchMount(v.world, wx, wy - 1, wz))
        return;
    WriteMode m = ModeAt(v.world, wx, wz);
    Set(v, wx, wy, wz, CraftWorld::TorchBlockFromFace(face));
    if(m == WriteNow)
        v.world->SetLigtSourcePosition(wx, wy, wz, Torch::getID());
    else if(m == WriteLater)
    {
        int cs = ColumnSize(v.world);
        PendingFor(v.world, wx / cs, wz / cs, true)->torches.push_back(PackWrite(v.world, wx, wy, wz, 0));
    }
}

static void PlaceFurnace(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    if(!InWorld(v.world, wx, wy, wz))
        return;
    WriteMode m = ModeAt(v.world, wx, wz);
    if(m == WriteSkip)
        return;
    Set(v, wx, wy, wz, BFurnace());
    Furnace *f = new Furnace(wx, wy, wz);
    f->SetSide(0);
    if(m == WriteNow)
    {
        if(FurnaceAt(v.world, wx, wy, wz))
            delete f;
        else
            v.world->mFurnaces.push_back(f);
        return;
    }
    int cs = ColumnSize(v.world);
    PendingFor(v.world, wx / cs, wz / cs, true)->furnaces.push_back(f);
}

static void PlaceLava(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    if(!InWorld(v.world, wx, wy, wz))
        return;
    Set(v, wx, wy, wz, BLava());
    v.world->SetLigtSourcePosition(wx, wy, wz, Lava::getID());
}

static void PlaceLadder(VillageBuild &v, const Piece &p, int vanillaMeta, int x, int y, int z)
{
    PlaceRaw(v, p, LadderFromMeta(MetaLadder(p.facing, vanillaMeta)), x, y, z);
}

static void ClearUp(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wz = OZ(p, x, z);
    for(int wy = OY(p, y); wy < v.world->WORLD_HEIGHT - 1; wy++)
    {
        if(!InWorld(v.world, wx, wy, wz))
            break;
        int b = VGet(v.world, wx, wy, wz);
        if(b == 0)
            break;
        Set(v, wx, wy, wz, 0);
    }
}

static void FillDown(VillageBuild &v, const Piece &p, int id, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wz = OZ(p, x, z);
    int b = Remap(v, id);
    for(int wy = OY(p, y); wy >= 1; wy--)
    {
        if(!InWorld(v.world, wx, wy, wz))
            break;
        int cur = VGet(v.world, wx, wy, wz);
        if(cur != 0 && cur != WaterBlock::getID() && !IsPlant(cur))
            break;
        Set(v, wx, wy, wz, b);
    }
}

static bool IsLeaf(int id)
{
    return id == LeavesBlock::getID() || id == BirchLeaves::getID() || id == SpruceLeaves::getID();
}

static bool CanStandOn(CraftWorld *w, int x, int z, int *outY)
{
    if(!w || !InWorld(w, x, 1, z))
        return false;
    int water = WaterLine(w);
    int y = -1;
    if(ColumnReady(w, x, z))
        y = w->groundHeightWater(x, z);
    else
    {
        for(int yy = w->WORLD_HEIGHT - 1; yy >= 1; yy--)
        {
            if(VGet(w, x, yy, z) != 0)
            {
                y = yy;
                break;
            }
        }
    }
    if(y < 1)
        return false;
    for(int i = 0; i < 6 && y >= 1; i++)
    {
        int b = VGet(w, x, y, z);
        if(w->BlockIsWater(b) || w->BlockIsLava(b))
            return false;
        if(VSolid(w, x, y, z) && !IsLeaf(b) && !IsPlant(b))
            break;
        y--;
    }
    if(y < water)
        return false;
    int b = VGet(w, x, y, z);
    if(!VSolid(w, x, y, z) || w->BlockIsWater(b) || w->BlockIsLava(b) || IsLeaf(b) || IsPlant(b))
        return false;
    if(w->BlockIsWater(VGet(w, x, y + 1, z)) || w->BlockIsWater(VGet(w, x, y + 2, z)))
        return false;
    if(outY)
        *outY = y;
    return true;
}

static int AverageGround(VillageBuild &v, const Piece &p)
{
    int sum = 0;
    int n = 0;
    int water = WaterLine(v.world);
    for(int z = p.box.minZ; z <= p.box.maxZ; z++)
    {
        for(int x = p.box.minX; x <= p.box.maxX; x++)
        {
            if(!InWorld(v.world, x, 1, z))
                continue;
            // The bare terrain, not what is standing there now. A later session re-lays this village
            // over columns that already hold it, and a roof read as ground would lift every piece.
            int h = SynthHeight(v.world, x, z);
            if(h <= 0)
                continue;
            // Lake floor is not buildable ground. Do not raise it to the water line.
            if(h < water)
                continue;
            // Java World.getTopSolidOrLiquidBlock returns the air above the top solid.
            h += 1;
            sum += h;
            n++;
        }
    }
    if(n == 0)
        return -1;
    return sum / n;
}

static bool AlignGround(VillageBuild &v, Piece &p, int height)
{
    if(p.groundY >= 0)
        return true;
    p.groundY = AverageGround(v, p);
    if(p.groundY < 0)
        return false;
    p.box.Offset(0, p.groundY - p.box.maxY + height - 1, 0);
    return true;
}

static bool VillagerNear(CraftWorld *world, float x, float y, float z)
{
    for(unsigned i = 0; i < world->mVillagers.size(); i++)
    {
        Villager *m = world->mVillagers[i];
        if(!m)
            continue;
        float dx = m->position.x - x;
        float dy = m->position.y - y;
        float dz = m->position.z - z;
        if(dx * dx + dy * dy + dz * dz < 16.0f)
            return true;
    }
    return false;
}

static int sProfSpawn[5];

static void NoteProfession(int profession)
{
    if(profession < 0)
        profession = 0;
    if(profession > 4)
        profession = 4;
    sProfSpawn[profession]++;
}

static int ProfessionOf(const Piece &p, int index)
{
    if(p.kind == PK_HOUSE1)
        return 1;
    if(p.kind == PK_CHURCH)
        return 2;
    if(p.kind == PK_HOUSE2)
        return 3;
    if(p.kind == PK_HALL)
        return (index == 0) ? 4 : 0;
    return 0;
}

static bool CellSolid(CraftWorld *w, int x, int y, int z)
{
    if(!InWorld(w, x, y, z))
        return false;
    int b = VGet(w, x, y, z);
    return b != 0 && !IsPlant(b) && b != WaterBlock::getID();
}

static void SpawnVillagers(VillageBuild &v, const Piece &p, int x, int y, int z, int count)
{
    for(int i = 0; i < count; i++)
    {
        int ix = OX(p, x + i, z);
        int iz = OZ(p, x + i, z);
        int want = OY(p, y);
        // Java posY is feet on the room floor. This game stores the collider centre, so
        // standing on that floor is want + ~1.2. Search down a few blocks if the piece
        // Y is still sitting on the un-aligned road (y=74) so they do not spawn in the sky.
        int stand = want;
        for(int dy = 0; dy <= 16; dy++)
        {
            int fy = want - dy;
            if(CellSolid(v.world, ix, fy - 1, iz) && !CellSolid(v.world, ix, fy, iz) && !CellSolid(v.world, ix, fy + 1, iz))
            {
                stand = fy;
                break;
            }
        }
        float wx = (float)ix + 0.5f;
        float wy = (float)stand + 1.2f;
        float wz = (float)iz + 0.5f;
        if(!InWorld(v.world, ix, stand, iz))
            continue;
        WriteMode m = ModeAt(v.world, ix, iz);
        if(m == WriteSkip)
            continue;
        if(m == WriteLater)
        {
            // Spawned when the column arrives. A villager in a column with no blocks would fall.
            int cs = ColumnSize(v.world);
            PendingVillager pv;
            pv.x = wx;
            pv.y = wy;
            pv.z = wz;
            pv.profession = ProfessionOf(p, i);
            NoteProfession(pv.profession);
            PendingFor(v.world, ix / cs, iz / cs, true)->villagers.push_back(pv);
            continue;
        }
        if(VillagerNear(v.world, wx, wy, wz))
            continue;
        v.world->SpawnVillager(wx, wy, wz);
        if(!v.world->mVillagers.empty())
        {
            const int profession = ProfessionOf(p, i);
            NoteProfession(profession);
            v.world->mVillagers.back()->SetProfession(profession);
        }
    }
}

static void PlaceChestLoot(VillageBuild &v, const Piece &p, int x, int y, int z)
{
    int wx = OX(p, x, z);
    int wy = OY(p, y);
    int wz = OZ(p, x, z);
    if(!InWorld(v.world, wx, wy, wz))
        return;
    WriteMode m = ModeAt(v.world, wx, wz);
    Set(v, wx, wy, wz, ChestFacingIntoRoom(p.facing));
    Chest *chest = new Chest(wx, wy, wz);
    int rolls = 3 + v.rng.nextInt(4);
    for(int i = 0; i < rolls; i++)
    {
        int slot = v.rng.nextInt(27);
        int pick = v.rng.nextInt(10);
        int item = -1;
        int am = 1;
        bool st = true;
        if(pick == 0) { item = IronBar::getID(); am = 1 + v.rng.nextInt(3); }
        else if(pick == 1) { item = Apple::getID(); am = 1 + v.rng.nextInt(3); }
        else if(pick == 2) { item = WhiteBread::getID(); am = 1 + v.rng.nextInt(3); }
        else if(pick == 3) { item = IronSword::getID(); st = false; }
        else if(pick == 4) { item = IronPickaxe::getID(); st = false; }
        else if(pick == 5) { item = IronHelmet::getID(); st = false; }
        else if(pick == 6) { item = DiamondItem::getID(); am = 1; }
        else if(pick == 7) { item = Stick::getID(); am = 1 + v.rng.nextInt(4); }
        else if(pick == 8) { item = Coal::getID(); am = 1 + v.rng.nextInt(4); }
        else { item = IronBar::getID(); am = 2; }
        if(!st)
            am = v.world->FreshItemAmount(item);
        chest->chestSlotId[slot] = item;
        chest->chestSlotAm[slot] = am;
        chest->chestSlotSt[slot] = st;
    }
    // The loot rolls happen either way so the rest of the village draws the same numbers.
    if(m == WriteSkip || (m == WriteNow && ChestAt(v.world, wx, wy, wz)))
    {
        delete chest;
        return;
    }
    if(m == WriteLater)
    {
        int cs = ColumnSize(v.world);
        PendingFor(v.world, wx / cs, wz / cs, true)->chests.push_back(chest);
        return;
    }
    v.world->mChests.push_back(chest);
}

static int CropId(JavaRand &r, int k)
{
    int age = r.nextInt(4);
    if(k == 1)
        return CarrotPlant1::getID() + age;
    if(k == 2)
        return PotatoPlant1::getID() + age;
    return WheatBlock1::getID() + (age < 3 ? age : 3);
}

static void Foundation(VillageBuild &v, const Piece &p, int w, int d, int clearY, int fillId)
{
    for(int z = 0; z <= d; z++)
        for(int x = 0; x <= w; x++)
        {
            ClearUp(v, p, x, clearY, z);
            FillDown(v, p, fillId, x, -1, z);
        }
}

static void BuildWell(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 3))
        return;
    Fill(v, p, 1, 0, 1, 4, 12, 4, BCobble(), BWater());
    PlaceRaw(v, p, 0, 2, 12, 2);
    PlaceRaw(v, p, 0, 3, 12, 2);
    PlaceRaw(v, p, 0, 2, 12, 3);
    PlaceRaw(v, p, 0, 3, 12, 3);
    Place(v, p, BFence(), 1, 13, 1);
    Place(v, p, BFence(), 1, 14, 1);
    Place(v, p, BFence(), 4, 13, 1);
    Place(v, p, BFence(), 4, 14, 1);
    Place(v, p, BFence(), 1, 13, 4);
    Place(v, p, BFence(), 1, 14, 4);
    Place(v, p, BFence(), 4, 13, 4);
    Place(v, p, BFence(), 4, 14, 4);
    FillSolid(v, p, 1, 15, 1, 4, 15, 4, BCobble());
    for(int i = 0; i <= 5; i++)
        for(int j = 0; j <= 5; j++)
            if(j == 0 || j == 5 || i == 0 || i == 5)
            {
                Place(v, p, BGravel(), j, 11, i);
                ClearUp(v, p, j, 12, i);
            }
}

static bool PathReplaceable(int id)
{
    return id == GrassBlock::getID() || id == DirtBlock::getID() ||
           id == SandBlock::getID() || id == Gravel::getID() ||
           id == SnowSoil::getID() || id == Soil::getID() ||
           id == WateredSoil::getID() || IsPlant(id);
}

static void BuildPath(VillageBuild &v, Piece &p)
{
    int road = Remap(v, BGravel());
    for(int x = p.box.minX; x <= p.box.maxX; x++)
    {
        for(int z = p.box.minZ; z <= p.box.maxZ; z++)
        {
            if(!InWorld(v.world, x, 1, z))
                continue;
            // Vanilla getTopSolidOrLiquidBlock()-1 is the top solid itself.
            int y = TopSolid(v.world, x, z);
            if(y < 1)
                continue;
            int cur = VGet(v.world, x, y, z);
            if(!PathReplaceable(cur))
                continue;
            Set(v, x, y, z, road);
            if(InWorld(v.world, x, y + 1, z) && IsPlant(VGet(v.world, x, y + 1, z)))
                Set(v, x, y + 1, z, 0);
        }
    }
}

static void BuildTorch(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 4))
        return;
    // auj ViL: fence post, black wool head, torches on all four sides.
    FillAir(v, p, 0, 0, 0, 2, 3, 1);
    Place(v, p, BFence(), 1, 0, 0);
    Place(v, p, BFence(), 1, 1, 0);
    Place(v, p, BFence(), 1, 2, 0);
    Place(v, p, BBlackWool(), 1, 3, 0);
    PlaceTorch(v, p, 0, 3, 0);
    PlaceTorch(v, p, 2, 3, 0);
    PlaceTorch(v, p, 1, 3, 1);
    PlaceTorch(v, p, 1, 3, -1);
}

static void PlaceTable(VillageBuild &v, const Piece &p, int x, int z)
{
    Place(v, p, BFence(), x, 1, z);
    // The port has no wooden pressure plate. Use a thin decorative top.
    PlaceRaw(v, p, BrownWoolCarpet::getID(), x, 2, z);
}

static void BuildHouse4(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 6))
        return;
    FillSolid(v, p, 0, 0, 0, 4, 0, 4, BCobble());
    FillSolid(v, p, 0, 4, 0, 4, 4, 4, BLog());
    FillSolid(v, p, 1, 4, 1, 3, 4, 3, BPlanks());
    Place(v, p, BCobble(), 0, 1, 0);
    Place(v, p, BCobble(), 0, 2, 0);
    Place(v, p, BCobble(), 0, 3, 0);
    Place(v, p, BCobble(), 4, 1, 0);
    Place(v, p, BCobble(), 4, 2, 0);
    Place(v, p, BCobble(), 4, 3, 0);
    Place(v, p, BCobble(), 0, 1, 4);
    Place(v, p, BCobble(), 0, 2, 4);
    Place(v, p, BCobble(), 0, 3, 4);
    Place(v, p, BCobble(), 4, 1, 4);
    Place(v, p, BCobble(), 4, 2, 4);
    Place(v, p, BCobble(), 4, 3, 4);
    FillSolid(v, p, 0, 1, 1, 0, 3, 3, BPlanks());
    FillSolid(v, p, 4, 1, 1, 4, 3, 3, BPlanks());
    FillSolid(v, p, 1, 1, 4, 3, 3, 4, BPlanks());
    Place(v, p, BGlass(), 0, 2, 2);
    Place(v, p, BGlass(), 2, 2, 4);
    Place(v, p, BGlass(), 4, 2, 2);
    Place(v, p, BPlanks(), 1, 1, 0);
    Place(v, p, BPlanks(), 1, 2, 0);
    Place(v, p, BPlanks(), 1, 3, 0);
    Place(v, p, BPlanks(), 2, 3, 0);
    Place(v, p, BPlanks(), 3, 3, 0);
    Place(v, p, BPlanks(), 3, 2, 0);
    Place(v, p, BPlanks(), 3, 1, 0);
    FillAir(v, p, 1, 1, 1, 3, 3, 3);
    PlaceRaw(v, p, StairCobble(v, p, 3), 2, 0, -1);
    FillAir(v, p, 2, 1, 0, 2, 2, 0);
    if(p.flagA)
    {
        for(int i = 0; i <= 4; i++)
        {
            Place(v, p, BFence(), i, 5, 0);
            Place(v, p, BFence(), i, 5, 4);
        }
        for(int i = 1; i <= 3; i++)
        {
            Place(v, p, BFence(), 0, 5, i);
            Place(v, p, BFence(), 4, 5, i);
        }
        for(int y = 1; y <= 4; y++)
            PlaceLadder(v, p, 3, 3, y, 3);
    }
    PlaceTorch(v, p, 2, 3, 1);
    Foundation(v, p, 4, 4, 6, BCobble());
    SpawnVillagers(v, p, 1, 1, 2, 1);
}

static void BuildWoodHut(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 6))
        return;
    // aun ViSmH is 4x6x5 (local 0..3, 0..5, 0..4). The old fill used 5x6 and a dirt roof.
    FillAir(v, p, 1, 1, 1, 3, 5, 4);
    FillSolid(v, p, 0, 0, 0, 3, 0, 4, BCobble());
    FillSolid(v, p, 1, 0, 1, 2, 0, 3, BDirt());
    if(p.flagA)
        FillSolid(v, p, 1, 4, 1, 2, 4, 3, BLog());
    else
        FillSolid(v, p, 1, 5, 1, 2, 5, 3, BLog());
    Place(v, p, BLog(), 1, 4, 0);
    Place(v, p, BLog(), 2, 4, 0);
    Place(v, p, BLog(), 1, 4, 4);
    Place(v, p, BLog(), 2, 4, 4);
    Place(v, p, BLog(), 0, 4, 1);
    Place(v, p, BLog(), 0, 4, 2);
    Place(v, p, BLog(), 0, 4, 3);
    Place(v, p, BLog(), 3, 4, 1);
    Place(v, p, BLog(), 3, 4, 2);
    Place(v, p, BLog(), 3, 4, 3);
    FillSolid(v, p, 0, 1, 0, 0, 3, 0, BLog());
    FillSolid(v, p, 3, 1, 0, 3, 3, 0, BLog());
    FillSolid(v, p, 0, 1, 4, 0, 3, 4, BLog());
    FillSolid(v, p, 3, 1, 4, 3, 3, 4, BLog());
    FillSolid(v, p, 0, 1, 1, 0, 3, 3, BPlanks());
    FillSolid(v, p, 3, 1, 1, 3, 3, 3, BPlanks());
    FillSolid(v, p, 1, 1, 0, 2, 3, 0, BPlanks());
    FillSolid(v, p, 1, 1, 4, 2, 3, 4, BPlanks());
    Place(v, p, BGlass(), 0, 2, 2);
    Place(v, p, BGlass(), 3, 2, 2);
    if(p.extra > 0 && p.extra <= 2)
        PlaceTable(v, p, p.extra, 3);
    PlaceRaw(v, p, 0, 1, 1, 0);
    PlaceRaw(v, p, 0, 1, 2, 0);
    PlaceDoor(v, p, 1, 1, 0);
    PlaceRaw(v, p, StairCobble(v, p, 3), 1, 0, -1);
    PlaceTorch(v, p, 2, 3, 1);
    Foundation(v, p, 3, 4, 6, BCobble());
    PlaceRaw(v, p, 0, 1, 1, 0);
    PlaceRaw(v, p, 0, 1, 2, 0);
    PlaceDoor(v, p, 1, 1, 0);
    SpawnVillagers(v, p, 1, 1, 2, 1);
}

static void BuildHouse1(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 9))
        return;
    FillAir(v, p, 1, 1, 1, 7, 5, 4);
    FillSolid(v, p, 0, 0, 0, 8, 0, 5, BCobble());
    FillSolid(v, p, 0, 5, 0, 8, 5, 5, BCobble());
    FillSolid(v, p, 0, 6, 1, 8, 6, 4, BCobble());
    FillSolid(v, p, 0, 7, 2, 8, 7, 3, BCobble());
    int i;
    for(i = -1; i <= 2; i++)
    {
        for(int j = 0; j <= 8; j++)
        {
            PlaceRaw(v, p, StairWood(v, p, 3), j, 6 + i, i);
            PlaceRaw(v, p, StairWood(v, p, 2), j, 6 + i, 5 - i);
        }
    }
    FillSolid(v, p, 0, 1, 0, 0, 1, 5, BCobble());
    FillSolid(v, p, 1, 1, 5, 8, 1, 5, BCobble());
    FillSolid(v, p, 8, 1, 0, 8, 1, 4, BCobble());
    FillSolid(v, p, 2, 1, 0, 7, 1, 0, BCobble());
    FillSolid(v, p, 0, 2, 0, 0, 4, 0, BCobble());
    FillSolid(v, p, 0, 2, 5, 0, 4, 5, BCobble());
    FillSolid(v, p, 8, 2, 5, 8, 4, 5, BCobble());
    FillSolid(v, p, 8, 2, 0, 8, 4, 0, BCobble());
    FillSolid(v, p, 0, 2, 1, 0, 4, 4, BPlanks());
    FillSolid(v, p, 1, 2, 5, 7, 4, 5, BPlanks());
    FillSolid(v, p, 8, 2, 1, 8, 4, 4, BPlanks());
    FillSolid(v, p, 1, 2, 0, 7, 4, 0, BPlanks());
    Place(v, p, BGlass(), 4, 2, 0);
    Place(v, p, BGlass(), 5, 2, 0);
    Place(v, p, BGlass(), 6, 2, 0);
    Place(v, p, BGlass(), 4, 3, 0);
    Place(v, p, BGlass(), 5, 3, 0);
    Place(v, p, BGlass(), 6, 3, 0);
    Place(v, p, BGlass(), 0, 2, 2);
    Place(v, p, BGlass(), 0, 2, 3);
    Place(v, p, BGlass(), 0, 3, 2);
    Place(v, p, BGlass(), 0, 3, 3);
    Place(v, p, BGlass(), 8, 2, 2);
    Place(v, p, BGlass(), 8, 2, 3);
    Place(v, p, BGlass(), 8, 3, 2);
    Place(v, p, BGlass(), 8, 3, 3);
    Place(v, p, BGlass(), 2, 2, 5);
    Place(v, p, BGlass(), 3, 2, 5);
    Place(v, p, BGlass(), 5, 2, 5);
    Place(v, p, BGlass(), 6, 2, 5);
    FillSolid(v, p, 1, 4, 1, 7, 4, 1, BPlanks());
    FillSolid(v, p, 1, 4, 4, 7, 4, 4, BPlanks());
    FillSolid(v, p, 1, 3, 4, 7, 3, 4, BShelf());
    Place(v, p, BPlanks(), 7, 1, 4);
    PlaceRaw(v, p, StairWood(v, p, 0), 7, 1, 3);
    for(int x = 3; x <= 6; ++x)
        PlaceRaw(v, p, StairWood(v, p, 3), x, 1, 4);
    PlaceTable(v, p, 4, 3);
    PlaceTable(v, p, 6, 3);
    PlaceRaw(v, p, CraftingTable::getID(), 7, 1, 1);
    PlaceDoor(v, p, 1, 1, 0);
    PlaceTorch(v, p, 1, 3, 1);
    // (5, 3, 1) sits against the middle pane of the front window. (7, 3, 0) is still plank.
    PlaceTorch(v, p, 7, 3, 1);
    Foundation(v, p, 8, 5, 9, BCobble());
    PlaceDoor(v, p, 1, 1, 0);
    SpawnVillagers(v, p, 2, 1, 2, 1);
}

// The butcher and the large house share the same street-facing room.
static void BuildFrontRoom(VillageBuild &v, Piece &p, bool wing)
{
    Foundation(v, p, 8, 5, 7, BCobble());
    FillAir(v, p, 0, 1, 0, 8, 6, 5);
    FillSolid(v, p, 1, 0, 1, 7, 0, 4, BPlanks());
    for(int x = 0; x <= 8; x += 8)
    {
        FillSolid(v, p, x, 0, 0, x, 3, 5, BCobble());
        Place(v, p, BLog(), x, 2, 1);
        Place(v, p, BLog(), x, 2, 4);
        FillSolid(v, p, x, 2, 2, x, 2, 3, BGlass());
        FillSolid(v, p, x, 4, 2, x, 4, 3, BPlanks());
    }
    for(int z = 0; z <= 5; z += 5)
    {
        int end = wing && z == 5 ? 2 : 7;
        FillSolid(v, p, 1, 0, z, end, 1, z, BCobble());
        FillSolid(v, p, 1, 2, z, end, 3, z, BPlanks());
    }
    Place(v, p, BGlass(), 5, 2, 0);
    FillSolid(v, p, 0, 4, 1, 8, 4, 1, BPlanks());
    FillSolid(v, p, 0, 4, 4, wing ? 3 : 8, 4, 4, BPlanks());
    FillSolid(v, p, 0, 5, 2, 8, 5, 3, BPlanks());
    for(int x = 0; x <= 8; ++x)
        for(int z = -1; z <= 2; ++z)
        {
            PlaceRaw(v, p, StairWood(v, p, 3), x, 4 + z, z);
            // Leave room for the intersecting slope of the rear wing.
            if(!wing || (z == -1 ? x <= 1 : z == 0 ? x <= 3 : z == 1 ? x != 5 : true))
                PlaceRaw(v, p, StairWood(v, p, 2), x, 4 + z, 5 - z);
        }
    PlaceDoor(v, p, 2, 1, 0);
    PlaceTorch(v, p, 2, 3, 1);
    if(!GetAt(v, p, 2, 0, -1) && GetAt(v, p, 2, -1, -1))
        PlaceRaw(v, p, StairCobble(v, p, 3), 2, 0, -1);
}

static void BuildHouse3(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 7))
        return;
    for(int x = 2; x <= 8; ++x)
        for(int z = 6; z <= 10; ++z)
        {
            ClearUp(v, p, x, 7, z);
            FillDown(v, p, BCobble(), x, -1, z);
        }
    FillAir(v, p, 2, 1, 6, 8, 6, 10);
    BuildFrontRoom(v, p, true);
    FillSolid(v, p, 2, 0, 5, 8, 0, 10, BPlanks());
    Place(v, p, BLog(), 4, 2, 0);
    Place(v, p, BLog(), 6, 2, 0);
    Place(v, p, BPlanks(), 8, 2, 5);
    for(int x = 2; x <= 8; x += 6)
    {
        FillSolid(v, p, x, 0, 6, x, 3, 10, BCobble());
        Place(v, p, BLog(), x, 2, 6);
        Place(v, p, BLog(), x, 2, 9);
        FillSolid(v, p, x, 2, 7, x, 2, 8, BGlass());
    }
    FillSolid(v, p, 3, 0, 10, 7, 3, 10, BCobble());
    FillSolid(v, p, 3, 4, 5, 3, 4, 10, BPlanks());
    FillSolid(v, p, 7, 4, 2, 7, 4, 10, BPlanks());
    FillSolid(v, p, 4, 5, 4, 4, 5, 10, BPlanks());
    FillSolid(v, p, 6, 5, 4, 6, 5, 10, BPlanks());
    FillSolid(v, p, 5, 6, 3, 5, 6, 10, BPlanks());
    for(int x = 1; x <= 4; ++x)
    {
        Place(v, p, BPlanks(), x, 2 + x, 7 - x);
        for(int z = 8 - x; z <= 10; ++z)
            PlaceRaw(v, p, StairWood(v, p, 0), x, 2 + x, z);
    }
    Place(v, p, BPlanks(), 6, 6, 3);
    Place(v, p, BPlanks(), 7, 5, 4);
    PlaceRaw(v, p, StairWood(v, p, 1), 6, 6, 4);
    for(int x = 6; x <= 8; ++x)
        for(int z = 5; z <= 10; ++z)
            PlaceRaw(v, p, StairWood(v, p, 1), x, 12 - x, z);
    Place(v, p, BLog(), 4, 4, 10);
    Place(v, p, BGlass(), 5, 4, 10);
    Place(v, p, BLog(), 6, 4, 10);
    Place(v, p, BPlanks(), 5, 5, 10);
    SpawnVillagers(v, p, 4, 1, 2, 2);
}

static void BuildHall(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 7))
        return;
    Foundation(v, p, 8, 10, 7, BCobble());
    FillAir(v, p, 2, 1, 6, 8, 6, 10);
    BuildFrontRoom(v, p, false);
    FillSolid(v, p, 2, 0, 6, 8, 0, 10, BDirt());
    Place(v, p, BCobble(), 6, 0, 6);
    FillSolid(v, p, 2, 1, 6, 2, 1, 10, BFence());
    FillSolid(v, p, 8, 1, 6, 8, 1, 10, BFence());
    FillSolid(v, p, 3, 1, 10, 7, 1, 10, BFence());
    FillSolid(v, p, 2, 2, 5, 3, 2, 5, BGlass());
    PlaceDoor(v, p, 6, 1, 5);
    PlaceTorch(v, p, 6, 3, 4);
    PlaceTable(v, p, 2, 3);
    Place(v, p, BPlanks(), 1, 1, 4);
    PlaceRaw(v, p, StairWood(v, p, 3), 2, 1, 4);
    PlaceRaw(v, p, StairWood(v, p, 1), 1, 1, 3);
    FillSolid(v, p, 5, 0, 1, 7, 0, 3, BDoubleSlab());
    FillSolid(v, p, 6, 1, 1, 6, 1, 2, BDoubleSlab());
    SpawnVillagers(v, p, 4, 1, 2, 2);
}

static void BuildChurch(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 12))
        return;
    // auo ViST: 5x12x9 church with a front tower, nave, altar stairs, and roof posts.
    FillAir(v, p, 1, 1, 1, 3, 3, 7);
    FillAir(v, p, 1, 5, 1, 3, 9, 3);
    FillSolid(v, p, 1, 0, 0, 3, 0, 8, BCobble());
    FillSolid(v, p, 1, 1, 0, 3, 10, 0, BCobble());
    FillSolid(v, p, 0, 1, 1, 0, 10, 3, BCobble());
    FillSolid(v, p, 4, 1, 1, 4, 10, 3, BCobble());
    FillSolid(v, p, 0, 0, 4, 0, 4, 7, BCobble());
    FillSolid(v, p, 4, 0, 4, 4, 4, 7, BCobble());
    FillSolid(v, p, 1, 1, 8, 3, 4, 8, BCobble());
    FillSolid(v, p, 1, 5, 4, 3, 10, 4, BCobble());
    FillSolid(v, p, 1, 5, 5, 3, 5, 7, BCobble());
    FillSolid(v, p, 0, 9, 0, 4, 9, 4, BCobble());
    FillSolid(v, p, 0, 4, 0, 4, 4, 4, BCobble());
    Place(v, p, BCobble(), 0, 11, 2);
    Place(v, p, BCobble(), 4, 11, 2);
    Place(v, p, BCobble(), 2, 11, 0);
    Place(v, p, BCobble(), 2, 11, 4);
    Place(v, p, BCobble(), 1, 1, 6);
    Place(v, p, BCobble(), 1, 1, 7);
    Place(v, p, BCobble(), 2, 1, 7);
    Place(v, p, BCobble(), 3, 1, 6);
    Place(v, p, BCobble(), 3, 1, 7);
    PlaceRaw(v, p, StairCobble(v, p, 3), 1, 1, 5);
    PlaceRaw(v, p, StairCobble(v, p, 3), 2, 1, 6);
    PlaceRaw(v, p, StairCobble(v, p, 3), 3, 1, 5);
    PlaceRaw(v, p, StairCobble(v, p, 1), 1, 2, 7);
    PlaceRaw(v, p, StairCobble(v, p, 0), 3, 2, 7);
    Place(v, p, BGlass(), 0, 2, 2);
    Place(v, p, BGlass(), 0, 3, 2);
    Place(v, p, BGlass(), 4, 2, 2);
    Place(v, p, BGlass(), 4, 3, 2);
    Place(v, p, BGlass(), 0, 6, 2);
    Place(v, p, BGlass(), 0, 7, 2);
    Place(v, p, BGlass(), 4, 6, 2);
    Place(v, p, BGlass(), 4, 7, 2);
    Place(v, p, BGlass(), 2, 6, 0);
    Place(v, p, BGlass(), 2, 7, 0);
    Place(v, p, BGlass(), 2, 6, 4);
    Place(v, p, BGlass(), 2, 7, 4);
    Place(v, p, BGlass(), 0, 3, 6);
    Place(v, p, BGlass(), 4, 3, 6);
    Place(v, p, BGlass(), 2, 3, 8);
    PlaceTorch(v, p, 2, 4, 7);
    PlaceTorch(v, p, 1, 4, 6);
    PlaceTorch(v, p, 3, 4, 6);
    PlaceTorch(v, p, 2, 4, 5);
    for(int y = 1; y <= 9; y++)
        PlaceLadder(v, p, 4, 3, y, 3);
    PlaceRaw(v, p, 0, 2, 1, 0);
    PlaceRaw(v, p, 0, 2, 2, 0);
    PlaceDoor(v, p, 2, 1, 0);
    if(GetAt(v, p, 2, 0, -1) == 0 && GetAt(v, p, 2, -1, -1) != 0)
        PlaceRaw(v, p, StairCobble(v, p, 3), 2, 0, -1);
    Foundation(v, p, 4, 8, 12, BCobble());
    PlaceRaw(v, p, 0, 2, 1, 0);
    PlaceRaw(v, p, 0, 2, 2, 0);
    PlaceDoor(v, p, 2, 1, 0);
    SpawnVillagers(v, p, 2, 1, 2, 1);
}

static void BuildHouse2(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 6))
        return;
    // aup ViS: open-front smith with stone-slab roof, lava pit, stacked furnaces.
    FillAir(v, p, 0, 1, 0, 9, 4, 6);
    FillSolid(v, p, 0, 0, 0, 9, 0, 6, BCobble());
    FillSolid(v, p, 0, 4, 0, 9, 4, 6, BCobble());
    FillSolid(v, p, 0, 5, 0, 9, 5, 6, BSlab());
    FillAir(v, p, 1, 5, 1, 8, 5, 5);
    FillSolid(v, p, 1, 1, 0, 2, 3, 0, BPlanks());
    FillSolid(v, p, 0, 1, 0, 0, 4, 0, BLog());
    FillSolid(v, p, 3, 1, 0, 3, 4, 0, BLog());
    FillSolid(v, p, 0, 1, 6, 0, 4, 6, BLog());
    Place(v, p, BPlanks(), 3, 3, 1);
    FillSolid(v, p, 3, 1, 2, 3, 3, 2, BPlanks());
    FillSolid(v, p, 4, 1, 3, 5, 3, 3, BPlanks());
    FillSolid(v, p, 0, 1, 1, 0, 3, 5, BPlanks());
    FillSolid(v, p, 1, 1, 6, 5, 3, 6, BPlanks());
    FillSolid(v, p, 5, 1, 0, 5, 3, 0, BFence());
    FillSolid(v, p, 9, 1, 0, 9, 3, 0, BFence());
    FillSolid(v, p, 6, 1, 4, 9, 4, 6, BCobble());
    PlaceLava(v, p, 7, 1, 5);
    PlaceLava(v, p, 8, 1, 5);
    Place(v, p, BIron(), 9, 2, 5);
    Place(v, p, BIron(), 9, 2, 4);
    FillAir(v, p, 7, 2, 4, 8, 2, 5);
    Place(v, p, BCobble(), 6, 1, 3);
    PlaceFurnace(v, p, 6, 2, 3);
    PlaceFurnace(v, p, 6, 3, 3);
    Place(v, p, BDoubleSlab(), 8, 1, 1);
    Place(v, p, BGlass(), 0, 2, 2);
    Place(v, p, BGlass(), 0, 2, 4);
    Place(v, p, BGlass(), 2, 2, 6);
    Place(v, p, BGlass(), 4, 2, 6);
    PlaceTable(v, p, 2, 4);
    Place(v, p, BPlanks(), 1, 1, 5);
    PlaceRaw(v, p, StairWood(v, p, 3), 2, 1, 5);
    PlaceRaw(v, p, StairWood(v, p, 1), 1, 1, 4);
    PlaceChestLoot(v, p, 5, 1, 5);
    for(int sx = 6; sx <= 8; sx++)
    {
        if(GetAt(v, p, sx, 0, -1) == 0 && GetAt(v, p, sx, -1, -1) != 0)
            PlaceRaw(v, p, StairCobble(v, p, 3), sx, 0, -1);
    }
    Foundation(v, p, 9, 6, 6, BCobble());
    SpawnVillagers(v, p, 7, 1, 1, 1);
}

static void BuildField1(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 4))
        return;
    FillAir(v, p, 0, 1, 0, 12, 4, 8);
    FillSolid(v, p, 1, 0, 1, 2, 0, 7, BSoil());
    FillSolid(v, p, 4, 0, 1, 5, 0, 7, BSoil());
    FillSolid(v, p, 7, 0, 1, 8, 0, 7, BSoil());
    FillSolid(v, p, 10, 0, 1, 11, 0, 7, BSoil());
    FillSolid(v, p, 0, 0, 0, 0, 0, 8, BLog());
    FillSolid(v, p, 6, 0, 0, 6, 0, 8, BLog());
    FillSolid(v, p, 12, 0, 0, 12, 0, 8, BLog());
    FillSolid(v, p, 1, 0, 0, 11, 0, 0, BLog());
    FillSolid(v, p, 1, 0, 8, 11, 0, 8, BLog());
    FillSolid(v, p, 3, 0, 1, 3, 0, 7, BWater());
    FillSolid(v, p, 9, 0, 1, 9, 0, 7, BWater());
    // One crop per pair of rows, with independent growth stages.
    for(int strip = 0; strip < 4; ++strip)
    {
        int crop = v.rng.nextInt(5);
        for(int x = 1 + 3 * strip; x <= 2 + 3 * strip; ++x)
            for(int z = 1; z <= 7; ++z)
                PlaceRaw(v, p, CropId(v.rng, crop), x, 1, z);
    }
    Foundation(v, p, 12, 8, 4, BDirt());
}

static void BuildField2(VillageBuild &v, Piece &p)
{
    if(!AlignGround(v, p, 4))
        return;
    FillAir(v, p, 0, 1, 0, 6, 4, 8);
    FillSolid(v, p, 1, 0, 1, 2, 0, 7, BSoil());
    FillSolid(v, p, 4, 0, 1, 5, 0, 7, BSoil());
    FillSolid(v, p, 0, 0, 0, 0, 0, 8, BLog());
    FillSolid(v, p, 6, 0, 0, 6, 0, 8, BLog());
    FillSolid(v, p, 1, 0, 0, 5, 0, 0, BLog());
    FillSolid(v, p, 1, 0, 8, 5, 0, 8, BLog());
    FillSolid(v, p, 3, 0, 1, 3, 0, 7, BWater());
    // One crop per pair of rows, with independent growth stages.
    for(int strip = 0; strip < 2; ++strip)
    {
        int crop = v.rng.nextInt(5);
        for(int x = 1 + 3 * strip; x <= 2 + 3 * strip; ++x)
            for(int z = 1; z <= 7; ++z)
                PlaceRaw(v, p, CropId(v.rng, crop), x, 1, z);
    }
    Foundation(v, p, 6, 8, 4, BDirt());
}

static void BuildPiece(VillageBuild &v, Piece &p)
{
    switch(p.kind)
    {
    case PK_WELL: BuildWell(v, p); break;
    case PK_PATH: BuildPath(v, p); break;
    case PK_TORCH: BuildTorch(v, p); break;
    case PK_HOUSE4: BuildHouse4(v, p); break;
    case PK_WOODHUT: BuildWoodHut(v, p); break;
    case PK_HOUSE1: BuildHouse1(v, p); break;
    case PK_HOUSE3: BuildHouse3(v, p); break;
    case PK_HALL: BuildHall(v, p); break;
    case PK_CHURCH: BuildChurch(v, p); break;
    case PK_HOUSE2: BuildHouse2(v, p); break;
    case PK_FIELD1: BuildField1(v, p); break;
    case PK_FIELD2: BuildField2(v, p); break;
    }
}

static bool IsBuildingKind(PieceKind k)
{
    return k != PK_PATH && k != PK_WELL && k != PK_TORCH;
}

static bool Overlaps(const VillageBuild &v, const Box &box, PieceKind kind)
{
    for(unsigned i = 0; i < v.pieces.size(); i++)
    {
        const Piece &o = v.pieces[i];
        // Keep a 2-block yard between houses. Roads must still be allowed to
        // touch a building, or nothing can hang off the street.
        int pad = (IsBuildingKind(kind) && IsBuildingKind(o.kind)) ? 2 : 0;
        if(kind == PK_TORCH && o.kind == PK_TORCH)
            pad = 7;
        if(box.minX <= o.box.maxX + pad && box.maxX >= o.box.minX - pad &&
           box.minZ <= o.box.maxZ + pad && box.maxZ >= o.box.minZ - pad)
            return true;
    }
    return false;
}

static bool TryAdd(VillageBuild &v, PieceKind kind, const Box &box, int facing, bool road, int type)
{
    if(box.minY <= 10)
        return false;
    if(Overlaps(v, box, kind))
        return false;
    Piece p;
    p.kind = kind;
    p.box = box;
    p.facing = facing;
    p.groundY = -1;
    p.length = box.SizeX() > box.SizeZ() ? box.SizeX() : box.SizeZ();
    p.flagA = v.rng.nextBool();
    p.flagB = v.rng.nextBool();
    p.extra = v.rng.nextInt(3);
    p.type = type;
    int idx = (int)v.pieces.size();
    v.pieces.push_back(p);
    if(road)
        v.pendingRoad.push_back(idx);
    else
        v.pendingBuild.push_back(idx);
    return true;
}

static void SizeOf(PieceKind kind, int &sx, int &sy, int &sz)
{
    sx = 5; sy = 6; sz = 5;
    if(kind == PK_HOUSE4) { sx = 5; sy = 6; sz = 5; }
    else if(kind == PK_WOODHUT) { sx = 4; sy = 6; sz = 5; }
    else if(kind == PK_HOUSE1) { sx = 9; sy = 9; sz = 6; }
    else if(kind == PK_HOUSE3) { sx = 9; sy = 7; sz = 12; }
    else if(kind == PK_HALL) { sx = 9; sy = 7; sz = 11; }
    else if(kind == PK_CHURCH) { sx = 5; sy = 12; sz = 9; }
    else if(kind == PK_HOUSE2) { sx = 10; sy = 6; sz = 7; }
    else if(kind == PK_FIELD1) { sx = 13; sy = 4; sz = 9; }
    else if(kind == PK_FIELD2) { sx = 7; sy = 4; sz = 9; }
    else if(kind == PK_TORCH) { sx = 3; sy = 4; sz = 2; }
}

static bool CanPlaceWeight(const Weight &w)
{
    return w.limit <= 0 || w.placed < w.limit;
}

static int WeightSum(const VillageBuild &v, bool &any)
{
    int sum = 0;
    any = false;
    for(unsigned i = 0; i < v.weights.size(); i++)
    {
        if(v.weights[i].limit > 0 && v.weights[i].placed >= v.weights[i].limit)
            continue;
        any = true;
        sum += v.weights[i].weight;
    }
    return any ? sum : -1;
}

static bool CreateBuilding(VillageBuild &v, PieceKind kind, int x, int y, int z, int facing, int type)
{
    int sx, sy, sz;
    SizeOf(kind, sx, sy, sz);
    Box box = AddBox(x, y, z, 0, 0, 0, sx, sy, sz, facing);
    return TryAdd(v, kind, box, facing, false, type);
}

static bool AddTorch(VillageBuild &v, int x, int y, int z, int facing, int type)
{
    int sx, sy, sz;
    SizeOf(PK_TORCH, sx, sy, sz);
    Box box = AddBox(x, y, z, 0, 0, 0, sx, sy, sz, facing);
    return TryAdd(v, PK_TORCH, box, facing, false, type);
}

static bool AddBuilding(VillageBuild &v, int x, int y, int z, int facing, int type)
{
    if(type > 50)
        return false;
    if(v.pieces.empty())
        return false;
    const Box &start = v.pieces[0].box;
    int dx = x - start.minX;
    int dz = z - start.minZ;
    if(dx < 0) dx = -dx;
    if(dz < 0) dz = -dz;
    if(dx > 112 || dz > 112)
        return false;

    bool any = false;
    int sum = WeightSum(v, any);
    // A lamp fills a tight slot only while there are still buildings to place.
    if(sum <= 0)
        return false;

    // Weighted first pick, then walk the rest. A church that does not fit used
    // to abort the whole slot and become a lamp; the next slot then took a hut.
    int choice = v.rng.nextInt(sum);
    int first = 0;
    for(unsigned i = 0; i < v.weights.size(); i++)
    {
        if(!CanPlaceWeight(v.weights[i]))
            continue;
        choice -= v.weights[i].weight;
        if(choice < 0)
        {
            first = (int)i;
            break;
        }
    }
    int nWeights = (int)v.weights.size();
    for(int n = 0; n < nWeights; n++)
    {
        int i = (first + n) % nWeights;
        Weight &w = v.weights[i];
        if(!CanPlaceWeight(w))
            continue;
        if(CreateBuilding(v, w.kind, x, y, z, facing, type))
        {
            w.placed++;
            v.lastKind = (int)w.kind;
            if(w.limit > 0 && w.placed >= w.limit)
                v.weights.erase(v.weights.begin() + i);
            return true;
        }
    }
    return AddTorch(v, x, y, z, facing, type);
}

static bool AddPath(VillageBuild &v, int x, int y, int z, int facing, int type)
{
    if(v.weights.empty() || type > 3 + v.terrainType)
        return false;
    if(v.pieces.empty())
        return false;
    const Box &start = v.pieces[0].box;
    int dx = x - start.minX;
    int dz = z - start.minZ;
    if(dx < 0) dx = -dx;
    if(dz < 0) dz = -dz;
    if(dx > 112 || dz > 112)
        return false;

    int length = 7 * RandRange(v.rng, 3, 5);
    while(length >= 7)
    {
        Box box = AddBox(x, y, z, 0, 0, 0, 3, 3, length, facing);
        if(!Overlaps(v, box, PK_PATH) && box.minY > 10)
            return TryAdd(v, PK_PATH, box, facing, true, type);
        length -= 7;
    }
    return false;
}

static void PathBuildComponent(VillageBuild &v, int pathIdx)
{
    Box box = v.pieces[pathIdx].box;
    int facing = v.pieces[pathIdx].facing;
    int length = v.pieces[pathIdx].length;
    int nextType = v.pieces[pathIdx].type + 1;
    int offset = v.rng.nextInt(5);
    bool any = false;
    while(offset < length - 8)
    {
        // Buildings hang off both sides of the road (aur / aut.a and aut.b).
        int px, pz;
        if(facing == 0 || facing == 2)
        {
            px = box.minX - 1;
            pz = box.minZ + offset;
            if(AddBuilding(v, px, box.minY, pz, 1, nextType))
                any = true;
            px = box.maxX + 1;
            if(AddBuilding(v, px, box.minY, pz, 3, nextType))
                any = true;
        }
        else
        {
            px = box.minX + offset;
            pz = box.minZ - 1;
            if(AddBuilding(v, px, box.minY, pz, 2, nextType))
                any = true;
            pz = box.maxZ + 1;
            if(AddBuilding(v, px, box.minY, pz, 0, nextType))
                any = true;
        }
        offset += 2 + v.rng.nextInt(5);
    }

    if(any && v.rng.nextInt(3) > 0)
    {
        if(facing == 0)
            AddPath(v, box.minX - 1, box.minY, box.maxZ - 2, 1, nextType);
        else if(facing == 1)
            AddPath(v, box.minX, box.minY, box.minZ - 1, 2, nextType);
        else if(facing == 2)
            AddPath(v, box.maxX + 1, box.minY, box.minZ, 3, nextType);
        else
            AddPath(v, box.maxX - 2, box.minY, box.maxZ + 1, 0, nextType);
    }
    if(any && v.rng.nextInt(3) > 0)
    {
        if(facing == 0)
            AddPath(v, box.maxX + 1, box.minY, box.maxZ - 2, 3, nextType);
        else if(facing == 1)
            AddPath(v, box.minX, box.minY, box.maxZ + 1, 0, nextType);
        else if(facing == 2)
            AddPath(v, box.minX - 1, box.minY, box.minZ, 1, nextType);
        else
            AddPath(v, box.maxX - 2, box.minY, box.minZ - 1, 2, nextType);
    }
}

static void InitWeights(VillageBuild &v, int size)
{
    v.weights.clear();
    Weight w;
    w.placed = 0;
    w.kind = PK_HOUSE4; w.weight = 4;  w.limit = RandRange(v.rng, 2 + size, 4 + size * 2); v.weights.push_back(w);
    w.kind = PK_CHURCH; w.weight = 20; w.limit = RandRange(v.rng, 0 + size, 1 + size); v.weights.push_back(w);
    w.kind = PK_HOUSE1; w.weight = 20; w.limit = RandRange(v.rng, 0 + size, 2 + size); v.weights.push_back(w);
    w.kind = PK_WOODHUT; w.weight = 3; w.limit = RandRange(v.rng, 2 + size, 5 + size * 3); v.weights.push_back(w);
    w.kind = PK_HALL; w.weight = 15; w.limit = RandRange(v.rng, 0 + size, 2 + size); v.weights.push_back(w);
    w.kind = PK_FIELD1; w.weight = 3; w.limit = RandRange(v.rng, 1 + size, 4 + size); v.weights.push_back(w);
    w.kind = PK_FIELD2; w.weight = 3; w.limit = RandRange(v.rng, 2 + size, 4 + size * 2); v.weights.push_back(w);
    w.kind = PK_HOUSE2; w.weight = 15; w.limit = RandRange(v.rng, 0, 1 + size); v.weights.push_back(w);
    w.kind = PK_HOUSE3; w.weight = 8; w.limit = RandRange(v.rng, 0 + size, 3 + size * 2); v.weights.push_back(w);
    for(int i = (int)v.weights.size() - 1; i >= 0; i--)
        if(v.weights[i].limit == 0)
            v.weights.erase(v.weights.begin() + i);

    // Size 0 can roll every landmark to 0, which leaves only huts. Keep one of
    // each so a village is not a row of the same small house.
        // The smith (HOUSE2) is in this list too. Its weight roll can land on a limit of 0,
    // and a village with no blacksmith is how a walk through town shows nothing but farmers.
    static const PieceKind kNeedOne[] = { PK_CHURCH, PK_HOUSE1, PK_HALL, PK_HOUSE3, PK_HOUSE2 };
    static const int kNeedWeight[] = { 20, 20, 15, 8, 15 };
    for(int n = 0; n < 5; n++)
    {
        bool have = false;
        for(unsigned i = 0; i < v.weights.size(); i++)
        {
            if(v.weights[i].kind == kNeedOne[n])
            {
                if(v.weights[i].limit < 1)
                    v.weights[i].limit = 1;
                have = true;
                break;
            }
        }
        if(!have)
        {
            Weight extra;
            extra.kind = kNeedOne[n];
            extra.weight = kNeedWeight[n];
            extra.placed = 0;
            extra.limit = 1;
            v.weights.push_back(extra);
        }
    }
}

static void LayoutVillage(VillageBuild &v, int startX, int startZ)
{
    Piece well;
    well.kind = PK_WELL;
    well.facing = v.rng.nextInt(4);
    well.box.minX = startX;
    well.box.minY = 64;
    well.box.minZ = startZ;
    well.box.maxX = startX + 5;
    well.box.maxY = 78;
    well.box.maxZ = startZ + 5;
    well.groundY = -1;
    well.length = 6;
    well.flagA = false;
    well.flagB = false;
    well.extra = 0;
    well.type = 0;
    v.pieces.push_back(well);

    // Four roads off the well (auv.a).
    AddPath(v, well.box.minX - 1, well.box.maxY - 4, well.box.minZ + 1, 1, 1);
    AddPath(v, well.box.maxX + 1, well.box.maxY - 4, well.box.minZ + 1, 3, 1);
    AddPath(v, well.box.minX + 1, well.box.maxY - 4, well.box.minZ - 1, 2, 1);
    AddPath(v, well.box.minX + 1, well.box.maxY - 4, well.box.maxZ + 1, 0, 1);

    int guard = 0;
    while((!v.pendingRoad.empty() || !v.pendingBuild.empty()) && guard < 80)
    {
        guard++;
        if(!v.pendingRoad.empty())
        {
            int idx = v.pendingRoad[0];
            v.pendingRoad.erase(v.pendingRoad.begin());
            PathBuildComponent(v, idx);
        }
        else if(!v.pendingBuild.empty())
            v.pendingBuild.erase(v.pendingBuild.begin());
    }
}

enum { kSpacing = 32, kSeparation = 8, kSalt = 10387312 };

static void SeedRegion(JavaRand &r, unsigned int worldSeed, int rx, int rz)
{
    unsigned long long s = (unsigned long long)worldSeed +
        (unsigned long long)rx * 341873128712ULL +
        (unsigned long long)rz * 132897987541ULL +
        (unsigned long long)kSalt;
    r.setSeed(s);
}

static bool VillageBiome(WorldGenerator *gen, CraftWorld *world, int x, int z)
{
    int b = gen->BiomeAt(x, z, world->worldType);
    // Forest is the climate map's largest land biome; plains+desert alone made villages
    // almost unfindable. Forest villages use the oak (plains) pieces.
    return b == WorldGenerator::BIOME_PLAINS || b == WorldGenerator::BIOME_DESERT ||
           b == WorldGenerator::BIOME_FOREST;
}

static bool StartForRegion(CraftWorld *world, WorldGenerator *gen, int rx, int rz, int &outCX, int &outCZ)
{
    JavaRand r;
    SeedRegion(r, world->worldSeed, rx, rz);
    outCX = rx * kSpacing + r.nextInt(kSpacing - kSeparation);
    outCZ = rz * kSpacing + r.nextInt(kSpacing - kSeparation);
    int cs = world->CHUNK_SIZE;
    if(cs <= 0)
        cs = 16;
    int wx = outCX * cs + 8;
    int wz = outCZ * cs + 8;
    if(!VillageBiome(gen, world, wx, wz))
        return false;
    return true;
}


static bool StartAreaDry(CraftWorld *w, int startCX, int startCZ)
{
    int cs = w->CHUNK_SIZE;
    if(cs <= 0)
        cs = 16;
    int wx = startCX * cs + 8;
    int wz = startCZ * cs + 8;
    if(!CanStandOn(w, wx, wz, 0))
        return false;
    int ok = 0;
    for(int dz = -1; dz <= 1; dz++)
    {
        for(int dx = -1; dx <= 1; dx++)
        {
            if(CanStandOn(w, wx + dx, wz + dz, 0))
                ok++;
        }
    }
    return ok >= 5;
}

static bool FindDryStartNear(CraftWorld *w, WorldGenerator *gen, int originCX, int originCZ, int &outCX, int &outCZ, bool anyBiome)
{
    int cs = w->CHUNK_SIZE;
    if(cs <= 0)
        cs = 16;
    int minCX = w->genMinX / cs;
    int maxCX = (w->genMaxX - 1) / cs;
    int minCZ = w->genMinZ / cs;
    int maxCZ = (w->genMaxZ - 1) / cs;
    int maxR = maxCX - minCX;
    if(maxCZ - minCZ > maxR)
        maxR = maxCZ - minCZ;
    if(maxR < 16)
        maxR = 16;
    for(int r = 0; r <= maxR; r++)
    {
        for(int dz = -r; dz <= r; dz++)
        {
            for(int dx = -r; dx <= r; dx++)
            {
                if(r > 0 && abs(dx) != r && abs(dz) != r)
                    continue;
                int cx = originCX + dx;
                int cz = originCZ + dz;
                if(cx < minCX || cz < minCZ || cx > maxCX || cz > maxCZ)
                    continue;
                int wx = cx * cs + 8;
                int wz = cz * cs + 8;
                if(!anyBiome && !VillageBiome(gen, w, wx, wz))
                    continue;
                if(!StartAreaDry(w, cx, cz))
                    continue;
                outCX = cx;
                outCZ = cz;
                return true;
            }
        }
    }
    return false;
}

static bool FindStart(CraftWorld *world, WorldGenerator *gen, int cx, int cz, int &startCX, int &startCZ)
{
    int cs = world->CHUNK_SIZE;
    if(cs <= 0)
        cs = 16;

    int rx0 = cx / kSpacing;
    int rz0 = cz / kSpacing;
    if(cx < 0) rx0 = (cx - (kSpacing - 1)) / kSpacing;
    if(cz < 0) rz0 = (cz - (kSpacing - 1)) / kSpacing;

    for(int rz = rz0 - 1; rz <= rz0 + 1; rz++)
    {
        for(int rx = rx0 - 1; rx <= rx0 + 1; rx++)
        {
            int scx, scz;
            if(!StartForRegion(world, gen, rx, rz, scx, scz))
                continue;
            int dx = cx - scx;
            int dz = cz - scz;
            if(dx < 0) dx = -dx;
            if(dz < 0) dz = -dz;
            if(dx <= 7 && dz <= 7)
            {
                startCX = scx;
                startCZ = scz;
                return true;
            }
        }
    }
    return false;
}

static void PlaceVillage(CraftWorld *world, WorldGenerator *gen, int startCX, int startCZ)
{
    int cs = world->CHUNK_SIZE;
    if(cs <= 0)
        cs = 16;
    int startX = startCX * cs;
    int startZ = startCZ * cs;

    VillageBuild v;
    v.world = world;
    v.gen = gen;
    v.desert = (gen->BiomeAt(startX + 8, startZ + 8, world->worldType) == WorldGenerator::BIOME_DESERT);
    v.lastKind = -1;
    v.terrainType = 0;
    v.rng.setSeed((unsigned long long)world->worldSeed +
                  (unsigned long long)startX * 341873128712ULL +
                  (unsigned long long)startZ * 132897987541ULL +
                  10387312ULL);

    for(int i = 0; i < 5; i++)
        sProfSpawn[i] = 0;
    InitWeights(v, 0);
    LayoutVillage(v, startX, startZ);
    for(unsigned i = 0; i < v.pieces.size(); i++)
        if(v.pieces[i].kind != PK_PATH)
            BuildPiece(v, v.pieces[i]);
    for(unsigned i = 0; i < v.pieces.size(); i++)
        if(v.pieces[i].kind == PK_PATH)
            BuildPiece(v, v.pieces[i]);

    // Stand on dry ground next to the well, never in the water shaft or a pond.
    int standX = startX + 7;
    int standZ = startZ + 3;
    int standY = 64;
    bool found = CanStandOn(world, standX, standZ, &standY);
    if(!found)
    {
        for(int r = 1; r <= 6 && !found; r++)
        {
            for(int dz = -r; dz <= r && !found; dz++)
            {
                for(int dx = -r; dx <= r; dx++)
                {
                    if(abs(dx) != r && abs(dz) != r)
                        continue;
                    if(CanStandOn(world, startX + 3 + dx, startZ + 3 + dz, &standY))
                    {
                        standX = startX + 3 + dx;
                        standZ = startZ + 3 + dz;
                        found = true;
                        break;
                    }
                }
            }
        }
    }
    world->lastVillageValid = true;
    world->lastVillageX = standX;
    world->lastVillageY = standY + 1;
    world->lastVillageZ = standZ;
    MC_DEBUG_LOG("village well stand %d,%d,%d (start %d,%d)\n",
                 standX, standY + 1, standZ, startX, startZ);
#if MC_DEBUG_MODE
    {
        int doors = 0, people = 0, cap = 0;
        Villager::CountVillageRoom(world, (float)standX + 0.5f, (float)standY + 1.0f, (float)standZ + 0.5f,
                                   &doors, &people, &cap);
        int kinds[12];
        for(int i = 0; i < 12; i++)
            kinds[i] = 0;
        for(unsigned i = 0; i < v.pieces.size(); i++)
        {
            int k = v.pieces[i].kind;
            if(k >= 0 && k < 12)
                kinds[k]++;
        }
        MC_DEBUG_LOG("village breed doors=%d cap=%d peopleAlive=%d room=%s professions farmer=%d librarian=%d priest=%d smith=%d butcher=%d\n",
                     doors, cap, people, (people < cap) ? "yes" : "no",
                     sProfSpawn[0], sProfSpawn[1], sProfSpawn[2], sProfSpawn[3], sProfSpawn[4]);
        MC_DEBUG_LOG("village pieces well=%d path=%d torch=%d house=%d hut=%d library=%d house3=%d hall=%d church=%d smith=%d field=%d field2=%d\n",
                     kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], kinds[5], kinds[6], kinds[7], kinds[8], kinds[9], kinds[10], kinds[11]);
    }
#endif
}

static bool sPlacing = false;
static int sPlacedCX[48];
static int sPlacedCZ[48];
static int sPlacedN = 0;
static int sSessionStamp = 0;

static void BeginWorldSession(CraftWorld *world)
{
    if(!world)
        return;
    world->columnArrivedHook = ColumnArrived;
    if(world->worldStamp == sSessionStamp)
        return;
    DropAllPending();
    sSessionStamp = world->worldStamp;
    sPlacedN = 0;
}

// The same world opened again is a new session: what was held for its unbuilt columns went with the
// old CraftWorld, so its villages must be laid out again (in resume mode) when those columns come.
static void EndWorldSession()
{
    sSessionStamp = 0;
    sPlacedN = 0;
}

// Some column within reach of the start was built before this session, so its own decoration
// already laid this village out then.
static bool PlacedInEarlierSession(CraftWorld *w, int startCX, int startCZ)
{
    for(int dz = -7; dz <= 7; dz++)
    {
        for(int dx = -7; dx <= 7; dx++)
        {
            int cx = startCX + dx;
            int cz = startCZ + dz;
            if(cx < 0 || cz < 0 || IsCurrentColumn(cx, cz))
                continue;
            ChunkColumn *c = w->FindColumn(cx, cz);
            if(c)
            {
                if(c->generated)
                    return true;
                continue;
            }
            if(w->ColumnFileMayExist(cx, cz))
                return true;
        }
    }
    return false;
}

static void LayVillage(CraftWorld *world, WorldGenerator *gen, int startCX, int startCZ)
{
    OverlayBegin();
    sHX = -1;
    PlaceVillage(world, gen, startCX, startCZ);
    OverlayEnd();
}

static bool AlreadyPlaced(int startCX, int startCZ)
{
    for(int i = 0; i < sPlacedN; i++)
        if(sPlacedCX[i] == startCX && sPlacedCZ[i] == startCZ)
            return true;
    return false;
}

static void RememberPlaced(int startCX, int startCZ)
{
    if(sPlacedN >= 48)
        return;
    sPlacedCX[sPlacedN] = startCX;
    sPlacedCZ[sPlacedN] = startCZ;
    sPlacedN++;
}

bool VillageGen::ColumnTouchesVillage(CraftWorld *world, WorldGenerator *gen, int cx, int cz)
{
    if(!world || world->dimension == 1)
        return false;
    (void)gen;
    // FindStart is "a village *could* start near here" -- including a debug
    // 15x15 box around spawn. Using it here skipped trees and grass on every
    // column in that box. Only skip decorate on a village that was placed.
    const int kPieceRadius = 4;
    for(int i = 0; i < sPlacedN; i++)
    {
        int dx = cx - sPlacedCX[i];
        int dz = cz - sPlacedCZ[i];
        if(dx < 0) dx = -dx;
        if(dz < 0) dz = -dz;
        if(dx <= kPieceRadius && dz <= kPieceRadius)
            return true;
    }
    return false;
}

#if MC_DEBUG_MODE
void VillageGen::ForcePlaceAt(CraftWorld *world, WorldGenerator *gen, int wx, int wz)
{
    if(sPlacing || !world || !gen || world->dimension == 1)
        return;
    BeginWorldSession(world);
    int cs = world->CHUNK_SIZE;
    if(cs <= 0)
        cs = 16;
    int startCX = wx / cs;
    int startCZ = wz / cs;
    if(wx < 0 && (wx % cs) != 0)
        startCX--;
    if(wz < 0 && (wz % cs) != 0)
        startCZ--;
    if(AlreadyPlaced(startCX, startCZ))
    {
        int startX = startCX * cs;
        int startZ = startCZ * cs;
        world->lastVillageValid = true;
        world->lastVillageX = startX + 7;
        world->lastVillageZ = startZ + 3;
        world->lastVillageY = world->groundHeightWater(world->lastVillageX, world->lastVillageZ) + 1;
        return;
    }
    sPlacing = true;
    bool prev = world->worldGenerating;
    world->worldGenerating = false;
    sGen = gen;
    sHX = -1;
    sResume = false;
    int useCX = startCX;
    int useCZ = startCZ;
    bool debugPin = false;
#if MC_DEBUG_MODE || MC_TEST_ENV
    debugPin = true;
#endif
    if(!StartAreaDry(world, useCX, useCZ) &&
       !FindDryStartNear(world, gen, useCX, useCZ, useCX, useCZ, debugPin))
    {
        world->worldGenerating = prev;
        sPlacing = false;
        return;
    }
    RememberPlaced(useCX, useCZ);
    if(useCX != startCX || useCZ != startCZ)
        RememberPlaced(startCX, startCZ);
    LayVillage(world, gen, useCX, useCZ);
    world->worldGenerating = prev;
    sPlacing = false;
}

#endif
void VillageGen::TryPlaceVillage(CraftWorld *world, WorldGenerator *gen, int cx, int cz)
{
    if(sPlacing || !world || !gen || world->dimension == 1)
        return;
    BeginWorldSession(world);
    int startCX, startCZ;
    if(!FindStart(world, gen, cx, cz, startCX, startCZ))
        return;
    if(AlreadyPlaced(startCX, startCZ))
        return;

    sPlacing = true;
    bool prev = world->worldGenerating;
    world->worldGenerating = false;
    sGen = gen;
    sCurCX = cx;
    sCurCZ = cz;
    sHX = -1;
    sResume = PlacedInEarlierSession(world, startCX, startCZ);

    int useCX = startCX;
    int useCZ = startCZ;
    if(!StartAreaDry(world, useCX, useCZ) &&
       !FindDryStartNear(world, gen, useCX, useCZ, useCX, useCZ, false))
    {
        // Reads of unbuilt columns are the bare terrain, so the answer will not change: do not
        // search again for every column that comes in around it.
        RememberPlaced(startCX, startCZ);
        world->worldGenerating = prev;
        sCurCX = sCurCZ = -100000;
        sResume = false;
        sPlacing = false;
        return;
    }
    RememberPlaced(useCX, useCZ);
    if(useCX != startCX || useCZ != startCZ)
        RememberPlaced(startCX, startCZ);
    LayVillage(world, gen, useCX, useCZ);
    sCurCX = sCurCZ = -100000;
    sResume = false;

    world->worldGenerating = prev;
    sPlacing = false;
}
