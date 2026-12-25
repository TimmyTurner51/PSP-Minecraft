#include "MenuChrome.h"
#include "TextureHelper.h"
#include "DebugConfig.h"

#include <Aurora/Graphics/TextureManager.h>
#include <Aurora/Graphics/Sprite.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

using namespace Aurora::Graphics;

namespace
{

int gWidgetsTex = -1;
bool gWidgetsTried = false;
float gPanoramaYaw = 0.0f;

// Cell geometry of title/lce_widgets.png, mirrored from tools/make-lce-widgets.py.
const int kCell = 16;
const int kCols = 8;
// Nine-patch corner. Fixed so the bevel is always one pixel of the source.
const int kCorner = 5;

struct TexVert
{
	float u, v;
	float x, y, z;
};

// Flush a clean 2D ortho projection to the GE, with the two states that silently eat menu art.
//
// This engine's working 2D path is the one Sprite uses: an ortho projection pushed to the GE,
// then vertices declared with GU_TRANSFORM_3D so the GE multiplies them by it. GU_TRANSFORM_2D
// -- which skips the matrix -- does NOT survive this build for textured draws or for
// GU_TRIANGLES: the quads never reach the screen at all, which is why the menus showed their
// text (intraFont sets up its own matrices) but no panels, windows or button art.
//
// The depth test and cull face are the other half of that failure. DrawPanoramaCube leaves both
// ENABLED, so a menu quad drawn at z=0 (the far plane) fails GU_LESS against the panorama's own
// depth, and its clockwise winding is back-face culled because Sprite's strips are the other
// way round. Either one alone is enough to make a correct quad invisible.
void FlushOrtho2D()
{
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumOrtho(0, 480, 272, 0, -30, 30);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumUpdateMatrix();
}

int Widgets()
{
	if(gWidgetsTried)
		return gWidgetsTex;
	gWidgetsTried = true;
	const int tex = TextureHelper::Instance()->GetTexture(TextureHelper::LceWidgets);
	// One line, once: if the widget sheet is missing every menu draws its text and nothing else,
	// which is indistinguishable from "the layout code did not run" in a screenshot.
	MC_DEBUG_LOG("lce_widgets: texture %d, data %s", tex,
		TextureManager::Instance()->TextureDataLoaded(tex) ? "resident" : "MISSING");
	if(tex < 0 || !TextureManager::Instance()->TextureDataLoaded(tex))
		return (gWidgetsTex = -1);
	gWidgetsTex = tex;
	return gWidgetsTex;
}

Image* WidgetsImage()
{
	const int tex = Widgets();
	if(tex < 0)
		return NULL;
	Image* img = TextureManager::Instance()->Images[tex];
	if(img == NULL || img->ImageData == NULL)
		return NULL;
	return img;
}

// Bind a texture-manager sheet for unlit 2D drawing, with NEAREST filtering: every widget
// here is 1:1 pixel art, so linear filtering would soften the bevels we just made crisp.
void BindSheet(Image* sheet, bool nearest)
{
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(sheet->ColorMode, 0, 0, sheet->Swizzle);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
	sceGuTexFilter(nearest ? GU_NEAREST : GU_LINEAR, nearest ? GU_NEAREST : GU_LINEAR);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	sceGuTexImage(0, sheet->power2Width, sheet->power2Height, sheet->power2Width, sheet->ImageData);
}

void DrawTiledDirt(Sprite* backSprite)
{
	if(backSprite == NULL)
		return;
	for(int x = 0; x < 8; x++)
	{
		for(int y = 0; y < 5; y++)
		{
			backSprite->SetPosition(x * 64, y * 64);
			backSprite->Draw();
		}
	}
}

struct PanoVert
{
	float u, v;
	float x, y, z;
};

void DrawPanoFaceGrid(const float* corners, int div)
{
	const float* c = corners;
	const float ax = c[0], ay = c[1], az = c[2];
	const float bx = c[3], by = c[4], bz = c[5];
	const float dx = c[9], dy = c[10], dz = c[11];
	const float abx = bx - ax, aby = by - ay, abz = bz - az;
	const float adx = dx - ax, ady = dy - ay, adz = dz - az;
	const float step = 1.0f / (float)div;
	const int vertsPerCell = 6;
	const int total = div * div * vertsPerCell;
	PanoVert* v = (PanoVert*)sceGuGetMemory(total * sizeof(PanoVert));
	if(v == NULL)
		return;
	int n = 0;
	for(int j = 0; j < div; j++)
	{
		const float v0 = (float)j * step;
		const float v1 = (float)(j + 1) * step;
		for(int i = 0; i < div; i++)
		{
			const float u0 = (float)i * step;
			const float u1 = (float)(i + 1) * step;
			const float x00 = ax + abx * u0 + adx * v0;
			const float y00 = ay + aby * u0 + ady * v0;
			const float z00 = az + abz * u0 + adz * v0;
			const float x10 = ax + abx * u1 + adx * v0;
			const float y10 = ay + aby * u1 + ady * v0;
			const float z10 = az + abz * u1 + adz * v0;
			const float x11 = ax + abx * u1 + adx * v1;
			const float y11 = ay + aby * u1 + ady * v1;
			const float z11 = az + abz * u1 + adz * v1;
			const float x01 = ax + abx * u0 + adx * v1;
			const float y01 = ay + aby * u0 + ady * v1;
			const float z01 = az + abz * u0 + adz * v1;
			v[n].u = u0; v[n].v = v0; v[n].x = x00; v[n].y = y00; v[n].z = z00; n++;
			v[n].u = u1; v[n].v = v0; v[n].x = x10; v[n].y = y10; v[n].z = z10; n++;
			v[n].u = u1; v[n].v = v1; v[n].x = x11; v[n].y = y11; v[n].z = z11; n++;
			v[n].u = u0; v[n].v = v0; v[n].x = x00; v[n].y = y00; v[n].z = z00; n++;
			v[n].u = u1; v[n].v = v1; v[n].x = x11; v[n].y = y11; v[n].z = z11; n++;
			v[n].u = u0; v[n].v = v1; v[n].x = x01; v[n].y = y01; v[n].z = z01; n++;
		}
	}
	sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, n, 0, v);
}

void DrawPanoramaCube(float panoramaYaw, RenderManager* mRender)
{
	// The cube is drawn with nearly every state turned off, and the title screen is not the last thing
	// to draw: a world pushed from this menu inherits whatever is left set. So every flag this function
	// touches is recorded first and put back exactly as it was found, instead of being assumed back to
	// some default. CLIP_PLANES is the state that mattered: it is enabled once in RenderManager::Init
	// and never established again anywhere in the game, so turning it off here left it off for the
	// whole session.
	const int stFog   = sceGuGetStatus(GU_FOG);
	const int stClip  = sceGuGetStatus(GU_CLIP_PLANES);
	const int stAlpha = sceGuGetStatus(GU_ALPHA_TEST);
	const int stDepth = sceGuGetStatus(GU_DEPTH_TEST);
	const int stBlend = sceGuGetStatus(GU_BLEND);
	const int stCull  = sceGuGetStatus(GU_CULL_FACE);
	const int stLight = sceGuGetStatus(GU_LIGHTING);
	const int stTex   = sceGuGetStatus(GU_TEXTURE_2D);

	sceGuDisable(GU_FOG);
	sceGuDisable(GU_CLIP_PLANES);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(1);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_CULL_FACE);
	sceGuShadeModel(GU_SMOOTH);
	sceGuColor(GU_COLOR(0.54f, 0.67f, 1.0f, 1.0f));
	FlushOrtho2D();
	{
		struct FillVert { float x, y, z; };
		FillVert* q = (FillVert*)sceGuGetMemory(6 * sizeof(FillVert));
		q[0].x = 0;   q[0].y = 0;   q[0].z = 0;
		q[1].x = 480; q[1].y = 0;   q[1].z = 0;
		q[2].x = 480; q[2].y = 272; q[2].z = 0;
		q[3].x = 0;   q[3].y = 0;   q[3].z = 0;
		q[4].x = 480; q[4].y = 272; q[4].z = 0;
		q[5].x = 0;   q[5].y = 272; q[5].z = 0;
		sceGuDrawArray(GU_TRIANGLES, GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, q);
	}

	sceGuEnable(GU_TEXTURE_2D);
	sceGuColor(0xFFFFFFFF);
	TextureManager::Instance()->InvalidateCurrentTexture();
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);

	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(85.0f, 1.0f, 0.05f, 10.0f);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumRotateX(-0.28f);
	sceGumRotateY(panoramaYaw);
	sceGumUpdateMatrix();

	const float kS = 1.05f;
	static const float kFaces[6][12] = {
		{ -kS,  kS, -kS,    kS,  kS, -kS,    kS, -kS, -kS,   -kS, -kS, -kS },
		{  kS,  kS, -kS,    kS,  kS,  kS,    kS, -kS,  kS,    kS, -kS, -kS },
		{  kS,  kS,  kS,   -kS,  kS,  kS,   -kS, -kS,  kS,    kS, -kS,  kS },
		{ -kS,  kS,  kS,   -kS,  kS, -kS,   -kS, -kS, -kS,   -kS, -kS,  kS },
		{ -kS,  kS,  kS,    kS,  kS,  kS,    kS,  kS, -kS,   -kS,  kS, -kS },
		{ -kS, -kS, -kS,    kS, -kS, -kS,    kS, -kS,  kS,   -kS, -kS,  kS },
	};

	for(int i = 0; i < 6; i++)
	{
		const int tex = TextureHelper::Instance()->GetPanoramaFace(i);
		if(tex < 0 || !TextureManager::Instance()->TextureDataLoaded(tex))
			continue;
		TextureManager::Instance()->InvalidateCurrentTexture();
		TextureManager::Instance()->SetTexture(tex, GU_LINEAR, GU_LINEAR);
		sceGuTexWrap(GU_CLAMP, GU_CLAMP);
		sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
		sceGuTexFilter(GU_LINEAR, GU_LINEAR);
		DrawPanoFaceGrid(kFaces[i], 4);
	}

	sceGuDepthMask(0);
	// Put the flags back as they were found, not as "sane": see the note at the top of this function.
	if(stDepth) sceGuEnable(GU_DEPTH_TEST); else sceGuDisable(GU_DEPTH_TEST);
	if(stBlend) sceGuEnable(GU_BLEND);       else sceGuDisable(GU_BLEND);
	if(stCull)  sceGuEnable(GU_CULL_FACE);   else sceGuDisable(GU_CULL_FACE);
	if(stFog)   sceGuEnable(GU_FOG);         else sceGuDisable(GU_FOG);
	if(stClip)  sceGuEnable(GU_CLIP_PLANES); else sceGuDisable(GU_CLIP_PLANES);
	if(stAlpha) sceGuEnable(GU_ALPHA_TEST);  else sceGuDisable(GU_ALPHA_TEST);
	if(stLight) sceGuEnable(GU_LIGHTING);    else sceGuDisable(GU_LIGHTING);
	if(stTex)   sceGuEnable(GU_TEXTURE_2D);  else sceGuDisable(GU_TEXTURE_2D);

	// Back to flat 2D for the menu chrome, and flush it: the GE still has the perspective matrix
	// and a sceGuDrawArray quad would be rasterised against it.
	FlushOrtho2D();
	TextureManager::Instance()->InvalidateCurrentTexture();
	sceGuColor(GU_COLOR(1, 1, 1, 1));
}

} // namespace

// The widget-sheet number cached above is kept for the whole session, and a texture number is only
// valid for the name list it was found in. Switching packs clears that list and rebuilds it, so a
// cached number can end up naming a different file -- which is how every nine-patch button on the
// menu started drawing the player's skin after a pack switch. Whatever rebuilds the list has to
// call this, or the chrome keeps drawing from whatever now occupies the old slot.
void MenuChrome::InvalidateCaches()
{
	gWidgetsTried = false;
	gWidgetsTex = -1;
}

float& MenuChrome::PanoramaYaw()
{
	return gPanoramaYaw;
}

void MenuChrome::DrawPanorama(Sprite* dirtFallback, float& panoramaYaw, RenderManager* render)
{
	// Always advance the shared angle. Local member vars (especially StateOptions::Init
	// zeroing its copy) must not snap the cubemap back to the start face.
	gPanoramaYaw += 0.0015f;
	if(gPanoramaYaw > 6.2831853f)
		gPanoramaYaw -= 6.2831853f;
	panoramaYaw = gPanoramaYaw;

	if(TextureHelper::Instance()->PanoramaCubeReady())
		DrawPanoramaCube(gPanoramaYaw, render);
	else
		DrawTiledDirt(dirtFallback);

	// Sprites after the cube expect 2D ortho, modulate-ready white, and blend on.
	TextureManager::Instance()->InvalidateCurrentTexture();
	sceGuEnable(GU_TEXTURE_2D);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuColor(GU_COLOR(1, 1, 1, 1));
}

void MenuChrome::DrawScrim(float alpha)
{
	if(alpha <= 0.0f)
		return;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuColor(GU_COLOR(0, 0, 0, alpha));
	FlushOrtho2D();
	struct FillVert { float x, y, z; };
	FillVert* q = (FillVert*)sceGuGetMemory(6 * sizeof(FillVert));
	if(q == NULL)
		return;
	q[0].x = 0;   q[0].y = 0;   q[0].z = 0;
	q[1].x = 480; q[1].y = 0;   q[1].z = 0;
	q[2].x = 480; q[2].y = 272; q[2].z = 0;
	q[3].x = 0;   q[3].y = 0;   q[3].z = 0;
	q[4].x = 480; q[4].y = 272; q[4].z = 0;
	q[5].x = 0;   q[5].y = 272; q[5].z = 0;
	sceGuDrawArray(GU_TRIANGLES, GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, q);
	sceGuColor(GU_COLOR(1, 1, 1, 1));
	sceGuEnable(GU_TEXTURE_2D);
}

void MenuChrome::BeginSubmenu(Sprite* dirtFallback, float& panoramaYaw, RenderManager* render,
	float scrimAlpha)
{
	sceGuDisable(GU_DEPTH_TEST);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuColor(GU_COLOR(1, 1, 1, 1.0f));
	DrawPanorama(dirtFallback, panoramaYaw, render);
	DrawScrim(scrimAlpha);
}

// ---------------------------------------------------------------------------
// Nine-patch
//
// The destination is split into three bands on each axis. The outer bands take the
// fixed kCorner strip of the source and the middle band takes the source's uniform
// middle, so the bevel is copied verbatim and only flat area is stretched. Degenerate
// bands (a rect narrower than two corners) collapse instead of producing zero-area
// quads, which the GE would otherwise still rasterise as a seam.
// ---------------------------------------------------------------------------
void MenuChrome::DrawPatch(Patch kind, float x, float y, float w, float h)
{
	Image* sheet = WidgetsImage();
	if(sheet == NULL || w <= 0.0f || h <= 0.0f)
		return;
	if(kind < 0 || kind >= PatchCount)
		return;

	const float sx = (float)(((int)kind % kCols) * kCell);
	const float sy = (float)(((int)kind / kCols) * kCell);
	const float iw = (float)sheet->power2Width;
	const float ih = (float)sheet->power2Height;

	float c = (float)kCorner;
	if(c * 2.0f > w)
		c = w * 0.5f;
	if(c * 2.0f > h)
		c = h * 0.5f;
	if(c <= 0.0f)
		return;

	const float srcX[4] = { sx, sx + (float)kCorner, sx + (float)(kCell - kCorner), sx + (float)kCell };
	const float srcY[4] = { sy, sy + (float)kCorner, sy + (float)(kCell - kCorner), sy + (float)kCell };
	const float dstX[4] = { x, x + c, x + w - c, x + w };
	const float dstY[4] = { y, y + c, y + h - c, y + h };

	// Four source corners stay pixel-identical even when the rect is smaller than 2*corner,
	// hence the separate src bands above vs the clamped dst bands below.
	TexVert* v = (TexVert*)sceGuGetMemory(9 * 6 * sizeof(TexVert));
	if(v == NULL)
		return;

	BindSheet(sheet, true);
	FlushOrtho2D();

	int n = 0;
	for(int row = 0; row < 3; row++)
	{
		const float dy0 = dstY[row];
		const float dy1 = dstY[row + 1];
		if(dy1 - dy0 <= 0.0f)
			continue;
		for(int col = 0; col < 3; col++)
		{
			const float dx0 = dstX[col];
			const float dx1 = dstX[col + 1];
			if(dx1 - dx0 <= 0.0f)
				continue;

			// A collapsed destination band must still sample the correct slice of the
			// source, so the source band is chosen from the same index.
			const float su0 = srcX[col] / iw;
			const float su1 = srcX[col + 1] / iw;
			const float sv0 = srcY[row] / ih;
			const float sv1 = srcY[row + 1] / ih;

			v[n].u = su0; v[n].v = sv0; v[n].x = dx0; v[n].y = dy0; v[n].z = 0; n++;
			v[n].u = su1; v[n].v = sv0; v[n].x = dx1; v[n].y = dy0; v[n].z = 0; n++;
			v[n].u = su1; v[n].v = sv1; v[n].x = dx1; v[n].y = dy1; v[n].z = 0; n++;
			v[n].u = su0; v[n].v = sv0; v[n].x = dx0; v[n].y = dy0; v[n].z = 0; n++;
			v[n].u = su1; v[n].v = sv1; v[n].x = dx1; v[n].y = dy1; v[n].z = 0; n++;
			v[n].u = su0; v[n].v = sv1; v[n].x = dx0; v[n].y = dy1; v[n].z = 0; n++;
		}
	}

	if(n > 0)
	{
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		sceGuColor(GU_COLOR(1, 1, 1, 1));
		sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, n, 0, v);
	}
	TextureManager::Instance()->InvalidateCurrentTexture();
}

void MenuChrome::DrawPatchCentered(Patch kind, float cx, float cy, float w, float h)
{
	DrawPatch(kind, cx - w * 0.5f, cy - h * 0.5f, w, h);
}

void MenuChrome::DrawHeader()
{
	DrawPatch(Header, kColX, kHeaderY, kColW, kHeaderH);
}

void MenuChrome::DrawFooter(bool focused)
{
	DrawPatch(focused ? BtnBlue : BtnGray, kColX, kFooterY, kColW, kFooterH);
}

void MenuChrome::DrawRow(bool focused, float y, float h)
{
	DrawRowAt(focused, kColX, y, kColW, h);
}

void MenuChrome::DrawRowAt(bool focused, float x, float y, float w, float h)
{
	DrawPatch(focused ? BtnBlue : BtnGray, x, y, w, h);
}

void MenuChrome::DrawTexRect(int texture, float x, float y, float w, float h,
	float u0, float v0, float u1, float v1)
{
	TextureManager* tm = TextureManager::Instance();
	if(texture < 0 || texture >= (int)tm->Images.size())
		return;
	Image* sheet = tm->Images[texture];
	if(sheet == NULL || sheet->ImageData == NULL)
		return;

	// UVs arrive normalised over the LOGICAL texture; the GE samples the power-of-two
	// allocation, so they must be scaled by the padded extent, which is what nested
	// sprites do above. Guard against a caller handing in pixel coordinates.
	const float iw = (float)sheet->power2Width;
	const float ih = (float)sheet->power2Height;
	if(u1 > 1.0001f || v1 > 1.0001f)
	{
		u0 /= iw; u1 /= iw;
		v0 /= ih; v1 /= ih;
	}

	BindSheet(sheet, true);
	FlushOrtho2D();
	TexVert* v = (TexVert*)sceGuGetMemory(6 * sizeof(TexVert));
	if(v == NULL)
		return;
	v[0].u = u0; v[0].v = v0; v[0].x = x;     v[0].y = y;     v[0].z = 0;
	v[1].u = u1; v[1].v = v0; v[1].x = x + w; v[1].y = y;     v[1].z = 0;
	v[2].u = u1; v[2].v = v1; v[2].x = x + w; v[2].y = y + h; v[2].z = 0;
	v[3].u = u0; v[3].v = v0; v[3].x = x;     v[3].y = y;     v[3].z = 0;
	v[4].u = u1; v[4].v = v1; v[4].x = x + w; v[4].y = y + h; v[4].z = 0;
	v[5].u = u0; v[5].v = v1; v[5].x = x;     v[5].y = y + h; v[5].z = 0;
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuColor(GU_COLOR(1, 1, 1, 1));
	sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, v);
	TextureManager::Instance()->InvalidateCurrentTexture();
}

void MenuChrome::DrawTexCell(int texture, int cellX, int cellY, int cellW, int cellH,
	float x, float y, float w, float h)
{
	TextureManager* tm = TextureManager::Instance();
	if(texture < 0 || texture >= (int)tm->Images.size())
		return;
	Image* sheet = tm->Images[texture];
	if(sheet == NULL || sheet->ImageData == NULL)
		return;
	const float iw = (float)sheet->power2Width;
	const float ih = (float)sheet->power2Height;
	DrawTexRect(texture, x, y, w, h,
		(float)cellX / iw, (float)cellY / ih,
		(float)(cellX + cellW) / iw, (float)(cellY + cellH) / ih);
}

void MenuChrome::DrawSlider(float x, float y, float w, float h, int value, int maxValue, bool focused)
{
	if(maxValue <= 0)
		maxValue = 1;
	if(value < 0)
		value = 0;
	if(value > maxValue)
		value = maxValue;

	const float trackH = 10.0f;
	const float trackY = y + (h - trackH) * 0.5f;
	DrawPatch(SliderTrack, x, trackY, w, trackH);

	// Fill from the left in the LCE hover blue so the current value reads at a glance.
	const float knobW = 8.0f;
	const float span = w - knobW;
	const float frac = (float)value / (float)maxValue;
	const float knobX = x + span * frac;
	if(knobX > x + 1.0f)
		DrawPatch(focused ? BtnBlue : PanelBlue, x + 1.0f, trackY + 1.0f,
			knobX - x, trackH - 2.0f);

	DrawPatch(Knob, knobX, y, knobW, h);
}

void MenuChrome::DrawScrollbar(float x, float y, float h, int first, int visible, int total)
{
	if(total <= visible || h <= 0.0f)
		return;

	const float barW = kScrollW;
	DrawPatch(ScrollTrack, x, y, barW, h);

	float frac = (float)visible / (float)total;
	if(frac > 1.0f)
		frac = 1.0f;
	float thumbH = h * frac;
	if(thumbH < 12.0f)
		thumbH = 12.0f;
	float travel = h - thumbH;
	if(travel < 0.0f)
		travel = 0.0f;
	float t = 0.0f;
	if(total > visible)
		t = (float)first / (float)(total - visible);
	if(t < 0.0f)
		t = 0.0f;
	if(t > 1.0f)
		t = 1.0f;
	DrawPatch(ScrollThumb, x, y + travel * t, barW, thumbH);
}

void MenuChrome::DrawListWell(Sprite* panelSprite, float cx, float cy)
{
	if(panelSprite == NULL)
		return;
	panelSprite->SetPosition(cx, cy);
	panelSprite->Draw();
}

// Untextured 2D fills and lines.
//
// These go through the same ortho flush DrawPatch uses, because that is the only 2D path this
// build rasterises reliably: GU_TRANSFORM_2D quads never reach the screen, and the panorama
// leaves the depth test and culling on, either of which hides a correct quad. Both functions
// hand back GU_TEXTURE_2D enabled, so the next textured draw does not have to know.
void MenuChrome::DrawSolidRect(float x, float y, float w, float h, unsigned int color)
{
	if(w <= 0.0f || h <= 0.0f)
		return;

	struct FillVert { float x, y, z; };
	FillVert* q = (FillVert*)sceGuGetMemory(6 * sizeof(FillVert));
	if(q == NULL)
		return;

	sceGuDisable(GU_TEXTURE_2D);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	FlushOrtho2D();
	sceGuColor(color);

	const float x1 = x + w;
	const float y1 = y + h;
	q[0].x = x;  q[0].y = y;  q[0].z = 0;
	q[1].x = x1; q[1].y = y;  q[1].z = 0;
	q[2].x = x1; q[2].y = y1; q[2].z = 0;
	q[3].x = x;  q[3].y = y;  q[3].z = 0;
	q[4].x = x1; q[4].y = y1; q[4].z = 0;
	q[5].x = x;  q[5].y = y1; q[5].z = 0;
	sceGuDrawArray(GU_TRIANGLES, GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, q);

	sceGuColor(0xFFFFFFFF);
	sceGuEnable(GU_TEXTURE_2D);
}

void MenuChrome::DrawLine(float x0, float y0, float x1, float y1, unsigned int color)
{
	const float dx = x1 - x0;
	const float dy = y1 - y0;
	const float len = sqrtf(dx * dx + dy * dy);
	if(len < 0.0001f)
		return;

	// Half of the 1px width, offset along the segment's normal. A line thinner than this
	// would rasterise to a dotted seam; any thicker and a callout starts to read as a bar.
	const float nx = -dy / len * 0.5f;
	const float ny = dx / len * 0.5f;

	struct FillVert { float x, y, z; };
	FillVert* q = (FillVert*)sceGuGetMemory(6 * sizeof(FillVert));
	if(q == NULL)
		return;

	sceGuDisable(GU_TEXTURE_2D);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	FlushOrtho2D();
	sceGuColor(color);

	const float ax = x0 + nx, ay = y0 + ny;
	const float bx = x1 + nx, by = y1 + ny;
	const float cx = x1 - nx, cy2 = y1 - ny;
	const float ex = x0 - nx, ey = y0 - ny;

	q[0].x = ax; q[0].y = ay; q[0].z = 0;
	q[1].x = bx; q[1].y = by; q[1].z = 0;
	q[2].x = cx; q[2].y = cy2; q[2].z = 0;
	q[3].x = ax; q[3].y = ay; q[3].z = 0;
	q[4].x = cx; q[4].y = cy2; q[4].z = 0;
	q[5].x = ex; q[5].y = ey; q[5].z = 0;
	sceGuDrawArray(GU_TRIANGLES, GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, q);

	sceGuColor(0xFFFFFFFF);
	sceGuEnable(GU_TEXTURE_2D);
}
