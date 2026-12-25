#ifndef MENU_CHROME_H_
#define MENU_CHROME_H_

#include <Aurora/Graphics/RenderManager.h>
#include <Aurora/Graphics/Sprite.h>

// Shared title/submenu chrome.
//
// TWO RULES, and every screen below obeys them:
//
// 1. ONE COLUMN. kColX/kColW is the single content column. Rows, plates, the header
//    and the footer button all take their left/right edges from it. The old code let
//    each screen invent its own rects -- Achievements had 324-wide rows and a 190-wide
//    Done button, both "centred" on 240 -- so nothing lined up with anything. If a
//    screen needs a narrower element it nests inside the column, it does not recentre.
//
// 2. NO RUNTIME SCALING OF CHROME. Widgets come from title/lce_widgets.png at their
//    native pixel size and are drawn as nine-patches: the 5px corners are fixed and
//    the middle stretches. A 360-wide button therefore has exactly the same 1px bevel
//    as a 120-wide one, and nothing is ever resampled. (The old buttons were a 200x20
//    PS3 image shrunk to 95x12 and then drawn at Scale(2,2) -- two resamples, so the
//    bevel was gone before it reached the screen.)
namespace MenuChrome
{
	// The content column. 480x272 screen -> 120px of margin, 20px each side of the frame.
	static const float kColX = 60.0f;
	static const float kColW = 360.0f;
	static const float kColCX = kColX + kColW * 0.5f;

	// Vertical rhythm, also shared. Rows start under the header and the footer button
	// sits on the same column, so a screen is never "a list plus a stray button".
	static const float kHeaderY = 12.0f;
	static const float kHeaderH = 24.0f;
	static const float kRowTop = 42.0f;
	static const float kRowH = 26.0f;
	static const float kRowStep = 28.0f;
	static const float kFooterY = 232.0f;
	static const float kFooterH = 26.0f;

	static const float kDefaultScrim = 0.28f;

	// Cells of title/lce_widgets.png, in the order tools/make-lce-widgets.py writes them.
	enum Patch
	{
		BtnGray = 0,   // idle button / option row
		BtnBlue,       // focused button / focused row
		BtnDim,        // secondary button
		BtnOff,        // disabled
		PanelDark,     // body plate over the panorama
		PanelBlue,     // focused plate
		PanelGray,     // neutral plate
		PanelLight,    // light LCE plate (dark text goes on this)
		Window,        // LCE dialog: 1px black, 2px white, light face
		Header,        // title band
		SliderTrack,   // recessed slider groove
		ScrollTrack,   // recessed scroll groove
		ScrollThumb,
		RowDark,       // unfocused list row
		Knob,          // slider handle (single, not stretched)
		Slot,          // recessed item/skin slot
		Check,         // single
		ArrowUp,
		ArrowDown,
		ArrowLeft,
		ArrowRight,
		TabIdle,
		TabSel,
		Divider,
		Dot,
		Shade,
		PatchCount
	};

	float& PanoramaYaw();

	void DrawPanorama(Aurora::Graphics::Sprite* dirtFallback, float& panoramaYaw,
		Aurora::Graphics::RenderManager* render);

	void DrawScrim(float alpha = kDefaultScrim);

	// Panorama + scrim only. Page chrome is each screen's job.
	void BeginSubmenu(Aurora::Graphics::Sprite* dirtFallback, float& panoramaYaw,
		Aurora::Graphics::RenderManager* render, float scrimAlpha = kDefaultScrim);

	// Nine-patch from a top-left rect. The one primitive everything else is built on.
	void DrawPatch(Patch kind, float x, float y, float w, float h);

	// Nine-patch centred on a point, for sprite-style call sites.
	void DrawPatchCentered(Patch kind, float cx, float cy, float w, float h);

	// Drop the cached widget-sheet number. Call after anything that rebuilds
	// TextureManager's name list (a texture-pack switch), because a cached number then names a
	// different file and every button draws the wrong art.
	void InvalidateCaches();

	// LCE header band across the column with its title text drawn by the caller.
	void DrawHeader();

	// intraFont's DebugPrint takes the glyph BASELINE, not the top, and lifts the text by about
	// 24 * size pixels. Layout code reasons in tops (plate centre minus half the cap height), so
	// every call that wants a top routes through this instead of hand-fudging y. At the default
	// 0.5 size that is exactly the 12px the footers were sitting high by.
	static int BaselineFromTop(int top, float size = 0.5f)
	{
		return top + (int)(24.0f * size + 0.5f) - 1;
	}

	// Footer button spanning the column (this is what keeps Done aligned).
	void DrawFooter(bool focused);

	// One list row: Patch is chosen from focus; returns nothing, caller draws the text.
	void DrawRow(bool focused, float y, float h = kRowH);
	void DrawRowAt(bool focused, float x, float y, float w, float h);

	// Textured rect with normalised UVs, honouring the texture's power-of-two extent.
	// (Pixel-space UVs with texScale 1 sample one texel and stretch it -- that is the bug
	// that flattened the old panels and skin icons.)
	void DrawTexRect(int texture, float x, float y, float w, float h,
		float u0, float v0, float u1, float v1);

	// A cell of a texture-manager sheet, given in sheet pixels.
	void DrawTexCell(int texture, int cellX, int cellY, int cellW, int cellH,
		float x, float y, float w, float h);

	// Horizontal LCE slider: recessed groove, blue fill, pixel knob.
	void DrawSlider(float x, float y, float w, float h, int value, int maxValue, bool focused);

	// Width of the scrollbar track. Anything that has to centre a bar in a gutter between a
	// list and a window frame needs this rather than a second 6.0f of its own.
	static const float kScrollW = 6.0f;

	// x that centres a track of kScrollW inside [left, right], so the gap either side of the
	// scrollbar is equal instead of the track hugging one edge.
	static float CenteredScrollX(float left, float right)
	{
		return left + ((right - left) - kScrollW) * 0.5f;
	}

	// Vertical scrollbar sized from the list window.
	void DrawScrollbar(float x, float y, float h, int first, int visible, int total);

	// Untextured fills and lines, in the same 2D space as DrawPatch. For diagram chrome
	// (callout lines, backings behind sprites) that no nine-patch can express.
	void DrawSolidRect(float x, float y, float w, float h, unsigned int color);
	// One-pixel-thick line from (x0,y0) to (x1,y1), drawn as a quad so it is not at the
	// mercy of the GE's line rasteriser.
	void DrawLine(float x0, float y0, float x1, float y1, unsigned int color);

	// Draws a sprite centred on a point. Kept for the select-world pages, which still use
	// the old sprite buttons; those pages are outside this pass.
	void DrawListWell(Aurora::Graphics::Sprite* panelSprite, float cx = 240.0f, float cy = 116.0f);
}

#endif
