#include <TES.h>
#include <Forms/TESForm.h>
#include <Forms/TESObjectCELL.h>
#include <Effects/ReferenceEffect.h>
#include <Effects/DrawnEffects.h>

#include <algorithm>
#include <RTTI.h>
#include <TESQueuedHandles.h>
#include <VersionDb.h>
#include <Functions/Core.h>

TES* TES::Get() noexcept
{
    POINTER_SKYRIMSE(TES*, tes, 400441);

    return *tes.Get();
}

std::vector<TESObjectCELL*> TES::AttachedCells() const noexcept
{
    std::vector<TESObjectCELL*> attached;
    if (interiorCell)
        attached.push_back(interiorCell);
    else if (cells && cells->arr)
        for (uint32_t i = 0; i < cells->dimension * cells->dimension; ++i)
            if (TESObjectCELL* pCell = cells->arr[i]; pCell && pCell->IsValid())
                attached.push_back(pCell);
    return attached;
}

ProcessLists* ProcessLists::Get() noexcept
{
    POINTER_SKYRIMSE(ProcessLists*, processLists, 400315);

    return *processLists.Get();
}

TESQueuedHandles* TESQueuedHandles::Get() noexcept
{
    POINTER_SKYRIMSE(TESQueuedHandles*, queuedHandles, 400332);
    return *queuedHandles.Get();
}

const TESForm* BSTempEffect::Shown() const noexcept
{
    if (const auto* pShader = Cast<ShaderReferenceEffect>(this))
        return pShader->pEffectShader;
    const auto* pModel = Cast<ModelReferenceEffect>(this);
    return pModel ? pModel->pArtObject : nullptr;
}

namespace
{
// The forms aRead names for the effects still playing on a reference: sorted, unique, without its zeros.
template <class F> std::vector<uint32_t> PlayingOn(ProcessLists& aLists, uint32_t aRefHandle, F aRead)
{
    std::vector<uint32_t> result;
    {
        const BSScopedLock<BSRecursiveLock> _(aLists.magicEffectsLock);
        for (const auto* pEntry : aLists.magicEffects)
        {
            const auto* pEffect = Cast<ReferenceEffect>(pEntry);
            if (!pEffect || pEffect->hTarget != aRefHandle || pEffect->bFinished)
                continue;
            if (const uint32_t cId = aRead(*pEffect))
                result.push_back(cId);
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}
} // namespace

std::vector<uint32_t> ProcessLists::GetPlayingVisualFormIds(uint32_t aRefHandle) noexcept
{
    return PlayingOn(*this, aRefHandle, [](const ReferenceEffect& aEffect) {
        const auto* pForm = aEffect.Shown();
        return pForm ? pForm->formID : 0;
    });
}

std::vector<uint32_t> ProcessLists::GetDrawnEffectIds(uint32_t aRefHandle) noexcept
{
    // The controller only as a key: its effect may be stopping on a job thread (DrawnEffects.h).
    return PlayingOn(*this, aRefHandle, [](const ReferenceEffect& aEffect) {
        return aEffect.pController ? DrawnEffects::Find(aEffect.pController) : 0;
    });
}

void ProcessLists::StopEffectShader(TESObjectREFR* apRef, TESForm* apEffectShader) noexcept
{
    ENGINE_FUNCTION(s_stopEffectShader, 41395);
    s_stopEffectShader(this, apRef, apEffectShader);
}

void ProcessLists::ClearTempEffects() noexcept
{
    ENGINE_FUNCTION(s_clear, 41398);
    s_clear(this);
}

void ProcessLists::StopCombatAndAlarmOnActor(Actor* apActor, bool aNotAlarm) noexcept
{
    ENGINE_FUNCTION(s_stop, 41340);
    s_stop(this, apActor, aNotAlarm);
}

int32_t ProcessLists::RequestHighestDetectionLevelAgainstActor(Actor* apActor, uint32_t& aSeeing) noexcept
{
    ENGINE_FUNCTION(s_highest, 41408);
    return s_highest(this, apActor, aSeeing);
}

bool ProcessLists::HasKnownCrime(TESObjectREFR* apVictim, TESObjectREFR* apCriminal, Actor* apWitness, uint32_t aType, int32_t aUnknown,
                                 int32_t aDay) noexcept
{
    ENGINE_FUNCTION(s_knownCrime, 41354);
    return s_knownCrime(this, apVictim, apCriminal, apWitness, aType, aUnknown, aDay);
}

void ProcessLists::StopArtObject(TESObjectREFR* apRef, TESForm* apArtObject) noexcept
{
    ENGINE_FUNCTION(s_stopArtObject, 41396);
    s_stopArtObject(this, apRef, apArtObject);
}
