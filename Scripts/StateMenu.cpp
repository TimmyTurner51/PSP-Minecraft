#include "StateMenu.h"
#include <Aurora/Graphics/TextureManager.h>
#include <Aurora/Utils/Logger.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <malloc.h>
#include <string.h>
#include "StateOptions.h"
#include "StatePlay.h"
#include "StatePlayCreative.h"
#include "LoadingScreen.h"
#include "InputHelper.h"
#include "ButtonHints.h"
#include "TextureHelper.h"
#include "Achievements.h"
#include "MenuChrome.h"
#include "TextScroll.h"
#include "Version.h"
#include "BootTrace.h"
#include "LaunchDir.h"
#include "WorldThumb.h"
#include <Aurora/System/NetworkManager.h>
#include <zlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdarg.h>

// font vars
#define default_small_size 0.35
#define default_size 0.5
#define default_big_size 0.687
#define PI 3.1415926535897f

// newlib keeps its cwd at "/", so a relative Save/ name has to be joined onto the launch
// directory before fopen, remove or a directory walk. See MC_ResolvePath.
static const char* SaveIoPath(const std::string& path)
{
    static char full[512];
    MC_ResolvePath(path.c_str(), full, (int)sizeof(full));
    return full;
}

// TextScroll call-site ids. One block per list, so two lists on screen never share a phase and
// each row's scroll restarts when its own text changes.
enum
{
    kScrollAchName = 100, // + row, 5 rows
    kScrollAchDesc = 200, // + row, 5 rows
    kScrollTpName  = 300, // + row, 3 rows
    kScrollTpDesc  = 400, // + row, 3 rows
    kScrollSkinName = 500,
    kScrollSkinStatus = 501,
    kScrollBrowse = 600   // + row, 5 rows
};

// Rows are tall enough for a world snapshot, so three fit under the header.
static const int kWorldListRows = 3;
static int StoredKB(int bytes);

#define ENGLISH 1

#define SURVIVAL 0
#define CREATIVE 1
#define HARDCORE 2

using namespace Aurora::Graphics;
using namespace Aurora::Utils;
using namespace Aurora::System;
using namespace Aurora;

static void DrawTiledDirt(Sprite* backSprite)
{
    for(int x = 0; x < 8; x++)
    {
        for(int y = 0; y < 5; y++)
        {
            backSprite->SetPosition(x * 64, y * 64);
            backSprite->Draw();
        }
    }
}

// Textured skybox vert. u/v then xyz. 20 bytes is the native GU packed stride.
struct MenuPanoVert
{
    float u, v;
    float x, y, z;
};

static void DrawPanoQuad(float u0, float v0, float x0, float y0, float z0,
                         float u1, float v1, float x1, float y1, float z1,
                         float u2, float v2, float x2, float y2, float z2,
                         float u3, float v3, float x3, float y3, float z3)
{
    // Two tris, TL-TR-BR / TL-BR-BL, viewed from inside the cube.
    MenuPanoVert* p = (MenuPanoVert*)sceGuGetMemory(6 * sizeof(MenuPanoVert));
    p[0].u = u0; p[0].v = v0; p[0].x = x0; p[0].y = y0; p[0].z = z0;
    p[1].u = u1; p[1].v = v1; p[1].x = x1; p[1].y = y1; p[1].z = z1;
    p[2].u = u2; p[2].v = v2; p[2].x = x2; p[2].y = y2; p[2].z = z2;
    p[3].u = u0; p[3].v = v0; p[3].x = x0; p[3].y = y0; p[3].z = z0;
    p[4].u = u2; p[4].v = v2; p[4].x = x2; p[4].y = y2; p[4].z = z2;
    p[5].u = u3; p[5].v = v3; p[5].x = x3; p[5].y = y3; p[5].z = z3;
    sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, p);
}

// Bilinear sample of a face corner quad (TL,TR,BR,BL) at face-UV (su,sv) in 0..1.
static void PanoFacePoint(const float* c, float su, float sv,
                          float& x, float& y, float& z)
{
    const float xTL = c[0], yTL = c[1], zTL = c[2];
    const float xTR = c[3], yTR = c[4], zTR = c[5];
    const float xBR = c[6], yBR = c[7], zBR = c[8];
    const float xBL = c[9], yBL = c[10], zBL = c[11];
    const float xT = xTL + (xTR - xTL) * su;
    const float yT = yTL + (yTR - yTL) * su;
    const float zT = zTL + (zTR - zTL) * su;
    const float xB = xBL + (xBR - xBL) * su;
    const float yB = yBL + (yBR - yBL) * su;
    const float zB = zBL + (zBR - zBL) * su;
    x = xT + (xB - xT) * sv;
    y = yT + (yB - yT) * sv;
    z = zT + (zB - zT) * sv;
}

static void DrawPanoFaceGrid(const float* c, int div)
{
    // Side faces of a unit cube straddle the camera plane (half the verts sit behind
    // the eye). The PSP clipper drops whole tris that cross that plane, which shows up
    // as the big diagonal sky holes while the cube spins. A 4x4 grid keeps every tri
    // on one side of the plane so clipping cannot erase half a face.
    if(div < 1)
        div = 1;
    for(int j = 0; j < div; j++)
    {
        for(int i = 0; i < div; i++)
        {
            const float u0 = (float)i / (float)div;
            const float u1 = (float)(i + 1) / (float)div;
            const float v0 = (float)j / (float)div;
            const float v1 = (float)(j + 1) / (float)div;
            float x0, y0, z0, x1, y1, z1, x2, y2, z2, x3, y3, z3;
            PanoFacePoint(c, u0, v0, x0, y0, z0);
            PanoFacePoint(c, u1, v0, x1, y1, z1);
            PanoFacePoint(c, u1, v1, x2, y2, z2);
            PanoFacePoint(c, u0, v1, x3, y3, z3);
            DrawPanoQuad(u0, v0, x0, y0, z0,
                         u1, v0, x1, y1, z1,
                         u1, v1, x2, y2, z2,
                         u0, v1, x3, y3, z3);
        }
    }
}

static void DrawMenuPanoramaCube(float panoramaYaw, RenderManager* mRender)
{
    // Square frustum (aspect 1) so a unit cube's 90° faces cover H and V the same way.
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CLIP_PLANES);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(1);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuColor(GU_COLOR(0.54f, 0.67f, 1.0f, 1.0f));
    {
        struct FillVert { float x, y, z; };
        FillVert* q = (FillVert*)sceGuGetMemory(6 * sizeof(FillVert));
        q[0].x = 0;   q[0].y = 0;   q[0].z = 0;
        q[1].x = 480; q[1].y = 0;   q[1].z = 0;
        q[2].x = 480; q[2].y = 272; q[2].z = 0;
        q[3].x = 0;   q[3].y = 0;   q[3].z = 0;
        q[4].x = 480; q[4].y = 272; q[4].z = 0;
        q[5].x = 0;   q[5].y = 272; q[5].z = 0;
        sceGuDrawArray(GU_TRIANGLES, GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, q);
    }

    sceGuEnable(GU_TEXTURE_2D);
    sceGuColor(0xFFFFFFFF);
    TextureManager::Instance()->InvalidateCurrentTexture();
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(85.0f, 1.0f, 0.05f, 10.0f);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumRotateX(-0.28f);
    sceGumRotateY(panoramaYaw);
    sceGumUpdateMatrix();

    // Slight oversize so neighbouring faces overlap at edges (depth test is off).
    const float kS = 1.05f;
    static const float kFaces[6][12] = {
        { -kS,  kS, -kS,    kS,  kS, -kS,    kS, -kS, -kS,   -kS, -kS, -kS },
        {  kS,  kS, -kS,    kS,  kS,  kS,    kS, -kS,  kS,    kS, -kS, -kS },
        {  kS,  kS,  kS,   -kS,  kS,  kS,   -kS, -kS,  kS,    kS, -kS,  kS },
        { -kS,  kS,  kS,   -kS,  kS, -kS,   -kS, -kS, -kS,   -kS, -kS,  kS },
        { -kS,  kS,  kS,    kS,  kS,  kS,    kS,  kS, -kS,   -kS,  kS, -kS },
        { -kS, -kS, -kS,    kS, -kS, -kS,    kS, -kS,  kS,   -kS, -kS,  kS },
    };

    for(int i = 0; i < 6; i++)
    {
        const int tex = TextureHelper::Instance()->GetPanoramaFace(i);
        if(tex < 0 || !TextureManager::Instance()->TextureDataLoaded(tex))
            continue;
        TextureManager::Instance()->InvalidateCurrentTexture();
        TextureManager::Instance()->SetTexture(tex, GU_LINEAR, GU_LINEAR);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
        sceGuTexFilter(GU_LINEAR, GU_LINEAR);
        DrawPanoFaceGrid(kFaces[i], 4);
    }

    sceGuDepthMask(0);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND);
    sceGuEnable(GU_CULL_FACE);
    mRender->SetOrtho(0, 0, 0, 0, 0, 0);
    TextureManager::Instance()->InvalidateCurrentTexture();
    sceGuColor(GU_COLOR(1, 1, 1, 1));
}

static void DrawMenuPanorama(Sprite* backSprite, Sprite* logoSprite, float& panoramaYaw, RenderManager* mRender)
{
    MenuChrome::DrawPanorama(backSprite, panoramaYaw, mRender);

    int logo = TextureHelper::Instance()->GetTexture(TextureHelper::lameCraft);
    if(TextureManager::Instance()->TextureDataLoaded(logo))
        logoSprite->Draw();

    // The two numbers this title depends on, printed whenever they change. A screenshot cannot tell
    // "the logo is drawn" from "a different texture is drawn where the logo goes", and after a pack
    // switch that is the whole question.
    {
        static int lastLogo = -99, lastCraft = -99;
        if(logo != lastLogo || lastCraft != (int)TextureHelper::lameCraft)
        {
            lastLogo = logo;
            lastCraft = (int)TextureHelper::lameCraft;
            MC_DEBUG_LOG("title logo: lameCraft=%d (%s), loaded=%d, sprite holds %d (%s), %d name(s) registered",
                         logo, TextureManager::Instance()->NameAt(logo).c_str(),
                         (int)TextureManager::Instance()->TextureDataLoaded(logo),
                         logoSprite != NULL ? logoSprite->GetImageNumber() : -1,
                         logoSprite != NULL
                             ? TextureManager::Instance()->NameAt(logoSprite->GetImageNumber()).c_str()
                             : "<none>",
                         TextureManager::Instance()->GetLoadedTextureCount());
        }
    }
}

/*
 * The changelog on the News & Converter screen.
 *
 * Kept as data rather than a run of DebugPrint calls, because the box scrolls now and has to know how
 * many lines there are to know how far it can scroll. The old run also drew "-Changed HUD Size" and
 * "-Changed Block Count (Creative)" on the same row, so the first was hidden behind the second.
 */
static const char* kNewsLines[] =
{
	"Villages and iron golems",
	"Import your own texture packs",
	"New menus and Creative tabs",
	"Select opens Creative search",
	"Equip armor in Creative",
	"Compact keyboard for chat,",
	"world names and seeds",
	"Improved camera and swings",
	"Smoother hotbar switching",
	"Fixed held items and armor",
	"Fixed mirrored block icons",
	"Improved piston movement",
	"Fixed broken repeater loops",
	"More Survival recipes",
	"Nether quartz and stairs",
};
static const int kNewsLineCount = (int)(sizeof(kNewsLines) / sizeof(kNewsLines[0]));

// The box's text metrics. The panel is blackBackground scaled 60x22 -- 8x8 stretched to 480x176,
// centred at (240,116) -- so the box covers x 0..480 and y 28..204, which was checked against a
// screenshot by its flatness (the panel measures as a flat fill where the title background behind it is
// noisy). The title sits at y 29 and the lines run from just below it.
//
// Nine lines at a pitch of 17 fill the panel to y 195, which is the most that reads cleanly: the box is
// 176 tall, the title takes the first 18 of it, and a line of this font is 13 tall, so a tenth would
// either collide with the title or with the panel's bottom edge. Nine also keeps the box scrolling --
// there are more lines than fit, so Up and Down still have a page to move through -- where showing all of
// them would leave the hints pointing at nothing.
//
// That is now ten lines at a pitch of 16, which is the tightest this layout takes: the tenth line starts
// at y 190 and its 13px body ends at 203, just inside the panel's 204 edge. The pitch came down from 17
// rather than the count staying at nine because ten lines at 17 would have put the last body at 212,
// over the edge and onto the title background. Three pixels between lines is still a clear gap for a
// font this size.
static const float kNewsLineTop = 46.0f;
static const float kNewsLineStep = 16.0f;
static const int kNewsVisibleLines = 10;

static int NewsMaxScroll()
{
	int maxScroll = kNewsLineCount - kNewsVisibleLines;
	return (maxScroll > 0) ? maxScroll : 0;
}

// One line per key press inside the News & Converter screen, naming the rung the ladder is on. The
// ladder is three states deep and two of them are indistinguishable on a screenshot (a focused box and
// a scrolling box look the same until you press something), so without this the only way to check that
// Up really hands over to the box and X really enters the scroll is to watch a person use it. It also
// records a clamped scroll, which is what proves the box stops at the last line.
static void LogNewsState(int focus, int scroll, int button)
{
	Aurora::Utils::Logger::Instance()->LogMessage("news: focus=%d (0=buttons 1=box 2=scrolling) scroll=%d button=%d\n",
		focus, scroll, button);
}

short StateMenu::sPendingMenuState = -1;
bool StateMenu::sReturnToOptions = false;

void StateMenu::SetPendingMenuState(short state)
{
    sPendingMenuState = state;
    sReturnToOptions = true;
}

void StateMenu::ReturnFromHelpSubpage(StateManager* sManager)
{
    menuState = 0;
    selectPos = 2; // Help & Options on the title list
    if(sReturnToOptions)
    {
        sReturnToOptions = false;
        StateOptions* stateOptions = new StateOptions();
        stateOptions->Init();
        sManager->PushState(stateOptions);
    }
}

StateMenu::StateMenu()
{

}

StateMenu::~StateMenu()
{

}

void StateMenu::Init()
{
    newW_width = 0;
    newW_height = 0;
    newW_length = 0;

    newW_gameMode = SURVIVAL;
    newW_deleteCaves = true;
    conversionStage = 0;
    errorType = 0;

    converterPos = 0;
    schematicExists = false;

    lol = "";


    mainStatistics.blockPlaced = 0;
    mainStatistics.blockDestroyed = 0;
    mainStatistics.daysInGame = 0;
    mainStatistics.minutesPlayed = 0;
    mainStatistics.itemsCrafted = 0;
    mainStatistics.itemsSmelted = 0;
    mainStatistics.jumps = 0;
    mainStatistics.dies = 0;
    mainStatistics.foodEaten = 0;
    mainStatistics.badlyFalls = 0;
    mainStatistics.blocksWalked = 0;
    mainStatistics.treesGrowned = 0;
    mainStatistics.cropsGrowned = 0;
    mainStatistics.soilPlowed = 0;
    mainStatistics.timeInAir = 0;
    mainStatistics.timeInWater = 0;
    mainStatistics.damageRecieved = 0;
    // end

    mainOptions.detailedSky = 1;
    mainOptions.smoothLighting = true;
    mainOptions.sounds = 1;
    mainOptions.music = 1;
    mainOptions.fogRendering = 1;
    mainOptions.fastRendering = false;
    mainOptions.mipMapTexturing = false;
    mainOptions.autoJump = 0;
    mainOptions.fov = 65;
    mainOptions.freezeDayTime = 0;
    mainOptions.worldBlockAnimation = 1;
    mainOptions.particles = 0;
    mainOptions.difficult = 2; // normal
    mainOptions.horizontalViewDistance = 6;
    mainOptions.verticalViewDistance = 2;
    mainOptions.guiDrawing = 1;



    //set render manager instance
    mRender = RenderManager::InstancePtr();
    mSystemMgr = SystemManager::Instance();
    mSoundMgr = SoundManager::Instance();

    logoSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Logo),0,0,256,64);
    logoSprite->Scale(1.5f,1.5f);
    logoSprite->SetPosition(240,50);

    // Flat background sprite kept only so Enter/Exit still allocate/free symmetrically; the menu
    // draws the cubemap (or dirt) instead.
    backgroundSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Dirt),0,0,32,32);
    panoramaYaw = MenuChrome::PanoramaYaw();

    rectFilledSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Rectangles),0,0,230,37);
    rectFilledSprite->SetPosition(240,150);
    rectFilledSprite->Scale(2,2);

    rectEmptySprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Rectangles),0,37,230,37);
    rectEmptySprite->SetPosition(240,150);
    rectEmptySprite->Scale(2,2);

    buttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,0,95,12); // stand
    buttonSprite->SetPosition(240,150);
    buttonSprite->Scale(2,2);

    sbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,12,95,12); // stand selected
    sbuttonSprite->SetPosition(240,150);
    sbuttonSprite->Scale(2,2);

    nbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,24,95,12); // dark
    nbuttonSprite->SetPosition(240,150);
    nbuttonSprite->Scale(2,2);

    // small buttons
    buttonSmallSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,0,95,12); // stand
    buttonSmallSprite->SetPosition(240,150);
    buttonSmallSprite->Scale(0.45f,1.0f);
    buttonSmallSprite->Scale(2,2);

    sbuttonSmallSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,12,95,12); // stand selected
    sbuttonSmallSprite->SetPosition(240,150);
    sbuttonSmallSprite->Scale(0.45f,1.0f);
    sbuttonSmallSprite->Scale(2,2);

    nbuttonSmallSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,24,95,12); // dark
    nbuttonSmallSprite->SetPosition(240,150);
    nbuttonSmallSprite->Scale(0.45f,1.0f);
    nbuttonSmallSprite->Scale(2,2);

    mbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,36,95,12); // gray
    mbuttonSprite->SetPosition(240,150);
    mbuttonSprite->Scale(2,2);

    smbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,48,95,12); // gray selected
    smbuttonSprite->SetPosition(240,150);
    smbuttonSprite->Scale(2,2);

    backSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Dirt),0,0,32,32);
    backSprite->Scale(2,2);

    lamecraftSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::lameCraft),0,0,320,90);
    lamecraftSprite->SetPosition(240,50);
    lamecraftSprite->Scale(1,1);

    blackBackground = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),87,60,8,8);
    blackBackground->SetPosition(240,116);
    blackBackground->Scale(60,22);

    achievementBgSprite = NULL;
    achievementIconSprite = NULL;
    {
        int achBg = TextureHelper::Instance()->GetTexture(TextureHelper::AchievementBg);
        if(achBg >= 0)
        {
            // Upper window of the LCE achievement sheet; scaled to sit under the list.
            achievementBgSprite = new Sprite(achBg, 0, 0, 256, 202);
            achievementBgSprite->SetPosition(240, 118);
            // ~294x192 — fills the list area without covering the whole screen.
            achievementBgSprite->Scale(1.15f, 0.95f);
        }
        int achIcons = TextureHelper::Instance()->GetTexture(TextureHelper::AchievementIcons);
        if(achIcons >= 0)
        {
            // Unused by the list, which draws cells straight off the sheet; kept in step with
            // make-achievement-icons.py's 32px cell so it cannot mislead a later change.
            achievementIconSprite = new Sprite(achIcons, 0, 0, 32, 32);
            achievementIconSprite->Scale(1.0f, 1.0f);
        }
    }

    // The changelog's d-pad hints. Two 16x16 cells of title/dpad.png: up at (0,0), down at (16,0).
    // Native scale, because a hint at 2x would shout louder than the changelog it is annotating.
    //
    // The number is checked before the sprite is built, not after: Sprite's constructor indexes
    // TextureManager::Images[number], and a texture the chosen pack does not provide comes back as -1,
    // so building one anyway reads Images[-1] and faults. A pack without the art therefore loses the
    // hint instead of the session -- the box still scrolls, and only the picture is missing.
    int dpadNumber = TextureHelper::Instance()->GetTexture(TextureHelper::dpadTexture);
    dpadUpSprite = NULL;
    dpadDownSprite = NULL;
    if(dpadNumber >= 0)
    {
        dpadUpSprite = new Sprite(dpadNumber,0,0,16,16);
        dpadUpSprite->SetPosition(458,44);
        dpadUpSprite->Scale(1,1);

        dpadDownSprite = new Sprite(dpadNumber,16,0,16,16);
        dpadDownSprite->SetPosition(458,188);
        dpadDownSprite->Scale(1,1);
    }

    selectPos = 0;
    achievementPos = 0;
    achievementScroll = 0;

    //load save info
    BootTrace::Stage("StateMenu::Init reading Save/ and texture packs");
    ScanSaveFiles("Save/");
    ScanTexturePacks("Assets/Textures/");
    BootTrace::Stage("StateMenu::Init content scanned");

    menuState = -1;
    skinPos = 0;
    skinStart = 0;
    skinReturnState = 0;
    skinSpin = 0.45f;
    skinFocus = 0;
    skinTab = 0;
    skinMessage = "";
    skinBrowsePos = 0;
    skinBrowseStart = 0;
    loadSelectPos = 0;
    loadSavePos = 0;
    aboutPos = 0;
    aboutFocus = 0;
    newsScroll = 0;

    newWorldName = "New World";
    newWorldNamestr = "";
    newWorldSeed = "";

    size_f = 0.347f;

    //for map generation
    makeTrees = true;
    makeWater = true;
    makeCaves = true;

    terrainBuilder = 0;
    worldType = 0; // Old
    gameMode = SURVIVAL;
    seed_1 = 0;

    SplashNumber = rand() % 6;
    splashSize = 0.0f;

    saveSubmenu = false;
    saveSubMenuSelect = 2;
    generateSelectPose = 0;

    newWorldNamestr = newWorldName.c_str();
    currentVersion = 140;

    //input helper
    BootTrace::Stage("StateMenu::Init input helper");
    InputHelper::Instance()->Init();
    InputHelper::Instance()->Load();

	animationscreen = 1;
	fontcoloroption = 0;
	fontcolor = 0;
	srand(time(0));

    tpCurrent = 0;
	tpMax = 0;
	tpEnd = 0;
	tpStart = 0;
	tpPos = 0;
	tpSelectPos = 0;
	//timex = 2400;

	for(int i = 0; i <= 31; i++)
	{
	    worldName[i] = ' ';
	}
}

void StateMenu::Enter()
{
    BootTrace::Stage("StateMenu::Enter");
    mRender->SetOrtho(0,0,0,0,0,0);
    selectPos = 0;
}

void StateMenu::CleanUp()
{
    delete logoSprite;
    delete buttonSprite;
    delete sbuttonSprite;
    delete nbuttonSprite;
    delete mbuttonSprite;
    delete smbuttonSprite;
    delete backSprite;
    delete lamecraftSprite;

    delete buttonSmallSprite;
    delete sbuttonSmallSprite;
    delete nbuttonSmallSprite;

    delete backgroundSprite;
    delete blackBackground;
    delete achievementBgSprite;
    delete achievementIconSprite;
    delete dpadUpSprite;
    delete dpadDownSprite;
	/*delete screen1Sprite;
	delete screen2Sprite;
	delete screen3Sprite;
	delete screen4Sprite;*/
}

void StateMenu::Pause()
{

}

void StateMenu::Resume()
{
    // A world was Pushed over this state and freed the title-screen art while it ran; this is the
    // point where it comes back. Resume (not Init) because the menu is paused, never destroyed, so
    // its sprites and their cached texture numbers are the ones built at boot.
    Aurora::Utils::Logger::Instance()->LogMessage(
        "menu resume before reload: totalFreeKB=%u maxFreeKB=%u\n",
        (unsigned)(sceKernelTotalFreeMemSize() / 1024),
        (unsigned)(sceKernelMaxFreeMemSize() / 1024));
    TextureHelper::Instance()->EnsureMenuTextures();
    Aurora::Utils::Logger::Instance()->LogMessage(
        "menu resume after reload: totalFreeKB=%u maxFreeKB=%u\n",
        (unsigned)(sceKernelTotalFreeMemSize() / 1024),
        (unsigned)(sceKernelMaxFreeMemSize() / 1024));
    TextureManager::Instance()->InvalidateCurrentTexture();
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);

    if(sPendingMenuState >= 0)
    {
        menuState = sPendingMenuState;
        sPendingMenuState = -1;
        if(menuState == 3)
        {
            aboutPos = 0;
            aboutFocus = 0;
            newsScroll = 0;
        }
        else if(menuState == 6)
        {
            converterPos = 0;
            schematicExists = fileExists("Converter/world.schematic");
            ScanSaveFiles("Save/");
        }
        else if(menuState == 4)
        {
            achievementPos = 0;
            achievementScroll = 0;
            Achievements::Load();
        }
    }
    else
{
    menuState = 0;
    }
    loadSelectPos = 0;
    loadSavePos = 0;
    mRender->SetOrtho(0,0,0,0,0,0);
}

void StateMenu::FinishTextField()
{
    if(field==WorldName)
    {
        newWorldName=keyboard.text;
        newWorldNamestr=newWorldName;
    }
    else if(field==WorldSeed)
    {
        newWorldSeed=keyboard.text;
        seed_1=newWorldSeed.empty() ? 0 : hash(newWorldSeed.c_str(),0);
    }
    else if((unsigned)loadSavePos<saveFilesList.size() && !keyboard.text.empty())
    {
        // Preserve the version, game mode, lock flag and any trailing data.
        char name[50]={0};
        strncpy(name,keyboard.text.c_str(),sizeof(name)-1);
        FILE* file=fopen(SaveIoPath(saveFilesList[loadSavePos].fileName),"r+b");
        if(!file) return;
        const long offset=sizeof(int)+sizeof(char)+sizeof(bool);
        bool written=fseek(file,offset,SEEK_SET)==0 && fwrite(name,1,sizeof(name),file)==sizeof(name);
        if(fclose(file)==0 && written) ScanSaveFiles("Save/");
    }
}

void StateMenu::HandleEvents(StateManager* sManager)
{	
    //update input
    mSystemMgr->InputUpdate();
    if(keyboard.active)
    {
        if(keyboard.poll(mSystemMgr)==CompactKeyboard::Accepted) FinishTextField();
        return;
    }

    switch(menuState)
    {
	case -2:// Multiplayer menu
    {
		
        //up, down
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            selectPos--;
            if(selectPos < 0)
                selectPos = 3;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            selectPos++;
            if(selectPos > 3)
                selectPos = 0;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            selectPos = 0;
            menuState = 12;

            SplashNumber = rand() % 6;
			mSoundMgr->PlayMenuSound2();
        }
		if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
			NetworkManager::Instance()->ShutDownConnection();
            if(selectPos == 0)//play state
            {
                ScanSaveFiles("Save/");

                loadSavePos = 0;
                loadSaveStart = 0;
                loadSaveEnd = saveFilesList.size();
                loadSaveMax = kWorldListRows;
                if(loadSaveMax > loadSaveEnd)
                loadSaveMax = loadSaveEnd;

                menuState = 1;
                if(saveFilesList.empty() == false)
                {
                    loadSelectPos = 0;
                }
                else
                {
                    loadSelectPos = 3;
                }
            }
		}
		if(mSystemMgr->KeyPressed(PSP_CTRL_LTRIGGER))
        {
			NetworkManager::Instance()->ShutDownConnection();
            if(selectPos == 0)//play state
            {
                ScanSaveFiles("Save/");

                loadSavePos = 0;
                loadSaveStart = 0;
                loadSaveEnd = saveFilesList.size();
                loadSaveMax = kWorldListRows;
                if(loadSaveMax > loadSaveEnd)
                loadSaveMax = loadSaveEnd;

                menuState = 1;
                if(saveFilesList.empty() == false)
                {
                    loadSelectPos = 0;
                }
                else
                {
                    loadSelectPos = 3;
                }
            }
		}
    }
    case  -1://main menu
    {
        /*//if triangle button pressed the exit
        if(mSystemMgr->KeyPressed(PSP_CTRL_START))
        {
            //running = false;
            sManager->Quit();
        }
        //up, down

		/*if(menuState == -1)
        {
            if (animationscreen == 1)
            {
                timex < 15000 ? timex+= 2 : animationscreen = 2;
            }
            else
            {
                timex > 2450 ? timex-= 2 : animationscreen = 1;
            }
        }*/
		NetworkManager::Instance()->ShutDownConnection();
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            selectPos--;
            if(selectPos < 0)
                selectPos = 4;
            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            selectPos++;
            if(selectPos > 4)
                selectPos = 0;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(selectPos == 0)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 1)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 2)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 3)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 4)
            {
				mSoundMgr->PlayMenuSound2();
            }
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(selectPos == 0)//play state
            {
                ScanSaveFiles("Save/");

                loadSavePos = 0;
                loadSaveStart = 0;
                loadSaveEnd = saveFilesList.size();
                loadSaveMax = kWorldListRows;
                if(loadSaveMax > loadSaveEnd)
                loadSaveMax = loadSaveEnd;

                menuState = 1;
                if(saveFilesList.empty() == false)
                {
                    loadSelectPos = 0;
                }
                else
                {
                    loadSelectPos = 3;
                }
            }
            if(selectPos == 1)
            {
                //achievements
                achievementPos = 0;
                achievementScroll = 0;
                Achievements::Load();
                menuState = 4;
            }
            if(selectPos == 2)
            {
                //help & options
                StateOptions *stateOptions = new StateOptions();
                stateOptions->Init();
                sManager->PushState(stateOptions);
            }
            if(selectPos == 3)
            {
                //textures
                OpenTexturePacks();
            }
            if(selectPos == 4)
            {
                ScanSkins();
                skinPos = 0;
                skinStart = 0;
                const char* current = TextureHelper::Instance()->PlayerSkinName();
                for(int i = 0; i < (int)skinList.size(); i++)
                {
                    if(skinList[i] == current)
                        skinPos = i;
                }
                skinStart = 0;
                skinFocus = 0;
                skinTab = 0;
                skinSpin = 0.45f;
                skinMessage = "";
                skinReturnState = menuState;
                menuState = 13;
            }
        }
    }
    break;
	case  0://main menu
    {
        /*//if triangle button pressed the exit
        if(mSystemMgr->KeyPressed(PSP_CTRL_START))
        {
            //running = false;
            sManager->Quit();
        }*/

		/*if(menuState == 0)
        {
            if (animationscreen == 1)
            {
                timex < 15000 ? timex+= 2 : animationscreen = 2;
            }
            else
            {
                timex > 2450 ? timex-= 2 : animationscreen = 1;
            }
        }*/

        //up, down
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            selectPos--;
            if(selectPos < 0)
                selectPos = 4;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            selectPos++;
            if(selectPos > 4)
                selectPos = 0;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(selectPos == 0)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 1)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 2)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 3)
            {
				mSoundMgr->PlayMenuSound2();
            }
			if(selectPos == 4)
            {
				mSoundMgr->PlayMenuSound2();
            }
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(selectPos == 0)//play state
            {
                ScanSaveFiles("Save/");

                loadSavePos = 0;
                loadSaveStart = 0;
                loadSaveEnd = saveFilesList.size();
                loadSaveMax = kWorldListRows;
                if(loadSaveMax > loadSaveEnd)
                loadSaveMax = loadSaveEnd;

                menuState = 1;
                if(saveFilesList.empty() == false)
                {
                    loadSelectPos = 0;
                }
                else
                {
                    loadSelectPos = 3;
                }
            }
            if(selectPos == 1)
            {
                //achievements
                achievementPos = 0;
                achievementScroll = 0;
                Achievements::Load();
                menuState = 4;
            }
            if(selectPos == 2)
            {
                //help & options
                StateOptions *stateOptions = new StateOptions();
                stateOptions->Init();
                sManager->PushState(stateOptions);
            }
            if(selectPos == 3)
            {
                //textures
                OpenTexturePacks();
            }
            if(selectPos == 4)
            {
                ScanSkins();
                skinPos = 0;
                skinStart = 0;
                const char* current = TextureHelper::Instance()->PlayerSkinName();
                for(int i = 0; i < (int)skinList.size(); i++)
                {
                    if(skinList[i] == current)
                        skinPos = i;
                }
                skinStart = 0;
                skinFocus = 0;
                skinTab = 0;
                skinSpin = 0.45f;
                skinMessage = "";
                skinReturnState = menuState;
                menuState = 13;
            }
        }
    }
    break;
    case 4://achievements
    {
        const int count = Achievements::EntryCount();
        const int visible = 5;

            if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
            {
            achievementPos--;
            if(achievementPos < 0)
                achievementPos = count - 1;
            if(achievementPos >= achievementScroll + visible)
                achievementScroll = achievementPos - visible + 1;
            if(achievementPos < achievementScroll)
                achievementScroll = achievementPos;
                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
            {
            achievementPos++;
            if(achievementPos >= count)
            {
                achievementPos = 0;
                achievementScroll = 0;
            }
            else if(achievementPos >= achievementScroll + visible)
            {
                achievementScroll = achievementPos - visible + 1;
            }
                mSoundMgr->PlayMenuSound();
            }

        // One clamp for both directions, so the list can never scroll past its last page
        // (which used to leave the focused row drawn below the window) nor above its first.
        const int maxAchievementScroll = (count > visible) ? count - visible : 0;
        if(achievementScroll > maxAchievementScroll)
            achievementScroll = maxAchievementScroll;
        if(achievementScroll < 0)
            achievementScroll = 0;

        if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            menuState = 0;
            selectPos = 1;
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
            {
            menuState = 0;
            selectPos = 1;
            mSoundMgr->PlayMenuSound2();
        }
    }
    break;
    case 13://skins
    {
        const int columns = 4;
        const int rows = 3;
        int count = (int)skinList.size();

        // The preview is no longer a focus stop. It used to be skinFocus == 1, reachable only by
        // pressing Right off the last tile of a row, and it swallowed the D-pad -- so "Right at
        // the end of a row" silently stopped moving the cursor and nothing on screen said why.
        // The figure now turns from any state instead: analog nub plus the shoulder buttons.
        float stickX = 0.0f;
        float stickY = 0.0f;
        mSystemMgr->GetAnalogDeadzone(0.25f, stickX, stickY);
        skinSpin += stickX * 0.08f;
        if(mSystemMgr->KeyHold(PSP_CTRL_LTRIGGER))
            skinSpin -= 0.06f;
        if(mSystemMgr->KeyHold(PSP_CTRL_RTRIGGER))
            skinSpin += 0.06f;
        while(skinSpin > 2.0f * PI)
            skinSpin -= 2.0f * PI;
        while(skinSpin < 0.0f)
            skinSpin += 2.0f * PI;

        // Equip whatever the grid cursor is on. Shared by Cross on a tile and the Equip button,
        // so the two can never disagree about what "the selected skin" means.
        auto equipSelected = [&]()
        {
            if(skinPos < 0 || skinPos >= count)
                return;
            const std::string& picked = skinList[skinPos];
            const char* file = (picked == "Steve") ? "Steve" : picked.c_str();
            if(TextureHelper::Instance()->SetPlayerSkin(file))
                skinMessage = "";
            else
                skinMessage = "Not a 64x32 or 64x64 skin";
        };

        if(skinFocus == 1)
        {
            // Footer row: Left/Right choose between Equip and Import, Cross runs the one that is
            // lit, Up/Down go back to the grid. skinTab is which button, not which side tab any
            // more -- that is why Cross on "Import" used to equip nothing and import nothing.
            if(mSystemMgr->KeyPressed(PSP_CTRL_LEFT) || mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
            {
                skinTab = (skinTab == 0) ? 1 : 0;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_UP) || mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
            {
                skinFocus = 0;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
            {
                if(skinTab == 1)
                {
                    mSoundMgr->PlayMenuSound2();
                    OpenSkinImport();
                }
                else if(count > 0)
                {
                    mSoundMgr->PlayMenuSound2();
                    equipSelected();
                }
            }
            else if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
            {
                menuState = skinReturnState;
                mSoundMgr->PlayMenuSound();
            }
        }
        else
        {
            // Grid: the cursor stays in the grid and is clamped at every edge, so a direction
            // always does the same thing. Down from the last row is the one move that leaves,
            // and it lands on the footer button nearest the cursor's own half of the column.
            int col = (count > 0) ? (skinPos % columns) : 0;
            if(mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
            {
                if(col > 0)
                    skinPos--;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
            {
                if(col + 1 < columns && skinPos + 1 < count)
                    skinPos++;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
            {
                if(skinPos - columns >= 0)
                {
                    skinPos -= columns;
                    mSoundMgr->PlayMenuSound();
                }
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
            {
                // A short final row has no tile directly below, so step to the nearest one that
                // exists rather than to the last skin in the list (which used to teleport the
                // cursor across the grid).
                if(skinPos + columns < count)
                    skinPos += columns;
                else if(skinPos / columns < (count - 1) / columns)
                    skinPos = count - 1;
        else
        {
                    skinFocus = 1;
                    skinTab = (col >= columns / 2) ? 1 : 0;
                }
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_SQUARE))
            {
                OpenSkinImport();
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
				{
					mSoundMgr->PlayMenuSound2();
                equipSelected();
				}
            else if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
				{
                menuState = skinReturnState;
                mSoundMgr->PlayMenuSound();
				}
        }

        if(count > 0)
				{
            if(skinPos < 0)
                skinPos = 0;
            if(skinPos >= count)
                skinPos = count - 1;
				}
        int row = (count > 0) ? (skinPos / columns) : 0;
        if(row < skinStart)
            skinStart = row;
        if(row >= skinStart + rows)
            skinStart = row - rows + 1;
			}
    break;
    case 14://import a skin from the memory stick
    {
        int count = (int)skinBrowseNames.size();
            if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
            {
            if(skinBrowsePos > 0)
                {
                skinBrowsePos--;
                if(skinBrowsePos < skinBrowseStart)
                    skinBrowseStart = skinBrowsePos;
                    mSoundMgr->PlayMenuSound();
                }
        }
        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            if(skinBrowsePos + 1 < count)
            {
                skinBrowsePos++;
                if(skinBrowsePos >= skinBrowseStart + 5)
                    skinBrowseStart = skinBrowsePos - 4;
                    mSoundMgr->PlayMenuSound();
                }
            }
        if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            if(skinBrowsePath == "ms0:/" || skinBrowsePath == "ef0:/")
            {
                // Back to the grid, not to whichever footer button opened the import, so the
                // cursor is where the D-pad expects it.
                menuState = 13;
                skinFocus = 0;
                skinTab = 0;
            }
            else
            {
                std::string path = skinBrowsePath;
                if(path.size() > 1 && path[path.size() - 1] == '/')
                    path.erase(path.size() - 1);
                size_t slash = path.find_last_of('/');
                if(slash == std::string::npos || slash < 4)
                    skinBrowsePath = "ms0:/";
                else
                    skinBrowsePath = path.substr(0, slash + 1);
                ScanSkinImport();
            }
            mSoundMgr->PlayMenuSound();
        }
        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(skinBrowsePos >= 0 && skinBrowsePos < count)
            {
                if(skinBrowseDir[skinBrowsePos])
                {
                    skinBrowsePath += skinBrowseNames[skinBrowsePos];
                    skinBrowsePath += "/";
                    ScanSkinImport();
                        mSoundMgr->PlayMenuSound();
                }
                else
                {
                    ImportHighlightedSkin();
                    mSoundMgr->PlayMenuSound2();
                }
            }
        }
    }
                        break;
    case 15://import a texture pack from the memory stick
    {
        int count = (int)skinBrowseNames.size();
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            if(skinBrowsePos > 0)
            {
                skinBrowsePos--;
                if(skinBrowsePos < skinBrowseStart)
                    skinBrowseStart = skinBrowsePos;
                        mSoundMgr->PlayMenuSound();
                    }
                }
        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
            {
            if(skinBrowsePos + 1 < count)
                {
                skinBrowsePos++;
                if(skinBrowsePos >= skinBrowseStart + 5)
                    skinBrowseStart = skinBrowsePos - 4;
                    mSoundMgr->PlayMenuSound();
            }
        }
        if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            if(skinBrowsePath == "ms0:/" || skinBrowsePath == "ef0:/")
            {
                // Back to the pack list with Import still lit, where the player came from.
                menuState = 11;
                tpSelectPos = 1;
            }
            else
            {
                std::string path = skinBrowsePath;
                if(path.size() > 1 && path[path.size() - 1] == '/')
                    path.erase(path.size() - 1);
                size_t slash = path.find_last_of('/');
                if(slash == std::string::npos || slash < 4)
                    skinBrowsePath = "ms0:/";
                else
                    skinBrowsePath = path.substr(0, slash + 1);
                skinMessage.clear();
                ScanPackImport();
            }
            mSoundMgr->PlayMenuSound();
        }
        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(skinBrowsePos >= 0 && skinBrowsePos < count)
            {
                if(skinBrowseDir[skinBrowsePos] == 2)
                {
                    // A folder with terrain.png in it is a pack: Cross installs it.
                    mSoundMgr->PlayMenuSound2();
                    ImportHighlightedPack();
                }
                else
                {
                    skinBrowsePath += skinBrowseNames[skinBrowsePos];
                    skinBrowsePath += "/";
                    skinMessage.clear();
                    ScanPackImport();
                    mSoundMgr->PlayMenuSound();
                }
            }
        }
    }
    break;
    case 1: //select world
    {
        if(saveSubmenu)
        {
            if(mSystemMgr->KeyPressed(PSP_CTRL_UP) || mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
            {
                saveSubMenuSelect--;
                if(saveSubMenuSelect < 1)
                    saveSubMenuSelect = 2;

                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN) || mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
            {
                saveSubMenuSelect++;
                if(saveSubMenuSelect > 2)
                    saveSubMenuSelect = 1;

                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
            {
                saveSubmenu = false;
                saveSubMenuSelect = 2;
                mSoundMgr->PlayMenuSound3();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
            {
                if(saveSubMenuSelect == 1)//remove file
                {
                    //remove file
                    if(saveFilesList.size() > 0)
                    {
                        if(saveFilesList[loadSavePos].compression)
                        {
                            //remove normal file
                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName));

                            //remove the streamed chunk folder Save/worldN.lmsd
                            CraftWorld::RemoveChunkDir(saveFilesList[loadSavePos].fileName);

                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName + "t"));

                            //remove compressed one
                            saveFilesList[loadSavePos].fileName += "c";
                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName));

                        }
                        else
                        {
                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName));
                        }

                        ScanSaveFiles("Save/");

                        loadSavePos = 0;
                        loadSaveStart = 0;
                        loadSaveEnd = saveFilesList.size();
                        loadSaveMax = kWorldListRows;
                        if(loadSaveMax > loadSaveEnd)
                            loadSaveMax = loadSaveEnd;

                        saveSubmenu = false;
                        saveSubMenuSelect = 2;

                        // Focus lands on the first world, or on "Create New World" when none are left.
                        loadSelectPos = saveFilesList.empty() ? 3 : 0;
                    }
                }
                if(saveSubMenuSelect == 2)//return
                {
                    saveSubMenuSelect = 2;
                    saveSubmenu = false;
                }
            }
                    }
                    else
                    {
            // One list. Row 0 is "Create New World", rows 1.. are the saves, so there is no longer a
            // second set of buttons to hop to: Up/Down walk the list, L/R page it, and the actions
            // are Cross (open the row), Square (rename), Triangle (delete) and Circle (back), shown
            // in the legend under the list. The old page had five buttons, a world picker that only
            // went forward (L), and a Multiplayer shortcut on R that went to a screen that does not
            // work yet.
            const int worldCount = (int)saveFilesList.size();
            const int rowCount = worldCount + 1;
            const int visibleRows = 4;
            int row = (loadSelectPos == 3 || worldCount == 0) ? 0 : loadSavePos + 1;
            if(row > worldCount)
                row = worldCount;

            if(mSystemMgr->KeyPressed(PSP_CTRL_UP) && row > 0)
            {
                row--;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN) && row < worldCount)
            {
                row++;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_LTRIGGER) && row > 0)
            {
                row -= visibleRows;
                if(row < 0)
                    row = 0;
                mSoundMgr->PlayMenuSound();
            }
            if(mSystemMgr->KeyPressed(PSP_CTRL_RTRIGGER) && row < worldCount)
            {
                row += visibleRows;
                if(row > worldCount)
                    row = worldCount;
                mSoundMgr->PlayMenuSound();
            }

            loadSelectPos = (row == 0) ? 3 : 0;
            if(row > 0)
                loadSavePos = row - 1;

            // The window follows the cursor and never shows empty rows below the last one.
            if(row < loadSaveStart)
                loadSaveStart = row;
            if(row >= loadSaveStart + visibleRows)
                loadSaveStart = row - visibleRows + 1;
            if(loadSaveStart > rowCount - visibleRows)
                loadSaveStart = rowCount - visibleRows;
            if(loadSaveStart < 0)
                loadSaveStart = 0;

            if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
            {
                menuState = 0;
				mSoundMgr->PlayMenuSound3();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
            {
                if(row == 0)//create new world
                {
                    mSoundMgr->PlayMenuSound2();
                    generateSelectPose = 0;
                    menuState = 5;

                    makeTrees = true;
                    makeWater = true;
                    makeCaves = true;
                    terrainBuilder = 0;
                    worldType = 0;

                    newWorldName = "New World";
                    newWorldSeed = ""; seed_1=0;
                }
                else//play selected world
                {
                    mSoundMgr->PlayMenuSound2();
                        if(saveFilesList[loadSavePos].locked == false)
                        {
                            if(saveFilesList[loadSavePos].worldGameMode == SURVIVAL || saveFilesList[loadSavePos].worldGameMode == HARDCORE)
                            {
                                StatePlay *statePlay = new StatePlay();
                                statePlay->LoadMap(saveFilesList[loadSavePos].fileName,saveFilesList[loadSavePos].compression);
                                statePlay->InitCamera();
                                sManager->PushState(statePlay);
                            }
                            else
                            {
                                StatePlayCreative *statePlay = new StatePlayCreative();
                                statePlay->LoadMap(saveFilesList[loadSavePos].fileName,saveFilesList[loadSavePos].compression);
                                statePlay->InitCamera();
                                sManager->PushState(statePlay);
                            }
                        }
                    }
                }

            if(row > 0 && mSystemMgr->KeyPressed(PSP_CTRL_SQUARE))//rename world
                {
                    field=Rename;
                    keyboard.begin(saveFilesList[loadSavePos].worldName,49);
                    return;
                }

            if(row > 0 && mSystemMgr->KeyPressed(PSP_CTRL_TRIANGLE))//delete world
                    {
                        saveSubmenu = true;
                        saveSubMenuSelect = 2;
						mSoundMgr->PlayMenuSound2();
            }
        }
    }
    break;
    case 3://about
    {
        // A three-rung ladder, the same shape the launcher's own changelog uses:
        //   buttons  --Up-->  box selected  --X-->  scrolling
        //      ^                  |                    |
        //      +------ Down ------+------- O ---------+
        //
        // Up and Down still move between the two buttons; one more Up past the topmost leaves the
        // buttons for the box above them. The scroll step is its own rung rather than something Up
        // and Down do while standing on the box, and that separation is deliberate: if the same keys
        // both stepped between rungs and scrolled the text, the changelog would slide every time the
        // cursor left the box, and the only way back down to the buttons would be to scroll the whole
        // thing to the bottom first.
        if(aboutFocus == 2)
    {
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
                if(newsScroll > 0)
                    newsScroll--;
                LogNewsState(aboutFocus, newsScroll, aboutPos);
            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
                if(newsScroll < NewsMaxScroll())
                    newsScroll++;
                LogNewsState(aboutFocus, newsScroll, aboutPos);
                mSoundMgr->PlayMenuSound();
            }

            // O leaves the scroll step and puts the box back to merely selected, so the changelog
            // stays where it was scrolled to.
            if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
            {
                aboutFocus = 1;
                LogNewsState(aboutFocus, newsScroll, aboutPos);
            mSoundMgr->PlayMenuSound();
            }
            break;
        }

        if(aboutFocus == 1)
        {
        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
                aboutFocus = 2;
                LogNewsState(aboutFocus, newsScroll, aboutPos);
                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
            {
                aboutFocus = 0;
                LogNewsState(aboutFocus, newsScroll, aboutPos);
                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
            {
                aboutFocus = 0;
                LogNewsState(aboutFocus, newsScroll, aboutPos);
                mSoundMgr->PlayMenuSound();
            }
            break;
        }

        // aboutFocus 0: single Done button (Converter lives under Help & Options).
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            aboutFocus = 1;
            LogNewsState(aboutFocus, newsScroll, aboutPos);
            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS) || mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            ReturnFromHelpSubpage(sManager);
			mSoundMgr->PlayMenuSound();
        }
    }
    break;
    case 5://parametric terrain
    {

        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            mSoundMgr->PlayMenuSound();

            if (generateSelectPose == 0)
            {
                generateSelectPose = 4;
                return;
            }

            generateSelectPose--;
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            mSoundMgr->PlayMenuSound();
            if (generateSelectPose == 4)
            {
                generateSelectPose = 0;
                return;
            }
            generateSelectPose++;

        }

        // Left/Right step the two option rows both ways. Cross still steps forward.
        if(generateSelectPose == 2 &&
           (mSystemMgr->KeyPressed(PSP_CTRL_LEFT) || mSystemMgr->KeyPressed(PSP_CTRL_RIGHT)))
        {
            gameMode += mSystemMgr->KeyPressed(PSP_CTRL_RIGHT) ? 1 : -1;
            if(gameMode > 2) gameMode = 0;
            if(gameMode < 0) gameMode = 2;
            mSoundMgr->PlayMenuSound();
        }
        if(generateSelectPose == 3 &&
           (mSystemMgr->KeyPressed(PSP_CTRL_LEFT) || mSystemMgr->KeyPressed(PSP_CTRL_RIGHT)))
        {
            // Standard and Superflat. The single-biome types are gone from this screen.
            worldType = (worldType == 0) ? 1 : 0;
            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            ScanSaveFiles("Save/");

            menuState = 1;
            loadSavePos = 0;
            loadSaveStart = 0;
            loadSaveEnd = saveFilesList.size();
            loadSaveMax = kWorldListRows;
            if(loadSaveMax > loadSaveEnd)
            loadSaveMax = loadSaveEnd;

            menuState = 1;

            loadSelectPos = 3;
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(generateSelectPose == 0)
            {
                field=WorldName;
                keyboard.begin(newWorldName,14);
                return;
            }
            if(generateSelectPose == 1)
            {
                field=WorldSeed;
                keyboard.begin(newWorldSeed,14,true);
                return;
            }

            if(generateSelectPose == 2)
            {
                gameMode += 1;
                if (gameMode == 3)
                {
                    gameMode = 0;
                }
            }

            if(generateSelectPose == 3)
            {
                // Standard (0) and Superflat (1). Older single-biome numbers still load a world that
                // was saved with one; this screen just no longer offers them. The Nether is not a
                // world you create either.
                worldType = (worldType == 0) ? 1 : 0;
            }

            if(generateSelectPose == 4)
            {
                //terrainBuilder = 2;
                if(gameMode == 0 || gameMode == 2)
                {
                    StatePlay *statePlay = new StatePlay();
                    statePlay->InitParametric(makeTrees,makeWater,makeCaves,seed_1,worldType,gameMode);
                    statePlay->InitCamera();
                    statePlay->SetWorldAndSaveName(newWorldName,nextSaveFileName);
                    sManager->PushState(statePlay);
                }
                else
                {
                    StatePlayCreative *statePlay = new StatePlayCreative();
                    statePlay->InitParametric(makeTrees,makeWater,makeCaves,seed_1,worldType,gameMode);
                    statePlay->InitCamera();
                    statePlay->SetWorldAndSaveName(newWorldName,nextSaveFileName);
                    sManager->PushState(statePlay);
                }
                seed_1 = 0;
            }
        }
    }
    break;
    case 6://converter
    {
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            converterPos--;
            if(converterPos < 0)
                converterPos = 2;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            converterPos++;
            if(converterPos > 2)
                converterPos = 0;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(converterPos == 0)
            {
                newW_gameMode == SURVIVAL ? newW_gameMode = CREATIVE : newW_gameMode = SURVIVAL;
            }
            if(converterPos == 1)
            {
                errorType = 0;
                if(schematicExists)
                {
                    char empty;
                    gzFile saveFile;

                    /// (1) FETCH SCHEMATIC WIDTH HEIGHT LENGTH AND TAKING ITS BLOCK IDS
                    saveFile = gzopen("Converter/world.schematic","rb");
                    if(saveFile == 0)
                        return;
                    //compound
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));

                    for(int i = 0; i < 9; i++)
                    {
                        gzread(saveFile, &empty,sizeof(char));
                        lol += empty;
                    }

                    //height
                    gzread(saveFile, &empty,sizeof(char));

                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));

                    for(int i = 0; i < 6; i++)
                    {
                        gzread(saveFile, &empty,sizeof(char));
                        lol += empty;
                    }
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &newW_height,sizeof(char));


                    //length
                    gzread(saveFile, &empty,sizeof(char));

                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));

                    for(int i = 0; i < 6; i++)
                    {
                        gzread(saveFile, &empty,sizeof(char));
                        lol += empty;
                    }
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &newW_length,sizeof(char));


                    //width
                    gzread(saveFile, &empty,sizeof(char));

                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));

                    for(int i = 0; i < 5; i++)
                    {
                        gzread(saveFile, &empty,sizeof(char));
                        lol += empty;
                    }
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &newW_width,sizeof(char));

                    if(newW_height + newW_length + newW_width != 252+112+252)
                    {
                        errorType = 1;
                        return;
                    }

                    //blocks
                    unsigned char* m_Array1;
                    m_Array1 = new unsigned char[252 * 112 * 252];
                    memset(m_Array1, 0, sizeof(unsigned char) * 252 * 252 * 112);

                    char need[6] = {0};
                    bool again = false;
                    for(int i = 0; i < 100000000; i++)
                    {
                        for(int j = 1; j <= 5; j++)
                        {
                            need[j-1] = need[j];
                        }
                        gzread(saveFile, &empty,sizeof(char));
                        need[5] = empty;

                        if(need[0] == 'B' &&
                           need[1] == 'l' &&
                           need[2] == 'o' &&
                           need[3] == 'c' &&
                           need[4] == 'k' &&
                           need[5] == 's')
                        {
                            i = 100000000;
                            break;
                        }

                        if(need[2] == 'D' &&
                           need[3] == 'a' &&
                           need[4] == 't' &&
                           need[5] == 'a')
                        {
                            gzread(saveFile, &empty,sizeof(char));
                            gzread(saveFile, &empty,sizeof(char));
                            gzread(saveFile, &empty,sizeof(char));
                            gzread(saveFile, &empty,sizeof(char));

                            gzread(saveFile, m_Array1,sizeof(unsigned char)*(252 * 112 * 252));

                            again = true;;
                            i = 100000000;
                            break;
                        }
                    }

                    if(again)
                    {
                        memset(m_Array1, 0, sizeof(unsigned char) * 252 * 252 * 112);
                        for(int j = 0; j < 6; j++) //need[6] has 6 bytes
                        {
                            need[j] = '\0';
                        }

                        for(int i = 0; i < 100000000; i++)
                        {
                            for(int j = 1; j <= 5; j++)
                            {
                                need[j-1] = need[j];
                            }
                            gzread(saveFile, &empty,sizeof(char));
                            need[5] = empty;

                            if(need[0] == 'B' &&
                               need[1] == 'l' &&
                               need[2] == 'o' &&
                               need[3] == 'c' &&
                               need[4] == 'k' &&
                               need[5] == 's')
                            {
                                i = 100000000;
                                break;
                            }
                        }
                    }
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));

                    gzread(saveFile, m_Array1,sizeof(unsigned char)*(252 * 112 * 252));

                    gzclose(saveFile);

                    // id converter
                    std::vector <unsigned char> id_map;
                    id_map.push_back(0); //0
                    id_map.push_back(RockBlock::getID());
                    id_map.push_back(GrassBlock::getID());
                    id_map.push_back(DirtBlock::getID());
                    id_map.push_back(CobbleStone::getID());
                    id_map.push_back(OakPlanks::getID());
                    id_map.push_back(OakSapling::getID());
                    id_map.push_back(bedrock::getID());
                    id_map.push_back(WaterBlock::getID());
                    id_map.push_back(WaterBlock::getID());
                    id_map.push_back(Lava::getID());
                    id_map.push_back(Lava::getID());
                    id_map.push_back(SandBlock::getID());
                    id_map.push_back(Gravel::getID());
                    id_map.push_back(GoldBlock::getID());
                    id_map.push_back(IronOre::getID());
                    id_map.push_back(CoalOre::getID());
                    id_map.push_back(WoodBlock::getID());
                    id_map.push_back(LeavesBlock::getID());
                    id_map.push_back(Sponge::getID());
                    id_map.push_back(GlassBlock::getID());
                    id_map.push_back(LapisOre::getID());
                    id_map.push_back(LapisBlock::getID());
                    id_map.push_back(0);
                    id_map.push_back(SandStone::getID());
                    id_map.push_back(NoteBlock::getID());
                    id_map.push_back(0); // bed
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(WhiteWoolBlock::getID()); // 35
                    id_map.push_back(0);
                    id_map.push_back(Flower1::getID());
                    id_map.push_back(Flower2::getID());
                    id_map.push_back(Mooshroom1::getID());
                    id_map.push_back(Mooshroom2::getID());
                    id_map.push_back(GoldBlock::getID());
                    id_map.push_back(bedrock::getID());
                    id_map.push_back(DoubleSlab::getID());
                    id_map.push_back(Slab::getID());
                    id_map.push_back(BrickBlock::getID());
                    id_map.push_back(TNTBlock::getID());
                    id_map.push_back(ShelfBlock::getID());
                    id_map.push_back(MossyCobblestone::getID());
                    id_map.push_back(Obsidian::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(BirchPlanks::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(DiamondOre::getID());
                    id_map.push_back(Diamond::getID());
                    id_map.push_back(CraftingTable::getID());
                    id_map.push_back(WheatBlock6::getID());
                    id_map.push_back(Soil::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(CobbleStone::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(RedstoneOre::getID());
                    id_map.push_back(RedstoneOre::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(Snow2::getID());
                    id_map.push_back(IceBlock::getID());
                    id_map.push_back(SnowBlock::getID());
                    id_map.push_back(CactusBlock::getID());
                    id_map.push_back(ClayBlock::getID());
                    id_map.push_back(CaneBlock::getID());
                    id_map.push_back(JukeBox::getID());
                    id_map.push_back(WoodenFence::getID());
                    id_map.push_back(Pumpkin1::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(JackOLantern1::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(StoneBrick::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(IronBars::getID());
                    id_map.push_back(GlassPanel::getID());
                    id_map.push_back(MelonBlock::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(BrickBlock::getID());
                    id_map.push_back(0);
                    id_map.push_back(GrassBlock::getID());
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(0);
                    id_map.push_back(OakHalfBlock::getID());


                    unsigned char* m_Array2;
                    m_Array2 = new unsigned char[252 * 112 * 252];
                    memset(m_Array2, 0, sizeof(unsigned char) * 252 * 252 * 112);

                    for(int x = 0; x < 252; x++)
                    {
                        for(int z = 0; z < 252; z++)
                        {
                            for(int y = 0; y < 112; y++)
                            {
                                int take_adress = x+z*252+y*252*252;
                                int take_id = m_Array1[take_adress];

                                int put_adress = x+y*252+z*252*112;
                                int put_id = 0;

                                if(take_id < id_map.size())
                                {
                                    put_id = id_map[take_id];
                                }

                                m_Array2[put_adress] = put_id;
                            }
                        }
                    }

                    // creating height map
                    unsigned char* m_Heightmap;
                    m_Heightmap = new unsigned char[252 * 252];
                    memset(m_Heightmap, 0, sizeof(unsigned char) * 252 * 252);

                    for(int x = 0; x < 252; x++)
                    {
                        for(int z = 0; z < 252; z++)
                        {
                            int adress = x+z*252;
                            for(int y = 111; y >= 0; y--)
                            {
                                int block_adress = x+y*252+z*252*112;
                                unsigned char& block = m_Array2[block_adress];

                                if(block == DirtBlock::getID() || block == GrassBlock::getID() || block == SandBlock::getID() || block == RockBlock::getID() || block == Gravel::getID() || block == SandStone::getID())
                                {
                                    m_Heightmap[adress] = y;
                                    y = -1;
                                }
                            }
                        }
                    }

                    // delete caves
                    for(int x = 0; x < 252; x++)
                    {
                        for(int z = 0; z < 252; z++)
                        {
                            int adress = x+z*252;
                            int height = m_Heightmap[adress];
                            for(int y = 0; y <= height-1; y++)
                            {
                                int block_adress = x+y*252+z*252*112;
                                unsigned char& block = m_Array2[block_adress];


                                if(block != 0)
                                {
                                    if(block != bedrock::getID() && block != RockBlock::getID() &&  block != DirtBlock::getID() && block != GoldBlock::getID() && block != IronOre::getID() && block != LapisOre::getID() && block != RedstoneOre::getID()
                                       && block != Lava::getID() && block != WaterBlock::getID() && block != RedstoneOre::getID() && block != CoalOre::getID() && block != Gravel::getID() && block != DiamondOre::getID()
                                       && block != SandStone::getID() && block != SandBlock::getID() && block != Mooshroom1::getID() && block != Mooshroom2::getID())
                                    {
                                        y = 100;
                                        continue;
                                    }
                                }
                                if(block == 0 || block == Lava::getID() || block == WaterBlock::getID())
                                {
                                    block = RockBlock::getID();
                                }

                            }
                        }
                    }
                    delete[] m_Heightmap;


                    /// (2) FETCH SCHEMATIC DATA
                    saveFile = gzopen("Converter/world.schematic","rb");
                    if(saveFile == 0)
                        return;

                    for(int j = 0; j < 6; j++) //need[6] has 6 bytes
                    {
                        need[j] = '\0';
                    }

                    //data
                    again = false;
                    for(int i = 0; i < 100000000; i++)
                    {
                        for(int j = 1; j <= 5; j++)
                        {
                            need[j-1] = need[j];
                        }
                        gzread(saveFile, &empty,sizeof(char));
                        need[5] = empty;

                        if(need[0] == 'B' &&
                           need[1] == 'l' &&
                           need[2] == 'o' &&
                           need[3] == 'c' &&
                           need[4] == 'k' &&
                           need[5] == 's')
                        {
                            again = true;
                            i = 100000000;

                            gzread(saveFile, &empty,sizeof(char));
                            gzread(saveFile, &empty,sizeof(char));
                            gzread(saveFile, &empty,sizeof(char));
                            gzread(saveFile, &empty,sizeof(char));

                            gzread(saveFile, m_Array1,sizeof(unsigned char)*(252 * 112 * 252));

                            break;
                        }

                        if(need[2] == 'D' &&
                           need[3] == 'a' &&
                           need[4] == 't' &&
                           need[5] == 'a')
                        {
                            i = 100000000;
                            break;
                        }
                    }

                    if(again)
                    {
                        memset(m_Array1, 0, sizeof(unsigned char) * 252 * 252 * 112);
                        for(int j = 0; j < 6; j++) //need[6] has 6 bytes
                        {
                            need[j] = '\0';
                        }

                        for(int i = 0; i < 100000000; i++)
                        {
                            for(int j = 1; j <= 5; j++)
                            {
                                need[j-1] = need[j];
                            }
                            gzread(saveFile, &empty,sizeof(char));
                            need[5] = empty;

                            if(need[2] == 'D' &&
                               need[3] == 'a' &&
                               need[4] == 't' &&
                               need[5] == 'a')
                            {
                                i = 100000000;
                                break;
                            }
                        }
                    }

                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));
                    gzread(saveFile, &empty,sizeof(char));

                    memset(m_Array1, 0, sizeof(unsigned char) * 252 * 252 * 112);
                    gzread(saveFile, m_Array1,sizeof(unsigned char)*(252 * 112 * 252));

                    gzclose(saveFile);

                    // place correct blocks in our world using schematic blocks data
                    for(int x = 0; x < 252; x++)
                    {
                        for(int z = 0; z < 252; z++)
                        {
                            for(int y = 0; y < 112; y++)
                            {
                                int address = x+y*252+z*252*112;
                                int data_address = x+z*252+y*252*252;
                                unsigned char& block = m_Array2[address];
                                unsigned char data = m_Array1[data_address];

                                if(y < 111)
                                {
                                    int up_address = x+(y+1)*252+z*252*112;
                                    unsigned char& up_block = m_Array2[up_address];

                                    if(up_block == Snow2::getID() && (block == GrassBlock::getID() || block == DirtBlock::getID()))
                                    {
                                        block = SnowSoil::getID();
                                        continue;
                                    }
                                }

                                if(block == LeavesBlock::getID())
                                {
                                    if(data == 1 || data == 5 || data == 9 || data == 13)
                                    {
                                        block = SpruceLeaves::getID();
                                    }
                                    if(data == 2 || data == 6 || data == 10 || data == 14)
                                    {
                                        block = BirchLeaves::getID();
                                    }
                                    continue;
                                }

                                if(block == OakPlanks::getID())
                                {
                                    if(data == 1)
                                    {
                                        block = SprucePlanks::getID();
                                    }
                                    if(data == 2)
                                    {
                                        block = BirchPlanks::getID();
                                    }
                                    continue;
                                }
                                if(block == WoodBlock::getID())
                                {
                                    if(data == 1)
                                    {
                                        block = DarkWoodBlock::getID();
                                    }
                                    if(data == 2)
                                    {
                                        block = WhiteWoodBlock::getID();
                                    }
                                    continue;
                                }
                                if(block == WheatBlock6::getID())
                                {
                                    if(data == 0)
                                    {
                                        block = WheatBlock1::getID();
                                    }
                                    if(data == 1 || data == 2)
                                    {
                                        block = WheatBlock2::getID();
                                    }
                                    if(data == 3 || data == 4)
                                    {
                                        block = WheatBlock3::getID();
                                    }
                                    if(data >= 5)
                                    {
                                        block = WheatBlock4::getID() + (data-5);
                                    }
                                    continue;
                                }

                                if(block == DoubleSlab::getID())
                                {
                                    if(data == 1)
                                    {
                                        block = SandStone::getID();
                                    }
                                    if(data == 2)
                                    {
                                        block = OakPlanks::getID();
                                    }
                                    if(data == 3)
                                    {
                                        block = CobbleStone::getID();
                                    }
                                    if(data == 4)
                                    {
                                        block = BrickBlock::getID();
                                    }
                                    if(data == 5)
                                    {
                                        block = StoneBrick::getID();
                                    }
                                    continue;
                                }
                                if(block == Slab::getID())
                                {
                                    if(data == 2)
                                    {
                                        block = OakHalfBlock::getID();
                                    }
                                    if(data == 3)
                                    {
                                        block = CobbleHalfBlock::getID();
                                    }
                                    if(data == 4)
                                    {
                                        block = BrickHalfBlock::getID();
                                    }
                                    if(data == 5)
                                    {
                                        block = HalfStoneBrick::getID();
                                    }
                                    continue;
                                }
                                if(block == OakHalfBlock::getID())
                                {
                                    if(data == 1)
                                    {
                                        block = SpruceHalfBlock::getID();
                                    }
                                    if(data == 2)
                                    {
                                        block = BirchHalfBlock::getID();
                                    }
                                    continue;
                                }
                                if(block == StoneBrick::getID())
                                {
                                    if(data == 2)
                                    {
                                        block = CrackedStoneBrick::getID();
                                    }
                                    if(data == 3)
                                    {
                                        block = CarvedStoneBrick::getID();
                                    }
                                    continue;
                                }
                                if(block == Pumpkin1::getID())
                                {
                                    block = Pumpkin1::getID() + data;
                                    continue;
                                }
                                if(block == WhiteWoolBlock::getID())
                                {
                                    if(data == 1)
                                    {
                                        block = OrangeWoolBlock::getID();
                                    }
                                    if(data == 2)
                                    {
                                        block = VioletWoolBlock::getID();
                                    }
                                    if(data == 3)
                                    {
                                        block = LightBlueWoolBlock::getID();
                                    }
                                    if(data == 4)
                                    {
                                        block = YellowWoolBlock::getID();
                                    }
                                    if(data == 5)
                                    {
                                        block = GreenWoolBlock::getID();
                                    }
                                    if(data == 6)
                                    {
                                        block = PinkWoolBlock::getID();
                                    }
                                    if(data == 7)
                                    {
                                        block = GrayWoolBlock::getID();
                                    }
                                    if(data == 8)
                                    {
                                        block = LightGrayWoolBlock::getID();
                                    }
                                    if(data == 9)
                                    {
                                        block = PastelWoolBlock::getID();
                                    }
                                    if(data == 10)
                                    {
                                        block = VioletWoolBlock::getID();
                                    }
                                    if(data == 11)
                                    {
                                        block = BlueWoolBlock::getID();
                                    }
                                    if(data == 12)
                                    {
                                        block = BrownWoolBlock::getID();
                                    }
                                    if(data == 13)
                                    {
                                        block = DarkGreenWoolBlock::getID();
                                    }
                                    if(data == 14)
                                    {
                                        block = RedWoolBlock::getID();
                                    }
                                    if(data == 15)
                                    {
                                        block = BlackWoolBlock::getID();
                                    }
                                    continue;
                                }
                            }
                        }
                    }

                    delete[] m_Array1;
                    saveFile=0;

                    /// (2.1) SET SUITABLE PLAYER POSITION

                    Vector3 playerPos = Vector3(0,0,0);
                    for(int y = 111; y >= 40; y--)
                    {
                        int address = 128+y*252+128*252*112;
                        unsigned char block = m_Array2[address];

                        if(block != 0)
                        {
                            playerPos = Vector3(128.5f,y+1.7f,128.5f);
                            break;
                        }
                    }

                    /// (3) SAVE WORLD
                    std::string filename = nextSaveFileName;

                    //first save version and name on normal file
                    FILE * pFile;
                    pFile = fopen(filename.c_str(),"wb");

                    if(pFile == NULL)
                        return;

                    //version
                    int _worldVersion = 150;
                    fwrite(&_worldVersion,sizeof(int),1,pFile);

                    //game mode
                    fwrite(&newW_gameMode,sizeof(char),1,pFile);

                    //game mode
                    bool locked = 0;
                    fwrite(&locked,sizeof(bool),1,pFile);

                    //name
                    char _worldName[50];
                    _worldName[0] = 'C';
                    _worldName[1] = 'o';
                    _worldName[2] = 'n';
                    _worldName[3] = 'v';
                    _worldName[4] = 'e';
                    _worldName[5] = 'r';
                    _worldName[6] = 't';
                    _worldName[7] = 'e';
                    _worldName[8] = 'd';
                    _worldName[9] = 1+rand()%126;
                    _worldName[10] = '\0';
                    fwrite(_worldName,sizeof(char),50,pFile);

                    //close file
                    fclose(pFile);


                    //now save compressed map info
                    filename = filename + "c";

                    saveFile = gzopen(filename.c_str(),"wb");
                    if(saveFile == 0)
                        return;

                    //player pos

                    gzwrite(saveFile, &playerPos.x,sizeof(float));
                    gzwrite(saveFile, &playerPos.y,sizeof(float));
                    gzwrite(saveFile, &playerPos.z,sizeof(float));

                    //player spawn pos
                    Vector3 playerSpawnPointPosition = playerPos;
                    gzwrite(saveFile, &playerSpawnPointPosition.x,sizeof(float));
                    gzwrite(saveFile, &playerSpawnPointPosition.y,sizeof(float));
                    gzwrite(saveFile, &playerSpawnPointPosition.z,sizeof(float));

                    //snow biome pos
                    Vector3 snowBiomePosition = Vector3(0,0,0);
                    float snowBiomeRadius = -1;
                    gzwrite(saveFile, &snowBiomePosition.x,sizeof(float));
                    gzwrite(saveFile, &snowBiomePosition.z,sizeof(float));
                    gzwrite(saveFile, &snowBiomeRadius,sizeof(float));

                    //desert biome pos
                    Vector3 desertBiomePosition = Vector3(0,0,0);
                    float desertBiomeRadius = -1;
                    gzwrite(saveFile, &desertBiomePosition.x,sizeof(float));
                    gzwrite(saveFile, &desertBiomePosition.z,sizeof(float));
                    gzwrite(saveFile, &desertBiomeRadius,sizeof(float));

                    //size
                    int WORLD_SIZE = 512;
                    gzwrite(saveFile, &WORLD_SIZE,sizeof(int));

                    //size
                    int WORLD_HEIGHT = 112;
                    gzwrite(saveFile, &WORLD_HEIGHT,sizeof(int));

                    //chunksize
                    int CHUNK_SIZE = 50;
                    gzwrite(saveFile, &CHUNK_SIZE,sizeof(int));

                    //cubes
                    gzwrite(saveFile, m_Array2,sizeof(unsigned char)*(WORLD_SIZE * WORLD_HEIGHT * WORLD_SIZE));

                    for(int x = 0; x < 252; x++)
                    {
                        for(int z = 0; z < 252; z++)
                        {
                            for(int y = 0; y < 112; y++)
                            {
                                m_Array2[z*112*252+y*252+x] = 0;
                            }
                        }
                    }

                    //settings
                    gzwrite(saveFile, m_Array2,sizeof(unsigned char)*(WORLD_SIZE * WORLD_HEIGHT * WORLD_SIZE));

                    float worldDayTime = 12.0f;
                    //world time
                    gzwrite(saveFile, &worldDayTime,sizeof(float));
                    //sun time
                    //gzwrite(saveFile, &sunTime,sizeof(float));

                    gzwrite(saveFile, &mainStatistics,sizeof(st));

                    gzwrite(saveFile, &mainOptions,sizeof(opt));


                    short invId[36];
                    short invAm[36];
                    bool invSt[36];
                    short armorId[4];
                    short armorAm[4];
                    bool armorSt[4];

                    for(int o = 0; o <= 35; o += 1)
                    {
                        invAm[o] = -1;
                        invId[o] = -1;
                        invSt[o] = false;
                    }

                    for(int o = 0; o <= 3; o += 1)
                    {
                        armorId[o] = 324+o;
                        armorAm[o] = -1;
                        armorSt[o] = false;
                    }
                    gzwrite(saveFile, &invId,sizeof(short)*(36));

                    gzwrite(saveFile, &invAm,sizeof(short)*(36));

                    gzwrite(saveFile, &invSt,sizeof(bool)*(36));

                    gzwrite(saveFile, &armorId,sizeof(short)*(4));

                    gzwrite(saveFile, &armorAm,sizeof(short)*(4));

                    gzwrite(saveFile, &armorSt,sizeof(bool)*(4));

                    float HP = 20;
                    gzwrite(saveFile, &HP,sizeof(unsigned int));

                    float HG = 20;
                    gzwrite(saveFile, &HG,sizeof(unsigned int));

                    float OS = 10;
                    gzwrite(saveFile, &OS,sizeof(unsigned int));

                    float brightFactor = 1.0f;
                    gzwrite(saveFile, &brightFactor,sizeof(float));

                    float starsFactor = 0.0f;
                    gzwrite(saveFile, &starsFactor,sizeof(float));

                    int worldSeed = 0;
                    gzwrite(saveFile, &worldSeed,sizeof(int));

                    float skyTime = 112.0f;
                    gzwrite(saveFile, &skyTime,sizeof(float));

                    int savedWeatherType = 0;
                    gzwrite(saveFile, &savedWeatherType,sizeof(int));

                    float savedWeatherDuration = 600+rand()%300;
                    gzwrite(saveFile, &savedWeatherDuration,sizeof(float));

                    int null_var = 0;
                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    gzwrite(saveFile, &null_var,sizeof(int));

                    //close file
                    gzclose(saveFile);
                    saveFile=0;

                    delete[] m_Array2;
                }
            }
            if(converterPos == 2)
            {
                ReturnFromHelpSubpage(sManager);
            }
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            ReturnFromHelpSubpage(sManager);
			mSoundMgr->PlayMenuSound3();
        }
    }
    break;
    case 10:
    {
        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            saveSubMenuSelect == 0 ? saveSubMenuSelect = 1 : saveSubMenuSelect = 0;

            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            saveSubMenuSelect == 1 ? saveSubMenuSelect = 0 : saveSubMenuSelect = 1;

            mSoundMgr->PlayMenuSound();
        }

		if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(tpSelectPos == 0)//play state
            {
                if(texturePackList.empty() == false)
                {
                    TextureHelper::Instance()->SetTexturePack(texturePackList[tpPos].name);
                    tpCurrent = tpPos;
                }
            }
            if(tpSelectPos == 1)//import a pack from the memory stick
            {
                mSoundMgr->PlayMenuSound2();
                OpenPackImport();
            }
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            char worldNameTemp[50];
            for(int i = 0; i <= 49; i++)
            {
                worldNameTemp[i] = saveFilesList[loadSavePos].worldName[i];
            }

            int saveVersionTemp = 3;
            char worldGameModeTemp = saveSubMenuSelect;
            bool locked = saveFilesList[loadSavePos].locked;

            FILE * pFile;
            pFile = fopen(SaveIoPath(saveFilesList[loadSavePos].fileName),"wb");

            if(pFile != NULL)
            {
                //version
                fwrite(&saveVersionTemp, sizeof(int),1,pFile);

                fwrite(&worldGameModeTemp, sizeof(char),1,pFile);

                fwrite(&locked, sizeof(bool),1,pFile);
                //name
                fwrite(worldNameTemp ,sizeof(char),50,pFile);

                fclose(pFile);
            }

            ScanSaveFiles("Save/");

            if(saveFilesList[loadSavePos].locked == true)
            {
                loadSelectPos = 1;
            }

            menuState = 1;
        }
    }
    break;
    case 11://tp
    {
        if(mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
        {
            tpSelectPos --;
            if(tpSelectPos < 0)
            {
                tpSelectPos = 1;
            }
            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
        {
            tpSelectPos ++;
            if(tpSelectPos > 1)
            {
                tpSelectPos = 0;
            }
            mSoundMgr->PlayMenuSound();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
        {
            tpPos--;
            if(tpPos < tpStart)
            {
                tpStart--;
                tpMax--;

                if(tpMax < 3)
                {
                    tpStart = 0;
                    tpMax = 3;
                }
            }

            if(tpPos < 0)
            {
                tpPos = texturePackList.size() - 1;
                tpMax = tpEnd;
                tpStart = tpEnd - 3;
                if(tpStart < 0)
                    tpStart = 0;
            }
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
        {
            tpPos++;
            if(tpPos == tpMax)
            {
                tpStart++;
                tpMax++;
                if(tpMax > tpEnd)
                {
                    tpStart = tpEnd - 3;
                    if(tpStart < 0)
                    {
                        tpStart = 0;
                    }
                    tpMax = tpEnd;
                }
            }
            if(tpPos >= texturePackList.size())
            {
                tpPos = 0;
                tpStart = 0;
                tpMax = 3;
                if(tpMax > tpEnd)
                    tpMax = tpEnd;
            }
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
        {
            menuState = 0;
			mSoundMgr->PlayMenuSound3();
        }

        if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
        {
            if(tpSelectPos == 0)//play state
            {
                if(texturePackList.empty() == false)
                {
                    TextureHelper::Instance()->SetTexturePack(texturePackList[tpPos].name);
                    tpCurrent = tpPos;
                }
            }
            if(tpSelectPos == 1)//import a pack from the memory stick
            {
                mSoundMgr->PlayMenuSound2();
                OpenPackImport();
            }
        }
    }
    break;
	case 12: //HOST select world
    {
        if(saveSubmenu)
        {
            if(mSystemMgr->KeyPressed(PSP_CTRL_UP) || mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
            {
                saveSubMenuSelect--;
                if(saveSubMenuSelect < 1)
                    saveSubMenuSelect = 2;

                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN) || mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
            {
                saveSubMenuSelect++;
                if(saveSubMenuSelect > 2)
                    saveSubMenuSelect = 1;

                mSoundMgr->PlayMenuSound();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
            {
                if(saveSubMenuSelect == 1)//remove file
                {
                    //remove file
                    if(saveFilesList.size() > 0)
                    {
                        if(saveFilesList[loadSavePos].compression)
                        {
                            //remove normal file
                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName));

                            //remove the streamed chunk folder Save/worldN.lmsd
                            CraftWorld::RemoveChunkDir(saveFilesList[loadSavePos].fileName);

                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName + "t"));

                            //remove compressed one
                            saveFilesList[loadSavePos].fileName += "c";
                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName));

                        }
                        else
                        {
                            remove(SaveIoPath(saveFilesList[loadSavePos].fileName));
                        }

                        ScanSaveFiles("Save/");

                        loadSavePos = 0;
                        loadSaveStart = 0;
                        loadSaveEnd = saveFilesList.size();
                        loadSaveMax = kWorldListRows;
                        if(loadSaveMax > loadSaveEnd)
                            loadSaveMax = loadSaveEnd;

                        saveSubmenu = false;
                        saveSubMenuSelect = 2;

                        if(saveFilesList.empty() == false)
                        {
                            loadSelectPos = 0;
                        }
                        else
                        {
                            loadSelectPos = 2;
                        }
                    }
                }
                if(saveSubMenuSelect == 2)//return
                {
                    saveSubMenuSelect = 2;
                    saveSubmenu = false;
                }
            }
        }
        else
        {
			if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
			{
				if(selectPos == 0)
				{
					mSoundMgr->PlayMenuSound2();
				}
				if(selectPos == 1)
				{
					mSoundMgr->PlayMenuSound2();
				}
				if(selectPos == 2)
				{
					mSoundMgr->PlayMenuSound2();
				}
				if(selectPos == 3)
				{
					mSoundMgr->PlayMenuSound2();
				}
			}
            if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
            {
                if(loadSelectPos == 1 || loadSelectPos == 2)
                {
                    loadSelectPos = 0;
                    mSoundMgr->PlayMenuSound();
                }
                if(loadSelectPos == 4)
                {
                    loadSelectPos = 3;
                    mSoundMgr->PlayMenuSound();
                }
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
            {
                if(loadSelectPos == 0 || loadSelectPos == 3)
                {
                    loadSelectPos++;
                    mSoundMgr->PlayMenuSound();
                }
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
            {
                if(saveFilesList.empty() == false)
                {
                    switch(loadSelectPos)
                    {
                        case 2:
                        loadSelectPos = 1;
                        mSoundMgr->PlayMenuSound();
                        break;
                        case 3:
                        loadSelectPos = 0;
                        mSoundMgr->PlayMenuSound();
                        break;
                        case 4:
                        loadSelectPos = 2;
                        mSoundMgr->PlayMenuSound();
                        break;
                    }
                }
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
            {
                switch(loadSelectPos)
                {
                    case 0:
                    loadSelectPos = 3;
                    mSoundMgr->PlayMenuSound();
                    break;
                    case 1:
                    loadSelectPos = 2;
                    mSoundMgr->PlayMenuSound();
                    break;
                    case 2:
                    loadSelectPos = 4;
                    mSoundMgr->PlayMenuSound();
                    break;
                }
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_LTRIGGER))
            {
                if(saveFilesList.empty() == false)
                {
                    loadSavePos--;

                    if(loadSavePos < loadSaveStart)
                    {
                        loadSaveStart--;
                        loadSaveMax--;

                        if(loadSaveMax < kWorldListRows)
                        {
                            loadSaveStart = 0;
                            loadSaveMax = kWorldListRows;
                        }
                    }

                    if(loadSavePos < 0)
                    {
                        loadSavePos = saveFilesList.size() - 1;
                        loadSaveMax = loadSaveEnd;
                        loadSaveStart = loadSaveEnd - kWorldListRows;
                        if(loadSaveStart < 0)
                            loadSaveStart = 0;
                    }
                }
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_RTRIGGER))
            {
                if(saveFilesList.empty() == false)
                {
                    loadSavePos++;
                    if(loadSavePos == loadSaveMax)
                    {
                        loadSaveStart++;
                        loadSaveMax++;
                        if(loadSaveMax > loadSaveEnd)
                        {
                            loadSaveStart = loadSaveEnd - kWorldListRows;
                            if(loadSaveStart < 0)
                                loadSaveStart = 0;
                            loadSaveMax = loadSaveEnd;
                        }
                    }
                    if(loadSavePos >= saveFilesList.size())
                    {
                        loadSavePos = 0;
                        loadSaveStart = 0;
                        loadSaveMax = kWorldListRows;
                        if(loadSaveMax > loadSaveEnd)
                            loadSaveMax = loadSaveEnd;
                    }
                }
				menuState = -2;
				mSoundMgr->PlayMenuSound3();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
            {
                menuState = 0;
				mSoundMgr->PlayMenuSound3();
            }

            if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
            {
                if(loadSelectPos == 0)//play selected world
                {
                    if(saveFilesList.size() > 0)
                    {
                        if(saveFilesList[loadSavePos].locked == false)
                        {
                            if(saveFilesList[loadSavePos].worldGameMode == SURVIVAL || saveFilesList[loadSavePos].worldGameMode == HARDCORE)
                            {
                                StatePlay *statePlay = new StatePlay();
                                statePlay->LoadMap(saveFilesList[loadSavePos].fileName,saveFilesList[loadSavePos].compression);
                                statePlay->InitCamera();
                                sManager->PushState(statePlay);
                            }
                            else
                            {
                                StatePlayCreative *statePlay = new StatePlayCreative();
                                statePlay->LoadMap(saveFilesList[loadSavePos].fileName,saveFilesList[loadSavePos].compression);
                                statePlay->InitCamera();
                                sManager->PushState(statePlay);
                            }
                        }
                    }
                }
                if(loadSelectPos == 1)//rename world
                {
                    if(saveFilesList.size() > 0)
                    {
                        field=Rename;
                        keyboard.begin(saveFilesList[loadSavePos].worldName,49);
                        return;
                    }
                }
                if(loadSelectPos == 2)//delete world
                {
                    if(saveFilesList.size() > 0)
                    {
                        saveSubmenu = true;
                        saveSubMenuSelect = 2;

						mSoundMgr->PlayMenuSound2();
                    }
                }
                if(loadSelectPos == 3)//create new world
                {
                    generateSelectPose = 0;
                    menuState = 5;

                    makeTrees = true;
                    makeWater = true;
                    makeCaves = true;
                    terrainBuilder = 0;
                    worldType = 0;

                    newWorldName = "New World";
                    newWorldSeed = ""; seed_1=0;
                }
                if(loadSelectPos == 4)//cancel
                {
                    menuState = 0;
                }
				if(loadSelectPos == 2)
                {
                    if(saveFilesList.size() > 0)
                    {
                        saveSubmenu = true;
                        saveSubMenuSelect = 2;

						mSoundMgr->PlayMenuSound2();
                    }
                }
            }
        }
    }
    break;
    }
}
void StateMenu::Update(StateManager* sManager)
{
    if(mSoundMgr)
    {
        mSoundMgr->AudioSync();
    }
}

// Splits `text` into at most two lines that fit `maxW`, breaking at the last space that fits.
//
// The texture-pack rows have room for two lines of description and used to scroll one, so a
// description that already fitted still slid out from under the pack's name on every frame. If
// the whole string fits, the second line comes back empty.
static void SplitTwoLines(Aurora::Graphics::RenderManager* render, float size, int maxW,
    const std::string& text, std::string* out)
{
    render->SetFontStyle(size, 0xFFFFFFFF, 0xFF1A1A1A, 0x00000200);

    out[0] = text;
    out[1].clear();
    if(render->GetTextWidth(out[0].c_str()) <= maxW)
        return;

    std::string first;
    size_t i = 0;
    while(i < text.size())
    {
        while(i < text.size() && text[i] == ' ')
            i++;
        if(i >= text.size())
            break;

        size_t j = text.find(' ', i);
        if(j == std::string::npos)
            j = text.size();
        const std::string word = text.substr(i, j - i);
        i = j;

        const std::string candidate = first.empty() ? word : (first + " " + word);
        if(first.empty() || render->GetTextWidth(candidate.c_str()) <= maxW)
        {
            first = candidate;
        }
        else
        {
            // Everything after the word that did not fit goes on the second line; its leading
            // spaces are the break point, not part of the sentence.
            size_t k = i;
            while(k < text.size() && text[k] == ' ')
                k++;
            out[1] = text.substr(k);
            break;
        }
    }

    out[0] = first;
}

void StateMenu::Draw(StateManager* sManager)
{
    // One line in Log.txt, on the first frame only: BootTrace::Stage ignores a name that is already
    // current. This is what separates "stopped while setting the menu up" from "stopped drawing it".
    BootTrace::Stage("menu drawing its first frame");

    //start rendering
    // StartFrame first: if a leftover world camera is still attached it would otherwise
    // overwrite the ortho set above it. Then force 2D + identity texture transform so
    // weather/star leftovers cannot zoom the dirt/panorama.
    // Sky clear matched to captured panorama sky so any residual seam is not a white/alien flash.
    mRender->StartFrame(0.54f, 0.67f, 1.0f);
    mRender->SetOrtho(0,0,0,0,0,0);
    TextureManager::Instance()->InvalidateCurrentTexture();
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);

    switch(menuState)
    {
    /*case -1://language menu
    {
        sceGuDisable(GU_DEPTH_TEST);
        sceGuEnable(GU_BLEND);
        sceGuColor(GU_COLOR(1,1,1,1.0f));

        for(int x = 0; x < 8; x++)
        {
            for(int y = 0; y < 5; y++)
            {
                backSprite->SetPosition(x*64,y*64);
                backSprite->Draw();
            }
        }
        // english
        buttonSprite->SetPosition(240,100);
        buttonSprite->Draw();

        // russian
        buttonSprite->SetPosition(240,130);
        buttonSprite->Draw();

        //selected button
        sbuttonSprite->SetPosition(240,(selectPos * 30) + 100);
        sbuttonSprite->Draw();

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        selectPos == 0 ? DrawText(240,109,GU_COLOR(1,1,0.25,1) ,default_size,"English") : DrawText(240,109,GU_COLOR(1,1,1,1) ,default_size,"English");
        selectPos == 1 ? DrawText(240,139,GU_COLOR(1,1,0.25,1) ,default_size,"Russian") : DrawText(240,139,GU_COLOR(1,1,1,1) ,default_size,"Russian");

        DrawText(240,24,GU_COLOR(1,1,1,1) ,default_size,"Choose your language");
    }
    break;*/

	case -3://Join Game
    {
        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);

        // Join
        buttonSprite->SetPosition(240,130);
        buttonSprite->Draw();
		
		//Back
		buttonSprite->SetPosition(240,160);
        buttonSprite->Draw();

        //selected button
        sbuttonSprite->SetPosition(240,(selectPos * 30) + 130);
        sbuttonSprite->Draw();

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        selectPos == 0 ? DrawText(240,139,GU_COLOR(1,1,0.25,1) ,default_size,"Refresh") : DrawText(240,139,GU_COLOR(1,1,1,1) ,default_size,"Join");
		selectPos == 1 ? DrawText(240,169,GU_COLOR(1,1,0.25,1) ,default_size,"Back") : DrawText(240,169,GU_COLOR(1,1,1,1) ,default_size,"Back");

        DrawText(240,24,GU_COLOR(1,1,1,1) ,default_size,"Join Game");
		DrawText(240,84,GU_COLOR(1,1,1,1) ,default_size,"No Games Found");
    }

	case -2://Multiplayer menu
    {
        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
        // Host
        buttonSprite->SetPosition(240,130);
        buttonSprite->Draw();

        //Join
        buttonSprite->SetPosition(240,160);
        buttonSprite->Draw();

        //selected button
        sbuttonSprite->SetPosition(240,(selectPos * 15) + 130);
        sbuttonSprite->Draw();

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        selectPos == 0 ? DrawText(240,139,GU_COLOR(1,1,0.25,1) ,default_size,"Host") : DrawText(240,139,GU_COLOR(1,1,1,1) ,default_size,"Host");
        selectPos == 2 ? DrawText(240,169,GU_COLOR(1,1,0.25,1) ,default_size,"Join") : DrawText(240,169,GU_COLOR(1,1,1,1) ,default_size,"Join");

        DrawText(240,24,GU_COLOR(1,1,1,1) ,default_size,"Play Multiplayer");
		DrawText(240,70,GU_COLOR(1,1,1,1) ,default_big_size,"Ad Hoc Multiplayer Options");
    }
    break;
	    case 0://main menu
    {
        sceGuDisable(GU_DEPTH_TEST);
        sceGuEnable(GU_BLEND);
        sceGuColor(GU_COLOR(1,1,1,1.0f));

        DrawMenuPanorama(backSprite, lamecraftSprite, panoramaYaw, mRender);

        //Play Game
        buttonSprite->SetPosition(240,90);
        buttonSprite->Draw();

        //Achievements
        buttonSprite->SetPosition(240,120);
        buttonSprite->Draw();

        //Help & Options
        buttonSprite->SetPosition(240,150);
        buttonSprite->Draw();

        //Texture Packs
        buttonSprite->SetPosition(240,180);
        buttonSprite->Draw();

        //Skins
        buttonSprite->SetPosition(240,210);
        buttonSprite->Draw();

        //selected button
        sbuttonSprite->SetPosition(240,(selectPos * 30) + 90);
        sbuttonSprite->Draw();

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        splashSize += 0.08f;
        if(splashSize > 2*PI)
        {
            splashSize = 0.0f;
        }

        if(RenderManager::InstancePtr()->GetFontLanguage() == ENGLISH)
        {
            selectPos == 0 ? DrawText(240,98,GU_COLOR(1,1,0.25,1) ,default_size,"Play Game") : DrawText(240,98,GU_COLOR(1,1,1,1) ,default_size,"Play Game");
            selectPos == 1 ? DrawText(240,128,GU_COLOR(1,1,0.25,1) ,default_size,"Achievements") : DrawText(240,128,GU_COLOR(1,1,1,1) ,default_size,"Achievements");
			selectPos == 2 ? DrawText(240,158,GU_COLOR(1,1,0.25,1) ,default_size,"Help & Options") : DrawText(240,158,GU_COLOR(1,1,1,1) ,default_size,"Help & Options");
            selectPos == 3 ? DrawText(240,188,GU_COLOR(1,1,0.25,1) ,default_size,"Texture Packs") : DrawText(240,188,GU_COLOR(1,1,1,1) ,default_size,"Texture Packs");
            selectPos == 4 ? DrawText(240,218,GU_COLOR(1,1,0.25,1) ,default_size,"Skins") : DrawText(240,218,GU_COLOR(1,1,1,1) ,default_size,"Skins");
			DrawText(50,260,GU_COLOR(1,1,1,1) ,default_small_size,MC_VERSION_TITLE);
			DrawText(350,260,GU_COLOR(1,1,1,1) ,default_small_size,"Copyright Mojang AB. Do not distribute!");

            switch(SplashNumber)
            {
                case 0: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Made by Notch!"); break;
                case 1: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Fan fiction!"); break;
                case 2: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Call your mother!"); break;
                case 3: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Now in 3D!"); break;
                case 4: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Fat free!"); break;
                case 5: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Sublime!"); break;
				case 6: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Nice to meet you!"); break;
				case 7: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Meeting expectations!"); break;
				case 8: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"idspispopd!"); break;
				case 9: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"All inclusive!"); break;
				case 10: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Falling off cliffs!"); break;
				case 11: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"More polygons!"); break;
				case 12: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Scary!"); break;
				case 13: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Getting ready to know!"); break;
				case 14: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"sqrt(-1)love you!"); break;
				case 15: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Fan fiction!"); break;
				case 16: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Kaaneeeedaaaa!"); break;
				case 17: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Cloud computing!"); break;
				case 18: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Doesn't use the U-word!"); break;
				case 19: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Totally forgot about Dre!"); break;
				case 20: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Thats no moon!"); break;
				case 21: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Minors welcome!"); break;
				case 22: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Boot with the fur!"); break;
				case 23: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Woo, tigsource!"); break;
				case 24: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Conventional!"); break;
				case 25: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Finally complete!"); break;
				case 26: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Bigger than a bread box!"); break;
				case 27: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Full of stars!"); break;
				case 28: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Awesome community!"); break;
				case 29: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Give us Gordon!"); break;
				case 30: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Treatment for your rash!"); break;
				case 31: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Woo, 2pp!"); break;
				case 32: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Casual gaming!"); break;
				case 33: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Larger than Earth!"); break;
				case 34: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Exploding creepers!"); break;
				case 35: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"DAR! DAR! DAR!"); break;
				case 36: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Boats FTW"); break;
				case 37: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"As seen on TV!"); break;
				case 38: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Its's groundbreaking!"); break;
				case 39: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Menger sponge!"); break;
				case 40: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Uninflammable!"); break;
				case 41: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Check it out!"); break;
				case 42: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Funk soul brother!"); break;
				case 43: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Synecdoche!"); break;
				case 44: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Phobos snomaly!"); break;
				case 45: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Kind of dragon free!"); break;
				case 46: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Plz reply to my tweet!"); break;
				case 47: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Joel is neat!"); break;
				case 48: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Don't bother with the clones!"); break;
				case 49: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"The work of Notch!"); break;
				case 50: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"The creeper is a spy!"); break;
				case 51: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Never dig down!"); break;
				case 52: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Pumpakungen!"); break;
				case 53: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Scary!"); break;
				case 54: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Whoa, dude!"); break;
				case 55: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"I have a suggestion!"); break;
				case 56: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Throw a blanket over it!"); break;
				case 57: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"All inclusive!"); break;
				case 58: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Watter proof!"); break;
				case 59: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"4315162342 lines of code!"); break;
				case 60: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Holy cow, man!"); break;
            }
        }
    }
    break;
    case -1://main menu
    {
        sceGuDisable(GU_DEPTH_TEST);
        sceGuEnable(GU_BLEND);
        sceGuColor(GU_COLOR(1,1,1,1.0f));

        DrawMenuPanorama(backSprite, lamecraftSprite, panoramaYaw, mRender);

        //Play Game
        buttonSprite->SetPosition(240,90);
        buttonSprite->Draw();

        //Achievements
        buttonSprite->SetPosition(240,120);
        buttonSprite->Draw();

        //Help & Options
        buttonSprite->SetPosition(240,150);
        buttonSprite->Draw();

        //Texture Packs
        buttonSprite->SetPosition(240,180);
        buttonSprite->Draw();

        //Skins
        buttonSprite->SetPosition(240,210);
        buttonSprite->Draw();

        //selected button
        sbuttonSprite->SetPosition(240,(selectPos * 30) + 90);
        sbuttonSprite->Draw();

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        splashSize += 0.08f;
        if(splashSize > 2*PI)
        {
            splashSize = 0.0f;
        }

        if(RenderManager::InstancePtr()->GetFontLanguage() == ENGLISH)
        {
			selectPos == 0 ? DrawText(240, 98, GU_COLOR(1, 1, 0.25, 1), default_size, "Play Game") : DrawText(240, 98, GU_COLOR(1, 1, 1, 1), default_size, "Play Game");
			selectPos == 1 ? DrawText(240, 128, GU_COLOR(1, 1, 0.25, 1), default_size, "Achievements") : DrawText(240, 128, GU_COLOR(1, 1, 1, 1), default_size, "Achievements");
			selectPos == 2 ? DrawText(240, 158, GU_COLOR(1, 1, 0.25, 1), default_size, "Help & Options") : DrawText(240, 158, GU_COLOR(1, 1, 1, 1), default_size, "Help & Options");
			selectPos == 3 ? DrawText(240, 188, GU_COLOR(1, 1, 0.25, 1), default_size, "Texture Packs") : DrawText(240, 188, GU_COLOR(1, 1, 1, 1), default_size, "Texture Packs");
			selectPos == 4 ? DrawText(240, 218, GU_COLOR(1, 1, 0.25, 1), default_size, "Skins") : DrawText(240, 218, GU_COLOR(1, 1, 1, 1), default_size, "Skins");
			DrawText(50, 260, GU_COLOR(1, 1, 1, 1), default_small_size, MC_VERSION_TITLE);
			DrawText(350, 260, GU_COLOR(1, 1, 1, 1), default_small_size, "Copyright Mojang AB. Do not distribute!");


            switch(SplashNumber)
            {
                case 0: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Made by Notch!"); break;
                case 1: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Fan fiction!"); break;
                case 2: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Call your mother!"); break;
                case 3: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Now in 3D!"); break;
                case 4: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Fat free!"); break;
                case 5: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Sublime!"); break;
				case 6: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Nice to meet you!"); break;
				case 7: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Meeting expectations!"); break;
				case 8: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"idspispopd!"); break;
				case 9: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"All inclusive!"); break;
				case 10: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Falling off cliffs!"); break;
				case 11: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"More polygons!"); break;
				case 12: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Scary!"); break;
				case 13: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Getting ready to know!"); break;
				case 14: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"sqrt(-1)love you!"); break;
				case 15: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Fan fiction!"); break;
				case 16: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Kaaneeeedaaaa!"); break;
				case 17: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Cloud computing!"); break;
				case 18: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Doesn't use the U-word!"); break;
				case 19: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Totally forgot about Dre!"); break;
				case 20: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Thats no moon!"); break;
				case 21: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Minors welcome!"); break;
				case 22: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Boot with the fur!"); break;
				case 23: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Woo, tigsource!"); break;
				case 24: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Conventional!"); break;
				case 25: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Finally complete!"); break;
				case 26: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Bigger than a bread box!"); break;
				case 27: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Full of stars!"); break;
				case 28: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Awesome community!"); break;
				case 29: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Give us Gordon!"); break;
				case 30: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Treatment for your rash!"); break;
				case 31: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Woo, 2pp!"); break;
				case 32: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Casual gaming!"); break;
				case 33: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Larger than Earth!"); break;
				case 34: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Exploding creepers!"); break;
				case 35: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"DAR! DAR! DAR!"); break;
				case 36: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Boats FTW"); break;
				case 37: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"As seen on TV!"); break;
				case 38: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Its's groundbreaking!"); break;
				case 39: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Menger sponge!"); break;
				case 40: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Uninflammable!"); break;
				case 41: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Check it out!"); break;
				case 42: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Funk soul brother!"); break;
				case 43: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Synecdoche!"); break;
				case 44: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Phobos snomaly!"); break;
				case 45: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Kind of dragon free!"); break;
				case 46: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Plz reply to my tweet!"); break;
				case 47: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Joel is neat!"); break;
				case 48: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Don't bother with the clones!"); break;
				case 49: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"The work of Notch!"); break;
				case 50: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"The creeper is a spy!"); break;
				case 51: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Never dig down!"); break;
				case 52: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Pumpakungen!"); break;
				case 53: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Scary!"); break;
				case 54: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Whoa, dude!"); break;
				case 55: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"I have a suggestion!"); break;
				case 56: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Throw a blanket over it!"); break;
				case 57: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"All inclusive!"); break;
				case 58: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Watter proof!"); break;
				case 59: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"4315162342 lines of code!"); break;
				case 60: DrawText(328,60,GU_COLOR(1,1,0,1) ,0.6+sinf(splashSize)*0.04f,"Holy cow, man!"); break;
            }
        }
    }
    break;
    case 13://skins
    {
        DrawSkinStage();
    }
    break;
    case 14://import
    {
        DrawSkinImport();
    }
    break;
    case 15://import a texture pack
    {
        DrawPackImport();
    }
    break;
    case 1://select world
    {
        DrawSelectWorld();
    }
    break;
    case 3://about
    {


        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);

        // Changelog panel only (not a full-screen plate).
        MenuChrome::DrawListWell(blackBackground, 240.0f, 116.0f);

        buttonSprite->SetPosition(240,255);
        buttonSprite->Draw();

        // Selection chrome only while the Done button has focus; cleared when the cursor
        // is up in the changelog so the yellow title is the only selected cue.
        if(aboutFocus == 0)
        {
            sbuttonSprite->SetPosition(240,255);
            sbuttonSprite->Draw();
        }

        if(aboutFocus >= 1)
        {
            ButtonHints::DrawIcon(ButtonHints::Up, 450.0f, 36.0f);
            ButtonHints::DrawIcon(ButtonHints::Down, 450.0f, 180.0f);
        }

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        if(mRender->GetFontLanguage() == ENGLISH)
        {
            const float textShade = (aboutFocus >= 1) ? 1.0f : 0.58f;
            for(int i = 0; i < kNewsVisibleLines; i++)
            {
                int line = newsScroll + i;
                if(line >= kNewsLineCount)
                    break;

                mRender->SetFontStyle(0.687, GU_COLOR(textShade, textShade, textShade, 1), 2, 0x00000000);
                mRender->DebugPrint(40, (int)(kNewsLineTop + i * kNewsLineStep), kNewsLines[line]);
            }

            aboutFocus == 0
                ? DrawText(240,264,GU_COLOR(1,1,0.25,1),default_size,"Done")
                : DrawText(240,264,GU_COLOR(1,1,1,1),default_size,"Done");

            if(aboutFocus >= 1)
                DrawText(240,29,GU_COLOR(1,1,0.25,1),default_size,"UPDATE NEWS " MC_VERSION_STRING);
            else
                DrawText(240,29,GU_COLOR(1,1,1,1),default_size,"UPDATE NEWS " MC_VERSION_STRING);
        }
    }
    break;
    case 4://achievements
    {
        // LCE layout: a light dialog window with one row per achievement, each row carrying
        // its icon, name and requirement. Dark text on the light face, white on the blue
        // selected row -- the console reads as a list of things you did, not as a button stack.
        const int count = Achievements::EntryCount();
        const int visible = 5;
        const float rowX = MenuChrome::kColX;
        const float rowW = MenuChrome::kColW;
        const float rowH = 32.0f;
        const float rowStep = 34.0f;
        const float rowTop = 46.0f;
        const int iconTex = TextureHelper::Instance()->GetTexture(TextureHelper::AchievementIcons);

        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);

        // LCE header band with the page title inside it, rather than a title floating on the
        // sky above the window where the old baseline put it.
        MenuChrome::DrawHeader();

        // Light LCE dialog. Only the focused row is filled, so the eye goes straight to the
        // selection and the rest of the list reads as dark text on the console's light face.
        // 16px of margin each side rather than 8: the scrollbar lives in that margin, and the
        // old 8px left it with under a pixel of air on either side of the track.
        const float winX = rowX - 16.0f;
        const float winW = rowW + 32.0f;
        MenuChrome::DrawPatch(MenuChrome::Window, winX, rowTop - 10.0f,
            winW, visible * rowStep + 14.0f);

        MenuChrome::DrawPatch(MenuChrome::BtnBlue, rowX, rowTop + (achievementPos - achievementScroll) * rowStep,
            rowW, rowH);

        // Scrollbar centred in the gutter between the rows and the window's inner face, so
        // the gap either side of it is even. The 3px is the window's 1px black + 2px white
        // border, which the 9-patch draws inside the rect it is given.
        MenuChrome::DrawScrollbar(
            MenuChrome::CenteredScrollX(rowX + rowW + 1.0f, winX + winW - 3.0f),
            rowTop, visible * rowStep - 2.0f, achievementScroll, visible, count);

        MenuChrome::DrawFooter(true);

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
            GU_COLOR(0.12f,0.12f,0.14f,1), default_size, "Achievements");

        for(int i = 0; i < visible; i++)
        {
            int id = achievementScroll + i;
            if(id >= count)
                break;

            const float y = rowTop + i * rowStep;
            const bool unlocked = Achievements::IsUnlocked(id);
            const bool focused = (id == achievementPos);
            const Achievements::Entry& e = Achievements::GetEntry(id);

            // Icon: 32x32 cells, 8 per row, generated by tools/make-achievement-icons.py.
            // A locked entry shows the grey question-mark box (cell 12), not its real icon --
            // the console does not give an unearned achievement's artwork away.
            if(iconTex >= 0)
            {
                const int kLockedIconCell = 12;
                int cell = unlocked ? Achievements::IconIndex(id) : kLockedIconCell;
                int cu = (cell % 8) * 32;
                int cv = (cell / 8) * 32;
                MenuChrome::DrawTexCell(iconTex, cu, cv, 32, 32, rowX + 4.0f, y, 32.0f, 32.0f);
            }

            const int textX = (int)rowX + 42;
            const char* name = unlocked ? e.name : "Locked";
            const char* desc = unlocked ? e.description : "Keep playing to unlock this.";

            // Tops, not baselines: name at row+6, description at row+19.
            const int nameY = MenuChrome::BaselineFromTop((int)y + 6, 0.44f);
            const int descY = MenuChrome::BaselineFromTop((int)y + 19, 0.40f);

            // Bounded by the row, not by the text: the requirement lines are longer than the row
            // ("Fly a pig off a cliff (or take a hard fall yourself)."), so they scroll inside it
            // instead of running out over the window edge.
            const int textW = (int)rowW - 48;

            unsigned int nameCol = GU_COLOR(0.45f,0.45f,0.45f,1);
            unsigned int descCol = GU_COLOR(0.55f,0.55f,0.55f,1);
            if(focused)
            {
                nameCol = GU_COLOR(1,1,1,1);
                descCol = GU_COLOR(0.86f,0.89f,1.0f,1);
            }
            else if(unlocked)
            {
                nameCol = GU_COLOR(0.10f,0.10f,0.10f,1);
                descCol = GU_COLOR(0.30f,0.30f,0.30f,1);
            }

            // Only the row under the cursor scrolls. Every other row is a label to skim, not one
            // to wait out, so it ends in "..." at the box edge instead of animating -- a list
            // where five lines are in five different scroll phases is unreadable at a glance.
            if(focused)
            {
                TextScroll::Drawf(mRender, kScrollAchName + i, textX, nameY, textW, 0.44f, nameCol,
                    TextScroll::kLeft, "%s", name);
                TextScroll::Drawf(mRender, kScrollAchDesc + i, textX, descY, textW, 0.40f, descCol,
                    TextScroll::kLeft, "%s", desc);
            }
            else
            {
                TextScroll::DrawEllipsis(mRender, textX, nameY, textW, 0.44f, nameCol,
                    TextScroll::kLeft, name);
                TextScroll::DrawEllipsis(mRender, textX, descY, textW, 0.40f, descCol,
                    TextScroll::kLeft, desc);
            }
        }

        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
            GU_COLOR(1,1,1,1), default_size, "Done");
    }
    break;
    case 5://paramateric view
    {
        DrawNewWorld();
    }
    break;
    case 6://converter
    {
        DrawConverter();
    }
    break;
    case 10://New or load map
    {
        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);

        buttonSprite->SetPosition(240,100);
        buttonSprite->Draw();
        buttonSprite->SetPosition(240,140);
        buttonSprite->Draw();
        buttonSprite->SetPosition(240,180);
        buttonSprite->Draw();

        sbuttonSprite->SetPosition(240,100+saveSubMenuSelect*40);
        sbuttonSprite->Draw();

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        if(mRender->GetFontLanguage() == ENGLISH)
        {
            DrawText(240,64,GU_COLOR(1,1,1,1) ,default_size,"Choose Game Mode");

            saveSubMenuSelect == 0 ? DrawText(240,109,GU_COLOR(1,1,0.25,1) ,default_size,"Survival") : DrawText(240,109,GU_COLOR(1,1,1,1) ,default_size,"Survival");
            saveSubMenuSelect == 1 ? DrawText(240,149,GU_COLOR(1,1,0.25,1) ,default_size,"Creative") : DrawText(240,149,GU_COLOR(1,1,1,1) ,default_size,"Creative");
            saveSubMenuSelect == 2 ? DrawText(240,188,GU_COLOR(1,1,0.25,1) ,default_size,"Hardcore") : DrawText(240,188,GU_COLOR(1,1,1,1) ,default_size,"Hardcore");
        }
    }
    break;
    case 11://textures
    {
        // LCE texture pack screen: one full-width list with each pack's own thumbnail, and the
        // two actions as column-aligned footer buttons. The old version drew 408-wide rows from
        // x=36 (almost edge to edge) with Select/Cancel centred at x=120/360, which lined up with
        // nothing -- not the rows, not the plate, not each other.
        const float btnW = (MenuChrome::kColW - 8.0f) * 0.5f;
        // Rows end short of the plate's right edge so the scrollbar has a gutter of its own. They
        // used to run the full column, and the bar was drawn on top of the last 8px of every row.
        const float listW = MenuChrome::kColW - 14.0f;
        const float plateRight = MenuChrome::kColX + MenuChrome::kColW + 6.0f;

        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
        MenuChrome::DrawHeader();
        MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
            MenuChrome::kColW + 12.0f, 186.0f);

        // Reported once per entry, not per frame: the window is the only thing that says why this
        // page can be blank, because "no rows" is otherwise indistinguishable from "the row art
        // failed to draw".
        {
            static int lastStart = -2, lastMax = -2, lastSize = -2;
            const int size = (int)texturePackList.size();
            if(tpStart != lastStart || tpMax != lastMax || size != lastSize)
            {
                lastStart = tpStart; lastMax = tpMax; lastSize = size;
                MC_DEBUG_LOG("texture pack page: rows %d..%d of %d\n", tpStart, tpMax, size);
            }
        }

        for(int i = tpStart; i < tpMax; i++)
        {
            if(i < (int)texturePackList.size())
            {
                const float rowY = 46.0f + (float)(i - tpStart) * 60.0f;
                MenuChrome::DrawPatch(i == tpPos ? MenuChrome::BtnBlue : MenuChrome::RowDark,
                    MenuChrome::kColX, rowY, listW, 54.0f);

                // Thumbnail in a recessed slot so the preview does not look pasted on.
                MenuChrome::DrawPatch(MenuChrome::Slot, MenuChrome::kColX + 4.0f, rowY + 5.0f, 44.0f, 44.0f);
                Sprite* packSprite = texturePackList[i].packSprite;
                if(packSprite != NULL)
                {
                    // pack.png is usually 64x64 while the slot is 44x44, and the sprite drew at
                    // its native size centred on the slot -- so a thumbnail overhung its recess
                    // on every side. Fit keeps the aspect and never exceeds the 40px inner face.
                    packSprite->Fit(40.0f, 40.0f);
                    sceGuEnable(GU_BLEND);
                    packSprite->SetPosition(MenuChrome::kColX + 26.0f, rowY + 27.0f);
                    packSprite->ConstDraw();
                    sceGuDisable(GU_BLEND);
                }

                const bool active = (i == tpCurrent);
                // Nudged right of the thumbnail's recess: at +56 the first glyph sat against the
                // slot's inner edge, so the name looked glued to the picture.
                const int textX = (int)MenuChrome::kColX + 64;
                // "Active" lives in the row's top-right, so the name and description stop short of
                // it; whatever is longer than that is cut with an ellipsis rather than sliding.
                const int textW = (int)listW - 64 - 54;
                TextScroll::DrawEllipsis(mRender, textX,
                    MenuChrome::BaselineFromTop((int)rowY + 8), textW, default_size,
                    i == tpPos ? GU_COLOR(1,1,1,1) : GU_COLOR(0.95f,0.95f,0.95f,1),
                    TextScroll::kLeft, texturePackList[i].name.c_str());
                // The description gets the row's second and third lines, split to fit. It used to
                // share one scrolling line, which meant a description that fitted was still being
                // scrolled out from under the name.
                std::string desc[2];
                SplitTwoLines(mRender, default_small_size, textW, texturePackList[i].description, desc);
                const unsigned int descCol = (i == tpPos)
                    ? GU_COLOR(0.88f,0.90f,1.0f,1) : GU_COLOR(0.66f,0.66f,0.66f,1);
                TextScroll::DrawStatic(mRender, textX,
                    MenuChrome::BaselineFromTop((int)rowY + 24, default_small_size), textW,
                    default_small_size, descCol, TextScroll::kLeft, desc[0].c_str());
                if(!desc[1].empty())
                    TextScroll::DrawStatic(mRender, textX,
                        MenuChrome::BaselineFromTop((int)rowY + 36, default_small_size), textW,
                        default_small_size, descCol, TextScroll::kLeft, desc[1].c_str());

                if(active)
                    DrawTextRight((int)(MenuChrome::kColX + listW - 8.0f),
                        MenuChrome::BaselineFromTop((int)rowY + 8, default_small_size),
                        GU_COLOR(1,1,0.45f,1), default_small_size, "Active");
            }
        }

        MenuChrome::DrawScrollbar(MenuChrome::CenteredScrollX(MenuChrome::kColX + listW, plateRight),
            46.0f, 172.0f, tpStart, tpMax - tpStart, (int)texturePackList.size());

        MenuChrome::DrawPatch(tpSelectPos == 0 ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
            MenuChrome::kColX, MenuChrome::kFooterY, btnW, MenuChrome::kFooterH);
        MenuChrome::DrawPatch(tpSelectPos == 1 ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
            MenuChrome::kColX + btnW + 8.0f, MenuChrome::kFooterY, btnW, MenuChrome::kFooterH);

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
            GU_COLOR(0.12f,0.12f,0.14f,1), default_size, "Texture Packs");
        DrawText((int)(MenuChrome::kColX + btnW * 0.5f), MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
            tpSelectPos == 0 ? GU_COLOR(1,1,1,1) : GU_COLOR(0.14f,0.14f,0.16f,1), default_size, "Select");
        DrawText((int)(MenuChrome::kColX + btnW + 8.0f + btnW * 0.5f), MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
            tpSelectPos == 1 ? GU_COLOR(1,1,1,1) : GU_COLOR(0.14f,0.14f,0.16f,1), default_size, "Import");
    }
	break;
	case 12://select world HOST
    {
        MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);

        if(saveSubmenu) // delete world
        {
            buttonSprite->SetPosition(240,235);
            buttonSprite->Draw();

            buttonSprite->SetPosition(240,260);
            buttonSprite->Draw();
        }
        else
        {
            /// left part
            if(saveFilesList.empty() == false)
            {
                buttonSprite->SetPosition(120,222); // play selected world
                buttonSprite->Draw();

                buttonSmallSprite->SetPosition(67,255); // rename
                buttonSmallSprite->Draw();

                buttonSmallSprite->SetPosition(172,255); // delete
                buttonSmallSprite->Draw();
            }
            else
            {
                nbuttonSprite->SetPosition(120,222); // play selected world
                nbuttonSprite->Draw();

                nbuttonSmallSprite->SetPosition(66,255); // rename
                nbuttonSmallSprite->Draw();

                nbuttonSmallSprite->SetPosition(173,255); // delete
                nbuttonSmallSprite->Draw();
            }

            ///right part
            buttonSprite->SetPosition(360,222); // create new world
            buttonSprite->Draw();

            buttonSprite->SetPosition(360,255); // cancel
            buttonSprite->Draw();
        }


        bool smallButton = false;
        if(saveSubmenu)
        {
            sbuttonSprite->SetPosition(240,(saveSubMenuSelect * 25) + 210);
        }
        else
        {
            switch(loadSelectPos)
            {
                case 0:
                sbuttonSprite->SetPosition(120,222);// play selected world
                break;
                case 1:
                sbuttonSmallSprite->SetPosition(66,255);//rename
                smallButton = true;
                break;
                case 2:
                sbuttonSmallSprite->SetPosition(173,255);//delete
                smallButton = true;
                break;
                case 3:
                sbuttonSprite->SetPosition(360,222);
                break;
				case 4:
                sbuttonSprite->SetPosition(360,255);// Create new world
                break;
            }
        }
        smallButton == true ? sbuttonSmallSprite->Draw() : sbuttonSprite->Draw();

        MenuChrome::DrawListWell(blackBackground, 240.0f, 116.0f);

        //select sprite
        if(saveFilesList.size() > 0)
        {
            //save files
            for(int i = loadSaveStart; i <loadSaveMax; i++)
            {
                if(loadSavePos == i)
                {
                    mRender->SetFont(ENGLISH);
                    if(saveFilesList[i].worldName[0] != '\0')
                    {
                        mRender->SetFontStyle(0.8f,GU_COLOR(1,1,0,1),0,0x00000000);
                        mRender->DebugPrint(30,54 + (i * 41) - (loadSaveStart * 41),"%s",saveFilesList[i].worldName);
                    }
                    else
                    {
                        mRender->SetFontStyle(0.8f,GU_COLOR(0.6,0.6,0,1),0,0x00000000);
                        mRender->DebugPrint(30,54 + (i * 41) - (loadSaveStart * 41),"New World");
                    }

                    mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0,1),0,0x00000000);
                    mRender->DebugPrint(30,66 + (i * 41) - (loadSaveStart * 41),"%s",saveFilesList[i].fileName.c_str());

                    mRender->SetDefaultFont();

                    if(mRender->GetFontLanguage() == ENGLISH)
                    {
                        switch(saveFilesList[i].worldGameMode)
                        {
                            case 0:
                            mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0,1),0,0x00000000);
                            mRender->DebugPrint(30,78 + (i * 41) - (loadSaveStart * 41),"Survival mode (%i KB)",StoredKB(saveFilesList[i].saveSize));
                            break;
                            case 1:
                            mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0,1),0,0x00000000);
                            mRender->DebugPrint(30,78 + (i * 41) - (loadSaveStart * 41),"Creative mode (%i KB)",StoredKB(saveFilesList[i].saveSize));
                            break;
                            case 2:
                            mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0,1),0,0x00000000);
                            mRender->DebugPrint(30,78 + (i * 41) - (loadSaveStart * 41),"Hardcore mode (%i KB)",StoredKB(saveFilesList[i].saveSize));
                            break;
                        }
                    }
                }
                else
                {
                    mRender->SetFont(ENGLISH);

                    if(saveFilesList[i].worldName[0] != '\0')
                    {
                        mRender->SetFontStyle(0.8f,GU_COLOR(1,1,1,1),0,0x00000000);
                        mRender->DebugPrint(30,54 + (i * 41) - (loadSaveStart * 41),"%s",saveFilesList[i].worldName);
                    }
                    else
                    {
                        mRender->SetFontStyle(0.8f,GU_COLOR(0.6,0.6,0.6,1),0,0x00000000);
                        mRender->DebugPrint(30,54 + (i * 41) - (loadSaveStart * 41),"New World");
                    }

                    mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0.5,1),0,0x00000000);
                    mRender->DebugPrint(30,66 + (i * 41) - (loadSaveStart * 41),"%s",saveFilesList[i].fileName.c_str());

                    mRender->SetDefaultFont();

                    if(mRender->GetFontLanguage() == ENGLISH)
                    {
                        switch(saveFilesList[i].worldGameMode)
                        {
                            case 0:
                            mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0.5,1),0,0x00000000);
                            mRender->DebugPrint(30,78 + (i * 41) - (loadSaveStart * 41),"Survival mode (%i KB)",StoredKB(saveFilesList[i].saveSize));
                            break;
                            case 1:
                            mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0.5,1),0,0x00000000);
                            mRender->DebugPrint(30,78 + (i * 41) - (loadSaveStart * 41),"Creative mode (%i KB)",StoredKB(saveFilesList[i].saveSize));
                            break;
                            case 2:
                            mRender->SetFontStyle(0.5f,GU_COLOR(0.5,0.5,0.5,1),0,0x00000000);
                            mRender->DebugPrint(30,78  + (i * 41) - (loadSaveStart * 41),"Hardcore mode (%i KB)",StoredKB(saveFilesList[i].saveSize));
                            break;
                        }
                    }
                }
            }
        }

        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);

        if(mRender->GetFontLanguage() == ENGLISH)
        {
            if(saveSubmenu)
            {
                saveSubMenuSelect == 0 ? DrawText(240,218,GU_COLOR(1,1,0.25,1) ,default_size,"Are you sure?") : DrawText(240,218,GU_COLOR(1,1,1,1) ,default_size,"Are you sure?");
                saveSubMenuSelect == 1 ? DrawText(240,244,GU_COLOR(1,1,0.25,1) ,default_size,"Yes") : DrawText(240,244,GU_COLOR(1,1,1,1) ,default_size,"Yes");
                saveSubMenuSelect == 2 ? DrawText(240,269,GU_COLOR(1,1,0.25,1) ,default_size,"No") : DrawText(240,269,GU_COLOR(1,1,1,1) ,default_size,"No");
            }
            else
            {
                float buttonTextColor = 1.0f; // for left part
                if(saveFilesList.empty() == true)
                {
                    buttonTextColor = 0.5f;
                }

                loadSelectPos == 0 ? DrawText(120,231,GU_COLOR(1,1,0.25,1),default_size,"Play Selected World") : DrawText(120,231,GU_COLOR(buttonTextColor,buttonTextColor,buttonTextColor,1),default_size,"Play Selected World");
                loadSelectPos == 1 ? DrawText(67,264,GU_COLOR(1,1,0.25,1) ,default_size,"Rename") : DrawText(67,264,GU_COLOR(buttonTextColor,buttonTextColor,buttonTextColor,1) ,default_size,"Rename");
                loadSelectPos == 2 ? DrawText(172,264,GU_COLOR(1,1,0.25,1) ,default_size,"Delete") : DrawText(172,264,GU_COLOR(buttonTextColor,buttonTextColor,buttonTextColor,1) ,default_size,"Delete");
                loadSelectPos == 3 ? DrawText(360,231,GU_COLOR(1,1,0.25,1) ,default_size,"Create New World") : DrawText(360,231,GU_COLOR(1.0f,1.0f,1.0f,1) ,default_size,"Create New World");
                loadSelectPos == 4 ? DrawText(360,264,GU_COLOR(1,1,0.25,1) ,default_size,"Cancel") : DrawText(360,264,GU_COLOR(1.0f,1.0f,1.0f,1) ,default_size,"Cancel");
            }
            DrawText(240,24,GU_COLOR(1,1,1,1) ,default_size,"Host: Select World");		
        }
    }
    break;
    }

    // Button hints on the launcher pages the in-game bar cannot reach. Menu input is
    // the raw pad (not the settings' keybinds, which only apply in game), so these
    // icons name the physical buttons the menu code actually tests. The news page
    // (menuState 3) is deliberately absent: its only in-focus controls are the
    // Up/Down hints drawn inside the changelog box itself, and only while focused.
    if(menuState == 6)
    {
        const ButtonHints::Item hints[] = {
            {ButtonHints::Dpad, -1, "MOVE"},
            {ButtonHints::Cross, -1, "SELECT"},
        };
        ButtonHints::DrawHintBar(6.0f, 240.0f, hints, 2);
    }

    if(keyboard.active) keyboard.draw(mRender,field==WorldSeed ? "Seed" : field==Rename ? "Rename" : "Name");
    mRender->EndFrame();
}

// Is this path a world save?
//
// A world is identified on the card by ONE file: the tiny uncompressed header `Save/worldN.lms`
// (four bytes of version, the game mode, the locked flag, then the 50-byte name). Everything else
// that belongs to it hangs off that name -- `worldN.lmsc` is the gzipped world data and
// `worldN.lmsd/` is the streamed column directory.
//
// The test is the suffix, not a substring, and that distinction is the whole reason this function
// exists. The scanner used to reject only names containing ".lmsc" and accept everything else, so
// `Save/achievements.dat` -- which Achievements writes into the same folder -- went into the world
// list. It then got read as a header: its first bytes became a "version", the bytes after them a
// "name", and the select-world screen offered a world entry pointing at an achievements file.
// Selecting it loaded nothing recognisable. A file is a world when its name ENDS in ".lms" and not
// otherwise; `.lmsd` (a directory, already excluded by the regular-file check) and `.lmsc` do not
// end in it, and neither do any of the game's other `.dat` files.
static bool IsWorldSavePath(const std::string& path)
{
    // Shortest possible name is "x.lms".
    if(path.size() < 5)
        return false;

    std::string ext = path.substr(path.size() - 4);
    for(size_t i = 0; i < ext.size(); i++)
    {
        if(ext[i] >= 'A' && ext[i] <= 'Z')
            ext[i] = (char)(ext[i] - 'A' + 'a');
    }
    return ext == ".lms";
}

// Bytes on the card for one world: the header, the player file, the snapshot and every
// column. The player file alone is often under a kilobyte, which the old "/ 1024" showed as 0.
static int SaveBytes(const std::string& path)
{
    SceIoStat st;
    if(sceIoGetstat(SaveIoPath(path), &st) < 0 || st.st_size <= 0)
        return 0;
    return (int)st.st_size;
}

static int WorldStoredBytes(const std::string& lmsPath)
{
    int total = SaveBytes(lmsPath) + SaveBytes(lmsPath + "c") + SaveBytes(lmsPath + "t");

    char dir[512];
    std::string dname = lmsPath + "d";
    MC_ResolvePath(dname.c_str(), dir, (int)sizeof(dir));
    SceUID fd = sceIoDopen(dir);
    if(fd >= 0)
    {
        SceIoDirent ent;
        memset(&ent, 0, sizeof(ent));
        while(sceIoDread(fd, &ent) > 0)
        {
            if(ent.d_name[0] != '\0' && ent.d_name[0] != '.')
            {
                const bool isReg = FIO_S_ISREG(ent.d_stat.st_mode) || (ent.d_stat.st_attr & FIO_SO_IFREG) != 0;
                if(isReg && ent.d_stat.st_size > 0)
                    total += (int)ent.d_stat.st_size;
            }
            memset(&ent, 0, sizeof(ent));
        }
        sceIoDclose(fd);
    }
    return total;
}

static int StoredKB(int bytes)
{
    if(bytes <= 0)
        return 0;
    return (bytes + 1023) / 1024;
}

//additional functions
void StateMenu::ScanSaveFiles(const char* dirName)
{
    WorldThumbReleaseLoaded();
    //clear list with save files
    saveFilesList.clear();

    char dirPath[512];
    MC_ResolvePath(dirName, dirPath, (int)sizeof(dirPath));
    SceUID dir = sceIoDopen(dirPath);
    if (dir < 0)
    {
        // A new install has no Save folder. Returning here left nextSaveFileName
        // empty, so the world never got a place to write chunks, and walking away
        // deleted them. The folder is created when the world starts.
        nextSaveFileNumber = 1;
        nextSaveFileName = std::string(dirName) + "world1.lms";
        MC_DEBUG_LOG("save scan %s: folder missing (%08x), next=%s\n", dirPath, (unsigned)dir, nextSaveFileName.c_str());
        return;
    }

    SceIoDirent ent;
    memset(&ent, 0, sizeof(ent));
    while(sceIoDread(dir, &ent) > 0)
    {
        if(ent.d_name[0] == '\0' || ent.d_name[0] == '.')
        {
            memset(&ent, 0, sizeof(ent));
            continue;
        }

        // newlib stat() reports a mode sceIo did not fill the POSIX way, and S_ISREG then
        // rejected every real save. The kernel's own flags are what this walk trusts.
        const bool isDir = FIO_S_ISDIR(ent.d_stat.st_mode) || (ent.d_stat.st_attr & FIO_SO_IFDIR) != 0;
        const bool isReg = FIO_S_ISREG(ent.d_stat.st_mode) || (ent.d_stat.st_attr & FIO_SO_IFREG) != 0;
        if(isDir || !isReg)
        {
            memset(&ent, 0, sizeof(ent));
            continue;
        }

        std::string plik = dirName;
        plik += ent.d_name;

        if(!IsWorldSavePath(plik))
        {
            MC_DEBUG_LOG("save scan skip '%s': not a .lms name\n", plik.c_str());
            memset(&ent, 0, sizeof(ent));
            continue;
        }

        SaveFile newSaveFile;
        newSaveFile.fileName = plik;
        newSaveFile.saveVersion = 0;
        newSaveFile.compression = false;
        newSaveFile.worldGameMode = 0;
        newSaveFile.worldName[0] = '\0';
        newSaveFile.locked = false;
        newSaveFile.saveSize = 0;
        saveFilesList.push_back(newSaveFile);
        memset(&ent, 0, sizeof(ent));
    }

    sceIoDclose(dir);


    //now update all info in save files
    //
    // A header that cannot be read in full is not a world, so the entry is dropped rather than left
    // half-filled. That matters past the list itself: rename, delete and play all act on
    // saveFilesList[loadSavePos], and they read worldName/worldGameMode/locked straight out of it --
    // acting on uninitialised fields is how a broken list turns into a rename that writes rubbish
    // over a real save.
    for(unsigned int i = 0; i < saveFilesList.size(); )
    {
        bool headerOk = false;
        FILE * pFile;
        pFile = fopen(SaveIoPath(saveFilesList[i].fileName),"rb");

        if(pFile != NULL)
        {
            // The name is 50 bytes, so a full read returns 50, not 1. Comparing it with 1
            // dropped every real world and left the select screen empty.
            if(fread(&saveFilesList[i].saveVersion,sizeof(int),1,pFile) == 1 &&
               fread(&saveFilesList[i].worldGameMode,sizeof(char),1,pFile) == 1 &&
               fread(&saveFilesList[i].locked,sizeof(bool),1,pFile) == 1 &&
               fread(saveFilesList[i].worldName,sizeof(char),50,pFile) == 50)
            {
                // Version 1 is the oldest format still readable; anything below it is a file that
                // happened to end in ".lms" rather than a save.
                headerOk = (saveFilesList[i].saveVersion >= 1);
                saveFilesList[i].worldName[49] = '\0';
            }

            fclose(pFile);
        }

        if(!headerOk)
        {
            MC_DEBUG_LOG("save scan drop '%s': header unreadable\n", saveFilesList[i].fileName.c_str());
            saveFilesList.erase(saveFilesList.begin() + i);
            continue;
        }

        if(saveFilesList[i].saveVersion >= 2)
            saveFilesList[i].compression = true;
        else
            saveFilesList[i].compression = false;

        saveFilesList[i].saveSize = WorldStoredBytes(saveFilesList[i].fileName);
        i++;
    }

    //set next save name and numer
    nextSaveFileNumber = saveFilesList.size() + 1;
    {
        MC_DEBUG_LOG("save scan %s: %d world(s)\n", dirName, (int)saveFilesList.size());
        for(unsigned int i = 0; i < saveFilesList.size(); i++)
            MC_DEBUG_LOG("  world %d: %s version=%d name='%s'\n", (int)i,
                         saveFilesList[i].fileName.c_str(), saveFilesList[i].saveVersion,
                         saveFilesList[i].worldName);
    }
    {
        //ride thru all saves and check if i can use new name
        char liczba[3];
        sprintf(liczba,"%d",nextSaveFileNumber);
        nextSaveFileName = "Save/world";
        nextSaveFileName += liczba;
        nextSaveFileName += ".lms";

        for(unsigned int i = 0; i < saveFilesList.size(); i++)
        {
            if(nextSaveFileName.compare(saveFilesList[i].fileName) == 0)
            {
                nextSaveFileNumber+=1;
                char liczba[3];
                sprintf(liczba,"%d",nextSaveFileNumber);
                nextSaveFileName = "Save/world";
                nextSaveFileName += liczba;
                nextSaveFileName += ".lms";
            }
        }
    }
}

static bool SkinFileName(const char* name);

struct SkinVert
{
    float u, v, x, y, z;
};

struct SkinMeshVert
{
    float u, v;
    unsigned int color;
    float x, y, z;
};

struct SkinColorVert
{
    unsigned int color;
    float x, y, z;
};

static std::vector<Aurora::Graphics::Image*> sSkinIcons;
static Aurora::Graphics::Image* sSkinPreview = NULL;
static int sSkinPreviewFor = -2;
static SkinMeshVert* sPlayerMesh = NULL;
static int sPlayerMeshCount = 0;

static void FreeSkinImage(Aurora::Graphics::Image* image)
{
    if(image == NULL)
        return;
    if(image->ImageData != NULL && image->vRam == 0)
        free(image->ImageData);
    delete image;
}

static void ClearSkinPreviews()
{
    for(size_t i = 0; i < sSkinIcons.size(); i++)
        FreeSkinImage(sSkinIcons[i]);
    sSkinIcons.clear();
    FreeSkinImage(sSkinPreview);
    sSkinPreview = NULL;
    sSkinPreviewFor = -2;
}

// A front view of the whole figure, 16x32, the way the grid tiles show it. Classic sheets have one
// arm and one leg; the character's left side is that strip mirrored.
static Aurora::Graphics::Image* MakeBodyIcon(Aurora::Graphics::Image* sheet)
{
    if(sheet == NULL || sheet->Swizzle != 0 || sheet->ImageData == NULL)
        return NULL;
    const int w = 16;
    const int h = 32;
    unsigned int* src = (unsigned int*)sheet->ImageData;
    int stride = sheet->power2Width;
    unsigned int* dst = (unsigned int*)memalign(16, w * h * 4);
    if(dst == NULL)
        return NULL;
    memset(dst, 0, w * h * 4);

    // sx, sy, width, height, dx, dy, mirrored
    const int part[6][7] = {
        {8,  8,  8, 8,  4,  0,  0},
        {20, 20, 8, 12, 4,  8,  0},
        {44, 20, 4, 12, 0,  8,  0},
        {44, 20, 4, 12, 12, 8,  1},
        {4,  20, 4, 12, 4,  20, 0},
        {4,  20, 4, 12, 8,  20, 1}
    };
    for(int p = 0; p < 6; p++)
    {
        for(int y = 0; y < part[p][3]; y++)
        {
            for(int x = 0; x < part[p][2]; x++)
            {
                int sx = part[p][6] ? (part[p][0] + part[p][2] - 1 - x) : (part[p][0] + x);
                dst[(part[p][5] + y) * w + part[p][4] + x] = src[(part[p][1] + y) * stride + sx];
            }
        }
    }
    sceKernelDcacheWritebackInvalidateRange(dst, w * h * 4);
    Aurora::Graphics::Image* icon = new Aurora::Graphics::Image();
    icon->Width = w;
    icon->Height = h;
    icon->power2Width = w;
    icon->power2Height = h;
    icon->vRam = 0;
    icon->ColorMode = GU_PSM_8888;
    icon->Swizzle = 0;
    icon->ImageData = (unsigned short*)dst;
    return icon;
}

static unsigned int SkinShade(float level)
{
    int c = (int)(level * 255.0f);
    return 0xFF000000u | ((unsigned int)c << 16) | ((unsigned int)c << 8) | (unsigned int)c;
}

// Four corners in the order bottom-left, bottom-right, top-right, top-left as seen from outside
// the face, so the texture is never mirrored by the corner order.
static void AddSkinFace(std::vector<SkinMeshVert>& verts, float u, float v, float uw, float vh, unsigned int color,
    float x0, float y0, float z0, float x1, float y1, float z1,
    float x2, float y2, float z2, float x3, float y3, float z3)
{
    float u0 = u / 64.0f;
    float v0 = v / 32.0f;
    float u1 = (u + uw) / 64.0f;
    float v1 = (v + vh) / 32.0f;
    SkinMeshVert corner[4];
    corner[0].u = u0; corner[0].v = v1; corner[0].x = x0; corner[0].y = y0; corner[0].z = z0;
    corner[1].u = u1; corner[1].v = v1; corner[1].x = x1; corner[1].y = y1; corner[1].z = z1;
    corner[2].u = u1; corner[2].v = v0; corner[2].x = x2; corner[2].y = y2; corner[2].z = z2;
    corner[3].u = u0; corner[3].v = v0; corner[3].x = x3; corner[3].y = y3; corner[3].z = z3;
    for(int i = 0; i < 4; i++)
        corner[i].color = color;
    int order[6] = {0, 1, 2, 0, 2, 3};
    for(int i = 0; i < 6; i++)
        verts.push_back(corner[order[i]]);
}

// The figure faces +Z. Its right side is -X. The sheet is laid out right side, front, left side,
// back, so each face's left texture edge is the edge it shares with the face before it.
static void AddSkinBox(std::vector<SkinMeshVert>& verts, float u, float v, float x, float y, float z,
    float w, float h, float d, bool mirrored)
{
    const float s = 1.0f / 16.0f;
    float x0 = x * s, y0 = y * s, z0 = z * s;
    float x1 = (x + w) * s, y1 = (y + h) * s, z1 = (z + d) * s;
    size_t first = verts.size();

    AddSkinFace(verts, u + d, v + d, w, h, SkinShade(0.9f),
        x0, y0, z1,  x1, y0, z1,  x1, y1, z1,  x0, y1, z1);
    AddSkinFace(verts, u + d + w + d, v + d, w, h, SkinShade(0.9f),
        x1, y0, z0,  x0, y0, z0,  x0, y1, z0,  x1, y1, z0);
    AddSkinFace(verts, u, v + d, d, h, SkinShade(0.72f),
        x0, y0, z0,  x0, y0, z1,  x0, y1, z1,  x0, y1, z0);
    AddSkinFace(verts, u + d + w, v + d, d, h, SkinShade(0.72f),
        x1, y0, z1,  x1, y0, z0,  x1, y1, z0,  x1, y1, z1);
    AddSkinFace(verts, u + d, v, w, d, SkinShade(1.0f),
        x0, y1, z1,  x1, y1, z1,  x1, y1, z0,  x0, y1, z0);
    AddSkinFace(verts, u + d + w, v, w, d, SkinShade(0.55f),
        x0, y0, z0,  x1, y0, z0,  x1, y0, z1,  x0, y0, z1);

    if(mirrored)
    {
        float centre = x0 + x1;
        for(size_t i = first; i < verts.size(); i++)
            verts[i].x = centre - verts[i].x;
    }
}

static void BuildPlayerMesh()
{
    if(sPlayerMesh != NULL)
        return;
    std::vector<SkinMeshVert> verts;
    AddSkinBox(verts, 0, 0, -4, 24, -4, 8, 8, 8, false);
    AddSkinBox(verts, 16, 16, -4, 12, -2, 8, 12, 4, false);
    AddSkinBox(verts, 40, 16, -8, 12, -2, 4, 12, 4, false);
    AddSkinBox(verts, 40, 16, 4, 12, -2, 4, 12, 4, true);
    AddSkinBox(verts, 0, 16, -4, 0, -2, 4, 12, 4, false);
    AddSkinBox(verts, 0, 16, 0, 0, -2, 4, 12, 4, true);
    sPlayerMeshCount = (int)verts.size();
    sPlayerMesh = (SkinMeshVert*)memalign(16, verts.size() * sizeof(SkinMeshVert));
    if(sPlayerMesh == NULL)
    {
        sPlayerMeshCount = 0;
        return;
    }
    memcpy(sPlayerMesh, &verts[0], verts.size() * sizeof(SkinMeshVert));
    sceKernelDcacheWritebackInvalidateRange(sPlayerMesh, verts.size() * sizeof(SkinMeshVert));
}

// The GE reads vertices after the call returns, so they come from the display list, never the stack.
static void DrawScreenRect(float x, float y, float w, float h, unsigned int color)
{
    SkinColorVert* v = (SkinColorVert*)sceGuGetMemory(2 * sizeof(SkinColorVert));
    v[0].color = color; v[0].x = x;     v[0].y = y;     v[0].z = 0;
    v[1].color = color; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    sceGuEnable(GU_TEXTURE_2D);
}

static void BindSheet(Aurora::Graphics::Image* sheet)
{
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(sheet->ColorMode, 0, 0, sheet->Swizzle);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    // texture-manager default: UVs are normalised, so the scale must be 1. Leaving whatever
    // the previous draw left here is what made a skin icon sample one texel and stretch it.
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexImage(0, sheet->power2Width, sheet->power2Height, sheet->power2Width, sheet->ImageData);

	// These draws use sceGuDrawArray, which does not upload sceGum's matrices to the GE the way
	// sceGumDrawArray would. Skin previews leave a perspective view behind, so restate 2D and
	// flush it here or the icons land wherever the last 3D projection put them. Depth and cull
	// have to go too: the panorama leaves both on, and either one hides the quad completely.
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

static void DrawIconQuad(Aurora::Graphics::Image* icon, float x, float y, float w, float h)
{
    if(icon == NULL || icon->ImageData == NULL)
        return;
    BindSheet(icon);
    // Normalised over the POWER-OF-TWO allocation, which is what the GE samples. Passing
    // icon->Width here (the old code) asked for 16 whole textures across the quad, which
    // CLAMP resolved into a single stretched texel column -- the "blurry skin" tiles.
    SkinVert* v = (SkinVert*)sceGuGetMemory(2 * sizeof(SkinVert));
    v[0].u = 0; v[0].v = 0; v[0].x = x; v[0].y = y; v[0].z = 0;
    v[1].u = (float)icon->Width / (float)icon->power2Width;
    v[1].v = (float)icon->Height / (float)icon->power2Height;
    v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, v);
    TextureManager::Instance()->InvalidateCurrentTexture();
}

// One 16x16 cell of a texture-manager sheet, centred on whole pixels (the cells are 1:1 pixel art),
// turned clockwise by quarterTurns.
static void DrawSheetCell(int texture, int cellU, int cellV, float cx, float cy, int quarterTurns)
{
    TextureManager* tm = TextureManager::Instance();
    if(texture < 0 || texture >= (int)tm->Images.size())
        return;
    Aurora::Graphics::Image* sheet = tm->Images[texture];
    if(sheet == NULL || sheet->ImageData == NULL)
        return;
    BindSheet(sheet);

    float x0 = floorf(cx + 0.5f) - 8.0f;
    float y0 = floorf(cy + 0.5f) - 8.0f;
    float sx[4] = {x0, x0 + 16, x0 + 16, x0};
    float sy[4] = {y0, y0, y0 + 16, y0 + 16};
    // Normalised over the power-of-two allocation: texScale is 1 and the GE samples the padded
    // texture, so raw sheet pixels would clamp to a single texel.
    const float iw = (float)sheet->power2Width;
    const float ih = (float)sheet->power2Height;
    float su[4] = {(float)cellU / iw, (float)(cellU + 16) / iw,
                   (float)(cellU + 16) / iw, (float)cellU / iw};
    float sv[4] = {(float)cellV / ih, (float)cellV / ih,
                   (float)(cellV + 16) / ih, (float)(cellV + 16) / ih};
    int order[6] = {0, 1, 2, 0, 2, 3};
    SkinVert* v = (SkinVert*)sceGuGetMemory(6 * sizeof(SkinVert));
    for(int i = 0; i < 6; i++)
    {
        int corner = order[i];
        int from = (corner - quarterTurns + 8) % 4;
        v[i].u = su[from]; v[i].v = sv[from];
        v[i].x = sx[corner]; v[i].y = sy[corner]; v[i].z = 0;
    }
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDisable(GU_CULL_FACE);
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, v);
    sceGuEnable(GU_CULL_FACE);
    sceGuDisable(GU_BLEND);
    TextureManager::Instance()->InvalidateCurrentTexture();
}

static std::string SkinShortName(const std::string& name, size_t longest, bool upper)
{
    std::string label = name;
    if(label.size() > 4)
    {
        std::string ext = label.substr(label.size() - 4);
        if(ext == ".png" || ext == ".PNG")
            label = label.substr(0, label.size() - 4);
    }
    if(label.size() > longest)
        label = label.substr(0, longest);
    if(upper)
    {
        for(size_t i = 0; i < label.size(); i++)
        {
            if(label[i] >= 'a' && label[i] <= 'z')
                label[i] = (char)(label[i] - 'a' + 'A');
        }
    }
    return label;
}

static void DrawFrame(float x, float y, float w, float h, float t, unsigned int color)
{
    DrawScreenRect(x, y, w, t, color);
    DrawScreenRect(x, y + h - t, w, t, color);
    DrawScreenRect(x, y + t, t, h - 2 * t, color);
    DrawScreenRect(x + w - t, y + t, t, h - 2 * t, color);
}

void StateMenu::BuildSkinIcons()
{
    ClearSkinPreviews();
    for(int i = 0; i < (int)skinList.size(); i++)
    {
        const char* name = (skinList[i] == "Steve") ? "Steve" : skinList[i].c_str();
        Aurora::Graphics::Image* sheet = TextureHelper::Instance()->LoadPlayerSkinImage(name, 0);
        sSkinIcons.push_back(MakeBodyIcon(sheet));
        FreeSkinImage(sheet);
    }
}

void StateMenu::DrawSkinStage()
{
    // LCE two-pane layout, inside the shared column: skin grid on the left, the live model
    // on the right, and the two actions as column-aligned footer buttons. Every edge below
    // comes from kColX/kColW or from the grid arithmetic, so nothing floats out of its plate
    // the way the old 0.45-scaled sprite buttons did.
    const int columns = 4;
    const int rows = 3;
    const float gridX = 64.0f;
    const float gridY = 48.0f;
    const float tileW = 44.0f;
    const float tileH = 56.0f;
    const float stepX = 50.0f;
    const float stepY = 62.0f;
    const float viewX = 274.0f;
    const float viewY = 44.0f;
    const float viewW = 148.0f;
    const float viewH = 148.0f;
    const float btnW = (MenuChrome::kColW - 8.0f) * 0.5f;

    MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
    MenuChrome::DrawHeader();

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();

    int count = (int)skinList.size();
    const char* equipped = TextureHelper::Instance()->PlayerSkinName();

    // Grid plate and preview plate, sized from the tile arithmetic rather than guessed.
    // The grid ends at 230 so it stops clear of the footer buttons at 232 instead of running 4px
    // under them.
    MenuChrome::DrawPatch(MenuChrome::PanelDark, gridX - 8.0f, gridY - 8.0f,
        columns * stepX - (stepX - tileW) + 16.0f, rows * stepY - (stepY - tileH) + 10.0f);
    MenuChrome::DrawPatch(MenuChrome::PanelDark, viewX - 6.0f, viewY - 6.0f,
        viewW + 12.0f, 192.0f);
    DrawScreenRect(viewX, viewY, viewW, viewH, GU_RGBA(14, 16, 14, 230));

    int equippedIndex = 0;
    for(int i = 0; i < count; i++)
    {
        if(equipped != NULL && skinList[i] == equipped)
            equippedIndex = i;
    }

    for(int shown = 0; shown < columns * rows; shown++)
    {
        int index = skinStart * columns + shown;
        if(index >= count)
    break;
        const float x = gridX + (shown % columns) * stepX;
        const float y = gridY + (shown / columns) * stepY;

        // Recessed LCE slot, then the focused/equipped state drawn ON the slot rather than
        // as a loose yellow rectangle around it.
        MenuChrome::DrawPatch(index == skinPos ? MenuChrome::BtnBlue : MenuChrome::Slot,
            x, y, tileW, tileH);

        if(index < (int)sSkinIcons.size())
        {
            // Body icon is 16x32 pixels; drawn at 2x, centred in the slot with room for the
            // equipped tick under it.
            DrawIconQuad(sSkinIcons[index], x + (tileW - 24.0f) * 0.5f, y + 3.0f, 24.0f, 48.0f);
        }

        if(index == equippedIndex)
            MenuChrome::DrawPatch(MenuChrome::Check, x + tileW - 15.0f, y + tileH - 15.0f, 12.0f, 12.0f);
    }

    // The preview pane has no focus ring any more: it is always showing the highlighted skin, and
    // turning the figure works from the grid too. A ring here only made it look selectable.

    // Actions: two column-aligned footer buttons, exactly like every other screen's footer,
    // instead of the 0.45-scaled sprites that used to sit under the preview. skinFocus == 1 is
    // the footer row now (skinTab picks which of the two is lit); the preview is not a stop.
    MenuChrome::DrawPatch(skinFocus == 1 && skinTab == 0 ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
        MenuChrome::kColX, MenuChrome::kFooterY, btnW, MenuChrome::kFooterH);
    MenuChrome::DrawPatch(skinFocus == 1 && skinTab == 1 ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
        MenuChrome::kColX + btnW + 8.0f, MenuChrome::kFooterY, btnW, MenuChrome::kFooterH);

    if(skinPos != sSkinPreviewFor)
    {
        FreeSkinImage(sSkinPreview);
        sSkinPreview = NULL;
        sSkinPreviewFor = skinPos;
        if(skinPos >= 0 && skinPos < count)
        {
            const char* name = (skinList[skinPos] == "Steve") ? "Steve" : skinList[skinPos].c_str();
            sSkinPreview = TextureHelper::Instance()->LoadPlayerSkinImage(name, 1);
        }
    }

    if(sSkinPreview != NULL && sSkinPreview->ImageData != NULL)
    {
        BuildPlayerMesh();
        if(sPlayerMesh != NULL)
        {
            // Depth decides which face is in front, so the faces can be submitted in any order and
            // with culling off. Writes have to be on for that; the menu does not promise either.
            sceGuEnable(GU_DEPTH_TEST);
            sceGuDepthFunc(GU_GEQUAL);
            sceGuDepthMask(0);
            sceGuDisable(GU_CULL_FACE);
            sceGuDisable(GU_BLEND);
            sceGuEnable(GU_ALPHA_TEST);
            sceGuAlphaFunc(GU_GREATER, 0x10, 0xff);
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(sSkinPreview->ColorMode, 0, 0, sSkinPreview->Swizzle);
            sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
            sceGuTexFilter(GU_NEAREST, GU_NEAREST);
            sceGuTexWrap(GU_CLAMP, GU_CLAMP);
            sceGuTexImage(0, sSkinPreview->power2Width, sSkinPreview->power2Height, sSkinPreview->power2Width, sSkinPreview->ImageData);
            sceGuColor(0xFFFFFFFF);
            // sceGuScissor takes x, y, WIDTH, HEIGHT (not right/bottom), so the preview's box is
            // its size less the 2px inset on each side. Passing the right edge as the width made
            // the clip start at viewX and run to viewX + (viewX + viewW), i.e. past the slot.
            sceGuScissor((int)viewX + 2, (int)viewY + 2,
                (int)viewW - 4, (int)viewH - 4);

            // About 125 px tall, raised clear of the hint line, looking slightly down at it.
            sceGumMatrixMode(GU_PROJECTION);
            sceGumLoadIdentity();
            sceGumPerspective(28.0f, 480.0f / 272.0f, 0.5f, 30.0f);
            sceGumMatrixMode(GU_VIEW);
            sceGumLoadIdentity();
            sceGumMatrixMode(GU_MODEL);
            sceGumLoadIdentity();
            // Smaller framing than before: the preview pane is now 148 wide inside the shared
            // column rather than 200, so the camera is pulled back to keep the whole figure in it.
            ScePspFVector3 place = {2.2f, 0.49f, -10.4f};
            sceGumTranslate(&place);
            sceGumRotateX(0.14f);
            sceGumRotateY(skinSpin);
            ScePspFVector3 centre = {0.0f, -1.0f, 0.0f};
            sceGumTranslate(&centre);
            sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, sPlayerMeshCount, 0, sPlayerMesh);

            sceGuScissor(0, 0, 480, 272);
            sceGuDisable(GU_ALPHA_TEST);
            sceGuEnable(GU_CULL_FACE);
            mRender->SetOrtho(0, 0, 0, 0, 0, 0);
            TextureManager::Instance()->InvalidateCurrentTexture();
            sceGuDisable(GU_DEPTH_TEST);
            sceGuEnable(GU_BLEND);
            sceGuColor(GU_COLOR(1, 1, 1, 1));
        }
    }

    // L and R beside the figure: they are what turns it, and nothing on screen said so. Each sits in
    // the empty margin between the pane's edge and the figure (which is ~58px wide at its widest),
    // level with its middle, so neither can cover it.
    sceGuEnable(GU_BLEND);
    sceGuColor(GU_COLOR(1, 1, 1, 1));
    {
        const float iconY = viewY + viewH * 0.5f - 8.0f;
        ButtonHints::DrawIcon(ButtonHints::L, viewX + 10.0f, iconY);
        ButtonHints::DrawIcon(ButtonHints::R, viewX + viewW - 26.0f, iconY);
    }

    // Text over the stage would fail the depth test against the figure.
        sceGuDisable(GU_BLEND);
    sceGuDisable(GU_DEPTH_TEST);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
        GU_COLOR(0.12f, 0.12f, 0.14f, 1), default_size, "Skins");

    // Row counter in the header band, right-aligned. It used to sit at y=202 inside the band
    // below the preview, which is where the name and status now go, and three lines in 38px
    // is not a fit. The header has the room and it is where a page indicator belongs anyway.
    int totalRows = (count + columns - 1) / columns;
    if(totalRows > rows)
        DrawTextRight((int)(MenuChrome::kColX + MenuChrome::kColW - 10.0f),
            MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7, default_small_size),
            GU_COLOR(0.30f, 0.30f, 0.32f, 1), default_small_size,
            "%d/%d", skinStart + 1, totalRows - rows + 1);

    if(skinPos >= 0 && skinPos < count)
    {
        // The whole name, not a 16-character stub; the caption scrolls if a long file name does
        // not fit the pane.
        std::string name = SkinShortName(skinList[skinPos], 48, true);

        std::string status;
        unsigned int statusCol = GU_COLOR(0.82f, 0.82f, 0.82f, 1);
        if(skinMessage.size() > 0)
        {
            status = skinMessage;
            statusCol = GU_COLOR(1, 0.8f, 0.4f, 1);
        }
        else if(equipped != NULL && skinList[skinPos] == equipped)
        {
            status = "Equipped";
            statusCol = GU_COLOR(1, 1, 0.35f, 1);
        }
        else if(skinList[skinPos] == "Steve")
            status = "Built in";
        else
            status = "Skins folder";

        // One caption, centred in the band between the bottom of the player cut (viewY + viewH)
        // and the bottom edge of the main panel: that is the gap the console puts "STEVE
        // Equipped" in. Name and status are measured as a pair and placed around the pane's
        // centre, so the composite reads as a single centred line rather than two stacked ones
        // straddling the panel border the way the old 213/223 pair did.
        const float panelBottom = viewY - 6.0f + 192.0f;
        const int bandTop = (int)(viewY + viewH);
        const int bandH = (int)panelBottom - bandTop;
        const int capTop = bandTop + (bandH - 10) / 2;
        const int capY = MenuChrome::BaselineFromTop(capTop, default_small_size);

        mRender->SetFontStyle(default_small_size, GU_COLOR(1, 1, 1, 1), 0, 0x00000200);
        const int nameW = mRender->GetTextWidth(name.c_str());
        mRender->SetFontStyle(default_small_size, statusCol, 0, 0x00000200);
        const int statusW = mRender->GetTextWidth(status.c_str());

        const int gap = 7;
        const int total = nameW + gap + statusW;
        const int innerW = (int)viewW - 8;

        if(total <= innerW)
        {
            const int startX = (int)viewX + ((int)viewW - total) / 2;
            TextScroll::Draw(mRender, kScrollSkinName, startX, capY, nameW + 1,
                default_small_size, GU_COLOR(1, 1, 1, 1), TextScroll::kLeft, name.c_str());
            TextScroll::Draw(mRender, kScrollSkinStatus, startX + nameW + gap, capY, statusW + 1,
                default_small_size, statusCol, TextScroll::kLeft, status.c_str());
            }
            else
            {
            // Does not fit: scroll the whole caption as one line so the status is never cut off
            // entirely, and keep the status colour for the whole line.
            std::string caption = name + "  " + status;
            TextScroll::Draw(mRender, kScrollSkinName, (int)viewX, capY, innerW,
                default_small_size, statusCol, TextScroll::kCenter, caption.c_str());
        }
    }

    // Label colour follows the plate: white on the focused blue button, dark on the grey one.
    // Both used to be white, which made the unfocused button's label vanish into the light face.
    const bool equipLit = (skinFocus == 1 && skinTab == 0);
    const bool importLit = (skinFocus == 1 && skinTab == 1);
    DrawText((int)(MenuChrome::kColX + btnW * 0.5f), MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
        equipLit ? GU_COLOR(1, 1, 1, 1) : GU_COLOR(0.14f, 0.14f, 0.16f, 1), default_size, "Equip");
    DrawText((int)(MenuChrome::kColX + btnW + 8.0f + btnW * 0.5f), MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
        importLit ? GU_COLOR(1, 1, 1, 1) : GU_COLOR(0.14f, 0.14f, 0.16f, 1), default_size, "Import");

    sceGuEnable(GU_DEPTH_TEST);
}

void StateMenu::OpenSkinImport()
{
    skinBrowsePath = "ms0:/";
    ScanSkinImport();
    if(skinBrowseNames.empty())
    {
        skinBrowsePath = "ef0:/";
        ScanSkinImport();
        if(skinBrowseNames.empty())
        {
            skinBrowsePath = "ms0:/";
            skinMessage = "Nothing to import on the memory stick";
        }
    }
    skinBrowsePos = 0;
    skinBrowseStart = 0;
    menuState = 14;
}

void StateMenu::ScanSkinImport()
{
    skinBrowseNames.clear();
    skinBrowseDir.clear();
    skinBrowsePos = 0;
    skinBrowseStart = 0;

    SceUID dir = sceIoDopen(skinBrowsePath.c_str());
    if(dir < 0)
        return;

    SceIoDirent ent;
    int kept = 0;
    while(kept < 180)
    {
        memset(&ent, 0, sizeof(ent));
        if(sceIoDread(dir, &ent) <= 0)
            break;
        if(ent.d_name[0] == '.')
            continue;
        std::string child = skinBrowsePath + ent.d_name;
        SceUID sub = sceIoDopen(child.c_str());
        if(sub >= 0)
        {
            sceIoDclose(sub);
            skinBrowseNames.push_back(ent.d_name);
            skinBrowseDir.push_back(1);
            kept++;
            continue;
        }
        if(SkinFileName(ent.d_name))
        {
            skinBrowseNames.push_back(ent.d_name);
            skinBrowseDir.push_back(0);
            kept++;
        }
    }
    sceIoDclose(dir);
}

void StateMenu::ImportHighlightedSkin()
{
    if(skinBrowsePos < 0 || skinBrowsePos >= (int)skinBrowseNames.size())
        return;
    if(skinBrowseDir[skinBrowsePos])
        return;

    const std::string& base = skinBrowseNames[skinBrowsePos];
    std::string src = skinBrowsePath + base;
    std::string dst = std::string("Skins/") + base;

    SceUID in = sceIoOpen(src.c_str(), PSP_O_RDONLY, 0);
    if(in < 0)
    {
        skinMessage = "Could not read that file";
        menuState = 13;
        return;
    }
    SceUID out = sceIoOpen(dst.c_str(), PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if(out < 0)
    {
        sceIoClose(in);
        skinMessage = "Could not copy into Skins";
        menuState = 13;
        return;
    }

    char block[4096];
    int total = 0;
    bool tooBig = false;
    while(1)
    {
        int got = sceIoRead(in, block, sizeof(block));
        if(got < 0)
        {
            tooBig = true;
            break;
        }
        if(got == 0)
            break;
        total += got;
        if(total > 256 * 1024)
        {
            tooBig = true;
            break;
        }
        if(sceIoWrite(out, block, got) != got)
        {
            tooBig = true;
            break;
        }
    }
    sceIoClose(in);
    sceIoClose(out);

    if(tooBig)
    {
        sceIoRemove(dst.c_str());
        skinMessage = "That file is not a skin";
        menuState = 13;
        return;
    }

    if(TextureHelper::Instance()->SetPlayerSkin(base.c_str()) == false)
    {
        sceIoRemove(dst.c_str());
        skinMessage = "That file is not a 64x32 or 64x64 skin";
        menuState = 13;
        return;
    }

    ScanSkins();
    skinPos = 0;
    for(int i = 0; i < (int)skinList.size(); i++)
    {
        if(skinList[i] == base)
            skinPos = i;
    }
    skinMessage = std::string("Imported ") + base;
    menuState = 13;
}

// A footer made of button prompts instead of two plates that look pressable and are not: the
// console's browse screens end in a legend, and "Open / Back" plates on a page where Left and Right
// do nothing promised a choice that was never there.
static void DrawFooterHints(const ButtonHints::Item* items, int count)
{
    MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX, MenuChrome::kFooterY,
        MenuChrome::kColW, MenuChrome::kFooterH);
    sceGuEnable(GU_BLEND);
    sceGuColor(GU_COLOR(1, 1, 1, 1));
    const float w = (float)ButtonHints::HintBarWidth(items, count);
    // DrawHintBar drops the icons 4px below the y it is given. The footer passes the top of
    // the 16px icon, so that drop has to be taken back out or the prompts sit on the bottom edge.
    ButtonHints::DrawHintBar(MenuChrome::kColCX - w * 0.5f,
        MenuChrome::kFooterY + (MenuChrome::kFooterH - 16.0f) * 0.5f - 4.0f, items, count);
                sceGuDisable(GU_BLEND);
}

void StateMenu::DrawSkinImport()
{
    // Same column and same footer geometry as the skins grid, so stepping between the two
    // screens does not shift a single edge.
    const float btnW = (MenuChrome::kColW - 8.0f) * 0.5f;

    MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
    MenuChrome::DrawHeader();

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();

    MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
        MenuChrome::kColW + 12.0f, 186.0f);

    const float rowTop = 60.0f;
    const float rowH = 26.0f;
    const float rowStep = 28.0f;
    const int visible = 5;
    int shown = 0;
    const float listW = MenuChrome::kColW - 14.0f;
    for(int i = skinBrowseStart; i < (int)skinBrowseNames.size() && shown < visible; i++, shown++)
    {
        const float rowY = rowTop + shown * rowStep;
        MenuChrome::DrawRowAt(i == skinBrowsePos, MenuChrome::kColX, rowY, listW, rowH);
    }

    MenuChrome::DrawScrollbar(MenuChrome::CenteredScrollX(MenuChrome::kColX + listW, MenuChrome::kColX + MenuChrome::kColW + 6.0f),
        rowTop, visible * rowStep - 2.0f, skinBrowseStart, visible, (int)skinBrowseNames.size());

    {
        const bool onDir = skinBrowsePos >= 0 && skinBrowsePos < (int)skinBrowseNames.size() &&
                           skinBrowseDir[skinBrowsePos];
        ButtonHints::Item hints[2] = {
            { ButtonHints::Cross,  -1, onDir ? "OPEN" : "IMPORT" },
            { ButtonHints::Circle, -1, "BACK" } };
        DrawFooterHints(hints, 2);
    }

    sceGuDisable(GU_BLEND);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
        GU_COLOR(0.12f, 0.12f, 0.14f, 1), default_size, "Import Skin");

    const char* path = skinBrowsePath.c_str();
    if(skinBrowsePath.size() > 52)
        path = skinBrowsePath.c_str() + skinBrowsePath.size() - 52;
    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(44, default_small_size),
        GU_COLOR(0.72f, 0.72f, 0.72f, 1), default_small_size, "%s", path);

    shown = 0;
    for(int i = skinBrowseStart; i < (int)skinBrowseNames.size() && shown < visible; i++, shown++)
    {
        const int rowY = (int)(rowTop + shown * rowStep + 8.0f);
        unsigned int color = (i == skinBrowsePos) ? GU_COLOR(1, 1, 1, 1) : GU_COLOR(0.86f, 0.86f, 0.86f, 1);
        std::string label = skinBrowseNames[i];
        if(skinBrowseDir[i])
            label += "/";
        // No truncation: a long file name scrolls inside the row. Cutting it at 30 characters
        // made two different skins look like the same file.
        const int labelW = (int)listW - 10 - 24;
        TextScroll::Draw(mRender, kScrollBrowse + shown, (int)MenuChrome::kColX + 10,
            MenuChrome::BaselineFromTop(rowY, default_small_size), labelW, default_small_size,
            color, TextScroll::kLeft, label.c_str());
        if(skinBrowseDir[i])
            MenuChrome::DrawPatch(MenuChrome::ArrowRight,
                MenuChrome::kColX + listW - 16.0f, rowTop + shown * rowStep + 7.0f,
                10.0f, 10.0f);
    }
    if(skinBrowseNames.empty())
        DrawText(MenuChrome::kColCX, 140, GU_COLOR(0.8f, 0.8f, 0.8f, 1), default_size,
            "No skins in this folder");

        sceGuEnable(GU_DEPTH_TEST);
}

// ---------------------------------------------------------------------------------------------
// Texture pack import. A pack is a folder under Assets/Textures with terrain.png at its root and
// whatever else it overrides below it (gui/, item/, ...); anything it leaves out falls back to the
// default pack (TextureHelper::PackArtPath), so a partial pack is a valid pack.
// ---------------------------------------------------------------------------------------------
static bool PackIsDir(const std::string& path)
{
    SceUID d = sceIoDopen(path.c_str());
    if(d < 0)
        return false;
    sceIoDclose(d);
    return true;
}

static bool PackFileExists(const std::string& path)
{
    SceIoStat st;
    memset(&st, 0, sizeof(st));
    return sceIoGetstat(path.c_str(), &st) >= 0;
}

static void PackListDir(const std::string& dir, std::vector<std::string>& names)
{
    names.clear();
    SceUID d = sceIoDopen(dir.c_str());
    if(d < 0)
        return;
    SceIoDirent e;
    for(;;)
    {
        memset(&e, 0, sizeof(e));
        if(sceIoDread(d, &e) <= 0)
            break;
        if(e.d_name[0] == '.')
            continue;
        names.push_back(e.d_name);
    }
    sceIoDclose(d);
}

static void PackRemoveTree(const std::string& dir)
{
    std::vector<std::string> names;
    PackListDir(dir, names);
    for(size_t i = 0; i < names.size(); i++)
    {
        const std::string child = dir + "/" + names[i];
        if(PackIsDir(child))
            PackRemoveTree(child);
        else
            sceIoRemove(child.c_str());
    }
    sceIoRmdir(dir.c_str());
}

struct PackCopyBudget
{
    int bytes;
    int files;
};
static const int kPackMaxBytes = 24 * 1024 * 1024;   // the biggest bundled pack is a fraction of this
static const int kPackMaxFiles = 800;
static const int kPackMaxDepth = 4;

static bool PackCopyFile(const std::string& src, const std::string& dst, PackCopyBudget& budget)
{
    static char block[16384];
    SceUID in = sceIoOpen(src.c_str(), PSP_O_RDONLY, 0);
    if(in < 0)
        return false;
    SceUID out = sceIoOpen(dst.c_str(), PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if(out < 0)
    {
        sceIoClose(in);
        return false;
    }
    bool ok = true;
    for(;;)
    {
        int got = sceIoRead(in, block, sizeof(block));
        if(got < 0) { ok = false; break; }
        if(got == 0) break;
        budget.bytes += got;
        if(budget.bytes > kPackMaxBytes) { ok = false; break; }
        if(sceIoWrite(out, block, got) != got) { ok = false; break; }
    }
    sceIoClose(in);
    sceIoClose(out);
    return ok;
}

static bool PackCopyTree(const std::string& src, const std::string& dst, int depth, PackCopyBudget& budget)
{
    if(depth > kPackMaxDepth)
        return false;
    sceIoMkdir(dst.c_str(), 0777);
    std::vector<std::string> names;
    PackListDir(src, names);
    for(size_t i = 0; i < names.size(); i++)
    {
        const std::string from = src + "/" + names[i];
        const std::string to = dst + "/" + names[i];
        if(PackIsDir(from))
        {
            if(!PackCopyTree(from, to, depth + 1, budget))
                return false;
            }
            else
            {
            if(++budget.files > kPackMaxFiles)
                return false;
            if(!PackCopyFile(from, to, budget))
                return false;
        }
    }
    return true;
}

// Both doors into the page (the title menu has two handlers for it) land here. The page used to
// read the pack count into tpEnd BEFORE scanning, so on a first visit tpEnd was 0 and the list
// could not scroll; it is taken after the scan now, and the window never claims more rows than
// there are packs.
void StateMenu::OpenTexturePacks()
{
    tpCurrent = 0;
    tpPos = 0;
    tpStart = 0;
    tpSelectPos = 0;
    ScanTexturePacks("Assets/Textures/");
    tpEnd = (int)texturePackList.size();
    tpMax = tpEnd < 3 ? tpEnd : 3;
    menuState = 11;
}

void StateMenu::OpenPackImport()
{
    skinMessage.clear();
    skinBrowsePath = "ms0:/";
    ScanPackImport();
    if(skinBrowseNames.empty())
    {
        skinBrowsePath = "ef0:/";
        ScanPackImport();
        if(skinBrowseNames.empty())
        {
            skinBrowsePath = "ms0:/";
            skinMessage = "Nothing on the memory stick";
        }
    }
    skinBrowsePos = 0;
    skinBrowseStart = 0;
    menuState = 15;
}

// Folders only. skinBrowseDir carries 1 for a plain folder and 2 for a folder that is a pack
// (terrain.png at its root), which is what lets Cross mean "install" on one and "open" on the other.
void StateMenu::ScanPackImport()
{
    skinBrowseNames.clear();
    skinBrowseDir.clear();
    skinBrowsePos = 0;
    skinBrowseStart = 0;

    std::vector<std::string> names;
    PackListDir(skinBrowsePath, names);
    int kept = 0;
    for(size_t i = 0; i < names.size() && kept < 180; i++)
    {
        const std::string child = skinBrowsePath + names[i];
        if(!PackIsDir(child))
            continue;
        skinBrowseNames.push_back(names[i]);
        skinBrowseDir.push_back(PackFileExists(child + "/terrain.png") ? 2 : 1);
        kept++;
    }
}

void StateMenu::ImportHighlightedPack()
{
    if(skinBrowsePos < 0 || skinBrowsePos >= (int)skinBrowseNames.size())
        return;
    if(skinBrowseDir[skinBrowsePos] != 2)
        return;

    const std::string& folder = skinBrowseNames[skinBrowsePos];
    // The pack scan skips any name containing a dot, so a pack called "My.Pack" would install
    // and then never appear. Keep the name readable and take the dots out.
    std::string name = folder;
    for(size_t i = 0; i < name.size(); i++)
    {
        if(name[i] == '.')
            name[i] = '_';
    }

    const std::string src = skinBrowsePath + folder;
    const std::string dst = std::string("Assets/Textures/") + name;

    if(PackIsDir(dst))
    {
        skinMessage = "A pack named " + name + " is already installed";
        return;
    }

    PackCopyBudget budget = { 0, 0 };
    if(!PackCopyTree(src, dst, 0, budget))
    {
        PackRemoveTree(dst);    // never leave half a pack behind: it would show up in the list
        skinMessage = (budget.bytes > kPackMaxBytes || budget.files > kPackMaxFiles)
            ? "That pack is too large to import" : "Could not copy that pack";
        return;
    }

    // Back to the list with the new pack under the cursor.
    ScanTexturePacks("Assets/Textures/");
    tpEnd = (int)texturePackList.size();
    tpPos = 0;
    for(int i = 0; i < (int)texturePackList.size(); i++)
    {
        if(texturePackList[i].name == name)
            tpPos = i;
    }
    tpStart = tpPos - 2;
    if(tpStart > tpEnd - 3) tpStart = tpEnd - 3;
    if(tpStart < 0) tpStart = 0;
    tpMax = tpStart + 3;
    if(tpMax > tpEnd) tpMax = tpEnd;
    tpSelectPos = 0;
    skinMessage.clear();
    menuState = 11;
}

void StateMenu::DrawPackImport()
{
    MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
    MenuChrome::DrawHeader();

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();

    MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
        MenuChrome::kColW + 12.0f, 186.0f);

    const float listW = MenuChrome::kColW - 14.0f;
    const float rowTop = 60.0f;
    const float rowH = 26.0f;
    const float rowStep = 28.0f;
    const int visible = 5;
    int shown = 0;
    for(int i = skinBrowseStart; i < (int)skinBrowseNames.size() && shown < visible; i++, shown++)
    {
        MenuChrome::DrawRowAt(i == skinBrowsePos, MenuChrome::kColX, rowTop + shown * rowStep, listW, rowH);
    }
    MenuChrome::DrawScrollbar(MenuChrome::CenteredScrollX(MenuChrome::kColX + listW, MenuChrome::kColX + MenuChrome::kColW + 6.0f),
        rowTop, visible * rowStep - 2.0f, skinBrowseStart, visible, (int)skinBrowseNames.size());

    {
        const bool onPack = skinBrowsePos >= 0 && skinBrowsePos < (int)skinBrowseNames.size() &&
                            skinBrowseDir[skinBrowsePos] == 2;
        ButtonHints::Item hints[2] = {
            { ButtonHints::Cross,  -1, onPack ? "IMPORT" : "OPEN" },
            { ButtonHints::Circle, -1, "BACK" } };
        DrawFooterHints(hints, 2);
    }

    // Packs get the Check mark: the one thing on this page the player is looking for.
    sceGuEnable(GU_BLEND);
    shown = 0;
    for(int i = skinBrowseStart; i < (int)skinBrowseNames.size() && shown < visible; i++, shown++)
    {
        const float rowY = rowTop + shown * rowStep;
        if(skinBrowseDir[i] == 2)
            MenuChrome::DrawPatch(MenuChrome::Check, MenuChrome::kColX + listW - 20.0f, rowY + 7.0f, 12.0f, 12.0f);
        else
            MenuChrome::DrawPatch(MenuChrome::ArrowRight, MenuChrome::kColX + listW - 18.0f, rowY + 8.0f, 10.0f, 10.0f);
    }
    sceGuDisable(GU_BLEND);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
        GU_COLOR(0.12f, 0.12f, 0.14f, 1), default_size, "Import Texture Pack");

    const char* path = skinBrowsePath.c_str();
    if(skinBrowsePath.size() > 52)
        path = skinBrowsePath.c_str() + skinBrowsePath.size() - 52;
    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(44, default_small_size),
        GU_COLOR(0.72f, 0.72f, 0.72f, 1), default_small_size, "%s", path);

    shown = 0;
    for(int i = skinBrowseStart; i < (int)skinBrowseNames.size() && shown < visible; i++, shown++)
    {
        const int rowY = (int)(rowTop + shown * rowStep + 8.0f);
        const unsigned int color = (i == skinBrowsePos) ? GU_COLOR(1, 1, 1, 1) : GU_COLOR(0.14f, 0.14f, 0.16f, 1);
        TextScroll::Draw(mRender, kScrollBrowse + shown, (int)MenuChrome::kColX + 10,
            MenuChrome::BaselineFromTop(rowY, default_small_size), (int)listW - 10 - 28,
            default_small_size, color, TextScroll::kLeft, skinBrowseNames[i].c_str());
    }
    if(skinBrowseNames.empty())
        DrawText(MenuChrome::kColCX, 140, GU_COLOR(0.8f, 0.8f, 0.8f, 1), default_size,
            "No folders here");

    // The one-line reason an import did not happen, or the hint for what a tick means.
    if(skinMessage.size() > 0)
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(207, default_small_size),
            GU_COLOR(1, 0.8f, 0.4f, 1), default_small_size, "%s", skinMessage.c_str());
    else
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(207, default_small_size),
            GU_COLOR(0.62f, 0.62f, 0.62f, 1), default_small_size, "A tick marks a texture pack folder");

    sceGuEnable(GU_DEPTH_TEST);
}

// ---------------------------------------------------------------------------------------------
// Select World, Create New World, Converter
//
// All three are drawn from the same chrome as the rest of the title screens -- a header band, one
// dark plate, plates for rows, a legend or one footer plate -- in place of the Java-style stack of
// full-width sprite buttons they had.
// ---------------------------------------------------------------------------------------------
static unsigned int WorldModeColour(int mode, float shade)
{
    // Survival green, creative blue, hardcore red: the tile on a world's row, so the mode reads at
    // a glance before the small print does.
    switch(mode)
    {
        case 1:  return GU_COLOR(0.30f * shade, 0.50f * shade, 0.85f * shade, 1.0f);
        case 2:  return GU_COLOR(0.78f * shade, 0.20f * shade, 0.20f * shade, 1.0f);
        default: return GU_COLOR(0.36f * shade, 0.64f * shade, 0.26f * shade, 1.0f);
    }
}

static const char* WorldModeName(int mode)
{
    return mode == 1 ? "Creative" : (mode == 2 ? "Hardcore" : "Survival");
}

void StateMenu::DrawSelectWorld()
{
    const float listW = MenuChrome::kColW - 14.0f;
    const float plateRight = MenuChrome::kColX + MenuChrome::kColW + 6.0f;
    const float rowTop = 44.0f;
    const float rowStep = 58.0f;
    const float rowH = 54.0f;
    const int visibleRows = kWorldListRows;

    const int worldCount = (int)saveFilesList.size();
    const int rowCount = worldCount + 1;
    const int focusRow = (loadSelectPos == 3 || worldCount == 0) ? 0 : loadSavePos + 1;

    MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
    MenuChrome::DrawHeader();
    MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
        MenuChrome::kColW + 12.0f, 186.0f);

    sceGuEnable(GU_BLEND);
    for(int r = loadSaveStart; r < rowCount && r < loadSaveStart + visibleRows; r++)
    {
        const float y = rowTop + (float)(r - loadSaveStart) * rowStep;
        const bool focus = (r == focusRow) && !saveSubmenu;
        MenuChrome::DrawPatch(focus ? MenuChrome::BtnBlue : MenuChrome::RowDark,
            MenuChrome::kColX, y, listW, rowH);

        // Snapshot slot. Create gets a plus. A world gets the picture taken when it was last
        // saved, or its mode colour when it has no picture yet.
        const float tx = MenuChrome::kColX + 4.0f;
        const float ty = y + 4.0f;
        const float slotW = 66.0f;
        const float slotH = 46.0f;
        MenuChrome::DrawPatch(MenuChrome::Slot, tx, ty, slotW, slotH);
        if(r == 0)
        {
            const unsigned int plus = GU_COLOR(0.92f, 0.92f, 0.92f, 1.0f);
            MenuChrome::DrawSolidRect(tx + slotW * 0.5f - 2.0f, ty + 10.0f, 4.0f, slotH - 20.0f, plus);
            MenuChrome::DrawSolidRect(tx + 14.0f, ty + slotH * 0.5f - 2.0f, slotW - 28.0f, 4.0f, plus);
        }
        else if(!WorldThumbDraw(saveFilesList[r - 1].fileName.c_str(), tx + 1.0f, ty + 1.0f, slotW - 2.0f, slotH - 2.0f))
        {
            const int mode = saveFilesList[r - 1].worldGameMode;
            MenuChrome::DrawSolidRect(tx + 3.0f, ty + 3.0f, slotW - 6.0f, slotH - 6.0f, WorldModeColour(mode, 1.0f));
            MenuChrome::DrawSolidRect(tx + 3.0f, ty + 3.0f, slotW - 6.0f, 6.0f,  WorldModeColour(mode, 1.25f));
            MenuChrome::DrawSolidRect(tx + 3.0f, ty + slotH - 9.0f, slotW - 6.0f, 6.0f, WorldModeColour(mode, 0.70f));
        }
    }
    MenuChrome::DrawScrollbar(MenuChrome::CenteredScrollX(MenuChrome::kColX + listW, plateRight),
        rowTop, visibleRows * rowStep - 4.0f, loadSaveStart, visibleRows, rowCount);

    // The legend: what the buttons do for the row under the cursor.
    {
        ButtonHints::Item hints[4];
        int n = 0;
        if(saveSubmenu)
        {
            hints[n++] = (ButtonHints::Item){ ButtonHints::Cross,  -1, "CHOOSE" };
            hints[n++] = (ButtonHints::Item){ ButtonHints::Circle, -1, "CANCEL" };
        }
        else if(focusRow == 0)
        {
            hints[n++] = (ButtonHints::Item){ ButtonHints::Cross,  -1, "CREATE" };
            hints[n++] = (ButtonHints::Item){ ButtonHints::Circle, -1, "BACK" };
        }
        else
        {
            hints[n++] = (ButtonHints::Item){ ButtonHints::Cross,    -1, "PLAY" };
            hints[n++] = (ButtonHints::Item){ ButtonHints::Square,   -1, "RENAME" };
            hints[n++] = (ButtonHints::Item){ ButtonHints::Triangle, -1, "DELETE" };
            hints[n++] = (ButtonHints::Item){ ButtonHints::Circle,   -1, "BACK" };
        }
        DrawFooterHints(hints, n);
    }
        sceGuDisable(GU_BLEND);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
        GU_COLOR(0.12f,0.12f,0.14f,1), default_size, "Select World");

    for(int r = loadSaveStart; r < rowCount && r < loadSaveStart + visibleRows; r++)
    {
        const float y = rowTop + (float)(r - loadSaveStart) * rowStep;
        const bool focus = (r == focusRow) && !saveSubmenu;
        const int textX = (int)MenuChrome::kColX + 78;
        const int textW = (int)listW - 78 - 8;
        const unsigned int subCol = focus ? GU_COLOR(0.88f,0.90f,1.0f,1) : GU_COLOR(0.66f,0.66f,0.66f,1);

        if(r == 0)
        {
            TextScroll::DrawEllipsis(mRender, textX, MenuChrome::BaselineFromTop((int)y + 12), textW,
                default_size, GU_COLOR(1,1,1,1), TextScroll::kLeft, "Create New World");
            TextScroll::DrawEllipsis(mRender, textX, MenuChrome::BaselineFromTop((int)y + 32, default_small_size), textW,
                default_small_size, subCol, TextScroll::kLeft, "Start a fresh world");
            }
            else
            {
            const SaveFile& sf = saveFilesList[r - 1];
            TextScroll::DrawEllipsis(mRender, textX, MenuChrome::BaselineFromTop((int)y + 12), textW,
                default_size, sf.worldName[0] != '\0' ? GU_COLOR(1,1,1,1) : GU_COLOR(0.75f,0.75f,0.75f,1),
                TextScroll::kLeft, sf.worldName[0] != '\0' ? sf.worldName : "New World");
            char sub[48];
            snprintf(sub, sizeof(sub), "%s mode  -  %i KB%s", WorldModeName(sf.worldGameMode),
                StoredKB(sf.saveSize), sf.locked ? "  -  Locked" : "");
            TextScroll::DrawEllipsis(mRender, textX, MenuChrome::BaselineFromTop((int)y + 32, default_small_size), textW,
                default_small_size, subCol, TextScroll::kLeft, sub);
        }
    }

    if(worldCount == 0)
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(142, default_small_size),
            GU_COLOR(0.66f,0.66f,0.66f,1), default_small_size, "No saved worlds yet");

    // Delete confirmation: a dialog over the list, not a second page.
    if(saveSubmenu)
    {
        MenuChrome::DrawScrim(0.55f);
        const float dw = 250.0f, dh = 98.0f;
        const float dx = 240.0f - dw * 0.5f, dy = 86.0f;
        MenuChrome::DrawPatch(MenuChrome::Window, dx, dy, dw, dh);

        const float bw = 104.0f, bh = 24.0f, by = dy + dh - bh - 12.0f;
        MenuChrome::DrawPatch(saveSubMenuSelect == 1 ? MenuChrome::BtnBlue : MenuChrome::BtnGray, dx + 12.0f, by, bw, bh);
        MenuChrome::DrawPatch(saveSubMenuSelect == 2 ? MenuChrome::BtnBlue : MenuChrome::BtnGray, dx + dw - 12.0f - bw, by, bw, bh);
        sceGuDisable(GU_BLEND);

        const unsigned int ink = GU_COLOR(0.12f,0.12f,0.14f,1);
        DrawText(240, MenuChrome::BaselineFromTop((int)dy + 12), ink, default_size, "Delete this world?");
        if(loadSavePos >= 0 && loadSavePos < worldCount)
        {
            const char* nm = saveFilesList[loadSavePos].worldName[0] != '\0' ? saveFilesList[loadSavePos].worldName : "New World";
            TextScroll::DrawEllipsis(mRender, (int)dx + 14, MenuChrome::BaselineFromTop((int)dy + 32, default_small_size),
                (int)dw - 28, default_small_size, GU_COLOR(0.25f,0.25f,0.28f,1), TextScroll::kCenter, nm);
        }
        DrawText((int)(dx + 12.0f + bw * 0.5f), MenuChrome::BaselineFromTop((int)by + 7),
            saveSubMenuSelect == 1 ? GU_COLOR(1,1,1,1) : ink, default_size, "Delete");
        DrawText((int)(dx + dw - 12.0f - bw * 0.5f), MenuChrome::BaselineFromTop((int)by + 7),
            saveSubMenuSelect == 2 ? GU_COLOR(1,1,1,1) : ink, default_size, "Cancel");
    }

    sceGuEnable(GU_DEPTH_TEST);
}

static const char* NewWorldTypeName(int type)
{
    switch(type)
    {
        case 0:  return "Standard";
        case 1:  return "Superflat";
        default: return "Standard";
    }
}

void StateMenu::DrawNewWorld()
{
    const float rowTop = 46.0f;
    const float rowH = 30.0f;
    const float rowStep = 34.0f;
    const float rowX = MenuChrome::kColX;
    const float rowW = MenuChrome::kColW;

    MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
    MenuChrome::DrawHeader();
    MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
        MenuChrome::kColW + 12.0f, 186.0f);

    sceGuEnable(GU_BLEND);
    for(int i = 0; i < 4; i++)
        MenuChrome::DrawPatch(generateSelectPose == i ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
            rowX, rowTop + i * rowStep, rowW, rowH);
    MenuChrome::DrawFooter(generateSelectPose == 4);

    // Arrows on the two rows that Left/Right step, only while they are the focused row.
    const int valueRight = (int)(rowX + rowW - 12.0f);
    int valueW[4] = { 0, 0, 0, 0 };
    const char* modeText = WorldModeName(gameMode);
    const char* typeText = NewWorldTypeName(worldType);
    valueW[2] = TextWidth(default_size, "%s", modeText);
    valueW[3] = TextWidth(default_size, "%s", typeText);
    for(int i = 2; i <= 3; i++)
    {
        if(generateSelectPose != i)
            continue;
        const float y = rowTop + i * rowStep + (rowH - 10.0f) * 0.5f;
        // The arrow cells are a glyph in the middle of the 16px tile. DrawPatch is a nine-patch,
        // and at 10px the centre band collapses, so the glyph never reached the screen.
        const int sheet = TextureHelper::Instance()->GetTexture(TextureHelper::LceWidgets);
        const int left = (int)MenuChrome::ArrowLeft;
        const int right = (int)MenuChrome::ArrowRight;
        MenuChrome::DrawTexCell(sheet, (left % 8) * 16, (left / 8) * 16, 16, 16,
            (float)(valueRight - valueW[i] - 20), y, 10.0f, 10.0f);
        MenuChrome::DrawTexCell(sheet, (right % 8) * 16, (right / 8) * 16, 16, 16,
            (float)(valueRight + 2), y, 10.0f, 10.0f);
    }
    sceGuDisable(GU_BLEND);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
        GU_COLOR(0.12f,0.12f,0.14f,1), default_size, "Create New World");

    const char* labels[4] = { "World Name", "Seed", "Game Mode", "World Type" };
    for(int i = 0; i < 4; i++)
    {
        const bool lit = (generateSelectPose == i);
        const int y = (int)(rowTop + i * rowStep);
        const unsigned int ink = lit ? GU_COLOR(1,1,1,1) : GU_COLOR(0.14f,0.14f,0.16f,1);
        const unsigned int quiet = lit ? GU_COLOR(0.88f,0.90f,1.0f,1) : GU_COLOR(0.34f,0.34f,0.38f,1);
        DrawTextLeft((int)rowX + 12, MenuChrome::BaselineFromTop(y + 10), ink, default_size, "%s", labels[i]);

        // Values sit right-aligned in a box that leaves the label its room and the arrows theirs.
        const int boxX = (int)rowX + 120;
        const int boxW = (int)rowW - 120 - 30;
        if(i == 0)
        {
            const bool empty = newWorldName.empty();
            TextScroll::DrawEllipsis(mRender, boxX, MenuChrome::BaselineFromTop(y + 10), boxW + 18, default_size,
                empty ? quiet : ink, TextScroll::kRight, empty ? "New World" : newWorldName.c_str());
        }
        else if(i == 1)
        {
            const bool random = (seed_1 == 0);
            TextScroll::DrawEllipsis(mRender, boxX, MenuChrome::BaselineFromTop(y + 10), boxW + 18, default_size,
                random ? quiet : ink, TextScroll::kRight, random ? "Random" : newWorldSeed.c_str());
        }
        else
        {
            DrawTextRight(valueRight, MenuChrome::BaselineFromTop(y + 10), ink, default_size, "%s",
                i == 2 ? modeText : typeText);
        }
    }

    // One line about whatever is under the cursor, where the console puts its tooltip.
    const char* tip = "";
    switch(generateSelectPose)
    {
        case 0: tip = "The name shown in the world list."; break;
        case 1: tip = "Type a seed to repeat a world. Empty gives a random one."; break;
        case 2: tip = gameMode == 1 ? "Unlimited blocks and flight." :
                      (gameMode == 2 ? "Survival, with a single life." : "Gather resources, craft and survive."); break;
        case 3: tip = worldType == 1 ? "A flat world, ready to build on." :
                      "Hills, oceans, forests and deserts, all in one world."; break;
        default: tip = "Generate the world and start playing."; break;
    }
    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(196, default_small_size),
        GU_COLOR(0.72f,0.72f,0.74f,1), default_small_size, "%s", tip);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
        generateSelectPose == 4 ? GU_COLOR(1,1,1,1) : GU_COLOR(0.14f,0.14f,0.16f,1), default_size, "Create New World");

    sceGuEnable(GU_DEPTH_TEST);
}

void StateMenu::DrawConverter()
{
    const float rowTop = 108.0f;
    const float rowH = 30.0f;
    const float rowStep = 34.0f;

    MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
    MenuChrome::DrawHeader();
    MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
        MenuChrome::kColW + 12.0f, 186.0f);

    sceGuEnable(GU_BLEND);
    for(int i = 0; i < 2; i++)
        MenuChrome::DrawPatch(converterPos == i ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
            MenuChrome::kColX, rowTop + i * rowStep, MenuChrome::kColW, rowH);
    MenuChrome::DrawFooter(converterPos == 2);
    sceGuDisable(GU_BLEND);

    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
        GU_COLOR(0.12f,0.12f,0.14f,1), default_size, "Converter");

    // What the converter found, and why it might refuse.
    if(schematicExists)
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(56), GU_COLOR(0.35f,0.95f,0.35f,1),
            default_size, "world.schematic found");
    else
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(56), GU_COLOR(0.95f,0.35f,0.35f,1),
            default_size, "world.schematic not found");
    if(errorType == 1)
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(76), GU_COLOR(0.95f,0.35f,0.35f,1),
            default_small_size, "That schematic is the wrong size");
    else
        DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop(76), GU_COLOR(0.72f,0.72f,0.74f,1),
            default_small_size, "Put it in the Converter folder. Converting may take a while.");

    const bool l0 = (converterPos == 0), l1 = (converterPos == 1), l2 = (converterPos == 2);
    const unsigned int dark = GU_COLOR(0.14f,0.14f,0.16f,1);
    DrawTextLeft((int)MenuChrome::kColX + 12, MenuChrome::BaselineFromTop((int)rowTop + 10),
        l0 ? GU_COLOR(1,1,1,1) : dark, default_size, "Game Mode");
    DrawTextRight((int)(MenuChrome::kColX + MenuChrome::kColW - 12.0f), MenuChrome::BaselineFromTop((int)rowTop + 10),
        l0 ? GU_COLOR(1,1,1,1) : dark, default_size, "%s", WorldModeName(newW_gameMode));
    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)(rowTop + rowStep) + 10),
        l1 ? GU_COLOR(1,1,1,1) : dark, default_size, "Convert");
    DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
        l2 ? GU_COLOR(1,1,1,1) : dark, default_size, "Done");

    sceGuEnable(GU_DEPTH_TEST);
}

static bool SkinFileName(const char* name)
{
    int n = 0;
    while(name[n] != 0)
        n++;
    if(n < 5)
        return false;
    const char* e = name + n - 4;
    if(e[0] != '.')
        return false;
    char a = e[1];
    char b = e[2];
    char c = e[3];
    if(a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if(b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
    if(c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return a == 'p' && b == 'n' && c == 'g';
}

void StateMenu::ScanSkins()
{
    skinList.clear();
    skinList.push_back("Steve");

    DIR* dir = opendir("Skins");
    if(dir == NULL)
    {
        BuildSkinIcons();
        return;
    }

    struct dirent* entry;
    while((entry = readdir(dir)) != NULL)
    {
        if(entry->d_name[0] == '.')
            continue;
        if(SkinFileName(entry->d_name) == false)
            continue;
        std::string full = std::string("Skins/") + entry->d_name;
        struct stat st;
        if(stat(full.c_str(), &st) != 0 || S_ISDIR(st.st_mode))
            continue;
        skinList.push_back(entry->d_name);
    }
    closedir(dir);
    BuildSkinIcons();
}

void StateMenu::ScanTexturePacks(const char* dirName)
{
    // `empty() != false` meant "the list is empty", so this block never ran once the page had been
    // opened before: the previous pack sprites were dropped on the floor and the pack thumbnails
    // were loaded into TextureManager's const list again on every visit, without limit. Clearing
    // only when there IS something to clear is what it was always meant to do.
    if(texturePackList.empty() == false)
    {
        TextureHelper::Instance()->RemoveConstTextures();
        for(int j = 0; j < texturePackList.size(); j++)
        {
            if (texturePackList[j].packSprite != NULL)
            {
                delete texturePackList[j].packSprite;
                texturePackList[j].packSprite = NULL;
            }
        }
        texturePackList.clear();
    }

    TextureManager::Instance()->LoadConstTexture("Assets/unknown_pack.png");

    int TPcheck = 0;

    DIR *dir = opendir(dirName);
    if (dir == NULL)
    {
        // The list has already been cleared above, so failing here leaves the page with no rows at
        // all -- which reads as "the UI textures broke" rather than "the folder could not be read".
        MC_DEBUG_LOG("texture pack scan: opendir('%s') failed, %d pack(s) known\n",
                     dirName, (int)texturePackList.size());
        return;
    }

    struct dirent *entry;
    while((entry = readdir(dir)) != NULL)
    {
        std::string plik = entry->d_name;
        std::string fullPath = std::string(dirName) + plik;

        struct stat st;
        if (stat(fullPath.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
        {

            size_t found = plik.find(".");
            size_t found2 = plik.find("..");
            size_t found3 = plik.find(".svn");

            if(found==std::string::npos && found2==std::string::npos && found3==std::string::npos)//ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ­ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ¥ ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ­ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ©ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ¤ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ¥ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ­ÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂÃÂ®
            {
                TP newTP;

                std::string plik2 = plik + "/";
                if(plik2 == TextureHelper::Instance()->defaultFolder)
                {
                    tpCurrent = TPcheck;
                }

                newTP.name = plik;

                texturePackList.push_back(newTP);
                TPcheck++;
            }
        }
    }

    closedir(dir);

    MC_DEBUG_LOG("texture pack scan('%s'): %d pack(s), current=%d\n",
                 dirName, (int)texturePackList.size(), tpCurrent);

    for(int j = 0; j < texturePackList.size(); j++)
    {
        std::string packPath = "Assets/Textures/"+texturePackList[j].name+"/pack.png";

        if(fileExists(packPath) == true) // if we have pack sprite
        {
            TextureManager::Instance()->LoadConstTexture(packPath);
            texturePackList[j].packSprite = new Sprite(TextureManager::Instance()->GetConstTextureNumber(packPath),true);
        }
        else
        {
            texturePackList[j].packSprite = new Sprite(TextureManager::Instance()->GetConstTextureNumber("Assets/unknown_pack.png"),true);
        }

        std::string packDescriptionPath = "Assets/Textures/"+texturePackList[j].name+"/pack.txt";

        if(fileExists(packDescriptionPath) == true) // if we have pack description file
        {
            std::string str;
            std::string file_contents;

            std::ifstream file(packDescriptionPath.c_str());

            if (file.is_open())
            {
                while (std::getline(file, str))
                {
                    file_contents += str;
                    file_contents.push_back('\n');
                }
            }

            file.close();
            texturePackList[j].description = file_contents;
        }
    }
}
inline bool StateMenu::fileExists (const std::string& name)
{
  struct stat buffer;
  return (stat (name.c_str(), &buffer) == 0);
}

unsigned int StateMenu::hash(const char* s, unsigned int seed)
{
    unsigned int hash = seed;
    while (*s)
    {
        hash = hash * 101  +  *s++;
    }
    return hash;
}

int StateMenu::fileSize (const std::string& name)
{
    SceIoStat stat_buf;
    if(sceIoGetstat(SaveIoPath(name), &stat_buf) < 0)
        return -1;
    return (int)stat_buf.st_size;
}

void StateMenu::DrawPrompt(int cx, int y, unsigned int color, float size, const char* spec)
{
    struct PromptPart
    {
        char icon;
        std::string text;
        float width;
    };
    int buttons = TextureHelper::Instance()->GetTexture(TextureHelper::buttonIconsTexture);
    int dpad = TextureHelper::Instance()->GetTexture(TextureHelper::dpadTexture);

    std::vector<PromptPart> parts;
    PromptPart run;
    run.icon = 0;
    run.width = 0;
    for(const char* c = spec; *c != 0; c++)
    {
        if(c[0] == '{' && c[1] != 0 && c[2] == '}')
        {
            char code = c[1];
            c += 2;
            bool face = (code == 'X' || code == 'O' || code == 'S' || code == 'T');
            bool arrow = (code == '<' || code == '>');
            if((face && buttons >= 0) || (arrow && dpad >= 0))
            {
                if(!run.text.empty())
                    parts.push_back(run);
                run.text.clear();
                if(!parts.empty() && parts.back().icon != 0)
                {
                    PromptPart gap;
                    gap.icon = ' ';
                    gap.width = 4.0f;
                    parts.push_back(gap);
                }
                PromptPart icon;
                icon.icon = code;
                icon.width = face ? 12.0f : 16.0f;
                parts.push_back(icon);
            }
            else if(code == 'S')
                run.text += "[]";
            else if(code == 'T')
                run.text += "/\\";
            else
                run.text += code;
            continue;
        }
        run.text += *c;
    }
    if(!run.text.empty())
        parts.push_back(run);

    // Measured at the size it is drawn; GetTextWidth measures at the current font style.
    mRender->SetFontStyle(size, color, 0, 0x00000000);
    float total = 0;
    for(size_t i = 0; i < parts.size(); i++)
    {
        if(parts[i].icon == 0)
            parts[i].width = (float)mRender->GetTextWidth(parts[i].text.c_str());
        total += parts[i].width;
    }

    // Where a line of this font sits relative to y, measured on the menu: 9 px up at 0.5, 7 at 0.35.
    float iconY = (float)y - ((size >= 0.45f) ? 9.0f : 7.0f);
    float x = (float)cx - total * 0.5f;
    for(size_t i = 0; i < parts.size(); i++)
    {
        const PromptPart& part = parts[i];
        float mid = x + part.width * 0.5f;
        switch(part.icon)
        {
            case 'T': DrawSheetCell(buttons, 0, 0, mid, iconY, 0); break;
            case 'O': DrawSheetCell(buttons, 16, 0, mid, iconY, 0); break;
            case 'X': DrawSheetCell(buttons, 32, 0, mid, iconY, 0); break;
            case 'S': DrawSheetCell(buttons, 48, 0, mid, iconY, 0); break;
            case '>': DrawSheetCell(dpad, 0, 0, mid, iconY, 1); break;
            case '<': DrawSheetCell(dpad, 0, 0, mid, iconY, 3); break;
            case ' ': break;
            default:
                mRender->SetFontStyle(size, GU_COLOR(0.1f, 0.1f, 0.1f, 1), 0, 0x00000000);
                mRender->DebugPrint((int)x + 1, y + 1, "%s", part.text.c_str());
                mRender->SetFontStyle(size, color, 0, 0x00000000);
                mRender->DebugPrint((int)x, y, "%s", part.text.c_str());
                break;
        }
        x += part.width;
    }
}

void StateMenu::DrawText(int x,int y, unsigned int color, float size, const char *message, ...)
{
    va_list argList;
    char cbuffer[512];
    va_start(argList, message);
    vsnprintf(cbuffer, 512, message, argList);
    va_end(argList);

    mRender->SetFontStyle(size,GU_COLOR(0.1f,0.1f,0.1f,1),0,0x00000200|0x00000000);
    mRender->DebugPrint(x+1,y+1,"%s",cbuffer);
    mRender->SetFontStyle(size,color,0,0x00000200|0x00000000);
    mRender->DebugPrint(x,y,"%s",cbuffer);
}

// intraFont centres the string on x, so aligning to an edge means measuring first. The style
// must be set before GetTextWidth or the width comes back for the previous size.
int StateMenu::TextWidth(float size, const char *message, ...)
{
    va_list argList;
    char cbuffer[512];
    va_start(argList, message);
    vsnprintf(cbuffer, 512, message, argList);
    va_end(argList);

    mRender->SetFontStyle(size,GU_COLOR(1,1,1,1),0,0x00000200|0x00000000);
    return mRender->GetTextWidth(cbuffer);
}

void StateMenu::DrawTextLeft(int x, int y, unsigned int color, float size, const char *message, ...)
{
    va_list argList;
    char cbuffer[512];
    va_start(argList, message);
    vsnprintf(cbuffer, 512, message, argList);
    va_end(argList);

    mRender->SetFontStyle(size,GU_COLOR(1,1,1,1),0,0x00000200|0x00000000);
    int cx = x + mRender->GetTextWidth(cbuffer) / 2;

    mRender->SetFontStyle(size,GU_COLOR(0.1f,0.1f,0.1f,1),0,0x00000200|0x00000000);
    mRender->DebugPrint(cx+1,y+1,"%s",cbuffer);
    mRender->SetFontStyle(size,color,0,0x00000200|0x00000000);
    mRender->DebugPrint(cx,y,"%s",cbuffer);
}

void StateMenu::DrawTextRight(int x, int y, unsigned int color, float size, const char *message, ...)
{
    va_list argList;
    char cbuffer[512];
    va_start(argList, message);
    vsnprintf(cbuffer, 512, message, argList);
    va_end(argList);

    mRender->SetFontStyle(size,GU_COLOR(1,1,1,1),0,0x00000200|0x00000000);
    int cx = x - mRender->GetTextWidth(cbuffer) / 2;

    mRender->SetFontStyle(size,GU_COLOR(0.1f,0.1f,0.1f,1),0,0x00000200|0x00000000);
    mRender->DebugPrint(cx+1,y+1,"%s",cbuffer);
    mRender->SetFontStyle(size,color,0,0x00000200|0x00000000);
    mRender->DebugPrint(cx,y,"%s",cbuffer);
}