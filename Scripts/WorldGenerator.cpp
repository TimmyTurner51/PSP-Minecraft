#include "WorldGenerator.h"
#include "CraftWorld2.h"
#include "LoadingScreen.h"
#include "DebugConfig.h"
#include "VillagePieces.h"
#include "NetherFeatures.h"
#include "Villager2.h"

#include <Aurora/Utils/Logger.h>
#include <psputils.h>
#include <pspkernel.h>

#define PI 3.1415926535897f

#define OLD 0 
#define SUPERFLAT 1 
#define Forest 2
#define DesertLakes 3
#define SnowyTaiga 4
//Flat
#define FlatDesertLakes 5
#define FlatSnowyTaiga 6
#define FlatOcean 7
// The nether world type. Defined in terms of CraftWorld's constant so the one place that has to
// recover a dimension from a saved world type and this generator cannot drift apart.
#define FlatNETHER CraftWorld::kWorldTypeNether

using namespace noisepp;

static int RandGenX(CraftWorld *world, int pad)
{
    int a = world->genMinX + pad;
    int b = world->genMaxX - pad;
    if(b <= a)
        return (world->genMinX + world->genMaxX) / 2;
    return a + rand() % (b - a);
}

static int RandGenZ(CraftWorld *world, int pad)
{
    int a = world->genMinZ + pad;
    int b = world->genMaxZ - pad;
    if(b <= a)
        return (world->genMinZ + world->genMaxZ) / 2;
    return a + rand() % (b - a);
}

static bool CanStandOn(CraftWorld *world, int x, int z, int *outY)
{
    int water = world->waterLevel;
    if(water < 8)
        water = 58;
    int y = world->groundHeightWater(x, z);
    if(y < 1)
        return false;
    for(int i = 0; i < 6 && y >= 1; i++)
    {
        int b = world->GetBlock(x, y, z);
        if(world->BlockIsWater(b) || world->BlockIsLava(b))
            return false;
        bool leaf = (b == LeavesBlock::getID() || b == BirchLeaves::getID() || b == SpruceLeaves::getID());
        bool plant = (b == TallGrass::getID() || b == Fern::getID() || b == Flower1::getID() ||
                      b == Flower2::getID() || b == Snow2::getID() || b == CaneBlock::getID());
        if(world->BlockSolid(x, y, z) && !leaf && !plant)
            break;
        y--;
    }
    if(y < water)
        return false;
    int b = world->GetBlock(x, y, z);
    bool leaf = (b == LeavesBlock::getID() || b == BirchLeaves::getID() || b == SpruceLeaves::getID());
    if(!world->BlockSolid(x, y, z) || world->BlockIsWater(b) || world->BlockIsLava(b) || leaf)
        return false;
    if(world->BlockIsWater(world->GetBlock(x, y + 1, z)) || world->BlockIsWater(world->GetBlock(x, y + 2, z)))
        return false;
    if(outY)
        *outY = y;
    return true;
}

static void SpawnOnGround(CraftWorld *world, int x, int gy, Vector3 &out)
{
    out = Vector3(x + 0.5f, (float)gy + world->playerGrowth - 0.05f + 1.0f, 0.0f);
}

static bool PickDryOverworldSpawn(CraftWorld *world, Vector3 &out)
{
    int gy = 0;
    int tries = 0;
    while(tries < 3072)
    {
        int border = 48;
        if(tries > 512)
            border -= 16;
        if(tries > 1024)
            border -= 16;
        if(tries > 1536)
            border -= 8;
        int x = RandGenX(world, border);
        int z = RandGenZ(world, border);
        if(CanStandOn(world, x, z, &gy))
        {
            SpawnOnGround(world, x, gy, out);
            out.z = z + 0.5f;
            return true;
        }
        tries++;
    }

    int midX = (world->genMinX + world->genMaxX) / 2;
    int midZ = (world->genMinZ + world->genMaxZ) / 2;
    int maxR = (world->genMaxX - world->genMinX) / 2;
    if(maxR < 8)
        maxR = 8;
    for(int r = 0; r <= maxR; r++)
    {
        for(int dz = -r; dz <= r; dz++)
        {
            for(int dx = -r; dx <= r; dx++)
            {
                if(r > 0 && abs(dx) != r && abs(dz) != r)
                    continue;
                int x = midX + dx;
                int z = midZ + dz;
                if(x < world->genMinX + 4 || z < world->genMinZ + 4 ||
                   x >= world->genMaxX - 4 || z >= world->genMaxZ - 4)
                    continue;
                if(!CanStandOn(world, x, z, &gy))
                    continue;
                SpawnOnGround(world, x, gy, out);
                out.z = z + 0.5f;
                return true;
            }
        }
    }

    // Last resort: a grass pad above the water line so the player is never in a lake.
    int y = world->waterLevel;
    if(y < 8)
        y = 58;
    y += 1;
    for(int dz = -1; dz <= 1; dz++)
    {
        for(int dx = -1; dx <= 1; dx++)
        {
            world->GetBlock(midX + dx, y, midZ + dz) = GrassBlock::getID();
            world->GetBlock(midX + dx, y + 1, midZ + dz) = 0;
            world->GetBlock(midX + dx, y + 2, midZ + dz) = 0;
        }
    }
    SpawnOnGround(world, midX, y, out);
    out.z = midZ + 0.5f;
    return true;
}

static bool NearGenRim(CraftWorld *world, int x, int z, int rim)
{
    return x < world->genMinX + rim || x >= world->genMaxX - rim ||
           z < world->genMinZ + rim || z >= world->genMaxZ - rim;
}

static int ScaleGenCount(CraftWorld *world, int fullMapCount)
{
    int w = world->genMaxX - world->genMinX;
    int d = world->genMaxZ - world->genMinZ;
    if(w < 1) w = 1;
    if(d < 1) d = 1;
    int n = (int)(((long long)fullMapCount * w * d) / (256LL * 256LL));
    if(fullMapCount > 0 && n < 1)
        n = 1;
    return n;
}

static int CaveStartY(CraftWorld *world, int x, int z)
{
    int gh = world->groundHeight(x, z);
    if(gh < 40)
        return 12;
    return 6 + rand() % (gh - 32);
}

static void BounceCaveXZ(CraftWorld *world, int &x, int &z, bool &reverseX, bool &reverseZ)
{
    if(x > world->genMaxX - 5 || x < world->genMinX + 4)
    {
        if(x > (world->genMinX + world->genMaxX) / 2)
            x = world->genMaxX - 6;
        else
            x = world->genMinX + 5;
        reverseX = !reverseX;
    }
    if(z > world->genMaxZ - 5 || z < world->genMinZ + 4)
    {
        if(z > (world->genMinZ + world->genMaxZ) / 2)
            z = world->genMaxZ - 6;
        else
            z = world->genMinZ + 5;
        reverseZ = !reverseZ;
    }
}

void WorldGenerator::initRandompMap(int worldSize, int worldHeight, int chunkSize, CraftWorld *world, bool makeTrees,bool makeWater,bool makeCaves, unsigned int seedII, int worldType)
{
    LoadingScreen* loading = new LoadingScreen();

    loading->readiness = 1;
    loading->stateName = 1;

    int WORLD_SIZE = worldSize;

    if (seedII == 0)
    {
        seedII = rand() % 1000000;
    }
    unsigned int seed = seedII;
    srand(seed);

    noiseGridOn = false;
    world->worldSeed = seed;
    // per-world id: same seed twice still gets different column files
    world->worldStamp = (int)sceKernelLibcTime(0) ^ (int)(seed * 2654435761u);
    if(world->worldStamp == 0)
        world->worldStamp = 1;
    SetSeed(seed);
    world->worldType = worldType;
    // A world created with the nether biome *is* the nether, so record it on the world rather than
    // leaving every later reader to work it out from the biome number: the lighting needs to know,
    // and it must not disagree with the generator about which world this is.
    world->dimension = (worldType == FlatNETHER) ? 1 : 0;
    world->makeTrees = makeTrees;
    world->makeWater = makeWater;
    world->makeCaves = makeCaves;
    world->waterLevel = 58;
    world->worldGenerating = true;
    world->lastVillageValid = false;
    world->SetupSpawnGeneration();
    const int WORLD_MID = (world->genMinX + world->genMaxX) / 2;

    int grass_;
    bool genGrass = true;

    if(worldType == OLD)
    {
        int octave_count = 2;
        int waterLevel = 58;
        int middleHeight = 64;

        Real persistence = 0.05;
        Real frequency = 1.4;
        Real scale = 2.12;
        Real lacunarity = 2.0;

        {
            std::string path = "Terrain/options.txt";
            std::string str;
            std::string file_contents;
            std::string flag = "";

            std::ifstream file(path.c_str());

            if (file.is_open())
            {
                while (std::getline(file, str))
                {
                    if(flag.compare("<water_level>") == 0)
                    {
                        file_contents = "";
                        file_contents += str;
                        file_contents.push_back('\n');

                        waterLevel = std::atoi(file_contents.c_str());
                        flag = "";

                        continue;
                    }
                    if(flag.compare("<grass>") == 0)
                    {
                        file_contents = "";
                        file_contents += str;
                        file_contents.push_back('\n');

                        grass_ = std::atoi(file_contents.c_str());
                        flag = "";

                        continue;
                    }

                    flag.clear();
                    flag += str;
                    flag.erase(flag.end()-1);
                }
            }

            file.close();
        }

        if(grass_ == 0)
        {
            genGrass = false;
        }

        world->waterLevel = waterLevel;
        PerlinModule* perlin = new PerlinModule();
        perlin->setQuality(noisepp::NOISE_QUALITY_HIGH);

        loading->stateName = 1; // terrain generation
        for (int z = world->genMinZ; z < world->genMaxZ; z++)
        {
            for (int x = world->genMinX; x < world->genMaxX; x++)
            {
                loading->readiness = (int)(((float)((x - world->genMinX) + (z - world->genMinZ) * (world->genMaxX - world->genMinX)) / (float)((world->genMaxX - world->genMinX) * (world->genMaxZ - world->genMinZ) + 1)) * 60.0f);
                PlaceDefaultTerrainColumn(world, x, z, worldType, waterLevel, world->WORLD_HEIGHT);
            }
        }

        loading->readiness = 60;
        loading->stateName = 2; // cave generation

        if(makeCaves)
        {
            float *dataVer = new float[150];
            float *dataHor = new float[150];
            noisepp::utils::PlaneBuilder2D wormBuilder;

            int probX = -1;
            int probY = -1;
            int probZ = -1;

            int numWorms = ScaleGenCount(world, 100) + rand() % 3;
            for(int i = 0; i < numWorms; i++)
            {
                int steps = 50 + rand() % 100;
                int radius = 2.5f;

                perlin->setSeed(seed+1030+i);
                perlin->setOctaveCount(6);
                perlin->setPersistence(0.6f);
                perlin->setFrequency(1.2f);
                perlin->setScale(3);
                perlin->setLacunarity(1.8f);

                wormBuilder.setModule(perlin);
                wormBuilder.setSize(1, 150);
                wormBuilder.setBounds(-3, -3, 3, 3);

                wormBuilder.setDestination(dataVer);
                wormBuilder.build();


                perlin->setSeed(seed+2030+i);
                perlin->setOctaveCount(6);
                perlin->setPersistence(0.6f);
                perlin->setFrequency(8.2f);
                perlin->setScale(3);
                perlin->setLacunarity(1.8f);

                wormBuilder.setModule(perlin);
                wormBuilder.setSize(1, 150);
                wormBuilder.setBounds(-3, -3, 3, 3);

                wormBuilder.setDestination(dataHor);
                wormBuilder.build();

                int x,y,z;

                if(probX == -1)
                {
                    x = RandGenX(world, 10);
                    z = RandGenZ(world, 10);
                    y = CaveStartY(world, x, z);
                }
                else
                {
                    x = probX;
                    y = probY;
                    z = probZ;

                    probX = -1;
                    probY = -1;
                    probZ = -1;
                }

                if(rand() % 3 == 0) // ground cave
                {
                    y = world->groundHeight(x,z)+2;
                }

                bool reverseX = false;
                bool reverseY = false;
                bool reverseZ = false;

                for(int j = 0; j < steps; j++)
                {


                    radius = 1.5f+(rand()%14)/10.0f;

                    if(j == (int)(steps/2) && rand() % 3 == 0)
                    {
                        probX = x;
                        probY = y;
                        probZ = z;
                    }

                    if(rand()%32 == 0)
                    {
                        continue;
                    }

                    bool haveWater = false;
                    for(int xx = x-radius; xx <= x+radius; xx ++)
                    {
                        for(int zz = z-radius; zz <= z+radius; zz ++)
                        {
                            for(int yy = y-radius; yy <= y+radius; yy ++)
                            {
                                if(world->GetBlock(xx,yy,zz) == IceBlock::getID() || world->GetBlock(xx,yy,zz) == WaterBlock::getID())
                                {
                                    haveWater = true;
                                }
                            }
                        }
                    }

                    if(haveWater == false)
                    {
                        if(!NearGenRim(world, x, z, world->CHUNK_SIZE + 4))
                            world->BuildBlockSphere(radius,0,x,y,z);

                        if(rand()%14 == 0)
                        {
                            radius = 1.5f+(rand()%10)/10.0f;
                            world->BuildBlockSphere(radius,0,x+radius*1.5f,y,z,RockBlock::getID());
                            world->BuildBlockSphere(radius,0,x+radius*1.5f,y,z+radius*1.5f,RockBlock::getID());
                            world->BuildBlockSphere(radius,0,x+radius*1.5f,y+radius*1.5f,z+radius*1.5f,RockBlock::getID());
                            world->BuildBlockSphere(radius,0,x,y-radius*1.5f,z+radius*1.5f,RockBlock::getID());
                            world->BuildBlockSphere(radius,0,x,y+radius*1.5f,z+radius*1.5f,RockBlock::getID());
                        }
                    }

                    reverseX == false ? x += world->LengthDirX((dataHor[j]),(dataVer[j]))*radius*1.5f : x -= world->LengthDirX((dataHor[j]),(dataVer[j]))*radius*1.5f;
                    reverseY == false ? y += world->LengthDirY((dataHor[j]),(dataVer[j]))*radius*1.5f : y -= world->LengthDirY((dataHor[j]),(dataVer[j]))*radius*1.5f;
                    reverseZ == false ? z += world->LengthDirZ((dataHor[j]),(dataVer[j]))*radius*1.5f : z -= world->LengthDirZ((dataHor[j]),(dataVer[j]))*radius*1.5f;

                    if(y <= 6)
                    {
                        y = 7;
                        reverseY = !reverseY;
                    }

                    BounceCaveXZ(world, x, z, reverseX, reverseZ);
                }
            }
            delete [] dataVer;
            delete [] dataHor;
        }

        initDirt(WORLD_SIZE, world);
        initGravel(WORLD_SIZE, world);
        //initErosion(WORLD_HEIGHT, world);

        loading->readiness = 80;
        loading->stateName = 4; // trees planting

        // trees, plants, canes, cactus, pumpkins, pockets: same code streamed columns use
        DecorateSpawnRegion(world);

        loading->readiness = 85;
        loading->stateName = 5; // ore placing

        initBedrock(WORLD_SIZE, world);

        loading->readiness = 90;
        loading->stateName = 6;

        world->initWorldBlocksLight();

        loading->readiness = 100;
        loading->stateName = 7;

        initLavaLakes(WORLD_SIZE, world);
        initWaterLakes(WORLD_SIZE, world);
        initOre(WORLD_SIZE,world,CoalOre::getID(),0.83,2,80,3);
        initOre(WORLD_SIZE,world,IronOre::getID(),0.57,2,61,3);
        initOre(WORLD_SIZE,world,GoldBlock::getID(),0.25,2,30,2);
        initOre(WORLD_SIZE,world,DiamondOre::getID(),0.094,1,15,2);
        initOre(WORLD_SIZE,world,EmeraldOre::getID(),0.02,2,30,1);
        initOre(WORLD_SIZE,world,LapisOre::getID(),0.13,1,34,3);
        initOre(WORLD_SIZE,world,RedstoneOre::getID(),0.6,1,14,3);

        initDungeons(WORLD_SIZE, world);

        world->SpawnStartAnimals(2, 1);

        Vector3 newPlayerSpawnPosition;
        if(PickDryOverworldSpawn(world, newPlayerSpawnPosition))
            world->SetPlayerSpawnPosition(newPlayerSpawnPosition);
        else
            world->SetPlayerSpawnPosition(Vector3(WORLD_MID+0.5f,world->groundHeight(WORLD_MID,WORLD_MID)+world->playerGrowth-0.05f+1,WORLD_MID+0.5f));

        delete perlin;
    }

	if (worldType == SnowyTaiga)
	{
		bool snowBiomeIncluded = true;
		bool snowBiomeSuperLarge = true;
		bool desertBiomeIncluded = false;
		bool desertBiomeSuperLarge = false;
		int octave_count = 2;
		int waterLevel = 58;
		int middleHeight = 64;

		Real persistence = 0.05;
		Real frequency = 1.4;
		Real scale = 2.12;
		Real lacunarity = 2.0;

		{
			std::string path = "Terrain/options.txt";
			std::string str;
			std::string file_contents;
			std::string flag = "";

			std::ifstream file(path.c_str());

			if (file.is_open())
			{
				while (std::getline(file, str))
				{
					if (flag.compare("<water_level>") == 0)
					{
						file_contents = "";
						file_contents += str;
						file_contents.push_back('\n');

						waterLevel = std::atoi(file_contents.c_str());
						flag = "";

						continue;
					}
					if (flag.compare("<grass>") == 0)
					{
						file_contents = "";
						file_contents += str;
						file_contents.push_back('\n');

						grass_ = std::atoi(file_contents.c_str());
						flag = "";

						continue;
					}

					flag.clear();
					flag += str;
					flag.erase(flag.end() - 1);
				}
			}

			file.close();
		}

		if (grass_ == 0)
		{
			genGrass = false;
		}

		world->waterLevel = waterLevel;
		PerlinModule* perlin = new PerlinModule();
		perlin->setQuality(noisepp::NOISE_QUALITY_HIGH);

		loading->stateName = 1; // terrain generation
		for (int z = world->genMinZ; z < world->genMaxZ; z++)
		{
			for (int x = world->genMinX; x < world->genMaxX; x++)
			{
				loading->readiness = ((float)(x + z * WORLD_SIZE) / (66503.0f)) * 100;
				PlaceDefaultTerrainColumn(world, x, z, worldType, waterLevel, world->WORLD_HEIGHT);
			}
		}

		loading->readiness = 60;
		loading->stateName = 2; // cave generation

		if (makeCaves)
		{
			float* dataVer = new float[150];
			float* dataHor = new float[150];
			noisepp::utils::PlaneBuilder2D wormBuilder;

			int probX = -1;
			int probY = -1;
			int probZ = -1;

			int numWorms = ScaleGenCount(world, 100) + rand() % 3;
			for (int i = 0; i < numWorms; i++)
			{
				int steps = 50 + rand() % 100;
				int radius = 2.5f;

				perlin->setSeed(seed + 1030 + i);
				perlin->setOctaveCount(6);
				perlin->setPersistence(0.6f);
				perlin->setFrequency(1.2f);
				perlin->setScale(3);
				perlin->setLacunarity(1.8f);

				wormBuilder.setModule(perlin);
				wormBuilder.setSize(1, 150);
				wormBuilder.setBounds(-3, -3, 3, 3);

				wormBuilder.setDestination(dataVer);
				wormBuilder.build();


				perlin->setSeed(seed + 2030 + i);
				perlin->setOctaveCount(6);
				perlin->setPersistence(0.6f);
				perlin->setFrequency(8.2f);
				perlin->setScale(3);
				perlin->setLacunarity(1.8f);

				wormBuilder.setModule(perlin);
				wormBuilder.setSize(1, 150);
				wormBuilder.setBounds(-3, -3, 3, 3);

				wormBuilder.setDestination(dataHor);
				wormBuilder.build();

				int x, y, z;

				if (probX == -1)
				{
					x = RandGenX(world, 10);
					z = RandGenZ(world, 10);
                    y = CaveStartY(world, x, z);
				}
				else
				{
					x = probX;
					y = probY;
					z = probZ;

					probX = -1;
					probY = -1;
					probZ = -1;
				}

				if (rand() % 3 == 0) // ground cave
				{
					y = world->groundHeight(x, z) + 2;
				}

				bool reverseX = false;
				bool reverseY = false;
				bool reverseZ = false;

				for (int j = 0; j < steps; j++)
				{


					radius = 1.5f + (rand() % 14) / 10.0f;

					if (j == (int)(steps / 2) && rand() % 3 == 0)
					{
						probX = x;
						probY = y;
						probZ = z;
					}

					if (rand() % 32 == 0)
					{
						continue;
					}

					bool haveWater = false;
					for (int xx = x - radius; xx <= x + radius; xx++)
					{
						for (int zz = z - radius; zz <= z + radius; zz++)
						{
							for (int yy = y - radius; yy <= y + radius; yy++)
							{
								if (world->GetBlock(xx, yy, zz) == WaterBlock::getID())
								{
									haveWater = true;
								}
							}
						}
					}

					if (haveWater == false)
					{
						if(!NearGenRim(world, x, z, world->CHUNK_SIZE + 4))
							world->BuildBlockSphere(radius, 0, x, y, z);

						if (rand() % 14 == 0)
						{
							radius = 1.5f + (rand() % 10) / 10.0f;
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y, z, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y + radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x, y - radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x, y + radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
						}
					}

					reverseX == false ? x += world->LengthDirX((dataHor[j]), (dataVer[j])) * radius * 1.5f : x -= world->LengthDirX((dataHor[j]), (dataVer[j])) * radius * 1.5f;
					reverseY == false ? y += world->LengthDirY((dataHor[j]), (dataVer[j])) * radius * 1.5f : y -= world->LengthDirY((dataHor[j]), (dataVer[j])) * radius * 1.5f;
					reverseZ == false ? z += world->LengthDirZ((dataHor[j]), (dataVer[j])) * radius * 1.5f : z -= world->LengthDirZ((dataHor[j]), (dataVer[j])) * radius * 1.5f;

					if (y <= 6)
					{
						y = 7;
						reverseY = !reverseY;
					}

					BounceCaveXZ(world, x, z, reverseX, reverseZ);
				}
			}
			delete[] dataVer;
			delete[] dataHor;
		}

		initDirt(WORLD_SIZE, world);
		initGravel(WORLD_SIZE, world);
		//initErosion(WORLD_HEIGHT, world);

		loading->readiness = 80;
		loading->stateName = 4; // trees planting

		DecorateSpawnRegion(world);

		loading->readiness = 85;
		loading->stateName = 5; // ore placing

		initBedrock(WORLD_SIZE, world);

		loading->readiness = 90;
		loading->stateName = 6;

		world->initWorldBlocksLight();

		loading->readiness = 100;
		loading->stateName = 7;

		initLavaLakes(WORLD_SIZE, world);
		initWaterLakes(WORLD_SIZE, world);
		initOre(WORLD_SIZE, world, CoalOre::getID(), 0.83, 2, 80, 3);
		initOre(WORLD_SIZE, world, IronOre::getID(), 0.57, 2, 61, 3);
		initOre(WORLD_SIZE, world, GoldBlock::getID(), 0.25, 2, 30, 2);
		initOre(WORLD_SIZE, world, DiamondOre::getID(), 0.094, 1, 15, 2);
		initOre(WORLD_SIZE,world,EmeraldOre::getID(),0.02,2,30,1);
		initOre(WORLD_SIZE, world, LapisOre::getID(), 0.13, 1, 34, 3);
		initOre(WORLD_SIZE, world, RedstoneOre::getID(), 0.6, 1, 14, 3);

		initDungeons(WORLD_SIZE, world);

		world->SpawnStartAnimals(2, 1);

		Vector3 newPlayerSpawnPosition;
		if (PickDryOverworldSpawn(world, newPlayerSpawnPosition))
			world->SetPlayerSpawnPosition(newPlayerSpawnPosition);
		else
			world->SetPlayerSpawnPosition(Vector3(WORLD_MID + 0.5f, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID + 0.5f));

		delete perlin;
	}
	if (worldType == Forest)
	{
		bool snowBiomeIncluded = false;
		bool snowBiomeSuperLarge = false;
		bool desertBiomeIncluded = false;
		bool desertBiomeSuperLarge = false;
		int octave_count = 2;
		int waterLevel = 58;
		int middleHeight = 64;

		Real persistence = 0.05;
		Real frequency = 1.4;
		Real scale = 2.12;
		Real lacunarity = 2.0;

		{
			std::string path = "Terrain/options.txt";
			std::string str;
			std::string file_contents;
			std::string flag = "";

			std::ifstream file(path.c_str());

			if (file.is_open())
			{
				while (std::getline(file, str))
				{
					if (flag.compare("<water_level>") == 0)
					{
						file_contents = "";
						file_contents += str;
						file_contents.push_back('\n');

						waterLevel = std::atoi(file_contents.c_str());
						flag = "";

						continue;
					}
					if (flag.compare("<grass>") == 0)
					{
						file_contents = "";
						file_contents += str;
						file_contents.push_back('\n');

						grass_ = std::atoi(file_contents.c_str());
						flag = "";

						continue;
					}

					flag.clear();
					flag += str;
					flag.erase(flag.end() - 1);
				}
			}

			file.close();
		}

		if (grass_ == 0)
		{
			genGrass = false;
		}

		world->waterLevel = waterLevel;
		PerlinModule* perlin = new PerlinModule();
		perlin->setQuality(noisepp::NOISE_QUALITY_HIGH);

		loading->stateName = 1; // terrain generation
		for (int z = world->genMinZ; z < world->genMaxZ; z++)
		{
			for (int x = world->genMinX; x < world->genMaxX; x++)
			{
				loading->readiness = ((float)(x + z * WORLD_SIZE) / (66503.0f)) * 100;
				PlaceDefaultTerrainColumn(world, x, z, worldType, waterLevel, world->WORLD_HEIGHT);
			}
		}

		loading->readiness = 60;
		loading->stateName = 2; // cave generation

		if (makeCaves)
		{
			float* dataVer = new float[150];
			float* dataHor = new float[150];
			noisepp::utils::PlaneBuilder2D wormBuilder;

			int probX = -1;
			int probY = -1;
			int probZ = -1;

			int numWorms = ScaleGenCount(world, 100) + rand() % 3;
			for (int i = 0; i < numWorms; i++)
			{
				int steps = 50 + rand() % 100;
				int radius = 2.5f;

				perlin->setSeed(seed + 1030 + i);
				perlin->setOctaveCount(6);
				perlin->setPersistence(0.6f);
				perlin->setFrequency(1.2f);
				perlin->setScale(3);
				perlin->setLacunarity(1.8f);

				wormBuilder.setModule(perlin);
				wormBuilder.setSize(1, 150);
				wormBuilder.setBounds(-3, -3, 3, 3);

				wormBuilder.setDestination(dataVer);
				wormBuilder.build();


				perlin->setSeed(seed + 2030 + i);
				perlin->setOctaveCount(6);
				perlin->setPersistence(0.6f);
				perlin->setFrequency(8.2f);
				perlin->setScale(3);
				perlin->setLacunarity(1.8f);

				wormBuilder.setModule(perlin);
				wormBuilder.setSize(1, 150);
				wormBuilder.setBounds(-3, -3, 3, 3);

				wormBuilder.setDestination(dataHor);
				wormBuilder.build();

				int x, y, z;

				if (probX == -1)
				{
					x = RandGenX(world, 10);
					z = RandGenZ(world, 10);
                    y = CaveStartY(world, x, z);
				}
				else
				{
					x = probX;
					y = probY;
					z = probZ;

					probX = -1;
					probY = -1;
					probZ = -1;
				}

				if (rand() % 3 == 0) // ground cave
				{
					y = world->groundHeight(x, z) + 2;
				}

				bool reverseX = false;
				bool reverseY = false;
				bool reverseZ = false;

				for (int j = 0; j < steps; j++)
				{


					radius = 1.5f + (rand() % 14) / 10.0f;

					if (j == (int)(steps / 2) && rand() % 3 == 0)
					{
						probX = x;
						probY = y;
						probZ = z;
					}

					if (rand() % 32 == 0)
					{
						continue;
					}

					bool haveWater = false;
					for (int xx = x - radius; xx <= x + radius; xx++)
					{
						for (int zz = z - radius; zz <= z + radius; zz++)
						{
							for (int yy = y - radius; yy <= y + radius; yy++)
							{
								if (world->GetBlock(xx, yy, zz) == WaterBlock::getID())
								{
									haveWater = true;
								}
							}
						}
					}

					if (haveWater == false)
					{
						if(!NearGenRim(world, x, z, world->CHUNK_SIZE + 4))
							world->BuildBlockSphere(radius, 0, x, y, z);

						if (rand() % 14 == 0)
						{
							radius = 1.5f + (rand() % 10) / 10.0f;
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y, z, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y + radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x, y - radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x, y + radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
						}
					}

					reverseX == false ? x += world->LengthDirX((dataHor[j]), (dataVer[j])) * radius * 1.5f : x -= world->LengthDirX((dataHor[j]), (dataVer[j])) * radius * 1.5f;
					reverseY == false ? y += world->LengthDirY((dataHor[j]), (dataVer[j])) * radius * 1.5f : y -= world->LengthDirY((dataHor[j]), (dataVer[j])) * radius * 1.5f;
					reverseZ == false ? z += world->LengthDirZ((dataHor[j]), (dataVer[j])) * radius * 1.5f : z -= world->LengthDirZ((dataHor[j]), (dataVer[j])) * radius * 1.5f;

					if (y <= 6)
					{
						y = 7;
						reverseY = !reverseY;
					}

					BounceCaveXZ(world, x, z, reverseX, reverseZ);
				}
			}
			delete[] dataVer;
			delete[] dataHor;
		}

		initDirt(WORLD_SIZE, world);
		initGravel(WORLD_SIZE, world);
		//initErosion(WORLD_HEIGHT, world);

		loading->readiness = 80;
		loading->stateName = 4; // trees planting

		DecorateSpawnRegion(world);

		loading->readiness = 85;
		loading->stateName = 5; // ore placing

		initBedrock(WORLD_SIZE, world);

		loading->readiness = 90;
		loading->stateName = 6;

		world->initWorldBlocksLight();

		loading->readiness = 100;
		loading->stateName = 7;

		initLavaLakes(WORLD_SIZE, world);
		initWaterLakes(WORLD_SIZE, world);
		initOre(WORLD_SIZE, world, CoalOre::getID(), 0.83, 2, 80, 3);
		initOre(WORLD_SIZE, world, IronOre::getID(), 0.57, 2, 61, 3);
		initOre(WORLD_SIZE, world, GoldBlock::getID(), 0.25, 2, 30, 2);
		initOre(WORLD_SIZE, world, DiamondOre::getID(), 0.094, 1, 15, 2);
		initOre(WORLD_SIZE,world,EmeraldOre::getID(),0.02,2,30,1);
		initOre(WORLD_SIZE, world, LapisOre::getID(), 0.13, 1, 34, 3);
		initOre(WORLD_SIZE, world, RedstoneOre::getID(), 0.6, 1, 14, 3);

		initDungeons(WORLD_SIZE, world);

		world->SpawnStartAnimals(2, 1);

		Vector3 newPlayerSpawnPosition;
		if (PickDryOverworldSpawn(world, newPlayerSpawnPosition))
			world->SetPlayerSpawnPosition(newPlayerSpawnPosition);
		else
			world->SetPlayerSpawnPosition(Vector3(WORLD_MID + 0.5f, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID + 0.5f));

		delete perlin;
	}
	if (worldType == DesertLakes)
	{
		bool snowBiomeIncluded = false;
		bool snowBiomeSuperLarge = false;
		bool desertBiomeIncluded = true;
		bool desertBiomeSuperLarge = true;
		int octave_count = 2;
		int waterLevel = 58;
		int middleHeight = 64;

		Real persistence = 0.05;
		Real frequency = 1.4;
		Real scale = 2.12;
		Real lacunarity = 2.0;

		{
			std::string path = "Terrain/options.txt";
			std::string str;
			std::string file_contents;
			std::string flag = "";

			std::ifstream file(path.c_str());

			if (file.is_open())
			{
				while (std::getline(file, str))
				{
					if (flag.compare("<water_level>") == 0)
					{
						file_contents = "";
						file_contents += str;
						file_contents.push_back('\n');

						waterLevel = std::atoi(file_contents.c_str());
						flag = "";

						continue;
					}
					if (flag.compare("<grass>") == 0)
					{
						file_contents = "";
						file_contents += str;
						file_contents.push_back('\n');

						grass_ = std::atoi(file_contents.c_str());
						flag = "";

						continue;
					}

					flag.clear();
					flag += str;
					flag.erase(flag.end() - 1);
				}
			}

			file.close();
		}

		if (grass_ == 0)
		{
			genGrass = false;
		}

		world->waterLevel = waterLevel;
		PerlinModule* perlin = new PerlinModule();
		perlin->setQuality(noisepp::NOISE_QUALITY_HIGH);

		loading->stateName = 1; // terrain generation
		for (int z = world->genMinZ; z < world->genMaxZ; z++)
		{
			for (int x = world->genMinX; x < world->genMaxX; x++)
			{
				loading->readiness = ((float)(x + z * WORLD_SIZE) / (66503.0f)) * 100;
				PlaceDefaultTerrainColumn(world, x, z, worldType, waterLevel, world->WORLD_HEIGHT);
			}
		}

		loading->readiness = 60;
		loading->stateName = 2; // cave generation

		if (makeCaves)
		{
			float* dataVer = new float[150];
			float* dataHor = new float[150];
			noisepp::utils::PlaneBuilder2D wormBuilder;

			int probX = -1;
			int probY = -1;
			int probZ = -1;

			int numWorms = ScaleGenCount(world, 100) + rand() % 3;
			for (int i = 0; i < numWorms; i++)
			{
				int steps = 50 + rand() % 100;
				int radius = 2.5f;

				perlin->setSeed(seed + 1030 + i);
				perlin->setOctaveCount(6);
				perlin->setPersistence(0.6f);
				perlin->setFrequency(1.2f);
				perlin->setScale(3);
				perlin->setLacunarity(1.8f);

				wormBuilder.setModule(perlin);
				wormBuilder.setSize(1, 150);
				wormBuilder.setBounds(-3, -3, 3, 3);

				wormBuilder.setDestination(dataVer);
				wormBuilder.build();


				perlin->setSeed(seed + 2030 + i);
				perlin->setOctaveCount(6);
				perlin->setPersistence(0.6f);
				perlin->setFrequency(8.2f);
				perlin->setScale(3);
				perlin->setLacunarity(1.8f);

				wormBuilder.setModule(perlin);
				wormBuilder.setSize(1, 150);
				wormBuilder.setBounds(-3, -3, 3, 3);

				wormBuilder.setDestination(dataHor);
				wormBuilder.build();

				int x, y, z;

				if (probX == -1)
				{
					x = RandGenX(world, 10);
					z = RandGenZ(world, 10);
                    y = CaveStartY(world, x, z);
				}
				else
				{
					x = probX;
					y = probY;
					z = probZ;

					probX = -1;
					probY = -1;
					probZ = -1;
				}

				if (rand() % 3 == 0) // ground cave
				{
					y = world->groundHeight(x, z) + 2;
				}

				bool reverseX = false;
				bool reverseY = false;
				bool reverseZ = false;

				for (int j = 0; j < steps; j++)
				{


					radius = 1.5f + (rand() % 14) / 10.0f;

					if (j == (int)(steps / 2) && rand() % 3 == 0)
					{
						probX = x;
						probY = y;
						probZ = z;
					}

					if (rand() % 32 == 0)
					{
						continue;
					}

					bool haveWater = false;
					for (int xx = x - radius; xx <= x + radius; xx++)
					{
						for (int zz = z - radius; zz <= z + radius; zz++)
						{
							for (int yy = y - radius; yy <= y + radius; yy++)
							{
								if (world->GetBlock(xx, yy, zz) == IceBlock::getID() || world->GetBlock(xx, yy, zz) == WaterBlock::getID())
								{
									haveWater = true;
								}
							}
						}
					}

					if (haveWater == false)
					{
						if(!NearGenRim(world, x, z, world->CHUNK_SIZE + 4))
							world->BuildBlockSphere(radius, 0, x, y, z);

						if (rand() % 14 == 0)
						{
							radius = 1.5f + (rand() % 10) / 10.0f;
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y, z, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x + radius * 1.5f, y + radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x, y - radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
							world->BuildBlockSphere(radius, 0, x, y + radius * 1.5f, z + radius * 1.5f, RockBlock::getID());
						}
					}

					reverseX == false ? x += world->LengthDirX((dataHor[j]), (dataVer[j])) * radius * 1.5f : x -= world->LengthDirX((dataHor[j]), (dataVer[j])) * radius * 1.5f;
					reverseY == false ? y += world->LengthDirY((dataHor[j]), (dataVer[j])) * radius * 1.5f : y -= world->LengthDirY((dataHor[j]), (dataVer[j])) * radius * 1.5f;
					reverseZ == false ? z += world->LengthDirZ((dataHor[j]), (dataVer[j])) * radius * 1.5f : z -= world->LengthDirZ((dataHor[j]), (dataVer[j])) * radius * 1.5f;

					if (y <= 6)
					{
						y = 7;
						reverseY = !reverseY;
					}

					BounceCaveXZ(world, x, z, reverseX, reverseZ);
				}
			}
			delete[] dataVer;
			delete[] dataHor;
		}

		initDirt(WORLD_SIZE, world);
		initGravel(WORLD_SIZE, world);
		//initErosion(WORLD_HEIGHT, world);

		loading->readiness = 80;
		loading->stateName = 4; // trees planting

		DecorateSpawnRegion(world);

		loading->readiness = 85;
		loading->stateName = 5; // ore placing

		initBedrock(WORLD_SIZE, world);

		loading->readiness = 90;
		loading->stateName = 6;

		world->initWorldBlocksLight();

		loading->readiness = 100;
		loading->stateName = 7;

		initLavaLakes(WORLD_SIZE, world);
		initWaterLakes(WORLD_SIZE, world);
		initOre(WORLD_SIZE, world, CoalOre::getID(), 0.83, 2, 80, 3);
		initOre(WORLD_SIZE, world, IronOre::getID(), 0.57, 2, 61, 3);
		initOre(WORLD_SIZE, world, GoldBlock::getID(), 0.25, 2, 30, 2);
		initOre(WORLD_SIZE, world, DiamondOre::getID(), 0.094, 1, 15, 2);
		initOre(WORLD_SIZE,world,EmeraldOre::getID(),0.02,2,30,1);
		initOre(WORLD_SIZE, world, LapisOre::getID(), 0.13, 1, 34, 3);
		initOre(WORLD_SIZE, world, RedstoneOre::getID(), 0.6, 1, 14, 3);

		initDungeons(WORLD_SIZE, world);

		world->SpawnStartAnimals(2, 1);

		Vector3 newPlayerSpawnPosition;
		if (PickDryOverworldSpawn(world, newPlayerSpawnPosition))
			world->SetPlayerSpawnPosition(newPlayerSpawnPosition);
		else
			world->SetPlayerSpawnPosition(Vector3(WORLD_MID + 0.5f, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID + 0.5f));

		delete perlin;
	}
    if(worldType == SUPERFLAT)
    {
        loading->readiness = 1;
        loading->stateName = 1;
        // The same column the streamer builds once you walk out of the spawn ring: bedrock, three
        // dirt, grass. The old loop filled only genMin..genMax with a different slab, so the world
        // changed shape at the edge of the first area.
        int cs = world->CHUNK_SIZE;
        if(cs < 1)
            cs = 16;
        for (int cx = world->genMinX / cs; cx < world->genMaxX / cs; cx++)
        {
            loading->readiness = ((float)(cx * cs) / WORLD_SIZE) * 50 + 1;
            for (int cz = world->genMinZ / cs; cz < world->genMaxZ / cs; cz++)
            {
                ChunkColumn* col = world->EnsureColumn(cx, cz, false);
                if(col == NULL)
                    continue;
                GenerateColumn(world, cx, cz);
                col->generated = true;
                col->decorated = true;
                col->surfaceReady = true;
            }
        }
        loading->stateName = 7;
        world->initWorldBlocksLight();
        world->SetPlayerSpawnPosition(Vector3(WORLD_MID, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID));
    }
	if (worldType == FlatNETHER)
	{
		loading->readiness = 1;
		loading->stateName = 1;
		// A column at a time, through the same function the streamed columns use, so the spawn
		// region and everything beyond it are the same nether. This branch used to build a flat
		// slab eight blocks thick here while GenerateColumn built a full column out there.
		int cs = world->CHUNK_SIZE;
		for (int cx = world->genMinX / cs; cx < world->genMaxX / cs; cx++)
		{
			loading->readiness = ((float)(cx * cs) / WORLD_SIZE) * 50 + 1;
			for (int cz = world->genMinZ / cs; cz < world->genMaxZ / cs; cz++)
				GenerateNetherColumn(world, cx, cz);
		}
		loading->stateName = 7;
		loading->stateName = 90;
		world->initWorldBlocksLight();
		// Deliberately not groundHeight(): that scans down from the top of the world, so under a
		// bedrock ceiling it returns the ceiling and the player is placed on top of the world.
		int spawnX = WORLD_MID, spawnY = 64, spawnZ = WORLD_MID;
		if (!FindNetherSpawn(world, spawnX, spawnY, spawnZ))
		{
			// No real room anywhere near the middle: make one, rather than dropping the player into
			// whatever happens to be there. Sized like the one the finder looks for.
			for (int dx = -1; dx <= 1; dx++)
			{
				for (int dz = -1; dz <= 1; dz++)
				{
					world->GetBlock(WORLD_MID + dx, spawnY - 1, WORLD_MID + dz) = Netherrack::getID();
					for (int dy = 0; dy < 4; dy++)
						world->GetBlock(WORLD_MID + dx, spawnY + dy, WORLD_MID + dz) = 0;
				}
			}
		}
		world->SetPlayerSpawnPosition(Vector3(spawnX, spawnY + world->playerGrowth - 0.05f, spawnZ));
#if MC_NETHER_PROBE
		// What the generator actually produced for the spawn region. "It looks like the nether" would
		// not catch an all-solid world, one that is all lava, or a spawn inside the lava sea; these
		// numbers would. Temporary -- see MC_NETHER_PROBE in DebugConfig.h.
		{
			int air = 0, netherrackCount = 0, lava = 0, glowstone = 0, soulsand = 0, quartz = 0, other = 0;
			int bandTotal[8] = {0};
			int bandOpen[8] = {0};
			int h = world->WORLD_HEIGHT;
			for (int x = world->genMinX; x < world->genMaxX; x++)
			{
				for (int z = world->genMinZ; z < world->genMaxZ; z++)
				{
					for (int y = 1; y < h; y++)
					{
						block_t b = world->GetBlock(x, y, z);
						if (b == 0) air++;
						else if (b == Netherrack::getID()) netherrackCount++;
						else if (b == Lava::getID()) lava++;
						else if (b == GlowstoneBlock::getID()) glowstone++;
						else if (b == Soulsand::getID()) soulsand++;
						else if (b == NetherQuartzOre::getID()) quartz++;
						else other++;
						int band = (y * 8) / h;
						if (band > 7) band = 7;
						bandTotal[band]++;
						if (b == 0 || b == Lava::getID()) bandOpen[band]++;
					}
				}
			}
			Aurora::Utils::Logger::Instance()->LogMessage("[netherprobe] region x%d..%d z%d..%d y1..%d\n",
				world->genMinX, world->genMaxX, world->genMinZ, world->genMaxZ, h - 1);
			Aurora::Utils::Logger::Instance()->LogMessage(
				"[netherprobe] air=%d netherrack=%d lava=%d glowstone=%d soulsand=%d quartz=%d other=%d\n",
				air, netherrackCount, lava, glowstone, soulsand, quartz, other);
			for (int b = 0; b < 8; b++)
				Aurora::Utils::Logger::Instance()->LogMessage("[netherprobe] band y%3d..%3d open=%d%%\n",
					(b * h) / 8, ((b + 1) * h) / 8 - 1, bandTotal[b] ? (bandOpen[b] * 100) / bandTotal[b] : 0);
			Aurora::Utils::Logger::Instance()->LogMessage("[netherprobe] spawn %d %d %d\n", spawnX, spawnY, spawnZ);
			// The pocket the player wakes up in, as a 5x5 map five levels around the spawn: '#' solid,
			// '.' air. A one-wide shaft is the failure mode this exists to catch -- it passes any block
			// count and is unplayable to stand in.
			for (int lvl = spawnY - 1; lvl <= spawnY + 3; lvl++)
			{
				char row[64];
				int p = 0;
				for (int dz = -2; dz <= 2; dz++)
				{
					for (int dx = -2; dx <= 2; dx++)
						row[p++] = (world->GetBlock(spawnX + dx, lvl, spawnZ + dz) == 0) ? '.' : '#';
					row[p++] = ' ';
				}
				row[p] = 0;
				Aurora::Utils::Logger::Instance()->LogMessage("[netherprobe] y=%3d (%+d) %s\n", lvl, lvl - spawnY, row);
			}
		}
#endif
	}
	if (worldType == FlatSnowyTaiga)
	{
		bool snowBiomeIncluded = true;
		bool snowBiomeSuperLarge = true;
		loading->readiness = 1;
		loading->stateName = 1;
		int superflatWorldHeight = 46;
		for (int x = world->genMinX; x < world->genMaxX; x++)
		{
			loading->readiness = ((float)x / WORLD_SIZE) * 50 + 1;
			for (int z = world->genMinZ; z < world->genMaxZ; z++)
			{
				for (int y = 0; y <= superflatWorldHeight; y++)
				{
					if (y == 2)
					{
						world->GetBlock(x, y, z) = bedrock::getID(); // bedrock
					}
					else
					{
						world->GetBlock(x, y, z) = bedrock::getID();
						if (rand() % 384 == 44)
						{
							//world->GetBlock(x,y,z) = 41 + rand() % 5; // stuff for survival mod
						}

						if (y >= superflatWorldHeight - 2)
						{
							world->GetBlock(x, y, z) = DirtBlock::getID(); // Dirt
							if (rand() % 384 == 0)
							{
								//world->GetBlock(x,y,z) = WoodBlock::getID(); // stuff for survival mod
							}
						}
						if (y == superflatWorldHeight)
						{
							world->GetBlock(x, y, z) = SnowSoil::getID();
						}
					}
				}
			}
		}
		loading->stateName = 7;
		loading->stateName = 90;
		world->initWorldBlocksLight();
		world->SetPlayerSpawnPosition(Vector3(WORLD_MID, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID));
	}
	if (worldType == FlatDesertLakes)
	{
		loading->readiness = 1;
		loading->stateName = 1;
		int superflatWorldHeight = 46;
		for (int x = world->genMinX; x < world->genMaxX; x++)
		{
			loading->readiness = ((float)x / WORLD_SIZE) * 50 + 1;
			for (int z = world->genMinZ; z < world->genMaxZ; z++)
			{
				for (int y = 0; y <= superflatWorldHeight; y++)
				{
					if (y == 2)
					{
						world->GetBlock(x, y, z) = bedrock::getID(); // bedrock
					}
					else
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
						if (rand() % 384 == 44)
						{
							//world->GetBlock(x,y,z) = 41 + rand() % 5; // stuff for survival mod
						}

						if (y >= superflatWorldHeight - 2)
						{
							world->GetBlock(x, y, z) = SandStone::getID(); // Dirt
							if (rand() % 384 == 0)
							{
								//world->GetBlock(x,y,z) = WoodBlock::getID(); // stuff for survival mod
							}
						}
						if (y == superflatWorldHeight)
						{
							world->GetBlock(x, y, z) = SandBlock::getID();
						}
					}
				}
			}
		}
		loading->stateName = 7;
		loading->stateName = 90;
		world->initWorldBlocksLight();
		world->SetPlayerSpawnPosition(Vector3(WORLD_MID, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID));
	}
	if (worldType == FlatOcean)
	{
		loading->readiness = 1;
		loading->stateName = 1;
		int superflatWorldHeight = 32;
		for (int x = world->genMinX; x < world->genMaxX; x++)
		{
			loading->readiness = ((float)x / WORLD_SIZE) * 50 + 1;
			for (int z = world->genMinZ; z < world->genMaxZ; z++)
			{
				for (int y = 0; y <= superflatWorldHeight; y++)
				{
					if (y == 2)
					{
						world->GetBlock(x, y, z) = bedrock::getID();
					}
					if (y == 3)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 4)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 5)
					{
						world->GetBlock(x, y, z) = RockBlock::getID(); 
					}
					if (y == 6)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 7)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 8)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 9)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 10)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 11)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 12)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 13)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 14)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 15)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 16)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 17)
					{
						world->GetBlock(x, y, z) = RockBlock::getID();
					}
					if (y == 18)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 19)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 20)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 21)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 22)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 23)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 24)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 25)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 26)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 27)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 28)
					{
						world->GetBlock(x, y, z) = DirtBlock::getID();
					}
					if (y == 29)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 30)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 31)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 32)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 33)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 34)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 35)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
					if (y == 36)
					{
						world->GetBlock(x, y, z) = WaterBlock::getID();
					}
				}
			}
		}
		loading->stateName = 7;
		loading->stateName = 90;
		world->initWorldBlocksLight();
		world->SetPlayerSpawnPosition(Vector3(WORLD_MID, world->groundHeight(WORLD_MID, WORLD_MID) + world->playerGrowth - 0.05f + 1, WORLD_MID));
	}
    loading->KillLoadingScreen();
    delete loading;
    world->MarkAllColumnsGenerated();
#if MC_DEBUG_MODE
    if(world->lastVillageValid && world->dimension != 1)
    {
        int doors = 0, people = 0, cap = 0;
        Villager::CountVillageRoom(world,
            (float)world->lastVillageX + 0.5f, (float)world->lastVillageY, (float)world->lastVillageZ + 0.5f,
            &doors, &people, &cap);
        MC_DEBUG_LOG("village room final seed=%u doors=%d cap=%d people=%d room=%s passive=%d/%d heapFreeKB=%d\n",
            world->worldSeed, doors, cap, people, (people < cap) ? "yes" : "no",
            world->PassiveMobCount(), world->PassiveMobCap(), CraftWorld::HeapFreeKB());
    }
#endif
}

#if MC_DEBUG_MODE
void WorldGenerator::DebugPlaceAt(CraftWorld *world, int wx, int wz)
{
    VillageGen::ForcePlaceAt(world, this, wx, wz);
}

#endif
float WorldGenerator::InterpolateBiomeNoise(int wx, int wz)
{
	float q1, q2, q3, q4, xinterp, yinterp, r1, r2, r3;
	int minx, maxx, minz, maxz;

	minx = floor(wx/8.0f);
	maxx = ceil(wx/8.0f);

	minz = floor(wz/8.0f);
	maxz = ceil(wz/8.0f);

	q1 = (GetValue2D3(minx,minz,1,0.1f,1.0f)+1.0f)/2.0f;
	q2 = (GetValue2D3(maxx,minz,1,0.1f,1.0f)+1.0f)/2.0f;
	q3 = (GetValue2D3(minx,maxz,1,0.1f,1.0f)+1.0f)/2.0f;
	q4 = (GetValue2D3(maxx,maxz,1,0.1f,1.0f)+1.0f)/2.0f;

	xinterp = (wx/8.0f - minx);
	yinterp = (wz/8.0f - minz);

	r1 = func1.Linear(q1,q2,xinterp);
	r2 = func1.Linear(q3,q4,xinterp);

	r3 = func1.Linear(r1,r2,yinterp);

    if(r3 > 1)
    {
        r3 = 1.0f;
    }

    if(r3 < 0)
    {
        r3 = 0.0f;
    }

	return r3;
}

float WorldGenerator::InterpolateMoistureNoise(int wx, int wz)
{
	float q1, q2, q3, q4, xinterp, yinterp, r1, r2, r3;
	int minx, maxx, minz, maxz;

	minx = floor(wx/6.0f);
	maxx = ceil(wx/6.0f);

	minz = floor(wz/6.0f);
	maxz = ceil(wz/6.0f);

    q1 = (GetValue2D2(minx,minz,1,0.1f,1.0f)*2)+0.3f;
	q2 = (GetValue2D2(maxx,minz,1,0.1f,1.0f)*2)+0.3f;
	q3 = (GetValue2D2(minx,maxz,1,0.1f,1.0f)*2)+0.3f;
	q4 = (GetValue2D2(maxx,maxz,1,0.1f,1.0f)*2)+0.3f;


	xinterp = (wx/6.0f - minx);
	yinterp = (wz/6.0f - minz);

	r1 = func1.Linear(q1,q2,xinterp);
	r2 = func1.Linear(q3,q4,xinterp);

	r3 = func1.Linear(r1,r2,yinterp);

    if(r3 > 1)
    {
        r3 = 1.0f;
    }

    if(r3 < 0)
    {
        r3 = 0.0f;
    }

	return r3;
}

void WorldGenerator::PrepareColumnNoise(int x0, int z0, int chunkSize)
{
    noiseGridOn = false;
    if(chunkSize <= 0 || chunkSize > 16)
        return;
    const int x1 = x0 + chunkSize - 1;
    const int z1 = z0 + chunkSize - 1;

    elevX0 = (int)floor(x0 / 4.0f);
    elevZ0 = (int)floor(z0 / 4.0f);
    elevNX = (int)ceil(x1 / 4.0f) - elevX0 + 1;
    elevNZ = (int)ceil(z1 / 4.0f) - elevZ0 + 1;
    roughX0 = (int)floor(x0 / 2.0f);
    roughZ0 = (int)floor(z0 / 2.0f);
    roughNX = (int)ceil(x1 / 2.0f) - roughX0 + 1;
    roughNZ = (int)ceil(z1 / 2.0f) - roughZ0 + 1;
    if(elevNX <= 0 || elevNZ <= 0 || elevNX > 8 || elevNZ > 8)
        return;
    if(roughNX <= 0 || roughNZ <= 0 || roughNX > 12 || roughNZ > 12)
        return;

    for(int iz = 0; iz < elevNZ; iz++)
        for(int ix = 0; ix < elevNX; ix++)
            elevGrid[ix][iz] = GetValue2D(elevX0 + ix, elevZ0 + iz, 1, 0.1f, 1.0f);
    for(int iz = 0; iz < roughNZ; iz++)
        for(int ix = 0; ix < roughNX; ix++)
            roughGrid[ix][iz] = GetValue2D(roughX0 + ix, roughZ0 + iz, 3, 0.1f, 1.0f);
    noiseGridOn = true;
}

float WorldGenerator::SampleElevation(int ix, int iz)
{
    if(noiseGridOn)
    {
        const int dx = ix - elevX0;
        const int dz = iz - elevZ0;
        if((unsigned)dx < (unsigned)elevNX && (unsigned)dz < (unsigned)elevNZ)
            return elevGrid[dx][dz];
    }
    return GetValue2D(ix, iz, 1, 0.1f, 1.0f);
}

float WorldGenerator::SampleRoughness(int ix, int iz)
{
    if(noiseGridOn)
    {
        const int dx = ix - roughX0;
        const int dz = iz - roughZ0;
        if((unsigned)dx < (unsigned)roughNX && (unsigned)dz < (unsigned)roughNZ)
            return roughGrid[dx][dz];
    }
    return GetValue2D(ix, iz, 3, 0.1f, 1.0f);
}

float WorldGenerator::InterpolateElevationNoise(int wx, int wz)
{
	float q1, q2, q3, q4, xinterp, yinterp, r1, r2, r3;
	int minx, maxx, minz, maxz;

	minx = floor(wx/4.0f);
	maxx = ceil(wx/4.0f);

	minz = floor(wz/4.0f);
	maxz = ceil(wz/4.0f);

	q1 = SampleElevation(minx,minz);
	q2 = SampleElevation(maxx,minz);
	q3 = SampleElevation(minx,maxz);
	q4 = SampleElevation(maxx,maxz);

	xinterp = (wx/4.0f - minx);
	yinterp = (wz/4.0f - minz);

	r1 = func1.Linear(q1,q2,xinterp);
	r2 = func1.Linear(q3,q4,xinterp);

	r3 = func1.Linear(r1,r2,yinterp);

	return r3;
}

float WorldGenerator::InterpolateRoughnessNoise(int wx, int wz)
{
	float q1, q2, q3, q4, xinterp, yinterp, r1, r2, r3;
	int minx, maxx, minz, maxz;

	minx = floor(wx/2.0f);
	maxx = ceil(wx/2.0f);

	minz = floor(wz/2.0f);
	maxz = ceil(wz/2.0f);

	q1 = SampleRoughness(minx,minz);
	q2 = SampleRoughness(maxx,minz);
	q3 = SampleRoughness(minx,maxz);
	q4 = SampleRoughness(maxx,maxz);

	xinterp = (wx/2.0f - minx);
	yinterp = (wz/2.0f - minz);

	r1 = func1.Linear(q1,q2,xinterp);
	r2 = func1.Linear(q3,q4,xinterp);

	r3 = func1.Linear(r1,r2,yinterp);

	return r3;
}

void WorldGenerator::ClimateAt(int x, int z, float& temp, float& moist)
{
    // A slow jitter keeps borders wavy rather than ruler-straight, at ~90-block scale so the
    // surface does not speckle block by block.
    float jitter = GetValue2D(x + 2048, z - 2048, 2, 0.18f, 0.16f);
    temp = GetValue2D3(x + 8192, z - 8192, 1, 0.016f, 1.0f) + jitter * 0.55f;
    // Moisture from the 3D field at a fixed slice. The engine's three 2D fields share a single
    // permutation table (SimplexNoise::setSeed overwrites the global), so two 2D fields sampled
    // anywhere still track each other -- measured: only 14% of hot spots were dry, so deserts
    // almost never formed. The 3D gradients decorrelate it (44%).
    moist = GetValue3D(x - 8192, 37, z + 6144, 1, 0.020f, 1.0f) + jitter * 0.3f;
}

float WorldGenerator::MountainFieldAt(int x, int z)
{
    return GetValue2D(x + 16384, z + 4096, 2, 0.028f, 1.0f);
}

float WorldGenerator::RidgeBandAt(int x, int z)
{
    // Wide band: the lift is spread over ~55 blocks of foothills. The 0.18 band
    // rose 6-12 blocks in ~8 cells and read as a dirt wall along the ridge.
    float t = (0.40f - fabsf(MountainFieldAt(x, z))) / 0.40f;
    if(t < 0.0f) t = 0.0f;
    if(t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

float WorldGenerator::RidgeFactorAt(int x, int z)
{
    // ...and a mask decides whether this part of the world is a mountain region at all, so the
    // ranges are a few distinct massifs rather than rocky hills along every ridge. Without it,
    // the ridge field alone made 22.7% of the world "mountains" that only reached y=112.
    return RidgeBandAt(x, z) * MassifMaskAt(x, z);
}

float WorldGenerator::MassifMaskAt(int x, int z)
{
    // Deliberately biased so most of the world is 0 and only a few regions rise. The ramp has to
    // be wide: a narrow one turned the edge of every massif into a 28-block wall, so the range
    // fades in over ~60-80 blocks of foothills instead.
    float v = GetValue2D(x - 9001, z + 4490, 3, 0.045f, 1.0f);
    float t = (v - 0.10f) / 0.55f;
    if(t < 0.0f) t = 0.0f;
    if(t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static void BiomeShape(int biome, float& base, float& amp, float& ridge, float& contAmp)
{
    // sea level is 58. Bases sit well above it: water is a separate basin field, not
    // "whatever dips below 58", so hills cannot cut 1-block canals through the land.
    // `ridge` is unused by the height now (the range is a continuous lift off RidgeFactorAt);
    // it stays so the blend signature does not change.
    base = 64.0f; amp = 5.5f; ridge = 0.0f; contAmp = 6.0f;
    switch(biome)
    {
        case WorldGenerator::BIOME_FOREST:    base = 65.0f; amp = 9.5f; contAmp = 6.5f; break;
        case WorldGenerator::BIOME_DESERT:    base = 66.0f; amp = 5.0f; contAmp = 4.0f; break;
        case WorldGenerator::BIOME_SNOW:      base = 64.0f; amp = 8.5f; contAmp = 6.0f; break;
        case WorldGenerator::BIOME_SWAMP:     base = 61.0f; amp = 1.5f; contAmp = 2.0f; break;
        case WorldGenerator::BIOME_MOUNTAINS: base = 68.0f; amp = 14.0f; contAmp = 6.0f; break;
        default: break;
    }
}

float WorldGenerator::SeaFieldAt(int x, int z)
{
    // A broad coastline with smaller bays. Bias slightly toward connected land.
    return 0.08f + GetValue2D2(x - 4096, z - 4096, 3, 0.025f, 1.0f) / 1.75f;
}

float WorldGenerator::LakeFieldAt(int x, int z)
{
    return GetValue2D3(x + 3072, z - 5120, 1, 0.034f, 1.0f);
}

float WorldGenerator::WaterDepression(int x, int z, int biome)
{
    float sea = SeaFieldAt(x, z);
    float dep = 0.0f;
    if(sea < -0.30f)
        dep = 5.0f + (-0.30f - sea) * 20.0f;
    else if(sea < -0.20f)
        dep = (-0.20f - sea) / 0.10f * 5.0f;

    float lakeNeed = 0.64f;
    if(biome == BIOME_SWAMP)
        lakeNeed = 0.44f;
    else if(biome == BIOME_DESERT)
        lakeNeed = 0.80f;
    else if(biome == BIOME_MOUNTAINS)
        lakeNeed = 0.88f;
    float lake = LakeFieldAt(x, z);
    if(lake > lakeNeed)
    {
        float ldep = 2.8f + (lake - lakeNeed) * 7.0f;
        if(ldep > dep)
            dep = ldep;
    }
    return dep;
}

void WorldGenerator::BiomeHeightParams(int x, int z, float& base, float& amp, float& ridge, float& contAmp)
{
    const int cell = 64;
    int gx = ChunkFloorDiv(x, cell);
    int gz = ChunkFloorDiv(z, cell);
    if(!paramCellValid || paramCellX != gx || paramCellZ != gz)
    {
        for(int j = 0; j <= 1; j++)
            for(int i = 0; i <= 1; i++)
            {
                float* p = paramNode[i][j];
                // worldType does not affect the shape grid: single-biome world types pin the
                // biome in BiomeAt, and their shapes are close enough to blend the same way.
                BiomeShape(BiomeAt((gx + i) * cell, (gz + j) * cell, -1), p[0], p[1], p[2], p[3]);
            }
        paramCellX = gx;
        paramCellZ = gz;
        paramCellValid = true;
    }
    float fx = (x - gx * cell) / (float)cell;
    float fz = (z - gz * cell) / (float)cell;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    base = amp = ridge = contAmp = 0.0f;
    float* out[4] = { &base, &amp, &ridge, &contAmp };
    for(int k = 0; k < 4; k++)
    {
        float top = paramNode[0][0][k] * (1.0f - fx) + paramNode[1][0][k] * fx;
        float bot = paramNode[0][1][k] * (1.0f - fx) + paramNode[1][1][k] * fx;
        *out[k] = top * (1.0f - fz) + bot * fz;
    }
}

float WorldGenerator::HashUnit(int x, int z, int salt)
{
    unsigned int h = (unsigned int)x * 374761393u + (unsigned int)z * 668265263u
                   + (unsigned int)genSeed * 974634239u + (unsigned int)salt * 2654435761u;
    h ^= h >> 13;
    h *= 1274126177u;
    h ^= h >> 16;
    return (float)(h >> 8) / 16777216.0f;
}

// Old-terrain seam: if a neighbouring column resident in memory came from an older generator
// (fileGenVersion below current), ease this column's heights to its edge height over 8 blocks.
// Best effort by design: it only applies when that neighbour is resident right now.
int WorldGenerator::BlendBorderHeight(CraftWorld *world, int x, int z, int height, int chunkSize)
{
    if(!world || chunkSize <= 0)
        return height;
    const int cx = ChunkFloorDiv(x, chunkSize);
    const int cz = ChunkFloorDiv(z, chunkSize);
    const int lx = x - cx * chunkSize;
    const int lz = z - cz * chunkSize;
    const int width = 8;
    int bestD = width;
    int edgeH = 0;
    bool found = false;
    // west / east / north / south neighbour edges
    static const int dirs[4][4] = { {-1, 0, 0, 0}, {1, 0, 1, 0}, {0, -1, 0, 1}, {0, 1, 1, 1} };
    for(int d = 0; d < 4; d++)
    {
        int dist = (d == 0) ? lx : (d == 1) ? (chunkSize - 1 - lx) : (d == 2) ? lz : (chunkSize - 1 - lz);
        if(dist >= bestD)
            continue;
        ChunkColumn* n = world->FindColumn(cx + dirs[d][0], cz + dirs[d][1]);
        if(!n || !n->generated || n->fileGenVersion <= 0 || n->fileGenVersion >= kTerrainGenVersion)
            continue;
        int ex = (d == 0) ? x - 1 : (d == 1) ? x + 1 : x;
        int ez = (d == 2) ? z - 1 : (d == 3) ? z + 1 : z;
        int eh = world->groundHeightExcept(ex, ez, Snow2::getID());
        if(eh <= 0)
            continue;
        bestD = dist;
        edgeH = eh;
        found = true;
    }
    if(!found)
        return height;
    float t = (bestD + 1) / (float)(width + 1);
    t = t * t * (3.0f - 2.0f * t);
    return (int)floorf(edgeH + (height - edgeH) * t + 0.5f);
}

const WorldGenerator::HeightNode& WorldGenerator::HeightNodeRef(int gx, int gz)
{
    HeightNode& n = heightNodes[(gx & 7) | ((gz & 7) << 3)];
    if(n.valid && n.gx == gx && n.gz == gz)
        return n;
    float sea = 0.0f, lake = 0.0f;
    const float h = RawTerrainHeight(gx * kNodeStep, gz * kNodeStep, &sea, &lake);
    n.gx = gx;
    n.gz = gz;
    n.h = h;
    n.sea = sea;
    n.lake = lake;
    n.valid = true;
    return n;
}

float WorldGenerator::HeightNodeAt(int gx, int gz)
{
    return HeightNodeRef(gx, gz).h;
}

void WorldGenerator::SampleSeaLake(int x, int z, float& outSea, float& outLake)
{
    const int gx = ChunkFloorDiv(x, kNodeStep);
    const int gz = ChunkFloorDiv(z, kNodeStep);
    const float fx = (x - gx * kNodeStep) * (1.0f / (float)kNodeStep);
    const float fz = (z - gz * kNodeStep) * (1.0f / (float)kNodeStep);
    const HeightNode& n00 = HeightNodeRef(gx, gz);
    const HeightNode& n10 = HeightNodeRef(gx + 1, gz);
    const HeightNode& n01 = HeightNodeRef(gx, gz + 1);
    const HeightNode& n11 = HeightNodeRef(gx + 1, gz + 1);
    const float sTop = n00.sea + (n10.sea - n00.sea) * fx;
    const float sBot = n01.sea + (n11.sea - n01.sea) * fx;
    outSea = sTop + (sBot - sTop) * fz;
    const float lTop = n00.lake + (n10.lake - n00.lake) * fx;
    const float lBot = n01.lake + (n11.lake - n01.lake) * fx;
    outLake = lTop + (lBot - lTop) * fz;
}

void WorldGenerator::ClimateNodeAt(int gx, int gz, float& temp, float& wet, float& rf)
{
    ClimateNode& n = climateNodes[(gx & 7) | ((gz & 7) << 3)];
    if(!(n.valid && n.gx == gx && n.gz == gz))
    {
        float t, w;
        ClimateAt(gx * kNodeStep, gz * kNodeStep, t, w);
        n.rf = RidgeFactorAt(gx * kNodeStep, gz * kNodeStep);
        n.temp = t;
        n.wet = w;
        n.gx = gx;
        n.gz = gz;
        n.valid = true;
    }
    temp = n.temp;
    wet = n.wet;
    rf = n.rf;
}

int WorldGenerator::DefaultTerrainHeight(int x, int z, int worldHeight, int worldType)
{
    (void)worldType;
    const int gx = ChunkFloorDiv(x, kNodeStep);
    const int gz = ChunkFloorDiv(z, kNodeStep);
    const float fx = (x - gx * kNodeStep) / (float)kNodeStep;
    const float fz = (z - gz * kNodeStep) / (float)kNodeStep;
    const float h00 = HeightNodeAt(gx, gz);
    const float h10 = HeightNodeAt(gx + 1, gz);
    const float h01 = HeightNodeAt(gx, gz + 1);
    const float h11 = HeightNodeAt(gx + 1, gz + 1);
    const float top = h00 + (h10 - h00) * fx;
    const float bot = h01 + (h11 - h01) * fx;
    int Height = (int)floorf(top + (bot - top) * fz + 0.5f);
    if(Height < 4)
        Height = 4;
    if(Height >= worldHeight - 2)
        Height = worldHeight - 3;
    return Height;
}

float WorldGenerator::RawTerrainHeight(int x, int z, float* outSea, float* outLake)
{
    // Sample continuous terrain and drainage at shared height nodes.
    float base, amp, ridgeUnused, contAmp;
    BiomeHeightParams(x, z, base, amp, ridgeUnused, contAmp);
    const float sl = 58.0f;

    float sea = SeaFieldAt(x, z);
    if(outSea) *outSea = sea;
    float continent = sea < 0.0f ? 0.0f : sea;
    float hills = GetValue2D(x, z, 4, 0.06f, 1.0f) / 1.875f;            // ~270-block swells
    float rolls = GetValue2D(x + 777, z - 333, 2, 0.26f, 1.0f) / 1.5f;  // ~60-block rolls
    float detail = GetValue2D3(x, z, 2, 0.50f, 1.0f) / 1.5f;            // ~32-block bumps
    float land = base + continent * contAmp + hills * amp + rolls * amp * 0.83f + detail * (1.5f + amp * 0.16f);

    float rf = RidgeFactorAt(x, z);
    float band = RidgeBandAt(x, z);
    if(band > 0.0f)
    {
        float ridgeMod = 0.72f + 0.55f * GetValue2D2(x + 4096, z - 12288, 1, 0.021f, 1.0f);
        if(ridgeMod < 0.35f) ridgeMod = 0.35f;
        if(ridgeMod > 1.2f) ridgeMod = 1.2f;
        // Crags only on the range, biased up so peaks stand out instead of pits.
        float rough = GetValue2D3(x - 999, z + 555, 3, 0.22f, 1.0f) / 1.75f;
        // Keep isolated high ranges and break up long uniform ridge lines.
        land += band * band * 10.0f * ridgeMod;
        land += rf * (0.45f + 0.55f * rf) * (42.0f * ridgeMod + (rough + 0.35f) * 26.0f);
    }
    if(land < sl + 1.0f)
        land = sl + 1.0f;

    float h = land;
    // Shape a wide floodplain and a narrower channel along a winding noise contour.
    // Fade into foothills before the terrain gets steep.
    float river = 0.0f;
    if(land < sl + 24.0f && sea > -0.30f)
    {
        float dist = fabsf(GetValue2D2(x + 1359, z - 7561, 3, 0.043f, 1.0f) / 1.75f);
        float bank = 1.0f - dist / 0.21f;
        if(bank > 0.0f)
        {
            float low = (sl + 24.0f - land) / 12.0f;
            if(low > 1.0f) low = 1.0f;
            river = bank * bank * (3.0f - 2.0f * bank) * low * low * (3.0f - 2.0f * low);
            h += (sl - 4.0f - land) * river;
        }
    }
    float seaW = (-0.12f - sea) / 0.18f;
    if(seaW > 0.0f)
    {
        if(seaW > 1.0f) seaW = 1.0f;
        seaW = seaW * seaW * (3.0f - 2.0f * seaW);
        float seaFloor = sl - 4.0f - (sea < -0.30f ? (-0.30f - sea) * 22.0f : 0.0f);
        h = h * (1.0f - seaW) + seaFloor * seaW;
    }
    // Lakes stay off the ranges: a lake blend from y 100 is a pit, not a lake.
    float lake = LakeFieldAt(x, z);
    if(outLake) *outLake = lake > river * 0.72f ? lake : river * 0.72f;
    const float lakeNeed = 0.62f;
    float lakeW = (lake - (lakeNeed - 0.10f)) / 0.18f;
    if(lakeW > 0.0f && rf < 1.0f)
    {
        if(lakeW > 1.0f) lakeW = 1.0f;
        lakeW = lakeW * lakeW * (3.0f - 2.0f * lakeW) * (1.0f - rf);
        float lakeFloor = sl - 2.5f - (lake > lakeNeed ? (lake - lakeNeed) * 9.0f : 0.0f);
        float l = land * (1.0f - lakeW) + lakeFloor * lakeW;
        if(l < h)
            h = l;
    }
    return h;
}

int WorldGenerator::SurfaceHeightAt(int x, int z, int worldType, int worldHeight)
{
    if(worldType == SUPERFLAT || worldType == FlatDesertLakes || worldType == FlatSnowyTaiga || worldType == FlatOcean)
        return 4;
    return DefaultTerrainHeight(x, z, worldHeight, worldType);
}

int WorldGenerator::BiomeAt(int x, int z, int worldType)
{
    if(worldType == SnowyTaiga || worldType == FlatSnowyTaiga)
        return BIOME_SNOW;
    if(worldType == DesertLakes || worldType == FlatDesertLakes)
        return BIOME_DESERT;

    // Climate is interpolated off the 4-block node grid like the height.
    const int gx = ChunkFloorDiv(x, kNodeStep);
    const int gz = ChunkFloorDiv(z, kNodeStep);
    const float fx = (x - gx * kNodeStep) / (float)kNodeStep;
    const float fz = (z - gz * kNodeStep) / (float)kNodeStep;
    float t[4], w[4], r[4];
    ClimateNodeAt(gx, gz, t[0], w[0], r[0]);
    ClimateNodeAt(gx + 1, gz, t[1], w[1], r[1]);
    ClimateNodeAt(gx, gz + 1, t[2], w[2], r[2]);
    ClimateNodeAt(gx + 1, gz + 1, t[3], w[3], r[3]);
    const float w00 = (1.0f - fx) * (1.0f - fz), w10 = fx * (1.0f - fz), w01 = (1.0f - fx) * fz, w11 = fx * fz;
    const float temp = t[0] * w00 + t[1] * w10 + t[2] * w01 + t[3] * w11;
    const float wet = w[0] * w00 + w[1] * w10 + w[2] * w01 + w[3] * w11;
    const float rf = r[0] * w00 + r[1] * w10 + r[2] * w01 + r[3] * w11;

    if(worldType == Forest)
    {
        if(temp < -0.55f)
            return BIOME_SNOW;
        return BIOME_FOREST;
    }

    if(temp < -0.34f)
        return BIOME_SNOW;
    // The massif gate already limits how much of the world can be a range, so this unlocks at a
    // lower ridge value than the ungated 0.82 did: the mask is the rarity control, not the
    // threshold. 0.14 measured as 10.9% mountain coverage; 0.82 with no mask was 22.7%.
    if(rf > 0.14f)
        return BIOME_MOUNTAINS;
    if(temp > 0.30f && wet < 0.0f)
        return BIOME_DESERT;
    if(wet > 0.38f && temp > 0.02f)
        return BIOME_SWAMP;
    if(wet > 0.10f)
        return BIOME_FOREST;
    return BIOME_PLAINS;
}

void WorldGenerator::PlaceDefaultTerrainColumn(CraftWorld *world, int x, int z, int worldType, int waterLevel, int worldHeight)
{
    int Height = DefaultTerrainHeight(x, z, worldHeight, worldType);
    int biome = BiomeAt(x, z, worldType);
    PlaceTerrainColumn(world, x, z, Height, biome, waterLevel, worldHeight);
}

void WorldGenerator::PlaceTerrainColumn(CraftWorld *world, int x, int z, int Height, int biome, int waterLevel, int worldHeight, ChunkColumn *col)
{
    if(!col && world->CHUNK_SIZE > 0)
        col = world->FindColumn(ChunkFloorDiv(x, world->CHUNK_SIZE), ChunkFloorDiv(z, world->CHUNK_SIZE));
    if(!col)
        return;
    const int cs = col->chunkSize;
    const int colH = col->height;
    const int maxY = (worldHeight < colH) ? worldHeight : colH;
    const int lx = x - col->cx * cs;
    const int lz = z - col->cz * cs;
    if((unsigned)lx >= (unsigned)cs || (unsigned)lz >= (unsigned)cs)
        return;

    // patch noise breaks up shorelines / river beds so they are not one material
    float patch = GetValue2D2(x, z, 2, 0.35f, 1.0f);
    bool underWater = Height < waterLevel;
    // Sand only on the coast of a real basin (the sea/lake field), not on every block that
    // happens to sit at sea level -- that painted 1-block water channels with sand banks.
    float sea = 0.0f, lake = 0.0f;
    SampleSeaLake(x, z, sea, lake);
    bool shore = !underWater && Height <= waterLevel + 2 &&
                 (sea < -0.12f || lake > 0.50f);

    const block_t bedrockId = bedrock::getID();
    const block_t rockId = RockBlock::getID();
    const block_t dirtId = DirtBlock::getID();
    const block_t grassId = GrassBlock::getID();
    const block_t sandId = SandBlock::getID();
    const block_t sandStoneId = SandStone::getID();
    const block_t clayId = ClayBlock::getID();
    const block_t gravelId = Gravel::getID();
    const block_t snowSoilId = SnowSoil::getID();
    const block_t waterId = WaterBlock::getID();
    const block_t iceId = IceBlock::getID();
    const block_t snow2Id = Snow2::getID();

    col->SetBlock(lx, 0, lz, bedrockId);
    if(maxY > 1)
        col->SetBlock(lx, 1, lz, bedrockId);
    if(maxY > 2 && (((x * 374761393) ^ (z * 668265263) ^ genSeed) & 1) == 0)
        col->SetBlock(lx, 2, lz, bedrockId);

    const int topY = (Height < maxY) ? Height : (maxY - 1);
    int curSy = -1;
    ChunkSection* curSec = 0;
    const int xzOff = lx | (lz << 8);
    for(int y = topY; y >= 2; y--)
    {
        block_t put = rockId;
        int depth = Height - y;   // 0 = surface block

        if(biome == BIOME_DESERT)
        {
            if(depth < 4)
                put = sandId;
            else if(depth < 8)
                put = sandStoneId;
            if(underWater && depth == 0 && patch > 0.3f)
                put = clayId;
        }
        else if(biome == BIOME_MOUNTAINS && depth == 0)
        {
            // bare rock on the heights, grass in the foothills, broken by the patch noise so the
            // treeline is not a contour line
            if(Height >= 84 || patch > 0.55f)
                put = rockId;
            else if(Height >= 74 && patch > 0.1f)
                put = rockId;
            else
                put = grassId;
        }
        else if(depth == 0)
        {
            if(underWater)
            {
                // sea / lake floor
                if(patch > 0.45f)
                    put = clayId;
                else if(patch < -0.35f)
                    put = gravelId;
                else if(Height < waterLevel - 6)
                    put = gravelId;
                else
                    put = sandId;
            }
            else if(shore && patch > -0.25f)
                put = sandId;
            else if(biome == BIOME_SNOW)
                put = snowSoilId;
            else
                put = grassId;
        }
        else if(depth < 4)
        {
            if((underWater || shore) && patch > -0.25f && depth < 3)
                put = sandId;
            else
                put = dirtId;
        }

        const int sy = y >> 4;
        if(sy != curSy)
        {
            curSy = sy;
            curSec = col->EnsureSection(sy);
        }
        if(curSec)
            curSec->blocks[xzOff | ((y & 15) << 4)] = put;
    }

    if(underWater)
    {
        int wTop = (waterLevel < maxY) ? waterLevel : (maxY - 1);
        for(int y = wTop; y > Height; y--)
        {
            if(y <= 0)
                continue;
            col->SetBlock(lx, y, lz, waterId);
        }
        if(biome == BIOME_SNOW && waterLevel > 0 && waterLevel < maxY)
            col->SetBlock(lx, waterLevel, lz, iceId);
    }
    else if(biome == BIOME_SNOW && Height + 1 < maxY && Height >= 0)
    {
        if(col->GetBlock(lx, Height, lz) != iceId)
            col->SetBlock(lx, Height + 1, lz, snow2Id);
    }
    else if(biome == BIOME_MOUNTAINS && Height >= 90 && Height + 1 < maxY)
    {
        // snowfields on the high rock
        if(col->GetBlock(lx, Height, lz) == rockId)
            col->SetBlock(lx, Height + 1, lz, snow2Id);
    }
}

void WorldGenerator::SetSeed(int seed)
{
	genSeed = seed;
	paramCellValid = false;
	for(int i = 0; i < 64; i++)
	{
		heightNodes[i].valid = false;
		climateNodes[i].valid = false;
	}
	func1.setSeed(seed);
	func2.setSeed(seed+500);
	func3.setSeed(seed+1000);
}

float WorldGenerator::GetValue3D(int wx, int wy, int wz, int octaves, float startFrequency, float startAmplitude)
{
	float DIVISOR = 1.0f / 16.0f;

	float x = wx * DIVISOR;
	float y = wy * DIVISOR;
	float z = wz * DIVISOR;

	float frequency = startFrequency;
	float amplitude = startAmplitude;

	float sum = 0.0f;

	for (int octave = 0; octave < octaves; octave++)
	{
		float noise = func1.sdnoise3(x * frequency, y * frequency, z * frequency,0,0,0);

		sum += amplitude * noise;
		frequency *= 2.0f;
		amplitude *= 0.5f;
	}

	return sum;
}

float WorldGenerator::GetValue2D(int wx, int wz, int octaves, float startFrequency, float startAmplitude)
{
	float DIVISOR = 1.0f / 16.0f;

	float x = wx * DIVISOR;
	float z = wz * DIVISOR;

	float frequency = startFrequency;
	float amplitude = startAmplitude;

	float sum = 0.0f;

	for (int octave = 0; octave < octaves; octave++)
	{
		float noise = func1.sdnoise2(x * frequency, z * frequency,0,0);

		sum += amplitude * noise;
		frequency *= 2.0f;
		amplitude *= 0.5f;
	}

	return sum;
}

float WorldGenerator::GetValue2D2(int wx, int wz, int octaves, float startFrequency, float startAmplitude)
{
	float DIVISOR = 1.0f / 16.0f;

	float x = wx * DIVISOR;
	float z = wz * DIVISOR;

	float frequency = startFrequency;
	float amplitude = startAmplitude;

	float sum = 0.0f;

	for (int octave = 0; octave < octaves; octave++)
	{
		float noise = func2.sdnoise2(x * frequency, z * frequency,0,0);

		sum += amplitude * noise;
		frequency *= 2.0f;
		amplitude *= 0.5f;
	}

	return sum;
}

float WorldGenerator::GetValue2D3(int wx, int wz, int octaves, float startFrequency, float startAmplitude)
{
	float DIVISOR = 1.0f / 16.0f;

	float x = wx * DIVISOR;
	float z = wz * DIVISOR;

	float frequency = startFrequency;
	float amplitude = startAmplitude;

	float sum = 0.0f;

	for (int octave = 0; octave < octaves; octave++)
	{
		float noise = func3.sdnoise2(x * frequency, z * frequency,0,0);

		sum += amplitude * noise;
		frequency *= 2.0f;
		amplitude *= 0.5f;
	}

	return sum;
}


void WorldGenerator::initErosion(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int num = 13 + rand() % 8;

    for(int i = 0; i < num; i++)
    {
        int x = RandGenX(world, 6);
        int z = RandGenZ(world, 6);
        if(NearGenRim(world, x, z, world->CHUNK_SIZE + 4))
            continue;
        int y = world->groundHeight(x,z);

        if(y <= 60)
        {
            continue;
        }

        world->BuildBlockSphere(2+rand()%3,0,x,y+rand()%2,z);

        int xx, yy, zz;
        xx = x;
        yy = y+1;
        zz = z;

        for(int j = 0; j <= 10; j++)
        {
            world->GetBlock(xx,yy,zz) = 0;
            world->GetBlock(xx,yy-2,zz) = 0;
            world->GetBlock(xx,yy-1,zz) = 0;
            world->GetBlock(xx,yy+1,zz) = 0;

            world->GetBlock(xx+1,yy,zz) = 0;
            world->GetBlock(xx+1,yy-2,zz) = 0;
            world->GetBlock(xx+1,yy-1,zz) = 0;
            world->GetBlock(xx+1,yy+1,zz) = 0;

            world->GetBlock(xx-1,yy,zz) = 0;
            world->GetBlock(xx-1,yy-2,zz) = 0;
            world->GetBlock(xx-1,yy-1,zz) = 0;
            world->GetBlock(xx-1,yy+1,zz) = 0;

            world->GetBlock(xx,yy,zz+1) = 0;
            world->GetBlock(xx,yy-2,zz+1) = 0;
            world->GetBlock(xx,yy-1,zz+1) = 0;
            world->GetBlock(xx,yy+1,zz+1) = 0;

            world->GetBlock(xx,yy,zz-1) = 0;
            world->GetBlock(xx,yy-2,zz-1) = 0;
            world->GetBlock(xx,yy-1,zz-1) = 0;
            world->GetBlock(xx,yy+1,zz-1) = 0;



            switch(rand()%2)
            {
                case 0: xx += -1+rand()%3; break;
                case 1: zz += -1+rand()%3; break;
            }
        }

        for(int x2 = x-4; x2 <= x+4; x2++)
        {
            for(int z2 = z-4; z2 <= z+4; z2++)
            {
                for(int y2 = y-5; y2 <= y+5; y2++)
                {
                    if(world->GetBlock(x2,y2,z2) == 0)
                    {
                        if(y2 <= 60)
                        {
                            world->GetBlock(x2,y2,z2) = WaterBlock::getID();
                        }
                    }
                    if(world->GetBlock(x2,y2,z2) == DirtBlock::getID())
                    {
                        if(world->GetBlock(x2,y2+1,z2) == 0)
                        {
                            world->GetBlock(x2,y2,z2) = GrassBlock::getID();
                            if(y2 <= 62)
                            {
                                world->GetBlock(x2,y2,z2) = SandBlock::getID();
                            }
                        }
                        continue;
                    }
                        if(world->GetBlock(x2,y2,z2) == RockBlock::getID())
                        {
                            if(world->GetBlock(x2,y2+1,z2) == 0)
                            {
                                if(y > 62)
                                {
                                    world->GetBlock(x2,y2+1,z2) = GrassBlock::getID();
                                }
                            }
                            continue;
                        }
                }
            }
        }
    }
}

void WorldGenerator::initLavaPools(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int num = 2 + rand() % 2;

    for(int i = 0; i < num; i++)
    {
        int x = RandGenX(world, 9);
        int z = RandGenZ(world, 9);
        int y = 0;

        while(world->groundHeight(x,z) < 70)
        {
            x = RandGenX(world, 9);
            z = RandGenZ(world, 9);
        }
        y = world->groundHeight(x,z);

        if(rand() % 100 > 40)
        {
            world->BuildBlockSphere(3,0,x,y+2,z);
            world->BuildBlockSphere(3,112,x,y,z,1);
            world->BuildBlockSphere(3,112,x,y,z,2);
            world->BuildBlockSphere(3,112,x,y,z,3);
            world->BuildBlockSphere(3,112,x,y,z,7);
        }
        else
        {
            world->BuildBlockSphere(4,0,x,y+4,z);
            world->BuildBlockSphere(4,112,x,y,z,1);
            world->BuildBlockSphere(4,112,x,y,z,2);
            world->BuildBlockSphere(5,112,x,y,z,3);
            world->BuildBlockSphere(5,112,x,y,z,7);
        }
    }
}

void WorldGenerator::initLavaLakes(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    char lavaLakesNum = 7 + rand() % 4;

    for(int i = 0; i <= lavaLakesNum; i++)
    {
        int x = RandGenX(world, 8);
        int z = RandGenZ(world, 8);
        if(NearGenRim(world, x, z, world->CHUNK_SIZE + 8))
            continue;
        int y = 9 + rand() % 16;

        float radius = 3 + (rand() % 21)/10.0f;
        bool flag1 = true;

        for(int x2 = x - radius; x2 < x + radius; x2++)
        {
            for(int y2 = y - radius; y2 < y + radius; y2++)
            {
                for(int z2 = z - radius; z2 < z + radius; z2++)
                {
                    if(world->GetBlock(x2,y2,z2) == 0)
                    {
                        flag1 = false;
                    }
                }
            }
        }

        if(flag1)
        {
            world->BuildBlockSphere(radius,Lava::getID(),x,y,z);

            for(int x2 = x - radius; x2 < x + radius; x2++)
            {
                for(int y2 = y-1; y2 < y + radius+1; y2++)
                {
                    for(int z2 = z - radius; z2 < z + radius; z2++)
                    {
                        if(world->GetBlock(x2,y2,z2) == Lava::getID())
                        {
                            world->GetBlock(x2,y2,z2) = 0;
                        }
                    }
                }
            }

            for(int x2 = x - radius; x2 < x + radius; x2++)
            {
                for(int y2 = y - radius - 3 ; y2 < y - radius; y2++)
                {
                    for(int z2 = z - radius; z2 < z + radius; z2++)
                    {
                        if(world->GetBlock(x2,y2,z2) == RockBlock::getID())
                        {
                            if(y2 <= 13 && rand() % 100 == 0)
                            {
                                world->GetBlock(x2,y2,z2) = DiamondOre::getID();
                            }
                        }
                    }
                }
            }

            world->UpdateLightAreaIn(Vector3(x,y,z));
        }
        else
        {
            continue;
        }
    }
}

void WorldGenerator::initWaterLakes(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    char waterLakesNum = 10 + rand() % 7;

    for(int i = 0; i <= waterLakesNum; i++)
    {
        int x = RandGenX(world, 5);
        int z = RandGenZ(world, 5);
        if(NearGenRim(world, x, z, world->CHUNK_SIZE + 8))
            continue;
        int y = 14 + rand() % 32;

        float radius = 2.5 + (rand() % 18)/10.0f;
        bool flag1 = true;

        for(int x2 = x - radius; x2 < x + radius; x2++)
        {
            for(int y2 = y - radius; y2 < y + radius; y2++)
            {
                for(int z2 = z - radius; z2 < z + radius; z2++)
                {
                    if(world->GetBlock(x2,y2,z2) == 0)
                    {
                        flag1 = false;
                    }
                }
            }
        }

        if(flag1)
        {
            world->BuildBlockSphere(radius,WaterBlock::getID(),x,y,z);

            for(int x2 = x - radius; x2 < x + radius; x2++)
            {
                for(int y2 = y; y2 < y + radius+1; y2++)
                {
                    for(int z2 = z - radius; z2 < z + radius; z2++)
                    {
                        if(world->GetBlock(x2,y2,z2) == WaterBlock::getID())
                        {
                            world->GetBlock(x2,y2,z2) = 0;
                        }
                    }
                }
            }

            for(int x2 = x - radius; x2 < x + radius; x2++)
            {
                for(int y2 = y - radius - 3 ; y2 < y - radius; y2++)
                {
                    for(int z2 = z - radius; z2 < z + radius; z2++)
                    {
                        if(world->GetBlock(x2,y2,z2) == RockBlock::getID())
                        {
                            if(y2 <= 13 && rand() % 69 == 0)
                            {
                                world->GetBlock(x2,y2,z2) = CoalOre::getID();
                            }
                        }
                    }
                }
            }
        }
        else
        {
            continue;
        }
    }
}

void WorldGenerator::initBiome(int WORLD_SIZE, CraftWorld *world, PerlinModule* perlin, int seed)
{
    WORLD_SIZE = world->worldLimit;
    const int WORLD_MID = (world->genMinX + world->genMaxX) / 2;
    /// ANOMALIES SECTION
    bool snowBiomeIncluded = true;
    bool snowBiomeSuperLarge = false;
    bool desertBiomeIncluded = true;
    bool desertBiomeSuperLarge = false;

    if(rand() % 15 == 0)
    {
        snowBiomeIncluded = false;
    }
    if(rand() % 15 == 0)
    {
        desertBiomeIncluded = false;
    }
    if(rand() % 15 == 0)
    {
        snowBiomeSuperLarge = true;
    }
    if(rand() % 100 == 0)
    {
        desertBiomeSuperLarge = true;
    }

    /// SNOW BIOME
    float angle = (rand() % (629))/100.0f;
    int biomeCenterX = WORLD_MID+sinf(angle)*(126);
    int biomeCenterZ = WORLD_MID+cosf(angle)*(126);
    int biomeRadius = 75+rand()%11+snowBiomeSuperLarge*(25+rand()%140);

    if(snowBiomeIncluded)
    {
        world->snowBiomePosition = Vector3(biomeCenterX,0,biomeCenterZ);
        world->snowBiomeRadius = biomeRadius;

        for (int z = biomeCenterZ-biomeRadius; z <= biomeCenterZ+biomeRadius; z++)
        {
            for (int x = biomeCenterX-biomeRadius; x <= biomeCenterX+biomeRadius; x++)
            {
                if(world->FastDistance2d(abs(x-biomeCenterX),abs(z-biomeCenterZ)) < biomeRadius+5)
                {
                    if(x == biomeCenterX-biomeRadius || x == biomeCenterX+biomeRadius || z == biomeCenterZ-biomeRadius || z == biomeCenterZ+biomeRadius)
                    {
                        if(rand() % 4 == 1)
                        {
                            continue;
                        }
                    }
                    if(world->GetBlock(x, world->groundHeight(x, z), z) == 0) continue;
                    if(world->GetBlock(x, world->groundHeightExcept(x, z, 9), z) == 1)
                    {
                        world->GetBlock(x, world->groundHeightExcept(x, z, 9), z) = 29; // snow
                    }
                    else if(world->GetBlock(x, world->groundHeightWater(x, z), z) == 4)
                    {
                        world->GetBlock(x, world->groundHeightWater(x, z), z) = 32; // ice
                        continue;
                    }

                    if(world->GetBlock(x, world->groundHeight(x, z), z) != 93 && world->GetBlock(x, world->groundHeight(x, z), z) != 32)
                    {
                        if(world->GetBlock(x, world->groundHeight(x, z)+1, z) == 0)
                        {
                            world->GetBlock(x, world->groundHeight(x, z)+1, z) = 93;
                        }
                    }
                }
            }
        }
    }


    /// DESERT BIOME
    if(desertBiomeIncluded && (!snowBiomeSuperLarge || !snowBiomeIncluded))
    {
        angle += PI + (-20+rand()%41)/100.0f;

        int rad = rand() % 15;

        biomeCenterX = WORLD_MID+sinf(angle)*(126+rad);
        biomeCenterZ = WORLD_MID+cosf(angle)*(126+rad);
        biomeRadius = 75+rand()%11+snowBiomeSuperLarge*(25+rand()%140);

        world->desertBiomePosition = Vector3(biomeCenterX,0,biomeCenterZ);
        world->desertBiomeRadius = biomeRadius;

        for (int z = biomeCenterZ-biomeRadius; z <= biomeCenterZ+biomeRadius; z++)
        {
            for (int x = biomeCenterX-biomeRadius; x <= biomeCenterX+biomeRadius; x++)
            {
                if(world->FastDistance2d(abs(x-biomeCenterX),abs(z-biomeCenterZ)) < biomeRadius+5)
                {
                    if(x == biomeCenterX-biomeRadius || x == biomeCenterX+biomeRadius || z == biomeCenterZ-biomeRadius || z == biomeCenterZ+biomeRadius)
                    {
                        if(rand() % 4 == 1)
                        {
                            continue;
                        }
                    }
                    if(world->GetBlock(x, world->groundHeight(x, z), z) == 0) continue;
                    if(world->GetBlock(x, world->groundHeight(x, z), z) == 1 || world->GetBlock(x, world->groundHeight(x, z), z) == 2)
                    {
                        for(int Y = world->groundHeight(x, z); Y >= world->groundHeight(x, z) - 4; Y--)
                        {
                            if(world->GetBlock(x, Y, z) == 3)
                            {
                                world->GetBlock(x, Y, z) = 26;
                            }
                            if(world->GetBlock(x, Y, z) == 1 || world->GetBlock(x, Y, z) == 2)
                            {
                                world->GetBlock(x, Y, z) = 7;
                                if(world->GetBlock(x, Y+1, z) == 0)
                                {
                                    if(rand() % 275 == 1)
                                    {
                                        int cactusHeight = 2+rand()%2;
                                        for(int YY = Y+1; YY <= Y+cactusHeight; YY ++)
                                        {
                                            if(world->GetBlock(x+1, YY, z) != 0 ||
                                               world->GetBlock(x-1, YY, z) != 0 ||
                                               world->GetBlock(x, YY, z+1) != 0 ||
                                               world->GetBlock(x, YY, z-1) != 0)
                                            {
                                                break;
                                            }
                                            world->GetBlock(x, YY, z) = CactusBlock::getID();
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void WorldGenerator::initCanes(int WORLD_SIZE, CraftWorld *world, int waterLevel)
{
    WORLD_SIZE = world->worldLimit;
    for (int z = world->genMinZ + 1; z < world->genMaxZ - 1; z++)
    {
        for (int x = world->genMinX + 1; x < world->genMaxX - 1; x++)
        {
            if (world->GetBlock(x,waterLevel,z) == SandBlock::getID())
            {
                if (world->GetBlock(x-1,waterLevel,z) == WaterBlock::getID() || world->GetBlock(x+1,waterLevel,z) == WaterBlock::getID() || world->GetBlock(x,waterLevel,z-1) == WaterBlock::getID() || world->GetBlock(x,waterLevel,z+1) == WaterBlock::getID())
                {
                    if(rand() % 48 == 0)
                    {
                        int height = 1+rand()%3;
                        for(int y = waterLevel+1; y <= waterLevel+1+height; y++)
                        {
                            world->GetBlock(x,y,z) = CaneBlock::getID();
                        }
                    }
                }
            }
        }
    }
}

void WorldGenerator::initBedrock(int WORLD_SIZE, CraftWorld *world)
{	
	for (int z = world->genMinZ; z < world->genMaxZ; ++z)
    {
        for (int x = world->genMinX; x < world->genMaxX; ++x)
        {
            world->GetBlock(x, 2, z) = bedrock::getID();//last one in set
        }
    }

    for (int z = world->genMinZ; z < world->genMaxZ; ++z)
    {
        for (int x = world->genMinX; x < world->genMaxX; ++x)
        {
            short r = rand() % 2;
            if (r == 1)
            {
                world->GetBlock(x, 3, z) = bedrock::getID();//last one in set
            }
        }
    }

    for (int z = world->genMinZ; z < world->genMaxZ; ++z)
    {
        for (int x = world->genMinX; x < world->genMaxX; ++x)
        {
            short r = rand() % 3;
            if (r == 1)
            {
                world->GetBlock(x, 4, z) = bedrock::getID();//last one in set
            }
        }
    }
}

void WorldGenerator::initBeachSand(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    for (int z = world->genMinZ; z < world->genMaxZ; ++z)
    {
        for (int x = world->genMinX; x < world->genMaxX; ++x)
        {
            if (world->GetBlock(x,62,z) != 0 && world->GetBlock(x,63,z) == 0)
            {
                world->GetBlock(x,62,z) = 7;
                world->GetBlock(x,61,z) = 7;
            }
        }
    }
}

void WorldGenerator::GeneratePileOfLeaves(CraftWorld *world, int x, int y, int z)
{
    for(int x1 = x-2; x1 <= x+2; x1++)
    {
        for(int z1 = z-1; z1 <= z+1; z1++)
        {
            for(int y1 = y-1; y1 <= y+1; y1++)
            {
                if(world->GetBlock(x1,y1,z1) == 0)
                {
                    world->GetBlock(x1,y1,z1) = LeavesBlock::getID();
                }
            }
        }
    }
    for(int x1 = x-1; x1 <= x+1; x1++)
    {
        for(int z1 = z-2; z1 <= z+2; z1++)
        {
            for(int y1 = y-1; y1 <= y+1; y1++)
            {
                if(world->GetBlock(x1,y1,z1) == 0)
                {
                    world->GetBlock(x1,y1,z1) = LeavesBlock::getID();
                }
            }
        }
    }
    for(int x1 = x-1; x1 <= x+1; x1++)
    {
        if(world->GetBlock(x1,y+2,z) == 0)
        {
            world->GetBlock(x1,y+2,z) = LeavesBlock::getID();
        }
        if(world->GetBlock(x1,y-2,z) == 0)
        {
            world->GetBlock(x1,y-2,z) = LeavesBlock::getID();
        }
    }
    for(int z1 = z-1; z1 <= z+1; z1++)
    {
        if(world->GetBlock(x,y+2,z1) == 0)
        {
            world->GetBlock(x,y+2,z1) = LeavesBlock::getID();
        }
        if(world->GetBlock(x,y-2,z1) == 0)
        {
            world->GetBlock(x,y-2,z1) = LeavesBlock::getID();
        }
    }
}

void WorldGenerator::GenerateClassicTree(int WORLD_SIZE, CraftWorld *world, int x, int y, int z, int trunkBlock, int leavesBlock)
{
    WORLD_SIZE = world->worldLimit;
    int trunkHeight = 3 + rand() % 3;
    if(trunkBlock == WhiteWoodBlock::getID()) // if it is oak
    {
        trunkHeight = 4 + rand() % 2;
    }
    bool flag = false;

    if(world->GetBlock(x, y, z) == GrassBlock::getID())
    {
        flag = true;
    }

    for(int x1 = x-1; x1 <= x+1; x1++)
    {
        for(int z1 = z-1; z1 <= z+1; z1++)
        {
            for (int y1 = y+1; y1 < y + 1 + trunkHeight && y1 < world->WORLD_HEIGHT; ++y1)
            {
                if(world->GetBlock(x1, y1, z1) != 0 && world->GetBlock(x1, y1, z1) != 93)
                {
                    flag = false;
                    break;
                }
            }
        }
    }

    if(flag == false) return;

    if(y + 2 + trunkHeight >= world->WORLD_HEIGHT-1)
    {
        return;
    }

    // gen tree trunk
    for (int y1 = y+1; y1 < y + 2 + trunkHeight && y1 < world->WORLD_HEIGHT; ++y1)
    {
        block_t& Block = world->GetBlock(x, y1, z);
        Block = trunkBlock;
    }

    bool mooshroomTree = (rand() % 12 == 0);
    if(trunkBlock == WoodBlock::getID() && mooshroomTree)
    {
        for(int xx = x-2; xx <= x+2; xx++)
        {
            for(int zz = z-2; zz <= z+2; zz++)
            {
                if(world->GetBlock(xx,world->groundHeight(xx,zz),zz) == GrassBlock::getID())
                {
                    if(rand() % 5 == 0)
                    {
                        world->GetBlock(xx,world->groundHeight(xx,zz)+1,zz) = Mooshroom1::getID() + rand()%2;
                    }
                }
            }
        }
    }
    // remove grass under trunk
    world->GetBlock(x, y, z) = DirtBlock::getID();

    bool baloonTree = false;
    if(trunkBlock == WoodBlock::getID())
    {
        if(trunkHeight >= 4)
        {
            if(rand() % 12 == 0)
            {
                baloonTree = true;
            }
        }
    }


    //create my leaves
    if(!baloonTree)
    {
        for(int yy = 0; yy < 2; yy++)
        {
            for(int xx = 0; xx < 5; xx++)
            {
                for(int zz = 0; zz < 3; zz++)
                {
                    int x1 = xx + x - 2;
                    int y1 = yy + y + trunkHeight - 1;
                    int z1 = zz + z - 1;

                    if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                    if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                    block_t& Block = world->GetBlock(x1, y1, z1);
                    if (Block == 0) Block = leavesBlock;
                }
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            for(int xx = 0; xx < 3; xx++)
            {
                    int x1 = xx + x - 1;
                    int y1 = yy + y + trunkHeight +1;
                    int z1 = z;

                    if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                    if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                    block_t& Block = world->GetBlock(x1, y1, z1);
                    if (Block == 0) Block = leavesBlock;
            }
        }

        for(int xx = 0; xx < 3; xx++)
        {
            for(int zz = 0; zz < 3; zz++)
            {
                int x1 = xx + x - 1;
                int y1 = y + trunkHeight + 1;
                int z1 = zz + z - 1;
                int rand1 = rand() % 10;

                if (rand1 > 4)
                {
                    if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                    if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                    block_t& Block = world->GetBlock(x1, y1, z1);
                    if (Block == 0) Block = leavesBlock;
                }
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            for(int zz = 0; zz < 3; zz++)
            {

                    int x1 = x;
                    int y1 = yy + y + trunkHeight + 1;
                    int z1 = zz + z - 1;

                    if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                    if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                    block_t& Block = world->GetBlock(x1, y1, z1);
                    if (Block == 0) Block = leavesBlock;
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            for(int xx = 0; xx < 3; xx++)
            {
                for(int zz = 0; zz < 5; zz++)
                {
                    int x1 = xx + x - 1;
                    int y1 = yy + y + trunkHeight - 1;
                    int z1 = zz + z - 2;

                    if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                    if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                    block_t& Block = world->GetBlock(x1, y1, z1);
                    if (Block == 0) Block = leavesBlock;
                }
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            int x1 = x - 2;
            int y1 = yy + y + trunkHeight - 1;
            int z1 = z - 2;
            int rand1 = rand() % 3;

            if (rand1 != 1)
            {
                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = leavesBlock;
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            int x1 = x + 2;
            int y1 = yy + y + trunkHeight - 1;
            int z1 = z - 2;
            int rand1 = rand() % 3;

            if (rand1 != 1)
            {
                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = leavesBlock;
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            int x1 = x - 2;
            int y1 = yy + y + trunkHeight - 1;
            int z1 = z + 2;
            int rand1 = rand() % 2;

            if (rand1 != 1)
            {
                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = leavesBlock;
            }
        }

        for(int yy = 0; yy < 2; yy++)
        {
            int x1 = x + 2;
            int y1 = yy + y + trunkHeight - 1;
            int z1 = z + 2;
            int rand1 = rand() % 2;

            if (rand1 != 1)
            {
                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = leavesBlock;
            }
        }
    }
    else
    {
        GeneratePileOfLeaves(world,x,y+trunkHeight,z);
    }
}

void WorldGenerator::GenerateSpruceTree(int WORLD_SIZE, CraftWorld *world, int x, int y, int z)
{
    WORLD_SIZE = world->worldLimit;
    int trunkBlock = DarkWoodBlock::getID();

    int trunkHeight = 6+rand()%2;
    int type = 0;

    //check if there is an water on there or another tree
    bool flag = true;

    for (int y1 = y+1; y1 <= y + trunkHeight ; y1++)
    {
        if(world->GetBlock(x, y1, z) != 0)
        {
            flag = false;
            break;
        }
    }
    if (flag == false) return;;

    if(rand() % 7 == 1)
    {
        type = 1;
        trunkHeight = 6 + rand() % 3;
    }
    else
    {
        type = 0;
    }

    //Create the tree trunk
    for (int y1 = y; y1 <= y + trunkHeight ; y1++)
    {
        block_t& Block = world->GetBlock(x, y1, z);
        Block = trunkBlock;
    }
    // remove grass under trunk
    world->GetBlock(x, y-1, z) = DirtBlock::getID();

    if(type == 0)
    {
        for(int xx = -1; xx <= 1; xx++)
        {
            for(int zz = -2; zz <= 2; zz++)
            {
                int x1 = xx + x;
                int y1 = y + 1 + (trunkHeight-6);
                int z1 = zz + z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
            }
        }

        for(int xx = -2; xx <= 2; xx++)
        {
            for(int zz = -1; zz <= 1; zz++)
            {
                int x1 = xx + x;
                int y1 = y + 1 + (trunkHeight-6);
                int z1 = zz + z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
            }
        }

        for(int xx = -1; xx <= 1; xx++)
        {
            for(int zz = -2; zz <= 2; zz++)
            {
                int x1 = xx + x;
                int y1 = y + 3 + (trunkHeight-6);
                int z1 = zz + z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
            }
        }

        for(int xx = -2; xx <= 2; xx++)
        {
            for(int zz = -1; zz <= 1; zz++)
            {
                int x1 = xx + x;
                int y1 = y + 3 + (trunkHeight-6);
                int z1 = zz + z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
            }
        }

        for(int xx = -1; xx <= 1; xx++)
        {
                int x1 = xx + x;
                int y1 = y + 2 + (trunkHeight-6);
                int z1 = z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
        }


        for(int zz = -1; zz <= 1; zz++)
        {
            int x1 = x;
            int y1 = y + 2 + (trunkHeight-6);
            int z1 = zz + z;

            if (x1 < 0 || y1 < 0 || z1 < 0) continue;
            if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

            block_t& Block = world->GetBlock(x1, y1, z1);
            if (Block == 0) Block = 37;
        }

        for(int xx = -1; xx <= 1; xx++)
        {
                int x1 = xx + x;
                int y1 = y + 4 + (trunkHeight-6);
                int z1 = z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
        }


        for(int zz = -1; zz <= 1; zz++)
        {
            int x1 = x;
            int y1 = y + 4 + (trunkHeight-6);
            int z1 = zz + z;

            if (x1 < 0 || y1 < 0 || z1 < 0) continue;
            if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

            block_t& Block = world->GetBlock(x1, y1, z1);
            if (Block == 0) Block = 37;
        }

        for(int xx = -1; xx <= 1; xx++)
        {
                int x1 = xx + x;
                int y1 = y + 6 + (trunkHeight-6);
                int z1 = z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
        }

        for(int zz = -1; zz <= 1; zz++)
        {
            int x1 = x;
            int y1 = y + 6 + (trunkHeight-6);
            int z1 = zz + z;

            if (x1 < 0 || y1 < 0 || z1 < 0) continue;
            if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

            block_t& Block = world->GetBlock(x1, y1, z1);
            if (Block == 0) Block = 37;
        }

        block_t& Block = world->GetBlock(x, y+7+(trunkHeight-6), z);
        if (Block == 0) Block = 37;
    }
    else // type == 1
    {
        block_t& Block = world->GetBlock(x, y+trunkHeight+1, z);
        if (Block == 0) Block = 37;

        for(int xx = -1; xx <= 1; xx++)
        {
                int x1 = xx + x;
                int y1 = y + trunkHeight;
                int z1 = z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
        }

        for(int zz = -1; zz <= 1; zz++)
        {
            int x1 = x;
            int y1 = y + trunkHeight;
            int z1 = zz + z;

            if (x1 < 0 || y1 < 0 || z1 < 0) continue;
            if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

            block_t& Block = world->GetBlock(x1, y1, z1);
            if (Block == 0) Block = 37;
        }

        for(int xx = -1; xx <= 1; xx++)
        {
                int x1 = xx + x;
                int y1 = y + trunkHeight-1;
                int z1 = z;

                if (x1 < 0 || y1 < 0 || z1 < 0) continue;
                if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

                block_t& Block = world->GetBlock(x1, y1, z1);
                if (Block == 0) Block = 37;
        }

        for(int zz = -1; zz <= 1; zz++)
        {
            int x1 = x;
            int y1 = y + trunkHeight-1;
            int z1 = zz + z;

            if (x1 < 0 || y1 < 0 || z1 < 0) continue;
            if (x1 >= WORLD_SIZE || y1 >= world->WORLD_HEIGHT || z1 >= WORLD_SIZE) continue;

            block_t& Block = world->GetBlock(x1, y1, z1);
            if (Block == 0) Block = 37;
        }
    }
}


void WorldGenerator::initRandomTrees(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int treesNum = ScaleGenCount(world, 256)+rand()%13;


    for (int i = 0; i < treesNum; i ++)
    {
        int x = RandGenX(world, 3);
        int z = RandGenZ(world, 3);
        int y = world->groundHeight(x,z);

        if(y >= 85)
        {
            continue;
        }

        bool snowTree = false;
        if(world->GetBlock(x,y,z) == Snow2::getID() && (world->GetBlock(x,y-1,z) == SnowSoil::getID() || world->GetBlock(x,y-1,z) == GrassBlock::getID() || world->GetBlock(x,y-1,z) == DirtBlock::getID()))
        {
            snowTree = true;
        }
        else
        {
            snowTree = false;
        }

        if(!snowTree)
        {
            if(rand() % 100 > 75)
            {
                GenerateClassicTree(WORLD_SIZE,world,x,y,z,WhiteWoodBlock::getID(),BirchLeaves::getID());
            }
            else
            {
                GenerateClassicTree(WORLD_SIZE,world,x,y,z,WoodBlock::getID(),LeavesBlock::getID());
            }
        }
        else
        {
            if(rand() % 3 == 1)
            {
                GenerateSpruceTree(WORLD_SIZE,world,x,y,z);
            }
        }
    }
}

void WorldGenerator::initTrees(int WORLD_SIZE, CraftWorld *world, PerlinModule* perlin, int seed)
{
    // only the spawn region is generated up front; a worldLimit² buffer would be 64 MB
    WORLD_SIZE = world->genMaxX - world->genMinX;
    if(WORLD_SIZE <= 0)
        return;
    float *dataTrees = new float[WORLD_SIZE * WORLD_SIZE];
    perlin->setSeed(seed+10);
    perlin->setOctaveCount(8);
    perlin->setPersistence(0.17f);
    perlin->setFrequency(0.8f);
    perlin->setScale(4.5f);
    perlin->setLacunarity(3.5f);

    noisepp::utils::PlaneBuilder2D builderTrees;
    builderTrees.setModule(perlin);
    builderTrees.setSize(WORLD_SIZE, WORLD_SIZE);
    builderTrees.setBounds(0, 0, 3, 5.5f);
    builderTrees.setDestination(dataTrees);
    builderTrees.build ();

    float perlinHeight;
    block_t woodBlock;
    block_t leavesBlock;
    bool snowTree = false;

    int treesNum = 1700;

    for (int i = 0; i < treesNum; i ++)
    {
        int x = RandGenX(world, 5);
        int z = RandGenZ(world, 5);
        int y = world->groundHeight(x,z);

        if(y >= 85)
        {
            continue;
        }

        perlinHeight = dataTrees[(x - world->genMinX) + (z - world->genMinZ)*WORLD_SIZE]* 128.0f/12.0f + 69;
        if(perlinHeight >=  72)
        {
            bool snowTree = false;
            if(world->GetBlock(x,y,z) == Snow2::getID() && (world->GetBlock(x,y-1,z) == SnowSoil::getID() || world->GetBlock(x,y-1,z) == GrassBlock::getID() || world->GetBlock(x,y-1,z) == DirtBlock::getID()))
            {
                snowTree = true;
            }
            else
            {
                snowTree = false;
            }

            if(!snowTree)
            {
                if(rand() % 100 > 80)
                {
                    GenerateClassicTree(WORLD_SIZE,world,x,y,z,WhiteWoodBlock::getID(),BirchLeaves::getID());
                }
                else
                {
                    GenerateClassicTree(WORLD_SIZE,world,x,y,z,WoodBlock::getID(),LeavesBlock::getID());
                }
            }
            else
            {
                if(rand() % 3 == 1)
                {
                    GenerateSpruceTree(WORLD_SIZE,world,x,y,z);
                }
            }
        }
        else
        {
            if(world->GetBlock(x,y,z) == GrassBlock::getID())
            {
                world->GetBlock(x,y+1,z) = TallGrass::getID();
            }
        }
    }

    delete[] dataTrees;
}

void WorldGenerator::initPumpkins(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int NumPumpkinsSpawns = 12 + rand() % 4;
    int Frequency = 4; // 1 - 100

    for (int i = 0; i < NumPumpkinsSpawns; ++i)
    {
        //Choose the tpumpkin position
        int x = RandGenX(world, 0);
        int z = RandGenZ(world, 0);
        //check if there is an water on there or another tree
        int rad = 0;

        for(int x2 = x-3; x2 < x+3; ++x2)
        {
            for(int z2 = z-3; z2 < z+3; ++z2)
            {
                if (x2 > 0 && x2 < WORLD_SIZE && z2 > 0 && z2 < WORLD_SIZE)
                {

                    rad = rand() % 100;

                    if (rad > Frequency)
                        continue;

                    if(world->GetBlock(x2, world->groundHeight(x2, z2), z2 ) == GrassBlock::getID() || world->GetBlock(x2, world->groundHeight(x2, z2), z2 ) == DirtBlock::getID() || world->GetBlock(x2, world->groundHeight(x2, z2), z2 ) == SnowSoil::getID())
                    {
                        if(world->GetBlock(x2, world->groundHeight(x2, z2)+1, z2 ) == 0)
                        {
                            int rad2 = rand() % 4;

                            world->GetBlock(x2, world->groundHeight(x2, z2), z2) = DirtBlock::getID();
                            world->GetBlock(x2, world->groundHeight(x2, z2)+1, z2) = 73+rad2;
                        }
                    }
                }
            }
        }
    }
}

void WorldGenerator::initFlowers(int WORLD_SIZE, CraftWorld *world) //generate flowers
{
    WORLD_SIZE = world->worldLimit;
    int num = 32 + rand() % 10;

    for (int i = 0; i < num; ++i)
    {
        int centerX = RandGenX(world, 10);
        int centerZ = RandGenZ(world, 10);

        int size = 2 + rand() % 3;
        int typeProcent = 40 + rand() % 20;
		for(int x = centerX-size; x <= centerX+size; x++)
        {
            for(int z = centerZ-size; z <= centerZ+size; z++)
            {
                int y = world->groundHeight(x, z);
                if(world->GetBlock(x,y,z) == 1)
                {
                    if(x == centerX-size || x == centerX+size || z == centerZ-size || z == centerZ+size) // check for corner flower
                    {
                        if(rand() % 8 == 1) // 1/8
                        {
                            if(rand() % 100 > typeProcent)
                            {
								world->GetBlock(x,y+1,z) = TallGrass::getID();
                            }
                        }
                    }
                    else
                    {
                        if(rand() % 5 == 1) // 1/5
                        {
                            if(rand() % 100 > typeProcent)
                            {
                                world->GetBlock(x,y+1,z) = TallGrass::getID();
                            }
                        }
                    }
                }
            }
        }
        for(int x = centerX-size; x <= centerX+size; x++)
        {
            for(int z = centerZ-size; z <= centerZ+size; z++)
            {
                int y = world->groundHeight(x, z);
                if(world->GetBlock(x,y,z) == 1)
                {
                    if(x == centerX-size || x == centerX+size || z == centerZ-size || z == centerZ+size) // check for corner flower
                    {
                        if(rand() % 8 == 1) // 1/8
                        {
                            if(rand() % 100 > typeProcent)
                            {
                                world->GetBlock(x,y+1,z) = Flower1::getID();
                            }
                            else
                            {
                                world->GetBlock(x,y+1,z) = Flower2::getID();
                            }
                        }
                    }
                    else
                    {
                        if(rand() % 5 == 1) // 1/5
                        {
                            if(rand() % 100 > typeProcent)
                            {
                                world->GetBlock(x,y+1,z) = Flower1::getID();
                            }
                            else
                            {
                                world->GetBlock(x,y+1,z) = Flower2::getID();
                            }
                        }
                    }
                }
            }
        }
    }
}

void WorldGenerator::initGrass(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;

    int NumTypes = 600;

    for (int i = 0; i < NumTypes; ++i)
    {
        //Choose the tpumpkin position
        int x2 = RandGenX(world, 0);
        int z2 = RandGenZ(world, 0);


        if(world->GetBlock(x2, world->groundHeight(x2, z2)+1, z2 ) == 0 && world->GetBlock(x2, world->groundHeight(x2, z2), z2 ) == 1)
        {
            world->GetBlock(x2, world->groundHeight(x2, z2)+1, z2 ) = 116;
        }
    }
}

void WorldGenerator::initOtherVegetation(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;

    int NumTypes = 100 + rand() % 100;

    for (int i = 0; i < NumTypes; ++i)
    {
        //Choose the tpumpkin position
        int x2 = RandGenX(world, 0);
        int z2 = RandGenZ(world, 0);


        if(world->GetBlock(x2, world->groundHeight(x2, z2)+1, z2 ) == 0)
        {
            if(world->GetBlock(x2, world->groundHeight(x2, z2), z2 ) == 1)
            {
                world->GetBlock(x2, world->groundHeight(x2, z2)+1, z2 ) = 117;
            }
        }
    }
}

int WorldGenerator::GenerateOreVine(int WORLD_SIZE, CraftWorld *world, int x, int y, int z, int oreID, int type)
{
    WORLD_SIZE = world->worldLimit;
    // type = {0 - sm, 1 - med, 2 - big}
    int orePlaced = 0;
    int m = rand() % 3;
    switch(type)
    {
        // small
        case 0:

        if(m == 0)
        {
            for(int z2 = z; z2 <= z+1; z2++)
            {
                if(world->GetBlock(x,y,z2) == RockBlock::getID())
                {
                    world->GetBlock(x,y,z2) = oreID;
                    orePlaced ++;
                }
            }
        }
        else if(m == 1)
        {
            for(int x2 = x; x2 <= x+1; x2++)
            {
                if(world->GetBlock(x2,y,z) == RockBlock::getID())
                {
                    world->GetBlock(x2,y,z) = oreID;
                    orePlaced ++;
                }
            }
        }
        else
        {
            for(int y2 = y; y2 <= y+1; y2++)
            {
                if(world->GetBlock(x,y2,z) == RockBlock::getID())
                {
                    world->GetBlock(x,y2,z) = oreID;
                    orePlaced ++;
                }
            }
        }

        break;
        // mid-size
        case 1:


        if(m == 0)
        {
            for(int y2 = y; y2 <= y+1; y2++)
            {
                for(int z2 = z; z2 <= z+1; z2++)
                {
                    if(world->GetBlock(x,y2,z2) == RockBlock::getID())
                    {
                        world->GetBlock(x,y2,z2) = oreID;
                        orePlaced ++;
                    }
                }
            }
        }
        else if(m == 1)
        {
            for(int x2 = x; x2 <= x+1; x2++)
            {
                for(int z2 = z; z2 <= z+1; z2++)
                {
                    if(world->GetBlock(x2,y,z2) == RockBlock::getID())
                    {
                        world->GetBlock(x2,y,z2) = oreID;
                        orePlaced ++;
                    }
                }
            }
        }
        else
        {
            for(int x2 = x; x2 <= x+1; x2++)
            {
                for(int y2 = y; y2 <= y+1; y2++)
                {
                    if(world->GetBlock(x2,y2,z) == RockBlock::getID())
                    {
                        world->GetBlock(x2,y2,z) = oreID;
                        orePlaced ++;
                    }
                }
            }
        }

        break;
        // large
        case 2:

        for(int x2 = x; x2 <= x+1; x2++)
        {
            for(int y2 = y; y2 <= y+1; y2++)
            {
                for(int z2 = z; z2 <= z+1; z2++)
                {
                    if(world->GetBlock(x2,y2,z2) == RockBlock::getID())
                    {
                        world->GetBlock(x2,y2,z2) = oreID;
                        orePlaced ++;
                    }
                }
            }
        }

        break;
    }

    return orePlaced;
}

void WorldGenerator::initOre(int WORLD_SIZE, CraftWorld *world, int oreID, float oreConcentration, int oreLowestBoundary, int oreHighestBoundary, int variations) // brief and sweet function
{
    WORLD_SIZE = world->worldLimit;
    // oreConcentration - var between 0 and 100

    oreConcentration = oreConcentration / 100.0f; // percents
    int gw = world->genMaxX - world->genMinX;
    int gd = world->genMaxZ - world->genMinZ;
    if(gw < 4) gw = 4;
    if(gd < 4) gd = 4;
    int oreAmount = oreConcentration*(gw*gd*(oreHighestBoundary-oreLowestBoundary));

    switch(oreID)
    {
        case 41: world->mainWorldVariables.worldIronOre = oreAmount;
        case 42: world->mainWorldVariables.worldCoalOre = oreAmount;
        case 43: world->mainWorldVariables.worldDiamondOre = oreAmount;
        case 44: world->mainWorldVariables.worldRedstoneOre = oreAmount;
        case 45: world->mainWorldVariables.worldRedstoneOre = oreAmount;
        case 5: world->mainWorldVariables.worldGoldenOre = oreAmount;
    }

    int attempts = 0;
    int maxAttempts = oreAmount * 4 + 32;
    while(oreAmount > 0 && attempts < maxAttempts)
    {
        attempts++;
        int x = RandGenX(world, 1);
        int y = oreLowestBoundary+rand()%(oreHighestBoundary-oreLowestBoundary+1);
        int z = RandGenZ(world, 1);

        int placed = GenerateOreVine(WORLD_SIZE,world,x,y,z,oreID,rand()%variations);
        if(placed > 0)
            oreAmount -= placed;
        else
            oreAmount--;
    }
}

void WorldGenerator::initClay(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int NumOres = 40 + rand() % 20;

    for (int i = 0; i < NumOres; ++i)
    {
        //Choose the tpumpkin positionh
        int x = RandGenX(world, 0);
        int z = RandGenZ(world, 0);
        int y = world->groundHeight(x,z);

        if(y >= 63 || y < 0)
        {
            continue;
        }
        float radius = 1.5+(rand()%12)/10.0f;

        world->BuildBlockSphere(radius,ClayBlock::getID(),x,y+1,z,SandBlock::getID());
    }
}



void WorldGenerator::initDirt(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int NumBlocks = ScaleGenCount(world, 1500);
    float radius = 2.0f + (rand() % 35)/10.0f;

    short PlaceBlock = DirtBlock::getID();

    for (int i = 0; i < NumBlocks; ++i)
    {
        int x = RandGenX(world, 0);
        int z = RandGenZ(world, 0);
        int gh = world->groundHeight(x,z);
        if(gh < 6)
            continue;
        int y = 4 + rand() % (gh-1);

        world->BuildBlockSphere(radius, PlaceBlock, x, y, z, RockBlock::getID());

    }
}

void WorldGenerator::initGravel(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int NumBlocks = ScaleGenCount(world, 400);
    float radius = 2.0f + (rand() % 30)/10.0f;

    short PlaceBlock = RockBlock::getID();

    for (int i = 0; i < NumBlocks; ++i)
    {
        int x = RandGenX(world, 0);
        int z = RandGenZ(world, 0);
        int gh = world->groundHeight(x,z);
        if(gh < 6)
            continue;
        int y = 4 + rand() % (gh-1);

        world->BuildBlockSphere(radius, PlaceBlock, x, y, z, RockBlock::getID());
    }
}


void WorldGenerator::initDungeons(int WORLD_SIZE, CraftWorld *world)
{
    WORLD_SIZE = world->worldLimit;
    int xSize, ySize, zSize;
    int x, y, z;

    ySize = 5;
    int dungeonTries = 0;

    for(int t = 0; t <= 4 && dungeonTries < 24; t++)
    {
        xSize = 5+rand()%3;
        zSize = 5+rand()%3;

        x = RandGenX(world, 1);
        z = RandGenZ(world, 1);

        y = 42-(t*12) + rand() % 12;
        if(t == 4)
        {
            y = 42-(3*12) + rand() % 12;
        }

        if(t == 0)
        {
            world->spawner_x = x;
            world->spawner_z = z;
        }

        bool no = false;

        for(int xx = x; xx <= x+xSize; xx++)
        {
            for(int yy = y; yy <= y+ySize; yy++)
            {
                for(int zz = z; zz <= z+zSize; zz++)
                {
                    if(world->GetBlock(xx,yy,zz) == 0)
                    {
                        no = true;
                    }
                    if(rand() % 100 > 80)
                    {
                        world->GetBlock(xx,yy,zz) = CobbleStone::getID();
                    }
                    else
                    {
                        world->GetBlock(xx,yy,zz) = MossyCobblestone::getID();
                    }
                }
            }
        }

        if(no)
        {
            dungeonTries++;
            t--;
            continue;
        }

        for(int xx = x+1; xx <= x+xSize-1; xx++)
        {
            for(int yy = y+1; yy <= y+ySize-1; yy++)
            {
                for(int zz = z+1; zz <= z+zSize-1; zz++)
                {
                    world->GetBlock(xx,yy,zz) = 0;
                }
            }
        }

        MonsterSpawnerEntity* NewObject = new MonsterSpawnerEntity(x+xSize/2,y+1,z+zSize/2,"zombie");
        world->GetBlock(x+xSize/2,y+1,z+zSize/2) = Spawner::getID();

        world->mMonsterSpawners.push_back(NewObject);

        for(int j = 0; j <= 1; j++)
        {
            Chest *NewChest;
            if(j == 0)
            {
                world->GetBlock(x+1,y+1,z+1) = 97;
                NewChest = new Chest(x+1,y+1,z+1);
            }
            else
            {
                world->GetBlock(x+xSize-1,y+1,z+zSize-1) = 94;
                NewChest = new Chest(x+xSize-1,y+1,z+zSize-1);
            }

            for(int i = 0; i <= 7; i++)
            {
                int slot = rand() % 27;
                int item = -1;
                int am = 0;
                bool st = true;

                int rand1 = rand() % 100;

                if(rand1 < 80)
                {
                    switch(rand() % 7)
                    {
                    case 0:
                        item = 284;
                        am = 1 + rand() % 2;
                    break;
                    case 1:
                        item = 286;
                        am = 2 + rand() % 3;
                    break;
                    case 2:
                        item = 288;
                        am = 2;
                    break;
                    case 3:
                        item = 322;
                        am = 5+rand()%5;
                    break;
                    case 4:
                        item = 311;
                        am = 1+rand()%4;
                    break;
                    case 5:
                        item = 314;
                        am = 6+rand()%8;
                    break;
                    case 6:
                        item = InkSac::getID();
                        am = 12+rand()%12;
                    break;
                    }
                }
                else if(rand1 >= 80 && rand1 < 95)
                {
                    switch(rand() % 4)
                    {
                    case 0:
                        item = 315;
                        am = 8;
                    break;
                    case 1:
                        item = 291;
                        am = 1;
                        st = false;
                    break;
                    case 2:
                        item = 278;
                        am = 2+rand()%4;
                    break;
                    case 3:
                        item = 280;
                        am = 2+rand()%4;
                    break;
                    }
                }
                else
                {
                    switch(rand() % 2)
                    {
                    case 0:
                        item = 285;
                        am = 1;
                    break;
                    case 1:
                        item = 279;
                        am = 1+rand()%2;
                    break;
                    }
                }

                NewChest->chestSlotId[slot] = item;
                NewChest->chestSlotAm[slot] = am;
                NewChest->chestSlotSt[slot] = st;
            }
            NewChest->chestSlotId[26] = 312;
            NewChest->chestSlotAm[26] = 3;
            NewChest->chestSlotSt[26] = true;
            world->mChests.push_back(NewChest);
        }
    }
}

// ============================== the Nether ==============================
//
// The nether is not terrain built up from a surface: it is one solid mass with caverns carved out
// of it. Bedrock floor, netherrack body, bedrock ceiling, and then two 3D noise fields whose
// threshold slides with height, so the middle of the column opens into a connected cavern layer
// while the floor and ceiling stay whole.
//
// The thresholds come from measuring this exact field offline (probe in _tmp_nether). fBm over
// SimplexNoise is centred on zero, so a threshold of t leaves about (50 - 214*t) per cent of a band
// open -- that is how the control points below were placed.
static const int NETHER_LAVA_LEVEL = 31;

static float NetherCarveThreshold(int y)
{
    // Interpolated rather than stepped: a hard step would terrace the carving into flat bands.
    static const float pts[][2] = {
        {   0, 0.62f },   // floor: no carve at all
        {   8, 0.35f },
        {  20, 0.10f },
        {  31, -0.05f },
        {  40, -0.08f },
        {  52, -0.035f },
        {  64, -0.06f },
        {  78, 0.045f },
        {  90, 0.23f },
        { 104, 0.62f },
        { 111, 0.95f },   // ceiling: no carve at all again
    };
    const int n = (int)(sizeof(pts) / sizeof(pts[0]));
    if(y <= (int)pts[0][0])
        return pts[0][1];
    if(y >= (int)pts[n - 1][0])
        return pts[n - 1][1];
    for(int i = 0; i + 1 < n; i++)
    {
        if(y <= (int)pts[i + 1][0])
        {
            float f = (y - pts[i][0]) / (pts[i + 1][0] - pts[i][0]);
            return pts[i][1] + f * (pts[i + 1][1] - pts[i][1]);
        }
    }
    return pts[n - 1][1];
}

static bool SliceBudgetSpent(unsigned int startUs, unsigned int budgetUs);

void WorldGenerator::GenerateNetherColumn(CraftWorld *world, int cx, int cz)
{
    NetherSliceState st;
    int step = 0;
    GenerateNetherColumnSlice(world, cx, cz, step, st, 0, 0);
}

// The column used to be generated in one call, measured at ~49 ms of a single frame -- every nether
// column the streamer brought in was a visible hitch, against the 6-10 ms slice it is given. The carve
// does carry state from one y band to the next, but only the previous band's 9x9 samples, so it pauses
// between bands with those saved in `st`. The mass and the surface pass are split by step and by row.
bool WorldGenerator::GenerateNetherColumnSlice(CraftWorld *world, int cx, int cz, int &step, NetherSliceState &st,
                                               unsigned int startUs, unsigned int budgetUs)
{
    int CHUNK_SIZE = world->CHUNK_SIZE;
    int WORLD_HEIGHT = world->WORLD_HEIGHT;
    int worldLimit = world->worldLimit;
    int x0 = cx * CHUNK_SIZE;
    int z0 = cz * CHUNK_SIZE;
    if(x0 < 0 || z0 < 0 || x0 >= worldLimit || z0 >= worldLimit)
    {
        step = 3;
        return true;
    }

    const int ceiling = WORLD_HEIGHT - 1;
    const block_t netherrack = Netherrack::getID();
    const block_t bedrockId = bedrock::getID();
    const block_t lava = Lava::getID();

    // The field is sampled every 2 blocks; see the carve below.
    const int kBandSamples = CHUNK_SIZE / 2 + 1;   // 9: the far edge is needed as the basis for the last block
    // Fixed-size rather than CHUNK_SIZE-derived: the bounds are used as array dimensions and as a
    // reference type in the lambdas below, and a variable-length array there is not something the PSP
    // toolchain is comfortable with. 17 covers a CHUNK_SIZE of 32, twice what the game uses.
    const int kBandGridMax = 17;
    auto sampleBand = [&](float (&grid)[kBandGridMax][kBandGridMax], int wy)
    {
        for(int i = 0; i < kBandSamples; i++)
            for(int j = 0; j < kBandSamples; j++)
                {
                const int x=x0+i*2,z=z0+j*2;
                // Tall basalt-like ribs interrupt broad chambers. Both fields
                // use world coordinates, including the shared edge samples.
                float chamber=GetValue3D(x,wy*2,z,2,0.245f,1.0f);
                float rib=GetValue3D(x+512,wy/2,z-512,1,0.58f,1.0f);
                grid[i][j]=chamber+rib*0.49f;
            }
    };

    // ---- 1. the solid mass ----
    ChunkColumn* selfCol = world->FindColumn(cx, cz);
    const int selfCs = selfCol ? selfCol->chunkSize : CHUNK_SIZE;
    const int selfH = selfCol ? selfCol->height : WORLD_HEIGHT;
    if(step == 0)
    {
        if(selfCol)
            selfCol->EnsureAllSections();
        unsigned int rng = NetherFeatures::hash(genSeed,cx,cz);
        if(rng == 0) rng = 1u;
        for(int lz = 0; lz < CHUNK_SIZE; lz++)
        {
            int z = z0 + lz;
            if(z < 0 || z >= worldLimit)
                continue;
            for(int lx = 0; lx < CHUNK_SIZE; lx++)
            {
                int x = x0 + lx;
                if(x < 0 || x >= worldLimit)
                    continue;
                if(selfCol && lx < selfCs && lz < selfCs)
                {
                    selfCol->SetBlock(lx, 0, lz, bedrockId);
                    for(int y = 1; y < ceiling && y < selfH; y++)
                    {
                        ChunkSection* s = selfCol->sections[y >> 4];
                        if(s) s->blocks[ChunkColumn::SectionIndex(lx, y & 15, lz)] = netherrack;
                    }
                    if(ceiling < selfH)
                        selfCol->SetBlock(lx, ceiling, lz, bedrockId);
                    for(int y = 1; y <= 5 && y < selfH; y++)
                    {
                        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                        if((int)(rng & 7u) < (6 - y))
                            selfCol->SetBlock(lx, y, lz, bedrockId);
                    }
                }
                else
                {
                    world->GetBlock(x, 0, z) = bedrockId;
                    for(int y = 1; y < ceiling; y++)
                        world->GetBlock(x, y, z) = netherrack;
                    world->GetBlock(x, ceiling, z) = bedrockId;
                    for(int y = 1; y <= 5; y++)
                        {
                            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                            if((int)(rng&7u)<6-y) world->GetBlock(x,y,z)=bedrockId;
                        }
                }
            }
        }
        sampleBand(st.bandNear, 2);
        st.y = 2;
        st.lz = 0;
        step = 1;
        if(SliceBudgetSpent(startUs, budgetUs))
            return false;
    }

    // ---- 2. carve the caverns ----
    //
    // The field is sampled every 2 blocks and the blocks between the samples are filled in by
    // interpolation. The previous version thresholded the 2-block samples directly, so every carve
    // boundary landed on the 2-block lattice and the cavern walls came out stepped in 2x2 and 3x3
    // patches -- "chunky", and the reason the nether did not read as clean.
    //
    // Interpolating is nearly free: 81 samples per 2-block band instead of 64, so almost no extra
    // noise, and the interpolation itself is a handful of multiplies per block. Sampling at every
    // block instead would have been four times the noise calls, which on the PSP is generation time
    // paid while the player is waiting to see the world.
    float bandFar[kBandGridMax][kBandGridMax];
    float bandMid[kBandGridMax][kBandGridMax];

    // Carve the cells of one y layer, reading the field from grid by bilinear interpolation in x and z.
    auto carveLayer = [&](float (&grid)[kBandGridMax][kBandGridMax], int yy)
    {
        if(yy <= 1 || yy >= ceiling)
            return;
        const float threshold = NetherCarveThreshold(yy);
        for(int lz = 0; lz < CHUNK_SIZE; lz++)
        {
            const int z = z0 + lz;
            if(z < 0 || z >= worldLimit)
                continue;
            const int j = lz >> 1;
            const float fz = (lz & 1) ? 0.5f : 0.0f;
            for(int lx = 0; lx < CHUNK_SIZE; lx++)
            {
                const int x = x0 + lx;
                if(x < 0 || x >= worldLimit)
                    continue;
                const int i = lx >> 1;
                const float fx = (lx & 1) ? 0.5f : 0.0f;
                const float near = grid[i][j] * (1.0f - fx) + grid[i + 1][j] * fx;
                const float far  = grid[i][j + 1] * (1.0f - fx) + grid[i + 1][j + 1] * fx;
                if(near * (1.0f - fz) + far * fz <= threshold)
                    continue;
                if(selfCol && lx < selfCs && lz < selfCs && yy < selfH)
                {
                    ChunkSection* s = selfCol->sections[yy >> 4];
                    if(s)
                    {
                        block_t& b = s->blocks[ChunkColumn::SectionIndex(lx, yy & 15, lz)];
                        if(b == netherrack)
                            b = (yy <= NETHER_LAVA_LEVEL) ? lava : 0;
                    }
                }
                else
                {
                    block_t& b = world->GetBlock(x, yy, z);
                    if(b == netherrack)
                        // everything below the lava level is the sea itself
                        b = (yy <= NETHER_LAVA_LEVEL) ? lava : 0;
                }
            }
        }
    };

    if(step == 1)
    {
        while(st.y < ceiling - 1)
        {
            const int y = st.y;
            sampleBand(bandFar, y + 2);
            // bandNear is the field at y and bandFar at y + 2, so y takes bandNear unchanged and y + 1 is
            // halfway between the two. That is the whole of the vertical interpolation.
            for(int i = 0; i < kBandSamples; i++)
                for(int j = 0; j < kBandSamples; j++)
                    bandMid[i][j] = 0.5f * (st.bandNear[i][j] + bandFar[i][j]);

            carveLayer(st.bandNear, y);
            carveLayer(bandMid, y + 1);

            // This band becomes the near side of the next pair.
            for(int i = 0; i < kBandSamples; i++)
                for(int j = 0; j < kBandSamples; j++)
                    st.bandNear[i][j] = bandFar[i][j];
            st.y += 2;
            if(st.y < ceiling - 1 && SliceBudgetSpent(startUs, budgetUs))
                return false;
        }
        step = 2;
        if(SliceBudgetSpent(startUs, budgetUs))
            return false;
    }

    // Each row can be resumed independently. Keep every write in this
    // column, including the ore veins and the edges of glowstone clusters.
    const unsigned seed=(unsigned)genSeed;
    const NetherFeatures::Layout fort(seed,x0,z0);
    const block_t brick=NetherBrickBlock::getID(),glow=GlowstoneBlock::getID();
    const block_t soul=Soulsand::getID(), magma=MagmaBlock::getID(), gravel=Gravel::getID();
    const block_t fire=Fire::getID(), quartz=NetherQuartzOre::getID();
    const block_t red=Mooshroom1::getID(), brown=Mooshroom2::getID();
    auto at=[&](int i,int y,int j)->block_t{
        return selfCol?selfCol->GetBlock(i,y,j):world->GetBlock(x0+i,y,z0+j);
    };
    auto write=[&](int i,int y,int j,block_t id){
        if(selfCol) selfCol->SetBlock(i,y,j,id);
        else world->GetBlock(x0+i,y,z0+j)=id;
    };
    const block_t fence=NetherBrickFence::getID(), flow=LavaBlock1::getID();
    // Ambient light already dominates at level 6. Flood only the part
    // of the light gradient that is visible, using column-local indices.
    // A radius-four octahedron contains 129 cells, including the source.
    auto shine=[&](int i,int y,int j){
        if(!selfCol){world->SetLigtSourcePosition(x0+i,y,z0+j,at(i,y,j));return;}
        struct Cell {unsigned char x,y,z,level;};
        Cell q[129]; int head=0,tail=1;
        q[0]={(unsigned char)i,(unsigned char)y,(unsigned char)j,11};
        selfCol->SetSettings(i,y,j,(selfCol->GetSettings(i,y,j)&0xf0)|11);
        while(head<tail){
            Cell a=q[head++];
            if(a.level<=7)continue;
            for(int k=0;k<6;++k){
                int xx=a.x+(k==0)-(k==1),yy=a.y+(k==2)-(k==3),zz=a.z+(k==4)-(k==5);
                if(xx<0 || zz<0 || xx>=CHUNK_SIZE || zz>=CHUNK_SIZE || yy<=0 || yy>=ceiling)continue;
                if(at(xx,yy,zz)!=0)continue;
                int old=selfCol->GetSettings(xx,yy,zz);
                if((old&15)>=a.level-1 || tail>=129)continue;
                selfCol->SetSettings(xx,yy,zz,(old&0xf0)|(a.level-1));
                q[tail++]={(unsigned char)xx,(unsigned char)yy,(unsigned char)zz,(unsigned char)(a.level-1)};
            }
        }
    };
    while(step==2 && st.lz<CHUNK_SIZE){
        const int j=st.lz++,z=z0+j;
        if(z>=worldLimit)continue;
        for(int i=0;i<CHUNK_SIZE && x0+i<worldLimit;++i){
            const int x=x0+i;
            auto get=[&](int y)->block_t{return at(i,y,j);};
            auto put=[&](int y,int id){write(i,y,j,(block_t)id);};
            const unsigned h=NetherFeatures::hash(seed,x,z);
            if(ceiling>70 && fort.build(x,z,get,put,brick,fence,lava,soul,flow)){
                for(int k=0;k<49;k++){
                    int cx,cz;
                    if(fort.cage(k,cx,cz) && x==cx && z==cz){put(fort.floor+3,Spawner::getID());break;}
                }
                int fx,fz;
                if(fort.treasure(x,z,fx,fz) && !get(fort.floor+1) && !get(fort.floor+2)){
                    put(fort.floor+1,fx<0?ChestBlock1::getID():fx>0?ChestBlock2::getID():
                                     fz<0?ChestBlock3::getID():ChestBlock4::getID());
                }
                if(get(fort.floor+1)==flow){
                    shine(i,fort.floor+2,j);
                    shine(i,fort.floor+6,j);
                }
                continue;
            }
            const float shore=GetValue2D3(x,z,2,0.34f,1.0f);
            int gap=0;
            for(int y=NETHER_LAVA_LEVEL-2;y<ceiling-1;++y){
                block_t tile=get(y);
                if(tile==0){++gap;continue;}
                const int air=gap;gap=0;
                if(tile!=netherrack)continue;
                const unsigned r=NetherFeatures::mix(h+(unsigned)y*0x27d4eb2du);
                // The anchor is the first AIR cell below a solid ceiling.
                if(air>=6 && y>44 && y<ceiling-3 && get(y-air-1)!=red && get(y-air-1)!=brown){
                    if(r%317==0 && air>=11 && get(y-air-1)!=fire){
                        for(int dy=1;dy<=air;++dy)put(y-dy,dy==1?lava:flow);
                        // The stream is emissive. One flood at the splash
                        // lights the landing without flooding every cell.
                        shine(i,y-air,j);
                    }else if(r%123==0 && i>=2 && j>=2 && i+2<CHUNK_SIZE && j+2<CHUNK_SIZE){
                        int drop=2+(r>>10)%3;
                        for(int dy=1;dy<=drop;++dy)put(y-dy,glow);
                        for(int dir=0;dir<4;++dir){
                            int dx=dir==0?-1:dir==1?1:0,dz=dir==2?-1:dir==3?1:0;
                            int len=(r>>(dir*2+8))&3;
                            for(int k=1;k<=len;++k){
                                int xx=i+dx,zz=j+dz,yy=y-k;
                                if(at(xx,yy,zz)!=0)break;
                                if(fort.build(x0+xx,z0+zz,get,[](int,int){},brick,fence,lava,soul,flow))break;
                                write(xx,yy,zz,glow);
                            }
                        }
                        shine(i,y-drop,j);
                    }
                }
                const block_t above=get(y+1);
                if(above!=0 && above!=lava)continue;
                if(y<=40 && shore>0.14f && (r&7)!=0){put(y,soul);continue;}
                if(y<=43 && shore< -0.19f && get(y-1)==netherrack){put(y,gravel);continue;}
                if(y<=35 && (r%22)==0){put(y,magma);continue;}
                if(above!=0 || get(y+2)!=0 || y<32)continue;
                if(r%157==0){
                    put(y+1,fire);
                    shine(i,y+1,j);
                }else if(r%101==0)put(y+1,(r&256)?red:brown);
            }
        }
        if(st.lz<CHUNK_SIZE && SliceBudgetSpent(startUs,budgetUs))return false;
    }
    // Sixteen deterministic centres replace a full-height hash scan.
    const unsigned key=NetherFeatures::hash(seed^0x724fab91u,cx,cz);
    for(int v=0;v<16;++v){
        const unsigned r=NetherFeatures::mix(key+v);
        int i=1+(r% (CHUNK_SIZE-2)),j=1+((r>>8)%(CHUNK_SIZE-2));
        int y=11+((r>>16)%(ceiling-12));
        for(int k=0;k<7;++k){
            int xx=i+(k==1)-(k==2),yy=y+(k==3)-(k==4),zz=j+(k==5)-(k==6);
            if(at(xx,yy,zz)==netherrack)write(xx,yy,zz,quartz);
        }
    }
    step=3;
    return true;
}

// Is the player-sized volume above this floor actually open? A three-block shaft in one column is not
// enough: the player lands in a one-wide hole in the middle of solid netherrack, the camera ends up
// inside the walls, and the view is netherrack seen from inside with the faces culled -- which reads
// as having spawned inside the ground, looking straight through it.
static bool NetherVolumeOpen(CraftWorld *world, int x, int y, int z)
{
    // y is the first air block; the player stands here and their head is one block up, so a 3x3
    // footprint at both levels has to be clear.
    for(int dy = 0; dy < 2; dy++)
        for(int dz = -1; dz <= 1; dz++)
            for(int dx = -1; dx <= 1; dx++)
                if(world->GetBlock(x + dx, y + dy, z + dz) != 0)
                    return false;
    return true;
}

// The nether cannot use groundHeight() for its spawn: that scans down from the top of the world, so
// in a dimension with a bedrock ceiling it returns the ceiling and the player would be placed on
// top of the world. This looks for a netherrack floor with a room above it instead, nearest the
// middle first, and above the lava sea so the player does not land in it.
bool WorldGenerator::FindNetherSpawn(CraftWorld *world, int &outX, int &outY, int &outZ)
{
    const block_t netherrack = Netherrack::getID();
    int worldLimit = world->worldLimit;
    int mid = worldLimit / 2;
    for(int r = 0; r <= 24; r++)
    {
        for(int dz = -r; dz <= r; dz++)
        {
            for(int dx = -r; dx <= r; dx++)
            {
                if(r > 0 && abs(dx) != r && abs(dz) != r)
                    continue;   // ring only, so nearer ground wins
                int x = mid + dx;
                int z = mid + dz;
                if(x < 3 || z < 3 || x >= worldLimit - 3 || z >= worldLimit - 3)
                    continue;
                // Highest floor first: the top of a cavern, so the player is under the ceiling
                // rather than on a ledge under an open shaft.
                for(int y = 70; y >= NETHER_LAVA_LEVEL + 2; y--)
                {
                    if(world->GetBlock(x, y, z) != netherrack)
                        continue;
                    if(!NetherVolumeOpen(world, x, y + 1, z))
                        continue;
                    outX = x;
                    outY = y + 1;
                    outZ = z;
                    return true;
                }
            }
        }
    }
    return false;
}

static bool SliceBudgetSpent(unsigned int startUs, unsigned int budgetUs)
{
    if(budgetUs == 0)
        return false;
    unsigned int now = sceKernelGetSystemTimeLow();
    return (unsigned int)((int)now - (int)startUs) >= budgetUs;
}

void WorldGenerator::FillHeightCacheFromColumn(CraftWorld *world, ChunkColumn *col)
{
    if(!world || !col)
        return;
    const int cs = col->chunkSize < 16 ? col->chunkSize : 16;
    const int h = col->height;
    const int x0 = col->cx * col->chunkSize;
    const int z0 = col->cz * col->chunkSize;
    const int worldType = world->worldType;
    for(int lz = 0; lz < 16; lz++)
    {
        for(int lx = 0; lx < 16; lx++)
        {
            int y = 0;
            if(lx < cs && lz < cs)
            {
                // Terrain top, not the tree on it: a parked cave job resumes from this
                // cache, and a canopy top here let caves carve right under a trunk.
                for(int sy = col->sectionCount - 1; sy >= 0 && y == 0; sy--)
                {
                    const ChunkSection* sec = col->sections[sy];
                    if(!sec)
                        continue;
                    const int baseY = sy << 4;
                    int topLy = (h - 1) - baseY;
                    if(topLy > 15) topLy = 15;
                    for(int ly = topLy; ly >= 0; ly--)
                    {
                        const block_t b = sec->blocks[ChunkColumn::SectionIndex(lx, ly, lz)];
                        if(b == 0 || b == WoodBlock::getID() || b == WhiteWoodBlock::getID() || b == DarkWoodBlock::getID()
                           || b == LeavesBlock::getID() || b == BirchLeaves::getID() || b == SpruceLeaves::getID()
                           || b == TallGrass::getID() || b == Fern::getID() || b == Flower1::getID() || b == Flower2::getID()
                           || b == Snow2::getID() || b == CaneBlock::getID() || b == CactusBlock::getID())
                            continue;
                        y = baseY + ly;
                        break;
                    }
                }
            }
            colHeights[lx][lz] = y;
            colBiomes[lx][lz] = BiomeAt(x0 + lx, z0 + lz, worldType);
        }
    }
}

void WorldGenerator::GenerateColumn(CraftWorld *world, int cx, int cz)
{
    int step = 0;
    GenerateColumnSlice(world, cx, cz, step, 0, 0);
}

bool WorldGenerator::GenerateColumnSlice(CraftWorld *world, int cx, int cz, int &step, unsigned int startUs, unsigned int budgetUs)
{
    int CHUNK_SIZE = world->CHUNK_SIZE;
    int WORLD_HEIGHT = world->WORLD_HEIGHT;
    int worldType = world->worldType;
    int waterLevel = world->waterLevel;
    if(waterLevel < 8)
        waterLevel = 58;
    int x0 = cx * CHUNK_SIZE;
    int z0 = cz * CHUNK_SIZE;

    // A dimension is generated by what the world *is*, not by the biome option that happened to be
    // picked when it was created, so this is checked before worldType. FlatNETHER routes here too:
    // it used to be a hardcoded slab in the spawn region and a full column when streamed, which is
    // why that world looked like one thing where it spawned and another thing past the spawn ring.
    // The nether column is sliced too, between carve bands and surface rows (GenerateNetherColumnSlice).
    // An unbudgeted call (a block read generating on demand) runs to the end on its own state, so it
    // cannot overwrite the streamer's column paused mid-carve in `netherSlice`.
    if(world->dimension == 1 || worldType == FlatNETHER)
    {
        if(budgetUs == 0)
        {
            NetherSliceState local;
            int localStep = 0;
            GenerateNetherColumnSlice(world, cx, cz, localStep, local, 0, 0);
            step = 3;
            return true;
        }
        return GenerateNetherColumnSlice(world, cx, cz, step, netherSlice, startUs, budgetUs);
    }

    // One column at a time, and the noise grid is that column's. Cleared when the terrain rows
    // finish so a later height sample cannot read a stale grid. The pin stays for the caves and
    // the trees, which write the same column.
    ChunkColumn* self = world->FindColumn(cx, cz);
    world->PinLastColumn(self);
    if(self)
        self->fileGenVersion = kTerrainGenVersion;
    const int selfCs = self ? self->chunkSize : CHUNK_SIZE;
    const int selfH = self ? self->height : WORLD_HEIGHT;
    const block_t rockId = RockBlock::getID();
    const block_t dirtId = DirtBlock::getID();
    const block_t coalId = CoalOre::getID();
    const block_t ironId = IronOre::getID();
    const block_t goldId = GoldBlock::getID();
    const block_t redstoneId = RedstoneOre::getID();
    const block_t lapisId = LapisOre::getID();
    const block_t diamondId = DiamondOre::getID();
    const block_t emeraldId = EmeraldOre::getID();
    while(step < CHUNK_SIZE)
    {
        int lz = step;
        for(int lx = 0; lx < CHUNK_SIZE; lx++)
        {
            int x = x0 + lx;
            int z = z0 + lz;
            if(x < 0 || z < 0 || x >= world->worldLimit || z >= world->worldLimit)
                continue;

            if(worldType == SUPERFLAT || worldType == FlatDesertLakes || worldType == FlatSnowyTaiga || worldType == FlatOcean)
            {
                world->GetBlock(x, 0, z) = bedrock::getID();
                world->GetBlock(x, 1, z) = dirtId;
                world->GetBlock(x, 2, z) = dirtId;
                world->GetBlock(x, 3, z) = dirtId;
                if(worldType == FlatOcean)
                {
                    world->GetBlock(x, 4, z) = SandBlock::getID();
                    for(int y = 5; y <= waterLevel && y < WORLD_HEIGHT; y++)
                        world->GetBlock(x, y, z) = WaterBlock::getID();
                }
                else
                    world->GetBlock(x, 4, z) = GrassBlock::getID();
                if(lx < 16 && lz < 16)
                    colHeights[lx][lz] = (worldType == FlatOcean) ? waterLevel : 4;
                continue;
            }

            int Height = BlendBorderHeight(world, x, z, DefaultTerrainHeight(x, z, WORLD_HEIGHT, worldType), CHUNK_SIZE);
            int biome = BiomeAt(x, z, worldType);
            if(lx < 16 && lz < 16)
            {
                colHeights[lx][lz] = Height;
                colBiomes[lx][lz] = biome;
            }
            PlaceTerrainColumn(world, x, z, Height, biome, waterLevel, WORLD_HEIGHT, self);

            unsigned int oreRng = (unsigned int)(genSeed ^ (x * 73856093) ^ (z * 19349663) ^ 0x27d4eb2du);
            if(oreRng == 0) oreRng = 1u;
            const int oreTop = (Height - 4 < selfH) ? (Height - 4) : selfH;
            if(self && lx < selfCs && lz < selfCs)
            {
                const int xzOff = lx | (lz << 8);
                int curSy = -1;
                ChunkSection* curSec = 0;
                for(int y = 5; y < oreTop; y++)
                {
                    const int sy = y >> 4;
                    if(sy != curSy)
                    {
                        curSy = sy;
                        curSec = self->sections[sy];
                    }
                    if(!curSec)
                        continue;
                    block_t& cell = curSec->blocks[xzOff | ((y & 15) << 4)];
                    if(cell != rockId)
                        continue;
                    oreRng ^= oreRng << 13; oreRng ^= oreRng >> 17; oreRng ^= oreRng << 5;
                    unsigned int r = oreRng % 400u;
                    if(r < 2u)
                        cell = coalId;
                    else if(r == 2u && y < 56)
                        cell = ironId;
                    else if(r == 3u && y < 30)
                        cell = goldId;
                    else if(r == 4u && y < 15)
                        cell = redstoneId;
                    else if(r == 5u && y < 34 && ((oreRng >> 16) & 1u) == 0u)
                        cell = lapisId;
                    else if(r == 6u && y < 14 && ((oreRng >> 16) % 3u) == 0u)
                        cell = diamondId;
                    else if(r == 7u && y < 32 && ((oreRng >> 16) & 7u) == 0u)
                        cell = emeraldId;
                }
            }
            else
            {
                for(int y = 5; y < Height-4; y++)
                {
                    if(world->GetBlock(x, y, z) != rockId)
                        continue;
                    oreRng ^= oreRng << 13; oreRng ^= oreRng >> 17; oreRng ^= oreRng << 5;
                    unsigned int r = oreRng % 400u;
                    if(r < 2u)
                        world->GetBlock(x, y, z) = coalId;
                    else if(r == 2u && y < 56)
                        world->GetBlock(x, y, z) = ironId;
                    else if(r == 3u && y < 30)
                        world->GetBlock(x, y, z) = goldId;
                    else if(r == 4u && y < 15)
                        world->GetBlock(x, y, z) = redstoneId;
                    else if(r == 5u && y < 34 && ((oreRng >> 16) & 1u) == 0u)
                        world->GetBlock(x, y, z) = lapisId;
                    else if(r == 6u && y < 14 && ((oreRng >> 16) % 3u) == 0u)
                        world->GetBlock(x, y, z) = diamondId;
                    else if(r == 7u && y < 32 && ((oreRng >> 16) & 7u) == 0u)
                        world->GetBlock(x, y, z) = emeraldId;
                }
            }
        }
        step++;
        if(SliceBudgetSpent(startUs, budgetUs))
            return false;
    }

    // Hand the streamed column back once, with the surface and its water in place and the caves not
    // started. The caller lights that surface and the mesher draws it while the slices below carve.
    // A sync caller (budget 0) never stops here, so spawn terrain is unchanged.
    if(budgetUs != 0 && step == CHUNK_SIZE && world->pauseAfterTerrain)
    {
        world->pauseAfterTerrain = false;
        ChunkColumn* col = world->FindColumn(cx, cz);
        if(col)
        {
            int maxH = 0;
            int minH = 0x7fffffff;
            int n = CHUNK_SIZE < 16 ? CHUNK_SIZE : 16;
            for(int lz = 0; lz < n; lz++)
                for(int lx = 0; lx < n; lx++)
                {
                    if(colHeights[lx][lz] > maxH)
                        maxH = colHeights[lx][lz];
                    if(colHeights[lx][lz] < minH)
                        minH = colHeights[lx][lz];
                }
            if(minH > maxH)
                minH = maxH;
            // The whole band, not just the summit: the mesher draws every section the ground passes
            // through, so a hillside's lower half does not wait for the caves under it.
            col->surfaceY = maxH;
            col->surfaceMinY = minH;
            col->surfaceKnown = true;
        }
        noiseGridOn = false;
        return false;
    }

    int caveSteps = 0;
    for(int lz = 0; lz + 1 < CHUNK_SIZE && lz + 1 < 16; lz += 2)
        caveSteps++;
    int decorateAt = CHUNK_SIZE + caveSteps;
    bool carve = world->makeCaves && worldType != SUPERFLAT && worldType != FlatOcean && worldType != FlatNETHER;
    if(!carve)
        step = decorateAt;

    // Caves: one 3D noise sample is shared by a 2x2 block footprint (4x fewer sdnoise3
    // calls, this was the most expensive part of a streamed column) and nothing is
    // carved under the sea floor. One 2-block strip per resume, so a strip that runs
    // long is the frame, not the whole column.
    while(step < decorateAt)
    {
        int lz = (step - CHUNK_SIZE) * 2;
        for(int lx = 0; lx + 1 < CHUNK_SIZE && lx + 1 < 16; lx += 2)
        {
            int x = x0 + lx;
            int z = z0 + lz;
            if(x < 0 || z < 0 || x + 1 >= world->worldLimit || z + 1 >= world->worldLimit)
                continue;
            int h = colHeights[lx][lz];
            int h2 = colHeights[lx + 1][lz];
            if(h2 < h) h = h2;
            h2 = colHeights[lx][lz + 1];
            if(h2 < h) h = h2;
            h2 = colHeights[lx + 1][lz + 1];
            if(h2 < h) h = h2;
            if(h < waterLevel - 1)
                continue;
            int yEnd = h - 8;
            if(yEnd > WORLD_HEIGHT - 2)
                yEnd = WORLD_HEIGHT - 2;
            for(int y = 8; y < yEnd; y++)
            {
                if(GetValue3D(x, y, z, 1, 0.09f, 1.0f) <= 0.52f)
                    continue;
                if(self && lx + 1 < selfCs && lz + 1 < selfCs && y < selfH)
                {
                    ChunkSection* sec = self->sections[y >> 4];
                    if(!sec)
                        continue;
                    const int lyOff = (y & 15) << 4;
                    for(int dz = 0; dz < 2; dz++)
                    {
                        block_t* row = sec->blocks + (lx | lyOff | ((lz + dz) << 8));
                        for(int dx = 0; dx < 2; dx++)
                        {
                            block_t& b = row[dx];
                            if(b == rockId || b == dirtId || b == coalId || b == ironId)
                                b = 0;
                        }
                    }
                }
                else
                {
                    for(int dz = 0; dz < 2; dz++)
                    {
                        for(int dx = 0; dx < 2; dx++)
                        {
                            block_t& b = world->GetBlock(x + dx, y, z + dz);
                            if(b == rockId || b == dirtId || b == coalId || b == ironId)
                                b = 0;
                        }
                    }
                }
            }
        }
        step++;
        if(SliceBudgetSpent(startUs, budgetUs))
            return false;
    }

    if(step == decorateAt)
    {
        if(SliceBudgetSpent(startUs, budgetUs))
            return false;
        if(worldType != SUPERFLAT && worldType != FlatOcean && worldType != FlatNETHER && worldType != FlatDesertLakes && worldType != FlatSnowyTaiga)
        {
            ChunkColumn* self = world->FindColumn(cx, cz);
            if(!self || !self->decorated)
                DecorateColumn(world, cx, cz, true);
            if(self)
                self->decorated = true;
        }
        step++;
        if(world->columnArrivedHook)
        {
            ChunkColumn* col = world->FindColumn(cx, cz);
            if(col)
                world->columnArrivedHook(world, col, CraftWorld::kColumnTerrain);
        }
    }
    noiseGridOn = false;
    // A finished overworld column may grow one animal pair. A column read back from the card
    // never reaches here, so a saved herd is not joined by a second one.
    world->TryAnimalPack(cx, cz);
    return true;
}

// Surface / underground features for one 16x16 column. Used for spawn columns and
// streamed columns alike so both look the same. Everything here stays inside the
// column except tree canopies and pockets, which may spill into loaded neighbours.
void WorldGenerator::DecorateColumn(CraftWorld *world, int cx, int cz, bool useCache)
{
    int CHUNK_SIZE = world->CHUNK_SIZE;
    int WORLD_HEIGHT = world->WORLD_HEIGHT;
    int worldType = world->worldType;
    int waterLevel = world->waterLevel;
    if(waterLevel < 8)
        waterLevel = 58;
    int x0 = cx * CHUNK_SIZE;
    int z0 = cz * CHUNK_SIZE;
    if(x0 < 0 || z0 < 0 || x0 >= world->worldLimit || z0 >= world->worldLimit)
        return;
    if(CHUNK_SIZE > 16)
        useCache = false;

    int biome = useCache ? colBiomes[CHUNK_SIZE / 2][CHUNK_SIZE / 2] : BiomeAt(x0 + CHUNK_SIZE / 2, z0 + CHUNK_SIZE / 2, worldType);
    // forest density varies inside a biome so woods have clearings and thickets
    float forestNoise = GetValue2D3(x0 + 8, z0 + 8, 1, 0.12f, 1.0f);
    // Flora patch field: where plants cluster inside a chunk. Reuses the 2D field with a different
    // scale/offset so the patches do not line up with the tree density modulation.
    float floraRaw = GetValue2D2(x0 + 5000, z0 - 7000, 1, 0.09f, 1.0f);
    float floraPatch = floraRaw * 0.5f + 0.5f;
    if(floraPatch < 0.0f) floraPatch = 0.0f;
    if(floraPatch > 1.0f) floraPatch = 1.0f;
    bool inVillage = VillageGen::ColumnTouchesVillage(world, this, cx, cz);

    // ---- underground pockets: dirt, gravel, lava, water ----
    for(int p = 0; p < 2; p++)
    {
        int px = x0 + rand() % CHUNK_SIZE;
        int pz = z0 + rand() % CHUNK_SIZE;
        int py = 6 + rand() % 50;
        if(world->GetBlock(px, py, pz) == RockBlock::getID())
            world->BuildBlockSphere(1.5f + (rand() % 10) / 10.0f, (p == 0) ? DirtBlock::getID() : Gravel::getID(), px, py, pz, RockBlock::getID());
    }
    if(rand() % 9 == 0)
    {
        int px = x0 + 4 + rand() % (CHUNK_SIZE - 8);
        int pz = z0 + 4 + rand() % (CHUNK_SIZE - 8);
        int py = 9 + rand() % 14;
        bool solid = true;
        for(int dx = -3; dx <= 3 && solid; dx++)
            for(int dy = -3; dy <= 4 && solid; dy++)
                for(int dz = -3; dz <= 3 && solid; dz++)
                    if(world->GetBlock(px + dx, py + dy, pz + dz) == 0)
                        solid = false;
        if(solid)
        {
            float r = 2.0f + (rand() % 10) / 10.0f;
            world->BuildBlockSphere(r, Lava::getID(), px, py, pz);
            for(int dx = -3; dx <= 3; dx++)
                for(int dy = 0; dy <= 4; dy++)
                    for(int dz = -3; dz <= 3; dz++)
                        if(world->GetBlock(px + dx, py + dy, pz + dz) == Lava::getID())
                            world->GetBlock(px + dx, py + dy, pz + dz) = 0;
        }
    }

    // ---- surface pass ----
    // Village columns skip trees and plants so houses are not buried by later decoration.
    for(int lz = 0; !inVillage && lz < CHUNK_SIZE; lz++)
    {
        for(int lx = 0; lx < CHUNK_SIZE; lx++)
        {
            int x = x0 + lx;
            int z = z0 + lz;
            int y;
            if(useCache)
            {
                // terrain top is known; only a tree/pocket could have changed it, so a
                // short scan from a few blocks above is enough (no 112-block walk)
                int top = colHeights[lx][lz] + 3;
                if(top >= WORLD_HEIGHT) top = WORLD_HEIGHT - 1;
                y = -1;
                for(int yy = top; yy >= 0; yy--)
                {
                    block_t b = world->GetBlock(x, yy, z);
                    if(b != 0 && b != Snow2::getID())
                    {
                        y = yy;
                        break;
                    }
                }
            }
            else
                y = world->groundHeightExcept(x, z, Snow2::getID());
            if(y < 3 || y + 3 >= WORLD_HEIGHT)
                continue;
            block_t ground = world->GetBlock(x, y, z);
            block_t above = world->GetBlock(x, y + 1, z);
            bool open = (above == 0 || above == Snow2::getID());
            if(!open)
                continue;
            bool onGrass = (ground == GrassBlock::getID());
            bool onDirt = (ground == DirtBlock::getID());
            bool onSnow = (ground == SnowSoil::getID());
            bool onSand = (ground == SandBlock::getID());
            bool inner = (lx >= 2 && lx < CHUNK_SIZE - 2 && lz >= 2 && lz < CHUNK_SIZE - 2);
            // Per-cell biome (the cache is per-cell): using the column centre's biome for the
            // interior put spruce in oak woods and oaks on desert edges wherever a border
            // crossed a column.
            int localBiome = useCache ? colBiomes[lx][lz] : BiomeAt(x, z, worldType);
            (void)biome;

            // sugar cane on sand next to water at sea level
            if(onSand && y == waterLevel && HashUnit(x, z, 11) < 0.071f)
            {
                if(world->GetBlock(x - 1, y, z) == WaterBlock::getID() || world->GetBlock(x + 1, y, z) == WaterBlock::getID() ||
                   world->GetBlock(x, y, z - 1) == WaterBlock::getID() || world->GetBlock(x, y, z + 1) == WaterBlock::getID())
                {
                    int h = 1 + (int)(HashUnit(x, z, 17) * 3.0f);
                    for(int cy = y + 1; cy <= y + h && cy < WORLD_HEIGHT - 1; cy++)
                        world->GetBlock(x, cy, z) = CaneBlock::getID();
                    continue;
                }
            }

            if(localBiome == BIOME_DESERT)
            {
                // Vanilla puts 10 cactus attempts in every desert chunk; this was 0.011 of sand
                // columns, which measured 2.7 per chunk -- rare enough that cacti read as absent,
                // and only 5% of the world is desert. Measured target is ~9.5/chunk.
                if(onSand && y > waterLevel && HashUnit(x, z, 12) < 0.039f && world->GetBlock(x, y + 2, z) == 0)
                {
                    int h = 1 + (int)(HashUnit(x, z, 18) * 3.0f);
                    bool room = true;
                    for(int cy = y + 1; cy <= y + h && room; cy++)
                        if(world->GetBlock(x - 1, cy, z) != 0 || world->GetBlock(x + 1, cy, z) != 0 || world->GetBlock(x, cy, z - 1) != 0 || world->GetBlock(x, cy, z + 1) != 0)
                            room = false;
                    if(room)
                        for(int cy = y + 1; cy <= y + h && cy < WORLD_HEIGHT - 1; cy++)
                            world->GetBlock(x, cy, z) = CactusBlock::getID();
                }
                continue;
            }

            if(localBiome == BIOME_SNOW)
            {
                if(!world->makeTrees || !onSnow || !inner || y <= waterLevel)
                    continue;
                // Taiga in vanilla is 10 spruce attempts per chunk; this was 0.022 per column,
                // measured 2.7 per chunk, which made snowy ground look like bare snowfield.
                if(HashUnit(x, z, 14) < 0.064f * (1.0f + forestNoise * 0.5f))
                {
                    // spruce trunk starts at the block passed in; ground below becomes dirt
                    world->GetBlock(x, y + 1, z) = 0;
                    GenerateSpruceTree(world->worldLimit, world, x, y + 1, z);
                    if(world->GetBlock(x, y + 1, z) == 0)
                        world->GetBlock(x, y + 1, z) = Snow2::getID();
                }
                continue;
            }

            // plains / forest
            if(!(onGrass || onDirt))
                continue;
            if(y <= waterLevel)
                continue;

            if(world->makeTrees && inner)
            {
                // Tree density and species belong to the biome, and the roll is a hash of the
                // position: the old per-cell rand() made the same ground grow different trees
                // depending on which column generated first, and mixed species everywhere.
                //
                // The numbers below are set from measured per-chunk counts, not by feel:
                // tools/gen-audit.cpp counts what these rolls actually place, and vanilla 1.7's
                // BiomeDecorator is 10 trees per forest chunk, ~2 per swamp chunk and 10 spruce
                // per taiga chunk. Forest was 6.7/chunk and taiga 2.7, so both read as thin.
                float density;
                if(localBiome == BIOME_FOREST)
                    density = 0.075f;    // ~10/chunk
                else if(localBiome == BIOME_SWAMP)
                    density = 0.014f;    // ~2/chunk
                else if(localBiome == BIOME_MOUNTAINS)
                    density = (y < 76) ? 0.015f : 0.0f;   // ~1/chunk in the foothills
                else
                    density = 0.002f;    // ~0.3/chunk: vanilla plains are nearly treeless
                density *= 1.0f + forestNoise * 0.6f;
                if(HashUnit(x, z, 14) < density)
                {
                    if(onDirt)
                        world->GetBlock(x, y, z) = GrassBlock::getID();
                    float kind = HashUnit(x, z, 15);
                    if(localBiome == BIOME_MOUNTAINS)
                        GenerateSpruceTree(world->worldLimit, world, x, y + 1, z);
                    else if(localBiome == BIOME_SWAMP)
                        GenerateClassicTree(world->worldLimit, world, x, y, z, WoodBlock::getID(), LeavesBlock::getID());
                    else if(localBiome == BIOME_FOREST && kind >= 0.87f)
                        GenerateSpruceTree(world->worldLimit, world, x, y + 1, z);
                    else if(kind < 0.62f || localBiome != BIOME_FOREST)
                    {
                        if(localBiome == BIOME_PLAINS && kind >= 0.8f)
                            GenerateClassicTree(world->worldLimit, world, x, y, z, WhiteWoodBlock::getID(), BirchLeaves::getID());
                        else
                            GenerateClassicTree(world->worldLimit, world, x, y, z, WoodBlock::getID(), LeavesBlock::getID());
                    }
                    else
                        GenerateClassicTree(world->worldLimit, world, x, y, z, WhiteWoodBlock::getID(), BirchLeaves::getID());
                    continue;
                }
            }

            if(!onGrass)
                continue;

            // pumpkin patches (rare, clustered)
            if(HashUnit(x, z, 19) < 0.0014f)
            {
                for(int dx = -1; dx <= 1; dx++)
                    for(int dz = -1; dz <= 1; dz++)
                    {
                        if(HashUnit(x + dx, z + dz, 20) < 0.66f)
                            continue;
                        int gy = world->groundHeight(x + dx, z + dz);
                        if(gy <= 0 || gy + 1 >= WORLD_HEIGHT)
                            continue;
                        block_t g = world->GetBlock(x + dx, gy, z + dz);
                        if((g == GrassBlock::getID() || g == DirtBlock::getID()) && world->GetBlock(x + dx, gy + 1, z + dz) == 0)
                        {
                            world->GetBlock(x + dx, gy, z + dz) = DirtBlock::getID();
                            world->GetBlock(x + dx, gy + 1, z + dz) = 73 + rand() % 4;
                        }
                    }
                continue;
            }

            // Surface flora. Measured against vanilla and it was 7x too dense: 71 grass and 31
            // flower columns per plains chunk, against vanilla's 10 and 4, so the ground was a
            // carpet instead of a lawn with tufts. The percentages below come from that census
            // (tools/gen-audit.cpp), which reports the per-chunk count for any rate.
            //
            // Vanilla does not scatter evenly either -- it plants in patches. `floraPatch` is a
            // per-chunk field that makes most of a chunk sparse and one part of it clustered, which
            // is what a real plains floor looks like.
            if(world->GetBlock(x, y + 1, z) != 0)
                continue;
            int plant = (int)(HashUnit(x, z, 16) * 100.0f);
            // per-mille of grass columns, before the patch multiplier
            int grassChance = (localBiome == BIOME_FOREST) ? 2
                            : (localBiome == BIOME_SWAMP) ? 2
                            : (localBiome == BIOME_MOUNTAINS) ? 1
                            : 4;    // plains
            int flowerChance = (localBiome == BIOME_PLAINS) ? 1
                             : (localBiome == BIOME_FOREST) ? 1
                             : 0;
            float patchMul = 0.35f + floraPatch * 1.65f;      // 0.35 .. 2.0
            if(patchMul < 0.2f) patchMul = 0.2f;
            int grassRoll = (int)(HashUnit(x, z, 24) * 100.0f);
            int flowerRoll = (int)(HashUnit(x, z, 25) * 100.0f);
            if(grassRoll < (int)(grassChance * patchMul + 0.5f))
                world->GetBlock(x, y + 1, z) = TallGrass::getID();
            else if(flowerRoll < (int)(flowerChance * patchMul + 0.5f))
            {
                world->GetBlock(x, y + 1, z) = (HashUnit(x, z, 21) < 0.5f) ? Flower1::getID() : Flower2::getID();
                // Vanilla flower patches are several blocks wide; grow this one by one block so a
                // flower reads as a patch and not a single stem in the grass.
                for(int f = 0; f < 1; f++)
                {
                    int fx = x + (int)(HashUnit(x, z, 30 + f) * 5.0f) - 2;
                    int fz = z + (int)(HashUnit(x, z, 32 + f) * 5.0f) - 2;
                    int fy = world->groundHeightExcept(fx, fz, Snow2::getID());
                    if(fy <= waterLevel || fy + 1 >= WORLD_HEIGHT)
                        continue;
                    if(world->GetBlock(fx, fy, fz) == GrassBlock::getID() &&
                       world->GetBlock(fx, fy + 1, fz) == 0 &&
                       HashUnit(fx, fz, 26) < 0.5f)
                        world->GetBlock(fx, fy + 1, fz) = (HashUnit(fx, fz, 27) < 0.5f) ? Flower1::getID() : Flower2::getID();
                }
            }
            else if(plant >= 97 && localBiome == BIOME_FOREST && HashUnit(x, z, 22) < 0.35f)
            {
                // mushrooms hide in darker forest
                world->GetBlock(x, y + 1, z) = (HashUnit(x, z, 23) < 0.5f) ? Mooshroom1::getID() : Mooshroom2::getID();
            }
        }
    }

    VillageGen::TryPlaceVillage(world, this, cx, cz);
}

void WorldGenerator::DecorateSpawnRegion(CraftWorld *world)
{
    int cs = world->CHUNK_SIZE;
    if(cs <= 0)
        return;
    for(int z = world->genMinZ; z < world->genMaxZ; z += cs)
        for(int x = world->genMinX; x < world->genMaxX; x += cs)
            DecorateColumn(world, x / cs, z / cs);
}
