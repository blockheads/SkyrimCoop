// The host's script-animated objects out of its sight (docs/design/traps.md): held for a while, each animation again.
#include <catch2/catch.hpp>

#include <animation/ClipHolds.h>

TEST_CASE("An animated object is held for a clip's time, from its last animation", "[ClipHolds]")
{
    ClipHolds<int> holds;
    const ClipHolds<int>::TimePoint cStart{};
    CHECK_FALSE(holds.Held(1, cStart));
    holds.Hold(1, cStart);
    CHECK(holds.Held(1, cStart + std::chrono::seconds(14)));
    CHECK_FALSE(holds.Held(2, cStart));
    CHECK_FALSE(holds.Held(1, cStart + ClipHolds<int>::kHeld));
    holds.Hold(1, cStart + std::chrono::seconds(10));
    CHECK(holds.Held(1, cStart + std::chrono::seconds(20)));
}

TEST_CASE("Off-camera checks leave the clock idle before a hold, after expiry and after detach", "[ClipHolds]")
{
    ClipHolds<int> holds;
    ClipHolds<int>::TimePoint now{};
    int reads{};
    const auto clock = [&] {
        ++reads;
        return now;
    };
    CHECK_FALSE(holds.HeldIfActive(1, clock));
    CHECK(reads == 0);
    holds.Hold(1, now);
    now += std::chrono::seconds(1);
    holds.Hold(2, now);
    now += std::chrono::seconds(14);
    CHECK_FALSE(holds.HeldIfActive(1, clock));
    CHECK(holds.HeldIfActive(2, clock));
    now += std::chrono::seconds(1);
    CHECK_FALSE(holds.HeldIfActive(2, clock));
    CHECK_FALSE(holds.HeldIfActive(3, clock));
    CHECK(reads == 3);
    holds.Hold(1, now);
    CHECK(holds.HeldIfActive(1, clock));
    holds.Clear();
    CHECK_FALSE(holds.HeldIfActive(1, clock));
    CHECK(reads == 4);
}
