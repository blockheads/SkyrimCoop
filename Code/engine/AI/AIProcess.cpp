#include "AI/AIProcess.h"
#include <Actor.h>
#include <Misc/MiddleProcess.h>
#include <Primitives.h>
#include <VersionDb.h>
#include <Functions/Actor.h>

void AIProcess::KnockExplosion(Actor* apActor, const NiPoint3* aSourceLocation, float afMagnitude)
{
    ENGINE_FUNCTION(knockExplosion, 39895);
    knockExplosion(this, apActor, aSourceLocation, afMagnitude);
}

TESObjectREFR* AIProcess::GetHeadTrackTarget() const noexcept
{
    ENGINE_FUNCTION(s_getHeadTrackTarget, 39484);
    uint32_t handle = 0;
    return TESObjectREFR::GetByHandle(*s_getHeadTrackTarget(this, &handle));
}

bool AIProcess::IsTalkingToPlayer() const noexcept
{
    ENGINE_FUNCTION(s_isTalkingToPC, 39347);
    return s_isTalkingToPC(this);
}

float AIProcess::GetAlpha() const noexcept
{
    return middleProcess ? middleProcess->alphaMult : 1.0f;
}

void AIProcess::SetAlpha(float aAlpha) noexcept
{
    ENGINE_FUNCTION(s_setAlpha, 39961);
    s_setAlpha(this, aAlpha);
}

void HighProcessData::SetHeadTrackTarget(HeadTrackType aType, TESObjectREFR* apTarget) noexcept
{
    ENGINE_FUNCTION(s_setHeadTrackTarget, 39783);
    s_setHeadTrackTarget(this, aType, apTarget);
}

std::array<uint32_t, HighProcessData::kHeadTrackTypes> HighProcessData::GetHeadTrackTargets() const noexcept
{
    std::array<uint32_t, kHeadTrackTypes> targets{};
    for (uint32_t i = 0; i < kHeadTrackTypes; ++i)
        if (const TESObjectREFR* pTarget = headTracked[i] ? TESObjectREFR::GetByHandle(headTrackTarget[i]) : nullptr)
            targets[i] = pTarget->formID;
    return targets;
}

void HighProcessData::SetHeadTrackTargets(const std::array<uint32_t, kHeadTrackTypes>& acTargets) noexcept
{
    const auto cCurrent = GetHeadTrackTargets();
    for (uint32_t i = 0; i < kHeadTrackTypes; ++i)
        if (cCurrent[i] != acTargets[i])
            SetHeadTrackTarget(static_cast<HeadTrackType>(i), acTargets[i] ? Cast<TESObjectREFR>(TESForm::GetById(acTargets[i])) : nullptr);
}
