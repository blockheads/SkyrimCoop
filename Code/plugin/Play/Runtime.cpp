#include <Actor.h>
#include <ContainerEvents.h>
#include <Intercepts/ActorBase.h>
#include <Intercepts/Actors.h>
#include <Intercepts/Combat.h>
#include <Intercepts/FormIds.h>
#include <Intercepts/Graphs.h>
#include <Intercepts/Holders.h>
#include <Intercepts/LiveMenus.h>
#include <Intercepts/Mounts.h>
#include <Intercepts/Pairs.h>
#include <Intercepts/Pickup.h>
#include <Intercepts/SaveList.h>
#include <Intercepts/Time.h>
#include <Intercepts/Travel.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <Interface/UI.h>
#include <LoadGameEvents.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <SaveLoad.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Animation/ActorAnimation.h>
#include <adapters/Animation/GraphInternalState.h>
#include <adapters/Combat/Fighting.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Mounts/Riding.h>
#include <adapters/Pairs/Pairs.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Saves/SaveList.h>
#include <adapters/Time/Time.h>
#include <adapters/Time/TravelClock.h>
#include <adapters/Travel/PlayerTravel.h>
#include <atomic>
#include <chrono>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <core/Profile.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <inventory/rules/Take.h>
#include <join/rules/PortableForm.h>
#include <movement/rules/Overlap.h>
#include <party/rules/Ownership.h>
#include <spdlog/spdlog.h>
#include <time/rules/Clock.h>
#include <time/rules/Menus.h>
#include <time/rules/Rest.h>

namespace Coop::Runtime
{
namespace
{
using Native::Riding;
bool Paired(const ActorKey& aKey);

Native::ActorCopies s_actors(&DecideActorMode, &DecideOverlaps);
Native::ActorAnimation s_animation(s_actors, {&Hooks::UpdateGraph, &Hooks::SendGraphEvent, &Hooks::GeneratePose,
                                              &Riding::Driving, &Paired});
Riding s_riding(s_actors, s_animation);
Native::Pairs s_pairs{s_actors, s_animation};
Native::PlayerTravel s_travel(s_actors);
Native::PlacedItems s_inventory(&Hooks::GrantedPickup);
Native::Containers s_holders(s_actors);
std::atomic<std::shared_ptr<GameInput>> s_input;
bool CanAct()
{
    const auto input = s_input.load();
    return input && input->CanAct();
}
Native::Fighting s_combat{
    s_actors, &CanAct,
    [](const ActorKey& aVictim, std::optional<ActorLife> aKiller) { return s_pairs.Die(aVictim, aKiller); },
    [](TESObjectREFR* apActor) { return s_pairs.Protected(apActor); }};
constexpr uint32_t kPlayer = 0x14;

std::shared_ptr<RideInputs> Rides()
{
    const auto input = s_input.load();
    return input && input->CanAct() ? input->rides.load() : nullptr;
}

void ConnectMounts()
{
    s_riding.Install({.begin =
                          [](WorldId aWorld, ActorLife aRider, ActorLife aHorse) {
                              const auto rides = Rides();
                              return rides ? rides->Begin(aWorld, aRider, aHorse) : std::nullopt;
                          },
                      .started =
                          [](WorldId aWorld, const RidePress& aPress, bool aStarted, std::optional<Interaction> aLink) {
                              if (const auto rides = Rides())
                                  rides->Started(aWorld, aPress, aStarted, aLink);
                          },
                      .board =
                          [](WorldId aWorld, ActorLife aHorse, ActorLife aDriver, bool aActivate) {
                              const auto rides = Rides();
                              return rides && rides->Board(aWorld, aHorse, aDriver, aActivate);
                          },
                      .detached =
                          [](const Interaction& aLink) {
                              if (const auto rides = Rides())
                                  rides->Detached({aLink});
                          },
                      .driving =
                          [](WorldId aWorld, ActorLife aHorse) {
                              const auto rides = Rides();
                              return rides && rides->Driving(aWorld, aHorse);
                          }});
    static constexpr Hooks::MountCallbacks callbacks{.start = &Riding::Initiate,
                                                     .offer = &Riding::Offer,
                                                     .activate = &Riding::Activate,
                                                     .attached = &Riding::Attached,
                                                     .detach = &Riding::Detach,
                                                     .seat = &Riding::SeatRider,
                                                     .result = &Riding::SeatResult,
                                                     .controller = &Riding::Controller,
                                                     .graphs = &Riding::Graphs,
                                                     .read = &Riding::Read,
                                                     .done = &Riding::Done};
    Hooks::SetMountCallbacks(&callbacks);
}

bool Paired(const ActorKey& aKey)
{
    return s_pairs.OwnsGraph(aKey);
}

Native::Time s_time({&Hooks::AdvanceCalendar, &Hooks::SetRate, &Hooks::FadeWeather, &Hooks::BeginRest, &ClockRate,
                     &SessionFlags, &Hooks::LiveMenusInstalled});

std::shared_ptr<GameInput> TimeInput()
{
    const auto queue = s_input.load();
    return queue && queue->CanAct() && s_time.Active() ? queue : nullptr;
}

bool Playing()
{
    return TimeInput() != nullptr;
}

bool ChooseRest(const FxDelegateArgs& aArgs)
{
    const auto queue = TimeInput();
    if (!queue)
        return false;
    const auto* menu = static_cast<const SleepWaitMenu*>(aArgs.menu);
    if (menu && aArgs.numArgs && aArgs.args && (aArgs.args[0].type & GFxValue::kTypeMask) == GFxValue::kNumber)
    {
        const double hours = aArgs.args[0].value.number;
        if (ValidHours(hours) && s_time.Request())
            queue->rest.Post(RestChoice{static_cast<uint32_t>(hours), menu->sleeping});
    }
    return true;
}

bool CancelRest()
{
    const auto queue = TimeInput();
    if (!queue || !s_time.Resting())
        return false;
    queue->rest.Post(std::nullopt);
    return true;
}

bool RestMessage(const SleepWaitMenu& aMenu, const UIMessage& aMessage)
{
    if (!Playing())
        return false;
    if (aMessage.eType == UIMessage::kUpdate)
        return s_time.SuppressUpdate();
    if (aMenu.active && (aMessage.eType == UIMessage::kHide || aMessage.eType == UIMessage::kForceHide))
        return CancelRest();
    return false;
}

void TravelPermission(bool aQuery, bool aAllowed)
{
    if (aQuery || aAllowed)
        return;
    if (const auto input = s_input.load(); input && input->CanAct())
        if (const auto gate = input->travel.load())
            gate->MapRefused();
}

uintptr_t ProcessTravel(PlayerCharacter* apPlayer, Engine::SignatureOf<40438>* apReal)
{
    const auto input = s_input.load();
    const auto gate = input && input->CanAct() ? input->travel.load() : nullptr;
    if (!gate)
        return apReal(apPlayer);

    TravelGate::Pass pass{TravelGate::Step::Run};
    if (const auto queued = Native::QueuedTravel(*apPlayer))
    {
        pass = gate->Before(*queued);
        if (pass.step == TravelGate::Step::Cancel)
            Native::CancelTravel(*apPlayer);
        if (pass.step != TravelGate::Step::Run)
            return 0;
    }
    // 40438 also builds moves internally (jail). Its return is set only after a native move.
    Native::TravelClock clock;
    const auto moved = apReal(apPlayer);
    if (moved && input->CanAct())
    {
        pass.hours = clock.Hours();
        gate->Moved(pass);
    }
    return moved;
}

bool Intercept(const TESObjectREFR* apObject, int32_t aCount)
{
    const auto queue = s_input.load();
    if (!queue || !queue->CanAct())
        return false;
    const auto id = Native::PlacedId(apObject);
    if (!id)
        return false;
    if (aCount > 0 && queue->CanAct())
        queue->pickups.Post(*id);
    return true;
}

bool AfterActivate(bool aBefore, bool aAfter, bool aPending)
{
    const auto queue = s_input.load();
    if (!queue || !queue->CanAct() || aBefore == aAfter)
        return false;
    if (aAfter)
        s_inventory.HoldAttempted();
    return ConsumeFailedHold(aBefore, aAfter, aPending, Native::Target().has_value());
}

void WorldChanged()
{
    PreparingLoad();
    ObservedWorld();
}

void Appeared(uint32_t aForm)
{
    if (const auto input = s_input.load())
        input->appeared.Post(SubjectId{aForm});
}

bool Active()
{
    const auto input = s_input.load();
    return input && input->CanAct();
}

void Reader(bool aBegin)
{
    Native::MenuReader(aBegin);
    if (!aBegin && Native::PlayerBagAvailable())
        if (const auto input = s_input.load(); input && input->CanAct())
            input->readersFinished = true;
}

void Opened(uint32_t aHandle)
{
    const auto input = s_input.load();
    if (input && input->CanAct())
        input->holders.Post(Native::OpenHolderMenu(aHandle));
}

bool Move(const TESObjectREFR* apFrom, const TESObjectREFR* apTo, const TESBoundObject* apBase, ExtraDataList* apList,
          int32_t aCount, ITEM_REMOVE_REASON aReason)
{
    const auto input = s_input.load();
    if (!input || !input->CanAct())
        return false;
    auto selection = Native::SelectHolderItem(apFrom, apTo, apBase, apList, aCount, aReason);
    if (selection.input)
        input->holders.Post(std::move(*selection.input));
    return selection.intercepted;
}

bool SuppressLocalAction(const Actor* apActor)
{
    return s_actors.Mode(apActor) != ActorMode::Local;
}

uint16_t ReadLevel(const Actor* apActor)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::level);
    return s_actors.Level(apActor);
}

bool SuppressRegeneration(const Actor* apActor)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::regenerate);
    return SuppressLocalAction(apActor);
}

void ValueChanged(const Actor* apActor, uint32_t aValue)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::value);
    s_actors.ValueChanged(apActor, aValue);
}

bool UpdateCopy(Actor* apActor)
{
    if (Riding::Driving(apActor))
        return false;
    if (s_actors.Following(apActor))
        return true;
    const auto mode = s_actors.Mode(apActor);
    if (mode == ActorMode::Copy)
    {
        const auto key = s_actors.Key(apActor);
        if (key)
            Native::Upkeep(*apActor, s_pairs.ClipDeathAllowed(*key));
    }
    return mode != ActorMode::Local;
}

bool ChoosePackage(Actor* apActor)
{
    if (Riding::Driving(apActor))
        return false;
    if (s_actors.Following(apActor))
        return true;
    const auto mode = s_actors.Mode(apActor);
    if (mode == ActorMode::Copy)
        Native::KeepIdlePackage(*apActor);
    return mode != ActorMode::Local;
}

void Moved(uint32_t aFrom, uint32_t aTo, uint32_t aBase)
{
    const auto input = s_input.load();
    if (!input || !input->CanAct())
        return;
    if (aFrom == kPlayer || aTo == kPlayer)
    {
        input->changed.Post(ItemId{aBase});
        Native::SignalProgress();
    }
    if (aFrom && aFrom != kPlayer)
        input->holderChanges.Post(aFrom);
    if (aTo && aTo != kPlayer && aTo != aFrom)
        input->holderChanges.Post(aTo);
}

void Changed(uint32_t aActor, uint32_t aBase)
{
    Moved(0, aActor, aBase);
}
} // namespace

void PreparingLoad()
{
    // PrepareForLoad can reuse placed actors before the next main loop. Withdraw the
    // immutable views immediately. Their readers can finish without resolving a handle.
    s_combat.DetachJobs();
    s_pairs.DetachJobs();
    const auto input = s_input.load();
    if (!input)
        return;
    input->replaced = true;
    Riding::DetachJobs();
    Native::ForgetHolderMenu();
    s_time.Detach();
    s_actors.DetachJobs();    // includes movement targets and collision exceptions
    s_animation.DetachJobs(); // file readers drain separately on the frame thread
}

void ConnectHooks()
{
    WatchStorage();
    ConnectMounts();
    Hooks::BindPairs<s_pairs>();
    Hooks::BindCombat<s_combat>();
    Hooks::SetActorBaseChangeCallback(&Native::ActorBaseChanged);
    Hooks::SetSaveListCallbacks({&Native::ShowEmptySaveList, &Native::CharacterRowsBuilt});
    Native::SetAliasSelector(&SelectAlias);
    Native::FormState::SetChecks({&PortableForm::InspectBase, &PortableForm::InspectGlobal});
    Hooks::SetFormIdCallbacks({&Native::FormState::WriteId, &Native::FormState::ReadId});
    ContainerEvents::Configure(&Moved, &Changed);
    Hooks::SetActorCallbacks(
        {.level = &ReadLevel,
         .combat = &SuppressLocalAction,
         .regenerate = &SuppressRegeneration,
         .value = &ValueChanged,
         .update = &UpdateCopy,
         .package = &ChoosePackage,
         .move = [](Actor* apActor,
                    float aDelta) { return !Riding::Driving(apActor) && s_actors.Step(apActor, aDelta, &Paired); },
         .refuseModel = [](TESObjectREFR* apReference) { return s_actors.RefuseModel(apReference); },
         .loaded = [](uint32_t aHandle) { s_actors.FinishedLoading(aHandle); },
         .queueDelete = [](const void* apJob, uint32_t aHandle) { s_actors.QueueDelete(apJob, aHandle); },
         .finishDelete = [](const void* apJob, uint32_t aHandle) { s_actors.FinishDelete(apJob, aHandle); },
         .passThrough = [](uint32_t aFirst, uint32_t aSecond) { return s_actors.PassThrough(aFirst, aSecond); }});
    Hooks::SetGraphCallbacks(
        {.update = [](BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData,
                      void* apScratch) { return s_animation.Update(apGraph, apData, apScratch); },
         .step = &Native::ActorAnimation::Step,
         .match = &Native::ActorAnimation::Match,
         .scene = [](BSSynchronizedClipGenerator* apClip, const hkbContext& aContext, float aStep,
                     Engine::SignatureOf<63050>* apReal) { s_animation.Scene(apClip, aContext, aStep, apReal); },
         .event = [](BShkbAnimationGraph* apGraph,
                     const BSFixedString* apEvent) { return s_animation.Event(apGraph, apEvent); },
         .generate = [](BShkbAnimationGraph* apGraph) { s_animation.Generate(apGraph); },
         .load = [](Actor* apActor, const void* apManager, uint32_t aSlot,
                    const BSFixedString* apEvent) { s_animation.Load(apActor, apManager, aSlot, apEvent); },
         .forget =
             [](const void* apManager) {
                 s_pairs.Forget(apManager);
                 s_animation.Forget(apManager);
             },
         .restoreWalk = &GraphInternalState::RestoreWalk,
         .clone = &Native::ActorAnimation::Clone});
    Hooks::SetHolderCallbacks({&Active, &Reader, &Opened, &Move});
    Hooks::SetTimeCallbacks({
        .skip = [](TimeData& aTime, float aSeconds) { return Playing() && s_time.Skip(aTime, aSeconds); },
        .rate = [](float aRate) { return Playing() ? s_time.Requested(aRate) : aRate; },
        .weather =
            [](TESWeather* apWeather, bool aOverride) {
                if (Playing())
                    s_time.Weather(apWeather, aOverride);
            },
        .updating =
            [](Sky& aSky) {
                if (Playing())
                    s_time.Updating(aSky);
            },
        .choose = &ChooseRest,
        .cancel = &CancelRest,
        .consume = &RestMessage,
    });
    Hooks::SetLiveMenuCallbacks({
        .playing = &Playing,
        .opening =
            [](UI& aUi, IMenu& aMenu) {
                if (Playing())
                    s_time.Opening(aUi, aMenu);
            },
        .mapOpen = [] { return Playing() && s_time.MapOpen(); },
        .model =
            [](bool aHide) {
                if (Playing() && (!aHide || s_time.MapOpen()))
                    s_time.PlayerModel(aHide);
            },
        .localMap =
            [](MapMenu& aMenu) {
                if (Playing() && !aMenu.PausesGame())
                    aMenu.ClearFlag(IMenu::kFreezeFrameBackground);
            },
        .consume =
            [](MapMenu& aMenu, const UIMessage& aMessage) {
                return Playing() && !aMenu.PausesGame() && aMessage.eType == UIMessage::kUpdate &&
                       aMessage.menu != "MapMenu";
            },
    });
    Hooks::SetPickupCallbacks(&Intercept, &AfterActivate);
    Hooks::SetTravelCallbacks(&ProcessTravel, &TravelPermission);
    LoadGameEvents::Configure(&WorldChanged, &Appeared);
}

bool Ready()
{
    return Native::InWorld();
}

GamePorts Ports()
{
    return {.inventory = s_inventory,
            .copies = &s_actors,
            .movement = &s_actors,
            .animation = &s_animation,
            .saves = &Saves(),
            .mounts = &s_riding,
            .kills = &s_pairs,
            .holders = &s_holders,
            .time = &s_time,
            .combat = &s_combat,
            .travel = &s_travel,
            .companions = &s_travel};
}

void Attach(std::shared_ptr<GameInput> aInput)
{
    if (s_input.load() == aInput)
        return;
    if (aInput)
    {
        LoadGameEvents::Start();
        ContainerEvents::Start();
    }
    Native::ForgetHolderMenu();
    s_input.store(std::move(aInput));
}

Native::ClipStatus PendingClips()
{
    return s_animation.Clips();
}

std::size_t PendingDeletions()
{
    return s_actors.PendingDeletions();
}

bool NativeDeletionPending()
{
    return PendingDeletions() != 0;
}

namespace
{
bool FinishCopyJobs()
{
    if (!s_actors.Deleting() && !s_actors.PendingRetirements())
        return true;
    const auto* game = BGSSaveLoadGame::Get();
    if (!game || game->IsSavingOrLoading() || Native::Creation::Loading())
        return false;
    s_actors.CheckDeletions();
    if (!s_actors.PendingRetirements())
        return !s_actors.Deleting();
    if (!Ready() && !Native::Creation::MainMenu())
        return false;
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    return s_actors.FinishRetirements(static_cast<uint64_t>(now)) && !s_actors.Deleting();
}
} // namespace

bool FinishNativeJobs()
{
    const bool seatsReleased = s_riding.FinishRetirements();
    const bool retired = FinishCopyJobs();
    const bool idle = s_animation.ReapAndCheckIdle();
    static bool delayed{};
    const auto status = PendingClips();
    const bool overdue = status.oldestMs >= 5000;
    if (overdue && !delayed)
        spdlog::warn("Animation file read waiting {} ms ({} pending, {} detached)", status.oldestMs, status.pending,
                     status.detached);
    delayed = overdue;
    return idle && retired && seatsReleased && !s_pairs.HasPending();
}

void Stop()
{
    Attach(nullptr);
    s_riding.Shutdown();
    Hooks::SetMountCallbacks(nullptr);
    Native::StopWatchingProgress();
    ContainerEvents::Stop();
    LoadGameEvents::Stop();
}
} // namespace Coop::Runtime
