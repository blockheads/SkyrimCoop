#include <Events.h>
#include <Forms/TESQuest.h>
#include <Functions/Core.h>
#include <Intercepts/TraceDetours.h>
#include <TestHarness/Play/ChangeCounts.h>
#include <TestHarness/Play/QuestStatus.h>
#include <TestHarness/Play/StoryProbes.h>
#include <adapters/Quests/Story.h>
#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <set>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

struct Counts
{
    uint32_t stages{}, skipped{}, fragments{};
    std::map<uint32_t, uint32_t> targets;
};
struct Arrival
{
    uint32_t handle{}, location{}, guest{};
    bool visited{}, done{}, started{};
};
struct Events
{
    uint32_t runs{}, stages{}, itemsDone{}, starts{}, stops{}, completions{};
};

// Drain the trace independently of quest_status. One story ticket may visit over several frames.
constexpr size_t kLimit = 4096;
struct Trace
{
    std::vector<std::array<uint32_t, 4>> captured;
    std::vector<uint32_t> visited;
    std::vector<std::array<uint32_t, 4>> crafts;
    std::vector<std::tuple<uint32_t, uint32_t, uint64_t, uint32_t>> craftVisits;
    std::vector<std::pair<uint32_t, bool>> processed;
    std::vector<std::tuple<uint32_t, int32_t, uint32_t>> outcomes;
    bool overflow{}, unknownLocation{}, unknownCraft{};
};

// Native callbacks can run on workers. No engine calls, sink changes or JSON under this lock.
std::mutex s_lock;
bool s_status{};
std::atomic<bool> s_tracing{};
std::map<uint32_t, Counts> s_counts;
std::map<uint32_t, Arrival> s_arrivals;
std::optional<std::map<uint32_t, Events>> s_fragments;
std::set<uint32_t> s_pending;
Trace s_trace;

struct Processed final : BSTEventSink<BGSEventProcessedEvent>
{
    BSTEventResult OnEvent(const BGSEventProcessedEvent* apEvent,
                           const EventDispatcher<BGSEventProcessedEvent>*) override
    {
        if (!apEvent)
            return BSTEventResult::kOk;
        const std::lock_guard lock(s_lock);
        if (s_status)
            if (const auto it = s_arrivals.find(apEvent->eventId); it != s_arrivals.end())
            {
                it->second.done = true;
                it->second.started = apEvent->startedQuest;
            }
        if (s_tracing)
        {
            s_pending.erase(apEvent->eventId);
            if (s_trace.processed.size() < kLimit)
                s_trace.processed.emplace_back(apEvent->eventId, apEvent->startedQuest);
            else
                s_trace.overflow = true;
        }
        return BSTEventResult::kOk;
    }
} s_processed;

void Target(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle)
{
    const std::lock_guard lock(s_lock);
    if (s_status)
        s_counts[aQuest].targets[aSlot] = aHandle;
}

void Fragment(uint32_t aQuest)
{
    const std::lock_guard lock(s_lock);
    if (s_status)
        ++s_counts[aQuest].fragments;
    if (s_fragments)
        ++(*s_fragments)[aQuest].runs;
}

void Stage(uint32_t aQuest, bool aSkipped)
{
    const std::lock_guard lock(s_lock);
    if (!s_status)
        return;
    ++s_counts[aQuest].stages;
    if (aSkipped)
        ++s_counts[aQuest].skipped;
}

void VisitCraft(const BGSStoryEvent& aEvent, uint32_t aId, bool aProcessing)
{
    using Coop::StoryField;
    constexpr std::array kFields{StoryField::Handle, StoryField::Location, StoryField::Form};
    const auto event = Coop::Native::ObserveStory(aEvent);
    if (event && event->schema.type != 0x54465243) // CRFT
        return;
    const auto* cause = Coop::Native::ActiveStory();
    const std::lock_guard lock(s_lock);
    if (!s_tracing)
        return;
    if (!event || !std::ranges::equal(event->schema.fields, kFields))
        s_trace.unknownCraft = true;
    else if (s_trace.crafts.size() + s_trace.craftVisits.size() >= kLimit)
        s_trace.overflow = true;
    else if (aProcessing)
    {
        // Only the real visit runs inside StoryScope. The event's handle is the workbench.
        const auto line = cause ? cause->line : Coop::LineCause{};
        s_trace.craftVisits.emplace_back(aId, static_cast<uint32_t>(line.player),
                                         static_cast<uint64_t>(line.character.actor),
                                         static_cast<uint32_t>(line.character.life));
    }
    else
        s_trace.crafts.push_back({aId, event->values[0], event->values[1], event->values[2]});
}

void Visit(const BGSStoryEvent& aEvent, bool aProcessing)
{
    const auto visit = Coop::Native::VisitStory(aEvent);
    if (visit.source == Coop::StorySource::Ordinary && s_tracing)
        return VisitCraft(aEvent, visit.id, aProcessing);
    if (visit.source != Coop::StorySource::Arrival)
        return;
    const auto* cause = Coop::Native::ActiveStory();
    const bool capture = !aProcessing && s_tracing.load();
    const auto prior = capture ? Coop::Native::ObserveStory(aEvent) : std::nullopt;
    const std::lock_guard lock(s_lock);
    if (s_status)
    {
        auto& row = s_arrivals[visit.id];
        row.handle = visit.character;
        row.location = visit.location;
        if (aProcessing)
        {
            row.visited = true;
            row.guest = cause ? static_cast<uint32_t>(cause->line.player) : 0;
        }
    }
    if (!s_tracing)
        return;
    // 32330 builds the event before its ID exists. At 32372 the ID is assigned even on a skipped visit.
    if (aProcessing)
    {
        if (s_trace.visited.size() < kLimit)
            s_trace.visited.push_back(visit.id);
        else
            s_trace.overflow = true;
    }
    else if (capture && !s_pending.contains(visit.id))
    {
        if (!prior || prior->schema.fields.size() != 3)
            s_trace.unknownLocation = true;
        else if (s_pending.size() == kLimit || s_trace.captured.size() == kLimit)
            s_trace.overflow = true;
        else
        {
            s_pending.insert(visit.id);
            s_trace.captured.push_back({prior->values[1], visit.location, visit.id, visit.character});
        }
    }
}

void Outcome(uint32_t aEvent, int32_t aCode, uint32_t aForm)
{
    const std::lock_guard lock(s_lock);
    if (!s_tracing)
        return;
    if (s_trace.outcomes.size() < kLimit)
        s_trace.outcomes.emplace_back(aEvent, aCode, aForm);
    else
        s_trace.overflow = true;
}

constexpr Hooks::QuestTrace kObserver{&Target, &Fragment, &Stage, &Visit};
EventDispatcherManager* s_processing{};

// Only commands and shutdown change subscriptions. Stopping one consumer leaves the others intact.
void Publish(EventDispatcherManager* apSource = nullptr)
{
    if (s_status || s_tracing)
    {
        if (!s_processing && apSource)
        {
            s_processing = apSource;
            s_processing->eventProcessedEvent.RegisterSink(&s_processed);
        }
    }
    else if (s_processing)
    {
        s_processing->eventProcessedEvent.UnRegisterSink(&s_processed);
        s_processing = nullptr;
    }
    Hooks::g_questObserver.store(s_status || s_tracing || s_fragments ? &kObserver : nullptr);
}

template <class T> struct QuestEvent final : BSTEventSink<T>
{
    BSTEventResult OnEvent(const T* apEvent, const EventDispatcher<T>*) override
    {
        if (!apEvent)
            return BSTEventResult::kOk;
        const std::lock_guard lock(s_lock);
        if (!s_fragments)
            return BSTEventResult::kOk;
        if constexpr (std::is_same_v<T, QuestStatusEvent>)
        {
            if (apEvent->quest && apEvent->status == 0)
                ++(*s_fragments)[apEvent->quest->formID].completions;
        }
        else
        {
            auto& counts = (*s_fragments)[apEvent->formId];
            if constexpr (std::is_same_v<T, TESQuestStageEvent>)
                ++counts.stages;
            else if constexpr (std::is_same_v<T, TESQuestStageItemDoneEvent>)
                ++counts.itemsDone;
            else if (apEvent->started)
                ++counts.starts;
            else
                ++counts.stops;
        }
        return BSTEventResult::kOk;
    }
};

QuestEvent<TESQuestStageEvent> s_stages;
QuestEvent<TESQuestStageItemDoneEvent> s_items;
QuestEvent<TESQuestStartStopEvent> s_startStop;
QuestEvent<QuestStatusEvent> s_completion;
EventDispatcherManager* s_events{};
EventDispatcher<QuestStatusEvent>* s_statusEvents{};

Json ResetFragments()
{
    if (!s_events)
    {
        if (!Hooks::Trace::FindFragment::Installed())
            return {{"ok", false}, {"error", "quest fragment lookup is not hooked"}};
        ENGINE_FUNCTION(source, 25196);
        auto* events = EventDispatcherManager::Get();
        const auto getStatus = source.Get();
        auto* status = getStatus ? getStatus() : nullptr;
        if (!events || !status)
            return {{"ok", false}, {"error", "quest event sources unavailable"}};
        s_events = events;
        s_statusEvents = status;
        events->questStageEvent.RegisterSink(&s_stages);
        events->questStageItemDoneEvent.RegisterSink(&s_items);
        events->questStartStopEvent.RegisterSink(&s_startStop);
        status->RegisterSink(&s_completion);
    }
    {
        const std::lock_guard lock(s_lock);
        s_fragments.emplace();
    }
    Publish();
    return {{"ok", true}};
}

Json Fragments(const Json& aRequest)
{
    const auto field = aRequest.find("quest");
    const auto id = field != aRequest.end() && field->is_number_integer() ? field->get<uint64_t>() : 0;
    const auto* quest = id && id <= UINT32_MAX ? TESForm::GetById(static_cast<uint32_t>(id)) : nullptr;
    if (!quest || quest->formType != FormType::Quest)
        return {{"ok", false}, {"error", "expected a quest form"}};
    Events counts;
    {
        const std::lock_guard lock(s_lock);
        if (!s_fragments)
            return {{"ok", false}, {"error", "call quest_fragments_reset first"}};
        if (const auto it = s_fragments->find(static_cast<uint32_t>(id)); it != s_fragments->end())
            counts = it->second;
    }
    return {{"ok", true}, {"runs", counts.runs}, {"stages", counts.stages}, {"items_done", counts.itemsDone},
            {"starts", counts.starts}, {"stops", counts.stops}, {"completions", counts.completions}};
}

Json StoryTrace(const Json& aRequest)
{
    if (aRequest.contains("on") && !aRequest.at("on").is_boolean())
        return {{"ok", false}, {"error", "expected a boolean on"}};
    const bool enabled = aRequest.value("on", s_tracing.load());
    auto* events = enabled ? EventDispatcherManager::Get() : nullptr;
    if (enabled && (!events || !Hooks::Detour<32372>::Installed()))
        return {{"ok", false}, {"error", "story visit observation unavailable"}};
    Trace trace;
    {
        const std::lock_guard lock(s_lock);
        s_tracing = enabled;
        if (!enabled)
            s_pending.clear();
        trace = std::exchange(s_trace, {});
    }
    Publish(events);
    if (trace.unknownLocation)
        return {{"ok", false}, {"error", "unrecognized CLOC event layout"}};
    if (trace.overflow)
        return {{"ok", false}, {"error", "incomplete story trace, reset and drain more often"}};
    for (auto& row : trace.captured)
        row[3] = TESObjectREFR::FormIdByHandle(row[3]);
    for (auto& row : trace.crafts)
    {
        const auto handle = row[1];
        row[1] = TESObjectREFR::FormIdByHandle(handle);
        if (handle && !row[1])
            trace.unknownCraft = true;
    }
    // BGSEventProcessedEvent gives the final result, never the individual node decisions from 32374.
    return {{"ok", true}, {"on", enabled}, {"captured", trace.captured}, {"visited", trace.visited},
            {"crafts", trace.unknownCraft ? Json(nullptr) : Json(trace.crafts)}, {"craft_visits", trace.craftVisits},
            {"processed", trace.processed}, {"outcomes", Hooks::Trace::StoryLog::Installed() ? Json(trace.outcomes) : Json(nullptr)}};
}
} // namespace

void ArmQuestStatus(EventDispatcherManager& aEvents)
{
    {
        const std::lock_guard lock(s_lock);
        s_counts.clear();
        s_arrivals.clear();
        s_status = true;
    }
    Publish(&aEvents);
}

void StopQuestStatus()
{
    {
        const std::lock_guard lock(s_lock);
        s_status = false;
    }
    Publish();
}

void ReadQuestTrace(Json& aStatus, uint32_t aQuest)
{
    Counts counts;
    std::map<uint32_t, Arrival> captured;
    {
        const std::lock_guard lock(s_lock);
        if (const auto it = s_counts.find(aQuest); it != s_counts.end())
            counts = it->second;
        captured = s_arrivals;
    }
    Json targets = Json::array(), arrivals = Json::array();
    for (const auto& [slot, handle] : counts.targets)
        targets.push_back({slot, TESObjectREFR::FormIdByHandle(handle)});
    for (const auto& [id, row] : captured)
        arrivals.push_back({{"id", id}, {"location", row.location}, {"handle", row.handle}, {"guest", row.guest},
                            {"visited", row.visited}, {"done", row.done}, {"started", row.started}});
    aStatus["marker_reads"] = std::move(targets);
    aStatus["stages"] = counts.stages;
    aStatus["skipped"] = counts.skipped;
    aStatus["fragments"] = counts.fragments;
    aStatus["arrivals"] = std::move(arrivals);
}

std::optional<Json> StoryProbes(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "quest_fragments_reset")
        return ResetFragments();
    if (aCommand == "quest_fragments")
        return Fragments(aRequest);
    if (aCommand == "story_trace")
        return StoryTrace(aRequest);
    if (aCommand == "change_log_reset")
        return ChangeCounts::Reset(aRequest);
    if (aCommand == "change_log")
    {
        if (aRequest.contains("stop") && !aRequest.at("stop").is_boolean())
            return Json{{"ok", false}, {"error", "expected a boolean stop"}};
        return ChangeCounts::Read(aRequest.value("stop", false));
    }
    return {};
}

void StopStoryProbes()
{
    ChangeCounts::Stop();
    {
        const std::lock_guard lock(s_lock);
        s_status = false;
        s_counts.clear();
        s_arrivals.clear();
        s_fragments.reset();
        s_tracing = false;
        s_pending.clear();
        s_trace = {};
    }
    Publish();
    if (s_events)
    {
        s_events->questStageEvent.UnRegisterSink(&s_stages);
        s_events->questStageItemDoneEvent.UnRegisterSink(&s_items);
        s_events->questStartStopEvent.UnRegisterSink(&s_startStop);
        s_statusEvents->UnRegisterSink(&s_completion);
        s_statusEvents = nullptr;
        s_events = nullptr;
    }
}
} // namespace TestHarness

void Hooks::Trace::Story(int32_t aCode, const uint32_t* apEvent, const TESForm* apForm)
{
    if (apEvent && TestHarness::s_tracing)
        TestHarness::Outcome(*apEvent, aCode, aCode >= 3 && apForm ? apForm->formID : 0);
}
