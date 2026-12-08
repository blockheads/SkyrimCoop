#include "Magic/ActorMagicCaster.h"
#include <magic/CastingSafety.h>

#include <magic/SpellCastEvent.h>
#include <magic/InterruptCastEvent.h>

#include <Actor.h>
#include <ActorExtension.h>

#include <core/World.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>


namespace
{
Hooks::TrampolineOf<34144> RealSpellCast;

void HookSpellCast(ActorMagicCaster* apThis, bool abSuccess, int32_t auiTargetCount, MagicItem* apSpell)
{
    spdlog::debug("HookSpellCast, abSuccess: {}, auiTargetCount: {}, apSpell: {:X}", abSuccess, auiTargetCount, reinterpret_cast<uintptr_t>(apSpell));

    // SpellCast (34144) accepts a missing actor or spell and falls back to the current spell.
    auto* pActor = apThis->pCasterActor;
    const auto* pExtension = CastingSafety::ExtensionOf(pActor);
    const auto* pSpell = CastingSafety::SpellFor(*apThis, apSpell);
    if (!abSuccess || !pActor || !pSpell || !pExtension)
    {
        RealSpellCast(apThis, abSuccess, auiTargetCount, apSpell);
        return;
    }
    if (pExtension->IsCopy())
        return;

    uint32_t targetFormId = 0;

    if (apThis->hDesiredTarget)
    {
        const TESObjectREFR* pDesiredTarget = TESObjectREFR::GetByHandle(apThis->hDesiredTarget.handle.iBits);
        if (pDesiredTarget)
        {
            targetFormId = pDesiredTarget->formID;
        }
    }

    World::Post(SpellCastEvent(pActor->formID, pSpell->formID, targetFormId,
                                                   static_cast<uint32_t>(apThis->GetCastingSource()),
                                                   apThis->GetIsDualCasting(), pActor->GetNiNode() != nullptr));

    RealSpellCast(apThis, abSuccess, auiTargetCount, apSpell);
}

Hooks::TrampolineOf<34140> RealInterruptCast;

void HookInterruptCast(ActorMagicCaster* apThis, bool abRefund)
{
    auto* pActor = apThis->pCasterActor;
    const ActorExtension* pExtended = CastingSafety::ExtensionOf(pActor);

    if (pExtended && pExtended->IsLocal())
        World::Post(InterruptCastEvent(apThis->pCasterActor->formID, static_cast<uint32_t>(apThis->eCastingSource)));

    RealInterruptCast(apThis, abRefund);
}

// A copy's cast is its owner's, checked and paid for there: free, in the two readers of the flag
// (docs/re/systems/actor-ai-and-copies.md, "A copy's casts").
void MarkCopyCastFree(ActorMagicCaster* apCaster) noexcept
{
    const auto* pExtension = CastingSafety::ExtensionOf(apCaster->pCasterActor);
    if (pExtension && pExtension->IsCopy())
        apCaster->uiFlags |= ActorMagicCaster::kSkipCheckCast;
}

// ActorMagicCaster::Update (34143): spends while charging or channelling.
Hooks::TrampolineOf<34143> RealCasterUpdate;

void HookCasterUpdate(ActorMagicCaster* apThis, float aDelta)
{
    MarkCopyCastFree(apThis);
    RealCasterUpdate(apThis, aDelta);
}

Hooks::TrampolineOf<34145> RealCheckCast;

bool HookCheckCast(ActorMagicCaster* apThis, MagicItem* apSpell, bool abDualCast, float* apEffectStrength, uint32_t* apReason, bool abUseBaseValueForCost)
{
    MarkCopyCastFree(apThis);
    return RealCheckCast(apThis, apSpell, abDualCast, apEffectStrength, apReason, abUseBaseValueForCost);
}

Hooks::Initializer s_actorMagicCasterHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(34144, RealSpellCast, HookSpellCast);
        HOOK_ID(34140, RealInterruptCast, HookInterruptCast);
        HOOK_ID(34143, RealCasterUpdate, HookCasterUpdate);
        HOOK_ID(34145, RealCheckCast, HookCheckCast);
    });
} // namespace
