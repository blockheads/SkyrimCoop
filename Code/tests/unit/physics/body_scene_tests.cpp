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

TEST_CASE("An island wake waits for movement and a waiting pose yields to real placement or release",
          "[physics][woken-still][req:features/physics:E2][req:features/physics:E3]")
{
    const BodyId id{SubjectId{82}};
    BodyRead read{{id, ActionId{2}, 7, BodyPhase::Loose, {SubjectId{10}}, {{{3, 0, 0}}}}, 1, true};
    read.changed = true;
    BodyObservation facts{PlayerId{1}, true, false, false, false, true};
    CHECK_FALSE(ObserveBody(read, nullptr, facts));
    read.sample.parts.front().linear.x = 2;
    facts.moved = InMotion(read.sample);
    CHECK(ObserveBody(read, nullptr, facts) == BodyChange::Wake);
    read.sample.parts.front().linear = {};
    read.sample.parts.front().angular.y = 0.1f;
    CHECK(InMotion(read.sample));
    BodyTrack track{read.sample, PlayerId{2}, true};
    facts.settling = true;
    read.touched = true;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    facts.released = true;
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Touch);
    read.placed = true;
    read.sample.parts.front().position.x += 2;
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Place);
    read.held = true;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    read.held = read.touched = read.placed = false;
    facts.host = facts.settling = facts.released = false;
    facts.contact = true;
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Spread);
    track.resting = false;
    CHECK_FALSE(ObserveBody(read, &track, facts));
}
