#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "A passenger links behind the driver and waits for both seated pose and graph tick",
                 "[mounts][passengers][replay][req:features/mounts:R2]")
{
    Drive(home);
    benGame.native.tick = 1040;
    cyGame.native.standing.insert(second.actor);
    REQUIRE(benGame.game.Rides().Press(bay));
    CHECK(benGame.native.quick == 0);
    benGame.Pose(900);
    Frame(8);
    REQUIRE(home.Ride().passengers.at(ben).seatTick == 1040);
    CHECK(benGame.native.quick == 1);
    REQUIRE(cyGame.native.links.at(second.actor).horse == bay);
    CHECK(cyGame.native.suppressed.contains(second.actor));
    CHECK_FALSE(cyGame.native.controllers.contains(second.actor));
    CHECK_FALSE(home.native.controllers.contains(second.actor));
    const auto cursor = benGame.playback.captured->next;
    benGame.game.Graphs().Inputs(benGame.playback.local.at(second.actor), {cursor, {StepAt(1040)}});
    Frame(5);
    CHECK(home.native.controllers.contains(second.actor));
    CHECK(home.native.graphs.contains(second.actor));
    CHECK_FALSE(cyGame.native.controllers.contains(second.actor));
    cyGame.native.standing.erase(second.actor);
    Frame();
    CHECK(cyGame.native.controllers.contains(second.actor));
    CHECK(cyGame.native.graphs.contains(second.actor));
    CHECK_FALSE(cyGame.native.suppressed.contains(second.actor));
    const auto count = cyGame.native.seated.size();
    Frame(7);
    CHECK(cyGame.native.seated.size() == count);
    CHECK_FALSE(benGame.native.steering.contains(second.actor));
}

TEST_CASE_METHOD(RideGames, "A passenger gets off, and a second passenger and the driver keep their seats",
                 "[mounts][passengers][ride-end][req:features/mounts:R3]")
{
    Drive(benGame);
    JoinSeat(home);
    JoinSeat(cyGame);
    const auto ride = home.HorseAt().ride;
    const auto oldSeat = home.Ride().passengers.at(ana).boarding;
    const auto other = home.Ride().passengers.at(cy);
    REQUIRE(home.Ride().passengers.size() == 2);
    CHECK_FALSE(host.Rides().Press(grey));
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->native.slots.at(bay.actor).rider == second);
        CHECK(game->native.controllers.size() == 3);
        CHECK(game->native.graphs.size() == 3);
    }
    cyGame.native.exiting.insert(first.actor);
    const auto old = home.Dismount();
    CHECK_FALSE(home.native.slots.contains(bay.actor));
    Frame(5);
    CHECK(cyGame.native.links.contains(first.actor));
    cyGame.native.exiting.clear();
    Frame(3);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->HorseAt().ride == ride);
        CHECK(game->Ride().passengers.size() == 1);
        CHECK(game->Ride().passengers.at(cy) == other);
        CHECK(game->native.slots.at(bay.actor).rider == second);
        CHECK_FALSE(game->native.repairs.empty());
        CHECK_FALSE(game->native.links.contains(first.actor));
        CHECK(game->native.controllers.contains(third.actor));
        CHECK(game->native.graphs.contains(third.actor));
    }
    JoinSeat(home);
    const auto fresh = home.Ride().passengers.at(ana).boarding;
    CHECK(fresh != oldSeat);
    host.Rides().Detached({old});
    Frame(6);
    CHECK(home.Ride().passengers.at(ana).boarding == fresh);
    CHECK(home.native.links.at(first.actor).action == fresh);
    CHECK(benGame.native.steering.contains(second.actor));
}

TEST_CASE_METHOD(RideGames, "Driver death, loss or actual detach puts both passengers off with no takeover",
                 "[mounts][passengers][ride-end][req:features/mounts:R3]")
{
    Drive(benGame);
    JoinSeat(home);
    JoinSeat(cyGame);
    const auto old = home.HorseAt().ride;
    SECTION("Actual detach")
    {
        benGame.Dismount();
    }
    SECTION("Death")
    {
        host.SetPlayer(ben, {second, false});
    }
    SECTION("Leave")
    {
        host.Leave(ben);
    }
    SECTION("Life changes")
    {
        host.SetPlayer(ben, {{second.actor, LifeId{412}}});
    }
    Frame(8);
    for (auto* game : {&home, &cyGame})
    {
        REQUIRE(std::holds_alternative<Free>(game->HorseAt().state));
        CHECK(game->HorseAt().ride != old);
        CHECK(game->native.links.empty());
        CHECK(game->native.slots.empty());
        CHECK(game->native.controllers.empty());
        CHECK(game->native.graphs.empty());
        REQUIRE(game->game.Movement().Current(bay.actor));
        CHECK(game->game.Movement().Current(bay.actor)->writer == ana);
        CHECK(game->game.Movement().Current(bay.actor)->resting);
    }
    Drive(cyGame);
}

TEST_CASE_METHOD(RideGames, "The passenger's rebuilt 3D gets a fresh controller and graph after old readers leave",
                 "[mounts][passengers][lifetime][req:features/mounts:E4]")
{
    Drive(home);
    JoinSeat(benGame);
    auto& observer = cyGame.native;
    const auto old = observer.controllers.at(second.actor);
    const auto count = observer.seated.size();
    observer.reading = old;
    cyGame.actors.Rebuild(second.actor);
    cyGame.game.Actors().Changed(old.nodes.rider);
    Frame(12);
    CHECK(observer.unbound == std::vector{old});
    CHECK(observer.released == std::vector{old});
    CHECK_FALSE(observer.controllers.contains(second.actor));
    CHECK_FALSE(observer.graphs.contains(second.actor));
    CHECK(observer.links.at(second.actor) == old.link);
    observer.reading.reset();
    Frame(8);
    REQUIRE(observer.controllers.contains(second.actor));
    const auto fresh = observer.controllers.at(second.actor);
    CHECK(fresh.nodes.rider != old.nodes.rider);
    CHECK(fresh.link == old.link);
    CHECK(observer.graphs.at(second.actor) == fresh);
    CHECK(observer.seated.size() == count + 1);
}

TEST_CASE_METHOD(RideGames, "A removed horse waits for readers on every passenger even with an empty native slot",
                 "[mounts][passengers][lifetime][req:features/mounts:E9]")
{
    Drive(home);
    JoinSeat(benGame);
    JoinSeat(cyGame);
    auto& native = benGame.native;
    native.reading = native.graphs.at(third.actor);
    native.slots.clear();
    host.Actors().RetireNpc(bay);
    Frame(5);
    CHECK(native.graphs.empty());
    CHECK(native.controllers.empty());
    CHECK(native.unbound.size() == 3);
    CHECK(native.released.size() == 3);
    CHECK_FALSE(benGame.game.Rides().Current(bay.actor));
    CHECK(benGame.actors.actors.contains(bay.actor));
    native.reading.reset();
    Frame(5);
    CHECK(native.links.empty());
    CHECK_FALSE(benGame.actors.actors.contains(bay.actor));
}

TEST_CASE_METHOD(RideGames, "A pending quick seat waits for native completion and cannot survive a lost driver",
                 "[mounts][passengers][holds][req:features/mounts:R3]")
{
    Drive(home);
    auto& native = benGame.native;
    native.hidden.insert(second.actor);
    REQUIRE(benGame.game.Rides().Press(bay));
    Frame(4);
    CHECK(native.quick == 0);
    native.hidden.clear();
    native.nested = [&] { native.pending = true; };
    Frame(4);
    CHECK(native.quick == 1);
    CHECK(home.Ride().passengers.empty());
    SECTION("Completion confirms this offer once")
    {
        native.pending = false;
        Frame(6);
        CHECK(home.Ride().passengers.contains(ben));
        CHECK(native.quick == 1);
    }
    SECTION("The driver goes first")
    {
        home.Dismount();
        Frame(4);
        native.pending = false;
        Frame(6);
        CHECK(std::holds_alternative<Free>(home.HorseAt().state));
        CHECK(native.links.empty());
        CHECK(native.controllers.empty());
        CHECK(native.graphs.empty());
        Drive(benGame);
    }
}

TEST_CASE_METHOD(RideGames, "A guest joining while a passenger rides along sees both on the horse",
                 "[mounts][passengers][late-ride][join][save-sync][req:general/arriving-later:R2]")
{
    Drive(home);
    guests.push_back(&late);
    REQUIRE(host.Enter(dan, {CharacterId{883}, fourth}));
    Frame(3);
    REQUIRE(host.Saving() == SaveResult::Writing);
    host.Files({home.files.key, home.files.saved});
    Frame();
    REQUIRE(late.game.Entry().phase == EntryPhase::Transfer);
    JoinSeat(benGame);
    Frame(25);
    REQUIRE(late.game.Entry().phase == EntryPhase::Ready);
    REQUIRE(late.Ride().driver.player == ana);
    REQUIRE(late.Ride().passengers.contains(ben));
    CHECK(late.native.quick == 0);
    CHECK(late.native.starts == 0);
    REQUIRE(late.native.seated.size() == 2);
    CHECK(late.native.seated.front().link.rider == first);
    CHECK(late.native.seated.back().link.rider == second);
    CHECK(late.native.controllers.size() == 2);
    CHECK(late.native.graphs.size() == 2);
    CHECK(late.native.slots.at(bay.actor).rider == first);
    CHECK(late.playback.events.empty());
    CHECK(late.playback.restores.size() == 2);
}

// The simultaneous get-off in mount_flows.cpp, in both orders and with either guest driving.
TEST_CASE_METHOD(RideGames, "A driver and passenger dismount together and either can ride again",
                 "[mounts][passengers][ride-end][req:features/mounts:R3]")
{
    const bool firstDrives = GENERATE(false, true);
    auto& driver = firstDrives ? benGame : cyGame;
    auto& passenger = firstDrives ? cyGame : benGame;
    Drive(driver);
    JoinSeat(passenger);
    const auto ride = home.HorseAt().ride;
    driver.Dismount();
    passenger.Dismount();
    driver.game.UpdateAt(++now);
    passenger.game.UpdateAt(now);
    const bool driverFirst = GENERATE(false, true);
    Receive(driverFirst ? driver : passenger);
    Receive(driverFirst ? passenger : driver);
    Frame(8);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(std::holds_alternative<Free>(game->HorseAt().state));
        CHECK(game->HorseAt().ride != ride);
        CHECK(game->native.links.empty());
        CHECK(game->native.slots.empty());
        CHECK(game->native.controllers.empty());
        CHECK(game->native.graphs.empty());
        CHECK(game->native.steering.empty());
        REQUIRE(game->game.Movement().Current(bay.actor));
        CHECK(game->game.Movement().Current(bay.actor)->writer == ana);
    }
    Drive(passenger);
    JoinSeat(driver);
    CHECK(home.Ride().driver.player == passenger.player);
    CHECK(home.Ride().passengers.contains(driver.player));
}
