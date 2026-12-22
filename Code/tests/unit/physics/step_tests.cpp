#include <catch2/catch.hpp>
#include <limits>
#include <physics/rules/Step.h>

using namespace Coop;

TEST_CASE("Havok keeps Skyrim's step unless the frame is shorter", "[physics][havok-step]")
{
    // At 144 fps Skyrim's 1/60 is 2.4 frames long, which wakes resting clutter.
    CHECK(HavokStep(1.f / 144.f) == 1.f / 144.f);
    // At 60 fps the game's clock reads 16 or 17 ms. Steps that halve on the longer frames keep a ragdoll from settling.
    CHECK(HavokStep(0.016f) == 0.016f);
    CHECK(HavokStep(0.017f) == 1.f / 60.f);
    CHECK(HavokStep(1.f / 25.f) == 1.f / 60.f);
}

TEST_CASE("An invalid interval never becomes a Havok setting", "[physics][havok-step]")
{
    CHECK_FALSE(HavokStep(0));
    CHECK_FALSE(HavokStep(-0.1f));
    CHECK_FALSE(HavokStep(std::numeric_limits<float>::quiet_NaN()));
    CHECK_FALSE(HavokStep(std::numeric_limits<float>::infinity()));
}
