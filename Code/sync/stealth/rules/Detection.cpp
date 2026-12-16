#include <algorithm>
#include <cmath>
#include <core/rules/NpcSubject.h>
#include <stealth/rules/Detection.h>

namespace Coop
{
bool ChangedExposure(const Exposure& aPrevious, const Exposure& aNow)
{
    return aPrevious.body != aNow.body || aPrevious.noise != aNow.noise || aPrevious.movementNoise != aNow.movementNoise;
}

bool AcceptExposure(PlayerId aFrom, const Exposure& aReport, const ActorFacts& aActor)
{
    return aActor.player && aActor.alive && aActor.owner == aFrom && aActor.body == aReport.body &&
           aReport.noise >= 0 && std::isfinite(aReport.movementNoise);
}

LitExposure MergeExposure(const Exposure* apCurrent, uint64_t aLightTick, const Exposure& aReport, uint64_t aTick)
{
    LitExposure next{aReport, aTick};
    if (apCurrent && apCurrent->body == aReport.body && aLightTick > aTick)
    {
        next.exposure.light = apCurrent->light;
        next.lightTick = aLightTick;
    }
    return next;
}

bool TakesLight(PlayerId aFrom, ActorLife aBody, const Exposure* apCurrent, const ActorFacts& aActor,
                uint64_t aLightTick, uint64_t aTick)
{
    return apCurrent && apCurrent->body == aBody && AcceptExposure(aFrom, *apCurrent, aActor) && aTick > aLightTick;
}

std::optional<uint64_t> NextExposure(uint64_t aNow, uint64_t aDue)
{
    constexpr uint64_t kSampleMs = 100;
    return aNow < aDue ? std::nullopt : std::optional{aNow + kSampleMs};
}

ExposureSample SampleExposure(const std::optional<Exposure>& aSeen, const Exposure& aNow, ExposureSample aLast,
                              uint64_t aTime)
{
    constexpr uint64_t kRepairMs = 1000;
    const bool changed = !aSeen || ChangedExposure(*aSeen, aNow);
    const bool light = aLast.lightChanged || (aSeen && aSeen->light != aNow.light);
    // RecordMovement stops sending after Rest. Light can still change while the player stands still.
    if (changed || (light && aTime >= aLast.repair))
        return {true, false, aTime + kRepairMs};
    return {false, light, aLast.repair};
}

std::optional<uint64_t> NextRefresh(uint64_t aNow, uint64_t aDue)
{
    // Even an idle witness needs a fresh request before its knowledge ages out, and a combat
    // group can change without a detection job.
    constexpr uint64_t kRefreshMs = 500;
    return aNow < aDue ? std::nullopt : std::optional{aNow + kRefreshMs};
}

EyeStep DecideEye(const ActorRecord& aRecord, PlayerId aHere)
{
    if (!aRecord.player || aRecord.owner == aHere)
        return EyeStep::Skip;
    return aRecord.actor.state.dead ? EyeStep::Clear : EyeStep::Watch;
}

bool InspectsEye(bool aChanged, bool aRefresh)
{
    return aChanged || aRefresh;
}

std::optional<EyeReading> EyeNotice(ActorLife aBody, const std::optional<Detection>& aSeen, const EyeReading* apSent)
{
    if (!aSeen && !apSent)
        return {};
    auto eye = aSeen ? ReadEye(aBody, *aSeen) : EyeReading{.body = aBody};
    if (apSent && !EyeChanged(*apSent, eye))
        return {};
    return eye;
}

std::optional<MeterReading> ReadMeter(bool aGuest, bool aLocalTarget, const std::optional<EyeReading>& aEye)
{
    if (!aGuest || !aLocalTarget)
        return {};
    return aEye ? MeterReading{aEye->Level, aEye->Seeing, aEye->Stealth} : MeterReading{};
}

bool DetectsAsPlayer(bool aNative, CombatSide aSide)
{
    return aNative || aSide == CombatSide::OtherPlayer;
}

bool AsksWitness(const WitnessFacts& aWitness)
{
    return !aWitness.target && !aWitness.dead && !aWitness.loading && aWitness.processed && !aWitness.skipsMeter;
}

bool AppliesExposure(ActorLife aBody, ActorLife aLocal, const Exposure* apExposure)
{
    return aBody != aLocal && apExposure && apExposure->body == aBody;
}

float PlayerSneak(const SneakScale& aScale, float aSkill)
{
    return aScale.offset + aScale.multiplier * aSkill;
}

EyeReading ReadEye(ActorLife aBody, const Detection& aDetection)
{
    EyeReading eye{.Stealth = aDetection.stealth, .body = aBody};
    for (const auto& witness : aDetection.witnesses)
    {
        if (witness.player)
            continue;
        // A follower left off the HUD still knows who struck it.
        if (witness.level > 0 && witness.body != ActorLife{})
            eye.detected.push_back(witness.body);
        else if (witness.level > 0 && NpcSubject(witness.form) != SubjectId{})
            eye.pending.push_back(NpcSubject(witness.form));
        if (witness.offMeter || witness.teammate || witness.ownSummon)
            continue;
        eye.Level = std::max(eye.Level, witness.level);
        eye.Seeing += witness.seeing;
    }
    std::ranges::sort(eye.detected, {}, &ActorLife::actor);
    std::ranges::sort(eye.pending);
    return eye;
}

bool EyeChanged(const EyeReading& aSent, const EyeReading& aNow)
{
    // 26491 treats both zero and -1000 specially even when the HUD stays closed.
    const auto zeroUse = [](int32_t aLevel) { return aLevel == 0 || aLevel == EyeReading::kUnseen; };
    return aSent.body != aNow.body || (aSent.Level > 0) != (aNow.Level > 0) ||
           zeroUse(aSent.Level) != zeroUse(aNow.Level) ||
           (aSent.Seeing > 0) != (aNow.Seeing > 0) ||
           std::abs(static_cast<int64_t>(aSent.Level) - aNow.Level) >= 5 ||
           std::trunc(aSent.Stealth) != std::trunc(aNow.Stealth) || aSent.detected != aNow.detected ||
           aSent.pending != aNow.pending;
}

bool HideDetection(bool aCopy, bool aPlayer, bool aTargetPlayer, bool aLocalTarget)
{
    // Always install the job's answer. Skipping it leaves 42702 waiting forever.
    return (aPlayer && aTargetPlayer) || (aCopy && aLocalTarget);
}

DetectionPass InstallPass(bool aHidden, DetectionPass aValue)
{
    return aHidden ? DetectionPass{} : aValue;
}

bool AcceptNoise(bool aPlayerCopy)
{
    return !aPlayerCopy;
}

StrikeCheck CheckStrike(bool aOwnBlow, bool aNpc, bool aGuest)
{
    if (!aOwnBlow || !aNpc)
        return StrikeCheck::Vanilla;
    return aGuest ? StrikeCheck::HostReading : StrikeCheck::AskVictim;
}

int32_t StrikeDetection(const EyeReading* apEye, ActorLife aVictim)
{
    // 44016 tests only the sign. Skyrim still chooses the weapon multiplier and runs entry point 18.
    if (!apEye || aVictim == ActorLife{} || std::ranges::binary_search(apEye->pending, aVictim.actor))
        return 1;
    return std::ranges::find(apEye->detected, aVictim) == apEye->detected.end() ? EyeReading::kUnseen : 1;
}
} // namespace Coop
