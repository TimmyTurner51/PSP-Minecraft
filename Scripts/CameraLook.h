#pragma once

// Use the last selection hit. Ease back to full sensitivity at 2.5 blocks.
inline float CloseAimScale(float distance)
{
    if(distance < 0.0f || distance >= 2.5f) return 1.0f;
    if(distance <= 1.0f) return 0.65f;
    const float t = (distance - 1.0f) / 1.5f;
    return 0.65f + 0.35f * t * t * (3.0f - 2.0f * t);
}
