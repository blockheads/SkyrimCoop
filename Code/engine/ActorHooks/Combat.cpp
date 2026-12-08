// Actor's combat hooks: damage, a blow, an effect's heal.
#include <Hooks/Sides.h>
#include <References.h>
#include <animation/ReplayState.h>
#include <core/World.h>

#include <actorstate/HealthChangeEvent.h>
#include <combat/HitEvent.h>

#include <Effects/ValueModifierEffect.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>

namespace
{
// Actor::DoDamage (37335): this game's actor takes the damage, and it is told (combat-damage.md).
struct DoDamage : Hooks::OnOwned<37335>
{
    static bool Hook(OwnedRef aOwned, float aDamage, Actor* apHitter, bool aDontAdjustDifficulty)
    {
        if (apHitter)
            World::Post(HitEvent(apHitter->formID, aOwned->formID));
        World::Post(HealthChangeEvent(aOwned->formID, -GameplayFormulas::CalculateRealDamage(aOwned.Get(), aDamage, aDontAdjustDifficulty)));
        return Real(aOwned.Get(), aDamage, apHitter, aDontAdjustDifficulty);
    }
};

// DealDamage 38627 (Precision's name; void: its early returns leave RAX unset): one weapon hit on its chosen target. A
// blow from its pair's clip after the pair yielded lands nowhere (ReplayState::CancelledBlow).
struct DealDamage : Hooks::OnOwned<38627>
{
    static void Hook(OwnedRef aOwned, Actor* apTarget, void* apArrow, bool aLeftHand)
    {
        if (apTarget && ReplayState::CancelledBlow(World::FrameTick() < aOwned->GetExtension()->ClashUntil))
        {
            spdlog::debug("{:X}'s blow on {:X} dropped: its pair yielded", aOwned->formID, apTarget->formID);
            return;
        }
        Real(aOwned.Get(), apTarget, apArrow, aLeftHand);
    }
};

// ValueModifierEffect 35086: an effect puts its value on its target. A heal on health is told.
struct ApplyActorEffect : Hooks::OnOwned<35086>
{
    static void Hook(ActiveEffect* apThis, OwnedRef aOwned, float aEffectValue, unsigned int aUnk1)
    {
        if (HealsHealth(apThis, aEffectValue))
            World::Post(HealthChangeEvent(aOwned->formID, aEffectValue));
        Real(apThis, aOwned.Get(), aEffectValue, aUnk1);
    }
};

Hooks::Initializer s_actorCombatHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<DoDamage>();
        Hooks::Install<DealDamage>();
        Hooks::Install<ApplyActorEffect>();
    });
} // namespace
