#pragma once
#include <math.h>

// Visual state only. All gameplay and HUD selection use the live slot.
class HeldMotion
{
    int model = -1;
    bool initialized = false;
    float lower = 0.f;
    float progress = 1.f;
    bool repeat = false;

public:
    void swing()
    {
        if (!swinging()) progress = 0.f;
        else if (progress >= 0.5f) repeat = true;
    }

    bool swinging() const { return progress < 1.f; }
    int visible(int selected) const { return initialized ? model : selected; }

    void update(float dt, int selected)
    {
        if (!initialized) { model = selected; initialized = true; }
        if (dt <= 0.f) return;
        if (swinging())
        {
            progress += dt / 0.30f;
            if (progress >= 1.f)
            {
                progress = repeat && progress < 2.f ? progress - 1.f : 1.f;
                repeat = false;
            }
        }

        // Reverse from the current height on a quick switch back. Never
        // queue intermediate slots. Carry any time left into the rise.
        if (model != selected)
        {
            const float remaining = (1.f - lower) * 0.10f;
            if (dt < remaining) { lower += dt / 0.10f; return; }
            dt -= remaining;
            model = selected;
            lower = 1.f;
        }
        lower -= dt / 0.13f;
        if (lower < 0.f) lower = 0.f;
    }

    float drop() const { return lower * lower * (3.f - 2.f * lower); }

    // The outward stroke reaches its peak before halfway. A small
    // vertical loop separates the return path from the outward stroke.
    float phase() const { return swinging() ? progress : 0.f; }
    float stroke() const
    {
        if (!swinging()) return 0.f;
        const float t = 3.14159265f * progress;
        return sinf(t + 0.58f * sinf(t));
    }
    float lift() const
    {
        return swinging() ? 0.055f * sinf(6.28318531f * progress) : 0.f;
    }
};
