#ifndef STATEOPTIONS_H_
#define STATEOPTIONS_H_

#include <stdlib.h>

#include <Aurora/Utils/StateManager.h>
#include <Aurora/Utils/GameState.h>

#include <Aurora/Graphics/RenderManager.h>
#include <Aurora/Utils/Logger.h>
#include <Aurora/Utils/Timer.h>
#include <Aurora/System/SystemManager.h>
#include <Aurora/Graphics/Models/ObjModel.h>
#include <Aurora/Graphics/Camera.h>
#include <Aurora/Graphics/Sprite.h>

#include "SoundManager.h"

using namespace Aurora::Graphics;
using namespace Aurora::Utils;
using namespace Aurora::System;
using namespace Aurora;

class StateOptions : public CGameState
{
public:
	StateOptions();
	virtual ~StateOptions();

	void Init();
	void Enter();
	void CleanUp();

	void Pause();
	void Resume();

	void HandleEvents(StateManager* sManager);
	void Update(StateManager* sManager);
	void Draw(StateManager* sManager);
	void DrawText(int x,int y, unsigned int color, float size, const char *message, ...);
	// Left/right aligned variants; intraFont centres on x, so these measure the string first.
	void DrawTextLeft(int x, int y, unsigned int color, float size, const char *message, ...);
	void DrawTextRight(int x, int y, unsigned int color, float size, const char *message, ...);

private:
	// Help & Options > Controls: the pixel-art PSP with the actions written around it and a
	// callout from each label to the part it is bound to. controlPos is the ACTION the cursor
	// would rebind; the diagram groups actions by part, so it resolves to a part when drawing.
	void DrawControlsPage();
	// The Bind dialog X opens on the Controls page, and its input. One modal, four uses: rebind,
	// unbind, restore defaults, and the "this part has nothing bound" case.
	void HandleBindDialog();
	void DrawBindDialog();
	// Help & Options > Analog stick > Calibrate: the stick well and cap, live.
	void DrawCalibratePage();

	Sprite *buttonSprite;
	Sprite *sbuttonSprite;
	Sprite *nbuttonSprite;
	Sprite *halfbuttonSprite;
	Sprite *halfsbuttonSprite;
	Sprite *moverSprite;
	Sprite *smoverSprite;
	Sprite *backSprite;
	Sprite *blackBackground;

	RenderManager *mRender;
	SystemManager *mSystemMgr;
	SoundManager *mSoundMgr;

	float panoramaYaw;

	int selectPos;
	int menuState;//0 main,1 load,2 options

	//controls
	int controlPos;
	int controlStart;
	int controlEnd;
	// The part the cursor is on, as an index into the diagram's slot table. controlPos is the
	// action within that part, and -1 when the part carries none -- a state the page can reach
	// now, and one it has to be able to reach: the old cursor was stored as an action and its
	// part was derived from the binding, so a part whose actions had all been unbound had no
	// cursor at all and could never be selected to be given one back.
	int controlSlot;
	// Bind dialog. 0 closed, otherwise one of kBind* (see the .cpp). Opening it is what X does
	// now; the old X armed a capture immediately, with no prompt, no unbind and no way back,
	// which is exactly how the d-pad got wiped.
	//
	// The window is a LIST OF MAPPINGS, not a Rebind/Unbind/Cancel menu. That menu could only act
	// on an action that was still on this part, so unbinding the last thing on a button left the
	// window with nothing to offer and it fell through to "restore defaults" -- the mapping was
	// free, but the screen could not say so. A list of every action, each showing the button it
	// is on or "free", is the same window in every state and can always give a mapping back.
	int bindMenuState;
	int bindOption;    // row: an action index in kBindList, the confirm row in kBindRestore
	int bindScroll;    // first visible action row in kBindList
	int bindAction;
	int bindSlot;
	// Last direction the analog stick walked the controls diagram. Held so a stick that is merely
	// resting off-centre does not slide the cursor, and so holding it moves it exactly once.
	int analogNavDir;

	//choosing key
	bool chooseKeyState;
	bool configChanged;
	int currentKey;
	int newKey;

	//analog stick
	int currentAnalogPos;

	//analog stick calibration. calBase is the resting reading the sweep is measured from, and the
	//min/max pair is its envelope. All of it is the raw stick (before calibration is applied), because
	//the screen has to measure the stick rather than its own correction.
	int calState;
	int calSamples;
	bool calFailed;
	float calSumX, calSumY;
	float calMinX, calMinY, calMaxX, calMaxY;
	float calBaseX, calBaseY;
	// The sweep is counted as REVOLUTIONS rather than waited out. calTurns is signed so a stick
	// rolled one way and then the other cancels instead of accumulating, and calPrevAngle carries
	// the last sampled angle so each frame contributes one short step (with the wrap unwound).
	float calTurns;
	float calPrevAngle;
	bool calPrevValid;

};

#endif
