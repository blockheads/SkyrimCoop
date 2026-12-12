#include <DirectCall.h>
#include <Events.h>
#include <Functions/Forms.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Quests.h>
#include <RuntimeVersion.h>
#include <atomic>
#include <iterator>
#include <spdlog/spdlog.h>
#include <utility>

namespace Hooks
{
namespace
{
QuestCallbacks s_calls{};
bool s_watching{};

void Changed(const TESQuest* apQuest)
{
    if (apQuest && s_calls.changed)
        s_calls.changed(apQuest->formID);
}

struct StartStop final : BSTEventSink<TESQuestStartStopEvent>
{
    BSTEventResult OnEvent(const TESQuestStartStopEvent* apEvent,
                           const EventDispatcher<TESQuestStartStopEvent>*) override
    {
        if (apEvent && s_calls.changed)
            s_calls.changed(apEvent->formId);
        return BSTEventResult::kOk;
    }
} s_status;

struct Move final : BSTEventSink<TESMoveAttachDetachEvent>
{
    BSTEventResult OnEvent(const TESMoveAttachDetachEvent* apEvent,
                           const EventDispatcher<TESMoveAttachDetachEvent>*) override
    {
        if (apEvent && apEvent->movedRef && s_calls.moved)
            s_calls.moved(apEvent->movedRef->formID);
        return BSTEventResult::kOk;
    }
} s_move;

struct Objective final : BSTEventSink<ObjectiveEvent>
{
    BSTEventResult OnEvent(const ObjectiveEvent* apEvent, const EventDispatcher<ObjectiveEvent>*) override
    {
        if (apEvent && s_calls.objective)
            s_calls.objective(*apEvent);
        return BSTEventResult::kOk;
    }
} s_objective;

bool Refused(const TESQuest* apQuest)
{
    return apQuest && s_calls.refuseWrite && s_calls.refuseWrite(apQuest->formID);
}

// A quest already present in the save can still be on the story manager's lists.
template <uint32_t Id> struct QuestStep : Detour<Id>
{
    static void Hook(TESQuest* apQuest)
    {
        if (!Refused(apQuest))
            Detour<Id>::Real(apQuest);
    }
};

template <uint32_t Id> struct QueueQuest : Detour<Id>
{
    static void Hook(void* apTeller, TESQuest* apQuest)
    {
        if (!Refused(apQuest))
            Detour<Id>::Real(apTeller, apQuest);
    }
};

struct Reset : Detour<25014>
{
    static void Hook(TESQuest* apQuest)
    {
        if (!Refused(apQuest))
        {
            Real(apQuest);
            Changed(apQuest);
        }
    }
};

template <uint32_t Id> struct Clear : Detour<Id>
{
    static void Hook(TESQuest* apQuest, BGSBaseAlias* apAlias)
    {
        if (!Refused(apQuest))
        {
            Detour<Id>::Real(apQuest, apAlias);
            Changed(apQuest);
        }
    }
};

template <uint32_t Id, class T> struct Force : Detour<Id>
{
    static void Hook(TESQuest* apQuest, uint32_t aSlot, T* apFill)
    {
        if (!Refused(apQuest))
        {
            Detour<Id>::Real(apQuest, aSlot, apFill);
            Changed(apQuest);
        }
    }
};

struct SetStage : Detour<25004>
{
    static bool Hook(TESQuest* apQuest, uint16_t aStage)
    {
        return !Refused(apQuest) && Real(apQuest, aStage);
    }
};

// Queued quest starts can enter directly here without either EnsureQuestStarted or the story visitor.
struct FillAliases : Detour<25048>
{
    static bool Hook(TESQuest* apQuest, void* apEvent, void* apData, bool* apResult)
    {
        if (!Refused(apQuest))
            return Real(apQuest, apEvent, apData, apResult);
        if (apResult)
            *apResult = false;
        return false;
    }
};

struct EnsureStarted : Detour<25003>
{
    static bool Hook(TESQuest* apQuest, bool* apStarted, bool aNow)
    {
        if (Refused(apQuest))
        {
            if (apStarted)
                *apStarted = false;
            return false;
        }
        return Real(apQuest, apStarted, aNow);
    }
};

#if COOP_TEST_HARNESS
std::atomic<const QuestTrace*> s_trace;

struct FindFragment : Detour<53429>
{
    static bool Hook(void* apMap, uint32_t aQuest, uint32_t aStage, uint32_t aItem, void* apScript, void* apFunction)
    {
        const bool found = Real(apMap, aQuest, aStage, aItem, apScript, apFunction);
        if (const auto* trace = s_trace.load(); trace && found)
            trace->fragment(aQuest);
        return found;
    }
};
#endif

// A plugin can wrap any one of these calls independently. Keep its target per site and let
// the original read finish before substituting a displayed slot. All other callers stay native.
using Handle = BSPointerHandle<TESObjectREFR>;
Engine::SignatureOf<25066>* s_reference[std::size(SkyrimRuntime::QuestReferences)]{};
Engine::SignatureOf<25067>* s_location[std::size(SkyrimRuntime::QuestLocations)]{};

#if COOP_TEST_HARNESS
template <size_t I> void TraceReference(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle)
{
    if constexpr (SkyrimRuntime::QuestReferences[I].marker)
        if (const auto* trace = s_trace.load())
            trace->target(aQuest, aSlot, aHandle);
}
#endif

template <size_t I> Handle* ReadReference(TESQuest* apQuest, Handle* apOut, uint32_t aSlot)
{
    auto* result = s_reference[I](apQuest, apOut, aSlot);
    if (!s_calls.reference || !apQuest || !apOut || result != apOut)
        return result;
    const auto shown = s_calls.reference(apQuest->formID, aSlot);
    if (!shown)
        return result;
    apOut->handle.iBits = *shown;
#if COOP_TEST_HARNESS
    TraceReference<I>(apQuest->formID, aSlot, *shown);
#endif
    return result;
}

template <size_t I> BGSLocation* ReadLocation(TESQuest* apQuest, uint32_t aSlot)
{
    auto* result = s_location[I](apQuest, aSlot);
    if (s_calls.location && apQuest)
        if (const auto shown = s_calls.location(apQuest->formID, aSlot))
            return *shown;
    return result;
}

// The runtime table identifies the getter call site. Its current target may already be another plugin's
// trampoline. Preserve that chain. A direct call alone cannot identify the getter on an unknown build.
template <class Fn> void Redirect(SkyrimRuntime::AliasRead aSite, Fn*& aPrevious, Fn* apHook)
{
    const VersionDbPtr<uint8_t> caller(aSite.id);
    const auto* base = caller.Get();
    if (!base || !DirectCall::Target(base + aSite.offset))
    {
        spdlog::warn("Quest alias read at {}+{:#x} is no longer a direct call. Skipping it.", aSite.id, aSite.offset);
        return;
    }
    SwapCall(base + aSite.offset, aPrevious, apHook);
}

template <size_t... R, size_t... L> void SwapReaders(std::index_sequence<R...>, std::index_sequence<L...>)
{
    (Redirect(SkyrimRuntime::QuestReferences[R], s_reference[R], &ReadReference<R>), ...);
    (Redirect(SkyrimRuntime::QuestLocations[L], s_location[L], &ReadLocation<L>), ...);
}

struct Stage : Detour<53987>
{
    static uint32_t Hook(void* apVm, const TESQuestStageEvent* apEvent, void* apSource)
    {
        const bool skipped = apEvent && s_calls.stage && s_calls.stage(*apEvent);
#if COOP_TEST_HARNESS
        if (const auto* trace = s_trace.load(); trace && apEvent)
            trace->stage(apEvent->formId, skipped);
#endif
        return skipped ? 0 : Real(apVm, apEvent, apSource);
    }
};

struct Build : Detour<32330>
{
    static BGSStoryEvent* Hook(BGSStoryEvent* apEvent, uint32_t aIndex, const void* apRaw)
    {
        auto* event = Real(apEvent, aIndex, apRaw);
        if (event && s_calls.queued)
            s_calls.queued(*event);
        return event;
    }
};

struct Visit : Detour<32372>
{
    static uint64_t Invoke(void* apManager, const BGSStoryEvent* apEvent, void* apTimer, bool* apTimedOut, bool* apA,
                           bool* apB, void* apQuests)
    {
#if COOP_TEST_HARNESS
        if (const auto* trace = s_trace.load(); trace && apEvent)
            trace->visit(*apEvent, true);
#endif
        return Real(apManager, apEvent, apTimer, apTimedOut, apA, apB, apQuests);
    }

    static uint64_t Hook(void* apManager, const BGSStoryEvent* apEvent, void* apTimer, bool* apTimedOut, bool* apA,
                         bool* apB, void* apQuests)
    {
#if COOP_TEST_HARNESS
        if (const auto* trace = s_trace.load(); trace && apEvent)
            trace->visit(*apEvent, false);
#endif
        if (s_calls.visit)
            return s_calls.visit(apManager, apEvent, apTimer, apTimedOut, apA, apB, apQuests, &Invoke);
        return Invoke(apManager, apEvent, apTimer, apTimedOut, apA, apB, apQuests);
    }
};

Initializer s_quests([] {
    const HookGate gate(__FILE__);
    if (PatchesSuppressed())
        return;
    if constexpr (SkyrimRuntime::QuestReaders)
        SwapReaders(std::make_index_sequence<std::size(s_reference)>{},
                    std::make_index_sequence<std::size(s_location)>{});
    Install<QueueQuest<32485>>();
    Install<QueueQuest<32486>>();
    Install<QuestStep<25000>>();
    Install<QuestStep<25001>>();
    Install<QuestStep<25015>>();
    Install<QuestStep<25049>>();
    Install<Reset>();
    Install<Clear<25051>>();
    Install<Force<25052, TESObjectREFR>>();
    Install<Clear<25053>>();
    Install<Force<25054, BGSLocation>>();
    Install<EnsureStarted>();
    Install<SetStage>();
    Install<FillAliases>();
    Install<Stage>();
    Install<Build>();
    Install<Visit>();
#if COOP_TEST_HARNESS
    Install<FindFragment>();
#endif
});
} // namespace

#if COOP_TEST_HARNESS
void SetQuestTrace(const QuestTrace* apTrace)
{
    s_trace.store(apTrace);
}
#endif

void SetQuestCallbacks(QuestCallbacks aCallbacks)
{
    s_calls = aCallbacks;
}

void WatchQuests(bool aOn)
{
    if (aOn == s_watching)
        return;
    auto* events = EventDispatcherManager::Get();
    ENGINE_FUNCTION(source, 23951);
    auto* objectives = source();
    if (!events || !objectives)
        return;
    s_watching = aOn;
    if (aOn)
    {
        events->questStartStopEvent.RegisterSink(&s_status);
        events->moveAttachDetachEvent.RegisterSink(&s_move);
        objectives->RegisterSink(&s_objective);
    }
    else
    {
        events->questStartStopEvent.UnRegisterSink(&s_status);
        events->moveAttachDetachEvent.UnRegisterSink(&s_move);
        objectives->UnRegisterSink(&s_objective);
    }
}
} // namespace Hooks
