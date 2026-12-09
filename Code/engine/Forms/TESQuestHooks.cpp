#include <Forms/TESQuest.h>
#include <TESObjectREFR.h>

#include <Bridges/PapyrusService.h>

#include <Events/EventDispatcher.h>
#include <Forms/BGSBaseAlias.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <ScopedSet.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Misc.h>
#include <ScriptCalls.h>

namespace
{
// A stage item's callback (StageItemFinishedCallback): slot 1 sends TESQuestStageItemDoneEvent (25234).
struct StageItemCallback // NOLINT(cppcoreguidelines-virtual-class-destructor): the engine's vtable has Destroy instead
{
    virtual void Destroy(bool aFree) = 0;
    virtual void Run() = 0;
};

// Set while SetStageWithoutFragments runs: the stage's events are sent on this thread (25260).
thread_local bool s_skipFragments = false;

// The Papyrus VM's TESQuestStageEvent sink (53987): runs the item's fragment, then its callback; an item
// without a fragment gets the callback at once.
struct QuestStageEventSink : Hooks::Detour<53987>
{
    static uint32_t Hook(void* apThis, const TESQuestStageEvent* apEvent, void* apSource)
    {
        if (s_skipFragments && apEvent)
        {
            if (apEvent->callback)
                static_cast<StageItemCallback*>(apEvent->callback)->Run();
            return 0; // BSEventNotifyControl::kContinue
        }
        return Real(apThis, apEvent, apSource);
    }
};

Hooks::Initializer s_questInitHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<QuestStageEventSink>();
    });
} // namespace

bool ScriptCalls::SetStageWithoutFragments(TESQuest& aQuest, uint16_t aStage) noexcept
{
    const ScopedSet cScope(s_skipFragments, true);
    return aQuest.SetStage(aStage);
}
