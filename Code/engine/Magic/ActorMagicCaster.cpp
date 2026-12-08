#include "Magic/ActorMagicCaster.h"
#include <magic/CastingSafety.h>

#include <magic/SpellCastEvent.h>
#include <magic/InterruptCastEvent.h>

#include <Actor.h>
#include <ActorExtension.h>

#include <core/World.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>


namespace
{
struct SpellCast : Hooks::Detour<34144>
{
    static void Hook(ActorMagicCaster* apThis, bool abSuccess, int32_t auiTargetCount, MagicItem* apSpell)
    {
        spdlog::debug("HookSpellCast, abSuccess: {}, auiTargetCount: {}, apSpell: {:X}", abSuccess, auiTargetCount, reinterpret_cast<uintptr_t>(apSpell));

        // SpellCast (34144) accepts a missing actor or spell and falls back to the current spell.
        auto* pActor = apThis->pCasterActor;
        const auto* pExtension = CastingSafety::ExtensionOf(pActor);
        const auto* pSpell = CastingSafety::SpellFor(*apThis, apSpell);
        if (!abSuccess || !pActor || !pSpell || !pExtension)
        {
            Real(apThis, abSuccess, auiTargetCount, apSpell);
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

        Real(apThis, abSuccess, auiTargetCount, apSpell);
    }
};

struct InterruptCast : Hooks::Detour<34140>
{
    static void Hook(ActorMagicCaster* apThis, bool abRefund)
    {
        // This game's caster's interrupt is sent; the caster is not an argument: its token is made here.
        if (const auto cSide = SideOf(apThis->pCasterActor); cSide && std::holds_alternative<OwnedRef>(*cSide))
            World::Post(InterruptCastEvent(apThis->pCasterActor->formID, static_cast<uint32_t>(apThis->eCastingSource)));

        Real(apThis, abRefund);
    }
};

Hooks::Initializer s_actorMagicCasterHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SpellCast>();
        Hooks::Install<InterruptCast>();
    });
} // namespace
