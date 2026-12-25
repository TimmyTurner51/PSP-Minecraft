#ifndef TRADESCREEN_H_
#define TRADESCREEN_H_

namespace Aurora
{
	namespace Graphics { class RenderManager; class Sprite; }
	namespace System { class SystemManager; }
}

class CraftWorld;
class SoundManager;
class Villager;

// The 1.7.3 GuiMerchant, one offer at a time: two input slots, the arrow and the result, with the
// player's inventory under it. Shared by both play states, which only open it, update it and draw it.
//
// Java fills the input slots by hand and the result appears when they match. Here the input slots
// are shown from the offer itself and Cross on the trade row pays them straight out of the
// inventory, which is what a shift-click on the Java result slot does too. A movable cursor (the
// inventory screens' switch bindings) runs over the trade row and the inventory below it; Cross on
// an inventory slot picks its stack up and puts one down, exactly as the inventory screen does.
class TradeScreen
{
public:
	TradeScreen();
	~TradeScreen();

	void Open(CraftWorld* world, Villager* villager);
	void Close();
	bool IsOpen() const { return open; }

	// L/R step through the offers, the switch bindings move the cursor, Cross trades (trade row) or
	// picks/places (inventory), Square trades until the offer or the inventory runs out, Circle
	// closes. Closes by itself when the villager is hurt, dies or is left behind
	// (EntityAITradePlayer's stop conditions).
	void Update(float dt, Aurora::System::SystemManager* sys, SoundManager* sound);

	// Call in ortho mode. terrainTex/itemsTex are the textures the states draw slot contents with.
	void Render(Aurora::Graphics::RenderManager* render, int terrainTex, int itemsTex);

private:
	// One cursor target: a trade-row slot (kind 0 buy1, 1 buy2, 2 sell) or an
	// inventory slot (kind 3, index = inv slot 0..35). Row 0 is the trade row,
	// rows 1..4 the inventory's, for up/down navigation.
	struct SlotPos
	{
		float x;
		float y;
		int kind;
		int index;
		int row;
	};

	bool open;
	bool swallowFirstFrame;
	int index;
	float buttonFlash;
	int flashDir;
	int cursorKind;
	int cursorIndex;
	float cursorPulse;
	// Free analog cursor: while the stick is deflected the frame floats with
	// it (cursorFreeX/Y) and the grid selection follows the nearest slot.
	bool cursorFree;
	float cursorFreeX;
	float cursorFreeY;
	CraftWorld* world;
	Villager* villager;

	Aurora::Graphics::Sprite* dimSprite;
	Aurora::Graphics::Sprite* topSprite;
	Aurora::Graphics::Sprite* bottomSprite;
	Aurora::Graphics::Sprite* buttonSprites[2][3];
	Aurora::Graphics::Sprite* crossSprite;

	void EnsureSprites();
	bool VillagerGone() const;
	int BuildSlotPositions(SlotPos* out, int maxOut) const;
	bool FindCursor(SlotPos& out) const;
	void MoveCursor(int dx, int dy);
	void PickPlace(int slot);
	int TradeOnce(SoundManager* sound, bool quiet);
	void DrawSlotItem(float x, float y, int id, int terrainTex, int itemsTex);
	void DrawAmount(Aurora::Graphics::RenderManager* render, float x, float y, int id, int amount);
};

#endif
