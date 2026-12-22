#include <AI/AIProcess.h>
#include <Actor.h>
#include <Forms/TESPackage.h>
#include <ContainerEvents.h>
#include <Intercepts/ActorBase.h>
#include <Intercepts/Actors.h>
#include <Intercepts/Combat.h>
#include <Intercepts/Crime.h>
#include <Intercepts/Death.h>
#include <Intercepts/Dialogue.h>
#include <Intercepts/DragonSouls.h>
#include <Intercepts/FormIds.h>
#include <Intercepts/Graphs.h>
#include <Intercepts/HeadTracking.h>
#include <Intercepts/Magic.h>
#include <Intercepts/Mounts.h>
#include <Intercepts/Objects.h>
#include <Intercepts/Pairs.h>
#include <Intercepts/Quests.h>
#include <Intercepts/SaveList.h>
#include <Intercepts/Screen.h>
#include <Intercepts/Scripts.h>
#include <Intercepts/Spatial.h>
#include <Intercepts/Stealth.h>
#include <LoadGameEvents.h>
#include <Play/Death.h>
#include <Play/Followers.h>
#include <Play/Inputs.h>
#include <Play/Physics.h>
#include <Play/Quests.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <PluginOwner.h>
#include <SaveLoad.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Tools/Developer.h>
#include <adapters/Animation/ActorAnimation.h>
#include <adapters/Animation/GraphInternalState.h>
#include <adapters/Combat/Fighting.h>
#include <adapters/Crime/Justice.h>
#include <adapters/Death/PlayerDeath.h>
#include <adapters/Dialogue/Conversations.h>
#if COOP_TEST_HARNESS
#include <adapters/Diagnostics/Outcomes.h>
#endif
#include <adapters/Followers/Companions.h>
#include <adapters/HeadTracking/Heads.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Magic/ScriptCast.h>
#include <adapters/Magic/Spells.h>
#include <adapters/Mounts/Riding.h>
#include <adapters/Pairs/Pairs.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Saves/SaveList.h>
#include <adapters/Scenes/PlayerScreen.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Stealth/Senses.h>
#include <adapters/Travel/PlayerTravel.h>
#include <adapters/World/GlobalForms.h>
#include <adapters/World/Loaded.h>
#include <atomic>
#include <chrono>
#include <copy/rules/Population.h>
#include <copy/rules/Attributes.h>
#include <copy/rules/Noise.h>
#include <core/Profile.h>
#include <dialogue/rules/Intercept.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <join/Installation.h>
#include <join/rules/PortableForm.h>
#include <memory>
#include <movement/rules/Overlap.h>
#include <optional>
#include <party/rules/Rewards.h>
#include <scripts/rules/Body.h>
#include <spdlog/spdlog.h>

namespace Coop::Runtime
{
namespace
{
using Native::Riding;

struct Adapters;
// ConnectHooks constructs this group before publishing any callbacks. It outlives every installed hook.
PluginOwner<Adapters> s_live;

std::shared_ptr<GameInput> Input();
bool Paired(const ActorKey& aKey);

bool CanAct()
{
    return ActionInput() != nullptr;
}

std::shared_ptr<ScriptGate> ScriptInput()
{
    return Input();
}

std::optional<CharacterSheet> PlayerSheet()
{
    if (Native::Creation::RaceMenu() || Native::ReadingItems())
        return {};
    return ReadCharacter(Saves().Player()).sheet;
}

uint32_t WithoutDeath(uint32_t aEnabled)
{
    const auto input = Input();
    const auto controls = input ? input->death.load() : nullptr;
    return controls ? controls->WithoutDeath(aEnabled) : aEnabled;
}

// Dependencies precede their users. Constructors store callbacks without invoking them.
struct Adapters
{
    std::atomic<std::shared_ptr<GameInput>> input;
    Native::ActorCopies actors{&DecideActorMode, {&DecideOverlaps, &PassesThrough, &LandingChanged}};
    Native::Developer developer{actors};
    Native::ActorAnimation animation{
        actors, {&Hooks::UpdateGraph, &Hooks::SendGraphEvent, &Hooks::GeneratePose, &Riding::Driving, &Paired}};
    Riding riding{actors, animation};
    Native::Pairs pairs{actors, animation, &CanAct};
    Native::PlayerDeath death{
        actors, &Hooks::ToggleDeathControls,
        [](const ActorKey& aVictim) { return CanAct() && s_live->pairs.Die(aVictim, std::nullopt); },
        [](uint32_t aHorse) { s_live->riding.DismountSummon(aHorse); }};
    Native::PlayerTravel travel{actors};
    Native::Companions followers{actors};
    Native::Containers holders{actors};
    Native::Dispatch scripts{actors, &ScriptInput, &PlayerSheet, &RelationshipLevel};
    Native::PlayerScreen screen{actors, &ScriptInput, &WithoutDeath};
    Native::Conversations dialogue{
        actors, [] -> std::shared_ptr<DialogueCallbacks> { return Input(); },
        {&DecideTalk, &TurnForSpeaker, &CloseForDialogue, &FreeLookForWitness, &DecideBuild}};
    Native::Simulation physics{actors, &CanAct};
    Native::Fighting combat{
        actors, &CanAct,
        [](const ActorKey& aVictim, std::optional<ActorLife> aKiller) {
            return s_live->pairs.Die(aVictim, aKiller);
        },
        [](TESObjectREFR* apActor) { return s_live->pairs.Protected(apActor); }};
    Native::Spells magic{combat, actors, &CanAct};
    Native::Justice crime{combat, &CanAct, &Hooks::ServeTime};
    Native::Senses senses{combat, &CanAct};
    Native::Heads heads{combat, &CanAct};
};

std::shared_ptr<GameInput> Input()
{
    return s_live->input.load();
}

bool Paired(const ActorKey& aKey)
{
    return s_live->pairs.OwnsGraph(aKey);
}

void WorldChanged()
{
    PreparingLoad();
    ObservedWorld();
}

void Appeared(uint32_t aForm)
{
    if (const auto input = Input())
        input->appeared.Post(SubjectId{aForm});
}

void ConnectPairs()
{
    Hooks::SetPairCallbacks({
        .action = [](auto... args) { return s_live->pairs.Action(args...); },
        .start = [](auto... args) { return s_live->pairs.Start(args...); },
        .hit = [](auto... args) { s_live->pairs.Hit(args...); },
        .participant = [](auto... args) { s_live->pairs.Participant(args...); },
        .member = [](auto... args) { return s_live->pairs.Member(args...); },
        .layout = [](auto... args) { return s_live->pairs.Layout(args...); },
        .sweep = [](auto... args) { return s_live->pairs.SweepClear(args...); },
        .activate = [](auto... args) { s_live->pairs.Activate(args...); },
        .deactivate = [](auto... args) { s_live->pairs.Deactivate(args...); },
        .contact = [](auto... args) { return s_live->pairs.ContactRaised(args...); },
        .protect = [](auto... args) { return s_live->pairs.Protected(args...); },
        .queue = [](auto... args) { s_live->pairs.QueueKill(args...); },
        .push = [](auto... args) { s_live->pairs.Push(args...); },
        .link = [](auto... args) { s_live->pairs.Link(args...); },
        .unlink = [](auto... args) { s_live->pairs.Unlink(args...); },
        .dispatch = [](auto... args) { s_live->pairs.Dispatch(args...); },
        .kill =
            [](Actor* apVictim, auto... args) {
                s_live->pairs.Kill(apVictim, args...);
                if (CanAct())
                    s_live->actors.RecordDeath(apVictim);
            },
    });
}

void ConnectScripts()
{
    s_live->scripts.Initialize();
    DragonSouls::SetQuiet([] {
        const auto* cause = Native::ActiveScript();
        return cause && cause->quiet;
    });
    static_assert(sizeof(Hooks::EventScope) >= Native::Dispatch::kEventBytes &&
                  alignof(Hooks::EventScope) >= alignof(void*));
    static_assert(sizeof(Hooks::ConditionWalk) >= Native::Dispatch::kWalkBytes &&
                  alignof(Hooks::ConditionWalk) >= alignof(void*));
    static constexpr Hooks::ScriptCalls callbacks{
        .beforeEvent =
            [](uint64_t aHandle, const BSFixedString& aName, const void* apSender, Hooks::EventScope& aScope) {
                switch (s_live->scripts.BeforeEvent(aHandle, aName, apSender, aScope.bytes))
                {
                case Native::Dispatch::EventAction::Skip:
                    return Hooks::EventStep::Skip;
                case Native::Dispatch::EventAction::Run:
                    return Hooks::EventStep::Run;
                case Native::Dispatch::EventAction::Scoped:
                    return Hooks::EventStep::Scoped;
                }
                return Hooks::EventStep::Run;
            },
        .afterEvent = [](Hooks::EventScope& aScope) { Native::Dispatch::AfterEvent(aScope.bytes); },
        .query = [](auto... args) { s_live->scripts.Query(args...); },
        .discard = [](const void* apQuery) { s_live->scripts.Discard(apQuery); },
        .start = [](auto... args) { s_live->scripts.Start(args...); },
        .end = [](auto* apStack) { s_live->scripts.End(apStack); },
        .native = [](auto... args) { return s_live->scripts.Call(args...); },
        .method = [](auto... args) { return s_live->scripts.Method(args...); },
        .equal = [](auto... args) { return s_live->scripts.Equal(args...); },
        .queue = [](auto... args) { return s_live->scripts.Queue(args...); },
        .move = [](auto... args) { return s_live->scripts.Move(args...); },
        .cast = [](auto* job, auto* result, auto* real) {
            const Native::ScriptCast scope(CanAct() ? job : nullptr);
            return s_live->scripts.CastSpell(job, result, real);
        },
        .add = [](auto... args) { return s_live->scripts.Add(args...); },
        .remove = [](auto... args) { return s_live->scripts.Remove(args...); },
        .condition =
            [](const TESConditionItem* apItem, ConditionCheckParams& aParams,
               Engine::SignatureOf<29924>* apReal) -> std::optional<bool> {
                switch (Native::Spells::CasterCondition(apItem, aParams, apReal))
                {
                case Native::Spells::ConditionResult::Delegate:
                    return s_live->scripts.Condition(apItem, aParams, apReal);
                case Native::Spells::ConditionResult::Native:
                    return {};
                case Native::Spells::ConditionResult::False:
                    return false;
                case Native::Spells::ConditionResult::True:
                    return true;
                }
                return {};
            },
    };
    static constexpr Hooks::ScreenCalls screen{.box = &Native::Dispatch::Box, .hud = &Native::Dispatch::Notice};
    Hooks::SetScreenCalls(&screen);
    Hooks::SetScriptCalls(&callbacks);
    static constexpr Hooks::SpatialCalls spatial{
        .phase = [](auto... args) { return s_live->scripts.Phase(args...); },
        .beginList = [](const TESCondition* list, const ConditionCheckParams& params, Hooks::ConditionWalk& walk) {
            return s_live->scripts.BeginList(list, params, walk.bytes);
        },
        .endList = [](const TESCondition* list, bool passed, Hooks::ConditionWalk& walk) {
            return Native::Dispatch::EndList(list, passed, walk.bytes);
        },
        .command = [](auto... args) { return s_live->scripts.Command(args...); },
        .location = [](auto... args) { return s_live->scripts.Location(args...); },
        .poll = [](auto... args) { return s_live->scripts.Poll(args...); },
        .check = [](Actor* viewer, TESObjectREFR* target, bool& used, Engine::SignatureOf<53829>* real) {
            return s_live->scripts.Check(viewer, target, used, real);
        },
        .registration = [](auto... args) { return s_live->scripts.Registration(args...); },
    };
    Hooks::SetSpatialCalls(&spatial);
}

void ConnectDialogue()
{
    static constexpr Hooks::DialogueCallbacks callbacks{
        .activate =
            [](TESObjectREFR* apTarget, TESObjectREFR* apUser) {
                return CanAct() && (PressPlayer(apTarget, apUser) || s_live->dialogue.Activate(apTarget, apUser));
            },
        .otherPlayer = [](Actor* apActor) { return s_live->dialogue.OtherPlayer(apActor); },
        .start = [](Actor* apActor, bool aForced, TESTopicInfo* apInfo,
                    bool& aQueued) { return s_live->dialogue.Asked(apActor, aForced, apInfo, aQueued); },
        .starting = [] { return s_live->dialogue.Starting(); },
        .lookAngle = [](auto... args) { return s_live->dialogue.LookAngle(args...); },
        .begin = [](auto... args) { return s_live->dialogue.Begin(args...); },
        .build = [](auto... args) { return s_live->dialogue.Build(args...); },
        .topic = [](TESTopic* apTopic) { s_live->dialogue.Topic(apTopic); },
        .list = [] { return s_live->dialogue.HoldList(); },
        .ready = [] { return s_live->dialogue.HoldReady(); },
        .close =
            [](MenuTopicManager* apManager, const MenuOpenCloseEvent* apEvent) {
                Native::GiftWindowChanged(apEvent);
                return s_live->dialogue.Closed(apManager, apEvent);
            },
        .pick = [](const FxDelegateArgs* apArgs) { return s_live->dialogue.Pick(apArgs); },
        .skip = [] { return s_live->dialogue.SkipPressed(); },
        .voice = [](auto... args) { return s_live->dialogue.Voice(args...); },
        .subtitle = [](TESObjectREFR* apActor, const char* apText,
                       bool& aForce) { return s_live->dialogue.Subtitle(apActor, apText, aForce); },
        .update = [](Actor* apActor) { return s_live->dialogue.SuppressUpdate(apActor); },
        .look = [](auto... args) { s_live->dialogue.Look(args...); },
        .rotate = [](auto... args) { return s_live->dialogue.Rotate(args...); },
    };
    Hooks::SetDialogueCallbacks(&callbacks);
}

void ConnectTracking()
{
    Hooks::SetTrackingCallbacks({
        .process = [](auto... args) { s_live->heads.Process(args...); },
        .ambient = [](Actor* apActor, TESObjectREFR*& apTarget, Engine::SignatureOf<38012>* apReal) {
            s_live->heads.Ambient(apActor, apTarget, apReal);
        },
        .selected = [](uint32_t aHandle) { s_live->heads.Selected(aHandle); },
        .detection = [](auto... args) { return s_live->heads.Detection(args...); },
        .path = [](Actor* apActor, NiPoint3* apPoint) { return s_live->heads.Path(apActor, apPoint); },
        .controller = [](AIProcess* apProcess) { return s_live->heads.Controller(apProcess); },
    });
}

void ConnectStealth()
{
    Hooks::SetStealthCallbacks({
        .pass = [](auto... args) { s_live->senses.Pass(args...); },
        .noise = [](TESObjectREFR* apActor) { return s_live->senses.Noise(apActor); },
        .highest = [](Actor* apActor, int32_t& aLevel, uint32_t& aSeeing) {
            return s_live->senses.Highest(apActor, aLevel, aSeeing);
        },
        .lowest = [](Actor* apActor, float& aPoints) { return s_live->senses.Lowest(apActor, aPoints); },
        .player = [](TESObjectREFR* apActor) { return s_live->senses.Player(apActor); },
        .light = [](void* apProcess, float& aLight) { return s_live->senses.Light(apProcess, aLight); },
        .skill = [](ActorValueOwner* apOwner, float& aSkill) { return s_live->senses.Skill(apOwner, aSkill); },
        .combat = [](Actor* apVictim, Actor* apStriker, bool& aResult) {
            return s_live->senses.Combat(apVictim, apStriker, aResult);
        },
        .detection = [](Actor* apVictim, Actor* apStriker, int32_t& aLevel) {
            return s_live->senses.DetectionLevel(apVictim, apStriker, aLevel);
        },
    });
}

void ConnectMagic()
{
    Hooks::SetMagicCallbacks(
        {.freeCast = [](ActorMagicCaster* apCaster) { s_live->magic.Free(apCaster); },
         .start = [](auto... args) { return s_live->magic.Start(args...); },
         .interrupt = [](ActorMagicCaster* apCaster) { s_live->magic.Interrupt(apCaster); },
         .guest = [] { return s_live->magic.Guest(); },
         .add = [](MagicTarget* apTarget, MagicTarget::AddTargetData& aData,
                   Engine::SignatureOf<34526>* apReal) { return s_live->magic.Add(apTarget, aData, apReal); },
         .hitSpell = [](auto... args) { return s_live->magic.HitSpell(args...); },
         .copyPerks = [](const Actor* apActor) { return s_live->magic.CopyPerks(apActor); },
         .evaluate = [](auto... args) { s_live->magic.Evaluate(args...); },
         .visual = [](auto... args) { s_live->magic.Visual(args...); },
         .has = [](auto... args) { return s_live->magic.Has(args...); },
         .fire = [](BSPointerHandle<Projectile>* apResult, Projectile::LaunchData& aData, bool aGuard,
                    Engine::SignatureOf<44108>* apReal) { return s_live->magic.Fire(apResult, aData, aGuard, apReal); },
         .skill = [](auto... args) { s_live->magic.Skill(args...); },
         .value = [](auto... args) { s_live->combat.Value(args...); }});
}

void ConnectCombat()
{
    Hooks::SetCombatCallbacks({
        .process = [](auto... args) { return s_live->combat.Process(args...); },
        .eligibility = [](auto... args) { return s_live->combat.Eligibility(args...); },
        .damage = [](auto... args) { return s_live->combat.Damage(args...); },
        .deal = [](auto... args) { s_live->combat.Deal(args...); },
        .stagger = [](auto... args) { return s_live->combat.Stagger(args...); },
        .killed = [](auto... args) { return s_live->combat.Killed(args...); },
        .health = [](auto... args) { s_live->combat.Health(args...); },
        .ignoreAttack = [](auto... args) { return s_live->combat.IgnoreAttack(args...); },
        .ignoreSkill = [] { return s_live->combat.IgnoreSkill(); },
        .skillUsed = [](int32_t aSkill, float aExperience) {
            if (CanAct())
                Native::SkillUsed(aSkill, aExperience);
        },
        .swing = [](auto... args) { return s_live->combat.Swing(args...); },
        .together = [](auto... args) { return s_live->combat.Together(args...); },
        .sweep = [](auto... args) { return s_live->combat.Sweep(args...); },
        .impact = [](auto... args) { s_live->combat.Impact(args...); },
        .stop = [](auto... args) { s_live->combat.Stop(args...); },
        .copy = [](auto... args) { return s_live->combat.Copy(args...); },
        .held = [](auto... args) { return s_live->combat.Held(args...); },
        .update = [](auto... args) { return s_live->combat.Update(args...); },
        .select = [](auto... args) { s_live->combat.Select(args...); },
        .hostile = [](auto... args) { return s_live->combat.Hostile(args...); },
        .reaction = [](auto... args) { return s_live->crime.Reaction(args...); },
        .attack = [](auto... args) { return s_live->crime.Attack(args...); },
    });
    Hooks::SetCrimeCallbacks({
        .stealAlarm = [](auto... args) { return s_live->crime.StealAlarm(args...); },
        .caughtPicking = [](auto... args) { return s_live->crime.CaughtPicking(args...); },
        .assault = [](auto... args) { return s_live->crime.Assault(args...); },
        .murder = [](auto... args) { return s_live->crime.Murder(args...); },
        .trespass = [](auto... args) { return s_live->crime.Trespass(args...); },
        .werewolf = [](auto... args) { return s_live->crime.Werewolf(args...); },
        .crimeGold = [](auto... args) { return s_live->crime.CrimeGold(args...); },
        .known = [](auto... args) { return s_live->crime.Known(args...); },
        .report = [](auto... args) { return s_live->crime.Report(args...); },
        .knowledge = [](auto... args) { return s_live->crime.Knowledge(args...); },
        .detection = [](auto... args) { return s_live->crime.Detection(args...); },
        .assigned = [](auto... args) { return s_live->crime.Assigned(args...); },
        .judge = [](auto... args) { return s_live->crime.Judge(args...); },
        .warning = [](auto... args) { return s_live->crime.Warning(args...); },
        .fine = [](auto... args) { return s_live->crime.Fine(args...); },
        .prison = [](auto... args) { return s_live->crime.Prison(args...); },
        .seize = [](auto... args) { return s_live->crime.Seize(args...); },
        .openLock = [](auto... args) { return s_live->crime.OpenLock(args...); },
        .lockCrime = [](auto... args) { return s_live->crime.LockCrime(args...); },
        .warned = &Native::Justice::Warned,
        .turn = &Native::Justice::Turn,
        .sentence = [](int32_t aBounty) { return s_live->crime.Sentence(aBounty); },
        .enemy = [](auto... args) { return s_live->crime.Enemy(args...); },
        .changed = [] { s_live->crime.Changed(); },
    });
}

bool SuppressCombat(const Actor* apActor)
{
    const auto mode = s_live->actors.Mode(apActor);
#if COOP_TEST_HARNESS
    if (const auto* observe = Native::g_outcomeObserver.load())
        observe->combat(mode);
#endif
    return mode != ActorMode::Local;
}

bool SuppressLocalAction(const Actor* apActor)
{
    return s_live->actors.Mode(apActor) != ActorMode::Local;
}

uint16_t ReadLevel(const Actor* apActor)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::level);
    return s_live->actors.Level(apActor);
}

bool SuppressRegeneration(const Actor* apActor)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::regenerate);
    return SuppressLocalAction(apActor);
}

void ValueChanged(const Actor* apActor, uint32_t aValue)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::value);
    if (CanAct())
        s_live->actors.ValueChanged(apActor, aValue, &SharedValues);
}

// A copy's running slot keeps its idle package (38959), whatever its own game puts there.
bool RefusePackage(const Actor* apActor, const ActorPackage* apSlot, const TESPackage* apPackage)
{
    if (!apActor || !apActor->currentProcess || apSlot != &apActor->currentProcess->currentPackage)
        return false;
    const auto seen = s_live->actors.ReadSimulation(apActor);
    const auto step = DecideActorStep(ActorJob::ChoosePackage, seen.mode, Riding::Driving(apActor), seen.following);
    if (TakesPackage(step, apPackage->packType == TESPackage::kDoNothing))
        return false;
    spdlog::info("Copy {:X} keeps its idle package, not {:X}", apActor->formID, apPackage->formID);
    return true;
}

bool InterceptActorJob(Actor* apActor, ActorJob aJob)
{
    const auto& live = *s_live;
    const bool driving = Riding::Driving(apActor);
    const auto seen = live.actors.ReadSimulation(apActor);
    switch (DecideActorStep(aJob, seen.mode, driving, seen.following))
    {
    case ActorStep::Native:
        return false;
    case ActorStep::Suppress:
        return true;
    case ActorStep::MaintainCopy:
        if (seen.copy)
            Native::Upkeep(*apActor, live.pairs.ClipDeathAllowed(*seen.copy), &KeepCopy);
        break;
    case ActorStep::KeepIdle:
        if (seen.copy)
            live.actors.KeepIdlePackage(*apActor, *seen.copy);
        break;
    }
    return true;
}

} // namespace

std::shared_ptr<std::atomic<bool>> CopySignal(const Actor* apActor)
{
    return s_live->actors.ChangeSignal(apActor);
}

std::shared_ptr<GameInput> ActionInput()
{
    const auto input = Input();
    return input && input->CanAct() ? input : nullptr;
}

ScriptStatus PersonalScriptStatus()
{
    return s_live->scripts.PersonalStatus();
}

std::vector<uint32_t> PersonalQuestIds()
{
    // Character installation also needs read-only ownership while live input is closed.
    if (const auto input = Input())
        if (const auto calls = input->scripts.load())
            return calls->BodyQuests();
    auto ids = s_live->scripts.PersonalQuests(BodyRecord);
    ids.insert(ids.begin(), {kVampireQuest, kWerewolfQuest});
    return ids;
}

void PreparingLoad(bool aBeforeRevert)
{
    auto& live = *s_live;
    if (aBeforeRevert)
        Native::ForgetCounters();
    // PrepareForLoad can reuse placed actors before the next main loop. Withdraw the
    // immutable views immediately. Their readers can finish without resolving a handle.
    AttachMap(false);
    live.heads.DetachJobs();
    live.senses.DetachJobs();
    live.magic.DetachJobs();
    live.crime.Detach();
    live.combat.DetachJobs();
    live.pairs.DetachJobs();
    live.dialogue.Detach();
    live.followers.Detach();
    live.physics.Detach();
    const auto input = live.input.load();
    if (!input)
        return;
    if (aBeforeRevert)
        input->PrepareLoad();
    else
        input->replaced = true;
    // 35779 still owns the old player's slot. A later world-change event must not touch the new one.
    if (const auto screen = input->screen.exchange(nullptr))
        screen->Detach(aBeforeRevert ? &live.screen : nullptr);
    if (const auto gate = input->travel.exchange(nullptr))
        gate->Close(aBeforeRevert ? &live.travel : nullptr);
    Riding::DetachJobs();
    Native::ForgetHolderMenu();
    DetachTime();
    DetachObjects();
    live.actors.DetachJobs();    // includes movement targets and collision exceptions
    live.animation.DetachJobs(); // file readers drain separately on the frame thread
}

void ConnectHooks()
{
    if (!s_live)
        s_live = MakePluginOwner<Adapters>();
    auto& live = *s_live;
    WatchStorage();
    ConnectDeveloper();
    ConnectMounts(live.riding, &Input);
    ConnectTime();
    ConnectTravel();
    ConnectMaps(&Input);
    ConnectItems(live.actors, &Input);
    ConnectObjects(live.actors, live.physics);
    ConnectQuests(live.actors);
    ConnectPairs();
    ConnectCombat();
    ConnectDialogue();
    ConnectScripts();
    ConnectFollowers(live.followers, live.dialogue, &Input);
    ConnectDeath(live.death, &Input);
    ConnectPhysics(live.physics);
    ConnectMagic();
    ConnectStealth();
    ConnectTracking();
    Hooks::SetActorBaseChangeCallback(&Native::ActorBaseChanged);
    Hooks::SetSaveListCallbacks({&Native::ShowEmptySaveList, &Native::CharacterRowsBuilt});
    Native::FormState::SetChecks({&PortableForm::InspectBase, &PortableForm::InspectGlobal});
    Hooks::SetFormIdCallbacks({&Native::FormState::WriteId, &Native::FormState::ReadId});
    Hooks::SetActorCallbacks(
        {.level = &ReadLevel,
         .scene = [](const Actor* actor, BGSScene*& scene) { return s_live->actors.CurrentScene(actor, scene); },
         .currentPackage = [](const Actor* actor,
                              TESPackage*& pkg) { return s_live->actors.CurrentPackage(actor, pkg); },
         .keepName = [](const ExtraTextDisplayData* text) { return s_live->actors.KeepName(text); },
         .combat = &SuppressCombat,
         .regenerate = &SuppressRegeneration,
         .value = &ValueChanged,
         .resurrect =
             [](Actor* apActor, bool aReset, void (*apReal)(Actor*, bool)) {
                 if (CanAct())
                     s_live->actors.Resurrect(apActor, aReset, apReal);
                 else
                     apReal(apActor, aReset);
             },
         .reanimate =
             [](Actor* apActor, void (*apReal)(Actor*)) {
                 if (CanAct())
                     s_live->actors.FinishReanimate(apActor, apReal);
                 else
                     apReal(apActor);
             },
         .update = [](Actor* apActor) { return InterceptActorJob(apActor, ActorJob::Update); },
         .package = [](Actor* apActor) { return InterceptActorJob(apActor, ActorJob::ChoosePackage); },
         .refusePackage = &RefusePackage,
         .move =
             [](Actor* apActor, float aDelta) {
                 return CanAct() && !Riding::Driving(apActor) && s_live->actors.Step(apActor, aDelta, &Paired);
             },
         .height = [](Actor* actor, const NiPoint3& at) { return CanAct() && s_live->actors.FootHeight(actor, at); },
         .refuseModel = [](TESObjectREFR* apReference) { return s_live->actors.RefuseModel(apReference); },
         .loaded = [](uint32_t aHandle) { s_live->actors.FinishedLoading(aHandle); },
         .queueDelete = [](const void* apJob, uint32_t aHandle) { s_live->actors.QueueDelete(apJob, aHandle); },
         .finishDelete = [](const void* apJob, uint32_t aHandle) { s_live->actors.FinishDelete(apJob, aHandle); },
         .passThrough = [](uint32_t aFirst, uint32_t aSecond) { return s_live->actors.PassThrough(aFirst, aSecond); },
         .factions =
             [](const Actor* apActor) {
                 if (CanAct())
                     s_live->actors.FactionChanged(apActor);
             }});
    Hooks::SetGraphCallbacks(
        {.update = [](BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData,
                      void* apScratch) { return s_live->animation.Update(apGraph, apData, apScratch); },
         .step = &Native::ActorAnimation::Step,
         .match = &Native::ActorAnimation::Match,
         .scene = [](BSSynchronizedClipGenerator* apClip, const hkbContext& aContext, float aStep,
                     Engine::SignatureOf<63050>* apReal) { s_live->animation.Scene(apClip, aContext, aStep, apReal); },
         .event = [](BShkbAnimationGraph* apGraph,
                     const BSFixedString* apEvent) { return s_live->animation.Event(apGraph, apEvent); },
         .generate = [](BShkbAnimationGraph* apGraph) { s_live->animation.Generate(apGraph); },
         .load = [](Actor* apActor, const void* apManager, uint32_t aSlot,
                    const BSFixedString* apEvent) { s_live->animation.Load(apActor, apManager, aSlot, apEvent); },
         .forget =
             [](const void* apManager) {
                 s_live->pairs.Forget(apManager);
                 s_live->animation.Forget(apManager);
             },
         .restoreWalk = &GraphInternalState::RestoreWalk,
         .clone = &Native::ActorAnimation::Clone});
    LoadGameEvents::Configure(&WorldChanged, &Appeared);
}

bool Ready()
{
    return Native::InWorld();
}

GamePorts Ports()
{
    auto& live = *s_live;
    // A new visit constructs a new NetworkGame. Keep verified, party-free worlds across visits.
    static const auto library = std::make_shared<SaveLibrary>();
    return {.inventory = ItemPort(),
            .copies = &live.actors,
            .movement = &live.actors,
            .animation = &live.animation,
            .saves = &Saves(),
            .mounts = &live.riding,
            .kills = &live.pairs,
            .holders = &live.holders,
            .time = &Calendar(),
            .combat = &live.combat,
            .travel = &live.travel,
            .companions = &live.travel,
            .dialogue = &live.dialogue,
            .death = &live.death,
            .physics = &live.physics,
            .objects = &ObjectPort(live.actors),
            .magic = &live.magic,
            .scripts = &live.scripts,
            .crime = &live.crime,
            .followers = &live.followers,
            .stealth = &live.senses,
            .tracking = &live.heads,
            .rewards = &live.scripts,
            .quests = &QuestJournal(live.actors),
            .maps = &Maps(),
            .scenes = &live.screen,
            .developer = &live.developer,
            .library = library};
}

void Attach(std::shared_ptr<GameInput> aInput)
{
    auto& live = *s_live;
    if (live.input.load() == aInput)
        return;
    if (aInput)
    {
        LoadGameEvents::Start();
        ContainerEvents::Start();
    }
    Native::ForgetHolderMenu();
    live.physics.Detach();
    DetachObjects();
    live.followers.Detach();
    live.developer.KillMoveChance({});
    AttachMap(aInput != nullptr);
    if (aInput)
        live.followers.Attach();
    const auto journal = aInput ? aInput->quests.load() : nullptr;
    Hooks::WatchQuests(journal && journal->host);
    // The world inbox can be published later by GameInput::Deliver. Only guest inboxes request access.
    Hooks::WatchCells(aInput != nullptr);
    live.input.store(std::move(aInput));
}

Native::ClipStatus PendingClips()
{
    return s_live->animation.Clips();
}

uint64_t FollowRestarts()
{
    return s_live->followers.Restarts();
}

std::size_t PendingDeletions()
{
    return s_live->actors.PendingDeletions();
}

bool NativeDeletionPending()
{
    return PendingDeletions() != 0;
}

namespace
{
bool FinishCopyJobs()
{
    auto& actors = s_live->actors;
    if (!actors.Deleting() && !actors.PendingRetirements())
        return true;
    const auto* game = BGSSaveLoadGame::Get();
    if (!game || game->IsSavingOrLoading() || Native::Creation::Loading())
        return false;
    actors.CheckDeletions();
    if (!actors.PendingRetirements())
        return !actors.Deleting();
    if (!Ready() && !Native::Creation::MainMenu())
        return false;
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    return actors.FinishRetirements(static_cast<uint64_t>(now)) && !actors.Deleting();
}
} // namespace

bool FinishNativeJobs()
{
    auto& live = *s_live;
    FinishMenus();
    const bool seatsReleased = live.riding.FinishRetirements();
    const bool retired = FinishCopyJobs();
    const bool idle = live.animation.ReapAndCheckIdle();
    static bool delayed{};
    const auto status = PendingClips();
    const bool overdue = status.oldestMs >= 5000;
    if (overdue && !delayed)
        spdlog::warn("Animation file read waiting {} ms ({} pending, {} detached)", status.oldestMs, status.pending,
                     status.detached);
    delayed = overdue;
    return idle && retired && seatsReleased && !live.pairs.HasPending();
}

void Stop()
{
    Attach(nullptr);
    s_live->riding.Shutdown();
    Hooks::SetMountCallbacks(nullptr);
    Hooks::SetDialogueCallbacks(nullptr);
    Hooks::SetSpatialCalls(nullptr);
    Hooks::SetScriptCalls(nullptr);
    DragonSouls::SetQuiet(nullptr);
    Hooks::SetScreenCalls(nullptr);
    Native::StopWatchingProgress();
    ContainerEvents::Stop();
    LoadGameEvents::Stop();
}
} // namespace Coop::Runtime
