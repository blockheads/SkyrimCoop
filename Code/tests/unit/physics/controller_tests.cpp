#include <catch2/catch.hpp>
#include <movement/MovementTypes.h>
#include <movement/rules/Path.h>
#include <numbers>

using namespace Coop;

TEST_CASE("A stepped copy keeps small height differences off the capsule",
          "[physics][copy-step][req:features/movement:E3]")
{
    const DriveGoal goal{{SubjectId{8}, 0, 0, 100}};
    CHECK(CopyHeight(0, 0, 99, goal) == 100);
    CHECK(CopyHeight(0.04f, 0, 100.6f, goal) == 100);
    CHECK(CopyHeight(3, 0, 99, goal) == 99);
    CHECK(CopyHeight(0, 0, 80, goal) == 80);
    CHECK(CopyHeight(0, 0, 96, goal) == 96);
    CHECK(CopyHeight(0.5f, 0, 99, goal) == 99);
}

TEST_CASE("A ridden horse follows the saddle height only where its feet meet the driver's path",
          "[mounts][bank][copy-step][req:general/close-enough:R1]")
{
    const DriveGoal goal{{SubjectId{8}, 0, 0, -256.17f}, true};
    CHECK(CopyHeight(-0.06f, 0.07f, -241.52f, goal) == goal.place.z);
    CHECK(CopyHeight(0.5f, 0, -241.52f, goal) == -241.52f);
    CHECK(CopyHeight(0, 0, goal.place.z + 64, goal) == goal.place.z + 64);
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
