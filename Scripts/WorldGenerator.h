#ifndef WorldGenerator_H
#define WorldGenerator_H

#include <Aurora/Math/Frustum.h>
#include <math.h>
#include <psptypes.h>

#include <noisepp/Noise.h>
#include <noisepp/NoiseUtils.h>
#include <noisepp/NoiseBuilders.h>

#include <pspiofilemgr.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>

#include <zlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <errno.h>

#include "SimplexNoise.h"
#include "Chest2.h"
#include "MonsterSpawnerEntity.h"



#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <psppower.h>
#include <psptypes.h>
#include <pspge.h>
#include <psputils.h>

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>

#include <stdarg.h>

class CraftWorld;
class ChunkColumn;
using namespace noisepp;

class WorldGenerator
{
	public:
		void initRandompMap(int worldSize, int worldHeight, int chunkSize, CraftWorld *world, bool makeTrees,bool makeWater,bool makeCaves, unsigned int seedII, int worldType);
		void GenerateColumn(CraftWorld *world, int cx, int cz);
		// One slice of GenerateColumn. `step` is how far this column has already been built; a budget of
		// 0 runs until the column is finished. Returns true when nothing is left.
		bool GenerateColumnSlice(CraftWorld *world, int cx, int cz, int &step, unsigned int startUs, unsigned int budgetUs);
		// Rebuild colHeights/colBiomes from a column that already has terrain so caves
		// can resume after the streamer left to fill a hole in front of the player.
		void FillHeightCacheFromColumn(CraftWorld *world, ChunkColumn *col);
		void initTrees(int WORLD_SIZE,  CraftWorld *world, PerlinModule* perlin, int seed);
		void initRandomTrees(int WORLD_SIZE,  CraftWorld *world);

		void initPumpkins(int WORLD_SIZE,  CraftWorld *world);

		void initFlowers(int WORLD_SIZE, CraftWorld *world);
		void initGrass(int WORLD_SIZE, CraftWorld *world);
		void initOtherVegetation(int WORLD_SIZE, CraftWorld *world);

		void initLavaPools(int WORLD_SIZE, CraftWorld *world);
		void initBiome(int WORLD_SIZE, CraftWorld *world, PerlinModule* perlin, int seed);

		void initCanes(int WORLD_SIZE, CraftWorld *world, int waterLevel);
		void initBedrock(int WORLD_SIZE, CraftWorld *world);
        void initBeachSand(int WORLD_SIZE, CraftWorld *world);

        void initErosion(int WORLD_SIZE, CraftWorld *world);

        void initOre(int WORLD_SIZE, CraftWorld *world, int oreID, float oreConcentration, int oreLowestBoundary, int oreHighestBoundary, int variations);

		void initDungeons(int WORLD_SIZE, CraftWorld *world);

        void initClay(int WORLD_SIZE, CraftWorld *world);
		void initDirt(int WORLD_SIZE, CraftWorld *world);
		void initGravel(int WORLD_SIZE, CraftWorld *world);
		void initLavaLakes(int WORLD_SIZE, CraftWorld *world);
        void initWaterLakes(int WORLD_SIZE, CraftWorld *world);

        int GenerateOreVine(int WORLD_SIZE, CraftWorld *world, int x, int y, int z, int oreID, int type);

        void GeneratePileOfLeaves(CraftWorld *world, int x, int y, int z);
        void GenerateClassicTree(int WORLD_SIZE, CraftWorld *world, int x, int y, int z, int trunkBlock, int leavesBlock);
        void GenerateSpruceTree(int WORLD_SIZE, CraftWorld *world, int x, int y, int z);

        float InterpolateBiomeNoise(int wx, int wz);
        float InterpolateMoistureNoise(int wx, int wz);
        float InterpolateElevationNoise(int wx, int wz);
        float InterpolateRoughnessNoise(int wx, int wz);
        // Filled for the column being generated. Elevation and roughness sample a coarse grid and
        // interpolate; doing that per block repeated the same noise calls across the whole 16x16.
        void PrepareColumnNoise(int x0, int z0, int chunkSize);
        float SampleElevation(int ix, int iz);
        float SampleRoughness(int ix, int iz);
        int DefaultTerrainHeight(int x, int z, int worldHeight, int worldType = -1);
        // Top block of the bare terrain at (x, z) before caves and decoration, without generating
        // anything. Matches what GenerateColumn puts there for every overworld type.
        int SurfaceHeightAt(int x, int z, int worldType, int worldHeight);
        void PlaceDefaultTerrainColumn(CraftWorld *world, int x, int z, int worldType, int waterLevel, int worldHeight);
        void PlaceTerrainColumn(CraftWorld *world, int x, int z, int Height, int biome, int waterLevel, int worldHeight, ChunkColumn *col = 0);

        // Biomes from a climate map: temperature and moisture are large-scale fields (moisture is
        // sampled from the 3D noise, because this engine's 2D fields all share one permutation
        // table and so track each other). Spawn and streamed columns sample the same fields, so
        // they agree everywhere.
        enum Biome { BIOME_PLAINS = 0, BIOME_FOREST = 1, BIOME_DESERT = 2, BIOME_SNOW = 3,
                     BIOME_MOUNTAINS = 4, BIOME_SWAMP = 5 };
        int BiomeAt(int x, int z, int worldType);
        void ClimateAt(int x, int z, float& temp, float& moist);
        // Ridged mountain field: ranges run along its zero crossings. RidgeFactor is 0 away from a
        // range and 1 on the spine, so foothills rise before the biome line.
        float MountainFieldAt(int x, int z);
        // Unmasked ridge band (0..1): the wide lift spread over the foothills.
        float RidgeBandAt(int x, int z);
        // Band gated by the massif mask. This is what classifies mountains and lifts the range.
        float RidgeFactorAt(int x, int z);
        // 0..1 gate that decides whether this region is a mountain massif at all.
        float MassifMaskAt(int x, int z);
        // Per-biome height shape (base, hill amplitude, ridge extra, continent amplitude), blended
        // on a 32-block grid so heights never jump at a biome border.
        void BiomeHeightParams(int x, int z, float& base, float& amp, float& ridge, float& contAmp);
        // Large-scale sea / lake fields. Water is decided by these, not by hills punching through
        // sea level -- that was the 1-2 block water strips in sand.
        float SeaFieldAt(int x, int z);
        float LakeFieldAt(int x, int z);
        // How far below sea level this cell is a real basin (0 = land).
        float WaterDepression(int x, int z, int biome);
        // Deterministic [0,1) from position and a salt: decoration must not depend on the order
        // columns happen to generate in (the global rand() did).
        float HashUnit(int x, int z, int salt);
        int genSeed;
        int paramCellX, paramCellZ;
        float paramNode[2][2][4];
        bool paramCellValid;
        // Height and climate are sampled every kNodeStep blocks and interpolated between, as
        // Minecraft does: a column is 5x5 full samples instead of 16x16. Each cache holds an
        // 8x8 window of nodes, which covers one column's 5x5. Climate is separate because the
        // height node reads biomes (BiomeHeightParams), which read climate nodes.
        static const int kNodeStep = 4;
        struct HeightNode { int gx, gz; float h, sea, lake; bool valid; };
        struct ClimateNode { int gx, gz; float temp, wet, rf; bool valid; };
        HeightNode heightNodes[64];
        ClimateNode climateNodes[64];
        const HeightNode& HeightNodeRef(int gx, int gz);
        float HeightNodeAt(int gx, int gz);
        void SampleSeaLake(int x, int z, float& outSea, float& outLake);
        void ClimateNodeAt(int gx, int gz, float& temp, float& wet, float& rf);
        float RawTerrainHeight(int x, int z, float* outSea = 0, float* outLake = 0);
        // eases a new column's heights toward a neighbouring older-generation column's edge
        int BlendBorderHeight(CraftWorld *world, int x, int z, int height, int chunkSize);
        // useCache: colHeights/colBiomes were just filled by GenerateColumn for this column
        void DecorateColumn(CraftWorld *world, int cx, int cz, bool useCache = false);
        void DecorateSpawnRegion(CraftWorld *world);
        void DebugPlaceAt(CraftWorld *world, int wx, int wz);
        // The nether: one solid netherrack mass with caverns carved out of it, a lava sea at
        // NETHER_LAVA_LEVEL, and bedrock floor and ceiling. Used both for a streamed column and for
        // the spawn region, so the two cannot disagree.
        void GenerateNetherColumn(CraftWorld *world, int cx, int cz);
        // Where a sliced nether column stopped: the carve's next y band and the field sampled at it,
        // and the next surface row. `step` is 0 mass, 1 carve, 2 surfaces, 3 done.
        struct NetherSliceState
        {
            int y;
            int lz;
            float bandNear[17][17];
        };
        bool GenerateNetherColumnSlice(CraftWorld *world, int cx, int cz, int &step, NetherSliceState &st,
                                       unsigned int startUs, unsigned int budgetUs);
        // The streamer's column in flight. One job at a time; a new job always starts at step 0,
        // which reinitialises this.
        NetherSliceState netherSlice;
        // Nearest netherrack floor with headroom above it, above the lava sea. Returns false if
        // there is none anywhere near the middle of the world.
        bool FindNetherSpawn(CraftWorld *world, int &outX, int &outY, int &outZ);
        int colHeights[16][16];
        int colBiomes[16][16];
        bool noiseGridOn;
        int elevX0, elevZ0, elevNX, elevNZ;
        float elevGrid[8][8];
        int roughX0, roughZ0, roughNX, roughNZ;
        float roughGrid[12][12];

        SimplexNoise func1,func2,func3;

        float GetValue3D(int wx, int wy, int wz, int octaves, float startFrequency, float startAmplitude);
        float GetValue2D(int wx, int wz, int octaves, float startFrequency, float startAmplitude);
        float GetValue2D2(int wx, int wz, int octaves, float startFrequency, float startAmplitude);
        float GetValue2D3(int wx, int wz, int octaves, float startFrequency, float startAmplitude);
        void SetSeed(int seed);
};

#endif
