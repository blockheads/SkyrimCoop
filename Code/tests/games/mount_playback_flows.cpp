#include <algorithm>
#include <copy/rules/Population.h>
#include <fake/RideGames.h>
#include <game/GameInput.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "The host discovers a created horse and the guest can start it from the published input",
                 "[mounts][one-rider][req:features/mounts:R1][req:features/mounts:E8]")
{
    constexpr uint32_t form = 0xff001234;
    const ActorLife horse{NpcSubject(form), LifeId{1}};
    home.actors.population = std::vector<NpcObservation>{{form, 33, Dressed(horse)}};
    home.playback.local[horse.actor] = {world, horse, form, 31, 2, 3};
    home.native.horses = {{horse, {}, {hall, 10}, now}};
    now += 200;
    Frame(14);
    REQUIRE(benGame.HorseAt(horse).body == horse);
    REQUIRE(home.native.population.size() == 2);
    CHECK(home.native.population.back().body == horse);
    CHECK(home.native.population.back().handle == 33);

    GameInput callbacks;
    callbacks.Deliver(benGame.game, false);
    CHECK_FALSE(callbacks.rides.load());
    callbacks.Deliver(benGame.game, true);
    const auto input = callbacks.rides.load();
    REQUIRE(input);
    const auto press = input->Begin(world, second, horse);
    REQUIRE(press);
    CHECK(input->Driving(world, horse));
    CHECK_FALSE(input->Driving(WorldId{17}, horse));
    CHECK_FALSE(input->Driving(world, bay));
    REQUIRE(benGame.native.Start(*press));
    input->Started(world, *press, true, benGame.native.links.at(second.actor));
    benGame.Pose();
    Frame(10);
    CHECK(home.Ride(horse).driver.player == ben);
    CHECK(benGame.native.starts == 1);
}

TEST_CASE_METHOD(RideGames, "The driver records the host's horse and hands back the pose between movement samples",
                 "[mounts][hand-back][req:features/mounts:R1][req:features/mounts:R3]")
{
    home.actors.population = std::vector<NpcObservation>{{711, 71, Dressed(bay)}, {712, 72, Dressed(grey)}};
    now += 200;
    Frame(4);
    const auto original = home.playback.local.at(bay.actor);
    const auto copy = benGame.actors.actors.at(bay.actor).key;
    auto point = Loop(22, 800);
    point.next.stream.body = bay;
    home.playback.Emit(original, point);
    Frame(5);
    REQUIRE(cyGame.playback.graphs.at(bay.actor).next.stream.generation == 22);

    Drive(benGame);
    const auto& hostSources = home.playback.sources;
    const auto it = std::ranges::find(hostSources, bay, &ActorSource::body);
    REQUIRE(it != hostSources.end());
    CHECK(it->playback == ben);
    REQUIRE(benGame.playback.sources.size() == 2);
    CHECK(benGame.playback.sources.back().body == bay);
    CHECK(benGame.playback.sources.back().form == copy.form);
    CHECK(benGame.native.population.size() == 1);
    CHECK(cyGame.playback.sources.size() == 1);
    CHECK(host.Actors().Status()->actors.at(bay.actor).record.owner == ana);

    // The new writer can have a smaller generation and an unrelated clock.
    point.next.stream.generation = 1;
    point.tick = 55;
    point.state = "Canter";
    benGame.playback.Emit(copy, point);
    Frame(5);
    REQUIRE(home.playback.graphs.at(bay.actor).state == "Canter");
    REQUIRE(cyGame.playback.graphs.at(bay.actor).state == "Canter");
    point.next.stream.generation = 30;
    point.state = "Wrong writer";
    home.playback.Emit(original, point);
    cyGame.playback.Emit(cyGame.actors.actors.at(bay.actor).key, point);
    Frame(4);
    CHECK(home.playback.graphs.at(bay.actor).state == "Canter");
    CHECK(cyGame.playback.graphs.at(bay.actor).state == "Canter");

    const auto handle = benGame.playback.sources.back().handle;
    benGame.playback.locations[handle] = {hall, 12};
    Frame(4);
    REQUIRE(host.Movement().Current(bay.actor)->latest.place.x == 12);
    benGame.playback.locations[handle].x = 16;
    Frame();
    benGame.Dismount();
    Frame(6);
    CHECK(host.Movement().Current(bay.actor)->latest.place.x == 16);
    CHECK(home.playback.positions.at(bay.actor).x == 16);
    CHECK(benGame.playback.sources.size() == 1);
    CHECK(benGame.actors.actors.at(bay.actor).key == copy);
    CHECK_FALSE(home.actors.created.contains(bay.actor));
    point.next.stream.generation = 2;
    point.tick = 850;
    point.state = "Grazing";
    home.playback.Emit(original, point);
    Frame(5);
    CHECK(benGame.playback.graphs.at(bay.actor).state == "Grazing");
    CHECK(cyGame.playback.graphs.at(bay.actor).state == "Grazing");
}

TEST_CASE_METHOD(RideGames, "Closing a world drains both seats even when only the driver's slot remains",
                 "[mounts][passengers][lifetime][req:features/mounts:E9]")
{
    Drive(home);
    JoinSeat(benGame);
    const auto input = cyGame.game.Rides().Inputs();
    auto& native = cyGame.native;
    REQUIRE(native.links.size() == 2);
    native.reading = native.controllers.at(second.actor);
    const bool replaced = GENERATE(false, true);
    if (replaced)
        cyGame.game.AbandonWorld();
    REQUIRE(cyGame.game.ReleaseWorld());
    CHECK(native.drains == 1);
    CHECK(native.stops.size() == (replaced ? 0U : 2U));
    CHECK(native.links.empty());
    CHECK(native.graphs.empty());
    CHECK(native.controllers.empty());
    CHECK_FALSE(native.reading);
    CHECK_FALSE(input->Begin(world, third, grey));
    CHECK(cyGame.actors.actors.empty());
}
