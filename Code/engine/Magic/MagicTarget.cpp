#include "Magic/MagicTarget.h"
#include <magic/CastingSafety.h>

#include <Actor.h>
#include <ActorExtension.h>
#include <core/World.h>
#include "Magic/EffectItem.h"


#include <combat/AddTargetEvent.h>
#include <combat/HitEvent.h>
#include <magic/SummonEvent.h>
#include <GuestNpcs.h>

#include <items/Overrides.h>
#include <PlayerCharacter.h>

#include <Effects/ActiveEffect.h>
#include <Misc/JudgedFor.h>
#include <TESObjectREFR.h>
#include <Papyrus/GuestScripts.h>
#include <Combat/HitOwnership.h>
#include <magic/EffectRules.h>
#include <magic/OwnerEffects.h>
#include <Projectiles/Projectile.h>
#include <Utils.h>
#include <Forms/EffectSetting.h>
#include <HookSwitch.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <MagicCalls.h>
#include <CombatCalls.h>


namespace
{
// Another player's character as a spell's caster: its game's player, for that spell's conditions (conditions.md,
// "A spell from another player's character").
TESObjectREFR* PlayerCaster(TESObjectREFR* apCaster) noexcept
{
    auto* pActor = Cast<Actor>(apCaster);
    return pActor && pActor->GetExtension()->IsOtherPlayer() ? pActor : nullptr;
}

// MagicTarget::AddTarget (34526): reads the landing, EffectRules::Of decides (magic/EffectRules.h).
struct AddTarget : Hooks::Detour<34526>
{
    static bool Hook(MagicTarget* apThis, MagicTarget::AddTargetData& arData)
    {
        Actor* pTargetActor = apThis->GetTargetAsActor();
        spdlog::trace("HookAddTarget: target {:X}, caster {:X}, spell {:X}", pTargetActor ? pTargetActor->formID : 0,
                      arData.pCaster ? arData.pCaster->formID : 0, arData.pSpell ? arData.pSpell->formID : 0);
        if (!pTargetActor)
            return Real(apThis, arData);

        Actor* pCasterActor = Cast<Actor>(arData.pCaster);
        const bool cForbidden = MagicCalls::IsForbiddenEffect(arData, pTargetActor);

        // A spell's own facts are read only where the rule uses them.
        const bool cPassed = cForbidden || ScopedSpellCastOverride::IsOverriden();
        const auto cVerdict = EffectRules::Of({
            .Target = HitRules::PartyOf(pTargetActor),
            .Caster = HitRules::PartyOf(pCasterActor),
            .TargetIsThisPlayer = pTargetActor == PlayerCharacter::Get(),
            .CasterIsTarget = pCasterActor == pTargetActor,
            .Guest = GuestNpcs::Session() != 0,
            .Hosting = World::Hosts(),
            .Forbidden = cForbidden,
            .Overridden = cPassed && !cForbidden,
            .Summon = !cPassed && arData.pEffectItem->IsSummonEffect(),
            .Shared = !cPassed && MagicCalls::ShouldSync(arData),
            .Healing = !cPassed && arData.pSpell->IsHealingSpell(),
            .Buff = !cPassed && arData.pSpell->IsBuffSpell(),
            .WorldImpact = CombatCalls::WorldImpact(),
            .ScriptFor = GuestScripts::NativeGuest(),
        });

        if (cVerdict.AskOwner)
        {
            AddTargetEvent addTargetEvent{};
            addTargetEvent.TargetID = pTargetActor->formID;
            addTargetEvent.CasterID = pCasterActor ? pCasterActor->formID : 0;
            addTargetEvent.SpellID = arData.pSpell->formID;
            addTargetEvent.EffectID = arData.pEffectItem->pEffectSetting->formID;
            addTargetEvent.Magnitude = arData.fMagnitude;
            addTargetEvent.IsDualCasting = arData.bDualCast;
            if (cVerdict.HealPerks)
            {
                addTargetEvent.ApplyHealPerkBonus = pCasterActor->HasPerk(0x581f8);
                addTargetEvent.ApplyStaminaPerkBonus = pCasterActor->HasPerk(0x581f9);
            }
            World::Post(addTargetEvent);
        }
        if (cVerdict.Hit)
            World::Post(HitEvent(pCasterActor->formID, pTargetActor->formID));
        if (!cVerdict.Apply)
            return false;

        if (!cVerdict.Summon)
            return Real(apThis, arData);
        // Read before the engine's call, which may change arData.
        const SummonEvent cSummon{arData.pSpell->formID, arData.pEffectItem->pEffectSetting->formID, arData.fMagnitude,
                                  {arData.ExplosionLocation.x, arData.ExplosionLocation.y, arData.ExplosionLocation.z}, arData.bDualCast};
        const bool cTaken = Real(apThis, arData);
        if (cTaken)
            World::Post(cSummon);
        return cTaken;
    }

    // Skyrim's own add, past this hook: no verdict asked (MagicTarget::AddTarget, the owner's verdicted effect).
    static bool Plain(MagicTarget* apThis, MagicTarget::AddTargetData& arData)
    {
        return Real(apThis, arData);
    }
};

// Set while MagicTarget::AddTarget runs with a heal's or a stamina perk's bonus.
thread_local bool s_applyHealPerkBonus = false;
thread_local bool s_applyStaminaPerkBonus = false;

struct AdjustForPerks : Hooks::Detour<34053>
{
    static void Hook(ActiveEffect* apThis, Actor* apCaster, MagicTarget* apTarget)
    {
        Real(apThis, apCaster, apTarget);

        if (s_applyHealPerkBonus)
            apThis->fMagnitude *= 1.5f;
    }
};

struct HasPerk : Hooks::Detour<21622>
{
    static bool Hook(Actor* apThis, TESForm* apPerk, void* apUnk1, double* afReturnValue)
    {
        const auto* pExtension = CastingSafety::ExtensionOf(apThis);
        if (pExtension && pExtension->IsOtherPlayer() && apPerk && apPerk->formID == 0x581f9 && s_applyStaminaPerkBonus)
        {
            if (afReturnValue)
                *afReturnValue = 1.0;
            return true;
        }

        return Real(apThis, apPerk, apUnk1, afReturnValue);
    }
};

// ActiveEffect::EvaluateEntryConditions (34062): a lasting effect's entry conditions, re-read on its owner's game with
// its caster; another player's character is judged as the player there too.
struct EvaluateEntryConditions : Hooks::Detour<34062>
{
    static void Hook(ActiveEffect* apThis, float aDelta, bool aForce)
    {
        constexpr uint32_t cHasConditions = 0x80;
        if (!(apThis->uiFlags & cHasConditions) && !apThis->pDisplacementSpell)
            return Real(apThis, aDelta, aForce);
        TESObjectREFR* pCaster = PlayerCaster(TESObjectREFR::GetByHandle(apThis->hCaster));
        if (!pCaster)
            return Real(apThis, aDelta, aForce);
        const JudgedFor::Scope cJudged(pCaster, JudgedFor::Mode::kCaster);
        Real(apThis, aDelta, aForce);
    }
};

Hooks::Initializer s_magicTargetHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<AddTarget>();
    Hooks::Install<AdjustForPerks>();
    Hooks::Install<HasPerk>();
    Hooks::Install<EvaluateEntryConditions>();
});
} // namespace

bool MagicCalls::AddTarget(MagicTarget& aTarget, MagicTarget::AddTargetData& arData, bool aApplyHealPerkBonus, bool aApplyStaminaPerkBonus) noexcept
{
    const ScopedSet cHealBonus(s_applyHealPerkBonus, aApplyHealPerkBonus);
    const ScopedSet cStaminaBonus(s_applyStaminaPerkBonus, aApplyStaminaPerkBonus);
    // The add check's conditions (34525) judge another player's character as the player who cast it.
    std::optional<JudgedFor::Scope> judged;
    if (TESObjectREFR* pCaster = PlayerCaster(arData.pCaster))
        judged.emplace(pCaster, JudgedFor::Mode::kCaster);
    return ::AddTarget::Plain(&aTarget, arData);
}

bool MagicCalls::ShouldSync(const MagicTarget::AddTargetData& acData)
{
    return !acData.pEffectItem->IsSummonEffect() && !acData.pSpell->IsInvisibilitySpell() && !acData.pSpell->IsWardSpell();
}

// Some effects are player specific, and do not need to be synced.
bool MagicCalls::IsForbiddenEffect(const MagicTarget::AddTargetData& acData, Actor* apTarget)
{
    if (apTarget != PlayerCharacter::Get())
        return false;

    return acData.pEffectItem->IsNightVisionEffect();
}

Actor* MagicTarget::GetTargetAsActor()
{
    ENGINE_FUNCTION(getTargetAsActor, 34529);
    return getTargetAsActor(this);
}
