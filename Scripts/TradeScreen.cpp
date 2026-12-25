#include "TradeScreen.h"

#include <Aurora/Graphics/RenderManager.h>
#include <Aurora/Graphics/Sprite.h>
#include <Aurora/Graphics/TextureManager.h>
#include <Aurora/System/SystemManager.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <math.h>
#include <stdio.h>

#include "ButtonHints.h"
#include "CraftWorld2.h"
#include "InputHelper.h"
#include "InventoryGui.h"
#include "LameFunctions.h"
#include "SoundManager.h"
#include "TextureHelper.h"
#include "Villager2.h"

using namespace Aurora::Graphics;

// Same scale and centre as every other container panel: 176 texture px across 350 screen px. The
// panel is laid out as one 176x136 sheet -- villager_trade.png's 58 rows on top of chest.png's
// inventory rows from y 58 -- so the inventory slots land exactly where the chest puts them.
static const float kScale = 350.0f / 176.0f;
static const float kPanelW = 176.0f;
static const float kPanelH = 136.0f;
static const float kTopH = 58.0f;

// Slot outlines in villager_trade.png (Java's, moved up 29 px).
static const float kBuy1X = 35.0f;
static const float kBuy2X = 61.0f;
static const float kBuyY = 23.0f;
// The result outline is 26x26 at (115,20); an 18 px slot centred in it starts at (119,24).
static const float kSellX = 119.0f;
static const float kSellY = 24.0f;
// Java puts the arrows at the panel's top; here they flank the slot row instead, which is the only
// place the shortened panel has room for them.
static const float kPrevX = 17.0f;
static const float kNextX = 147.0f;
static const float kButtonY = 23.0f;
static const float kButtonW = 12.0f;
static const float kButtonH = 19.0f;
// GuiMerchant draws the X at (83, 51) over the lower arrow; 51 - 29.
static const float kCrossX = 83.0f;
static const float kCrossY = 22.0f;

// EntityAITradePlayer gives up when getDistanceSqToEntity > 16, i.e. past 4 blocks.
static const float kLeaveDistance = 4.0f;

#define TRADE_TEXT_CENTRE 0x00000200

TradeScreen::TradeScreen()
{
	open = false;
	swallowFirstFrame = false;
	index = 0;
	buttonFlash = 0.0f;
	flashDir = 0;
	cursorKind = 2;
	cursorIndex = 0;
	cursorPulse = 0.0f;
	cursorFree = false;
	cursorFreeX = 240.0f;
	cursorFreeY = 136.0f;
	world = NULL;
	villager = NULL;
	dimSprite = NULL;
	topSprite = NULL;
	bottomSprite = NULL;
	crossSprite = NULL;
	for(int d = 0; d < 2; d++)
		for(int s = 0; s < 3; s++)
			buttonSprites[d][s] = NULL;
}

TradeScreen::~TradeScreen()
{
	delete dimSprite;
	delete topSprite;
	delete bottomSprite;
	delete crossSprite;
	for(int d = 0; d < 2; d++)
		for(int s = 0; s < 3; s++)
			delete buttonSprites[d][s];
}

// Built on first open: the screen is a member of the play states, which exist before the texture
// pack is loaded.
void TradeScreen::EnsureSprites()
{
	if(dimSprite != NULL)
		return;

	dimSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Black));
	dimSprite->Scale(30.0f, 17.0f);
	dimSprite->SetPosition(240.0f, 136.0f);
	dimSprite->Alpha(0.7f);

	const int tradeTex = TextureHelper::Instance()->GetTexture(TextureHelper::villagerTradeTexture);
	const int chestTex = TextureHelper::Instance()->GetTexture(TextureHelper::cht);

	topSprite = new Sprite(tradeTex, 0, 0, (int)kPanelW, (int)kTopH);
	topSprite->Scale(kScale, kScale);
	topSprite->SetPosition(GuiSpriteX(kPanelW, kScale, 0.0f, kPanelW), GuiSpriteY(kPanelH, kScale, 0.0f, kTopH));

	bottomSprite = new Sprite(chestTex, 0, (int)kTopH, (int)kPanelW, (int)(kPanelH - kTopH));
	bottomSprite->Scale(kScale, kScale);
	bottomSprite->SetPosition(GuiSpriteX(kPanelW, kScale, 0.0f, kPanelW), GuiSpriteY(kPanelH, kScale, kTopH, kPanelH - kTopH));

	// Row 0 is "next", row 1 "previous"; columns are normal, highlighted, disabled.
	for(int d = 0; d < 2; d++)
	{
		for(int s = 0; s < 3; s++)
		{
			buttonSprites[d][s] = new Sprite(tradeTex, 176 + s * 12, d * 19, (int)kButtonW, (int)kButtonH);
			buttonSprites[d][s]->Scale(kScale, kScale);
			const float left = (d == 0) ? kNextX : kPrevX;
			buttonSprites[d][s]->SetPosition(GuiSpriteX(kPanelW, kScale, left, kButtonW), GuiSpriteY(kPanelH, kScale, kButtonY, kButtonH));
		}
	}

	crossSprite = new Sprite(tradeTex, 212, 0, 28, 21);
	crossSprite->Scale(kScale, kScale);
	crossSprite->SetPosition(GuiSpriteX(kPanelW, kScale, kCrossX, 28.0f), GuiSpriteY(kPanelH, kScale, kCrossY, 21.0f));
}

void TradeScreen::Open(CraftWorld* newWorld, Villager* newVillager)
{
	if(newWorld == NULL || newVillager == NULL || newVillager->CanTrade() == false)
		return;
	EnsureSprites();
	world = newWorld;
	villager = newVillager;
	villager->EnsureOffers();
	villager->SetTrading(true);
	index = 0;
	buttonFlash = 0.0f;
	flashDir = 0;
	// The cursor opens on the result slot, where Cross trades.
	cursorKind = 2;
	cursorIndex = 0;
	cursorFree = false;
	open = true;
	// The press that opened the screen must not also trade.
	swallowFirstFrame = true;
}

void TradeScreen::Close()
{
	if(open && villager != NULL && world != NULL && world->AsVillager(villager) != NULL)
		villager->SetTrading(false);
	// A stack picked up from the inventory goes back into it rather than
	// vanishing with the screen (creative's 999 stacks are copies and just go).
	if(world != NULL && world->mId != -1)
	{
		if(world->mAm != 999)
		{
			const int left = world->mAm - world->GiveAnyToPlayer(world->mId, world->mAm);
			if(left > 0)
				world->DropThis(world->mId, left, world->playerPos);
		}
		world->mId = -1;
		world->mAm = -1;
		world->mSt = 0;
	}
	open = false;
	villager = NULL;
}

bool TradeScreen::VillagerGone() const
{
	if(world == NULL || villager == NULL)
		return true;
	// The pointer is only trusted once the world confirms it is still one of its villagers.
	if(world->AsVillager(villager) == NULL)
		return true;
	if(villager->killed || villager->toDestroy || villager->kicked)
		return true;
	if(world->HP <= 0)
		return true;
	return villager->DistanceToPlayer() > kLeaveDistance;
}

int TradeScreen::TradeOnce(SoundManager* sound, bool quiet)
{
	const int r = villager->TryTrade(world, index);
	if(sound != NULL && quiet == false)
	{
		if(r == Villager::TradeDone)
			sound->PlayVillagerYesSound();
		else
			sound->PlayVillagerNoSound();
	}
	return r;
}

int TradeScreen::BuildSlotPositions(SlotPos* out, int maxOut) const
{
	if(world == NULL || villager == NULL)
		return 0;
	int n = 0;
	const VillageOffer* offer = villager->GetOffer(index);
	if(offer != NULL)
	{
		if(n < maxOut)
		{
			out[n].x = GuiSlotX(kPanelW, kScale, kBuy1X);
			out[n].y = GuiSlotY(kPanelH, kScale, kBuyY);
			out[n].kind = 0;
			out[n].index = 0;
			out[n].row = 0;
			n++;
		}
		if(offer->buy2Id >= 0 && n < maxOut)
		{
			out[n].x = GuiSlotX(kPanelW, kScale, kBuy2X);
			out[n].y = GuiSlotY(kPanelH, kScale, kBuyY);
			out[n].kind = 1;
			out[n].index = 0;
			out[n].row = 0;
			n++;
		}
		if(n < maxOut)
		{
			out[n].x = GuiSlotX(kPanelW, kScale, kSellX);
			out[n].y = GuiSlotY(kPanelH, kScale, kSellY);
			out[n].kind = 2;
			out[n].index = 0;
			out[n].row = 0;
			n++;
		}
	}
	for(int i = 0; i <= 3; i++)
	{
		for(int j = 0; j <= 8; j++)
		{
			if(n >= maxOut)
				return n;
			out[n].x = GuiSlotX(kPanelW, kScale, 7.0f + j * 18.0f);
			out[n].y = GuiPlayerInvSlotY(kPanelH, kScale, i);
			out[n].kind = 3;
			out[n].index = i * 9 + j;
			out[n].row = i + 1;
			n++;
		}
	}
	return n;
}

bool TradeScreen::FindCursor(SlotPos& out) const
{
	SlotPos slots[40];
	const int n = BuildSlotPositions(slots, 40);
	for(int i = 0; i < n; i++)
	{
		if(slots[i].kind == cursorKind && slots[i].index == cursorIndex)
		{
			out = slots[i];
			return true;
		}
	}
	return false;
}

void TradeScreen::MoveCursor(int dx, int dy)
{
	// A grid step hands control back from the free analog cursor.
	cursorFree = false;
	SlotPos slots[40];
	const int n = BuildSlotPositions(slots, 40);
	if(n <= 0)
		return;
	int cur = -1;
	for(int i = 0; i < n; i++)
	{
		if(slots[i].kind == cursorKind && slots[i].index == cursorIndex)
		{
			cur = i;
			break;
		}
	}
	if(cur == -1)
	{
		cursorKind = slots[0].kind;
		cursorIndex = slots[0].index;
		return;
	}
	const SlotPos from = slots[cur];
	int best = -1;
	float bestScore = 0.0f;
	for(int i = 0; i < n; i++)
	{
		if(i == cur)
			continue;
		const SlotPos& s = slots[i];
		if(dx != 0)
		{
			if(s.row != from.row)
				continue;
			const float d = (s.x - from.x) * (float)dx;
			if(d <= 0.5f)
				continue;
			if(best == -1 || d < bestScore)
			{
				best = i;
				bestScore = d;
			}
		}
		else
		{
			const int rd = s.row - from.row;
			if(rd * dy <= 0)
				continue;
			// Nearest row first, then the slot closest in x within it.
			const float score = (float)(rd * dy) * 1000.0f + fabsf(s.x - from.x);
			if(best == -1 || score < bestScore)
			{
				best = i;
				bestScore = score;
			}
		}
	}
	if(best != -1)
	{
		cursorKind = slots[best].kind;
		cursorIndex = slots[best].index;
	}
}

// The inventory screen's Cross handling (StatePlay's upEn == 0 branch), pointed at one slot:
// pick the stack up, put it down, merge into a like stack, or swap. Creative's 999 stacks copy
// instead of moving, the way the creative inventory treats them.
void TradeScreen::PickPlace(int slot)
{
	if(world == NULL || slot < 0 || slot >= 36)
		return;
	if(world->mId == -1)
	{
		if(world->invId[slot] != -1)
		{
			world->mId = world->invId[slot];
			world->mAm = world->invAm[slot];
			world->mSt = world->invSt[slot];
			if(world->invAm[slot] != 999)
			{
				world->invId[slot] = -1;
				world->invAm[slot] = -1;
				world->invSt[slot] = 0;
			}
		}
		return;
	}
	if(world->invId[slot] == -1)
	{
		world->invId[slot] = world->mId;
		world->invAm[slot] = world->mAm;
		world->invSt[slot] = world->mSt;
		if(world->mAm != 999)
		{
			world->mId = -1;
			world->mAm = -1;
			world->mSt = 0;
		}
	}
	else if(world->invId[slot] == world->mId && world->invSt[slot] == 1)
	{
		if(world->mAm == 999 || world->invAm[slot] == 999)
		{
			world->invAm[slot] = 999;
			if(world->mAm != 999)
			{
				world->mId = -1;
				world->mAm = -1;
				world->mSt = 0;
			}
		}
		else if(world->invAm[slot] + world->mAm < 64)
		{
			world->invAm[slot] += world->mAm;
			world->mId = -1;
			world->mAm = -1;
			world->mSt = 0;
		}
		else
		{
			world->mAm = (world->invAm[slot] + world->mAm) - 64;
			world->invAm[slot] = 64;
			if(world->mAm == 0)
			{
				world->mAm = -1;
				world->mId = -1;
				world->mSt = 0;
			}
		}
	}
	else
	{
		const short tId = world->invId[slot];
		const short tAm = world->invAm[slot];
		const bool tSt = world->invSt[slot];
		world->invId[slot] = world->mId;
		world->invAm[slot] = world->mAm;
		world->invSt[slot] = world->mSt;
		world->mId = tId;
		world->mAm = tAm;
		world->mSt = tSt;
	}
}

// The cursor: a soft highlight over the slot and a double frame -- dark outside,
// bright inside -- so it reads on the panel's pale slots and on dark items alike.
// A lone 2 px white frame (the first attempt) vanished into the panel. `pulse`
// (0..1) breathes the bright frame's alpha.
static void DrawCursorOutline(float cx, float cy, float pulse)
{
	struct ColVert
	{
		unsigned int color;
		float x, y, z;
	};
	ColVert* v = (ColVert*)sceGuGetMemory(18 * sizeof(ColVert));
	if(v == NULL)
		return;
	int n = 0;
	// Soft fill.
	v[n].color = GU_RGBA(255, 255, 255, 56); v[n].x = cx - 17.0f; v[n].y = cy - 17.0f; v[n].z = 0; n++;
	v[n].color = GU_RGBA(255, 255, 255, 56); v[n].x = cx + 17.0f; v[n].y = cy + 17.0f; v[n].z = 0; n++;
	const unsigned int dark = GU_RGBA(24, 24, 24, 230);
	const unsigned int lite = GU_RGBA(255, 255, 255, (unsigned char)(170.0f + 85.0f * pulse));
	const float frames[2][3] = {
		{19.0f, 2.0f, 0.0f},   // half-size, thickness, unused
		{16.0f, 2.0f, 0.0f},
	};
	for(int f = 0; f < 2; f++)
	{
		const float h = frames[f][0];
		const float t = frames[f][1];
		const unsigned int c = (f == 0) ? dark : lite;
		const float bars[4][4] = {
			{cx - h, cy - h, cx + h, cy - h + t},
			{cx - h, cy + h - t, cx + h, cy + h},
			{cx - h, cy - h, cx - h + t, cy + h},
			{cx + h - t, cy - h, cx + h, cy + h},
		};
		for(int i = 0; i < 4; i++)
		{
			v[n].color = c; v[n].x = bars[i][0]; v[n].y = bars[i][1]; v[n].z = 0; n++;
			v[n].color = c; v[n].x = bars[i][2]; v[n].y = bars[i][3]; v[n].z = 0; n++;
		}
	}
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, v);
	sceGuEnable(GU_TEXTURE_2D);
}

// Edge press of whatever physical button an InputHelper action is bound to.
static bool ActionPressed(Aurora::System::SystemManager* sys, int action)
{
	if(sys == NULL)
		return false;
	switch(InputHelper::Instance()->getButtonToAction(action))
	{
		case 0: return sys->KeyPressed(PSP_CTRL_UP);
		case 1: return sys->KeyPressed(PSP_CTRL_DOWN);
		case 2: return sys->KeyPressed(PSP_CTRL_LEFT);
		case 3: return sys->KeyPressed(PSP_CTRL_RIGHT);
		case 4: return sys->KeyPressed(PSP_CTRL_TRIANGLE);
		case 5: return sys->KeyPressed(PSP_CTRL_CROSS);
		case 6: return sys->KeyPressed(PSP_CTRL_SQUARE);
		case 7: return sys->KeyPressed(PSP_CTRL_CIRCLE);
		case 8: return sys->KeyPressed(PSP_CTRL_LTRIGGER);
		case 9: return sys->KeyPressed(PSP_CTRL_RTRIGGER);
		case 10: return sys->KeyPressed(PSP_CTRL_SELECT);
		case 15: return sys->KeyPressed(PSP_CTRL_START);
		default: return false;
	}
}

void TradeScreen::Update(float dt, Aurora::System::SystemManager* sys, SoundManager* sound)
{
	if(open == false || sys == NULL)
		return;

	if(VillagerGone())
	{
		Close();
		return;
	}

	if(buttonFlash > 0.0f)
		buttonFlash -= dt;

	if(swallowFirstFrame)
	{
		swallowFirstFrame = false;
		return;
	}

	const int count = villager->OfferCount();
	if(index >= count)
		index = count - 1;
	if(index < 0)
		index = 0;

	// The cursor keeps the inventory screens' switch bindings (actions 8-11), which by
	// default are the D-pad -- the same keys that used to step offers here. Offer
	// switching therefore lives on the L/R triggers alone now.
	if(ActionPressed(sys, 8))
		MoveCursor(-1, 0);
	else if(ActionPressed(sys, 9))
		MoveCursor(1, 0);
	if(ActionPressed(sys, 10))
		MoveCursor(0, -1);
	else if(ActionPressed(sys, 11))
		MoveCursor(0, 1);

	// The cursor frame breathes (DrawCursorOutline takes the 0..1 phase).
	cursorPulse += dt * 3.0f;
	if(cursorPulse > 6.28318f)
		cursorPulse -= 6.28318f;

	// Analog stick: a free cursor, on the container panels' model. While the
	// stick is deflected the frame floats with it and the grid selection
	// follows the nearest slot; on release the frame settles onto that slot.
	{
		float ax = 0.0f, ay = 0.0f;
		sys->GetAnalogDeadzone(0.28f, ax, ay);
		if(ax == 0.0f && ay == 0.0f)
		{
			cursorFree = false;
		}
		else
		{
			if(cursorFree == false)
			{
				SlotPos cur;
				if(FindCursor(cur))
				{
					cursorFreeX = cur.x;
					cursorFreeY = cur.y;
				}
				cursorFree = true;
			}
			cursorFreeX += ax * 360.0f * dt;
			cursorFreeY += ay * 360.0f * dt;
			if(cursorFreeX < 55.0f) cursorFreeX = 55.0f;
			if(cursorFreeX > 425.0f) cursorFreeX = 425.0f;
			if(cursorFreeY < 25.0f) cursorFreeY = 25.0f;
			if(cursorFreeY > 255.0f) cursorFreeY = 255.0f;

			SlotPos slots[40];
			const int n = BuildSlotPositions(slots, 40);
			float best = 1.0e9f;
			for(int i = 0; i < n; i++)
			{
				const float dx = cursorFreeX - slots[i].x;
				const float dy = cursorFreeY - slots[i].y;
				const float d = dx * dx + dy * dy;
				if(d < best)
				{
					best = d;
					cursorKind = slots[i].kind;
					cursorIndex = slots[i].index;
				}
			}
		}
	}

	// An offer without a second input has no buy2 slot to sit on.
	const VillageOffer* current = villager->GetOffer(index);
	if(cursorKind == 1 && (current == NULL || current->buy2Id < 0))
		cursorKind = 0;

	int step = 0;
	if(sys->KeyPressed(PSP_CTRL_LTRIGGER))
		step = -1;
	else if(sys->KeyPressed(PSP_CTRL_RTRIGGER))
		step = 1;
	if(step != 0)
	{
		const int next = index + step;
		if(next >= 0 && next < count)
		{
			index = next;
			buttonFlash = 0.15f;
			flashDir = step;
			if(sound != NULL)
				sound->PlayMenuSound();
		}
	}

	if(sys->KeyPressed(PSP_CTRL_CIRCLE) || sys->KeyPressed(PSP_CTRL_TRIANGLE))
	{
		if(sound != NULL)
			sound->PlayMenuSound();
		Close();
		return;
	}

	if(sys->KeyPressed(PSP_CTRL_CROSS))
	{
		if(cursorKind == 3)
			PickPlace(cursorIndex);
		else
			TradeOnce(sound, false);
	}
	else if(sys->KeyPressed(PSP_CTRL_SQUARE))
	{
		int done = 0;
		while(TradeOnce(sound, true) == Villager::TradeDone)
			done++;
		if(sound != NULL)
		{
			if(done > 0)
				sound->PlayVillagerYesSound();
			else
				sound->PlayVillagerNoSound();
		}
	}
}

void TradeScreen::DrawSlotItem(float x, float y, int id, int terrainTex, int itemsTex)
{
	if(id < 0)
		return;
	MatrixPush();
	MatrixTranslation(Vector3(x, y, 0.0f));
	if(IsBlockId(id))
	{
		TextureManager::Instance()->SetTextureModeulate(terrainTex);
		world->drawHudCubes(id);
	}
	else if(IsItemId(id))
	{
		TextureManager::Instance()->SetTextureModeulate(world->ItemHaveTerrainTexture(id) ? terrainTex : itemsTex);
		world->drawHudItems(id);
	}
	MatrixPop();
}

// A stack number, drawn by the shared inventory module so it sits exactly where it does on the other
// panels: right-aligned to the icon's top-right corner. (x, y) is the slot centre.
void TradeScreen::DrawAmount(RenderManager* render, float x, float y, int id, int amount)
{
	(void)render;
	// Creative's infinite stacks are stored as 999 and read as one full stack.
	if(amount > 64)
		amount = 64;
	if(InvGuiShowCount(world, id, amount))
		InvGuiDrawCount(x, y, amount);
}

void TradeScreen::Render(RenderManager* render, int terrainTex, int itemsTex)
{
	if(open == false || render == NULL || world == NULL || villager == NULL)
		return;

	EnsureSprites();

	const int count = villager->OfferCount();
	const VillageOffer* offer = villager->GetOffer(index);

	DrawSetDepthTest(false);
	DrawSetDepthMask(true);
	DrawSetBlend(true);
	sceGuColor(GU_COLOR(1, 1, 1, 1));

	dimSprite->Draw();
	topSprite->Draw();
	bottomSprite->Draw();

	// GuiMerchant.updateScreen: a button is disabled at its end of the list.
	const int nextState = (index >= count - 1) ? 2 : ((buttonFlash > 0.0f && flashDir > 0) ? 1 : 0);
	const int prevState = (index <= 0) ? 2 : ((buttonFlash > 0.0f && flashDir < 0) ? 1 : 0);
	buttonSprites[0][nextState]->Draw();
	buttonSprites[1][prevState]->Draw();

	const bool soldOut = offer != NULL && offer->uses >= offer->maxUses;
	if(soldOut)
		crossSprite->Draw();

	DrawSetBlend(false);

	const float buy1X = GuiSlotX(kPanelW, kScale, kBuy1X);
	const float buy2X = GuiSlotX(kPanelW, kScale, kBuy2X);
	const float buyY = GuiSlotY(kPanelH, kScale, kBuyY);
	const float sellX = GuiSlotX(kPanelW, kScale, kSellX);
	const float sellY = GuiSlotY(kPanelH, kScale, kSellY);

	if(offer != NULL)
	{
		DrawSlotItem(buy1X, buyY, offer->buyId, terrainTex, itemsTex);
		if(offer->buy2Id >= 0)
			DrawSlotItem(buy2X, buyY, offer->buy2Id, terrainTex, itemsTex);
		DrawSlotItem(sellX, sellY, offer->sellId, terrainTex, itemsTex);
	}

	for(int i = 0; i <= 3; i++)
	{
		for(int j = 0; j <= 8; j++)
		{
			const int slot = i * 9 + j;
			if(world->invId[slot] != -1)
				DrawSlotItem(GuiSlotX(kPanelW, kScale, 7.0f + j * 18.0f), GuiPlayerInvItemY(kPanelH, kScale, i), world->invId[slot], terrainTex, itemsTex);
		}
	}

	sceGuDisable(GU_DEPTH_TEST);
	sceGuEnable(GU_BLEND);
	sceGuColor(GU_COLOR(1, 1, 1, 1));

	if(offer != NULL)
	{
		DrawAmount(render, buy1X, buyY, offer->buyId, offer->buyCount);
		if(offer->buy2Id >= 0)
			DrawAmount(render, buy2X, buyY, offer->buy2Id, offer->buy2Count);
		DrawAmount(render, sellX, sellY, offer->sellId, offer->sellCount);
	}

	for(int i = 0; i <= 3; i++)
	{
		for(int j = 0; j <= 8; j++)
		{
			const int slot = i * 9 + j;
			if(world->invId[slot] != -1)
				DrawAmount(render, GuiSlotX(kPanelW, kScale, 7.0f + j * 18.0f), GuiPlayerInvSlotY(kPanelH, kScale, i), world->invId[slot], world->invAm[slot]);
		}
	}


	// GuiMerchant title: the villager's name, dark grey on the panel, no shadow.
	char title[48];
	if(count > 1)
		snprintf(title, sizeof(title), "Villager  %d/%d", index + 1, count);
	else
		snprintf(title, sizeof(title), "Villager");
	render->SetFontStyle(0.5f, GU_COLOR(0.25f, 0.25f, 0.25f, 1.0f), 0, TRADE_TEXT_CENTRE);
	render->DebugPrint(240, (int)GuiTexY(kPanelH, kScale, 13.0f), "%s", title);

	// What the offer is, spelled out: the slots show the items, this names them.
	if(offer != NULL)
	{
		char line[128];
		if(soldOut)
			snprintf(line, sizeof(line), "Out of stock - trade other items first");
		else if(offer->buy2Id >= 0)
			snprintf(line, sizeof(line), "%d %s + %d %s for %d %s",
			         offer->buyCount, world->NameBlock(offer->buyId).c_str(),
			         offer->buy2Count, world->NameBlock(offer->buy2Id).c_str(),
			         offer->sellCount, world->NameBlock(offer->sellId).c_str());
		else
			snprintf(line, sizeof(line), "%d %s for %d %s",
			         offer->buyCount, world->NameBlock(offer->buyId).c_str(),
			         offer->sellCount, world->NameBlock(offer->sellId).c_str());

		float size = 0.42f;
		render->SetFontStyle(size, GU_COLOR(0.25f, 0.25f, 0.25f, 1.0f), 0, TRADE_TEXT_CENTRE);
		const int width = render->GetTextWidth(line);
		if(width > 330)
		{
			size = size * 330.0f / (float)width;
			render->SetFontStyle(size, GU_COLOR(0.25f, 0.25f, 0.25f, 1.0f), 0, TRADE_TEXT_CENTRE);
		}
		const unsigned int color = soldOut ? GU_COLOR(0.6f, 0.1f, 0.1f, 1.0f) : GU_COLOR(0.25f, 0.25f, 0.25f, 1.0f);
		render->SetFontStyle(size, color, 0, TRADE_TEXT_CENTRE);
		render->DebugPrint(240, (int)GuiTexY(kPanelH, kScale, 54.5f), "%s", line);
	}

	render->SetDefaultFont();

	// Controls as button icons + micro text on the right rail (the panel fills the
	// screen height, so there is no room for a footer bar). Cross reads BUY/USE
	// because it trades on the trade row and picks/places in the inventory.
	{
		const ButtonHints::Item hints[] = {
			{ButtonHints::Dpad, -1, "MOVE"},
			{ButtonHints::Cross, -1, "BUY/USE"},
			{ButtonHints::Square, -1, "BUY+"},
			{ButtonHints::L, ButtonHints::R, "OFFER"},
			{ButtonHints::Circle, -1, "CLOSE"},
		};
		ButtonHints::DrawHintColumn(408.0f, 78.0f, hints, 5);
	}

	// The cursor and the stack it is carrying, drawn last of all: the panel's
	// slots and counts are pale, and a cursor under them (or one thin white
	// frame) is effectively invisible. The held stack sits on the slot and
	// the frame over both.
	sceGuEnable(GU_BLEND);
	{
		SlotPos cursor;
		if(FindCursor(cursor))
		{
			// While the stick floats the cursor, the frame (and any stack it
			// carries) rides at the stick's position; the selection it acts
			// on is still the nearest slot.
			const float drawX = cursorFree ? cursorFreeX : cursor.x;
			const float drawY = cursorFree ? cursorFreeY : cursor.y;
			if(world->mId != -1)
			{
				DrawSlotItem(drawX, drawY, world->mId, terrainTex, itemsTex);
				DrawAmount(render, drawX, drawY, world->mId, world->mAm);
			}
			DrawCursorOutline(drawX, drawY, 0.5f + 0.5f * sinf(cursorPulse));
		}
	}

	sceGuDisable(GU_BLEND);
	DrawSetDepthMask(false);
	sceGuEnable(GU_DEPTH_TEST);
}
