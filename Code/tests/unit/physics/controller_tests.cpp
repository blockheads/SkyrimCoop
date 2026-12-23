#include <catch2/catch.hpp>
#include <cmath>
#include <movement/MovementTypes.h>
#include <movement/rules/Motion.h>
#include <movement/rules/Path.h>
#include <numbers>

using namespace Coop;

namespace
{
// Its controller put it there. Nothing lowers it onto its feet.
FootPlacement At(float aX, float aY, float aZ)
{
    return {aX, aY, aZ, aZ, 1.f / 60};
}
} // namespace

TEST_CASE("A stepped copy keeps small height differences off the capsule",
          "[physics][copy-step][req:features/movement:E3]")
{
    const Location goal{SubjectId{8}, 0, 0, 100};
    CHECK(StepHeight(At(0, 0, 99), goal, false, false).height == 100);
    CHECK(StepHeight(At(0.04f, 0, 100.6f), goal, false, false).height == 100);
    CHECK(StepHeight(At(3, 0, 99), goal, false, false).height == 99);
    CHECK(StepHeight(At(0, 0, 80), goal, false, false).height == 80);
    CHECK(StepHeight(At(0, 0, 96), goal, false, false).height == 96);
    CHECK(StepHeight(At(0.5f, 0, 99), goal, false, false).height == 99);
}

TEST_CASE("A copy's own feet decide its height on a slope at any frame rate",
          "[physics][copy-step][req:features/movement:E9]")
{
    const Location goal{SubjectId{8}, 0, 0, 100};
    for (const float seconds : {0.1f, 1.f / 30, 1.f / 60, 1.f / 144})
    {
        // Riverwood: 43690 went 16% of the way in a frame of 1/60 s.
        const float part = 1 - std::exp(-10.5f * seconds);
        const auto stand = [&](float aGround) {
            float z = goal.z;
            for (int frames = static_cast<int>(2 / seconds); frames >= 0; --frames)
            {
                const float next = StepHeight({0, 0, z, z + (aGround - z) * part, seconds}, goal, false, false).height;
                CHECK(next <= z); // It never comes back up.
                z = next;
            }
            return z;
        };
        CAPTURE(seconds);
        CHECK(stand(98.5f) == goal.z);
        CHECK(stand(95) == goal.z);
        CHECK(stand(90) == Approx(90).margin(0.1));
        CHECK(stand(78) == Approx(78).margin(0.1));
    }
    // The driver's horse already stands on its feet.
    CHECK(StepHeight({0, 0, 100, 96.5f, 1.f / 60}, goal, true, false).height == goal.z);
}

TEST_CASE("The Riverwood horse's vertical sway exceeds a controller floor correction",
          "[mounts][bank][copy-step][req:features/movement:E3]")
{
    const Location goal{SubjectId{8}, 0, 0, -256.17f};
    CHECK(StepHeight(At(-0.06f, 0.07f, -241.52f), goal, false, false).height == -241.52f);
    CHECK(StepHeight(At(0.5f, 0, -241.52f), goal, false, false).height == -241.52f);
    CHECK(StepHeight(At(0, 0, goal.z + 64), goal, true, false).height == goal.z + 64);
}

TEST_CASE("Only the driver's path can lift the horse a whole step ahead of playback",
          "[mounts][bank][copy-step][req:general/close-enough:R2]")
{
    Location goal{SubjectId{8}, 18086, 0, -152};
    const auto early = StepHeight(At(18090, 0, -36.5f), goal, true, false);
    CHECK(early.height == goal.z);
    CHECK(early.earlyClimb);
    CHECK_FALSE(StepHeight(At(18090, 0, -36.5f), goal, false, false).earlyClimb);
    CHECK(StepHeight(At(18090, 0, -36.5f), goal, false, false).height == -36.5f);
    CHECK_FALSE(StepHeight(At(18090, 0, goal.z + 64), goal, true, false).earlyClimb);
    CHECK_FALSE(StepHeight(At(18090, 0, goal.z - 115), goal, true, false).earlyClimb);
    CHECK_FALSE(StepHeight(At(18170, 0, -36.5f), goal, true, false).earlyClimb);
    const auto floor = StepHeight(At(18086, 0, goal.z + 1), goal, true, false);
    CHECK(floor.height == goal.z);
    CHECK_FALSE(floor.earlyClimb);
    goal.grounded = false;
    CHECK_FALSE(StepHeight(At(18090, 0, -36.5f), goal, true, false).earlyClimb);
}

TEST_CASE("Foot placement cannot ground an airborne horse at its driver's mark",
          "[mounts][bank][airborne-ride][req:general/close-enough:R2]")
{
    Location flight{SubjectId{8}, 18216.5f, -46723.33f, -39.06f};
    flight.grounded = false;
    const auto dip = StepHeight(At(flight.x, flight.y, -77.77f), flight, true, false);
    CHECK(dip.height == flight.z);
    CHECK_FALSE(dip.earlyClimb);
    CHECK(StepHeight(At(flight.x, flight.y, -77.77f), flight, false, false).height == -77.77f);
    CHECK(StepHeight(At(flight.x + 0.9f, flight.y, -77.77f), flight, true, false).height == flight.z);
    flight.grounded = true;
    CHECK(StepHeight(At(flight.x, flight.y, -47.06f), flight, true, false).height == -47.06f);
}

TEST_CASE("A stopped horse can stand on the rock with its feet below the capsule",
          "[mounts][bank][stopped-ride][req:general/close-enough:R2]")
{
    const Location goal{SubjectId{8}, 18278.2f, -46676.05f, -165.02f};
    const auto high = StepHeight(At(18278.18f, -46676.09f, -131.09f), goal, true, true);
    CHECK(high.height == goal.z);
    CHECK_FALSE(high.earlyClimb);
    CHECK(StepHeight(At(goal.x, goal.y, -131.09f), goal, true, false).height == -131.09f);
    CHECK(StepHeight(At(goal.x, goal.y, -131.09f), goal, false, true).height == -131.09f);
    CHECK(StepHeight(At(goal.x + 0.5f, goal.y, -131.09f), goal, true, true).height == -131.09f);
    CHECK(StepHeight(At(goal.x, goal.y, goal.z + 16), goal, true, true).height == goal.z + 16);
    CHECK(StepHeight(At(goal.x, goal.y, goal.z - 34), goal, true, true).height == goal.z - 34);
    CHECK(StepHeight(At(goal.x, goal.y, goal.z + 65), goal, true, true).earlyClimb);
}

TEST_CASE("The controller takes the displacement in its own frame and ignores sub-unit jitter",
          "[physics][copy-step][req:features/movement:R2]")
{
    constexpr float right = std::numbers::pi_v<float> / 2;
    CHECK(CopyTranslation(0.04f, 0, 0, 0) == LocalStep{});
    CHECK(CopyTranslation(0, 0.3f, -0.3f, 1) == LocalStep{});
    CHECK(CopyTranslation(0, 10, 0, 0) == LocalStep{0, 10, 0});
    const auto forward = CopyTranslation(10, 0, 2, right);
    CHECK(forward.x == Approx(0).margin(0.0001));
    CHECK(forward.y == Approx(10));
    CHECK(forward.z == 2);
    CHECK(CopyTranslation(0, 10, 0, right).x == Approx(-10));
}

TEST_CASE("A standing copy joins the path on the short turn after a fall",
          "[physics][copy-step][req:general/close-enough:R2]")
{
    const Location start{SubjectId{8}, 50, 0, 0, 6.2f}, target{SubjectId{8}, 0, 0, 0, 0.1f};
    const auto offset = CorrectPath(start, target, 700);
    REQUIRE(offset.duration);
    float x = start.x;
    for (uint64_t t = 700; t < 700 + offset.duration; ++t)
    {
        const auto place = FollowPath(target, offset, t);
        CHECK(place.x <= x);
        CHECK(x - place.x < 1);
        CHECK(place.yaw < 0.11f);
        CHECK(place.yaw > -0.11f);
        x = place.x;
    }
    CHECK(FollowPath(target, offset, 700 + offset.duration) == target);
}
