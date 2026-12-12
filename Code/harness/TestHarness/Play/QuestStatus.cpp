#include <Events.h>
#include <Forms/TESQuest.h>
#include <Intercepts/Observers.h>
#include <Play/Inputs.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/QuestStatus.h>
#include <adapters/Quests/Story.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <quests/QuestInput.h>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>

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
std::mutex s_lock;
std::map<uint32_t, Counts> s_counts;
std::map<uint32_t, Arrival> s_arrivals;
EventDispatcherManager* s_events{};

struct Processed final : BSTEventSink<BGSEventProcessedEvent>
{
    BSTEventResult OnEvent(const BGSEventProcessedEvent* apEvent,
                           const EventDispatcher<BGSEventProcessedEvent>*) override
    {
        if (apEvent)
        {
            std::lock_guard lock(s_lock);
            if (const auto it = s_arrivals.find(apEvent->eventId); it != s_arrivals.end())
            {
                it->second.done = true;
                it->second.started = apEvent->startedQuest;
            }
        }
        return BSTEventResult::kOk;
    }
} s_processed;

void Target(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle)
{
    std::lock_guard lock(s_lock);
    s_counts[aQuest].targets[aSlot] = aHandle;
}

void Fragment(uint32_t aQuest)
{
    std::lock_guard lock(s_lock);
    ++s_counts[aQuest].fragments;
}

void Stage(uint32_t aQuest, bool aSkipped)
{
    std::lock_guard lock(s_lock);
    ++s_counts[aQuest].stages;
    if (aSkipped)
        ++s_counts[aQuest].skipped;
}

void Visit(const BGSStoryEvent& aEvent, bool aProcessing)
{
    const auto visit = Coop::Native::VisitStory(aEvent);
    if (visit.source != Coop::StorySource::Arrival)
        return;
    const auto* cause = Coop::Native::ActiveStory();
    std::lock_guard lock(s_lock);
    auto& row = s_arrivals[visit.id];
    row.handle = visit.character;
    row.location = visit.location;
    if (aProcessing)
    {
        row.visited = true;
        row.guest = cause ? static_cast<uint32_t>(cause->line.player) : 0;
    }
}

constexpr Hooks::QuestTrace s_trace{&Target, &Fragment, &Stage, &Visit};
} // namespace

void StopQuestStatus()
{
    Hooks::g_questObserver.store(nullptr);
    if (s_events)
        s_events->eventProcessedEvent.UnRegisterSink(&s_processed);
    s_events = nullptr;
}

Json QuestStatus(const Json& aRequest)
{
    if (aRequest.value("stop", false))
    {
        StopQuestStatus();
        return {{"ok", true}};
    }
    const auto form = aRequest.value("quest", 0u);
    auto* journal = Coop::Runtime::Ports().quests;
    auto* player = PlayerCharacter::Get();
    auto* events = EventDispatcherManager::Get();
    if (!form || !journal || !player || !events)
        return {{"ok", false}, {"error", "expected a loaded game and a quest form"}};
    const auto record = journal->Read(form);
    if (!record)
        return {{"ok", false}, {"error", "unknown quest"}};
    if (aRequest.value("arm", false))
    {
        StopQuestStatus();
        {
            std::lock_guard lock(s_lock);
            s_counts.clear();
            s_arrivals.clear();
        }
        s_events = events;
        s_events->eventProcessedEvent.RegisterSink(&s_processed);
        Hooks::g_questObserver.store(&s_trace);
    }
    Json objectives = Json::array(), roles = Json::array(), history = Json::array(), arrivals = Json::array();
    for (const auto& objective : record->objectives)
        objectives.push_back({objective.index, objective.state});
    Json native = Json::array(), targets = Json::array();
    const auto game = Coop::Runtime::ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    for (const auto& role : record->roles)
    {
        const bool location = role.kind == Coop::RoleKind::Location;
        auto ref = role.target.form;
        if (ref)
            native.push_back({role.slot, location, ref});
        if (input)
            if (const auto visible = input->Role(form, role.slot))
                ref = location ? visible->location : TESObjectREFR::FormIdByHandle(visible->handle);
        if (ref && ref < 0xff000000)
            roles.push_back({role.slot, location, ref});
    }
    const auto snapshot = Coop::LocalPlay::ReadQuestSnapshot();
    Json running;
    // One host sample after admission. Never scan the installed quests on each status poll.
    if (aRequest.value("census", false) && input && input->host)
    {
        uint32_t count{};
        for (const auto id : journal->Quests())
            if (const auto flags = journal->Flags(id); flags && (*flags & Coop::kQuestStarted) && input->Shared(id))
                ++count;
        running = count;
    }
    const auto log = journal->History();
    for (const auto& entry : log)
        if (entry.quest == form)
            history.push_back({entry.index, entry.value});
    uint32_t listed{};
    for (const auto& row : player->objectives)
        if (row.instance && row.instance->quest && row.instance->quest->formID == form)
            ++listed;
    Json handles = Json::array();
    if (game)
        if (const auto scripts = game->ActiveScripts())
        {
            const auto view = scripts->View();
            for (const auto& person : view->party)
                if (person.handle)
                    handles.push_back(person.handle);
        }
    Counts counts;
    std::map<uint32_t, Arrival> captured;
    {
        std::lock_guard lock(s_lock);
        counts = s_counts[form];
        captured = s_arrivals;
    }
    for (const auto& [slot, handle] : counts.targets)
        targets.push_back({slot, TESObjectREFR::FormIdByHandle(handle)});
    for (const auto& [id, row] : captured)
        arrivals.push_back({{"id", id}, {"location", row.location}, {"handle", row.handle}, {"guest", row.guest},
                            {"visited", row.visited}, {"done", row.done}, {"started", row.started}});
    return {{"ok", true}, {"flags", record->flags}, {"stage", record->stage}, {"done", record->done},
            {"objectives", objectives}, {"listed", listed}, {"roles", roles}, {"history", history},
            {"journal_length", log.size()}, {"snapshot_bytes", snapshot.bytes}, {"snapshot_pages", snapshot.pages},
            {"snapshot_records", snapshot.records}, {"snapshot_history", snapshot.history},
            {"snapshot_role_records", snapshot.withRoles}, {"shared_running", running},
            {"native_roles", native}, {"marker_reads", targets},
            {"stages", counts.stages}, {"skipped", counts.skipped}, {"fragments", counts.fragments},
            {"copies", handles}, {"player_handle", journal->PlayerHandle()}, {"arrivals", arrivals}};
}
} // namespace TestHarness
