#include <catch2/catch.hpp>
#include <physics/rules/Observe.h>

using namespace Coop;

TEST_CASE("Only a hand turns the copy capsule into a stop for clutter",
          "[physics][req:features/physics:E6][req:features/movement:R2]")
{
    CHECK(CapsulePush(true, false, false, false) == PushStep::Ignore);
    CHECK(CapsulePush(true, false, true, false) == PushStep::Native);
    CHECK(CapsulePush(false, true, false, false) == PushStep::Touch);
    CHECK(CapsulePush(false, true, false, true) == PushStep::Ignore);
    CHECK(CapsulePush(false, false, false, false) == PushStep::Native);
}

TEST_CASE("A moving hand does not lose its dynamic body when the observer's island wakes",
          "[physics][req:features/physics:E1]")
{
    const BodyId id{SubjectId{555}};
    const Pose hand{id.subject, ActionId{3}, 17, 50, 0, 60};
    BodyRead read{{id, {}, 0, BodyPhase::Loose, {SubjectId{112}}, {{{50, 0, 60}}}}, 1};
    auto support = [&] {
        BodyCommand command{id};
        SupportHold(command, read, hand);
        return command.write;
    };
    CHECK(support() == BodyWrite::None);
    read.awake = true;
    CHECK(support() == BodyWrite::Sleep);
    read.sample.parts.front().position.z = 32;
    CHECK(support() == BodyWrite::PlaceAsleep);
    read.held = true;
    CHECK(support() == BodyWrite::None);
    read.held = false;
    read.sample.parts.push_back({});
    CHECK(support() == BodyWrite::None);
}
