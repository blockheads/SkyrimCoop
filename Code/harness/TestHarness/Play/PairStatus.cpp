#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Camera/PlayerCamera.h>
#include <Clocks.h>
#include <Events.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Actor.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Misc/MiddleProcess.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/PairStatus.h>
#include <Utils.h>
#include <copy/CopyTypes.h>
#include <game/Game.h>
#include <kill_moves/KillMovePort.h>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

struct Mark
{
    uint32_t count{};
    int64_t first{};

    void Record()
    {
        if (++count == 1)
            first = Coop::WallUs();
    }
};

struct Events
{
    Mark killActor;
    Mark killEnd;
    Mark dying;
    Mark death;
    uint32_t killer{};
    uint32_t others{};
};

// A marker and both death events can fit between polls. The sinks only copy facts.
struct Listener final : BSTEventSink<BSAnimationGraphEvent>, BSTEventSink<TESDeathEvent>
{
    std::mutex lock;
    const TESObjectREFR* victim{};
    Events events;

    BSTEventResult OnEvent(const BSAnimationGraphEvent* apEvent, const EventDispatcher<BSAnimationGraphEvent>*) override
    {
        std::lock_guard guard(lock);
        if (victim && apEvent && apEvent->holder == victim)
        {
            if (apEvent->tag.Is("KillActor"))
                events.killActor.Record();
            else if (apEvent->tag.Is("KillMoveEnd"))
                events.killEnd.Record();
        }
        return BSTEventResult::kOk;
    }

    BSTEventResult OnEvent(const TESDeathEvent* apEvent, const EventDispatcher<TESDeathEvent>*) override
    {
        std::lock_guard guard(lock);
        if (!victim || !apEvent || !apEvent->pActorDying)
            return BSTEventResult::kOk;
        if (apEvent->pActorDying != victim)
            ++events.others;
        else if (apEvent->isDead)
            events.death.Record();
        else
        {
            events.dying.Record();
            events.killer = apEvent->pActorKiller ? apEvent->pActorKiller->formID : 0;
        }
        return BSTEventResult::kOk;
    }
};
Listener s_listener;

struct Watch
{
    Coop::Attack attack;
    Coop::PairActors keys;
    BShkbAnimationGraph* graph{};
    EventDispatcherManager* dispatcher{};
    std::optional<Coop::NativeInstance> instance;
    int64_t start{};
    int64_t exit{};
    bool replaced{};
    bool observerPaired{};
    bool guestFall{};
};

std::optional<Watch> s_watch;
std::string s_problem;

Json Error(const char* apMessage)
{
    return {{"ok", false}, {"error", apMessage}};
}

bool GraphFlag(Actor& aActor, const char* apName)
{
    BSFixedString name(apName);
    bool value{};
    return EngineVirtual(aActor.animationGraphHolder).GetVariableBool(&name, &value) && value;
}

// Keep graph zero (the native pair binding) alive until we remove our sink, even across a load.
BShkbAnimationGraph* Listen(Actor& aVictim)
{
    BShkbAnimationGraph* graph{};
    WithGraphReference<BSAnimationGraphManager>(
        [&](auto** out) { return EngineVirtual(aVictim.animationGraphHolder).GetBSAnimationGraph(out); },
        [&](auto* manager) {
            const BSScopedLock<BSRecursiveLock> guard(manager->lock);
            graph = manager->GetGraph(0);
            if (graph)
            {
                InterlockedIncrement(&graph->refCount);
                graph->animationGraphEvents.RegisterSink(&s_listener);
            }
            return graph != nullptr;
        });
    return graph;
}

Coop::ActorLife Life(const Coop::CopyView& aView, Coop::SubjectId aId)
{
    if (aId == aView.local.actor)
        return aView.local;
    const auto it = aView.actors.find(aId);
    return it == aView.actors.end() ? Coop::ActorLife{} : it->second.record.actor.body;
}

const char* Change(const Coop::ActorKey& aExpected, const std::optional<Coop::PairActor>& aSeen)
{
    if (!aSeen)
        return "unavailable";
    const auto& key = aSeen->key;
    if (key == aExpected)
        return nullptr;
    if (key.world != aExpected.world)
        return "world changed";
    if (key.body != aExpected.body)
        return "life changed";
    if (key.form != aExpected.form)
        return "form changed";
    if (key.registration != aExpected.registration)
        return "registration changed";
    if (key.model != aExpected.model)
        return "model changed";
    return "graph changed";
}

// The frame poll can lose an actor between two RPCs. Keep the first reason after detaching.
bool CheckActors(Coop::PairActors aExpected, const Coop::PairObservation& aSeen)
{
    if (const auto* cause = Change(aExpected.attacker, aSeen.attacker))
    {
        StopPairStatus();
        s_problem = std::string("pair attacker ") + cause;
        return false;
    }
    if (const auto* cause = Change(aExpected.victim, aSeen.victim))
    {
        StopPairStatus();
        s_problem = std::string("pair victim ") + cause;
        return false;
    }
    return true;
}

void Record(Watch& aWatch, const Coop::PairObservation& aSeen)
{
    if (!aSeen.attacker || !aSeen.victim)
        return;
    const auto& lead = *aSeen.attacker;
    const auto& victim = *aSeen.victim;
    const auto& scene = lead.instance;
    if (victim.dead && Coop::LocalPlay::ReadPair(victim.key.body).guestFall)
        aWatch.guestFall = true;
    if (!aWatch.instance && scene && scene->id != Coop::InstanceId{} && scene->actors == aWatch.keys &&
        victim.instance == scene && lead.killFlag && victim.killFlag)
    {
        aWatch.instance = scene;
        aWatch.start = Coop::WallUs();
    }
    if ((scene && scene != aWatch.instance) || (victim.instance && victim.instance != aWatch.instance) ||
        (aWatch.exit && (scene || victim.instance)))
        aWatch.replaced = true;
    if (aWatch.instance && !scene && !victim.instance && !aWatch.exit)
        aWatch.exit = Coop::WallUs();
    auto* player = PlayerCharacter::Get();
    if (player && player->formID != lead.key.form && player->formID != victim.key.form &&
        (player->IsInKillMove() || player->InPair() || player->InPairClip()))
        aWatch.observerPaired = true;
}

Json NativeActor(Actor& aActor, const Coop::PairActor& aSeen)
{
    const auto* process = aActor.currentProcess;
    const auto* middle = process ? process->middleProcess : nullptr;
    const auto* right = process ? process->equippedObject[1] : nullptr;
    return {{"form", aSeen.key.form},
            {"life", static_cast<uint32_t>(aSeen.key.body.life)},
            {"registration", aSeen.key.registration},
            {"model", aSeen.key.model},
            {"graph", aSeen.key.graph},
            {"position", {aSeen.place.x, aSeen.place.y, aSeen.place.z}},
            {"yaw", aSeen.place.yaw},
            {"cell", static_cast<uint64_t>(aSeen.place.cell)},
            {"health", aActor.GetActorValue(ActorValueInfo::kHealth)},
            {"dead", aSeen.dead},
            {"lying", aSeen.place.lying},
            {"restrained", ActorState::LifeStateOf(aActor.actorState.flags1) == ActorState::kLifeRestrained},
            {"process", (aActor.flags1 & Actor::kProcessMe) != 0},
            {"ground", aSeen.place.grounded && !GraphFlag(aActor, "bInJumpState")},
            {"weapon", right ? right->formID : 0},
            {"weapon_state", aActor.actorState.GetWeaponState()},
            {"equipping", GraphFlag(aActor, "IsEquipping") || GraphFlag(aActor, "IsUnequipping")},
            {"attacking", GraphFlag(aActor, "IsAttacking")},
            {"pair", aSeen.instance.has_value()},
            {"flag", aSeen.killFlag},
            {"synced", aActor.InPairClip()},
            {"queued", middle && middle->killQueued},
            {"deferred", middle ? middle->deferredKill : 0},
            {"scripted", middle && middle->inDeferredKill},
            {"clip_death", aSeen.clipDeath}};
}

Json Evidence(const Watch& aWatch)
{
    Events events;
    {
        std::lock_guard guard(s_listener.lock);
        events = s_listener.events;
    }
    const auto& instance = aWatch.instance;
    const auto progress = Coop::LocalPlay::ReadPair(aWatch.keys.victim.body);
    return {{"instance", instance ? static_cast<uint64_t>(instance->id) : 0},
            {"action", instance ? instance->action : 0},
            {"accepted", progress.totals.queued},
            {"delivered", progress.totals.delivered},
            {"cancelled", progress.totals.cancelled},
            {"awards", progress.totals.awards},
            {"settled", progress.settled},
            {"guest_fall", aWatch.guestFall},
            {"host_rest", progress.hostRest},
            {"idle", instance ? instance->idle : 0},
            {"start_us", aWatch.start},
            {"exit_us", aWatch.exit},
            {"replaced", aWatch.replaced},
            {"observer_paired", aWatch.observerPaired},
            {"kill_actor", events.killActor.count},
            {"kill_actor_us", events.killActor.first},
            {"kill_end_us", events.killEnd.first},
            {"dying", events.dying.count},
            {"dying_us", events.dying.first},
            {"killer", events.killer},
            {"deaths", events.death.count},
            {"death_us", events.death.first},
            {"other_death_events", events.others}};
}

Json PlayerState(const Coop::CopyView& aView)
{
    const auto* player = PlayerCharacter::Get();
    const auto* input = PlayerControls::GetInstance();
    const auto* controls = BSInputEnableManager::Get();
    const auto* camera = PlayerCamera::Get();
    if (!player || !player->parentCell || !input || !controls || !camera || !camera->state)
        return nullptr;
    return {{"ok", true},
            {"world", static_cast<uint64_t>(aView.world)},
            {"cell", player->parentCell->formID},
            {"local", static_cast<uint64_t>(aView.local.actor)},
            {"controls", controls->enabledControls},
            {"blocked", input->bBlockPlayerInput || controls->ignoreKeyboardMouse},
            {"camera", static_cast<uint32_t>(camera->state->id)},
            {"target", camera->cameraTarget},
            {"position", player->position.Values()}};
}

// The two actors a request names, or what is wrong with it.
const char* ReadAttack(const Coop::CopyView& aView, const Json& aRequest, Coop::Attack& aAttack)
{
    if (!aRequest.at("attacker").is_number_unsigned() || !aRequest.at("victim").is_number_unsigned())
        return "expected two unsigned actor subjects";
    const Coop::SubjectId lead{aRequest.at("attacker").get<uint64_t>()};
    const Coop::SubjectId victim{aRequest.at("victim").get<uint64_t>()};
    if (lead == Coop::SubjectId{} || victim == Coop::SubjectId{} || lead == victim)
        return "expected distinct nonzero actor subjects";
    aAttack.attacker = Life(aView, lead);
    aAttack.victim = Life(aView, victim);
    return nullptr;
}

Actor* Participant(const Coop::PairActor& aSeen, Coop::ActorLife aBody, Coop::WorldId aWorld)
{
    auto* actor = Cast<Actor>(TESForm::GetById(aSeen.key.form));
    const bool live = actor && !actor->IsDeleted() && !actor->IsDisabled();
    return live && aSeen.key.world == aWorld && aSeen.key.body == aBody ? actor : nullptr;
}

// Watches the victim's graph and both death events. Returns why it cannot.
const char* Arm(const Coop::Attack& aAttack, const Coop::PairActor& aLead, const Coop::PairActor& aSeen, Actor& aVictim)
{
    if (aLead.dead || aSeen.dead || aLead.instance || aSeen.instance || aLead.killFlag || aSeen.killFlag)
        return "arm before the attack with two live unpaired actors";
    auto* dispatcher = EventDispatcherManager::Get();
    auto* graph = dispatcher ? Listen(aVictim) : nullptr;
    if (!graph)
        return "victim graph or native death events unavailable";
    {
        std::lock_guard guard(s_listener.lock);
        s_listener.victim = &aVictim;
        s_listener.events = {};
    }
    dispatcher->deathEvent.RegisterSink(&s_listener);
    s_watch.emplace(Watch{aAttack, {aLead.key, aSeen.key}, graph, dispatcher});
    s_problem.clear();
    return nullptr;
}
} // namespace

void StopPairStatus()
{
    if (s_watch)
    {
        auto* graph = s_watch->graph;
        graph->animationGraphEvents.UnRegisterSink(&s_listener);
        s_watch->dispatcher->deathEvent.UnRegisterSink(&s_listener);
        s_watch.reset();
        {
            std::lock_guard guard(s_listener.lock);
            s_listener.victim = nullptr;
        }
        if (InterlockedDecrement(&graph->refCount) == 0)
            delete graph;
    }
    s_problem.clear();
}

void PollPairStatus()
{
    if (!s_watch)
        return;
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto* port = Coop::Runtime::Ports().kills;
    if (view && port && Coop::Runtime::Ready() && view->world == s_watch->keys.victim.world)
    {
        const auto seen = port->Observe(s_watch->attack);
        if (CheckActors(s_watch->keys, seen))
            Record(*s_watch, seen);
        return;
    }
    StopPairStatus();
    s_problem = "pair watch lost its world or session";
}

Json PairStatus(const Json& aRequest)
{
    const auto op = aRequest.value("op", "read");
    if (op == "stop")
    {
        StopPairStatus();
        return {{"ok", true}};
    }
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto* port = Coop::Runtime::Ports().kills;
    if (!view || !Coop::Runtime::Ready())
        return Error("pair_status needs a loaded local session");
    if (!port)
        return Error("Runtime::Ports().kills is not bound");
    auto result = PlayerState(*view);
    if (result.is_null())
        return Error("pair_status needs a player, cell, controls and camera");
    if (op == "check")
        return result;

    const bool named = op == "inspect" || op == "arm";
    if (!named && op != "read")
        return Error("unknown pair_status operation");
    if (named && s_watch)
        return Error("stop the previous pair watch first");
    if (!named && !s_watch)
        return Error(s_problem.empty() ? "arm pair_status before reading" : s_problem.c_str());
    Coop::Attack attack;
    if (!named)
        attack = s_watch->attack;
    else if (const auto* problem = ReadAttack(*view, aRequest, attack))
        return Error(problem);

    const auto seen = port->Observe(attack);
    if (s_watch && !CheckActors(s_watch->keys, seen))
        return Error(s_problem.c_str());
    if (!seen.attacker || !seen.victim)
    {
        if (op == "arm")
            return Error("pair bindings unavailable");
        result["ready"] = false;
        return result;
    }
    auto* lead = Participant(*seen.attacker, attack.attacker, view->world);
    auto* victim = Participant(*seen.victim, attack.victim, view->world);
    if (!lead || !victim || lead == victim)
        return Error("native participants unavailable in this world");

    result["ready"] = true;
    result["attacker"] = NativeActor(*lead, *seen.attacker);
    result["victim"] = NativeActor(*victim, *seen.victim);
    if (named && lead == PlayerCharacter::Get() && !seen.attacker->dead && !seen.victim->dead && lead->currentProcess &&
        victim->currentProcess)
    {
        ENGINE_FUNCTION(reach, 38538);
        ENGINE_FUNCTION(pick, 47272);
        ENGINE_FUNCTION(wouldKill, 38559);
        const auto* target = pick(lead, reach(lead), nullptr);
        result["attack_target"] = target ? target->formID : 0;
        result["should_attack_kill"] = wouldKill(lead, victim);
    }
    if (op == "arm")
        if (const auto* problem = Arm(attack, *seen.attacker, *seen.victim, *victim))
            return Error(problem);
    if (s_watch)
        result["watch"] = Evidence(*s_watch);
    return result;
}
} // namespace TestHarness
