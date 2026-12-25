#ifndef WORLDTHUMB_H_
#define WORLDTHUMB_H_

// A small compressed snapshot shown on a world's row in the select screen.
// Save and exit hides the pause menu, draws one world frame, and WorldThumbGrabFrame
// copies that frame. The file sits beside the save: Save/world1.lms -> Save/world1.lmst.

// True while the play state is drawing the one clean frame a save will snapshot.
bool WorldThumbShooting();
void WorldThumbBeginShot();
// Call after EndFrame of that clean frame. Copies the draw buffer, not the pause menu
// still sitting on the display.
void WorldThumbGrabFrame();

// Drop the slot, so a new world cannot inherit the previous world's picture.
void WorldThumbClear();

// Write the slot next to this save. No file is written when nothing has been captured.
void WorldThumbSave(const char* lmsPath);

// Draw the snapshot for this save into the rectangle. False when the world has none yet.
bool WorldThumbDraw(const char* lmsPath, float x, float y, float w, float h);

// Forget pictures decoded for the list. Call when the save list is rebuilt.
void WorldThumbReleaseLoaded();

#endif
