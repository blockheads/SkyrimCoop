#include <catch2/catch.hpp>
#include <copy/rules/Noise.h>
#include <limits>
using namespace Coop;

TEST_CASE("A copy's action noise runs out as its owner's does", "[copies][stealth]")
{
    // 37347 at 0x14067A046: a timer above 0 loses the frame's seconds; at or below 0 the noise clears.
    CHECK(CountDownNoise({50, 5.f}, 0.25f) == ActionNoise{50, 4.75f});
    CHECK(CountDownNoise({50, 0.1f}, 0.25f).value == 50);
    CHECK(CountDownNoise({50, -0.15f}, 0.25f) == ActionNoise{0, -0.15f});
    CHECK(CountDownNoise({50, 0.f}, 0.25f).value == 0);
    CHECK(CountDownNoise({0, 0.f}, 0.25f) == ActionNoise{0, 0.f});
    // A player's copy keeps its owner's noise (Senses): the timer never runs out.
    const float forever = std::numeric_limits<float>::max();
    CHECK(CountDownNoise({100, forever}, 0.25f) == ActionNoise{100, forever});
}
