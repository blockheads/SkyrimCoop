#include <catch2/catch.hpp>
#include <mounts/CopyExitExchange.h>
#include <mounts/rules/CopyExit.h>

using namespace Coop;
namespace
{
constexpr ActorKey rider{WorldId{1}, {SubjectId{3}, LifeId{4}}, 0x14, 5, 6, 7};
constexpr uint32_t road{9}, inn{10};
} // namespace

TEST_CASE("Replay keeps a copy's sit only while it waits for its exit clip's end", "[mounts][copy-exit]")
{
    // native-mounted-join 192117: replay's 0 before 42835 left the bones on the horse's layer for 12 s.
    CHECK(DecideSitWrite({}, 4, 0, true, road) == SitWrite::Write);
    CHECK(DecideSitWrite(road, 4, 0, true, road) == SitWrite::Defer);
    CHECK(DecideSitWrite(road, 3, 0, true, road) == SitWrite::Defer);
    // Its owner still leaving: the same sit keeps the wait.
    CHECK(DecideSitWrite(road, 4, 4, true, road) == SitWrite::Write);
    // A new seat, a finished exit, another cell, an offscreen copy: replay's sit as before.
    CHECK(DecideSitWrite(road, 4, 3, true, road) == SitWrite::Release);
    CHECK(DecideSitWrite(road, 0, 0, true, road) == SitWrite::Release);
    CHECK(DecideSitWrite(road, 4, 0, true, inn) == SitWrite::Release);
    CHECK(DecideSitWrite(road, 4, 0, false, road) == SitWrite::Release);
}

TEST_CASE("The main thread finishes a kept exit only for the same copy still in that seat", "[mounts][copy-exit]")
{
    const CopyExit exit{rider, road, 4};
    const ExitReading same{rider, road, 4, true};
    CHECK(FinishesExit(exit, same));
    CHECK_FALSE(FinishesExit(exit, {}));
    auto other = rider;
    other.body.life = LifeId{8};
    CHECK_FALSE(FinishesExit(exit, {other, road, 4, true}));
    other = rider;
    other.model = 60;
    CHECK_FALSE(FinishesExit(exit, {other, road, 4, true}));
    other = rider;
    other.registration = 50;
    CHECK_FALSE(FinishesExit(exit, {other, road, 4, true}));
    CHECK_FALSE(FinishesExit(exit, {rider, inn, 4, true}));
    // 42835 already left (0) or a newer seat began (3).
    CHECK_FALSE(FinishesExit(exit, {rider, road, 0, true}));
    CHECK_FALSE(FinishesExit(exit, {rider, road, 3, true}));
    CHECK_FALSE(FinishesExit(exit, {rider, road, 4, false}));
}

TEST_CASE("A kept exit is posted once, and a new seat or another model drops it", "[mounts][copy-exit]")
{
    CopyExits exits;
    CHECK(exits.Write(rider, 4, 0, true, road));
    exits.Await(rider, road);
    CHECK(exits.Write(rider, 4, 4, true, road));
    CHECK_FALSE(exits.Write(rider, 4, 0, true, road));
    CHECK_FALSE(exits.Write(rider, 4, 0, true, road));
    CHECK(exits.Take() == std::vector{CopyExit{rider, road, 4}});
    CHECK(exits.Take().empty());
    CHECK(exits.Write(rider, 4, 0, true, road));

    // Remounted before the main thread looked: its posted exit goes with it.
    exits.Await(rider, road);
    CHECK_FALSE(exits.Write(rider, 4, 0, true, road));
    CHECK(exits.Write(rider, 4, 3, true, road));
    CHECK(exits.Take().empty());
    CHECK(exits.Write(rider, 3, 0, true, road));

    // Another model, life or game's actor never matches the waiting one.
    exits.Await(rider, road);
    auto rebuilt = rider;
    rebuilt.model = 60;
    CHECK(exits.Write(rebuilt, 4, 0, true, road));
    auto other = rider;
    other.body.actor = SubjectId{30};
    CHECK(exits.Write(other, 4, 0, true, road));
    CHECK(exits.Take().empty());

    // A later wait for the same copy replaces the earlier one.
    exits.Await(rebuilt, road);
    CHECK(exits.Write(rider, 4, 0, true, road));
    CHECK_FALSE(exits.Write(rebuilt, 4, 0, true, road));
    CHECK(exits.Take() == std::vector{CopyExit{rebuilt, road, 4}});
}
