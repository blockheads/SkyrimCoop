#include <catch2/catch.hpp>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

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
    const auto request = PrepareAction(pair, actors, false);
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
    const auto replay = PrepareAction(pair, actors, true);
    Sweep sweep{action, actors, pair.layout.partner};
    REQUIRE(AllowSweep(replay, sweep));
    CHECK_FALSE(AllowSweep(PrepareAction(pair, actors, false), sweep));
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
    CHECK_FALSE(NativeCredit(job, lead, true));
    CHECK_FALSE(NativeCredit(job, partner, true));
    CHECK_FALSE(NativeCredit(job, {}, false));
    CHECK(NativeCredit(job, {}, true) == lead);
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
    const auto request = PrepareAction(pair, actors, false);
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
