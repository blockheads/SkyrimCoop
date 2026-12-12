#include <fake/RideGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "Boarding waits for the driver's live slot while the driver is rebuilding",
                 "[mounts][passengers][req:features/mounts:E1]")
{
    auto& passenger = benGame;
    auto& native = passenger.native;
    native.hidden.insert(first.actor);
    Drive(home);
    REQUIRE_FALSE(native.slots.contains(bay.actor));
    REQUIRE(passenger.game.Rides().Press(bay));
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
    cyGame.game.Actors().Changed(failed.nodes.rider);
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
    CHECK_FALSE(benGame.game.Rides().Press(bay));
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

TEST_CASE_METHOD(RideGames, "A pending load cannot start another native ride in the old world",
                 "[mounts][load][req:features/session:R3]")
{
    REQUIRE(host.Save());
    Frame(4);
    host.Files({home.files.key, home.files.saved});
    Frame(2);
    home.files.result = LoadResult::Pending;
    REQUIRE(host.Load(WorldId{78}, home.files.saved));
    Frame(2);
    REQUIRE(host.Loading() == LoadResult::Pending);
    CHECK_FALSE(host.Rides().Inputs()->Begin(world, first, bay));
    CHECK_FALSE(host.Rides().Press(bay));
    CHECK(home.native.starts == 0);
    host.Loaded({home.files.key, LoadResult::Refused});
    Frame(2);
    Drive(home);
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
    CHECK_FALSE(old->Driving());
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
