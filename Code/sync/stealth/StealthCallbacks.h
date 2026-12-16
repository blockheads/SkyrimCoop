#pragma once
#include <combat/CombatTypes.h>
#include <optional>
#include <stealth/StealthTypes.h>

namespace Coop
{
struct StealthCallbacks
{
    static bool HidePass(bool aCopy, bool aPlayer, bool aTargetPlayer, bool aLocalTarget);
    static DetectionPass Pass(bool aHidden, DetectionPass aValue);
    static bool AcceptNoise(bool aPlayerCopy);
    static StrikeCheck Strike(bool aOwnBlow, bool aNpc, bool aGuest);
    static std::optional<MeterReading> Meter(bool aGuest, bool aLocalTarget, const std::optional<EyeReading>& aEye);
    static bool AsPlayer(bool aNative, CombatSide aSide);
    static bool AsksWitness(const WitnessFacts& aWitness);
    static bool AppliesExposure(ActorLife aBody, ActorLife aLocal, const Exposure* apExposure);
    static float Sneak(const SneakScale& aScale, float aSkill);
    static int32_t StrikeLevel(const EyeReading* apEye, ActorLife aVictim);
};
} // namespace Coop
