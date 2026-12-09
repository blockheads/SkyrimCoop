#include <ActorStateCalls.h>
#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <characters/ActorPools.h>
#include <AI/AIProcess.h>
#include <Forms/TESNPC.h>
#include <Forms/TESFaction.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <Combat/HitOwnership.h>
#include <Utils.h>
#include <core/FormIds.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/Havok.h>
#include <Forms/TESPackage.h>
#include <CopyPackage.h>
#include <ActorExtension.h>

FactionsPart ActorStateCalls::GetFactions(const Actor& acActor) noexcept
{
    FactionsPart result;

    auto* pNpc = Cast<TESNPC>(acActor.baseForm);
    if (pNpc)
    {
        auto& factions = pNpc->actorData.factions;

        for (auto i = 0u; i < factions.length; ++i)
        {
            Faction faction;

            faction.Id = ToSession(factions[i].faction->formID).value_or(GameId{});
            faction.Rank = factions[i].rank;

            result.NpcFactions.push_back(faction);
        }
    }

    auto* pChanges = Cast<ExtraFactionChanges>(acActor.extraData.GetByType(ExtraDataType::Faction));
    if (pChanges)
    {
        for (auto i = 0u; i < pChanges->entries.length; ++i)
        {
            Faction faction;

            faction.Id = ToSession(pChanges->entries[i].faction->formID).value_or(GameId{});
            faction.Rank = pChanges->entries[i].rank;

            result.ExtraFactions.push_back(faction);
        }
    }

    return result;
}

void ActorStateCalls::SetFactions(Actor& aActor, const FactionsPart& acFactions) noexcept
{
    aActor.RemoveFromAllFactions();

    for (auto& entry : acFactions.NpcFactions)
    {
        auto pForm = aActor.GetById(ToGame(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            aActor.SetFactionRank(pFaction, entry.Rank);
        }
    }

    for (auto& entry : acFactions.ExtraFactions)
    {
        auto pForm = aActor.GetById(ToGame(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            aActor.SetFactionRank(pFaction, entry.Rank);
        }
    }
}

void ActorStateCalls::SetActorValues(Actor& aActor, const ActorValues& acActorValues) noexcept
{
    ActorPools::Restore(acActorValues, [&](uint32_t aId) { return aActor.GetActorValue(aId); },
        [&](uint32_t aId) { return aActor.GetActorTemporaryValue(aId); },
        [&](int32_t aMode, uint32_t aId, float aTarget) {
            aActor.ForceActorValue(static_cast<ActorValueOwner::ForceMode>(aMode), aId, aTarget);
        });
    for (const auto& [cId, cValue] : acActorValues.ActorValuesList)
        if (!ActorPools::IsPool(cId))
            aActor.SetActorValue(cId, cValue);
}

void ActorStateCalls::LinkFurnitureGraphs(Actor& aActor, TESObjectREFR* apFurniture) noexcept
{
    ENGINE_FUNCTION(s_addDependent, 63364);
    ENGINE_FUNCTION(s_removeDependent, 63366);
    const auto cGraphsOf = [](const TESObjectREFR* apObject) {
        BSAnimationGraphManager* pManager = nullptr;
        if (apObject)
            EngineVirtual(apObject->animationGraphHolder).GetBSAnimationGraph(&pManager);
        return GraphReference<BSAnimationGraphManager>(pManager);
    };
    ActorExtension& link = *ExtensionOf(aActor);
    const uint32_t cWanted = apFurniture ? apFurniture->formID : 0;
    const auto cOwn = cGraphsOf(&aActor);
    const auto cFurniture = cGraphsOf(apFurniture);
    if (link.LinkedFurniture == cWanted && link.LinkedOwnGraphs == cOwn.get() && link.LinkedFurnitureGraphs == cFurniture.get())
        return;
    // The old link, on the same manager of its own (a new one starts with none); the list holds the furniture's.
    if (link.LinkedFurnitureGraphs && cOwn && link.LinkedOwnGraphs == cOwn.get())
    {
        auto* pOld = const_cast<BSAnimationGraphManager*>(static_cast<const BSAnimationGraphManager*>(link.LinkedFurnitureGraphs));
        s_removeDependent(cOwn.get(), &pOld);
    }
    link.LinkedFurniture = 0;
    link.LinkedOwnGraphs = link.LinkedFurnitureGraphs = nullptr;
    // Either graph missing (a 3D still loading): linked when it loads (AiStateService::RelinkSeats).
    if (!cOwn || !cFurniture)
        return;
    BSAnimationGraphManager* pNew = cFurniture.get();
    s_addDependent(cOwn.get(), &pNew, true);
    link.LinkedFurniture = cWanted;
    link.LinkedOwnGraphs = cOwn.get();
    link.LinkedFurnitureGraphs = cFurniture.get();
}

// Actor::EndInterruptPackage (37474, true: not its EndDialogue call) clears the package and, with the slot empty, checks for a
// new one (39114): call once the actor is no longer a copy, or HookCheckForNewPackage gives it the do-nothing one back.
void ActorStateCalls::EndReleasedCopyPackage(Actor& aActor) noexcept
{
    const TESPackage* pRunning = aActor.currentProcess ? aActor.currentProcess->currentPackage.package : nullptr;
    if (!pRunning || !CopyPackage::EndsOnRelease(pRunning->packType, pRunning->packFlags))
        return;
    ENGINE_FUNCTION(s_endInterruptPackage, 37474);
    s_endInterruptPackage(&aActor, true);
}

// Actor::InitiateDoNothingPackage (37402): only in high or middle-high process.
void ActorStateCalls::InitiateDoNothingPackage(Actor& aActor) noexcept
{
    ENGINE_FUNCTION(s_initiateDoNothingPackage, 37402);

    const TESPackage* pRunning = aActor.currentProcess ? aActor.currentProcess->currentPackage.package : nullptr;
    if (!(pRunning && pRunning->packType == TESPackage::kDoNothing))
    {
        if (ExtensionOf(aActor)->IsCopy() && aActor.currentProcess)
        {
            // PutCreatedPackage refuses a mount still in its paired transition; copies hold, never run, this package.
            ENGINE_FUNCTION(s_createPackage, 29496);
            ENGINE_FUNCTION(s_fillProcedureType, 29582);
            if (TESPackage* pPackage = CopyPackage::CreateDoNothing([&] { return s_createPackage(TESPackage::kDoNothing); },
                                                                    [&](TESPackage* apPackage) { s_fillProcedureType(apPackage, nullptr); }))
                aActor.PutOwnerPackage(pPackage);
        }
        else
            s_initiateDoNothingPackage(&aActor);
    }
}
