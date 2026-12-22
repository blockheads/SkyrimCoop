#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "A passenger links behind the driver and waits for both seated pose and graph tick",
                 "[mounts][passengers][replay][req:features/mounts:R2]")
{
    Drive(home);
    benGame.native.tick = 1040;
    cyGame.native.standing.insert(second.actor);
    REQUIRE(benGame.Press(bay));
    CHECK(benGame.native.quick == 0);
    benGame.Pose(900);
    Frame(8);
    REQUIRE(home.Ride().passengers.at(ben).seatTick == 1040);
    CHECK(benGame.native.quick == 1);
    CHECK(benGame.native.starts == 0);
    CHECK(home.native.quick == 0);
    CHECK(cyGame.native.quick == 0);
    CHECK(benGame.native.controllers.contains(second.actor));
    CHECK(home.native.steering.contains(first.actor));
    for (auto* game : {&home, &benGame, &cyGame})
        CHECK(game->native.slots.at(bay.actor).rider == first);
    REQUIRE(cyGame.native.links.at(second.actor).horse == bay);
    CHECK(cyGame.native.suppressed.contains(second.actor));
    CHECK_FALSE(cyGame.native.controllers.contains(second.actor));
    CHECK_FALSE(home.native.controllers.contains(second.actor));
    // The stream can set sit 3 before the reference has a native seat controller.
    CHECK(home.native.Observe(world, second, bay).sitState == 3);
    const auto cursor = benGame.playback.captured->next;
    benGame.playback.Emit(benGame.playback.local.at(second.actor), {cursor, {StepAt(1040)}});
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
                 "[mounts][passengers][ride-end][req:features/mounts:R3][req:general/same-on-every-game:R1]")
{
    Drive(benGame);
    JoinSeat(home);
    JoinSeat(cyGame);
    const auto ride = home.HorseAt().ride;
    const auto oldSeat = home.Ride().passengers.at(ana).boarding;
    const auto other = home.Ride().passengers.at(cy);
    REQUIRE(home.Ride().passengers.size() == 2);
    CHECK_FALSE(home.Press(grey));
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->native.slots.at(bay.actor).rider == second);
        CHECK(game->native.controllers.size() == 3);
        CHECK(game->native.graphs.size() == 3);
        for (const auto rider : {first, second, third})
        {
            const auto& link = game->native.links.at(rider.actor);
            CHECK(link.rider == rider);
            CHECK(link.horse == bay);
            CHECK(game->native.controllers.at(rider.actor).link == link);
            CHECK(game->native.graphs.at(rider.actor).link == link);
        }
    }
    const auto passenger = cyGame.native.links.at(first.actor);
    cyGame.native.exiting.insert(first.actor);
    const auto old = home.Dismount();
    CHECK_FALSE(home.native.slots.contains(bay.actor));
    Frame(5);
    CHECK(cyGame.native.exits == std::vector{passenger});
    CHECK_FALSE(cyGame.native.links.contains(first.actor));
    CHECK(cyGame.native.stops.empty());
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
    host.Rides().Inputs()->Detached({old});
    Frame(6);
    CHECK(home.Ride().passengers.at(ana).boarding == fresh);
    CHECK(home.native.links.at(first.actor).action == fresh);
    CHECK(benGame.native.steering.contains(second.actor));
}

TEST_CASE_METHOD(RideGames, "Driver death, loss or actual detach puts both passengers off with no takeover",
                 "[mounts][passengers][ride-end][req:features/mounts:R3][req:features/session:R4]")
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
        CHECK(game->native.steering.empty());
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
    cyGame.game.Actors().Changed({old.nodes.rider, old.nodes.rider});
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
    REQUIRE(benGame.Press(bay));
    Frame(4);
    CHECK(native.quick == 0);
    native.hidden.clear();
    native.nested = [&] { native.pending = true; };
    Frame(4);
    CHECK(native.quick == 1);
    CHECK(home.Ride().passengers.empty());
    SECTION("Completion confirms this offer once")
    {
        now += 5000;
        Frame(2);
        CHECK(home.Ride().passengers.empty());
        CHECK(native.quick == 1);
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
    const bool seatedAtSave = GENERATE(true, false);
    if (seatedAtSave)
        JoinSeat(benGame);
    guests.push_back(&late);
    REQUIRE(host.Enter(dan, {CharacterId{883}, fourth}));
    Frame(3);
    REQUIRE(home.files.key == late.game.Entry().key);
    host.Files({home.files.key, home.files.saved});
    Frame();
    REQUIRE(late.game.Entry().phase == EntryPhase::Transfer);
    if (!seatedAtSave)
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

TEST_CASE_METHOD(RideGames, "A stale passenger press after driver detach leaves the guest free to drive",
                 "[mounts][passengers][req:features/mounts:R2]")
{
    Drive(home);
    REQUIRE(benGame.Press(bay));
    // The guest saw the old driver. Process the detach before delivering its request.
    home.Dismount();
    host.UpdateAt(now++);
    Frame(8);
    CHECK(benGame.native.quick == 0);
    CHECK(benGame.native.links.empty());
    CHECK(benGame.native.controllers.empty());
    CHECK(benGame.native.slots.empty());
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    Drive(benGame);
}

TEST_CASE_METHOD(RideGames, "A passenger standing on the saddle slides off without pushing the driver's horse",
                 "[mounts][passengers][slide][req:features/mounts:R3][req:general/close-enough:R2]")
{
    Drive(home);
    JoinSeat(benGame);
    auto& rider = benGame.playback.player.emplace(Location{hall, 10, 0, -18});
    Frame(200);
    // M3 in Riverwood. The passenger's controller still reports ground while sliding down
    // the horse's flank. A colliding copy climbs up the other game's horse instead.
    home.playback.floor[second.actor] = 9;
    benGame.Dismount();
    for (int i = 0; i < 8; ++i)
    {
        Frame();
        if (!home.native.links.contains(second.actor))
            REQUIRE_FALSE(home.playback.positions.at(second.actor).collides);
    }
    for (int step = 0; step < 20; ++step)
    {
        rider.x += 0.8f;
        rider.z -= 1;
        Frame(20);
    }
    REQUIRE(home.Ride().passengers.empty());
    REQUIRE(home.native.steering.contains(first.actor));
    REQUIRE(rider.collides);
    for (const auto* viewer : {&home, &cyGame})
    {
        const auto& copy = viewer->playback.positions.at(second.actor);
        CHECK_FALSE(viewer->playback.targets.contains(second.actor));
        CHECK_FALSE(copy.collides);
        CHECK(copy.z < -18);
        CHECK(copy.z >= rider.z);
    }
    rider.grounded = false;
    rider.z -= 46;
    Frame(125);
    CHECK_FALSE(home.playback.positions.at(second.actor).collides);
    home.playback.floor.erase(second.actor);
    rider.grounded = true;
    rider.z = -135;
    Frame(250);
    for (const auto* viewer : {&home, &cyGame})
    {
        CHECK(viewer->playback.targets.contains(second.actor));
        CHECK(viewer->playback.positions.at(second.actor) == rider);
    }
}

TEST_CASE_METHOD(RideGames, "A passenger lands inside the horse without shoving it on the watching games",
                 "[mounts][passengers][slide][req:features/mounts:R3][req:general/close-enough:R2]")
{
    Drive(home);
    JoinSeat(benGame);
    auto& rider = benGame.playback.player.emplace(Location{hall, 5, 0, 130});
    Frame(200);
    SECTION("The guest gets off alone")
    {
        benGame.Dismount();
    }
    SECTION("The driver leaves with the passenger aboard")
    {
        home.Dismount();
    }
    SECTION("Skyrim already detached the copy when the host sees the ride end")
    {
        benGame.Dismount();
        Submit(benGame);
        (void)home.native.Remove(second.actor);
    }
    SECTION("Skyrim enters the exit pose before the ride ends")
    {
        home.native.exiting.insert(second.actor);
        Frame();
        home.native.exiting.clear();
        benGame.Dismount();
    }
    rider.grounded = false;
    Frame(250);
    // M3 and M7 in Riverwood. The landing is 128 units below the saddle but only 21 across.
    rider = {hall, 5, -21, 2};
    for (auto* viewer : {&home, &cyGame})
        viewer->playback.ExitClipEnds(second.actor);
    Frame(250);
    for (auto* viewer : {&home, &cyGame})
    {
        REQUIRE_FALSE(viewer->native.links.contains(second.actor));
        const auto& copy = viewer->playback.positions.at(second.actor);
        REQUIRE(copy == rider);
        REQUIRE(copy.collides);
        CHECK_FALSE(viewer->native.PushesHorse(second, bay, {hall, 5}));
        CHECK_FALSE(viewer->native.PushesHorse(second, bay, {hall, 85}));
        CHECK(viewer->native.PushesHorse(second, bay, {hall, 5}));
    }
}

TEST_CASE_METHOD(RideGames, "The driver gets off without standing the passengers up on the saddle",
                 "[mounts][passengers][slide][req:features/mounts:R3][req:general/close-enough:R2]")
{
    Drive(benGame);
    JoinSeat(home);
    JoinSeat(cyGame);
    for (auto* game : {&home, &cyGame})
        game->playback.player.emplace(Location{hall, 5, 0, 130});
    benGame.Dismount();
    Frame(8);
    for (auto* game : {&home, &cyGame})
    {
        CHECK(std::holds_alternative<Free>(game->HorseAt().state));
        CHECK(game->native.links.empty());
        CHECK(game->native.graphs.empty());
        CHECK(game->native.controllers.empty());
        CHECK(game->native.defaultPoses.empty());
        // The controller still reports support at the start of the slide.
        game->playback.player->z -= 10;
    }
    now += 200;
    Frame();
    for (auto* game : {&home, &cyGame})
    {
        CHECK(game->native.defaultPoses.empty());
        game->playback.player->grounded = false;
        game->playback.player->z -= 64;
        game->native.standing.insert(game->body.actor); // JumpFall leaves the riding pose.
    }
    Frame();
    now += 1200;
    Frame();
    CHECK(home.native.defaultPoses.empty());
    CHECK(cyGame.native.defaultPoses.empty());
}

TEST_CASE_METHOD(RideGames, "A passenger put off onto high ground regains collision even without a fall",
                 "[mounts][passengers][slide][req:features/mounts:R3]")
{
    Drive(benGame);
    JoinSeat(home);
    auto& rider = home.playback.player.emplace(Location{hall, 10, 0, 120});
    Frame(200);
    benGame.Dismount();
    Frame(10);
    REQUIRE_FALSE(home.native.links.contains(first.actor));
    CHECK(home.native.defaultPoses.empty());
    rider.x += 22;
    Frame(200);
    CHECK_FALSE(cyGame.playback.positions.at(first.actor).collides);
    now += 2500;
    Frame(250);
    CHECK(home.native.defaultPoses == std::vector{first});
    for (const auto* viewer : {&benGame, &cyGame})
    {
        CHECK(viewer->playback.targets.contains(first.actor));
        CHECK(viewer->playback.positions.at(first.actor) == rider);
    }
}

TEST_CASE_METHOD(RideGames, "A passenger that gets off by its own key stands up even without a fall",
                 "[mounts][passengers][slide][req:features/mounts:R3]")
{
    Drive(home);
    JoinSeat(benGame);
    benGame.playback.player.emplace(Location{hall, 10, 0, 120});
    // Skyrim finishes a passenger's dismount at once, with no exit clip (39670). Only JumpFall ends the riding pose.
    benGame.Dismount();
    Frame(10);
    REQUIRE_FALSE(benGame.native.links.contains(second.actor));
    CHECK(benGame.native.defaultPoses.empty());
    // Its own capsule would rest on the horse's back, and on the driver still seated there. It drops through this
    // horse and its riders until it is clear.
    CHECK_FALSE(benGame.native.PushesHorse(second, bay, {hall, 12}));
    CHECK_FALSE(benGame.native.RestsOnSeatedRider(second, bay, {hall, 12}));
    SECTION("It stepped clear, and the horse and its rider are solid again")
    {
        CHECK_FALSE(benGame.native.PushesHorse(second, bay, {hall, 90}));
        CHECK(benGame.native.PushesHorse(second, bay, {hall, 12}));
        CHECK(benGame.native.RestsOnSeatedRider(second, bay, {hall, 12}));
    }
    SECTION("It is still sliding down from its seat, its controller on the driver's legs")
    {
        // native-mounted-join 20261220-141431: 46 units down after 1.3 s, stood up there 39 units over its seat.
        auto& rider = *benGame.playback.player;
        for (int i = 0; i < 13; ++i)
        {
            now += 100;
            rider.z -= 3.5f;
            Frame();
        }
        CHECK(benGame.native.defaultPoses.empty());
        for (int i = 0; i < 14; ++i)
        {
            now += 100;
            rider.z -= 3.5f;
            Frame();
        }
        CHECK(benGame.native.defaultPoses == std::vector{second});
    }
    SECTION("The ground took it without a fall")
    {
        now += 1200;
        Frame(10);
        CHECK(benGame.native.defaultPoses == std::vector{second});
    }
    SECTION("The fall already stood it up")
    {
        benGame.native.standing.insert(second.actor);
        now += 1200;
        Frame(10);
        CHECK(benGame.native.defaultPoses.empty());
    }
    CHECK(home.Ride().driver.player == ana);
    CHECK(home.native.defaultPoses.empty());
}

TEST_CASE_METHOD(RideGames, "The unseated player can land late, lose the horse or start a new ride",
                 "[mounts][passengers][slide][req:features/mounts:R3]")
{
    Drive(benGame);
    JoinSeat(home);
    auto& rider = home.playback.player.emplace(Location{hall, 5, 0, 130});
    benGame.Dismount();
    Frame(8);
    REQUIRE_FALSE(home.native.links.contains(first.actor));
    REQUIRE(home.native.defaultPoses.empty());
    std::vector expected{first};
    SECTION("Still in the air after a second")
    {
        rider.grounded = false;
        now += 1200;
        Frame();
        CHECK(home.native.defaultPoses.empty());
        rider.grounded = true;
    }
    SECTION("The horse leaves the player's game")
    {
        home.native.hidden.insert(bay.actor);
    }
    SECTION("The player lands in water")
    {
        rider.grounded = false;
        home.native.swimming = true;
        const auto collide = [&](const RiderGame& aViewer) { return aViewer.playback.positions.at(first.actor).collides; };
        for (auto* viewer : {&benGame, &cyGame})
            viewer->playback.ExitClipEnds(first.actor);
        Frame(2);
        // Coming off the horse's back, the copies touch nothing. No step turns a swimmer's capsule on again (37507).
        CHECK_FALSE(collide(benGame));
        CHECK_FALSE(collide(cyGame));
        now += 2000;
        for (int i = 0; i < 20; ++i)
        {
            now += 15;
            Frame();
        }
        CHECK(collide(benGame));
        CHECK(collide(cyGame));
    }
    SECTION("Another graph has replaced the original")
    {
        ++home.playback.local.at(first.actor).graph;
        expected.clear();
    }
    SECTION("The passenger is already driving the next ride")
    {
        Drive(home);
        expected.clear();
    }
    now += 1250;
    Frame(3);
    CHECK(home.native.defaultPoses == expected);
}

TEST_CASE_METHOD(RideGames, "The horse finishes the driver's exit before releasing the player on its back",
                 "[mounts][passengers][slide][contact][req:features/mounts:R3][req:general/close-enough:R2]")
{
    Drive(benGame);
    JoinSeat(home);
    const auto passenger = home.native.links.at(first.actor);
    // Riverwood M7. The host hears about the free horse before the driver's exit finishes here.
    // The transition flag is clear, but the horse's capsule is still off for another 77 ms.
    home.native.horseCollides = false;
    benGame.Dismount();
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    REQUIRE(home.native.links.contains(first.actor));
    CHECK(home.native.controllers.contains(first.actor));
    CHECK(home.native.exits.empty());
    SECTION("The driver finishes normally")
    {
        home.native.tick += 77;
        home.native.horseCollides = true;
    }
    SECTION("A reader holds the saddle past the deadline")
    {
        home.native.reading = home.native.controllers.at(first.actor);
        home.native.tick += 3100;
        Frame(2);
        REQUIRE(home.native.exits.empty());
        REQUIRE(home.native.links.contains(first.actor));
        home.native.reading.reset();
    }
    Frame(3);
    CHECK(home.native.exits == std::vector{passenger});
    CHECK_FALSE(home.native.controllers.contains(first.actor));
    CHECK(home.native.defaultPoses.empty());
}

TEST_CASE_METHOD(RideGames, "A passenger waits for the driver's dismount flag and can outlast a stuck flag",
                 "[mounts][passengers][slide][req:features/mounts:R3]")
{
    Drive(benGame);
    JoinSeat(home);
    const auto passenger = home.native.links.at(first.actor);
    home.native.horseChanging = true;
    benGame.Dismount();
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    REQUIRE(home.native.links.at(first.actor) == passenger);
    REQUIRE(home.native.controllers.contains(first.actor));
    CHECK(home.native.defaultPoses.empty());
    SECTION("The driver finishes")
    {
        home.native.horseChanging = false;
        Frame(3);
        CHECK(home.native.exits == std::vector{passenger});
        CHECK(home.native.defaultPoses.empty());
    }
    SECTION("The flag never clears")
    {
        home.native.tick += 3100;
        Frame(3);
        CHECK(home.native.defaultPoses == std::vector{first});
    }
    CHECK(home.native.links.empty());
    CHECK(home.native.controllers.empty());
    CHECK(home.native.graphs.empty());
}

TEST_CASE_METHOD(RideGames, "A seat overrides passenger movement only until detach, even without an exit clip",
                 "[mounts][passengers][ride-end][req:features/mounts:R2][req:features/mounts:R3]")
{
    Drive(home);
    JoinSeat(benGame);
    const auto ride = home.HorseAt().ride;
    const auto driver = home.native.links.at(first.actor);
    const auto link = home.native.links.at(second.actor);
    REQUIRE(home.native.controllers.contains(second.actor));
    home.playback.positions[second.actor] = {hall, 51};
    benGame.game.Movement().Change({MotionChange::Start, {second, {}, 1000, {hall, 211}}});
    Frame(6);
    REQUIRE(host.Movement().Current(second.actor));
    CHECK(host.Movement().Current(second.actor)->latest.place.x == 211);
    CHECK(home.playback.positions.at(second.actor).x == 51);
    CHECK_FALSE(home.playback.targets.contains(second.actor));
    CHECK(home.native.steering.contains(first.actor));
    SECTION("The passenger gets off")
    {
        benGame.Dismount();
        Frame(8);
        for (auto* game : {&home, &benGame, &cyGame})
        {
            CHECK(game->HorseAt().ride == ride);
            CHECK(game->Ride().passengers.empty());
            CHECK(game->native.slots.at(bay.actor).rider == first);
            CHECK_FALSE(game->native.links.contains(second.actor));
            CHECK_FALSE(game->native.controllers.contains(second.actor));
            CHECK_FALSE(game->native.graphs.contains(second.actor));
        }
        CHECK(home.native.links.at(first.actor) == driver);
        CHECK(home.native.steering.contains(first.actor));
        CHECK(home.native.stops == std::vector{link});
        CHECK(home.playback.positions.at(second.actor).x == 211);
        JoinSeat(benGame);
    }
    SECTION("The driver gets off")
    {
        home.Dismount();
        Frame(8);
        for (auto* game : {&home, &benGame, &cyGame})
        {
            CHECK(std::holds_alternative<Free>(game->HorseAt().state));
            CHECK(game->native.slots.empty());
            CHECK(game->native.links.empty());
            CHECK(game->native.controllers.empty());
            CHECK(game->native.graphs.empty());
            REQUIRE(game->game.Movement().Current(bay.actor));
            CHECK(game->game.Movement().Current(bay.actor)->writer == ana);
        }
        Drive(benGame);
    }
}

TEST_CASE_METHOD(RideGames, "A late guest finds a guest driver already in the saddle",
                 "[mounts][late-ride][join][save-sync][req:general/arriving-later:R2]")
{
    Drive(benGame);
    guests.push_back(&late);
    REQUIRE(host.Enter(dan, {CharacterId{883}, fourth}));
    Frame(3);
    REQUIRE(home.files.key == late.game.Entry().key);
    host.Files({home.files.key, home.files.saved});
    Frame(28);
    REQUIRE(late.game.Entry().phase == EntryPhase::Ready);
    CHECK(late.Ride().driver.player == ben);
    CHECK(late.native.starts == 0);
    CHECK(late.native.quick == 0);
    CHECK(late.playback.events.empty());
    REQUIRE(late.native.seated.size() == 1);
    CHECK(late.native.seated.front().link.rider == second);
    CHECK(late.native.slots.at(bay.actor).rider == second);
    CHECK(late.native.controllers.contains(second.actor));
    CHECK(late.native.graphs.contains(second.actor));
    REQUIRE(late.game.Movement().Current(bay.actor));
    CHECK(late.game.Movement().Current(bay.actor)->writer == ben);
}

TEST_CASE_METHOD(RideGames, "A dead horse releases both riders without handing the reins to the passenger",
                 "[mounts][passengers][ride-end][req:features/mounts:R3]")
{
    Drive(benGame);
    JoinSeat(home);
    auto dead = Dressed(bay);
    dead.state.dead = true;
    dead.state.health.current = 0;
    host.Actors().Report(dead);
    Frame(10);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK_FALSE(game->game.Rides().Current(bay.actor));
        CHECK_FALSE(game->game.Rides().Inputs()->Driving(world));
        CHECK_FALSE(game->Press(bay));
        CHECK(game->native.links.empty());
        CHECK(game->native.slots.empty());
        CHECK(game->native.controllers.empty());
        CHECK(game->native.graphs.empty());
    }
    REQUIRE(home.Press(grey));
    Frame(8);
    CHECK(home.Ride(grey).driver.player == ana);
}
