#include <HookSwitch.h>
#include "TestHarness/Commands.h"

#include <Actor.h>
#include <core/FormIds.h>
#include <Forms/TESForm.h>
#include <Misc/StoryEvents.h>
#include <MinHook.h>

#include <array>
#include <mutex>
#include <vector>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>

// Spikes (docs/research/player-events.md) kept for measuring: the story manager's trace, and probes on the
// engine functions that read the player. The script-engine spikes became engine/Papyrus/GuestScripts.cpp.
namespace TestHarness::PlayerEvents
{
namespace
{
std::mutex s_lock;

// BGSStoryEventManager::AddEvent_Impl (32359): every story event, by its type index (QuestEvents.h).
using TAddEvent = uint32_t(void*, uint32_t, const void*);
TAddEvent* RealAddEvent = nullptr;

// CLOC's raw event, as PlayerCharacter::SetParentCell builds it (32288): its members' layout (StoryEventRules::Layout).
struct LocationChange
{
    uint32_t ActorHandle;  // 00
    uint32_t Pad04;
    TESForm* pOldLocation; // 08
    TESForm* pNewLocation; // 10
};
static_assert(sizeof(LocationChange) == 0x18);

bool s_traceStory = false;
std::vector<std::array<uint32_t, 4>> s_capturedLocationChanges; // (old, new, event id, actor) raised here
std::vector<std::array<uint32_t, 3>> s_outcomes;                 // (event id, code, node or quest) processed here

uint32_t HookAddEvent(void* apThis, uint32_t aIndex, const void* apEvent)
{
    const uint32_t cId = RealAddEvent(apThis, aIndex, apEvent);
    std::scoped_lock _{s_lock};
    if (s_traceStory && apEvent && aIndex == StoryEvents::LocationChangeIndex())
    {
        auto* pEvent = static_cast<const LocationChange*>(apEvent);
        const auto* pActor = TESObjectREFR::GetByHandle(pEvent->ActorHandle);
        s_capturedLocationChanges.push_back({pEvent->pOldLocation ? pEvent->pOldLocation->formID : 0,
                                             pEvent->pNewLocation ? pEvent->pNewLocation->formID : 0, cId, pActor ? pActor->formID : 0});
    }
    return cId;
}

Hooks::Initializer s_storyEventHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(32359, &RealAddEvent, HookAddEvent);
    });

// BGSStoryManager's own log of an event's processing (32374): what each node and quest did with it.
using TStoryLog = void(void*, int32_t, const uint32_t*, TESForm*, TESForm*, bool, float, float);
TStoryLog* RealStoryLog = nullptr;

void HookStoryLog(void* apThis, int32_t aCode, const uint32_t* apEvent, TESForm* apForm, TESForm* apNode, bool aAte, float aA, float aB)
{
    static constexpr const char* cCodes[] = {"started processing", "timed out", "finished", "node passed", "node failed conditions",
                                            "node at max quests", "quest waiting for reset", "quest already run", "quest started",
                                            "quest failed conditions", "quest failed to fill aliases", "quest timed out filling aliases"};
    if (s_traceStory)
    {
        spdlog::info("Story: event {:X} (type {}) {} {:X}", apEvent ? apEvent[0] : 0, apEvent ? apEvent[1] : 0,
                     aCode >= 0 && aCode < 12 ? cCodes[aCode] : "?", apForm && aCode >= 3 ? apForm->formID : 0);
        std::scoped_lock _{s_lock};
        if (apEvent && s_outcomes.size() < 4096)
            s_outcomes.push_back({apEvent[0], static_cast<uint32_t>(aCode), apForm && aCode >= 3 ? apForm->formID : 0});
    }
    RealStoryLog(apThis, aCode, apEvent, apForm, apNode, aAte, aA, aB);
}

Hooks::Initializer s_storyHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(32374, &RealStoryLog, HookStoryLog);
    });

// {"cmd": "story_trace", "on": true}: log the story manager's outcomes and capture the CLOC events raised here;
// returns those captured since the last call as (old location, new location, event id, actor), and each processed
// event's outcomes (32374's codes: 3 node passed, 8 quest started) as (event id, code, node or quest).
nlohmann::json StoryTrace(Harness&, const nlohmann::json& acRequest)
{
    std::scoped_lock _{s_lock};
    s_traceStory = acRequest.value("on", s_traceStory);
    auto captured = nlohmann::json::array();
    for (const auto& [cOld, cNew, cId, cActor] : s_capturedLocationChanges)
        captured.push_back({cOld, cNew, cId, cActor});
    s_capturedLocationChanges.clear();
    auto outcomes = nlohmann::json::array();
    for (const auto& [cId, cCode, cForm] : s_outcomes)
        outcomes.push_back({cId, cCode, cForm});
    s_outcomes.clear();
    return {{"ok", true}, {"captured", captured}, {"outcomes", outcomes}};
}

constexpr Command cCommands[] = {
    {"story_trace", false, &StoryTrace},
};
} // namespace
} // namespace TestHarness::PlayerEvents

namespace TestHarness
{
std::span<const Command> PlayerEventsCommands()
{
    return PlayerEvents::cCommands;
}
} // namespace TestHarness
