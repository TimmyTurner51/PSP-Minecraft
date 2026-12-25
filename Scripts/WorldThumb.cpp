#include "WorldThumb.h"
#include "LaunchDir.h"
#include <Aurora/Graphics/RenderManager.h>
#include <Aurora/Graphics/TextureManager.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <malloc.h>
#include <string.h>
#include <string>
#include <zlib.h>

using namespace Aurora::Graphics;

// 96x54 keeps the 480x272 frame's shape. The GE wants a power-of-two texture,
// so the decoded copy is padded out to 128x64 and only the 96x54 corner is shown.
enum { kThumbW = 96, kThumbH = 54, kTexW = 128, kTexH = 64 };

static unsigned short sShot[kThumbW * kThumbH];
static bool sHaveShot = false;
static bool sShooting = false;

bool WorldThumbShooting()
{
    return sShooting;
}

void WorldThumbBeginShot()
{
    sShooting = true;
    sHaveShot = false;
}

void WorldThumbGrabFrame()
{
    sShooting = false;
    if(RenderManager::InstancePtr()->ReadThumbnail(sShot, kThumbW, kThumbH))
        sHaveShot = true;
}

struct ThumbSlot
{
    char path[160];
    unsigned short* tex;
};

static ThumbSlot sSlots[4];

static void FlushOrtho()
{
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumOrtho(0, 480, 272, 0, -30, 30);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();
}

void WorldThumbClear()
{
    sHaveShot = false;
    sShooting = false;
}

void WorldThumbSave(const char* lmsPath)
{
    if(!sHaveShot || lmsPath == 0 || lmsPath[0] == '\0')
        return;

    char full[512];
    std::string name = std::string(lmsPath) + "t";
    MC_ResolvePath(name.c_str(), full, (int)sizeof(full));

    gzFile f = gzopen(full, "wb");
    if(f == 0)
        return;
    gzwrite(f, sShot, sizeof(sShot));
    gzclose(f);
}

void WorldThumbReleaseLoaded()
{
    for(int i = 0; i < 4; i++)
    {
        if(sSlots[i].tex != 0)
            free(sSlots[i].tex);
        sSlots[i].tex = 0;
        sSlots[i].path[0] = '\0';
    }
}

static unsigned short* LoadSlot(const char* lmsPath)
{
    for(int i = 0; i < 4; i++)
    {
        if(sSlots[i].tex != 0 && strcmp(sSlots[i].path, lmsPath) == 0)
            return sSlots[i].tex;
    }

    int slot = -1;
    for(int i = 0; i < 4; i++)
    {
        if(sSlots[i].tex == 0)
        {
            slot = i;
            break;
        }
    }
    if(slot < 0)
    {
        slot = 0;
        free(sSlots[0].tex);
        sSlots[0].tex = 0;
        sSlots[0].path[0] = '\0';
    }

    char full[512];
    std::string name = std::string(lmsPath) + "t";
    MC_ResolvePath(name.c_str(), full, (int)sizeof(full));
    gzFile f = gzopen(full, "rb");
    if(f == 0)
        return 0;

    static unsigned short tight[kThumbW * kThumbH];
    const int got = gzread(f, tight, (unsigned)sizeof(tight));
    gzclose(f);
    if(got != (int)sizeof(tight))
        return 0;

    unsigned short* tex = (unsigned short*)memalign(16, kTexW * kTexH * sizeof(unsigned short));
    if(tex == 0)
        return 0;
    memset(tex, 0, kTexW * kTexH * sizeof(unsigned short));
    for(int y = 0; y < kThumbH; y++)
        memcpy(tex + y * kTexW, tight + y * kThumbW, kThumbW * sizeof(unsigned short));

    strncpy(sSlots[slot].path, lmsPath, sizeof(sSlots[slot].path) - 1);
    sSlots[slot].path[sizeof(sSlots[slot].path) - 1] = '\0';
    sSlots[slot].tex = tex;
    return tex;
}

bool WorldThumbDraw(const char* lmsPath, float x, float y, float w, float h)
{
    if(lmsPath == 0 || w <= 0.0f || h <= 0.0f)
        return false;
    unsigned short* tex = LoadSlot(lmsPath);
    if(tex == 0)
        return false;

    sceKernelDcacheWritebackRange(tex, kTexW * kTexH * sizeof(unsigned short));

    FlushOrtho();
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_5650, 0, 0, 0);
    sceGuTexImage(0, kTexW, kTexH, kTexW, tex);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuColor(0xFFFFFFFF);

    struct Vert { float u, v, x, y, z; };
    Vert* q = (Vert*)sceGuGetMemory(6 * sizeof(Vert));
    if(q == 0)
        return false;

    const float u1 = (float)kThumbW / (float)kTexW;
    const float v1 = (float)kThumbH / (float)kTexH;
    const float x1 = x + w;
    const float y1 = y + h;
    q[0].u = 0;  q[0].v = 0;  q[0].x = x;  q[0].y = y;  q[0].z = 0;
    q[1].u = u1; q[1].v = 0;  q[1].x = x1; q[1].y = y;  q[1].z = 0;
    q[2].u = u1; q[2].v = v1; q[2].x = x1; q[2].y = y1; q[2].z = 0;
    q[3].u = 0;  q[3].v = 0;  q[3].x = x;  q[3].y = y;  q[3].z = 0;
    q[4].u = u1; q[4].v = v1; q[4].x = x1; q[4].y = y1; q[4].z = 0;
    q[5].u = 0;  q[5].v = v1; q[5].x = x;  q[5].y = y1; q[5].z = 0;
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, q);

    TextureManager::Instance()->InvalidateCurrentTexture();
    sceGuEnable(GU_BLEND);
    return true;
}
