#include <EffectEvents.h>
#include <HitVisualsRules.h>
#include <HookSwitch.h>

#include <Actor.h>
#include <Effects/ActiveEffect.h>
#include <magic/EffectVisualsChangeEvent.h>
#include <Forms/EffectSetting.h>
#include <Magic/EffectItem.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Magic/MagicTarget.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <core/World.h>

#include <atomic>

// The rules' bits are the engine's (EffectSetting's flags).
static_assert(HitVisualsRules::kPersist == EffectSetting::kFXPersist && HitVisualsRules::kNoHit == EffectSetting::kNoHitEffect);

namespace EffectEvents
{
namespace
{
std::atomic<uint32_t> s_users{0};

// Each runs where the engine calls it (the actors' job threads too): the change is queued.
void Raise(uint32_t aFormId, uint32_t aFlashEffectId = 0) noexcept
{
    if (aFormId && s_users.load(std::memory_order_relaxed))
        World::Runner().Trigger(EffectVisualsChangeEvent{aFormId, aFlashEffectId});
}

// A one-shot visual, including an instant fire-and-forget effect with FX Persist.
uint32_t FlashEffectOf(const ActiveEffect* apEffect) noexcept
{
    const auto* pItem = static_cast<const EffectItem*>(apEffect->pEffect);
    const EffectSetting* pSetting = pItem ? pItem->pEffectSetting : nullptr;
    if (!pSetting || !HitVisualsRules::Flash(pSetting->flags, pSetting->pHitShader || pSetting->pHitArt,
                                            apEffect->fDuration, pSetting->castType))
        return 0;
    return pSetting->formID;
}

// The holder's held list changes; its visuals play on GetVisualsTarget's actor (a reanimate's corpse), the holder's
// until StartHitEffects has set it.
void Raise(ActiveEffect* apEffect, bool aStarted) noexcept
{
    Actor* pHolder = apEffect->pTarget ? apEffect->pTarget->GetTargetAsActor() : nullptr;
    Actor* pDrawnOn = apEffect->hVisualsTarget ? Cast<Actor>(TESObjectREFR::GetByHandle(apEffect->hVisualsTarget)) : nullptr;
    if (!pDrawnOn)
        pDrawnOn = pHolder;
    if (pHolder && pHolder != pDrawnOn)
        Raise(pHolder->formID);
    if (pDrawnOn)
        Raise(pDrawnOn->formID, aStarted ? FlashEffectOf(apEffect) : 0);
}

using TActiveEffectVisuals = void(ActiveEffect*);
TActiveEffectVisuals* RealStartHitEffects = nullptr;
TActiveEffectVisuals* RealStopHitEffects = nullptr;
using TApplyVisuals = uint64_t(ActiveEffect*); // ReferenceEffectController::Start's result
TApplyVisuals* RealApplyVisuals = nullptr;

// 34094 (ours: ActiveEffect::StartHitEffects), from ActiveEffect::Update when the effect starts, again too when its
// conditions hold again: starts the hit visuals, or queues ApplyVisuals (34065) for the main thread.
void HookStartHitEffects(ActiveEffect* apEffect)
{
    RealStartHitEffects(apEffect);
    Raise(apEffect, true);
}

// ActiveEffect::ApplyVisuals (34065): StartHitEffects' queued half, run later on the main thread; the visuals exist
// only after it.
uint64_t HookApplyVisuals(ActiveEffect* apEffect)
{
    const uint64_t cResult = RealApplyVisuals(apEffect);
    Raise(apEffect, false);
    return cResult;
}

// ActiveEffect::StopHitEffects (34050): the effect ended, went inactive or was dispelled. Only scripted effects send
// TESActiveEffectApplyRemove (ActiveEffect::Update 34092). Raised for every effect: copies answer what their owner holds.
void HookStopHitEffects(ActiveEffect* apEffect)
{
    RealStopHitEffects(apEffect);
    Raise(apEffect, false);
}

Hooks::Initializer s_effectHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(34094, &RealStartHitEffects, HookStartHitEffects);
        HOOK_ID(34050, &RealStopHitEffects, HookStopHitEffects);
        HOOK_ID(34065, &RealApplyVisuals, HookApplyVisuals);
    });
} // namespace

void Start() noexcept
{
    ++s_users;
}

void Stop() noexcept
{
    if (s_users)
        --s_users;
}
} // namespace EffectEvents
