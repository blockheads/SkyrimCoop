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
#include <Effects/DrawnEffects.h>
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

// The holder's held list changes; its visuals play on GetVisualsTarget's actor (a reanimate's corpse), set by
// StartHitEffects only when it draws them: a flash goes only there.
void Raise(ActiveEffect* apEffect, bool aStarted) noexcept
{
    const Actor* pHolder = apEffect->pTarget ? apEffect->pTarget->GetTargetAsActor() : nullptr;
    const uint32_t cHolder = pHolder ? pHolder->formID : 0;
    const uint32_t cDrawnOn = apEffect->hVisualsTarget ? TESObjectREFR::ActorIdByHandle(apEffect->hVisualsTarget) : 0;
    if (cHolder && cHolder != cDrawnOn)
        Raise(cHolder);
    if (cDrawnOn)
        Raise(cDrawnOn, aStarted ? FlashEffectOf(apEffect) : 0);
}

// After the engine started its visuals: a ProcessLists walk names them by this controller (DrawnEffects.h).
void RecordVisuals(const ActiveEffect* apEffect) noexcept
{
    if (const uint32_t cId = apEffect->EffectFormId())
        DrawnEffects::Record(apEffect->VisualsController(), cId);
}

using TActiveEffectVisuals = void(ActiveEffect*);
TActiveEffectVisuals* RealStartHitEffects = nullptr;
TActiveEffectVisuals* RealStopHitEffects = nullptr;
TActiveEffectVisuals* RealApplyVisuals = nullptr; // its caller (task case 17) reads no result

// 34094 (ours: ActiveEffect::StartHitEffects), from ActiveEffect::Update when the effect starts, again too when its
// conditions hold again: starts the hit visuals, or queues ApplyVisuals (34065) for the main thread.
void HookStartHitEffects(ActiveEffect* apEffect)
{
    RealStartHitEffects(apEffect);
    RecordVisuals(apEffect);
    Raise(apEffect, true);
}

// ActiveEffect::ApplyVisuals (34065): StartHitEffects' queued half, run later on the main thread; the visuals exist
// only after it.
void HookApplyVisuals(ActiveEffect* apEffect)
{
    RealApplyVisuals(apEffect);
    RecordVisuals(apEffect);
    Raise(apEffect, false);
}

// ActiveEffect::StopHitEffects (34050): the effect ended, went inactive or was dispelled. Only scripted effects send
// TESActiveEffectApplyRemove (ActiveEffect::Update 34092). Raised for every effect: copies answer what their owner holds.
// Forgotten first: StopHitEffectsVisitor (34116) clears the controller and the destructor (34116's other caller) frees it.
void HookStopHitEffects(ActiveEffect* apEffect)
{
    DrawnEffects::Forget(apEffect->VisualsController());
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
