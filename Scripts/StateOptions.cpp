#include "StateOptions.h"
#include "StateMenu.h"
#include "InputHelper.h"
#include "TextureHelper.h"
#include "ButtonHints.h"
#include "MenuChrome.h"
#include "TextScroll.h"
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

// font vars
#define default_size 0.5
#define default_big_size 0.687
// Row label/value size. The options pages need two text columns inside a 360px row, so they
// use a size below default rather than shrinking the type by scaling a sprite.
#define default_small_size 0.42

#define ENGLISH 1
#define RUSSIAN 2

// Analog stick calibration, in the order the screen walks through them. Two measurement phases and not
// one, because the two readings contradict each other: the resting offset has to be taken while the
// stick is untouched, and the travel has to be taken while it is being pushed as far as it will go.
static const int kCalRestIdle   = 0;   // waiting for the stick to be released
static const int kCalRestSample = 1;   // averaging the resting reading
static const int kCalRoll       = 2;   // tracking the sweep to the rim
static const int kCalDone       = 3;   // calibrated, waiting to save

// Frames the resting reading is averaged over: a third of a second, because the pad's low byte jitters
// and a single sample would make the baseline depend on which frame it happened to land on.
static const int   kCalSettleFrames = 20;
// The furthest from centre a *resting* stick may read before the reading is refused. A stick held while
// it is measured produces a baseline wrong by however far it was held, and nothing in the numbers says
// so, which is why this is checked rather than assumed: the player gets told to let go.
static const float kCalRestLimit    = 0.6f;
// The least travel an axis may show and still count as a sweep, so a calibration cannot be "completed"
// by pressing X twice without touching the stick. The same floor SetAnalogCalibration enforces; it is
// repeated here only so the screen can say why it refused instead of silently doing nothing.
static const float kCalMinRange     = 0.25f;

// The sweep ends itself: revolutions are counted as the stick is rolled, and at three of them the
// reading is applied without another press. Three is what the prompt asks for; the target is signed so
// rolling one way and then the other cancels instead of adding up, and steps are only counted while the
// stick is off centre because near the middle the angle swings on almost no movement at all.
static const float kCalTurnTarget   = 3.0f;
static const float kCalTurnRadius   = 0.25f;
static const float kCalPi           = 3.14159265f;
static const float kCalTwoPi        = 6.28318531f;

// The settable analog sensitivity range. Shared by the Adjust screen's sliders and the input
// code that clamps them (0.1f..0.9f there); a slider that maps a different range than the one
// the keys write is how it ended up unable to reach its own right-hand edge.
static const float kAnalogMin = 0.1f;
static const float kAnalogMax = 0.9f;

// TextScroll call-site ids for the Controls list and the Calibrate dialog (see TextScroll.h). The
// binding and the action name were separate scrollers when the page listed them side by side; the
// diagram only labels the action, so one id per row is enough.
enum
{
    kScrollCtlAction = 800, // + row, <100 rows
    kScrollCalHead    = 950,
    kScrollCalLine1   = 951,
    kScrollCalLine2   = 952,
    kScrollCalReadout = 953
};

// ---------------------------------------------------------------------------
// Help & Options > Controls: the annotated PSP
//
// The anchors below mirror tools/make-psp-controls-art.py, in InputHelper's button order. The
// game draws the callouts, not the picture, so if the art is regenerated at a different size or
// with the buttons moved, both this table and the script have to move together -- otherwise the
// lines stop short of the buttons they point at.
// ---------------------------------------------------------------------------
namespace
{
// controls_psp.png is 232x101, drawn 1:1: tools/make-psp-controls-art.py reduces the reference
// render to exactly this size and prints the anchors below.
const float kPspSheetW = 232.0f;
const float kPspSheetH = 101.0f;
const float kPspX = 124.0f;   // 232 wide, centred on 480
const float kPspY = 70.0f;

// Anchor per button index, in the sprite's own pixels -- printed by the generator. Same order as
// InputHelper's button list. The four analog directions share the nub's position, because they
// all come from the same physical part.
//
// These are the numbers to edit if a callout lands off its button. x is measured from the left of
// controls_psp.png and y from its top, so the on-screen position of a callout is (kPspX + x,
// kPspY + y). Re-running `python tools/make-psp-controls-art.py` re-measures the whole table from
// the reference and prints it, which is the faster route than nudging values by hand.
const float kAnchorX[InputHelper::BUTTON_COUNT] = {
	26.0f, 25.9f, 14.3f, 36.8f,          // D-pad up, down, left, right
	205.9f, 205.9f, 192.9f, 218.9f,      // triangle, cross, square, circle
	23.8f, 207.7f,                       // L, R
	164.3f,                              // Select (bottom centre, left of Start)
	26.8f, 26.8f, 26.8f, 26.8f,          // analog directions (one nub)
	178.9f                               // Start
};
const float kAnchorY[InputHelper::BUTTON_COUNT] = {
	33.8f, 56.5f, 45.1f, 45.1f,
	30.8f, 57.6f, 44.1f, 44.1f,
	3.5f, 3.6f,
	92.1f,
	75.4f, 75.4f, 75.4f, 75.4f,
	92.0f
};

// Where each label sits, and where its callout leaves from.
//
// One row per PHYSICAL BUTTON, not per action. The actions are not one per button -- "Forward"
// is on the analog nub while "Switch block left" is on the d-pad, and one button can carry
// several actions -- so an action-per-row annotation puts many lines on the same few pixels.
// Grouping by button gives exactly as many callouts as the device has used parts, each to its
// own place, and the label lists everything that part does.
//
// Rows around the perimeter mirror the hardware: the left column runs beside the d-pad's arms,
// the right column beside the face buttons, and Select/Start sit under the device's right edge
// where those two buttons are on the shell. `button == -1` is the analog group (the four
// directions collapsed, since they come from one nub).
//
// Both columns share one pitch, and rows that carry two lines keep a gap to the row below, so the
// callouts leave at an even rhythm instead of at the ragged spacing a tight fit produced.
//
// A part with several actions ("Switch set up, Chat") gets two lines rather than a scrolling
// one. A row that scrolls is a row you cannot read until you have stared at it; two short lines
// fit inside the spacing the column already has, so every binding is legible at once.
struct ControlSlot
{
	int button;
	float top;       // row top. The first line's glyphs sit at top-2..top+5, so the callout
	                 // leaves at top+2 -- the middle of the line it belongs to.
	float fromX;     // where the line starts, a few pixels clear of the label's edge
	float boxX;      // label box left
	float boxW;      // label box width
	int align;       // TextScroll align
	int lines;       // how many lines this row may use (second line sits 11px lower)
};

const float kRowPitch = 26.0f;
const float kLeftFrom = 121.0f;  // 3px right of the left column's text
const float kRightFrom = 359.0f; // 3px left of the right column's text

const ControlSlot kSlots[] = {
	{  8,  58.0f, kLeftFrom,   14.0f, 104.0f, TextScroll::kRight,  1 }, // L
	{  0,  84.0f, kLeftFrom,   14.0f, 104.0f, TextScroll::kRight,  2 }, // D-pad up
	// The two "Switch block" rows carry the longest names on this page -- around 124px at the
	// label size, against a 104px column -- so they wrap onto two lines like the others. At one
	// line they were aligned at boxRight - width, i.e. left of the box, and clipped to their own
	// width, which put them out through the window edge.
	{  2, 110.0f, kLeftFrom,   14.0f, 104.0f, TextScroll::kRight,  2 }, // D-pad left
	{  3, 136.0f, kLeftFrom,   14.0f, 104.0f, TextScroll::kRight,  2 }, // D-pad right
	{  1, 162.0f, kLeftFrom,   14.0f, 104.0f, TextScroll::kRight,  2 }, // D-pad down
	{ -1, 188.0f, kLeftFrom,   14.0f, 104.0f, TextScroll::kRight,  2 }, // Analog nub
	{  9,  62.0f, kRightFrom, 362.0f, 104.0f, TextScroll::kLeft,   1 }, // R
	{  4,  88.0f, kRightFrom, 362.0f, 104.0f, TextScroll::kLeft,   1 }, // Triangle
	{  6, 114.0f, kRightFrom, 362.0f, 104.0f, TextScroll::kLeft,   1 }, // Square
	{  7, 140.0f, kRightFrom, 362.0f, 104.0f, TextScroll::kLeft,   1 }, // Circle
	{  5, 166.0f, kRightFrom, 362.0f, 104.0f, TextScroll::kLeft,   1 }, // Cross
	// Select and Start, stacked in the bottom-right corner. Those two pills sit either side of
	// the shell's bottom centre (Select at x=105, Start at x=125), so their labels go to the
	// right of the device where the callouts are short runs under the shell instead of lines
	// across the screen. Start is the upper row and Select the lower one: the upper callout then
	// ends further right and the lower one further left, so the pair fans out instead of crossing.
	{ 15, 172.0f, 328.0f, 330.0f, 92.0f, TextScroll::kLeft, 1 }, // Start (Menu)
	{ 10, 186.0f, 328.0f, 330.0f, 92.0f, TextScroll::kLeft, 1 }, // Select (Jump)
};
const int kSlotCount = (int)(sizeof(kSlots) / sizeof(kSlots[0]));

// Every one of PSP's 16 bindable buttons is on the sprite, including the four analog directions
// (drawn as the single nub they come from), so a callout always has somewhere real to land.
// Anything outside the range is not drawn at all rather than aimed at 0,0.
bool ButtonHasArt(int button)
{
	return button >= 0 && button < InputHelper::BUTTON_COUNT;
}

// The sprite pixel a slot's callout aims at (the nub for the analog group).
int SlotAnchorButton(int slot)
{
	return (kSlots[slot].button < 0) ? 11 : kSlots[slot].button;
}
float SlotAnchorX(int slot) { return kPspX + kAnchorX[SlotAnchorButton(slot)]; }
float SlotAnchorY(int slot) { return kPspY + kAnchorY[SlotAnchorButton(slot)]; }

// The slot a button is drawn on, or -1 when the device has no art for it. The four analog
// directions all resolve to the one nub slot.
int SlotOfButton(int button)
{
	if(!ButtonHasArt(button))
		return -1;
	const bool analog = (button >= 11 && button <= 14);
	for(int s = 0; s < kSlotCount; s++)
	{
		if(analog ? (kSlots[s].button < 0) : (kSlots[s].button == button))
			return s;
	}
	return -1;
}

// The actions bound to a slot's part, in InputHelper order.
int ActionsOnSlot(int slot, int* out, int maxOut)
{
	InputHelper* input = InputHelper::Instance();
	int count = 0;
	for(int i = 0; i < InputHelper::ACTION_COUNT && count < maxOut; i++)
	{
		if(SlotOfButton(input->getConnection(i).button) == slot)
			out[count++] = i;
	}
	return count;
}

const int kMaxLabelLines = 2;
const unsigned int kShadowCol = 0xFF1A1A1A;

// One word of a label, with the separator that is drawn before it and the action it came from.
//
// Labels are laid out as WORDS rather than as whole action names. A part can carry two actions
// ("Switch set down" and "Sneak" on the d-pad's down arm) and, once the separator and both names
// are on one line, the pair is wider than the 104px column -- so the line has to break somewhere,
// and the only places it can break are spaces. Breaking between actions put the first name on
// line one and the second on line two, which is fine; breaking only there left a name that is
// itself wider than the column ("Switch block left") with nowhere to go at all.
//
// Keeping the action index per word is what preserves the highlight: every word of the action
// under the cursor stays bright while the others on the same line stay dim, even though the
// break may now fall inside a name.
struct LabelWord
{
	std::string word;
	std::string sep;   // drawn before this word: "" first on a line, " " mid-name, ", " between
	int action;
};

struct LabelLine
{
	LabelWord tok[8];
	int count;
	int width;
};

// Appends `name` to the word list for `action`, splitting it at spaces.
int SplitWords(const std::string& name, int action, LabelWord* out, int at)
{
	size_t i = 0;
	bool firstOfName = true;
	while(i < name.size())
	{
		size_t j = name.find(' ', i);
		if(j == std::string::npos)
			j = name.size();
		if(j > i && at < 8)
		{
			out[at].word = name.substr(i, j - i);
			out[at].sep = firstOfName ? std::string() : std::string(" ");
			out[at].action = action;
			firstOfName = false;
			at++;
		}
		i = (j < name.size()) ? j + 1 : j;
	}
	return at;
}

// Word-wraps a slot's actions into at most `maxLines` lines no wider than `boxW`.
//
// A line's width is the measured width of its words plus the separators between them, so the
// answer is exact rather than an estimate. When even a single word is wider than the box the
// line keeps it (there is nothing to break at) and the caller either clips it or, if it is the
// part under the cursor, scrolls it -- a name nobody can read at a glance is still better than a
// name silently cut in half.
int ComposeLabel(Aurora::Graphics::RenderManager* render, float size, int boxW, int maxLines,
	const int* actions, int count, LabelLine* out)
{
	if(maxLines < 1)
		maxLines = 1;
	if(maxLines > kMaxLabelLines)
		maxLines = kMaxLabelLines;
	render->SetFontStyle(size, 0xFFFFFFFF, kShadowCol, 0x00000200);

	LabelWord words[16];
	int n = 0;
	for(int i = 0; i < count && n < 16; i++)
	{
		n = SplitWords(InputHelper::Instance()->getActionName(actions[i]), actions[i], words, n);
		// A word that ends a name is followed by a comma when another action continues the line;
		// the comma rides on the word so it moves with it when the line breaks.
		if(i + 1 < count)
			words[n - 1].word += ",";
	}

	int line = 0;
	out[0].count = 0;
	out[0].width = 0;

	for(int i = 0; i < n; i++)
	{
		LabelWord& w = words[i];
		std::string candidate = w.sep + w.word;
		if(out[line].count == 0)
		{
			// First word on the line: no separator, whatever the word carried.
			w.sep.clear();
			candidate = w.word;
		}

		const int add = render->GetTextWidth(candidate.c_str());
		if(out[line].count == 0 || out[line].width + add <= boxW)
		{
			out[line].tok[out[line].count] = w;
			out[line].count++;
			out[line].width += add;
		}
		else if(line + 1 < maxLines)
		{
			line++;
			out[line].count = 0;
			out[line].width = 0;
			w.sep.clear();
			out[line].tok[0] = w;
			out[line].count = 1;
			out[line].width = render->GetTextWidth(w.word.c_str());
		}
		else
		{
			// No line left: the rest of the text stays on this line and is clipped there, which
			// reads as "wider than the column" instead of as missing words.
			out[line].tok[out[line].count] = w;
			out[line].count++;
			out[line].width += add;
		}
	}

	return (n > 0) ? (line + 1) : 0;
}

// The whole line as one string, separators included, for the scroll/clip path.
std::string LineText(const LabelLine& line)
{
	std::string s;
	for(int i = 0; i < line.count; i++)
		s += line.tok[i].sep + line.tok[i].word;
	return s;
}

// Nearest slot in a screen direction, measured from the buttons themselves rather than from the
// labels: the cursor is meant to walk the device, and the buttons are where the device is.//
// Alignment with the pressed direction is weighted over distance, so "down" from the d-pad's up
// arm picks the arm below rather than the further-but-lower Select. When nothing lies that way
// the search wraps to the part furthest the other way, which is what makes the ring close
// instead of the cursor sticking at an edge.
int NearestSlot(int from, float dx, float dy)
{
	const float fx = SlotAnchorX(from);
	const float fy = SlotAnchorY(from);

	int best = -1;
	float bestScore = 0.0f;

	// Parts that are actually that way.
	float minProj = 0.0f;
	for(int s = 0; s < kSlotCount; s++)
	{
		if(s == from)
			continue;
		const float vx = SlotAnchorX(s) - fx;
		const float vy = SlotAnchorY(s) - fy;
		const float proj = vx * dx + vy * dy;
		if(proj < minProj)
			minProj = proj;
		if(proj <= 4.0f)
			continue;
		const float perp = fabs(vx * dy - vy * dx);
		const float score = perp * 1.6f + proj * 0.20f;
		if(best < 0 || score < bestScore)
		{
			best = s;
			bestScore = score;
		}
	}
	if(best >= 0)
		return best;

	// Nothing that way: wrap to the part furthest the other way, so the ring closes. Same
	// scoring, with "furthest behind" counted as closest to the front.
	for(int s = 0; s < kSlotCount; s++)
	{
		if(s == from)
			continue;
		const float vx = SlotAnchorX(s) - fx;
		const float vy = SlotAnchorY(s) - fy;
		const float proj = vx * dx + vy * dy;
		const float perp = fabs(vx * dy - vy * dx);
		const float score = perp * 1.6f + (proj - minProj) * 0.20f;
		if(best < 0 || score < bestScore)
		{
			best = s;
			bestScore = score;
		}
	}
	return best;
}

// ---------------------------------------------------------------------------
// The Bind dialog
//
// X on the diagram opens this. It exists because the old X did not: it armed a capture on the
// spot, so the next thing pressed became the binding, the previous binding was gone, and there
// was no prompt, no unbind and no way back. That is how a d-pad ends up with nothing on it.
//
// Two states, one window:
//   kBindList     -- every action in the game, each showing the button it is on or "free"
//   kBindRestore  -- "Restore default bindings?" confirm, the way back from a wiped mapping
//
// The list replaced a Rebind/Unbind/Cancel menu, and the reason is the reported bug: unbind
// Start, and the Pause action is free but no longer ON Start, so the part had no actions at all
// and the window could only offer "restore defaults". A list of mappings can always be read and
// always give one back, which is what makes an unbind reversible on the spot.
// ---------------------------------------------------------------------------
enum
{
	kBindClosed  = 0,
	kBindList    = 1,
	kBindRestore = 2
};

// Rows the list shows at once. Six is what fits under the header band with a readable pitch, and
// it is a scrolling window rather than a shorter list because every action has to be reachable --
// a list that hides the one mapping you want is the same bug in a different shape.
const int kBindVisible = 6;

// How far below a row's top the text sits. intraFont places the glyph body a few pixels above the
// y it is handed, so a row's text needs to be pushed down from its top edge to look centred in
// the plate rather than pinned to the top of it.
const int kRowTextDrop = 5;

// The confirm window's rows.
enum
{
	kBindRowRestore = 0,
	kBindRowCancel  = 1
};

// bindAction value meaning "reset every binding", as opposed to -1 "this part has none".
const int kBindAllActions = -2;

// The button a mapping picked in the window is written to.
//
// For every part except the nub that is simply the part's button. The nub is four bindable
// directions on one physical part, so the direction is the one the highlighted action is
// currently on -- with none of them bound, up. That keeps the window's promise literal: what
// you pick lands on the part you opened the window from, in the direction you were already on.
int TargetButton(int slot, int action)
{
	if(slot < 0 || slot >= kSlotCount)
		return -1;
	const int partButton = kSlots[slot].button;
	if(partButton >= 0)
		return partButton;

	if(action >= 0 && action < InputHelper::ACTION_COUNT)
	{
		const int b = InputHelper::Instance()->getButtonToAction(action);
		if(b >= 11 && b <= 14)
			return b;
	}
	return 11;
}

// The part as the player knows it: a button name, or "Analog nub" for the four stick directions.
// Returns the string by value: getButtonName hands back a temporary, and taking its c_str() here
// would leave the dialog drawing from freed memory.
std::string BindPartName(int slot)
{
	if(slot < 0 || slot >= kSlotCount)
		return std::string();
	if(kSlots[slot].button < 0)
		return std::string("Analog nub");
	return InputHelper::Instance()->getButtonName(kSlots[slot].button);
}
}

StateOptions::StateOptions()
{

}

StateOptions::~StateOptions()
{

}

void StateOptions::Init()
{
	//set render manager instance
	mRender = RenderManager::InstancePtr();
	mSystemMgr = SystemManager::Instance();
	mSoundMgr = SoundManager::Instance();

	buttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,0,95,12);
    buttonSprite->SetPosition(240,150);
    buttonSprite->Scale(2,2);

    nbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,24,95,12);
    nbuttonSprite->SetPosition(240,150);
    nbuttonSprite->Scale(2,2);

	sbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,12,95,12);
    sbuttonSprite->SetPosition(240,150);
    sbuttonSprite->Scale(2,2);

	halfbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,0,95,12);
	halfbuttonSprite->Scale(1.5,2);
	halfbuttonSprite->SetPosition(240,150);

	halfsbuttonSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,12,95,12);
	halfsbuttonSprite->Scale(1.5,2);
	halfsbuttonSprite->SetPosition(240,150);

	backSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Dirt),0,0,32,32);
	backSprite->Scale(2,2);

	blackBackground = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),87,60,8,8);
	blackBackground->SetPosition(240,116);
	blackBackground->Scale(60,22);

	moverSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,60,6,12);
	moverSprite->Scale(2,2);
	smoverSprite = new Sprite(TextureHelper::Instance()->GetTexture(TextureHelper::Buttons),0,60,6,12);
	smoverSprite->Scale(2,2);

	selectPos = 0;
	menuState = 0;
	panoramaYaw = MenuChrome::PanoramaYaw();

	//controls
	controlPos = 0;
	controlStart = 0;
	controlEnd = 0;
	controlSlot = 0;
	analogNavDir = -1;

	//key states
	chooseKeyState = false;
	configChanged = false;
	currentKey = -1;
	newKey = -1;

	bindMenuState = 0;
	bindOption = 0;
	bindAction = -1;
	bindSlot = 0;
	bindScroll = 0;

	currentAnalogPos = 0;

	//analog stick calibration
	calState = kCalRestIdle;
	calSamples = 0;
	calFailed = false;
	calSumX = 0.0f;
	calSumY = 0.0f;
	calMinX = 0.0f;
	calMinY = 0.0f;
	calMaxX = 0.0f;
	calMaxY = 0.0f;
	calBaseX = 0.0f;
	calBaseY = 0.0f;
}

void StateOptions::Enter()
{
	mRender->SetOrtho(0,0,0,0,0,0);
	selectPos = 0;
	TextureHelper::Instance()->EnsureMenuTextures();
}

void StateOptions::CleanUp()
{
	delete buttonSprite;
    delete nbuttonSprite;
	delete sbuttonSprite;
	delete halfbuttonSprite;
	delete halfsbuttonSprite;
	delete backSprite;
	delete blackBackground;
	delete moverSprite;
	delete smoverSprite;
}

void StateOptions::Pause()
{

}

void StateOptions::Resume()
{

	menuState = 0;
	mRender->SetOrtho(0,0,0,0,0,0);
}

void StateOptions::HandleEvents(StateManager* sManager)
{
	//update input
	mSystemMgr->InputUpdate();

	switch(menuState)
	{
		case 0:
		{
			// Controls, Analog stick, News, Converter, Done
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

			if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
			{
				InputHelper::Instance()->Save();
				sManager->PopState();
			}

			if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
			{
				if(selectPos == 0)
				{
					menuState = 1;

					controlPos = 0;
					controlStart = 0;
					controlEnd = 6;

					// Land on the first part the diagram draws, not on action 0 by assumption:
					// with the defaults that is the analog nub, and if a player has moved things
					// around the cursor still starts somewhere real.
					controlSlot = SlotOfButton(InputHelper::Instance()->getConnection(controlPos).button);
					if(controlSlot < 0)
						controlSlot = 0;

					//reset key state settings
					chooseKeyState = false;
					configChanged = false;
					currentKey = -1;
					newKey = -1;
					bindMenuState = 0;
					bindOption = 0;
					bindAction = -1;
					bindScroll = 0;

				}
				if(selectPos == 1)
				{
					menuState = 2;
					currentAnalogPos = 0;
				}
				if(selectPos == 2)
				{
					// News (StateMenu case 3) via Resume handoff
					InputHelper::Instance()->Save();
					StateMenu::SetPendingMenuState(3);
					sManager->PopState();
				}
				if(selectPos == 3)
				{
					// Converter (StateMenu case 6)
					InputHelper::Instance()->Save();
					StateMenu::SetPendingMenuState(6);
					sManager->PopState();
				}
				if(selectPos == 4)
				{
					InputHelper::Instance()->Save();
					sManager->PopState();
				}
			}
		}
		break;
		case 1:
		{
			// The bind dialog owns the pad while it is up. A modal that let the page behind it
			// keep moving on the same presses would walk the cursor the player is not looking at.
			if(bindMenuState != kBindClosed)
			{
				HandleBindDialog();
				break;
			}

			if(controlSlot < 0 || controlSlot >= kSlotCount)
				controlSlot = 0;

			// Keep the action in step with the part. A rebind can move an action off the part it
			// was on (and restore defaults moves all of them), so an action remembered from the
			// previous frame may no longer belong to this part -- and the ring and the bright
			// label would then point at two different things. A part with nothing on it keeps
			// -1, which is what makes it still open the window that can put something back.
			{
				int actions[InputHelper::ACTION_COUNT];
				const int n = ActionsOnSlot(controlSlot, actions, InputHelper::ACTION_COUNT);
				bool stillHere = false;
				for(int i = 0; i < n; i++)
					if(actions[i] == controlPos)
						stillHere = true;
				if(!stillHere)
					controlPos = (n > 0) ? actions[0] : -1;
			}

			// The diagram is navigated the way it is drawn: each direction walks to the
			// nearest labelled part that way, and the ring closes when nothing lies that way,
			// so no press ever does nothing and the cursor never sticks at an edge. The old
			// model was two columns of nine actions, which meant Up and Down often landed on
			// a second action of the part the cursor was already on -- the highlight appeared
			// not to move at all.
			//
			// It walks PARTS, not actions, so a part whose actions are all unbound is still
			// reachable: that is the part you have to reach to give a mapping back.
			{
				// Direction, 0 up 1 down 2 left 3 right. The d-pad is edge-triggered by the
				// system; the stick has to be edge-detected here, or holding it would walk the
				// cursor clear across the diagram in a few frames. The thresholds are fixed
				// rather than the player's own sensitivity, which can be set as low as 0.1.
				int dir = -1;
				if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
					dir = 0;
				else if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
					dir = 1;
				else if(mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
					dir = 2;
				else if(mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
					dir = 3;
				else
				{
					const float ax = mSystemMgr->GetAnalogRawX();
					const float ay = mSystemMgr->GetAnalogRawY();
					int adir = -1;
					// Raw Y is positive DOWNWARD (see GetAnalogRawY), so up is the negative side.
					// This had it the other way round, which made the stick walk the diagram
					// against the direction it was pushed.
					if(ay < -0.55f)
						adir = 0;
					else if(ay > 0.55f)
						adir = 1;
					else if(ax < -0.55f)
						adir = 2;
					else if(ax > 0.55f)
						adir = 3;

					if(adir < 0)
					{
						if(fabs(ax) < 0.30f && fabs(ay) < 0.30f)
							analogNavDir = -1; // back to neutral: the next push counts
					}
					else if(analogNavDir != 4)
					{
						// 4 means "wait for neutral": the stick was still deflected when the
						// binding it was used for finished, and reading that frame as a nav press
						// would walk the cursor away from the part just rebound.
						if(adir != analogNavDir)
							dir = adir;
						analogNavDir = adir;
					}
				}

				if(dir >= 0)
				{
					const float dx = (dir == 2) ? -1.0f : ((dir == 3) ? 1.0f : 0.0f);
					const float dy = (dir == 0) ? -1.0f : ((dir == 1) ? 1.0f : 0.0f);
					const int target = NearestSlot(controlSlot, dx, dy);
					if(target >= 0 && target != controlSlot)
					{
						controlSlot = target;
						int actions[InputHelper::ACTION_COUNT];
						const int n = ActionsOnSlot(target, actions, InputHelper::ACTION_COUNT);
						controlPos = (n > 0) ? actions[0] : -1;
					}
					mSoundMgr->PlayMenuSound();
				}
			}

			// Square steps through the actions of the part the cursor is on, so a part that
			// carries several (the nub carries four, up and down carry two) can still have
			// each of them rebound. Cross edits the one shown bright.
			if(mSystemMgr->KeyPressed(PSP_CTRL_SQUARE))
			{
				int actions[InputHelper::ACTION_COUNT];
				const int n = ActionsOnSlot(controlSlot, actions, InputHelper::ACTION_COUNT);
				if(n > 1)
				{
					int at = 0;
					for(int i = 0; i < n; i++)
					{
						if(actions[i] == controlPos)
							at = i;
					}
					controlPos = actions[(at + 1) % n];
					mSoundMgr->PlayMenuSound();
				}
				}

				if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
				{
					menuState = 0;
				}

			// Cross opens the Bind window: the list of every mapping, with the one this part
			// writes to named in the window's title. Opening it changes nothing, and it opens
			// the same way whether or not this part has anything on it -- a part with nothing
			// bound is exactly the one that needs the window, so it must not fall through to a
			// different dialog.
				if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
				{
				bindSlot = controlSlot;
				bindAction = controlPos;
				// Cursor starts on the mapping this part already has, so the window opens
				// somewhere meaningful and an existing binding is one press from being freed.
				bindOption = (controlPos >= 0) ? controlPos : 0;
				bindScroll = 0;
				if(bindOption >= kBindVisible)
					bindScroll = bindOption - kBindVisible + 1;
				bindMenuState = kBindList;
				mSoundMgr->PlayMenuSound();
			}

			// Triangle restores every binding to the shipped mapping, behind a confirm. It is
			// the way back from a mapping that has been wiped outright, and it is reachable from
			// the page itself rather than from the window of the part that may be the broken one.
			if(mSystemMgr->KeyPressed(PSP_CTRL_TRIANGLE))
			{
				bindSlot = controlSlot;
				bindAction = kBindAllActions;
				bindOption = kBindRowRestore;
				bindMenuState = kBindRestore;
				mSoundMgr->PlayMenuSound();
			}
		}
		break;
		case 2:
		{
			if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
			{
				currentAnalogPos--;

				if(currentAnalogPos < 0)
					currentAnalogPos = 5;

				mSoundMgr->PlayMenuSound();
			}

			if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
			{
				currentAnalogPos++;
				if(currentAnalogPos > 5)
					currentAnalogPos = 0;

				mSoundMgr->PlayMenuSound();
			}

			if(mSystemMgr->KeyPressed(PSP_CTRL_LEFT))
			{
				//dodatnie
				if(currentAnalogPos == 0 || currentAnalogPos == 3)
				{
					if(currentAnalogPos == 0)
					{
						InputHelper::Instance()->analogYup -= 0.1f;
						if(InputHelper::Instance()->analogYup < 0.1f)
							InputHelper::Instance()->analogYup = 0.1f;
					}else
					{
						InputHelper::Instance()->analogXright -= 0.1f;
						if(InputHelper::Instance()->analogXright < 0.1f)
							InputHelper::Instance()->analogXright = 0.1f;
					}
				}
				//ujemne
				if(currentAnalogPos == 1 || currentAnalogPos == 2)
				{
					if(currentAnalogPos == 1)
					{
						InputHelper::Instance()->analogYdown += 0.1f;
						if(InputHelper::Instance()->analogYdown > -0.1f)
							InputHelper::Instance()->analogYdown = -0.1f;
					}else
					{
						InputHelper::Instance()->analogXleft += 0.1f;
						if(InputHelper::Instance()->analogXleft > -0.1f)
							InputHelper::Instance()->analogXleft = -0.1f;
					}
				}

				mSoundMgr->PlayMenuSound();
			}

			if(mSystemMgr->KeyPressed(PSP_CTRL_RIGHT))
			{
				//dodatnie
				if(currentAnalogPos == 0 || currentAnalogPos == 3)
				{
					if(currentAnalogPos == 0)
					{
						InputHelper::Instance()->analogYup += 0.1f;
						if(InputHelper::Instance()->analogYup > 0.9f)
							InputHelper::Instance()->analogYup = 0.9f;
					}else
					{
						InputHelper::Instance()->analogXright += 0.1f;
						if(InputHelper::Instance()->analogXright > 0.9f)
							InputHelper::Instance()->analogXright = 0.9f;
					}
				}
				//ujemne
				if(currentAnalogPos == 1 || currentAnalogPos == 2)
				{
					if(currentAnalogPos == 1)
					{
						InputHelper::Instance()->analogYdown -= 0.1f;
						if(InputHelper::Instance()->analogYdown < -0.9f)
							InputHelper::Instance()->analogYdown = -0.9f;
					}else
					{
						InputHelper::Instance()->analogXleft -= 0.1f;
						if(InputHelper::Instance()->analogXleft < -0.9f)
							InputHelper::Instance()->analogXleft = -0.9f;
					}
				}

				mSoundMgr->PlayMenuSound();
			}

			if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
			{
				menuState = 0;
			}

			if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
			{
				if(currentAnalogPos == 4)
				{
					// Enter calibration. Reset here rather than in Init so re-entering the screen always
					// starts from "waiting for the stick", never from a half-finished sweep.
					calState = kCalRestIdle;
					calSamples = 0;
					calFailed = false;
					calSumX = 0.0f;
					calSumY = 0.0f;
					menuState = 3;
				}
				if(currentAnalogPos == 5)
					menuState = 0;
			}
		}
		break;
		case 3://analog stick calibration
		{
			switch(calState)
			{
				case kCalRestIdle:
				{
					if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
					{
						calSamples = 0;
						calSumX = 0.0f;
						calSumY = 0.0f;
						calFailed = false;
						calState = kCalRestSample;
						mSoundMgr->PlayMenuSound();
					}
					break;
				}
				case kCalRestSample:
				{
					// Averaged rather than sampled once: the pad's low byte jitters frame to frame, so a
					// single reading would make the baseline depend on which frame the button landed on.
					calSumX += mSystemMgr->GetAnalogRawX();
					calSumY += mSystemMgr->GetAnalogRawY();
					calSamples++;

					if(calSamples >= kCalSettleFrames)
					{
						float baseX = calSumX / (float)calSamples;
						float baseY = calSumY / (float)calSamples;

						// A stick that is still being held cannot be measured, and nothing in the numbers
						// says so -- it just produces a baseline wrong by however far it was held. So the
						// reading is checked against the nominal centre and refused by name instead.
						if(baseX > kCalRestLimit || baseX < -kCalRestLimit ||
						   baseY > kCalRestLimit || baseY < -kCalRestLimit)
						{
							calFailed = true;
							calState = kCalRestIdle;
							mSoundMgr->PlayMenuSound();
							break;
						}

						calBaseX = baseX;
						calBaseY = baseY;
						calMinX = baseX;
						calMaxX = baseX;
						calMinY = baseY;
						calMaxY = baseY;
						// The sweep starts counting from here, and it has no predecessor angle yet.
						calTurns = 0.0f;
						calPrevAngle = 0.0f;
						calPrevValid = false;
						calState = kCalRoll;
					}
					break;
				}
				case kCalRoll:
				{
					float rawX = mSystemMgr->GetAnalogRawX();
					float rawY = mSystemMgr->GetAnalogRawY();
					if(rawX < calMinX) calMinX = rawX;
					if(rawX > calMaxX) calMaxX = rawX;
					if(rawY < calMinY) calMinY = rawY;
					if(rawY > calMaxY) calMaxY = rawY;

					// Revolutions are counted as they happen, so the sweep ends itself at three turns
					// instead of waiting for a press. This is what the screen asks for and what it
					// should be able to see: a player who has rolled the stick three times is done,
					// and asking them to also press X is a step the measurement already made.
					//
					// The step is unwound into (-pi, pi] before it is added. Without that, the jump
					// from +pi to -pi at the back of the circle arrives as -2pi in a single frame and
					// one crossing of the seam would count as a whole revolution backwards. The total
					// is signed, so rolling one way and then the other cancels rather than adding up,
					// and steps are only taken while the stick is off centre: near the middle the
					// angle swings wildly on almost no movement, and an idle stick would spin the
					// counter by itself.
					const float ddx = rawX - calBaseX;
					const float ddy = rawY - calBaseY;
					const float radius = sqrtf(ddx * ddx + ddy * ddy);
					if(radius > kCalTurnRadius)
					{
						const float angle = atan2f(ddy, ddx);
						if(calPrevValid)
						{
							float step = angle - calPrevAngle;
							while(step > kCalPi)  step -= kCalTwoPi;
							while(step < -kCalPi) step += kCalTwoPi;
							calTurns += step / kCalTwoPi;
						}
						calPrevAngle = angle;
						calPrevValid = true;
					}
					else
					{
						// Back over the middle, so the next angle has no continuous predecessor.
						calPrevValid = false;
					}

					const bool spun = (fabsf(calTurns) >= kCalTurnTarget);
					// X still finishes the sweep early, for a stick whose travel does not reach three
					// clean turns. It cannot shortcut the measurement: the range floor below still
					// refuses a sweep that never went anywhere.
					const bool accepted = mSystemMgr->KeyPressed(PSP_CTRL_CROSS);

					if(spun || accepted)
					{
						// Per axis, the larger of the two excursions from the base. The correction has to
						// be one number per axis, and a player who has rolled the stick properly went
						// about as far each way, so taking the larger side leaves the smaller one
						// slightly conservative rather than clipping it short.
						float rangeX = calMaxX - calBaseX;
						float negX = calBaseX - calMinX;
						if(negX > rangeX)
							rangeX = negX;

						float rangeY = calMaxY - calBaseY;
						float negY = calBaseY - calMinY;
						if(negY > rangeY)
							rangeY = negY;

						if(rangeX < kCalMinRange || rangeY < kCalMinRange)
						{
							calFailed = true;
							calState = kCalRestIdle;
							mSoundMgr->PlayMenuSound();
							break;
						}

						mSystemMgr->SetAnalogCalibration(calBaseX, calBaseY, rangeX, rangeY);
						calState = kCalDone;
						mSoundMgr->PlayMenuSound();
					}
					break;
				}
			}

			if(calState == kCalDone)
			{
				// Either button leaves once it is applied, and both save. The calibration is live the
				// moment SetAnalogCalibration returns, so leaving without writing it would quietly lose
				// it on the next boot -- a trap that is invisible until the drift comes back.
				if(mSystemMgr->KeyPressed(PSP_CTRL_CROSS) || mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
				{
					InputHelper::Instance()->Save();
					mSoundMgr->PlayMenuSound();
					menuState = 2;
				}
			}
			else if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
			{
				// Abandoning before the sweep completes is clean: nothing has been applied yet, so the
				// calibration already in force is still the one that was there when the screen opened.
				menuState = 2;
			}
		}
		break;
	}
}

void StateOptions::Update(StateManager* sManager)
{

}

void StateOptions::DrawControlsPage()
{
	const int tex = TextureHelper::Instance()->GetTexture(TextureHelper::ControlsPsp);

	// The slot the cursor is on. The ring, the brightened callout and the white action name all
	// key off this one value, so they cannot end up pointing at three different things.
	//
	// It is the page's own cursor rather than "the part of the action's current button": those
	// two stopped being the same thing the moment a part could be selected with nothing bound to
	// it, and deriving it that way made such a part invisible to the ring and to the callouts.
	int cursorSlot = controlSlot;
	if(cursorSlot < 0 || cursorSlot >= kSlotCount)
		cursorSlot = -1;

	const unsigned int lineDim = GU_COLOR(0.80f, 0.82f, 0.88f, 0.22f);
	const unsigned int lineLit = GU_COLOR(0.62f, 0.86f, 1.0f, 0.90f);

	// 1. The device, 1:1.
	if(tex >= 0)
		MenuChrome::DrawTexRect(tex, kPspX, kPspY, kPspSheetW, kPspSheetH,
			0.0f, 0.0f, kPspSheetW, kPspSheetH);

	// 2. Callouts, drawn ON TOP of the picture. A line that disappears behind the shell where it
	// meets its button reads as a line that stops in mid air -- and following a callout from the
	// word all the way to the plastic is the entire point of drawing one.
	for(int s = 0; s < kSlotCount; s++)
	{
		// Drawn for every part, including one with nothing bound: the line is what says "this
		// piece of plastic is the thing the row on the left is about", and the free row needs it
		// most of all -- it is the row the player has to find to put a mapping back.
		MenuChrome::DrawLine(kSlots[s].fromX, kSlots[s].top + 2.0f, SlotAnchorX(s), SlotAnchorY(s),
			(s == cursorSlot) ? lineLit : lineDim);
	}

	// 3. Ring on the part the cursor is on.
	if(cursorSlot >= 0)
	{
		const float ax = SlotAnchorX(cursorSlot);
		const float ay = SlotAnchorY(cursorSlot);
		const float r = (kSlots[cursorSlot].button < 0) ? 9.0f : 6.0f;
		const unsigned int ring = GU_COLOR(0.72f, 0.88f, 1.0f, 0.95f);
		MenuChrome::DrawSolidRect(ax - r, ay - r, r * 2.0f, 1.0f, ring);
		MenuChrome::DrawSolidRect(ax - r, ay + r, r * 2.0f, 1.0f, ring);
		MenuChrome::DrawSolidRect(ax - r, ay - r, 1.0f, r * 2.0f, ring);
		MenuChrome::DrawSolidRect(ax + r, ay - r, 1.0f, r * 2.0f, ring);
	}

	// 4. Labels.
	//
	// Only the part the cursor is on can scroll, and only when a single action name is wider
	// than the whole label box. Everything else is static: the lines are measured and wrapped
	// to their box, so a reader never has to wait for the end of a label to arrive, and the
	// diagram stops twitching while they are trying to read it.
	mRender->SetFontStyle(default_small_size, 0xFFFFFFFF, 0xFF1A1A1A, 0x00000200);
	const unsigned int sepCol = GU_COLOR(0.62f, 0.64f, 0.70f, 1);

	for(int s = 0; s < kSlotCount; s++)
	{
		int actions[InputHelper::ACTION_COUNT];
		const int count = ActionsOnSlot(s, actions, InputHelper::ACTION_COUNT);

		const ControlSlot& slot = kSlots[s];
		const bool lit = (s == cursorSlot);

		// A part with nothing on it still has a row, and says so. Skipping it left an empty gap
		// beside the plastic with no way to tell "nothing here" from "the page forgot this part".
		if(count == 0)
		{
			const int y = MenuChrome::BaselineFromTop((int)slot.top, default_small_size);
			const int boxRight = (int)(slot.boxX + slot.boxW);
			int x = (int)slot.boxX;
			if(slot.align == TextScroll::kRight)
				x = boxRight - mRender->GetTextWidth("free");
			const unsigned int col = GU_COLOR(0.86f, 0.66f, 0.34f, 1);
			TextScroll::DrawStatic(mRender, x, y, boxRight - x, default_small_size, col,
				TextScroll::kLeft, "free");
			continue;
		}

		LabelLine lines[kMaxLabelLines];
		const int lineCount = ComposeLabel(mRender, default_small_size, (int)slot.boxW, slot.lines,
			actions, count, lines);

		const int baseY = MenuChrome::BaselineFromTop((int)slot.top, default_small_size);

		for(int l = 0; l < lineCount; l++)
		{
			const LabelLine& line = lines[l];

			// Align the finished line in the slot's box, then lay its words out left to right.
			// The alignment is CLAMPED to the box: a line wider than the column used to be placed
			// at boxRight - lineW, which is past the box on the left, and then clipped to its own
			// width -- so a long name ran out through the window edge and off the screen instead
			// of being cut at the column.
			const int boxRight = (int)(slot.boxX + slot.boxW);
			int x = (int)slot.boxX;
			if(slot.align == TextScroll::kRight)
				x = boxRight - line.width;
			else if(slot.align == TextScroll::kCenter)
				x = (int)(slot.boxX + (slot.boxW - (float)line.width) * 0.5f);
			if(x < (int)slot.boxX)
				x = (int)slot.boxX;

			const int y = baseY + l * 11;

			// Still wider than the column even after wrapping (one word longer than the box), so
			// the whole line goes through the scroll/clip path as a single string: word-by-word
			// drawing cannot scroll, and the part under the cursor is the one that gets to move.
			const int room = boxRight - x;
			if(line.width > room)
			{
				const std::string whole = LineText(line);
				if(lit)
					TextScroll::Draw(mRender, kScrollCtlAction + s * kMaxLabelLines + l, x, y, room,
						default_small_size, GU_COLOR(0.70f, 0.72f, 0.78f, 1), TextScroll::kLeft,
						whole.c_str());
				else
					TextScroll::DrawStatic(mRender, x, y, room, default_small_size,
						GU_COLOR(0.70f, 0.72f, 0.78f, 1), TextScroll::kLeft, whole.c_str());
				continue;
			}

			for(int t = 0; t < line.count; t++)
			{
				const LabelWord& w = line.tok[t];
				if(!w.sep.empty())
				{
					mRender->SetFontStyle(default_small_size, 0xFFFFFFFF, kShadowCol, 0x00000200);
					const int sepWidth = mRender->GetTextWidth(w.sep.c_str());
					TextScroll::DrawStatic(mRender, x, y, boxRight - x, default_small_size, sepCol,
						TextScroll::kLeft, w.sep.c_str());
					x += sepWidth;
				}

				const bool target = (w.action == controlPos);
				const unsigned int col = (target && lit) ? GU_COLOR(1, 1, 1, 1)
					: GU_COLOR(0.70f, 0.72f, 0.78f, 1);
				TextScroll::DrawStatic(mRender, x, y, boxRight - x, default_small_size, col,
					TextScroll::kLeft, w.word.c_str());
				mRender->SetFontStyle(default_small_size, 0xFFFFFFFF, kShadowCol, 0x00000200);
				x += mRender->GetTextWidth(w.word.c_str());
			}
		}
	}
}

// --- the Bind dialog's input -------------------------------------------------
//
// Runs INSTEAD of the page's own input while it is open, so a press can never be read by both.
void StateOptions::HandleBindDialog()
{
	InputHelper* in = InputHelper::Instance();

	// The confirm window is the only two-row state left; every other state is the mapping list.
	if(bindMenuState == kBindRestore)
	{
		if(mSystemMgr->KeyPressed(PSP_CTRL_UP) || mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
		{
			bindOption = (bindOption == kBindRowRestore) ? kBindRowCancel : kBindRowRestore;
			mSoundMgr->PlayMenuSound();
		}
		if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
		{
			bindMenuState = kBindClosed;
			mSoundMgr->PlayMenuSound();
			return;
		}
		if(!mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
			return;

		if(bindOption == kBindRowRestore)
		{
			// Every binding back to the shipped mapping. The cursor is left where it is; the page
			// re-seats controlPos on the part's own action from its own state on the next frame.
			in->RestoreDefaults();
			configChanged = true;
			in->Save();
			analogNavDir = 4;
		}
		bindMenuState = kBindClosed;
		mSoundMgr->PlayMenuSound();
		return;
	}

	// The mapping list. bindOption is an ACTION index here, not a row.
	const int n = InputHelper::ACTION_COUNT;
	if(bindOption < 0 || bindOption >= n)
		bindOption = 0;

	if(mSystemMgr->KeyPressed(PSP_CTRL_UP))
	{
		bindOption = (bindOption + n - 1) % n;
		mSoundMgr->PlayMenuSound();
	}
	if(mSystemMgr->KeyPressed(PSP_CTRL_DOWN))
	{
		bindOption = (bindOption + 1) % n;
		mSoundMgr->PlayMenuSound();
	}

	// Follow the cursor with the scroll, so the highlighted row is always one of the visible ones.
	if(bindOption < bindScroll)
		bindScroll = bindOption;
	if(bindOption >= bindScroll + kBindVisible)
		bindScroll = bindOption - kBindVisible + 1;
	if(bindScroll > n - kBindVisible)
		bindScroll = (n > kBindVisible) ? n - kBindVisible : 0;
	if(bindScroll < 0)
		bindScroll = 0;

	if(mSystemMgr->KeyPressed(PSP_CTRL_CIRCLE))
	{
		bindMenuState = kBindClosed;
		mSoundMgr->PlayMenuSound();
		return;
	}

	// Triangle is the same reset as on the page, so the way out of a wiped mapping does not depend
	// on which window the player happens to be standing in.
	if(mSystemMgr->KeyPressed(PSP_CTRL_TRIANGLE))
	{
		bindMenuState = kBindRestore;
		bindOption = kBindRowRestore;
		mSoundMgr->PlayMenuSound();
		return;
	}

	if(!mSystemMgr->KeyPressed(PSP_CTRL_CROSS))
		return;

	const int target = TargetButton(bindSlot, bindAction);
	if(target < 0)
	{
		bindMenuState = kBindClosed;
		return;
	}

	if(in->getButtonToAction(bindOption) == target)
	{
		// Already on this part, so X takes it off again. One row is both "bind" and "unbind",
		// which means an unbind is reversible in the place it happened -- the reported bug was
		// that it was not, because the freed action vanished out of the window entirely.
		in->setButtonToAction(bindOption, -1);
	}
	else
	{
		// One button, one action: the mapping moves here and whoever held the button is left free.
		// That is the conflict wipe, and the status column already showed which mapping it would
		// take before the press was made.
		for(int i = 0; i < InputHelper::ACTION_COUNT; i++)
		{
			if(i != bindOption && in->getConnection(i).button == target)
				in->setButtonToAction(i, -1);
		}
		in->setButtonToAction(bindOption, target);
	}

	// The window stays open: the row the player just acted on now shows its new state, which is
	// the confirmation. Closing on the press would hide the thing that was asked for.
	bindAction = bindOption;
	configChanged = true;
	in->Save();
	mSoundMgr->PlayMenuSound();
}

// --- the Bind dialog's window ------------------------------------------------
void StateOptions::DrawBindDialog()
{
	if(bindMenuState == kBindClosed)
		return;

	InputHelper* in = InputHelper::Instance();
	const bool ru = (mRender->GetFontLanguage() == RUSSIAN);

	const bool confirm = (bindMenuState == kBindRestore);

	// Geometry. The list is the tall case: a header band, six mapping rows, then a row of button
	// prompts inside the window. The prompts live in here rather than in the page's footer column
	// because the scrim would otherwise be advertising buttons through the dialog's own face.
	const float w = 320.0f;
	const float headerH = 20.0f;
	const float rowH = 18.0f;
	const float rowGap = 2.0f;
	const float hintH = 18.0f;
	const float pad = 6.0f;

	const int rows = confirm ? 2 : kBindVisible;
	const float bodyH = rows * (rowH + rowGap) - rowGap;
	const float h = headerH + pad + bodyH + hintH + pad;
	const float x = (480.0f - w) * 0.5f;
	const float y = (272.0f - h) * 0.5f;

	// Darken the page behind it: without this the diagram's callouts read as part of the dialog,
	// and the row the player is choosing between competes with a picture full of white text.
	MenuChrome::DrawScrim(0.55f);

	MenuChrome::DrawPatch(MenuChrome::Window, x, y, w, h);
	MenuChrome::DrawPatch(MenuChrome::Header, x + 3.0f, y + 3.0f, w - 6.0f, headerH);

	const unsigned int white = GU_COLOR(1, 1, 1, 1);
	const unsigned int quiet = GU_COLOR(0.52f, 0.53f, 0.56f, 1);
	const unsigned int freeCol = GU_COLOR(0.70f, 0.56f, 0.32f, 1);
	const unsigned int hereCol = GU_COLOR(0.72f, 0.88f, 1.0f, 1);

	// Title: the part the window writes to. For the list that is the button itself, because the
	// rows are actions and the question being answered is "what does this button do?".
	const int target = confirm ? -1 : TargetButton(bindSlot, bindAction);
	std::string title;
	if(confirm)
		title = ru ? "Upravlenie" : "Controls";
	else if(target >= 0)
		title = in->getButtonName(target);
	else
		title = BindPartName(bindSlot);

	DrawText((int)(x + w * 0.5f), MenuChrome::BaselineFromTop((int)y + 4),
		white, default_size, "%s", title.c_str());

	// Rows. Same plates as the rest of the menu: blue is the row X acts on, grey is the rest.
	const float rowX = x + 8.0f;
	const float rowW = w - 26.0f; // leaves a gutter for the scrollbar
	const float bodyTop = y + headerH + pad;

	if(confirm)
	{
		for(int i = 0; i < rows; i++)
		{
			const float ry = bodyTop + i * (rowH + rowGap);
			MenuChrome::DrawPatch((i == bindOption) ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
				rowX, ry, rowW, rowH);
			const char* label = (i == kBindRowRestore)
				? (ru ? "Vernut standart" : "Restore defaults")
				: (ru ? "Otmena" : "Cancel");
			DrawText((int)(rowX + rowW * 0.5f), MenuChrome::BaselineFromTop((int)ry + kRowTextDrop, default_small_size),
				white, default_small_size, "%s", label);
		}
	}
	else
	{
		for(int i = 0; i < kBindVisible; i++)
		{
			const int action = bindScroll + i;
			if(action >= InputHelper::ACTION_COUNT)
		break;

			const float ry = bodyTop + i * (rowH + rowGap);
			const bool sel = (action == bindOption);
			MenuChrome::DrawPatch(sel ? MenuChrome::BtnBlue : MenuChrome::BtnGray,
				rowX, ry, rowW, rowH);

			// Left: what the mapping does. Right: the button it is on, or "free" -- which is the
			// whole point of the list. An unbound action is not missing, it is available, and the
			// screen has to be able to say that about the one the player just freed.
			//
			// kRowTextDrop sits the text in the middle of its plate. Measured off a build: at
			// +3 the glyph body landed four pixels above the plate's centre, close enough to its
			// top edge that the row read as a caption for the row above it rather than a row.
			DrawTextLeft((int)rowX + 8,
				MenuChrome::BaselineFromTop((int)ry + kRowTextDrop, default_small_size),
				white, default_small_size, "%s", in->getActionName(action).c_str());

			const int on = in->getButtonToAction(action);
			std::string state;
			unsigned int col = quiet;
			if(on < 0)
			{
				state = ru ? "svobodno" : "free";
				col = freeCol;
			}
			else
			{
				state = in->getButtonName(on);
				col = (on == target) ? hereCol : white;
			}

			DrawTextRight((int)(rowX + rowW) - 8,
				MenuChrome::BaselineFromTop((int)ry + kRowTextDrop, default_small_size),
				col, default_small_size, "%s", state.c_str());
		}

		// The gutter the scrollbar sits in: 320 wide leaves room for the track beside a 104px
		// status column without either being clipped by the window frame.
		MenuChrome::DrawScrollbar(x + w - 12.0f, bodyTop, bodyH, bindScroll, kBindVisible,
			InputHelper::ACTION_COUNT);
	}

	// Button prompts, inside the window and under the rows. Icons, not the letters X and O: the
	// rest of the game answers "which button" with the button's own picture, and a dialog that
	// spells them out reads as a different program's menu.
	ButtonHints::Item hints[3];
	int hn = 0;
	hints[hn].icon = ButtonHints::Cross;
	hints[hn].icon2 = -1;
	hints[hn].text = confirm ? "CONFIRM" : "BIND";
	hn++;
	hints[hn].icon = ButtonHints::Circle;
	hints[hn].icon2 = -1;
	hints[hn].text = "BACK";
	hn++;
	hints[hn].icon = ButtonHints::Triangle;
	hints[hn].icon2 = -1;
	hints[hn].text = "RESET";
	hn++;

	const int hintW = ButtonHints::HintBarWidth(hints, hn);
	ButtonHints::DrawHintBar((480.0f - (float)hintW) * 0.5f, bodyTop + bodyH + 2.0f, hints, hn);
}


// ---------------------------------------------------------------------------
// Help & Options > Analog stick > Calibrate
//
// The stick, live, on a black cut of the shell. The cap follows the raw reading, so the screen
// shows exactly the travel the calibration is measuring -- which is the thing the old dialog
// could not do: it printed "X 43%  Y -12%" and left the player to imagine the rest.
// ---------------------------------------------------------------------------
namespace
{
// The dialog the page draws on. Wider than the shared content column: this page is a picture of
// the stick with a column of prose beside it, and the prose needs the room -- the instructions
// are sentences, and a sentence that wraps mid-phrase reads as clutter even when it is static.
const float kWinX = 10.0f;
const float kWinY = 56.0f;
const float kWinW = 460.0f;
const float kWinH = 132.0f;

// The cut. 96x96 is the size of analog_well.png, drawn 1:1.
const float kCutX = 70.0f;
const float kCutY = 62.0f;
const float kCutW = 96.0f;
const float kCutH = 96.0f;

// The cap is 48x48 inside a 96px well whose recess is 78 across, so 14px of travel each way
// leaves the cap's edge just inside the rim at full deflection -- the same place the real stick
// stops. The old 34px cap on 27px of travel slid its edge out over the rim.
const float kNubSize = 48.0f;
const float kNubTravel = 13.0f;

// One span of an instruction line: either words, or a button icon. The copy is authored as a list
// of these so a prompt can sit anywhere in the sentence -- "press X to save" needs the glyph
// between words, and wrapping a finished string and hanging the icon off its last line could only
// ever put the prompt at the end, where it reads as an appendix to the sentence rather than part
// of it. It is also why the prompt is an icon at all: a literal letter X in the middle of the
// prose reads as a typo on a screen whose other prompts are all button pictures.
struct CalSpan
{
	const char* text;
	int icon;
};

void AddSpanText(CalSpan* spans, int& count, const char* text)
{
	spans[count].text = text;
	spans[count].icon = -1;
	count++;
}

void AddSpanIcon(CalSpan* spans, int& count, int icon)
{
	spans[count].text = NULL;
	spans[count].icon = icon;
	count++;
}

// Draws a span list on one baseline, left to right, clipped to maxW. Returns where it ended.
int DrawCalSpans(Aurora::Graphics::RenderManager* render, int x, int y, int maxW,
	const CalSpan* spans, int count, unsigned int color)
{
	const float size = default_small_size;
	const int right = x + maxW;
	int cx = x;
	for(int i = 0; i < count; i++)
	{
		if(spans[i].icon >= 0)
		{
			if(cx + 18 > right)
				break;
			// Icons are 16px square and the line is drawn on a baseline, so the glyph hangs off it
			// the way every other inline prompt in the game does.
			ButtonHints::DrawIcon(spans[i].icon, (float)cx, (float)(y - 13));
			cx += 18;
		}
		else if(spans[i].text != NULL && spans[i].text[0] != 0)
		{
			render->SetFontStyle(size, 0xFFFFFFFF, 0xFF1A1A1A, 0x00000200);
			const int w = render->GetTextWidth(spans[i].text);
			TextScroll::DrawStatic(render, cx, y, right - cx, size, color, TextScroll::kLeft,
				spans[i].text);
			cx += w;
		}
	}
	return cx;
}
}

void StateOptions::DrawCalibratePage()
{
	const bool ru = (mRender->GetFontLanguage() == RUSSIAN);
	const int wellTex = TextureHelper::Instance()->GetTexture(TextureHelper::AnalogWell);
	const int nubTex = TextureHelper::Instance()->GetTexture(TextureHelper::AnalogNub);

	const float cx = kCutX + kCutW * 0.5f;
	const float cy = kCutY + kCutH * 0.5f;

	// Black backing first: the art is a cut-out of the shell, and the shell around it is not
	// something this screen draws. Framed by a hairline so the black reads as a deliberate cut
	// out of the device rather than a stray unlit square on the light window face.
	const unsigned int cutEdge = GU_COLOR(0.16f, 0.16f, 0.18f, 1);
	MenuChrome::DrawSolidRect(kCutX - 1.0f, kCutY - 1.0f, kCutW + 2.0f, kCutH + 2.0f, cutEdge);
	MenuChrome::DrawSolidRect(kCutX, kCutY, kCutW, kCutH, 0xFF000000);
	if(wellTex >= 0)
		MenuChrome::DrawTexRect(wellTex, kCutX, kCutY, kCutW, kCutH, 0.0f, 0.0f, kCutW, kCutH);

	// Centre mark under the cap, so "resting" has a visible reference even while the stick is
	// offset -- otherwise the cap at rest and the cap a few pixels off look the same.
	const unsigned int mark = GU_COLOR(0.55f, 0.57f, 0.62f, 0.85f);
	MenuChrome::DrawSolidRect(cx - 12.0f, cy, 24.0f, 1.0f, mark);
	MenuChrome::DrawSolidRect(cx, cy - 12.0f, 1.0f, 24.0f, mark);

	// Live cap. Raw, uncalibrated values: the screen must show the stick, not its own correction.
	float sx = mSystemMgr->GetAnalogRawX();
	float sy = mSystemMgr->GetAnalogRawY();
	if(sx < -1.0f) sx = -1.0f;
	if(sx > 1.0f) sx = 1.0f;
	if(sy < -1.0f) sy = -1.0f;
	if(sy > 1.0f) sy = 1.0f;

	if(nubTex >= 0)
	{
		// The cap follows the stick as the hand feels it, which means the Y term is added, not
		// subtracted. Raw Y is positive when the stick is pushed DOWN (the pad reports a larger Ly
		// at the bottom -- the same convention every other reader in the game uses, e.g. the
		// pause menu's "ay < -0.6" for up), and screen Y also grows downward, so -sy drove the cap
		// the wrong way and pushing up slid it down. Only Y looked reversed because X agreed.
		const float nx = cx - kNubSize * 0.5f + sx * kNubTravel;
		const float ny = cy - kNubSize * 0.5f + sy * kNubTravel;
		MenuChrome::DrawTexRect(nubTex, nx, ny, kNubSize, kNubSize, 0.0f, 0.0f, kNubSize, kNubSize);
	}

	// Text column to the right of the cut, on the window's light face.
	const int textX = (int)(kCutX + kCutW) + 16;
	const int textW = (int)(kWinX + kWinW - 14.0f) - textX;
	const unsigned int dark = GU_COLOR(0.12f, 0.12f, 0.12f, 1);
	const unsigned int accent = GU_COLOR(0.24f, 0.10f, 0.06f, 1);
	const unsigned int quiet = GU_COLOR(0.36f, 0.36f, 0.38f, 1);

	// Instruction copy, authored as spans. Nothing scrolls and nothing is wrapped at runtime: the
	// lines are short, measured, and broken here on purpose, so a reader never sees a label slide
	// past and the prompts stay exactly where the sentence puts them.
	const char* head = "";
	unsigned int headCol = dark;

	CalSpan line1[4];
	CalSpan line2[6];
	CalSpan hintLine[4];
	int n1 = 0, n2 = 0, nh = 0;

	if(calState == kCalRestIdle)
	{
		head = ru ? "Pustoy hod" : "Rest";
		if(calFailed)
		{
			head = ru ? "Stik ne v pokoe" : "Stick is not resting";
			headCol = accent;
		}
		AddSpanText(line1, n1, ru ? "Otpusti stik," : "Let go of the stick,");
		AddSpanText(line2, n2, ru ? "zatem nazhmi" : "then press");
		AddSpanIcon(line2, n2, ButtonHints::Cross);
		AddSpanText(hintLine, nh, ru ? "Eto stanet tochkoy pokoya." : "That becomes the resting point.");
	}
	else if(calState == kCalRestSample)
	{
		head = ru ? "Zamer..." : "Measuring...";
		headCol = accent;
		AddSpanText(line1, n1, ru ? "Derzhi nepodvizhno." : "Hold still.");
	}
	else if(calState == kCalRoll)
	{
		head = ru ? "Razmah" : "Sweep";
		// Deliberately no "then press" here any more. The sweep ends itself at three turns, and a
		// prompt for a press the screen does not need is how the old version sat waiting for a
		// button nobody knew to press.
		AddSpanText(line1, n1, ru ? "Prokati stik po krugu" : "Roll the stick all the way");
		AddSpanText(line2, n2, ru ? "3 raza." : "round 3 times.");
	}
	else
	{
		head = ru ? "Gotovo" : "Calibrated";
		headCol = accent;
		AddSpanText(line1, n1, ru ? "Kalibrovka prinyata." : "The stick is calibrated.");
		AddSpanText(line2, n2, ru ? "Nazhmi" : "Press");
		AddSpanIcon(line2, n2, ButtonHints::Cross);
		AddSpanText(line2, n2, ru ? "chtoby sohranit." : "to save.");
		AddSpanIcon(hintLine, nh, ButtonHints::Circle);
		AddSpanText(hintLine, nh, ru ? " -- povtorit zamer." : " does the sweep again.");
	}

	TextScroll::DrawStatic(mRender, textX, MenuChrome::BaselineFromTop(66), textW, default_size,
		headCol, TextScroll::kLeft, head);
	DrawCalSpans(mRender, textX, MenuChrome::BaselineFromTop(88), textW, line1, n1, dark);
	DrawCalSpans(mRender, textX, MenuChrome::BaselineFromTop(102), textW, line2, n2, dark);

	if(calState == kCalRoll)
	{
		// The count, and the same count again as a bar under the cut. The bar answers "is this
		// thing even watching?" without reading a number: it fills as the stick goes round, so a
		// player who is turning the stick can see that it is being counted.
		char prog[48];
		snprintf(prog, sizeof(prog), ru ? "Ob. %.1f / %.0f" : "Turns %.1f / %.0f",
			fabsf(calTurns), kCalTurnTarget);
		TextScroll::DrawStatic(mRender, textX, MenuChrome::BaselineFromTop(118), textW,
			default_small_size, accent, TextScroll::kLeft, prog);

		float frac = fabsf(calTurns) / kCalTurnTarget;
		if(frac > 1.0f)
			frac = 1.0f;
		const float barY = kCutY + kCutH + 8.0f;
		MenuChrome::DrawSolidRect(kCutX, barY, kCutW, 6.0f, GU_COLOR(0.16f, 0.16f, 0.18f, 1));
		MenuChrome::DrawSolidRect(kCutX + 1.0f, barY + 1.0f, (kCutW - 2.0f) * frac, 4.0f,
			GU_COLOR(0.34f, 0.60f, 0.92f, 1));
	}

	if(nh > 0)
		DrawCalSpans(mRender, textX, MenuChrome::BaselineFromTop(134), textW, hintLine, nh, quiet);

	// Live readout, at the foot of the column: the numbers the sweep is building from.
	char readout[48];
	snprintf(readout, sizeof(readout), "X %d%%   Y %d%%", (int)(sx * 100.0f), (int)(sy * 100.0f));
	TextScroll::DrawStatic(mRender, textX, MenuChrome::BaselineFromTop(152), textW,
		default_small_size, quiet, TextScroll::kLeft, readout);
}

void StateOptions::Draw(StateManager* sManager)
{
	mRender->StartFrame(1,1,1);

	const unsigned int litCol = GU_COLOR(1,1,1,1);
	const unsigned int dimCol = GU_COLOR(0.55f,0.55f,0.55f,1);

	switch(menuState)
	{
		case 0:
		{
			// LCE Help & Options: every row spans the shared column and the footer button is a
			// member of that same column. The old code had 328-wide rows at x=76 with a 190-wide
			// Done button centred on 240, so the button stuck out either side of the list.
			MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
			MenuChrome::DrawHeader();
			MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
				MenuChrome::kColW + 12.0f, 186.0f);
			const float rowTop = MenuChrome::kRowTop;
			const float rowStep = 32.0f;
			const float rowH = 28.0f;
			const float rowW = MenuChrome::kColW;
			for(int i = 0; i < 4; i++)
				MenuChrome::DrawRowAt(selectPos == i, MenuChrome::kColX, rowTop + i * rowStep, rowW, rowH);

			MenuChrome::DrawFooter(selectPos == 4);

			sceGuDisable(GU_BLEND);
			sceGuEnable(GU_DEPTH_TEST);

			const bool ru = (mRender->GetFontLanguage() == RUSSIAN);
			const char* labels[4] = {
				ru ? "Naznayenie knopok" : "Controls",
				ru ? "Nastro~ki stika"   : "Analog stick",
				ru ? "Novosti"           : "News",
				ru ? "Konverter"         : "Converter"
			};
			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
				GU_COLOR(0.12f,0.12f,0.14f,1), default_size,
				ru ? "Nastro~ki" : "Help & Options");

			for(int i = 0; i < 4; i++)
			{
				DrawTextLeft((int)MenuChrome::kColX + 12,
					MenuChrome::BaselineFromTop((int)(rowTop + i * rowStep) + 11),
					litCol, default_size, "%s", labels[i]);
				// LCE marks a row that opens another page with a chevron on the right edge.
				MenuChrome::DrawPatch(MenuChrome::ArrowRight,
					MenuChrome::kColX + MenuChrome::kColW - 18.0f, rowTop + i * rowStep + 10.0f,
					9.0f, 9.0f);
			}

			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9), litCol, default_size,
				ru ? "Gotovo" : "Done");
		}
		break;
		case 1://controls
		{
			// LCE annotates the device rather than listing buttons: a picture of the PSP with the
			// line text around it and a callout from each label to the button it is bound to.
			mRender->SetFont(ENGLISH);
			MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
			MenuChrome::DrawHeader();
			// The plate is full-bleed rather than column-width: the diagram needs the margin on
			// both sides for its label columns (14..118 and 362..466), which a 360-wide plate
			// would cut off. This is the one page whose content is a picture of the hardware.
			MenuChrome::DrawPatch(MenuChrome::PanelDark, 10.0f, 38.0f, 460.0f, 186.0f);
			DrawControlsPage();
			MenuChrome::DrawFooter(true);
			// The dialog is modal, so it is drawn last and over everything -- including the
			// header band it would otherwise sit under. The header keeps its title: the dialog
			// says "press a button" itself, and a second copy behind the scrim only adds noise.
			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
				GU_COLOR(0.12f,0.12f,0.14f,1), default_size,
				mRender->GetFontLanguage() == RUSSIAN ? "Naznayenie knopok" : "Controls");
			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9), litCol, default_size,
				mRender->GetFontLanguage() == ENGLISH ? "Done" : "Gotovo");
			DrawBindDialog();
		}
		break;
		case 2://analog stick
		{
			// LCE slider rows: label on the left, recessed groove with a blue fill and a pixel
			// knob in the middle, percentage on the right. The old version drew a full-width
			// "nbutton" sprite per row with a loose mover sprite floating on top of it.
			const float rowTop = 46.0f;
			const float rowStep = 32.0f;
			const float rowH = 28.0f;
			const float sliderX = MenuChrome::kColX + 112.0f;
			// The groove ends where the percentage text starts, not a fixed 40px short of the
			// column: "100%" is wider than 40px at small size, so the knob's last step used to
			// finish on top of the digits. The text width is measured, so a different font size
			// or a wider number cannot reintroduce the overlap.
			mRender->SetFontStyle(default_small_size, GU_COLOR(1, 1, 1, 1), 0, 0x00000200);
			const int pctW = mRender->GetTextWidth("100%");
			const float pctRight = MenuChrome::kColX + MenuChrome::kColW - 12.0f;
			const float sliderW = pctRight - (float)pctW - 10.0f - sliderX;

			MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
			MenuChrome::DrawHeader();
			MenuChrome::DrawPatch(MenuChrome::PanelDark, MenuChrome::kColX - 6.0f, 38.0f,
				MenuChrome::kColW + 12.0f, 186.0f);

			const float vals[4] = {
				fabs(InputHelper::Instance()->analogYup),
				fabs(InputHelper::Instance()->analogYdown),
				fabs(InputHelper::Instance()->analogXleft),
				fabs(InputHelper::Instance()->analogXright)
			};

			for(int i = 0; i < 4; i++)
			{
				const float y = rowTop + i * rowStep;
				MenuChrome::DrawRowAt(currentAnalogPos == i, MenuChrome::kColX, y, MenuChrome::kColW, rowH);
				// The stored sensitivity runs 0.1..0.9, not 0..1. Scaling by 112 therefore read
				// "100%" at 0.9 while leaving the knob about a tenth of the groove short of the
				// end, which looked like the slider refusing to reach full deflection. Map the
				// settable range onto 0..100 so the last step and the last pixel agree.
				int pct = (int)((vals[i] - kAnalogMin) / (kAnalogMax - kAnalogMin) * 100.0f + 0.5f);
				if(pct < 0) pct = 0;
				if(pct > 100) pct = 100;
				MenuChrome::DrawSlider(sliderX, y + 1.0f, sliderW, rowH - 2.0f, pct, 100,
					currentAnalogPos == i);
			}

			// Calibrate is its own full-column row, above the footer.
			const float calY = rowTop + 4 * rowStep + 4.0f;
			MenuChrome::DrawRowAt(currentAnalogPos == 4, MenuChrome::kColX, calY, MenuChrome::kColW, rowH);
			MenuChrome::DrawFooter(currentAnalogPos >= 5);

			sceGuDisable(GU_BLEND);
			sceGuEnable(GU_DEPTH_TEST);

			const bool ru = (mRender->GetFontLanguage() == RUSSIAN);
			const char* names[4] = {
				ru ? "Stik vverh"  : "Up",
				ru ? "Stik vniz"   : "Down",
				ru ? "Stik vlevo"  : "Left",
				ru ? "Stik vpravo" : "Right"
			};
			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
				GU_COLOR(0.12f,0.12f,0.14f,1), default_size, ru ? "Nastro~ki stika" : "Analog stick");

			for(int i = 0; i < 4; i++)
			{
				const float y = rowTop + i * rowStep;
				DrawTextLeft((int)MenuChrome::kColX + 12,
					MenuChrome::BaselineFromTop((int)y + 11, default_small_size),
					litCol, default_small_size, "%s", names[i]);
				int pct = (int)((vals[i] - kAnalogMin) / (kAnalogMax - kAnalogMin) * 100.0f + 0.5f);
				if(pct < 0) pct = 0;
				if(pct > 100) pct = 100;
				DrawTextRight((int)(MenuChrome::kColX + MenuChrome::kColW - 12),
					MenuChrome::BaselineFromTop((int)y + 11, default_small_size),
					currentAnalogPos == i ? GU_COLOR(1,1,1,1) : dimCol, default_small_size, "%d%%", pct);
			}

			DrawTextLeft((int)MenuChrome::kColX + 12,
				MenuChrome::BaselineFromTop((int)calY + 11, default_small_size),
				litCol, default_small_size, "%s", ru ? "Kalibrovka stika" : "Calibrate stick");
			DrawTextRight((int)(MenuChrome::kColX + MenuChrome::kColW - 12),
				MenuChrome::BaselineFromTop((int)calY + 11, default_small_size), dimCol,
				default_small_size, "%s",
				mSystemMgr->IsAnalogCalibrated() ? (ru ? "kalibrovan" : "calibrated")
				                                 : (ru ? "po umolchaniyu" : "default"));

			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9), litCol, default_size,
				ru ? "Gotovo" : "Done");
		}
		break;
		case 3://analog stick calibration
		{
			// The stick itself, live: a black cut of the PSP shell around the recessed well, with
			// the cap sliding inside it as the player moves the real one. That is the whole
			// instruction -- "roll it to the edges" is obvious once you can see the edges.
			MenuChrome::BeginSubmenu(backSprite, panoramaYaw, mRender);
			MenuChrome::DrawHeader();
			MenuChrome::DrawPatch(MenuChrome::Window, kWinX, kWinY, kWinW, kWinH);
			MenuChrome::DrawFooter(calState == kCalDone);
			DrawCalibratePage();
			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kHeaderY + 7),
				GU_COLOR(0.12f,0.12f,0.14f,1), default_size,
				mRender->GetFontLanguage() == RUSSIAN ? "Kalibrovka stika" : "Calibrate stick");
			DrawText(MenuChrome::kColCX, MenuChrome::BaselineFromTop((int)MenuChrome::kFooterY + 9),
				litCol, default_size,
				mRender->GetFontLanguage() == RUSSIAN ? "Gotovo" : "Done");
		}
		break;
	}

	// Split footer: D-pad MOVE on the left, face buttons in a column on the right.
	//
	// The face hints are stacked, not side by side. The content column ends at x=420 and the
	// footer button occupies it down to y=258, so a horizontal "X SELECT  O BACK" pair had to
	// start around x=374 and ran straight across the button -- which is what "they collide with
	// the window" was. In the 60px of margin the two hints only fit if they stack, and at 4px
	// of micro-text per character a stack of two is 44px tall, which clears the button.
	const float hintY = 244.0f;
	const float hintColX = 416.0f; // DrawHintColumn adds 8, so the icons start at 424
	const float hintColY = 222.0f; // two rows: 228..244 and 250..266
	if(menuState == 0 || menuState == 2)
	{
		const ButtonHints::Item left[] = {
			{ButtonHints::Dpad, -1, "MOVE"},
		};
		const ButtonHints::Item right[] = {
			{ButtonHints::Cross, -1, "SELECT"},
			{ButtonHints::Circle, -1, "BACK"},
		};
		ButtonHints::DrawHintBar(2.0f, hintY, left, 1);
		ButtonHints::DrawHintColumn(hintColX, hintColY, right, 2);
	}
	else if(menuState == 1)
	{
		// The controls page keeps its prompts INSIDE the window. The footer column sits at
		// x=416 and runs to y=266, which is over the corner the Done button occupies, so the
		// five hints this page needs had no clean home out there -- and a prompt that overlaps
		// a button is a prompt that gets read as part of it. One centred bar on the panel's
		// empty bottom band says everything at once and touches nothing.
		if(bindMenuState == kBindClosed)
		{
			int actions[InputHelper::ACTION_COUNT];
			const int slot = (controlSlot >= 0 && controlSlot < kSlotCount) ? controlSlot : -1;
			const bool multi = (slot >= 0) &&
				(ActionsOnSlot(slot, actions, InputHelper::ACTION_COUNT) > 1);

			ButtonHints::Item items[5];
			int n = 0;
			items[n].icon = ButtonHints::Dpad;
			items[n].icon2 = -1;
			items[n].text = "MOVE";
			n++;
			// NEXT only when the part under the cursor carries more than one action, so the bar
			// never advertises a press that would do nothing where it is made.
			if(multi)
			{
				items[n].icon = ButtonHints::Square;
				items[n].icon2 = -1;
				items[n].text = "NEXT";
				n++;
			}
			items[n].icon = ButtonHints::Triangle;
			items[n].icon2 = -1;
			items[n].text = "RESET";
			n++;
			items[n].icon = ButtonHints::Cross;
			items[n].icon2 = -1;
			items[n].text = "BIND";
			n++;
			items[n].icon = ButtonHints::Circle;
			items[n].icon2 = -1;
			items[n].text = "BACK";
			n++;

			const int barW = ButtonHints::HintBarWidth(items, n);
			ButtonHints::DrawHintBar(240.0f - (float)barW * 0.5f, 198.0f, items, n);
		}
		// With the dialog open its own face carries the prompts; the page's would sit behind
		// the scrim advertising presses that have moved to the window.
	}
	else if(menuState == 3)
	{
		const ButtonHints::Item right[] = {
			{ButtonHints::Cross, -1, "NEXT"},
			{ButtonHints::Circle, -1, "BACK"},
		};
		ButtonHints::DrawHintColumn(hintColX, hintColY, right, 2);
	}

	mRender->EndFrame();
}

void StateOptions::DrawText(int x,int y, unsigned int color, float size, const char *message, ...)
{
	va_list argList;
	char cbuffer[512];
	va_start(argList, message);
	vsnprintf(cbuffer, sizeof(cbuffer), message, argList);
	va_end(argList);

	mRender->SetFontStyle(size, GU_COLOR(0.1f,0.1f,0.1f,1), 0, 0x00000200);
	mRender->DebugPrint(x+1, y+1, "%s", cbuffer);
	mRender->SetFontStyle(size, color, 0, 0x00000200);
	mRender->DebugPrint(x, y, "%s", cbuffer);
}

// intraFont centres text on the x it is handed, so aligning to a column edge means measuring
// first. Used by the option rows so the label and its value form two real columns.
void StateOptions::DrawTextLeft(int x, int y, unsigned int color, float size, const char *message, ...)
{
	va_list argList;
	char cbuffer[512];
	va_start(argList, message);
	vsnprintf(cbuffer, sizeof(cbuffer), message, argList);
	va_end(argList);

	mRender->SetFontStyle(size, GU_COLOR(1,1,1,1), 0, 0x00000200);
	int cx = x + mRender->GetTextWidth(cbuffer) / 2;

	mRender->SetFontStyle(size, GU_COLOR(0.1f,0.1f,0.1f,1), 0, 0x00000200);
	mRender->DebugPrint(cx+1, y+1, "%s", cbuffer);
	mRender->SetFontStyle(size, color, 0, 0x00000200);
	mRender->DebugPrint(cx, y, "%s", cbuffer);
}

void StateOptions::DrawTextRight(int x, int y, unsigned int color, float size, const char *message, ...)
{
	va_list argList;
	char cbuffer[512];
	va_start(argList, message);
	vsnprintf(cbuffer, sizeof(cbuffer), message, argList);
	va_end(argList);

	mRender->SetFontStyle(size, GU_COLOR(1,1,1,1), 0, 0x00000200);
	int cx = x - mRender->GetTextWidth(cbuffer) / 2;

	mRender->SetFontStyle(size, GU_COLOR(0.1f,0.1f,0.1f,1), 0, 0x00000200);
	mRender->DebugPrint(cx+1, y+1, "%s", cbuffer);
	mRender->SetFontStyle(size, color, 0, 0x00000200);
	mRender->DebugPrint(cx, y, "%s", cbuffer);
}
