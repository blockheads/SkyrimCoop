#include <Actor.h>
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
#include <copy/rules/Representation.h>
#include <core/Profile.h>
#include <dialogue/rules/Intercept.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <join/Installation.h>
#include <join/rules/PortableForm.h>
#include <movement/rules/Overlap.h>
#include <scripts/rules/Body.h>
#include <spdlog/spdlog.h>

namespace Coop::Runtime
{
namespace
{
using Native::Riding;
bool CanAct();

bool Paired(const ActorKey& aKey);

const auto s_actorOwner = MakePluginOwner<Native::ActorCopies>(&DecideActorMode, &DecideOverlaps);
auto& s_actors = *s_actorOwner;
Native::Developer s_developer(s_actors);
Native::ActorAnimation s_animation(s_actors, {&Hooks::UpdateGraph, &Hooks::SendGraphEvent, &Hooks::GeneratePose,
                                              &Riding::Driving, &Paired});
const auto s_rideOwner = MakePluginOwner<Riding>(s_actors, s_animation);
auto& s_riding = *s_rideOwner;
Native::Pairs s_pairs{s_actors, s_animation, &CanAct};
Native::PlayerDeath s_death{s_actors, &Hooks::ToggleDeathControls,
                            [](const ActorKey& aVictim) { return CanAct() && s_pairs.Die(aVictim, std::nullopt); },
                            [](uint32_t aHorse) { s_riding.DismountSummon(aHorse); }};
Native::PlayerTravel s_travel(s_actors);
Native::Companions s_followers(s_actors);
Native::Containers s_holders(s_actors);
std::atomic<std::shared_ptr<GameInput>> s_input;
std::shared_ptr<ScriptGate> ScriptInput()
{
    return s_input.load();
}
Native::Dispatch s_scripts(
    s_actors, &ScriptInput,
    [] -> std::optional<CharacterSheet> {
        if (Native::Creation::RaceMenu() || Native::ReadingItems())
            return {};
        return ReadCharacter(Saves().Player()).sheet;
    });
Native::PlayerScreen s_screen(s_actors, &ScriptInput, [](uint32_t aEnabled) {
    const auto input = s_input.load();
    const auto controls = input ? input->death.load() : nullptr;
    return controls ? controls->WithoutDeath(aEnabled) : aEnabled;
});
Native::Conversations s_dialogue(s_actors, [] -> std::shared_ptr<DialogueCallbacks> { return s_input.load(); },
                                 {&DecideTalk, &TurnForSpeaker, &CloseForDialogue, &FreeLookForWitness});
bool CanAct()
{
    return ActionInput() != nullptr;
}
Native::Simulation s_physics{s_actors, &CanAct};
Native::Fighting s_combat{
    s_actors, &CanAct,
    [](const ActorKey& aVictim, std::optional<ActorLife> aKiller) { return s_pairs.Die(aVictim, aKiller); },
    [](TESObjectREFR* apActor) { return s_pairs.Protected(apActor); }};

Native::Spells s_magic{s_combat, s_actors, &CanAct};
Native::Justice s_crime{s_combat, &CanAct, &Hooks::ServeTime};
Native::Senses s_senses{s_combat, &CanAct};
Native::Heads s_heads{s_combat, &CanAct};

bool Paired(const ActorKey& aKey)
{
    return s_pairs.OwnsGraph(aKey);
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

void ConnectPairs()
{
    Hooks::SetPairCallbacks({
        .action = [](auto... args) { return s_pairs.Action(args...); },
        .start = [](auto... args) { return s_pairs.Start(args...); },
        .hit = [](auto... args) { s_pairs.Hit(args...); },
        .participant = [](auto... args) { s_pairs.Participant(args...); },
        .member = [](auto... args) { return s_pairs.Member(args...); },
        .layout = [](auto... args) { return s_pairs.Layout(args...); },
        .sweep = [](auto... args) { return s_pairs.SweepClear(args...); },
        .activate = [](auto... args) { s_pairs.Activate(args...); },
        .deactivate = [](auto... args) { s_pairs.Deactivate(args...); },
        .contact = [](auto... args) { return s_pairs.ContactRaised(args...); },
        .protect = [](auto... args) { return s_pairs.Protected(args...); },
        .queue = [](auto... args) { s_pairs.QueueKill(args...); },
        .push = [](auto... args) { s_pairs.Push(args...); },
        .link = [](auto... args) { s_pairs.Link(args...); },
        .unlink = [](auto... args) { s_pairs.Unlink(args...); },
        .dispatch = [](auto... args) { s_pairs.Dispatch(args...); },
        .kill = [](auto... args) { s_pairs.Kill(args...); },
    });
}

void ConnectScripts()
{
    s_scripts.Initialize();
    DragonSouls::SetQuiet([] {
        const auto* cause = Native::ActiveScript();
        return cause && cause->quiet;
    });
    static constexpr Hooks::ScriptCalls callbacks{
        .event =
            [](void* apVm, uint64_t aHandle, const BSFixedString& aName, void* apArgs, const void* apSender,
               Engine::SignatureOf<104800>* apReal) {
                s_scripts.Event(apVm, aHandle, aName, apArgs, apSender, apReal);
            },
        .query = [](auto... args) { s_scripts.Query(args...); },
        .discard = [](const void* apQuery) { s_scripts.Discard(apQuery); },
        .start = [](auto... args) { s_scripts.Start(args...); },
        .end = [](auto* apStack) { s_scripts.End(apStack); },
        .native = [](auto... args) { return s_scripts.Call(args...); },
        .method = [](auto... args) { return s_scripts.Method(args...); },
        .equal = [](auto... args) { return s_scripts.Equal(args...); },
        .queue = [](auto... args) { return s_scripts.Queue(args...); },
        .move = [](auto... args) { return s_scripts.Move(args...); },
        .cast = [](auto* job, auto* result, auto* real) {
            const Native::ScriptCast scope(CanAct() ? job : nullptr);
            return s_scripts.CastSpell(job, result, real);
        },
        .add = [](auto... args) { return s_scripts.Add(args...); },
        .remove = [](auto... args) { return s_scripts.Remove(args...); },
        .condition =
            [](const TESConditionItem* apItem, ConditionCheckParams& aParams, Engine::SignatureOf<29924>* apReal) {
                if (const auto cast = Native::Spells::CasterCondition(apItem, aParams, apReal))
                    return *cast;
                return s_scripts.Condition(apItem, aParams, apReal);
            },
    };
    static constexpr Hooks::ScreenCalls screen{.box = &Native::Dispatch::Box, .hud = &Native::Dispatch::Notice};
    Hooks::SetScreenCalls(&screen);
    Hooks::SetScriptCalls(&callbacks);
    static constexpr Hooks::SpatialCalls spatial{
        .phase = [](auto... args) { return s_scripts.Phase(args...); },
        .list = [](const TESCondition* list, ConditionCheckParams& params, Engine::SignatureOf<29889>* real) {
            return s_scripts.List(list, params, real);
        },
        .command = [](auto... args) { return s_scripts.Command(args...); },
        .location = [](auto... args) { return s_scripts.Location(args...); },
        .poll = [](auto... args) { return s_scripts.Poll(args...); },
        .check = [](Actor* viewer, TESObjectREFR* target, bool& used, Engine::SignatureOf<53829>* real) {
            return s_scripts.Check(viewer, target, used, real);
        },
        .registration = [](auto... args) { return s_scripts.Registration(args...); },
    };
    Hooks::SetSpatialCalls(&spatial);
}

void ConnectDialogue()
{
    static constexpr Hooks::DialogueCallbacks callbacks{
        .activate =
            [](TESObjectREFR* apTarget, TESObjectREFR* apUser) {
                return CanAct() && (PressPlayer(apTarget, apUser) || s_dialogue.Activate(apTarget, apUser));
            },
        .otherPlayer = [](Actor* apActor) { return s_dialogue.OtherPlayer(apActor); },
        .start = [](Actor* apActor, bool aForced, TESTopicInfo* apInfo,
                    bool& aQueued) { return s_dialogue.Asked(apActor, aForced, apInfo, aQueued); },
        .starting = [] { return s_dialogue.Starting(); },
        .lookAngle = [](auto... args) { return s_dialogue.LookAngle(args...); },
        .begin = [](auto... args) { return s_dialogue.Begin(args...); },
        .build = [](auto... args) { return s_dialogue.Build(args...); },
        .topic = [](TESTopic* apTopic) { s_dialogue.Topic(apTopic); },
        .list = [] { return s_dialogue.HoldList(); },
        .ready = [] { return s_dialogue.HoldReady(); },
        .close = [](auto... args) { return s_dialogue.Closed(args...); },
        .pick = [](const FxDelegateArgs* apArgs) { return s_dialogue.Pick(apArgs); },
        .skip = [] { return s_dialogue.SkipPressed(); },
        .voice = [](auto... args) { return s_dialogue.Voice(args...); },
        .subtitle = [](TESObjectREFR* apActor, const char* apText,
                       bool& aForce) { return s_dialogue.Subtitle(apActor, apText, aForce); },
        .update = [](Actor* apActor) { return s_dialogue.SuppressUpdate(apActor); },
        .look = [](auto... args) { s_dialogue.Look(args...); },
        .rotate = [](auto... args) { return s_dialogue.Rotate(args...); },
    };
    Hooks::SetDialogueCallbacks(&callbacks);
}

void ConnectTracking()
{
    Hooks::SetTrackingCallbacks({
        .process = [](auto... args) { s_heads.Process(args...); },
        .ambient = [](Actor* apActor, TESObjectREFR*& apTarget, Engine::SignatureOf<38012>* apReal) {
            s_heads.Ambient(apActor, apTarget, apReal);
        },
        .selected = [](uint32_t aHandle) { s_heads.Selected(aHandle); },
        .detection = [](auto... args) { return s_heads.Detection(args...); },
        .path = [](Actor* apActor, NiPoint3* apPoint) { return s_heads.Path(apActor, apPoint); },
        .controller = [](AIProcess* apProcess) { return s_heads.Controller(apProcess); },
    });
}

void ConnectStealth()
{
    Hooks::SetStealthCallbacks({
        .pass = [](auto... args) { s_senses.Pass(args...); },
        .noise = [](TESObjectREFR* apActor) { return s_senses.Noise(apActor); },
        .highest = [](Actor* apActor, int32_t& aLevel, uint32_t& aSeeing) {
            return s_senses.Highest(apActor, aLevel, aSeeing);
        },
        .lowest = [](Actor* apActor, float& aPoints) { return s_senses.Lowest(apActor, aPoints); },
        .player = [](TESObjectREFR* apActor) { return s_senses.Player(apActor); },
        .light = [](void* apProcess, float& aLight) { return s_senses.Light(apProcess, aLight); },
        .skill = [](ActorValueOwner* apOwner, float& aSkill) { return s_senses.Skill(apOwner, aSkill); },
        .combat = [](Actor* apVictim, Actor* apStriker, bool& aResult) {
            return s_senses.Combat(apVictim, apStriker, aResult);
        },
        .detection = [](Actor* apVictim, Actor* apStriker, int32_t& aLevel) {
            return s_senses.DetectionLevel(apVictim, apStriker, aLevel);
        },
    });
}

void ConnectMagic()
{
    Hooks::SetMagicCallbacks(
        {.freeCast = [](ActorMagicCaster* apCaster) { s_magic.Free(apCaster); },
         .start = [](auto... args) { return s_magic.Start(args...); },
         .interrupt = [](ActorMagicCaster* apCaster) { s_magic.Interrupt(apCaster); },
         .guest = [] { return s_magic.Guest(); },
         .add = [](MagicTarget* apTarget, MagicTarget::AddTargetData& aData,
                   Engine::SignatureOf<34526>* apReal) { return s_magic.Add(apTarget, aData, apReal); },
         .hitSpell = [](auto... args) { return s_magic.HitSpell(args...); },
         .copyPerks = [](const Actor* apActor) { return s_magic.CopyPerks(apActor); },
         .evaluate = [](auto... args) { s_magic.Evaluate(args...); },
         .visual = [](auto... args) { s_magic.Visual(args...); },
         .has = [](auto... args) { return s_magic.Has(args...); },
         .fire = [](BSPointerHandle<Projectile>* apResult, Projectile::LaunchData& aData, bool aGuard,
                    Engine::SignatureOf<44108>* apReal) { return s_magic.Fire(apResult, aData, aGuard, apReal); },
         .skill = [](auto... args) { s_magic.Skill(args...); },
         .value = [](auto... args) { s_combat.Value(args...); }});
}

void ConnectCombat()
{
    Hooks::SetCombatCallbacks({
        .process = [](auto... args) { return s_combat.Process(args...); },
        .eligibility = [](auto... args) { return s_combat.Eligibility(args...); },
        .damage = [](auto... args) { return s_combat.Damage(args...); },
        .deal = [](auto... args) { s_combat.Deal(args...); },
        .stagger = [](auto... args) { return s_combat.Stagger(args...); },
        .killed = [](auto... args) { return s_combat.Killed(args...); },
        .health = [](auto... args) { s_combat.Health(args...); },
        .ignoreAttack = [](auto... args) { return s_combat.IgnoreAttack(args...); },
        .ignoreSkill = [] { return s_combat.IgnoreSkill(); },
        .skillUsed = [](int32_t aSkill, float aExperience) {
            if (CanAct())
                Native::SkillUsed(aSkill, aExperience);
        },
        .swing = [](auto... args) { return s_combat.Swing(args...); },
        .together = [](auto... args) { return s_combat.Together(args...); },
        .sweep = [](auto... args) { return s_combat.Sweep(args...); },
        .impact = [](auto... args) { s_combat.Impact(args...); },
        .stop = [](auto... args) { s_combat.Stop(args...); },
        .copy = [](auto... args) { return s_combat.Copy(args...); },
        .held = [](auto... args) { return s_combat.Held(args...); },
        .update = [](auto... args) { return s_combat.Update(args...); },
        .select = [](auto... args) { s_combat.Select(args...); },
        .hostile = [](auto... args) { return s_combat.Hostile(args...); },
        .reaction = [](auto... args) { return s_crime.Reaction(args...); },
        .attack = [](auto... args) { return s_crime.Attack(args...); },
    });
    Hooks::SetCrimeCallbacks({
        .stealAlarm = [](auto... args) { return s_crime.StealAlarm(args...); },
        .caughtPicking = [](auto... args) { return s_crime.CaughtPicking(args...); },
        .assault = [](auto... args) { return s_crime.Assault(args...); },
        .murder = [](auto... args) { return s_crime.Murder(args...); },
        .trespass = [](auto... args) { return s_crime.Trespass(args...); },
        .werewolf = [](auto... args) { return s_crime.Werewolf(args...); },
        .crimeGold = [](auto... args) { return s_crime.CrimeGold(args...); },
        .known = [](auto... args) { return s_crime.Known(args...); },
        .report = [](auto... args) { return s_crime.Report(args...); },
        .knowledge = [](auto... args) { return s_crime.Knowledge(args...); },
        .detection = [](auto... args) { return s_crime.Detection(args...); },
        .assigned = [](auto... args) { return s_crime.Assigned(args...); },
        .judge = [](auto... args) { return s_crime.Judge(args...); },
        .warning = [](auto... args) { return s_crime.Warning(args...); },
        .fine = [](auto... args) { return s_crime.Fine(args...); },
        .prison = [](auto... args) { return s_crime.Prison(args...); },
        .seize = [](auto... args) { return s_crime.Seize(args...); },
        .openLock = [](auto... args) { return s_crime.OpenLock(args...); },
        .lockCrime = [](auto... args) { return s_crime.LockCrime(args...); },
        .warned = &Native::Justice::Warned,
        .turn = &Native::Justice::Turn,
        .sentence = [](int32_t aBounty) { return s_crime.Sentence(aBounty); },
        .enemy = [](auto... args) { return s_crime.Enemy(args...); },
        .changed = [] { s_crime.Changed(); },
    });
}

bool SuppressCombat(const Actor* apActor)
{
    const auto mode = s_actors.Mode(apActor);
#if COOP_TEST_HARNESS
    if (const auto* observe = Native::g_outcomeObserver.load())
        observe->combat(mode);
#endif
    return mode != ActorMode::Local;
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
    if (CanAct())
        s_actors.ValueChanged(apActor, aValue, &SharedValues);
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
        s_actors.KeepIdlePackage(*apActor);
    return mode != ActorMode::Local;
}

} // namespace

std::shared_ptr<std::atomic<bool>> CopySignal(const Actor* apActor)
{
    return s_actors.ChangeSignal(apActor);
}

std::shared_ptr<GameInput> ActionInput()
{
    const auto input = s_input.load();
    return input && input->CanAct() ? input : nullptr;
}

ScriptStatus PersonalScriptStatus()
{
    return s_scripts.PersonalStatus();
}

std::vector<uint32_t> PersonalQuestIds()
{
    // Character installation also needs read-only ownership while live input is closed.
    if (const auto input = s_input.load())
        if (const auto calls = input->scripts.load())
            return calls->BodyQuests();
    auto ids = s_scripts.PersonalQuests(BodyRecord);
    ids.insert(ids.begin(), {kVampireQuest, kWerewolfQuest});
    return ids;
}

void PreparingLoad(bool aBeforeRevert)
{
    if (aBeforeRevert)
        Native::ForgetCounters();
    // PrepareForLoad can reuse placed actors before the next main loop. Withdraw the
    // immutable views immediately. Their readers can finish without resolving a handle.
    AttachMap(false);
    s_heads.DetachJobs();
    s_senses.DetachJobs();
    s_magic.DetachJobs();
    s_crime.Detach();
    s_combat.DetachJobs();
    s_pairs.DetachJobs();
    s_dialogue.Detach();
    s_followers.Detach();
    s_physics.Detach();
    const auto input = s_input.load();
    if (!input)
        return;
    if (aBeforeRevert)
        input->PrepareLoad();
    else
        input->replaced = true;
    // 35779 still owns the old player's slot. A later world-change event must not touch the new one.
    if (const auto screen = input->screen.exchange(nullptr))
        screen->Detach(aBeforeRevert ? &s_screen : nullptr);
    if (const auto gate = input->travel.exchange(nullptr))
        gate->Close(aBeforeRevert ? &s_travel : nullptr);
    Riding::DetachJobs();
    Native::ForgetHolderMenu();
    DetachTime();
    DetachObjects();
    s_actors.DetachJobs();    // includes movement targets and collision exceptions
    s_animation.DetachJobs(); // file readers drain separately on the frame thread
}

void ConnectHooks()
{
    WatchStorage();
    ConnectDeveloper();
    ConnectMounts(s_riding, [] { return s_input.load(); });
    ConnectTime();
    ConnectTravel();
    ConnectMaps([] { return s_input.load(); });
    ConnectItems(s_actors, [] { return s_input.load(); });
    ConnectObjects(s_actors, s_physics);
    ConnectQuests();
    ConnectPairs();
    ConnectCombat();
    ConnectDialogue();
    ConnectScripts();
    ConnectFollowers(s_followers, s_dialogue, [] { return s_input.load(); });
    ConnectDeath(s_death, [] { return s_input.load(); });
    ConnectPhysics(s_physics);
    ConnectMagic();
    ConnectStealth();
    ConnectTracking();
    Hooks::SetActorBaseChangeCallback(&Native::ActorBaseChanged);
    Hooks::SetSaveListCallbacks({&Native::ShowEmptySaveList, &Native::CharacterRowsBuilt});
    Native::FormState::SetChecks({&PortableForm::InspectBase, &PortableForm::InspectGlobal});
    Hooks::SetFormIdCallbacks({&Native::FormState::WriteId, &Native::FormState::ReadId});
    Hooks::SetActorCallbacks(
        {.level = &ReadLevel,
         .scene = [](const Actor* actor, BGSScene*& scene) { return s_actors.CurrentScene(actor, scene); },
         .currentPackage = [](const Actor* actor, TESPackage*& pkg) { return s_actors.CurrentPackage(actor, pkg); },
         .keepName = [](const ExtraTextDisplayData* text) { return s_actors.KeepName(text); },
         .combat = &SuppressCombat,
         .regenerate = &SuppressRegeneration,
         .value = &ValueChanged,
         .resurrect = [](Actor* apActor, bool aReset, void (*apReal)(Actor*, bool)) {
             if (CanAct())
                 s_actors.Resurrect(apActor, aReset, apReal);
             else
                 apReal(apActor, aReset);
         },
         .reanimate = [](Actor* apActor, void (*apReal)(Actor*)) {
             if (CanAct())
                 s_actors.FinishReanimate(apActor, apReal);
             else
                 apReal(apActor);
         },
         .update = &UpdateCopy,
         .package = &ChoosePackage,
         .move = [](Actor* apActor, float aDelta) {
             return CanAct() && !Riding::Driving(apActor) && s_actors.Step(apActor, aDelta, &Paired);
         },
         .height = [](Actor* actor, const NiPoint3& at) { return CanAct() && s_actors.FootHeight(actor, at); },
         .refuseModel = [](TESObjectREFR* apReference) { return s_actors.RefuseModel(apReference); },
         .loaded = [](uint32_t aHandle) { s_actors.FinishedLoading(aHandle); },
         .queueDelete = [](const void* apJob, uint32_t aHandle) { s_actors.QueueDelete(apJob, aHandle); },
         .finishDelete = [](const void* apJob, uint32_t aHandle) { s_actors.FinishDelete(apJob, aHandle); },
         .passThrough = [](uint32_t aFirst, uint32_t aSecond) { return s_actors.PassThrough(aFirst, aSecond); },
         .factions = [](const Actor* apActor) {
             if (CanAct())
                 s_actors.FactionChanged(apActor);
         }});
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
    LoadGameEvents::Configure(&WorldChanged, &Appeared);
}

bool Ready()
{
    return Native::InWorld();
}

GamePorts Ports()
{
    // A new visit constructs a new NetworkGame. Keep verified, party-free worlds across visits.
    static const auto library = std::make_shared<SaveLibrary>();
    return {.inventory = ItemPort(),
            .copies = &s_actors,
            .movement = &s_actors,
            .animation = &s_animation,
            .saves = &Saves(),
            .mounts = &s_riding,
            .kills = &s_pairs,
            .holders = &s_holders,
            .time = &Calendar(),
            .combat = &s_combat,
            .travel = &s_travel,
            .companions = &s_travel,
            .dialogue = &s_dialogue,
            .death = &s_death,
            .physics = &s_physics,
            .objects = &ObjectPort(s_actors),
            .magic = &s_magic,
            .scripts = &s_scripts,
            .crime = &s_crime,
            .followers = &s_followers,
            .stealth = &s_senses,
            .tracking = &s_heads,
            .rewards = &s_scripts,
            .quests = &QuestJournal(s_actors),
            .maps = &Maps(),
            .scenes = &s_screen,
            .developer = &s_developer,
            .library = library};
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
    s_physics.Detach();
    DetachObjects();
    s_followers.Detach();
    s_developer.KillMoveChance({});
    AttachMap(aInput != nullptr);
    if (aInput)
        s_followers.Attach();
    const auto journal = aInput ? aInput->quests.load() : nullptr;
    Hooks::WatchQuests(journal && journal->host);
    // The world inbox can be published later by GameInput::Deliver. Only guest inboxes request access.
    Hooks::WatchCells(aInput != nullptr);
    s_input.store(std::move(aInput));
}

Native::ClipStatus PendingClips()
{
    return s_animation.Clips();
}

uint64_t FollowRestarts()
{
    return s_followers.Restarts();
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
    FinishMenus();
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
