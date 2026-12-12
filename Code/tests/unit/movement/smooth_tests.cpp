#include <catch2/catch.hpp>
#include <core/rules/Playback.h>
#include <movement/rules/Motion.h>

using namespace Coop;

TEST_CASE("A fast display pays back fractional clock steps after jitter and stays current for an hour",
          "[copy-clock][req:general/close-enough:R4]")
{
    auto time = AdvanceClock({}, 1000, {});
    const Arrival late{1000, 650};
    for (uint64_t now = 1007; now < 4000; now += 7)
        time = AdvanceClock(time, now, {&late, 1});
    CHECK(time.now - time.tick == 400);
    const auto end = time.now + 3600000;
    bool smooth = true;
    while (time.now < end)
    {
        const auto next = AdvanceClock(time, time.now + 7, {});
        smooth &= next.tick >= time.tick + 7 && next.tick <= time.tick + 8;
        time = next;
    }
    CHECK(smooth);
    CHECK(time.now - time.tick == 60);
    CHECK(AdvanceClock(time, time.now - 1, {}).tick == time.tick);
}

TEST_CASE("Both ends must be grounded for a controller step and a turn takes the short arc",
          "[copy-step][req:general/close-enough:R2]")
{
    const ActorSample first{{}, {}, 100, {SubjectId{1}, 0, 0, 0, 6.2f}};
    const ActorSample next{{}, {}, 200, {SubjectId{1}, 0, 0, 40, .1f, 0, false}};
    const auto half = Interpolate(first, next, 150);
    CHECK_FALSE(half.grounded);
    CHECK(half.yaw > 6.2f);
    CHECK(half.z == 20);
    CHECK(Interpolate(first, next, 200) == next.place);
}
