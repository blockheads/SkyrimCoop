// A copy's actor values come from its owner: its own engine neither heals nor regenerates them.
#include <Actor.h>
#include <Effects/InvisibilityEffect.h>
#include <Effects/ValueModifierEffect.h>
#include <Forms/ActorValueInfo.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>

namespace
{
// ValueModifierEffect 35086: an effect puts its value on its target. A heal on health changes nothing on a copy.
struct ApplyActorEffect : Hooks::OnCopy<35086>
{
    static void Hook(ActiveEffect* apThis, CopyRef aCopy, float aEffectValue, unsigned int aUnk1)
    {
        if (!HealsHealth(apThis, aEffectValue))
            Real(apThis, aCopy.Get(), aEffectValue, aUnk1);
    }
};

// The passive regeneration of health (24), magicka (25) and stamina (26), every frame (38451-38453). Upstream hooked
// 37448, Actor::GetSubmergedLevel, here since its 2021 AE port; see docs/re/systems/actor-values.md.
struct RegenerateActorValue : Hooks::OnCopy<38459>
{
    static void Hook(CopyRef, int32_t, float) {}
};

// InvisibilityEffect::Finish (34370): a copy's invisibility goes at once (its actor value does not update in time).
// Its target is the effect's, not an argument: the hook makes its token.
struct FinishInvisibility : Hooks::Detour<34370>
{
    static void Hook(InvisibilityEffect* apThis)
    {
        if (apThis && apThis->pTarget)
            if (const auto cSide = SideOf(apThis->pTarget->GetTargetAsActor()); cSide && std::holds_alternative<CopyRef>(*cSide))
                std::get<CopyRef>(*cSide)->SetActorValue(ActorValueInfo::kInvisibility, 0.f);
        Real(apThis);
    }
};

Hooks::Initializer s_copyValueHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<ApplyActorEffect>();
        Hooks::Install<RegenerateActorValue>();
        Hooks::Install<FinishInvisibility>();
    });
} // namespace
