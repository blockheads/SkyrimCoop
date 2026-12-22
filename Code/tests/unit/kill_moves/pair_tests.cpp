#include <catch2/catch.hpp>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>
#include <string_view>

using namespace Coop;
namespace
{
constexpr WorldId world{8};
constexpr ActorLife lead{SubjectId{1}, LifeId{2}}, partner{SubjectId{3}, LifeId{4}};
constexpr PairActors actors{{world, lead, 12, 5, 2, 1}, {world, partner, 15, 1, 1, 3}};
constexpr NativeInstance started{InstanceId{9}, actors, 53, 42};
constexpr ActionId action{16};
constexpr SubjectId cell{87};
const Attack attack{lead, partner, 7, {6, 53, 42, 10, "pa_KillStart", "Victim"}};
const Pair pair{action, PlayerId{1}, attack, PairPhase::Playing, {{cell, 6}, {cell, 11}, 105}};

PairObservation ReadyPair()
{
    PairActor first{actors.attacker, {cell, 3}};
    PairActor second{actors.victim, {cell, 8}};
    first.hasClip = second.hasClip = true;
    first.swing = attack.swing;
    return {first, second, 101};
}
} // namespace

TEST_CASE("Only a copy's own sneak action is refused", "[copies][req:general/arriving-later:R6]")
{
    constexpr uint32_t kSneak = 0x13007, kDraw = 0x132af;
    CHECK(RefusesOwnAction(true, kSneak));
    CHECK_FALSE(RefusesOwnAction(false, kSneak));
    CHECK_FALSE(RefusesOwnAction(true, kDraw));
}

TEST_CASE("The starter needs its open swing, replay needs the approved time and both actors", "[kill-move]")
{
    auto seen = ReadyPair();
    SwingWindow window{attack};
    CHECK(DecideStart(world, pair, &window, false, PlaybackFrame{{0}}, seen) == StartStep::Perform);
    window.closed = true;
    CHECK(DecideStart(world, pair, &window, false, PlaybackFrame{{0}}, seen) == StartStep::Refuse);
    window.closed = false;
    ++window.attack.selection.idle;
    CHECK(DecideStart(world, pair, &window, false, PlaybackFrame{{0}}, seen) == StartStep::Refuse);
    CHECK(DecideStart(world, pair, nullptr, true, PlaybackFrame{{104}}, seen) == StartStep::Wait);
    CHECK(DecideStart(world, pair, nullptr, true, PlaybackFrame{{105}}, seen) == StartStep::Perform);
    seen.victim->ragdoll = true;
    CHECK(DecideStart(world, pair, nullptr, true, PlaybackFrame{{105}}, seen) == StartStep::Refuse);
    seen.victim.reset();
    CHECK(DecideStart(world, pair, nullptr, true, PlaybackFrame{{105}}, seen) == StartStep::Wait);
}

TEST_CASE("A successful call must have created the same selected instance on both original actors", "[kill-move]")
{
    auto before = ReadyPair();
    auto after = before;
    after.attacker->instance = after.victim->instance = started;
    after.attacker->killFlag = after.victim->killFlag = true;
    const auto request = PrepareAction(pair, actors, false, started.id);
    REQUIRE(ResolvePairStart(request, before, after, true) == started);
    CHECK_FALSE(ResolvePairStart(request, before, after, false));
    SECTION("Already paired")
    {
        before = after;
    }
    SECTION("Different instances")
    {
        after.victim->instance->id = InstanceId{20};
    }
    SECTION("Rebuilt graph")
    {
        ++after.attacker->key.graph;
    }
    SECTION("New registration")
    {
        ++after.victim->key.registration;
    }
    SECTION("Different selected idle")
    {
        ++after.attacker->instance->idle;
        ++after.victim->instance->idle;
    }
    CHECK_FALSE(ResolvePairStart(request, before, after, true));
}

TEST_CASE("A blocked layout override belongs to one replay, one actor pair and one mark", "[kill-move]")
{
    const auto replay = PrepareAction(pair, actors, true, started.id);
    Sweep sweep{action, actors, pair.layout.partner};
    REQUIRE(AllowSweep(replay, sweep));
    CHECK_FALSE(AllowSweep(PrepareAction(pair, actors, false, started.id), sweep));
    SECTION("Different layout")
    {
        ++sweep.target.y;
    }
    SECTION("Different pair")
    {
        sweep.pair = ActionId{2};
    }
    SECTION("New renderer")
    {
        ++sweep.actors.victim.model;
    }
    CHECK_FALSE(AllowSweep(replay, sweep));
}

TEST_CASE("Death needs a transition on the original native job, even when local credit is null", "[kill-move]")
{
    QueuedKill job{TaskId{45}, action, started, lead, partner, Origin::ClipKill};
    KillDelivery done{world, job.task, partner, true, false, {cell}, 155};
    REQUIRE(ResolveBlow(pair, started, job, done));
    CHECK_FALSE(NativeCredit(lead, partner, lead, false));
    CHECK_FALSE(NativeCredit(lead, partner, partner, false));
    CHECK_FALSE(NativeCredit(lead, partner, {}, true));
    CHECK(NativeCredit(lead, partner, {}, false) == lead);
    // The starter's own victim (journey-dungeon-trip 20261220-043016): its native kill is the real one, with its killer.
    CHECK(StarterCredit(lead, partner, lead, false, false) == lead);
    // A copy's death is its owner's, a player's its own game's: the starter keeps null local credit.
    CHECK_FALSE(StarterCredit(lead, partner, lead, false, true));
    CHECK_FALSE(StarterCredit(lead, partner, lead, true, false));
    CHECK(StarterCredit(lead, partner, {}, false, true) == lead);
    SECTION("A contact or unrelated deferred kill")
    {
        job.origin = GENERATE(Origin::Contact, Origin::PairEnd, Origin::Script);
    }
    SECTION("An earlier instance")
    {
        job.instance.id = InstanceId{1};
    }
    SECTION("Another task")
    {
        done.task = TaskId{55};
    }
    SECTION("Another killer")
    {
        job.killer.life = LifeId{777};
    }
    SECTION("Another load")
    {
        done.world = WorldId{2};
    }
    SECTION("Another life")
    {
        done.victim.life = LifeId{15};
    }
    SECTION("The victim was already dead")
    {
        done.aliveBefore = false;
    }
    SECTION("A counted kill")
    {
        done.aliveAfter = true;
    }
    CHECK_FALSE(ResolveBlow(pair, started, job, done));
}

TEST_CASE("Half-start cleanup follows only the original registration", "[kill-move][lifetime]")
{
    const auto request = PrepareAction(pair, actors, false, started.id);
    auto seen = ReadyPair();
    seen.attacker->instance = started;
    REQUIRE(StartedHalf(request, seen) == started);
    CHECK(DecidePairExit(started, seen) == PairExit::Lead);
    CHECK_FALSE(StillPaired(started, seen));
    ++seen.attacker->key.registration;
    CHECK_FALSE(StartedHalf(request, seen));
    CHECK(DecidePairExit(started, seen) == PairExit::Done);
    seen.victim->instance = started;
    CHECK(StartedHalf(request, seen) == started);
    CHECK(DecidePairExit(started, seen) == PairExit::Partner);
}

TEST_CASE("A fall needs a valid location and credit depends on both participants", "[kill-move][death]")
{
    const auto owner = pair.starter;
    const ActorFacts killer{lead, owner, true, true, Claim{Role::Attacker, action}};
    ActorFacts target{partner, PlayerId{3}, false, true, Claim{Role::Victim, action}};
    Blow blow{action, lead, partner, {partner, {}, 200, {cell}}};
    const auto npc = AcceptBlow(owner, pair, killer, target, blow);
    REQUIRE(npc);
    CHECK(npc->reward == owner);
    target.player = true;
    const auto player = AcceptBlow(owner, pair, killer, target, blow);
    REQUIRE(player);
    CHECK_FALSE(player->reward);
    // The starter's own NPC: its native kill already counts the statistic (37011), so no award repeats it.
    target.player = false;
    target.owner = owner;
    const auto own = AcceptBlow(owner, pair, killer, target, blow);
    REQUIRE(own);
    CHECK_FALSE(own->reward);
    blow.fall.place.cell = {};
    CHECK_FALSE(AcceptBlow(owner, pair, killer, target, blow));
}

TEST_CASE("The host can retire a pair before replay starts or after controls return", "[kill-move][replay]")
{
    CHECK(FollowPair(PairPlayback::Waiting, PairPhase::Finishing) == PairPlayback::Skipped);
    CHECK(FollowPair(PairPlayback::Playing, PairPhase::Retired) == PairPlayback::Finishing);
    CHECK(FollowPair(PairPlayback::Finishing, PairPhase::Playing) == PairPlayback::Finishing);
    CHECK(FollowPair(PairPlayback::Restored, PairPhase::Finishing) == PairPlayback::Restored);
    CHECK(FollowPair(PairPlayback::Restored, PairPhase::Retired) == PairPlayback::Restored);
}

TEST_CASE("A grant belongs to the registered actors and the reserved native generation", "[kill-move]")
{
    const auto request = PrepareAction(pair, actors, false, InstanceId{10});
    const auto before = ReadyPair();
    auto after = before;
    after.attacker->instance = after.victim->instance = started;
    after.attacker->killFlag = after.victim->killFlag = true;
    CHECK_FALSE(ResolvePairStart(request, before, after, true));
    CHECK_FALSE(StartedHalf(request, after));
}

TEST_CASE("Only a new owned and registered selection can request a pair", "[kill-move]")
{
    PairView view{world, lead, true};
    SelectedSwing pick{attack, actors, true};
    REQUIRE(CanRequest(view, pick));
    CHECK(RequestRefusal(view, pick) == PickRefusal::None);
    auto expected = PickRefusal::None;
    SECTION("Owner changed")
    {
        pick.copy = true;
        expected = PickRefusal::Copy;
    }
    SECTION("Wrong local player")
    {
        view.local = partner;
        expected = PickRefusal::NotOwnPlayer;
    }
    SECTION("Missing graph")
    {
        pick.actors.attacker.graph = 0;
        expected = PickRefusal::AttackerNotReady;
    }
    SECTION("Old registration")
    {
        pick.actors.victim.world = WorldId{9};
        expected = PickRefusal::OtherWorld;
    }
    SECTION("The victim is already an attacker")
    {
        view.claims.push_back({action, partner, {}});
        expected = PickRefusal::Claimed;
    }
    SECTION("Stopped accepting input")
    {
        view.accepting = false;
        expected = PickRefusal::NotAccepting;
    }
    CHECK_FALSE(CanRequest(view, pick));
    // The kill-moves-every log names it (Pairs::Start).
    CHECK(RequestRefusal(view, pick) == expected);
    CHECK(std::string_view(Describe(expected)) != Describe(PickRefusal::None));
}

TEST_CASE("A finishing job needs the original task source, scene, lives and local starter", "[kill-move]")
{
    PairView view{world, lead, true, {{action, lead, partner, true, started, false}}};
    QueuedKill task{TaskId{8}, action, started, lead, partner, Origin::EndKill};
    REQUIRE(PermitTask(view, task));
    SECTION("Replayed here")
    {
        view.claims.front().mayKill = false;
    }
    SECTION("Scene replaced")
    {
        ++task.instance.actors.attacker.registration;
    }
    SECTION("Queue refused")
    {
        task.task = TaskId{};
    }
    SECTION("Killer changed")
    {
        task.killer = partner;
    }
    SECTION("Wrong origin")
    {
        task.origin = Origin::Contact;
    }
    SECTION("Already released")
    {
        view.claims.front().instance.reset();
    }
    CHECK_FALSE(PermitTask(view, task));
}

TEST_CASE("A paired bash or victim event cannot start a kill move",
          "[kill-move][req:features/kill-moves:R2]")
{
    CHECK(DeferPair(attack, PairSource::Selection));
    auto other = attack;
    for (const auto* name : {"pa_1HMShieldBash", "KillMove1HMWolfA", "pa_K"})
    {
        other.selection.lead = name;
        CHECK_FALSE(DeferPair(other, PairSource::Selection));
    }
}

TEST_CASE("A live player needs no NPC process flag to pair", "[kill-move][req:features/kill-moves:R2]")
{
    PairEligibility actor{actors.attacker};
    CHECK_FALSE(CanPair(actor));
    actor.player = true;
    CHECK(CanPair(actor));
    actor.dead = true;
    CHECK_FALSE(CanPair(actor));
}

TEST_CASE("Only the host's current processable NPC can take a native role", "[kill-move]")
{
    PairEligibility npc{actors.victim, false, false, false, true, false};
    REQUIRE(EligibleNpc(world, partner, npc));
    CHECK_FALSE(EligibleNpc(world, partner, {}));
    CHECK_FALSE(EligibleNpc(WorldId{77}, partner, npc));
    CHECK_FALSE(EligibleNpc(world, lead, npc));
    SECTION("Dead")
    {
        npc.dead = true;
    }
    SECTION("No native model")
    {
        npc.key.model = 0;
    }
    SECTION("A local copy")
    {
        npc.copy = true;
    }
    SECTION("Frozen")
    {
        npc.processMe = false;
    }
    SECTION("Summoned by a player")
    {
        npc.playerSummon = true;
    }
    CHECK_FALSE(EligibleNpc(world, partner, npc));
}

TEST_CASE("A submitted native death waits for readback even under a scripted hold", "[kill-move]")
{
    auto seen = ReadyPair().victim;
    REQUIRE(seen);
    CHECK(DecideDeathPlayback(world, partner, false, {}) == DeathStep::Wait);
    CHECK(DecideDeathPlayback(world, partner, false, seen) == DeathStep::Die);
    CHECK(DecideDeathPlayback(world, partner, true, seen) == DeathStep::Wait);
    seen->dead = true;
    CHECK(DecideDeathPlayback(world, lead, true, seen) == DeathStep::Wait);
    CHECK(DecideDeathPlayback(world, partner, true, seen) == DeathStep::Done);
}

TEST_CASE("A starter's death waits for the victim's own clip to leave its kill move or its pair", "[kill-move]")
{
    auto seen = ReadyPair().victim;
    REQUIRE(seen);
    seen->instance = started;
    seen->killFlag = true;
    CHECK(DecideDeathPlayback(world, partner, false, seen) == DeathStep::Wait);
    seen->struck = true;
    CHECK(DecideDeathPlayback(world, partner, false, seen) == DeathStep::Die);
    seen->struck = false;
    seen->killFlag = false;
    CHECK(DecideDeathPlayback(world, partner, false, seen) == DeathStep::Die);
    seen->killFlag = true;
    seen->instance.reset();
    CHECK(DecideDeathPlayback(world, partner, false, seen) == DeathStep::Die);
}

TEST_CASE("A victim's blow is its own pair's KillActor only", "[kill-move]")
{
    ClipBlow signal{actors.victim, actors.attacker, started, started, true};
    REQUIRE(ReachesBlow(signal));
    SECTION("The pair has not started playing, or is over")
    signal.playing = false;
    SECTION("Nobody is in a pair of ours")
    signal.victimPair = {}, signal.killerPair = NativeInstance{};
    SECTION("The killer left the pair")
    signal.killerPair.reset();
    SECTION("The killer is already in a later pair with the same victim")
    signal.killerPair->id = InstanceId{10};
    SECTION("The killer plays another action")
    ++signal.killerPair->action;
    SECTION("Skyrim names somebody else")
    ++signal.killer.form;
    SECTION("The signal is the attacker's own")
    signal.victim = actors.attacker;
    SECTION("The victim's body was registered again")
    ++signal.victim.registration;
    CHECK_FALSE(ReachesBlow(signal));
}

TEST_CASE("A following game holds its synchronized instance until its clip's blow and kills before restoring",
          "[kill-move]")
{
    auto seen = ReadyPair();
    seen.victim->instance = started;
    seen.victim->killFlag = true;
    // Clip still before its blow: hold unless retired without a blow.
    CHECK(DecidePairFinish(started, seen, false, false, false) == PairFinish::Hold);
    CHECK(DecidePairFinish(started, seen, true, true, true) == PairFinish::Hold);
    CHECK(DecidePairFinish(started, seen, true, false, false) == PairFinish::Restore);

    // Clip struck (KillActor) while still in the instance: wait for blow or retirement, then kill before restore.
    seen.victim->struck = true;
    CHECK(DecidePairFinish(started, seen, false, false, false) == PairFinish::Hold);
    CHECK(DecidePairFinish(started, seen, true, false, false) == PairFinish::Restore);
    CHECK(DecidePairFinish(started, seen, false, true, true) == PairFinish::Kill);
    CHECK(DecidePairFinish(started, seen, true, true, true) == PairFinish::Kill);
    CHECK(DecidePairFinish(started, seen, false, true, false) == PairFinish::Restore);

    // Clip cleared killFlag (KillMoveEnd) while still in the instance (e.g. giant).
    seen.victim->struck = false;
    seen.victim->killFlag = false;
    CHECK(DecidePairFinish(started, seen, false, false, false) == PairFinish::Hold);
    CHECK(DecidePairFinish(started, seen, true, false, false) == PairFinish::Restore);
    CHECK(DecidePairFinish(started, seen, false, true, true) == PairFinish::Kill);
    CHECK(DecidePairFinish(started, seen, false, true, false) == PairFinish::Restore);

    // Already dead or no longer in our synchronized instance: restore immediately.
    seen.victim->dead = true;
    CHECK(DecidePairFinish(started, seen, false, true, true) == PairFinish::Restore);
    seen.victim->dead = false;
    seen.victim->killFlag = true;
    seen.victim->instance = NativeInstance{};
    CHECK(DecidePairFinish(started, seen, false, true, true) == PairFinish::Restore);
}

TEST_CASE("Swing admission ends at interruption or the grant deadline without waiting for a hit", "[kill-move]")
{
    SwingWindow window{attack, false, 100};
    const SwingState drawn{1, false, false, true};
    CHECK(KeepSwing(window, drawn, 1099));
    CHECK_FALSE(KeepSwing(window, drawn, 1100));
    CHECK_FALSE(KeepSwing(window, {}, 120));
    CHECK_FALSE(KeepSwing(window, SwingState{0, false, false, true}, 120));
    CHECK_FALSE(KeepSwing(window, SwingState{2, true}, 120));
    CHECK_FALSE(KeepSwing(window, SwingState{1, false, true}, 120));
    CHECK_FALSE(KeepSwing(window, SwingState{3}, 120));
    CHECK(KeepSwing(window, SwingState{}, 120));
    window.started = true;
    CHECK(KeepSwing(window, SwingState{2}, 125));
    CHECK_FALSE(KeepSwing(window, SwingState{}, 130));
}

TEST_CASE("Confirmed playback names the killer on the fallen player's own game without crediting starter or witness",
          "[kill-move][friendly-fire]")
{
    const ActorLife witness{SubjectId{5}, LifeId{6}};
    const ActorLife stale{partner.actor, LifeId{99}};
    CHECK(PlaybackCredit(lead, partner, partner, true) == lead);
    CHECK_FALSE(PlaybackCredit(lead, stale, partner, true));
    CHECK_FALSE(PlaybackCredit(lead, partner, lead, true));
    CHECK_FALSE(PlaybackCredit(lead, partner, lead, false));
    CHECK_FALSE(PlaybackCredit(lead, partner, witness, true));
    CHECK_FALSE(PlaybackCredit(lead, partner, {}, true));
    CHECK(PlaybackCredit(lead, partner, witness, false) == lead);
    CHECK_FALSE(PlaybackCredit({}, partner, partner, true));
    CHECK_FALSE(PlaybackCredit(partner, partner, partner, true));
    CHECK_FALSE(PlaybackCredit(lead, {}, {}, true));
}

TEST_CASE("Only the attacking player's own game plays the kill cam", "[kill-move][req:features/kill-moves:R2]")
{
    CHECK(PlaysKillCam(true, true));
    CHECK_FALSE(PlaysKillCam(false, true)); // a replay of a kill move whose attacker this game's player is not
    CHECK_FALSE(PlaysKillCam(true, false)); // an NPC attacker started on this game
    CHECK_FALSE(PlaysKillCam(false, false));
}
