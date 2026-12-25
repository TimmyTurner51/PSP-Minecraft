#include "TextureHelper.h"
#include "MenuChrome.h"
#include "DebugConfig.h"
#include "BootTrace.h"
#include "InitTrace.h"
#include <Aurora/Graphics/RenderManager.h>
#include <Aurora/Utils/Logger.h>
#include <pspkernel.h>
#include <malloc.h>

TextureHelper::TextureHelper()
{
	// Names this constructor in the trace. Global constructors run before main() and before Log.txt
	// exists, and the constructor phase is the one part of startup no in-game log can describe -- so if
	// a console dies in here, the trace file is the only place the fact can be recorded. See
	// Scripts/InitTrace.h.
	MC_Trace("ctor: TextureHelper entering");

	// One line per statement, because this constructor is where the game dies on hardware and its
	// three assignments are not equally innocent. The first one is the interesting one: "Assets/Textures/"
	// is 16 characters, one past libstdc++'s small-string buffer, so `defaulPatch = "..."` is the first
	// dynamic allocation the program ever performs. The other two stay inside the small-string buffer
	// for their inputs, and the third only allocates for the concatenated result.
	//
	// Splitting them turns "died in TextureHelper's constructor" into "died in the first allocation it
	// makes", which is a different bug with a different fix.
	MC_Trace("ctor: TextureHelper assigning defaulPatch (first heap allocation in the program)");
	defaulPatch = "Assets/Textures/";
	MC_Trace("ctor: TextureHelper defaulPatch done");

	MC_Trace("ctor: TextureHelper assigning defaultFolder");
	defaultFolder = "Minecraft/";
	MC_Trace("ctor: TextureHelper defaultFolder done");

	MC_Trace("ctor: TextureHelper assigning texturePatch");
	texturePatch = defaulPatch+defaultFolder;
	MC_Trace("ctor: TextureHelper texturePatch done");

	for(int i = 0; i < (int)TextureCount; i++)
	{
		resolvedVersion[i] = -1;
		resolvedNumber[i] = -1;
	}

	MC_Trace("ctor: TextureHelper done");
}

TextureHelper::~TextureHelper()
{

}

void TextureHelper::Init()
{
    LoadTexturePackPath();
    texturePatch = defaulPatch+defaultFolder;
    LoadTextureSet();

    ApplySavedSkin();
    TextureManager::Instance()->LogTextureUsage("after boot");

    // Printed so it can be diffed against the dump SetTexturePack ends with. Sprites built here
    // keep these numbers for the whole session, so a list that differs in length or order after a
    // pack switch is exactly what makes the menu draw somebody else's art.
    TextureManager::Instance()->DumpNames("boot");
}

// The one texture list. Both Init and SetTexturePack load exactly this, in exactly this order.
//
// Why it is one function and not two copies: a texture number is an index into TextureManager's
// name list, and StateMenu builds its sprites once at boot and keeps them for the whole session.
// Switching packs clears that list and rebuilds it, so the rebuild MUST produce the same names in
// the same order, or every sprite keeps a number that now names its neighbour -- the title logo
// drew the player's skin and every nine-patch button drew the wrong sheet. Two hand-maintained
// copies had already drifted twice (the boot splash, then the portal strip), and each time the
// symptom was "the UI textures broke" rather than anything that pointed at a list.
void TextureHelper::LoadTextureSet()
{
	FastLoadTexture("title/mojang_splash_screen.png");
    //FastLoadTexture("title/YJ.png");
    FastLoadTexture("environment/moon.png");
    FastLoadTexture("hud/utils.png");
	FastLoadTexture("hud/xpbar.png");
    FastLoadTexture("title/dirt.png");
    FastLoadTexture("terrain.png");
    FastLoadTexture("terrain_mips.png");
    FastLoadTexture("water_still.png");
    FastLoadTexture("lava_still.png");
	FastLoadTexture("fire_0.png");
	FastLoadTexture("fire_1.png");
    // The nether portal strip. It has to be loaded by this list like any other, because
    // GetTextureNumber resolves a name through whatever list was last loaded and returns -1
    // otherwise. When it was missing the portal rendered as a missing texture however present the
    // file is.
    FastLoadTexture("portal.png");
    FastLoadTexture("items.png");
    FastLoadTexture("hud/blue.png");
    FastLoadTexture("environment/sun.png");
    FastLoadTexture("environment/moon.png");
    FastLoadTexture("environment/stars.png");
    FastLoadTexture("entity/snowball.png");
    FastLoadTexture("entity/arrow.png");
    FastLoadTexture("entity/zombie/zombie.png");
    FastLoadTexture("entity/skeleton/skeleton.png");
    FastLoadTexture("entity/iron_golem.png");
    FastLoadTexture("entity/villager/farmer.png");
    FastLoadTexture("entity/villager/librarian.png");
    FastLoadTexture("entity/villager/priest.png");
    FastLoadTexture("entity/villager/smith.png");
    FastLoadTexture("entity/villager/butcher.png");
    FastLoadTexture("entity/villager/villager_baby.png");
    FastLoadTexture("entity/player_skins/steve.png");
    FastLoadTexture("title/logo.png");
    FastLoadTexture("title/choose_rectangles.png");
    FastLoadTexture("title/menu_elements.png");
    // PSP-native LCE 9-patch widgets: buttons, plates, dialog window, slider, scrollbar.
    // Built by tools/make-lce-widgets.py at the exact size they are drawn, so chrome is
    // never rescaled and every bevel stays one pixel.
    FastLoadTexture("title/lce_widgets.png");
    FastLoadTexture("title/load.png");
    // The News & Converter changelog's d-pad hints. GetTextureRaw can only return a texture that has
    // been registered here -- TextureManager::GetTextureNumber looks the name up in this list and
    // returns -1 otherwise -- and a -1 reaches Sprite's constructor as Images[-1], which faults.
    FastLoadTexture("title/dpad.png");
    FastLoadTexture("title/buttons.png");
    FastLoadConsoleArt("title/achievement_bg.png");
    FastLoadConsoleArt("title/achievement_icons.png");
    FastLoadConsoleArt("title/menu_panels.png");
    // Controls / Calibrate hardware art. GetTextureRaw can only return a texture registered
    // here, and a -1 reaches the drawing code as "missing" -- which is why the first build of
    // the annotated Controls page drew its callouts over empty sky. Built at 1:1 by
    // tools/make-psp-controls-art.py.
    //
    // Loaded through FastLoadConsoleArt, not FastLoadTexture: these three belong to the console
    // rather than to a pack, and only Minecraft/ ships them. Loading them from the selected pack
    // meant the Controls page went blank and the Calibrate page lost its stick as soon as the
    // player picked Painterly or any other pack.
    FastLoadConsoleArt("title/controls_psp.png");
    FastLoadConsoleArt("title/analog_well.png");
    FastLoadConsoleArt("title/analog_nub.png");
    FastLoadTexture("hud/red.png");
    FastLoadTexture("hud/black.png");
    FastLoadTexture("hud/pumpkinblur.png");
    FastLoadTexture("hud/portalfade.png");
    FastLoadTexture("environment/clouds.png");
    FastLoadTexture("gui/inventory1.png");
    FastLoadTexture("gui/inventory_creative.png", 195, 168);
    FastLoadTexture("gui/crafting_table.png");
    FastLoadTexture("gui/chest.png");
    FastLoadTexture("gui/villager_trade.png");
    FastLoadTexture("gui/furnace.png");
    FastLoadTexture("gui/cursor.png");
    FastLoadTexture("gui/slider.png");
    FastLoadTexture("gui/fire.png");
	FastLoadTexture("gui/arrow.png");
	FastLoadTexture("gui/cell.png");
	FastLoadTexture("armor/cloth_1.png");
	FastLoadTexture("armor/cloth_2.png");
	FastLoadTexture("armor/chain_1.png");
	FastLoadTexture("armor/chain_2.png");
	FastLoadTexture("armor/iron_1.png");
	FastLoadTexture("armor/iron_2.png");
	FastLoadTexture("armor/diamond_1.png");
	FastLoadTexture("armor/diamond_2.png");
	FastLoadTexture("armor/gold_1.png");
	FastLoadTexture("armor/gold_2.png");
	FastLoadTexture("entity/cow/cow.png");
    FastLoadTexture("particle/smoke.png");
	FastLoadTexture("particle/flame.png");
	FastLoadTexture("particle/note.png");
	FastLoadTexture("particle/bubble.png");
	FastLoadTexture("particle/explosion.png");
	// Grass uses vertex colours. No mesh or draw pass samples the old colour map.
	FastLoadTexture("item/clock.png");
	FastLoadTexture("item/compass.png");
	FastLoadTexture("environment/sky_color.png");
	FastLoadTexture("environment/rain.png");
	FastLoadTexture("environment/snow.png");
	FastLoadTexture("entity/creeper/creeper.png");
	FastLoadTexture("entity/pig/pig.png");
	FastLoadTexture("entity/sheep/sheep.png");
	FastLoadTexture("entity/sheep/sheep_fur.png");
	FastLoadTexture("entity/chicken/chicken.png");
	FastLoadTexture("entity/spider/spider.png");
	FastLoadTexture("entity/spider/spider_eyes.png");
	// Cubemap faces for the title screen. Flat title/background.png is no longer boot-critical;
	// packs without these faces fall back to tiled dirt in StateMenu.
	FastLoadTexture("title/background/panorama_0.png");
	FastLoadTexture("title/background/panorama_1.png");
	FastLoadTexture("title/background/panorama_2.png");
	FastLoadTexture("title/background/panorama_3.png");
	FastLoadTexture("title/background/panorama_4.png");
	FastLoadTexture("title/background/panorama_5.png");
	// Flat title/background.png is not loaded: the cube is primary; packs without faces use dirt.
	FastLoadTexture("particle/heart.png");
}


int TextureHelper::GetPanoramaFace(int face)
{
	if(face < 0 || face > 5)
		return -1;
	static const Textures kFaces[6] = {
		panorama0, panorama1, panorama2, panorama3, panorama4, panorama5
	};
	return GetTexture(kFaces[face]);
}

bool TextureHelper::PanoramaCubeReady()
{
	TextureManager* tm = TextureManager::Instance();
	for(int i = 0; i < 6; i++)
	{
		const int n = GetPanoramaFace(i);
		if(n < 0 || !tm->TextureDataLoaded(n))
			return false;
	}
	return true;
}

int TextureHelper::GetTexture(Textures texture)
{
	// Wrapper that reports a texture the game asks for but no pack provides. GetTextureRaw returns
	// -1 when the file is not in a FastLoadTexture list (or simply is not in the chosen pack), and
	// that -1 used to reach sceGuTexImage through SetTextureModeulate, which indexed Images[-1] --
	// a stale allocator word dereferenced as an Image*. TextureManager now refuses an out-of-range
	// number instead of reading it, so the failure is survivable, but it is also *invisible*: the
	// mob or block just renders with whatever texture was bound last. This line is what makes it
	// visible. Once per texture, so a per-frame caller cannot flood Log.txt.
	int number = GetTextureRaw(texture);

	if(number < 0 && texture >= 0 && texture < 256)
	{
		static bool reported[256] = {false};
		if(reported[texture] == false)
		{
			reported[texture] = true;
			// The count is what separates the two ways this happens, and they need different
			// fixes: a path that was never loaded, versus a path that was loaded and is being
			// asked for by a different name. Without it both read as "the art is missing".
			MC_DEBUG_LOG("texture missing: %s (TextureHelper case %d, %d name(s) registered, %d ending with this file) -- drawing with it is skipped",
			             fileName.c_str(), (int)texture,
			             TextureManager::Instance()->GetLoadedTextureCount(),
			             TextureManager::Instance()->CountLoadedEndingWith(
			                 fileName.substr(fileName.rfind('/') == std::string::npos ? 0 : fileName.rfind('/') + 1)));
		}
	}

	return number;
}

// Declared here because the hardware-art loader below runs before the definition, and the format
// a PNG is uploaded in has to match what the rest of the file asks for.
static int TextureStorageFormat(const std::string& name);

// Width and height straight out of a PNG's IHDR. Reading 24 bytes is all the creative sheet's
// shape check needs, and doing it here rather than through TextureManager avoids decoding a
// 256x256 sheet just to find out it is the wrong layout -- which then has to be thrown away.
static bool PngSize(const std::string& path, int* w, int* h)
{
    FILE* f = fopen(path.c_str(), "rb");
    if(f == NULL)
        return false;

    unsigned char hdr[24];
    const size_t got = fread(hdr, 1, sizeof(hdr), f);
    fclose(f);

    if(got != sizeof(hdr))
        return false;

    static const unsigned char kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if(memcmp(hdr, kSignature, 8) != 0 || memcmp(hdr + 12, "IHDR", 4) != 0)
        return false;

    *w = (hdr[16] << 24) | (hdr[17] << 16) | (hdr[18] << 8) | hdr[19];
    *h = (hdr[20] << 24) | (hdr[21] << 16) | (hdr[22] << 8) | hdr[23];
    return true;
}

std::string TextureHelper::PackArtPath(const std::string& name, int minW, int minH)
{
    // The panorama faces are deliberately not part of this. A pack with no cubemap used to show
    // tiled dirt on the title screen, and that is the documented fallback (see StateMenu): packs
    // ship a flat title/background.png that the cube replaced. Handing them the base pack's faces
    // would work, but it would also put the same photograph behind every pack, which is the
    // opposite of what a texture pack is for. Left alone until a pack has a panorama of its own.
    static const char kPanoramaPrefix[] = "title/background/";
    const bool panoramaFace = (name.compare(0, sizeof(kPanoramaPrefix) - 1, kPanoramaPrefix) == 0);

    const std::string inPack = texturePatch + name;
    if(fileExists(inPack))
    {
        if(panoramaFace || (minW <= 0 && minH <= 0))
            return inPack;

        int w = 0;
        int h = 0;
        if(PngSize(inPack, &w, &h) && w >= minW && h >= minH)
            return inPack;

        MC_DEBUG_LOG("texture pack: %s is %dx%d, needs at least %dx%d -- using the base pack's\n",
                     inPack.c_str(), w, h, minW, minH);
    }

    // Logged once per name per pack switch, and only when the pack genuinely does not ship the
    // file, so a pack that overrides most of the art does not flood the log. It names both paths
    // because "the base copy took over" is otherwise invisible: the game looks correct and the
    // only evidence that the pack file was skipped is the path in this line.
    static std::string lastMissing;
    if(lastMissing != name)
    {
        lastMissing = name;
        MC_DEBUG_LOG("texture pack: %s not in %s -- using the base pack's\n",
                     name.c_str(), texturePatch.c_str());
    }
    return defaulPatch + "Minecraft/" + name;
}

// Console-owned art, kept out of the pack switch. The PSP diagram and the analog well/nub are
// pictures of the hardware, and no texture pack repaints them: Eldpack, Painterly, Natural and the
// rest ship terrain, widgets and buttons, but only Minecraft/ has title/controls_psp.png,
// title/analog_well.png and title/analog_nub.png. Reading them through texturePatch therefore
// worked only while the base pack was selected, and picking any other pack silently emptied the
// Controls page and left the Calibrate page with a black cut-out and no stick -- which is exactly
// what "texture MISSING: Assets/Textures/Painterly/title/analog_nub.png" in Log.txt was saying.
//
// The same rule now covers every asset, not just these three: PackArtPath is that fallback, and
// this is its original name kept for the call sites that read better with it.
//
// A pack that does supply its own copy still wins, so this cannot take art away from a pack that
// means to draw it.
std::string TextureHelper::ConsoleArtPath(const std::string& name)
{
    return PackArtPath(name);
}

void TextureHelper::FastLoadConsoleArt(const std::string& name)
{
	// Same job as FastLoadTexture, except the path can come from the base pack. The lookup in
	// GetTextureRaw resolves through ConsoleArtPath too, so the two always agree on which file
	// was read -- a mismatch here would load one file and look up another, which reports -1.
	const std::string endName = ConsoleArtPath(name);

	BootTrace::Stage(endName.c_str());
	if(fileExists(endName) == false)
	{
		MC_DEBUG_LOG("texture MISSING: %s\n", endName.c_str());
		MC_TraceStr("tex: MISSING", endName.c_str());
		return;
	}

	TextureManager::Instance()->LoadTexture(endName, TextureStorageFormat(name));
	MC_TraceInt(endName.c_str(), TextureManager::Instance()->GetTextureNumber(endName));
}

int TextureHelper::GetTextureRaw(Textures texture)
{
    // One resolution per texture per pack. ResolveTextureRaw below opens a path, checks it
    // against the selected pack and scans TextureManager's name list -- none of which can
    // change while a pack stays loaded, so repeating it for every HUD sprite on every frame
    // is pure cost. Only hits are remembered: a miss has to keep going through the resolve
    // path so the report in GetTexture still names the file that was actually looked for.
    //
    // The stamp is TextureManager's name-list version, not "the pack has not changed": the list
    // is erased into as well as appended to (see RemoveTexture), so a number is only meaningful
    // against the exact list it was found in.
    const int slot = (int)texture;
    if(slot < 0 || slot >= (int)TextureCount)
        return ResolveTextureRaw(texture);

    const int version = TextureManager::Instance()->GetNamesVersion();

    if(resolvedVersion[slot] == version && resolvedNumber[slot] >= 0)
        return resolvedNumber[slot];

    const int number = ResolveTextureRaw(texture);

    // A miss is remembered too, but only for the same list: if the list changes, the name may
    // since have arrived, and a stale miss would report a texture that is actually loaded. The
    // per-texture report in GetTexture makes the first miss visible either way.
    resolvedVersion[slot] = version;
    resolvedNumber[slot] = number;
    return number;
}

int TextureHelper::ResolveTextureRaw(Textures texture)
{
    // Legacy cases below fall through to the "return 0" that used to be the switch's default.
	switch(texture)
	{		/*case ESRB:
		{
			fileName = PackArtPath("title/esrb.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;*/
		case Genesis:
		{
			fileName = PackArtPath("title/mojang_splash_screen.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		/*case YJ:
		{
			fileName = PackArtPath("title/YJ.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;*/
		case Logo:
		{
			fileName = PackArtPath("environment/moon.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Utils:
		{
			fileName = PackArtPath("hud/utils.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Xpbar:
		{
			fileName = PackArtPath("hud/xpbar.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Dirt:
		{
			fileName = PackArtPath("title/dirt.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Terrain1:
		{
			fileName = PackArtPath("terrain.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case Terrain2:
		{
			fileName = PackArtPath("terrain_mips.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case WaterAnimation:
		{
			fileName = PackArtPath("water_still.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case LavaAnimation:
		{
			fileName = PackArtPath("lava_still.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case FireAnimation:
		{
			fileName = PackArtPath("fire_0.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case FireAnimation2:
		{
			fileName = PackArtPath("fire_1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case PortalAnimation:
		{
			// 16x512, thirty-two 16px frames. Copied into the terrain atlas by UpdateWorldAnimation.
			fileName = PackArtPath("portal.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case Items1:
		{
			fileName = PackArtPath("items.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Blue:
		{
			fileName = PackArtPath("hud/blue.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Sun:
		{
			fileName = PackArtPath("environment/sun.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case Moon:
		{
			fileName = PackArtPath("environment/moon.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case Stars:
		{
			fileName = PackArtPath("environment/stars.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case SnowBall3:
		{
			fileName = PackArtPath("entity/snowball.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case arrowProjectileTexture:
		{
			fileName = PackArtPath("entity/arrow.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case dpadTexture:
		{
			// 32x16: the up cell at (0,0) and the down cell at (16,0). Missing from a texture pack that
			// predates it, in which case the hints are simply not drawn -- the box still scrolls, and
			// the key presses are the same, so this is decoration and not a dependency.
			fileName = PackArtPath("title/dpad.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case buttonIconsTexture:
		{
			// -1 for a pack without the sheet; callers name the button in words instead.
			fileName = PackArtPath("title/buttons.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case villagerTradeTexture:
		{
			fileName = PackArtPath("gui/villager_trade.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case zombieTexture:
		{
			fileName = PackArtPath("entity/zombie/zombie.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case ironGolemTexture:
		{
			fileName = PackArtPath("entity/iron_golem.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case skeletonTexture:
		{
			fileName = PackArtPath("entity/skeleton/skeleton.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case villagerFarmerTexture:
		{
			fileName = PackArtPath("entity/villager/farmer.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case villagerLibrarianTexture:
		{
			fileName = PackArtPath("entity/villager/librarian.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case villagerPriestTexture:
		{
			fileName = PackArtPath("entity/villager/priest.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case villagerSmithTexture:
		{
			fileName = PackArtPath("entity/villager/smith.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case villagerButcherTexture:
		{
			fileName = PackArtPath("entity/villager/butcher.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case villagerBabyTexture:
		{
			fileName = PackArtPath("entity/villager/villager_baby.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case Steve:
		{
			fileName = PackArtPath("entity/player_skins/steve.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case lameCraft:
		{
			fileName = PackArtPath("title/logo.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Buttons:
		{
			fileName = PackArtPath("title/menu_elements.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case AchievementBg:
		{
			fileName = ConsoleArtPath("title/achievement_bg.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case AchievementIcons:
		{
			fileName = ConsoleArtPath("title/achievement_icons.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case MenuPanels:
		{
			fileName = ConsoleArtPath("title/menu_panels.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case LceWidgets:
		{
			fileName = PackArtPath("title/lce_widgets.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case ControlsPsp:
		{
			fileName = ConsoleArtPath("title/controls_psp.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case AnalogWell:
		{
			fileName = ConsoleArtPath("title/analog_well.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case AnalogNub:
		{
			fileName = ConsoleArtPath("title/analog_nub.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case Rectangles:
		{
			fileName = PackArtPath("title/choose_rectangles.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Load:
		{
			fileName = PackArtPath("title/load.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Red:
		{
			fileName = PackArtPath("hud/red.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case Black:
		{
			fileName = PackArtPath("hud/black.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case PumpkinMask:
		{
			fileName = PackArtPath("hud/pumpkinblur.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case PortalFade:
		{
			fileName = PackArtPath("hud/portalfade.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case clouds1:
		{
			fileName = PackArtPath("environment/clouds.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case inv:
		{
			fileName = PackArtPath("gui/inventory1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case invCreative:
		{
			fileName = PackArtPath("gui/inventory_creative.png", 195, 168);
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case crt:
		{
			fileName = PackArtPath("gui/crafting_table.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case cht:
		{
			fileName = PackArtPath("gui/chest.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case fur:
		{
			fileName = PackArtPath("gui/furnace.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case cursor:
		{
			fileName = PackArtPath("gui/cursor.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case invSlider:
		{
			fileName = PackArtPath("gui/slider.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case furFire:
		{
			fileName = PackArtPath("gui/fire.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case furArrow:
		{
			fileName = PackArtPath("gui/arrow.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case invCell:
		{
			fileName = PackArtPath("gui/cell.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case leatherArmor1:
		{
			fileName = PackArtPath("armor/cloth_1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case leatherArmor2:
		{
			fileName = PackArtPath("armor/cloth_2.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case chainmailArmor1:
		{
			fileName = PackArtPath("armor/chain_1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case chainmailArmor2:
		{
			fileName = PackArtPath("armor/chain_2.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case ironArmor1:
		{
			fileName = PackArtPath("armor/iron_1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case ironArmor2:
		{
			fileName = PackArtPath("armor/iron_2.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case diamondArmor1:
		{
			fileName = PackArtPath("armor/diamond_1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case diamondArmor2:
		{
			fileName = PackArtPath("armor/diamond_2.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case goldenArmor1:
		{
			fileName = PackArtPath("armor/gold_1.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case goldenArmor2:
		{
			fileName = PackArtPath("armor/gold_2.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case cowTexture:
		{
			fileName = PackArtPath("entity/cow/cow.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case smokeTexture:
		{
			fileName = PackArtPath("particle/smoke.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case flameTexture:
		{
			fileName = PackArtPath("particle/flame.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case noteTexture:
		{
			fileName = PackArtPath("particle/note.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case bubbleTexture:
		{
			fileName = PackArtPath("particle/bubble.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case explosionTexture:
		{
			fileName = PackArtPath("particle/explosion.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
        case vegetationColorMap:
		{
			fileName = PackArtPath("colormap/grass.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case clockTexture:
		{
			fileName = PackArtPath("item/clock.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case compassTexture:
		{
			fileName = PackArtPath("item/compass.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case skyColorTexture:
		{
			fileName = PackArtPath("environment/sky_color.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case rainTexture:
		{
			fileName = PackArtPath("environment/rain.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case snowTexture:
		{
			fileName = PackArtPath("environment/snow.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case creeperTexture:
		{
			fileName = PackArtPath("entity/creeper/creeper.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case pigTexture:
		{
			fileName = PackArtPath("entity/pig/pig.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case sheepTexture:
		{
			fileName = PackArtPath("entity/sheep/sheep.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case sheepFurTexture:
		{
			fileName = PackArtPath("entity/sheep/sheep_fur.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case chickenTexture:
		{
			fileName = PackArtPath("entity/chicken/chicken.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case spiderTexture:
		{
			fileName = PackArtPath("entity/spider/spider.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case spiderEyesTexture:
		{
			fileName = PackArtPath("entity/spider/spider_eyes.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case background:
		{
			fileName = PackArtPath("title/background.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case panorama0:
		{
			fileName = texturePatch + "title/background/panorama_0.png";
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case panorama1:
		{
			fileName = texturePatch + "title/background/panorama_1.png";
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case panorama2:
		{
			fileName = texturePatch + "title/background/panorama_2.png";
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case panorama3:
		{
			fileName = texturePatch + "title/background/panorama_3.png";
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case panorama4:
		{
			fileName = texturePatch + "title/background/panorama_4.png";
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case panorama5:
		{
			fileName = texturePatch + "title/background/panorama_5.png";
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		case heartTexture:
		{
			fileName = PackArtPath("particle/heart.png");
			return TextureManager::Instance()->GetTextureNumber(fileName);
		}
		break;
		// ESRB and YJ are still in the Textures enum but their art (title/esrb.png, title/YJ.png) is in
		// no pack, which is why their cases above are commented out. They used to fall through to the
		// "return 0" below the switch, and that was worse than it looks: 0 is a valid texture number, so
		// a request for one of these was indistinguishable from a real texture and drew whatever happened
		// to be bound last. Answering -1 here is what GetTexture's missing-texture report keys on, so the
		// request becomes visible (once) instead of silent.
		default:
			return -1;
	}
	return 0;
}

void TextureHelper::SetTexturePack(std::string name)
{
    TextureManager::Instance()->RemoveTextures();

	SetTextureFolderName(name+"/");

    // The list these numbers index has just been thrown away, so any number cached anywhere is
    // now a guess. MenuChrome resolves its widget sheet through GetTexture and keeps the answer
    // for the session; without this the buttons keep drawing from whatever later occupies the
    // slot the sheet used to be in.
    MenuChrome::InvalidateCaches();

    // Every name below resolves against a different file than it did a moment ago, so the answers
    // GetTextureRaw remembered for the previous pack are no longer answers.
    for(int i = 0; i < (int)TextureCount; i++)
    {
        resolvedVersion[i] = -1;
        resolvedNumber[i] = -1;
    }

    // The same list Init loaded, so every sprite built at boot keeps its number.
    LoadTextureSet();

    ApplySavedSkin();

    // Both lists exist by now; printing them makes a boot and a post-switch dump directly
    // comparable, which is the only way to tell "the same files in the same order" from
    // "looks fine in the screenshot but the sprite is drawing somebody else's art".
    TextureManager::Instance()->DumpNames("switch");
}

void TextureHelper::FastRemoveTexture(std::string name)
{

}

void TextureHelper::RemoveConstTextures()
{
    TextureManager::Instance()->RemoveConstTextures();
}

// HOW MANY BYTES A TEXTURE IS ALLOWED TO TAKE
//
// Every texture the game loads is kept in the heap as swizzled pixels, and the loader's default is
// GU_PSM_8888 -- four bytes per texel. Two bytes is enough for most of this game's art, and the
// difference is not small: the ~80 textures read at boot occupy about 7.5 MB at four bytes per
// texel, which is roughly 40% of the partition the game is given. That partition is exactly what
// world entry runs out of.
//
// So the big, fully opaque UI and menu art is stored at two bytes per texel instead. The list below
// is deliberately short, and a texture is on it only if BOTH of these hold:
//
//   1. Nothing reads or writes it pixel by pixel. TextureManager's getRed/getGreen/getBlue/
//      getAlpha/setColour/getPixelRaw/setPixelRaw index a texel as two 16-bit halves and are
//      written for 8888 alone. The animated tiles (terrain, terrain_mips, standard water and lava, fire,
//      portal), the clock/compass frame copies into items.png, the sky-colour sampling and the
//      alpha test the block and item meshes build from all go through them, so every one of those
//      textures stays 8888. Handing a two-byte image to one of those would write into the
//      neighbouring texel -- and one texel past the end of the buffer, for the last pixel.
//   2. Fully opaque, so 5551's single alpha bit costs nothing. Anything with a soft edge is left
//      alone: clouds, sun, moon, rain, snow, the particles, and the screen overlays.
//
// The saving is about 2.4 MB and it is almost all in menus (three 480x272-or-so rasters each
// rounding up to 512x512 and costing a full megabyte apiece), so a mistake here shows up as hard
// edges or banding on a menu rather than as something subtle. Nothing else about the texture
// changes: SetTexture passes image->ColorMode to sceGuTexMode, so the GE is told the format the
// loader actually used.
static bool NameEndsWith(const std::string& name, const char* suffix)
{
    const size_t n = strlen(suffix);
    if(name.size() < n)
        return false;
    return name.compare(name.size() - n, n, suffix) == 0;
}

static int TextureStorageFormat(const std::string& name)
{
    // These are the names FastLoadTexture is called with -- pack-relative paths with no leading
    // slash, so a suffix of "/title/background.png" would never match "title/background.png" (it is
    // one character too long and the slash is not there). An earlier version of this table was
    // written that way and matched nothing at all, which is worth remembering: the symptom was not
    // a broken texture, it was a change that silently did nothing.
    static const char* const kOpaque16[] =
    {
        "title/background.png",            // 512x289 -> 512x512: 1.0 MB -> 0.5 MB (flat fallback)
        "title/background/panorama_0.png", // 256x256 cubemap faces: 128 KB each as 5551
        "title/background/panorama_1.png",
        "title/background/panorama_2.png",
        "title/background/panorama_3.png",
        "title/background/panorama_4.png",
        "title/background/panorama_5.png",
        "title/mojang_splash_screen.png",  // 480x272 -> 512x512: 1.0 MB -> 0.5 MB
        "hud/xpbar.png",                   // 480x272 -> 512x512: 1.0 MB -> 0.5 MB, then cropped to the painted bar
        "environment/stars.png",           // black field, white dots, added onto the sky: 1.0 MB -> 0.5 MB
        "title/dirt.png",
        "title/choose_rectangles.png",
        "gui/inventory1.png",
        "gui/inventory_creative.png",
        "gui/furnace.png",
        "gui/crafting_table.png",
        "gui/chest.png",
        "gui/villager_trade.png",

        // Removed again, and this is what the rule above is for -- both were on the list and both
        // broke the menus on a real screen.
        //
        // "title/menu_elements.png" is the button sheet, and it holds the changelog panel cell at
        // (87,60), an 8x8 black square at alpha 105 that the menu scales to 60x22 as a translucent
        // backdrop. ONE alpha bit cannot express 41%: with the old conversion it came out solid
        // black, and once the conversion above is corrected it comes out invisible instead. There is
        // no threshold that is right, because the texture does not have hard alpha. Its button faces
        // also carry a smoothed bevel -- greys 127/129/124/123/131/127/129/128 down one column -- and
        // 5-bit colour flattened that to an alternating 123/132, which bands at the menu's 2x scale.
        // 32 KB.
        //
        // "title/logo.png" is 701 antialiased pixels spanning alpha 1..255, the MINECRAFT wordmark on
        // the title screen. A single bit turns a soft edge into a cut one; it is the largest artwork
        // the player looks at and it is 128 KB. Both together cost 160 KB of the ~2.4 MB this table
        // saves, and the rest of the list is unaffected: background/xpbar/splash are large and their
        // soft pixels are a one-pixel border or a near-opaque edge (see the notes on each), and the
        // gui/ sheets and choose_rectangles.png carry hard alpha only.
    };

    for(size_t i = 0; i < sizeof(kOpaque16) / sizeof(kOpaque16[0]); i++)
    {
        if(NameEndsWith(name, kOpaque16[i]))
            return GU_PSM_5551;
    }
    return GU_PSM_8888;
}

// ---------------------------------------------------------------------------
// The title-screen art is the only part of the boot texture set that no frame inside a world ever
// samples, so it is the cheapest memory in the game to give back.
//
// The list is SHORT and it is short for a reason: most of the menu art is not menu-only. `Buttons`
// (title/menu_elements.png) is rebuilt as the buttons of the in-world pause menu by StatePlay and
// StatePlayCreative, `Dirt` is the loading screen's backdrop and StateUpdate's, and `Load` is the
// loading bar in both. Freeing any of those when a world starts would leave the pause menu and the
// loading screen blank, which is a worse bug than the one this is fixing. Only these four are
// reached from StateMenu alone (verified by grepping every use of the enum, not the file name):
//
//   title/logo.png              StateMenu's logoSprite, and nothing else            ~256 KB
//   title/choose_rectangles.png StateMenu's selection rectangles, and nothing else   ~64 KB
//   title/mojang_splash_screen.png  boot only; Enum `Genesis` is not referenced by any frame in
//                               Scripts at all, so this is also the one that is never reloaded  ~512 KB
//
// The title cubemap (six 256² 5551 faces, ~768 KB) is released with the world and asked for again
// on the way back to the menu. If the heap cannot take the faces back, the cube draw skips a
// missing face and the sky fill behind it shows through. The reload is logged either way.
//
// ReleaseTextureData frees the pixels and KEEPS the slot, which is what makes this safe to do under
// Sprite objects that already cached the number: a released texture resolves to its number but draws
// nothing (SafeImage treats a null ImageData as absent), and the number never moves. That matters
// because StateMenu builds its sprites once at boot and they live for the whole session -- a world is
// Pushed over the menu rather than replacing it, so the menu is paused, not destroyed. The reload
// therefore belongs in StateMenu::Resume (the way back in), not StateMenu::Init.
// ---------------------------------------------------------------------------
static const char* const kMenuOnlyTextures[] =
{
    "title/logo.png",
    "title/choose_rectangles.png",
    "title/mojang_splash_screen.png",   // boot only: released and never reloaded
};
static const int kMenuOnlyTextureCount = (int)(sizeof(kMenuOnlyTextures) / sizeof(kMenuOnlyTextures[0]));

static const char* const kPanoramaFaces[] =
{
    "title/background/panorama_0.png",
    "title/background/panorama_1.png",
    "title/background/panorama_2.png",
    "title/background/panorama_3.png",
    "title/background/panorama_4.png",
    "title/background/panorama_5.png",
};
static const int kPanoramaFaceCount = (int)(sizeof(kPanoramaFaces) / sizeof(kPanoramaFaces[0]));

static const char* const kGuiSheets[] =
{
    "gui/inventory1.png",
    "gui/inventory_creative.png",
    "gui/crafting_table.png",
    "gui/chest.png",
    "gui/furnace.png",
    "gui/villager_trade.png",
};
static const int kGuiSheetCount = (int)(sizeof(kGuiSheets) / sizeof(kGuiSheets[0]));

// The panels released while no container is open -- every sheet above EXCEPT the inventory.
//
// gui/inventory1.png is kept resident for the whole session on purpose. This list exists because a
// released texture resolves to its number but draws nothing, so a panel whose reload fails is not a
// slow panel, it is an invisible one: pressing L+R painted the background dim and no inventory at
// all, with nothing on screen to say why. The reload allocates a 256 KB power-of-two slab per sheet
// and can fail against a fragmented survival heap -- and the inventory is the one panel a player
// opens constantly, so it is the one where that failure is not survivable.
//
// The cost is real and was measured: inventory1.png is 176x138, which pads to 256x256 at 2 bytes per
// texel, so it holds 128 KB permanently instead of only while the panel is up. Set against ~11 MB
// free in a running survival world that is ~1%, and it buys the menu never coming up blank.
static const char* const kGuiSheetsReleasedOnClose[] =
{
    "gui/inventory_creative.png",
    "gui/crafting_table.png",
    "gui/chest.png",
    "gui/furnace.png",
    "gui/villager_trade.png",
};
static const int kGuiSheetsReleasedOnCloseCount =
    (int)(sizeof(kGuiSheetsReleasedOnClose) / sizeof(kGuiSheetsReleasedOnClose[0]));

// Title and options art a world frame never samples. Brought back by EnsureMenuTextures.
// Achievement icons stay: the in-world unlock toast draws them.
static const char* const kIdleMenuSheets[] =
{
    "title/achievement_bg.png",
    "title/controls_psp.png",
    "title/analog_well.png",
    "title/analog_nub.png",
    "title/menu_panels.png",
    "hud/pumpkinblur.png",
};
static const int kIdleMenuSheetCount = (int)(sizeof(kIdleMenuSheets) / sizeof(kIdleMenuSheets[0]));

void TextureHelper::ReleaseArtList(const char* const* names, int count)
{
    TextureManager* tm = TextureManager::Instance();
    for(int i = 0; i < count; i++)
    {
        const std::string path = PackArtPath(names[i]);
        const int number = tm->GetTextureNumber(path);
        if(number >= 0 && tm->TextureDataLoaded(number))
            tm->ReleaseTextureData(number);
    }
}

void TextureHelper::ReloadArtList(const char* const* names, int count)
{
    TextureManager* tm = TextureManager::Instance();
    for(int i = 0; i < count; i++)
    {
        const std::string path = PackArtPath(names[i]);
        const int number = tm->GetTextureNumber(path);
        if(number < 0 || tm->TextureDataLoaded(number))
            continue;
        tm->ReloadTextureData(number, TextureStorageFormat(names[i]));
        if(tm->TextureDataLoaded(number) == false)
            Aurora::Utils::Logger::Instance()->LogMessage("texture reload failed: %s\n", names[i]);
    }
}

void TextureHelper::ReleaseMenuTextures()
{
    TextureManager* tm = TextureManager::Instance();
    for(int i = 0; i < kMenuOnlyTextureCount; i++)
    {
        int number = tm->GetTextureNumber(PackArtPath(kMenuOnlyTextures[i]));
        if(number >= 0)
        {
            tm->ReleaseTextureData(number);
        }
        else
        {
            // Says so rather than silently doing nothing, which is the defect the storage-format
            // table's own history is a warning about: a name that matches nothing looks exactly
            // like a release that worked, until the memory is measured.
            MC_TraceStr("menu art not resident, release was a no-op", kMenuOnlyTextures[i]);
        }
    }
    ReleaseArtList(kPanoramaFaces, kPanoramaFaceCount);
    // Only the panels that are released while closed. gui/inventory1.png stays resident through the
    // world -- see kGuiSheetsReleasedOnClose for why a blank inventory is not a survivable failure.
    ReleaseArtList(kGuiSheetsReleasedOnClose, kGuiSheetsReleasedOnCloseCount);
    ReleaseArtList(kIdleMenuSheets, kIdleMenuSheetCount);
    tm->LogTextureUsage("while a world runs");
}

void TextureHelper::EnsureMenuTextures()
{
    TextureManager* tm = TextureManager::Instance();
    struct mallinfo mi = mallinfo();
    Aurora::Utils::Logger::Instance()->LogMessage(
        "menu art reload begin: totalFreeKB=%u maxFreeKB=%u mallFreeKB=%d mallUsedKB=%d mallArenaKB=%d\n",
        (unsigned)(sceKernelTotalFreeMemSize() / 1024),
        (unsigned)(sceKernelMaxFreeMemSize() / 1024),
        (int)(mi.fordblks / 1024), (int)(mi.uordblks / 1024), (int)(mi.arena / 1024));
    int reloaded = 0;
    int stillMissing = 0;
    for(int i = 0; i < kMenuOnlyTextureCount; i++)
    {
        if(strcmp(kMenuOnlyTextures[i], "title/mojang_splash_screen.png") == 0)
            continue;   // boot only
        int number = tm->GetTextureNumber(PackArtPath(kMenuOnlyTextures[i]));
        if(number < 0)
        {
            continue;
        }
        if(tm->TextureDataLoaded(number))
        {
            reloaded++;             // never released in the first place, so nothing to do
            continue;
        }
        tm->ReloadTextureData(number, TextureStorageFormat(kMenuOnlyTextures[i]));
        if(tm->TextureDataLoaded(number))
        {
            reloaded++;
        }
        else
        {
            // The menu will draw a hole where this one belongs. Reported rather than passed over:
            // this is the only symptom when a reload cannot allocate, and the launcher log is the
            // only place it can be seen on hardware.
            stillMissing++;
            Aurora::Utils::Logger::Instance()->LogMessage("menu art could not be reloaded: %s\n",
                kMenuOnlyTextures[i]);
        }
    }
    ReloadArtList(kPanoramaFaces, kPanoramaFaceCount);
    ReloadArtList(kIdleMenuSheets, kIdleMenuSheetCount - 1); // pumpkinblur is the last entry; the world reloads it
    tm->LogTextureUsage("back at the menu");
    Aurora::Utils::Logger::Instance()->LogMessage(
        "menu art reload end: totalFreeKB=%u maxFreeKB=%u resident=%d missing=%d\n",
        (unsigned)(sceKernelTotalFreeMemSize() / 1024),
        (unsigned)(sceKernelMaxFreeMemSize() / 1024),
        reloaded, stillMissing);
    if(stillMissing > 0)
    {
        Aurora::Utils::Logger::Instance()->LogMessage("menu art reload: %d of %d resident, %d missing\n",
            reloaded, kMenuOnlyTextureCount - 1, stillMissing);
    }
}

// Every sheet of the six has to come back, and the old version of this function decided that from
// ONE probe -- gui/inventory1.png. If that one reloaded and any other did not (the reload allocates
// ~128 KB per sheet and can fail on a fragmented heap), the probe said "resident", nothing ever
// retried, and the panel that needed the missing sheet drew an empty box for the rest of the
// session. That is a chest GUI that appears on one boot and not on the next with nothing in the log
// to explain it, because the failure had already been reported once and then swallowed.
//
// So the state is per set, not per probe: 2 means all six are actually resident, 0 means a panel is
// open but at least one sheet is still missing, 1 means closed. While it is 0 the reload is retried
// -- the memory that refused the allocation can come back (a column unloads, a mob despawns) -- but
// only every retryInterval frames, because ReloadArtList writes a line to Log.txt for each sheet it
// cannot load and retrying every frame would fill the card in a few seconds.
void TextureHelper::SyncGameplaySheets(bool open)
{
    static int state = 1;          // 1 = released, 2 = open and complete, 0 = open but incomplete
    static int retryIn = 0;        // frames left before an incomplete set is attempted again
    const int retryInterval = 15;  // a quarter second at 60 fps

    if(open == false)
    {
        if(state != 1)
        {
            ReleaseArtList(kGuiSheetsReleasedOnClose, kGuiSheetsReleasedOnCloseCount);
            state = 1;
        }
        retryIn = 0;               // the next open attempts immediately
        return;
    }

    if(state == 2)
        return;
    if(retryIn > 0)
    {
        retryIn--;
        return;
    }

    ReloadArtList(kGuiSheets, kGuiSheetCount);

    TextureManager* tm = TextureManager::Instance();
    state = 2;
    for(int i = 0; i < kGuiSheetCount; i++)
    {
        const int number = tm->GetTextureNumber(PackArtPath(kGuiSheets[i]));
        if(number < 0 || tm->TextureDataLoaded(number) == false)
        {
            // Logged by ReloadArtList with the name that failed; this only decides when to look again.
            state = 0;
            retryIn = retryInterval;
            break;
        }
    }
}

void TextureHelper::SyncPumpkinMask(bool on)
{
    static const char* const kPumpkin = "hud/pumpkinblur.png";
    TextureManager* tm = TextureManager::Instance();
    const int probe = GetTexture(PumpkinMask);
    const bool resident = (probe >= 0 && tm->TextureDataLoaded(probe));
    if(on)
    {
        if(resident == false)
            ReloadArtList(&kPumpkin, 1);
    }
    else if(resident)
    {
        ReleaseArtList(&kPumpkin, 1);
    }
}

// Preserve authored skins. When a pack has no Nether painting of its own,
// harmonise only the fallback in memory. The loader discards it on a switch.
static void ShadeNetherFallback(int id,int terrain,const std::string& file){
    if(id<0 || terrain<0)return;
    auto tm=TextureManager::Instance();
    int n=(int)tm->getWidth(terrain)/16;
    if(n<1 || n>64 || tm->getHeight(terrain)<16*n)return;
    bool white=file=="ghast.png" || file=="ghast_shooting.png";
    int col=white?2:0,row=white?14:file=="blaze.png"?2:4;
    // Sample the local wool, gold or magma using eight brightness bands.
    unsigned shades[8]={};int errors[8]={1024,1024,1024,1024,1024,1024,1024,1024};
    for(int j=0;j<n;j++)for(int i=0;i<n;i++){
        unsigned p=tm->getPixelRaw(col*n+i,row*n+j,terrain);
        if((p>>24)<192)continue;
        int lum=((p&255)+2*((p>>8)&255)+((p>>16)&255))/4;
        for(int k=0;k<8;k++){
            int e=abs(lum-32*k-16);
            if(e<errors[k]){errors[k]=e;shades[k]=p;}
        }
    }
    int w=tm->getWidth(id),h=tm->getHeight(id);
    for(int j=0;j<h;j++)for(int i=0;i<w;i++){
        unsigned p=tm->getPixelRaw(i,j,id);
        if(!(p>>24))continue;
        int red=p&255,green=(p>>8)&255,blue=(p>>16)&255;
        if(white && (red<115 || abs(red-green)>25))continue; // eyes and mouth
        int k=(red+green*2+blue)/128;
        if(errors[k]>48)continue;
        unsigned mixed=p&0xff000000u;
        for(int b=0;b<24;b+=8)
            mixed|=((2*((p>>b)&255)+((shades[k]>>b)&255))/3)<<b;
        tm->setPixelRaw(i,j,mixed,id);
    }
    tm->FlushTexelRegion(0,0,w-1,h-1,id);
}

int TextureHelper::NetherTexture(const char* name)
{
    std::string file=name,path="entity/nether/"+file;
    const char* legacy=file=="zombie_pigman.png"?"entity/pig/pigzombie.png":
        file=="ghast.png"?"entity/ghast/ghast.png":
        file=="ghast_shooting.png"?"entity/ghast/ghast_shooting.png":
        file=="blaze.png"?"entity/blaze.png":
        file=="magmacube.png"?"entity/slime/magmacube.png":"item/fire_charge.png";
    if(!fileExists(texturePatch+path) && fileExists(texturePatch+legacy))path=legacy;
    std::string key=PackArtPath(path);
    int id=TextureManager::Instance()->GetTextureNumber(key);
    if(id<0 && fileExists(key)){
        FastLoadTexture(path);
        id=TextureManager::Instance()->GetTextureNumber(key);
        if(defaultFolder!="Minecraft/" && key!=texturePatch+path && file!="zombie_pigman.png")
            ShadeNetherFallback(id,GetTexture(Terrain1),file);
    }
    return id;
}

void TextureHelper::FastLoadTexture(std::string name, int minW, int minH)
{
    // Resolve through PackArtPath, not straight out of texturePatch: a pack that does not ship
    // this file gets the base pack's copy instead of loading nothing. GetTextureRaw answers from
    // the same resolver, so the two cannot disagree about which file this number belongs to --
    // a mismatch there loads one file and looks up another, which reports -1 forever.
    std::string endName = PackArtPath(name, minW, minH);

    // Name the asset before reading it, and say so if it is not there at all.
    //
    // The order matters: recording it first makes the last line of Log.txt name the file that did not
    // finish loading, which is what a console that stops during startup has to tell us. This sits here
    // rather than in each caller so that one place covers every texture the game loads, including the
    // seventy-odd that TextureHelper::Init reads in a row.
    //
    // The existence check is the other half. The emulator reads the development folder, where a missing
    // asset is invisible; a real console reads whatever was actually copied to the card, where that same
    // asset is simply absent. If the two disagree about whether the game starts, this is one of the
    // first things that should show up in the log.
    BootTrace::Stage(endName.c_str());
    if(fileExists(endName) == false)
    {
        MC_DEBUG_LOG("texture MISSING: %s\n", endName.c_str());
        MC_TraceStr("tex: MISSING", endName.c_str());
    }

    int format=TextureStorageFormat(name);
    // These CPU-only animation strips replace alpha on upload. Use native RGB565
    // for oversized sheets while retaining every source frame and texel.
    if(name=="water_still.png" || name=="lava_still.png"){
        int w=0,h=0;
        if(PngSize(endName,&w,&h) && w==32 && h>512 && h%32==0)format=GU_PSM_5650;
    }
    TextureManager::Instance()->LoadTexture(endName,format);

    // The texture number it landed on, keyed by the path, so the trace says both which file was read
    // and what came back. A negative number here is a load that quietly produced nothing, which is
    // the failure that later shows up as a blank or wrongly-textured face rather than as a crash.
    MC_TraceInt(endName.c_str(), TextureManager::Instance()->GetTextureNumber(endName));
}

void TextureHelper::SetTextureFolderName(std::string name)
{
	defaultFolder = name;
	texturePatch = defaulPatch + defaultFolder;
	SaveTexturePackPath();
}

void TextureHelper::SaveTexturePackPath()
{
	unsigned int pathLength = defaultFolder.size();

	FILE * pFile;
	pFile = fopen("Config/texturepack.cf","wb");

	if(pFile == NULL)
		return;

    fwrite(&pathLength,sizeof(unsigned int),1,pFile);
	fwrite(defaultFolder.c_str(),1,pathLength,pFile);

	//close file
	fclose(pFile);
}

void TextureHelper::LoadTexturePackPath()
{
	unsigned int pathLength = 0;

	MC_Trace("tex: LoadTexturePackPath enter");

    FILE * pFile;
	pFile = fopen("Config/texturepack.cf","rb");

    if(pFile == NULL)
    {
        MC_Trace("tex: Config/texturepack.cf absent, using Minecraft/");
        defaultFolder = "Minecraft/";
        return;
    }

    MC_Trace("tex: Config/texturepack.cf opened");

    fread(&pathLength,sizeof(unsigned int),1,pFile);
    MC_TraceUInt("tex: stored pack path length", pathLength);

	// A length read straight off the card is not a length that can be trusted.
	//
	// This was new char[pathLength+1] with no check at all, so a truncated, empty, or foreign-format
	// file -- anything whose first four bytes are not the length some earlier build wrote -- asked the
	// allocator for up to about 4 GB. On a console that is a hard failure with nothing logged, and it
	// is invisible in the emulator for two independent reasons: the file is usually absent there, so
	// the early return above hides the whole path, and the emulator's allocator will not fault the
	// same way one that has to fit in 24 MB does.
	//
	// The bound is deliberately loose. Real pack folder names are a few dozen characters, so anything
	// past a few hundred is corruption rather than a pack, and tightening it further would break a
	// legitimate pack to guard against a case that cannot occur.
	const unsigned int kMaxTexturePackPath = 512;
	if(pathLength > kMaxTexturePackPath)
	{
		MC_Trace("tex: ERROR implausible path length, refusing it and using Minecraft/");
		fclose(pFile);
		defaultFolder = "Minecraft/";
		return;
	}

	char* c = new char[pathLength+1];
    size_t got = fread(c,1,pathLength,pFile);
	// Terminated at the bytes actually read rather than at pathLength: a short file would otherwise
	// leave uninitialised heap in the string.
    c[got] = '\0';
    MC_TraceStr("tex: pack folder from config", c);
    defaultFolder = c;
    delete[] c;

	//close file
	fclose(pFile);

	MC_TraceStr("tex: pack folder chosen", defaultFolder.c_str());

	if(fileExists(defaulPatch+defaultFolder+"terrain.png") == false) // if this texture pack doesn't exist at the moment
	{
		MC_Trace("tex: pack has no terrain.png, falling back to Minecraft/");
        defaultFolder = "Minecraft/"; // return to default one
	}

	MC_TraceStr("tex: final pack folder", defaultFolder.c_str());
}

static bool SkinNameSafe(const char* name)
{
    if (name == NULL || name[0] == 0)
        return false;
    if (strchr(name, '/') != NULL || strchr(name, '\\') != NULL)
        return false;
    if (strstr(name, "..") != NULL)
        return false;
    return true;
}

Aurora::Graphics::Image* TextureHelper::LoadPlayerSkinImage(const char* name, int swizzle)
{
    bool steve = (name == NULL || name[0] == 0 || strcmp(name, "Steve") == 0);
    std::string path;
    if (steve)
        path = PackArtPath("entity/player_skins/steve.png");
    else
    {
        if (SkinNameSafe(name) == false)
            return NULL;
        path = std::string("Skins/") + name;
    }

    Aurora::Graphics::Image* fresh = TextureManager::Instance()->LoadPng(path.c_str(), GU_PSM_8888, swizzle, 0, 1);
    if (fresh == NULL || fresh->Width != 64 || fresh->Height != 32)
    {
        if (fresh != NULL)
        {
            if (fresh->ImageData != NULL && fresh->vRam == 0)
                free(fresh->ImageData);
            delete fresh;
        }
        return NULL;
    }
    return fresh;
}

bool TextureHelper::InstallPlayerSkin(const char* name)
{
    int slot = GetTexture(Steve);
    if (slot < 0)
        return false;

    bool steve = (name == NULL || name[0] == 0 || strcmp(name, "Steve") == 0);
    Aurora::Graphics::Image* fresh = LoadPlayerSkinImage(steve ? "Steve" : name, 1);
    if (fresh == NULL)
    {
        Aurora::Utils::Logger::Instance()->LogMessage("player skin: could not use %s\n", name != NULL ? name : "Steve");
        return false;
    }

    TextureManager::Instance()->ReplaceImage(slot, fresh);
    playerSkinFile = steve ? "Steve" : name;
    Aurora::Utils::Logger::Instance()->LogMessage("player skin: %s\n", playerSkinFile.c_str());
    return true;
}

void TextureHelper::ApplySavedSkin()
{
    char raw[80];
    raw[0] = 0;
    FILE* f = fopen("Config/skin.txt", "rb");
    if (f != NULL)
    {
        if (fgets(raw, (int)sizeof(raw), f) == NULL)
            raw[0] = 0;
        fclose(f);
    }
    for (int i = 0; raw[i] != 0; i++)
    {
        if (raw[i] == '\n' || raw[i] == '\r')
            raw[i] = 0;
    }
    if (raw[0] == 0)
    {
        playerSkinFile = "Steve";
        return;
    }
    if (InstallPlayerSkin(raw) == false)
        playerSkinFile = "Steve";
}

bool TextureHelper::SetPlayerSkin(const char* name)
{
    if (name == NULL)
        name = "Steve";
    if (InstallPlayerSkin(name) == false)
        return false;

    FILE* f = fopen("Config/skin.txt", "wb");
    if (f != NULL)
    {
        fputs(playerSkinFile.c_str(), f);
        fclose(f);
    }
    return true;
}

const char* TextureHelper::PlayerSkinName() const
{
    if (playerSkinFile.size() == 0)
        return "Steve";
    return playerSkinFile.c_str();
}

inline bool TextureHelper::fileExists (const std::string& name) {
    if (FILE *file = fopen(name.c_str(), "r")) {
        fclose(file);
        return true;
    } else {
        return false;
    }
}


TextureHelper TextureHelper::m_TextureHelper;

TextureHelper* TextureHelper::Instance()
{
	return &m_TextureHelper;
}
