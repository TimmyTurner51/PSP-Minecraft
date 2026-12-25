#include "InputHelper.h"

#include <stdio.h>
#include <Aurora/System/SystemManager.h>

namespace
{
// The shipped mapping: one row per action, in InputHelper's action order (0 Forward ... 17 Sneak),
// holding the button that action starts on. InputHelper's button list is 0 Up, 1 Down, 2 Left,
// 3 Right, 4 Triangle, 5 Cross, 6 Square, 7 Circle, 8 L, 9 R, 10 Select, 11 Analog up,
// 12 Analog down, 13 Analog left, 14 Analog right, 15 Start; -1 means unbound.
//
// One copy of the table, used by Init and by RestoreDefaults, so "reset to defaults" and "first
// run" cannot drift apart -- the kind of drift that would leave a reset lighter than the thing
// it is meant to restore.
const int kDefaultButtons[InputHelper::ACTION_COUNT] = {
	11, 12, 13, 14,          // Forward, Back, Left, Right       -- analog nub
	4, 5, 6, 7,              // Rotate up/down/left/right        -- face buttons
	2, 3,                    // Switch block left / right        -- d-pad left/right
	0, 1,                    // Switch set up / down             -- d-pad up/down
	10,                      // Jump                             -- Select
	8, 9,                    // Remove block / Place block       -- L / R
	15,                      // Menu                             -- Start
	0, 1                     // Chat, Sneak                      -- d-pad up/down (as shipped)
};
}

InputHelper::InputHelper()
{

}

InputHelper::~InputHelper()
{

}

void InputHelper::Init()
{
	//move
	actionNames[0] = std::string("Forward");
	actionNames[1] = std::string("Back");
	actionNames[2] = std::string("Left");
	actionNames[3] = std::string("Right");

	//rotate
	actionNames[4] = std::string("Rotate up");
	actionNames[5] = std::string("Rotate down");
	actionNames[6] = std::string("Rotate left");
	actionNames[7] = std::string("Rotate right");

	//switch block
	actionNames[8] = std::string("Switch block left");
	actionNames[9] = std::string("Switch block right");
	actionNames[10] = std::string("Switch set up");
	actionNames[11] = std::string("Switch set down");

	actionNames[12] = std::string("Jump");
	actionNames[13] = std::string("Remove block");
	actionNames[14] = std::string("Place block");
	actionNames[15] = std::string("Menu");
	actionNames[16] = std::string("Chat");
	actionNames[17] = std::string("Sneak");

	//button names
	buttonNames[0] = std::string("Up");
	buttonNames[1] = std::string("Down");
	buttonNames[2] = std::string("Left");
	buttonNames[3] = std::string("Right");

	buttonNames[4] = std::string("Triangle");
	buttonNames[5] = std::string("Cross");
	buttonNames[6] = std::string("Square");
	buttonNames[7] = std::string("Circle");

	buttonNames[8] = std::string("Left Trigger");
	buttonNames[9] = std::string("Right Trigger");
	buttonNames[10] = std::string("Select");

	buttonNames[11] = std::string("Analog up");
	buttonNames[12] = std::string("Analog down");
	buttonNames[13] = std::string("Analog left");
	buttonNames[14] = std::string("Analog right");
	buttonNames[15] = std::string("Start");

	//connections
	for(int i = 0; i < ACTION_COUNT; i++)
		connections[i] = InputConection(i, i, kDefaultButtons[i]);

	//default analog sensitivity
	analogXright = analogYup = 0.4f;
	analogXleft = analogYdown = -0.4f;
}

void InputHelper::RestoreDefaults()
{
	for(int i = 0; i < ACTION_COUNT; i++)
	{
		connections[i].key = i;
		connections[i].action = i;
		connections[i].button = kDefaultButtons[i];
	}
}

std::string InputHelper::getActionName(int number)
{
	if(number < 0 || number >= ACTION_COUNT)
		return "";

	return actionNames[number];
}

std::string InputHelper::getButtonName(int number)
{
	if(number < 0 || number >= BUTTON_COUNT)
		return "";

	return buttonNames[number];
}

InputConection InputHelper::getConnection(int number)
{
	if(number < 0 || number >= ACTION_COUNT)
		return InputConection();

	return connections[number];
}

void InputHelper::setButtonToAction(int action,int button)
{
	if(action < 0 || action >= ACTION_COUNT)
		return;

	connections[action].button = button;
}

int InputHelper::getButtonToAction(int action)
{
	if(action < 0 || action >= ACTION_COUNT)
		return -1;

	return connections[action].button;
}

void InputHelper::Save()
{
	FILE * pFile;
	pFile = fopen("Config/input.cf","wb");

	if(pFile == NULL)
		return;

	for(int i = 0;i < ACTION_COUNT;i++)
	{
		fwrite(&connections[i].key,sizeof(int),1,pFile);
		fwrite(&connections[i].action,sizeof(int),1,pFile);
		fwrite(&connections[i].button,sizeof(int),1,pFile);
	}

	//analog
	fwrite(&analogYup,sizeof(float),1,pFile);
	fwrite(&analogYdown,sizeof(float),1,pFile);
	fwrite(&analogXleft,sizeof(float),1,pFile);
	fwrite(&analogXright,sizeof(float),1,pFile);

	// Analog stick calibration. A fixed-size trailing block, and it must stay fixed-size or the length
	// test Load makes would be lying. The values themselves live in SystemManager, because that is what
	// applies them; this file owns the input configuration and so owns the file they are stored in.
	bool calibrated = Aurora::System::SystemManager::Instance()->IsAnalogCalibrated();
	float baseX = 0.0f, baseY = 0.0f, rangeX = 1.0f, rangeY = 1.0f;
	if(calibrated)
	{
		Aurora::System::SystemManager::Instance()->GetAnalogCalibration(baseX, baseY, rangeX, rangeY);
	}
	fwrite(&calibrated,sizeof(bool),1,pFile);
	fwrite(&baseX,sizeof(float),1,pFile);
	fwrite(&baseY,sizeof(float),1,pFile);
	fwrite(&rangeX,sizeof(float),1,pFile);
	fwrite(&rangeY,sizeof(float),1,pFile);

	//close file
	fclose(pFile);
}

void InputHelper::Load()
{
	FILE * pFile;
	pFile = fopen("Config/input.cf","rb");

	if(pFile == NULL)
		return;

	fseek(pFile, 0, SEEK_END);
	long size = ftell(pFile);
	fseek(pFile, 0, SEEK_SET);

	const long analogBytes = (long)(4 * sizeof(float));
	const long newSize = (long)(ACTION_COUNT * 3 * sizeof(int)) + analogBytes;
	const long size17 = (long)(17 * 3 * sizeof(int)) + analogBytes;
	const long size16 = (long)(16 * 3 * sizeof(int)) + analogBytes;

	int count = ACTION_COUNT;
	if(size < newSize)
	{
		if(size >= size17)
			count = 17;
		else if(size >= size16)
			count = 16;
		else
		{
			fclose(pFile);
			return;
		}
	}

	for(int i = 0;i < count;i++)
	{
		InputConection connection;

		fread(&connection.key,sizeof(int),1,pFile);
		fread(&connection.action,sizeof(int),1,pFile);
		fread(&connection.button,sizeof(int),1,pFile);

		connections[i] = connection;
	}

	//analog
	fread(&analogYup,sizeof(float),1,pFile);
	fread(&analogYdown,sizeof(float),1,pFile);
	fread(&analogXleft,sizeof(float),1,pFile);
	fread(&analogXright,sizeof(float),1,pFile);

	// Analog stick calibration, which only a file written since it was added carries. The length is the
	// version number -- there is no byte in the format that could hold one without breaking every
	// Config/input.cf already on a card, and the length test above is already how the 16- and
	// 17-action formats are told apart, so this is the same trick applied once more.
	const long calBytes = (long)(sizeof(bool) + 4 * sizeof(float));
	if(size >= newSize + calBytes)
	{
		bool calibrated = false;
		float baseX = 0.0f, baseY = 0.0f, rangeX = 1.0f, rangeY = 1.0f;
		fread(&calibrated,sizeof(bool),1,pFile);
		fread(&baseX,sizeof(float),1,pFile);
		fread(&baseY,sizeof(float),1,pFile);
		fread(&rangeX,sizeof(float),1,pFile);
		fread(&rangeY,sizeof(float),1,pFile);
		if(calibrated)
		{
			Aurora::System::SystemManager::Instance()->SetAnalogCalibration(baseX, baseY, rangeX, rangeY);
		}
	}

	//close file
	fclose(pFile);
}

InputHelper InputHelper::m_InputHelper;

InputHelper* InputHelper::Instance()
{
	return &m_InputHelper;
}
