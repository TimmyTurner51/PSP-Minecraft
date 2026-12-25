// Source strips, terrain and distant terrain can all use different cell sizes.
// Only the active texture set is touched, after loading or before starting a frame.
namespace {
int StripFrames(TextureManager* tm,int tex){
    int n=tex<0?0:(int)tm->getWidth(tex);
    int count=n?tm->getHeight(tex)/n:0;
    return count<1?1:count>127?127:count;
}
void CopyPackFrame(int atlas,int col,int row,int strip,int frame,int alpha){
    if(atlas<0 || strip<0)return;
    TextureManager* tm=TextureManager::Instance();
    int n=(int)tm->getWidth(atlas)/16,side=(int)tm->getWidth(strip);
    if(n<1 || n>64 || side<1 || tm->getHeight(strip)<side || tm->getHeight(atlas)<(row+1)*n)return;
    int base=(frame<0?0:frame%StripFrames(tm,strip))*side;
    int sample[64];
    for(int j=0;j<n;j++)sample[j]=((2*j+1)*side)/(2*n);
    for(int j=0;j<n;j++)for(int i=0;i<n;i++){
        unsigned pixel=tm->getPixelRaw(sample[i],base+sample[j],strip);
        if(alpha>=0)pixel=(pixel&0xffffffu)|((unsigned)alpha<<24);
        tm->setPixelRaw(col*n+i,row*n+j,pixel,atlas);
    }
    tm->FlushTexelRegion(col*n,row*n,(col+1)*n-1,(row+1)*n-1,atlas);
}
void CopyTerrainFrames(CraftWorld& w,bool useMip){
    for(int level=0;level<=(int)useMip;level++){
        int tex=level?w.textureTerrainMipsId:w.textureTerrainId;
        CopyPackFrame(tex,14,15,w.textureWaterAnimationId,w.animationWaterFrame,184);
        CopyPackFrame(tex,15,15,w.textureLavaAnimationId,w.animationLavaFrame,255);
        CopyPackFrame(tex,13,15,w.textureFireAnimationId,w.animationFireFrame,-1);
        CopyPackFrame(tex,15,8,w.texturePortalAnimationId,w.animationPortalFrame,-1);
    }
}
bool emptyTile(TextureManager* tm,int tex,int n,int col,int row){
    for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        unsigned p=tm->getPixelRaw(col*n+x,row*n+y,tex);
        if((p>>24) && p!=0xffff7fd6 && p!=0xff7f3f6b)return false;
    }
    return true;
}
void PreparePackTerrain(int main,int mip){
    if(main<0)return;
    TextureManager* tm=TextureManager::Instance();
    int n=(int)tm->getWidth(main)/16;
    if(n<8 || n>64 || tm->getHeight(main)<16*n)return;
    if(emptyTile(tm,main,n,12,14)){
        bool custom=TextureHelper::Instance()->defaultFolder!="Minecraft/";
        for(int y=0;y<n;y++)for(int x=0;x<n;x++){
            int v=y*16/n,u=(x*16/n+4*((v/4)&1));
            int tone=63+((u/8*7+v/4*11)%13)+((x*3+y*7+x*y)%7);
            if((v&3)==3 || (u&7)==7)tone=38;
            else if(!(v&3))tone+=7;
            if(custom){
                // Keep the pack's own masonry joints and highlights.
                unsigned brick=tm->getPixelRaw(7*n+x,y,main);
                unsigned rock=tm->getPixelRaw(7*n+x,6*n+y,main);
                int light=((brick&255)+2*((brick>>8)&255)+((brick>>16)&255))/4;
                tone=(tone+2*(18+light/3)+(int)(rock&255)/2)/4;
            }
            tm->setPixelRaw(12*n+x,14*n+y,0xff000000u|tone|((tone*46/100)<<8)|((tone*58/100)<<16),main);
        }
        tm->FlushTexelRegion(12*n,14*n,13*n-1,15*n-1,main);
    }
    if(mip<0)return;
    int m=(int)tm->getWidth(mip)/16;
    if(m<1 || m>n || tm->getHeight(mip)<16*m)return;
    // Only rebuild missing cells. Preserve intentionally hand-painted mips.
    for(int row=0;row<16;row++)for(int col=0;col<16;col++){
        if(!emptyTile(tm,mip,m,col,row) || emptyTile(tm,main,n,col,row))continue;
        for(int y=0;y<m;y++)for(int x=0;x<m;x++)
            tm->setPixelRaw(col*m+x,row*m+y,tm->getPixelRaw(col*n+(2*x+1)*n/(2*m),row*n+(2*y+1)*n/(2*m),main),mip);
        tm->FlushTexelRegion(col*m,row*m,(col+1)*m-1,(row+1)*m-1,mip);
    }
}
}

