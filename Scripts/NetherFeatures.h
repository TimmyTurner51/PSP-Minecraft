#pragma once

// Fortress plans use regional coordinates and no mutable RNG.
namespace NetherFeatures {
inline unsigned mix(unsigned a){
    a ^= a >> 16; a *= 0x7feb352du;
    a ^= a >> 15; a *= 0x846ca68bu;
    return a ^ (a >> 16);
}
inline unsigned hash(unsigned seed,int x,int z){
    return mix(seed ^ (unsigned)x*0x9e3779b9u ^ (unsigned)z*0x85ebca6bu);
}
// The seven by seven grid contains pieces, not chunks. Ports meet halfway
// between piece centres so a chunk can build just its own share of each piece.
struct Layout {
    enum { Bridge=1, Crossing, Well, Corridor, Stairs, Balcony, Garden, Battlement, Broken };
    enum { E=1,S=2,W=4,N=8 };
    struct Piece {unsigned char kind,ports;};
    Piece pieces[49];
    int x,z,floor;
    bool turn,mirror;
    static int index(int i,int j){return (j+3)*7+i+3;}
    void add(int i,int j,int di,int dj,int kind){
        Piece& parent=pieces[index(i,j)];
        Piece& child=pieces[index(i+di,j+dj)];
        parent.ports|=di==1?E:di==-1?W:dj==1?S:N;
        child.ports|=di==1?W:di==-1?E:dj==1?N:S;
        child.kind=kind;
    }
    Layout(unsigned seed,int x0,int z0){
        int rx=x0/192,rz=z0/192;
        unsigned h=hash(seed ^ 0x5a462bd1u,rx,rz);
        x=rx*192+72+(h%49); z=rz*192+72+((h>>6)%49);
        floor=48+((h>>13)%10);
        turn=(h>>17)&1; mirror=(h>>18)&1;
        for(int k=0;k<49;++k)pieces[k]={0,0};
        pieces[24].kind=Crossing;
        add(0,0,-1,0,Bridge);
        add(-1,0,-1,0,Crossing);
        add(-2,0,-1,0,Broken);
        add(0,0,1,0,Bridge);
        add(1,0,1,0,Well);
        add(2,0,1,0,Garden);
        // Grow covered wings from the lava hall. Vary turns and lengths,
        // leaving the exterior bridge network on the other side of the well.
        for(int sign=-1;sign<=1;sign+=2){
            unsigned pick=mix(h+(unsigned)sign);
            add(2,0,0,sign,Corridor);
            int bend=(pick&1)?1:-1;
            int len=1+((pick>>1)&1);
            if(len==2)add(2,sign,0,sign,Corridor);
            add(2,len*sign,bend,0,Corridor);
            add(2+bend,len*sign,0,sign,(pick&4)?Balcony:Garden);
            if((pick&8) && len==2)add(2,2*sign,0,sign,Balcony);
            int i=sign==-1?-2:0;
            add(i,0,0,sign,Bridge);
            add(i,sign,0,sign,Crossing);
            int side=(i==-2?1:-1);
            if(pick&16)side=-side;
            if(i==0)side=-1;
            add(i,sign*2,side,0,sign<0?Stairs:Battlement);
            if(pick&32)add(i,sign*2,0,sign,Broken);
            if(pick&64)add(i,0,0,-sign,Battlement);
        }
    }
    // Locate the middle of every raised battlement in world coordinates.
    bool cage(int index,int& wx,int& wz)const{
        if(pieces[index].kind!=Battlement)return false;
        int u=(index%7-3)*19,v=(index/7-3)*19;
        if(mirror)v=-v;
        wx=x+(turn?v:u);wz=z+(turn?u:v);
        return true;
    }
    // Each covered bend has space against its closed side, off both walking axes.
    // Return the inward direction on the world X or Z axis.
    bool treasure(int wx,int wz,int& fx,int& fz) const {
        int u=wx-x,v=wz-z;
        if(turn){int t=u;u=v;v=t;}
        if(mirror)v=-v;
        if(abs(u)>66 || abs(v)>66)return false;
        int i=(u+66)/19-3,j=(v+66)/19-3;
        Piece p=pieces[index(i,j)];
        if(p.kind!=Corridor || !(p.ports&(E|W)) || !(p.ports&(S|N)))return false;
        int a=(p.ports&E)?-1:1,b=(p.ports&S)?-1:1;
        if(u-i*19!=a || v-j*19!=b)return false;
        fx=turn?0:-a;fz=turn?-a:0;
        return true;
    }
    template<class Get,class Put>
    bool build(int wx,int wz,Get get,Put put,int brick,int fence,int lava,int soul,int flow) const {
        int u=wx-x,v=wz-z;
        if(turn){int t=u;u=v;v=t;}
        if(mirror)v=-v;
        if(abs(u)>66 || abs(v)>66)return false;
        int i=(u+66)/19-3,j=(v+66)/19-3;
        Piece p=pieces[index(i,j)];
        if(!p.kind)return false;
        int a=u-i*19,b=v-j*19;
        int dx=abs(a),dz=abs(b);
        const int radius=dx>dz?dx:dz;
        const bool xAxis=dx>=dz;
        const int arm=xAxis?(a>0?E:W):(b>0?S:N);
        const int across=xAxis?dz:dx;
        const bool route=(p.ports&arm)!=0;
        const bool covered=p.kind==Corridor || p.kind==Garden || p.kind==Well || p.kind==Balcony;
        int room=p.kind==Well || p.kind==Garden?6:p.kind==Balcony?4:
                 p.kind==Stairs || p.kind==Battlement?4:2;
        bool inner=radius<=room;
        if(!inner && (across>2 || !route)){
            if(p.kind!=Broken || across>2 || radius>5 || (p.ports&(arm==E?W:arm==W?E:arm==N?S:N))==0)return false;
        }
        int y=floor;
        const bool open=route && across<=1;
        const bool big=inner && room>2;
        int rise=0;
        const bool alongX=p.ports==W || p.ports==E;
        int forward=(p.ports==W?a:p.ports==E?-a:p.ports==N?b:-b);
        int lateral=alongX?dz:dx;
        if(big && (p.kind==Stairs || p.kind==Battlement || p.kind==Garden) && lateral<=1){
            rise=forward+room-1;
            if(rise<0)rise=0;
            if(p.kind==Battlement && rise>2)rise=2;
            if(p.kind==Garden && rise>6)rise=6;
        }
        // Deep abutments at span ends, arched soffits and rectangular piers.
        int depth=big?4:radius>=8?5:radius>=6?3:2;
        if(p.kind==Broken && !route)depth=1+(hash(381,wx,wz)%3);
        for(int k=-depth+1;k<=rise;++k)put(y+k,brick);
        if((big && dx>=room-2 && dz>=room-2) || (!big && radius>=8)){
            for(int h=y-depth;h>4;--h){
                int t=get(h);
                if(t!=0 && t!=lava)break;
                put(h,brick);
            }
        }
        if(!big){
            bool edge=inner?(radius==2 && !open):across==2;
            for(int k=1;k<=6;++k){
                int id=0;
                if(covered){
                    if(k==5 || (edge && k<5))id=brick;
                    if(edge && (k==2 || k==3) && radius%4==1)id=fence;
                }else if(edge && k==1)id=brick;
                else if(edge && k==2 && radius>=6 && radius<=8)id=fence;
                if(p.kind==Broken && !route && radius>2)id=0;
                put(y+k,id);
            }
            return true;
        }
        bool wall=radius==room;
        int roof=p.kind==Garden?12:p.kind==Well?10:p.kind==Stairs?8:6;
        for(int k=rise+1;k<=roof+1;++k){
            int id=0;
            if(p.kind==Battlement){
                if(wall && !open && k<=3)id=brick;
                if(wall && !open && k==4)id=fence;
            }else if(p.kind==Balcony){
                if(wall && !open && k<=2)id=k==1?brick:fence;
                if(dx==room && dz==room && k<=roof)id=brick;
                if(k==roof)id=brick;
            }else{
                if(wall && !(open && k<=4))id=brick;
                if(wall && across==3 && (k==3 || k==4 || k==7 || k==8))id=fence;
                if(k==roof && !(p.kind==Stairs && lateral<=1 && forward>=0))id=brick;
                if(k==roof+1)id=wall && (across&1)?fence:0;
                if(p.kind==Stairs && lateral<=1 && forward>=0 && k>=7)id=0;
                if(p.kind==Well){
                    if(radius==1 && k==1)id=brick;
                    // Recess the source into the roof. Four brick neighbours
                    // prevent the first fluid tick opening a cross overhead.
                    if(radius==0)id=k==roof+1?brick:k==roof?lava:flow;
                }
                if(p.kind==Garden && lateral>=3 && lateral<=4 && abs(forward)<=4 && k==1)id=soul;
                if(p.kind==Garden && lateral==2 && abs(forward)<=4 && k==2)id=fence;
            }
            put(y+k,id);
        }
        return true;
    }
};
}
