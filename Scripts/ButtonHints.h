#ifndef BUTTON_HINTS_H
#define BUTTON_HINTS_H

// PSP button prompt icons (title/buttons.png, variant B: real dark glossy hardware
// buttons with a 1 px pale halo) plus the 3x5 micro font that labels them.
// Sheet cells are 16x16 in this order, written by tools/make-psp-button-preview.py --write-sheet.
namespace ButtonHints
{
	enum Icon
	{
		Triangle = 0,
		Circle,
		Cross,
		Square,
		L,
		R,
		Dpad,
		Up,
		Down,
		Left,
		Right,
		Analog,
		Start,
		Select,
		Plus,
		IconCount
	};

	// One icon (optionally followed by a second, e.g. L then R) and its micro-text label.
	// text may be NULL for a bare icon in a combo such as Up + R.
	struct Item
	{
		int icon;
		int icon2;
		const char* text;
	};

	// Icon for an InputHelper button number (0 Up, 1 Down, 2 Left, 3 Right, 4 Triangle,
	// 5 Cross, 6 Square, 7 Circle, 8 L, 9 R, 10 Select, 11-14 analog directions, 15 Start).
	// -1 when the number names nothing drawable; callers must tolerate that.
	int IconForButton(int inputButton);

	int MicroTextWidth(const char* text);
	void DrawMicroText(float x, float y, const char* text, unsigned int color);
	void DrawIcon(int icon, float x, float y);

	int HintBarWidth(const Item* items, int count);
	// Icons + labels in a row with top-left at (x, y); no background is drawn.
	void DrawHintBar(float x, float y, const Item* items, int count);
	// The same items stacked vertically (trade screen side rail), top-left at (x, y).
	void DrawHintColumn(float x, float y, const Item* items, int count);
}

#endif
