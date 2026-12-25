#ifndef MC_PANORAMA_CAPTURE_H
#define MC_PANORAMA_CAPTURE_H

#include <Aurora/Graphics/Camera.h>
#include <Aurora/Graphics/RenderManager.h>

// Builds title-screen cubemap faces by aiming the play camera and screenshotting.
// Face order matches StateMenu DrawMenuPanoramaCube / Minecraft panorama_0..5:
//   0 front(-Z), 1 right(+X), 2 back(+Z), 3 left(-X), 4 up(+Y), 5 down(-Y).
// Raw frames land as ms0:/PICTURE/mcpsp_panorama_N.png (480x272). Run
// tools/make-panorama-faces.py to center-crop and write 256x256 Assets faces.

class PanoramaCapture
{
public:
	PanoramaCapture();

	bool Active() const { return face >= 0; }
	bool FreezeWorld() const { return face >= 0; }

	// Call from the world-debug menu. Saves HUD/FOV/view, hides HUD, aims face 0.
	void Start(Aurora::Graphics::Camera* cam, bool& guiDrawing, float& fovOption,
	           float& renderFov, int& thirdPersonView);

	// Re-apply absolute aim every frame while active (overrides look input / bob).
	void ApplyCamera(Aurora::Graphics::Camera* cam);

	// After settle frames, marks the current face for a post-world screenshot.
	void TickBeforeDraw();

	// Mid-Draw, after the world (same place as makeScreen): EndFrame + PNG write.
	// Returns 0 = nothing, 1 = wrote a face (more remain), 2 = wrote last face (caller Finish).
	int TryShotAfterWorld(Aurora::Graphics::RenderManager* render,
	                      Aurora::Graphics::Camera* cam);

	void Finish(Aurora::Graphics::Camera* cam, bool& guiDrawing, float& fovOption,
	            float& renderFov, int& thirdPersonView);

private:
	void AimFace(Aurora::Graphics::Camera* cam, int faceIndex);

	int face;          // -1 idle; 0..5 current aim
	int settle;        // frames to wait after an aim change before shooting
	int shotFace;      // face index to write after this Draw, or -1
	bool savedGui;
	float savedFov;
	int savedThirdPerson;
	float savedHor;
	float savedPitch;
	float savedRoll;
	bool haveSavedCam;
};

#endif
