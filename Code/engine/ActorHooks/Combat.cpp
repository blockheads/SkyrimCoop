// Actor's combat hooks: damage, effects' damage, regeneration.
#include <Combat/HitOwnership.h>
#include <Combat/WorldHits.h>
#include <GuestNpcs.h>
#include <References.h>
#include <animation/ReplayState.h>
#include <core/World.h>

#include <actorstate/HealthChangeEvent.h>
#include <combat/HitEvent.h>

#include <Forms/ActorValueInfo.h>
#include <Effects/ValueModifierEffect.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>

namespace
{
Hooks::TrampolineOf<37335> RealDamageActor;

// Actor::DoDamage (37335): damage reaching an actor, applied by the game that simulates it (HitRules, combat-damage.md).
struct DoDamage
{
    // Another game's actor: our player's hit, or the host's world hit on a guest's player, asks its owner.
    static HitRules::Route On(CopyRef aCopy, Actor* apHitter, HitRules::Source aSource) noexcept
    {
        return HitRules::OnCopy(aCopy->GetExtension()->IsPlayer(), HitRules::PartyOf(apHitter), aSource, GuestNpcs::Session() != 0);
    }
    // This game's actor takes it, except a hit another game decides (another player's copy's, the host's world hit).
    static HitRules::Route On(OwnedRef aOwned, Actor* apHitter, HitRules::Source aSource) noexcept
    {
        return HitRules::OnOwned(aOwned->formID == 0x14, HitRules::PartyOf(apHitter), aSource, GuestNpcs::Session() != 0);
    }
};

bool HookDamageActor(Actor* apThis, float aDamage, Actor* apHitter, bool aDontAdjustDifficulty)
{
    if (apHitter)
        World::Post(HitEvent(apHitter->formID, apThis->formID));
    const float cRealDamage = GameplayFormulas::CalculateRealDamage(apThis, aDamage, aDontAdjustDifficulty);
    const bool cWouldKill = (apThis->GetActorValue(ActorValueInfo::kHealth) - cRealDamage) <= 0.f;
    switch (apThis->Ask<DoDamage>(apHitter, WorldHits::Current()))
    {
    case HitRules::Route::Apply:
        World::Post(HealthChangeEvent(apThis->formID, -cRealDamage));
        return RealDamageActor(apThis, aDamage, apHitter, aDontAdjustDifficulty);
    case HitRules::Route::AskOwner:
        World::Post(HealthChangeEvent(apThis->formID, -cRealDamage, apHitter ? apHitter->formID : 0));
        return cWouldKill;
    case HitRules::Route::Mirror: return cWouldKill;
    case HitRules::Route::Drop: return false;
    }
    return false;
}

// DealDamage 38627 (Precision's name; void: its early returns leave RAX unset): one weapon hit on its chosen target.
// Dropped between players on one horse (HitRules::RideTogether, docs/re/systems/player-mount.md). Its attacker:
struct DealDamage
{
    // Another game's actor: its replayed swing; ProcessHit and DoDamage decide what it does here.
    static bool On(CopyRef) noexcept { return true; }
    // This game's: a blow from its pair's clip after the pair yielded lands nowhere (ReplayState::CancelledBlow).
    static bool On(OwnedRef aOwned) noexcept { return !ReplayState::CancelledBlow(World::FrameTick() < aOwned->GetExtension()->ClashUntil); }
};

Hooks::TrampolineOf<38627> RealDealDamage;

void HookDealDamage(Actor* apAttacker, Actor* apTarget, void* apArrow, bool aLeftHand)
{
    if (HitRules::RideTogether(apTarget, apAttacker))
    {
        spdlog::debug("{:X}'s blow on {:X} dropped: they ride together", apAttacker->formID, apTarget->formID);
        return;
    }
    if (apTarget && !apAttacker->Ask<DealDamage>())
    {
        spdlog::debug("{:X}'s blow on {:X} dropped: its pair yielded", apAttacker->formID, apTarget->formID);
        return;
    }
    RealDealDamage(apAttacker, apTarget, apArrow, aLeftHand);
}

// ValueModifierEffect 35086: an effect puts its value on its target. A heal on health:
struct HealHealth
{
    // A copy's health comes from its owner: its own heal changes nothing.
    static bool On(CopyRef, float) noexcept { return false; }
    // This game's actor: healed here, and the heal is told.
    static bool On(OwnedRef aOwned, float aHeal) noexcept
    {
        World::Post(HealthChangeEvent(aOwned->formID, aHeal));
        return true;
    }
};

Hooks::TrampolineOf<35086> RealApplyActorEffect;

void HookApplyActorEffect(ActiveEffect* apThis, Actor* apTarget, float aEffectValue, unsigned int unk1)
{
    const auto* pValueModEffect = Cast<ValueModifierEffect>(apThis);
    if (pValueModEffect && pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue > 0.0f && apTarget &&
        apTarget->GetExtension() && !apTarget->Ask<HealHealth>(aEffectValue))
        return;
    RealApplyActorEffect(apThis, apTarget, aEffectValue, unk1);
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

Hooks::Initializer s_actorCombatHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(37335, RealDamageActor, HookDamageActor);
        HOOK_ID(38627, RealDealDamage, HookDealDamage);
        HOOK_ID(35086, RealApplyActorEffect, HookApplyActorEffect);
        HOOK_ID(38459, RealRegenerateActorValue, HookRegenerateActorValue);
    });
} // namespace
