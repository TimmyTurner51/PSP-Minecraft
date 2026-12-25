#ifndef TEXTSCROLL_H
#define TEXTSCROLL_H

// One-line text that never leaves its box.
//
// Labels are written by hand, so plenty of them are longer than the plate they sit in -- a skin
// name, a texture pack title, a memory-stick path, a server address. Drawing them plainly either
// runs them off the plate or, worse, off the screen. This draws the label where it fits and
// scrolls it inside its box where it does not, holding at each end so the start and the finish are
// both readable. Nothing is ever drawn outside the box: the text is clipped to it.
//
// Callable from anywhere (menus, HUD, dialogs), because it only needs a RenderManager.
//
// The scroll phase is remembered per call site, so several labels can scroll at once and none of
// them depends on another's state. Reuse the same id for the same label every frame; when the text
// at that id changes the scroll restarts from the beginning, which is what you want when a page
// loads a different file name.
//
// Coordinates follow RenderManager::DebugPrint: y is the glyph BASELINE, not the top. Use
// MenuChrome::BaselineFromTop if you are reasoning from a plate's top edge.

#include <Aurora/Graphics/RenderManager.h>

namespace TextScroll
{
	enum Align
	{
		kLeft,
		kCenter,
		kRight
	};

	// Draws `text` clipped to [x, x + maxWidth). x is the left edge of the box, y the baseline.
	// Pass maxWidth <= 0 to draw the text unclipped (no box to clip to).
	void Draw(Aurora::Graphics::RenderManager* render, int id, int x, int y, int maxWidth,
		float size, unsigned int color, Align align, const char* text);

	// printf form of Draw.
	void Drawf(Aurora::Graphics::RenderManager* render, int id, int x, int y, int maxWidth,
		float size, unsigned int color, Align align, const char* format, ...);

	// Same box and alignment, but never scrolls: text wider than the box is simply clipped.
	//
	// For labels that are meant to be read in a glance, and for text the caller has already
	// measured and wrapped to fit. A scrolling label makes the reader wait for the second half,
	// so it should be the exception (a name nobody could fit) rather than the rule.
	void DrawStatic(Aurora::Graphics::RenderManager* render, int x, int y, int maxWidth,
		float size, unsigned int color, Align align, const char* text);

	// Same box and alignment, but text wider than the box is cut at a character boundary and
	// finished with "...". Nothing moves, nothing waits, and the reader can still see that the
	// name continues -- which is what an unfocused row in a list wants.
	void DrawEllipsis(Aurora::Graphics::RenderManager* render, int x, int y, int maxWidth,
		float size, unsigned int color, Align align, const char* text);

	// Drops the remembered phase for one call site, so the next Draw starts at the beginning.
	// Call when leaving a screen; not required, since a changed string restarts anyway.
	void Forget(int id);

	// Drops every remembered phase. Cheap; any screen transition may call it.
	void ForgetAll();

	// True when `text` at that size is wider than maxWidth, i.e. when it will scroll. Lets a
	// caller skip drawing something that would only ever show its first few characters.
	bool Overflows(Aurora::Graphics::RenderManager* render, float size, int maxWidth, const char* text);
}

#endif
