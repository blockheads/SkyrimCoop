#include <fake/PlaybackGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PlaybackGames, "NPC actions wait for the same playback time as their movement",
                 "[animation][replay-time][copy-clock][req:features/animation:R3][req:features/animation:R4]")
{
    auto sample = Start();
    const auto point = Loop();
    Point(point);
    REQUIRE(away.restores.size() == 1);
    host.Graphs().Inputs(source, {point.next, {Event(66), Event(67)}});
    Frames(3);
    CHECK(away.events.empty());
    sample.tick = 1100;
    sample.place.x = 200;
    host.Movement().Sample(world, sample);
    auto cursor = point.next;
    cursor.operation += 2;
    host.Graphs().Inputs(source, {cursor, {StepAt(1000), {GraphOperation::Generate}}});
    Frames(2);
    CHECK(away.events.empty());
    CHECK(away.positions.at(guard.actor).x == Approx(40));
    now = 1060;
    Frame();
    CHECK(guest.Movement().Playback() == 1000);
    CHECK(away.positions.at(guard.actor).x == Approx(100));
    REQUIRE(away.events.size() == 2);
    CHECK(away.events.front().first == 66);
    CHECK(away.events.back().first == 67);
    CHECK(away.events.front().second == Event(66).variables);
    CHECK(away.graphs.at(guard.actor).variables == StepAt(1000).variables);
    CHECK(away.operations ==
          std::vector{GraphOperation::Event, GraphOperation::Event, GraphOperation::Update, GraphOperation::Generate});
    CHECK(home.operations.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A gap invalidates queued events and resumes at the owner's next sync point",
                 "[animation][replay-start][req:features/animation:R3]")
{
    auto point = Loop();
    Point(point);
    host.Graphs().Inputs(source, {point.next, {Event(5)}});
    Frames(2);
    const GraphCursor later{point.next.stream, 13, 6};
    host.Graphs().Inputs(source, {later, {StepAt(930)}});
    Frames(3);
    CHECK(away.events.empty());
    CHECK(away.steps.empty());
    CHECK(away.restores.size() == 1);
    point.next.operation = 14;
    point.next.update = 7;
    point.tick = 930;
    point.state = "ForgeLoop@0.8";
    home.captured = point;
    host.Graphs().Changed(source);
    Frames(3);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == point);
    host.Graphs().Inputs(source, {point.next, {Event(7), StepAt(940)}});
    Frames(3);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 7);
    CHECK(away.steps == std::vector{0.025f});
}

TEST_CASE_METHOD(PlaybackGames, "A copy whose graph is replaced starts again from a new sync point",
                 "[animation][replay-start][lifetime][req:features/animation:R3]")
{
    auto point = Loop();
    Point(point);
    const auto old = awayActors.actors.at(guard.actor).key;
    away.beforeWrite = [&] { awayActors.Rebuild(guard.actor); };
    host.Graphs().Inputs(source, {point.next, {Event(30), StepAt(935)}});
    point.next.operation += 2;
    ++point.next.update;
    point.tick = 935;
    point.state = "Turn@0.3";
    home.captured = point;
    Frames(3);
    CHECK(away.events.empty());
    CHECK(away.steps.empty());
    guest.Actors().Changed(old);
    away.project = 96;
    Frames(9);
    CHECK(away.restores.size() == 1);
    away.project = point.project;
    Frames(3);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == point);
    CHECK(away.events.empty());
}

TEST_CASE_METHOD(PlaybackGames, "An owner whose graph is replaced gives its copy a new sync point",
                 "[animation][replay-start][lifetime][req:features/animation:R3]")
{
    Point(Loop());
    host.Graphs().Inputs(source, {Loop().next, {Event(8), StepAt(932)}});
    auto& fresh = home.local.at(guard.actor);
    ++fresh.graph;
    auto replacement = Loop(2);
    replacement.state = "Idle";
    host.Graphs().Point(fresh, replacement);
    Frames(3);
    CHECK(away.events.empty());
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == replacement);
    host.Graphs().Point(source, Loop(3));
    Frames(3);
    CHECK(away.restores.size() == 2);
}

TEST_CASE_METHOD(PlaybackGames, "A copy arriving mid-loop is in its owner's loop from its sync point",
                 "[animation][replay-points][req:general/arriving-later:R2][req:general/arriving-later:R3]")
{
    const auto sample = Start();
    auto point = Loop();
    Point(point);
    host.Graphs().Inputs(source, {point.next, {Event(81), StepAt(930)}});
    Frames(3);
    point.next.operation += 2;
    ++point.next.update;
    point.tick = 930;
    point.state = "ForgeLoop@0.6";
    home.captured = point;
    REQUIRE(away.events.size() == 1);
    FakeCopies actors;
    FakeInventory bag;
    FakePlayback observed(actors);
    Game arriving(world, cy, ana, third,
                  {.inventory = bag, .copies = &actors, .movement = &observed, .animation = &observed});
    REQUIRE(host.Join(cy, {third}));
    for (int frame = 0; frame < 12; ++frame)
    {
        host.UpdateAt(now);
        for (auto& packet : host.Outgoing())
        {
            REQUIRE(packet.reliable);
            if (packet.destination == cy)
                arriving.Bind(ana).Receive(std::move(packet.bytes));
            else
                guest.Bind(ana).Receive(std::move(packet.bytes));
        }
        guest.UpdateAt(now);
        arriving.UpdateAt(now);
        arriving.BetweenFrames();
    }
    REQUIRE(observed.restores.size() == 1);
    CHECK(observed.restores.front() == point);
    CHECK(observed.positions.at(guard.actor) == sample.place);
    CHECK(observed.events.empty());
    CHECK(away.restores.size() == 1);
    CHECK(away.events.size() == 1);
}
