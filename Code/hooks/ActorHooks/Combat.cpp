// Actor's combat hooks: damage, a blow, an effect's heal.
#include <Hooks/Sides.h>
#include <References.h>
#include <animation/ReplayState.h>
#include <core/World.h>

#include <actorstate/HealthChangeEvent.h>

#include <Effects/ValueModifierEffect.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <ActorExtension.h>

namespace
{
// Actor::DoDamage (37335): this game's actor takes the damage, and it is told (combat-damage.md).
struct DoDamage : Hooks::OnOwned<37335>
{
    static bool Hook(OwnedRef aOwned, float aDamage, Actor* apHitter, bool aDontAdjustDifficulty)
    {
        World::Post(HealthChangeEvent(aOwned->formID, -GameplayFormulas::CalculateRealDamage(aOwned.Get(), aDamage, aDontAdjustDifficulty)));
        return Real(aOwned.Get(), aDamage, apHitter, aDontAdjustDifficulty);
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
        Hooks::Install<ApplyActorEffect>();
    });
} // namespace
