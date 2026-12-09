// A copy's magic: its casts are its owner's, checked and paid for there, and its effects are its owner's.
#include <Actor.h>
#include <ActorExtension.h>
#include <Forms/EffectSetting.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Magic/ActorMagicCaster.h>
#include <Magic/MagicTarget.h>
#include <RTTI.h>
#include <Utils.h>
#include <magic/OwnerEffects.h>

namespace
{
// A copy's cast is free, in the two readers of the flag (docs/re/systems/actor-ai-and-copies.md, "A copy's casts").
// The caster's actor is not an argument: the hooks make its token.
void MarkCopyCastFree(ActorMagicCaster* apCaster) noexcept
{
    if (const auto cSide = SideOf(apCaster->pCasterActor); cSide && std::holds_alternative<CopyRef>(*cSide))
        apCaster->uiFlags |= ActorMagicCaster::kSkipCheckCast;
}

// ActorMagicCaster::Update (34143): spends while charging or channelling.
struct CasterUpdate : Hooks::Detour<34143>
{
    static void Hook(ActorMagicCaster* apThis, float aDelta)
    {
        MarkCopyCastFree(apThis);
        Real(apThis, aDelta);
    }
};

struct CheckCast : Hooks::Detour<34145>
{
    static bool Hook(ActorMagicCaster* apThis, MagicItem* apSpell, bool abDualCast, float* apEffectStrength,
                     uint32_t* apReason, bool abUseBaseValueForCost)
    {
        MarkCopyCastFree(apThis);
        return Real(apThis, apSpell, abDualCast, apEffectStrength, apReason, abUseBaseValueForCost);
    }
};

// A copy's owner's effects; none for this game's actor. The target is the MagicTarget's, not an argument: the hooks
// make its token.
std::shared_ptr<const std::vector<OwnerEffects::Held>> CopyEffectsOf(MagicTarget* apTarget) noexcept
{
    const auto cSide = SideOf(apTarget ? apTarget->GetTargetAsActor() : nullptr);
    return cSide && std::holds_alternative<CopyRef>(*cSide)
               ? ExtensionOf(*std::get<CopyRef>(*cSide).Get())->OwnerEffects.load()
               : nullptr;
}

// MagicTarget::HasMagicEffect (34517) / HasMagicEffectWithKeyword (34518) / MagicItem::IsSpellTarget (34513): a copy
// answers with its owner's effects, to scripts, conditions, hazards and plugins alike (copy-contract.md).
struct HasMagicEffect : Hooks::Detour<34517>
{
    static bool Hook(MagicTarget* apThis, EffectSetting* apEffect)
    {
        if (const auto cHeld = CopyEffectsOf(apThis))
            return apEffect && OwnerEffects::Has(*cHeld, apEffect->formID);
        return Real(apThis, apEffect);
    }
};

// A hazard casts only on an actor not under its spell (43987).
struct IsSpellTarget : Hooks::Detour<34513>
{
    static bool Hook(MagicTarget* apThis, MagicItem* apSpell)
    {
        if (const auto cHeld = CopyEffectsOf(apThis))
            return apSpell && OwnerEffects::HasSpell(*cHeld, apSpell->formID);
        return Real(apThis, apSpell);
    }
};

struct HasMagicEffectWithKeyword : Hooks::Detour<34518>
{
    static bool Hook(MagicTarget* apThis, BGSKeyword* apKeyword, MagicItem** appSpell)
    {
        if (const auto cHeld = CopyEffectsOf(apThis))
        {
            const OwnerEffects::Held* pFound =
                apKeyword
                    ? OwnerEffects::WithKeyword(*cHeld,
                                                [apKeyword](uint32_t aId) {
                                                    auto* pEffect = Cast<EffectSetting>(TESForm::GetById(aId));
                                                    return pEffect && pEffect->keywordForm.count > 0 &&
                                                           EngineVirtual(pEffect->keywordForm).Contains(apKeyword);
                                                })
                    : nullptr;
            if (appSpell)
                *appSpell = pFound ? Cast<MagicItem>(TESForm::GetById(pFound->Spell)) : nullptr;
            return pFound != nullptr;
        }
        return Real(apThis, apKeyword, appSpell);
    }
};

Hooks::Initializer s_copyMagicHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<CasterUpdate>();
    Hooks::Install<CheckCast>();
    Hooks::Install<HasMagicEffect>();
    Hooks::Install<HasMagicEffectWithKeyword>();
    Hooks::Install<IsSpellTarget>();
});
} // namespace
