#include <cmath>
#include <catch2/catch.hpp>
#include <physics/rules/Observe.h>
#include <physics/rules/Watch.h>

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
    const auto support = [&] {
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
    // Once this game's body has already reached the rest, a push that moves it off is new motion even while settling.
    facts.reached = true;
    facts.moved = false;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    facts.moved = true;
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Touch);
    facts.reached = false;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    // So is a knock by a body this game moves.
    read.touched = false;
    facts.contact = true;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    facts.reached = true;
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Spread);
    facts.moved = false;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    track.resting = false;
    facts.moved = true;
    CHECK_FALSE(ObserveBody(read, &track, facts));
    track.resting = true;
    facts.reached = facts.contact = false;
    read.touched = true;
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

namespace
{
struct BodyView
{
    BodyRead read{{{SubjectId{92}}, ActionId{4}, 1000, BodyPhase::Loose, {SubjectId{10}}, {{{3, 0, 0}}}}, 1};
    BodyTrack track{read.sample, PlayerId{1}, true};
    BodyFrameFacts frame{.here = PlayerId{2}, .now = 1100, .model = 1, .fresh = true};

    [[nodiscard]] BodyPlan Plan(BodyWatch aWatch, bool aKnown = true) const
    {
        return PlanBody(aWatch, read, track.latest, aKnown ? &track : nullptr, frame);
    }
};
} // namespace

TEST_CASE_METHOD(BodyView, "Observation watches for drift, requests one correction and retires an idle wake",
                 "[physics][req:features/physics:E2]")
{
    CHECK(Plan({}, false).task == BodyTask::Wait);
    read.changed = true;
    const auto query = Plan({}, false);
    CHECK(query.task == BodyTask::Ask);
    CHECK(query.next.stage == BodyStage::AwaitingReply);
    CHECK(Plan(query.next, false).task == BodyTask::Wait);
    read.changed = false;
    frame.now = 2000;
    CHECK(Plan({}, false).task == BodyTask::Forget);
    read.awake = true;
    CHECK(Plan({}, false).task == BodyTask::Wait);
    track.resting = false;
    CHECK(Plan({}).task == BodyTask::Present);
    track.writer = frame.here;
    CHECK(Plan({}).task == BodyTask::Record);
}

TEST_CASE_METHOD(BodyView, "A pending carrier has a bounded retry and a refused drag yields only to its own grant",
                 "[physics][req:features/physics:R1][req:general/own-game-first:R4]")
{
    const auto request = Plan({BodyStage::ReleasedHere, {}, 1500}, false);
    REQUIRE(request.task == BodyTask::Edit);
    CHECK(request.change == BodyChange::Touch);
    CHECK(request.next.stage == BodyStage::ClaimingThrow);
    CHECK(Plan(request.next, false).task == BodyTask::Wait);
    CHECK(AfterRefusal(request.next, 1499).stage == BodyStage::ReleasedHere);
    const auto refused = AfterRefusal(request.next, 1500);
    CHECK(refused.stage == BodyStage::Refused);
    read.held = true;
    CHECK(Plan(refused).task == BodyTask::Release);
    track.dragger = {SubjectId{1}, LifeId{1}};
    CHECK(AfterGrant(refused, 0, track, false, frame.here).stage == BodyStage::Refused);
    track.writer = frame.here;
    CHECK(AfterGrant(refused, 0, track, false, frame.here).stage == BodyStage::Watching);
    track.dragger = {};
    CHECK(AfterGrant({}, 0, track, true, frame.here).stage == BodyStage::Refused);
    read.held = false;
    read.changed = true;
    const BodyWatch remote{BodyStage::ReleasedAway, {}, 1500};
    CHECK(Plan(remote, false).task == BodyTask::Wait);
    read.touched = true;
    CHECK(Plan(remote, false).change == BodyChange::Touch);
    read.touched = false;
    frame.now = 1500;
    CHECK(Plan(remote, false).task == BodyTask::Ask);
}

TEST_CASE_METHOD(BodyView, "A moving plate waits for its source once and can spread or recover on timeout",
                 "[physics][req:features/physics:R1]")
{
    read.sample.parts.front().position.x += 10;
    frame.contact.source = {SubjectId{88}};
    const auto pending = Plan({BodyStage::Settled});
    CHECK(pending.task == BodyTask::Wait);
    CHECK(pending.next.stage == BodyStage::AwaitingSource);
    CHECK(pending.next.source == frame.contact.source);
    frame.now = 1599;
    CHECK(Plan(pending.next).task == BodyTask::Wait);
    frame.contact.action = ActionId{5};
    const auto granted = Plan(pending.next);
    CHECK(granted.task == BodyTask::Edit);
    CHECK(granted.change == BodyChange::Spread);
    frame.contact.action = {};
    frame.now = 1600;
    CHECK(Plan(pending.next).task == BodyTask::Present);
}

TEST_CASE_METHOD(BodyView, "A confirmed rest allows a push, a late wake steers and a new model needs placement",
                 "[physics][req:features/physics:E1][req:features/physics:E5]")
{
    auto stage = AfterWrite(BodyStage::Watching, BodyWrite::Place);
    CHECK(stage == BodyStage::Placed);
    CHECK(AfterWrite(BodyStage::Watching, BodyWrite::PlaceAsleep) == stage);
    read.touched = true;
    CHECK(Plan({stage}).task == BodyTask::Present);
    stage = AfterWrite(stage, BodyWrite::Sleep);
    CHECK(stage == BodyStage::Confirmed);
    CHECK(Plan({stage}).change == BodyChange::Touch);
    read.touched = false;
    stage = AfterWrite(stage, BodyWrite::None);
    CHECK(stage == BodyStage::Settled);
    CHECK(Plan({stage}).task == BodyTask::Wait);
    read.sample.parts.front().position.x += 5;
    CHECK(Plan({stage}).next.stage == BodyStage::Placed);
    CHECK(AfterWrite(BodyStage::Placed, BodyWrite::Steer) == BodyStage::Placed);
    CHECK(Plan({BodyStage::Missing}).task == BodyTask::Present);
    ++read.model;
    CHECK(Plan({stage}).next.stage == BodyStage::Watching);
    track.latest.phase = read.sample.phase = BodyPhase::Down;
    track.latest.id.life = read.sample.id.life = LifeId{3};
    frame.model = read.model;
    CHECK(Plan({stage}).task == BodyTask::Present); // Still five units from the resting pose.
    read.sample = track.latest;
    CHECK(Plan({stage}).task == BodyTask::Hold);
    read.sample.parts.front().position.x += 5;
    track.writer = frame.here;
    frame.owner = true;
    CHECK(Plan({}).change == BodyChange::Wake);
    read.sample = track.latest;
    CHECK(Plan({}).task == BodyTask::Wait);
}

TEST_CASE_METHOD(BodyView, "Only unfinished axis moves wait, and earlier echoes cannot replace a newer write",
                 "[physics][req:features/physics:R1]")
{
    frame.host = true;
    read.placed = true;
    read.axis = 'X';
    auto next = Plan({});
    CHECK(next.task == BodyTask::KeepAxis);
    CHECK(next.next.stage == BodyStage::AxisX);
    CHECK(Plan(next.next).task == BodyTask::SendAxis);
    read.axis = 'Y';
    next = Plan(next.next);
    CHECK(next.task == BodyTask::KeepAxis);
    CHECK(next.next.stage == BodyStage::AxisY);
    CHECK(AfterGrant(next.next, 10, track, false, frame.here).stage == BodyStage::AxisY);
    read.axis = {};
    read.placed = false;
    CHECK(Plan(next.next).task == BodyTask::SendAxis);
    read.placed = true;
    read.axis = 'Z';
    const auto complete = Plan(next.next);
    CHECK(complete.task == BodyTask::Edit);
    CHECK(complete.change == BodyChange::Place);
    CHECK(AfterGrant(complete.next, 1100, track, false, frame.here).stage == BodyStage::AwaitingPlacement);
    track.latest.tick = 1100;
    CHECK(AfterGrant(complete.next, 1100, track, false, frame.here).stage == BodyStage::Watching);
}

TEST_CASE_METHOD(BodyView, "A settled jointed group a wake left asleep off its rest is placed again a bounded number of times",
                 "[physics][rest]")
{
    // MQ206's corpse containers: a place of one woke its island-mate, which slept 2.35 degrees off its rest.
    read.sample.parts.push_back({{3, 0, 10}});
    track.latest = read.sample;
    const BodyWatch settled{BodyStage::Settled};
    const auto off = [](float aAngle) { return BodyRotation{std::sin(aAngle / 2), 0, 0, std::cos(aAngle / 2)}; };

    CHECK(Plan(settled).task == BodyTask::Wait);
    read.sample.parts.back().rotation = off(0.04f); // inside moved's 0.05 rad, outside the rest's 0.01 rad
    read.awake = true;
    CHECK(Plan(settled).task == BodyTask::Wait); // still waking: never fight the island
    read.awake = false;
    const auto repair = Plan(settled);
    CHECK(repair.task == BodyTask::Repair);
    CHECK(repair.next.stage == BodyStage::Placed);
    frame.repairs = kRestRepairs;
    CHECK(Plan(settled).task == BodyTask::Wait); // the bound: left as it lies

    // One loose body asleep off its rest is repaired too (warehouse rocks shoved after their window).
    frame.repairs = 0;
    read.sample.parts.pop_back();
    track.latest.parts.pop_back();
    read.sample.parts.front().rotation = off(0.04f);
    CHECK(Plan(settled).task == BodyTask::Repair);

    // A living actor knocked down is held where its owner lies, never repaired asleep.
    read.sample.parts.push_back({{3, 0, 10}});
    track.latest = read.sample;
    track.latest.phase = read.sample.phase = BodyPhase::Down;
    track.latest.id.life = read.sample.id.life = LifeId{3};
    frame.model = read.model;
    read.sample.parts.back().rotation = off(0.04f);
    CHECK(Plan(settled).task == BodyTask::Hold);
}

TEST_CASE_METHOD(BodyView, "A guest's settled single body a later push left asleep off its rest is placed again a bounded number of times",
                 "[physics][rest]")
{
    // warehouse_traps_hurt_both: a rock settled on its rest, shoved 4 units on the guest alone after its window.
    const BodyWatch settled{BodyStage::Settled};
    read.sample.parts.front().position.z = read.sample.root.z = 4;
    CHECK(Plan(settled).task == BodyTask::Repair); // read asleep for the first time since the push
    // Settled where the push left it: the anchor is that pose, so only the rest itself tells it is off.
    const auto plan = [&] { return PlanBody(settled, read, read.sample, &track, frame); };
    read.awake = true;
    CHECK(plan().task == BodyTask::Wait); // still being pushed or settling: never fight it
    read.awake = false;
    const auto repair = plan();
    CHECK(repair.task == BodyTask::Repair);
    CHECK(repair.next.stage == BodyStage::Placed);
    frame.repairs = kRestRepairs;
    CHECK(plan().task == BodyTask::Wait); // the bound: left as it lies
    frame.repairs = 0;
    // On its rest within the loose tolerance: nothing to repair.
    read.sample.parts.front().position.z = read.sample.root.z = 0.3f;
    CHECK(plan().task == BodyTask::Wait);
    // The host writes loose bodies: a push there is its own new motion, never a repair.
    read.sample.parts.front().position.z = read.sample.root.z = 4;
    frame.host = true;
    CHECK(plan().task == BodyTask::Wait);
}

TEST_CASE("A reference following its own node is not placed; a real mark or the fall rescue is",
          "[physics][placed][req:features/physics:R1]")
{
    // 19826: every frame a body moves itself, the engine copies its node to the reference (SetAngle marks it moved).
    const BodyId id{SubjectId{82}};
    BodyRead read{{id, ActionId{2}, 7, BodyPhase::Loose, {SubjectId{10}}, {{{3, 0, 0}}}}, 1, true};
    CHECK_FALSE(ReferencePlaced(read));
    read.placed = true;
    CHECK(ReferencePlaced(read)); // a script's or the console's move
    read.followed = true;
    CHECK_FALSE(ReferencePlaced(read)); // the body's own motion
    read.followApart = kFollowApart;
    CHECK_FALSE(ReferencePlaced(read));
    read.followApart = 50.f; // the engine moved a reference that fell below its cell's land back up
    CHECK(ReferencePlaced(read));
    read.placed = read.followed = false;
    CHECK(ReferencePlaced(read));

    // On the host, a resting body that moves itself wakes into a flight instead of a new rest.
    read.followApart = 0;
    read.placed = read.followed = read.changed = true;
    read.sample.parts.front().position.x += 2;
    const BodyTrack track{{id, ActionId{2}, 7, BodyPhase::Loose, {SubjectId{10}}, {{{3, 0, 0}}}}, PlayerId{1}, true};
    const BodyObservation facts{PlayerId{1}, true, false, false, true};
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Wake);
    read.followed = false;
    CHECK(ObserveBody(read, &track, facts) == BodyChange::Place);
}

TEST_CASE_METHOD(BodyView, "A settling rest accepts a push off it only once this game's model has reached it",
                 "[physics][rest][req:features/physics:R1]")
{
    // A rest closes a pose this game was already on.
    const auto rest = track.latest;
    auto away = rest;
    away.parts.front().position.x += 50.f;

    // ReachedTrack preserves the reached model across a rest at the same pose, and clears it when the track moves.
    CHECK(ReachedTrack(1, &rest, rest) == 1);
    auto near = rest;
    near.parts.front().position.x += 0.5f;
    CHECK(ReachedTrack(1, &rest, near) == 1);
    CHECK(ReachedTrack(1, &rest, away) == 0);
    CHECK(ReachedTrack(1, nullptr, rest) == 0);
    CHECK(ReachedTrack(0, &rest, rest) == 0);

    // ReachedRead records the model only for an untouched read on the track's pose.
    CHECK(ReachedRead(0, read, track) == 1);
    read.touched = true;
    CHECK(ReachedRead(0, read, track) == 0);
    read.touched = false;
    read.sample = away;
    CHECK(ReachedRead(0, read, track) == 0);
    CHECK(ReachedRead(1, read, track) == 1);

    // PlanBody while settling (Watching): a push off a reached rest claims Touch at any distance (even 50 u).
    read.touched = true;
    read.sample = away;
    frame.reached = false;
    CHECK(Plan({}).task == BodyTask::Present); // unreached rest (stale touch): ignored
    frame.reached = true;
    CHECK(Plan({}).change == BodyChange::Touch);
    CHECK(Plan({BodyStage::Refused}).change == BodyChange::Touch);
    CHECK(Plan({BodyStage::Missing}).task == BodyTask::Present); // unloaded body must place first
    // Still on the rest (not moved): the place's own contact, never a push.
    read.sample = rest;
    CHECK(Plan({}).task == BodyTask::Present);
    // Placed on the rest: a push off it claims Touch; a touch on it still settles.
    frame.reached = false;
    CHECK(Plan({BodyStage::Placed}).task == BodyTask::Present);
    read.sample = away;
    CHECK(Plan({BodyStage::Placed}).change == BodyChange::Touch);
    // A replaced model has not reached the rest yet.
    ++read.model;
    CHECK(Plan({BodyStage::Placed}).task == BodyTask::Present);
}

TEST_CASE_METHOD(BodyView, "A host body woken without moving off its anchor does not claim Wake or phantom Place",
                 "[physics][woken-still][req:features/physics:E2]")
{
    frame.host = true;
    frame.here = PlayerId{1};
    frame.fresh = false;
    read.awake = true;
    read.changed = true;
    read.sample.parts.front().position.x += 0.2f;
    read.sample.parts.front().linear.x = 5.f;
    read.sample.parts.front().angular.y = 0.35f;
    // Jitter within 1 u and 0.05 rad opens no Wake after DropRest or in a waking pile.
    CHECK(Plan({}, false).task == BodyTask::Wait);

    // A 1-frame follow-node sleep on a watched body (or any follow-node sleep) opens no phantom Place.
    read.awake = false;
    read.placed = read.followed = true;
    CHECK(Plan({}, false).task == BodyTask::Wait);
    frame.fresh = true;
    CHECK(Plan({}, false).task == BodyTask::Wait);

    // A genuinely new asleep changed object still places.
    read.placed = read.followed = false;
    CHECK(Plan({}, false).change == BodyChange::Place);

    // A real displacement off the anchor (>= 1 u or >= 0.05 rad) claims Wake on the host.
    frame.fresh = false;
    read.awake = true;
    read.sample = track.latest;
    read.sample.parts.front().position.x += 1.2f;
    CHECK(Plan({}, false).change == BodyChange::Wake);
    read.sample = track.latest;
    read.sample.parts.front().rotation = {std::sin(0.06f / 2), 0, 0, std::cos(0.06f / 2)};
    CHECK(Plan({}, false).change == BodyChange::Wake);

    // Untracked Spread from a contact this game moves still uses InMotion for zero-latency knocks.
    frame.host = false;
    frame.here = PlayerId{2};
    read.sample = track.latest;
    read.sample.parts.front().linear.x = 4.f;
    frame.contact = {{SubjectId{88}}, ActionId{5}};
    CHECK(Plan({}, false).change == BodyChange::Spread);
}
