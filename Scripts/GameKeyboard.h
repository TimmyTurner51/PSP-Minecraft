#pragma once
#include "CompactKeyboard.h"
namespace Aurora { namespace System { class SystemManager; } namespace Graphics { class RenderManager; } }

// PSP adapter. Only this layer knows the button layout and the GUI renderer.
class GameKeyboard : public CompactKeyboard
{
    unsigned previous=0, lastTick=0;
    bool released=false;
public:
    void begin(const std::string& value, unsigned limit, bool numeric=false);
    Result poll(Aurora::System::SystemManager* pad);
    void draw(Aurora::Graphics::RenderManager* render, const char* title) const;
};
