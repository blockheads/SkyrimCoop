#include <algorithm>
#include <copy/rules/Population.h>
#include <fake/ActorModels.h>
#include <fake/RideGames.h>
#include <fake/TravelGames.h>
#include <game/GameInput.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RideGames, "A driver's first-person camera switch preserves the climb on both copies",
                 "[mounts][animation][camera][req:features/animation:R2][req:features/mounts:R1]")
{
    ActorModels player;
    auto& source = benGame.playback.local.at(second.actor);
    const auto* model = Engine::GraphModel(player);
    auto idle = Loop();
    idle.state = "Idle";
    idle.next.stream.body = second;
    benGame.playback.Emit(source, idle);
    Frame(4);
    REQUIRE(benGame.Press(bay));
    // M5. HorseEnter is already queued when the camera pulls back, before the next drain.
    const auto enter = Event(19);
    benGame.playback.Emit(source, {idle.next, {enter, StepAt(940)}});
    player.firstPerson = false;
    if (Engine::GraphModel(player) != model)
        ++source.model;
    Frame(6);
    for (auto* viewer : {&home, &cyGame})
    {
        CHECK(std::ranges::find(viewer->playback.resumed, second) == viewer->playback.resumed.end());
        REQUIRE(viewer->playback.events.size() == 1);
        CHECK(viewer->playback.events.front().first == 19);
        CHECK(viewer->playback.graphs.at(second.actor).tick == 940);
    }
}

TEST_CASE_METHOD(RideGames, "The host discovers a created horse and the guest can start it from the published input",
                 "[mounts][one-rider][copies][guest-own-npc][req:features/mounts:R1][req:features/mounts:E8]")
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
    CHECK(input->Driving(world) == horse);
    CHECK_FALSE(input->Driving(WorldId{17}) == horse);
    CHECK_FALSE(input->Driving(world) == bay);
    REQUIRE(benGame.native.Start(*press));
    input->Started(world, *press, true, benGame.native.links.at(second.actor));
    benGame.Pose();
    Frame(10);
    CHECK(home.Ride(horse).driver.player == ben);
    CHECK(benGame.native.starts == 1);
}

namespace
{
struct BankRide : RideGames
{
    Location& MountWithPassenger()
    {
        home.actors.population = std::vector<NpcObservation>{{711, 71, Dressed(bay)}, {712, 72, Dressed(grey)}};
        now += 200;
        Frame(4);
        Drive(home);
        JoinSeat(benGame);
        const auto& sources = home.playback.sources;
        const auto horse = std::ranges::find(sources, bay, &ActorSource::body);
        REQUIRE(horse != sources.end());
        return home.playback.locations[horse->handle];
    }
};
} // namespace

TEST_CASE_METHOD(BankRide, "A ridden horse climbs a rock once even when the copy finds it first",
                 "[mounts][bank][climb][req:general/close-enough:R2][req:features/movement:E2]")
{
    auto& driver = MountWithPassenger();
    auto& passenger = benGame.playback;
    driver = {hall, 12, 0, -152};
    Frame(8);
    REQUIRE(passenger.targets.contains(bay.actor));
    REQUIRE(passenger.positions.at(bay.actor) == driver);

    // W1 at Riverwood. The copy found the rock 63 ms before the driver climbed it.
    passenger.floor[bay.actor] = -36.5f;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        now += 15;
        Frame();
        CHECK(passenger.targets.contains(bay.actor));
        CHECK(passenger.positions.at(bay.actor) == driver);
        now += 15;
        Frame();
        CHECK_FALSE(passenger.targets.contains(bay.actor)); // Put the capsule back, too.
        CHECK(passenger.positions.at(bay.actor) == driver);
    }
    passenger.floor.clear();
    Frame();
    CHECK(passenger.targets.contains(bay.actor));
    CHECK(passenger.positions.at(bay.actor) == driver);

    driver.z = -28.2f;
    driver.grounded = false;
    Frame(4);
    CHECK(passenger.positions.at(bay.actor) == driver);
    CHECK(cyGame.playback.positions.at(bay.actor) == driver);
}

TEST_CASE_METHOD(BankRide, "Local foot placement cannot dip the horse in the middle of its driver's jump",
                 "[mounts][bank][airborne-ride][req:general/close-enough:R2][req:features/movement:E2]")
{
    auto& driver = MountWithPassenger();
    auto& passenger = benGame.playback;
    driver = {hall, 12, 0, -152};
    Frame(8);
    driver.z = -39.06f;
    driver.grounded = false;
    Frame(4);
    REQUIRE(passenger.positions.at(bay.actor) == driver);
    // W1 frame 166. The passenger's controller still reports ground after the driver's takeoff.
    passenger.footPlacement[bay.actor] = -77.77f;
    for (int i = 0; i < 2; ++i)
    {
        Frame();
        CHECK(passenger.positions.at(bay.actor) == driver);
    }
    driver.x += 4;
    driver.z = -41.89f;
    for (int i = 0; i < 8; ++i)
    {
        now += 15;
        Frame();
        CHECK(passenger.positions.at(bay.actor) == cyGame.playback.positions.at(bay.actor));
    }
    CHECK(passenger.positions.at(bay.actor) == driver);
    CHECK(cyGame.playback.positions.at(bay.actor) == driver);

    driver.z = -131.f;
    driver.grounded = true;
    passenger.footPlacement.clear();
    Frame(8);
    REQUIRE(passenger.positions.at(bay.actor).grounded);
    passenger.footPlacement[bay.actor] = -139.f;
    Frame();
    CHECK(passenger.positions.at(bay.actor).z == -139.f);
}

TEST_CASE_METHOD(BankRide, "The horse stays at its driver's height after the passenger gets off on the bank",
                 "[mounts][bank][stopped-ride][req:general/close-enough:R2][req:features/movement:E3]")
{
    auto& driver = MountWithPassenger();
    driver = {hall, 18278.2f, -46676.05f, -165.02f};
    Frame(8);
    auto& passenger = benGame.playback;
    REQUIRE(passenger.positions.at(bay.actor) == driver);
    benGame.Dismount();
    Frame(8);
    REQUIRE(home.Ride().driver.player == home.player);
    REQUIRE_FALSE(home.Ride().passengers.contains(benGame.player));

    // M3. Both capsules stand higher than the horse's feet. The driver's capsule stays there.
    passenger.floor[bay.actor] = -131.09f;
    for (int i = 0; i < 8; ++i)
    {
        driver.z = i % 2 ? -165.02f : -164.92f;
        now += 15;
        Frame();
        REQUIRE(passenger.targets.contains(bay.actor));
        CHECK(passenger.positions.at(bay.actor) == cyGame.playback.positions.at(bay.actor));
        CHECK_FALSE(passenger.earlyClimbs.contains(bay.actor));
    }
    passenger.floor[bay.actor] = -150.37f;
    Frame();
    CHECK(passenger.positions.at(bay.actor).z == -150.37f);
}

TEST_CASE_METHOD(BankRide, "A horse pushed back into the air lands where its driver kept riding",
                 "[mounts][bank][ride-bounce][req:general/close-enough:R2][req:features/movement:E2]")
{
    auto& driver = MountWithPassenger();
    auto& passenger = benGame.playback;
    driver = {hall, 18294, -46668, -121.5f};
    Frame(8);
    const auto ride = [&] {
        driver.x += 6;
        now += 15;
        Frame();
    };
    for (int i = 0; i < 9; ++i)
        ride();
    REQUIRE(passenger.targets.contains(bay.actor));
    // 233301-W1-host, frames 178-179. The ground step leaves the capsule falling over the rock.
    auto& at = passenger.positions.at(bay.actor);
    at.x -= 8;
    at.z = -88.3f;
    at.grounded = false;
    passenger.floor[bay.actor] = -89.f;
    ride();
    CHECK(at == cyGame.playback.positions.at(bay.actor));
    CHECK_FALSE(passenger.targets.contains(bay.actor));
    passenger.floor.clear();
    ride();
    CHECK(passenger.targets.contains(bay.actor));
    CHECK(at == cyGame.playback.positions.at(bay.actor));
}

TEST_CASE_METHOD(BankRide, "A horse whose driver lands below this game's ground is placed on it, not thrown out",
                 "[mounts][bank][airborne-ride][req:general/close-enough:R2][req:features/movement:E2]")
{
    auto& driver = MountWithPassenger();
    auto& passenger = benGame.playback;
    driver = {hall, 18310, -46669, -95};
    driver.grounded = false;
    Frame(8);
    // 035449-W1-host f134-f140: the driver's last airborne samples end 9 units under this game's slope.
    passenger.ground[bay.actor] = -134.f;
    for (const float z : {-103.f, -113.f, -123.f, -131.f, -142.8f})
    {
        driver.x += 6;
        driver.z = z;
        now += 15;
        Frame();
    }
    driver.grounded = true;
    driver.z = -142.5f;
    for (int i = 0; i < 8; ++i)
    {
        driver.x += 9;
        now += 15;
        Frame();
        // Playback runs a few samples behind the driver, as on the other guest, whose ground lies under the path.
        CHECK(std::abs(passenger.positions.at(bay.actor).z - cyGame.playback.positions.at(bay.actor).z) < 10.f);
    }
    CHECK(passenger.throws.empty());
    CHECK(std::abs(passenger.positions.at(bay.actor).z - driver.z) < 10.f);
}

TEST_CASE_METHOD(RideGames, "A stopped ride corrects a small floor offset without pulling a copy through a bank",
                 "[mounts][bank][req:features/movement:E3][req:features/mounts:R2]")
{
    Drive(benGame);
    JoinSeat(home);
    // A solo horse also bobs 15 units on the Riverwood bank. That is not a small controller offset.
    const Location bank{hall, 12, 0, -256.17f};
    home.playback.floor[bay.actor] = bank.z + 1.f;
    cyGame.playback.floor[bay.actor] = -241.52f;
    benGame.playback.locations[benGame.playback.sources.back().handle] = bank;
    Frame(6);
    REQUIRE_FALSE(host.Movement().Current(bay.actor)->resting);
    CHECK(home.playback.positions.at(bay.actor).z == bank.z);
    CHECK(cyGame.playback.positions.at(bay.actor).z == -241.52f);
    now += 200;
    Frame(8);
    const auto* track = host.Movement().Current(bay.actor);
    REQUIRE(track);
    REQUIRE(track->driver == second);
    REQUIRE(track->resting);
    CHECK(home.playback.positions.at(bay.actor).z == bank.z);
    CHECK(cyGame.playback.positions.at(bay.actor).z == -241.52f);
    benGame.Dismount();
    Frame(8);
    REQUIRE(host.Movement().Current(bay.actor)->driver == ActorLife{});
    CHECK(home.playback.positions.at(bay.actor).z == bank.z);
    CHECK_FALSE(home.playback.targets.contains(bay.actor));
    CHECK(cyGame.playback.targets.contains(bay.actor));
}

TEST_CASE_METHOD(RideGames, "The driver records the host's horse and hands back the pose between movement samples",
                 "[mounts][hand-back][copies][guest-own-npc][req:features/mounts:R1][req:features/mounts:R3]"
                 "[req:general/same-on-every-game:R4]")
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
    REQUIRE(benGame.native.population.size() == 1);
    CHECK(benGame.native.population.front().body == second);
    CHECK(benGame.game.Actors().Status()->actors.at(bay.actor).record.owner == ana);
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

    // TrackHorses uses this playback writer to suppress the host's package while a guest drives.
    const auto writer = [&] {
        const auto& sources = home.playback.sources;
        const auto horse = std::ranges::find(sources, bay, &ActorSource::body);
        REQUIRE(horse != sources.end());
        return horse->playback;
    };
    CHECK(writer() == PlayerId{});
    CHECK_FALSE(benGame.game.Rides().Inputs()->Driving(world));
    Drive(benGame);
    CHECK(writer() == ben);
    CHECK(benGame.game.Rides().Inputs()->Driving(world) == bay);
    host.Leave(ben);
    guests = {&cyGame};
    Frame(8);
    CHECK(writer() == PlayerId{});
    CHECK(home.native.links.empty());
    CHECK(cyGame.native.links.empty());
    CHECK(cyGame.actors.actors.contains(bay.actor));
    REQUIRE(host.Movement().Current(bay.actor));
    CHECK(host.Movement().Current(bay.actor)->writer == ana);
    CHECK(host.Movement().Current(bay.actor)->latest.place.x == 16);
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

TEST_CASE_METHOD(RideGames, "A summoned horse carries either driver and passenger until its caster leaves",
                 "[mounts][summon][passengers][req:features/mounts:R5][req:features/magic:R2]")
{
    constexpr uint32_t form = 0xff001239;
    const ActorLife horse{NpcSubject(form), LifeId{1}};
    const bool guestCasts = GENERATE(false, true);
    const auto caster = guestCasts ? third : first;
    const auto create = [&] {
        home.actors.population = std::vector<NpcObservation>{{form, 39, Dressed(horse)}};
        home.playback.local[horse.actor] = {world, horse, form, 39, 2, 3};
        home.native.horses = {{horse, {}, {hall, 10}, now}};
    };
    if (guestCasts)
    {
        const SpellLanding summon{caster, caster, 0x2010e67, 0x2010e68, 0, 1, 1, {10, 20, 30},
                                  1, false, false, LandingKind::Summon};
        home.magic.onApply = [&](const SpellLanding& aSpell) {
            CHECK(aSpell == summon);
            create();
        };
        REQUIRE(cyGame.magic.input);
        cyGame.magic.input->Post(summon);
        Frame(8);
        home.magic.onApply = {};
        REQUIRE(home.magic.applied == std::vector{summon});
        CHECK(cyGame.magic.applied.empty());
    }
    else
        create(); // The host's own cast already created the horse in Skyrim.
    now += 200;
    Frame(14);
    REQUIRE(benGame.HorseAt(horse).body == horse);
    home.magic.Set({horse, caster});
    Frame(8);
    REQUIRE(benGame.magic.shown.at(horse.actor).commander == caster);

    const bool guestDrives = GENERATE(false, true);
    auto& driver = guestDrives ? benGame : home;
    auto& passenger = guestDrives ? home : benGame;
    REQUIRE(driver.Press(horse));
    driver.Pose();
    Frame(8);
    REQUIRE(home.Ride(horse).driver.player == driver.player);
    REQUIRE(passenger.Press(horse));
    passenger.Pose();
    Frame(8);
    for (auto* game : {&home, &benGame, &cyGame})
    {
        CHECK(game->Ride(horse).passengers.contains(passenger.player));
        REQUIRE(game->game.Movement().Current(horse.actor));
        CHECK(game->game.Movement().Current(horse.actor)->writer == driver.player);
        CHECK(game->native.slots.at(horse.actor).rider == driver.body);
        CHECK(game->native.controllers.at(passenger.body.actor).link.horse == horse);
    }
    CHECK(driver.native.steering.contains(driver.body.actor));
    CHECK_FALSE(passenger.native.steering.contains(passenger.body.actor));
    CHECK(benGame.magic.shown.at(horse.actor).commander == caster);

    if (guestCasts)
    {
        host.SetPlayer(cy, {third, false});
        Frame(6);
        CHECK(home.life.dismissed.empty());
        CHECK(home.Ride(horse).passengers.contains(passenger.player));
        home.life.onDismiss = [&](ActorLife aBody) {
            REQUIRE(aBody == caster);
            home.native.horses.clear();
            home.actors.population->clear();
            host.Actors().RetireNpc(horse);
        };
        host.Leave(cy);
        guests = {&benGame};
        Frame(12);
        home.life.onDismiss = {};
        CHECK(home.life.dismissed == std::vector{caster});
        CHECK_FALSE(benGame.actors.actors.contains(horse.actor));
        CHECK_FALSE(host.Rides().Current(horse.actor));
        CHECK_FALSE(benGame.game.Rides().Current(horse.actor));
    }
    else
    {
        driver.Dismount();
        Frame(8);
        CHECK(std::holds_alternative<Free>(home.HorseAt(horse).state));
        CHECK(benGame.magic.shown.at(horse.actor).commander == caster);
    }
    for (const auto* game : {&home, &benGame})
    {
        CHECK(game->native.links.empty());
        CHECK(game->native.controllers.empty());
        CHECK(game->native.graphs.empty());
        CHECK(game->native.slots.empty());
    }
}

TEST_CASE_METHOD(RideGames, "A driver's copy climbs down on its own body before the ride ends",
                 "[mounts][riders][ride-end][leave-saddle][req:features/mounts:R1]")
{
    benGame.playback.player = Location{hall, 12};
    Drive(benGame);
    const auto link = home.native.links.at(second.actor);
    const auto attaches = home.native.attaches;
    home.native.reading = home.native.controllers.at(second.actor);
    home.native.exiting.insert(second.actor);
    benGame.native.exiting.insert(second.actor);
    Frame(3);
    REQUIRE(home.native.links.at(second.actor) == link);
    CHECK_FALSE(home.playback.targets.contains(second.actor));
    home.native.reading.reset();
    Frame(4);
    CHECK(home.native.exits == std::vector{link});
    CHECK_FALSE(home.native.links.contains(second.actor));
    CHECK_FALSE(home.native.controllers.contains(second.actor));
    CHECK_FALSE(home.native.graphs.contains(second.actor));
    CHECK(home.playback.targets.contains(second.actor));
    CHECK(home.native.horsePairs.empty());
    CHECK(home.native.stops.empty());
    CHECK(benGame.native.links.contains(second.actor));
    CHECK(home.Ride().driver.player == ben);
    REQUIRE(host.Movement().Current(bay.actor));
    CHECK(host.Movement().Current(bay.actor)->writer == ben);

    // The last replay point can precede the reliable ride end. Do not put the copy back on.
    home.native.exiting.clear();
    Frame(4);
    CHECK(home.native.attaches == attaches);
    CHECK(home.native.horsePairs.empty());
    benGame.native.exiting.clear();
    benGame.Dismount();
    Frame(7);
    CHECK(home.native.horsePairs == std::vector{link});
    CHECK(home.native.stops.empty());
    CHECK(home.native.attaches == attaches);
}

TEST_CASE_METHOD(RideGames, "A native detach during exit does not reseat the copy while the guest still drives",
                 "[mounts][leave-saddle][hand-back][req:features/mounts:R1]")
{
    Drive(benGame);
    const auto link = home.native.Remove(second.actor);
    home.native.exiting.insert(second.actor);
    home.native.pairedHorses.insert(bay.actor);
    Frame(5);
    CHECK(home.Ride().driver.player == ben);
    CHECK(home.native.pairedHorses.contains(bay.actor));
    home.native.exiting.clear();
    Frame(4);
    CHECK_FALSE(home.native.links.contains(second.actor));
    CHECK(home.native.exits.empty());
    benGame.Dismount();
    Frame(7);
    CHECK(home.native.horsePairs == std::vector{link});
    CHECK(home.native.pairedHorses.empty());
    Drive(home);
    CHECK(home.native.steering.contains(first.actor));
}

TEST_CASE_METHOD(RideGames, "The host ends the horse's pair even when the driver's native link ended first",
                 "[mounts][riders][ride-end][hand-back][req:features/mounts:R1]")
{
    Drive(benGame);
    const auto driver = home.native.links.at(second.actor);
    home.native.reading = home.native.controllers.at(second.actor);
    home.native.exiting.insert(second.actor);
    benGame.Dismount();
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    REQUIRE(home.native.horsePairs.empty());
    // M7 in Riverwood. The horse lost its old writer's PairEnd and the rider's clip detached itself.
    home.native.exiting.clear();
    REQUIRE(home.native.Remove(second.actor) == driver);
    Frame(2);
    CHECK(home.native.horsePairs.empty());
    home.native.reading.reset();
    Frame(4);
    CHECK(home.native.horsePairs == std::vector{driver});
    CHECK(home.native.stops.empty());
    CHECK(home.native.graphs.empty());
    CHECK(home.native.controllers.empty());
    CHECK(cyGame.native.horsePairs.empty());
}

TEST_CASE_METHOD(RideGames, "A slow exit finishes before handback and a stalled copy cannot keep the horse",
                 "[mounts][riders][ride-end][hand-back][req:features/mounts:R1]"
                 "[req:general/once:R2][req:general/once:R1]")
{
    Drive(benGame);
    const auto ride = home.HorseAt().ride;
    const auto link = home.native.links.at(second.actor);
    auto& driver = benGame.playback;
    const auto rider = driver.local.at(second.actor);
    REQUIRE(driver.captured);
    auto cursor = driver.captured->next;
    auto seated = StepAt(940);
    seated.variables.sit = 3;
    driver.Emit(rider, {cursor, {Event(21), seated}});
    Frame(4);
    for (auto* viewer : {&home, &cyGame})
    {
        REQUIRE(viewer->playback.events.size() == 1);
        CHECK(viewer->playback.events.front().first == 21);
        CHECK(viewer->playback.graphs.at(second.actor).variables.sit == 3);
    }

    // The host's graph worker is still playing the exit when the other spectator sees the rider stand.
    home.native.exiting.insert(second.actor);
    home.playback.deferGraph = true;
    cursor.operation += 2;
    ++cursor.update;
    driver.Emit(rider, {cursor, {Event(22), StepAt(1040)}});
    Frame(3);
    CHECK(home.HorseAt().ride == ride);
    REQUIRE(host.Movement().Current(bay.actor));
    CHECK(host.Movement().Current(bay.actor)->writer == ben);
    benGame.Dismount();
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    REQUIRE(home.native.exits == std::vector{link});
    CHECK(home.native.horsePairs.empty());
    CHECK_FALSE(home.native.controllers.contains(second.actor));
    REQUIRE(cyGame.playback.events.size() == 2);
    CHECK(cyGame.playback.events.back().first == 22);
    CHECK(cyGame.playback.graphs.at(second.actor).tick == 1040);
    CHECK(cyGame.playback.graphs.at(second.actor).variables.sit == 0);
    CHECK(home.playback.events.size() == 1);
    CHECK(home.playback.graphs.at(second.actor).variables.sit == 3);
    SECTION("The rider's exit ends normally")
    {
        const auto job = home.playback.scheduled.lock();
        REQUIRE(job);
        const auto key = home.actors.actors.at(second.actor).key;
        REQUIRE(job->Execute(key, home.playback) == GraphResult::Applied);
        CHECK(home.playback.graphs.at(second.actor).tick == 1040);
        CHECK(home.playback.graphs.at(second.actor).variables.sit == 0);
        home.native.exiting.clear();
        REQUIRE(home.playback.events.size() == 2);
        CHECK(home.playback.events.back().first == 22);
    }
    SECTION("The last graph point never arrives")
    {
        now += 2500;
        Frame(3);
        CHECK(home.native.stops.empty());
        CHECK(home.native.horsePairs.empty());
        CHECK(home.native.controllers.empty());
        now += 1500;
    }
    const auto played = home.playback.events.size();
    home.playback.deferGraph = false;
    Frame(6);
    CHECK(home.playback.events.size() == played);
    CHECK(cyGame.playback.events.size() == 2);
    CHECK(home.native.horsePairs == std::vector{link});
    CHECK(home.native.exits == std::vector{link});
    CHECK(home.native.stops.empty());
    CHECK(home.native.controllers.empty());
    CHECK(home.native.graphs.empty());
    CHECK(home.native.slots.empty());
    CHECK(host.Movement().Current(bay.actor)->writer == ana);
    Drive(home);
    CHECK(home.native.starts == 1);
    CHECK(home.native.steering.contains(first.actor));
}

TEST_CASE_METHOD(RideGames, "A spectator relinks the same approved rider when Skyrim drops the first interaction",
                 "[mounts][holds][req:features/mounts:R1][req:general/same-on-every-game:R4]")
{
    Drive(benGame);
    const auto ride = home.HorseAt().ride;
    const auto firstLink = home.native.Remove(second.actor);
    Frame(6);
    const auto& next = home.native.links.at(second.actor);
    CHECK(next.serial != firstLink.serial);
    CHECK(next.action == ride);
    CHECK(home.native.controllers.at(second.actor).link == next);
    CHECK(home.native.graphs.at(second.actor).link == next);
    CHECK(home.native.slots.at(bay.actor) == next);
    CHECK(home.Ride().driver.player == ben);
    CHECK(benGame.native.starts == 1);
}

TEST_CASE("A mounted guest follows a host door and hands back the same horse at the destination",
          "[mounts][travel][hand-back][req:features/mounts:R4][req:features/mounts:R1]")
{
    RideGames games{inn};
    auto& driver = games.benGame;
    const auto horse = driver.actors.actors.at(bay.actor).key;
    games.Drive(driver);
    REQUIRE(driver.playback.sources.back().body == bay);
    const auto handle = driver.playback.sources.back().handle;
    driver.playback.locations[handle] = inn.place;
    games.Frame(6);
    REQUIRE(games.host.Movement().Current(bay.actor));
    REQUIRE(games.host.Movement().Current(bay.actor)->latest.place == inn.place);
    const auto arrivalSignals = driver.travel.signals.size();
    const auto moves = driver.travel.nativeMoves;
    driver.travel.onDepart = [&](const TravelSignal& aSignal) {
        REQUIRE_FALSE(aSignal.leading);
        REQUIRE(aSignal.target == cave);
        REQUIRE(driver.native.slots.at(bay.actor).rider == second);
        // PlayerTravel::Departing moves the driver's mount before Skyrim processes the follower move.
        driver.playback.locations[handle] = aSignal.target.place;
    };
    games.home.travel.queue = QueuedMove{cave, 0, true};
    games.Frame(18);
    REQUIRE(driver.travel.signals.size() == arrivalSignals + 1);
    REQUIRE(driver.travel.nativeMoves == moves + 1);
    REQUIRE(driver.travel.Here() == cave);
    REQUIRE(driver.playback.locations.at(handle) == cave.place);
    driver.Dismount();
    games.Frame(10);
    for (auto* game : {&games.home, &driver, &games.cyGame})
    {
        REQUIRE(std::holds_alternative<Free>(game->HorseAt().state));
        CHECK(game->native.links.empty());
        const auto* track = game->game.Movement().Current(bay.actor);
        REQUIRE(track);
        CHECK(track->writer == ana);
        CHECK(track->latest.place == cave.place);
    }
    CHECK(driver.actors.actors.at(bay.actor).key == horse);
    CHECK(games.home.playback.positions.at(bay.actor) == cave.place);
    CHECK(games.cyGame.playback.positions.at(bay.actor) == cave.place);
}

TEST_CASE_METHOD(RideGames, "Travel closes new ride presses but the current world's native detach still arrives",
                 "[mounts][travel][ride-end][req:features/mounts:R4]")
{
    GameInput callbacks;
    callbacks.playing = true;
    callbacks.Deliver(benGame.game, true);
    const auto input = callbacks.RideCallbacks(true);
    REQUIRE(input);
    Drive(benGame);
    callbacks.playing = false;
    CHECK_FALSE(callbacks.RideCallbacks(true));
    const auto events = callbacks.RideCallbacks(false);
    REQUIRE(events == input);
    events->Detached({benGame.native.Remove(second.actor)});
    Frame(8);
    REQUIRE(std::holds_alternative<Free>(home.HorseAt().state));
    CHECK_FALSE(input->Driving(world));
    callbacks.replaced = true;
    CHECK_FALSE(callbacks.RideCallbacks(false));
    CHECK_FALSE(callbacks.RideCallbacks(true));
}

TEST_CASE_METHOD(RideGames, "Mounting preserves both host graph streams and their synchronized mark answers",
                 "[mounts][animation][replay-start][pair-stream][req:features/animation:R3]"
                 "[req:features/mounts:R1][req:general/close-enough:R6]")
{
    auto horse = Loop(1, 900);
    horse.next.stream.body = bay;
    home.playback.Emit(home.playback.local.at(bay.actor), horse);
    home.Pose();
    Frame(6);
    REQUIRE(cyGame.playback.restores.size() == 2);
    std::map<SubjectId, std::vector<int32_t>> marks;
    cyGame.playback.onInput = [&](ActorLife aBody, const GraphInput& aInput) {
        if (aInput.kind == GraphOperation::Update)
            marks[aBody.actor].push_back(NodeChoice(aInput.picks, 16, -1));
    };
    // Replay the two marks both in one batch and across separate presentation frames.
    const bool separate = GENERATE(false, true);
    REQUIRE(home.Press(bay));
    for (const auto actor : {first, bay})
    {
        auto cursor = horse.next;
        cursor.stream.body = actor;
        auto waiting = StepAt(910);
        waiting.picks = {{16, 2}};
        auto seated = StepAt(separate ? now : 935);
        seated.picks = {{16, 7}};
        seated.variables.sit = actor == first ? 3 : 0;
        home.playback.Emit(home.playback.local.at(actor.actor),
                           {cursor, {Event(21), waiting, {GraphOperation::Generate}, seated}});
    }
    bool sawApproach = false;
    for (int i = 0; i < 12; ++i)
    {
        if (separate)
            now += 10;
        Frame();
        CHECK(marks[bay.actor] == marks[first.actor]);
        if (marks[first.actor].size() == 1)
            sawApproach = true;
    }
    if (separate)
        CHECK(sawApproach);
    REQUIRE(home.Ride().driver.player == ana);
    CHECK(marks[first.actor] == std::vector<int32_t>{2, 7});
    CHECK(marks[bay.actor] == marks[first.actor]);
    CHECK(cyGame.playback.graphs.at(first.actor).variables.sit == 3);
    CHECK(cyGame.playback.restores.size() == 2);
    CHECK(cyGame.playback.resumed.empty());
}

TEST_CASE("A door settles both riders before either dismounts, and a refused map trip leaves them there",
          "[mounts][travel][req:features/mounts:R4][req:features/travel:R1]")
{
    RideGames games{inn};
    auto& driver = games.benGame;
    auto& passenger = games.cyGame;
    games.Drive(driver);
    games.JoinSeat(passenger);
    driver.travel.signals.clear();
    passenger.travel.signals.clear();
    const auto alignDriver = driver.travel.alignments;
    const auto alignPassenger = passenger.travel.alignments;
    const auto ride = games.home.HorseAt().ride;
    games.home.travel.queue = QueuedMove{cave, 0, true};
    games.Frame(20);
    const auto view = games.host.ScriptInput()->View();
    REQUIRE(view->party.size() == 3);
    for (const auto& member : view->party)
        CHECK_FALSE(member.travelling);
    CHECK(driver.travel.alignments == alignDriver);
    CHECK(passenger.travel.alignments == alignPassenger);
    for (auto* rider : {&driver, &passenger})
    {
        CHECK(rider->travel.Riding());
        CHECK(rider->travel.Here() == cave);
        CHECK(rider->native.slots.at(bay.actor).rider == second);
    }

    passenger.travel.conditions->combat = true;
    games.home.travel.markers[7] = road;
    games.home.travel.queue = QueuedMove{{}, 7};
    games.Frame(20);
    REQUIRE(games.home.travel.cancelled == 1);
    for (auto* rider : {&driver, &passenger})
    {
        CHECK(rider->travel.signals.size() == 1);
        CHECK(rider->travel.nativeMoves == 1);
        CHECK(rider->travel.Here() == cave);
        CHECK(rider->HorseAt().ride == ride);
    }
}

TEST_CASE_METHOD(RideGames, "A guest drives Frost while the host's quest adds and removes his name",
                 "[names][mounts][req:features/actors:E3][req:features/mounts:R1]")
{
    constexpr uint32_t form = 0xff001234, base = 0x109e3d;
    const ActorLife horse{NpcSubject(form), LifeId{1}};
    auto report = Dressed(horse);
    report.looks.base = base;
    report.looks.name = "Horse";
    for (auto* game : guests)
        game->actors.bases[base] = {report.looks};
    home.actors.population = std::vector<NpcObservation>{{form, 33, report}};
    home.playback.local[horse.actor] = {world, horse, form, 31, 2, 3};
    home.native.horses = {{horse, {}, {hall, 10}, now}};
    now += 200;
    Frame(14);
    REQUIRE(benGame.Press(horse));
    benGame.Pose();
    Frame(10);
    REQUIRE(home.Ride(horse).driver.player == ben);
    for (const auto* name : {"Frost", "Horse"})
    {
        home.actors.population->front().actor->looks.name = name;
        now += 120;
        Frame(10);
        for (const auto* viewer : guests)
        {
            const auto& copy = viewer->actors.actors.at(horse.actor);
            CHECK(copy.key.body == horse);
            CHECK(copy.looks.name == name);
            CHECK(viewer->actors.bases.at(base).looks.name == "Horse");
        }
        CHECK(home.Ride(horse).driver.player == ben);
        CHECK(host.Actors().Status()->actors.at(horse.actor).record.owner == ana);
    }
}
