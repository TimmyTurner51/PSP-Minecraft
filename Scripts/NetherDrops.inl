// The first four cells of atlas row ten are available in the base pack.
// Supply small built-in icons only where the active pack left the cell blank.
void Zombie::PrepareDrops(int atlas){
    if(atlas<0)return;
    TextureManager* tm=TextureManager::Instance();
    int n=tm->getWidth(atlas)/16;
    if(n<1 || n>64 || tm->getHeight(atlas)<15*n)return;
    static const unsigned colors[4][5]={
        {0xff122566,0xff1140bc,0xff1288f7,0xff21e1ff,0xffa4ffff},
        {0xff544339,0xff8f7567,0xffc6a592,0xffe5dace,0xffffffff},
        {0xff112f56,0xff163fe7,0xff21aaf9,0xff51c977,0xffa7fcdd},
        {0xff0b365f,0xff17509c,0xff228fde,0xff39dbff,0xffc0ffff}
    };
    // Match the local ingots, quartz and emerald. Keep the authored palette
    // for the base game and keep any supplied override completely untouched.
    bool custom=TextureHelper::Instance()->defaultFolder!="Minecraft/";
    for(int i=0;i<4;i++){
        int ox=i*n,oy=10*n;
        bool used=false;
        for(int y=0;y<n && !used;y++)for(int x=0;x<n;x++)
            if(tm->getAlpha(ox+x,oy+y,atlas)>0){used=true;break;}
        if(used)continue;
        unsigned paint[5];
        for(int shade=0;shade<5;shade++){
            unsigned c=colors[i][shade];
            paint[shade]=c;
            if(!custom)continue;
            int sx=7,sy=2;
            if(i==1){sx=4;sy=10;}
            if(i==2 && shade>=3){sx=10;sy=11;}
            int best=10000;
            for(int j=0;j<n;j++)for(int h=0;h<n;h++){
                unsigned ref=tm->getPixelRaw(sx*n+h,sy*n+j,atlas);
                if((ref>>24)<192)continue;
                int lum=(int)(ref&255)+2*(int)((ref>>8)&255)+(int)((ref>>16)&255);
                int diff=abs(lum-(75+shade*218));
                if(diff>=best)continue;
                best=diff;
                unsigned mix=0xff000000;
                int weight=i==3?3:2;
                for(int shift=0;shift<24;shift+=8)
                    mix|=((((ref>>shift)&255)*weight+((c>>shift)&255)*(4-weight))/4)<<shift;
                paint[shade]=mix;
            }
        }
        for(int py=0;py<n;py++)for(int px=0;px<n;px++){
            int x=px*16/n,y=py*16/n,k=-1;
            int dx=x-7,dy=y-8,r=dx*dx+dy*dy;
            if(i==0){
                int u=x+y-15,v=x-y;
                if(abs(u)<=2 && abs(v)<=12)k=(abs(u)==2||abs(v)>=11)?0:u==1?1:u==-1?4:(v+12)%6==0?2:3;
            }else if(i==1){
                if((y>=1 && y<=10 && abs(dx)<=(y-1)/2) || (y>=10 && dx*dx+(y-10)*(y-10)<=18))
                    k=abs(dx)==(y-1)/2 || (dx*dx+(y-10)*(y-10)>12 && y>=10)?0:dx==-2 && y<11?4:dx<0?3:dx>1?1:2;
            }else if(i==2){
                if(r<=46)k=r>=35?0:dx==-3 && dy<=0?4:dy+dx/2< -1?3:(dx+2*dy+15)%5<=1?2:1;
            }else{
                int v=abs(dx)+abs(dy);
                if(v<=7 && abs(dx)<=5 && abs(dy)<=4)k=v==7||abs(dx)==5||abs(dy)==4?0:dy==3||dx>2?1:dy==-2 && dx<1?4:dy>0?2:3;
            }
            if(k>=0)tm->setPixelRaw(ox+px,oy+py,paint[k],atlas);
        }
        tm->FlushTexelRegion(ox,oy,ox+n-1,oy+n-1,atlas);
    }
    // Old saves can contain IDs 304/305. Give the two otherwise empty slots
    // a silhouette without enabling their unfinished recipes.
    for(int variant=0;variant<2;variant++){
        int ox=(3+variant)*n,oy=14*n;
        bool used=false;
        for(int y=0;y<n && !used;y++)for(int x=0;x<n;x++)
            if(tm->getAlpha(ox+x,oy+y,atlas)){used=true;break;}
        if(used)continue;
        for(int py=0;py<n;py++)for(int px=0;px<n;px++){
            int x=px*16/n,y=py*16/n;
            unsigned c=0;
            if(x>=4 && x<=12 && y>=6 && y<=13)
                c=x==4||x==12||y==13||y==6?0xff322b28:x<7?0xfff4fafb:variant?0xffcecc37:0xff9b918d;
            if(x>=6 && x<=11 && y>=2 && y<=5 && (x==6||x==11||y==2))c=0xff635957;
            if(x>=1 && x<=4 && y>=x+4 && y<=x+6)c=y==x+4?0xffdddddd:0xff514741;
            if(x>=13 && x<=14 && y>=7 && y<=11 && (x==14||y==7||y==11))c=0xff635957;
            if(c)tm->setPixelRaw(ox+px,oy+py,c,atlas);
        }
        tm->FlushTexelRegion(ox,oy,ox+n-1,oy+n-1,atlas);
    }
}
