#include <catch2/catch.hpp>
#include <movement/rules/Overlap.h>
using namespace Coop;

namespace
{
constexpr Location kInn{SubjectId{1}, 10, 20, 30};
constexpr PlayerCapsule kLocal{kInn, 18, 11};
constexpr PlayerCapsule kCopy{kInn, 18, 22};
} // namespace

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
