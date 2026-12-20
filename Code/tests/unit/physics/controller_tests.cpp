#include <catch2/catch.hpp>
#include <movement/MovementTypes.h>
#include <movement/rules/Path.h>
#include <numbers>

using namespace Coop;

TEST_CASE("A stepped copy keeps small height differences off the capsule",
          "[physics][copy-step][req:features/movement:E3]")
{
    const Location goal{SubjectId{8}, 0, 0, 100};
    CHECK(StepHeight(0, 0, 99, goal).height == 100);
    CHECK(StepHeight(0.04f, 0, 100.6f, goal).height == 100);
    CHECK(StepHeight(3, 0, 99, goal).height == 99);
    CHECK(StepHeight(0, 0, 80, goal).height == 80);
    CHECK(StepHeight(0, 0, 96, goal).height == 96);
    CHECK(StepHeight(0.5f, 0, 99, goal).height == 99);
}

TEST_CASE("The Riverwood horse's vertical sway exceeds a controller floor correction",
          "[mounts][bank][copy-step][req:features/movement:E3]")
{
    const Location goal{SubjectId{8}, 0, 0, -256.17f};
    CHECK(StepHeight(-0.06f, 0.07f, -241.52f, goal).height == -241.52f);
    CHECK(StepHeight(0.5f, 0, -241.52f, goal).height == -241.52f);
    CHECK(StepHeight(0, 0, goal.z + 16, goal, true).height == goal.z + 16);
}

TEST_CASE("Only the driver's path can lift the horse a whole step ahead of playback",
          "[mounts][bank][copy-step][req:general/close-enough:R2]")
{
    Location goal{SubjectId{8}, 18086, 0, -152};
    const auto early = StepHeight(18090, 0, -36.5f, goal, true);
    CHECK(early.height == goal.z);
    CHECK(early.earlyClimb);
    CHECK_FALSE(StepHeight(18090, 0, -36.5f, goal, false).earlyClimb);
    CHECK(StepHeight(18090, 0, -36.5f, goal, false).height == -36.5f);
    CHECK_FALSE(StepHeight(18090, 0, goal.z + 16, goal, true).earlyClimb);
    CHECK_FALSE(StepHeight(18110, 0, goal.z + 64, goal, true).earlyClimb);
    CHECK_FALSE(StepHeight(18090, 0, goal.z - 115, goal, true).earlyClimb);
    CHECK_FALSE(StepHeight(18170, 0, -36.5f, goal, true).earlyClimb);
    const auto floor = StepHeight(18086, 0, goal.z + 1, goal, true);
    CHECK(floor.height == goal.z);
    CHECK_FALSE(floor.earlyClimb);
    goal.grounded = false;
    CHECK_FALSE(StepHeight(18090, 0, -36.5f, goal, true).earlyClimb);
}

TEST_CASE("A ridden horse that misses the ledge its driver rode over is put back on the path",
          "[mounts][bank][copy-step][req:general/close-enough:R2]")
{
    // native-mounts-bank, 2026-12-20: 34 units under the rock's edge, 5 units to its side.
    Location goal{SubjectId{8}, 18299, 0, -125};
    const auto sunk = StepHeight(18304, 0, -159, goal, true);
    CHECK(sunk.height == goal.z);
    CHECK(sunk.earlyClimb);
    CHECK_FALSE(StepHeight(18304, 0, -159, goal, false).earlyClimb);
    CHECK_FALSE(StepHeight(18304, 0, goal.z - 16, goal, true).earlyClimb);
    // 25 units up on the rock above its driver, for as long as they stood there.
    const auto perched = StepHeight(18299, 0, goal.z + 25, goal, true);
    CHECK(perched.height == goal.z);
    CHECK(perched.earlyClimb);
    CHECK_FALSE(StepHeight(18299, 0, goal.z + 25, goal, false).earlyClimb);
    // Riding, its own controller climbs back each frame: pulled down every other frame, it shook 10 to 25 units.
    CHECK_FALSE(StepHeight(18301, 0, goal.z + 25, goal, true).earlyClimb);
    // Further down, the main loop places it anyway.
    CHECK_FALSE(StepHeight(18304, 0, goal.z - 65, goal, true).earlyClimb);
    // On a slope it can be behind its path, and lower.
    CHECK_FALSE(StepHeight(18320, 0, -159, goal, true).earlyClimb);
    goal.grounded = false;
    CHECK_FALSE(StepHeight(18304, 0, -159, goal, true).earlyClimb);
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
