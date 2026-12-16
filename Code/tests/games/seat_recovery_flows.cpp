#include <fake/LoadingHost.h>
#include <fake/RideGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
void LoadedSaddle(RiderGame& aHome)
{
    aHome.native.horses = {{bay, {}, {hall, 5}, 900}};
    // Skyrim seated the player before co-op could record the press or the two installations.
    aHome.native.controller = aHome.native.graph = false;
    aHome.native.FinishApproach({bay, first});
    aHome.native.controller = aHome.native.graph = true;
}
} // namespace

TEST_CASE("Hosting from the saddle keeps the original seat and lets a late guest ride along",
          "[mounts][late-ride][ride-recovery][req:general/arriving-later:R2][req:features/mounts:R2]")
{
    RiderGame home(ana, first);
    auto& host = home.game;
    auto& native = home.native;
    home.playback.local[bay.actor] = {world, bay, 711, 20, 3, 4};
    LoadedSaddle(home);
    const auto serial = native.links.at(first.actor).serial;
    home.files.OpenHost(host);
    host.Actors().Report(Dressed(first));
    host.Actors().Report(Dressed(bay));
    home.Pose();

    uint64_t now = 1150;
    for (int i = 0; i < 12; ++i)
    {
        host.UpdateAt(now++);
        host.BetweenFrames();
        home.actors.Render();
    }
    REQUIRE(home.Ride().driver.body == first);
    CHECK(host.Rides().Inputs()->Driving(world) == bay);
    CHECK(native.starts == 0);
    CHECK(native.attaches == 1);
    CHECK(native.seated.size() == 1);
    CHECK(native.steering.contains(first.actor));

    RiderGame guest(ben, second);
    REQUIRE(host.Join(ben, {second}));
    guest.game.Actors().Report(Dressed(second));
    const auto frames = [&](int aCount) {
        for (int i = 0; i < aCount; ++i)
        {
            for (auto& packet : guest.game.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                guest.game.Bind(ana).Receive(std::move(packet.bytes));
            guest.game.UpdateAt(now++);
            host.BetweenFrames();
            home.actors.Render();
            guest.game.BetweenFrames();
            guest.actors.Render();
        }
    };
    frames(12);
    REQUIRE(guest.Ride().driver.player == ana);
    CHECK(guest.native.controllers.contains(first.actor));
    CHECK(guest.native.starts == 0);
    REQUIRE(guest.Press(bay));
    guest.Pose();
    frames(8);
    CHECK(home.Ride().passengers.contains(ben));
    CHECK(native.slots.at(bay.actor).serial == serial);
    CHECK(native.stops.empty());
    // Only the original model came with its own seat. A rebuild needs both fresh bindings on the same link.
    ++home.playback.local.at(first.actor).model;
    frames(3);
    REQUIRE(native.controllers.contains(first.actor));
    CHECK(native.controllers.at(first.actor).link.serial == serial);
    CHECK(native.controllers.at(first.actor).nodes.rider == home.playback.local.at(first.actor));
    CHECK(native.graphs.at(first.actor) == native.controllers.at(first.actor));
    home.Dismount();
    frames(8);
    CHECK(std::holds_alternative<Free>(guest.HorseAt().state));
    CHECK_FALSE(host.Rides().Driving());
    CHECK(guest.native.links.empty());
}

TEST_CASE_METHOD(RideGames, "A host reloads in the saddle and returning guests see the restored driver",
                 "[mounts][load][ride-recovery][req:features/session:R3][req:features/mounts:R2]")
{
    Drive(home);
    const auto previous = home.native.links.at(first.actor);
    REQUIRE(home.files.Write(host.SavePoint()));
    Frame(2);
    home.Dismount();
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(benGame.HorseAt().state));

    constexpr WorldId restored{242};
    home.files.Resume(host, restored, home.files.saved);
    for (auto* game : {&home, &benGame, &cyGame})
        game->playback.local.at(game->body.actor).world = restored;
    home.playback.local.at(bay.actor).world = restored;
    LoadedSaddle(home);
    const auto serial = home.native.links.at(first.actor).serial;
    REQUIRE(serial != previous.serial);
    host.Actors().Report(Dressed(first));
    host.Actors().Report(Dressed(bay));
    home.Pose();
    Frame(60);
    REQUIRE(host.Rides().Inputs()->Driving(restored) == bay);
    CHECK_FALSE(host.Rides().Inputs()->Driving(world));
    CHECK(home.native.starts == 1);
    CHECK(home.native.seated.size() == 2);
    for (auto* guest : guests)
    {
        REQUIRE(guest->game.World() == restored);
        REQUIRE(guest->game.Entry().phase == EntryPhase::Ready);
        REQUIRE(guest->Ride().driver.body == first);
        REQUIRE(guest->native.controllers.contains(first.actor));
        CHECK(guest->native.controllers.at(first.actor).link.world == restored);
        CHECK(guest->native.slots.at(bay.actor).rider == first);
    }
    JoinSeat(benGame);
    CHECK(home.native.slots.at(bay.actor).serial == serial);
}

TEST_CASE_METHOD(RideGames, "Closing the session during a guest's exit ends the horse half in the surviving world",
                 "[mounts][hand-back][ride-recovery][req:features/mounts:E8][req:features/session:R4]")
{
    Drive(benGame);
    auto& native = home.native;
    const auto link = native.links.at(second.actor);
    native.exiting.insert(second.actor);
    const bool replaced = GENERATE(false, true);
    const bool unseated = GENERATE(false, true);
    if (unseated)
        Frame();
    else
        native.reading = native.controllers.at(second.actor);
    SECTION("The driver has already handed the horse back")
    {
        benGame.Dismount();
        Frame(6);
        REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    }
    SECTION("The session ends before handback")
    {
        REQUIRE(home.Ride().driver.player == ben);
    }
    if (unseated)
        REQUIRE(native.exits == std::vector{link});
    else
        REQUIRE(native.links.at(second.actor) == link);
    REQUIRE(native.horsePairs.empty());
    if (replaced)
        host.AbandonWorld();
    REQUIRE(host.ReleaseWorld());
    if (replaced)
    {
        CHECK(native.horsePairs.empty());
        CHECK(native.stops.empty());
    }
    else
    {
        CHECK(native.horsePairs == std::vector{link});
        if (unseated)
            CHECK(native.stops.empty());
        else
            CHECK(native.stops == std::vector{link});
    }
    CHECK(native.links.empty());
    CHECK(native.slots.empty());
    REQUIRE(cyGame.game.ReleaseWorld());
    CHECK(cyGame.native.horsePairs.empty());
}

TEST_CASE_METHOD(RideGames, "An expired seat offer cannot board a passenger when the horse reappears",
                 "[mounts][passengers][ride-recovery][req:features/mounts:R2]")
{
    Drive(home);
    auto& native = benGame.native;
    const auto ride = home.HorseAt().ride;
    REQUIRE(benGame.Press(bay));
    native.hidden.insert(bay.actor);
    Frame(6);
    REQUIRE(native.quick == 0);
    now += 5000;
    Frame(6);
    native.hidden.clear();
    Frame(6);
    CHECK(native.quick == 0);
    CHECK(home.Ride().passengers.empty());
    CHECK(home.HorseAt().ride == ride);
    JoinSeat(benGame);
    CHECK(native.quick == 1);
    CHECK(home.HorseAt().ride == ride);
}

TEST_CASE_METHOD(RideGames, "Boarding waits for the driver's live slot while the driver is rebuilding",
                 "[mounts][passengers][req:features/mounts:E1]")
{
    auto& passenger = benGame;
    auto& native = passenger.native;
    native.hidden.insert(first.actor);
    Drive(home);
    REQUIRE_FALSE(native.slots.contains(bay.actor));
    REQUIRE(passenger.Press(bay));
    passenger.Pose();
    Frame(5);
    CHECK(native.quick == 0);
    CHECK_FALSE(native.slots.contains(bay.actor));
    native.hidden.clear();
    Frame(12);
    REQUIRE(native.slots.contains(bay.actor));
    CHECK(native.slots.at(bay.actor).rider == first);
    CHECK(native.graphs.contains(first.actor));
    CHECK(native.graphs.contains(second.actor));
    CHECK(home.Ride().passengers.contains(ben));
}

TEST_CASE_METHOD(RideGames, "A failed spectator seat releases both halves and waits for fresh 3D",
                 "[mounts][passengers][lifetime][req:features/mounts:E4]")
{
    Drive(home);
    auto& viewer = cyGame.native;
    SECTION("Controller only")
    {
        viewer.graph = false;
    }
    SECTION("Graph only")
    {
        viewer.controller = false;
    }
    SECTION("Neither half")
    {
        viewer.graph = viewer.controller = false;
    }

    const auto before = viewer.seated.size();
    JoinSeat(benGame);
    Frame(20);
    REQUIRE(viewer.seated.size() == before + 1);
    const auto failed = viewer.seated.back();
    CHECK_FALSE(viewer.controllers.contains(second.actor));
    CHECK_FALSE(viewer.graphs.contains(second.actor));
    CHECK(viewer.slots.at(bay.actor).rider == first);

    viewer.graph = viewer.controller = true;
    cyGame.actors.Rebuild(second.actor);
    cyGame.game.Actors().Changed({failed.nodes.rider, failed.nodes.rider});
    Frame(12);
    REQUIRE(viewer.seated.size() == before + 2);
    const auto fresh = viewer.seated.back();
    CHECK(fresh.nodes.rider != failed.nodes.rider);
    CHECK(viewer.controllers.at(second.actor) == fresh);
    CHECK(viewer.graphs.at(second.actor) == fresh);
}

TEST_CASE_METHOD(RideGames, "A report of an NPC in the saddle can precede the rider's appearance",
                 "[mounts][passengers][req:general/same-on-every-game:R4]")
{
    host.Rides().Report({bay, guard, {hall}, 900});
    Frame(4);
    CHECK_FALSE(benGame.Press(bay));
    CHECK_FALSE(benGame.native.links.contains(guard.actor));

    host.Actors().Report(Dressed(guard));
    Frame(6);
    REQUIRE(benGame.native.links.contains(guard.actor));
    CHECK(benGame.native.links.at(guard.actor).horse == bay);
    host.Actors().RetireNpc(guard);
    Frame(5);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));

    // A delayed observation from that life cannot put the retired NPC back on the horse.
    host.Rides().Report({bay, guard, {hall}, 905});
    Frame(5);
    Drive(benGame);
}

TEST_CASE_METHOD(LoadingHost, "A pending load cannot start another native ride in the old world",
                 "[mounts][load][req:features/session:R3]")
{
    Register(bay, 711);
    auto& game = *net.Playing();
    game.Rides().Report({bay, {}, {hall, 5}, now});
    Frame(6);
    const auto rides = native.input->RideCallbacks(true);
    REQUIRE(rides);
    const auto press = [&] { return native.input->RideCallbacks(true) && mounts.Activate(game, player, bay); };
    Pending();
    CHECK_FALSE(native.input->RideCallbacks(true));
    CHECK_FALSE(press());
    CHECK(mounts.starts == 0);
    Refuse();
    REQUIRE(native.input->RideCallbacks(true) == rides);
    REQUIRE(press());
    auto point = Loop(1, now);
    point.next.stream.body = player;
    point.state = "Saddle";
    playback.captured = point;
    playback.Emit(playback.local.at(player.actor), point);
    Frame(8);
    REQUIRE(mounts.starts == 1);
    const auto* horse = game.Rides().Current(bay.actor);
    REQUIRE(horse);
    REQUIRE(std::holds_alternative<Driven>(horse->state));
    CHECK(std::get<Driven>(horse->state).driver.body == player);
}

TEST_CASE("An old 37905 return cannot publish into a replacement game", "[mounts][lifetime][req:features/session:R3]")
{
    std::shared_ptr<RideInputs> old;
    RidePress press;
    {
        RideGames games;
        old = games.home.game.Rides().Inputs();
        const auto start = old->Begin(world, first, bay);
        REQUIRE(start);
        press = *start;
    }
    old->Started(world, press, true, {});
    CHECK_FALSE(old->Driving(world));
    CHECK_FALSE(old->Begin(world, first, grey));
    CHECK_FALSE(old->Board(world, bay, second, true));
}

TEST_CASE_METHOD(RideGames, "A seat installed during revocation waits for the final reader",
                 "[mounts][lifetime][req:features/mounts:E9]")
{
    Drive(home);
    auto& viewer = cyGame.native;
    viewer.onSeat = [&] { viewer.pending = true; };
    viewer.controller = viewer.graph = false;
    JoinSeat(benGame);
    REQUIRE(viewer.pending);
    REQUIRE_FALSE(viewer.controllers.contains(second.actor));
    const auto lateSeat = viewer.seated.back();
    REQUIRE(lateSeat.link.rider == second);
    home.Dismount();
    // The driver ends the ride. Complete the queued 40358 after delivery, before presentation.
    home.game.UpdateAt(++now);
    home.game.UpdateAt(++now);
    for (auto& packet : host.Outgoing())
        if (packet.destination == cy)
            cyGame.game.Bind(ana).Receive(std::move(packet.bytes));
    cyGame.game.UpdateAt(now);
    REQUIRE(std::holds_alternative<Free>(cyGame.HorseAt().state));
    viewer.pending = false;
    viewer.controllers[second.actor] = lateSeat;
    viewer.graphs[second.actor] = lateSeat;
    viewer.reading = lateSeat;
    cyGame.game.BetweenFrames();
    CHECK_FALSE(viewer.controllers.contains(second.actor));
    CHECK_FALSE(viewer.graphs.contains(second.actor));
    CHECK(viewer.links.contains(second.actor));
    viewer.reading.reset();
    cyGame.game.BetweenFrames();
    CHECK_FALSE(viewer.links.contains(second.actor));
}
