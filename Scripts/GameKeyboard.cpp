#include "MenuChrome.h"
#include "GameKeyboard.h"
#include <Aurora/System/SystemManager.h>
#include <Aurora/Graphics/RenderManager.h>
#include <pspkernel.h>
#include <pspgu.h>

void GameKeyboard::begin(const std::string& value, unsigned limit, bool numeric)
{
    open(value,limit);
    column=0;
    row=numeric ? 0 : 1;
    upper=symbols=false;
    previous=0;
    released=false;
    lastTick=sceKernelGetSystemTimeLow();
}

CompactKeyboard::Result GameKeyboard::poll(Aurora::System::SystemManager* pad)
{
    const unsigned now=sceKernelGetSystemTimeLow();
    const float elapsed=(now-lastTick)*0.000001f;
    lastTick=now;
    static const struct Binding { PspCtrlButtons button; Action action; } map[]={
        {PSP_CTRL_CIRCLE,Cancel},{PSP_CTRL_START,Accept},{PSP_CTRL_CROSS,Insert},
        {PSP_CTRL_SQUARE,Erase},{PSP_CTRL_TRIANGLE,Shift},{PSP_CTRL_SELECT,Symbols},
        {PSP_CTRL_RTRIGGER,Space},{PSP_CTRL_LTRIGGER,Clear},
        {PSP_CTRL_UP,Up},{PSP_CTRL_DOWN,Down},{PSP_CTRL_LEFT,Left},{PSP_CTRL_RIGHT,Right}
    };
    unsigned down=0;
    for(const Binding& b:map) if(pad->KeyHold(b.button)) down|=b.button;
    // Ignore the opening press and chords already held by the parent menu.
    if(!released) { released=down==0; return Idle; }
    const unsigned pressed=down & ~previous;
    previous=down;
    for(const Binding& b:map)
        if((pressed ? pressed : down)&b.button)
            return update(b.action,pressed!=0,elapsed);
    return update(None,false,elapsed);
}

void GameKeyboard::draw(Aurora::Graphics::RenderManager* r,const char* title) const
{
    if(!active) return;
    const int depth=sceGuGetStatus(GU_DEPTH_TEST);
    const int cull=sceGuGetStatus(GU_CULL_FACE);
    const int texture=sceGuGetStatus(GU_TEXTURE_2D);
    const int blend=sceGuGetStatus(GU_BLEND);
    // Reuse the launcher widgets. Each key is 36 by 17 with an integer
    // centre, so narrow and wide glyphs share the same optical baseline.
    using namespace MenuChrome;
    DrawPatch(Window,45,144,390,128);
    // Search already has a field above its results. Use that space for taller keys.
    const int top=title ? 169 : 151;
    const int pitch=title ? 18 : 22;
    if(title) DrawPatch(Slot,111,149,317,18);
    for(int y=0;y<Rows;y++)
        for(int x=0;x<Columns;x++)
            DrawPatch(x==column && y==row ? BtnBlue : BtnGray,51+x*38,top+y*pitch,36,pitch-1);

    const unsigned ink=0xff333333;
    if(title)
    {
        r->SetFontStyle(0.43f,ink,0,0);
        r->DebugPrint(54,166,"%s",title);
        r->SetFontStyle(0.43f,0xffffffff,0xff333333,0);
        const char* visible=text.c_str();
        while(*visible && r->GetTextWidth(visible)>292) ++visible;
        r->DebugPrint(118,166,"%s_",visible);
    }
    r->SetFontStyle(0.48f,0xffffffff,0xff292929,0x00000200);
    for(int y=0;y<Rows;y++) for(int x=0;x<Columns;x++)
    {
        r->DebugPrint(69+x*38,top+pitch/2+7+y*pitch,"%c",key(y,x));
    }
    const char* buttons[]={"X","Square","R","Start","Triangle","Select","L","O"};
    const char* hints[]={"Type","Erase","Space","Done",upper?"abc":"ABC",symbols?"Keys":"Symbols","Clear","Cancel"};
    for(int i=0;i<8;++i)
    {
        r->SetFontStyle(0.355f,0xff773811,0,0);
        int width=r->GetTextWidth(buttons[i]);
        int x=99+(i%4)*94-(width+5+r->GetTextWidth(hints[i]))/2;
        int y=i<4 ? 253 : 265;
        r->DebugPrint(x,y,"%s",buttons[i]);
        r->SetFontStyle(0.355f,ink,0,0);
        r->DebugPrint(x+width+5,y,"%s",hints[i]);
    }
    r->SetDefaultFont();
    if(depth) sceGuEnable(GU_DEPTH_TEST);
    if(cull) sceGuEnable(GU_CULL_FACE);
    if(!texture) sceGuDisable(GU_TEXTURE_2D);
    if(!blend) sceGuDisable(GU_BLEND);
}
