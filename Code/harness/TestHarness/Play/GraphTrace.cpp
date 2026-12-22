#include <AI/AIProcess.h>
#include <Animation/GraphReference.h>
#include <Animation/TESActionData.h>
#include <BSAnimationGraphManager.h>
#include <BSTimer.h>
#include <Events.h>
#include <Forms/BGSAction.h>
#include <Forms/TESIdleForm.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/Ragdoll.h>
#include <Intercepts/Observers.h>
#include <NetImmerse/NiNode.h>
#include <TestHarness/Play/BodyParts.h>
#include <TestHarness/Play/ControlFixture.h>
#include <TestHarness/Play/GraphReads.h>
#include <TestHarness/Play/Time.h>
#include <Utils.h>
#include <adapters/Pairs/ActionObserver.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <utility>

namespace TestHarness::Graphs
{
namespace
{
using Graph = BShkbAnimationGraph;
using Sender = EventDispatcher<BSAnimationGraphEvent>;
using Names = std::set<std::string>;

// Input, output and action callbacks may run on workers. No engine calls while holding this lock.
struct Log
{
    std::mutex mutex;
    std::map<const Graph*, uint32_t> graphs;
    std::map<const Sender*, std::pair<uint32_t, std::string>> senders;
    std::map<const TESObjectREFR*, uint32_t> holders;
    uint64_t frame{};
    Json entries = Json::array();
    bool overflow{};

    void Push(Json aEntry)
    {
        if (entries.size() >= 16384)
        {
            overflow = true;
            return;
        }
        using namespace std::chrono;
        aEntry["t"] = duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
        aEntry["f"] = frame;
        entries.push_back(std::move(aEntry));
    }

    void Record(Json aEntry)
    {
        std::lock_guard guard(mutex);
        Push(std::move(aEntry));
    }

    Json Take()
    {
        std::lock_guard guard(mutex);
        auto taken = std::exchange(entries, Json::array());
        if (std::exchange(overflow, false))
            return Error("animation trace overflow; drain more often");
        return {{"ok", true}, {"entries", std::move(taken)}};
    }
};

std::atomic<std::shared_ptr<Log>> s_log;

struct Listener final : BSTEventSink<BSAnimationGraphEvent>
{
    BSTEventResult OnEvent(const BSAnimationGraphEvent* apEvent, const Sender* apSender) override
    {
        const auto log = s_log.load();
        if (!log || !apEvent)
            return BSTEventResult::kOk;
        std::lock_guard guard(log->mutex);
        const auto it = log->senders.find(apSender);
        const auto holder = log->holders.find(apEvent->holder);
        if (it != log->senders.end() && holder != log->holders.end() && holder->second == it->second.first)
            log->Push({{"kind", "graph"},
                       {"actor", it->second.first},
                       {"project", it->second.second},
                       {"event", apEvent->tag.data ? apEvent->tag.data : ""},
                       {"payload", apEvent->payload.data ? apEvent->payload.data : ""}});
        return BSTEventResult::kOk;
    }
};
Listener s_listener;

void Input(const Graph* apGraph, const BSFixedString* apEvent, bool aTaken)
{
    const auto log = s_log.load();
    if (!log || !apEvent || !apEvent->data)
        return;
    std::lock_guard guard(log->mutex);
    if (const auto it = log->graphs.find(apGraph); it != log->graphs.end())
        log->Push({{"kind", "input"}, {"actor", it->second}, {"event", apEvent->data}, {"taken", aTaken}});
}

void Action(TESActionData& aAction)
{
    const auto log = s_log.load();
    if (!log || !aAction.eventName.data)
        return;
    std::lock_guard guard(log->mutex);
    if (const auto it = log->holders.find(*aAction.actor); it != log->holders.end())
        log->Push({{"kind", "action"},
                   {"actor", it->second},
                   {"event", aAction.eventName.data},
                   {"idle", aAction.idleForm ? aAction.idleForm->formID : 0},
                   {"target", aAction.target ? aAction.target->formID : 0},
                   {"action", aAction.action ? aAction.action->formID : 0}});
}

struct Watch
{
    uint32_t handle{};
    std::set<Graph*> graphs;
    Json state, clips;
};

struct Recorder
{
    std::map<uint32_t, Watch> watched;
    Names bools, ints, floats;
    Json game;
};
Recorder s_recorder;

void Detach(Graph* apGraph)
{
    apGraph->animationGraphEvents.UnRegisterSink(&s_listener);
    if (InterlockedDecrement(&apGraph->refCount) == 0)
        delete apGraph;
}

// Called between frames. Keep each graph alive from registration until removal, including across a 3D rebuild.
void Listen(Log& aLog, Watch& aWatch, uint32_t aForm, TESObjectREFR* apHolder)
{
    std::set<Graph*> current;
    Json clips;
    if (apHolder)
        WithGraphReference<BSAnimationGraphManager>(
            [&](auto** out) { return EngineVirtual(apHolder->animationGraphHolder).GetBSAnimationGraph(out); },
            [&](auto* manager) {
                const BSScopedLock<BSRecursiveLock> guard(manager->lock);
                for (uint32_t i = 0; i < manager->animationGraphs.size; ++i)
                    if (auto* graph = manager->animationGraphs.Get(i);
                        graph && current.insert(graph).second && !aWatch.graphs.contains(graph))
                        InterlockedIncrement(&graph->refCount);
                if (const auto* graph = manager->GetGraph())
                    clips = Clips(*graph);
                return true;
            });
    const auto handle = apHolder ? apHolder->GetHandle().handle.iBits : 0U;
    if (handle != aWatch.handle || current != aWatch.graphs)
    {
        {
            std::lock_guard guard(aLog.mutex);
            std::erase_if(aLog.holders, [aForm](const auto& aEntry) { return aEntry.second == aForm; });
            if (apHolder)
                aLog.holders[apHolder] = aForm;
            for (auto* graph : aWatch.graphs)
                if (!current.contains(graph))
                {
                    aLog.graphs.erase(graph);
                    aLog.senders.erase(&graph->animationGraphEvents);
                }
            for (auto* graph : current)
            {
                aLog.graphs[graph] = aForm;
                aLog.senders[&graph->animationGraphEvents] = {aForm, graph->projectName ? graph->projectName : ""};
            }
        }
        for (auto* graph : aWatch.graphs)
            if (!current.contains(graph))
                Detach(graph);
        for (auto* graph : current)
            if (!aWatch.graphs.contains(graph))
            {
                graph->animationGraphEvents.RegisterSink(&s_listener);
                aLog.Record(
                    {{"kind", "listen"}, {"actor", aForm}, {"project", graph->projectName ? graph->projectName : ""}});
            }
        if (!apHolder)
            aLog.Record({{"kind", "gone"}, {"actor", aForm}});
        aWatch.graphs = std::move(current);
        aWatch.handle = handle;
        aWatch.state = nullptr;
        aWatch.clips = nullptr;
    }
    if (!clips.is_null())
    {
        Json signature = clips["clips"];
        for (const auto& [name, detail] : clips["detail"].items())
            signature.push_back({name, detail["loaded"], detail["at_end"]});
        if (signature != aWatch.clips)
        {
            aWatch.clips = std::move(signature);
            clips["kind"] = "clips";
            clips["actor"] = aForm;
            aLog.Record(std::move(clips));
        }
    }
}

void SampleActor(Log& aLog, Actor& aActor, Watch& aWatch)
{
    const auto form = aActor.formID;
    const auto& flags = aActor.actorState;
    Json state{{"graph_updates", (aActor.flags2 & Actor::SHOULD_ANIM_GRAPH_UPDATE) != 0},
               {"every_frame", (aActor.flags2 & Actor::kForceAnimGraphUpdate) != 0},
               {"life", ActorState::LifeStateOf(flags.flags1)},
               {"weapon", flags.GetWeaponState()},
               {"kill_move", aActor.IsInKillMove()},
               {"health", std::round(aActor.GetActorValue(24) * 10.f) / 10.f}};
    auto& holder = EngineVirtual(aActor.animationGraphHolder);
    for (const auto& key : s_recorder.bools)
    {
        BSFixedString name(key.c_str());
        bool value{};
        if (holder.GetVariableBool(&name, &value))
            state[key] = value;
    }
    for (const auto& key : s_recorder.ints)
    {
        BSFixedString name(key.c_str());
        uint32_t value{};
        if (holder.GetVariableInt(&name, &value))
            state[key] = static_cast<int32_t>(value);
    }
    if (aWatch.state != state)
    {
        aWatch.state = state;
        aLog.Record({{"kind", "state"}, {"actor", form}, {"state", std::move(state)}});
    }
    auto* model = aActor.GetNiNode();
    Json entry{{"kind", "pos"},
               {"actor", form},
               {"pos", Bodies::Coordinates(aActor.position)},
               {"yaw", aActor.rotation.z},
               {"sit", flags.GetSitSleepState()},
               {"bodies_layer", aActor.BodiesLayer()},
               {"cull",
                {(aActor.flags1 & (1u << 21)) != 0, aActor.cullingState & 15u,
                 model && !(model->flags & NiAVObject::kNotVisible)}}};
    if (const auto* timer = BSTimer::Get())
        entry["dt"] = std::round(timer->RealTimeDelta * 1e5f) / 100.f;
    if (aActor.currentProcess)
        entry["process_level"] = aActor.currentProcess->processLevel;
    if (const auto update = GraphUpdate(form))
        entry["graph_update"] = update;
    if (const auto capsule = Bodies::Inspect("controller", aActor); capsule.at("ok").get<bool>())
        entry["controller"] = {{"state", capsule.at("state")},
                               {"flags", capsule.at("flags")},
                               {"filter", capsule.at("filter")},
                               {"at", capsule.at("position")},
                               {"step", capsule.at("step_velocity")},
                               {"tilt", capsule.at("tilt")}};
    if (auto* root = model)
    {
        entry["root"] = Bodies::Coordinates(root->world.translate);
        static const BSFixedString s_feet[] = {BSFixedString("NPC L Foot [Lft ]"), BSFixedString("NPC R Foot [Rft ]")};
        for (const auto& name : s_feet)
            if (const auto* foot = root->GetByName(name))
                entry["feet"].push_back(Bodies::Coordinates(foot->world.translate));
    }
    if (const auto bodies = RagdollBodiesOf(aActor); !bodies.empty())
        entry["body_motion"] = Bodies::ReadPart(bodies.front(), false).motion;
    for (const auto& key : s_recorder.floats)
    {
        BSFixedString name(key.c_str());
        float value{};
        if (holder.GetVariableFloat(&name, &value))
            entry["floats"][key] = value;
    }
    aLog.Record(std::move(entry));
}

Json Finish()
{
    Hooks::g_eventObserver.store(nullptr);
    Coop::Native::g_actionObserver.store(nullptr);
    const auto log = s_log.exchange(nullptr);
    for (auto& [form, watch] : s_recorder.watched)
        for (auto* graph : watch.graphs)
            Detach(graph);
    s_recorder = {};
    return log ? log->Take() : Error("animation trace inactive");
}
} // namespace

void StopTrace()
{
    if (!s_recorder.watched.empty())
        Finish();
}

void PollTrace()
{
    if (s_recorder.watched.empty())
        return;
    const auto log = s_log.load();
    if (!log)
        return;
    {
        std::lock_guard guard(log->mutex);
        ++log->frame;
    }
    Json game{{"kill_cam", KillCamera()}, {"time", std::round(ClockSpeed() * 100.f) / 100.f}};
    if (game != s_recorder.game)
    {
        s_recorder.game = game;
        log->Record({{"kind", "game"}, {"actor", 0}, {"state", std::move(game)}});
    }
    for (auto& [form, watch] : s_recorder.watched)
    {
        auto* ref = Bodies::Reference(form);
        if (ref && ref->IsStillLoading())
            ref = nullptr;
        Listen(*log, watch, form, ref);
        if (ref && ref->formType == Actor::Type)
            SampleActor(*log, *static_cast<Actor*>(ref), watch);
    }
}

Json Trace(const Json& aRequest)
{
    if (aRequest.value("stop", false))
        return Finish();
    auto log = s_log.load();
    if (!aRequest.contains("actors"))
        return log ? log->Take() : Error("animation trace inactive");
    const auto actors = aRequest.at("actors").get<std::set<uint32_t>>();
    if (actors.empty() || actors.contains(0))
        return Error("animation trace needs actor or object IDs");
    for (const auto id : actors)
        if (!Bodies::Reference(id))
            return Error("animation trace holder unavailable");
    auto watched = s_recorder;
    for (const auto form : actors)
    {
        watched.watched[form].state = nullptr;
        watched.watched[form].clips = nullptr;
    }
    const auto add = [&](Names& names, const char* key) {
        for (auto& name : aRequest.value(key, Names{}))
            names.insert(name);
    };
    add(watched.bools, "bools");
    add(watched.ints, "ints");
    add(watched.floats, "floats");
    if (watched.watched.size() > 32 || watched.bools.size() + watched.ints.size() + watched.floats.size() > 128)
        return Error("animation trace exceeds 32 holders or 128 variables");
    s_recorder = std::move(watched);
    if (!log)
    {
        log = std::make_shared<Log>();
        s_log.store(log);
        Hooks::g_eventObserver.store(&Input);
        Coop::Native::g_actionObserver.store(&Action);
    }
    auto previous = log->Take();
    log->Record({{"kind", "watch"}, {"actors", actors}});
    for (const auto id : actors)
    {
        auto* ref = Bodies::Reference(id);
        if (ref && !ref->IsStillLoading())
            Listen(*log, s_recorder.watched.at(id), id, ref);
    }
    return previous;
}
} // namespace TestHarness::Graphs
