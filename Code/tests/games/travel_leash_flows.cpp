#include <fake/TravelGames.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr Destination farRoad{5, {SubjectId{0x106}, -8200, 3, 70}};
}

TEST_CASE_METHOD(TravelGames, "An outdoor warning belongs to the guest outside and stops on return",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(8);
    CHECK(guest.Trips().LeashSeconds() == 0);
    now += 2000;
    Frames(4);
    CHECK(guest.Trips().LeashSeconds() == 10);
    CHECK(host.Trips().LeashSeconds() == 0);
    CHECK(other.game.Trips().LeashSeconds() == 0);
    now += 4000;
    Frames(3);
    REQUIRE(guest.Trips().LeashSeconds() == 6);
    SECTION("Walking back")
    {
        away.native.Stand(road);
    }
    SECTION("A death cancels the countdown")
    {
        host.SetPlayer(ben, {second, false});
    }
    SECTION("A door overrides a warning")
    {
        home.native.queue = QueuedMove{cave};
    }
    SECTION("A guest's own door takes over")
    {
        away.native.queue = QueuedMove{cave, 0, true};
    }
    SECTION("An approved map trip takes over before its load")
    {
        away.native.loading = true;
        away.native.markers.emplace(17, cave);
        away.native.queue = QueuedMove{{}, 17};
    }
    SECTION("The host turns it off")
    {
        host.Trips().Leash(false);
    }
    Frames(12);
    CHECK(guest.Trips().LeashSeconds() == 0);
    const auto moves = away.native.nativeMoves;
    now += 8000; // Past the warning deadline, before a dead guest can respawn.
    Frames(10);
    CHECK(away.native.nativeMoves == moves);
}

TEST_CASE_METHOD(TravelGames, "Only the missing guest sees ten through one and a fresh warning on the next excursion",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(8);
    now += 2000;
    std::vector<int> seconds;
    for (int i = 0; i < 700 && away.native.Here() == farRoad; ++i)
    {
        Frames();
        REQUIRE(host.Trips().LeashSeconds() == 0);
        REQUIRE(other.game.Trips().LeashSeconds() == 0);
        const int left = guest.Trips().LeashSeconds();
        if (left && (seconds.empty() || seconds.back() != left))
            seconds.push_back(left);
    }
    CHECK(seconds == std::vector{10, 9, 8, 7, 6, 5, 4, 3, 2, 1});
    Frames(12);
    Together(road);
    CHECK(guest.Trips().LeashSeconds() == 0);
    CHECK(away.native.nativeMoves == 2);
    CHECK(other.native.nativeMoves == 1);
    away.native.Stand(farRoad);
    Frames(8);
    now += 2000;
    Frames(4);
    CHECK(guest.Trips().LeashSeconds() == 10);
}

TEST_CASE_METHOD(TravelGames, "A down host still anchors the loaded grid and the return uses its latest spot",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    auto anchor = road;
    anchor.place.x += 150;
    away.native.Stand(farRoad);
    Frames(10);
    now += 2000;
    Frames(4);
    CHECK(guest.Trips().LeashSeconds() == 10);
    home.native.Stand(anchor);
    Frames(8);
    host.SetPlayer(ana, {first, false});
    now += 10000;
    Frames(16);
    CHECK(away.native.Here() == anchor);
    CHECK(away.native.nativeMoves == 2);
    CHECK(other.native.Here() == road);
    CHECK(guest.Trips().LeashSeconds() == 0);
}

TEST_CASE_METHOD(TravelGames, "A short excursion is quiet and guests count down independently",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(8);
    now += 1100;
    away.native.Stand(road);
    other.native.Stand(farRoad);
    Frames(10);
    now += 2000;
    Frames(10);
    CHECK(guest.Trips().LeashSeconds() == 0);
    CHECK(other.game.Trips().LeashSeconds() == 10);
    away.native.Stand(farRoad);
    Frames(8);
    now += 2000;
    Frames(8);
    CHECK(guest.Trips().LeashSeconds() == 10);
    CHECK(other.game.Trips().LeashSeconds() == 8);
    now += 8000;
    Frames(10);
    CHECK(other.native.Here() == road);
    CHECK(away.native.Here() == farRoad);
}

TEST_CASE_METHOD(TravelGames, "The host walking across the grid starts the private warning and walking back ends it",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    now += 1100;
    Frames(2);
    const auto reads = home.native.gridReads;
    Frames(100);
    CHECK(home.native.gridReads == reads);
    const auto start = home.native.grid;
    home.native.grid.cells = {{-3, 0}, {-2, 0}, {-1, 0}};
    home.native.Stand(farRoad);
    other.native.Stand(farRoad);
    Frames(8);
    now += 2000;
    Frames(4);
    REQUIRE(guest.Trips().LeashSeconds() == 10);
    CHECK(other.game.Trips().LeashSeconds() == 0);
    now += 9000;
    home.native.grid = start;
    home.native.Stand(road);
    other.native.Stand(road);
    Frames(8);
    CHECK(guest.Trips().LeashSeconds() == 0);
    home.native.grid.cells = {{-3, 0}, {-2, 0}, {-1, 0}};
    home.native.Stand(farRoad);
    other.native.Stand(farRoad);
    Frames(8);
    now += 2000;
    Frames(4);
    CHECK(guest.Trips().LeashSeconds() == 10);
    now += 9000;
    Frames(5);
    CHECK(away.native.Here() == road);
    now += 1000;
    Frames(9);
    Together(farRoad);
    now += 20000;
    Frames(5);
    CHECK(away.native.nativeMoves == 2);
}

TEST_CASE_METHOD(TravelGames, "An interrupted recall is replaced only after its deadline or cancelled on death",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(6);
    now += 2000;
    Frames(4);
    away.native.loading = true;
    now += 10000;
    Frames(5);
    REQUIRE(away.native.queue);
    const auto calls = away.native.follows.size();
    now += 14000;
    Frames(5);
    CHECK(away.native.follows.size() == calls);
    CHECK(guest.Trips().LeashSeconds() == 0);
    SECTION("The old trip cannot land after death")
    {
        host.SetPlayer(ben, {second, false});
        Frames(5);
        away.native.loading = false;
        now += 8000; // A return after ten quiet seconds is a respawn, not a leash recall.
        Frames(8);
        CHECK(away.native.Here() == farRoad);
        CHECK(away.native.follows.size() == calls);
    }
    SECTION("A party door cancels the unconsumed recall")
    {
        home.native.queue = QueuedMove{cave, 0, true};
        Frames(12);
        away.native.loading = false;
        Frames(10);
        Together(cave);
        CHECK(away.native.cancelled == 1);
        now += 17000;
        Frames(10);
        Together(cave);
        CHECK(away.native.follows.size() == calls + 1);
    }
    SECTION("Retry uses the host's new spot")
    {
        auto moved = road;
        moved.place.y += 100;
        home.native.Stand(moved);
        Frames(5);
        now += 1000;
        Frames(12);
        REQUIRE(away.native.follows.size() == calls + 1);
        away.native.loading = false;
        Frames(10);
        CHECK(away.native.Here() == moved);
        CHECK(other.native.Here() == road);
    }
}

TEST_CASE_METHOD(TravelGames, "Disabling the leash ends a warning until re-enabled and departure forgets it",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(6);
    now += 2000;
    Frames(4);
    CHECK(guest.Trips().LeashSeconds() == 10);
    guest.Trips().Leash(false);
    Frames(5);
    now += 15000;
    Frames(5);
    CHECK(guest.Trips().LeashSeconds() == 0);
    CHECK(away.native.Here() == farRoad);
    host.Trips().Leash({});
    Frames(6);
    now += 2000;
    Frames(4);
    CHECK(guest.Trips().LeashSeconds() == 10);
    host.Leave(ben);
    now += 16000;
    Frames(10);
    CHECK(away.native.Here() == farRoad);
    CHECK(other.native.Here() == road);
}

TEST_CASE_METHOD(TravelGames, "An exterior cell attaching during grace prevents a false countdown",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(8);
    home.native.grid.cells.push_back({-3, 0});
    now += 2500;
    Frames(8);
    CHECK(guest.Trips().LeashSeconds() == 0);
    now += 10000;
    Frames(8);
    CHECK(away.native.Here() == farRoad);
}

TEST_CASE_METHOD(TravelGames, "A script can move one player around the host landscape but leaving it takes everyone",
                 "[travel][req:features/travel:R1]")
{
    Outdoors();
    auto nearby = road;
    nearby.place.x = -8000;
    nearby.place.cell = SubjectId{0x107};
    away.native.queue = QueuedMove{nearby};
    Frames(12);
    CHECK(away.native.Here() == nearby);
    CHECK(home.native.Here() == road);
    CHECK(other.native.Here() == road);
    away.native.queue = QueuedMove{farRoad};
    Frames(16);
    Together(farRoad);
    CHECK(home.native.nativeMoves == 2);
    CHECK(away.native.nativeMoves == 3);
}

TEST_CASE_METHOD(TravelGames, "A recall landing outside the new host grid retries without a second countdown",
                 "[travel][leash][req:features/travel:R2]")
{
    Outdoors();
    away.native.Stand(farRoad);
    Frames(10);
    now += 2000;
    Frames(6);
    REQUIRE(guest.Trips().LeashSeconds() == 10);
    away.native.loading = true;
    now += 10000;
    Frames(6);
    REQUIRE(away.native.queue);
    REQUIRE(away.native.queue->target == road);

    auto destination = road;
    destination.place.x = 6 * 4096.f;
    destination.place.cell = SubjectId{0x115};
    home.native.grid.cells = {{5, 0}, {6, 0}, {7, 0}};
    home.native.Stand(destination);
    other.native.Stand(destination);
    Frames(10);
    away.native.loading = false;
    Frames(10);
    REQUIRE(away.native.Here() == road);
    now += 13000;
    Frames(8);
    CHECK(guest.Trips().LeashSeconds() == 0);
    CHECK(away.native.Here() == road);
    now += 2000;
    Frames(12);
    Together(destination);
    CHECK(away.native.nativeMoves == 3);
    CHECK(guest.Trips().LeashSeconds() == 0);
    CHECK(other.native.nativeMoves == 1);
}
