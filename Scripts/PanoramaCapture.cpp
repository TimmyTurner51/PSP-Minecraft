#include "PanoramaCapture.h"
#include <stdio.h>
#include <pspiofilemgr.h>

using namespace Aurora::Graphics;

namespace
{
	// Degrees yaw / radians pitch. Matches Camera::RebuildView convention
	// (v.x = cos(yaw)*cp, v.z = sin(yaw)*cp) so 270° looks down -Z.
	const float kYawDeg[6] = { 270.0f, 0.0f, 90.0f, 180.0f, 270.0f, 270.0f };
	const float kPitchRad[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 1.56f, -1.56f };
	const int kSettleStart = 4;
	const int kSettleBetween = 2;
}

PanoramaCapture::PanoramaCapture()
	: face(-1)
	, settle(0)
	, shotFace(-1)
	, savedGui(true)
	, savedFov(70.0f)
	, savedThirdPerson(0)
	, savedHor(270.0f)
	, savedPitch(0.0f)
	, savedRoll(0.0f)
	, haveSavedCam(false)
{
}

void PanoramaCapture::AimFace(Camera* cam, int faceIndex)
{
	if(cam == NULL || faceIndex < 0 || faceIndex > 5)
		return;
	cam->horAngle = kYawDeg[faceIndex];
	cam->upDownAngle = kPitchRad[faceIndex];
	cam->rollAngle = 0.0f;
	cam->CancelLookEase();
	cam->m_vBoom = Vector3(0.0f, 0.0f, 0.0f);
	cam->m_vMirror = false;
	cam->RebuildView();
}

void PanoramaCapture::Start(Camera* cam, bool& guiDrawing, float& fovOption,
                            float& renderFov, int& thirdPersonView)
{
	if(cam == NULL || face >= 0)
		return;

	savedGui = guiDrawing;
	savedFov = fovOption;
	savedThirdPerson = thirdPersonView;
	savedHor = cam->horAngle;
	savedPitch = cam->upDownAngle;
	savedRoll = cam->rollAngle;
	haveSavedCam = true;

	guiDrawing = false;
	fovOption = 90.0f;
	renderFov = 90.0f;
	thirdPersonView = 0;

	sceIoMkdir("ms0:/PICTURE", 0777);
	sceIoMkdir("ef0:/PICTURE", 0777);

	face = 0;
	settle = kSettleStart;
	shotFace = -1;
	AimFace(cam, 0);
}

void PanoramaCapture::ApplyCamera(Camera* cam)
{
	if(face < 0 || cam == NULL)
		return;
	AimFace(cam, face);
}

void PanoramaCapture::TickBeforeDraw()
{
	if(face < 0)
		return;
	if(settle > 0)
	{
		settle--;
		return;
	}
	if(shotFace < 0)
		shotFace = face;
}

int PanoramaCapture::TryShotAfterWorld(RenderManager* render, Camera* cam)
{
	if(shotFace < 0 || render == NULL)
		return 0;

	const int writing = shotFace;
	shotFace = -1;

	render->EndFrame();

	char path[64];
	sprintf(path, "ms0:/PICTURE/mcpsp_panorama_%d.png", writing);
	render->TakeScreenshot(path);

	// PSP Go / memory-stick alternate root.
	sprintf(path, "ef0:/PICTURE/mcpsp_panorama_%d.png", writing);
	render->TakeScreenshot(path);

	face = writing + 1;
	if(face > 5)
	{
		face = -1;
		settle = 0;
		return 2;
	}

	AimFace(cam, face);
	settle = kSettleBetween;
	return 1;
}

void PanoramaCapture::Finish(Camera* cam, bool& guiDrawing, float& fovOption,
                             float& renderFov, int& thirdPersonView)
{
	guiDrawing = savedGui;
	fovOption = savedFov;
	renderFov = savedFov;
	thirdPersonView = savedThirdPerson;

	if(cam != NULL && haveSavedCam)
	{
		cam->horAngle = savedHor;
		cam->upDownAngle = savedPitch;
		cam->rollAngle = savedRoll;
		cam->CancelLookEase();
		cam->RebuildView();
	}

	face = -1;
	settle = 0;
	shotFace = -1;
	haveSavedCam = false;

	RenderManager::InstancePtr()->SetPerspective(0, 480.0f / 272.0f, 0.18f, 1000.f);
}
