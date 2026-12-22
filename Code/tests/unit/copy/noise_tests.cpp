#include <catch2/catch.hpp>
#include <copy/rules/Noise.h>
#include <limits>
using namespace Coop;

TEST_CASE("A copy's action noise runs out as its owner's does", "[copies][stealth]")
{
    // 37347 at 0x14067A046: a timer above 0 loses the frame's seconds; at or below 0 the noise clears.
    CHECK(KeepCopy({}, {50, 5.f}, 0.25f).noise == ActionNoise{50, 4.75f});
    CHECK(KeepCopy({}, {50, 0.1f}, 0.25f).noise.value == 50);
    CHECK(KeepCopy({}, {50, -0.15f}, 0.25f).noise == ActionNoise{0, -0.15f});
    CHECK(KeepCopy({}, {50, 0.f}, 0.25f).noise.value == 0);
    CHECK(KeepCopy({}, {0, 0.f}, 0.25f).noise == ActionNoise{0, 0.f});
    // A player's copy keeps its owner's noise (Senses): the timer never runs out.
    const float forever = std::numeric_limits<float>::max();
    CHECK(KeepCopy({}, {100, forever}, 0.25f).noise == ActionNoise{100, forever});
}
