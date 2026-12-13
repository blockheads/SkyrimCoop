#include <algorithm>
#include <array>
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

TEST_CASE_METHOD(PairGames, "A guest pair overtakes an earlier swing still loading on the host",
                 "[kill-move][animation][replay][pair-stream][replay-start][req:features/kill-moves:E4]")
{
    const auto key = guest.playback.local.at(second.actor);
    home.playback.deferGraph = true;
    auto point = Loop(key.graph, now - 100);
    point.next.stream.body = second;
    guest.playback.Emit(key, point);
    Frame(5);
    REQUIRE_FALSE(home.playback.scheduled.expired());
    REQUIRE(guest.Pick(Swing()));
    Frame(2);
    CHECK(observer.native.calls.empty());
    Frame(6);
    REQUIRE(home.playback.scheduled.expired());
    for (auto* watcher : {&home, &observer})
    {
        REQUIRE(watcher->native.calls.size() == 1);
        const auto& call = watcher->native.calls.front();
        CHECK(call.source == PairSource::Replay);
        CHECK(watcher->Input()->OwnsGraph(call.actors.attacker));
        CHECK(watcher->Input()->OwnsGraph(call.actors.victim));
    }
}

TEST_CASE_METHOD(PairGames, "All three players replay both other players' attacks on distinct graph streams",
                 "[animation][players][req:features/animation:R3]")
{
    const std::array players{&home, &guest, &observer};
    uint16_t attack = 70;
    for (auto* player : players)
    {
        const auto key = player->playback.local.at(player->body.actor);
        auto point = Loop(key.graph, now - 100);
        point.next.stream.body = key.body;
        player->playback.Emit(key, point);
        auto step = StepAt(now);
        step.variables.words = {attack};
        player->playback.Emit(key, {point.next, {Event(attack), step, {GraphOperation::Generate}}});
        ++attack;
    }
    Frame(9);
    for (const auto* viewer : players)
    {
        const auto& seen = viewer->playback;
        REQUIRE(seen.restores.size() == 2);
        REQUIRE(seen.events.size() == 2);
        REQUIRE(seen.graphs.size() == 2);
        CHECK_FALSE(seen.graphs.contains(viewer->body.actor));
        attack = 70;
        for (const auto* owner : players)
        {
            if (owner != viewer)
            {
                const auto& graph = seen.graphs.at(owner->body.actor);
                CHECK(graph.next.stream.body == owner->body);
                CHECK(graph.variables.words == std::vector<uint32_t>{attack});
                CHECK(std::ranges::count_if(seen.events, [attack](const auto& e) { return e.first == attack; }) == 1);
            }
            ++attack;
        }
    }
}

TEST_CASE_METHOD(PairGames, "A paired player copy retains its biped despite the owner's ordinary layer reports",
                 "[animation][kill-move][copy-ragdoll][req:features/kill-moves:E4]")
{
    auto player = Dressed(second);
    player.state.biped.layer = 8;
    guest.game.Actors().Report(player);
    guest.game.Movement().Change({MotionChange::Start, {second, {}, now, {hall, 225}}});
    Frame(6);
    REQUIRE(guest.game.Movement().Current(second.actor));
    auto sample = guest.game.Movement().Current(second.actor)->latest;
    const auto active = Begin(home, Swing(first, second));
    REQUIRE(home.Input()->OwnsGraph(active.instance.actors.victim));
    auto& biped = home.actors.physics[second.actor];
    biped = {8, true, false, true}; // AddRagdollHandler 42873
    player.state.biped.layer = 0;
    for (int i = 0; i < 5; ++i)
    {
        sample.tick = now;
        sample.place.x += 1;
        guest.game.Movement().Report({sample, {}});
        guest.game.Actors().Report(player);
        Frame();
        CHECK(biped.layer == 8);
        CHECK(biped.inWorld);
    }
    CHECK(host.Actors().Status()->actors.at(second.actor).record.actor.state.biped.layer == 0);
    CHECK(home.Input()->OwnsGraph(active.instance.actors.victim));
}
