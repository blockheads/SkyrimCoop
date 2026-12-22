#include <catch2/catch.hpp>

#include <harness/TestHarness/Play/ActionSteer.h>

#include <cmath>

using namespace TestHarness::ActionSteer;

TEST_CASE("An angle's error is the short way round", "[action-steer]")
{
    CHECK(AngleError(10.f, 350.f) == Approx(20.f));
    CHECK(AngleError(350.f, 10.f) == Approx(-20.f));
    CHECK(AngleError(-170.f, 170.f) == Approx(20.f));
    CHECK(AngleError(90.f, 90.f) == Approx(0.f));
}

TEST_CASE("Facing and steering share north, east and downward pitch", "[action-steer]")
{
    CHECK(AimRadians(0.f, 1.f, 0.f).yaw == Approx(0.f));
    const auto aim = AimRadians(1.f, 0.f, 1.f);
    CHECK(aim.yaw == Approx(1.5707963f));
    CHECK(aim.pitch == Approx(0.7853982f));
    CHECK(AimRadians(-3.f, 4.f, -5.f).pitch == Approx(-0.7853982f));
}

TEST_CASE("Placement checks both sides of the requested bearing before farther spots", "[action-steer]")
{
    CHECK(Bearing(-10.f, 0) == 350.f);
    CHECK(Bearing(350.f, 1) == 10.f);
    CHECK(Bearing(350.f, 2) == 330.f);
    CHECK(Bearing(350.f, 3) == 30.f);
    CHECK(Bearing(350.f, 17) == 170.f);
}

namespace
{
// A player's view turned by counts at an unknown sensitivity (and maybe inverted), with a frame now and then
// dropping the input.
struct View
{
    float At = 0.f;
    float DegreesPerCount{};
    int Frame = 0;
    void Turn(int32_t aCounts)
    {
        if (++Frame % 7 != 0)
            At = std::fmod(At + static_cast<float>(aCounts) * DegreesPerCount + 360.f, 360.f);
    }
};
} // namespace

TEST_CASE("A turn reaches its goal without passing it, at any sensitivity, never faster than allowed", "[action-steer]")
{
    for (const float cSensitivity : {0.005f, 0.0225f, 0.15f, -0.0225f})
    {
        INFO("degrees per count " << cSensitivity);
        View view{.At = 10.f, .DegreesPerCount = cSensitivity};
        Axis axis;
        const float cGoal = 100.f, cMax = 1.f;
        float before = view.At;
        int frames = 0;
        for (; frames < 400 && std::fabs(AngleError(cGoal, view.At)) > 0.5f; ++frames)
        {
            view.Turn(axis.Step(cGoal, view.At, cMax, 0.25f));
            // No frame turns much more than the cap: it measures with single counts first.
            CHECK(std::fabs(AngleError(view.At, before)) <= cMax * 1.5f + 0.01f);
            CHECK(AngleError(cGoal, view.At) > -0.5f); // never past the goal
            before = view.At;
        }
        CHECK(std::fabs(AngleError(cGoal, view.At)) <= 0.5f);
        CHECK(frames < 200); // 90 degrees at 1 a frame, with every seventh frame lost
    }
}

TEST_CASE("A reversed mouse response cannot cancel the learned scale", "[action-steer]")
{
    Axis axis;
    CHECK(axis.Step(45.f, 0.f, 1.f, 0.25f) == 1);
    CHECK(axis.Step(45.f, 0.125f, 1.f, 0.25f) == 8);
    CHECK(axis.Step(45.f, -0.875f, 1.f, 0.25f) == -8);
}

TEST_CASE("An unresponsive view bounds its probes and can start moving after a fade", "[action-steer]")
{
    Axis axis;
    for (int frame = 0; frame < 30; ++frame)
        CHECK(std::abs(axis.Step(10.f, 355.f, 1.f, 0.1f)) <= 256);
    CHECK(axis.Step(10.f, 359.f, 1.f, 0.1f) == 64);
    CHECK(axis.Step(10.f, 10.f, 1.f, 0.1f) == 0);
}

TEST_CASE("A watch keeps a value's lowest and highest with their frames", "[action-steer]")
{
    Extremes seen;
    seen.Add(5.f, 1);
    seen.Add(2.f, 2);
    seen.Add(9.f, 3);
    seen.Add(4.f, 4);
    CHECK(*seen.Min == 2.f);
    CHECK(seen.MinFrame == 2);
    CHECK(*seen.Max == 9.f);
    CHECK(seen.MaxFrame == 3);
}

TEST_CASE("A spot's floor may stand only so far above the target, when the caller sets how far", "[action-steer]")
{
    CHECK(WithinRise(143.f, 100.f, 50.f));
    CHECK(WithinRise(-60.f, 100.f, 50.f));
    CHECK_FALSE(WithinRise(158.f, 100.f, 50.f));
    CHECK(WithinRise(240.f, 100.f, std::nullopt));
}
