#pragma once
#include <party/ActivityTypes.h>
#include <stealth/StealthTypes.h>

namespace Coop
{
[[nodiscard]] bool ChangedExposure(const Exposure& aPrevious, const Exposure& aNow);
[[nodiscard]] bool AcceptExposure(PlayerId aFrom, const Exposure& aReport, const ActorFacts& aActor);
[[nodiscard]] EyeReading ReadEye(ActorLife aBody, const Detection& aDetection);
[[nodiscard]] bool EyeChanged(const EyeReading& aSent, const EyeReading& aNow);
[[nodiscard]] bool HideDetection(bool aCopy, bool aPlayer, bool aTargetPlayer, bool aLocalTarget);
[[nodiscard]] DetectionPass InstallPass(bool aHidden, DetectionPass aValue);
[[nodiscard]] bool AcceptNoise(bool aPlayerCopy);
[[nodiscard]] StrikeCheck CheckStrike(bool aOwnBlow, bool aNpc, bool aGuest);
[[nodiscard]] int32_t StrikeDetection(const EyeReading* apEye, ActorLife aVictim);
} // namespace Coop
