#include <Messages/PlaybackMessages.h>
#include <fake/ActorGames.h>
#include <fake/PlaybackGames.h>
#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(ActorGames, "The host keeps the latest valid serial sample across stale and reordered packets",
                 "[copy-step][req:features/movement:R1]")
{
    guest.Actors().Report(Dressed(second));
    guest.Movement().Change({MotionChange::Start, {second, {}, 10, {cup}}});
    Settle();
    const auto* track = guest.Movement().Current(second.actor);
    REQUIRE(track);
    auto pose = track->latest;
    pose.tick = 30;
    pose.place.x = 30;
    guest.Movement().Report({pose, {}});
    pose.tick = 25;
    guest.Movement().Report({pose, {}});
    pose.tick = 40;
    Session stale(WorldId{1}, ben, ana);
    stale.SendPose(MessageFrom<RequestActorSample>({pose, {}}));
    for (auto& packet : stale.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    pose.action = {};
    guest.Movement().Report({pose, {}});

    auto batch = guest.Outgoing();
    REQUIRE(batch.size() == 2);
    for (auto& packet : batch)
    {
        CHECK_FALSE(packet.reliable);
        host.Bind(ben).Receive(std::move(packet.bytes));
    }
    host.UpdateAt(60);
    host.UpdateAt(61);
    const auto* current = host.Movement().Current(second.actor);
    REQUIRE(current);
    CHECK(current->latest.tick == 30);
}

TEST_CASE_METHOD(PlaybackGames, "The host refuses a guest's step into another room until it comes as a teleport",
                 "[copy-step][cells][req:features/movement:R1]")
{
    // Two interiors whose positions fall in neighbouring grid squares.
    constexpr SubjectId room{0x165a8}, other{0x1605e};
    const bool known = GENERATE(true, false);
    if (known)
        homeCells.spaces = {{room, 0}, {other, 0}};
    awayActors.player = Dressed(second);
    away.player = {room, 4090, 100};
    Frames(6);
    const auto* track = host.Movement().Current(second.actor);
    REQUIRE(track);
    REQUIRE(track->latest.place.cell == room);
    auto sample = track->latest;
    sample.tick = now + 1000;
    sample.place = {other, 4100, 100};
    Session forged(world, ben, ana);
    forged.SendPose(MessageFrom<RequestActorSample>({sample, {}}));
    for (auto& packet : forged.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    host.UpdateAt(++now);
    host.UpdateAt(++now);
    track = host.Movement().Current(second.actor);
    REQUIRE(track);
    // The host's own game is what tells two rooms from an outdoor border.
    CHECK(track->latest.place.cell == (known ? room : other));

    away.player = sample.place;
    guest.Movement().Change({MotionChange::Teleport, sample});
    Frames(3);
    track = host.Movement().Current(second.actor);
    REQUIRE(track);
    CHECK(track->latest.place.cell == other);
}

TEST_CASE_METHOD(RideGames, "A stop does not end a ride, even when the host drives",
                 "[copy-step][req:features/mounts:R1]")
{
    const bool hostDrives = GENERATE(true, false);
    const auto driver = hostDrives ? first : second;
    const auto player = hostDrives ? ana : ben;
    auto& rider = hostDrives ? home : benGame;
    Drive(rider);
    auto& game = rider.game;
    const auto current = [&] {
        const auto* track = game.Movement().Current(bay.actor);
        REQUIRE(track);
        return *track;
    };
    CHECK(current().driver == driver);
    const auto motion = current().latest;
    game.Movement().Change({MotionChange::Rest, motion});
    Frame(6);
    const auto stopped = current();
    REQUIRE(stopped.resting);
    CHECK(stopped.writer == player);
    CHECK(stopped.driver == driver);
    CHECK(stopped.latest.action != motion.action);
    game.Movement().Change({MotionChange::Start, stopped.latest});
    Frame(6);
    const auto moving = current();
    CHECK_FALSE(moving.resting);
    CHECK(moving.driver == driver);
    host.SetPlayer(player, {driver, false});
    Frame(6);
    const auto released = current();
    CHECK(released.resting);
    CHECK(released.driver == ActorLife{});
    CHECK(released.writer == ana);
}
