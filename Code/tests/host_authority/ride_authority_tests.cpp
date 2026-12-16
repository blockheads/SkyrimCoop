#include <Messages/RideMessages.h>
#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("A held horse conflicts with another activity and releases only by action and life", "[mounts][holds]")
{
    Activities roles;
    const ActorFacts mount{bay, ana, false, true};
    const ActorFacts rider{first, ana, true, true};
    const ActorFacts other{second, ben, true, true};
    const ActionId ride{107};
    REQUIRE(roles.Start(mount, Role::Ridden, rider, Role::Driving, ride));
    CHECK_FALSE(roles.Start(other, Role::Attacker, mount, Role::Victim, ActionId{74}));
    CHECK_FALSE(roles.Use(second));
    roles.Release({bay.actor, LifeId{38}}, ride);
    roles.Release(bay, ActionId{84});
    CHECK(roles.Use(bay) == Claim{Role::Ridden, ride});
    roles.Release(bay, ride);
    CHECK(roles.Start(other, Role::Attacker, mount, Role::Victim, ActionId{75}));
    roles.Release(bay, ride);
    CHECK(roles.Use(bay) == Claim{Role::Victim, ActionId{75}});
}

TEST_CASE_METHOD(RideGames, "The host rejects another rider, stale lives and replayed presses", "[Characters][mounts]")
{
    Session remote(world, ben, ana);
    const auto empty = home.HorseAt().ride;
    const auto ask = [&](const RidePress& press) {
        remote.Send(MessageFrom<RequestRide>(press));
        for (auto& packet : remote.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        Frame(2);
    };
    ask({bay, third, empty, 1});
    ask({bay, {second.actor, LifeId{90}}, empty, 2});
    ask({{bay.actor, LifeId{54}}, second, empty, 3});
    ask({bay, second, empty, 3});
    CHECK(home.HorseAt().ride == empty);
    CHECK(std::holds_alternative<Free>(home.HorseAt().state));
    benGame.game.Rides().Report({bay, guard, {hall}, 15});
    Frame(3);
    CHECK(home.HorseAt().ride == empty);
    Drive(home);
    ask({bay, second, empty, 4});
    CHECK(home.Ride().passengers.empty());
    CHECK(benGame.native.quick == 0);
}

TEST_CASE_METHOD(RideGames, "An old passenger cannot stop the driver, or the next ride on that horse",
                 "[Characters][mounts][passengers]")
{
    Drive(home);
    JoinSeat(benGame);
    const auto ride = home.HorseAt().ride;
    const auto seat = home.Ride().passengers.at(ben);
    Session remote(world, ben, ana);
    const auto send = [&] {
        remote.Send(MessageFrom<RequestRideEnd>({bay, first, ride}));
        remote.Send(MessageFrom<RequestRideEnd>({bay, second, ride}));
        remote.Send(MessageFrom<RequestBoardingResult>({bay, second, seat.boarding, SeatOutcome::Seated, 900}));
        for (auto& packet : remote.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        Frame(3);
    };
    send();
    CHECK(home.Ride().passengers.at(ben) == seat);
    CHECK(home.HorseAt().ride == ride);
    home.Dismount();
    Frame(6);
    Drive(benGame);
    send();
    CHECK(home.Ride().driver.player == ben);
    CHECK(home.Ride().passengers.empty());
    CHECK(host.Movement().Current(bay.actor)->writer == ben);
}
