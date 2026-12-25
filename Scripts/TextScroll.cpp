#include "TextScroll.h"

#include <pspgu.h>
#include <pspthreadman.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <string>

using namespace Aurora::Graphics;

namespace
{

// Scroll shape, in the units a reader perceives rather than milliseconds.
//
// The dwell is the whole trick: without it the label is always mid-scroll and you never get to
// read the beginning. Long enough to read a short label's start, short enough not to feel stuck.
const unsigned int kHoldMs   = 1100; // pause on the first characters
const unsigned int kSpeedPx  = 34;   // scroll speed, pixels per second

// Per call site. Small on purpose: ids are a handful per screen, not per frame.
const int kSlots = 48;

// The shadow is what keeps a label legible over both a light plate and the panorama, so it is
// fixed dark rather than a caller parameter -- every label in the game already wants this one.
const unsigned int kShadow = 0xFF1A1A1A;

struct Slot
{
	bool used;
	int  id;
	unsigned int hash;
	unsigned int startUs;
	int  offsetAtStart; // resumed phase, so a re-measured label does not jump back
};

Slot sSlots[kSlots];

unsigned int HashText(const char* text)
{
	// FNV-1a: cheap, and a collision only costs a restarted scroll.
	unsigned int h = 2166136261u;
	for(const unsigned char* p = (const unsigned char*)text; *p != 0; p++)
	{
		h ^= (unsigned int)(*p);
		h *= 16777619u;
	}
	return h;
}

// Microseconds since boot. Each label samples this itself; the sample is a couple of instructions,
// and a shared value would need a reset hook nobody would remember to call.
unsigned int NowUs()
{
	return (unsigned int)sceKernelGetSystemTimeLow();
}

Slot* FindSlot(int id)
{
	Slot* freeSlot = NULL;
	for(int i = 0; i < kSlots; i++)
	{
		if(sSlots[i].used && sSlots[i].id == id)
			return &sSlots[i];
		if(!sSlots[i].used && freeSlot == NULL)
			freeSlot = &sSlots[i];
	}
	if(freeSlot != NULL)
	{
		freeSlot->used = true;
		freeSlot->id = id;
		freeSlot->hash = 0;
		freeSlot->startUs = 0;
		freeSlot->offsetAtStart = 0;
		return freeSlot;
	}
	// Full: evict slot 0. Never happens with the ids the game uses; still, never crash over it.
	sSlots[0].id = id;
	sSlots[0].hash = 0;
	sSlots[0].startUs = 0;
	sSlots[0].offsetAtStart = 0;
	return &sSlots[0];
}

// Offset in pixels for a label `overflow` pixels too wide, `elapsedMs` into its cycle.
//
// Ping-pong with a dwell at both ends: hold at the start, travel to the end, hold there, travel
// back. One cycle therefore shows you the beginning and the end, which is the whole point.
int ScrollOffset(int overflow, unsigned int elapsedMs)
{
	if(overflow <= 0)
		return 0;

	unsigned int travelMs = (unsigned int)((overflow * 1000u) / kSpeedPx);
	if(travelMs < 1u)
		travelMs = 1u;

	const unsigned int cycle = 2u * (kHoldMs + travelMs);
	unsigned int t = elapsedMs % cycle;

	if(t < kHoldMs)
		return 0;
	t -= kHoldMs;
	if(t < travelMs)
		return (int)(((unsigned int)overflow * t) / travelMs);
	t -= travelMs;
	if(t < kHoldMs)
		return overflow;
	t -= kHoldMs;
	if(t < travelMs)
		return overflow - (int)(((unsigned int)overflow * t) / travelMs);
	return 0;
}

// Longest prefix of `text` that, followed by "...", still fits inside `maxW` at the renderer's
// current font style. Used for the rows around a focused one: a list where every line scrolled
// would be a list you cannot skim, so only the selected row animates and the rest end in an
// ellipsis exactly where the box does.
//
// The search is over character count, so a cut never lands inside a UTF-8 sequence: the prefix is
// walked back while its last byte is a continuation byte.
std::string Ellipsize(RenderManager* render, int maxW, const char* text)
{
	std::string src = (text != NULL) ? text : "";
	if(maxW <= 0 || src.empty())
		return src;

	if(render->GetTextWidth(src.c_str()) <= maxW)
		return src;

	// Reserve the marker first; the loop then finds how much text fits beside it.
	const std::string marker = "...";
	const int markerW = render->GetTextWidth(marker.c_str());
	if(markerW > maxW)
		return std::string();

	std::string tail = marker;
	int lo = 0;
	int hi = (int)src.size();
	int best = 0;

	while(lo <= hi)
	{
		const int mid = (lo + hi) / 2;
		tail.assign(src, 0, (size_t)mid);
		tail += marker;
		if(render->GetTextWidth(tail.c_str()) <= maxW)
		{
			best = mid;
			lo = mid + 1;
		}
		else
		{
			hi = mid - 1;
		}
	}

	while(best > 0 && ((unsigned char)src[(size_t)best] & 0xC0) == 0x80)
		best--;

	std::string out = src.substr(0, (size_t)best);
	out += marker;
	return out;
}


// the width, so every clip box reached from its left edge to twice that distance: a label in a
// 330px box ending at x=424 was clipped at x+424, i.e. past the screen. The GE dutifully clipped
// to something wide enough that nothing was ever clipped, and long labels ran out of their window
// while the code that set the box looked correct. The rect is also clamped to the screen here so a
// box that starts off-screen cannot produce a negative or oversized rectangle, which the GE would
// read as "clip everything" and silently erase the label instead of showing it clipped.
void SetClip(int x0, int y0, int x1, int y1)
{
	if(x0 < 0) x0 = 0;
	if(y0 < 0) y0 = 0;
	if(x1 > 480) x1 = 480;
	if(y1 > 272) y1 = 272;

	int w = x1 - x0;
	int h = y1 - y0;
	if(w < 0) w = 0;
	if(h < 0) h = 0;

	sceGuScissor(x0, y0, w, h);
}

void ResetClip()
{
	sceGuScissor(0, 0, 480, 272);
}

void DrawText(RenderManager* render, int id, int x, int y, int maxWidth, float size,
	unsigned int color, int align, const char* text, bool allowScroll = true)
{
	if(render == NULL || text == NULL || text[0] == 0)
		return;

	// GetTextWidth measures at whatever SetFontStyle last set, so the style must be applied first,
	// and the width is what every branch below is decided on.
	render->SetFontStyle(size, color, kShadow, 0x00000200);
	const int width = render->GetTextWidth(text);
	if(width <= 0)
		return;

	if(maxWidth <= 0 || width <= maxWidth)
	{
		// Fits: plain draw, honouring the requested alignment inside the box.
		int cx = x;
		if(align == TextScroll::kLeft)
			cx = x + width / 2;
		else if(align == TextScroll::kCenter)
			cx = x + maxWidth / 2;
		else
			cx = x + maxWidth - width / 2;

		render->SetFontStyle(size, color, kShadow, 0x00000200);
		render->DebugPrint(cx, y, "%s", text);
		return;
	}

	if(!allowScroll)
	{
		// Clipped rather than scrolled: the box keeps what it can hold and the rest is cut off
		// at the box edge, which reads as "this label is too long for its plate" instead of as
		// an animation the reader has to wait out.
		int cx = x;
		if(align == TextScroll::kLeft)
			cx = x + width / 2;
		else if(align == TextScroll::kCenter)
			cx = x + maxWidth / 2;
		else
			cx = x + maxWidth - width / 2;

		SetClip(x, 0, x + maxWidth, 272);
		render->SetFontStyle(size, color, kShadow, 0x00000200);
		render->DebugPrint(cx, y, "%s", text);
		ResetClip();
		return;
	}

	// Overflows: scroll it. The phase belongs to the call site, and restarts when the string does.
	const unsigned int hash = HashText(text);
	Slot* slot = FindSlot(id);
	if(slot->hash != hash)
	{
		slot->hash = hash;
		slot->startUs = NowUs();
		slot->offsetAtStart = 0;
	}

	const unsigned int elapsedMs = (NowUs() - slot->startUs) / 1000u;
	const int overflow = width - maxWidth;
	const int offset = slot->offsetAtStart + ScrollOffset(overflow, elapsedMs);

	// Clip to the box, then draw the line shifted left by the offset. intraFont centre-aligns on
	// x, so the box's left edge plus half the full width minus the offset is where it goes.
	//
	// Only the horizontal extent is clipped: the box is what the label must stay inside left to
	// right. Clipping vertically too would shave descenders apart from the gutter for no gain,
	// since nothing here overflows up or down.
	SetClip(x, 0, x + maxWidth, 272);

	render->SetFontStyle(size, color, kShadow, 0x00000200);
	render->DebugPrint(x + width / 2 - offset, y, "%s", text);

	ResetClip();
}

} // namespace

namespace TextScroll
{

void Draw(RenderManager* render, int id, int x, int y, int maxWidth, float size,
	unsigned int color, Align align, const char* text)
{
	DrawText(render, id, x, y, maxWidth, size, color, (int)align, text);
}

void Drawf(RenderManager* render, int id, int x, int y, int maxWidth, float size,
	unsigned int color, Align align, const char* format, ...)
{
	char buffer[256];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);

	DrawText(render, id, x, y, maxWidth, size, color, (int)align, buffer);
}

void DrawStatic(RenderManager* render, int x, int y, int maxWidth, float size,
	unsigned int color, Align align, const char* text)
{
	// The id is unused: nothing here is remembered between frames.
	DrawText(render, 0, x, y, maxWidth, size, color, (int)align, text, false);
}

void DrawEllipsis(RenderManager* render, int x, int y, int maxWidth, float size,
	unsigned int color, Align align, const char* text)
{
	if(render == NULL || text == NULL || text[0] == 0)
		return;

	render->SetFontStyle(size, color, kShadow, 0x00000200);
	const int width = render->GetTextWidth(text);

	if(maxWidth <= 0 || width <= maxWidth)
	{
		// It fits: same plain draw the scrolling path uses, honouring the box and the alignment.
		int cx = x;
		if(align == kLeft)
			cx = x + width / 2;
		else if(align == kCenter)
			cx = x + maxWidth / 2;
		else
			cx = x + maxWidth - width / 2;

		render->DebugPrint(cx, y, "%s", text);
		return;
	}

	// Too long for its plate, and not the focused row, so it is cut rather than animated: what
	// the reader gets is the part of the name that fits plus "...", ending exactly on the box.
	const std::string cut = Ellipsize(render, maxWidth, text);
	const int cutW = render->GetTextWidth(cut.c_str());

	int cx = x;
	if(align == kLeft)
		cx = x + cutW / 2;
	else if(align == kCenter)
		cx = x + maxWidth / 2;
	else
		cx = x + maxWidth - cutW / 2;

	SetClip(x, 0, x + maxWidth, 272);
	render->SetFontStyle(size, color, kShadow, 0x00000200);
	render->DebugPrint(cx, y, "%s", cut.c_str());
	ResetClip();
}

void Forget(int id)
{
	for(int i = 0; i < kSlots; i++)
	{
		if(sSlots[i].used && sSlots[i].id == id)
		{
			sSlots[i].used = false;
			return;
		}
	}
}

void ForgetAll()
{
	for(int i = 0; i < kSlots; i++)
		sSlots[i].used = false;
}

bool Overflows(RenderManager* render, float size, int maxWidth, const char* text)
{
	if(render == NULL || text == NULL || text[0] == 0 || maxWidth <= 0)
		return false;
	render->SetFontStyle(size, 0xFFFFFFFF, kShadow, 0x00000200);
	return render->GetTextWidth(text) > maxWidth;
}

} // namespace TextScroll
