#include <fake/PairGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PairGames, "A live pair cancels pending replay and resumes from the owner's next point",
                 "[kill-move][animation][replay][req:features/kill-moves:E4]")
{
    const auto key = home.playback.local.at(guard.actor);
    const auto before = Loop(key.graph, now - 100);
    guest.playback.deferGraph = true;
    home.playback.Emit(key, before);
    Frame(4);
    REQUIRE_FALSE(guest.playback.scheduled.expired());

    REQUIRE(guest.native.Pick(*guest.Input(), Swing()));
    Frame(7);
    const auto pair = guest.Active();
    REQUIRE(guest.playback.scheduled.expired());
    REQUIRE(guest.Input()->OwnsGraph(pair.instance.actors.victim));
    guest.playback.deferGraph = false;

    home.playback.Emit(key, {before.next, {Event(71), StepAt(now)}});
    Frame(4);
    CHECK(guest.playback.restores.empty());
    CHECK(guest.playback.events.empty());

    auto after = before;
    after.tick = now;
    after.next.operation += 2;
    ++after.next.update;
    after.state = "Idle";
    home.playback.captured = after;
    guest.Input()->Ended(pair);
    Frame(10);
    CHECK_FALSE(guest.Input()->OwnsGraph(pair.instance.actors.victim));
    REQUIRE(guest.playback.restores.size() == 1);
    CHECK(guest.playback.restores.front() == after);
    CHECK(guest.playback.events.empty());
    home.playback.Emit(key, {after.next, {Event(72), StepAt(now)}});
    Frame(6);
    REQUIRE(guest.playback.events.size() == 1);
    CHECK(guest.playback.events.front().first == 72);
}

TEST_CASE_METHOD(PairGames, "The latest equipment change waits for native pair cleanup on each copy",
                 "[kill-move][copy][req:features/kill-moves:E4]")
{
    const auto pair = Begin(guest, Swing());
    REQUIRE(observer.native.At(second).instance);
    auto report = Dressed(second);
    const auto original = report.hands;
    report.hands.right = {};
    guest.game.Actors().Report(report);
    Frame(4);
    CHECK(home.actors.actors.at(second.actor).hands == original);
    CHECK(observer.actors.actors.at(second.actor).hands == original);
    guest.Input()->Ended(pair);
    Frame(8);
    CHECK(home.actors.actors.at(second.actor).hands == report.hands);
    CHECK(observer.actors.actors.at(second.actor).hands == report.hands);
}
