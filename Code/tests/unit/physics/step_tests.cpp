#include <catch2/catch.hpp>
#include <limits>
#include <physics/rules/Step.h>

using namespace Coop;

TEST_CASE("Havok steps with the frame at any frame rate", "[physics][havok-step]")
{
    // S4: at 144 fps the step is the frame, not 1/60 (2.4 frames, which wakes resting clutter).
    CHECK(HavokStep(1.f / 144.f, 5).value() == Approx(1.f / 144.f));
    CHECK(HavokStep(1.f / 60.f, 5).value() == Approx(1.f / 60.f));
    // A long frame splits into equal steps no longer than 1/60, as far as the step count allows.
    CHECK(HavokStep(1.f / 25.f, 5).value() == Approx(1.f / 75.f));
    CHECK(HavokStep(0.5f, 5).value() == Approx(0.1f));
    CHECK(HavokStep(1.f / 25.f, 1).value() == Approx(1.f / 25.f));
}

TEST_CASE("An invalid interval never becomes a Havok setting", "[physics][havok-step]")
{
    CHECK_FALSE(HavokStep(0, 5));
    CHECK_FALSE(HavokStep(-0.1f, 5));
    CHECK_FALSE(HavokStep(std::numeric_limits<float>::quiet_NaN(), 5));
    CHECK_FALSE(HavokStep(std::numeric_limits<float>::infinity(), 5));
    CHECK(HavokStep(0.5f, 0).value() == Approx(0.5f));
    CHECK(HavokStep(0.5f, UINT32_MAX).value() == Approx(1.f / 60.f));
}
