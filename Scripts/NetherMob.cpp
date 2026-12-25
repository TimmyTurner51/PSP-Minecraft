#include <Aurora/Graphics/Effects/Particle.h>
#include "CraftWorld2.h"
#include <Aurora/Graphics/Effects/InventoryPlayer.h>
#include "TextureHelper.h"
#include "SoundManager.h"
#include "NetherFeatures.h"
#include <Aurora/Graphics/TextureManager.h>
#include <cmath>
#include <cstdlib>

namespace {
const float tau=6.2831853f;
bool clearBox(CraftWorld* w,Vector3 p,float radius,float down,float up){
    if(p.y-down<1 || p.y+up>=w->WORLD_HEIGHT)return false;
    for(int x=(int)floorf(p.x-radius);x<=(int)floorf(p.x+radius);x++)
    for(int z=(int)floorf(p.z-radius);z<=(int)floorf(p.z+radius);z++){
        if(!w->ColumnLoadedAt(x,z))return false;
        for(int y=(int)(p.y-down);y<=(int)(p.y+up);y++)
            if(w->BlockSolid(x,y,z) || w->BlockIsLava(w->GetBlock(x,y,z)))return false;
    }
    return true;
}

// One Ghast shot or a three-shot Blaze volley. Positions and lifetime belong to its
// owner and are discarded with the encounter on dimension changes.
bool cube(int t){return t==Zombie::TinyCube || t==Zombie::LargeCube || t==Zombie::LavaCube;}
float scaleFor(int t){return t==Zombie::TinyCube?.5f:t==Zombie::LargeCube?2.f:1.f;}
class Encounter : public Zombie {
    bool returned=false;
    float flash=0;
    Vector3 blast;
    void explode(Vector3 p,bool direct){
        flash=.24f;blast=p;
        SoundManager::Instance()->TNTSound();
        Vector3 target=relPlayerPos-Vector3(0,.72f,0);
        float range=(target-p).magnitude();
        if(direct || (range<2.2f && clearBox(world,(p+target)*.5f,.03f,.03f,.03f)))
            hurtPlayer(direct?6:1+(int)((2.2f-range)*2),p);
        for(unsigned i=0;i<world->mZombies.size();++i){
            Zombie* z=world->mZombies[i];
            if(!z->netherType || z->toDestroy || z->killed)continue;
            float r=(p-z->position).magnitude();
            if(returned && z==this && r<3.6f)z->TakeDamageFromPointExplosion(100,0,.01f,p);
            else if(r<2)z->TakeDamageFromPointExplosion(2*(2-r),.2f,.01f,p);
        }
        // Limit a small blast to soft terrain. Never dig a fortress, portal or container.
        for(int a=-1;a<=1;a++)for(int b=-1;b<=1;b++)for(int c=-1;c<=1;c++){
            if(abs(a)+abs(b)+abs(c)>1)continue;
            int x=(int)floorf(p.x)+a,y=(int)p.y+b,z=(int)floorf(p.z)+c;
            if(y<1 || y>=world->WORLD_HEIGHT-1 || !world->ColumnLoadedAt(x,z))continue;
            block_t& tile=world->GetBlock(x,y,z);
            if(tile!=Netherrack::getID() && tile!=Soulsand::getID())continue;
            tile=0;
            Vector3 cell(x,y,z);int id=world->getChunkId(cell);
            world->RebuildFullMeshChunk(id);world->rebuildNearestChunks(id,cell);
            world->WakeBuriedAround(x,y,z);
        }
    }
    float ageSec=0,anger=0,action=0,away=0,stride=0;
    struct Shot { Vector3 pos,vel; float life=0; } shots[3];
    int burst=0,openMouth=-1;
    bool contact=false;
    float melee=0;
    float heading=0,steerTime=0,sightTime=0;
    bool visibleTarget=false;
    // Recheck sight at a fixed cadence. Creative and distant players never attract a mob.
    bool seesPlayer(CraftWorld* w,Vector3 ray,float dt){
        if((sightTime-=dt)>0)return visibleTarget;
        sightTime=.20f;
        int steps=1+(int)(ray.magnitude()*2);
        Vector3 step=ray*(1.f/steps),p=position;
        for(int i=1;i<steps;i++){
            p+=step;
            if(!w->ColumnLoadedAt((int)p.x,(int)p.z) || w->BlockSolid((int)p.x,(int)p.y,(int)p.z))
                return visibleTarget=false;
        }
        return visibleTarget=true;
    }
    void wanderHeading(float dt){
        if((steerTime-=dt)<=0){
            heading=mainAngle+(rand()%2?1.f:-1.f)*(.55f+(rand()%190)*.01f);
            steerTime=1.6f+(rand()%280)*.01f;
        }
        TurnBody(heading,dt);
    }
    int ember=-1;
    float stretch=0;
    bool big()const{return netherType==SkyWraith;}
    bool ranged()const{return big() || netherType==FireSpirit;}
    void hurtPlayer(int damage,Vector3 from){
        if(world->gameModeWorld==1 || world->mainOptions.difficult==0 ||
           world->HP<=0 || world->kickedStart || world->kickedTimer>0)return;
        world->kickedStart=true;
        world->kickedAngle=atan2f(from.x-relPlayerPos.x,from.z-relPlayerPos.z);
        world->kickedBy=big()?4:cube(netherType)?5:netherType==PigGuard?6:damage==5?3:7;
        world->kickedDamage=damage;
    }
    void updateShot(float dt,Shot& projectile){
        float& shotTime=projectile.life;
        Vector3& shot=projectile.pos;
        Vector3& travel=projectile.vel;
        if(shotTime<=0)return;
        shotTime-=dt;
        int steps=1+(int)(dt*48);
        for(int k=0;k<steps;k++){
            shot+=travel*(dt/steps);
            if(!world->ColumnLoadedAt((int)shot.x,(int)shot.z) || shot.y<1 || shot.y>=world->WORLD_HEIGHT-1){shotTime=0;break;}
            if(!clearBox(world,shot,.08f,.08f,.08f)){shotTime=0;if(big())explode(shot,false);break;}
            if(returned){
                Vector3 r=shot-position;
                if(fabsf(r.x)<1.9f && fabsf(r.z)<1.9f && fabsf(r.y)<1.9f){shotTime=0;explode(shot,false);break;}
                continue;
            }
            Vector3 delta=shot-relPlayerPos;
            if(fabsf(delta.x)<.51f && fabsf(delta.z)<.51f && delta.y> -1.65f && delta.y<.25f){
                if(big())explode(shot,true);else hurtPlayer(5,position);
                shotTime=0;break;
            }
        }
    }
public:
    float intercept(Vector3 eye,Vector3 dir,float reach){
        if(!big() || returned || !world || killed || toDestroy || shots[0].life<=0)return -1;
        Vector3 v=shots[0].pos-eye;
        float distance=v.x*dir.x+v.y*dir.y+v.z*dir.z;
        if(distance<0 || distance>reach || (v-dir*distance).magnitudeSq()>.62f)return -1;
        for(float t=.1f;t<distance;t+=.18f)if(!clearBox(world,eye+dir*t,.02f,.02f,.02f))return -1;
        return distance;
    }
    void redirect(Vector3 dir){returned=true;shots[0].life=4;shots[0].vel=dir*12;}
    Encounter(int type,Vector3 p,int n):Zombie(p,n){
        netherType=type;fireproof=true;breaksDoors=false;profile.sunBurns=false;
        helmetId=chestplateId=leggingsId=bootsId=-1;
        const char* file="zombie_pigman.png";
        debugName="Zombie Pigman";
        HP=20;SPD=1.55f;profile.aggroRange=18;
        profile.stopChaseRange=1.15f;profile.attackRange=1.95f;
        if(type==FireSpirit){
            debugName="Blaze";file="blaze.png";
            SetCollideBox(Vector3(.34f,.85f,.34f),Vector3(.34f,.85f,.34f));
        }else if(type==SkyWraith){
            debugName="Ghast";file="ghast.png";HP=10;
            SetCollideBox(Vector3(1.9f,1.9f,1.9f),Vector3(1.9f,1.9f,1.9f));
        }else if(cube(type)){
            debugName="Magma Cube";file="magmacube.png";float scale=scaleFor(type);HP=4*scale*scale;
            Vector3 half=Vector3(.51f,.52f,.51f)*scale;
            SetCollideBox(half,half);
        }
        int id=TextureHelper::Instance()->NetherTexture(file);
        if(id>=0)mainTexture=id;
        if(big())openMouth=TextureHelper::Instance()->NetherTexture("ghast_shooting.png");
        if(ranged())ember=TextureHelper::Instance()->NetherTexture("ember.png");
        UpdateBBox();
    }
    void TakeDamage(float damage,float power,float dt) override{
        if(netherType==PigGuard && world){
            for(unsigned i=0;i<world->mZombies.size();i++){
                Zombie* z=world->mZombies[i];
                if(z->netherType==PigGuard && (z->position-position).magnitudeSq()<256)
                    static_cast<Encounter*>(z)->anger=24.0f;
            }
        }
        ApplyKickDamage(afterArmor(damage),power,dt,1,NULL);
    }
    float afterArmor(float damage)const{
        int armor=netherType==PigGuard?2:cube(netherType)?(int)(6*scaleFor(netherType)):0;
        return damage*(1-armor*.04f);
    }
    void TakeDamageFromPointExplosion(float damage,float power,float dt,Vector3 point) override{
        explosionPos=point;
        ApplyKickDamage(afterArmor(damage),power,dt,2,NULL);
    }
    void Update(CraftWorld* w,Vector3 player,float dt) override{
        if(toDestroy)return;
        if(w->dimension!=1 || w->mainOptions.difficult==0){toDestroy=true;return;}
        if(!BeginMobUpdate(w,player,dt) || (player-position).magnitudeSq()>36*36){
            away+=dt;if(away>4)toDestroy=true;return;
        }
        away=0;flash-=dt;ageSec+=dt;action-=dt;anger-=dt;
        UpdateDeathPose(dt);
        if(killed || CheckJustKilled()){for(auto& q:shots)q.life=0;return;}
        UpdateBBox();
        UpdateMobTimers(dt,BoundingBox(player-Vector3(.36f,1.6f,.36f),player+Vector3(.36f,.2f,.36f)));
        Vector3 delta=player-position;
        float dist=delta.magnitude();
        const bool survival=w->gameModeWorld!=1 && w->HP>0;
        const bool attack=survival && (netherType==PigGuard ? anger>0 :
            dist<(ranged()?22.f:16.f) && seesPlayer(w,delta-Vector3(0,.65f,0),dt));
        if(!survival)sightTime=0;
        if(ranged()){
            delta.y-=.65f;
            float inv=1.0f/(dist+.01f);
            if(attack)TurnBody(atan2f(delta.x,delta.z),dt);
            else wanderHeading(dt);
            float move=dist>(big()?14:8)?1.45f:0.0f;
            Vector3 next=position;
            float cruise=big()?1.15f:.72f;
            next.x+=dt*(attack?delta.x*inv*move+.42f*cosf(ageSec):cruise*sinf(mainAngle));
            next.z+=dt*(attack?delta.z*inv*move+.42f*sinf(ageSec):cruise*cosf(mainAngle));
            float desired=attack?delta.y+(big()?4.0f:1.8f):0;
            next.y+=dt*(.39f*sinf(ageSec*1.9f)+fmaxf(-1.0f,fminf(1.0f,desired)));
            float r=big()?1.93f:.36f,h=big()?1.93f:.86f;
            if(clearBox(w,next,r,h,h))position=next;
            else if(!attack){
                // Keep the chosen turn long enough to get clear of a wall.
                if(steerTime>1.f){heading=mainAngle+2.35f;steerTime=1.f;}
                next.y=position.y;
                if(clearBox(w,next,r,h,h))position=next;
            }
            melee-=dt;
            if(!attack || dist>=22 || delta.magnitudeSq()<=.04f){
                burst=0;
            }else if(!big() && dist<2){
                burst=0;
                if(melee<=0 && clearBox(w,position+delta*.5f,.06f,.06f,.06f)){
                    hurtPlayer(6,position);melee=1;
                }
            }else if(action<=0){
                if(!burst){
                    burst=big()?1:3;
                    if(!big() && dist<9)SoundManager::Instance()->PlayFissSound();
                    action=big()?1.f:3.f;
                }else{
                    Shot& q=shots[--burst];
                    if(big())SoundManager::Instance()->PlayBowSoundAt(dist);
                    returned=false;q.pos=position;
                    q.vel=delta*((big()?6.0f:9.0f)/delta.magnitude());
                    q.life=3.8f;
                    action=burst?.30f:(big()?3.8f:5.f);
                }
            }
            for(auto& q:shots)updateShot(dt,q);
            kicked=false;velocity=Vector3(0,0,0);
        }else{
            bool hit=false;
            Vector3 before=position;
            bool grounded=walkingOnGround;
            if(cube(netherType)){
                if(attack)TurnBody(atan2f(delta.x,delta.z),dt);
                else if(walkingOnGround)wanderHeading(dt);
                if(walkingOnGround && action<=0){
                    contact=false;jumping=true;action=attack?1.14f*sqrtf(scaleFor(netherType)):1.95f;
                }
                if(!walkingOnGround && !kicked){
                    float a=mainAngle;
                    float stop=.48f+colliderD.x;
                    if(!attack || delta.x*delta.x+delta.z*delta.z>stop*stop)
                        TryToMoveWithoutJump(Vector3(sinf(a),0,cosf(a)),dt*1.7f);
                    hit=!contact && dist<1.12f+.5f*scaleFor(netherType);
                }
            }else if(attack && fabsf(delta.y)<1.95f && delta.x*delta.x+delta.z*delta.z<1.32f){
                moving=false;hit=true;
                TurnBody(atan2f(delta.x,delta.z),dt);
            }else if(attack)UpdateHostileAI(dt,&hit);
            else{angred=false;haunting=true;UpdateWander(dt);}
            if(hit && attack && (cube(netherType) || action<=0)){
                if(clearBox(w,position+delta*.5f,.05f,.05f,.05f))
                    hurtPlayer(netherType==PigGuard?6:2+(int)(2*scaleFor(netherType)),position);
                if(netherType==PigGuard)action=1.0f;else contact=true;
            }
            UpdateKnockbackMove(dt);
            if(cube(netherType) || fabsf(delta.y)<1.95f){
                float x=position.x-player.x,z=position.z-player.z;
                float len=sqrtf(x*x+z*z);
                float gap=netherType==PigGuard?.98f:.47f+.51f*scaleFor(netherType);
                if(len<gap){
                    if(len<.001f){x=.001f;z=0;len=.001f;}
                    float step=fminf(dt*3.5f,gap-len);
                    Vector3 out=position+Vector3(x*step/len,0,z*step/len);
                    if(clearBox(w,out,netherType==PigGuard?.31f:colliderD.x,colliderD.y-.10f,colliderU.y))position=out;
                    else position=before;
                }
            }
            UpdateMobPhysics(dt);
            if(cube(netherType)){
                fallDistance=0;
                if(grounded && !walkingOnGround && velocity.y>0 && !kicked)
                    velocity.y*=sqrtf(scaleFor(netherType));
                if(!grounded && walkingOnGround)stretch=-.26f;
                float target=walkingOnGround?0:fmaxf(.12f,1.f-fabsf(velocity.y)*.14f);
                stretch+=(target-stretch)*fminf(dt*9,1.f);
            }
            if(moving)stride+=dt*6.3f;
        }
        UpdateBBox();
    }
    void Render(Frustum& f,float dt) override;
};
}

Zombie* CraftWorld::SpawnNetherMob(int type,Vector3 location){
    Encounter* e=new Encounter(type,location,++zombieNum);
    e->world=this;mZombies.push_back(e);
    return e;
}

bool Zombie::Deflect(CraftWorld* w,Vector3 eye,Vector3 aim,float reach){
    Encounter* best=NULL;
    for(auto z:w->mZombies)if(z->netherType==SkyWraith){
        Encounter* e=static_cast<Encounter*>(z);
        float t=e->intercept(eye,aim,reach);
        if(t>=0){best=e;reach=t;}
    }
    if(best){best->redirect(aim);SoundManager::Instance()->PlayArrowHitSound(0);}
    return best!=NULL;
}

void Zombie::DropNetherLoot(){
    if(world->dimension!=1 || world->mainOptions.difficult==0)return;
    auto drop=[&](int id,int n){if(n>0)world->DropThis(id,n,true,position+Vector3(0,.3f,0));};
    if(netherType==PigGuard){
        drop(RottenFlesh::getID(),rand()%2);drop(GoldNugget::getID(),rand()%2);
        if(rand()%40==0)drop(GoldenBar::getID(),1);
    }else if(netherType==FireSpirit)drop(BlazeRod::getID(),rand()%2);
    else if(netherType==SkyWraith){drop(Gunpowder::getID(),rand()%3);drop(GhastTear::getID(),rand()%2);}
    else if(netherType!=TinyCube){
        if(rand()%4==0)drop(MagmaCream::getID(),1);
        if((position-world->playerPos).magnitudeSq()<36)SoundManager::Instance()->PlayPlopSound();
        int child=netherType==LargeCube?LavaCube:TinyCube;
        float scale=scaleFor(child);
        int count=-1;
        for(auto z:world->mZombies)if(z->netherType && !z->toDestroy)count++;
        int limit=world->bigMemory?6:4;
        int n=2+rand()%3;
        for(int i=0;i<4 && n>0 && count<limit && CraftWorld::HeapFreeKB()>1350;i++){
            Vector3 p=position+Vector3(i&1?.54f:-.54f,-.43f,(i==1 || i==2)?.54f:-.54f)*scale;
            if(!clearBox(world,p,.5f*scale,.47f*scale,.52f*scale))continue;
            world->SpawnNetherMob(child,p);++count;--n;
        }
    }
}

void CraftWorld::UpdateNetherSpawns(float dt){
    if((gameModeWorld!=1 && HP<=0) || mainOptions.difficult==0 || (netherSpawnWait-=dt)>0)return;
    netherSpawnWait=2.8f;
    int count=0,sky=0,blaze=0;
    for(unsigned k=0;k<mZombies.size();k++){
        Zombie* z=mZombies[k];
        if(z->netherType && !z->toDestroy){
            ++count;sky+=z->netherType==Zombie::SkyWraith;blaze+=z->netherType==Zombie::FireSpirit;
        }
    }
    if(count>=(bigMemory?6:4) || !CanSpawnHostile() || HeapFreeKB()<1350)return;
    // No persistent extra entity. Breaking the cage disables this spawn source.
    if(blaze<2){
        NetherFeatures::Layout plan(worldSeed,(int)playerPos.x,(int)playerPos.z);
        for(int k=0;k<49;k++){
            int x,z,y=plan.floor+3;
            if(!plan.cage(k,x,z) || FindMonsterSpawnerID(Vector3(x,y,z))>=0)continue;
            Vector3 center(x+.5f,y+.5f,z+.5f);
            if((center-playerPos).magnitudeSq()>144 || !ColumnLoadedAt(x,z) || GetBlock(x,y,z)!=Spawner::getID())continue;
            for(int side=0;side<4;side++){
                Vector3 p=center+Vector3(side<2?(side?-2:2):0,.8f,side<2?0:(side==2?2:-2));
                if((p-playerPos).magnitudeSq()<6 || !clearBox(this,p,.36f,.9f,.9f))continue;
                bool occupied=false;
                for(auto z:mZombies)if((z->position-p).magnitudeSq()<3)occupied=true;
                if(!occupied){
                    SpawnNetherMob(Zombie::FireSpirit,p);
                    SpawnerBurst(center,p);
                    return;
                }
            }
        }
    }
    bool air=!sky && rand()%4==0;
    for(int attempt=0;attempt<10;attempt++){
        int x=(int)playerPos.x+rand()%43-21,z=(int)playerPos.z+rand()%43-21;
        float dx=x+.5f-playerPos.x,dz=z+.5f-playerPos.z;
        // Keep natural arrivals farther out but inside the 22-block attack range.
        if(dx*dx+dz*dz<256 || dx*dx+dz*dz>484 || !ColumnLoadedAt(x,z))continue;
        if(air && attempt<4){
            Vector3 p(x+.5f,playerPos.y+4,z+.5f);
            if(clearBox(this,p,1.96f,2.4f,2.0f)){SpawnNetherMob(Zombie::SkyWraith,p);return;}
            continue;
        }
        int py=(int)playerPos.y;
        for(int offset=0;offset<=14;offset++){
            int y=py-2+(offset%2?-(offset+1)/2:offset/2);
            if(y<2 || y+4>=WORLD_HEIGHT)continue;
            block_t id=GetBlock(x,y,z);
            bool fort=id==NetherBrickBlock::getID();
            if(!fort && id!=Netherrack::getID() && id!=Soulsand::getID() && id!=MagmaBlock::getID())continue;
            if(GetBlock(x,y+1,z) || GetBlock(x,y+2,z))continue;
            int type=fort && blaze<2 && rand()%3!=0?Zombie::FireSpirit:
                     id==MagmaBlock::getID() || rand()%3==0?Zombie::LavaCube:Zombie::PigGuard;
            if(type==Zombie::LavaCube){
                int size=rand()%5;
                if(size==0 && clearBox(this,Vector3(x+.5f,y+2.06f,z+.5f),1.03f,1.04f,1.06f))type=Zombie::LargeCube;
                else if(size==1)type=Zombie::TinyCube;
            }
            float h=cube(type)?1.01f+.52f*scaleFor(type):type==Zombie::FireSpirit?2.4f:2.15f;
            Vector3 p(x+.5f,y+h,z+.5f);
            if(type==Zombie::FireSpirit && !clearBox(this,p,.36f,.88f,.88f))continue;
            if(type==Zombie::LavaCube && !clearBox(this,p,.52f,.51f,.55f))continue;
            bool crowded=false;
            for(unsigned k=0;k<mZombies.size();k++)
                if((mZombies[k]->position-p).magnitudeSq()<9)crowded=true;
            if(!crowded){SpawnNetherMob(type,p);return;}
        }
    }
}

namespace {
// Expand the few moving cuboids into one GE submission per creature.
struct Body {
    struct Vertex { float u,v,x,y,z; };
    Vertex* v;
    int count,cap; float texH;
    Body(int boxes,float height):count(0),cap(boxes*36),texH(height){
        v=(Vertex*)sceGuGetMemory(sizeof(Vertex)*cap);
    }
    void box(float cx,float cy,float cz,float w,float h,float d,
             int u,int t,int tw,int th,int td,float swing=0){
        if(count+36>cap)return;
        float s=sinf(swing),c=cosf(swing);
        Vector3 p[8];
        for(int i=0;i<8;i++){
            float x=(i&1?.5f:-.5f)*w,y=(i&2?.5f:-.5f)*h,z=(i&4?.5f:-.5f)*d;
            p[i]=Vector3(cx+x,cy+y*c-z*s,cz+y*s+z*c);
        }
        auto face=[&](int a,int b,int e,int f,int x,int y,int width,int height){
            const int ids[6]={a,b,e,e,b,f};
            for(int k=0;k<6;k++){
                Vector3 pt=p[ids[k]];
                v[count++]={(x+((k==1||k>=4)?width:0))/64.f,(y+((k==2||k==3||k==5)?height:0))/texH,pt.x,pt.y,pt.z};
            }
        };
        face(7,6,5,4,u+td,t+td,tw,th);
        face(2,3,0,1,u+2*td+tw,t+td,tw,th);
        face(3,7,1,5,u,t+td,td,th);
        face(6,2,4,0,u+td+tw,t+td,td,th);
        face(3,2,7,6,u+td,t,tw,td);
        face(5,4,1,0,u+td+tw,t,tw,td);
    }
    void draw(){sceGumDrawArray(GU_TRIANGLES,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D,count,0,v);}
};
void drawBlazeBody(float phase){
    Body m(13,32);
    m.box(0,.48f,0,.5f,.5f,.5f,0,0,8,8,8);
    for(int i=0;i<12;i++){
        int row=i/4;
        float a=i*tau*.25f+phase*(row==1?-1.85f:1.42f)+row*.52f;
        float r=.49f-.09f*row;
        m.box(r*cosf(a),.30f-.38f*row+.09f*cosf(i+phase*2),r*sinf(a),.125f,.5f,.125f,0,16,2,8,2);
    }
    m.draw();
}
void drawPigGuard(CraftWorld* world,int mainTexture,float light,float walk,bool anger){
    Body m(7,TextureManager::Instance()->getHeight(mainTexture)*2==TextureManager::Instance()->getWidth(mainTexture)?32:64);
    // The biped faces +Z with its right arm at -X. Reverse local X
    // on the centered boxes to put the exposed skull and ribs on its right.
    m.box(0,.625f,0,-.5f,.5f,.5f,0,0,8,8,8);
    m.box(0,0,0,-.5f,.75f,.25f,16,16,8,12,4);
    const float swordPitch=anger>0?-1.45f:-.28f-walk*.65f;
    const float armY=anger>0?.04f:.29f-.25f*cosf(swordPitch);
    const float armZ=anger>0?.31f:-.25f*sinf(swordPitch);
    for(int j=-1;j<=1;j+=2){
        m.box(.126f*j,-.735f,.15f*j*walk,.25f,.75f,.25f,0,16,4,12,4,-j*walk);
        if(j<0)m.box(-.38f,armY,armZ,.25f,.75f,.25f,40,16,4,12,4,swordPitch);
        else m.box(.38f,.04f,anger>0?.31f:-.16f*walk,.25f,.75f,.25f,40,16,4,12,4,anger>0?-1.45f:walk);
    }
    // The classic biped face uses the transparent outer skin layer
    // over the skull, inflated by half a pixel on each side.
    m.box(0,.625f,0,-.5625f,.5625f,.5625f,32,0,8,8,8);
    sceGuEnable(GU_ALPHA_TEST);
    m.draw();
    // The right arm is at -X. Match the player arm pivot four pixels
    // above the cuboid centre and map its forward axis (-X) to +Z.
    sceGumPushMatrix();
    ScePspFVector3 arm={-.38f,armY,armZ};
    sceGumTranslate(&arm);
    sceGumRotateX(swordPitch);
    ScePspFVector3 pivot={0,.25f,0};
    sceGumTranslate(&pivot);
    sceGumRotateY(-tau*.25f);
    sceGumRotateZ(tau*.5f);
    sceGuEnable(GU_ALPHA_TEST);
    Aurora::Graphics::InventoryPlayer::drawInFist(world,GoldenSword::getID(),light,-1,0,false);
    sceGumPopMatrix();
}
void drawLavaCube(float stretch){
    Body m(9,32);
    float expansion=.108f*stretch;
    for(int k=0;k<8;k++)
        m.box(0,(3.5f-k)*(.128f+expansion),0,1.02f-.09f*stretch,.13f,1.02f-.09f*stretch,(k==2||k==3)?24:0,k==2?10:k==3?19:k,8,1,8);
    m.box(0,0,0,.62f,.62f,.62f,0,16,4,4,4);
    m.draw();
}
void drawWraith(float ageSec){
    Body m(10,32);
    m.box(0,.22f,0,3.45f,3.45f,3.45f,0,0,16,16,16);
    for(int i=0;i<9;i++){
        float len=.85f+.23f*((i*7)%4);
        m.box((i%3-1)*1.02f,-1.43f-len*.44f,(i/3-1)*1.02f,.35f,len,.35f,0,0,2,8,2,.29f*sinf(ageSec*1.8f+i));
    }
    m.draw();
}
}

namespace {
Vector3 cagePoint(Vector3 center){
    return center+Vector3((rand()%91-45)*.01f,(rand()%91-45)*.01f,(rand()%91-45)*.01f);
}
}

// Leave room in the shared 64-particle pool for attacks and breaking blocks.
// Only the two successful spawner paths call this, never ambient arrivals.
void CraftWorld::SpawnerBurst(Vector3 center,Vector3 spawn){
    using Aurora::Graphics::Particle;
    for(int i=0;i<7 && Particle::ActiveCount()<54;i++){
        Particle::Spawn(this,"flame",cagePoint(center));
        Particle::Spawn(this,"black smoke",cagePoint(spawn));
    }
}

typedef MonsterSpawnerEntity Cage;

bool CraftWorld::SetCageMob(Vector3 cell,int held,bool placed){
    int index=FindMonsterSpawnerID(cell);
    Cage* sp=index<0?NULL:mMonsterSpawners[index];
    int kind=dimension?Cage::BlazeMob:Cage::PigMob;
    if(!placed){
        if(held<=0){
            kind=sp?sp->KindId()+1:kind+1;
            if(kind>(dimension?Cage::GhastMob:Cage::GolemMob))
                kind=dimension?Cage::BlazeMob:Cage::ZombieMob;
        }else{
            if(dimension)return false;
            const int eggs[]={ZombieSpawnEgg::getID(),CreeperSpawnEgg::getID(),
                SpiderSpawnEgg::getID(),SkeletonSpawnEgg::getID(),PigSpawnEgg::getID(),
                CowSpawnEgg::getID(),SheepSpawnEgg::getID(),ChickenSpawnEgg::getID(),VillagerSpawnEgg::getID()};
            kind=0;
            for(int k=0;k<9;k++)if(held==eggs[k])kind=k+1;
            if(!kind)return false;
        }
    }
    if(!sp){
        sp=new Cage((int)cell.x,(int)cell.y,(int)cell.z," ");
        mMonsterSpawners.push_back(sp);
    }
    sp->SetKind(kind);
    return true;
}

template<typename T>
static int cageCount(Cage* sp,const std::vector<T*>& group){
    int n=0;
    for(auto mob:group)if(mob->bBox.intersect(sp->actArea))++n;
    return n;
}

void CraftWorld::TickCages(float dt){
    if(dt<=0 || (gameModeWorld!=1 && HP<=0))return;
    for(auto sp:mMonsterSpawners){
        const int kind=sp->KindId();
        if(!kind || (kind>=Cage::BlazeMob)!=(dimension==1))continue;
        Vector3 center=sp->GetPosition()+Vector3(.5f,.5f,.5f);
        int x=sp->GetX(),y=sp->GetY(),z=sp->GetZ();
        if((playerPos-center).magnitudeSq()>256 || !ColumnLoadedAt(x,z) ||
           GetBlock(x,y,z)!=Spawner::getID())continue;
        sp->Update(dt);
        if(!sp->ItIsTimeToSpawn())continue;
        sp->forceSpawn=false;
        bool hostile=dimension || kind<=Cage::SkeletonMob;
        if(hostile && (mainOptions.difficult==0 || (!dimension && BlockFinalLight(x,y+1,z)>=.6f)))continue;
        if(!hostile && (mCows.size()+mPigs.size()+mChickens.size()+mSheeps.size()+
            mVillagers.size()+mIronGolems.size()>=(bigMemory?24:12)))continue;
        int nearby=0;
        if(hostile){
            nearby=cageCount(sp,mZombies)+cageCount(sp,mCreepers)+
                   cageCount(sp,mSkeletons)+cageCount(sp,mSpiders);
        }
        else{
            nearby=cageCount(sp,mCows)+cageCount(sp,mPigs)+cageCount(sp,mChickens)+
                   cageCount(sp,mSheeps)+cageCount(sp,mVillagers)+cageCount(sp,mIronGolems);
        }
        int remaining=hostile?sp->MobCountToSpawn():1;
        bool ghast=kind==Cage::GhastMob,golem=kind==Cage::GolemMob;
        float radius=ghast?1.98f:golem||kind==Cage::SpiderMob?.72f:kind==Cage::CubeMob?.52f:.47f;
        Vector3 last=center;
        for(int tries=0;tries<12 && remaining && nearby<4;tries++){
            if(HeapFreeKB()<1350 || (hostile && !CanSpawnHostile()) ||
               (dimension && mZombies.size()>=(bigMemory?6u:4u)))break;
            int dx=rand()%7-3,dz=rand()%7-3;
            Vector3 p=center+Vector3(dx,ghast?2.5f:.55f,dz);
            if((p-playerPos).magnitudeSq()<(ghast?16:5) || (p-last).magnitudeSq()<2.5f ||
               !clearBox(this,p,radius,ghast?2.4f:1.f,ghast?2.f:golem?2.f:1.f))continue;
            if(!dimension && !BlockSolid(x+dx,y-1,z+dz))continue;
            if(dimension){
                const int forms[]={Zombie::FireSpirit,Zombie::PigGuard,Zombie::LavaCube,Zombie::SkyWraith};
                if(!SpawnNetherMob(forms[kind-Cage::BlazeMob],p))continue;
            }else if(golem){
                auto before=mIronGolems.size();
                SpawnIronGolem(p.x,p.y,p.z,false);
                if(mIronGolems.size()==before)continue;
            }else if(!SpawnMobByName(sp->MobToSpawn().c_str(),p.x,p.y,p.z))continue;
            last=p;
            SpawnerBurst(center,p);
            --remaining;++nearby;
        }
    }
}

namespace {
// Use the live mob meshes and their idle joint pivots. No AI or extra entities.
void cagePart(const void* mesh,int n,float x,float y,float z,float rz=0,float rx=0,float ry=0){
    if(!mesh)return;
    sceGumPushMatrix();
    ScePspFVector3 offset={x/16,y/16,z/16};
    sceGumTranslate(&offset);
    if(rx)sceGumRotateX(rx);
    if(ry)sceGumRotateY(ry);
    if(rz)sceGumRotateZ(rz);
    sceGumDrawArray(GU_TRIANGLES,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D,n,NULL,mesh);
    sceGumPopMatrix();
}

void drawCageModel(CraftWorld* w,int kind,int texture,float spin){
    if(kind==Cage::BlazeMob){drawBlazeBody(spin);return;}
    if(kind==Cage::PigmanMob){drawPigGuard(w,texture,1.f,0,false);return;}
    if(kind==Cage::GhastMob){drawWraith(spin);return;}
    if(kind==Cage::CubeMob){drawLavaCube(0);return;}
    const float pi=tau*.5f;
    switch(kind){
    case Cage::GolemMob:
        cagePart(w->golemBodyVertices,72,0,-3,0);
        cagePart(w->golemHeadVertices,72,0,11,0);
        cagePart(w->golemArmRVertices,36,0,9,-11);
        cagePart(w->golemArmLVertices,36,0,9,11);
        cagePart(w->golemLegRVertices,36,0,-5,-4.5f);
        cagePart(w->golemLegLVertices,36,0,-5,4.5f);
        break;
    case Cage::VillagerMob:
        cagePart(w->villagerBodyVertices,72,0,7,0);
        cagePart(w->villagerHeadVertices,72,0,7,0);
        cagePart(w->villagerArmsVertices,108,1,4,0,.75f);
        for(int side:{-1,1})cagePart(w->villagerLegVertices,36,0,-5,side*2);
        break;
    case Cage::SpiderMob:
        cagePart(w->spiderBodyVertices,36,-9,1,0);
        cagePart(w->spiderNeckVertices,36,0,1,0);
        cagePart(w->spiderHeadVertices,36,3,1,0);
        for(int side:{-1,1})for(int k=0;k<4;k++){
            const float spread[]={2,1,-1,-2};
            float roll=(k==0||k==3?1.f:.74f)*pi/4;
            cagePart(side>0?w->spiderLegVertices:w->spiderLegLeftVertices,
                36,k-2,1,-4*side,0,-side*roll,side*spread[k]*pi/8);
        }
        break;
    case Cage::ChickenMob:
        cagePart(w->chickenBodyVertices,36,0,0,0);
        cagePart(w->chickenHeadVertices,108,4,1,0);
        for(int side:{-1,1}){
            cagePart(w->chickenLegVertices,36,.5f,-3,1.5f*side);
            cagePart(w->chickenWingVertices,36,0,3,3.5f*side);
        }
        break;
    case Cage::CowMob:
        cagePart(w->cowBodyVertices,36,-3,3,0);
        cagePart(w->cowHeadVertices,36,9,6,0);
        for(int side:{-1,1}){
            cagePart(w->cowHornsVertices,36,9.5f,10,4.55f*side);
            for(int end:{-1,1})cagePart(w->cowLegVertices,36,6*end-3,-4,4*side,pi);
        }
        break;
    case Cage::PigMob:
        cagePart(w->pigBodyVertices,36,-3,1,0);
        cagePart(w->pigHeadVertices,36,7,3,0);
        cagePart(w->pigSnoutVertices,36,11,3,0);
        for(int side:{-1,1})for(int end:{-1,1})cagePart(w->pigLegVertices,36,5*end-3,-3,3*side,pi);
        break;
    case Cage::SheepMob:{
        cagePart(w->sheepHeadVertices,36,8,6,0);
        for(int side:{-1,1})for(int end:{-1,1})cagePart(w->cowLegVertices,36,end*6-3,-3,3*side,pi,0,pi);
        int fur=TextureHelper::Instance()->GetTexture(TextureHelper::sheepFurTexture);
        if(fur>=0)TextureManager::Instance()->SetTextureModeulate(fur);
        cagePart(w->sheepBodyVertices,36,-2,2,0);
        cagePart(w->sheepHeadFurVertices,36,7,6,0);
        break;}
    default:
        cagePart(w->bodyVertices,36,0,0,0);
        cagePart(w->headVertices,36,0,10,0);
        for(int side:{-1,1}){
            if(kind==Cage::CreeperMob){
                for(int end:{-1,1})cagePart(w->creeperLegVertices,36,4*end,-6,2*side,pi,0,pi);
            }else{
                bool sk=kind==Cage::SkeletonMob;
                cagePart(sk?w->skeletonHandVertices:w->handVertices,36,0,4,6*side,-pi/2);
                cagePart(sk?w->skeletonLegVertices:w->legVertices,36,0,-8,2*side,pi);
            }
        }
    }
}
}


// Cosmetic meshes only. No AI, sounds, drops or population slots for a cage display.
void CraftWorld::DrawSpawnerMobs(Frustum& view,float dt){
    using Aurora::Graphics::Particle;
    auto draw=[&](int x,int y,int z,MonsterSpawnerEntity* dungeon){
        Vector3 p(x+.5f,y+.5f,z+.5f);
        float distSq=(playerPos-p).magnitudeSq();
        if(distSq>16*16 || !ColumnLoadedAt(x,z) || GetBlock(x,y,z)!=Spawner::getID())return;
        bool blaze=dungeon==NULL;
        int kind=blaze?Cage::BlazeMob:dungeon->KindId();
        if(!kind)return;
        bool active=!blaze || distSq<=144;
        float& spin=blaze?cagePhase:dungeon->displayRotation;
        float& wait=blaze?cageEffectWait:dungeon->effectWait;
        if(active && dt>0){
            float left=blaze?netherSpawnWait:dungeon->SecondsRemaining();
            // A smooth four-second ramp with a shorter ramp for fortress cycles.
            float ramp=1.f-fminf(1.f,fmaxf(left,0.f)/(blaze?2.4f:4.f));
            spin+=dt*(1.25f+7.5f*ramp*ramp);
            if(spin>tau*10)spin-=tau*10;
            wait-=dt;
        }
        Vector3 r(.5f,.5f,.5f);
        BoundingBox bounds(p-r,p+r);
        if(view.BoxInFrustum(bounds)==Frustum::Outside)return;
        // Leave space in the PSP command list for live mobs, particles and HUD.
        if(sceGuCheckList()>64*1024)return;
        if(active && dt>0 && wait<=0){
            wait=.135f;
            if(Particle::ActiveCount()<44){
                Vector3 pt=cagePoint(p);
                if(Particle* smoke=Particle::Spawn(this,"black smoke",pt))smoke->SetScale(.085f);
                if(Particle* flame=Particle::Spawn(this,"flame",pt))flame->SetScale(.09f);
            }
        }
        TextureHelper* tex=TextureHelper::Instance();
        int texture;
        if(kind>=Cage::BlazeMob){
            const char* files[]={"blaze.png","zombie_pigman.png","magmacube.png","ghast.png"};
            int k=kind-Cage::BlazeMob;
            if(cageTextures[k]<0)cageTextures[k]=tex->NetherTexture(files[k]);
            texture=cageTextures[k];
        }else{
            static const TextureHelper::Textures skins[]={
                TextureHelper::zombieTexture,TextureHelper::creeperTexture,TextureHelper::spiderTexture,
                TextureHelper::skeletonTexture,TextureHelper::pigTexture,TextureHelper::cowTexture,
                TextureHelper::sheepTexture,TextureHelper::chickenTexture,TextureHelper::villagerFarmerTexture,
                TextureHelper::ironGolemTexture};
            texture=tex->GetTexture(skins[kind-1]);
        }
        if(texture<0)return;
        unsigned state=sceGuGetAllStatus();
        sceGuEnable(GU_TEXTURE_2D);sceGuEnable(GU_DEPTH_TEST);
        sceGuDisable(GU_CULL_FACE);sceGuDisable(GU_BLEND);sceGuEnable(GU_ALPHA_TEST);
        TextureManager::Instance()->SetTextureModeulate(texture);
        sceGuColor(0xffffffff);
        sceGumPushMatrix();
        ScePspFVector3 pos={p.x,p.y+(blaze?0:.04f)+.025f*sinf(spin*2),p.z};
        sceGumTranslate(&pos);
        // The Overworld meshes face +X and the Nether meshes face +Z.
        sceGumRotateY(spin+(kind<Cage::BlazeMob?tau*.25f:0));
        static const float sizes[]={0,.36f,.42f,.30f,.36f,.46f,.43f,.44f,.61f,.34f,.28f,.44f,.33f,.55f,.145f};
        float size=sizes[kind];
        ScePspFVector3 scale={size,size,size};sceGumScale(&scale);
        drawCageModel(this,kind,texture,spin);
        sceGumPopMatrix();
        sceGuSetAllStatus(state);
    };
    if(dimension==1){
        NetherFeatures::Layout plan(worldSeed,(int)playerPos.x,(int)playerPos.z);
        for(int k=0;k<49;k++){
            int x,z;
            if(plan.cage(k,x,z) && FindMonsterSpawnerID(Vector3(x,plan.floor+3,z))<0)
                draw(x,plan.floor+3,z,NULL);
        }
    }
    for(auto sp:mMonsterSpawners)
        if(sp->InNether()==(dimension==1))draw(sp->GetX(),sp->GetY(),sp->GetZ(),sp);
}
void Encounter::Render(Frustum& frustum,float dt){
    if(!world || world->dimension!=1 || toDestroy || away>0)return;
    bool visible=frustum.BoxInFrustum(bBox)!=Frustum::Outside;
    if(!visible && flash<=0 && shots[0].life<=0 && shots[1].life<=0 && shots[2].life<=0)return;
    unsigned state=sceGuGetAllStatus();
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    if(visible){
        TextureManager::Instance()->SetTextureModeulate(big() && burst && openMouth>=0?openMouth:mainTexture);
        float light=netherType==PigGuard?fmaxf(.65f,world->BlockFinalLight(position.x,position.y,position.z)):1.0f;
        sceGuColor(damaged||killed?GU_COLOR(1,.35f,.35f,1):GU_COLOR(light,light,light,1));
        sceGumPushMatrix();
        ScePspFVector3 pos={position.x,position.y,position.z};sceGumTranslate(&pos);
        sceGumRotateY(mainAngle);
        if(killed)sceGumRotateZ(deathAngle);
        if(netherType==PigGuard){
            drawPigGuard(world,mainTexture,light,moving?sinf(stride)*.64f:0,anger>0);
        }else if(netherType==FireSpirit){
            drawBlazeBody(ageSec);
        }else if(cube(netherType)){
            float size=scaleFor(netherType);
            ScePspFVector3 scale={size,size,size};sceGumScale(&scale);
            drawLavaCube(stretch);
        }else{
            drawWraith(ageSec);
        }
        sceGumPopMatrix();
        if(netherType==FireSpirit){
            bool old=burning;burning=true;RenderFire(.72f,1.42f);burning=old;
        }
    }
    if(flash>0){
        sceGuDisable(GU_TEXTURE_2D);sceGuEnable(GU_DEPTH_TEST);sceGuDisable(GU_CULL_FACE);
        sceGuColor(flash>.12f?0xff9deaff:0xff918c8a);
        Body sparks(7,32);
        for(int k=0;k<7;k++){
            float angle=k*tau/7,r=(.25f-flash)*6,size=.1f+flash;
            sparks.box(blast.x+cosf(angle)*r,blast.y+(k%3-1)*r,blast.z+sinf(angle)*r,size,size,size,0,0,1,1,1);
        }
        sparks.draw();
    }
    for(auto& q:shots)if(q.life>0){
        Vector3 shot=q.pos;
        sceGuEnable(GU_TEXTURE_2D);sceGuEnable(GU_BLEND);sceGuEnable(GU_DEPTH_TEST);
        sceGuDisable(GU_CULL_FACE);
        sceGuColor(0xffffffff);
        TextureManager::Instance()->SetTextureModeulate(ember>=0?ember:TextureHelper::Instance()->GetTexture(TextureHelper::flameTexture));
        float r=(big()?.54f:.25f)*(1+.07f*sinf(ageSec*20));
        Vector3 look=relPlayerPos-shot;
        sceGumPushMatrix();
        ScePspFVector3 loc={shot.x,shot.y,shot.z};sceGumTranslate(&loc);
        sceGumRotateY(atan2f(look.x,look.z));
        sceGumRotateX(-atan2f(look.y,sqrtf(look.x*look.x+look.z*look.z)));
        Body::Vertex* v=(Body::Vertex*)sceGuGetMemory(4*sizeof(Body::Vertex));
        v[0]={0,0,-r,r,0};v[1]={1,0,r,r,0};v[2]={0,1,-r,-r,0};v[3]={1,1,r,-r,0};
        sceGuDepthMask(GU_TRUE);
        sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D,4,0,v);
        sceGuDepthMask(GU_FALSE);
        sceGumPopMatrix();
    }
    sceGuColor(0xffffffff);sceGuSetAllStatus(state);
}


#include "NetherDrops.inl"
