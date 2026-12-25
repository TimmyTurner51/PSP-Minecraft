#ifndef TEXTUREHELPER_H_
#define TEXTUREHELPER_H_

#include <string>
#include <Aurora/Graphics/TextureManager.h>
#include <pspiofilemgr.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>

class TextureHelper
{
private:

	std::string defaulPatch;
	std::string fileName;

public:

	enum Textures
	{
		 ESRB,
         Genesis,
		 YJ,
		 Logo,
		 Utils,
		 Xpbar,
		 Dirt,
		 Terrain1,
		 Terrain2,
		 WaterAnimation,
		 LavaAnimation,
		 FireAnimation,
		 FireAnimation2,
		 // The nether portal's 32-frame swirl. Animated the same way water and lava are: a separate
		 // strip whose current frame is copied into its terrain-atlas tile each animation tick.
		 PortalAnimation,
		 // A single purple square, stretched over the screen while the player is being pulled through a
		 // portal. Its own file rather than a tint on Black because Sprite has no working colour tint
		 // (Sprite::RGB is still an empty stub) and a black texture modulated by anything stays black.
		 PortalFade,
         Items1,
		 Blue,
		 Sun,
         Moon,
         Stars,
         SnowBall3,
         zombieTexture,
         Steve,
		 lameCraft,
		 Buttons,
		 Rectangles,
		 Load,
		 Red,
		 Black,
		 PumpkinMask,
         clouds1,
         inv,
         invCreative,
         crt,
         cht,
         fur,
         cursor,
         invSlider,
         furFire,
         furArrow,
         invCell,
         leatherArmor1,
         leatherArmor2,
         chainmailArmor1,
         chainmailArmor2,
         ironArmor1,
         ironArmor2,
         diamondArmor1,
         diamondArmor2,
         goldenArmor1,
         goldenArmor2,
         cowTexture,
         smokeTexture,
         flameTexture,
         noteTexture,
         bubbleTexture,
         explosionTexture,
         vegetationColorMap,
         clockTexture,
         compassTexture,
         skyColorTexture,
         rainTexture,
         snowTexture,
         creeperTexture,
		 pigTexture,
         sheepTexture,
         sheepFurTexture,
         chickenTexture,
         spiderTexture,
         spiderEyesTexture,
         // The skeleton's own skin. 64x32 like the zombie's, because ModelSkeleton inherits the biped
         // head and body from ModelBiped and only overrides the four thin limb boxes.
         skeletonTexture,
         background,
         // Classic Java/LCE title cubemap: title/background/panorama_0.png .. panorama_5.png
         // (0 front, 1 right, 2 back, 3 left, 4 up, 5 down).
         panorama0,
         panorama1,
         panorama2,
         panorama3,
         panorama4,
         panorama5,
         villagerFarmerTexture,
         villagerLibrarianTexture,
         villagerPriestTexture,
         villagerSmithTexture,
         villagerButcherTexture,
         // Current Java baby (villager_baby.png + the plains overlay), not a scaled profession skin.
         villagerBabyTexture,
         heartTexture,
         // The arrow projectile. Vanilla's own entity/arrow.png (32x32), the same art the mob
         // importer stages for the other entities, so the shot in flight matches the item icon's art.
         arrowProjectileTexture,
         // The d-pad hint drawn in the News & Converter changelog box: one atlas, two 16x16 cells,
         // up then down. Its own file rather than a cell in menu_elements.png because that atlas is
         // full and packed by hand, and a new cell there would have to be carved out of the button
         // art in every texture pack.
         dpadTexture,
         // The button prompt sheet, 256x32, variant B with the pale halo: row 0 is 16x16 cells
         // (triangle, circle, cross, square, L, R, d-pad, four d-pad directions, analog, two
         // blanks, plus); row 1 holds the Start/Select pills with the word inside, sized to
         // hug it (START 32 wide at u=0, SELECT 36 wide at u=48). Written into every pack by
         // tools/make-psp-button-preview.py --write-sheet.
         buttonIconsTexture,
         // Top half of the 1.7.3 villager GUI plus its arrow buttons and sold-out X; the inventory
         // half is chest.png's. Built by _ref_java_gui/export_villager_trade.py.
         villagerTradeTexture,
         // The iron golem's 128x128 sheet, copied from the 1.7.3 jar by tools/make-golem-texture.py.
         ironGolemTexture,
         // LCE achievement window + 26x26 icon atlas (title/achievement_*.png from PS3 Common/res).
         AchievementBg,
         AchievementIcons,
         // LCE gui panel strips (dark / mid / selected) — title/menu_panels.png.
         MenuPanels,
         // PSP-native LCE widgets (9-patch buttons, plates, window, slider, scrollbar).
         // Built by tools/make-lce-widgets.py at exactly the size they are drawn, so the
         // menu never rescales chrome and every bevel stays one pixel.
         LceWidgets,
         // Pixel-art hardware for the two annotated screens: the PSP front the Controls page
         // draws callout lines from, and the stick well + cap the Calibrate screen animates.
         // Built by tools/make-psp-controls-art.py at 1:1.
         ControlsPsp,
         AnalogWell,
         AnalogNub,
         // Not a texture: the number of entries above, used to size the resolve cache.
         TextureCount
	};
    std::string texturePatch;
    std::string defaultFolder;

	static TextureHelper m_TextureHelper;
	static TextureHelper* Instance();


	TextureHelper();
	~TextureHelper();

	int GetTexture(Textures texture);
    void Init();
    void FastRemoveTexture(std::string name);
    // minW/minH travel with the name so a load and the matching lookup agree on which file the
    // number belongs to: skip them on one side and the loader reads the pack's copy while the
    // lookup asks for the base pack's, which reports -1 for a texture that is right there.
    int NetherTexture(const char* file);
    void FastLoadTexture(std::string name, int minW = 0, int minH = 0);

    // Logo, selection rectangles, and the boot splash are freed while a world runs.
    // Panorama faces and the container GUI sheets are freed too, and brought back when the
    // screen that draws them is actually open.
    void ReleaseMenuTextures();
    void EnsureMenuTextures();
    // Container GUI sheets (inventory, crafting, chest, furnace, villager). Pass true while one
    // of those screens is open, false the rest of the time.
    void SyncGameplaySheets(bool open);
    // The pumpkin blur is a full-screen sheet. It is resident only while that helmet is worn.
    void SyncPumpkinMask(bool on);
	void SetTextureFolderName(std::string name);
	void SetTexturePack(std::string name);

	// The texture list, loaded identically by Init and SetTexturePack. One definition, because a
	// texture number is an index into this order and the menu's sprites keep their numbers across a
	// pack switch; two copies of the list drift, and drift shows up as wrong art rather than an error.
	void LoadTextureSet();

    // Cubemap face 0..5, or -1 if that face is missing / not loaded.
    int GetPanoramaFace(int face);
    // True when all six faces have pixel data (menu can draw the rotating cube).
    bool PanoramaCubeReady();

    void RemoveConstTextures();

    void LoadTexturePackPath();
    void SaveTexturePackPath();
    inline bool fileExists(const std::string& name);

    // The title menu's Skins list writes Config/skin.txt. "Steve" is the built-in sheet.
    // Anything else is a file name inside Skins/, loaded into the same slot the player model
    // already samples, so the hand, the inventory and third person all follow it.
    void ApplySavedSkin();
    bool SetPlayerSkin(const char* name);
    const char* PlayerSkinName() const;
    // A skin sheet the caller owns. Swizzle 1 is for the GE; 0 leaves the pixels in rows so a
    // preview can read the face. NULL if the file is missing or not a 64x32 / 64x64 skin.
    Aurora::Graphics::Image* LoadPlayerSkinImage(const char* name, int swizzle);

private:
    // The switch itself. GetTexture wraps it so a miss can be reported (see the .cpp).
    int GetTextureRaw(Textures texture);
    int ResolveTextureRaw(Textures texture);

    // Path for a pack-relative asset, with the base pack standing in for anything the selected
    // pack does not repaint. A pack is an override set, not a full copy: it ships the files it
    // changes and leaves the rest to the base game. Reading every name straight out of
    // texturePatch therefore produced -1 for each file the pack never shipped, which is why
    // title/lce_widgets.png (the whole menu chrome), the panorama faces and a dozen other pieces
    // were missing the moment any pack other than Minecraft was selected.
    //
    // minW/minH reject a pack file that exists but is the wrong shape. gui/inventory_creative.png
    // is the case that matters: the creative menu draws on fixed slot coordinates and reads its
    // tab strip from y=136, so a sheet laid out the old way puts its grid somewhere else and its
    // tabs past the bottom edge. Asking for the size is how that file is skipped instead of used.
    std::string PackArtPath(const std::string& name, int minW = 0, int minH = 0);
    void ReleaseArtList(const char* const* names, int count);
    void ReloadArtList(const char* const* names, int count);

    // Console chrome that belongs to the console, not to a texture pack: the PSP diagram, the
    // analog well and the analog nub. Only the base pack ships these, so a pack chosen for its
    // terrain must not take the Controls and Calibrate pages' hardware art away with it.
    std::string ConsoleArtPath(const std::string& name);
    void FastLoadConsoleArt(const std::string& name);

    // GetTextureRaw builds a path, checks it against the pack and scans TextureManager's name
    // list. None of that can change while a pack is loaded, so the answer is remembered instead
    // of being recomputed for every sprite drawn every frame.
    //
    // A number is only valid for as long as the name list it indexes is untouched, and that list
    // is NOT append-only: TextureManager::RemoveTexture erases one entry, which slides every
    // later entry down by one. Releasing the splash screen that way is what used to leave the
    // cached logo number pointing at environment/moon.png's slot -- the menu then built its logo
    // sprite out of an index that no longer held the logo, and Sprite's Images[number] read
    // garbage. So each cached number is stamped with TextureManager's name-list version and is
    // only trusted while that version still matches.
    int resolvedVersion[TextureCount];
    int resolvedNumber[TextureCount];

    bool InstallPlayerSkin(const char* name);
    std::string playerSkinFile;
};

#endif
