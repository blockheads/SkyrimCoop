// A snapped door rests where a played Open or Close ends (docs/re/systems/animation-objects.md, "A snapped door").
#include <catch2/catch.hpp>

#include <OpenPose.h>

TEST_CASE("A snapped sequence starts at its end key, unless it loops", "[OpenPose]")
{
    constexpr uint32_t cLoop = 0, cReverse = 1, cClamp = 2;
    // RuinsWoodDoor01's Open: 0.6667 s at frequency 1; at half speed its end is twice as far in local time.
    CHECK(OpenPose::EndOffset(cClamp, 1.f, 0.6667f) == 0.6667f);
    CHECK(OpenPose::EndOffset(cReverse, 0.5f, 0.6667f) == 0.6667f / 0.5f);
    CHECK_FALSE(OpenPose::EndOffset(cLoop, 1.f, 0.6667f));
    CHECK_FALSE(OpenPose::EndOffset(cClamp, 0.f, 0.6667f));
}
