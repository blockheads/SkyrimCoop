#include <Messages/PlaybackMessages.h>
#include <fake/ActorGames.h>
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

TEST_CASE_METHOD(ActorGames, "A stop does not end a ride, even when the host drives",
                 "[copy-step][req:features/mounts:R1]")
{
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 10, {cup}}});
    Settle();
    const bool hostDrives = GENERATE(true, false);
    const auto driver = hostDrives ? first : second;
    const auto player = hostDrives ? ana : ben;
    auto& game = hostDrives ? host : guest;
    const auto* original = host.Movement().Current(guard.actor);
    REQUIRE(original);
    host.Movement().Handover({guard, original->latest.action, driver});
    Settle();
    const auto current = [&] {
        const auto* track = game.Movement().Current(guard.actor);
        REQUIRE(track);
        return *track;
    };
    CHECK(current().driver == driver);
    const auto motion = current().latest;
    game.Movement().Change({MotionChange::Rest, motion});
    Settle();
    const auto stopped = current();
    REQUIRE(stopped.resting);
    CHECK(stopped.writer == player);
    CHECK(stopped.driver == driver);
    CHECK(stopped.latest.action != motion.action);
    game.Movement().Change({MotionChange::Start, stopped.latest});
    Settle();
    const auto moving = current();
    CHECK_FALSE(moving.resting);
    CHECK(moving.driver == driver);
    host.SetPlayer(player, {driver, false});
    Settle();
    const auto released = current();
    CHECK(released.resting);
    CHECK(released.driver == ActorLife{});
    CHECK(released.writer == ana);
}
