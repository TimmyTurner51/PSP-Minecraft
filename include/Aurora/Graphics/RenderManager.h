#ifndef AURORA_GURENDERMANAGER_H
#define AURORA_GURENDERMANAGER_H

#include <stdarg.h>

#include <Aurora/Graphics/vram.h>
#include <Aurora/Graphics/vram.h>
#include <Aurora/Graphics/common.h>

#include <Aurora/Graphics/Models/ObjModel.h>
#include <Aurora/Graphics/Vertex.h>
#include <Aurora/Graphics/Camera.h>
#include <Aurora/Graphics/TextureManager.h>

#include <Aurora/Graphics/intraFont/intraFont.h>

//psp headers
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <psppower.h>
#include <psptypes.h>
#include <pspge.h>
#include <psputils.h>

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>

#define BUF_WIDTH (512)
#define SCR_WIDTH (480)
#define SCR_HEIGHT (272)
#define PIXEL_SIZE (4) /* change this if you change to another screenmode */
#define FRAME_SIZE (BUF_WIDTH * SCR_HEIGHT * PIXEL_SIZE)
#define ZBUF_SIZE (BUF_WIDTH SCR_HEIGHT * 2) /* zbuffer seems to be 16-bit? */

#define	FRAME_BUFFER_WIDTH 		512
#define FRAME_BUFFER_SIZE		FRAME_BUFFER_WIDTH*SCR_HEIGHT*PIXEL_SIZE

#define	BUFFER_FORMAT		  GU_PSM_8888
#define SCEGU_SCR_WIDTH       480
#define SCEGU_SCR_HEIGHT      272
#define SCEGU_SCR_ASPECT      ((float)SCEGU_SCR_WIDTH / (float)SCEGU_SCR_HEIGHT)
#define SCEGU_SCR_OFFSETX     ((4096 - SCEGU_SCR_WIDTH) / 2)
#define SCEGU_SCR_OFFSETY     ((4096 - SCEGU_SCR_HEIGHT) / 2)

/* Frame buffer */
#define SCEGU_VRAM_TOP        0x00000000
#define SCEGU_VRAM_WIDTH      512
/* 16bit mode */
#define SCEGU_VRAM_BUFSIZE    (SCEGU_VRAM_WIDTH*SCEGU_SCR_HEIGHT*2)
#define SCEGU_VRAM_BP_0       (void *)(SCEGU_VRAM_TOP)
#define SCEGU_VRAM_BP_1       (void *)(SCEGU_VRAM_TOP+SCEGU_VRAM_BUFSIZE)
#define SCEGU_VRAM_BP_2       (void *)(SCEGU_VRAM_TOP+(SCEGU_VRAM_BUFSIZE*2))
/* 32bit mode */
#define SCEGU_VRAM_BUFSIZE32  (SCEGU_VRAM_WIDTH*SCEGU_SCR_HEIGHT*4)
#define SCEGU_VRAM_BP32_0     (void *)(SCEGU_VRAM_TOP)
#define SCEGU_VRAM_BP32_1     (void *)(SCEGU_VRAM_TOP+SCEGU_VRAM_BUFSIZE32)
#define SCEGU_VRAM_BP32_2     (void *)(SCEGU_VRAM_TOP+(SCEGU_VRAM_BUFSIZE32*2))

namespace Aurora
{
	namespace Graphics
	{
		class RenderManager
		{
		public:

			enum FontColor
			{
				RED =	0xFF0000FF,
				YELLOW = 0xFFFF00FF,
				GREEN =	0xFF00FF00,
				BLUE =	0xFFFF0000,
				WHITE =	0xFFFFFFFF,
				LITEGRAY = 0xFFBFBFBF,
				GRAY =  0xFF7F7F7F,
				DARKGRAY = 0xFF3F3F3F,
				BLACK = 0xFF000000
			};

			float fovv;

			void Init();

			void InitDebugFont();
			void SetFontStyle(float size, unsigned int color, unsigned int shadowColor, unsigned int options);
			void SetFont(int type);
			void SetDefaultFont();
			int GetFontLanguage();

			void DebugPrint(int x,int y, const char *message, ...);

			// Width of `message` in pixels at whatever SetFontStyle last set. Overlay labels are
			// drawn centred, so anything that has to keep them on screen needs the real width rather
			// than an estimate. Returns 0 if no font is loaded.
			int GetTextWidth(const char *message);
			void Start();
			void CleanBuffers();
			void DrawCube(float x, float y, float z);


			void StartFrame(float a, float b, float c);
			// Submits the frame's list and returns at once; the GE draws it while the game runs the
			// next update. FinishPendingFrame (called by StartFrame, StartDialog, Start and the
			// screenshot) waits for the GE, runs the frame-retired hook, waits for vblank and swaps.
			void EndFrame();
			void FinishPendingFrame();
			// Waits for the GE only, without the vblank or swap. For code that must release memory
			// the in-flight list might still read and cannot defer it any longer.
			void WaitForGe();
			// Runs inside FinishPendingFrame right after the GE is known idle, before the vblank wait:
			// the place to free anything the last frame's list referred to.
			void SetFrameRetiredHook(void (*hook)());

			//dialogs rendering
			void StartDialog();
			void EndDialog();

			void UseVerticalSync(bool Enabled);
			void SetClearColor(float r,float g,float b,float a);

			void SetOrtho(float left, float right, float bottom, float top, float zNear, float zFar);
			void SetOrtho2(float left, float right, float bottom, float top, float zNear, float zFar);
			void SetPerspective(float _fov,float _aspect,float _znear,float _zfar);
			void LookAt();

			void DrawToTexture(Image* offscreenTexture );
			void SetRTT();

			void Draw(ObjModel *model);

			void SetActiveCamera(Camera *camera);
			void UpdateFrustumMatrix();

			// World rendering is done relative to an origin near the camera so 32-bit
			// float math stays precise far from 0,0 (large world coords made near
			// geometry shimmer while turning). The model matrix starts as
			// translate(-origin); anything that reloads GU_MODEL for world-space
			// geometry must call LoadWorldModelMatrix() instead of sceGumLoadIdentity().
			void LoadWorldModelMatrix();
			ScePspFVector3 worldOrigin;

			void SetClearColour(unsigned int color);

			void TakeScreenshot(const char* filename);
			void TakeNextScreenshot();
			// The frame EndFrame just submitted, scaled into RGB565. Call after EndFrame and
			// before the next Start: the draw buffer still holds that frame, and this does not swap.
			bool ReadThumbnail(unsigned short* dst, int w, int h);

			int GetCpuUsage() {return g_cpu_load;}
			int GetGpuUsage() {return g_gpu_load;}
			void CollectPerformance(bool state){performanceCounter = state; }
			// The last FinishPendingFrame's two waits, in microseconds: sceGuSync (what was left of
			// the GE's list once the update that ran alongside it was over) and
			// sceDisplayWaitVblankStart.
			unsigned int lastGeWaitUs;
			unsigned int lastVblankUs;


			static RenderManager * InstancePtr();
			int defaultFontType;

			Camera *mCam;

			protected:

			static RenderManager m_RenderManager;



		private:
			unsigned int cleanColor;

            void* _fbp0;
			void* _fbp1;
			void* _zbp;
			void* _frameBuffer;

			char list[0x20000] __attribute__((aligned(64)));//__attribute__((aligned(16))) list[262144]
			int listNum;

			bool mVerticalSync;

			ScePspFMatrix4 proj;
			ScePspFMatrix4 view;
			ScePspFMatrix4 projection_view_matrix;

			//debug font
			intraFont* debugFont;
			intraFont* numFont;
			intraFont* engFont;
			intraFont* rusFont;
			float fontVerticalShift;
			int fontType;

			float fov,aspect,znear,zfar;

			int screenNumber;

			void SetupCameraMatrices(bool flushMatrix);

		private:

			//cpu and gpu timing
			int g_vbl_count;	// previous vblank count
			int g_vbl_step;		// previous vblank step
			int g_vbl_time;		// previous vblank time
			int g_cpu_load;		// current cpu load
			int g_gpu_load;		// current gpu load
			int g_frame_count;
			bool performanceCounter;

			bool framePending;
			unsigned int frameSubmitTime;
			void (*frameRetiredHook)();

			// Matches sceGuDrawBuffer after Init (BP32_0). Flipped on every sceGuSwapBuffers so
			// TakeScreenshot can copy the buffer that was just drawn, not the stale display one.
			bool drawBufferIs0;

		};
	}

}

#endif
