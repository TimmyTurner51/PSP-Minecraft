#include "ButtonHints.h"

#include <Aurora/Graphics/TextureManager.h>
#include <pspgu.h>
#include <string.h>

#include "TextureHelper.h"

using namespace Aurora::Graphics;

namespace
{
	struct TexVert
	{
		float u, v, x, y, z;
	};

	struct ColVert
	{
		unsigned int color;
		float x, y, z;
	};

	void BindSheet(Image* sheet)
	{
		sceGuEnable(GU_TEXTURE_2D);
		sceGuTexMode(sheet->ColorMode, 0, 0, sheet->Swizzle);
		sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
		sceGuTexFilter(GU_NEAREST, GU_NEAREST);
		sceGuTexWrap(GU_CLAMP, GU_CLAMP);
		sceGuTexScale(1.0f, 1.0f);
		sceGuTexOffset(0.0f, 0.0f);
		sceGuTexImage(0, sheet->power2Width, sheet->power2Height, sheet->power2Width, sheet->ImageData);

		// The hint icons are drawn with GU_TRANSFORM_3D against 2D ortho, the same path Sprite
		// uses. GU_TRANSFORM_2D does not reach the screen for textured draws in this build, and
		// the previous pixel-space UVs sampled one texel because texScale is 1 here.
		sceGumMatrixMode(GU_PROJECTION);
		sceGumLoadIdentity();
		sceGumOrtho(0, 480, 272, 0, -30, 30);
		sceGumMatrixMode(GU_VIEW);
		sceGumLoadIdentity();
		sceGumMatrixMode(GU_MODEL);
		sceGumLoadIdentity();
		sceGumUpdateMatrix();
	}

	// 3x5 glyphs, 4 px advance. Rows top to bottom, '1' is ink.
	const char* Glyph(char c)
	{
		switch(c)
		{
			case 'A': return "010" "101" "111" "101" "101";
			case 'B': return "110" "101" "110" "101" "110";
			case 'C': return "011" "100" "100" "100" "011";
			case 'D': return "110" "101" "101" "101" "110";
			case 'E': return "111" "100" "110" "100" "111";
			case 'F': return "111" "100" "110" "100" "100";
			case 'G': return "011" "100" "101" "101" "011";
			case 'H': return "101" "101" "111" "101" "101";
			case 'I': return "111" "010" "010" "010" "111";
			case 'J': return "001" "001" "001" "101" "010";
			case 'K': return "101" "101" "110" "101" "101";
			case 'L': return "100" "100" "100" "100" "111";
			case 'M': return "101" "111" "101" "101" "101";
			case 'N': return "101" "111" "111" "101" "101";
			case 'O': return "010" "101" "101" "101" "010";
			case 'P': return "110" "101" "110" "100" "100";
			case 'Q': return "010" "101" "101" "010" "001";
			case 'R': return "110" "101" "110" "101" "101";
			case 'S': return "011" "100" "010" "001" "110";
			case 'T': return "111" "010" "010" "010" "010";
			case 'U': return "101" "101" "101" "101" "111";
			case 'V': return "101" "101" "101" "101" "010";
			case 'W': return "101" "101" "111" "111" "101";
			case 'X': return "101" "101" "010" "101" "101";
			case 'Y': return "101" "101" "010" "010" "010";
			case 'Z': return "111" "001" "010" "100" "111";
			case '0': return "010" "101" "101" "101" "010";
			case '1': return "010" "010" "010" "010" "010";
			case '2': return "110" "001" "010" "100" "111";
			case '3': return "110" "001" "010" "001" "110";
			case '4': return "101" "101" "111" "001" "001";
			case '5': return "111" "100" "110" "001" "110";
			case '6': return "011" "100" "110" "101" "010";
			case '7': return "111" "001" "001" "010" "010";
			case '8': return "010" "101" "010" "101" "010";
			case '9': return "010" "101" "011" "001" "110";
			case '+': return "000" "010" "111" "010" "000";
			case '-': return "000" "000" "111" "000" "000";
			case '>': return "100" "010" "001" "010" "100";
			case ':': return "000" "010" "000" "010" "000";
			case '.': return "000" "000" "000" "000" "010";
			case '/': return "001" "001" "010" "100" "100";
			default:  return "000" "000" "000" "000" "000";
		}
	}

	// Start/Select are pills with the word baked in (sheet row 2), sized to hug the
	// word: START 32, SELECT 36. The rest are 16.
	int IconWidth(int icon)
	{
		if(icon == ButtonHints::Start)
			return 32;
		if(icon == ButtonHints::Select)
			return 36;
		return 16;
	}

	int ItemWidth(const ButtonHints::Item& item)
	{
		// An unmapped binding (icon -1) takes no room: the label still shows.
		int w = 0;
		if(item.icon >= 0)
			w += IconWidth(item.icon);
		if(item.icon2 >= 0)
			w += (w > 0 ? 2 : 0) + IconWidth(item.icon2);
		if(item.text != NULL)
			w += (w > 0 ? 3 : 0) + ButtonHints::MicroTextWidth(item.text);
		return w;
	}

	float DrawItem(float x, float y, const ButtonHints::Item& item)
	{
		if(item.icon >= 0)
		{
			ButtonHints::DrawIcon(item.icon, x, y);
			x += IconWidth(item.icon);
		}
		if(item.icon2 >= 0)
		{
			if(item.icon >= 0)
				x += 2;
			ButtonHints::DrawIcon(item.icon2, x, y);
			x += IconWidth(item.icon2);
		}
		if(item.text != NULL)
		{
			if(item.icon >= 0 || item.icon2 >= 0)
				x += 3;
			ButtonHints::DrawMicroText(x, y + 6, item.text, GU_RGBA(238, 238, 240, 255));
			x += ButtonHints::MicroTextWidth(item.text);
		}
		return x;
	}
}

int ButtonHints::MicroTextWidth(const char* text)
{
	if(text == NULL)
		return 0;
	const int n = (int)strlen(text);
	return n > 0 ? n * 4 - 1 : 0;
}

void ButtonHints::DrawMicroText(float x, float y, const char* text, unsigned int color)
{
	if(text == NULL)
		return;
	// One GU_SPRITES pair per ink pixel, batched into a single draw.
	int pixels = 0;
	for(const char* c = text; *c != 0; c++)
	{
		const char* g = Glyph(*c >= 'a' && *c <= 'z' ? (char)(*c - 'a' + 'A') : *c);
		for(int i = 0; i < 15; i++)
			if(g[i] == '1')
				pixels++;
	}
	if(pixels == 0)
		return;
	ColVert* v = (ColVert*)sceGuGetMemory(2 * pixels * sizeof(ColVert));
	if(v == NULL)
		return;
	int n = 0;
	float cx = x;
	for(const char* c = text; *c != 0; c++)
	{
		const char* g = Glyph(*c >= 'a' && *c <= 'z' ? (char)(*c - 'a' + 'A') : *c);
		for(int gy = 0; gy < 5; gy++)
		{
			for(int gx = 0; gx < 3; gx++)
			{
				if(g[gy * 3 + gx] != '1')
					continue;
				v[n].color = color; v[n].x = cx + gx;     v[n].y = y + gy;     v[n].z = 0; n++;
				v[n].color = color; v[n].x = cx + gx + 1; v[n].y = y + gy + 1; v[n].z = 0; n++;
			}
		}
		cx += 4;
	}
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, v);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuEnable(GU_TEXTURE_2D);
}

int ButtonHints::IconForButton(int inputButton)
{
	switch(inputButton)
	{
		case 0: return Up;
		case 1: return Down;
		case 2: return Left;
		case 3: return Right;
		case 4: return Triangle;
		case 5: return Cross;
		case 6: return Square;
		case 7: return Circle;
		case 8: return L;
		case 9: return R;
		case 10: return Select;
		case 11: case 12: case 13: case 14: return Analog;
		case 15: return Start;
		default: return -1;
	}
}

void ButtonHints::DrawIcon(int icon, float x, float y)
{
	if(icon < 0 || icon >= IconCount)
		return;
	const int texture = TextureHelper::Instance()->GetTexture(TextureHelper::buttonIconsTexture);
	TextureManager* tm = TextureManager::Instance();
	if(texture < 0 || texture >= (int)tm->Images.size())
		return;
	Image* sheet = tm->Images[texture];
	if(sheet == NULL || sheet->ImageData == NULL)
		return;
	BindSheet(sheet);
	TexVert* v = (TexVert*)sceGuGetMemory(2 * sizeof(TexVert));
	if(v == NULL)
		return;
	// Start/Select live on the second row (START u=0 w=32, SELECT u=48 w=36, v=16).
	float u = (float)(icon * 16);
	float vcoord = 0;
	float w = 16;
	if(icon == Start || icon == Select)
	{
		u = (icon == Start) ? 0.0f : 48.0f;
		vcoord = 16.0f;
		w = (icon == Start) ? 32.0f : 36.0f;
	}
	// Sheet pixels -> normalised UVs. The GE samples the power-of-two allocation, and texScale
	// is 1, so handing it raw pixel coordinates clipped every icon down to a single texel.
	const float iw = (float)sheet->power2Width;
	const float ih = (float)sheet->power2Height;
	v[0].u = u / iw;          v[0].v = vcoord / ih;          v[0].x = x;     v[0].y = y;      v[0].z = 0;
	v[1].u = (u + w) / iw;    v[1].v = (vcoord + 16) / ih;   v[1].x = x + w; v[1].y = y + 16; v[1].z = 0;
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuDisable(GU_CULL_FACE);
	// Hints are screen furniture: without this the world (skybox first, then any
	// terrain crossing the corner) depth-tests over them while moving.
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, v);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuEnable(GU_CULL_FACE);
	sceGuDisable(GU_BLEND);
	TextureManager::Instance()->InvalidateCurrentTexture();
}

int ButtonHints::HintBarWidth(const Item* items, int count)
{
	int w = 16;
	for(int i = 0; i < count; i++)
	{
		w += ItemWidth(items[i]);
		if(i + 1 < count)
			w += (items[i + 1].icon == Plus || items[i].icon == Plus) ? 3 : 10;
	}
	return w;
}

void ButtonHints::DrawHintBar(float x, float y, const Item* items, int count)
{
	if(items == NULL || count <= 0)
		return;
	// No background or border: the icons carry a pale halo and the micro text is
	// drawn opaque, so the hints sit directly on whatever is behind them.
	float cx = x + 8;
	for(int i = 0; i < count; i++)
	{
		cx = DrawItem(cx, y + 4, items[i]);
		if(i + 1 < count)
			cx += (items[i + 1].icon == Plus || items[i].icon == Plus) ? 3 : 10;
	}
}

void ButtonHints::DrawHintColumn(float x, float y, const Item* items, int count)
{
	if(items == NULL || count <= 0)
		return;
	for(int i = 0; i < count; i++)
		DrawItem(x + 8, y + 6 + i * 22, items[i]);
}
