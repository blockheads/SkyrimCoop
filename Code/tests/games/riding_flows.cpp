#include <fake/RideGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "A 37905 callback posts the actual start once without repeating it on approval",
                 "[mounts][one-rider][req:general/own-game-first:R1][req:features/mounts:E8]")
{
    const auto input = benGame.game.Rides().Inputs();
    CHECK_FALSE(input->Begin(WorldId{24}, second, bay));
    CHECK_FALSE(input->Begin(world, first, bay));
    const auto denied = input->Begin(world, second, bay);
    REQUIRE(denied);
    input->Started(world, *denied, false, {});
    const auto press = input->Begin(world, second, bay);
    REQUIRE(press);
    CHECK_FALSE(input->Begin(world, second, grey));
    CHECK(input->Driving(world) == bay);
    auto& native = benGame.native;
    native.startReturn = GENERATE(false, true);
    const auto started = native.Start(*press);
    const auto link = native.links.at(second.actor);
    input->Started(world, *press, started, link);
    input->Started(world, *press, started, link);
    CHECK_FALSE(input->Begin(world, second, grey));
    CHECK(native.starts == 1);
    CHECK(native.steering.contains(second.actor));
    CHECK(std::holds_alternative<Free>(home.HorseAt().state));
    benGame.Pose();
    Frame(10);
    REQUIRE(home.Ride().driver.press == press->number);
    CHECK(benGame.game.Rides().Driving() == bay);
    CHECK(native.starts == 1);
    CHECK(native.links.at(second.actor) == link);
    input->Detached({native.Remove(second.actor)});
    Frame(6);
    CHECK_FALSE(input->Driving(world));
    CHECK(std::holds_alternative<Free>(home.HorseAt().state));
}

TEST_CASE_METHOD(RideGames, "A delayed 41540 attachment continues the original approach after the grant",
                 "[mounts][one-rider][req:features/mounts:E8]")
{
    const auto input = benGame.game.Rides().Inputs();
    auto& native = benGame.native;
    const auto press = input->Begin(world, second, bay);
    REQUIRE(press);
    native.attachStart = false;
    native.gettingOnOff = true;
    input->Started(world, *press, native.Start(*press), {});
    Frame(6);
    REQUIRE(std::holds_alternative<Starting>(home.HorseAt().state));
    CHECK_FALSE(input->Begin(world, second, bay));
    native.FinishApproach(*press);
    native.gettingOnOff = false;
    benGame.Pose();
    Frame(8);
    CHECK(home.Ride().driver.press == press->number);
    CHECK_FALSE(input->Begin(world, second, grey));
    CHECK(native.starts == 1);
    CHECK(native.attaches == 1);
}

TEST_CASE_METHOD(RideGames, "Ride text is a query and only activation on the observed driver asks for a seat",
                 "[mounts][passengers][req:features/mounts:R2][req:features/mounts:E1]")
{
    const auto input = benGame.game.Rides().Inputs();
    CHECK_FALSE(input->Board(world, bay, first, false));
    Drive(home);
    CHECK_FALSE(input->Board(world, bay, third, true));
    CHECK_FALSE(input->Board(WorldId{12}, bay, first, true));
    CHECK(input->Board(world, bay, first, false));
    Frame(5);
    CHECK(benGame.native.quick == 0);
    CHECK(input->Board(world, bay, first, true));
    CHECK_FALSE(input->Board(world, bay, first, true));
    benGame.Pose();
    Frame(10);
    CHECK(benGame.native.starts == 0);
    CHECK(benGame.native.quick == 1);
    CHECK(home.Ride().passengers.contains(ben));
    CHECK_FALSE(input->Board(world, bay, first, false));
}

TEST_CASE_METHOD(RideGames, "A ride the engine refuses reserves no horse",
                 "[mounts][one-rider][req:features/mounts:R3]")
{
    const auto free = home.HorseAt().ride;
    home.native.startReturn = home.native.attachStart = false;
    CHECK_FALSE(home.Press(bay));
    CHECK(home.native.links.empty());
    auto& local = benGame.native;
    local.startReturn = false;
    local.attachStart = false;
    CHECK_FALSE(benGame.Press(bay));
    Frame(3);
    CHECK(home.HorseAt().ride == free);
    local.attachStart = true;
    REQUIRE(benGame.Press(bay));
    CHECK(local.links.at(second.actor).horse == bay);
    CHECK(local.starts == 2);
    CHECK(std::holds_alternative<Free>(home.HorseAt().state));
    Submit(benGame);
    Frame();
    CHECK(std::holds_alternative<Starting>(benGame.HorseAt().state));
    Frame(6);
    CHECK(home.Ride().driver.player == ben);
    CHECK(home.native.links.at(second.actor).horse == bay);
    CHECK(benGame.native.starts == 2);
}

TEST_CASE_METHOD(RideGames, "A refused get-on whose horse half is gone is ended by hand, then its player gets off",
                 "[mounts][holds][one-rider][req:features/mounts:E8]")
{
    const auto& lost = benGame.native;
    const bool hostFirst = GENERATE(true, false);
    REQUIRE(benGame.Press(bay));
    if (!hostFirst)
        Submit(benGame);
    REQUIRE(home.Press(bay));
    auto& loser = hostFirst ? benGame : home;
    auto& winner = hostFirst ? home : benGame;
    winner.Pose();
    const auto original = loser.native.links.at(loser.body.actor);
    loser.native.gettingOnOff = true;
    loser.native.riderPairClip = true;
    loser.native.slots.clear();
    Frame(8);
    REQUIRE(winner.Ride().driver.player == winner.player);
    CHECK(loser.game.Rides().Inputs()->Driving(world) == bay);
    CHECK(loser.native.pairs.empty());
    CHECK(loser.native.stops.empty());
    CHECK_FALSE(loser.native.steering.contains(loser.body.actor));
    loser.native.gettingOnOff = false;
    Frame(3);
    CHECK(loser.native.pairs == std::vector{original});
    CHECK(loser.native.stops.empty());
    CHECK_FALSE(loser.native.steering.contains(loser.body.actor));
    CHECK_FALSE(loser.native.links.contains(winner.body.actor));
    loser.native.riderPairClip = false;
    Frame(5);
    CHECK(loser.native.stops == std::vector{original});
    CHECK_FALSE(loser.game.Rides().Inputs()->Driving(world) == bay);
    CHECK(loser.native.slots.at(bay.actor).rider == winner.body);
    CHECK(loser.native.controllers.contains(winner.body.actor));
    CHECK(loser.native.graphs.contains(winner.body.actor));
    CHECK(lost.starts == 1);
}

TEST_CASE_METHOD(RideGames, "A ride let go before the host's answer gives its horse back once the grant comes",
                 "[mounts][holds][req:features/mounts:R3]")
{
    const auto free = home.HorseAt().ride;
    REQUIRE(benGame.Press(bay));
    benGame.Dismount();
    Frame(8);
    CHECK(std::holds_alternative<Free>(home.HorseAt().state));
    CHECK(home.HorseAt().ride != free);
    CHECK(benGame.native.links.empty());
    CHECK(benGame.native.controllers.empty());
    CHECK(benGame.native.graphs.empty());
    CHECK(home.native.links.empty());
    CHECK_FALSE(benGame.game.Rides().Driving());
    Drive(benGame);
}

TEST_CASE_METHOD(RideGames, "A seat granted after the player took a horse of its own is given back",
                 "[mounts][passengers][req:features/mounts:R2]")
{
    Drive(home);
    const bool loses = GENERATE(true, false);
    REQUIRE(benGame.Press(bay));
    Submit(benGame);
    host.UpdateAt(0);
    CHECK(benGame.native.quick == 0);
    if (loses)
    {
        REQUIRE(host.Rides().Current(grey.actor));
        REQUIRE(cyGame.Press(grey));
        Submit(cyGame);
    }
    REQUIRE(benGame.Press(grey));
    Frame(9);
    CHECK(benGame.native.quick == 0);
    CHECK(home.Ride().passengers.empty());
    CHECK(home.Ride(grey).driver.player == (loses ? cy : ben));
    CHECK(benGame.native.links.contains(second.actor) == !loses);
    if (!loses)
        CHECK(benGame.native.links.at(second.actor).horse == grey);
}

TEST_CASE_METHOD(RideGames, "A board failure after attachment retires only the matching partial link",
                 "[mounts][passengers][holds][req:features/mounts:R2]")
{
    Drive(home);
    auto& native = benGame.native;
    const bool retry = GENERATE(true, false);
    SECTION("Quick seat refuses after linking")
    {
        native.quickReturn = false;
    }
    SECTION("Only the graph was installed")
    {
        native.controller = false;
    }
    SECTION("Only the controller was installed")
    {
        native.graph = false;
    }
    SECTION("The original call reenters detach")
    {
        native.nested = [&] {
            benGame.Dismount();
            benGame.game.UpdateAt(0);
        };
    }
    REQUIRE(benGame.Press(bay));
    CHECK(native.quick == 0);
    Frame(9);
    CHECK(native.quick == 1);
    CHECK_FALSE(native.links.contains(second.actor));
    CHECK_FALSE(native.controllers.contains(second.actor));
    CHECK_FALSE(native.graphs.contains(second.actor));
    CHECK(native.slots.at(bay.actor).rider == first);
    CHECK(home.Ride().passengers.empty());
    native.quickReturn = native.controller = native.graph = true;
    if (retry)
        JoinSeat(benGame);
    home.Dismount();
    Frame(8);
    CHECK(native.slots.empty());
    CHECK(native.links.empty());
    CHECK(std::holds_alternative<Free>(home.HorseAt().state));
}

TEST_CASE_METHOD(RideGames, "A horse left behind at an outdoor border is brought over it with its rider",
                 "[mounts][movement][req:features/mounts:R1][req:general/same-on-every-game:R4]")
{
    constexpr SubjectId kWest{(1ull << 32) | 5}, kEast{(1ull << 32) | 6};
    Drive(benGame);
    auto sample = benGame.game.Movement().Current(bay.actor)->latest;
    sample.place.cell = kWest;
    sample.place.x = 4096 - kPlaceDistance;
    sample.tick = 940;
    benGame.game.Movement().Change({MotionChange::Teleport, sample});
    Frame(4);
    REQUIRE(home.playback.positions.at(bay.actor).cell == kWest);
    benGame.Pose(960);
    Frame(4);
    REQUIRE(home.native.links.contains(second.actor));
    sample = benGame.game.Movement().Current(bay.actor)->latest;
    home.native.unhorsed.clear();
    // The host's game stood still while the next cells loaded.
    sample.place.cell = kEast;
    sample.place.x += 8 * kPlaceDistance;
    sample.tick = now;
    benGame.game.Movement().Report({sample, {}});
    Frame(4);
    CHECK(home.playback.positions.at(bay.actor).cell == kEast);
    CHECK(home.native.unhorsed.empty());
}

TEST_CASE_METHOD(RideGames, "Only the driver's writer moves the horse across a border and returns its final rest",
                 "[mounts][ride-end][hand-back][req:features/mounts:R1][req:general/same-on-every-game:R4]")
{
    auto& owner = GENERATE(true, false) ? home : benGame;
    Drive(owner);
    const auto* track = owner.game.Movement().Current(bay.actor);
    REQUIRE(track);
    REQUIRE(track->writer == owner.player);
    REQUIRE(track->driver == owner.body);
    auto sample = track->latest;
    sample.tick = 940;
    sample.place.x = 71;
    sample.place.cell = SubjectId{942};
    owner.game.Movement().Change({MotionChange::Teleport, sample});
    Frame(4);
    sample = owner.game.Movement().Current(bay.actor)->latest;
    REQUIRE(sample.place.x == 71);
    REQUIRE(sample.place.cell == SubjectId{942});
    for (auto* game : {&home, &benGame, &cyGame})
    {
        const auto* crossing = game->game.Movement().Current(bay.actor);
        REQUIRE(crossing);
        CHECK(crossing->writer == owner.player);
        CHECK(crossing->driver == owner.body);
        CHECK(crossing->latest.place == sample.place);
        if (game != &owner)
            CHECK(game->playback.positions.at(bay.actor) == sample.place);
    }
    auto delayed = sample;
    delayed.place.x = 166;
    delayed.tick = 1110;
    sample.tick = 1000;
    sample.place.x = 80;
    owner.Dismount(sample);
    Frame(5);
    owner.game.Movement().Report({delayed, {}});
    Frame(4);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        const auto* rest = game->game.Movement().Current(bay.actor);
        REQUIRE(rest);
        CHECK(rest->writer == ana);
        CHECK(rest->driver == ActorLife{});
        CHECK(rest->resting);
        CHECK(rest->latest.place.cell == SubjectId{942});
        CHECK(rest->latest.place.x == 80);
        CHECK(rest->latest.action != sample.action);
        CHECK(std::holds_alternative<Free>(game->HorseAt().state));
    }
}

TEST_CASE_METHOD(RideGames, "The host's unloaded horse comes to where its guest rode it",
                 "[mounts][travel][hand-back][req:features/mounts:R4][req:general/same-on-every-game:R4]")
{
    Drive(benGame);
    const auto loaded = home.playback.local.at(bay.actor);
    // The host left its stable too. Without a model the horse has no graph and no registration.
    const ActorKey bare{world, bay, loaded.form};
    home.playback.local.at(bay.actor) = bare;
    auto sample = benGame.game.Movement().Current(bay.actor)->latest;
    sample.tick = 940;
    sample.place = {SubjectId{942}, 71, 12};
    benGame.game.Movement().Change({MotionChange::Teleport, sample});
    Frame(4);
    sample = benGame.game.Movement().Current(bay.actor)->latest;
    REQUIRE(sample.place.cell == SubjectId{942});
    sample.tick = 1000;
    benGame.Dismount(sample);
    Frame(5);
    REQUIRE(host.Movement().Current(bay.actor)->writer == ana);
    CHECK(home.playback.positions.at(bay.actor) == sample.place);
    home.playback.local.at(bay.actor) = loaded;
    Frame(3);
    // Until the horse stands there the host reports none of its movement.
    CHECK(host.Movement().Positioned(loaded));
}

TEST_CASE_METHOD(RideGames, "A fresh get-on in the detach frame still releases the previous horse",
                 "[mounts][ride-end][riders][req:features/mounts:E2]")
{
    Drive(benGame);
    const auto old = benGame.native.Remove(second.actor);
    if (GENERATE(true, false))
        benGame.game.BetweenFrames();
    benGame.game.Rides().Inputs()->Detached({old});
    REQUIRE(benGame.Press(grey));
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    REQUIRE(home.Ride(grey).driver.player == ben);
    benGame.game.Rides().Inputs()->Detached({old});
    Frame(4);
    CHECK(home.Ride(grey).driver.player == ben);
    CHECK(host.Movement().Current(bay.actor)->writer == ana);
    CHECK(host.Movement().Current(grey.actor)->writer == ben);
}

TEST_CASE_METHOD(RideGames, "No boarding a horse an NPC rides", "[mounts][passengers][req:features/mounts:R2]")
{
    host.Actors().Report(Dressed(guard));
    host.Rides().Report({bay, guard, {hall}, 900});
    Frame(5);
    const auto npc = home.HorseAt().ride;
    for (auto* guest : {&benGame, &cyGame})
    {
        CHECK(std::holds_alternative<NpcRide>(guest->HorseAt().state));
        CHECK_FALSE(guest->Press(bay));
        CHECK(guest->native.links.at(guard.actor).horse == bay);
    }
    host.Rides().Report({bay, {}, {hall}, 950});
    Frame(3);
    CHECK(home.HorseAt().ride != npc);
    for (const auto* guest : {&benGame, &cyGame})
        CHECK_FALSE(guest->native.links.contains(guard.actor));
    Drive(benGame);
}

// Carry forward the two-guest race and repeated handoff in the pre-rewrite mount_flows.cpp.
TEST_CASE_METHOD(RideGames, "Two guests start on a free horse and only the first arrival keeps driving",
                 "[mounts][one-rider][req:features/mounts:R3][req:general/own-game-first:R4]")
{
    const bool benFirst = GENERATE(true, false);
    auto& winner = benFirst ? benGame : cyGame;
    auto& loser = benFirst ? cyGame : benGame;
    REQUIRE(loser.Press(bay));
    REQUIRE(winner.Press(bay));
    loser.Pose();
    winner.Pose();
    REQUIRE(loser.native.links.contains(loser.body.actor));
    REQUIRE(winner.native.links.contains(winner.body.actor));
    Submit(winner);
    Submit(loser);
    Frame(10);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->Ride().driver.player == winner.player);
        CHECK(game->Ride().passengers.empty());
        CHECK(game->native.slots.at(bay.actor).rider == winner.body);
        CHECK_FALSE(game->native.links.contains(loser.body.actor));
        CHECK_FALSE(game->native.controllers.contains(loser.body.actor));
        CHECK_FALSE(game->native.graphs.contains(loser.body.actor));
        REQUIRE(game->game.Movement().Current(bay.actor));
        CHECK(game->game.Movement().Current(bay.actor)->writer == winner.player);
    }
    CHECK(winner.native.steering.contains(winner.body.actor));
    CHECK_FALSE(loser.native.steering.contains(loser.body.actor));
    CHECK(loser.native.stops.size() == 1);
    REQUIRE(loser.Press(grey));
    loser.Pose();
    Frame(8);
    CHECK(home.Ride(grey).driver.player == loser.player);
    CHECK(home.Ride().driver.player == winner.player);
}

TEST_CASE_METHOD(RideGames, "The same horse passes from the host to a guest and back without a stale detach",
                 "[mounts][riders][hand-back][req:features/mounts:R1]")
{
    Drive(home);
    const auto firstRide = home.HorseAt().ride;
    for (auto* guest : {&benGame, &cyGame})
    {
        REQUIRE(guest->native.links.at(first.actor).horse == bay);
        CHECK(guest->native.controllers.contains(first.actor));
        CHECK(guest->native.graphs.contains(first.actor));
        CHECK(guest->native.starts == 0);
    }
    const auto old = home.Dismount();
    Frame(6);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        REQUIRE(std::holds_alternative<Free>(game->HorseAt().state));
        CHECK(game->native.links.empty());
        CHECK(game->native.controllers.empty());
        REQUIRE(game->game.Movement().Current(bay.actor));
        CHECK(game->game.Movement().Current(bay.actor)->writer == ana);
    }
    Drive(benGame);
    REQUIRE(home.HorseAt().ride != firstRide);
    REQUIRE(home.native.links.at(second.actor).horse == bay);
    const auto copy = home.native.links.at(second.actor);
    CHECK(benGame.native.steering.contains(second.actor));
    const auto other = benGame.Dismount();
    Frame(6);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    CHECK(home.native.horsePairs == std::vector{copy});
    Drive(home);
    const auto lastRide = home.HorseAt().ride;
    CHECK(lastRide != firstRide);
    host.Rides().Inputs()->Detached({old});
    benGame.game.Rides().Inputs()->Detached({other});
    Frame(6);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->HorseAt().ride == lastRide);
        CHECK(game->Ride().driver.player == ana);
        CHECK(game->native.slots.at(bay.actor).rider == first);
        CHECK_FALSE(game->native.links.contains(second.actor));
        REQUIRE(game->game.Movement().Current(bay.actor));
        CHECK(game->game.Movement().Current(bay.actor)->writer == ana);
    }
    CHECK(home.native.starts == 2);
    CHECK(benGame.native.starts == 1);
    CHECK(home.native.steering.contains(first.actor));
}

TEST_CASE_METHOD(RideGames, "The same rider cannot restart a horse before its handback",
                 "[mounts][ride-end][req:features/mounts:R3]")
{
    Drive(benGame);
    const auto ride = home.HorseAt().ride;
    const auto old = benGame.Dismount();
    CHECK_FALSE(benGame.game.Rides().Inputs()->Begin(world, second, bay));
    CHECK_FALSE(benGame.Press(bay));
    CHECK(benGame.native.starts == 1);
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    CHECK_FALSE(benGame.game.Rides().Driving());
    Drive(benGame);
    benGame.game.Rides().Inputs()->Detached({old});
    Frame(5);
    CHECK(home.HorseAt().ride != ride);
    CHECK(home.Ride().driver.player == ben);
    CHECK(benGame.native.starts == 2);
}

TEST_CASE_METHOD(RideGames, "A driver's incomplete native seat gives the horse back and permits a clean retry",
                 "[mounts][holds][req:features/mounts:R3]")
{
    auto& native = benGame.native;
    native.controller = false;
    REQUIRE(benGame.Press(bay));
    REQUIRE(native.links.contains(second.actor));
    Frame(10);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    CHECK_FALSE(benGame.game.Rides().Driving());
    CHECK(native.links.empty());
    CHECK(native.graphs.empty());
    CHECK(native.steering.empty());
    CHECK(native.stops.size() == 1);
    native.controller = true;
    Drive(benGame);
}

TEST_CASE_METHOD(RideGames, "A refusal during approach lets the rider reach the saddle and finish before standing",
                 "[mounts][holds][req:features/mounts:E8][req:general/own-game-first:R4]")
{
    auto& native = benGame.native;
    const auto input = benGame.game.Rides().Inputs();
    const auto press = input->Begin(world, second, bay);
    REQUIRE(press);
    native.attachStart = false;
    native.gettingOnOff = true;
    input->Started(world, *press, native.Start(*press), {});
    Drive(home);
    CHECK(input->Driving(world) == bay);
    CHECK(native.links.empty());
    CHECK(native.pairs.empty());
    CHECK(native.stops.empty());

    native.FinishApproach(*press);
    native.riderPairClip = true;
    const auto original = native.links.at(second.actor);
    Frame(4);
    REQUIRE(native.links.at(second.actor) == original);
    CHECK_FALSE(native.steering.contains(second.actor));
    CHECK(native.pairs.empty());
    native.gettingOnOff = false;
    Frame(4);
    CHECK(native.pairs == std::vector{original});
    CHECK(native.stops.empty());
    native.riderPairClip = false;
    Frame(6);
    CHECK(native.stops == std::vector{original});
    CHECK_FALSE(input->Driving(world));
    CHECK(native.starts == 1);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->native.slots.at(bay.actor).rider == first);
        CHECK_FALSE(game->native.links.contains(second.actor));
        CHECK_FALSE(game->native.controllers.contains(second.actor));
        CHECK_FALSE(game->native.graphs.contains(second.actor));
    }
    CHECK(home.native.steering.contains(first.actor));
}

TEST_CASE_METHOD(RideGames, "A delayed get-on graph cannot leave the refused guest seated on the host",
                 "[mounts][holds][replay][req:general/own-game-first:R4][req:features/mounts:E8]")
{
    home.playback.deferGraph = true;
    REQUIRE(home.Press(bay));
    REQUIRE(benGame.Press(bay));
    home.Pose();
    benGame.Pose();
    benGame.native.gettingOnOff = true;
    Frame(8);
    REQUIRE(home.Ride().driver.player == ana);
    REQUIRE_FALSE(home.playback.scheduled.expired());
    CHECK(benGame.native.stops.empty());
    CHECK_FALSE(benGame.native.steering.contains(second.actor));
    benGame.native.gettingOnOff = false;
    Frame(6);
    REQUIRE_FALSE(benGame.native.links.contains(second.actor));
    CHECK(benGame.native.stops.size() == 1);

    home.playback.deferGraph = false;
    auto idle = Loop(2, 1000);
    idle.next.stream.body = second;
    idle.state = "Standing";
    idle.variables.sit = 0;
    benGame.playback.Emit(benGame.playback.local.at(second.actor), idle);
    Frame(8);
    for (auto* watcher : {&home, &cyGame})
    {
        CHECK(watcher->playback.graphs.at(second.actor) == idle);
        CHECK_FALSE(watcher->native.links.contains(second.actor));
        CHECK(watcher->native.slots.at(bay.actor).rider == first);
    }
    CHECK(home.native.steering.contains(first.actor));
}
