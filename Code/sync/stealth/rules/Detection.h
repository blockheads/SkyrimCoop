#pragma once
#include <Values/ActorPresentation.h>
#include <combat/CombatTypes.h>
#include <optional>
#include <party/ActivityTypes.h>
#include <stealth/StealthTypes.h>

namespace Coop
{
[[nodiscard]] bool ChangedExposure(const Exposure& aPrevious, const Exposure& aNow);
[[nodiscard]] bool AcceptExposure(PlayerId aFrom, const Exposure& aReport, const ActorFacts& aActor);
struct LitExposure
{
    Exposure exposure;
    uint64_t lightTick{};
};
// Movement carries light between reliable reports. The newest light stands in either order.
[[nodiscard]] LitExposure MergeExposure(const Exposure* apCurrent, uint64_t aLightTick, const Exposure& aReport,
                                        uint64_t aTick);
[[nodiscard]] bool TakesLight(PlayerId aFrom, ActorLife aBody, const Exposure* apCurrent, const ActorFacts& aActor,
                              uint64_t aLightTick, uint64_t aTick);

struct ExposureSample
{
    bool send{};
    bool lightChanged{};
    uint64_t repair{};
};
[[nodiscard]] std::optional<uint64_t> NextExposure(uint64_t aNow, uint64_t aDue);
[[nodiscard]] ExposureSample SampleExposure(const std::optional<Exposure>& aSeen, const Exposure& aNow,
                                            ExposureSample aLast, uint64_t aTime);
[[nodiscard]] std::optional<uint64_t> NextRefresh(uint64_t aNow, uint64_t aDue);
enum class EyeStep : uint8_t
{
    Skip,
    Clear,
    Watch
};
[[nodiscard]] EyeStep DecideEye(const ActorRecord& aRecord, PlayerId aHere);
[[nodiscard]] bool InspectsEye(bool aChanged, bool aRefresh);
[[nodiscard]] std::optional<EyeReading> EyeNotice(ActorLife aBody, const std::optional<Detection>& aSeen,
                                                  const EyeReading* apSent);
[[nodiscard]] std::optional<MeterReading> ReadMeter(bool aGuest, bool aLocalTarget,
                                                    const std::optional<EyeReading>& aEye);
// Skyrim gives its player closer range, body rays and the close glance. Every other player gets them too.
[[nodiscard]] bool DetectsAsPlayer(bool aNative, CombatSide aSide);
[[nodiscard]] bool AsksWitness(const WitnessFacts& aWitness);
[[nodiscard]] bool AppliesExposure(ActorLife aBody, ActorLife aLocal, const Exposure* apExposure);
[[nodiscard]] float PlayerSneak(const SneakScale& aScale, float aSkill);
[[nodiscard]] EyeReading ReadEye(ActorLife aBody, const Detection& aDetection);
[[nodiscard]] bool EyeChanged(const EyeReading& aSent, const EyeReading& aNow);
[[nodiscard]] bool HideDetection(bool aCopy, bool aPlayer, bool aTargetPlayer, bool aLocalTarget);
[[nodiscard]] DetectionPass InstallPass(bool aHidden, DetectionPass aValue);
[[nodiscard]] bool AcceptNoise(bool aPlayerCopy);
[[nodiscard]] StrikeCheck CheckStrike(bool aOwnBlow, bool aNpc, bool aGuest);
[[nodiscard]] int32_t StrikeDetection(const EyeReading* apEye, ActorLife aVictim);
} // namespace Coop
