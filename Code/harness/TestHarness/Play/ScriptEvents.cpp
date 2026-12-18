#include <Events.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/ScreenStatus.h>
#include <TestHarness/Play/ScriptVM.h>
#include <deque>
#include <mutex>
#include <world/rules/Traps.h>

namespace TestHarness::Scripts
{
namespace
{
// A trap round in the Warehouse cell raised 1071 events on the host (contacts and hits): keep several rounds.
constexpr size_t kKept = 4096;

std::mutex s_lock;
std::deque<Json> s_events;
uint64_t s_next = 0;

// Sent where the engine raises them, not only on the game thread.
void Record(Json aEvent)
{
    const std::lock_guard lock(s_lock);
    aEvent["seq"] = s_next++;
    s_events.push_back(std::move(aEvent));
    if (s_events.size() > kKept)
        s_events.pop_front();
}

uint32_t IdOf(const TESObjectREFR* apReference) noexcept
{
    return apReference ? apReference->formID : 0;
}

struct Sinks final : BSTEventSink<TESSpellCastEvent>,
                     BSTEventSink<TESMagicEffectApplyEvent>,
                     BSTEventSink<TESActiveEffectApplyRemove>,
                     BSTEventSink<TESQuestStartStopEvent>,
                     BSTEventSink<BGSEventProcessedEvent>,
                     BSTEventSink<TESEquipEvent>,
                     BSTEventSink<TESHitEvent>,
                     BSTEventSink<TESActivateEvent>,
                     BSTEventSink<TESLockChangedEvent>,
                     BSTEventSink<TESOpenCloseEvent>,
                     BSTEventSink<TESMoveAttachDetachEvent>,
                     BSTEventSink<TESObjectLoadedEvent>,
                     BSTEventSink<TESContainerChangedEvent>,
                     BSTEventSink<TESTrapHitEvent>,
                     BSTEventSink<TESLoadGameEvent>
{
    BSTEventResult OnEvent(const TESSpellCastEvent* apEvent, const EventDispatcher<TESSpellCastEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "spell_cast"}, {"caster", IdOf(apEvent->object)}, {"spell", apEvent->spell}});
        return BSTEventResult::kOk;
    }
    BSTEventResult OnEvent(const TESMagicEffectApplyEvent* apEvent, const EventDispatcher<TESMagicEffectApplyEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "magic_effect_apply"}, {"target", IdOf(apEvent->hTarget)}, {"caster", IdOf(apEvent->hCaster)},
                    {"effect", apEvent->uiMagicEffectFormID}});
        return BSTEventResult::kOk;
    }
    BSTEventResult OnEvent(const TESActiveEffectApplyRemove* apEvent, const EventDispatcher<TESActiveEffectApplyRemove>*) override
    {
        if (apEvent)
            Record({{"kind", apEvent->bIsApplied ? "effect_start" : "effect_finish"}, {"target", IdOf(apEvent->hTarget)},
                    {"caster", IdOf(apEvent->hCaster)}, {"unique_id", apEvent->usActiveEffectUniqueID}});
        return BSTEventResult::kOk;
    }
    BSTEventResult OnEvent(const TESQuestStartStopEvent* apEvent, const EventDispatcher<TESQuestStartStopEvent>*) override
    {
        if (apEvent)
            Record({{"kind", apEvent->started ? "quest_start" : "quest_stop"}, {"quest", apEvent->formId}, {"failed", apEvent->failed}});
        return BSTEventResult::kOk;
    }
    BSTEventResult OnEvent(const BGSEventProcessedEvent* apEvent,
                           const EventDispatcher<BGSEventProcessedEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "story_event_processed"}, {"event", apEvent->eventId},
                    {"started_quest", apEvent->startedQuest}});
        return BSTEventResult::kOk;
    }
    BSTEventResult OnEvent(const TESHitEvent* apEvent, const EventDispatcher<TESHitEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "hit"}, {"target", IdOf(apEvent->hit)}, {"cause", IdOf(apEvent->hitter)}, {"source", apEvent->source},
                    {"projectile", apEvent->projectile}});
        return BSTEventResult::kOk;
    }
    // The world's objects' events (Papyrus OnActivate, OnLockStateChanged, OnOpen/OnClose, OnCellAttach/Detach,
    // OnLoad/OnUnload, OnItemAdded/Removed): what applying a change raised in this game.
    BSTEventResult OnEvent(const TESActivateEvent* apEvent, const EventDispatcher<TESActivateEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "activate"}, {"object", IdOf(apEvent->object)}, {"by", IdOf(apEvent->actionRef)}});
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESLockChangedEvent* apEvent, const EventDispatcher<TESLockChangedEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "lock_changed"}, {"object", IdOf(apEvent->lockedObject)}});
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESOpenCloseEvent* apEvent, const EventDispatcher<TESOpenCloseEvent>*) override
    {
        if (apEvent)
            Record({{"kind", apEvent->opened ? "open" : "close"}, {"object", IdOf(apEvent->ref)}, {"by", IdOf(apEvent->activeRef)}});
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESMoveAttachDetachEvent* apEvent, const EventDispatcher<TESMoveAttachDetachEvent>*) override
    {
        if (apEvent)
            Record({{"kind", apEvent->isCellAttached ? "cell_attach" : "cell_detach"}, {"object", IdOf(apEvent->movedRef)}});
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESObjectLoadedEvent* apEvent, const EventDispatcher<TESObjectLoadedEvent>*) override
    {
        if (apEvent)
            Record({{"kind", apEvent->loaded ? "loaded" : "unloaded"}, {"object", apEvent->formID}});
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESContainerChangedEvent* apEvent, const EventDispatcher<TESContainerChangedEvent>*) override
    {
        if (apEvent)
            Record({{"kind", "container_changed"}, {"from", apEvent->oldContainerID}, {"to", apEvent->newContainerID},
                    {"item", apEvent->baseObjectID}, {"count", apEvent->itemCount}});
        return BSTEventResult::kOk;
    }

    // A trap's contact with an actor, as the engine saw it: 0 starts, 1 ends, 2 goes on.
    BSTEventResult OnEvent(const TESTrapHitEvent* apEvent, const EventDispatcher<TESTrapHitEvent>*) override
    {
        if (apEvent)
        {
            const bool vectors = Coop::HasTrapVectors(static_cast<Coop::TrapTouch::Kind>(apEvent->type));
            Record({{"kind", "trap_hit"}, {"trap", IdOf(apEvent->trap)}, {"target", IdOf(apEvent->target)}, {"type", uint32_t(apEvent->type)},
                    {"velocity", {vectors ? apEvent->velocity[0] : 0.f, vectors ? apEvent->velocity[1] : 0.f, vectors ? apEvent->velocity[2] : 0.f}},
                    {"motion", apEvent->motion}});
        }
        return BSTEventResult::kOk;
    }

    // A save finished loading in this game (the host's load, or a guest reloading with it).
    BSTEventResult OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*) override
    {
        ForgetCalls();
        LoadedScreen();
        Record({{"kind", "game_loaded"}});
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESEquipEvent* apEvent, const EventDispatcher<TESEquipEvent>*) override
    {
        if (apEvent)
            Record({{"kind", apEvent->equipped ? "equip" : "unequip"}, {"actor", IdOf(apEvent->actor)}, {"item", apEvent->baseObject}});
        return BSTEventResult::kOk;
    }
};
Sinks s_sinks;
EventDispatcherManager* s_source{};
bool s_watching{};

template <class T> void Watch(EventDispatcher<T>& aSource, bool aOn) noexcept
{
    if (aOn)
        aSource.RegisterSink(&s_sinks);
    else
        aSource.UnRegisterSink(&s_sinks);
}

void WatchEvents(EventDispatcherManager& aManager, bool aOn) noexcept
{
    Watch(aManager.spellCastEvent, aOn);
    Watch(aManager.magicEffectApplyEvent, aOn);
    Watch(aManager.activeEffectApplyRemove, aOn);
    Watch(aManager.questStartStopEvent, aOn);
    Watch(aManager.eventProcessedEvent, aOn);
    Watch(aManager.equipEvent, aOn);
    Watch(aManager.hitEvent, aOn);
    Watch(aManager.activateEvent, aOn);
    Watch(aManager.lockChangedEvent, aOn);
    Watch(aManager.openCloseEvent, aOn);
    Watch(aManager.moveAttachDetachEvent, aOn);
    Watch(aManager.objectLoadedEvent, aOn);
    Watch(aManager.containerChangedEvent, aOn);
    Watch(aManager.trapHitEvent, aOn);
}
} // namespace

// Commands and shutdown run on the harness thread. Only a load listener is needed for pending results.
bool Listen()
{
    if (!s_source)
    {
        s_source = EventDispatcherManager::Get();
        if (!s_source)
            return false;
        Watch(s_source->loadGameEvent, true);
    }
    return true;
}

Json Events(const Json& aRequest)
{
    if (!Listen())
        return Error("No game event dispatcher");
    if (!s_watching)
    {
        WatchEvents(*s_source, true);
        s_watching = true;
    }
    const auto since = aRequest.value("since", uint64_t{});
    auto events = Json::array();
    const std::lock_guard lock(s_lock);
    for (const auto& event : s_events)
        if (event["seq"].get<uint64_t>() >= since)
            events.push_back(event);
    return {{"ok", true}, {"events", std::move(events)}, {"next", s_next}, {"truncated", since < s_next - s_events.size()}};
}

void StopEvents()
{
    if (!s_source)
        return;
    if (s_watching)
        WatchEvents(*s_source, false);
    Watch(s_source->loadGameEvent, false);
    s_source = nullptr;
    s_watching = false;
    const std::lock_guard lock(s_lock);
    s_events.clear();
}
} // namespace TestHarness::Scripts
