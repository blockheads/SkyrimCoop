#include <catch2/catch.hpp>
#include <movement/rules/Overlap.h>
using namespace Coop;

namespace
{
constexpr Location kInn{SubjectId{1}, 10, 20, 30};
constexpr PlayerCapsule kLocal{kInn, 18, 11};
constexpr PlayerCapsule kCopy{kInn, 18, 22};
} // namespace

TEST_CASE("Only the passenger copy and its horse pass through one another while landing",
          "[mounts][passengers][arrival-overlap][req:features/mounts:R3]")
{
    constexpr ActorLife horse{SubjectId{4}, LifeId{2}};
    PlayerCapsules players{{0, kLocal}, {1, kCopy}, {2, {kInn, 18, 33}}};
    auto& passenger = players.at(1);
    RiderContact landing[]{{1, horse, {kInn, 39, 44}}};
    passenger.place.z += 130;
    auto pairs = DecideOverlaps({}, players, 0, landing);
    REQUIRE(pairs.Contains(22, 44));
    CHECK(pairs.groups.size() == 1);
    CHECK(pairs.spots.empty());
    passenger.place.z -= 128;
    passenger.place.y -= 21;
    passenger.group = 55;
    pairs = DecideOverlaps(pairs, players, 0, landing);
    CHECK(pairs.Contains(55, 44));
    CHECK_FALSE(pairs.Contains(22, 44));
    CHECK(pairs.landings.at(1) == horse);
    // Riding again, disappearing, or a different cell each closes this landing.
    CHECK(DecideOverlaps(pairs, players, 0).landings.empty());
    CHECK(DecideOverlaps(pairs, {}, 0, landing).landings.empty());
    passenger.place.cell = SubjectId{7};
    CHECK(DecideOverlaps(pairs, players, 0, landing).landings.empty());
    // Two neighbouring exterior cells still share the same physics world.
    passenger.worldspace = 11;
    landing[0].mount.worldspace = 11;
    CHECK(DecideOverlaps(pairs, players, 0, landing).Contains(55, 44));
    landing[0].mount.worldspace = 12;
    CHECK(DecideOverlaps(pairs, players, 0, landing).landings.empty());
    passenger.place.cell = kInn.cell;
    passenger.worldspace = landing[0].mount.worldspace = 0;
    landing[0].mount.radius = 0;
    landing[0].mount.group = 0;
    const auto rebuilding = DecideOverlaps(pairs, players, 0, landing);
    CHECK(rebuilding.groups.empty());
    CHECK(rebuilding.landings.contains(1));
    landing[0].mount = {kInn, 39, 44};
    passenger.place.y = kInn.y - 58;
    pairs = DecideOverlaps(pairs, players, 0, landing);
    CHECK(pairs.landings.empty());
    CHECK(pairs.groups.empty());
    passenger.place = kInn;
    CHECK(DecideOverlaps(pairs, players, 0).groups.empty());
}

TEST_CASE("A landing passenger passes the riders still seated on its horse, and only them",
          "[mounts][passengers][arrival-overlap][req:features/mounts:R3]")
{
    constexpr ActorLife horse{SubjectId{4}, LifeId{2}};
    PlayerCapsules players{{0, kLocal}, {1, kCopy}};
    players.at(0).place.z += 130;
    const RiderContact landing[]{{0, horse, {kInn, 39, 44}}};
    const auto pairs = DecideOverlaps({}, players, 0, landing);
    const auto filter = [](uint32_t aLayer, uint16_t aGroup, uint32_t aFlags = 0) {
        return aLayer | aFlags | static_cast<uint32_t>(aGroup) << 16;
    };
    // The horse's capsule, and the driver's bodies: layer 33 in the horse's group (40063).
    CHECK(PassesThrough(pairs, filter(30, 11), filter(30, 44)));
    CHECK(PassesThrough(pairs, filter(30, 11), filter(33, 44)));
    CHECK(PassesThrough(pairs, filter(33, 44, 0x4000), filter(30, 11, 0x2000)));
    // The horse's own bones, the ground, another player, and the driver's bodies against anyone else stay solid.
    CHECK_FALSE(PassesThrough(pairs, filter(30, 11), filter(8, 44)));
    CHECK_FALSE(PassesThrough(pairs, filter(30, 11), filter(1, 0)));
    CHECK_FALSE(PassesThrough(pairs, filter(30, 11), filter(30, 22)));
    CHECK_FALSE(PassesThrough(pairs, filter(30, 22), filter(33, 44)));
    CHECK_FALSE(PassesThrough(pairs, filter(33, 11), filter(30, 44)));
    CHECK_FALSE(PassesThrough(pairs, filter(33, 11), filter(33, 44)));
    CHECK_FALSE(PassesThrough({}, filter(30, 11), filter(33, 44)));

    // The player's capsule is filtered again when its landing starts, changes its pair and ends, and at no other time.
    CHECK(LandingChanged(nullptr, &pairs, 0));
    CHECK_FALSE(LandingChanged(nullptr, &pairs, 1));
    CHECK_FALSE(LandingChanged(&pairs, &pairs, 0));
    players.at(0).group = 12;
    const auto rebuilt = DecideOverlaps(pairs, players, 0, landing);
    CHECK(LandingChanged(&pairs, &rebuilt, 0));
    players.at(0).place.y -= 80;
    const auto clear = DecideOverlaps(rebuilt, players, 0, landing);
    CHECK(clear.seats.empty());
    CHECK(LandingChanged(&rebuilt, &clear, 0));
    CHECK_FALSE(LandingChanged(&clear, nullptr, 0));
    // Two players sharing an arrival spot never pass one another's seated bodies.
    players.at(0) = kLocal;
    const auto spot = DecideOverlaps({}, players, 1);
    CHECK(PassesThrough(spot, filter(30, 11), filter(30, 22)));
    CHECK_FALSE(PassesThrough(spot, filter(30, 11), filter(33, 22)));
}

TEST_CASE("Players can stand on their arrival spot until either steps away",
          "[arrival-overlap][req:party/between-players:R5]")
{
    PlayerCapsules players{{0, kLocal}, {1, kCopy}};
    CHECK(DecideOverlaps({}, players, 0).spots.empty());
    auto pairs = DecideOverlaps({}, players, 1);
    REQUIRE(pairs.Contains(11, 22));
    CHECK(pairs.Contains(22, 11));
    CHECK_FALSE(pairs.Contains(11, 33));
    CHECK_FALSE(pairs.Contains(11, 11));
    CHECK_FALSE(pairs.Contains(0, 22));
    CHECK(DecideOverlaps(pairs, players, 0) == pairs);

    const auto walking = GENERATE(0u, 1u);
    players.at(walking).place.x += 80;
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK(pairs.spots.empty());
    players.at(walking).place = kInn;
    CHECK_FALSE(DecideOverlaps(pairs, players, 0).Contains(11, 22));
}

TEST_CASE("An arriving copy exempts only its own overlapping pairs", "[arrival-overlap]")
{
    PlayerCapsules players{{0, kLocal}, {1, kCopy}, {2, {kInn, 18, 33}}, {3, {kInn, 18, 44}}};
    players.at(3).place.x += 50;
    auto pairs = DecideOverlaps({}, players, 2);
    CHECK(pairs.Contains(11, 33));
    CHECK(pairs.Contains(22, 33));
    CHECK_FALSE(pairs.Contains(11, 22));
    CHECK_FALSE(pairs.Contains(33, 44));
    players.at(1).place.cell = SubjectId{2};
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK_FALSE(pairs.Contains(22, 33));
    CHECK(pairs.Contains(11, 33));
    players.at(0).place.x += 80;
    players.at(2).place.x += 80;
    CHECK(DecideOverlaps(pairs, players, 0).spots.empty());
}

TEST_CASE("A first placement can take a copy from our feet to another player's spot", "[arrival-overlap]")
{
    PlayerCapsules players{{0, kLocal}, {1, kCopy}, {2, {kInn, 18, 33}}};
    players.at(2).place.x += 300;
    const auto spawn = DecideOverlaps({}, players, 1);
    REQUIRE(spawn.Contains(11, 22));
    players.at(1).place = players.at(2).place;
    const auto placed = DecideOverlaps(spawn, players, 1);
    CHECK_FALSE(placed.Contains(11, 22));
    CHECK(placed.Contains(22, 33));
    players.at(1).place.x += 20;
    players.at(2).place.x -= 20;
    CHECK(DecideOverlaps(placed, players, 0).spots.empty());
}

TEST_CASE("Controller changes refresh groups only for the original registrations", "[arrival-overlap]")
{
    PlayerCapsules players{{0, kLocal}, {1, {kInn}}};
    auto pairs = DecideOverlaps({}, players, 1);
    REQUIRE_FALSE(pairs.spots.empty());
    CHECK(pairs.groups.empty());
    players.at(1) = kCopy;
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK(pairs.Contains(11, 22));
    players.at(1).group = 11;
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK(pairs.groups.empty());
    players.at(1).group = 33;
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK_FALSE(pairs.Contains(11, 22));
    CHECK(pairs.Contains(11, 33));
    players.emplace(2, players.at(1));
    players.erase(1);
    CHECK(DecideOverlaps(pairs, players, 0).spots.empty());
}

TEST_CASE("Travelling onto an existing copy renews only the pairs at the new spot", "[arrival-overlap][travel]")
{
    PlayerCapsules players{{0, kLocal}, {1, kCopy}, {2, {kInn, 18, 33}}};
    const auto first = DecideOverlaps({}, players, 1);
    players.at(0).place.cell = SubjectId{8};
    players.at(1).place = players.at(0).place;
    const auto next = DecideOverlaps(first, players, kLocalArrival);
    CHECK(next.Contains(11, 22));
    CHECK_FALSE(next.Contains(11, 33));
    CHECK_FALSE(next.Contains(22, 33));
    players.at(1).place.x += 150;
    CHECK(DecideOverlaps(next, players, 0).spots.empty());
}

TEST_CASE("A follower shares a landing spot only with a player, until either walks off", "[arrival-overlap][followers]")
{
    const uint64_t original = (1ULL << 63) | 19;
    PlayerCapsules players{{0, kLocal}, {1, kCopy}, {original, {kInn, 18, 33, true}}, {2, {kInn, 18, 44, true}}};
    const auto pairs = DecideOverlaps({}, players, original);
    CHECK(pairs.Contains(11, 33));
    CHECK(pairs.Contains(22, 33));
    CHECK_FALSE(pairs.Contains(33, 44));
    CHECK_FALSE(pairs.Contains(11, 22));
    const auto landing = DecideOverlaps(pairs, players, 1);
    CHECK(landing.Contains(22, 44));
    players.at(original).place.y += 80;
    const auto clear = DecideOverlaps(landing, players, 0);
    CHECK_FALSE(clear.Contains(22, 33));
    players.at(original).place = kInn;
    CHECK_FALSE(DecideOverlaps(clear, players, 0).Contains(11, 33));
}

TEST_CASE("An absent copy loses its pair until its own registered arrival, regardless of load duration",
          "[arrival-overlap][travel][req:party/between-players:R5]")
{
    PlayerCapsules players{{0, kLocal}, {1, kCopy}};
    auto pairs = DecideOverlaps({}, players, 1);
    REQUIRE(pairs.Contains(11, 22));
    players.erase(1);
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK(pairs.groups.empty());
    players.emplace(2, kCopy);
    for (int frame = 0; frame < 120; ++frame)
        pairs = DecideOverlaps(pairs, players, 0);
    CHECK(pairs.spots.empty());
    pairs = DecideOverlaps(pairs, players, 2);
    REQUIRE(pairs.Contains(11, 22));
    players.emplace(3, PlayerCapsule{kInn, 18, 33, true});
    pairs = DecideOverlaps(pairs, players, 0);
    CHECK_FALSE(pairs.Contains(11, 33));
    CHECK(pairs.Contains(11, 22));
}

TEST_CASE("A late follower cannot displace a pair already sharing the arrival spot",
          "[arrival-overlap][arrival-stack][followers][req:features/travel:R3][req:party/between-players:R5]")
{
    PlayerCapsules players{{0, kLocal}, {1, kCopy}};
    const auto arrived = DecideOverlaps({}, players, 1);
    players.emplace(2, PlayerCapsule{kInn, 18, 65, true});
    players.emplace(3, PlayerCapsule{kInn, 18, 130, true});
    players.at(3).place.z += 100; // Same coordinates on the floor above.
    const auto following = DecideOverlaps(arrived, players, 2);
    REQUIRE(following.Contains(11, 22));
    CHECK(following.Contains(11, 65));
    CHECK(following.Contains(22, 65));
    const auto upstairs = DecideOverlaps(following, players, 3);
    CHECK(upstairs == following);

    players.erase(2);
    CHECK(DecideOverlaps(upstairs, players, 0) == arrived);
    CHECK(following.Contains(11, 65)); // An earlier physics reader still has its complete set.
}
