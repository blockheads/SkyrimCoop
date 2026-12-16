#pragma once
#include <stealth/StealthTypes.h>

namespace Coop
{
struct StealthCallbacks
{
    static bool HidePass(bool aCopy, bool aPlayer, bool aTargetPlayer, bool aLocalTarget);
    static DetectionPass Pass(bool aHidden, DetectionPass aValue);
    static bool AcceptNoise(bool aPlayerCopy);
    static StrikeCheck Strike(bool aOwnBlow, bool aNpc, bool aGuest);
    static int32_t StrikeLevel(const EyeReading* apEye, ActorLife aVictim);
};
} // namespace Coop
