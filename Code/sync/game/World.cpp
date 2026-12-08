#include <core/World.h>

#include <core/IEngine.h>
#include <core/CreatedIds.h>
#include <ports/IActorBridge.h>
#include <physics/IBodyBridge.h>
#include <tools/IDevToolsBridge.h>
#include <animation/IAnimationBody.h>
#include <ports/IFormBridge.h>
#include <ports/IGuestEngine.h>
#include <ports/IHostEngine.h>
#include <join/IJoinBridge.h>
#include <ports/IPlayerBridge.h>
#include <ports/IWorldBridge.h>
#include <animation/ActionClaims.h>
#include <animation/GraphStream.h>
#include <core/TransportService.h>
#include <core/RunnerService.h>
#include <world/ObjectService.h>
#include <actorstate/ActorValueService.h>
#include <items/InventoryService.h>
#include <magic/EffectVisualsService.h>
#include <scripts/CutsceneService.h>
#include <scripts/SystemQuestService.h>
#include <actorstate/AiStateService.h>
#include <actorstate/ActorStateService.h>
#include <characters/ClaimService.h>
#include <combat/KillMoveService.h>
#include <core/CopyRecords.h>
#include <core/CopyRecordsService.h>
#include <actorstate/PerkService.h>
#include <dialogue/DialogueService.h>
#include <dialogue/SpeechService.h>
#include <animation/GraphStreamService.h>
#include <mounts/MountService.h>
#include <movement/MovementService.h>
#include <physics/BodyService.h>
#include <tools/BugReportService.h>
#include <crime/CrimeService.h>
#include <time/WaitService.h>
#include <join/JoinService.h>
#include <join/SaveService.h>
#include <followers/FollowerService.h>
#include <join/SteamService.h>
#include <magic/MagicService.h>
#include <time/CommandService.h>
#include <tools/DevToolsService.h>
#include <time/TimeScaleService.h>
#include <core/PlayerService.h>
#include <death/DeathService.h>
#include <combat/CombatService.h>
#include <game/GuestService.h>
#include <travel/MapService.h>
#include <travel/PartyMarkerService.h>
#include <game/HostService.h>
#include <game/SessionEnd.h>
#include <core/SessionService.h>
#include <characters/CharacterService.h>
#include <travel/TravelService.h>
#include <core/UpdateEvent.h>

#include <spdlog/spdlog.h>

#include <atomic>
#include <thread>
#include <unordered_set>

namespace
{
// The running game's World (World::Get).
World*& Current() noexcept
{
    static World* s_pCurrent = nullptr;
    return s_pCurrent;
}

#if COOP_TEST_HARNESS || defined(DEBUG)
// World::Get() off the update and the main thread (where SetCurrent ran) is logged once per caller and thread.
std::atomic<std::thread::id>& MainThread() noexcept
{
    static std::atomic<std::thread::id> s_mainThread;
    return s_mainThread;
}
int& InUpdate() noexcept
{
    thread_local int t_inUpdate = 0;
    return t_inUpdate;
}

void CheckThread(const void* apCaller) noexcept
{
    thread_local std::unordered_set<const void*> t_logged;
    if (!InUpdate() && std::this_thread::get_id() != MainThread().load() && t_logged.insert(apCaller).second)
        spdlog::error("World::Get() off the game's thread: thread {}, called from {}", std::hash<std::thread::id>{}(std::this_thread::get_id()), apCaller);
}
#endif

// The ports the services look up, before the first of them (TransportService) is made. Each by its own interface:
// with multiple inheritance, entt's ctx().emplace<T&> keeps the pointer as given.
std::unique_ptr<IEngine> Registered(World& aWorld, std::unique_ptr<IEngine> apEngine)
{
    aWorld.ctx().emplace<IActorBridge&>(apEngine->Actors());
    aWorld.ctx().emplace<IFormBridge&>(apEngine->Forms());
    aWorld.ctx().emplace<IPlayerBridge&>(apEngine->Player());
    aWorld.ctx().emplace<IWorldBridge&>(apEngine->WorldBridge());
    aWorld.ctx().emplace<IBodyBridge&>(apEngine->Bodies());
    aWorld.ctx().emplace<IJoinBridge&>(apEngine->Join());
    aWorld.ctx().emplace<IDevToolsBridge&>(apEngine->DevTools());
    aWorld.ctx().emplace<IAnimationBody&>(apEngine->AnimationBodies());
    return apEngine;
}
} // namespace

World::World(std::unique_ptr<IEngine> apEngine)
    : m_pEngine(Registered(*this, std::move(apEngine)))
    , m_pGraphStreams(std::make_unique<GraphStreams>())
    , m_pActionClaims(std::make_unique<ActionClaims>())
    , m_runner(m_dispatcher)
    , m_transport(*this, m_dispatcher)
    , m_pCreatedIds(&ctx().emplace<CreatedIds>())
{
    m_pEngine->AddFirstServices(*this);
    // Before CharacterService: an arrival drops the copies the old cell took before they are checked.
    ctx().emplace<TravelService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<IFormBridge&>(),
                                 ctx().at<IPlayerBridge&>());
    ctx().emplace<CopyRecords>(); // before CharacterService: its Ride part
    ctx().emplace<CharacterService>(*this, m_dispatcher, m_transport,
                                   ctx().at<IActorBridge&>(), ctx().at<IFormBridge&>(), ctx().at<IPlayerBridge&>());
    ctx().emplace<GraphStreamService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>());
    ctx().emplace<MountService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<IPlayerBridge&>(),
                                ctx().at<CharacterService>());
    ctx().emplace<MovementService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<IPlayerBridge&>());
    ctx().emplace<SpeechService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<IActorBridge&>());
    m_pEngine->AddServicesAfterCharacters(*this);
    ctx().emplace<ObjectService>(*this, m_dispatcher, m_transport,
                                  ctx().at<IFormBridge&>(), ctx().at<IActorBridge&>());
    ctx().emplace<TimeScaleService>(*this, m_dispatcher, m_transport);
    ctx().emplace<WaitService>(*this, m_dispatcher, m_transport, m_pEngine->Wait());
    ctx().emplace<BodyService>(*this, m_dispatcher, m_pEngine->Bodies());
    ctx().emplace<CrimeService>(*this, m_dispatcher, m_transport, m_pEngine->Crime());
    ctx().emplace<SessionService>(*this, m_dispatcher);
    ctx().emplace<ActorValueService>(*this, m_dispatcher, m_transport);
    ctx().emplace<MagicService>(*this, m_dispatcher, m_transport,
                               ctx().at<IActorBridge&>(), ctx().at<IFormBridge&>());
    ctx().emplace<EffectVisualsService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>());
    ctx().emplace<PerkService>(m_dispatcher, m_transport, ctx().at<IActorBridge&>());
    ctx().emplace<CopyRecordsService>(*this, m_dispatcher, m_transport, ctx().at<CopyRecords>());
    ctx().emplace<AiStateService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<CopyRecords>());
    ctx().emplace<ActorStateService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<CopyRecords>());
    ctx().emplace<ClaimService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>());
    ctx().emplace<KillMoveService>(*this, m_dispatcher, ctx().at<IActorBridge&>());
    ctx().emplace<InventoryService>(*this, m_dispatcher, m_transport, ctx().at<IActorBridge&>(), ctx().at<IFormBridge&>(),
                                   ctx().at<CopyRecords>());
    ctx().emplace<CutsceneService>(m_dispatcher, m_transport);
    ctx().emplace<SystemQuestService>(*this, m_dispatcher, m_transport);
    ctx().emplace<BugReportService>(*this, m_dispatcher, m_transport, m_pEngine->BugReports());
    ctx().emplace<DialogueService>(*this, m_dispatcher, m_transport, m_pEngine->Dialogue());
    ctx().emplace<CommandService>(m_transport, m_dispatcher);
    ctx().emplace<DevToolsService>(*this, m_dispatcher, m_transport, m_pEngine->DevTools());
    ctx().emplace<PlayerService>(*this, m_dispatcher, m_transport, ctx().at<IPlayerBridge&>(), ctx().at<IFormBridge&>());
    ctx().emplace<DeathService>(*this, m_dispatcher, m_transport, ctx().at<IPlayerBridge&>(), ctx().at<IActorBridge&>());
    ctx().emplace<CombatService>(*this, m_transport, m_dispatcher, ctx().at<IFormBridge&>(), ctx().at<IActorBridge&>(),
                                 ctx().at<IPlayerBridge&>());
    ctx().emplace<MapService>(*this, m_dispatcher, m_transport);
    ctx().emplace<PartyMarkerService>(*this, m_dispatcher, ctx().at<IActorBridge&>(), ctx().at<IPlayerBridge&>());
    ctx().emplace<HostService>(*this, m_dispatcher, [this] { return m_pEngine->MakeHostEngine(); });
    ctx().emplace<GuestService>(*this, m_dispatcher, [this] { return m_pEngine->MakeGuestEngine(); });
    ctx().emplace<SteamService>(*this, m_dispatcher, m_pEngine->Steam());
    ctx().emplace<JoinService>(*this, m_dispatcher, m_pEngine->Join());
    ctx().emplace<SaveService>(*this, m_dispatcher);
    WireSessionEnd(*this);
    ctx().emplace<FollowerService>(*this, m_dispatcher, ctx().at<IPlayerBridge&>());
    m_pEngine->Started(*this);
}

World::~World()
{
    // The services live in the registry's context, which is destroyed after our own members: their
    // connections to m_dispatcher would be released against a dispatcher already gone (it crashed
    // hot reloads now and then). They go first, newest first.
    if (Current() == this)
        WorldGate::Close(); // hooks on other threads find no World from here; the services still do
    m_pEngine->Stopping(*this);
    ctx().erase<FollowerService>();
    ctx().erase<SaveService>();
    ctx().erase<JoinService>();
    ctx().erase<SteamService>();
    ctx().erase<GuestService>();
    ctx().erase<HostService>();
    ctx().erase<PartyMarkerService>();
    ctx().erase<MapService>();
    ctx().erase<CombatService>();
    ctx().erase<DeathService>();
    ctx().erase<PlayerService>();
    ctx().erase<DevToolsService>();
    ctx().erase<CommandService>();
    ctx().erase<DialogueService>();
    ctx().erase<BugReportService>();
    ctx().erase<SystemQuestService>();
    ctx().erase<CutsceneService>();
    ctx().erase<PerkService>();
    ctx().erase<InventoryService>();
    ctx().erase<KillMoveService>();
    ctx().erase<ClaimService>();
    ctx().erase<ActorStateService>();
    ctx().erase<AiStateService>();
    ctx().erase<CopyRecordsService>();
    ctx().erase<EffectVisualsService>();
    ctx().erase<MagicService>();
    ctx().erase<ActorValueService>();
    ctx().erase<SessionService>();
    ctx().erase<BodyService>();
    ctx().erase<WaitService>();
    ctx().erase<CrimeService>();
    ctx().erase<TimeScaleService>();
    ctx().erase<ObjectService>();
    m_pEngine->RemoveServicesAfterCharacters(*this);
    ctx().erase<SpeechService>();
    ctx().erase<MovementService>();
    ctx().erase<MountService>();
    ctx().erase<GraphStreamService>();
    ctx().erase<CharacterService>();
    ctx().erase<CopyRecords>();
    ctx().erase<TravelService>();
    m_pEngine->RemoveFirstServices(*this);
    if (Current() == this)
        Current() = nullptr;
}

void World::Update() noexcept
{
#if COOP_TEST_HARNESS || defined(DEBUG)
    ++InUpdate();
    m_pEngine->Frame(*this);
    --InUpdate();
#else
    m_pEngine->Frame(*this);
#endif
}

void World::Step(double aDeltaSeconds, double aEngineFrameMs) noexcept
{
    m_frameClock.Advance(GetTick(), aEngineFrameMs);
    m_copyClock.Advance(m_frameClock.Now(), aEngineFrameMs);
    m_pGraphStreams->SetTick(m_frameClock.Now());
    // Force run this before so we get the tasks scheduled to run
    m_runner.OnUpdate(UpdateEvent(aDeltaSeconds));
    m_dispatcher.trigger(UpdateEvent(aDeltaSeconds));
    m_connected.store(m_transport.IsConnected(), std::memory_order_relaxed);
}

World& World::Get() noexcept
{
#if COOP_TEST_HARNESS || defined(DEBUG)
    CheckThread(__builtin_return_address(0));
#endif
    return *Current();
}

// Hooks on other threads reach the World only through the gate: it opens with a World and closes before there is none.
void World::SetCurrent(World* apWorld) noexcept
{
    if (!apWorld)
        WorldGate::Close();
    Current() = apWorld;
    if (!apWorld)
        return;
#if COOP_TEST_HARNESS || defined(DEBUG)
    MainThread() = std::this_thread::get_id();
#endif
    WorldGate::Open();
}

RunnerService& World::Runner() noexcept
{
    return Current()->m_runner;
}

bool World::Queue(std::function<void()> aFunctor) noexcept
{
    const WorldGate::Reader cWorld;
    if (cWorld)
        Runner().Queue(std::move(aFunctor));
    return static_cast<bool>(cWorld);
}

bool World::Hosts() noexcept
{
    return Current()->IsHosting();
}

bool World::Connected() noexcept
{
    return Current()->m_connected.load(std::memory_order_relaxed);
}

uint64_t World::FrameTick() noexcept
{
    return Current()->GetFrameTick();
}

GraphStreams& World::Streams() noexcept
{
    return *Current()->m_pGraphStreams;
}

CreatedIds& World::Created() noexcept
{
    return *Current()->m_pCreatedIds;
}

RunnerService& World::GetRunner() noexcept
{
    return m_runner;
}

TransportService& World::GetTransport() noexcept
{
    return m_transport;
}

IActorBridge& World::GetActorBridge() noexcept
{
    return ctx().at<IActorBridge&>();
}

IFormBridge& World::GetFormBridge() noexcept
{
    return ctx().at<IFormBridge&>();
}

IPlayerBridge& World::GetPlayerBridge() noexcept
{
    return ctx().at<IPlayerBridge&>();
}

IWorldBridge& World::GetWorldBridge() noexcept
{
    return ctx().at<IWorldBridge&>();
}

uint64_t World::GetTick() const noexcept
{
    return m_transport.GetTick();
}

SessionService& World::GetSessionService() noexcept
{
    return ctx().at<SessionService>();
}

TravelService& World::GetTravelService() noexcept
{
    return ctx().at<TravelService>();
}

CharacterService& World::GetCharacterService() noexcept
{
    return ctx().at<CharacterService>();
}

Hosting& World::GetHosting() noexcept
{
    return GetHostService();
}

HostService& World::GetHostService() noexcept
{
    return ctx().at<HostService>();
}
