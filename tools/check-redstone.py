"""Offline redstone checks. Run python3 tools/check-redstone.py [game source directory].
Requires g++ and Python 3. Extracts the actual wire, repeater, and lamp methods.
The small world uses substitute block IDs and stubs rendering, lighting, switches,
piston motion, torch scheduling and unrelated simulation. Only use trusted source.
"""
from pathlib import Path
import re,sys
import subprocess,tempfile
root = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parent.parent
c=(root/'Scripts/CraftWorld2.cpp').read_text(encoding='latin1')
h=(root/'Scripts/CraftWorld2.h').read_text(encoding='latin1')
def fn(s,n):
    m=re.search(r'(?m)^([ \t]*(?:static )?(?:int|bool|void) (?:CraftWorld::)?'+n+r'\([^\n]*\))\s*\{',s)
    assert m,n
    return s[m.start():s.index('\n'+m.group(1)[:len(m.group(1))-len(m.group(1).lstrip())]+'}',m.end())]+'\n}'
names='GetRedstoneDustPower IsRedstoneConductive GetPowerProvidedToCell GetBlockRedstonePower GetRedstonePowerTo IsRedstoneLampBlock EvaluateRedstoneLamp SetRedstoneLampLit IsRepeaterBlock RepeaterFacingFromState RepeaterDelayFromState RepeaterStateFrom GetRepeaterState SetRepeaterState RepeaterOutputAt RepeaterInputPowered RepeaterIsLocked ScheduleRepeater EvaluateRepeater NotifyRepeaterOutput UpdateRepeaters RedstoneTorchPowerAt UpdateRedstonePower'.split()
funcs=[fn(c,n) for n in names]
inline=[fn(h,n) for n in 'IsRedstoneTorchBlock IsRedstoneTorchLit TorchFaceFromBlock RedstoneTorchPowersTowards'.split()]
blocks='Redstoneoff RedstoneBlock RepeaterOff RepeaterOn RedstoneLampOff RedstoneLampOn TNTBlock Torch WallTorch1 WallTorch2 WallTorch3 WallTorch4 RedstoneTorch R1 R2 R3 RedstoneWallTorch4 UnlitRedstoneTorch U1 U2 U3 UnlitRedstoneWallTorch4'.split()
src="""#include <vector>
#include <cstdio>
#include <cassert>
using block_t=unsigned short;using block_settings_t=int;
#define MC_PERF_INC(x)
#define MC_PERF_ADD(x,y)
struct Vector3{Vector3(float,float,float){}};
"""
for i,b in enumerate(blocks,1):src+='struct %s{ static int getID(){return %d;} };\n'%(b,i)
src+='\n'.join(re.findall(r'(?m)^static const int kRepeaterDir[ZX].*',c))+'\n'
src+=fn(c,'IsLampBlock')+"""
struct CraftWorld;
static bool RedstoneClimbCut(CraftWorld*,int,int,int);
struct CraftWorld {
enum {worldLimit=32,WORLD_HEIGHT=8,OpRedstonePowerMask=15};
int cells[32][8][32]={},settings[32][8][32]={};
struct Type{bool solid=false;};
std::vector<Type> blockTypes=std::vector<Type>(64);
CraftWorld(){blockTypes[31].solid=blockTypes[5].solid=blockTypes[6].solid=true;}
int& GetBlock(int x,int y,int z){assert(x>=0&&x<32&&y>=0&&y<8&&z>=0&&z<32);return cells[x][y][z];}
int _GetBlock(int x,int y,int z){return GetBlock(x,y,z);}
int _GetBlockNoCheck(int x,int y,int z){return GetBlock(x,y,z);}
int& GetBlockSettings(int x,int y,int z){return settings[x][y][z];}
int GetBlockSettingsNoCheck(int x,int y,int z){return settings[x][y][z];}
bool BlockSolid(int x,int y,int z){return blockTypes[GetBlock(x,y,z)].solid;}
bool BlockTransparentOrSpecial(int x,int y,int z){return !BlockSolid(x,y,z);}
struct RepeaterTimer{int x,y,z;float timeLeft;int kind;};
std::vector<RepeaterTimer> mRepeaterTimers;
"""
for n in 'GetButtonPowerAt GetButtonState GetLightLevelNoCheck GetLightLevel'.split():src+='int '+n+'(...){return 0;}\n'
for n in 'LightSourceBlock IsSwitchBlock IsPistonBlock IsPistonBaseBlock ButtonPressedFromState'.split():src+='bool '+n+'(...){return false;}\n'
for n in 'TryIgniteTNT PrimeTNTBlock WakeBuriedAround SetLightLevel SetLightLevelNoCheck QueueRedstoneMesh ScheduleRedstoneTorch SchedulePiston EvaluatePiston EvaluateRedstoneTorch DecayTorchHeat QueueLightAreaIn rebuildNearestChunks RemoveLigtSourceAtPosition RebuildOpaqueMeshChunk'.split():src+='void '+n+'(...){}\n'
src+='int getChunkId(...){return -1;}\n'+'\n'.join(inline)+'\n'
src+='\n'.join(f.split('{',1)[0].replace('CraftWorld::','')+';' for f in funcs)
src+='\n};\n'+fn(c,'RedstoneClimbCut')+'\n'+'\n'.join(funcs)+'\n'
src+=r'''int main(){
int fail=0;
auto check=[&](const char* n,bool ok){printf("%s %s\n",ok?"PASS":"FAIL",n);fail+=!ok;};
const int wire=1,source=2,off=3,on=4,lamp=5,lit=6;
{
 CraftWorld w;auto& b=w.cells;
 b[8][2][8]=off;w.SetRepeaterState(8,2,8,1);
 b[7][2][8]=RedstoneTorch::getID();
 check("rear torch",w.RepeaterInputPowered(8,2,8)==15);
 b[7][2][8]=UnlitRedstoneTorch::getID();check("unlit torch",!w.RepeaterInputPowered(8,2,8));
 b[7][2][8]=on; w.SetRepeaterState(7,2,8,0);
 b[9][2][8]=on; w.SetRepeaterState(9,2,8,3);
 check("opposing front output cannot enter through misaligned rear",!w.RepeaterInputPowered(8,2,8));
 b[7][2][8]=source;b[9][2][8]=0;b[8][2][7]=on;w.SetRepeaterState(8,2,7,2);
 w.EvaluateRepeater(8,2,8);w.UpdateRepeaters(.11f); check("side lock",b[8][2][8]==off);
 b[8][2][7]=0;w.UpdateRedstonePower(8,2,7);w.UpdateRepeaters(.11f);check("unlock",b[8][2][8]==on);
}
for(int delay=1;delay<=4;delay++){
 CraftWorld w;auto& b=w.cells;
 b[8][2][8]=off;w.SetRepeaterState(8,2,8,w.RepeaterStateFrom(1,delay));
 b[7][2][8]=source;w.UpdateRedstonePower(7,2,8); b[7][2][8]=0;w.UpdateRedstonePower(7,2,8);
 w.UpdateRepeaters(delay*.1f-.005f);bool ok=b[8][2][8]==off;
 w.UpdateRepeaters(.006f);ok&=b[8][2][8]==on;
 w.UpdateRepeaters(delay*.1f+.001f);check("short pulse and programmed delay",ok&&b[8][2][8]==off);
}
for(int step: {0,1,-1}){
 CraftWorld w;auto& b=w.cells; int y=3+step;
 b[4][3][8]=source;
 for(int x=5;x<=14;x++){int h=x<9?3:y;b[x][h][8]=wire;b[x][h-1][8]=31;}
 b[15][y][8]=off;w.SetRepeaterState(15,y,8,1);b[13][y][9]=lamp;b[13][y][10]=lamp;
 w.UpdateRedstonePower(4,3,8);
 check("strength after 9 hops",w.GetRedstoneDustPower(14,y,8)==6);
 check("far lamp and no lamp cascade",b[13][y][9]==lit&&b[13][y][10]==lamp);
 w.UpdateRepeaters(.101f);check("far repeater on",b[15][y][8]==on);
 b[4][3][8]=0;w.UpdateRedstonePower(4,3,8);w.UpdateRepeaters(.101f);
 check("far lamp and repeater off",b[13][y][9]==lamp&&b[15][y][8]==off);
}
{
 CraftWorld w;auto& b=w.cells;
 int x[]={9,10,9,8},z[]={8,9,10,9};
 for(int i=0;i<4;i++){b[x[i]][2][z[i]]=i?off:on;w.SetRepeaterState(x[i],2,z[i],(i+1)%4);}
 for(int a:{8,10})for(int c:{8,10})b[a][2][c]=wire;
 w.UpdateRedstonePower(9,2,8);
 bool ok=true;
 for(int t=1;t<=128;t++){w.UpdateRepeaters(.101f);if(t<=8){printf("tick %d: ",t);for(int j=0;j<4;j++)printf("%d",b[x[j]][2][z[j]]==on);puts("");}for(int i=0;i<4;i++)ok&=b[x[i]][2][z[i]]==(i==t%4?on:off);}
 check("128-tick ring with one circulating pulse",ok);
}

{
 CraftWorld w;auto& b=w.cells;
 b[4][3][8]=source;
 for(int x=5;x<=20;x++)b[x][3][8]=wire;
 check("last powered wire is 15th",w.GetRedstoneDustPower(19,3,8)==1&&w.GetRedstoneDustPower(20,3,8)==0);
 b[10][3][8]=0;
 check("wire break",!w.GetRedstoneDustPower(11,3,8));
}
{
 CraftWorld w;auto& b=w.cells;
 b[4][2][8]=source;
 for(int x=5;x<=12;x++)b[x][x>=9?3:2][8]=wire;
 b[9][2][8]=31;b[8][3][8]=31;b[13][3][8]=lamp;
 w.UpdateRedstonePower(4,2,8);
 check("blocked climb",b[13][3][8]==lamp&&!w.GetRedstoneDustPower(12,3,8));
 b[8][3][8]=0;w.UpdateRedstonePower(8,3,8);check("reopen step",b[13][3][8]==lit);
 b[8][3][8]=31;w.UpdateRedstonePower(8,3,8);check("recut step",b[13][3][8]==lamp);
}
for(int reverse=0;reverse<2;reverse++)
for(int start=0;start<4;start++){
 CraftWorld w;auto& b=w.cells;
 int x[]={9,10,9,8},z[]={8,9,10,9};
 for(int i=0;i<4;i++){b[x[i]][2][z[i]]=i==start?on:off;w.SetRepeaterState(x[i],2,z[i],(i+1+2*reverse)%4);}
 for(int a:{8,10})for(int c:{8,10})b[a][2][c]=wire;
 w.UpdateRedstonePower(x[start],2,z[start]);
 bool ok=true;
 for(int t=1;t<=128;t++){
   w.UpdateRepeaters(.101f);
   for(int i=0;i<4;i++)ok&=b[x[i]][2][z[i]]==(i==(start+t*(reverse?3:1))%4?on:off);
 }
 check("pulse direction and starting phase",ok);
}
{
 CraftWorld w;auto& b=w.cells;
 b[8][2][8]=off;w.SetRepeaterState(8,2,8,1);b[7][2][8]=source;
 w.EvaluateRepeater(8,2,8);w.UpdateRepeaters(.05f);
 b[8][2][7]=on;w.SetRepeaterState(8,2,7,2);w.EvaluateRepeater(8,2,8);w.UpdateRepeaters(.1f);
 check("side lock cancels queued edge",b[8][2][8]==off);
 b[8][2][7]=0;w.EvaluateRepeater(8,2,8);w.UpdateRepeaters(.101f);
 check("side unlock reschedules",b[8][2][8]==on);
}
// A single missing corner must drain the ring, including any pending pulse.
for(int reverse=0;reverse<2;reverse++)
for(int delay=1;delay<=4;delay++)
for(int mask=1;mask<=15;mask++)
for(int cut=0;cut<4;cut++){
 CraftWorld w;auto& b=w.cells;
 int x[]={9,10,9,8},z[]={8,9,10,9},cx[]={10,10,8,8},cz[]={8,10,10,8};
 for(int a=7;a<=11;a++)for(int c=7;c<=11;c++)b[a][1][c]=31;
 for(int i=0;i<4;i++){
   b[x[i]][2][z[i]]=(mask&(1<<i))?on:off;
   w.SetRepeaterState(x[i],2,z[i],w.RepeaterStateFrom((i+1+2*reverse)%4,delay));
   b[cx[i]][2][cz[i]]=wire;
 }
 for(int i=0;i<4;i++)w.UpdateRedstonePower(x[i],2,z[i]);
 for(int i=0;i<5;i++)w.UpdateRepeaters(delay*.101f);
 w.UpdateRepeaters(.05f);
 b[cx[cut]][2][cz[cut]]=0;
 w.UpdateRedstonePower(cx[cut],2,cz[cut]);
 for(int t=0;t<10;t++)w.UpdateRepeaters(delay*.101f);
 bool ok=w.mRepeaterTimers.empty();
 for(int i=0;i<4;i++){
   ok&=b[x[i]][2][z[i]]==off;
   ok&=w.GetRedstoneDustPower(cx[i],2,cz[i])==0;
 }
 if(!ok)printf("FAIL cut %d dir %d delay %d mask %d\n",cut,reverse,delay,mask);
 fail+=!ok;
}
if(!fail)puts("PASS 480 broken rings");
return fail ? 1 : 0;
}
'''
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp)/'circuits.cpp'
    exe=Path(temp)/'circuits'
    path.write_text(src, encoding='utf-8')
    subprocess.run(['g++','-std=c++11','-O2','-Wall',str(path),'-o',str(exe)],check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
