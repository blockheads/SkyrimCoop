// Actor's combat hooks: damage, effects' damage, regeneration, fleeing.
#include <Combat/HitOwnership.h>
#include <Combat/WorldHits.h>
#include <GuestNpcs.h>
#include <References.h>
#include <animation/ReplayState.h>
#include <core/World.h>

#include <actorstate/HealthChangeEvent.h>
#include <combat/HitEvent.h>

#include <ScopedSet.h>

#include <Forms/ActorValueInfo.h>
#include <Effects/ValueModifierEffect.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>

namespace
{
Hooks::TrampolineOf<37335> RealDamageActor;

// Set while an active effect applies its value (HookApplyActorEffect): damage then comes from an
// effect this game owns, never from a replayed melee swing.
thread_local bool s_applyingEffect = false;

bool HookDamageActor(Actor* apThis, float aDamage, Actor* apHitter, bool aKillMove)
{
    // Reads the hit; HitRules::Lands decides (combat/HitRules.h, docs/design/friendly-fire.md).
    const bool cCancelled = apHitter && ReplayState::CancelledBlow(World::FrameTick() < apHitter->GetExtension()->ClashUntil);
    const bool cWorldHit = WorldHits::Current();
    const auto cVerdict = HitRules::Lands(HitRules::PartyOf(apThis), HitRules::PartyOf(apHitter), cCancelled, s_applyingEffect, cWorldHit,
                                          cWorldHit && GuestNpcs::Session() != 0);
    if (cVerdict.Hit)
        World::Post(HitEvent(apHitter->formID, apThis->formID));
    if (cCancelled)
    {
        spdlog::debug("{:X}'s blow on {:X} dropped: its pair yielded", apHitter->formID, apThis->formID);
        return false;
    }

    const float cRealDamage = GameplayFormulas::CalculateRealDamage(apThis, aDamage, aKillMove);
    const bool cWouldKill = (apThis->GetActorValue(ActorValueInfo::kHealth) - cRealDamage) <= 0.f;
    switch (cVerdict.To)
    {
    case HitRules::Route::Apply:
        World::Post(HealthChangeEvent(apThis->formID, -cRealDamage));
        return RealDamageActor(apThis, aDamage, apHitter, aKillMove);
    case HitRules::Route::AskOwner:
        World::Post(HealthChangeEvent(apThis->formID, -cRealDamage, apHitter ? apHitter->formID : 0));
        return cWouldKill;
    case HitRules::Route::Mirror: return cWouldKill;
    case HitRules::Route::Drop: return false;
    }
    return false;
}

// DealDamage 38627 (Precision's name; void: its early returns leave RAX unset): one weapon hit on its chosen target.
// Dropped between players on one horse (HitRules::RideTogether, docs/re/systems/player-mount.md).

Hooks::TrampolineOf<38627> RealDealDamage;

void HookDealDamage(Actor* apAttacker, Actor* apTarget, void* apArrow, bool aLeftHand)
{
    if (HitRules::RideTogether(apTarget, apAttacker))
    {
        spdlog::debug("{:X}'s blow on {:X} dropped: they ride together", apAttacker->formID, apTarget->formID);
        return;
    }
    RealDealDamage(apAttacker, apTarget, apArrow, aLeftHand);
}

static Hooks::TrampolineOf<35086> RealApplyActorEffect;

void HookApplyActorEffect(ActiveEffect* apThis, Actor* apTarget, float aEffectValue, unsigned int unk1)
{
    const ScopedSet cApplying(s_applyingEffect, true);

    const auto* pValueModEffect = Cast<ValueModifierEffect>(apThis);

    if (pValueModEffect && pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue > 0.0f &&
        apTarget && apTarget->GetExtension())
    {
        const auto pExTarget = apTarget->GetExtension();
        if (pExTarget->IsLocal())
        {
            World::Post(HealthChangeEvent(apTarget->formID, aEffectValue));
            return RealApplyActorEffect(apThis, apTarget, aEffectValue, unk1);
        }
        return;
    }

    return RealApplyActorEffect(apThis, apTarget, aEffectValue, unk1);
}
} // namespace

// The passive regeneration of health (24), magicka (25) and stamina (26): aDelta seconds' worth, restored
// into the damage modifier. The per-value updates (38451 health, 38452 stamina, 38453 magicka) call it every
// frame. Copies take these values from their owner, so they never regenerate. (Upstream hooked 37448,
// Actor::GetSubmergedLevel, here since its 2021 AE port; see docs/re/systems/actor-values.md.)
namespace
{

Hooks::TrampolineOf<38459> RealRegenerateActorValue;

void HookRegenerateActorValue(Actor* apThis, int32_t aActorValue, float aDelta)
{
    if (apThis->GetExtension()->IsCopy())
        return;

    RealRegenerateActorValue(apThis, aActorValue, aDelta);
}


Hooks::TrampolineOf<37577> RealIsFleeing;

bool HookIsFleeing(Actor* apThis)
{
    // TODO: Player or RemotePlayer? Can players be in fleeing mode in skyrim?
    // TODO: investigate why the flee flag is set at all on remote players sometimes.
    if (apThis->GetExtension()->IsPlayer())
        return false;
    
    return RealIsFleeing(apThis);
}

Hooks::Initializer s_actorCombatHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(37335, RealDamageActor, HookDamageActor);
        HOOK_ID(38627, RealDealDamage, HookDealDamage);
        HOOK_ID(35086, RealApplyActorEffect, HookApplyActorEffect);
        HOOK_ID(38459, RealRegenerateActorValue, HookRegenerateActorValue);
        HOOK_ID(37577, RealIsFleeing, HookIsFleeing);
    });
} // namespace
