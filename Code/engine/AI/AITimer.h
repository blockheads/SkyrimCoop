#pragma once

#include <VersionDb.h>

struct AITimer
{
    static float GetAITime()
    {
        POINTER_SKYRIMSE(float, s_value, 404125);
        return *s_value;
    }

    float fTargetTime;
    float fStartTime;
};

// The seconds of the frame being updated (Misc::seconds), as Character::UpdateAI 37347 counts timers with it.
struct FrameTimer
{
    static float Seconds()
    {
        POINTER_SKYRIMSE(float, s_value, 410199);
        return *s_value;
    }
};
