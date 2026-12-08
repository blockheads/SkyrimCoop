#include <Forms/TESQuest.h>
#include <TESObjectREFR.h>

#include <Bridges/PapyrusService.h>

#include <items/Overrides.h>
#include <Events/EventDispatcher.h>
#include <Forms/BGSBaseAlias.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <core/World.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <ScopedSet.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Misc.h>

TESObjectREFR* TESQuest::GetAliasedRef(uint32_t aAliasID) noexcept
{
    ENGINE_FUNCTION(getAliasedRef, 25066);

    BSPointerHandle<TESObjectREFR> result{};
    getAliasedRef(this, &result, aAliasID);

    return TESObjectREFR::GetByHandle(result.handle.iBits);
}

void TESQuest::SetCompleted(bool aCompleted)
{
    ENGINE_FUNCTION(SetCompleted, 24991);
    SetCompleted(this, aCompleted);
}

BGSBaseAlias* TESQuest::GetRefAlias(uint32_t aAliasId) noexcept
{
    ENGINE_FUNCTION(getRefAlias, 25042);
    return getRefAlias(this, aAliasId);
}

void TESQuest::ForceRefIntoAlias(uint32_t aAliasId, TESObjectREFR* apRef) noexcept
{
    ENGINE_FUNCTION(forceRefIntoAlias, 25052);
    forceRefIntoAlias(this, aAliasId, apRef);
}

void TESQuest::ClearRefAlias(BGSBaseAlias* apAlias) noexcept
{
    ENGINE_FUNCTION(clearRefAlias, 25051);
    clearRefAlias(this, apAlias);
}

BGSBaseAlias* TESQuest::GetAlias(uint32_t aAliasId) noexcept
{
    for (BGSBaseAlias* pAlias : aliases)
        if (pAlias && pAlias->aliasId == aAliasId)
            return pAlias;
    return nullptr;
}

BGSLocation* TESQuest::GetAliasedLocation(uint32_t aAliasId) noexcept
{
    ENGINE_FUNCTION(getAliasedLocation, 25067);
    return getAliasedLocation(this, aAliasId);
}

void TESQuest::ForceLocationIntoAlias(uint32_t aAliasId, BGSLocation* apLocation) noexcept
{
    ENGINE_FUNCTION(forceLocationIntoAlias, 25054);
    forceLocationIntoAlias(this, aAliasId, apLocation);
}

void TESQuest::ClearLocationAlias(BGSBaseAlias* apAlias) noexcept
{
    ENGINE_FUNCTION(clearLocationAlias, 25053);
    clearLocationAlias(this, apAlias);
}

TESQuest::Stage* TESQuest::GetStage(uint16_t aIndex) noexcept
{
    for (Stage* pStage : stages)
        if (pStage && pStage->stageIndex == aIndex)
            return pStage;
    return nullptr;
}

void TESQuest::SetFailed(bool aFailed) noexcept
{
    ENGINE_FUNCTION(setFailed, 24988);
    setFailed(this, aFailed);
}

void TESQuest::LoadDialogue() noexcept
{
    ENGINE_FUNCTION(loadDialogue, 25086);
    loadDialogue(this);
}

void TESQuest::Objective::SetState(uint8_t aState) noexcept
{
    ENGINE_FUNCTION(setState, 23933);
    setState(this, aState);
}

bool TESQuest::SetStage(uint16_t newStage)
{
    ENGINE_FUNCTION(SetStage, 25004);
    return SetStage(this, newStage);
}

namespace
{
// A stage item's callback (StageItemFinishedCallback): slot 1 sends TESQuestStageItemDoneEvent (25234).
struct StageItemCallback // NOLINT(cppcoreguidelines-virtual-class-destructor): the engine's vtable has Destroy instead
{
    virtual void Destroy(bool aFree) = 0;
    virtual void Run() = 0;
};

// The Papyrus VM's TESQuestStageEvent sink (53987): runs the item's fragment, then its callback; an item
// without a fragment gets the callback at once.
Hooks::TrampolineOf<53987> RealQuestStageEventSink;

// Set while SetStageWithoutFragments runs: the stage's events are sent on this thread (25260).
thread_local bool s_skipFragments = false;

uint32_t HookQuestStageEventSink(void* apThis, const TESQuestStageEvent* apEvent, void* apSource)
{
    if (s_skipFragments && apEvent)
    {
        if (apEvent->callback)
            static_cast<StageItemCallback*>(apEvent->callback)->Run();
        return 0; // BSEventNotifyControl::kContinue
    }
    return RealQuestStageEventSink(apThis, apEvent, apSource);
}
} // namespace

bool TESQuest::SetStageWithoutFragments(uint16_t aStage) noexcept
{
    const ScopedSet cScope(s_skipFragments, true);
    return SetStage(aStage);
}

namespace
{
Hooks::Initializer s_questInitHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(53987, RealQuestStageEventSink, HookQuestStageEventSink);
    });
} // namespace
