#include <Messages/PlaybackMessages.h>
#include <Messages/RideMessages.h>
#include <fake/FakeCells.h>
#include <fake/ActorGames.h>
#include <fake/FakePlayback.h>
#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "A guessed action, another game's graph and a departed writer have no authority",
                 "[copy-step][animation]")
{
    const auto* track = host.Movement().Current(bay.actor);
    REQUIRE(track);
    const auto previous = track->latest;
    auto point = previous;
    ++point.tick;
    point.place.x = 200;
    Session sender(world, ben, ana);
    sender.SendPose(MessageFrom<RequestActorSample>({point, {}}));
    sender.Send(MessageFrom<RequestBoardingResult>({bay, second, point.action, SeatOutcome::Seated, now}));
    sender.Send(MessageFrom<RequestGraphPoint>({{{bay, 1}, 1, 1}, 52, 1, "Forged"}));
    for (const auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(packet.bytes);
    host.UpdateAt(now);
    CHECK(host.Outgoing().empty());
    Drive(benGame);
    REQUIRE(host.Movement().Current(bay.actor));
    const auto active = *host.Movement().Current(bay.actor);
    CHECK(active.writer == ben);
    sender.SendPose(MessageFrom<RequestActorSample>({point, {}}));
    point.action = active.latest.action;
    sender.SendPose(MessageFrom<RequestActorSample>({point, {}}));
    for (const auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(packet.bytes);
    host.SetPlayer(ben, {second, false});
    Frame(6);
    REQUIRE(host.Movement().Current(bay.actor));
    CHECK(host.Movement().Current(bay.actor)->latest.place == previous.place);
    CHECK(host.Movement().Current(bay.actor)->resting);
}

TEST_CASE("The host sends animation only to observers, and asks the owner to mend a gap", "[copy-clock][copies]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    REQUIRE(session.Admit(cy));
    HostGraphs graphs(session);
    const ActorRole player{second, ben, true};
    const GraphPoint point{{{second, 1}, 10, 5}, 100, 73, "idle"};

    graphs.OnPoint(ben, player, point);
    graphs.OnRun(ben, player, {point.next, {{GraphOperation::Update, 111, 0.011f}}});
    const auto playback = session.Outgoing();
    REQUIRE(playback.size() == 2);
    CHECK(playback[0].destination == cy);
    CHECK(playback[1].destination == cy);
    CHECK(session.Drain().size() == 2);

    const GraphCursor gap{point.next.stream, 13, 8};
    graphs.OnRun(ben, player, {gap, {{GraphOperation::Update, 145, 0.011f}}});
    const auto repair = session.Outgoing();
    REQUIRE(repair.size() == 2);
    CHECK(repair[0].destination == cy);
    CHECK(repair[1].destination == ben);
    CHECK(session.Drain().size() == 1);
}

TEST_CASE("The host passes on no step into another room that did not come as a teleport",
          "[copy-step][cells][req:features/movement:R1]")
{
    // Two interiors whose positions fall in neighbouring grid squares, then the same two cells outdoors.
    constexpr SubjectId room{0x165a8}, other{0x1605e};
    const bool inside = GENERATE(true, false);
    FakeCells cells;
    if (inside)
        cells.spaces = {{room, 0}, {other, 0}};
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    REQUIRE(session.Admit(cy));
    HostMotion motion(session, &cells);
    const ActorRole player{second, ben, true};
    motion.OnEdit(ben, &player, {MotionChange::Start, {second, {}, 10, {room, 4090, 100}}});
    const auto start = session.Outgoing();
    REQUIRE_FALSE(start.empty());

    const ActorSample step{second, motion.Snapshot().front().latest.action, 40, {other, 4100, 100}};
    CHECK(motion.OnSample(ben, &player, step) == !inside);
    CHECK(session.Outgoing().empty() == inside);
    CHECK(motion.Position(second)->cell == (inside ? room : other));
}

TEST_CASE("Only the owner ends the current recording and late viewers never request it", "[animation][copies]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    REQUIRE(session.Admit(cy));
    HostGraphs graphs(session);
    const ActorRole player{second, ben, true};
    GraphPoint point{{{second, 3}, 10, 5}, 100, 73, "idle"};
    graphs.OnPoint(ben, player, point);
    REQUIRE(session.Outgoing().size() == 1);
    const auto id = point.next.stream;
    graphs.OnEnd(cy, player, id);
    graphs.OnEnd(ben, player, {second, 2});
    graphs.OnEnd(ben, {}, id);
    CHECK(session.Outgoing().empty());
    CHECK(graphs.Snapshot().size() == 1);
    graphs.OnEnd(ben, player, id);
    CHECK(graphs.Snapshot().empty());
    auto notices = session.Outgoing();
    REQUIRE(notices.size() == 1);
    CHECK(notices.front().destination == cy);
    CHECK(notices.front().reliable);
    graphs.OnEnd(ben, player, id);
    graphs.OnRefresh(cy, id);
    graphs.WriteSnapshot(cy);
    graphs.OnRun(ben, player, {point.next, {{GraphOperation::Update, 111, 0.011f}}});
    graphs.OnPoint(ben, player, point);
    CHECK(session.Outgoing().empty());
    ++point.next.stream.generation;
    graphs.OnPoint(ben, player, point);
    CHECK(graphs.Snapshot() == std::vector{point});
}
