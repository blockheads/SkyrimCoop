#include <catch2/catch.hpp>
#include <movement/MovementTypes.h>
#include <movement/rules/Motion.h>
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

TEST_CASE("Foot placement cannot ground an airborne horse at its driver's mark",
          "[mounts][bank][airborne-ride][req:general/close-enough:R2]")
{
    Location flight{SubjectId{8}, 18216.5f, -46723.33f, -39.06f};
    flight.grounded = false;
    const auto dip = StepHeight(flight.x, flight.y, -77.77f, flight, true);
    CHECK(dip.height == flight.z);
    CHECK_FALSE(dip.earlyClimb);
    CHECK(StepHeight(flight.x, flight.y, -77.77f, flight, false).height == -77.77f);
    CHECK(StepHeight(flight.x + 0.5f, flight.y, -77.77f, flight, true).height == -77.77f);
    flight.grounded = true;
    CHECK(StepHeight(flight.x, flight.y, -47.06f, flight, true).height == -47.06f);
}

TEST_CASE("A stopped horse can stand on the rock with its feet below the capsule",
          "[mounts][bank][stopped-ride][req:general/close-enough:R2]")
{
    const Location goal{SubjectId{8}, 18278.2f, -46676.05f, -165.02f};
    const auto high = StepHeight(18278.18f, -46676.09f, -131.09f, goal, true, true);
    CHECK(high.height == goal.z);
    CHECK_FALSE(high.earlyClimb);
    CHECK(StepHeight(goal.x, goal.y, -131.09f, goal, true, false).height == -131.09f);
    CHECK(StepHeight(goal.x, goal.y, -131.09f, goal, false, true).height == -131.09f);
    CHECK(StepHeight(goal.x + 0.5f, goal.y, -131.09f, goal, true, true).height == -131.09f);
    CHECK(StepHeight(goal.x, goal.y, goal.z + 16, goal, true, true).height == goal.z + 16);
    CHECK(StepHeight(goal.x, goal.y, goal.z - 34, goal, true, true).height == goal.z - 34);
    CHECK(StepHeight(goal.x, goal.y, goal.z + 65, goal, true, true).earlyClimb);
}

TEST_CASE("A ridden copy is placed on this game's ground, never under it", "[movement][mounts][airborne-ride]")
{
    // 035449-W1-host f139: the driver's goal 9 units under the slope at the horse's front end.
    Location goal{{}, 18340.8f, -46654.3f, -142.8f};
    goal.grounded = false;
    CHECK(PlaceHeight(goal, -134.f).z == -134.f);
    CHECK(PlaceHeight(goal, -150.f).z == -142.8f);
    CHECK(PlaceHeight(goal, std::nullopt) == goal);
    auto lifted = goal;
    lifted.z = -134.f;
    CHECK(PlaceHeight(goal, -134.f) == lifted);
    auto ghost = goal;
    ghost.collides = false;
    CHECK(PlaceHeight(ghost, -134.f) == ghost);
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
