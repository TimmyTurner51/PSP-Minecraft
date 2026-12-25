#include "MonsterSpawnerEntity.h"

MonsterSpawnerEntity::MonsterSpawnerEntity(int create_x, int create_y, int create_z, std::string create_mobToSpawn) : BlockEntity(create_x, create_y, create_z)
{
    mobToSpawn = "";
    mobToSpawn = create_mobToSpawn;
    forceSpawn = false;

    minSpawnDelay = 20.0f;
    maxSpawnDelay = 40.0f;

    minSpawnCount = 1;
    maxSpawnCount = 2;

    delay = 5.0f;

    actArea = BoundingBox(Vector3(GetX()-10,GetY()-6,GetZ()-10),Vector3(GetX()+10,GetY()+6,GetZ()+10));
}

void MonsterSpawnerEntity::SetStandardProperties()
{
    minSpawnDelay = 20.0f;
    maxSpawnDelay = 40.0f;

    minSpawnCount = 1;
    maxSpawnCount = 2;

    delay = 5.0f;

    actArea = BoundingBox(Vector3(GetX()-10,GetY()-6,GetZ()-10),Vector3(GetX()+10,GetY()+6,GetZ()+10));
}

bool MonsterSpawnerEntity::ItIsTimeToSpawn()
{
    return forceSpawn;
}

std::string MonsterSpawnerEntity::MobToSpawn()
{
    return mobToSpawn;
}

int MonsterSpawnerEntity::MobCountToSpawn()
{
    return minSpawnCount+rand()%(maxSpawnCount-minSpawnCount+1);
}

void MonsterSpawnerEntity::Update(float dt)
{
    delay -= dt;

    if(delay <= 0.0f)
    {
        delay = minSpawnDelay + rand() % ((int)(maxSpawnDelay-minSpawnDelay+1));

        forceSpawn = true;
    }

}

MonsterSpawnerEntity::~MonsterSpawnerEntity()
{

}


namespace {
const char* const cageNames[]={" ","zombie","creeper","spider","skeleton","pig","cow",
    "sheep","chicken","villager","iron_golem","blaze","zombie_pigman","magma_cube","ghast"};
}
int MonsterSpawnerEntity::KindId() const{
    for(int i=1;i<=GhastMob;i++)if(mobToSpawn==cageNames[i])return i;
    return Empty;
}
void MonsterSpawnerEntity::SetKind(int id){
    mobToSpawn=cageNames[id>0 && id<=GhastMob?id:Empty];
    delay=5.f;
    forceSpawn=false;
    displayRotation=effectWait=0;
}
